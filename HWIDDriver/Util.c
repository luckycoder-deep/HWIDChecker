#include "Hwid.h"

#pragma alloc_text(PAGE, HwListInit)
#pragma alloc_text(PAGE, HwListFree)
#pragma alloc_text(PAGE, HwAdd)
#pragma alloc_text(PAGE, HwAddAnsi)
#pragma alloc_text(PAGE, HwOpen)
#pragma alloc_text(PAGE, HwIoctl)
#pragma alloc_text(PAGE, HwRegOpen)
#pragma alloc_text(PAGE, HwRegEnumKey)
#pragma alloc_text(PAGE, HwRegReadValue)
#pragma alloc_text(PAGE, HwRegReadString)

// ------------------------------------------------------------------ memory

PVOID HwAlloc(SIZE_T size)
{
    return ExAllocatePool2(POOL_FLAG_PAGED, size, HWID_TAG);   // zero-initialized
}

VOID HwFree(PVOID p)
{
    if (p)
        ExFreePoolWithTag(p, HWID_TAG);
}

// ------------------------------------------------------------------ entry list

NTSTATUS HwListInit(HWID_LIST* list, ULONG capacity)
{
    PAGED_CODE();
    list->Count = 0;
    list->Capacity = capacity;
    list->Entries = (HWIDDRV_ENTRY*)HwAlloc((SIZE_T)capacity * sizeof(HWIDDRV_ENTRY));
    return list->Entries ? STATUS_SUCCESS : STATUS_INSUFFICIENT_RESOURCES;
}

VOID HwListFree(HWID_LIST* list)
{
    PAGED_CODE();
    HwFree(list->Entries);
    list->Entries = NULL;
    list->Count = list->Capacity = 0;
}

static HWIDDRV_ENTRY* HwNext(HWID_LIST* list, HWIDDRV_KIND kind, PCWSTR category, PCWSTR property)
{
    if (!list->Entries || list->Count >= list->Capacity)
        return NULL;

    HWIDDRV_ENTRY* e = &list->Entries[list->Count];
    RtlZeroMemory(e, sizeof(*e));
    e->Kind = (ULONG)kind;
    RtlStringCchCopyW(e->Category, HWIDDRV_CATEGORY_CCH, category);
    RtlStringCchCopyW(e->Property, HWIDDRV_PROPERTY_CCH, property);
    return e;
}

VOID HwAdd(HWID_LIST* list, HWIDDRV_KIND kind, PCWSTR category, PCWSTR property, PCWSTR valueFormat, ...)
{
    PAGED_CODE();
    HWIDDRV_ENTRY* e = HwNext(list, kind, category, property);
    if (!e)
        return;

    va_list args;
    va_start(args, valueFormat);
    RtlStringCchVPrintfW(e->Value, HWIDDRV_VALUE_CCH, valueFormat, args);
    va_end(args);

    if (e->Value[0])
        ++list->Count;
}

VOID HwAddAnsi(HWID_LIST* list, HWIDDRV_KIND kind, PCWSTR category, PCWSTR property,
               const UCHAR* text, ULONG length, BOOLEAN swapPairs)
{
    PAGED_CODE();
    if (!text || length == 0)
        return;

    WCHAR buf[HWIDDRV_VALUE_CCH];
    ULONG n = 0;
    for (ULONG i = 0; i < length && n < HWIDDRV_VALUE_CCH - 1; ++i)
    {
        ULONG src = swapPairs ? (i ^ 1) : i;
        if (src >= length)
            break;
        UCHAR c = text[src];
        if (c == 0)
        {
            if (swapPairs)
                continue;   // a pair may hold one padding NUL
            break;
        }
        buf[n++] = (c >= 0x20 && c < 0x7F) ? (WCHAR)c : L'?';
    }
    buf[n] = 0;

    // trim
    while (n > 0 && buf[n - 1] == L' ')
        buf[--n] = 0;
    PWSTR start = buf;
    while (*start == L' ')
        ++start;
    if (*start == 0)
        return;

    HwAdd(list, kind, category, property, L"%ws", start);
}

VOID HwHex(PWSTR out, SIZE_T cch, const UCHAR* data, ULONG length, WCHAR separator)
{
    static const WCHAR digits[] = L"0123456789ABCDEF";
    SIZE_T pos = 0;
    if (cch == 0)
        return;
    for (ULONG i = 0; i < length; ++i)
    {
        SIZE_T need = (separator && i) ? 3 : 2;
        if (pos + need >= cch)
            break;
        if (separator && i)
            out[pos++] = separator;
        out[pos++] = digits[data[i] >> 4];
        out[pos++] = digits[data[i] & 0xF];
    }
    out[pos] = 0;
}

VOID HwGuid(PWSTR out, SIZE_T cch, const GUID* g)
{
    RtlStringCchPrintfW(out, cch, L"%08X-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X",
                        g->Data1, g->Data2, g->Data3,
                        g->Data4[0], g->Data4[1], g->Data4[2], g->Data4[3],
                        g->Data4[4], g->Data4[5], g->Data4[6], g->Data4[7]);
}

// ------------------------------------------------------------------ files / ioctl

NTSTATUS HwOpen(PCWSTR path, ACCESS_MASK access, ULONG options, PHANDLE handle)
{
    PAGED_CODE();
    UNICODE_STRING name;
    OBJECT_ATTRIBUTES oa;
    IO_STATUS_BLOCK iosb;

    *handle = NULL;
    RtlInitUnicodeString(&name, path);
    InitializeObjectAttributes(&oa, &name, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);

    return ZwCreateFile(handle, access | SYNCHRONIZE, &oa, &iosb, NULL, FILE_ATTRIBUTE_NORMAL,
                        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, FILE_OPEN,
                        options | FILE_SYNCHRONOUS_IO_NONALERT, NULL, 0);
}

NTSTATUS HwIoctl(HANDLE handle, ULONG code, PVOID in, ULONG inLen, PVOID out, ULONG outLen, PULONG returned)
{
    PAGED_CODE();
    IO_STATUS_BLOCK iosb = { 0 };
    NTSTATUS status = ZwDeviceIoControlFile(handle, NULL, NULL, NULL, &iosb, code, in, inLen, out, outLen);
    if (returned)
        *returned = (ULONG)iosb.Information;
    return status;
}

// ------------------------------------------------------------------ registry

NTSTATUS HwRegOpen(HANDLE root, PCWSTR path, PHANDLE key)
{
    PAGED_CODE();
    UNICODE_STRING name;
    OBJECT_ATTRIBUTES oa;
    RtlInitUnicodeString(&name, path);
    InitializeObjectAttributes(&oa, &name, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, root, NULL);
    return ZwOpenKey(key, KEY_READ, &oa);
}

NTSTATUS HwRegEnumKey(HANDLE key, ULONG index, PWSTR name, SIZE_T cch)
{
    PAGED_CODE();
    UCHAR buf[sizeof(KEY_BASIC_INFORMATION) + 256 * sizeof(WCHAR)];
    ULONG len = 0;
    NTSTATUS status = ZwEnumerateKey(key, index, KeyBasicInformation, buf, sizeof(buf), &len);
    if (!NT_SUCCESS(status))
        return status;

    PKEY_BASIC_INFORMATION info = (PKEY_BASIC_INFORMATION)buf;
    return RtlStringCchCopyNW(name, cch, info->Name, info->NameLength / sizeof(WCHAR));
}

NTSTATUS HwRegReadValue(HANDLE root, PCWSTR keyPath, PCWSTR valueName, PULONG type, PUCHAR* data, PULONG length)
{
    PAGED_CODE();
    *data = NULL;
    *length = 0;
    *type = REG_NONE;

    HANDLE key = NULL;
    NTSTATUS status = HwRegOpen(root, keyPath, &key);
    if (!NT_SUCCESS(status))
        return status;

    UNICODE_STRING name;
    RtlInitUnicodeString(&name, valueName);

    ULONG size = 0;
    status = ZwQueryValueKey(key, &name, KeyValuePartialInformation, NULL, 0, &size);
    if (status != STATUS_BUFFER_TOO_SMALL && status != STATUS_BUFFER_OVERFLOW)
    {
        ZwClose(key);
        return NT_SUCCESS(status) ? STATUS_UNSUCCESSFUL : status;
    }

    PKEY_VALUE_PARTIAL_INFORMATION info = (PKEY_VALUE_PARTIAL_INFORMATION)HwAlloc(size);
    if (!info)
    {
        ZwClose(key);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    status = ZwQueryValueKey(key, &name, KeyValuePartialInformation, info, size, &size);
    ZwClose(key);
    if (!NT_SUCCESS(status))
    {
        HwFree(info);
        return status;
    }

    PUCHAR copy = (PUCHAR)HwAlloc(info->DataLength + sizeof(WCHAR));   // extra NUL for strings
    if (!copy)
    {
        HwFree(info);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    RtlCopyMemory(copy, info->Data, info->DataLength);
    *type = info->Type;
    *length = info->DataLength;
    *data = copy;
    HwFree(info);
    return STATUS_SUCCESS;
}

NTSTATUS HwRegReadString(PCWSTR keyPath, PCWSTR valueName, PWSTR out, SIZE_T cch)
{
    PAGED_CODE();
    ULONG type = 0, length = 0;
    PUCHAR data = NULL;

    if (cch)
        out[0] = 0;

    NTSTATUS status = HwRegReadValue(NULL, keyPath, valueName, &type, &data, &length);
    if (!NT_SUCCESS(status))
        return status;

    if (type == REG_SZ || type == REG_EXPAND_SZ)
        status = RtlStringCchCopyNW(out, cch, (PCWSTR)data, length / sizeof(WCHAR));
    else
        status = STATUS_OBJECT_TYPE_MISMATCH;

    HwFree(data);
    return status;
}
