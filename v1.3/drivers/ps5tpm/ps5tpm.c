/*
 * ps5tpm.sys (PSWloader v1.3-beta) — Bare-Metal Software TPM 2.0 CRB Provider
 *
 * Bridges Windows 11's unmodified native tpm.sys (bound to ACPI\MSFT0101 + ACPI TPM2 CRB)
 * to our userspace TPM 2.0 reference engine (ps5tpmd.exe, ms-tpm-20-ref + persistent NV + EK cert).
 * Handles CRB locality/ready handshakes and early-boot TPM2_Startup/SelfTest/GetCapability
 * directly in kernel mode so tpm.sys initializes cleanly from millisecond 1.
 */
#include <ntddk.h>

#define PS5TPM_TAG 'MPT5'
#define PS5TPM_DEV_NAME  L"\\Device\\Ps5Tpm"
#define PS5TPM_SYM_NAME  L"\\DosDevices\\Ps5Tpm"

/* IOCTL: ps5tpmd.exe sends previous response (if any) and blocks until next TPM2 command arrives */
#define IOCTL_PS5TPM_EXCHANGE CTL_CODE(FILE_DEVICE_UNKNOWN, 0x801, METHOD_BUFFERED, FILE_ANY_ACCESS)

/* ZwQuerySystemInformation(SystemFirmwareTableInformation = 76) */
typedef enum _PS5_SYS_INFO_CLASS {
    Ps5SystemFirmwareTableInformation = 76
} PS5_SYS_INFO_CLASS;

typedef struct _PS5_FIRMWARE_TABLE_INFO {
    ULONG ProviderSignature; /* 'ACPI' = 0x41435049 */
    ULONG Action;            /* 1 = Get */
    ULONG TableID;           /* '2MPT' = 0x324D5054 (little-endian "TPM2") */
    ULONG TableBufferLength;
    UCHAR TableBuffer[1];
} PS5_FIRMWARE_TABLE_INFO;

NTSYSAPI NTSTATUS NTAPI ZwQuerySystemInformation(
    ULONG SystemInformationClass,
    PVOID SystemInformation,
    ULONG SystemInformationLength,
    PULONG ReturnLength
);

#pragma pack(push, 1)
typedef struct _ACPI_TPM2_TABLE {
    UCHAR  Signature[4];
    ULONG  Length;
    UCHAR  Revision;
    UCHAR  Checksum;
    UCHAR  OemId[6];
    UCHAR  OemTableId[8];
    ULONG  OemRevision;
    ULONG  CreatorId;
    ULONG  CreatorRevision;
    USHORT PlatformClass;
    USHORT Reserved;
    ULONGLONG ControlArea;
    ULONG  StartMethod;
} ACPI_TPM2_TABLE;
#pragma pack(pop)

/* CRB register offsets from CrbBase (ControlArea = CrbBase + 0x40) */
#define CRB_LOC_STATE    0x00
#define CRB_LOC_CTRL     0x08
#define CRB_LOC_STS      0x0C
#define CRB_INTF_ID      0x30
#define CRB_CTRL_REQ     0x40
#define CRB_CTRL_STS     0x44
#define CRB_CTRL_CANCEL  0x48
#define CRB_CTRL_START   0x4C
#define CRB_CMD_SIZE     0x58
#define CRB_CMD_LADDR    0x5C
#define CRB_CMD_HADDR    0x60
#define CRB_RSP_SIZE     0x64
#define CRB_RSP_ADDR     0x68
#define CRB_DATA_BUF     0x80
#define CRB_BUF_MAX      0xF80

static volatile UCHAR *gCrb = NULL;
static PHYSICAL_ADDRESS gCrbPa;
static PDEVICE_OBJECT gDevObj = NULL;
static PVOID gThreadObj = NULL;
static volatile LONG gStop = 0;

/* Synchronization between CRB poller thread and ps5tpmd.exe IOCTL */
static FAST_MUTEX gLock;
static KEVENT gCmdReadyEvt;   /* signaled when CRB has a command for ps5tpmd.exe */
static KEVENT gRspReadyEvt;   /* signaled when ps5tpmd.exe delivers response */
static volatile LONG gDaemonConnected = 0;
static UCHAR gCmdBuf[CRB_BUF_MAX];
static ULONG gCmdLen = 0;
static UCHAR gRspBuf[CRB_BUF_MAX];
static ULONG gRspLen = 0;

static __inline ULONG Be32(const UCHAR *p) {
    return ((ULONG)p[0] << 24) | ((ULONG)p[1] << 16) | ((ULONG)p[2] << 8) | (ULONG)p[3];
}
static __inline void PutBe16(UCHAR *p, USHORT v) {
    p[0] = (UCHAR)(v >> 8); p[1] = (UCHAR)(v & 0xFF);
}
static __inline void PutBe32(UCHAR *p, ULONG v) {
    p[0] = (UCHAR)(v >> 24); p[1] = (UCHAR)((v >> 16) & 0xFF);
    p[2] = (UCHAR)((v >> 8) & 0xFF); p[3] = (UCHAR)(v & 0xFF);
}

static NTSTATUS FindTpm2CrbBase(PHYSICAL_ADDRESS *OutBase) {
    ULONG bufSize = sizeof(PS5_FIRMWARE_TABLE_INFO) + 256;
    PS5_FIRMWARE_TABLE_INFO *info = (PS5_FIRMWARE_TABLE_INFO *)ExAllocatePoolWithTag(NonPagedPoolNx, bufSize, PS5TPM_TAG);
    if (!info) return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(info, bufSize);
    info->ProviderSignature = 0x41435049; /* 'ACPI' */
    info->Action = 1;                     /* SystemFirmwareTable_Get */
    info->TableID = 0x324D5054;           /* "TPM2" LE */
    info->TableBufferLength = 256;

    ULONG retLen = 0;
    NTSTATUS st = ZwQuerySystemInformation(Ps5SystemFirmwareTableInformation, info, bufSize, &retLen);
    if (NT_SUCCESS(st) && info->TableBufferLength >= sizeof(ACPI_TPM2_TABLE)) {
        ACPI_TPM2_TABLE *t = (ACPI_TPM2_TABLE *)info->TableBuffer;
        if (t->StartMethod == 7 && t->ControlArea >= 0x40) {
            OutBase->QuadPart = (LONGLONG)(t->ControlArea - 0x40);
            ExFreePoolWithTag(info, PS5TPM_TAG);
            return STATUS_SUCCESS;
        }
    }
    ExFreePoolWithTag(info, PS5TPM_TAG);
    return STATUS_NOT_FOUND;
}

/* Minimal early-boot responder (only used for the ~2-3s before ps5tpmd.exe connects) */
static ULONG HandleEarlyBootCmd(const UCHAR *cmd, ULONG cmdLen, UCHAR *rsp) {
    if (cmdLen < 10) {
        PutBe16(rsp + 0, 0x8001); PutBe32(rsp + 2, 10); PutBe32(rsp + 6, 0x00000100); /* TPM_RC_FAILURE */
        return 10;
    }
    ULONG cc = Be32(cmd + 6);
    if (cc == 0x00000144 || cc == 0x00000145 || cc == 0x00000143 || cc == 0x00000182) {
        /* TPM2_Startup (0x144), TPM2_Shutdown (0x145), TPM2_SelfTest (0x143), TPM2_PCR_Extend (0x182) -> TPM_RC_SUCCESS */
        PutBe16(rsp + 0, 0x8001); PutBe32(rsp + 2, 10); PutBe32(rsp + 6, 0x00000000);
        return 10;
    }
    if (cc == 0x0000017A && cmdLen >= 22) {
        /* TPM2_GetCapability (TPM_CAP_TPM_PROPERTIES = 6) */
        ULONG cap = Be32(cmd + 10);
        ULONG prop = Be32(cmd + 14);
        if (cap == 6) {
            /* Return basic TPM 2.0 fixed properties so tpm.sys Probe succeeds immediately */
            static const ULONG props[][2] = {
                { 0x100, 0x322E3000 }, /* PT_FAMILY_INDICATOR = "2.0\0" */
                { 0x101, 0x00000000 }, /* PT_LEVEL */
                { 0x102, 0x000000A4 }, /* PT_REVISION = 164 (1.64) */
                { 0x103, 0x00000001 }, /* PT_DAY_OF_YEAR */
                { 0x104, 0x000007EA }, /* PT_YEAR = 2026 */
                { 0x105, 0x50533520 }, /* PT_MANUFACTURER = "PS5 " */
                { 0x106, 0x50533520 }, /* PT_VENDOR_STRING_1 */
                { 0x10A, 0x00000001 }, /* PT_VENDOR_TPM_TYPE */
                { 0x10B, 0x00010003 }, /* PT_FIRMWARE_VERSION_1 = 1.3 */
                { 0x10C, 0x00000000 }, /* PT_FIRMWARE_VERSION_2 */
                { 0x10D, 0x00000F80 }, /* PT_INPUT_BUFFER */
                { 0x112, 0x00000018 }, /* PT_PCR_COUNT = 24 */
                { 0x113, 0x00000003 }, /* PT_PCR_SELECT_MIN */
                { 0x11D, 0x00000F80 }, /* PT_MAX_COMMAND_SIZE */
                { 0x11E, 0x00000F80 }, /* PT_MAX_RESPONSE_SIZE */
                { 0x11F, 0x00000040 }, /* PT_MAX_DIGEST */
                { 0x124, 0x00000800 }, /* PT_NV_BUFFER_MAX */
            };
            ULONG count = 0;
            UCHAR *p = rsp + 19;
            for (ULONG i = 0; i < ARRAYSIZE(props); i++) {
                if (props[i][0] >= prop) {
                    PutBe32(p, props[i][0]); p += 4;
                    PutBe32(p, props[i][1]); p += 4;
                    count++;
                }
            }
            ULONG total = (ULONG)(p - rsp);
            PutBe16(rsp + 0, 0x8001);
            PutBe32(rsp + 2, total);
            PutBe32(rsp + 6, 0x00000000);
            rsp[10] = 0; /* moreData = NO */
            PutBe32(rsp + 11, cap);
            PutBe32(rsp + 15, count);
            return total;
        }
    }
    /* Everything else during early boot: TPM_RC_RETRY (0x922) -> tpm.sys retries cleanly */
    PutBe16(rsp + 0, 0x8001); PutBe32(rsp + 2, 10); PutBe32(rsp + 6, 0x00000922);
    return 10;
}

static VOID CrbWorkerThread(PVOID Context) {
    UNREFERENCED_PARAMETER(Context);
    LARGE_INTEGER delay;
    delay.QuadPart = -10000LL; /* 1 ms */

    while (!InterlockedCompareExchange(&gStop, 0, 0)) {
        volatile ULONG *locCtrl = (volatile ULONG *)(gCrb + CRB_LOC_CTRL);
        volatile ULONG *locSts  = (volatile ULONG *)(gCrb + CRB_LOC_STS);
        volatile ULONG *locState= (volatile ULONG *)(gCrb + CRB_LOC_STATE);
        volatile ULONG *ctrlReq = (volatile ULONG *)(gCrb + CRB_CTRL_REQ);
        volatile ULONG *ctrlSts = (volatile ULONG *)(gCrb + CRB_CTRL_STS);
        volatile ULONG *ctrlStart = (volatile ULONG *)(gCrb + CRB_CTRL_START);

        /* Handle CRB Locality 0 request/relinquish */
        ULONG lc = *locCtrl;
        if (lc & 1) { /* requestAccess */
            *locState = 0x0000008F;
            *locSts = 0x00000001;
            *locCtrl = 0;
        } else if (lc & 2) { /* relinquish */
            *locSts = 0x00000000;
            *locCtrl = 0;
        }

        /* Handle CRB cmdReady / goIdle handshake */
        ULONG cr = *ctrlReq;
        if (cr & 1) { /* cmdReady */
            *ctrlSts = 0x00000000;
            *ctrlReq = 0;
        } else if (cr & 2) { /* goIdle */
            *ctrlSts = 0x00000002;
            *ctrlReq = 0;
        }

        /* Handle CRB command execution */
        if (*ctrlStart & 1) {
            UCHAR localCmd[CRB_BUF_MAX];
            UCHAR localRsp[CRB_BUF_MAX];
            ULONG cLen = 10;
            RtlCopyMemory(localCmd, (const VOID *)(gCrb + CRB_DATA_BUF), 10);
            cLen = Be32(localCmd + 2);
            if (cLen < 10 || cLen > CRB_BUF_MAX) cLen = 10;
            if (cLen > 10) {
                RtlCopyMemory(localCmd + 10, (const VOID *)(gCrb + CRB_DATA_BUF + 10), cLen - 10);
            }

            ULONG rLen = 0;
            if (InterlockedCompareExchange(&gDaemonConnected, 0, 0)) {
                ExAcquireFastMutex(&gLock);
                RtlCopyMemory(gCmdBuf, localCmd, cLen);
                gCmdLen = cLen;
                gRspLen = 0;
                KeClearEvent(&gRspReadyEvt);
                KeSetEvent(&gCmdReadyEvt, IO_NO_INCREMENT, FALSE);
                ExReleaseFastMutex(&gLock);

                LARGE_INTEGER to;
                to.QuadPart = -100000000LL; /* 10s max for RSA keygen */
                if (KeWaitForSingleObject(&gRspReadyEvt, Executive, KernelMode, FALSE, &to) == STATUS_SUCCESS) {
                    ExAcquireFastMutex(&gLock);
                    rLen = gRspLen;
                    if (rLen >= 10 && rLen <= CRB_BUF_MAX) {
                        RtlCopyMemory(localRsp, gRspBuf, rLen);
                    } else {
                        rLen = 0;
                    }
                    ExReleaseFastMutex(&gLock);
                }
            }
            if (rLen == 0) {
                rLen = HandleEarlyBootCmd(localCmd, cLen, localRsp);
            }

            RtlCopyMemory((VOID *)(gCrb + CRB_DATA_BUF), localRsp, rLen);
            KeMemoryBarrier();
            *ctrlStart = 0;
            continue; /* immediately re-check for back-to-back commands */
        }

        KeDelayExecutionThread(KernelMode, FALSE, &delay);
    }
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static NTSTATUS Ps5TpmCreateClose(PDEVICE_OBJECT Dev, PIRP Irp) {
    UNREFERENCED_PARAMETER(Dev);
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(Irp);
    if (sp->MajorFunction == IRP_MJ_CREATE) {
        if (gCrb) {
            *(volatile ULONG *)(gCrb + CRB_LOC_STATE) = 0x0000008F;
            *(volatile ULONG *)(gCrb + CRB_LOC_STS)   = 0x00000001;
            *(volatile ULONG *)(gCrb + CRB_CTRL_STS)  = 0x00000000; /* Ready! */
            KeMemoryBarrier();
        }
        InterlockedExchange(&gDaemonConnected, 1);
    } else if (sp->MajorFunction == IRP_MJ_CLOSE) {
        InterlockedExchange(&gDaemonConnected, 0);
        KeSetEvent(&gRspReadyEvt, IO_NO_INCREMENT, FALSE);
    }
    Irp->IoStatus.Status = STATUS_SUCCESS;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

static NTSTATUS Ps5TpmDeviceControl(PDEVICE_OBJECT Dev, PIRP Irp) {
    UNREFERENCED_PARAMETER(Dev);
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS st = STATUS_INVALID_DEVICE_REQUEST;
    ULONG info = 0;

    if (sp->Parameters.DeviceIoControl.IoControlCode == IOCTL_PS5TPM_EXCHANGE) {
        ULONG inLen = sp->Parameters.DeviceIoControl.InputBufferLength;
        ULONG outLen = sp->Parameters.DeviceIoControl.OutputBufferLength;
        UCHAR *buf = (UCHAR *)Irp->AssociatedIrp.SystemBuffer;

        /* If daemon passed a response to the previous command, deliver it now */
        if (inLen >= 10 && inLen <= CRB_BUF_MAX && buf != NULL) {
            ExAcquireFastMutex(&gLock);
            RtlCopyMemory(gRspBuf, buf, inLen);
            gRspLen = inLen;
            KeSetEvent(&gRspReadyEvt, IO_NO_INCREMENT, FALSE);
            ExReleaseFastMutex(&gLock);
        }

        /* Wait for next TPM2 command from tpm.sys (up to 500ms so daemon exits immediately on service stop/shutdown) */
        LARGE_INTEGER to;
        to.QuadPart = -5000000LL; /* 500ms */
        NTSTATUS wst = KeWaitForSingleObject(&gCmdReadyEvt, Executive, KernelMode, TRUE, &to);
        if (wst == STATUS_SUCCESS) {
            ExAcquireFastMutex(&gLock);
            if (gCmdLen >= 10 && gCmdLen <= outLen && buf != NULL) {
                RtlCopyMemory(buf, gCmdBuf, gCmdLen);
                info = gCmdLen;
                gCmdLen = 0;
                st = STATUS_SUCCESS;
            } else {
                st = STATUS_BUFFER_TOO_SMALL;
            }
            ExReleaseFastMutex(&gLock);
        } else if (wst == STATUS_TIMEOUT) {
            info = 0;
            st = STATUS_SUCCESS; /* idle heartbeat */
        } else {
            st = STATUS_CANCELLED;
        }
    }

    Irp->IoStatus.Status = st;
    Irp->IoStatus.Information = info;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return st;
}

static VOID Ps5TpmUnload(PDRIVER_OBJECT Drv) {
    UNREFERENCED_PARAMETER(Drv);
    InterlockedExchange(&gStop, 1);
    KeSetEvent(&gCmdReadyEvt, IO_NO_INCREMENT, FALSE);
    KeSetEvent(&gRspReadyEvt, IO_NO_INCREMENT, FALSE);
    if (gThreadObj) {
        KeWaitForSingleObject(gThreadObj, Executive, KernelMode, FALSE, NULL);
        ObDereferenceObject(gThreadObj);
        gThreadObj = NULL;
    }
    UNICODE_STRING sym;
    RtlInitUnicodeString(&sym, PS5TPM_SYM_NAME);
    IoDeleteSymbolicLink(&sym);
    if (gDevObj) { IoDeleteDevice(gDevObj); gDevObj = NULL; }
    if (gCrb) { MmUnmapIoSpace((PVOID)gCrb, 0x1000); gCrb = NULL; }
}

NTSTATUS DriverEntry(PDRIVER_OBJECT Drv, PUNICODE_STRING Reg) {
    UNREFERENCED_PARAMETER(Reg);
    ExInitializeDriverRuntime(DrvRtPoolNxOptIn);
    ExInitializeFastMutex(&gLock);
    KeInitializeEvent(&gCmdReadyEvt, SynchronizationEvent, FALSE);
    KeInitializeEvent(&gRspReadyEvt, NotificationEvent, FALSE);

    NTSTATUS st = FindTpm2CrbBase(&gCrbPa);
    if (!NT_SUCCESS(st)) {
        return st;
    }
    gCrb = (volatile UCHAR *)MmMapIoSpace(gCrbPa, 0x1000, MmNonCached);
    if (!gCrb) return STATUS_INSUFFICIENT_RESOURCES;

    UNICODE_STRING devName, symName;
    RtlInitUnicodeString(&devName, PS5TPM_DEV_NAME);
    RtlInitUnicodeString(&symName, PS5TPM_SYM_NAME);
    st = IoCreateDevice(Drv, 0, &devName, FILE_DEVICE_UNKNOWN, FILE_DEVICE_SECURE_OPEN, FALSE, &gDevObj);
    if (!NT_SUCCESS(st)) { MmUnmapIoSpace((PVOID)gCrb, 0x1000); gCrb = NULL; return st; }
    st = IoCreateSymbolicLink(&symName, &devName);
    if (!NT_SUCCESS(st)) { IoDeleteDevice(gDevObj); MmUnmapIoSpace((PVOID)gCrb, 0x1000); return st; }

    Drv->MajorFunction[IRP_MJ_CREATE]         = Ps5TpmCreateClose;
    Drv->MajorFunction[IRP_MJ_CLOSE]          = Ps5TpmCreateClose;
    Drv->MajorFunction[IRP_MJ_DEVICE_CONTROL] = Ps5TpmDeviceControl;
    Drv->DriverUnload                         = Ps5TpmUnload;

    HANDLE hThread = NULL;
    st = PsCreateSystemThread(&hThread, THREAD_ALL_ACCESS, NULL, NULL, NULL, CrbWorkerThread, NULL);
    if (!NT_SUCCESS(st)) { Ps5TpmUnload(Drv); return st; }
    ObReferenceObjectByHandle(hThread, THREAD_ALL_ACCESS, *PsThreadType, KernelMode, &gThreadObj, NULL);
    ZwClose(hThread);
    return STATUS_SUCCESS;
}
