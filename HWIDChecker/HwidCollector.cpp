#include "HwidCollector.h"

#include <atlbase.h>
#include <comdef.h>
#include <Wbemidl.h>
#include <winsock2.h>
#include <iphlpapi.h>
#include <algorithm>
#include <functional>
#include <initializer_list>
#include <random>
#include <set>

#pragma comment(lib, "wbemuuid.lib")
#pragma comment(lib, "iphlpapi.lib")

namespace
{
    // ---------------------------------------------------------------- helpers

    CString Clean(CString s)
    {
        s.Trim();
        return s.IsEmpty() ? CString(L"(empty)") : s;
    }

    // Converts a WMI SAFEARRAY of character codes (used by WmiMonitorID) into text.
    CString CharArrayToString(SAFEARRAY* arr)
    {
        CString out;
        LONG lo = 0, hi = -1;
        if (FAILED(SafeArrayGetLBound(arr, 1, &lo)) || FAILED(SafeArrayGetUBound(arr, 1, &hi)))
            return out;

        VARTYPE vt = VT_EMPTY;
        SafeArrayGetVartype(arr, &vt);

        for (LONG i = lo; i <= hi; ++i)
        {
            LONG code = 0;
            switch (vt)
            {
            case VT_I4:  { LONG v = 0;   SafeArrayGetElement(arr, &i, &v); code = v; break; }
            case VT_UI4: { ULONG v = 0;  SafeArrayGetElement(arr, &i, &v); code = static_cast<LONG>(v); break; }
            case VT_I2:  { SHORT v = 0;  SafeArrayGetElement(arr, &i, &v); code = v; break; }
            case VT_UI2: { USHORT v = 0; SafeArrayGetElement(arr, &i, &v); code = v; break; }
            case VT_UI1: { BYTE v = 0;   SafeArrayGetElement(arr, &i, &v); code = v; break; }
            default: return out;
            }
            if (code == 0)
                break;
            out.AppendChar(static_cast<wchar_t>(code));
        }
        return out;
    }

    CString VariantToString(const VARIANT& v)
    {
        if (v.vt == VT_NULL || v.vt == VT_EMPTY)
            return L"(null)";
        if (v.vt == VT_BSTR)
            return Clean(v.bstrVal);
        if (v.vt & VT_ARRAY)
            return Clean(CharArrayToString(v.parray));

        CComVariant copy;
        if (SUCCEEDED(copy.ChangeType(VT_BSTR, &v)))
            return Clean(copy.bstrVal);
        return L"(unsupported)";
    }

    // ---------------------------------------------------------------- WMI

    class WmiSession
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

        // Runs a WQL query; calls onRow(rowIndex, values) for each result with the
        // requested properties converted to strings, in the same order.
        void Query(LPCWSTR wql, std::initializer_list<LPCWSTR> props,
                   const std::function<void(int, const std::vector<CString>&)>& onRow)
        {
            if (!m_svc)
                return;

            CComPtr<IEnumWbemClassObject> en;
            if (FAILED(m_svc->ExecQuery(CComBSTR(L"WQL"), CComBSTR(wql),
                                        WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY, nullptr, &en)))
                return;

            int index = 0;
            for (;;)
            {
                CComPtr<IWbemClassObject> obj;
                ULONG returned = 0;
                if (en->Next(WBEM_INFINITE, 1, &obj, &returned) != S_OK || returned == 0)
                    break;

                std::vector<CString> values;
                for (LPCWSTR p : props)
                {
                    CComVariant v;
                    values.push_back(SUCCEEDED(obj->Get(p, 0, &v, nullptr, nullptr))
                                         ? VariantToString(v) : CString(L"(n/a)"));
                }
                onRow(index++, values);
            }
        }

    private:
        CComPtr<IWbemServices> m_svc;
    };

    // ---------------------------------------------------------------- collectors

    void Add(std::vector<HwidEntry>& out, LPCWSTR cat, const CString& prop, const CString& val)
    {
        out.push_back({ cat, prop, val });
    }

    CString Indexed(LPCWSTR prefix, int i, LPCWSTR suffix)
    {
        CString s;
        s.Format(L"%s %d %s", prefix, i, suffix);
        return s;
    }

    void CollectWmi(std::vector<HwidEntry>& out)
    {
        WmiSession cim;
        if (!cim.Connect(L"ROOT\\CIMV2"))
        {
            Add(out, L"WMI", L"Error", L"Could not connect to ROOT\\CIMV2");
            return;
        }

        cim.Query(L"SELECT UUID, IdentifyingNumber, Vendor, Name FROM Win32_ComputerSystemProduct",
                  { L"UUID", L"IdentifyingNumber", L"Vendor", L"Name" },
                  [&](int, const std::vector<CString>& v) {
                      Add(out, L"System", L"SMBIOS UUID", v[0]);
                      Add(out, L"System", L"Serial Number", v[1]);
                      Add(out, L"System", L"Vendor", v[2]);
                      Add(out, L"System", L"Model", v[3]);
                  });

        cim.Query(L"SELECT Manufacturer, Product, SerialNumber, Version FROM Win32_BaseBoard",
                  { L"Manufacturer", L"Product", L"SerialNumber", L"Version" },
                  [&](int, const std::vector<CString>& v) {
                      Add(out, L"Motherboard", L"Manufacturer", v[0]);
                      Add(out, L"Motherboard", L"Product", v[1]);
                      Add(out, L"Motherboard", L"Serial Number", v[2]);
                      Add(out, L"Motherboard", L"Version", v[3]);
                  });

        cim.Query(L"SELECT Manufacturer, SerialNumber, SMBIOSBIOSVersion, ReleaseDate FROM Win32_BIOS",
                  { L"Manufacturer", L"SerialNumber", L"SMBIOSBIOSVersion", L"ReleaseDate" },
                  [&](int, const std::vector<CString>& v) {
                      Add(out, L"BIOS", L"Vendor", v[0]);
                      Add(out, L"BIOS", L"Serial Number", v[1]);
                      Add(out, L"BIOS", L"Version", v[2]);
                      Add(out, L"BIOS", L"Release Date", v[3]);
                  });

        cim.Query(L"SELECT SerialNumber, SMBIOSAssetTag FROM Win32_SystemEnclosure",
                  { L"SerialNumber", L"SMBIOSAssetTag" },
                  [&](int i, const std::vector<CString>& v) {
                      Add(out, L"Chassis", Indexed(L"Chassis", i, L"Serial"), v[0]);
                      Add(out, L"Chassis", Indexed(L"Chassis", i, L"Asset Tag"), v[1]);
                  });

        cim.Query(L"SELECT Name, ProcessorId FROM Win32_Processor",
                  { L"Name", L"ProcessorId" },
                  [&](int i, const std::vector<CString>& v) {
                      Add(out, L"CPU", Indexed(L"CPU", i, L"Name"), v[0]);
                      Add(out, L"CPU", Indexed(L"CPU", i, L"Processor ID"), v[1]);
                  });

        cim.Query(L"SELECT Index, Model, SerialNumber, PNPDeviceID FROM Win32_DiskDrive",
                  { L"Index", L"Model", L"SerialNumber", L"PNPDeviceID" },
                  [&](int, const std::vector<CString>& v) {
                      CString prefix = L"Disk " + v[0];
                      Add(out, L"Disk", prefix + L" Model", v[1]);
                      Add(out, L"Disk", prefix + L" Serial", v[2]);
                      Add(out, L"Disk", prefix + L" PNP ID", v[3]);
                  });

        cim.Query(L"SELECT BankLabel, DeviceLocator, Manufacturer, PartNumber, SerialNumber FROM Win32_PhysicalMemory",
                  { L"DeviceLocator", L"Manufacturer", L"PartNumber", L"SerialNumber" },
                  [&](int i, const std::vector<CString>& v) {
                      CString prefix = Indexed(L"RAM", i, L"");
                      prefix.Trim();
                      Add(out, L"Memory", prefix + L" Slot", v[0]);
                      Add(out, L"Memory", prefix + L" Manufacturer", v[1]);
                      Add(out, L"Memory", prefix + L" Part Number", v[2]);
                      Add(out, L"Memory", prefix + L" Serial", v[3]);
                  });

        cim.Query(L"SELECT Name, PNPDeviceID FROM Win32_VideoController",
                  { L"Name", L"PNPDeviceID" },
                  [&](int i, const std::vector<CString>& v) {
                      Add(out, L"GPU", Indexed(L"GPU", i, L"Name"), v[0]);
                      Add(out, L"GPU", Indexed(L"GPU", i, L"PNP ID"), v[1]);
                  });

        WmiSession wmi;
        if (wmi.Connect(L"ROOT\\WMI"))
        {
            wmi.Query(L"SELECT ManufacturerName, UserFriendlyName, SerialNumberID FROM WmiMonitorID",
                      { L"ManufacturerName", L"UserFriendlyName", L"SerialNumberID" },
                      [&](int i, const std::vector<CString>& v) {
                          Add(out, L"Monitor", Indexed(L"Monitor", i, L"Manufacturer"), v[0]);
                          Add(out, L"Monitor", Indexed(L"Monitor", i, L"Name"), v[1]);
                          Add(out, L"Monitor", Indexed(L"Monitor", i, L"Serial"), v[2]);
                      });
        }
    }

    void CollectVolumes(std::vector<HwidEntry>& out)
    {
        DWORD mask = GetLogicalDrives();
        for (wchar_t letter = L'A'; letter <= L'Z'; ++letter)
        {
            if (!(mask & (1u << (letter - L'A'))))
                continue;

            wchar_t root[] = { letter, L':', L'\\', 0 };
            if (GetDriveTypeW(root) != DRIVE_FIXED)
                continue;

            DWORD serial = 0;
            wchar_t label[MAX_PATH + 1] = {};
            if (!GetVolumeInformationW(root, label, MAX_PATH, &serial, nullptr, nullptr, nullptr, 0))
                continue;

            CString prop, val;
            prop.Format(L"Volume %c: Serial", letter);
            val.Format(L"%04X-%04X", HIWORD(serial), LOWORD(serial));
            Add(out, L"Volume", prop, val);
        }
    }

    void CollectNetwork(std::vector<HwidEntry>& out)
    {
        ULONG size = 16 * 1024;
        std::vector<BYTE> buf;
        ULONG rc = ERROR_BUFFER_OVERFLOW;
        for (int attempt = 0; attempt < 3 && rc == ERROR_BUFFER_OVERFLOW; ++attempt)
        {
            buf.resize(size);
            rc = GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER,
                                      nullptr, reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buf.data()), &size);
        }
        if (rc != NO_ERROR)
        {
            Add(out, L"Network", L"Error", L"GetAdaptersAddresses failed");
            return;
        }

        for (auto* a = reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buf.data()); a; a = a->Next)
        {
            if (a->IfType == IF_TYPE_SOFTWARE_LOOPBACK || a->PhysicalAddressLength == 0)
                continue;

            CString mac;
            for (ULONG i = 0; i < a->PhysicalAddressLength; ++i)
            {
                CString part;
                part.Format(i ? L"-%02X" : L"%02X", a->PhysicalAddress[i]);
                mac += part;
            }
            Add(out, L"Network", CString(a->FriendlyName) + L" MAC", mac);
        }
    }

    CString ReadRegString(HKEY root, LPCWSTR subKey, LPCWSTR value)
    {
        wchar_t data[512] = {};
        DWORD size = sizeof(data);
        LSTATUS rc = RegGetValueW(root, subKey, value, RRF_RT_REG_SZ | RRF_SUBKEY_WOW6464KEY, nullptr, data, &size);
        return rc == ERROR_SUCCESS ? Clean(data) : CString(L"(not found)");
    }

    void CollectWindows(std::vector<HwidEntry>& out)
    {
        wchar_t name[MAX_COMPUTERNAME_LENGTH + 1] = {};
        DWORD len = _countof(name);
        Add(out, L"Windows", L"Computer Name", GetComputerNameW(name, &len) ? CString(name) : CString(L"(n/a)"));

        Add(out, L"Windows", L"Machine GUID",
            ReadRegString(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Cryptography", L"MachineGuid"));
        Add(out, L"Windows", L"Product ID",
            ReadRegString(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"ProductId"));
        Add(out, L"Windows", L"SQM Machine ID",
            ReadRegString(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\SQMClient", L"MachineId"));

        HW_PROFILE_INFOW profile = {};
        Add(out, L"Windows", L"HW Profile GUID",
            GetCurrentHwProfileW(&profile) ? CString(profile.szHwProfileGuid) : CString(L"(n/a)"));
    }
}

std::vector<HwidEntry> CollectHwid()
{
    std::vector<HwidEntry> out;
    CollectWmi(out);
    CollectVolumes(out);
    CollectNetwork(out);
    CollectWindows(out);
    return out;
}

// ==================================================================== cards

namespace
{
    const wchar_t kSep[] = L"  \x2022  ";   // "  •  "

    CString Join(std::initializer_list<CString> parts)
    {
        CString out;
        for (const CString& p : parts)
        {
            if (p.IsEmpty() || p[0] == L'(')   // skip empty and "(n/a)"-style placeholders
                continue;
            if (!out.IsEmpty())
                out += kSep;
            out += p;
        }
        return out;
    }

    void AddId(std::vector<Identifier>& out, const CString& title, const CString& subtitle, const CString& value,
               ValueKind kind, const CString& origin = CString())
    {
        out.push_back({ title, subtitle, value, kind, origin });
    }

    // Origin labels: which layer produced the value, and by which call.
    CString Kernel(LPCWSTR how) { return CString(L"Kernel driver") + kSep + how; }
    CString User(LPCWSTR how)   { return CString(L"User mode") + kSep + how; }

    // All mounted drives that report volume information (fixed, removable, network, ...).
    void CardsVolumes(std::vector<Identifier>& out)
    {
        const DWORD mask = GetLogicalDrives();
        for (wchar_t letter = L'A'; letter <= L'Z'; ++letter)
        {
            if (!(mask & (1u << (letter - L'A'))))
                continue;

            wchar_t root[] = { letter, L':', L'\\', 0 };
            DWORD serial = 0;
            wchar_t label[MAX_PATH + 1] = {};
            wchar_t fs[MAX_PATH + 1] = {};
            if (!GetVolumeInformationW(root, label, MAX_PATH, &serial, nullptr, nullptr, fs, MAX_PATH))
                continue;

            CString drive, size, value;
            drive.Format(L"%c:", letter);
            ULARGE_INTEGER total = {};
            if (GetDiskFreeSpaceExW(root, nullptr, &total, nullptr))
                size.Format(L"%llu GB", total.QuadPart >> 30);
            value.Format(L"%04X-%04X", HIWORD(serial), LOWORD(serial));

            AddId(out, L"Volume Serial Number", Join({ drive, CString(fs), size, CString(label) }), value, ValueKind::Hex,
                  User(L"GetVolumeInformation"));
        }
    }

    void CardsWindows(std::vector<Identifier>& out)
    {
        AddId(out, L"MachineGuid", L"Windows installation identifier",
              ReadRegString(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Cryptography", L"MachineGuid"), ValueKind::Guid,
              User(L"registry RegGetValue"));

        wchar_t name[MAX_COMPUTERNAME_LENGTH + 1] = {};
        DWORD len = _countof(name);
        AddId(out, L"Computer Name", Join({ L"NetBIOS / DNS", L"Restart required" }),
              GetComputerNameW(name, &len) ? CString(name) : CString(L"(n/a)"), ValueKind::ComputerName,
              User(L"GetComputerName"));
    }

    // Physical Ethernet / Wi-Fi adapters.
    void CardsNetwork(std::vector<Identifier>& out)
    {
        ULONG size = 16 * 1024;
        std::vector<BYTE> buf;
        ULONG rc = ERROR_BUFFER_OVERFLOW;
        for (int attempt = 0; attempt < 3 && rc == ERROR_BUFFER_OVERFLOW; ++attempt)
        {
            buf.resize(size);
            rc = GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER,
                                      nullptr, reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buf.data()), &size);
        }
        if (rc != NO_ERROR)
            return;

        for (auto* a = reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buf.data()); a; a = a->Next)
        {
            if ((a->IfType != IF_TYPE_ETHERNET_CSMACD && a->IfType != IF_TYPE_IEEE80211) || a->PhysicalAddressLength != 6)
                continue;

            CString mac;
            for (ULONG i = 0; i < a->PhysicalAddressLength; ++i)
                mac.AppendFormat(i ? L"-%02X" : L"%02X", a->PhysicalAddress[i]);

            AddId(out, L"MAC Address", Join({ CString(a->FriendlyName), CString(a->Description) }), mac, ValueKind::Mac,
                  User(L"GetAdaptersAddresses"));
        }
    }

    CString BusTypeName(int bus)
    {
        switch (bus)
        {
        case 1:  return L"SCSI";
        case 2:  return L"ATAPI";
        case 3:  return L"ATA";
        case 4:  return L"IEEE 1394";
        case 6:  return L"Fibre Channel";
        case 7:  return L"USB";
        case 8:  return L"RAID";
        case 9:  return L"iSCSI";
        case 10: return L"SAS";
        case 11: return L"SATA";
        case 12: return L"SD";
        case 13: return L"MMC";
        case 15: return L"File Backed Virtual";
        case 16: return L"Storage Spaces";
        case 17: return L"NVMe";
        default: return L"";
        }
    }

    void CardsFirmware(std::vector<Identifier>& out)
    {
        WmiSession cim;
        if (!cim.Connect(L"ROOT\\CIMV2"))
            return;

        cim.Query(L"SELECT Manufacturer, Product, SerialNumber FROM Win32_BaseBoard",
                  { L"Manufacturer", L"Product", L"SerialNumber" },
                  [&](int, const std::vector<CString>& v) {
                      AddId(out, L"Motherboard", Join({ v[0], v[1] }), v[2], ValueKind::Serial, User(L"WMI Win32_BaseBoard"));
                  });

        cim.Query(L"SELECT UUID, Vendor, Name FROM Win32_ComputerSystemProduct",
                  { L"UUID", L"Vendor", L"Name" },
                  [&](int, const std::vector<CString>& v) {
                      AddId(out, L"System (UUID)", Join({ v[1], v[2] }), v[0], ValueKind::Guid,
                            User(L"WMI Win32_ComputerSystemProduct"));
                  });

        cim.Query(L"SELECT Manufacturer, SerialNumber, SMBIOSMajorVersion, SMBIOSMinorVersion FROM Win32_BIOS",
                  { L"Manufacturer", L"SerialNumber", L"SMBIOSMajorVersion", L"SMBIOSMinorVersion" },
                  [&](int, const std::vector<CString>& v) {
                      CString smbios;
                      if (v[2][0] != L'(')
                          smbios.Format(L"SMBIOS %s.%s", v[2].GetString(), v[3][0] != L'(' ? v[3].GetString() : L"0");
                      AddId(out, L"BIOS", Join({ v[0], smbios }), v[1], ValueKind::Serial, User(L"WMI Win32_BIOS"));
                  });

        cim.Query(L"SELECT Name, ProcessorId FROM Win32_Processor",
                  { L"Name", L"ProcessorId" },
                  [&](int, const std::vector<CString>& v) {
                      AddId(out, L"Processor", v[0], v[1], ValueKind::Hex, User(L"WMI Win32_Processor"));
                  });
    }

    // MSFT_PhysicalDisk reports the real bus type (SATA / NVMe / USB ...);
    // Win32_DiskDrive is the fallback when the Storage namespace is unavailable.
    void CardsDisks(std::vector<Identifier>& out)
    {
        struct Disk { int index; CString bus, model, serial; };
        std::vector<Disk> disks;
        bool fromStorage = false;

        WmiSession storage;
        if (storage.Connect(L"ROOT\\Microsoft\\Windows\\Storage"))
        {
            storage.Query(L"SELECT DeviceId, BusType, FriendlyName, SerialNumber FROM MSFT_PhysicalDisk",
                          { L"DeviceId", L"BusType", L"FriendlyName", L"SerialNumber" },
                          [&](int, const std::vector<CString>& v) {
                              disks.push_back({ _wtoi(v[0]), BusTypeName(_wtoi(v[1])), v[2], v[3] });
                          });
        }

        fromStorage = !disks.empty();
        if (disks.empty())
        {
            WmiSession cim;
            if (cim.Connect(L"ROOT\\CIMV2"))
            {
                cim.Query(L"SELECT Index, InterfaceType, Model, SerialNumber FROM Win32_DiskDrive",
                          { L"Index", L"InterfaceType", L"Model", L"SerialNumber" },
                          [&](int, const std::vector<CString>& v) {
                              disks.push_back({ _wtoi(v[0]), v[1], v[2], v[3] });
                          });
            }
        }

        std::sort(disks.begin(), disks.end(), [](const Disk& a, const Disk& b) { return a.index < b.index; });
        for (const Disk& d : disks)
        {
            CString title;
            title.Format(L"Physical Disk %d", d.index);
            AddId(out, title, Join({ d.bus, d.model }), d.serial, ValueKind::Serial,
                  User(fromStorage ? L"WMI MSFT_PhysicalDisk" : L"WMI Win32_DiskDrive"));
        }
    }
}

std::vector<Identifier> CollectIdentifiers()
{
    std::vector<Identifier> out;
    CardsVolumes(out);
    CardsWindows(out);
    CardsNetwork(out);
    AddId(out, L"Windows Product ID", L"System information identifier",
          ReadRegString(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"ProductId"),
          ValueKind::ProductId, User(L"registry RegGetValue"));
    CardsFirmware(out);
    CardsDisks(out);
    return out;
}

// ==================================================================== cards from the driver

namespace
{
    CString DrvFind(const std::vector<HwidEntry>& e, LPCWSTR category, const CString& property)
    {
        for (const HwidEntry& x : e)
            if (x.category == category && x.property == property)
                return x.value;
        return CString();
    }

    CString OrNotReported(const CString& s)
    {
        return s.IsEmpty() ? CString(L"(not reported)") : s;
    }

    // "C:  •  NTFS  •  475 GB  •  Label" - descriptive only, the serial itself comes from the driver.
    CString VolumeSubtitle(wchar_t letter)
    {
        wchar_t root[] = { letter, L':', L'\\', 0 };
        wchar_t label[MAX_PATH + 1] = {};
        wchar_t fs[MAX_PATH + 1] = {};
        GetVolumeInformationW(root, label, MAX_PATH, nullptr, nullptr, nullptr, fs, MAX_PATH);

        CString drive, size;
        drive.Format(L"%c:", letter);
        ULARGE_INTEGER total = {};
        if (GetDiskFreeSpaceExW(root, nullptr, &total, nullptr))
            size.Format(L"%llu GB", total.QuadPart >> 30);
        return Join({ drive, CString(fs), size, CString(label) });
    }
}

std::vector<Identifier> IdentifiersFromDriver(const std::vector<HwidEntry>& e)
{
    std::vector<Identifier> out;

    // Volumes: property is "Volume C: Serial", so the drive letter sits at index 7.
    // The boot-sector serial (read off the disk) wins; the file system's answer is the fallback.
    for (const HwidEntry& x : e)
        if (x.category == L"Volume" && x.property.GetLength() == 16 && x.property.Right(8) == L": Serial")
        {
            CString onDisk = DrvFind(e, L"Volume", CString(x.property.Left(9)) + L" Boot Sector Serial");   
            const bool raw = !onDisk.IsEmpty();
            AddId(out, L"Volume Serial Number", VolumeSubtitle(x.property[7]), raw ? onDisk : x.value, ValueKind::Hex,
                  Kernel(raw ? L"boot sector (ZwReadFile on the volume)" : L"ZwQueryVolumeInformationFile"));
        }

    AddId(out, L"MachineGuid", L"Windows installation identifier",
          OrNotReported(DrvFind(e, L"Windows", L"MachineGuid")), ValueKind::Guid, Kernel(L"registry (ZwQueryValueKey)"));
    AddId(out, L"Computer Name", Join({ L"NetBIOS / DNS", L"Restart required" }),
          OrNotReported(DrvFind(e, L"Windows", L"Computer Name")), ValueKind::ComputerName,
          Kernel(L"registry ActiveComputerName"));

    // Network adapters: shown with the current MAC; the permanent one goes in the subtitle.
    static const wchar_t kCurrent[] = L" Current MAC";
    for (const HwidEntry& x : e)
    {
        if (x.category != L"Network" || x.property.Right(_countof(kCurrent) - 1) != kCurrent)
            continue;
        const CString name = x.property.Left(x.property.GetLength() - (_countof(kCurrent) - 1));
        const CString permanent = DrvFind(e, L"Network", name + L" Permanent MAC");
        AddId(out, L"MAC Address",
              Join({ name, permanent.IsEmpty() ? CString() : L"Permanent " + permanent }), x.value, ValueKind::Mac,
              Kernel(L"NDIS OID_802_3_CURRENT_ADDRESS"));
    }

    AddId(out, L"Windows Product ID", L"System information identifier",
          OrNotReported(DrvFind(e, L"Windows", L"Product ID")), ValueKind::ProductId, Kernel(L"registry (ZwQueryValueKey)"));

    const CString smbios = Kernel(L"SMBIOS table (ExGetSystemFirmwareTable)");
    AddId(out, L"Motherboard",
          Join({ DrvFind(e, L"Motherboard", L"Manufacturer"), DrvFind(e, L"Motherboard", L"Product") }),
          OrNotReported(DrvFind(e, L"Motherboard", L"Serial Number")), ValueKind::Serial, smbios);
    AddId(out, L"System (UUID)",
          Join({ DrvFind(e, L"System", L"Manufacturer"), DrvFind(e, L"System", L"Product") }),
          OrNotReported(DrvFind(e, L"System", L"UUID")), ValueKind::Guid, smbios);

    const CString smbiosVersion = DrvFind(e, L"SMBIOS", L"Version");
    AddId(out, L"BIOS",
          Join({ DrvFind(e, L"BIOS", L"Vendor"), smbiosVersion.IsEmpty() ? CString() : L"SMBIOS " + smbiosVersion }),
          OrNotReported(DrvFind(e, L"System", L"Serial Number")), ValueKind::Serial, smbios);
    AddId(out, L"Processor", DrvFind(e, L"CPU", L"Brand"),
          OrNotReported(DrvFind(e, L"CPU", L"CPUID Processor ID")), ValueKind::Hex, Kernel(L"CPUID instruction"));

    // Physical disks, by number. The storage descriptor serial is preferred; the NVMe / ATA
    // IDENTIFY serials are the fallback.
    std::set<int> disks;
    for (const HwidEntry& x : e)
    {
        int n = -1;
        if (x.category == L"Disk" && swscanf_s(x.property, L"Disk %d ", &n) == 1 && n >= 0)
            disks.insert(n);
    }
    for (int n : disks)
    {
        auto prop = [n](LPCWSTR suffix) { CString p; p.Format(L"Disk %d %s", n, suffix); return p; };

        // Lowest level first: the raw IDENTIFY data from the device, then the storage descriptor.
        CString how = L"NVMe IDENTIFY";
        CString serial = DrvFind(e, L"Disk", prop(L"NVMe Serial"));
        if (serial.IsEmpty()) { serial = DrvFind(e, L"Disk", prop(L"ATA Serial")); how = L"ATA IDENTIFY"; }
        if (serial.IsEmpty()) { serial = DrvFind(e, L"Disk", prop(L"Serial"));     how = L"IOCTL_STORAGE_QUERY_PROPERTY"; }

        CString model = DrvFind(e, L"Disk", prop(L"Product"));
        if (model.IsEmpty()) model = DrvFind(e, L"Disk", prop(L"NVMe Model"));
        if (model.IsEmpty()) model = DrvFind(e, L"Disk", prop(L"ATA Model"));

        CString title;
        title.Format(L"Physical Disk %d", n);
        AddId(out, title, Join({ DrvFind(e, L"Disk", prop(L"Bus")), model }), OrNotReported(serial), ValueKind::Serial,
              Kernel(how));
    }
    return out;
}

void AddMissingVolumes(std::vector<Identifier>& ids)
{
    const CString kTitle = L"Volume Serial Number";

    std::vector<Identifier> volumes, rest;
    std::set<wchar_t> have;
    for (Identifier& id : ids)
    {
        if (id.title == kTitle)
        {
            have.insert(id.subtitle.IsEmpty() ? L'\0' : id.subtitle[0]);
            volumes.push_back(std::move(id));
        }
        else
            rest.push_back(std::move(id));
    }

    for (Identifier& id : CollectIdentifiers())
    {
        if (id.title != kTitle || id.subtitle.IsEmpty() || have.count(id.subtitle[0]))
            continue;
        wchar_t root[] = { id.subtitle[0], L':', L'\\', 0 };
        if (GetDriveTypeW(root) != DRIVE_FIXED)    // same scope as the driver: internal drives only
            continue;
        volumes.push_back(std::move(id));
    }

    std::sort(volumes.begin(), volumes.end(), [](const Identifier& a, const Identifier& b) {
        return a.subtitle.Left(1) < b.subtitle.Left(1);
    });

    ids.clear();
    ids.insert(ids.end(), std::make_move_iterator(volumes.begin()), std::make_move_iterator(volumes.end()));
    ids.insert(ids.end(), std::make_move_iterator(rest.begin()), std::make_move_iterator(rest.end()));
}

// GenerateLike is intentionally left unimplemented. The declaration is retained so
// the value-format taxonomy (ValueKind) stays documented, but this recovery/anti-spoof
// tool never fabricates look-alike identifiers, so no definition is provided.
//
// ---------------------------------------------------------------------------
// Generate* stubs: defined so the project links, but intentionally NOT implemented.
// Each returns an empty string (no value is produced). Fill in the bodies when needed.
// ---------------------------------------------------------------------------
CString GenerateVolumeSerial(const CString&)      { return CString(); }
CString GenerateMachineGuid(const CString&)       { return CString(); }
CString GenerateComputerName(const CString&)      { return CString(); }
CString GenerateMacAddress(const CString&)        { return CString(); }
CString GenerateProductId(const CString&)         { return CString(); }
CString GenerateMotherboardSerial(const CString&) { return CString(); }
CString GenerateSystemUuid(const CString&)        { return CString(); }
CString GenerateBiosSerial(const CString&)        { return CString(); }
CString GenerateProcessorId(const CString&)       { return CString(); }
CString GenerateDiskSerial(const CString&)        { return CString(); }

// Not implemented: should pick one of the generators above by title / kind.
CString GenerateChangedValue(const Identifier&)   { return CString(); }

// Not implemented: returns the identifier unchanged.
Identifier GenerateChangedIdentifier(const Identifier& original) { return original; }

// Not implemented: returns an empty list.
std::vector<Identifier> GenerateChangedIdentifiers(const std::vector<Identifier>&) { return {}; }

// REFRESH: implemented. Re-reads every current value (read-only, same as the first load).
std::vector<Identifier> RefreshIdentifiers()
{
    return CollectIdentifiers();
}

// Still declaration-only (no definition): ApplyIdentifiers, CaptureOriginalIdentifiers,
// RestoreOriginalIdentifiers, RegenerateIdentifiers.
