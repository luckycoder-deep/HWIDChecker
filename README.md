# HWID Checker

MFC dialog app (Visual Studio 2022, v143, C++17) that lists this machine's hardware and OS identifiers and can diff them against a saved snapshot.

## What it reads

| Category    | Source                                   | Values                                     |
|-------------|------------------------------------------|--------------------------------------------|
| System      | `Win32_ComputerSystemProduct`            | SMBIOS UUID, serial, vendor, model         |
| Motherboard | `Win32_BaseBoard`                        | Manufacturer, product, serial, version     |
| BIOS        | `Win32_BIOS`                             | Vendor, serial, version, release date      |
| Chassis     | `Win32_SystemEnclosure`                  | Serial, asset tag                          |
| CPU         | `Win32_Processor`                        | Name, ProcessorId                          |
| Disk        | `Win32_DiskDrive`                        | Model, serial, PNP device ID               |
| Memory      | `Win32_PhysicalMemory`                   | Slot, manufacturer, part number, serial    |
| GPU         | `Win32_VideoController`                  | Name, PNP device ID                        |
| Monitor     | `ROOT\WMI` `WmiMonitorID` (EDID)         | Manufacturer, name, serial                 |
| Volume      | `GetVolumeInformationW` (fixed drives)   | Volume serial                              |
| Network     | `GetAdaptersAddresses`                   | MAC per adapter                            |
| Windows     | Registry / Win32                         | Computer name, MachineGuid, ProductId, SQM MachineId, HW profile GUID |

## Features

- **Refresh**: collect the values again.
- **Copy All**: copy every row to the clipboard as tab-separated text.
- **Export...**: save a snapshot (`.txt`, UTF-8, `Category<TAB>Property<TAB>Value`).
- **Compare...**: load a snapshot and diff it against the current values. Rows are colored: green = unchanged, red = changed, yellow = new. The *Snapshot* column shows the old value, and the status bar counts changed, new and missing entries.

## Build

Open `HWIDChecker.sln`, choose **x64**, then Debug or Release, and build. You need the *Desktop development with C++* workload and the *C++ MFC for v143* component.

From the command line:

```
MSBuild HWIDChecker.sln -p:Configuration=Release -p:Platform=x64
```

The output goes to `bin\<Platform>\<Configuration>\HWIDChecker.exe`.

## Code layout

```text
HWIDChecker/
  HwidCollector.h/.cpp   collection logic (WMI wrapper + Win32/registry readers), UI-independent
  HWIDCheckerDlg.h/.cpp  list view, layout, copy/export/compare
  HWIDChecker.h/.cpp     app class: COM init, visual styles
  HWIDChecker.rc         dialog + icon
```

To add a new identifier, add a query or reader in `HwidCollector.cpp` that pushes `{category, property, value}`. Keep `category + property` unique, because snapshot comparison uses it as the key.

## Kernel driver (read-only)

`HWIDDriver/` is a small WDM driver that reads the identifiers at kernel level, and the app displays what it returns. The driver only answers three read-only IOCTLs (`GET_VERSION`, `QUERY_ALL`, `GET_SMBIOS`, see `Shared/HwidDrvShared.h`) and never writes to devices, the registry or the file system. Its device is restricted to SYSTEM and Administrators.

| Category | Read from |
|----------|-----------|
| System / board / BIOS / chassis / memory | Raw SMBIOS table |
| CPU | `CPUID` |
| Disk | Storage descriptor, NVMe IDENTIFY, ATA IDENTIFY, partition table ID |
| Volume | Volume serial from the file system |
| Network | Permanent and current MAC through NDIS |
| Monitor | EDID from the registry |
| Windows | MachineGuid, product ID, computer name, SQM ID, hardware profile GUID |

Build both with `MSBuild HWIDChecker.sln -p:Configuration=Release -p:Platform=x64` (needs the WDK). Both outputs land in `bin\x64\<Configuration>\`; keep `HWIDDriver.sys` next to `HWIDChecker.exe`.

The app must run as administrator. It installs and starts the `HwidDrv` service on launch and stops and removes it on exit if it installed it. The driver is not production-signed, so load it on a test machine with test signing enabled (`bcdedit /set testsigning on`, then reboot).
