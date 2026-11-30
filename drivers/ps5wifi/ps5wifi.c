/* SPDX-License-Identifier: GPL-2.0-only
 * ps5wifi v1.0.30: link watchdog in the poll timer. After an AP restart the firmware can keep the console "connected"
 *       with nothing going through - it sends no DEAUTHENTICATED/LINK_LOST (LinkLost 0), Windows drops the link after
 *       ~60 s by itself and never connects again (WLAN AutoConfig logs 11004 without 8003). Associated for 20 s, frames sent
 *       but NOT ONE frame received for 15 s = the AP no longer knows us; Windows gets the same disassociation as
 *       for a firmware link loss (peer unreachable) and connects again on its own. The firmware still counts as associated,
 *       so the next connect sends its DEAUTH first. Diagnostic LinkDead.
 * ps5wifi v1.0.29: receive A-MSDU. With the AP sending HE80 2x2 MCS10 (1080 Mbit/s,
 *       its own estimate 888) the download stopped at ~420: every frame of the 64-frame Block Ack window carried ONE
 *       1500-byte packet (the ADDBA answer refused A-MSDU, the 2 KB receive buffers could not take one), and with 18 % of the
 *       frames repeated the window was full all the time (ReordHeldMax 63). Like mlan (4 KB receive buffers, rx_amsdu, host
 *       deaggregation in wlan_11n_deaggregate_pkt): 4 KB ring buffers, A-MSDU accepted in the ADDBA answer, an A-MSDU is cut
 *       into its subframes - each one an 802.11 data frame for Windows; the subframes of one A-MSDU share its sequence
 *       number and wait in its reorder slot as a chain (rxf_next). Diagnostics RxAmsdu / RxAmsduSub / RxAmsduBad.
 * ps5wifi v1.0.28 - THE firmware hang: the command sequence number is 8 bits, bits 8-15 select BSS number and
 *       type. The driver put its raw 16-bit counter there, so command 256 went to BSS 1 and the firmware stopped answering -
 *       exactly when CmdOk reached ~255 (after 9 reconnects, or 10-30 minutes of rate/RSSI queries).
 * ps5wifi v1.0.27 (firmware hang at a reconnect: DEAUTH answered, the ASSOCIATE 3 ms later never):
 *       the driver sent a DEAUTH before every connect, also to a firmware that was not associated. Now only when it may be
 *       (fw_assoc), and nothing goes to the firmware for 300 ms after a DEAUTH (connect, priming, scan). The firmware's
 *       DEAUTHENTICATED / DISASSOCIATED / LINK_LOST events are passed on to Windows as a disassociation (they were ignored:
 *       Windows saw a dead link and reset the adapter).
 * ps5wifi v1.0.26: AddbaWinReq = the Block Ack window the AP proposes (256 for HE; granting it
 *       collapses the download, the firmware handles 64 - see REORD_WIN). SM Power Save announced as mlan
 *       does (dynamic when the chip has MIMO power save) so the AP protects multi-stream bursts with RTS; diagnostic switches
 *       Parameters\TxBa (0 = no transmit Block Ack request) and Parameters\SmPsMode.
 * ps5wifi v1.0.25 (~380 Mbit/s with the channel 85 % busy and 23 % repeated frames: the firmware passes the
 *       frames of a Block Ack session up in arrival order and the driver gave them to Windows like that - mlan reorders in the
 *       host. Receive reorder window per TID (window 64, Block Ack Request, DELBA, 100 ms hole timer), frame buffers taken from
 *       a pool instead of the ring slot; ReordOutOfOrder/Dup/Old/Flush/Bar/HeldMax diagnostics. Typically ~18 % of the frames
 *       arrive out of order; reordering raised the download from 380 to 424 Mbit/s.
 *       Firmware hangs around reconnects: iw620_poll_events ran in the poll timer and in the association path at the same
 *       time without a lock (both moved the event ring pointers) - now one context at a time, EvtPollClash counts the rest.
 * ps5wifi v1.0.24 (download stuck at 150-200 Mbit/s on a 1201 Mbit/s Wi-Fi 6 link: the AP had no receive Block Ack
 *       session from the console - the driver never requested transmit aggregation,
 *       every frame (and every TCP ACK of a download) went out alone. CMD_11N_ADDBA_REQ for TID 0 after the association
 *       (TxBaDone/TxBaResult); the AP's ADDBA event waits while a command is in flight instead of being lost; RX ring
 *       diagnostics RxPolls, RxFrames, RxMaxAvail, RxRingFull, PollGapMaxUs. With aggregation the download rises to
 *       280-360 Mbit/s (Ethernet level) and the 128-slot RX ring ran full -> 512 slots (mlan's maximum).
 * ps5wifi v1.0.23 (an AP running hostapd dropped HE for the console and sent VHT with 10 % lost frames. Our HE
 *       Capabilities element ends after the 80 MHz MCS set, but the firmware's PHY capabilities may say B55 "PPE Thresholds
 *       Present" - hostapd then expects PPE bytes, finds the element too short and drops HE. B55 is cleared when no PPE
 *       bytes follow; the element as sent is written to Parameters\AssocHeCap.
 * ps5wifi v1.0.22 (the AP sent the console only ONE spatial stream
 *       (VHT80 MCS9 NSS1, RxRate 9 / RxRateInfo 0xDA) - our HT Capabilities said SM Power Save 0 = static, "I receive on one
 *       antenna". Now bits 2-3 = 3 (SM Power Save disabled) like mlan and mwifiex, so the AP may send 2 streams (HT/VHT/HE).
 * ps5wifi v1.0.21 (firmware hangs after reconnects: the first timeout was CMD_802_11_KEY_MATERIAL
 *       (0x5E) right after the PTK one was answered). Our KEY_PARAM_V2 TLV said 52
 *       bytes (room for a 32-byte key) where the NXP mlan driver sends KEY_PARAMS_FIXED_LEN + sizeof(aes_param) = 36 for a
 *       CCMP key; a firmware copying the TLV into its 26-byte aes_param writes 16 bytes past it at every key set - memory
 *       corruption that only sometimes hits something vital. The TLV and the command are now cut to 10 + PN 8 + length 2 +
 *       the key's own length, exactly like mlan; EvtMaxLen showed events stay under 100 bytes (the 4 KiB buffers stay).
 * ps5wifi v1.0.20 (hang under repeated disconnect/scan/reconnect: a scan answered, 3 s later the next
 *       scan never answered and no late CMD_DONE came either - not a timeout race. Each cycle the firmware sends
 *       MULTI_CHAN_INFO (0x6A), FW_DEBUG_INFO (0x63), WMM status, port release and ADDBA events; the NXP driver sizes event
 *       buffers for 3 KiB (MAX_EVENT_SIZE), ours were 1 KiB - an event that does not fit can leave the firmware's event DMA
 *       stuck. Event buffers 4 KiB; EvtMaxLen = longest event seen; the last firmware debug text in FwDebugLast.
 * ps5wifi v1.0.19 (connected, Windows background scan -> CMD_802_11_SCAN timed out after
 *       1 s (the scan before it was answered), every later command timed out = firmware gone): the NXP driver waits up to 10 s
 *       for a command and never sends the next one before the previous is answered; we gave a scan 1 s, then cleared CMD_DONE
 *       and re-armed the command ADMA queues for the next command while the firmware could still be writing the late answer.
 *       Now: a timed-out command is "stale" - the next command first waits (PASSIVE only, up to 5 s) for its late CMD_DONE and
 *       consumes it before touching the queues (at DISPATCH it is skipped instead); scan commands get 3 s, the scan 10 s in
 *       total; CheckForHang 8 s (an OID may take 16 s). Diag ScanCmdMaxMs (slowest answered scan command), LateDone, StaleSkip.
 * ps5wifi v1.0.18: after a
 *       clean cold start (InitialScratch3 0, Stage 10) every later firmware command could time out (first scan command 1 s,
 *       42 scans, 0 networks); a driver restart then found the firmware "ready" (FEDCBA00) but answering nothing
 *       (GET_HW_SPEC 0x2003), the NXP in-band reset (0x97 / 0x98 to 0x1c94) was not taken either: the firmware CPU itself
 *       stops. Only a power-off revives it. This build finds out when and after what: per-command success/timeout counters,
 *       the first timeout (command, uptime, time since init, the command before it, scratch3, stuck code 0x1c80) and the
 *       last 16 firmware events, written from PASSIVE contexts (scan OID, CheckForHang). Three timeouts in a row = firmware
 *       hung: no more commands (a dead firmware made every scan OID run into the NDIS hang check), FwHung=1 for the health
 *       check.
 * ps5wifi v1.0.10: Full Wi-Fi 6 (802.11ax 80 MHz 2x2, 1.2 Gbps PHY) + 802.11ac VHT + 5 GHz preference,
 *       WMM/QoS IE (type 221) + ADDBA BlockAck accept (A-MPDU without A-MSDU), 128-slot TX/RX ADMA rings,
 *       batched RX NBL indication & MMIO doorbell, and adaptive high-resolution timer (EX_TIMER_HIGH_RESOLUTION:
 *       0.25 ms active / 4 ms idle) -> 17.8 Mbit/s -> 354.5 Mbit/s (200 Mbit/s single-stream, 1 ms ping).
 * ps5wifi v1.0.9: real signal bars - the UI reported a stale scan-time RSSI, so a 300 Mbit/s HT link
 *       looked like 1 bar; now the live firmware RSSI (CMD_RSSI_INFO, bcn_rssi_last) is written onto the connected BSS
 *       right after connect and on each scan (iw620_update_connected_rssi).
 * ps5wifi v1.0.8: Wi-Fi 6 - HT Capabilities IE (type 45) in the association, built from GET_HW_SPEC
 *       dot_11n_dev_cap + dev_mcs_support (mlan_11n.c), so the IW620 associates at 802.11n (24 -> 300 Mbit/s).
 *       Also recover a wedged firmware command engine - when GET_HW_SPEC times out (health "step5 /
 *       0x2003", Wi-Fi comes up with no SSIDs after long uptime), re-arm the ADMA command rings and re-issue CMD_FUNC_INIT,
 *       then retry GET_HW_SPEC with longer timeouts (iw620_hw_init). Runs only after init already failed, so it can never
 *       make a working adapter worse; a truly hung firmware still needs a cold boot (PSWloader re-extracts it from GameOS).
 * ps5wifi v1.0.7: no FUNC_SHUTDOWN at halt/restart (the IW620 core stayed down until power-off: Wi-Fi dead after
 *       a driver or Windows restart) - bus mastering off instead, the next start reuses the running firmware; the scan inside OID_DOT11_SCAN_REQUEST stops after a failed command and after 4 s - while
 *       disconnected Windows scans every minute and NDIS reset the adapter each time ("did not respond to an OID request").
 * ps5wifi v1.0.6 (Wi-Fi never connected in busy areas, NDIS reset the adapter every minute "did not
 * respond to an OID request in a timely fashion"): scan responses in a busy Wi-Fi area are larger
 * than the 2 KiB command/response buffers (mwifiex PCIe: MWIFIEX_UPLD_SIZE 2312) and the scan copied at most 1900 bytes -
 * networks reported late were cut off and an oversized response never signalled CMD_DONE, so every scan command ran
 * into its 1.5 s timeout inside the synchronous OID. Now 4 KiB buffers, the scan response in the adapter (not 1.9 KiB of
 * stack) and 2 channels per scan command (smaller responses, shorter OIDs).
 * ps5wifi v1.0.5 - NDIS 6.20 Native 802.11 miniport for the PS5 Wi-Fi 6 adapter
 * (NXP/Marvell 88W9097 "IW620", PCI 1B4B:2B56) on native Windows 11.
 *
 * Hardware programming model follows nxp-imx/mwifiex (lf-6.18.2_1.0.0) and the
 * ps5-linux-mwifiex patches (ADMA dual-descriptor rings, 128-byte minimum TX DMA
 * padding, fresh-FW FLR reset, connected-state scan caching).
 */
#include <ndis.h>
#include <windot11.h>
#include "iw620_hw.h"

#define PS5WIFI_TAG         'ifw5'
#define PS5WIFI_VERSION     0x0001000Au   /* v1.0.10 */

#define TX_RING_SIZE        128u
#define TX_RING_BITS        7u
#define RX_RING_SIZE        512u    /* v1.0.24: was 128 - full 21 times in one 360 Mbit/s download; 512 = mlan ADMA_MAX_TXRX_BD */
#define RX_RING_BITS        9u
#define REORD_WIN           64u     /* Block Ack window we grant (mlan MLAN_STA_AMPDU_DEF_RXWINSIZE). v1.0.26: 256 (what the AP
                                       proposes for HE) collapses the download to ~100 Mbit/s - the firmware acknowledges 64 frames,
                                       the AP repeats the rest. Stays 64. */
#define RXF_POOL            (RX_RING_SIZE + 8u * REORD_WIN)   /* v1.0.25: frame buffers = one ring burst + 8 reorder windows */
#define REORD_FLUSH_100NS   1000000ull   /* v1.0.25: a hole is given up after 100 ms (mlan MIN_FLUSH_TIME) */
#define REORD_NOFRAME       0xFFFFu /* v1.0.25: window slot of a frame that was received but not kept */
#define EVT_RING_SIZE       8u
#define EVT_RING_BITS       3u

#define TX_BUF_STRIDE       2048u
#define RX_BUF_STRIDE       4096u   /* v1.0.29: was 2048 - an A-MSDU (up to 3839 bytes, VHT max MPDU 3895) fits (mlan 4K) */
#define RXF_END             0xFFFFu /* v1.0.29: end of an A-MSDU subframe chain */
#define EVT_BUF_STRIDE      4096u   /* v1.0.20: NXP MAX_EVENT_SIZE is 3 KiB (was 1024) */
#define CMD_BUF_SIZE        4096u   /* v1.0.6: was 2048 - scan responses up to 2312+ bytes */
#define POLL_MS             1u

#define MAX_BSS_ENTRIES     64u
#define MAX_BSS_IE_BYTES    1024u

/* Reloc anchor so lld-link always emits .reloc (avoids Code 39) */
static void * volatile g_reloc_anchor = (void *)&g_reloc_anchor;

/* UEFI runtime variable GUID for Ps5WifiFw */
static const GUID g_wifi_fw_guid = {
    0x7c8e51b2, 0x4a19, 0x4e7c, { 0x9b, 0x31, 0x50, 0x53, 0x35, 0x57, 0x46, 0x57 }
};

typedef struct _BSS_ENTRY {
    UCHAR   bssid[6];
    UCHAR   ssid[32];
    ULONG   ssid_len;
    USHORT  cap_info;
    USHORT  beacon_period;
    ULONG64 timestamp;
    LONG    rssi;
    ULONG   channel;
    ULONG   freq_khz;
    ULONG   phy_id;
    ULONG   ie_len;
    UCHAR   ie[MAX_BSS_IE_BYTES];
    BOOLEAN valid;
} BSS_ENTRY;

typedef struct _WIFI_ADAPTER {
    NDIS_HANDLE handle;
    NDIS_HANDLE dma;
    NDIS_HANDLE nbl_pool;
    PEX_TIMER hr_timer;
    NDIS_SPIN_LOCK lock;

    volatile UCHAR *bar0;
    ULONG bar0_len;
    volatile UCHAR *bar2;
    ULONG bar2_len;

    /* Shared DMA memory */
    ADMA_DESC *tx_ring;     NDIS_PHYSICAL_ADDRESS tx_ring_pa;
    ADMA_DESC *rx_ring;     NDIS_PHYSICAL_ADDRESS rx_ring_pa;
    ADMA_DESC *evt_ring;    NDIS_PHYSICAL_ADDRESS evt_ring_pa;

    UCHAR *tx_pool;         NDIS_PHYSICAL_ADDRESS tx_pool_pa;
    UCHAR *rx_pool;         NDIS_PHYSICAL_ADDRESS rx_pool_pa;
    UCHAR *evt_pool;        NDIS_PHYSICAL_ADDRESS evt_pool_pa;
    UCHAR *cmd_buf;         NDIS_PHYSICAL_ADDRESS cmd_buf_pa;
    UCHAR *cmdrsp_buf;      NDIS_PHYSICAL_ADDRESS cmdrsp_buf_pa;

    /* v1.0.25: frame buffers are no longer tied to a ring slot - a frame may wait in a reorder window */
    PMDL rx_mdl[RXF_POOL];
    PNET_BUFFER_LIST rx_nbl[RXF_POOL];
    UCHAR rx_dot11_buf[RXF_POOL][2048];
    USHORT rxf_len[RXF_POOL];
    USHORT rxf_free[RXF_POOL]; ULONG rxf_free_n;      /* free frame buffers (stack) */
    USHORT rxf_next[RXF_POOL];                        /* v1.0.29: next subframe of the same A-MSDU, RXF_END */
    ULONG rx_amsdu, rx_amsdu_sub, rx_amsdu_bad;       /* v1.0.29: A-MSDUs, their subframes, malformed ones */
    USHORT rxf_ind[RXF_POOL];  ULONG rxf_ind_n;       /* frame buffers in the receive indication being built */
    PNET_BUFFER_LIST rxl_head, rxl_tail;
    struct {                                          /* receive reorder window per TID (one peer: the AP); RX path only */
        BOOLEAN active, check;
        USHORT start, win, head, held, last_seq, pkt_count;
        ULONGLONG hold_t;
        USHORT slot[REORD_WIN];                       /* frame buffer + 1, REORD_NOFRAME, 0 = not received */
    } reord[8];
    volatile LONG ba_new[8];                          /* event path -> RX path: 0x80000000 | window << 16 | first sequence number */
    volatile LONG ba_del, reord_reset;                /* TID bits whose session ended; all windows away (new association) */
    volatile LONG evt_busy, evt_clash;                /* v1.0.25: one context in iw620_poll_events at a time; times a second one came */
    ULONG reord_ooo, reord_dup, reord_old, reord_flush, reord_bar, reord_nobuf, reord_held_max, delba_count, addba_win_req;

    ULONG tx_wr, tx_rd;
    ULONG rx_rd, rx_wr;
    ULONG evt_rd, evt_wr;
    USHORT cmd_seq;
    UCHAR scan_rsp[CMD_BUF_SIZE];   /* v1.0.6: scan response (was a 1900-byte stack buffer) */
    KSPIN_LOCK tx_lock;

    /* 802.11 state */
    UCHAR perm_mac[6];
    UCHAR cur_mac[6];
    ULONG dot_11n_dev_cap;   /* v1.0.8: 11n device capability from GET_HW_SPEC (builds the HT Capabilities IE) */
    UCHAR dev_mcs_support;   /* v1.0.8: MCS support bytes from GET_HW_SPEC */
    ULONG dot_11ac_dev_cap;  /* v1.0.9.7: 11ac VHT device capability from GET_HW_SPEC */
    ULONG dot_11ac_mcs_support; /* v1.0.9.7: 11ac VHT MCS map from GET_HW_SPEC */
    UCHAR hw_he_cap_5g[64];  /* v1.0.9.7: raw 5 GHz HE Capabilities TLV from GET_HW_SPEC */
    USHORT hw_he_cap_5g_len;
    UCHAR hw_he_cap_2g[64];  /* v1.0.9.7: raw 2.4 GHz HE Capabilities TLV from GET_HW_SPEC */
    USHORT hw_he_cap_2g_len;
    ULONG addba_count;       /* v1.0.9.7: received EVENT_ADDBA count */
    ULONG addba_ok;          /* v1.0.9.7: accepted CMD_11N_ADDBA_RSP count */
    BOOLEAN tx_ba_done;      /* v1.0.24: transmit Block Ack session (TID 0) set up with the AP */
    UCHAR tx_ba_tok;
    ULONG tx_ba_tries;
    ULONGLONG conn_t;        /* v1.0.24: time of the association */
    ULONGLONG wd_t, wd_rx_t; ULONG64 wd_rx, wd_tx; ULONG link_dead;   /* v1.0.30: link watchdog */
    ULONG rx_amsdu_drop;     /* v1.0.9.7: dropped oversized/A-MSDU RX frames */
    ULONG64 link_speed_bps;  /* v1.0.9.7: negotiated PHY class link speed */
    LONG  conn_rssi;         /* v1.0.9: live link RSSI (CMD_RSSI_INFO) for the connected signal bars; -50 until known */
    volatile LONG cmd_busy;  /* v1.0.9.2: serialises iw620_exec_cmd across the OID path and the poll timer */
    ULONG poll_count;        /* v1.0.9.2: poll tick counter */
    ULONGLONG rate_sample_t; /* v1.0.9.2: last TX-rate diagnostic sample time (100 ns units) */
    volatile ULONGLONG rx_active_until; /* v1.0.9.9: keep high-res timer in 0.25 ms mode until this time (100 ns units) */
    UCHAR last_rx_rate;      /* v1.0.9.5: downlink rate index from the last RxPD (AP->console) */
    UCHAR last_rx_rate_info; /* v1.0.9.5: downlink rate_info (bit0-1 format, bit2-3 BW, bit4 SGI) */
    UCHAR assoc_bssid[6];
    UCHAR desired_ssid[32];
    ULONG desired_ssid_len;
    ULONG op_mode;
    ULONG cur_phy_id;
    ULONG cur_channel;
    ULONG packet_filter;
    ULONG lookahead;
    BOOLEAN radio_on;
    BOOLEAN exclude_unencrypted;
    BOOLEAN assoc_primed;
    BOOLEAN fw_assoc;        /* v1.0.27: the firmware is (or may still be) associated - only then a DEAUTH goes out before ASSOCIATE */
    ULONGLONG deauth_t;      /* v1.0.27: time of the last DEAUTH command */
    ULONG link_lost;         /* v1.0.27: associations the AP / the firmware ended (events 3, 4, 5) */
    ULONG auto_config;
    DOT11_BSS_TYPE desired_bss_type;
    DOT11_AUTH_ALGORITHM auth_algo;
    DOT11_CIPHER_ALGORITHM ucast_cipher;
    DOT11_CIPHER_ALGORITHM mcast_cipher;
    ULONG default_key_id;
    BOOLEAN connected;
    BOOLEAN gtk_set;
    BOOLEAN assoc_in_progress;
    LONG paused;
    LONG halting;

    /* BSS scan cache */
    BSS_ENTRY bss[MAX_BSS_ENTRIES];
    ULONG bss_count;

    /* Counters & diagnostics */
    ULONG hw_ready;
    ULONG fw_loaded;
    ULONG fw_size;
    ULONG hw_rev;
    ULONG scan_count;
    ULONG last_err;
    ULONG64 tx_ok, rx_ok, tx_bytes, rx_bytes, tx_drop, rx_err;
    ULONG rx_polls, rx_frames, rx_max_avail, rx_full, poll_gap_max_us; ULONG64 last_poll_t;   /* v1.0.24 RX diagnostics */
    /* v1.0.18: firmware health (updated at any IRQL, flushed to the registry at PASSIVE) */
    volatile LONG cmd_ok, cmd_to, cmd_err, consec_to, scan_ok, evt_count, fw_hung, diag_dirty;
    volatile LONG cmd_stale, late_done, stale_skip; ULONG scan_cmd_max_ms;   /* v1.0.19 */
    USHORT last_ok_cmd, first_to_cmd, first_to_prev_cmd;
    ULONG64 init_t, last_ok_t, first_to_t, hung_t;
    ULONG first_to_scr3, first_to_stuck;
    ULONG evt_last[32];   /* 16 x {cause, seconds since init} */
    ULONG evt_max_len; UCHAR fw_dbg[160]; ULONG fw_dbg_len;   /* v1.0.20 */
    ULONG evt_pos;
} WIFI_ADAPTER, *PWIFI_ADAPTER;

static NDIS_HANDLE g_driver;

/* ---- Low-level MMIO & utility helpers ---------------------------------------- */
static __forceinline ULONG r32(PWIFI_ADAPTER a, ULONG off) {
    return READ_REGISTER_ULONG((volatile ULONG *)(a->bar2 + off));
}
static __forceinline VOID w32(PWIFI_ADAPTER a, ULONG off, ULONG val) {
    WRITE_REGISTER_ULONG((volatile ULONG *)(a->bar2 + off), val);
}

static VOID delay_us(ULONG us) {
    NdisStallExecution(us);
}

static ULONG crc32_calc(const UCHAR *data, ULONG len) {
    ULONG c = 0xFFFFFFFFu;
    for (ULONG i = 0; i < len; i++) {
        c ^= data[i];
        for (int b = 0; b < 8; b++)
            c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return ~c;
}

static ULONG chan_to_freq_khz(ULONG ch) {
    if (ch >= 1 && ch <= 13) return (2407u + ch * 5u) * 1000u;
    if (ch == 14) return 2484000u;
    if (ch >= 36 && ch <= 177) return (5000u + ch * 5u) * 1000u;
    return 2412000u;
}

static VOID diag_write_dword(PCWSTR name, ULONG val) {
    UNICODE_STRING path, vname;
    OBJECT_ATTRIBUTES oa;
    HANDLE hk = NULL;
    RtlInitUnicodeString(&path, L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Services\\ps5wifi\\Parameters");
    InitializeObjectAttributes(&oa, &path, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    if (NT_SUCCESS(ZwCreateKey(&hk, KEY_WRITE, &oa, 0, NULL, REG_OPTION_NON_VOLATILE, NULL))) {
        RtlInitUnicodeString(&vname, name);
        ZwSetValueKey(hk, &vname, 0, REG_DWORD, &val, sizeof(val));
        ZwClose(hk);
    }
}

/* v1.0.26: a DWORD switch from Parameters (PASSIVE only); def when it is not there */
static ULONG diag_read_dword(PCWSTR name, ULONG def) {
    UNICODE_STRING path, vname;
    OBJECT_ATTRIBUTES oa;
    HANDLE hk = NULL;
    ULONG val = def;
    RtlInitUnicodeString(&path, L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Services\\ps5wifi\\Parameters");
    InitializeObjectAttributes(&oa, &path, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    if (NT_SUCCESS(ZwOpenKey(&hk, KEY_READ, &oa))) {
        UCHAR buf[sizeof(KEY_VALUE_PARTIAL_INFORMATION) + sizeof(ULONG)];
        ULONG got = 0;
        RtlInitUnicodeString(&vname, name);
        if (NT_SUCCESS(ZwQueryValueKey(hk, &vname, KeyValuePartialInformation, buf, sizeof(buf), &got))) {
            const KEY_VALUE_PARTIAL_INFORMATION *kv = (const KEY_VALUE_PARTIAL_INFORMATION *)buf;
            if (kv->Type == REG_DWORD && kv->DataLength == sizeof(ULONG)) val = *(const ULONG *)kv->Data;
        }
        ZwClose(hk);
    }
    return val;
}

static VOID diag_write_binary(PCWSTR name, const VOID *data, ULONG len) {
    UNICODE_STRING path, vname;
    OBJECT_ATTRIBUTES oa;
    HANDLE hk = NULL;
    RtlInitUnicodeString(&path, L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Services\\ps5wifi\\Parameters");
    InitializeObjectAttributes(&oa, &path, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    if (NT_SUCCESS(ZwCreateKey(&hk, KEY_WRITE, &oa, 0, NULL, REG_OPTION_NON_VOLATILE, NULL))) {
        RtlInitUnicodeString(&vname, name);
        ZwSetValueKey(hk, &vname, 0, REG_BINARY, (PVOID)data, len);
        ZwClose(hk);
    }
}
static ULONG secs(ULONG64 t) { return (ULONG)(t / 10000000ull); }

/* ---- Firmware acquisition (UEFI Ps5WifiFw variable -> file fallback) ---------- */
static NTSTATUS load_firmware_image(NDIS_HANDLE handle, UCHAR **out_buf, ULONG *out_len) {
    *out_buf = NULL;
    *out_len = 0;

    /* 1. Try UEFI runtime variable Ps5WifiFw (populated by PSWloader.elf + UEFI) */
    {
        UNICODE_STRING vname;
        PS5_WIFI_FW_VAR var;
        ULONG sz = sizeof(var);
        ULONG attr = 0;
        RtlInitUnicodeString(&vname, L"Ps5WifiFw");
        NTSTATUS st = ExGetFirmwareEnvironmentVariable(&vname, (LPGUID)&g_wifi_fw_guid, &var, &sz, &attr);
        if (NT_SUCCESS(st) && sz == sizeof(var) && var.PhysAddr && var.Size >= 0x1000 && var.Size <= 0x100000) {
            PHYSICAL_ADDRESS pa;
            pa.QuadPart = (LONGLONG)var.PhysAddr;
            PVOID mapped = MmMapIoSpace(pa, var.Size, MmNonCached);
            if (mapped) {
                UCHAR *buf = (UCHAR *)NdisAllocateMemoryWithTagPriority(handle, var.Size, PS5WIFI_TAG, NormalPoolPriority);
                if (buf) {
                    RtlCopyMemory(buf, mapped, var.Size);
                    MmUnmapIoSpace(mapped, var.Size);
                    if (crc32_calc(buf, var.Size) == var.Crc32) {
                        *out_buf = buf;
                        *out_len = var.Size;
                        diag_write_dword(L"FwSource", 1);
                        return STATUS_SUCCESS;
                    }
                    NdisFreeMemory(buf, var.Size, 0);
                } else {
                    MmUnmapIoSpace(mapped, var.Size);
                }
            }
        }
    }

    /* 2. Fallback: \SystemRoot\System32\drivers\ps5wifi_fw.bin */
    {
        UNICODE_STRING fname;
        OBJECT_ATTRIBUTES oa;
        IO_STATUS_BLOCK iosb;
        HANDLE hf = NULL;
        RtlInitUnicodeString(&fname, L"\\SystemRoot\\System32\\drivers\\ps5wifi_fw.bin");
        InitializeObjectAttributes(&oa, &fname, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
        NTSTATUS st = ZwCreateFile(&hf, FILE_READ_DATA | SYNCHRONIZE, &oa, &iosb, NULL,
                                   FILE_ATTRIBUTE_NORMAL, FILE_SHARE_READ, FILE_OPEN,
                                   FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE, NULL, 0);
        if (!NT_SUCCESS(st)) return st;

        FILE_STANDARD_INFORMATION fsi;
        RtlZeroMemory(&fsi, sizeof(fsi));
        st = ZwQueryInformationFile(hf, &iosb, &fsi, sizeof(fsi), FileStandardInformation);
        if (!NT_SUCCESS(st) || fsi.EndOfFile.QuadPart < 0x1000 || fsi.EndOfFile.QuadPart > 0x100000) {
            ZwClose(hf);
            return STATUS_INVALID_IMAGE_FORMAT;
        }
        ULONG len = (ULONG)fsi.EndOfFile.QuadPart;
        UCHAR *buf = (UCHAR *)NdisAllocateMemoryWithTagPriority(handle, len, PS5WIFI_TAG, NormalPoolPriority);
        if (!buf) {
            ZwClose(hf);
            return STATUS_INSUFFICIENT_RESOURCES;
        }
        LARGE_INTEGER off;
        off.QuadPart = 0;
        st = ZwReadFile(hf, NULL, NULL, NULL, &iosb, buf, len, &off, NULL);
        ZwClose(hf);
        if (!NT_SUCCESS(st) || iosb.Information != len) {
            NdisFreeMemory(buf, len, 0);
            return STATUS_UNSUCCESSFUL;
        }
        *out_buf = buf;
        *out_len = len;
        diag_write_dword(L"FwSource", 2);
        return STATUS_SUCCESS;
    }
}

/* ---- IW620 Firmware Download (wlan_pcie_prog_fw_w_helper) -------------------- */
static BOOLEAN iw620_download_fw(PWIFI_ADAPTER a) {
    ULONG st3 = r32(a, REG_SCRATCH_3);
    diag_write_dword(L"InitialScratch3", st3);
    /* v1.0.7: after FUNC_SHUTDOWN (driver restart, Windows restart through the warm re-entry) the IW620 sleeps and every
     * register reads 0xFFFFFFFF - the download then failed (LastErr 0x1002) and Wi-Fi stayed dead until a cold start.
     * Like mwifiex_pm_wakeup_card(): a write to the firmware status register wakes the card. */
    if (st3 == 0xFFFFFFFFu) {
        w32(a, REG_SCRATCH_3, FIRMWARE_READY_PCIE);
        for (ULONG t = 0; t < 100 && (st3 = r32(a, REG_SCRATCH_3)) == 0xFFFFFFFFu; t++) delay_us(10000);
        diag_write_dword(L"WakeScratch3", st3);
        diag_write_dword(L"WakeRev", r32(a, REG_REV_ID));
        {   /* diagnostics: config space id/command, PM state, PCIe link status */
            ULONG cfg[64] = {0};
            if (NdisMGetBusData(a->handle, PCI_WHICHSPACE_CONFIG, 0, cfg, sizeof(cfg)) == sizeof(cfg)) {
                diag_write_dword(L"CfgId", cfg[0]); diag_write_dword(L"CfgCmd", cfg[1]);
                for (ULONG cap = cfg[0x34 / 4] & 0xFC, n = 0; cap >= 0x40 && cap < 0x100 && n < 16; n++) {
                    ULONG h = cfg[cap / 4];
                    if ((h & 0xFF) == 0x01) diag_write_dword(L"CfgPmcsr", cfg[cap / 4 + 1]);
                    if ((h & 0xFF) == 0x10) {
                        diag_write_dword(L"CfgPcieDevCtlSta", cfg[cap / 4 + 2]); diag_write_dword(L"CfgPcieLinkCtlSta", cfg[cap / 4 + 4]);
                        diag_write_dword(L"CfgPcieDevCap", cfg[cap / 4 + 1]);
                    }
                    cap = (h >> 8) & 0xFC;
                }
            }
        }
    }
    if (st3 == FIRMWARE_READY_PCIE) {
        a->fw_loaded = 1;
        return TRUE;
    }

    UCHAR *fw = NULL;
    ULONG fw_len = 0;
    if (!NT_SUCCESS(load_firmware_image(a->handle, &fw, &fw_len))) {
        a->last_err = 0x1001;
        return FALSE;
    }
    a->fw_size = fw_len;
    diag_write_dword(L"FwSize", fw_len);

    /* Disable host interrupts during FW download */
    w32(a, REG_HOST_INT_MASK, 0);
    w32(a, REG_HOST_INT_STAT_MASK, 0);

    /* Reuse cmd_buf (2048B) or tx_pool (64KB) as physically contiguous DMA staging */
    UCHAR *dma_va = a->tx_pool;
    ULONG64 dma_pa = (ULONG64)a->tx_pool_pa.QuadPart;

    ULONG offset = 0;
    ULONG retries = 0;
    BOOLEAN ok = FALSE;

    while (offset < fw_len && retries < 20) {
        ULONG len = 0;
        for (ULONG t = 0; t < 50000; t++) {
            len = r32(a, REG_SCRATCH_2);
            if (len || offset) break;
            delay_us(10);
        }
        if (len == 0) {
            ok = TRUE;
            break;
        }
        if (len > WLAN_UPLD_SIZE) {
            a->last_err = 0x1002;
            break;
        }
        if (len & 1u) {
            ULONG fstat = r32(a, REG_SCRATCH_7);
            ULONG foff = r32(a, REG_SCRATCH_6);
            retries++;
            if (fstat & 0xC0u) {
                offset = 0;
            } else if (foff < fw_len) {
                offset = foff;
            }
            len &= ~1u;
            if (!len) continue;
        }
        ULONG txlen = len;
        if (offset + txlen > fw_len) txlen = fw_len - offset;
        RtlCopyMemory(dma_va, fw + offset, txlen);
        if (txlen < len) RtlZeroMemory(dma_va + txlen, len - txlen);

        w32(a, REG_SCRATCH_0, (ULONG)(dma_pa & 0xFFFFFFFFULL));
        w32(a, REG_SCRATCH_1, (ULONG)(dma_pa >> 32));
        w32(a, REG_SCRATCH_2, len);
        w32(a, REG_CPU_INT_EVENT, CPU_INTR_DOOR_BELL);

        BOOLEAN ack = FALSE;
        for (ULONG t = 0; t < 100000; t++) {
            if ((r32(a, REG_CPU_INT_STATUS) & CPU_INTR_DOOR_BELL) == 0) {
                ack = TRUE;
                break;
            }
            delay_us(10);
        }
        if (!ack) {
            a->last_err = 0x1003;
            break;
        }
        offset += txlen;
    }

    NdisFreeMemory(fw, fw_len, 0);
    if (!ok && offset < fw_len) return FALSE;

    /* Wait for FIRMWARE_READY_PCIE in SCRATCH_3 (up to 5s) */
    for (ULONG t = 0; t < 5000; t++) {
        if (r32(a, REG_SCRATCH_3) == FIRMWARE_READY_PCIE) {
            a->fw_loaded = 1;
            return TRUE;
        }
        delay_us(1000);
    }
    a->last_err = 0x1004;
    return FALSE;
}

/* ---- ADMA Queue Initialization (wlan_init_adma) ------------------------------ */
static VOID iw620_init_adma_q(PWIFI_ADAPTER a, ULONG q_addr, BOOLEAN h2d,
                              BOOLEAN dual_desc, ULONG64 pbase, USHORT size, BOOLEAN init)
{
    if (init) {
        ULONG imap = 0;
        if (dual_desc) imap = h2d ? DEST_INT_TO_DEVICE : DEST_INT_TO_HOST;
        w32(a, q_addr + ADMA_INT_MAPPING, imap);
    }

    if (h2d) {
        w32(a, q_addr + ADMA_SRC_LOW, (ULONG)(pbase & 0xFFFFFFFFULL));
        w32(a, q_addr + ADMA_SRC_HIGH, (ULONG)(pbase >> 32));
        if (init) {
            w32(a, q_addr + ADMA_SRC_INT_STAT_MASK, DEF_ADMA_INT_MASK);
            w32(a, q_addr + ADMA_SRC_INT_MASK, DEF_ADMA_INT_MASK);
        }
    } else {
        w32(a, q_addr + ADMA_DST_LOW, (ULONG)(pbase & 0xFFFFFFFFULL));
        w32(a, q_addr + ADMA_DST_HIGH, (ULONG)(pbase >> 32));
        if (init && dual_desc) {
            w32(a, q_addr + ADMA_DST_INT_STAT_MASK, DEF_ADMA_INT_MASK);
            w32(a, q_addr + ADMA_DST_INT_MASK, DEF_ADMA_INT_MASK);
        }
    }

    if (init) {
        ULONG cfg2 = r32(a, q_addr + ADMA_DMA_CFG2);
        cfg2 &= ~(ADMA_SRC_BYPASS_EN | ADMA_DST_BYPASS_EN |
                  ADMA_MSI_SRC_BYPASS_EN | ADMA_MSI_DST_BYPASS_EN |
                  ADMA_MSI_LEGACY_EN | (1u << 18) | (1u << 20));
        if (dual_desc) {
            if (h2d) {
                cfg2 |= ADMA_SRC_BYPASS_EN | ADMA_MSI_SRC_BYPASS_EN;
            } else {
                ULONG cfg3 = r32(a, q_addr + ADMA_DMA_CFG3);
                w32(a, q_addr + ADMA_DMA_CFG3, cfg3 | ADMA_Q_PTR_CLR);
                cfg2 |= ADMA_DST_BYPASS_EN | ADMA_MSI_DST_BYPASS_EN;
            }
        } else {
            cfg2 |= h2d ? ADMA_SRC_ADDR_IS_HOST : ADMA_DST_ADDR_IS_HOST;
        }
        cfg2 |= ADMA_MSI_LEGACY_EN;
        w32(a, q_addr + ADMA_DMA_CFG2, cfg2);
    }

    ULONG cfg = r32(a, q_addr + ADMA_DMA_CFG);
    if (h2d) {
        if (dual_desc) {
            cfg &= ~(0x0004u | 0x0003u | 0x0F00u | 0xFFFF0000u);
            cfg |= ((ULONG)size << 8);
        } else {
            cfg &= ~(0x0004u | 0x0003u | 0x0F00u | 0xF000u | 0xFFFF0000u);
            cfg |= ((ULONG)size << 16);
        }
    } else {
        if (dual_desc) {
            cfg &= ~(0x0004u | 0x0003u | 0xF000u | 0xFFFF0000u);
            cfg |= ((ULONG)size << 12);
        } else {
            cfg &= ~(0x0004u | 0x0003u | 0x0F00u | 0xF000u);
        }
    }
    cfg |= (dual_desc ? DMA_MODE_DUAL_DESC : DMA_MODE_DIRECT);
    w32(a, q_addr + ADMA_DMA_CFG, cfg);

    if (q_addr == ADMA_CHAN2_Q0 && !init) {
        w32(a, q_addr + ADMA_SRC_RW_PTR, 1);
    }
}

static VOID iw620_setup_rings(PWIFI_ADAPTER a) {
    RtlZeroMemory(a->tx_ring, TX_RING_SIZE * sizeof(ADMA_DESC));
    RtlZeroMemory(a->rx_ring, RX_RING_SIZE * sizeof(ADMA_DESC));
    RtlZeroMemory(a->evt_ring, EVT_RING_SIZE * sizeof(ADMA_DESC));

    for (ULONG i = 0; i < RX_RING_SIZE; i++) {
        a->rx_ring[i].paddr = (ULONG64)a->rx_pool_pa.QuadPart + (ULONG64)i * RX_BUF_STRIDE;
        a->rx_ring[i].len = (USHORT)RX_BUF_STRIDE;
        a->rx_ring[i].pkt_size = 0;
        a->rx_ring[i].flags = ADMA_BD_FLAG_INT_EN | ADMA_BD_FLAG_DST_HOST;
    }
    for (ULONG i = 0; i < EVT_RING_SIZE; i++) {
        a->evt_ring[i].paddr = (ULONG64)a->evt_pool_pa.QuadPart + (ULONG64)i * EVT_BUF_STRIDE;
        a->evt_ring[i].len = (USHORT)EVT_BUF_STRIDE;
        a->evt_ring[i].pkt_size = 0;
        a->evt_ring[i].flags = ADMA_BD_FLAG_INT_EN | ADMA_BD_FLAG_DST_HOST;
    }

    a->tx_wr = 0; a->tx_rd = 0;
    a->rx_rd = 0; a->rx_wr = RX_RING_SIZE;
    a->evt_rd = 0; a->evt_wr = EVT_RING_SIZE;

    iw620_init_adma_q(a, ADMA_CHAN0_Q0, TRUE,  TRUE,  (ULONG64)a->tx_ring_pa.QuadPart,  TX_RING_BITS,  TRUE);
    iw620_init_adma_q(a, ADMA_CHAN1_Q0, FALSE, TRUE,  (ULONG64)a->rx_ring_pa.QuadPart,  RX_RING_BITS,  TRUE);
    iw620_init_adma_q(a, ADMA_CHAN1_Q1, FALSE, TRUE,  (ULONG64)a->evt_ring_pa.QuadPart, EVT_RING_BITS, TRUE);
    iw620_init_adma_q(a, ADMA_CHAN2_Q0, TRUE,  FALSE, (ULONG64)a->cmd_buf_pa.QuadPart, CMD_BUF_SIZE,  TRUE);
    iw620_init_adma_q(a, ADMA_CHAN2_Q1, FALSE, FALSE, (ULONG64)a->cmdrsp_buf_pa.QuadPart, CMD_BUF_SIZE, TRUE);

    /* Arm RX and Event rings (full ring posted: wrptr = ring_size, 13-bit wrap counter) */
    w32(a, ADMA_CHAN1_Q0 + ADMA_DST_RW_PTR, a->rx_wr);
    w32(a, ADMA_CHAN1_Q1 + ADMA_DST_RW_PTR, a->evt_wr);

    /* Enable status mask for polling (keep host IRQ mask masked since we poll) */
    w32(a, REG_HOST_INT_CLR_SEL, 0);
    w32(a, REG_HOST_INT_STAT_MASK, ADMA_HOST_INTR_ALL);
    w32(a, REG_HOST_INT_MASK, 0);
    w32(a, REG_DRV_READY, DRV_READY_MAGIC);
}

/* ---- Synchronous Host Command execution -------------------------------------- */
static BOOLEAN iw620_exec_cmd(PWIFI_ADAPTER a, USHORT cmd_id, const void *body, USHORT body_len,
                              void *rsp_body, USHORT *rsp_body_len, ULONG timeout_ms)
{
    USHORT cmd_size = (USHORT)(sizeof(HOST_CMD_HDR) + body_len);
    USHORT total_len = (USHORT)(sizeof(PCIE_IF_HDR) + cmd_size);
    if (total_len > CMD_BUF_SIZE) return FALSE;

    /* v1.0.9.2: only one command (OID path or poll-timer diagnostic) may own the shared cmd/rsp
       buffers + ADMA ch2 at a time. A loser just skips its call; never blocks (no bugcheck risk). */
    if (a->fw_hung) { a->last_err = 0x5000u | cmd_id; return FALSE; }   /* v1.0.18: no commands into a hung firmware */
    if (InterlockedCompareExchange(&a->cmd_busy, 1, 0) != 0) { a->last_err = 0x4000u | cmd_id; return FALSE; }

    RtlZeroMemory(a->cmd_buf, total_len);
    RtlZeroMemory(a->cmdrsp_buf, CMD_BUF_SIZE);

    PCIE_IF_HDR *ifh = (PCIE_IF_HDR *)a->cmd_buf;
    ifh->len = total_len;
    ifh->type = MLAN_TYPE_CMD;

    HOST_CMD_HDR *hdr = (HOST_CMD_HDR *)(a->cmd_buf + sizeof(PCIE_IF_HDR));
    hdr->command = cmd_id;
    hdr->size = cmd_size;
    /* v1.0.28: seq_num = sequence (bits 7:0) | BSS number (11:8) | BSS type (15:12), mlan HostCmd_SET_SEQ_NO_BSS_INFO. The raw
       counter went in here: command 256 carried BSS number 1 - an interface that does not exist - and the firmware stopped
       answering (in every such hang CmdOk was 254/255 when the first command timed out, after 9 reconnects or 10-30 min of rate
       queries). Station = BSS 0, type 0. */
    hdr->seq_num = (USHORT)(++a->cmd_seq & 0x00FFu);
    hdr->result = 0;
    if (body && body_len) {
        RtlCopyMemory(a->cmd_buf + sizeof(PCIE_IF_HDR) + sizeof(HOST_CMD_HDR), body, body_len);
    }

    /* v1.0.19: the previous command timed out - its answer may still come. Never re-arm the queues under it: wait for the late
     * CMD_DONE first (PASSIVE only), consume it, then go on; if it never comes the firmware is not answering. */
    if (a->cmd_stale) {
        BOOLEAN late = FALSE;
        if (KeGetCurrentIrql() == PASSIVE_LEVEL) {
            for (ULONG i = 0; i < 50000 && !late; i++) {   /* 50000 x 100 us = 5 s */
                if (r32(a, REG_HOST_INT_STATUS) & ADMA_INT_CMD_DONE) late = TRUE; else delay_us(100);
            }
        }
        if (!late) {
            InterlockedIncrement(&a->stale_skip); a->last_err = 0x6000u | cmd_id;
            if (KeGetCurrentIrql() == PASSIVE_LEVEL) {   /* waited 5 s in vain: counts like a timeout */
                InterlockedIncrement(&a->cmd_to);
                if (InterlockedIncrement(&a->consec_to) >= 3 && a->hw_ready && !a->fw_hung) { a->hung_t = KeQueryInterruptTime(); InterlockedExchange(&a->fw_hung, 1); }
            }
            InterlockedExchange(&a->diag_dirty, 1);
            InterlockedExchange(&a->cmd_busy, 0);
            return FALSE;
        }
        w32(a, REG_HOST_INT_STATUS, ~ADMA_INT_CMD_DONE);
        w32(a, ADMA_CHAN2_Q1 + ADMA_DST_INT_STATUS, DEF_ADMA_INT_MASK);
        InterlockedExchange(&a->cmd_stale, 0); InterlockedIncrement(&a->late_done); InterlockedExchange(&a->consec_to, 0);
        InterlockedExchange(&a->diag_dirty, 1);
    }

    /* Clear any stale CMD_DONE status (REG_HOST_INT_STATUS is write-0-to-clear on IW620) */
    w32(a, REG_HOST_INT_STATUS, ~(ADMA_INT_CMD_DONE | ADMA_INT_CMD_DNLD));
    w32(a, ADMA_CHAN2_Q1 + ADMA_DST_INT_STATUS, DEF_ADMA_INT_MASK);

    /* Arm response buffer and trigger direct ADMA command */
    iw620_init_adma_q(a, ADMA_CHAN2_Q1, FALSE, FALSE, (ULONG64)a->cmdrsp_buf_pa.QuadPart, CMD_BUF_SIZE, FALSE);
    iw620_init_adma_q(a, ADMA_CHAN2_Q0, TRUE,  FALSE, (ULONG64)a->cmd_buf_pa.QuadPart, total_len, FALSE);

    /* Poll for CMD_DONE */
    ULONG polls = timeout_ms * 10;
    BOOLEAN got = FALSE;
    for (ULONG i = 0; i < polls; i++) {
        ULONG st = r32(a, REG_HOST_INT_STATUS);
        if (st & ADMA_INT_CMD_DONE) {
            w32(a, REG_HOST_INT_STATUS, ~st);
            w32(a, ADMA_CHAN2_Q1 + ADMA_DST_INT_STATUS, DEF_ADMA_INT_MASK);
            got = TRUE;
            break;
        }
        delay_us(100);
    }
    if (!got) {
        a->last_err = 0x2000u | cmd_id;
        InterlockedExchange(&a->cmd_stale, 1);   /* v1.0.19: its answer may still come - the next command waits for it */
        InterlockedIncrement(&a->cmd_to);
        if (a->first_to_t == 0 && a->hw_ready) {   /* v1.0.18: what the firmware did last before it stopped */
            a->first_to_t = KeQueryInterruptTime(); a->first_to_cmd = cmd_id; a->first_to_prev_cmd = a->last_ok_cmd;
            a->first_to_scr3 = r32(a, REG_SCRATCH_3); a->first_to_stuck = r32(a, 0x1C80);
        }
        if (InterlockedIncrement(&a->consec_to) >= 3 && a->hw_ready && !a->fw_hung) { a->hung_t = KeQueryInterruptTime(); InterlockedExchange(&a->fw_hung, 1); }
        InterlockedExchange(&a->diag_dirty, 1);
        InterlockedExchange(&a->cmd_busy, 0);
        return FALSE;
    }

    HOST_CMD_HDR *rhdr = (HOST_CMD_HDR *)(a->cmdrsp_buf + sizeof(PCIE_IF_HDR));
    InterlockedExchange(&a->consec_to, 0);   /* v1.0.18: any answer means the firmware runs */
    if ((rhdr->command & 0x7FFFu) != cmd_id || rhdr->result != 0) {
        InterlockedIncrement(&a->cmd_err);
        a->last_err = 0x3000u | (rhdr->result & 0xFFu);
        InterlockedExchange(&a->cmd_busy, 0);
        return FALSE;
    }

    if (rsp_body && rsp_body_len) {
        USHORT avail = (rhdr->size > sizeof(HOST_CMD_HDR)) ? (USHORT)(rhdr->size - sizeof(HOST_CMD_HDR)) : 0;
        USHORT copy = (avail < *rsp_body_len) ? avail : *rsp_body_len;
        if (copy) RtlCopyMemory(rsp_body, a->cmdrsp_buf + sizeof(PCIE_IF_HDR) + sizeof(HOST_CMD_HDR), copy);
        *rsp_body_len = copy;
    }
    InterlockedIncrement(&a->cmd_ok); a->last_ok_cmd = cmd_id; a->last_ok_t = KeQueryInterruptTime();
    InterlockedExchange(&a->cmd_busy, 0);
    return TRUE;
}

/* v1.0.18: firmware health into Parameters (PASSIVE only: scan OID, CheckForHang) */
static VOID iw620_diag_flush(PWIFI_ADAPTER a) {
    if (KeGetCurrentIrql() != PASSIVE_LEVEL || !InterlockedExchange(&a->diag_dirty, 0)) return;
    ULONG64 i0 = a->init_t;
    diag_write_dword(L"CmdOk", (ULONG)a->cmd_ok);
    diag_write_dword(L"CmdTimeouts", (ULONG)a->cmd_to);
    diag_write_dword(L"CmdErrors", (ULONG)a->cmd_err);
    diag_write_dword(L"ConsecTimeouts", (ULONG)a->consec_to);
    diag_write_dword(L"ScanOk", (ULONG)a->scan_ok);
    diag_write_dword(L"EvtCount", (ULONG)a->evt_count);
    diag_write_dword(L"InitSec", secs(i0));
    diag_write_dword(L"LastOkCmd", a->last_ok_cmd);
    diag_write_dword(L"LastOkAfterInitSec", a->last_ok_t > i0 ? secs(a->last_ok_t - i0) : 0);
    if (a->first_to_t) {
        diag_write_dword(L"FirstTimeoutCmd", a->first_to_cmd);
        diag_write_dword(L"FirstTimeoutAfterInitSec", a->first_to_t > i0 ? secs(a->first_to_t - i0) : 0);
        diag_write_dword(L"FirstTimeoutPrevCmd", a->first_to_prev_cmd);
        diag_write_dword(L"FirstTimeoutScratch3", a->first_to_scr3);
        diag_write_dword(L"FirstTimeoutStuck", a->first_to_stuck);
    }
    diag_write_dword(L"FwHung", a->fw_hung ? 1u : 0u);
    diag_write_dword(L"ScanCmdMaxMs", a->scan_cmd_max_ms);
    diag_write_dword(L"LateDone", (ULONG)a->late_done);
    diag_write_dword(L"StaleSkip", (ULONG)a->stale_skip);
    if (a->fw_hung) diag_write_dword(L"FwHungAfterInitSec", a->hung_t > i0 ? secs(a->hung_t - i0) : 0);
    diag_write_binary(L"EvtLast", a->evt_last, sizeof(a->evt_last));
    diag_write_dword(L"EvtMaxLen", a->evt_max_len);
    diag_write_dword(L"RxPolls", a->rx_polls); diag_write_dword(L"RxFrames", a->rx_frames); diag_write_dword(L"RxMaxAvail", a->rx_max_avail);
    diag_write_dword(L"RxRingFull", a->rx_full); diag_write_dword(L"PollGapMaxUs", a->poll_gap_max_us);   /* v1.0.24 */
    diag_write_dword(L"RxAmsdu", a->rx_amsdu); diag_write_dword(L"RxAmsduSub", a->rx_amsdu_sub); diag_write_dword(L"RxAmsduBad", a->rx_amsdu_bad);   /* v1.0.29 */
    diag_write_dword(L"RxAmsduDrop", a->rx_amsdu_drop);
    diag_write_dword(L"ReordOutOfOrder", a->reord_ooo); diag_write_dword(L"ReordDup", a->reord_dup); diag_write_dword(L"ReordOld", a->reord_old);   /* v1.0.25 */
    diag_write_dword(L"ReordFlush", a->reord_flush); diag_write_dword(L"ReordBar", a->reord_bar); diag_write_dword(L"ReordNoBuf", a->reord_nobuf);
    diag_write_dword(L"ReordHeldMax", a->reord_held_max); diag_write_dword(L"DelbaCount", a->delba_count);
    diag_write_dword(L"ReordWin0", a->reord[0].active ? a->reord[0].win : 0u);
    diag_write_dword(L"EvtPollClash", (ULONG)a->evt_clash);
    diag_write_dword(L"AddbaWinReq", a->addba_win_req);   /* v1.0.26 */
    diag_write_dword(L"LinkLost", a->link_lost);   /* v1.0.27 */
    diag_write_dword(L"LinkDead", a->link_dead);   /* v1.0.30 */
    if (a->fw_dbg_len) diag_write_binary(L"FwDebugLast", a->fw_dbg, a->fw_dbg_len);
}

static BOOLEAN iw620_hw_init(PWIFI_ADAPTER a) {
    a->hw_rev = r32(a, REG_REV_ID);
    diag_write_dword(L"HwRev", a->hw_rev);

    if (!iw620_download_fw(a)) {
        diag_write_dword(L"Stage", 1);
        diag_write_dword(L"LastErr", a->last_err);
        return FALSE;
    }
    diag_write_dword(L"Stage", 2);

    iw620_setup_rings(a);
    diag_write_dword(L"Stage", 3);

    /* 1. CMD_FUNC_INIT (IW620 initializes ADMA rings via MMIO directly, no CMD_PCIE_ADMA_INIT) */
    if (!iw620_exec_cmd(a, CMD_FUNC_INIT, NULL, 0, NULL, NULL, 1000)) {
        diag_write_dword(L"Stage", 4);
        diag_write_dword(L"LastErr", a->last_err);
        /* Continue anyway: some FW revisions return 0 or already-initialized */
    }
    /* Sync TX ptr & re-arm RX/Event write pointers after CMD_FUNC_INIT */
    {
        ULONG hw_tx_rd = (r32(a, ADMA_CHAN0_Q0 + ADMA_SRC_RW_PTR) >> 16) & 0x1FFFu;
        a->tx_wr = hw_tx_rd;
        a->tx_rd = hw_tx_rd;
        w32(a, ADMA_CHAN0_Q0 + ADMA_SRC_RW_PTR, a->tx_wr);
    }
    w32(a, ADMA_CHAN1_Q0 + ADMA_DST_RW_PTR, a->rx_wr);
    w32(a, ADMA_CHAN1_Q1 + ADMA_DST_RW_PTR, a->evt_wr);

    /* 2. CMD_GET_HW_SPEC -> real MAC address + 11n/11ac/11ax capabilities (retry up to 3x for clean hot-reload) */
    UCHAR spec_buf[1024];
    CMD_GET_HW_SPEC_BODY spec;
    USHORT spec_len = sizeof(spec_buf);
    BOOLEAN got_spec = FALSE;
    for (int tries = 0; tries < 3; tries++) {
        spec_len = sizeof(spec_buf);
        RtlZeroMemory(spec_buf, sizeof(spec_buf));
        if (iw620_exec_cmd(a, CMD_GET_HW_SPEC, spec_buf, sizeof(CMD_GET_HW_SPEC_BODY), spec_buf, &spec_len, 1000)) {
            got_spec = TRUE;
            break;
        }
        w32(a, REG_HOST_INT_STATUS, 0);
        delay_us(20000);
    }
    if (!got_spec) {
        /* v1.0.8: the reused firmware's command engine is wedged - GET_HW_SPEC timed out (health "step5 / 0x2003").
           The IW620 cannot be reset from the driver (no FLR; CMD_FUNC_SHUTDOWN leaves the core down), so re-arm the
           command rings and re-issue CMD_FUNC_INIT once, then try GET_HW_SPEC again with longer timeouts. This resyncs
           a desynced ADMA command ring without a chip reset. It runs ONLY after the adapter already failed, so it can
           never make a working adapter worse; worst case it stays failed exactly as before. A full recovery of a truly
           hung firmware still needs a cold boot (PSWloader re-extracts the firmware from GameOS). */
        diag_write_dword(L"Stage", 5);
        diag_write_dword(L"LastErr", a->last_err);
        iw620_setup_rings(a);
        (void)iw620_exec_cmd(a, CMD_FUNC_INIT, NULL, 0, NULL, NULL, 1000);
        {
            ULONG hw_tx_rd = (r32(a, ADMA_CHAN0_Q0 + ADMA_SRC_RW_PTR) >> 16) & 0x1FFFu;
            a->tx_wr = hw_tx_rd; a->tx_rd = hw_tx_rd; w32(a, ADMA_CHAN0_Q0 + ADMA_SRC_RW_PTR, a->tx_wr);
        }
        w32(a, ADMA_CHAN1_Q0 + ADMA_DST_RW_PTR, a->rx_wr);
        w32(a, ADMA_CHAN1_Q1 + ADMA_DST_RW_PTR, a->evt_wr);
        for (int tries = 0; tries < 4 && !got_spec; tries++) {
            spec_len = sizeof(spec_buf); RtlZeroMemory(spec_buf, sizeof(spec_buf));
            if (iw620_exec_cmd(a, CMD_GET_HW_SPEC, spec_buf, sizeof(CMD_GET_HW_SPEC_BODY), spec_buf, &spec_len, 1500)) { got_spec = TRUE; break; }
            w32(a, REG_HOST_INT_STATUS, 0); delay_us(50000);
        }
        if (!got_spec) {
            diag_write_dword(L"Stage", 5);
            diag_write_dword(L"LastErr", a->last_err);
            diag_write_dword(L"HwSpecRecovery", 0);   /* recovery tried, firmware still wedged -> cold boot needed */
            return FALSE;
        }
        diag_write_dword(L"HwSpecRecovery", 1);        /* recovered a wedged command engine without a reboot */
    }
    RtlZeroMemory(&spec, sizeof(spec));
    RtlCopyMemory(&spec, spec_buf, (spec_len < sizeof(spec)) ? spec_len : sizeof(spec));
    RtlCopyMemory(a->perm_mac, spec.permanent_addr, 6);
    RtlCopyMemory(a->cur_mac, spec.permanent_addr, 6);
    a->dot_11n_dev_cap = spec.dot_11n_dev_cap;         /* v1.0.8: for the HT Capabilities IE (11n rates) */
    a->dev_mcs_support = spec.dev_mcs_support;
    a->dot_11ac_dev_cap = spec.dot_11ac_dev_cap;       /* v1.0.9.7: for VHT Capabilities IE (11ac 80 MHz) */
    a->dot_11ac_mcs_support = spec.dot_11ac_mcs_support;
    a->hw_he_cap_5g_len = 0;
    a->hw_he_cap_2g_len = 0;
    if (spec_len > sizeof(CMD_GET_HW_SPEC_BODY)) {
        USHORT off = sizeof(CMD_GET_HW_SPEC_BODY);
        while (off + sizeof(TLV_HDR) <= spec_len) {
            const TLV_HDR *th = (const TLV_HDR *)(spec_buf + off);
            USHORT total = (USHORT)(sizeof(TLV_HDR) + th->len);
            if (th->len == 0 || off + total > spec_len) break;
            if (th->type == TLV_TYPE_EXTENSION_ID && th->len >= 10 && total <= sizeof(a->hw_he_cap_5g)) {
                const UCHAR *eb = spec_buf + off + sizeof(TLV_HDR);
                if (eb[0] == EXT_ID_HE_CAP) {
                    /* eb[0]=ext_id, eb[1..6]=he_mac_cap[6], eb[7]=he_phy_cap[0] (bits 0..1 = 2.4G support) */
                    if (eb[7] & 0x03u) {
                        RtlCopyMemory(a->hw_he_cap_2g, spec_buf + off, total);
                        a->hw_he_cap_2g_len = total;
                    } else {
                        RtlCopyMemory(a->hw_he_cap_5g, spec_buf + off, total);
                        a->hw_he_cap_5g_len = total;
                    }
                }
            }
            off += total;
        }
    }
    diag_write_dword(L"Dot11nCap", spec.dot_11n_dev_cap);
    diag_write_dword(L"McsSupport", spec.dev_mcs_support);
    diag_write_dword(L"Dot11acCap", a->dot_11ac_dev_cap);
    diag_write_dword(L"Dot11acMcs", a->dot_11ac_mcs_support);
    diag_write_dword(L"HeCap5gLen", a->hw_he_cap_5g_len);
    diag_write_dword(L"HeCap2gLen", a->hw_he_cap_2g_len);
    diag_write_dword(L"MacLo", (ULONG)a->perm_mac[2] | ((ULONG)a->perm_mac[3] << 8) |
                               ((ULONG)a->perm_mac[4] << 16) | ((ULONG)a->perm_mac[5] << 24));
    diag_write_dword(L"MacHi", (ULONG)a->perm_mac[0] | ((ULONG)a->perm_mac[1] << 8));

    /* 3. CMD_MAC_CONTROL (RX + TX + Ethernet-II + All-Multicast) */
    CMD_MAC_CONTROL_BODY mc;
    mc.action = MAC_ACT_RX_ON | MAC_ACT_TX_ON | MAC_ACT_ETHERNETII_EN | MAC_ACT_ALL_MULTICAST;
    (VOID)iw620_exec_cmd(a, CMD_MAC_CONTROL, &mc, sizeof(mc), NULL, NULL, 1000);

    a->hw_ready = 1;
    a->init_t = KeQueryInterruptTime(); a->first_to_t = 0; InterlockedExchange(&a->consec_to, 0); InterlockedExchange(&a->fw_hung, 0);   /* v1.0.18 */
    InterlockedExchange(&a->diag_dirty, 1);
    diag_write_dword(L"Stage", 10);
    diag_write_dword(L"LastErr", 0);
    return TRUE;
}

/* ---- Scan & BSS Parsing ------------------------------------------------------ */
static VOID parse_scan_bss_list(PWIFI_ADAPTER a, const UCHAR *rsp, USHORT rsp_len) {
    if (rsp_len < sizeof(CMD_SCAN_RSP_HDR)) return;
    const CMD_SCAN_RSP_HDR *sh = (const CMD_SCAN_RSP_HDR *)rsp;
    const UCHAR *p = rsp + sizeof(CMD_SCAN_RSP_HDR);
    const UCHAR *end = rsp + sizeof(CMD_SCAN_RSP_HDR) + sh->bss_descript_size;
    if (end > rsp + rsp_len) end = rsp + rsp_len;

    for (ULONG s = 0; s < sh->number_of_sets && p + 2 <= end; s++) {
        USHORT bss_sz = *(const USHORT *)p;
        p += 2;
        if (bss_sz < 19 || p + bss_sz > end) break;
        const UCHAR *entry_end = p + bss_sz;

        UCHAR bssid[6];
        RtlCopyMemory(bssid, p, 6);
        LONG rssi = -(LONG)p[6];
        ULONG64 ts = *(const ULONG64 *)(p + 7);
        USHORT bcn = *(const USHORT *)(p + 15);
        USHORT cap = *(const USHORT *)(p + 17);
        const UCHAR *ies = p + 19;
        ULONG ie_len = (ULONG)(entry_end - ies);
        p = entry_end;

        /* Find existing or free slot */
        ULONG idx = MAX_BSS_ENTRIES;
        for (ULONG i = 0; i < a->bss_count; i++) {
            if (RtlEqualMemory(a->bss[i].bssid, bssid, 6)) { idx = i; break; }
        }
        if (idx == MAX_BSS_ENTRIES) {
            if (a->bss_count >= MAX_BSS_ENTRIES) continue;
            idx = a->bss_count++;
        }

        BSS_ENTRY *b = &a->bss[idx];
        RtlZeroMemory(b, sizeof(*b));
        RtlCopyMemory(b->bssid, bssid, 6);
        b->rssi = rssi;
        b->timestamp = ts;
        b->beacon_period = bcn ? bcn : 100;
        b->cap_info = cap;
        b->channel = 1;
        b->ie_len = (ie_len <= MAX_BSS_IE_BYTES) ? ie_len : MAX_BSS_IE_BYTES;
        if (b->ie_len) RtlCopyMemory(b->ie, ies, b->ie_len);

        /* Parse SSID (IE 0) and DS Channel (IE 3) */
        const UCHAR *ie = ies;
        while (ie + 2 <= ies + ie_len) {
            UCHAR id = ie[0], ilen = ie[1];
            if (ie + 2 + ilen > ies + ie_len) break;
            if (id == 0 && ilen <= 32) {
                b->ssid_len = ilen;
                if (ilen) RtlCopyMemory(b->ssid, ie + 2, ilen);
            } else if (id == 3 && ilen >= 1) {
                b->channel = ie[2];
            }
            ie += 2 + ilen;
        }
        b->freq_khz = chan_to_freq_khz(b->channel);
        b->phy_id = (b->channel > 14) ? 1 : 0;
        b->valid = TRUE;
    }
}

/* v1.0.9: ask the firmware for the live link RSSI (CMD_RSSI_INFO) and write it onto the connected BSS entry,
   so Windows shows the real signal bars. Before this the UI reported a stale scan-time value - a 300 Mbit/s
   HT link (strong signal) looked like 1 bar. Response body (mlan HostCmd_DS_802_11_RSSI_INFO_RSP): bcn_rssi_last
   (s16 dBm) at offset 14 (action, ndata, nbcn, data_rssi_last, data_nf_last, data_rssi_avg, data_nf_avg). */
static VOID iw620_update_connected_rssi(PWIFI_ADAPTER a) {
    if (!a->connected) return;
    UCHAR body[6];
    RtlZeroMemory(body, sizeof(body));          /* action = GET (0), ndata = 0, nbcn = 0 */
    UCHAR rsp[64];
    USHORT rlen = sizeof(rsp);
    if (!iw620_exec_cmd(a, CMD_RSSI_INFO, body, sizeof(body), rsp, &rlen, 1000)) return;
    if (rlen < 16) return;
    SHORT bcn_rssi_last = *(const SHORT *)(rsp + 14);
    if (bcn_rssi_last >= 0 || bcn_rssi_last < -120) return;   /* sanity: a real RSSI is a small negative dBm */
    a->conn_rssi = bcn_rssi_last;                             /* feeds the per-frame recv context -> connected bars */
    for (ULONG i = 0; i < a->bss_count; i++) {
        if (a->bss[i].valid && RtlEqualMemory(a->bss[i].bssid, a->assoc_bssid, 6)) {
            a->bss[i].rssi = bcn_rssi_last;
            break;
        }
    }
    diag_write_dword(L"ConnRssi", (ULONG)(LONG)bcn_rssi_last);
}

/* v1.0.24: transmit aggregation. The driver only answered the AP's Block Ack request (downlink); it never asked for one of
   its own, so the firmware sent every frame alone - also every TCP acknowledgement of a download (~6000 frames/s, each with
   its own channel access). That filled the air time: ~150-200 Mbit/s down at any PHY rate, the AP saw 10-23 % lost frames.
   Like mlan wlan_send_addba(): CMD_11N_ADDBA_REQ for TID 0 (all data goes out with priority 0), window 64, immediate Block
   Ack, no A-MSDU, no timeout. The answer (HostCmd_DS_11N_ADDBA_RSP) comes when the AP replied. PASSIVE only. */
static VOID iw620_tx_ba_setup(PWIFI_ADAPTER a) {
    if (!a->connected || a->tx_ba_done || a->tx_ba_tries >= 3) return;
    if (diag_read_dword(L"TxBa", 1) == 0) { a->tx_ba_tries = 3; diag_write_dword(L"TxBaDone", 0); return; }   /* v1.0.26: diagnostic switch */
    UCHAR req[14], rsp[16];
    USHORT rlen = sizeof(rsp);
    RtlZeroMemory(req, sizeof(req)); RtlZeroMemory(rsp, sizeof(rsp));
    RtlCopyMemory(req + 1, a->assoc_bssid, 6);                       /* peer_mac_addr */
    if (++a->tx_ba_tok == 0) a->tx_ba_tok = 1;
    req[7] = a->tx_ba_tok;                                           /* dialog_token */
    *(USHORT *)(req + 8)  = (USHORT)((0u << 2) | (64u << 6) | 0x2u); /* TID 0, window 64, immediate Block Ack */
    *(USHORT *)(req + 10) = 0xFFFFu;                                 /* block_ack_tmo: none */
    a->tx_ba_tries++;
    BOOLEAN ok = iw620_exec_cmd(a, CMD_11N_ADDBA_REQ, req, sizeof(req), rsp, &rlen, 2000);
    USHORT status = (ok && rlen >= 10) ? *(const USHORT *)(rsp + 8) : 0xFFFFu;   /* [0]result [1..6]mac [7]token [8..9]status [10..11]param */
    if (ok && rlen >= 12 && rsp[0] == 0 && status == 0) a->tx_ba_done = TRUE;
    diag_write_dword(L"TxBaTries", a->tx_ba_tries);
    diag_write_dword(L"TxBaResult", ok ? (((ULONG)rsp[0] << 16) | status) : (0x80000000u | a->last_err));
    diag_write_dword(L"TxBaParam", ok && rlen >= 12 ? *(const USHORT *)(rsp + 10) : 0);
    diag_write_dword(L"TxBaDone", a->tx_ba_done ? 1u : 0u);
    diag_write_dword(L"TxBaSsn", ok && rlen >= 16 ? *(const USHORT *)(rsp + 14) : 0xFFFFu);   /* v1.0.26 */
}

/* v1.0.9.2 DIAGNOSTIC (read-only): ask the firmware for the current PHY TX rate so we can tell
   whether the link is actually running 802.11n (HT) or has fallen back to legacy a/g.
   CMD_TX_RATE_QUERY (0x007F) response body: [0]=tx_rate index, [1]=tx_rate_info
   (bit0-1 format: 0=legacy,1=HT,2=VHT,3=HE; bit2-3 BW: 0=20,1=40,2=80; bit4 SGI), [2]=ext. */
static VOID iw620_update_tx_rate(PWIFI_ADAPTER a) {
    if (!a->connected) return;
    UCHAR body[4];
    RtlZeroMemory(body, sizeof(body));
    UCHAR rsp[16];
    USHORT rlen = sizeof(rsp);
    if (!iw620_exec_cmd(a, CMD_TX_RATE_QUERY, body, sizeof(body), rsp, &rlen, 300)) return;
    if (rlen < 2) return;
    diag_write_dword(L"TxRate", (ULONG)rsp[0]);
    diag_write_dword(L"TxRateInfo", (ULONG)rsp[1]);
    diag_write_dword(L"RxRate", (ULONG)a->last_rx_rate);          /* v1.0.9.5: downlink (AP->console) rate */
    diag_write_dword(L"RxRateInfo", (ULONG)a->last_rx_rate_info);
    diag_write_dword(L"AddbaCount", a->addba_count);
    diag_write_dword(L"AddbaOk", a->addba_ok);
    diag_write_dword(L"RxAmsduDrop", a->rx_amsdu_drop);
}

/* v1.0.9.7: enable full auto rate adaptation across Legacy + HT (MCS0-15) + VHT (2x2 MCS0-9) +
   HE (2x2 MCS0-11 when FW supports 11ax) via CMD_TX_RATE_CFG (0x00D6). */
static VOID iw620_set_auto_rate(PWIFI_ADAPTER a) {
    if (!a->connected) return;
    BOOLEAN has_he = (a->hw_he_cap_5g_len > 0 || a->hw_he_cap_2g_len > 0);
    UCHAR body[68];
    RtlZeroMemory(body, sizeof(body));
    USHORT *w = (USHORT *)body;
    USHORT pos = 0;
    w[pos++] = 1;        /* action = HostCmd_ACT_GEN_SET */
    w[pos++] = 0;        /* cfg_index */
    w[pos++] = 0x0153;   /* RateScope TLV type */
    w[pos++] = has_he ? 52 : 36; /* hr_dsss(2)+ofdm(2)+ht[8](16)+vht[8](16)[+he[8](16)] */
    w[pos++] = 0x000F;   /* hr_dsss_rate_bitmap: 1/2/5.5/11 Mbit/s */
    w[pos++] = 0x00FF;   /* ofdm_rate_bitmap: all legacy OFDM rates */
    w[pos++] = 0xFFFF;   /* ht_mcs_rate_bitmap[0]: MCS0-15 (2 spatial streams) */
    pos += 7;            /* ht_mcs[1..7] = 0 */
    w[pos++] = 0x03FF;   /* vht_mcs_rate_bitmap[0]: NSS1 MCS0-9 */
    w[pos++] = 0x03FF;   /* vht_mcs_rate_bitmap[1]: NSS2 MCS0-9 */
    pos += 6;            /* vht_mcs[2..7] = 0 */
    if (has_he) {
        w[pos++] = 0x0FFF; /* he_mcs_rate_bitmap[0]: NSS1 MCS0-11 */
        w[pos++] = 0x0FFF; /* he_mcs_rate_bitmap[1]: NSS2 MCS0-11 */
        pos += 6;          /* he_mcs[2..7] = 0 */
    }
    w[pos++] = 0x0151;   /* RateDropPattern TLV type */
    w[pos++] = 4;        /* RateDropPattern length: rate_drop_mode(4) */
    pos += 2;            /* rate_drop_mode = 0 */
    (VOID)iw620_exec_cmd(a, CMD_TX_RATE_CFG, body, (USHORT)(pos * 2), NULL, NULL, 500);
}

static VOID iw620_after_deauth(PWIFI_ADAPTER a);   /* v1.0.27, defined with the association code */
static VOID iw620_do_scan(PWIFI_ADAPTER a) {
    static const UCHAR ch24[] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 };
    static const UCHAR ch5[]  = { 36, 40, 44, 48, 149, 153, 157, 161 };
    UCHAR req[256];

    a->scan_count++;
    if (!a->hw_ready || a->connected) {
        /* Connected-state scan caching (matches ps5-iw620.patch stability workaround) */
        goto confirm;
    }

    a->bss_count = 0;
    if (a->fw_hung) { iw620_diag_flush(a); goto confirm; }   /* v1.0.18: answer at once, nothing to ask a hung firmware */
    /* v1.0.7: the scan runs inside OID_DOT11_SCAN_REQUEST, and NDIS resets the adapter when an OID takes longer than two
     * hang checks (2 x 4 s) - while disconnected Windows scans every minute, and slow or unanswered scan commands
     * (1.5 s timeout each, 10 commands) ran past that: "reset every minute" without a connection. The scan now stops
     * after the first command that fails and after a 4 s budget; SCAN_CONFIRM reports what was found so far. */
    ULONGLONG t0 = KeQueryInterruptTime();
    BOOLEAN stop = FALSE;
    /* Scan 2.4 GHz in batches of 2 channels, then 5 GHz */
    iw620_after_deauth(a);   /* v1.0.27 */
    for (int band = 0; band < 2 && !stop; band++) {
        const UCHAR *chlist = band == 0 ? ch24 : ch5;
        ULONG nch = band == 0 ? sizeof(ch24) : sizeof(ch5);
        for (ULONG off = 0; off < nch && !stop; off += 2) {   /* v1.0.6: 2 channels per command (was 4) */
            ULONG batch = (nch - off > 2) ? 2 : (nch - off);
            RtlZeroMemory(req, sizeof(req));
            CMD_SCAN_REQ_HDR *sh = (CMD_SCAN_REQ_HDR *)req;
            sh->bss_mode = 3; /* any */
            RtlFillMemory(sh->bssid, 6, 0xFF);
            USHORT pos = sizeof(CMD_SCAN_REQ_HDR);

            TLV_HDR *tlv = (TLV_HDR *)(req + pos);
            tlv->type = TLV_TYPE_CHANLIST;
            tlv->len = (USHORT)(batch * sizeof(CHAN_SCAN_PARAM));
            pos += sizeof(TLV_HDR);

            for (ULONG i = 0; i < batch; i++) {
                CHAN_SCAN_PARAM *cp = (CHAN_SCAN_PARAM *)(req + pos);
                cp->radio_type = (UCHAR)band;
                cp->chan_number = chlist[off + i];
                cp->scan_type = 0; /* active */
                cp->min_scan_time = 20;
                cp->max_scan_time = 80;
                pos += sizeof(CHAN_SCAN_PARAM);
            }

            USHORT rlen = sizeof(a->scan_rsp);
            ULONGLONG c0 = KeQueryInterruptTime();
            BOOLEAN cok = iw620_exec_cmd(a, CMD_802_11_SCAN, req, pos, a->scan_rsp, &rlen, 3000);   /* v1.0.19: 3 s (was 1 s) */
            if (cok) { ULONG ms = (ULONG)((KeQueryInterruptTime() - c0) / 10000ull); if (ms > a->scan_cmd_max_ms) a->scan_cmd_max_ms = ms; }
            if (cok) {
                parse_scan_bss_list(a, a->scan_rsp, rlen);
                if (band == 0 && off == 0) InterlockedIncrement(&a->scan_ok);   /* v1.0.18: scans whose first command was answered */
            } else stop = TRUE;
            if (KeQueryInterruptTime() - t0 > 100000000ull) stop = TRUE;   /* v1.0.19: 10 s in 100 ns units (was 4 s) */
        }
    }
    diag_write_dword(L"ScanMs", (ULONG)((KeQueryInterruptTime() - t0) / 10000ull));
    diag_write_dword(L"ScanStopped", stop ? 1u : 0u);
    diag_write_dword(L"ScanCount", a->scan_count);
    diag_write_dword(L"BssCount", a->bss_count);
    InterlockedExchange(&a->diag_dirty, 1); iw620_diag_flush(a);   /* v1.0.18 */

confirm:
    {
        NDIS_STATUS_INDICATION ind;
        NDIS_STATUS status = NDIS_STATUS_SUCCESS;
        RtlZeroMemory(&ind, sizeof(ind));
        ind.Header.Type = NDIS_OBJECT_TYPE_STATUS_INDICATION;
        ind.Header.Revision = NDIS_STATUS_INDICATION_REVISION_1;
        ind.Header.Size = NDIS_SIZEOF_STATUS_INDICATION_REVISION_1;
        ind.SourceHandle = a->handle;
        ind.StatusCode = NDIS_STATUS_DOT11_SCAN_CONFIRM;
        ind.StatusBuffer = &status;
        ind.StatusBufferSize = sizeof(status);
        NdisMIndicateStatusEx(a->handle, &ind);
    }
}

/* ---- Link & Association indications ------------------------------------------ */
static VOID indicate_link_state(PWIFI_ADAPTER a, BOOLEAN up) {
    NDIS_LINK_STATE ls;
    NDIS_STATUS_INDICATION ind;
    RtlZeroMemory(&ls, sizeof(ls));
    ls.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
    ls.Header.Revision = NDIS_LINK_STATE_REVISION_1;
    ls.Header.Size = NDIS_SIZEOF_LINK_STATE_REVISION_1;
    ls.MediaConnectState = up ? MediaConnectStateConnected : MediaConnectStateDisconnected;
    ls.MediaDuplexState = MediaDuplexStateHalf;
    ULONG64 spd = a->link_speed_bps ? a->link_speed_bps : 300000000ULL;
    ls.XmitLinkSpeed = up ? spd : NDIS_LINK_SPEED_UNKNOWN;
    ls.RcvLinkSpeed  = up ? spd : NDIS_LINK_SPEED_UNKNOWN;

    RtlZeroMemory(&ind, sizeof(ind));
    ind.Header.Type = NDIS_OBJECT_TYPE_STATUS_INDICATION;
    ind.Header.Revision = NDIS_STATUS_INDICATION_REVISION_1;
    ind.Header.Size = NDIS_SIZEOF_STATUS_INDICATION_REVISION_1;
    ind.SourceHandle = a->handle;
    ind.StatusCode = NDIS_STATUS_LINK_STATE;
    ind.StatusBuffer = &ls;
    ind.StatusBufferSize = sizeof(ls);
    NdisMIndicateStatusEx(a->handle, &ind);
}

static VOID iw620_poll_events(PWIFI_ADAPTER a);

/* v1.0.27: the firmware needs time after a DEAUTH (it leaves the channel and reports MULTI_CHAN_INFO). An
   ASSOCIATE that follows a DEAUTH at once can stay unanswered for good - the firmware is gone until a cold start, about one
   connect in ten. Wait until 300 ms have passed since the last DEAUTH and take the events meanwhile (PASSIVE: sleeps). */
static VOID iw620_after_deauth(PWIFI_ADAPTER a) {
    for (ULONG i = 0; i < 40 && a->deauth_t && KeQueryInterruptTime() - a->deauth_t < 3000000ull; i++) {
        if (KeGetCurrentIrql() == PASSIVE_LEVEL) NdisMSleep(10000); else delay_us(10000);
        iw620_poll_events(a);
    }
}

/* Own RSN IE for the association: the AP's group cipher, exactly one pairwise
 * cipher (CCMP) and one AKM, no capabilities. Windows' supplicant repeats the
 * IE from the association request in 4-way message 2, so the same bytes go to
 * the firmware and into the association completion. Returns 0 if the AP has no
 * RSN IE with CCMP. */
static ULONG build_own_rsn_ie(const BSS_ENTRY *t, DOT11_AUTH_ALGORITHM algo, UCHAR *out) {
    static const UCHAR oui[3] = { 0x00, 0x0F, 0xAC };
    const UCHAR *ie = t->ie, *end = t->ie + t->ie_len;
    if (algo != DOT11_AUTH_ALGO_RSNA_PSK && algo != DOT11_AUTH_ALGO_RSNA) return 0;
    while (ie + 2 <= end) {
        UCHAR id = ie[0], len = ie[1];
        if (ie + 2 + len > end) return 0;
        if (id == 0x30) {
            const UCHAR *b = ie + 2, *e = b + len;
            if (len < 8 || b[0] != 1 || b[1] != 0) return 0;
            const UCHAR *group = b + 2;
            const UCHAR *q = b + 6;
            if (q + 2 > e) return 0;
            USHORT n = (USHORT)(q[0] | (q[1] << 8)); q += 2;
            BOOLEAN ccmp = FALSE;
            for (USHORT i = 0; i < n; i++, q += 4) {
                if (q + 4 > e) return 0;
                if (RtlEqualMemory(q, oui, 3) && q[3] == 4) ccmp = TRUE;
            }
            if (!ccmp) return 0;
            out[0] = 0x30; out[1] = 20;
            out[2] = 1; out[3] = 0;
            RtlCopyMemory(out + 4, group, 4);
            out[8] = 1; out[9] = 0; RtlCopyMemory(out + 10, oui, 3); out[13] = 4;
            out[14] = 1; out[15] = 0; RtlCopyMemory(out + 16, oui, 3);
            out[19] = (algo == DOT11_AUTH_ALGO_RSNA_PSK) ? 2 : 1;
            out[20] = 0; out[21] = 0;
            return 22;
        }
        ie += 2 + len;
    }
    return 0;
}

/* Length of the leading run of complete IEs (a cut beacon may end mid-IE). */
static ULONG whole_ies_len(const UCHAR *ie, ULONG len) {
    ULONG pos = 0;
    while (pos + 2 <= len && pos + 2u + ie[pos + 1] <= len) pos += 2u + ie[pos + 1];
    return pos;
}

static BOOLEAN bss_has_ie(const BSS_ENTRY *b, UCHAR target_id) {
    const UCHAR *ie = b->ie, *end = b->ie + b->ie_len;
    while (ie + 2 <= end) {
        UCHAR id = ie[0], len = ie[1];
        if (ie + 2 + len > end) break;
        if (id == target_id) return TRUE;
        ie += 2 + len;
    }
    return FALSE;
}

static BOOLEAN bss_has_ext_ie(const BSS_ENTRY *b, UCHAR ext_id) {
    const UCHAR *ie = b->ie, *end = b->ie + b->ie_len;
    while (ie + 2 <= end) {
        UCHAR id = ie[0], len = ie[1];
        if (ie + 2 + len > end) break;
        if (id == 255 && len >= 1 && ie[2] == ext_id) return TRUE;
        ie += 2 + len;
    }
    return FALSE;
}

static VOID iw620_do_connect(PWIFI_ADAPTER a) {
    /* Locate matching BSS from scan cache; prefer 5 GHz (channel > 14) whenever signal is usable (>= -75 dBm) */
    BSS_ENTRY *target = NULL;
    BSS_ENTRY *best5 = NULL;
    for (ULONG i = 0; i < a->bss_count; i++) {
        if (a->bss[i].valid && a->bss[i].ssid_len == a->desired_ssid_len &&
            RtlEqualMemory(a->bss[i].ssid, a->desired_ssid, a->desired_ssid_len)) {
            if (!target || a->bss[i].rssi > target->rssi) target = &a->bss[i];
            if (a->bss[i].channel > 14 && a->bss[i].rssi >= -75) {
                if (!best5 || a->bss[i].rssi > best5->rssi) best5 = &a->bss[i];
            }
        }
    }
    if (best5) target = best5;

    /* 1. CONNECTION_START */
    {
        DOT11_CONNECTION_START_PARAMETERS cs;
        NDIS_STATUS_INDICATION ind;
        RtlZeroMemory(&cs, sizeof(cs));
        cs.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
        cs.Header.Revision = DOT11_CONNECTION_START_PARAMETERS_REVISION_1;
        cs.Header.Size = sizeof(cs);
        cs.BSSType = dot11_BSS_type_infrastructure;
        RtlZeroMemory(&ind, sizeof(ind));
        ind.Header.Type = NDIS_OBJECT_TYPE_STATUS_INDICATION;
        ind.Header.Revision = NDIS_STATUS_INDICATION_REVISION_1;
        ind.Header.Size = NDIS_SIZEOF_STATUS_INDICATION_REVISION_1;
        ind.SourceHandle = a->handle;
        ind.StatusCode = NDIS_STATUS_DOT11_CONNECTION_START;
        ind.StatusBuffer = &cs;
        ind.StatusBufferSize = sizeof(cs);
        NdisMIndicateStatusEx(a->handle, &ind);
    }

    BOOLEAN ok = FALSE;
    UCHAR rsn_ie[22];
    ULONG rsn_len = 0;
    if (target && a->hw_ready) {
        /* 2. ASSOCIATION_START */
        {
            DOT11_ASSOCIATION_START_PARAMETERS as;
            NDIS_STATUS_INDICATION ind;
            RtlZeroMemory(&as, sizeof(as));
            as.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
            as.Header.Revision = DOT11_ASSOCIATION_START_PARAMETERS_REVISION_1;
            as.Header.Size = sizeof(as);
            as.SSID.uSSIDLength = target->ssid_len;
            RtlCopyMemory(as.SSID.ucSSID, target->ssid, target->ssid_len);
            RtlCopyMemory(as.MacAddr, target->bssid, 6);
            RtlZeroMemory(&ind, sizeof(ind));
            ind.Header.Type = NDIS_OBJECT_TYPE_STATUS_INDICATION;
            ind.Header.Revision = NDIS_STATUS_INDICATION_REVISION_1;
            ind.Header.Size = NDIS_SIZEOF_STATUS_INDICATION_REVISION_1;
            ind.SourceHandle = a->handle;
            ind.StatusCode = NDIS_STATUS_DOT11_ASSOCIATION_START;
            ind.StatusBuffer = &as;
            ind.StatusBufferSize = sizeof(as);
            NdisMIndicateStatusEx(a->handle, &ind);
        }

        /* Build CMD_802_11_ASSOCIATE */
        UCHAR req[768];
        RtlZeroMemory(req, sizeof(req));
        CMD_ASSOC_REQ_HDR *ah = (CMD_ASSOC_REQ_HDR *)req;
        RtlCopyMemory(ah->peer_sta_addr, target->bssid, 6);
        ah->cap_info = target->cap_info;
        ah->listen_interval = 10;
        ah->beacon_period = target->beacon_period;
        ah->dtim_period = 1;
        USHORT pos = sizeof(CMD_ASSOC_REQ_HDR);

        /* SSID TLV */
        TLV_HDR *t = (TLV_HDR *)(req + pos);
        t->type = TLV_TYPE_SSID; t->len = (USHORT)target->ssid_len;
        pos += sizeof(TLV_HDR);
        RtlCopyMemory(req + pos, target->ssid, target->ssid_len);
        pos += (USHORT)target->ssid_len;

        /* PHY DS TLV */
        t = (TLV_HDR *)(req + pos);
        t->type = TLV_TYPE_PHY_DS; t->len = 1;
        pos += sizeof(TLV_HDR);
        req[pos++] = (UCHAR)target->channel;

        /* CF Param Set TLV (required by IW620 associate) */
        t = (TLV_HDR *)(req + pos);
        t->type = 0x0004u; t->len = 6;
        pos += sizeof(TLV_HDR);
        RtlZeroMemory(req + pos, 6);
        pos += 6;

        /* Supported Rates TLV (5 GHz OFDM vs 2.4 GHz CCK+OFDM) */
        static const UCHAR rates2g[] = { 0x82, 0x84, 0x8B, 0x96, 0x0C, 0x12, 0x18, 0x24, 0x30, 0x48, 0x60, 0x6C };
        static const UCHAR rates5g[] = { 0x8C, 0x12, 0x98, 0x24, 0xB0, 0x48, 0x60, 0x6C };
        const UCHAR *rbuf = (target->channel > 14) ? rates5g : rates2g;
        USHORT rsz = (target->channel > 14) ? sizeof(rates5g) : sizeof(rates2g);
        t = (TLV_HDR *)(req + pos);
        t->type = TLV_TYPE_RATES; t->len = rsz;
        pos += sizeof(TLV_HDR);
        RtlCopyMemory(req + pos, rbuf, rsz);
        pos += rsz;

        /* Auth Type TLV (0 = Open) */
        t = (TLV_HDR *)(req + pos);
        t->type = TLV_TYPE_AUTH_TYPE; t->len = 2;
        pos += sizeof(TLV_HDR);
        *(USHORT *)(req + pos) = 0;
        pos += 2;

        /* Channel List TLV (explicit band + channel for 2.4/5 GHz) */
        t = (TLV_HDR *)(req + pos);
        t->type = TLV_TYPE_CHANLIST; t->len = sizeof(CHAN_SCAN_PARAM);
        pos += sizeof(TLV_HDR);
        CHAN_SCAN_PARAM *cp = (CHAN_SCAN_PARAM *)(req + pos);
        RtlZeroMemory(cp, sizeof(*cp));
        cp->radio_type = (target->channel > 14) ? 1 : 0;
        cp->chan_number = (UCHAR)target->channel;
        pos += sizeof(CHAN_SCAN_PARAM);

        /* Own RSN IE (one pairwise cipher, one AKM); a copy of the beacon's
         * IE is invalid when the AP offers several AKMs or ciphers. */
        rsn_len = build_own_rsn_ie(target, a->auth_algo, rsn_ie);
        if (rsn_len && pos + sizeof(TLV_HDR) + rsn_len - 2 < sizeof(req)) {
            t = (TLV_HDR *)(req + pos);
            t->type = TLV_TYPE_RSN; t->len = (USHORT)(rsn_len - 2);
            pos += sizeof(TLV_HDR);
            RtlCopyMemory(req + pos, rsn_ie + 2, rsn_len - 2);
            pos += (USHORT)(rsn_len - 2);
        }

        /* v1.0.8: HT Capabilities TLV (type 45) so the IW620 associates at 802.11n rates instead of only
           802.11a/g (~24 Mbit/s before). Built from the device's 11n capability reported by GET_HW_SPEC,
           following mlan_11n.c wlan_fill_ht_cap_tlv. The firmware does the 11n PHY/aggregation; a legacy AP
           ignores the IE. Body = HTCap_t (26 B): ht_cap_info[2] ampdu_param[1] supported_mcs_set[16]
           ht_ext_cap[2] tx_bf_cap[4] asel[1]. */
        if (a->dot_11n_dev_cap && (USHORT)(pos + sizeof(TLV_HDR) + 26) <= sizeof(req)) {
            t = (TLV_HDR *)(req + pos);
            t->type = 45; t->len = 26;
            pos += sizeof(TLV_HDR);
            UCHAR *ht = req + pos;
            RtlZeroMemory(ht, 26);
            USHORT info = 0;
            if (a->dot_11n_dev_cap & (1u << 17)) info |= (1u << 1);   /* 40 MHz (SUPPCHANWIDTH) */
            /* v1.0.26: SM Power Save field (bits 3:2) as mlan wlan_fill_ht_cap_tlv does it. A chip with MIMO power save (dev cap
               bit 27) listens on one chain and switches the second one on when a burst starts: "dynamic" (1) makes the AP send an
               RTS before multi-stream frames. 1.0.22 said "disabled" (3) for every chip - the AP then started 2-stream bursts
               cold (10-25 % repeated frames, after a reconnect sometimes 10-15 s without any data and Windows reset the
               adapter). Only a chip without MIMO power save gets "disabled"; SmPsMode in Parameters overrides (0 static,
               1 dynamic, 3 disabled). */
            {
                ULONG smps = (a->dot_11n_dev_cap & (1u << 27)) ? 1u : 3u;
                ULONG ov = diag_read_dword(L"SmPsMode", 0xFFu);
                if (ov == 0 || ov == 1 || ov == 3) smps = ov;
                info |= (USHORT)(smps << 2);
                diag_write_dword(L"AssocSmPs", smps);
            }
            info |= (1u << 5);                                        /* Short GI 20 MHz */
            if (a->dot_11n_dev_cap & (1u << 17)) info |= (1u << 6);   /* Short GI 40 MHz */
            ht[0] = (UCHAR)(info & 0xFF); ht[1] = (UCHAR)(info >> 8);
            ht[2] = 0x03;                                             /* A-MPDU: 64K factor, no spacing */
            int rxmcs = a->dev_mcs_support & 0x0F;                    /* GET_RXMCSSUPP: number of MCS bytes */
            if (rxmcs < 1) rxmcs = 1;
            if (rxmcs > 16) rxmcs = 16;
            for (int i = 0; i < rxmcs; i++) ht[3 + i] = 0xFF;         /* supported_mcs_set */
            pos += 26;
            diag_write_dword(L"HtTlvRxMcs", (ULONG)rxmcs);
        }

        ULONG assoc_mode = 1; /* 1=HT, 2=VHT, 3=HE */
        /* v1.0.9.7: VHT Capabilities (type 191, 12 B) + Operating Mode Notification (type 199, 1 B)
           for 802.11ac 80 MHz 2x2 (up to 867 Mbps PHY) on 5 GHz when the AP advertises VHT. */
        if (target->channel > 14 && a->dot_11ac_dev_cap && bss_has_ie(target, 191) &&
            (USHORT)(pos + sizeof(TLV_HDR) + 12 + sizeof(TLV_HDR) + 1) <= sizeof(req)) {
            t = (TLV_HDR *)(req + pos);
            t->type = TLV_TYPE_VHT_CAP; t->len = 12;
            pos += sizeof(TLV_HDR);
            ULONG vcap = a->dot_11ac_dev_cap & ~((1u << 2) | (1u << 3)); /* max 80 MHz (clear 160/80+80 bits) */
            *(ULONG *)(req + pos)      = vcap;
            *(USHORT *)(req + pos + 4) = (USHORT)(a->dot_11ac_mcs_support & 0xFFFFu);         /* rx_mcs_map */
            *(USHORT *)(req + pos + 6) = 0;                                                   /* rx_max_rate */
            *(USHORT *)(req + pos + 8) = (USHORT)((a->dot_11ac_mcs_support >> 16) & 0xFFFFu); /* tx_mcs_map */
            *(USHORT *)(req + pos + 10) = 0;                                                  /* tx_max_rate */
            pos += 12;

            t = (TLV_HDR *)(req + pos);
            t->type = TLV_TYPE_OPER_MODE_NTF; t->len = 1;
            pos += sizeof(TLV_HDR);
            req[pos++] = 0x12u; /* 80 MHz (2) + 2 NSS ((2-1)<<4 = 0x10) */
            assoc_mode = 2;
        }

        /* v1.0.9.7: HE Capabilities TLV (type 255, ext_id 35) copied from GET_HW_SPEC for
           802.11ax Wi-Fi 6 80 MHz 2x2 (up to 1201 Mbps PHY) when both HW and AP support HE. */
        {
            const UCHAR *he_tlv = (target->channel > 14) ? a->hw_he_cap_5g : a->hw_he_cap_2g;
            USHORT he_len = (target->channel > 14) ? a->hw_he_cap_5g_len : a->hw_he_cap_2g_len;
            if (he_len >= sizeof(TLV_HDR) + 10 && bss_has_ext_ie(target, EXT_ID_HE_CAP) &&
                (USHORT)(pos + he_len) <= sizeof(req)) {
                RtlCopyMemory(req + pos, he_tlv, he_len);
                /* Clear 160 / 80+80 MHz bits in he_phy_cap[0] (offset: TLV_HDR(4) + ext_id(1) + mac_cap(6) = 11) */
                if (he_len > 11) req[pos + 11] &= (UCHAR)~((1u << 3) | (1u << 4));
                /* v1.0.23: hostapd took the console as non-HE ("he": false -> the AP sent VHT, 10 % lost frames).
                   The element size is checked against the PHY capabilities: with B55 "PPE Thresholds Present"
                   (he_phy_cap[6] bit 7, req offset 11 + 6) set, PPE bytes must follow the 80 MHz MCS set
                   (TLV_HDR 4 + ext_id 1 + mac 6 + phy 11 + mcs 4 = 26). The firmware's TLV ends there - clear B55. */
                if (he_len <= 26u && he_len > 17u) req[pos + 17] &= (UCHAR)~(1u << 7);
                diag_write_binary(L"AssocHeCap", req + pos, he_len);
                pos += he_len;
                assoc_mode = 3;
            }
        }
        diag_write_dword(L"AssocChannel", target->channel);
        diag_write_dword(L"AssocMode", assoc_mode);
        a->link_speed_bps = (assoc_mode == 3) ? 1201000000ULL :
                            (assoc_mode == 2) ?  866700000ULL : 300000000ULL;

        /* v1.0.9.8: WMM Information Element (type 221, 7 B: OUI 00:50:F2, type 2, subtype 0, ver 1, QoS 0).
           Required by IEEE 802.11n/ac/ax so the AP treats us as a QoS station and enables BlockAck /
           A-MPDU aggregation (without WMM IE, AddbaCount stayed 0 and downlink was capped at ~25 Mbit/s). */
        if ((USHORT)(pos + sizeof(TLV_HDR) + 7) <= sizeof(req)) {
            static const UCHAR wmm_ie[7] = { 0x00, 0x50, 0xF2, 0x02, 0x00, 0x01, 0x00 };
            t = (TLV_HDR *)(req + pos);
            t->type = 221u; t->len = 7;
            pos += sizeof(TLV_HDR);
            RtlCopyMemory(req + pos, wmm_ie, 7);
            pos += 7;
        }

        /* Clear any stale firmware STA/TX-queue state before associating.
           v1.0.27: only when the firmware may still be associated (after a driver start on a running firmware, or when the
           last association was not ended by a DEAUTH) - mlan never sends a DEAUTH to a firmware that is not connected. It went
           out before every connect; ASSOCIATE right behind it hung the firmware about one time in ten. */
        if (a->fw_assoc) {
            CMD_DEAUTH_BODY d;
            RtlCopyMemory(d.mac_addr, target->bssid, 6);
            d.reason_code = 3;
            (VOID)iw620_exec_cmd(a, CMD_802_11_DEAUTH, &d, sizeof(d), NULL, NULL, 500);
            a->fw_assoc = FALSE; a->deauth_t = KeQueryInterruptTime();
        }
        iw620_after_deauth(a);

        CMD_ASSOC_RSP_HDR arsp;
        USHORT rlen = sizeof(arsp);
        RtlZeroMemory(&arsp, sizeof(arsp));
        for (ULONG t = 0; t < 8; t++) InterlockedExchange(&a->ba_new[t], 0);   /* v1.0.25: sessions of the old association */
        InterlockedExchange(&a->ba_del, 0); InterlockedExchange(&a->reord_reset, 1);
        BOOLEAN assoc_cmd_ok = iw620_exec_cmd(a, CMD_802_11_ASSOCIATE, req, pos, &arsp, &rlen, 3000);
        if (assoc_cmd_ok && arsp.status_code == 0 && (arsp.aid & 0x3FFFu) != 0 && arsp.aid != 0xFFFFu && !a->assoc_primed) {
            /* Prime IW620 data path once after fresh init (fixes first-assoc TX stall at idx 5) */
            a->assoc_primed = TRUE;
            delay_us(20000);
            iw620_poll_events(a);
            {
                CMD_DEAUTH_BODY d;
                RtlCopyMemory(d.mac_addr, target->bssid, 6);
                d.reason_code = 3;
                (VOID)iw620_exec_cmd(a, CMD_802_11_DEAUTH, &d, sizeof(d), NULL, NULL, 500);
                a->deauth_t = KeQueryInterruptTime();
            }
            iw620_after_deauth(a);   /* v1.0.27: was 20 ms */
            rlen = sizeof(arsp);
            RtlZeroMemory(&arsp, sizeof(arsp));
            assoc_cmd_ok = iw620_exec_cmd(a, CMD_802_11_ASSOCIATE, req, pos, &arsp, &rlen, 3000);
        }
        if (assoc_cmd_ok && arsp.status_code == 0 && (arsp.aid & 0x3FFFu) != 0 && arsp.aid != 0xFFFFu) {
            /* Let IW620 finish post-assoc port release & re-apply MAC_CONTROL */
            delay_us(50000);
            iw620_poll_events(a);
            {
                CMD_MAC_CONTROL_BODY mc;
                mc.action = MAC_ACT_RX_ON | MAC_ACT_TX_ON | MAC_ACT_ETHERNETII_EN | MAC_ACT_ALL_MULTICAST;
                (VOID)iw620_exec_cmd(a, CMD_MAC_CONTROL, &mc, sizeof(mc), NULL, NULL, 1000);
            }
            ok = TRUE;
            a->connected = TRUE;
            a->fw_assoc = TRUE;   /* v1.0.27 */
            a->conn_t = KeQueryInterruptTime(); a->tx_ba_done = FALSE; a->tx_ba_tries = 0;   /* v1.0.24 */
            a->gtk_set = FALSE;
            a->cur_channel = target->channel;
            RtlCopyMemory(a->assoc_bssid, target->bssid, 6);
            a->cur_phy_id = target->phy_id;
            diag_write_dword(L"AssocState", 1);
            iw620_set_auto_rate(a);           /* v1.0.9.3: unpin rate control (MCS8 -> auto up to MCS15) */
            iw620_update_connected_rssi(a);   /* v1.0.9: real signal bars right after connect */
        }

        /* 3. ASSOCIATION_COMPLETION, followed by the association request body,
         * the beacon body and the active PHY list. Windows' WPA2 supplicant
         * needs the RSN IEs of both frames for the 4-way handshake. */
        {
            static UCHAR abuf[sizeof(DOT11_ASSOCIATION_COMPLETION_PARAMETERS) + 128 + 12 + MAX_BSS_IE_BYTES + 8];
            DOT11_ASSOCIATION_COMPLETION_PARAMETERS ac;
            NDIS_STATUS_INDICATION ind;
            ULONG used = sizeof(ac);
            RtlZeroMemory(&ac, sizeof(ac));
            RtlZeroMemory(abuf, sizeof(abuf));
            ac.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
            ac.Header.Revision = DOT11_ASSOCIATION_COMPLETION_PARAMETERS_REVISION_1;
            ac.Header.Size = sizeof(ac);
            RtlCopyMemory(ac.MacAddr, target->bssid, 6);
            ac.uStatus = ok ? DOT11_ASSOC_STATUS_SUCCESS : DOT11_ASSOC_STATUS_UNREACHABLE;
            if (ok) {
                UCHAR *f = abuf + used;
                ULONG n = 0;
                /* Association request body: capability, listen interval, SSID, rates, RSN */
                f[n++] = (UCHAR)target->cap_info; f[n++] = (UCHAR)(target->cap_info >> 8);
                f[n++] = 10; f[n++] = 0;
                f[n++] = 0; f[n++] = (UCHAR)target->ssid_len;
                RtlCopyMemory(f + n, target->ssid, target->ssid_len); n += target->ssid_len;
                f[n++] = 1; f[n++] = (UCHAR)rsz;
                RtlCopyMemory(f + n, rbuf, rsz); n += rsz;
                if (rsn_len) { RtlCopyMemory(f + n, rsn_ie, rsn_len); n += rsn_len; }
                ac.uAssocReqOffset = used; ac.uAssocReqSize = n; used += n;
                /* Beacon/probe response body: timestamp, interval, capability, IEs */
                f = abuf + used; n = 0;
                RtlCopyMemory(f, &target->timestamp, 8); n = 8;
                f[n++] = (UCHAR)target->beacon_period; f[n++] = (UCHAR)(target->beacon_period >> 8);
                f[n++] = (UCHAR)target->cap_info; f[n++] = (UCHAR)(target->cap_info >> 8);
                ULONG il = whole_ies_len(target->ie, target->ie_len);
                RtlCopyMemory(f + n, target->ie, il); n += il;
                ac.uBeaconOffset = used; ac.uBeaconSize = n; used += n;
                used = (used + 3u) & ~3u;
                *(ULONG *)(abuf + used) = target->phy_id;
                ac.uActivePhyListOffset = used; ac.uActivePhyListSize = sizeof(ULONG); used += sizeof(ULONG);
                ac.AuthAlgo = a->auth_algo;
                ac.UnicastCipher = a->ucast_cipher;
                ac.MulticastCipher = a->mcast_cipher;
                ac.bPortAuthorized = (a->auth_algo == DOT11_AUTH_ALGO_80211_OPEN) ? TRUE : FALSE;
                ac.DSInfo = DOT11_DS_CHANGED;
            }
            RtlCopyMemory(abuf, &ac, sizeof(ac));
            RtlZeroMemory(&ind, sizeof(ind));
            ind.Header.Type = NDIS_OBJECT_TYPE_STATUS_INDICATION;
            ind.Header.Revision = NDIS_STATUS_INDICATION_REVISION_1;
            ind.Header.Size = NDIS_SIZEOF_STATUS_INDICATION_REVISION_1;
            ind.SourceHandle = a->handle;
            ind.StatusCode = NDIS_STATUS_DOT11_ASSOCIATION_COMPLETION;
            ind.StatusBuffer = abuf;
            ind.StatusBufferSize = used;
            NdisMIndicateStatusEx(a->handle, &ind);
        }
    }

    /* 4. CONNECTION_COMPLETION */
    {
        DOT11_CONNECTION_COMPLETION_PARAMETERS cc;
        NDIS_STATUS_INDICATION ind;
        RtlZeroMemory(&cc, sizeof(cc));
        cc.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
        cc.Header.Revision = DOT11_CONNECTION_COMPLETION_PARAMETERS_REVISION_1;
        cc.Header.Size = sizeof(cc);
        cc.uStatus = ok ? DOT11_CONNECTION_STATUS_SUCCESS : DOT11_CONNECTION_STATUS_CANDIDATE_LIST_EXHAUSTED;
        RtlZeroMemory(&ind, sizeof(ind));
        ind.Header.Type = NDIS_OBJECT_TYPE_STATUS_INDICATION;
        ind.Header.Revision = NDIS_STATUS_INDICATION_REVISION_1;
        ind.Header.Size = NDIS_SIZEOF_STATUS_INDICATION_REVISION_1;
        ind.SourceHandle = a->handle;
        ind.StatusCode = NDIS_STATUS_DOT11_CONNECTION_COMPLETION;
        ind.StatusBuffer = &cc;
        ind.StatusBufferSize = sizeof(cc);
        NdisMIndicateStatusEx(a->handle, &ind);
    }

    if (ok) indicate_link_state(a, TRUE);
}

/* tell Windows the association is over (any IRQL up to DISPATCH: no registry here) */
static VOID iw620_indicate_disassoc(PWIFI_ADAPTER a, ULONG reason) {
    if (a->connected) {
        a->connected = FALSE;
        InterlockedExchange(&a->reord_reset, 1);   /* v1.0.25 */
        indicate_link_state(a, FALSE);
        DOT11_DISASSOCIATION_PARAMETERS dp;
        NDIS_STATUS_INDICATION ind;
        RtlZeroMemory(&dp, sizeof(dp));
        dp.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
        dp.Header.Revision = DOT11_DISASSOCIATION_PARAMETERS_REVISION_1;
        dp.Header.Size = sizeof(dp);
        RtlCopyMemory(dp.MacAddr, a->assoc_bssid, 6);
        dp.uReason = reason;
        RtlZeroMemory(&ind, sizeof(ind));
        ind.Header.Type = NDIS_OBJECT_TYPE_STATUS_INDICATION;
        ind.Header.Revision = NDIS_STATUS_INDICATION_REVISION_1;
        ind.Header.Size = NDIS_SIZEOF_STATUS_INDICATION_REVISION_1;
        ind.SourceHandle = a->handle;
        ind.StatusCode = NDIS_STATUS_DOT11_DISASSOCIATION;
        ind.StatusBuffer = &dp;
        ind.StatusBufferSize = sizeof(dp);
        NdisMIndicateStatusEx(a->handle, &ind);
    }
}

static VOID iw620_do_disconnect(PWIFI_ADAPTER a) {
    if (a->connected && a->hw_ready) {
        CMD_DEAUTH_BODY d;
        RtlCopyMemory(d.mac_addr, a->assoc_bssid, 6);
        d.reason_code = 3; /* deauth leaving */
        a->fw_assoc = FALSE;   /* v1.0.27: first - the firmware's own DEAUTHENTICATED event for this is not a lost link */
        (VOID)iw620_exec_cmd(a, CMD_802_11_DEAUTH, &d, sizeof(d), NULL, NULL, 1000);
        a->deauth_t = KeQueryInterruptTime();
    }
    if (a->connected) diag_write_dword(L"AssocState", 0);
    iw620_indicate_disassoc(a, DOT11_DISASSOC_REASON_OS);
}

/* Windows hands CCMP keys over as DOT11_KEY_ALGO_CCMP (IV48 counter, length,
 * key: 28 bytes for a 128-bit key); accept a raw 16-byte key as well. */
static const UCHAR *ccmp_key(const UCHAR *k, USHORT len, const UCHAR **pn) {
    *pn = NULL;
    if (len == 16) return k;
    if (len >= FIELD_OFFSET(DOT11_KEY_ALGO_CCMP, ucCCMPKey) + 16) {
        const DOT11_KEY_ALGO_CCMP *c = (const DOT11_KEY_ALGO_CCMP *)k;
        if (c->ulCCMPKeyLength == 16) { *pn = c->ucIV48Counter; return c->ucCCMPKey; }
    }
    return NULL;
}

static VOID iw620_set_key(PWIFI_ADAPTER a, const UCHAR *mac, UCHAR idx, BOOLEAN is_ucast,
                          UCHAR key_type, const UCHAR *key, USHORT key_len, const UCHAR *pn)
{
    /* Same layout and flags as mwifiex_cmd_802_11_key_material_v2 (station, WPA2). */
    if (!a->hw_ready || key_len > 32) return;
    UCHAR buf[sizeof(USHORT) + sizeof(TLV_HDR) + sizeof(KEY_PARAM_V2)];
    RtlZeroMemory(buf, sizeof(buf));
    *(USHORT *)buf = 1; /* HostCmd_ACT_GEN_SET */
    TLV_HDR *t = (TLV_HDR *)(buf + 2);
    t->type = TLV_TYPE_KEY_PARAM_V2;
    /* v1.0.21: exactly mlan's length - fixed part + PN + key length field + the key itself (CCMP: 36), never the 32-byte room */
    USHORT plen = (USHORT)(KEY_PARAMS_FIXED_LEN + 8u + sizeof(USHORT) + key_len);
    t->len = plen;
    KEY_PARAM_V2 *kp = (KEY_PARAM_V2 *)(buf + 2 + sizeof(TLV_HDR));
    if (mac && is_ucast) RtlCopyMemory(kp->mac_addr, mac, 6);
    else RtlFillMemory(kp->mac_addr, 6, 0xFF);
    kp->key_idx = (UCHAR)(idx & 0x0F);
    kp->key_type = key_type;
    kp->key_info = KEY_INFO_ENABLE_KEY |
                   (is_ucast ? (KEY_INFO_UCAST_KEY | KEY_INFO_TX_KEY | KEY_INFO_RX_KEY)
                             : (KEY_INFO_MCAST_KEY | KEY_INFO_RX_KEY));
    if (!a->gtk_set) kp->key_info |= KEY_INFO_DEFAULT_KEY;
    if (pn) RtlCopyMemory(kp->pn, pn, 6);
    kp->key_len = key_len;
    if (key_len) RtlCopyMemory(kp->key, key, key_len);
    BOOLEAN ok = iw620_exec_cmd(a, CMD_802_11_KEY_MATERIAL, buf, (USHORT)(sizeof(USHORT) + sizeof(TLV_HDR) + plen), NULL, NULL, 1000);
    if (ok && !is_ucast) a->gtk_set = TRUE;
    diag_write_dword(is_ucast ? L"PtkSet" : L"GtkSet", ok ? 1u : 0x80000000u);
}

/* ---- TX & RX Data Path (802.11 <-> 802.3 + IW620 TxPD/RxPD) ------------------ */
/* ---- v1.0.25: receive reordering (mlan_11n_rxreorder.c, station = one peer) --------------------------------------------
   The firmware hands the frames of a Block Ack session up as they arrive: a frame the AP had to repeat comes after its
   successors. mlan puts them back in order in the host; this driver did not, so with 10-25 % repeated frames Windows TCP
   saw constant reordering. Per TID a window of `win` slots from sequence number `start`: a frame goes into its slot, the
   run without holes from the window start is delivered. A frame beyond the window moves it (holes before it are given up),
   a frame before it is a repeat and dropped, a Block Ack Request moves the start, a hole older than 100 ms is given up.
   Everything here runs in the RX path (poll timer) only. */
static VOID rxf_deliver_one(PWIFI_ADAPTER a, USHORT idx, DOT11_EXTSTA_RECV_CONTEXT *rctx) {
    UCHAR *d11 = a->rx_dot11_buf[idx];
    ULONG d11_len = a->rxf_len[idx];
    PNET_BUFFER_LIST nbl = a->rx_nbl[idx];
    PNET_BUFFER nb = NET_BUFFER_LIST_FIRST_NB(nbl);
    NET_BUFFER_LIST_NEXT_NBL(nbl) = NULL;
    MmInitializeMdl(a->rx_mdl[idx], d11, d11_len);
    MmBuildMdlForNonPagedPool(a->rx_mdl[idx]);
    NET_BUFFER_FIRST_MDL(nb) = a->rx_mdl[idx];
    NET_BUFFER_CURRENT_MDL(nb) = a->rx_mdl[idx];
    NET_BUFFER_CURRENT_MDL_OFFSET(nb) = 0;
    NET_BUFFER_DATA_OFFSET(nb) = 0;
    NET_BUFFER_DATA_LENGTH(nb) = d11_len;
    NET_BUFFER_LIST_INFO(nbl, MediaSpecificInformation) = rctx;
    if (!a->rxl_head) a->rxl_head = nbl;
    else NET_BUFFER_LIST_NEXT_NBL(a->rxl_tail) = nbl;
    a->rxl_tail = nbl;
    a->rxf_ind[a->rxf_ind_n++] = idx;
    a->rx_ok++;
    a->rx_bytes += d11_len;
}

/* v1.0.29: a frame buffer and the subframes chained to it (one A-MSDU) */
static VOID rxf_deliver(PWIFI_ADAPTER a, USHORT idx, DOT11_EXTSTA_RECV_CONTEXT *rctx) {
    while (idx != RXF_END) { USHORT n = a->rxf_next[idx]; a->rxf_next[idx] = RXF_END; rxf_deliver_one(a, idx, rctx); idx = n; }
}

/* one batched NDIS receive indication; NDIS_RECEIVE_FLAGS_RESOURCES = the buffers are ours again when it returns */
static VOID rxf_indicate(PWIFI_ADAPTER a) {
    if (!a->rxl_head) return;
    NdisMIndicateReceiveNetBufferLists(a->handle, a->rxl_head, 0, a->rxf_ind_n, NDIS_RECEIVE_FLAGS_RESOURCES);
    for (ULONG i = 0; i < a->rxf_ind_n; i++) a->rxf_free[a->rxf_free_n++] = a->rxf_ind[i];
    a->rxf_ind_n = 0;
    a->rxl_head = a->rxl_tail = NULL;
}

/* v1.0.29: a frame buffer and its chained subframes go back to the free stack */
static VOID rxf_put(PWIFI_ADAPTER a, USHORT idx) {
    while (idx != RXF_END) { USHORT n = a->rxf_next[idx]; a->rxf_next[idx] = RXF_END; a->rxf_free[a->rxf_free_n++] = idx; idx = n; }
}

/* v1.0.29: an A-MSDU (mlan wlan_11n_deaggregate_pkt): subframes DA(6) SA(6) length(2, big endian) + LLC/SNAP + payload,
   each padded to 4 bytes from the A-MSDU start. Every subframe becomes one 802.11 data frame in its own buffer; the
   buffers are chained (rxf_next). Returns the first buffer (REORD_NOFRAME when none), *nsub = subframes taken. */
static USHORT rx_amsdu_split(PWIFI_ADAPTER a, const UCHAR *raw, ULONG eth_off, ULONG eth_len, ULONG *nsub) {
    ULONG off = eth_off, end = eth_off + eth_len, n = 0; USHORT first = REORD_NOFRAME, last = RXF_END;
    BOOLEAN bad = (eth_off > RX_BUF_STRIDE || eth_len > RX_BUF_STRIDE - eth_off || eth_len < 14u);
    a->rx_amsdu++;
    while (!bad && off + 14u <= end) {
        const UCHAR *sf = raw + off;
        ULONG sl = ((ULONG)sf[12] << 8) | sf[13];
        if (sl < 8u || sl > end - off - 14u || 24u + sl > sizeof(a->rx_dot11_buf[0])) { bad = TRUE; break; }
        if (!a->rxf_free_n) { a->reord_nobuf++; break; }
        USHORT k = a->rxf_free[--a->rxf_free_n];
        UCHAR *d11 = a->rx_dot11_buf[k];
        RtlZeroMemory(d11, 24);
        d11[0] = 0x08; d11[1] = 0x02;               /* Data, FromDS */
        RtlCopyMemory(d11 + 4,  sf, 6);             /* Addr1 = DA */
        RtlCopyMemory(d11 + 10, a->assoc_bssid, 6); /* Addr2 = BSSID */
        RtlCopyMemory(d11 + 16, sf + 6, 6);         /* Addr3 = SA */
        RtlCopyMemory(d11 + 24, sf + 14, sl);       /* LLC/SNAP + payload as sent */
        a->rxf_len[k] = (USHORT)(24u + sl);
        a->rxf_next[k] = RXF_END;
        if (last == RXF_END) first = k; else a->rxf_next[last] = k;
        last = k; n++;
        off = eth_off + ((off - eth_off + 14u + sl + 3u) & ~3u);
    }
    if (bad) a->rx_amsdu_bad++;
    a->rx_amsdu_sub += n;
    *nsub = n;
    return first;
}

/* the slot at the window start leaves (delivered if a frame is in it), the window moves on by one */
static VOID reord_take(PWIFI_ADAPTER a, ULONG tid, DOT11_EXTSTA_RECV_CONTEXT *rctx) {
    USHORT s = a->reord[tid].slot[a->reord[tid].head];
    if (s) {
        if (s != REORD_NOFRAME) rxf_deliver(a, (USHORT)(s - 1u), rctx);
        a->reord[tid].slot[a->reord[tid].head] = 0;
        a->reord[tid].held--;
    }
    a->reord[tid].head = (USHORT)((a->reord[tid].head + 1u) % a->reord[tid].win);
    a->reord[tid].start = (USHORT)((a->reord[tid].start + 1u) & 0xFFFu);
}

/* the window start moves on by n sequence numbers; holes on the way are given up */
static VOID reord_advance(PWIFI_ADAPTER a, ULONG tid, ULONG n, DOT11_EXTSTA_RECV_CONTEXT *rctx) {
    ULONG m = n < a->reord[tid].win ? n : a->reord[tid].win;
    for (ULONG i = 0; i < m; i++) reord_take(a, tid, rctx);
    a->reord[tid].start = (USHORT)((a->reord[tid].start + (n - m)) & 0xFFFu);
}

/* deliver the run without holes from the window start */
static VOID reord_run(PWIFI_ADAPTER a, ULONG tid, DOT11_EXTSTA_RECV_CONTEXT *rctx) {
    while (a->reord[tid].slot[a->reord[tid].head]) reord_take(a, tid, rctx);
}

/* the hole timer runs from the last time the window start moved */
static VOID reord_touch(PWIFI_ADAPTER a, ULONG tid, USHORT start_before, ULONGLONG now) {
    if (a->reord[tid].held > a->reord_held_max) a->reord_held_max = a->reord[tid].held;
    if (!a->reord[tid].held) a->reord[tid].hold_t = 0;
    else if (!a->reord[tid].hold_t || a->reord[tid].start != start_before) a->reord[tid].hold_t = now;
}

/* give up every hole: deliver all held frames in order, the window starts after the last one */
static VOID reord_flush(PWIFI_ADAPTER a, ULONG tid, DOT11_EXTSTA_RECV_CONTEXT *rctx) {
    ULONG last = 0;
    for (ULONG i = 0; i < a->reord[tid].win; i++)
        if (a->reord[tid].slot[(a->reord[tid].head + i) % a->reord[tid].win]) last = i + 1u;
    reord_advance(a, tid, last, rctx);
    a->reord[tid].hold_t = 0;
}

/* a Block Ack session starts (win >= 2) or ends (win 0) */
static VOID reord_setup(PWIFI_ADAPTER a, ULONG tid, USHORT win, USHORT ssn, DOT11_EXTSTA_RECV_CONTEXT *rctx) {
    if (a->reord[tid].active && a->reord[tid].held) reord_flush(a, tid, rctx);
    RtlZeroMemory(&a->reord[tid], sizeof(a->reord[tid]));
    if (win < 2u) return;
    a->reord[tid].win = win > REORD_WIN ? (USHORT)REORD_WIN : win;
    a->reord[tid].start = (USHORT)(ssn & 0xFFFu);
    a->reord[tid].last_seq = 0xFFFFu;
    a->reord[tid].check = TRUE;      /* mlan check_start_win: the announced first number may be behind the frames already flowing */
    a->reord[tid].active = TRUE;
}

/* new association / disconnect: held frames are dropped, their buffers are free again */
static VOID reord_reset_all(PWIFI_ADAPTER a) {
    for (ULONG t = 0; t < 8; t++) {
        if (a->reord[t].active) {
            for (ULONG i = 0; i < a->reord[t].win; i++) {
                USHORT s = a->reord[t].slot[i];
                if (s && s != REORD_NOFRAME) rxf_put(a, (USHORT)(s - 1u));
            }
        }
        RtlZeroMemory(&a->reord[t], sizeof(a->reord[t]));
    }
}

/* a frame of a Block Ack session: idx = its buffer, REORD_NOFRAME = received but not kept (its number still counts).
   TRUE = taken (held or delivered); FALSE = a repeat, the caller frees the buffer. */
static BOOLEAN reord_input(PWIFI_ADAPTER a, ULONG tid, USHORT seq, USHORT idx, ULONGLONG now, DOT11_EXTSTA_RECV_CONTEXT *rctx) {
    if (a->reord[tid].check) {
        if (seq == a->reord[tid].start) a->reord[tid].check = FALSE;
        else {
            if (++a->reord[tid].pkt_count < a->reord[tid].win / 2u) {   /* not synchronised yet: pass on as it comes */
                a->reord[tid].last_seq = seq;
                if (idx != REORD_NOFRAME) rxf_deliver(a, idx, rctx);
                return TRUE;
            }
            a->reord[tid].check = FALSE;
            a->reord[tid].start = (USHORT)((a->reord[tid].last_seq + 1u) & 0xFFFu);
        }
    }
    USHORT before = a->reord[tid].start;
    ULONG d = (ULONG)(seq - a->reord[tid].start) & 0xFFFu;
    if (d >= 2048u) { a->reord_old++; return FALSE; }                    /* before the window: repeat of a delivered frame */
    if (d >= a->reord[tid].win) {                                         /* beyond it: the window moves, this frame is its last */
        reord_advance(a, tid, d - a->reord[tid].win + 1u, rctx);
        d = a->reord[tid].win - 1u;
    }
    ULONG pos = (a->reord[tid].head + d) % a->reord[tid].win;
    if (a->reord[tid].slot[pos]) { a->reord_dup++; return FALSE; }
    a->reord[tid].slot[pos] = (idx == REORD_NOFRAME) ? (USHORT)REORD_NOFRAME : (USHORT)(idx + 1u);
    a->reord[tid].held++;
    if (d) a->reord_ooo++;                                                /* came before a frame that is still missing */
    reord_run(a, tid, rctx);
    reord_touch(a, tid, before, now);
    return TRUE;
}

static BOOLEAN iw620_poll_rx(PWIFI_ADAPTER a) {
    if (!a->hw_ready || a->paused || a->halting) return FALSE;
    BOOLEAN any = FALSE;
    ULONGLONG now = KeQueryInterruptTime();

    DOT11_EXTSTA_RECV_CONTEXT rctx;
    RtlZeroMemory(&rctx, sizeof(rctx));
    rctx.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
    rctx.Header.Revision = DOT11_EXTSTA_RECV_CONTEXT_REVISION_1;
    rctx.Header.Size = sizeof(rctx);
    rctx.uReceiveFlags = 0;
    rctx.uPhyId = a->cur_phy_id;
    rctx.uChCenterFrequency = chan_to_freq_khz(a->cur_channel ? a->cur_channel : 1) / 1000u;
    rctx.lRSSI = a->conn_rssi;
    rctx.ucDataRate = 108;

    /* v1.0.25: the reorder windows belong to this path alone - the other paths only leave requests */
    if (InterlockedExchange(&a->reord_reset, 0)) reord_reset_all(a);
    {
        LONG del = InterlockedExchange(&a->ba_del, 0);
        for (ULONG t = 0; t < 8; t++) {
            LONG v = InterlockedExchange(&a->ba_new[t], 0);
            if ((del >> t) & 1) reord_setup(a, t, 0, 0, &rctx);
            if (v) reord_setup(a, t, (USHORT)((v >> 16) & 0x3FF), (USHORT)(v & 0xFFF), &rctx);
            if (a->reord[t].active && a->reord[t].held && a->reord[t].hold_t && now - a->reord[t].hold_t > REORD_FLUSH_100NS) {
                reord_flush(a, t, &rctx);
                a->reord_flush++; InterlockedExchange(&a->diag_dirty, 1);
            }
        }
    }

    for (ULONG pass = 0; pass < 3; pass++) {
        ULONG ptr = r32(a, ADMA_CHAN1_Q0 + ADMA_DST_RW_PTR);
        ULONG hw_rd = (ptr >> 16) & 0x1FFFu;
        if (a->rx_rd == hw_rd) break;
        {   /* v1.0.24: ring occupancy when the host looks (RX_RING_SIZE = full, the firmware has no buffer left) */
            ULONG avail = (hw_rd - a->rx_rd) & 0x1FFFu;
            if (avail > a->rx_max_avail) a->rx_max_avail = avail;
            if (avail >= RX_RING_SIZE) a->rx_full++;
            a->rx_frames += avail; InterlockedExchange(&a->diag_dirty, 1);
        }

        ULONG drained = 0;

        while (a->rx_rd != hw_rd && drained < RX_RING_SIZE) {
            ULONG slot = a->rx_rd & (RX_RING_SIZE - 1);
            UCHAR *raw = a->rx_pool + slot * RX_BUF_STRIDE;
            PCIE_IF_HDR *ifh = (PCIE_IF_HDR *)raw;
            if (ifh->type == MLAN_TYPE_DATA && ifh->len >= sizeof(PCIE_IF_HDR) + sizeof(IW620_RXPD)) {
                IW620_RXPD *rxpd = (IW620_RXPD *)(raw + sizeof(PCIE_IF_HDR));
                a->last_rx_rate = rxpd->rx_rate;
                a->last_rx_rate_info = rxpd->rate_info;
                ULONG eth_off = sizeof(PCIE_IF_HDR) + rxpd->rx_pkt_offset;
                ULONG eth_len = rxpd->rx_pkt_length;
                ULONG tid = rxpd->priority & 7u;
                USHORT seq = (USHORT)(rxpd->seq_num & 0xFFFu);
                if (rxpd->rx_pkt_type == PKT_TYPE_BAR) {
                    /* Block Ack Request: the AP gave up on everything before this sequence number */
                    if (a->reord[tid].active && !a->reord[tid].check) {
                        ULONG d = (ULONG)(seq - a->reord[tid].start) & 0xFFFu;
                        if (d && d < 2048u) {
                            USHORT before = a->reord[tid].start;
                            reord_advance(a, tid, d, &rctx);
                            reord_run(a, tid, &rctx);
                            reord_touch(a, tid, before, now);
                            a->reord_bar++;
                        }
                    }
                } else {
                    const UCHAR *eth = raw + eth_off;
                    BOOLEAN have_hdr = (eth_len >= 14u && eth_off + 14u <= RX_BUF_STRIDE);
                    /* only frames addressed to this station belong to the session (mlan: group frames go straight up) */
                    BOOLEAN in_session = a->reord[tid].active && (rxpd->rx_pkt_type == PKT_TYPE_AMSDU || (have_hdr && !(eth[0] & 1u)));
                    USHORT idx = REORD_NOFRAME;
                    if (rxpd->rx_pkt_type == PKT_TYPE_AMSDU) {
                        ULONG nsub = 0;
                        idx = rx_amsdu_split(a, raw, eth_off, eth_len, &nsub);
                        if (nsub) any = TRUE;
                    } else if (eth_len > 1600) {
                        a->rx_amsdu_drop++;
                    } else if (have_hdr && eth_off + eth_len <= RX_BUF_STRIDE) {
                        if (a->rxf_free_n) {
                            idx = a->rxf_free[--a->rxf_free_n];
                            a->rxf_next[idx] = RXF_END;
                            UCHAR *d11 = a->rx_dot11_buf[idx];
                            RtlZeroMemory(d11, 32);
                            d11[0] = 0x08; /* Data */
                            d11[1] = 0x02; /* FromDS */
                            RtlCopyMemory(d11 + 4,  eth, 6);            /* Addr1 = DA */
                            RtlCopyMemory(d11 + 10, a->assoc_bssid, 6); /* Addr2 = BSSID */
                            RtlCopyMemory(d11 + 16, eth + 6, 6);        /* Addr3 = SA */
                            d11[24] = 0xAA; d11[25] = 0xAA; d11[26] = 0x03;
                            d11[27] = 0x00; d11[28] = 0x00; d11[29] = 0x00;
                            d11[30] = eth[12]; d11[31] = eth[13];       /* EtherType */
                            ULONG pay_len = eth_len - 14;
                            if (pay_len) RtlCopyMemory(d11 + 32, eth + 14, pay_len);
                            a->rxf_len[idx] = (USHORT)(32 + pay_len);
                            any = TRUE;
                        } else {
                            a->reord_nobuf++;
                        }
                    }
                    if (in_session) {
                        if (!reord_input(a, tid, seq, idx, now, &rctx) && idx != REORD_NOFRAME) rxf_put(a, idx);
                    } else if (idx != REORD_NOFRAME) {
                        rxf_deliver(a, idx, &rctx);
                    }
                }
            }
            /* Re-arm RX descriptor */
            a->rx_ring[slot].len = (USHORT)RX_BUF_STRIDE;
            a->rx_ring[slot].pkt_size = 0;
            a->rx_ring[slot].flags = ADMA_BD_FLAG_INT_EN | ADMA_BD_FLAG_DST_HOST;
            a->rx_rd = (a->rx_rd + 1) & 0x1FFFu;
            a->rx_wr = (a->rx_wr + 1) & 0x1FFFu;
            drained++;
        }
        /* Single batched MMIO doorbell write + single batched NDIS receive indication */
        KeMemoryBarrier();
        w32(a, ADMA_CHAN1_Q0 + ADMA_DST_RW_PTR, a->rx_wr);
        rxf_indicate(a);
    }
    rxf_indicate(a);   /* frames a hole timer released while the ring was empty */
    return any;
}

static VOID iw620_poll_events(PWIFI_ADAPTER a) {
    if (!a->hw_ready || a->paused || a->halting) return;
    /* v1.0.25: the poll timer (DPC, every 0.25-4 ms) and the association path (PASSIVE, three calls per connect - just when
       the firmware sends its burst of events) ran in here at the same time without a lock: both took the same event and
       both moved evt_rd/evt_wr, the ring pointers no longer matched the firmware's (symptom: firmware hangs only around
       reconnects, firmware text "WLAN Channel Info will Not be sent"). One context at a time; the other one skips. */
    if (InterlockedCompareExchange(&a->evt_busy, 1, 0) != 0) { InterlockedIncrement(&a->evt_clash); InterlockedExchange(&a->diag_dirty, 1); return; }

    ULONG st = r32(a, REG_HOST_INT_STATUS);
    ULONG clr = st & (ADMA_INT_TX_DONE | ADMA_INT_RX_RDY | ADMA_INT_EVT_RDY);
    if (clr) w32(a, REG_HOST_INT_STATUS, ~clr);

    ULONG ptr = r32(a, ADMA_CHAN1_Q1 + ADMA_DST_RW_PTR);
    ULONG hw_rd = (ptr >> 16) & 0x1FFFu;
    BOOLEAN got_evt = FALSE;

    while (a->evt_rd != hw_rd) {
        ULONG slot = a->evt_rd & (EVT_RING_SIZE - 1);
        /* v1.0.9.6: accept the AP's ADDBA (Block Ack) request so RX A-MPDU aggregation turns on. It was
           ignored before, so the AP sent unaggregated single frames -> downlink stuck ~17 Mbit/s even at a
           good PHY rate. Event buffer: PCIE_IF_HDR(4) + event_cause(4) + body. ADDBA body = ADDBA_REQ:
           [0]result [1..6]peer_mac [7]dialog_token [8..9]block_ack_param_set [10..11]tmo [12..13]ssn.
           Reply with CMD_11N_ADDBA_RSP, status ACCEPT, echoing the params (mlan wlan_cmd_11n_addba_rspgen). */
        const UCHAR *ev = a->evt_pool + (ULONGLONG)slot * EVT_BUF_STRIDE;
        const PCIE_IF_HDR *eh = (const PCIE_IF_HDR *)ev;
        /* v1.0.24: the answer to the AP's ADDBA request is a command. While another command is in flight it could not be
           sent and the request was lost (no downlink aggregation until the AP tried again) - leave the event for the next poll. */
        if (a->cmd_busy && eh->type == MLAN_TYPE_EVENT && *(const ULONG *)(ev + 4) == EVENT_ADDBA) break;
        {   /* v1.0.18: last 16 firmware events (cause, seconds since init) */
            ULONG k = (a->evt_pos++ & 15u) * 2u;
            a->evt_last[k] = *(const ULONG *)(ev + 4);
            if (eh->len > a->evt_max_len) a->evt_max_len = eh->len;   /* v1.0.20 */
            if ((*(const ULONG *)(ev + 4) & 0xFFFFu) == 0x63u && eh->len > 8) {   /* EVENT_FW_DEBUG_INFO: keep the text */
                ULONG n = (ULONG)eh->len - 8u; if (n > sizeof(a->fw_dbg)) n = sizeof(a->fw_dbg); if (n > EVT_BUF_STRIDE - 8u) n = EVT_BUF_STRIDE - 8u;
                RtlCopyMemory(a->fw_dbg, ev + 8, n); a->fw_dbg_len = n;
            }
            a->evt_last[k + 1] = KeQueryInterruptTime() > a->init_t ? secs(KeQueryInterruptTime() - a->init_t) : 0;
            InterlockedIncrement(&a->evt_count); InterlockedExchange(&a->diag_dirty, 1);
        }
        if (eh->type == MLAN_TYPE_EVENT && eh->len >= 22 && eh->len <= EVT_BUF_STRIDE &&
            *(const ULONG *)(ev + 4) == EVENT_ADDBA) {
            const UCHAR *body = ev + 8;
            UCHAR rsp[16];
            USHORT param = *(const USHORT *)(body + 8);
            /* v1.0.9.7: clear AMSDU_SUPP (bit 0) because our RX path expects single Ethernet frames,
               not A-MSDU inside A-MPDU (leaving bit 0 set caused the AP to send >1600 B A-MSDUs which
               were dropped in 1.0.9.6). Clamp BA window to 64 (<= RX_RING_SIZE/2). */
            /* v1.0.29: A-MSDU accepted again (4 KB receive buffers, host deaggregation) - bit 0 stays as the AP proposed */
            USHORT win = (USHORT)((param >> 6) & 0x3FFu);
            a->addba_win_req = win;                                  /* v1.0.26: what the AP proposed */
            if (win == 0 || win > REORD_WIN) win = (USHORT)REORD_WIN; /* v1.0.26: up to 256 frames per A-MPDU (was 64: at 1 Gbit/s PHY a
                                                                        64-frame burst lasts 0.6 ms, the fixed cost per burst ~0.2 ms) */
            param = (USHORT)((param & 0x003Fu) | (win << 6));
            rsp[0] = 0;                                              /* add_rsp_result */
            RtlCopyMemory(rsp + 1, body + 1, 6);                    /* peer_mac_addr */
            rsp[7] = body[7];                                        /* dialog_token */
            *(USHORT *)(rsp + 8)  = 0;                               /* status_code = ADDBA_RSP_STATUS_ACCEPT */
            *(USHORT *)(rsp + 10) = param;                           /* block_ack_param_set (v1.0.29: A-MSDU as proposed) */
            *(USHORT *)(rsp + 12) = *(const USHORT *)(body + 10);    /* block_ack_tmo */
            *(USHORT *)(rsp + 14) = *(const USHORT *)(body + 12);    /* ssn */
            a->addba_count++;
            if (iw620_exec_cmd(a, CMD_11N_ADDBA_RSP, rsp, sizeof(rsp), NULL, NULL, 500)) {
                a->addba_ok++;
                /* v1.0.25: the session exists now - its frames go through a reorder window (TID bits 5:2) */
                UCHAR tid = (UCHAR)((param >> 2) & 0xFu);
                if (tid < 8u) InterlockedExchange(&a->ba_new[tid], (LONG)(0x80000000u | ((ULONG)win << 16) | (*(const USHORT *)(body + 12) & 0xFFFu)));
            }
        }
        /* v1.0.25: EVENT_DELBA body = HostCmd_DS_11N_DELBA: [0]result [1..6]peer_mac [7..8]del_ba_param_set (TID 15:12,
           initiator 11) [9..10]reason. Initiator set = the AP ended ITS transmit session -> our reorder window goes;
           clear = our transmit session ended -> ask for it again. */
        /* v1.0.27: EVENT_DEAUTHENTICATED (3), EVENT_DISASSOCIATED (4), EVENT_LINK_LOST (5) - the AP or the firmware ended the
           association (router restart, channel change, out of range). The driver ignored them: it stayed "connected", nothing
           went through, and Windows reset the adapter after ~18 s ("limited connectivity", event 4003). Windows now gets the
           disassociation and reconnects on its own; the firmware is not associated any more, so no DEAUTH before the next connect. */
        if (eh->type == MLAN_TYPE_EVENT && eh->len >= 8u) {
            ULONG cause = *(const ULONG *)(ev + 4) & 0xFFFFu;
            if ((cause == EVENT_DEAUTHENTICATED || cause == EVENT_DISASSOCIATED || cause == EVENT_LINK_LOST) && a->connected && a->fw_assoc) {
                a->link_lost++; a->fw_assoc = FALSE; InterlockedExchange(&a->diag_dirty, 1);
                iw620_indicate_disassoc(a, DOT11_DISASSOC_REASON_PEER_UNREACHABLE);
            }
        }
        if (eh->type == MLAN_TYPE_EVENT && eh->len >= 8u + 9u && (*(const ULONG *)(ev + 4) & 0xFFFFu) == EVENT_DELBA) {
            USHORT dp = *(const USHORT *)(ev + 8 + 7);
            UCHAR tid = (UCHAR)(dp >> 12);
            a->delba_count++;
            if (tid < 8u) {
                if (dp & 0x0800u) InterlockedOr(&a->ba_del, (LONG)(1u << tid));
                else if (tid == 0) { a->tx_ba_done = FALSE; a->tx_ba_tries = 0; a->conn_t = KeQueryInterruptTime(); }
            }
        }
        a->evt_ring[slot].len = (USHORT)EVT_BUF_STRIDE;
        a->evt_ring[slot].pkt_size = 0;
        a->evt_ring[slot].flags = ADMA_BD_FLAG_INT_EN | ADMA_BD_FLAG_DST_HOST;
        a->evt_rd = (a->evt_rd + 1) & 0x1FFFu;
        a->evt_wr = (a->evt_wr + 1) & 0x1FFFu;
        w32(a, ADMA_CHAN1_Q1 + ADMA_DST_RW_PTR, a->evt_wr);
        got_evt = TRUE;
    }
    if (got_evt) {
        w32(a, REG_CPU_INT_EVENT, CPU_INTR_EVENT_DONE);
    }
    InterlockedExchange(&a->evt_busy, 0);
}

/* v1.0.9.9: adaptive high-resolution kernel timer (EX_TIMER_HIGH_RESOLUTION).
   NdisSetTimerObject is quantized to Windows' 15.625 ms system clock (64 Hz), which capped a 128-slot
   RX ring at ~105 Mbit/s. ExSetTimer with EX_TIMER_HIGH_RESOLUTION fires at 0.25 ms (4000 Hz) while
   traffic is flowing and drops back to 4 ms (250 Hz, ~0% CPU) 50 ms after the last packet. */
static VOID HighResPollTimer(PEX_TIMER timer, PVOID ctx) {
    UNREFERENCED_PARAMETER(timer);
    PWIFI_ADAPTER a = (PWIFI_ADAPTER)ctx;
    if (!a || a->halting) return;
    iw620_poll_events(a);
    BOOLEAN got = iw620_poll_rx(a);
    ULONGLONG now = KeQueryInterruptTime();
    a->rx_polls++;   /* v1.0.24: longest gap between two polls while traffic flows (100 ns units -> us) */
    if (a->last_poll_t && now < a->rx_active_until && (now - a->last_poll_t) / 10u > a->poll_gap_max_us) a->poll_gap_max_us = (ULONG)((now - a->last_poll_t) / 10u);
    a->last_poll_t = now;
    if (got) a->rx_active_until = now + 500000ull; /* stay in 0.25 ms fast mode for 50 ms */
    /* v1.0.30: link watchdog, once a second - sent for 15 s without receiving a single frame = the AP has forgotten us */
    if (a->connected && now - a->wd_t >= 10000000ull) {
        a->wd_t = now;
        if (a->wd_rx_t < a->conn_t || a->rx_ok != a->wd_rx) { a->wd_rx_t = now; a->wd_rx = a->rx_ok; a->wd_tx = a->tx_ok; }
        else if (now - a->conn_t > 200000000ull && now - a->wd_rx_t > 150000000ull && a->tx_ok - a->wd_tx >= 3u) {
            a->link_dead++; InterlockedExchange(&a->diag_dirty, 1);
            iw620_indicate_disassoc(a, DOT11_DISASSOC_REASON_PEER_UNREACHABLE);
        }
    }
    LONGLONG due = (now < a->rx_active_until) ? -2500LL : -40000LL; /* 0.25 ms active / 4 ms idle */
    EXT_SET_PARAMETERS sp;
    ExInitializeSetTimerParameters(&sp);
    sp.NoWakeTolerance = 0;
    ExSetTimer(a->hr_timer, due, 0, &sp);
}

static VOID MiniportSendNbls(NDIS_HANDLE ctx, PNET_BUFFER_LIST nbl_list, NDIS_PORT_NUMBER port, ULONG flags) {
    UNREFERENCED_PARAMETER(port);
    PWIFI_ADAPTER a = (PWIFI_ADAPTER)ctx;
    ULONG cflags = (flags & NDIS_SEND_FLAGS_DISPATCH_LEVEL) ? NDIS_SEND_COMPLETE_FLAGS_DISPATCH_LEVEL : 0;

    for (PNET_BUFFER_LIST nbl = nbl_list; nbl; ) {
        PNET_BUFFER_LIST next = NET_BUFFER_LIST_NEXT_NBL(nbl);
        NET_BUFFER_LIST_NEXT_NBL(nbl) = NULL;
        NDIS_STATUS st = NDIS_STATUS_SUCCESS;

        if (!a->hw_ready || !a->connected || a->paused || a->halting) {
            st = NDIS_STATUS_FAILURE;
            a->tx_drop++;
        } else {
            for (PNET_BUFFER nb = NET_BUFFER_LIST_FIRST_NB(nbl); nb; nb = NET_BUFFER_NEXT_NB(nb)) {
                ULONG d11_len = NET_BUFFER_DATA_LENGTH(nb);
                if (d11_len < 32 || d11_len > 1600) { a->tx_drop++; continue; }

                UCHAR tmp[1600];
                ULONG copied = 0, skip = NET_BUFFER_CURRENT_MDL_OFFSET(nb);
                for (PMDL m = NET_BUFFER_CURRENT_MDL(nb); m && copied < d11_len; m = m->Next) {
                    UCHAR *va = (UCHAR *)MmGetSystemAddressForMdlSafe(m, LowPagePriority);
                    if (!va) break;
                    ULONG avail = MmGetMdlByteCount(m) - skip;
                    ULONG take = (d11_len - copied < avail) ? (d11_len - copied) : avail;
                    RtlCopyMemory(tmp + copied, va + skip, take);
                    copied += take;
                    skip = 0;
                }
                if (copied < 32) { a->tx_drop++; continue; }

                /* Convert 802.11 (24B + 8B LLC/SNAP) -> 802.3 (14B + payload) */
                ULONG hdr80211 = (tmp[0] & 0x80) ? 26u : 24u;
                if (copied < hdr80211 + 8) { a->tx_drop++; continue; }

                KIRQL old_irql;
                KeAcquireSpinLock(&a->tx_lock, &old_irql);

                ULONG hw_rd = (r32(a, ADMA_CHAN0_Q0 + ADMA_SRC_RW_PTR) >> 16) & 0x1FFFu;
                if (((a->tx_wr - hw_rd) & 0x1FFFu) >= (TX_RING_SIZE - 1)) {
                    a->tx_drop++;
                    KeReleaseSpinLock(&a->tx_lock, old_irql);
                    continue;
                }

                ULONG slot = a->tx_wr & (TX_RING_SIZE - 1);
                UCHAR *dst = a->tx_pool + slot * TX_BUF_STRIDE;
                RtlZeroMemory(dst, ADMA_MIN_PKT_SIZE);

                ULONG pay_len = copied - (hdr80211 + 8);
                ULONG eth_len = 14 + pay_len;
                ULONG pkt_total = sizeof(PCIE_IF_HDR) + sizeof(IW620_TXPD) + eth_len;
                ULONG dma_len = (pkt_total < ADMA_MIN_PKT_SIZE) ? ADMA_MIN_PKT_SIZE : ((pkt_total + 7u) & ~7u);
                if (dma_len > TX_BUF_STRIDE) {
                    a->tx_drop++;
                    KeReleaseSpinLock(&a->tx_lock, old_irql);
                    continue;
                }

                PCIE_IF_HDR *ifh = (PCIE_IF_HDR *)dst;
                ifh->len = (USHORT)dma_len;
                ifh->type = MLAN_TYPE_DATA;

                IW620_TXPD *txpd = (IW620_TXPD *)(dst + sizeof(PCIE_IF_HDR));
                RtlZeroMemory(txpd, sizeof(*txpd));
                txpd->tx_pkt_length = (USHORT)eth_len;
                txpd->tx_pkt_offset = sizeof(IW620_TXPD);
                txpd->priority = 0; /* BE (avoids IW620 TID 1/3/5 stalls) */
                RtlCopyMemory(txpd->ra_mac, tmp + 4, 6); /* BSSID */

                UCHAR *eth = dst + sizeof(PCIE_IF_HDR) + sizeof(IW620_TXPD);
                RtlCopyMemory(eth,     tmp + 16, 6); /* DA = Addr3 (ToDS) */
                RtlCopyMemory(eth + 6, tmp + 10, 6); /* SA = Addr2 */
                eth[12] = tmp[hdr80211 + 6];
                eth[13] = tmp[hdr80211 + 7];
                if (pay_len) RtlCopyMemory(eth + 14, tmp + hdr80211 + 8, pay_len);
                if (dma_len > pkt_total) RtlZeroMemory(dst + pkt_total, dma_len - pkt_total);

                a->tx_ring[slot].paddr = (ULONG64)a->tx_pool_pa.QuadPart + (ULONG64)slot * TX_BUF_STRIDE;
                a->tx_ring[slot].len = (USHORT)dma_len; /* >= 128 bytes (ps5-iw620-tx-min128) */
                a->tx_ring[slot].pkt_size = (USHORT)dma_len;
                a->tx_ring[slot].flags = ADMA_BD_FLAG_SOP | ADMA_BD_FLAG_EOP | ADMA_BD_FLAG_INT_EN | ADMA_BD_FLAG_SRC_HOST;
                KeMemoryBarrier();

                a->tx_wr = (a->tx_wr + 1) & 0x1FFFu;
                w32(a, ADMA_CHAN0_Q0 + ADMA_SRC_RW_PTR, a->tx_wr);
                a->tx_ok++;
                a->tx_bytes += eth_len;
                KeReleaseSpinLock(&a->tx_lock, old_irql);
            }
        }
        NET_BUFFER_LIST_STATUS(nbl) = st;
        NdisMSendNetBufferListsComplete(a->handle, nbl, cflags);
        nbl = next;
    }
}

/* ---- OID Handler (Native 802.11 + General) ----------------------------------- */
static NDIS_STATUS handle_enum_bss_list(PWIFI_ADAPTER a, PVOID buf, ULONG buflen, PULONG written, PULONG needed) {
    ULONG arr_hdr = FIELD_OFFSET(DOT11_BYTE_ARRAY, ucBuffer);
    ULONG ent_hdr = FIELD_OFFSET(DOT11_BSS_ENTRY, ucBuffer);
    ULONG total = arr_hdr;
    for (ULONG i = 0; i < a->bss_count; i++) {
        if (!a->bss[i].valid) continue;
        total += ent_hdr + a->bss[i].ie_len;
    }
    *needed = total;
    if (buflen < total) return NDIS_STATUS_BUFFER_OVERFLOW;

    PDOT11_BYTE_ARRAY arr = (PDOT11_BYTE_ARRAY)buf;
    RtlZeroMemory(arr, total);
    arr->Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
    arr->Header.Revision = DOT11_BSS_ENTRY_BYTE_ARRAY_REVISION_1;
    arr->Header.Size = sizeof(DOT11_BYTE_ARRAY);
    arr->uNumOfBytes = total - arr_hdr;
    arr->uTotalNumOfBytes = arr->uNumOfBytes;

    UCHAR *p = arr->ucBuffer;
    for (ULONG i = 0; i < a->bss_count; i++) {
        if (!a->bss[i].valid) continue;
        BSS_ENTRY *s = &a->bss[i];
        DOT11_BSS_ENTRY d;
        RtlZeroMemory(&d, sizeof(d));
        d.uPhyId = s->phy_id;
        d.PhySpecificInfo.uChCenterFrequency = (s->freq_khz >= 2400000u) ? (s->freq_khz / 1000u) : 2437u;
        RtlCopyMemory(d.dot11BSSID, s->bssid, 6);
        d.dot11BSSType = dot11_BSS_type_infrastructure;
        d.lRSSI = s->rssi;
        d.uLinkQuality = (s->rssi > -50) ? 100 : (s->rssi < -90 ? 10 : (ULONG)(100 + (s->rssi + 50) * 2));
        d.bInRegDomain = TRUE;
        d.usBeaconPeriod = s->beacon_period ? s->beacon_period : 100;
        d.ullTimestamp = s->timestamp;
        d.ullHostTimestamp = s->timestamp;
        d.usCapabilityInformation = s->cap_info;
        d.uBufferLength = s->ie_len;
        RtlCopyMemory(p, &d, ent_hdr);
        if (s->ie_len) RtlCopyMemory(p + ent_hdr, s->ie, s->ie_len);
        p += ent_hdr + s->ie_len;
    }
    *written = total;
    return NDIS_STATUS_SUCCESS;
}

static NDIS_STATUS MiniportOidRequest(NDIS_HANDLE ctx, PNDIS_OID_REQUEST req) {
    PWIFI_ADAPTER a = (PWIFI_ADAPTER)ctx;
    NDIS_STATUS st = NDIS_STATUS_SUCCESS;

    if (req->RequestType == NdisRequestQueryInformation || req->RequestType == NdisRequestQueryStatistics) {
        NDIS_OID oid = req->DATA.QUERY_INFORMATION.Oid;
        /* v1.0.9.2 DIAGNOSTIC: piggy-back the TX-rate sample on any query OID (this path is PASSIVE and
           NDIS-serialised, so the registry write + exec_cmd are safe). Rate-limited to ~once/200 ms. */
        if (a->connected) {
            ULONGLONG now = KeQueryInterruptTime();
            if (now - a->rate_sample_t > 2000000ull) { a->rate_sample_t = now; iw620_update_tx_rate(a); }
            /* v1.0.24: 3 s after the association (keys are set), then again after 13 s and 23 s if the AP said no */
            if (!a->tx_ba_done && a->tx_ba_tries < 3 && now - a->conn_t > 30000000ull + (ULONGLONG)a->tx_ba_tries * 100000000ull) iw620_tx_ba_setup(a);
        }
        PVOID buf = req->DATA.QUERY_INFORMATION.InformationBuffer;
        ULONG len = req->DATA.QUERY_INFORMATION.InformationBufferLength;
        ULONG out = 0, need = 0;
        ULONG v32 = 0;

        switch (oid) {
        case OID_GEN_HARDWARE_STATUS:
            v32 = NdisHardwareStatusReady; out = 4; break;
        case OID_GEN_MEDIA_SUPPORTED:
        case OID_GEN_MEDIA_IN_USE:
            v32 = NdisMediumNative802_11; out = 4; break;
        case OID_GEN_MAXIMUM_LOOKAHEAD:
        case OID_GEN_CURRENT_LOOKAHEAD:
            v32 = 1500; out = 4; break;
        case OID_GEN_MAXIMUM_FRAME_SIZE:
            v32 = 1500; out = 4; break;
        case OID_GEN_MAXIMUM_TOTAL_SIZE:
            v32 = 1514; out = 4; break;
        case OID_GEN_LINK_SPEED:
            v32 = (ULONG)((a->link_speed_bps ? a->link_speed_bps : 300000000ULL) / 100ULL); out = 4; break;
        case OID_GEN_TRANSMIT_BUFFER_SPACE:
        case OID_GEN_RECEIVE_BUFFER_SPACE:
            v32 = 65536; out = 4; break;
        case OID_GEN_TRANSMIT_BLOCK_SIZE:
        case OID_GEN_RECEIVE_BLOCK_SIZE:
            v32 = 1; out = 4; break;
        case OID_GEN_VENDOR_ID:
            v32 = 0x001B4Bu; out = 4; break;
        case OID_GEN_VENDOR_DRIVER_VERSION:
            v32 = PS5WIFI_VERSION; out = 4; break;
        case OID_GEN_DRIVER_VERSION:
            v32 = 0x0614; out = 2; break;
        case OID_GEN_CURRENT_PACKET_FILTER:
            v32 = a->packet_filter; out = 4; break;
        case OID_GEN_MAC_OPTIONS:
            v32 = NDIS_MAC_OPTION_COPY_LOOKAHEAD_DATA | NDIS_MAC_OPTION_TRANSFERS_NOT_PEND | NDIS_MAC_OPTION_NO_LOOPBACK;
            out = 4; break;
        case OID_GEN_MEDIA_CONNECT_STATUS:
            v32 = a->connected ? NdisMediaStateConnected : NdisMediaStateDisconnected; out = 4; break;
        case OID_GEN_MAXIMUM_SEND_PACKETS:
            v32 = 16; out = 4; break;
        case OID_GEN_XMIT_OK:
            v32 = (ULONG)a->tx_ok; out = 4; break;
        case OID_GEN_RCV_OK:
            v32 = (ULONG)a->rx_ok; out = 4; break;
        case OID_GEN_XMIT_ERROR:
            v32 = (ULONG)a->tx_drop; out = 4; break;
        case OID_GEN_RCV_ERROR:
            v32 = (ULONG)a->rx_err; out = 4; break;
        case OID_GEN_VENDOR_DESCRIPTION: {
            static const char desc[] = "PS5 Wi-Fi 6 Adapter (ps5wifi)";
            need = sizeof(desc);
            if (len < need) { st = NDIS_STATUS_BUFFER_TOO_SHORT; break; }
            RtlCopyMemory(buf, desc, need); out = need; break;
        }
        case OID_802_3_PERMANENT_ADDRESS:
        case OID_DOT11_MAC_ADDRESS:
            need = 6; if (len < 6) { st = NDIS_STATUS_BUFFER_TOO_SHORT; break; }
            RtlCopyMemory(buf, a->perm_mac, 6); out = 6; break;
        case OID_802_3_CURRENT_ADDRESS:
        case OID_DOT11_CURRENT_ADDRESS:
            need = 6; if (len < 6) { st = NDIS_STATUS_BUFFER_TOO_SHORT; break; }
            RtlCopyMemory(buf, a->cur_mac, 6); out = 6; break;
        case OID_DOT11_OPERATION_MODE_CAPABILITY: {
            DOT11_OPERATION_MODE_CAPABILITY cap;
            RtlZeroMemory(&cap, sizeof(cap));
            cap.uOpModeCapability = DOT11_OPERATION_MODE_EXTENSIBLE_STATION;
            need = sizeof(cap);
            if (len < need) { st = NDIS_STATUS_BUFFER_TOO_SHORT; break; }
            RtlCopyMemory(buf, &cap, need); out = need; break;
        }
        case OID_DOT11_CURRENT_OPERATION_MODE: {
            DOT11_CURRENT_OPERATION_MODE m;
            RtlZeroMemory(&m, sizeof(m));
            m.uCurrentOpMode = a->op_mode;
            need = sizeof(m);
            if (len < need) { st = NDIS_STATUS_BUFFER_TOO_SHORT; break; }
            RtlCopyMemory(buf, &m, need); out = need; break;
        }
        case OID_DOT11_NIC_POWER_STATE: {
            BOOLEAN on = a->radio_on;
            need = sizeof(BOOLEAN);
            if (len < need) { st = NDIS_STATUS_BUFFER_TOO_SHORT; break; }
            *(BOOLEAN *)buf = on; out = need; break;
        }
        case OID_DOT11_HARDWARE_PHY_STATE: {
            need = sizeof(BOOLEAN);
            if (len < need) { st = NDIS_STATUS_BUFFER_TOO_SHORT; break; }
            *(BOOLEAN *)buf = TRUE; out = need; break;
        }
        case OID_DOT11_UNICAST_USE_GROUP_ENABLED: {
            need = sizeof(BOOLEAN);
            if (len < need) { st = NDIS_STATUS_BUFFER_TOO_SHORT; break; }
            *(BOOLEAN *)buf = TRUE; out = need; break;
        }
        case OID_DOT11_DESIRED_PHY_LIST: {
            need = sizeof(DOT11_PHY_ID_LIST);
            if (len < need) { st = NDIS_STATUS_BUFFER_TOO_SHORT; break; }
            PDOT11_PHY_ID_LIST pl = (PDOT11_PHY_ID_LIST)buf;
            RtlZeroMemory(pl, need);
            pl->Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
            pl->Header.Revision = DOT11_PHY_ID_LIST_REVISION_1;
            pl->Header.Size = sizeof(DOT11_PHY_ID_LIST);
            pl->uNumOfEntries = 1;
            pl->uTotalNumOfEntries = 1;
            pl->dot11PhyId[0] = DOT11_PHY_ID_ANY;
            out = need; break;
        }
        case OID_DOT11_CURRENT_CHANNEL:
            v32 = 6; out = 4; break;
        case OID_DOT11_MPDU_MAX_LENGTH:
            v32 = 2346; out = 4; break;
        case OID_DOT11_CURRENT_TX_POWER_LEVEL:
            v32 = 1; out = 4; break;
        case OID_DOT11_SUPPORTED_POWER_LEVELS: {
            need = sizeof(DOT11_SUPPORTED_POWER_LEVELS);
            if (len < need) { st = NDIS_STATUS_BUFFER_TOO_SHORT; break; }
            PDOT11_SUPPORTED_POWER_LEVELS pl = (PDOT11_SUPPORTED_POWER_LEVELS)buf;
            RtlZeroMemory(pl, need);
            pl->uNumOfSupportedPowerLevels = 1;
            pl->uTxPowerLevelValues[0] = 100;
            out = need; break;
        }
        case OID_DOT11_RECV_SENSITIVITY_LIST: {
            need = sizeof(DOT11_RECV_SENSITIVITY_LIST);
            if (len < need) { st = NDIS_STATUS_BUFFER_TOO_SHORT; break; }
            PDOT11_RECV_SENSITIVITY_LIST rsl = (PDOT11_RECV_SENSITIVITY_LIST)buf;
            rsl->uNumOfEntries = 1;
            rsl->uTotalNumOfEntries = 1;
            rsl->dot11RecvSensitivity[0].ucDataRate = 108;
            rsl->dot11RecvSensitivity[0].lRSSIMin = -95;
            rsl->dot11RecvSensitivity[0].lRSSIMax = -20;
            out = need; break;
        }
        case OID_DOT11_WME_IMPLEMENTED: {
            need = sizeof(BOOLEAN);
            if (len < need) { st = NDIS_STATUS_BUFFER_TOO_SHORT; break; }
            *(BOOLEAN *)buf = FALSE; out = need; break;
        }
        case OID_DOT11_OPERATIONAL_RATE_SET: {
            need = sizeof(DOT11_RATE_SET);
            if (len < need) { st = NDIS_STATUS_BUFFER_TOO_SHORT; break; }
            PDOT11_RATE_SET rs = (PDOT11_RATE_SET)buf;
            RtlZeroMemory(rs, need);
            rs->uRateSetLength = 5;
            rs->ucRateSet[0] = 0x82; rs->ucRateSet[1] = 0x84;
            rs->ucRateSet[2] = 0x8B; rs->ucRateSet[3] = 0x96; rs->ucRateSet[4] = 0x6C;
            out = need; break;
        }
        case OID_GEN_SUPPORTED_LIST: {
            static const NDIS_OID oids[] = {
                OID_GEN_HARDWARE_STATUS, OID_GEN_MEDIA_SUPPORTED, OID_GEN_MEDIA_IN_USE,
                OID_GEN_MAXIMUM_FRAME_SIZE, OID_GEN_LINK_SPEED, OID_GEN_TRANSMIT_BLOCK_SIZE,
                OID_GEN_RECEIVE_BLOCK_SIZE, OID_GEN_VENDOR_ID, OID_GEN_VENDOR_DESCRIPTION,
                OID_GEN_CURRENT_PACKET_FILTER, OID_GEN_CURRENT_LOOKAHEAD, OID_GEN_MAXIMUM_TOTAL_SIZE,
                OID_GEN_MEDIA_CONNECT_STATUS, OID_GEN_MAXIMUM_SEND_PACKETS, OID_GEN_STATISTICS,
                OID_802_3_PERMANENT_ADDRESS, OID_802_3_CURRENT_ADDRESS, OID_802_3_MULTICAST_LIST,
                OID_802_3_MAXIMUM_LIST_SIZE, OID_DOT11_MAC_ADDRESS, OID_DOT11_CURRENT_ADDRESS,
                OID_DOT11_CURRENT_OPERATION_MODE, OID_DOT11_NIC_POWER_STATE,
                OID_DOT11_HARDWARE_PHY_STATE, OID_DOT11_CURRENT_PHY_ID, OID_DOT11_SUPPORTED_PHY_TYPES,
                OID_DOT11_DESIRED_PHY_LIST, OID_DOT11_ENUM_BSS_LIST, OID_DOT11_FLUSH_BSS_LIST,
                OID_DOT11_SCAN_REQUEST, OID_DOT11_CONNECT_REQUEST, OID_DOT11_DISCONNECT_REQUEST,
                OID_DOT11_RESET_REQUEST, OID_DOT11_AUTO_CONFIG_ENABLED, OID_DOT11_EXCLUDE_UNENCRYPTED,
                OID_DOT11_DESIRED_BSS_TYPE, OID_DOT11_DESIRED_SSID_LIST, OID_DOT11_DESIRED_BSSID_LIST,
                OID_DOT11_ENABLED_AUTHENTICATION_ALGORITHM, OID_DOT11_ENABLED_UNICAST_CIPHER_ALGORITHM,
                OID_DOT11_ENABLED_MULTICAST_CIPHER_ALGORITHM, OID_DOT11_CIPHER_DEFAULT_KEY_ID,
                OID_DOT11_CIPHER_DEFAULT_KEY, OID_DOT11_CIPHER_KEY_MAPPING_KEY, OID_DOT11_STATISTICS,
                OID_DOT11_UNICAST_USE_GROUP_ENABLED, OID_DOT11_CURRENT_CHANNEL,
                OID_DOT11_MPDU_MAX_LENGTH, OID_DOT11_SUPPORTED_POWER_LEVELS,
                OID_DOT11_CURRENT_TX_POWER_LEVEL, OID_DOT11_OPERATIONAL_RATE_SET
            };
            need = sizeof(oids);
            if (len < need) { st = NDIS_STATUS_BUFFER_TOO_SHORT; break; }
            RtlCopyMemory(buf, oids, need); out = need; break;
        }
        case OID_DOT11_CURRENT_PHY_ID:
            v32 = a->cur_phy_id; out = 4; break;
        case OID_DOT11_SUPPORTED_PHY_TYPES: {
            need = sizeof(DOT11_SUPPORTED_PHY_TYPES) + sizeof(DOT11_PHY_TYPE);
            if (len < need) { st = NDIS_STATUS_BUFFER_TOO_SHORT; break; }
            PDOT11_SUPPORTED_PHY_TYPES p = (PDOT11_SUPPORTED_PHY_TYPES)buf;
            p->uNumOfEntries = 2; p->uTotalNumOfEntries = 2;
            p->dot11PHYType[0] = dot11_phy_type_erp;
            p->dot11PHYType[1] = dot11_phy_type_ofdm;
            out = need; break;
        }
        case OID_DOT11_ENUM_BSS_LIST:
            st = handle_enum_bss_list(a, buf, len, &out, &need);
            break;
        case OID_DOT11_AUTO_CONFIG_ENABLED:
            v32 = a->auto_config; out = 4; break;
        case OID_DOT11_EXCLUDE_UNENCRYPTED:
            need = sizeof(BOOLEAN);
            if (len < need) { st = NDIS_STATUS_BUFFER_TOO_SHORT; break; }
            *(BOOLEAN *)buf = a->exclude_unencrypted; out = need; break;
        case OID_DOT11_DESIRED_BSS_TYPE:
            v32 = (ULONG)a->desired_bss_type; out = 4; break;
        case OID_DOT11_POWER_MGMT_REQUEST:
            v32 = DOT11_POWER_SAVING_NO_POWER_SAVING; out = 4; break;
        case OID_DOT11_CIPHER_DEFAULT_KEY_ID:
            v32 = a->default_key_id; out = 4; break;
        case OID_DOT11_UNREACHABLE_DETECTION_THRESHOLD:
            v32 = 2000; out = 4; break;
        case OID_DOT11_HIDDEN_NETWORK_ENABLED:
        case OID_DOT11_SAFE_MODE_ENABLED:
        case OID_DOT11_MEDIA_STREAMING_ENABLED: {
            need = sizeof(BOOLEAN);
            if (len < need) { st = NDIS_STATUS_BUFFER_TOO_SHORT; break; }
            *(BOOLEAN *)buf = FALSE; out = need; break;
        }
        case OID_DOT11_ENABLED_AUTHENTICATION_ALGORITHM: {
            need = sizeof(DOT11_AUTH_ALGORITHM_LIST);
            if (len < need) { st = NDIS_STATUS_BUFFER_TOO_SHORT; break; }
            PDOT11_AUTH_ALGORITHM_LIST al = (PDOT11_AUTH_ALGORITHM_LIST)buf;
            RtlZeroMemory(al, need);
            al->Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
            al->Header.Revision = DOT11_AUTH_ALGORITHM_LIST_REVISION_1;
            al->Header.Size = sizeof(DOT11_AUTH_ALGORITHM_LIST);
            al->uNumOfEntries = 1;
            al->uTotalNumOfEntries = 1;
            al->AlgorithmIds[0] = a->auth_algo;
            out = need; break;
        }
        case OID_DOT11_ENABLED_UNICAST_CIPHER_ALGORITHM:
        case OID_DOT11_ENABLED_MULTICAST_CIPHER_ALGORITHM: {
            need = sizeof(DOT11_CIPHER_ALGORITHM_LIST);
            if (len < need) { st = NDIS_STATUS_BUFFER_TOO_SHORT; break; }
            PDOT11_CIPHER_ALGORITHM_LIST cl = (PDOT11_CIPHER_ALGORITHM_LIST)buf;
            RtlZeroMemory(cl, need);
            cl->Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
            cl->Header.Revision = DOT11_CIPHER_ALGORITHM_LIST_REVISION_1;
            cl->Header.Size = sizeof(DOT11_CIPHER_ALGORITHM_LIST);
            cl->uNumOfEntries = 1;
            cl->uTotalNumOfEntries = 1;
            cl->AlgorithmIds[0] = (oid == OID_DOT11_ENABLED_UNICAST_CIPHER_ALGORITHM) ? a->ucast_cipher : a->mcast_cipher;
            out = need; break;
        }
        case OID_DOT11_SUPPORTED_UNICAST_ALGORITHM_PAIR:
        case OID_DOT11_SUPPORTED_MULTICAST_ALGORITHM_PAIR: {
            need = sizeof(DOT11_AUTH_CIPHER_PAIR_LIST) + 2 * sizeof(DOT11_AUTH_CIPHER_PAIR);
            if (len < need) { st = NDIS_STATUS_BUFFER_TOO_SHORT; break; }
            PDOT11_AUTH_CIPHER_PAIR_LIST pl = (PDOT11_AUTH_CIPHER_PAIR_LIST)buf;
            RtlZeroMemory(pl, need);
            pl->Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
            pl->Header.Revision = DOT11_AUTH_CIPHER_PAIR_LIST_REVISION_1;
            pl->Header.Size = sizeof(DOT11_AUTH_CIPHER_PAIR_LIST);
            pl->uNumOfEntries = 3;
            pl->uTotalNumOfEntries = 3;
            pl->AuthCipherPairs[0].AuthAlgoId = DOT11_AUTH_ALGO_80211_OPEN; pl->AuthCipherPairs[0].CipherAlgoId = DOT11_CIPHER_ALGO_NONE;
            pl->AuthCipherPairs[1].AuthAlgoId = DOT11_AUTH_ALGO_RSNA_PSK;   pl->AuthCipherPairs[1].CipherAlgoId = DOT11_CIPHER_ALGO_CCMP;
            pl->AuthCipherPairs[2].AuthAlgoId = DOT11_AUTH_ALGO_WPA_PSK;    pl->AuthCipherPairs[2].CipherAlgoId = DOT11_CIPHER_ALGO_CCMP;
            out = need; break;
        }
        case OID_DOT11_DESIRED_SSID_LIST: {
            need = sizeof(DOT11_SSID_LIST);
            if (len < need) { st = NDIS_STATUS_BUFFER_TOO_SHORT; break; }
            PDOT11_SSID_LIST sl = (PDOT11_SSID_LIST)buf;
            RtlZeroMemory(sl, need);
            sl->Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
            sl->Header.Revision = DOT11_SSID_LIST_REVISION_1;
            sl->Header.Size = sizeof(DOT11_SSID_LIST);
            sl->uNumOfEntries = 1;
            sl->uTotalNumOfEntries = 1;
            sl->SSIDs[0].uSSIDLength = a->desired_ssid_len;
            if (a->desired_ssid_len) RtlCopyMemory(sl->SSIDs[0].ucSSID, a->desired_ssid, a->desired_ssid_len);
            out = need; break;
        }
        case OID_DOT11_DESIRED_BSSID_LIST: {
            need = sizeof(DOT11_BSSID_LIST);
            if (len < need) { st = NDIS_STATUS_BUFFER_TOO_SHORT; break; }
            PDOT11_BSSID_LIST bl = (PDOT11_BSSID_LIST)buf;
            RtlZeroMemory(bl, need);
            bl->Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
            bl->Header.Revision = DOT11_BSSID_LIST_REVISION_1;
            bl->Header.Size = sizeof(DOT11_BSSID_LIST);
            bl->uNumOfEntries = 1;
            bl->uTotalNumOfEntries = 1;
            RtlFillMemory(bl->BSSIDs[0], 6, 0xFF);
            out = need; break;
        }
        case OID_DOT11_EXCLUDED_MAC_ADDRESS_LIST: {
            need = sizeof(DOT11_MAC_ADDRESS_LIST);
            if (len < need) { st = NDIS_STATUS_BUFFER_TOO_SHORT; break; }
            PDOT11_MAC_ADDRESS_LIST ml = (PDOT11_MAC_ADDRESS_LIST)buf;
            RtlZeroMemory(ml, need);
            ml->Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
            ml->Header.Revision = DOT11_MAC_ADDRESS_LIST_REVISION_1;
            ml->Header.Size = sizeof(DOT11_MAC_ADDRESS_LIST);
            out = need; break;
        }
        case OID_DOT11_ACTIVE_PHY_LIST: {
            need = sizeof(DOT11_PHY_ID_LIST);
            if (len < need) { st = NDIS_STATUS_BUFFER_TOO_SHORT; break; }
            PDOT11_PHY_ID_LIST pl = (PDOT11_PHY_ID_LIST)buf;
            RtlZeroMemory(pl, need);
            pl->Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
            pl->Header.Revision = DOT11_PHY_ID_LIST_REVISION_1;
            pl->Header.Size = sizeof(DOT11_PHY_ID_LIST);
            pl->uNumOfEntries = 1;
            pl->uTotalNumOfEntries = 1;
            pl->dot11PhyId[0] = 0;
            out = need; break;
        }
        case OID_DOT11_EXTSTA_CAPABILITY: {
            need = sizeof(DOT11_EXTSTA_CAPABILITY);
            if (len < need) { st = NDIS_STATUS_BUFFER_TOO_SHORT; break; }
            PDOT11_EXTSTA_CAPABILITY cap = (PDOT11_EXTSTA_CAPABILITY)buf;
            RtlZeroMemory(cap, need);
            cap->Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
            cap->Header.Revision = DOT11_EXTSTA_CAPABILITY_REVISION_1;
            cap->Header.Size = sizeof(DOT11_EXTSTA_CAPABILITY);
            cap->uScanSSIDListSize = 4;
            cap->uDesiredBSSIDListSize = 8;
            cap->uDesiredSSIDListSize = 1;
            cap->uExcludedMacAddressListSize = 4;
            cap->uPrivacyExemptionListSize = 32;
            cap->uKeyMappingTableSize = 4;
            cap->uDefaultKeyTableSize = 4;
            cap->uWEPKeyValueMaxLength = 13;
            cap->uPMKIDCacheSize = 3;
            cap->uMaxNumPerSTADefaultKeyTables = 0;
            out = need; break;
        }
        case OID_DOT11_ENUM_ASSOCIATION_INFO: {
            need = sizeof(DOT11_ASSOCIATION_INFO_LIST);
            if (len < need) { st = NDIS_STATUS_BUFFER_TOO_SHORT; break; }
            PDOT11_ASSOCIATION_INFO_LIST ail = (PDOT11_ASSOCIATION_INFO_LIST)buf;
            RtlZeroMemory(ail, need);
            ail->Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
            ail->Header.Revision = DOT11_ASSOCIATION_INFO_LIST_REVISION_1;
            ail->Header.Size = sizeof(DOT11_ASSOCIATION_INFO_LIST);
            out = need; break;
        }
        case OID_DOT11_STATISTICS: {
            need = sizeof(DOT11_STATISTICS);
            if (len < need) { st = NDIS_STATUS_BUFFER_TOO_SHORT; break; }
            PDOT11_STATISTICS ds = (PDOT11_STATISTICS)buf;
            RtlZeroMemory(ds, need);
            ds->Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
            ds->Header.Revision = DOT11_STATISTICS_REVISION_1;
            ds->Header.Size = sizeof(DOT11_STATISTICS);
            ds->ullFourWayHandshakeFailures = 0;
            out = need; break;
        }
        case OID_GEN_STATISTICS: {
            need = sizeof(NDIS_STATISTICS_INFO);
            if (len < need) { st = NDIS_STATUS_BUFFER_TOO_SHORT; break; }
            PNDIS_STATISTICS_INFO si = (PNDIS_STATISTICS_INFO)buf;
            RtlZeroMemory(si, need);
            si->Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
            si->Header.Revision = NDIS_STATISTICS_INFO_REVISION_1;
            si->Header.Size = NDIS_SIZEOF_STATISTICS_INFO_REVISION_1;
            si->SupportedStatistics = NDIS_STATISTICS_FLAGS_VALID_DIRECTED_FRAMES_RCV |
                                      NDIS_STATISTICS_FLAGS_VALID_DIRECTED_FRAMES_XMIT |
                                      NDIS_STATISTICS_FLAGS_VALID_BYTES_RCV |
                                      NDIS_STATISTICS_FLAGS_VALID_BYTES_XMIT;
            si->ifHCInUcastPkts = a->rx_ok;
            si->ifHCOutUcastPkts = a->tx_ok;
            si->ifHCInOctets = a->rx_bytes;
            si->ifHCOutOctets = a->tx_bytes;
            out = need; break;
        }
        default:
            st = NDIS_STATUS_NOT_SUPPORTED;
            break;
        }

        if (st == NDIS_STATUS_SUCCESS && out > 0 && need == 0) {
            if (len < out) { need = out; st = NDIS_STATUS_BUFFER_TOO_SHORT; }
            else RtlCopyMemory(buf, &v32, out);
        }
        req->DATA.QUERY_INFORMATION.BytesWritten = (st == NDIS_STATUS_SUCCESS) ? out : 0;
        req->DATA.QUERY_INFORMATION.BytesNeeded = need;
        return st;
    }

    if (req->RequestType == NdisRequestSetInformation) {
        NDIS_OID oid = req->DATA.SET_INFORMATION.Oid;
        PVOID buf = req->DATA.SET_INFORMATION.InformationBuffer;
        ULONG len = req->DATA.SET_INFORMATION.InformationBufferLength;
        req->DATA.SET_INFORMATION.BytesRead = len;

        switch (oid) {
        case OID_GEN_CURRENT_PACKET_FILTER:
            if (len >= 4) a->packet_filter = *(ULONG *)buf;
            break;
        case OID_GEN_CURRENT_LOOKAHEAD:
            if (len >= 4) a->lookahead = *(ULONG *)buf;
            break;
        case OID_DOT11_CURRENT_OPERATION_MODE:
            if (len >= sizeof(DOT11_CURRENT_OPERATION_MODE))
                a->op_mode = ((PDOT11_CURRENT_OPERATION_MODE)buf)->uCurrentOpMode;
            break;
        case OID_DOT11_NIC_POWER_STATE:
            if (len >= sizeof(BOOLEAN)) a->radio_on = *(BOOLEAN *)buf;
            break;
        case OID_DOT11_CURRENT_PHY_ID:
            if (len >= 4) a->cur_phy_id = *(ULONG *)buf;
            break;
        case OID_DOT11_AUTO_CONFIG_ENABLED:
            if (len >= 4) a->auto_config = *(ULONG *)buf;
            break;
        case OID_DOT11_EXCLUDE_UNENCRYPTED:
            if (len >= sizeof(BOOLEAN)) a->exclude_unencrypted = *(BOOLEAN *)buf;
            break;
        case OID_DOT11_DESIRED_BSS_TYPE:
            if (len >= 4) a->desired_bss_type = *(DOT11_BSS_TYPE *)buf;
            break;
        case OID_DOT11_DESIRED_SSID_LIST:
            if (len >= sizeof(DOT11_SSID_LIST)) {
                PDOT11_SSID_LIST sl = (PDOT11_SSID_LIST)buf;
                if (sl->uNumOfEntries > 0 && sl->SSIDs[0].uSSIDLength <= 32) {
                    a->desired_ssid_len = sl->SSIDs[0].uSSIDLength;
                    RtlCopyMemory(a->desired_ssid, sl->SSIDs[0].ucSSID, a->desired_ssid_len);
                }
            }
            break;
        case OID_DOT11_ENABLED_AUTHENTICATION_ALGORITHM:
            if (len >= sizeof(DOT11_AUTH_ALGORITHM_LIST)) {
                PDOT11_AUTH_ALGORITHM_LIST al = (PDOT11_AUTH_ALGORITHM_LIST)buf;
                if (al->uNumOfEntries > 0) a->auth_algo = al->AlgorithmIds[0];
            }
            break;
        case OID_DOT11_ENABLED_UNICAST_CIPHER_ALGORITHM:
            if (len >= sizeof(DOT11_CIPHER_ALGORITHM_LIST)) {
                PDOT11_CIPHER_ALGORITHM_LIST cl = (PDOT11_CIPHER_ALGORITHM_LIST)buf;
                if (cl->uNumOfEntries > 0) a->ucast_cipher = cl->AlgorithmIds[0];
            }
            break;
        case OID_DOT11_ENABLED_MULTICAST_CIPHER_ALGORITHM:
            if (len >= sizeof(DOT11_CIPHER_ALGORITHM_LIST)) {
                PDOT11_CIPHER_ALGORITHM_LIST cl = (PDOT11_CIPHER_ALGORITHM_LIST)buf;
                if (cl->uNumOfEntries > 0) a->mcast_cipher = cl->AlgorithmIds[0];
            }
            break;
        case OID_DOT11_CIPHER_DEFAULT_KEY_ID:
            if (len >= 4) a->default_key_id = *(ULONG *)buf;
            break;
        case OID_DOT11_CIPHER_DEFAULT_KEY:
            if (len >= sizeof(DOT11_CIPHER_DEFAULT_KEY_VALUE)) {
                PDOT11_CIPHER_DEFAULT_KEY_VALUE kv = (PDOT11_CIPHER_DEFAULT_KEY_VALUE)buf;
                const UCHAR *pn, *k = ccmp_key(kv->ucKey, kv->usKeyLength, &pn);
                if (!kv->bDelete && kv->AlgorithmId == DOT11_CIPHER_ALGO_CCMP && k
                        && len >= (ULONG)(FIELD_OFFSET(DOT11_CIPHER_DEFAULT_KEY_VALUE, ucKey) + kv->usKeyLength)) {
                    iw620_set_key(a, NULL, (UCHAR)kv->uKeyIndex, FALSE, KEY_TYPE_ID_AES, k, 16, pn);
                }
            }
            break;
        case OID_DOT11_CIPHER_KEY_MAPPING_KEY:
            if (len >= sizeof(DOT11_BYTE_ARRAY) + sizeof(DOT11_CIPHER_KEY_MAPPING_KEY_VALUE)) {
                PDOT11_BYTE_ARRAY ba = (PDOT11_BYTE_ARRAY)buf;
                PDOT11_CIPHER_KEY_MAPPING_KEY_VALUE kv = (PDOT11_CIPHER_KEY_MAPPING_KEY_VALUE)ba->ucBuffer;
                const UCHAR *pn, *k = ccmp_key(kv->ucKey, kv->usKeyLength, &pn);
                if (!kv->bDelete && kv->AlgorithmId == DOT11_CIPHER_ALGO_CCMP && k
                        && len >= (ULONG)(FIELD_OFFSET(DOT11_BYTE_ARRAY, ucBuffer)
                                          + FIELD_OFFSET(DOT11_CIPHER_KEY_MAPPING_KEY_VALUE, ucKey) + kv->usKeyLength)) {
                    iw620_set_key(a, kv->PeerMacAddr, 0, TRUE, KEY_TYPE_ID_AES, k, 16, pn);
                }
            }
            break;
        case OID_DOT11_FLUSH_BSS_LIST:
            a->bss_count = 0;
            break;
        case OID_DOT11_SCAN_REQUEST:
            iw620_do_scan(a);
            iw620_update_connected_rssi(a);   /* v1.0.9: keep the connected signal bars fresh on each scan */
            break;
        case OID_DOT11_CONNECT_REQUEST:
            iw620_do_connect(a);
            break;
        case OID_DOT11_DISCONNECT_REQUEST:
            iw620_do_disconnect(a);
            break;
        case OID_DOT11_DESIRED_BSSID_LIST:
        case OID_DOT11_PMKID_LIST:
        case OID_DOT11_PRIVACY_EXEMPTION_LIST:
        case OID_DOT11_MEDIA_STREAMING_ENABLED:
        case OID_DOT11_SAFE_MODE_ENABLED:
        case OID_DOT11_POWER_MGMT_REQUEST:
        case OID_DOT11_HIDDEN_NETWORK_ENABLED:
        case OID_DOT11_UNREACHABLE_DETECTION_THRESHOLD:
        case OID_DOT11_DESIRED_PHY_LIST:
        case OID_802_3_MULTICAST_LIST:
            break;
        default:
            st = NDIS_STATUS_NOT_SUPPORTED;
            break;
        }
        return st;
    }

    if (req->RequestType == NdisRequestMethod) {
        NDIS_OID moid = req->DATA.METHOD_INFORMATION.Oid;
        if (moid == OID_DOT11_RESET_REQUEST) {
            iw620_do_disconnect(a);
            req->DATA.METHOD_INFORMATION.BytesRead = req->DATA.METHOD_INFORMATION.InputBufferLength;
            if (req->DATA.METHOD_INFORMATION.OutputBufferLength >= sizeof(DOT11_STATUS_INDICATION)) {
                PDOT11_STATUS_INDICATION si = (PDOT11_STATUS_INDICATION)req->DATA.METHOD_INFORMATION.InformationBuffer;
                si->uStatusType = DOT11_STATUS_RESET_CONFIRM;
                si->ndisStatus = NDIS_STATUS_SUCCESS;
                req->DATA.METHOD_INFORMATION.BytesWritten = sizeof(DOT11_STATUS_INDICATION);
            }
            return NDIS_STATUS_SUCCESS;
        }
        if (moid == OID_DOT11_RECV_SENSITIVITY_LIST) {
            ULONG need = sizeof(DOT11_RECV_SENSITIVITY_LIST);
            req->DATA.METHOD_INFORMATION.BytesRead = req->DATA.METHOD_INFORMATION.InputBufferLength;
            if (req->DATA.METHOD_INFORMATION.OutputBufferLength < need) {
                req->DATA.METHOD_INFORMATION.BytesNeeded = need;
                return NDIS_STATUS_BUFFER_TOO_SHORT;
            }
            PDOT11_RECV_SENSITIVITY_LIST rsl = (PDOT11_RECV_SENSITIVITY_LIST)req->DATA.METHOD_INFORMATION.InformationBuffer;
            rsl->uNumOfEntries = 1;
            rsl->uTotalNumOfEntries = 1;
            rsl->dot11RecvSensitivity[0].ucDataRate = 108;
            rsl->dot11RecvSensitivity[0].lRSSIMin = -95;
            rsl->dot11RecvSensitivity[0].lRSSIMax = -20;
            req->DATA.METHOD_INFORMATION.BytesWritten = need;
            return NDIS_STATUS_SUCCESS;
        }
        if (moid == OID_DOT11_ENUM_BSS_LIST) {
            ULONG out = 0, need = 0;
            req->DATA.METHOD_INFORMATION.BytesRead = req->DATA.METHOD_INFORMATION.InputBufferLength;
            NDIS_STATUS mst = handle_enum_bss_list(a,
                req->DATA.METHOD_INFORMATION.InformationBuffer,
                req->DATA.METHOD_INFORMATION.OutputBufferLength,
                &out, &need);
            req->DATA.METHOD_INFORMATION.BytesWritten = (mst == NDIS_STATUS_SUCCESS) ? out : 0;
            req->DATA.METHOD_INFORMATION.BytesNeeded = need;
            return mst;
        }
        return NDIS_STATUS_NOT_SUPPORTED;
    }

    return NDIS_STATUS_NOT_SUPPORTED;
}

/* ---- Miniport Lifecycle ------------------------------------------------------ */
static VOID free_adapter(PWIFI_ADAPTER a) {
    if (!a) return;
    if (a->hr_timer) ExDeleteTimer(a->hr_timer, TRUE, TRUE, NULL);
    for (ULONG i = 0; i < RXF_POOL; i++) {
        if (a->rx_nbl[i]) NdisFreeNetBufferList(a->rx_nbl[i]);
        if (a->rx_mdl[i]) IoFreeMdl(a->rx_mdl[i]);
    }
    if (a->nbl_pool) NdisFreeNetBufferListPool(a->nbl_pool);
    if (a->cmdrsp_buf) NdisMFreeSharedMemory(a->handle, CMD_BUF_SIZE, FALSE, a->cmdrsp_buf, a->cmdrsp_buf_pa);
    if (a->cmd_buf)    NdisMFreeSharedMemory(a->handle, CMD_BUF_SIZE, FALSE, a->cmd_buf, a->cmd_buf_pa);
    if (a->evt_pool)   NdisMFreeSharedMemory(a->handle, EVT_RING_SIZE * EVT_BUF_STRIDE, FALSE, a->evt_pool, a->evt_pool_pa);
    if (a->rx_pool)    NdisMFreeSharedMemory(a->handle, RX_RING_SIZE * RX_BUF_STRIDE, FALSE, a->rx_pool, a->rx_pool_pa);
    if (a->tx_pool)    NdisMFreeSharedMemory(a->handle, TX_RING_SIZE * TX_BUF_STRIDE, FALSE, a->tx_pool, a->tx_pool_pa);
    if (a->evt_ring)   NdisMFreeSharedMemory(a->handle, EVT_RING_SIZE * sizeof(ADMA_DESC), FALSE, a->evt_ring, a->evt_ring_pa);
    if (a->rx_ring)    NdisMFreeSharedMemory(a->handle, RX_RING_SIZE * sizeof(ADMA_DESC), FALSE, a->rx_ring, a->rx_ring_pa);
    if (a->tx_ring)    NdisMFreeSharedMemory(a->handle, TX_RING_SIZE * sizeof(ADMA_DESC), FALSE, a->tx_ring, a->tx_ring_pa);
    if (a->dma)        NdisMDeregisterScatterGatherDma(a->dma);
    if (a->bar2)       NdisMUnmapIoSpace(a->handle, (PVOID)a->bar2, a->bar2_len);
    if (a->bar0)       NdisMUnmapIoSpace(a->handle, (PVOID)a->bar0, a->bar0_len);
    NdisFreeSpinLock(&a->lock);
    NdisFreeMemory(a, sizeof(*a), 0);
}

static const NDIS_OID g_supported_oids[] = {
    OID_GEN_HARDWARE_STATUS, OID_GEN_MEDIA_SUPPORTED, OID_GEN_MEDIA_IN_USE,
    OID_GEN_MAXIMUM_FRAME_SIZE, OID_GEN_LINK_SPEED, OID_GEN_TRANSMIT_BLOCK_SIZE,
    OID_GEN_RECEIVE_BLOCK_SIZE, OID_GEN_VENDOR_ID, OID_GEN_VENDOR_DESCRIPTION,
    OID_GEN_CURRENT_PACKET_FILTER, OID_GEN_CURRENT_LOOKAHEAD, OID_GEN_MAXIMUM_TOTAL_SIZE,
    OID_GEN_MEDIA_CONNECT_STATUS, OID_GEN_MAXIMUM_SEND_PACKETS, OID_GEN_STATISTICS,
    OID_802_3_PERMANENT_ADDRESS, OID_802_3_CURRENT_ADDRESS, OID_802_3_MULTICAST_LIST,
    OID_802_3_MAXIMUM_LIST_SIZE, OID_DOT11_MAC_ADDRESS, OID_DOT11_CURRENT_ADDRESS,
    OID_DOT11_CURRENT_OPERATION_MODE, OID_DOT11_NIC_POWER_STATE,
    OID_DOT11_HARDWARE_PHY_STATE, OID_DOT11_CURRENT_PHY_ID, OID_DOT11_SUPPORTED_PHY_TYPES,
    OID_DOT11_DESIRED_PHY_LIST, OID_DOT11_ENUM_BSS_LIST, OID_DOT11_FLUSH_BSS_LIST,
    OID_DOT11_SCAN_REQUEST, OID_DOT11_CONNECT_REQUEST, OID_DOT11_DISCONNECT_REQUEST,
    OID_DOT11_RESET_REQUEST, OID_DOT11_AUTO_CONFIG_ENABLED, OID_DOT11_EXCLUDE_UNENCRYPTED,
    OID_DOT11_DESIRED_BSS_TYPE, OID_DOT11_DESIRED_SSID_LIST, OID_DOT11_DESIRED_BSSID_LIST,
    OID_DOT11_ENABLED_AUTHENTICATION_ALGORITHM, OID_DOT11_ENABLED_UNICAST_CIPHER_ALGORITHM,
    OID_DOT11_ENABLED_MULTICAST_CIPHER_ALGORITHM, OID_DOT11_CIPHER_DEFAULT_KEY_ID,
    OID_DOT11_CIPHER_DEFAULT_KEY, OID_DOT11_CIPHER_KEY_MAPPING_KEY, OID_DOT11_STATISTICS,
    OID_DOT11_UNICAST_USE_GROUP_ENABLED, OID_DOT11_CURRENT_CHANNEL,
    OID_DOT11_MPDU_MAX_LENGTH, OID_DOT11_SUPPORTED_POWER_LEVELS,
    OID_DOT11_CURRENT_TX_POWER_LEVEL, OID_DOT11_OPERATIONAL_RATE_SET,
    OID_DOT11_RECV_SENSITIVITY_LIST, OID_DOT11_WME_IMPLEMENTED
};

static NDIS_STATUS MiniportInitializeEx(NDIS_HANDLE handle, NDIS_HANDLE drv_ctx, PNDIS_MINIPORT_INIT_PARAMETERS params) {
    UNREFERENCED_PARAMETER(drv_ctx);
    PWIFI_ADAPTER a = (PWIFI_ADAPTER)NdisAllocateMemoryWithTagPriority(handle, sizeof(*a), PS5WIFI_TAG, NormalPoolPriority);
    if (!a) return NDIS_STATUS_RESOURCES;
    RtlZeroMemory(a, sizeof(*a));
    a->fw_assoc = TRUE;   /* v1.0.27: a firmware that kept running through a restart may still be associated */
    a->handle = handle;
    a->radio_on = TRUE;
    a->conn_rssi = -50;   /* v1.0.9: sane default until CMD_RSSI_INFO fills the live link RSSI */
    a->op_mode = DOT11_OPERATION_MODE_EXTENSIBLE_STATION;
    a->desired_bss_type = dot11_BSS_type_infrastructure;
    a->auth_algo = DOT11_AUTH_ALGO_RSNA_PSK;
    a->ucast_cipher = DOT11_CIPHER_ALGO_CCMP;
    a->mcast_cipher = DOT11_CIPHER_ALGO_CCMP;
    a->auto_config = DOT11_PHY_AUTO_CONFIG_ENABLED_FLAG | DOT11_MAC_AUTO_CONFIG_ENABLED_FLAG;
    /* Fallback locally administered MAC until GET_HW_SPEC overwrites it */
    a->perm_mac[0] = 0x02; a->perm_mac[1] = 0x50; a->perm_mac[2] = 0x53;
    a->perm_mac[3] = 0x35; a->perm_mac[4] = 0x57; a->perm_mac[5] = 0x01;
    RtlCopyMemory(a->cur_mac, a->perm_mac, 6);
    NdisAllocateSpinLock(&a->lock);

    /* Register miniport adapter registration attributes first */
    NDIS_MINIPORT_ADAPTER_REGISTRATION_ATTRIBUTES reg;
    RtlZeroMemory(&reg, sizeof(reg));
    reg.Header.Type = NDIS_OBJECT_TYPE_MINIPORT_ADAPTER_REGISTRATION_ATTRIBUTES;
    reg.Header.Revision = NDIS_MINIPORT_ADAPTER_REGISTRATION_ATTRIBUTES_REVISION_1;
    reg.Header.Size = NDIS_SIZEOF_MINIPORT_ADAPTER_REGISTRATION_ATTRIBUTES_REVISION_1;
    reg.MiniportAdapterContext = a;
    reg.AttributeFlags = NDIS_MINIPORT_ATTRIBUTES_HARDWARE_DEVICE | NDIS_MINIPORT_ATTRIBUTES_BUS_MASTER;
    reg.CheckForHangTimeInSeconds = 8;   /* v1.0.19: scans may take up to 10 s inside the OID */
    reg.InterfaceType = NdisInterfacePci;
    NDIS_STATUS st = NdisMSetMiniportAttributes(handle, (PNDIS_MINIPORT_ADAPTER_ATTRIBUTES)&reg);
    if (st != NDIS_STATUS_SUCCESS) { free_adapter(a); return st; }

    /* Map PCIe BAR0 and BAR2 */
    if (params->AllocatedResources) {
        ULONG mem_idx = 0;
        for (ULONG i = 0; i < params->AllocatedResources->Count; i++) {
            PCM_PARTIAL_RESOURCE_DESCRIPTOR d = &params->AllocatedResources->PartialDescriptors[i];
            if (d->Type == CmResourceTypeMemory) {
                PVOID va = NULL;
                st = NdisMMapIoSpace(&va, handle, d->u.Memory.Start, d->u.Memory.Length);
                if (st != NDIS_STATUS_SUCCESS) { free_adapter(a); return st; }
                if (mem_idx == 0) { a->bar0 = (volatile UCHAR *)va; a->bar0_len = d->u.Memory.Length; }
                else if (mem_idx == 1) { a->bar2 = (volatile UCHAR *)va; a->bar2_len = d->u.Memory.Length; }
                mem_idx++;
            }
        }
    }
    if (!a->bar2 && a->bar0) { a->bar2 = a->bar0; a->bar2_len = a->bar0_len; }
    if (!a->bar2) { free_adapter(a); return NDIS_STATUS_RESOURCE_CONFLICT; }

    /* DMA registration */
    NDIS_SG_DMA_DESCRIPTION dma;
    RtlZeroMemory(&dma, sizeof(dma));
    dma.Header.Type = NDIS_OBJECT_TYPE_SG_DMA_DESCRIPTION;
    dma.Header.Revision = NDIS_SG_DMA_DESCRIPTION_REVISION_1;
    dma.Header.Size = NDIS_SIZEOF_SG_DMA_DESCRIPTION_REVISION_1;
    dma.Flags = NDIS_SG_DMA_64_BIT_ADDRESS;
    dma.MaximumPhysicalMapping = 4096;
    dma.ProcessSGListHandler = NULL;
    dma.SharedMemAllocateCompleteHandler = NULL;
    (VOID)NdisMRegisterScatterGatherDma(handle, &dma, &a->dma);

    NdisMAllocateSharedMemory(handle, TX_RING_SIZE * sizeof(ADMA_DESC), FALSE, (PVOID *)&a->tx_ring, &a->tx_ring_pa);
    NdisMAllocateSharedMemory(handle, RX_RING_SIZE * sizeof(ADMA_DESC), FALSE, (PVOID *)&a->rx_ring, &a->rx_ring_pa);
    NdisMAllocateSharedMemory(handle, EVT_RING_SIZE * sizeof(ADMA_DESC), FALSE, (PVOID *)&a->evt_ring, &a->evt_ring_pa);
    NdisMAllocateSharedMemory(handle, TX_RING_SIZE * TX_BUF_STRIDE, FALSE, (PVOID *)&a->tx_pool, &a->tx_pool_pa);
    NdisMAllocateSharedMemory(handle, RX_RING_SIZE * RX_BUF_STRIDE, FALSE, (PVOID *)&a->rx_pool, &a->rx_pool_pa);
    NdisMAllocateSharedMemory(handle, EVT_RING_SIZE * EVT_BUF_STRIDE, FALSE, (PVOID *)&a->evt_pool, &a->evt_pool_pa);
    NdisMAllocateSharedMemory(handle, CMD_BUF_SIZE, FALSE, (PVOID *)&a->cmd_buf, &a->cmd_buf_pa);
    NdisMAllocateSharedMemory(handle, CMD_BUF_SIZE, FALSE, (PVOID *)&a->cmdrsp_buf, &a->cmdrsp_buf_pa);

    if (!a->tx_ring || !a->rx_ring || !a->evt_ring || !a->tx_pool || !a->rx_pool || !a->evt_pool || !a->cmd_buf || !a->cmdrsp_buf) {
        free_adapter(a);
        return NDIS_STATUS_RESOURCES;
    }

    /* RX NBL pool */
    NET_BUFFER_LIST_POOL_PARAMETERS pp;
    RtlZeroMemory(&pp, sizeof(pp));
    pp.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
    pp.Header.Revision = NET_BUFFER_LIST_POOL_PARAMETERS_REVISION_1;
    pp.Header.Size = NDIS_SIZEOF_NET_BUFFER_LIST_POOL_PARAMETERS_REVISION_1;
    pp.ProtocolId = NDIS_PROTOCOL_ID_DEFAULT;
    pp.fAllocateNetBuffer = TRUE;
    pp.PoolTag = PS5WIFI_TAG;
    a->nbl_pool = NdisAllocateNetBufferListPool(handle, &pp);
    if (!a->nbl_pool) { free_adapter(a); return NDIS_STATUS_RESOURCES; }

    for (ULONG i = 0; i < RXF_POOL; i++) {
        a->rx_mdl[i] = IoAllocateMdl(a->rx_dot11_buf[i], 2048, FALSE, FALSE, NULL);
        if (!a->rx_mdl[i]) { free_adapter(a); return NDIS_STATUS_RESOURCES; }
        MmBuildMdlForNonPagedPool(a->rx_mdl[i]);
        a->rx_nbl[i] = NdisAllocateNetBufferAndNetBufferList(a->nbl_pool, 0, 0, a->rx_mdl[i], 0, 0);
        if (!a->rx_nbl[i]) { free_adapter(a); return NDIS_STATUS_RESOURCES; }
        a->rxf_free[a->rxf_free_n++] = (USHORT)i;   /* v1.0.25 */
        a->rxf_next[i] = RXF_END;                   /* v1.0.29 */
    }

    KeInitializeSpinLock(&a->tx_lock);

    /* Bring up IW620 hardware (non-fatal if FW missing so diagnostics stay readable) */
    (VOID)iw620_hw_init(a);

    /* General attributes */
    NDIS_MINIPORT_ADAPTER_GENERAL_ATTRIBUTES gen;
    RtlZeroMemory(&gen, sizeof(gen));
    gen.Header.Type = NDIS_OBJECT_TYPE_MINIPORT_ADAPTER_GENERAL_ATTRIBUTES;
    gen.Header.Revision = NDIS_MINIPORT_ADAPTER_GENERAL_ATTRIBUTES_REVISION_2;
    gen.Header.Size = NDIS_SIZEOF_MINIPORT_ADAPTER_GENERAL_ATTRIBUTES_REVISION_2;
    gen.MediaType = NdisMediumNative802_11;
    gen.PhysicalMediumType = NdisPhysicalMediumNative802_11;
    gen.MtuSize = 1500;
    gen.MaxXmitLinkSpeed = 1201000000ULL;
    gen.MaxRcvLinkSpeed  = 1201000000ULL;
    gen.XmitLinkSpeed = NDIS_LINK_SPEED_UNKNOWN;
    gen.RcvLinkSpeed  = NDIS_LINK_SPEED_UNKNOWN;
    gen.MediaConnectState = MediaConnectStateDisconnected;
    gen.MediaDuplexState = MediaDuplexStateHalf;
    gen.LookaheadSize = 1500;
    gen.MacOptions = NDIS_MAC_OPTION_COPY_LOOKAHEAD_DATA | NDIS_MAC_OPTION_TRANSFERS_NOT_PEND | NDIS_MAC_OPTION_NO_LOOPBACK;
    gen.SupportedPacketFilters = NDIS_PACKET_TYPE_DIRECTED | NDIS_PACKET_TYPE_MULTICAST |
                                 NDIS_PACKET_TYPE_ALL_MULTICAST | NDIS_PACKET_TYPE_BROADCAST |
                                 NDIS_PACKET_TYPE_802_11_DIRECTED_DATA | NDIS_PACKET_TYPE_802_11_BROADCAST_DATA |
                                 NDIS_PACKET_TYPE_802_11_MULTICAST_DATA | NDIS_PACKET_TYPE_802_11_ALL_MULTICAST_DATA;
    gen.MaxMulticastListSize = 32;
    gen.MacAddressLength = 6;
    RtlCopyMemory(gen.PermanentMacAddress, a->perm_mac, 6);
    RtlCopyMemory(gen.CurrentMacAddress, a->cur_mac, 6);
    gen.AccessType = NET_IF_ACCESS_BROADCAST;
    gen.DirectionType = NET_IF_DIRECTION_SENDRECEIVE;
    gen.ConnectionType = NET_IF_CONNECTION_DEDICATED;
    gen.IfType = IF_TYPE_IEEE80211;
    gen.IfConnectorPresent = TRUE;
    gen.SupportedStatistics = NDIS_STATISTICS_FLAGS_VALID_DIRECTED_FRAMES_RCV |
                              NDIS_STATISTICS_FLAGS_VALID_DIRECTED_FRAMES_XMIT;
    gen.SupportedOidList = (PNDIS_OID)g_supported_oids;
    gen.SupportedOidListLength = sizeof(g_supported_oids);
    st = NdisMSetMiniportAttributes(handle, (PNDIS_MINIPORT_ADAPTER_ATTRIBUTES)&gen);
    if (st != NDIS_STATUS_SUCCESS) { free_adapter(a); return st; }

    /* Native 802.11 ExtSTA attributes */
    DOT11_EXTSTA_ATTRIBUTES ext;
    DOT11_AUTH_CIPHER_PAIR pairs[8];
    DOT11_AUTH_CIPHER_PAIR adhoc_pairs[1];
    DOT11_SUPPORTED_PHY_TYPES phy_types;
    DOT11_PHY_ATTRIBUTES phys[2];
    NDIS_MINIPORT_ADAPTER_NATIVE_802_11_ATTRIBUTES n11;

    RtlZeroMemory(&ext, sizeof(ext));
    ext.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
    ext.Header.Revision = DOT11_EXTSTA_ATTRIBUTES_REVISION_2;
    ext.Header.Size = RTL_SIZEOF_THROUGH_FIELD(DOT11_EXTSTA_ATTRIBUTES, pAdhocSupportedMcastAlgoPairs);
    ext.uScanSSIDListSize = 4;
    ext.uDesiredBSSIDListSize = 8;
    ext.uDesiredSSIDListSize = 1;
    ext.uExcludedMacAddressListSize = 4;
    ext.uPrivacyExemptionListSize = 32;
    ext.uKeyMappingTableSize = 4;
    ext.uDefaultKeyTableSize = 4;
    ext.uWEPKeyValueMaxLength = 13;
    ext.uPMKIDCacheSize = 3;
    ext.uMaxNumPerSTADefaultKeyTables = 0;
    ext.bStrictlyOrderedServiceClassImplemented = FALSE;
    ext.ucSupportedQoSProtocolFlags = 0;
    ext.bSafeModeImplemented = FALSE;

    pairs[0].AuthAlgoId = DOT11_AUTH_ALGO_80211_OPEN; pairs[0].CipherAlgoId = DOT11_CIPHER_ALGO_NONE;
    pairs[1].AuthAlgoId = DOT11_AUTH_ALGO_80211_OPEN; pairs[1].CipherAlgoId = DOT11_CIPHER_ALGO_WEP40;
    pairs[2].AuthAlgoId = DOT11_AUTH_ALGO_80211_OPEN; pairs[2].CipherAlgoId = DOT11_CIPHER_ALGO_WEP104;
    pairs[3].AuthAlgoId = DOT11_AUTH_ALGO_80211_OPEN; pairs[3].CipherAlgoId = DOT11_CIPHER_ALGO_WEP;
    pairs[4].AuthAlgoId = DOT11_AUTH_ALGO_RSNA;       pairs[4].CipherAlgoId = DOT11_CIPHER_ALGO_CCMP;
    pairs[5].AuthAlgoId = DOT11_AUTH_ALGO_RSNA_PSK;   pairs[5].CipherAlgoId = DOT11_CIPHER_ALGO_CCMP;
    pairs[6].AuthAlgoId = DOT11_AUTH_ALGO_WPA;        pairs[6].CipherAlgoId = DOT11_CIPHER_ALGO_CCMP;
    pairs[7].AuthAlgoId = DOT11_AUTH_ALGO_WPA_PSK;    pairs[7].CipherAlgoId = DOT11_CIPHER_ALGO_CCMP;
    ext.uInfraNumSupportedUcastAlgoPairs = 8;
    ext.pInfraSupportedUcastAlgoPairs = pairs;
    ext.uInfraNumSupportedMcastAlgoPairs = 8;
    ext.pInfraSupportedMcastAlgoPairs = pairs;
    adhoc_pairs[0].AuthAlgoId = DOT11_AUTH_ALGO_80211_OPEN; adhoc_pairs[0].CipherAlgoId = DOT11_CIPHER_ALGO_NONE;
    ext.uAdhocNumSupportedUcastAlgoPairs = 1;
    ext.pAdhocSupportedUcastAlgoPairs = adhoc_pairs;
    ext.uAdhocNumSupportedMcastAlgoPairs = 1;
    ext.pAdhocSupportedMcastAlgoPairs = adhoc_pairs;

    RtlZeroMemory(&phy_types, sizeof(phy_types));
    phy_types.uNumOfEntries = 1;
    phy_types.uTotalNumOfEntries = 1;
    phy_types.dot11PHYType[0] = dot11_phy_type_erp;

    RtlZeroMemory(phys, sizeof(phys));
    phys[0].Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
    phys[0].Header.Revision = DOT11_PHY_ATTRIBUTES_REVISION_1;
    phys[0].Header.Size = sizeof(DOT11_PHY_ATTRIBUTES);
    phys[0].PhyType = dot11_phy_type_erp;
    phys[0].bHardwarePhyState = TRUE;
    phys[0].bSoftwarePhyState = TRUE;
    phys[0].bCFPollable = FALSE;
    phys[0].uMPDUMaxLength = 2346;
    phys[0].TempType = dot11_temp_type_1;
    phys[0].DiversitySupport = dot11_diversity_support_dynamic;
    phys[0].uNumberSupportedPowerLevels = 1;
    phys[0].TxPowerLevels[0] = 100;
    phys[0].uNumDataRateMappingEntries = 5;
    phys[0].DataRateMappingEntries[0].ucDataRateIndex = 2;   phys[0].DataRateMappingEntries[0].usDataRateValue = 2;
    phys[0].DataRateMappingEntries[1].ucDataRateIndex = 4;   phys[0].DataRateMappingEntries[1].usDataRateValue = 4;
    phys[0].DataRateMappingEntries[2].ucDataRateIndex = 11;  phys[0].DataRateMappingEntries[2].usDataRateValue = 11;
    phys[0].DataRateMappingEntries[3].ucDataRateIndex = 22;  phys[0].DataRateMappingEntries[3].usDataRateValue = 22;
    phys[0].DataRateMappingEntries[4].ucDataRateIndex = 108; phys[0].DataRateMappingEntries[4].usDataRateValue = 108;
    phys[0].SupportedDataRatesValue.ucSupportedTxDataRatesValue[0] = 2;
    phys[0].SupportedDataRatesValue.ucSupportedTxDataRatesValue[1] = 4;
    phys[0].SupportedDataRatesValue.ucSupportedTxDataRatesValue[2] = 11;
    phys[0].SupportedDataRatesValue.ucSupportedTxDataRatesValue[3] = 22;
    phys[0].SupportedDataRatesValue.ucSupportedTxDataRatesValue[4] = 108;
    RtlCopyMemory(phys[0].SupportedDataRatesValue.ucSupportedRxDataRatesValue,
                  phys[0].SupportedDataRatesValue.ucSupportedTxDataRatesValue, 5);

    phys[1] = phys[0];
    phys[1].PhyType = dot11_phy_type_ofdm;

    RtlZeroMemory(&n11, sizeof(n11));
    n11.Header.Type = NDIS_OBJECT_TYPE_MINIPORT_ADAPTER_NATIVE_802_11_ATTRIBUTES;
    n11.Header.Revision = NDIS_MINIPORT_ADAPTER_802_11_ATTRIBUTES_REVISION_2;
    n11.Header.Size = NDIS_SIZEOF_MINIPORT_ADAPTER_NATIVE_802_11_ATTRIBUTES_REVISION_2;
    n11.OpModeCapability = DOT11_OPERATION_MODE_EXTENSIBLE_STATION;
    n11.NumOfTXBuffers = TX_RING_SIZE;
    n11.NumOfRXBuffers = RX_RING_SIZE;
    n11.MultiDomainCapabilityImplemented = FALSE;
    n11.NumSupportedPhys = 2;
    n11.SupportedPhyAttributes = phys;
    n11.ExtSTAAttributes = &ext;
    st = NdisMSetMiniportAttributes(handle, (PNDIS_MINIPORT_ADAPTER_ATTRIBUTES)&n11);
    if (st != NDIS_STATUS_SUCCESS) {
        diag_write_dword(L"N11AttrErr", (ULONG)st);
        free_adapter(a);
        return st;
    }

    a->rx_active_until = 0;

    /* v1.0.9.9: start adaptive high-resolution RX/Event timer (0.25 ms active / 4 ms idle) */
    a->hr_timer = ExAllocateTimer(HighResPollTimer, a, EX_TIMER_HIGH_RESOLUTION);
    if (!a->hr_timer) { free_adapter(a); return NDIS_STATUS_RESOURCES; }
    {
        EXT_SET_PARAMETERS sp;
        ExInitializeSetTimerParameters(&sp);
        sp.NoWakeTolerance = 0;
        ExSetTimer(a->hr_timer, -40000LL, 0, &sp);
    }

    return NDIS_STATUS_SUCCESS;
}

static VOID bus_master_off(PWIFI_ADAPTER a) {   /* PCI command bit 2: the card can no longer write into host memory */
    USHORT cmd = 0;
    if (NdisMGetBusData(a->handle, PCI_WHICHSPACE_CONFIG, 4, &cmd, sizeof(cmd)) == sizeof(cmd)) {
        cmd &= (USHORT)~0x0004u;
        (VOID)NdisMSetBusData(a->handle, PCI_WHICHSPACE_CONFIG, 4, &cmd, sizeof(cmd));
    }
}

static VOID MiniportHaltEx(NDIS_HANDLE ctx, NDIS_HALT_ACTION action) {
    UNREFERENCED_PARAMETER(action);
    PWIFI_ADAPTER a = (PWIFI_ADAPTER)ctx;
    InterlockedExchange(&a->halting, 1);
    if (a->hr_timer) { ExDeleteTimer(a->hr_timer, TRUE, TRUE, NULL); a->hr_timer = NULL; }
    KeFlushQueuedDpcs();   /* v1.0.9.4: drain any in-flight RX DPC (halting=1 stops it re-queuing) */
    /* v1.0.7: no FUNC_SHUTDOWN - after it the IW620 core stays down (every register 0xFFFFFFFF, no FLR, a bus reset does not
     * revive it) until the console is powered off, so a driver restart or a Windows restart left Wi-Fi dead. Bus mastering
     * off stops its DMA; the firmware keeps running and the next start finds it ready (FIRMWARE_READY_PCIE). */
    if (a->hw_ready) bus_master_off(a);
    free_adapter(a);
}

static NDIS_STATUS MiniportPause(NDIS_HANDLE ctx, PNDIS_MINIPORT_PAUSE_PARAMETERS p) {
    UNREFERENCED_PARAMETER(p);
    InterlockedExchange(&((PWIFI_ADAPTER)ctx)->paused, 1);
    return NDIS_STATUS_SUCCESS;
}

static NDIS_STATUS MiniportRestart(NDIS_HANDLE ctx, PNDIS_MINIPORT_RESTART_PARAMETERS p) {
    UNREFERENCED_PARAMETER(p);
    InterlockedExchange(&((PWIFI_ADAPTER)ctx)->paused, 0);
    return NDIS_STATUS_SUCCESS;
}

static VOID MiniportReturnNbls(NDIS_HANDLE ctx, PNET_BUFFER_LIST nbl, ULONG flags) {
    UNREFERENCED_PARAMETER(ctx); UNREFERENCED_PARAMETER(nbl); UNREFERENCED_PARAMETER(flags);
}

static VOID MiniportCancelSend(NDIS_HANDLE ctx, PVOID id) {
    UNREFERENCED_PARAMETER(ctx); UNREFERENCED_PARAMETER(id);
}

static VOID MiniportCancelOid(NDIS_HANDLE ctx, PVOID id) {
    UNREFERENCED_PARAMETER(ctx); UNREFERENCED_PARAMETER(id);
}

/* v1.0.5: at shutdown/restart the IW620 must stop writing into host memory. The restart goes through the
 * PSWloader firmware (warm re-entry) without a power cycle, so a running RX/event DMA ring would keep writing
 * into memory that now belongs to the loader and the firmware: leave the BSS, then bus mastering off (v1.0.7: no FUNC_SHUTDOWN any
 * more, it left the IW620 core down until power-off). On a bugcheck (high IRQL) only the flag is set. */
static VOID MiniportShutdownEx(NDIS_HANDLE ctx, NDIS_SHUTDOWN_ACTION action) {
    PWIFI_ADAPTER a = (PWIFI_ADAPTER)ctx;
    InterlockedExchange(&a->halting, 1);
    if (action != NdisShutdownPowerOff || KeGetCurrentIrql() > DISPATCH_LEVEL) return;
    if (a->hr_timer) ExCancelTimer(a->hr_timer, NULL);
    if (a->hw_ready) {
        if (a->connected) {
            CMD_DEAUTH_BODY d;
            RtlCopyMemory(d.mac_addr, a->assoc_bssid, 6);
            d.reason_code = 3;
            (VOID)iw620_exec_cmd(a, CMD_802_11_DEAUTH, &d, sizeof(d), NULL, NULL, 500);
        }
        a->hw_ready = FALSE;   /* v1.0.7: no FUNC_SHUTDOWN (see MiniportHaltEx) - the firmware stays up for the restart */
    }
    bus_master_off(a);
}

static VOID MiniportDevicePnPEvent(NDIS_HANDLE ctx, PNET_DEVICE_PNP_EVENT ev) {
    UNREFERENCED_PARAMETER(ctx); UNREFERENCED_PARAMETER(ev);
}

static BOOLEAN MiniportCheckForHang(NDIS_HANDLE ctx) {
    PWIFI_ADAPTER a = (PWIFI_ADAPTER)ctx;
    if (a && !a->halting) iw620_diag_flush(a);   /* v1.0.18: NDIS 6 calls this at PASSIVE_LEVEL every few seconds */
    return FALSE;
}

static NDIS_STATUS MiniportResetEx(NDIS_HANDLE ctx, PBOOLEAN addr_reset) {
    UNREFERENCED_PARAMETER(ctx);
    *addr_reset = FALSE;
    return NDIS_STATUS_SUCCESS;
}

static VOID DriverUnload(PDRIVER_OBJECT drv) {
    UNREFERENCED_PARAMETER(drv);
    if (g_driver) NdisMDeregisterMiniportDriver(g_driver);
}

NTSTATUS DriverEntry(PDRIVER_OBJECT drv, PUNICODE_STRING reg) {
    if (!g_reloc_anchor) return STATUS_UNSUCCESSFUL;
    NDIS_MINIPORT_DRIVER_CHARACTERISTICS ch;
    RtlZeroMemory(&ch, sizeof(ch));
    ch.Header.Type = NDIS_OBJECT_TYPE_MINIPORT_DRIVER_CHARACTERISTICS;
    ch.Header.Revision = NDIS_MINIPORT_DRIVER_CHARACTERISTICS_REVISION_2;
    ch.Header.Size = NDIS_SIZEOF_MINIPORT_DRIVER_CHARACTERISTICS_REVISION_2;
    ch.MajorNdisVersion = 6;
    ch.MinorNdisVersion = 20;
    ch.MajorDriverVersion = 1;
    ch.MinorDriverVersion = 0;
    ch.InitializeHandlerEx = MiniportInitializeEx;
    ch.HaltHandlerEx = MiniportHaltEx;
    ch.UnloadHandler = DriverUnload;
    ch.PauseHandler = MiniportPause;
    ch.RestartHandler = MiniportRestart;
    ch.OidRequestHandler = MiniportOidRequest;
    ch.SendNetBufferListsHandler = MiniportSendNbls;
    ch.ReturnNetBufferListsHandler = MiniportReturnNbls;
    ch.CancelSendHandler = MiniportCancelSend;
    ch.CheckForHangHandlerEx = MiniportCheckForHang;
    ch.ResetHandlerEx = MiniportResetEx;
    ch.DevicePnPEventNotifyHandler = MiniportDevicePnPEvent;
    ch.ShutdownHandlerEx = MiniportShutdownEx;
    ch.CancelOidRequestHandler = MiniportCancelOid;
    return NdisMRegisterMiniportDriver(drv, reg, NULL, &ch, &g_driver);
}
