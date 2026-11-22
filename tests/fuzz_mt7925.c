/* SPDX-License-Identifier: ISC */
#include "mt7925.h"
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    (void)mt7925_validate(data, size);
    return 0;
}
