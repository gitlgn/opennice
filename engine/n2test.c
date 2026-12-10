/* SPDX-License-Identifier: GPL-3.0-or-later
 * opeNice2 - test build of the C port (64-bit DLL for tools/ctest.py).
 * Pages of the 32-bit engine address space are mapped on first use through a
 * callback that the test sets; it hands out 4 KiB buffers it owns.
 */
#include "n2mem.h"
#include "items_ai.h"
#include "camera.h"

/* mouse state the test hands to the mouse device call (camera.c) */
static uint8_t g_mouse[16];
static uint32_t g_mouse_hr;
N2_API void n2t_set_mouse(const uint8_t *st, uint32_t hr) { memcpy(g_mouse, st, 16); g_mouse_hr = hr; }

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

/* effect calls (physics.h n2_fx): logged as fn, n, 7 arguments; calls that
 * return a voice get n2t_fx_ret */
#define FX_MAX 4096
static uint32_t g_fx[FX_MAX][9];
static int g_nfx;
static uint32_t g_fx_ret;

N2_API void n2t_fx_reset(uint32_t ret) { g_nfx = 0; g_fx_ret = ret; }
/* sound fuzz: the k-th logged call returns g_q[k] (k < g_nq), else g_fx_ret */
static uint32_t g_q[FX_MAX];
static int g_nq;
N2_API void n2t_fx_queue(const uint32_t *v, int n) { memcpy(g_q, v, 4 * (size_t)n); g_nq = n; }
N2_API int n2t_fx_count(void) { return g_nfx; }
N2_API const uint32_t *n2t_fx_log(void) { return &g_fx[0][0]; }

/* n2t_items_c(1): the race code's calls of the computer drivers' item use 0x42c0f0
 * and of item fire 0x442b50 run the C port (engine/items_*.c) instead of being
 * logged, as the hook does with [swap] Items=1 */
static int g_items_c;
N2_API void n2t_items_c(int on) { g_items_c = on; }

uint32_t n2_fx(uint32_t fn, int n, const uint32_t *a)
{
    if (g_items_c && fn == 0x42c0f0u) {
        n2_ai_items(a[0]);
        return 0;
    }
    if (g_items_c && fn == 0x442b50u) {
        n2_item_fire((int)a[0]);
        return 0;
    }
    if (g_nfx < FX_MAX) {
        uint32_t *e = g_fx[g_nfx++];
        int i;
        memset(e, 0, sizeof g_fx[0]);
        e[0] = fn;
        e[1] = (uint32_t)n;
        for (i = 0; i < n && i < 7; i++)
            e[2 + i] = a[i];
    }
    if (g_nfx - 1 < g_nq)
        return g_q[g_nfx - 1];
    if (fn == N2_FX_MOUSE_STATE) {       /* writes the DIMOUSESTATE, returns the HRESULT */
        n2_wr(a[1], g_mouse, 16);
        return g_mouse_hr;
    }
    if (fn == N2_FX_MOUSE_ACQUIRE)
        return 0;
    if (g_items_c && fn == 0x44bf30u)    /* network item object: 0 offline, as in the game */
        return 0;
    return g_fx_ret;
}

/* pi/2 - acos(h) as the original's x87 sequence (race.h): from the Python port */
typedef double (*n2_acos_fn)(double);
static n2_acos_fn g_acos;
N2_API void n2t_set_acos(n2_acos_fn fn) { g_acos = fn; }
double n2_acos_sub(double h) { return g_acos(h); }
