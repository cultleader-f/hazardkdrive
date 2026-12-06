/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

/* tr_main trigonometry, compiled with /arch:IA32. The original calls the
 * CRT's x87 intrinsics (__CIsin, __CIcos, __CItan) on x87 values and uses
 * the 64-bit results directly in the next multiply or float store. Built
 * for x87, MSVC emits the same intrinsic calls, so each helper performs one
 * whole original expression (trig call plus the following operation) with
 * the original single rounding. */
#include <math.h>

/* R_DebugCircle: sin(angle) * radius, rounded once at 53 bits. */
double __cdecl tr_main_sin_scale(float angle, float scale)
{
    return sin((double)angle) * scale;
}

/* R_DebugCircle: cos(angle) * radius. */
double __cdecl tr_main_cos_scale(float angle, float scale)
{
    return cos((double)angle) * scale;
}

/* R_SetupProjection: tan(fov * M_PI / 360) * zNear. */
double __cdecl tr_main_tan_scale(float fov, float scale)
{
    return tan((double)fov * 3.141592653589793 / 360.0) * scale;
}

/* R_SetupFrustum: sin/cos of a float angle stored to float. */
float __cdecl tr_main_sinf(float angle)
{
    float r = (float)sin((double)angle);
    return r;
}

float __cdecl tr_main_cosf(float angle)
{
    float r = (float)cos((double)angle);
    return r;
}
