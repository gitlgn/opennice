/* SPDX-License-Identifier: GPL-3.0-or-later
 * opeNice2 - engine memory access for the C port.
 *
 * The C routines work on the engine's memory like the original: absolute
 * addresses of the German n2_arc.exe (1.0.4). Inside the game (hook DLL,
 * 32-bit) an address is a pointer. In the test build (N2_TEST, 64-bit DLL
 * loaded by tools/ctest.py) addresses go through a page table that the test
 * fills on demand from the Python port's memory, so each routine can be
 * compared with the Python port and the original on the same state.
 *
 * Floating point follows the Python port: float fields are read as double,
 * arithmetic is double (SSE2, no contraction), F() is a store to a float field.
 * The native program (N2_NATIVE, game/) uses the test build's code paths on a flat
 * block of memory: address a is n2_base + a.
 */
#ifndef N2MEM_H
#define N2MEM_H
#include <stdint.h>
#include <string.h>

#if defined(N2_NATIVE)
#define N2_TEST
#define N2_API
extern uint8_t *n2_base;
static __inline void n2_rd(uint32_t a, void *out, unsigned n) { memcpy(out, n2_base + a, n); }
static __inline void n2_wr(uint32_t a, const void *in, unsigned n) { memcpy(n2_base + a, in, n); }
#elif defined(N2_TEST)
#define N2_API __declspec(dllexport)
extern uint8_t *n2_page[1u << 20];
uint8_t *n2_page_miss(uint32_t a);
static __inline uint8_t *n2p(uint32_t a)
{
    uint8_t *p = n2_page[a >> 12];
    if (!p)
        p = n2_page_miss(a);
    return p + (a & 0xfffu);
}
static __inline void n2_rd(uint32_t a, void *out, unsigned n)
{
    if ((a & 0xfffu) + n <= 0x1000u)
        memcpy(out, n2p(a), n);
    else {
        unsigned i;
        for (i = 0; i < n; i++)
            ((uint8_t *)out)[i] = *n2p(a + i);
    }
}
static __inline void n2_wr(uint32_t a, const void *in, unsigned n)
{
    if ((a & 0xfffu) + n <= 0x1000u)
        memcpy(n2p(a), in, n);
    else {
        unsigned i;
        for (i = 0; i < n; i++)
            *n2p(a + i) = ((const uint8_t *)in)[i];
    }
}
#else
#define N2_API
static __inline void n2_rd(uint32_t a, void *out, unsigned n) { memcpy(out, (void *)(uintptr_t)a, n); }
static __inline void n2_wr(uint32_t a, const void *in, unsigned n) { memcpy((void *)(uintptr_t)a, in, n); }
#endif

static __inline double n2_f32(uint32_t a) { float v; n2_rd(a, &v, 4); return v; }
static __inline int32_t n2_i32(uint32_t a) { int32_t v; n2_rd(a, &v, 4); return v; }
static __inline uint32_t n2_u32(uint32_t a) { uint32_t v; n2_rd(a, &v, 4); return v; }
static __inline int16_t n2_i16(uint32_t a) { int16_t v; n2_rd(a, &v, 2); return v; }
static __inline uint16_t n2_u16(uint32_t a) { uint16_t v; n2_rd(a, &v, 2); return v; }
static __inline void n2_put_f32(uint32_t a, double x) { float v = (float)x; n2_wr(a, &v, 4); }
static __inline void n2_put_u32(uint32_t a, uint32_t v) { n2_wr(a, &v, 4); }
static __inline void n2_put_i16(uint32_t a, int16_t v) { n2_wr(a, &v, 2); }
static __inline uint8_t n2_u8(uint32_t a) { uint8_t v; n2_rd(a, &v, 1); return v; }
static __inline void n2_put_u8(uint32_t a, uint8_t v) { n2_wr(a, &v, 1); }
static __inline double n2_f64(uint32_t a) { double v; n2_rd(a, &v, 8); return v; }
static __inline void n2_put_f64(uint32_t a, double v) { n2_wr(a, &v, 8); }
static __inline void n2_copy(uint32_t dst, uint32_t src, unsigned n)
{
    uint8_t buf[256];
    while (n) {
        unsigned k = n < sizeof buf ? n : (unsigned)sizeof buf;
        n2_rd(src, buf, k);
        n2_wr(dst, buf, k);
        src += k; dst += k; n -= k;
    }
}

#define F(x) ((double)(float)(x))   /* round to float32 (a store to a 32-bit field) */

/* sin/cos/fmod: in the game the original's own CRT routines (x87, the game's
 * FPU settings), as the original step calls them; the 32-bit ucrt sin/cos
 * differ from them and from the 64-bit ucrt in the last bit. fmod is exact
 * either way, but the game's fmod also leaves its result in a CRT scratch
 * double (0x53d3b0), which the shadow comparison would otherwise report.
 * The test build uses the 64-bit ucrt like the Python port and x86emu. */
#if defined(N2_NATIVE)                              /* the same bits on every processor: nmath.c */
double n2_sin(double x);
double n2_cos(double x);
double n2_atan2(double y, double x);
#define n2_fmod(x, y) fmod(x, y)
#elif defined(N2_TEST)
#define n2_sin(x) sin(x)
#define n2_cos(x) cos(x)
#define n2_fmod(x, y) fmod(x, y)
#else
typedef double (__cdecl *n2_dfn)(double);
typedef double (__cdecl *n2_dfn2)(double, double);
#define n2_sin(x) (((n2_dfn)0x45c6f4u)(x))
#define n2_cos(x) (((n2_dfn)0x45c644u)(x))
#define n2_fmod(x, y) (((n2_dfn2)0x45c3c0u)((x), (y)))
#endif

/* The car driven by hand: the original knows one (0x4ab8c0, -1 = none). The native program can have several, for
 * races between computers: then N2_PEOPLE has a bit for each and 0x4ab8c0 stays -1 except while one's controls run. */
#define N2_PLAYER     0x4ab8c0u
#ifdef N2_NATIVE
#define N2_OWN        0x7eff7000u              /* a page that the original does not have */
#define N2_PEOPLE     N2_OWN
#define N2_THROUGH    (N2_OWN + 4u)            /* bits: have finished, the computer drives on */
#define N2_TOGETHER   (N2_OWN + 8u)            /* 1 = such a race, also when nobody drives by hand any more */
#define N2_SEAT(c)    (N2_OWN + 0x100u + 0x20u * (uint32_t)(c))   /* keys of the step before, wishes, aimed at: car, place, kind */
#define N2_SEAT_GEARS 1u                       /* wishes: changes gears by hand */
#define N2_SEAT_PEDAL 2u                       /* the brake does not engage the reverse gear */
static __inline uint32_t n2_people(void) { return n2_u32(N2_PEOPLE); }
static __inline int n2_together(void) { return n2_u32(N2_TOGETHER) != 0; }
#else
static __inline uint32_t n2_people(void) { return 0; }
static __inline int n2_together(void) { return 0; }
#endif
static __inline int n2_person(int c)
{
    uint32_t p = n2_people();
    return p ? (int)(p >> (c & 31) & 1) : c == n2_i32(N2_PLAYER);
}
/* does this car's gearbox change by itself? */
static __inline int n2_gears_alone(int c, uint32_t options)
{
#ifdef N2_NATIVE
    if (n2_together())
        return !n2_person(c) || !(n2_u32(N2_SEAT(c) + 4) & N2_SEAT_GEARS);
#endif
    return (options & 0x100) || !n2_person(c);
}
/* this one is through; 1 = nobody else drives by hand */
static __inline int n2_person_done(int c)
{
#ifdef N2_NATIVE
    n2_put_u32(N2_PEOPLE, n2_people() & ~(1u << (c & 31)));
    n2_put_u32(N2_THROUGH, n2_u32(N2_THROUGH) | (1u << (c & 31)));
#else
    (void)c;
#endif
    n2_put_u32(N2_PLAYER, 0xffffffffu);
    return !n2_people();
}

#endif
