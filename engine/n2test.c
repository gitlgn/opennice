/* SPDX-License-Identifier: GPL-3.0-or-later
 * opeNice2 - test build of the C port (64-bit DLL for tools/ctest.py).
 * Pages of the 32-bit engine address space are mapped on first use through a
 * callback that the test sets; it hands out 4 KiB buffers it owns.
 */
#include "n2mem.h"

uint8_t *n2_page[1u << 20];
typedef uint8_t *(*n2_miss_fn)(uint32_t page);
static n2_miss_fn g_miss;

N2_API void n2t_set_miss(n2_miss_fn fn) { g_miss = fn; }
N2_API void n2t_reset(void) { memset(n2_page, 0, sizeof n2_page); }

uint8_t *n2_page_miss(uint32_t a)
{
    uint8_t *p = g_miss(a >> 12);
    n2_page[a >> 12] = p;
    return p;
}
