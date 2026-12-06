/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

/* tr_sky x87 helper, built with /arch:IA32 so acos compiles to the x87
 * intrinsic __CIacos, as in the original R_InitSkyTexCoords (a float loaded,
 * __CIacos, stored as float). */
#include <math.h>

float __cdecl tr_sky_acosf(float x)
{
    return (float)acos(x);
}
