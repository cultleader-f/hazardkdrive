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
// snd_local.h -- private sound definations


#include "../qcommon/q_shared.h"
#include "../qcommon/qcommon.h"
#include "snd_public.h"

#define PAINTBUFFER_SIZE 4096                                                   // this is in samples

#define SND_CHUNK_SIZE       1024                               // samples
#define SND_CHUNK_SIZE_FLOAT ( SND_CHUNK_SIZE / 2 )             // floats
#define SND_CHUNK_SIZE_BYTE  ( SND_CHUNK_SIZE * 2 )             // floats

typedef struct
{
	int left; // the final values will be clamped to +/- 0x00ffff00 and shifted down
	int right;
} portable_samplepair_t;

typedef struct adpcm_state
{
	short sample;           /* Previous output value */
	char  index;            /* Index into stepsize table */
} adpcm_state_t;

typedef struct sndBuffer_s
{
	short sndChunk[SND_CHUNK_SIZE];
	struct sndBuffer_s *next;
	int   size;
	adpcm_state_t adpcm;
} sndBuffer;

typedef struct sfx_s
{
	sndBuffer    *soundData;
	qboolean     defaultSound;                              // couldn't be loaded, so use buzz
	qboolean     inMemory;                                  // not in Memory
	qboolean     soundCompressed;                           // not in Memory
	int soundCompressionMethod;
	int soundLength;
	char         soundName[MAX_QPATH];
	int lastTimeUsed;
	struct sfx_s *next;
	unsigned int alBuffer;                                  // OpenAL buffer, 0 until it plays on a source
	int loopStart;                                          // the block that repeats, in samples (S_SetLoopBlock);
	int loopEnd;                                            // its end is not part of it, 0 = plays once
} sfx_t;

typedef struct
{
	int  channels;
	int  samples;                                           // mono samples in buffer
	int  submission_chunk;                                  // don't mix less than this #
	int  samplebits;
	int  speed;
	byte *buffer;
} dma_t;

#define START_SAMPLE_IMMEDIATE 0x7fffffff

typedef struct loopSound_s
{
	vec3_t   origin;
	vec3_t   velocity;
	sfx_t    *sfx;
	int      mergeFrame;
	qboolean active;
	qboolean kill;
	qboolean doppler;
	float    dopplerScale;
	float    oldDopplerScale;
	int      framenum;
	int      master_vol;
	float    min_dist;
} loopSound_t;

typedef struct
{
	int      allocTime;
	int      startSample;                   // START_SAMPLE_IMMEDIATE = set immediately on next mix
	int      entnum;                        // to allow overriding a specific sound
	int      entchannel;                    // to allow overriding a specific sound
	int      leftvol;                       // 0-255 volume after spatialization
	int      rightvol;                      // 0-255 volume after spatialization
	int      master_vol;                    // 0-255 volume before spatialization
	float    dopplerScale;
	float    oldDopplerScale;
	vec3_t   origin;       // only use if fixed_origin is set
	qboolean fixed_origin; // use origin instead of fetching entnum's origin
	sfx_t    *thesfx;      // sfx structure
	qboolean doppler;
	float    min_dist;     // <=0: legacy Q3A linear falloff; >0: FAKK2/Miles 3D min_dist
	int      output;       // CH_OUTPUT_*: who plays it
	qboolean local;        // full volume in both ears, whatever its entity
	qboolean loopBlock;    // repeats its sound's loop block until it is stopped
	int      startTime;    // cls.realtime when it started
} channel_t;

// channel_t.output: a new sound is undecided until S_AL_UpdateWorld gives it
// to an OpenAL source or to the mixer; the mixer paints all but the first
#define CH_OUTPUT_UNDECIDED 0
#define CH_OUTPUT_OPENAL    1
#define CH_OUTPUT_MIXER     2


#define WAV_FORMAT_PCM 1


typedef struct
{
	int format;
	int rate;
	int width;
	int channels;
	int samples;
	int dataofs; // chunk starts this many bytes from file start
} wavinfo_t;


/*
====================================================================

  SYSTEM SPECIFIC FUNCTIONS

====================================================================
*/

// initializes cycling through a DMA buffer and returns information on it
qboolean SNDDMA_Init( void );

// gets the current DMA position
int SNDDMA_GetDMAPos( void );

// shutdown the DMA xfer.
void SNDDMA_Shutdown( void );

void SNDDMA_BeginPainting( void );

void SNDDMA_Submit( void );

// OpenAL output (snd_openal.c): the platform SNDDMA functions hand over to
// these when S_AL_Init succeeds
qboolean S_AL_Init( void );
void S_AL_Shutdown( void );
qboolean S_AL_Active( void );
void S_AL_Submit( void );
qboolean S_AL_StreamTimes( int *soundtime, int *paintedtime );
void S_AL_Info( void );
void S_AL_CheckDevice( void );

// OpenAL world sound sources (snd_openal.c), driven by snd_dma.c
qboolean S_AL_SourcesOn( void );
void S_AL_FreeSfx( sfx_t *sfx );
void S_AL_StopAll( void );
qboolean S_AL_StartChannel( int channel, sfx_t *sfx, const vec3_t pos, float gain );
void S_AL_PlaceChannel( int channel, const vec3_t pos, float gain );
void S_AL_ReleaseChannel( int channel, qboolean stop );
void S_AL_BeginLoops( void );
void S_AL_AddLoop( sfx_t *sfx, const vec3_t origin, const vec3_t pos, float gain );
void S_AL_EndLoops( void );
void S_AL_SetReverb( int type, float level );

// ====================================================================

#define MAX_CHANNELS 96

extern channel_t s_channels[MAX_CHANNELS];
extern channel_t loop_channels[MAX_CHANNELS];
extern int    numLoopChannels;

extern int    s_paintedtime;
extern int    s_rawend;
extern vec3_t listener_forward;
extern vec3_t listener_right;
extern vec3_t listener_up;
extern dma_t  dma;

#define MAX_RAW_SAMPLES 16384
extern portable_samplepair_t s_rawsamples[MAX_RAW_SAMPLES];

extern cvar_t *s_volume;
extern cvar_t *s_nosound;
extern cvar_t *s_khz;
extern cvar_t *s_show;
extern cvar_t *s_mixahead;

extern cvar_t *s_testsound;
extern cvar_t *s_separation;

qboolean S_LoadSound( sfx_t *sfx );
void S_LoadSoundInfos( void );

void SND_free( sndBuffer *v );
sndBuffer *SND_malloc();
void SND_setup();

void S_PaintChannels( int endtime );

void S_memoryLoad( sfx_t *sfx );
portable_samplepair_t *S_GetRawSamplePointer();

// spatializes a channel
void S_Spatialize( channel_t *ch );

// adpcm functions
int S_AdpcmMemoryNeeded( const wavinfo_t *info );
void S_AdpcmEncodeSound( sfx_t *sfx, short *samples );
void S_AdpcmGetSamples( sndBuffer *chunk, short *to );

// wavelet function

#define SENTINEL_MULAW_ZERO_RUN     127
#define SENTINEL_MULAW_FOUR_BIT_RUN 126

void S_FreeOldestSound();

#define NXStream byte

void encodeWavelet( sfx_t *sfx, short *packets );
void decodeWavelet( sndBuffer *stream, short *packets );

void encodeMuLaw( sfx_t *sfx, short *packets );
extern short mulawToShort[256];

extern short *sfxScratchBuffer;
extern sfx_t *sfxScratchPointer;
extern int   sfxScratchIndex;

