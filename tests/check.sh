#!/bin/sh
# SPDX-License-Identifier: ISC
set -eu
cd "$(dirname "$0")/.."
mkdir -p .test
compiler=${CC:-clang}
leaks=0
if [ "$(uname -s)" = Linux ]; then
    leaks=1
fi

"$compiler" -std=c11 -Wall -Wextra -Werror -g -O1 -Ibt \
    -fsanitize=address,undefined -fno-omit-frame-pointer \
    -fprofile-instr-generate -fcoverage-mapping \
    bt/mt7925.c tests/test_mt7925.c -o .test/test_mt7925
ASAN_OPTIONS=detect_leaks=$leaks UBSAN_OPTIONS=halt_on_error=1 \
    LLVM_PROFILE_FILE=.test/mt7925.profraw \
    .test/test_mt7925 firmware/BT_RAM_CODE_MT7925_1_1_hdr.bin
llvm-profdata merge -sparse .test/mt7925.profraw -o .test/mt7925.profdata
llvm-cov report .test/test_mt7925 -instr-profile=.test/mt7925.profdata bt/mt7925.c \
    > .test/coverage.txt
cat .test/coverage.txt
awk '/^TOTAL/ {
        found=1; gsub(/%/, "", $10); gsub(/%/, "", $13)
        if ($10 + 0 <= 95 || $13 + 0 <= 95) exit 1
     }
     END { if (!found) exit 1 }' .test/coverage.txt
llvm-cov export .test/test_mt7925 -instr-profile=.test/mt7925.profdata bt/mt7925.c \
    > .test/coverage.json

"$compiler" -std=c11 -Wall -Wextra -Werror -g -O1 -Itests/mock_inc \
    -fsanitize=address,undefined -fno-omit-frame-pointer \
    tests/test_wifi.c -o .test/test_wifi
ASAN_OPTIONS=detect_leaks=$leaks UBSAN_OPTIONS=halt_on_error=1 \
    .test/test_wifi
