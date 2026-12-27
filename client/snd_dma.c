/*
===========================================================================
Copyright (C) 1999-2005 Id Software, Inc.

This file is part of Quake III Arena source code.

Quake III Arena source code is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License as
published by the Free Software Foundation; either version 2 of the License,
or (at your option) any later version.

Quake III Arena source code is distributed in the hope that it will be
useful, but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with Foobar; if not, write to the Free Software
Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA  02110-1301  USA
===========================================================================
*/

/*****************************************************************************
 * name:		snd_dma.c
 *
 * desc:		main control for any streaming sound output device
 *
 * $Archive: /MissionPack/code/client/snd_dma.c $
 *
 *****************************************************************************/

#include "snd_local.h"
#include "client.h"

void S_Play_f( void );
void S_SoundList_f( void );
void S_Music_f( void );

void S_Update_();
static void S_ApplyReverb( void );
static const char *S_ReverbName( int type );
void S_StopAllSounds( void );
void S_UpdateBackgroundTrack( void );

static fileHandle_t s_backgroundFile;
static wavinfo_t    s_backgroundInfo;
// int			s_nextWavChunk;
static int  s_backgroundSamples;
static char s_backgroundLoop[MAX_QPATH];
// static char		s_backgroundMusic[MAX_QPATH]; //TTimo: unused


// =======================================================================
// Internal sound data & structures
// =======================================================================

// only begin attenuating sound volumes when outside the FULLVOLUME range
#define         SOUND_FULLVOLUME 80

#define         SOUND_ATTENUATE 0.0008f

channel_t       s_channels[MAX_CHANNELS];
channel_t       loop_channels[MAX_CHANNELS];
int numLoopChannels;

static int      s_soundStarted;
static qboolean s_soundMuted;

dma_t         dma;

static int    listener_number;
static vec3_t listener_origin;
static vec3_t listener_axis[3];

int s_soundtime;   // sample PAIRS
int s_paintedtime; // sample PAIRS

// MAX_SFX may be larger than MAX_SOUNDS because
// of custom player sounds
#define         MAX_SFX 4096
sfx_t s_knownSfx[MAX_SFX];
int   s_numSfx = 0;

#define         LOOP_HASH 128
static sfx_t          *sfxHash[LOOP_HASH];

cvar_t                *s_volume;
cvar_t                *s_testsound;
cvar_t                *s_khz;
cvar_t                *s_show;
cvar_t                *s_mixahead;
cvar_t                *s_mixPreStep;
cvar_t                *s_musicVolume;
cvar_t                *s_separation;
cvar_t                *s_doppler;

/*
 * The sound options of the FAKK2 and Alice menus (archived; they apply at
 * the next snd_restart, which the menus' Apply runs):
 *   s_milesdriver   the output: "openal" (the default) or "software".
 *                   The originals picked a Miles provider here (software,
 *                   eax, eax2, a3d, and Alice's miles, dolby, a3d2); hazardkdrive
 *                   has OpenAL Soft, which does all of it in software, or
 *                   the mixer on its own. Any other value counts as openal
 *                   (S_CheckOutputCvars). OpenAL falls back to software when it
 *                   cannot start; the cvar keeps saying openal.
 *   s_speaker_type  0 normal speakers, 1 headphones, 3 surround (5.1),
 *                   4 quad; asked of OpenAL when it opens the device
 *                   (snd_openal.c): HRTF on for headphones only.
 * With software both only keep their value; s_info says so. The menus show
 * the driver choices hazardkdrive has (uilib's menu fixes).
 *
 *   s_reverb        1 (the default) plays the game's room reverb, with
 *                   OpenAL only; applies at once. The game sends a room type
 *                   (one of the 26 EAX environments listed in s_reverbNames)
 *                   and a level through S_SetReverb whenever the player
 *                   enters a reverb trigger; 25 of FAKK2's levels place
 *                   them, Alice's none. OpenAL Soft's EFX presets cover the
 *                   same 26 environments under the same names
 *                   (snd_openal.c). fakk2's default was 0, turned on
 *                   when its sound driver found EAX hardware.
 * EAX/A3D emulator DLLs (ALchemy, DSOAL, A3D-Live!) cannot help the mixer:
 * they translate DirectSound3D calls, and the mixer only ever hands Windows
 * one finished stereo stream.
 */
cvar_t                *s_milesdriver;
cvar_t                *s_speaker_type;

static const char *s_reverbNames[] =
{
	"generic", "paddedcell", "room", "bathroom", "livingroom", "stoneroom",
	"auditorium", "concerthall", "cave", "arena", "hangar", "carpetedhallway",
	"hallway", "stonecorridor", "alley", "forest", "city", "mountains",
	"quarry", "plain", "parkinglot", "sewerpipe", "underwater", "drugged",
	"dizzy", "psychotic"
};
#define NUM_REVERB_TYPES ( sizeof( s_reverbNames ) / sizeof( s_reverbNames[0] ))

// the current room reverb sent by the game (see above); -1 until the first
// snapshot sets it
cvar_t       *s_reverb;
static int   s_reverbType = -1;
static float s_reverbLevel = -1.0f;

static loopSound_t    loopSounds[MAX_GENTITIES];

// S_UpdateEntityPosition: cls.realtime of the last one, and whether the
// entity is where the listener is
static int            s_entityTime[MAX_GENTITIES];
static qboolean       s_entityAtListener[MAX_GENTITIES];

// the cgame gives every entity's position each frame; one it left out for
// this long is gone
#define ENTITY_GONE_MSEC 250

static channel_t      *freelist = NULL;

int s_rawend;
portable_samplepair_t s_rawsamples[MAX_RAW_SAMPLES];


// ====================================================================
// User-setable variables
// ====================================================================


void S_SoundInfo_f( void )
{
	Com_Printf( "----- Sound Info -----\n" );
	if( !s_soundStarted )
	{
		Com_Printf( "sound system not started\n" );
	}
	else
	{
		if( s_soundMuted )
		{
			Com_Printf( "sound system is muted\n" );
		}

		Com_Printf( "%5d stereo\n", dma.channels - 1 );
		Com_Printf( "%5d samples\n", dma.samples );
		Com_Printf( "%5d samplebits\n", dma.samplebits );
		Com_Printf( "%5d submission_chunk\n", dma.submission_chunk );
		Com_Printf( "%5d speed\n", dma.speed );
		Com_Printf( "0x%x dma buffer\n", dma.buffer );
		if( s_reverbType >= 0 )
		{
			Com_Printf( "room: %s at level %.2f%s\n", S_ReverbName( s_reverbType ), s_reverbLevel,
			            s_reverb->integer ? "" : " (s_reverb 0: no reverb)" );
		}
		else
		{
			Com_Printf( "room: none sent\n" );
		}
		S_AL_Info();
		if( s_backgroundFile )
		{
			Com_Printf( "Background file: %s\n", s_backgroundLoop );
		}
		else
		{
			Com_Printf( "No background file.\n" );
		}

	}
	Com_Printf( "----------------------\n" );
}

/*
=================
S_CheckOutputCvars

At each start of the sound: a driver other than software is openal (the
originals' Miles providers, from older configs), and a speaker type the
menus do not offer is normal
=================
*/
static void S_CheckOutputCvars( void )
{
	int type;

	if( Q_stricmp( s_milesdriver->string, "software" ) && Q_stricmp( s_milesdriver->string, "openal" ))
	{
		Com_Printf( "Sound driver \"%s\" is not one hazardkdrive has, using openal.\n", s_milesdriver->string );
		Cvar_Set( "s_milesdriver", "openal" );
	}

	type = s_speaker_type->integer;
	if( type != 0 && type != 1 && type != 3 && type != 4 )
	{
		Com_Printf( "Speaker type \"%s\" is not one of 0 (normal), 1 (headphones), 3 (surround), 4 (quad); using normal.\n",
		            s_speaker_type->string );
		Cvar_Set( "s_speaker_type", "0" );
	}
}

/*
================
S_Init
================
*/
void S_Init( void )
{
	cvar_t   *cv;
	qboolean r;

	Com_Printf( "\n------- sound initialization -------\n" );

	s_volume = Cvar_Get( "s_volume", "0.8", CVAR_ARCHIVE );
	s_musicVolume = Cvar_Get( "s_musicvolume", "0.25", CVAR_ARCHIVE );
	s_separation = Cvar_Get( "s_separation", "0.5", CVAR_ARCHIVE );
	s_doppler = Cvar_Get( "s_doppler", "1", CVAR_ARCHIVE );
	s_khz = Cvar_Get( "s_khz", "22", CVAR_ARCHIVE );
	s_mixahead = Cvar_Get( "s_mixahead", "0.2", CVAR_ARCHIVE );

	s_mixPreStep = Cvar_Get( "s_mixPreStep", "0.05", CVAR_ARCHIVE );
	s_show = Cvar_Get( "s_show", "0", CVAR_CHEAT );
	s_testsound = Cvar_Get( "s_testsound", "0", CVAR_CHEAT );
	s_milesdriver = Cvar_Get( "s_milesdriver", "openal", CVAR_ARCHIVE | CVAR_LATCH );
	s_speaker_type = Cvar_Get( "s_speaker_type", "0", CVAR_ARCHIVE | CVAR_LATCH );
	s_reverb = Cvar_Get( "s_reverb", "1", CVAR_ARCHIVE );
	S_CheckOutputCvars();

	cv = Cvar_Get( "s_initsound", "1", 0 );
	if( !cv->integer )
	{
		Com_Printf( "not initializing.\n" );
		Com_Printf( "------------------------------------\n" );
		return;
	}

	Cmd_AddCommand( "play", S_Play_f );
	Cmd_AddCommand( "music", S_Music_f );
	Cmd_AddCommand( "s_list", S_SoundList_f );
	Cmd_AddCommand( "s_info", S_SoundInfo_f );
	Cmd_AddCommand( "s_stop", S_StopAllSounds );
	Cmd_AddCommand( "stopsound", S_StopAllSounds );

	r = SNDDMA_Init();
	Com_Printf( "------------------------------------\n" );

	if( r )
	{
		s_soundStarted = 1;
		s_soundMuted = 1;
//		s_numSfx = 0;

		Com_Memset( sfxHash, 0, sizeof( sfx_t * ) * LOOP_HASH );

		s_soundtime = 0;
		s_paintedtime = 0;

		S_StopAllSounds();
		S_ApplyReverb();	// the room the player is in, after a snd_restart

		S_SoundInfo_f();
	}

}

void S_ChannelFree( channel_t *v )
{
	v->thesfx = NULL;
	*(channel_t **)v = freelist;
	freelist = (channel_t *)v;
}

channel_t *S_ChannelMalloc()
{
	channel_t *v;
	if( freelist == NULL )
	{
		return NULL;
	}
	v = freelist;
	freelist = *(channel_t **)freelist;
	v->allocTime = Com_Milliseconds();
	return v;
}

void S_ChannelSetup()
{
	channel_t *p, *q;

	// clear all the sounds so they don't
	Com_Memset( s_channels, 0, sizeof( s_channels ));

	p = s_channels;
	;
	q = p + MAX_CHANNELS;
	while( --q > p )
	{
		*(channel_t **)q = q - 1;
	}

	*(channel_t **)q = NULL;
	freelist = p + MAX_CHANNELS - 1;
	Com_DPrintf( "Channel memory manager started\n" );
}

// =======================================================================
// Shutdown sound engine
// =======================================================================

void S_Shutdown( void )
{
	// the commands S_Init added, also when the sound did not start (Quake 3
	// removed soundlist and soundinfo, the names before s_list and s_info, and
	// only after a start, so snd_restart found them still defined)
	Cmd_RemoveCommand( "play" );
	Cmd_RemoveCommand( "music" );
	Cmd_RemoveCommand( "s_list" );
	Cmd_RemoveCommand( "s_info" );
	Cmd_RemoveCommand( "s_stop" );
	Cmd_RemoveCommand( "stopsound" );

	if( !s_soundStarted )
	{
		return;
	}

	SNDDMA_Shutdown();

	s_soundStarted = 0;
}

// =======================================================================
// Load a sound
// =======================================================================

/*
================
return a hash value for the sfx name
================
*/
static long S_HashSFXName( const char *name )
{
	int  i;
	long hash;
	char letter;

	hash = 0;
	i = 0;
	while( name[i] != '\0' )
	{
		letter = tolower( name[i] );
		if( letter == '.' )
			break;                                          // don't include extension
		if( letter == '\\' )
			letter = '/';                           // damn path names
		hash += (long)( letter ) * ( i + 119 );
		i++;
	}
	hash &= ( LOOP_HASH - 1 );
	return hash;
}

/*
==================
S_FindName

Will allocate a new sfx if it isn't found
==================
*/
static sfx_t *S_FindName( const char *name )
{
	int   i;
	int   hash;

	sfx_t *sfx;

	if( !name )
	{
		Com_Error( ERR_FATAL, "S_FindName: NULL\n" );
	}
	if( !name[0] )
	{
		Com_Error( ERR_FATAL, "S_FindName: empty name\n" );
	}

	if( strlen( name ) >= MAX_QPATH )
	{
		Com_Error( ERR_FATAL, "Sound name too long: %s", name );
	}

	hash = S_HashSFXName( name );

	sfx = sfxHash[hash];
	// see if already loaded
	while( sfx )
	{
		if( !Q_stricmp( sfx->soundName, name ))
		{
			return sfx;
		}
		sfx = sfx->next;
	}

	// find a free sfx
	for( i = 0; i < s_numSfx; i++ )
	{
		if( !s_knownSfx[i].soundName[0] )
		{
			break;
		}
	}

	if( i == s_numSfx )
	{
		if( s_numSfx == MAX_SFX )
		{
			Com_Error( ERR_FATAL, "S_FindName: out of sfx_t" );
		}
		s_numSfx++;
	}

	sfx = &s_knownSfx[i];
	Com_Memset( sfx, 0, sizeof( *sfx ));
	strcpy( sfx->soundName, name );

	sfx->next = sfxHash[hash];
	sfxHash[hash] = sfx;

	return sfx;
}

/*
=================
S_DefaultSound
=================
*/
void S_DefaultSound( sfx_t *sfx )
{

	int i;

	sfx->soundLength = 512;
	sfx->soundData = SND_malloc();
	sfx->soundData->next = NULL;


	for( i = 0; i < sfx->soundLength; i++ )
	{
		sfx->soundData->sndChunk[i] = i;
	}
}

/*
===================
S_DisableSounds

Disables sounds until the next S_BeginRegistration.
This is called when the hunk is cleared and the sounds
are no longer valid.
===================
*/
void S_DisableSounds( void )
{
	S_StopAllSounds();
	s_soundMuted = qtrue;
}

/*
=====================
S_BeginRegistration

=====================
*/
void S_BeginRegistration( void )
{
	s_soundMuted = qfalse; // we can play again

	if( s_numSfx == 0 )
	{
		SND_setup();

		s_numSfx = 0;
		S_LoadSoundInfos();
		Com_Memset( s_knownSfx, 0, sizeof( s_knownSfx ));
		Com_Memset( sfxHash, 0, sizeof( sfx_t * ) * LOOP_HASH );

		// handle 0 is the default sound: S_RegisterSound returns 0 for a sound
		// it cannot load. A '*' name is never read from disk.
		S_memoryLoad( S_FindName( "*default" ));
	}
}

/*
==================
S_RegisterSound

Creates a default buzz sound if the file can't be loaded
==================
*/
sfxHandle_t S_RegisterSound( const char *name, qboolean compressed )
{
	sfx_t *sfx;

	compressed = qfalse;
	if( !s_soundStarted )
	{
		return 0;
	}

	if( strlen( name ) >= MAX_QPATH )
	{
		Com_Printf( "Sound name exceeds MAX_QPATH\n" );
		return 0;
	}

	sfx = S_FindName( name );
	if( sfx->soundData )
	{
		if( sfx->defaultSound )
		{
			Com_Printf( S_COLOR_YELLOW "WARNING: could not find %s - using default\n", sfx->soundName );
			return 0;
		}
		return sfx - s_knownSfx;
	}

	sfx->inMemory = qfalse;
	sfx->soundCompressed = compressed;

	S_memoryLoad( sfx );

	if( sfx->defaultSound )
	{
		Com_Printf( S_COLOR_YELLOW "WARNING: could not find %s - using default\n", sfx->soundName );
		return 0;
	}

	return sfx - s_knownSfx;
}

void S_memoryLoad( sfx_t *sfx )
{
	// load the sound file
	if( !S_LoadSound( sfx ))
	{
//		Com_Printf( S_COLOR_YELLOW "WARNING: couldn't load sound: %s\n", sfx->soundName );
		sfx->defaultSound = qtrue;
	}
	sfx->inMemory = qtrue;
}

// =============================================================================

/*
=================
S_SpatializeOrigin

Used for spatializing s_channels
=================
*/
/*
=================
S_SpatializeOriginEx

Used for spatializing s_channels and looping sounds.
min_dist <= 0 uses legacy Q3A linear falloff; min_dist > 0 uses FAKK2/Miles
inverse-distance rolloff with smooth cutoff.
=================
*/
/*
=================
S_Attenuation

The distance falloff, 1 down to 0. min_dist <= 0 uses legacy Q3A linear
falloff; min_dist > 0 uses FAKK2/Miles inverse-distance rolloff with smooth
cutoff.
=================
*/
static float S_Attenuation( float dist, float min_dist )
{
	float atten;

	if( min_dist <= 0.0f )
	{
		vec_t d = dist - SOUND_FULLVOLUME;
		if( d < 0 )
			d = 0; // close enough to be at full volume
		atten = 1.0f - d * SOUND_ATTENUATE;
		if( atten < 0.0f )
			atten = 0.0f;
	}
	else if( min_dist >= 9000.0f )
	{
		// LEVEL_WIDE_MIN_DIST (10000): unattenuated across the entire level
		atten = 1.0f;
	}
	else if( dist <= min_dist )
	{
		atten = 1.0f;
	}
	else
	{
		float max_dist = min_dist * 8.0f;
		if( dist >= max_dist )
		{
			atten = 0.0f;
		}
		else
		{
			float fade = 1.0f - ( dist - min_dist ) / ( max_dist - min_dist );
			atten = ( min_dist / dist ) * fade;
		}
	}
	return atten;
}

static void S_SpatializeOriginEx( vec3_t origin, int master_vol, float min_dist, int *left_vol, int *right_vol )
{
	vec_t  dot;
	vec_t  dist;
	vec_t  lscale, rscale, atten;
	vec3_t source_vec;
	vec3_t vec;

	// calculate stereo separation and distance attenuation
	VectorSubtract( origin, listener_origin, source_vec );
	dist = VectorNormalize( source_vec );
	atten = S_Attenuation( dist, min_dist );

	if( atten <= 0.0f || master_vol <= 0 )
	{
		*left_vol = 0;
		*right_vol = 0;
		return;
	}

	VectorRotate( source_vec, listener_axis, vec );
	dot = -vec[1];

	if( dma.channels == 1 )
	{ // no attenuation = no spatialization
		rscale = 1.0f;
		lscale = 1.0f;
	}
	else
	{
		rscale = 0.5f * ( 1.0f + dot );
		lscale = 0.5f * ( 1.0f - dot );
		if( rscale < 0.0f )
		{
			rscale = 0.0f;
		}
		if( lscale < 0.0f )
		{
			lscale = 0.0f;
		}
	}

	// add in distance effect
	*right_vol = (int)( master_vol * atten * rscale );
	if( *right_vol < 0 )
		*right_vol = 0;

	*left_vol = (int)( master_vol * atten * lscale );
	if( *left_vol < 0 )
		*left_vol = 0;
}

void S_SpatializeOrigin( vec3_t origin, int master_vol, int *left_vol, int *right_vol )
{
	S_SpatializeOriginEx( origin, master_vol, 0.0f, left_vol, right_vol );
}

// =======================================================================
// Start a sound effect
// =======================================================================

/* the listener's own sounds, and the local ones: full volume in both ears */
static qboolean S_ChannelIsLocal( const channel_t *ch )
{
	return ch->local || ch->entnum == listener_number;
}

/*
====================
S_ChannelOrigin

Where the channel's sound is. One that repeats starts at the position given
with it and then goes with its entity, however long it lasts (ref: 61151acb)
====================
*/
static void S_ChannelOrigin( const channel_t *ch, vec3_t origin )
{
	qboolean known = ch->entnum >= 0 && ch->entnum < ENTITYNUM_NONE;

	if( ch->fixed_origin && !( ch->loopBlock && known && s_entityTime[ch->entnum] > ch->startTime ))
	{
		VectorCopy( ch->origin, origin );
	}
	else if( known && s_entityAtListener[ch->entnum] )
	{
		VectorCopy( listener_origin, origin );
	}
	else
	{
		VectorCopy( loopSounds[ch->entnum].origin, origin );
	}
}

/* the channel's sound ends now, not when it has played out */
static void S_StopChannel( channel_t *ch )
{
	S_AL_ReleaseChannel( ch - s_channels, qtrue );
	S_ChannelFree( ch );
}

/* dialog and the like: the originals stream .mp3 files beside the channels */
static qboolean S_IsStreamed( const sfx_t *sfx )
{
	int len = strlen( sfx->soundName );

	return len > 4 && !Q_stricmp( sfx->soundName + len - 4, ".mp3" );
}

/*
====================
S_StopSound

The "stopsound" of the scripts and the models (ref: b1d986bf)
====================
*/
void S_StopSound( int entityNum, int entchannel )
{
	channel_t *ch;
	int       i;

	if( !s_soundStarted )
	{
		return;
	}
	for( i = 0, ch = s_channels; i < MAX_CHANNELS; i++, ch++ )
	{
		if( ch->thesfx && ch->entnum == entityNum && ch->entchannel == entchannel )
		{
			if( s_show->integer == 1 )
			{
				Com_Printf( "%i : stopped %s\n", s_paintedtime, ch->thesfx->soundName );
			}
			S_StopChannel( ch );
		}
	}
}

/*
====================
S_StartChannel

Validates the parms and ques the sound up
if pos is NULL, the sound will be dynamically sourced from the entity
A sound stops the one its entity plays on the same channel, but on channel 0
(CHAN_AUTO) sounds never stop each other, and neither do .mp3 files
(ref: 254738e0)
====================
*/
static void S_StartChannel( vec3_t origin, int entityNum, int entchannel, sfxHandle_t sfxHandle, float volume, float min_dist, qboolean local, qboolean replace )
{
	channel_t *ch;
	sfx_t     *sfx;
	int i, oldest, chosen, time;
	int inplay, allowed;
	int master_vol;

	if( !s_soundStarted || s_soundMuted )
	{
		return;
	}

	if( !origin && ( entityNum < 0 || entityNum > MAX_GENTITIES ))
	{
		Com_Error( ERR_DROP, "S_StartSound: bad entitynum %i", entityNum );
	}

	if( sfxHandle < 0 || sfxHandle >= s_numSfx )
	{
		Com_Printf( S_COLOR_YELLOW, "S_StartSound: handle %i out of range\n", sfxHandle );
		return;
	}

	sfx = &s_knownSfx[ sfxHandle ];

	if( sfx->inMemory == qfalse )
	{
		S_memoryLoad( sfx );
	}

	if( s_show->integer == 1 )
	{
		Com_Printf( "%i : %s\n", s_paintedtime, sfx->soundName );
	}

	time = Com_Milliseconds();

//	Com_Printf("playing %s\n", sfx->soundName);
	// pick a channel to play on

	allowed = 4;
	if( entityNum == listener_number )
	{
		allowed = 8;
	}

	ch = s_channels;
	inplay = 0;
	for( i = 0; i < MAX_CHANNELS; i++, ch++ )
	{
		if( ch->entnum == entityNum && ch->thesfx == sfx )
		{
			if( time - ch->allocTime < 50 )
			{
//				if (Cvar_VariableValue( "cg_showmiss" )) {
//					Com_Printf("double sound start\n");
//				}
				return;
			}
			inplay++;
		}
	}

	if( inplay > allowed )
	{
		return;
	}

	sfx->lastTimeUsed = time;

	if( replace && entchannel != 0 && entityNum >= 0 && entityNum < ENTITYNUM_NONE && !S_IsStreamed( sfx ))
	{
		for( i = 0, ch = s_channels; i < MAX_CHANNELS; i++, ch++ )
		{
			if( ch->thesfx && ch->entnum == entityNum && ch->entchannel == entchannel && !S_IsStreamed( ch->thesfx ))
			{
				S_StopChannel( ch );
			}
		}
	}

	ch = S_ChannelMalloc(); // entityNum, entchannel);
	if( !ch )
	{
		ch = s_channels;

		oldest = sfx->lastTimeUsed;
		chosen = -1;
		for( i = 0; i < MAX_CHANNELS; i++, ch++ )
		{
			if( !S_ChannelIsLocal( ch ) && ch->entnum == entityNum && ch->allocTime < oldest && ch->entchannel != CHAN_ANNOUNCER )
			{
				oldest = ch->allocTime;
				chosen = i;
			}
		}
		if( chosen == -1 )
		{
			ch = s_channels;
			for( i = 0; i < MAX_CHANNELS; i++, ch++ )
			{
				if( !S_ChannelIsLocal( ch ) && ch->allocTime < oldest && ch->entchannel != CHAN_ANNOUNCER )
				{
					oldest = ch->allocTime;
					chosen = i;
				}
			}
			if( chosen == -1 )
			{
				if( local || entityNum == listener_number )
				{
					for( i = 0, ch = s_channels; i < MAX_CHANNELS; i++, ch++ )
					{
						if( ch->allocTime < oldest )
						{
							oldest = ch->allocTime;
							chosen = i;
						}
					}
				}
				if( chosen == -1 )
				{
					Com_Printf( "dropping sound\n" );
					return;
				}
			}
		}
		ch = &s_channels[chosen];
		ch->allocTime = sfx->lastTimeUsed;
	}

	if( origin )
	{
		VectorCopy( origin, ch->origin );
		ch->fixed_origin = qtrue;
	}
	else
	{
		ch->fixed_origin = qfalse;
	}

	if( volume < 0.0f )
	{
		volume = 1.0f;
	}
	else if( volume > 1.0f )
	{
		volume = 1.0f;
	}
	master_vol = (int)( 127.0f * volume + 0.5f );

	ch->master_vol = master_vol;
	ch->min_dist = ( min_dist < 0.0f ) ? 160.0f : min_dist;
	ch->entnum = entityNum;
	ch->thesfx = sfx;
	ch->startSample = START_SAMPLE_IMMEDIATE;
	ch->entchannel = entchannel;
	ch->doppler = qfalse;
	ch->output = CH_OUTPUT_UNDECIDED;
	ch->local = local;
	ch->loopBlock = sfx->loopEnd > 0;
	ch->startTime = cls.realtime;

	if( S_ChannelIsLocal( ch ))
	{
		ch->leftvol = ch->master_vol;
		ch->rightvol = ch->master_vol;
	}
	else
	{
		vec3_t pos;

		S_ChannelOrigin( ch, pos );
		S_SpatializeOriginEx( pos, ch->master_vol, ch->min_dist, &ch->leftvol, &ch->rightvol );
	}
}

void S_StartSoundEx( vec3_t origin, int entityNum, int entchannel, sfxHandle_t sfxHandle, float volume, float min_dist )
{
	S_StartChannel( origin, entityNum, entchannel, sfxHandle, volume, min_dist, qfalse, qtrue );
}

void S_StartEntityLocalSound( int entityNum, int entchannel, sfxHandle_t sfxHandle )
{
	if( entityNum < 0 || entityNum >= MAX_GENTITIES )
	{
		entityNum = ENTITYNUM_NONE;
	}
	S_StartChannel( NULL, entityNum, entchannel, sfxHandle, 1.0f, 0.0f, qtrue, qtrue );
}

void S_StartSound( vec3_t origin, int entityNum, int entchannel, sfxHandle_t sfxHandle )
{
	S_StartSoundEx( origin, entityNum, entchannel, sfxHandle, 1.0f, 0.0f );
}

/*
==================
S_StartMenuSound

The menus' sounds share one channel, FAKK2's CHAN_MENU: a new one stops the
one playing, as the originals do (ref: 5f0c2a7e)
==================
*/
void S_StartMenuSound( sfxHandle_t sfxHandle )
{
	channel_t *ch;
	int       i;

	if( !s_soundStarted || s_soundMuted )
	{
		return;
	}

	for( i = 0, ch = s_channels; i < MAX_CHANNELS; i++, ch++ )
	{
		if( ch->thesfx && ch->entnum == listener_number && ch->entchannel == CHAN_MENU )
		{
			S_ChannelFree( ch );
		}
	}

	S_StartLocalSound( sfxHandle, CHAN_MENU );
}

/*
==================
S_StartLocalSound
==================
*/
void S_StartLocalSound( sfxHandle_t sfxHandle, int channelNum )
{
	if( !s_soundStarted || s_soundMuted )
	{
		return;
	}

	if( sfxHandle < 0 || sfxHandle >= s_numSfx )
	{
		Com_Printf( S_COLOR_YELLOW, "S_StartLocalSound: handle %i out of range\n", sfxHandle );
		return;
	}

	S_StartChannel( NULL, listener_number, channelNum, sfxHandle, 1.0f, 0.0f, qtrue, qfalse );
}

/*
==================
S_ClearSoundBuffer

If we are about to perform file access, clear the buffer
so sound doesn't stutter.
==================
*/
void S_ClearSoundBuffer( void )
{
	int clear;

	if( !s_soundStarted )
		return;

	// stop looping sounds
	S_AL_StopAll();
	Com_Memset( loopSounds, 0, MAX_GENTITIES * sizeof( loopSound_t ));
	Com_Memset( loop_channels, 0, MAX_CHANNELS * sizeof( channel_t ));
	numLoopChannels = 0;

	S_ChannelSetup();

	s_rawend = 0;

	if( dma.samplebits == 8 )
		clear = 0x80;
	else
		clear = 0;

	SNDDMA_BeginPainting();
	if( dma.buffer )
		// TTimo: due to a particular bug workaround in linux sound code,
		//   have to optionally use a custom C implementation of Com_Memset
		//   not affecting win32, we have #define Snd_Memset Com_Memset
		// https://zerowing.idsoftware.com/bugzilla/show_bug.cgi?id=371
		Snd_Memset( dma.buffer, clear, dma.samples * dma.samplebits / 8 );
	SNDDMA_Submit();
}

/*
==================
S_StopAllSounds
==================
*/
void S_StopAllSounds( void )
{
	if( !s_soundStarted )
	{
		return;
	}

	// stop the background music
	S_StopBackgroundTrack();

	S_ClearSoundBuffer();
}

/*
==============================================================

continuous looping sounds are added each frame

==============================================================
*/

void S_StopLoopingSound( int entityNum )
{
	loopSounds[entityNum].active = qfalse;
//	loopSounds[entityNum].sfx = 0;
	loopSounds[entityNum].kill = qfalse;
}

/*
==================
S_ClearLoopingSounds

==================
*/
static loopSound_t s_fakkLoopSounds[MAX_CHANNELS];
static int         s_numFakkLoopSounds = 0;

void S_ClearLoopingSounds( qboolean killall )
{
	int i;
	for( i = 0; i < MAX_GENTITIES; i++ )
	{
		if( killall || loopSounds[i].kill == qtrue || ( loopSounds[i].sfx && loopSounds[i].sfx->soundLength == 0 ))
		{
			loopSounds[i].kill = qfalse;
			S_StopLoopingSound( i );
		}
	}
	s_numFakkLoopSounds = 0;
	numLoopChannels = 0;
}

void S_AddLoopingSoundEx( const vec3_t origin, const vec3_t velocity, sfxHandle_t sfxHandle, float volume, float min_dist )
{
	sfx_t       *sfx;
	loopSound_t *loop;

	if( !s_soundStarted || s_soundMuted )
	{
		return;
	}

	if( sfxHandle < 0 || sfxHandle >= s_numSfx )
	{
		Com_Printf( S_COLOR_YELLOW, "S_AddLoopingSoundEx: handle %i out of range\n", sfxHandle );
		return;
	}

	if( s_numFakkLoopSounds >= MAX_CHANNELS )
	{
		return;
	}

	sfx = &s_knownSfx[ sfxHandle ];
	if( sfx->inMemory == qfalse )
	{
		S_memoryLoad( sfx );
	}
	if( !sfx->soundLength )
	{
		return;
	}

	if( volume < 0.0f )
	{
		volume = 1.0f;
	}
	else if( volume > 1.0f )
	{
		volume = 1.0f;
	}

	loop = &s_fakkLoopSounds[ s_numFakkLoopSounds++ ];
	VectorCopy( origin, loop->origin );
	VectorCopy( velocity, loop->velocity );
	loop->sfx = sfx;
	loop->active = qtrue;
	loop->kill = qtrue;
	loop->doppler = qfalse;
	loop->oldDopplerScale = 1.0f;
	loop->dopplerScale = 1.0f;
	loop->master_vol = (int)( 127.0f * volume + 0.5f );
	loop->min_dist = ( min_dist < 0.0f ) ? 160.0f : min_dist;
	loop->framenum = cls.framecount;
}

/*
==================
S_AddLoopingSound

Called during entity generation for a frame
Include velocity in case I get around to doing doppler...
==================
*/
void S_AddLoopingSound( int entityNum, const vec3_t origin, const vec3_t velocity, sfxHandle_t sfxHandle )
{
	sfx_t *sfx;

	if( !s_soundStarted || s_soundMuted )
	{
		return;
	}

	if( sfxHandle < 0 || sfxHandle >= s_numSfx )
	{
		Com_Printf( S_COLOR_YELLOW, "S_AddLoopingSound: handle %i out of range\n", sfxHandle );
		return;
	}

	sfx = &s_knownSfx[ sfxHandle ];

	if( sfx->inMemory == qfalse )
	{
		S_memoryLoad( sfx );
	}

	if( !sfx->soundLength )
	{
		Com_Error( ERR_DROP, "%s has length 0", sfx->soundName );
	}

	VectorCopy( origin, loopSounds[entityNum].origin );
	VectorCopy( velocity, loopSounds[entityNum].velocity );
	loopSounds[entityNum].active = qtrue;
	loopSounds[entityNum].kill = qtrue;
	loopSounds[entityNum].doppler = qfalse;
	loopSounds[entityNum].oldDopplerScale = 1.0;
	loopSounds[entityNum].dopplerScale = 1.0;
	loopSounds[entityNum].sfx = sfx;

	if( s_doppler->integer && VectorLengthSquared( velocity ) > 0.0 )
	{
		vec3_t out;
		float  lena, lenb;

		loopSounds[entityNum].doppler = qtrue;
		lena = DistanceSquared( loopSounds[listener_number].origin, loopSounds[entityNum].origin );
		VectorAdd( loopSounds[entityNum].origin, loopSounds[entityNum].velocity, out );
		lenb = DistanceSquared( loopSounds[listener_number].origin, out );
		if(( loopSounds[entityNum].framenum + 1 ) != cls.framecount )
		{
			loopSounds[entityNum].oldDopplerScale = 1.0;
		}
		else
		{
			loopSounds[entityNum].oldDopplerScale = loopSounds[entityNum].dopplerScale;
		}
		loopSounds[entityNum].dopplerScale = lenb / ( lena * 100 );
		if( loopSounds[entityNum].dopplerScale <= 1.0 )
		{
			loopSounds[entityNum].doppler = qfalse; // don't bother doing the math
		}
	}

	loopSounds[entityNum].framenum = cls.framecount;
}

/*
==================
S_AddLoopingSound

Called during entity generation for a frame
Include velocity in case I get around to doing doppler...
==================
*/
void S_AddRealLoopingSound( int entityNum, const vec3_t origin, const vec3_t velocity, sfxHandle_t sfxHandle )
{
	sfx_t *sfx;

	if( !s_soundStarted || s_soundMuted )
	{
		return;
	}

	if( sfxHandle < 0 || sfxHandle >= s_numSfx )
	{
		Com_Printf( S_COLOR_YELLOW, "S_AddRealLoopingSound: handle %i out of range\n", sfxHandle );
		return;
	}

	sfx = &s_knownSfx[ sfxHandle ];

	if( sfx->inMemory == qfalse )
	{
		S_memoryLoad( sfx );
	}

	if( !sfx->soundLength )
	{
		Com_Error( ERR_DROP, "%s has length 0", sfx->soundName );
	}
	VectorCopy( origin, loopSounds[entityNum].origin );
	VectorCopy( velocity, loopSounds[entityNum].velocity );
	loopSounds[entityNum].sfx = sfx;
	loopSounds[entityNum].active = qtrue;
	loopSounds[entityNum].kill = qfalse;
	loopSounds[entityNum].doppler = qfalse;
}

/*
==================
S_AddLoopSounds

Spatialize all of the looping sounds.
All sounds are on the same cycle, so any duplicates can just
sum up the channel multipliers.
==================
*/
void S_AddLoopSounds( void )
{
	int i, j, time;
	int left_total, right_total, left, right;
	channel_t   *ch;
	loopSound_t *loop, *loop2;
	static int  loopFrame;


	numLoopChannels = 0;

	time = Com_Milliseconds();

	loopFrame++;
	for( i = 0; i < MAX_GENTITIES; i++ )
	{
		loop = &loopSounds[i];
		if( !loop->active || loop->mergeFrame == loopFrame )
		{
			continue; // already merged into an earlier sound
		}

		if( loop->kill )
		{
			S_SpatializeOrigin( loop->origin, 127, &left_total, &right_total ); // 3d
		}
		else
		{
			S_SpatializeOrigin( loop->origin, 90, &left_total, &right_total ); // sphere
		}

		loop->sfx->lastTimeUsed = time;

		for( j = ( i + 1 ); j < MAX_GENTITIES; j++ )
		{
			loop2 = &loopSounds[j];
			if( !loop2->active || loop2->doppler || loop2->sfx != loop->sfx )
			{
				continue;
			}
			loop2->mergeFrame = loopFrame;

			if( loop2->kill )
			{
				S_SpatializeOrigin( loop2->origin, 127, &left, &right ); // 3d
			}
			else
			{
				S_SpatializeOrigin( loop2->origin, 90, &left, &right ); // sphere
			}

			loop2->sfx->lastTimeUsed = time;
			left_total += left;
			right_total += right;
		}
		if( left_total == 0 && right_total == 0 )
		{
			continue; // not audible
		}

		// allocate a channel
		ch = &loop_channels[numLoopChannels];

		if( left_total > 255 )
		{
			left_total = 255;
		}
		if( right_total > 255 )
		{
			right_total = 255;
		}

		ch->master_vol = 127;
		ch->leftvol = left_total;
		ch->rightvol = right_total;
		ch->thesfx = loop->sfx;
		ch->doppler = loop->doppler;
		ch->dopplerScale = loop->dopplerScale;
		ch->oldDopplerScale = loop->oldDopplerScale;
		numLoopChannels++;
		if( numLoopChannels == MAX_CHANNELS )
		{
			return;
		}
	}

	/* Spatialize FAKK2 looping sounds with their per-source volume and min_dist */
	for( i = 0; i < s_numFakkLoopSounds; i++ )
	{
		loop = &s_fakkLoopSounds[i];
		if( !loop->active || loop->mergeFrame == loopFrame )
		{
			continue;
		}

		S_SpatializeOriginEx( loop->origin, loop->master_vol, loop->min_dist, &left_total, &right_total );
		loop->sfx->lastTimeUsed = time;

		for( j = i + 1; j < s_numFakkLoopSounds; j++ )
		{
			loop2 = &s_fakkLoopSounds[j];
			if( !loop2->active || loop2->sfx != loop->sfx )
			{
				continue;
			}
			loop2->mergeFrame = loopFrame;
			S_SpatializeOriginEx( loop2->origin, loop2->master_vol, loop2->min_dist, &left, &right );
			loop2->sfx->lastTimeUsed = time;
			left_total += left;
			right_total += right;
		}

		if( left_total == 0 && right_total == 0 )
		{
			continue;
		}

		ch = &loop_channels[numLoopChannels];
		if( left_total > 255 )
		{
			left_total = 255;
		}
		if( right_total > 255 )
		{
			right_total = 255;
		}

		ch->master_vol = loop->master_vol;
		ch->leftvol = left_total;
		ch->rightvol = right_total;
		ch->thesfx = loop->sfx;
		ch->doppler = qfalse;
		ch->dopplerScale = 1.0f;
		ch->oldDopplerScale = 1.0f;
		numLoopChannels++;
		if( numLoopChannels == MAX_CHANNELS )
		{
			return;
		}
	}
}

// =============================================================================

/*
=================
S_ByteSwapRawSamples

If raw data has been loaded in little endien binary form, this must be done.
If raw data was calculated, as with ADPCM, this should not be called.
=================
*/
void S_ByteSwapRawSamples( int samples, int width, int s_channels, const byte *data )
{
	int i;

	if( width != 2 )
	{
		return;
	}
	if( LittleShort( 256 ) == 256 )
	{
		return;
	}

	if( s_channels == 2 )
	{
		samples <<= 1;
	}
	for( i = 0; i < samples; i++ )
	{
		((short *)data )[i] = LittleShort(((short *)data )[i] );
	}
}

portable_samplepair_t *S_GetRawSamplePointer()
{
	return s_rawsamples;
}

/*
============
S_RawSamples

Music streaming
============
*/
void S_RawSamples( int samples, int rate, int width, int s_channels, const byte *data, float volume )
{
	int   i;
	int   src, dst;
	float scale;
	int   intVolume;

	if( !s_soundStarted || s_soundMuted )
	{
		return;
	}

	intVolume = 256 * volume;

	if( s_rawend < s_soundtime )
	{
		Com_DPrintf( "S_RawSamples: resetting minimum: %i < %i\n", s_rawend, s_soundtime );
		s_rawend = s_soundtime;
	}

	scale = (float)rate / dma.speed;

// Com_Printf ("%i < %i < %i\n", s_soundtime, s_paintedtime, s_rawend);
	if( s_channels == 2 && width == 2 )
	{
		if( scale == 1.0 )
		{ // optimized case
			for( i = 0; i < samples; i++ )
			{
				dst = s_rawend & ( MAX_RAW_SAMPLES - 1 );
				s_rawend++;
				s_rawsamples[dst].left = ((short *)data )[i * 2] * intVolume;
				s_rawsamples[dst].right = ((short *)data )[i * 2 + 1] * intVolume;
			}
		}
		else
		{
			for( i = 0;; i++ )
			{
				src = i * scale;
				if( src >= samples )
					break;
				dst = s_rawend & ( MAX_RAW_SAMPLES - 1 );
				s_rawend++;
				s_rawsamples[dst].left = ((short *)data )[src * 2] * intVolume;
				s_rawsamples[dst].right = ((short *)data )[src * 2 + 1] * intVolume;
			}
		}
	}
	else if( s_channels == 1 && width == 2 )
	{
		for( i = 0;; i++ )
		{
			src = i * scale;
			if( src >= samples )
				break;
			dst = s_rawend & ( MAX_RAW_SAMPLES - 1 );
			s_rawend++;
			s_rawsamples[dst].left = ((short *)data )[src] * intVolume;
			s_rawsamples[dst].right = ((short *)data )[src] * intVolume;
		}
	}
	else if( s_channels == 2 && width == 1 )
	{
		intVolume *= 256;

		for( i = 0;; i++ )
		{
			src = i * scale;
			if( src >= samples )
				break;
			dst = s_rawend & ( MAX_RAW_SAMPLES - 1 );
			s_rawend++;
			s_rawsamples[dst].left = ((char *)data )[src * 2] * intVolume;
			s_rawsamples[dst].right = ((char *)data )[src * 2 + 1] * intVolume;
		}
	}
	else if( s_channels == 1 && width == 1 )
	{
		intVolume *= 256;

		for( i = 0;; i++ )
		{
			src = i * scale;
			if( src >= samples )
				break;
			dst = s_rawend & ( MAX_RAW_SAMPLES - 1 );
			s_rawend++;
			s_rawsamples[dst].left = (((byte *)data )[src] - 128 ) * intVolume;
			s_rawsamples[dst].right = (((byte *)data )[src] - 128 ) * intVolume;
		}
	}

	if( s_rawend > s_soundtime + MAX_RAW_SAMPLES )
	{
		Com_DPrintf( "S_RawSamples: overflowed %i > %i\n", s_rawend, s_soundtime );
	}
}

// =============================================================================

/*
=====================
S_UpdateEntityPosition

let the sound system know where an entity currently is
======================
*/
void S_UpdateEntityPosition( int entityNum, const vec3_t origin, qboolean atListener )
{
	if( entityNum < 0 || entityNum >= MAX_GENTITIES )
	{
		Com_Error( ERR_DROP, "S_UpdateEntityPosition: bad entitynum %i", entityNum );
	}
	VectorCopy( origin, loopSounds[entityNum].origin );
	s_entityTime[entityNum] = cls.realtime;
	s_entityAtListener[entityNum] = atListener;
}

/*
============
S_Respatialize

Change the volumes of all the playing sounds for changes in their positions
============
*/
void S_Respatialize( int entityNum, const vec3_t head, vec3_t axis[3], int inwater )
{
	int       i;
	channel_t *ch;
	vec3_t    origin;

	if( !s_soundStarted || s_soundMuted )
	{
		return;
	}

	listener_number = entityNum;
	VectorCopy( head, listener_origin );
	VectorCopy( axis[0], listener_axis[0] );
	VectorCopy( axis[1], listener_axis[1] );
	VectorCopy( axis[2], listener_axis[2] );

	// update spatialization for dynamic sounds
	ch = s_channels;
	for( i = 0; i < MAX_CHANNELS; i++, ch++ )
	{
		if( !ch->thesfx )
		{
			continue;
		}
		// a sound that repeats ends with its entity (ref: 61151acb)
		if( ch->loopBlock && !ch->local && ch->entnum >= 0 && ch->entnum < ENTITYNUM_NONE &&
		    cls.realtime - s_entityTime[ch->entnum] > ENTITY_GONE_MSEC &&
		    cls.realtime - ch->startTime > ENTITY_GONE_MSEC )
		{
			S_StopChannel( ch );
			continue;
		}
		// anything coming from the view entity will always be full volume
		if( S_ChannelIsLocal( ch ))
		{
			ch->leftvol = ch->master_vol;
			ch->rightvol = ch->master_vol;
		}
		else
		{
			S_ChannelOrigin( ch, origin );
			S_SpatializeOriginEx( origin, ch->master_vol, ch->min_dist, &ch->leftvol, &ch->rightvol );
		}
	}

	// add loopsounds
	S_AddLoopSounds();
}

/*
========================
S_ScanChannelStarts

Returns qtrue if any new sounds were started since the last mix
========================
*/
qboolean S_ScanChannelStarts( void )
{
	channel_t *ch;
	int i;
	qboolean  newSamples;

	newSamples = qfalse;
	ch = s_channels;

	for( i = 0; i < MAX_CHANNELS; i++, ch++ )
	{
		if( !ch->thesfx )
		{
			continue;
		}
		// if this channel was just started this frame,
		// set the sample count to it begins mixing
		// into the very first sample
		if( ch->startSample == START_SAMPLE_IMMEDIATE )
		{
			ch->startSample = s_paintedtime;
			newSamples = qtrue;
			continue;
		}

		// one that repeats is never finished; keep its data from being freed
		if( ch->loopBlock )
		{
			ch->thesfx->lastTimeUsed = Com_Milliseconds();
			continue;
		}

		// if it is completely finished by now, clear it
		if( ch->startSample + ( ch->thesfx->soundLength ) <= s_paintedtime )
		{
			S_ChannelFree( ch );
		}
	}

	return newSamples;
}

/*
============
S_Update

Called once each time through the main loop
============
*/
/*
=================
S_SetReverb

The game's room reverb: an EAX environment index and a level from 0 to 1.
Only recorded for now; see the note at s_milesdriver.
=================
*/
static const char *S_ReverbName( int type )
{
	return ( type >= 0 && type < (int)NUM_REVERB_TYPES ) ? s_reverbNames[type] : "unknown";
}

/* the room's reverb to the output, or none with s_reverb 0 */
static void S_ApplyReverb( void )
{
	if( s_reverb )
	{
		s_reverb->modified = qfalse;
	}
	S_AL_SetReverb( ( s_reverb && s_reverb->integer ) ? s_reverbType : -1, s_reverbLevel );
}

void S_SetReverb( int reverb_type, float reverb_level )
{
	if( reverb_type == s_reverbType && reverb_level == s_reverbLevel )
		return;

	s_reverbType = reverb_type;
	s_reverbLevel = reverb_level;
	Com_DPrintf( "reverb: %s at level %.2f\n", S_ReverbName( reverb_type ), reverb_level );
	S_ApplyReverb();
}

/*
=================
S_FadeSound

FAKK2's "fadesound <msec>" server command (ref: 6e144a51): every sound,
the music and the streams included, fades out over that time and stays
silent; 0 ends the fade at once. The game sends it when the player dies and
when the level ends; the client state's reset (the next level, a restart, a
disconnect) ends it.

Fixed: fakk2 divides by the time given, so a negative one makes the
sound louder and louder; here it silences at once.
=================
*/
static qboolean s_fading;
static int      s_fadeStart;
static int      s_fadeTime;

void S_FadeSound( float msec )
{
	if( msec != 0.0f || s_fading )
	{
		Com_DPrintf( "fadesound: %.0f msec\n", msec );
	}
	if( msec == 0.0f )
	{
		s_fading = qfalse;
		return;
	}
	s_fading = qtrue;
	s_fadeStart = cls.realtime;
	s_fadeTime = msec > 1.0f ? (int)msec : 1;
}

/* the fade's volume, 1 down to 0 */
float S_FadeFraction( void )
{
	float frac;

	if( !s_fading )
	{
		return 1.0f;
	}
	frac = 1.0f - (float)( cls.realtime - s_fadeStart ) / s_fadeTime;
	if( frac < 0.0f )
	{
		return 0.0f;
	}
	return frac > 1.0f ? 1.0f : frac;
}

/*
=================
S_ListenerPosition

A world position as OpenAL sees it from the listener: x right, y up,
z back, in metres (a game unit is about an inch)
=================
*/
#define AL_UNITS_TO_METRES 0.0254f

static void S_ListenerPosition( const vec3_t origin, vec3_t out )
{
	vec3_t delta, local;

	VectorSubtract( origin, listener_origin, delta );
	VectorRotate( delta, listener_axis, local );    // forward, left, up
	out[0] = -local[1] * AL_UNITS_TO_METRES;
	out[1] = local[2] * AL_UNITS_TO_METRES;
	out[2] = -local[0] * AL_UNITS_TO_METRES;
}

/*
=================
S_AL_UpdateWorld

With OpenAL sources on (snd_openal.c), gives each new channel its output:
the menus' sounds stay in the mix, the others start on a source. The
listener's own sounds play at its position, unattenuated, as the mixer gives
them: on a source they get the room's reverb, as in fakk2, where every
game sound was a Miles 3D sample.
Every frame it places and sets the volume of the sources and of the looping
sounds.

The gain is what the mixer gives: the distance falloff times the sound's
volume, s_volume and the fade. The mixer pans linearly, so a sound in front
gets half its volume in each ear and the same sound at the side all of it in
one ear; OpenAL pans at constant power, about 0.7 of it in each ear in
front. AL_WORLD_GAIN matches the two in front. Then the mixer's scale: a
full volume sample comes out at about half its value (S_PaintChannelFrom16
with leftvol 127, snd_vol 255).
=================
*/
#define AL_WORLD_GAIN ( 0.494f * 0.5f / 0.707f )

// the listener's own sounds: the mixer gives them their full volume in both
// ears, OpenAL a sound at the listener about 0.7 in each
#define AL_LISTENER_GAIN ( 0.494f / 0.707f )

static void S_AL_UpdateWorld( void )
{
	channel_t   *ch;
	loopSound_t *loop;
	vec3_t      origin, pos;
	float       volume, gain;
	int         i;
	static qboolean wasOn;

	if( !S_AL_SourcesOn())
	{
		if( wasOn )
		{
			// s_alSources was turned off: the mixer takes over the sounds
			// playing, from where they are
			S_AL_StopAll();
			for( i = 0, ch = s_channels; i < MAX_CHANNELS; i++, ch++ )
			{
				ch->output = CH_OUTPUT_MIXER;
			}
			wasOn = qfalse;
		}
		return;
	}
	wasOn = qtrue;

	volume = s_volume->value * S_FadeFraction() * AL_WORLD_GAIN;

	for( i = 0, ch = s_channels; i < MAX_CHANNELS; i++, ch++ )
	{
		if( !ch->thesfx )
		{
			S_AL_ReleaseChannel( i, qfalse );
			continue;
		}
		if( ch->output == CH_OUTPUT_MIXER )
		{
			continue;
		}

		if( S_ChannelIsLocal( ch ))
		{
			VectorClear( pos );
			gain = volume / AL_WORLD_GAIN * AL_LISTENER_GAIN * ch->master_vol / 127.0f;
		}
		else
		{
			S_ChannelOrigin( ch, origin );
			S_ListenerPosition( origin, pos );
			gain = volume * ch->master_vol / 127.0f *
			       S_Attenuation( Distance( origin, listener_origin ), ch->min_dist );
		}

		if( ch->loopBlock && cl_paused->integer )
		{
			gain = 0.0f; // it would go on under the menu that pauses the game
		}

		if( ch->output == CH_OUTPUT_UNDECIDED )
		{
			if( ch->entchannel == CHAN_MENU ||
			    !S_AL_StartChannel( i, ch->thesfx, pos, gain ))
			{
				S_AL_ReleaseChannel( i, qfalse );
				ch->output = CH_OUTPUT_MIXER;
				continue;
			}
			ch->output = CH_OUTPUT_OPENAL;
		}
		else
		{
			S_AL_PlaceChannel( i, pos, gain );
		}
	}

	S_AL_BeginLoops();
	for( i = 0, loop = loopSounds; i < MAX_GENTITIES; i++, loop++ )
	{
		if( !loop->active || !loop->sfx )
		{
			continue;
		}
		// as S_AddLoopSounds: 127 for a 3d loop, 90 for a sphere
		gain = volume * ( loop->kill ? 1.0f : 90.0f / 127.0f ) *
		       S_Attenuation( Distance( loop->origin, listener_origin ), 0.0f );
		if( gain > 0.0f )
		{
			S_ListenerPosition( loop->origin, pos );
			S_AL_AddLoop( loop->sfx, loop->origin, pos, gain );
		}
	}
	for( i = 0, loop = s_fakkLoopSounds; i < s_numFakkLoopSounds; i++, loop++ )
	{
		if( !loop->active || !loop->sfx )
		{
			continue;
		}
		gain = volume * loop->master_vol / 127.0f *
		       S_Attenuation( Distance( loop->origin, listener_origin ), loop->min_dist );
		if( gain > 0.0f )
		{
			S_ListenerPosition( loop->origin, pos );
			S_AL_AddLoop( loop->sfx, loop->origin, pos, gain );
		}
	}
	S_AL_EndLoops();
}

void S_Update( void )
{
	int i;
	int total;
	channel_t *ch;

	if( s_reverb && s_reverb->modified )
	{
		S_ApplyReverb();
	}

	if( !s_soundStarted || s_soundMuted )
	{
		Com_DPrintf( "not started or muted\n" );
		return;
	}

	//
	// debugging output
	//
	if( s_show->integer == 2 )
	{
		total = 0;
		ch = s_channels;
		for( i = 0; i < MAX_CHANNELS; i++, ch++ )
		{
			if( ch->thesfx && ( ch->leftvol || ch->rightvol ))
			{
				Com_Printf( "%f %f %s\n", ch->leftvol, ch->rightvol, ch->thesfx->soundName );
				total++;
			}
		}

		Com_Printf( "----(%i)---- painted: %i\n", total, s_paintedtime );
	}

	// add raw data from streamed samples
	S_UpdateBackgroundTrack();

	// mix some sound
	S_Update_();
}

void S_GetSoundtime( void )
{
	int samplepos;
	static int buffers;
	static int oldsamplepos;
	int fullsamples;

	// an OpenAL stream says itself where the device is and where painting
	// goes on (see snd_openal.c)
	if( S_AL_StreamTimes( &s_soundtime, &s_paintedtime ))
	{
		return;
	}

	fullsamples = dma.samples / dma.channels;

	// it is possible to miscount buffers if it has wrapped twice between
	// calls to S_Update.  Oh well.
	samplepos = SNDDMA_GetDMAPos();
	if( samplepos < oldsamplepos )
	{
		buffers++; // buffer wrapped

		if( s_paintedtime > 0x40000000 )
		{ // time to chop things off to avoid 32 bit limits
			buffers = 0;
			s_paintedtime = fullsamples;
			S_StopAllSounds();
		}
	}
	oldsamplepos = samplepos;

	s_soundtime = buffers * fullsamples + samplepos / dma.channels;

#if 0
// check to make sure that we haven't overshot
	if( s_paintedtime < s_soundtime )
	{
		Com_DPrintf( "S_Update_ : overflow\n" );
		s_paintedtime = s_soundtime;
	}
#endif

	if( dma.submission_chunk < 256 )
	{
		s_paintedtime = s_soundtime + s_mixPreStep->value * dma.speed;
	}
	else
	{
		s_paintedtime = s_soundtime + dma.submission_chunk;
	}
}

void S_Update_( void )
{
	unsigned     endtime;
	int          samps;
	static float lastTime = 0.0f;
	float        ma, op;
	float        thisTime, sane;
	static int   ot = -1;

	if( !s_soundStarted || s_soundMuted )
	{
		return;
	}

	thisTime = Com_Milliseconds();

	S_AL_CheckDevice();

	// Updates s_soundtime
	S_GetSoundtime();

	if( s_soundtime == ot )
	{
		return;
	}
	ot = s_soundtime;

	// clear any sound effects that end before the current time,
	// and start any new sounds
	S_ScanChannelStarts();

	// hand the world sounds to OpenAL before the mixer paints
	S_AL_UpdateWorld();

	sane = thisTime - lastTime;
	if( sane < 11 )
	{
		sane = 11; // 85hz
	}

	ma = s_mixahead->value * dma.speed;
	op = s_mixPreStep->value + sane * dma.speed * 0.01;

	if( op < ma )
	{
		ma = op;
	}

	// mix ahead of current position
	endtime = s_soundtime + ma;

	// mix to an even submission block size
	endtime = ( endtime + dma.submission_chunk - 1 )
		  & ~( dma.submission_chunk - 1 );

	// never mix more than the complete buffer
	samps = dma.samples >> ( dma.channels - 1 );
	if( endtime - s_soundtime > samps )
		endtime = s_soundtime + samps;



	SNDDMA_BeginPainting();

	S_PaintChannels( endtime );

	SNDDMA_Submit();

	lastTime = thisTime;
}

/*
===============================================================================

console functions

===============================================================================
*/

void S_Play_f( void )
{
	int  i;
	sfxHandle_t h;
	char name[256];

	i = 1;
	while( i < Cmd_Argc())
	{
		if( !Q_strrchr( Cmd_Argv( i ), '.' ))
		{
			Com_sprintf( name, sizeof( name ), "%s.wav", Cmd_Argv( 1 ));
		}
		else
		{
			Q_strncpyz( name, Cmd_Argv( i ), sizeof( name ));
		}
		h = S_RegisterSound( name, qfalse );
		if( h )
		{
			S_StartLocalSound( h, CHAN_LOCAL_SOUND );
		}
		i++;
	}
}

void S_Music_f( void )
{
	int c;

	c = Cmd_Argc();

	if( c == 2 )
	{
		S_StartBackgroundTrack( Cmd_Argv( 1 ), Cmd_Argv( 1 ));
		s_backgroundLoop[0] = 0;
	}
	else if( c == 3 )
	{
		S_StartBackgroundTrack( Cmd_Argv( 1 ), Cmd_Argv( 2 ));
	}
	else
	{
		Com_Printf( "music <musicfile> [loopfile]\n" );
		return;
	}

}

void S_SoundList_f( void )
{
	int   i;
	sfx_t *sfx;
	int   size, total;
	char  type[4][16];
	char  mem[2][16];

	strcpy( type[0], "16bit" );
	strcpy( type[1], "adpcm" );
	strcpy( type[2], "daub4" );
	strcpy( type[3], "mulaw" );
	strcpy( mem[0], "paged out" );
	strcpy( mem[1], "resident " );
	total = 0;
	for( sfx = s_knownSfx, i = 0; i < s_numSfx; i++, sfx++ )
	{
		size = sfx->soundLength;
		total += size;
		Com_Printf( "%6i[%s] : %s[%s]\n", size, type[sfx->soundCompressionMethod], sfx->soundName, mem[sfx->inMemory] );
	}
	Com_Printf( "Total resident: %i\n", total );
	S_DisplayFreeMemory();
}

/*
===============================================================================

background music functions

===============================================================================
*/

int FGetLittleLong( fileHandle_t f )
{
	int v;

	FS_Read( &v, sizeof( v ), f );

	return LittleLong( v );
}

int FGetLittleShort( fileHandle_t f )
{
	short v;

	FS_Read( &v, sizeof( v ), f );

	return LittleShort( v );
}

// returns the length of the data in the chunk, or 0 if not found
int S_FindWavChunk( fileHandle_t f, char *chunk )
{
	char name[5];
	int  len;
	int  r;

	name[4] = 0;
	len = 0;
	r = FS_Read( name, 4, f );
	if( r != 4 )
	{
		return 0;
	}
	len = FGetLittleLong( f );
	if( len < 0 || len > 0xfffffff )
	{
		len = 0;
		return 0;
	}
	len = ( len + 1 ) & ~1; // pad to word boundary
//	s_nextWavChunk += len + 8;

	if( strcmp( name, chunk ))
	{
		return 0;
	}

	return len;
}

/*
======================
S_StopBackgroundTrack
======================
*/
void S_StopBackgroundTrack( void )
{
	S_Music_Stop();
	if( !s_backgroundFile )
	{
		return;
	}
	Sys_EndStreamedFile( s_backgroundFile );
	FS_FCloseFile( s_backgroundFile );
	s_backgroundFile = 0;
	s_rawend = 0;
}

/*
======================
S_StartBackgroundTrack
======================
*/
void S_StartBackgroundTrack( const char *intro, const char *loop )
{
	int  len;
	char dump[16];
	char name[MAX_QPATH];

	if( !intro )
	{
		intro = "";
	}
	if( !loop || !loop[0] )
	{
		loop = intro;
	}
	Com_DPrintf( "S_StartBackgroundTrack( %s, %s )\n", intro, loop );

	Q_strncpyz( name, intro, sizeof( name ) - 4 );
	COM_DefaultExtension( name, sizeof( name ), ".wav" );

	if( !intro[0] )
	{
		return;
	}

	Q_strncpyz( s_backgroundLoop, loop, sizeof( s_backgroundLoop ));

	// close the background track, but DON'T reset s_rawend
	// if restarting the same back ground track
	if( s_backgroundFile )
	{
		Sys_EndStreamedFile( s_backgroundFile );
		FS_FCloseFile( s_backgroundFile );
		s_backgroundFile = 0;
	}

	//
	// open up a wav file and get all the info
	//
	FS_FOpenFileRead( name, &s_backgroundFile, qtrue );
	if( !s_backgroundFile )
	{
		Com_Printf( S_COLOR_YELLOW "WARNING: couldn't open music file %s\n", name );
		return;
	}

	// skip the riff wav header

	FS_Read( dump, 12, s_backgroundFile );

	if( !S_FindWavChunk( s_backgroundFile, "fmt " ))
	{
		Com_Printf( "No fmt chunk in %s\n", name );
		FS_FCloseFile( s_backgroundFile );
		s_backgroundFile = 0;
		return;
	}

	// save name for soundinfo
	s_backgroundInfo.format = FGetLittleShort( s_backgroundFile );
	s_backgroundInfo.channels = FGetLittleShort( s_backgroundFile );
	s_backgroundInfo.rate = FGetLittleLong( s_backgroundFile );
	FGetLittleLong( s_backgroundFile );
	FGetLittleShort( s_backgroundFile );
	s_backgroundInfo.width = FGetLittleShort( s_backgroundFile ) / 8;

	if( s_backgroundInfo.format != WAV_FORMAT_PCM )
	{
		FS_FCloseFile( s_backgroundFile );
		s_backgroundFile = 0;
		Com_Printf( "Not a microsoft PCM format wav: %s\n", name );
		return;
	}

	if( s_backgroundInfo.channels != 2 || s_backgroundInfo.rate != 22050 )
	{
		Com_Printf( S_COLOR_YELLOW "WARNING: music file %s is not 22k stereo\n", name );
	}

	if(( len = S_FindWavChunk( s_backgroundFile, "data" )) == 0 )
	{
		FS_FCloseFile( s_backgroundFile );
		s_backgroundFile = 0;
		Com_Printf( "No data chunk in %s\n", name );
		return;
	}

	s_backgroundInfo.samples = len / ( s_backgroundInfo.width * s_backgroundInfo.channels );

	s_backgroundSamples = s_backgroundInfo.samples;

	//
	// start the background streaming
	//
	Sys_BeginStreamedFile( s_backgroundFile, 0x10000 );
}

/*
======================
S_UpdateBackgroundTrack
======================
*/
void S_UpdateBackgroundTrack( void )
{
	int  bufferSamples;
	int  fileSamples;
	byte raw[30000]; // just enough to fit in a mac stack frame
	int  fileBytes;
	int  r;
	static float musicVolume = 0.5f;

	if( !s_backgroundFile )
	{
		S_Music_Update();
		S_CinematicSound_Update();
		return;
	}

	// graeme see if this is OK
	musicVolume = ( musicVolume + ( s_musicVolume->value * 2 )) / 4.0f;

	// don't bother playing anything if musicvolume is 0
	if( musicVolume <= 0 )
	{
		return;
	}

	// see how many samples should be copied into the raw buffer
	if( s_rawend < s_soundtime )
	{
		s_rawend = s_soundtime;
	}

	while( s_rawend < s_soundtime + MAX_RAW_SAMPLES )
	{
		bufferSamples = MAX_RAW_SAMPLES - ( s_rawend - s_soundtime );

		// decide how much data needs to be read from the file
		fileSamples = bufferSamples * s_backgroundInfo.rate / dma.speed;

		// don't try and read past the end of the file
		if( fileSamples > s_backgroundSamples )
		{
			fileSamples = s_backgroundSamples;
		}

		// our max buffer size
		fileBytes = fileSamples * ( s_backgroundInfo.width * s_backgroundInfo.channels );
		if( fileBytes > sizeof( raw ))
		{
			fileBytes = sizeof( raw );
			fileSamples = fileBytes / ( s_backgroundInfo.width * s_backgroundInfo.channels );
		}

		r = Sys_StreamedRead( raw, 1, fileBytes, s_backgroundFile );
		if( r != fileBytes )
		{
			Com_Printf( "StreamedRead failure on music track\n" );
			S_StopBackgroundTrack();
			return;
		}

		// byte swap if needed
		S_ByteSwapRawSamples( fileSamples, s_backgroundInfo.width, s_backgroundInfo.channels, raw );

		// add to raw buffer
		S_RawSamples( fileSamples, s_backgroundInfo.rate,
			      s_backgroundInfo.width, s_backgroundInfo.channels, raw, musicVolume );

		s_backgroundSamples -= fileSamples;
		if( !s_backgroundSamples )
		{
			// loop
			if( s_backgroundLoop[0] )
			{
				Sys_EndStreamedFile( s_backgroundFile );
				FS_FCloseFile( s_backgroundFile );
				s_backgroundFile = 0;
				S_StartBackgroundTrack( s_backgroundLoop, s_backgroundLoop );
				if( !s_backgroundFile )
				{
					return; // loop failed to restart
				}
			}
			else
			{
				s_backgroundFile = 0;
				return;
			}
		}
	}
}

/*
======================
S_FreeOldestSound
======================
*/

void S_FreeOldestSound()
{
	int       i, oldest, used;
	sfx_t     *sfx;
	sndBuffer *buffer, *nbuffer;

	oldest = Com_Milliseconds();
	used = 0;

	for( i = 1; i < s_numSfx; i++ )
	{
		sfx = &s_knownSfx[i];
		if( sfx->inMemory && sfx->lastTimeUsed < oldest )
		{
			used = i;
			oldest = sfx->lastTimeUsed;
		}
	}

	sfx = &s_knownSfx[used];

	Com_DPrintf( "S_FreeOldestSound: freeing sound %s\n", sfx->soundName );

	S_AL_FreeSfx( sfx );

	buffer = sfx->soundData;
	while( buffer != NULL )
	{
		nbuffer = buffer->next;
		SND_free( buffer );
		buffer = nbuffer;
	}
	sfx->inMemory = qfalse;
	sfx->soundData = NULL;
}
