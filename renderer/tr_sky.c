/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

/* tr_sky: sky box clipping and drawing, cloud vertex generation,
 * R_InitSkyTexCoords and the sun.
 *
 * The structure follows id Tech 3 / OpenMoHAA tr_sky.c. The Alice
 * differences:
 * - ClipSkyPolygon's on-plane epsilon is the double 0.1.
 * - DrawSkyBox does not reset sky_min/sky_max (they keep the values
 *   R_BuildCloudData last set, or 0 before the first build).
 * - FillCloudBox takes only the stage; R_BuildCloudData reads the stages
 *   through tess.xstages.
 * - R_InitSkyTexCoords keeps no s_cloudTexP.
 * - RB_DrawSun sets tess.hasVertexColors before RB_EndSurface;
 *   RB_StageIteratorSky has no tr.farclip test.
 *
 * Floating-point code reproduces the original x87 arithmetic (53-bit
 * precision): float operands are combined in double in the original order
 * and rounded to float where the original stores; acos comes from the x87
 * helper (tr_sky_x87.c). */
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <math.h>
#include "tr_local.h"

/* The differential test builds with static defined empty to read
 * the module state. */

enum
{
    SKY_SUBDIVISIONS = 8,
    HALF_SKY_SUBDIVISIONS = SKY_SUBDIVISIONS / 2,
    MAX_CLIP_VERTS = 64
};
enum
{
    SIDE_FRONT = 0,
    SIDE_BACK = 1,
    SIDE_ON = 2
};

static float s_cloudTexCoords[6][SKY_SUBDIVISIONS + 1][SKY_SUBDIVISIONS + 1][2];
static float sky_mins[2][6], sky_maxs[2][6];
static float sky_min, sky_max;
static float s_skyPoints[SKY_SUBDIVISIONS + 1][SKY_SUBDIVISIONS + 1][3];
static float s_skyTexCoords[SKY_SUBDIVISIONS + 1][SKY_SUBDIVISIONS + 1][2];

static const float sky_clip[6][3] = {
    { 1, 1, 0 }, { 1, -1, 0 }, { 0, -1, 1 }, { 0, 1, 1 }, { 1, 0, 1 }, { -1, 0, 1 }
};
static const int sky_texorder[6] = { 0, 2, 1, 3, 4, 5 };

/* ---- polygon to box side projection ---------------------------------- */

static void AddSkyPolygon(int nump, const float *vecs)
{
    /* s = [0]/[2], t = [1]/[2] */
    static const int vec_to_st[6][3] = {
        { -2, 3, 1 }, { 2, 3, -1 }, { 1, 3, 2 }, { -1, 3, -2 }, { -2, -1, 3 }, { -2, 1, -3 }
    };
    float v[3], av[3], s, t, dv;
    const float *vp;
    int i, j, axis;

    /* decide which face it maps to */
    v[0] = vec3_origin[0];
    v[1] = vec3_origin[1];
    v[2] = vec3_origin[2];
    for (i = 0, vp = vecs; i < nump; i++, vp += 3) {
        v[0] = vp[0] + v[0];
        v[1] = vp[1] + v[1];
        v[2] = vp[2] + v[2];
    }
    av[0] = fabsf(v[0]);
    av[1] = fabsf(v[1]);
    av[2] = fabsf(v[2]);
    if (av[0] > av[1] && av[0] > av[2])
        axis = v[0] < 0 ? 1 : 0;
    else if (av[1] > av[2] && av[1] > av[0])
        axis = v[1] < 0 ? 3 : 2;
    else
        axis = v[2] < 0 ? 5 : 4;

    /* project new texture coords */
    for (i = 0; i < nump; i++, vecs += 3) {
        j = vec_to_st[axis][2];
        dv = j > 0 ? vecs[j - 1] : -vecs[-j - 1];
        if (dv < 0.001)
            continue;   /* don't divide by zero */
        j = vec_to_st[axis][0];
        s = j < 0 ? -vecs[-j - 1] / dv : vecs[j - 1] / dv;
        j = vec_to_st[axis][1];
        t = j < 0 ? -vecs[-j - 1] / dv : vecs[j - 1] / dv;

        if (s < sky_mins[0][axis])
            sky_mins[0][axis] = s;
        if (t < sky_mins[1][axis])
            sky_mins[1][axis] = t;
        if (s > sky_maxs[0][axis])
            sky_maxs[0][axis] = s;
        if (t > sky_maxs[1][axis])
            sky_maxs[1][axis] = t;
    }
}

/* vecs must have room for one more point (the clip closes the loop) */
static void ClipSkyPolygon(int nump, float *vecs, int stage)
{
    const float *norm;
    float *v;
    int front, back, i, j;
    float d, e;
    float dists[MAX_CLIP_VERTS];
    int sides[MAX_CLIP_VERTS];
    float newv[2][MAX_CLIP_VERTS][3];
    int newc[2];

    if (nump > MAX_CLIP_VERTS - 2)
        ri.Error(ERR_DROP, "ClipSkyPolygon: MAX_CLIP_VERTS");
    if (stage == 6) {
        /* fully clipped, so draw it */
        AddSkyPolygon(nump, vecs);
        return;
    }

    front = back = 0;
    norm = sky_clip[stage];
    for (i = 0, v = vecs; i < nump; i++, v += 3) {
        d = (float)((double)v[0] * norm[0] + (double)v[1] * norm[1] + (double)norm[2] * v[2]);
        if (d > 0.1) {
            front = 1;
            sides[i] = SIDE_FRONT;
        } else if (d < -0.1) {
            back = 1;
            sides[i] = SIDE_BACK;
        } else {
            sides[i] = SIDE_ON;
        }
        dists[i] = d;
    }

    if (!front || !back) {
        /* not clipped */
        ClipSkyPolygon(nump, vecs, stage + 1);
        return;
    }

    /* clip it */
    sides[i] = sides[0];
    dists[i] = dists[0];
    vecs[i * 3 + 0] = vecs[0];
    vecs[i * 3 + 1] = vecs[1];
    vecs[i * 3 + 2] = vecs[2];
    newc[0] = newc[1] = 0;

    for (i = 0, v = vecs; i < nump; i++, v += 3) {
        switch (sides[i]) {
        case SIDE_FRONT:
            newv[0][newc[0]][0] = v[0]; newv[0][newc[0]][1] = v[1]; newv[0][newc[0]][2] = v[2];
            newc[0]++;
            break;
        case SIDE_BACK:
            newv[1][newc[1]][0] = v[0]; newv[1][newc[1]][1] = v[1]; newv[1][newc[1]][2] = v[2];
            newc[1]++;
            break;
        case SIDE_ON:
            newv[0][newc[0]][0] = v[0]; newv[0][newc[0]][1] = v[1]; newv[0][newc[0]][2] = v[2];
            newc[0]++;
            newv[1][newc[1]][0] = v[0]; newv[1][newc[1]][1] = v[1]; newv[1][newc[1]][2] = v[2];
            newc[1]++;
            break;
        }

        if (sides[i] == SIDE_ON || sides[i + 1] == SIDE_ON || sides[i + 1] == sides[i])
            continue;

        d = (float)((double)dists[i] / ((double)dists[i] - dists[i + 1]));
        for (j = 0; j < 3; j++) {
            e = (float)((double)v[j] + ((double)v[j + 3] - v[j]) * d);
            newv[0][newc[0]][j] = e;
            newv[1][newc[1]][j] = e;
        }
        newc[0]++;
        newc[1]++;
    }

    /* continue */
    ClipSkyPolygon(newc[0], newv[0][0], stage + 1);
    ClipSkyPolygon(newc[1], newv[1][0], stage + 1);
}

static void ClearSkyBox(void)
{
    int i;
    for (i = 0; i < 6; i++) {
        sky_mins[0][i] = sky_mins[1][i] = 9999;
        sky_maxs[0][i] = sky_maxs[1][i] = -9999;
    }
}

/* input: a shaderCommands_t (tess) */
void __cdecl RB_ClipSkyPolygons(void *input)
{
    const shaderCommands_t *in = (const shaderCommands_t *)input;
    float p[5][3];   /* need one extra point for clipping */
    int i, j;

    ClearSkyBox();
    for (i = 0; i < in->numIndices; i += 3) {
        for (j = 0; j < 3; j++) {
            const float *xyz = in->positions[in->indices[i + j]];
            p[j][0] = xyz[0] - backEnd.view.origin[0];
            p[j][1] = xyz[1] - backEnd.view.origin[1];
            p[j][2] = xyz[2] - backEnd.view.origin[2];
        }
        ClipSkyPolygon(3, p[0], 0);
    }
}

/* ---- cloud vertex generation ------------------------------------------ */

/* s, t range from -1 to 1 */
static void MakeSkyVec(float s, float t, int axis, float outSt[2], float outXYZ[3])
{
    /* 1 = s, 2 = t, 3 = 2048 */
    static const int st_to_vec[6][3] = {
        { 3, -1, 2 }, { -3, 1, 2 }, { 1, 3, 2 }, { -1, -3, 2 }, { -2, -1, 3 }, { 2, -1, -3 }
    };
    float b[3], boxSize;
    int j, k;

    boxSize = (float)(backEnd.view.zFar / 1.75);   /* div sqrt(3) */
    b[0] = s * boxSize;
    b[1] = t * boxSize;
    b[2] = boxSize;

    for (j = 0; j < 3; j++) {
        k = st_to_vec[axis][j];
        outXYZ[j] = k < 0 ? -b[-k - 1] : b[k - 1];
    }

    /* avoid bilerp seam */
    s = (float)((s + 1.0) * 0.5);
    t = (float)((t + 1.0) * 0.5);
    if (s < sky_min)
        s = sky_min;
    else if (s > sky_max)
        s = sky_max;
    if (t < sky_min)
        t = sky_min;
    else if (t > sky_max)
        t = sky_max;

    if (outSt) {
        outSt[0] = s;
        outSt[1] = (float)(1.0 - t);
    }
}

static void DrawSkySide(void *image, const int mins[2], const int maxs[2])
{
    int s, t;

    GL_Bind(image);
    for (t = mins[1] + HALF_SKY_SUBDIVISIONS; t < maxs[1] + HALF_SKY_SUBDIVISIONS; t++) {
        qglBegin(GL_TRIANGLE_STRIP);
        for (s = mins[0] + HALF_SKY_SUBDIVISIONS; s <= maxs[0] + HALF_SKY_SUBDIVISIONS; s++) {
            qglTexCoord2fv(s_skyTexCoords[t][s]);
            qglVertex3fv(s_skyPoints[t][s]);
            qglTexCoord2fv(s_skyTexCoords[t + 1][s]);
            qglVertex3fv(s_skyPoints[t + 1][s]);
        }
        qglEnd();
    }
}

/* the four rounded box-side limits for side i (DrawSkyBox, FillCloudBox) */
static void RoundSkySide(int i)
{
    sky_mins[0][i] = (float)(floor(sky_mins[0][i] * 4.0) * 0.25);
    sky_mins[1][i] = (float)(floor(sky_mins[1][i] * 4.0) * 0.25);
    sky_maxs[0][i] = (float)(ceil(sky_maxs[0][i] * 4.0) * 0.25);
    sky_maxs[1][i] = (float)(ceil(sky_maxs[1][i] * 4.0) * 0.25);
}

static int ClampSubdivision(int v, int low)
{
    if (v < low)
        return low;
    if (v > HALF_SKY_SUBDIVISIONS)
        return HALF_SKY_SUBDIVISIONS;
    return v;
}

static void DrawSkyBox(const shader_t *shader)
{
    int i;

    /* Alice: sky_min/sky_max are not reset here (id Tech 3: 0 and 1) */
    memset(s_skyTexCoords, 0, sizeof(s_skyTexCoords));

    for (i = 0; i < 6; i++) {
        int sky_mins_subd[2], sky_maxs_subd[2], s, t;

        RoundSkySide(i);
        if (sky_mins[0][i] >= sky_maxs[0][i] || sky_mins[1][i] >= sky_maxs[1][i])
            continue;

        sky_mins_subd[0] = (int)(sky_mins[0][i] * 4.0);
        sky_mins_subd[1] = (int)(sky_mins[1][i] * 4.0);
        sky_maxs_subd[0] = (int)(sky_maxs[0][i] * 4.0);
        sky_maxs_subd[1] = (int)(sky_maxs[1][i] * 4.0);
        sky_mins_subd[0] = ClampSubdivision(sky_mins_subd[0], -HALF_SKY_SUBDIVISIONS);
        sky_mins_subd[1] = ClampSubdivision(sky_mins_subd[1], -HALF_SKY_SUBDIVISIONS);
        sky_maxs_subd[0] = ClampSubdivision(sky_maxs_subd[0], -HALF_SKY_SUBDIVISIONS);
        sky_maxs_subd[1] = ClampSubdivision(sky_maxs_subd[1], -HALF_SKY_SUBDIVISIONS);

        /* iterate through the subdivisions */
        for (t = sky_mins_subd[1] + HALF_SKY_SUBDIVISIONS; t <= sky_maxs_subd[1] + HALF_SKY_SUBDIVISIONS; t++)
            for (s = sky_mins_subd[0] + HALF_SKY_SUBDIVISIONS; s <= sky_maxs_subd[0] + HALF_SKY_SUBDIVISIONS; s++)
                MakeSkyVec((float)((s - HALF_SKY_SUBDIVISIONS) * 0.25), (float)((t - HALF_SKY_SUBDIVISIONS) * 0.25), i,
                           s_skyTexCoords[t][s], s_skyPoints[t][s]);

        DrawSkySide(((void *)(shader->outerbox[sky_texorder[i]])), sky_mins_subd, sky_maxs_subd);
    }
}

static void FillCloudySkySide(const int mins[2], const int maxs[2], int addIndexes)
{
    int s, t;
    int vertexStart = tess.numVertices;
    int tHeight = maxs[1] - mins[1] + 1, sWidth = maxs[0] - mins[0] + 1;

    for (t = mins[1] + HALF_SKY_SUBDIVISIONS; t <= maxs[1] + HALF_SKY_SUBDIVISIONS; t++) {
        for (s = mins[0] + HALF_SKY_SUBDIVISIONS; s <= maxs[0] + HALF_SKY_SUBDIVISIONS; s++) {
            tess.positions[tess.numVertices][0] = s_skyPoints[t][s][0] + backEnd.view.origin[0];
            tess.positions[tess.numVertices][1] = s_skyPoints[t][s][1] + backEnd.view.origin[1];
            tess.positions[tess.numVertices][2] = s_skyPoints[t][s][2] + backEnd.view.origin[2];
            tess.texcoords[tess.numVertices][0] = s_skyTexCoords[t][s][0];
            tess.texcoords[tess.numVertices][1] = s_skyTexCoords[t][s][1];
            tess.numVertices++;
            if (tess.numVertices >= TESS_MAX_VERTICES)
                ri.Error(ERR_DROP, "SHADER_MAX_VERTEXES hit in FillCloudySkySide()\n");
        }
    }

    /* only add indexes for one pass, otherwise it would draw multiple times
     * for each pass */
    if (addIndexes) {
        for (t = 0; t < tHeight - 1; t++) {
            for (s = 0; s < sWidth - 1; s++) {
                tess.indices[tess.numIndices++] = vertexStart + s + t * sWidth;
                tess.indices[tess.numIndices++] = vertexStart + s + (t + 1) * sWidth;
                tess.indices[tess.numIndices++] = vertexStart + s + 1 + t * sWidth;
                tess.indices[tess.numIndices++] = vertexStart + s + (t + 1) * sWidth;
                tess.indices[tess.numIndices++] = vertexStart + s + 1 + (t + 1) * sWidth;
                tess.indices[tess.numIndices++] = vertexStart + s + 1 + t * sWidth;
            }
        }
    }
}

static void FillCloudBox(int stage)
{
    int i;

    for (i = 0; i < 6; i++) {
        int sky_mins_subd[2], sky_maxs_subd[2], s, t;
        const float MIN_T = -HALF_SKY_SUBDIVISIONS;

        /* still don't want to draw the bottom, even if fullClouds */
        if (i == 5)
            continue;

        RoundSkySide(i);
        if (sky_mins[0][i] >= sky_maxs[0][i] || sky_mins[1][i] >= sky_maxs[1][i])
            continue;

        sky_mins_subd[0] = myftol((float)(sky_mins[0][i] * 4.0));
        sky_mins_subd[1] = myftol((float)(sky_mins[1][i] * 4.0));
        sky_maxs_subd[0] = myftol((float)(sky_maxs[0][i] * 4.0));
        sky_maxs_subd[1] = myftol((float)(sky_maxs[1][i] * 4.0));

        sky_mins_subd[0] = ClampSubdivision(sky_mins_subd[0], -HALF_SKY_SUBDIVISIONS);
        if (sky_mins_subd[1] < MIN_T)
            sky_mins_subd[1] = (int)MIN_T;
        else if (sky_mins_subd[1] > HALF_SKY_SUBDIVISIONS)
            sky_mins_subd[1] = HALF_SKY_SUBDIVISIONS;
        sky_maxs_subd[0] = ClampSubdivision(sky_maxs_subd[0], -HALF_SKY_SUBDIVISIONS);
        if (sky_maxs_subd[1] < MIN_T)
            sky_maxs_subd[1] = (int)MIN_T;
        else if (sky_maxs_subd[1] > HALF_SKY_SUBDIVISIONS)
            sky_maxs_subd[1] = HALF_SKY_SUBDIVISIONS;

        /* iterate through the subdivisions */
        for (t = sky_mins_subd[1] + HALF_SKY_SUBDIVISIONS; t <= sky_maxs_subd[1] + HALF_SKY_SUBDIVISIONS; t++) {
            for (s = sky_mins_subd[0] + HALF_SKY_SUBDIVISIONS; s <= sky_maxs_subd[0] + HALF_SKY_SUBDIVISIONS; s++) {
                MakeSkyVec((float)((s - HALF_SKY_SUBDIVISIONS) * 0.25), (float)((t - HALF_SKY_SUBDIVISIONS) * 0.25), i, NULL,
                           s_skyPoints[t][s]);
                s_skyTexCoords[t][s][0] = s_cloudTexCoords[i][t][s][0];
                s_skyTexCoords[t][s][1] = s_cloudTexCoords[i][t][s][1];
            }
        }

        /* only add indexes for first stage */
        FillCloudySkySide(sky_mins_subd, sky_maxs_subd, stage == 0);
    }
}

/* input: a shaderCommands_t (tess); the vertexes go into tess */
void __cdecl R_BuildCloudData(void *input)
{
    const shader_t *shader =
        ((const shader_t *)(((const shaderCommands_t *)input)->shader));
    int i;

    sky_min = 0.00390625f;   /* 1 / 256 (id Tech 3: FIXME: not correct?) */
    sky_max = 0.99609375f;   /* 255 / 256 */

    /* set up for drawing */
    tess.numIndices = 0;
    tess.numVertices = 0;

    if (shader->cloudHeight) {
        for (i = 0; i < 8; i++) {
            if (!((const uint32_t *)(tess.xstages))[i])
                break;
            FillCloudBox(i);
        }
    }
}

/* Called when a sky shader is parsed. */
void __cdecl R_InitSkyTexCoords(float heightCloud)
{
    const double radiusWorld = 4096;
    const double heightSq = (double)heightCloud * heightCloud;
    int i, s, t;
    float p, skyVec[3], v[3];

    /* init zfar so MakeSkyVec works even though a world hasn't been bounded */
    backEnd.view.zFar = 1024;

    for (i = 0; i < 6; i++) {
        for (t = 0; t <= SKY_SUBDIVISIONS; t++) {
            float tf = (float)((t - HALF_SKY_SUBDIVISIONS) * 0.25);
            for (s = 0; s <= SKY_SUBDIVISIONS; s++) {
                double sq0, sq1, sq2, root;

                /* compute vector from view origin to sky side integral point */
                MakeSkyVec((float)((s - HALF_SKY_SUBDIVISIONS) * 0.25), tf, i, NULL, skyVec);

                /* compute parametric value 'p' that intersects with cloud layer */
                sq2 = (double)skyVec[2] * skyVec[2];
                sq0 = (double)skyVec[0] * skyVec[0];
                sq1 = (double)skyVec[1] * skyVec[1];
                root = sqrt(sq2 * 16777216.0 /* radiusWorld squared */ + 2 * sq0 * radiusWorld * heightCloud + sq0 * heightSq +
                            2 * sq1 * radiusWorld * heightCloud + sq1 * heightSq + 2 * sq2 * radiusWorld * heightCloud +
                            sq2 * heightSq);
                p = (float)((1.0 / (2 * (sq1 + sq0 + sq2))) * (2 * root - 2 * skyVec[2] * radiusWorld));

                /* compute intersection point based on p */
                v[0] = skyVec[0] * p;
                v[1] = skyVec[1] * p;
                v[2] = (float)(skyVec[2] * p + 4096.0f);

                /* compute vector from world origin to intersection point 'v' */
                VectorNormalize(v);

                s_cloudTexCoords[i][t][s][0] = tr_sky_acosf(v[0]);
                s_cloudTexCoords[i][t][s][1] = tr_sky_acosf(v[1]);
            }
        }
    }
}

/* ---- the sun ------------------------------------------------------------ */

static void AddSunVertex(const float xyz[3], float s, float t)
{
    int n = tess.numVertices;
    tess.positions[n][0] = xyz[0];
    tess.positions[n][1] = xyz[1];
    tess.positions[n][2] = xyz[2];
    tess.texcoords[n][0] = s;
    tess.texcoords[n][1] = t;
    tess.vertexColors[n][0] = 255;
    tess.vertexColors[n][1] = 255;
    tess.vertexColors[n][2] = 255;
    tess.numVertices++;
}

void __cdecl RB_DrawSun(void)
{
    float size, dist, origin[3], vec1[3], vec2[3], temp[3];
    int k;

    if (!backEnd.skyRenderedThisView)
        return;
    if (!r_drawSun->integer)
        return;
    qglLoadMatrixf(backEnd.view.worldModelMatrix);
    qglTranslatef(backEnd.view.origin[0], backEnd.view.origin[1], backEnd.view.origin[2]);

    dist = (float)(backEnd.view.zFar / 1.75);   /* div sqrt(3) */
    size = (float)(dist * 0.4);

    for (k = 0; k < 3; k++)
        origin[k] = tr.sunDirection[k] * dist;
    PerpendicularVector(vec1, tr.sunDirection);
    CrossProduct(tr.sunDirection, vec1, vec2);
    for (k = 0; k < 3; k++) {
        vec1[k] = vec1[k] * size;
        vec2[k] = vec2[k] * size;
    }

    /* farthest depth range */
    qglDepthRange(1.0, 1.0);

    RB_BeginSurface(((void *)(tr.sunShader)), tess.fogNum);
    for (k = 0; k < 3; k++) temp[k] = origin[k] - vec1[k] - vec2[k];
    AddSunVertex(temp, 0, 0);
    for (k = 0; k < 3; k++) temp[k] = origin[k] + vec1[k] - vec2[k];
    AddSunVertex(temp, 0, 1);
    for (k = 0; k < 3; k++) temp[k] = origin[k] + vec1[k] + vec2[k];
    AddSunVertex(temp, 1, 1);
    for (k = 0; k < 3; k++) temp[k] = origin[k] - vec1[k] + vec2[k];
    AddSunVertex(temp, 1, 0);

    tess.indices[tess.numIndices++] = 0;
    tess.indices[tess.numIndices++] = 1;
    tess.indices[tess.numIndices++] = 2;
    tess.indices[tess.numIndices++] = 0;
    tess.indices[tess.numIndices++] = 2;
    tess.indices[tess.numIndices++] = 3;
    tess.hasVertexColors = 1;   /* Alice */
    RB_EndSurface();

    /* back to normal depth range */
    qglDepthRange(0.0, 1.0);
}

/* All of the visible sky triangles are in tess. */
void __cdecl RB_StageIteratorSky(void)
{
    const shader_t *shader;

    if (r_fastsky->integer)
        return;

    /* go through all the polygons and project them onto the sky box to see
     * which blocks on each side need to be drawn */
    RB_ClipSkyPolygons(&tess);

    /* r_showsky will let all the sky blocks be drawn in front of everything
     * to allow developers to see how much sky is getting sucked in */
    if (r_showsky->integer)
        qglDepthRange(0.0, 0.0);
    else
        qglDepthRange(1.0, 1.0);

    /* draw the outer skybox */
    shader = ((const shader_t *)(tess.shader));
    if (shader->outerbox[0] && shader->outerbox[0] != tr.defaultImage) {
        qglColor3f(tr.identityLight, tr.identityLight, tr.identityLight);
        qglPushMatrix();
        GL_State(0);
        qglTranslatef(backEnd.view.origin[0], backEnd.view.origin[1], backEnd.view.origin[2]);
        DrawSkyBox(((const shader_t *)(tess.shader)));
        qglPopMatrix();
    }

    /* generate the vertexes for all the clouds, which will be drawn by the
     * generic shader routine */
    R_BuildCloudData(&tess);
    RB_StageIteratorGeneric();

    /* back to normal depth range */
    qglDepthRange(0.0, 1.0);

    /* note that sky was drawn so we will draw a sun later */
    backEnd.skyRenderedThisView = 1;
}
