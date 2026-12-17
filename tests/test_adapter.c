/* SPDX-License-Identifier: ISC */
#include "../bt/ng_ubt_mtk.c"

extern void exit(int) __dead2;
#define CHECK(expr) do {						\
    if (!(expr)) {							\
        printf("line %d: %s\n", __LINE__, #expr);			\
        exit(1);							\
    }									\
} while (0)

static struct mtk_softc softc;
static struct usb_attach_arg args;
static void *ivars = &args;
static struct usb_interface auxiliary;
static const uint8_t firmware_data[] = {0x5a};
static const struct firmware firmware = {
    .name = "mt7925_bt", .data = firmware_data, .datasize = sizeof(firmware_data),
};
static const struct firmware *available;
static usb_error_t request_error, setup_error;
static int setup_result, attach_result, detach_result, if2, state;
static unsigned locks, releases, stops, starts, submits, stalls, parents, power_offs;
static volatile uintptr_t *active_mutex;
static struct usb_xfer *const xfer = (void *)&state;

struct kobj_class ubt_driver;
struct kobjop_desc device_attach_desc;
struct kobjop_desc device_detach_desc;
struct kobjop_desc device_probe_desc;
struct kobjop_desc device_shutdown_desc;

void *device_get_softc(device_t dev __unused) { return &softc; }
void *device_get_ivars(device_t dev __unused) { return ivars; }
int device_printf(device_t dev __unused, const char *fmt __unused, ...) { return 0; }

const struct firmware *firmware_get(const char *name)
{
    CHECK(strcmp(name, firmware.name) == 0);
    return available;
}

void firmware_put(const struct firmware *fw, int flags)
{
    CHECK(fw == &firmware && flags == FIRMWARE_UNLOAD);
    CHECK(active_mutex == NULL);
    releases++;
}

void _mtx_init(volatile uintptr_t *lock, const char *name __unused,
    const char *type __unused, int opts __unused)
{
    CHECK(active_mutex == NULL);
    active_mutex = lock;
}

void _mtx_destroy(volatile uintptr_t *lock)
{
    CHECK(lock == active_mutex && locks == 0);
    active_mutex = NULL;
}

void __mtx_lock_flags(volatile uintptr_t *lock, int opts __unused,
    const char *file __unused, int line __unused)
{
    CHECK(lock == active_mutex && locks++ == 0);
}

void __mtx_unlock_flags(volatile uintptr_t *lock, int opts __unused,
    const char *file __unused, int line __unused)
{
    CHECK(lock == active_mutex && locks-- == 1);
}

usb_error_t usbd_transfer_setup(struct usb_device *dev, const uint8_t *ifaces,
    struct usb_xfer **out, const struct usb_config *config, uint16_t n,
    void *priv __unused, struct mtx *mutex)
{
    CHECK(dev == args.device && *ifaces == 0 && *out == NULL && n == 1);
    CHECK(config->direction == UE_DIR_IN && config->callback == mtk_intr);
    CHECK(&mutex->mtx_lock == active_mutex);
    if (setup_error == USB_ERR_NORMAL_COMPLETION)
        *out = xfer;
    return setup_error;
}

void usbd_transfer_start(struct usb_xfer *x) { CHECK(x == xfer && locks == 1); starts++; }
void usbd_transfer_submit(struct usb_xfer *x) { CHECK(x == xfer); submits++; }
void usbd_xfer_set_stall(struct usb_xfer *x) { CHECK(x == xfer); stalls++; }
uint8_t usbd_xfer_state(struct usb_xfer *x) { CHECK(x == xfer); return state; }
usb_frlength_t usbd_xfer_max_len(struct usb_xfer *x) { CHECK(x == xfer); return 64; }

void usbd_transfer_unsetup(struct usb_xfer **out, uint16_t n)
{
    CHECK(n == 1 && locks == 0 && active_mutex != NULL);
    CHECK(*out == (setup_error == USB_ERR_NORMAL_COMPLETION ? xfer : NULL));
    stops++;
}

void usbd_xfer_set_frame_len(struct usb_xfer *x, usb_frcount_t frame, usb_frlength_t len)
{
    CHECK(x == xfer && frame == 0 && len == 64);
}

usb_error_t usbd_do_request_flags(struct usb_device *dev, struct mtx *mtx,
    struct usb_device_request *req, void *data, uint16_t flags, uint16_t *actual,
    usb_timeout_t timeout)
{
    CHECK(dev == args.device && mtx == NULL && data != NULL);
    CHECK(req->bmRequestType == 0xc0 && req->bRequest == 0x63);
    CHECK(UGETW(req->wValue) == 0x1234 && UGETW(req->wIndex) == 0x5678);
    CHECK(UGETW(req->wLength) == 4 && flags == USB_SHORT_XFER_OK && timeout == 1000);
    *actual = request_error == USB_ERR_NORMAL_COMPLETION ? 3 : 0;
    return request_error;
}

int pause_sbt(const char *why, sbintime_t duration, sbintime_t precision, int flags)
{
    CHECK(strcmp(why, "mtkfw") == 0 && duration == 3 * SBT_1MS);
    CHECK(precision == 0 && flags == C_HARDCLOCK);
    return 0;
}

static int parent_attach(device_t dev __unused) { return attach_result; }
static int parent_detach(device_t dev __unused) { return detach_result; }

kobj_method_t *kobj_lookup_method(kobj_class_t cls, kobj_method_t **cache,
    kobjop_desc_t desc)
{
    static kobj_method_t attach_method = { &device_attach_desc, (kobjop_t)parent_attach };
    static kobj_method_t detach_method = { &device_detach_desc, (kobjop_t)parent_detach };
    CHECK(cls == &ubt_driver && cache == NULL);
    if (desc == &device_detach_desc)
        return &detach_method;
    CHECK(desc == &device_attach_desc);
    return &attach_method;
}

struct usb_interface *usbd_get_iface(struct usb_device *dev, uint8_t iface)
{
    CHECK(dev == args.device && iface == 2);
    return if2 ? &auxiliary : NULL;
}

void usbd_set_parent_iface(struct usb_device *dev, uint8_t iface, uint8_t parent)
{
    CHECK(dev == args.device && iface == 2 && parent == 0);
    parents++;
}

int mt7925_setup(const struct mt7925_io *io, const uint8_t *data, size_t size)
{
    CHECK(io->ctx == args.device && locks == 0);
    CHECK(data == firmware_data && size == sizeof(firmware_data));
    io->sleep_ms(io->ctx, 3);
    return setup_result;
}

int mt7925_power_off(const struct mt7925_io *io)
{
    CHECK(io->ctx == args.device && io->ctrl == mtk_ctrl);
    power_offs++;
    return EIO;
}

int main(void)
{
    uint8_t data[4] = {0};
    uint16_t actual;

    args.device = (void *)&args;
    args.usb_mode = USB_MODE_DEVICE;
    CHECK(mtk_probe(NULL) == ENXIO);
    args.usb_mode = USB_MODE_HOST;
    args.info.bIfaceIndex = 1;
    CHECK(mtk_probe(NULL) == ENXIO);
    args.info.bIfaceIndex = 0;
    CHECK(mtk_probe(NULL) == ENXIO);
    args.info.idVendor = 0x0e8d;
    CHECK(mtk_probe(NULL) == ENXIO);
    args.info.idProduct = 0x0717;
    CHECK(mtk_probe(NULL) == BUS_PROBE_DEFAULT);

    state = USB_ST_SETUP;
    mtk_intr(xfer, USB_ERR_NORMAL_COMPLETION);
    state = USB_ST_TRANSFERRED;
    mtk_intr(xfer, USB_ERR_NORMAL_COMPLETION);
    state = USB_ST_ERROR;
    mtk_intr(xfer, USB_ERR_CANCELLED);
    mtk_intr(xfer, USB_ERR_STALLED);
    CHECK(stalls == 1 && submits == 3);

    const usb_error_t errors[] = {
        USB_ERR_NORMAL_COMPLETION, USB_ERR_TIMEOUT, USB_ERR_IOERROR,
    };
    const int expected[] = {0, ETIMEDOUT, EIO};
    for (size_t i = 0; i < nitems(errors); i++) {
        request_error = errors[i];
        CHECK(mtk_ctrl(args.device, 0xc0, 0x63, 0x1234, 0x5678, data, 4,
            &actual) == expected[i]);
        CHECK(actual == (i == 0 ? 3 : 0));
    }

    ubt_driver.size = sizeof(struct mtk_softc);
    CHECK(mtk_attach(NULL) == ENXIO && starts == 0 && stops == 0 && releases == 0);
    ubt_driver.size = sizeof(struct ubt_softc);
    CHECK(mtk_attach(NULL) == ENOENT && starts == 0 && stops == 0 && releases == 0);
    available = &firmware;
    setup_error = USB_ERR_NOMEM;
    CHECK(mtk_attach(NULL) == EIO && starts == 0 && stops == 1 && releases == 1);
    setup_error = USB_ERR_NORMAL_COMPLETION;
    setup_result = ETIMEDOUT;
    CHECK(mtk_attach(NULL) == ETIMEDOUT && starts == 1 && stops == 2 && releases == 2);
    setup_result = 0;
    attach_result = ENXIO;
    if2 = 1;
    CHECK(mtk_attach(NULL) == ENXIO && parents == 0 && power_offs == 1);
    attach_result = 0;
    if2 = 0;
    CHECK(mtk_attach(NULL) == 0 && parents == 0);
    if2 = 1;
    CHECK(mtk_attach(NULL) == 0 && parents == 1);
    CHECK(starts == 5 && stops == 6 && releases == 5 && active_mutex == NULL);
    /* Real USB stack clears device ivars right after attach returns. */
    ivars = NULL;
    detach_result = EBUSY;
    CHECK(mtk_detach(NULL) == EBUSY && power_offs == 1);
    detach_result = 0;
    CHECK(mtk_detach(NULL) == 0 && power_offs == 1);
    CHECK(mtk_shutdown(NULL) == 0 && power_offs == 1);
    ivars = &args;
    if2 = 0;
    CHECK(mtk_attach(NULL) == 0 && parents == 1);
    ivars = NULL;
    CHECK(mtk_shutdown(NULL) == 0 && power_offs == 2);
    CHECK(mtk_detach(NULL) == 0 && power_offs == 3);
    CHECK(starts == 8 && stops == 9);
    printf("PASS: probe filters, USB completion and errors, attachment cleanup, detach, shutdown\n");
    return 0;
}
