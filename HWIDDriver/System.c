// Read-only collectors for volumes, network adapters, monitors and Windows identifiers.
//
// Everything here only queries state; nothing is written to the registry, the devices or the
// file systems. Network adapters report both the permanent (burned-in) and the current MAC
// address so a mismatch between the two is visible.

#include "Hwid.h"

#pragma alloc_text(PAGE, CollectVolumes)
#pragma alloc_text(PAGE, CollectNetwork)
#pragma alloc_text(PAGE, CollectMonitors)
#pragma alloc_text(PAGE, CollectWindows)

#define REG_MACHINE L"\\Registry\\Machine\\"

// ------------------------------------------------------------------ volumes

// Serial number straight from the volume's boot sector (what is physically stored on the disk),
// bypassing the file system driver's cached copy. The 32-bit "XXXX-XXXX" serial Windows shows is
// the low dword of the NTFS serial; FAT / exFAT store it as a dword.
static BOOLEAN BootSectorSerial(const UCHAR* b, PULONG serial)
{
    if (RtlCompareMemory(b + 3, "NTFS    ", 8) == 8)
        *serial = *(const ULONG UNALIGNED*)(b + 0x48);
    else if (RtlCompareMemory(b + 3, "EXFAT   ", 8) == 8)
        *serial = *(const ULONG UNALIGNED*)(b + 0x64);
    else if (RtlCompareMemory(b + 0x52, "FAT32   ", 8) == 8)
        *serial = *(const ULONG UNALIGNED*)(b + 0x43);
    else if (RtlCompareMemory(b + 0x36, "FAT", 3) == 3)      // FAT12 / FAT16
        *serial = *(const ULONG UNALIGNED*)(b + 0x27);
    else
        return FALSE;
    return TRUE;
}

#define BOOT_READ_SIZE 4096   // a multiple of every sector size in use (512 / 4096)

static BOOLEAN ReadBootSectorSerial(WCHAR letter, PULONG serial)
{
    WCHAR path[] = L"\\??\\X:";
    path[4] = letter;

    HANDLE raw = NULL;
    if (!NT_SUCCESS(HwOpen(path, FILE_READ_DATA, 0, &raw)))
        return FALSE;

    BOOLEAN ok = FALSE;
    PUCHAR buf = (PUCHAR)HwAlloc(BOOT_READ_SIZE);
    if (buf)
    {
        IO_STATUS_BLOCK iosb = { 0 };
        LARGE_INTEGER offset = { 0 };
        if (NT_SUCCESS(ZwReadFile(raw, NULL, NULL, NULL, &iosb, buf, BOOT_READ_SIZE, &offset, NULL)) &&
            iosb.Information >= 512)
            ok = BootSectorSerial(buf, serial);
        HwFree(buf);
    }
    ZwClose(raw);
    return ok;
}

VOID CollectVolumes(HWID_LIST* list)
{
    PAGED_CODE();

    for (WCHAR letter = L'C'; letter <= L'Z'; ++letter)
    {
        WCHAR path[] = L"\\??\\X:\\";
        path[4] = letter;

        HANDLE h = NULL;
        if (!NT_SUCCESS(HwOpen(path, FILE_READ_ATTRIBUTES, FILE_DIRECTORY_FILE, &h)))
            continue;

        IO_STATUS_BLOCK iosb = { 0 };
        FILE_FS_DEVICE_INFORMATION dev = { 0 };
        if (NT_SUCCESS(ZwQueryVolumeInformationFile(h, &iosb, &dev, sizeof(dev), FileFsDeviceInformation)) &&
            dev.DeviceType == FILE_DEVICE_DISK_FILE_SYSTEM &&
            !(dev.Characteristics & (FILE_REMOVABLE_MEDIA | FILE_REMOTE_DEVICE)))
        {
            union
            {
                FILE_FS_VOLUME_INFORMATION info;
                UCHAR raw[sizeof(FILE_FS_VOLUME_INFORMATION) + 64 * sizeof(WCHAR)];
            } v;
            RtlZeroMemory(&v, sizeof(v));

            if (NT_SUCCESS(ZwQueryVolumeInformationFile(h, &iosb, &v, sizeof(v), FileFsVolumeInformation)))
            {
                WCHAR prop[HWIDDRV_PROPERTY_CCH];
                RtlStringCchPrintfW(prop, ARRAYSIZE(prop), L"Volume %wc: Serial", letter);
                // "Serial": the file system's answer. "Boot Sector Serial": read off the disk itself.
                const ULONG serial = v.info.VolumeSerialNumber;
                HwAdd(list, HwidKindHex, L"Volume", prop, L"%04X-%04X", (serial >> 16) & 0xFFFF, serial & 0xFFFF);

                ULONG onDisk = 0;
                if (ReadBootSectorSerial(letter, &onDisk))
                {
                    RtlStringCchPrintfW(prop, ARRAYSIZE(prop), L"Volume %wc: Boot Sector Serial", letter);
                    HwAdd(list, HwidKindHex, L"Volume", prop, L"%04X-%04X", (onDisk >> 16) & 0xFFFF, onDisk & 0xFFFF);
                }
            }
        }
        ZwClose(h);
    }
}

// ------------------------------------------------------------------ network

#define NET_CLASS_KEY  REG_MACHINE L"SYSTEM\\CurrentControlSet\\Control\\Network\\{4D36E972-E325-11CE-BFC1-08002BE10318}"

// NDIS query through the adapter's device object (same path ipconfig-style tools use).
#define HW_IOCTL_NDIS_QUERY_GLOBAL_STATS   0x00170002
#define HW_OID_802_3_PERMANENT_ADDRESS     0x01010101
#define HW_OID_802_3_CURRENT_ADDRESS       0x01010102

static BOOLEAN QueryMac(HANDLE adapter, ULONG oid, UCHAR mac[6])
{
    UCHAR out[16] = { 0 };
    ULONG got = 0;
    NTSTATUS status = HwIoctl(adapter, HW_IOCTL_NDIS_QUERY_GLOBAL_STATS, &oid, sizeof(oid), out, sizeof(out), &got);
    if (!NT_SUCCESS(status) || got < 6)
        return FALSE;
    RtlCopyMemory(mac, out, 6);
    return TRUE;
}

VOID CollectNetwork(HWID_LIST* list)
{
    PAGED_CODE();

    HANDLE root = NULL;
    if (!NT_SUCCESS(HwRegOpen(NULL, NET_CLASS_KEY, &root)))
        return;

    for (ULONG i = 0; i < 64; ++i)
    {
        WCHAR guid[64];
        if (!NT_SUCCESS(HwRegEnumKey(root, i, guid, ARRAYSIZE(guid))))
            break;
        if (guid[0] != L'{')
            continue;

        WCHAR connKey[200], pnp[128] = { 0 }, name[64] = { 0 };
        RtlStringCchPrintfW(connKey, ARRAYSIZE(connKey), NET_CLASS_KEY L"\\%ws\\Connection", guid);

        // Only real adapters carry a PnP instance id; software-only (ROOT\) ones are skipped.
        if (!NT_SUCCESS(HwRegReadString(connKey, L"PnpInstanceID", pnp, ARRAYSIZE(pnp))) || pnp[0] == 0)
            continue;
        if (_wcsnicmp(pnp, L"ROOT\\", 5) == 0)
            continue;
        if (!NT_SUCCESS(HwRegReadString(connKey, L"Name", name, ARRAYSIZE(name))) || name[0] == 0)
            RtlStringCchPrintfW(name, ARRAYSIZE(name), L"Adapter %lu", i);

        WCHAR devPath[100];
        RtlStringCchPrintfW(devPath, ARRAYSIZE(devPath), L"\\??\\%ws", guid);

        HANDLE adapter = NULL;
        if (!NT_SUCCESS(HwOpen(devPath, GENERIC_READ, 0, &adapter)))
            continue;

        UCHAR mac[6];
        WCHAR prop[HWIDDRV_PROPERTY_CCH], text[32];

        if (QueryMac(adapter, HW_OID_802_3_PERMANENT_ADDRESS, mac))
        {
            HwHex(text, ARRAYSIZE(text), mac, 6, L'-');
            RtlStringCchPrintfW(prop, ARRAYSIZE(prop), L"%.40ws Permanent MAC", name);
            HwAdd(list, HwidKindMac, L"Network", prop, L"%ws", text);
        }
        if (QueryMac(adapter, HW_OID_802_3_CURRENT_ADDRESS, mac))
        {
            HwHex(text, ARRAYSIZE(text), mac, 6, L'-');
            RtlStringCchPrintfW(prop, ARRAYSIZE(prop), L"%.40ws Current MAC", name);
            HwAdd(list, HwidKindMac, L"Network", prop, L"%ws", text);
        }
        ZwClose(adapter);
    }
    ZwClose(root);
}

// ------------------------------------------------------------------ monitors (EDID)

#define MAX_MONITORS 8

// Copies an EDID descriptor text field (13 bytes, terminated by 0x0A) into a NUL-terminated string.
static VOID EdidText(const UCHAR* src, UCHAR out[14])
{
    RtlCopyMemory(out, src, 13);
    out[13] = 0;
    for (ULONG i = 0; i < 13; ++i)
        if (out[i] == 0x0A)
        {
            out[i] = 0;
            break;
        }
}

static VOID ParseEdid(HWID_LIST* list, ULONG index, const UCHAR* e, ULONG length)
{
    static const UCHAR header[8] = { 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00 };
    if (length < 128 || RtlCompareMemory(e, header, sizeof(header)) != sizeof(header))
        return;

    WCHAR prop[HWIDDRV_PROPERTY_CCH];

    const WCHAR mfg[4] = { (WCHAR)(L'@' + ((e[8] >> 2) & 0x1F)),
                           (WCHAR)(L'@' + (((e[8] & 0x03) << 3) | (e[9] >> 5))),
                           (WCHAR)(L'@' + (e[9] & 0x1F)), 0 };
    RtlStringCchPrintfW(prop, ARRAYSIZE(prop), L"Monitor %lu Manufacturer", index);
    HwAdd(list, HwidKindInfo, L"Monitor", prop, L"%ws", mfg);

    RtlStringCchPrintfW(prop, ARRAYSIZE(prop), L"Monitor %lu Product Code", index);
    HwAdd(list, HwidKindHex, L"Monitor", prop, L"%04X", (ULONG)e[10] | ((ULONG)e[11] << 8));

    const ULONG serial = (ULONG)e[12] | ((ULONG)e[13] << 8) | ((ULONG)e[14] << 16) | ((ULONG)e[15] << 24);
    if (serial)
    {
        RtlStringCchPrintfW(prop, ARRAYSIZE(prop), L"Monitor %lu Serial Number", index);
        HwAdd(list, HwidKindHex, L"Monitor", prop, L"%08X", serial);
    }

    static const ULONG descriptorOffsets[4] = { 54, 72, 90, 108 };
    for (ULONG d = 0; d < 4; ++d)
    {
        const UCHAR* desc = e + descriptorOffsets[d];
        if (desc[0] != 0 || desc[1] != 0 || desc[2] != 0)
            continue;

        UCHAR text[14];
        if (desc[3] == 0xFC)        // monitor name
        {
            EdidText(desc + 5, text);
            RtlStringCchPrintfW(prop, ARRAYSIZE(prop), L"Monitor %lu Name", index);
            HwAddAnsi(list, HwidKindInfo, L"Monitor", prop, text, (ULONG)strlen((const char*)text), FALSE);
        }
        else if (desc[3] == 0xFF)   // serial number text
        {
            EdidText(desc + 5, text);
            RtlStringCchPrintfW(prop, ARRAYSIZE(prop), L"Monitor %lu Serial", index);
            HwAddAnsi(list, HwidKindSerial, L"Monitor", prop, text, (ULONG)strlen((const char*)text), FALSE);
        }
    }
}

VOID CollectMonitors(HWID_LIST* list)
{
    PAGED_CODE();

    HANDLE display = NULL;
    if (!NT_SUCCESS(HwRegOpen(NULL, REG_MACHINE L"SYSTEM\\CurrentControlSet\\Enum\\DISPLAY", &display)))
        return;

    ULONG found = 0;
    for (ULONG m = 0; m < 16 && found < MAX_MONITORS; ++m)
    {
        WCHAR model[128];
        if (!NT_SUCCESS(HwRegEnumKey(display, m, model, ARRAYSIZE(model))))
            break;

        HANDLE modelKey = NULL;
        if (!NT_SUCCESS(HwRegOpen(display, model, &modelKey)))
            continue;

        for (ULONG n = 0; n < 8 && found < MAX_MONITORS; ++n)
        {
            WCHAR instance[128], rel[200];
            if (!NT_SUCCESS(HwRegEnumKey(modelKey, n, instance, ARRAYSIZE(instance))))
                break;
            RtlStringCchPrintfW(rel, ARRAYSIZE(rel), L"%ws\\Device Parameters", instance);

            ULONG type = 0, length = 0;
            PUCHAR edid = NULL;
            if (NT_SUCCESS(HwRegReadValue(modelKey, rel, L"EDID", &type, &edid, &length)))
            {
                const ULONG before = list->Count;
                ParseEdid(list, found + 1, edid, length);
                if (list->Count != before)
                    ++found;
                HwFree(edid);
            }
        }
        ZwClose(modelKey);
    }
    ZwClose(display);
}

// ------------------------------------------------------------------ Windows

static VOID AddRegString(HWID_LIST* list, HWIDDRV_KIND kind, PCWSTR property, PCWSTR key, PCWSTR value)
{
    WCHAR buf[HWIDDRV_VALUE_CCH] = { 0 };
    if (NT_SUCCESS(HwRegReadString(key, value, buf, ARRAYSIZE(buf))))
        HwAdd(list, kind, L"Windows", property, L"%ws", buf);   // HwAdd drops empty values
}

VOID CollectWindows(HWID_LIST* list)
{
    PAGED_CODE();

    AddRegString(list, HwidKindComputerName, L"Computer Name",
                 REG_MACHINE L"SYSTEM\\CurrentControlSet\\Control\\ComputerName\\ActiveComputerName", L"ComputerName");
    AddRegString(list, HwidKindGuid, L"MachineGuid",
                 REG_MACHINE L"SOFTWARE\\Microsoft\\Cryptography", L"MachineGuid");
    AddRegString(list, HwidKindProductId, L"Product ID",
                 REG_MACHINE L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"ProductId");
    AddRegString(list, HwidKindGuid, L"SQM Machine ID",
                 REG_MACHINE L"SOFTWARE\\Microsoft\\SQMClient", L"MachineId");
    AddRegString(list, HwidKindGuid, L"Hardware Profile GUID",
                 REG_MACHINE L"SYSTEM\\CurrentControlSet\\Control\\IDConfigDB\\Hardware Profiles\\0001", L"HwProfileGuid");
}
