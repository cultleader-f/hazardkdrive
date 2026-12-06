/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

#include <math.h>
#include <stddef.h>

/*
 * Shared math, endian, and stub helpers used by the renderer.
 */

int bigendian = 0;

void __cdecl Swap_Init( void )
{
}

short __cdecl LittleShort( short l )
{
	return l;
}

int __cdecl LittleLong( int l )
{
	return l;
}

float __cdecl LittleFloat( const float *l )
{
	return *l;
}

float __cdecl VectorLength( const float v[3] )
{
	return (float)sqrt( (double)v[0] * v[0] + (double)v[1] * v[1] + (double)v[2] * v[2] );
}

void __cdecl CrossProduct( const float v1[3], const float v2[3], float cross[3] )
{
	cross[0] = v1[1] * v2[2] - v1[2] * v2[1];
	cross[1] = v1[2] * v2[0] - v1[0] * v2[2];
	cross[2] = v1[0] * v2[1] - v1[1] * v2[0];
}

void __cdecl VectorInverse( float v[3] )
{
	v[0] = -v[0];
	v[1] = -v[1];
	v[2] = -v[2];
}

void __cdecl VectorNormalizeFast( float v[3] )
{
	float ilength;
	float length = v[0] * v[0] + v[1] * v[1] + v[2] * v[2];
	if ( length > 0.0f )
	{
		ilength = 1.0f / (float)sqrt( (double)length );
		v[0] *= ilength;
		v[1] *= ilength;
		v[2] *= ilength;
	}
}

int __cdecl PlaneTypeForNormal( const float normal[3] )
{
	if ( normal[0] == 1.0f || normal[0] == -1.0f ) return 0;
	if ( normal[1] == 1.0f || normal[1] == -1.0f ) return 1;
	if ( normal[2] == 1.0f || normal[2] == -1.0f ) return 2;
	return 3;
}

void __cdecl MatrixTransformVector( const float in[3], const float mat[3][3], float out[3] )
{
	out[0] = in[0] * mat[0][0] + in[1] * mat[1][0] + in[2] * mat[2][0];
	out[1] = in[0] * mat[0][1] + in[1] * mat[1][1] + in[2] * mat[2][1];
	out[2] = in[0] * mat[0][2] + in[1] * mat[1][2] + in[2] * mat[2][2];
}

void __cdecl SlerpQuaternion( const float from[4], const float to[4], float t, float res[4] )
{
	float to1[4];
	double omega, cosom, sinom, scale0, scale1;

	cosom = (double)from[0] * to[0] + (double)from[1] * to[1] + (double)from[2] * to[2] + (double)from[3] * to[3];
	if ( cosom < 0.0 )
	{
		cosom = -cosom;
		to1[0] = -to[0];
		to1[1] = -to[1];
		to1[2] = -to[2];
		to1[3] = -to[3];
	}
	else if ( from[0] == to[0] && from[1] == to[1] && from[2] == to[2] && from[3] == to[3] )
	{
		res[0] = to[0];
		res[1] = to[1];
		res[2] = to[2];
		res[3] = to[3];
		return;
	}
	else
	{
		to1[0] = to[0];
		to1[1] = to[1];
		to1[2] = to[2];
		to1[3] = to[3];
	}

	if ( ( 1.0 - cosom ) > 1e-6 )
	{
		omega = acos( cosom );
		sinom = sin( omega );
		scale0 = sin( ( 1.0 - t ) * omega ) / sinom;
		scale1 = sin( t * omega ) / sinom;
	}
	else
	{
		scale0 = 1.0 - t;
		scale1 = t;
	}

	res[0] = (float)( scale0 * from[0] + scale1 * to1[0] );
	res[1] = (float)( scale0 * from[1] + scale1 * to1[1] );
	res[2] = (float)( scale0 * from[2] + scale1 * to1[2] );
	res[3] = (float)( scale0 * from[3] + scale1 * to1[3] );
}

void __cdecl QuatToMat( const float q[4], float m[3][3] )
{
	float x2 = q[0] + q[0];
	float y2 = q[1] + q[1];
	float z2 = q[2] + q[2];

	float xx = q[0] * x2;
	float xy = q[0] * y2;
	float xz = q[0] * z2;

	float yy = q[1] * y2;
	float yz = q[1] * z2;
	float zz = q[2] * z2;

	float wx = q[3] * x2;
	float wy = q[3] * y2;
	float wz = q[3] * z2;

	m[0][0] = 1.0f - ( yy + zz );
	m[0][1] = xy - wz;
	m[0][2] = xz + wy;

	m[1][0] = xy + wz;
	m[1][1] = 1.0f - ( xx + zz );
	m[1][2] = yz - wx;

	m[2][0] = xz - wy;
	m[2][1] = yz + wx;
	m[2][2] = 1.0f - ( xx + yy );
}

/* Engine callbacks referenced by the renderer */
int g_eLanguage = 0;

void __cdecl IN_ChangeResolution( void )
{
}

void __cdecl CL_UpdateLoadingScreen( void )
{
}

void __cdecl UI_SetLoadingStage( int stage )
{
	(void)stage;
}

int __cdecl CM_MarkFragments( int numPoints, const float (*points)[3], const float *projection,
                              int maxPoints, float (*pointBuffer)[3], int maxFragments, void *fragmentBuffer )
{
	(void)numPoints; (void)points; (void)projection;
	(void)maxPoints; (void)pointBuffer; (void)maxFragments; (void)fragmentBuffer;
	return 0;
}

void *__cdecl TIKI_GetSkel( int handle )
{
	(void)handle;
	return NULL;
}

void *__cdecl TIKI_GetAnim( int handle )
{
	(void)handle;
	return NULL;
}
