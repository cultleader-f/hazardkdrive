/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

// snd_openal.c -- OpenAL output
//
// With s_useOpenAL 1 the mixer's output goes to the OpenAL device instead
// of the platform's (DirectSound on Windows); without the library, or when
// the device cannot be opened, the platform output is used as before.
//
// The mixer keeps working as it always has: it paints into dma.buffer, a
// ring of 16-bit stereo samples. What OpenAL changes is how the painted
// samples reach the device. A DirectSound buffer is read in place by the
// hardware, so the mixer could repaint samples it had painted a frame before
// until they were played. An OpenAL stream takes samples by copy in queued
// buffers, which cannot be changed once queued. So here every painted sample
// is queued at once, and the mixer is told to go on painting from the end
// of what is queued (S_AL_StreamTimes), never over it.

#include "snd_local.h"
#include "qal.h"

#define AL_STREAM_RATE       22050      // the rate the sounds are loaded at
#define AL_RING_FRAMES       16384      // dma.buffer, in stereo frames
#define AL_NUM_BUFFERS       64
#define AL_MIN_SUBMIT_FRAMES 256        // ~12 ms: smaller paints wait for the next frame

cvar_t *s_useOpenAL;
cvar_t *s_alDriver;
cvar_t *s_alDevice;

static qboolean   al_active;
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
S_AL_Shutdown
=================
*/
void S_AL_Shutdown( void )
{
	if( al_context )
	{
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
S_AL_Init

Opens the OpenAL device and sets dma up as the mixer's ring.
qfalse when OpenAL is off or cannot be used: the caller then opens the
platform's output.
=================
*/
qboolean S_AL_Init( void )
{
	const ALCchar *deviceName;
	int i;

	s_useOpenAL = Cvar_Get( "s_useOpenAL", "1", CVAR_ARCHIVE | CVAR_LATCH );
	s_alDriver = Cvar_Get( "s_alDriver", "OpenAL32.dll", CVAR_ARCHIVE | CVAR_LATCH );
	s_alDevice = Cvar_Get( "s_alDevice", "", CVAR_ARCHIVE | CVAR_LATCH );

	if( !s_useOpenAL->integer )
	{
		return qfalse;
	}

	Com_Printf( "Initializing OpenAL\n" );

	if( !QAL_Init( s_alDriver->string ))
	{
		Com_Printf( "OpenAL: not available, using the default output\n" );
		return qfalse;
	}

	deviceName = s_alDevice->string[0] ? s_alDevice->string : NULL;
	al_device = qalcOpenDevice( deviceName );
	if( !al_device && deviceName )
	{
		Com_Printf( "OpenAL: no device \"%s\", trying the default one. The devices are:\n", deviceName );
		S_AL_ListDevices( NULL );
		Com_Printf( "Set one with s_alDevice \"<name>\" and snd_restart, or s_alDevice \"\" for the default.\n" );
		al_device = qalcOpenDevice( NULL );
	}
	if( !al_device )
	{
		Com_Printf( "OpenAL: could not open a device, using the default output\n" );
		S_AL_Shutdown();
		return qfalse;
	}

	al_context = qalcCreateContext( al_device, NULL );
	if( !al_context || !qalcMakeContextCurrent( al_context ))
	{
		Com_Printf( "OpenAL: could not create a context, using the default output\n" );
		S_AL_Shutdown();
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
	ALCint hrtf = 0;

	if( !al_active )
	{
		Com_Printf( "output: platform default\n" );
		return;
	}

	Com_Printf( "output: OpenAL, %s %s\n", qalGetString( AL_RENDERER ), qalGetString( AL_VERSION ));
	Com_Printf( "device: %s\n", qalcGetString( al_device, ALC_ALL_DEVICES_SPECIFIER ));
	Com_Printf( "devices (s_alDevice \"<name>\", then snd_restart):\n" );
	S_AL_ListDevices( qalcGetString( al_device, ALC_ALL_DEVICES_SPECIFIER ));
	if( qalcIsExtensionPresent( al_device, "ALC_SOFT_HRTF" ))
	{
		qalcGetIntegerv( al_device, ALC_HRTF_SOFT, 1, &hrtf );
		Com_Printf( "HRTF: %s\n", hrtf ? "on" : "off" );
	}
	Com_Printf( "queued: %i frames in %i buffers\n", al_queuedEnd - al_playedFrames, al_queueCount );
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
