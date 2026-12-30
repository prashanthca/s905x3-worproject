/** @file
  Little Magic NX3 (Amlogic S905X3 / SM1) Mali-G31 MP2 (Bifrost 0x7093) power-on.

  Ported from gusbourg/vim3-edk2 MesonGpuDxe.c.  Enables the Mali clock at
  666.67 MHz (fclk_div3, verified OPP in nx3_dump/live_dt.dts at 800 mV) and
  releases the DVALIN resets (ids 0x14 = 20 and 0x4E = 78) so ACPI GPU0
  (ACPI\AML7093) is backed by live, clocked hardware.

  Copyright (c) 2026, Gus Bourg. All rights reserved.<BR>
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <PiDxe.h>

#include <Library/ArmLib.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/TimerLib.h>

#include <MesonSm1.h>

#define MALI_GPU_ID              (MESON_SM1_MALI_BASE + 0x0000)

//
// HHI_MALI_CLK_CNTL fields (identical layout on G12A/G12B/SM1):
//   mali_0 select [11:9], divider [6:0], gate bit 8, top mux bit 31.
//
#define MALI_CLK_TOP_MUX         BIT31
#define MALI_CLK0_GATE           BIT8
#define MALI_CLK0_SEL_MASK       (7U << 9)
#define MALI_CLK0_SEL_FDIV2P5    (3U << 9)   // 800 MHz (top OPP)
#define MALI_CLK0_SEL_FDIV3      (4U << 9)   // 666.67 MHz (cool/safe default)
#define MALI_CLK0_DIV_MASK       0x7FU

//
// DVALIN reset lines, dt-bindings ids 0x14 (20) and 0x4E (78).
// Level registers are active-low: SET bit means out of reset.
//
#define RESET_LVL0_DVALIN_CAPB3  BIT20       // id 20 (0x14)
#define RESET_LVL2_DVALIN        BIT14       // id 78 (0x4E) - 64

//
// Bring-up watchdog: if the first GPU_ID read stalls AXI, reboot instead of
// wedging the board.
//
#define WDT_CTRL   0x00
#define WDT_TCNT   0x08
#define WDT_RESET  0x0C

STATIC
VOID
WatchdogStart (
  VOID
  )
{
  UINT32  Control;

  MmioAnd32 (MESON_SM1_WATCHDOG_BASE + WDT_CTRL, ~BIT18);
  MmioWrite32 (MESON_SM1_WATCHDOG_BASE + WDT_RESET, 0);
  Control = 24000U | BIT25 | BIT24 | BIT21;
  MmioWrite32 (MESON_SM1_WATCHDOG_BASE + WDT_CTRL, Control);
  MmioWrite32 (MESON_SM1_WATCHDOG_BASE + WDT_TCNT, 5000);
  MmioWrite32 (MESON_SM1_WATCHDOG_BASE + WDT_RESET, 0);
  MmioWrite32 (MESON_SM1_WATCHDOG_BASE + WDT_CTRL, Control | BIT18);
  ArmDataSynchronizationBarrier ();
}

STATIC
VOID
WatchdogStop (
  VOID
  )
{
  MmioAnd32 (MESON_SM1_WATCHDOG_BASE + WDT_CTRL, ~BIT18);
  MmioWrite32 (MESON_SM1_WATCHDOG_BASE + WDT_RESET, 0);
  ArmDataSynchronizationBarrier ();
}

STATIC
VOID
ConfigureMaliHardware (
  VOID
  )
{
  UINT32  GpuId;

  //
  // Park the glitch-free top mux on mali_0 and program mali_0 =
  // fclk_div3 / 1 = 666.67 MHz with the gate closed.  Keep in sync with
  // GPU0's "clock-frequency" property in Dsdt.asl.
  //
  MmioAnd32 (MESON_SM1_HHI_MALI_CLK_CNTL, ~MALI_CLK_TOP_MUX);
  MmioAndThenOr32 (
    MESON_SM1_HHI_MALI_CLK_CNTL,
    ~(MALI_CLK0_SEL_MASK | MALI_CLK0_DIV_MASK | MALI_CLK0_GATE),
    MALI_CLK0_SEL_FDIV3
    );
  ArmDataSynchronizationBarrier ();
  MicroSecondDelay (10);

  MmioOr32 (MESON_SM1_HHI_MALI_CLK_CNTL, MALI_CLK0_GATE);
  ArmDataSynchronizationBarrier ();

  //
  // Release DVALIN out of reset (set = deasserted in the level registers).
  //
  MmioOr32 (MESON_SM1_RESET_LEVEL0, RESET_LVL0_DVALIN_CAPB3);
  MmioOr32 (MESON_SM1_RESET_LEVEL2, RESET_LVL2_DVALIN);
  ArmDataSynchronizationBarrier ();
  MicroSecondDelay (100);

  //
  // Smoke test under the hardware watchdog; expect 0x70930000 (Mali-G31 r0p0).
  //
  WatchdogStart ();
  GpuId = MmioRead32 (MALI_GPU_ID);
  WatchdogStop ();

  DEBUG ((
    DEBUG_INFO,
    "MesonGpu: MALI_CLK=0x%08x LVL0=0x%08x LVL2=0x%08x GPU_ID=0x%08x\n",
    MmioRead32 (MESON_SM1_HHI_MALI_CLK_CNTL),
    MmioRead32 (MESON_SM1_RESET_LEVEL0),
    MmioRead32 (MESON_SM1_RESET_LEVEL2),
    GpuId
    ));
}

EFI_STATUS
EFIAPI
MesonGpuDxeEntryPoint (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  ConfigureMaliHardware ();
  return EFI_SUCCESS;
}
