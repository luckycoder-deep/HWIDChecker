// SMBIOS: raw table from the 'RSMB' firmware table provider, parsed in the kernel.
// Structure layouts follow DMTF DSP0134.

#include "Hwid.h"

#pragma alloc_text(PAGE, HwGetRawSmbios)
#pragma alloc_text(PAGE, CollectSmbios)

#define RSMB_SIGNATURE  'RSMB'

#pragma pack(push, 1)
typedef struct _RAW_SMBIOS_DATA
{
    UCHAR Used20CallingMethod;
    UCHAR MajorVersion;
    UCHAR MinorVersion;
    UCHAR DmiRevision;
    ULONG Length;
    UCHAR TableData[1];
} RAW_SMBIOS_DATA;

typedef struct _SMBIOS_HEADER
{
    UCHAR Type;
    UCHAR Length;
    USHORT Handle;
} SMBIOS_HEADER;
#pragma pack(pop)

NTSTATUS HwGetRawSmbios(PUCHAR* data, PULONG length)
{
    PAGED_CODE();
    *data = NULL;
    *length = 0;

    ULONG size = 0;
    NTSTATUS status = ExGetSystemFirmwareTable(RSMB_SIGNATURE, 0, NULL, 0, &size);
    if (size == 0)
        return NT_SUCCESS(status) ? STATUS_NOT_FOUND : status;

    PUCHAR buf = (PUCHAR)HwAlloc(size);
    if (!buf)
        return STATUS_INSUFFICIENT_RESOURCES;

    status = ExGetSystemFirmwareTable(RSMB_SIGNATURE, 0, buf, size, &size);
    if (!NT_SUCCESS(status))
    {
        HwFree(buf);
        return status;
    }

    *data = buf;
    *length = size;
    return STATUS_SUCCESS;
}

// ------------------------------------------------------------------ parsing

typedef struct _SMBIOS_STRUCT
{
    const UCHAR* Formatted;   // starts with SMBIOS_HEADER
    ULONG FormattedLength;
    const UCHAR* Strings;     // string-set
    ULONG StringsLength;      // up to and excluding the terminating double NUL
} SMBIOS_STRUCT;

static UCHAR Byte(const SMBIOS_STRUCT* s, ULONG offset)
{
    return offset < s->FormattedLength ? s->Formatted[offset] : 0;
}

static USHORT Word(const SMBIOS_STRUCT* s, ULONG offset)
{
    return offset + 1 < s->FormattedLength ? *(const USHORT UNALIGNED*)(s->Formatted + offset) : 0;
}

// Finds string number `index` (1-based) referenced by the byte at `offset`.
static const UCHAR* String(const SMBIOS_STRUCT* s, ULONG offset, PULONG length)
{
    *length = 0;
    UCHAR index = Byte(s, offset);
    if (index == 0)
        return NULL;

    ULONG pos = 0;
    for (UCHAR n = 1; pos < s->StringsLength; ++n)
    {
        ULONG start = pos;
        while (pos < s->StringsLength && s->Strings[pos])
            ++pos;
        if (n == index)
        {
            *length = pos - start;
            return s->Strings + start;
        }
        ++pos;   // skip NUL
    }
    return NULL;
}

static VOID AddString(HWID_LIST* list, HWIDDRV_KIND kind, PCWSTR category, PCWSTR property,
                      const SMBIOS_STRUCT* s, ULONG offset)
{
    ULONG len = 0;
    const UCHAR* text = String(s, offset, &len);
    if (text)
        HwAddAnsi(list, kind, category, property, text, len, FALSE);
}

static VOID AddIndexedString(HWID_LIST* list, HWIDDRV_KIND kind, PCWSTR category, PCWSTR prefix,
                             ULONG index, PCWSTR suffix, const SMBIOS_STRUCT* s, ULONG offset)
{
    WCHAR property[HWIDDRV_PROPERTY_CCH];
    RtlStringCchPrintfW(property, ARRAYSIZE(property), L"%ws %lu %ws", prefix, index, suffix);
    AddString(list, kind, category, property, s, offset);
}

static VOID ParseBios(HWID_LIST* list, const SMBIOS_STRUCT* s)          // type 0
{
    AddString(list, HwidKindInfo, L"BIOS", L"Vendor", s, 0x04);
    AddString(list, HwidKindInfo, L"BIOS", L"Version", s, 0x05);
    AddString(list, HwidKindInfo, L"BIOS", L"Release Date", s, 0x08);
}

static VOID ParseSystem(HWID_LIST* list, const SMBIOS_STRUCT* s, UCHAR major, UCHAR minor)   // type 1
{
    AddString(list, HwidKindInfo, L"System", L"Manufacturer", s, 0x04);
    AddString(list, HwidKindInfo, L"System", L"Product", s, 0x05);
    AddString(list, HwidKindInfo, L"System", L"Version", s, 0x06);
    AddString(list, HwidKindSerial, L"System", L"Serial Number", s, 0x07);

    if (s->FormattedLength >= 0x19)
    {
        const UCHAR* u = s->Formatted + 0x08;
        BOOLEAN allZero = TRUE, allFF = TRUE;
        for (int i = 0; i < 16; ++i)
        {
            allZero = allZero && u[i] == 0x00;
            allFF = allFF && u[i] == 0xFF;
        }
        if (!allZero && !allFF)
        {
            // From SMBIOS 2.6 the first three fields are little-endian (as Windows displays them).
            const BOOLEAN le = (major > 2) || (major == 2 && minor >= 6);
            ULONG d1 = le ? (u[0] | (u[1] << 8) | (u[2] << 16) | ((ULONG)u[3] << 24))
                          : (((ULONG)u[0] << 24) | (u[1] << 16) | (u[2] << 8) | u[3]);
            USHORT d2 = le ? (USHORT)(u[4] | (u[5] << 8)) : (USHORT)((u[4] << 8) | u[5]);
            USHORT d3 = le ? (USHORT)(u[6] | (u[7] << 8)) : (USHORT)((u[6] << 8) | u[7]);
            HwAdd(list, HwidKindGuid, L"System", L"UUID",
                  L"%08X-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X",
                  d1, d2, d3, u[8], u[9], u[10], u[11], u[12], u[13], u[14], u[15]);
        }
    }

    if (s->FormattedLength >= 0x1B)
    {
        AddString(list, HwidKindInfo, L"System", L"SKU", s, 0x19);
        AddString(list, HwidKindInfo, L"System", L"Family", s, 0x1A);
    }
}

static VOID ParseBaseboard(HWID_LIST* list, const SMBIOS_STRUCT* s, ULONG index)   // type 2
{
    if (index == 0)
    {
        AddString(list, HwidKindInfo, L"Motherboard", L"Manufacturer", s, 0x04);
        AddString(list, HwidKindInfo, L"Motherboard", L"Product", s, 0x05);
        AddString(list, HwidKindInfo, L"Motherboard", L"Version", s, 0x06);
        AddString(list, HwidKindSerial, L"Motherboard", L"Serial Number", s, 0x07);
        AddString(list, HwidKindSerial, L"Motherboard", L"Asset Tag", s, 0x08);
        return;
    }
    AddIndexedString(list, HwidKindInfo, L"Motherboard", L"Board", index, L"Product", s, 0x05);
    AddIndexedString(list, HwidKindSerial, L"Motherboard", L"Board", index, L"Serial", s, 0x07);
}

static VOID ParseChassis(HWID_LIST* list, const SMBIOS_STRUCT* s, ULONG index)     // type 3
{
    AddIndexedString(list, HwidKindInfo, L"Chassis", L"Chassis", index, L"Manufacturer", s, 0x04);
    AddIndexedString(list, HwidKindSerial, L"Chassis", L"Chassis", index, L"Serial", s, 0x07);
    AddIndexedString(list, HwidKindSerial, L"Chassis", L"Chassis", index, L"Asset Tag", s, 0x08);
}

static VOID ParseProcessor(HWID_LIST* list, const SMBIOS_STRUCT* s, ULONG index)   // type 4
{
    if (s->FormattedLength < 0x1A)
        return;
    if ((Byte(s, 0x18) & 0x40) == 0)   // socket not populated
        return;

    AddIndexedString(list, HwidKindInfo, L"CPU", L"Socket", index, L"Designation", s, 0x04);
    AddIndexedString(list, HwidKindInfo, L"CPU", L"Socket", index, L"Version", s, 0x10);

    // Processor ID: 8 bytes, printed as WMI does (EDX:EAX of CPUID leaf 1).
    const UCHAR* id = s->Formatted + 0x08;
    WCHAR property[HWIDDRV_PROPERTY_CCH];
    RtlStringCchPrintfW(property, ARRAYSIZE(property), L"Socket %lu SMBIOS Processor ID", index);
    HwAdd(list, HwidKindHex, L"CPU", property, L"%02X%02X%02X%02X%02X%02X%02X%02X",
          id[7], id[6], id[5], id[4], id[3], id[2], id[1], id[0]);

    if (s->FormattedLength >= 0x23)
    {
        AddIndexedString(list, HwidKindSerial, L"CPU", L"Socket", index, L"Serial", s, 0x20);
        AddIndexedString(list, HwidKindSerial, L"CPU", L"Socket", index, L"Asset Tag", s, 0x21);
        AddIndexedString(list, HwidKindInfo, L"CPU", L"Socket", index, L"Part Number", s, 0x22);
    }
}

static VOID ParseMemory(HWID_LIST* list, const SMBIOS_STRUCT* s, PULONG index)     // type 17
{
    if (s->FormattedLength < 0x1B)
        return;
    USHORT size = Word(s, 0x0C);
    if (size == 0 || size == 0xFFFF)   // empty slot / unknown
        return;

    ULONG i = (*index)++;
    AddIndexedString(list, HwidKindInfo, L"Memory", L"RAM", i, L"Slot", s, 0x10);
    AddIndexedString(list, HwidKindInfo, L"Memory", L"RAM", i, L"Bank", s, 0x11);
    AddIndexedString(list, HwidKindInfo, L"Memory", L"RAM", i, L"Manufacturer", s, 0x17);
    AddIndexedString(list, HwidKindSerial, L"Memory", L"RAM", i, L"Serial", s, 0x18);
    AddIndexedString(list, HwidKindSerial, L"Memory", L"RAM", i, L"Asset Tag", s, 0x19);
    AddIndexedString(list, HwidKindInfo, L"Memory", L"RAM", i, L"Part Number", s, 0x1A);
}

VOID CollectSmbios(HWID_LIST* list)
{
    PAGED_CODE();

    PUCHAR raw = NULL;
    ULONG rawLength = 0;
    NTSTATUS status = HwGetRawSmbios(&raw, &rawLength);
    if (!NT_SUCCESS(status))
    {
        HwAdd(list, HwidKindInfo, L"SMBIOS", L"Error", L"ExGetSystemFirmwareTable failed (0x%08X)", status);
        return;
    }

    const ULONG headerSize = FIELD_OFFSET(RAW_SMBIOS_DATA, TableData);
    if (rawLength < headerSize)
    {
        HwFree(raw);
        return;
    }

    const RAW_SMBIOS_DATA* smb = (const RAW_SMBIOS_DATA*)raw;
    const ULONG tableLength = min(smb->Length, rawLength - headerSize);
    const UCHAR* table = smb->TableData;

    HwAdd(list, HwidKindInfo, L"SMBIOS", L"Version", L"%u.%u", smb->MajorVersion, smb->MinorVersion);

    ULONG boards = 0, chassis = 0, sockets = 0, dimms = 0;
    ULONG pos = 0;
    while (pos + sizeof(SMBIOS_HEADER) <= tableLength)
    {
        const SMBIOS_HEADER* h = (const SMBIOS_HEADER*)(table + pos);
        if (h->Length < sizeof(SMBIOS_HEADER) || pos + h->Length > tableLength)
            break;

        // String-set ends with a double NUL.
        ULONG strStart = pos + h->Length;
        ULONG end = strStart;
        while (end + 1 < tableLength && !(table[end] == 0 && table[end + 1] == 0))
            ++end;
        if (end + 1 >= tableLength)
            break;

        SMBIOS_STRUCT s;
        s.Formatted = table + pos;
        s.FormattedLength = h->Length;
        s.Strings = table + strStart;
        s.StringsLength = end - strStart;

        switch (h->Type)
        {
        case 0:  ParseBios(list, &s); break;
        case 1:  ParseSystem(list, &s, smb->MajorVersion, smb->MinorVersion); break;
        case 2:  ParseBaseboard(list, &s, boards++); break;
        case 3:  ParseChassis(list, &s, chassis++); break;
        case 4:  ParseProcessor(list, &s, sockets++); break;
        case 17: ParseMemory(list, &s, &dimms); break;
        default: break;
        }

        if (h->Type == 127)   // end-of-table
            break;
        pos = end + 2;
    }

    HwFree(raw);
}
