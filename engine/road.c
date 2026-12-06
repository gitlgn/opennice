/* SPDX-License-Identifier: GPL-3.0-or-later
 * opeNice2 - road point routines (C port of tools/physics.py).
 */
#include "n2mem.h"
#include "road.h"

#define ROAD_BASE  0x4b2fb0u   /* pointer to the road point table */
#define ROAD_COUNT 0x4b2e70u   /* number of road points */
#define ROAD_SIZE  0x68u

/* 0x4169d0: walk from road point idx to the one whose plane the point (x, y, z)
 * lies behind (at most 128 points, else idx). cdecl like the original. */
N2_API int __cdecl n2_road_segment(float x, float y, float z, int idx)
{
    uint32_t base = n2_u32(ROAD_BASE);
    int n = n2_i32(ROAD_COUNT), i = idx, prev = 0, k;
    for (k = 0; k < 128; k++) {
        uint32_t p = base + ROAD_SIZE * (uint32_t)i;
        double d = F((((double)z - n2_f32(p + 8)) * n2_f32(p + 0x2c)
                      + ((double)y - n2_f32(p + 4)) * n2_f32(p + 0x20))
                     + ((double)x - n2_f32(p)) * n2_f32(p + 0x14));
        if (!(d >= 0.0)) {          /* x87 compare: NaN counts as below */
            i = i > 0 ? i - 1 : i - 1 + n;
            if (prev > 0)
                return i;
            prev = -1;
        } else {
            if (prev < 0)
                return i;
            i = i + 1 < n ? i + 1 : i + 1 - n;
            prev = 1;
        }
    }
    return idx;
}
