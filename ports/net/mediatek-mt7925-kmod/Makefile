PORTNAME=	mediatek-mt7925-kmod
DISTVERSIONPREFIX=	v
DISTVERSION=	0.1.1
CATEGORIES=	net comms

MAINTAINER=	skynet.vasyl@gmail.com
COMMENT=	Out-of-tree Wi-Fi and Bluetooth drivers and firmware for MT7925
WWW=		https://github.com/VaultBSD/mediatek-mt7925

LICENSE=		BSD2CLAUSE ISC MEDIATEK
LICENSE_COMB=		multi
LICENSE_NAME_MEDIATEK=	MediaTek Firmware License
LICENSE_FILE_MEDIATEK=	${WRKSRC}/firmware/LICENCE.mediatek
LICENSE_PERMS_MEDIATEK=	dist-mirror no-dist-sell pkg-mirror no-pkg-sell auto-accept

USES=		kmod
USE_GITHUB=	yes
GH_ACCOUNT=	VaultBSD
GH_PROJECT=	mediatek-mt7925

MAKE_ARGS=	SYSDIR=${SRC_BASE}/sys

SUB_FILES=	pkg-message
SUB_LIST+=	KMODDIR=${KMODDIR}

FWDIR=		${KMODDIR:H}/firmware/mediatek/mt7925

PLIST_FILES=	${KMODDIR}/mt76_core.ko \
		${KMODDIR}/if_mt7925.ko \
		${KMODDIR}/ng_ubt_mtk.ko \
		${KMODDIR}/mt7925_bt_fw.ko \
		${FWDIR}/WIFI_MT7925_PATCH_MCU_1_1_hdr.bin \
		${FWDIR}/WIFI_RAM_CODE_MT7925_1_1.bin \
		"@dir ${FWDIR}" \
		"@dir ${KMODDIR:H}/firmware/mediatek"

do-install:
	${MKDIR} ${STAGEDIR}${KMODDIR} ${STAGEDIR}${FWDIR}
	${INSTALL_KLD} ${WRKSRC}/sys/modules/mt76/core/mt76_core.ko \
		${STAGEDIR}${KMODDIR}/mt76_core.ko
	${INSTALL_KLD} ${WRKSRC}/sys/modules/mt76/mt7925/if_mt7925.ko \
		${STAGEDIR}${KMODDIR}/if_mt7925.ko
	${INSTALL_KLD} ${WRKSRC}/bt/ng_ubt_mtk.ko \
		${STAGEDIR}${KMODDIR}/ng_ubt_mtk.ko
	${INSTALL_KLD} ${WRKSRC}/firmware/mt7925_bt_fw.ko \
		${STAGEDIR}${KMODDIR}/mt7925_bt_fw.ko
	${INSTALL_DATA} ${WRKSRC}/firmware/WIFI_MT7925_PATCH_MCU_1_1_hdr.bin \
		${STAGEDIR}${FWDIR}/WIFI_MT7925_PATCH_MCU_1_1_hdr.bin
	${INSTALL_DATA} ${WRKSRC}/firmware/WIFI_RAM_CODE_MT7925_1_1.bin \
		${STAGEDIR}${FWDIR}/WIFI_RAM_CODE_MT7925_1_1.bin

.include <bsd.port.mk>
