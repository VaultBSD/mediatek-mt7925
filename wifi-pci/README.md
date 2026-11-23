# MT7925 / RZ717 PCIe Wi-Fi on FreeBSD 15.1

This is port work, not an installable Wi-Fi driver yet. The physical card
reports PCI **`14c3:0717`**. Its separate USB Bluetooth function is
**`0e8d:0717`** and uses the driver documented in the [parent README](../README.md).

## Build status

On FreeBSD 15.1-RELEASE-p7 with matching source in `/usr/src`, run
this from the MediaTek repository root:

```sh
sh wifi-pci/build-stage.sh
```

The script stages a copy without editing `/usr/src` and prints the
paths and hashes of `mt76_core.ko` and `if_mt7925.ko`. Both modules
compiled, loaded together, and unloaded on GENERIC with no PCI
device passed through. The chipset build includes `pci.c`, but
its staged native probe returns `ENXIO` before enabling the device.
Do not install these modules for normal use.

For an isolated VFIO guest only, `MT7925_ATTACH_TEST=1 sh
wifi-pci/build-stage.sh` enables the probe for `14c3:0717` without
changing the default build. The first hardware run attached and
loaded both Wi-Fi firmware images from `/boot/firmware/mediatek/mt7925/`.
The firmware later timed out on band configuration and scanning, so
association did not succeed. Detach returned `ETIMEDOUT` and kept
resources attached; do not force detach or unbind VFIO after this error.

For MCU diagnostics, also set `MT7925_MCU_TRACE=1`. The lab
trace records `BAND_CONFIG` and `SCAN_REQ` submission and response,
including software and hardware ring indices, DMA DONE, and IRQ
state. For each `SCAN_REQ`, it also records up to 256 receive-side
events: IRQ status and mask, descriptor delivery or discard, packet
dispatch, MCU response queue or unsolicited event, and scan-work
completion. It does not log packet payloads and is off in ordinary
and attach-only builds.
The traced hardware retest reproduced a scan timeout after TX DMA
completion and passed checked detach with the duplicate TX worker
park removed. A command reply alone does not prove scanning worked:
the scan cache was empty on that run. A later RX-traced run received
both replies and scan-done events, found eight networks, and associated.
It did not reproduce the timeout and panicked during station removal.

After booting a lab build with the physical endpoint attached, run
`sh wifi-pci/tests/sta-lifecycle.sh /path/to/wpa_supplicant.conf` in
the FreeBSD guest as root. The test checks WPA completion, explicit
disconnect and reconnect, and checked detach. It does not run DHCP
or send an IP workload.

## FreeBSD RX DMA foundation

[`rx_dma.h`](rx_dma.h) allocates one bus-DMA segment per RX buffer,
within the card's 32-bit DMA address limit. It synchronizes before
posting and after completion, and refuses to free a device-owned
buffer or destroy a tag with outstanding maps. Callers must serialize
operations per ring and must observe completion or stop DMA before
reclaiming buffers.

The standalone test uses real FreeBSD `bus_dma` and simulated
completion/reset. It injects failures on the first and third mappings
to check partial allocation cleanup:

```sh
make -C wifi-pci/tests
sudo kldload "$PWD/wifi-pci/tests/mt7925_rx_dma_test.ko"
sudo kldunload mt7925_rx_dma_test
sudo dmesg | grep -E 'mt7925 RX (DMA|ring):'
```

The [staged integration](mt7925-rx-stage.patch) uses this helper
for the non-offloaded MT7925 PCIe RX rings, copies completed payloads
into regular SKBs, and moves reset reclaim/refill before DMA restart.

On a matching FreeBSD test guest, load the two staged modules in order
and explicitly run the integrated test from the directory containing them:

```sh
sudo kldload "$PWD/mt76_core.ko"
sudo kldload "$PWD/if_mt7925.ko"
sudo sysctl debug.mt7925_rx_poll_test=1
sudo sysctl debug.mt7925_dma_lifecycle_test=1
dmesg | grep -E 'MT7925 (integrated RX|DMA stop|lifecycle):'
sudo kldunload if_mt7925
sudo kldunload mt76_core
```

The test drives the actual `mt76` RX processing and ring reset functions
with RAM-backed descriptors and registers. It also checks the WFDMA
stop path with simulated idle and stuck-busy registers. It does not
run the NAPI scheduler or prove that a real PCI device stops DMA.

The lifecycle test injects a stuck DMA engine after software has
paused. Runtime reset keeps traffic paused and rejects low-power
DMA restart. Native FreeBSD detach returns `ETIMEDOUT` before calling
LinuxKPI teardown, including on retry. The native success path also
disables bus mastering and waits for PCIe pending transactions before
teardown.

Probe performs fallible setup with PCI bus mastering disabled and
releases allocated descriptor rings before freeing driver state on an
early error. Once DMA is enabled, a later firmware or registration
failure leaves the device offline and retains DMA resources until
checked detach. The fixture exercises this failure handler with idle
and stuck DMA after software is paused. It does not exercise native
attach, real PCIe drain, or successful detach. Probe remains disabled
by default.

After the build and RX ownership checks pass, the hardware test must
verify probe and firmware startup, scanning, association, two-way
traffic with the approved laptop, detach and restart, and suspend/resume.
Wi-Fi 7 and 160 MHz operation must be measured separately; a successful
legacy association does not demonstrate either feature.
