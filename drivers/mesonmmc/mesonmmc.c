/*
 * mesonmmc.c - Read-only-first Storport miniport for Amlogic SM1 sd_emmc_c (eMMC).
 *
 * Targets Little Magic NX3 (S905X3 / meson-sm1) eMMC @ 0xFFE07000, GSIV 223.
 * Register programming follows MesonSdMmcDxe (vim3-edk2) / Linux meson-gx-mmc.
 *
 * SAFETY: Write operations are intentionally rejected (WP=1 / DATA_PROTECT)
 * until read-only operation against BJTD4R (29.1 GiB) is verified on hardware.
 *
 * SPDX-License-Identifier: BSD-2-Clause-Patent
 */

#pragma warning(disable:4152) /* function/data pointer conversion in HW_INITIALIZATION_DATA */
#pragma warning(disable:4201) /* nameless struct/union in WDK headers */
#pragma warning(disable:4214) /* bit field types other than int in WDK headers */
#include <miniport.h>
#include <storport.h>

/*
 * Standard SPC-4 / SBC-3 constants inlined directly to avoid WDK <scsi.h>
 * pulling in <srb.h>, which conflicts with <storport.h> on WDK 10.0.26100.0.
 */
#ifndef SCSIOP_TEST_UNIT_READY
#define SCSIOP_TEST_UNIT_READY         0x00
#define SCSIOP_INQUIRY                 0x12
#define SCSIOP_MODE_SENSE              0x1A
#define SCSIOP_START_STOP_UNIT         0x1B
#define SCSIOP_READ_CAPACITY           0x25
#define SCSIOP_READ                    0x28
#define SCSIOP_WRITE                   0x2A
#define SCSIOP_VERIFY                  0x2F
#define SCSIOP_SYNCHRONIZE_CACHE       0x35
#define SCSIOP_MODE_SENSE10            0x5A
#define SCSIOP_READ16                  0x88
#define SCSIOP_WRITE16                 0x8A
#define SCSIOP_SYNCHRONIZE_CACHE16     0x91
#define SCSIOP_READ_CAPACITY16         0x9E
#define SCSIOP_REPORT_LUNS             0xA0
#endif

#ifndef SCSISTAT_GOOD
#define SCSISTAT_GOOD                  0x00
#define SCSISTAT_CHECK_CONDITION       0x02
#endif

#ifndef SCSI_SENSE_NOT_READY
#define SCSI_SENSE_NOT_READY           0x02
#define SCSI_SENSE_MEDIUM_ERROR        0x03
#define SCSI_SENSE_ILLEGAL_REQUEST     0x05
#define SCSI_SENSE_DATA_PROTECT        0x07
#endif

#ifndef STATUS_SUCCESS
#define STATUS_SUCCESS             ((LONG)0x00000000L)
#endif
#ifndef MM_ANY_NODE_OK
#define MM_ANY_NODE_OK             0x80000000UL
#endif
#ifndef SCSI_ADSENSE_UNRECOVERED_READ_ERROR
#define SCSI_ADSENSE_UNRECOVERED_READ_ERROR 0x11
#endif
#ifndef SCSI_ADSENSE_NO_MEDIA_IN_DEVICE
#define SCSI_ADSENSE_NO_MEDIA_IN_DEVICE 0x3A
#endif
#ifndef SCSI_ADSENSE_WRITE_PROTECT
#define SCSI_ADSENSE_WRITE_PROTECT 0x27
#endif
#ifndef SCSI_ADSENSE_ILLEGAL_COMMAND
#define SCSI_ADSENSE_ILLEGAL_COMMAND 0x20
#endif
#ifndef MMC_STATUS_OK
#define MMC_OK                     0L
#define MMC_ERR_TIMEOUT            (-1L)
#define MMC_ERR_IO                 (-2L)
#define MMC_ERR_NOMEDIA            (-3L)
#define MMC_ERR_PARAM              (-4L)
#endif

/* ---- Amlogic SD_EMMC register map (offset from 0xFFE07000) ---- */
#define SD_EMMC_CLOCK              0x00
#define   CLK_MAX_DIV              63U
#define   CLK_SRC_24M              (0U << 6)
#define   CLK_SRC_DIV2             (1U << 6)
#define   CLK_CO_PHASE_180         (2U << 8)
#define   CLK_TX_PHASE_000         (0U << 10)

#define SD_EMMC_CFG                0x44
#define   CFG_BUS_WIDTH_MASK       0x3U
#define   CFG_BUS_WIDTH_1          0U
#define   CFG_BUS_WIDTH_4          1U
#define   CFG_BUS_WIDTH_8          2U
#define   CFG_BL_LEN_MASK          (0xFU << 4)
#define   CFG_BL_LEN_SHIFT         4
#define   CFG_RESP_TIMEOUT_256     (8U << 8)
#define   CFG_RESP_TIMEOUT_MASK    (0xFU << 8)
#define   CFG_RC_CC_16             (4U << 12)
#define   CFG_RC_CC_MASK           (0xFU << 12)
#define   CFG_SDCLK_ALWAYS_ON      (1U << 18)
#define   CFG_AUTO_CLK             (1U << 23)

#define SD_EMMC_STATUS             0x48
#define   STATUS_CLEAR_MASK        0xFFFFU
#define   STATUS_ERROR_MASK        0x1FFFU
#define   STATUS_RESP_TIMEOUT      (1U << 11)
#define   STATUS_END_OF_CHAIN      (1U << 13)

#define SD_EMMC_IRQ_EN             0x4C
#define SD_EMMC_CMD_CFG            0x50
#define   CMD_CFG_LENGTH_MASK      0x1FFU
#define   CMD_CFG_BLOCK_MODE       (1U << 9)
#define   CMD_CFG_R1B              (1U << 10)
#define   CMD_CFG_END_OF_CHAIN     (1U << 11)
#define   CMD_CFG_TIMEOUT_4S       (12U << 12)
#define   CMD_CFG_NO_RESP          (1U << 16)
#define   CMD_CFG_DATA_IO          (1U << 18)
#define   CMD_CFG_DATA_WR          (1U << 19)
#define   CMD_CFG_RESP_NOCRC       (1U << 20)
#define   CMD_CFG_RESP_128         (1U << 21)
#define   CMD_CFG_CMD_INDEX_SHIFT  24
#define   CMD_CFG_OWNER            (1U << 31)

#define SD_EMMC_CMD_ARG            0x54
#define SD_EMMC_CMD_DAT            0x58
#define SD_EMMC_CMD_RSP            0x5C
#define SD_EMMC_CMD_RSP1           0x60
#define SD_EMMC_CMD_RSP2           0x64
#define SD_EMMC_CMD_RSP3           0x68

#define SD_EMMC_MMIO_SIZE          0x800U
#define SD_EMMC_CLKSRC_24M         24000000U
#define SD_EMMC_CLKSRC_DIV2        1000000000U
#define MMC_INIT_CLOCK_HZ          400000U
#define MMC_XFER_CLOCK_HZ          50000000U
#define MMC_CMD_TIMEOUT_US         250000U
#define MMC_SECTOR_SIZE            512U
#define MMC_MAX_XFER_SECTORS       128U
#define MMC_BOUNCE_BYTES           (MMC_MAX_XFER_SECTORS * MMC_SECTOR_SIZE)

/* ---- MMC opcodes ---- */
#define MMC_CMD0_GO_IDLE           0U
#define MMC_CMD1_SEND_OP_COND      1U
#define MMC_CMD2_ALL_SEND_CID      2U
#define MMC_CMD3_SET_REL_ADDR      3U
#define MMC_CMD6_SWITCH            6U
#define MMC_CMD7_SELECT_CARD       7U
#define MMC_CMD8_SEND_EXT_CSD      8U
#define MMC_CMD9_SEND_CSD          9U
#define MMC_CMD12_STOP_TRANS       12U
#define MMC_CMD13_SEND_STATUS      13U
#define MMC_CMD17_READ_SINGLE      17U
#define MMC_CMD18_READ_MULTI       18U

#define MMC_RSP_NONE               0U
#define MMC_RSP_R1                 1U
#define MMC_RSP_R1B                2U
#define MMC_RSP_R2                 3U
#define MMC_RSP_R3                 4U

#define MMC_RCA                    1U
#define MMC_OCR_HCS                (1U << 30)
#define MMC_OCR_READY              (1U << 31)
#define MMC_OCR_VOLTAGE_MASK       0x00FF8080U

typedef struct _MESONMMC_EXT {
    PUCHAR            Base;
    BOOLEAN           Mapped;
    BOOLEAN           CardReady;
    BOOLEAN           HighCapacity;
    ULONG             BusWidth;
    ULONGLONG         SectorCount;
    PUCHAR            BounceVa;
    PHYSICAL_ADDRESS  BouncePa;
    ULONG             Rsp[4];
} MESONMMC_EXT, *PMESONMMC_EXT;

static __forceinline ULONG MmcRead32(_In_ PMESONMMC_EXT Ext, _In_ ULONG Offset)
{
    return StorPortReadRegisterUlong(Ext, (PULONG)(Ext->Base + Offset));
}

static __forceinline VOID MmcWrite32(_In_ PMESONMMC_EXT Ext, _In_ ULONG Offset, _In_ ULONG Value)
{
    StorPortWriteRegisterUlong(Ext, (PULONG)(Ext->Base + Offset), Value);
}

static VOID MmcSetClock(_In_ PMESONMMC_EXT Ext, _In_ ULONG Hz)
{
    ULONG SourceHz;
    ULONG Source;
    ULONG Div;

    if (Hz > 16000000U) {
        SourceHz = SD_EMMC_CLKSRC_DIV2;
        Source = CLK_SRC_DIV2;
    } else {
        SourceHz = SD_EMMC_CLKSRC_24M;
        Source = CLK_SRC_24M;
    }

    Div = (SourceHz + Hz - 1U) / Hz;
    if (Div < 1U) {
        Div = 1U;
    }
    if (Div > CLK_MAX_DIV) {
        Div = CLK_MAX_DIV;
    }

    MmcWrite32(Ext, SD_EMMC_CLOCK, CLK_CO_PHASE_180 | CLK_TX_PHASE_000 | Source | Div);
}

static VOID MmcSetBusWidth(_In_ PMESONMMC_EXT Ext, _In_ ULONG Width)
{
    ULONG Cfg;
    ULONG Enc;

    if (Width == 8U) {
        Enc = CFG_BUS_WIDTH_8;
    } else if (Width == 4U) {
        Enc = CFG_BUS_WIDTH_4;
    } else {
        Enc = CFG_BUS_WIDTH_1;
        Width = 1U;
    }

    Cfg = MmcRead32(Ext, SD_EMMC_CFG);
    Cfg &= ~(CFG_BUS_WIDTH_MASK | CFG_RESP_TIMEOUT_MASK | CFG_RC_CC_MASK | CFG_SDCLK_ALWAYS_ON);
    Cfg |= Enc | CFG_RESP_TIMEOUT_256 | CFG_RC_CC_16 | CFG_AUTO_CLK;
    MmcWrite32(Ext, SD_EMMC_CFG, Cfg);
    Ext->BusWidth = Width;
}

static LONG MmcSendCmd(
    _In_ PMESONMMC_EXT Ext,
    _In_ ULONG Index,
    _In_ ULONG Arg,
    _In_ ULONG RspType,
    _In_ ULONG DataLen,
    _In_ ULONG BlockSizeLog2
    )
{
    ULONG Cmd;
    ULONG Cfg;
    ULONG Status = 0;
    ULONG Blocks;
    ULONG i;

    Cmd = (Index << CMD_CFG_CMD_INDEX_SHIFT) | CMD_CFG_TIMEOUT_4S | CMD_CFG_OWNER | CMD_CFG_END_OF_CHAIN;
    if (RspType == MMC_RSP_NONE) {
        Cmd |= CMD_CFG_NO_RESP;
    } else if (RspType == MMC_RSP_R2) {
        Cmd |= CMD_CFG_RESP_128;
    } else if (RspType == MMC_RSP_R3) {
        Cmd |= CMD_CFG_RESP_NOCRC;
    } else if (RspType == MMC_RSP_R1B) {
        Cmd |= CMD_CFG_R1B;
    }

    if (DataLen > 0U) {
        if (DataLen > MMC_BOUNCE_BYTES) {
            return MMC_ERR_PARAM;
        }
        Blocks = DataLen >> BlockSizeLog2;
        if (Blocks == 0U || Blocks > CMD_CFG_LENGTH_MASK) {
            return MMC_ERR_PARAM;
        }
        Cfg = MmcRead32(Ext, SD_EMMC_CFG);
        Cfg &= ~CFG_BL_LEN_MASK;
        Cfg |= (BlockSizeLog2 << CFG_BL_LEN_SHIFT);
        MmcWrite32(Ext, SD_EMMC_CFG, Cfg);

        Cmd |= CMD_CFG_DATA_IO | CMD_CFG_BLOCK_MODE | (Blocks & CMD_CFG_LENGTH_MASK);
        MmcWrite32(Ext, SD_EMMC_CMD_DAT, Ext->BouncePa.LowPart);
    } else {
        MmcWrite32(Ext, SD_EMMC_CMD_DAT, 0);
    }

    MmcWrite32(Ext, SD_EMMC_STATUS, STATUS_CLEAR_MASK);
    StorPortWriteRegisterUlong(Ext, (PULONG)(Ext->Base + SD_EMMC_CMD_CFG), Cmd);
    StorPortWriteRegisterUlong(Ext, (PULONG)(Ext->Base + SD_EMMC_CMD_ARG), Arg);

    for (i = 0; i < MMC_CMD_TIMEOUT_US; i++) {
        Status = MmcRead32(Ext, SD_EMMC_STATUS);
        if ((Status & STATUS_END_OF_CHAIN) != 0U) {
            break;
        }
        StorPortStallExecution(1);
    }

    Ext->Rsp[0] = MmcRead32(Ext, SD_EMMC_CMD_RSP);
    Ext->Rsp[1] = MmcRead32(Ext, SD_EMMC_CMD_RSP1);
    Ext->Rsp[2] = MmcRead32(Ext, SD_EMMC_CMD_RSP2);
    Ext->Rsp[3] = MmcRead32(Ext, SD_EMMC_CMD_RSP3);
    MmcWrite32(Ext, SD_EMMC_STATUS, STATUS_CLEAR_MASK);

    if ((Status & STATUS_END_OF_CHAIN) == 0U) {
        return MMC_ERR_TIMEOUT;
    }
    if ((Status & STATUS_RESP_TIMEOUT) != 0U) {
        return MMC_ERR_TIMEOUT;
    }
    if ((Status & STATUS_ERROR_MASK) != 0U) {
        return MMC_ERR_IO;
    }

    return MMC_OK;
}

static LONG MmcInitCard(_In_ PMESONMMC_EXT Ext)
{
    LONG Rc;
    ULONG i;
    ULONG Ocr = 0;
    ULONG SecCount;

    /*
     * Write SD_EMMC_CLOCK first before accessing core registers (0x40+):
     * if divider is zero at reset, core register reads stall the AXI bus.
     */
    MmcSetClock(Ext, MMC_INIT_CLOCK_HZ);
    MmcWrite32(Ext, SD_EMMC_STATUS, STATUS_CLEAR_MASK);
    MmcWrite32(Ext, SD_EMMC_IRQ_EN, 0);
    MmcSetBusWidth(Ext, 1U);

    (VOID)MmcSendCmd(Ext, MMC_CMD0_GO_IDLE, 0, MMC_RSP_NONE, 0, 0);
    StorPortStallExecution(2000);

    for (i = 0; i < 200U; i++) {
        Rc = MmcSendCmd(Ext, MMC_CMD1_SEND_OP_COND, MMC_OCR_HCS | MMC_OCR_VOLTAGE_MASK, MMC_RSP_R3, 0, 0);
        if (Rc == MMC_OK) {
            Ocr = Ext->Rsp[0];
            if ((Ocr & MMC_OCR_READY) != 0U) {
                break;
            }
        }
        StorPortStallExecution(5000);
    }
    if ((Ocr & MMC_OCR_READY) == 0U) {
        return MMC_ERR_NOMEDIA;
    }
    Ext->HighCapacity = ((Ocr & MMC_OCR_HCS) != 0U);

    Rc = MmcSendCmd(Ext, MMC_CMD2_ALL_SEND_CID, 0, MMC_RSP_R2, 0, 0);
    if (Rc != MMC_OK) {
        return Rc;
    }

    Rc = MmcSendCmd(Ext, MMC_CMD3_SET_REL_ADDR, MMC_RCA << 16, MMC_RSP_R1, 0, 0);
    if (Rc != MMC_OK) {
        return Rc;
    }

    Rc = MmcSendCmd(Ext, MMC_CMD9_SEND_CSD, MMC_RCA << 16, MMC_RSP_R2, 0, 0);
    if (Rc != MMC_OK) {
        return Rc;
    }

    Rc = MmcSendCmd(Ext, MMC_CMD7_SELECT_CARD, MMC_RCA << 16, MMC_RSP_R1B, 0, 0);
    if (Rc != MMC_OK) {
        return Rc;
    }

    /* Switch to 4-bit bus first (safe even if D4-D7 are unrouted on some boards). */
    Rc = MmcSendCmd(Ext, MMC_CMD6_SWITCH, (3U << 24) | (183U << 16) | (1U << 8), MMC_RSP_R1B, 0, 0);
    if (Rc == MMC_OK) {
        MmcSetBusWidth(Ext, 4U);
    }

    /* Switch to High Speed timing (HS_TIMING = 1) and raise clock to 50 MHz. */
    Rc = MmcSendCmd(Ext, MMC_CMD6_SWITCH, (3U << 24) | (185U << 16) | (1U << 8), MMC_RSP_R1B, 0, 0);
    if (Rc == MMC_OK) {
        MmcSetClock(Ext, MMC_XFER_CLOCK_HZ);
    }

    /* Read EXT_CSD (512 bytes) to obtain SEC_COUNT (bytes 212..215 LE). */
    RtlZeroMemory(Ext->BounceVa, MMC_SECTOR_SIZE);
    Rc = MmcSendCmd(Ext, MMC_CMD8_SEND_EXT_CSD, 0, MMC_RSP_R1, MMC_SECTOR_SIZE, 9U);
    if (Rc != MMC_OK) {
        return Rc;
    }

    SecCount = ((ULONG)Ext->BounceVa[212]) |
               ((ULONG)Ext->BounceVa[213] << 8) |
               ((ULONG)Ext->BounceVa[214] << 16) |
               ((ULONG)Ext->BounceVa[215] << 24);
    if (SecCount == 0U) {
        return MMC_ERR_NOMEDIA;
    }

    Ext->SectorCount = SecCount;
    Ext->CardReady = TRUE;
    return MMC_OK;
}

static LONG MmcReadSectors(
    _In_ PMESONMMC_EXT Ext,
    _In_ ULONGLONG Lba,
    _In_ ULONG Count,
    _Out_writes_bytes_(Count * MMC_SECTOR_SIZE) PUCHAR Dest
    )
{
    LONG Rc;
    ULONG Offset = 0;

    if (!Ext->CardReady) {
        return MMC_ERR_NOMEDIA;
    }
    if ((Lba >= Ext->SectorCount) || (Count > (Ext->SectorCount - Lba))) {
        return MMC_ERR_PARAM;
    }

    while (Count > 0U) {
        ULONG Chunk = (Count > MMC_MAX_XFER_SECTORS) ? MMC_MAX_XFER_SECTORS : Count;
        ULONG Bytes = Chunk * MMC_SECTOR_SIZE;
        ULONG Arg = Ext->HighCapacity ? (ULONG)Lba : (ULONG)(Lba * MMC_SECTOR_SIZE);
        ULONG Cmd = (Chunk == 1U) ? MMC_CMD17_READ_SINGLE : MMC_CMD18_READ_MULTI;

        Rc = MmcSendCmd(Ext, Cmd, Arg, MMC_RSP_R1, Bytes, 9U);
        if (Chunk > 1U) {
            (VOID)MmcSendCmd(Ext, MMC_CMD12_STOP_TRANS, 0, MMC_RSP_R1B, 0, 0);
        }
        if (Rc != MMC_OK) {
            return Rc;
        }

        StorPortCopyMemory(Dest + Offset, Ext->BounceVa, Bytes);
        Lba += Chunk;
        Count -= Chunk;
        Offset += Bytes;
    }

    return MMC_OK;
}

static VOID SetSenseData(
    _Inout_ PSCSI_REQUEST_BLOCK Srb,
    _In_ UCHAR SenseKey,
    _In_ UCHAR Asc,
    _In_ UCHAR Ascq
    )
{
    PUCHAR Sense = (PUCHAR)Srb->SenseInfoBuffer;
    Srb->SrbStatus = SRB_STATUS_ERROR;
    Srb->ScsiStatus = SCSISTAT_CHECK_CONDITION;
    if ((Sense != NULL) && (Srb->SenseInfoBufferLength >= 18U)) {
        RtlZeroMemory(Sense, Srb->SenseInfoBufferLength);
        Sense[0] = 0xF0;   /* Valid=1, ErrorCode=0x70 (fixed format) */
        Sense[2] = SenseKey;
        Sense[7] = 10;     /* AdditionalSenseLength = 18 - 8 */
        Sense[12] = Asc;
        Sense[13] = Ascq;
        Srb->SrbStatus |= SRB_STATUS_AUTOSENSE_VALID;
    }
}

static ULONG MesonMmcFindAdapter(
    _In_ PVOID DeviceExtension,
    _In_ PVOID HwContext,
    _In_ PVOID BusInformation,
    _In_z_ PCHAR ArgumentString,
    _Inout_ PPORT_CONFIGURATION_INFORMATION ConfigInfo,
    _Out_ PBOOLEAN Again
    )
{
    PMESONMMC_EXT Ext = (PMESONMMC_EXT)DeviceExtension;
    PHYSICAL_ADDRESS LowAddr;
    PHYSICAL_ADDRESS HighAddr;
    PHYSICAL_ADDRESS Boundary;
    ULONG i;

    UNREFERENCED_PARAMETER(HwContext);
    UNREFERENCED_PARAMETER(BusInformation);
    UNREFERENCED_PARAMETER(ArgumentString);

    *Again = FALSE;

    ConfigInfo->MaximumTransferLength = MMC_BOUNCE_BYTES;
    ConfigInfo->NumberOfPhysicalBreaks = 16;
    ConfigInfo->AlignmentMask = 0x3;
    ConfigInfo->NumberOfBuses = 1;
    ConfigInfo->MaximumNumberOfTargets = 1;
    ConfigInfo->MaximumNumberOfLogicalUnits = 1;
    ConfigInfo->InitiatorBusId[0] = 7;
    ConfigInfo->ScatterGather = FALSE;
    ConfigInfo->Master = TRUE;
    ConfigInfo->NeedPhysicalAddresses = TRUE;
    ConfigInfo->Dma32BitAddresses = TRUE;
    ConfigInfo->Dma64BitAddresses = 0;
    ConfigInfo->CachesData = FALSE;
    ConfigInfo->SynchronizationModel = StorSynchronizeFullDuplex;

    if (ConfigInfo->AccessRanges == NULL || ConfigInfo->NumberOfAccessRanges == 0) {
        return SP_RETURN_NOT_FOUND;
    }

    for (i = 0; i < ConfigInfo->NumberOfAccessRanges; i++) {
        PACCESS_RANGE Range = &(*ConfigInfo->AccessRanges)[i];
        if (Range->RangeInMemory && Range->RangeLength >= SD_EMMC_MMIO_SIZE) {
            Ext->Base = (PUCHAR)StorPortGetDeviceBase(
                Ext,
                ConfigInfo->AdapterInterfaceType,
                ConfigInfo->SystemIoBusNumber,
                Range->RangeStart,
                Range->RangeLength,
                FALSE
                );
            if (Ext->Base != NULL) {
                Ext->Mapped = TRUE;
                break;
            }
        }
    }
    if (!Ext->Mapped) {
        return SP_RETURN_NOT_FOUND;
    }

    {
        PVOID BouncePtr = NULL;
        ULONG AllocStatus;

        LowAddr.QuadPart = 0;
        HighAddr.QuadPart = 0xFFFFFFFFULL;
        Boundary.QuadPart = 0;
        AllocStatus = StorPortAllocateContiguousMemorySpecifyCacheNode(
            Ext,
            MMC_BOUNCE_BYTES,
            LowAddr,
            HighAddr,
            Boundary,
            MmNonCached,
            MM_ANY_NODE_OK,
            &BouncePtr
            );
        if (AllocStatus != STOR_STATUS_SUCCESS || BouncePtr == NULL) {
            return SP_RETURN_ERROR;
        }
        Ext->BounceVa = (PUCHAR)BouncePtr;
    }

    {
        ULONG Len = MMC_BOUNCE_BYTES;
        Ext->BouncePa = StorPortGetPhysicalAddress(Ext, NULL, Ext->BounceVa, &Len);
        if (Ext->BouncePa.QuadPart == 0 || Ext->BouncePa.HighPart != 0) {
            return SP_RETURN_ERROR;
        }
    }

    return SP_RETURN_FOUND;
}

static BOOLEAN MesonMmcInitialize(_In_ PVOID DeviceExtension)
{
    PMESONMMC_EXT Ext = (PMESONMMC_EXT)DeviceExtension;
    return (MmcInitCard(Ext) == MMC_OK) ? TRUE : FALSE;
}

static BOOLEAN MesonMmcResetBus(_In_ PVOID DeviceExtension, _In_ ULONG PathId)
{
    PMESONMMC_EXT Ext = (PMESONMMC_EXT)DeviceExtension;
    UNREFERENCED_PARAMETER(PathId);
    return (MmcInitCard(Ext) == MMC_OK) ? TRUE : FALSE;
}

static BOOLEAN MesonMmcStartIo(_In_ PVOID DeviceExtension, _In_ PSCSI_REQUEST_BLOCK Srb)
{
    PMESONMMC_EXT Ext = (PMESONMMC_EXT)DeviceExtension;
    PUCHAR Cdb = Srb->Cdb;
    PUCHAR Buf = (PUCHAR)Srb->DataBuffer;

    Srb->ScsiStatus = SCSISTAT_GOOD;
    Srb->SrbStatus = SRB_STATUS_SUCCESS;

    if (Srb->Function != SRB_FUNCTION_EXECUTE_SCSI) {
        Srb->SrbStatus = SRB_STATUS_INVALID_REQUEST;
        StorPortNotification(RequestComplete, Ext, Srb);
        return TRUE;
    }

    if (Srb->PathId != 0 || Srb->TargetId != 0 || Srb->Lun != 0) {
        Srb->SrbStatus = SRB_STATUS_NO_DEVICE;
        StorPortNotification(RequestComplete, Ext, Srb);
        return TRUE;
    }

    switch (Cdb[0]) {
    case SCSIOP_TEST_UNIT_READY:
        if (!Ext->CardReady) {
            SetSenseData(Srb, SCSI_SENSE_NOT_READY, SCSI_ADSENSE_NO_MEDIA_IN_DEVICE, 0);
        }
        break;

    case SCSIOP_INQUIRY:
        if (Buf != NULL && Srb->DataTransferLength >= 36) {
            RtlZeroMemory(Buf, Srb->DataTransferLength);
            Buf[0] = 0x00; /* DIRECT_ACCESS_DEVICE */
            Buf[1] = 0x00; /* RMB = 0 (non-removable) */
            Buf[2] = 0x05; /* SPC-3 */
            Buf[3] = 0x02; /* ResponseDataFormat = 2 */
            Buf[4] = 31;   /* AdditionalLength = 36 - 5 */
            StorPortCopyMemory(Buf + 8,  "AMLOGIC ",         8);
            StorPortCopyMemory(Buf + 16, "MESON EMMC RO   ", 16);
            StorPortCopyMemory(Buf + 32, "0001",             4);
            Srb->DataTransferLength = 36;
        } else {
            Srb->SrbStatus = SRB_STATUS_INVALID_REQUEST;
        }
        break;

    case SCSIOP_REPORT_LUNS:
        if (Buf != NULL && Srb->DataTransferLength >= 16) {
            RtlZeroMemory(Buf, Srb->DataTransferLength);
            Buf[3] = 8; /* One LUN (LUN 0) */
            Srb->DataTransferLength = 16;
        }
        break;

    case SCSIOP_READ_CAPACITY:
        if (Buf != NULL && Srb->DataTransferLength >= 8) {
            ULONGLONG LastLba = (Ext->SectorCount > 0) ? (Ext->SectorCount - 1) : 0;
            ULONG Last32 = (LastLba > 0xFFFFFFFFULL) ? 0xFFFFFFFFUL : (ULONG)LastLba;
            Buf[0] = (UCHAR)(Last32 >> 24);
            Buf[1] = (UCHAR)(Last32 >> 16);
            Buf[2] = (UCHAR)(Last32 >> 8);
            Buf[3] = (UCHAR)(Last32);
            Buf[4] = 0;
            Buf[5] = 0;
            Buf[6] = (UCHAR)((MMC_SECTOR_SIZE >> 8) & 0xFFU);
            Buf[7] = (UCHAR)(MMC_SECTOR_SIZE & 0xFFU);
            Srb->DataTransferLength = 8;
        }
        break;

    case SCSIOP_READ_CAPACITY16:
        if (Buf != NULL && Srb->DataTransferLength >= 12) {
            ULONGLONG LastLba = (Ext->SectorCount > 0) ? (Ext->SectorCount - 1) : 0;
            ULONG i;
            RtlZeroMemory(Buf, Srb->DataTransferLength);
            for (i = 0; i < 8; i++) {
                Buf[i] = (UCHAR)(LastLba >> (56 - i * 8));
            }
            Buf[8] = 0;
            Buf[9] = 0;
            Buf[10] = (UCHAR)((MMC_SECTOR_SIZE >> 8) & 0xFFU);
            Buf[11] = (UCHAR)(MMC_SECTOR_SIZE & 0xFFU);
            Srb->DataTransferLength = (Srb->DataTransferLength < 32U) ? Srb->DataTransferLength : 32U;
        }
        break;

    case SCSIOP_MODE_SENSE:
        if (Buf != NULL && Srb->DataTransferLength >= 4) {
            RtlZeroMemory(Buf, Srb->DataTransferLength);
            Buf[0] = 3;
            Buf[1] = 0;
            Buf[2] = 0x80; /* WP = 1 (read-only safety mode) */
            Buf[3] = 0;
            Srb->DataTransferLength = 4;
        }
        break;

    case SCSIOP_MODE_SENSE10:
        if (Buf != NULL && Srb->DataTransferLength >= 8) {
            RtlZeroMemory(Buf, Srb->DataTransferLength);
            Buf[1] = 6;
            Buf[3] = 0x80; /* WP = 1 (read-only safety mode) */
            Srb->DataTransferLength = 8;
        }
        break;

    case SCSIOP_READ:
    case SCSIOP_READ16: {
        ULONGLONG Lba = 0;
        ULONG Blocks = 0;
        LONG Rc;

        if (Cdb[0] == SCSIOP_READ) {
            Lba = ((ULONGLONG)Cdb[2] << 24) | ((ULONGLONG)Cdb[3] << 16) |
                  ((ULONGLONG)Cdb[4] << 8) | (ULONGLONG)Cdb[5];
            Blocks = ((ULONG)Cdb[7] << 8) | (ULONG)Cdb[8];
        } else {
            ULONG i;
            for (i = 0; i < 8; i++) {
                Lba = (Lba << 8) | (ULONGLONG)Cdb[2 + i];
            }
            Blocks = ((ULONG)Cdb[10] << 24) | ((ULONG)Cdb[11] << 16) |
                     ((ULONG)Cdb[12] << 8) | (ULONG)Cdb[13];
        }

        if (Buf == NULL || Blocks == 0 || (Blocks * MMC_SECTOR_SIZE) > Srb->DataTransferLength) {
            Srb->SrbStatus = SRB_STATUS_INVALID_REQUEST;
            break;
        }

        Rc = MmcReadSectors(Ext, Lba, Blocks, Buf);
        if (Rc != MMC_OK) {
            SetSenseData(Srb, SCSI_SENSE_MEDIUM_ERROR, SCSI_ADSENSE_UNRECOVERED_READ_ERROR, 0);
        } else {
            Srb->DataTransferLength = Blocks * MMC_SECTOR_SIZE;
        }
        break;
    }

    case SCSIOP_WRITE:
    case SCSIOP_WRITE16:
        SetSenseData(Srb, SCSI_SENSE_DATA_PROTECT, SCSI_ADSENSE_WRITE_PROTECT, 0);
        break;

    case SCSIOP_SYNCHRONIZE_CACHE:
    case SCSIOP_SYNCHRONIZE_CACHE16:
    case SCSIOP_VERIFY:
    case SCSIOP_START_STOP_UNIT:
        break;

    default:
        SetSenseData(Srb, SCSI_SENSE_ILLEGAL_REQUEST, SCSI_ADSENSE_ILLEGAL_COMMAND, 0);
        break;
    }

    StorPortNotification(RequestComplete, Ext, Srb);
    return TRUE;
}

static BOOLEAN MesonMmcInterrupt(_In_ PVOID DeviceExtension)
{
    UNREFERENCED_PARAMETER(DeviceExtension);
    return FALSE;
}

static BOOLEAN MesonMmcBuildIo(_In_ PVOID DeviceExtension, _In_ PSCSI_REQUEST_BLOCK Srb)
{
    UNREFERENCED_PARAMETER(DeviceExtension);
    UNREFERENCED_PARAMETER(Srb);
    return TRUE;
}

static SCSI_ADAPTER_CONTROL_STATUS MesonMmcAdapterControl(
    _In_ PVOID DeviceExtension,
    _In_ SCSI_ADAPTER_CONTROL_TYPE ControlType,
    _In_ PVOID Parameters
    )
{
    UNREFERENCED_PARAMETER(DeviceExtension);
    switch (ControlType) {
    case ScsiQuerySupportedControlTypes: {
        PSCSI_SUPPORTED_CONTROL_TYPE_LIST List = (PSCSI_SUPPORTED_CONTROL_TYPE_LIST)Parameters;
        if (List->MaxControlType > ScsiQuerySupportedControlTypes) {
            List->SupportedTypeList[ScsiQuerySupportedControlTypes] = TRUE;
        }
        if (List->MaxControlType > ScsiStopAdapter) {
            List->SupportedTypeList[ScsiStopAdapter] = TRUE;
        }
        if (List->MaxControlType > ScsiRestartAdapter) {
            List->SupportedTypeList[ScsiRestartAdapter] = TRUE;
        }
        return ScsiAdapterControlSuccess;
    }
    case ScsiStopAdapter:
    case ScsiRestartAdapter:
        return ScsiAdapterControlSuccess;
    default:
        return ScsiAdapterControlUnsuccessful;
    }
}

ULONG DriverEntry(_In_ PVOID DriverObject, _In_ PVOID RegistryPath)
{
    HW_INITIALIZATION_DATA HwInit;
    ULONG StatusInternal;
    ULONG StatusPnpBus;

    RtlZeroMemory(&HwInit, sizeof(HwInit));
    HwInit.HwInitializationDataSize = sizeof(HwInit);
    HwInit.AdapterInterfaceType = Internal;
    HwInit.HwFindAdapter = MesonMmcFindAdapter;
    HwInit.HwInitialize = MesonMmcInitialize;
    HwInit.HwStartIo = MesonMmcStartIo;
    HwInit.HwBuildIo = MesonMmcBuildIo;
    HwInit.HwInterrupt = MesonMmcInterrupt;
    HwInit.HwResetBus = MesonMmcResetBus;
    HwInit.HwAdapterControl = MesonMmcAdapterControl;
    HwInit.DeviceExtensionSize = sizeof(MESONMMC_EXT);
    HwInit.NumberOfAccessRanges = 1;
    HwInit.MapBuffers = STOR_MAP_ALL_BUFFERS_INCLUDING_READ_WRITE;
    HwInit.NeedPhysicalAddresses = TRUE;
    HwInit.AutoRequestSense = TRUE;
    HwInit.MultipleRequestPerLu = FALSE;
    HwInit.SrbExtensionSize = 0;

    /* ACPI-enumerated controllers may present as Internal (0) or PNPBus (15). */
    StatusInternal = StorPortInitialize(DriverObject, RegistryPath, &HwInit, NULL);
    HwInit.AdapterInterfaceType = PNPBus;
    StatusPnpBus = StorPortInitialize(DriverObject, RegistryPath, &HwInit, NULL);
    return (StatusInternal == 0 || StatusPnpBus == 0) ? 0 : StatusInternal;
}
