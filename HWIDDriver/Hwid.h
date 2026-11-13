#pragma once

#include <ntifs.h>
#include <ntddk.h>
#include <ntstrsafe.h>

#include "..\Shared\HwidDrvShared.h"

#define HWID_TAG 'diwH'

// ------------------------------------------------------------------ entry list

typedef struct _HWID_LIST
{
    HWIDDRV_ENTRY* Entries;
    ULONG Count;
    ULONG Capacity;
} HWID_LIST;

NTSTATUS HwListInit(_Out_ HWID_LIST* list, _In_ ULONG capacity);
VOID     HwListFree(_Inout_ HWID_LIST* list);

// Adds one entry; the value is a printf-style format.
VOID HwAdd(_Inout_ HWID_LIST* list, _In_ HWIDDRV_KIND kind, _In_z_ PCWSTR category,
           _In_z_ PCWSTR property, _In_z_ _Printf_format_string_ PCWSTR valueFormat, ...);

// Adds one entry whose value is an 8-bit string of at most `length` bytes (stops at NUL),
// trimmed of spaces. With swapPairs, every two bytes are swapped first (ATA IDENTIFY strings).
// Empty values are skipped.
VOID HwAddAnsi(_Inout_ HWID_LIST* list, _In_ HWIDDRV_KIND kind, _In_z_ PCWSTR category,
               _In_z_ PCWSTR property, _In_reads_bytes_(length) const UCHAR* text, _In_ ULONG length,
               _In_ BOOLEAN swapPairs);

// Formats bytes as hex, e.g. "0025385B71B0A1C2". `separator` 0 = none.
VOID HwHex(_Out_writes_(cch) PWSTR out, _In_ SIZE_T cch, _In_reads_bytes_(length) const UCHAR* data,
           _In_ ULONG length, _In_ WCHAR separator);

// Formats a GUID as "xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx" (upper case).
VOID HwGuid(_Out_writes_(cch) PWSTR out, _In_ SIZE_T cch, _In_ const GUID* guid);

// ------------------------------------------------------------------ helpers

PVOID HwAlloc(_In_ SIZE_T size);
VOID  HwFree(_In_opt_ PVOID p);

// Opens a kernel handle to `path` (NT path). Synchronous I/O.
NTSTATUS HwOpen(_In_z_ PCWSTR path, _In_ ACCESS_MASK access, _In_ ULONG options, _Out_ PHANDLE handle);

NTSTATUS HwIoctl(_In_ HANDLE handle, _In_ ULONG code,
                 _In_reads_bytes_opt_(inLen) PVOID in, _In_ ULONG inLen,
                 _Out_writes_bytes_opt_(outLen) PVOID out, _In_ ULONG outLen,
                 _Out_opt_ PULONG returned);

// Reads a REG_SZ / REG_EXPAND_SZ value into `out` (NUL terminated).
NTSTATUS HwRegReadString(_In_z_ PCWSTR keyPath, _In_z_ PCWSTR valueName, _Out_writes_(cch) PWSTR out, _In_ SIZE_T cch);

// Reads any value. Caller frees *data with HwFree.
NTSTATUS HwRegReadValue(_In_opt_ HANDLE root, _In_z_ PCWSTR keyPath, _In_z_ PCWSTR valueName,
                        _Out_ PULONG type, _Outptr_result_bytebuffer_(*length) PUCHAR* data, _Out_ PULONG length);

// Opens a registry key relative to `root` (or absolute when root is NULL).
NTSTATUS HwRegOpen(_In_opt_ HANDLE root, _In_z_ PCWSTR path, _Out_ PHANDLE key);

// Enumerates subkey `index` of `key` into `name`. Returns STATUS_NO_MORE_ENTRIES at the end.
NTSTATUS HwRegEnumKey(_In_ HANDLE key, _In_ ULONG index, _Out_writes_(cch) PWSTR name, _In_ SIZE_T cch);

// ------------------------------------------------------------------ collectors

VOID CollectSmbios(_Inout_ HWID_LIST* list);
VOID CollectCpu(_Inout_ HWID_LIST* list);
VOID CollectDisks(_Inout_ HWID_LIST* list);
VOID CollectVolumes(_Inout_ HWID_LIST* list);
VOID CollectNetwork(_Inout_ HWID_LIST* list);
VOID CollectMonitors(_Inout_ HWID_LIST* list);
VOID CollectWindows(_Inout_ HWID_LIST* list);
VOID CollectIntegrity(_Inout_ HWID_LIST* list);   // dispatch-pointer / loaded-module checks (Integrity.c)

// Raw 'RSMB' table. Caller frees with HwFree.
NTSTATUS HwGetRawSmbios(_Outptr_result_bytebuffer_(*length) PUCHAR* data, _Out_ PULONG length);
