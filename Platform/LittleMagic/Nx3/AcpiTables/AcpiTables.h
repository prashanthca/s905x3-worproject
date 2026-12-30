/** @file
  Common definitions for Little Magic NX3 (Amlogic S905X3 / SM1) ACPI tables.

  Addresses and GSIVs verified against nx3_dump/live_dt.dts.

  Copyright (c) 2026, Gus Bourg. All rights reserved.<BR>
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#ifndef NX3_ACPI_TABLES_H_
#define NX3_ACPI_TABLES_H_

#include <IndustryStandard/Acpi.h>

#define NX3_ACPI_OEM_ID               { 'L', 'T', 'L', 'M', 'G', 'C' }
#define NX3_ACPI_OEM_TABLE_ID         SIGNATURE_64 ('N', 'X', '3', 'A', 'C', 'P', 'I', ' ')
#define NX3_ACPI_OEM_REVISION         0x00000001
#define NX3_ACPI_CREATOR_ID           SIGNATURE_32 ('E', 'D', 'K', '2')
#define NX3_ACPI_CREATOR_REVISION     0x00000001

#define NX3_ACPI_HEADER(Signature, Type, Revision) { \
  Signature,                                         \
  sizeof (Type),                                     \
  Revision,                                          \
  0,                                                 \
  NX3_ACPI_OEM_ID,                                   \
  NX3_ACPI_OEM_TABLE_ID,                             \
  NX3_ACPI_OEM_REVISION,                             \
  NX3_ACPI_CREATOR_ID,                               \
  NX3_ACPI_CREATOR_REVISION                          \
}

//
// GIC-400 (GICv2) including virtualization extensions (GICH/GICV + PPI 9),
// required by Windows 11 ARM64 when booting at EL2 (Hyper-V / VBS).
//
#define NX3_GIC_DISTRIBUTOR_BASE      0xFFC01000ULL
#define NX3_GIC_CPU_INTERFACE_BASE    0xFFC02000ULL
#define NX3_GIC_HYPERVISOR_BASE       0xFFC04000ULL
#define NX3_GIC_VIRTUAL_BASE          0xFFC06000ULL
#define NX3_GIC_MAINTENANCE_GSIV      25U

#define NX3_TIMER_SECURE_GSIV         29U
#define NX3_TIMER_NON_SECURE_GSIV     30U
#define NX3_TIMER_VIRTUAL_GSIV        27U
#define NX3_TIMER_HYPERVISOR_GSIV     26U

#define NX3_XHCI_BASE                 0xFF500000U
#define NX3_XHCI_SIZE                 0x00100000U
#define NX3_XHCI_GSIV                 62U

#define NX3_UART_AO_BASE              0xFF803000U
#define NX3_UART_AO_GSIV              225U

#endif
