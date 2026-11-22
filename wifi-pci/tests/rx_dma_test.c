/* SPDX-License-Identifier: BSD-2-Clause */
#include <sys/param.h>
#include <sys/errno.h>
#include <sys/kernel.h>
#include <sys/module.h>
#include <machine/bus.h>

static unsigned int maps_until_failure;

static int
test_dmamap_load(bus_dma_tag_t tag, bus_dmamap_t map, void *data,
    bus_size_t len, bus_dmamap_callback_t *callback, void *arg, int flags)
{
	if (maps_until_failure && --maps_until_failure == 0) {
		callback(arg, NULL, 0, EFBIG);
		return (0);
	}
	return (bus_dmamap_load(tag, map, data, len, callback, arg, flags));
}

#define bus_dmamap_load test_dmamap_load
#include "rx_dma.h"
#undef bus_dmamap_load

#define CHECK(expr) do {					\
	if (!(expr)) {						\
		printf("mt7925 RX DMA: failed at line %d\n", __LINE__);	\
		error = EIO;					\
		goto done;					\
	}							\
} while (0)

static int
mt7925_rx_ring_test(void)
{
	struct mt7925_rx_ring ring = {0};
	struct mt7925_rx_buf slots[4] = {0};
	int error = 0;

	maps_until_failure = 3;
	CHECK(mt7925_rx_ring_init(&ring, NULL, slots, nitems(slots), 2048) == EFBIG);
	CHECK(ring.dma.tag == NULL && ring.count == 0);
	for (unsigned int i = 0; i < nitems(slots); i++)
		CHECK(slots[i].data == NULL);
	CHECK(mt7925_rx_ring_init(&ring, NULL, slots, nitems(slots), 2048) == 0);
	CHECK(mt7925_rx_buf_post(&slots[3]) == 0);
	CHECK(mt7925_rx_buf_post(&slots[0]) == 0);
	CHECK(mt7925_rx_ring_complete(&ring, 3, false) == EAGAIN);
	CHECK(slots[3].device_owned);
	CHECK(mt7925_rx_ring_complete(&ring, 3, true) == 0);
	CHECK(mt7925_rx_buf_post(&slots[3]) == 0);
	CHECK(mt7925_rx_ring_reclaim(&ring, false) == EBUSY);
	CHECK(mt7925_rx_ring_destroy(&ring) == EBUSY);
	CHECK(slots[0].device_owned && slots[3].device_owned);
	CHECK(mt7925_rx_ring_reclaim(&ring, true) == 0);
	CHECK(!slots[0].device_owned && !slots[3].device_owned);
	CHECK(mt7925_rx_buf_post(&slots[0]) == 0);
	CHECK(mt7925_rx_ring_complete(&ring, 0, true) == 0);
	CHECK(mt7925_rx_ring_destroy(&ring) == 0 && ring.dma.tag == NULL);
	printf("mt7925 RX ring: PASS: partial allocation rollback, completion gate, reset and repost\n");
done:
	maps_until_failure = 0;
	mt7925_rx_ring_reclaim(&ring, true);
	mt7925_rx_ring_destroy(&ring);
	return (error);
}

static int
mt7925_rx_dma_test(void)
{
	struct mt7925_rx_dma dma = {0};
	struct mt7925_rx_buf buf[16] = {0};
	int error = 0;

	CHECK(mt7925_rx_dma_init(&dma, NULL, 0) == EINVAL);
	CHECK(mt7925_rx_dma_init(&dma, NULL, PAGE_SIZE + 1) == EINVAL);
	CHECK(mt7925_rx_buf_alloc(&dma, &buf[0]) == EINVAL);
	CHECK(mt7925_rx_dma_init(&dma, NULL, 2048) == 0);
	CHECK(mt7925_rx_dma_init(&dma, NULL, 2048) == EBUSY);
	maps_until_failure = 1;
	CHECK(mt7925_rx_buf_alloc(&dma, &buf[0]) == EFBIG);
	CHECK(buf[0].dma == NULL && buf[0].data == NULL && dma.live == 0);
	for (unsigned int i = 0; i < nitems(buf); i++) {
		CHECK(mt7925_rx_buf_alloc(&dma, &buf[i]) == 0);
		CHECK((buf[i].addr & 3) == 0 &&
		    buf[i].addr <= BUS_SPACE_MAXADDR_32BIT - dma.size + 1);
		for (unsigned int j = 0; j < i; j++)
			CHECK(buf[i].addr != buf[j].addr);
		CHECK(mt7925_rx_buf_alloc(&dma, &buf[i]) == EBUSY);
		CHECK(mt7925_rx_buf_complete(&buf[i]) == EINVAL);
		CHECK(mt7925_rx_buf_post(&buf[i]) == 0);
		CHECK(mt7925_rx_buf_post(&buf[i]) == EINVAL);
		CHECK(mt7925_rx_buf_free(&buf[i]) == EBUSY);
	}
	CHECK(dma.live == nitems(buf));
	CHECK(mt7925_rx_dma_destroy(&dma) == EBUSY);
	for (unsigned int i = 0; i < nitems(buf); i++) {
		CHECK(mt7925_rx_buf_complete(&buf[i]) == 0);
		CHECK(((const uint8_t *)buf[i].data)[0] == 0);
		CHECK(mt7925_rx_buf_post(&buf[i]) == 0);
		CHECK(mt7925_rx_buf_complete(&buf[i]) == 0);
		CHECK(mt7925_rx_buf_free(&buf[i]) == 0);
		CHECK(mt7925_rx_buf_free(&buf[i]) == 0);
		CHECK(buf[i].data == NULL && !buf[i].device_owned);
	}
	CHECK(dma.live == 0);
	CHECK(mt7925_rx_dma_destroy(&dma) == 0 && dma.tag == NULL);
	printf("mt7925 RX DMA: PASS: map failure cleanup, 16 mapped buffers, ownership and repost\n");
done:
	maps_until_failure = 0;
	/* No device is attached to this test's tag. */
	for (unsigned int i = 0; i < nitems(buf); i++) {
		if (buf[i].device_owned)
			mt7925_rx_buf_complete(&buf[i]);
		mt7925_rx_buf_free(&buf[i]);
	}
	mt7925_rx_dma_destroy(&dma);
	return (error);
}

static int
mt7925_rx_dma_modevent(module_t mod __unused, int type, void *arg __unused)
{
	switch (type) {
	case MOD_LOAD:
		if (mt7925_rx_dma_test() != 0)
			return (EIO);
		return (mt7925_rx_ring_test());
	case MOD_UNLOAD:
		return (0);
	default:
		return (EOPNOTSUPP);
	}
}

static moduledata_t mt7925_rx_dma_test_mod = {
	"mt7925_rx_dma_test", mt7925_rx_dma_modevent, NULL
};
DECLARE_MODULE(mt7925_rx_dma_test, mt7925_rx_dma_test_mod, SI_SUB_DRIVERS,
    SI_ORDER_MIDDLE);
MODULE_VERSION(mt7925_rx_dma_test, 1);
