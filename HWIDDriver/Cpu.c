// CPU: CPUID executed directly in the kernel on processor 0.

#include "Hwid.h"
#include <intrin.h>

#pragma alloc_text(PAGE, CollectCpu)

VOID CollectCpu(HWID_LIST* list)
{
    PAGED_CODE();

    // Pin to processor 0 so the values are stable across calls.
    GROUP_AFFINITY affinity = { 0 }, previous = { 0 };
    affinity.Group = 0;
    affinity.Mask = 1;
    KeSetSystemGroupAffinityThread(&affinity, &previous);

    int r[4] = { 0 };   // EAX, EBX, ECX, EDX

    __cpuid(r, 0);
    const unsigned maxLeaf = (unsigned)r[0];
    char vendor[13] = { 0 };
    *(int*)(vendor + 0) = r[1];
    *(int*)(vendor + 4) = r[3];
    *(int*)(vendor + 8) = r[2];

    int leaf1[4] = { 0 };
    if (maxLeaf >= 1)
        __cpuid(leaf1, 1);

    char brand[49] = { 0 };
    __cpuid(r, 0x80000000);
    if ((unsigned)r[0] >= 0x80000004)
    {
        __cpuid((int*)(brand + 0), 0x80000002);
        __cpuid((int*)(brand + 16), 0x80000003);
        __cpuid((int*)(brand + 32), 0x80000004);
    }

    char hvVendor[13] = { 0 };
    const BOOLEAN hypervisor = (leaf1[2] & (1 << 31)) != 0;
    if (hypervisor)
    {
        __cpuid(r, 0x40000000);
        *(int*)(hvVendor + 0) = r[1];
        *(int*)(hvVendor + 4) = r[2];
        *(int*)(hvVendor + 8) = r[3];
    }

    KeRevertToUserGroupAffinityThread(&previous);

    HwAddAnsi(list, HwidKindInfo, L"CPU", L"Vendor", (const UCHAR*)vendor, 12, FALSE);
    HwAddAnsi(list, HwidKindInfo, L"CPU", L"Brand", (const UCHAR*)brand, 48, FALSE);

    if (maxLeaf >= 1)
    {
        // Same format as Win32_Processor.ProcessorId: EDX then EAX of leaf 1.
        HwAdd(list, HwidKindHex, L"CPU", L"CPUID Processor ID", L"%08X%08X", (ULONG)leaf1[3], (ULONG)leaf1[0]);
        HwAdd(list, HwidKindInfo, L"CPU", L"Signature (Family/Model/Stepping)", L"%08X", (ULONG)leaf1[0]);
    }

    HwAdd(list, HwidKindInfo, L"CPU", L"Logical Processors", L"%lu",
          KeQueryActiveProcessorCountEx(ALL_PROCESSOR_GROUPS));

    if (hypervisor)
        HwAddAnsi(list, HwidKindInfo, L"CPU", L"Hypervisor", (const UCHAR*)hvVendor, 12, FALSE);
}
