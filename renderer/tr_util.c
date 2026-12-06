/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

/* tr_util.c: the immediate-mode vertex stream (RB_StreamBegin ... RB_StreamEnd,
 * RB_Vertex*, RB_Color*, * RB_Texcoord*), RE_GetShaderWidth/Height and
 * R_DrawDebugNumber. Built with /arch:IA32. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "tr_local.h"



/* volatile: addTriangle reads them through the x87, which quiets sNaNs */
static volatile unsigned char cntColor[4];
static volatile float cntSt[2];

/* ---- vertex stream ---------------------------------------------------- */

static __declspec(noinline) void addTriangle(void)
{
    int vertex = tess.numVertices;
    volatile float *texcoord = tess.texcoords[vertex];
    unsigned char *color = tess.vertexColors[vertex];
    /* Force a floating-point conversion, matching x87's quieting of sNaNs. */
    volatile double coordinate = cntSt[0];
    texcoord[0] = (float)coordinate;
    coordinate = cntSt[1];
    texcoord[1] = (float)coordinate;
    color[0] = cntColor[0];
    color[1] = cntColor[1];
    color[2] = cntColor[2];
    color[3] = cntColor[3];
    tess.numVertices = vertex + 1;
    tess.hasVertexColors = 1;
}

void __cdecl RB_StreamBegin(void *shader, int fog_number)
{
    RB_BeginSurface(shader, fog_number);
}

/* the vertices as a triangle strip */
void __cdecl RB_StreamEnd(void)
{
    int32_t *indices = tess.indices;
    int32_t *num_indices = &tess.numIndices;
    int32_t *num_vertices = &tess.numVertices;
    int i;

    if (*num_vertices >= 3) {
        indices[0] = 0;
        indices[1] = 1;
        indices[2] = 2;
        for (i = 0; i < *num_vertices - 2; ++i) {
            int odd = i & 1;
            indices[i * 3] = i + odd;
            indices[i * 3 + 1] = i - odd + 1;
            indices[i * 3 + 2] = i + 2;
            *num_indices += 3;
        }
    }
    RB_EndSurface();
}

static void store_vertex(float x, float y, float z)
{
    int vertex = tess.numVertices;
    float *position = tess.positions[vertex];
    position[0] = x;
    position[1] = y;
    position[2] = z;
    addTriangle();
}

void __cdecl RB_Vertex3fv(const float *v)
{
    int vertex = tess.numVertices;
    memcpy(tess.positions[vertex], v, 3 * sizeof(float));
    addTriangle();
}

void __cdecl RB_Vertex3f(float x, float y, float z)
{
    store_vertex(x, y, z);
}

void __cdecl RB_Vertex2f(float x, float y)
{
    store_vertex(x, y, 0.0f);
}

void __cdecl RB_StreamBeginDrawSurf(void)
{
    backEnd.streamFirstVertex = tess.numVertices;
}

/* this draw surface's vertices as a triangle strip; fewer than three are
 * dropped */
void __cdecl RB_StreamEndDrawSurf(void)
{
    int first = backEnd.streamFirstVertex;
    int vertex_count = tess.numVertices - first;
    int32_t *index_count = &tess.numIndices;
    int32_t *indices = tess.indices + *index_count;
    int i;

    if (vertex_count < 3) {
        tess.numVertices = first;
        return;
    }

    for (i = 0; i < vertex_count - 2; ++i) {
        int odd = i & 1;
        indices[0] = first + i + odd;
        indices[1] = first + i - odd + 1;
        indices[2] = first + i + 2;
        indices += 3;
        *index_count += 3;
    }
}

/* ---- current colour and texture coordinate ------------------------------ */

static unsigned char scaled_color(float value, int scale)
{
    return (unsigned char)(int32_t)((double)value * (double)scale);
}

void __cdecl RB_Color4f(float red, float green, float blue, float alpha)
{
    int identityLightByte = tr.identityLightByte;
    cntColor[0] = scaled_color(red, identityLightByte);
    cntColor[1] = scaled_color(green, identityLightByte);
    cntColor[2] = scaled_color(blue, identityLightByte);
    cntColor[3] = scaled_color(alpha, 255);
}

void __cdecl RB_Color3f(float red, float green, float blue)
{
    RB_Color4f(red, green, blue, 1.0f);
}

void __cdecl RB_Color3fv(const float *color)
{
    RB_Color3f(color[0], color[1], color[2]);
}

void __cdecl RB_Color4bv(const unsigned char *color)
{
    cntColor[0] = color[0];
    cntColor[1] = color[1];
    cntColor[2] = color[2];
    cntColor[3] = color[3];
}

void __cdecl RB_Texcoord2f(float s, float t)
{
    cntSt[0] = s;
    cntSt[1] = t;
}

void __cdecl RB_Texcoord2fv(const float *st)
{
    RB_Texcoord2f(st[0], st[1]);
}

/* ---- shader dimensions -------------------------------------------------- */

/* The image of the shader's first stage (stages[0]->bundle[0].image[0]). */
static const image_t *get_shader_image(int handle)
{
    const shader_t *shader;
    const shaderStagePrefix_t *stage;

    if (handle == 0) {
        shader = ((const shader_t *)(tr.defaultShader));
    } else {
        shader = (const shader_t *)R_GetShaderByHandle(handle);
    }
    stage = ((const shaderStagePrefix_t *)(shader->unfoggedStages[0]));
    return ((const image_t *)(stage->bundle0Image));
}

int __cdecl RE_GetShaderWidth(int handle)
{
    return get_shader_image(handle)->uploadWidth;
}

int __cdecl RE_GetShaderHeight(int handle)
{
    return get_shader_image(handle)->uploadHeight;
}

/* ---- R_DrawDebugNumber -------------------------------------------------- */

/* Line indices for '0'..'9', '.' and '-' (up to eight, 0 ends a glyph) and
 * the lines themselves as (right, up) offsets of their two ends. */
static const int Numbers[12][8] = {
    { 1, 3, 4, 5, 6, 7, 0, 0 }, { 4, 5, 0, 0, 0, 0, 0, 0 }, { 1, 4, 2, 7, 3, 0, 0, 0 },
    { 1, 4, 2, 5, 3, 0, 0, 0 }, { 6, 4, 2, 5, 0, 0, 0, 0 }, { 1, 6, 2, 5, 3, 0, 0, 0 },
    { 1, 6, 2, 5, 7, 3, 0, 0 }, { 1, 8, 0, 0, 0, 0, 0, 0 }, { 1, 2, 3, 4, 5, 6, 7, 0 },
    { 1, 6, 4, 2, 5, 3, 0, 0 }, { 9, 10, 11, 12, 0, 0, 0, 0 }, { 2, 0, 0, 0, 0, 0, 0, 0 },
};
static const float Lines[13][4] = {
    { 0, 0, 0, 0 },        { -4, 8, 4, 8 },     { -4, 4, 4, 4 },     { -4, 0, 4, 0 },   { 4, 8, 4, 4 },
    { 4, 4, 4, 0 },        { -4, 8, -4, 4 },    { -4, 4, -4, 0 },    { 4, 8, -4, 0 },   { -1, 2, 1, 2 },
    { 1, 2, 1, 0 },        { -1, 0, 1, 0 },     { -1, 0, -1, 2 },
};

/* The number in line segments facing the viewer: digits 10 units apart,
 * centred on org, scaled by scale. Each end point is rounded to float after
 * the right term and again after the up term. The text is drawn character by
 * character; a character other than a digit, '.' or '-' indexes Numbers out
 * of range, as in the original. */
void __cdecl R_DrawDebugNumber(const float *org, float number, float scale, float r, float g, float b,
                               int precision)
{
    float up[3], right[3], start[3], pos1[3], pos2[3];
    char format[20];
    const char *text;
    int i, j, k, l, num, length;

    up[0] = tr.view.known.axis[2][0];
    up[1] = tr.view.known.axis[2][1];
    up[2] = tr.view.known.axis[2][2];
    right[0] = (float)(tr.view.known.axis[1][0] * -1.0);
    right[1] = (float)(tr.view.known.axis[1][1] * -1.0);
    right[2] = (float)(tr.view.known.axis[1][2] * -1.0);

    VectorNormalize(up);
    VectorNormalize(right);

    for (k = 0; k < 3; k++) {
        up[k] *= scale;
        right[k] *= scale;
    }

    if (precision > 0) {
        sprintf(format, "%%.%df", precision);
        text = va(format, (double)number);
    } else {
        text = va("%d", (int)number);
    }
    length = (int)strlen(text);

    for (k = 0; k < 3; k++) {
        start[k] = (float)((double)(5 - 5 * length) * right[k] + org[k]);
    }

    for (i = 0; i < length; i++) {
        if (text[i] == '.') {
            num = 10;
        } else if (text[i] == '-') {
            num = 11;
        } else {
            num = text[i] - '0';
        }

        for (j = 0; j < 8; j++) {
            l = Numbers[num][j];
            if (!l) {
                break;
            }
            for (k = 0; k < 3; k++) {
                pos1[k] = (float)((double)Lines[l][0] * right[k] + start[k]);
                pos1[k] = (float)((double)Lines[l][1] * up[k] + pos1[k]);
            }
            for (k = 0; k < 3; k++) {
                pos2[k] = (float)((double)Lines[l][2] * right[k] + start[k]);
                pos2[k] = (float)((double)Lines[l][3] * up[k] + pos2[k]);
            }
            R_DebugLine(pos1, pos2, r, g, b, 1.0f);
        }

        for (k = 0; k < 3; k++) {
            start[k] = (float)(10.0 * right[k] + start[k]);
        }
    }
}
