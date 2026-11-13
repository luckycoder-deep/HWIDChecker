// Disks: storage descriptor, NVMe IDENTIFY (controller + namespace), ATA IDENTIFY DEVICE
// and the partition table identifier, all queried from the kernel on \GLOBAL??\PhysicalDriveN.

#include "Hwid.h"
#include <ntddstor.h>
#include <ntdddisk.h>
#include <ntddscsi.h>

#pragma alloc_text(PAGE, CollectDisks)

#define MAX_DISKS 32

static PCWSTR BusName(STORAGE_BUS_TYPE bus)
{
    switch (bus)
    {
    case BusTypeScsi:              return L"SCSI";
    case BusTypeAtapi:             return L"ATAPI";
    case BusTypeAta:               return L"ATA";
    case BusType1394:              return L"IEEE 1394";
    case BusTypeFibre:             return L"Fibre Channel";
    case BusTypeUsb:               return L"USB";
    case BusTypeRAID:              return L"RAID";
    case BusTypeiScsi:             return L"iSCSI";
    case BusTypeSas:               return L"SAS";
    case BusTypeSata:              return L"SATA";
    case BusTypeSd:                return L"SD";
    case BusTypeMmc:               return L"MMC";
    case BusTypeVirtual:           return L"Virtual";
    case BusTypeFileBackedVirtual: return L"File Backed Virtual";
    case BusTypeSpaces:            return L"Storage Spaces";
    case BusTypeNvme:              return L"NVMe";
    case BusTypeSCM:               return L"SCM";
    case BusTypeUfs:               return L"UFS";
    default:                       return L"Unknown";
    }
}

static VOID Prop(PWSTR out, ULONG disk, PCWSTR suffix)
{
    RtlStringCchPrintfW(out, HWIDDRV_PROPERTY_CCH, L"Disk %lu %ws", disk, suffix);
}

static BOOLEAN AllBytes(const UCHAR* p, ULONG n, UCHAR v)
{
    for (ULONG i = 0; i < n; ++i)
        if (p[i] != v)
            return FALSE;
    return TRUE;
}

// ------------------------------------------------------------------ storage descriptor

// Adds one NUL-terminated string field of a STORAGE_DEVICE_DESCRIPTOR (offset 0 / -1 = absent).
static VOID AddDescriptorString(HWID_LIST* list, HWIDDRV_KIND kind, ULONG disk, PCWSTR suffix,
                                const UCHAR* base, ULONG limit, ULONG offset)
{
    if (offset == 0 || offset == (ULONG)-1 || offset >= limit)
        return;

    ULONG length = 0;
    while (offset + length < limit && base[offset + length] != 0)
        ++length;

    WCHAR p[HWIDDRV_PROPERTY_CCH];
    Prop(p, disk, suffix);
    HwAddAnsi(list, kind, L"Disk", p, base + offset, length, FALSE);
}

static STORAGE_BUS_TYPE QueryDescriptor(HWID_LIST* list, HANDLE h, ULONG disk)
{
    STORAGE_BUS_TYPE bus = BusTypeUnknown;
    const ULONG size = 4096;
    PUCHAR buf = (PUCHAR)HwAlloc(size);
    if (!buf)
        return bus;

    STORAGE_PROPERTY_QUERY q = { StorageDeviceProperty, PropertyStandardQuery, { 0 } };
    ULONG got = 0;
    if (NT_SUCCESS(HwIoctl(h, IOCTL_STORAGE_QUERY_PROPERTY, &q, sizeof(q), buf, size, &got)) &&
        got >= sizeof(STORAGE_DEVICE_DESCRIPTOR))
    {
        const STORAGE_DEVICE_DESCRIPTOR* d = (const STORAGE_DEVICE_DESCRIPTOR*)buf;
        const ULONG limit = min(got, d->Size);
        WCHAR p[HWIDDRV_PROPERTY_CCH];

        bus = d->BusType;
        Prop(p, disk, L"Bus");
        HwAdd(list, HwidKindInfo, L"Disk", p, L"%ws", BusName(bus));

        AddDescriptorString(list, HwidKindInfo,   disk, L"Vendor",   buf, limit, d->VendorIdOffset);
        AddDescriptorString(list, HwidKindInfo,   disk, L"Product",  buf, limit, d->ProductIdOffset);
        AddDescriptorString(list, HwidKindInfo,   disk, L"Firmware", buf, limit, d->ProductRevisionOffset);
        AddDescriptorString(list, HwidKindSerial, disk, L"Serial",   buf, limit, d->SerialNumberOffset);
    }
    HwFree(buf);
    return bus;
}

// ------------------------------------------------------------------ NVMe IDENTIFY

#define HW_NVME_CNS_NAMESPACE    0   // Identify Namespace
#define HW_NVME_CNS_CONTROLLER   1   // Identify Controller
#define HW_NVME_DATA_LENGTH      4096

// Sends IDENTIFY through the storage stack. On success `data` receives up to 4096 bytes.
static BOOLEAN NvmeIdentify(HANDLE h, ULONG cns, ULONG nsid, UCHAR* data)
{
    const ULONG inSize  = FIELD_OFFSET(STORAGE_PROPERTY_QUERY, AdditionalParameters) + sizeof(STORAGE_PROTOCOL_SPECIFIC_DATA);
    const ULONG outSize = FIELD_OFFSET(STORAGE_PROTOCOL_DATA_DESCRIPTOR, ProtocolSpecificData) +
                          sizeof(STORAGE_PROTOCOL_SPECIFIC_DATA) + HW_NVME_DATA_LENGTH;
    const ULONG bufSize = max(inSize, outSize);

    PUCHAR buf = (PUCHAR)HwAlloc(bufSize);
    if (!buf)
        return FALSE;

    STORAGE_PROPERTY_QUERY* query = (STORAGE_PROPERTY_QUERY*)buf;
    query->PropertyId = StorageDeviceProtocolSpecificProperty;
    query->QueryType = PropertyStandardQuery;

    STORAGE_PROTOCOL_SPECIFIC_DATA* proto = (STORAGE_PROTOCOL_SPECIFIC_DATA*)query->AdditionalParameters;
    proto->ProtocolType = ProtocolTypeNvme;
    proto->DataType = NVMeDataTypeIdentify;
    proto->ProtocolDataRequestValue = cns;
    proto->ProtocolDataRequestSubValue = nsid;
    proto->ProtocolDataOffset = sizeof(STORAGE_PROTOCOL_SPECIFIC_DATA);
    proto->ProtocolDataLength = HW_NVME_DATA_LENGTH;

    ULONG got = 0;
    BOOLEAN ok = FALSE;
    if (NT_SUCCESS(HwIoctl(h, IOCTL_STORAGE_QUERY_PROPERTY, buf, inSize, buf, bufSize, &got)) &&
        got >= FIELD_OFFSET(STORAGE_PROTOCOL_DATA_DESCRIPTOR, ProtocolSpecificData) + sizeof(STORAGE_PROTOCOL_SPECIFIC_DATA))
    {
        const STORAGE_PROTOCOL_DATA_DESCRIPTOR* desc = (const STORAGE_PROTOCOL_DATA_DESCRIPTOR*)buf;
        const ULONG offset = FIELD_OFFSET(STORAGE_PROTOCOL_DATA_DESCRIPTOR, ProtocolSpecificData) +
                             desc->ProtocolSpecificData.ProtocolDataOffset;
        if (desc->ProtocolSpecificData.ProtocolDataLength >= HW_NVME_DATA_LENGTH &&
            offset + HW_NVME_DATA_LENGTH <= bufSize)
        {
            RtlCopyMemory(data, buf + offset, HW_NVME_DATA_LENGTH);
            ok = TRUE;
        }
    }
    HwFree(buf);
    return ok;
}

static VOID QueryNvme(HWID_LIST* list, HANDLE h, ULONG disk)
{
    UCHAR* data = (UCHAR*)HwAlloc(HW_NVME_DATA_LENGTH);
    if (!data)
        return;

    WCHAR p[HWIDDRV_PROPERTY_CCH];

    if (NvmeIdentify(h, HW_NVME_CNS_CONTROLLER, 0, data))
    {
        // Identify Controller: SN bytes 4..23, MN 24..63, FR 64..71.
        Prop(p, disk, L"NVMe Serial");
        HwAddAnsi(list, HwidKindSerial, L"Disk", p, data + 4, 20, FALSE);
        Prop(p, disk, L"NVMe Model");
        HwAddAnsi(list, HwidKindInfo, L"Disk", p, data + 24, 40, FALSE);
        Prop(p, disk, L"NVMe Firmware");
        HwAddAnsi(list, HwidKindInfo, L"Disk", p, data + 64, 8, FALSE);
    }

    RtlZeroMemory(data, HW_NVME_DATA_LENGTH);
    if (NvmeIdentify(h, HW_NVME_CNS_NAMESPACE, 1, data))
    {
        // Identify Namespace: NGUID bytes 104..119, EUI-64 bytes 120..127.
        WCHAR text[HWIDDRV_VALUE_CCH];
        if (!AllBytes(data + 104, 16, 0))
        {
            HwHex(text, ARRAYSIZE(text), data + 104, 16, 0);
            Prop(p, disk, L"NVMe Namespace NGUID");
            HwAdd(list, HwidKindHex, L"Disk", p, L"%ws", text);
        }
        if (!AllBytes(data + 120, 8, 0))
        {
            HwHex(text, ARRAYSIZE(text), data + 120, 8, 0);
            Prop(p, disk, L"NVMe Namespace EUI64");
            HwAdd(list, HwidKindHex, L"Disk", p, L"%ws", text);
        }
    }
    HwFree(data);
}

// ------------------------------------------------------------------ ATA IDENTIFY DEVICE

typedef struct _HW_ATA_REQUEST
{
    ATA_PASS_THROUGH_EX Apt;
    UCHAR Data[512];
} HW_ATA_REQUEST;

static VOID QueryAta(HWID_LIST* list, HANDLE h, ULONG disk)
{
    HW_ATA_REQUEST* req = (HW_ATA_REQUEST*)HwAlloc(sizeof(*req));
    if (!req)
        return;

    req->Apt.Length = sizeof(ATA_PASS_THROUGH_EX);
    req->Apt.AtaFlags = ATA_FLAGS_DATA_IN | ATA_FLAGS_DRDY_REQUIRED;
    req->Apt.DataTransferLength = sizeof(req->Data);
    req->Apt.TimeOutValue = 5;
    req->Apt.DataBufferOffset = FIELD_OFFSET(HW_ATA_REQUEST, Data);
    req->Apt.CurrentTaskFile[6] = 0xEC;   // IDENTIFY DEVICE

    ULONG got = 0;
    if (NT_SUCCESS(HwIoctl(h, IOCTL_ATA_PASS_THROUGH, req, sizeof(*req), req, sizeof(*req), &got)) &&
        got >= sizeof(*req))
    {
        WCHAR p[HWIDDRV_PROPERTY_CCH];
        // Words 10..19 serial, 23..26 firmware, 27..46 model; ATA strings are byte-swapped per word.
        Prop(p, disk, L"ATA Serial");
        HwAddAnsi(list, HwidKindSerial, L"Disk", p, req->Data + 20, 20, TRUE);
        Prop(p, disk, L"ATA Firmware");
        HwAddAnsi(list, HwidKindInfo, L"Disk", p, req->Data + 46, 8, TRUE);
        Prop(p, disk, L"ATA Model");
        HwAddAnsi(list, HwidKindInfo, L"Disk", p, req->Data + 54, 40, TRUE);
    }
    HwFree(req);
}

// ------------------------------------------------------------------ partition table identifier

static VOID QueryLayout(HWID_LIST* list, HANDLE h, ULONG disk)
{
    const ULONG size = 32 * 1024;   // room for a 128-entry GPT
    PUCHAR buf = (PUCHAR)HwAlloc(size);
    if (!buf)
        return;

    ULONG got = 0;
    if (NT_SUCCESS(HwIoctl(h, IOCTL_DISK_GET_DRIVE_LAYOUT_EX, NULL, 0, buf, size, &got)) &&
        got >= sizeof(DRIVE_LAYOUT_INFORMATION_EX))
    {
        const DRIVE_LAYOUT_INFORMATION_EX* layout = (const DRIVE_LAYOUT_INFORMATION_EX*)buf;
        WCHAR p[HWIDDRV_PROPERTY_CCH];

        if (layout->PartitionStyle == PARTITION_STYLE_MBR)
        {
            Prop(p, disk, L"MBR Signature");
            HwAdd(list, HwidKindHex, L"Disk", p, L"%08X", layout->Mbr.Signature);
        }
        else if (layout->PartitionStyle == PARTITION_STYLE_GPT)
        {
            WCHAR text[64];
            HwGuid(text, ARRAYSIZE(text), &layout->Gpt.DiskId);
            Prop(p, disk, L"GPT Disk GUID");
            HwAdd(list, HwidKindGuid, L"Disk", p, L"%ws", text);
        }
    }
    HwFree(buf);
}

// ------------------------------------------------------------------ entry point

VOID CollectDisks(HWID_LIST* list)
{
    PAGED_CODE();

    for (ULONG i = 0; i < MAX_DISKS; ++i)
    {
        WCHAR path[64];
        RtlStringCchPrintfW(path, ARRAYSIZE(path), L"\\GLOBAL??\\PhysicalDrive%lu", i);

        // ATA pass-through (IDENTIFY DEVICE) needs a handle opened with write access;
        // fall back to read-only and skip that one query if it is refused.
        HANDLE h = NULL;
        BOOLEAN canWrite = TRUE;
        NTSTATUS status = HwOpen(path, GENERIC_READ | GENERIC_WRITE, 0, &h);
        if (!NT_SUCCESS(status))
        {
            canWrite = FALSE;
            status = HwOpen(path, GENERIC_READ, 0, &h);
        }
        if (!NT_SUCCESS(status))
            continue;

        const STORAGE_BUS_TYPE bus = QueryDescriptor(list, h, i);

        if (bus == BusTypeNvme)
            QueryNvme(list, h, i);
        else if (canWrite && (bus == BusTypeAta || bus == BusTypeSata || bus == BusTypeRAID || bus == BusTypeScsi))
            QueryAta(list, h, i);

        QueryLayout(list, h, i);
        ZwClose(h);
    }
}
