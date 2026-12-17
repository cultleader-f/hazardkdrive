/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

/*
** win_types.h: <windows.h> on Windows; elsewhere, the Win32 type
** names the renderer's wgl declarations use (win_qgl.c and
** win_glimp_extensions.c), so the files build unchanged. The SDL build never
** sets the qwgl pointers.
*/
#ifndef WIN_TYPES_H
#define WIN_TYPES_H

#ifdef _WIN32
#include <windows.h>
#else

#include <stdint.h>

#define WINAPI
#define CONST const
#define VOID void

typedef int BOOL;
typedef unsigned int UINT;
typedef uint32_t DWORD;
typedef float FLOAT;
typedef uint32_t COLORREF;
typedef void *LPVOID;
typedef const char *LPCSTR;
typedef void *HANDLE;
typedef void *HDC;
typedef void *HGLRC;
typedef void *HWND;
typedef void *HMODULE;
typedef void *HINSTANCE;
typedef int ( *PROC )( void );

typedef struct tagPIXELFORMATDESCRIPTOR PIXELFORMATDESCRIPTOR, *LPPIXELFORMATDESCRIPTOR;
typedef struct tagLAYERPLANEDESCRIPTOR LAYERPLANEDESCRIPTOR, *LPLAYERPLANEDESCRIPTOR;
typedef struct _GLYPHMETRICSFLOAT GLYPHMETRICSFLOAT, *LPGLYPHMETRICSFLOAT;

#endif // _WIN32

#endif // WIN_TYPES_H
