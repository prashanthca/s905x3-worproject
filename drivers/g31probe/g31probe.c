// SPDX-License-Identifier: GPL-2.0
/*
 * g31probe: Milestone M1 on Windows 11 ARM64 for Little Magic NX3 (S905X3).
 *
 * Adapted from gahingwoo/wddm-mali drivers/m1probe/m1probe.c.
 * Binds ACPI\AML7093 (GPU0 in Platform/LittleMagic/Nx3/AcpiTables/Dsdt.asl),
 * verifies the Mali-G31 MP2 (id 0x7093) is powered and clocked by MesonGpuDxe,
 * sets up a minimal LPAE page table in uncached contiguous RAM, and executes
 * a single WRITE_VALUE Bifrost job on JS0.
 *
 * Results are written to:
 *   HKLM\SYSTEM\CurrentControlSet\Enum\ACPI\AML7093\0\Device Parameters
 * Result = 1 means the GPU wrote MAGIC (0xC0FFEE42) to target memory.
 */
#include <ntddk.h>
#include <wdf.h>

#define GPU_ID              0x000
#define GPU_MMU_FEATURES    0x014
#define GPU_INT_RAWSTAT     0x020
#define GPU_INT_CLEAR       0x024
#define GPU_CMD             0x030
#define GPU_STATUS          0x034
#define GPU_FAULT_STATUS    0x03C
#define GPU_PWR_KEY         0x050
#define GPU_PWR_KEY_UNLOCK  0x2968A819u
#define GPU_PWR_OVERRIDE1   0x058
#define GPU_CMD_SOFT_RESET  1
#define GPU_CMD_HARD_RESET  2
#define GPU_IRQ_RESET_COMPLETED 0x100
#define GPU_JM_CONFIG       0xF00
#define GPU_TILER_CONFIG    0xF08
#define JM_DEFAULT_IDVS_GROUP_SIZE 0xF
#define JM_IDVS_GROUP_SIZE_SHIFT   16
#define SHADER_PRESENT      0x100
#define TILER_PRESENT       0x110
#define L2_PRESENT          0x120
#define SHADER_READY        0x140
#define TILER_READY         0x150
#define L2_READY            0x160
#define SHADER_PWRON        0x180
#define TILER_PWRON         0x190
#define L2_PWRON            0x1a0
#define JOB_INT_RAWSTAT     0x1000
#define JOB_INT_CLEAR       0x1004
#define JS0                 0x1800
#define JS_STATUS           0x24
#define JS_HEAD_NEXT_LO     0x40
#define JS_HEAD_NEXT_HI     0x44
#define JS_AFFINITY_NEXT_LO 0x50
#define JS_AFFINITY_NEXT_HI 0x54
#define JS_CONFIG_NEXT      0x58
#define JS_COMMAND_NEXT     0x60
#define MMU_INT_RAWSTAT     0x2000
#define MMU_INT_CLEAR       0x2004
#define AS0                 0x2400
#define AS_TRANSTAB_LO      0x00
#define AS_TRANSTAB_HI      0x04
#define AS_MEMATTR_LO       0x08
#define AS_MEMATTR_HI       0x0c
#define AS_LOCKADDR_LO      0x10
#define AS_LOCKADDR_HI      0x14
#define AS_COMMAND          0x18
#define AS_FAULTSTATUS      0x1c
#define AS_FAULTADDRESS_LO  0x20
#define AS_STATUS           0x28
#define AS_TRANSCFG_LO      0x30
#define AS_TRANSCFG_HI      0x34
#define AS_CMD_UPDATE       1
#define AS_CMD_LOCK         2
#define AS_CMD_FLUSH_MEM    5

/* AS 0, thread priority 8, clean+invalidate caches at start and end. */
#define JS_CONFIG           ((8u << 16) | (3u << 8) | (3u << 12))

#define MALI_G31_PRODUCT_ID 0x7093u
#define GPU_VA              0x2000000ULL
#define TARGET_OFFSET       0x100
#define MAGIC               0xC0FFEE42u
#define NPAGES              5

typedef struct _DEVICE_CONTEXT {
    volatile ULONG *Gpu;
    SIZE_T GpuLength;
} DEVICE_CONTEXT, *PDEVICE_CONTEXT;
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(DEVICE_CONTEXT, GetContext)

DRIVER_INITIALIZE DriverEntry;
EVT_WDF_DRIVER_DEVICE_ADD G31EvtDeviceAdd;
EVT_WDF_DEVICE_PREPARE_HARDWARE G31EvtPrepareHardware;
EVT_WDF_DEVICE_RELEASE_HARDWARE G31EvtReleaseHardware;

#define RD(b, o)    READ_REGISTER_ULONG((PULONG)((PUCHAR)(b) + (o)))
#define WR(b, o, v) WRITE_REGISTER_ULONG((PULONG)((PUCHAR)(b) + (o)), (v))

static void Log(WDFDEVICE Device, PCWSTR Name, ULONG Value)
{
    WDFKEY key;
    UNICODE_STRING name;

    DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "g31probe: %ws = 0x%08x\n", Name, Value);
    if (NT_SUCCESS(WdfDeviceOpenRegistryKey(Device, PLUGPLAY_REGKEY_DEVICE, KEY_WRITE,
                                            WDF_NO_OBJECT_ATTRIBUTES, &key))) {
        RtlInitUnicodeString(&name, Name);
        (void)WdfRegistryAssignULong(key, &name, Value);
        WdfRegistryClose(key);
    }
}

/* Poll (reg & mask) == want for up to 100 ms. */
static BOOLEAN Poll(volatile ULONG *Base, ULONG Off, ULONG Mask, ULONG Want)
{
    for (ULONG i = 0; i < 10000; i++) {
        if ((RD(Base, Off) & Mask) == Want)
            return TRUE;
        KeStallExecutionProcessor(10);
    }
    return FALSE;
}

/* Step reached, so a failure can be located from the registry alone. */
enum { STEP_ID = 1, STEP_RESET, STEP_POWER, STEP_ALLOC, STEP_AS, STEP_JOB, STEP_DONE };

static void RunG31Probe(WDFDEVICE Device, volatile ULONG *Gpu)
{
    PHYSICAL_ADDRESS low, high, skip;
    ULONG gpuId, cores, tiler, l2;

    Log(Device, L"Result", 0);

    /* 1. Identify (MesonGpuDxe already enabled clock & released DVALIN resets). */
    Log(Device, L"Step", STEP_ID);
    gpuId = RD(Gpu, GPU_ID);
    Log(Device, L"GpuId", gpuId);
    if ((gpuId >> 16) != MALI_G31_PRODUCT_ID)
        return;

    /* 2. Soft reset (with hard-reset fallback, like panfrost_gpu_soft_reset). */
    Log(Device, L"Step", STEP_RESET);
    Log(Device, L"MmuFeatures", RD(Gpu, GPU_MMU_FEATURES));
    WR(Gpu, GPU_INT_CLEAR, 0xffffffff);
    WR(Gpu, GPU_CMD, GPU_CMD_SOFT_RESET);
    if (!Poll(Gpu, GPU_INT_RAWSTAT, GPU_IRQ_RESET_COMPLETED, GPU_IRQ_RESET_COMPLETED)) {
        WR(Gpu, GPU_CMD, GPU_CMD_HARD_RESET);
        if (!Poll(Gpu, GPU_INT_RAWSTAT, GPU_IRQ_RESET_COMPLETED, GPU_IRQ_RESET_COMPLETED))
            return;
    }
    WR(Gpu, GPU_INT_CLEAR, 0xffffffff);

    /* Match panfrost_gpu_init_quirks + panfrost_gpu_amlogic_quirk (G31/G52/T820). */
    WR(Gpu, GPU_TILER_CONFIG, RD(Gpu, GPU_TILER_CONFIG));
    WR(Gpu, GPU_JM_CONFIG, JM_DEFAULT_IDVS_GROUP_SIZE << JM_IDVS_GROUP_SIZE_SHIFT);
    WR(Gpu, GPU_PWR_KEY, GPU_PWR_KEY_UNLOCK);
    WR(Gpu, GPU_PWR_OVERRIDE1, 0xfffu | (0x20u << 16));
    Log(Device, L"PwrOverride1", RD(Gpu, GPU_PWR_OVERRIDE1));

    /* 3. Power up L2, tiler, and shader core(s). */
    Log(Device, L"Step", STEP_POWER);
    cores = RD(Gpu, SHADER_PRESENT);
    tiler = RD(Gpu, TILER_PRESENT);
    l2 = RD(Gpu, L2_PRESENT);
    Log(Device, L"ShaderPresent", cores);
    Log(Device, L"TilerPresent", tiler);
    Log(Device, L"L2Present", l2);
    if (cores == 0 || l2 == 0)
        return;
    if (tiler == 0)
        tiler = 1;

    WR(Gpu, L2_PWRON, l2);
    if (!Poll(Gpu, L2_READY, l2, l2))
        return;
    WR(Gpu, TILER_PWRON, tiler);
    WR(Gpu, SHADER_PWRON, cores);
    if (!Poll(Gpu, TILER_READY, tiler, tiler) || !Poll(Gpu, SHADER_READY, cores, cores))
        return;
    Log(Device, L"L2Ready", RD(Gpu, L2_READY));
    Log(Device, L"TilerReady", RD(Gpu, TILER_READY));
    Log(Device, L"ShaderReady", RD(Gpu, SHADER_READY));

    /* 4. Page tables and the job in uncached, physically contiguous memory.
     * Pages 0..3: L0..L3, page 4: job descriptor + output target. */
    Log(Device, L"Step", STEP_ALLOC);
    low.QuadPart = 0;
    high.QuadPart = 0xFFFFFFFFFFULL;   /* 40-bit physical addresses */
    skip.QuadPart = 0;
    PUCHAR mem = (PUCHAR)MmAllocateContiguousMemorySpecifyCache(NPAGES * PAGE_SIZE, low, high, skip, MmNonCached);
    if (mem == NULL)
        return;
    RtlZeroMemory(mem, NPAGES * PAGE_SIZE);
    ULONG64 base = (ULONG64)MmGetPhysicalAddress(mem).QuadPart;
    Log(Device, L"MemPhysLo", (ULONG)base);
    Log(Device, L"MemPhysHi", (ULONG)(base >> 32));

    volatile ULONG64 *l0 = (volatile ULONG64 *)(mem + 0 * PAGE_SIZE);
    volatile ULONG64 *l1 = (volatile ULONG64 *)(mem + 1 * PAGE_SIZE);
    volatile ULONG64 *l2pt = (volatile ULONG64 *)(mem + 2 * PAGE_SIZE);
    volatile ULONG64 *l3 = (volatile ULONG64 *)(mem + 3 * PAGE_SIZE);
    volatile ULONG *data = (volatile ULONG *)(mem + 4 * PAGE_SIZE);

    /* Mali LPAE: tables type 3; leaves type 1 even at L3, no AF,
     * read 0x40 | write 0x80 | ATTRINDX 1 (0x8D) 0x4 | outer shareable 0x200. */
    l0[(GPU_VA >> 39) & 0x1ff] = (base + 1 * PAGE_SIZE) | 3;
    l1[(GPU_VA >> 30) & 0x1ff] = (base + 2 * PAGE_SIZE) | 3;
    l2pt[(GPU_VA >> 21) & 0x1ff] = (base + 3 * PAGE_SIZE) | 3;
    l3[(GPU_VA >> 12) & 0x1ff] = (base + 4 * PAGE_SIZE) | 0x2C5;

    ULONG64 target = GPU_VA + TARGET_OFFSET;
    data[4] = 1u | (2u << 1) | (1u << 16);   /* is_64b, WRITE_VALUE, index 1 */
    data[8] = (ULONG)target;
    data[9] = (ULONG)(target >> 32);
    data[10] = 6;                            /* immediate 32 */
    data[12] = MAGIC;
    KeMemoryBarrier();

    /* 5. Address space 0 (follow panfrost_mmu_enable sequence + diagnostics). */
    Log(Device, L"Step", STEP_AS);
    Log(Device, L"GpuStatusPreAs", RD(Gpu, GPU_STATUS));
    Log(Device, L"As0StatusPre", RD(Gpu, AS0 + AS_STATUS));
    WR(Gpu, MMU_INT_CLEAR, 0xffffffff);
    WR(Gpu, AS0 + AS_LOCKADDR_LO, 0x3f);
    WR(Gpu, AS0 + AS_LOCKADDR_HI, 0x0);
    if (Poll(Gpu, AS0 + AS_STATUS, 1, 0)) {
        WR(Gpu, AS0 + AS_COMMAND, AS_CMD_LOCK);
        if (Poll(Gpu, AS0 + AS_STATUS, 1, 0)) {
            WR(Gpu, AS0 + AS_COMMAND, AS_CMD_FLUSH_MEM);
            (void)Poll(Gpu, AS0 + AS_STATUS, 1, 0);
        }
    }
    Log(Device, L"As0StatusPostFlush", RD(Gpu, AS0 + AS_STATUS));

    WR(Gpu, AS0 + AS_TRANSTAB_LO, (ULONG)(base | 0x7));
    WR(Gpu, AS0 + AS_TRANSTAB_HI, (ULONG)(base >> 32));
    WR(Gpu, AS0 + AS_MEMATTR_LO, 0x00888d88);
    WR(Gpu, AS0 + AS_MEMATTR_HI, 0);
    WR(Gpu, AS0 + AS_TRANSCFG_LO, 0);
    WR(Gpu, AS0 + AS_TRANSCFG_HI, 0);
    (void)Poll(Gpu, AS0 + AS_STATUS, 1, 0);
    WR(Gpu, AS0 + AS_COMMAND, AS_CMD_UPDATE);
    BOOLEAN asOk = Poll(Gpu, AS0 + AS_STATUS, 1, 0);
    Log(Device, L"As0UpdateOk", asOk ? 1 : 0);
    Log(Device, L"As0StatusPost", RD(Gpu, AS0 + AS_STATUS));
    Log(Device, L"GpuStatusPostAs", RD(Gpu, GPU_STATUS));
    Log(Device, L"GpuFaultStatus", RD(Gpu, GPU_FAULT_STATUS));
    Log(Device, L"MmuIntRaw", RD(Gpu, MMU_INT_RAWSTAT));
    Log(Device, L"As0FaultStatus", RD(Gpu, AS0 + AS_FAULTSTATUS));
    Log(Device, L"As0FaultAddrLo", RD(Gpu, AS0 + AS_FAULTADDRESS_LO));

    if (asOk) {
        /* 6. Job slot 0. */
        Log(Device, L"Step", STEP_JOB);
        WR(Gpu, JOB_INT_CLEAR, 0xffffffff);
        WR(Gpu, JS0 + JS_HEAD_NEXT_LO, (ULONG)GPU_VA);
        WR(Gpu, JS0 + JS_HEAD_NEXT_HI, (ULONG)(GPU_VA >> 32));
        WR(Gpu, JS0 + JS_AFFINITY_NEXT_LO, cores);
        WR(Gpu, JS0 + JS_AFFINITY_NEXT_HI, 0);
        WR(Gpu, JS0 + JS_CONFIG_NEXT, JS_CONFIG);
        WR(Gpu, JS0 + JS_COMMAND_NEXT, 1);   /* START */

        for (ULONG i = 0; i < 50000 && !(RD(Gpu, JOB_INT_RAWSTAT) & 0x10001); i++)
            KeStallExecutionProcessor(10);

        Log(Device, L"JobIntRaw", RD(Gpu, JOB_INT_RAWSTAT));
        Log(Device, L"Js0Status", RD(Gpu, JS0 + JS_STATUS));
        Log(Device, L"MmuIntRaw", RD(Gpu, MMU_INT_RAWSTAT));
        Log(Device, L"As0FaultStatus", RD(Gpu, AS0 + AS_FAULTSTATUS));
        Log(Device, L"As0FaultAddrLo", RD(Gpu, AS0 + AS_FAULTADDRESS_LO));
        Log(Device, L"JobException", data[0]);
        Log(Device, L"Target", data[TARGET_OFFSET / 4]);
        Log(Device, L"Step", STEP_DONE);
        Log(Device, L"Result", data[TARGET_OFFSET / 4] == MAGIC ? 1 : 2);
    } else {
        Log(Device, L"Result", 3);
    }

    MmFreeContiguousMemorySpecifyCache(mem, NPAGES * PAGE_SIZE, MmNonCached);
}

NTSTATUS G31EvtPrepareHardware(WDFDEVICE Device, WDFCMRESLIST Raw, WDFCMRESLIST Translated)
{
    PDEVICE_CONTEXT ctx = GetContext(Device);
    UNREFERENCED_PARAMETER(Raw);

    for (ULONG i = 0; i < WdfCmResourceListGetCount(Translated); i++) {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR d = WdfCmResourceListGetDescriptor(Translated, i);
        if (d->Type == CmResourceTypeMemory && ctx->Gpu == NULL) {
            ctx->GpuLength = d->u.Memory.Length;
            ctx->Gpu = (volatile ULONG *)MmMapIoSpaceEx(d->u.Memory.Start, d->u.Memory.Length,
                                                        PAGE_READWRITE | PAGE_NOCACHE);
        }
    }
    if (ctx->Gpu == NULL)
        return STATUS_DEVICE_CONFIGURATION_ERROR;

    RunG31Probe(Device, ctx->Gpu);
    return STATUS_SUCCESS;
}

NTSTATUS G31EvtReleaseHardware(WDFDEVICE Device, WDFCMRESLIST Translated)
{
    PDEVICE_CONTEXT ctx = GetContext(Device);
    UNREFERENCED_PARAMETER(Translated);

    if (ctx->Gpu != NULL) {
        MmUnmapIoSpace((PVOID)ctx->Gpu, ctx->GpuLength);
        ctx->Gpu = NULL;
    }
    return STATUS_SUCCESS;
}

NTSTATUS G31EvtDeviceAdd(WDFDRIVER Driver, PWDFDEVICE_INIT DeviceInit)
{
    WDF_PNPPOWER_EVENT_CALLBACKS pnp;
    WDF_OBJECT_ATTRIBUTES attr;
    WDFDEVICE device;
    UNREFERENCED_PARAMETER(Driver);

    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&pnp);
    pnp.EvtDevicePrepareHardware = G31EvtPrepareHardware;
    pnp.EvtDeviceReleaseHardware = G31EvtReleaseHardware;
    WdfDeviceInitSetPnpPowerEventCallbacks(DeviceInit, &pnp);

    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attr, DEVICE_CONTEXT);
    return WdfDeviceCreate(&DeviceInit, &attr, &device);
}

NTSTATUS DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    WDF_DRIVER_CONFIG config;

    WDF_DRIVER_CONFIG_INIT(&config, G31EvtDeviceAdd);
    return WdfDriverCreate(DriverObject, RegistryPath, WDF_NO_OBJECT_ATTRIBUTES, &config, WDF_NO_HANDLE);
}
