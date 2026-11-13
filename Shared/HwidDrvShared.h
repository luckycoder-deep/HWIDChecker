// Contract between HWIDDriver.sys (kernel) and HWIDChecker.exe (user mode).
// Plain C, included by both sides. Bump HWIDDRV_VERSION on any layout change.
#pragma once

#define HWIDDRV_VERSION        1

#define HWIDDRV_SERVICE_NAME   L"HwidDrv"
#define HWIDDRV_DEVICE_NAME    L"\\Device\\HwidDrv"
#define HWIDDRV_DOS_NAME       L"\\DosDevices\\HwidDrv"
#define HWIDDRV_USER_PATH      L"\\\\.\\HwidDrv"
#define HWIDDRV_SYS_FILE       L"HWIDDriver.sys"

#define HWIDDRV_DEVICE_TYPE    0x8000

// Output: ULONG = HWIDDRV_VERSION.
#define IOCTL_HWIDDRV_GET_VERSION \
    CTL_CODE(HWIDDRV_DEVICE_TYPE, 0x800, METHOD_BUFFERED, FILE_READ_ACCESS)

// Output: HWIDDRV_RESULT followed by Count entries.
// If the buffer holds fewer than Required entries, the driver fills what fits,
// sets Required, and completes with STATUS_BUFFER_OVERFLOW (ERROR_MORE_DATA).
#define IOCTL_HWIDDRV_QUERY_ALL \
    CTL_CODE(HWIDDRV_DEVICE_TYPE, 0x801, METHOD_BUFFERED, FILE_READ_ACCESS)

// Output: raw SMBIOS table as returned by the 'RSMB' firmware table provider.
#define IOCTL_HWIDDRV_GET_SMBIOS \
    CTL_CODE(HWIDDRV_DEVICE_TYPE, 0x802, METHOD_BUFFERED, FILE_READ_ACCESS)

// Value format; mirrors ValueKind in HwidCollector.h (Info = descriptive, not an identifier).
typedef enum _HWIDDRV_KIND
{
    HwidKindInfo         = 0,
    HwidKindHex          = 1,
    HwidKindGuid         = 2,
    HwidKindComputerName = 3,
    HwidKindMac          = 4,
    HwidKindProductId    = 5,
    HwidKindSerial       = 6,
} HWIDDRV_KIND;

#define HWIDDRV_CATEGORY_CCH   32
#define HWIDDRV_PROPERTY_CCH   64
#define HWIDDRV_VALUE_CCH      160

typedef struct _HWIDDRV_ENTRY
{
    unsigned long Kind;                              // HWIDDRV_KIND
    wchar_t Category[HWIDDRV_CATEGORY_CCH];          // "Disk"
    wchar_t Property[HWIDDRV_PROPERTY_CCH];          // "Disk 0 NVMe Serial"
    wchar_t Value[HWIDDRV_VALUE_CCH];                // "S4EVNX0N123456"
} HWIDDRV_ENTRY;

typedef struct _HWIDDRV_RESULT
{
    unsigned long Version;     // HWIDDRV_VERSION
    unsigned long Count;       // entries written to Entries[]
    unsigned long Required;    // entries the driver collected
    unsigned long Reserved;
    HWIDDRV_ENTRY Entries[1];
} HWIDDRV_RESULT;

#define HWIDDRV_RESULT_HEADER_SIZE  ((unsigned long)(sizeof(HWIDDRV_RESULT) - sizeof(HWIDDRV_ENTRY)))
#define HWIDDRV_MAX_ENTRIES         512
