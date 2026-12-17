/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

#include "win_types.h"
#include <GL/gl.h>
#include <string.h>
#include "tr_public.h"
#include "tr_local.h"

/* what the driver supports; GLimp_Init fills in the extensions string */
int qglTextureEnvCombineExists = 0;
float gl_maxAnisotropy = 1.0f;

/* the SDL build looks the extension functions up through SDL, sets
 * the swap interval through SDL (sdl_glimp.c) and has no 3Dfx gamma */
#ifdef USE_SDL
#include <SDL3/SDL.h>
#define GLW_GetProcAddress(name) SDL_GL_GetProcAddress(name)
#else
#define GLW_GetProcAddress(name) qwglGetProcAddress(name)
#endif

#pragma warning(push)
#pragma warning(disable:4191)
void GLW_InitExtensions(void)
{
    gl_maxAnisotropy = 1.0f;
    if (!r_allowExtensions->integer) { ri.Printf(0, "*** IGNORING OPENGL EXTENSIONS ***\n"); return; }
    ri.Printf(0, "Initializing OpenGL extensions\n");
    glConfig.textureCompression = 0;
    if (strstr(glConfig.extensions_string, "GL_S3_s3tc")) {
        if (r_ext_compressed_textures->integer) { glConfig.textureCompression = 1; ri.Printf(0, "...using GL_S3_s3tc\n"); }
        else ri.Printf(0, "...ignoring GL_S3_s3tc\n");
    } else ri.Printf(0, "...GL_S3_s3tc not found\n");
    glConfig.textureEnvAddAvailable = 0;
    if (strstr(glConfig.extensions_string, "EXT_texture_env_add")) {
        if (r_ext_texture_env_add->integer) { glConfig.textureEnvAddAvailable = 1; ri.Printf(0, "...using GL_EXT_texture_env_add\n"); }
        else ri.Printf(0, "...ignoring GL_EXT_texture_env_add\n");
    } else ri.Printf(0, "...GL_EXT_texture_env_add not found\n");
#ifdef USE_SDL
    ri.Printf(0, "...using SDL_GL_SetSwapInterval\n"); r_swapInterval->modified = 1;
#else
    qwglSwapIntervalEXT = (int (WINAPI *)(int))qwglGetProcAddress("wglSwapIntervalEXT");
    if (qwglSwapIntervalEXT) { ri.Printf(0, "...using WGL_EXT_swap_control\n"); r_swapInterval->modified = 1; }
    else ri.Printf(0, "...WGL_EXT_swap_control not found\n");
#endif
    qglMultiTexCoord2fARB = NULL; qglActiveTextureARB = NULL; qglClientActiveTextureARB = NULL;
    if (strstr(glConfig.extensions_string, "GL_ARB_multitexture")) {
        if (r_ext_multitexture->integer) {
            qglMultiTexCoord2fARB = (void (APIENTRY *)(GLenum,GLfloat,GLfloat))GLW_GetProcAddress("glMultiTexCoord2fARB");
            qglActiveTextureARB = (void (APIENTRY *)(GLenum))GLW_GetProcAddress("glActiveTextureARB");
            qglClientActiveTextureARB = (void (APIENTRY *)(GLenum))GLW_GetProcAddress("glClientActiveTextureARB");
            if (qglActiveTextureARB) {
                qglGetIntegerv(0x84e2, &glConfig.maxActiveTextures);
                if (glConfig.maxActiveTextures > 1) ri.Printf(0, "...using GL_ARB_multitexture\n");
                else {
                    qglMultiTexCoord2fARB = NULL; qglActiveTextureARB = NULL; qglClientActiveTextureARB = NULL;
                    ri.Printf(0, "...not using GL_ARB_multitexture, < 2 texture units\n");
                }
            }
        } else ri.Printf(0, "...ignoring GL_ARB_multitexture\n");
    } else ri.Printf(0, "...GL_ARB_multitexture not found\n");
    qglTextureEnvCombineExists = 0;
    if (strstr(glConfig.extensions_string, "GL_EXT_texture_env_combine") && strstr(glConfig.extensions_string, "GL_NV_texture_env_combine4")) {
        if (r_ext_texture_env_combine->value != 0.0f && qglActiveTextureARB) {
            qglTextureEnvCombineExists = 1; ri.Printf(0, "...using GL_EXT_texture_env_combine\n");
        } else ri.Printf(0, "...ignoring GL_EXT_texture_env_combine\n");
    } else ri.Printf(0, "...GL_EXT_texture_env_combine not found\n");
    qglLockArraysEXT = NULL; qglUnlockArraysEXT = NULL;
    if (strstr(glConfig.extensions_string, "GL_EXT_compiled_vertex_array") && glConfig.hardwareType != 2) {
        if (r_ext_compiled_vertex_array->integer) {
            ri.Printf(0, "...using GL_EXT_compiled_vertex_array\n");
            qglLockArraysEXT = (void (APIENTRY *)(GLint,GLsizei))GLW_GetProcAddress("glLockArraysEXT");
            qglUnlockArraysEXT = (void (APIENTRY *)(void))GLW_GetProcAddress("glUnlockArraysEXT");
            if (!qglLockArraysEXT || !qglUnlockArraysEXT) ri.Error(0, "bad getprocaddress");
        } else ri.Printf(0, "...ignoring GL_EXT_compiled_vertex_array\n");
    } else ri.Printf(0, "...GL_EXT_compiled_vertex_array not found\n");
#ifndef USE_SDL
    qwglGetDeviceGammaRamp3DFX = NULL; qwglSetDeviceGammaRamp3DFX = NULL;
    if (strstr(glConfig.extensions_string, "WGL_3DFX_gamma_control")) {
        if (!r_ignorehwgamma->integer && r_ext_gamma_control->integer) {
            qwglGetDeviceGammaRamp3DFX = (BOOL (WINAPI *)(HDC,LPVOID))qwglGetProcAddress("wglGetDeviceGammaRamp3DFX");
            qwglSetDeviceGammaRamp3DFX = (BOOL (WINAPI *)(HDC,LPVOID))qwglGetProcAddress("wglSetDeviceGammaRamp3DFX");
            if (qwglGetDeviceGammaRamp3DFX && qwglSetDeviceGammaRamp3DFX) ri.Printf(0, "...using WGL_3DFX_gamma_control\n");
            else { qwglGetDeviceGammaRamp3DFX = NULL; qwglSetDeviceGammaRamp3DFX = NULL; }
        } else ri.Printf(0, "...ignoring WGL_3DFX_gamma_control\n");
    } else ri.Printf(0, "...WGL_3DFX_gamma_control not found\n");
#endif
    if (strstr(glConfig.extensions_string, "GL_EXT_texture_filter_anisotropic") ||
        strstr(glConfig.extensions_string, "GL_ARB_texture_filter_anisotropic")) {
        float hwMax = 1.0f;
        qglGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &hwMax);
        if (hwMax >= 1.0f) gl_maxAnisotropy = hwMax;
        ri.Printf(0, "...using GL_EXT_texture_filter_anisotropic (max %g)\n", gl_maxAnisotropy);
    } else ri.Printf(0, "...GL_EXT_texture_filter_anisotropic not found\n");
}
#pragma warning(pop)
