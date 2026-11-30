#!/bin/sh
# SPDX-License-Identifier: ISC
# Run on FreeBSD with the matching kernel source tree installed.
set -eu
cd "$(dirname "$0")/.."
sysdir=${SYSDIR:-/usr/src/sys}
mkdir -p .test
make -C bt SYSDIR="$sysdir" device_if.h bus_if.h usb_if.h opt_usb.h
headers=$(make -C bt SYSDIR="$sysdir" -V .OBJDIR)
${CC:-cc} -D_KERNEL -DKLD_MODULE -ffreestanding -O1 -g \
    -I"$headers" -I"$sysdir" -I"$sysdir/contrib/ck/include" -Ibt \
    -Wall -Wextra -Werror -Wno-unused-parameter -Wno-ignored-qualifiers \
    -Wno-missing-field-initializers \
    -ffunction-sections -fdata-sections -Wl,--gc-sections \
    -fsanitize=address,undefined -fno-omit-frame-pointer \
    -fprofile-instr-generate -fcoverage-mapping \
    tests/test_adapter.c -o .test/test_adapter
ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1 \
    LLVM_PROFILE_FILE=.test/adapter.profraw .test/test_adapter
llvm-profdata merge -sparse .test/adapter.profraw -o .test/adapter.profdata
llvm-cov report .test/test_adapter -instr-profile=.test/adapter.profdata bt/ng_ubt_mtk.c \
    > .test/adapter-coverage.txt
cat .test/adapter-coverage.txt
awk '/^TOTAL/ {
        found=1; gsub(/%/, "", $10); gsub(/%/, "", $13)
        if ($10 + 0 <= 95 || $13 + 0 <= 95) exit 1
     }
     END { if (!found) exit 1 }' .test/adapter-coverage.txt
