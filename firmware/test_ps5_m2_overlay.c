/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
 * test_ps5_m2_overlay.c - host test of firmware/ps5-m2-overlay.h on synthetic disk images.
 *
 * The header is the code the firmware hooks into the internal M.2 BlockIo (build flag --m2-overlay). Here it is
 * compiled as plain C: PS5_M2_UEFI_BINDING is not defined, so the BlockIo hooks are left out and the tests call the
 * logic under them directly:
 *   - a nested GPT at LBA 65536 is accepted only when it is consistent (CRCs, LBAs, usable range, partitions);
 *   - the synthetic GPT that Windows sees (LBA 0..33 and N-33..N-1) is consistent by itself;
 *   - the GameOS head [0, 65536) and GameOS tail (LAST_LBA+1 .. N-34) read back as zeros, whatever is on the disk;
 *   - the write guard refuses every write that touches those areas, checked for every single LBA;
 *   - reads that never reach the device are routed as pure synthetic;
 *   - the fail-safe classifier reports a GameOS-looking disk whose nested table is missing.
 * No hardware, no EDK2, no network. The disk is generated here; the GameOS areas hold patterns that must never be
 * visible through a read.
 *
 *   build + run:  clang -std=c99 -Wall -Wextra -pedantic -I firmware -o test_ps5_m2_overlay firmware/test_ps5_m2_overlay.c
 *                 ./test_ps5_m2_overlay
 */
#include <stdio.h>
#include <string.h>
#include "ps5-m2-overlay.h"

/* Whole disk: 65536 GameOS head + 12289 nested + 34224 GameOS tail. The nested area must be larger than
 * PS5_M2_MIN_ALIGN_SECS, or Ps5M2BuildOverlay refuses the disk. */
#define N_TOTAL   112049ULL   /* 65536 + 12289 + 34224 */
#define LAST_LBA  77824ULL    /* nested backup header = N - 1 - 34224 */
#define NEST_FU   65600ULL    /* nested FirstUsableLBA */
#define NEST_LU   77791ULL    /* nested LastUsableLBA = LAST_LBA - 33 */

static int gFails, gChecks;
#define CHECK(cond) do { gChecks++; if (!(cond)) { gFails++; printf("FAIL line %d: %s\n", __LINE__, #cond); } } while (0)

static const UINT8 kGuidEsp[16]  = {0x28,0x73,0x2A,0xC1,0x1F,0xF8,0xD2,0x11,0xBA,0x4B,0x00,0xA0,0xC9,0x3E,0xC9,0x3B};
static const UINT8 kGuidData[16] = {0xA2,0xA0,0xD0,0xEB,0xE5,0xB9,0x33,0x44,0x87,0xC0,0x68,0xB6,0xB7,0x26,0x99,0xC7};
static const UINT8 kDiskGuid[16] = {0x5E,0x1A,0x2B,0x3C,0x4D,0x5E,0x6F,0x70,0x81,0x92,0xA3,0xB4,0xC5,0xD6,0xE7,0xF8};

/* The nested disk as GameOS left it: PMBR + primary header + entries (LBA 65536..65569), backup header and backup
 * entries (LAST_LBA-32 .. LAST_LBA). */
static UINT8 gNestHead[PS5_M2_HEAD_SECTORS][PS5_M2_SECTOR_SIZE];
static UINT8 gNestBackup[PS5_M2_SECTOR_SIZE];
static UINT8 gNestBackupEntries[PS5_M2_ENTRY_SECTORS][PS5_M2_SECTOR_SIZE];
static PS5_M2_OVERLAY ov;

static void hdr_recrc(UINT8 *s) {
  Ps5M2W32(s + 16, 0U);
  Ps5M2W32(s + 16, Ps5M2Crc32(s, 92U));
}

static void put_part(UINT32 Idx, const UINT8 *Type, UINT64 First, UINT64 Last) {
  UINT8 *E = &gNestHead[2][0] + (UINTN)Idx * 128U;
  memset(E, 0, 128);
  memcpy(E, Type, 16);
  memset(E + 16, (int)(0x10 + Idx), 16);   /* unique GUID, any non-zero value */
  Ps5M2W64(E + 32, First);
  Ps5M2W64(E + 40, Last);
}

static void refresh_crcs(void) {
  UINT32 Crc = Ps5M2Crc32(&gNestHead[2][0], PS5_M2_ENTRY_SECTORS * PS5_M2_SECTOR_SIZE);
  Ps5M2FormatGptHeader(gNestHead[1], 65537ULL, LAST_LBA, NEST_FU, NEST_LU, kDiskGuid, 65538ULL, Crc);
  Ps5M2FormatGptHeader(gNestBackup, LAST_LBA, 65537ULL, NEST_FU, NEST_LU, kDiskGuid, LAST_LBA - 32ULL, Crc);
  memcpy(gNestBackupEntries, gNestHead[2], sizeof gNestBackupEntries);
}

static void model_init(void) {
  memset(gNestHead, 0, sizeof gNestHead);
  memset(gNestBackup, 0, sizeof gNestBackup);
  Ps5M2FormatPmbr(gNestHead[0], 65537U, LAST_LBA - 65536ULL);
  put_part(0, kGuidEsp, 65600ULL, 66623ULL);
  put_part(1, kGuidData, 66624ULL, 68671ULL);
  put_part(2, kGuidData, 68672ULL, 68999ULL);
  refresh_crcs();
}

/* The raw disk: what a ReadBlocks of the real device would return, sector by sector. */
static void dev_sector(UINT64 Lba, UINT8 *S) {
  if (Lba < PS5_M2_SONY_HEAD)
    memset(S, 0x5C, PS5_M2_SECTOR_SIZE);                                   /* GameOS head: non-zero junk */
  else if (Lba < PS5_M2_SONY_HEAD + PS5_M2_HEAD_SECTORS)
    memcpy(S, gNestHead[Lba - PS5_M2_SONY_HEAD], PS5_M2_SECTOR_SIZE);     /* nested PMBR, header, entries */
  else if (Lba < LAST_LBA - 32ULL)
    memset(S, 0x77, PS5_M2_SECTOR_SIZE);                                   /* partition data */
  else if (Lba < LAST_LBA)
    memcpy(S, gNestBackupEntries[Lba - (LAST_LBA - 32ULL)], PS5_M2_SECTOR_SIZE);
  else if (Lba == LAST_LBA)
    memcpy(S, gNestBackup, PS5_M2_SECTOR_SIZE);
  else
    memset(S, 0x3E, PS5_M2_SECTOR_SIZE);                                   /* GameOS tail */
}

static void dev_read(UINT64 Lba, UINTN Count, UINT8 *Buf) {
  for (UINTN I = 0; I < Count; I++) dev_sector(Lba + I, Buf + I * PS5_M2_SECTOR_SIZE);
}

static int is_zero(const UINT8 *P, UINTN N) {
  for (UINTN I = 0; I < N; I++) if (P[I]) return 0;
  return 1;
}

/* ---- negative cases: each corrupts the nested table and must be refused by Ps5M2BuildOverlay ---- */
static void c_primary_crc(void)      { gNestHead[1][16] ^= 1; }
static void c_entry_byte(void)       { gNestHead[2][100] ^= 1; }           /* entries CRC no longer matches */
static void c_backup_crc(void)       { gNestBackup[20] ^= 1; }
static void c_no_partitions(void)    { memset(&gNestHead[2][0], 0, PS5_M2_ENTRY_SECTORS * PS5_M2_SECTOR_SIZE); refresh_crcs(); }
static void c_part_before_usable(void) { put_part(0, kGuidEsp, 65560ULL, 66623ULL); refresh_crcs(); }
static void c_part_after_usable(void)  { put_part(2, kGuidData, 68672ULL, LAST_LBA - 20ULL); refresh_crcs(); }
static void c_pmbr_not_protective(void) { gNestHead[0][446 + 4] = 0x83; }
static void c_primary_altlba(void)   { Ps5M2W64(gNestHead[1] + 32, 12345ULL); hdr_recrc(gNestHead[1]); }
static void c_backup_altlba(void)    { Ps5M2W64(gNestBackup + 32, 65538ULL); hdr_recrc(gNestBackup); }

static void expect_refused(const char *What, void (*Corrupt)(void)) {
  model_init();
  Corrupt();
  gChecks++;
  if (Ps5M2BuildOverlay(N_TOTAL, &gNestHead[0][0], gNestBackup, &ov)) {
    gFails++;
    printf("FAIL: %s was accepted\n", What);
  }
}

int main(void) {
  static UINT8 raw[64 * PS5_M2_SECTOR_SIZE], got[64 * PS5_M2_SECTOR_SIZE];
  UINTN K;

  /* 1. the consistent nested table is accepted and summarised correctly */
  model_init();
  CHECK(Ps5M2BuildOverlay(N_TOTAL, &gNestHead[0][0], gNestBackup, &ov));
  CHECK(ov.Valid && ov.PartitionCount == 3);
  CHECK(ov.FirstUsable == 65600ULL && ov.LastUsable == 68999ULL && ov.NestedLastLba == LAST_LBA);

  /* 2. the synthetic GPT that Windows sees is consistent by itself */
  CHECK(ov.Head[0][510] == 0x55 && ov.Head[0][511] == 0xAA && ov.Head[0][446 + 4] == 0xEE);
  CHECK(Ps5M2R32(ov.Head[0] + 446 + 8) == 1U);                          /* protective entry starts at LBA 1 */
  CHECK(Ps5M2ValidateGptHeader(ov.Head[1], 1ULL, N_TOTAL - 1ULL));      /* primary header at LBA 1 */
  CHECK(Ps5M2ValidateGptHeader(ov.Tail[32], N_TOTAL - 1ULL, 1ULL));     /* backup header at N-1 */
  CHECK(Ps5M2R32(ov.Head[1] + 88) == Ps5M2Crc32(&ov.Head[2][0], PS5_M2_ENTRY_SECTORS * PS5_M2_SECTOR_SIZE));
  CHECK(Ps5M2R64(ov.Head[1] + 40) == 65600ULL && Ps5M2R64(ov.Head[1] + 48) == 68999ULL);
  CHECK(Ps5M2R64(ov.Tail[32] + 72) == N_TOTAL - 33ULL);                 /* backup entries start at N-33 */
  CHECK(memcmp(ov.Tail[0], ov.Head[2], PS5_M2_SECTOR_SIZE) == 0);
  CHECK(memcmp(ov.Tail[31], ov.Head[33], PS5_M2_SECTOR_SIZE) == 0);

  /* 3. reads of the GameOS head: LBA 0..33 come from the synthetic table, 34..65535 are zero */
  dev_read(0, 64, raw);
  memcpy(got, raw, sizeof got);
  Ps5M2ApplyReadOverlay(&ov, 0, 64, got);
  for (K = 0; K < 34; K++) CHECK(memcmp(got + K * PS5_M2_SECTOR_SIZE, ov.Head[K], PS5_M2_SECTOR_SIZE) == 0);
  for (K = 34; K < 64; K++) CHECK(is_zero(got + K * PS5_M2_SECTOR_SIZE, PS5_M2_SECTOR_SIZE));

  /* 4. a read that runs from GameOS head into the nested area: head sectors zeroed, nested sectors untouched */
  dev_read(65520, 64, raw);
  memcpy(got, raw, sizeof got);
  Ps5M2ApplyReadOverlay(&ov, 65520, 64, got);
  for (K = 0; K < 16; K++) CHECK(is_zero(got + K * PS5_M2_SECTOR_SIZE, PS5_M2_SECTOR_SIZE));
  CHECK(memcmp(got + 16 * PS5_M2_SECTOR_SIZE, raw + 16 * PS5_M2_SECTOR_SIZE, 48 * PS5_M2_SECTOR_SIZE) == 0);

  /* 5. the GameOS tail (LAST_LBA+1 .. N-34) reads as zeros; the nested backup header and entries pass through */
  dev_read(LAST_LBA - 12ULL, 40, raw);
  memcpy(got, raw, sizeof got);
  Ps5M2ApplyReadOverlay(&ov, LAST_LBA - 12ULL, 40, got);
  CHECK(memcmp(got, raw, 13 * PS5_M2_SECTOR_SIZE) == 0);                /* LAST_LBA-12 .. LAST_LBA */
  for (K = 13; K < 40; K++) CHECK(is_zero(got + K * PS5_M2_SECTOR_SIZE, PS5_M2_SECTOR_SIZE));

  /* 6. the last 33 sectors of the disk are the synthetic backup table; the sectors before them are zero */
  dev_read(N_TOTAL - 40, 40, raw);
  memcpy(got, raw, sizeof got);
  Ps5M2ApplyReadOverlay(&ov, N_TOTAL - 40, 40, got);
  for (K = 0; K < 7; K++) CHECK(is_zero(got + K * PS5_M2_SECTOR_SIZE, PS5_M2_SECTOR_SIZE));   /* N-40 .. N-34 */
  for (K = 7; K < 40; K++) CHECK(memcmp(got + K * PS5_M2_SECTOR_SIZE, ov.Tail[K - 7], PS5_M2_SECTOR_SIZE) == 0);

  /* 7. write guard: exhaustive over every LBA with a one-sector write */
  {
    UINT64 L;
    for (L = 0; L < PS5_M2_SONY_HEAD; L++) CHECK(!Ps5M2CheckWriteAllowed(&ov, L, 1));
    for (L = PS5_M2_SONY_HEAD; L <= LAST_LBA; L++) CHECK(Ps5M2CheckWriteAllowed(&ov, L, 1));
    for (L = LAST_LBA + 1; L < N_TOTAL; L++) CHECK(!Ps5M2CheckWriteAllowed(&ov, L, 1));
  }
  /* 8. write guard: multi-sector writes at the edges, zero count, wrap-around, no overlay */
  CHECK(!Ps5M2CheckWriteAllowed(&ov, 33, 2));                           /* 33..34 touches GameOS */
  CHECK(!Ps5M2CheckWriteAllowed(&ov, 65535, 2));
  CHECK(Ps5M2CheckWriteAllowed(&ov, 65536, 1));                         /* first nested sector */
  CHECK(Ps5M2CheckWriteAllowed(&ov, 65570, 100));
  CHECK(!Ps5M2CheckWriteAllowed(&ov, LAST_LBA, 2));                     /* runs into the GameOS tail */
  CHECK(!Ps5M2CheckWriteAllowed(&ov, 65536, 0));
  CHECK(!Ps5M2CheckWriteAllowed(&ov, 0xFFFFFFFFFFFFFFFEULL, 5));        /* LBA + count wraps */
  CHECK(!Ps5M2CheckWriteAllowed(&ov, 65536, (UINTN)(N_TOTAL - 65536ULL))); /* spans the whole disk */
  {
    PS5_M2_OVERLAY none;
    memset(&none, 0, sizeof none);
    CHECK(!Ps5M2CheckWriteAllowed(&none, 65536, 1));                    /* no valid overlay: nothing is allowed */
  }

  /* 9. pure-synthetic routing: reads that need no device access */
  CHECK(Ps5M2OverlayIsPureSynthetic(&ov, 0, 34));
  CHECK(Ps5M2OverlayIsPureSynthetic(&ov, 34, 65502));                   /* ends exactly at 65535 */
  CHECK(!Ps5M2OverlayIsPureSynthetic(&ov, 65500, 100));                 /* crosses into the nested area */
  CHECK(Ps5M2OverlayIsPureSynthetic(&ov, LAST_LBA + 1, 8));
  CHECK(!Ps5M2OverlayIsPureSynthetic(&ov, LAST_LBA, 2));
  CHECK(Ps5M2OverlayIsPureSynthetic(&ov, N_TOTAL - 1, 1));
  CHECK(!Ps5M2OverlayIsPureSynthetic(&ov, N_TOTAL - 1, 2));             /* past the end of the disk */

  /* 10. corrupted nested tables are refused (the overlay must not be installed) */
  expect_refused("primary header CRC", c_primary_crc);
  expect_refused("entry array changed without a new CRC", c_entry_byte);
  expect_refused("backup header CRC", c_backup_crc);
  expect_refused("table without partitions", c_no_partitions);
  expect_refused("partition starting before FirstUsable", c_part_before_usable);
  expect_refused("partition ending after LastUsable", c_part_after_usable);
  expect_refused("PMBR without protective type EE", c_pmbr_not_protective);
  expect_refused("primary header with wrong AlternateLBA", c_primary_altlba);
  expect_refused("backup header with wrong AlternateLBA", c_backup_altlba);
  gChecks++;
  model_init();
  if (Ps5M2BuildOverlay(65536ULL + 34224ULL + 8192ULL, &gNestHead[0][0], gNestBackup, &ov)) {
    gFails++;
    printf("FAIL: disk too small for the GameOS areas was accepted\n");
  }

  /* 11. fail-safe classifier: a GameOS-looking head with no usable nested table */
  {
    static UINT8 Junk[PS5_M2_SECTOR_SIZE], Zero[PS5_M2_SECTOR_SIZE], Mbr[PS5_M2_SECTOR_SIZE], Nest[PS5_M2_HEAD_SECTORS * PS5_M2_SECTOR_SIZE];
    memset(Junk, 0x5C, sizeof Junk);
    memset(Zero, 0, sizeof Zero);
    memset(Mbr, 0, sizeof Mbr);
    Mbr[510] = 0x55; Mbr[511] = 0xAA;
    memset(Nest, 0, sizeof Nest);
    CHECK(!Ps5M2ShouldFailSafeProtect(Zero, Zero));                     /* blank disk */
    CHECK(!Ps5M2ShouldFailSafeProtect(Mbr, Zero));                      /* ordinary MBR */
    CHECK(Ps5M2ShouldFailSafeProtect(Junk, Zero));                      /* GameOS junk, no MBR */
    memcpy(Nest + PS5_M2_SECTOR_SIZE, "EFI PART", 8);
    CHECK(Ps5M2ShouldFailSafeProtect(Zero, Nest));                      /* nested GPT signature present */
    memset(Nest, 0, sizeof Nest);
    Nest[446 + 4] = 0xEE; Nest[510] = 0x55; Nest[511] = 0xAA;
    CHECK(Ps5M2ShouldFailSafeProtect(Zero, Nest));                      /* nested protective MBR present */
  }

  /* 12. Ps5M2PlanDisk: the class of each disk. OVERLAY and WRITE_DENY must never come out as PASSTHROUGH, and an
   * invalid table must never leave a valid overlay behind. */
  {
    static UINT8 Head0[PS5_M2_HEAD_SECTORS * PS5_M2_SECTOR_SIZE], Head1[PS5_M2_HEAD_SECTORS * PS5_M2_SECTOR_SIZE];
    static UINT8 Lba0z[PS5_M2_SECTOR_SIZE], Lba0j[PS5_M2_SECTOR_SIZE], Lba0m[PS5_M2_SECTOR_SIZE], Lba0p[PS5_M2_SECTOR_SIZE];
    static UINT8 Hdr0[PS5_M2_SECTOR_SIZE];
    PS5_M2_OVERLAY Out;
    enum ps5_m2_plan P;
    memset(Head0, 0, sizeof Head0); memset(Head1, 0, sizeof Head1); memset(Hdr0, 0, sizeof Hdr0);
    memset(Lba0z, 0, sizeof Lba0z); memset(Lba0j, 0x5C, sizeof Lba0j);
    memset(Lba0m, 0, sizeof Lba0m); Lba0m[510] = 0x55; Lba0m[511] = 0xAA;
    Lba0m[446 + 4] = 0x07; Ps5M2W32(Lba0m + 446 + 8, 2048U); Ps5M2W32(Lba0m + 446 + 12, 1000000U);
    memcpy(Lba0p, Lba0m, sizeof Lba0p); Lba0p[446 + 4] = 0xEE;   /* protective MBR of a GPT disk */

    /* a) blank disk, no GameOS evidence */
    P = Ps5M2PlanDisk(N_TOTAL, Lba0z, Head0, Hdr0, &Out);
    CHECK(P == PS5_M2_PLAN_PASSTHROUGH && !Out.Valid);
    /* b) valid nested GPT: overlay, whatever LBA 0 holds */
    model_init();
    P = Ps5M2PlanDisk(N_TOTAL, Lba0z, &gNestHead[0][0], gNestBackup, &Out);
    CHECK(P == PS5_M2_PLAN_OVERLAY && Out.Valid && Out.PartitionCount == 3);
    P = Ps5M2PlanDisk(N_TOTAL, Lba0j, &gNestHead[0][0], gNestBackup, &Out);
    CHECK(P == PS5_M2_PLAN_OVERLAY && Out.Valid);
    /* c) primary header damaged, nested PMBR and "EFI PART" still there: write-deny, no overlay */
    model_init(); c_primary_crc();
    P = Ps5M2PlanDisk(N_TOTAL, Lba0z, &gNestHead[0][0], gNestBackup, &Out);
    CHECK(P == PS5_M2_PLAN_WRITE_DENY && !Out.Valid);
    /* d) nested table without partitions: write-deny */
    model_init(); c_no_partitions();
    P = Ps5M2PlanDisk(N_TOTAL, Lba0z, &gNestHead[0][0], gNestBackup, &Out);
    CHECK(P == PS5_M2_PLAN_WRITE_DENY && !Out.Valid);
    /* e) LBA 0 holds GameOS-looking bytes without an MBR, nested area blank: write-deny */
    P = Ps5M2PlanDisk(N_TOTAL, Lba0j, Head0, Hdr0, &Out);
    CHECK(P == PS5_M2_PLAN_WRITE_DENY && !Out.Valid);
    /* f) ordinary MBR disk: passthrough (Windows-formatted, not GameOS) */
    P = Ps5M2PlanDisk(N_TOTAL, Lba0m, Head0, Hdr0, &Out);
    CHECK(P == PS5_M2_PLAN_PASSTHROUGH && !Out.Valid);
    /* g) GPT disk with a protective MBR and nothing else: passthrough */
    P = Ps5M2PlanDisk(N_TOTAL, Lba0p, Head0, Hdr0, &Out);
    CHECK(P == PS5_M2_PLAN_PASSTHROUGH && !Out.Valid);
    /* h) only the nested "EFI PART" signature survives: write-deny */
    memcpy(Head1 + PS5_M2_SECTOR_SIZE, "EFI PART", 8);
    P = Ps5M2PlanDisk(N_TOTAL, Lba0z, Head1, Hdr0, &Out);
    CHECK(P == PS5_M2_PLAN_WRITE_DENY && !Out.Valid);
    /* i) a disk too small for the GameOS areas, nested PMBR present: write-deny, not overlay */
    model_init();
    P = Ps5M2PlanDisk(65536ULL + 34224ULL + 8192ULL, Lba0z, &gNestHead[0][0], gNestBackup, &Out);
    CHECK(P == PS5_M2_PLAN_WRITE_DENY && !Out.Valid);
  }

  printf("test_ps5_m2_overlay: %d checks, %d failed\n", gChecks, gFails);
  return gFails ? 1 : 0;
}
