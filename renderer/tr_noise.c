/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

/* Alice-specific C reconstruction, informed by the related id Tech 3 source.
 * Keep the Alice seed, random range and four-float ABI. */
#include <math.h>
#include <stdlib.h>

#define NOISE_SIZE 256
#define NOISE_MASK (NOISE_SIZE - 1)
#define VAL(a) s_noise_perm[(a) & NOISE_MASK]
#define INDEX(x, y, z, t) VAL((x) + VAL((y) + VAL((z) + VAL(t))))

static float s_noise_table[NOISE_SIZE];
static int s_noise_perm[NOISE_SIZE];

static float GetNoiseValue(int x, int y, int z, int t)
{
    return s_noise_table[INDEX(x, y, z, t)];
}

void __cdecl R_NoiseInit(void)
{
    int i;
    srand(1001);
    for (i = 0; i < NOISE_SIZE; ++i) {
        int r = rand();
        double unit = (double)r / 32767.0;
        s_noise_table[i] = (float)(unit + unit - 1.0);

        r = rand();
        /* The original sets x87 rounding to truncate for this conversion. */
        s_noise_perm[i] = ((int)(((double)r / 32767.0) * 255.0)) & 0xff;
    }
}

float __cdecl R_NoiseGet4f(float x, float y, float z, float t)
{
    int i;
    int ix = (int)floor((double)x);
    int iy = (int)floor((double)y);
    int iz = (int)floor((double)z);
    int it = (int)floor((double)t);
    float fx = x - (float)ix;
    float fy = y - (float)iy;
    float fz = z - (float)iz;
    float ft = t - (float)it;
    float front[4], back[4], fvalue, bvalue, value[2];

    for (i = 0; i < 2; ++i) {
        front[0] = GetNoiseValue(ix,     iy,     iz,     it + i);
        front[1] = GetNoiseValue(ix + 1, iy,     iz,     it + i);
        front[2] = GetNoiseValue(ix,     iy + 1, iz,     it + i);
        front[3] = GetNoiseValue(ix + 1, iy + 1, iz,     it + i);
        back[0]  = GetNoiseValue(ix,     iy,     iz + 1, it + i);
        back[1]  = GetNoiseValue(ix + 1, iy,     iz + 1, it + i);
        back[2]  = GetNoiseValue(ix,     iy + 1, iz + 1, it + i);
        back[3]  = GetNoiseValue(ix + 1, iy + 1, iz + 1, it + i);

        fvalue = ((front[0] * (1.0f - fx) + front[1] * fx) * (1.0f - fy)) +
                 ((front[2] * (1.0f - fx) + front[3] * fx) * fy);
        bvalue = ((back[0] * (1.0f - fx) + back[1] * fx) * (1.0f - fy)) +
                 ((back[2] * (1.0f - fx) + back[3] * fx) * fy);
        value[i] = fvalue * (1.0f - fz) + bvalue * fz;
    }
    return value[0] * (1.0f - ft) + value[1] * ft;
}
