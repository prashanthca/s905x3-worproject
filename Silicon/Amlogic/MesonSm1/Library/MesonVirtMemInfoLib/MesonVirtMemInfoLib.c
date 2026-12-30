/** @file
  MMU memory map for Meson SM1 (S905X3).

  Copyright (c) 2026, Gus Bourg. All rights reserved.<BR>
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Base.h>
#include <Library/ArmLib.h>
#include <Library/DebugLib.h>
#include <Library/MemoryAllocationLib.h>

#include <MesonSm1.h>

#define DESCRIPTOR_COUNT  5

VOID
ArmVirtGetMemoryMap (
  OUT ARM_MEMORY_REGION_DESCRIPTOR  **VirtualMemoryMap
  )
{
  ARM_MEMORY_REGION_DESCRIPTOR  *Map;

  ASSERT (VirtualMemoryMap != NULL);
  Map = AllocateZeroPool (sizeof (*Map) * DESCRIPTOR_COUNT);
  ASSERT (Map != NULL);
  if (Map == NULL) {
    return;
  }

  //
  // Low DRAM below secmon (0x00000000..0x05000000).
  //
  Map[0].PhysicalBase = MESON_SM1_DRAM_LOW_BASE;
  Map[0].VirtualBase  = MESON_SM1_DRAM_LOW_BASE;
  Map[0].Length       = MESON_SM1_DRAM_LOW_SIZE;
  Map[0].Attributes   = ARM_MEMORY_REGION_ATTRIBUTE_WRITE_BACK;

  //
  // Secure monitor / BL31 / BL32 reserved memory (0x05000000..0x07300000).
  //
  Map[1].PhysicalBase = MESON_SM1_SECURE_BASE;
  Map[1].VirtualBase  = MESON_SM1_SECURE_BASE;
  Map[1].Length       = MESON_SM1_SECURE_SIZE;
  Map[1].Attributes   = ARM_MEMORY_REGION_ATTRIBUTE_DEVICE;

  //
  // Main DRAM above secmon (0x07300000..0xF0000000).
  //
  Map[2].PhysicalBase = MESON_SM1_DRAM_HIGH_BASE;
  Map[2].VirtualBase  = MESON_SM1_DRAM_HIGH_BASE;
  Map[2].Length       = MESON_SM1_DRAM_HIGH_SIZE;
  Map[2].Attributes   = ARM_MEMORY_REGION_ATTRIBUTE_WRITE_BACK;

  //
  // SoC MMIO space (0xF0000000..0x100000000).
  //
  Map[3].PhysicalBase = MESON_SM1_DRAM_TOP;
  Map[3].VirtualBase  = MESON_SM1_DRAM_TOP;
  Map[3].Length       = SIZE_4GB - MESON_SM1_DRAM_TOP;
  Map[3].Attributes   = ARM_MEMORY_REGION_ATTRIBUTE_DEVICE;

  // Map[4] is zero-initialized terminator.
  *VirtualMemoryMap = Map;
}
