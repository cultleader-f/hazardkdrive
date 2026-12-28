/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

/* tr_init.c: renderer startup and shutdown (GetRefAPI, R_Init,
 * R_Register, RE_Shutdown), GL default state and extension setup, the mode
 * table, the gfxinfo report, the screenshot and levelshot commands, and the
 * render-time accessors. */
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <stdarg.h>
#include <math.h>
#include "tr_local.h"


/* ---- globals ----------------------------------------------------------------- */

glconfig_t glConfig;
glstate_t glState;
int pc_imageTime;

cvar_t *r_glDriver = NULL;
cvar_t *r_allowExtensions = NULL;
cvar_t *r_ext_compressed_textures = NULL;
cvar_t *r_ext_compressed_lightmaps = NULL;
cvar_t *r_ext_gamma_control = NULL;
cvar_t *r_ext_multitexture = NULL;
cvar_t *r_ext_compiled_vertex_array = NULL;
cvar_t *r_ext_texture_env_add = NULL;
cvar_t *r_ext_texture_env_combine = NULL;
cvar_t *r_colorMipLevels = NULL;
cvar_t *r_detailTextures = NULL;
cvar_t *r_colorbits = NULL;
cvar_t *r_stereo = NULL;
cvar_t *r_stencilbits = NULL;
cvar_t *r_depthbits = NULL;
cvar_t *r_overBrightBits = NULL;
cvar_t *r_ignorehwgamma = NULL;
cvar_t *r_mode = NULL;
cvar_t *r_fullscreen = NULL;
cvar_t *r_customwidth = NULL;
cvar_t *r_customheight = NULL;
cvar_t *r_customaspect = NULL;
cvar_t *r_vertexLight = NULL;
cvar_t *r_smp = NULL;
cvar_t *r_ignoreFastPath = NULL;
cvar_t *r_subdivisions = NULL;
cvar_t *r_displayRefresh = NULL;
cvar_t *r_fullbright = NULL;
cvar_t *r_mapOverBrightBits = NULL;
cvar_t *r_intensity = NULL;
cvar_t *r_numdebuglines = NULL;
cvar_t *r_singleShader = NULL;
cvar_t *r_lerpmodels = NULL;
cvar_t *r_lodCurveError = NULL;
cvar_t *r_lodbias = NULL;
cvar_t *r_flares = NULL;
cvar_t *r_znear = NULL;
cvar_t *r_ignoreGLErrors = NULL;
cvar_t *r_fastsky = NULL;
cvar_t *r_fastdlights = NULL;
cvar_t *r_drawSun = NULL;
cvar_t *r_dynamiclight = NULL;
cvar_t *r_dlightBacks = NULL;
cvar_t *r_finish = NULL;
cvar_t *r_swapInterval = NULL;
cvar_t *r_gamma = NULL;
cvar_t *r_facePlaneCull = NULL;
cvar_t *r_railWidth = NULL;
cvar_t *r_railCoreWidth = NULL;
cvar_t *r_railSegmentLength = NULL;
cvar_t *r_primitives = NULL;
cvar_t *r_ambientScale = NULL;
cvar_t *r_directedScale = NULL;
cvar_t *r_showImages = NULL;
cvar_t *r_showlod = NULL;
cvar_t *r_debugLight = NULL;
cvar_t *r_debugSort = NULL;
cvar_t *r_printShaders = NULL;
cvar_t *r_nocurves = NULL;
cvar_t *r_drawworld = NULL;
cvar_t *r_lightmap = NULL;
cvar_t *r_portalOnly = NULL;
cvar_t *r_flareSize = NULL;
cvar_t *r_flareFade = NULL;
cvar_t *r_showSmp = NULL;
cvar_t *r_skipBackEnd = NULL;
cvar_t *r_measureOverdraw = NULL;
cvar_t *r_lodscale = NULL;
cvar_t *r_norefresh = NULL;
cvar_t *r_drawentities = NULL;
cvar_t *r_drawsprites = NULL;
cvar_t *r_ignore = NULL;
cvar_t *r_nocull = NULL;
cvar_t *r_novis = NULL;
cvar_t *r_showcluster = NULL;
cvar_t *r_speeds = NULL;
cvar_t *r_verbose = NULL;
cvar_t *r_logFile = NULL;
cvar_t *r_debugSurface = NULL;
cvar_t *r_showtris = NULL;
cvar_t *r_showsky = NULL;
cvar_t *r_shownormals = NULL;
cvar_t *r_showskel = NULL;
cvar_t *r_clear = NULL;
cvar_t *r_offsetFactor = NULL;
cvar_t *r_offsetUnits = NULL;
cvar_t *r_drawBuffer = NULL;
cvar_t *r_lockpvs = NULL;
cvar_t *r_noportals = NULL;
cvar_t *r_shadows = NULL;
cvar_t *r_stipplelines = NULL;
cvar_t *r_light_lines = NULL;
cvar_t *r_light_sun_line = NULL;
cvar_t *r_light_int_scale = NULL;
cvar_t *r_light_emphasize = NULL;
cvar_t *r_light_emphasizePercent = NULL;
cvar_t *r_light_nolight = NULL;
cvar_t *r_skyportal = NULL;
cvar_t *r_skyportal_origin = NULL;
cvar_t *r_farplane = NULL;
cvar_t *r_farplane_color = NULL;
cvar_t *r_farplane_nocull = NULL;
cvar_t *r_farplane_nofog = NULL;
cvar_t *r_farplane_pulse = NULL;
cvar_t *r_farplane_pulseFrequency = NULL;
cvar_t *r_shaderlod = NULL;
cvar_t *r_sunflare = NULL;
cvar_t *r_place_sunflare = NULL;
cvar_t *r_sunflare_inportalsky = NULL;
cvar_t *r_lightcoronasize = NULL;
cvar_t *r_useglfog = NULL;
cvar_t *r_debuglines_depthmask = NULL;
cvar_t *r_skelsubdivision = NULL;
cvar_t *r_fps = NULL;
cvar_t *r_toggle = NULL;
cvar_t *r_texturebits = NULL;
cvar_t *r_shadowFadeParms = NULL;
cvar_t *r_lensflares = NULL;
cvar_t *r_nobind = NULL;
cvar_t *r_roundImagesDown = NULL;
cvar_t *r_picmip = NULL;
cvar_t *r_textureMode = NULL;
cvar_t *r_ext_max_anisotropy = NULL;
cvar_t *r_simpleMipMaps = NULL;
cvar_t *r_skyportal_nocull = NULL;

typedef struct vidmode_s {
    const char *description;
    int width, height;
    float pixelAspect;   /* pixel width / height */
} vidmode_t;

vidmode_t r_vidModes[] = {
    { "Mode  0: 320x240", 320, 240, 1 },
    { "Mode  1: 400x300", 400, 300, 1 },
    { "Mode  2: 512x384", 512, 384, 1 },
    { "Mode  3: 640x480", 640, 480, 1 },
    { "Mode  4: 800x600", 800, 600, 1 },
    { "Mode  5: 960x720", 960, 720, 1 },
    { "Mode  6: 1024x768", 1024, 768, 1 },
    { "Mode  7: 1152x864", 1152, 864, 1 },
    { "Mode  8: 1280x1024", 1280, 1024, 1 },
    { "Mode  9: 1600x1200", 1600, 1200, 1 },
    { "Mode 10: 2048x1536", 2048, 1536, 1 },
    { "Mode 11: 856x480 (wide)", 856, 480, 1 },
};
static int s_numVidModes = sizeof(r_vidModes) / sizeof(r_vidModes[0]);

static char infostring[4096];
static unsigned char refExports[216];   /* GetRefAPI's refexport_t */
static int lastNumber = -1;              /* R_ScreenShot_f */

/* ---- cvars and GL state ------------------------------------------------------ */

static void AssertCvarRange(cvar_t *cv, float minVal, float maxVal, int shouldBeIntegral)
{
    if (shouldBeIntegral) {
        if ((int)cv->value != cv->integer) {
            ri.Printf(PRINT_WARNING, "WARNING: cvar '%s' must be integral (%f)\n", cv->name, cv->value);
            ri.Cvar_Set(cv->name, va("%d", cv->integer));
        }
    }

    if (cv->value < minVal) {
        ri.Printf(PRINT_WARNING, "WARNING: cvar '%s' out of range (%f < %f)\n", cv->name, cv->value, minVal);
        ri.Cvar_Set(cv->name, va("%f", minVal));
    } else if (cv->value > maxVal) {
        ri.Printf(PRINT_WARNING, "WARNING: cvar '%s' out of range (%f > %f)\n", cv->name, cv->value, maxVal);
        ri.Cvar_Set(cv->name, va("%f", maxVal));
    }
}

void __cdecl GL_CheckErrors(void)
{
    int err;
    char s[64];

    err = (int)qglGetError();
    if (err == GL_NO_ERROR)
        return;
    if (r_ignoreGLErrors->integer)
        return;
    switch (err) {
    case GL_INVALID_ENUM: strcpy(s, "GL_INVALID_ENUM"); break;
    case GL_INVALID_VALUE: strcpy(s, "GL_INVALID_VALUE"); break;
    case GL_INVALID_OPERATION: strcpy(s, "GL_INVALID_OPERATION"); break;
    case GL_STACK_OVERFLOW: strcpy(s, "GL_STACK_OVERFLOW"); break;
    case GL_STACK_UNDERFLOW: strcpy(s, "GL_STACK_UNDERFLOW"); break;
    case GL_OUT_OF_MEMORY: strcpy(s, "GL_OUT_OF_MEMORY"); break;
    default: Com_sprintf(s, sizeof(s), "%i", err); break;
    }
    ri.Error(ERR_FATAL, "GL_CheckErrors: %s", s);
}

int __cdecl R_GetModeInfo(int *width, int *height, float *windowAspect, int mode)
{
    const vidmode_t *vm;

    if (mode < -1)
        return 0;
    if (mode >= s_numVidModes)
        return 0;
    if (mode == -1) {
        *width = r_customwidth->integer;
        *height = r_customheight->integer;
        *windowAspect = r_customaspect->value;
        return 1;
    }
    vm = &r_vidModes[mode];
    *width = vm->width;
    *height = vm->height;
    *windowAspect = (float)((double)vm->width / ((double)vm->pixelAspect * vm->height));
    return 1;
}

static void __cdecl R_ModeList_f(void)
{
    int i;

    ri.Printf(PRINT_ALL, "\n");
    for (i = 0; i < s_numVidModes; i++)
        ri.Printf(PRINT_ALL, "%s\n", r_vidModes[i].description);
    ri.Printf(PRINT_ALL, "\n");
}

/* ---- screenshots ----------------------------------------------------------- */

/* Fixed: the screenshot buffers hold exactly width * height * 3 bytes, but
 * with OpenGL's default GL_PACK_ALIGNMENT of 4 glReadPixels pads every row to
 * a multiple of 4 bytes. When width * 3 is not a multiple of 4 (1366x768,
 * for example) the read runs up to 3 bytes per row past the buffer and
 * corrupts the heap: the game ended after "screenshot", and save thumbnails
 * (R_SepiaScreenShot) corrupted the Z_Free trailer. All three reads are now
 * tightly packed; the default packing is restored afterwards, as the rest of
 * the renderer relies on it. */
static void ReadScreenPixels(int x, int y, int width, int height, void *pixels)
{
    qglPixelStorei(GL_PACK_ALIGNMENT, 1);
    qglReadPixels(x, y, width, height, GL_RGB, GL_UNSIGNED_BYTE, pixels);
    qglPixelStorei(GL_PACK_ALIGNMENT, 4);
}

static unsigned char *TgaHeader(int width, int height, int bufferSize)
{
    unsigned char *buffer = (unsigned char *)ri.Hunk_AllocateTempMemory(bufferSize);
    memset(buffer, 0, 18);
    buffer[2] = 2;   /* uncompressed type */
    buffer[12] = (unsigned char)width;
    buffer[13] = (unsigned char)(width >> 8);
    buffer[14] = (unsigned char)height;
    buffer[15] = (unsigned char)(height >> 8);
    buffer[16] = 24; /* pixel size */
    return buffer;
}

void __cdecl R_TakeScreenshot(int x, int y, int width, int height, char *fileName)
{
    unsigned char *buffer;
    int i, c, temp;

    buffer = TgaHeader(width, height, (glConfig.vidWidth * glConfig.vidHeight + 6) * 3);
    ReadScreenPixels(x, y, width, height, buffer + 18);

    /* swap rgb to bgr */
    c = (width * height + 6) * 3;
    for (i = 18; i < c; i += 3) {
        temp = buffer[i];
        buffer[i] = buffer[i + 2];
        buffer[i + 2] = (unsigned char)temp;
    }

    /* gamma correct (the size is the full screen's, as in the original) */
    if (tr.overbrightBits > 0 && glConfig.deviceSupportsGamma)
        R_GammaCorrect(buffer + 18, glConfig.vidWidth * glConfig.vidHeight * 3);

    ri.FS_WriteFile(fileName, buffer, c);
    ri.Hunk_FreeTempMemory(buffer);
}

void __cdecl R_ScreenshotFilename(int number, char *fileName)
{
    int a, b, c, d;

    if ((unsigned int)number > 9999) {
        Com_sprintf(fileName, 260, "screenshots/shot9999.tga");
        return;
    }
    a = number / 1000;
    number -= a * 1000;
    b = number / 100;
    number -= b * 100;
    c = number / 10;
    number -= c * 10;
    d = number;
    Com_sprintf(fileName, 260, "screenshots/shot%i%i%i%i.tga", a, b, c, d);
}

/* Samples the screen into width x height (4x3 screen samples per pixel). */
static void SampleScreen(const unsigned char *source, unsigned char *out, int width, int height, int sepia)
{
    const float xScale = (float)((double)glConfig.vidWidth / (width * 4));
    const float yScale = (float)((double)glConfig.vidHeight / (height * 3));
    int x, y, xx, yy, r, g, b;

    for (y = 0; y < height; y++) {
        for (x = 0; x < width; x++) {
            r = g = b = 0;
            for (yy = 0; yy < 3; yy++) {
                const int row = (int)((double)(y * 3 + yy) * yScale) * glConfig.vidWidth;
                for (xx = 0; xx < 4; xx++) {
                    const unsigned char *src = source + 3 * ((int)((double)(x * 4 + xx) * xScale) + row);
                    r += src[0];
                    g += src[1];
                    b += src[2];
                }
            }
            if (sepia) {
                /* the brightest channel's average, in all three */
                int v;
                if (b < r && r > g)
                    v = r / 12;
                else if (b > r && b > g)
                    v = b / 12;
                else
                    v = g / 12;
                out[0] = out[1] = out[2] = (unsigned char)(int)(float)v;
            } else {
                out[0] = (unsigned char)(b / 12);
                out[1] = (unsigned char)(g / 12);
                out[2] = (unsigned char)(r / 12);
            }
            out += 3;
        }
    }
}

/* Alice: "screenshot <name> <width> <height>" writes a grey, brightened,
 * resampled shot (the game's save thumbnails). */
void __cdecl R_SepiaScreenShot(char *fileName, int width, int height)
{
    unsigned char *source, *buffer;
    int x, y, c, size;

    source = (unsigned char *)ri.Hunk_AllocateTempMemory(glConfig.vidWidth * glConfig.vidHeight * 3);
    size = (width * height + 6) * 3;
    buffer = TgaHeader(width, height, size);
    /* the frame on screen: the client takes the save thumbnail as a menu
     * opens, before the menu is drawn (client/cl_ui.c) */
    qglReadBuffer(0x0404 /* GL_FRONT */);
    ReadScreenPixels(0, 0, glConfig.vidWidth, glConfig.vidHeight, source);
    qglReadBuffer(0x0405 /* GL_BACK */);
    SampleScreen(source, buffer + 18, width, height, 1);

    for (y = 0; y < height; y++) {
        unsigned char *row = buffer + 18 + y * width * 3;
        for (x = 0; x < width; x++, row += 3) {
            for (c = 0; c < 3; c++) {
                if (row[c] * (double)2.55f > 255.0)
                    row[c] = 255;
                else
                    row[c] = (unsigned char)(int)(row[c] * (double)2.55f);
            }
        }
    }

    ri.FS_WriteFile(fileName, buffer, size);
    ri.Hunk_FreeTempMemory(buffer);
    ri.Hunk_FreeTempMemory(source);
}

void __cdecl R_ResampledScreenShot(char *fileName, int width, int height)
{
    unsigned char *source, *buffer;
    int size;

    source = (unsigned char *)ri.Hunk_AllocateTempMemory(glConfig.vidWidth * glConfig.vidHeight * 3);
    size = width * height * 3 + 18;
    buffer = TgaHeader(width, height, size);
    ReadScreenPixels(0, 0, glConfig.vidWidth, glConfig.vidHeight, source);
    SampleScreen(source, buffer + 18, width, height, 0);

    /* gamma correct */
    if (tr.overbrightBits > 0 && glConfig.deviceSupportsGamma)
        R_GammaCorrect(buffer + 18, width * height * 3);

    ri.FS_WriteFile(fileName, buffer, size);
    ri.Hunk_FreeTempMemory(buffer);
    ri.Hunk_FreeTempMemory(source);
}

void __cdecl R_LevelShot(void)
{
    char checkname[260];

    sprintf(checkname, "levelshots/%s.tga", ((const world_t *)(uintptr_t)tr.world)->baseName);
    R_ResampledScreenShot(checkname, 128, 128);
    ri.Printf(PRINT_ALL, "Wrote %s\n", checkname);
}

/* screenshot [silent | levelshot | <name> [<width> <height>]] */
void __cdecl R_ScreenShot_f(void)
{
    char checkname[260];
    char text[64];
    int silent;

    if (!strcmp(ri.Cmd_Argv(1), "levelshot")) {
        R_LevelShot();
        return;
    }
    silent = !strcmp(ri.Cmd_Argv(1), "silent");

    if (ri.Cmd_Argc() >= 2 && !silent) {
        /* explicit filename */
        char *name = ri.Cmd_Argv(1);
        if (strchr(name, '/'))
            strncpy(checkname, name, sizeof(checkname));
        else
            Com_sprintf(checkname, sizeof(checkname), "screenshots/%s.tga", name);
        if (ri.Cmd_Argc() > 2) {
            const int width = atol(ri.Cmd_Argv(2));
            const int height = atol(ri.Cmd_Argv(3));
            if (width && height) {
                R_SepiaScreenShot(checkname, width, height);
                return;
            }
        }
    } else {
        /* scan for a free filename only the first time */
        if (lastNumber == -1) {
            lastNumber = 0;
            do {
                R_ScreenshotFilename(lastNumber, checkname);
                if (ri.FS_ReadFile(checkname, NULL) <= 0)
                    break;   /* file doesn't exist */
            } while (++lastNumber <= 9999);
        } else {
            R_ScreenshotFilename(lastNumber, checkname);
        }
        if (lastNumber == 10000) {
            ri.Printf(PRINT_ALL, "ScreenShot: Couldn't create a file\n");
            return;
        }
        lastNumber++;
    }

    R_TakeScreenshot(0, 0, glConfig.vidWidth, glConfig.vidHeight, checkname);

    if (!silent) {
        Com_sprintf(text, sizeof(text), "centerprint \"Wrote %s\"\n", checkname);
        ri.Cmd_ExecuteText(EXEC_NOW, text);
    }
}

void __cdecl GL_SetDefaultState(void)
{
    qglClearDepth(1.0);
    qglCullFace(GL_FRONT);
    qglColor4f(1, 1, 1, 1);

    /* initialize downstream texture unit if we're running in a multitexture environment */
    if (qglActiveTextureARB) {
        GL_SelectTexture(1);
        GL_TextureMode(r_textureMode ? r_textureMode->string : "GL_LINEAR_MIPMAP_NEAREST");
        GL_TexEnv(GL_MODULATE);
        qglDisable(GL_TEXTURE_2D);
        GL_SelectTexture(0);
    }

    qglEnable(GL_TEXTURE_2D);
    GL_TextureMode(r_textureMode ? r_textureMode->string : "GL_LINEAR_MIPMAP_NEAREST");
    GL_TexEnv(GL_MODULATE);

    qglShadeModel(GL_SMOOTH);
    qglDepthFunc(GL_LEQUAL);
    qglEnableClientState(GL_VERTEX_ARRAY);

    /* make sure our GL state vector is set correctly */
    glState.glStateBits = GLS_DEFAULT;

    qglPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    qglDepthMask(1);
    qglDisable(GL_DEPTH_TEST);
    qglEnable(GL_SCISSOR_TEST);
    qglDisable(GL_CULL_FACE);
    qglDisable(GL_BLEND);
    qglFogf(GL_FOG_MODE, 9729.0f);   /* GL_LINEAR */
}

/* ---- gfxinfo -------------------------------------------------------------------- */

void __cdecl AppendString(char *dest, int size, const char *format, ...)
{
    char text[4096];
    va_list args;

    va_start(args, format);
    vsprintf(text, format, args);
    va_end(args);
    if (strlen(dest) + strlen(text) < (unsigned int)(size - 1))
        strcat(dest, text);
}

const char *__cdecl RE_GetGraphicsInfo(void)
{
    return infostring;
}

void __cdecl BuildGfxInfo(char *info)
{
    static const char *const enablestrings[] = { "disabled", "enabled" };
    static const char *const fsstrings[] = { "windowed", "fullscreen" };
    const char *enabled[2], *fs[2];
    cvar_t *cpu;
    char *ext, *space;
    int primitives;

    cpu = (cvar_t *)ri.Cvar_Get("sys_cpustring", "", 0);
    enabled[0] = enablestrings[0]; enabled[1] = enablestrings[1];
    fs[0] = fsstrings[0]; fs[1] = fsstrings[1];

    info[0] = 0;
    AppendString(info, 4096, "\nGL_VENDOR: %s\n", glConfig.vendor_string);
    AppendString(info, 4096, "GL_RENDERER: %s\n", glConfig.renderer_string);
    AppendString(info, 4096, "GL_VERSION: %s\n", glConfig.version_string);

    /* one line per extension */
    ext = glConfig.extensions_string;
    do {
        space = strchr(ext, ' ');
        if (space)
            *space = 0;
        if (strlen(ext) > 1)
            AppendString(info, 4096, "GL_EXTENSIONS: %s\n", ext);
        if (!space)
            break;
        *space = ' ';
        ext = space + 1;
    } while (ext);

    AppendString(info, 4096, "GL_MAX_TEXTURE_SIZE: %d\n", glConfig.maxTextureSize);
    AppendString(info, 4096, "GL_MAX_ACTIVE_TEXTURES_ARB: %d\n", glConfig.maxActiveTextures);
    AppendString(info, 4096, "\nPIXELFORMAT: color(%d-bits) Z(%d-bit) stencil(%d-bits)\n", glConfig.colorBits,
                 glConfig.depthBits, glConfig.stencilBits);
    AppendString(info, 4096, "MODE: %d, %d x %d %s hz:", r_mode->integer, glConfig.vidWidth, glConfig.vidHeight,
                 fs[r_fullscreen->integer == 1]);
    if (glConfig.displayFrequency)
        AppendString(info, 4096, "%d\n", glConfig.displayFrequency);
    else
        AppendString(info, 4096, "N/A\n");
    if (glConfig.deviceSupportsGamma)
        AppendString(info, 4096, "GAMMA: hardware w/ %d overbright bits\n", tr.overbrightBits);
    else
        AppendString(info, 4096, "GAMMA: software w/ %d overbright bits\n", tr.overbrightBits);
    AppendString(info, 4096, "CPU: %s\n", cpu->string);

    /* rendering primitives */
    AppendString(info, 4096, "rendering primitives: ");
    primitives = r_primitives->integer;
    if (primitives == 0) {
        if (qglLockArraysEXT)
            primitives = 2;
        else
            primitives = 1;
    }
    if (primitives == -1)
        AppendString(info, 4096, "none\n");
    else if (primitives == 2)
        AppendString(info, 4096, "single glDrawElements\n");
    else if (primitives == 1)
        AppendString(info, 4096, "multiple glArrayElement\n");
    else if (primitives == 3)
        AppendString(info, 4096, "multiple glColor4ubv + glTexCoord2fv + glVertex3fv\n");

    AppendString(info, 4096, "texturemode: %s\n", r_textureMode->string);
    AppendString(info, 4096, "picmip: %d\n", r_picmip->integer);
    AppendString(info, 4096, "texture bits: %d\n", r_texturebits->integer);
    AppendString(info, 4096, "multitexture: %s\n", enabled[qglActiveTextureARB != 0]);
    AppendString(info, 4096, "compiled vertex arrays: %s\n", enabled[qglLockArraysEXT != 0]);
    AppendString(info, 4096, "texenv add: %s\n", enabled[glConfig.textureEnvAddAvailable != 0]);
    AppendString(info, 4096, "compressed textures: %s\n", enabled[glConfig.textureCompression != 0]);
    if (r_vertexLight->integer || glConfig.hardwareType == GLHW_PERMEDIA2)
        AppendString(info, 4096, "HACK: using vertex lightmap approximation\n");
    if (glConfig.hardwareType == GLHW_RAGEPRO)
        AppendString(info, 4096, "HACK: ragePro approximations\n");
    if (glConfig.hardwareType == GLHW_RIVA128)
        AppendString(info, 4096, "HACK: riva128 approximations\n");
    if (glConfig.smpActive)
        AppendString(info, 4096, "Using dual processor acceleration\n");
    if (r_finish->integer)
        AppendString(info, 4096, "Forcing glFinish\n");
}

static void __cdecl GfxInfo_f(void)
{
    BuildGfxInfo(infostring);
    ri.Printf(PRINT_ALL, infostring);
    ri.Cvar_Set("r_gfxinfo", infostring);
}

/* ---- modes ---------------------------------------------------------------- */

int __cdecl R_SetMode(int mode, glconfig_t *config)
{
    const int result = GLimp_ChangeMode(mode);
    memcpy(config, &glConfig, sizeof(glConfig));
    return result;
}

void __cdecl R_SetFullscreen(int fullscreen, glconfig_t *config)
{
    GLimp_ChangeFullscreen(fullscreen);
    memcpy(config, &glConfig, sizeof(glConfig));
}

/* ---- startup ------------------------------------------------------------------ */

__declspec(noinline) void __cdecl R_Register(void)
{
    r_glDriver = ri.Cvar_Get("r_glDriver", "opengl32", CVAR_ARCHIVE | CVAR_LATCH);
    r_allowExtensions = ri.Cvar_Get("r_allowExtensions", "1", CVAR_ARCHIVE | CVAR_LATCH);
    r_ext_compressed_textures = ri.Cvar_Get("r_ext_compress_textures", "0", CVAR_ARCHIVE | CVAR_LATCH);
    r_ext_compressed_lightmaps = ri.Cvar_Get("r_ext_compress_lightmaps", "0", CVAR_ARCHIVE | CVAR_LATCH);
    r_ext_gamma_control = ri.Cvar_Get("r_ext_gamma_control", "1", CVAR_ARCHIVE | CVAR_LATCH);
    r_ext_multitexture = ri.Cvar_Get("r_ext_multitexture", "1", CVAR_ARCHIVE | CVAR_LATCH);
    r_ext_compiled_vertex_array = ri.Cvar_Get("r_ext_compiled_vertex_array", "1", CVAR_ARCHIVE | CVAR_LATCH);
    r_ext_texture_env_add = ri.Cvar_Get("r_ext_texture_env_add", "1", CVAR_ARCHIVE | CVAR_LATCH);
    r_ext_texture_env_combine = ri.Cvar_Get("r_ext_texture_env_combine", "0", CVAR_ARCHIVE);
    r_picmip = ri.Cvar_Get("r_picmip", "0", CVAR_ARCHIVE | CVAR_LATCH);
    r_roundImagesDown = ri.Cvar_Get("r_roundImagesDown", "1", CVAR_ARCHIVE | CVAR_LATCH);
    r_colorMipLevels = ri.Cvar_Get("r_colorMipLevels", "0", CVAR_LATCH);
    AssertCvarRange(r_picmip, 0, 16, 1);
    r_detailTextures = ri.Cvar_Get("r_detailtextures", "1", CVAR_ARCHIVE);
    r_texturebits = ri.Cvar_Get("r_texturebits", "32", CVAR_ARCHIVE | CVAR_LATCH);
    r_colorbits = ri.Cvar_Get("r_colorbits", "32", CVAR_ARCHIVE | CVAR_LATCH);
    r_stereo = ri.Cvar_Get("r_stereo", "0", CVAR_ARCHIVE | CVAR_LATCH);
    r_stencilbits = ri.Cvar_Get("r_stencilbits", "8", CVAR_ARCHIVE | CVAR_LATCH);
    r_depthbits = ri.Cvar_Get("r_depthbits", "0", CVAR_ARCHIVE | CVAR_LATCH);
    r_overBrightBits = ri.Cvar_Get("r_overBrightBits", "0", CVAR_ARCHIVE | CVAR_LATCH);
    r_ignorehwgamma = ri.Cvar_Get("r_ignorehwgamma", "0", CVAR_ARCHIVE | CVAR_LATCH);
    r_mode = ri.Cvar_Get("r_mode", "0", CVAR_ARCHIVE | CVAR_LATCH);
    r_fullscreen = ri.Cvar_Get("r_fullscreen", "1", CVAR_ARCHIVE | CVAR_LATCH);
    r_customwidth = ri.Cvar_Get("r_customwidth", "1280", CVAR_ARCHIVE | CVAR_LATCH);
    r_customheight = ri.Cvar_Get("r_customheight", "720", CVAR_ARCHIVE | CVAR_LATCH);
    r_customaspect = ri.Cvar_Get("r_customaspect", "1", CVAR_ARCHIVE | CVAR_LATCH);
    r_simpleMipMaps = ri.Cvar_Get("r_simpleMipMaps", "1", CVAR_ARCHIVE | CVAR_LATCH);
    r_vertexLight = ri.Cvar_Get("r_vertexLight", "0", CVAR_ARCHIVE | CVAR_LATCH);
    r_smp = ri.Cvar_Get("r_smp", "0", CVAR_ARCHIVE | CVAR_LATCH);
    r_ignoreFastPath = ri.Cvar_Get("r_ignoreFastPath", "0", CVAR_ARCHIVE | CVAR_LATCH);
    r_subdivisions = ri.Cvar_Get("r_subdivisions", va("%d", 4), CVAR_ARCHIVE | CVAR_LATCH);
    r_displayRefresh = ri.Cvar_Get("r_displayRefresh", "0", CVAR_LATCH);
    AssertCvarRange(r_displayRefresh, 0, 200, 1);
    r_fullbright = ri.Cvar_Get("r_fullbright", "0", CVAR_LATCH | CVAR_CHEAT);
    /* FAKK2 registers 2 and uses it, Alice 0 and never reads it (R_SetColorMappings) */
    {
        const cvar_t *game = (const cvar_t *)ri.Cvar_Get("com_game", "", CVAR_INIT);
        r_mapOverBrightBits = ri.Cvar_Get("r_mapOverBrightBits", _stricmp(game->string, "fakk") ? "0" : "2", CVAR_LATCH);
    }
    r_intensity = ri.Cvar_Get("r_intensity", "1", CVAR_LATCH);
    r_numdebuglines = ri.Cvar_Get("g_numdebuglines", "4096", CVAR_LATCH);
    r_singleShader = ri.Cvar_Get("r_singleShader", "0", CVAR_LATCH | CVAR_CHEAT);
    r_lerpmodels = ri.Cvar_Get("r_lerpmodels", "1", 0);
    r_lodCurveError = ri.Cvar_Get("r_lodCurveError", "250", CVAR_ARCHIVE);
    r_lodbias = ri.Cvar_Get("r_lodbias", "0", CVAR_ARCHIVE);
    r_flares = ri.Cvar_Get("r_flares", "0", CVAR_ARCHIVE);
    r_znear = ri.Cvar_Get("r_znear", "4", CVAR_CHEAT);
    AssertCvarRange(r_znear, 0.001f, 200, 1);
    r_ignoreGLErrors = ri.Cvar_Get("r_ignoreGLErrors", "1", CVAR_ARCHIVE);
    r_fastsky = ri.Cvar_Get("r_fastsky", "0", CVAR_ARCHIVE);
    r_fastdlights = ri.Cvar_Get("r_fastdlights", "0", CVAR_ARCHIVE);
    r_drawSun = ri.Cvar_Get("r_drawSun", "0", CVAR_ARCHIVE);
    r_dynamiclight = ri.Cvar_Get("r_dynamiclight", "1", CVAR_ARCHIVE);
    r_dlightBacks = ri.Cvar_Get("r_dlightBacks", "1", CVAR_ARCHIVE);
    r_finish = ri.Cvar_Get("r_finish", "0", CVAR_ARCHIVE);
    r_textureMode = ri.Cvar_Get("r_textureMode", "GL_LINEAR_MIPMAP_NEAREST", CVAR_ARCHIVE);
    r_ext_max_anisotropy = ri.Cvar_Get("r_ext_max_anisotropy", "4", CVAR_ARCHIVE);
    r_swapInterval = ri.Cvar_Get("r_swapInterval", "0", CVAR_ARCHIVE);
    r_gamma = ri.Cvar_Get("r_gamma", "1.016006", CVAR_ARCHIVE);
    r_facePlaneCull = ri.Cvar_Get("r_facePlaneCull", "1", CVAR_ARCHIVE);
    r_railWidth = ri.Cvar_Get("r_railWidth", "16", CVAR_ARCHIVE);
    r_railCoreWidth = ri.Cvar_Get("r_railCoreWidth", "6", CVAR_ARCHIVE);
    r_railSegmentLength = ri.Cvar_Get("r_railSegmentLength", "32", CVAR_ARCHIVE);
    r_primitives = ri.Cvar_Get("r_primitives", "0", CVAR_ARCHIVE);
    r_ambientScale = ri.Cvar_Get("r_ambientScale", "0.5", CVAR_CHEAT);
    r_directedScale = ri.Cvar_Get("r_directedScale", "1", CVAR_CHEAT);
    r_showImages = ri.Cvar_Get("r_showImages", "0", CVAR_TEMP);
    r_showlod = ri.Cvar_Get("r_showlod", "0", CVAR_TEMP);
    r_debugLight = ri.Cvar_Get("r_debuglight", "0", CVAR_TEMP);
    r_debugSort = ri.Cvar_Get("r_debugSort", "0", CVAR_CHEAT);
    r_printShaders = ri.Cvar_Get("r_printShaders", "0", 0);
    r_nocurves = ri.Cvar_Get("r_nocurves", "0", CVAR_CHEAT);
    r_drawworld = ri.Cvar_Get("r_drawworld", "1", CVAR_CHEAT);
    r_lightmap = ri.Cvar_Get("r_lightmap", "0", 0);
    r_portalOnly = ri.Cvar_Get("r_portalOnly", "0", CVAR_CHEAT);
    r_flareSize = ri.Cvar_Get("r_flareSize", "40", CVAR_CHEAT);
    r_flareFade = ri.Cvar_Get("r_flareFade", "7", CVAR_CHEAT);
    r_showSmp = ri.Cvar_Get("r_showSmp", "0", CVAR_CHEAT);
    r_skipBackEnd = ri.Cvar_Get("r_skipBackEnd", "0", CVAR_CHEAT);
    r_measureOverdraw = ri.Cvar_Get("r_measureOverdraw", "0", CVAR_CHEAT);
    r_lodscale = ri.Cvar_Get("r_lodscale", "5", 0);
    r_norefresh = ri.Cvar_Get("r_norefresh", "0", CVAR_CHEAT);
    r_drawentities = ri.Cvar_Get("r_drawentities", "1", CVAR_CHEAT);
    r_drawsprites = ri.Cvar_Get("r_drawsprites", "1", CVAR_CHEAT);
    r_ignore = ri.Cvar_Get("r_ignore", "1", CVAR_CHEAT);
    r_nocull = ri.Cvar_Get("r_nocull", "0", CVAR_CHEAT);
    r_novis = ri.Cvar_Get("r_novis", "0", CVAR_CHEAT);
    r_showcluster = ri.Cvar_Get("r_showcluster", "0", CVAR_CHEAT);
    r_speeds = ri.Cvar_Get("r_speeds", "0", CVAR_CHEAT);
    r_verbose = ri.Cvar_Get("r_verbose", "0", CVAR_CHEAT);
    r_logFile = ri.Cvar_Get("r_logFile", "0", CVAR_CHEAT);
    r_debugSurface = ri.Cvar_Get("r_debugSurface", "0", CVAR_CHEAT);
    r_nobind = ri.Cvar_Get("r_nobind", "0", CVAR_CHEAT);
    r_showtris = ri.Cvar_Get("r_showtris", "0", CVAR_CHEAT);
    r_showsky = ri.Cvar_Get("r_showsky", "0", CVAR_CHEAT);
    r_shownormals = ri.Cvar_Get("r_shownormals", "0", CVAR_CHEAT);
    r_showskel = ri.Cvar_Get("r_showskel", "0", CVAR_CHEAT);
    r_clear = ri.Cvar_Get("r_clear", "0", CVAR_CHEAT);
    r_offsetFactor = ri.Cvar_Get("r_offsetfactor", "-1", CVAR_CHEAT);
    r_offsetUnits = ri.Cvar_Get("r_offsetunits", "-2", CVAR_CHEAT);
    r_drawBuffer = ri.Cvar_Get("r_drawBuffer", "GL_BACK", 0);
    r_lockpvs = ri.Cvar_Get("r_lockpvs", "0", CVAR_CHEAT);
    r_noportals = ri.Cvar_Get("r_noportals", "0", CVAR_CHEAT);
    r_shadows = ri.Cvar_Get("cg_shadows", "1", 0);
    /* Not in the original. r_shadowFade (read-only, always 1) tells cgame
     * that this renderer fades projected shadows (cg_shadows 3) itself, so
     * cgame must leave the model's shaderRGBA[3] alone; original renderers
     * don't register it and cgame keeps writing the fade there. The cvar's
     * value is the capability, not a setting. cg_shadowFadeParms is set by
     * each game's cgame: "<start above origin> <trace length> <alpha scale>",
     * the values its own CG_EntityShadow traces with (Alice "5 130 0.7",
     * FAKK2 "0 96 0.8"). See RB_ProjectionShadowAlphaBegin. */
    ri.Cvar_Get("r_shadowFade", "1", CVAR_ROM);
    r_shadowFadeParms = ri.Cvar_Get("cg_shadowFadeParms", "5 130 0.7", 0);
    r_stipplelines = ri.Cvar_Get("r_stipplelines", "1", CVAR_ARCHIVE);
    r_light_lines = ri.Cvar_Get("r_light_lines", "0", CVAR_ARCHIVE);
    r_light_sun_line = ri.Cvar_Get("r_light_sun_line", "0", CVAR_ARCHIVE);
    r_light_int_scale = ri.Cvar_Get("r_light_int_scale", "0.05", CVAR_ARCHIVE);
    r_light_emphasize = ri.Cvar_Get("r_light_emphasize", "0", 0);
    r_light_emphasizePercent = ri.Cvar_Get("r_light_emphasizePercent", "0", 0);
    r_light_nolight = ri.Cvar_Get("r_light_nolight", "0", CVAR_ARCHIVE);
    r_skyportal = ri.Cvar_Get("r_skyportal", "0", 0);
    r_skyportal_origin = ri.Cvar_Get("r_skyportal_origin", "0 0 0", 0);
    r_skyportal_nocull = ri.Cvar_Get("r_skyportal_nocull", "0", CVAR_ARCHIVE);
    r_farplane = ri.Cvar_Get("r_farplane", "0", 0);
    r_farplane_color = ri.Cvar_Get("r_farplane_color", ".5 .5 .5", 0);
    r_farplane_nocull = ri.Cvar_Get("r_farplane_nocull", "0", 0);
    r_farplane_nofog = ri.Cvar_Get("r_farplane_nofog", "0", 0);
    r_farplane_pulse = ri.Cvar_Get("r_farplane_pulse", "0", 0);
    r_farplane_pulseFrequency = ri.Cvar_Get("r_farplane_pulseFrequency", "0", 0);
    r_shaderlod = ri.Cvar_Get("r_shaderlod", "0.5", CVAR_ARCHIVE);
    r_sunflare = ri.Cvar_Get("r_sunflare", "0", 0);
    r_place_sunflare = ri.Cvar_Get("r_place_sunflare", "0", 0);
    r_sunflare_inportalsky = ri.Cvar_Get("r_sunflare_inportalsky", "0", 0);
    r_lensflares = ri.Cvar_Get("r_lensflares", "1", CVAR_ARCHIVE);
    r_lightcoronasize = ri.Cvar_Get("r_lightcoronasize", ".1", CVAR_ARCHIVE);
    r_useglfog = ri.Cvar_Get("r_useglfog", "1", CVAR_ARCHIVE);
    r_debuglines_depthmask = ri.Cvar_Get("r_debuglines_depthmask", "0", CVAR_ARCHIVE);
    r_skelsubdivision = ri.Cvar_Get("r_skelsubdivision", "0", 0);
    r_fps = ri.Cvar_Get("fps", "0", 0);
    r_toggle = ri.Cvar_Get("r_toggle", "0", 0);
    ri.Cmd_AddCommand("imagelist", R_ImageList_f);
    ri.Cmd_AddCommand("shaderlist", R_ShaderList_f);
    ri.Cmd_AddCommand("skinlist", R_SkinList_f);
    ri.Cmd_AddCommand("modellist", R_Modellist_f);
    ri.Cmd_AddCommand("modelist", R_ModeList_f);
    ri.Cmd_AddCommand("screenshot", R_ScreenShot_f);
    ri.Cmd_AddCommand("gfxinfo", GfxInfo_f);
    pc_imageTime = 0;
}

/* Alice: only the GL_ARB_texture_env_combine interpolate stage (the
 * extension pointers are found by GLimp). */
void __cdecl R_InitExtensions(void)
{
    if (!qglTextureEnvCombineExists)
        return;
    glState.combineState[0] = 0;
    glState.combineState[1] = 0;
    qglTexEnvf(GL_TEXTURE_ENV, GL_COMBINE_RGB_ARB, 34165.0f);    /* GL_INTERPOLATE_ARB */
    qglTexEnvf(GL_TEXTURE_ENV, GL_COMBINE_ALPHA_ARB, 8448.0f);   /* GL_MODULATE */
    qglTexEnvf(GL_TEXTURE_ENV, GL_SOURCE0_RGB_ARB, 34167.0f);    /* GL_PREVIOUS_ARB */
    qglTexEnvf(GL_TEXTURE_ENV, GL_OPERAND0_RGB_ARB, 768.0f);     /* GL_SRC_COLOR */
    qglTexEnvf(GL_TEXTURE_ENV, GL_SOURCE1_RGB_ARB, 5890.0f);     /* GL_TEXTURE */
    qglTexEnvf(GL_TEXTURE_ENV, GL_OPERAND1_RGB_ARB, 768.0f);     /* GL_SRC_COLOR */
    qglTexEnvf(GL_TEXTURE_ENV, GL_SOURCE2_RGB_ARB, 34167.0f);    /* GL_PREVIOUS_ARB */
    qglTexEnvf(GL_TEXTURE_ENV, GL_OPERAND2_RGB_ARB, 770.0f);     /* GL_SRC_ALPHA */
}

__declspec(noinline) void __cdecl RE_Shutdown(int destroyWindow)
{
    ri.Printf(PRINT_ALL, "RE_Shutdown( %i )\n", destroyWindow);

    ri.Cmd_RemoveCommand("modellist");
    ri.Cmd_RemoveCommand("screenshot");
    ri.Cmd_RemoveCommand("imagelist");
    ri.Cmd_RemoveCommand("shaderlist");
    ri.Cmd_RemoveCommand("skinlist");
    ri.Cmd_RemoveCommand("gfxinfo");
    ri.Cmd_RemoveCommand("modelist");

    if (tr.registered) {
        R_SyncRenderThread();
        R_ShutdownCommandBuffers();
        R_DeleteTextures();
        GLimp_Suspend();
    }
    tr.registered = 0;

    R_ShutdownShaders();
    R_FreeTikiSurfArenas();
    if (backEndData[0]) {
        ri.Free(backEndData[0]);
        backEndData[0] = NULL;
    }
    if (backEndData[1]) {
        ri.Free(backEndData[1]);
        backEndData[1] = NULL;
    }
    R_FreeModels();

    /* shut down platform specific OpenGL stuff */
    if (destroyWindow)
        GLimp_Shutdown();

    ri.Hunk_Clear();
}

void __cdecl RE_SetRenderTime(int t)
{
    backEnd.refdef.time = t;
    backEnd.refdef.floatTime = (float)(t / 1000.0);
    R_UpdateGhostTextures();
}

void __cdecl RE_GetRenderTime(int *time, int *floatTime)
{
    *time = backEnd.refdef.time;
    *floatTime = (int)backEnd.refdef.floatTime;
}

static void __cdecl InitOpenGL(void)
{
    if (glConfig.vidWidth == 0)
        GLimp_Init();

    if (glConfig.maxTextureSize <= 0) {
        int temp;
        qglGetIntegerv(GL_MAX_TEXTURE_SIZE, &temp);
        glConfig.maxTextureSize = temp;
        if (temp <= 0)
            glConfig.maxTextureSize = 0;
    }

    /* init command buffers and SMP */
    R_InitCommandBuffers();

    /* print info */
    BuildGfxInfo(infostring);
    ri.Printf(PRINT_ALL, infostring);
    ri.Cvar_Set("r_gfxinfo", infostring);

    /* set default state */
    GL_SetDefaultState();
}

void __cdecl R_Init(void)
{
    int i, err;

    ri.Printf(PRINT_ALL, "----- R_Init -----\n");

    /* clear all our internal state */
    memset(&tr, 0, sizeof(trGlobals_t));
    memset(&backEnd, 0, sizeof(backEndState_t));
    memset(&tess, 0, sizeof(shaderCommands_t));

    Swap_Init();

    if ((uintptr_t)tess.positions & 15)
        Com_Printf("WARNING: tess.xyz not 16 byte aligned\n");
    memset(tess.constantColor255, 255, sizeof(tess.constantColor255));

    /* Alice: an initial colour (255, 0, 255, 255) */
    tr.worldEntity.e.shaderRGBA[0] = 255;
    tr.worldEntity.e.shaderRGBA[1] = 0;
    tr.worldEntity.e.shaderRGBA[2] = 255;
    tr.worldEntity.e.shaderRGBA[3] = 255;

    /* init function tables */
    for (i = 0; i < FUNCTABLE_SIZE; i++) {
        const float fi = (float)i;
        float saw;
        tr.sinTable[i] = (float)sin((double)fi * 360.0 / 1023.0 * 3.141592653589793 / 180.0);
        tr.squareTable[i] = i < FUNCTABLE_SIZE / 2 ? 1.0f : -1.0f;
        saw = (float)(fi * 0.0009765625);
        tr.sawToothTable[i] = saw;
        tr.inverseSawToothTable[i] = 1.0f - saw;
        if (i < FUNCTABLE_SIZE / 2) {
            if (i < FUNCTABLE_SIZE / 4)
                tr.triangleTable[i] = (float)(fi * 0.00390625);
            else
                tr.triangleTable[i] = 1.0f - tr.triangleTable[i - FUNCTABLE_SIZE / 4];
        } else {
            tr.triangleTable[i] = -tr.triangleTable[i - FUNCTABLE_SIZE / 2];
        }
    }

    /* Alice: the time renderer startup happened (never 0) */
    tr.initMsec = ri.Milliseconds();
    if (!tr.initMsec)
        tr.initMsec = -1;

    R_InitFogTable();
    R_NoiseInit();
    R_Sky_Init();
    R_Register();

    backEndData[0] = ri.Malloc(sizeof(backEndData_t));
    if (r_smp->integer)
        backEndData[1] = ri.Malloc(sizeof(backEndData_t));
    else
        backEndData[1] = NULL;
    R_ToggleSmpFrame();

    GLimp_Resume();
    InitOpenGL();
    R_InitExtensions();
    R_InitImages();
    R_StartupShaders();
    R_InitSkins();
    R_ModelInit();
    GLimp_Suspend();

    err = (int)qglGetError();
    if (err != GL_NO_ERROR)
        ri.Printf(PRINT_ALL, "glGetError() = 0x%x\n", err);

    ri.Printf(PRINT_ALL, "----- finished R_Init -----\n");
}

typedef char tr_init_backenddata_size[(sizeof(backEndData_t) == 2222776) ? 1 : -1];

#define RE_SET(offset, function) (*(void **)(refExports + (offset)) = (void *)(function))

refexport_t *__cdecl GetRefAPI(int apiVersion, refimport_t *rimp)
{
    ri = *rimp;
    memset(refExports, 0, sizeof(refExports));

    if (apiVersion != REF_API_VERSION) {
        ri.Printf(PRINT_ALL, "Mismatched REF_API_VERSION: expected %i, got %i\n", REF_API_VERSION, apiVersion);
        return NULL;
    }

    /* the RE_ functions are Renderer Entry points */
    R_Init();

    RE_SET(0x00, RE_Shutdown);
    RE_SET(0x04, RE_BeginRegistration);
    RE_SET(0x20, RE_EndRegistration);
    RE_SET(0x08, RE_RegisterModel);
    RE_SET(0x0c, RE_RegisterSkin);
    RE_SET(0x10, RE_RegisterShader);
    RE_SET(0x14, RE_RegisterShaderNoMip);
    RE_SET(0x18, RE_RefreshShaderNoMip);
    RE_SET(0x1c, RE_RefreshStaticShaderNoMip);
    RE_SET(0x28, RE_LoadWorldMap);
    RE_SET(0xa8, R_LoadFont);
    RE_SET(0x24, RE_SetWorldVisData);
    RE_SET(0x74, RE_BeginFrame);
    RE_SET(0x80, RE_EndFrame);
    RE_SET(0x84, R_MarkFragments);
    RE_SET(0x88, R_LerpTag);
    RE_SET(0x8c, R_ModelBounds);
    RE_SET(0x90, R_ModelRadius);
    RE_SET(0x2c, RE_ClearScene);
    RE_SET(0x30, RE_AddRefEntityToScene);
    RE_SET(0x34, RE_AddRefSpriteToScene);
    RE_SET(0x38, RE_AddPolyToScene);
    RE_SET(0x3c, RE_AddLightToScene);
    RE_SET(0x40, RE_RenderScene);
    RE_SET(0x44, RE_GetRenderEntity);
    RE_SET(0x48, R_SavePerformanceCounters);
    RE_SET(0x94, TIKI_GetHandle);
    RE_SET(0x98, TIKI_FlushAll);
    RE_SET(0x4c, Draw_SetColor);
    RE_SET(0x58, Draw_StretchPic);
    RE_SET(0x64, RE_StretchRaw);
    RE_SET(0x68, R_DebugLine);
    RE_SET(0x5c, Draw_TilePic);
    RE_SET(0x60, Draw_TilePicOffset);
    RE_SET(0x6c, DrawBox);
    RE_SET(0x70, AddBox);
    RE_SET(0x54, Set2DWindow);
    RE_SET(0x50, SetFull2DWindow);
    RE_SET(0x78, RE_Scissor);
    RE_SET(0x7c, DrawLineLoop);
    RE_SET(0x9c, R_DrawString);
    RE_SET(0xa0, R_GetFontHeight);
    RE_SET(0xa4, R_GetFontStringWidth);
    RE_SET(0xac, RE_SwipeBegin);
    RE_SET(0xb0, RE_SwipePoint);
    RE_SET(0xb4, RE_SwipeEnd);
    RE_SET(0xb8, RE_SetRenderTime);
    RE_SET(0xbc, RE_GetRenderTime);
    RE_SET(0xc0, R_NoiseGet4f);
    RE_SET(0xc4, R_SetMode);
    RE_SET(0xc8, R_SetFullscreen);
    RE_SET(0xd0, RE_GetShaderHeight);
    RE_SET(0xcc, RE_GetShaderWidth);
    RE_SET(0xd4, RE_GetGraphicsInfo);

    return (refexport_t *)refExports;
}
