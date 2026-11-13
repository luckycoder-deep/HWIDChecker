// HWIDDriver: read-only kernel driver that collects hardware / OS identifiers
// and returns them to HWIDChecker through IOCTL_HWIDDRV_QUERY_ALL.
//
// Legacy (non-PnP) driver: installed as a kernel service, exposes \\.\HwidDrv
// to SYSTEM and Administrators only.

#include "Hwid.h"
#include <wdmsec.h>

DRIVER_INITIALIZE DriverEntry;
static DRIVER_UNLOAD HwidUnload;
_Dispatch_type_(IRP_MJ_CREATE) _Dispatch_type_(IRP_MJ_CLOSE) static DRIVER_DISPATCH HwidCreateClose;
_Dispatch_type_(IRP_MJ_DEVICE_CONTROL) static DRIVER_DISPATCH HwidDeviceControl;

#pragma alloc_text(INIT, DriverEntry)
#pragma alloc_text(PAGE, HwidUnload)
#pragma alloc_text(PAGE, HwidCreateClose)
#pragma alloc_text(PAGE, HwidDeviceControl)

// {6C1F4E52-2B7A-4C3B-9A11-5E0D7F3C8A21}
static const GUID HwidDeviceClassGuid =
    { 0x6c1f4e52, 0x2b7a, 0x4c3b, { 0x9a, 0x11, 0x5e, 0x0d, 0x7f, 0x3c, 0x8a, 0x21 } };

// Serializes collection so concurrent callers don't fight over the same devices.
// An event (not a fast mutex) so collection stays at PASSIVE_LEVEL, as Zw* file I/O requires.
static KEVENT g_lock;

static NTSTATUS Complete(PIRP irp, NTSTATUS status, ULONG_PTR information)
{
    irp->IoStatus.Status = status;
    irp->IoStatus.Information = information;
    IoCompleteRequest(irp, IO_NO_INCREMENT);
    return status;
}

static NTSTATUS HandleQueryAll(PVOID buffer, ULONG outLen, PULONG_PTR written)
{
    if (outLen < HWIDDRV_RESULT_HEADER_SIZE)
        return STATUS_BUFFER_TOO_SMALL;

    HWID_LIST list;
    NTSTATUS status = HwListInit(&list, HWIDDRV_MAX_ENTRIES);
    if (!NT_SUCCESS(status))
        return status;

    KeWaitForSingleObject(&g_lock, Executive, KernelMode, FALSE, NULL);
    CollectSmbios(&list);
    CollectCpu(&list);
    CollectDisks(&list);
    CollectVolumes(&list);
    CollectNetwork(&list);
    CollectMonitors(&list);
    CollectWindows(&list);
    CollectIntegrity(&list);
    KeSetEvent(&g_lock, IO_NO_INCREMENT, FALSE);

    const ULONG fit = (outLen - HWIDDRV_RESULT_HEADER_SIZE) / sizeof(HWIDDRV_ENTRY);
    const ULONG count = min(fit, list.Count);

    HWIDDRV_RESULT* result = (HWIDDRV_RESULT*)buffer;
    result->Version = HWIDDRV_VERSION;
    result->Count = count;
    result->Required = list.Count;
    result->Reserved = 0;
    if (count)
        RtlCopyMemory(result->Entries, list.Entries, (SIZE_T)count * sizeof(HWIDDRV_ENTRY));

    *written = HWIDDRV_RESULT_HEADER_SIZE + (ULONG_PTR)count * sizeof(HWIDDRV_ENTRY);
    status = (count < list.Count) ? STATUS_BUFFER_OVERFLOW : STATUS_SUCCESS;
    HwListFree(&list);
    return status;
}

static NTSTATUS HandleGetSmbios(PVOID buffer, ULONG outLen, PULONG_PTR written)
{
    PUCHAR data = NULL;
    ULONG length = 0;
    NTSTATUS status = HwGetRawSmbios(&data, &length);
    if (!NT_SUCCESS(status))
        return status;

    if (outLen < length)
    {
        // Report the size needed in the first ULONG when there is room for it.
        if (outLen >= sizeof(ULONG))
        {
            *(PULONG)buffer = length;
            *written = sizeof(ULONG);
        }
        HwFree(data);
        return STATUS_BUFFER_OVERFLOW;
    }

    RtlCopyMemory(buffer, data, length);
    *written = length;
    HwFree(data);
    return STATUS_SUCCESS;
}

static NTSTATUS HwidDeviceControl(PDEVICE_OBJECT device, PIRP irp)
{
    UNREFERENCED_PARAMETER(device);
    PAGED_CODE();

    PIO_STACK_LOCATION stack = IoGetCurrentIrpStackLocation(irp);
    const ULONG outLen = stack->Parameters.DeviceIoControl.OutputBufferLength;
    PVOID buffer = irp->AssociatedIrp.SystemBuffer;
    ULONG_PTR written = 0;
    NTSTATUS status;

    switch (stack->Parameters.DeviceIoControl.IoControlCode)
    {
    case IOCTL_HWIDDRV_GET_VERSION:
        if (outLen < sizeof(ULONG))
        {
            status = STATUS_BUFFER_TOO_SMALL;
            break;
        }
        *(PULONG)buffer = HWIDDRV_VERSION;
        written = sizeof(ULONG);
        status = STATUS_SUCCESS;
        break;

    case IOCTL_HWIDDRV_QUERY_ALL:
        status = HandleQueryAll(buffer, outLen, &written);
        break;

    case IOCTL_HWIDDRV_GET_SMBIOS:
        status = HandleGetSmbios(buffer, outLen, &written);
        break;

    default:
        status = STATUS_INVALID_DEVICE_REQUEST;
        break;
    } 

    return Complete(irp, status, written);
}

static NTSTATUS HwidCreateClose(PDEVICE_OBJECT device, PIRP irp)
{
    UNREFERENCED_PARAMETER(device);
    PAGED_CODE();
    return Complete(irp, STATUS_SUCCESS, 0);
}

static VOID HwidUnload(PDRIVER_OBJECT driver)
{
    PAGED_CODE();
    UNICODE_STRING dosName = RTL_CONSTANT_STRING(HWIDDRV_DOS_NAME);
    IoDeleteSymbolicLink(&dosName);
    if (driver->DeviceObject)
        IoDeleteDevice(driver->DeviceObject);
}

NTSTATUS DriverEntry(PDRIVER_OBJECT driver, PUNICODE_STRING registryPath)
{
    UNREFERENCED_PARAMETER(registryPath);

    KeInitializeEvent(&g_lock, SynchronizationEvent, TRUE);

    UNICODE_STRING devName = RTL_CONSTANT_STRING(HWIDDRV_DEVICE_NAME);
    UNICODE_STRING dosName = RTL_CONSTANT_STRING(HWIDDRV_DOS_NAME);
    PDEVICE_OBJECT device = NULL;

    // SYSTEM + Administrators only.
    NTSTATUS status = IoCreateDeviceSecure(driver, 0, &devName, HWIDDRV_DEVICE_TYPE,
                                           FILE_DEVICE_SECURE_OPEN, FALSE,
                                           &SDDL_DEVOBJ_SYS_ALL_ADM_ALL, &HwidDeviceClassGuid, &device);
    if (!NT_SUCCESS(status))
        return status;

    status = IoCreateSymbolicLink(&dosName, &devName);
    if (!NT_SUCCESS(status))
    {
        IoDeleteDevice(device);
        return status;
    }

    driver->MajorFunction[IRP_MJ_CREATE] = HwidCreateClose;
    driver->MajorFunction[IRP_MJ_CLOSE] = HwidCreateClose;
    driver->MajorFunction[IRP_MJ_DEVICE_CONTROL] = HwidDeviceControl;
    driver->DriverUnload = HwidUnload;

    device->Flags |= DO_BUFFERED_IO;
    device->Flags &= ~DO_DEVICE_INITIALIZING;
    return STATUS_SUCCESS;
}
