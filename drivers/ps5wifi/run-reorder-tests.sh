#!/bin/bash
# run-reorder-tests.sh v1.0 - host test of the ps5wifi receive reorder window: the functions come straight out of ps5wifi.c
set -euo pipefail
D=$(cd "$(dirname "$0")" && pwd); T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
python3 - "$D/ps5wifi.c" "$T/gen.h" <<'PY'
import sys
src = open(sys.argv[1]).read()
a = src.index("/* v1.0.29: a frame buffer and its chained subframes go back"); b = src.index("static BOOLEAN iw620_poll_rx(PWIFI_ADAPTER a) {")
s0 = src.index("    struct {                                          /* receive reorder window per TID"); s1 = src.index("} reord[8];", s0) + len("} reord[8];")
t0 = src.index("    /* v1.0.25: the reorder windows belong to this path alone"); t1 = src.index("    for (ULONG pass = 0; pass < 3; pass++) {", t0)
open(sys.argv[2], "w").write(f"""
typedef struct _A {{
{src[s0:s1]}
    USHORT rxf_free[RXF_POOL]; ULONG rxf_free_n; USHORT rxf_next[RXF_POOL];
    UCHAR rx_dot11_buf[RXF_POOL][2048]; USHORT rxf_len[RXF_POOL]; UCHAR assoc_bssid[6]; ULONG rx_amsdu, rx_amsdu_sub, rx_amsdu_bad;
    volatile LONG ba_new[8]; volatile LONG ba_del, reord_reset, diag_dirty;
    ULONG reord_ooo, reord_dup, reord_old, reord_flush, reord_bar, reord_nobuf, reord_held_max, delba_count;
}} WIFI_ADAPTER, *PWIFI_ADAPTER;
static void rxf_deliver(PWIFI_ADAPTER a, USHORT idx, DOT11_EXTSTA_RECV_CONTEXT *rctx);
{src[a:b]}
static void housekeeping(PWIFI_ADAPTER a, ULONGLONG now) {{ DOT11_EXTSTA_RECV_CONTEXT rctx;
{src[t0:t1]}
}}
""")
PY
gcc -O1 -Wall -Wextra -Wno-unused-function -fsanitize=address,undefined -I"$T" -o "$T/t" "$D/test_ps5wifi_reorder.c"
"$T/t"
