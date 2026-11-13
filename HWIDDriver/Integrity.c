// Integrity: read-only checks that the drivers the identifiers pass through have not been redirected.
//
// An identifier spoofer usually works by hooking the dispatch routine of the driver that answers the
// query (disk, NVMe/AHCI, NDIS, file system...). That makes the dispatch pointer lead somewhere other
// than the driver's own image. Each checked driver's device-control and volume-query dispatch pointers
// are therefore resolved against the loaded-module list:
//   - inside the driver's own image                     -> fine
//   - inside a framework module (storport, ndis, ...)   -> fine (miniports hand dispatch to the port driver)
//   - inside some other module                          -> reported "-> module.sys"
//   - inside no loaded module at all (pool / mapped)    -> reported "UNBACKED 0x..."
// Loaded modules are also compared against a short list of drivers that are commonly abused to load
// unsigned code (some of them are also legitimate hardware utilities). Nothing is written or changed.

#include "Hwid.h"
#include <aux_klib.h>

#pragma alloc_text(PAGE, CollectIntegrity)

NTKERNELAPI NTSTATUS ObReferenceObjectByName(
    _In_ PUNICODE_STRING ObjectName, _In_ ULONG Attributes, _In_opt_ PACCESS_STATE AccessState,
    _In_opt_ ACCESS_MASK DesiredAccess, _In_ POBJECT_TYPE ObjectType, _In_ KPROCESSOR_MODE AccessMode,
    _Inout_opt_ PVOID ParseContext, _Out_ PVOID* Object);

extern POBJECT_TYPE* IoDriverObjectType;

static PCWSTR const kDrivers[] = {
    L"\\Driver\\disk",
    L"\\Driver\\partmgr",
    L"\\Driver\\volmgr",
    L"\\Driver\\mountmgr",
    L"\\Driver\\stornvme",
    L"\\Driver\\storahci",
    L"\\Driver\\NDIS",
    L"\\Driver\\mssmbios",
    L"\\FileSystem\\Ntfs",
};

static const struct { UCHAR Major; PCWSTR Name; } kMajors[] = {
    { IRP_MJ_DEVICE_CONTROL,          L"DEVICE_CONTROL" },
    { IRP_MJ_INTERNAL_DEVICE_CONTROL, L"INTERNAL_DEVICE_CONTROL" },
    { IRP_MJ_FILE_SYSTEM_CONTROL,     L"FILE_SYSTEM_CONTROL" },
    { IRP_MJ_QUERY_VOLUME_INFORMATION, L"QUERY_VOLUME_INFO" },
};

// Modules a dispatch pointer may legitimately lead into (the port / framework layer).
static PCSTR const kFramework[] = {
    "ntoskrnl.exe", "ntkrnlmp.exe", "ntkrnlpa.exe", "storport.sys", "ndis.sys", "wdf01000.sys",
    "ataport.sys", "scsiport.sys", "classpnp.sys", "disk.sys", "partmgr.sys", "msrpc.sys",
};

// Drivers frequently used to read / write kernel memory from user mode.
static PCSTR const kAbusable[] = {
    "iqvw64e.sys", "capcom.sys", "gdrv.sys", "rtcore64.sys", "rtcore32.sys", "dbutil_2_3.sys",
    "winring0x64.sys", "asmmap64.sys", "physmem.sys", "ene.sys",
};

static BOOLEAN InList(PCSTR name, PCSTR const* list, ULONG count)
{
    for (ULONG i = 0; i < count; ++i)
        if (_stricmp(name, list[i]) == 0)
            return TRUE;
    return FALSE;
}

static const AUX_MODULE_EXTENDED_INFO* FindModule(const AUX_MODULE_EXTENDED_INFO* mods, ULONG count, ULONG_PTR address)
{
    for (ULONG i = 0; i < count; ++i)
    {
        const ULONG_PTR base = (ULONG_PTR)mods[i].BasicInfo.ImageBase;
        if (address >= base && address < base + mods[i].ImageSize)
            return &mods[i];
    }
    return NULL;
}

static PCSTR ModuleName(const AUX_MODULE_EXTENDED_INFO* m)
{
    return (PCSTR)m->FullPathName + m->FileNameOffset;
}

static VOID CheckDriver(HWID_LIST* list, PCWSTR objectName, const AUX_MODULE_EXTENDED_INFO* mods, ULONG modCount,
                        PULONG checked)
{
    UNICODE_STRING name;
    RtlInitUnicodeString(&name, objectName);

    PDRIVER_OBJECT driver = NULL;
    if (!NT_SUCCESS(ObReferenceObjectByName(&name, OBJ_CASE_INSENSITIVE, NULL, 0, *IoDriverObjectType,
                                            KernelMode, NULL, (PVOID*)&driver)) || !driver)
        return;

    ++*checked;
    const ULONG_PTR start = (ULONG_PTR)driver->DriverStart;
    const ULONG_PTR end = start + driver->DriverSize;
    PCWSTR shortName = wcsrchr(objectName, L'\\') + 1;

    for (ULONG i = 0; i < ARRAYSIZE(kMajors); ++i)
    {
        const ULONG_PTR fn = (ULONG_PTR)driver->MajorFunction[kMajors[i].Major];
        if (fn >= start && fn < end)
            continue;                               // its own code

        WCHAR prop[HWIDDRV_PROPERTY_CCH];
        RtlStringCchPrintfW(prop, ARRAYSIZE(prop), L"%ws %ws", shortName, kMajors[i].Name);

        const AUX_MODULE_EXTENDED_INFO* owner = FindModule(mods, modCount, fn);
        if (!owner)
            HwAdd(list, HwidKindInfo, L"Integrity", prop, L"UNBACKED 0x%p", (PVOID)fn);
        else if (!InList(ModuleName(owner), kFramework, ARRAYSIZE(kFramework)))
            HwAdd(list, HwidKindInfo, L"Integrity", prop, L"-> %hs", ModuleName(owner));
    }
    ObDereferenceObject(driver);
}

// ---- driver objects whose image is in no loaded module ---------------------------------------------
//
// A driver loaded normally appears in both the \Driver object directory and the loaded-module list. A
// manually mapped driver that created a driver object (the usual way to receive IRPs) shows up in the first
// but not the second: its DriverStart points at pool or other memory that no module owns.

typedef struct _DIR_ENTRY { UNICODE_STRING Name; UNICODE_STRING TypeName; } DIR_ENTRY;

NTSYSAPI NTSTATUS NTAPI ZwOpenDirectoryObject(_Out_ PHANDLE Handle, _In_ ACCESS_MASK Access, _In_ POBJECT_ATTRIBUTES Attr);
NTSYSAPI NTSTATUS NTAPI ZwQueryDirectoryObject(_In_ HANDLE Dir, _Out_opt_ PVOID Buffer, _In_ ULONG Length,
                                               _In_ BOOLEAN Single, _In_ BOOLEAN Restart, _Inout_ PULONG Context,
                                               _Out_opt_ PULONG ReturnLength);

static VOID CheckUnlistedDrivers(HWID_LIST* list, const AUX_MODULE_EXTENDED_INFO* mods, ULONG modCount)
{
    UNICODE_STRING dirName;
    RtlInitUnicodeString(&dirName, L"\\Driver");
    OBJECT_ATTRIBUTES oa;
    InitializeObjectAttributes(&oa, &dirName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);

    HANDLE dir = NULL;
    if (!NT_SUCCESS(ZwOpenDirectoryObject(&dir, 0x1 /* DIRECTORY_QUERY */, &oa)))
        return;

    UCHAR buffer[512];
    ULONG context = 0;
    BOOLEAN restart = TRUE;
    ULONG scanned = 0, reported = 0;

    while (reported < 16 &&
           NT_SUCCESS(ZwQueryDirectoryObject(dir, buffer, sizeof(buffer), TRUE, restart, &context, NULL)))
    {
        restart = FALSE;
        const DIR_ENTRY* e = (const DIR_ENTRY*)buffer;
        if (!e->Name.Buffer || !e->Name.Length)
            continue;

        WCHAR full[96];
        if (!NT_SUCCESS(RtlStringCchPrintfW(full, ARRAYSIZE(full), L"\\Driver\\%wZ", &e->Name)))
            continue;

        UNICODE_STRING us;
        RtlInitUnicodeString(&us, full);
        PDRIVER_OBJECT driver = NULL;
        if (!NT_SUCCESS(ObReferenceObjectByName(&us, OBJ_CASE_INSENSITIVE, NULL, 0, *IoDriverObjectType,
                                                KernelMode, NULL, (PVOID*)&driver)) || !driver)
            continue;

        ++scanned;
        const ULONG_PTR start = (ULONG_PTR)driver->DriverStart;
        if (start && !FindModule(mods, modCount, start))
        {
            WCHAR prop[HWIDDRV_PROPERTY_CCH];
            RtlStringCchPrintfW(prop, ARRAYSIZE(prop), L"Driver object %wZ", &e->Name);
            HwAdd(list, HwidKindInfo, L"Integrity", prop, L"UNLISTED 0x%p", (PVOID)start);
            ++reported;
        }
        ObDereferenceObject(driver);
    }
    ZwClose(dir);
    HwAdd(list, HwidKindInfo, L"Integrity", L"Driver objects checked", L"%lu", scanned);
}

VOID CollectIntegrity(HWID_LIST* list)
{
    PAGED_CODE();

    if (!NT_SUCCESS(AuxKlibInitialize()))
        return;

    ULONG size = 0;
    if (!NT_SUCCESS(AuxKlibQueryModuleInformation(&size, sizeof(AUX_MODULE_EXTENDED_INFO), NULL)) || size == 0)
        return;

    AUX_MODULE_EXTENDED_INFO* mods = (AUX_MODULE_EXTENDED_INFO*)HwAlloc(size);
    if (!mods)
        return;

    if (NT_SUCCESS(AuxKlibQueryModuleInformation(&size, sizeof(AUX_MODULE_EXTENDED_INFO), mods)))
    {
        const ULONG count = size / sizeof(AUX_MODULE_EXTENDED_INFO);

        ULONG checked = 0;
        for (ULONG i = 0; i < ARRAYSIZE(kDrivers); ++i)
            CheckDriver(list, kDrivers[i], mods, count, &checked);
        HwAdd(list, HwidKindInfo, L"Integrity", L"Dispatch tables checked", L"%lu", checked);

        CheckUnlistedDrivers(list, mods, count);

        for (ULONG i = 0; i < count; ++i)
        {
            PCSTR name = ModuleName(&mods[i]);
            if (InList(name, kAbusable, ARRAYSIZE(kAbusable)))
            {
                WCHAR prop[HWIDDRV_PROPERTY_CCH];
                RtlStringCchPrintfW(prop, ARRAYSIZE(prop), L"Module %hs", name);
                HwAdd(list, HwidKindInfo, L"Integrity", prop, L"loaded");
            }
        }
    }
    HwFree(mods);
}
