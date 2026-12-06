/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

/* tr_draw.c: 2D drawing (Draw_SetColor, Draw_StretchPic,
 * Draw_TilePic, Draw_TilePicOffset, RE_StretchRaw, RE_StretchRawBlend,
 * AddBox, DrawBox, DrawLineLoop, Set2DWindow, RE_Scissor, SetFull2DWindow)
 * and the initial loading screen (DrawInitialLoadingScreen). */
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include "tr_local.h"

__declspec(dllimport) void __stdcall Sleep(unsigned long ms);

/* Alice GLS_* combinations (see GL_State) */

#include "tr_draw_images.h"

float r_colorWhite[4] = { 1.0f, 1.0f, 1.0f, 1.0f };

static image_t *ShaderImage(void *shader)
{
    const shader_t *s = (const shader_t *)shader;
    const shaderStagePrefix_t *stage =
        (const shaderStagePrefix_t *)(uintptr_t)s->unfoggedStages[0];
    return (image_t *)(uintptr_t)stage->bundle0Image;
}

static void *DrawShader(int hShader)
{
    if (hShader)
        return R_GetShaderByHandle(hShader);
    return (void *)(uintptr_t)tr.defaultShader;
}

static void Color2D(void)
{
    RB_Color4f((float)backEnd.color2D[0], (float)backEnd.color2D[1], (float)backEnd.color2D[2],
               (float)backEnd.color2D[3]);
}

void __cdecl Draw_SetColor(const float *rgba)
{
    float identityLight;

    if (!rgba)
        rgba = r_colorWhite;

    identityLight = (float)tr.identityLightByte;
    backEnd.color2D[0] = (unsigned char)(int)((double)identityLight * rgba[0]);
    backEnd.color2D[1] = (unsigned char)(int)((double)identityLight * rgba[1]);
    backEnd.color2D[2] = (unsigned char)(int)((double)identityLight * rgba[2]);
    backEnd.color2D[3] = (unsigned char)(int)(rgba[3] * 255.0);
    qglColor4ubv(backEnd.color2D);
}

__declspec(noinline) void __cdecl Draw_StretchPic(float x, float y, float w, float h, float s1, float t1, float s2,
                                                  float t2, int hShader)
{
    void *shader;
    float xw, yh;

    if (!tr.registered)
        return;

    R_SyncRenderThread();
    shader = DrawShader(hShader);
    if (w <= 0) {
        w = (float)ShaderImage(shader)->width;
        h = (float)ShaderImage(shader)->height;
    }

    /* draw the pic */
    Color2D();
    RB_BeginSurface(shader, 0);

    RB_Texcoord2f(s1, t1);
    RB_Vertex3f(x, y, 0);

    xw = x + w;
    RB_Texcoord2f(s2, t1);
    RB_Vertex3f(xw, y, 0);

    yh = y + h;
    RB_Texcoord2f(s1, t2);
    RB_Vertex3f(x, yh, 0);

    RB_Texcoord2f(s2, t2);
    RB_Vertex3f(xw, yh, 0);

    RB_StreamEnd();
    GLimp_Suspend();
}

void __cdecl Draw_TilePic(float x, float y, float w, float h, int hShader)
{
    void *shader;
    float picw, pich, s0, t0, s1, t1;
    double xw, yh;

    if (!tr.registered)
        return;

    R_SyncRenderThread();
    shader = DrawShader(hShader);
    if (w <= 0) {
        w = (float)ShaderImage(shader)->width;
        h = (float)ShaderImage(shader)->height;
    }
    picw = (float)ShaderImage(shader)->uploadWidth;
    pich = (float)ShaderImage(shader)->uploadHeight;

    /* draw the pic */
    Color2D();
    RB_StreamBegin(shader, 0);

    t0 = y / pich;
    s0 = x / picw;
    RB_Texcoord2f(s0, t0);
    RB_Vertex2f(x, y);

    xw = (double)x + w;
    s1 = (float)(xw / picw);
    RB_Texcoord2f(s1, t0);
    RB_Vertex2f((float)xw, y);

    yh = (double)y + h;
    t1 = (float)(yh / pich);
    RB_Texcoord2f(s0, t1);
    RB_Vertex2f(x, (float)yh);

    RB_Texcoord2f(s1, t1);
    RB_Vertex2f((float)xw, (float)yh);

    RB_StreamEnd();
    GLimp_Suspend();
}

void __cdecl Draw_TilePicOffset(float x, float y, float w, float h, int hShader, int offsetX, int offsetY)
{
    void *shader;
    float picw, pich, s0, t0, s1, t1;
    double xo, yo;

    if (!tr.registered)
        return;

    R_SyncRenderThread();
    shader = DrawShader(hShader);
    if (w <= 0) {
        w = (float)ShaderImage(shader)->width;
        h = (float)ShaderImage(shader)->height;
    }
    picw = (float)ShaderImage(shader)->uploadWidth;
    pich = (float)ShaderImage(shader)->uploadHeight;

    /* draw the pic */
    Color2D();
    RB_StreamBegin(shader, 0);

    t0 = y / pich;
    s0 = x / picw;
    RB_Texcoord2f(s0, t0);
    yo = (double)offsetY + y;
    xo = (double)offsetX + x;
    RB_Vertex2f((float)xo, (float)yo);

    s1 = (float)(((double)x + w) / picw);
    RB_Texcoord2f(s1, t0);
    RB_Vertex2f((float)(w + xo), (float)yo);

    t1 = (float)(((double)y + h) / pich);
    RB_Texcoord2f(s0, t1);
    RB_Vertex2f((float)xo, (float)(h + yo));

    RB_Texcoord2f(s1, t1);
    RB_Vertex2f((float)(w + xo), (float)(h + yo));

    RB_StreamEnd();
    GLimp_Suspend();
}

/* RE_StretchRaw and RE_StretchRawBlend: Alice's id Tech 3 1.1x-style
 * version (power-of-two check, upload into tr.scratchImage, an immediate
 * quad with half-texel coordinates computed in double). */
static void StretchRaw(int x, int y, int w, int h, int cols, int rows, const void *data)
{
    int i, j;

    if (!tr.registered)
        return;

    R_SyncRenderThread();

    /* make sure rows and cols are powers of 2 */
    for (i = 0; (1 << i) < cols; i++) {
    }
    for (j = 0; (1 << j) < rows; j++) {
    }
    if ((1 << i) != cols || (1 << j) != rows)
        ri.Error(ERR_DROP, "Draw_StretchRaw: size not a power of 2: %i by %i", cols, rows);

    GL_Bind((void *)(uintptr_t)tr.scratchImage);
    {
        image_t *scratch = (image_t *)(uintptr_t)tr.scratchImage;
        scratch->uploadWidth = cols;
        scratch->width = cols;
        scratch->uploadHeight = rows;
        scratch->height = rows;
    }
    qglTexImage2D(GL_TEXTURE_2D, 0, 3, cols, rows, 0, GL_RGBA, GL_UNSIGNED_BYTE, data);
    qglTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, 9729.0f);   /* GL_LINEAR */
    qglTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, 9729.0f);

    qglBegin(GL_QUADS);
    qglTexCoord2f((float)(0.5 / cols), (float)(0.5 / rows));
    qglVertex2f((float)x, (float)y);
    qglTexCoord2f((float)((cols - 0.5) / cols), (float)(0.5 / rows));
    qglVertex2f((float)(x + w), (float)y);
    qglTexCoord2f((float)((cols - 0.5) / cols), (float)((rows - 0.5) / rows));
    qglVertex2f((float)(x + w), (float)(y + h));
    qglTexCoord2f((float)(0.5 / cols), (float)((rows - 0.5) / rows));
    qglVertex2f((float)x, (float)(y + h));
    qglEnd();
    GLimp_Suspend();
}

__declspec(noinline) void __cdecl RE_StretchRaw(int x, int y, int w, int h, int cols, int rows, const void *data)
{
    StretchRaw(x, y, w, h, cols, rows, data);
}

/* alpha is accepted but not used, as in the original */
void __cdecl RE_StretchRawBlend(int x, int y, int w, int h, int cols, int rows, int alpha, const void *data)
{
    (void)alpha;
    StretchRaw(x, y, w, h, cols, rows, data);
}

void __cdecl AddBox(float x, float y, float w, float h)
{
    float xw, yh;

    if (!tr.registered)
        return;

    R_SyncRenderThread();
    qglColor4ubv(backEnd.color2D);
    qglDisable(GL_TEXTURE_2D);
    GL_State(GLS_ADD_NODEPTH);

    qglBegin(GL_QUADS);
    qglVertex2f(x, y);
    xw = x + w;
    qglVertex2f(xw, y);
    yh = y + h;
    qglVertex2f(xw, yh);
    qglVertex2f(x, yh);
    qglEnd();

    qglEnable(GL_TEXTURE_2D);
    GLimp_Suspend();
}

void __cdecl DrawBox(float x, float y, float w, float h)
{
    float xw, yh;

    if (!tr.registered)
        return;

    R_SyncRenderThread();
    qglColor4ubv(backEnd.color2D);
    qglDisable(GL_TEXTURE_2D);
    GL_State(GLS_BLEND_NODEPTH);

    qglBegin(GL_QUADS);
    qglVertex2f(x, y);
    xw = x + w;
    qglVertex2f(xw, y);
    yh = y + h;
    qglVertex2f(xw, yh);
    qglVertex2f(x, yh);
    qglEnd();

    qglEnable(GL_TEXTURE_2D);
    GLimp_Suspend();
}

/* Alice draws the loop with qglVertex2i, truncating the points */
void __cdecl DrawLineLoop(const float (*points)[2], int count, int stipple_factor, int stipple_mask)
{
    int i;

    if (!tr.registered)
        return;

    R_SyncRenderThread();
    qglDisable(GL_TEXTURE_2D);

    if (stipple_factor) {
        qglEnable(GL_LINE_STIPPLE);
        qglLineStipple(stipple_factor, (unsigned short)stipple_mask);
    }

    qglBegin(GL_LINE_LOOP);
    for (i = 0; i < count; i++)
        qglVertex2i((int)points[i][0], (int)points[i][1]);
    qglEnd();

    qglEnable(GL_TEXTURE_2D);
    if (stipple_factor)
        qglDisable(GL_LINE_STIPPLE);
    GLimp_Suspend();
}

void __cdecl Set2DWindow(int x, int y, int w, int h, float left, float right, float bottom, float top, float n,
                         float f)
{
    if (!tr.registered)
        return;

    R_SyncRenderThread();
    qglViewport(x, y, w, h);
    qglScissor(x, y, w, h);
    qglMatrixMode(GL_PROJECTION);
    qglLoadIdentity();
    qglOrtho(left, right, bottom, top, n, f);
    qglMatrixMode(GL_MODELVIEW);
    qglLoadIdentity();
    GL_State(GLS_BLEND_NODEPTH);
    qglEnable(GL_BLEND);
    qglDisable(GL_CULL_FACE);
    qglDisable(GL_CLIP_PLANE0);

    if (!backEnd.projection2D)
        backEnd.projection2D = 1;
    GLimp_Suspend();
}

void __cdecl RE_Scissor(int x, int y, int width, int height)
{
    if (!tr.registered)
        return;

    R_SyncRenderThread();
    qglEnable(GL_SCISSOR_TEST);
    qglScissor(x, y, width, height);
    GLimp_Suspend();
}

void __cdecl SetFull2DWindow(void)
{
    Set2DWindow(0, 0, glConfig.vidWidth, glConfig.vidHeight, 0, (float)glConfig.vidWidth, (float)glConfig.vidHeight,
                0, -1, 1);
}

/* ---- the initial loading screen ------------------------------------------ */

static unsigned char *imageBuffer;          /* the 128x128 logo, decoded */
static unsigned char *loadingImageBuffer;   /* the "loading" text, decoded */
static float loadingW, loadingH;
static float fadeValue;
static int prevTime = -1;
static int isIncreasing = 1;

/* GIMP's run-length format: a byte n < 128 is followed by n literal RGBA
 * pixels; n >= 128 by one pixel repeated n - 128 times (0 repeats wrap, as
 * in the original). */
static void DecodeRle(unsigned char *dst, size_t size, const unsigned char *src)
{
    unsigned char *end = dst + size;

    while (dst < end) {
        unsigned int length = *src++;
        if (length & 128) {
            length -= 128;
            do {
                memcpy(dst, src, 4);
                dst += 4;
            } while (--length);
            src += 4;
        } else {
            length *= 4;
            memcpy(dst, src, length);
            dst += length;
            src += length;
        }
    }
}

/* Draws the logo and the "loading" text, fading between 0 and 255, for
 * frames frames (16 ms apart). The first frame after a reset starts the fade
 * at initialFade; release frees the decoded images and resets the fade. */
void __cdecl DrawInitialLoadingScreen(int frames, int release, int initialFade)
{
    int i;

    if (!imageBuffer) {
        imageBuffer = (unsigned char *)malloc(0x10000);
        DecodeRle(imageBuffer, 0x10000, GIMP_IMAGE_rle_pixel_data);
    }
    if (!loadingImageBuffer) {
        const unsigned char *text;
        loadingW = 256.0f;
        loadingH = 32.0f;
        switch (g_eLanguage) {
        case 1: text = DE_LOADING_rle_pixel_data; break;
        case 2: text = FR_LOADING_rle_pixel_data; break;
        case 3: text = ES_LOADING_rle_pixel_data; break;
        default: text = EN_LOADING_rle_pixel_data; break;
        }
        loadingImageBuffer = (unsigned char *)malloc(0x8000);
        DecodeRle(loadingImageBuffer, 0x8000, text);
    }

    if (tr.identityLightByte != 127 && tr.identityLightByte != 63)
        tr.identityLightByte = 255;

    for (i = 0; i < frames; i++) {
        double scaleXd, logoY;
        float scaleX, scaleY, logoX, textX, step;
        int now, prev, delta, alpha;

        Set2DWindow(0, 0, glConfig.vidWidth, glConfig.vidHeight, 0, (float)glConfig.vidWidth,
                    (float)glConfig.vidHeight, 0, -1, 1);
        Draw_SetColor(g_color_table[0]);
        DrawBox(0, 0, 1280.0f, 960.0f);
        Draw_SetColor(NULL);
        Set2DWindow(0, 0, glConfig.vidWidth, glConfig.vidHeight, 0, (float)glConfig.vidWidth,
                    (float)glConfig.vidHeight, 0, -1, 1);

        scaleXd = glConfig.vidWidth / 640.0;
        if (glConfig.loadingNarrow)
            scaleXd *= 0.75;
        scaleX = (float)scaleXd;
        scaleY = (float)(glConfig.vidHeight / 480.0);
        logoX = (float)(576.0 - 128.0 / scaleX);
        textX = (float)(((double)logoX - loadingW / (double)scaleX) + 30.0 / scaleX);

        now = Sys_Milliseconds();
        prev = prevTime;
        if (prev < 0) {
            prev = Sys_Milliseconds();
            fadeValue = (float)initialFade;
        }
        delta = now - prev;
        prevTime = now;
        if (delta > 33)
            delta = 33;
        step = (float)(delta * (double)0.17f);
        if (step > 0) {
            do {
                const float value = fadeValue;
                const float next = isIncreasing ? value + step : value - step;
                if (next > 255.0) {
                    step = (float)(step - (255.0 - value));
                    fadeValue = 255.0f;
                    isIncreasing = 0;
                } else if (next < 0) {
                    step = step - value;
                    fadeValue = 0;
                    isIncreasing = 1;
                } else {
                    fadeValue = next;
                    break;
                }
            } while (step > 0);
        }

        alpha = (int)fadeValue;
        if (release) {
            fadeValue = 0;
            prevTime = -1;
            isIncreasing = 1;
        }

        logoY = scaleY * 432.0;
        RE_StretchRawBlend((int)((double)logoX * scaleX), (int)(logoY - 128.0), 128, 128, 128, 128, alpha,
                           imageBuffer);
        RE_StretchRawBlend((int)((double)textX * scaleX), (int)(logoY - loadingH), (int)loadingW, (int)loadingH,
                           (int)loadingW, (int)loadingH, alpha, loadingImageBuffer);
        qglFinish();
        GLimp_EndFrame();
        if (i + 1 < frames)
            Sleep(16);
    }

    if (release) {
        free(imageBuffer);
        imageBuffer = NULL;
        free(loadingImageBuffer);
        loadingImageBuffer = NULL;
    }
}
