#include "DriverClient.h"

#include <algorithm>
#include <winioctl.h>
#include <winsvc.h>
#include "..\Shared\HwidDrvShared.h"

namespace
{
    CString Win32Message(DWORD code)
    {
        wchar_t* text = nullptr;
        FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                       nullptr, code, 0, reinterpret_cast<LPWSTR>(&text), 0, nullptr);
        CString s;
        s.Format(L"error %lu", code);
        if (text)
        {
            CString msg(text);
            msg.TrimRight(L"\r\n .");
            s.Format(L"%s (error %lu)", static_cast<LPCWSTR>(msg), code);
            LocalFree(text);
        }
        return s;
    }

    CString DriverPath()
    {
        wchar_t exe[MAX_PATH] = {};
        GetModuleFileNameW(nullptr, exe, MAX_PATH);
        CString dir(exe);
        dir = dir.Left(dir.ReverseFind(L'\\') + 1);
        return dir + HWIDDRV_SYS_FILE;
    }

    struct ScHandle
    {
        SC_HANDLE h = nullptr;
        ScHandle() = default;
        explicit ScHandle(SC_HANDLE handle) : h(handle) {}
        ~ScHandle() { if (h) CloseServiceHandle(h); }
        ScHandle(const ScHandle&) = delete;
        ScHandle& operator=(const ScHandle&) = delete;
        explicit operator bool() const { return h != nullptr; }
    };
}

CDriverClient::~CDriverClient()
{
    Close();
    RemoveServiceIfOwned();
}

void CDriverClient::Close()
{
    if (m_device != INVALID_HANDLE_VALUE)
    {
        CloseHandle(m_device);
        m_device = INVALID_HANDLE_VALUE;
    }
}

bool CDriverClient::EnsureServiceRunning(CString& error)
{
    ScHandle scm(OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT | SC_MANAGER_CREATE_SERVICE));
    if (!scm)
    {
        error = L"Cannot open the service manager: " + Win32Message(GetLastError()) + L". Run as administrator.";
        return false;
    }

    ScHandle svc(OpenServiceW(scm.h, HWIDDRV_SERVICE_NAME, SERVICE_QUERY_STATUS | SERVICE_START | SERVICE_STOP | DELETE));
    if (!svc)
    {
        const CString path = DriverPath();
        if (GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES)
        {
            error = L"Driver file not found: " + path;
            return false;
        }

        svc.h = CreateServiceW(scm.h, HWIDDRV_SERVICE_NAME, HWIDDRV_SERVICE_NAME,
                               SERVICE_QUERY_STATUS | SERVICE_START | SERVICE_STOP | DELETE,
                               SERVICE_KERNEL_DRIVER, SERVICE_DEMAND_START, SERVICE_ERROR_NORMAL,
                               path, nullptr, nullptr, nullptr, nullptr, nullptr);
        if (!svc)
        {
            error = L"Cannot install the driver service: " + Win32Message(GetLastError());
            return false;
        }
        m_serviceCreated = true;
    }

    if (!StartServiceW(svc.h, 0, nullptr))
    {
        const DWORD err = GetLastError();
        if (err != ERROR_SERVICE_ALREADY_RUNNING)
        {
            error = L"Cannot start the driver: " + Win32Message(err);
            if (err == ERROR_INVALID_IMAGE_HASH)
                error += L". The driver is not signed for this system (test signing must be enabled).";
            RemoveServiceIfOwned();
            return false;
        }
    }
    else
        m_serviceStarted = true;

    return true;
}

void CDriverClient::RemoveServiceIfOwned()
{
    if (!m_serviceCreated && !m_serviceStarted)
        return;

    ScHandle scm(OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT));
    if (scm)
    {
        ScHandle svc(OpenServiceW(scm.h, HWIDDRV_SERVICE_NAME, SERVICE_STOP | SERVICE_QUERY_STATUS | DELETE));
        if (svc)
        {
            SERVICE_STATUS status = {};
            ControlService(svc.h, SERVICE_CONTROL_STOP, &status);
            for (int i = 0; i < 50 && QueryServiceStatus(svc.h, &status) && status.dwCurrentState != SERVICE_STOPPED; ++i)
                Sleep(100);
            if (m_serviceCreated)
                DeleteService(svc.h);
        }
    }
    m_serviceCreated = m_serviceStarted = false;
}

bool CDriverClient::Open(CString& error)
{
    if (IsOpen())
        return true;

    auto openDevice = [this] {
        m_device = CreateFileW(HWIDDRV_USER_PATH, GENERIC_READ, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        return m_device != INVALID_HANDLE_VALUE;
    };

    // The driver may already be loaded; only touch the service manager if it is not.
    if (!openDevice())
    {
        if (!EnsureServiceRunning(error))
            return false;
        if (!openDevice())
        {
            error = L"Cannot open the driver device: " + Win32Message(GetLastError());
            RemoveServiceIfOwned();
            return false;
        }
    }

    ULONG version = 0;
    DWORD returned = 0;
    if (!DeviceIoControl(m_device, IOCTL_HWIDDRV_GET_VERSION, nullptr, 0, &version, sizeof(version), &returned, nullptr) ||
        returned != sizeof(version))
    {
        error = L"The driver did not answer the version query: " + Win32Message(GetLastError());
        Close();
        return false;
    }
    if (version != HWIDDRV_VERSION)
    {
        error.Format(L"Driver version mismatch (driver %lu, app %d). Rebuild both from the same sources.",
                     version, HWIDDRV_VERSION);
        Close();
        return false;
    }
    return true;
}

bool CDriverClient::Query(std::vector<HwidEntry>& out, CString& error)
{
    if (!IsOpen())
    {
        error = L"Driver is not open";
        return false;
    }

    const DWORD size = HWIDDRV_RESULT_HEADER_SIZE + HWIDDRV_MAX_ENTRIES * static_cast<DWORD>(sizeof(HWIDDRV_ENTRY));
    std::vector<BYTE> buffer(size);

    DWORD returned = 0;
    if (!DeviceIoControl(m_device, IOCTL_HWIDDRV_QUERY_ALL, nullptr, 0, buffer.data(), size, &returned, nullptr) &&
        GetLastError() != ERROR_MORE_DATA)
    {
        error = L"Driver query failed: " + Win32Message(GetLastError());
        return false;
    }
    if (returned < HWIDDRV_RESULT_HEADER_SIZE)
    {
        error = L"Driver returned a truncated result";
        return false;
    }

    const auto* result = reinterpret_cast<const HWIDDRV_RESULT*>(buffer.data());
    if (result->Version != HWIDDRV_VERSION)
    {
        error = L"Driver result has an unexpected version";
        return false;
    }

    // Never trust the count beyond what was actually returned.
    const DWORD available = (returned - HWIDDRV_RESULT_HEADER_SIZE) / static_cast<DWORD>(sizeof(HWIDDRV_ENTRY));
    const DWORD count = (std::min)(result->Count, available);

    for (DWORD i = 0; i < count; ++i)
    {
        const HWIDDRV_ENTRY& e = result->Entries[i];
        auto text = [](const wchar_t* s, size_t cch) { return CString(s, static_cast<int>(wcsnlen(s, cch))); };
        out.push_back({ text(e.Category, HWIDDRV_CATEGORY_CCH),
                        text(e.Property, HWIDDRV_PROPERTY_CCH),
                        text(e.Value, HWIDDRV_VALUE_CCH) });
    }
    return true;
}
