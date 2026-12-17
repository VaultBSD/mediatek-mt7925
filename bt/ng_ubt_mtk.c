/* SPDX-License-Identifier: ISC
 * Copyright (c) 2026 Vasyl and contributors; see mt7925.c for the license.
 */
#include <sys/param.h>
#include <sys/bus.h>
#include <sys/errno.h>
#include <sys/firmware.h>
#include <sys/kernel.h>
#include <sys/lock.h>
#include <sys/mbuf.h>
#include <sys/module.h>
#include <sys/mutex.h>
#include <sys/systm.h>
#include <sys/taskqueue.h>
#include <dev/usb/usb.h>
#include <dev/usb/usbdi.h>
#include <netgraph/ng_message.h>
#include <netgraph/netgraph.h>
#include <netgraph/bluetooth/include/ng_bluetooth.h>
#include <netgraph/bluetooth/include/ng_ubt.h>
#include <netgraph/bluetooth/drivers/ubt/ng_ubt_var.h>
#include "device_if.h"
#include "mt7925.h"

/* Drain HCI acknowledgements while WMT replies use the control endpoint. */
static void
mtk_intr(struct usb_xfer *xfer, usb_error_t error)
{
    switch (USB_GET_STATE(xfer)) {
    case USB_ST_TRANSFERRED:
    case USB_ST_SETUP:
        usbd_xfer_set_frame_len(xfer, 0, usbd_xfer_max_len(xfer));
        usbd_transfer_submit(xfer);
        break;
    default:
        if (error != USB_ERR_CANCELLED) {
            usbd_xfer_set_stall(xfer);
            usbd_xfer_set_frame_len(xfer, 0, usbd_xfer_max_len(xfer));
            usbd_transfer_submit(xfer);
        }
        break;
    }
}

static const struct usb_config mtk_intr_config = {
    .type = UE_INTERRUPT,
    .endpoint = UE_ADDR_ANY,
    .direction = UE_DIR_IN,
    .bufsize = 1024,
    .flags = {.pipe_bof = 1, .short_xfer_ok = 1},
    .callback = mtk_intr,
};

static int
mtk_ctrl(void *ctx, uint8_t type, uint8_t request, uint16_t value,
    uint16_t index, uint8_t *buf, uint16_t length, uint16_t *actual)
{
    struct usb_device_request req;
    usb_error_t error;

    req.bmRequestType = type;
    req.bRequest = request;
    USETW(req.wValue, value);
    USETW(req.wIndex, index);
    USETW(req.wLength, length);
    error = usbd_do_request_flags(ctx, NULL, &req, buf,
        USB_SHORT_XFER_OK, actual, 1000);
    return error == USB_ERR_NORMAL_COMPLETION ? 0 :
        error == USB_ERR_TIMEOUT ? ETIMEDOUT : EIO;
}

static void
mtk_sleep(void *ctx __unused, unsigned ms)
{
    pause_sbt("mtkfw", SBT_1MS * ms, 0, C_HARDCLOCK);
}

static int
mtk_probe(device_t dev)
{
    struct usb_attach_arg *uaa = device_get_ivars(dev);
    if (uaa->usb_mode != USB_MODE_HOST || uaa->info.bIfaceIndex != 0 ||
        uaa->info.idVendor != 0x0e8d || uaa->info.idProduct != 0x0717)
        return ENXIO;
    return BUS_PROBE_DEFAULT;
}

struct mtk_softc {
    struct ubt_softc sc_ubt;
    /* Reserve slack so extended ubt_driver subclasses cannot overlap mtk fields. */
    uint8_t sc_ubt_pad[128];
    struct usb_device *sc_udev;
    uint8_t sc_iface;
};

static int
mtk_with_intr(struct usb_device *udev, uint8_t iface,
    int (*fn)(const struct mt7925_io *, const void *, size_t),
    const void *arg, size_t len)
{
    struct usb_xfer *xfer = NULL;
    struct mtx mutex = {0};
    struct mt7925_io io = {udev, mtk_ctrl, mtk_sleep};
    int error;

    mtx_init(&mutex, "mt7925 firmware", NULL, MTX_DEF);
    error = usbd_transfer_setup(udev, &iface, &xfer,
        &mtk_intr_config, 1, NULL, &mutex);
    if (error == USB_ERR_NORMAL_COMPLETION) {
        mtx_lock(&mutex);
        usbd_transfer_start(xfer);
        mtx_unlock(&mutex);
        error = fn(&io, arg, len);
    } else {
        error = EIO;
    }
    usbd_transfer_unsetup(&xfer, 1);
    mtx_destroy(&mutex);
    return error;
}

static int
mtk_run_setup(const struct mt7925_io *io, const void *data, size_t size)
{
    return mt7925_setup(io, data, size);
}

static int
mtk_run_power_off(const struct mt7925_io *io, const void *data __unused,
    size_t size __unused)
{
    return mt7925_power_off(io);
}

static void
mtk_power_off_udev(struct usb_device *udev, uint8_t iface)
{
    if (udev != NULL)
        /* Keep interrupt IN open so the WMT acknowledgement drains cleanly. */
        (void)mtk_with_intr(udev, iface, mtk_run_power_off, NULL, 0);
}

static int
mtk_attach(device_t dev)
{
    struct mtk_softc *sc = device_get_softc(dev);
    struct usb_attach_arg *uaa = device_get_ivars(dev);
    const struct firmware *fw;
    uint8_t iface = uaa->info.bIfaceIndex;
    int error;

    sc->sc_udev = NULL;
    sc->sc_iface = 0;
    if (ubt_driver.size > offsetof(struct mtk_softc, sc_udev)) {
        device_printf(dev, "ubt_driver softc too large (%zu > %zu)\n",
            ubt_driver.size, offsetof(struct mtk_softc, sc_udev));
        return ENXIO;
    }
    fw = firmware_get("mt7925_bt");
    if (fw == NULL) {
        device_printf(dev, "load mt7925_bt_fw.ko before ng_ubt_mtk.ko\n");
        return ENOENT;
    }
    error = mtk_with_intr(uaa->device, iface, mtk_run_setup,
        fw->data, fw->datasize);
    firmware_put(fw, FIRMWARE_UNLOAD);
    if (error) {
        device_printf(dev, "MT7925 firmware initialization failed: %d\n", error);
        return error;
    }
    device_printf(dev, "MT7925 firmware initialized; attaching USB HCI\n");
    error = ((device_attach_t *)kobj_lookup_method(&ubt_driver, NULL,
        &device_attach_desc)->func)(dev);
    if (error != 0) {
        mtk_power_off_udev(uaa->device, iface);
        return error;
    }
    sc->sc_udev = uaa->device;
    sc->sc_iface = iface;
    /* Interface 2 is the same controller's additional ISO transport. */
    if (usbd_get_iface(uaa->device, 2) != NULL)
        usbd_set_parent_iface(uaa->device, 2, uaa->info.bIfaceIndex);
    return 0;
}

static int
mtk_detach(device_t dev)
{
    struct mtk_softc *sc = device_get_softc(dev);
    struct usb_device *udev = sc->sc_udev;
    uint8_t iface = sc->sc_iface;
    int error;

    sc->sc_udev = NULL;
    error = ((device_detach_t *)kobj_lookup_method(&ubt_driver, NULL,
        &device_detach_desc)->func)(dev);
    /* USB stack clears device ivars after attach, so use saved udev. */
    if (error == 0)
        mtk_power_off_udev(udev, iface);
    return error;
}

static int
mtk_shutdown(device_t dev)
{
    struct mtk_softc *sc = device_get_softc(dev);

    mtk_power_off_udev(sc->sc_udev, sc->sc_iface);
    return 0;
}

static device_method_t mtk_methods[] = {
    DEVMETHOD(device_probe, mtk_probe),
    DEVMETHOD(device_attach, mtk_attach),
    DEVMETHOD(device_detach, mtk_detach),
    DEVMETHOD(device_shutdown, mtk_shutdown),
    DEVMETHOD_END
};
DEFINE_CLASS_1(ubt, ubt_mtk_driver, mtk_methods,
    sizeof(struct mtk_softc), ubt_driver);
DRIVER_MODULE(ng_ubt_mtk, uhub, ubt_mtk_driver, 0, 0);
MODULE_VERSION(ng_ubt_mtk, 1);
MODULE_DEPEND(ng_ubt_mtk, ng_ubt, NG_BLUETOOTH_VERSION,
    NG_BLUETOOTH_VERSION, NG_BLUETOOTH_VERSION);
MODULE_DEPEND(ng_ubt_mtk, firmware, 1, 1, 1);
MODULE_DEPEND(ng_ubt_mtk, usb, 1, 1, 1);
