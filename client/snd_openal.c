/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

// snd_openal.c -- OpenAL output
//
// With s_milesdriver openal the mixer's output goes to the OpenAL device
// instead of the platform's (DirectSound on Windows); without the library,
// or when the device cannot be opened, the platform output is used as
// before, as with s_milesdriver software. s_speaker_type picks HRTF or the
// speaker layout when the device opens.
//
// The mixer keeps working as it always has: it paints into dma.buffer, a
// ring of 16-bit stereo samples. What OpenAL changes is how the painted
// samples reach the device. A DirectSound buffer is read in place by the
// hardware, so the mixer could repaint samples it had painted a frame before
// until they were played. An OpenAL stream takes samples by copy in queued
// buffers, which cannot be changed once queued. So here every painted sample
// is queued at once, and the mixer is told to go on painting from the end
// of what is queued (S_AL_StreamTimes), never over it.
//
// World sounds (s_alSources 1, the default) are not mixed: each one plays
// on an OpenAL source of its own, placed around the listener, so OpenAL
// can render it in 3D (HRTF on headphones) and give it the room's reverb.
// snd_dma.c keeps the channels as before and decides which go here
// (S_AL_UpdateWorld): the menus' sounds, the music and the movies stay in
// the mix. The volume is computed as the mixer does (distance falloff, the
// sound's volume, s_volume, the fade); OpenAL only places it, so its own
// distance model is off.
//
// The output follows the system's default device, and moves to another one
// when its own is lost (headphones connected or disconnected): see
// S_AL_CheckDevice.

#include "snd_local.h"
#include "qal.h"
#include <AL/efx.h>
#include <AL/efx-presets.h>

#define AL_STREAM_RATE       22050      // the rate the sounds are loaded at

// s_alDriver's default: OpenAL Soft's library, or the system's on Linux
#ifdef _WIN32
#define ALDRIVER_DEFAULT     "OpenAL32.dll"
#else
#define ALDRIVER_DEFAULT     "libopenal.so.1"
#endif
#define AL_RING_FRAMES       16384      // dma.buffer, in stereo frames
#define AL_NUM_BUFFERS       64
#define AL_MIN_SUBMIT_FRAMES 256        // ~12 ms: smaller paints wait for the next frame

extern cvar_t *s_milesdriver;
extern cvar_t *s_speaker_type;
cvar_t *s_alDriver;
cvar_t *s_alDevice;

static qboolean   al_active;
static char       al_failure[128];      // why OpenAL is not the output, for s_info
static ALCdevice  *al_device;
static ALCcontext *al_context;
static ALuint     al_source;
static ALuint     al_buffers[AL_NUM_BUFFERS];

// buffers queued on the source, oldest first, and their sizes in frames
static ALuint al_queue[AL_NUM_BUFFERS];
static int    al_queueFrames[AL_NUM_BUFFERS];
static int    al_queueHead, al_queueCount;

// buffers free for queueing
static ALuint al_free[AL_NUM_BUFFERS];
static int    al_numFree;

static int    al_queuedEnd;             // frames queued since the start
static int    al_playedFrames;          // frames of the unqueued (played) buffers

static short  al_ring[AL_RING_FRAMES * 2];
static short  al_submit[AL_RING_FRAMES * 2];

// ---------------------------------------------------------------------------
// world sound sources

#define AL_MAX_SOURCES 128

typedef enum
{
	SRC_FREE,
	SRC_CHANNEL,    // plays s_channels[channel]
	SRC_LOOP,       // a looping sound, matched again every frame
	SRC_FINISHING   // its channel ended or was reused: plays out, then free
} alSrcOwner_t;

typedef struct
{
	ALuint       source;
	alSrcOwner_t owner;
	int          channel;
	sfx_t        *sfx;
	vec3_t       origin;    // loops: where it was last frame, for matching
	qboolean     matched;   // loops: found again this frame
	qboolean     repeats;   // never ends by itself
} alSrc_t;

static alSrc_t al_srcs[AL_MAX_SOURCES];
static int     al_numSrcs;
static int     al_channelSrc[MAX_CHANNELS];     // index in al_srcs, or -1
static qboolean al_sourcesWereOn;
static LPALBUFFERIV al_bufferiv;                // for AL_SOFT_loop_points, NULL without it

cvar_t *s_alSources;

// ---------------------------------------------------------------------------
// following the output device

#define AL_SWITCH_DELAY 250     // msec the default device must stay the same before moving to it
#define AL_RETRY_DELAY  1000    // msec between tries when the device is lost and no other opens

// AL_SOFTX_hold_on_disconnect, not in OpenAL Soft's installed headers
#ifndef AL_STOP_SOURCES_ON_DISCONNECT_SOFT
#define AL_STOP_SOURCES_ON_DISCONNECT_SOFT 0x19AB
#endif

static LPALCREOPENDEVICESOFT  al_reopenDevice;  // NULL: the device stays as opened
static LPALCEVENTCONTROLSOFT  al_eventControl;
static LPALCEVENTCALLBACKSOFT al_eventCallback;
static qboolean     al_hasConnected;            // the device can tell it is lost
static qboolean     al_onDefault;               // the default device is open, not s_alDevice's
static qboolean     al_lost;
static volatile int al_defaultChanged;          // set on OpenAL's thread
static qboolean     al_switching;               // the default changed; move at al_switchTime
static int          al_switchTime;

extern sfx_t s_knownSfx[];
extern int   s_numSfx;

// ---------------------------------------------------------------------------
// room reverb (EFX)
//
// fakk2 gave the game's room reverb (S_SetReverb: one of the 26 EAX
// environments and a level) to the Miles EAX provider, which put it on
// every 3D sound: all the game's sounds, the player's own too; only the
// streamed music and dialog were not. Here one reverb effect, loaded with
// OpenAL Soft's preset of the same environment, sits in one effect slot,
// and every world source sends to it. The level is the slot's gain.

static LPALGENEFFECTS                 qalGenEffects;
static LPALDELETEEFFECTS              qalDeleteEffects;
static LPALEFFECTI                    qalEffecti;
static LPALEFFECTF                    qalEffectf;
static LPALEFFECTFV                   qalEffectfv;
static LPALGENAUXILIARYEFFECTSLOTS    qalGenAuxiliaryEffectSlots;
static LPALDELETEAUXILIARYEFFECTSLOTS qalDeleteAuxiliaryEffectSlots;
static LPALAUXILIARYEFFECTSLOTI       qalAuxiliaryEffectSloti;
static LPALAUXILIARYEFFECTSLOTF       qalAuxiliaryEffectSlotf;

static qboolean al_efx;                 // the device has EFX and the effect and slot exist
static qboolean al_eaxReverb;           // the effect is AL_EFFECT_EAXREVERB, else AL_EFFECT_REVERB
static ALuint   al_reverbEffect;
static ALuint   al_reverbSlot;
static int      al_reverbType = -1;     // what the slot holds; -1 nothing
static float    al_reverbLevel;

// in the order of the game's eax_mode_t (snd_dma.c's s_reverbNames)
static const EFXEAXREVERBPROPERTIES al_reverbPresets[] =
{
	EFX_REVERB_PRESET_GENERIC,
	EFX_REVERB_PRESET_PADDEDCELL,
	EFX_REVERB_PRESET_ROOM,
	EFX_REVERB_PRESET_BATHROOM,
	EFX_REVERB_PRESET_LIVINGROOM,
	EFX_REVERB_PRESET_STONEROOM,
	EFX_REVERB_PRESET_AUDITORIUM,
	EFX_REVERB_PRESET_CONCERTHALL,
	EFX_REVERB_PRESET_CAVE,
	EFX_REVERB_PRESET_ARENA,
	EFX_REVERB_PRESET_HANGAR,
	EFX_REVERB_PRESET_CARPETEDHALLWAY,
	EFX_REVERB_PRESET_HALLWAY,
	EFX_REVERB_PRESET_STONECORRIDOR,
	EFX_REVERB_PRESET_ALLEY,
	EFX_REVERB_PRESET_FOREST,
	EFX_REVERB_PRESET_CITY,
	EFX_REVERB_PRESET_MOUNTAINS,
	EFX_REVERB_PRESET_QUARRY,
	EFX_REVERB_PRESET_PLAIN,
	EFX_REVERB_PRESET_PARKINGLOT,
	EFX_REVERB_PRESET_SEWERPIPE,
	EFX_REVERB_PRESET_UNDERWATER,
	EFX_REVERB_PRESET_DRUGGED,
	EFX_REVERB_PRESET_DIZZY,
	EFX_REVERB_PRESET_PSYCHOTIC,
};
#define NUM_REVERB_PRESETS ( sizeof( al_reverbPresets ) / sizeof( al_reverbPresets[0] ))

/*
=================
S_AL_Active
=================
*/
qboolean S_AL_Active( void )
{
	return al_active;
}

static const char *S_AL_ErrorString( ALenum err )
{
	switch( err )
	{
	case AL_NO_ERROR:          return "no error";
	case AL_INVALID_NAME:      return "invalid name";
	case AL_INVALID_ENUM:      return "invalid enum";
	case AL_INVALID_VALUE:     return "invalid value";
	case AL_INVALID_OPERATION: return "invalid operation";
	case AL_OUT_OF_MEMORY:     return "out of memory";
	default:                   return "unknown error";
	}
}

static qboolean S_AL_CheckError( const char *what )
{
	ALenum err = qalGetError();

	if( err != AL_NO_ERROR )
	{
		Com_Printf( "OpenAL: %s: %s\n", what, S_AL_ErrorString( err ));
		return qfalse;
	}
	return qtrue;
}

/*
=================
S_AL_ListDevices

Prints the output devices, the names s_alDevice takes; current, when
given, is marked with a *
=================
*/
static void S_AL_ListDevices( const char *current )
{
	const ALCchar *list;
	ALCenum       which;

	which = qalcIsExtensionPresent( NULL, "ALC_ENUMERATE_ALL_EXT" )
	        ? ALC_ALL_DEVICES_SPECIFIER : ALC_DEVICE_SPECIFIER;
	list = qalcGetString( NULL, which );
	if( !list || !*list )
	{
		Com_Printf( "  (no devices listed)\n" );
		return;
	}

	// a list of strings, ended by an empty one
	for( ; *list; list += strlen( list ) + 1 )
	{
		Com_Printf( "  %c %s\n", ( current && !strcmp( list, current )) ? '*' : ' ', list );
	}
}

/*
=================
S_AL_InitEFX

The reverb effect and its slot; without EFX there is no reverb
=================
*/
static void S_AL_InitEFX( void )
{
	al_efx = qfalse;
	al_reverbType = -1;
	if( !qalcIsExtensionPresent( al_device, ALC_EXT_EFX_NAME ))
	{
		Com_Printf( "OpenAL: no EFX, no reverb\n" );
		return;
	}

	qalGenEffects = (LPALGENEFFECTS)qalGetProcAddress( "alGenEffects" );
	qalDeleteEffects = (LPALDELETEEFFECTS)qalGetProcAddress( "alDeleteEffects" );
	qalEffecti = (LPALEFFECTI)qalGetProcAddress( "alEffecti" );
	qalEffectf = (LPALEFFECTF)qalGetProcAddress( "alEffectf" );
	qalEffectfv = (LPALEFFECTFV)qalGetProcAddress( "alEffectfv" );
	qalGenAuxiliaryEffectSlots = (LPALGENAUXILIARYEFFECTSLOTS)qalGetProcAddress( "alGenAuxiliaryEffectSlots" );
	qalDeleteAuxiliaryEffectSlots = (LPALDELETEAUXILIARYEFFECTSLOTS)qalGetProcAddress( "alDeleteAuxiliaryEffectSlots" );
	qalAuxiliaryEffectSloti = (LPALAUXILIARYEFFECTSLOTI)qalGetProcAddress( "alAuxiliaryEffectSloti" );
	qalAuxiliaryEffectSlotf = (LPALAUXILIARYEFFECTSLOTF)qalGetProcAddress( "alAuxiliaryEffectSlotf" );
	if( !qalGenEffects || !qalDeleteEffects || !qalEffecti || !qalEffectf || !qalEffectfv ||
	    !qalGenAuxiliaryEffectSlots || !qalDeleteAuxiliaryEffectSlots ||
	    !qalAuxiliaryEffectSloti || !qalAuxiliaryEffectSlotf )
	{
		Com_Printf( "OpenAL: EFX functions missing, no reverb\n" );
		return;
	}

	qalGetError();
	qalGenEffects( 1, &al_reverbEffect );
	if( qalGetError() != AL_NO_ERROR )
	{
		Com_Printf( "OpenAL: no effect for the reverb\n" );
		return;
	}
	// EAX reverb has all the presets' parameters; plain reverb most of them
	qalEffecti( al_reverbEffect, AL_EFFECT_TYPE, AL_EFFECT_EAXREVERB );
	al_eaxReverb = ( qalGetError() == AL_NO_ERROR );
	if( !al_eaxReverb )
	{
		qalEffecti( al_reverbEffect, AL_EFFECT_TYPE, AL_EFFECT_REVERB );
	}

	qalGenAuxiliaryEffectSlots( 1, &al_reverbSlot );
	if( qalGetError() != AL_NO_ERROR )
	{
		Com_Printf( "OpenAL: no effect slot for the reverb\n" );
		qalDeleteEffects( 1, &al_reverbEffect );
		al_reverbEffect = 0;
		return;
	}
	al_efx = qtrue;
	Com_Printf( "OpenAL: EFX reverb (%s)\n", al_eaxReverb ? "EAX reverb" : "standard reverb" );
}

static void S_AL_ShutdownEFX( void )
{
	if( !al_efx )
	{
		return;
	}
	qalAuxiliaryEffectSloti( al_reverbSlot, AL_EFFECTSLOT_EFFECT, AL_EFFECT_NULL );
	qalDeleteAuxiliaryEffectSlots( 1, &al_reverbSlot );
	qalDeleteEffects( 1, &al_reverbEffect );
	al_reverbSlot = al_reverbEffect = 0;
	al_efx = qfalse;
	al_reverbType = -1;
	qalGetError();
}

/*
=================
S_AL_LoadReverbPreset
=================
*/
static void S_AL_LoadReverbPreset( const EFXEAXREVERBPROPERTIES *r )
{
	ALuint e = al_reverbEffect;

	if( al_eaxReverb )
	{
		qalEffectf( e, AL_EAXREVERB_DENSITY, r->flDensity );
		qalEffectf( e, AL_EAXREVERB_DIFFUSION, r->flDiffusion );
		qalEffectf( e, AL_EAXREVERB_GAIN, r->flGain );
		qalEffectf( e, AL_EAXREVERB_GAINHF, r->flGainHF );
		qalEffectf( e, AL_EAXREVERB_GAINLF, r->flGainLF );
		qalEffectf( e, AL_EAXREVERB_DECAY_TIME, r->flDecayTime );
		qalEffectf( e, AL_EAXREVERB_DECAY_HFRATIO, r->flDecayHFRatio );
		qalEffectf( e, AL_EAXREVERB_DECAY_LFRATIO, r->flDecayLFRatio );
		qalEffectf( e, AL_EAXREVERB_REFLECTIONS_GAIN, r->flReflectionsGain );
		qalEffectf( e, AL_EAXREVERB_REFLECTIONS_DELAY, r->flReflectionsDelay );
		qalEffectfv( e, AL_EAXREVERB_REFLECTIONS_PAN, r->flReflectionsPan );
		qalEffectf( e, AL_EAXREVERB_LATE_REVERB_GAIN, r->flLateReverbGain );
		qalEffectf( e, AL_EAXREVERB_LATE_REVERB_DELAY, r->flLateReverbDelay );
		qalEffectfv( e, AL_EAXREVERB_LATE_REVERB_PAN, r->flLateReverbPan );
		qalEffectf( e, AL_EAXREVERB_ECHO_TIME, r->flEchoTime );
		qalEffectf( e, AL_EAXREVERB_ECHO_DEPTH, r->flEchoDepth );
		qalEffectf( e, AL_EAXREVERB_MODULATION_TIME, r->flModulationTime );
		qalEffectf( e, AL_EAXREVERB_MODULATION_DEPTH, r->flModulationDepth );
		qalEffectf( e, AL_EAXREVERB_AIR_ABSORPTION_GAINHF, r->flAirAbsorptionGainHF );
		qalEffectf( e, AL_EAXREVERB_HFREFERENCE, r->flHFReference );
		qalEffectf( e, AL_EAXREVERB_LFREFERENCE, r->flLFReference );
		qalEffectf( e, AL_EAXREVERB_ROOM_ROLLOFF_FACTOR, r->flRoomRolloffFactor );
		qalEffecti( e, AL_EAXREVERB_DECAY_HFLIMIT, r->iDecayHFLimit );
	}
	else
	{
		qalEffectf( e, AL_REVERB_DENSITY, r->flDensity );
		qalEffectf( e, AL_REVERB_DIFFUSION, r->flDiffusion );
		qalEffectf( e, AL_REVERB_GAIN, r->flGain );
		qalEffectf( e, AL_REVERB_GAINHF, r->flGainHF );
		qalEffectf( e, AL_REVERB_DECAY_TIME, r->flDecayTime );
		qalEffectf( e, AL_REVERB_DECAY_HFRATIO, r->flDecayHFRatio );
		qalEffectf( e, AL_REVERB_REFLECTIONS_GAIN, r->flReflectionsGain );
		qalEffectf( e, AL_REVERB_REFLECTIONS_DELAY, r->flReflectionsDelay );
		qalEffectf( e, AL_REVERB_LATE_REVERB_GAIN, r->flLateReverbGain );
		qalEffectf( e, AL_REVERB_LATE_REVERB_DELAY, r->flLateReverbDelay );
		qalEffectf( e, AL_REVERB_AIR_ABSORPTION_GAINHF, r->flAirAbsorptionGainHF );
		qalEffectf( e, AL_REVERB_ROOM_ROLLOFF_FACTOR, r->flRoomRolloffFactor );
		qalEffecti( e, AL_REVERB_DECAY_HFLIMIT, r->iDecayHFLimit );
	}
}

/*
=================
S_AL_SetReverb

The room's reverb: an environment (s_reverbNames' order) and a level from 0
to 1; type -1 is none (no room yet, or s_reverb 0)
=================
*/
void S_AL_SetReverb( int type, float level )
{
	if( !al_efx )
	{
		return;
	}
	if( type < 0 || type >= (int)NUM_REVERB_PRESETS || level <= 0.0f )
	{
		type = -1;
	}
	if( level > 1.0f )
	{
		level = 1.0f;
	}
	if( type == al_reverbType && ( type < 0 || level == al_reverbLevel ))
	{
		return;
	}

	qalGetError();
	if( type < 0 )
	{
		qalAuxiliaryEffectSloti( al_reverbSlot, AL_EFFECTSLOT_EFFECT, AL_EFFECT_NULL );
	}
	else
	{
		if( type != al_reverbType )
		{
			S_AL_LoadReverbPreset( &al_reverbPresets[type] );
			// the slot takes a copy of the effect when it is set
			qalAuxiliaryEffectSloti( al_reverbSlot, AL_EFFECTSLOT_EFFECT, al_reverbEffect );
		}
		qalAuxiliaryEffectSlotf( al_reverbSlot, AL_EFFECTSLOT_GAIN, level );
	}
	S_AL_CheckError( "setting the reverb" );
	al_reverbType = type;
	al_reverbLevel = level;
}

/*
=================
S_AL_CreateSources

As many as the device gives, up to AL_MAX_SOURCES
=================
*/
static void S_AL_CreateSources( void )
{
	int i;

	s_alSources = Cvar_Get( "s_alSources", "1", CVAR_ARCHIVE );

	// the volume is the mixer's (S_AL_UpdateWorld): no distance model, no
	// doppler
	qalDistanceModel( AL_NONE );
	qalDopplerFactor( 0.0f );

	al_bufferiv = NULL;
	if( qalIsExtensionPresent( "AL_SOFT_loop_points" ))
	{
		al_bufferiv = (LPALBUFFERIV)qalGetProcAddress( "alBufferiv" );
	}

	Com_Memset( al_srcs, 0, sizeof( al_srcs ));
	for( al_numSrcs = 0; al_numSrcs < AL_MAX_SOURCES; al_numSrcs++ )
	{
		qalGetError();
		qalGenSources( 1, &al_srcs[al_numSrcs].source );
		if( qalGetError() != AL_NO_ERROR )
		{
			break;
		}
		qalSourcei( al_srcs[al_numSrcs].source, AL_SOURCE_RELATIVE, AL_TRUE );
		if( al_efx )
		{
			qalSource3i( al_srcs[al_numSrcs].source, AL_AUXILIARY_SEND_FILTER, al_reverbSlot, 0, AL_FILTER_NULL );
		}
	}
	for( i = 0; i < MAX_CHANNELS; i++ )
	{
		al_channelSrc[i] = -1;
	}
	al_sourcesWereOn = qfalse;
	Com_Printf( "OpenAL: %i sources for world sounds\n", al_numSrcs );
}

/*
=================
S_AL_DeleteSources

The sources and every sound's buffer
=================
*/
static void S_AL_DeleteSources( void )
{
	int i;

	for( i = 0; i < al_numSrcs; i++ )
	{
		qalSourceStop( al_srcs[i].source );
		qalSourcei( al_srcs[i].source, AL_BUFFER, 0 );
		qalDeleteSources( 1, &al_srcs[i].source );
	}
	al_numSrcs = 0;
	Com_Memset( al_srcs, 0, sizeof( al_srcs ));
	for( i = 0; i < MAX_CHANNELS; i++ )
	{
		al_channelSrc[i] = -1;
	}

	for( i = 0; i < s_numSfx; i++ )
	{
		if( s_knownSfx[i].alBuffer )
		{
			qalDeleteBuffers( 1, &s_knownSfx[i].alBuffer );
			s_knownSfx[i].alBuffer = 0;
		}
	}
	qalGetError();
}

/*
=================
S_AL_ShutdownDeviceEvents

Before the library is unloaded: no event may come after this
=================
*/
static void S_AL_ShutdownDeviceEvents( void )
{
	static const ALCenum events[] = { ALC_EVENT_TYPE_DEFAULT_DEVICE_CHANGED_SOFT };

	if( al_eventControl && al_eventCallback )
	{
		al_eventControl( 1, events, ALC_FALSE );
		al_eventCallback( NULL, NULL );
	}
	al_eventControl = NULL;
	al_eventCallback = NULL;
	al_reopenDevice = NULL;
}

/*
=================
S_AL_Shutdown
=================
*/
void S_AL_Shutdown( void )
{
	S_AL_ShutdownDeviceEvents();
	if( al_context )
	{
		S_AL_DeleteSources();
		S_AL_ShutdownEFX();
		if( al_source )
		{
			qalSourceStop( al_source );
			qalSourcei( al_source, AL_BUFFER, 0 );
			qalDeleteSources( 1, &al_source );
			al_source = 0;
		}
		if( al_buffers[0] )
		{
			qalDeleteBuffers( AL_NUM_BUFFERS, al_buffers );
			Com_Memset( al_buffers, 0, sizeof( al_buffers ));
		}
		qalcMakeContextCurrent( NULL );
		qalcDestroyContext( al_context );
		al_context = NULL;
	}
	if( al_device )
	{
		qalcCloseDevice( al_device );
		al_device = NULL;
	}
	if( al_active )
	{
		Com_Memset( &dma, 0, sizeof( dma ));
	}
	al_active = qfalse;
	QAL_Shutdown();
}

/*
=================
S_AL_ContextAttributes

What s_speaker_type asks of the device: 0 normal speakers (stereo), 1
headphones (stereo with HRTF), 3 surround (5.1), 4 quad. HRTF is on only
for headphones, so the choice is the player's, not OpenAL Soft's own
headphone detection. A device without these extensions gets its defaults.
=================
*/
static void S_AL_ContextAttributes( ALCint *attribs )
{
	int     n = 0;
	int     type = s_speaker_type->integer;
	ALCint  mode;

	if( qalcIsExtensionPresent( al_device, "ALC_SOFT_HRTF" ))
	{
		attribs[n++] = ALC_HRTF_SOFT;
		attribs[n++] = ( type == 1 ) ? ALC_TRUE : ALC_FALSE;
	}
	if( qalcIsExtensionPresent( al_device, "ALC_SOFT_output_mode" ))
	{
		switch( type )
		{
		case 1:  mode = ALC_STEREO_HRTF_SOFT; break;
		case 3:  mode = ALC_SURROUND_5_1_SOFT; break;
		case 4:  mode = ALC_QUAD_SOFT; break;
		default: mode = ALC_STEREO_BASIC_SOFT; break;
		}
		attribs[n++] = ALC_OUTPUT_MODE_SOFT;
		attribs[n++] = mode;
	}
	attribs[n] = 0;
}

static const char *S_AL_OutputModeName( ALCint mode )
{
	switch( mode )
	{
	case ALC_MONO_SOFT:          return "mono";
	case ALC_STEREO_SOFT:        return "stereo";
	case ALC_STEREO_BASIC_SOFT:  return "stereo";
	case ALC_STEREO_UHJ_SOFT:    return "stereo (UHJ)";
	case ALC_STEREO_HRTF_SOFT:   return "headphones (HRTF)";
	case ALC_QUAD_SOFT:          return "quad";
	case ALC_SURROUND_5_1_SOFT:  return "5.1 surround";
	case ALC_SURROUND_6_1_SOFT:  return "6.1 surround";
	case ALC_SURROUND_7_1_SOFT:  return "7.1 surround";
	default:                     return "unknown";
	}
}

static const char *S_AL_HrtfStatusName( ALCint status )
{
	switch( status )
	{
	case ALC_HRTF_DISABLED_SOFT:           return "off";
	case ALC_HRTF_ENABLED_SOFT:            return "on";
	case ALC_HRTF_DENIED_SOFT:             return "off, denied by the OpenAL Soft config (alsoft.ini)";
	case ALC_HRTF_REQUIRED_SOFT:           return "on, required by the OpenAL Soft config (alsoft.ini)";
	case ALC_HRTF_HEADPHONES_DETECTED_SOFT: return "on, headphones detected";
	case ALC_HRTF_UNSUPPORTED_FORMAT_SOFT: return "off, the output is not stereo";
	default:                               return "unknown";
	}
}

static const char *S_AL_SpeakerTypeName( int type )
{
	switch( type )
	{
	case 1:  return "headphones";
	case 3:  return "surround";
	case 4:  return "quad";
	default: return "normal";
	}
}

/*
=================
S_AL_SystemEvent

Runs on a thread of OpenAL's: only leaves a note for S_AL_CheckDevice
=================
*/
static void ALC_APIENTRY S_AL_SystemEvent( ALCenum eventType, ALCenum deviceType, ALCdevice *device,
                                           ALCsizei length, const ALCchar *message, void *userParam )
{
	if( eventType == ALC_EVENT_TYPE_DEFAULT_DEVICE_CHANGED_SOFT && deviceType == ALC_PLAYBACK_DEVICE_SOFT )
	{
		al_defaultChanged = 1;
	}
}

/*
=================
S_AL_InitDeviceEvents

Without these extensions the device stays the one opened, until snd_restart
=================
*/
static void S_AL_InitDeviceEvents( void )
{
	static const ALCenum events[] = { ALC_EVENT_TYPE_DEFAULT_DEVICE_CHANGED_SOFT };

	al_reopenDevice = NULL;
	al_eventControl = NULL;
	al_eventCallback = NULL;
	al_hasConnected = qfalse;
	al_lost = qfalse;
	al_switching = qfalse;
	al_defaultChanged = 0;

	if( !qalcIsExtensionPresent( al_device, "ALC_SOFT_reopen_device" ))
	{
		return;
	}
	al_reopenDevice = (LPALCREOPENDEVICESOFT)qalcGetProcAddress( al_device, "alcReopenDeviceSOFT" );
	if( !al_reopenDevice )
	{
		return;
	}

	al_hasConnected = qalcIsExtensionPresent( al_device, "ALC_EXT_disconnect" ) ? qtrue : qfalse;
	if( al_hasConnected && qalIsExtensionPresent( "AL_SOFTX_hold_on_disconnect" ))
	{
		// losing the device pauses the sounds instead of ending them, so
		// they go on when another one is open
		qalDisable( AL_STOP_SOURCES_ON_DISCONNECT_SOFT );
		qalGetError();
	}

	if( qalcIsExtensionPresent( NULL, "ALC_SOFT_system_events" ))
	{
		al_eventControl = (LPALCEVENTCONTROLSOFT)qalcGetProcAddress( NULL, "alcEventControlSOFT" );
		al_eventCallback = (LPALCEVENTCALLBACKSOFT)qalcGetProcAddress( NULL, "alcEventCallbackSOFT" );
		if( al_eventControl && al_eventCallback )
		{
			al_eventCallback( S_AL_SystemEvent, NULL );
			al_eventControl( 1, events, ALC_TRUE );
		}
	}
}

/*
=================
S_AL_ReopenDevice

Moves the output to s_alDevice, or to the default device when it is not
set or not there. The context, its sources and buffers stay.
=================
*/
static qboolean S_AL_ReopenDevice( void )
{
	ALCint   attribs[8];
	qboolean opened = qfalse;

	S_AL_ContextAttributes( attribs );
	if( s_alDevice->string[0] )
	{
		opened = al_reopenDevice( al_device, s_alDevice->string, attribs ) ? qtrue : qfalse;
		if( opened )
		{
			al_onDefault = qfalse;
		}
	}
	if( !opened )
	{
		opened = al_reopenDevice( al_device, NULL, attribs ) ? qtrue : qfalse;
		if( opened )
		{
			al_onDefault = qtrue;
		}
	}
	qalcGetError( al_device );

	if( opened )
	{
		Com_Printf( "OpenAL device: %s\n", qalcGetString( al_device, ALC_ALL_DEVICES_SPECIFIER ));
	}
	return opened;
}

/*
=================
S_AL_CheckDevice

Every sound update: moves the output when the system's default device
changed or when the open one is lost. A device named by s_alDevice is
left only when it is lost.
=================
*/
void S_AL_CheckDevice( void )
{
	ALCint connected = ALC_TRUE;
	int    now;

	if( !al_active || !al_reopenDevice )
	{
		return;
	}
	now = Com_Milliseconds();

	if( al_defaultChanged )
	{
		al_defaultChanged = 0;
		if( al_onDefault || al_lost )
		{
			// connecting a device can change the default more than once
			al_switching = qtrue;
			al_switchTime = now + AL_SWITCH_DELAY;
		}
	}

	if( al_hasConnected )
	{
		qalcGetIntegerv( al_device, ALC_CONNECTED, 1, &connected );
	}
	if( !connected && !al_lost )
	{
		Com_Printf( "OpenAL: the device was lost, looking for another one\n" );
		al_lost = qtrue;
		al_switching = qtrue;
		al_switchTime = now + AL_SWITCH_DELAY;
	}

	if( !al_switching || now - al_switchTime < 0 )
	{
		return;
	}

	if( S_AL_ReopenDevice())
	{
		al_lost = qfalse;
		al_switching = qfalse;
	}
	else if( al_lost )
	{
		al_switchTime = now + AL_RETRY_DELAY;
	}
	else
	{
		Com_Printf( "OpenAL: could not move to the new default device\n" );
		al_switching = qfalse;
	}
}

/*
=================
S_AL_Init

Opens the OpenAL device and sets dma up as the mixer's ring.
qfalse when OpenAL is off or cannot be used: the caller then opens the
platform's output.
=================
*/
qboolean S_AL_Init( void )
{
	const ALCchar *deviceName;
	ALCint        attribs[8];
	int i;

	s_alDriver = Cvar_Get( "s_alDriver", ALDRIVER_DEFAULT, CVAR_ARCHIVE | CVAR_LATCH );
	s_alDevice = Cvar_Get( "s_alDevice", "", CVAR_ARCHIVE | CVAR_LATCH );

	al_failure[0] = 0;
	if( Q_stricmp( s_milesdriver->string, "openal" ))
	{
		return qfalse;
	}

	Com_Printf( "Initializing OpenAL\n" );

	if( !QAL_Init( s_alDriver->string ))
	{
		Com_Printf( "OpenAL: not available, using the default output\n" );
		Com_sprintf( al_failure, sizeof( al_failure ), "%s could not be loaded", s_alDriver->string );
		return qfalse;
	}

	deviceName = s_alDevice->string[0] ? s_alDevice->string : NULL;
	al_onDefault = deviceName ? qfalse : qtrue;
	al_device = qalcOpenDevice( deviceName );
	if( !al_device && deviceName )
	{
		Com_Printf( "OpenAL: no device \"%s\", trying the default one. The devices are:\n", deviceName );
		S_AL_ListDevices( NULL );
		Com_Printf( "Set one with s_alDevice \"<name>\" and snd_restart, or s_alDevice \"\" for the default.\n" );
		al_onDefault = qtrue;
		al_device = qalcOpenDevice( NULL );
	}
	if( !al_device )
	{
		Com_Printf( "OpenAL: could not open a device, using the default output\n" );
		S_AL_Shutdown();
		Q_strncpyz( al_failure, "no device could be opened", sizeof( al_failure ));
		return qfalse;
	}

	S_AL_ContextAttributes( attribs );
	al_context = qalcCreateContext( al_device, attribs );
	if( !al_context || !qalcMakeContextCurrent( al_context ))
	{
		Com_Printf( "OpenAL: could not create a context, using the default output\n" );
		S_AL_Shutdown();
		Q_strncpyz( al_failure, "no context could be created", sizeof( al_failure ));
		return qfalse;
	}

	qalGetError();
	qalGenSources( 1, &al_source );
	qalGenBuffers( AL_NUM_BUFFERS, al_buffers );
	if( !S_AL_CheckError( "creating the stream" ))
	{
		al_source = 0;
		al_buffers[0] = 0;
		S_AL_Shutdown();
		return qfalse;
	}

	// the mix is already stereo: play it as it is, not placed in 3D nor
	// turned into virtual speakers when HRTF is on
	qalSourcei( al_source, AL_SOURCE_RELATIVE, AL_TRUE );
	qalSource3f( al_source, AL_POSITION, 0.0f, 0.0f, 0.0f );
	qalSourcef( al_source, AL_ROLLOFF_FACTOR, 0.0f );
	if( qalIsExtensionPresent( "AL_SOFT_direct_channels" ))
	{
		qalSourcei( al_source, AL_DIRECT_CHANNELS_SOFT, AL_TRUE );
	}
	qalGetError();

	for( i = 0; i < AL_NUM_BUFFERS; i++ )
	{
		al_free[i] = al_buffers[i];
	}
	al_numFree = AL_NUM_BUFFERS;
	al_queueHead = al_queueCount = 0;
	al_queuedEnd = 0;
	al_playedFrames = 0;
	Com_Memset( al_ring, 0, sizeof( al_ring ));

	dma.channels = 2;
	dma.samplebits = 16;
	dma.speed = AL_STREAM_RATE;
	dma.samples = AL_RING_FRAMES * 2;
	dma.submission_chunk = 1;
	dma.buffer = (byte *)al_ring;

	S_AL_InitEFX();
	S_AL_CreateSources();
	S_AL_InitDeviceEvents();

	al_active = qtrue;

	Com_Printf( "OpenAL device: %s\n", qalcGetString( al_device, ALC_ALL_DEVICES_SPECIFIER ));
	Com_Printf( "OpenAL: %s %s\n", qalGetString( AL_RENDERER ), qalGetString( AL_VERSION ));
	return qtrue;
}

/*
=================
S_AL_Info

The OpenAL lines of s_info
=================
*/
void S_AL_Info( void )
{
	ALCint value;

	if( !al_active )
	{
		if( al_failure[0] )
		{
			Com_Printf( "output: software (s_milesdriver openal, but %s)\n", al_failure );
		}
		else
		{
			Com_Printf( "output: software (s_milesdriver software)\n" );
		}
		Com_Printf( "speakers: s_speaker_type %s applies with OpenAL only\n",
		            S_AL_SpeakerTypeName( s_speaker_type->integer ));
		return;
	}

	Com_Printf( "output: OpenAL, %s %s\n", qalGetString( AL_RENDERER ), qalGetString( AL_VERSION ));
	Com_Printf( "device: %s\n", qalcGetString( al_device, ALC_ALL_DEVICES_SPECIFIER ));
	Com_Printf( "devices (s_alDevice \"<name>\", then snd_restart):\n" );
	S_AL_ListDevices( qalcGetString( al_device, ALC_ALL_DEVICES_SPECIFIER ));
	Com_Printf( "speakers: s_speaker_type %s", S_AL_SpeakerTypeName( s_speaker_type->integer ));
	if( qalcIsExtensionPresent( al_device, "ALC_SOFT_output_mode" ))
	{
		value = 0;
		qalcGetIntegerv( al_device, ALC_OUTPUT_MODE_SOFT, 1, &value );
		Com_Printf( ", output %s", S_AL_OutputModeName( value ));
	}
	Com_Printf( "\n" );
	if( qalcIsExtensionPresent( al_device, "ALC_SOFT_HRTF" ))
	{
		value = 0;
		qalcGetIntegerv( al_device, ALC_HRTF_STATUS_SOFT, 1, &value );
		Com_Printf( "HRTF: %s\n", S_AL_HrtfStatusName( value ));
	}
	if( !al_efx )
	{
		Com_Printf( "reverb: not available (no EFX)\n" );
	}
	else if( al_reverbType < 0 )
	{
		Com_Printf( "reverb: off\n" );
	}
	else
	{
		Com_Printf( "reverb: on, level %.2f\n", al_reverbLevel );
	}
	Com_Printf( "queued: %i frames in %i buffers\n", al_queuedEnd - al_playedFrames, al_queueCount );
	if( S_AL_SourcesOn())
	{
		int i, used[SRC_FINISHING + 1] = { 0 };

		for( i = 0; i < al_numSrcs; i++ )
		{
			used[al_srcs[i].owner]++;
		}
		Com_Printf( "world sources: %i sounds, %i loops, %i finishing, %i free\n",
		            used[SRC_CHANNEL], used[SRC_LOOP], used[SRC_FINISHING], used[SRC_FREE] );
	}
	else
	{
		Com_Printf( "world sources: off (s_alSources 0), mixed\n" );
	}
}

/*
=================
S_AL_Unqueue

Takes the played buffers off the stream
=================
*/
static void S_AL_Unqueue( void )
{
	ALint  processed = 0;
	ALuint buffer;

	qalGetSourcei( al_source, AL_BUFFERS_PROCESSED, &processed );
	while( processed-- > 0 && al_queueCount > 0 )
	{
		qalSourceUnqueueBuffers( al_source, 1, &buffer );
		al_playedFrames += al_queueFrames[al_queueHead];
		al_queueHead = ( al_queueHead + 1 ) % AL_NUM_BUFFERS;
		al_queueCount--;
		al_free[al_numFree++] = buffer;
	}
}

/*
=================
S_AL_StreamTimes

Where the device is (soundtime) and where the mixer goes on painting
(paintedtime), in frames. qfalse when OpenAL is not the output.
=================
*/
qboolean S_AL_StreamTimes( int *soundtime, int *paintedtime )
{
	ALint offset = 0;

	if( !al_active )
	{
		return qfalse;
	}

	S_AL_Unqueue();

	if( al_queueCount > 0 )
	{
		qalGetSourcei( al_source, AL_SAMPLE_OFFSET, &offset );
		if( offset < 0 || offset > al_queueFrames[al_queueHead] )
		{
			offset = 0;
		}
	}

	*soundtime = al_playedFrames + offset;
	*paintedtime = al_queuedEnd;
	return qtrue;
}

/*
=================
S_AL_Submit

Queues what the mixer painted since the last submit
=================
*/
void S_AL_Submit( void )
{
	int    frames, start, first;
	int    slot;
	ALuint buffer;
	ALint  state;

	if( !al_active )
	{
		return;
	}

	frames = s_paintedtime - al_queuedEnd;
	if( frames < AL_MIN_SUBMIT_FRAMES )
	{
		return;
	}
	if( frames > AL_RING_FRAMES )
	{
		frames = AL_RING_FRAMES;
	}

	S_AL_Unqueue();
	if( !al_numFree )
	{
		return; // the mixer paints this again next frame
	}

	// copy out of the ring, which may wrap
	start = al_queuedEnd & ( AL_RING_FRAMES - 1 );
	first = AL_RING_FRAMES - start;
	if( first > frames )
	{
		first = frames;
	}
	Com_Memcpy( al_submit, al_ring + start * 2, first * 2 * sizeof( short ));
	if( first < frames )
	{
		Com_Memcpy( al_submit + first * 2, al_ring, ( frames - first ) * 2 * sizeof( short ));
	}

	buffer = al_free[--al_numFree];
	qalGetError();
	qalBufferData( buffer, AL_FORMAT_STEREO16, al_submit, frames * 2 * sizeof( short ), dma.speed );
	qalSourceQueueBuffers( al_source, 1, &buffer );
	if( !S_AL_CheckError( "queueing" ))
	{
		al_free[al_numFree++] = buffer;
		return;
	}

	slot = ( al_queueHead + al_queueCount ) % AL_NUM_BUFFERS;
	al_queue[slot] = buffer;
	al_queueFrames[slot] = frames;
	al_queueCount++;
	al_queuedEnd += frames;

	// start it, or restart it after it ran dry
	qalGetSourcei( al_source, AL_SOURCE_STATE, &state );
	if( state != AL_PLAYING )
	{
		qalSourcePlay( al_source );
	}
}

/*
=================
S_AL_SourcesOn

qtrue when world sounds play on sources of their own
=================
*/
qboolean S_AL_SourcesOn( void )
{
	return al_active && al_numSrcs > 0 && s_alSources && s_alSources->integer;
}

/*
=================
S_AL_SfxBuffer

The sound as an OpenAL buffer, made the first time it plays.
0 when it cannot be made: the mixer plays it.
=================
*/
static ALuint S_AL_SfxBuffer( sfx_t *sfx )
{
	sndBuffer *chunk;
	short     *pcm;
	int       done, n;

	if( sfx->alBuffer )
	{
		return sfx->alBuffer;
	}
	if( !sfx->soundData || sfx->soundLength <= 0 || sfx->soundCompressionMethod != 0 )
	{
		return 0;
	}

	pcm = Z_Malloc( sfx->soundLength * sizeof( short ));
	done = 0;
	for( chunk = sfx->soundData; chunk && done < sfx->soundLength; chunk = chunk->next )
	{
		n = sfx->soundLength - done;
		if( n > SND_CHUNK_SIZE )
		{
			n = SND_CHUNK_SIZE;
		}
		Com_Memcpy( pcm + done, chunk->sndChunk, n * sizeof( short ));
		done += n;
	}

	qalGetError();
	qalGenBuffers( 1, &sfx->alBuffer );
	if( qalGetError() == AL_NO_ERROR )
	{
		qalBufferData( sfx->alBuffer, AL_FORMAT_MONO16, pcm, done * sizeof( short ), dma.speed );
		if( sfx->loopEnd && al_bufferiv )
		{
			ALint points[2];

			points[0] = sfx->loopStart;
			points[1] = sfx->loopEnd;
			al_bufferiv( sfx->alBuffer, AL_LOOP_POINTS_SOFT, points );
		}
		if( !S_AL_CheckError( sfx->soundName ))
		{
			qalDeleteBuffers( 1, &sfx->alBuffer );
			sfx->alBuffer = 0;
		}
	}
	else
	{
		sfx->alBuffer = 0;
	}
	Z_Free( pcm );
	return sfx->alBuffer;
}

/*
=================
S_AL_StopSource
=================
*/
static void S_AL_StopSource( alSrc_t *src )
{
	qalSourceStop( src->source );
	qalSourcei( src->source, AL_BUFFER, 0 );
	src->owner = SRC_FREE;
	src->sfx = NULL;
	src->channel = -1;
}

/*
=================
S_AL_FreeSfx

The sound's data is about to be freed (S_FreeOldestSound)
=================
*/
void S_AL_FreeSfx( sfx_t *sfx )
{
	int i;

	if( !al_active || !sfx->alBuffer )
	{
		return;
	}
	for( i = 0; i < al_numSrcs; i++ )
	{
		if( al_srcs[i].owner != SRC_FREE && al_srcs[i].sfx == sfx )
		{
			if( al_srcs[i].owner == SRC_CHANNEL )
			{
				al_channelSrc[al_srcs[i].channel] = -1;
			}
			S_AL_StopSource( &al_srcs[i] );
		}
	}
	qalDeleteBuffers( 1, &sfx->alBuffer );
	sfx->alBuffer = 0;
	qalGetError();
}

/*
=================
S_AL_StopAll

Every world sound, at once (S_ClearSoundBuffer)
=================
*/
void S_AL_StopAll( void )
{
	int i;

	if( !al_active )
	{
		return;
	}
	for( i = 0; i < al_numSrcs; i++ )
	{
		if( al_srcs[i].owner != SRC_FREE )
		{
			S_AL_StopSource( &al_srcs[i] );
		}
	}
	for( i = 0; i < MAX_CHANNELS; i++ )
	{
		al_channelSrc[i] = -1;
	}
}

/*
=================
S_AL_AllocSource
=================
*/
static alSrc_t *S_AL_AllocSource( void )
{
	alSrc_t *src;
	ALint   state;
	int     i;

	for( i = 0, src = al_srcs; i < al_numSrcs; i++, src++ )
	{
		if( src->owner == SRC_FINISHING )
		{
			qalGetSourcei( src->source, AL_SOURCE_STATE, &state );
			if( state != AL_PLAYING )
			{
				S_AL_StopSource( src );
			}
		}
		if( src->owner == SRC_FREE )
		{
			return src;
		}
	}
	return NULL;
}

static void S_AL_Place( alSrc_t *src, const vec3_t pos, float gain )
{
	qalSource3f( src->source, AL_POSITION, pos[0], pos[1], pos[2] );
	qalSourcef( src->source, AL_GAIN, gain );
}

static qboolean S_AL_Play( alSrc_t *src, sfx_t *sfx, qboolean loop, const vec3_t pos, float gain )
{
	ALuint buffer = S_AL_SfxBuffer( sfx );

	if( !buffer )
	{
		return qfalse;
	}
	qalGetError();
	qalSourcei( src->source, AL_BUFFER, buffer );
	qalSourcei( src->source, AL_LOOPING, loop ? AL_TRUE : AL_FALSE );
	S_AL_Place( src, pos, gain );
	qalSourcePlay( src->source );
	if( qalGetError() != AL_NO_ERROR )
	{
		S_AL_StopSource( src );
		return qfalse;
	}
	src->sfx = sfx;
	src->repeats = loop;
	return qtrue;
}

/*
=================
S_AL_ReleaseChannel

The channel ended (it plays out, unless it repeats) or its sound is cut (stop)
=================
*/
void S_AL_ReleaseChannel( int channel, qboolean stop )
{
	alSrc_t *src;

	if( !al_active || al_channelSrc[channel] < 0 )
	{
		return;
	}
	src = &al_srcs[al_channelSrc[channel]];
	al_channelSrc[channel] = -1;
	if( stop || src->repeats )
	{
		S_AL_StopSource( src );
	}
	else
	{
		src->owner = SRC_FINISHING;
		src->channel = -1;
	}
}

/*
=================
S_AL_StartChannel

Starts the channel's new sound on a source. A sound the channel played
before plays out on its own source. qfalse when there is no source or the
sound cannot be made a buffer: the mixer plays it.
=================
*/
qboolean S_AL_StartChannel( int channel, sfx_t *sfx, const vec3_t pos, float gain )
{
	alSrc_t *src;

	S_AL_ReleaseChannel( channel, qfalse );

	if( sfx->loopEnd && !al_bufferiv )
	{
		return qfalse; // the mixer can repeat a part of a sound
	}

	src = S_AL_AllocSource();
	if( !src || !S_AL_Play( src, sfx, sfx->loopEnd > 0, pos, gain ))
	{
		return qfalse;
	}
	src->owner = SRC_CHANNEL;
	src->channel = channel;
	al_channelSrc[channel] = src - al_srcs;
	return qtrue;
}

/*
=================
S_AL_PlaceChannel
=================
*/
void S_AL_PlaceChannel( int channel, const vec3_t pos, float gain )
{
	if( al_channelSrc[channel] >= 0 )
	{
		S_AL_Place( &al_srcs[al_channelSrc[channel]], pos, gain );
	}
}

/*
=================
S_AL_BeginLoops, S_AL_AddLoop, S_AL_EndLoops

The looping sounds are given again every frame, without a name to know
them by: each one takes the source that played the same sound nearest to
it last frame, so it keeps playing; the sources not taken stop.
=================
*/
void S_AL_BeginLoops( void )
{
	int i;

	for( i = 0; i < al_numSrcs; i++ )
	{
		al_srcs[i].matched = qfalse;
	}
}

void S_AL_AddLoop( sfx_t *sfx, const vec3_t origin, const vec3_t pos, float gain )
{
	alSrc_t *src, *best;
	float   d, bestDist;
	int     i;

	best = NULL;
	bestDist = 0;
	for( i = 0, src = al_srcs; i < al_numSrcs; i++, src++ )
	{
		if( src->owner != SRC_LOOP || src->matched || src->sfx != sfx )
		{
			continue;
		}
		d = DistanceSquared( src->origin, origin );
		if( !best || d < bestDist )
		{
			best = src;
			bestDist = d;
		}
	}

	if( best )
	{
		S_AL_Place( best, pos, gain );
	}
	else
	{
		best = S_AL_AllocSource();
		if( !best || !S_AL_Play( best, sfx, qtrue, pos, gain ))
		{
			return;
		}
		best->owner = SRC_LOOP;
		best->channel = -1;
	}
	VectorCopy( origin, best->origin );
	best->matched = qtrue;
}

void S_AL_EndLoops( void )
{
	int i;

	for( i = 0; i < al_numSrcs; i++ )
	{
		if( al_srcs[i].owner == SRC_LOOP && !al_srcs[i].matched )
		{
			S_AL_StopSource( &al_srcs[i] );
		}
	}
}
