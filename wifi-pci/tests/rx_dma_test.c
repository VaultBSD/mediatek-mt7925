/* SPDX-License-Identifier: BSD-2-Clause */
#include <sys/param.h>
#include <sys/errno.h>
#include <sys/kernel.h>
#include <sys/module.h>
#include <machine/bus.h>

static bool fail_map;

static int
test_dmamap_load(bus_dma_tag_t tag, bus_dmamap_t map, void *data,
    bus_size_t len, bus_dmamap_callback_t *callback, void *arg, int flags)
{
	if (fail_map) {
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
	fail_map = true;
	CHECK(mt7925_rx_buf_alloc(&dma, &buf[0]) == EFBIG);
	CHECK(buf[0].dma == NULL && buf[0].data == NULL && dma.live == 0);
	fail_map = false;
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
	fail_map = false;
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
		return (mt7925_rx_dma_test());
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
