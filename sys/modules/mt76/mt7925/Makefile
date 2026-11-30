# SPDX-License-Identifier: BSD-2-Clause

MT76_DRIVER_NAME=	mt7925

.include "${SYSDIR}/conf/kmod.opts.mk"

.PATH: ${DEVDIR}

MT7925_PCI=		1
MT7925_USB=		0
MT7925_DEBUGFS=		0

SRCS+=	init.c main.c mac.c mcu.c regd.c

.if defined(MT76_PCI) && ${MT76_PCI} > 0 && ${KERN_OPTS:MDEV_PCI} && \
    defined(MT7925_PCI) && ${MT7925_PCI} > 0
SRCS+=	pci.c pci_mac.c pci_mcu.c
.endif

.include <bsd.kmod.mk>
