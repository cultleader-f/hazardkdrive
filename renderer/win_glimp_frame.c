/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/


#include <Windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "tr_public.h"
#include "tr_local.h"
#include "../win32/glw_win.h"

extern uint32_t g_wv[];
extern int g_NumDeviceModes;
extern int g_ValidResolutions[1024][2];

int GLW_CheckOSVersion(void)
{
    OSVERSIONINFOA info;
    info.dwOSVersionInfoSize = sizeof(info);
    glw_state.allowdisplaydepthchange = 0;
#pragma warning(push)
#pragma warning(disable:4996)
    if (!GetVersionExA(&info)) {
#pragma warning(pop)
        ri.Printf(0, "GLW_CheckOSVersion() - GetVersionEx failed\n");
        return 0;
    }
    if (info.dwMajorVersion > 4 || (info.dwMajorVersion == 4 &&
        (info.dwPlatformId == VER_PLATFORM_WIN32_NT ||
         (info.dwPlatformId == VER_PLATFORM_WIN32_WINDOWS && (WORD)info.dwBuildNumber >= 1111))))
        glw_state.allowdisplaydepthchange = 1;
    return 1;
}

void PrintCDSError(LONG result)
{
    switch (result) {
    case DISP_CHANGE_RESTART: ri.Printf(0, "restart required\n"); break;
    case DISP_CHANGE_BADPARAM: ri.Printf(0, "bad param\n"); break;
    case DISP_CHANGE_BADFLAGS: ri.Printf(0, "bad flags\n"); break;
    case DISP_CHANGE_NOTUPDATED: ri.Printf(0, "not updated\n"); break;
    case DISP_CHANGE_BADMODE: ri.Printf(0, "bad mode\n"); break;
    case DISP_CHANGE_FAILED: ri.Printf(0, "DISP_CHANGE_FAILED\n"); break;
    default: ri.Printf(0, "unknown error %d\n", result); break;
    }
}

int GLW_ChoosePFD(HDC dc, PIXELFORMATDESCRIPTOR *requested)
{
    PIXELFORMATDESCRIPTOR formats[257];
    int max, i, best = 0;
    ri.Printf(0, "...GLW_ChoosePFD( %d, %d, %d )\n", requested->cColorBits, requested->cDepthBits, requested->cStencilBits);
    if (glConfig.driverType > 0) max = qwglDescribePixelFormat(dc, 1, sizeof(*formats), &formats[0]);
    else max = DescribePixelFormat(dc, 1, sizeof(*formats), &formats[0]);
    if (max > 256) { ri.Printf(3, "...numPFDs > MAX_PFDS (%d > %d)\n", max, 256); max = 256; }
    ri.Printf(0, "...%d PFDs found\n", max - 1);
    for (i = 1; i <= max; ++i) {
        if (glConfig.driverType > 0) qwglDescribePixelFormat(dc, i, sizeof(*formats), &formats[i]);
        else DescribePixelFormat(dc, i, sizeof(*formats), &formats[i]);
    }
    for (i = 1; i <= max; ++i) {
        PIXELFORMATDESCRIPTOR *p = &formats[i];
        if ((p->dwFlags & PFD_GENERIC_FORMAT) && !r_allowSoftwareGL->integer) {
            if (r_verbose->integer) ri.Printf(0, "...PFD %d rejected, software acceleration\n", i);
            continue;
        }
        if (p->iPixelType != PFD_TYPE_RGBA) {
            if (r_verbose->integer) ri.Printf(0, "...PFD %d rejected, not RGBA\n", i);
            continue;
        }
        if ((p->dwFlags & requested->dwFlags) != requested->dwFlags) {
            if (r_verbose->integer) ri.Printf(0, "...PFD %d rejected, improper flags (%x instead of %x)\n", i, p->dwFlags, requested->dwFlags);
            continue;
        }
        if (p->cDepthBits < 15 || (p->cStencilBits < 4 && requested->cStencilBits > 0)) continue;
        if (best) {
            PIXELFORMATDESCRIPTOR *old = &formats[best];
            if ((p->dwFlags & PFD_STEREO) && !(old->dwFlags & PFD_STEREO) && (requested->dwFlags & PFD_STEREO)) { best = i; continue; }
            if (!(p->dwFlags & PFD_STEREO) && (old->dwFlags & PFD_STEREO) && (requested->dwFlags & PFD_STEREO)) { best = i; continue; }
            if (old->cColorBits != requested->cColorBits && (p->cColorBits == requested->cColorBits || p->cColorBits > old->cColorBits)) { best = i; continue; }
            if (old->cDepthBits != requested->cDepthBits && (p->cDepthBits == requested->cDepthBits || p->cDepthBits > old->cDepthBits)) { best = i; continue; }
            if (old->cStencilBits != requested->cStencilBits && (p->cStencilBits == requested->cStencilBits || (p->cStencilBits > old->cStencilBits && requested->cStencilBits > 0))) { best = i; continue; }
        } else best = i;
    }
    if (!best) return 0;
    if (formats[best].dwFlags & PFD_GENERIC_FORMAT) {
        if (!r_allowSoftwareGL->integer) { ri.Printf(0, "...no hardware acceleration found\n"); return 0; }
        ri.Printf(0, "...using software emulation\n");
    } else if (formats[best].dwFlags & PFD_GENERIC_ACCELERATED) ri.Printf(0, "...MCD acceleration found\n");
    else ri.Printf(0, "...hardware acceleration found\n");
    *requested = formats[best];
    return best;
}

int GLW_MakeContext(PIXELFORMATDESCRIPTOR *pfd)
{
    int format;
    if (!glw_state.pixelFormatSet) {
        format = GLW_ChoosePFD(glw_state.hDC, pfd);
        if (!format) { ri.Printf(0, "...GLW_ChoosePFD failed\n"); return 1; }
        ri.Printf(0, "...PIXELFORMAT %d selected\n", format);
        if (glConfig.driverType > 0) {
            qwglDescribePixelFormat(glw_state.hDC, format, sizeof(*pfd), pfd);
            if (!qwglSetPixelFormat(glw_state.hDC, format, pfd)) {
                ri.Printf(0, "...qwglSetPixelFormat failed\n"); return 1;
            }
        } else {
            DescribePixelFormat(glw_state.hDC, format, sizeof(*pfd), pfd);
            if (!SetPixelFormat(glw_state.hDC, format, pfd)) {
                ri.Printf(0, "...SetPixelFormat failed\n", glw_state.hDC); return 1;
            }
        }
        glw_state.pixelFormatSet = 1;
    }
    if (!glw_state.hGLRC) {
        ri.Printf(0, "...creating GL context: ");
        glw_state.hGLRC = qwglCreateContext(glw_state.hDC);
        if (glw_state.hGLRC) {
            ri.Printf(0, "succeeded\n");
            ri.Printf(0, "...making context current: ");
            if (qwglMakeCurrent(glw_state.hDC, glw_state.hGLRC)) {
                ri.Printf(0, "succeeded\n"); return 0;
            }
            qwglDeleteContext(glw_state.hGLRC);
            glw_state.hGLRC = 0;
        }
        ri.Printf(0, "failed\n"); return 2;
    }
    return 0;
}

void GLW_CreatePFD(PIXELFORMATDESCRIPTOR *pfd, int color, int depth, int stencil, int stereo)
{
    PIXELFORMATDESCRIPTOR value;
    memset(&value, 0, sizeof(value));
    value.nSize = sizeof(value);
    value.nVersion = 1;
    value.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    value.iPixelType = PFD_TYPE_RGBA;
    value.cColorBits = (BYTE)color;
    value.cDepthBits = (BYTE)depth;
    value.cStencilBits = (BYTE)stencil;
    if (stereo) {
        ri.Printf(0, "...attempting to use stereo\n");
        value.dwFlags |= PFD_STEREO;
    }
    glConfig.stereoEnabled = stereo != 0;
    *pfd = value;
}

PIXELFORMATDESCRIPTOR glimpDriverPfd;

int GLW_InitDriver(int color)
{
    int depth, stencil, status;
    ri.Printf(0, "Initializing OpenGL driver\n");
    if (!glw_state.hDC) {
        ri.Printf(0, "...getting DC: ");
        glw_state.hDC = GetDC((HWND)(uintptr_t)g_wv[2]);
        if (!glw_state.hDC) { ri.Printf(0, "failed\n"); return 0; }
        ri.Printf(0, "succeeded\n");
    }
    if (!color) color = glw_state.desktopBitsPixel;
    depth = r_depthbits->integer;
    if (!depth) depth = color > 16 ? 24 : 16;
    stencil = r_stencilbits->integer;
    if (depth < 24) stencil = 0;
    if (!glw_state.pixelFormatSet) {
        GLW_CreatePFD(&glimpDriverPfd, color, depth, stencil, r_stereo->integer);
        status = GLW_MakeContext(&glimpDriverPfd);
        if (status == 2) { ri.Printf(3, "...failed hard\n"); return 0; }
        if (status != 0) {
            if (r_colorbits->integer != glw_state.desktopBitsPixel || stencil) {
                if (color > glw_state.desktopBitsPixel) color = glw_state.desktopBitsPixel;
                GLW_CreatePFD(&glimpDriverPfd, color, depth, 0, r_stereo->integer);
                status = GLW_MakeContext(&glimpDriverPfd);
                if (!status) goto selected;
                if (!glw_state.hDC) goto failed;
            }
            ReleaseDC((HWND)(uintptr_t)g_wv[2], glw_state.hDC);
            glw_state.hDC = 0;
failed:
            ri.Printf(0, "...failed to find an appropriate PIXELFORMAT\n");
            return 0;
        }
selected:
        if (!(glimpDriverPfd.dwFlags & PFD_STEREO) && r_stereo->integer) {
            ri.Printf(0, "...failed to select stereo pixel format\n");
            glConfig.stereoEnabled = 0;
        }
    }
    glConfig.depthBits = glimpDriverPfd.cDepthBits;
    glConfig.colorBits = glimpDriverPfd.cColorBits;
    glConfig.stencilBits = glimpDriverPfd.cStencilBits;
    return 1;
}

#define WINDOW_CLASS_NAME "hazardkdrive_wndcls"
#define WINDOW_NAME "hazardkdrive"

int glimpClassRegistered;

int GLW_CreateWindow(const char *driver, int width, int height, int color, int fullscreen)
{
    RECT rect;
    DWORD style, exstyle;
    int x = 0, y = 0, windowWidth, windowHeight;
    if (!glimpClassRegistered) {
        WNDCLASSA wc;
        memset(&wc, 0, sizeof(wc));
        wc.lpfnWndProc = glw_state.wndproc;
        wc.hInstance = (HINSTANCE)(uintptr_t)g_wv[3];
        wc.hIcon = LoadIconA(wc.hInstance, (LPCSTR)(uintptr_t)1);
        wc.hCursor = LoadCursorA(NULL, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)(uintptr_t)17;
        wc.lpszClassName = WINDOW_CLASS_NAME;
        if (!RegisterClassA(&wc)) ri.Error(0, "GLW_CreateWindow: could not register window class");
        glimpClassRegistered = 1;
        ri.Printf(0, "...registered window class\n");
    }
    if (!g_wv[2]) {
        rect.left = rect.top = 0; rect.right = width; rect.bottom = height;
        if (!fullscreen && Q_stricmp("3dfxvgl", driver)) {
            style = 0x10c80000u; exstyle = 0;
            AdjustWindowRect(&rect, style, FALSE);
        } else { style = 0x90080000u; exstyle = 8; }
        windowWidth = rect.right - rect.left; windowHeight = rect.bottom - rect.top;
        if (!fullscreen && Q_stricmp("3dfxvgl", driver)) {
            cvar_t *xpos = (cvar_t *)ri.Cvar_Get("vid_xpos", "", 0);
            cvar_t *ypos = (cvar_t *)ri.Cvar_Get("vid_ypos", "", 0);
            x = xpos->integer; y = ypos->integer;
            if (x < 0) x = 0;
            if (y < 0) y = 0;
            if (windowWidth < glw_state.desktopWidth && windowHeight < glw_state.desktopHeight) {
                if (x + windowWidth > glw_state.desktopWidth) x = glw_state.desktopWidth - windowWidth;
                if (y + windowHeight > glw_state.desktopHeight) y = glw_state.desktopHeight - windowHeight;
            }
        }
        g_wv[2] = (uint32_t)(uintptr_t)CreateWindowExA(exstyle, WINDOW_CLASS_NAME, WINDOW_NAME, style,
            x, y, windowWidth, windowHeight, NULL, NULL, (HINSTANCE)(uintptr_t)g_wv[3], NULL);
        if (!g_wv[2]) ri.Error(0, "GLW_CreateWindow() - Couldn't create window");
        ShowWindow((HWND)(uintptr_t)g_wv[2], SW_SHOW);
        UpdateWindow((HWND)(uintptr_t)g_wv[2]);
        ri.Printf(0, "...created window@%d,%d (%dx%d)\n", x, y, windowWidth, windowHeight);
    } else ri.Printf(0, "...window already present, CreateWindowEx skipped\n");
    if (!GLW_InitDriver(color)) {
        ShowWindow((HWND)(uintptr_t)g_wv[2], SW_HIDE);
        DestroyWindow((HWND)(uintptr_t)g_wv[2]);
        g_wv[2] = 0;
        return 0;
    }
    SetForegroundWindow((HWND)(uintptr_t)g_wv[2]);
    SetFocus((HWND)(uintptr_t)g_wv[2]);
    return 1;
}

static void glimpCurrentFrequency(void)
{
    DEVMODEA mode;
    memset(&mode, 0, sizeof(mode)); mode.dmSize = sizeof(mode);
    if (EnumDisplaySettingsA(NULL, ENUM_CURRENT_SETTINGS, &mode)) glConfig.displayFrequency = (int)mode.dmDisplayFrequency;
}

static void glimpDisplayMode(DEVMODEA *mode)
{
    memset(mode, 0, sizeof(*mode)); mode->dmSize = sizeof(*mode);
    mode->dmPelsWidth = (DWORD)glConfig.vidWidth; mode->dmPelsHeight = (DWORD)glConfig.vidHeight;
    mode->dmFields = DM_PELSWIDTH | DM_PELSHEIGHT;
    if (r_displayRefresh->integer) {
        mode->dmDisplayFrequency = (DWORD)r_displayRefresh->integer;
        mode->dmFields |= DM_DISPLAYFREQUENCY;
    }
}

int GLimp_ChangeMode(int requested)
{
    glconfig_t oldConfig = glConfig;
    RECT rect;
    if (requested >= -1 && requested < g_NumDeviceModes) {
        if (requested == -1) requested = 0;
        glConfig.vidWidth = g_ValidResolutions[requested][0]; glConfig.vidHeight = g_ValidResolutions[requested][1];
        glConfig.windowAspect = 1.0f;
    }
    rect.left = rect.top = 0; rect.right = glConfig.vidWidth; rect.bottom = glConfig.vidHeight;
    if (!glw_state.cdsFullscreen) AdjustWindowRect(&rect, 0x90c80000u, FALSE);
    SetWindowPos((HWND)(uintptr_t)g_wv[2], NULL, 0, 0, rect.right - rect.left, rect.bottom - rect.top, 4);
    if (glw_state.cdsFullscreen) {
        DEVMODEA mode;
        glimpDisplayMode(&mode);
        if (ChangeDisplaySettingsA(&mode, CDS_FULLSCREEN) != DISP_CHANGE_SUCCESSFUL) {
            glConfig = oldConfig;
            SetWindowPos((HWND)(uintptr_t)g_wv[2], NULL, 0, 0, glConfig.vidWidth, glConfig.vidHeight, 4);
            return 0;
        }
        glimpCurrentFrequency();
    }
    IN_ChangeResolution();
    return 1;
}

int GLimp_ChangeFullscreen(int fullscreen)
{
    if (fullscreen) {
        if (!glw_state.cdsFullscreen) {
            DEVMODEA mode;
            glimpDisplayMode(&mode);
            if (ChangeDisplaySettingsA(&mode, CDS_FULLSCREEN) != DISP_CHANGE_SUCCESSFUL) return 0;
            SetWindowLongA((HWND)(uintptr_t)g_wv[2], GWL_EXSTYLE, 8);
            SetWindowLongA((HWND)(uintptr_t)g_wv[2], GWL_STYLE, (LONG)0x90080000u);
            SetWindowPos((HWND)(uintptr_t)g_wv[2], NULL, 0, 0, glConfig.vidWidth - 1, glConfig.vidHeight - 1, 4);
            SetWindowPos((HWND)(uintptr_t)g_wv[2], NULL, 0, 0, glConfig.vidWidth, glConfig.vidHeight, 4);
            glw_state.cdsFullscreen = 1; glConfig.isFullscreen = 1;
        }
    } else if (glw_state.cdsFullscreen) {
        RECT rect;
        int width, height;
        glw_state.cdsFullscreen = 0; glConfig.isFullscreen = 0;
        SetWindowLongA((HWND)(uintptr_t)g_wv[2], GWL_EXSTYLE, 0);
        SetWindowLongA((HWND)(uintptr_t)g_wv[2], GWL_STYLE, 0x10c80000);
        ChangeDisplaySettingsA(NULL, 0);
        rect.left = rect.top = 0; rect.right = glConfig.vidWidth; rect.bottom = glConfig.vidHeight;
        AdjustWindowRect(&rect, 0x90c80000u, FALSE);
        width = rect.right - rect.left; height = rect.bottom - rect.top;
        SetWindowPos((HWND)(uintptr_t)g_wv[2], NULL, 0, 0, width - 1, height - 1, 4);
        SetWindowPos((HWND)(uintptr_t)g_wv[2], NULL, 0, 0, width, height, 4);
    }
    glimpCurrentFrequency();
    IN_ChangeResolution();
    return 1;
}

int GLW_SetMode(const char *driver, int modeIndex, int color, int fullscreen)
{
    static const char warning[] =
        "It is highly unlikely that a correct\nwindowed display can be initialized with\nthe current desktop display depth.  Select\n'OK' to try anyway.  Press 'Cancel' if you\nhave a 3Dfx Voodoo, Voodoo-2, or Voodoo Rush\n3D accelerator installed, or if you otherwise\nwish to quit.";
    HDC desktopDC;
    DEVMODEA mode, alternate;
    LONG result;
    int index, found;
    ri.Printf(0, "...setting mode %d:", modeIndex);
    if (modeIndex < -1 || modeIndex >= g_NumDeviceModes) { ri.Printf(0, " invalid mode\n"); return 2; }
    if (modeIndex == -1) modeIndex = 0;
    glConfig.vidWidth = g_ValidResolutions[modeIndex][0];
    glConfig.vidHeight = g_ValidResolutions[modeIndex][1];
    glConfig.windowAspect = 1.0f;
    ri.Printf(0, " %d %d %s\n", glConfig.vidWidth, glConfig.vidHeight, fullscreen ? "FS" : "W");
    desktopDC = GetDC(GetDesktopWindow());
    glw_state.desktopBitsPixel = GetDeviceCaps(desktopDC, BITSPIXEL);
    glw_state.desktopWidth = GetDeviceCaps(desktopDC, HORZRES);
    glw_state.desktopHeight = GetDeviceCaps(desktopDC, VERTRES);
    ReleaseDC(GetDesktopWindow(), desktopDC);
    if (glConfig.driverType == 2) {
        ri.Cvar_Set("r_stipplelines", "0"); r_stipplelines->modified = 0;
    }
    if (glConfig.driverType != 2 && (glw_state.desktopBitsPixel < 15 || glw_state.desktopBitsPixel == 24)) {
        if (color == 0 || (!fullscreen && color >= 15)) {
            if (MessageBoxA(NULL, warning, "Low Desktop Color Depth", 0x31) != IDOK) return 2;
        } else if (!fullscreen && color < 15) goto windowed;
    }
    if (!fullscreen) {
windowed:
        if (glw_state.cdsFullscreen) ChangeDisplaySettingsA(NULL, 0);
        glw_state.cdsFullscreen = 0;
        if (!GLW_CreateWindow(driver, glConfig.vidWidth, glConfig.vidHeight, color, 0)) return 2;
    } else {
        glimpDisplayMode(&mode);
        if (!color) ri.Printf(0, "...using desktop display depth of %d\n", glw_state.desktopBitsPixel);
        else if (glw_state.allowdisplaydepthchange) {
            mode.dmFields |= DM_BITSPERPEL; mode.dmBitsPerPel = (DWORD)color;
            ri.Printf(0, "...using colorsbits of %d\n", color);
        } else ri.Printf(0, "WARNING:...changing depth not supported on Win95 < pre-OSR 2.x\n");
        if (glw_state.cdsFullscreen) {
            ri.Printf(0, "...already fullscreen, avoiding redundant CDS\n");
            if (!GLW_CreateWindow(driver, glConfig.vidWidth, glConfig.vidHeight, color, 1)) {
                ri.Printf(0, "...restoring display settings\n"); ChangeDisplaySettingsA(NULL, 0); return 2;
            }
        } else {
            ri.Printf(0, "...calling CDS: ");
            result = ChangeDisplaySettingsA(&mode, CDS_FULLSCREEN);
            if (result == DISP_CHANGE_SUCCESSFUL) ri.Printf(0, "ok\n");
            else {
                ri.Printf(0, "failed, "); PrintCDSError(result);
                ri.Printf(0, "...trying next higher resolution:");
                index = 0;
                found = 0;
                while (EnumDisplaySettingsA(NULL, (DWORD)index, &alternate)) {
                    if (alternate.dmPelsWidth >= (DWORD)glConfig.vidWidth && alternate.dmPelsHeight >= (DWORD)glConfig.vidHeight && alternate.dmBitsPerPel >= 15) { found = 1; break; }
                    ++index;
                }
                if (found && index != -1) {
                    result = ChangeDisplaySettingsA(&alternate, CDS_FULLSCREEN);
                    if (result == DISP_CHANGE_SUCCESSFUL) goto alternative_ok;
                }
                ri.Printf(0, " failed, "); PrintCDSError(result);
                ri.Printf(0, "...restoring display settings\n"); ChangeDisplaySettingsA(NULL, 0);
                glw_state.cdsFullscreen = 0; glConfig.isFullscreen = 0;
                return GLW_CreateWindow(driver, glConfig.vidWidth, glConfig.vidHeight, color, 0) ? 1 : 2;
alternative_ok:
                ri.Printf(0, " ok\n");
            }
            if (!GLW_CreateWindow(driver, glConfig.vidWidth, glConfig.vidHeight, color, 1)) {
                ri.Printf(0, "...restoring display settings\n"); ChangeDisplaySettingsA(NULL, 0); return 2;
            }
            glw_state.cdsFullscreen = 1;
        }
    }
    glimpCurrentFrequency(); glConfig.isFullscreen = fullscreen;
    return 0;
}

void GLimp_EndFrame(void)
{
    if (r_swapInterval->modified) {
        r_swapInterval->modified = 0;
        if (!glConfig.stereoEnabled && qwglSwapIntervalEXT)
            qwglSwapIntervalEXT(r_swapInterval->integer);
    }
    if (Q_stricmp(r_drawBuffer->string, "GL_FRONT")) {
        if (glConfig.driverType > 0) {
            if (!qwglSwapBuffers(glw_state.hDC))
                ri.Error(0, "GLimp_EndFrame() - SwapBuffers() failed!\n");
        } else {
            SwapBuffers(glw_state.hDC);
        }
    }
    QGL_EnableLogging(r_logFile->integer);
}

void GLimp_Shutdown(void)
{
    if (!qwglMakeCurrent) return;
    ri.Printf(0, "Shutting down OpenGL subsystem\n");
    WG_RestoreGamma();
    if (qwglMakeCurrent)
        ri.Printf(0, "...wglMakeCurrent( NULL, NULL ): %s\n", qwglMakeCurrent(NULL, NULL) ? "success" : "failed");
    if (glw_state.hGLRC) {
        BOOL ok = qwglDeleteContext(glw_state.hGLRC);
        ri.Printf(0, "...deleting GL context: %s\n", ok ? "success" : "failed");
        glw_state.hGLRC = 0;
    }
    if (glw_state.hDC) {
        int ok = ReleaseDC((HWND)(uintptr_t)g_wv[2], glw_state.hDC);
        ri.Printf(0, "...releasing DC: %s\n", ok ? "success" : "failed");
        glw_state.hDC = 0;
    }
    if (g_wv[2]) {
        ri.Printf(0, "...destroying window\n");
        ShowWindow((HWND)(uintptr_t)g_wv[2], SW_HIDE);
        DestroyWindow((HWND)(uintptr_t)g_wv[2]);
        g_wv[2] = 0;
        glw_state.pixelFormatSet = 0;
    }
    if (glw_state.log_fp) {
        fclose(glw_state.log_fp);
        glw_state.log_fp = 0;
    }
    if (glw_state.cdsFullscreen) {
        ri.Printf(0, "...resetting display\n");
        ChangeDisplaySettingsA(NULL, 0);
        glw_state.cdsFullscreen = 0;
    }
    QGL_Shutdown();
    memset(&glConfig, 0, sizeof(glConfig));
    memset(&glState, 0, sizeof(glState));
}

void GLimp_LogComment(const char *comment)
{
    if (glw_state.log_fp)
        fprintf(glw_state.log_fp, "%s", comment);
}
