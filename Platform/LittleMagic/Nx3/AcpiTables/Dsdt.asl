/** @file
  Minimal safe DSDT for Little Magic NX3 (Amlogic S905X3 / SM1).

  Only peripherals already powered & clocked by firmware are exposed with
  _STA = 0x0F (touching an unclocked Amlogic MMIO block stalls the AXI bus).

  Currently enabled:
    PKG0/CL00/CPU0..3  4x Cortex-A55 (MPIDRs 0x000..0x003)
    XHC0               DWC3 xHCI @ 0xFF500000 (GSIV 62, USB2+USB3, BOT-safe)
    UAR0               AO UART @ 0xFF803000 (GSIV 225, PRP0001)

  Copyright (c) 2026, Gus Bourg. All rights reserved.<BR>
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

DefinitionBlock ("Dsdt.aml", "DSDT", 2, "LTLMGC", "NX3ACPI ", 1)
{
  Scope (\_SB)
  {
    Device (PKG0)
    {
      Name (_HID, "ACPI0010")
      Name (_UID, Zero)

      Device (CL00)
      {
        Name (_HID, "ACPI0010")
        Name (_UID, Zero)

        Device (CPU0)
        {
          Name (_HID, "ACPI0007")
          Name (_UID, Zero)
        }

        Device (CPU1)
        {
          Name (_HID, "ACPI0007")
          Name (_UID, One)
        }

        Device (CPU2)
        {
          Name (_HID, "ACPI0007")
          Name (_UID, 2)
        }

        Device (CPU3)
        {
          Name (_HID, "ACPI0007")
          Name (_UID, 3)
        }
      }
    }

    //
    // Synopsys DWC3 xHCI controller (powered & initialized by MesonUsbDxe).
    // Windows inbox usbxhci.sys binds directly to PNP0D10.
    // Note: G12/SM1 xHCI bulk streams (UAS) are known flaky; use BOT drives
    // or USB 2.0 until verified under Windows.
    //
    Device (XHC0)
    {
      Name (_HID, "PNP0D10")
      Name (_UID, Zero)
      Name (_CCA, Zero)
      Name (_STA, 0x0F)
      Name (_CRS, ResourceTemplate ()
      {
        Memory32Fixed (ReadWrite, 0xFF500000, 0x00100000)
        Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive)
        {
          62
        }
      })
      Name (_DSD, Package ()
      {
        ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
        Package ()
        {
          Package (2) { "xhci-broken-streams-quirk", One },
        }
      })
    }

    //
    // AO UART @ 0xFF803000 (SPI 0xC1 = GSIV 225, edge).
    //
    Device (UAR0)
    {
      Name (_HID, "PRP0001")
      Name (_UID, Zero)
      Name (_CCA, Zero)
      Name (_STA, 0x0F)
      Name (_CRS, ResourceTemplate ()
      {
        Memory32Fixed (ReadWrite, 0xFF803000, 0x00001000)
        Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive)
        {
          225
        }
      })
      Name (_DSD, Package ()
      {
        ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
        Package ()
        {
          Package (2) { "compatible", Package (1) { "amlogic,meson-gx-uart" } },
          Package (2) { "clock-frequency", 24000000 },
        }
      })
    }

    //
    // Amlogic sd_emmc_c (eMMC BJTD4R @ 0xFFE07000, SPI 0xBF = GSIV 223).
    // Vendor U-Boot boots from eMMC and leaves the controller gated/clocked.
    // Binds drivers/mesonmmc (ACPI\AML0001, read-only safety mode).
    //
    Device (MMC0)
    {
      Name (_HID, "AML0001")
      Name (_UID, Zero)
      Name (_CCA, Zero)
      Name (_STA, 0x0F)
      Name (_CRS, ResourceTemplate ()
      {
        Memory32Fixed (ReadWrite, 0xFFE07000, 0x00001000)
        Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive)
        {
          223
        }
      })
    }

    //
    // Arm Mali-G31 MP2 (Bifrost JM, id 0x7093 @ 0xFFE40000).
    // Clocked (666.67 MHz fclk_div3) and out of reset via MesonGpuDxe.
    // SPIs: job 0xA2 (194), mmu 0xA1 (193), gpu 0xA0 (192).
    // Binds drivers/g31probe (ACPI\AML7093) first, then maliwddm.
    //
    Device (GPU0)
    {
      Name (_HID, "AML7093")
      Name (_UID, Zero)
      Name (_CCA, Zero)
      Name (_STA, 0x0F)
      Name (_CRS, ResourceTemplate ()
      {
        Memory32Fixed (ReadWrite, 0xFFE40000, 0x00040000)
        Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive)
        {
          194,
          193,
          192
        }
      })
      Name (_DSD, Package ()
      {
        ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
        Package ()
        {
          Package (2) { "clock-frequency", 666666656 },
        }
      })
    }
  }
}
