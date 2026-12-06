/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

/* tr_shadows: stencil shadow volumes (id Tech 3 tr_shadows.c) and Alice's
 * projected blob shadows, which are clipped onto the polygons below the
 * entity (RB_ProjectionShadowDeform). Arithmetic follows the original x87
 * code: intermediate values are double, rounded to float wherever the
 * original stores them. */
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <math.h>
#include <float.h>
#include "tr_local.h"
#include "../qcommon/cm_polylib.h"
#include "../qcommon/cm_public.h"

/* GLS_* state bits, as in id Tech 3. */

#undef SHADER_MAX_VERTEXES
#undef SHADER_MAX_INDEXES
enum
{
    SHADER_MAX_VERTEXES = TESS_MAX_VERTICES,
    SHADER_MAX_INDEXES = TESS_MAX_INDICES,
    MAX_EDGE_DEFS = 32
};

/* ---- stencil shadow volumes ---------------------------------------------- */

typedef struct {
    int i2;
    int facing;
} edgeDef_t;

static edgeDef_t edgeDefs[SHADER_MAX_VERTEXES][MAX_EDGE_DEFS];
static int numEdgeDefs[SHADER_MAX_VERTEXES];
static int facing[SHADER_MAX_INDEXES / 3];

void __cdecl R_AddEdgeDef(int i1, int i2, int facingValue)
{
    int c = numEdgeDefs[i1];
    if (c == MAX_EDGE_DEFS)
        return;                         /* overflow */
    edgeDefs[i1][c].i2 = i2;
    edgeDefs[i1][c].facing = facingValue;
    numEdgeDefs[i1]++;
}

/* Alice emits the two silhouette triangles as i, i', i2 and i', i2', i2
 * (id Tech 3: i, i', i2 and i2, i', i2'). */
void __cdecl R_RenderShadowEdges(void)
{
    int i;

    for (i = 0; i < tess.numVertices; i++) {
        int count = numEdgeDefs[i], j;
        for (j = 0; j < count; j++) {
            int hit[2], i2, c2, k;
            if (!edgeDefs[i][j].facing)
                continue;
            hit[0] = 0;
            hit[1] = 0;
            i2 = edgeDefs[i][j].i2;
            c2 = numEdgeDefs[i2];
            for (k = 0; k < c2; k++) {
                if (edgeDefs[i2][k].i2 == i)
                    hit[edgeDefs[i2][k].facing]++;
            }
            /* if it doesn't share the edge with another front facing
             * triangle, it is a sil edge */
            if (hit[1] == 0) {
                qglVertex3fv(tess.positions[i]);
                qglVertex3fv(tess.positions[i + tess.numVertices]);
                qglVertex3fv(tess.positions[i2]);
                qglVertex3fv(tess.positions[i + tess.numVertices]);
                qglVertex3fv(tess.positions[i2 + tess.numVertices]);
                qglVertex3fv(tess.positions[i2]);
            }
        }
    }
}

/* Caps for the floor slab built in RB_ShadowTessEnd. Alice, like id Tech 3,
 * draws only the silhouette sides and lets the model close the near end;
 * the slab has both ends away from the model, so both are closed here. The
 * far cap is each light-facing triangle on the lower plane, wound away from
 * the light like the sides ((b - a) x (c - a) points outward); the near cap
 * is the same triangle on the upper plane in its original winding. */
static void R_RenderShadowCaps(void)
{
    int i, numTris = tess.numIndices / 3;

    for (i = 0; i < numTris; i++) {
        if (!facing[i])
            continue;
        qglVertex3fv(tess.positions[tess.indices[i * 3 + 2] + tess.numVertices]);
        qglVertex3fv(tess.positions[tess.indices[i * 3 + 1] + tess.numVertices]);
        qglVertex3fv(tess.positions[tess.indices[i * 3 + 0] + tess.numVertices]);
        qglVertex3fv(tess.positions[tess.indices[i * 3 + 0]]);
        qglVertex3fv(tess.positions[tess.indices[i * 3 + 1]]);
        qglVertex3fv(tess.positions[tess.indices[i * 3 + 2]]);
    }
}

#define SHADOW_GROUND_MARGIN 8.0f   /* lower plane this far below the ground */
#define SHADOW_SLAB_ABOVE 4.0f      /* upper plane this far above the ground */
#define SHADOW_GROUND_MAX 256.0f    /* highest vertex height used for the projection */
#define SHADOW_MAX_DISP 512.0f      /* longest world move of any shadow vertex */

/* Changed from the original: the volume is a thin slab around the floor
 * instead of the model extruded 20 units along the light (id Tech 3: 512).
 * Both ends of the volume are the model projected along the light onto
 * planes SHADOW_SLAB_ABOVE units above and SHADOW_GROUND_MARGIN units below
 * e.shadowPlane (the cgame's ground trace + 1), with a cap on each end.
 * Only the floor under the entity is darkened: no self shadowing,
 * overlapping parts darken once, the camera is almost never inside the
 * volume, and nothing reaches rooms below. A surface that rises more than
 * SHADOW_SLAB_ABOVE units above the ground plane (a ramp) cuts the shadow
 * off. Without a ground plane (shadowPlane 0, nothing within the cgame's
 * trace) there is no shadow.
 *
 * r_shadowLight 0 (default) casts straight down. r_shadowLight 1 uses the
 * entity's lightDir, normalized and clamped to at least 0.5 along world up
 * like RB_ProjectionShadowDeform. That direction cannot be trusted yet:
 * Alice leaves it zero away from lights (treated as straight down here),
 * it jumps between light-grid cells even for an entity standing still, it
 * often points up from below the floor, and after a cutscene it can keep a
 * stale value (R_SetupEntityLighting only refreshes it from the light grid).
 * There may be a bad calculation in the lighting code; to be investigated.
 *
 * The mirror branch adds the qglBegin/qglEnd the original lacks (see
 * below). */
void __cdecl RB_ShadowTessEnd(void)
{
    static cvar_t *r_shadowLight, *r_shadowDebugPrint;
    static int printCounter;
    const trRefEntity_t *ent;
    float lightDir[3], zcol[3], up[3], dz, zlen, rawLen, rawZ, lLen, tMax, groundZ, topZ;
    float hMin = FLT_MAX, hMax = -FLT_MAX, maxDisp = 0.0f;
    int i, numTris, doPrint;

    /* we can only have so many verts in the shadow volume */
    if (tess.numVertices >= SHADER_MAX_VERTEXES / 2)
        return;
    if (glConfig.stencilBits < 4)
        return;

    ent = ((const trRefEntity_t *)(backEnd.currentEntity));
    if (ent->e.shadowPlane == 0.0f)
        return;                         /* no ground below: no shadow */

    if (!r_shadowLight) {
        r_shadowLight = (cvar_t *)ri.Cvar_Get("r_shadowLight", "0", 0);
        r_shadowDebugPrint = (cvar_t *)ri.Cvar_Get("r_shadowDebug", "0", 0);
    }
    /* 8 consecutive shadow surfaces out of every 120, so every entity of a
     * frame shows up */
    doPrint = r_shadowDebugPrint->integer == 2 && (printCounter++ % 120) < 8;

    /* world z of an entity-space offset p is dot(p, zcol): column 2 of the
     * (possibly scaled) axis */
    zcol[0] = ent->e.axis[0][2];
    zcol[1] = ent->e.axis[1][2];
    zcol[2] = ent->e.axis[2][2];
    up[0] = zcol[0];
    up[1] = zcol[1];
    up[2] = zcol[2];
    zlen = VectorNormalize(up);
    if (zlen < 0.01f)
        return;

    lightDir[0] = ent->lightDir[0];
    lightDir[1] = ent->lightDir[1];
    lightDir[2] = ent->lightDir[2];
    rawLen = (float)sqrt(lightDir[0] * lightDir[0] + lightDir[1] * lightDir[1] + lightDir[2] * lightDir[2]);
    if (rawLen < 0.1f || !r_shadowLight->integer) {
        lightDir[0] = up[0];
        lightDir[1] = up[1];
        lightDir[2] = up[2];
    } else {
        lightDir[0] /= rawLen;
        lightDir[1] /= rawLen;
        lightDir[2] /= rawLen;
    }
    rawZ = lightDir[0] * up[0] + lightDir[1] * up[1] + lightDir[2] * up[2];
    if (rawZ < 0.5f) {
        float k = 0.5f - rawZ;
        lightDir[0] += k * up[0];
        lightDir[1] += k * up[1];
        lightDir[2] += k * up[2];
    }
    /* world units of drop per entity unit along lightDir (>= 0.5 times the
     * axis scale) */
    dz = lightDir[0] * zcol[0] + lightDir[1] * zcol[1] + lightDir[2] * zcol[2];
    if (dz < 0.01f)
        return;
    /* safety: no vertex moves more than SHADOW_MAX_DISP world units (entity
     * units times the axis scale zlen) */
    lLen = (float)sqrt(lightDir[0] * lightDir[0] + lightDir[1] * lightDir[1] + lightDir[2] * lightDir[2]);
    tMax = SHADOW_MAX_DISP / (lLen * zlen);

    /* project the vertexes along the light: far end on the lower plane,
     * then the near end on the upper plane (the projections keep each
     * triangle's facing). Plane heights are world z relative to the entity
     * origin. */
    groundZ = ent->e.shadowPlane - ent->e.origin[2] - SHADOW_GROUND_MARGIN;
    topZ = ent->e.shadowPlane - ent->e.origin[2] + SHADOW_SLAB_ABOVE;
    for (i = 0; i < tess.numVertices; i++) {
        float *v = tess.positions[i], *f = tess.positions[tess.numVertices + i];
        float z = v[0] * zcol[0] + v[1] * zcol[1] + v[2] * zcol[2];
        float h = z - groundZ, t;
        int k;
        if (h < hMin) hMin = h;
        if (h > hMax) hMax = h;
        if (h > SHADOW_GROUND_MAX)
            h = SHADOW_GROUND_MAX;
        t = h / dz;
        if (t > tMax) t = tMax;
        if (t > maxDisp) maxDisp = t;
        for (k = 0; k < 3; k++)
            f[k] = v[k] - lightDir[k] * t;
        t = (z - topZ) / dz;
        if (z - topZ > SHADOW_GROUND_MAX)
            t = (SHADOW_GROUND_MAX - SHADOW_GROUND_MARGIN - SHADOW_SLAB_ABOVE) / dz;
        if (t > tMax) t = tMax;
        if (t < -tMax) t = -tMax;
        for (k = 0; k < 3; k++)
            v[k] = v[k] - lightDir[k] * t;
    }

    /* r_shadowDebug 2: print what the slab works with, 8 of every 120
     * shadowed surfaces */
    if (doPrint) {
        ri.Printf(0 /* PRINT_ALL */,
            "shadow: ent %p fx %08x model %i org %.0f %.0f %.0f plane %.1f scale %.2f nna %i directed %.0f %.0f %.0f dlights %i\n",
            (const void *)ent, ent->e.renderfx, ent->e.hModel, ent->e.origin[0], ent->e.origin[1],
            ent->e.origin[2], ent->e.shadowPlane, ent->e.scale, ent->e.nonNormalizedAxes,
            ent->directedLight[0], ent->directedLight[1], ent->directedLight[2], ent->numDlights);
        ri.Printf(0 /* PRINT_ALL */,
            "  zcol %.2f %.2f %.2f light %.3f %.3f %.3f (len %.3f up %.2f) dz %.2f zlen %.2f maxDisp %.0f verts %i v0 %.0f %.0f %.0f h %.0f..%.0f\n",
            zcol[0], zcol[1], zcol[2], ent->lightDir[0], ent->lightDir[1], ent->lightDir[2], rawLen, rawZ, dz, zlen, maxDisp * lLen * zlen,
            tess.numVertices, tess.positions[0][0], tess.positions[0][1], tess.positions[0][2], hMin, hMax);
    }

    /* decide which triangles face the light */
    memset(numEdgeDefs, 0, 4 * (size_t)tess.numVertices);

    numTris = tess.numIndices / 3;
    for (i = 0; i < numTris; i++) {
        int i1 = tess.indices[i * 3 + 0], i2 = tess.indices[i * 3 + 1], i3 = tess.indices[i * 3 + 2];
        const float *v1 = tess.positions[i1], *v2 = tess.positions[i2], *v3 = tess.positions[i3];
        float d1[3], d2[3], normal[3], d;
        int k;

        for (k = 0; k < 3; k++) {
            d1[k] = v2[k] - v1[k];
            d2[k] = v3[k] - v1[k];
        }
        CrossProduct(d1, d2, normal);

        d = (float)((double)normal[0] * lightDir[0] + (double)normal[1] * lightDir[1] + (double)normal[2] * lightDir[2]);
        facing[i] = d > 0.0f ? 1 : 0;

        /* create the edges */
        R_AddEdgeDef(i1, i2, facing[i]);
        R_AddEdgeDef(i2, i3, facing[i]);
        R_AddEdgeDef(i3, i1, facing[i]);
    }

    /* draw the silhouette edges */
    GL_Bind(((void *)(tr.whiteImage)));
    qglEnable(GL_CULL_FACE);
    GL_State(GLS_SRCBLEND_ONE | GLS_DSTBLEND_ZERO);
    qglColor3f(0.2f, 0.2f, 0.2f);

    /* don't write to the color buffer */
    qglColorMask(0, 0, 0, 0);

    qglEnable(GL_STENCIL_TEST);
    qglStencilFunc(GL_ALWAYS, 1, 255);

    /* mirrors have the culling order reversed */
    if (backEnd.view.isMirror) {
        /* Fix: Alice moved qglBegin/qglEnd out of R_RenderShadowEdges into
         * this function but only in the normal-view branch, so in mirror
         * views the original sends the vertexes outside glBegin/glEnd and
         * they are ignored. Wrapped here as in the other branch. */
        qglCullFace(GL_FRONT);
        qglStencilOp(GL_KEEP, GL_KEEP, GL_INCR);
        qglBegin(GL_TRIANGLES);
        R_RenderShadowEdges();
        R_RenderShadowCaps();
        qglEnd();
        qglCullFace(GL_BACK);
        qglStencilOp(GL_KEEP, GL_KEEP, GL_DECR);
        qglBegin(GL_TRIANGLES);
        R_RenderShadowEdges();
        R_RenderShadowCaps();
        qglEnd();
    } else {
        qglCullFace(GL_BACK);
        qglStencilOp(GL_KEEP, GL_KEEP, GL_INCR);
        qglBegin(GL_TRIANGLES);
        R_RenderShadowEdges();
        R_RenderShadowCaps();
        qglEnd();
        qglCullFace(GL_FRONT);
        qglStencilOp(GL_KEEP, GL_KEEP, GL_DECR);
        qglBegin(GL_TRIANGLES);
        R_RenderShadowEdges();
        R_RenderShadowCaps();
        qglEnd();
    }

    /* reenable writing to the color buffer */
    qglColorMask(1, 1, 1, 1);

    /* Experimental: r_shadowDebug 1 also draws the volumes (sides and both
     * caps) as additive red geometry, depth tested, both faces, stencil left
     * unchanged, to show where they go. */
    {
        static cvar_t *r_shadowDebug;
        if (!r_shadowDebug)
            r_shadowDebug = (cvar_t *)ri.Cvar_Get("r_shadowDebug", "0", 0);
        if (r_shadowDebug && r_shadowDebug->integer) {
            qglStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
            qglDisable(GL_CULL_FACE);
            GL_State(GLS_SRCBLEND_ONE | GLS_DSTBLEND_ONE);
            qglColor3f(0.5f, 0.0f, 0.0f);
            qglBegin(GL_TRIANGLES);
            R_RenderShadowEdges();
            R_RenderShadowCaps();
            qglEnd();
            qglEnable(GL_CULL_FACE);
        }
    }

    /* Fix: the passes leave culling enabled with the last pass's face
     * (GL_FRONT, mirrors GL_BACK) without telling GL_Cull's cache. A
     * following shader with the cached cull type then skipped GL_Cull and
     * was drawn with the wrong culling (two-sided effects such as the ice
     * storm puffs could vanish). Invalidate the cache so the next GL_Cull
     * sets culling again. */
    glState.faceCulling = -1;
}

/* Darken everything that is in a shadow volume: a full-screen quad where
 * the stencil buffer is set. */
void __cdecl RB_ShadowFinish(void)
{
    if (r_shadows->integer != 2)
        return;
    if (glConfig.stencilBits < 4)
        return;
    qglEnable(GL_STENCIL_TEST);
    qglStencilFunc(GL_NOTEQUAL, 0, 255);

    qglDisable(GL_CLIP_PLANE0);
    qglDisable(GL_CULL_FACE);
    glState.faceCulling = -1;   /* fix: GL_Cull's cache, see RB_ShadowTessEnd */

    GL_Bind(((void *)(tr.whiteImage)));

    qglLoadIdentity();

    qglColor3f(0.6f, 0.6f, 0.6f);
    GL_State(GLS_DEPTHMASK_TRUE | GLS_SRCBLEND_DST_COLOR | GLS_DSTBLEND_ZERO);

    qglBegin(GL_QUADS);
    qglVertex3f(-100.0f, 100.0f, -10.0f);
    qglVertex3f(100.0f, 100.0f, -10.0f);
    qglVertex3f(100.0f, -100.0f, -10.0f);
    qglVertex3f(-100.0f, -100.0f, -10.0f);
    qglEnd();

    qglColor4f(1.0f, 1.0f, 1.0f, 1.0f);
    qglDisable(GL_STENCIL_TEST);
}

/* ---- projected shadows (Alice) ------------------------------------------- */

/* One impact polygon below the entity, from CM_MarkFragments (0xc8 bytes). */
typedef struct {
    float points[15][3];                /* 0x00 */
    int numPoints;                      /* 0xb4 */
    float normal[3];                    /* 0xb8 */
    float dist;                         /* 0xc4 */
} shadowPlane_t;

/* A shadow vertex: the entity vertex projected along the light. */
typedef struct {
    float xyz[3];
    int inside;                         /* PointInPoly for the current plane */
} shadowVert_t;

typedef struct {
    int indexes[3];
    int unused0c;
    int numVerts;                       /* always 3 */
    int insideCount;                    /* inside vertexes for the current plane */
    int done;                           /* projected whole onto a plane */
} shadowTri_t;

enum { MAX_SHADOW_PLANES = 128, MAX_SHADOW_PLANE_POINTS = 384 };

typedef char shadow_plane_size[(sizeof(shadowPlane_t) == 0xc8) ? 1 : -1];
typedef char shadow_tri_size[(sizeof(shadowTri_t) == 0x1c) ? 1 : -1];

shadowPlane_t psPlanes[MAX_SHADOW_PLANES];
shadowVert_t shadowVerts[SHADER_MAX_VERTEXES];
shadowTri_t shadowTris[SHADER_MAX_INDEXES / 3];
int usedVerts[SHADER_MAX_VERTEXES];
int shadowTriNum = 0, shadowVertNum = 0, planeNum = 0;

/* The trace through ri.GetTraceInterface() (+0x1c). */
typedef void (__cdecl *shadow_trace_fn)(void *results, const float *start, const float *mins, const float *maxs,
                                        const float *end, int passEntityNum, int contentMask, int cylinder,
                                        int traceType, const char *name);
enum { SHADOW_TRACE_CONTENTS = 0x10001, SHADOW_TRACE_TYPE = 3 };
enum { TRACE_ENDPOS = 0x0c, TRACE_PLANE_NORMAL = 0x18, TRACE_BUFFER = 0x100 };

/* Crossing-number point-in-polygon test in the plane that drops `axis`. */
int __cdecl PointInPoly(int numVerts, const float (*verts)[3], const float *point, int axis)
{
    int u = (axis + 1) % 3, v = (axis + 2) % 3;
    int i, j, inside = 0;

    for (i = 0, j = numVerts - 1; i < numVerts; j = i++) {
        if ((verts[i][v] <= point[v] && point[v] < verts[j][v]) ||
            (verts[j][v] <= point[v] && point[v] < verts[i][v])) {
            double x = ((double)verts[j][u] - verts[i][u]) * ((double)point[v] - verts[i][v]) /
                       ((double)verts[j][v] - verts[i][v]) + verts[i][u];
            if (point[u] < x)
                inside = !inside;
        }
    }
    return inside;
}

typedef struct {
    int    firstPoint;
    int    numPoints;
    vec3_t normal;
    float  dist;
} cmPlaneFragment_t;

/* Builds a size x size square around `point` on the surface with normal
 * `dir`, turned by `rotation` degrees, and collects the world polygons it
 * marks (projected 32 units into the surface) as psPlanes. */
static void RB_CalcShadowImpactPolys(const float *dir, const float *point, float rotation, float size)
{
    float axis[3][3];                   /* forward, side (a1), up (a2) */
    float tmp[3], angles[3], corners[4][3], projection[3];
    cmPlaneFragment_t fragments[MAX_SHADOW_PLANES];
    float pointBuffer[MAX_SHADOW_PLANE_POINTS][3];
    double a1[3], a2[3], low[3], high[3];
    int numFragments, f, k;

    if (rotation != 0.0f) {
        VectorNormalize2(dir, axis[0]);
        PerpendicularVector(axis[1], axis[0]);
        RotatePointAroundVector(axis[2], axis[0], axis[1], rotation);
        CrossProduct(axis[0], axis[2], axis[1]);
    } else {
        VectorNormalize2(dir, axis[0]);
        tmp[0] = -dir[0];
        tmp[1] = -dir[1];
        tmp[2] = dir[2];
        vectoangles(tmp, angles);
        AnglesToAxis(angles, axis);
        for (k = 0; k < 3; k++)
            axis[2][k] = (float)(axis[2][k] * -1.0);
    }

    for (k = 0; k < 3; k++) {
        a1[k] = (double)axis[1][k] * size;
        a2[k] = (double)axis[2][k] * size;
        low[k] = (double)point[k] - a1[k];
        high[k] = a1[k] + point[k];
        corners[0][k] = (float)(low[k] - a2[k]);
        corners[1][k] = (float)(high[k] - a2[k]);
        corners[2][k] = (float)(high[k] + a2[k]);
        corners[3][k] = (float)(a2[k] + low[k]);
    }
    for (k = 0; k < 3; k++)
        projection[k] = (float)(dir[k] * -32.0);

    numFragments = CM_MarkFragments(4, (const float (*)[3])corners, projection, MAX_SHADOW_PLANE_POINTS,
                                    pointBuffer[0], MAX_SHADOW_PLANES, (markFragment_t *)fragments);
    for (f = 0; f < numFragments; f++) {
        shadowPlane_t *plane = &psPlanes[f];
        int n = fragments[f].numPoints, p;
        for (p = 0; p < n; p++) {
            /* The original copies without a bound; more than 15 points
             * run into the next record. */
            float *dst = &plane->points[0][0] + p * 3;
            dst[0] = pointBuffer[fragments[f].firstPoint + p][0];
            dst[1] = pointBuffer[fragments[f].firstPoint + p][1];
            dst[2] = pointBuffer[fragments[f].firstPoint + p][2];
        }
        plane->numPoints = n;
        plane->dist = fragments[f].dist;
        plane->normal[0] = fragments[f].normal[0];
        plane->normal[1] = fragments[f].normal[1];
        plane->normal[2] = fragments[f].normal[2];
    }
    planeNum = numFragments;
}

/* Moves a shadow vertex onto the plane along the plane normal. */
static void project_onto_plane(const shadowPlane_t *plane, const float *xyz, float *out)
{
    float d = (float)((double)xyz[0] * plane->normal[0] + (double)xyz[1] * plane->normal[1] +
                      (double)xyz[2] * plane->normal[2] - plane->dist);
    int k;
    d = -d;
    for (k = 0; k < 3; k++)
        out[k] = (float)((double)d * plane->normal[k] + xyz[k]);
}

/* Adds a projected vertex for a whole triangle: the vertex's own slot is
 * reused unless another plane already took it. */
static void add_projected_vertex(int index, int planeIndex, const float *xyz)
{
    if (usedVerts[index] == -1 || usedVerts[index] == planeIndex) {
        usedVerts[index] = planeIndex;
        tess.positions[index][0] = xyz[0];
        tess.positions[index][1] = xyz[1];
        tess.positions[index][2] = xyz[2];
        tess.indices[tess.numIndices++] = index;
    } else {
        tess.positions[tess.numVertices][0] = xyz[0];
        tess.positions[tess.numVertices][1] = xyz[1];
        tess.positions[tess.numVertices][2] = xyz[2];
        tess.indices[tess.numIndices++] = tess.numVertices;
        tess.numVertices++;
    }
}

/* Alice replaces id Tech 3's single ground-plane projection: the entity's
 * vertexes are projected along its light direction onto the world polygons
 * found 300 units below its origin, clipped to each polygon. */
void __cdecl RB_ProjectionShadowDeform(void)
{
    const trRefEntity_t *ent = ((const trRefEntity_t *)(backEnd.currentEntity));
    unsigned char trace[TRACE_BUFFER];
    float *down = (float *)(void *)(trace + TRACE_PLANE_NORMAL);
    float origin[3], end[3], invAxis[3][3], lightDir[3], light[3], d, id;
    const unsigned char *traceInterface;
    int i, p, t;

    shadowTriNum = 0;
    shadowVertNum = 0;
    planeNum = 0;

    origin[0] = ent->e.origin[0];
    origin[1] = ent->e.origin[1];
    origin[2] = ent->e.origin[2];
    /* The trace result reuses the storage of the down vector, so the
     * impact uses trace.plane.normal, which keeps (0, 0, -1) if the trace
     * leaves it unwritten. */
    down[0] = 0.0f;
    down[1] = 0.0f;
    down[2] = -1.0f;
    end[0] = (float)(origin[0] + (double)down[0] * 300.0);
    end[1] = (float)(origin[1] + (double)down[1] * 300.0);
    end[2] = (float)(origin[2] - 300.0);

    traceInterface = (const unsigned char *)ri.GetTraceInterface();
    (*(const shadow_trace_fn *)(const void *)(traceInterface + 0x1c))(trace, origin, NULL, NULL, end, 0,
        SHADOW_TRACE_CONTENTS, 0, SHADOW_TRACE_TYPE, "RB_ProjectionShadowDeform");

    RB_CalcShadowImpactPolys((const float *)(const void *)(trace + TRACE_PLANE_NORMAL),
                             (const float *)(const void *)(trace + TRACE_ENDPOS), ent->e.shadowRotation, 150.0f);

    /* move the impact polygons into entity space */
    TransposeMatrix((const float (*)[3])backEnd.orAxis, invAxis);
    for (p = 0; p < planeNum; p++) {
        shadowPlane_t *plane = &psPlanes[p];
        float tmp[3];
        for (i = 0; i < plane->numPoints; i++) {
            tmp[0] = plane->points[i][0];
            tmp[1] = plane->points[i][1];
            tmp[2] = plane->points[i][2];
            tmp[0] = tmp[0] - origin[0];
            tmp[1] = tmp[1] - origin[1];
            tmp[2] = tmp[2] - origin[2];
            MatrixTransformVector(tmp, (const float (*)[3])invAxis, plane->points[i]);
        }
        tmp[0] = plane->normal[0];
        tmp[1] = plane->normal[1];
        tmp[2] = plane->normal[2];
        MatrixTransformVector(tmp, (const float (*)[3])invAxis, plane->normal);
        VectorNormalize(plane->normal);
        plane->dist = (float)((double)plane->points[0][0] * plane->normal[0] + (double)plane->points[0][1] * plane->normal[1] +
                              (double)plane->points[0][2] * plane->normal[2]);
    }

    /* the light direction against the ground (0, 0, 1); don't let the
     * shadows get too long or go negative */
    lightDir[0] = ent->lightDir[0];
    lightDir[1] = ent->lightDir[1];
    lightDir[2] = ent->lightDir[2];
    d = (float)((double)lightDir[1] * 0.0 + (double)lightDir[0] * 0.0 + lightDir[2]);
    if (d < 0.5f) {
        double k = 0.5 - d;
        lightDir[0] = (float)(lightDir[0] + k * 0.0);
        lightDir[1] = (float)(lightDir[1] + k * 0.0);
        lightDir[2] = (float)(lightDir[2] + k);
        d = (float)((double)lightDir[1] * 0.0 + (double)lightDir[0] * 0.0 + lightDir[2]);
    }
    id = (float)(1.0 / d);
    light[0] = (float)((double)id * lightDir[0]);
    light[1] = (float)((double)id * lightDir[1]);
    light[2] = (float)((double)id * lightDir[2]);

    for (i = 0; i < tess.numVertices; i++) {
        const float *xyz = tess.positions[i];
        float h = (float)((double)xyz[1] * 0.0 + (double)xyz[0] * 0.0 + xyz[2] + 0.0);
        shadowVerts[i].xyz[0] = (float)(xyz[0] - (double)light[0] * h);
        shadowVerts[i].xyz[1] = (float)(xyz[1] - (double)light[1] * h);
        shadowVerts[i].xyz[2] = (float)(xyz[2] - (double)light[2] * h);
    }

    /* keep the triangles that don't face away from the light */
    shadowVertNum = tess.numVertices;
    for (i = 0; i < tess.numIndices; i += 3) {
        const float *n = tess.normals[tess.indices[i + 1]];
        double facingLight = (double)n[1] * lightDir[1] + (double)n[0] * lightDir[0] + (double)n[2] * lightDir[2];
        if (facingLight < -0.2)
            continue;
        shadowTris[shadowTriNum].indexes[0] = tess.indices[i];
        shadowTris[shadowTriNum].indexes[1] = tess.indices[i + 1];
        shadowTris[shadowTriNum].indexes[2] = tess.indices[i + 2];
        shadowTris[shadowTriNum].numVerts = 3;
        shadowTris[shadowTriNum].insideCount = 0;
        shadowTriNum++;
    }

    tess.numIndices = 0;
    for (i = 0; i < tess.numVertices; i++)
        usedVerts[i] = -1;
    for (t = 0; t < shadowTriNum; t++)
        shadowTris[t].done = 0;

    /* highest plane first: sort by the height of the plane's closest point */
    for (p = 0; p < planeNum - 1; p++) {
        shadowPlane_t swap;
        float best = (float)((double)psPlanes[p].normal[2] * psPlanes[p].dist);
        int bestIndex = p, c;
        for (c = p + 1; c < planeNum; c++) {
            float key = (float)((double)psPlanes[c].dist * psPlanes[c].normal[2]);
            if (best < key) {
                best = key;
                bestIndex = c;
            }
        }
        swap = psPlanes[p];
        psPlanes[p] = psPlanes[bestIndex];
        psPlanes[bestIndex] = swap;
    }

    for (p = 0; p < planeNum; p++) {
        const shadowPlane_t *plane = &psPlanes[p];

        for (i = 0; i < shadowVertNum; i++)
            shadowVerts[i].inside = PointInPoly(plane->numPoints, (const float (*)[3])plane->points, shadowVerts[i].xyz, 2);

        for (t = 0; t < shadowTriNum; t++) {
            shadowTri_t *tri = &shadowTris[t];
            float projected[3][3];
            int v;

            if (tri->done)
                continue;
            tri->insideCount = shadowVerts[tri->indexes[0]].inside + shadowVerts[tri->indexes[1]].inside +
                               shadowVerts[tri->indexes[2]].inside;
            if (tri->insideCount == 0)
                continue;

            if (tri->insideCount == 3) {
                /* the whole triangle lands on this plane */
                if (tess.numVertices >= SHADER_MAX_VERTEXES - 3)
                    return;
                if (tess.numIndices >= SHADER_MAX_INDEXES - 3)
                    return;
                tri->done = 1;
                for (v = 0; v < 3; v++) {
                    project_onto_plane(plane, shadowVerts[tri->indexes[v]].xyz, projected[v]);
                    add_projected_vertex(tri->indexes[v], p, projected[v]);
                }
            } else {
                /* partly on the plane: clip the projected triangle to the
                 * polygon's edges */
                winding_t *w = AllocWinding(30);
                int j;
                w->numpoints = 3;
                for (v = 0; v < 3; v++) {
                    project_onto_plane(plane, shadowVerts[tri->indexes[v]].xyz, projected[v]);
                    w->p[v][0] = projected[v][0];
                    w->p[v][1] = projected[v][1];
                    w->p[v][2] = projected[v][2];
                }
                for (j = 1; j <= plane->numPoints; j++) {
                    const float *a = plane->points[j - 1], *b = plane->points[j % plane->numPoints];
                    float edge[3], clipNormal[3], clipDist;
                    if (!w)
                        break;
                    edge[0] = b[0] - a[0];
                    edge[1] = b[1] - a[1];
                    edge[2] = b[2] - a[2];
                    VectorNormalize(edge);
                    CrossProduct(edge, plane->normal, clipNormal);
                    clipDist = (float)((double)a[0] * clipNormal[0] + (double)a[1] * clipNormal[1] +
                                       (double)a[2] * clipNormal[2]);
                    ChopWindingInPlace(&w, clipNormal, clipDist, 0.05f);
                }
                if (!w)
                    continue;
                {
                    int first = tess.numVertices, k;
                    /* The original returns here without freeing the winding. */
                    if (tess.numVertices >= SHADER_MAX_VERTEXES - w->numpoints)
                        return;
                    for (k = 0; k < w->numpoints; k++) {
                        tess.positions[tess.numVertices][0] = w->p[k][0];
                        tess.positions[tess.numVertices][1] = w->p[k][1];
                        tess.positions[tess.numVertices][2] = w->p[k][2];
                        tess.numVertices++;
                    }
                    if (tess.numIndices >= SHADER_MAX_INDEXES - w->numpoints)
                        return;
                    for (k = 1; k < w->numpoints - 1; k++) {
                        tess.indices[tess.numIndices++] = first;
                        tess.indices[tess.numIndices++] = first + k;
                        tess.indices[tess.numIndices++] = first + k + 1;
                    }
                    FreeWinding(w);
                }
            }
        }
    }
}
