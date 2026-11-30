/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _MOCK_SYS_PARAM_H_
#define _MOCK_SYS_PARAM_H_
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#define PAGE_SIZE 4096u
#ifndef nitems
#define nitems(x) (sizeof(x) / sizeof((x)[0]))
#endif
#endif
