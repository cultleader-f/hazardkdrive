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
 * name:		snd_mem.c
 *
 * desc:		sound caching
 *
 * $Archive: /MissionPack/code/client/snd_mem.c $
 *
 *****************************************************************************/

#include "snd_local.h"

#define DR_MP3_IMPLEMENTATION
#define DR_MP3_NO_STDIO
#include "dr_mp3.h"

#define DR_WAV_IMPLEMENTATION
#define DR_WAV_NO_STDIO
#include "dr_wav.h"

#define DEF_COMSOUNDMEGS "8"

/*
===============================================================================

memory management

===============================================================================
*/

static sndBuffer *buffer = NULL;
static sndBuffer *freelist = NULL;
static int inUse = 0;
static int totalInUse = 0;

short      *sfxScratchBuffer = NULL;
sfx_t      *sfxScratchPointer = NULL;
int sfxScratchIndex = 0;

void SND_free( sndBuffer *v )
{
	*(sndBuffer **)v = freelist;
	freelist = (sndBuffer *)v;
	inUse += sizeof( sndBuffer );
}

sndBuffer *SND_malloc()
{
	sndBuffer *v;
redo:
	if( freelist == NULL )
	{
		S_FreeOldestSound();
		goto redo;
	}

	inUse -= sizeof( sndBuffer );
	totalInUse += sizeof( sndBuffer );

	v = freelist;
	freelist = *(sndBuffer **)freelist;
	v->next = NULL;
	return v;
}

void SND_setup()
{
	sndBuffer *p, *q;
	cvar_t    *cv;
	int scs;

	cv = Cvar_Get( "com_soundMegs", DEF_COMSOUNDMEGS, CVAR_LATCH | CVAR_ARCHIVE );

	scs = ( cv->integer * 1536 );

	buffer = malloc( scs * sizeof( sndBuffer ));
	// allocate the stack based hunk allocator
	sfxScratchBuffer = malloc( SND_CHUNK_SIZE * sizeof( short ) * 4 ); // Hunk_Alloc(SND_CHUNK_SIZE * sizeof(short) * 4);
	sfxScratchPointer = NULL;

	inUse = scs * sizeof( sndBuffer );
	p = buffer;
	;
	q = p + scs;
	while( --q > p )
		*(sndBuffer **)q = q - 1;

	*(sndBuffer **)q = NULL;
	freelist = p + scs - 1;

	Com_Printf( "Sound memory manager started\n" );
}

/*
===============================================================================

WAV loading

===============================================================================
*/

static byte *data_p;
static byte *iff_end;
static byte *last_chunk;
static byte *iff_data;
static int  iff_chunk_len;

static short GetLittleShort( void )
{
	short val = 0;
	val = *data_p;
	val = val + ( *( data_p + 1 ) << 8 );
	data_p += 2;
	return val;
}

static int GetLittleLong( void )
{
	int val = 0;
	val = *data_p;
	val = val + ( *( data_p + 1 ) << 8 );
	val = val + ( *( data_p + 2 ) << 16 );
	val = val + ( *( data_p + 3 ) << 24 );
	data_p += 4;
	return val;
}

static void FindNextChunk( char *name )
{
	while( 1 )
	{
		data_p = last_chunk;

		if( data_p >= iff_end )
		{ // didn't find the chunk
			data_p = NULL;
			return;
		}

		data_p += 4;
		iff_chunk_len = GetLittleLong();
		if( iff_chunk_len < 0 )
		{
			data_p = NULL;
			return;
		}
		data_p -= 8;
		last_chunk = data_p + 8 + (( iff_chunk_len + 1 ) & ~1 );
		if( !strncmp((char *)data_p, name, 4 ))
			return;
	}
}

static void FindChunk( char *name )
{
	last_chunk = iff_data;
	FindNextChunk( name );
}

/*
============
GetWavinfo
============
*/
static wavinfo_t GetWavinfo( char *name, byte *wav, int wavlength )
{
	wavinfo_t info;

	Com_Memset( &info, 0, sizeof( info ));

	if( !wav )
		return info;

	iff_data = wav;
	iff_end = wav + wavlength;

// find "RIFF" chunk
	FindChunk( "RIFF" );
	if( !( data_p && !strncmp((char *)data_p + 8, "WAVE", 4 )))
	{
		Com_Printf( "Missing RIFF/WAVE chunks\n" );
		return info;
	}

// get "fmt " chunk
	iff_data = data_p + 12;
// DumpChunks ();

	FindChunk( "fmt " );
	if( !data_p )
	{
		Com_Printf( "Missing fmt chunk\n" );
		return info;
	}
	data_p += 8;
	info.format = GetLittleShort();
	info.channels = GetLittleShort();
	info.rate = GetLittleLong();
	data_p += 4 + 2;
	info.width = GetLittleShort() / 8;

	if( info.format != 1 )
	{
		Com_Printf( "Microsoft PCM format only\n" );
		return info;
	}


// find data chunk
	FindChunk( "data" );
	if( !data_p )
	{
		Com_Printf( "Missing data chunk\n" );
		return info;
	}

	data_p += 4;
	info.samples = GetLittleLong() / info.width;
	info.dataofs = data_p - wav;

	return info;
}

/*
================
ResampleSfx

resample / decimate to the current source rate
================
*/
static void ResampleSfx( sfx_t *sfx, int inrate, int inwidth, byte *data, qboolean compressed )
{
	int       outcount;
	int       srcsample;
	float     stepscale;
	int       i;
	int       sample, samplefrac, fracstep;
	int       part;
	sndBuffer *chunk;

	stepscale = (float)inrate / dma.speed; // this is usually 0.5, 1, or 2

	outcount = sfx->soundLength / stepscale;
	sfx->soundLength = outcount;

	samplefrac = 0;
	fracstep = stepscale * 256;
	chunk = sfx->soundData;

	for( i = 0; i < outcount; i++ )
	{
		srcsample = samplefrac >> 8;
		samplefrac += fracstep;
		if( inwidth == 2 )
		{
			sample = LittleShort(((short *)data )[srcsample] );
		}
		else
		{
			sample = (int)((unsigned char)( data[srcsample] ) - 128 ) << 8;
		}
		part = ( i & ( SND_CHUNK_SIZE - 1 ));
		if( part == 0 )
		{
			sndBuffer *newchunk;
			newchunk = SND_malloc();
			if( chunk == NULL )
			{
				sfx->soundData = newchunk;
			}
			else
			{
				chunk->next = newchunk;
			}
			chunk = newchunk;
		}

		chunk->sndChunk[part] = sample;
	}
}

/*
================
ResampleSfx

resample / decimate to the current source rate
================
*/
static int ResampleSfxRaw( short *sfx, int inrate, int inwidth, int samples, byte *data )
{
	int   outcount;
	int   srcsample;
	float stepscale;
	int   i;
	int   sample, samplefrac, fracstep;

	stepscale = (float)inrate / dma.speed; // this is usually 0.5, 1, or 2

	outcount = samples / stepscale;

	samplefrac = 0;
	fracstep = stepscale * 256;

	for( i = 0; i < outcount; i++ )
	{
		srcsample = samplefrac >> 8;
		samplefrac += fracstep;
		if( inwidth == 2 )
		{
			sample = LittleShort(((short *)data )[srcsample] );
		}
		else
		{
			sample = (int)((unsigned char)( data[srcsample] ) - 128 ) << 8;
		}
		sfx[i] = sample;
	}
	return outcount;
}

// =============================================================================

static void S_DownmixToMonoS16( short *pcm, int frames, int channels )
{
	int i, c;
	for ( i = 0; i < frames; i++ )
	{
		int sum = 0;
		for ( c = 0; c < channels; c++ )
		{
			sum += pcm[i * channels + c];
		}
		pcm[i] = (short)( sum / channels );
	}
}

static qboolean S_IsMp3PathOrData( const char *name, const byte *data, int size )
{
	if ( name )
	{
		int len = (int)strlen( name );
		if ( len >= 4 && !Q_stricmp( name + len - 4, ".mp3" ) )
		{
			return qtrue;
		}
	}
	if ( size >= 4 && memcmp( data, "RIFF", 4 ) != 0 )
	{
		return qtrue;
	}
	return qfalse;
}

static qboolean S_DecodeWithDrLibs( const char *name, const byte *data, int size,
                                    short **outPcm, wavinfo_t *outInfo, int *outKind )
{
	*outPcm = NULL;
	*outKind = 0;
	Com_Memset( outInfo, 0, sizeof( *outInfo ) );

	if ( !data || size <= 0 )
	{
		return qfalse;
	}

	if ( S_IsMp3PathOrData( name, data, size ) )
	{
		drmp3_config cfg;
		drmp3_uint64 totalFrames = 0;
		drmp3_int16 *pcm = drmp3_open_memory_and_read_pcm_frames_s16( data, (size_t)size, &cfg, &totalFrames, NULL );
		if ( pcm && totalFrames > 0 && cfg.channels > 0 && cfg.sampleRate > 0 )
		{
			int frames = (int)totalFrames;
			if ( cfg.channels > 1 )
			{
				S_DownmixToMonoS16( pcm, frames, (int)cfg.channels );
			}
			outInfo->format = 1;
			outInfo->rate = (int)cfg.sampleRate;
			outInfo->width = 2;
			outInfo->channels = 1;
			outInfo->samples = frames;
			outInfo->dataofs = 0;
			*outPcm = pcm;
			*outKind = 1;
			return qtrue;
		}
		if ( pcm )
		{
			drmp3_free( pcm, NULL );
		}
		return qfalse;
	}
	else
	{
		unsigned int channels = 0;
		unsigned int sampleRate = 0;
		drwav_uint64 totalFrames = 0;
		drwav_int16 *pcm = drwav_open_memory_and_read_pcm_frames_s16( data, (size_t)size, &channels, &sampleRate, &totalFrames, NULL );
		if ( pcm && totalFrames > 0 && channels > 0 && sampleRate > 0 )
		{
			int frames = (int)totalFrames;
			if ( channels > 1 )
			{
				S_DownmixToMonoS16( pcm, frames, (int)channels );
			}
			outInfo->format = 1;
			outInfo->rate = (int)sampleRate;
			outInfo->width = 2;
			outInfo->channels = 1;
			outInfo->samples = frames;
			outInfo->dataofs = 0;
			*outPcm = pcm;
			*outKind = 2;
			return qtrue;
		}
		if ( pcm )
		{
			drwav_free( pcm, NULL );
		}
		return qfalse;
	}
}

float S_GetSoundLength( const char *name )
{
	byte *data = NULL;
	int size;
	float duration = 0.0f;

	if ( !name || !name[0] )
	{
		return 0.0f;
	}
	size = FS_ReadFile( name, (void **)&data );
	if ( !data || size <= 0 )
	{
		return 0.0f;
	}

	if ( S_IsMp3PathOrData( name, data, size ) )
	{
		drmp3 mp3;
		if ( drmp3_init_memory( &mp3, data, (size_t)size, NULL ) )
		{
			drmp3_uint64 frames = drmp3_get_pcm_frame_count( &mp3 );
			if ( mp3.sampleRate > 0 && frames > 0 )
			{
				duration = (float)frames / (float)mp3.sampleRate;
			}
			drmp3_uninit( &mp3 );
		}
	}
	else
	{
		drwav wav;
		if ( drwav_init_memory( &wav, data, (size_t)size, NULL ) )
		{
			if ( wav.sampleRate > 0 && wav.totalPCMFrameCount > 0 )
			{
				duration = (float)wav.totalPCMFrameCount / (float)wav.sampleRate;
			}
			drwav_uninit( &wav );
		}
	}

	FS_FreeFile( data );
	return duration;
}

byte *S_GetSoundAmplitudes( const char *name, int *numAmplitudes )
{
	static byte s_lipAmps[4096];
	char lipPath[MAX_QPATH];
	char *lipText = NULL;
	byte *data = NULL;
	short *decodedPcm = NULL;
	wavinfo_t info;
	int decodedKind = 0;
	int size, count = 0;

	if ( numAmplitudes )
	{
		*numAmplitudes = 0;
	}
	if ( !name || !name[0] )
	{
		return NULL;
	}

	/* 1. Try precomputed Ritual .lip text file (duration, count, byte amplitudes at 20 Hz) */
	COM_StripExtension( name, lipPath );
	Q_strcat( lipPath, sizeof( lipPath ), ".lip" );
	if ( FS_ReadFile( lipPath, (void **)&lipText ) > 0 && lipText )
	{
		char *p = lipText;
		int i;
		COM_ParseExt( &p, qtrue ); /* duration */
		count = atoi( COM_ParseExt( &p, qtrue ) );
		if ( count > (int)sizeof( s_lipAmps ) )
		{
			count = (int)sizeof( s_lipAmps );
		}
		for ( i = 0; i < count && p && *p; i++ )
		{
			int v = atoi( COM_ParseExt( &p, qtrue ) );
			if ( v < 0 ) v = 0;
			if ( v > 255 ) v = 255;
			s_lipAmps[i] = (byte)v;
		}
		count = i;
		FS_FreeFile( lipText );
		if ( count > 0 )
		{
			if ( numAmplitudes ) *numAmplitudes = count;
			return s_lipAmps;
		}
	}

	/* 2. Compute 20 Hz peak amplitude envelope directly from decoded MP3/WAV PCM */
	size = FS_ReadFile( name, (void **)&data );
	if ( !data || size <= 0 )
	{
		return NULL;
	}
	if ( S_DecodeWithDrLibs( name, data, size, &decodedPcm, &info, &decodedKind ) &&
	     decodedPcm && info.samples > 0 && info.rate > 0 )
	{
		int step = info.rate / 20;
		int pos, w;
		if ( step < 1 ) step = 1;
		for ( pos = 0; pos < info.samples && count < (int)sizeof( s_lipAmps ); pos += step )
		{
			int end = pos + step;
			int peak = 0;
			int val;
			if ( end > info.samples ) end = info.samples;
			for ( w = pos; w < end; w++ )
			{
				int s = decodedPcm[w];
				if ( s < 0 ) s = -s;
				if ( s > peak ) peak = s;
			}
			/* Scale speech PCM (typical peaks ~10k-20k) into 0..255 mouth amplitude */
			val = ( peak * 255 ) / 16384;
			if ( val > 255 ) val = 255;
			s_lipAmps[count++] = (byte)val;
		}
		if ( decodedKind == 1 ) drmp3_free( decodedPcm, NULL );
		else if ( decodedKind == 2 ) drwav_free( decodedPcm, NULL );
	}
	FS_FreeFile( data );

	if ( count > 0 )
	{
		if ( numAmplitudes ) *numAmplitudes = count;
		return s_lipAmps;
	}
	return NULL;
}

/*
===============================================================================

Sound infos: global/sound0.txt to sound9.txt

===============================================================================
*/

#define MAX_SOUND_LOOPS   256
#define MAX_SOUND_DEFINES 64

typedef struct
{
	char name[MAX_QPATH];
	int  start;             // in bytes of the file's sample data
	int  end;               // -1: the end of the sound
} soundLoop_t;

static soundLoop_t s_soundLoops[MAX_SOUND_LOOPS];
static int         s_numSoundLoops;

typedef struct
{
	char name[MAX_QPATH];
	char value[MAX_QPATH];
} soundDefine_t;

/* the next word, with the "$name$" of a "$define name value" replaced */
static void S_SoundInfoToken( char **text, const soundDefine_t *defines, int numDefines, char *out, int size )
{
	const char *in = COM_ParseExt( text, qtrue );
	const char *end;
	int        i, len;

	out[0] = 0;
	while( *in )
	{
		len = 0;
		if( in[0] == '$' && ( end = strchr( in + 1, '$' )) != NULL )
		{
			len = end - in - 1;
			for( i = 0; i < numDefines; i++ )
			{
				if( (int)strlen( defines[i].name ) == len && !Q_stricmpn( defines[i].name, in + 1, len ))
				{
					break;
				}
			}
			if( i < numDefines )
			{
				Q_strcat( out, size, defines[i].value );
				in = end + 1;
				continue;
			}
		}
		len = strlen( out );
		if( len + 1 < size )
		{
			out[len] = *in;
			out[len + 1] = 0;
		}
		in++;
	}
}

/*
==============
S_LoadSoundInfos

Which sounds have a loop block: "sound <file>", then "loopstart <byte>" and
"loopend <byte>", offsets in the file's sample data. The infos' other values
(mindist, volume, maxnumber, maxfactor, localsound and the defaults) are not
used yet (ref: 678f7fe7)
==============
*/
void S_LoadSoundInfos( void )
{
	static soundDefine_t defines[MAX_SOUND_DEFINES];
	soundLoop_t *loop;
	char        *file, *text;
	char        path[MAX_QPATH], sound[MAX_QPATH], token[MAX_QPATH];
	qboolean    start;
	int         i, numDefines;

	s_numSoundLoops = 0;
	for( i = 0; i < 10; i++ )
	{
		Com_sprintf( path, sizeof( path ), "global/sound%d.txt", i );
		if( FS_ReadFile( path, (void **)&file ) < 0 || !file )
		{
			continue;
		}
		Com_DPrintf( "Loading %s\n", path );

		text = file;
		numDefines = 0;
		sound[0] = 0;
		loop = NULL;
		COM_BeginParseSession( path );
		while( 1 )
		{
			S_SoundInfoToken( &text, defines, numDefines, token, sizeof( token ));
			if( !token[0] )
			{
				break;
			}
			if( !Q_stricmp( token, "$define" ))
			{
				soundDefine_t define;

				S_SoundInfoToken( &text, defines, numDefines, define.name, sizeof( define.name ));
				S_SoundInfoToken( &text, defines, numDefines, define.value, sizeof( define.value ));
				if( numDefines < MAX_SOUND_DEFINES )
				{
					defines[numDefines++] = define;
				}
				else
				{
					Com_Printf( S_COLOR_YELLOW "WARNING: too many defines in %s\n", path );
				}
			}
			else if( !Q_stricmp( token, "sound" ))
			{
				S_SoundInfoToken( &text, defines, numDefines, sound, sizeof( sound ));
				loop = NULL;
			}
			else if( !Q_stricmp( token, "loopstart" ) || !Q_stricmp( token, "loopend" ))
			{
				start = !Q_stricmp( token, "loopstart" );
				S_SoundInfoToken( &text, defines, numDefines, token, sizeof( token ));
				if( !loop )
				{
					if( !sound[0] || s_numSoundLoops == MAX_SOUND_LOOPS )
					{
						Com_Printf( S_COLOR_YELLOW "WARNING: %s: loop of '%s' ignored\n", path, sound );
						continue;
					}
					loop = &s_soundLoops[s_numSoundLoops++];
					Q_strncpyz( loop->name, sound, sizeof( loop->name ));
					loop->start = -1;
					loop->end = -1;
				}
				if( start )
				{
					loop->start = atoi( token );
				}
				else
				{
					loop->end = atoi( token );
				}
			}
		}
		FS_FreeFile( file );
	}
	Com_DPrintf( "%i sounds with a loop\n", s_numSoundLoops );
}

/*
==============
S_SetLoopBlock

The sound's loop block, from bytes of its file to samples as loaded. An end
past the sound's own is its own: some of FAKK2's are.
==============
*/
static void S_SetLoopBlock( sfx_t *sfx, byte *data, int size )
{
	const soundLoop_t *loop;
	wavinfo_t info;
	int       i, frame;
	double    scale;

	sfx->loopStart = sfx->loopEnd = 0;

	for( i = 0, loop = s_soundLoops; i < s_numSoundLoops; i++, loop++ )
	{
		if( !Q_stricmp( loop->name, sfx->soundName ))
		{
			break;
		}
	}
	if( i == s_numSoundLoops || loop->start < 0 || sfx->soundCompressionMethod != 0 )
	{
		return;
	}
	if( size < 4 || memcmp( data, "RIFF", 4 ))
	{
		return;
	}

	info = GetWavinfo( sfx->soundName, data, size );
	frame = info.width * info.channels;
	if( frame <= 0 || info.rate <= 0 )
	{
		return;
	}

	scale = (double)dma.speed / info.rate;
	sfx->loopStart = (int)( loop->start / frame * scale );
	sfx->loopEnd = loop->end < 0 ? sfx->soundLength : (int)( loop->end / frame * scale );
	if( sfx->loopEnd > sfx->soundLength )
	{
		sfx->loopEnd = sfx->soundLength;
	}
	if( sfx->loopStart >= sfx->loopEnd )
	{
		Com_Printf( S_COLOR_YELLOW "WARNING: %s has a bad loop, not looped\n", sfx->soundName );
		sfx->loopStart = sfx->loopEnd = 0;
	}
}

/*
==============
S_LoadSound

The filename may be different than sfx->name in the case
of a forced fallback of a player specific sound
==============
*/
qboolean S_LoadSound( sfx_t *sfx )
{
	byte      *data;
	byte      *pcmBytes;
	short     *decodedPcm = NULL;
	short     *samples = NULL;
	int       decodedKind = 0;
	wavinfo_t info;
	int size;
	int t0 = ( com_hitchlog && com_hitchlog->integer > 0 ) ? Sys_Milliseconds() : 0;

	// player specific sounds are never directly loaded
	if( sfx->soundName[0] == '*' )
	{
		return qfalse;
	}

	// load it in
	size = FS_ReadFile( sfx->soundName, (void **)&data );
	if( !data )
	{
		return qfalse;
	}

	if ( S_DecodeWithDrLibs( sfx->soundName, data, size, &decodedPcm, &info, &decodedKind ) )
	{
		pcmBytes = (byte *)decodedPcm;
	}
	else
	{
		info = GetWavinfo( sfx->soundName, data, size );
		if( info.channels != 1 )
		{
			Com_Printf( "%s is a stereo wav file\n", sfx->soundName );
			FS_FreeFile( data );
			return qfalse;
		}
		pcmBytes = data + info.dataofs;
	}

	// a wav with an empty data chunk is a deliberate silence: FAKK2's
	// sound/misc/null.wav is the "no sound" pick in random alias sets. Load
	// it as one silent sample instead of failing over to the default sound.
	if( info.samples == 0 && info.rate > 0 && decodedKind == 0 )
	{
		sfx->soundCompressionMethod = 0;
		sfx->soundData = SND_malloc();
		Com_Memset( sfx->soundData->sndChunk, 0, sizeof( sfx->soundData->sndChunk ));
		sfx->soundLength = 1;
		sfx->lastTimeUsed = Com_Milliseconds() + 1;
		FS_FreeFile( data );
		return qtrue;
	}

	if( info.samples <= 0 || info.rate <= 0 )
	{
		if ( decodedKind == 1 ) drmp3_free( decodedPcm, NULL );
		else if ( decodedKind == 2 ) drwav_free( decodedPcm, NULL );
		FS_FreeFile( data );
		return qfalse;
	}

	if( info.width == 1 )
	{
		Com_DPrintf( S_COLOR_YELLOW "WARNING: %s is a 8 bit wav file\n", sfx->soundName );
	}

	if( info.rate != 22050 )
	{
		Com_DPrintf( S_COLOR_YELLOW "WARNING: %s is not a 22kHz wav file\n", sfx->soundName );
	}

	sfx->lastTimeUsed = Com_Milliseconds() + 1;

	// each of these compression schemes works just fine
	// but the 16bit quality is much nicer and with a local
	// install assured we can rely upon the sound memory
	// manager to do the right thing for us and page
	// sound in as needed

	if( sfx->soundCompressed == qtrue )
	{
		samples = Hunk_AllocateTempMemory( info.samples * sizeof( short ) * 2 );
		sfx->soundCompressionMethod = 1;
		sfx->soundData = NULL;
		sfx->soundLength = ResampleSfxRaw( samples, info.rate, info.width, info.samples, pcmBytes );
		S_AdpcmEncodeSound( sfx, samples );
		Hunk_FreeTempMemory( samples );
	}
	else
	{
		sfx->soundCompressionMethod = 0;
		sfx->soundLength = info.samples;
		sfx->soundData = NULL;
		ResampleSfx( sfx, info.rate, info.width, pcmBytes, qfalse );
	}
	S_SetLoopBlock( sfx, data, size );

	if ( decodedKind == 1 )
	{
		drmp3_free( decodedPcm, NULL );
	}
	else if ( decodedKind == 2 )
	{
		drwav_free( decodedPcm, NULL );
	}
	FS_FreeFile( data );

	if ( com_hitchlog && com_hitchlog->integer > 0 )
	{
		int dt = Sys_Milliseconds() - t0;
		if ( dt >= com_hitchlog->integer )
		{
			Com_Printf( "HITCH: S_LoadSound(%s) %ims\n", sfx->soundName, dt );
		}
	}
	return qtrue;
}

void S_DisplayFreeMemory()
{
	Com_Printf( "%d bytes free sound buffer memory, %d total used\n", inUse, totalInUse );
}

/*
===============================================================================

FAKK2 / Alice Dynamic Music (.mus soundtrack + streaming MP3)

===============================================================================
*/

#define MUSIC_MAX_MOODS 16

typedef struct
{
	char     filename[MAX_QPATH];
	qboolean loop;
	qboolean interrupt;
	qboolean restart;
	float    volume;
	float    fadetime;
} music_track_t;

typedef struct
{
	char          soundtrackName[MAX_QPATH];
	char          basePath[MAX_QPATH];
	music_track_t tracks[MUSIC_MAX_MOODS];

	int           requestedMood;
	int           currentMood;
	int           fallbackMood;
	char          playingFile[MAX_QPATH];

	qboolean      active;
	drmp3         mp3;
	byte          *fileBuf;
	int           fileSize;

	float         trackVol;
	float         trackTargetVol;
	float         trackFadeRate;

	float         masterVol;
	float         masterTargetVol;
	float         masterFadeRate;
	int           lastUpdateMs;
} music_state_t;

static music_state_t s_music;

static int S_Music_MoodNameToNum( const char *name )
{
	static const char *moodNames[MUSIC_MAX_MOODS] = {
		"none", "normal", "action", "suspense", "mystery",
		"success", "failure", "surprise", "special",
		"aux1", "aux2", "aux3", "aux4", "aux5", "aux6", "aux7"
	};
	int i;
	if ( !name ) return 0;
	for ( i = 0; i < MUSIC_MAX_MOODS; i++ )
	{
		if ( !Q_stricmp( name, moodNames[i] ) )
		{
			return i;
		}
	}
	return 0;
}

static void S_Music_CloseStream( void )
{
	if ( s_music.active )
	{
		drmp3_uninit( &s_music.mp3 );
		s_music.active = qfalse;
	}
	if ( s_music.fileBuf )
	{
		Z_Free( s_music.fileBuf );
		s_music.fileBuf = NULL;
		s_music.fileSize = 0;
	}
	s_music.playingFile[0] = '\0';
}

void S_Music_Stop( void )
{
	S_Music_CloseStream();
	s_music.requestedMood = 0;
	s_music.currentMood = 0;
	s_music.fallbackMood = 0;
	s_music.soundtrackName[0] = '\0';
}

static qboolean S_Music_OpenMood( int mood )
{
	const music_track_t *tr;
	byte *fsBuf = NULL;
	int fsLen;
	int t0 = ( com_hitchlog && com_hitchlog->integer > 0 ) ? Sys_Milliseconds() : 0;

	if ( mood <= 0 || mood >= MUSIC_MAX_MOODS )
	{
		S_Music_CloseStream();
		s_music.currentMood = 0;
		return qfalse;
	}
	tr = &s_music.tracks[mood];
	if ( !tr->filename[0] )
	{
		return qfalse;
	}

	/* If already playing the exact same file and mood doesn't request restart, keep streaming */
	if ( s_music.active && !tr->restart && !Q_stricmp( s_music.playingFile, tr->filename ) )
	{
		s_music.currentMood = mood;
		s_music.trackTargetVol = tr->volume;
		s_music.trackFadeRate = ( tr->fadetime > 0.01f ) ? ( 1.0f / tr->fadetime ) : 100.0f;
		return qtrue;
	}

	S_Music_CloseStream();

	fsLen = FS_ReadFile( tr->filename, (void **)&fsBuf );
	if ( !fsBuf || fsLen <= 0 )
	{
		Com_DPrintf( "S_Music_OpenMood: could not open '%s'\n", tr->filename );
		return qfalse;
	}

	s_music.fileBuf = (byte *)Z_Malloc( fsLen );
	Com_Memcpy( s_music.fileBuf, fsBuf, fsLen );
	s_music.fileSize = fsLen;
	FS_FreeFile( fsBuf );

	if ( !drmp3_init_memory( &s_music.mp3, s_music.fileBuf, (size_t)s_music.fileSize, NULL ) )
	{
		Com_DPrintf( "S_Music_OpenMood: failed to decode MP3 '%s'\n", tr->filename );
		S_Music_CloseStream();
		return qfalse;
	}

	Q_strncpyz( s_music.playingFile, tr->filename, sizeof( s_music.playingFile ) );
	s_music.active = qtrue;
	s_music.currentMood = mood;
	s_music.trackTargetVol = tr->volume;
	s_music.trackFadeRate = ( tr->fadetime > 0.01f ) ? ( 1.0f / tr->fadetime ) : 100.0f;
	s_music.trackVol = ( tr->fadetime > 0.01f ) ? 0.0f : tr->volume;
	s_music.lastUpdateMs = Com_Milliseconds();
	if ( com_hitchlog && com_hitchlog->integer > 0 )
	{
		int dt = Sys_Milliseconds() - t0;
		if ( dt >= com_hitchlog->integer )
		{
			Com_Printf( "HITCH: S_Music_OpenMood(%s) %ims (%i bytes)\n", tr->filename, dt, s_music.fileSize );
		}
	}
	return qtrue;
}

void S_Music_NewSoundtrack( const char *name )
{
	char *text = NULL;
	char *p;
	char altPath[MAX_QPATH];
	int i, len;

	if ( !name || !name[0] )
	{
		S_Music_Stop();
		return;
	}
	if ( !Q_stricmp( name, s_music.soundtrackName ) )
	{
		return;
	}

	S_Music_Stop();
	Q_strncpyz( s_music.soundtrackName, name, sizeof( s_music.soundtrackName ) );
	s_music.basePath[0] = '\0';
	s_music.masterVol = 1.0f;
	s_music.masterTargetVol = 1.0f;
	s_music.masterFadeRate = 100.0f;
	for ( i = 0; i < MUSIC_MAX_MOODS; i++ )
	{
		Com_Memset( &s_music.tracks[i], 0, sizeof( s_music.tracks[i] ) );
		s_music.tracks[i].volume = 1.0f;
		s_music.tracks[i].fadetime = 1.0f;
	}

	len = FS_ReadFile( name, (void **)&text );
	if ( !text || len <= 0 )
	{
		Com_sprintf( altPath, sizeof( altPath ), "music/%s", name );
		len = FS_ReadFile( altPath, (void **)&text );
	}
	if ( !text || len <= 0 )
	{
		Com_DPrintf( "S_Music_NewSoundtrack: could not load '%s'\n", name );
		return;
	}

	p = text;
	while ( p && *p )
	{
		char *tok = COM_ParseExt( &p, qtrue );
		if ( !tok[0] )
		{
			break;
		}
		if ( !Q_stricmp( tok, "path" ) )
		{
			char *dir = COM_ParseExt( &p, qfalse );
			Q_strncpyz( s_music.basePath, dir, sizeof( s_music.basePath ) );
		}
		else if ( tok[0] == '!' )
		{
			int mood = S_Music_MoodNameToNum( tok + 1 );
			char *prop = COM_ParseExt( &p, qfalse );
			if ( mood > 0 && mood < MUSIC_MAX_MOODS )
			{
				if ( !Q_stricmp( prop, "loop" ) )
				{
					s_music.tracks[mood].loop = qtrue;
				}
				else if ( !Q_stricmp( prop, "interrupt" ) )
				{
					s_music.tracks[mood].interrupt = qtrue;
				}
				else if ( !Q_stricmp( prop, "restart" ) )
				{
					s_music.tracks[mood].restart = qtrue;
				}
				else if ( !Q_stricmp( prop, "volume" ) )
				{
					char *val = COM_ParseExt( &p, qfalse );
					s_music.tracks[mood].volume = (float)atof( val );
				}
				else if ( !Q_stricmp( prop, "fadetime" ) )
				{
					char *val = COM_ParseExt( &p, qfalse );
					s_music.tracks[mood].fadetime = (float)atof( val );
				}
			}
		}
		else
		{
			int mood = S_Music_MoodNameToNum( tok );
			char *file = COM_ParseExt( &p, qfalse );
			if ( mood > 0 && mood < MUSIC_MAX_MOODS && file[0] )
			{
				if ( s_music.basePath[0] && !strchr( file, '/' ) && !strchr( file, '\\' ) )
				{
					Com_sprintf( s_music.tracks[mood].filename, sizeof( s_music.tracks[mood].filename ),
					             "%s/%s", s_music.basePath, file );
				}
				else
				{
					Q_strncpyz( s_music.tracks[mood].filename, file, sizeof( s_music.tracks[mood].filename ) );
				}
			}
		}
		// COM_ParseExt leaves p NULL at the end of the text (a last line with
		// no line break)
		if ( p )
		{
			SkipRestOfLine( &p );
		}
	}

	FS_FreeFile( text );
}

void S_Music_UpdateMood( int current_mood, int fallback_mood )
{
	int desired = current_mood;

	s_music.fallbackMood = fallback_mood;
	/* cgame calls MUSIC_UpdateMood every frame with the same ps->current_music_mood;
	 * only switch tracks when the requested mood actually changes so finished one-shot
	 * moods (like aux1) don't restart immediately after falling back. */
	if ( current_mood == s_music.requestedMood )
	{
		return;
	}
	s_music.requestedMood = current_mood;

	if ( desired <= 0 || desired >= MUSIC_MAX_MOODS || !s_music.tracks[desired].filename[0] )
	{
		desired = fallback_mood;
	}
	if ( desired <= 0 || desired >= MUSIC_MAX_MOODS )
	{
		if ( s_music.active )
		{
			S_Music_CloseStream();
			s_music.currentMood = 0;
		}
		return;
	}
	if ( s_music.active && s_music.currentMood == desired )
	{
		return;
	}
	S_Music_OpenMood( desired );
}

void S_Music_UpdateVolume( float volume, float fade_time )
{
	if ( volume < 0.0f ) volume = 0.0f;
	if ( volume > 1.0f ) volume = 1.0f;
	s_music.masterTargetVol = volume;
	s_music.masterFadeRate = ( fade_time > 0.01f ) ? ( 1.0f / fade_time ) : 100.0f;
	if ( fade_time <= 0.01f )
	{
		s_music.masterVol = volume;
	}
}

/* what the mixer makes of a full volume sound: 127 (master_vol) * 255 (snd_vol) / 65536 */
#define MUSIC_MIX_SCALE ( 127.0f * 255.0f / 65536.0f )

/*
 * The music is on the same scale as the sounds. FAKK2's follows s_volume too,
 * Alice's only s_musicvolume. S_PaintChannels adds fadesound's fade.
 * (ref: 3c9b71e5)
 */
static float S_Music_Volume( void )
{
	float volume = Cvar_VariableValue( "s_musicvolume" ) * s_music.trackVol * s_music.masterVol;

	if ( Com_TargetGame() != GAME_ALICE )
	{
		volume *= s_volume->value;
	}
	return volume * MUSIC_MIX_SCALE;
}

void S_Music_Update( void )
{
	float finalVol, dt;
	int nowMs, bufferSamples;
	drmp3_int16 pcmBuf[2048 * 2]; /* up to 2048 stereo frames */

	if ( !s_music.active )
	{
		return;
	}

	nowMs = Com_Milliseconds();
	dt = ( s_music.lastUpdateMs > 0 && nowMs > s_music.lastUpdateMs )
	     ? ( (float)( nowMs - s_music.lastUpdateMs ) * 0.001f ) : 0.016f;
	if ( dt > 0.25f ) dt = 0.25f;
	s_music.lastUpdateMs = nowMs;

	/* Smoothly ramp track & master fade volumes */
	if ( s_music.trackVol < s_music.trackTargetVol )
	{
		s_music.trackVol += s_music.trackFadeRate * dt;
		if ( s_music.trackVol > s_music.trackTargetVol ) s_music.trackVol = s_music.trackTargetVol;
	}
	else if ( s_music.trackVol > s_music.trackTargetVol )
	{
		s_music.trackVol -= s_music.trackFadeRate * dt;
		if ( s_music.trackVol < s_music.trackTargetVol ) s_music.trackVol = s_music.trackTargetVol;
	}

	if ( s_music.masterVol < s_music.masterTargetVol )
	{
		s_music.masterVol += s_music.masterFadeRate * dt;
		if ( s_music.masterVol > s_music.masterTargetVol ) s_music.masterVol = s_music.masterTargetVol;
	}
	else if ( s_music.masterVol > s_music.masterTargetVol )
	{
		s_music.masterVol -= s_music.masterFadeRate * dt;
		if ( s_music.masterVol < s_music.masterTargetVol ) s_music.masterVol = s_music.masterTargetVol;
	}

	finalVol = S_Music_Volume();
	if ( finalVol <= 0.001f )
	{
		return;
	}
	if ( finalVol > 1.0f )
	{
		finalVol = 1.0f;
	}

	if ( s_rawend < s_paintedtime )
	{
		s_rawend = s_paintedtime;
	}

	while ( s_rawend < s_paintedtime + ( MAX_RAW_SAMPLES / 4 ) )
	{
		int channels = (int)s_music.mp3.channels;
		int rate = (int)s_music.mp3.sampleRate;
		drmp3_uint64 framesToRead, framesRead;

		if ( channels < 1 || channels > 2 || rate <= 0 )
		{
			S_Music_CloseStream();
			return;
		}
		bufferSamples = ( MAX_RAW_SAMPLES / 4 ) - ( s_rawend - s_paintedtime );
		framesToRead = (drmp3_uint64)( ( bufferSamples * rate ) / dma.speed );
		if ( framesToRead < 256 ) framesToRead = 256;
		if ( framesToRead > 2048 ) framesToRead = 2048;

		framesRead = drmp3_read_pcm_frames_s16( &s_music.mp3, framesToRead, pcmBuf );
		if ( framesRead == 0 )
		{
			if ( s_music.currentMood > 0 && s_music.currentMood < MUSIC_MAX_MOODS &&
			     s_music.tracks[s_music.currentMood].loop )
			{
				drmp3_seek_to_pcm_frame( &s_music.mp3, 0 );
				framesRead = drmp3_read_pcm_frames_s16( &s_music.mp3, framesToRead, pcmBuf );
			}
			else if ( s_music.fallbackMood > 0 && s_music.fallbackMood != s_music.currentMood &&
			          S_Music_OpenMood( s_music.fallbackMood ) )
			{
				continue;
			}
			else
			{
				S_Music_CloseStream();
				return;
			}
		}

		if ( framesRead > 0 )
		{
			S_RawSamples( (int)framesRead, rate, 2, channels, (const byte *)pcmBuf, finalVol );
		}
		else
		{
			break;
		}
	}
}

/*
===============================================================================

Cinematic sound

Alice's movies carry no sound of their own: video/<name>.roq comes with
video/<name>.mp3, played once at s_volume from the movie's first frame and
stopped with it (ref: 7c2e94b1). It streams through the raw samples, as the
music does, which is stopped first.

===============================================================================
*/

static struct
{
	qboolean active;
	drmp3    mp3;
	byte     *fileBuf;
} s_cinSound;

void S_CinematicSound_Stop( void )
{
	if ( s_cinSound.active )
	{
		drmp3_uninit( &s_cinSound.mp3 );
		s_cinSound.active = qfalse;
	}
	if ( s_cinSound.fileBuf )
	{
		Z_Free( s_cinSound.fileBuf );
		s_cinSound.fileBuf = NULL;
	}
}

qboolean S_CinematicSound_Start( const char *name )
{
	byte *fsBuf = NULL;
	int fsLen;

	S_CinematicSound_Stop();
	S_Music_Stop();

	fsLen = FS_ReadFile( name, (void **)&fsBuf );
	if ( !fsBuf || fsLen <= 0 )
	{
		return qfalse;
	}
	s_cinSound.fileBuf = (byte *)Z_Malloc( fsLen );
	Com_Memcpy( s_cinSound.fileBuf, fsBuf, fsLen );
	FS_FreeFile( fsBuf );

	if ( !drmp3_init_memory( &s_cinSound.mp3, s_cinSound.fileBuf, (size_t)fsLen, NULL ))
	{
		Com_Printf( "S_CinematicSound_Start: could not decode '%s'\n", name );
		S_CinematicSound_Stop();
		return qfalse;
	}
	s_cinSound.active = qtrue;
	if ( s_cinSound.mp3.channels < 1 || s_cinSound.mp3.channels > 2 || s_cinSound.mp3.sampleRate == 0 )
	{
		Com_Printf( "S_CinematicSound_Start: '%s' has %u channels at %u Hz\n", name,
		            s_cinSound.mp3.channels, s_cinSound.mp3.sampleRate );
		S_CinematicSound_Stop();
		return qfalse;
	}
	Com_DPrintf( "S_CinematicSound_Start: %s, %u Hz, %u channels\n", name,
	             s_cinSound.mp3.sampleRate, s_cinSound.mp3.channels );
	s_rawend = s_paintedtime;
	return qtrue;
}

void S_CinematicSound_Update( void )
{
	drmp3_int16 pcmBuf[2048 * 2];
	float volume;
	int channels, rate;

	if ( !s_cinSound.active )
	{
		return;
	}
	volume = s_volume->value;
	if ( volume < 0.0f ) volume = 0.0f;
	if ( volume > 1.0f ) volume = 1.0f;

	channels = (int)s_cinSound.mp3.channels;
	rate = (int)s_cinSound.mp3.sampleRate;

	if ( s_rawend < s_paintedtime )
	{
		s_rawend = s_paintedtime;
	}
	while ( s_rawend < s_paintedtime + ( MAX_RAW_SAMPLES / 4 ) )
	{
		int bufferSamples = ( MAX_RAW_SAMPLES / 4 ) - ( s_rawend - s_paintedtime );
		drmp3_uint64 framesToRead = (drmp3_uint64)( ( bufferSamples * rate ) / dma.speed );
		drmp3_uint64 framesRead;

		if ( framesToRead < 256 ) framesToRead = 256;
		if ( framesToRead > 2048 ) framesToRead = 2048;

		framesRead = drmp3_read_pcm_frames_s16( &s_cinSound.mp3, framesToRead, pcmBuf );
		if ( framesRead == 0 )
		{
			// played to its end; the movie may still run
			S_CinematicSound_Stop();
			return;
		}
		// at volume 0 too, so the sound keeps its place against the picture
		S_RawSamples( (int)framesRead, rate, 2, channels, (const byte *)pcmBuf, volume );
	}
}
