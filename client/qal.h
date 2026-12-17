/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

// qal.h -- OpenAL, loaded at run time
//
// hazardkdrive does not link against OpenAL: QAL_Init loads the library (by
// default OpenAL32.dll, OpenAL Soft shipped next to the exe) and fetches
// each function into the qal* pointers below. Without the library the
// sound falls back to the platform's own output.

#ifndef __QAL_H__
#define __QAL_H__

#define AL_NO_PROTOTYPES
#define ALC_NO_PROTOTYPES
#include <AL/al.h>
#include <AL/alc.h>
#include <AL/alext.h>

extern LPALENABLE               qalEnable;
extern LPALDISABLE              qalDisable;
extern LPALISENABLED            qalIsEnabled;
extern LPALGETSTRING            qalGetString;
extern LPALGETINTEGER           qalGetInteger;
extern LPALGETERROR             qalGetError;
extern LPALISEXTENSIONPRESENT   qalIsExtensionPresent;
extern LPALGETPROCADDRESS       qalGetProcAddress;
extern LPALGETENUMVALUE         qalGetEnumValue;
extern LPALDISTANCEMODEL        qalDistanceModel;
extern LPALDOPPLERFACTOR        qalDopplerFactor;
extern LPALSPEEDOFSOUND         qalSpeedOfSound;
extern LPALLISTENERF            qalListenerf;
extern LPALLISTENER3F           qalListener3f;
extern LPALLISTENERFV           qalListenerfv;
extern LPALGENSOURCES           qalGenSources;
extern LPALDELETESOURCES        qalDeleteSources;
extern LPALISSOURCE             qalIsSource;
extern LPALSOURCEF              qalSourcef;
extern LPALSOURCE3F             qalSource3f;
extern LPALSOURCE3I             qalSource3i;
extern LPALSOURCEFV             qalSourcefv;
extern LPALSOURCEI              qalSourcei;
extern LPALGETSOURCEF           qalGetSourcef;
extern LPALGETSOURCEI           qalGetSourcei;
extern LPALSOURCEPLAY           qalSourcePlay;
extern LPALSOURCESTOP           qalSourceStop;
extern LPALSOURCEREWIND         qalSourceRewind;
extern LPALSOURCEPAUSE          qalSourcePause;
extern LPALSOURCEQUEUEBUFFERS   qalSourceQueueBuffers;
extern LPALSOURCEUNQUEUEBUFFERS qalSourceUnqueueBuffers;
extern LPALGENBUFFERS           qalGenBuffers;
extern LPALDELETEBUFFERS        qalDeleteBuffers;
extern LPALISBUFFER             qalIsBuffer;
extern LPALBUFFERDATA           qalBufferData;

extern LPALCCREATECONTEXT       qalcCreateContext;
extern LPALCMAKECONTEXTCURRENT  qalcMakeContextCurrent;
extern LPALCPROCESSCONTEXT      qalcProcessContext;
extern LPALCSUSPENDCONTEXT      qalcSuspendContext;
extern LPALCDESTROYCONTEXT      qalcDestroyContext;
extern LPALCGETCURRENTCONTEXT   qalcGetCurrentContext;
extern LPALCGETCONTEXTSDEVICE   qalcGetContextsDevice;
extern LPALCOPENDEVICE          qalcOpenDevice;
extern LPALCCLOSEDEVICE         qalcCloseDevice;
extern LPALCGETERROR            qalcGetError;
extern LPALCISEXTENSIONPRESENT  qalcIsExtensionPresent;
extern LPALCGETPROCADDRESS      qalcGetProcAddress;
extern LPALCGETSTRING           qalcGetString;
extern LPALCGETINTEGERV         qalcGetIntegerv;

// loads the library and every function above; qfalse (and nothing loaded)
// when the library or one of the functions is missing
qboolean QAL_Init( const char *libname );
void QAL_Shutdown( void );

#endif // __QAL_H__
