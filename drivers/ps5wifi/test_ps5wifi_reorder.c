/* test_ps5wifi_reorder.c v1.0 - host test of the ps5wifi receive reorder window (v1.0.25). run-reorder-tests.sh cuts the
   reorder functions, the window struct and the housekeeping block out of ps5wifi.c into gen.h, so the driver code itself is tested:
   in order + sequence wrap, 25 % late frames, repeats, lost frames with and without Block Ack Request, wrong first number, jump
   forward, frames not kept, reset and DELBA with held frames. Checks delivery order, completeness and that no buffer is lost. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef unsigned char UCHAR, BOOLEAN; typedef unsigned short USHORT; typedef unsigned int ULONG; typedef int LONG; typedef unsigned long long ULONGLONG;
typedef void VOID; typedef struct { int x; } DOT11_EXTSTA_RECV_CONTEXT;
#define TRUE 1
#define FALSE 0
#define RtlZeroMemory(p,n) memset((p),0,(n))
#define RtlCopyMemory(d,s,n) memcpy((d),(s),(n))
#define RX_BUF_STRIDE 4096u
#define RX_RING_SIZE 512u
#define REORD_WIN 64u
#define RXF_POOL (RX_RING_SIZE + 8u * REORD_WIN)
#define REORD_FLUSH_100NS 1000000ull
#define REORD_NOFRAME 0xFFFFu
#define RXF_END 0xFFFFu
static LONG InterlockedExchange(volatile LONG *p, LONG v) { LONG o = *p; *p = v; return o; }
#include "gen.h"
static int seq_of[RXF_POOL]; static int out[2000000]; static int nout; static int fails;
static int nsubout;   /* v1.0.29: subframes delivered after the first of a chain */
static void rxf_deliver(PWIFI_ADAPTER a, USHORT idx, DOT11_EXTSTA_RECV_CONTEXT *r) { (void)r; int first = 1;
    while (idx != RXF_END) {
        if (idx >= RXF_POOL || seq_of[idx] < 0) { printf("FAIL deliver bad idx %u\n", idx); fails++; return; }
        USHORT n = a->rxf_next[idx]; a->rxf_next[idx] = RXF_END;
        if (first) out[nout++] = seq_of[idx]; else nsubout++;
        first = 0; seq_of[idx] = -1; a->rxf_free[a->rxf_free_n++] = idx; idx = n; } }
static WIFI_ADAPTER A;
static void init(void) { memset(&A, 0, sizeof(A)); for (ULONG i = 0; i < RXF_POOL; i++) { A.rxf_free[A.rxf_free_n++] = (USHORT)i; A.rxf_next[i] = RXF_END; seq_of[i] = -1; } nout = 0; }
static void check_inv(const char *w) {
    for (int t = 0; t < 8; t++) { if (!A.reord[t].active) continue; unsigned n = 0, real = 0;
        for (ULONG i = 0; i < A.reord[t].win; i++) { USHORT s = A.reord[t].slot[i]; if (s) { n++; if (s != REORD_NOFRAME) real++; } }
        if (n != A.reord[t].held || A.reord[t].head >= A.reord[t].win || A.reord[t].start > 0xFFF) { printf("FAIL inv %s tid %d held %u n %u head %u\n", w, t, A.reord[t].held, n, A.reord[t].head); fails++; }
        if (A.rxf_free_n + real != RXF_POOL) { printf("FAIL pool %s free %u real %u\n", w, A.rxf_free_n, real); fails++; } } }
/* feed absolute sequence number (unwrapped) n; returns 1 if taken */
static int feed(int n, ULONGLONG now) { DOT11_EXTSTA_RECV_CONTEXT r; if (!A.rxf_free_n) { printf("FAIL no buf\n"); fails++; return 0; }
    USHORT idx = A.rxf_free[--A.rxf_free_n]; seq_of[idx] = n;
    if (!reord_input(&A, 0, (USHORT)(n & 0xFFF), idx, now, &r)) { seq_of[idx] = -1; A.rxf_free[A.rxf_free_n++] = idx; return 0; } return 1; }
static void expect_sorted(const char *w, int first, int last, int allow_missing) { int prev = first - 1, miss = 0;
    for (int i = 0; i < nout; i++) { if (out[i] <= prev) { printf("FAIL %s order at %d: %d after %d\n", w, i, out[i], prev); fails++; return; } miss += out[i] - prev - 1; prev = out[i]; }
    if (prev != last) { printf("FAIL %s last %d want %d (nout %d)\n", w, prev, last, nout); fails++; }
    if (miss != allow_missing) { printf("FAIL %s missing %d want %d\n", w, miss, allow_missing); fails++; }
    printf("%-34s delivered %d ooo %u dup %u old %u flush %u bar %u heldmax %u\n", w, nout, A.reord_ooo, A.reord_dup, A.reord_old, A.reord_flush, A.reord_bar, A.reord_held_max); }
int main(void) { DOT11_EXTSTA_RECV_CONTEXT r; srand(7);
    /* 1 in order across the 4095 wrap */
    init(); reord_setup(&A, 0, 64, 100, &r); for (int n = 100; n <= 9000; n++) { feed(n, 0); check_inv("t1"); } expect_sorted("1 in order + wrap", 100, 9000, 0);
    /* 2 retransmissions: 25 % of the frames come 1..40 positions late */
    init(); reord_setup(&A, 0, 64, 3000, &r); { enum { N = 200000 }; static int st[N + 64]; int m = 0; static int late[N][2]; int nl = 0;
        for (int n = 3000; n < 3000 + N; n++) { for (int k = 0; k < nl; ) { if (late[k][1] <= n) { st[m++] = late[k][0]; late[k][0] = late[nl - 1][0]; late[k][1] = late[nl - 1][1]; nl--; } else k++; }
            if (rand() % 4 == 0 && nl < 30) { late[nl][0] = n; late[nl][1] = n + 1 + rand() % 40; nl++; } else st[m++] = n; }
        for (int k = 0; k < nl; k++) st[m++] = late[k][0];
        for (int i = 0; i < m; i++) { feed(st[i], 0); if ((i & 1023) == 0) check_inv("t2"); } check_inv("t2e");
        expect_sorted("2 25% late by up to 40", 3000, 3000 + N - 1, 0); }
    /* 3 duplicates */
    init(); reord_setup(&A, 0, 64, 10, &r); for (int n = 10; n < 5000; n++) { feed(n, 0); if (n % 7 == 0) feed(n, 0); if (n % 11 == 0 && n > 30) feed(n - 20, 0); } check_inv("t3"); expect_sorted("3 duplicates", 10, 4999, 0);
    /* 4 lost frames, AP sends BAR */
    init(); reord_setup(&A, 0, 64, 0, &r); { int lost = 0; for (int n = 0; n < 20000; n++) { if (n % 97 == 5) { lost++; continue; } feed(n, 0);
            if (n % 97 == 9) { ULONG d = (ULONG)(((n + 1) & 0xFFF) - A.reord[0].start) & 0xFFFu; if (d && d < 2048u) { USHORT b = A.reord[0].start; reord_advance(&A, 0, d, &r); reord_run(&A, 0, &r); reord_touch(&A, 0, b, 0); A.reord_bar++; } } check_inv("t4"); }
        expect_sorted("4 lost + BAR", 0, 19999, lost); }
    /* 5 lost frames, no BAR: hole timer (frames every 0.1 ms, timer 100 ms) and window overflow */
    init(); reord_setup(&A, 0, 64, 0, &r); { int lost = 0; ULONGLONG now = 1; for (int n = 0; n < 30000; n++) { now += (n % 5000 == 4999) ? 3000000ull : 1000ull; housekeeping(&A, now); if (n % 301 == 7) { lost++; continue; } feed(n, now); check_inv("t5"); }
        now += 5000000ull; housekeeping(&A, now); expect_sorted("5 lost, timer/overflow", 0, 29999, lost); }
    /* 6 announced first number wrong (check phase) */
    init(); reord_setup(&A, 0, 64, 0, &r); for (int n = 500; n < 6000; n++) feed(n, 0); check_inv("t6"); expect_sorted("6 wrong first number", 500, 5999, 0);
    /* 7 big jump forward */
    init(); reord_setup(&A, 0, 64, 0, &r); for (int n = 0; n < 300; n++) feed(n, 0); feed(302, 0); feed(301, 0); for (int n = 1000; n < 1500; n++) feed(n, 0); check_inv("t7");
    { int prev = -1, bad = 0; for (int i = 0; i < nout; i++) { if (out[i] <= prev) bad++; prev = out[i]; } if (bad || prev != 1499) { printf("FAIL t7 bad %d last %d\n", bad, prev); fails++; } printf("%-34s delivered %d\n", "7 jump forward", nout); }
    /* 8 not-kept frames (NOFRAME) keep the window moving, reset frees everything */
    init(); reord_setup(&A, 0, 64, 0, &r); for (int n = 0; n < 2000; n++) { if (n % 50 == 3) reord_input(&A, 0, (USHORT)n, REORD_NOFRAME, 0, &r); else feed(n, 0); check_inv("t8"); }
    { int prev = -1, bad = 0; for (int i = 0; i < nout; i++) { if (out[i] <= prev) bad++; prev = out[i]; } if (bad || prev != 1999 || nout != 1960) { printf("FAIL t8 bad %d last %d nout %d\n", bad, prev, nout); fails++; } printf("%-34s delivered %d flush %u\n", "8 not-kept frames", nout, A.reord_flush); }
    feed(2005, 0); feed(2007, 0); A.reord_reset = 1; housekeeping(&A, 5); for (ULONG i = 0; i < RXF_POOL; i++) seq_of[i] = -1; if (A.rxf_free_n != RXF_POOL || A.reord[0].active) { printf("FAIL reset free %u\n", A.rxf_free_n); fails++; }
    /* 9 session renegotiated via ba_new / ended via ba_del while frames are held */
    init(); A.ba_new[0] = (LONG)(0x80000000u | (64u << 16) | 50u); housekeeping(&A, 1); for (int n = 50; n < 100; n++) feed(n, 1); feed(102, 1); feed(101, 1);
    A.ba_del = 1; housekeeping(&A, 2); if (A.reord[0].active || nout != 52 || A.rxf_free_n != RXF_POOL) { printf("FAIL t9 active %d nout %d free %u\n", A.reord[0].active, nout, A.rxf_free_n); fails++; } printf("%-34s delivered %d\n", "9 DELBA with held frames", nout);
        { /* v1.0.29: A-MSDU split */
      static unsigned char raw[RX_BUF_STRIDE]; ULONG off = 40, o = off, ns; int lens[3] = { 1508, 100, 9 };
      init(); memset(raw, 0, sizeof raw);
      for (int s = 0; s < 3; s++) { raw[o] = (unsigned char)(0x10 + s); raw[o + 6] = 0x20; raw[o + 12] = (unsigned char)(lens[s] >> 8); raw[o + 13] = (unsigned char)lens[s];
          for (int k = 0; k < lens[s]; k++) raw[o + 14 + k] = (unsigned char)(k + s); o += 14 + lens[s]; if (s < 2) o = off + ((o - off + 3) & ~3u); }
      ULONG total = o - off, freeb = A.rxf_free_n;
      USHORT h = rx_amsdu_split(&A, raw, off, total, &ns), c = h; int s = 0;
      if (ns != 3 || A.rx_amsdu_bad) { printf("FAIL amsdu ns %lu bad %u\n", (unsigned long)ns, A.rx_amsdu_bad); fails++; }
      while (c != RXF_END && s < 3) { if (A.rxf_len[c] != 24 + lens[s] || A.rx_dot11_buf[c][4] != 0x10 + s || A.rx_dot11_buf[c][24 + lens[s] - 1] != (unsigned char)(lens[s] - 1 + s)) { printf("FAIL amsdu sub %d\n", s); fails++; } c = A.rxf_next[c]; s++; }
      if (s != 3 || c != RXF_END || A.rxf_free_n != freeb - 3) { printf("FAIL amsdu chain %d\n", s); fails++; }
      /* through the reorder window: the chain is one sequence number */
      reord_setup(&A, 0, 64, 100, &r); A.reord[0].check = FALSE;
      { USHORT k = h; while (k != RXF_END) { seq_of[k] = 101; k = A.rxf_next[k]; } }
      reord_input(&A, 0, 101, h, 0, &r);                    /* hole at 100: held */
      if (nout) { printf("FAIL amsdu delivered early\n"); fails++; }
      feed(100, 0);                                         /* fills the hole: 100, then the chain 101 */
      if (nout != 2 || out[0] != 100 || out[1] != 101 || nsubout != 2 || A.rxf_free_n != RXF_POOL) { printf("FAIL amsdu reorder nout %d sub %d free %u\n", nout, nsubout, A.rxf_free_n); fails++; }
      /* a repeat of a chain is released whole */
      h = rx_amsdu_split(&A, raw, off, total, &ns); { USHORT k = h; while (k != RXF_END) { seq_of[k] = 101; k = A.rxf_next[k]; } }
      if (!reord_input(&A, 0, 101, h, 0, &r)) rxf_put(&A, h);
      if (A.rxf_free_n != RXF_POOL) { printf("FAIL amsdu repeat leak %u\n", A.rxf_free_n); fails++; }
      { USHORT k; for (k = 0; k < RXF_POOL; k++) seq_of[k] = -1; }
      /* malformed: second length beyond the end -> first subframe kept, counted bad */
      raw[off + 1524 + 12] = 0x0F; raw[off + 1524 + 13] = 0xFF; nout = 0;
      h = rx_amsdu_split(&A, raw, off, total, &ns);
      if (ns != 1 || A.rx_amsdu_bad != 1) { printf("FAIL amsdu bad ns %lu bad %u\n", (unsigned long)ns, A.rx_amsdu_bad); fails++; }
      rxf_put(&A, h);
      /* garbage sizes */
      h = rx_amsdu_split(&A, raw, 4090, 100, &ns); if (ns || h != REORD_NOFRAME) { printf("FAIL amsdu oob\n"); fails++; }
      h = rx_amsdu_split(&A, raw, off, 10, &ns); if (ns) { printf("FAIL amsdu short\n"); fails++; }
      memset(raw + off, 0, 14); h = rx_amsdu_split(&A, raw, off, total, &ns); if (ns) { printf("FAIL amsdu zero len\n"); fails++; }
      /* no free buffers */
      { ULONG keep = A.rxf_free_n; A.rxf_free_n = 0; h = rx_amsdu_split(&A, raw, off, total, &ns); if (ns || h != REORD_NOFRAME) { printf("FAIL amsdu nobuf\n"); fails++; } A.rxf_free_n = keep; }
      if (A.rxf_free_n != RXF_POOL) { printf("FAIL amsdu final leak %u\n", A.rxf_free_n); fails++; }
      printf("%-34s subframes %u bad %u\n", "10 A-MSDU split + chain", A.rx_amsdu_sub, A.rx_amsdu_bad); }
printf(fails ? "RESULT: %d FAILURES\n" : "RESULT: all tests passed\n", fails); return fails != 0; }
