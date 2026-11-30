# SPDX-License-Identifier: BSD-2-Clause

MT76_DRIVER_NAME=	mt76_core

.include "${SYSDIR}/conf/kmod.opts.mk"

KMOD=	${MT76_DRIVER_NAME}

.PATH: ${COMMONDIR}

SRCS+=	mac80211.c mmio.c util.c dma.c eeprom.c tx.c agg-rx.c mcu.c
SRCS+=	channel.c scan.c wed.c

.if defined(MT76_PCI) && ${MT76_PCI} > 0 && ${KERN_OPTS:MDEV_PCI}
SRCS+=	pci.c
.endif

SRCS+=	mt76_connac_mac.c mt76_connac_mcu.c mt76_connac3_mac.c
SRCS+=	mt792x_core.c mt792x_mac.c mt792x_dma.c

EXPORT_SYMS=	YES

.include <bsd.kmod.mk>
