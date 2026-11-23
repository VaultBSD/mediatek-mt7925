#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
set -eu

here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
src=${SRCTOP:-/usr/src}
work=$(mktemp -d /var/tmp/mt7925-stage.XXXXXX)
echo "Stage: $work"
mkdir -p "$work/sys/contrib/dev/mediatek" "$work/obj"
cp -R "$src/sys/contrib/dev/mediatek/mt76" "$work/sys/contrib/dev/mediatek/"
patch -d "$work" -p0 -F0 < "$here/mt7925-init-work.patch"
patch -d "$work" -p1 -F0 < "$here/mt7925-rx-stage.patch"
if [ "${MT7925_ATTACH_TEST:-0}" = 1 ]; then
	echo "Lab build: enabling probe for PCI 14c3:0717 only"
	patch -d "$work" -p0 -F0 < "$here/mt7925-lab-probe.patch"
	if [ "${MT7925_MCU_TRACE:-0}" = 1 ]; then
		patch -d "$work" -p1 -F0 < "$here/mt7925-mcu-trace.patch"
		patch -d "$work" -p1 -F0 < "$here/mt7925-rx-event-trace.patch"
	fi
fi
common="$work/sys/contrib/dev/mediatek/mt76"
cp "$here/rx_dma.h" "$common/"
cp "$here/tests/rx_poll_test.inc" "$common/"
cp "$here/tests/dma_lifecycle_test.inc" "$common/mt7925/"
export MAKEOBJDIRPREFIX="$work/obj"

for target in core mt7925; do
	mod="$src/sys/modules/mt76/$target"
	make -C "$mod" COMMONDIR="$common" DEVDIR="$common/$target" obj
	make -C "$mod" COMMONDIR="$common" DEVDIR="$common/$target" -V SRCS
	make -C "$mod" COMMONDIR="$common" DEVDIR="$common/$target" -j4
done
find "$MAKEOBJDIRPREFIX" -name '*.ko' -exec sha256 {} +
