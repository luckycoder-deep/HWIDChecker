#include "HwidAnalysis.h"
#include "HwidRoutes.h"

#include <ShlObj.h>
#include <winevt.h>
#include <winioctl.h>
#include <intrin.h>
#include <algorithm>
#include <map>
#include <set>
#include <string>

#pragma comment(lib, "wevtapi.lib")

namespace
{
    // ---------------------------------------------------------------- small helpers

    void Add(Analysis& a, Severity s, const CString& key, const CString& text)
    {
        Finding f;
        f.severity = s;
        f.key = key;
        f.text = text;
        a.findings.push_back(std::move(f));
    }

    CString Norm(const CString& s) { return NormalizeForCompare(s); }

    bool IsNotReported(const CString& v) { return v.IsEmpty() || v[0] == L'('; }

    std::string ToUtf8(const CString& s)
    {
        if (s.IsEmpty())
            return std::string();
        const int n = WideCharToMultiByte(CP_UTF8, 0, s, s.GetLength(), nullptr, 0, nullptr, nullptr);
        std::string out(n, '\0');
        WideCharToMultiByte(CP_UTF8, 0, s, s.GetLength(), out.data(), n, nullptr, nullptr);
        return out;
    }

    CString FromUtf8(const std::string& s)
    {
        if (s.empty())
            return CString();
        const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
        std::wstring w(n, L'\0');
        MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
        return CString(w.c_str());
    }

    CString DateText(const FILETIME& ft)
    {
        SYSTEMTIME st = {};
        FileTimeToSystemTime(&ft, &st);
        CString s;
        s.Format(L"%04d-%02d-%02d", st.wYear, st.wMonth, st.wDay);
        return s;
    }

    ULONGLONG ToTicks(const FILETIME& ft)
    {
        return (static_cast<ULONGLONG>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
    }

    // ---------------------------------------------------------------- baseline file

    CString BaselinePath()
    {
        PWSTR appData = nullptr;
        if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &appData)) || !appData)
            return CString();
        CString dir = CString(appData) + L"\\HWIDChecker";
        CoTaskMemFree(appData);
        CreateDirectoryW(dir, nullptr);
        return dir + L"\\baseline.txt";
    }

    bool LoadBaseline(const CString& path, std::map<CString, CString>& out, FILETIME& written)
    {
        HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE)
            return false;
        GetFileTime(h, nullptr, nullptr, &written);

        std::string text;
        char buf[4096];
        DWORD got = 0;
        while (ReadFile(h, buf, sizeof(buf), &got, nullptr) && got)
            text.append(buf, got);
        CloseHandle(h);

        size_t pos = 0;
        while (pos < text.size())
        {
            size_t eol = text.find('\n', pos);
            if (eol == std::string::npos)
                eol = text.size();
            const std::string line = text.substr(pos, eol - pos);
            pos = eol + 1;
            const size_t tab = line.find('\t');
            if (tab != std::string::npos)
            {
                CString value = FromUtf8(line.substr(tab + 1));
                value.TrimRight(L"\r");
                out[FromUtf8(line.substr(0, tab))] = value;
            }
        }
        return true;
    }

    // ---------------------------------------------------------------- value sanity

    const wchar_t* const kPlaceholders[] = {
        L"TOBEFILLEDBYOEM", L"DEFAULTSTRING", L"SYSTEMSERIALNUMBER", L"NOTSPECIFIED", L"NONE", L"NA",
        L"NOTAPPLICABLE", L"UNKNOWN", L"SERIALNUMBER", L"BASEBOARDSERIALNUMBER", L"CHASSISSERIALNUMBER",
        L"123456789", L"1234567890", L"0123456789", L"OEM", L"TOBEFILLEDBY", L"FILLEDBYOEM", L"SYSTEMPRODUCTNAME",
    };

    bool IsPlaceholder(const CString& normalized)
    {
        for (const wchar_t* p : kPlaceholders)
            if (normalized == p)
                return true;
        return false;
    }

    bool AllSameChar(const CString& normalized)
    {
        if (normalized.GetLength() < 4)
            return false;
        for (int i = 1; i < normalized.GetLength(); ++i)
            if (normalized[i] != normalized[0])
                return false;
        return true;
    }

    bool IsGuid(const CString& v)
    {
        if (v.GetLength() != 36)
            return false;
        for (int i = 0; i < 36; ++i)
        {
            const bool dash = i == 8 || i == 13 || i == 18 || i == 23;
            if (dash ? v[i] != L'-' : !iswxdigit(v[i]))
                return false;
        }
        return true;
    }

    // Parses "AA-BB-CC-DD-EE-FF" (any separator) into 6 bytes.
    bool ParseMac(const CString& v, BYTE mac[6])
    {
        int n = 0;
        BYTE cur = 0;
        int digits = 0;
        for (int i = 0; i < v.GetLength(); ++i)
        {
            if (!iswxdigit(v[i]))
                continue;
            const wchar_t c = v[i];
            const BYTE d = static_cast<BYTE>(c <= L'9' ? c - L'0' : (towupper(c) - L'A' + 10));
            cur = static_cast<BYTE>(cur * 16 + d);
            if (++digits == 2)
            {
                if (n < 6)
                    mac[n] = cur;
                ++n;
                cur = 0;
                digits = 0;
            }
        }
        return n == 6;
    }

    void CheckSanity(Analysis& a, const CardView& c)
    {
        if (IsNotReported(c.value))
        {
            Add(a, Severity::Info, c.key, L"the kernel driver could not read this value");
            return;
        }

        const CString n = Norm(c.value);
        if (c.kind == ValueKind::Serial && IsPlaceholder(n))
            Add(a, Severity::Warning, c.key, L"placeholder text, not a real serial (common on cheap boards, but also what spoofers write)");
        if (c.kind != ValueKind::ComputerName && AllSameChar(n))
            Add(a, Severity::Warning, c.key, L"value is one repeated character (all zero / all F / ...)");

        if (c.kind == ValueKind::Guid)
        {
            if (!IsGuid(c.value))
                Add(a, Severity::Warning, c.key, L"not a well-formed GUID");
            else if (c.title == L"MachineGuid" && (c.value[14] != L'4' || !wcschr(L"89abAB", c.value[19])))
                Add(a, Severity::Warning, c.key, L"not a random (version 4) GUID, but Windows generates MachineGuid that way");
        }

        if (c.kind == ValueKind::ProductId)
        {
            const bool ok = c.value.GetLength() == 23 && c.value[5] == L'-' && c.value[11] == L'-' && c.value[17] == L'-';
            if (!ok)
                Add(a, Severity::Warning, c.key, L"does not have the 5-5-5-5 Product ID layout");
        }

        if (c.kind == ValueKind::Mac)
        {
            BYTE mac[6] = {};
            if (!ParseMac(c.value, mac))
                Add(a, Severity::Warning, c.key, L"malformed MAC address");
            else if (mac[0] & 0x01)
                Add(a, Severity::High, c.key, L"multicast bit set: not a valid adapter address");
            else if (mac[0] & 0x02)
                Add(a, Severity::Warning, c.key,
                    L"locally administered address (randomised). Real adapters ship with a universal one; MAC changers produce this. "
                    L"Windows' \"random hardware addresses\" Wi-Fi option does too");
        }

        if (c.title.Left(14) == L"Physical Disk " && n.GetLength() < 4)
            Add(a, Severity::Warning, c.key, L"disk serial is implausibly short");
    }

    // ---------------------------------------------------------------- layer disagreement

    void CheckMismatches(Analysis& a, const CardView& c, bool driverOk)
    {
        if (!c.sources || !driverOk)
            return;

        for (const SourceGroup& g : *c.sources)
        {
            int mismatches = 0, compared = 0;
            CString detail;
            for (const SourceReading& r : g.readings)
            {
                const ReadingState s = ClassifyReading(g, r);
                if (s == ReadingState::Match || s == ReadingState::Mismatch)
                    ++compared;
                if (s == ReadingState::Mismatch)
                {
                    if (++mismatches <= 3)
                        detail += (detail.IsEmpty() ? L"" : L"; ") + r.method + L" = " + r.value;
                }
            }
            if (!mismatches)
                continue;

            CString text;
            text.Format(L"%d of %d routes disagree with the kernel value%s%s: %s", mismatches, compared,
                        g.title.Find(L"(") >= 0 ? L" for " : L"", g.title.Find(L"(") >= 0 ? g.title.GetString() : L"",
                        detail.GetString());
            Add(a, mismatches >= 2 ? Severity::High : Severity::Warning, c.key, text);
        }

        // MAC: the adapter's current address against its burned-in one.
        if (c.title == L"MAC Address")
        {
            const SourceGroup *cur = nullptr, *perm = nullptr;
            for (const SourceGroup& g : *c.sources)
            {
                if (g.title == L"MAC Address (current)") cur = &g;
                if (g.title == L"MAC Address (permanent)") perm = &g;
            }
            if (cur && perm && !cur->reference.IsEmpty() && !perm->reference.IsEmpty() &&
                Norm(cur->reference) != Norm(perm->reference))
                Add(a, Severity::High, c.key, L"current MAC " + cur->reference + L" differs from the permanent MAC " + perm->reference +
                                              L": the address has been changed");
        }
    }

    // ---------------------------------------------------------------- registry age

    void CheckRegistryAge(Analysis& a, const std::vector<CardView>& cards)
    {
        const CardView* guid = nullptr;
        for (const CardView& c : cards)
            if (c.title == L"MachineGuid")
                guid = &c;
        if (!guid)
            return;

        DWORD installSecs = 0, size = sizeof(installSecs);
        if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"InstallDate",
                         RRF_RT_REG_DWORD | RRF_SUBKEY_WOW6464KEY, nullptr, &installSecs, &size) != ERROR_SUCCESS)
            return;

        HKEY key = nullptr;
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Cryptography", 0,
                          KEY_QUERY_VALUE | KEY_WOW64_64KEY, &key) != ERROR_SUCCESS)
            return;
        FILETIME written = {};
        const LONG rc = RegQueryInfoKeyW(key, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
                                         nullptr, nullptr, nullptr, &written);
        RegCloseKey(key);
        if (rc != ERROR_SUCCESS)
            return;

        FILETIME install;
        const ULONGLONG t = 116444736000000000ULL + static_cast<ULONGLONG>(installSecs) * 10000000ULL;
        install.dwLowDateTime = static_cast<DWORD>(t);
        install.dwHighDateTime = static_cast<DWORD>(t >> 32);

        const ULONGLONG oneDay = 864000000000ULL;
        if (ToTicks(written) > ToTicks(install) + oneDay)
        {
            CString text;
            text.Format(L"the Cryptography registry key was last written %s, %llu days after Windows was installed (%s). "
                        L"MachineGuid is normally written once, at install (an in-place Windows upgrade can also do this)",
                        DateText(written).GetString(), (ToTicks(written) - ToTicks(install)) / oneDay, DateText(install).GetString());
            Add(a, Severity::Warning, guid->key, text);
        }
    }

    // ---------------------------------------------------------------- machine state

    void CheckSystemState(Analysis& a)
    {
        typedef LONG(NTAPI * NtQuerySystemInformation_t)(ULONG, PVOID, ULONG, PULONG);
        const auto query = reinterpret_cast<NtQuerySystemInformation_t>(
            GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQuerySystemInformation"));
        if (query)
        {
            struct { ULONG Length; ULONG Options; } ci = { sizeof(ci), 0 };
            ULONG got = 0;
            if (query(103 /* SystemCodeIntegrityInformation */, &ci, sizeof(ci), &got) >= 0 && (ci.Options & 0x2))
                Add(a, Severity::Info, CString(),
                    L"test signing is on: unsigned drivers can load, which is how most spoofers get into the kernel");
        }

        int r[4] = {};
        __cpuid(r, 1);
        if (r[2] & (1 << 31))
            Add(a, Severity::Info, CString(), L"a hypervisor is present (virtual machine, or a hypervisor-based spoofer / Hyper-V)");
    }

    // ---------------------------------------------------------------- cleaning evidence
    //
    // A trace cleaner hides itself but not the fact that things were wiped: cleared event logs, a recreated USN
    // journal, an empty Prefetch folder, several machine IDs regenerated together. Each of these has innocent
    // causes, so they are all warnings at most.

    bool InstallTime(FILETIME& out)
    {
        DWORD secs = 0, size = sizeof(secs);
        if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"InstallDate",
                         RRF_RT_REG_DWORD | RRF_SUBKEY_WOW6464KEY, nullptr, &secs, &size) != ERROR_SUCCESS)
            return false;
        const ULONGLONG t = 116444736000000000ULL + static_cast<ULONGLONG>(secs) * 10000000ULL;
        out.dwLowDateTime = static_cast<DWORD>(t);
        out.dwHighDateTime = static_cast<DWORD>(t >> 32);
        return true;
    }

    bool KeyWriteTime(const wchar_t* subKey, FILETIME& out)
    {
        HKEY key = nullptr;
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, subKey, 0, KEY_QUERY_VALUE | KEY_WOW64_64KEY, &key) != ERROR_SUCCESS)
            return false;
        const LONG rc = RegQueryInfoKeyW(key, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
                                         nullptr, nullptr, nullptr, &out);
        RegCloseKey(key);
        return rc == ERROR_SUCCESS;
    }

    // Time of the newest (or oldest) event in a channel matching an XPath query.
    bool EventTime(const wchar_t* channel, const wchar_t* xpath, bool newest, FILETIME& out)
    {
        EVT_HANDLE q = EvtQuery(nullptr, channel, xpath,
                                EvtQueryChannelPath | (newest ? EvtQueryReverseDirection : EvtQueryForwardDirection));
        if (!q)
            return false;

        bool ok = false;
        EVT_HANDLE ev = nullptr;
        DWORD returned = 0;
        if (EvtNext(q, 1, &ev, 2000, 0, &returned) && returned == 1)
        {
            EVT_HANDLE ctx = EvtCreateRenderContext(0, nullptr, EvtRenderContextSystem);
            if (ctx)
            {
                EVT_VARIANT v[32] = {};
                DWORD used = 0, props = 0;
                if (EvtRender(ctx, ev, EvtRenderEventValues, sizeof(v), v, &used, &props) &&
                    v[EvtSystemTimeCreated].Type == EvtVarTypeFileTime)
                {
                    const ULONGLONG t = v[EvtSystemTimeCreated].FileTimeVal;
                    out.dwLowDateTime = static_cast<DWORD>(t);
                    out.dwHighDateTime = static_cast<DWORD>(t >> 32);
                    ok = true;
                }
                EvtClose(ctx);
            }
            EvtClose(ev);
        }
        EvtClose(q);
        return ok;
    }

    void CheckCleaning(Analysis& a)
    {
        const ULONGLONG oneDay = 864000000000ULL;
        FILETIME install = {};
        const bool haveInstall = InstallTime(install);

        FILETIME now;
        GetSystemTimeAsFileTime(&now);
        const ULONGLONG installAgeDays = haveInstall ? (ToTicks(now) - ToTicks(install)) / oneDay : 0;

        // 1. Event logs cleared (Security 1102, System 104).
        FILETIME t = {};
        if (EventTime(L"Security", L"*[System[EventID=1102]]", true, t))
            Add(a, Severity::Warning, CString(), L"the Security event log was cleared on " + DateText(t) + L" (event 1102)");
        if (EventTime(L"System", L"*[System[EventID=104]]", true, t))
            Add(a, Severity::Warning, CString(), L"an event log was cleared on " + DateText(t) + L" (System event 104)");

        // 2. Oldest System event far newer than the install.
        if (haveInstall && installAgeDays > 90 && EventTime(L"System", L"*", false, t))
        {
            const ULONGLONG logAge = (ToTicks(now) - ToTicks(t)) / oneDay;
            if (logAge < 3)
                Add(a, Severity::Info, CString(), L"the oldest System log entry is only a few days old on a Windows install that is " +
                    CString(std::to_wstring(installAgeDays).c_str()) + L" days old (logs are wiped, or are set to a tiny size)");
        }

        // 3. USN journal recreated after install. The journal ID is the creation time.
        if (haveInstall)
        {
            HANDLE vol = CreateFileW(L"\\\\.\\C:", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
            if (vol != INVALID_HANDLE_VALUE)
            {
                USN_JOURNAL_DATA_V0 jd = {};
                DWORD got = 0;
                if (DeviceIoControl(vol, FSCTL_QUERY_USN_JOURNAL, nullptr, 0, &jd, sizeof(jd), &got, nullptr))
                {
                    FILETIME created;
                    created.dwLowDateTime = static_cast<DWORD>(jd.UsnJournalID);
                    created.dwHighDateTime = static_cast<DWORD>(jd.UsnJournalID >> 32);
                    if (ToTicks(created) > ToTicks(install) + oneDay && ToTicks(created) < ToTicks(now) + oneDay)
                        Add(a, Severity::Warning, CString(), L"the C: USN change journal was created " + DateText(created) +
                            L", after Windows was installed (" + DateText(install) + L"): it was deleted and recreated, which wipes the file-activity history");
                }
                CloseHandle(vol);
            }
        }

        // 4. Prefetch enabled, install old, nothing in the folder.
        if (haveInstall && installAgeDays > 30)
        {
            DWORD pf = 3, size = sizeof(pf);
            RegGetValueW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Memory Management\\PrefetchParameters",
                         L"EnablePrefetcher", RRF_RT_REG_DWORD, nullptr, &pf, &size);
            if (pf != 0)
            {
                WCHAR dir[MAX_PATH];
                GetWindowsDirectoryW(dir, MAX_PATH);
                CString pattern = CString(dir) + L"\\Prefetch\\*.pf";
                WIN32_FIND_DATAW fd;
                HANDLE h = FindFirstFileW(pattern, &fd);
                if (h == INVALID_HANDLE_VALUE)
                {
                    if (GetLastError() == ERROR_FILE_NOT_FOUND)
                        Add(a, Severity::Warning, CString(), L"Prefetch is enabled but the Prefetch folder is empty on a system that has been in use for "
                            + CString(std::to_wstring(installAgeDays).c_str()) + L" days: it was cleaned");
                }
                else
                    FindClose(h);
            }
        }

        // 5. Several machine IDs regenerated together, long after install.
        if (haveInstall)
        {
            static const wchar_t* const keys[] = {
                L"SOFTWARE\\Microsoft\\Cryptography",
                L"SOFTWARE\\Microsoft\\SQMClient",
                L"SYSTEM\\CurrentControlSet\\Control\\IDConfigDB\\Hardware Profiles\\0001",
                L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\WindowsUpdate",
            };
            ULONGLONG lo = ~0ULL, hi = 0;
            int late = 0;
            for (const wchar_t* k : keys)
            {
                FILETIME w;
                if (!KeyWriteTime(k, w))
                    continue;
                const ULONGLONG tw = ToTicks(w);
                if (tw > ToTicks(install) + oneDay)
                {
                    ++late;
                    lo = (std::min)(lo, tw);
                    hi = (std::max)(hi, tw);
                }
            }
            if (late >= 3 && hi - lo < oneDay)
            {
                FILETIME when;
                when.dwLowDateTime = static_cast<DWORD>(hi);
                when.dwHighDateTime = static_cast<DWORD>(hi >> 32);
                Add(a, Severity::Warning, CString(), CString(std::to_wstring(late).c_str()) +
                    L" machine-ID registry keys (Cryptography, SQMClient, hardware profile, Windows Update) were all rewritten around " +
                    DateText(when) + L", long after Windows was installed: the IDs were regenerated together");
            }
        }
    }

    // ---------------------------------------------------------------- firmware tables
    //
    // The SMBIOS table is read two ways (GetSystemFirmwareTable and WMI's raw-table provider). A spoofer that
    // patches only one route, or edits the table carelessly, leaves the two copies different or the structure
    // chain broken. EDID blocks carry a checksum that a patched serial does not update.

    struct SmbiosWalk
    {
        bool ok = false;                 // reached the end-of-table record
        bool malformed = false;
        bool duplicateHandle = false;
        size_t effective = 0;            // bytes up to and including the end-of-table record
        std::vector<std::pair<size_t, BYTE>> starts;   // offset, type of every structure
    };

    SmbiosWalk WalkSmbios(const BYTE* t, size_t len)
    {
        SmbiosWalk w;
        std::set<WORD> handles;
        size_t pos = 0;
        while (pos + 4 <= len)
        {
            const BYTE type = t[pos], l = t[pos + 1];
            const WORD handle = static_cast<WORD>(t[pos + 2] | (t[pos + 3] << 8));
            if (l < 4 || pos + l > len)
            {
                w.malformed = true;
                return w;
            }
            if (!handles.insert(handle).second)
                w.duplicateHandle = true;
            w.starts.push_back({ pos, type });

            size_t p = pos + l;                                  // string area ends at a double NUL
            while (p + 1 < len && !(t[p] == 0 && t[p + 1] == 0))
                ++p;
            if (p + 1 >= len)
            {
                w.malformed = true;
                return w;
            }
            pos = p + 2;
            if (type == 127)
            {
                w.ok = true;
                w.effective = pos;
                return w;
            }
        }
        w.malformed = true;
        return w;
    }

    const wchar_t* SmbiosTypeName(BYTE type)
    {
        switch (type)
        {
        case 0:  return L"BIOS";
        case 1:  return L"System";
        case 2:  return L"Baseboard";
        case 3:  return L"Chassis";
        case 4:  return L"Processor";
        case 17: return L"Memory device";
        default: return L"other";
        }
    }

    void CheckFirmware(Analysis& a)
    {
        std::vector<BYTE> os;
        const UINT size = GetSystemFirmwareTable('RSMB', 0, nullptr, 0);
        if (size > 8)
        {
            std::vector<BYTE> buf(size);
            if (GetSystemFirmwareTable('RSMB', 0, buf.data(), size) != 0)
            {
                DWORD declared = 0;
                memcpy(&declared, buf.data() + 4, sizeof(declared));
                declared = (std::min)(declared, static_cast<DWORD>(size - 8));
                os.assign(buf.begin() + 8, buf.begin() + 8 + declared);
            }
        }
        if (os.empty())
            return;

        const SmbiosWalk osWalk = WalkSmbios(os.data(), os.size());
        if (osWalk.malformed)
            Add(a, Severity::Warning, CString(), L"the SMBIOS table is structurally broken (a record has an impossible length or the table has no "
                                                 L"end marker): it was edited without keeping the format intact");
        if (osWalk.duplicateHandle)
            Add(a, Severity::Warning, CString(), L"the SMBIOS table has two records with the same handle: a copied or patched record");

        const Routes::RawSmbios wmi = Routes::WmiRawSmbios();
        if (!wmi.ok || wmi.table.empty())
            return;
        const SmbiosWalk wmiWalk = WalkSmbios(wmi.table.data(), wmi.table.size());

        const size_t a1 = osWalk.ok ? osWalk.effective : os.size();
        const size_t a2 = wmiWalk.ok ? wmiWalk.effective : wmi.table.size();
        const size_t common = (std::min)(a1, a2);

        size_t diff = common;
        for (size_t i = 0; i < common; ++i)
            if (os[i] != wmi.table[i])
            {
                diff = i;
                break;
            }
        if (diff == common && a1 == a2)
            return;

        BYTE type = 255;
        for (const auto& s : osWalk.starts)
            if (s.first <= diff)
                type = s.second;
        CString text;
        if (diff < common)
            text.Format(L"the SMBIOS table read through GetSystemFirmwareTable differs from the one WMI returns (first difference at byte %lu, "
                        L"in a %s record): one of the two routes is being filtered or rewritten",
                        static_cast<unsigned long>(diff), type == 255 ? L"unknown" : SmbiosTypeName(type));
        else
            text = L"the SMBIOS table read through GetSystemFirmwareTable has a different length than the one WMI returns: "
                   L"one of the two routes is being filtered or rewritten";
        Add(a, Severity::High, CString(), text);
    }

    void CheckEdid(Analysis& a)
    {
        HKEY display = nullptr;
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Enum\\DISPLAY", 0,
                          KEY_ENUMERATE_SUB_KEYS | KEY_WOW64_64KEY, &display) != ERROR_SUCCESS)
            return;

        CString bad;
        int badCount = 0;
        wchar_t model[128], instance[128];
        for (DWORD i = 0; ; ++i)
        {
            DWORD ml = ARRAYSIZE(model);
            if (RegEnumKeyExW(display, i, model, &ml, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS)
                break;

            HKEY modelKey = nullptr;
            if (RegOpenKeyExW(display, model, 0, KEY_ENUMERATE_SUB_KEYS | KEY_WOW64_64KEY, &modelKey) != ERROR_SUCCESS)
                continue;
            for (DWORD j = 0; ; ++j)
            {
                DWORD il = ARRAYSIZE(instance);
                if (RegEnumKeyExW(modelKey, j, instance, &il, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS)
                    break;

                CString path = CString(instance) + L"\\Device Parameters";
                HKEY params = nullptr;
                if (RegOpenKeyExW(modelKey, path, 0, KEY_QUERY_VALUE | KEY_WOW64_64KEY, &params) != ERROR_SUCCESS)
                    continue;
                BYTE edid[512];
                DWORD sz = sizeof(edid), type = 0;
                const LONG rc = RegQueryValueExW(params, L"EDID", nullptr, &type, edid, &sz);
                RegCloseKey(params);
                if (rc != ERROR_SUCCESS || type != REG_BINARY || sz < 128)
                    continue;

                static const BYTE header[8] = { 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00 };
                unsigned sum = 0;
                for (int k = 0; k < 128; ++k)
                    sum += edid[k];
                if (memcmp(edid, header, 8) != 0 || (sum & 0xFF) != 0)
                {
                    if (++badCount <= 3)
                        bad += (bad.IsEmpty() ? L"" : L", ") + CString(model);
                }
            }
            RegCloseKey(modelKey);
        }
        RegCloseKey(display);

        if (badCount)
            Add(a, Severity::Warning, CString(), CString(std::to_wstring(badCount).c_str()) +
                L" monitor EDID block(s) (" + bad + L") have an invalid header or checksum: the serial inside was edited without fixing the checksum");
    }

    // ---------------------------------------------------------------- driver integrity

    void CheckIntegrity(Analysis& a, const std::vector<HwidEntry>& kernel)
    {
        bool ran = false;
        for (const HwidEntry& e : kernel)
        {
            if (e.category != L"Integrity")
                continue;
            if (e.property == L"Dispatch tables checked")
            {
                ran = true;
                continue;
            }
            if (e.property == L"Driver objects checked")
                continue;

            if (e.value.Left(8) == L"UNLISTED")
                Add(a, Severity::High, CString(), e.property + L" has its image in " + e.value.Mid(9) + L", which belongs to no loaded module: "
                                                  L"a manually mapped driver that registered a driver object");
            else if (e.value.Left(8) == L"UNBACKED")
                Add(a, Severity::High, CString(), e.property + L" points into memory that belongs to no loaded driver (" + e.value + L"): "
                                                  L"a hook set up by a mapped / hidden driver");
            else if (e.value.Left(2) == L"->")
                Add(a, Severity::Warning, CString(), e.property + L" is redirected " + e.value + L" (not this driver's own code or its port driver)");
            else if (e.property.Left(7) == L"Module ")
                Add(a, Severity::Warning, CString(), e.property.Mid(7) + L" is loaded: a driver commonly abused to load unsigned code "
                                                      L"(it is also shipped with some hardware utilities)");
        }
        if (!ran && !kernel.empty())
            Add(a, Severity::Info, CString(), L"driver integrity checks did not run (rebuild and reload HWIDDriver.sys)");
    }

    // ---------------------------------------------------------------- stability

    void CheckStability(Analysis& a, const std::vector<HwidEntry>& first, const std::vector<HwidEntry>& second)
    {
        if (first.empty() || second.empty())
            return;

        std::map<CString, CString> before;
        for (const HwidEntry& e : first)
            before[e.category + L"|" + e.property] = e.value;

        for (const HwidEntry& e : second)
        {
            if (e.category == L"Integrity")
                continue;
            auto it = before.find(e.category + L"|" + e.property);
            if (it != before.end() && it->second != e.value)
                Add(a, Severity::High, CString(), L"the kernel driver returned a different " + e.property + L" on a second read (" +
                                                  it->second + L" then " + e.value + L"): a value that changes between reads is being generated");
        }
    }

    // ---------------------------------------------------------------- baseline

    void CheckBaseline(Analysis& a, const std::vector<CardView>& cards)
    {
        const CString path = BaselinePath();
        if (path.IsEmpty())
            return;

        std::map<CString, CString> saved;
        FILETIME written = {};
        if (!LoadBaseline(path, saved, written))
        {
            if (SaveBaseline(cards))
            {
                a.baselineCreated = true;
                Add(a, Severity::Info, CString(), L"first run: the current values were saved as the baseline (" + path + L")");
            }
            return;
        }

        for (const CardView& c : cards)
        {
            auto it = saved.find(c.key);
            if (it == saved.end() || IsNotReported(c.value) || IsNotReported(it->second))
                continue;
            if (Norm(it->second) != Norm(c.value))
                Add(a, Severity::Warning, c.key, L"differs from the baseline saved " + DateText(written) + L" (was " + it->second + L")");
        }
    }

    // ---------------------------------------------------------------- duplicates

    void CheckDuplicateDisks(Analysis& a, const std::vector<CardView>& cards)
    {
        std::map<CString, std::vector<const CardView*>> bySerial;
        for (const CardView& c : cards)
            if (c.title.Left(14) == L"Physical Disk " && !IsNotReported(c.value))
                bySerial[Norm(c.value)].push_back(&c);

        for (const auto& kv : bySerial)
            if (kv.second.size() > 1)
                for (const CardView* c : kv.second)
                    Add(a, Severity::High, c->key, L"another disk reports the same serial number (" + c->value + L"); physical disks are unique");
    }
}

// ==================================================================== public

bool SaveBaseline(const std::vector<CardView>& cards)
{
    const CString path = BaselinePath();
    if (path.IsEmpty())
        return false;

    std::string text;
    for (const CardView& c : cards)
        text += ToUtf8(c.key) + "\t" + ToUtf8(c.value) + "\n";

    HANDLE h = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return false;
    DWORD written = 0;
    const BOOL ok = WriteFile(h, text.data(), (DWORD)text.size(), &written, nullptr);
    CloseHandle(h);
    return ok && written == text.size();
}

Analysis Analyze(const std::vector<CardView>& cards, const std::vector<HwidEntry>& kernelA,
                 const std::vector<HwidEntry>& kernelB, bool driverOk)
{
    Analysis a;

    if (!driverOk)
        Add(a, Severity::Warning, CString(), L"the kernel driver is not loaded: every value comes from user mode, which a kernel-level spoofer controls");

    for (const CardView& c : cards)
    {
        CheckSanity(a, c);
        CheckMismatches(a, c, driverOk);
    }
    CheckDuplicateDisks(a, cards);
    CheckBaseline(a, cards);
    CheckRegistryAge(a, cards);
    CheckCleaning(a);
    CheckFirmware(a);
    CheckEdid(a);
    CheckStability(a, kernelA, kernelB);
    CheckIntegrity(a, kernelA);
    CheckSystemState(a);

    for (const Finding& f : a.findings)
    {
        a.high += f.severity == Severity::High;
        a.warnings += f.severity == Severity::Warning;
    }
    // "Driver not loaded" is a limitation, not a sign of spoofing: keep it out of the flag count.
    if (!driverOk)
        --a.warnings;

    if (a.high > 0)
        a.verdict = Verdict::Likely;
    else if (a.warnings > 0)
        a.verdict = Verdict::Suspicious;
    else
        a.verdict = Verdict::NoSigns;
    if (!driverOk && a.high == 0)
        a.verdict = Verdict::Limited;
    return a;
}

CString Analysis::Summary() const
{
    const int flags = high + warnings;
    CString flagText;
    flagText.Format(L"%d FLAG%s", flags, flags == 1 ? L"" : L"S");

    switch (verdict)
    {
    case Verdict::NoSigns:    return L"NO SIGNS OF SPOOFING";
    case Verdict::Suspicious: return L"DETECTABLE  \x2022  " + flagText;
    case Verdict::Likely:     return L"SPOOFING LIKELY  \x2022  " + flagText;
    case Verdict::Limited:    return flags ? L"LIMITED, DRIVER NOT LOADED  \x2022  " + flagText : CString(L"LIMITED, DRIVER NOT LOADED");
    }
    return CString();
}

std::vector<CString> Analysis::CardFindings(const CString& key) const
{
    std::vector<CString> out;
    for (Severity s : { Severity::High, Severity::Warning, Severity::Info })
        for (const Finding& f : findings)
            if (f.severity == s && f.key == key && !key.IsEmpty())
            {
                const wchar_t* tag = s == Severity::High ? L"HIGH  " : (s == Severity::Warning ? L"WARN  " : L"NOTE  ");
                out.push_back(CString(tag) + f.text);
            }
    return out;
}

Severity Analysis::CardSeverity(const CString& key) const
{
    Severity worst = Severity::Info;
    bool any = false;
    for (const Finding& f : findings)
        if (f.key == key && !key.IsEmpty() && f.severity != Severity::Info)
        {
            any = true;
            if (f.severity == Severity::High)
                return Severity::High;
            worst = Severity::Warning;
        }
    return any ? worst : Severity::Info;
}

CString DescribeFindings(const Analysis& analysis, const std::vector<CardView>& cards)
{
    CString out = analysis.Summary() + L"\n";
    int lines = 0;
    auto line = [&](Severity s, const CString& where, const CString& text) {
        if (lines++ >= 30)
            return;
        const wchar_t* tag = s == Severity::High ? L"[HIGH] " : (s == Severity::Warning ? L"[WARN] " : L"[note] ");
        out += L"\n" + CString(tag) + (where.IsEmpty() ? CString() : where + L": ") + text;
    };

    for (Severity s : { Severity::High, Severity::Warning, Severity::Info })
        for (const Finding& f : analysis.findings)
        {
            if (f.severity != s)
                continue;
            CString where;
            for (const CardView& c : cards)
                if (c.key == f.key && !f.key.IsEmpty())
                    where = c.title;
            line(s, where, f.text);
        }

    if (analysis.findings.empty())
        out += L"\nNothing flagged. This only covers what the tool can see: a spoofer that rewrites a value consistently at every level "
               L"is invisible to it, which is what the saved baseline is for.";
    if (lines > 30)
        out += L"\n\n(" + CString(std::to_wstring(lines - 30).c_str()) + L" more not shown)";
    return out;
}
