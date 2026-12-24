/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

#include "win_types.h"
#include <GL/gl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "tr_public.h"
#include "tr_local.h"
#ifndef USE_SDL
#include "../win32/glw_win.h"
#endif

extern uint32_t g_wv[];

void GLimp_Init(void)
{
    cvar_t *lastRenderer, *value;
    const char *text;
    char renderer[1024];
    lastRenderer = (cvar_t *)ri.Cvar_Get("r_lastValidRenderer", "(uninitialized)", 1);
    ri.Printf(0, "Initializing OpenGL subsystem\n");
#ifdef USE_SDL
    /* the SDL build makes the window with SDL (sdl_glimp.c) */
    (void)value;
    if (!GLimp_StartSDL()) ri.Error(0, "GLimp_Init() - could not initialize SDL video\n");
#else
    if (!GLW_CheckOSVersion()) ri.Error(0, "GLimp_Init() - incorrect operating system\n");
    value = (cvar_t *)ri.Cvar_Get("win_hinstance", "", 0);
    sscanf(value->string, "%i", (int *)(void *)&g_wv[3]);
    value = (cvar_t *)ri.Cvar_Get("win_wndproc", "", 0);
    sscanf(value->string, "%i", (int *)&glw_state.wndproc);
#endif
    r_allowSoftwareGL = (cvar_t *)ri.Cvar_Get("r_allowSoftwareGL", "0", 32);
    r_maskMinidriver = (cvar_t *)ri.Cvar_Get("r_maskMinidriver", "0", 32);
    GLW_StartOpenGL();
    text = (const char *)qglGetString(GL_VENDOR);
    if (!text) ri.Error(0, "GLimp_Init() - OPENGL Vendor string is NULL\n");
    Q_strncpyz(glConfig.vendor_string, text, sizeof(glConfig.vendor_string));
    text = (const char *)qglGetString(GL_RENDERER);
    if (!text) ri.Error(0, "GLimp_Init() - OPENGL Renderer string is NULL\n");
    Q_strncpyz(glConfig.renderer_string, text, sizeof(glConfig.renderer_string));
    text = (const char *)qglGetString(GL_VERSION);
    if (!text) ri.Error(0, "GLimp_Init() - OPENGL Version string is NULL\n");
    Q_strncpyz(glConfig.version_string, text, sizeof(glConfig.version_string));
    text = (const char *)qglGetString(GL_EXTENSIONS);
    if (!text) ri.Error(0, "GLimp_Init() - OPENGL Extensions string is NULL\n");
    Q_strncpyz(glConfig.extensions_string, text, sizeof(glConfig.extensions_string));
    Q_strncpyz(gl_extensions_string, text, sizeof(gl_extensions_string));
    memcpy(renderer, glConfig.renderer_string, strlen(glConfig.renderer_string) + 1);
    Q_strlwr(renderer);
    if (Q_stricmp(lastRenderer->string, glConfig.renderer_string)) {
        glConfig.hardwareType = 0;
        ri.Cvar_Set("r_textureMode", "GL_LINEAR_MIPMAP_NEAREST");
        if (strstr(renderer, "voodoo graphics/1 tmu/2 mb")) {
            ri.Cvar_Set("r_picmip", "3"); ri.Cvar_Get("r_picmip", "1", 33);
        } else if (strstr(renderer, "voodoo5")) {
            ri.Cvar_Set("r_colorbits", "32"); ri.Cvar_Set("r_ext_multitexture", "0");
        } else if (strstr(renderer, "geforce")) ri.Cvar_Set("r_colorbits", "32");
        else {
            ri.Cvar_Set("r_picmip", "0");
            if (strstr(renderer, "rage 128") || strstr(renderer, "rage128")) ri.Cvar_Set("r_finish", "0");
            else if (strstr(renderer, "savage")) {
                ri.Cvar_Set("r_texturemode", "GL_LINEAR_MIPMAP_LINEAR");
                ri.Cvar_Set("r_ext_compiled_vertex_array", "0");
            }
        }
    }
    if (strstr(renderer, "banshee") || strstr(renderer, "voodoo3")) {
        ri.Cvar_Set("r_stipplelines", "0"); r_stipplelines->modified = 0; glConfig.hardwareType = 1;
    } else if (strstr(renderer, "voodoo graphics/1 tmu/2 mb") || strstr(renderer, "glzicd")) {
        /* These retain the hardware type selected above. */
    } else if (strstr(renderer, "rage pro") || strstr(renderer, "Rage Pro")) glConfig.hardwareType = 3;
    else if (strstr(renderer, "rage 128")) { /* Retain the previous value. */ }
    else if (strstr(renderer, "permedia2")) glConfig.hardwareType = 4;
    else if (strstr(renderer, "riva 128")) glConfig.hardwareType = 2;
    else (void)strstr(renderer, "riva tnt ");
    ri.Cvar_Set("r_lastValidRenderer", glConfig.renderer_string);
    GLW_InitExtensions();
    WG_CheckHardwareGamma();
}
