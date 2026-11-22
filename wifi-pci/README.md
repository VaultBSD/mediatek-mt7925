# MT7925 / RZ717 PCIe Wi-Fi on FreeBSD 15.1

This is port work, not an installable Wi-Fi driver yet. The physical card
reports PCI **`14c3:0717`**. Its separate USB Bluetooth function is
**`0e8d:0717`** and uses the driver documented in the [parent README](../README.md).

## Build status

FreeBSD 15.1-RELEASE-p7 contains the imported `mt76` port, including the
exact PCI ID in `sys/contrib/dev/mediatek/mt76/mt7925/pci.c`. Neither
`mt76_core.ko` nor `if_mt7925.ko` is installed in the GENERIC test guest.
Build the core and chipset components independently to expose their
respective compiler errors:

```sh
make -C /usr/src/sys/modules/mt76/core
make -C /usr/src/sys/modules/mt76/mt7925
```

Stage a copy of the source before applying
[`mt7925-init-work.patch`](mt7925-init-work.patch):

```sh
work=$(mktemp -d /var/tmp/mt7925-pci.XXXXXX)
mkdir -p "$work/sys/contrib/dev/mediatek" "$work/obj"
cp -R /usr/src/sys/contrib/dev/mediatek/mt76 "$work/sys/contrib/dev/mediatek/"
patch -d "$work" -p0 -F0 < wifi-pci/mt7925-init-work.patch
export MAKEOBJDIRPREFIX="$work/obj"
mod=/usr/src/sys/modules/mt76/mt7925
dev="$work/sys/contrib/dev/mediatek/mt76/mt7925"
make -C "$mod" DEVDIR="$dev" obj
make -C "$mod" DEVDIR="$dev" -k
```

Run those commands from the MediaTek repository root. The patch uses
the standard `schedule_work()` API for startup work rather than
referencing Linux's internal `system_percpu_wq` symbol. The staged build
no longer reports that symbol as undeclared.

Both builds still fail at `page_pool_alloc_frag()`. Adding only a
declaration or alias is not enough: FreeBSD's current page-pool helpers
do not allocate or recycle buffers, `page_pool_get_dma_addr()` returns
zero, and the SKB recycle hook is a stub. Implement and verify RX DMA
mapping, buffer ownership, and teardown before enabling PCI attach.
Do not load an artifact built by replacing these operations with stubs.

## FreeBSD RX DMA foundation

[`rx_dma.h`](rx_dma.h) allocates one bus-DMA segment per RX buffer,
within the card's 32-bit DMA address limit. It synchronizes before
posting and after completion, and refuses to free a device-owned
buffer or destroy a tag with outstanding maps. Callers must serialize
operations per ring and must observe completion or stop DMA before
reclaiming buffers.

The standalone test uses real FreeBSD `bus_dma` with no hardware
attached and injects one mapping failure to check cleanup:

```sh
make -C wifi-pci/tests
sudo kldload "$PWD/wifi-pci/tests/mt7925_rx_dma_test.ko"
sudo kldunload mt7925_rx_dma_test
sudo dmesg | grep 'mt7925 RX DMA:'
```

Run on a matching FreeBSD test kernel. This helper is **not yet wired
into `mt76`**. Next, use it for the non-offloaded PCIe receive rings and
copy completed data into a regular SKB; LinuxKPI's `napi_build_skb()`
and SKB recycling aren't implemented on this tree. Check ring reset and
partially initialized queues before making the module attachable.

After the build and RX ownership checks pass, the hardware test must
verify probe and firmware startup, scanning, association, two-way
traffic with the approved laptop, detach and restart, and suspend/resume.
Wi-Fi 7 and 160 MHz operation must be measured separately; a successful
legacy association does not demonstrate either feature.
