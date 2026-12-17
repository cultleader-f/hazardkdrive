/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

/* the USE_SDL build only (see below) */
#ifdef USE_SDL

// sdl_sys.c -- system functions through SDL3 (USE_SDL build): the clock,
// loading libraries (the game DLLs, OpenAL) and the clipboard. They replace
// Sys_Milliseconds in win32/win_shared.c and Sys_GetClipboardData,
// Sys_LoadLibrary, Sys_LoadFunction, Sys_UnloadDll and Sys_LoadGameLibrary in
// win32/win_main.c.

#include "../qcommon/q_shared.h"
#include "../qcommon/qcommon.h"

#include <SDL3/SDL.h>

/*
================
Sys_Milliseconds

Milliseconds since the first call. Every event time, the empty event's
included (Sys_GetEvent), comes from here, so key times and the frame time
agree.
================
*/
int Sys_Milliseconds( void )
{
	static Uint64 timeBase;
	static qboolean initialized = qfalse;

	if ( !initialized )
	{
		timeBase = SDL_GetTicks();
		initialized = qtrue;
	}
	return (int)( SDL_GetTicks() - timeBase );
}

/*
================
Sys_GetClipboardData

The clipboard's text up to its first line break, or NULL; Z_Free it. SDL gives
UTF-8: characters up to U+00FF become single bytes, as the Win32 build's
CF_TEXT gave them in a Western code page, the rest '?'.
================
*/
char *Sys_GetClipboardData( void )
{
	char *text, *data;
	const unsigned char *s;
	int len;

	if ( !SDL_HasClipboardText() )
	{
		return NULL;
	}
	text = SDL_GetClipboardText();
	if ( !text )
	{
		return NULL;
	}

	data = Z_Malloc( strlen( text ) + 1 );
	len = 0;
	for ( s = (const unsigned char *)text; *s; )
	{
		unsigned int c = *s++;
		int extra = 0;

		if ( c == '\n' || c == '\r' || c == '\b' )
		{
			break;
		}
		if ( c >= 0xF0 )
		{
			c &= 0x07; extra = 3;
		}
		else if ( c >= 0xE0 )
		{
			c &= 0x0F; extra = 2;
		}
		else if ( c >= 0xC0 )
		{
			c &= 0x1F; extra = 1;
		}
		else if ( c >= 0x80 )
		{
			c = '?';	// a stray continuation byte
		}
		while ( extra-- > 0 && ( *s & 0xC0 ) == 0x80 )
		{
			c = ( c << 6 ) | ( *s++ & 0x3F );
		}
		data[len++] = (char)( c <= 0xFF ? c : '?' );
	}
	data[len] = 0;

	SDL_free( text );
	return data;
}

/*
========================================================================

LOAD/UNLOAD LIBRARIES

========================================================================
*/

void *Sys_LoadLibrary( const char *path )
{
	return SDL_LoadObject( path );
}

void *Sys_LoadFunction( void *lib, const char *name )
{
	if ( !lib )
	{
		return NULL;
	}
	return (void *)SDL_LoadFunction( (SDL_SharedObject *)lib, name );
}

void Sys_UnloadDll( void *dllHandle )
{
	if ( dllHandle )
	{
		SDL_UnloadObject( (SDL_SharedObject *)dllHandle );
	}
}

/*
=================
Sys_LoadGameLibrary

Loads a game or cgame DLL by file name. Looked for under fs_basepath first, in
the game folders (fs_game, fs_basegame, the game's base folder) and then in
the install's root, so the exe can run from anywhere; then by the same
relative paths and the bare name (the exe's folder, the current folder).
path gets the file that loaded.
=================
*/
void *Sys_LoadGameLibrary( const char *name, char *path, int pathSize )
{
	const char *basepath;
	const char *dirs[3];
	void *lib;
	int i;

	basepath = Cvar_VariableString( "fs_basepath" );
	dirs[0] = Cvar_VariableString( "fs_game" );
	dirs[1] = Cvar_VariableString( "fs_basegame" );
	dirs[2] = Com_BaseGame();

	if ( basepath[0] )
	{
		for ( i = 0; i < 3; i++ )
		{
			if ( !dirs[i][0] )
			{
				continue;
			}
			Com_sprintf( path, pathSize, "%s%c%s%c%s", basepath, PATH_SEP, dirs[i], PATH_SEP, name );
			if ( ( lib = Sys_LoadLibrary( path ) ) != NULL )
			{
				return lib;
			}
		}
		Com_sprintf( path, pathSize, "%s%c%s", basepath, PATH_SEP, name );
		if ( ( lib = Sys_LoadLibrary( path ) ) != NULL )
		{
			return lib;
		}
	}

	for ( i = 0; i < 3; i++ )
	{
		if ( !dirs[i][0] )
		{
			continue;
		}
		Com_sprintf( path, pathSize, "%s%c%s", dirs[i], PATH_SEP, name );
		if ( ( lib = Sys_LoadLibrary( path ) ) != NULL )
		{
			return lib;
		}
	}
	Q_strncpyz( path, name, pathSize );
	return Sys_LoadLibrary( path );
}

#endif // USE_SDL
