/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

/* tr_shade_calc.c: vertex deforms, colour/alpha/fog generators,
 * texture-coordinate generators and modifiers, entity lighting
 * (RB_CalcDiffuseColor, RB_CalcSpecularAlpha), and TIKI/skeletal surfaces. */
#include <math.h>
#include <stdint.h>
#include <string.h>
#include "tr_local.h"
#include "../qcommon/tiki.h"

float fogTexCoords[TESS_MAX_VERTICES][2];

#define SHADER_NAME ((const char *)(tess.shader))
#define CURRENT_ENTITY ((const trRefEntity_t *)(backEnd.currentEntity))

enum
{
    ERR_DROP_LEVEL = 1,
    PRINT_WARNING_LEVEL = 3
};
enum
{
    FOGNUM_FARPLANE = 9999
};

/* deformStage_t (id Tech 3 layout) */
typedef struct deformStage_s {
    int32_t deformation;                /* 0x00 */
    float moveVector[3];                /* 0x04 */
    waveForm_t deformationWave;   /* 0x10 */
    float deformationSpread;            /* 0x24 */
    float bulgeWidth;                   /* 0x28 */
    float bulgeHeight;                  /* 0x2c */
    float bulgeSpeed;                   /* 0x30 */
} deformStage_t;

/* The original clamps a float at zero through its bits: a set sign bit
 * (negative, -0 or a negative NaN) gives +0. */
static float ZeroIfSignSet(float f)
{
    uint32_t bits;
    memcpy(&bits, &f, 4);
    if (bits >> 31)
        bits = 0;
    memcpy(&f, &bits, 4);
    return f;
}

/* The original converts with __ftol2_sse (cvttsd2si) or fistp with chop: both
 * truncate, and give 0x80000000 outside the int range or for a NaN. The
 * compiler's (int) under /arch:IA32 may go through a 64-bit conversion, so the
 * range is checked here. */
static int FloatToInt(double value)
{
    if (!(value > -2147483649.0 && value < 2147483648.0))
        return (int)0x80000000;
    return (int)value;
}

/* myftol and its inlined copies: fistp in the FPU's rounding mode, which the
 * game leaves at round to nearest (ties to even); 0x80000000 outside the int
 * range or for a NaN. */
static int RoundToInt(double value)
{
    long long i;
    double fraction;
    if (!(value >= -2147483648.5 && value < 2147483647.5))
        return (int)0x80000000;
    i = (long long)floor(value);
    fraction = value - (double)i;
    if (fraction > 0.5 || (fraction == 0.5 && (i & 1)))
        i++;
    return (int)i;
}

/* (int) truncates like the original's fistp with chop; colours take the low
 * byte. */
static unsigned char ScaledByte(int value, float scale)
{
    return (unsigned char)(int)((double)value * scale);
}

static const int edgeVerts[6][2] = { { 0, 1 }, { 0, 2 }, { 0, 3 }, { 1, 2 }, { 1, 3 }, { 2, 3 } };

/* the far-plane fog's fog_t inside tr.view (+0x208) */
static const fog_t *FarPlaneFog(void)
{
    return (const fog_t *)(const void *)((const unsigned char *)&tr.view + 0x208);
}

/* ==========================================================================
 * Deforms
 * ========================================================================== */

static const float *TableForFunc(int func)
{
    switch (func) {
    case 1: return tr.sinTable;
    case 2: return tr.squareTable;
    case 3: return tr.triangleTable;
    case 4: return tr.sawToothTable;
    case 5: return tr.inverseSawToothTable;
    default: break;
    }
    ri.Error(ERR_DROP_LEVEL, "TableForFunc called with invalid function '%d' in shader '%s'\n", func, SHADER_NAME);
    return NULL;
}

void __cdecl RB_CalcDeformNormals(deformStage_t *ds)
{
    int i;
    float *xyz = tess.positions[0];
    float *normal = tess.normals[0];

    for (i = 0; i < tess.numVertices; i++, xyz += 4, normal += 4) {
        float scale;
        scale = R_NoiseGet4f(xyz[0] * 0.98f, xyz[1] * 0.98f, xyz[2] * 0.98f,
                             ds->deformationWave.frequency * backEnd.refdef.floatTime);
        normal[0] += ds->deformationWave.amplitude * scale;
        scale = R_NoiseGet4f((float)(100.0 + (double)xyz[0] * 0.98f), xyz[1] * 0.98f, xyz[2] * 0.98f,
                             ds->deformationWave.frequency * backEnd.refdef.floatTime);
        normal[1] += ds->deformationWave.amplitude * scale;
        scale = R_NoiseGet4f((float)(200.0 + (double)xyz[0] * 0.98f), xyz[1] * 0.98f, xyz[2] * 0.98f,
                             ds->deformationWave.frequency * backEnd.refdef.floatTime);
        normal[2] += ds->deformationWave.amplitude * scale;
        VectorNormalizeFast(normal);
    }
}

void __cdecl RB_CalcBulgeVertexes(deformStage_t *ds)
{
    int i;
    const float *st = tess.texcoords[0];
    float *xyz = tess.positions[0];
    const float *normal = tess.normals[0];
    float now = (float)((double)ds->bulgeSpeed * backEnd.refdef.time * 0.001);

    for (i = 0; i < tess.numVertices; i++, xyz += 4, st += 4, normal += 4) {
        int off = FloatToInt(((double)st[0] * ds->bulgeWidth + now) * 162.97465515136719);
        float scale = tr.sinTable[off & FUNCTABLE_MASK] * ds->bulgeHeight;
        xyz[0] = (float)(xyz[0] + (double)normal[0] * scale);
        xyz[1] = (float)(xyz[1] + (double)normal[1] * scale);
        xyz[2] = (float)(xyz[2] + (double)normal[2] * scale);
    }
}

/* DeformText: the quad becomes a row of characters from the font image. */
void __cdecl DeformText(const char *text)
{
    int i, len;
    float origin[3], width[3], height[3], mid[3];
    float bottom, top, scale;
    unsigned char color[4];

    height[0] = 0;
    height[1] = 0;
    height[2] = -1;
    CrossProduct(tess.normals[0], height, width);

    mid[0] = mid[1] = mid[2] = 0;
    bottom = 999999;
    top = -999999;
    for (i = 0; i < 4; i++) {
        mid[0] = tess.positions[i][0] + mid[0];
        mid[1] = tess.positions[i][1] + mid[1];
        mid[2] = tess.positions[i][2] + mid[2];
        if (tess.positions[i][2] < bottom) bottom = tess.positions[i][2];
        if (tess.positions[i][2] > top) top = tess.positions[i][2];
    }
    origin[0] = (float)(mid[0] * 0.25);
    origin[1] = (float)(mid[1] * 0.25);
    origin[2] = (float)(mid[2] * 0.25);

    height[0] = 0;
    height[1] = 0;
    height[2] = (float)(((double)top - bottom) * 0.5);
    {
        double s = height[2] * -0.75;
        width[0] = (float)(width[0] * s);
        width[1] = (float)(width[1] * s);
        width[2] = (float)(width[2] * s);
    }

    len = (int)strlen(text);
    scale = (float)(len - 1);
    origin[0] = (float)(origin[0] + (double)scale * width[0]);
    origin[1] = (float)(origin[1] + (double)scale * width[1]);
    origin[2] = (float)(origin[2] + (double)scale * width[2]);

    tess.numIndices = 0;
    tess.numVertices = 0;
    color[0] = color[1] = color[2] = color[3] = 255;

    for (i = 0; i < len; i++) {
        int ch = text[i] & 255;
        if (ch != ' ') {
            float frow = (float)((ch >> 4) * 0.0625);
            float fcol = (float)((ch & 15) * 0.0625);
            RB_AddQuadStampExt(origin, width, height, color, fcol, frow, (float)(fcol + 0.0625),
                               (float)(frow + 0.0625));
        }
        origin[0] = (float)(origin[0] - (double)width[0] * 2.0);
        origin[1] = (float)(origin[1] - (double)width[1] * 2.0);
        origin[2] = (float)(origin[2] - (double)width[2] * 2.0);
    }
}

static void GlobalVectorToLocal(const float *in, float *out)
{
    out[0] = (float)((double)in[0] * backEnd.orAxis[0][0] + (double)in[1] * backEnd.orAxis[0][1]
                     + (double)in[2] * backEnd.orAxis[0][2]);
    out[1] = (float)((double)in[0] * backEnd.orAxis[1][0] + (double)in[1] * backEnd.orAxis[1][1]
                     + (double)in[2] * backEnd.orAxis[1][2]);
    out[2] = (float)((double)in[0] * backEnd.orAxis[2][0] + (double)in[1] * backEnd.orAxis[2][1]
                     + (double)in[2] * backEnd.orAxis[2][2]);
}

/* AutospriteDeform: each quad faces the viewer. Alice drops on odd counts. */
static void AutospriteDeform(void)
{
    int i, oldVerts;
    float *xyz;
    float mid[3], delta[3], left[3], up[3], leftDir[3], upDir[3];
    float radius;

    if (tess.numVertices & 3) {
        ri.Printf(PRINT_WARNING_LEVEL, "Autosprite shader %s had odd vertex count\n", SHADER_NAME);
        return;
    }
    if (tess.numIndices != (tess.numVertices >> 2) * 6) {
        ri.Printf(PRINT_WARNING_LEVEL, "Autosprite shader %s had odd index count\n", SHADER_NAME);
        return;
    }

    oldVerts = tess.numVertices;
    tess.numVertices = 0;
    tess.numIndices = 0;

    if (backEnd.currentEntity != &tr.worldEntity) {
        GlobalVectorToLocal(backEnd.view.axis[1], leftDir);
        GlobalVectorToLocal(backEnd.view.axis[2], upDir);
    } else {
        leftDir[0] = backEnd.view.axis[1][0];
        leftDir[1] = backEnd.view.axis[1][1];
        leftDir[2] = backEnd.view.axis[1][2];
        upDir[0] = backEnd.view.axis[2][0];
        upDir[1] = backEnd.view.axis[2][1];
        upDir[2] = backEnd.view.axis[2][2];
    }

    for (i = 0; i < oldVerts; i += 4) {
        xyz = tess.positions[i];
        mid[0] = (float)((((double)xyz[0] + xyz[4]) + xyz[8] + xyz[12]) * 0.25);
        mid[1] = (float)((((double)xyz[1] + xyz[5]) + xyz[9] + xyz[13]) * 0.25);
        mid[2] = (float)((((double)xyz[2] + xyz[6]) + xyz[10] + xyz[14]) * 0.25);
        delta[0] = xyz[0] - mid[0];
        delta[1] = xyz[1] - mid[1];
        delta[2] = xyz[2] - mid[2];
        radius = (float)(VectorLength(delta) * 0.707);

        left[0] = leftDir[0] * radius;
        left[1] = leftDir[1] * radius;
        left[2] = leftDir[2] * radius;
        up[0] = upDir[0] * radius;
        up[1] = upDir[1] * radius;
        up[2] = upDir[2] * radius;
        if (backEnd.view.isMirror) {
            left[0] = vec3_origin[0] - left[0];
            left[1] = vec3_origin[1] - left[1];
            left[2] = vec3_origin[2] - left[2];
        }
        RB_AddQuadStamp(mid, left, up, tess.vertexColors[i]);
    }
}

/* Autosprite2Deform: each quad turns around its long axis. Alice prints with
 * the Autosprite messages. */
static void Autosprite2Deform(void)
{
    int i, j, k, indexes;
    float *xyz;
    float forward[3];

    if (tess.numVertices & 3)
        ri.Printf(PRINT_WARNING_LEVEL, "Autosprite shader %s had odd vertex count", SHADER_NAME);
    if (tess.numIndices != (tess.numVertices >> 2) * 6)
        ri.Printf(PRINT_WARNING_LEVEL, "Autosprite shader %s had odd index count", SHADER_NAME);

    if (backEnd.currentEntity != &tr.worldEntity) {
        GlobalVectorToLocal(backEnd.view.axis[0], forward);
    } else {
        forward[0] = backEnd.view.axis[0][0];
        forward[1] = backEnd.view.axis[0][1];
        forward[2] = backEnd.view.axis[0][2];
    }

    for (i = 0, indexes = 0; i < tess.numVertices; i += 4, indexes += 6) {
        float lengths[2];
        int nums[2];
        float mid[2][3], major[3], minor[3];
        float *v1, *v2;

        xyz = tess.positions[i];
        nums[0] = nums[1] = 0;
        lengths[0] = lengths[1] = 999999;

        for (j = 0; j < 6; j++) {
            float l, temp[3];
            v1 = xyz + 4 * edgeVerts[j][0];
            v2 = xyz + 4 * edgeVerts[j][1];
            temp[0] = v1[0] - v2[0];
            temp[1] = v1[1] - v2[1];
            temp[2] = v1[2] - v2[2];
            l = (float)((double)temp[0] * temp[0] + (double)temp[1] * temp[1] + (double)temp[2] * temp[2]);
            if (l < lengths[0]) {
                nums[1] = nums[0];
                lengths[1] = lengths[0];
                nums[0] = j;
                lengths[0] = l;
            } else if (l < lengths[1]) {
                nums[1] = j;
                lengths[1] = l;
            }
        }

        for (j = 0; j < 2; j++) {
            v1 = xyz + 4 * edgeVerts[nums[j]][0];
            v2 = xyz + 4 * edgeVerts[nums[j]][1];
            mid[j][0] = (float)(((double)v1[0] + v2[0]) * 0.5);
            mid[j][1] = (float)(((double)v1[1] + v2[1]) * 0.5);
            mid[j][2] = (float)(((double)v1[2] + v2[2]) * 0.5);
        }

        major[0] = mid[1][0] - mid[0][0];
        major[1] = mid[1][1] - mid[0][1];
        major[2] = mid[1][2] - mid[0][2];
        CrossProduct(major, forward, minor);
        VectorNormalize(minor);

        for (j = 0; j < 2; j++) {
            float l;
            v1 = xyz + 4 * edgeVerts[nums[j]][0];
            v2 = xyz + 4 * edgeVerts[nums[j]][1];
            l = (float)(0.5 * sqrt(lengths[j]));
            for (k = 0; k < 5; k++) {
                if (tess.indices[indexes + k] == i + edgeVerts[nums[j]][0]
                    && tess.indices[indexes + k + 1] == i + edgeVerts[nums[j]][1])
                    break;
            }
            if (k == 5) {
                v1[0] = (float)(mid[j][0] + (double)minor[0] * l);
                v1[1] = (float)(mid[j][1] + (double)minor[1] * l);
                v1[2] = (float)(mid[j][2] + (double)minor[2] * l);
                l = -l;
                v2[0] = (float)(mid[j][0] + (double)minor[0] * l);
                v2[1] = (float)(mid[j][1] + (double)minor[1] * l);
                v2[2] = (float)(mid[j][2] + (double)minor[2] * l);
            } else {
                float m = -l;
                v1[0] = (float)(mid[j][0] + (double)minor[0] * m);
                v1[1] = (float)(mid[j][1] + (double)minor[1] * m);
                v1[2] = (float)(mid[j][2] + (double)minor[2] * m);
                v2[0] = (float)(mid[j][0] + (double)minor[0] * l);
                v2[1] = (float)(mid[j][1] + (double)minor[1] * l);
                v2[2] = (float)(mid[j][2] + (double)minor[2] * l);
            }
        }
    }
}

/* ==========================================================================
 * Colours and alphas
 * ========================================================================== */

void __cdecl RB_CalcColorFromEntity(unsigned char *dstColors)
{
    int i;
    uint32_t c;
    if (!backEnd.currentEntity) return;
    /* the whole RGBA word, scaled by identityLight as an integer */
    c = (uint32_t)FloatToInt((double)*(const int32_t *)(const void *)CURRENT_ENTITY->e.shaderRGBA * tr.identityLight);
    for (i = 0; i < tess.numVertices; i++) ((uint32_t *)dstColors)[i] = c;
}

void __cdecl RB_CalcColorFromOneMinusEntity(unsigned char *dstColors)
{
    int i;
    unsigned char inverse[4];
    if (!backEnd.currentEntity) return;
    inverse[0] = (unsigned char)(255 - CURRENT_ENTITY->e.shaderRGBA[0]);
    inverse[1] = (unsigned char)(255 - CURRENT_ENTITY->e.shaderRGBA[1]);
    inverse[2] = (unsigned char)(255 - CURRENT_ENTITY->e.shaderRGBA[2]);
    inverse[3] = (unsigned char)(255 - CURRENT_ENTITY->e.shaderRGBA[3]);
    for (i = 0; i < tess.numVertices; i++) memcpy(dstColors + 4 * i, inverse, 4);
}

void __cdecl RB_CalcColorFromConstant(unsigned char *dstColors, const unsigned char *constantColor)
{
    int i;
    for (i = 0; i < tess.numVertices; i++) memcpy(dstColors + 4 * i, constantColor, 4);
}

void __cdecl RB_CalcAlphaFromConstant(unsigned char *dstColors, int constAlpha)
{
    int i;
    for (i = 0; i < tess.numVertices; i++) dstColors[4 * i + 3] = (unsigned char)constAlpha;
}

/* RB_CalcAlphaFromDot: the alpha from the normal's facing to the viewer,
 * mapped from 0-1 onto alphaMin-alphaMax. */
void __cdecl RB_CalcAlphaFromDot(unsigned char *dstColors, float alphaMin, float alphaMax)
{
    int i;
    double range = (double)alphaMax - alphaMin;
    for (i = 0; i < tess.numVertices; i++) {
        float v[3], dot;
        v[0] = backEnd.orViewOrigin[0] - tess.positions[i][0];
        v[1] = backEnd.orViewOrigin[1] - tess.positions[i][1];
        v[2] = backEnd.orViewOrigin[2] - tess.positions[i][2];
        VectorNormalizeFast(v);
        dot = (float)((double)tess.normals[i][0] * v[0] + (double)tess.normals[i][1] * v[1]
                      + (double)tess.normals[i][2] * v[2]);
        dot = ZeroIfSignSet(dot);
        dstColors[4 * i + 3] = (unsigned char)(int)(((double)dot * range + alphaMin) * 255.0);
    }
}

/* RB_CalcAlphaFromOneMinusDot: (1 - dot) squared, held at 1 at most. */
void __cdecl RB_CalcAlphaFromOneMinusDot(unsigned char *dstColors, float alphaMin, float alphaMax)
{
    int i;
    double range = (double)alphaMax - alphaMin;
    for (i = 0; i < tess.numVertices; i++) {
        float v[3], t, over;
        double dot;
        v[0] = backEnd.orViewOrigin[0] - tess.positions[i][0];
        v[1] = backEnd.orViewOrigin[1] - tess.positions[i][1];
        v[2] = backEnd.orViewOrigin[2] - tess.positions[i][2];
        VectorNormalizeFast(v);
        dot = (double)tess.normals[i][0] * v[0] + (double)tess.normals[i][1] * v[1] + (double)tess.normals[i][2] * v[2];
        t = (float)(1.0 - dot);
        t = t * t;
        over = ZeroIfSignSet((float)((double)t - 1.0));
        t = t - over;
        dstColors[4 * i + 3] = (unsigned char)(int)(((double)t * range + alphaMin) * 255.0);
    }
}

void __cdecl RB_CalcAlphaFromEntity(unsigned char *dstColors)
{
    int i;
    if (!backEnd.currentEntity) return;
    for (i = 0; i < tess.numVertices; i++) dstColors[4 * i + 3] = CURRENT_ENTITY->e.shaderRGBA[3];
}

void __cdecl RB_CalcAlphaFromOneMinusEntity(unsigned char *dstColors)
{
    int i;
    unsigned char alpha;
    if (!backEnd.currentEntity) return;
    /* Deliberate fix: the original subtracts from 255 twice (cl = 255 - a,
     * then dl = 255 - cl) and writes the entity alpha itself. No shipped
     * Alice shader uses alphaGen oneMinusEntity. */
    alpha = (unsigned char)(255 - CURRENT_ENTITY->e.shaderRGBA[3]);
    for (i = 0; i < tess.numVertices; i++) dstColors[4 * i + 3] = alpha;
}

/* The _Alpha fog modulations scale by 1 - tess.fogDensity (Alice). */
void __cdecl RB_CalcModulateRGBAsByFog_Alpha(unsigned char *colors)
{
    int i;
    for (i = 0; i < tess.numVertices; i++, colors += 4) {
        float f = 1.0f - tess.fogDensity[i];
        colors[0] = ScaledByte(colors[0], f);
        colors[1] = ScaledByte(colors[1], f);
        colors[2] = ScaledByte(colors[2], f);
        colors[3] = ScaledByte(colors[3], f);
    }
}

void __cdecl RB_CalcModulateColorsByFog_Alpha(unsigned char *colors)
{
    int i;
    for (i = 0; i < tess.numVertices; i++, colors += 4) {
        float f = 1.0f - tess.fogDensity[i];
        colors[0] = ScaledByte(colors[0], f);
        colors[1] = ScaledByte(colors[1], f);
        colors[2] = ScaledByte(colors[2], f);
    }
}

void __cdecl RB_CalcModulateAlphasByFog_Alpha(unsigned char *colors)
{
    int i;
    for (i = 0; i < tess.numVertices; i++, colors += 4) {
        float f = 1.0f - tess.fogDensity[i];
        colors[3] = ScaledByte(colors[3], f);
    }
}

/* RB_CalcAlphaFogBlend: the fog's colour with the density as alpha. */
void __cdecl RB_CalcAlphaFogBlend(unsigned char *colors)
{
    int i;
    const fog_t *fog;
    if (tess.fogNum == FOGNUM_FARPLANE)
        fog = FarPlaneFog();
    else
        fog = ((const fog_t *)(((const world_t *)(tr.world))->fogs)) + tess.fogNum;
    for (i = 0; i < tess.numVertices; i++, colors += 4) {
        memcpy(colors, &fog->colorInt, 4);
        colors[3] = (unsigned char)(int)(tess.fogDensity[i] * 255.0);
    }
}

/* RB_CalcAlphaFogFarPlaneDensities: distance to the viewer over the far
 * plane's fog length, held at 1. */
void __cdecl RB_CalcAlphaFogFarPlaneDensities(void)
{
    int i;
    float oolen = tr.view.known.fogOolen;
    for (i = 0; i < tess.numVertices; i++) {
        float v[3], lengthSq, d, over;
        v[0] = tess.positions[i][0] - backEnd.orViewOrigin[0];
        v[1] = tess.positions[i][1] - backEnd.orViewOrigin[1];
        v[2] = tess.positions[i][2] - backEnd.orViewOrigin[2];
        lengthSq = (float)((double)v[0] * v[0] + (double)v[1] * v[1] + (double)v[2] * v[2]);
        d = (float)((double)Q_rsqrt(lengthSq) * lengthSq * oolen);
        over = ZeroIfSignSet((float)(d - 1.0));
        tess.fogDensity[i] = d - over;
    }
}

/* ==========================================================================
 * Texture coordinates
 * ========================================================================== */

/* refEntity_t +0xf0/+0xf2: signed shorts that replace a scroll, offset or
 * rotate value of 1234567 (Alice). */
#define ENTITY_TEXMOD_SHORT(i) (*(const int16_t *)(const void *)((const unsigned char *)CURRENT_ENTITY + 0xf0 + 2 * (i)))
#define TEXMOD_FROM_ENTITY 1234567.0f

void __cdecl RB_CalcEnvironmentTexCoords(float *st)
{
    int i;
    for (i = 0; i < tess.numVertices; i++, st += 2) {
        float viewer[3], d, reflected1, reflected2;
        viewer[0] = backEnd.orViewOrigin[0] - tess.positions[i][0];
        viewer[1] = backEnd.orViewOrigin[1] - tess.positions[i][1];
        viewer[2] = backEnd.orViewOrigin[2] - tess.positions[i][2];
        VectorNormalizeFast(viewer);
        d = (float)((double)tess.normals[i][0] * viewer[0] + (double)tess.normals[i][1] * viewer[1]
                    + (double)tess.normals[i][2] * viewer[2]);
        reflected1 = (float)((double)tess.normals[i][1] * 2.0 * d - viewer[1]);
        reflected2 = (float)((double)tess.normals[i][2] * 2.0 * d - viewer[2]);
        st[0] = (float)(reflected1 * 0.5 + 0.5);
        st[1] = (float)(0.5 - reflected2 * 0.5);
    }
}

__declspec(noinline) void __cdecl RB_CalcTurbulentTexCoords(const waveForm_t *wf, float *st)
{
    int i;
    float now = (float)((double)wf->frequency * backEnd.refdef.floatTime + wf->phase);
    for (i = 0; i < tess.numVertices; i++, st += 2) {
        const float *xyz = tess.positions[i];
        int s = FloatToInt((((double)xyz[2] + xyz[0]) * 0.0078125 * 0.125 + now) * 1024.0);
        int t;
        st[0] = (float)(st[0] + (double)tr.sinTable[s & FUNCTABLE_MASK] * wf->amplitude);
        t = FloatToInt(((double)xyz[1] * 0.0078125 * 0.125 + now) * 1024.0);
        st[1] = (float)(st[1] + (double)tr.sinTable[t & FUNCTABLE_MASK] * wf->amplitude);
    }
}

__declspec(noinline) void __cdecl RB_CalcScaleTexCoords(const float scale[2], float *st)
{
    int i;
    for (i = 0; i < tess.numVertices; i++, st += 2) {
        st[0] = scale[0] * st[0];
        st[1] = scale[1] * st[1];
    }
}

/* RB_CalcOffsetTexCoords (Alice): a fixed offset, or the entity's shorts in
 * 1/16384 units. */
__declspec(noinline) void __cdecl RB_CalcOffsetTexCoords(const float offset[2], float *st)
{
    int i;
    float s, t;
    if (offset[0] == TEXMOD_FROM_ENTITY) s = (float)(ENTITY_TEXMOD_SHORT(0) * 6.103515625e-05);
    else s = offset[0];
    if (offset[1] == TEXMOD_FROM_ENTITY) t = (float)(ENTITY_TEXMOD_SHORT(1) * 6.103515625e-05);
    else t = offset[1];
    for (i = 0; i < tess.numVertices; i++, st += 2) {
        st[0] = st[0] + s;
        st[1] = st[1] + t;
    }
}

/* RB_CalcParallaxTexCoords (Alice): shifts by the view origin. */
void __cdecl RB_CalcParallaxTexCoords(const float rate[2], float *st)
{
    int i;
    float s = rate[0] * tr.refdef.vieworg[0];
    float t = rate[1] * tr.refdef.vieworg[1];
    for (i = 0; i < tess.numVertices; i++, st += 2) {
        st[0] = st[0] + s;
        st[1] = t + st[1];
    }
}

/* the map compiler's texture axes: floor, ceiling, west, east, south, north */
static const float rb_baseaxis[18][3] = {
    { 0, 0, 1 }, { 1, 0, 0 }, { 0, -1, 0 },
    { 0, 0, -1 }, { 1, 0, 0 }, { 0, -1, 0 },
    { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, -1 },
    { -1, 0, 0 }, { 0, 1, 0 }, { 0, 0, -1 },
    { 0, 1, 0 }, { 1, 0, 0 }, { 0, 0, -1 },
    { 0, -1, 0 }, { 1, 0, 0 }, { 0, 0, -1 }
};

/* RB_TextureAxisFromPlane (Alice): exact axis normals pick their axis
 * directly; otherwise the closest of the six. */
void __cdecl RB_TextureAxisFromPlane(const float *normal, float *xv, float *yv)
{
    int bestaxis, i;
    if (normal[0] == 1.0f) bestaxis = 2;
    else if (normal[0] == -1.0f) bestaxis = 3;
    else if (normal[1] == 1.0f) bestaxis = 4;
    else if (normal[1] == -1.0f) bestaxis = 5;
    else if (normal[2] == 1.0f) bestaxis = 0;
    else if (normal[2] == -1.0f) bestaxis = 1;
    else {
        float best = 0;
        bestaxis = 0;
        for (i = 0; i < 6; i++) {
            float dot = (float)((double)normal[0] * rb_baseaxis[i * 3][0] + (double)normal[1] * rb_baseaxis[i * 3][1]
                                + (double)normal[2] * rb_baseaxis[i * 3][2]);
            if (dot > best) {
                best = dot;
                bestaxis = i;
            }
        }
    }
    xv[0] = rb_baseaxis[bestaxis * 3 + 1][0];
    xv[1] = rb_baseaxis[bestaxis * 3 + 1][1];
    xv[2] = rb_baseaxis[bestaxis * 3 + 1][2];
    yv[0] = rb_baseaxis[bestaxis * 3 + 2][0];
    yv[1] = rb_baseaxis[bestaxis * 3 + 2][1];
    yv[2] = rb_baseaxis[bestaxis * 3 + 2][2];
}

void __cdecl RB_QuakeTextureVecs(const float *normal, const float scale[2], float mappingVecs[2][3])
{
    RB_TextureAxisFromPlane(normal, mappingVecs[0], mappingVecs[1]);
    mappingVecs[0][0] = scale[0] * mappingVecs[0][0];
    mappingVecs[0][1] = mappingVecs[0][1] * scale[0];
    mappingVecs[0][2] = mappingVecs[0][2] * scale[0];
    mappingVecs[1][0] = scale[1] * mappingVecs[1][0];
    mappingVecs[1][1] = mappingVecs[1][1] * scale[1];
    mappingVecs[1][2] = scale[1] * mappingVecs[1][2];
}

/* RB_CalcMacroTexCoords (Alice): world-aligned coordinates from the vertex
 * normal's map axis, over the first stage image's size. */
void __cdecl RB_CalcMacroTexCoords(const float scale[2], float *st)
{
    int i;
    const shader_t *shader = ((const shader_t *)(tess.shader));
    const shaderStage_t *stage = ((const shaderStage_t *)(shader->unfoggedStages[0]));
    const image_t *image = ((const image_t *)(stage->bundle[0].image[0]));
    float width = (float)image->uploadWidth;
    float height = (float)image->uploadHeight;

    for (i = 0; i < tess.numVertices; i++, st += 2) {
        float vecs[2][3];
        const float *xyz = tess.positions[i];
        RB_TextureAxisFromPlane(tess.normals[i], vecs[0], vecs[1]);
        vecs[0][0] = scale[0] * vecs[0][0];
        vecs[0][1] = scale[0] * vecs[0][1];
        vecs[0][2] = scale[0] * vecs[0][2];
        vecs[1][0] = scale[1] * vecs[1][0];
        vecs[1][1] = scale[1] * vecs[1][1];
        vecs[1][2] = scale[1] * vecs[1][2];
        st[0] = (float)(((double)xyz[0] * vecs[0][0] + (double)xyz[1] * vecs[0][1] + (double)xyz[2] * vecs[0][2])
                        / width);
        st[1] = (float)(((double)xyz[0] * vecs[1][0] + (double)xyz[1] * vecs[1][1] + (double)xyz[2] * vecs[1][2])
                        / height);
    }
}

/* RB_CalcScrollTexCoords: Alice takes a speed of 1234567 from the entity's
 * shorts in 1/2048 units. */
__declspec(noinline) void __cdecl RB_CalcScrollTexCoords(const float scrollSpeed[2], float *st)
{
    int i;
    float timeScale = backEnd.refdef.floatTime;
    float adjustedScrollS, adjustedScrollT;

    if (scrollSpeed[0] == TEXMOD_FROM_ENTITY)
        adjustedScrollS = (float)(ENTITY_TEXMOD_SHORT(0) * 0.00048828125 * timeScale);
    else
        adjustedScrollS = scrollSpeed[0] * timeScale;
    if (scrollSpeed[1] == TEXMOD_FROM_ENTITY)
        adjustedScrollT = (float)(ENTITY_TEXMOD_SHORT(1) * 0.00048828125 * timeScale);
    else
        adjustedScrollT = timeScale * scrollSpeed[1];

    adjustedScrollS = (float)(adjustedScrollS - floor(adjustedScrollS));
    adjustedScrollT = (float)(adjustedScrollT - floor(adjustedScrollT));

    for (i = 0; i < tess.numVertices; i++, st += 2) {
        st[0] = st[0] + adjustedScrollS;
        st[1] = adjustedScrollT + st[1];
    }
}

/* Called by RB_CalcRotateTexCoords; noinline keeps WhiteRabbit's detour on
 * that path too. */
__declspec(noinline) void __cdecl RB_CalcTransformTexCoords(const texModInfo_t *tmi, float *st)
{
    int i;
    for (i = 0; i < tess.numVertices; i++, st += 2) {
        float s = st[0];
        float t = st[1];
        st[0] = (float)((double)s * tmi->matrix[0][0] + (double)t * tmi->matrix[1][0] + tmi->translate[0]);
        st[1] = (float)((double)s * tmi->matrix[0][1] + (double)t * tmi->matrix[1][1] + tmi->translate[1]);
    }
}

/* RB_CalcRotateTexCoords: Alice takes a speed of 1234567 from the entity's
 * first short in 1/64 degrees. */
void __cdecl RB_CalcRotateTexCoords(float degsPerSecond, float *st)
{
    float timeScale = backEnd.refdef.floatTime;
    float degs, sinValue, cosValue;
    int index;
    texModInfo_t tmi;

    if (degsPerSecond == TEXMOD_FROM_ENTITY)
        degs = (float)-(ENTITY_TEXMOD_SHORT(0) * 0.015625 * timeScale);
    else
        degs = (float)(-(double)degsPerSecond * timeScale);
    index = FloatToInt(degs * 2.8444445133209229);
    sinValue = tr.sinTable[index & FUNCTABLE_MASK];
    cosValue = tr.sinTable[(index + FUNCTABLE_SIZE / 4) & FUNCTABLE_MASK];

    tmi.matrix[0][0] = cosValue;
    tmi.matrix[1][0] = -sinValue;
    tmi.translate[0] = (float)(0.5 - 0.5 * cosValue + 0.5 * sinValue);
    tmi.matrix[0][1] = sinValue;
    tmi.matrix[1][1] = cosValue;
    tmi.translate[1] = (float)(0.5 - 0.5 * sinValue - 0.5 * cosValue);
    RB_CalcTransformTexCoords(&tmi, st);
}

/* ==========================================================================
 * TIKI meshes
 * ========================================================================== */

#define I32AT(p, o) (*(const int32_t *)(const void *)((const unsigned char *)(p) + (o)))
#define F32AT(p, o) (*(const float *)(const void *)((const unsigned char *)(p) + (o)))

/* A TIKI vertex: three unsigned 16-bit coordinates, then the normal's
 * latitude and longitude bytes. Alice keeps the early id Tech 3 decode, whose
 * y is sin(lat) * sin(lng). */
static void DecodeTikiNormal(int16_t packed, float *normal)
{
    int lat = ((packed >> 8) & 0xff) * (FUNCTABLE_SIZE / 256);
    int lng = (packed & 0xff) * (FUNCTABLE_SIZE / 256);
    normal[0] = tr.sinTable[(lat + FUNCTABLE_SIZE / 4) & FUNCTABLE_MASK] * tr.sinTable[lng];
    normal[1] = tr.sinTable[lat] * tr.sinTable[lng];
    normal[2] = tr.sinTable[(lng + FUNCTABLE_SIZE / 4) & FUNCTABLE_MASK];
}

/* RB_LerpTikiVertexes (Alice): the entity's frame of a TIKI surface and its
 * old frame of the old surface into tess, after the current vertexes. Each frame has a scale
 * (+0x18) and an offset (+0x24); with a back lerp the offsets are folded into
 * origin, which the caller sees changed. */
void __cdecl RB_LerpTikiVertexes(const unsigned char *surf, const unsigned char *oldSurf, const unsigned char *newFrame,
                                 const unsigned char *oldFrame, float backlerp, float *origin, float scale,
                                 int numVerts)
{
    const trRefEntity_t *ent = CURRENT_ENTITY;
    int surfVerts = I32AT(surf, 0x48);
    const uint16_t *newXyz =
        (const uint16_t *)(const void *)(surf + I32AT(surf, 0x60) + (int16_t)ent->e.frame * surfVerts * 8);
    float frontlerp = 1.0f - backlerp;
    float newXyzScale[3];
    float *outXyz = tess.positions[tess.numVertices];
    float *outNormal = tess.normals[tess.numVertices];
    int i, j;

    for (j = 0; j < 3; j++) newXyzScale[j] = (float)((double)F32AT(newFrame, 0x18 + 4 * j) * frontlerp * scale);

    if (backlerp == 0) {
        for (i = 0; i < numVerts; i++, newXyz += 4, outXyz += 4, outNormal += 4) {
            for (j = 0; j < 3; j++)
                outXyz[j] = (float)(((double)newXyz[j] * newXyzScale[j] + origin[j])
                                    + (double)F32AT(newFrame, 0x24 + 4 * j) * scale);
            DecodeTikiNormal((int16_t)newXyz[3], outNormal);
        }
        return;
    }

    {
        const uint16_t *oldXyz = (const uint16_t *)(const void *)(oldSurf + I32AT(oldSurf, 0x60)
                                                                  + (int16_t)ent->e.oldframe * I32AT(oldSurf, 0x48) * 8);
        float oldXyzScale[3];
        double newOffsetScale = (double)frontlerp * scale;
        double oldOffsetScale = (double)backlerp * scale;
        for (j = 0; j < 3; j++) {
            oldXyzScale[j] = (float)((double)F32AT(oldFrame, 0x18 + 4 * j) * backlerp * scale);
            origin[j] = (float)((double)F32AT(oldFrame, 0x24 + 4 * j) * oldOffsetScale
                                + (double)F32AT(newFrame, 0x24 + 4 * j) * newOffsetScale + origin[j]);
        }
        for (i = 0; i < numVerts; i++, newXyz += 4, oldXyz += 4, outXyz += 4, outNormal += 4) {
            float newNormal[3], oldNormal[3];
            for (j = 0; j < 3; j++)
                outXyz[j] = (float)(((double)oldXyz[j] * oldXyzScale[j] + origin[j])
                                    + (double)newXyz[j] * newXyzScale[j]);
            DecodeTikiNormal((int16_t)newXyz[3], newNormal);
            DecodeTikiNormal((int16_t)oldXyz[3], oldNormal);
            for (j = 0; j < 3; j++)
                outNormal[j] = (float)((double)oldNormal[j] * backlerp + (double)newNormal[j] * frontlerp);
            VectorNormalize(outNormal);
        }
    }
}


enum { TIKI_MAX_COLLAPSE = 4800 };

/* RB_TikiMesh (Alice): a TIKI surface ({?, mesh, old mesh}) at the entity's
 * level of detail. Below the full vertex count, the mesh's collapse map
 * merges vertices and degenerate triangles are dropped. */
void __cdecl RB_TikiMesh(const uint32_t *surface)
{
    const trRefEntity_t *ent = CURRENT_ENTITY;
    const unsigned char *tiki = ((const unsigned char *)(ent->e.sphereTikiAddress));
    const unsigned char *oldFrame = ((const unsigned char *)(I32AT(ent, 0x1a8)));
    const unsigned char *frame = ((const unsigned char *)(ent->e.sphereFrameAddress));
    const unsigned char *mesh, *oldMesh;
    float backlerp, scale, origin[3];
    int numVerts, render, numTriIndexes, i;
    const int *triangles, *collapseMap;
    const float *st;
    int collapse[TIKI_MAX_COLLAPSE];

    if (!tiki || !oldFrame || !frame) return;
    mesh = ((const unsigned char *)(surface[1]));
    oldMesh = ((const unsigned char *)(surface[2]));

    if (r_lerpmodels->integer && (mesh != oldMesh || oldFrame != frame)) backlerp = ent->e.backlerp;
    else backlerp = 0;
    scale = ent->e.scale * F32AT(tiki, 0xa4);
    origin[0] = F32AT(tiki, 0xbc) * scale;
    origin[1] = F32AT(tiki, 0xc0) * scale;
    origin[2] = F32AT(tiki, 0xc4) * scale;

    numVerts = I32AT(mesh, 0x48);
    /* the entity's level of detail, a second one in portal views */
    render = FloatToInt((double)F32AT(ent, backEnd.view.isPortal ? 0x204 : 0x200) * numVerts);
    if (render < I32AT(mesh, 0x4c)) render = I32AT(mesh, 0x4c);
    /* Deliberate fix: the original returns only when the mesh minimum is 0 or
     * less; otherwise a level of detail of 0 builds triangles from
     * uninitialized collapse entries, and a negative one writes before the
     * collapse array. */
    if (render <= 0) return;
    if (render > numVerts) render = numVerts;

    RB_CheckOverflow(render, I32AT(mesh, 0x50));
    RB_LerpTikiVertexes(mesh, oldMesh, frame, oldFrame, backlerp, origin, scale, render);

    triangles = (const int *)(const void *)(mesh + I32AT(mesh, 0x54));
    collapseMap = (const int *)(const void *)(mesh + I32AT(mesh, 0x58));
    numTriIndexes = I32AT(mesh, 0x50) * 3;
    numVerts = I32AT(mesh, 0x48);
    if (render == numVerts) {
        for (i = 0; i < numTriIndexes; i++) tess.indices[tess.numIndices + i] = triangles[i] + tess.numVertices;
        tess.numIndices += numTriIndexes;
    } else {
        for (i = 0; i < render; i++) collapse[i] = i;
        for (i = render; i < numVerts; i++) collapse[i] = collapse[collapseMap[i]];
        for (i = 0; i < numTriIndexes; i += 3) {
            int a = collapse[triangles[i]];
            int b = collapse[triangles[i + 1]];
            int c = collapse[triangles[i + 2]];
            if (a == b || b == c || c == a) continue;
            tess.indices[tess.numIndices] = tess.numVertices + a;
            tess.indices[tess.numIndices + 1] = tess.numVertices + b;
            tess.indices[tess.numIndices + 2] = tess.numVertices + c;
            tess.numIndices += 3;
        }
    }

    st = (const float *)(const void *)(mesh + I32AT(mesh, 0x5c));
    for (i = 0; i < render; i++) {
        tess.texcoords[tess.numVertices + i][0] = st[i * 2];
        tess.texcoords[tess.numVertices + i][1] = st[i * 2 + 1];
    }
    tess.numVertices += render;
}

void __cdecl LocalMatrixTransformVector(const float *in, const float matrix[3][3], float *out)
{
    int j;
    for (j = 0; j < 3; j++)
        out[j] = (float)((double)in[0] * matrix[0][j] + (double)in[1] * matrix[1][j] + (double)in[2] * matrix[2][j]);
}

/* ==========================================================================
 * Curved PN triangles (skeletal meshes, r_skelsubdivision)
 * ========================================================================== */

#define ONE_THIRD 0.3333333432674408 /* (double)(1.0f / 3.0f) */
#define ONE_SIXTH 0.1666666716337204 /* (double)(1.0f / 6.0f) */

/* B: the cubic Bezier triangle at (u, v); each term is rounded to float
 * before it is added, and the sum starts from +0. */
static void B(float *out, const float cp[10][3], float u, float v)
{
    float w = (float)((1.0 - u) - v);
    double W3 = (double)w * 3.0;
    double t = (double)w * W3;
    double U3 = 3.0 * (double)u;
    double weight[10];
    int k, c;
    weight[0] = (double)w * w * w;
    weight[1] = (double)u * u * u;
    weight[2] = (double)v * v * v;
    weight[3] = (double)u * t;
    weight[4] = (double)u * W3 * u;
    weight[5] = t * v;
    weight[6] = (double)u * U3 * v;
    weight[7] = W3 * v * v;
    weight[8] = U3 * v * v;
    weight[9] = (double)u * ((double)w * 6.0) * v;
    out[0] = out[1] = out[2] = 0.0f;
    for (k = 0; k < 10; k++) {
        float term[3];
        for (c = 0; c < 3; c++) term[c] = (float)(cp[k][c] * weight[k]);
        for (c = 0; c < 3; c++) out[c] = out[c] + term[c];
    }
}

/* the edge control point (2 Pi + Pj - ((Pj - Pi) . Ni) Ni) / 3, rounded to
 * float at every step */
static void PNEdge(float *out, const float *pi, const float *pj, const float *ni)
{
    float d[3], w, s[3];
    int c;
    for (c = 0; c < 3; c++) d[c] = pj[c] - pi[c];
    w = (float)((double)d[0] * ni[0] + (double)d[1] * ni[1] + (double)d[2] * ni[2]);
    for (c = 0; c < 3; c++) {
        float twice = (float)(pi[c] * 2.0);
        s[c] = twice + pj[c];
    }
    for (c = 0; c < 3; c++) {
        float m = w * ni[c];
        s[c] = s[c] - m;
    }
    for (c = 0; c < 3; c++) out[c] = (float)(s[c] * ONE_THIRD);
}

/* CurvedPNTriangle: replaces the triangles from firstIndex with level
 * subdivisions of their PN (point-normal) patches; the new vertexes move to
 * firstVertex. */
static void CurvedPNTriangle(int level, int firstIndex, int numIndexes, int firstVertex)
{
    int n = level + 1;
    float step = (float)(1.0 / n);
    int startVertexes = tess.numVertices;
    int startIndexes = tess.numIndices;
    int triIndexes = numIndexes / 3 * 3;
    int newIndexes = n * n * triIndexes;
    int newVertexes = (n * n + 1) * triIndexes;
    int t, i, j, k, offset;

    RB_CheckOverflow(newVertexes, newIndexes);
    for (t = 0; t < numIndexes; t += 3) {
        const int *tri = &tess.indices[firstIndex + t];
        float p[3][3], nrm[3][3], tc[3][2], cp[10][3], E[3], V[3];
        for (k = 0; k < 3; k++) {
            int c;
            for (c = 0; c < 3; c++) {
                p[k][c] = tess.positions[tri[k]][c];
                nrm[k][c] = tess.normals[tri[k]][c];
            }
            tc[k][0] = tess.texcoords[tri[k]][0];
            tc[k][1] = tess.texcoords[tri[k]][1];
        }
        for (k = 0; k < 3; k++) {
            cp[0][k] = p[0][k];
            cp[1][k] = p[1][k];
            cp[2][k] = p[2][k];
        }
        PNEdge(cp[3], p[0], p[1], nrm[0]);
        PNEdge(cp[4], p[1], p[0], nrm[1]);
        PNEdge(cp[6], p[1], p[2], nrm[1]);
        PNEdge(cp[8], p[2], p[1], nrm[2]);
        PNEdge(cp[7], p[2], p[0], nrm[2]);
        PNEdge(cp[5], p[0], p[2], nrm[0]);
        for (k = 0; k < 3; k++) {
            float e = cp[4][k] + cp[3][k];
            e = e + cp[6][k];
            e = e + cp[8][k];
            e = e + cp[7][k];
            e = e + cp[5][k];
            E[k] = (float)(e * ONE_SIXTH);
        }
        for (k = 0; k < 3; k++) {
            float s = p[0][k] + p[1][k];
            s = s + p[2][k];
            V[k] = (float)(s * ONE_THIRD);
        }
        for (k = 0; k < 3; k++) {
            float d = E[k] - V[k];
            float half = (float)(d * 0.5);
            cp[9][k] = E[k] + half;
        }

        for (i = 0; i <= n; i++) {
            float v = (float)(i * (double)step);
            int count = n - i;
            double vNormal[3], vTc[2];
            for (k = 0; k < 3; k++) vNormal[k] = (double)v * nrm[2][k];
            vTc[0] = (double)v * tc[2][0];
            vTc[1] = (double)v * tc[2][1];
            for (j = 0; j <= count; j++) {
                float u = (float)(j * (double)step);
                float w;
                float *normal = tess.normals[tess.numVertices];
                float *st = tess.texcoords[tess.numVertices];
                B(tess.positions[tess.numVertices], (const float(*)[3])cp, u, v);
                w = (float)((1.0 - u) - v);
                for (k = 0; k < 3; k++)
                    normal[k] = (float)((double)u * nrm[1][k] + (double)w * nrm[0][k] + vNormal[k]);
                VectorNormalize(normal);
                st[0] = (float)((double)tc[0][0] * w + (double)tc[1][0] * u + vTc[0]);
                st[1] = (float)((double)w * tc[0][1] + (double)u * tc[1][1] + vTc[1]);
                if (j < count) {
                    tess.indices[tess.numIndices++] = tess.numVertices;
                    tess.indices[tess.numIndices++] = tess.numVertices + 1;
                    tess.indices[tess.numIndices++] = tess.numVertices - i + level + 2;
                }
                if (j < count - 1) {
                    tess.indices[tess.numIndices++] = tess.numVertices + 1;
                    tess.indices[tess.numIndices++] = tess.numVertices - i + level + 3;
                    tess.indices[tess.numIndices++] = tess.numVertices - i + level + 2;
                }
                tess.numVertices++;
            }
        }
    }

    memmove(&tess.indices[firstIndex], &tess.indices[startIndexes], newIndexes * 4);
    tess.numIndices -= numIndexes;
    memmove(tess.positions[firstVertex], tess.positions[startVertexes], newVertexes * 16);
    memmove(tess.normals[firstVertex], tess.normals[startVertexes], newVertexes * 16);
    memmove(tess.texcoords[firstVertex], tess.texcoords[startVertexes], newVertexes * 16);
    offset = firstVertex - startVertexes;
    tess.numVertices += offset;
    for (k = firstIndex; k < tess.numIndices + firstIndex; k++) tess.indices[k] += offset;
}

/* ==========================================================================
 * Skeletal meshes
 * ========================================================================== */

/* a posed bone in TIKI_Skel_Bones (64 bytes): translation at +0x10, rows
 * at +0x1c */
#define BONE_TRANSLATION(bone) ((const float *)(const void *)((bone) + 0x10))
#define BONE_MATRIX(bone) ((const float(*)[3])(const void *)((bone) + 0x1c))

/* r_showskel: each bone's axes and its link to the parent, once per entity
 * (the entity's level of detail is set to -1 to mark it drawn) */
static void RB_ShowSkeleton(const unsigned char *skel, const unsigned char *bones)
{
    trRefEntity_t *ent = ((trRefEntity_t *)(backEnd.currentEntity));
    float *lod = (float *)(void *)((unsigned char *)ent + 0x200);
    const int *boneInfo;
    int b;

    if (*lod == -1.0f) return;
    *lod = -1.0f;
    GL_Bind(((image_t *)(tr.whiteImage)));
    qglColor3f(0.0f, 1.0f, 1.0f);
    qglBegin(1 /* GL_LINES */);
    boneInfo = (const int *)(const void *)(skel + I32AT(skel, 0x50));
    for (b = 0; b < I32AT(skel, 0x4c); b++, boneInfo += 18) {
        const unsigned char *bone = bones + 64 * b;
        const float *t = BONE_TRANSLATION(bone);
        const float(*m)[3] = BONE_MATRIX(bone);
        int axis;
        for (axis = 0; axis < 3; axis++) {
            qglColor3f(axis == 0 ? 1.0f : 0.0f, axis == 1 ? 1.0f : 0.0f, axis == 2 ? 1.0f : 0.0f);
            qglVertex3f(t[0], t[1], t[2]);
            qglVertex3f((float)(m[axis][0] * 4.0 + t[0]), (float)(m[axis][1] * 4.0 + t[1]),
                        (float)(m[axis][2] * 4.0 + t[2]));
        }
        if (boneInfo[0] != -1) {
            const float *parent = BONE_TRANSLATION(bones + 64 * boneInfo[0]);
            qglColor3f(0.0f, 1.0f, 1.0f);
            qglVertex3f(parent[0], parent[1], parent[2]);
            qglVertex3f(t[0], t[1], t[2]);
        }
    }
    qglEnd();
}

/* RB_SkelMesh (Alice): a skinned TIKI surface. Each vertex (normal,
 * texture coordinates, weight count, then 20-byte weights: bone, weight,
 * offset) is the weighted sum of its bone-space offsets; the normal turns with
 * the first weight's bone. The entity's level of detail and the mesh's
 * collapse map work as in RB_TikiMesh; r_skelsubdivision then curves the
 * triangles. */
void __cdecl RB_SkelMesh(const unsigned char *surf)
{
    const trRefEntity_t *ent = CURRENT_ENTITY;
    const unsigned char *tiki = ((const unsigned char *)(ent->e.sphereTikiAddress));
    const unsigned char *skel = (const unsigned char *)TIKI_GetSkel(I32AT(tiki, 0xe4));
    const unsigned char *bones = TIKI_Skel_Bones + 64 * I32AT(ent, 0x1b4);
    int numVerts = I32AT(surf, 0x48);
    int render, numTriIndexes, baseVertex, startIndex, numIndexes, i;
    const int *triangles, *collapseMap;
    const unsigned char *vertex;
    float scale;
    int collapse[TIKI_MAX_COLLAPSE];

    render = FloatToInt((double)F32AT(ent, backEnd.view.isPortal ? 0x204 : 0x200) * numVerts);
    if (render < I32AT(surf, 0x4c)) render = I32AT(surf, 0x4c);
    /* Deliberate fix, as in RB_TikiMesh */
    if (render <= 0) return;
    if (render > numVerts) render = numVerts;

    RB_CheckOverflow(render, I32AT(surf, 0x44) * 4);
    scale = ent->e.scale * F32AT(tiki, 0xa4);
    numTriIndexes = I32AT(surf, 0x44) * 3;
    collapseMap = (const int *)(const void *)(surf + I32AT(surf, 0x58));
    triangles = (const int *)(const void *)(surf + I32AT(surf, 0x50));
    baseVertex = tess.numVertices;
    startIndex = tess.numIndices;

    if (r_showskel->integer) {
        RB_ShowSkeleton(skel, bones);
        return;
    }

    tess.numVertices += render;
    numIndexes = startIndex;
    numVerts = I32AT(surf, 0x48);
    if (render == numVerts) {
        for (i = 0; i < numTriIndexes; i++) tess.indices[startIndex + i] = triangles[i] + baseVertex;
        numIndexes += numTriIndexes;
    } else {
        for (i = 0; i < render; i++) collapse[i] = i;
        for (i = render; i < numVerts; i++) collapse[i] = collapse[collapseMap[i]];
        for (i = 0; i < numTriIndexes; i += 3) {
            int a = collapse[triangles[i]];
            int b = collapse[triangles[i + 1]];
            int c = collapse[triangles[i + 2]];
            if (a == b || b == c || c == a) continue;
            tess.indices[numIndexes] = a + baseVertex;
            tess.indices[numIndexes + 1] = b + baseVertex;
            tess.indices[numIndexes + 2] = c + baseVertex;
            numIndexes += 3;
        }
    }
    tess.numIndices = numIndexes;

    vertex = surf + I32AT(surf, 0x54);
    for (i = 0; i < render; i++) {
        int numWeights = I32AT(vertex, 0x14);
        const unsigned char *weight = vertex + 0x18;
        /* Deliberate fix: a vertex without weights used the next vertex's
         * first word as its bone; it now uses the entity's first bone. */
        const unsigned char *firstBone = numWeights > 0 ? bones + 64 * I32AT(weight, 0) : bones;
        float pos[3] = { 0.0f, 0.0f, 0.0f };
        int w, c;
        for (w = 0; w < numWeights; w++, weight += 20) {
            const unsigned char *bone = bones + 64 * I32AT(weight, 0);
            float boneWeight = F32AT(weight, 4);
            const float *offset = (const float *)(const void *)(weight + 8);
            float tmp[3];
            LocalMatrixTransformVector(offset, BONE_MATRIX(bone), tmp);
            for (c = 0; c < 3; c++)
                pos[c] = (float)(((double)BONE_TRANSLATION(bone)[c] + tmp[c]) * boneWeight + pos[c]);
        }
        LocalMatrixTransformVector((const float *)(const void *)vertex, BONE_MATRIX(firstBone),
                                   tess.normals[baseVertex + i]);
        for (c = 0; c < 3; c++) tess.positions[baseVertex + i][c] = pos[c] * scale;
        tess.texcoords[baseVertex + i][0] = F32AT(vertex, 0x0c);
        tess.texcoords[baseVertex + i][1] = F32AT(vertex, 0x10);
        vertex = weight;
    }

    if (r_skelsubdivision->integer > 0)
        CurvedPNTriangle(r_skelsubdivision->integer, startIndex, tess.numIndices - startIndex, baseVertex);
}

/* ==========================================================================
 * Entity lighting
 * ========================================================================== */

int __cdecl myftol(float f)
{
    return RoundToInt(f);
}

/* RB_CalcSpecularAlpha: Alice's second argument is the maximum alpha; the
 * reflection term (l^4) scales it and the result never exceeds it. */
void __cdecl RB_CalcSpecularAlpha(unsigned char *alphas, float alphaMax, const float *lightOrigin)
{
    int i;
    int maximum = FloatToInt(alphaMax);
    alphas += 3;
    for (i = 0; i < tess.numVertices; i++, alphas += 4) {
        const float *v = tess.positions[i];
        const float *normal = tess.normals[i];
        float lightDir[3], reflected[3], viewer[3], d, lengthSq, ilength, l;
        int b, over;
        lightDir[0] = lightOrigin[0] - v[0];
        lightDir[1] = lightOrigin[1] - v[1];
        lightDir[2] = lightOrigin[2] - v[2];
        VectorNormalizeFast(lightDir);
        d = (float)((double)lightDir[0] * normal[0] + (double)lightDir[1] * normal[1] + (double)lightDir[2] * normal[2]);
        reflected[0] = (float)((double)normal[0] * 2.0 * d - lightDir[0]);
        reflected[1] = (float)((double)normal[1] * 2.0 * d - lightDir[1]);
        reflected[2] = (float)((double)normal[2] * 2.0 * d - lightDir[2]);
        viewer[0] = tr.viewOrigin[0] - v[0];
        viewer[1] = tr.viewOrigin[1] - v[1];
        viewer[2] = tr.viewOrigin[2] - v[2];
        lengthSq = (float)((double)viewer[0] * viewer[0] + (double)viewer[1] * viewer[1] + (double)viewer[2] * viewer[2]);
        ilength = Q_rsqrt(lengthSq);
        l = (float)((double)viewer[0] * reflected[0] + (double)viewer[1] * reflected[1] + (double)viewer[2] * reflected[2]);
        l = ilength * l;
        l = ZeroIfSignSet(l);
        l = l * l;
        l = l * l;
        b = FloatToInt((double)l * alphaMax);
        over = (int)((uint32_t)b - (uint32_t)maximum);
        *alphas = (unsigned char)((unsigned char)b - (over < 0 ? 0 : (unsigned char)over));
    }
}

/* RB_CalcDiffuseColor (Alice): without entity lights, the id Tech 3 ambient
 * and directed light; with them, the ambient light plus incoming * colour of
 * each light that faces the vertex, held at 255; the directed light is not
 * used. Deliberate fix: the original adds the ambient once per facing light,
 * so a vertex facing none is black (FAKK2's weapon bar). Without ambient, as
 * Alice's menu model, the result is the same. */
void __cdecl RB_CalcDiffuseColor(unsigned char *colors)
{
    const trRefEntity_t *ent = CURRENT_ENTITY;
    int i, k, c;

    if (ent->numDlights) {
        for (i = 0; i < tess.numVertices; i++, colors += 4) {
            const float *normal = tess.normals[i];
            float acc[3] = { ent->ambientLight[0], ent->ambientLight[1], ent->ambientLight[2] };
            for (k = 0; k < ent->numDlights; k++) {
                const float *dir = ent->dlightDirection[k];
                float incoming = (float)((double)normal[0] * dir[0] + (double)normal[1] * dir[1]
                                         + (double)normal[2] * dir[2]);
                if (incoming <= 0) continue;
                for (c = 0; c < 3; c++) {
                    acc[c] += (float)((double)incoming * ent->dlightColor[k][c]);
                }
            }
            for (c = 0; c < 3; c++) {
                if (acc[c] > 255.0) acc[c] = 255.0f;
                colors[c] = (unsigned char)RoundToInt(acc[c]);
            }
            colors[3] = 255;
        }
        return;
    }

    for (i = 0; i < tess.numVertices; i++, colors += 4) {
        const float *normal = tess.normals[i];
        float incoming = (float)((double)normal[0] * ent->lightDir[0] + (double)normal[1] * ent->lightDir[1]
                                 + (double)normal[2] * ent->lightDir[2]);
        if (incoming <= 0) {
            memcpy(colors, ent->ambientLightInt, 4);
            continue;
        }
        for (c = 0; c < 3; c++) {
            float sum = (float)((double)incoming * ent->directedLight[c] + ent->ambientLight[c]);
            float j = (float)RoundToInt(sum);
            if (j > 255.0) j = 255.0f;
            colors[c] = (unsigned char)FloatToInt(j);
        }
        colors[3] = 255;
    }
}

/* ==========================================================================
 * Waveforms and deforms
 * ========================================================================== */

/* refEntity_t.surfaces[0..3]: bytes that replace a waveform's base, amplitude,
 * phase or frequency of 1234567 (Alice); base and phase are b / 16 - 8,
 * amplitude and frequency b / 16. */
#define ENTITY_WAVE_BYTE(i) (((const trRefEntity_t *)CURRENT_ENTITY)->e.surfaces[i])
#define WAVE_FROM_ENTITY 1234567.0f

typedef struct {
    float base, amplitude, phase, frequency;
} wave_parms_t;

static void EntityWaveParms(const waveForm_t *wf, wave_parms_t *out)
{
    out->base = wf->base == WAVE_FROM_ENTITY ? (float)(ENTITY_WAVE_BYTE(0) * 0.0625 - 8.0) : wf->base;
    out->amplitude = wf->amplitude == WAVE_FROM_ENTITY ? (float)(ENTITY_WAVE_BYTE(1) * 0.0625) : wf->amplitude;
    out->phase = wf->phase == WAVE_FROM_ENTITY ? (float)(ENTITY_WAVE_BYTE(2) * 0.0625 - 8.0) : wf->phase;
    out->frequency = wf->frequency == WAVE_FROM_ENTITY ? (float)(0.0625 * ENTITY_WAVE_BYTE(3)) : wf->frequency;
}

/* table[myftol((phase + time * frequency) * 1024) & 1023] * amplitude + base */
static float WaveValue(const float *table, float base, float amplitude, double phasePlusTime)
{
    float index = (float)(phasePlusTime * 1024.0);
    return (float)((double)table[RoundToInt(index) & FUNCTABLE_MASK] * amplitude + base);
}

static float EvalWaveForm(const waveForm_t *wf)
{
    const float *table = TableForFunc(wf->func);
    wave_parms_t p;
    EntityWaveParms(wf, &p);
    return WaveValue(table, p.base, p.amplitude, (double)backEnd.refdef.floatTime * p.frequency + p.phase);
}

void __cdecl RB_CalcStretchTexCoords(const waveForm_t *wf, float *st)
{
    float p = (float)(1.0 / EvalWaveForm(wf));
    float t;
    texModInfo_t tmi;
    tmi.matrix[0][0] = p;
    tmi.matrix[1][0] = 0;
    t = (float)(0.5 - 0.5 * p);
    tmi.translate[0] = t;
    tmi.translate[1] = t;
    tmi.matrix[0][1] = 0;
    tmi.matrix[1][1] = p;
    RB_CalcTransformTexCoords(&tmi, st);
}

void __cdecl RB_CalcDeformVertexes(deformStage_t *ds)
{
    int i;
    wave_parms_t p;
    float *xyz = tess.positions[0];
    const float *normal = tess.normals[0];

    EntityWaveParms(&ds->deformationWave, &p);
    if (p.frequency == 0) {
        float scale = EvalWaveForm(&ds->deformationWave);
        for (i = 0; i < tess.numVertices; i++, xyz += 4, normal += 4) {
            float offset[3];
            offset[0] = normal[0] * scale;
            offset[1] = normal[1] * scale;
            offset[2] = scale * normal[2];
            xyz[0] = xyz[0] + offset[0];
            xyz[1] = offset[1] + xyz[1];
            xyz[2] = xyz[2] + offset[2];
        }
    } else {
        const float *table = TableForFunc(ds->deformationWave.func);
        for (i = 0; i < tess.numVertices; i++, xyz += 4, normal += 4) {
            float off = (float)(((double)xyz[1] + xyz[0] + xyz[2]) * ds->deformationSpread);
            float scale = WaveValue(table, p.base, p.amplitude,
                                    (double)off + p.phase + (double)backEnd.refdef.floatTime * p.frequency);
            float offset[3];
            offset[0] = normal[0] * scale;
            offset[1] = normal[1] * scale;
            offset[2] = scale * normal[2];
            xyz[0] = offset[0] + xyz[0];
            xyz[1] = xyz[1] + offset[1];
            xyz[2] = xyz[2] + offset[2];
        }
    }
}

/* RB_CalcDeformWaveNormals (Alice): the normal moves along moveVector by the
 * wave at the vertex (no entity values), then is renormalized. */
void __cdecl RB_CalcDeformWaveNormals(deformStage_t *ds)
{
    int i, c;
    const float *table = TableForFunc(ds->deformationWave.func);
    float base = ds->deformationWave.base;
    float amplitude = ds->deformationWave.amplitude;
    float phase = ds->deformationWave.phase;
    float frequency = ds->deformationWave.frequency;
    for (i = 0; i < tess.numVertices; i++) {
        const float *xyz = tess.positions[i];
        float *normal = tess.normals[i];
        float off = (float)(((double)xyz[0] + xyz[1] + xyz[2]) * ds->deformationSpread);
        double offPhase = (double)off + phase;
        for (c = 0; c < 3; c++) {
            float scale = WaveValue(table, base, amplitude, offPhase + (double)backEnd.refdef.floatTime * frequency);
            normal[c] = (float)((double)scale * ds->moveVector[c] + normal[c]);
        }
        VectorNormalizeFast(normal);
    }
}

void __cdecl RB_CalcMoveVertexes(deformStage_t *ds)
{
    int i;
    float scale = EvalWaveForm(&ds->deformationWave);
    float offset[3];
    offset[0] = ds->moveVector[0] * scale;
    offset[1] = ds->moveVector[1] * scale;
    offset[2] = scale * ds->moveVector[2];
    for (i = 0; i < tess.numVertices; i++) {
        tess.positions[i][0] = tess.positions[i][0] + offset[0];
        tess.positions[i][1] = offset[1] + tess.positions[i][1];
        tess.positions[i][2] = offset[2] + tess.positions[i][2];
    }
}

/* Alice deforms 1-16: wave, normal noise, bulge, move, projection shadow,
 * autosprite, autosprite2, text0-7, wave normals */
void __cdecl RB_DeformTessGeometry(void)
{
    int i;
    for (i = 0; i < I32AT(((void *)(tess.shader)), 0xf0); i++) {
        deformStage_t *ds =
            (deformStage_t *)(void *)(((unsigned char *)(tess.shader)) + 0xf4 + 52 * i);
        switch (ds->deformation) {
        case 1: RB_CalcDeformVertexes(ds); break;
        case 2: RB_CalcDeformNormals(ds); break;
        case 3: RB_CalcBulgeVertexes(ds); break;
        case 4: RB_CalcMoveVertexes(ds); break;
        case 5: RB_ProjectionShadowDeform(); break;
        case 6: AutospriteDeform(); break;
        case 7: Autosprite2Deform(); break;
        case 8: case 9: case 10: case 11: case 12: case 13: case 14: case 15:
            DeformText(backEnd.refdef.text[ds->deformation - 8]);
            break;
        case 16: RB_CalcDeformWaveNormals(ds); break;
        default: break;
        }
    }
}

/* ==========================================================================
 * Wave colours, fog densities
 * ========================================================================== */

enum { GF_NOISE = 8 };

static float ClampUnit(float glow)
{
    if (glow < 0) return 0;
    if (glow > 1) return 1;
    return glow;
}

static float NoiseGlow(const waveForm_t *wf)
{
    float t = (float)(((double)wf->phase + backEnd.refdef.floatTime) * wf->frequency);
    return (float)((double)R_NoiseGet4f(0, 0, 0, t) * wf->amplitude + wf->base);
}

/* RB_CalcWaveColor: Alice can scale a constant colour by the wave (with
 * truncation) instead of writing grey. */
void __cdecl RB_CalcWaveColor(const waveForm_t *wf, unsigned char *dstColors, const unsigned char *constantColor)
{
    int i;
    float glow;
    unsigned char color[4];

    if (wf->func == GF_NOISE) glow = NoiseGlow(wf);
    else glow = EvalWaveForm(wf) * tr.identityLight;
    glow = ClampUnit(glow);

    if (constantColor) {
        color[0] = ScaledByte(constantColor[0], glow);
        color[1] = ScaledByte(constantColor[1], glow);
        color[2] = ScaledByte(constantColor[2], glow);
    } else {
        int v = RoundToInt((float)(glow * 255.0));
        color[0] = color[1] = color[2] = (unsigned char)v;
    }
    color[3] = 255;
    for (i = 0; i < tess.numVertices; i++) memcpy(dstColors + 4 * i, color, 4);
}

/* RB_CalcWaveAlpha: Alice adds the noise function. */
void __cdecl RB_CalcWaveAlpha(const waveForm_t *wf, unsigned char *dstColors)
{
    int i;
    unsigned char v;
    float glow = wf->func == GF_NOISE ? NoiseGlow(wf) : EvalWaveForm(wf);
    glow = ClampUnit(glow);
    v = (unsigned char)FloatToInt(glow * 255.0);
    for (i = 0; i < tess.numVertices; i++) dstColors[4 * i + 3] = v;
}

/* the fog-volume density: the fog plane in the entity's space, scaled by the
 * fog's tcScale; a fog with a wave first sets tcScale to 8 / max(wave, 1)
 * (Alice) */
void __cdecl RB_CalcAlphaFogDensities(void)
{
    fog_t *fog;
    float fogDepthVector[4], eyeT;
    int i, c;

    if (tess.fogNum == FOGNUM_FARPLANE) {
        RB_CalcAlphaFogFarPlaneDensities();
        return;
    }
    fog = ((fog_t *)(((const world_t *)(tr.world))->fogs)) + tess.fogNum;
    {
        const waveForm_t *wave = (const waveForm_t *)(const void *)((const unsigned char *)fog + 0x34);
        if (wave->func) {
            float over = ZeroIfSignSet((float)((double)EvalWaveForm(wave) - 1.0));
            float scale = (float)(1.0 + over);
            fog->tcScale = (float)(8.0 / scale);
        }
    }

    for (c = 0; c < 3; c++)
        fogDepthVector[c] = (float)((double)fog->surface[0] * backEnd.orAxis[c][0]
                                    + (double)fog->surface[1] * backEnd.orAxis[c][1]
                                    + (double)fog->surface[2] * backEnd.orAxis[c][2]);
    fogDepthVector[3] = (float)(fog->surface[3]
                                - ((double)fog->surface[0] * backEnd.orOrigin[0] + (double)fog->surface[1] * backEnd.orOrigin[1]
                                   + (double)fog->surface[2] * backEnd.orOrigin[2]));
    for (c = 0; c < 4; c++) fogDepthVector[c] = fog->tcScale * fogDepthVector[c];
    eyeT = (float)((double)backEnd.orViewOrigin[0] * fogDepthVector[0] + (double)backEnd.orViewOrigin[1] * fogDepthVector[1]
                   + (double)backEnd.orViewOrigin[2] * fogDepthVector[2] - fogDepthVector[3]);

    for (i = 0; i < tess.numVertices; i++) {
        const float *xyz = tess.positions[i];
        float t = (float)((double)xyz[0] * fogDepthVector[0] + (double)xyz[1] * fogDepthVector[1]
                          + (double)xyz[2] * fogDepthVector[2] - fogDepthVector[3]);
        float v[3], lengthSq, distance, density, over;
        if (t < 0) {
            tess.fogDensity[i] = 0;
            continue;
        }
        v[0] = backEnd.orViewOrigin[0] - xyz[0];
        v[1] = backEnd.orViewOrigin[1] - xyz[1];
        v[2] = backEnd.orViewOrigin[2] - xyz[2];
        lengthSq = (float)((double)v[0] * v[0] + (double)v[1] * v[1] + (double)v[2] * v[2]);
        distance = (float)((double)Q_rsqrt(lengthSq) * lengthSq);
        if (eyeT < 0) /* the eye under the fog plane */
            density = (float)((double)distance * t * ((double)t * 0.5 + 0.0) / ((double)t - eyeT));
        else
            density = (float)((double)distance * 0.5 * ((double)t + eyeT));
        over = ZeroIfSignSet((float)(density - 1.0));
        tess.fogDensity[i] = density - over;
    }
}

/* ==========================================================================
 * Fog texture coordinates and fog modulation
 * ========================================================================== */

/* RB_CalcFogTexCoords: id Tech 3's, with Alice's wave-scaled fog. A fog
 * without a surface leaves the depth vector unset: the original reads its
 * stack slots, the first three of which hold the local origin difference;
 * the fourth is 0 here. */
void __cdecl RB_CalcFogTexCoords(float *st)
{
    fog_t *fog =
        ((fog_t *)(((const world_t *)(tr.world))->fogs)) + tess.fogNum;
    const waveForm_t *wave = (const waveForm_t *)(const void *)((const unsigned char *)fog + 0x34);
    float local[3], fogDistanceVector[4], fogDepthVector[4], eyeT;
    int eyeOutside, i, c;

    if (wave->func) {
        float w = EvalWaveForm(wave);
        if (1.0f > w) w = 1.0f;
        fog->tcScale = (float)(8.0 / w);
    }

    for (c = 0; c < 3; c++) local[c] = backEnd.orOrigin[c] - backEnd.view.origin[c];
    fogDistanceVector[0] = -backEnd.modelViewMatrix[2];
    fogDistanceVector[1] = -backEnd.modelViewMatrix[6];
    fogDistanceVector[2] = -backEnd.modelViewMatrix[10];
    fogDistanceVector[3] = (float)((double)local[0] * backEnd.view.axis[0][0] + (double)local[1] * backEnd.view.axis[0][1]
                                   + (double)local[2] * backEnd.view.axis[0][2]);
    for (c = 0; c < 4; c++) fogDistanceVector[c] = fog->tcScale * fogDistanceVector[c];

    if (fog->hasSurface) {
        for (c = 0; c < 3; c++)
            fogDepthVector[c] = (float)((double)fog->surface[0] * backEnd.orAxis[c][0]
                                        + (double)fog->surface[1] * backEnd.orAxis[c][1]
                                        + (double)fog->surface[2] * backEnd.orAxis[c][2]);
        fogDepthVector[3] = (float)((double)backEnd.orOrigin[0] * fog->surface[0] + (double)backEnd.orOrigin[1] * fog->surface[1]
                                    + (double)backEnd.orOrigin[2] * fog->surface[2] - fog->surface[3]);
        eyeT = (float)((double)backEnd.orViewOrigin[0] * fogDepthVector[0] + (double)backEnd.orViewOrigin[1] * fogDepthVector[1]
                       + (double)backEnd.orViewOrigin[2] * fogDepthVector[2] + fogDepthVector[3]);
        eyeOutside = eyeT < 0;
    } else {
        eyeT = 1;
        fogDepthVector[0] = local[0];
        fogDepthVector[1] = local[1];
        fogDepthVector[2] = local[2];
        fogDepthVector[3] = 0;
        eyeOutside = 0;
    }

    fogDistanceVector[3] = (float)(fogDistanceVector[3] + 0.001953125);
    for (i = 0; i < tess.numVertices; i++, st += 2) {
        const float *v = tess.positions[i];
        float s = (float)((double)v[0] * fogDistanceVector[0] + (double)v[1] * fogDistanceVector[1]
                          + (double)v[2] * fogDistanceVector[2] + fogDistanceVector[3]);
        float t = (float)((double)v[0] * fogDepthVector[0] + (double)v[1] * fogDepthVector[1]
                          + (double)v[2] * fogDepthVector[2] + fogDepthVector[3]);
        if (eyeOutside) {
            if (t < 1.0f) t = 0.03125f;
            else t = (float)(0.9375 * t / ((double)t - eyeT) + 0.03125);
        } else {
            t = t < 0 ? 0.03125f : 0.96875f;
        }
        st[0] = s;
        st[1] = t;
    }
}

/* Alice's fog factor: 1 - (t - 1/4) * s * 256, held at 0 or above */
static float FogScale(int i)
{
    float f = (float)(1.0 - ((double)fogTexCoords[i][1] - 0.25) * fogTexCoords[i][0] * 256.0);
    if (f < 0) f = 0;
    return f;
}

void __cdecl RB_CalcModulateColorsByFog(unsigned char *colors)
{
    int i;
    RB_CalcFogTexCoords(fogTexCoords[0]);
    for (i = 0; i < tess.numVertices; i++, colors += 4) {
        float f = FogScale(i);
        colors[0] = ScaledByte(colors[0], f);
        colors[1] = ScaledByte(colors[1], f);
        colors[2] = ScaledByte(colors[2], f);
    }
}

void __cdecl RB_CalcModulateAlphasByFog(unsigned char *colors)
{
    int i;
    RB_CalcFogTexCoords(fogTexCoords[0]);
    for (i = 0; i < tess.numVertices; i++, colors += 4) colors[3] = ScaledByte(colors[3], FogScale(i));
}

void __cdecl RB_CalcModulateRGBAsByFog(unsigned char *colors)
{
    int i;
    RB_CalcFogTexCoords(fogTexCoords[0]);
    for (i = 0; i < tess.numVertices; i++, colors += 4) {
        float f = FogScale(i);
        colors[0] = ScaledByte(colors[0], f);
        colors[1] = ScaledByte(colors[1], f);
        colors[2] = ScaledByte(colors[2], f);
        colors[3] = ScaledByte(colors[3], f);
    }
}
