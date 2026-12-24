#pragma once

#include <ntddk.h>
#include <wdf.h>
#include <batclass.h>
#include <ntstrsafe.h>

#include "hw.h"

#define CREEK_POOL_TAG 'bkrC'
#define CREEK_BATTERY_TAG 1

#define BATT_POLL_PERIOD_MS     5000    /* gauge poll period */
#define BATT_STALE_POLLS        12      /* failed polls in a row (1 min) before the data is called stale */
#define BATT_READ_RETRIES       3       /* per register: the BQ28Z610 may NACK the first access after idle */
#define BATT_RETRY_DELAY_US     2000

/* ---- Mapped I/O ---------------------------------------------------------- */

typedef struct _MMIO_RANGE {
    PHYSICAL_ADDRESS Pa;
    SIZE_T           Size;
    volatile UCHAR  *Va;
} MMIO_RANGE, *PMMIO_RANGE;

NTSTATUS MmioMap(_Inout_ PMMIO_RANGE Range, _In_ ULONGLONG Pa, _In_ SIZE_T Size);
VOID     MmioUnmap(_Inout_ PMMIO_RANGE Range);

__forceinline ULONG MmioRead32(_In_ PMMIO_RANGE R, _In_ ULONG Off)
{
    return READ_REGISTER_ULONG((volatile ULONG *)(R->Va + Off));
}

__forceinline VOID MmioWrite32(_In_ PMMIO_RANGE R, _In_ ULONG Off, _In_ ULONG Val)
{
    WRITE_REGISTER_ULONG((volatile ULONG *)(R->Va + Off), Val);
}

/* ---- TLMM ---------------------------------------------------------------- */

typedef struct _TLMM_PIN {
    ULONG      Pin;
    MMIO_RANGE Regs;
} TLMM_PIN, *PTLMM_PIN;

NTSTATUS TlmmPinMap(_Out_ PTLMM_PIN P, _In_ ULONGLONG Tile, _In_ ULONG Pin);
VOID     TlmmPinUnmap(_Inout_ PTLMM_PIN P);
VOID     TlmmConfig(_In_ PTLMM_PIN P, _In_ ULONG Func, _In_ ULONG Pull, _In_ ULONG DriveMa, _In_ BOOLEAN Output);

/* ---- GENI I2C (FIFO mode, polled) ----------------------------------------- */

typedef struct _GENI_I2C {
    MMIO_RANGE Se;
    ULONG      TxDepth;
    ULONG      Proto;
    ULONG      LastIrqStatus;
    PKEVENT    Lock;            /* named, shared with CreekOtg; NULL if it could not be created */
    HANDLE     LockHandle;
} GENI_I2C, *PGENI_I2C;

NTSTATUS GccEnableQup0Se1(_Out_ PULONG ClkSel);
NTSTATUS GeniI2cInit(_Inout_ PGENI_I2C Bus, _In_ ULONGLONG SeBase, _In_ ULONG ClkSel);
VOID     GeniI2cDeinit(_Inout_ PGENI_I2C Bus);
NTSTATUS GeniI2cReadReg(_In_ PGENI_I2C Bus, _In_ UCHAR Addr, _In_ UCHAR Reg, _Out_writes_(Len) UCHAR *Buf, _In_ ULONG Len);
NTSTATUS I2cReadWord(_In_ PGENI_I2C Bus, _In_ UCHAR Addr, _In_ UCHAR Reg, _Out_ PUSHORT Val);
NTSTATUS I2cReadByte(_In_ PGENI_I2C Bus, _In_ UCHAR Addr, _In_ UCHAR Reg, _Out_ PUCHAR Val);

/* ---- Log file (C:\CreekBattery.log) --------------------------------------- */

VOID LogOpen(VOID);
VOID LogClose(VOID);
VOID LogPrint(_In_z_ _Printf_format_string_ PCSTR Fmt, ...);
VOID LogHex(_In_z_ PCSTR Prefix, _In_reads_(Len) const UCHAR *Buf, _In_ ULONG Len);

/* ---- Battery state (filled by the poll thread, read by battc callbacks) --- */

typedef struct _BATT_SNAPSHOT {
    BOOLEAN Valid;              /* the numbers below come from a real gauge reading */
    BOOLEAN Present;
    ULONG   SocTenths;          /* 0..1000 */
    ULONG   VoltageMv;
    LONG    CurrentMa;          /* + charging, - discharging */
    LONG    TempTenthsC;
    ULONG   FullMah;
    ULONG   RemainMah;
    ULONG   Cycles;
    USHORT  BattStatus;         /* SBS BatteryStatus() */
    BOOLEAN OnLine, Charging, ChargeDone;
} BATT_SNAPSHOT, *PBATT_SNAPSHOT;

typedef struct _DEVICE_CONTEXT {
    WDFDEVICE    Device;
    WDFWAITLOCK  ClassInitLock;
    PVOID        ClassHandle;

    GENI_I2C     Bus;
    TLMM_PIN     PinSda, PinScl;
    BOOLEAN      HwReady;       /* I2C engine is up */

    KSPIN_LOCK   SnapLock;
    BATT_SNAPSHOT Snap;
    BOOLEAN      HaveGood;      /* at least one complete gauge reading was taken */
    ULONG        FailStreak;
    ULONG        LastNotifiedState, LastNotifiedSoc;
    BOOLEAN      LastNotifiedValid;

    HANDLE       ThreadHandle;
    PKTHREAD     Thread;
    KEVENT       StopEvent;
    ULONG        Polls;
    BOOLEAN      LastOnLine;
} DEVICE_CONTEXT, *PDEVICE_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(DEVICE_CONTEXT, DeviceGetContext)

EVT_WDF_DRIVER_DEVICE_ADD        CreekEvtDeviceAdd;
EVT_WDF_DEVICE_PREPARE_HARDWARE  CreekEvtPrepareHardware;
EVT_WDF_DEVICE_RELEASE_HARDWARE  CreekEvtReleaseHardware;
EVT_WDF_DEVICE_D0_ENTRY          CreekEvtD0Entry;
EVT_WDF_DEVICE_D0_EXIT           CreekEvtD0Exit;
EVT_WDFDEVICE_WDM_IRP_PREPROCESS CreekWdmPreprocessDeviceControl;

/* gauge.c */
NTSTATUS BattHwInit(_In_ PDEVICE_CONTEXT Ctx);
VOID     BattHwDeinit(_In_ PDEVICE_CONTEXT Ctx);
VOID     BattPoll(_In_ PDEVICE_CONTEXT Ctx);
NTSTATUS BattThreadStart(_In_ PDEVICE_CONTEXT Ctx);
VOID     BattThreadStop(_In_ PDEVICE_CONTEXT Ctx);
VOID     BattFallbackSnapshot(_Out_ PBATT_SNAPSHOT S);

/* battery.c */
NTSTATUS BattClassInit(_In_ PDEVICE_CONTEXT Ctx);
VOID     BattClassUnload(_In_ PDEVICE_CONTEXT Ctx);
