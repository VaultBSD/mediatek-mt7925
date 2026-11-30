/* SPDX-License-Identifier: ISC */
#ifndef MT7925_H
#define MT7925_H
#ifdef _KERNEL
#include <sys/types.h>
#else
#include <stddef.h>
#include <stdint.h>
#endif

/* ctrl returns errno, records the exact byte count, and has a bounded timeout. */
struct mt7925_io {
    void *ctx;
    int (*ctrl)(void *, uint8_t, uint8_t, uint16_t, uint16_t,
        uint8_t *, uint16_t, uint16_t *);
    void (*sleep_ms)(void *, unsigned);
};

int mt7925_validate(const uint8_t *, size_t);
int mt7925_setup(const struct mt7925_io *, const uint8_t *, size_t);
int mt7925_power_off(const struct mt7925_io *);
int mt7925_subsys_reset(const struct mt7925_io *);
#endif
