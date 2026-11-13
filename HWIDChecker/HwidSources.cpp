#include "HwidSources.h"
#include "HwidRoutes.h"

#include <atlbase.h>
#include <comdef.h>
#include <Wbemidl.h>
#include <winsock2.h>
#include <iphlpapi.h>
#include <winioctl.h>
#include <ntddscsi.h>
#include <intrin.h>
#include <algorithm>
#include <initializer_list>
#include <map>
#include <set>
#include <string>

#pragma comment(lib, "wbemuuid.lib")
#pragma comment(lib, "iphlpapi.lib")

// Every identifier is read through several routes. None of them writes anything:
// they only query registry values, WMI classes, firmware tables and device IOCTLs.
// Each route sits at a different layer, so a spoof that patches one layer shows up as
// a mismatch against the others (and against the kernel driver's reading).

namespace
{
    // ---------------------------------------------------------------- small helpers

    typedef std::vector<std::vector<CString>> Rows;

    CString Trimmed(CString s)
    {
        s.Trim();
        return s;
    }

    CString Hex(const BYTE* p, size_t n, wchar_t sep = 0)
    {
        CString s;
        for (size_t i = 0; i < n; ++i)
        {
            if (sep && i)
                s.AppendChar(sep);
            s.AppendFormat(L"%02X", p[i]);
        }
        return s;
    }

    // 8-bit text field -> string. ATA IDENTIFY strings are byte-swapped per 16-bit word.
    CString AnsiField(const BYTE* p, size_t n, bool swapPairs)
    {
        std::string s(reinterpret_cast<const char*>(p), n);
        if (swapPairs)
            for (size_t i = 0; i + 1 < n; i += 2)
                std::swap(s[i], s[i + 1]);
        const size_t nul = s.find('\0');
        if (nul != std::string::npos)
            s.resize(nul);
        return Trimmed(CString(s.c_str()));
    }

    void AddReading(SourceGroup& g, LPCWSTR method, const CString& value, LPCWSTR noteWhenEmpty = L"no value returned")
    {
        SourceReading r;
        r.method = method;
        r.value = Trimmed(value);
        if (r.value.IsEmpty())
            r.note = noteWhenEmpty;
        g.readings.push_back(r);
    }

    void AddNote(SourceGroup& g, LPCWSTR method, LPCWSTR note)
    {
        SourceReading r;
        r.method = method;
        r.note = note;
        g.readings.push_back(r);
    }

    CString Driver(const std::vector<HwidEntry>& d, LPCWSTR category, const CString& property)
    {
        for (const HwidEntry& e : d)
            if (e.category == category && e.property == property)
                return e.value;
        return CString();
    }

    struct Handle
    {
        HANDLE h = INVALID_HANDLE_VALUE;
        Handle() = default;
        explicit Handle(HANDLE handle) : h(handle) {}
        ~Handle() { if (h != INVALID_HANDLE_VALUE) CloseHandle(h); }
        Handle(const Handle&) = delete;
        Handle& operator=(const Handle&) = delete;
        Handle(Handle&& o) noexcept : h(o.h) { o.h = INVALID_HANDLE_VALUE; }
        bool ok() const { return h != INVALID_HANDLE_VALUE; }
    };

    // ---------------------------------------------------------------- registry

    CString RegString(HKEY root, LPCWSTR subKey, LPCWSTR value)
    {
        wchar_t data[512] = {};
        DWORD size = sizeof(data) - sizeof(wchar_t);
        if (RegGetValueW(root, subKey, value, RRF_RT_REG_SZ | RRF_SUBKEY_WOW6464KEY, nullptr, data, &size) != ERROR_SUCCESS)
            return CString();
        return Trimmed(data);
    }

    // "NetworkAddress" override stored in the adapter's class key (what a MAC changer writes).
    CString RegNetworkAddressOverride(const CString& adapterGuid)
    {
        const wchar_t* classKey = L"SYSTEM\\CurrentControlSet\\Control\\Class\\{4D36E972-E325-11CE-BFC1-08002BE10318}";
        HKEY key = nullptr;
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, classKey, 0, KEY_READ | KEY_WOW64_64KEY, &key) != ERROR_SUCCESS)
            return CString();

        CString result;
        for (DWORD i = 0; result.IsEmpty(); ++i)
        {
            wchar_t name[64];
            DWORD len = _countof(name);
            if (RegEnumKeyExW(key, i, name, &len, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS)
                break;

            CString sub;
            sub.Format(L"%s\\%s", classKey, name);
            if (RegString(HKEY_LOCAL_MACHINE, sub, L"NetCfgInstanceId").CompareNoCase(adapterGuid) == 0)
                result = RegString(HKEY_LOCAL_MACHINE, sub, L"NetworkAddress");
        }
        RegCloseKey(key);
        return result;
    }

    // ---------------------------------------------------------------- WMI

    class Wmi
    {
    public:
        bool Connect(LPCWSTR ns)
        {
            CComPtr<IWbemLocator> locator;
            if (FAILED(locator.CoCreateInstance(CLSID_WbemLocator, nullptr, CLSCTX_INPROC_SERVER)))
                return false;
            if (FAILED(locator->ConnectServer(CComBSTR(ns), nullptr, nullptr, nullptr, 0, nullptr, nullptr, &m_svc)))
                return false;
            CoSetProxyBlanket(m_svc, RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, nullptr,
                              RPC_C_AUTHN_LEVEL_CALL, RPC_C_IMP_LEVEL_IMPERSONATE, nullptr, EOAC_NONE);
            return true;
        }

        // Empty string = null / not a scalar.
        Rows Query(LPCWSTR wql, std::initializer_list<LPCWSTR> props)
        {
            Rows rows;
            if (!m_svc)
                return rows;

            CComPtr<IEnumWbemClassObject> en;
            if (FAILED(m_svc->ExecQuery(CComBSTR(L"WQL"), CComBSTR(wql),
                                        WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY, nullptr, &en)))
                return rows;

            for (;;)
            {
                CComPtr<IWbemClassObject> obj;
                ULONG returned = 0;
                if (en->Next(WBEM_INFINITE, 1, &obj, &returned) != S_OK || returned == 0)
                    break;

                std::vector<CString> row;
                for (LPCWSTR p : props)
                {
                    CComVariant v;
                    row.push_back(SUCCEEDED(obj->Get(p, 0, &v, nullptr, nullptr)) ? ToString(v) : CString());
                }
                rows.push_back(std::move(row));
            }
            return rows;
        }

        // StdRegProv.GetStringValue: reads HKLM through the WMI registry provider.
        CString RegString(LPCWSTR subKey, LPCWSTR value)
        {
            if (!m_svc)
                return CString();

            CComPtr<IWbemClassObject> cls, sig, in, out;
            if (FAILED(m_svc->GetObject(CComBSTR(L"StdRegProv"), 0, nullptr, &cls, nullptr)) ||
                FAILED(cls->GetMethod(L"GetStringValue", 0, &sig, nullptr)) ||
                FAILED(sig->SpawnInstance(0, &in)))
                return CString();

            CComVariant hive(static_cast<LONG>(0x80000002));   // HKEY_LOCAL_MACHINE
            CComVariant key(subKey), name(value);
            in->Put(L"hDefKey", 0, &hive, 0);
            in->Put(L"sSubKeyName", 0, &key, 0);
            in->Put(L"sValueName", 0, &name, 0);

            if (FAILED(m_svc->ExecMethod(CComBSTR(L"StdRegProv"), CComBSTR(L"GetStringValue"), 0, nullptr, in, &out, nullptr)))
                return CString();

            CComVariant result;
            if (SUCCEEDED(out->Get(L"sValue", 0, &result, nullptr, nullptr)))
                return ToString(result);
            return CString();
        }

    private:
        static CString ToString(const VARIANT& v)
        {
            if (v.vt == VT_NULL || v.vt == VT_EMPTY || (v.vt & VT_ARRAY))
                return CString();
            if (v.vt == VT_BSTR)
                return Trimmed(v.bstrVal);
            CComVariant copy;
            if (SUCCEEDED(copy.ChangeType(VT_BSTR, &v)))
                return Trimmed(copy.bstrVal);
            return CString();
        }

        CComPtr<IWbemServices> m_svc;
    };

    // ---------------------------------------------------------------- SMBIOS via the firmware table API

    struct SmbiosInfo
    {
        bool ok = false;
        CString systemSerial, systemUuid, boardSerial, cpuId;
    };

    // Pulls the identifiers out of an SMBIOS structure table (no header), whichever way it was obtained.
    SmbiosInfo ParseSmbios(const BYTE* table, DWORD length, BYTE major, BYTE minor)
    {
        SmbiosInfo info;

        auto str =[&](const BYTE* s, DWORD formatted, DWORD strStart, DWORD strLen, DWORD offset) -> CString {
            if (offset >= formatted || s[offset] == 0)
                return CString();
            const BYTE wanted = s[offset];
            DWORD pos = 0;
            for (BYTE n = 1; pos < strLen; ++n)
            {
                const DWORD start = pos;
                while (pos < strLen && s[strStart + pos])
                    ++pos;
                if (n == wanted)
                    return AnsiField(s + strStart + start, pos - start, false);
                ++pos;
            }
            return CString();
        };

        DWORD pos = 0;
        int boards = 0;
        while (pos + 4 <= length)
        {
            const BYTE* s = table + pos;
            const BYTE type = s[0], formatted = s[1];
            if (formatted < 4 || pos + formatted > length)
                break;

            DWORD end = pos + formatted;
            while (end + 1 < length && !(table[end] == 0 && table[end + 1] == 0))
                ++end;
            if (end + 1 >= length)
                break;
            const DWORD strLen = end - (pos + formatted);

            if (type == 1)
            {
                info.systemSerial = str(s, formatted, formatted, strLen, 0x07);
                if (formatted >= 0x18)
                {
                    const BYTE* u = s + 0x08;
                    bool zero = true, ones = true;
                    for (int i = 0; i < 16; ++i)
                    {
                        zero = zero && u[i] == 0x00;
                        ones = ones && u[i] == 0xFF;
                    }
                    if (!zero && !ones)
                    {
                        const bool le = major > 2 || (major == 2 && minor >= 6);
                        const DWORD d1 = le ? (u[0] | (u[1] << 8) | (u[2] << 16) | ((DWORD)u[3] << 24))
                                            : (((DWORD)u[0] << 24) | (u[1] << 16) | (u[2] << 8) | u[3]);
                        const WORD d2 = le ? (WORD)(u[4] | (u[5] << 8)) : (WORD)((u[4] << 8) | u[5]);
                        const WORD d3 = le ? (WORD)(u[6] | (u[7] << 8)) : (WORD)((u[6] << 8) | u[7]);
                        info.systemUuid.Format(L"%08X-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X",
                                               d1, d2, d3, u[8], u[9], u[10], u[11], u[12], u[13], u[14], u[15]);
                    }
                }
            }
            else if (type == 2 && boards++ == 0)
            {
                info.boardSerial = str(s, formatted, formatted, strLen, 0x07);
            }
            else if (type == 4 && info.cpuId.IsEmpty() && formatted >= 0x1A && (s[0x18] & 0x40))
            {
                const BYTE* id = s + 0x08;
                info.cpuId.Format(L"%02X%02X%02X%02X%02X%02X%02X%02X", id[7], id[6], id[5], id[4], id[3], id[2], id[1], id[0]);
            }

            if (type == 127)
                break;
            pos = end + 2;
        }
        info.ok = true;
        return info;
    }

    // GetSystemFirmwareTable('RSMB'): the OS's copy of the table, as the kernel driver also reads it.
    SmbiosInfo ReadSmbios()
    {
        const UINT size = GetSystemFirmwareTable('RSMB', 0, nullptr, 0);
        if (size < 8)
            return SmbiosInfo();
        std::vector<BYTE> buf(size);
        if (GetSystemFirmwareTable('RSMB', 0, buf.data(), size) == 0)
            return SmbiosInfo();

        // RawSMBIOSData: UsedMethod, Major, Minor, DmiRevision, DWORD Length, table...
        const DWORD declared = *reinterpret_cast<const DWORD*>(&buf[4]);
        return ParseSmbios(buf.data() + 8, (std::min)(declared, static_cast<DWORD>(size - 8)), buf[1], buf[2]);
    }

    // The same table delivered by WMI's raw-table provider (a separate path from the firmware API).
    SmbiosInfo ReadSmbiosViaWmi()
    {
        const Routes::RawSmbios raw = Routes::WmiRawSmbios();
        if (!raw.ok)
            return SmbiosInfo();
        return ParseSmbios(raw.table.data(), static_cast<DWORD>(raw.table.size()), raw.major, raw.minor);
    }

    // ---------------------------------------------------------------- disks

    struct DiskDevice
    {
        Handle h;
        bool canWrite = false;
    };

    DiskDevice OpenDisk(int n)
    {
        DiskDevice d;
        CString path;
        path.Format(L"\\\\.\\PhysicalDrive%d", n);
        // ATA pass-through needs write access; fall back to read-only when refused.
        d.h.h = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        d.canWrite = d.h.ok();
        if (!d.h.ok())
            d.h.h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        return d;
    }

    // IOCTL_STORAGE_QUERY_PROPERTY / StorageDeviceProperty.
    STORAGE_BUS_TYPE QueryDescriptor(HANDLE h, CString& serial, CString& vendor, CString& product)
    {
        std::vector<BYTE> buf(4096);
        STORAGE_PROPERTY_QUERY q = {};
        q.PropertyId = StorageDeviceProperty;
        q.QueryType = PropertyStandardQuery;
        DWORD got = 0;
        if (!DeviceIoControl(h, IOCTL_STORAGE_QUERY_PROPERTY, &q, sizeof(q), buf.data(), (DWORD)buf.size(), &got, nullptr) ||
            got < sizeof(STORAGE_DEVICE_DESCRIPTOR))
            return BusTypeUnknown;

        const auto* d = reinterpret_cast<const STORAGE_DEVICE_DESCRIPTOR*>(buf.data());
        const DWORD limit = (std::min)(got, d->Size);
        auto field = [&](DWORD off) -> CString {
            if (off == 0 || off == (DWORD)-1 || off >= limit)
                return CString();
            return AnsiField(buf.data() + off, limit - off, false);
        };
        serial = field(d->SerialNumberOffset);
        vendor = field(d->VendorIdOffset);
        product = field(d->ProductIdOffset);
        return d->BusType;
    }

    // NVMe IDENTIFY (CNS 1 = controller) through the storage stack.
    bool NvmeIdentifyController(HANDLE h, std::vector<BYTE>& data)
    {
        const DWORD kLen = 4096;
        const DWORD inSize = FIELD_OFFSET(STORAGE_PROPERTY_QUERY, AdditionalParameters) + sizeof(STORAGE_PROTOCOL_SPECIFIC_DATA);
        const DWORD outSize = FIELD_OFFSET(STORAGE_PROTOCOL_DATA_DESCRIPTOR, ProtocolSpecificData) +
                              sizeof(STORAGE_PROTOCOL_SPECIFIC_DATA) + kLen;
        const DWORD bufSize = (std::max)(inSize, outSize);
        std::vector<BYTE> buf(bufSize);

        auto* q = reinterpret_cast<STORAGE_PROPERTY_QUERY*>(buf.data());
        q->PropertyId = StorageDeviceProtocolSpecificProperty;
        q->QueryType = PropertyStandardQuery;
        auto* proto = reinterpret_cast<STORAGE_PROTOCOL_SPECIFIC_DATA*>(q->AdditionalParameters);
        proto->ProtocolType = ProtocolTypeNvme;
        proto->DataType = NVMeDataTypeIdentify;
        proto->ProtocolDataRequestValue = 1;      // CNS: controller
        proto->ProtocolDataRequestSubValue = 0;
        proto->ProtocolDataOffset = sizeof(STORAGE_PROTOCOL_SPECIFIC_DATA);
        proto->ProtocolDataLength = kLen;

        DWORD got = 0;
        if (!DeviceIoControl(h, IOCTL_STORAGE_QUERY_PROPERTY, buf.data(), inSize, buf.data(), bufSize, &got, nullptr) ||
            got < FIELD_OFFSET(STORAGE_PROTOCOL_DATA_DESCRIPTOR, ProtocolSpecificData) + sizeof(STORAGE_PROTOCOL_SPECIFIC_DATA))
            return false;

        const auto* desc = reinterpret_cast<const STORAGE_PROTOCOL_DATA_DESCRIPTOR*>(buf.data());
        const DWORD off = FIELD_OFFSET(STORAGE_PROTOCOL_DATA_DESCRIPTOR, ProtocolSpecificData) +
                          desc->ProtocolSpecificData.ProtocolDataOffset;
        if (desc->ProtocolSpecificData.ProtocolDataLength < kLen || off + kLen > bufSize)
            return false;
        data.assign(buf.begin() + off, buf.begin() + off + kLen);
        return true;
    }

    struct AtaRequest
    {
        ATA_PASS_THROUGH_EX apt;
        BYTE data[512];
    };

    // ATA IDENTIFY DEVICE through IOCTL_ATA_PASS_THROUGH.
    bool AtaIdentify(HANDLE h, BYTE out[512])
    {
        AtaRequest req = {};
        req.apt.Length = sizeof(ATA_PASS_THROUGH_EX);
        req.apt.AtaFlags = ATA_FLAGS_DATA_IN | ATA_FLAGS_DRDY_REQUIRED;
        req.apt.DataTransferLength = sizeof(req.data);
        req.apt.TimeOutValue = 5;
        req.apt.DataBufferOffset = FIELD_OFFSET(AtaRequest, data);
        req.apt.CurrentTaskFile[6] = 0xEC;

        DWORD got = 0;
        if (!DeviceIoControl(h, IOCTL_ATA_PASS_THROUGH, &req, sizeof(req), &req, sizeof(req), &got, nullptr) ||
            got < sizeof(req))
            return false;
        memcpy(out, req.data, 512);
        return true;
    }

    // Legacy SMART_RCV_DRIVE_DATA (IDENTIFY through the SMART IOCTL); SATA/IDE only.
    bool SmartIdentify(HANDLE h, int drive, BYTE out[512])
    {
        SENDCMDINPARAMS in = {};
        in.cBufferSize = 512;
        in.bDriveNumber = static_cast<BYTE>(drive);
        in.irDriveRegs.bSectorCountReg = 1;
        in.irDriveRegs.bSectorNumberReg = 1;
        in.irDriveRegs.bDriveHeadReg = 0xA0;
        in.irDriveRegs.bCommandReg = 0xEC;

        std::vector<BYTE> buf(sizeof(SENDCMDOUTPARAMS) + 512);
        DWORD got = 0;
        if (!DeviceIoControl(h, SMART_RCV_DRIVE_DATA, &in, sizeof(in) - 1, buf.data(), (DWORD)buf.size(), &got, nullptr) ||
            got < FIELD_OFFSET(SENDCMDOUTPARAMS, bBuffer) + 512)
            return false;
        memcpy(out, reinterpret_cast<const SENDCMDOUTPARAMS*>(buf.data())->bBuffer, 512);
        return true;
    }

    // ---------------------------------------------------------------- network

    struct Adapter
    {
        CString guid, name, description, mac;
    };

    std::vector<Adapter> EnumAdapters()
    {
        std::vector<Adapter> list;
        ULONG size = 16 * 1024;
        std::vector<BYTE> buf;
        ULONG rc = ERROR_BUFFER_OVERFLOW;
        for (int i = 0; i < 3 && rc == ERROR_BUFFER_OVERFLOW; ++i)
        {
            buf.resize(size);
            rc = GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER,
                                      nullptr, reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buf.data()), &size);
        }
        if (rc != NO_ERROR)
            return list;

        std::set<std::wstring> seen;
        for (auto* a = reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buf.data()); a; a = a->Next)
        {
            if ((a->IfType != IF_TYPE_ETHERNET_CSMACD && a->IfType != IF_TYPE_IEEE80211) || a->PhysicalAddressLength != 6)
                continue;
            if (!seen.insert(CString(a->AdapterName).GetString()).second)   // one entry per adapter (IPv4/IPv6 duplicates)
                continue;
            list.push_back({ CString(a->AdapterName), CString(a->FriendlyName), CString(a->Description),
                             Hex(a->PhysicalAddress, 6, L'-') });
        }
        return list;
    }

    // NDIS query through the adapter's device object, from user mode.
    CString NdisMac(const CString& guid, ULONG oid)
    {
        CString path = L"\\\\.\\" + guid;
        Handle h(CreateFileW(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr));
        if (!h.ok())
            return CString();
        BYTE out[16] = {};
        DWORD got = 0;
        if (!DeviceIoControl(h.h, 0x00170002 /* IOCTL_NDIS_QUERY_GLOBAL_STATS */, &oid, sizeof(oid), out, sizeof(out), &got, nullptr) ||
            got < 6)
            return CString();
        return Hex(out, 6, L'-');
    }

    // ---------------------------------------------------------------- volumes

    struct IoStatus
    {
        LONG status;
        ULONG_PTR information;
    };
    typedef LONG(NTAPI* NtQueryVolumeInformationFile_t)(HANDLE, IoStatus*, PVOID, ULONG, ULONG);

    // Lowest level for a volume: the serial stored in its boot sector, read straight from the volume
    // device (same layouts as the driver: NTFS 0x48, exFAT 0x64, FAT32 0x43, FAT12/16 0x27).
    CString BootSectorVolumeSerial(wchar_t letter)
    {
        wchar_t path[] = { L'\\', L'\\', L'.', L'\\', letter, L':', 0 };
        Handle h(CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                             nullptr, OPEN_EXISTING, 0, nullptr));
        if (!h.ok())
            return CString();

        std::vector<BYTE> b(4096);   // a multiple of every sector size in use
        DWORD got = 0;
        if (!ReadFile(h.h, b.data(), (DWORD)b.size(), &got, nullptr) || got < 512)
            return CString();

        DWORD serial = 0;
        if (memcmp(&b[3], "NTFS    ", 8) == 0)        serial = *reinterpret_cast<const DWORD*>(&b[0x48]);
        else if (memcmp(&b[3], "EXFAT   ", 8) == 0)   serial = *reinterpret_cast<const DWORD*>(&b[0x64]);
        else if (memcmp(&b[0x52], "FAT32   ", 8) == 0) serial = *reinterpret_cast<const DWORD*>(&b[0x43]);
        else if (memcmp(&b[0x36], "FAT", 3) == 0)     serial = *reinterpret_cast<const DWORD*>(&b[0x27]);
        else
            return CString();

        CString s;
        s.Format(L"%04X-%04X", HIWORD(serial), LOWORD(serial));
        return s;
    }

    // Native API (ntdll) call, the user-mode twin of what the driver does with ZwQueryVolumeInformationFile.
    CString NativeVolumeSerial(wchar_t letter)
    {
        static const auto fn = reinterpret_cast<NtQueryVolumeInformationFile_t>(
            GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryVolumeInformationFile"));
        if (!fn)
            return CString();

        wchar_t path[] = { L'\\', L'\\', L'.', L'\\', letter, L':', 0 };
        Handle h(CreateFileW(path, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                             nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr));
        if (!h.ok())
            return CString();

        BYTE buf[8 + 4 + 4 + 1 + 3 + 64 * sizeof(wchar_t)] = {};   // FILE_FS_VOLUME_INFORMATION
        IoStatus iosb = {};
        if (fn(h.h, &iosb, buf, sizeof(buf), 1 /* FileFsVolumeInformation */) < 0)
            return CString();
        const DWORD serial = *reinterpret_cast<const DWORD*>(buf + 8);
        CString s;
        s.Format(L"%04X-%04X", HIWORD(serial), LOWORD(serial));
        return s;
    }

    // ---------------------------------------------------------------- processor

    CString CpuidProcessorId()
    {
        // Pin to CPU 0 so the answer does not depend on which core the thread lands on.
        const DWORD_PTR previous = SetThreadAffinityMask(GetCurrentThread(), 1);
        int r[4] = {};
        __cpuid(r, 1);
        if (previous)
            SetThreadAffinityMask(GetCurrentThread(), previous);
        CString s;
        s.Format(L"%08X%08X", (unsigned)r[3], (unsigned)r[0]);   // EDX:EAX, as Win32_Processor.ProcessorId
        return s;
    }

    // ---------------------------------------------------------------- group builders

    // Rows whose column `keyCol` equals `key` (case-insensitive); returns column `valueCol` of the first.
    CString Lookup(const Rows& rows, size_t keyCol, const CString& key, size_t valueCol)
    {
        for (const auto& row : rows)
            if (row[keyCol].CompareNoCase(key) == 0)
                return row[valueCol];
        return CString();
    }

    CString First(const Rows& rows, size_t col)
    {
        return rows.empty() ? CString() : rows[0][col];
    }
}

CString SourceKeyForCard(const CString& title, const CString& subtitle)
{
    if (title == L"Volume Serial Number")
        return title + L"|" + subtitle.Left(1);          // subtitle starts with "C:"
    if (title == L"MAC Address")
    {
        CString name = subtitle;
        const int sep = name.Find(L"  \x2022  ");        // "<name>  •  <description or permanent MAC>"
        if (sep >= 0)
            name = name.Left(sep);
        return title + L"|" + name.Left(40);
    }
    return title;
}

namespace
{
    // Method names exactly as CollectSourceGroups labels them, lowest level first.
    std::vector<const wchar_t*> Ladder(const CString& title)
    {
        if (title == L"Volume Serial Number")
            return { L"Boot sector (user mode)", L"FSCTL_GET_NTFS_VOLUME_DATA", L"Native NtQueryVolumeInformationFile",
                     L"Win32 GetVolumeInformation", L"WMI Win32_Volume", L"WMI Win32_LogicalDisk", L"vol command (cmd.exe)" };
        if (title == L"MachineGuid" || title == L"Windows Product ID")
            return { L"Native NtQueryValueKey", L"Registry RegGetValue", L"WMI StdRegProv", L"reg.exe query (process)",
                     L"PowerShell Get-ItemProperty", L"WMI Win32_OperatingSystem.SerialNumber" };
        if (title == L"Computer Name")
            return { L"Native NtQueryValueKey (ActiveComputerName)", L"Registry ActiveComputerName", L"Win32 GetComputerName",
                     L"Win32 GetComputerNameEx (physical NetBIOS)", L"Win32 GetComputerNameEx (DNS host)", L"Winsock gethostname",
                     L"WMI Win32_ComputerSystem", L"hostname command (process)", L"PowerShell [Environment]::MachineName" };
        if (title == L"MAC Address")
            return { L"NDIS OID_802_3_CURRENT_ADDRESS (IOCTL)", L"Win32 GetIfTable2", L"Win32 GetAdaptersAddresses",
                     L"Win32 GetAdaptersInfo", L"WMI Win32_NetworkAdapter", L"WMI Win32_NetworkAdapterConfiguration",
                     L"getmac command (process)", L"PowerShell Get-NetAdapter" };
        if (title == L"Motherboard" || title == L"System (UUID)")
            return { L"SMBIOS table (GetSystemFirmwareTable)", L"SMBIOS table (WMI MSSmBios_RawSMBiosTables)",
                     L"WMI Win32_BaseBoard", L"WMI Win32_ComputerSystemProduct", L"PowerShell Get-CimInstance" };
        if (title == L"BIOS")
            return { L"SMBIOS table (GetSystemFirmwareTable)", L"SMBIOS table (WMI MSSmBios_RawSMBiosTables)",
                     L"WMI Win32_BIOS", L"WMI Win32_ComputerSystemProduct", L"PowerShell Get-CimInstance" };
        if (title == L"Processor")
            return { L"CPUID instruction (user mode)", L"CPUID on every core (user mode)", L"SMBIOS table (processor record)",
                     L"WMI Win32_Processor", L"PowerShell Get-CimInstance" };
        if (title.Left(14) == L"Physical Disk ")
            return { L"NVMe IDENTIFY controller (user mode)", L"ATA IDENTIFY pass-through (user mode)",
                     L"SAT ATA PASS-THROUGH(12) (user mode)", L"SMART_RCV_DRIVE_DATA (user mode)",
                     L"SCSI INQUIRY VPD 0x80 (user mode)", L"IOCTL_STORAGE_QUERY_PROPERTY (user mode)",
                     L"WMI MSFT_PhysicalDisk", L"WMI Win32_DiskDrive", L"WMI Win32_PhysicalMedia", L"PowerShell Get-PhysicalDisk" };
        return {};
    }
}

bool PickLowestLevelReading(const std::vector<SourceGroup>& groups, const CString& cardTitle,
                            CString& value, CString& method)
{
    for (const wchar_t* wanted : Ladder(cardTitle))
        for (const SourceGroup& g : groups)
            for (const SourceReading& r : g.readings)
                if (!r.value.IsEmpty() && r.method == wanted)
                {
                    value = r.value;
                    method = r.method;
                    return true;
                }
    return false;
}

void AddMissingFromSources(std::vector<Identifier>& ids, const std::vector<SourceGroup>& groups, bool driverSawAdapters)
{
    std::set<std::wstring> have;
    for (const Identifier& id : ids)
        have.insert(SourceKeyForCard(id.title, id.subtitle).GetString());

    auto make = [&](const CString& title, const SourceGroup& g, ValueKind kind) {
        CString value, method;
        const std::vector<SourceGroup> one{ g };
        Identifier id;
        id.title = title;
        id.subtitle = g.subtitle;
        id.kind = kind;
        if (PickLowestLevelReading(one, title, value, method))
        {
            id.value = value;
            id.origin = L"User mode  \x2022  " + method;
        }
        else
            id.value = L"(not reported)";
        return id;
    };

    // Adapters: one card per adapter (its current and permanent groups share a key).
    if (!driverSawAdapters)
    {
        size_t at = ids.size();
        for (size_t i = 0; i < ids.size(); ++i)
            if (ids[i].title == L"Windows Product ID") { at = i; break; }

        for (const SourceGroup& g : groups)
        {
            if (g.title != L"MAC Address (current)" || have.count(g.key.GetString()))
                continue;
            // Gather both groups of this adapter so the value can come from either.
            std::vector<SourceGroup> pair;
            for (const SourceGroup& x : groups)
                if (x.key == g.key)
                    pair.push_back(x);
            Identifier id = make(L"MAC Address", g, ValueKind::Mac);
            CString value, method;
            if (PickLowestLevelReading(pair, L"MAC Address", value, method))
            {
                id.value = value;
                id.origin = L"User mode  \x2022  " + method;
            }
            ids.insert(ids.begin() + at++, std::move(id));
            have.insert(g.key.GetString());
        }
    }

    // Physical disks: append the missing ones, then keep all disk cards ordered by number.
    for (const SourceGroup& g : groups)
        if (g.title.Left(14) == L"Physical Disk " && !have.count(g.key.GetString()))
        {
            ids.push_back(make(g.title, g, ValueKind::Serial));
            have.insert(g.key.GetString());
        }
    std::stable_sort(ids.begin(), ids.end(), [](const Identifier& a, const Identifier& b) {
        const bool da = a.title.Left(14) == L"Physical Disk ", db = b.title.Left(14) == L"Physical Disk ";
        if (da != db)
            return !da;                      // non-disk cards stay in front
        return da && _wtoi(a.title.Mid(14)) < _wtoi(b.title.Mid(14));
    });
}

ReadingState ClassifyReading(const SourceGroup& g, const SourceReading& r)
{
    if (r.value.IsEmpty())
        return ReadingState::Empty;
    if (g.reference.IsEmpty())
        return ReadingState::Unchecked;
    const CString value = NormalizeForCompare(r.value), reference = NormalizeForCompare(g.reference);
    if (r.partial)
        return reference.GetLength() >= 6 && value.Find(reference) >= 0 ? ReadingState::Match : ReadingState::Unchecked;
    return value == reference ? ReadingState::Match : ReadingState::Mismatch;
}

CString NormalizeForCompare(const CString& s)
{
    CString out;
    for (int i = 0; i < s.GetLength(); ++i)
        if (iswalnum(s[i]))
            out.AppendChar(static_cast<wchar_t>(towupper(s[i])));
    return out;
}

// ==================================================================== restore (undo overrides only)

namespace
{
    const wchar_t kNetClassKey[] = L"SYSTEM\\CurrentControlSet\\Control\\Class\\{4D36E972-E325-11CE-BFC1-08002BE10318}";

    // Registry path of the adapter's class key (the one holding NetCfgInstanceId == guid), or empty.
    CString FindAdapterClassKeyPath(const CString& adapterGuid)
    {
        HKEY key = nullptr;
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, kNetClassKey, 0, KEY_READ | KEY_WOW64_64KEY, &key) != ERROR_SUCCESS)
            return CString();

        CString found;
        for (DWORD i = 0; found.IsEmpty(); ++i)
        {
            wchar_t name[64];
            DWORD len = _countof(name);
            if (RegEnumKeyExW(key, i, name, &len, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS)
                break;
            CString sub;
            sub.Format(L"%s\\%s", kNetClassKey, name);
            if (RegString(HKEY_LOCAL_MACHINE, sub, L"NetCfgInstanceId").CompareNoCase(adapterGuid) == 0)
                found = sub;
        }
        RegCloseKey(key);
        return found;
    }
}

// Restore, in the one case where it is a true restore: a MAC changer usually works by writing a
// "NetworkAddress" override into the adapter's registry key, and deleting that value hands the adapter
// back to its hardware (permanent) address. No value is written anywhere; nothing is set to a chosen
// identifier. With apply == false nothing is changed and the adapters that have an override are listed.
std::vector<IdentifierOpResult> RestoreMacOverrides(bool apply)
{
    std::vector<IdentifierOpResult> results;

    for (const Adapter& a : EnumAdapters())
    {
        const CString keyPath = FindAdapterClassKeyPath(a.guid);
        if (keyPath.IsEmpty())
            continue;
        const CString macOverride = RegString(HKEY_LOCAL_MACHINE, keyPath, L"NetworkAddress");
        if (macOverride.IsEmpty())
            continue;

        IdentifierOpResult r;
        r.title = a.name;
        r.ok = true;
        r.message = L"has a MAC override (" + macOverride + L"); the hardware address is " + a.mac;

        if (apply)
        {
            HKEY key = nullptr;
            const LONG open = RegOpenKeyExW(HKEY_LOCAL_MACHINE, keyPath, 0, KEY_SET_VALUE | KEY_WOW64_64KEY, &key);
            const LONG del = open == ERROR_SUCCESS ? RegDeleteValueW(key, L"NetworkAddress") : open;
            if (open == ERROR_SUCCESS)
                RegCloseKey(key);

            if (del != ERROR_SUCCESS)
            {
                r.ok = false;
                r.message.Format(L"could not remove the override (error %ld)", del);
            }
            else
            {
                // The driver re-reads the setting when the adapter restarts.
                CString name = a.name;
                name.Replace(L"'", L"''");
                Routes::RunCommand(L"powershell.exe -NoProfile -NonInteractive -Command \"Restart-NetAdapter -Name '" + name +
                                   L"' -Confirm:$false\"", 30000);
                r.message = L"override removed and the adapter restarted; it now uses its hardware address";
            }
        }
        results.push_back(r);
    }
    return results;
}

std::vector<SourceGroup> CollectSourceGroups(const std::vector<HwidEntry>& drv)
{
    std::vector<SourceGroup> groups;

    Wmi cim, storage, netw;
    const bool haveCim = cim.Connect(L"ROOT\\CIMV2");
    const bool haveStorage = storage.Connect(L"ROOT\\Microsoft\\Windows\\Storage");
    const bool haveNet = netw.Connect(L"ROOT\\StandardCimv2");

    // One query per WMI class; the groups below pick their rows out of these.
    const Rows logicalDisks = haveCim ? cim.Query(L"SELECT DeviceID, VolumeSerialNumber FROM Win32_LogicalDisk", { L"DeviceID", L"VolumeSerialNumber" }) : Rows();
    const Rows baseboard = haveCim ? cim.Query(L"SELECT SerialNumber FROM Win32_BaseBoard", { L"SerialNumber" }) : Rows();
    const Rows product = haveCim ? cim.Query(L"SELECT UUID, IdentifyingNumber FROM Win32_ComputerSystemProduct", { L"UUID", L"IdentifyingNumber" }) : Rows();
    const Rows bios = haveCim ? cim.Query(L"SELECT SerialNumber FROM Win32_BIOS", { L"SerialNumber" }) : Rows();
    const Rows cpu = haveCim ? cim.Query(L"SELECT ProcessorId FROM Win32_Processor", { L"ProcessorId" }) : Rows();
    const Rows compSys = haveCim ? cim.Query(L"SELECT Name FROM Win32_ComputerSystem", { L"Name" }) : Rows();
    const Rows os = haveCim ? cim.Query(L"SELECT SerialNumber FROM Win32_OperatingSystem", { L"SerialNumber" }) : Rows();
    const Rows diskDrives = haveCim ? cim.Query(L"SELECT Index, SerialNumber FROM Win32_DiskDrive", { L"Index", L"SerialNumber" }) : Rows();
    const Rows media = haveCim ? cim.Query(L"SELECT Tag, SerialNumber FROM Win32_PhysicalMedia", { L"Tag", L"SerialNumber" }) : Rows();
    const Rows nics = haveCim ? cim.Query(L"SELECT NetConnectionID, MACAddress FROM Win32_NetworkAdapter WHERE NetConnectionID IS NOT NULL",
                                          { L"NetConnectionID", L"MACAddress" }) : Rows();
    const Rows physDisks = haveStorage ? storage.Query(L"SELECT DeviceId, SerialNumber FROM MSFT_PhysicalDisk", { L"DeviceId", L"SerialNumber" }) : Rows();
    const Rows netAdapters = haveNet ? netw.Query(L"SELECT Name, PermanentAddress FROM MSFT_NetAdapter", { L"Name", L"PermanentAddress" }) : Rows();

    const SmbiosInfo smbios = ReadSmbios();
    const SmbiosInfo smbiosWmi = ReadSmbiosViaWmi();
    const CString noSmbios = L"firmware table unavailable";

    // More routes, each read once: further WMI classes, and separate processes (PowerShell, reg, getmac).
    const Rows volumeClass = haveCim ? cim.Query(L"SELECT DriveLetter, SerialNumber FROM Win32_Volume", { L"DriveLetter", L"SerialNumber" }) : Rows();
    const Rows nicConfig = haveCim ? cim.Query(L"SELECT SettingID, MACAddress FROM Win32_NetworkAdapterConfiguration", { L"SettingID", L"MACAddress" }) : Rows();
    const std::map<CString, CString> ps = Routes::PowerShellProbe();
    const std::map<CString, CString> getmac = Routes::GetMacCommandByGuid();
    const std::vector<Routes::IfRow> ifRows = Routes::IfTable2();

    auto psValue = [&](const CString& key) -> CString {
        auto it = ps.find(key);
        return it == ps.end() ? CString() : it->second;
    };
    const CString psNote = ps.empty() ? L"PowerShell unavailable" : L"no value returned";

    // ---- Volume serial numbers
    const DWORD mask = GetLogicalDrives();
    for (wchar_t letter = L'A'; letter <= L'Z'; ++letter)
    {
        wchar_t root[] = { letter, L':', L'\\', 0 };
        if (!(mask & (1u << (letter - L'A'))) || GetDriveTypeW(root) != DRIVE_FIXED)
            continue;

        SourceGroup g;
        g.title = L"Volume Serial Number";
        g.subtitle.Format(L"%c:", letter);
        g.key.Format(L"Volume Serial Number|%c", letter);
        CString prop;
        prop.Format(L"Volume %c: Serial", letter);
        // Same preference as the card: boot sector first, the file system's answer second.
        const CString onDisk = Driver(drv, L"Volume", CString(prop.Left(9)) + L" Boot Sector Serial");
        g.reference = onDisk.IsEmpty() ? Driver(drv, L"Volume", prop) : onDisk;
        if (!drv.empty())
        {
            AddReading(g, L"Kernel: boot sector", onDisk, L"not read");
            AddReading(g, L"Kernel: file system query", Driver(drv, L"Volume", prop), L"not reported");
        }
        AddReading(g, L"Boot sector (user mode)", BootSectorVolumeSerial(letter), L"unsupported file system or no access");

        DWORD serial = 0;
        if (GetVolumeInformationW(root, nullptr, 0, &serial, nullptr, nullptr, nullptr, 0))
        {
            CString s;
            s.Format(L"%04X-%04X", HIWORD(serial), LOWORD(serial));
            AddReading(g, L"Win32 GetVolumeInformation", s);
        }
        else
            AddNote(g, L"Win32 GetVolumeInformation", L"call failed");

        AddReading(g, L"Native NtQueryVolumeInformationFile", NativeVolumeSerial(letter), L"call failed");

        CString dev;
        dev.Format(L"%c:", letter);
        AddReading(g, L"WMI Win32_LogicalDisk", Lookup(logicalDisks, 0, dev, 1), haveCim ? L"drive not listed" : L"WMI unavailable");

        AddReading(g, L"FSCTL_GET_NTFS_VOLUME_DATA", Routes::NtfsVolumeSerial(letter), L"not NTFS or no access");

        // Win32_Volume reports the 32-bit serial as a decimal number.
        CString decimal = Lookup(volumeClass, 0, dev, 1), fromVolume;
        if (!decimal.IsEmpty())
        {
            const DWORD v = static_cast<DWORD>(_wtoi64(decimal));
            fromVolume.Format(L"%04X-%04X", HIWORD(v), LOWORD(v));
        }
        AddReading(g, L"WMI Win32_Volume", fromVolume, haveCim ? L"volume not listed" : L"WMI unavailable");
        AddReading(g, L"vol command (cmd.exe)", Routes::VolCommandSerial(letter), L"no output");
        groups.push_back(std::move(g));
    }

    // ---- MachineGuid
    {
        SourceGroup g;
        g.title = L"MachineGuid";
        g.subtitle = L"Windows installation identifier";
        g.reference = Driver(drv, L"Windows", L"MachineGuid");
        AddReading(g, L"Native NtQueryValueKey", Routes::NativeRegString(L"\\Registry\\Machine\\SOFTWARE\\Microsoft\\Cryptography", L"MachineGuid"), L"key not found");
        AddReading(g, L"Registry RegGetValue", RegString(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Cryptography", L"MachineGuid"), L"key not found");
        AddReading(g, L"WMI StdRegProv", haveCim ? cim.RegString(L"SOFTWARE\\Microsoft\\Cryptography", L"MachineGuid") : CString(), L"WMI unavailable");
        AddReading(g, L"reg.exe query (process)", Routes::RegQueryCommand(L"SOFTWARE\\Microsoft\\Cryptography", L"MachineGuid"), L"no output");
        AddReading(g, L"PowerShell Get-ItemProperty", psValue(L"guid"), psNote);
        groups.push_back(std::move(g));
    }

    // ---- Computer name
    {
        SourceGroup g;
        g.title = L"Computer Name";
        g.subtitle = L"NetBIOS / DNS";
        g.reference = Driver(drv, L"Windows", L"Computer Name");

        wchar_t name[MAX_COMPUTERNAME_LENGTH + 1] = {};
        DWORD len = _countof(name);
        AddReading(g, L"Win32 GetComputerName", GetComputerNameW(name, &len) ? CString(name) : CString());

        wchar_t dns[256] = {};
        len = _countof(dns);
        AddReading(g, L"Win32 GetComputerNameEx (DNS host)", GetComputerNameExW(ComputerNameDnsHostname, dns, &len) ? CString(dns) : CString());

        wchar_t env[256] = {};
        AddReading(g, L"Environment %COMPUTERNAME%", GetEnvironmentVariableW(L"COMPUTERNAME", env, _countof(env)) ? CString(env) : CString());
        AddReading(g, L"Registry ActiveComputerName",
                   RegString(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\ComputerName\\ActiveComputerName", L"ComputerName"));
        AddReading(g, L"Registry ComputerName (pending rename)",
                   RegString(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\ComputerName\\ComputerName", L"ComputerName"));
        AddReading(g, L"WMI Win32_ComputerSystem", First(compSys, 0), haveCim ? L"no value returned" : L"WMI unavailable");

        AddReading(g, L"Native NtQueryValueKey (ActiveComputerName)",
                   Routes::NativeRegString(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Control\\ComputerName\\ActiveComputerName", L"ComputerName"),
                   L"key not found");

        wchar_t physical[256] = {};
        len = _countof(physical);
        AddReading(g, L"Win32 GetComputerNameEx (physical NetBIOS)",
                   GetComputerNameExW(ComputerNamePhysicalNetBIOS, physical, &len) ? CString(physical) : CString());

        CString sockHost;
        WSADATA wsa = {};
        if (WSAStartup(MAKEWORD(2, 2), &wsa) == 0)
        {
            char host[256] = {};
            if (gethostname(host, sizeof(host)) == 0)
                sockHost = host;
            WSACleanup();
        }
        AddReading(g, L"Winsock gethostname", sockHost);
        AddReading(g, L"hostname command (process)", Routes::HostnameCommand(), L"no output");
        AddReading(g, L"PowerShell [Environment]::MachineName", psValue(L"name"), psNote);
        groups.push_back(std::move(g));
    }

    // ---- MAC addresses: current and permanent, per adapter
    {
        // IPv4 adapter table: a second, older API that reports the same hardware address.
        std::map<std::wstring, CString> infoMac;
        ULONG size = 0;
        GetAdaptersInfo(nullptr, &size);
        if (size)
        {
            std::vector<BYTE> buf(size);
            if (GetAdaptersInfo(reinterpret_cast<PIP_ADAPTER_INFO>(buf.data()), &size) == NO_ERROR)
                for (auto* a = reinterpret_cast<PIP_ADAPTER_INFO>(buf.data()); a; a = a->Next)
                    if (a->AddressLength == 6)
                        infoMac[CString(a->AdapterName).GetString()] = Hex(a->Address, 6, L'-');
        }

        for (const Adapter& a : EnumAdapters())
        {
            const CString shortName = a.name.Left(40);   // the driver truncates names to 40 characters
            const CString subtitle = a.description.IsEmpty() ? a.name : a.name + L"  \x2022  " + a.description;

            SourceGroup cur;
            cur.key = L"MAC Address|" + shortName;
            cur.title = L"MAC Address (current)";
            cur.subtitle = subtitle;
            cur.reference = Driver(drv, L"Network", shortName + L" Current MAC");
            AddReading(cur, L"Win32 GetAdaptersAddresses", a.mac);
            auto it = infoMac.find(a.guid.GetString());
            AddReading(cur, L"Win32 GetAdaptersInfo", it != infoMac.end() ? it->second : CString(), L"adapter has no IPv4 entry");
            AddReading(cur, L"NDIS OID_802_3_CURRENT_ADDRESS (IOCTL)", NdisMac(a.guid, 0x01010102), L"device not reachable");
            AddReading(cur, L"WMI Win32_NetworkAdapter", Lookup(nics, 0, a.name, 1), haveCim ? L"adapter not listed" : L"WMI unavailable");

            CString ifCurrent, ifPermanent;
            for (const Routes::IfRow& r : ifRows)
                if (r.guid.CompareNoCase(a.guid) == 0)
                {
                    ifCurrent = r.current;
                    ifPermanent = r.permanent;
                    break;
                }
            AddReading(cur, L"Win32 GetIfTable2", ifCurrent, L"interface not listed");
            AddReading(cur, L"WMI Win32_NetworkAdapterConfiguration", Lookup(nicConfig, 0, a.guid, 1), haveCim ? L"adapter has no IP configuration" : L"WMI unavailable");
            auto gm = getmac.find(CString(a.guid).MakeUpper());
            AddReading(cur, L"getmac command (process)", gm != getmac.end() ? gm->second : CString(), L"adapter not listed (disconnected?)");
            AddReading(cur, L"PowerShell Get-NetAdapter", psValue(L"mac|" + a.name), psNote);
            const CString nicOverride = RegNetworkAddressOverride(a.guid);
            AddReading(cur, L"Registry NetworkAddress override", nicOverride, L"no override set");
            groups.push_back(std::move(cur));

            SourceGroup perm;
            perm.key = L"MAC Address|" + shortName;
            perm.title = L"MAC Address (permanent)";
            perm.subtitle = subtitle;
            perm.reference = Driver(drv, L"Network", shortName + L" Permanent MAC");
            AddReading(perm, L"NDIS OID_802_3_PERMANENT_ADDRESS (IOCTL)", NdisMac(a.guid, 0x01010101), L"device not reachable");
            AddReading(perm, L"WMI MSFT_NetAdapter.PermanentAddress", Lookup(netAdapters, 0, a.name, 1), haveNet ? L"adapter not listed" : L"WMI unavailable");
            AddReading(perm, L"Win32 GetIfTable2 (permanent)", ifPermanent, L"interface not listed");
            AddReading(perm, L"PowerShell Get-NetAdapter (permanent)", psValue(L"perm|" + a.name), psNote);
            groups.push_back(std::move(perm));
        }
    }

    // ---- Windows Product ID
    {
        SourceGroup g;
        g.title = L"Windows Product ID";
        g.subtitle = L"System information identifier";
        g.reference = Driver(drv, L"Windows", L"Product ID");
        AddReading(g, L"Native NtQueryValueKey", Routes::NativeRegString(L"\\Registry\\Machine\\SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"ProductId"), L"key not found");
        AddReading(g, L"Registry RegGetValue", RegString(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"ProductId"), L"key not found");
        AddReading(g, L"WMI StdRegProv", haveCim ? cim.RegString(L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"ProductId") : CString(), L"WMI unavailable");
        AddReading(g, L"reg.exe query (process)", Routes::RegQueryCommand(L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"ProductId"), L"no output");
        AddReading(g, L"PowerShell Get-ItemProperty", psValue(L"pid"), psNote);
        AddReading(g, L"WMI Win32_OperatingSystem.SerialNumber", First(os, 0), haveCim ? L"no value returned" : L"WMI unavailable");
        groups.push_back(std::move(g));
    }

    // ---- Motherboard serial
    {
        SourceGroup g;
        g.title = L"Motherboard";
        g.subtitle = L"Baseboard serial number";
        g.reference = Driver(drv, L"Motherboard", L"Serial Number");
        AddReading(g, L"WMI Win32_BaseBoard", First(baseboard, 0), haveCim ? L"no value returned" : L"WMI unavailable");
        AddReading(g, L"SMBIOS table (GetSystemFirmwareTable)", smbios.boardSerial, smbios.ok ? L"field empty" : L"firmware table unavailable");
        AddReading(g, L"SMBIOS table (WMI MSSmBios_RawSMBiosTables)", smbiosWmi.boardSerial, smbiosWmi.ok ? L"field empty" : L"raw table unavailable");
        AddReading(g, L"PowerShell Get-CimInstance", psValue(L"board"), psNote);
        groups.push_back(std::move(g));
    }

    // ---- System UUID
    {
        SourceGroup g;
        g.title = L"System (UUID)";
        g.subtitle = L"SMBIOS system UUID";
        g.reference = Driver(drv, L"System", L"UUID");
        AddReading(g, L"WMI Win32_ComputerSystemProduct", First(product, 0), haveCim ? L"no value returned" : L"WMI unavailable");
        AddReading(g, L"SMBIOS table (GetSystemFirmwareTable)", smbios.systemUuid, smbios.ok ? L"field empty" : L"firmware table unavailable");
        AddReading(g, L"SMBIOS table (WMI MSSmBios_RawSMBiosTables)", smbiosWmi.systemUuid, smbiosWmi.ok ? L"field empty" : L"raw table unavailable");
        AddReading(g, L"PowerShell Get-CimInstance", psValue(L"uuid"), psNote);
        groups.push_back(std::move(g));
    }

    // ---- BIOS / system serial
    {
        SourceGroup g;
        g.title = L"BIOS";
        g.subtitle = L"System serial number";
        g.reference = Driver(drv, L"System", L"Serial Number");
        AddReading(g, L"WMI Win32_BIOS", First(bios, 0), haveCim ? L"no value returned" : L"WMI unavailable");
        AddReading(g, L"WMI Win32_ComputerSystemProduct", First(product, 1), haveCim ? L"no value returned" : L"WMI unavailable");
        AddReading(g, L"SMBIOS table (GetSystemFirmwareTable)", smbios.systemSerial, smbios.ok ? L"field empty" : L"firmware table unavailable");
        AddReading(g, L"SMBIOS table (WMI MSSmBios_RawSMBiosTables)", smbiosWmi.systemSerial, smbiosWmi.ok ? L"field empty" : L"raw table unavailable");
        AddReading(g, L"PowerShell Get-CimInstance", psValue(L"bios"), psNote);
        groups.push_back(std::move(g));
    }

    // ---- Processor ID
    {
        SourceGroup g;
        g.title = L"Processor";
        g.subtitle = L"CPUID leaf 1 (EDX:EAX)";
        g.reference = Driver(drv, L"CPU", L"CPUID Processor ID");
        AddReading(g, L"CPUID instruction (user mode)", CpuidProcessorId());
        AddReading(g, L"WMI Win32_Processor", First(cpu, 0), haveCim ? L"no value returned" : L"WMI unavailable");
        AddReading(g, L"SMBIOS table (processor record)", smbios.cpuId, smbios.ok ? L"no populated socket" : L"firmware table unavailable");
        AddReading(g, L"CPUID on every core (user mode)", Routes::CpuidProcessorIdAllCores(), L"affinity change refused");
        AddReading(g, L"PowerShell Get-CimInstance", psValue(L"cpu"), psNote);
        groups.push_back(std::move(g));
    }

    // ---- Physical disks: every disk the driver saw, plus any the user-mode probe can open
    std::set<int> disks;
    for (const HwidEntry& e : drv)
    {
        int n = -1;
        if (e.category == L"Disk" && swscanf_s(e.property, L"Disk %d ", &n) == 1 && n >= 0)
            disks.insert(n);
    }
    for (int n = 0; n < 16; ++n)
    {
        CString path;
        path.Format(L"\\\\.\\PhysicalDrive%d", n);
        Handle probe(CreateFileW(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr));
        if (probe.ok())
            disks.insert(n);
    }

    for (int n : disks)
    {
        auto prop = [n](LPCWSTR suffix) { CString p; p.Format(L"Disk %d %s", n, suffix); return p; };

        SourceGroup g;
        g.title.Format(L"Physical Disk %d", n);
        // Same preference as the card: raw IDENTIFY first, storage descriptor last.
        g.reference = Driver(drv, L"Disk", prop(L"NVMe Serial"));
        if (g.reference.IsEmpty()) g.reference = Driver(drv, L"Disk", prop(L"ATA Serial"));
        if (g.reference.IsEmpty()) g.reference = Driver(drv, L"Disk", prop(L"Serial"));

        // What the kernel driver itself got from each of its routes.
        const CString kDescriptor = Driver(drv, L"Disk", prop(L"Serial"));
        const CString kNvme = Driver(drv, L"Disk", prop(L"NVMe Serial"));
        const CString kAta = Driver(drv, L"Disk", prop(L"ATA Serial"));
        if (!drv.empty())
        {
            AddReading(g, L"Kernel: storage descriptor", kDescriptor, L"not reported");
            if (!kNvme.IsEmpty()) AddReading(g, L"Kernel: NVMe IDENTIFY", kNvme);
            if (!kAta.IsEmpty())  AddReading(g, L"Kernel: ATA IDENTIFY", kAta);
        }

        DiskDevice dev = OpenDisk(n);
        STORAGE_BUS_TYPE bus = BusTypeUnknown;
        if (dev.h.ok())
        {
            CString serial, vendor, productId;
            bus = QueryDescriptor(dev.h.h, serial, vendor, productId);
            AddReading(g, L"IOCTL_STORAGE_QUERY_PROPERTY (user mode)", serial, L"descriptor has no serial");

            if (bus == BusTypeNvme)
            {
                std::vector<BYTE> data;
                if (NvmeIdentifyController(dev.h.h, data))
                    AddReading(g, L"NVMe IDENTIFY controller (user mode)", AnsiField(data.data() + 4, 20, false));
                else
                    AddNote(g, L"NVMe IDENTIFY controller (user mode)", L"IOCTL failed");
            }
            else
            {
                BYTE id[512];
                if (dev.canWrite && AtaIdentify(dev.h.h, id))
                    AddReading(g, L"ATA IDENTIFY pass-through (user mode)", AnsiField(id + 20, 20, true));
                else
                    AddNote(g, L"ATA IDENTIFY pass-through (user mode)", dev.canWrite ? L"IOCTL failed (not an ATA device?)" : L"needs write access to the device");

                if (dev.canWrite && SmartIdentify(dev.h.h, n, id))
                    AddReading(g, L"SMART_RCV_DRIVE_DATA (user mode)", AnsiField(id + 20, 20, true));
                else
                    AddNote(g, L"SMART_RCV_DRIVE_DATA (user mode)", L"not supported by this device");
            }

            // SCSI-level routes: INQUIRY unit serial (VPD 0x80), and ATA IDENTIFY wrapped in SCSI (SAT).
            if (dev.canWrite)
            {
                AddReading(g, L"SCSI INQUIRY VPD 0x80 (user mode)", Routes::ScsiInquirySerial(dev.h.h), L"not supported by this device");
                if (bus != BusTypeNvme)
                    AddReading(g, L"SAT ATA PASS-THROUGH(12) (user mode)", Routes::SatIdentifySerial(dev.h.h), L"not supported by this device");
            }
            else
                AddNote(g, L"SCSI INQUIRY VPD 0x80 (user mode)", L"needs write access to the device");

            // The device-ID descriptor is a combined string (vendor + model + serial...): matched by substring.
            SourceReading ids;
            ids.method = L"Storage device-ID descriptor (user mode)";
            ids.value = Routes::StorageDeviceIdText(dev.h.h);
            ids.partial = true;
            if (ids.value.IsEmpty())
                ids.note = L"no ASCII identifiers";
            g.readings.push_back(ids);

            g.subtitle = Trimmed(CString(bus == BusTypeNvme ? L"NVMe" : bus == BusTypeSata ? L"SATA" : bus == BusTypeUsb ? L"USB" :
                                         bus == BusTypeAta ? L"ATA" : bus == BusTypeScsi ? L"SCSI" : bus == BusTypeRAID ? L"RAID" : L"") +
                                 L"  \x2022  " + Trimmed(vendor + L" " + productId));
            g.subtitle.TrimLeft(L" \x2022");
        }
        else
            AddNote(g, L"IOCTL_STORAGE_QUERY_PROPERTY (user mode)", L"cannot open the physical drive");

        CString idx;
        idx.Format(L"%d", n);
        AddReading(g, L"WMI MSFT_PhysicalDisk", Lookup(physDisks, 0, idx, 1), haveStorage ? L"disk not listed" : L"Storage namespace unavailable");
        AddReading(g, L"WMI Win32_DiskDrive", Lookup(diskDrives, 0, idx, 1), haveCim ? L"disk not listed" : L"WMI unavailable");
        CString tag;
        tag.Format(L"\\\\.\\PHYSICALDRIVE%d", n);
        AddReading(g, L"WMI Win32_PhysicalMedia", Lookup(media, 0, tag, 1), haveCim ? L"disk not listed" : L"WMI unavailable");
        AddReading(g, L"PowerShell Get-PhysicalDisk", psValue(L"disk" + idx), psNote);

        if (g.subtitle.IsEmpty())
        {
            const CString bus2 = Driver(drv, L"Disk", prop(L"Bus"));
            CString model = Driver(drv, L"Disk", prop(L"Product"));
            if (model.IsEmpty()) model = Driver(drv, L"Disk", prop(L"NVMe Model"));
            g.subtitle = bus2.IsEmpty() ? model : (model.IsEmpty() ? bus2 : bus2 + L"  \x2022  " + model);
        }
        groups.push_back(std::move(g));
    }

    for (SourceGroup& g : groups)
        if (g.key.IsEmpty())
            g.key = g.title;
    return groups;
}
