/* SPDX-License-Identifier: BSD-2-Clause */
/* Included only in the attach-disabled staging build. */
#include <sys/sysctl.h>

struct mt7925_lifecycle_test {
	struct mt792x_dev dev;
	struct pci_dev pci;
	u32 cfg;
	unsigned int accesses;
};

static int
mt7925_tx_without_station_test(struct mt792x_dev *dev)
{
	struct ieee80211_hw hw = { .priv = &dev->mphy };
	struct ieee80211_tx_control control = {};
	struct ieee80211_vif *vif;
	struct mt792x_sta *sta;
	int error = ENOMEM;

	control.sta = kzalloc(sizeof(*control.sta) + sizeof(*sta), GFP_KERNEL);
	vif = kzalloc(sizeof(*vif) + sizeof(struct mt792x_vif), GFP_KERNEL);
	if (!control.sta || !vif)
		goto done;
	sta = (void *)control.sta->drv_priv;
	dev->mphy.dev = &dev->mt76;
	for (int i = 0; i < 2; i++) {
		struct sk_buff *skb = alloc_skb(0, GFP_KERNEL);
		bool consumed;

		if (!skb)
			goto done;
		/* Test both a missing vif and a vif with no live station link. */
		if (i == 1)
			sta->vif = (void *)vif->drv_priv;
		skb_get(skb);
		mt792x_tx(&hw, &control, skb);
		consumed = refcount_read(&skb->refcnt) == 1;
		kfree_skb(skb);
		if (!consumed) {
			error = EIO;
			goto done;
		}
	}
	error = 0;
	printf("MT7925 lifecycle: PASS: TX without a driver station returns the frame as failed\n");
done:
	kfree(vif);
	kfree(control.sta);
	return error;
}

static u32
mt7925_lifecycle_read(struct mt76_dev *mdev, u32 reg)
{
	struct mt7925_lifecycle_test *test =
	    container_of(mdev, struct mt7925_lifecycle_test, dev.mt76);

	test->accesses++;
	return reg == MT_WFDMA0_GLO_CFG ? test->cfg : 0;
}

static u32
mt7925_lifecycle_rmw(struct mt76_dev *mdev, u32 reg, u32 mask, u32 val)
{
	struct mt7925_lifecycle_test *test =
	    container_of(mdev, struct mt7925_lifecycle_test, dev.mt76);

	test->accesses++;
	if (reg == MT_WFDMA0_GLO_CFG)
		return test->cfg = (test->cfg & ~mask) | val;
	return val;
}

static void
mt7925_lifecycle_write(struct mt76_dev *mdev, u32 reg, u32 val)
{
	mt7925_lifecycle_rmw(mdev, reg, ~0U, val);
}

static int
mt7925_lifecycle_test_run(SYSCTL_HANDLER_ARGS)
{
	static const struct mt76_bus_ops ops = {
		.rr = mt7925_lifecycle_read, .rmw = mt7925_lifecycle_rmw,
		.wr = mt7925_lifecycle_write,
	};
	const u32 busy = MT_WFDMA0_GLO_CFG_RX_DMA_BUSY;
	const u32 enabled = MT_WFDMA0_GLO_CFG_TX_DMA_EN | MT_WFDMA0_GLO_CFG_RX_DMA_EN;
	struct mt7925_lifecycle_test *test;
	struct mt76_dev *mdev;
	int error, trigger = 0;

	error = sysctl_handle_int(oidp, &trigger, 0, req);
	if (error || req->newptr == NULL)
		return error;
	if (trigger != 1)
		return EINVAL;
	test = kzalloc(sizeof(*test), GFP_KERNEL);
	if (!test)
		return ENOMEM;
	mdev = &test->dev.mt76;
	mdev->bus = &ops;
	mutex_init(&mdev->mutex);
	pci_set_drvdata(&test->pci, mdev);

	error = mt7925_tx_without_station_test(&test->dev);
	if (error)
		goto done;

	/* Model the state after draining the worker, IRQ and NAPI. There is
	 * no PCI device or queue infrastructure to restart or release. */
	test->dev.dma_paused = true;
	set_bit(MT76_RESET, &mdev->phy.state);
	set_bit(MT76_MCU_RESET, &mdev->phy.state);
	error = EIO;
	test->cfg = enabled;
	if (mt7925e_abort_init(&test->dev) != 0 || test->cfg != 0 ||
	    !test->dev.hw_full_reset || !test->dev.dma_paused ||
	    pci_get_drvdata(&test->pci) != mdev)
		goto done;
	test->cfg = busy | enabled;
	if (mt7925e_abort_init(&test->dev) != -ETIMEDOUT || test->cfg != busy ||
	    !test->dev.hw_full_reset || !test->dev.dma_paused ||
	    pci_get_drvdata(&test->pci) != mdev)
		goto done;
	printf("MT7925 lifecycle: PASS: late init failure holds resources with idle and stuck DMA\n");

	test->cfg = busy | enabled;
	if (mt7925e_mac_reset(&test->dev) != -ETIMEDOUT ||
	    test->cfg != busy || !test->dev.dma_paused ||
	    !test_bit(MT76_RESET, &mdev->phy.state) ||
	    !test_bit(MT76_MCU_RESET, &mdev->phy.state) || !test->accesses)
		goto done;
	test->accesses = 0;
	if (mt792x_wpdma_reinit_cond(&test->dev) != -EBUSY || test->accesses)
		goto done;
	printf("MT7925 lifecycle: PASS: runtime reset timeout leaves traffic paused\n");

	set_bit(MT76_REMOVED, &mdev->phy.state);
	test->accesses = 0;
	if (mt7925_bsd_detach_pci(&test->pci) != ETIMEDOUT ||
	    test->cfg != busy || !test->dev.dma_paused ||
	    pci_get_drvdata(&test->pci) != mdev || !test->accesses)
		goto done;
	if (mt7925_bsd_detach_pci(&test->pci) != ETIMEDOUT)
		goto done;
	printf("MT7925 lifecycle: PASS: detach and retry veto LinuxKPI teardown on DMA timeout\n");
	error = 0;
done:
	mutex_destroy(&mdev->mutex);
	kfree(test);
	return error;
}

SYSCTL_PROC(_debug, OID_AUTO, mt7925_dma_lifecycle_test, CTLTYPE_INT |
    CTLFLAG_RW | CTLFLAG_MPSAFE, NULL, 0, mt7925_lifecycle_test_run, "I",
    "Run the attach-disabled MT7925 reset and detach timeout test");
