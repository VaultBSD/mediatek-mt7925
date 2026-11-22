/* SPDX-License-Identifier: BSD-2-Clause */
/* Included only in the attach-disabled staging build. */
#include <sys/sysctl.h>

struct mt7925_lifecycle_test {
	struct mt792x_dev dev;
	struct pci_dev pci;
	u32 cfg;
	unsigned int accesses;
};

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
