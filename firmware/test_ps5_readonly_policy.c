/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
 * test_ps5_readonly_policy.c - host test of firmware/ps5-readonly-policy.h (Stage 1 read-only diagnostic decisions).
 * Build and run: clang -std=c99 -Wall -Wextra -pedantic -I firmware -o t firmware/test_ps5_readonly_policy.c && ./t
 */
#include <stdint.h>
#include <stdio.h>
#include <stddef.h>

typedef uint8_t  UINT8;
typedef uint32_t UINT32;
typedef size_t   UINTN;
typedef unsigned char BOOLEAN;
#define TRUE  1
#define FALSE 0

#include "ps5-readonly-policy.h"

static int checks = 0;
static int fails = 0;

#define CHECK(cond, what) do { checks++; if (!(cond)) { fails++; printf("FAIL: %s (line %d)\n", (what), __LINE__); } } while (0)

int main(void)
{
  /* Write-deny: every whole disk, USB included; partitions write through their parent disk. */
  CHECK(Ps5RoDenyDisk(FALSE) == TRUE,  "whole disk is denied (internal or USB)");
  CHECK(Ps5RoDenyDisk(TRUE) == FALSE,  "partition is not hooked (its parent disk is)");

  /* Log target: a USB volume with the test marker, nothing else. */
  CHECK(Ps5RoLogTargetOk(TRUE, TRUE) == TRUE,    "USB volume with the marker takes the log");
  CHECK(Ps5RoLogTargetOk(TRUE, FALSE) == FALSE,  "USB volume without the marker is not written");
  CHECK(Ps5RoLogTargetOk(FALSE, TRUE) == FALSE,  "non-USB volume with the marker is not written");
  CHECK(Ps5RoLogTargetOk(FALSE, FALSE) == FALSE, "non-USB volume without the marker is not written");

  /* NVMe admin queue: identification and reads only. */
  CHECK(Ps5RoNvmeAllowed(0x06, 0) == TRUE,  "admin Identify allowed");
  CHECK(Ps5RoNvmeAllowed(0x02, 0) == TRUE,  "admin Get Log Page allowed");
  CHECK(Ps5RoNvmeAllowed(0x0A, 0) == TRUE,  "admin Get Features allowed");
  {
    static const UINT8 AdminDenied[] = { 0x00, 0x01, 0x04, 0x05, 0x08, 0x09, 0x0C, 0x0D, 0x10, 0x11, 0x14,
                                         0x15, 0x18, 0x1C, 0x1D, 0x7C, 0x80, 0x84 };
    UINTN I;
    for (I = 0; I < sizeof(AdminDenied); I++) {
      CHECK(Ps5RoNvmeAllowed(AdminDenied[I], 0) == FALSE, "admin command outside the read list is refused");
    }
  }
  /* NVMe I/O queue: reads and compare only. */
  CHECK(Ps5RoNvmeAllowed(0x02, 1) == TRUE,  "I/O Read allowed");
  CHECK(Ps5RoNvmeAllowed(0x05, 1) == TRUE,  "I/O Compare allowed");
  {
    static const UINT8 IoDenied[] = { 0x00, 0x01, 0x04, 0x06, 0x08, 0x09, 0x0C, 0x0D, 0x0E, 0x11, 0x15 };
    UINTN I;
    for (I = 0; I < sizeof(IoDenied); I++) {
      CHECK(Ps5RoNvmeAllowed(IoDenied[I], 1) == FALSE, "I/O command outside the read list is refused");
    }
  }
  CHECK(Ps5RoNvmeAllowed(0x01, 1) == FALSE, "I/O Write (the raw write path) is refused");
  CHECK(Ps5RoNvmeAllowed(0x06, 1) == FALSE, "Identify is an admin command only");
  CHECK(Ps5RoNvmeAllowed(0x02, 2) == FALSE, "unknown queue type is refused");
  CHECK(Ps5RoNvmeAllowed(0x02, 0xFF) == FALSE, "queue type 0xFF is refused");

  /* SetVariable: volatile writes pass; anything that can persist, and every delete, is refused. */
  CHECK(Ps5RoSetVariableAllowed(0x00000006U, 4) == TRUE,  "volatile BS|RT write passes");
  CHECK(Ps5RoSetVariableAllowed(0x00000007U, 4) == FALSE, "non-volatile write is refused");
  CHECK(Ps5RoSetVariableAllowed(0x00000001U, 1) == FALSE, "non-volatile only is refused");
  CHECK(Ps5RoSetVariableAllowed(0x00000006U, 0) == FALSE, "delete (size 0) is refused");
  CHECK(Ps5RoSetVariableAllowed(0x00000007U, 0) == FALSE, "non-volatile delete is refused");
  CHECK(Ps5RoSetVariableAllowed(0x00000008U | 0x6U, 4) == FALSE, "hardware error record is refused");
  CHECK(Ps5RoSetVariableAllowed(0x00000010U | 0x6U, 4) == FALSE, "authenticated write is refused");
  CHECK(Ps5RoSetVariableAllowed(0x00000020U | 0x6U, 4) == FALSE, "time-based authenticated write is refused");
  CHECK(Ps5RoSetVariableAllowed(0x00000040U | 0x6U, 4) == FALSE, "append write is refused");

  printf("ps5-readonly-policy: %d checks, %d failed\n", checks, fails);
  return fails ? 1 : 0;
}
