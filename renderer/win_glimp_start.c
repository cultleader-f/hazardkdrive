/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

#include <stdlib.h>
#include <string.h>
#include "tr_local.h"



int GLW_StartDriverAndSetMode(const char *driver, int mode, int color, int fullscreen)
{
    int result = GLW_SetMode(driver, mode, color, fullscreen);
    if (result == 1) { ri.Printf(0, "...WARNING: fullscreen unavailable in this mode\n"); return 0; }
    if (result == 2) { ri.Printf(0, "...WARNING: could not set the given mode (%d)\n", mode); return 0; }
    return 1;
}

int GLW_LoadOpenGL(const char *driver)
{
    char lower[1024];
    char *out = lower;
    const char *in = driver;
    int fullscreen, mode, result;
    do { *out++ = *in; } while (*in++);
    Q_strlwr(lower);
    GLW_GetValidModes();
    if (!strstr(lower, "opengl32") && !r_maskMinidriver->integer) {
        glConfig.driverType = 1;
        ri.Printf(0, "...assuming '%s' is a standalone driver\n", driver);
        if (strstr(lower, "3dfxvgl")) glConfig.driverType = 2;
    } else glConfig.driverType = 0;
    _putenv("FX_GLIDE_NO_SPLASH=0");
    if (QGL_Init(lower)) {
        fullscreen = r_fullscreen->integer;
        mode = r_mode->integer;
        result = GLW_SetMode(driver, mode, r_colorbits->integer, fullscreen);
        if (result == 1) ri.Printf(0, "...WARNING: fullscreen unavailable in this mode\n");
        else if (result == 2) ri.Printf(0, "...WARNING: could not set the given mode (%d)\n", mode);
        if (result != 1 && result != 2) goto loaded;
        if (!glConfig.driverType && (r_colorbits->integer != 32 || fullscreen || r_mode->integer != 0) &&
            GLW_StartDriverAndSetMode(driver, 0, 32, 0)) {
loaded:
            if (glConfig.driverType == 2) glConfig.isFullscreen = 1;
            return 1;
        }
    }
    QGL_Shutdown();
    return 0;
}

void GLW_StartOpenGL(void)
{
    int wasOpenGL = 0;
    if (GLW_LoadOpenGL(r_glDriver->string)) return;
    if (!Q_stricmp(r_glDriver->string, "opengl32")) wasOpenGL = 1;
    else if (!Q_stricmp(r_glDriver->string, "3dfxvgl")) {
        if (GLW_LoadOpenGL("opengl32")) {
            ri.Cvar_Set("r_glDriver", "opengl32"); r_glDriver->modified = 0; return;
        }
        ri.Error(0, "GLW_StartOpenGL() - could not load OpenGL subsystem\n"); return;
    }
    if (GLW_LoadOpenGL("3dfxvgl")) {
        ri.Cvar_Set("r_glDriver", "3dfxvgl"); r_glDriver->modified = 0; return;
    }
    if (!wasOpenGL) {
        if (!GLW_LoadOpenGL("opengl32")) ri.Error(0, "GLW_StartOpenGL() - could not load OpenGL subsystem\n");
        ri.Cvar_Set("r_glDriver", "opengl32"); r_glDriver->modified = 0; return;
    }
    ri.Error(0, "GLW_StartOpenGL() - could not load OpenGL subsystem\n");
}
