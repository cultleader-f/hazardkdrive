/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

// sys_posix.c -- the system layer for Linux (and other POSIX systems): main,
// the event queue, paths and directory listing, the terminal console, errors
// and the crash report. SDL (sdl/) does the window, input, sound, clock,
// clipboard and library loading; sys_net_posix.c the sockets.
//
// It follows win32/win_main.c and win32/win_shared.c: the base path is the
// current folder and there is no separate home path, so the game writes its
// configuration, saves and logs into the game folder, as on Windows.

#include "../qcommon/q_shared.h"
#include "../qcommon/qcommon.h"

#include <SDL3/SDL.h>

#include <dirent.h>
#include <errno.h>
#include <execinfo.h>
#include <fcntl.h>
#include <pwd.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

// sdl/sdl_input.c
void IN_Init( void );
void IN_Shutdown( void );
void IN_Frame( void );
qboolean IN_PumpEvents( void );

// sys_net_posix.c
void NET_Init( void );
void NET_Shutdown( void );
qboolean Sys_GetPacket( netadr_t *net_from, msg_t *net_message );

#define MEM_THRESHOLD ( 96 * 1024 * 1024 )

// the terminal: read while it gives lines (sys_net_posix.c's NET_Sleep reads it too)
qboolean stdin_active = qtrue;

/*
========================================================================

EVENT LOOP

========================================================================
*/

#define MAX_QUED_EVENTS  256
#define MASK_QUED_EVENTS ( MAX_QUED_EVENTS - 1 )

static sysEvent_t eventQue[MAX_QUED_EVENTS];
static int        eventHead, eventTail;
static byte       sys_packetReceived[MAX_MSGLEN];

/*
================
Sys_QueEvent

A time of 0 will get the current time.
Ptr should either be null, or point to a block of data that can
be freed by the game later.
================
*/
void Sys_QueEvent( int time, sysEventType_t type, int value, int value2, int ptrLength, void *ptr )
{
	sysEvent_t *ev;

	ev = &eventQue[eventHead & MASK_QUED_EVENTS];
	if ( eventHead - eventTail >= MAX_QUED_EVENTS )
	{
		Com_Printf( "Sys_QueEvent: overflow\n" );
		// we are discarding an event, but don't leak memory
		if ( ev->evPtr )
		{
			Z_Free( ev->evPtr );
		}
		eventTail++;
	}

	eventHead++;

	if ( time == 0 )
	{
		time = Sys_Milliseconds();
	}

	ev->evTime = time;
	ev->evType = type;
	ev->evValue = value;
	ev->evValue2 = value2;
	ev->evPtrLength = ptrLength;
	ev->evPtr = ptr;
}

/*
================
Sys_ConsoleInput

A line typed in the terminal the game was started from, or NULL. The
terminal gives whole lines (canonical mode); stops at end of input (stdin
from /dev/null, a closed pipe) or an error (a background process: SIGTTIN
is ignored, so the read fails).
================
*/
char *Sys_ConsoleInput( void )
{
	static char    text[256];
	fd_set         fdset;
	struct timeval timeout;
	int            len;

	if ( !stdin_active )
	{
		return NULL;
	}

	FD_ZERO( &fdset );
	FD_SET( STDIN_FILENO, &fdset );
	timeout.tv_sec = 0;
	timeout.tv_usec = 0;
	if ( select( STDIN_FILENO + 1, &fdset, NULL, NULL, &timeout ) <= 0 || !FD_ISSET( STDIN_FILENO, &fdset ) )
	{
		return NULL;
	}

	len = read( STDIN_FILENO, text, sizeof( text ) - 1 );
	if ( len <= 0 )
	{
		if ( len == 0 || ( errno != EAGAIN && errno != EINTR ) )
		{
			stdin_active = qfalse;
		}
		return NULL;
	}
	text[len] = 0;
	while ( len > 0 && ( text[len - 1] == '\n' || text[len - 1] == '\r' ) )
	{
		text[--len] = 0;
	}
	if ( !len )
	{
		return NULL;
	}
	return text;
}

/*
================
Sys_GetEvent
================
*/
sysEvent_t Sys_GetEvent( void )
{
	sysEvent_t ev;
	char       *s;
	msg_t      netmsg;
	netadr_t   adr;

	// return if we have data
	if ( eventHead > eventTail )
	{
		eventTail++;
		return eventQue[( eventTail - 1 ) & MASK_QUED_EVENTS];
	}

	// the window's events
	IN_PumpEvents();

	// check for console commands
	s = Sys_ConsoleInput();
	if ( s )
	{
		char *b;
		int  len;

		len = strlen( s ) + 1;
		b = Z_Malloc( len );
		Q_strncpyz( b, s, len );
		Sys_QueEvent( 0, SE_CONSOLE, 0, 0, len, b );
	}

	// check for network packets
	MSG_Init( &netmsg, sys_packetReceived, sizeof( sys_packetReceived ) );
	if ( Sys_GetPacket( &adr, &netmsg ) )
	{
		netadr_t *buf;
		int      len;

		// copy out to a seperate buffer for qeueing
		// the readcount stepahead is for SOCKS support
		len = sizeof( netadr_t ) + netmsg.cursize - netmsg.readcount;
		buf = Z_Malloc( len );
		*buf = adr;
		memcpy( buf + 1, &netmsg.data[netmsg.readcount], netmsg.cursize - netmsg.readcount );
		Sys_QueEvent( 0, SE_PACKET, 0, 0, len, buf );
	}

	// return if we have data
	if ( eventHead > eventTail )
	{
		eventTail++;
		return eventQue[( eventTail - 1 ) & MASK_QUED_EVENTS];
	}

	// create an empty event to return, on the clock the input events use
	memset( &ev, 0, sizeof( ev ) );
	ev.evTime = Sys_Milliseconds();

	return ev;
}

/*
========================================================================

PATHS AND FILES

========================================================================
*/

void Sys_Mkdir( const char *path )
{
	mkdir( path, 0777 );
}

char *Sys_Cwd( void )
{
	static char cwd[MAX_OSPATH];

	if ( !getcwd( cwd, sizeof( cwd ) - 1 ) )
	{
		cwd[0] = 0;
	}
	cwd[MAX_OSPATH - 1] = 0;
	return cwd;
}

char *Sys_DefaultCDPath( void )
{
	return "";
}

char *Sys_DefaultInstallPath( void )
{
	return Sys_Cwd();
}

char *Sys_DefaultHomePath( void )
{
	return NULL;
}

// paths are UTF-8 on Linux (see win32/hazardkdrive.manifest for Windows)
qboolean Sys_UTF8Paths( void )
{
	return qtrue;
}

char *Sys_GetCurrentUser( void )
{
	static char    name[256];
	struct passwd *p = getpwuid( getuid() );

	Q_strncpyz( name, ( p && p->pw_name && p->pw_name[0] ) ? p->pw_name : "player", sizeof( name ) );
	return name;
}

qboolean Sys_LowPhysicalMemory( void )
{
	long pages = sysconf( _SC_PHYS_PAGES );
	long size = sysconf( _SC_PAGESIZE );

	if ( pages <= 0 || size <= 0 )
	{
		return qfalse;
	}
	return ( (double)pages * size <= MEM_THRESHOLD ) ? qtrue : qfalse;
}

void Sys_BeginProfiling( void )
{
}

qboolean Sys_CheckCD( void )
{
	return qtrue;
}

/*
================
Directory scanning

As the Win32 build: a filter lists the files under the folder, subfolders
included, matching it; else the folder's entries ending in the extension
(no case: Windows' had none), or its subfolders for the extension "/"; the
plain listing is sorted, as Windows returned it.
================
*/
#define MAX_FOUND_FILES 0x1000

static qboolean Sys_IsDir( const char *path )
{
	struct stat st;

	return ( stat( path, &st ) == 0 && S_ISDIR( st.st_mode ) ) ? qtrue : qfalse;
}

static void Sys_ListFilteredFiles( const char *basedir, const char *subdirs, char *filter, char **list, int *numfiles )
{
	char          search[MAX_OSPATH], newsubdirs[MAX_OSPATH];
	char          filename[MAX_OSPATH];
	DIR           *fdir;
	struct dirent *d;

	if ( *numfiles >= MAX_FOUND_FILES - 1 )
	{
		return;
	}

	if ( subdirs[0] )
	{
		Com_sprintf( search, sizeof( search ), "%s/%s", basedir, subdirs );
	}
	else
	{
		Com_sprintf( search, sizeof( search ), "%s", basedir );
	}

	fdir = opendir( search );
	if ( !fdir )
	{
		return;
	}

	while ( ( d = readdir( fdir ) ) != NULL )
	{
		char path[MAX_OSPATH];

		if ( !strcmp( d->d_name, "." ) || !strcmp( d->d_name, ".." ) )
		{
			continue;
		}
		Com_sprintf( path, sizeof( path ), "%s/%s", search, d->d_name );
		if ( Sys_IsDir( path ) )
		{
			if ( subdirs[0] )
			{
				Com_sprintf( newsubdirs, sizeof( newsubdirs ), "%s/%s", subdirs, d->d_name );
			}
			else
			{
				Com_sprintf( newsubdirs, sizeof( newsubdirs ), "%s", d->d_name );
			}
			Sys_ListFilteredFiles( basedir, newsubdirs, filter, list, numfiles );
		}
		if ( *numfiles >= MAX_FOUND_FILES - 1 )
		{
			break;
		}
		Com_sprintf( filename, sizeof( filename ), "%s/%s", subdirs, d->d_name );
		if ( !Com_FilterPath( filter, filename, qfalse ) )
		{
			continue;
		}
		list[*numfiles] = CopyString( filename );
		( *numfiles )++;
	}

	closedir( fdir );
}

static int Sys_CompareNames( const void *a, const void *b )
{
	return strcmp( *(const char *const *)a, *(const char *const *)b );
}

char **Sys_ListFiles( const char *directory, const char *extension, char *filter, int *numfiles, qboolean wantsubs )
{
	char          *list[MAX_FOUND_FILES];
	char          **listCopy;
	int           nfiles, i, extLen;
	qboolean      dirsOnly;
	DIR           *fdir;
	struct dirent *d;

	nfiles = 0;
	if ( filter )
	{
		Sys_ListFilteredFiles( directory, "", filter, list, &nfiles );
	}
	else
	{
		if ( !extension )
		{
			extension = "";
		}

		// passing a slash as extension will find directories
		dirsOnly = qfalse;
		if ( extension[0] == '/' && extension[1] == 0 )
		{
			extension = "";
			dirsOnly = qtrue;
		}
		extLen = strlen( extension );

		fdir = opendir( directory );
		if ( !fdir )
		{
			*numfiles = 0;
			return NULL;
		}
		while ( ( d = readdir( fdir ) ) != NULL )
		{
			char     path[MAX_OSPATH];
			int      len = strlen( d->d_name );
			qboolean isDir;

			if ( !strcmp( d->d_name, "." ) || !strcmp( d->d_name, ".." ) )
			{
				continue;
			}
			Com_sprintf( path, sizeof( path ), "%s/%s", directory, d->d_name );
			isDir = Sys_IsDir( path );
			if ( wantsubs ? !isDir : ( dirsOnly ? !isDir : isDir ) )
			{
				continue;
			}
			if ( extLen && ( len < extLen || Q_stricmp( d->d_name + len - extLen, extension ) ) )
			{
				continue;
			}
			if ( nfiles == MAX_FOUND_FILES - 1 )
			{
				break;
			}
			list[nfiles++] = CopyString( d->d_name );
		}
		closedir( fdir );
	}

	*numfiles = nfiles;
	if ( !nfiles )
	{
		return NULL;
	}

	qsort( list, nfiles, sizeof( list[0] ), Sys_CompareNames );

	listCopy = Z_Malloc( ( nfiles + 1 ) * sizeof( *listCopy ) );
	for ( i = 0; i < nfiles; i++ )
	{
		listCopy[i] = list[i];
	}
	listCopy[i] = NULL;
	return listCopy;
}

void Sys_FreeFileList( char **list )
{
	int i;

	if ( !list )
	{
		return;
	}
	for ( i = 0; list[i]; i++ )
	{
		Z_Free( list[i] );
	}
	Z_Free( list );
}

/*
========================================================================

BACKGROUND FILE STREAMING (none, as on Windows)

========================================================================
*/

void Sys_InitStreamThread( void )
{
}

void Sys_ShutdownStreamThread( void )
{
}

void Sys_BeginStreamedFile( fileHandle_t f, int readAhead )
{
}

void Sys_EndStreamedFile( fileHandle_t f )
{
}

int Sys_StreamedRead( void *buffer, int size, int count, fileHandle_t f )
{
	return FS_Read( buffer, size * count, f );
}

void Sys_StreamSeek( fileHandle_t f, int offset, int origin )
{
	FS_Seek( f, offset, origin );
}

/*
========================================================================

CONSOLE, ERRORS, QUIT

========================================================================
*/

/*
================
Sys_Print

To the terminal, without the color codes
================
*/
void Sys_Print( const char *msg )
{
	char buf[1024];
	int  n = 0;

	while ( *msg )
	{
		if ( Q_IsColorString( msg ) )
		{
			msg += 2;
			continue;
		}
		buf[n++] = *msg++;
		if ( n == sizeof( buf ) - 1 )
		{
			buf[n] = 0;
			fputs( buf, stdout );
			n = 0;
		}
	}
	buf[n] = 0;
	fputs( buf, stdout );
	fflush( stdout );
}

// the Win32 build's console window; none here
void Sys_ShowConsole( int visLevel, qboolean quitOnClose )
{
}

void QDECL Sys_Error( const char *error, ... )
{
	va_list argptr;
	char    text[4096];

	va_start( argptr, error );
	Q_vsnprintf( text, sizeof( text ), error, argptr );
	va_end( argptr );

	fprintf( stderr, "Sys_Error: %s\n", text );
	IN_Shutdown();

	// a game started from the desktop has no terminal to show it
	SDL_ShowSimpleMessageBox( SDL_MESSAGEBOX_ERROR, "hazardkdrive", text, NULL );
	exit( 1 );
}

void Sys_Quit( void )
{
	IN_Shutdown();
	fflush( stdout );
	exit( 0 );
}

/*
================
Crash report

A fatal signal writes kdrive_crash.txt in the current folder, as the Win32
build does, and the same to stderr: the signal and a backtrace (the engine's
own functions are named with -rdynamic, the libraries' from their exports).
Then the default action runs, so a core dump still happens where enabled.
================
*/
static void Sys_CrashSignal( int sig )
{
	void *frames[64];
	char header[128];
	int  n, fd, len;

	n = backtrace( frames, 64 );
	len = snprintf( header, sizeof( header ), "Signal: %d (%s)\n\nBacktrace:\n", sig, strsignal( sig ) );

	fd = open( "kdrive_crash.txt", O_WRONLY | O_CREAT | O_TRUNC, 0644 );
	if ( fd >= 0 )
	{
		if ( write( fd, header, len ) < 0 )
		{
		}
		backtrace_symbols_fd( frames, n, fd );
		close( fd );
	}
	if ( write( STDERR_FILENO, header, len ) < 0 )
	{
	}
	backtrace_symbols_fd( frames, n, STDERR_FILENO );

	signal( sig, SIG_DFL );
	raise( sig );
}

static void Sys_InitSignals( void )
{
	void *frame;

	// the first backtrace() loads libgcc: not in a crashing process
	backtrace( &frame, 1 );

	signal( SIGSEGV, Sys_CrashSignal );
	signal( SIGILL, Sys_CrashSignal );
	signal( SIGFPE, Sys_CrashSignal );
	signal( SIGBUS, Sys_CrashSignal );
	signal( SIGABRT, Sys_CrashSignal );

	// a game run in the background of a terminal: reading it fails, not stops
	signal( SIGTTIN, SIG_IGN );
	signal( SIGPIPE, SIG_IGN );
}

/*
========================================================================

INIT AND MAIN

========================================================================
*/

static void Sys_In_Restart_f( void )
{
	IN_Shutdown();
	IN_Init();
}

static void Sys_Net_Restart_f( void )
{
	NET_Shutdown();
	NET_Init();
}

void Sys_Init( void )
{
	Cmd_AddCommand( "in_restart", Sys_In_Restart_f );
	Cmd_AddCommand( "net_restart", Sys_Net_Restart_f );

	Cvar_Set( "arch", "linux" );
	Cvar_Get( "sys_cpustring", CPUSTRING, 0 );
	Cvar_Set( "username", Sys_GetCurrentUser() );

	IN_Init();
}

int main( int argc, char **argv )
{
	static char cmdline[MAX_STRING_CHARS * 4];
	int         i;

	Sys_InitSignals();

	// the arguments as one command line; one with a space keeps its quotes
	cmdline[0] = 0;
	for ( i = 1; i < argc; i++ )
	{
		if ( i > 1 )
		{
			Q_strcat( cmdline, sizeof( cmdline ), " " );
		}
		if ( strchr( argv[i], ' ' ) )
		{
			Q_strcat( cmdline, sizeof( cmdline ), va( "\"%s\"", argv[i] ) );
		}
		else
		{
			Q_strcat( cmdline, sizeof( cmdline ), argv[i] );
		}
	}

	// get the initial time base
	Sys_Milliseconds();

	Sys_InitStreamThread();

	Com_Init( cmdline );
	NET_Init();

	Com_Printf( "Working directory: %s\n", Sys_Cwd() );

	while ( 1 )
	{
		// make sure mouse and joystick are only called once a frame
		IN_Frame();

		// run the game
		Com_Frame();
	}

	return 0; // never gets here
}
