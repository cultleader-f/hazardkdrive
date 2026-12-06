/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/


/* First independently testable portion of the Alice Win32 GL implementation.
 * The assembly checks the device-mode count, even though it indexes the
 * separate, deduplicated resolution array. Preserve that behavior. */
#include <Windows.h>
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

int GLW_GetModeInfo(int *width, int *height, float *aspect, int mode)
{
    if (mode < -1 || mode >= g_NumDeviceModes)
        return 0;
    if (mode == -1)
        mode = 0;
    *width = g_ValidResolutions[mode][0];
    *height = g_ValidResolutions[mode][1];
    *aspect = 1.0f;
    return 1;
}
