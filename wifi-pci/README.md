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

After the build and RX ownership checks pass, the hardware test must
verify probe and firmware startup, scanning, association, two-way
traffic with the approved laptop, detach and restart, and suspend/resume.
Wi-Fi 7 and 160 MHz operation must be measured separately; a successful
legacy association does not demonstrate either feature.
