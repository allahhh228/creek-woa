/*
 * CreekBattery: battery miniclass for Redmi 15 4G (creek, SM6225), TI BQ28Z610 fuel gauge.
 * Root-enumerated KMDF driver, structure follows the WDK "simbatt" sample (and TopazBattery).
 *
 * Safety: the hardware path is read-only (gauge + SC6601 diagnostics) and every failure degrades
 * to a fallback snapshot; PrepareHardware / D0Entry never fail because of the I2C bus.
 */
#include <initguid.h>
#include "driver.h"

DRIVER_INITIALIZE DriverEntry;
static EVT_WDF_DRIVER_UNLOAD CreekEvtDriverUnload;

NTSTATUS DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    WDF_DRIVER_CONFIG config;
    NTSTATUS status;

    LogOpen();
    LogPrint("==== CreekBattery v0.1 (BQ28Z610 @0x55, read-only, QUP0_SE1) ====\n");

    WDF_DRIVER_CONFIG_INIT(&config, CreekEvtDeviceAdd);
    config.EvtDriverUnload = CreekEvtDriverUnload;
    status = WdfDriverCreate(DriverObject, RegistryPath, WDF_NO_OBJECT_ATTRIBUTES, &config, WDF_NO_HANDLE);
    LogPrint("WdfDriverCreate: %08x\n", status);
    if (!NT_SUCCESS(status)) {
        LogClose();
    }
    return status;
}

static VOID CreekEvtDriverUnload(WDFDRIVER Driver)
{
    UNREFERENCED_PARAMETER(Driver);
    LogPrint("unload\n");
    LogClose();
}

NTSTATUS CreekEvtDeviceAdd(WDFDRIVER Driver, PWDFDEVICE_INIT DeviceInit)
{
    WDF_PNPPOWER_EVENT_CALLBACKS pnp;
    WDF_OBJECT_ATTRIBUTES attrs;
    WDFDEVICE device;
    PDEVICE_CONTEXT ctx;
    NTSTATUS status;

    UNREFERENCED_PARAMETER(Driver);

    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&pnp);
    pnp.EvtDevicePrepareHardware = CreekEvtPrepareHardware;
    pnp.EvtDeviceReleaseHardware = CreekEvtReleaseHardware;
    pnp.EvtDeviceD0Entry = CreekEvtD0Entry;
    pnp.EvtDeviceD0Exit = CreekEvtD0Exit;
    WdfDeviceInitSetPnpPowerEventCallbacks(DeviceInit, &pnp);

    /* The battery class driver handles the battery IOCTLs */
    status = WdfDeviceInitAssignWdmIrpPreprocessCallback(DeviceInit, CreekWdmPreprocessDeviceControl,
                                                         IRP_MJ_DEVICE_CONTROL, NULL, 0);
    if (!NT_SUCCESS(status)) {
        LogPrint("AssignWdmIrpPreprocessCallback: %08x\n", status);
        return status;
    }

    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attrs, DEVICE_CONTEXT);
    status = WdfDeviceCreate(&DeviceInit, &attrs, &device);
    LogPrint("WdfDeviceCreate: %08x\n", status);
    if (!NT_SUCCESS(status)) {
        return status;
    }
    ctx = DeviceGetContext(device);
    RtlZeroMemory(ctx, sizeof(*ctx));
    ctx->Device = device;
    KeInitializeSpinLock(&ctx->SnapLock);
    KeInitializeEvent(&ctx->StopEvent, NotificationEvent, FALSE);
    BattFallbackSnapshot(&ctx->Snap);       /* what Windows sees until the first real reading */

    status = WdfWaitLockCreate(WDF_NO_OBJECT_ATTRIBUTES, &ctx->ClassInitLock);
    if (!NT_SUCCESS(status)) {
        return status;
    }
    status = WdfDeviceCreateDeviceInterface(device, &GUID_DEVICE_BATTERY, NULL);
    LogPrint("CreateDeviceInterface(GUID_DEVICE_BATTERY): %08x\n", status);
    return status;
}

NTSTATUS CreekEvtPrepareHardware(WDFDEVICE Device, WDFCMRESLIST Raw, WDFCMRESLIST Translated)
{
    PDEVICE_CONTEXT ctx = DeviceGetContext(Device);
    NTSTATUS status;

    UNREFERENCED_PARAMETER(Raw);
    UNREFERENCED_PARAMETER(Translated);

    status = BattHwInit(ctx);
    LogPrint("BattHwInit: %08x\n", status);
    if (NT_SUCCESS(status)) {
        BattPoll(ctx);
    }
    /* The battery is registered even without a working bus: the fallback snapshot answers. */
    status = BattClassInit(ctx);
    LogPrint("BattClassInit: %08x\n", status);
    return status;
}

NTSTATUS CreekEvtReleaseHardware(WDFDEVICE Device, WDFCMRESLIST Translated)
{
    PDEVICE_CONTEXT ctx = DeviceGetContext(Device);

    UNREFERENCED_PARAMETER(Translated);
    BattThreadStop(ctx);        /* normally already done in D0Exit; idempotent */
    BattClassUnload(ctx);
    BattHwDeinit(ctx);
    return STATUS_SUCCESS;
}

NTSTATUS CreekEvtD0Entry(WDFDEVICE Device, WDF_POWER_DEVICE_STATE PreviousState)
{
    PDEVICE_CONTEXT ctx = DeviceGetContext(Device);
    NTSTATUS status;

    UNREFERENCED_PARAMETER(PreviousState);
    if (!ctx->HwReady) {
        return STATUS_SUCCESS;
    }
    status = BattThreadStart(ctx);
    if (!NT_SUCCESS(status)) {
        LogPrint("D0Entry: poll thread failed to start: %08x (battery stays on the last snapshot)\n", status);
    }
    return STATUS_SUCCESS;
}

NTSTATUS CreekEvtD0Exit(WDFDEVICE Device, WDF_POWER_DEVICE_STATE TargetState)
{
    PDEVICE_CONTEXT ctx = DeviceGetContext(Device);

    LogPrint("D0Exit target=%u\n", (ULONG)TargetState);
    BattThreadStop(ctx);
    return STATUS_SUCCESS;
}

NTSTATUS CreekWdmPreprocessDeviceControl(WDFDEVICE Device, PIRP Irp)
{
    PDEVICE_CONTEXT ctx = DeviceGetContext(Device);
    NTSTATUS status = STATUS_NOT_SUPPORTED;

    WdfWaitLockAcquire(ctx->ClassInitLock, NULL);
    if (ctx->ClassHandle != NULL) {
        status = BatteryClassIoctl(ctx->ClassHandle, Irp);
    }
    WdfWaitLockRelease(ctx->ClassInitLock);

    if (status == STATUS_NOT_SUPPORTED) {
        IoSkipCurrentIrpStackLocation(Irp);
        status = WdfDeviceWdmDispatchPreprocessedIrp(Device, Irp);
    }
    return status;
}
