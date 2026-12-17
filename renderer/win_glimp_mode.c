/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

/* the Win32 build; with USE_SDL sdl_glimp.c replaces this file */
#ifndef USE_SDL
/* First independently testable portion of the Alice Win32 GL implementation.
 * The original checks r_mode against the device-mode count (every mode at
 * every refresh rate and depth) while indexing the shorter, deduplicated
 * resolution array, so a high r_mode read an empty entry (a 0x0 window);
 * engine checks against the resolution count (GLW_ModeResolution). It also
 * turned r_mode -1 into mode 0; it gives -1 Quake 3's meaning,
 * r_customwidth x r_customheight. */
#include <Windows.h>
#include <string.h>
#include "tr_public.h"
#include "tr_local.h"
#include "../win32/glw_win.h"
typedef char glimp_devmode_size[(sizeof(DEVMODEA) == 0x9c) ? 1 : -1];
int g_NumDeviceModes, g_NumValidRes;
DEVMODEA g_DeviceModes[1024];
int g_ValidResolutions[1024][2];
glwstate_t glw_state;
cvar_t *r_allowSoftwareGL, *r_maskMinidriver;

void GLW_GetValidModes(void)
{
    DEVMODEA current;
    int i, j;
    BOOL ok = EnumDisplaySettingsA(NULL, (DWORD)g_NumDeviceModes, &g_DeviceModes[g_NumDeviceModes]);
    while (ok) {
        ++g_NumDeviceModes;
        if (g_NumDeviceModes >= 1024) break;
        ok = EnumDisplaySettingsA(NULL, (DWORD)g_NumDeviceModes, &g_DeviceModes[g_NumDeviceModes]);
    }
    EnumDisplaySettingsA(NULL, ENUM_CURRENT_SETTINGS, &current);
    for (i = 0; i < g_NumDeviceModes; ++i) {
        int width = (int)g_DeviceModes[i].dmPelsWidth;
        int height = (int)g_DeviceModes[i].dmPelsHeight;
        if (width < 640 || height < 480) continue;
        for (j = 0; j < g_NumValidRes; ++j)
            if (g_ValidResolutions[j][0] == width && g_ValidResolutions[j][1] == height) break;
        if (j == g_NumValidRes) {
            g_ValidResolutions[j][0] = width;
            g_ValidResolutions[j][1] = height;
            ++g_NumValidRes;
        }
    }
}

/* whether the menus list r_mode's resolution `mode`. When the
 * display offers more than one refresh rate, only the resolutions it offers
 * at its current rate are listed; r_mode's numbering stays the full list's,
 * so configs keep their resolution. */
int GLW_ModeListed(int mode)
{
    DEVMODEA current;
    int i, multipleRates = 0;

    if (mode < 0 || mode >= g_NumValidRes)
        return 0;
    memset(&current, 0, sizeof(current));
    current.dmSize = sizeof(current);
    if (!EnumDisplaySettingsA(NULL, ENUM_CURRENT_SETTINGS, &current) || current.dmDisplayFrequency <= 1)
        return 1; /* 0 and 1 are the hardware's default rate: no filter */
    for (i = 0; i < g_NumDeviceModes; ++i) {
        DWORD rate = g_DeviceModes[i].dmDisplayFrequency;
        if (rate > 1 && rate != current.dmDisplayFrequency) {
            multipleRates = 1;
            break;
        }
    }
    if (!multipleRates)
        return 1;
    for (i = 0; i < g_NumDeviceModes; ++i) {
        if ((int)g_DeviceModes[i].dmPelsWidth == g_ValidResolutions[mode][0] &&
            (int)g_DeviceModes[i].dmPelsHeight == g_ValidResolutions[mode][1] &&
            g_DeviceModes[i].dmDisplayFrequency == current.dmDisplayFrequency)
            return 1;
    }
    return 0;
}

/* r_mode's resolution: -1 is r_customwidth x r_customheight,
 * 0 and up index GLW_GetValidModes' resolutions. 0 if there is none. */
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
    if (mode < 0 || mode >= g_NumValidRes)
        return 0;
    *width = g_ValidResolutions[mode][0];
    *height = g_ValidResolutions[mode][1];
    return 1;
}

int GLW_GetModeInfo(int *width, int *height, float *aspect, int mode)
{
    if (!GLW_ModeResolution(mode, width, height))
        return 0;
    *aspect = 1.0f;
    return 1;
}

#else
/* keeps the translation unit from being empty */
typedef int win_glimp_mode_unused_t;
#endif
