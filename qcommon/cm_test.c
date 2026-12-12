/*
===========================================================================
Copyright (C) 1999-2005 Id Software, Inc.

This file is part of Quake III Arena source code.

Quake III Arena source code is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License as
published by the Free Software Foundation; either version 2 of the License,
or (at your option) any later version.

Quake III Arena source code is distributed in the hope that it will be
useful, but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with Foobar; if not, write to the Free Software
Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA  02110-1301  USA
===========================================================================
*/
#include "cm_local.h"


/*
==================
CM_PointLeafnum_r

==================
*/
int CM_PointLeafnum_r( const vec3_t p, int num )
{
	float    d;
	cNode_t  *node;
	cplane_t *plane;

	while( num >= 0 )
	{
		node = cm.nodes + num;
		plane = node->plane;

		if( plane->type < 3 )
			d = p[plane->type] - plane->dist;
		else
			d = DotProduct( plane->normal, p ) - plane->dist;
		if( d < 0 )
			num = node->children[1];
		else
			num = node->children[0];
	}

	c_pointcontents++; // optimize counter

	return -1 - num;
}

int CM_PointLeafnum( const vec3_t p )
{
	if( !cm.numNodes ) // map not loaded
	{
		return 0;
	}
	return CM_PointLeafnum_r( p, 0 );
}

/*
======================================================================

LEAF LISTING

======================================================================
*/


void CM_StoreLeafs( leafList_t *ll, int nodenum )
{
	int leafNum;

	leafNum = -1 - nodenum;

	// store the lastLeaf even if the list is overflowed
	if( cm.leafs[ leafNum ].cluster != -1 )
	{
		ll->lastLeaf = leafNum;
	}

	if( ll->count >= ll->maxcount )
	{
		ll->overflowed = qtrue;
		return;
	}
	ll->list[ ll->count++ ] = leafNum;
}

void CM_StoreBrushes( leafList_t *ll, int nodenum )
{
	int      i, k;
	int      leafnum;
	int      brushnum;
	cLeaf_t  *leaf;
	cbrush_t *b;

	leafnum = -1 - nodenum;

	leaf = &cm.leafs[leafnum];

	for( k = 0; k < leaf->numLeafBrushes; k++ )
	{
		brushnum = cm.leafbrushes[leaf->firstLeafBrush + k];
		b = &cm.brushes[brushnum];
		if( b->checkcount == cm.checkcount )
		{
			continue; // already checked this brush in another leaf
		}
		b->checkcount = cm.checkcount;
		for( i = 0; i < 3; i++ )
		{
			if( b->bounds[0][i] >= ll->bounds[1][i] || b->bounds[1][i] <= ll->bounds[0][i] )
			{
				break;
			}
		}
		if( i != 3 )
		{
			continue;
		}
		if( ll->count >= ll->maxcount )
		{
			ll->overflowed = qtrue;
			return;
		}
		((cbrush_t **)ll->list )[ ll->count++ ] = b;
	}
#if 0
	// store patches?
	for( k = 0; k < leaf->numLeafSurfaces; k++ )
	{
		patch = cm.surfaces[ cm.leafsurfaces[ leaf->firstleafsurface + k ] ];
		if( !patch )
		{
			continue;
		}
	}
#endif
}

/*
=============
CM_BoxLeafnums

Fills in a list of all the leafs touched
=============
*/
void CM_BoxLeafnums_r( leafList_t *ll, int nodenum )
{
	cplane_t *plane;
	cNode_t  *node;
	int      s;

	while( 1 )
	{
		if( nodenum < 0 )
		{
			ll->storeLeafs( ll, nodenum );
			return;
		}

		node = &cm.nodes[nodenum];
		plane = node->plane;
		s = BoxOnPlaneSide( ll->bounds[0], ll->bounds[1], plane );
		if( s == 1 )
		{
			nodenum = node->children[0];
		}
		else if( s == 2 )
		{
			nodenum = node->children[1];
		}
		else
		{
			// go down both
			CM_BoxLeafnums_r( ll, node->children[0] );
			nodenum = node->children[1];
		}

	}
}

/*
==================
CM_BoxLeafnums
==================
*/
int CM_BoxLeafnums( const vec3_t mins, const vec3_t maxs, int *list, int listsize, int *lastLeaf )
{
	leafList_t ll;

	cm.checkcount++;

	VectorCopy( mins, ll.bounds[0] );
	VectorCopy( maxs, ll.bounds[1] );
	ll.count = 0;
	ll.maxcount = listsize;
	ll.list = list;
	ll.storeLeafs = CM_StoreLeafs;
	ll.lastLeaf = 0;
	ll.overflowed = qfalse;

	CM_BoxLeafnums_r( &ll, 0 );

	*lastLeaf = ll.lastLeaf;
	return ll.count;
}

/*
==================
CM_BoxBrushes
==================
*/
int CM_BoxBrushes( const vec3_t mins, const vec3_t maxs, cbrush_t **list, int listsize )
{
	leafList_t ll;

	cm.checkcount++;

	VectorCopy( mins, ll.bounds[0] );
	VectorCopy( maxs, ll.bounds[1] );
	ll.count = 0;
	ll.maxcount = listsize;
	ll.list = (void *)list;
	ll.storeLeafs = CM_StoreBrushes;
	ll.lastLeaf = 0;
	ll.overflowed = qfalse;

	CM_BoxLeafnums_r( &ll, 0 );

	return ll.count;
}

/*
==================
CM_BrushMarkFragments

FAKK2's engine gives its cgame these mark fragments, built from the world's
collision brushes rather than the renderer's surfaces (ref: 19207677): the
mark polygon is moved along the projection onto each brush side that faces
against it, to 1 unit in front of the side, and clipped to the brush's other
sides. The polygon keeps the caller's winding, so the cgame's mirrored marks
on walls work, and models (trees) take no marks.
==================
*/
#define BRUSHMARK_MAX_BRUSHES 32
#define BRUSHMARK_MAX_POINTS  13
#define BRUSHMARK_BUFFER      16

enum { BRUSHMARK_FRONT, BRUSHMARK_BACK, BRUSHMARK_ON };

static void CM_ChopBrushMark( int numIn, vec3_t *in, int *numOut, vec3_t *out, const vec3_t normal, float dist, float epsilon )
{
	float dists[BRUSHMARK_MAX_POINTS + 1];
	int   sides[BRUSHMARK_MAX_POINTS + 1];
	int   counts[3];
	float d, frac;
	int   i, j;

	*numOut = 0;
	if( numIn > BRUSHMARK_MAX_POINTS )
	{
		return;
	}

	counts[0] = counts[1] = counts[2] = 0;
	for( i = 0; i < numIn; i++ )
	{
		d = DotProduct( in[i], normal ) - dist;
		dists[i] = d;
		if( d > epsilon )
		{
			sides[i] = BRUSHMARK_FRONT;
		}
		else if( d < -epsilon )
		{
			sides[i] = BRUSHMARK_BACK;
		}
		else
		{
			sides[i] = BRUSHMARK_ON;
		}
		counts[sides[i]]++;
	}
	sides[i] = sides[0];
	dists[i] = dists[0];

	if( !counts[BRUSHMARK_FRONT] )
	{
		return;
	}
	if( !counts[BRUSHMARK_BACK] )
	{
		*numOut = numIn;
		Com_Memcpy( out, in, numIn * sizeof( vec3_t ));
		return;
	}

	for( i = 0; i < numIn; i++ )
	{
		if( sides[i] == BRUSHMARK_ON )
		{
			VectorCopy( in[i], out[*numOut] );
			( *numOut )++;
			continue;
		}
		if( sides[i] == BRUSHMARK_FRONT )
		{
			VectorCopy( in[i], out[*numOut] );
			( *numOut )++;
		}
		if( sides[i + 1] == BRUSHMARK_ON || sides[i + 1] == sides[i] )
		{
			continue;
		}
		d = dists[i] - dists[i + 1];
		frac = ( d == 0.0f ) ? 0.0f : dists[i] / d;
		for( j = 0; j < 3; j++ )
		{
			out[*numOut][j] = in[i][j] + frac * ( in[( i + 1 ) % numIn][j] - in[i][j] );
		}
		( *numOut )++;
	}
}

typedef struct
{
	int firstPoint;
	int numPoints;
} fakk_markFragment_t;

typedef char cm_fakk_markfragment_is_8[( sizeof( fakk_markFragment_t ) == 8 ) ? 1 : -1];

int CM_BrushMarkFragments( int numPoints, const vec3_t *points, const vec3_t projection, int maxPoints,
                           vec3_t pointBuffer, int maxFragments, markFragment_t *fragmentBuffer )
{
	fakk_markFragment_t *out = (fakk_markFragment_t *)fragmentBuffer;
	cbrush_t     *brushes[BRUSHMARK_MAX_BRUSHES];
	vec3_t       clip[2][BRUSHMARK_BUFFER];
	vec3_t       mins, maxs, end, projDir, normal;
	cbrushside_t *side;
	cplane_t     *plane;
	float        projLength, facing, t;
	int          numBrushes, numFragments, numUsed, numClip, cur;
	int          b, i, j, k;

	if( numPoints > BRUSHMARK_MAX_POINTS )
	{
		return 0;
	}

	projLength = VectorNormalize2( projection, projDir );

	ClearBounds( mins, maxs );
	for( i = 0; i < numPoints; i++ )
	{
		AddPointToBounds( points[i], mins, maxs );
		VectorAdd( points[i], projection, end );
		AddPointToBounds( end, mins, maxs );
	}

	numBrushes = CM_BoxBrushes( mins, maxs, brushes, BRUSHMARK_MAX_BRUSHES );
	numFragments = 0;
	numUsed = 0;

	for( b = 0; b < numBrushes; b++ )
	{
		for( i = 0; i < brushes[b]->numsides; i++ )
		{
			side = &brushes[b]->sides[i];
			if( side->surfaceFlags & ( SURF_NOIMPACT | SURF_NOMARKS ))
			{
				continue;
			}
			plane = side->plane;
			facing = DotProduct( projDir, plane->normal );
			if( facing > -0.9f )
			{
				continue;
			}

			/* each point along the projection to 1 unit in front of the side */
			for( j = 0; j < numPoints; j++ )
			{
				t = -( DotProduct( points[j], plane->normal ) - plane->dist ) / facing - 1.0f;
				if( t > projLength || t < -projLength )
				{
					break;
				}
				VectorMA( points[j], t, projDir, clip[0][j] );
			}
			if( j != numPoints )
			{
				continue;
			}

			/* keep the part inside the brush's other sides */
			numClip = numPoints;
			cur = 0;
			for( k = 0; k < brushes[b]->numsides && numClip; k++ )
			{
				if( k == i )
				{
					continue;
				}
				plane = brushes[b]->sides[k].plane;
				VectorNegate( plane->normal, normal );
				CM_ChopBrushMark( numClip, clip[cur], &numClip, clip[cur ^ 1], normal, -plane->dist, 0.5f );
				cur ^= 1;
			}
			if( !numClip )
			{
				continue;
			}

			if( numUsed + numClip > maxPoints )
			{
				return numFragments;
			}
			out[numFragments].firstPoint = numUsed;
			out[numFragments].numPoints = numClip;
			/* pointBuffer is a float pointer: a point is 3 floats */
			Com_Memcpy( pointBuffer + numUsed * 3, clip[cur], numClip * sizeof( vec3_t ));
			numUsed += numClip;
			numFragments++;
			if( numFragments == maxFragments )
			{
				return numFragments;
			}
		}
	}

	return numFragments;
}

/*
==================
CM_ModelPlaneMarkFragments

Alice's engine adds marks on brush models (doors, platforms) to the
renderer's world marks (ref: 3a314051). Each brush side of the model is
moved to the model's place, the mark polygon is moved along the projection
to 1 unit in front of every side that faces against it, by at most the
projection length plus 16, and clipped to the brush's other sides. The
fragments are the renderer's: they carry the side's plane.
Returns the new fragment count; *full is set when the buffers are full.
==================
*/
#define PLANEMARK_MAX_SIDES 31

int CM_ModelPlaneMarkFragments( clipHandle_t model, const vec3_t origin, const vec3_t angles,
                                int numPoints, const vec3_t *points, const vec3_t projection,
                                int maxPoints, vec3_t pointBuffer, int *numUsed,
                                int maxFragments, int numFragments, cmPlaneFragment_t *fragmentBuffer,
                                qboolean *full )
{
	cmodel_t     *cmod;
	cbrush_t     *brush;
	vec3_t       axis[3];
	vec3_t       normals[PLANEMARK_MAX_SIDES];
	float        dists[PLANEMARK_MAX_SIDES];
	vec3_t       clip[2][BRUSHMARK_BUFFER];
	vec3_t       projDir, scaled, moved, negNormal;
	float        reach, facing, t;
	int          b, i, j, k, numClip, cur;

	*full = qfalse;
	/* the original keeps 16 points per clip buffer and chops at most 13 */
	if( numPoints <= 0 || numPoints > BRUSHMARK_MAX_POINTS )
	{
		return numFragments;
	}

	reach = VectorNormalize2( projection, projDir ) + 16.0f;
	AnglesToAxis( angles, axis );
	cmod = CM_ClipHandleToModel( model );

	for( b = 0; b < cmod->leaf.numLeafBrushes; b++ )
	{
		brush = &cm.brushes[cm.leafbrushes[cmod->leaf.firstLeafBrush + b]];
		if( brush->numsides >= PLANEMARK_MAX_SIDES )
		{
			continue;
		}

		/* the sides' planes, moved to the model's place */
		for( i = 0; i < brush->numsides; i++ )
		{
			const cplane_t *plane = brush->sides[i].plane;
			for( k = 0; k < 3; k++ )
			{
				normals[i][k] = plane->normal[0] * axis[0][k] + plane->normal[1] * axis[1][k] + plane->normal[2] * axis[2][k];
			}
			VectorScale( plane->normal, plane->dist, scaled );
			for( k = 0; k < 3; k++ )
			{
				moved[k] = scaled[0] * axis[0][k] + scaled[1] * axis[1][k] + scaled[2] * axis[2][k] + origin[k];
			}
			dists[i] = DotProduct( normals[i], moved );
		}

		for( i = 0; i < brush->numsides; i++ )
		{
			if( brush->sides[i].surfaceFlags & ( SURF_NOIMPACT | SURF_NOMARKS | SURF_NONSOLID ))
			{
				continue;
			}
			facing = DotProduct( projDir, normals[i] );
			if( facing > -0.3f )
			{
				continue;
			}

			/* each point along the projection to 1 unit in front of the side */
			for( j = 0; j < numPoints; j++ )
			{
				t = -( DotProduct( points[j], normals[i] ) - dists[i] ) / facing - 1.0f;
				if( t > reach || t < -reach )
				{
					break;
				}
				VectorMA( points[j], t, projDir, clip[0][j] );
			}
			if( j != numPoints )
			{
				continue;
			}

			/* keep the part inside the brush's other sides */
			numClip = numPoints;
			cur = 0;
			for( k = 0; k < brush->numsides && numClip; k++ )
			{
				if( k == i )
				{
					continue;
				}
				VectorNegate( normals[k], negNormal );
				CM_ChopBrushMark( numClip, clip[cur], &numClip, clip[cur ^ 1], negNormal, -dists[k], 1.3f );
				cur ^= 1;
			}
			if( !numClip )
			{
				continue;
			}

			if( *numUsed + numClip > maxPoints )
			{
				*full = qtrue;
				return numFragments;
			}
			fragmentBuffer[numFragments].firstPoint = *numUsed;
			fragmentBuffer[numFragments].numPoints = numClip;
			VectorCopy( normals[i], fragmentBuffer[numFragments].normal );
			fragmentBuffer[numFragments].dist = dists[i];
			/* pointBuffer is a float pointer: a point is 3 floats */
			Com_Memcpy( pointBuffer + *numUsed * 3, clip[cur], numClip * sizeof( vec3_t ));
			*numUsed += numClip;
			numFragments++;
			if( numFragments == maxFragments )
			{
				*full = qtrue;
				return numFragments;
			}
		}
	}

	return numFragments;
}

// ====================================================================


/*
==================
CM_PointContents

==================
*/
int CM_PointContents( const vec3_t p, clipHandle_t model )
{
	int      leafnum;
	int      i, k;
	int      brushnum;
	cLeaf_t  *leaf;
	cbrush_t *b;
	int      contents;
	float    d;
	cmodel_t *clipm;

	if( !cm.numNodes ) // map not loaded
	{
		return 0;
	}

	if( model )
	{
		clipm = CM_ClipHandleToModel( model );
		leaf = &clipm->leaf;
	}
	else
	{
		leafnum = CM_PointLeafnum_r( p, 0 );
		leaf = &cm.leafs[leafnum];
	}

	contents = 0;
	for( k = 0; k < leaf->numLeafBrushes; k++ )
	{
		brushnum = cm.leafbrushes[leaf->firstLeafBrush + k];
		b = &cm.brushes[brushnum];

		// see if the point is in the brush
		for( i = 0; i < b->numsides; i++ )
		{
			d = DotProduct( p, b->sides[i].plane->normal );
// FIXME test for Cash
//			if ( d >= b->sides[i].plane->dist ) {
			if( d > b->sides[i].plane->dist )
			{
				break;
			}
		}

		if( i == b->numsides )
		{
			contents |= b->contents;
		}
	}

	return contents;
}

/*
==================
CM_TransformedPointContents

Handles offseting and rotation of the end points for moving and
rotating entities
==================
*/
int CM_TransformedPointContents( const vec3_t p, clipHandle_t model, const vec3_t origin, const vec3_t angles )
{
	vec3_t p_l;
	vec3_t temp;
	vec3_t forward, right, up;

	// subtract origin offset
	VectorSubtract( p, origin, p_l );

	// rotate start and end into the models frame of reference
	if( model != BOX_MODEL_HANDLE
	    && ( angles[0] || angles[1] || angles[2] ))
	{
		AngleVectors( angles, forward, right, up );

		VectorCopy( p_l, temp );
		p_l[0] = DotProduct( temp, forward );
		p_l[1] = -DotProduct( temp, right );
		p_l[2] = DotProduct( temp, up );
	}

	return CM_PointContents( p_l, model );
}

/*
===============================================================================

PVS

===============================================================================
*/

byte *CM_ClusterPVS( int cluster )
{
	if( cluster < 0 || cluster >= cm.numClusters || !cm.vised )
	{
		return cm.visibility;
	}

	return cm.visibility + cluster * cm.clusterBytes;
}

/*
===============================================================================

AREAPORTALS

===============================================================================
*/

void CM_FloodArea_r( int areaNum, int floodnum )
{
	int     i;
	cArea_t *area;
	int     *con;

	area = &cm.areas[ areaNum ];

	if( area->floodvalid == cm.floodvalid )
	{
		if( area->floodnum == floodnum )
			return;
		Com_Error( ERR_DROP, "FloodArea_r: reflooded" );
	}

	area->floodnum = floodnum;
	area->floodvalid = cm.floodvalid;
	con = cm.areaPortals + areaNum * cm.numAreas;
	for( i = 0; i < cm.numAreas; i++ )
	{
		if( con[i] > 0 )
		{
			CM_FloodArea_r( i, floodnum );
		}
	}
}

/*
====================
CM_FloodAreaConnections

====================
*/
void CM_FloodAreaConnections( void )
{
	int     i;
	cArea_t *area;
	int     floodnum;

	// all current floods are now invalid
	cm.floodvalid++;
	floodnum = 0;

	for( i = 0; i < cm.numAreas; i++ )
	{
		area = &cm.areas[i];
		if( area->floodvalid == cm.floodvalid )
		{
			continue; // already flooded into
		}
		floodnum++;
		CM_FloodArea_r( i, floodnum );
	}

}

/*
====================
CM_AdjustAreaPortalState

====================
*/
void CM_AdjustAreaPortalState( int area1, int area2, qboolean open )
{
	if( area1 < 0 || area2 < 0 )
	{
		return;
	}

	if( area1 >= cm.numAreas || area2 >= cm.numAreas )
	{
		Com_Error( ERR_DROP, "CM_ChangeAreaPortalState: bad area number" );
	}

	if( open )
	{
		cm.areaPortals[ area1 * cm.numAreas + area2 ]++;
		cm.areaPortals[ area2 * cm.numAreas + area1 ]++;
	}
	else
	{
		cm.areaPortals[ area1 * cm.numAreas + area2 ]--;
		cm.areaPortals[ area2 * cm.numAreas + area1 ]--;
		if( cm.areaPortals[ area2 * cm.numAreas + area1 ] < 0 )
		{
			Com_Error( ERR_DROP, "CM_AdjustAreaPortalState: negative reference count" );
		}
	}

	CM_FloodAreaConnections();
}

/*
====================
CM_PortalStateSize, CM_GetPortalState, CM_SetPortalState

The area portals' reference counts for a save: the number of areas, then
numAreas * numAreas counts. The game's level archive does not hold them,
so the engine saves and restores them itself, as Alice does
(ref: 01dbe6fd, f13b411a).
====================
*/
int CM_PortalStateSize( void )
{
	return ( 1 + cm.numAreas * cm.numAreas ) * (int)sizeof( int );
}

void CM_GetPortalState( int *state )
{
	state[0] = cm.numAreas;
	Com_Memcpy( state + 1, cm.areaPortals, cm.numAreas * cm.numAreas * sizeof( int ));
}

qboolean CM_SetPortalState( const int *state, int size )
{
	if( size != CM_PortalStateSize() || state[0] != cm.numAreas )
	{
		return qfalse;
	}
	Com_Memcpy( cm.areaPortals, state + 1, cm.numAreas * cm.numAreas * sizeof( int ));
	CM_FloodAreaConnections();
	return qtrue;
}

/*
====================
CM_AreasConnected

====================
*/
qboolean CM_AreasConnected( int area1, int area2 )
{
	if( cm_noAreas->integer )
	{
		return qtrue;
	}

	if( area1 < 0 || area2 < 0 )
	{
		return qfalse;
	}

	if( area1 >= cm.numAreas || area2 >= cm.numAreas )
	{
		Com_Error( ERR_DROP, "area >= cm.numAreas" );
	}

	if( cm.areas[area1].floodnum == cm.areas[area2].floodnum )
	{
		return qtrue;
	}
	return qfalse;
}

/*
=================
CM_WriteAreaBits

Writes a bit vector of all the areas
that are in the same flood as the area parameter
Returns the number of bytes needed to hold all the bits.

The bits are OR'd in, so you can CM_WriteAreaBits from multiple
viewpoints and get the union of all visible areas.

This is used to cull non-visible entities from snapshots
=================
*/
int CM_WriteAreaBits( byte *buffer, int area )
{
	int i;
	int floodnum;
	int bytes;

	bytes = ( cm.numAreas + 7 ) >> 3;

	if( cm_noAreas->integer || area == -1 )
	{ // for debugging, send everything
		Com_Memset( buffer, 255, bytes );
	}
	else
	{
		floodnum = cm.areas[area].floodnum;
		for( i = 0; i < cm.numAreas; i++ )
		{
			if( cm.areas[i].floodnum == floodnum || area == -1 )
				buffer[i >> 3] |= 1 << ( i & 7 );
		}
	}

	return bytes;
}
