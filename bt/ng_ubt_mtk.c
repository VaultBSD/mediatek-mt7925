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

static int
mtk_attach(device_t dev)
{
    struct usb_attach_arg *uaa = device_get_ivars(dev);
    const struct firmware *fw;
    struct usb_xfer *xfer = NULL;
    struct mtx mutex = {0};
    struct mt7925_io io = {uaa->device, mtk_ctrl, mtk_sleep};
    uint8_t iface = uaa->info.bIfaceIndex;
    int error;

    fw = firmware_get("mt7925_bt");
    if (fw == NULL) {
        device_printf(dev, "load mt7925_bt_fw.ko before ng_ubt_mtk.ko\n");
        return ENOENT;
    }
    mtx_init(&mutex, "mt7925 firmware", NULL, MTX_DEF);
    error = usbd_transfer_setup(uaa->device, &iface, &xfer,
        &mtk_intr_config, 1, NULL, &mutex);
    if (error == USB_ERR_NORMAL_COMPLETION) {
        mtx_lock(&mutex);
        usbd_transfer_start(xfer);
        mtx_unlock(&mutex);
        error = mt7925_setup(&io, fw->data, fw->datasize);
    } else {
        error = EIO;
    }
    usbd_transfer_unsetup(&xfer, 1);
    mtx_destroy(&mutex);
    firmware_put(fw, FIRMWARE_UNLOAD);
    if (error) {
        device_printf(dev, "MT7925 firmware initialization failed: %d\n", error);
        return error;
    }
    device_printf(dev, "MT7925 firmware initialized; attaching USB HCI\n");
    error = ((device_attach_t *)kobj_lookup_method(&ubt_driver, NULL,
        &device_attach_desc)->func)(dev);
    if (error != 0) {
        (void)mt7925_power_off(&io);
        return error;
    }
    /* Interface 2 is the same controller's additional ISO transport. */
    if (usbd_get_iface(uaa->device, 2) != NULL)
        usbd_set_parent_iface(uaa->device, 2, uaa->info.bIfaceIndex);
    return 0;
}

static int
mtk_detach(device_t dev)
{
    struct usb_attach_arg *uaa = device_get_ivars(dev);
    struct mt7925_io io = {uaa->device, mtk_ctrl, mtk_sleep};
    int error;

    error = ((device_detach_t *)kobj_lookup_method(&ubt_driver, NULL,
        &device_detach_desc)->func)(dev);
    /* Detach must succeed even if an unplugged controller rejects power-off. */
    if (error == 0)
        (void)mt7925_power_off(&io);
    return error;
}

static int
mtk_shutdown(device_t dev)
{
    struct usb_attach_arg *uaa = device_get_ivars(dev);
    struct mt7925_io io = {uaa->device, mtk_ctrl, mtk_sleep};
    /* Shutdown is best effort: unplugged controllers must not prevent halt. */
    (void)mt7925_power_off(&io);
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
    sizeof(struct ubt_softc), ubt_driver);
DRIVER_MODULE(ng_ubt_mtk, uhub, ubt_mtk_driver, 0, 0);
MODULE_VERSION(ng_ubt_mtk, 1);
MODULE_DEPEND(ng_ubt_mtk, ng_ubt, NG_BLUETOOTH_VERSION,
    NG_BLUETOOTH_VERSION, NG_BLUETOOTH_VERSION);
MODULE_DEPEND(ng_ubt_mtk, firmware, 1, 1, 1);
MODULE_DEPEND(ng_ubt_mtk, usb, 1, 1, 1);
