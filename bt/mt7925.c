/*-
 * SPDX-License-Identifier: ISC
 * Copyright (c) 2026 Vasyl and contributors
 *
 * Permission to use, copy, modify, and/or distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
 * WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
 * ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
 * WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
 * ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
 * OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 *
 * Protocol reference: Linux drivers/bluetooth/btmtk.c (ISC, MediaTek Inc.).
 */
#include "mt7925.h"
#ifdef _KERNEL
#include <sys/errno.h>
#include <sys/systm.h>
#else
#include <errno.h>
#include <string.h>
#endif

#define HEADER 96u
#define SECTION 64u
#define BLOCK 250u
#define CHIP_ID 0x70010200u
#define FW_VERSION 0x80021004u
#define SLEEP_PROTECTION 0x18011100u
#define ENDPOINT_RESET 0x74011890u
#define BT_MISC 0x70002510u
#define BT_RST_DONE 0x00000100u
#define BT_RESET_CONNV3 0x70028610u
#define UDMA_INT_STA_BT 0x74000024u
#define UDMA_INT_STA_BT1 0x74000308u

static uint32_t
get32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 |
        (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

int
mt7925_validate(const uint8_t *fw, size_t size)
{
    uint32_t count, i, offset, length;
    size_t end;

    if (fw == NULL || size < HEADER || size > 4u * 1024 * 1024)
        return EINVAL;
    count = get32(fw + 44);
    if (count == 0 || count > (size - HEADER) / SECTION)
        return EINVAL;
    end = HEADER + (size_t)count * SECTION;
    /* Validate every section before the first hardware write. */
    for (i = 0; i < count; i++) {
        const uint8_t *map = fw + HEADER + (size_t)i * SECTION;
        offset = get32(map + 4);
        length = get32(map + 16);
        if (length && (offset < end || offset > size || length > size - offset))
            return EINVAL;
    }
    return 0;
}

static int
reg_read(const struct mt7925_io *io, uint32_t reg, int uhw, uint32_t *value)
{
    uint8_t buf[4];
    uint16_t actual = 0;
    int error;

    error = io->ctrl(io->ctx, uhw ? 0xde : 0xc0, uhw ? 1 : 0x63,
        reg >> 16, reg & 0xffff, buf, sizeof(buf), &actual);
    if (error)
        return error;
    if (actual != sizeof(buf))
        return EIO;
    *value = get32(buf);
    return 0;
}

static int
reg_write(const struct mt7925_io *io, uint32_t reg, uint32_t value)
{
    uint8_t buf[4] = {value, value >> 8, value >> 16, value >> 24};
    uint16_t actual = 0;
    int error;

    error = io->ctrl(io->ctx, 0x5e, 2, reg >> 16, reg & 0xffff,
        buf, sizeof(buf), &actual);
    return error ? error : actual == sizeof(buf) ? 0 : EIO;
}

static int
bypass_sleep(const struct mt7925_io *io)
{
    uint32_t value;
    int error = reg_read(io, SLEEP_PROTECTION, 1, &value);
    return error ? error : reg_write(io, SLEEP_PROTECTION, value | 2);
}

static int
wmt(const struct mt7925_io *io, uint8_t op, uint8_t flag,
    const uint8_t *data, uint16_t size, uint8_t *status)
{
    uint8_t cmd[258], event[64];
    uint16_t actual = 0, payload;
    unsigned retry;
    int error;

    /* WMT's five-byte header plus data must fit HCI's one-byte length. */
    cmd[0] = 0x6f;
    cmd[1] = 0xfc;
    cmd[2] = size + 5;
    cmd[3] = 1;
    cmd[4] = op;
    cmd[5] = size + 1;
    cmd[6] = (size + 1) >> 8;
    cmd[7] = flag;
    memcpy(cmd + 8, data, size);
    error = io->ctrl(io->ctx, 0x20, 0, 0, 0, cmd, size + 8, &actual);
    if (error || actual != size + 8)
        return error ? error : EIO;

    for (retry = 0; retry < 100; retry++) {
        actual = 0;
        error = io->ctrl(io->ctx, 0xc0, 1, 0x30, 0, event,
            sizeof(event), &actual);
        if (error)
            return error;
        if (actual == 0) {
            io->sleep_ms(io->ctx, 20);
            continue;
        }
        if (actual < 7 || actual > sizeof(event) || event[0] != 0xe4 ||
            event[1] != actual - 2 || event[2] != 2 || event[3] != op)
            return EPROTO;
        payload = (uint16_t)event[4] | (uint16_t)event[5] << 8;
        if (payload != actual - 6)
            return EPROTO;
        *status = event[6];
        if (op == 6) {
            if (actual == 9)
                return event[7] == 4 && event[8] == 4 ? 0 : EIO;
            return actual == 7 && *status == 0 ? 0 : EIO;
        }
        return *status <= 2 ? 0 : EPROTO;
    }
    return ETIMEDOUT;
}

static int
check_identity(const struct mt7925_io *io)
{
    uint32_t chip, version;
    int error;

    error = reg_read(io, CHIP_ID, 0, &chip);
    if (error)
        return error;
    if ((chip & 0xffff) != 0x7925)
        return ENODEV;
    error = reg_read(io, FW_VERSION, 0, &version);
    if (error)
        return error;
    /* The bundled firmware is specifically the _1_1 ROM variant. */
    if ((version & 0xff) != 0)
        return ENODEV;
    return 0;
}

static int
setup_firmware(const struct mt7925_io *io, const uint8_t *fw)
{
    uint32_t count, i, offset, left, sent;
    uint8_t query[53], status = 0, flag, on = 1;
    unsigned retry;
    int error;

    error = bypass_sleep(io);
    if (error)
        return error;
    count = get32(fw + 44);
    for (i = 0; i < count; i++) {
        const uint8_t *map = fw + HEADER + (size_t)i * SECTION;
        offset = get32(map + 4);
        left = get32(map + 16);
        if (left == 0)
            continue;
        query[0] = 0;
        memcpy(query + 1, map + 12, 52);
        for (retry = 0; retry < 20; retry++) {
            error = wmt(io, 1, 0, query, sizeof(query), &status);
            if (error)
                return error;
            if (status != 1)
                break;
            io->sleep_ms(io->ctx, 100);
        }
        if (status == 1)
            return EBUSY;
        if (status == 2)
            continue;
        sent = 0;
        while (left) {
            uint16_t length = left > BLOCK ? BLOCK : left;
            flag = sent == 0 ? 1 : left == length ? 3 : 2;
            error = wmt(io, 1, flag, fw + offset + sent, length, &status);
            if (error)
                return error;
            if (status == 1)
                return EIO;
            sent += length;
            left -= length;
        }
    }
    io->sleep_ms(io->ctx, 110);
    error = bypass_sleep(io);
    if (error)
        return error;
    error = reg_write(io, ENDPOINT_RESET, 0x00010001);
    return error ? error : wmt(io, 6, 0, &on, 1, &status);
}

int
mt7925_subsys_reset(const struct mt7925_io *io)
{
    static const uint32_t int_regs[2] = {UDMA_INT_STA_BT, UDMA_INT_STA_BT1};
    uint32_t value;
    unsigned i, retry;
    int error;

    error = reg_read(io, BT_RESET_CONNV3, 1, &value);
    if (error)
        return error;
    error = reg_write(io, BT_RESET_CONNV3, value | (1u << 5));
    if (error)
        return error;
    error = reg_read(io, BT_RESET_CONNV3, 1, &value);
    if (error)
        return error;
    value = (value & 0xffff00ffu) | (1u << 13);
    error = reg_write(io, BT_RESET_CONNV3, value);
    if (error)
        return error;
    error = reg_write(io, ENDPOINT_RESET, 0x00010001u);
    if (error)
        return error;
    error = reg_read(io, BT_RESET_CONNV3, 1, &value);
    if (error)
        return error;
    error = reg_write(io, BT_RESET_CONNV3, value | 1u);
    if (error)
        return error;
    for (i = 0; i < 2; i++) {
        error = reg_write(io, int_regs[i], 0x000000ffu);
        if (error)
            return error;
        error = reg_read(io, int_regs[i], 1, &value);
        if (error)
            return error;
    }
    io->sleep_ms(io->ctx, 100);
    for (retry = 0; retry < 50; retry++) {
        error = reg_read(io, BT_MISC, 1, &value);
        if (error)
            return error;
        if (value & BT_RST_DONE)
            return 0;
        io->sleep_ms(io->ctx, 20);
    }
    return ETIMEDOUT;
}

int
mt7925_setup(const struct mt7925_io *io, const uint8_t *fw, size_t size)
{
    int error;

    error = mt7925_validate(fw, size);
    if (error)
        return error;
    error = check_identity(io);
    if (error)
        return error;
    error = setup_firmware(io, fw);
    if (error == EPROTO || error == ETIMEDOUT) {
        int reset_err = mt7925_subsys_reset(io);
        if (reset_err)
            return reset_err;
        reset_err = check_identity(io);
        if (reset_err)
            return reset_err;
        error = setup_firmware(io, fw);
    }
    return error;
}

int
mt7925_power_off(const struct mt7925_io *io)
{
    uint8_t off = 0, status;
    return wmt(io, 6, 0, &off, 1, &status);
}
