/*
** compat_msvc.h: the MSVC spellings hazardkdrive's code uses, for gcc and clang.
**
** The waf build force-includes it (-include) in the engine, renderer and
** uilib sources. MSVC builds never see it.
*/
#ifndef COMPAT_MSVC_H
#define COMPAT_MSVC_H

#ifndef _MSC_VER

#include <strings.h>

// calling conventions: the code is 32-bit x86, where cdecl is the default;
// the __stdcall ones are GL function pointers, which are cdecl off Windows
#define __cdecl
#define __stdcall
#define __fastcall

#define __forceinline inline __attribute__((always_inline))

// __declspec(noinline), __declspec(dllexport), __declspec(dllimport)
#define __declspec( x ) COMPAT_DECLSPEC_##x
#define COMPAT_DECLSPEC_noinline __attribute__((noinline))
#define COMPAT_DECLSPEC_dllexport __attribute__((visibility("default")))
#define COMPAT_DECLSPEC_dllimport

#define _stricmp strcasecmp
#define _strnicmp strncasecmp
#define _vsnprintf vsnprintf

#endif // !_MSC_VER

#endif // COMPAT_MSVC_H
