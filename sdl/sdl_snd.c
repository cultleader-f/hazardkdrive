/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

/* the USE_SDL build only (see below) */
#ifdef USE_SDL

// sdl_snd.c -- the sound output through SDL3 (USE_SDL build); replaces
// win32/win_snd.c (DirectSound).
//
// As there: OpenAL first (S_AL_Init, s_milesdriver "openal"), and the
// software mixer's output otherwise (s_milesdriver "software", or OpenAL
// failed). The mixer paints into dma.buffer, a ring of 16-bit stereo samples;
// an SDL audio stream's callback copies from the ring at the play position and
// moves it on, as a sound card reading its DMA buffer would. The mixer locks
// the stream while it paints, so the callback never reads a half-painted part.
// s_khz picks the rate (11, 22 or 44; 22 by default, the only rate
// DirectSound used).

#include "../client/snd_local.h"

#include <SDL3/SDL.h>

static qboolean       snd_inited;
static SDL_AudioStream *snd_stream;
static int            snd_pos;       // play position in the ring, in samples (mono, 16-bit)
static int            snd_bytes;     // the ring's size in bytes


/*
==================
SNDDMA_AudioCallback

SDL wants more data: copy it from the ring at the play position
==================
*/
static void SDLCALL SNDDMA_AudioCallback( void *userdata, SDL_AudioStream *stream, int additional_amount, int total_amount )
{
	int pos, len, part;

	(void)userdata;
	(void)total_amount;

	if ( !snd_inited || !dma.buffer || additional_amount <= 0 )
	{
		return;
	}

	pos = snd_pos * ( dma.samplebits / 8 );
	len = additional_amount & ~3;	// whole stereo frames
	while ( len > 0 )
	{
		part = snd_bytes - pos;
		if ( part > len )
		{
			part = len;
		}
		SDL_PutAudioStreamData( stream, dma.buffer + pos, part );
		len -= part;
		pos = ( pos + part ) % snd_bytes;
	}
	snd_pos = pos / ( dma.samplebits / 8 );
}

/*
==================
SNDDMA_Shutdown
==================
*/
void SNDDMA_Shutdown( void )
{
	Com_DPrintf( "Shutting down sound system\n" );

	if ( S_AL_Active() )
	{
		S_AL_Shutdown();
		return;
	}

	if ( snd_stream )
	{
		// closes the device and stops the callback
		SDL_DestroyAudioStream( snd_stream );
		snd_stream = NULL;
	}
	if ( snd_inited )
	{
		SDL_QuitSubSystem( SDL_INIT_AUDIO );
	}
	if ( dma.buffer )
	{
		SDL_free( dma.buffer );
	}
	snd_inited = qfalse;
	snd_pos = 0;
	snd_bytes = 0;
	memset( (void *)&dma, 0, sizeof( dma ) );
}

/*
==================
SNDDMA_Init

OpenAL, or the software mixer through an SDL audio stream.
Returns false if both failed.
==================
*/
qboolean SNDDMA_Init( void )
{
	SDL_AudioSpec spec;

	memset( (void *)&dma, 0, sizeof( dma ) );
	snd_inited = qfalse;
	snd_pos = 0;

	// OpenAL first; the software mixer when it is off or cannot be used
	if ( S_AL_Init() )
	{
		return qtrue;
	}

	Com_Printf( "Initializing SDL audio\n" );

	if ( !SDL_InitSubSystem( SDL_INIT_AUDIO ) )
	{
		Com_Printf( "SDL audio: could not start: %s\n", SDL_GetError() );
		return qfalse;
	}

	dma.channels = 2;
	dma.samplebits = 16;
	if ( s_khz && s_khz->integer == 44 )
	{
		dma.speed = 44100;
	}
	else if ( s_khz && s_khz->integer == 11 )
	{
		dma.speed = 11025;
	}
	else
	{
		dma.speed = 22050;
	}
	// the ring: a power of two of mono samples (the mixer masks positions
	// with it), DirectSound's 64 KB at 22 kHz, about 0.74 s
	dma.samples = dma.speed > 22050 ? 65536 : 32768;
	dma.submission_chunk = 1;
	snd_bytes = dma.samples * ( dma.samplebits / 8 );
	dma.buffer = SDL_calloc( 1, snd_bytes );
	if ( !dma.buffer )
	{
		Com_Printf( "SDL audio: out of memory\n" );
		SDL_QuitSubSystem( SDL_INIT_AUDIO );
		memset( (void *)&dma, 0, sizeof( dma ) );
		return qfalse;
	}

	spec.format = SDL_AUDIO_S16;
	spec.channels = dma.channels;
	spec.freq = dma.speed;
	snd_stream = SDL_OpenAudioDeviceStream( SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, SNDDMA_AudioCallback, NULL );
	if ( !snd_stream )
	{
		Com_Printf( "SDL audio: could not open the default device: %s\n", SDL_GetError() );
		SDL_free( dma.buffer );
		SDL_QuitSubSystem( SDL_INIT_AUDIO );
		memset( (void *)&dma, 0, sizeof( dma ) );
		return qfalse;
	}

	snd_inited = qtrue;
	SDL_ResumeAudioStreamDevice( snd_stream );

	Com_Printf( "SDL audio: %s, %d Hz, driver %s\n",
	            SDL_GetAudioDeviceName( SDL_GetAudioStreamDevice( snd_stream ) ) ? SDL_GetAudioDeviceName( SDL_GetAudioStreamDevice( snd_stream ) ) : "default device",
	            dma.speed, SDL_GetCurrentAudioDriver() ? SDL_GetCurrentAudioDriver() : "?" );
	return qtrue;
}

/*
==============
SNDDMA_GetDMAPos

return the current sample position (in mono samples read)
inside the recirculating dma buffer, so the mixing code will know
how many sample are required to fill it up.
===============
*/
int SNDDMA_GetDMAPos( void )
{
	if ( !snd_inited )
	{
		return 0;
	}
	return snd_pos & ( dma.samples - 1 );
}

/*
==============
SNDDMA_BeginPainting

Keeps the callback out of the ring while the mixer paints
===============
*/
void SNDDMA_BeginPainting( void )
{
	if ( snd_stream )
	{
		SDL_LockAudioStream( snd_stream );
	}
}

/*
==============
SNDDMA_Submit

Lets the callback read again (or hands OpenAL its frame)
===============
*/
void SNDDMA_Submit( void )
{
	if ( S_AL_Active() )
	{
		S_AL_Submit();
		return;
	}
	if ( snd_stream )
	{
		SDL_UnlockAudioStream( snd_stream );
	}
}

/*
=================
SNDDMA_Activate

DirectSound needed the window again after a focus change; SDL's output does
not belong to a window
=================
*/
void SNDDMA_Activate( void )
{
}

#endif // USE_SDL
