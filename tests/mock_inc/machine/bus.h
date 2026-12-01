/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _MOCK_MACHINE_BUS_H_
#define _MOCK_MACHINE_BUS_H_
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef uint64_t bus_addr_t;
typedef size_t bus_size_t;
typedef struct { bus_addr_t ds_addr; bus_size_t ds_len; } bus_dma_segment_t;
typedef void *bus_dma_tag_t;
typedef void *bus_dmamap_t;
typedef void bus_dmamap_callback_t(void *, bus_dma_segment_t *, int, int);

#define BUS_SPACE_MAXADDR_32BIT 0xffffffffULL
#define BUS_SPACE_MAXADDR       0xffffffffffffffffULL
#define BUS_DMA_ALLOCNOW        0x0001
#define BUS_DMA_NOWAIT          0x0002
#define BUS_DMA_ZERO            0x0004
#define BUS_DMASYNC_PREREAD     1
#define BUS_DMASYNC_POSTREAD    2
#define BUS_DMASYNC_PREWRITE    4
#define BUS_DMASYNC_POSTWRITE   8

int mock_bus_dma_tag_create(bus_dma_tag_t, bus_size_t, bus_size_t, bus_addr_t,
    bus_addr_t, void *, void *, bus_size_t, int, bus_size_t, int,
    void *, void *, bus_dma_tag_t *);
int mock_bus_dma_tag_destroy(bus_dma_tag_t);
int mock_bus_dmamem_alloc(bus_dma_tag_t, void **, int, bus_dmamap_t *);
void mock_bus_dmamem_free(bus_dma_tag_t, void *, bus_dmamap_t);
int mock_bus_dmamap_load(bus_dma_tag_t, bus_dmamap_t, void *, bus_size_t,
    bus_dmamap_callback_t *, void *, int);
void mock_bus_dmamap_unload(bus_dma_tag_t, bus_dmamap_t);
void mock_bus_dmamap_sync(bus_dma_tag_t, bus_dmamap_t, int);

#define bus_dma_tag_create  mock_bus_dma_tag_create
#define bus_dma_tag_destroy mock_bus_dma_tag_destroy
#define bus_dmamem_alloc    mock_bus_dmamem_alloc
#define bus_dmamem_free     mock_bus_dmamem_free
#define bus_dmamap_load     mock_bus_dmamap_load
#define bus_dmamap_unload   mock_bus_dmamap_unload
#define bus_dmamap_sync     mock_bus_dmamap_sync
#endif
