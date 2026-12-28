/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

/* tr_shade.c: applies the current shader's stages to the tessellated surface
 * in tess (colors, texture coordinates, multitexture, dynamic-light
 * projection, the stage iterators, RB_BeginSurface and RB_EndSurface). */
#include <math.h>
#include <stdint.h>
#include <string.h>
#include "tr_local.h"

shaderCommands_t tess;
int hitIndexes[TESS_MAX_INDICES];
unsigned char colorArray[TESS_MAX_VERTICES][4];
float texCoordsArray[TESS_MAX_VERTICES][2];

typedef void (__stdcall *element_function_t)(int index);

void __cdecl ComputeColors(shaderStage_t *pStage);
void __cdecl ComputeTexCoords(shaderStage_t *pStage);
void __cdecl DrawNormals(shaderCommands_t *input, int noDepthRange);
void __cdecl RB_GLFogStageIteratorFunc(void);

#define SHADER ((shader_t *)(tess.shader))
#define XSTAGE(i) ((shaderStage_t *)(((const uint32_t *)(tess.xstages))[i]))

typedef void (__cdecl *stage_iterator_t)(void);
typedef void (__cdecl *color_function_t)(unsigned char *colors);

#define GL_INDEX_TYPE GL_UNSIGNED_INT

/* GL_State bits */

/* Alice's rgbGen, alphaGen, tcGen and texMod numbering */

enum
{
    ERR_DROP_LEVEL = 1,
    PRINT_DEVELOPER_LEVEL = 1,
    PRINT_WARNING_LEVEL = 3
};
enum
{
    FOGNUM_FARPLANE = 9999
};
#undef SHADER_MAX_INDEXES
#undef SHADER_MAX_VERTEXES
enum
{
    SHADER_MAX_INDEXES = TESS_MAX_INDICES,
    SHADER_MAX_VERTEXES = TESS_MAX_VERTICES
};
#define SS_OPAQUE 4.0f

static int setArraysOnce;
/* never read; kept for the strip counts of the original */
static int c_vertexes;
static int c_begins;

/*
 * R_ArrayElementDiscrete: OpenGL conformance testing (r_primitives 3).
 */
static void __stdcall R_ArrayElementDiscrete(int index)
{
    qglColor4ubv(tess.svarsColors[index]);
    if (glState.currentTmu) {
        qglMultiTexCoord2fARB(0, tess.svarsTexcoords[0][index][0], tess.svarsTexcoords[0][index][1]);
        qglMultiTexCoord2fARB(1, tess.svarsTexcoords[1][index][0], tess.svarsTexcoords[1][index][1]);
    } else {
        qglTexCoord2fv(tess.svarsTexcoords[0][index]);
    }
    qglVertex3fv(tess.positions[index]);
}

static void R_DrawStripElements(int numIndexes, const int *indexes, element_function_t element)
{
    int i;
    int last[3];
    int even;

    qglBegin(GL_TRIANGLE_STRIP);
    c_begins++;
    if (numIndexes <= 0) return;

    element(indexes[0]);
    element(indexes[1]);
    element(indexes[2]);
    c_vertexes += 3;
    last[0] = indexes[0];
    last[1] = indexes[1];
    last[2] = indexes[2];
    even = 0;

    for (i = 3; i < numIndexes; i += 3) {
        if (!even) {
            /* continue the strip with an odd triangle */
            if (indexes[i + 0] == last[2] && indexes[i + 1] == last[1]) {
                element(indexes[i + 2]);
                c_vertexes++;
                even = 1;
            } else {
                qglEnd();
                qglBegin(GL_TRIANGLE_STRIP);
                c_begins++;
                element(indexes[i + 0]);
                element(indexes[i + 1]);
                element(indexes[i + 2]);
                c_vertexes += 3;
                even = 0;
            }
        } else {
            if (last[2] == indexes[i + 1] && last[0] == indexes[i + 0]) {
                element(indexes[i + 2]);
                c_vertexes++;
                even = 0;
            } else {
                qglEnd();
                qglBegin(GL_TRIANGLE_STRIP);
                c_begins++;
                element(indexes[i + 0]);
                element(indexes[i + 1]);
                element(indexes[i + 2]);
                c_vertexes += 3;
                even = 0;
            }
        }
        last[0] = indexes[i + 0];
        last[1] = indexes[i + 1];
        last[2] = indexes[i + 2];
    }
    qglEnd();
}

/* r_primitives 0 uses glDrawElements when compiled vertex arrays exist */
static void R_DrawElements(int numIndexes, const int *indexes)
{
    int primitives = r_primitives->integer;
    if (primitives == 0) {
        if (qglLockArraysEXT) primitives = 2;
        else primitives = 1;
    }
    if (primitives == 2) {
        qglDrawElements(GL_TRIANGLES, numIndexes, GL_INDEX_TYPE, indexes);
    } else if (primitives == 1) {
        R_DrawStripElements(numIndexes, indexes, qglArrayElement);
    } else if (primitives == 3) {
        R_DrawStripElements(numIndexes, indexes, R_ArrayElementDiscrete);
    }
}

static void R_BindAnimatedImage(const textureBundle_t *bundle)
{
    int index;

    if (bundle->numImageAnimations <= 1) {
        GL_Bind(((image_t *)(bundle->image[0])));
        return;
    }
    if (bundle->entityFrameAnimation) {
        /* the entity's frame, sign-extended and not clamped */
        index = (short)((const trRefEntity_t *)(backEnd.currentEntity))->e.frame;
    } else {
        index = myftol((float)((double)bundle->imageAnimationSpeed * backEnd.refdef.floatTime * 1024.0));
        index >>= 10;
        if (index < 0) index = 0;
    }
    if (bundle->animationFlags & 1) {
        if (index >= bundle->numImageAnimations) index = bundle->numImageAnimations - 1;
    } else {
        index %= bundle->numImageAnimations;
    }
    GL_Bind(((image_t *)(bundle->image[index])));
}

/*
 * DrawTris: r_showtris. 1 draws the triangles as lines; other values keep
 * the depth range at 0 (and do not restore it below 2); 2 and above also draw
 * a coloured axis cross at the local origin; 3 and above only the cross.
 */
static void DrawTris(shaderCommands_t *input, int mode)
{
    GL_Bind(((image_t *)(tr.whiteImage)));
    qglColor3f(1.0f, 1.0f, 1.0f);
    if (mode == 1) {
        GL_State(GLS_POLYMODE_LINE);
    } else {
        GL_State(GLS_POLYMODE_LINE | GLS_DEPTHMASK_TRUE);
        qglDepthRange(0.0, 0.0);
    }
    if (mode < 3) {
        qglDisableClientState(GL_COLOR_ARRAY);
        qglDisableClientState(GL_TEXTURE_COORD_ARRAY);
        qglVertexPointer(3, GL_FLOAT, 16, input->positions);
        if (qglLockArraysEXT) {
            qglLockArraysEXT(0, input->numVertices);
            GLimp_LogComment("glLockArraysEXT\n");
        }
        R_DrawElements(input->numIndices, input->indices);
        if (qglUnlockArraysEXT) {
            qglUnlockArraysEXT();
            GLimp_LogComment("glUnlockArraysEXT\n");
        }
    }
    if (mode >= 2) {
        float start[3] = { 0.0f, 0.0f, 0.0f };
        float end[3] = { 0.0f, 0.0f, 0.0f };
        GL_State(GLS_POLYMODE_LINE | GLS_DEPTHMASK_TRUE);
        qglDepthRange(0.0, 0.0);
        qglDisable(GL_TEXTURE_2D);
        qglBegin(GL_LINES);
        qglColor4f(1.0f, 0.0f, 0.0f, 1.0f);
        start[2] = (float)(start[2] - 5.0);
        end[2] = (float)(end[2] + 5.0);
        qglVertex3fv(start);
        qglVertex3fv(end);
        start[2] = (float)(start[2] + 5.0);
        end[2] = (float)(end[2] - 5.0);
        qglColor4f(0.0f, 1.0f, 0.0f, 1.0f);
        start[1] = (float)(start[1] - 5.0);
        end[1] = (float)(end[1] + 5.0);
        qglVertex3fv(start);
        qglVertex3fv(end);
        start[1] = (float)(start[1] + 5.0);
        end[1] = (float)(end[1] - 5.0);
        qglColor4f(0.0f, 0.0f, 1.0f, 1.0f);
        start[0] = (float)(start[0] - 5.0);
        end[0] = (float)(end[0] + 5.0);
        qglVertex3fv(start);
        qglVertex3fv(end);
        qglEnd();
        qglEnable(GL_TEXTURE_2D);
        qglDepthRange(0.0, 1.0);
    }
}

/* DrawNormals: r_shownormals; above 1 keeps the depth test (noDepthRange) */
void __cdecl DrawNormals(shaderCommands_t *input, int noDepthRange)
{
    int i;
    float temp[3];

    GL_Bind(((image_t *)(tr.whiteImage)));
    qglColor3f(1.0f, 1.0f, 1.0f);
    if (noDepthRange) {
        GL_State(GLS_POLYMODE_LINE);
    } else {
        GL_State(GLS_POLYMODE_LINE | GLS_DEPTHMASK_TRUE);
        qglDepthRange(0.0, 0.0);
    }
    qglBegin(GL_LINES);
    for (i = 0; i < input->numVertices; i++) {
        qglVertex3fv(input->positions[i]);
        temp[0] = (float)(input->positions[i][0] + input->normals[i][0] * 2.0);
        temp[1] = (float)(input->positions[i][1] + input->normals[i][1] * 2.0);
        temp[2] = (float)(input->positions[i][2] + input->normals[i][2] * 2.0);
        qglVertex3fv(temp);
    }
    qglEnd();
    if (!noDepthRange) qglDepthRange(0.0, 1.0);
}

/* The far-plane fog through GL fog: the shader's own iterator with GL_FOG
 * forced on by glState.forcedStateBits. */
void __cdecl RB_GLFogStageIteratorFunc(void)
{
    glState.forcedStateBits |= GLS_FOG;
    ((stage_iterator_t)(uintptr_t)SHADER->optimalStageIteratorFunc)();
    glState.forcedStateBits &= ~(uint32_t)GLS_FOG;
}

static void SetTexEnvf(unsigned int pname, float value)
{
    qglTexEnvf(GL_TEXTURE_ENV, pname, value);
}

static void DrawMultitextured(shaderCommands_t *input, int stage)
{
    shaderStage_t *pStage = XSTAGE(stage);

    GL_State(pStage->stateBits);
    qglTexCoordPointer(2, GL_FLOAT, 0, input->svarsTexcoords[0]);
    R_BindAnimatedImage(&pStage->bundle[0]);

    /* the combine set-up of the first unit */
    if (pStage->stateBits & GLS_ENV_8503) {
        glState.combineState[1] = pStage->multitextureEnv & 3;
        glState.combineState[0] = GLS_ENV_8503;
        switch (pStage->multitextureEnv & 3) {
        case 1:
            SetTexEnvf(GL_COMBINE_RGB_EXT, 8448.0f);
            SetTexEnvf(GL_SOURCE0_RGB_EXT, 33984.0f);
            SetTexEnvf(GL_OPERAND0_RGB_EXT, 768.0f);
            SetTexEnvf(GL_SOURCE1_RGB_EXT, 33985.0f);
            SetTexEnvf(GL_OPERAND1_RGB_EXT, 768.0f);
            break;
        case 2:
            SetTexEnvf(GL_COMBINE_RGB_EXT, 260.0f);
            SetTexEnvf(GL_SOURCE0_RGB_EXT, 33984.0f);
            SetTexEnvf(GL_OPERAND0_RGB_EXT, 768.0f);
            SetTexEnvf(GL_SOURCE1_RGB_EXT, 0.0f);
            SetTexEnvf(GL_OPERAND1_RGB_EXT, 769.0f);
            SetTexEnvf(GL_SOURCE2_RGB_EXT, 33985.0f);
            SetTexEnvf(GL_OPERAND2_RGB_EXT, 768.0f);
            SetTexEnvf(GL_SOURCE3_RGB_NV, 0.0f);
            SetTexEnvf(GL_OPERAND3_RGB_NV, 769.0f);
            break;
        default:
            ri.Printf(PRINT_WARNING_LEVEL, "Unknown MT mode for: %s\n", ((const char *)(input->shader)));
            break;
        }
    }

    GL_SelectTexture(1);
    qglEnableClientState(GL_TEXTURE_COORD_ARRAY);
    if (pStage->stateBits & GLS_ENV_8503) {
        glState.combineState[0] = GLS_ENV_8503;
        GL_TexEnv(GL_COMBINE_EXT);
        SetTexEnvf(GL_COMBINE_RGB_EXT, 34165.0f);
        SetTexEnvf(GL_SOURCE0_RGB_EXT, 34167.0f);
        SetTexEnvf(GL_OPERAND0_RGB_EXT, 768.0f);
        SetTexEnvf(GL_SOURCE1_RGB_EXT, 34168.0f);
        SetTexEnvf(GL_OPERAND1_RGB_EXT, 768.0f);
        SetTexEnvf(GL_SOURCE2_RGB_EXT, 34167.0f);
        SetTexEnvf(GL_OPERAND2_RGB_EXT, 770.0f);
    } else if (r_lightmap->integer && pStage->bundle[1].isLightmap) {
        GL_TexEnv(GL_REPLACE);
    } else {
        switch (pStage->multitextureEnv & 3) {
        case 1: GL_TexEnv(GL_MODULATE); break;
        case 2: GL_TexEnv(GL_ADD); break;
        default:
            ri.Printf(PRINT_WARNING_LEVEL, "Unknown MT mode for: %s\n", ((const char *)(input->shader)));
            break;
        }
    }
    qglTexCoordPointer(2, GL_FLOAT, 0, input->svarsTexcoords[1]);
    R_BindAnimatedImage(&pStage->bundle[1]);
    R_DrawElements(input->numIndices, input->indices);

    qglDisable(GL_TEXTURE_2D);
    qglDisableClientState(GL_TEXTURE_COORD_ARRAY);
    GL_SelectTexture(0);
}

/*
 * ProjectDlightTexture: Alice projects each light along the dominant axis of
 * the vertex normal and scales the colour by the distance from the plane
 * through the light. Every index is drawn, not only those of lit triangles.
 */
static void ProjectDlightTexture(void)
{
    int i, l, numIndexes;
    float origin[3], dist[3], normal[3], floatColor[3];
    float radius, scale, modulate;
    float *texCoords;
    unsigned char *colors;
    const dlight_t *dl;

    if (!backEnd.refdef.num_dlights) return;
    for (l = 0; l < backEnd.refdef.num_dlights; l++) {
        if (!(tess.dlightBits & (1u << l))) continue;
        dl = ((const dlight_t *)(backEnd.refdef.dlights)) + l;
        origin[0] = dl->transformed[0];
        origin[1] = dl->transformed[1];
        origin[2] = dl->transformed[2];
        texCoords = texCoordsArray[0];
        radius = dl->radius;
        scale = (float)(0.75 / radius);
        floatColor[0] = (float)(dl->color[0] * 255.0);
        floatColor[1] = (float)(dl->color[1] * 255.0);
        floatColor[2] = (float)(dl->color[2] * 255.0);
        colors = colorArray[0];
        for (i = 0; i < tess.numVertices; i++, texCoords += 2, colors += 4) {
            int axis;
            backEnd.pc.c_dlightVertexes++;
            normal[0] = tess.normals[i][0];
            normal[1] = tess.normals[i][1];
            normal[2] = tess.normals[i][2];
            if (fabs(normal[1]) < fabs(normal[0])) axis = fabs(normal[2]) < fabs(normal[0]) ? 0 : 2;
            else axis = fabs(normal[2]) < fabs(normal[1]) ? 1 : 2;
            dist[0] = origin[0] - tess.positions[i][0];
            dist[1] = origin[1] - tess.positions[i][1];
            dist[2] = origin[2] - tess.positions[i][2];
            if (axis == 0) {
                texCoords[0] = (float)(dist[1] * scale + 0.5);
                texCoords[1] = (float)(dist[2] * scale + 0.5);
            } else if (axis == 1) {
                texCoords[0] = (float)(dist[0] * scale + 0.5);
                texCoords[1] = (float)(dist[2] * scale + 0.5);
            } else {
                texCoords[0] = (float)(dist[0] * scale + 0.5);
                texCoords[1] = (float)(dist[1] * scale + 0.5);
            }
            modulate = (float)((double)dist[0] * normal[0] + (double)dist[1] * normal[1]
                               + (double)dist[2] * normal[2]);
            if (modulate > radius || modulate < -radius) {
                colors[0] = 0;
                colors[1] = 0;
                colors[2] = 0;
            } else {
                if (modulate < 0) modulate = -modulate;
                modulate = (float)(((double)radius - modulate) * 1.3333333730697632 * scale);
                colors[0] = (unsigned char)myftol((float)((double)modulate * floatColor[0]));
                colors[1] = (unsigned char)myftol((float)((double)modulate * floatColor[1]));
                colors[2] = (unsigned char)myftol((float)((double)modulate * floatColor[2]));
            }
            colors[3] = 255;
        }

        numIndexes = 0;
        for (i = 0; i < tess.numIndices; i += 3) {
            hitIndexes[numIndexes] = tess.indices[i];
            hitIndexes[numIndexes + 1] = tess.indices[i + 1];
            hitIndexes[numIndexes + 2] = tess.indices[i + 2];
            numIndexes += 3;
        }
        if (!numIndexes) continue;

        qglEnableClientState(GL_TEXTURE_COORD_ARRAY);
        qglTexCoordPointer(2, GL_FLOAT, 0, texCoordsArray);
        qglEnableClientState(GL_COLOR_ARRAY);
        qglColorPointer(4, GL_UNSIGNED_BYTE, 0, colorArray);
        GL_Bind(((image_t *)(tr.dlightImage)));
        GL_State((dl->type & DLIGHT_ADDITIVE) ? GLS_DLIGHT_BLEND_ADDITIVE : GLS_DLIGHT_BLEND);
        R_DrawElements(numIndexes, hitIndexes);
        backEnd.pc.c_totalIndexes += numIndexes;
        backEnd.pc.c_dlightIndexes += numIndexes;
    }
}

/* (int) truncates, as the original's fistp with the rounding control set to
 * chop; the colour is the low byte. */
static unsigned char ScaledByte(int value, float scale)
{
    return (unsigned char)(int)((double)value * scale);
}

__declspec(noinline) void __cdecl ComputeColors(shaderStage_t *pStage)
{
    int i;
    unsigned char *colors = tess.svarsColors[0];

    switch (pStage->rgbGen) {
    case CGEN_IDENTITY:
        memset(colors, 0xff, tess.numVertices * 4);
        break;
    case CGEN_IDENTITY_LIGHTING:
        memset(colors, tr.identityLightByte, tess.numVertices * 4);
        break;
    case CGEN_ENTITY:
        RB_CalcColorFromEntity(colors);
        break;
    case CGEN_ONE_MINUS_ENTITY:
        RB_CalcColorFromOneMinusEntity(colors);
        break;
    case CGEN_EXACT_VERTEX:
        memcpy(colors, tess.vertexColors, tess.numVertices * 4);
        break;
    case CGEN_VERTEX:
        if (!tess.hasVertexColors) {
            ri.Printf(PRINT_WARNING_LEVEL,
                      "Vertex color specified for shader '%s', but vertex colors are not valid for this model\n",
                      ((const char *)(tess.shader)));
        } else if (tr.identityLight == 1.0f) {
            memcpy(colors, tess.vertexColors, tess.numVertices * 4);
        } else {
            for (i = 0; i < tess.numVertices; i++) {
                colors[i * 4 + 0] = ScaledByte(tess.vertexColors[i][0], tr.identityLight);
                colors[i * 4 + 1] = ScaledByte(tess.vertexColors[i][1], tr.identityLight);
                colors[i * 4 + 2] = ScaledByte(tess.vertexColors[i][2], tr.identityLight);
            }
        }
        break;
    case CGEN_ONE_MINUS_VERTEX:
        if (tr.identityLight == 1.0f) {
            for (i = 0; i < tess.numVertices; i++) {
                colors[i * 4 + 0] = (unsigned char)(255 - tess.vertexColors[i][0]);
                colors[i * 4 + 1] = (unsigned char)(255 - tess.vertexColors[i][1]);
                colors[i * 4 + 2] = (unsigned char)(255 - tess.vertexColors[i][2]);
            }
        } else {
            for (i = 0; i < tess.numVertices; i++) {
                colors[i * 4 + 0] = ScaledByte(255 - tess.vertexColors[i][0], tr.identityLight);
                colors[i * 4 + 1] = ScaledByte(255 - tess.vertexColors[i][1], tr.identityLight);
                colors[i * 4 + 2] = ScaledByte(255 - tess.vertexColors[i][2], tr.identityLight);
            }
        }
        break;
    case CGEN_WAVEFORM:
        RB_CalcWaveColor(&pStage->rgbWave, colors, NULL);
        break;
    case CGEN_MULTIPLY_BY_WAVEFORM:
        RB_CalcWaveColor(&pStage->rgbWave, colors, pStage->constantColor);
        break;
    case CGEN_SPHERE_LIGHTING:
        if (backEnd.sphereColorFunction)
            ((color_function_t)(uintptr_t)backEnd.sphereColorFunction)(colors);
        break;
    case CGEN_FOG: {
        const fog_t *fog =
            ((const fog_t *)(((const world_t *)(tr.world))->fogs)) + tess.fogNum;
        for (i = 0; i < tess.numVertices; i++) ((uint32_t *)colors)[i] = fog->colorInt;
        break;
    }
    case CGEN_CONST:
        RB_CalcColorFromConstant(colors, pStage->constantColor);
        break;
    case CGEN_ALPHA_FOG_14:
    case CGEN_ALPHA_FOG:
        RB_CalcAlphaFogBlend(colors);
        break;
    case CGEN_GLOBAL_COLOR:
        RB_CalcColorFromConstant(colors, backEnd.color2D);
        break;
    default:
        break;
    }

    switch (pStage->alphaGen) {
    case AGEN_IDENTITY:
        if (pStage->rgbGen == CGEN_IDENTITY || pStage->rgbGen == CGEN_SPHERE_LIGHTING) break;
        if (pStage->rgbGen == CGEN_VERTEX && tr.identityLight == 1.0f) break;
        for (i = 0; i < tess.numVertices; i++) colors[i * 4 + 3] = 0xff;
        break;
    case AGEN_ENTITY:
        RB_CalcAlphaFromEntity(colors);
        break;
    case AGEN_ONE_MINUS_ENTITY:
        RB_CalcAlphaFromOneMinusEntity(colors);
        break;
    case AGEN_VERTEX:
        for (i = 0; i < tess.numVertices; i++) colors[i * 4 + 3] = tess.vertexColors[i][3];
        break;
    case AGEN_LIGHTING_SPECULAR:
        RB_CalcSpecularAlpha(colors, pStage->alphaMax, pStage->specOrigin);
        break;
    case AGEN_WAVEFORM:
        RB_CalcWaveAlpha(&pStage->alphaWave, colors);
        break;
    case AGEN_PORTAL:
        for (i = 0; i < tess.numVertices; i++) {
            float v[3], len;
            unsigned char alpha;
            v[0] = tess.positions[i][0] - backEnd.view.origin[0];
            v[1] = tess.positions[i][1] - backEnd.view.origin[1];
            v[2] = tess.positions[i][2] - backEnd.view.origin[2];
            len = VectorLength(v);
            len /= SHADER->fDistRange;
            if (len < 0) alpha = 0;
            else if (len > 1) alpha = 0xff;
            else alpha = (unsigned char)(int)(len * 255.0);
            colors[i * 4 + 3] = alpha;
        }
        break;
    case AGEN_DOT:
        RB_CalcAlphaFromDot(colors, pStage->alphaMin, pStage->alphaMax);
        break;
    case AGEN_ONE_MINUS_DOT:
        RB_CalcAlphaFromOneMinusDot(colors, pStage->alphaMin, pStage->alphaMax);
        break;
    case AGEN_CONST:
        RB_CalcAlphaFromConstant(colors, pStage->constantColor[3]);
        break;
    case AGEN_GLOBAL_ALPHA:
        RB_CalcAlphaFromConstant(colors, backEnd.color2D[3]);
        break;
    case AGEN_SKY_ALPHA:
        RB_CalcAlphaFromConstant(colors, (unsigned char)(int)(tr.refdef.sky_alpha * 255.0));
        break;
    case AGEN_ONE_MINUS_SKY_ALPHA:
        RB_CalcAlphaFromConstant(colors, (unsigned char)(int)((1.0 - tr.refdef.sky_alpha) * 255.0));
        break;
    default:
        break;
    }

    if (!pStage->adjustColorsForFog) return;
    if (pStage->fogAlphaVariant) {
        switch (pStage->adjustColorsForFog) {
        case ACFF_MODULATE_RGB: RB_CalcModulateColorsByFog_Alpha(colors); return;
        case ACFF_MODULATE_RGBA: RB_CalcModulateRGBAsByFog_Alpha(colors); return;
        case ACFF_MODULATE_ALPHA: RB_CalcModulateAlphasByFog_Alpha(colors); return;
        default: break;
        }
    } else {
        switch (pStage->adjustColorsForFog) {
        case ACFF_MODULATE_RGB: RB_CalcModulateColorsByFog(colors); return;
        case ACFF_MODULATE_RGBA: RB_CalcModulateRGBAsByFog(colors); return;
        case ACFF_MODULATE_ALPHA: RB_CalcModulateAlphasByFog(colors); return;
        default: break;
        }
    }
    ri.Error(ERR_DROP_LEVEL, "ComputeColors - invalid adjustColorsForFog value '%d'\n", pStage->adjustColorsForFog);
}

__declspec(noinline) void __cdecl ComputeTexCoords(shaderStage_t *pStage)
{
    int i, b, tm;

    for (b = 0; b < 2; b++) {
        const textureBundle_t *bundle = &pStage->bundle[b];
        float *st = tess.svarsTexcoords[b][0];

        if (!bundle->image[0]) return;
        switch (bundle->tcGen) {
        case TCGEN_IDENTITY:
            memset(st, 0, tess.numVertices * 8);
            break;
        case TCGEN_LIGHTMAP:
            for (i = 0; i < tess.numVertices; i++) {
                st[i * 2 + 0] = tess.texcoords[i][2];
                st[i * 2 + 1] = tess.texcoords[i][3];
            }
            break;
        case TCGEN_TEXTURE:
            for (i = 0; i < tess.numVertices; i++) {
                st[i * 2 + 0] = tess.texcoords[i][0];
                st[i * 2 + 1] = tess.texcoords[i][1];
            }
            break;
        case TCGEN_ENVIRONMENT_MAPPED:
            RB_CalcEnvironmentTexCoords(st);
            break;
        case TCGEN_FOG:
            RB_CalcFogTexCoords(st);
            break;
        case TCGEN_VECTOR:
            for (i = 0; i < tess.numVertices; i++) {
                const float *xyz = tess.positions[i];
                st[i * 2 + 0] = (float)((double)xyz[0] * bundle->tcGenVectors[0][0]
                                        + (double)xyz[1] * bundle->tcGenVectors[0][1]
                                        + (double)xyz[2] * bundle->tcGenVectors[0][2]);
                st[i * 2 + 1] = (float)((double)xyz[0] * bundle->tcGenVectors[1][0]
                                        + (double)xyz[1] * bundle->tcGenVectors[1][1]
                                        + (double)xyz[2] * bundle->tcGenVectors[1][2]);
            }
            break;
        default:
            ri.Printf(PRINT_DEVELOPER_LEVEL, "WARNING: invalid tcGen '%d' specified for shader '%s'\n",
                      bundle->tcGen, ((const char *)(tess.shader)));
            return;
        }

        for (tm = 0; tm < bundle->numTexMods; tm++) {
            const texModInfo_t *texMod = ((const texModInfo_t *)(bundle->texMods)) + tm;
            switch (texMod->type) {
            case TMOD_NONE:
                tm = TR_MAX_TEXMODS; /* stops unless numTexMods is above 5 */
                break;
            case TMOD_TRANSFORM:
                RB_CalcTransformTexCoords(texMod, st);
                break;
            case TMOD_TURBULENT:
                RB_CalcTurbulentTexCoords(&texMod->wave, st);
                break;
            case TMOD_SCROLL:
                RB_CalcScrollTexCoords(texMod->scroll, st);
                break;
            case TMOD_SCALE:
                RB_CalcScaleTexCoords(texMod->scale, st);
                break;
            case TMOD_STRETCH:
                RB_CalcStretchTexCoords(&texMod->wave, st);
                break;
            case TMOD_ROTATE:
                RB_CalcRotateTexCoords(texMod->rotateSpeed, st);
                break;
            case TMOD_ENTITY_TRANSLATE:
                RB_CalcScrollTexCoords(
                    ((const trRefEntity_t *)(backEnd.currentEntity))->e.shaderTexCoord, st);
                break;
            case TMOD_OFFSET:
                RB_CalcOffsetTexCoords(texMod->scroll, st);
                break;
            case TMOD_PARALLAX:
                RB_CalcParallaxTexCoords(texMod->parallax, st);
                break;
            case TMOD_MACRO:
                RB_CalcMacroTexCoords(texMod->scale, st);
                break;
            default:
                break;
            }
        }
    }
}

static void ComputeFog(void)
{
    if (!tess.fogNum) return;
    if (tess.fogNum == FOGNUM_FARPLANE) {
        if (SHADER->fogDensityFlags & 4) RB_CalcAlphaFogDensities();
    } else if (SHADER->fogDensityFlags & 2) {
        RB_CalcAlphaFogDensities();
    }
}

static void RB_IterateStagesGeneric(shaderCommands_t *input)
{
    int stage;

    for (stage = 0; stage < 8; stage++) {
        shaderStage_t *pStage = XSTAGE(stage);
        if (!pStage) break;
        if (pStage->isDetail && !r_detailTextures->integer) continue;
        if (pStage->alphaGen == AGEN_SKY_ALPHA && tr.refdef.sky_alpha < 0.0099999998f) continue;
        if (pStage->alphaGen == AGEN_ONE_MINUS_SKY_ALPHA && tr.refdef.sky_alpha > 0.99000000953674316) continue;

        ComputeColors(pStage);
        ComputeTexCoords(pStage);
        if (!setArraysOnce) {
            qglEnableClientState(GL_COLOR_ARRAY);
            qglColorPointer(4, GL_UNSIGNED_BYTE, 0, input->svarsColors);
        }

        if (pStage->bundle[1].image[0]) {
            DrawMultitextured(input, stage);
        } else {
            if (!setArraysOnce) qglTexCoordPointer(2, GL_FLOAT, 0, input->svarsTexcoords[0]);
            if (pStage->bundle[0].vertexLightmap
                && (r_vertexLight->integer || glConfig.hardwareType == GLHW_PERMEDIA2) && r_lightmap->integer) {
                GL_Bind(((image_t *)(tr.whiteImage)));
            } else {
                R_BindAnimatedImage(&pStage->bundle[0]);
            }
            GL_State(pStage->stateBits | (backEnd.projection2D ? GLS_DEPTHTEST_DISABLE : 0));
            R_DrawElements(input->numIndices, input->indices);
        }

        /* r_lightmap stops after the first lightmap stage */
        if (r_lightmap->integer
            && (pStage->bundle[0].isLightmap || pStage->bundle[1].isLightmap || pStage->bundle[0].vertexLightmap))
            break;
    }
}

static void LockArrays(void)
{
    if (qglLockArraysEXT) {
        qglLockArraysEXT(0, tess.numVertices);
        GLimp_LogComment("glLockArraysEXT\n");
    }
}

static void UnlockArrays(void)
{
    if (qglUnlockArraysEXT) {
        qglUnlockArraysEXT();
        GLimp_LogComment("glUnlockArraysEXT\n");
    }
}

static void ProjectDlights(void)
{
    if (tess.dlightBits && !tess.noDlightProjection && SHADER->sort <= SS_OPAQUE) ProjectDlightTexture();
}

void __cdecl RB_StageIteratorGeneric(void)
{
    shaderCommands_t *input = &tess;
    shader_t *shader;

    RB_DeformTessGeometry();
    ComputeFog();
    if (r_logFile->integer)
        GLimp_LogComment(va("--- RB_StageIteratorGeneric( %s ) ---\n", ((const char *)(input->shader))));

    GL_Cull(SHADER->cullType);
    if (SHADER->polygonOffset) {
        qglEnable(GL_POLYGON_OFFSET_FILL);
        qglPolygonOffset(r_offsetFactor->value, r_offsetUnits->value);
    }

    /* the arrays are set once when one stage without multitexture draws */
    if (input->numPasses > 1 || (XSTAGE(0) && XSTAGE(0)->multitextureEnv)) {
        setArraysOnce = 0;
        qglDisableClientState(GL_COLOR_ARRAY);
        qglDisableClientState(GL_TEXTURE_COORD_ARRAY);
    } else {
        setArraysOnce = 1;
        qglEnableClientState(GL_COLOR_ARRAY);
        qglColorPointer(4, GL_UNSIGNED_BYTE, 0, tess.svarsColors);
        qglEnableClientState(GL_TEXTURE_COORD_ARRAY);
        qglTexCoordPointer(2, GL_FLOAT, 0, tess.svarsTexcoords[0]);
    }
    qglVertexPointer(3, GL_FLOAT, 16, tess.positions);
    LockArrays();
    if (!setArraysOnce) {
        qglEnableClientState(GL_TEXTURE_COORD_ARRAY);
        qglEnableClientState(GL_COLOR_ARRAY);
    }

    RB_IterateStagesGeneric(input);
    ProjectDlights();
    UnlockArrays();

    shader = SHADER;
    if (shader->polygonOffset) qglDisable(GL_POLYGON_OFFSET_FILL);
}

void __cdecl RB_StageIteratorVertexLitTextureUnfogged(void)
{
    if (backEnd.sphereColorFunction)
        ((color_function_t)(uintptr_t)backEnd.sphereColorFunction)(tess.svarsColors[0]);
    else
        RB_CalcDiffuseColor(tess.svarsColors[0]);
    if (r_logFile->integer)
        GLimp_LogComment(va("--- RB_StageIteratorVertexLitTexturedUnfogged( %s ) ---\n",
                            ((const char *)(tess.shader))));

    GL_Cull(SHADER->cullType);
    qglEnableClientState(GL_COLOR_ARRAY);
    qglEnableClientState(GL_TEXTURE_COORD_ARRAY);
    qglColorPointer(4, GL_UNSIGNED_BYTE, 0, tess.svarsColors);
    qglTexCoordPointer(2, GL_FLOAT, 16, tess.texcoords[0]);
    qglVertexPointer(3, GL_FLOAT, 16, tess.positions);
    LockArrays();

    R_BindAnimatedImage(&XSTAGE(0)->bundle[0]);
    GL_State(XSTAGE(0)->stateBits);
    R_DrawElements(tess.numIndices, tess.indices);

    ProjectDlights();
    UnlockArrays();
}

void __cdecl RB_StageIteratorLightmappedMultitextureUnfogged(void)
{
    if (r_logFile->integer)
        GLimp_LogComment(va("--- RB_StageIteratorLightmappedMultitextureUnfogged( %s ) ---\n",
                            ((const char *)(tess.shader))));

    GL_Cull(SHADER->cullType);
    GL_State(GLS_DEPTHMASK_TRUE);
    qglVertexPointer(3, GL_FLOAT, 16, tess.positions);
    qglEnableClientState(GL_COLOR_ARRAY);
    qglColorPointer(4, GL_UNSIGNED_BYTE, 0, tess.constantColor255);

    /* the base texture on unit 0 */
    GL_SelectTexture(0);
    qglEnableClientState(GL_TEXTURE_COORD_ARRAY);
    R_BindAnimatedImage(&XSTAGE(0)->bundle[0]);
    qglTexCoordPointer(2, GL_FLOAT, 16, tess.texcoords[0]);

    /* the lightmap on unit 1 */
    GL_SelectTexture(1);
    qglEnable(GL_TEXTURE_2D);
    GL_TexEnv(r_lightmap->integer ? GL_REPLACE : GL_MODULATE);
    R_BindAnimatedImage(&XSTAGE(0)->bundle[1]);
    qglEnableClientState(GL_TEXTURE_COORD_ARRAY);
    qglTexCoordPointer(2, GL_FLOAT, 16, &tess.texcoords[0][2]);
    LockArrays();

    R_DrawElements(tess.numIndices, tess.indices);
    qglDisable(GL_TEXTURE_2D);
    qglDisableClientState(GL_TEXTURE_COORD_ARRAY);
    GL_SelectTexture(0);

    ProjectDlights();
    UnlockArrays();
}

void __cdecl RB_EndSurface(void)
{
    shaderCommands_t *input = &tess;

    if (input->numIndices == 0) return;
    if (input->indices[SHADER_MAX_INDEXES - 1] != 0)
        ri.Error(ERR_DROP_LEVEL, "RB_EndSurface() - SHADER_MAX_INDEXES hit");
    if (input->positions[SHADER_MAX_VERTEXES - 1][0] != 0)
        ri.Error(ERR_DROP_LEVEL, "RB_EndSurface() - SHADER_MAX_VERTEXES hit");

    if (input->shader == tr.shadowShader) {
        RB_ShadowTessEnd();
        return;
    }
    /* r_debugSort draws only the sorts up to its value */
    if (r_debugSort->integer && r_debugSort->integer < SHADER->sort) return;

    backEnd.pc.c_shaders++;
    backEnd.pc.c_vertexes += input->numVertices;
    backEnd.pc.c_indexes += input->numIndices;
    backEnd.pc.c_totalIndexes += input->numIndices * input->numPasses;

    if (!input->currentStageIteratorFunc) {
        input->numIndices = 0;
        return;
    }

    if (input->shader == tr.projectionShadowShader) {
        /* not in the original: each pixel of one entity's projected shadow is darkened once */
        int masked = RB_ProjectionShadowMaskBegin();
        ((stage_iterator_t)(uintptr_t)input->currentStageIteratorFunc)();
        RB_ProjectionShadowMaskEnd(masked);
    } else {
        ((stage_iterator_t)(uintptr_t)input->currentStageIteratorFunc)();
    }

    if (!(tr.refdef.rdflags & RDF_NOWORLDMODEL) && !backEnd.projection2D) {
        if (r_showtris->integer) DrawTris(input, r_showtris->integer);
        if (r_shownormals->integer) DrawNormals(input, r_shownormals->integer > 1);
    }
    input->numIndices = 0;
    GLimp_LogComment("----------\n");
}

/*
 * RB_BeginSurface: the far-plane fog (fogNum 9999) replaces the surface's fog
 * outside 2D and lens flares, and on sky shaders only when the far plane
 * culls. Each fog case has its own stage list.
 */
void __cdecl RB_BeginSurface(shader_t *shader, int fogNum)
{
    tess.numIndices = 0;
    tess.numVertices = 0;
    tess.shader = shader;
    tess.dlightBits = 0;
    tess.hasVertexColors = r_vertexLight->integer || glConfig.hardwareType == GLHW_PERMEDIA2;

    if (backEnd.view.fogEnabled && !tess.noGlobalFog && (!shader->isSky || backEnd.view.extraFrustumPlanes)
        && !backEnd.projection2D)
        fogNum = FOGNUM_FARPLANE;
    tess.fogNum = fogNum;

    if (fogNum == FOGNUM_FARPLANE) {
        if (shader->useGLFog && r_useglfog->integer) {
            tess.xstages = shader->unfoggedStages;
            tess.numPasses = shader->numUnfoggedPasses;
            tess.currentStageIteratorFunc = RB_GLFogStageIteratorFunc;
            return;
        }
        tess.xstages = shader->globalFogStages;
        tess.numPasses = shader->numGlobalFogPasses;
    } else if (fogNum == 0) {
        tess.xstages = shader->unfoggedStages;
        tess.numPasses = shader->numUnfoggedPasses;
        tess.currentStageIteratorFunc = shader->optimalStageIteratorFunc;
        return;
    } else {
        tess.xstages = shader->foggedStages;
        tess.numPasses = shader->numFoggedPasses;
    }
    tess.currentStageIteratorFunc =
        shader->isSky ? shader->optimalStageIteratorFunc : RB_StageIteratorGeneric;
}
