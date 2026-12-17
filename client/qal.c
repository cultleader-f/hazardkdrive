/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

// qal.c -- loads OpenAL at run time (see qal.h)

#include "../qcommon/q_shared.h"
#include "../qcommon/qcommon.h"
#include "qal.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#define QAL_OpenLibrary( name )      (void *)LoadLibraryA( name )
#define QAL_CloseLibrary( lib )      FreeLibrary( (HMODULE)( lib ))
#define QAL_LibraryProc( lib, name ) (void *)GetProcAddress( (HMODULE)( lib ), name )
#else
#include <dlfcn.h>
#define QAL_OpenLibrary( name )      dlopen( name, RTLD_NOW | RTLD_LOCAL )
#define QAL_CloseLibrary( lib )      dlclose( lib )
#define QAL_LibraryProc( lib, name ) dlsym( lib, name )
#endif

LPALENABLE               qalEnable;
LPALDISABLE              qalDisable;
LPALISENABLED            qalIsEnabled;
LPALGETSTRING            qalGetString;
LPALGETINTEGER           qalGetInteger;
LPALGETERROR             qalGetError;
LPALISEXTENSIONPRESENT   qalIsExtensionPresent;
LPALGETPROCADDRESS       qalGetProcAddress;
LPALGETENUMVALUE         qalGetEnumValue;
LPALDISTANCEMODEL        qalDistanceModel;
LPALDOPPLERFACTOR        qalDopplerFactor;
LPALSPEEDOFSOUND         qalSpeedOfSound;
LPALLISTENERF            qalListenerf;
LPALLISTENER3F           qalListener3f;
LPALLISTENERFV           qalListenerfv;
LPALGENSOURCES           qalGenSources;
LPALDELETESOURCES        qalDeleteSources;
LPALISSOURCE             qalIsSource;
LPALSOURCEF              qalSourcef;
LPALSOURCE3F             qalSource3f;
LPALSOURCE3I             qalSource3i;
LPALSOURCEFV             qalSourcefv;
LPALSOURCEI              qalSourcei;
LPALGETSOURCEF           qalGetSourcef;
LPALGETSOURCEI           qalGetSourcei;
LPALSOURCEPLAY           qalSourcePlay;
LPALSOURCESTOP           qalSourceStop;
LPALSOURCEREWIND         qalSourceRewind;
LPALSOURCEPAUSE          qalSourcePause;
LPALSOURCEQUEUEBUFFERS   qalSourceQueueBuffers;
LPALSOURCEUNQUEUEBUFFERS qalSourceUnqueueBuffers;
LPALGENBUFFERS           qalGenBuffers;
LPALDELETEBUFFERS        qalDeleteBuffers;
LPALISBUFFER             qalIsBuffer;
LPALBUFFERDATA           qalBufferData;

LPALCCREATECONTEXT       qalcCreateContext;
LPALCMAKECONTEXTCURRENT  qalcMakeContextCurrent;
LPALCPROCESSCONTEXT      qalcProcessContext;
LPALCSUSPENDCONTEXT      qalcSuspendContext;
LPALCDESTROYCONTEXT      qalcDestroyContext;
LPALCGETCURRENTCONTEXT   qalcGetCurrentContext;
LPALCGETCONTEXTSDEVICE   qalcGetContextsDevice;
LPALCOPENDEVICE          qalcOpenDevice;
LPALCCLOSEDEVICE         qalcCloseDevice;
LPALCGETERROR            qalcGetError;
LPALCISEXTENSIONPRESENT  qalcIsExtensionPresent;
LPALCGETPROCADDRESS      qalcGetProcAddress;
LPALCGETSTRING           qalcGetString;
LPALCGETINTEGERV         qalcGetIntegerv;

typedef struct
{
	const char *name;
	void       **proc;
} qalProc_t;

#define QAL_PROC( name ) { #name, (void **)&q ## name }

static const qalProc_t qalProcs[] =
{
	QAL_PROC( alEnable ),
	QAL_PROC( alDisable ),
	QAL_PROC( alIsEnabled ),
	QAL_PROC( alGetString ),
	QAL_PROC( alGetInteger ),
	QAL_PROC( alGetError ),
	QAL_PROC( alIsExtensionPresent ),
	QAL_PROC( alGetProcAddress ),
	QAL_PROC( alGetEnumValue ),
	QAL_PROC( alDistanceModel ),
	QAL_PROC( alDopplerFactor ),
	QAL_PROC( alSpeedOfSound ),
	QAL_PROC( alListenerf ),
	QAL_PROC( alListener3f ),
	QAL_PROC( alListenerfv ),
	QAL_PROC( alGenSources ),
	QAL_PROC( alDeleteSources ),
	QAL_PROC( alIsSource ),
	QAL_PROC( alSourcef ),
	QAL_PROC( alSource3f ),
	QAL_PROC( alSource3i ),
	QAL_PROC( alSourcefv ),
	QAL_PROC( alSourcei ),
	QAL_PROC( alGetSourcef ),
	QAL_PROC( alGetSourcei ),
	QAL_PROC( alSourcePlay ),
	QAL_PROC( alSourceStop ),
	QAL_PROC( alSourceRewind ),
	QAL_PROC( alSourcePause ),
	QAL_PROC( alSourceQueueBuffers ),
	QAL_PROC( alSourceUnqueueBuffers ),
	QAL_PROC( alGenBuffers ),
	QAL_PROC( alDeleteBuffers ),
	QAL_PROC( alIsBuffer ),
	QAL_PROC( alBufferData ),

	QAL_PROC( alcCreateContext ),
	QAL_PROC( alcMakeContextCurrent ),
	QAL_PROC( alcProcessContext ),
	QAL_PROC( alcSuspendContext ),
	QAL_PROC( alcDestroyContext ),
	QAL_PROC( alcGetCurrentContext ),
	QAL_PROC( alcGetContextsDevice ),
	QAL_PROC( alcOpenDevice ),
	QAL_PROC( alcCloseDevice ),
	QAL_PROC( alcGetError ),
	QAL_PROC( alcIsExtensionPresent ),
	QAL_PROC( alcGetProcAddress ),
	QAL_PROC( alcGetString ),
	QAL_PROC( alcGetIntegerv ),
};

#define NUM_QAL_PROCS ( sizeof( qalProcs ) / sizeof( qalProcs[0] ))

static void *qalLibrary;

static void QAL_ClearProcs( void )
{
	int i;

	for( i = 0; i < (int)NUM_QAL_PROCS; i++ )
	{
		*qalProcs[i].proc = NULL;
	}
}

/*
=================
QAL_Init
=================
*/
qboolean QAL_Init( const char *libname )
{
	int i;

	if( qalLibrary )
	{
		return qtrue;
	}

	qalLibrary = QAL_OpenLibrary( libname );
	if( !qalLibrary )
	{
		Com_Printf( "OpenAL: %s not found\n", libname );
		return qfalse;
	}

	for( i = 0; i < (int)NUM_QAL_PROCS; i++ )
	{
		*qalProcs[i].proc = QAL_LibraryProc( qalLibrary, qalProcs[i].name );
		if( !*qalProcs[i].proc )
		{
			Com_Printf( "OpenAL: %s has no %s\n", libname, qalProcs[i].name );
			QAL_Shutdown();
			return qfalse;
		}
	}

	return qtrue;
}

/*
=================
QAL_Shutdown
=================
*/
void QAL_Shutdown( void )
{
	if( qalLibrary )
	{
		QAL_CloseLibrary( qalLibrary );
		qalLibrary = NULL;
	}
	QAL_ClearProcs();
}
