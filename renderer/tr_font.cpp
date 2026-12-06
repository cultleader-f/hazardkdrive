/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

#include <stdint.h>
#include <stddef.h>
#include "tr_public.h"
#include "tr_local.h"

/* The font object was C++ in the original. R_LoadFontShader keeps C++
 * linkage (?R_LoadFontShader@@YAXPAUfontheader_t@@@Z); everything else the
 * engine calls is extern "C". */

/* CGEN_GLOBAL_COLOR / AGEN_GLOBAL_ALPHA: font text takes the global colour. */

void __cdecl R_LoadFontShader(fontheader_t *font)
{
    int savedSequence = r_sequencenumber;
    const shader_t *shader;
    char path[64];
    int i;
    r_sequencenumber = -1;
    Com_sprintf(path, sizeof(path), "gfx/fonts/%s", font->name);
    shader = (const shader_t *)R_FindShader(path, -1, 0, 0, 0);
    font->shader = (void *)shader;
    r_sequencenumber = savedSequence;
    if (!shader) ri.Error(1, "Could not load font shader for %s\n", path);
    shader = (const shader_t *)font->shader;
    for (i = 0; i < shader->numUnfoggedPasses; ++i) {
        shaderStagePrefix_t *stage = ((shaderStagePrefix_t *)(shader->unfoggedStages[i]));
        if (stage && stage->active) {
            stage->rgbGen = CGEN_GLOBAL_COLOR;
            stage->alphaGen = AGEN_GLOBAL_ALPHA;
        }
    }
    font->trhandle = r_sequencenumber;
}

extern "C" {

volatile float s_fontHeightScale = 1.0f;
volatile float s_fontGeneralScale = 1.0f;
volatile float s_fontZ = 0.0f;

void __cdecl R_SetFontHeightScale(float scale)
{
    s_fontHeightScale = scale;
}

void __cdecl R_SetFontScale(float scale)
{
    s_fontGeneralScale = scale;
}

void __cdecl R_SetFontZ(float z)
{
    s_fontZ = z;
}

float __cdecl R_GetFontHeight(const fontheader_t *font)
{
    if (font == 0) {
        return 0.0f;
    }
    return s_fontHeightScale * s_fontGeneralScale *
           font->height;
}

float __cdecl R_GetFontStringWidth(const fontheader_t *font,
                                           const unsigned char *text)
{
    volatile float width = 0.0f;
    const unsigned char *p;

    if (font == 0) {
        return 0.0f;
    }

    for (p = text; *p != 0; ++p) {
        unsigned char ch = *p;
        int32_t glyph;

        if (ch == '\t') {
            /* A tab is three spaces wide. */
            glyph = font->indirection[' '];
            if (glyph != -1) {
                width = width + font->locations[glyph].size[0] * 3.0f;
            }
        } else {
            glyph = font->indirection[ch];
            if (glyph != -1) {
                width = width + font->locations[glyph].size[0];
            }
        }
    }

    return (float)((double)s_fontGeneralScale * 256.0 * (double)width);
}

} /* extern "C" */
