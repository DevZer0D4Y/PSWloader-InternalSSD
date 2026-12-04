/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
 * ps5-readonly-policy.h - Stage 1 read-only diagnostic: the decisions, without UEFI calls.
 *
 * The UEFI glue (ps5-readonly-diag.h) asks these functions before it acts. Host test: firmware/test_ps5_readonly_policy.c.
 * The includer defines UINT8, UINT32, UINTN, BOOLEAN, TRUE and FALSE (the UEFI types, or the host test's own).
 * See docs/stage1-readonly-audit.md (gates 1 to 7).
 */
#ifndef PS5_READONLY_POLICY_H
#define PS5_READONLY_POLICY_H

/* UEFI variable attributes (UEFI spec, SetVariable). */
#define PS5_RO_VAR_NON_VOLATILE      0x00000001U
#define PS5_RO_VAR_HW_ERROR_RECORD   0x00000008U
#define PS5_RO_VAR_AUTH_WRITE        0x00000030U   /* AUTHENTICATED_WRITE_ACCESS | TIME_BASED_AUTHENTICATED_WRITE_ACCESS */
#define PS5_RO_VAR_APPEND_WRITE      0x00000040U

/* NVMe commands that may pass the filter. QueueType 0 = admin queue (NVME_ADMIN_QUEUE), 1 = I/O queue. */
#define PS5_RO_QUEUE_ADMIN           0x00U
#define PS5_RO_QUEUE_IO              0x01U
#define PS5_RO_ADMIN_GET_LOG_PAGE    0x02U
#define PS5_RO_ADMIN_IDENTIFY        0x06U
#define PS5_RO_ADMIN_GET_FEATURES    0x0AU
#define PS5_RO_IO_READ               0x02U
#define PS5_RO_IO_COMPARE            0x05U

/* Write-deny hooks go on every whole disk, USB disks included: the interface of the console's own SSD is not known, so
 * "behind USB" does not prove "not the console's storage". A logical partition writes through its parent disk and needs
 * no hook of its own. The one exception is made by the caller: the parent disk of the log volume is lifted only while
 * the log is written (Ps5RoTryUsbLog in ps5-readonly-diag.h). */
static inline BOOLEAN Ps5RoDenyDisk(BOOLEAN LogicalPartition)
{
  return (BOOLEAN)!LogicalPartition;
}

/* The log goes only to a volume behind USB that holds the test marker \PSW\pswloader-upl.bin, the stick prepared for the
 * console test. Any other volume, USB or not, is never written. */
static inline BOOLEAN Ps5RoLogTargetOk(BOOLEAN BehindUsb, BOOLEAN HasMarker)
{
  return (BOOLEAN)(BehindUsb && HasMarker);
}

/* NVMe pass-through of every controller: identification and reads only. Anything else, and any
 * queue type other than admin or I/O, is refused. */
static inline BOOLEAN Ps5RoNvmeAllowed(UINT8 Opcode, UINT8 QueueType)
{
  if (QueueType == PS5_RO_QUEUE_ADMIN) {
    return (BOOLEAN)(Opcode == PS5_RO_ADMIN_GET_LOG_PAGE || Opcode == PS5_RO_ADMIN_IDENTIFY ||
                     Opcode == PS5_RO_ADMIN_GET_FEATURES);
  }
  if (QueueType == PS5_RO_QUEUE_IO) {
    return (BOOLEAN)(Opcode == PS5_RO_IO_READ || Opcode == PS5_RO_IO_COMPARE);
  }
  return FALSE;
}

/* SetVariable: a write that could persist (non-volatile, append, hardware error record, authenticated) is refused, and so
 * is every delete (DataSize 0), because the variable's kind is not known here. Volatile writes pass. */
static inline BOOLEAN Ps5RoSetVariableAllowed(UINT32 Attributes, UINTN DataSize)
{
  if (DataSize == 0) {
    return FALSE;
  }
  if ((Attributes & (PS5_RO_VAR_NON_VOLATILE | PS5_RO_VAR_HW_ERROR_RECORD | PS5_RO_VAR_AUTH_WRITE |
                     PS5_RO_VAR_APPEND_WRITE)) != 0) {
    return FALSE;
  }
  return TRUE;
}

#endif /* PS5_READONLY_POLICY_H */
