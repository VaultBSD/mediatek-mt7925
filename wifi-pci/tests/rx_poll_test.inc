/* SPDX-License-Identifier: BSD-2-Clause */
/* Included only in the attach-disabled staging build. */
#include <sys/sysctl.h>
#include "mt792x.h"

struct mt7925_poll_test {
	struct mt76_dev dev;
	unsigned int delivered;
	unsigned int len;
	u32 info;
	u8 bytes[8];
};

struct mt7925_stop_test {
	struct mt792x_dev dev;
	u32 cfg;
	bool scheduler_touched;
};

static u32
mt7925_stop_test_read(struct mt76_dev *dev, u32 reg)
{
	struct mt7925_stop_test *test =
	    container_of(dev, struct mt7925_stop_test, dev.mt76);

	return reg == MT_WFDMA0_GLO_CFG ? test->cfg : 0;
}

static u32
mt7925_stop_test_rmw(struct mt76_dev *dev, u32 reg, u32 mask, u32 val)
{
	struct mt7925_stop_test *test =
	    container_of(dev, struct mt7925_stop_test, dev.mt76);

	if (reg == MT_WFDMA0_GLO_CFG)
		return test->cfg = (test->cfg & ~mask) | val;
	test->scheduler_touched = true;
	return val;
}

static int
mt7925_stop_test_run(void)
{
	static const struct mt76_bus_ops ops = {
		.rr = mt7925_stop_test_read, .rmw = mt7925_stop_test_rmw,
	};
	const u32 enable = MT_WFDMA0_GLO_CFG_TX_DMA_EN | MT_WFDMA0_GLO_CFG_RX_DMA_EN;
	const u32 busy = MT_WFDMA0_GLO_CFG_TX_DMA_BUSY | MT_WFDMA0_GLO_CFG_RX_DMA_BUSY;
	struct mt7925_stop_test *test;
	bool passed;

	test = kzalloc(sizeof(*test), GFP_KERNEL);
	if (!test)
		return ENOMEM;
	test->dev.mt76.bus = &ops;
	test->dev.mt76.rev = 0x7925 << 16;
	test->cfg = enable | busy;
	/* No queues are initialized: a stuck engine must abort before cleanup. */
	passed = mt792x_wpdma_reset(&test->dev, true) == -ETIMEDOUT &&
	    test->cfg == busy && !test->scheduler_touched;
	test->cfg = enable;
	passed = passed && mt792x_dma_disable(&test->dev, false) == 0 &&
	    test->cfg == 0 && test->scheduler_touched;
	kfree(test);
	if (!passed)
		return EIO;
	printf("MT7925 DMA stop: PASS: busy timeout aborts reset; idle engine disables\n");
	return 0;
}

static void
mt7925_poll_test_rx(struct mt76_dev *dev, enum mt76_rxq_id qid,
    struct sk_buff *skb, u32 *info)
{
	struct mt7925_poll_test *test = container_of(dev, struct mt7925_poll_test, dev);

	test->len = skb->len;
	test->info = *info;
	memcpy(test->bytes, skb->data, min_t(size_t, skb->len, sizeof(test->bytes)));
	if (qid == MT_RXQ_MAIN)
		test->delivered++;
	dev_kfree_skb(skb);
}

static void
mt7925_poll_test_complete(struct mt76_queue *q, unsigned int idx,
    const char *data, unsigned int len, u32 flags, u32 info)
{
	if (data != NULL)
		memcpy((u8 *)q->native_rx->slots[idx].data + q->buf_offset, data, len);
	q->desc[idx].info = cpu_to_le32(info);
	q->desc[idx].ctrl = cpu_to_le32(FIELD_PREP(MT_DMA_CTL_SD_LEN0, len) |
	    MT_DMA_CTL_DMA_DONE | flags);
}

static int
mt7925_poll_test_run(SYSCTL_HANDLER_ARGS)
{
	static const struct mt76_driver_ops ops = { .rx_skb = mt7925_poll_test_rx };
	struct mt7925_rx_buf slots[4] = {};
	struct mt7925_rx_ring ring = {};
	struct mt76_queue_entry entries[4] = {};
	struct mt76_desc desc[4] = {};
	struct mt76_queue_regs regs = {};
	struct mt7925_poll_test *test;
	struct mt76_queue *q;
	int error, trigger = 0;

#define RX_CHECK(expr) do {							\
	if (!(expr)) {								\
		printf("MT7925 integrated RX: failed at line %d\n", __LINE__);	\
		error = EIO;							\
		goto done;							\
	}									\
} while (0)
	error = sysctl_handle_int(oidp, &trigger, 0, req);
	if (error || req->newptr == NULL)
		return error;
	if (trigger != 1)
		return EINVAL;
	error = mt7925_stop_test_run();
	if (error)
		return error;
	test = kzalloc(sizeof(*test), GFP_KERNEL);
	if (!test)
		return ENOMEM;
	test->dev.drv = &ops;
	q = &test->dev.q_rx[MT_RXQ_MAIN];
	spin_lock_init(&q->lock);
	q->native_rx = &ring;
	q->buf_size = MT_RX_BUF_SIZE;
	q->buf_offset = 4;
	q->entry = entries;
	q->desc = desc;
	q->regs = &regs;
	q->ndesc = nitems(slots);
	error = mt7925_rx_ring_init(&ring, NULL, slots, nitems(slots), q->buf_size);
	if (error)
		goto done;

	RX_CHECK(mt76_dma_rx_fill(&test->dev, q, false) == 3);
	RX_CHECK(regs.cpu_idx == 3 && le32_to_cpu(desc[0].buf0) == slots[0].addr + 4);
	RX_CHECK(mt76_dma_rx_process(&test->dev, q, 1) == 0);
	RX_CHECK(q->tail == 0 && slots[0].device_owned && test->delivered == 0);

	mt7925_poll_test_complete(q, 0, "ab", 2, 0, 0);
	mt7925_poll_test_complete(q, 1, "cd", 2, MT_DMA_CTL_LAST_SEC0, 0x1234);
	RX_CHECK(mt76_dma_rx_process(&test->dev, q, 1) == 1);
	RX_CHECK(q->rx_head && q->tail == 1 && test->delivered == 0);
	RX_CHECK(mt76_dma_rx_process(&test->dev, q, 1) == 1);
	RX_CHECK(!q->rx_head && q->tail == 2 && regs.cpu_idx == 1);
	RX_CHECK(test->delivered == 1 && test->len == 4 && test->info == 0x1234);
	RX_CHECK(memcmp(test->bytes, "abcd", 4) == 0);

	mt7925_poll_test_complete(q, 2, NULL, q->buf_size + 1, 0, 0);
	mt7925_poll_test_complete(q, 3, "bad", 3, MT_DMA_CTL_LAST_SEC0, 0);
	RX_CHECK(mt76_dma_rx_process(&test->dev, q, 2) == 2);
	RX_CHECK(q->tail == 0 && !q->rx_discard && test->delivered == 1);
	mt7925_poll_test_complete(q, 0, "ok", 2, MT_DMA_CTL_LAST_SEC0, 0);
	RX_CHECK(mt76_dma_rx_process(&test->dev, q, 1) == 1);
	RX_CHECK(test->delivered == 2 && test->len == 2 && !memcmp(test->bytes, "ok", 2));

	mt7925_poll_test_complete(q, 1, "partial", 7, 0, 0);
	RX_CHECK(mt76_dma_rx_process(&test->dev, q, 1) == 1 && q->rx_head);
	/* No hardware can access the RAM-backed registers or descriptors. */
	mt76_dma_rx_reset(&test->dev, MT_RXQ_MAIN);
	RX_CHECK(!q->rx_head && q->tail == 0 && q->queued == 3);
	RX_CHECK(regs.dma_idx == 0 && regs.cpu_idx == 3 && !slots[3].device_owned);
	mt7925_poll_test_complete(q, 0, "new", 3, MT_DMA_CTL_LAST_SEC0, 0);
	RX_CHECK(mt76_dma_rx_process(&test->dev, q, 1) == 1);
	RX_CHECK(test->delivered == 3 && test->len == 3 && !memcmp(test->bytes, "new", 3));
done:
	mt76_dma_rx_cleanup(&test->dev, q);
	if (mt7925_rx_ring_destroy(&ring))
		error = EIO;
	spin_lock_destroy(&q->lock);
	kfree(test);
	if (error)
		return error;
	printf("MT7925 integrated RX: PASS: DONE, split payload, oversized chain, wrap, reset and reuse\n");
	return 0;
#undef RX_CHECK
}

SYSCTL_PROC(_debug, OID_AUTO, mt7925_rx_poll_test, CTLTYPE_INT | CTLFLAG_RW |
    CTLFLAG_MPSAFE, NULL, 0, mt7925_poll_test_run, "I",
    "Run the attach-disabled MT7925 RX integration test");
