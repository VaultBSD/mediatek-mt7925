# Issue Tracker — `mediatek-mt7925` (FreeBSD 15.x)

Every functional, lifecycle, memory-safety, and hardware validation issue discovered while developing and testing the out-of-tree `mt76_core`, `if_mt7925`, `ng_ubt_mtk`, and `mt7925_bt_fw` FreeBSD kernel modules is tracked here until verified fixed across `GENERIC`, `GENERIC-KASAN`, and `GENERIC-KMSAN`.

## Wi-Fi (`mt76_core.ko` + `if_mt7925.ko`)

| ID | Summary | Root Cause & Impact | Status | Verification |
| :--- | :--- | :--- | :--- | :--- |
| `WIFI-01` | Stock `mt76` fails to compile (`page_pool_alloc_frag`) and exhausts 32-bit bounce pages on RX / MCU rings | FreeBSD 15.1 LinuxKPI lacks `page_pool_alloc_frag` and maps `DMA_TO_DEVICE` pre-sync backwards (`BUS_DMASYNC_PREREAD`); MCU `FWDL`/`WM` and RX require 32-bit native `bus_dma` staging rings | Fixed (source) | Native 32-bit `bus_dma` rings for RX + `MT_MCUQ_FWDL` + `MT_MCUQ_WM`; pending build & HW test |
| `WIFI-02` | `dmam_alloc_coherent` handle bug, devres uninit order UAF, and backwards TXWI `DMA_TO_DEVICE` sync on >4 GiB RAM | `dma.c:829` uses `dmam_alloc_coherent` (stock 15.1 stores pointer instead of value and frees after PCI DMA uninit) and `dma.c` `DMA_TO_DEVICE` syncs use `BUS_DMASYNC_PREREAD` backwards | Fixed (source) | Explicit `dma_alloc_coherent`/`dma_free_coherent` + `BUS_DMASYNC_PREWRITE` sync; pending HW test |
| `WIFI-03` | `tasklet_disable()` hangs forever on detach / reset in FreeBSD 15.1 LinuxKPI | `mt7925/pci.c:58` calls `tasklet_disable` (unimplemented `tasklet_unlock_wait` hang); must quiesce IRQs and call `tasklet_kill` | Fixed (source) | Replaced with IRQ mask quiesce + `tasklet_kill`; pending HW test |
| `WIFI-04` | `init_work` deadlock, init-retry NAPI/DMA race, probe error leak, and reconnect TX station lifetime UAF | `schedule_work` vs `system_percpu_wq`, missing DMA/NAPI pause in `mt792x_init_reset`, incomplete unwind in `mt7925_pci_probe`, missing `sta->vif`/`mlink` and `wake_work` teardown guards | Fixed (source) | `schedule_work`, `mt7925e_init_reset` DMA/NAPI pause, clean probe unwind, `mt792x_tx`/PM/WCID guards; pending HW test |
| `WIFI-05` | MCU bounds, TX power batching trailing count, unsolicited `skb_linearize` leak, sched-scan clamps, and 6 GHz chan/freq bug | Unchecked TLV lengths, broken `n_chan % batch_len` for exact multiples of 3, `skb` leak on `skb_linearize` failure, missing sched-scan count clamps, stock 15.1 `linux_80211.c` returns 0 for 6 GHz channels | Fixed (source) | Bounded TLV readers, fixed power batching, `skb` leak fix, sched-scan clamps, and `mt76_{channel,frequency}` 2.4/5/6 GHz helpers; pending unit & HW tests |
| `WIFI-06` | PCIe probe disabled (`ENXIO`), PM suspend/resume disabled, and noisy lab `printf` logging | Lab gating in `mt7925_bsd_probe` and disabled `device_suspend`/`device_resume` methods | Fixed (source) | Production PCI probe (`14c3:0717`, `14c3:7925`), FreeBSD D3/D0 PM hooks, quiet logging; pending HW test |
| `WIFI-07` | High-load Wi-Fi stress, suspend/resume, reconnect cycles, and sanitizer (`KASAN`/`KMSAN`) qualification | End-to-end validation needed under sustained multi-stream load and kernel sanitizers | Open | Planned on `GENERIC`, `KASAN`, `KMSAN` |

## Bluetooth (`ng_ubt_mtk.ko` + `mt7925_bt_fw.ko`)

| ID | Summary | Root Cause & Impact | Status | Verification |
| :--- | :--- | :--- | :--- | :--- |
| `BT-01` | Audit `ng_ubt_mtk` detach/reattach lifecycle, warm firmware re-load, and USB hot-swap | Inherited `ubt_detach` directly without `mt7925_power_off`; missing radio power-off rollback on failed attach or detach | Fixed (source) | Added symmetric `mtk_detach` + attach-failure power-off rollback; pending HW hot-swap/unload test |
| `BT-02` | Verify `net.bluetooth.usb_isoc_enable` behavior (`0` vs `1`) under detach/unload | Stock `ng_ubt` ISOC handling may affect teardown or SCO stability; must test and document/guard cleanly | Open | Planned on `GENERIC`, `KASAN`, `KMSAN` |
| `BT-03` | High-load Bluetooth L2CAP stress, pairing/auth, warm reset, USB suspend/resume, and Wi-Fi+BT coexistence | Must pass sustained multi-MiB SHA-256 verified L2CAP transfers, rapid lifecycle stress, and concurrent Wi-Fi+BT traffic on `GENERIC`, `KASAN`, `KMSAN` | Open | Planned against `flowx13` peer |
