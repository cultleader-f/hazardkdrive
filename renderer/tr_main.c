/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

/* tr_main: view setup, culling, transforms, portals/mirrors, draw-surface
 * generation and sorting. The structure follows id Tech 3 / OpenMoHAA
 * tr_main.c; Alice's additions (debug lines and circles, the offset box
 * cull, sprite surfaces, far-plane fog and culling, the public qsortFast)
 * are noted where they occur.
 *
 * Floating-point code reproduces the original x87 arithmetic (53-bit
 * precision): float operands are multiplied and summed in double in the
 * original order and rounded to float where the original stores. */
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include "tr_local.h"

trGlobals_t tr;
refimport_t ri;
typedef char refimport_size[(sizeof(refimport_t) == 0x9c) ? 1 : -1];

/* CULL_* results and RDF_NOWORLDMODEL: the id Tech 3 values. */

/* tr.or: the orientationr_t that starts at tr.orientation. */
#define TR_OR (*(orientationr_t *)(void *)tr.orientation)

/* ---- debug lines (Alice) --------------------------------------------------- */

/* debugline_t (0x30), from the client's debug-line buffer: ri slot 37
 * (+0x94) is the buffer address, slot 38 (+0x98) the count address. */
typedef struct {
    float start[3];                     /* 0x00 */
    float end[3];                       /* 0x0c */
    float color[4];                     /* 0x18 */
    float width;                        /* 0x28 */
    uint16_t factor;                    /* 0x2c: glLineStipple factor */
    uint16_t pattern;                   /* 0x2e: glLineStipple pattern */
} debugline_t;
typedef char debugline_size[(sizeof(debugline_t) == 0x30) ? 1 : -1];

#define DEBUG_LINES (*(debugline_t **)ri.DebugLines)


/* Alice's GL_State bits used here (tr_backend GL_State: 0x100 depth mask,
 * 0x200 glPolygonMode GL_LINE). */
#define GLS_DEPTHMASK_TRUE 0x100u
#define GLS_POLYMODE_LINE 0x200u

/* Alice: a 24-segment circle of debug lines around org, in the world XY
 * plane when horizontal is set and in the view's right/up plane otherwise.
 * The previous point starts at (0, 0, 0); the first pass only computes the
 * first point. Unlike R_DebugLine, the count is raised before the limit
 * test, so the line that hits the limit stays counted (and unwritten). */
void __cdecl R_DebugCircle(const float *org, float radius, float r, float g, float b, float alpha, int horizontal)
{
    float up[3], right[3], pos[3], prev[3], ang;
    int i, deg;

    if (!ri.DebugLines || !ri.numDebugLines)
        return;
    if (horizontal) {
        up[0] = 1.0f; up[1] = 0.0f; up[2] = 0.0f;
        right[0] = 0.0f; right[1] = 1.0f; right[2] = 0.0f;
    } else {
        right[0] = tr.refdef.viewaxis[1][0]; right[1] = tr.refdef.viewaxis[1][1]; right[2] = tr.refdef.viewaxis[1][2];
        up[0] = tr.refdef.viewaxis[2][0]; up[1] = tr.refdef.viewaxis[2][1]; up[2] = tr.refdef.viewaxis[2][2];
    }
    pos[0] = pos[1] = pos[2] = 0.0f;
    for (i = 0, deg = 0; deg <= 360 * 24; i++, deg += 360) {
        double s, c;
        prev[0] = pos[0]; prev[1] = pos[1]; prev[2] = pos[2];
        ang = (float)((double)(deg / 24) * 3.141592653589793 / 180.0);
        pos[0] = org[0]; pos[1] = org[1]; pos[2] = org[2];
        s = tr_main_sin_scale(ang, radius);
        pos[0] = (float)(up[0] * s + pos[0]);
        pos[1] = (float)(up[1] * s + pos[1]);
        pos[2] = (float)(s * up[2] + pos[2]);
        c = tr_main_cos_scale(ang, radius);
        pos[0] = (float)(right[0] * c + pos[0]);
        pos[1] = (float)(right[1] * c + pos[1]);
        pos[2] = (float)(c * right[2] + pos[2]);
        if (i > 0) {
            debugline_t *line = &DEBUG_LINES[(*ri.numDebugLines)++];
            if (*ri.numDebugLines >= r_numdebuglines->integer) {
                ri.Printf(PRINT_ALL, "R_DebugLine: Exceeded MAX_DEBUG_LINES\n");
                return;
            }
            line->start[0] = prev[0]; line->start[1] = prev[1]; line->start[2] = prev[2];
            line->end[0] = pos[0]; line->end[1] = pos[1]; line->end[2] = pos[2];
            line->color[0] = r; line->color[1] = g; line->color[2] = b; line->color[3] = alpha;
            line->width = 1.0f;
            line->factor = 1;
            line->pattern = 0xffff;
        }
    }
}

void __cdecl R_DebugLine(const float *start, const float *end, float r, float g, float b, float alpha)
{
    debugline_t *line;

    if (!ri.DebugLines || !ri.numDebugLines)
        return;
    if (*ri.numDebugLines >= r_numdebuglines->integer) {
        ri.Printf(PRINT_ALL, "R_DebugLine: Exceeded MAX_DEBUG_LINES\n");
        return;
    }
    line = &DEBUG_LINES[(*ri.numDebugLines)++];
    line->start[0] = start[0]; line->start[1] = start[1]; line->start[2] = start[2];
    line->end[0] = end[0]; line->end[1] = end[1]; line->end[2] = end[2];
    line->factor = 1;
    line->pattern = 0xffff;
    line->color[0] = r; line->color[1] = g; line->color[2] = b; line->color[3] = alpha;
    line->width = 1.0f;
}

/* Alice: draws the client's debug lines as GL_LINES. R_SyncRenderThread
 * takes the GL context (GLimp_Resume); the original releases it with
 * GLimp_Suspend as its last call. */
void __cdecl R_DrawDebugLines(void)
{
    const debugline_t *line;
    float width;
    int factor, pattern, count;

    if (!ri.DebugLines || !ri.numDebugLines || !*ri.numDebugLines)
        return;
    if (tr.refdef.rdflags & RDF_NOWORLDMODEL)
        return;
    if (tr.renderingSkyPortal)
        return;

    R_SyncRenderThread();
    GL_Bind(((void *)(tr.whiteImage)));
    if (r_debuglines_depthmask->integer) {
        GL_State(GLS_POLYMODE_LINE | GLS_DEPTHMASK_TRUE);
        qglDepthRange(0.0, 0.0);
    } else {
        GL_State(GLS_POLYMODE_LINE);
    }
    qglDisableClientState(GL_COLOR_ARRAY);
    qglDisableClientState(GL_TEXTURE_COORD_ARRAY);

    width = 1.0f;
    factor = 4;
    pattern = 0xffff;
    if (r_stipplelines->integer) {
        qglEnable(GL_LINE_STIPPLE);
        qglLineStipple(factor, (unsigned short)pattern);
        qglLineWidth(1.0f);
    }
    qglBegin(GL_LINES);
    count = *ri.numDebugLines;
    line = DEBUG_LINES;
    for (; count > 0; count--, line++) {
        if (r_stipplelines->integer &&
            (!(width == line->width) || factor != line->factor || (uint16_t)pattern != line->pattern)) {
            qglEnd();
            qglLineStipple(line->factor, line->pattern);
            qglLineWidth(line->width);
            qglBegin(GL_LINES);
            width = line->width;
            factor = line->factor;
            pattern = line->pattern;
        }
        qglColor4f(line->color[0], line->color[1], line->color[2], line->color[3]);
        qglVertex3fv(line->start);
        qglVertex3fv(line->end);
    }
    qglEnd();
    if (r_stipplelines->integer) {
        qglDisable(GL_LINE_STIPPLE);
        qglLineStipple(1, 0xffff);
        qglLineWidth(1.0f);
    }
    qglDepthRange(0.0, 1.0);
    GLimp_Suspend();
}

/* ---- culling --------------------------------------------------------------- */

/* Alice: R_CullLocalBox with the box moved by offset (added to
 * tr.or.origin before the axes). Tests the four frustum planes plus
 * tr.viewParms.extraFrustumPlanes. */
int __cdecl R_CullLocalBoxOffset(const float *offset, const float bounds[2][3])
{
    float transformed[8][3], origin[3], v[3], dists[8];
    const float (*axis)[3] = (const float (*)[3])&tr.orientation[3];
    int i, j, anyBack, front, back, numPlanes;

    if (r_nocull->integer)
        return CULL_CLIP;

    origin[0] = (float)((double)offset[0] + tr.orientation[0]);
    origin[1] = (float)((double)offset[1] + tr.orientation[1]);
    origin[2] = (float)((double)offset[2] + tr.orientation[2]);
    for (i = 0; i < 8; i++) {
        float t;
        v[0] = bounds[i & 1][0];
        v[1] = bounds[(i >> 1) & 1][1];
        v[2] = bounds[(i >> 2) & 1][2];
        t = (float)((double)axis[0][0] * v[0] + origin[0]);
        t = (float)((double)axis[1][0] * v[1] + t);
        transformed[i][0] = (float)((double)axis[2][0] * v[2] + t);
        t = (float)((double)axis[0][1] * v[0] + origin[1]);
        t = (float)((double)axis[1][1] * v[1] + t);
        transformed[i][1] = (float)((double)axis[2][1] * v[2] + t);
        t = (float)((double)axis[0][2] * v[0] + origin[2]);
        t = (float)((double)axis[1][2] * v[1] + t);
        transformed[i][2] = (float)((double)axis[2][2] * v[2] + t);
    }

    anyBack = 0;
    numPlanes = tr.view.known.extraFrustumPlanes + 4;
    for (i = 0; i < numPlanes; i++) {
        const frustumPlane_t *frust = &tr.view.known.frustum[i];
        front = back = 0;
        for (j = 0; j < 8; j++) {
            dists[j] = (float)((double)transformed[j][1] * frust->normal[1] + (double)transformed[j][0] * frust->normal[0] +
                               (double)transformed[j][2] * frust->normal[2]);
            if (dists[j] > frust->distance) {
                front = 1;
                if (back)
                    break;
            } else {
                back = 1;
            }
        }
        if (!front)
            return CULL_OUT;
        anyBack |= back;
    }
    return anyBack ? CULL_CLIP : CULL_IN;
}

int __cdecl R_CullLocalBox(const float bounds[2][3])
{
    return R_CullLocalBoxOffset(vec3_origin, bounds);
}

int __cdecl R_CullPointAndRadius(const float *pt, float radius)
{
    int i, numPlanes, mightBeClipped = 0;
    float negRadius;

    if (r_nocull->integer)
        return CULL_CLIP;
    numPlanes = tr.view.known.extraFrustumPlanes + 4;
    negRadius = -radius;
    for (i = 0; i < numPlanes; i++) {
        const frustumPlane_t *frust = &tr.view.known.frustum[i];
        float dist = (float)((double)frust->normal[0] * pt[0] + (double)frust->normal[1] * pt[1] +
                             (double)frust->normal[2] * pt[2] - frust->distance);
        if (dist < negRadius)
            return CULL_OUT;
        if (dist <= radius)
            mightBeClipped = 1;
    }
    return mightBeClipped ? CULL_CLIP : CULL_IN;
}

/* ---- transforms ------------------------------------------------------------ */

void __cdecl R_LocalNormalToWorld(const float *local, float *world)
{
    const float (*axis)[3] = (const float (*)[3])&tr.orientation[3];
    world[0] = (float)((double)local[0] * axis[0][0] + (double)axis[1][0] * local[1] + (double)axis[2][0] * local[2]);
    world[1] = (float)((double)local[0] * axis[0][1] + (double)axis[1][1] * local[1] + (double)axis[2][1] * local[2]);
    world[2] = (float)((double)local[0] * axis[0][2] + (double)axis[1][2] * local[1] + (double)axis[2][2] * local[2]);
}

void __cdecl R_LocalPointToWorld(const float *local, float *world)
{
    const float (*axis)[3] = (const float (*)[3])&tr.orientation[3];
    world[0] = (float)((double)local[0] * axis[0][0] + (double)axis[1][0] * local[1] + (double)axis[2][0] * local[2] + tr.orientation[0]);
    world[1] = (float)((double)local[0] * axis[0][1] + (double)axis[1][1] * local[1] + (double)axis[2][1] * local[2] + tr.orientation[1]);
    world[2] = (float)((double)local[0] * axis[0][2] + (double)axis[1][2] * local[1] + (double)axis[2][2] * local[2] + tr.orientation[2]);
}

void __cdecl R_WorldToLocal(const float *world, float *local)
{
    const float (*axis)[3] = (const float (*)[3])&tr.orientation[3];
    local[0] = (float)((double)world[0] * axis[0][0] + (double)axis[0][1] * world[1] + (double)axis[0][2] * world[2]);
    local[1] = (float)((double)world[0] * axis[1][0] + (double)axis[1][1] * world[1] + (double)axis[1][2] * world[2]);
    local[2] = (float)((double)world[0] * axis[2][0] + (double)axis[2][1] * world[1] + (double)axis[2][2] * world[2]);
}

void __cdecl R_TransformModelToClip(const float *src, const float *modelMatrix, const float *projectionMatrix, float *eye, float *dst)
{
    int i;
    for (i = 0; i < 4; i++)
        eye[i] = (float)((double)modelMatrix[4 + i] * src[1] + (double)src[0] * modelMatrix[i] +
                         (double)modelMatrix[8 + i] * src[2] + modelMatrix[12 + i]);
    for (i = 0; i < 4; i++)
        dst[i] = (float)((double)projectionMatrix[4 + i] * eye[1] + (double)projectionMatrix[i] * eye[0] +
                         (double)projectionMatrix[8 + i] * eye[2] + (double)projectionMatrix[12 + i] * eye[3]);
}

void __cdecl R_TransformClipToWindow(const float *clip, const viewParmsPrefix_t *view, float *normalized, float *window)
{
    normalized[0] = (float)((double)clip[0] / clip[3]);
    normalized[1] = (float)((double)clip[1] / clip[3]);
    normalized[2] = (float)(((double)clip[2] + clip[3]) / ((double)clip[3] + clip[3]));
    window[0] = (float)(((double)normalized[0] + 1.0) * 0.5 * view->viewportWidth);
    window[1] = (float)((1.0 + normalized[1]) * 0.5 * view->viewportHeight);
    window[2] = normalized[2];
    window[0] = (float)(int)((double)window[0] + 0.5);
    window[1] = (float)(int)(0.5 + window[1]);
}

/* out = a * b (4x4). Reads a and b again after each store, as the original
 * does, so out may alias an input. */
void __cdecl myGlMultMatrix(const float *a, const float *b, float *out)
{
    int i;
    for (i = 0; i < 4; i++) {
        out[i * 4 + 0] = (float)((double)a[i * 4 + 0] * b[0] + (double)b[4] * a[i * 4 + 1] + (double)b[8] * a[i * 4 + 2] + (double)b[12] * a[i * 4 + 3]);
        out[i * 4 + 1] = (float)((double)a[i * 4 + 0] * b[1] + (double)a[i * 4 + 1] * b[5] + (double)b[9] * a[i * 4 + 2] + (double)b[13] * a[i * 4 + 3]);
        out[i * 4 + 2] = (float)((double)b[2] * a[i * 4 + 0] + (double)b[6] * a[i * 4 + 1] + (double)b[10] * a[i * 4 + 2] + (double)b[14] * a[i * 4 + 3]);
        out[i * 4 + 3] = (float)((double)b[3] * a[i * 4 + 0] + (double)b[7] * a[i * 4 + 1] + (double)b[11] * a[i * 4 + 2] + (double)b[15] * a[i * 4 + 3]);
    }
}

/* qsortFast, R_AddDrawSurf and SurfIsOffscreen are detoured by
 * _dllmain.cpp; they are kept out of line so every caller in this object
 * goes through the hooked entry, as the original's calls do. */

/* ---- view setup -------------------------------------------------------------- */

/* The id Tech 3 flip from Quake to OpenGL axes (static data). */
static float s_flipMatrix[16] = {
    0, 0, -1, 0,
    -1, 0, 0, 0,
    0, 1, 0, 0,
    0, 0, 0, 1
};

/* SF_ENTITY: the surface type R_AddEntitySurfaces queues for beams and
 * sprites. Public data in the original object. */
int entitySurface = 9;

/* Builds the orientation of an entity for the given view. Entities other
 * than models get viewParms->world. */
void __cdecl R_RotateForEntity(const trRefEntity_t *ent, const viewParmsPrefix_t *viewParms, orientationr_t *orientation)
{
    float glMatrix[16], delta[3], axisLength;

    if (ent->e.reType != RT_MODEL) {
        *orientation = *(const orientationr_t *)(const void *)viewParms->worldOrigin;
        return;
    }

    orientation->origin[0] = ent->e.origin[0]; orientation->origin[1] = ent->e.origin[1]; orientation->origin[2] = ent->e.origin[2];
    memcpy(orientation->axis, ent->e.axis, sizeof(orientation->axis));

    glMatrix[0] = orientation->axis[0][0]; glMatrix[4] = orientation->axis[1][0]; glMatrix[8] = orientation->axis[2][0]; glMatrix[12] = orientation->origin[0];
    glMatrix[1] = orientation->axis[0][1]; glMatrix[5] = orientation->axis[1][1]; glMatrix[9] = orientation->axis[2][1]; glMatrix[13] = orientation->origin[1];
    glMatrix[2] = orientation->axis[0][2]; glMatrix[6] = orientation->axis[1][2]; glMatrix[10] = orientation->axis[2][2]; glMatrix[14] = orientation->origin[2];
    glMatrix[3] = 0.0f; glMatrix[7] = 0.0f; glMatrix[11] = 0.0f; glMatrix[15] = 1.0f;
    myGlMultMatrix(glMatrix, viewParms->worldModelMatrix, orientation->modelMatrix);

    /* the view origin in entity space */
    delta[0] = (float)((double)viewParms->origin[0] - orientation->origin[0]);
    delta[1] = (float)((double)viewParms->origin[1] - orientation->origin[1]);
    delta[2] = (float)((double)viewParms->origin[2] - orientation->origin[2]);

    /* compensate for scale in the axes if necessary */
    if (ent->e.nonNormalizedAxes) {
        float length = VectorLength(ent->e.axis[0]);
        axisLength = length == 0.0f ? 0.0f : (float)(1.0 / length);
    } else {
        axisLength = 1.0f;
    }
    orientation->viewOrigin[0] = (float)(((double)orientation->axis[0][1] * delta[1] + (double)orientation->axis[0][0] * delta[0] +
                                 (double)orientation->axis[0][2] * delta[2]) * axisLength);
    orientation->viewOrigin[1] = (float)(((double)orientation->axis[1][1] * delta[1] + (double)orientation->axis[1][0] * delta[0] +
                                 (double)orientation->axis[1][2] * delta[2]) * axisLength);
    orientation->viewOrigin[2] = (float)(((double)orientation->axis[2][1] * delta[1] + (double)orientation->axis[2][0] * delta[0] +
                                 (double)orientation->axis[2][2] * delta[2]) * axisLength);
}

/* Sets tr.or to the viewer (identity axes, the view origin) and copies it
 * to tr.viewParms.world. */
void __cdecl R_RotateForViewer(void)
{
    float viewerMatrix[16], origin[3], negOrigin2;
    const viewParmsPrefix_t *view = &tr.view.known;

    memset(&TR_OR, 0, sizeof(orientationr_t));
    TR_OR.axis[0][0] = 1.0f;
    TR_OR.axis[1][1] = 1.0f;
    TR_OR.axis[2][2] = 1.0f;
    origin[0] = TR_OR.viewOrigin[0] = view->origin[0];
    origin[1] = TR_OR.viewOrigin[1] = view->origin[1];
    origin[2] = TR_OR.viewOrigin[2] = view->origin[2];

    /* transform by the camera placement */
    negOrigin2 = -origin[2];
    viewerMatrix[0] = view->axis[0][0];
    viewerMatrix[4] = view->axis[0][1];
    viewerMatrix[8] = view->axis[0][2];
    viewerMatrix[12] = (float)((double)negOrigin2 * viewerMatrix[8] - ((double)viewerMatrix[4] * origin[1] + (double)viewerMatrix[0] * origin[0]));
    viewerMatrix[1] = view->axis[1][0];
    viewerMatrix[5] = view->axis[1][1];
    viewerMatrix[9] = view->axis[1][2];
    viewerMatrix[13] = (float)((double)negOrigin2 * viewerMatrix[9] - ((double)viewerMatrix[5] * origin[1] + (double)viewerMatrix[1] * origin[0]));
    viewerMatrix[2] = view->axis[2][0];
    viewerMatrix[6] = view->axis[2][1];
    viewerMatrix[10] = view->axis[2][2];
    viewerMatrix[14] = (float)((double)negOrigin2 * viewerMatrix[10] - ((double)origin[0] * viewerMatrix[2] + (double)origin[1] * viewerMatrix[6]));
    viewerMatrix[3] = 0.0f; viewerMatrix[7] = 0.0f; viewerMatrix[11] = 0.0f; viewerMatrix[15] = 1.0f;

    /* convert from our coordinate system (looking down X) to OpenGL's
     * (looking down -Z) */
    myGlMultMatrix(viewerMatrix, s_flipMatrix, TR_OR.modelMatrix);

    memcpy(tr.view.known.worldOrigin, &TR_OR, sizeof(orientationr_t));
}

/* zFar from the farthest corner of the visible world bounds (2048 without
 * a world). */
static void SetFarClip(void)
{
    viewParmsPrefix_t *view = &tr.view.known;
    float farthestCornerDistance = 0.0f, v[3], vecTo[3], distance;
    int i;

    if (tr.refdef.rdflags & RDF_NOWORLDMODEL) {
        view->zFar = 2048.0f;
        return;
    }
    for (i = 0; i < 8; i++) {
        v[0] = (i & 1) ? view->visBounds[0][0] : view->visBounds[1][0];
        v[1] = (i & 2) ? view->visBounds[0][1] : view->visBounds[1][1];
        v[2] = (i & 4) ? view->visBounds[0][2] : view->visBounds[1][2];
        vecTo[0] = (float)((double)v[0] - view->origin[0]);
        vecTo[1] = (float)((double)v[1] - view->origin[1]);
        vecTo[2] = (float)((double)v[2] - view->origin[2]);
        distance = (float)((double)vecTo[1] * vecTo[1] + (double)vecTo[0] * vecTo[0] + (double)vecTo[2] * vecTo[2]);
        if (distance > farthestCornerDistance)
            farthestCornerDistance = distance;
    }
    view->zFar = (float)sqrt((double)farthestCornerDistance);
}

void __cdecl R_SetupProjection(void)
{
    float *projectionMatrix = tr.view.known.projectionMatrix;
    float xmin, xmax, ymin, ymax, width, height, depth, zNear, zFar;

    /* set the projection matrix with the minimum zfar */
    SetFarClip();
    zNear = r_znear->value;
    zFar = tr.view.known.zFar;

    ymax = (float)tr_main_tan_scale(tr.refdef.fov_y, zNear);
    ymin = -ymax;
    xmax = (float)tr_main_tan_scale(tr.refdef.fov_x, zNear);
    xmin = -xmax;
    width = (float)((double)xmax - xmin);
    height = (float)((double)ymax - ymin);
    depth = (float)((double)zFar - zNear);

    projectionMatrix[0] = (float)(2.0 * zNear / width);
    projectionMatrix[4] = 0.0f;
    projectionMatrix[8] = (float)(((double)xmax + xmin) / width);
    projectionMatrix[12] = 0.0f;
    projectionMatrix[1] = 0.0f;
    projectionMatrix[5] = (float)(2.0 * zNear / height);
    projectionMatrix[9] = (float)(((double)ymax + ymin) / height);
    projectionMatrix[13] = 0.0f;
    projectionMatrix[2] = 0.0f;
    projectionMatrix[6] = 0.0f;
    projectionMatrix[10] = (float)-(((double)zFar + zNear) / depth);
    projectionMatrix[14] = (float)((double)zFar * -2.0 * zNear / depth);
    projectionMatrix[3] = 0.0f;
    projectionMatrix[7] = 0.0f;
    projectionMatrix[11] = -1.0f;
    projectionMatrix[15] = 0.0f;
}

#define FRUSTUM_PLANE(p) ((cplane_t *)(void *)(p))

/* The four side planes of the view frustum and, when r_farplane is set
 * (Alice), the far plane frustum[4] with its depth fog. */
void __cdecl R_SetupFrustum(void)
{
    viewParms_t *view = &tr.view;
    frustumPlane_t *frustum = view->known.frustum;
    float ang, xs, xc, negXc, t[3], point[3], color[4];
    int i, k;

    ang = (float)((double)view->known.fovX / 180.0 * 3.141592653589793 * 0.5);
    xs = tr_main_sinf(ang);
    xc = tr_main_cosf(ang);
    for (k = 0; k < 3; k++) {
        t[k] = (float)((double)view->known.axis[0][k] * xs);
        frustum[0].normal[k] = t[k];
    }
    for (k = 0; k < 3; k++)
        frustum[0].normal[k] = (float)((double)view->known.axis[1][k] * xc + frustum[0].normal[k]);
    negXc = -xc;
    for (k = 0; k < 3; k++)
        frustum[1].normal[k] = (float)((double)negXc * view->known.axis[1][k] + t[k]);

    ang = (float)((double)view->known.fovY / 180.0 * 3.141592653589793 * 0.5);
    xs = tr_main_sinf(ang);
    xc = tr_main_cosf(ang);
    for (k = 0; k < 3; k++) {
        t[k] = (float)((double)view->known.axis[0][k] * xs);
        frustum[2].normal[k] = t[k];
    }
    for (k = 0; k < 3; k++)
        frustum[2].normal[k] = (float)((double)view->known.axis[2][k] * xc + frustum[2].normal[k]);
    negXc = -xc;
    for (k = 0; k < 3; k++)
        frustum[3].normal[k] = (float)((double)negXc * view->known.axis[2][k] + t[k]);

    for (i = 0; i < 4; i++) {
        FRUSTUM_PLANE(&frustum[i])->type = PLANE_NON_AXIAL;
        frustum[i].distance = (float)((double)frustum[i].normal[1] * view->known.origin[1] + (double)frustum[i].normal[0] * view->known.origin[0] +
                                      (double)frustum[i].normal[2] * view->known.origin[2]);
        SetPlaneSignbits((cplane_t *)FRUSTUM_PLANE(&frustum[i]));
    }

    if (tr.renderingSkyPortal) {
        view->known.fogEnabled = 0;
        view->known.extraFrustumPlanes = 0;
        view->farplane_distance = 0.0f;
        return;
    }

    if (r_farplane->integer) {
        view->farplane_distance = r_farplane->value;
        if (r_farplane_pulse->value != 0.0f) {
            float phase = (float)(1.0 / r_farplane_pulseFrequency->value * backEnd.refdef.floatTime * 1024.0);
            int index = myftol(phase);
            view->farplane_distance = (float)((double)view->farplane_distance -
                                              ((double)tr.sinTable[index & FUNCTABLE_MASK] * 0.5 + 0.5) * r_farplane_pulse->value);
        }
        sscanf(r_farplane_color->string, "%f %f %f", &view->farplane_color[0], &view->farplane_color[1], &view->farplane_color[2]);
        view->farplane_cull = r_farplane_nocull->integer == 0;
    }

    if (view->farplane_distance == 0.0f) {
        view->known.fogEnabled = 0;
        view->known.extraFrustumPlanes = 0;
        return;
    }

    view->known.fogLen = view->farplane_distance;
    view->known.fogOolen = (float)(1.0 / view->farplane_distance);
    view->known.fogColor[0] = view->farplane_color[0];
    view->known.fogColor[1] = view->farplane_color[1];
    view->known.fogColor[2] = view->farplane_color[2];
    view->known.fogColorInt = ColorBytes3(view->known.fogColor[0], view->known.fogColor[1], view->known.fogColor[2]);
    view->known.fogTcScale = 1.0f;

    /* the far plane, facing the viewer at farplane_distance */
    FRUSTUM_PLANE(&frustum[4])->type = PLANE_NON_AXIAL;
    for (k = 0; k < 3; k++)
        point[k] = (float)((double)view->known.axis[0][k] * view->farplane_distance + view->known.origin[k]);
    for (k = 0; k < 3; k++)
        frustum[4].normal[k] = (float)(view->known.axis[0][k] * -1.0);
    frustum[4].distance = (float)((double)frustum[4].normal[1] * point[1] + (double)frustum[4].normal[0] * point[0] +
                                  (double)frustum[4].normal[2] * point[2]);
    SetPlaneSignbits((cplane_t *)FRUSTUM_PLANE(&frustum[4]));

    view->known.extraFrustumPlanes = view->farplane_cull;
    view->known.fogEnabled = r_farplane_nofog->integer == 0;
    if (!r_farplane_nofog->integer) {
        qglFogf(GL_FOG_END, view->farplane_distance);
        for (k = 0; k < 3; k++)
            color[k] = (float)((double)tr.identityLight * view->farplane_color[k]);
        color[3] = 1.0f;
        qglFogfv(GL_FOG_COLOR, color);
    }
}

/* ---- portals and mirrors ------------------------------------------------- */

/* orientation_t comes from game/q_shared.h */
typedef char orientation_size[(sizeof(orientation_t) == 0x30) ? 1 : -1];

/* drawSurf_t: the packed sort key and the surface address. */
typedef drawSurf_t drawSurf_t;


void __cdecl R_MirrorPoint(const float *in, const orientation_t *surface, const orientation_t *camera, float *out)
{
    float local[3], transformed[3], d;
    int i, k;

    for (k = 0; k < 3; k++)
        local[k] = (float)((double)in[k] - surface->origin[k]);
    transformed[0] = transformed[1] = transformed[2] = 0.0f;
    for (i = 0; i < 3; i++) {
        d = (float)((double)surface->axis[i][1] * local[1] + (double)surface->axis[i][0] * local[0] +
                    (double)surface->axis[i][2] * local[2]);
        for (k = 0; k < 3; k++)
            transformed[k] = (float)((double)camera->axis[i][k] * d + transformed[k]);
    }
    for (k = 0; k < 3; k++)
        out[k] = (float)((double)camera->origin[k] + transformed[k]);
}

/* out is cleared before in is read, as in the original (in must not
 * alias out). */
void __cdecl R_MirrorVector(const float *in, const orientation_t *surface, const orientation_t *camera, float *out)
{
    float d;
    int i, k;

    out[0] = out[1] = out[2] = 0.0f;
    for (i = 0; i < 3; i++) {
        d = (float)((double)surface->axis[i][1] * in[1] + (double)surface->axis[i][0] * in[0] +
                    (double)surface->axis[i][2] * in[2]);
        for (k = 0; k < 3; k++)
            out[k] = (float)((double)camera->axis[i][k] * d + out[k]);
    }
}

/* Alice handles faces and triangle surfaces; anything else (and NULL)
 * gives the plane (1, 0, 0), 0. Triangle planes keep their old type and
 * signbits. */
void __cdecl R_PlaneForSurface(const int32_t *surfType, cplane_t *plane)
{
    if (surfType) {
        if (*surfType == SF_FACE) {
            *plane = ((const srfSurfaceFace_t *)(const void *)surfType)->plane;
            return;
        }
        if (*surfType == SF_TRIANGLES) {
            const srfTriangles_t *tri = (const srfTriangles_t *)(const void *)surfType;
            const int32_t *indexes = ((const int32_t *)(tri->indexes));
            const drawVert_t *verts = ((const drawVert_t *)(tri->verts));
            float plane4[4];
            PlaneFromPoints(plane4, verts[indexes[0]].xyz, verts[indexes[1]].xyz, verts[indexes[2]].xyz);
            plane->normal[0] = plane4[0];
            plane->normal[1] = plane4[1];
            plane->normal[2] = plane4[2];
            plane->dist = plane4[3];
            return;
        }
    }
    plane->normal[1] = 0.0f;
    plane->normal[2] = 0.0f;
    plane->dist = 0.0f;
    plane->type = 0;
    plane->signbits = 0;
    plane->pad[0] = plane->pad[1] = 0;
    plane->normal[0] = 1.0f;
}

/* entityNum is the entity whose surface is the portal. Alice builds the
 * surface axes before rotating them for an entity (OpenMoHAA order),
 * matches portal entities against the plane within 64 units, and takes the
 * camera origin and pvsOrigin from the portal entity's oldorigin.
 * skinNum > 0 rotates the camera by that many degrees; -1 and -2 rotate it
 * by +-(time % 3600) / 10; other negative values rotate it by the last
 * plane distance computed (the original reuses that variable). */
int __cdecl R_GetPortalOrientations(const drawSurf_t *drawSurf, int entityNum, orientation_t *surface, orientation_t *camera,
                                    float *pvsOrigin, int *mirror)
{
    cplane_t originalPlane, plane;
    float transformed[3], d = 0.0f, negD;
    int i;

    R_PlaneForSurface(((const int32_t *)(drawSurf->surface)), &originalPlane);
    surface->axis[0][0] = originalPlane.normal[0];
    surface->axis[0][1] = originalPlane.normal[1];
    surface->axis[0][2] = originalPlane.normal[2];
    PerpendicularVector(surface->axis[1], surface->axis[0]);
    CrossProduct(surface->axis[0], surface->axis[1], surface->axis[2]);

    if (entityNum != ENTITYNUM_WORLD) {
        const orientationr_t *or = &TR_OR;
        tr.currentEntityNum = entityNum;
        tr.currentEntity = tr.refdef.entities + (uint32_t)entityNum * sizeof(trRefEntity_t);
        R_RotateForEntity(((const trRefEntity_t *)(tr.currentEntity)), &tr.view.known, &TR_OR);

        /* rotate the plane, but keep the non-rotated version for matching
         * against the portalSurface entities */
        R_LocalNormalToWorld(originalPlane.normal, plane.normal);
        plane.dist = (float)((double)or->origin[1] * plane.normal[1] + (double)or->origin[0] * plane.normal[0] +
                             (double)or->origin[2] * plane.normal[2] + originalPlane.dist);
        /* translate the original plane */
        originalPlane.dist = (float)((double)originalPlane.dist + ((double)or->origin[1] * originalPlane.normal[1] +
                                     (double)or->origin[0] * originalPlane.normal[0] + (double)or->origin[2] * originalPlane.normal[2]));
        surface->axis[0][0] = plane.normal[0];
        surface->axis[0][1] = plane.normal[1];
        surface->axis[0][2] = plane.normal[2];
        transformed[0] = surface->axis[1][0]; transformed[1] = surface->axis[1][1]; transformed[2] = surface->axis[1][2];
        R_LocalNormalToWorld(transformed, surface->axis[1]);
        transformed[0] = surface->axis[2][0]; transformed[1] = surface->axis[2][1]; transformed[2] = surface->axis[2][2];
        R_LocalNormalToWorld(transformed, surface->axis[2]);
    } else {
        plane = originalPlane;
    }

    /* locate the portal entity closest to this plane */
    for (i = 0; i < tr.refdef.num_entities; i++) {
        const trRefEntity_t *e = ((const trRefEntity_t *)(tr.refdef.entities)) + i;
        if (e->e.reType != RT_PORTALSURFACE)
            continue;
        d = (float)((double)e->e.origin[1] * originalPlane.normal[1] + (double)e->e.origin[0] * originalPlane.normal[0] +
                    (double)e->e.origin[2] * originalPlane.normal[2] - originalPlane.dist);
        if (d > 64.0f || d < -64.0f)
            continue;

        /* get the pvsOrigin from the entity */
        pvsOrigin[0] = e->e.oldorigin[0];
        pvsOrigin[1] = e->e.oldorigin[1];
        pvsOrigin[2] = e->e.oldorigin[2];

        /* if the entity is just a mirror, don't use as a camera point */
        if (e->e.oldorigin[0] == e->e.origin[0] && e->e.oldorigin[1] == e->e.origin[1] && e->e.oldorigin[2] == e->e.origin[2]) {
            surface->origin[0] = (float)((double)plane.dist * plane.normal[0]);
            surface->origin[1] = (float)((double)plane.dist * plane.normal[1]);
            surface->origin[2] = (float)((double)plane.dist * plane.normal[2]);
            camera->origin[0] = surface->origin[0];
            camera->origin[1] = surface->origin[1];
            camera->origin[2] = surface->origin[2];
            camera->axis[0][0] = (float)((double)vec3_origin[0] - surface->axis[0][0]);
            camera->axis[0][1] = (float)((double)vec3_origin[1] - surface->axis[0][1]);
            camera->axis[0][2] = (float)((double)vec3_origin[2] - surface->axis[0][2]);
            memcpy(camera->axis[1], surface->axis[1], sizeof(camera->axis[1]));
            memcpy(camera->axis[2], surface->axis[2], sizeof(camera->axis[2]));
            *mirror = 1;
            return 1;
        }

        /* project the origin onto the surface plane to get an origin
         * point we can rotate around */
        d = (float)((double)e->e.origin[0] * plane.normal[0] + (double)e->e.origin[1] * plane.normal[1] +
                    (double)e->e.origin[2] * plane.normal[2] - plane.dist);
        negD = -d;
        surface->origin[0] = (float)((double)negD * surface->axis[0][0] + e->e.origin[0]);
        surface->origin[1] = (float)((double)negD * surface->axis[0][1] + e->e.origin[1]);
        surface->origin[2] = (float)((double)negD * surface->axis[0][2] + e->e.origin[2]);

        /* now get the camera origin and orientation */
        camera->origin[0] = e->e.oldorigin[0];
        camera->origin[1] = e->e.oldorigin[1];
        camera->origin[2] = e->e.oldorigin[2];
        AxisCopy((vec3_t *)e->e.axis, camera->axis);
        for (i = 0; i < 3; i++)
            camera->axis[0][i] = (float)((double)vec3_origin[i] - camera->axis[0][i]);
        for (i = 0; i < 3; i++)
            camera->axis[1][i] = (float)((double)vec3_origin[i] - camera->axis[1][i]);

        /* optionally rotate */
        if (e->e.skinNum == 0) {
            *mirror = 0;
            return 1;
        }
        if (e->e.skinNum > 0) {
            d = (float)e->e.skinNum;
        } else if (e->e.skinNum == -1) {
            d = (float)((tr.refdef.time % 3600) / 10.0);
        } else if (e->e.skinNum == -2) {
            d = (float)((tr.refdef.time % 3600) / -10.0);
        }
        transformed[0] = camera->axis[1][0]; transformed[1] = camera->axis[1][1]; transformed[2] = camera->axis[1][2];
        RotatePointAroundVector(camera->axis[1], camera->axis[0], transformed, d);
        CrossProduct(camera->axis[0], camera->axis[1], camera->axis[2]);
        *mirror = 0;
        return 1;
    }
    return 0;
}

/* Alice: only brush-model faces can be portals. Returns 1 when every point
 * is outside one frustum side, when no triangle faces the viewer, or (with
 * a positive shader->fDistRange) when the nearest index point is farther
 * than that range. */
__declspec(noinline) int __cdecl SurfIsOffscreen(const srfSurfaceFace_t *face, const shader_t *shader, int entityNum)
{
    orientationr_t or;
    float shortest = 100000.0f, eye[4], clip[4], normal[3];
    uint32_t pointAnd = 0xffffffffu;
    int i, j, numTriangles, useRange;
    const int32_t *indexes;

    if (face->surfaceType != SF_FACE) {
        ri.Printf(PRINT_WARNING, "WARNING: SurfIsOffscreen called on non-bmodel!\n");
        return 0;
    }
    if (entityNum != ENTITYNUM_WORLD)
        R_RotateForEntity(((const trRefEntity_t *)(tr.refdef.entities)) + entityNum, &tr.view.known, &or);
    else
        memcpy(&or, tr.view.known.worldOrigin, sizeof(or));

    for (i = 0; i < face->numPoints; i++) {
        uint32_t pointFlags = 0;
        R_TransformModelToClip(face->points[i], or.modelMatrix, tr.view.known.projectionMatrix, eye, clip);
        for (j = 0; j < 3; j++) {
            if (clip[j] >= clip[3])
                pointFlags |= 1u << (j * 2);
            else if (clip[j] <= -clip[3])
                pointFlags |= 1u << (j * 2 + 1);
        }
        pointAnd &= pointFlags;
    }
    /* trivially reject */
    if (pointAnd)
        return 1;

    useRange = !(shader->fDistRange <= 0.0f);
    numTriangles = face->numIndices / 3;
    indexes = (const int32_t *)(const void *)((const uint8_t *)face + face->ofsIndices);
    for (i = 0; i < face->numIndices; i += 3) {
        const float *p = face->points[indexes[i]];
        normal[0] = (float)((double)p[0] - or.viewOrigin[0]);
        normal[1] = (float)((double)p[1] - or.viewOrigin[1]);
        normal[2] = (float)((double)p[2] - or.viewOrigin[2]);
        if (useRange) {
            float len = VectorLength(normal);
            if (len < shortest)
                shortest = len;
        }
        if ((double)face->plane.normal[0] * normal[0] + (double)face->plane.normal[1] * normal[1] +
            (double)face->plane.normal[2] * normal[2] >= 0.0)
            numTriangles--;
    }
    if (!numTriangles)
        return 1;
    if (useRange && shortest > shader->fDistRange)
        return 1;
    return 0;
}

/* ---- draw surfaces ------------------------------------------------------------- */

/* Model types (modtype_t as R_AddEntitySurfaces dispatches them), sort
 * values and limits used here. RF_* and RT_* come from the shared API
 * header. */
#define RF_PORTAL_OR_DUAL ((int)RF_PORTALENTITY | (int)RF_DUALENTITY)
enum { MOD_SPRITE_OR_NONE = 6 };
enum { DRAWSURF_MASK = MAX_DRAWSURFS - 1, QSORT_SHIFT = 22, QSORT_ENTITYNUM_SHIFT = 12,
       QSORT_FOGNUM_SHIFT = 3 };
#define GLS_SRCBLEND_ONE 0x2u
#define GLS_DSTBLEND_ONE 0x20u

#define REFDEF_ENTITIES ((trRefEntity_t *)(tr.refdef.entities))
#define SORTED_SHADER(sort) ((shader_t *)(tr.sortedShaders[(sort) >> QSORT_SHIFT]))

/* Alice: the fog volume around a point and radius (beams and sprites). */
int __cdecl R_SpriteFogNum(const float *origin, float radius)
{
    const world_t *world;
    const fog_t *fog;
    int i, j;

    if (tr.refdef.rdflags & RDF_NOWORLDMODEL)
        return 0;
    if (tr.renderingSkyPortal)
        return 0;
    world = ((const world_t *)(tr.world));
    for (i = 1; i < world->numfogs; i++) {
        fog = ((const fog_t *)(world->fogs)) + i;
        for (j = 0; j < 3; j++) {
            if ((double)origin[j] - radius >= fog->bounds[1][j])
                break;
            if ((double)origin[j] + radius <= fog->bounds[0][j])
                break;
        }
        if (j == 3)
            return i;
    }
    return 0;
}

#define STABLE_QSORTFAST 1

#if STABLE_QSORTFAST
/* Makes the qsort draw-surface order stable. The original qsortFast
 * compared only the sort key, so surfaces with equal keys came out
 * in an order that changed from frame to frame. The surface address
 * is a deterministic second key: it is fixed for a loaded map. */
static int __cdecl compare_draw_surfs(const void *left, const void *right)
{
    const drawSurf_t *s1 = (const drawSurf_t *)left;
    const drawSurf_t *s2 = (const drawSurf_t *)right;

    if (s1->sort < s2->sort)
        return -1;
    if (s1->sort > s2->sort)
        return 1;
    if (s1->surface < s2->surface)
        return -1;
    if (s1->surface > s2->surface)
        return 1;
    return 0;
}

/* Sorts num 8-byte draw surfaces by sort key, then surface address. width
 * is kept from the original signature; every caller passes
 * sizeof(drawSurf_t). */
void __cdecl qsortFast(void *base, unsigned num, unsigned width)
{
    if (!base || num < 2 || width != sizeof(drawSurf_t))
        return;
    qsort(base, num, sizeof(drawSurf_t), compare_draw_surfs);
}

#else

/* Selection sort for short runs; the original passes lo/hi in registers. */
static void shortsort(drawSurf_t *lo, drawSurf_t *hi)
{
    drawSurf_t *p, *max, tmp;

    while (hi > lo) {
        max = lo;
        for (p = lo + 1; p <= hi; p++) {
            if (p->sort > max->sort)
                max = p;
        }
        tmp = *max;
        *max = *hi;
        *hi = tmp;
        hi--;
    }
}

/* The id Tech 3 qsortFast: an iterative quicksort of 8-byte draw surfaces
 * by their unsigned sort key, with insertion of runs of at most 8 by
 * shortsort. width only sets the stride; elements are swapped as 8 bytes. */
__declspec(noinline) void __cdecl qsortFast(void *base, unsigned num, unsigned width)
{
    char *lo, *hi, *mid, *loguy, *higuy;
    char *lostk[30], *histk[30];
    unsigned size;
    int stkptr;
    drawSurf_t tmp;

#define SWAP_DRAWSURF(a, b) (tmp = *(drawSurf_t *)(void *)(a), *(drawSurf_t *)(void *)(a) = *(drawSurf_t *)(void *)(b), \
                             *(drawSurf_t *)(void *)(b) = tmp)
#define SORT_KEY(p) (*(const uint32_t *)(const void *)(p))
    if (num < 2 || width == 0)
        return;
    stkptr = 0;
    lo = (char *)base;
    hi = (char *)base + width * (num - 1);

recurse:
    size = (unsigned)(hi - lo) / width + 1;
    if (size <= 8) {
        shortsort((drawSurf_t *)(void *)lo, (drawSurf_t *)(void *)hi);
    } else {
        mid = lo + (size / 2) * width;
        SWAP_DRAWSURF(mid, lo);
        loguy = lo;
        higuy = hi + width;
        for (;;) {
            do {
                loguy += width;
            } while (loguy <= hi && SORT_KEY(loguy) <= SORT_KEY(lo));
            do {
                higuy -= width;
            } while (higuy > lo && SORT_KEY(higuy) >= SORT_KEY(lo));
            if (higuy < loguy)
                break;
            SWAP_DRAWSURF(loguy, higuy);
        }
        SWAP_DRAWSURF(lo, higuy);

        if (higuy - 1 - lo >= hi - loguy) {
            if (lo + width < higuy) {
                lostk[stkptr] = lo;
                histk[stkptr] = higuy - width;
                ++stkptr;
            }
            if (loguy < hi) {
                lo = loguy;
                goto recurse;
            }
        } else {
            if (loguy < hi) {
                lostk[stkptr] = loguy;
                histk[stkptr] = hi;
                ++stkptr;
            }
            if (lo + width < higuy) {
                hi = higuy - width;
                goto recurse;
            }
        }
    }
    --stkptr;
    if (stkptr >= 0) {
        lo = lostk[stkptr];
        hi = histk[stkptr];
        goto recurse;
    }
#undef SWAP_DRAWSURF
#undef SORT_KEY
}

#endif

/* sort = sortedIndex << 22 | entityNum << 12 | fogIndex << 3 | dlightMap */
__declspec(noinline) void __cdecl R_AddDrawSurf(void *surface, const shader_t *shader, int fogIndex, int dlightMap)
{
    drawSurf_t *drawSurfs = ((drawSurf_t *)(tr.refdef.drawSurfs));
    int index = tr.refdef.numDrawSurfs & DRAWSURF_MASK;

    drawSurfs[index].sort = ((((uint32_t)shader->sortedIndex << 19) | (uint32_t)fogIndex) << QSORT_FOGNUM_SHIFT) |
                            ((uint32_t)dlightMap & 3) | (uint32_t)tr.shiftedEntityNum;
    drawSurfs[index].surface = surface;
    tr.refdef.numDrawSurfs++;
}

/* Alice: sprite surfaces sort back to front: the low bits are 2^28 minus
 * the squared view distance (clamped to 2^28), truncated. */
void __cdecl R_AddSpriteSurf(void *surface, const shader_t *shader, float zDistance)
{
    drawSurf_t *spriteSurfs = ((drawSurf_t *)(tr.refdef.spriteSurfs));
    int index = tr.refdef.numSpriteSurfs & DRAWSURF_MASK;

    if (zDistance > 268435456.0f)
        zDistance = 268435456.0f;
    spriteSurfs[index].sort = (uint32_t)(int64_t)(268435456.0 - zDistance) | ((uint32_t)shader->sortedIndex << QSORT_SHIFT);
    spriteSurfs[index].surface = surface;
    tr.refdef.numSpriteSurfs++;
}

void __cdecl R_DecomposeSort(unsigned sort, int *entityNum, shader_t **shader, int *fogNum, int *dlightMap)
{
    *fogNum = (sort >> QSORT_FOGNUM_SHIFT) & 31;
    *shader = SORTED_SHADER(sort);
    *entityNum = (sort >> QSORT_ENTITYNUM_SHIFT) & 1023;
    *dlightMap = sort & 3;
}

/* Alice's view filters: first-person entities are skipped in portal
 * views, sky entities are drawn only in the sky portal (and only there),
 * and portal views draw only RF_PORTALENTITY/dual entities while normal
 * views skip RF_PORTALENTITY ones. */
static int R_SkipForView(int renderfx, int isPortal)
{
    if (tr.renderingSkyPortal) {
        if (!(renderfx & RF_SKYENTITY))
            return 1;
    } else if (renderfx & RF_SKYENTITY) {
        return 1;
    }
    if (isPortal)
        return !(renderfx & RF_PORTAL_OR_DUAL);
    return (renderfx & RF_PORTALENTITY) != 0;
}

void __cdecl R_AddEntitySurfaces(void)
{
    trRefEntity_t *ent;
    shader_t *shader;
    int isPortal, renderfx;

    if (!r_drawentities->integer)
        return;

    for (tr.currentEntityNum = 0; tr.currentEntityNum < tr.refdef.num_entities; tr.currentEntityNum++) {
        ent = REFDEF_ENTITIES + tr.currentEntityNum;
        tr.currentEntity = ent;
        ent->needDlights = 0;
        tr.shiftedEntityNum = tr.currentEntityNum << QSORT_ENTITYNUM_SHIFT;
        isPortal = tr.view.known.isPortal;
        renderfx = ent->e.renderfx;
        if ((renderfx & RF_FIRST_PERSON) && isPortal)
            continue;
        if (R_SkipForView(renderfx, isPortal))
            continue;

        switch (ent->e.reType) {
        case RT_MODEL: {
            model_t *model;
            R_RotateForEntity(ent, &tr.view.known, &TR_OR);
            model = R_GetModelByHandle(ent->e.hModel);
            tr.currentModel = model;
            if (!model) {
                R_AddDrawSurf(&entitySurface, ((shader_t *)(tr.defaultShader)), 0, 0);
                break;
            }
            switch (model->type) {
            case MOD_BAD:
                /* the custom shader is looked up but the default one is
                 * queued, as in the original */
                if ((ent->e.renderfx & RF_THIRD_PERSON) && !tr.view.known.isPortal)
                    break;
                R_GetShaderByHandle(ent->e.customShader);
                R_AddDrawSurf(&entitySurface, ((shader_t *)(tr.defaultShader)), 0, 0);
                break;
            case MOD_BRUSH:
                R_AddBrushModelSurfaces(ent);
                break;
            case MOD_MESH:
                R_AddMD3Surfaces(ent);
                break;
            case MOD_ANIM:
                R_AddAnimSurfaces(ent);
                break;
            case MOD_TIKI:
                R_AddTikiSurfaces(ent);
                break;
            case MOD_SPRITE_OR_NONE:
                break;
            default:
                ri.Error(ERR_DROP, "R_AddEntitySurfaces: Bad modeltype");
                break;
            }
            break;
        }
        case RT_SPRITE: {
            model_t *model;
            ri.Error(ERR_DROP, "R_AddEntitySurfaces: Sprite being added to entities, should be added to sprite list");
            model = R_GetModelByHandle(ent->e.hModel);
            tr.currentModel = model;
            if (!model) {
                shader = R_GetShaderByHandle(ent->e.customShader);
                R_AddDrawSurf(&entitySurface, shader, R_SpriteFogNum(ent->e.origin, ent->e.radius), 0);
                /* Deliberate: the original goes on to read the sprite
                 * shader of this NULL model (after ri.Error, which does not
                 * return in the game); the C stops here. */
                model = ((model_t *)(tr.currentModel));
                if (!model)
                    break;
            }
            R_AddDrawSurf(&entitySurface, ((shader_t *)(((sprite_t *)(model->sprite))->shader)),
                          R_SpriteFogNum(ent->e.origin, ent->e.radius), 0);
            break;
        }
        case RT_BEAM: case RT_RAIL_CORE: case RT_RAIL_RINGS: case RT_LIGHTNING:
            /* beams, rails and lightning */
            if ((ent->e.renderfx & RF_THIRD_PERSON) && !tr.view.known.isPortal)
                break;
            shader = R_GetShaderByHandle(ent->e.customShader);
            R_AddDrawSurf(&entitySurface, shader, R_SpriteFogNum(ent->e.origin, ent->e.radius), 0);
            break;
        case RT_PORTALSURFACE:
            break;
        default:
            ri.Error(ERR_DROP, "R_AddEntitySurfaces: Bad reType");
            break;
        }
    }
}

/* Alice: sprites from tr.refdef.sprites, sorted by distance to the view. */
void __cdecl R_AddSpriteSurfaces(void)
{
    refSprite_t *spr;
    model_t *model;
    const sprite_t *sprite;
    float radius, delta[3], dist2;

    if (!r_drawsprites->integer)
        return;

    for (tr.currentSpriteNum = 0; tr.currentSpriteNum < tr.refdef.num_sprites; tr.currentSpriteNum++) {
        spr = ((refSprite_t *)(tr.refdef.sprites)) + tr.currentSpriteNum;
        if ((spr->renderfx & RF_THIRD_PERSON) && !tr.view.known.isPortal)
            continue;
        if (R_SkipForView(spr->renderfx, tr.view.known.isPortal))
            continue;
        tr.currentEntityNum = ENTITYNUM_WORLD;
        tr.shiftedEntityNum = ENTITYNUM_WORLD << QSORT_ENTITYNUM_SHIFT;
        model = R_GetModelByHandle(spr->hModel);
        tr.currentModel = model;
        if (!model || !model->sprite)
            continue;
        sprite = ((const sprite_t *)(model->sprite));
        radius = (float)((double)sprite->scale * sprite->width * spr->scale);
        spr->fogNum = R_SpriteFogNum(spr->origin, radius);
        sprite = ((const sprite_t *)(((model_t *)(tr.currentModel))->sprite));
        spr->shaderNum = ((shader_t *)(sprite->shader))->sortedIndex;
        delta[0] = (float)((double)spr->origin[0] - tr.refdef.vieworg[0]);
        delta[1] = (float)((double)spr->origin[1] - tr.refdef.vieworg[1]);
        delta[2] = (float)((double)spr->origin[2] - tr.refdef.vieworg[2]);
        dist2 = (float)((double)delta[1] * delta[1] + (double)delta[0] * delta[0] + (double)delta[2] * delta[2]);
        R_AddSpriteSurf(spr, ((shader_t *)(sprite->shader)), dist2);
    }
}

void __cdecl R_GenerateDrawSurfs(void)
{
    R_AddWorldSurfaces();
    if (!(tr.refdef.rdflags & RDF_NOWORLDMODEL))
        R_AddSwipeSurfaces();
    R_AddPolygonSurfaces();
    /* the far clip uses the world bounds the world surfaces produced */
    R_SetupProjection();
    R_AddEntitySurfaces();
    R_AddSpriteSurfaces();
}

/* Draws a polygon for r_debugSurface (filled, then a white outline). */
void __cdecl R_DebugPolygon(int color, int numPoints, float *points)
{
    int i;

    GL_State(GLS_SRCBLEND_ONE | GLS_DSTBLEND_ONE | GLS_DEPTHMASK_TRUE);
    qglColor3f((float)(color & 1), (float)((color >> 1) & 1), (float)((color >> 2) & 1));
    qglBegin(GL_POLYGON);
    for (i = 0; i < numPoints; i++)
        qglVertex3fv(points + i * 3);
    qglEnd();

    /* draw wireframe outline */
    GL_State(GLS_POLYMODE_LINE | GLS_DEPTHMASK_TRUE | GLS_SRCBLEND_ONE | GLS_DSTBLEND_ONE);
    qglDepthRange(0.0, 0.0);
    qglColor3f(1.0f, 1.0f, 1.0f);
    qglBegin(GL_POLYGON);
    for (i = 0; i < numPoints; i++)
        qglVertex3fv(points + i * 3);
    qglEnd();
    qglDepthRange(0.0, 1.0);
}

/* Visualization aid for movement clipping debugging. R_SyncRenderThread
 * takes the GL context; GLimp_Suspend releases it (Alice). */
void __cdecl R_DebugGraphics(void)
{
    if (!r_debugSurface->integer)
        return;
    R_SyncRenderThread();
    GL_Bind(((void *)(tr.whiteImage)));
    GL_Cull(CT_FRONT_SIDED);
    ri.CM_DrawDebugSurface((void (QDECL *)(int, int, float *))R_DebugPolygon);
    GLimp_Suspend();
}

int __cdecl R_CullLocalPointAndRadius(const float *pt, float radius)
{
    float transformed[3];
    R_LocalPointToWorld(pt, transformed);
    return R_CullPointAndRadius(transformed, radius);
}

/* Returns 1 when another view was rendered for the portal or mirror. The
 * offscreen test takes the entity number from the sort key; the portal
 * orientation uses the entityNum argument. */
int __cdecl R_MirrorViewBySurface(const drawSurf_t *drawSurf, int entityNum)
{
    viewParms_t newParms, oldParms;
    orientation_t surface, camera;
    int i;

    /* don't recursively mirror */
    if (tr.view.known.isPortal) {
        ri.Printf(PRINT_DEVELOPER, "WARNING: recursive mirror/portal found\n");
        return 0;
    }
    if (r_noportals->integer || r_fastsky->integer)
        return 0;

    /* trivially reject portal/mirror */
    if (SurfIsOffscreen(((const srfSurfaceFace_t *)(drawSurf->surface)), SORTED_SHADER(drawSurf->sort),
                        (drawSurf->sort >> QSORT_ENTITYNUM_SHIFT) & 1023))
        return 0;

    /* save old viewParms so we can return to it after the mirror view */
    oldParms = tr.view;
    newParms = tr.view;
    newParms.known.isPortal = 1;
    if (!R_GetPortalOrientations(drawSurf, entityNum, &surface, &camera, newParms.known.pvsOrigin, &newParms.known.isMirror))
        return 0;   /* bad portal, no portalentity */

    tr.portalRendered = 1;
    R_MirrorPoint(oldParms.known.origin, &surface, &camera, newParms.known.origin);
    for (i = 0; i < 3; i++)
        newParms.known.portalPlane.normal[i] = (float)((double)vec3_origin[i] - camera.axis[0][i]);
    newParms.known.portalPlane.distance = (float)((double)camera.origin[1] * newParms.known.portalPlane.normal[1] +
                                                  (double)camera.origin[0] * newParms.known.portalPlane.normal[0] +
                                                  (double)camera.origin[2] * newParms.known.portalPlane.normal[2]);
    R_MirrorVector(oldParms.known.axis[0], &surface, &camera, newParms.known.axis[0]);
    R_MirrorVector(oldParms.known.axis[1], &surface, &camera, newParms.known.axis[1]);
    R_MirrorVector(oldParms.known.axis[2], &surface, &camera, newParms.known.axis[2]);

    /* render the mirror view */
    R_RenderView(&newParms);
    tr.view = oldParms;
    return 1;
}

/* Sorts the view's draw and sprite surfaces, renders the first portal or
 * mirror before the opaque surfaces (sort <= SS_PORTAL) and queues both
 * lists. */
void __cdecl R_SortDrawSurfs(drawSurf_t *drawSurfs, int numDrawSurfs, drawSurf_t *spriteSurfs, int numSpriteSurfs)
{
    int i;

    /* it is possible for some views to not have any surfaces */
    if (numDrawSurfs > MAX_DRAWSURFS)
        numDrawSurfs = MAX_DRAWSURFS;
    if (numSpriteSurfs > MAX_DRAWSURFS)
        numSpriteSurfs = MAX_DRAWSURFS;

    /* sort the drawsurfs by sort type, then orientation, then shader */
    qsortFast(drawSurfs, (unsigned)numDrawSurfs, sizeof(drawSurf_t));
    qsortFast(spriteSurfs, (unsigned)numSpriteSurfs, sizeof(drawSurf_t));
    R_Sky_Render();

    /* check for any pass through drawing, which may cause another view to
     * be rendered first */
    if (!tr.view.known.isPortal) {
        for (i = 0; i < numDrawSurfs; i++) {
            const shader_t *shader = SORTED_SHADER(drawSurfs[i].sort);
            int entityNum = (drawSurfs[i].sort >> QSORT_ENTITYNUM_SHIFT) & 1023;
            if (shader->sort > 1.0f)   /* SS_PORTAL */
                break;
            /* no shader should ever have this sort type */
            if (shader->sort == 0.0f)  /* SS_BAD */
                ri.Error(ERR_DROP, "Shader '%s'with sort == SS_BAD", shader->name);
            /* if the mirror was completely clipped away, we may need to
             * check another surface */
            if (R_MirrorViewBySurface(&drawSurfs[i], entityNum)) {
                /* this is a debug option to see exactly what is being
                 * mirrored */
                if (r_portalOnly->integer)
                    return;
                break;  /* only one mirror view at a time */
            }
        }
    }
    R_AddDrawSurfCmd(drawSurfs, numDrawSurfs);
    R_AddSpriteSurfCmd(spriteSurfs, numSpriteSurfs);
}

/* A view may be either the actual camera view, or a mirror / remote
 * location. Alice raises tr.viewCount twice and resets the sky before the
 * world surfaces. */
void __cdecl R_RenderView(const viewParms_t *parms)
{
    int firstDrawSurf, firstSpriteSurf;

    if (parms->known.viewportWidth <= 0 || parms->known.viewportHeight <= 0)
        return;

    tr.viewCount++;
    tr.view = *parms;
    tr.view.known.frameSceneNum = tr.frameSceneNum;
    tr.view.known.frameCount = tr.frameCount;
    firstDrawSurf = tr.refdef.numDrawSurfs;
    firstSpriteSurf = tr.refdef.numSpriteSurfs;
    tr.viewCount++;

    /* set viewParms.world */
    R_RotateForViewer();
    R_SetupFrustum();
    R_Sky_Reset();
    R_AddWorldSurfaces();
    if (!(tr.refdef.rdflags & RDF_NOWORLDMODEL))
        R_AddSwipeSurfaces();
    R_AddPolygonSurfaces();
    R_SetupProjection();
    R_AddEntitySurfaces();
    R_AddSpriteSurfaces();

    R_SortDrawSurfs(((drawSurf_t *)(tr.refdef.drawSurfs)) + firstDrawSurf, tr.refdef.numDrawSurfs - firstDrawSurf,
                    ((drawSurf_t *)(tr.refdef.spriteSurfs)) + firstSpriteSurf, tr.refdef.numSpriteSurfs - firstSpriteSurf);

    /* draw main system development information (surface outlines, etc) */
    R_DrawDebugLines();
    R_DebugGraphics();
    qglDisable(GL_SCISSOR_TEST);
}
