/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

/* the Win32 build; with USE_SDL sdl_glimp.c replaces this file */
#ifndef USE_SDL
#include <Windows.h>
#include <stdint.h>
#include "tr_local.h"
#include "../win32/glw_win.h"

void (*glimpRenderThread)(void);
HANDLE renderThreadHandle, renderCommandsEvent;
HANDLE renderCompletedEvent, renderActiveEvent;
DWORD renderThreadId;

/* Private state of the original win_glimp object. Externally visible in this
 * draft so the original assembly oracle can use the same test fixture. */
void *glimpSmpData;
int glimpWglErrors;

int GLimp_RenderThreadWrapper(void)
{
    glimpRenderThread();
    return qwglMakeCurrent(glw_state.hDC, NULL);
}

int GLimp_SpawnRenderThread(void (*thread)(void))
{
    union
    {
        int(__cdecl *original)(void);
        LPTHREAD_START_ROUTINE windows;
    } entry;
    renderCommandsEvent = CreateEventA(NULL, TRUE, FALSE, NULL);
    renderCompletedEvent = CreateEventA(NULL, TRUE, FALSE, NULL);
    renderActiveEvent = CreateEventA(NULL, TRUE, FALSE, NULL);
    glimpRenderThread = thread;
    entry.original = GLimp_RenderThreadWrapper;
    renderThreadHandle = CreateThread(NULL, 0, entry.windows, NULL, 0, &renderThreadId);
    return renderThreadHandle != NULL;
}

/* The original passes the device context even while releasing the context. */
void *GLimp_RendererSleep(void)
{
    void *data;
    if (!qwglMakeCurrent(glw_state.hDC, NULL))
        ++glimpWglErrors;
    ResetEvent(renderActiveEvent);
    SetEvent(renderCompletedEvent);
    WaitForSingleObject(renderCommandsEvent, INFINITE);
    if (!qwglMakeCurrent(glw_state.hDC, glw_state.hGLRC))
        ++glimpWglErrors;
    ResetEvent(renderCompletedEvent);
    ResetEvent(renderCommandsEvent);
    data = glimpSmpData;
    SetEvent(renderActiveEvent);
    return data;
}

void GLimp_FrontEndSleep(void)
{
    WaitForSingleObject(renderCompletedEvent, INFINITE);
    if (!qwglMakeCurrent(glw_state.hDC, glw_state.hGLRC))
        ++glimpWglErrors;
}

void GLimp_WakeRenderer(void *data)
{
    glimpSmpData = data;
    if (!qwglMakeCurrent(glw_state.hDC, NULL))
        ++glimpWglErrors;
    SetEvent(renderCommandsEvent);
    WaitForSingleObject(renderActiveEvent, INFINITE);
}

#else
/* keeps the translation unit from being empty */
typedef int win_glimp_thread_unused_t;
#endif
