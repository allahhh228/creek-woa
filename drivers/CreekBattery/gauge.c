/*
 * TI BQ28Z610 fuel gauge (SBS, I2C 0x55) readout, the battery snapshot and the 5 s poll thread.
 *
 * Everything is READ ONLY.  Charging and Type-C roles belong to the firmware / PMIC and to
 * CreekOtg.sys; the Southchip SC6601 @ 0x61 is only dumped (regs 0x00..0x0F) into the log.
 *
 * Status decisions (all from the BQ28Z610, see hw.h):
 *   OnLine     = Current > +20 mA  OR  BatteryStatus.DSG cleared      (and not clearly discharging)
 *   Charging   = OnLine and not ChargeDone
 *   ChargeDone = OnLine and BatteryStatus.FC set
 * If the gauge cannot be read the last good snapshot is kept; before the first good reading (or once
 * the data is stale) the fallback snapshot answers: 7000 mAh, 3890 mV, charge unknown.
 */
#include "driver.h"

/* ---- snapshot helpers ---------------------------------------------------- */

VOID BattFallbackSnapshot(PBATT_SNAPSHOT S)
{
    RtlZeroMemory(S, sizeof(*S));
    S->Valid = FALSE;                       /* charge level unknown */
    S->Present = TRUE;                      /* non-removable pack */
    S->VoltageMv = BATT_NOMINAL_MV;
    S->FullMah = BATT_DESIGN_MAH;
    S->TempTenthsC = 250;
    S->OnLine = TRUE;
}

/* ---- SBS access ---------------------------------------------------------- */

/* The BQ28Z610 sleeps between accesses and may NACK the first one: retry a few times. */
static NTSTATUS GaugeReadWord(PDEVICE_CONTEXT Ctx, UCHAR Reg, PUSHORT Val)
{
    LARGE_INTEGER delay;
    NTSTATUS status = STATUS_UNSUCCESSFUL;
    ULONG i;

    delay.QuadPart = -10LL * BATT_RETRY_DELAY_US;
    for (i = 0; i < BATT_READ_RETRIES; i++) {
        status = I2cReadWord(&Ctx->Bus, GAUGE_ADDR, Reg, Val);
        if (NT_SUCCESS(status)) {
            return status;
        }
        KeDelayExecutionThread(KernelMode, FALSE, &delay);
    }
    return status;
}

/* ---- SC6601 @ 0x61: read-only register dump ------------------------------- */

static VOID ScDump(PDEVICE_CONTEXT Ctx, PCSTR Why)
{
    UCHAR r[SC6601_DIAG_LAST_REG - SC6601_DIAG_FIRST_REG + 1];
    CHAR prefix[96];
    ULONG n = 0, reg;
    NTSTATUS status = STATUS_SUCCESS;

    for (reg = SC6601_DIAG_FIRST_REG; reg <= SC6601_DIAG_LAST_REG; reg++) {
        status = I2cReadByte(&Ctx->Bus, SC6601_DIAG_ADDR, (UCHAR)reg, &r[n]);
        if (!NT_SUCCESS(status)) {
            break;
        }
        n++;
    }
    if (n == 0) {
        LogPrint("SC6601@0x%02x (%s): no response (%08x)\n", SC6601_DIAG_ADDR, Why, status);
        return;
    }
    RtlStringCbPrintfA(prefix, sizeof(prefix), "SC6601@0x%02x (%s) reg%02x..%02x%s:",
                       SC6601_DIAG_ADDR, Why, SC6601_DIAG_FIRST_REG,
                       SC6601_DIAG_FIRST_REG + n - 1, n < sizeof(r) ? " (partial)" : "");
    LogHex(prefix, r, n);
}

/* ---- hardware init / deinit ---------------------------------------------- */

NTSTATUS BattHwInit(PDEVICE_CONTEXT Ctx)
{
    NTSTATUS status;
    ULONG clkSel = 0, sdaCtl, sclCtl;
    USHORT temp = 0, volt = 0, stat = 0, fcc = 0;
    NTSTATUS t, v, s, f;

    /* Only GPIO 4 / GPIO 5 (QUP0_SE1).  GPIO 71 / 105 must never be touched (XPU). */
    C_ASSERT(QUP1_PIN_SDA != 71 && QUP1_PIN_SDA != 105 && QUP1_PIN_SCL != 71 && QUP1_PIN_SCL != 105);

    status = TlmmPinMap(&Ctx->PinSda, TLMM_TILE_WEST, QUP1_PIN_SDA);
    if (NT_SUCCESS(status)) {
        status = TlmmPinMap(&Ctx->PinScl, TLMM_TILE_WEST, QUP1_PIN_SCL);
    }
    if (!NT_SUCCESS(status)) {
        LogPrint("TLMM map failed: %08x\n", status);
        return status;
    }
    sdaCtl = MmioRead32(&Ctx->PinSda.Regs, TLMM_CTL);
    sclCtl = MmioRead32(&Ctx->PinScl.Regs, TLMM_CTL);
    LogPrint("TLMM before: sda ctl=%08x scl ctl=%08x\n", sdaCtl, sclCtl);
    /* qupv3_se1_i2c_active: gpio4/5 func qup1, 2 mA, no bias.  Written only if ABL/UEFI left them otherwise. */
    if (TLMM_CTL_FUNC(sdaCtl) != QUP1_FUNC) {
        TlmmConfig(&Ctx->PinSda, QUP1_FUNC, TLMM_PULL_NONE, 2, FALSE);
    }
    if (TLMM_CTL_FUNC(sclCtl) != QUP1_FUNC) {
        TlmmConfig(&Ctx->PinScl, QUP1_FUNC, TLMM_PULL_NONE, 2, FALSE);
    }

    status = GccEnableQup0Se1(&clkSel);
    if (!NT_SUCCESS(status)) {
        LogPrint("GCC enable failed: %08x (continuing)\n", status);
    }
    status = GeniI2cInit(&Ctx->Bus, QUP0_SE1_BASE, clkSel);
    LogPrint("GeniI2cInit: %08x\n", status);
    if (!NT_SUCCESS(status)) {
        return status;
    }

    /* first look at the gauge (the poll thread keeps retrying if it does not answer yet) */
    t = I2cReadWord(&Ctx->Bus, GAUGE_ADDR, SBS_TEMPERATURE, &temp);
    v = I2cReadWord(&Ctx->Bus, GAUGE_ADDR, SBS_VOLTAGE, &volt);
    s = I2cReadWord(&Ctx->Bus, GAUGE_ADDR, SBS_BATTERY_STATUS, &stat);
    f = I2cReadWord(&Ctx->Bus, GAUGE_ADDR, SBS_FULL_CHARGE_CAPACITY, &fcc);
    LogPrint("bq28z610@0x%02x: temp=%04x(%08x) volt=%umV(%08x) status=%04x(%08x) fcc=%umAh(%08x)\n",
             GAUGE_ADDR, temp, t, volt, v, stat, s, fcc, f);

    ScDump(Ctx, "driver start");

    Ctx->HwReady = TRUE;
    return STATUS_SUCCESS;
}

VOID BattHwDeinit(PDEVICE_CONTEXT Ctx)
{
    Ctx->HwReady = FALSE;
    GeniI2cDeinit(&Ctx->Bus);
    TlmmPinUnmap(&Ctx->PinSda);
    TlmmPinUnmap(&Ctx->PinScl);
}

/* ---- polling ------------------------------------------------------------- */

VOID BattPoll(PDEVICE_CONTEXT Ctx)
{
    static const UCHAR regs[] = {
        SBS_TEMPERATURE, SBS_VOLTAGE, SBS_BATTERY_STATUS, SBS_CURRENT,
        SBS_REMAINING_CAPACITY, SBS_FULL_CHARGE_CAPACITY, SBS_CYCLE_COUNT, SBS_RSOC
    };
    USHORT raw[RTL_NUMBER_OF(regs)] = {0};
    USHORT temp, volt, stat, curr, rc, fcc, cyc, rsoc;
    BATT_SNAPSHOT s;
    BOOLEAN ok = TRUE, validFcc, notify, stale = FALSE;
    NTSTATUS err = STATUS_SUCCESS;
    UCHAR badReg = 0;
    KIRQL irql;
    ULONG state, notifySoc, i, soc;

    if (!Ctx->HwReady) {
        return;
    }

    for (i = 0; i < RTL_NUMBER_OF(regs); i++) {
        err = GaugeReadWord(Ctx, regs[i], &raw[i]);
        if (!NT_SUCCESS(err)) {
            ok = FALSE;
            badReg = regs[i];
            break;
        }
    }
    temp = raw[0]; volt = raw[1]; stat = raw[2]; curr = raw[3];
    rc = raw[4];   fcc = raw[5];  cyc = raw[6];  rsoc = raw[7];

    if (ok && (volt < BATT_VOLT_MIN_MV || volt > BATT_VOLT_MAX_MV)) {
        ok = FALSE;                         /* the gauge answered with garbage (mid-wakeup) */
        err = STATUS_DEVICE_DATA_ERROR;
        badReg = SBS_VOLTAGE;
    }

    KeAcquireSpinLock(&Ctx->SnapLock, &irql);
    s = Ctx->Snap;
    KeReleaseSpinLock(&Ctx->SnapLock, irql);

    if (ok) {
        if (Ctx->FailStreak != 0) {
            LogPrint("gauge recovered after %u failed polls\n", Ctx->FailStreak);
        }
        Ctx->FailStreak = 0;
        Ctx->HaveGood = TRUE;

        s.Valid = TRUE;
        s.Present = TRUE;
        s.VoltageMv = volt;
        s.CurrentMa = (LONG)(SHORT)curr;                    /* + charging, - discharging */
        if (temp >= 2231 && temp <= 3531) {                 /* -50..+80 degC in 0.1 K */
            s.TempTenthsC = (LONG)temp - 2731;
        }
        validFcc = (fcc >= BATT_FCC_MIN_MAH && fcc <= BATT_FCC_MAX_MAH);
        s.FullMah = validFcc ? fcc : BATT_DESIGN_MAH;
        s.RemainMah = rc;
        s.Cycles = cyc;
        s.BattStatus = stat;

        /* 0.1 % resolution from capacities, RelativeStateOfCharge as the fallback */
        if (validFcc && rc <= (ULONG)fcc * 105 / 100) {
            soc = (ULONG)rc * 1000 / fcc;
        } else {
            soc = (ULONG)(rsoc > 100 ? 100 : rsoc) * 10;
        }
        s.SocTenths = soc > 1000 ? 1000 : soc;

        s.OnLine = (BOOLEAN)(s.CurrentMa > CHG_CURRENT_THRESH_MA || (stat & SBS_STATUS_DSG) == 0);
        if (s.CurrentMa < -CHG_CURRENT_THRESH_MA) {
            s.OnLine = FALSE;                               /* clearly discharging */
        }
        s.ChargeDone = (BOOLEAN)(s.OnLine && (stat & SBS_STATUS_FC) != 0);
        s.Charging = (BOOLEAN)(s.OnLine && !s.ChargeDone);
    } else {
        Ctx->FailStreak++;
        if (Ctx->FailStreak == 1 || (Ctx->FailStreak % BATT_STALE_POLLS) == 0) {
            LogPrint("gauge read failed (reg 0x%02x, %08x), %u in a row, %s\n", badReg, err, Ctx->FailStreak,
                     Ctx->HaveGood ? "keeping the last snapshot" : "fallback snapshot");
        }
        if (Ctx->HaveGood && Ctx->FailStreak >= BATT_STALE_POLLS && s.Valid) {
            s.Valid = FALSE;                                /* too old to be called a reading */
            stale = TRUE;
            LogPrint("gauge data stale after %u failed polls\n", Ctx->FailStreak);
        }
    }

    state = (s.OnLine ? 1 : 0) | (s.Charging ? 2 : 0) | (s.ChargeDone ? 4 : 0);
    notifySoc = s.SocTenths / 10;

    KeAcquireSpinLock(&Ctx->SnapLock, &irql);
    Ctx->Snap = s;
    KeReleaseSpinLock(&Ctx->SnapLock, irql);

    notify = (BOOLEAN)(ok && (state != Ctx->LastNotifiedState || notifySoc != Ctx->LastNotifiedSoc ||
                              !Ctx->LastNotifiedValid));
    if (stale) {
        notify = TRUE;                                      /* tell Windows the level is unknown now */
    }

    if (ok && ((Ctx->Polls % 12) == 0 || notify)) {         /* every minute, or on change */
        LogPrint("poll: temp=%04x(%d.%dC) volt=%umV status=%04x(%s%s) curr=%dmA rc=%umAh fcc=%umAh cyc=%u "
                 "rsoc=%u%% soc=%u.%u%% online=%u charging=%u done=%u\n",
                 temp, s.TempTenthsC / 10, (s.TempTenthsC < 0 ? -s.TempTenthsC : s.TempTenthsC) % 10,
                 s.VoltageMv, stat, (stat & SBS_STATUS_DSG) ? "DSG " : "", (stat & SBS_STATUS_FC) ? "FC" : "",
                 s.CurrentMa, rc, fcc, cyc, rsoc, s.SocTenths / 10, s.SocTenths % 10,
                 s.OnLine, s.Charging, s.ChargeDone);
    }
    if (ok && Ctx->Polls != 0 && s.OnLine != Ctx->LastOnLine) {
        ScDump(Ctx, s.OnLine ? "external power on" : "external power off");
    }
    if (ok) {
        Ctx->LastOnLine = s.OnLine;
    }
    Ctx->Polls++;

    if (notify) {
        Ctx->LastNotifiedState = state;
        Ctx->LastNotifiedSoc = notifySoc;
        Ctx->LastNotifiedValid = s.Valid;
        if (Ctx->ClassHandle != NULL) {
            BatteryClassStatusNotify(Ctx->ClassHandle);
        }
    }
}

/* ---- Poll thread ---------------------------------------------------------- */

static KSTART_ROUTINE BattThread;

static VOID BattThread(PVOID Context)
{
    PDEVICE_CONTEXT Ctx = (PDEVICE_CONTEXT)Context;
    LARGE_INTEGER period;

    period.QuadPart = -10000LL * BATT_POLL_PERIOD_MS;
    LogPrint("thread started (poll every %u ms)\n", BATT_POLL_PERIOD_MS);
    BattPoll(Ctx);                          /* fresh data right after a resume */
    while (KeWaitForSingleObject(&Ctx->StopEvent, Executive, KernelMode, FALSE, &period) == STATUS_TIMEOUT) {
        BattPoll(Ctx);
    }
    LogPrint("thread exit (polls=%u)\n", Ctx->Polls);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

NTSTATUS BattThreadStart(PDEVICE_CONTEXT Ctx)
{
    NTSTATUS status;

    if (Ctx->Thread != NULL) {
        return STATUS_SUCCESS;
    }
    KeClearEvent(&Ctx->StopEvent);
    status = PsCreateSystemThread(&Ctx->ThreadHandle, THREAD_ALL_ACCESS, NULL, NULL, NULL, BattThread, Ctx);
    if (!NT_SUCCESS(status)) {
        Ctx->ThreadHandle = NULL;
        return status;
    }
    status = ObReferenceObjectByHandle(Ctx->ThreadHandle, THREAD_ALL_ACCESS, *PsThreadType, KernelMode,
                                       (PVOID *)&Ctx->Thread, NULL);
    ZwClose(Ctx->ThreadHandle);
    Ctx->ThreadHandle = NULL;
    if (!NT_SUCCESS(status)) {
        Ctx->Thread = NULL;
        KeSetEvent(&Ctx->StopEvent, IO_NO_INCREMENT, FALSE);    /* let the unreferenced thread exit */
    }
    return status;
}

VOID BattThreadStop(PDEVICE_CONTEXT Ctx)
{
    if (Ctx->Thread != NULL) {
        KeSetEvent(&Ctx->StopEvent, IO_NO_INCREMENT, FALSE);
        KeWaitForSingleObject(Ctx->Thread, Executive, KernelMode, FALSE, NULL);
        ObDereferenceObject(Ctx->Thread);
        Ctx->Thread = NULL;
    }
}
