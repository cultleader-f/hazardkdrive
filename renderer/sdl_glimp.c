/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

/* the USE_SDL build only (see below) */
#ifdef USE_SDL

/* sdl_glimp.c -- the game window, its OpenGL context and the display modes
 * through SDL3 (USE_SDL build).
 *
 * Replaces win_glimp_frame.c, win_glimp_mode.c and win_glimp_thread.c; the
 * shared start-up code (win_glimp_init.c, win_glimp_start.c,
 * win_glimp_extensions.c, win_qgl.c) stays, with USE_SDL sections. The
 * engine's input (sdl/sdl_input.c) reads SDL_window.
 *
 * What stays as the Win32 code had it:
 *   - r_mode numbers the display's resolutions of at least 640x480, smallest
 *     first, so a config keeps its resolution between the two builds (as long
 *     as Windows lists them in the same order); -1 is r_customwidth x
 *     r_customheight. The menus list only the resolutions offered at the
 *     desktop's refresh rate (GLW_ModeListed).
 *   - fullscreen changes the display mode (r_displayRefresh picks the rate);
 *     a window is placed at vid_xpos, vid_ypos.
 *   - on Windows the window's HWND goes to g_wv.hWnd (DirectSound) and its
 *     device context to glw_state.hDC, so win_gamma.c sets the hardware gamma
 *     ramp as before.
 * What differs:
 *   - vid_xpos, vid_ypos are the position of the window's client area (the
 *     Win32 code used the outer frame).
 *   - r_smp is not available: GLimp_SpawnRenderThread fails, and the renderer
 *     then runs on one thread, as with r_smp 0.
 *   - the 3Dfx standalone drivers and the low-desktop-depth warning are gone.
 */
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "tr_local.h"
#ifdef _WIN32
#include "../win32/glw_win.h"
extern uint32_t g_wv[];
#endif

#define WINDOW_NAME "Hazard K-Drive"
#define GLIMP_MAX_RESOLUTIONS 256

/* the game window; NULL while there is none */
SDL_Window *SDL_window;
static SDL_GLContext glimpContext;
static int glimpSDLStarted;

/* glw_state: kept for the shared Win32 code (win_gamma.c reads hDC) */
glwstate_t glw_state;
cvar_t *r_allowSoftwareGL, *r_maskMinidriver;

/* ---- SDL --------------------------------------------------------------- */

int GLimp_StartSDL(void)
{
    if (glimpSDLStarted)
        return 1;
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
        ri.Printf(0, "...SDL video initialization failed: %s\n", SDL_GetError());
        return 0;
    }
    glimpSDLStarted = 1;
    ri.Printf(0, "...using SDL %d.%d.%d, video driver '%s'\n",
        SDL_VERSIONNUM_MAJOR(SDL_GetVersion()), SDL_VERSIONNUM_MINOR(SDL_GetVersion()),
        SDL_VERSIONNUM_MICRO(SDL_GetVersion()), SDL_GetCurrentVideoDriver());
    return 1;
}

/* ---- display modes ----------------------------------------------------- */

typedef struct {
    int width, height;
    int atDesktopRate;  /* offered at the desktop's refresh rate */
} glimpResolution_t;

static glimpResolution_t glimpResolutions[GLIMP_MAX_RESOLUTIONS];
static int glimpNumResolutions;
static int glimpMultipleRates;

static int glimpSameRate(float a, float b)
{
    return a - b < 0.5f && b - a < 0.5f;
}

static int glimpCompareResolutions(const void *a, const void *b)
{
    const glimpResolution_t *ra = (const glimpResolution_t *)a;
    const glimpResolution_t *rb = (const glimpResolution_t *)b;
    if (ra->width != rb->width)
        return ra->width - rb->width;
    return ra->height - rb->height;
}

static SDL_DisplayID glimpDisplay(void)
{
    SDL_DisplayID display = 0;
    if (SDL_window)
        display = SDL_GetDisplayForWindow(SDL_window);
    if (!display)
        display = SDL_GetPrimaryDisplay();
    return display;
}

static void glimpDesktop(void)
{
    const SDL_DisplayMode *desktop = SDL_GetDesktopDisplayMode(glimpDisplay());
    if (!desktop)
        return;
    glw_state.desktopWidth = desktop->w;
    glw_state.desktopHeight = desktop->h;
    glw_state.desktopBitsPixel = (int)SDL_BITSPERPIXEL(desktop->format);
    if (glw_state.desktopBitsPixel == 24)
        glw_state.desktopBitsPixel = 32;    /* XRGB8888 reports 24 */
}

void GLW_GetValidModes(void)
{
    SDL_DisplayID display = glimpDisplay();
    const SDL_DisplayMode *desktop = SDL_GetDesktopDisplayMode(display);
    SDL_DisplayMode **modes;
    int count = 0, i, j;

    glimpNumResolutions = 0;
    glimpMultipleRates = 0;
    modes = SDL_GetFullscreenDisplayModes(display, &count);
    if (!modes) {
        ri.Printf(0, "...could not list the display modes: %s\n", SDL_GetError());
        return;
    }
    for (i = 0; i < count; ++i) {
        const SDL_DisplayMode *mode = modes[i];
        int atDesktopRate = !desktop || desktop->refresh_rate <= 0.0f || mode->refresh_rate <= 0.0f ||
                            glimpSameRate(mode->refresh_rate, desktop->refresh_rate);
        if (!atDesktopRate)
            glimpMultipleRates = 1;
        if (mode->w < 640 || mode->h < 480)
            continue;
        for (j = 0; j < glimpNumResolutions; ++j)
            if (glimpResolutions[j].width == mode->w && glimpResolutions[j].height == mode->h)
                break;
        if (j == glimpNumResolutions) {
            if (glimpNumResolutions == GLIMP_MAX_RESOLUTIONS)
                continue;
            glimpResolutions[j].width = mode->w;
            glimpResolutions[j].height = mode->h;
            glimpResolutions[j].atDesktopRate = 0;
            ++glimpNumResolutions;
        }
        if (atDesktopRate)
            glimpResolutions[j].atDesktopRate = 1;
    }
    SDL_free(modes);
    qsort(glimpResolutions, (size_t)glimpNumResolutions, sizeof(glimpResolutions[0]), glimpCompareResolutions);
}

/* whether the menus list r_mode's resolution `mode` (see win_glimp_mode.c) */
int GLW_ModeListed(int mode)
{
    if (mode < 0 || mode >= glimpNumResolutions)
        return 0;
    return !glimpMultipleRates || glimpResolutions[mode].atDesktopRate;
}

/* r_mode's resolution: -1 is r_customwidth x r_customheight, 0 and up index
 * GLW_GetValidModes' resolutions. 0 if there is none. */
int GLW_ModeResolution(int mode, int *width, int *height)
{
    if (mode == -1) {
        if (!r_customwidth || !r_customheight ||
            r_customwidth->integer < 1 || r_customheight->integer < 1)
            return 0;
        *width = r_customwidth->integer;
        *height = r_customheight->integer;
        return 1;
    }
    if (mode < 0 || mode >= glimpNumResolutions)
        return 0;
    *width = glimpResolutions[mode].width;
    *height = glimpResolutions[mode].height;
    return 1;
}

int GLW_GetModeInfo(int *width, int *height, float *aspect, int mode)
{
    if (!GLW_ModeResolution(mode, width, height))
        return 0;
    *aspect = 1.0f;
    return 1;
}

/* ---- window ------------------------------------------------------------ */

static void glimpDesktopFrequency(void)
{
    const SDL_DisplayMode *desktop = SDL_GetDesktopDisplayMode(glimpDisplay());
    if (desktop && desktop->refresh_rate > 0.0f)
        glConfig.displayFrequency = (int)(desktop->refresh_rate + 0.5f);
}

/* Switches the window to the display mode closest to vidWidth x vidHeight
 * (at r_displayRefresh, when set). 0 if the display has no such size. */
static int glimpEnterFullscreen(void)
{
    SDL_DisplayMode mode;
    float refresh = r_displayRefresh->integer > 0 ? (float)r_displayRefresh->integer : 0.0f;

    if (!SDL_GetClosestFullscreenDisplayMode(glimpDisplay(), glConfig.vidWidth, glConfig.vidHeight,
                                             refresh, false, &mode)) {
        ri.Printf(0, "...no %dx%d display mode: %s\n", glConfig.vidWidth, glConfig.vidHeight, SDL_GetError());
        return 0;
    }
    if (mode.w != glConfig.vidWidth || mode.h != glConfig.vidHeight) {
        ri.Printf(0, "...no %dx%d display mode (closest %dx%d)\n", glConfig.vidWidth, glConfig.vidHeight, mode.w, mode.h);
        return 0;
    }
    if (!SDL_SetWindowFullscreenMode(SDL_window, &mode) || !SDL_SetWindowFullscreen(SDL_window, true)) {
        ri.Printf(0, "...could not set the display mode: %s\n", SDL_GetError());
        SDL_SetWindowFullscreen(SDL_window, false);
        return 0;
    }
    SDL_SyncWindow(SDL_window);
    if (!(SDL_GetWindowFlags(SDL_window) & SDL_WINDOW_FULLSCREEN)) {
        ri.Printf(0, "...the window did not become fullscreen\n");
        return 0;
    }
    glConfig.displayFrequency = mode.refresh_rate > 0.0f ? (int)(mode.refresh_rate + 0.5f) : 0;
    ri.Printf(0, "...fullscreen %dx%d at %d Hz\n", mode.w, mode.h, glConfig.displayFrequency);
    glw_state.cdsFullscreen = 1;
    return 1;
}

/* A window of vidWidth x vidHeight at vid_xpos, vid_ypos, kept on the desktop
 * with its title bar visible. */
static void glimpEnterWindow(void)
{
    cvar_t *xpos = (cvar_t *)ri.Cvar_Get("vid_xpos", "", 0);
    cvar_t *ypos = (cvar_t *)ri.Cvar_Get("vid_ypos", "", 0);
    int x = xpos->integer, y = ypos->integer;
    int top = 0, left = 0, bottom = 0, right = 0;

    if (glw_state.cdsFullscreen || (SDL_GetWindowFlags(SDL_window) & SDL_WINDOW_FULLSCREEN)) {
        SDL_SetWindowFullscreen(SDL_window, false);
        SDL_SyncWindow(SDL_window);
    }
    glw_state.cdsFullscreen = 0;
    SDL_SetWindowSize(SDL_window, glConfig.vidWidth, glConfig.vidHeight);
    if (x < 0)
        x = 0;
    if (y < 0)
        y = 0;
    if (glConfig.vidWidth < glw_state.desktopWidth && glConfig.vidHeight < glw_state.desktopHeight) {
        if (x + glConfig.vidWidth > glw_state.desktopWidth)
            x = glw_state.desktopWidth - glConfig.vidWidth;
        if (y + glConfig.vidHeight > glw_state.desktopHeight)
            y = glw_state.desktopHeight - glConfig.vidHeight;
    }
    SDL_GetWindowBordersSize(SDL_window, &top, &left, &bottom, &right);
    if (y < top)
        y = top;
    if (x < left)
        x = left;
    SDL_SetWindowPosition(SDL_window, x, y);
    SDL_SyncWindow(SDL_window);
    glimpDesktopFrequency();
    ri.Printf(0, "...window at %d,%d (%dx%d)\n", x, y, glConfig.vidWidth, glConfig.vidHeight);
}

static void glimpSetAttributes(int color, int alpha, int depth, int stencil)
{
    int channel = color > 16 ? 8 : 5;
    SDL_GL_ResetAttributes();
    SDL_GL_SetAttribute(SDL_GL_RED_SIZE, channel);
    SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, channel);
    SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, channel);
    SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, alpha);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, depth);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, stencil);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_STEREO, r_stereo->integer ? 1 : 0);
    if (!r_allowSoftwareGL->integer)
        SDL_GL_SetAttribute(SDL_GL_ACCELERATED_VISUAL, 1);
}

static void glimpDestroyWindow(void)
{
    if (glimpContext) {
        SDL_GL_MakeCurrent(SDL_window, NULL);
        SDL_GL_DestroyContext(glimpContext);
        glimpContext = NULL;
    }
    if (SDL_window) {
        SDL_DestroyWindow(SDL_window);
        SDL_window = NULL;
    }
#ifdef _WIN32
    g_wv[2] = 0;
#endif
    glw_state.hDC = NULL;
    glw_state.hGLRC = NULL;
    glw_state.pixelFormatSet = 0;
    glw_state.cdsFullscreen = 0;
}

/* Creates the window and its context: the requested pixel format first, then
 * one with the desktop's colour depth and no stencil, as the Win32 code tried. */
static int glimpCreateWindow(int color)
{
    struct { int color, alpha, depth, stencil; } tries[2];
    int numTries, i, value, r, g, b, a;

    ri.Printf(0, "Initializing OpenGL driver\n");
    if (!color)
        color = glw_state.desktopBitsPixel;
    tries[0].color = color;
    tries[0].alpha = color > 16 ? 8 : 0;
    tries[0].depth = r_depthbits->integer ? r_depthbits->integer : (color > 16 ? 24 : 16);
    tries[0].stencil = tries[0].depth < 24 ? 0 : r_stencilbits->integer;
    tries[1] = tries[0];
    tries[1].color = color > glw_state.desktopBitsPixel ? glw_state.desktopBitsPixel : color;
    tries[1].alpha = 0;
    tries[1].stencil = 0;
    numTries = 2;

    for (i = 0; i < numTries; ++i) {
        ri.Printf(0, "...trying color %d, alpha %d, depth %d, stencil %d\n",
            tries[i].color, tries[i].alpha, tries[i].depth, tries[i].stencil);
        glimpSetAttributes(tries[i].color, tries[i].alpha, tries[i].depth, tries[i].stencil);
        SDL_window = SDL_CreateWindow(WINDOW_NAME, glConfig.vidWidth, glConfig.vidHeight,
                                      SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
        if (!SDL_window) {
            ri.Printf(0, "...could not create the window: %s\n", SDL_GetError());
            continue;
        }
        glimpContext = SDL_GL_CreateContext(SDL_window);
        if (glimpContext && SDL_GL_MakeCurrent(SDL_window, glimpContext))
            break;
        ri.Printf(0, "...could not create the OpenGL context: %s\n", SDL_GetError());
        glimpDestroyWindow();
    }
    if (!SDL_window) {
        ri.Printf(0, "...failed to find an appropriate pixel format\n");
        return 0;
    }

    r = g = b = a = 0;
    SDL_GL_GetAttribute(SDL_GL_RED_SIZE, &r);
    SDL_GL_GetAttribute(SDL_GL_GREEN_SIZE, &g);
    SDL_GL_GetAttribute(SDL_GL_BLUE_SIZE, &b);
    SDL_GL_GetAttribute(SDL_GL_ALPHA_SIZE, &a);
    glConfig.colorBits = r + g + b + a;
    value = 0;
    SDL_GL_GetAttribute(SDL_GL_DEPTH_SIZE, &value);
    glConfig.depthBits = value;
    value = 0;
    SDL_GL_GetAttribute(SDL_GL_STENCIL_SIZE, &value);
    glConfig.stencilBits = value;
    value = 0;
    SDL_GL_GetAttribute(SDL_GL_STEREO, &value);
    glConfig.stereoEnabled = value != 0;
    if (r_stereo->integer && !glConfig.stereoEnabled)
        ri.Printf(0, "...failed to select stereo pixel format\n");
    ri.Printf(0, "...pixel format: color %d (%d-%d-%d-%d), depth %d, stencil %d\n",
        glConfig.colorBits, r, g, b, a, glConfig.depthBits, glConfig.stencilBits);

#ifdef _WIN32
    {
        SDL_PropertiesID props = SDL_GetWindowProperties(SDL_window);
        g_wv[2] = (uint32_t)(uintptr_t)SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WIN32_HWND_POINTER, NULL);
        glw_state.hDC = (HDC)SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WIN32_HDC_POINTER, NULL);
    }
#endif
    glw_state.pixelFormatSet = 1;
    glw_state.hGLRC = (HGLRC)1;   /* only tested for nonzero */
    return 1;
}

/* Returns 0 when the mode is set, 1 when fullscreen was not available (a
 * window was opened instead), 2 on failure; as the Win32 GLW_SetMode. */
int GLW_SetMode(const char *driver, int modeIndex, int color, int fullscreen)
{
    int width, height, result = 0;
    (void)driver;

    ri.Printf(0, "...setting mode %d:", modeIndex);
    if (!GLW_ModeResolution(modeIndex, &width, &height)) {
        ri.Printf(0, " invalid mode\n");
        return 2;
    }
    glConfig.vidWidth = width;
    glConfig.vidHeight = height;
    glConfig.windowAspect = 1.0f;
    ri.Printf(0, " %d %d %s\n", glConfig.vidWidth, glConfig.vidHeight, fullscreen ? "FS" : "W");
    glimpDesktop();

    if (!SDL_window && !glimpCreateWindow(color))
        return 2;

    if (fullscreen) {
        SDL_ShowWindow(SDL_window);
        if (!glimpEnterFullscreen()) {
            ri.Printf(0, "...fullscreen unavailable, using a window\n");
            glimpEnterWindow();
            result = 1;
        }
    } else {
        glimpEnterWindow();
        SDL_ShowWindow(SDL_window);
    }
    SDL_RaiseWindow(SDL_window);
    SDL_SyncWindow(SDL_window);
    glConfig.isFullscreen = glw_state.cdsFullscreen;
    return result;
}

int GLimp_ChangeMode(int requested)
{
    int oldWidth = glConfig.vidWidth, oldHeight = glConfig.vidHeight;
    int width, height;

    if (!SDL_window)
        return 0;
    if (GLW_ModeResolution(requested, &width, &height)) {
        glConfig.vidWidth = width;
        glConfig.vidHeight = height;
        glConfig.windowAspect = 1.0f;
    }
    if (glw_state.cdsFullscreen) {
        if (!glimpEnterFullscreen()) {
            glConfig.vidWidth = oldWidth;
            glConfig.vidHeight = oldHeight;
            glimpEnterFullscreen();
            return 0;
        }
    } else {
        glimpEnterWindow();
    }
    IN_ChangeResolution();
    return 1;
}

int GLimp_ChangeFullscreen(int fullscreen)
{
    if (!SDL_window)
        return 0;
    if (fullscreen && !glw_state.cdsFullscreen) {
        if (!glimpEnterFullscreen()) {
            glimpEnterWindow();
            return 0;
        }
    } else if (!fullscreen && glw_state.cdsFullscreen) {
        glimpEnterWindow();
    }
    glConfig.isFullscreen = glw_state.cdsFullscreen;
    IN_ChangeResolution();
    return 1;
}

/* ---- frame and shutdown ------------------------------------------------ */

void GLimp_EndFrame(void)
{
    if (r_swapInterval->modified) {
        r_swapInterval->modified = 0;
        if (!glConfig.stereoEnabled && !SDL_GL_SetSwapInterval(r_swapInterval->integer))
            ri.Printf(0, "...could not set the swap interval: %s\n", SDL_GetError());
    }
    if (Q_stricmp(r_drawBuffer->string, "GL_FRONT") && !SDL_GL_SwapWindow(SDL_window))
        ri.Error(0, "GLimp_EndFrame() - SDL_GL_SwapWindow() failed: %s\n", SDL_GetError());
    QGL_EnableLogging(r_logFile->integer);
}

void GLimp_Shutdown(void)
{
    if (!glimpSDLStarted)
        return;
    ri.Printf(0, "Shutting down OpenGL subsystem\n");
#ifdef _WIN32
    WG_RestoreGamma();
#endif
    if (SDL_window)
        ri.Printf(0, "...destroying window\n");
    glimpDestroyWindow();
    if (glw_state.log_fp) {
        fclose((FILE *)(uintptr_t)glw_state.log_fp);
        glw_state.log_fp = 0;
    }
    QGL_Shutdown();
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
    glimpSDLStarted = 0;
    memset(&glConfig, 0, sizeof(glConfig));
    memset(&glState, 0, sizeof(glState));
}

void GLimp_LogComment(const char *comment)
{
    if (glw_state.log_fp)
        fprintf((FILE *)(uintptr_t)glw_state.log_fp, "%s", comment);
}

/* ---- r_smp: not available (see the top) -------------------------------- */

int GLimp_SpawnRenderThread(void (*thread)(void))
{
    (void)thread;
    ri.Printf(0, "...r_smp is not available in the SDL build\n");
    return 0;
}

void *GLimp_RendererSleep(void)
{
    return NULL;
}

void GLimp_FrontEndSleep(void)
{
}

void GLimp_WakeRenderer(void *data)
{
    (void)data;
}

#else
/* keeps the translation unit from being empty */
typedef int sdl_glimp_unused_t;
#endif
