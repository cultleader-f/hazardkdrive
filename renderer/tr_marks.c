/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <float.h>
#include "tr_local.h"

/* SURF_NOIMPACT, SURF_NOMARKS, and CONTENTS_SOLID come from game/q_shared.h. */

static void cross_local(const float *a, const float *b, float *o)
{
    o[0] = a[1] * b[2] - a[2] * b[1];
    o[1] = a[2] * b[0] - a[0] * b[2];
    o[2] = a[0] * b[1] - a[1] * b[0];
}
static float dot_local(const float *a, const float *b)
{
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}
/* Dot product in double: reproduces the original's unrounded x87 value. */
static double dot_double(const float *a, const float *b)
{
    return (double)a[0] * b[0] + (double)a[1] * b[1] + (double)a[2] * b[2];
}
static void vec_ma(const float *a, float s, const float *b, float *o)
{
    o[0] = a[0] + s * b[0];
    o[1] = a[1] + s * b[1];
    o[2] = a[2] + s * b[2];
}

static void R_ChopPolyBehindPlane(int n, const float *in, int *outN, float *out,
                                  const float *normal, float dist, float epsilon)
{
    float dists[68];
    int sides[68], counts[3] = {0, 0, 0}, i, j;
    if (n >= 62)
    {
        *outN = 0;
        return;
    }
    for (i = 0; i < n; i++)
    {
        float d = dot_local(in + i * 3, normal) - dist;
        dists[i] = d;
        sides[i] = d > epsilon ? 0 : (d < -epsilon ? 1 : 2);
        counts[sides[i]]++;
    }
    sides[n] = sides[0];
    dists[n] = dists[0];
    *outN = 0;
    if (!counts[0])
        return;
    if (!counts[1])
    {
        *outN = n;
        memcpy(out, in, (size_t)n * 12);
        return;
    }
    for (i = 0; i < n; i++)
    {
        const float *p1 = in + i * 3, *p2;
        float *clip = out + (*outN) * 3;
        if (sides[i] == 2)
        {
            memcpy(clip, p1, 12);
            ++*outN;
            continue;
        }
        if (sides[i] == 0)
        {
            memcpy(clip, p1, 12);
            ++*outN;
            clip = out + (*outN) * 3;
        }
        if (sides[i + 1] == 2 || sides[i + 1] == sides[i])
            continue;
        p2 = in + ((i + 1) % n) * 3;
        {
            float den = dists[i] - dists[i + 1];
            float f = den == 0.0f ? 0.0f : dists[i] / den;
            for (j = 0; j < 3; j++)
                clip[j] = p1[j] + f * (p2[j] - p1[j]);
        }
        ++*outN;
    }
}

void __cdecl R_BoxSurfaces_r(mnode_t *node, const float *mins, const float *maxs,
                             void **list, int listSize, int *listLength, const float *dir)
{
    int side, c;
    const uint32_t *mark;
    while (node->contents == -1)
    {
        side = BoxOnPlaneSide((float *)mins, (float *)maxs, ((cplane_t *)(node->plane)));
        if (side == 1)
            node = ((mnode_t *)(node->children[0]));
        else if (side == 2)
            node = ((mnode_t *)(node->children[1]));
        else
        {
            R_BoxSurfaces_r(((mnode_t *)(node->children[0])), mins, maxs, list, listSize, listLength, dir);
            node = ((mnode_t *)(node->children[1]));
        }
    }
    mark = ((const uint32_t *)(node->markSurfaces));
    c = node->numMarkSurfaces;
    while (c--)
    {
        msurface_t *surf = ((msurface_t *)(*mark));
        const shader_t *shader;
        int type;
        if (*listLength >= listSize)
            break;
        shader = ((const shader_t *)(surf->shader));
        type = *((const int32_t *)(surf->data));
        if ((shader->surfaceFlags & (SURF_NOIMPACT | SURF_NOMARKS)) != 0 ||
            ((uint32_t)shader->contentFlags & ~(uint32_t)CONTENTS_SOLID) != 0)
        {
            surf->viewCount = tr.viewCount;
        }
        else if (type == SF_FACE)
        {
            const srfSurfaceFace_t *face = ((const srfSurfaceFace_t *)(surf->data));
            side = BoxOnPlaneSide((float *)mins, (float *)maxs, (cplane_t *)face->plane.normal);
            if (side == 1 || side == 2 || dot_double(face->plane.normal, dir) > -0.5)
                surf->viewCount = tr.viewCount;
        }
        else if (type != SF_GRID)
        {
            surf->viewCount = tr.viewCount;
        }
        if (surf->viewCount != tr.viewCount)
        {
            surf->viewCount = tr.viewCount;
            list[*listLength] = ((void *)(surf->data));
            ++*listLength;
        }
        ++mark;
    }
}

void __cdecl R_AddMarkFragments(int numClipPoints, float clipPoints[2][64][3],
                                int numPlanes, const float (*normals)[3], const float *dists,
                                int maxPoints, float *pointBuffer, int maxFragments, markFragment_t *fragmentBuffer,
                                int *returnedPoints, int *returnedFragments, const float *mins, const float *maxs,
                                const float *fragmentNormal)
{
    int pingPong = 0, i;
    markFragment_t *fragment;
    (void)mins;
    (void)maxs;
    (void)maxFragments;
    for (i = 0; i < numPlanes; i++)
    {
        R_ChopPolyBehindPlane(numClipPoints, &clipPoints[pingPong][0][0], &numClipPoints,
                              &clipPoints[!pingPong][0][0], normals[i], dists[i], 0.5f);
        pingPong ^= 1;
        if (!numClipPoints)
            break;
    }
    if (!numClipPoints || numClipPoints + *returnedPoints > maxPoints)
        return;
    fragment = fragmentBuffer + *returnedFragments;
    fragment->firstPoint = *returnedPoints;
    fragment->numPoints = numClipPoints;
    memcpy(fragment->normal, fragmentNormal, 12);
    fragment->distance = dot_local(&clipPoints[pingPong][0][0], fragmentNormal);
    memcpy(pointBuffer + *returnedPoints * 3, &clipPoints[pingPong][0][0], (size_t)numClipPoints * 12);
    *returnedPoints += numClipPoints;
    ++*returnedFragments;
}

int __cdecl R_MarkFragments(int numPoints, const float *points, const float *projection,
                            int maxPoints, float *pointBuffer, int maxFragments, markFragment_t *fragmentBuffer)
{
    void *surfaces[64];
    float mins[3], maxs[3];
    float projectionDir[3], normals[66][3], dists[66];
    float clip[2][64][3], v1[3], v2[3];
    int numSurfaces = 0, numPlanes, i, j, m, n, returnedPoints = 0, returnedFragments = 0;
    const world_t *world;

    ++tr.viewCount;
    VectorNormalize2(projection, projectionDir);
    ClearBounds(mins, maxs);
    for (i = 0; i < numPoints; i++)
    {
        const float *p = points + i * 3;
        float p2[3], p3[3];
        AddPointToBounds(p, mins, maxs);
        for (j = 0; j < 3; j++)
        {
            p2[j] = projection[j] + p[j];
            p3[j] = (float)((double)p[j] - 20.0 * projectionDir[j]);
        }
        AddPointToBounds(p2, mins, maxs);
        AddPointToBounds(p3, mins, maxs);
    }
    if (numPoints > 64)
        numPoints = 64;
    for (i = 0; i < numPoints; i++)
    {
        float projectedPoint[3];
        for (j = 0; j < 3; j++)
            v1[j] = points[((i + 1) % numPoints) * 3 + j] - points[i * 3 + j];
        vec_ma(points + i * 3, 1.0f, projection, projectedPoint);
        for (j = 0; j < 3; j++)
            v2[j] = points[i * 3 + j] - projectedPoint[j];
        CrossProduct(v1, v2, normals[i]);
        VectorNormalize(normals[i]);
        dists[i] = dot_local(normals[i], points + i * 3);
    }
    memcpy(normals[numPoints], projectionDir, 12);
    /* The original subtracts 32.0 (__real@4040000000000000), as Quake 3 does. */
    dists[numPoints] = (float)(dot_double(normals[numPoints], points) - 32.0);
    memcpy(normals[numPoints + 1], projectionDir, 12);
    VectorInverse(normals[numPoints + 1]);
    dists[numPoints + 1] = (float)(dot_double(normals[numPoints + 1], points) - 20.0);
    numPlanes = numPoints + 2;

    world = ((const world_t *)(tr.world));
    R_BoxSurfaces_r(((mnode_t *)(world->nodes)), mins, maxs, surfaces, 64, &numSurfaces, projectionDir);
    for (i = 0; i < numSurfaces; i++)
    {
        int type = *(const int32_t *)surfaces[i];
        if (type == SF_GRID)
        {
            const srfGridMesh_t *grid = (const srfGridMesh_t *)surfaces[i];
            int width = grid->width, height = grid->height;
            for (m = 0; m < height - 1; m++)
                for (n = 0; n < width - 1; n++)
                {
                    int idx = m * width + n, k;
                    const int baseIdx[2][3] = {{idx, idx + width, idx + 1}, {idx + 1, idx + width, idx + width + 1}};
                    /* Double constants compared with the unrounded dot, as in the original. */
                    const double threshold[2] = {-0.1, -0.05};
                    int tri;
                    for (tri = 0; tri < 2; tri++)
                    {
                        float triNormal[3];
                        for (k = 0; k < 3; k++)
                        {
                            const drawVert_t *dv = &grid->verts[baseIdx[tri][k]];
                            vec_ma(dv->xyz, 2.0f, dv->normal, clip[0][k]);
                        }
                        for (k = 0; k < 3; k++)
                        {
                            v1[k] = clip[0][0][k] - clip[0][1][k];
                            v2[k] = clip[0][2][k] - clip[0][1][k];
                        }
                        CrossProduct(v1, v2, triNormal);
                        VectorNormalize(triNormal);
                        if (dot_double(triNormal, projectionDir) < threshold[tri])
                        {
                            R_AddMarkFragments(3, clip, numPlanes, normals, dists, maxPoints, pointBuffer,
                                               maxFragments, fragmentBuffer, &returnedPoints, &returnedFragments, mins, maxs, triNormal);
                            if (returnedFragments == maxFragments)
                                return returnedFragments;
                        }
                    }
                }
        }
        else if (type == SF_FACE)
        {
            const srfSurfaceFace_t *face = (const srfSurfaceFace_t *)surfaces[i];
            const float *plane = face->plane.normal;
            int numIndices = face->numIndices, k;
            const int *indices = (const int *)((const unsigned char *)face + face->ofsIndices);
            if (dot_double(plane, projectionDir) > -0.5)
                continue;
            /* The original adds every face triangle with the face plane normal;
               only grid triangles get a computed normal and a facing test. */
            for (k = 0; k < numIndices; k += 3)
            {
                int q;
                for (q = 0; q < 3; q++)
                {
                    vec_ma(face->points[indices[k + q]], 2.0f, plane, clip[0][q]);
                }
                R_AddMarkFragments(3, clip, numPlanes, normals, dists, maxPoints, pointBuffer,
                                   maxFragments, fragmentBuffer, &returnedPoints, &returnedFragments, mins, maxs, plane);
                if (returnedFragments == maxFragments)
                    return returnedFragments;
            }
        }
    }
    return returnedFragments;
}
