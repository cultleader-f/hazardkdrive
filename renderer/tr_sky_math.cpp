/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

/* Preserve the original object's public float atan2 entry points. */
extern "C" double __cdecl atan2(double y,double x);
extern "C" float __cdecl atan2f(float y,float x)
{
    return (float)atan2((double)y,(double)x);
}
float __cdecl atan2(float y,float x)
{
    return (float)atan2((double)y,(double)x);
}
