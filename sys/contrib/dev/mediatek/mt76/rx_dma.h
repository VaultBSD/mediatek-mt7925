/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef MT7925_FREEBSD_RX_DMA_H
#define MT7925_FREEBSD_RX_DMA_H

#include <sys/param.h>
#include <sys/errno.h>
#include <sys/systm.h>
#include <machine/bus.h>

/* Serialize operations on a ring. Complete only after DMA has stopped. */
struct mt7925_rx_dma {
	bus_dma_tag_t tag;
	size_t size;
	unsigned int live;
};

struct mt7925_rx_buf {
	struct mt7925_rx_dma *dma;
	void *data;
	bus_dmamap_t map;
	bus_addr_t addr;
	bool device_owned;
};

struct mt7925_rx_mapping {
	bus_addr_t addr;
	bus_size_t len;
	int error;
	bool loaded;
};

struct mt7925_rx_ring {
	struct mt7925_rx_dma dma;
	struct mt7925_rx_buf *slots;
	unsigned int count;
};

static inline int
mt7925_rx_dma_init(struct mt7925_rx_dma *dma, bus_dma_tag_t parent, size_t size)
{
	int error;

	if (dma->tag != NULL)
		return (EBUSY);
	if (size == 0 || size > PAGE_SIZE)
		return (EINVAL);
	/* Prepare the shared 32-bit bounce zone before MCU TX takes its DMA lock. */
	error = bus_dma_tag_create(parent, 4, 0, BUS_SPACE_MAXADDR_32BIT,
	    BUS_SPACE_MAXADDR, NULL, NULL, size, 1, size, BUS_DMA_ALLOCNOW,
	    NULL, NULL, &dma->tag);
	if (error == 0)
		dma->size = size;
	return (error);
}

static inline void
mt7925_rx_dma_mapped(void *arg, bus_dma_segment_t *segs, int nseg, int error)
{
	struct mt7925_rx_mapping *result = arg;

	result->error = error;
	if (error != 0)
		return;
	result->loaded = true;
	if (nseg != 1) {
		result->error = EFBIG;
		return;
	}
	result->addr = segs[0].ds_addr;
	result->len = segs[0].ds_len;
}

static inline int
mt7925_rx_buf_alloc(struct mt7925_rx_dma *dma, struct mt7925_rx_buf *buf)
{
	struct mt7925_rx_mapping result = { .error = EIO };
	int error;

	if (dma->tag == NULL)
		return (EINVAL);
	if (buf->data != NULL)
		return (EBUSY);
	error = bus_dmamem_alloc(dma->tag, &buf->data,
	    BUS_DMA_NOWAIT | BUS_DMA_ZERO, &buf->map);
	if (error != 0) {
		*buf = (struct mt7925_rx_buf){0};
		return (error);
	}
	error = bus_dmamap_load(dma->tag, buf->map, buf->data, dma->size,
	    mt7925_rx_dma_mapped, &result, BUS_DMA_NOWAIT);
	if (error == 0)
		error = result.error;
	if (error == 0 && result.len != dma->size)
		error = EFBIG;
	if (error != 0) {
		if (result.loaded)
			bus_dmamap_unload(dma->tag, buf->map);
		bus_dmamem_free(dma->tag, buf->data, buf->map);
		*buf = (struct mt7925_rx_buf){0};
		return (error);
	}
	buf->dma = dma;
	buf->addr = result.addr;
	dma->live++;
	return (0);
}

static inline int
mt7925_rx_buf_post(struct mt7925_rx_buf *buf)
{
	if (buf->dma == NULL || buf->device_owned)
		return (EINVAL);
	bus_dmamap_sync(buf->dma->tag, buf->map, BUS_DMASYNC_PREREAD);
	buf->device_owned = true;
	return (0);
}

static inline int
mt7925_rx_buf_complete(struct mt7925_rx_buf *buf)
{
	if (!buf->device_owned)
		return (EINVAL);
	bus_dmamap_sync(buf->dma->tag, buf->map, BUS_DMASYNC_POSTREAD);
	buf->device_owned = false;
	return (0);
}

static inline int
mt7925_rx_buf_free(struct mt7925_rx_buf *buf)
{
	struct mt7925_rx_dma *dma = buf->dma;

	if (buf->device_owned)
		return (EBUSY);
	if (dma == NULL)
		return (0);
	bus_dmamap_unload(dma->tag, buf->map);
	bus_dmamem_free(dma->tag, buf->data, buf->map);
	*buf = (struct mt7925_rx_buf){0};
	dma->live--;
	return (0);
}

static inline int
mt7925_rx_dma_destroy(struct mt7925_rx_dma *dma)
{
	int error;

	if (dma->live != 0)
		return (EBUSY);
	if (dma->tag == NULL)
		return (0);
	error = bus_dma_tag_destroy(dma->tag);
	if (error == 0)
		*dma = (struct mt7925_rx_dma){0};
	return (error);
}

static inline int
mt7925_rx_ring_reclaim(struct mt7925_rx_ring *ring, bool quiesced)
{
	if (!quiesced)
		return (EBUSY);
	for (unsigned int i = 0; i < ring->count; i++)
		if (ring->slots[i].device_owned)
			mt7925_rx_buf_complete(&ring->slots[i]);
	return (0);
}

static inline int
mt7925_rx_ring_destroy(struct mt7925_rx_ring *ring)
{
	int error;

	for (unsigned int i = 0; i < ring->count; i++)
		if (ring->slots[i].device_owned)
			return (EBUSY);
	for (unsigned int i = 0; i < ring->count; i++)
		mt7925_rx_buf_free(&ring->slots[i]);
	error = mt7925_rx_dma_destroy(&ring->dma);
	if (error == 0)
		*ring = (struct mt7925_rx_ring){0};
	return (error);
}

static inline int
mt7925_rx_ring_init(struct mt7925_rx_ring *ring, bus_dma_tag_t parent,
    struct mt7925_rx_buf *slots, unsigned int count, size_t size)
{
	int error;

	if (ring->dma.tag != NULL)
		return (EBUSY);
	if (slots == NULL || count < 2)
		return (EINVAL);
	error = mt7925_rx_dma_init(&ring->dma, parent, size);
	if (error != 0)
		return (error);
	ring->slots = slots;
	for (ring->count = 0; ring->count < count; ring->count++) {
		error = mt7925_rx_buf_alloc(&ring->dma, &slots[ring->count]);
		if (error != 0) {
			mt7925_rx_ring_destroy(ring);
			return (error);
		}
	}
	return (0);
}

static inline int
mt7925_rx_ring_complete(struct mt7925_rx_ring *ring, unsigned int index,
    bool descriptor_done)
{
	if (index >= ring->count)
		return (EINVAL);
	if (!descriptor_done)
		return (EAGAIN);
	return (mt7925_rx_buf_complete(&ring->slots[index]));
}

#endif
