/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

/* tr_shader.c: the shader script parser (stages, texture modifiers, deforms,
 * sky and general keywords), the shader text hash, FinishShader's collapses
 * and the shader registration entry points. Built with /arch:IA32. */
#include <ctype.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "tr_local.h"
#include "tr_public.h"

enum
{
    PRINT_WARNING_LEVEL = 3,
    ERR_DROP_LEVEL = 1
};
enum
{
    MAX_SHADER_STAGES = 8,
    MAX_SHADER_DEFORMS = 3,
    TEXMODS_PER_STAGE = 4,
    SHADER_HASH_SIZE = 1024
};
enum
{
    GL_REPEAT_MODE = 0x2901,
    GL_CLAMP_MODE = 0x812f
};
#define FROM_ENTITY 1234567.0f

/* deformStage_t (52 bytes) */
typedef struct {
    int32_t deformation;                /* 0x00: DEFORM_* 1-16 */
    float moveVector[3];                /* 0x04 */
    waveForm_t deformationWave;   /* 0x10 */
    float deformationSpread;            /* 0x24 */
    float bulgeWidth;                   /* 0x28 */
    float bulgeHeight;                  /* 0x2c */
    float bulgeSpeed;                   /* 0x30 */
} deformStage_t;

/* shaderFull_t (0x214 bytes): the prefix tr_shade and the back end know, plus
 * the deforms and the last field. */
typedef struct {
    shader_t p;            /* 0x000-0x20f */
    int32_t field_210;                  /* 0x210 */
} shaderFull_t;

typedef char shader_size_check[(sizeof(shaderFull_t) == 0x214 && sizeof(shaderStage_t) == 0x2ec
                                && sizeof(deformStage_t) == 52) ? 1 : -1];

#define SHADER_I32(o) (*(int32_t *)(void *)((unsigned char *)&shader + (o)))
#define SHADER_F32(o) (*(float *)(void *)((unsigned char *)&shader + (o)))
#define NUM_DEFORMS SHADER_I32(0xf0)
#define DEFORMS ((deformStage_t *)(void *)((unsigned char *)&shader + 0xf4))

/* A shader text record (76 bytes, ri.Malloc): the name, where the shader's
 * text starts, and the hash chain. */
typedef struct shaderText_s {
    char name[64];                      /* 0x00 */
    int32_t field_40;                   /* 0x40 */
    int32_t field_44;                   /* 0x44 */
    struct shaderText_s *next;          /* 0x48 */
} shaderText_t;

/* ---- module state (the original's BSS order) ---------------------------- */
static shaderStage_t alphaFoggedStages[MAX_SHADER_STAGES];
static int32_t currentShader;
static int32_t shader_force32bit;
/* bundle-major: R_FindShader points stage i bundle b at texMods[b][i] */
static texModInfo_t texMods[2][MAX_SHADER_STAGES][TEXMODS_PER_STAGE];
static shaderStage_t foggedStages[MAX_SHADER_STAGES];
static shaderFull_t shader;
static int32_t shader_noPicMip;
static shaderText_t *hashTable[SHADER_HASH_SIZE];
static shaderStage_t unfoggedStages[MAX_SHADER_STAGES];
static char *s_shaderText;
static int32_t fogOnly;
static int32_t shader_noMipMaps;

typedef char texmods_size_check[(sizeof(texMods) == 4864) ? 1 : -1];

/* ---- conversions --------------------------------------------------------- */

/* __ftol2_sse and fistp with chop: truncation, 0x80000000 outside the int
 * range or for a NaN */
static int FloatToInt(double value)
{
    if (!(value > -2147483649.0 && value < 2147483648.0)) return (int)0x80000000;
    return (int)value;
}

/* a 64-bit fistp with chop, of which the low word is used: 0 outside the
 * 64-bit range or for a NaN */
static int TruncLow32(double value)
{
    if (!(value > -9223372036854775808.0 && value < 9223372036854775808.0)) return 0;
    return (int)(long long)value;
}

/* ---- shader text hash ---------------------------------------------------- */

static int generateHashValue(const char *fname)
{
    int i = 0;
    int hash = 0;
    while (fname[i] != '\0') {
        char letter = (char)tolower(fname[i]);
        if (letter == '.') break;
        if (letter == '\\') letter = '/';
        hash += (int)letter * (i + 119);
        i++;
    }
    return hash & (SHADER_HASH_SIZE - 1);
}

static shaderText_t *AddShaderTextToHash(const char *name, int hash)
{
    shaderText_t *text = (shaderText_t *)ri.Malloc(sizeof(shaderText_t));
    memset(text, 0, sizeof(shaderText_t));
    strncpy(text->name, name, 64);
    text->next = hashTable[hash];
    hashTable[hash] = text;
    return text;
}

static shaderText_t *AllocShaderText(const char *name)
{
    return AddShaderTextToHash(name, generateHashValue(name));
}

/* the record for a name, added when it is missing */
static shaderText_t *FindShaderText(const char *name)
{
    int hash = generateHashValue(name);
    shaderText_t *text;
    for (text = hashTable[hash]; text; text = text->next)
        if (!Q_stricmp(text->name, name)) return text;
    return AddShaderTextToHash(name, hash);
}

/* ---- keyword helpers ----------------------------------------------------- */

/* Alice's ParseVector reads count numbers without parentheses. */
static int ParseVector(char **text, int count, float *v)
{
    int i;
    for (i = 0; i < count; i++) {
        char *token = COM_ParseExt(text, 0);
        if (!token[0]) {
            ri.Printf(PRINT_WARNING_LEVEL, "WARNING: missing vector element in shader '%s'\n", shader.p.name);
            return 0;
        }
        v[i] = (float)atof(token);
    }
    return 1;
}

static uint32_t NameToAFunc(const char *funcname)
{
    if (!Q_stricmp(funcname, "GT0")) return 0x10000000;
    if (!Q_stricmp(funcname, "LT128")) return 0x20000000;
    if (!Q_stricmp(funcname, "GE128")) return 0x40000000;
    ri.Printf(PRINT_WARNING_LEVEL, "WARNING: invalid alphaFunc name '%s' in shader '%s'\n", funcname, shader.p.name);
    return 0;
}

static int NameToSrcBlendMode(const char *name)
{
    if (!Q_stricmp(name, "GL_ONE")) return 2;
    if (!Q_stricmp(name, "GL_ZERO")) return 1;
    if (!Q_stricmp(name, "GL_DST_COLOR")) return 3;
    if (!Q_stricmp(name, "GL_ONE_MINUS_DST_COLOR")) return 4;
    if (!Q_stricmp(name, "GL_SRC_ALPHA")) return 5;
    if (!Q_stricmp(name, "GL_ONE_MINUS_SRC_ALPHA")) return 6;
    if (!Q_stricmp(name, "GL_DST_ALPHA")) return 7;
    if (!Q_stricmp(name, "GL_ONE_MINUS_DST_ALPHA")) return 8;
    if (!Q_stricmp(name, "GL_SRC_ALPHA_SATURATE")) return 9;
    ri.Printf(PRINT_WARNING_LEVEL, "WARNING: unknown blend mode '%s' in shader '%s', substituting GL_ONE\n", name,
              shader.p.name);
    return 2;
}

static int NameToDstBlendMode(const char *name)
{
    if (!Q_stricmp(name, "GL_ONE")) return 0x20;
    if (!Q_stricmp(name, "GL_ZERO")) return 0x10;
    if (!Q_stricmp(name, "GL_SRC_ALPHA")) return 0x50;
    if (!Q_stricmp(name, "GL_ONE_MINUS_SRC_ALPHA")) return 0x60;
    if (!Q_stricmp(name, "GL_DST_ALPHA")) return 0x70;
    if (!Q_stricmp(name, "GL_ONE_MINUS_DST_ALPHA")) return 0x80;
    if (!Q_stricmp(name, "GL_SRC_COLOR")) return 0x30;
    if (!Q_stricmp(name, "GL_ONE_MINUS_SRC_COLOR")) return 0x40;
    ri.Printf(PRINT_WARNING_LEVEL, "WARNING: unknown blend mode '%s' in shader '%s', substituting GL_ONE\n", name,
              shader.p.name);
    return 0x20;
}

static int NameToGenFunc(const char *funcname)
{
    if (!Q_stricmp(funcname, "sin")) return 1;
    if (!Q_stricmp(funcname, "square")) return 2;
    if (!Q_stricmp(funcname, "triangle")) return 3;
    if (!Q_stricmp(funcname, "sawtooth")) return 4;
    if (!Q_stricmp(funcname, "inversesawtooth")) return 5;
    if (!Q_stricmp(funcname, "noise")) return 8;
    ri.Printf(PRINT_WARNING_LEVEL, "WARNING: invalid genfunc name '%s' in shader '%s'\n", funcname, shader.p.name);
    return 1;
}

/* Alice: "fromEntity" stands for 1234567 (the entity's value at draw time);
 * "random" gives a random phase. Deliberate fix: the original writes the
 * random value into the amplitude and leaves the phase 0 (no shipped Alice
 * shader uses a random phase). */
static void ParseWaveForm(char **text, waveForm_t *wave)
{
    char *token = COM_ParseExt(text, 0);
    if (!token[0]) {
        ri.Printf(PRINT_WARNING_LEVEL, "WARNING: missing waveform parm in shader '%s'\n", shader.p.name);
        return;
    }
    wave->func = NameToGenFunc(token);

    token = COM_ParseExt(text, 0);
    if (!token[0]) {
        ri.Printf(PRINT_WARNING_LEVEL, "WARNING: missing BASE waveform parm in shader '%s'\n", shader.p.name);
        return;
    }
    wave->base = !Q_stricmp(token, "fromEntity") ? FROM_ENTITY : (float)atof(token);

    token = COM_ParseExt(text, 0);
    if (!token[0]) {
        ri.Printf(PRINT_WARNING_LEVEL, "WARNING: missing AMPLITUDE waveform parm in shader '%s'\n", shader.p.name);
        return;
    }
    wave->amplitude = !Q_stricmp(token, "fromEntity") ? FROM_ENTITY : (float)atof(token);

    token = COM_ParseExt(text, 0);
    if (!token[0]) {
        ri.Printf(PRINT_WARNING_LEVEL, "WARNING: missing PHASE waveform parm in shader '%s'\n", shader.p.name);
        return;
    }
    if (!Q_stricmp(token, "fromEntity"))
        wave->phase = FROM_ENTITY;
    else if (!Q_stricmp(token, "random"))
        wave->phase = (float)((double)(rand() & 0x7fff) / 32767.0);
    else
        wave->phase = (float)atof(token);

    token = COM_ParseExt(text, 0);
    if (!token[0]) {
        ri.Printf(PRINT_WARNING_LEVEL, "WARNING: missing FREQUENCY waveform parm in shader '%s'\n", shader.p.name);
        return;
    }
    wave->frequency = !Q_stricmp(token, "fromEntity") ? FROM_ENTITY : (float)atof(token);
}

/* reads up to count numbers into v; 0 (after the caller's warning) when one
 * is missing */
static int ParseFloats(char **text, int count, float *v)
{
    int i;
    for (i = 0; i < count; i++) {
        char *token = COM_ParseExt(text, 0);
        if (!token[0]) return 0;
        v[i] = (float)atof(token);
    }
    return 1;
}

/* a number, or 1234567 for "fromEntity" */
static float EntityOrNumber(const char *token)
{
    return !Q_stricmp(token, "fromEntity") ? FROM_ENTITY : (float)atof(token);
}

/* Alice texture modifiers: transform 1, turb 2, scroll 3, scale 4, stretch 5,
 * rotate 6, entityTranslate 7, offset 9, parallax 10, macro 11. The count
 * is raised before the keyword is read. */
static void ParseTexMod(int bundleIndex, shaderStage_t *stage, char *buffer)
{
    textureBundle_t *bundle = &stage->bundle[bundleIndex];
    texModInfo_t *tmi;
    char **text = &buffer;
    char *token;

    if (bundle->numTexMods == TEXMODS_PER_STAGE) {
        ri.Error(ERR_DROP_LEVEL, "ERROR: too many tcMod stages in shader '%s'\n", shader.p.name);
        return;
    }
    tmi = ((texModInfo_t *)(bundle->texMods)) + bundle->numTexMods;
    bundle->numTexMods++;

    token = COM_ParseExt(text, 0);
    if (!Q_stricmp(token, "turb")) {
        token = COM_ParseExt(text, 0);
        if (!token[0]) {
            ri.Printf(PRINT_WARNING_LEVEL, "WARNING: missing tcMod turb parms in shader '%s'\n", shader.p.name);
            return;
        }
        tmi->wave.base = (float)atof(token);
        if (!ParseFloats(text, 3, &tmi->wave.amplitude)) {
            ri.Printf(PRINT_WARNING_LEVEL, "WARNING: missing tcMod turb in shader '%s'\n", shader.p.name);
            return;
        }
        tmi->type = 2;
    } else if (!Q_stricmp(token, "scale")) {
        if (!ParseFloats(text, 2, tmi->scale)) {
            ri.Printf(PRINT_WARNING_LEVEL, "WARNING: missing scale parms in shader '%s'\n", shader.p.name);
            return;
        }
        tmi->type = 4;
    } else if (!Q_stricmp(token, "scroll")) {
        token = COM_ParseExt(text, 0);
        if (token[0]) {
            tmi->scroll[0] = EntityOrNumber(token);
            token = COM_ParseExt(text, 0);
        }
        if (!token[0]) {
            ri.Printf(PRINT_WARNING_LEVEL, "WARNING: missing scale scroll parms in shader '%s'\n", shader.p.name);
            return;
        }
        tmi->scroll[1] = EntityOrNumber(token);
        tmi->type = 3;
    } else if (!Q_stricmp(token, "stretch")) {
        ParseWaveForm(text, &tmi->wave);
        tmi->type = 5;
    } else if (!Q_stricmp(token, "transform")) {
        if (!ParseFloats(text, 6, &tmi->matrix[0][0])) {
            ri.Printf(PRINT_WARNING_LEVEL, "WARNING: missing transform parms in shader '%s'\n", shader.p.name);
            return;
        }
        tmi->type = 1;
    } else if (!Q_stricmp(token, "rotate")) {
        token = COM_ParseExt(text, 0);
        if (!token[0]) {
            ri.Printf(PRINT_WARNING_LEVEL, "WARNING: missing tcMod rotate parms in shader '%s'\n", shader.p.name);
            return;
        }
        tmi->rotateSpeed = EntityOrNumber(token);
        tmi->type = 6;
    } else if (!Q_stricmp(token, "offset")) {
        token = COM_ParseExt(text, 0);
        if (token[0]) {
            tmi->scroll[0] = EntityOrNumber(token);
            token = COM_ParseExt(text, 0);
        }
        if (!token[0]) {
            ri.Printf(PRINT_WARNING_LEVEL, "WARNING: missing offset parms in shader '%s'\n", shader.p.name);
            return;
        }
        tmi->scroll[1] = EntityOrNumber(token);
        tmi->type = 9;
    } else if (!Q_stricmp(token, "entityTranslate")) {
        tmi->type = 7;
    } else if (!Q_stricmp(token, "parallax")) {
        if (!ParseFloats(text, 2, tmi->parallax)) {
            ri.Printf(PRINT_WARNING_LEVEL, "WARNING: missing rate parms in shader '%s'\n", shader.p.name);
            return;
        }
        tmi->type = 10;
    } else if (!Q_stricmp(token, "macro")) {
        /* macro keeps the reciprocals and needs normals */
        token = COM_ParseExt(text, 0);
        if (token[0]) {
            tmi->scale[0] = (float)(1.0 / atof(token));
            token = COM_ParseExt(text, 0);
        }
        if (!token[0]) {
            ri.Printf(PRINT_WARNING_LEVEL, "WARNING: missing scale parms in shader '%s' for macro definition\n",
                      shader.p.name);
            return;
        }
        tmi->type = 11;
        tmi->scale[1] = (float)(1.0 / atof(token));
        shader.p.needsNormal = 1;
    } else {
        ri.Printf(PRINT_WARNING_LEVEL, "WARNING: unknown tcMod '%s' in shader '%s'\n", token, shader.p.name);
    }
}

/* the colour bytes of rgbGen const and colorwave: fistp with chop, low byte */
static void ColorBytesFromVector(shaderStage_t *stage, const float *v)
{
    stage->constantColor[0] = (uint8_t)FloatToInt((double)v[0] * 255.0);
    stage->constantColor[1] = (uint8_t)FloatToInt((double)v[1] * 255.0);
    stage->constantColor[2] = (uint8_t)FloatToInt((double)v[2] * 255.0);
}

static void *FindStageImage(const shaderStage_t *stage, const char *name, int wrapMode)
{
    return R_FindImageFile(name, !stage->noMipMaps, !stage->noPicMip, stage->force32bit, wrapMode);
}

static int ParseStage(shaderStage_t *stage, char **text)
{
    char *token;
    uint32_t depthMaskBits = 0x100, blendSrcBits = 0, blendDstBits = 0, atestBits = 0, depthFuncBits = 0;
    uint32_t depthTestBits = 0;
    int depthMaskExplicit = 0;
    int bundleIndex = 0;
    /* Deliberate fix: the original converts these even when ParseVector
     * fails, reading uninitialized stack; missing elements are now 0. */
    float colorwaveVector[3] = { 0.0f, 0.0f, 0.0f }, constantVector[3] = { 0.0f, 0.0f, 0.0f };

    stage->active = 1;
    stage->noMipMaps = shader_noMipMaps;
    stage->noPicMip = shader_noPicMip;
    stage->force32bit = shader_force32bit;

    for (;;) {
        token = COM_ParseExt(text, 1);
        if (!token[0]) {
            ri.Printf(PRINT_WARNING_LEVEL, "WARNING: no matching '}' found\n");
            return 0;
        }
        if (token[0] == '}') break;

        if (!Q_stricmp(token, "nomipmaps")) {
            stage->noMipMaps = 1;
        } else if (!Q_stricmp(token, "nopicmip")) {
            stage->noPicMip = 1;
        } else if (!Q_stricmp(token, "force32bit")) {
            stage->force32bit = 1;
        } else if (!Q_stricmp(token, "map")) {
            textureBundle_t *bundle;
            token = COM_ParseExt(text, 0);
            if (!token[0]) {
                ri.Printf(PRINT_WARNING_LEVEL, "WARNING: missing parameter for 'map' keyword in shader '%s'\n",
                          shader.p.name);
                return 0;
            }
            bundle = &stage->bundle[bundleIndex];
            if (!Q_stricmp(token, "$whiteimage")) {
                bundle->image[0] = tr.whiteImage;
            } else if (!Q_stricmp(token, "$lightmap")) {
                bundle->isLightmap = 1;
                if (shader.p.lightmapIndex < 0)
                    bundle->image[0] = tr.whiteImage;
                else
                    bundle->image[0] = tr.lightmaps[shader.p.lightmapIndex];
            } else {
                void *image = FindStageImage(stage, token, GL_REPEAT_MODE);
                bundle->image[0] = image;
                if (!image) {
                    ri.Printf(PRINT_WARNING_LEVEL, "WARNING: R_FindImageFile could not find '%s' in shader '%s'\n",
                              token, shader.p.name);
                    return 0;
                }
            }
        } else if (!Q_stricmp(token, "clampmap")) {
            void *image;
            token = COM_ParseExt(text, 0);
            if (!token[0]) {
                ri.Printf(PRINT_WARNING_LEVEL, "WARNING: missing parameter for 'clampmap' keyword in shader '%s'\n",
                          shader.p.name);
                return 0;
            }
            image = FindStageImage(stage, token, GL_CLAMP_MODE);
            stage->bundle[bundleIndex].image[0] = image;
            if (!image) {
                ri.Printf(PRINT_WARNING_LEVEL, "WARNING: R_FindImageFile could not find '%s' in shader '%s'\n", token,
                          shader.p.name);
                return 0;
            }
        } else if (!Q_stricmp(token, "animMap") || !Q_stricmp(token, "animMapOnce")) {
            textureBundle_t *bundle = &stage->bundle[bundleIndex];
            shader.p.flags |= 1;
            if (!Q_stricmp(token, "animMapOnce")) bundle->animationFlags |= 1;
            token = COM_ParseExt(text, 0);
            if (!token[0]) {
                ri.Printf(PRINT_WARNING_LEVEL, "WARNING: missing parameter for 'animMmap' keyword in shader '%s'\n",
                          shader.p.name);
                return 0;
            }
            bundle->imageAnimationSpeed = (float)atof(token);
            for (token = COM_ParseExt(text, 0); token[0]; token = COM_ParseExt(text, 0)) {
                int num = bundle->numImageAnimations;
                if (num < MAX_IMAGE_ANIMATIONS) {
                    void *image = FindStageImage(stage, token, GL_REPEAT_MODE);
                    bundle->image[num] = image;
                    if (!image) {
                        ri.Printf(PRINT_WARNING_LEVEL,
                                  "WARNING: R_FindImageFile could not find '%s' in shader '%s'\n", token,
                                  shader.p.name);
                        return 0;
                    }
                    bundle->numImageAnimations++;
                } else {
                    ri.Printf(PRINT_WARNING_LEVEL,
                              "WARNING: mapanim - too many animated textures specified for shader '%s'\n",
                              shader.p.name);
                }
            }
        } else if (!Q_stricmp(token, "alphatest")) {
            /* Alice: alphatest <func> <value> packs the function in bits 24-26
             * and the reference in bits 16-23 */
            uint32_t func;
            token = COM_ParseExt(text, 0);
            if (!token[0]) {
                ri.Printf(PRINT_WARNING_LEVEL, "WARNING: missing parameter for 'alphaTest' keyword in shader %s\n",
                          shader.p.name);
                continue;
            }
            if (!Q_stricmp(token, "equal")) func = 1;
            else if (!Q_stricmp(token, "notequal")) func = 2;
            else if (!Q_stricmp(token, "greater")) func = 3;
            else if (!Q_stricmp(token, "less")) func = 4;
            else if (!Q_stricmp(token, "greaterequal")) func = 5;
            else if (!Q_stricmp(token, "lessequal")) func = 6;
            else func = atestBits; /* an unknown name shifts the previous bits */
            atestBits = func << 24;
            token = COM_ParseExt(text, 0);
            if (!token[0]) {
                ri.Printf(PRINT_WARNING_LEVEL, "WARNING: missing constant for 'alphaTest' keyword in shader %s\n",
                          shader.p.name);
                continue;
            }
            atestBits |= (uint32_t)TruncLow32(atof(token) * 255.0) << 16;
        } else if (!Q_stricmp(token, "alphaFunc")) {
            token = COM_ParseExt(text, 0);
            if (!token[0]) {
                ri.Printf(PRINT_WARNING_LEVEL, "WARNING: missing parameter for 'alphaFunc' keyword in shader '%s'\n",
                          shader.p.name);
                return 0;
            }
            atestBits = NameToAFunc(token);
        } else if (!Q_stricmp(token, "depthfunc")) {
            token = COM_ParseExt(text, 0);
            if (!token[0]) {
                ri.Printf(PRINT_WARNING_LEVEL, "WARNING: missing parameter for 'depthfunc' keyword in shader '%s'\n",
                          shader.p.name);
                return 0;
            }
            if (!Q_stricmp(token, "lequal")) depthFuncBits = 0;
            else if (!Q_stricmp(token, "equal")) depthFuncBits = 0x800;
            else
                ri.Printf(PRINT_WARNING_LEVEL, "WARNING: unknown depthfunc '%s' in shader '%s'\n", token,
                          shader.p.name);
        } else if (!Q_stricmp(token, "detail")) {
            stage->isDetail = 1;
        } else if (!Q_stricmp(token, "blendfunc")) {
            token = COM_ParseExt(text, 0);
            if (!token[0]) {
                ri.Printf(PRINT_WARNING_LEVEL, "WARNING: missing parm for blendFunc in shader '%s'\n", shader.p.name);
                continue;
            }
            if (!Q_stricmp(token, "add")) {
                blendSrcBits = 2;
                blendDstBits = 0x20;
            } else if (!Q_stricmp(token, "filter")) {
                blendSrcBits = 3;
                blendDstBits = 0x10;
            } else if (!Q_stricmp(token, "blend")) {
                blendSrcBits = 5;
                blendDstBits = 0x60;
            } else {
                blendSrcBits = NameToSrcBlendMode(token);
                token = COM_ParseExt(text, 0);
                if (!token[0]) {
                    ri.Printf(PRINT_WARNING_LEVEL, "WARNING: missing parm for blendFunc in shader '%s'\n",
                              shader.p.name);
                    continue;
                }
                blendDstBits = NameToDstBlendMode(token);
            }
            /* blending clears the depth write unless depthwrite was given */
            if (!depthMaskExplicit) depthMaskBits = 0;
        } else if (!Q_stricmp(token, "rgbGen")) {
            token = COM_ParseExt(text, 0);
            if (!token[0]) {
                ri.Printf(PRINT_WARNING_LEVEL, "WARNING: missing parameters for rgbGen in shader '%s'\n",
                          shader.p.name);
                continue;
            }
            if (!Q_stricmp(token, "wave")) {
                ParseWaveForm(text, &stage->rgbWave);
                stage->rgbGen = 8;
            } else if (!Q_stricmp(token, "colorwave")) {
                ParseVector(text, 3, colorwaveVector);
                ColorBytesFromVector(stage, colorwaveVector);
                ParseWaveForm(text, &stage->rgbWave);
                stage->rgbGen = 9;
            } else if (!Q_stricmp(token, "identity")) {
                stage->rgbGen = 1;
            } else if (!Q_stricmp(token, "identityLighting")) {
                stage->rgbGen = 2;
            } else if (!Q_stricmp(token, "global")) {
                stage->rgbGen = 15;
            } else if (!Q_stricmp(token, "entity") || !Q_stricmp(token, "fromentity")) {
                stage->rgbGen = 3;
            } else if (!Q_stricmp(token, "oneMinusEntity")) {
                stage->rgbGen = 4;
            } else if (!Q_stricmp(token, "vertex") || !Q_stricmp(token, "fromclient")) {
                stage->rgbGen = 6;
                if (stage->alphaGen == 0) stage->alphaGen = 4;
            } else if (!Q_stricmp(token, "exactVertex")) {
                stage->rgbGen = 5;
            } else if (!Q_stricmp(token, "lightingDiffuse")) {
                stage->rgbGen = 10;
            } else if (!Q_stricmp(token, "oneMinusVertex")) {
                stage->rgbGen = 7;
            } else if (!Q_stricmp(token, "globalColor")) {
                stage->rgbGen = 15;
            } else if (!Q_stricmp(token, "const") || !Q_stricmp(token, "constant")) {
                ParseVector(text, 3, constantVector);
                stage->rgbGen = 12;
                ColorBytesFromVector(stage, constantVector);
            } else {
                ri.Printf(PRINT_WARNING_LEVEL, "WARNING: unknown rgbGen parameter '%s' in shader '%s'\n", token,
                          shader.p.name);
            }
        } else if (!Q_stricmp(token, "alphaGen")) {
            token = COM_ParseExt(text, 0);
            if (!token[0]) {
                ri.Printf(PRINT_WARNING_LEVEL, "WARNING: missing parameters for alphaGen in shader '%s'\n",
                          shader.p.name);
                continue;
            }
            if (!Q_stricmp(token, "wave")) {
                ParseWaveForm(text, &stage->alphaWave);
                stage->alphaGen = 7;
            } else if (!Q_stricmp(token, "identity")) {
                stage->alphaGen = 0;
            } else if (!Q_stricmp(token, "global")) {
                stage->alphaGen = 16;
            } else if (!Q_stricmp(token, "entity") || !Q_stricmp(token, "fromentity")) {
                stage->alphaGen = 2;
            } else if (!Q_stricmp(token, "oneMinusEntity")) {
                stage->alphaGen = 3;
            } else if (!Q_stricmp(token, "vertex") || !Q_stricmp(token, "fromclient")) {
                stage->alphaGen = 4;
            } else if (!Q_stricmp(token, "lightingSpecular")) {
                /* Alice: a maximum alpha and a light origin, both optional */
                shader.p.needsNormal = 1;
                stage->alphaMax = 255.0f;
                stage->specOrigin[0] = -960.0f;
                stage->alphaGen = 6;
                stage->specOrigin[1] = 1980.0f;
                stage->specOrigin[2] = 96.0f;
                token = COM_ParseExt(text, 0);
                if (token[0]) {
                    stage->alphaMax = (float)(atof(token) * 255.0);
                    ParseVector(text, 3, stage->specOrigin);
                }
            } else if (!Q_stricmp(token, "oneMinusVertex")) {
                stage->alphaGen = 5;
            } else if (!Q_stricmp(token, "portal")) {
                stage->alphaGen = 8;
                token = COM_ParseExt(text, 0);
                if (!token[0]) {
                    shader.p.fDistRange = 256.0f;
                    ri.Printf(PRINT_WARNING_LEVEL,
                              "WARNING: missing range parameter for alphaGen portal in shader '%s', defaulting to 256\n",
                              shader.p.name);
                } else {
                    shader.p.fDistRange = (float)atof(token);
                }
            } else if (!Q_stricmp(token, "dot") || !Q_stricmp(token, "oneMinusDot")) {
                shader.p.needsNormal = 1;
                stage->alphaMin = 0.0f;
                stage->alphaMax = 1.0f;
                stage->alphaGen = !Q_stricmp(token, "dot") ? 13 : 14;
                token = COM_ParseExt(text, 0);
                if (token[0]) {
                    stage->alphaMin = (float)atof(token);
                    token = COM_ParseExt(text, 0);
                    if (token[0]) stage->alphaMax = (float)atof(token);
                }
            } else if (!Q_stricmp(token, "globalAlpha")) {
                stage->alphaGen = 16;
            } else if (!Q_stricmp(token, "const") || !Q_stricmp(token, "constant")) {
                token = COM_ParseExt(text, 0);
                if (!token[0]) {
                    ri.Printf(PRINT_WARNING_LEVEL, "WARNING: no alphaGen constant specified in shader '%s'\n",
                              shader.p.name);
                } else {
                    float value = (float)atof(token);
                    uint32_t alpha = (uint32_t)FloatToInt((double)value * 255.0);
                    if (alpha > 255) {
                        ri.Printf(PRINT_WARNING_LEVEL,
                                  "WARNING: alphaGen constant %d out of [0..1] range in shader '%s'\n", (int)alpha,
                                  shader.p.name);
                    } else {
                        stage->alphaGen = 15;
                        stage->constantColor[3] = (uint8_t)alpha;
                    }
                }
            } else if (!Q_stricmp(token, "skyAlpha")) {
                stage->alphaGen = 19;
            } else if (!Q_stricmp(token, "oneMinusSkyAlpha")) {
                stage->alphaGen = 20;
            } else {
                ri.Printf(PRINT_WARNING_LEVEL, "WARNING: unknown alphaGen parameter '%s' in shader '%s'\n", token,
                          shader.p.name);
            }
        } else if (!Q_stricmp(token, "texgen") || !Q_stricmp(token, "tcGen")) {
            token = COM_ParseExt(text, 0);
            if (!token[0]) {
                ri.Printf(PRINT_WARNING_LEVEL, "WARNING: missing texgen parm in shader '%s'\n", shader.p.name);
                continue;
            }
            if (!Q_stricmp(token, "environment")) {
                shader.p.needsNormal = 1;
                stage->bundle[bundleIndex].tcGen = 4;
            } else if (!Q_stricmp(token, "lightmap")) {
                stage->bundle[bundleIndex].tcGen = 2;
            } else if (!Q_stricmp(token, "texture") || !Q_stricmp(token, "base")) {
                stage->bundle[bundleIndex].tcGen = 3;
            } else if (!Q_stricmp(token, "vector")) {
                /* the vectors always go to the first bundle, as in id Tech 3 */
                ParseVector(text, 3, stage->bundle[0].tcGenVectors[0]);
                ParseVector(text, 3, stage->bundle[0].tcGenVectors[1]);
                stage->bundle[bundleIndex].tcGen = 6;
            } else {
                ri.Printf(PRINT_WARNING_LEVEL, "WARNING: unknown texgen parm in shader '%s'\n", shader.p.name);
            }
        } else if (!Q_stricmp(token, "tcMod")) {
            char buffer[1024];
            buffer[0] = 0;
            memset(buffer + 1, 0, sizeof(buffer) - 1);
            for (token = COM_ParseExt(text, 0); token[0]; token = COM_ParseExt(text, 0)) {
                strcat(buffer, token);
                strcat(buffer, " ");
            }
            ParseTexMod(bundleIndex, stage, buffer);
        } else if (!Q_stricmp(token, "depthwrite") || !Q_stricmp(token, "depthmask")) {
            depthMaskBits = 0x100;
            depthMaskExplicit = 1;
        } else if (!Q_stricmp(token, "noDepthTest")) {
            depthTestBits = 0x400;
        } else if (!Q_stricmp(token, "nextBundle")) {
            if (!qglActiveTextureARB) {
                ri.Printf(PRINT_WARNING_LEVEL, "WARNING: nextBundle on a card without multitexturing in shader '%s'\n",
                          shader.p.name);
                return 0;
            }
            bundleIndex++;
            stage->multitextureEnv = (stage->multitextureEnv & ~2) | 1;
            if (bundleIndex + 1 > 2) {
                ri.Printf(PRINT_WARNING_LEVEL, "WARNING: too many nextBundle commands in shader '%s'\n",
                          shader.p.name);
                return 0;
            }
        } else if (!Q_stricmp(token, "frameFromEntity")) {
            stage->bundle[bundleIndex].entityFrameAnimation = 1;
        } else {
            ri.Printf(PRINT_WARNING_LEVEL, "WARNING: unknown parameter '%s' in shader '%s'\n", token, shader.p.name);
            return 0;
        }
    }

    /* the default rgbGen: identity for lightmaps and unusual source blends,
     * identityLighting otherwise */
    if (stage->rgbGen == 0) {
        if (bundleIndex <= 0 && stage->bundle[0].isLightmap)
            stage->rgbGen = 1;
        else if (blendSrcBits == 0 || blendSrcBits == 2 || blendSrcBits == 5)
            stage->rgbGen = 2;
        else
            stage->rgbGen = 1;
    }

    /* GL_ONE GL_ZERO is no blend */
    if (blendSrcBits == 2 && blendDstBits == 0x10) {
        blendSrcBits = 0;
        blendDstBits = 0;
        depthMaskBits = 0x100;
    }

    /* Alice: no depth test, no depth write */
    if (depthTestBits == 0x400) depthMaskBits = 0;

    /* id Tech 3's "identity alpha with identity or lighting colour skips the
     * alpha" compares Alice's alphaGen 1 and sets 1, so it changes nothing */
    if (stage->alphaGen == 1 && (stage->rgbGen == 1 || stage->rgbGen == 10)) stage->alphaGen = 1;

    stage->stateBits = depthTestBits | depthFuncBits | atestBits | blendDstBits | blendSrcBits | depthMaskBits;
    return 1;
}

/* ---- deforms, sky, sort -------------------------------------------------- */

/* the deform divisor: 1 / value, or 100 with a warning for 0 */
static float DeformSpread(const char *token)
{
    if (atof(token) == 0.0) {
        ri.Printf(PRINT_WARNING_LEVEL, "WARNING: illegal div value of 0 in deformVertexes command for shader '%s'\n",
                  shader.p.name);
        return 100.0f;
    }
    return (float)(1.0 / atof(token));
}

/* Alice deforms: wave 1, normal 2, bulge 3, move 4, projectionShadow 5,
 * autosprite 6, autosprite2 7, text0-7 8-15, wavenormal 16. The count is
 * raised before the type is read. */
static void ParseDeform(char **text)
{
    char *token = COM_ParseExt(text, 0);
    deformStage_t *ds;

    if (!token[0]) {
        ri.Printf(PRINT_WARNING_LEVEL, "WARNING: missing deform parm in shader '%s'\n", shader.p.name);
        return;
    }
    if (NUM_DEFORMS == MAX_SHADER_DEFORMS) {
        ri.Printf(PRINT_WARNING_LEVEL, "WARNING: MAX_SHADER_DEFORMS in '%s'\n", shader.p.name);
        return;
    }
    ds = &DEFORMS[NUM_DEFORMS];
    NUM_DEFORMS++;

    if (!Q_stricmp(token, "projectionShadow")) {
        ds->deformation = 5;
    } else if (!Q_stricmp(token, "autosprite")) {
        ds->deformation = 6;
    } else if (!Q_stricmp(token, "autosprite2")) {
        ds->deformation = 7;
    } else if (!Q_stricmpn(token, "text", 4)) {
        int n = token[4] - '0';
        if (n < 0 || n > 7) n = 0;
        ds->deformation = 8 + n;
        shader.p.needsNormal = 1;
    } else if (!Q_stricmp(token, "bulge")) {
        if (!ParseFloats(text, 3, &ds->bulgeWidth)) {
            ri.Printf(PRINT_WARNING_LEVEL, "WARNING: missing deformVertexes bulge parm in shader '%s'\n",
                      shader.p.name);
            return;
        }
        ds->deformation = 3;
        shader.p.needsNormal = 1;
    } else if (!Q_stricmp(token, "wave")) {
        token = COM_ParseExt(text, 0);
        if (!token[0]) {
            ri.Printf(PRINT_WARNING_LEVEL, "WARNING: missing deformVertexes parm in shader '%s'\n", shader.p.name);
            return;
        }
        ds->deformationSpread = DeformSpread(token);
        ParseWaveForm(text, &ds->deformationWave);
        ds->deformation = 1;
        shader.p.needsNormal = 1;
    } else if (!Q_stricmp(token, "normal")) {
        token = COM_ParseExt(text, 0);
        if (!token[0]) {
            ri.Printf(PRINT_WARNING_LEVEL, "WARNING: missing deformVertexes parm in shader '%s'\n", shader.p.name);
            return;
        }
        ds->deformationWave.amplitude = (float)atof(token);
        token = COM_ParseExt(text, 0);
        if (!token[0]) {
            ri.Printf(PRINT_WARNING_LEVEL, "WARNING: missing deformVertexes parm in shader '%s'\n", shader.p.name);
            return;
        }
        ds->deformationWave.frequency = (float)atof(token);
        ds->deformation = 2;
        shader.p.needsNormal = 1;
    } else if (!Q_stricmp(token, "wavenormal")) {
        token = COM_ParseExt(text, 0);
        if (!token[0]) {
            ri.Printf(PRINT_WARNING_LEVEL, "WARNING: missing deformVertexes parm in shader '%s'\n", shader.p.name);
            return;
        }
        ds->deformationSpread = DeformSpread(token);
        ParseVector(text, 3, ds->moveVector);
        ParseWaveForm(text, &ds->deformationWave);
        ds->deformation = 16;
        shader.p.needsNormal = 1;
    } else if (!Q_stricmp(token, "move")) {
        ParseVector(text, 3, ds->moveVector);
        ParseWaveForm(text, &ds->deformationWave);
        ds->deformation = 4;
    } else {
        ri.Printf(PRINT_WARNING_LEVEL, "WARNING: unknown deformVertexes subtype '%s' found in shader '%s'\n", token,
                  shader.p.name);
    }
}

static const char *const skySuffixes[6] = { "rt", "bk", "lf", "ft", "up", "dn" };

/* the six images of a sky box; tr.defaultImage stands in for missing ones */
static void LoadSkyBox(const char *base, image_t **images)
{
    int i;
    for (i = 0; i < 6; i++) {
        char pathname[64];
        void *image;
        Com_sprintf(pathname, sizeof(pathname), "%s_%s.tga", base, skySuffixes[i]);
        image = R_FindImageFile(pathname, 1, 1, shader_force32bit, 0x2900 /* GL_CLAMP */);
        images[i] = image ? image : tr.defaultImage;
    }
}

/* skyParms <outerbox> <cloudheight> <innerbox>; "-" skips a box */
static void ParseSkyParms(char **text)
{
    char *token = COM_ParseExt(text, 0);
    if (!token[0]) {
        ri.Printf(PRINT_WARNING_LEVEL, "WARNING: 'skyParms' missing parameter in shader '%s'\n", shader.p.name);
        return;
    }
    if (strcmp(token, "-")) LoadSkyBox(token, shader.p.outerbox);

    token = COM_ParseExt(text, 0);
    if (!token[0]) {
        ri.Printf(PRINT_WARNING_LEVEL, "WARNING: 'skyParms' missing parameter in shader '%s'\n", shader.p.name);
        return;
    }
    shader.p.cloudHeight = (float)atof(token);
    if (shader.p.cloudHeight == 0.0f) shader.p.cloudHeight = 512.0f;
    R_InitSkyTexCoords(shader.p.cloudHeight);

    token = COM_ParseExt(text, 0);
    if (!token[0]) {
        ri.Printf(PRINT_WARNING_LEVEL, "WARNING: 'skyParms' missing parameter in shader '%s'\n", shader.p.name);
        return;
    }
    if (strcmp(token, "-")) LoadSkyBox(token, (image_t **)(void *)((unsigned char *)&shader + 0x84));
    shader.p.isSky = 1;
}

/* Alice sort values: each one above id Tech 3's */
void __cdecl ParseSort(char **text)
{
    char *token = COM_ParseExt(text, 0);
    if (!token[0]) {
        ri.Printf(PRINT_WARNING_LEVEL, "WARNING: missing sort parameter in shader '%s'\n", shader.p.name);
        return;
    }
    if (!Q_stricmp(token, "portal")) shader.p.sort = 1.0f;
    else if (!Q_stricmp(token, "sky")) shader.p.sort = 3.0f;
    else if (!Q_stricmp(token, "opaque")) shader.p.sort = 4.0f;
    else if (!Q_stricmp(token, "decal")) shader.p.sort = 5.0f;
    else if (!Q_stricmp(token, "seeThrough")) shader.p.sort = 6.0f;
    else if (!Q_stricmp(token, "banner")) shader.p.sort = 7.0f;
    else if (!Q_stricmp(token, "additive")) shader.p.sort = 11.0f;
    else if (!Q_stricmp(token, "nearest")) shader.p.sort = 17.0f;
    else if (!Q_stricmp(token, "underwater")) shader.p.sort = 9.0f;
    else shader.p.sort = (float)atof(token);
}

/* ---- the shader body ----------------------------------------------------- */

/* q3map_sun r g b intensity degrees elevation */
static void ParseSun(char **text)
{
    float scale, a, b;
    double cosB;
    tr.sunLight[0] = (float)atof(COM_ParseExt(text, 0));
    tr.sunLight[1] = (float)atof(COM_ParseExt(text, 0));
    tr.sunLight[2] = (float)atof(COM_ParseExt(text, 0));
    VectorNormalize(tr.sunLight);
    scale = (float)atof(COM_ParseExt(text, 0));
    tr.sunLight[0] = tr.sunLight[0] * scale;
    tr.sunLight[1] = tr.sunLight[1] * scale;
    tr.sunLight[2] = scale * tr.sunLight[2];
    a = (float)atof(COM_ParseExt(text, 0));
    a = (float)((double)a / 180.0 * 3.1415926535897931);
    b = (float)atof(COM_ParseExt(text, 0));
    b = (float)((double)b / 180.0 * 3.1415926535897931);
    cosB = cos(b);
    tr.sunDirection[0] = (float)(cos(a) * cosB);
    tr.sunDirection[1] = (float)(sin(a) * cosB);
    tr.sunDirection[2] = (float)sin(b);
}

/* if mtex / no_mtex / shaderlod <n> / 0 / 1 */
static int IfPasses(char **text)
{
    char *token = COM_ParseExt(text, 0);
    if (!Q_stricmp(token, "mtex")) return qglActiveTextureARB != NULL;
    if (!Q_stricmp(token, "no_mtex")) return qglActiveTextureARB == NULL;
    if (!Q_stricmp(token, "shaderlod")) {
        double lod = atof(COM_ParseExt(text, 1));
        return r_shaderlod->value > lod;
    }
    if (!Q_stricmp(token, "0")) return 0;
    if (!Q_stricmp(token, "1")) return 1;
    ri.Printf(PRINT_WARNING_LEVEL, "WARNING: invalid if argument '%s' in shader '%s', not passing.\n", token,
              shader.p.name);
    return 0;
}

/* skips to the matching endif */
static void SkipIfBlock(char **text)
{
    int nest = 1;
    SkipRestOfLine(text);
    do {
        char *token = COM_ParseExt(text, 1);
        if (!token[0]) {
            ri.Printf(PRINT_WARNING_LEVEL, "WARNING: no matching endif in shader '%s'\n", shader.p.name);
            return;
        }
        if (!Q_stricmp(token, "if")) {
            nest++;
            SkipRestOfLine(text);
        } else if (!Q_stricmp(token, "endif")) {
            nest--;
        } else {
            SkipRestOfLine(text);
        }
    } while (nest);
}

static int ParseShader(char **text)
{
    char *token;
    int s = 0;
    int ifDepth = 0;

    token = COM_ParseExt(text, 1);
    if (token[0] != '{') {
        ri.Printf(PRINT_WARNING_LEVEL, "WARNING: expecting '{', found '%s' instead in shader '%s'\n", token,
                  shader.p.name);
        return 0;
    }

    for (;;) {
        token = COM_ParseExt(text, 1);
        if (!token[0]) {
            ri.Printf(PRINT_WARNING_LEVEL, "WARNING: no concluding '}' in shader %s\n", shader.p.name);
            return 0;
        }
        if (token[0] == '}') break;

        if (token[0] == '{') {
            shaderStage_t *stage;
            /* Deliberate fix: id Tech 3's limit; the original has none and a
             * ninth stage writes past unfoggedStages. */
            if (s >= MAX_SHADER_STAGES) {
                ri.Printf(PRINT_WARNING_LEVEL, "WARNING: too many stages in shader %s\n", shader.p.name);
                return 0;
            }
            stage = &unfoggedStages[s];
            if (!ParseStage(stage, text)) return 0;
            stage->active = 1;
            if (s > 0) {
                if (!(uint8_t)stage->stateBits)
                    ri.Printf(PRINT_WARNING_LEVEL, "WARNING: shader '%s' has opaque maps defined after stage 0!!!\n",
                              shader.p.name);
                if (stage->stateBits & 0x100)
                    ri.Printf(PRINT_WARNING_LEVEL, "WARNING: shader '%s' has depthmask enabled after stage 0!!!\n",
                              shader.p.name);
            }
            s++;
        } else if (!Q_stricmpn(token, "qer", 3)) {
            SkipRestOfLine(text);
        } else if (!Q_stricmp(token, "surfaceParm") || !Q_stricmp(token, "surfaceLight")
                   || !Q_stricmp(token, "surfaceColor") || !Q_stricmp(token, "surfaceAngle")
                   || !Q_stricmp(token, "surfaceDensity")) {
            if (!Q_stricmp(token, "surfaceParm"))
                ParseSurfaceParm(COM_ParseExt(text, 0), (uint32_t *)&shader.p.surfaceFlags,
                                 (uint32_t *)&shader.p.contentFlags);
            else
                SkipRestOfLine(text);
        } else if (!Q_stricmp(token, "q3map_sun")) {
            ParseSun(text);
        } else if (!Q_stricmpn(token, "q3map", 5)) {
            SkipRestOfLine(text);
        } else if (!Q_stricmp(token, "deformVertexes")) {
            ParseDeform(text);
        } else if (!Q_stricmp(token, "tesssize")) {
            SkipRestOfLine(text);
        } else if (!Q_stricmp(token, "subdivisions")) {
            token = COM_ParseExt(text, 0);
            if (!token[0])
                ri.Printf(PRINT_WARNING_LEVEL, "WARNING: missing subdivisions parms in shader '%s'\n", shader.p.name);
            else
                shader.p.subdivisions = (float)atof(token);
        } else if (!Q_stricmp(token, "nomipmaps")) {
            shader_noMipMaps = 1;
        } else if (!Q_stricmp(token, "nopicmip")) {
            shader_noPicMip = 1;
        } else if (!Q_stricmp(token, "force32bit")) {
            shader_force32bit = 1;
        } else if (!Q_stricmp(token, "polygonOffset")) {
            shader.p.polygonOffset = 1;
        } else if (!Q_stricmp(token, "entityMergable")) {
            shader.p.entityMergable = 1;
        } else if (!Q_stricmp(token, "fogParms")) {
            if (!ParseVector(text, 3, shader.p.fogParms)) return 0;
            token = COM_ParseExt(text, 0);
            if (!token[0]) {
                ri.Printf(PRINT_WARNING_LEVEL,
                          "WARNING: missing depth for opaque parm for 'fogParms' keyword in shader '%s'\n",
                          shader.p.name);
                continue;
            }
            shader.p.fogParms[3] = (float)atof(token);
            SkipRestOfLine(text);
        } else if (!Q_stricmp(token, "foggen")) {
            ParseWaveForm(text, (waveForm_t *)(void *)((unsigned char *)&shader + 0xdc));
        } else if (!Q_stricmp(token, "portal")) {
            shader.p.sort = 1.0f;
        } else if (!Q_stricmp(token, "skyparms")) {
            ParseSkyParms(text);
        } else if (!Q_stricmp(token, "portalsky")) {
            shader.p.isPortalSky = 1;
            shader.p.sort = 2.0f;
        } else if (!Q_stricmp(token, "light")) {
            COM_ParseExt(text, 0);
        } else if (!Q_stricmp(token, "spritegen")) {
            token = COM_ParseExt(text, 0);
            if (!token[0]) {
                ri.Printf(PRINT_WARNING_LEVEL, "WARNING: missing spritegen parm in shader '%s'\n", shader.p.name);
                continue;
            }
            if (!Q_stricmp(token, "parallel")) shader.p.spriteType = 0;
            else if (!Q_stricmp(token, "parallel_oriented")) shader.p.spriteType = 1;
            else if (!Q_stricmp(token, "parallel_upright")) shader.p.spriteType = 3;
            else if (!Q_stricmp(token, "oriented")) shader.p.spriteType = 2;
            shader.p.spriteScale = 1.0f;
        } else if (!Q_stricmp(token, "spritescale")) {
            token = COM_ParseExt(text, 0);
            if (!token[0])
                ri.Printf(PRINT_WARNING_LEVEL, "WARNING: missing spritescale parm in shader '%s'\n", shader.p.name);
            else
                shader.p.spriteScale = (float)atof(token);
        } else if (!Q_stricmp(token, "cull")) {
            token = COM_ParseExt(text, 0);
            if (!token[0]) {
                ri.Printf(PRINT_WARNING_LEVEL, "WARNING: missing cull parms in shader '%s'\n", shader.p.name);
            } else if (!Q_stricmp(token, "none") || !Q_stricmp(token, "twosided") || !Q_stricmp(token, "disable")) {
                shader.p.cullType = CT_TWO_SIDED;
            } else if (!Q_stricmp(token, "back") || !Q_stricmp(token, "backside") || !Q_stricmp(token, "backsided")) {
                shader.p.cullType = CT_BACK_SIDED;
            } else {
                ri.Printf(PRINT_WARNING_LEVEL, "WARNING: invalid cull parm '%s' in shader '%s'\n", token,
                          shader.p.name);
            }
        } else if (!Q_stricmp(token, "fogonly")) {
            /* a blended white stage, copied to the fogged list */
            unfoggedStages[0].bundle[0].image[0] = tr.whiteImage;
            unfoggedStages[0].active = 1;
            unfoggedStages[0].stateBits = 0x65;
            memcpy(&foggedStages[0], &unfoggedStages[0], sizeof(shaderStage_t));
            fogOnly = 1;
        } else if (!Q_stricmp(token, "sort")) {
            ParseSort(text);
        } else if (!Q_stricmp(token, "if")) {
            if (IfPasses(text))
                ifDepth++;
            else
                SkipIfBlock(text);
        } else if (!Q_stricmp(token, "endif")) {
            ifDepth--;
            if (ifDepth < 0)
                ri.Printf(PRINT_WARNING_LEVEL, "WARNING: unmatched endif in shader '%s'\n", shader.p.name);
        } else {
            ri.Printf(PRINT_WARNING_LEVEL, "WARNING: unknown general shader parameter '%s' in '%s'\n", token,
                      shader.p.name);
            return 0;
        }
    }

    /* a shader without stages is kept for skies, fogonly, and the content and
     * surface flags 0x40 and 0x80 */
    if (s == 0 && !shader.p.isSky && !fogOnly && !(shader.p.contentFlags & 0x40) && !(shader.p.surfaceFlags & 0x80))
        return 0;
    *(int32_t *)(void *)((unsigned char *)&shader + 0x54) = 1; /* explicitlyDefined */
    if (s && fogOnly)
        ri.Printf(PRINT_WARNING_LEVEL, "WARNING: shader '%s' is marked as fogonly in addition to having regular stages\n",
                  shader.p.name);
    return 1;
}

/* ---- FinishShader's helpers ---------------------------------------------- */

static void ComputeStageIteratorFunc(void)
{
    const shaderStage_t *stage = &unfoggedStages[0];
    shader.p.optimalStageIteratorFunc = RB_StageIteratorGeneric;
    if (shader.p.isSky) {
        shader.p.optimalStageIteratorFunc = RB_StageIteratorSky;
        return;
    }
    if (r_ignoreFastPath->integer) return;
    if (shader.p.numUnfoggedPasses != 1) return;
    if (stage->rgbGen == 10) {
        if (stage->alphaGen == 0 && stage->bundle[0].tcGen == 3 && !shader.p.polygonOffset
            && !stage->multitextureEnv && !NUM_DEFORMS)
            shader.p.optimalStageIteratorFunc = RB_StageIteratorVertexLitTextureUnfogged;
    } else if (stage->rgbGen == 1) {
        if (stage->alphaGen == 0 && stage->bundle[0].tcGen == 3 && stage->bundle[1].tcGen == 2
            && !shader.p.polygonOffset && !NUM_DEFORMS && stage->multitextureEnv)
            shader.p.optimalStageIteratorFunc = RB_StageIteratorLightmappedMultitextureUnfogged;
    }
}

/* Alice's multitexture blends, matched against the second stage's blend:
 * {blend bits, multitexture mode} */
static const int32_t mtexBlends[4][2] = { { 0x13, 1 }, { 0x31, 1 }, { 0x22, 2 }, { 0, 0 } };

/* CollapseMultitexture (Alice): merges each stage with the next where it
 * can, through the whole list (id Tech 3 stops after one). The constant
 * colours are combined: mode 1 multiplies, mode 2 adds, held at 1.
 * Deliberate fixes: the original turns a sum below 1 into 1 (an inverted
 * clamp) and writes component j to stage i + j, past the stage array for
 * i >= 5; the merged stage now gets all four components (no shipped Alice
 * shader collapses stages with constant colours). */
static void CollapseMultitexture(int *numStages)
{
    int i;
    for (i = 0; i < *numStages - 1; i++) {
        shaderStage_t *a = &unfoggedStages[i], *b = &unfoggedStages[i + 1];
        uint32_t abits, bbits;
        int j, mode, k;
        float colors[2][4];

        if (!a->active || !b->active) return;
        if (a->multitextureEnv) continue;
        if (glConfig.driverType == 2
            && ((image_t *)(a->bundle[0].image[0]))->TMU
                   == ((image_t *)(b->bundle[0].image[0]))->TMU)
            continue;

        abits = a->stateBits & 0xff;
        bbits = b->stateBits & 0xff;
        if (abits == 0x12) abits = 0;
        if ((a->stateBits ^ b->stateBits) & 0xfffffe00) continue;
        if (abits != bbits && abits != 0) continue;
        for (j = 0; mtexBlends[j][0] && (int32_t)bbits != mtexBlends[j][0]; j++) {
        }
        if (!mtexBlends[j][0]) continue;
        mode = mtexBlends[j][1];
        if (mode == 2 && !glConfig.textureEnvAddAvailable) continue;

        if (a->rgbGen != b->rgbGen || a->alphaGen != b->alphaGen) continue;
        if ((a->rgbGen == 8 || a->rgbGen == 9) && memcmp(&a->rgbWave, &b->rgbWave, sizeof(waveForm_t))) continue;
        if (a->alphaGen == 7 && memcmp(&a->alphaWave, &b->alphaWave, sizeof(waveForm_t))) continue;

        a->multitextureEnv = (a->multitextureEnv & ~3) | mode;
        for (k = 0; k < 2; k++) {
            const shaderStage_t *source = k ? b : a;
            for (j = 0; j < 4; j++)
                colors[k][j] = (float)((double)(float)source->constantColor[j] * 0.0039215688593685627);
        }
        switch (a->multitextureEnv & 3) {
        case 1:
            for (j = 0; j < 4; j++) colors[0][j] = (float)((double)colors[0][j] * colors[1][j]);
            break;
        case 2:
            for (j = 0; j < 4; j++) {
                double sum = (double)colors[0][j] + colors[1][j];
                colors[0][j] = sum <= 1.0 ? (float)sum : 1.0f;
            }
            break;
        default:
            ri.Printf(PRINT_WARNING_LEVEL, "Unknown MT mode collapsing multitexture in '%s'\n", shader.p.name);
            break;
        }
        for (j = 0; j < 4; j++)
            a->constantColor[j] = (uint8_t)FloatToInt((double)colors[0][j] * 255.0);

        if (a->bundle[0].isLightmap) {
            a->bundle[1] = a->bundle[0];
            a->bundle[0] = b->bundle[0];
        } else {
            a->bundle[1] = b->bundle[0];
        }
        if (i + 2 < MAX_SHADER_STAGES)
            memmove(&unfoggedStages[i + 1], &unfoggedStages[i + 2],
                    (MAX_SHADER_STAGES - 2 - i) * sizeof(shaderStage_t));
        memset(&unfoggedStages[MAX_SHADER_STAGES - 1], 0, sizeof(shaderStage_t));
        (*numStages)--;
    }
}

#define SHADERS ((shaderFull_t **)(void *)tr.shaders)
#define SORTED_SHADERS ((shaderFull_t **)(void *)tr.sortedShaders)
#define NUM_SHADERS (tr.numShaders)

/* inserts the newest shader into tr.sortedShaders by its sort value */
static void SortNewShader(void)
{
    shaderFull_t *newShader = SHADERS[NUM_SHADERS - 1];
    float sort = newShader->p.sort;
    int i;
    for (i = NUM_SHADERS - 2; i >= 0; i--) {
        if (SORTED_SHADERS[i]->p.sort <= sort) break;
        SORTED_SHADERS[i + 1] = SORTED_SHADERS[i];
        SORTED_SHADERS[i + 1]->p.sortedIndex++;
    }
    newShader->p.sortedIndex = i + 1;
    SORTED_SHADERS[i + 1] = newShader;
}

/* ---- FinishShader -------------------------------------------------------- */

/* GeneratePermanentShader: the parsed shader and its three stage lists (and
 * their texture modifiers) copied to the hunk, added to the text record's
 * chain and to tr.shaders. A list ends at its first inactive stage. */
static void CopyStageList(shaderStage_t *source, int32_t *count, shaderStage_t **list)
{
    int i, b;
    for (i = 0; i < *count; i++) {
        shaderStage_t *stage;
        if (!source[i].active) {
            *count = i;
            return;
        }
        stage = (shaderStage_t *)ri.Hunk_Alloc(sizeof(shaderStage_t));
        list[i] = stage;
        *stage = source[i];
        for (b = 0; b < 2; b++) {
            int size = stage->bundle[b].numTexMods * (int)sizeof(texModInfo_t);
            if (size) {
                stage->bundle[b].texMods = ri.Hunk_Alloc(size);
                memcpy(((void *)(stage->bundle[b].texMods)),
                       ((void *)(source[i].bundle[b].texMods)), size);
            }
        }
    }
}

static shaderFull_t *GeneratePermanentShader(void)
{
    shaderText_t *text = ((shaderText_t *)(currentShader));
    shaderFull_t *newShader;

    if (NUM_SHADERS == 1024) {
        ri.Printf(PRINT_WARNING_LEVEL, "WARNING: GeneratePermanentShader - MAX_SHADERS hit\n");
        text->field_44 = (int32_t)tr.defaultShader;
        currentShader = 0;
        return ((shaderFull_t *)(tr.defaultShader));
    }

    newShader = (shaderFull_t *)ri.Hunk_Alloc(sizeof(shaderFull_t));
    *newShader = shader;
    newShader->field_210 = text->field_44;
    text->field_44 = (int32_t)newShader;
    SHADERS[NUM_SHADERS] = newShader;
    newShader->p.index = NUM_SHADERS;
    SORTED_SHADERS[NUM_SHADERS] = newShader;
    newShader->p.sortedIndex = NUM_SHADERS;
    NUM_SHADERS++;

    CopyStageList(unfoggedStages, &newShader->p.numUnfoggedPasses, newShader->p.unfoggedStages);
    CopyStageList(foggedStages, &newShader->p.numFoggedPasses, newShader->p.foggedStages);
    CopyStageList(alphaFoggedStages, &newShader->p.numGlobalFogPasses, newShader->p.globalFogStages);

    SortNewShader();
    currentShader = 0;
    return newShader;
}

/* VertexLightingCollapse: one stage. An opaque shader keeps the best image
 * (no lightmap, texture coordinates, no modifiers, identity colour) lit by
 * vertex; otherwise a lightmap first stage gives way to the second. */
static void VertexLightingCollapse(void)
{
    int i;
    if (shader.p.sort == 4.0f) {
        shaderStage_t *bestStage = &unfoggedStages[0];
        int bestImageRank = -999999;
        for (i = 0; i < MAX_SHADER_STAGES; i++) {
            shaderStage_t *stage = &unfoggedStages[i];
            int rank;
            if (!stage->active) break;
            rank = stage->bundle[0].isLightmap ? -100 : 0;
            if (stage->bundle[0].tcGen != 3) rank -= 5;
            if (stage->bundle[0].numTexMods) rank -= 5;
            if (stage->rgbGen != 1 && stage->rgbGen != 2) rank -= 3;
            if (rank > bestImageRank) {
                bestImageRank = rank;
                bestStage = stage;
            }
        }
        unfoggedStages[0].bundle[0] = bestStage->bundle[0];
        unfoggedStages[0].stateBits = (unfoggedStages[0].stateBits & ~0xffu) | 0x100;
        unfoggedStages[0].rgbGen = shader.p.lightmapIndex == -1 ? 10 : 5;
        unfoggedStages[0].alphaGen = 1;
    } else {
        if (unfoggedStages[0].bundle[0].isLightmap) unfoggedStages[0] = unfoggedStages[1];
        /* a one-minus-entity or a sawtooth pair becomes identity lighting */
        if (unfoggedStages[0].rgbGen == 4 || unfoggedStages[1].rgbGen == 4) {
            unfoggedStages[0].rgbGen = 2;
        } else if (unfoggedStages[0].rgbGen == 8 && unfoggedStages[1].rgbGen == 8) {
            if ((unfoggedStages[0].rgbWave.func == 4 && unfoggedStages[1].rgbWave.func == 5)
                || (unfoggedStages[0].rgbWave.func == 5 && unfoggedStages[1].rgbWave.func == 4))
                unfoggedStages[0].rgbGen = 2;
        }
    }
    for (i = 1; i < MAX_SHADER_STAGES; i++) {
        if (!unfoggedStages[i].active) break;
        memset(&unfoggedStages[i], 0, sizeof(shaderStage_t));
    }
}

/* Vertex-lighting stage collapse: returns the number of stages left (1). */
__declspec(noinline) int __cdecl VertexLightingCollapseStages(void)
{
    VertexLightingCollapse();
    return 1;
}

/* Parser state pointers */
shaderStage_t *const tr_shader_unfoggedStages = unfoggedStages;
void *const tr_shader_shader = &shader;

/* adjustColorsForFog by blend mode */
static void SetFogAdjust(shaderStage_t *stage, uint32_t stateBits)
{
    uint32_t src = stateBits & 0x0f, dst = stateBits & 0xf0;
    if (src == 2) {
        if (dst == 0x20) stage->adjustColorsForFog = 1;
        else if (dst == 0x60) stage->adjustColorsForFog = 2;
    } else if (src == 1) {
        if (dst == 0x40) stage->adjustColorsForFog = 1;
    } else if (src == 5) {
        if (dst == 0x60 || dst == 0x20) stage->adjustColorsForFog = 3;
    }
}

/* the combine bits on rgbGen 14 stages of a fog list */
static void MarkCombineStages(shaderStage_t *stages)
{
    int i;
    for (i = 0; i < MAX_SHADER_STAGES; i++)
        if (stages[i].rgbGen == 14) stages[i].stateBits |= stages[i].multitextureEnv ? 0x4000 : 0x2000;
}

static int CountActive(const shaderStage_t *stages)
{
    int i, n = 0;
    for (i = 0; i < MAX_SHADER_STAGES; i++)
        if (stages[i].active) n++;
    return n;
}

/* the first stage of a fog list does not count when it is an rgbGen 14
 * combine stage or a blended stage that adjusts for fog */
static int FirstStageDropped(const shaderStage_t *stage)
{
    if (stage->rgbGen == 14) return 1;
    return (uint8_t)stage->stateBits && stage->adjustColorsForFog;
}

static shaderFull_t *FinishShader(void)
{
    int stage, hasLightmapStage = 0, lightmapIndex;
    uint32_t fogFlags;

    if (!currentShader) currentShader = (int32_t)FindShaderText(shader.p.name);
    if (shader.p.defaultShader) {
        ((shaderText_t *)(currentShader))->field_44 = (int32_t)tr.defaultShader;
        currentShader = 0;
        return ((shaderFull_t *)(tr.defaultShader));
    }

    if (shader.p.isPortalSky) shader.p.sort = 2.0f;
    if (shader.p.isSky) shader.p.sort = 3.0f;
    if (shader.p.polygonOffset && shader.p.sort == 0.0f) shader.p.sort = 5.0f;
    if (fogOnly) {
        shader.p.sort = 8.0f;
        foggedStages[0] = unfoggedStages[0];
        unfoggedStages[0].active = 0;
    }

    shader.p.needsSphereLighting = 0;
    for (stage = 0; stage < MAX_SHADER_STAGES; stage++) {
        shaderStage_t *pStage = &unfoggedStages[stage];
        int b;
        if (!pStage->active) break;
        if (!pStage->bundle[0].image[0]) {
            ri.Printf(PRINT_WARNING_LEVEL, "Shader %s has a stage with no image\n", shader.p.name);
            pStage->active = 0;
            continue;
        }
        if (pStage->rgbGen == 10) shader.p.needsSphereLighting = 1;
        for (b = 0; b < 2; b++) {
            if (pStage->bundle[b].isLightmap) {
                if (!pStage->bundle[b].tcGen) pStage->bundle[b].tcGen = 2;
                hasLightmapStage = 1;
            } else if (!pStage->bundle[b].tcGen) {
                pStage->bundle[b].tcGen = 3;
            }
        }
        if (!(uint8_t)pStage->stateBits || !(uint8_t)unfoggedStages[0].stateBits) continue;
        if (!fogOnly) SetFogAdjust(pStage, pStage->stateBits);
        /* a blended stage without a sort: Alice's seeThrough (6) with a depth
         * write, otherwise 10 */
        if (shader.p.sort == 0.0f) shader.p.sort = (pStage->stateBits & 0x100) ? 6.0f : 10.0f;
    }
    if (shader.p.sort == 0.0f) shader.p.sort = 4.0f;

    if (stage > 1) {
        if (r_vertexLight->integer || glConfig.hardwareType == 4) {
            stage = VertexLightingCollapseStages();
            hasLightmapStage = 0;
            /* the original count is 1, which CollapseMultitexture leaves */
            if (qglActiveTextureARB) CollapseMultitexture(&stage);
        } else if (qglActiveTextureARB) {
            CollapseMultitexture(&stage);
        }
    }

    lightmapIndex = shader.p.lightmapIndex;
    if (lightmapIndex >= 0 && !hasLightmapStage) {
        ri.Printf(PRINT_WARNING_LEVEL, "WARNING: shader '%s' has lightmap but no lightmap stage!\n", shader.p.name);
        lightmapIndex = -1;
        shader.p.lightmapIndex = -1;
    }

    /* a single identity stage without blending (or with GL_ONE-GL_ONE-like
     * bits) becomes the combine stage (rgbGen 14, alphaGen 17) in the fog
     * lists */
    if (qglTextureEnvCombineExists && unfoggedStages[0].active && !unfoggedStages[1].active
        && unfoggedStages[0].rgbGen == 1 && unfoggedStages[0].alphaGen == 0) {
        uint32_t blend = unfoggedStages[0].stateBits & 0xff;
        if (!blend || (blend & 0x12) == 0x12) {
            unfoggedStages[0].rgbGen = 14;
            unfoggedStages[0].alphaGen = 17;
        }
    }
    /* the original repeats the lightmap check with the value read before it;
     * it cannot fire */
    if (lightmapIndex >= 0 && !hasLightmapStage) {
        ri.Printf(PRINT_WARNING_LEVEL, "WARNING: shader '%s' has lightmap but no lightmap stage!\n", shader.p.name);
        shader.p.lightmapIndex = -1;
    }

    if (!fogOnly) {
        memcpy(foggedStages, unfoggedStages, sizeof(foggedStages));
        memcpy(alphaFoggedStages, unfoggedStages, sizeof(alphaFoggedStages));
    }

    /* the fog passes after the last stage, keeping its depth bits */
    if (stage < MAX_SHADER_STAGES) {
        uint32_t depthBits = stage > 0 ? unfoggedStages[stage - 1].stateBits & 0xd00 : 0;
        shaderStage_t *fog = &foggedStages[stage], *globalFog = &alphaFoggedStages[stage];
        if (!fog->isFogPass) {
            fog->active = 1;
            fog->rgbGen = 11;
            fog->alphaGen = 0;
            fog->stateBits = depthBits | 0x65;
            fog->bundle[0].image[0] = tr.fogImage;
            fog->isFogPass = 1;
            fog->bundle[0].tcGen = 5;
        }
        if (!globalFog->isFogPass) {
            globalFog->active = 1;
            globalFog->rgbGen = 16;
            globalFog->alphaGen = 18;
            globalFog->stateBits = depthBits | 0x65;
            globalFog->isFogPass = 1;
            globalFog->bundle[0].image[0] = tr.whiteImage;
            globalFog->bundle[0].tcGen = 1;
        }
    } else {
        ri.Error(ERR_DROP_LEVEL, "WARNING: overflowed shader stages in shader '%s'\n", shader.p.name);
    }

    /* the unfogged list keeps neither the combine generators nor the fog
     * adjustment */
    for (stage = 0; stage < MAX_SHADER_STAGES; stage++) {
        shaderStage_t *pStage = &unfoggedStages[stage];
        pStage->adjustColorsForFog = 0;
        if (pStage->rgbGen == 14) pStage->rgbGen = 1;
        if (pStage->alphaGen == 17) pStage->alphaGen = 0;
    }

    shader.p.numFoggedPasses = CountActive(foggedStages);
    shader.p.numUnfoggedPasses = CountActive(unfoggedStages);
    shader.p.numGlobalFogPasses = CountActive(alphaFoggedStages);
    MarkCombineStages(foggedStages);
    MarkCombineStages(alphaFoggedStages);
    if (!fogOnly) {
        if (FirstStageDropped(&foggedStages[0])) shader.p.numFoggedPasses--;
        if (FirstStageDropped(&alphaFoggedStages[0])) shader.p.numGlobalFogPasses--;
    }

    fogFlags = 0;
    for (stage = 0; stage < MAX_SHADER_STAGES; stage++) {
        if (alphaFoggedStages[stage].active) {
            alphaFoggedStages[stage].fogAlphaVariant = 1;
            fogFlags |= 4;
        }
        if (shader.p.numUnfoggedPasses == shader.p.numFoggedPasses && foggedStages[stage].active) {
            foggedStages[stage].fogAlphaVariant = 1;
            fogFlags |= 2;
        }
    }
    shader.p.fogDensityFlags = (int32_t)fogFlags;

    ComputeStageIteratorFunc();
    shader.p.useGLFog = r_toggle->integer != 0;
    if (shader.p.numUnfoggedPasses == 1 && unfoggedStages[0].rgbGen == 10 && unfoggedStages[0].alphaGen == 0)
        shader.p.useGLFog = 1;
    return GeneratePermanentShader();
}

/* ---- registration ---------------------------------------------------------- */

/* the images a stage uses are marked for this registration (not lightmaps,
 * permanent images or "*" images) */
void __cdecl R_CacheShaderStage(shaderStage_t *stage)
{
    int b, i;
    for (b = 0; b < 2; b++) {
        textureBundle_t *bundle = &stage->bundle[b];
        int count;
        if (bundle->isLightmap || bundle->vertexLightmap) continue;
        count = bundle->numImageAnimations;
        if (count < 1) count = 1;
        for (i = 0; i < count; i++) {
            image_t *image = ((image_t *)(bundle->image[i]));
            if (image && image->registrationSequence != -1 && image->imgName[0] != '*')
                image->registrationSequence = r_sequencenumber;
        }
    }
}

static void CacheStageList(int count, shaderStage_t *const *list)
{
    int i;
    for (i = 0; i < count; i++) {
        shaderStage_t *stage = ((shaderStage_t *)(list[i]));
        if (stage->active) R_CacheShaderStage(stage);
    }
}

void __cdecl R_CacheShader(shader_t *sh)
{
    CacheStageList(sh->numUnfoggedPasses, sh->unfoggedStages);
    CacheStageList(sh->numFoggedPasses, sh->foggedStages);
    CacheStageList(sh->numGlobalFogPasses, sh->globalFogStages);
}

/* the parser state for a new shader */
static void ClearParserState(const char *strippedName, int lightmapIndex)
{
    int i;
    memset(&shader, 0, sizeof(shader));
    memset(foggedStages, 0, sizeof(foggedStages));
    memset(unfoggedStages, 0, sizeof(unfoggedStages));
    memset(alphaFoggedStages, 0, sizeof(alphaFoggedStages));
    memset(texMods, 0, sizeof(texMods));
    shader.p.spriteScale = 1.0f;
    shader_noPicMip = 0;
    shader_noMipMaps = 0;
    shader_force32bit = 0;
    fogOnly = 0;
    Q_strncpyz(shader.p.name, strippedName, sizeof(shader.p.name));
    shader.p.lightmapIndex = lightmapIndex;
    for (i = 0; i < MAX_SHADER_STAGES; i++) {
        unfoggedStages[i].bundle[1].texMods = texMods[1][i];
        unfoggedStages[i].bundle[0].texMods = texMods[0][i];
    }
    shader.p.needsNormal = 0;
    SHADER_I32(0xc0) = 1; /* needsST1 */
    SHADER_I32(0xc4) = 1; /* needsST2 */
    SHADER_I32(0xc8) = 1; /* needsColor */
}

/* The name without its extension, truncated to 63 characters. Deliberate
 * fix: the original strips into a 64-byte buffer without a bound. */
static void StripShaderName(const char *name, char *strippedName)
{
    char truncated[64];
    Q_strncpyz(truncated, name, sizeof(truncated));
    COM_StripExtension(truncated, strippedName);
}

/* R_FindShader (Alice): the shader for a name and lightmap index. A known
 * name reuses a variant with the same lightmap index (or the default
 * shader); otherwise its script is parsed, or an image shader is built:
 * -1 lit by the lighting grid, -2 white times the image, -3 vertex lit, -4
 * 2D, otherwise the lightmap times the image. */
shader_t *__cdecl R_FindShader(const char *name, int lightmapIndex, int mipRawImage, int allowPicmip, int repeat)
{
    char strippedName[64];
    char fileName[64];
    int hash;
    char *text;

    if (!name[0]) return tr.defaultShader;
    if (lightmapIndex >= 0 && lightmapIndex >= tr.numLightmaps) lightmapIndex = -3;

    StripShaderName(name, strippedName);
    hash = generateHashValue(strippedName);
    for (currentShader = (int32_t)hashTable[hash]; currentShader;
         currentShader = (int32_t)((shaderText_t *)(currentShader))->next) {
        if (!Q_stricmp(((shaderText_t *)(currentShader))->name, strippedName)) {
            shaderFull_t *sh;
            for (sh = ((shaderFull_t *)(((shaderText_t *)(currentShader))->field_44)); sh;
                 sh = ((shaderFull_t *)(sh->field_210))) {
                if (sh->p.lightmapIndex == lightmapIndex || (shader_t *)sh == tr.defaultShader) return &sh->p;
            }
            break;
        }
    }
    if (!currentShader) currentShader = (int32_t)AddShaderTextToHash(strippedName, hash);

    R_SyncRenderThread();
    ClearParserState(strippedName, lightmapIndex);

    text = (char *)((char *)(((shaderText_t *)(currentShader))->field_40));
    if (text) {
        if (r_printShaders->integer) ri.Printf(0, "*SHADER* %s\n", name);
        if (!ParseShader(&text)) shader.p.defaultShader = 1;
        if (shader.p.lightmapIndex == -3 && !(shader.p.surfaceFlags & 0x400)) unfoggedStages[0].rgbGen = 5;
    } else {
        void *image;
        Q_strncpyz(fileName, name, sizeof(fileName));
        COM_DefaultExtension(fileName, sizeof(fileName), ".tga");
        image = R_FindImageFile(fileName, mipRawImage, allowPicmip, 0, repeat ? GL_REPEAT_MODE : GL_CLAMP_MODE);
        if (!image) {
            ri.Printf(PRINT_WARNING_LEVEL, "Couldn't find image for shader %s\n", name);
            shader.p.defaultShader = 1;
        } else {
            int depthWrite = 1;
            if (shader.p.lightmapIndex == -1) {
                unfoggedStages[0].bundle[0].image[0] = image;
                unfoggedStages[0].rgbGen = 10;
            } else if (shader.p.lightmapIndex == -3) {
                unfoggedStages[0].bundle[0].image[0] = image;
                unfoggedStages[0].rgbGen = 5;
                unfoggedStages[0].alphaGen = 1;
            } else if (shader.p.lightmapIndex == -4) {
                unfoggedStages[0].bundle[0].image[0] = image;
                unfoggedStages[0].force32bit = 1;
                unfoggedStages[0].rgbGen = 15;
                unfoggedStages[0].alphaGen = 16;
                unfoggedStages[0].stateBits = 0x465;
                depthWrite = 0;
            } else {
                unfoggedStages[1].stateBits |= 0x13;
                unfoggedStages[1].bundle[0].image[0] = image;
                unfoggedStages[1].active = 1;
                unfoggedStages[1].rgbGen = 1;
                if (shader.p.lightmapIndex == -2) {
                    unfoggedStages[0].bundle[0].image[0] = tr.whiteImage;
                    unfoggedStages[0].rgbGen = 2;
                } else {
                    unfoggedStages[0].bundle[0].image[0] = tr.lightmaps[shader.p.lightmapIndex];
                    unfoggedStages[0].rgbGen = 1;
                    unfoggedStages[0].bundle[0].isLightmap = 1;
                }
            }
            if (depthWrite) unfoggedStages[0].stateBits = 0x100;
            unfoggedStages[0].active = 1;
        }
    }
    GLimp_Suspend();
    return &FinishShader()->p;
}

static int RegisterShader(const char *name, int mip)
{
    shader_t *sh;
    if (strlen(name) >= 64) {
        Com_Printf("Shader name exceeds MAX_QPATH\n");
        return 0;
    }
    sh = R_FindShader(name, -4, mip, mip, mip);
    if (sh->defaultShader) return 0;
    return sh->index;
}

int __cdecl RE_RegisterShader(const char *name) { return RegisterShader(name, 1); }

int __cdecl RE_RegisterShaderNoMip(const char *name) { return RegisterShader(name, 0); }

/* the text record of a name, or NULL; leaves currentShader at it */
static shaderText_t *FindRecord(const char *name, char *strippedName)
{
    StripShaderName(name, strippedName);
    for (currentShader = (int32_t)hashTable[generateHashValue(strippedName)]; currentShader;
         currentShader = (int32_t)((shaderText_t *)(currentShader))->next)
        if (!Q_stricmp(((shaderText_t *)(currentShader))->name, strippedName))
            return ((shaderText_t *)(currentShader));
    return NULL;
}

static int RegisterNoMipIndex(const char *name)
{
    shader_t *sh = R_FindShader(name, -4, 0, 0, 0);
    return sh->defaultShader ? 0 : sh->index;
}

/* RE_RefreshShaderNoMip (Alice): reloads the first image of a registered
 * shader. Deliberate fix (both refresh functions): R_SetupShaders keeps the
 * text records but forgets their shaders, and the original dereferences the
 * missing shader (or a shader without stages); such a name is registered
 * again instead, and a shader without stages is left alone. */
int __cdecl RE_RefreshShaderNoMip(const char *name)
{
    char strippedName[64];
    shaderText_t *record;
    shaderFull_t *sh;
    image_t *image;

    if (!name || !name[0]) return 0;
    record = FindRecord(name, strippedName);
    if (!record || !record->field_44) return RegisterNoMipIndex(name);
    sh = ((shaderFull_t *)(record->field_44));
    currentShader = 0;
    if (!sh->p.unfoggedStages[0]) return sh->p.index;
    image = ((image_t *)(((shaderStage_t *)(sh->p.unfoggedStages[0]))
                                              ->bundle[0].image[0]));
    if (image)
        ((shaderStage_t *)(sh->p.unfoggedStages[0]))->bundle[0].image[0] =
            R_RefreshImageFile(image->imgName, image->mipmap, image->allowPicmip, image->force32bit,
                                       image->wrapClampMode);
    return sh->p.index;
}

/* RE_RefreshStaticShaderNoMip (Alice): puts a new image (imageName) into a
 * registered shader, releasing the old one by its reference count (+0x78,
 * never for title_bg.tga) */
int __cdecl RE_RefreshStaticShaderNoMip(const char *name, const char *imageName)
{
    char strippedName[64];
    char fileName[64];
    shaderText_t *record;
    shaderFull_t *sh;
    shaderStage_t *stage;
    image_t *image, *newImage;

    if (!name || !name[0]) return 0;
    record = FindRecord(name, strippedName);
    if (!record || !record->field_44) return RegisterNoMipIndex(name);
    sh = ((shaderFull_t *)(record->field_44));
    currentShader = 0;
    stage = ((shaderStage_t *)(sh->p.unfoggedStages[0]));
    if (!stage) return sh->p.index;
    image = ((image_t *)(stage->bundle[0].image[0]));
    /* Deliberate fix: the original builds the file name only when there is
     * an old image and otherwise loads an uninitialized name */
    Q_strncpyz(fileName, imageName, sizeof(fileName));
    COM_DefaultExtension(fileName, sizeof(fileName), ".tga");
    if (image) {
        if (!Q_stricmp(image->imgName, fileName)) return sh->p.index;
        if (image != tr.whiteImage) {
            image->unknown_78--;
            if (!strcmp(image->imgName, "title_bg.tga")) image->unknown_78++;
            if (image->unknown_78 <= 0) R_FreeImage(image);
        }
    }
    stage->bundle[0].image[0] = 0;
    newImage = (image_t *)R_FindImageFile(fileName, 0, 0, 0, GL_CLAMP_MODE);
    if (newImage) newImage->unknown_78 += 1;
    stage->bundle[0].image[0] = newImage;
    if (!newImage) {
        ri.Printf(PRINT_WARNING_LEVEL, "Couldn't find image for shader %s\n", imageName);
        sh->p.defaultShader = 1;
        return sh->p.index;
    }
    sh->p.defaultShader = 0;
    return sh->p.index;
}

shader_t *__cdecl R_GetShaderByHandle(int hShader)
{
    if (hShader < 0 || hShader >= NUM_SHADERS) {
        ri.Printf(PRINT_WARNING_LEVEL, "R_GetShaderByHandle: out of range hShader '%d'\n", hShader);
        return tr.defaultShader;
    }
    return &SHADERS[hShader]->p;
}

/* shaderlist [sorted]. Deliberate fix: the multitexture scan stops at
 * the end of the stage list; the original runs until a NULL pointer, which
 * with eight stages reads numFoggedPasses as one. */
void __cdecl R_ShaderList_f(void)
{
    int i, count = 0;
    ri.Printf(0, "-----------------------\n");
    for (i = 0; i < NUM_SHADERS; i++) {
        shaderFull_t *sh = ri.Cmd_Argc() > 1 ? SORTED_SHADERS[i] : SHADERS[i];
        shaderStage_t *const *list = sh->p.unfoggedStages;
        int mtAdd = 0, mtMul = 0;
        void (*iterator)(void);

        ri.Printf(0, "%i ", sh->p.numUnfoggedPasses);
        ri.Printf(0, sh->p.lightmapIndex >= 0 ? "L " : "  ");
        if (list[0]) {
            for (; list < sh->p.unfoggedStages + MAX_SHADER_STAGES && *list; list++) {
                const shaderStage_t *stage = ((const shaderStage_t *)(*list));
                if (!stage->active) break;
                if (stage->multitextureEnv & 2) mtAdd = 1;
                if (stage->multitextureEnv & 1) mtMul = 1;
            }
        }
        if (mtAdd || mtMul)
            ri.Printf(0, "MT(%s%s) ", mtAdd ? "+" : " ", mtMul ? "*" : " ");
        else
            ri.Printf(0, "       ");
        ri.Printf(0, *(int32_t *)(void *)((unsigned char *)sh + 0x54) ? "E " : "  ");
        iterator = sh->p.optimalStageIteratorFunc;
        if (iterator == RB_StageIteratorGeneric) ri.Printf(0, "gen ");
        else if (iterator == RB_StageIteratorSky) ri.Printf(0, "sky ");
        else if (iterator == RB_StageIteratorLightmappedMultitextureUnfogged) ri.Printf(0, "lmmt");
        else if (iterator == RB_StageIteratorVertexLitTextureUnfogged) ri.Printf(0, "vlt ");
        else ri.Printf(0, "    ");
        ri.Printf(0, sh->p.defaultShader ? ": %s (DEFAULTED)\n" : ": %s\n", sh->p.name);
        count++;
    }
    ri.Printf(0, "%i total shaders\n", count);
    ri.Printf(0, "------------------\n");
}

/* ---- startup ------------------------------------------------------------- */

/* all scripts/*.shader files, concatenated in reverse order with a newline
 * before each */
static void ScanAndLoadShaderFiles(void)
{
    char **shaderFiles;
    char *buffers[1024];
    char filename[64];
    int numShaders, sum = 0, i;
    char *p;

    shaderFiles = ri.FS_ListFiles("scripts", ".shader", &numShaders);
    if (!shaderFiles || !numShaders) {
        ri.Printf(PRINT_WARNING_LEVEL, "WARNING: no shader files found\n");
        return;
    }
    if (numShaders > 1024) numShaders = 1024;

    for (i = 0; i < numShaders; i++) {
        Com_sprintf(filename, sizeof(filename), "scripts/%s", shaderFiles[i]);
        ri.Printf(2, "...loading '%s'\n", filename);
        sum += ri.FS_ReadFile(filename, (void **)&buffers[i]);
        if (!buffers[i]) ri.Error(ERR_DROP_LEVEL, "Couldn't load %s", filename);
    }

    /* each file is checked for unbalanced braces */
    for (i = 0; i < numShaders; i++) {
        p = buffers[i];
        if (!*p) continue;
        for (;;) {
            char *start = p;
            char *token = COM_ParseExt(&p, 1);
            if (!token[0]) break;
            if (token[0] == '}') {
                ri.Error(ERR_DROP_LEVEL, "Extra } in %s\n", shaderFiles[i]);
            } else if (token[0] == '{') {
                p = start;
                if (!SkipBracedSection(&p)) ri.Error(ERR_DROP_LEVEL, "Missing } in %s\n", shaderFiles[i]);
            }
            /* Deliberate fix: with a missing '}' the original reads through
             * the NULL pointer SkipBracedSection leaves */
            if (!p || !*p) break;
        }
    }

    s_shaderText = (char *)ri.Malloc(sum + numShaders * 2);
    s_shaderText[0] = 0;
    for (i = numShaders - 1; i >= 0; i--) {
        strcat(s_shaderText, "\n");
        strcat(s_shaderText, buffers[i]);
        ri.FS_FreeFile(buffers[i]);
    }
    ri.FS_FreeFileList(shaderFiles);
}

/* a text record for every shader name in the scripts; currentShader is left
 * at the last one */
static void FindShadersInShaderText(void)
{
    char *p = s_shaderText;
    char *token, *start = p;
    if (!p) return;
    token = COM_ParseExt(&p, 1);
    while (token[0]) {
        if (token[0] == '{') {
            p = start;
            SkipBracedSection(&p);
        } else {
            shaderText_t *text = AllocShaderText(token);
            currentShader = (int32_t)text;
            text->field_40 = (int32_t)p;
        }
        start = p;
        token = COM_ParseExt(&p, 1);
    }
}

static void CreateInternalShaders(void)
{
    int i;
    NUM_SHADERS = 0;
    memset(&shader, 0, sizeof(shader));
    memset(foggedStages, 0, sizeof(foggedStages));
    memset(unfoggedStages, 0, sizeof(unfoggedStages));
    fogOnly = 0;

    Q_strncpyz(shader.p.name, "<default>", sizeof(shader.p.name));
    shader.p.lightmapIndex = -1;
    unfoggedStages[0].bundle[0].image[0] = tr.defaultImage;
    unfoggedStages[0].active = 1;
    unfoggedStages[0].stateBits = 0x100;
    currentShader = (int32_t)FindShaderText(shader.p.name);
    tr.defaultShader = (shader_t *)FinishShader();

    /* Alice: twenty constant white 2D shaders */
    for (i = 0; i < 20; i++) {
        sprintf(shader.p.name, "<static%d>", i);
        shader.p.lightmapIndex = -4;
        unfoggedStages[0].bundle[0].image[0] = tr.whiteImage;
        unfoggedStages[0].active = 1;
        unfoggedStages[0].rgbGen = 12;
        memset(unfoggedStages[0].constantColor, 0xff, 4);
        unfoggedStages[0].alphaGen = 15;
        *(uint8_t *)&unfoggedStages[0].unknown_2e8 = 127;
        unfoggedStages[0].stateBits = 0x165;
        currentShader = (int32_t)FindShaderText(shader.p.name);
        FinishShader();
    }

    Q_strncpyz(shader.p.name, "<white>", sizeof(shader.p.name));
    shader.p.lightmapIndex = -1;
    unfoggedStages[0].bundle[0].image[0] = tr.whiteImage;
    unfoggedStages[0].active = 1;
    unfoggedStages[0].stateBits = 0x100;
    currentShader = (int32_t)FindShaderText(shader.p.name);
    FinishShader();

    Q_strncpyz(shader.p.name, "<stencil shadow>", sizeof(shader.p.name));
    /* Sort right after SS_OPAQUE (4.0) so stencil shadow volumes and
     * RB_ShadowFinish run before translucent surfaces (water, glass, etc.). */
    shader.p.sort = 4.5f;
    shader.p.lightmapIndex = -1;
    currentShader = (int32_t)FindShaderText(shader.p.name);
    tr.shadowShader = (shader_t *)FinishShader();
}

void __cdecl R_ShutdownShaders(void)
{
    int i;
    if (s_shaderText) ri.Free(s_shaderText);
    s_shaderText = NULL;
    for (i = 0; i < SHADER_HASH_SIZE; i++) {
        shaderText_t *text = hashTable[i];
        while (text) {
            shaderText_t *next = text->next;
            ri.Free(text);
            text = next;
        }
        hashTable[i] = NULL;
    }
}

/* Alice: every shader named in scripts/static_shaders.txt */
void __cdecl InitStaticShaders(void)
{
    char *buffer, *p, *token;
    char name[64];
    if (ri.FS_ReadFile("scripts/static_shaders.txt", (void **)&buffer) == -1) {
        ri.Printf(PRINT_WARNING_LEVEL, "Couldn't find static shaders file: scripts/static_shaders.txt\n");
        return;
    }
    p = buffer;
    for (token = COM_ParseExt(&p, 1); token[0]; token = COM_ParseExt(&p, 1)) {
        strncpy(name, token, sizeof(name));
        if (!R_FindShader(name, -1, 1, 1, 1))
            ri.Printf(PRINT_WARNING_LEVEL, "InitStaticShaders: Couldn't find shader: %s\n", name);
    }
    ri.FS_FreeFile(buffer);
}

/* forgets the registered shaders of every text record and builds the
 * built-in ones */
void __cdecl R_SetupShaders(void)
{
    int i;
    ri.Printf(0, "Setting up Shaders\n");
    currentShader = 0;
    for (i = 0; i < SHADER_HASH_SIZE; i++) {
        shaderText_t *text;
        for (text = hashTable[i]; text; text = text->next) text->field_44 = 0;
    }
    CreateInternalShaders();
    InitStaticShaders();
    tr.projectionShadowShader = (shader_t *)R_FindShader("projectionShadow", -1, 1, 1, 1);
    tr.flareShader = (shader_t *)R_FindShader("flare", -1, 1, 1, 1);
}

void __cdecl R_StartupShaders(void)
{
    ri.Printf(0, "Initializing Shaders\n");
    currentShader = 0;
    s_shaderText = NULL;
    memset(hashTable, 0, sizeof(hashTable));
    ScanAndLoadShaderFiles();
    FindShadersInShaderText();
    R_SetupShaders();
}
