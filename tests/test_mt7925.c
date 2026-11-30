/* SPDX-License-Identifier: ISC */
#include "mt7925.h"
#ifdef _KERNEL
#include <sys/param.h>
#include <sys/errno.h>
#include <sys/priv.h>
#include <sys/sysctl.h>
#include <sys/systm.h>
#else
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#endif

struct fake {
    unsigned calls, fail_at, short_at, queries, blocks, sleeps, resets;
    unsigned busy, empty, empty_forever, data_busy, already, rst_wait, rst_forever;
    int event_byte, event_value, event_size, func_size, invalid, clear_on_reset;
    uint32_t chip, version, chip_after_reset, connv3;
    uint8_t op, flag;
};

static void put32(uint8_t *p, uint32_t x)
{
    p[0] = x; p[1] = x >> 8; p[2] = x >> 16; p[3] = x >> 24;
}

static struct fake fresh(void)
{
    struct fake f = {0};
    f.chip = 0x7925;
    f.event_byte = f.event_size = -1;
    return f;
}

static int ctrl(void *ctx, uint8_t type, uint8_t request, uint16_t value,
    uint16_t index, uint8_t *data, uint16_t length, uint16_t *actual)
{
    struct fake *f = ctx;
    uint32_t reg = (uint32_t)value << 16 | index;
    f->calls++;
    if (f->calls == f->fail_at)
        return EIO;
#define assert(expr) do { if (!(expr)) { f->invalid = 1; return EINVAL; } } while (0)
    *actual = length;
    if (type == 0xc0 && request == 0x63) {
        assert(length == 4);
        assert(reg == 0x70010200 || reg == 0x80021004);
        put32(data, reg == 0x70010200 ? f->chip : f->version);
    } else if (type == 0xde) {
        assert(request == 1 && length == 4);
        if (reg == 0x18011100)
            put32(data, 0x80);
        else if (reg == 0x70028610)
            put32(data, f->connv3);
        else if (reg == 0x70002510) {
            if (f->rst_wait && !f->rst_forever) f->rst_wait--;
            put32(data, (f->rst_wait || f->rst_forever) ? 0 : 0x100);
        } else {
            assert(reg == 0x74000024 || reg == 0x74000308);
            put32(data, 0);
        }
    } else if (type == 0x5e) {
        assert(request == 2 && length == 4);
        if (reg == 0x18011100)
            assert(data[0] == 0x82);
        else if (reg == 0x70028610) {
            f->connv3 = (uint32_t)data[0] | (uint32_t)data[1] << 8 |
                (uint32_t)data[2] << 16 | (uint32_t)data[3] << 24;
        } else if (reg == 0x74000024 || reg == 0x74000308) {
            assert(data[0] == 0xff && data[1] == 0 && data[2] == 0 && data[3] == 0);
        } else {
            assert(reg == 0x74011890);
            assert(data[0] == 1 && data[1] == 0 && data[2] == 1 && data[3] == 0);
        }
    } else if (type == 0x20) {
        assert(request == 0 && value == 0 && index == 0);
        assert(length >= 9 && length <= 258);
        assert(data[0] == 0x6f && data[1] == 0xfc && data[2] == length - 3);
        assert(data[3] == 1 && data[5] == length - 7 && data[6] == 0);
        f->op = data[4]; f->flag = data[7];
        if (f->op == 1 && f->flag == 0) {
            assert(length == 61 && data[8] == 0);
            f->queries++;
        } else if (f->op == 1) {
            assert(f->flag >= 1 && f->flag <= 3);
            f->blocks++;
        } else {
            assert(f->op == 6 && length == 9);
        }
    } else {
        assert(type == 0xc0 && request == 1 && value == 0x30 && index == 0);
        assert(length == 64);
        memset(data, 0, length);
        if (f->empty || f->empty_forever) {
            if (f->empty) f->empty--;
            *actual = 0;
        } else {
            *actual = f->op == 6 && f->func_size ? f->func_size : 7;
            data[0] = 0xe4; data[1] = *actual - 2;
            data[2] = 2; data[3] = f->op; data[4] = *actual - 6;
            if (f->op == 1 && f->flag == 0) {
                if (f->busy) { f->busy--; data[6] = 1; }
                else data[6] = f->already ? 2 : 0;
            } else if (f->op == 1 && f->data_busy) {
                data[6] = 1;
            }
            if (*actual == 9) { data[7] = 4; data[8] = 4; }
            if (f->event_byte >= 0) data[f->event_byte] = f->event_value;
            if (f->event_size >= 0) *actual = f->event_size;
        }
    }
    if (f->calls == f->short_at) (*actual)--;
#undef assert
    return 0;
}

static void nap(void *ctx, unsigned ms)
{
    struct fake *f = ctx;
    if (ms != 20 && ms != 100 && ms != 110)
        f->invalid = 1;
    f->sleeps++;
}

static int run(struct fake *f, const uint8_t *fw, size_t size)
{
    struct mt7925_io io = {f, ctrl, nap};
    return mt7925_setup(&io, fw, size);
}

static int wrap_ctrl(void *ctx, uint8_t type, uint8_t request, uint16_t value,
    uint16_t index, uint8_t *data, uint16_t length, uint16_t *actual)
{
    struct fake *f = ctx;
    uint32_t reg = (uint32_t)value << 16 | index;
    int err = ctrl(ctx, type, request, value, index, data, length, actual);
    if (!err && type == 0xde && request == 1 && reg == 0x70002510 &&
        (data[1] & 1)) {
        f->resets++;
        if (f->clear_on_reset) {
            f->empty_forever = 0;
            f->event_byte = -1;
            f->event_size = -1;
            if (f->chip_after_reset)
                f->chip = f->chip_after_reset;
        }
    }
    return err;
}

static int test_cases(void)
{
    uint8_t fw[889] = {0}, bad[sizeof(fw)];
    struct fake f = {0};
    struct mt7925_io rio = {&f, wrap_ctrl, nap};
    unsigned calls, rcalls, i, j;
    put32(fw + 44, 3);
    put32(fw + 100, 288); put32(fw + 112, 600);
    put32(fw + 228, 888); put32(fw + 240, 1);
    memset(fw + 288, 0xa5, 601);
#define assert(expr) do { if (!(expr) || f.invalid) return __LINE__; } while (0)
    assert(mt7925_validate(NULL, 100) == EINVAL);
    assert(mt7925_validate(fw, 4u * 1024 * 1024 + 1) == EINVAL);
    for (i = 0; i < sizeof(fw); i++)
        assert(mt7925_validate(fw, i) == EINVAL);
    for (i = 0; i < 5; i++) {
        memcpy(bad, fw, sizeof(fw));
        if (i == 0) put32(bad + 44, 0);
        if (i == 1) put32(bad + 44, UINT32_MAX);
        if (i == 2) put32(bad + 100, 287);
        if (i == 3) put32(bad + 100, UINT32_MAX);
        if (i == 4) put32(bad + 112, UINT32_MAX);
        f = fresh(); assert(run(&f, bad, sizeof(bad)) == EINVAL);
        assert(f.calls == 0);
    }
    f = fresh(); assert(run(&f, fw, sizeof(fw)) == 0);
    assert(f.blocks == 4 && f.queries == 2);
    calls = f.calls;
    /* Every USB transfer must propagate failure and reject a short transfer. */
    for (i = 1; i <= calls; i++) {
        int rc;
        f = fresh(); f.fail_at = i;
        assert(run(&f, fw, sizeof(fw)) == EIO);
        f = fresh(); f.short_at = i;
        rc = mt7925_setup(&rio, fw, sizeof(fw));
        assert(rc != 0 || f.resets == 1);
    }
    f = fresh(); f.chip = 0x7961; assert(run(&f, fw, sizeof(fw)) == ENODEV);
    f = fresh(); f.version = 1; assert(run(&f, fw, sizeof(fw)) == ENODEV);
    f = fresh(); f.already = 1;
    assert(run(&f, fw, sizeof(fw)) == 0 && f.blocks == 0);
    f = fresh(); f.busy = 2; f.empty = 1; f.func_size = 9;
    assert(run(&f, fw, sizeof(fw)) == 0 && f.sleeps == 4);
    f = fresh(); f.busy = 20; assert(run(&f, fw, sizeof(fw)) == EBUSY);
    f = fresh(); f.empty_forever = 1;
    assert(mt7925_setup(&rio, fw, sizeof(fw)) == ETIMEDOUT && f.resets == 1);
    f = fresh(); f.empty_forever = 1; f.clear_on_reset = 1; f.rst_wait = 2;
    assert(mt7925_setup(&rio, fw, sizeof(fw)) == 0 && f.resets == 1);
    f = fresh(); f.event_byte = 0; f.event_value = 0xff; f.clear_on_reset = 1;
    f.chip_after_reset = 0x7961;
    assert(mt7925_setup(&rio, fw, sizeof(fw)) == ENODEV && f.resets == 1);
    f = fresh(); f.event_byte = 0; f.event_value = 0xff; f.rst_forever = 1;
    assert(mt7925_setup(&rio, fw, sizeof(fw)) == ETIMEDOUT);
    f = fresh(); f.data_busy = 1; assert(run(&f, fw, sizeof(fw)) == EIO);
    for (i = 0; i < 7; i++) {
        f = fresh(); f.event_byte = i; f.event_value = 0xff;
        assert(run(&f, fw, sizeof(fw)) == EPROTO);
    }
    for (i = 0; i < 67; i++) {
        if (i == 7) continue;
        f = fresh(); f.event_size = i;
        assert(run(&f, fw, sizeof(fw)) != 0);
    }
    f = fresh(); assert(mt7925_subsys_reset(&rio) == 0);
    rcalls = f.calls;
    for (i = 1; i <= rcalls; i++) {
        f = fresh(); f.fail_at = i;
        assert(mt7925_subsys_reset(&rio) == EIO);
        f = fresh(); f.short_at = i;
        assert(mt7925_subsys_reset(&rio) != 0);
    }
    f = fresh(); f.rst_forever = 1;
    assert(mt7925_subsys_reset(&rio) == ETIMEDOUT);
    for (j = 0; j < 6; j++) {
        struct mt7925_io io;
        f = fresh();
        if (j == 1 || j == 2 || j == 4) f.func_size = 9;
        if (j == 2) { f.event_byte = 8; f.event_value = 0; }
        if (j == 3) { f.event_byte = 6; f.event_value = 1; }
        if (j == 4) { f.event_byte = 7; f.event_value = 0; }
        if (j == 5) f.func_size = 8;
        io = (struct mt7925_io){&f, ctrl, nap};
        assert(mt7925_power_off(&io) == (j < 2 ? 0 : EIO));
    }
#undef assert
    return 0;
}

#ifdef _KERNEL
static int
mt7925_coverage_test(SYSCTL_HANDLER_ARGS)
{
    int error = priv_check(req->td, PRIV_DRIVER);
    int line;

    if (error != 0)
        return error;
    line = test_cases();
    return SYSCTL_OUT(req, &line, sizeof(line));
}
SYSCTL_PROC(_debug, OID_AUTO, usb_coverage_mtk_test,
    CTLTYPE_INT | CTLFLAG_RD | CTLFLAG_MPSAFE, NULL, 0,
    mt7925_coverage_test, "I", "Run mock USB protocol tests; zero means pass");
#else
#include <assert.h>

int main(int argc, char **argv)
{
    int line = test_cases();
    if (line) {
        fprintf(stderr, "Protocol test failed at line %d\n", line);
        return 1;
    }
    if (argc == 2) {
        struct fake f;
        FILE *fp = fopen(argv[1], "rb");
        uint8_t *image;
        long length;
        clock_t begin;
        assert(fp && fseek(fp, 0, SEEK_END) == 0);
        length = ftell(fp); assert(length > 0);
        rewind(fp); image = malloc((size_t)length); assert(image);
        assert(fread(image, 1, (size_t)length, fp) == (size_t)length);
        assert(fclose(fp) == 0 && mt7925_validate(image, length) == 0);
        begin = clock();
        for (unsigned i = 0; i < 100; i++) {
            f = fresh(); assert(run(&f, image, length) == 0 && !f.invalid);
        }
        printf("Mock USB protocol CPU: %.3f ms/image (%ld bytes, %u blocks)\n",
            1000.0 * (clock() - begin) / CLOCKS_PER_SEC / 100, length, f.blocks);
        free(image);
    }
    puts("PASS: validation, framing, retry bounds, every transfer failure and short transfer");
    return 0;
}
#endif
