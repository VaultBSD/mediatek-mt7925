#!/bin/sh
# SPDX-License-Identifier: ISC
set -eu
cd "$(dirname "$0")/.."
mkdir -p .test
compiler=${CC:-clang}
"$compiler" -std=c11 -Wall -Wextra -Werror -g -O1 -I. \
    -fsanitize=address,undefined -fno-omit-frame-pointer \
    -fprofile-instr-generate -fcoverage-mapping \
    mt7925.c tests/test_mt7925.c -o .test/test_mt7925
ASAN_OPTIONS=detect_leaks=1 LLVM_PROFILE_FILE=.test/mt7925.profraw \
    .test/test_mt7925 firmware/BT_RAM_CODE_MT7925_1_1_hdr.bin
llvm-profdata merge -sparse .test/mt7925.profraw -o .test/mt7925.profdata
llvm-cov report .test/test_mt7925 -instr-profile=.test/mt7925.profdata mt7925.c
llvm-cov export .test/test_mt7925 -instr-profile=.test/mt7925.profdata mt7925.c \
    > .test/coverage.json
python3 -c 'import json; d=json.load(open(".test/coverage.json"))["data"][0]["totals"]; assert d["lines"]["percent"] > 95, d; assert d["branches"]["percent"] > 95, d'
