/** @file
  Little Magic NX3 minimal PrePi platform initialization (UEFI Shell bring-up).

  No SPI NOR flash exists on NX3, so EFI variables use emulated storage
  (PcdEmuVariableNvModeEnable = TRUE) for this stage.

  Copyright (c) 2026, Gus Bourg. All rights reserved.<BR>
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <PiPei.h>
#include <Guid/FdtHob.h>
#include <Library/DebugLib.h>
#include <Library/FdtLib.h>
#include <Library/HobLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/PcdLib.h>

EFI_STATUS
EFIAPI
PlatformPeim (
  VOID
  )
{
  VOID    *Source;
  VOID    *Destination;
  UINTN   Pages;
  UINTN   Size;
  UINT64  *FdtHobData;

  Source = (VOID *)(UINTN)PcdGet64 (PcdDeviceTreeInitialBaseAddress);
  if ((Source != NULL) && (FdtCheckHeader (Source) == 0)) {
    Size        = FdtTotalSize (Source) + PcdGet32 (PcdDeviceTreeAllocationPadding);
    Pages       = EFI_SIZE_TO_PAGES (Size);
    Destination = AllocatePages (Pages);
    if ((Destination != NULL) &&
        (FdtOpenInto (Source, Destination, EFI_PAGES_TO_SIZE (Pages)) == 0))
    {
      FdtHobData = BuildGuidHob (&gFdtHobGuid, sizeof (*FdtHobData));
      if (FdtHobData != NULL) {
        *FdtHobData = (UINTN)Destination;
      }
    }
  } else {
    DEBUG ((DEBUG_INFO, "NX3: no embedded FDT at %p (Shell-only mode)\n", Source));
  }

  BuildFvHob (PcdGet64 (PcdFvBaseAddress), PcdGet32 (PcdFvSize));
  return EFI_SUCCESS;
}
