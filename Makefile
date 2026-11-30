# SPDX-License-Identifier: BSD-2-Clause
.MAKEFLAGS: SYSDIR=${SYSDIR:U/usr/src/sys}
SUBDIR=	sys/modules/mt76/core sys/modules/mt76/mt7925 bt firmware
.include <bsd.subdir.mk>
