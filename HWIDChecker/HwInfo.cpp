#include "HwInfo.h"

#include <atlbase.h>
#include <comdef.h>
#include <Wbemidl.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include <algorithm>
#include <set>

#pragma comment(lib, "wbemuuid.lib")
#pragma comment(lib, "iphlpapi.lib")
#pragma comment(lib, "ws2_32.lib")

namespace
{
    using Rows = std::vector<std::pair<CString, CString>>;

    // ---------------------------------------------------------------- value formatting

    CString FormatBytes(unsigned long long n)
    {
        const wchar_t* unit[] = { L"B", L"KB", L"MB", L"GB", L"TB" };
        double v = static_cast<double>(n);
        int u = 0;
        while (v >= 1024.0 && u < 4) { v /= 1024.0; ++u; }
        CString s;
        if (u == 0) s.Format(L"%llu B", n);
        else        s.Format(L"%.2f %s", v, unit[u]);
        return s;
    }

    bool IsSizeProperty(const CString& name)
    {
        return name == L"Size" || name == L"Capacity" || name == L"AdapterRAM" || name == L"TotalPhysicalMemory" ||
               name == L"FreeSpace";
    }

    // 20200131000000.000000+000 -> 2020-01-31
    CString FormatCimDate(const CString& s)
    {
        if (s.GetLength() == 25 && s[14] == L'.')
        {
            bool digits = true;
            for (int i = 0; i < 14; ++i)
                if (s[i] < L'0' || s[i] > L'9') digits = false;
            if (digits)
            {
                CString out;
                out.Format(L"%s-%s-%s %s:%s:%s", (LPCWSTR)s.Left(4), (LPCWSTR)s.Mid(4, 2), (LPCWSTR)s.Mid(6, 2),
                           (LPCWSTR)s.Mid(8, 2), (LPCWSTR)s.Mid(10, 2), (LPCWSTR)s.Mid(12, 2));
                return out;
            }
        }
        return s;
    }

    bool GetArrayElement(SAFEARRAY* arr, VARTYPE vt, LONG i, long long& out)
    {
        switch (vt)
        {
        case VT_I4:  { LONG v = 0;   if (FAILED(SafeArrayGetElement(arr, &i, &v))) return false; out = v; return true; }
        case VT_UI4: { ULONG v = 0;  if (FAILED(SafeArrayGetElement(arr, &i, &v))) return false; out = v; return true; }
        case VT_I2:  { SHORT v = 0;  if (FAILED(SafeArrayGetElement(arr, &i, &v))) return false; out = v; return true; }
        case VT_UI2: { USHORT v = 0; if (FAILED(SafeArrayGetElement(arr, &i, &v))) return false; out = v; return true; }
        case VT_UI1: { BYTE v = 0;   if (FAILED(SafeArrayGetElement(arr, &i, &v))) return false; out = v; return true; }
        case VT_I8:  { LONGLONG v = 0; if (FAILED(SafeArrayGetElement(arr, &i, &v))) return false; out = v; return true; }
        }
        return false;
    }

    bool IsCharArrayProperty(const CString& name)
    {
        return name == L"ManufacturerName" || name == L"ProductCodeID" || name == L"SerialNumberID" ||
               name == L"UserFriendlyName";
    }

    CString ArrayToString(SAFEARRAY* arr, const CString& name)
    {
        LONG lo = 0, hi = -1;
        if (!arr || FAILED(SafeArrayGetLBound(arr, 1, &lo)) || FAILED(SafeArrayGetUBound(arr, 1, &hi)))
            return CString();
        VARTYPE vt = VT_EMPTY;
        SafeArrayGetVartype(arr, &vt);

        CString out;
        if (vt == VT_BSTR)
        {
            for (LONG i = lo; i <= hi; ++i)
            {
                BSTR b = nullptr;
                if (SUCCEEDED(SafeArrayGetElement(arr, &i, &b)) && b)
                {
                    if (!out.IsEmpty()) out += L", ";
                    out += b;
                    SysFreeString(b);
                }
            }
            return out;
        }

        const bool chars = IsCharArrayProperty(name);
        int shown = 0;
        for (LONG i = lo; i <= hi; ++i)
        {
            long long v = 0;
            if (!GetArrayElement(arr, vt, i, v))
                return L"(unsupported)";
            if (chars)
            {
                if (v == 0) break;
                out.AppendChar(static_cast<wchar_t>(v));
            }
            else
            {
                if (shown++ >= 32) { out += L", ..."; break; }
                CString n;
                n.Format(L"%lld", v);
                if (!out.IsEmpty()) out += L", ";
                out += n;
            }
        }
        return out;
    }

    // Returns false for values that carry no information.
    bool VariantText(const VARIANT& v, const CString& name, CString& out)
    {
        if (v.vt == VT_NULL || v.vt == VT_EMPTY)
            return false;
        if (v.vt & VT_ARRAY)
            out = ArrayToString(v.parray, name);
        else
        {
            CComVariant copy;
            if (FAILED(copy.ChangeType(VT_BSTR, &v)))
                return false;
            out = copy.bstrVal;
            if (v.vt == VT_BOOL)
                out = v.boolVal ? L"Yes" : L"No";
            else if (name.Find(L"Date") >= 0 || name.Find(L"Time") >= 0)
                out = FormatCimDate(out);
            else if (IsSizeProperty(name))
            {
                unsigned long long n = _wcstoui64(out, nullptr, 10);
                if (n)
                    out = out + L"  (" + FormatBytes(n) + L")";
            }
        }
        out.Trim();
        return !out.IsEmpty();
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

        // One section per WMI object with every non-empty property. The section is named from the
        // first of `titleProps` that has a value, otherwise "<fallback> <n>".
        void Dump(LPCWSTR wql, LPCWSTR fallback, std::initializer_list<LPCWSTR> titleProps, std::vector<HwSection>& out)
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

                HwSection sec;
                obj->BeginEnumeration(WBEM_FLAG_NONSYSTEM_ONLY);
                for (;;)
                {
                    CComBSTR name;
                    CComVariant val;
                    if (obj->Next(0, &name, &val, nullptr, nullptr) != WBEM_S_NO_ERROR)
                        break;
                    const CString prop(name);
                    if (prop == L"CreationClassName" || prop == L"SystemCreationClassName" || prop == L"SystemName")
                        continue;
                    CString text;
                    if (VariantText(val, prop, text))
                        sec.rows.push_back({ prop, text });
                }
                obj->EndEnumeration();

                for (LPCWSTR tp : titleProps)
                {
                    for (const auto& r : sec.rows)
                        if (r.first == tp) { sec.title = r.second; break; }
                    if (!sec.title.IsEmpty()) break;
                }
                if (sec.title.IsEmpty())
                    sec.title.Format(L"%s %d", fallback, index + 1);
                if (!sec.rows.empty())
                    out.push_back(std::move(sec));
                ++index;
            }
        }

        std::set<CString> Strings(LPCWSTR wql, LPCWSTR prop)
        {
            std::set<CString> result;
            std::vector<HwSection> tmp;
            Dump(wql, L"", {}, tmp);
            for (const auto& s : tmp)
                for (const auto& r : s.rows)
                    if (r.first == prop) { CString v = r.second; v.MakeUpper(); result.insert(v); }
            return result;
        }

    private:
        CComPtr<IWbemServices> m_svc;
    };

    // ---------------------------------------------------------------- network / ARP

    CString MacText(const BYTE* b, ULONG len)
    {
        CString s;
        for (ULONG i = 0; i < len; ++i)
        {
            CString p;
            p.Format(i ? L"-%02X" : L"%02X", b[i]);
            s += p;
        }
        return s;
    }

    CString AddrText(const SOCKADDR* sa)
    {
        wchar_t buf[64] = {};
        if (sa->sa_family == AF_INET)
            InetNtopW(AF_INET, &reinterpret_cast<const SOCKADDR_IN*>(sa)->sin_addr, buf, 64);
        else if (sa->sa_family == AF_INET6)
            InetNtopW(AF_INET6, &reinterpret_cast<const SOCKADDR_IN6*>(sa)->sin6_addr, buf, 64);
        return buf;
    }

    CString JoinAddrs(const std::vector<CString>& v)
    {
        CString s;
        for (const CString& a : v) { if (!s.IsEmpty()) s += L", "; s += a; }
        return s;
    }

    // Ethernet only: IfType 6, and only adapters Windows reports as physical (skips VPN / Hyper-V / loopback).
    void CollectNetwork(HwCategory& cat)
    {
        std::set<CString> physical;
        Wmi cim;
        const bool wmi = cim.Connect(L"ROOT\\CIMV2");
        if (wmi)
            physical = cim.Strings(L"SELECT GUID FROM Win32_NetworkAdapter WHERE PhysicalAdapter = TRUE", L"GUID");

        ULONG size = 32 * 1024;
        std::vector<BYTE> buf(size);
        const ULONG flags = GAA_FLAG_INCLUDE_GATEWAYS | GAA_FLAG_INCLUDE_ALL_INTERFACES;
        ULONG rc = GetAdaptersAddresses(AF_UNSPEC, flags, nullptr, reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buf.data()), &size);
        if (rc == ERROR_BUFFER_OVERFLOW)
        {
            buf.resize(size);
            rc = GetAdaptersAddresses(AF_UNSPEC, flags, nullptr, reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buf.data()), &size);
        }
        if (rc != NO_ERROR)
            return;

        // WMI details (manufacturer, PNP id, ...) keyed by adapter GUID
        std::vector<HwSection> wmiAdapters;
        if (wmi)
            cim.Dump(L"SELECT * FROM Win32_NetworkAdapter WHERE PhysicalAdapter = TRUE", L"Adapter", { L"Name" }, wmiAdapters);

        for (auto* a = reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buf.data()); a; a = a->Next)
        {
            if (a->IfType != IF_TYPE_ETHERNET_CSMACD)
                continue;
            CString guid(a->AdapterName);
            guid.MakeUpper();
            if (wmi && !physical.empty() && physical.find(guid) == physical.end())
                continue;

            HwSection s;
            s.title = a->FriendlyName;
            auto add = [&](LPCWSTR k, const CString& v) { if (!v.IsEmpty()) s.rows.push_back({ k, v }); };
            add(L"Description", a->Description);
            add(L"MAC Address", MacText(a->PhysicalAddress, a->PhysicalAddressLength));
            add(L"Status", a->OperStatus == IfOperStatusUp ? L"Up" : L"Down");
            if (a->TransmitLinkSpeed != 0 && a->TransmitLinkSpeed != static_cast<ULONG64>(-1))
            {
                CString sp;
                sp.Format(L"%llu Mbps", a->TransmitLinkSpeed / 1000000ULL);
                add(L"Link Speed", sp);
            }
            CString mtu; mtu.Format(L"%lu", a->Mtu); add(L"MTU", mtu);
            add(L"DHCP", (a->Flags & IP_ADAPTER_DHCP_ENABLED) ? L"Enabled" : L"Disabled");
            add(L"DNS Suffix", a->DnsSuffix);

            std::vector<CString> v4, v6, gw, dns;
            for (auto* u = a->FirstUnicastAddress; u; u = u->Next)
                (u->Address.lpSockaddr->sa_family == AF_INET ? v4 : v6).push_back(AddrText(u->Address.lpSockaddr));
            for (auto* g = a->FirstGatewayAddress; g; g = g->Next)
                gw.push_back(AddrText(g->Address.lpSockaddr));
            for (auto* d = a->FirstDnsServerAddress; d; d = d->Next)
                dns.push_back(AddrText(d->Address.lpSockaddr));
            add(L"IPv4 Address", JoinAddrs(v4));
            add(L"IPv6 Address", JoinAddrs(v6));
            add(L"Gateway", JoinAddrs(gw));
            add(L"DNS Servers", JoinAddrs(dns));
            add(L"Adapter GUID", guid);

            // Extra WMI fields for the same adapter
            for (const HwSection& w : wmiAdapters)
            {
                bool match = false;
                for (const auto& r : w.rows)
                    if (r.first == L"GUID") { CString g = r.second; g.MakeUpper(); match = g == guid; }
                if (!match) continue;
                for (const auto& r : w.rows)
                    if (r.first == L"Manufacturer" || r.first == L"PNPDeviceID" || r.first == L"ServiceName" ||
                        r.first == L"NetConnectionID" || r.first == L"ProductName")
                        s.rows.push_back(r);
            }
            cat.sections.push_back(std::move(s));
        }
    }

    CString ArpState(NL_NEIGHBOR_STATE st)
    {
        switch (st)
        {
        case NlnsUnreachable: return L"Unreachable";
        case NlnsIncomplete:  return L"Incomplete";
        case NlnsProbe:       return L"Probe";
        case NlnsDelay:       return L"Delay";
        case NlnsStale:       return L"Stale";
        case NlnsReachable:   return L"Reachable";
        case NlnsPermanent:   return L"Permanent";
        default:              return L"Unknown";
        }
    }

    void CollectArp(HwCategory& cat)
    {
        PMIB_IPNET_TABLE2 table = nullptr;
        if (GetIpNetTable2(AF_UNSPEC, &table) != NO_ERROR || !table)
            return;

        std::vector<std::pair<NET_IFINDEX, HwSection>> groups;
        for (ULONG i = 0; i < table->NumEntries; ++i)
        {
            const MIB_IPNET_ROW2& r = table->Table[i];
            auto it = std::find_if(groups.begin(), groups.end(), [&](const auto& g) { return g.first == r.InterfaceIndex; });
            if (it == groups.end())
            {
                HwSection s;
                NET_LUID luid;
                wchar_t alias[NDIS_IF_MAX_STRING_SIZE + 1] = {};
                if (ConvertInterfaceIndexToLuid(r.InterfaceIndex, &luid) == NO_ERROR)
                    ConvertInterfaceLuidToAlias(&luid, alias, NDIS_IF_MAX_STRING_SIZE);
                s.title.Format(L"Interface %lu  -  %s", r.InterfaceIndex, alias[0] ? alias : L"(unnamed)");
                groups.push_back({ r.InterfaceIndex, std::move(s) });
                it = groups.end() - 1;
            }
            CString mac = r.PhysicalAddressLength ? MacText(r.PhysicalAddress, r.PhysicalAddressLength) : CString(L"(unresolved)");
            it->second.rows.push_back({ AddrText(reinterpret_cast<const SOCKADDR*>(&r.Address)), mac + L"   " + ArpState(r.State) });
        }
        FreeMibTable(table);
        for (auto& g : groups)
            cat.sections.push_back(std::move(g.second));
    }

    // ---------------------------------------------------------------- misc

    CString RegString(HKEY root, LPCWSTR path, LPCWSTR name)
    {
        wchar_t buf[256] = {};
        DWORD cb = sizeof(buf) - sizeof(wchar_t);
        if (RegGetValueW(root, path, name, RRF_RT_REG_SZ, nullptr, buf, &cb) == ERROR_SUCCESS)
            return buf;
        return CString();
    }

    struct CatDef
    {
        LPCWSTR name;
        int icon;
    };

    const CatDef kCats[] = {
        { L"Disk Drives", 1 },       { L"Motherboard", 2 },          { L"Chassis", 3 },
        { L"(SM)BIOS", 4 },          { L"System Information", 5 },   { L"RAM Modules", 6 },
        { L"CPU", 7 },               { L"TPM Modules", 8 },          { L"GPU Info", 9 },
        { L"Monitor Information", 10 }, { L"Network Adapters (NIC's)", 11 }, { L"ARP Info/Cache", 12 },
    };
}

int HwCategoryCount()
{
    return static_cast<int>(sizeof(kCats) / sizeof(kCats[0]));
}

std::vector<HwCategory> CollectHardware(const std::function<void(int, int)>& onProgress)
{
    const int total = HwCategoryCount();
    std::vector<HwCategory> cats(total);
    for (int i = 0; i < total; ++i)
    {
        cats[i].name = kCats[i].name;
        cats[i].icon = kCats[i].icon;
    }

    Wmi cim, tpm, wmiNs;
    const bool haveCim = cim.Connect(L"ROOT\\CIMV2");
    int done = 0;
    auto finish = [&] { if (onProgress) onProgress(++done, total); };

    // 0 Disk drives
    if (haveCim)
    {
        cim.Dump(L"SELECT * FROM Win32_DiskDrive", L"Disk", { L"Model", L"Caption" }, cats[0].sections);
        std::vector<HwSection> vols;
        cim.Dump(L"SELECT DeviceID, VolumeName, VolumeSerialNumber, FileSystem, Size, FreeSpace FROM Win32_LogicalDisk WHERE DriveType = 3",
                 L"Volume", { L"DeviceID" }, vols);
        for (auto& v : vols)
            v.title = L"Volume " + v.title;
        cats[0].sections.insert(cats[0].sections.end(), vols.begin(), vols.end());
    }
    finish();

    // 1 Motherboard, 2 Chassis, 3 BIOS
    if (haveCim) cim.Dump(L"SELECT * FROM Win32_BaseBoard", L"Motherboard", { L"Product" }, cats[1].sections);
    finish();
    if (haveCim) cim.Dump(L"SELECT * FROM Win32_SystemEnclosure", L"Chassis", { L"Manufacturer" }, cats[2].sections);
    finish();
    if (haveCim) cim.Dump(L"SELECT * FROM Win32_BIOS", L"BIOS", { L"Name", L"SMBIOSBIOSVersion" }, cats[3].sections);
    finish();

    // 4 System information
    if (haveCim)
    {
        cim.Dump(L"SELECT * FROM Win32_ComputerSystemProduct", L"System", { L"Name" }, cats[4].sections);
        if (!cats[4].sections.empty()) cats[4].sections.back().title = L"System Product";
        const size_t before = cats[4].sections.size();
        cim.Dump(L"SELECT * FROM Win32_ComputerSystem", L"Computer", { L"Name" }, cats[4].sections);
        if (cats[4].sections.size() > before) cats[4].sections.back().title = L"Computer System";
        const size_t before2 = cats[4].sections.size();
        cim.Dump(L"SELECT * FROM Win32_OperatingSystem", L"Operating System", { L"Caption" }, cats[4].sections);
        if (cats[4].sections.size() > before2) cats[4].sections.back().title = L"Operating System";
    }
    {
        HwSection s;
        s.title = L"Windows Identifiers";
        const CString guid = RegString(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Cryptography", L"MachineGuid");
        const CString pid = RegString(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"ProductId");
        const CString build = RegString(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"DisplayVersion");
        const CString sqm = RegString(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\SQMClient", L"MachineId");
        if (!guid.IsEmpty()) s.rows.push_back({ L"MachineGuid", guid });
        if (!pid.IsEmpty())  s.rows.push_back({ L"ProductId", pid });
        if (!sqm.IsEmpty())  s.rows.push_back({ L"SQM MachineId", sqm });
        if (!build.IsEmpty()) s.rows.push_back({ L"DisplayVersion", build });
        if (!s.rows.empty()) cats[4].sections.push_back(std::move(s));
    }
    finish();

    // 5 RAM, 6 CPU
    if (haveCim) cim.Dump(L"SELECT * FROM Win32_PhysicalMemory", L"Memory module", { L"DeviceLocator", L"BankLabel" }, cats[5].sections);
    finish();
    if (haveCim) cim.Dump(L"SELECT * FROM Win32_Processor", L"CPU", { L"Name" }, cats[6].sections);
    finish();

    // 7 TPM
    if (tpm.Connect(L"ROOT\\CIMV2\\Security\\MicrosoftTpm"))
        tpm.Dump(L"SELECT * FROM Win32_Tpm", L"TPM", { L"ManufacturerIdTxt" }, cats[7].sections);
    if (cats[7].sections.empty())
    {
        HwSection s;
        s.title = L"TPM";
        s.rows.push_back({ L"Status", L"No TPM found (or it could not be queried)" });
        cats[7].sections.push_back(std::move(s));
    }
    finish();

    // 8 GPU
    if (haveCim) cim.Dump(L"SELECT * FROM Win32_VideoController", L"GPU", { L"Name" }, cats[8].sections);
    finish();

    // 9 Monitors (EDID)
    if (wmiNs.Connect(L"ROOT\\WMI"))
        wmiNs.Dump(L"SELECT * FROM WmiMonitorID", L"Monitor", { L"UserFriendlyName" }, cats[9].sections);
    for (size_t i = 0; i < cats[9].sections.size(); ++i)
    {
        HwSection& s = cats[9].sections[i];
        CString t;
        t.Format(L"Monitor %d", static_cast<int>(i) + 1);
        if (!s.title.IsEmpty() && s.title.Find(L"Monitor ") != 0)
            t += L"  -  " + s.title;
        s.title = t;
    }
    finish();

    // 10 Network (Ethernet only)
    CollectNetwork(cats[10]);
    if (cats[10].sections.empty())
    {
        HwSection s;
        s.title = L"Ethernet";
        s.rows.push_back({ L"Status", L"No Ethernet adapter found" });
        cats[10].sections.push_back(std::move(s));
    }
    finish();

    // 11 ARP cache
    CollectArp(cats[11]);
    if (cats[11].sections.empty())
    {
        HwSection s;
        s.title = L"ARP cache";
        s.rows.push_back({ L"Status", L"No entries" });
        cats[11].sections.push_back(std::move(s));
    }
    finish();

    // Empty categories still get a line so the page is never blank.
    for (HwCategory& c : cats)
        if (c.sections.empty())
        {
            HwSection s;
            s.title = c.name;
            s.rows.push_back({ L"Status", L"No information available" });
            c.sections.push_back(std::move(s));
        }
    return cats;
}

LPCWSTR HwCategoryName(int category) { return kCats[category].name; }
int HwCategoryIcon(int category) { return kCats[category].icon; }

std::vector<HwExtraId> HwExtraIdentifiers(const std::vector<HwCategory>& cats)
{
    std::vector<HwExtraId> out;
    auto usable = [](const CString& v) { return !v.IsEmpty() && v != L"None" && v != L"To Be Filled By O.E.M." && v != L"Default string"; };
    auto add = [&](int cat, const CString& title, const CString& sub, const CString& val, ValueKind kind, LPCWSTR src)
    {
        if (!usable(val)) return;
        HwExtraId e;
        e.category = cat; e.title = title; e.subtitle = sub; e.value = val; e.kind = kind;
        e.origin = CString(L"User mode  \x2022  ") + src;
        out.push_back(e);
    };
    // Cards for one property of every section of a category.
    auto each = [&](int cat, LPCWSTR sectionFilter, LPCWSTR prop, LPCWSTR title, ValueKind kind, LPCWSTR src)
    {
        if (cat >= static_cast<int>(cats.size())) return;
        for (const HwSection& s : cats[cat].sections)
        {
            if (sectionFilter && s.title != sectionFilter) continue;
            for (const auto& r : s.rows)
                if (r.first == prop)
                    add(cat, title, s.title, r.second, kind, src);
        }
    };

    each(2, nullptr, L"SerialNumber", L"Chassis Serial Number", ValueKind::Serial, L"WMI Win32_SystemEnclosure");
    each(2, nullptr, L"SMBIOSAssetTag", L"Chassis Asset Tag", ValueKind::Serial, L"WMI Win32_SystemEnclosure");
    each(4, L"System Product", L"IdentifyingNumber", L"System Serial Number", ValueKind::Serial, L"WMI Win32_ComputerSystemProduct");
    each(4, L"Operating System", L"SerialNumber", L"Windows Serial Number", ValueKind::ProductId, L"WMI Win32_OperatingSystem");
    each(4, L"Operating System", L"InstallDate", L"Windows Install Date", ValueKind::Serial, L"WMI Win32_OperatingSystem");
    each(4, L"Windows Identifiers", L"SQM MachineId", L"SQM Machine ID", ValueKind::Guid, L"Registry SQMClient");
    each(5, nullptr, L"SerialNumber", L"RAM Serial Number", ValueKind::Serial, L"WMI Win32_PhysicalMemory");
    each(5, nullptr, L"PartNumber", L"RAM Part Number", ValueKind::Serial, L"WMI Win32_PhysicalMemory");
    each(6, nullptr, L"UniqueId", L"CPU Unique ID", ValueKind::Hex, L"WMI Win32_Processor");
    each(7, nullptr, L"ManufacturerVersion", L"TPM Manufacturer Version", ValueKind::Serial, L"WMI Win32_Tpm");
    each(7, nullptr, L"ManufacturerIdTxt", L"TPM Manufacturer ID", ValueKind::Serial, L"WMI Win32_Tpm");
    each(7, nullptr, L"SpecVersion", L"TPM Spec Version", ValueKind::Serial, L"WMI Win32_Tpm");
    each(8, nullptr, L"PNPDeviceID", L"GPU PNP Device ID", ValueKind::Serial, L"WMI Win32_VideoController");
    each(8, nullptr, L"VideoProcessor", L"GPU Processor", ValueKind::Serial, L"WMI Win32_VideoController");
    each(9, nullptr, L"SerialNumberID", L"Monitor Serial Number (EDID)", ValueKind::Serial, L"WMI WmiMonitorID");
    each(9, nullptr, L"ProductCodeID", L"Monitor Product Code (EDID)", ValueKind::Hex, L"WMI WmiMonitorID");
    each(9, nullptr, L"InstanceName", L"Monitor Instance ID", ValueKind::Serial, L"WMI WmiMonitorID");

    // Hardware profile GUID (registry) belongs to the system category.
    {
        const CString g = RegString(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\IDConfigDB\\Hardware Profiles\\0001", L"HwProfileGuid");
        add(4, L"Hardware Profile GUID", L"Windows hardware profile", g, ValueKind::Guid, L"Registry IDConfigDB");
    }

    // ARP cache: the neighbours' MAC addresses (first few resolved IPv4 entries).
    if (cats.size() > 11)
    {
        int n = 0;
        for (const HwSection& s : cats[11].sections)
            for (const auto& r : s.rows)
            {
                if (n >= 8 || r.second.Find(L"(unresolved)") >= 0 || r.first.Find(L':') >= 0) continue;
                const int sp = r.second.Find(L"   ");
                add(11, L"ARP Entry MAC", s.title + L"  \x2022  " + r.first, sp > 0 ? r.second.Left(sp) : r.second, ValueKind::Mac, L"GetIpNetTable2");
                ++n;
            }
    }
    return out;
}

std::vector<CString> HwEthernetNames(const std::vector<HwCategory>& cats)
{
    std::vector<CString> names;
    if (cats.size() > 10)
        for (const HwSection& s : cats[10].sections)
        {
            names.push_back(s.title);   // friendly name
            for (const auto& r : s.rows)
                if (r.first == L"Description")
                    names.push_back(r.second);
        }
    return names;
}
