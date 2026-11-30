/* pswcks.c v1.1 - PSWloader v1.3 WinPE helper
 * v1.1 (otherwise Windows Setup lists no PS5 disk): Windows PE has no Custom Kernel Signers licence (its
 *    ProductPolicy has no CodeIntegrity-AllowConfigurablePolicy-CustomKernelSigners), so Windows Setup runs with test
 *    signing like v1.2 and the stick must not carry the .cip on its ESP (the firmware would switch Secure Boot on for
 *    the stick). The source is PSW\cks\<policy>.cip now (old place still read). Only ESPs that Windows Setup creates or
 *    whose BCD it rewrites in this session get the policy - an existing Windows on another disk (v1.2 or older, test
 *    signing) is left alone, it would start with Secure Boot and without its drivers otherwise.
 * 1. Hides empty 0-byte removable USB disks (e.g. empty SD/MicroSD card reader LUNs)
 *    for the WinPE session via CM_Disable_DevNode so Windows Setup doesn't list 0 KB drives.
 *    Drives with media (> 0 bytes) or non-USB disks (NVMe/SATA) are never touched.
 * 2. Polls all volumes (including unmounted GPT EFI System Partitions on NVMe & USB)
 *    via Win32 FindFirstVolumeW/FindNextVolumeW (no drive letters, no mountvol, no VDS).
 *    The instant Windows Setup creates \EFI\Microsoft\Boot\bootmgfw.efi on a target ESP,
 *    writes the signed PS5-CKS-2026 .cip policy, \PSWloader\version.txt ("v1.3"), and
 *    \PSWloader\installing.flag ("1") with FlushFileBuffers before Phase-1 reboot.
 */
#ifndef UNICODE
#define UNICODE
#define _UNICODE
#endif
#include <windows.h>
#include <initguid.h>
#include <winioctl.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <stdio.h>

static const wchar_t kCipName[] = L"{C8424424-16CB-4E5F-A0D9-4B7DDF387BFE}.cip";

static void log_line(const wchar_t *logPath, const char *msg)
{
    if (!logPath || !logPath[0]) return;
    HANDLE h = CreateFileW(logPath, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return;
    DWORD wr = 0;
    WriteFile(h, msg, (DWORD)lstrlenA(msg), &wr, NULL);
    FlushFileBuffers(h);
    CloseHandle(h);
}

static void hide_empty_usb_disks(const wchar_t *logPath)
{
    HDEVINFO hDev = SetupDiGetClassDevsW(&GUID_DEVINTERFACE_DISK, NULL, NULL,
                                         DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (hDev == INVALID_HANDLE_VALUE) return;

    SP_DEVICE_INTERFACE_DATA ifData;
    ifData.cbSize = sizeof(ifData);
    for (DWORD idx = 0; SetupDiEnumDeviceInterfaces(hDev, NULL, &GUID_DEVINTERFACE_DISK, idx, &ifData); idx++) {
        DWORD req = 0;
        SetupDiGetDeviceInterfaceDetailW(hDev, &ifData, NULL, 0, &req, NULL);
        if (req == 0 || req > 4096) continue;

        BYTE buf[4096];
        SP_DEVICE_INTERFACE_DETAIL_DATA_W *det = (SP_DEVICE_INTERFACE_DETAIL_DATA_W *)buf;
        det->cbSize = sizeof(*det);
        SP_DEVINFO_DATA devInfo;
        devInfo.cbSize = sizeof(devInfo);
        if (!SetupDiGetDeviceInterfaceDetailW(hDev, &ifData, det, req, NULL, &devInfo)) continue;

        HANDLE hd = CreateFileW(det->DevicePath, 0, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                NULL, OPEN_EXISTING, 0, NULL);
        if (hd == INVALID_HANDLE_VALUE) continue;

        /* Check disk length (works even when pswdisk rewrites USB card readers to SATA/non-removable):
         * any disk reporting 0 bytes or no media (ERROR_NOT_READY / ERROR_NO_MEDIA_IN_DRIVE) is an empty slot. */
        GET_LENGTH_INFORMATION li;
        ZeroMemory(&li, sizeof(li));
        DWORD ret = 0;
        BOOL gotLen = DeviceIoControl(hd, IOCTL_DISK_GET_LENGTH_INFO, NULL, 0,
                                      &li, sizeof(li), &ret, NULL);
        DWORD err = gotLen ? 0 : GetLastError();
        CloseHandle(hd);

        int isEmpty = (gotLen && li.Length.QuadPart == 0) ||
                      (!gotLen && (err == ERROR_NOT_READY ||
                                   err == ERROR_NO_MEDIA_IN_DRIVE ||
                                   err == ERROR_MEDIA_CHANGED));
        if (isEmpty) {
            CONFIGRET cr = CM_Disable_DevNode(devInfo.DevInst, CM_DISABLE_UI_NOT_OK);
            char pathA[256] = "", msg[512];
            WideCharToMultiByte(CP_ACP, 0, det->DevicePath, -1, pathA, sizeof(pathA) - 1, NULL, NULL);
            _snprintf(msg, sizeof(msg), "[pswcks] Hidden 0-byte empty disk (err=%lu cr=0x%lX): %s\r\n",
                      (unsigned long)err, (unsigned long)cr, pathA);
            log_line(logPath, msg);
        }
    }
    SetupDiDestroyDeviceInfoList(hDev);
}

static int file_exists_size(const wchar_t *path, DWORD expectedSize)
{
    WIN32_FILE_ATTRIBUTE_DATA fad;
    if (!GetFileAttributesExW(path, GetFileExInfoStandard, &fad)) return 0;
    if (fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) return 0;
    if (expectedSize == (DWORD)-1) return 1;
    return (fad.nFileSizeHigh == 0 && fad.nFileSizeLow == expectedSize);
}

/* v1.1: last write time of <vol>EFI\Microsoft\Boot\BCD, 0 if there is none */
static ULONGLONG bcd_time(const wchar_t *vol)
{
    wchar_t p[MAX_PATH + 96];
    WIN32_FILE_ATTRIBUTE_DATA a;
    _snwprintf(p, MAX_PATH + 96, L"%sEFI\\Microsoft\\Boot\\BCD", vol);
    if (!GetFileAttributesExW(p, GetFileExInfoStandard, &a)) return 0;
    return ((ULONGLONG)a.ftLastWriteTime.dwHighDateTime << 32) | a.ftLastWriteTime.dwLowDateTime;
}

#define PSW_MAX_OLD 32
static wchar_t g_oldVol[PSW_MAX_OLD][MAX_PATH];
static ULONGLONG g_oldBcd[PSW_MAX_OLD];
static int g_oldN;

static int write_file_flush(const wchar_t *path, const void *data, DWORD len)
{
    HANDLE h = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ,
                           NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    DWORD wr = 0;
    BOOL ok = WriteFile(h, data, len, &wr, NULL);
    FlushFileBuffers(h);
    CloseHandle(h);
    return (ok && wr == len);
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE hPrev, LPWSTR lpCmdLine, int nShow)
{
    (void)hInst; (void)hPrev; (void)nShow;

    /* Extract stick root (e.g. "D:" or "D:\") from command line */
    wchar_t srcRoot[MAX_PATH] = L"";
    if (lpCmdLine && lpCmdLine[0]) {
        const wchar_t *p = lpCmdLine;
        while (*p == L' ' || *p == L'\t' || *p == L'"') p++;
        int i = 0;
        while (*p && *p != L'"' && *p != L' ' && *p != L'\t' && i < MAX_PATH - 1) {
            srcRoot[i++] = *p++;
        }
        while (i > 0 && srcRoot[i - 1] == L'\\') i--;
        srcRoot[i] = 0;
    }
    if (!srcRoot[0]) return 1;

    wchar_t logPath[MAX_PATH], cipSrc[MAX_PATH];
    _snwprintf(logPath, MAX_PATH, L"%s\\PSW\\psw-cks-sync.log", srcRoot);
    _snwprintf(cipSrc, MAX_PATH, L"%s\\PSW\\cks\\%s", srcRoot, kCipName);
    if (GetFileAttributesW(cipSrc) == INVALID_FILE_ATTRIBUTES)   /* v1.1: stick layout of v1.3-beta */
        _snwprintf(cipSrc, MAX_PATH, L"%s\\EFI\\Microsoft\\Boot\\CiPolicies\\Active\\%s", srcRoot, kCipName);

    /* Hide empty 0-byte removable USB disks (e.g. empty card readers) for this WinPE session */
    hide_empty_usb_disks(logPath);

    /* Read signed .cip into RAM once at startup */
    HANDLE hf = CreateFileW(cipSrc, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (hf == INVALID_HANDLE_VALUE) {
        log_line(logPath, "[pswcks] ERROR: source .cip not found\r\n");
        return 2;
    }
    DWORD cipLen = GetFileSize(hf, NULL);
    if (cipLen == INVALID_FILE_SIZE || cipLen == 0 || cipLen > 1024 * 1024) {
        CloseHandle(hf);
        log_line(logPath, "[pswcks] ERROR: invalid source .cip size\r\n");
        return 3;
    }
    BYTE *cipBuf = (BYTE *)HeapAlloc(GetProcessHeap(), 0, cipLen);
    DWORD rd = 0;
    if (!cipBuf || !ReadFile(hf, cipBuf, cipLen, &rd, NULL) || rd != cipLen) {
        CloseHandle(hf);
        log_line(logPath, "[pswcks] ERROR: failed reading source .cip\r\n");
        return 4;
    }
    CloseHandle(hf);

    char msg[512];
    _snprintf(msg, sizeof(msg), "[pswcks] v1.1 started (cip=%lu bytes), watching volumes every 500ms\r\n", (unsigned long)cipLen);
    log_line(logPath, msg);

    /* v1.1: Windows installations that exist before Windows Setup writes anything - their ESP is only touched when
     * Setup rewrites its BCD (Setup reuses an existing ESP on the target disk) */
    {
        wchar_t vol[MAX_PATH];
        HANDLE hv = FindFirstVolumeW(vol, MAX_PATH);
        if (hv != INVALID_HANDLE_VALUE) {
            do {
                wchar_t pBoot[MAX_PATH + 96];
                size_t vl = lstrlenW(vol);
                if (vl == 0 || vl > MAX_PATH - 96 || g_oldN >= PSW_MAX_OLD) continue;
                _snwprintf(pBoot, MAX_PATH + 96, L"%sEFI\\Microsoft\\Boot\\bootmgfw.efi", vol);
                if (GetFileAttributesW(pBoot) == INVALID_FILE_ATTRIBUTES) continue;
                lstrcpynW(g_oldVol[g_oldN], vol, MAX_PATH);
                g_oldBcd[g_oldN] = bcd_time(vol);
                g_oldN++;
                char volA[128] = "";
                WideCharToMultiByte(CP_ACP, 0, vol, -1, volA, sizeof(volA) - 1, NULL, NULL);
                _snprintf(msg, sizeof(msg), "[pswcks] existing Windows ESP %s - left alone unless Setup rewrites its BCD\r\n", volA);
                log_line(logPath, msg);
            } while (FindNextVolumeW(hv, vol, MAX_PATH));
            FindVolumeClose(hv);
        }
    }

    for (;;) {
        wchar_t vol[MAX_PATH];
        HANDLE hv = FindFirstVolumeW(vol, MAX_PATH);
        if (hv != INVALID_HANDLE_VALUE) {
            do {
                size_t vl = lstrlenW(vol);
                if (vl == 0 || vl > MAX_PATH - 96) continue;

                wchar_t pBoot[MAX_PATH + 96], pWim[MAX_PATH + 96];
                _snwprintf(pBoot, MAX_PATH + 96, L"%sEFI\\Microsoft\\Boot\\bootmgfw.efi", vol);
                _snwprintf(pWim,  MAX_PATH + 96, L"%ssources\\boot.wim", vol);

                /* Target ESP: has bootmgfw.efi and is NOT the Windows Setup USB stick */
                if (GetFileAttributesW(pBoot) != INVALID_FILE_ATTRIBUTES &&
                    GetFileAttributesW(pWim)  == INVALID_FILE_ATTRIBUTES) {
                    int skip = 0;
                    for (int k = 0; k < g_oldN; k++)
                        if (!lstrcmpiW(g_oldVol[k], vol)) { skip = (bcd_time(vol) == g_oldBcd[k]); break; }
                    if (skip) continue;   /* v1.1: an existing Windows that this Setup has not touched */

                    wchar_t dCi1[MAX_PATH + 96], dCi2[MAX_PATH + 96], fCip[MAX_PATH + 128];
                    wchar_t dPsw[MAX_PATH + 96], fVer[MAX_PATH + 96], fFlg[MAX_PATH + 96];
                    _snwprintf(dCi1, MAX_PATH + 96,  L"%sEFI\\Microsoft\\Boot\\CiPolicies", vol);
                    _snwprintf(dCi2, MAX_PATH + 96,  L"%sEFI\\Microsoft\\Boot\\CiPolicies\\Active", vol);
                    _snwprintf(fCip, MAX_PATH + 128, L"%sEFI\\Microsoft\\Boot\\CiPolicies\\Active\\%s", vol, kCipName);
                    _snwprintf(dPsw, MAX_PATH + 96,  L"%sPSWloader", vol);
                    _snwprintf(fVer, MAX_PATH + 96,  L"%sPSWloader\\version.txt", vol);
                    _snwprintf(fFlg, MAX_PATH + 96,  L"%sPSWloader\\installing.flag", vol);

                    int didWork = 0;
                    int okCip = 1, okVer = 1, okFlg = 1;

                    if (!file_exists_size(fCip, cipLen)) {
                        CreateDirectoryW(dCi1, NULL);
                        CreateDirectoryW(dCi2, NULL);
                        okCip = write_file_flush(fCip, cipBuf, cipLen);
                        didWork = 1;
                    }
                    if (!file_exists_size(fVer, 4)) {
                        CreateDirectoryW(dPsw, NULL);
                        okVer = write_file_flush(fVer, "v1.3", 4);
                        didWork = 1;
                    }
                    if (!file_exists_size(fFlg, 1)) {
                        CreateDirectoryW(dPsw, NULL);
                        okFlg = write_file_flush(fFlg, "1", 1);
                        didWork = 1;
                    }

                    if (didWork) {
                        char volA[128] = "";
                        WideCharToMultiByte(CP_ACP, 0, vol, -1, volA, sizeof(volA) - 1, NULL, NULL);
                        _snprintf(msg, sizeof(msg), "[pswcks] Synced target ESP %s -> cip=%d ver=%d flag=%d (err=%lu)\r\n",
                                  volA, okCip, okVer, okFlg, (unsigned long)GetLastError());
                        log_line(logPath, msg);
                    }
                }
            } while (FindNextVolumeW(hv, vol, MAX_PATH));
            FindVolumeClose(hv);
        }
        Sleep(500);
    }
    return 0;
}
