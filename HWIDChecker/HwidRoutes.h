#pragma once

#include <afxwin.h>
#include <map>
#include <vector>

// Additional, independent ways of reading the identifiers the app already shows. Each one goes through
// a different layer or a different process, so a spoofer that patches one of them does not
// automatically fool the others. Everything is read-only.

namespace Routes
{
    // ---- command-line tools (separate processes: immune to hooks inside this process)
    CString RunCommand(const CString& commandLine, DWORD timeoutMs = 10000);
    CString VolCommandSerial(wchar_t driveLetter);                       // `vol X:`
    CString HostnameCommand();                                           // `hostname`
    CString RegQueryCommand(LPCWSTR hklmSubKey, LPCWSTR value);          // `reg query HKLM\... /v ...`
    std::map<CString, CString> GetMacCommandByGuid();                    // `getmac`: adapter GUID -> MAC

    // One PowerShell run (Get-CimInstance / Get-ItemProperty / Get-PhysicalDisk / Get-NetAdapter).
    // Keys: board, uuid, bios, cpu, guid, pid, name, disk<N>, mac|<adapter>, perm|<adapter>.
    std::map<CString, CString> PowerShellProbe();

    // ---- registry through the native API (ntdll NtOpenKey / NtQueryValueKey), below advapi32
    CString NativeRegString(LPCWSTR ntKeyPath, LPCWSTR value);           // e.g. \Registry\Machine\SOFTWARE\...

    // ---- volumes
    CString NtfsVolumeSerial(wchar_t driveLetter);                       // FSCTL_GET_NTFS_VOLUME_DATA (low dword)

    // ---- processor
    CString CpuidProcessorIdAllCores();                                  // CPUID leaf 1 on every core; differing values are joined with " / "

    // ---- disks (handle opened with read+write access to \\.\PhysicalDriveN)
    CString ScsiInquirySerial(HANDLE disk);                              // SCSI INQUIRY, VPD page 0x80 (unit serial)
    CString SatIdentifySerial(HANDLE disk);                              // ATA IDENTIFY wrapped in SCSI (SAT, ATA PASS-THROUGH(12))
    CString StorageDeviceIdText(HANDLE disk);                            // IOCTL_STORAGE_QUERY_PROPERTY / device-ID identifiers (ASCII ones, joined)

    // ---- network (IP Helper)
    struct IfRow
    {
        CString guid;        // "{...}"
        CString alias;
        CString current;     // "AA-BB-CC-DD-EE-FF"
        CString permanent;
    };
    std::vector<IfRow> IfTable2();                                       // GetIfTable2: current and permanent address per interface

    // ---- SMBIOS through WMI's raw-table provider (root\WMI, MSSmBios_RawSMBiosTables)
    struct RawSmbios
    {
        bool ok = false;
        BYTE major = 0, minor = 0;
        std::vector<BYTE> table;   // structure table only, no header
    };
    RawSmbios WmiRawSmbios();
}
