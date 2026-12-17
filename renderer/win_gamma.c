/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

#include <stdint.h>
#include <string.h>
#include "tr_local.h"
#include "tr_public.h"

#ifdef _WIN32
#include <windows.h>
#include "../win32/glw_win.h"


#define HIBYTE16(value) ((uint8_t)((value) >> 8))

static uint16_t oldHardwareGamma[3][256];

/* Public state from the original Win32 gamma object. */
int g_bIsBigSuspended = 0;
int g_ResumeCounter = 0;

void __cdecl WG_CheckHardwareGamma(void)
{
    qboolean *hardwareGamma=&glConfig.deviceSupportsGamma;
    HWND window;
    HDC dc;

    *hardwareGamma=0;
    if(qwglSetDeviceGammaRamp3DFX){
        *hardwareGamma=1;
        window=GetDesktopWindow();
        dc=GetDC(window);
        *hardwareGamma=qwglGetDeviceGammaRamp3DFX(dc,oldHardwareGamma);
        ReleaseDC(GetDesktopWindow(),dc);
        return;
    }
    if(glConfig.driverType==GLDRV_STANDALONE || r_ignorehwgamma->integer!=0)return;

    window=GetDesktopWindow();
    dc=GetDC(window);
    *hardwareGamma=GetDeviceGammaRamp(dc,oldHardwareGamma);
    ReleaseDC(GetDesktopWindow(),dc);
    if(!*hardwareGamma)return;

    if(HIBYTE16(oldHardwareGamma[0][255])<=HIBYTE16(oldHardwareGamma[0][0]) ||
       HIBYTE16(oldHardwareGamma[1][255])<=HIBYTE16(oldHardwareGamma[1][0]) ||
       HIBYTE16(oldHardwareGamma[2][255])<=HIBYTE16(oldHardwareGamma[2][0])){
        *hardwareGamma=0;
        ri.Printf(3,"WARNING: device has broken gamma support, generated gamma.dat\n");
    }
    if(HIBYTE16(oldHardwareGamma[0][181])==0xff){
        int i;
        ri.Printf(3,"WARNING: suspicious gamma tables, using linear ramp for restoration\n");
        for(i=0;i<255;i++){
            uint16_t v=(uint16_t)(i<<8);
            oldHardwareGamma[0][i]=v;
            oldHardwareGamma[1][i]=v;
            oldHardwareGamma[2][i]=v;
        }
    }
    if(*hardwareGamma && r_overBrightBits->integer!=0)qglTextureEnvCombineExists=0;
}

void __cdecl GLimp_SetGamma(const unsigned char *red,const unsigned char *green,const unsigned char *blue)
{
    uint16_t ramp[3][256];
    int i;
    if(glConfig.deviceSupportsGamma==0 || r_ignorehwgamma->integer!=0 || !glw_state.hDC)return;
    for(i=0;i<256;i++){
        ramp[0][i]=(uint16_t)(red[i]*0x101u);
        ramp[1][i]=(uint16_t)(green[i]*0x101u);
        ramp[2][i]=(uint16_t)(blue[i]*0x101u);
    }
    if(qwglSetDeviceGammaRamp3DFX)qwglSetDeviceGammaRamp3DFX(glw_state.hDC,ramp);
    else SetDeviceGammaRamp(glw_state.hDC,ramp);
}

void __cdecl GLimp_BigSuspend(void){}
void __cdecl GLimp_BigResume(void){}
void __cdecl GLimp_Suspend(void){}
void __cdecl GLimp_Resume(void){}

void __cdecl WG_RestoreGamma(void)
{
    HDC dc;
    HWND window;
    if(glConfig.deviceSupportsGamma==0)return;
    if(qwglSetDeviceGammaRamp3DFX){
        qwglSetDeviceGammaRamp3DFX(glw_state.hDC,oldHardwareGamma);
        return;
    }
    window=GetDesktopWindow();
    dc=GetDC(window);
    SetDeviceGammaRamp(dc,oldHardwareGamma);
    ReleaseDC(GetDesktopWindow(),dc);
}

#else
/* no desktop gamma ramp off Windows (SDL3 has none), so the device
 * reports no hardware gamma and r_gamma and overbright go into the textures,
 * as id Tech 3 does without a gamma ramp. */
int g_bIsBigSuspended = 0;
int g_ResumeCounter = 0;

void __cdecl WG_CheckHardwareGamma(void) { glConfig.deviceSupportsGamma = 0; }
void __cdecl GLimp_SetGamma(const unsigned char *red,const unsigned char *green,const unsigned char *blue)
{
    (void)red; (void)green; (void)blue;
}
void __cdecl GLimp_BigSuspend(void){}
void __cdecl GLimp_BigResume(void){}
void __cdecl GLimp_Suspend(void){}
void __cdecl GLimp_Resume(void){}
void __cdecl WG_RestoreGamma(void){}
#endif
