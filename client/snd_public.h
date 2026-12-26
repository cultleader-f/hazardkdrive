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


void S_Init( void );
void S_Shutdown( void );

// if origin is NULL, the sound will be dynamically sourced from the entity
void S_StartSound( vec3_t origin, int entnum, int entchannel, sfxHandle_t sfx );
void S_StartSoundEx( vec3_t origin, int entnum, int entchannel, sfxHandle_t sfx, float volume, float min_dist );
void S_StartLocalSound( sfxHandle_t sfx, int channelNum );
// an entity's sound at full volume in both ears: dialog, level-wide sounds
void S_StartEntityLocalSound( int entnum, int entchannel, sfxHandle_t sfx );
// ends at once what the entity plays on that channel
void S_StopSound( int entnum, int entchannel );
// FAKK2's menu channel (SDK q_shared.h): a menu sound stops the one playing
#define CHAN_MENU 9
void S_StartMenuSound( sfxHandle_t sfx );

void S_StartBackgroundTrack( const char *intro, const char *loop );
void S_StopBackgroundTrack( void );

// cinematics and voice-over-network will send raw samples
// 1.0 volume will be direct output of source samples
void S_RawSamples( int samples, int rate, int width, int channels, const byte *data, float volume );

// stop all sounds and the background track
void S_StopAllSounds( void );

// all continuous looping sounds must be added before calling S_Update
void S_ClearLoopingSounds( qboolean killall );
void S_AddLoopingSound( int entityNum, const vec3_t origin, const vec3_t velocity, sfxHandle_t sfx );
void S_AddLoopingSoundEx( const vec3_t origin, const vec3_t velocity, sfxHandle_t sfx, float volume, float min_dist );
void S_AddRealLoopingSound( int entityNum, const vec3_t origin, const vec3_t velocity, sfxHandle_t sfx );
void S_StopLoopingSound( int entityNum );

// recompute the reletive volumes for all running sounds
// reletive to the given entityNum / orientation
void S_Respatialize( int entityNum, const vec3_t origin, vec3_t axis[3], int inwater );

// let the sound system know where an entity currently is
// (atListener: it is where the listener is, as the player's weapons are)
void S_UpdateEntityPosition( int entityNum, const vec3_t origin, qboolean atListener );

void S_Update( void );

void S_DisableSounds( void );
float S_GetSoundLength( const char *name );
byte *S_GetSoundAmplitudes( const char *name, int *numAmplitudes );
void S_SetReverb( int reverb_type, float reverb_level );

// FAKK2's fadesound: everything fades out over msec; 0 ends the fade
void S_FadeSound( float msec );
float S_FadeFraction( void );
void S_Music_NewSoundtrack( const char *name );
void S_Music_UpdateMood( int current_mood, int fallback_mood );
void S_Music_UpdateVolume( float volume, float fade_time );
void S_Music_Update( void );
void S_Music_Stop( void );

qboolean S_CinematicSound_Start( const char *name );
void S_CinematicSound_Stop( void );
void S_CinematicSound_Update( void );

void S_BeginRegistration( void );

// RegisterSound will allways return a valid sample, even if it
// has to create a placeholder.  This prevents continuous filesystem
// checks for missing files
sfxHandle_t S_RegisterSound( const char *sample, qboolean compressed );

void S_DisplayFreeMemory( void );

void S_ClearSoundBuffer( void );

void SNDDMA_Activate( void );

void S_UpdateBackgroundTrack( void );
