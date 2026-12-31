/*
 * mesonmmc_os.c - OS memory / logging helpers for Virtual Storport mesonmmc.
 *
 * Kept in a separate translation unit so <ntddk.h> never collides with
 * <storport.h> on WDK 10.0.26100.0.
 *
 * SPDX-License-Identifier: BSD-2-Clause-Patent
 */

#include <ntddk.h>

#define MESONMMC_REG_PATH L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Services\\mesonmmc\\Parameters"

PVOID MmcOsMapMmio(_In_ ULONG64 PhysAddr, _In_ ULONG Size)
{
    PHYSICAL_ADDRESS Pa;
    Pa.QuadPart = (LONGLONG)PhysAddr;
    return MmMapIoSpaceEx(Pa, Size, PAGE_READWRITE | PAGE_NOCACHE);
}

VOID MmcOsUnmapMmio(_In_ PVOID Va, _In_ ULONG Size)
{
    if (Va != NULL) {
        MmUnmapIoSpace(Va, Size);
    }
}

PVOID MmcOsAllocDma32(_In_ ULONG Size, _Out_ PULONG OutPhysLo)
{
    PHYSICAL_ADDRESS Low;
    PHYSICAL_ADDRESS High;
    PHYSICAL_ADDRESS Skip;
    PVOID Va;
    PHYSICAL_ADDRESS Pa;

    *OutPhysLo = 0;
    Low.QuadPart = 0;
    High.QuadPart = 0xFFFFFFFFULL;
    Skip.QuadPart = 0;
    Va = MmAllocateContiguousMemorySpecifyCache(Size, Low, High, Skip, MmNonCached);
    if (Va == NULL) {
        return NULL;
    }
    RtlZeroMemory(Va, Size);
    Pa = MmGetPhysicalAddress(Va);
    if (Pa.QuadPart == 0 || Pa.HighPart != 0) {
        MmFreeContiguousMemorySpecifyCache(Va, Size, MmNonCached);
        return NULL;
    }
    *OutPhysLo = Pa.LowPart;
    return Va;
}

VOID MmcOsFreeDma32(_In_ PVOID Va, _In_ ULONG Size)
{
    if (Va != NULL) {
        MmFreeContiguousMemorySpecifyCache(Va, Size, MmNonCached);
    }
}

VOID MmcOsLogDword(_In_ PCWSTR Name, _In_ ULONG Value)
{
    ULONG Val = Value;
    (void)RtlWriteRegistryValue(
        RTL_REGISTRY_ABSOLUTE,
        MESONMMC_REG_PATH,
        Name,
        REG_DWORD,
        &Val,
        sizeof(Val)
        );
}
