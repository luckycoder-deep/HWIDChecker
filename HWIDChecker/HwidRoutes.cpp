#include "HwidRoutes.h"

#include <atlbase.h>
#include <comdef.h>
#include <Wbemidl.h>
#include <winsock2.h>
#include <ws2ipdef.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include <winioctl.h>
#include <ntddscsi.h>
#include <wincrypt.h>
#include <intrin.h>
#include <algorithm>
#include <set>
#include <string>

#pragma comment(lib, "wbemuuid.lib")
#pragma comment(lib, "iphlpapi.lib")
#pragma comment(lib, "crypt32.lib")

namespace
{
    CString Trim(CString s)
    {
        s.Trim();
        return s;
    }

    CString Mac(const BYTE* p, ULONG n)
    {
        CString s;
        for (ULONG i = 0; i < n; ++i)
            s.AppendFormat(i ? L"-%02X" : L"%02X", p[i]);
        return s;
    }

    // 8-bit text field -> string; ATA strings are byte-swapped per 16-bit word.
    CString Ansi(const BYTE* p, size_t n, bool swapPairs)
    {
        std::string s(reinterpret_cast<const char*>(p), n);
        if (swapPairs)
            for (size_t i = 0; i + 1 < n; i += 2)
                std::swap(s[i], s[i + 1]);
        const size_t nul = s.find('\0');
        if (nul != std::string::npos)
            s.resize(nul);
        return Trim(CString(s.c_str()));
    }

    struct Handle
    {
        HANDLE h;
        explicit Handle(HANDLE handle = INVALID_HANDLE_VALUE) : h(handle) {}
        ~Handle() { if (h != INVALID_HANDLE_VALUE && h != nullptr) CloseHandle(h); }
        Handle(const Handle&) = delete;
        Handle& operator=(const Handle&) = delete;
        bool ok() const { return h != INVALID_HANDLE_VALUE && h != nullptr; }
    };

    // First "XXXX-XXXX" (hex) in `text`, e.g. from "Volume Serial Number is 8A73-E686".
    CString FindVolumeSerial(const CString& text)
    {
        auto hex = [](wchar_t c) { return iswxdigit(c) != 0; };
        for (int i = 0; i + 9 <= text.GetLength(); ++i)
        {
            if (i > 0 && iswalnum(text[i - 1]))
                continue;
            bool ok = text[i + 4] == L'-';
            for (int k = 0; ok && k < 9; ++k)
                if (k != 4 && !hex(text[i + k]))
                    ok = false;
            if (ok && (i + 9 == text.GetLength() || !iswalnum(text[i + 9])))
                return text.Mid(i, 9).MakeUpper();
        }
        return CString();
    }
}

namespace Routes
{
    // ================================================================ command-line tools

    CString RunCommand(const CString& commandLine, DWORD timeoutMs)
    {
        SECURITY_ATTRIBUTES sa = { sizeof(sa), nullptr, TRUE };
        HANDLE rd = nullptr, wr = nullptr;
        if (!CreatePipe(&rd, &wr, &sa, 0))
            return CString();
        Handle reader(rd);
        SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
        Handle nul(CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr));

        STARTUPINFOW si = {};
        si.cb = sizeof(si);
        si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
        si.wShowWindow = SW_HIDE;
        si.hStdInput = nul.ok() ? nul.h : nullptr;
        si.hStdOutput = wr;
        si.hStdError = wr;

        std::wstring cmd(commandLine.GetString());
        PROCESS_INFORMATION pi = {};
        const BOOL started = CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
        CloseHandle(wr);                  // our copy of the write end, so reads can see EOF
        if (!started)
            return CString();
        CloseHandle(pi.hThread);

        std::string bytes;
        const ULONGLONG start = GetTickCount64();
        for (;;)
        {
            DWORD avail = 0;
            while (PeekNamedPipe(rd, nullptr, 0, nullptr, &avail, nullptr) && avail)
            {
                char buf[4096];
                DWORD got = 0;
                if (!ReadFile(rd, buf, (std::min)(avail, (DWORD)sizeof(buf)), &got, nullptr) || !got)
                    break;
                bytes.append(buf, got);
            }
            if (WaitForSingleObject(pi.hProcess, 25) == WAIT_OBJECT_0)
            {
                while (PeekNamedPipe(rd, nullptr, 0, nullptr, &avail, nullptr) && avail)   // drain the rest
                {
                    char buf[4096];
                    DWORD got = 0;
                    if (!ReadFile(rd, buf, (std::min)(avail, (DWORD)sizeof(buf)), &got, nullptr) || !got)
                        break;
                    bytes.append(buf, got);
                }
                break;
            }
            if (GetTickCount64() - start > timeoutMs)
            {
                TerminateProcess(pi.hProcess, 1);
                break;
            }
        }
        CloseHandle(pi.hProcess);

        if (bytes.empty())
            return CString();
        const int n = MultiByteToWideChar(CP_OEMCP, 0, bytes.data(), (int)bytes.size(), nullptr, 0);
        std::wstring w(n, L'\0');
        MultiByteToWideChar(CP_OEMCP, 0, bytes.data(), (int)bytes.size(), w.data(), n);
        return CString(w.c_str());
    }

    CString VolCommandSerial(wchar_t letter)
    {
        CString cmd;
        cmd.Format(L"cmd.exe /c vol %c:", letter);
        return FindVolumeSerial(RunCommand(cmd, 5000));
    }

    CString HostnameCommand()
    {
        return Trim(RunCommand(L"hostname.exe", 5000));
    }

    CString RegQueryCommand(LPCWSTR subKey, LPCWSTR value)
    {
        CString cmd;
        cmd.Format(L"reg.exe query \"HKLM\\%s\" /v %s /reg:64", subKey, value);
        const CString out = RunCommand(cmd, 5000);

        // "    MachineGuid    REG_SZ    24dbc13c-..."
        const int type = out.Find(L"REG_SZ");
        if (type < 0)
            return CString();
        CString rest = out.Mid(type + 6);
        const int eol = rest.FindOneOf(L"\r\n");
        if (eol >= 0)
            rest = rest.Left(eol);
        return Trim(rest);
    }

    std::map<CString, CString> GetMacCommandByGuid()
    {
        std::map<CString, CString> result;
        // CSV lines: "Connection","Adapter","AA-BB-CC-DD-EE-FF","\Device\Tcpip_{GUID}"
        const CString out = RunCommand(L"getmac.exe /fo csv /v /nh", 8000);
        int pos = 0;
        for (CString line = out.Tokenize(L"\r\n", pos); pos >= 0; line = out.Tokenize(L"\r\n", pos))
        {
            const int open = line.Find(L'{'), close = line.Find(L'}');
            if (open < 0 || close < open)
                continue;
            CString guid = line.Mid(open, close - open + 1);
            guid.MakeUpper();

            // third quoted field
            int quote = -1;
            for (int i = 0; i < 5; ++i)
            {
                quote = line.Find(L'"', quote + 1);
                if (quote < 0)
                    break;
            }
            if (quote < 0)
                continue;
            const int end = line.Find(L'"', quote + 1);
            if (end > quote)
            {
                CString mac = Trim(line.Mid(quote + 1, end - quote - 1));
                mac.MakeUpper();
                result[guid] = mac;
            }
        }
        return result;
    }

    std::map<CString, CString> PowerShellProbe()
    {
        static const wchar_t script[] =
            L"$ErrorActionPreference='SilentlyContinue'\n"
            L"function o($k,$v){ if($v){ Write-Output ($k+'='+$v) } }\n"
            L"o 'board' (Get-CimInstance Win32_BaseBoard).SerialNumber\n"
            L"o 'uuid' (Get-CimInstance Win32_ComputerSystemProduct).UUID\n"
            L"o 'bios' (Get-CimInstance Win32_BIOS).SerialNumber\n"
            L"o 'cpu' (Get-CimInstance Win32_Processor | Select-Object -First 1).ProcessorId\n"
            L"o 'guid' (Get-ItemProperty 'HKLM:\\SOFTWARE\\Microsoft\\Cryptography').MachineGuid\n"
            L"o 'pid' (Get-ItemProperty 'HKLM:\\SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion').ProductId\n"
            L"o 'name' ([System.Environment]::MachineName)\n"
            L"Get-PhysicalDisk | ForEach-Object { o ('disk'+$_.DeviceId) $_.SerialNumber }\n"
            L"Get-NetAdapter | ForEach-Object { o ('mac|'+$_.Name) $_.MacAddress; o ('perm|'+$_.Name) $_.PermanentAddress }\n";

        // -EncodedCommand takes base64 of the UTF-16LE script, which avoids every quoting problem.
        DWORD chars = 0;
        const DWORD bytes = static_cast<DWORD>(wcslen(script) * sizeof(wchar_t));
        CryptBinaryToStringW(reinterpret_cast<const BYTE*>(script), bytes, CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, nullptr, &chars);
        std::wstring b64(chars, L'\0');
        if (!CryptBinaryToStringW(reinterpret_cast<const BYTE*>(script), bytes, CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, b64.data(), &chars))
            return {};
        b64.resize(chars);

        CString cmd = L"powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -EncodedCommand ";
        cmd += b64.c_str();
        const CString out = RunCommand(cmd, 30000);

        std::map<CString, CString> result;
        int pos = 0;
        for (CString line = out.Tokenize(L"\r\n", pos); pos >= 0; line = out.Tokenize(L"\r\n", pos))
        {
            const int eq = line.Find(L'=');
            if (eq > 0)
                result[line.Left(eq)] = Trim(line.Mid(eq + 1));
        }
        return result;
    }

    // ================================================================ native registry

    namespace
    {
        struct NtUnicodeString { USHORT Length, MaximumLength; PWSTR Buffer; };
        struct NtObjectAttributes
        {
            ULONG Length;
            HANDLE RootDirectory;
            NtUnicodeString* ObjectName;
            ULONG Attributes;
            PVOID SecurityDescriptor;
            PVOID SecurityQualityOfService;
        };
        typedef LONG(NTAPI* NtOpenKey_t)(PHANDLE, ACCESS_MASK, NtObjectAttributes*);
        typedef LONG(NTAPI* NtQueryValueKey_t)(HANDLE, NtUnicodeString*, ULONG, PVOID, ULONG, PULONG);
        typedef LONG(NTAPI* NtClose_t)(HANDLE);
    }

    CString NativeRegString(LPCWSTR keyPath, LPCWSTR valueName)
    {
        HMODULE nt = GetModuleHandleW(L"ntdll.dll");
        const auto open = reinterpret_cast<NtOpenKey_t>(GetProcAddress(nt, "NtOpenKey"));
        const auto query = reinterpret_cast<NtQueryValueKey_t>(GetProcAddress(nt, "NtQueryValueKey"));
        const auto close = reinterpret_cast<NtClose_t>(GetProcAddress(nt, "NtClose"));
        if (!open || !query || !close)
            return CString();

        std::wstring path(keyPath), value(valueName);
        NtUnicodeString name = { static_cast<USHORT>(path.size() * 2), static_cast<USHORT>(path.size() * 2 + 2), path.data() };
        NtObjectAttributes oa = { sizeof(oa), nullptr, &name, 0x40 /* OBJ_CASE_INSENSITIVE */, nullptr, nullptr };

        HANDLE key = nullptr;
        if (open(&key, KEY_QUERY_VALUE, &oa) < 0)
            return CString();

        NtUnicodeString val = { static_cast<USHORT>(value.size() * 2), static_cast<USHORT>(value.size() * 2 + 2), value.data() };
        BYTE buf[1024] = {};
        ULONG got = 0;
        CString result;
        // KeyValuePartialInformation = 2: { TitleIndex, Type, DataLength, Data[] }
        if (query(key, &val, 2, buf, sizeof(buf), &got) >= 0)
        {
            const ULONG type = *reinterpret_cast<ULONG*>(buf + 4);
            const ULONG len = *reinterpret_cast<ULONG*>(buf + 8);
            if (type == REG_SZ && len >= 2 && 12 + len <= sizeof(buf))
                result = Trim(CString(reinterpret_cast<const wchar_t*>(buf + 12), static_cast<int>(len / 2)));
            result.TrimRight(L'\0');
        }
        close(key);
        return result;
    }

    // ================================================================ volumes

    CString NtfsVolumeSerial(wchar_t letter)
    {
        wchar_t path[] = { L'\\', L'\\', L'.', L'\\', letter, L':', 0 };
        Handle h(CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr));
        if (!h.ok())
            return CString();

        BYTE buf[sizeof(NTFS_VOLUME_DATA_BUFFER) + 64] = {};
        DWORD got = 0;
        if (!DeviceIoControl(h.h, FSCTL_GET_NTFS_VOLUME_DATA, nullptr, 0, buf, sizeof(buf), &got, nullptr))
            return CString();
        const DWORD low = static_cast<DWORD>(reinterpret_cast<const NTFS_VOLUME_DATA_BUFFER*>(buf)->VolumeSerialNumber.QuadPart);
        CString s;
        s.Format(L"%04X-%04X", HIWORD(low), LOWORD(low));
        return s;
    }

    // ================================================================ processor

    CString CpuidProcessorIdAllCores()
    {
        SYSTEM_INFO si = {};
        GetSystemInfo(&si);
        const int cores = (std::min)(static_cast<int>(si.dwNumberOfProcessors), 64);

        std::set<std::wstring> seen;
        const DWORD_PTR original = SetThreadAffinityMask(GetCurrentThread(), 1);   // also reads the old mask
        if (!original)
            return CString();

        for (int i = 0; i < cores; ++i)
        {
            if (!SetThreadAffinityMask(GetCurrentThread(), static_cast<DWORD_PTR>(1) << i))
                continue;                  // core outside this process's affinity
            Sleep(0);                      // let the scheduler move us onto it
            int r[4] = {};
            __cpuid(r, 1);
            CString s;
            s.Format(L"%08X%08X", static_cast<unsigned>(r[3]), static_cast<unsigned>(r[0]));
            seen.insert(s.GetString());
        }
        SetThreadAffinityMask(GetCurrentThread(), original);

        CString out;
        for (const std::wstring& s : seen)
        {
            if (!out.IsEmpty())
                out += L" / ";
            out += s.c_str();
        }
        return out;
    }

    // ================================================================ disks

    namespace
    {
        struct SptdWithSense
        {
            SCSI_PASS_THROUGH_DIRECT sptd;
            UCHAR sense[32];
        };

        // Runs one data-in SCSI command through IOCTL_SCSI_PASS_THROUGH_DIRECT.
        bool ScsiRead(HANDLE disk, const UCHAR* cdb, UCHAR cdbLength, UCHAR* data, ULONG dataLength)
        {
            SptdWithSense req = {};
            req.sptd.Length = sizeof(SCSI_PASS_THROUGH_DIRECT);
            req.sptd.CdbLength = cdbLength;
            req.sptd.SenseInfoLength = sizeof(req.sense);
            req.sptd.DataIn = SCSI_IOCTL_DATA_IN;
            req.sptd.DataTransferLength = dataLength;
            req.sptd.TimeOutValue = 5;
            req.sptd.DataBuffer = data;
            req.sptd.SenseInfoOffset = static_cast<ULONG>(offsetof(SptdWithSense, sense));
            memcpy(req.sptd.Cdb, cdb, cdbLength);

            DWORD got = 0;
            return DeviceIoControl(disk, IOCTL_SCSI_PASS_THROUGH_DIRECT, &req, sizeof(req), &req, sizeof(req), &got, nullptr) &&
                   req.sptd.ScsiStatus == 0;
        }
    }

    CString ScsiInquirySerial(HANDLE disk)
    {
        UCHAR cdb[6] = { 0x12, 0x01, 0x80, 0x00, 252, 0 };   // INQUIRY, EVPD=1, page 0x80 (unit serial number)
        UCHAR data[252] = {};
        if (!ScsiRead(disk, cdb, sizeof(cdb), data, sizeof(data)) || data[1] != 0x80)
            return CString();
        const size_t len = (std::min)(static_cast<size_t>(data[3]), sizeof(data) - 4);
        return Ansi(data + 4, len, false);
    }

    CString SatIdentifySerial(HANDLE disk)
    {
        // ATA PASS-THROUGH(12): PIO data-in, 1 sector, command 0xEC (IDENTIFY DEVICE).
        UCHAR cdb[12] = { 0xA1, 0x08, 0x0E, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0xEC, 0x00, 0x00 };
        UCHAR data[512] = {};
        if (!ScsiRead(disk, cdb, sizeof(cdb), data, sizeof(data)))
            return CString();
        return Ansi(data + 20, 20, true);
    }

    CString StorageDeviceIdText(HANDLE disk)
    {
        std::vector<BYTE> buf(4096);
        STORAGE_PROPERTY_QUERY q = {};
        q.PropertyId = StorageDeviceIdProperty;
        q.QueryType = PropertyStandardQuery;
        DWORD got = 0;
        if (!DeviceIoControl(disk, IOCTL_STORAGE_QUERY_PROPERTY, &q, sizeof(q), buf.data(), (DWORD)buf.size(), &got, nullptr) ||
            got < sizeof(STORAGE_DEVICE_ID_DESCRIPTOR))
            return CString();

        const auto* d = reinterpret_cast<const STORAGE_DEVICE_ID_DESCRIPTOR*>(buf.data());
        const DWORD limit = (std::min)(got, d->Size);
        CString out;
        const BYTE* p = reinterpret_cast<const BYTE*>(&d->Identifiers[0]);
        for (ULONG i = 0; i < d->NumberOfIdentifiers; ++i)
        {
            if (p + sizeof(STORAGE_IDENTIFIER) > buf.data() + limit)
                break;
            const auto* id = reinterpret_cast<const STORAGE_IDENTIFIER*>(p);
            if ((id->CodeSet == StorageIdCodeSetAscii || id->CodeSet == StorageIdCodeSetUtf8) &&
                p + FIELD_OFFSET(STORAGE_IDENTIFIER, Identifier) + id->IdentifierSize <= buf.data() + limit)
            {
                const CString text = Ansi(id->Identifier, id->IdentifierSize, false);
                if (!text.IsEmpty())
                {
                    if (!out.IsEmpty())
                        out += L" | ";
                    out += text;
                }
            }
            if (id->NextOffset == 0)
                break;
            p += id->NextOffset;
        }
        return out;
    }

    // ================================================================ network

    std::vector<IfRow> IfTable2()
    {
        std::vector<IfRow> rows;
        PMIB_IF_TABLE2 table = nullptr;
        if (GetIfTable2(&table) != NO_ERROR || !table)
            return rows;

        for (ULONG i = 0; i < table->NumEntries; ++i)
        {
            const MIB_IF_ROW2& r = table->Table[i];
            if (r.PhysicalAddressLength != 6)
                continue;
            wchar_t guid[64] = {};
            StringFromGUID2(r.InterfaceGuid, guid, _countof(guid));
            IfRow row;
            row.guid = guid;
            row.alias = r.Alias;
            row.current = Mac(r.PhysicalAddress, 6);
            row.permanent = Mac(r.PermanentPhysicalAddress, 6);
            rows.push_back(std::move(row));
        }
        FreeMibTable(table);
        return rows;
    }

    // ================================================================ SMBIOS through WMI

    RawSmbios WmiRawSmbios()
    {
        RawSmbios r;
        CComPtr<IWbemLocator> locator;
        CComPtr<IWbemServices> svc;
        if (FAILED(locator.CoCreateInstance(CLSID_WbemLocator, nullptr, CLSCTX_INPROC_SERVER)) ||
            FAILED(locator->ConnectServer(CComBSTR(L"ROOT\\WMI"), nullptr, nullptr, nullptr, 0, nullptr, nullptr, &svc)))
            return r;
        CoSetProxyBlanket(svc, RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, nullptr, RPC_C_AUTHN_LEVEL_CALL,
                          RPC_C_IMP_LEVEL_IMPERSONATE, nullptr, EOAC_NONE);

        CComPtr<IEnumWbemClassObject> en;
        if (FAILED(svc->ExecQuery(CComBSTR(L"WQL"), CComBSTR(L"SELECT * FROM MSSmBios_RawSMBiosTables"),
                                  WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY, nullptr, &en)))
            return r;

        CComPtr<IWbemClassObject> obj;
        ULONG returned = 0;
        if (en->Next(WBEM_INFINITE, 1, &obj, &returned) != S_OK || !returned)
            return r;

        CComVariant data, major, minor;
        if (FAILED(obj->Get(L"SMBiosData", 0, &data, nullptr, nullptr)) || !(data.vt & VT_ARRAY) || !data.parray)
            return r;

        LONG lo = 0, hi = -1;
        SafeArrayGetLBound(data.parray, 1, &lo);
        SafeArrayGetUBound(data.parray, 1, &hi);
        void* raw = nullptr;
        if (hi < lo || FAILED(SafeArrayAccessData(data.parray, &raw)))
            return r;
        r.table.assign(static_cast<BYTE*>(raw), static_cast<BYTE*>(raw) + (hi - lo + 1));
        SafeArrayUnaccessData(data.parray);

        if (SUCCEEDED(obj->Get(L"SmbiosMajorVersion", 0, &major, nullptr, nullptr)) && SUCCEEDED(major.ChangeType(VT_I4)))
            r.major = static_cast<BYTE>(major.lVal);
        if (SUCCEEDED(obj->Get(L"SmbiosMinorVersion", 0, &minor, nullptr, nullptr)) && SUCCEEDED(minor.ChangeType(VT_I4)))
            r.minor = static_cast<BYTE>(minor.lVal);
        r.ok = true;
        return r;
    }
}
