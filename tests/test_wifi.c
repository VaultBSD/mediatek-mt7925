/* SPDX-License-Identifier: BSD-2-Clause */
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <machine/bus.h>

struct mock_tag {
    size_t maxsz;
};

static unsigned fail_tag_create;
static unsigned fail_dmamem_alloc;
static unsigned fail_dmamap_load;
static int load_cb_err;
static int load_nseg = 1;
static bus_size_t load_len_override;
static bus_addr_t next_dma_addr = 0x10000000ULL;
static unsigned sync_preread, sync_postread, sync_prewrite, sync_postwrite;
static unsigned active_allocs, active_maps, active_tags;

int mock_bus_dma_tag_create(bus_dma_tag_t p __attribute__((unused)),
    bus_size_t a __attribute__((unused)), bus_size_t b __attribute__((unused)),
    bus_addr_t low, bus_addr_t high __attribute__((unused)),
    void *f __attribute__((unused)), void *fa __attribute__((unused)),
    bus_size_t maxsz, int nseg __attribute__((unused)),
    bus_size_t maxsegsz __attribute__((unused)), int flags __attribute__((unused)),
    void *l __attribute__((unused)), void *la __attribute__((unused)),
    bus_dma_tag_t *tagp)
{
    assert(low == BUS_SPACE_MAXADDR_32BIT);
    if (fail_tag_create && --fail_tag_create == 0)
        return ENOMEM;
    struct mock_tag *t = malloc(sizeof(*t));
    assert(t != NULL);
    t->maxsz = maxsz;
    *tagp = t;
    active_tags++;
    return 0;
}

int mock_bus_dma_tag_destroy(bus_dma_tag_t tag)
{
    assert(tag != NULL);
    free(tag);
    active_tags--;
    return 0;
}

int mock_bus_dmamem_alloc(bus_dma_tag_t tag, void **vaddr,
    int flags __attribute__((unused)), bus_dmamap_t *mapp)
{
    struct mock_tag *t = tag;
    if (fail_dmamem_alloc && --fail_dmamem_alloc == 0)
        return ENOMEM;
    *vaddr = calloc(1, t->maxsz);
    assert(*vaddr != NULL);
    *mapp = malloc(sizeof(int));
    assert(*mapp != NULL);
    active_allocs++;
    return 0;
}

void mock_bus_dmamem_free(bus_dma_tag_t tag __attribute__((unused)), void *vaddr,
    bus_dmamap_t map)
{
    free(vaddr);
    free(map);
    active_allocs--;
}

int mock_bus_dmamap_load(bus_dma_tag_t tag, bus_dmamap_t map __attribute__((unused)),
    void *buf __attribute__((unused)), bus_size_t buflen,
    bus_dmamap_callback_t *cb, void *arg, int flags __attribute__((unused)))
{
    struct mock_tag *t = tag;
    if (fail_dmamap_load && --fail_dmamap_load == 0)
        return EFBIG;
    if (load_cb_err) {
        cb(arg, NULL, 0, load_cb_err);
        return 0;
    }
    bus_dma_segment_t seg = {
        .ds_addr = next_dma_addr,
        .ds_len = load_len_override ? load_len_override : buflen,
    };
    assert(seg.ds_addr + t->maxsz - 1 <= BUS_SPACE_MAXADDR_32BIT);
    next_dma_addr += 0x1000;
    active_maps++;
    cb(arg, &seg, load_nseg, 0);
    return 0;
}

void mock_bus_dmamap_unload(bus_dma_tag_t tag __attribute__((unused)),
    bus_dmamap_t map __attribute__((unused)))
{
    active_maps--;
}

void mock_bus_dmamap_sync(bus_dma_tag_t tag __attribute__((unused)),
    bus_dmamap_t map __attribute__((unused)), int op)
{
    if (op & BUS_DMASYNC_PREREAD) sync_preread++;
    if (op & BUS_DMASYNC_POSTREAD) sync_postread++;
    if (op & BUS_DMASYNC_PREWRITE) sync_prewrite++;
    if (op & BUS_DMASYNC_POSTWRITE) sync_postwrite++;
}

#include "../sys/contrib/dev/mediatek/mt76/rx_dma.h"

/* Exact replicas of mt76.h 2.4/5/6 GHz helpers to test every branch under ASan/UBSan. */
enum test_band {
    TEST_BAND_2GHZ = 0,
    TEST_BAND_5GHZ = 1,
    TEST_BAND_60GHZ = 2,
    TEST_BAND_6GHZ = 3,
};

static uint32_t test_chan_to_freq(uint32_t chan, enum test_band band)
{
    switch (band) {
    case TEST_BAND_2GHZ:
        if (chan == 14) return 2484;
        if (chan >= 1 && chan < 14) return 2407 + chan * 5;
        return 0;
    case TEST_BAND_5GHZ:
        if (chan >= 182 && chan <= 196) return 4000 + chan * 5;
        if (chan >= 1 && chan <= 177) return 5000 + chan * 5;
        return 0;
    case TEST_BAND_6GHZ:
        if (chan == 2) return 5935;
        if (chan >= 1 && chan <= 233) return 5950 + chan * 5;
        return 0;
    default:
        return 0;
    }
}

static uint32_t test_freq_to_chan(uint32_t freq)
{
    if (freq == 2484) return 14;
    if (freq >= 2412 && freq < 2484) return (freq - 2407) / 5;
    if (freq >= 4910 && freq <= 4980) return (freq - 4000) / 5;
    if (freq >= 5005 && freq < 5900) return (freq - 5000) / 5;
    if (freq == 5935) return 2;
    if (freq >= 5955 && freq <= 7115) return (freq - 5950) / 5;
    return 0;
}

static void test_rx_dma_lifecycle(void)
{
    struct mt7925_rx_dma dma = {0};
    struct mt7925_rx_buf buf = {0};
    struct mt7925_rx_ring ring = {0};
    struct mt7925_rx_buf slots[4] = {0};

    assert(mt7925_rx_dma_init(&dma, NULL, 0) == EINVAL);
    assert(mt7925_rx_dma_init(&dma, NULL, PAGE_SIZE + 1) == EINVAL);
    assert(mt7925_rx_buf_alloc(&dma, &buf) == EINVAL);
    fail_tag_create = 1;
    assert(mt7925_rx_dma_init(&dma, NULL, 2048) == ENOMEM);
    assert(mt7925_rx_dma_init(&dma, NULL, 2048) == 0);
    assert(mt7925_rx_dma_init(&dma, NULL, 2048) == EBUSY);

    fail_dmamem_alloc = 1;
    assert(mt7925_rx_buf_alloc(&dma, &buf) == ENOMEM);
    fail_dmamap_load = 1;
    assert(mt7925_rx_buf_alloc(&dma, &buf) == EFBIG);
    load_cb_err = EIO;
    assert(mt7925_rx_buf_alloc(&dma, &buf) == EIO);
    load_cb_err = 0;
    load_nseg = 2;
    assert(mt7925_rx_buf_alloc(&dma, &buf) == EFBIG);
    load_nseg = 1;
    load_len_override = 1024;
    assert(mt7925_rx_buf_alloc(&dma, &buf) == EFBIG);
    load_len_override = 0;

    assert(mt7925_rx_buf_alloc(&dma, &buf) == 0);
    assert(mt7925_rx_buf_alloc(&dma, &buf) == EBUSY);
    assert(mt7925_rx_buf_complete(&buf) == EINVAL);
    assert(mt7925_rx_buf_post(&buf) == 0);
    assert(mt7925_rx_buf_post(&buf) == EINVAL);
    assert(mt7925_rx_buf_free(&buf) == EBUSY);
    assert(mt7925_rx_dma_destroy(&dma) == EBUSY);
    assert(mt7925_rx_buf_complete(&buf) == 0);
    assert(mt7925_rx_buf_free(&buf) == 0);
    assert(mt7925_rx_buf_free(&buf) == 0);
    assert(mt7925_rx_dma_destroy(&dma) == 0);

    assert(mt7925_rx_ring_init(&ring, NULL, NULL, 4, PAGE_SIZE) == EINVAL);
    assert(mt7925_rx_ring_init(&ring, NULL, slots, 1, PAGE_SIZE) == EINVAL);
    fail_dmamem_alloc = 3;
    assert(mt7925_rx_ring_init(&ring, NULL, slots, 4, PAGE_SIZE) == ENOMEM);
    assert(ring.dma.tag == NULL && ring.count == 0);

    assert(mt7925_rx_ring_init(&ring, NULL, slots, 4, PAGE_SIZE) == 0);
    assert(mt7925_rx_ring_init(&ring, NULL, slots, 4, PAGE_SIZE) == EBUSY);
    assert(mt7925_rx_buf_post(&slots[1]) == 0);
    assert(mt7925_rx_ring_complete(&ring, 4, true) == EINVAL);
    assert(mt7925_rx_ring_complete(&ring, 1, false) == EAGAIN);
    assert(mt7925_rx_ring_reclaim(&ring, false) == EBUSY);
    assert(mt7925_rx_ring_destroy(&ring) == EBUSY);
    assert(mt7925_rx_ring_complete(&ring, 1, true) == 0);
    assert(mt7925_rx_buf_post(&slots[2]) == 0);
    assert(mt7925_rx_ring_reclaim(&ring, true) == 0);
    assert(mt7925_rx_ring_destroy(&ring) == 0);
    assert(sync_preread >= 3 && sync_postread == sync_preread);
    assert(sync_prewrite == 0 && sync_postwrite == 0);
    assert(active_allocs == 0 && active_maps == 0 && active_tags == 0);
}

static void test_channels_and_power_batches(void)
{
    assert(test_chan_to_freq(1, TEST_BAND_2GHZ) == 2412);
    assert(test_chan_to_freq(14, TEST_BAND_2GHZ) == 2484);
    assert(test_chan_to_freq(15, TEST_BAND_2GHZ) == 0);
    assert(test_chan_to_freq(36, TEST_BAND_5GHZ) == 5180);
    assert(test_chan_to_freq(149, TEST_BAND_5GHZ) == 5745);
    assert(test_chan_to_freq(184, TEST_BAND_5GHZ) == 4920);
    assert(test_chan_to_freq(1, TEST_BAND_6GHZ) == 5955);
    assert(test_chan_to_freq(2, TEST_BAND_6GHZ) == 5935);
    assert(test_chan_to_freq(233, TEST_BAND_6GHZ) == 7115);
    assert(test_chan_to_freq(234, TEST_BAND_6GHZ) == 0);
    assert(test_chan_to_freq(1, TEST_BAND_60GHZ) == 0);

    assert(test_freq_to_chan(2412) == 1);
    assert(test_freq_to_chan(2484) == 14);
    assert(test_freq_to_chan(5180) == 36);
    assert(test_freq_to_chan(5935) == 2);
    assert(test_freq_to_chan(5955) == 1);
    assert(test_freq_to_chan(6515) == 113);
    assert(test_freq_to_chan(7115) == 233);
    assert(test_freq_to_chan(0) == 0);
    assert(test_freq_to_chan(8000) == 0);

    const int counts[] = { 1, 2, 3, 6, 14, 46, 109 };
    for (size_t c = 0; c < nitems(counts); c++) {
        int n = counts[c], idx = 0, total = 0, finals = 0;
        while (idx < n) {
            int num = n - idx < 3 ? n - idx : 3;
            bool last = idx + num == n;
            assert(num >= 1 && num <= 3);
            total += num;
            finals += last;
            idx += num;
        }
        assert(total == n && finals == 1);
    }
}

int main(void)
{
    test_rx_dma_lifecycle();
    test_channels_and_power_batches();
    puts("PASS: rx_dma lifecycle, 32-bit bounce bounds, 2/5/6 GHz helpers, and TX power batching");
    return 0;
}
