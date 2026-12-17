/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

/* the USE_SDL build only (see below) */
#ifdef USE_SDL

// sdl_input.c -- keyboard, mouse and window events through SDL3 (USE_SDL build)
//
// Replaces win32/win_wndproc.c and win32/win_input.c. The renderer makes the
// window (renderer/sdl_glimp.c, SDL_window); Sys_GetEvent calls
// IN_PumpEvents to read its events.
//
// Kept as the Win32 code had it:
//   - keys are numbered by their position on a US keyboard (the scancode), as
//     the Win32 scancode table did, keypad keys included;
//   - characters for the console and text fields come from the text the
//     keyboard layout types, plus the control characters Windows' WM_CHAR
//     sent (backspace, tab, enter, escape, ctrl+letter);
//   - Alt+Enter toggles r_fullscreen and restarts the video;
//   - the mouse is captured while the game window is active, released while
//     the console is open in a window (in_mouse 0 turns it off);
//   - vid_xpos, vid_ypos follow the window (its client area in this build).
// Different:
//   - the mouse is read in SDL's relative mode (raw input on Windows, without
//     the desktop's pointer acceleration), with buttons 4 and 5;
//   - no joystick or MIDI input yet (the gamepad comes with SDL_Gamepad).

#include "../client/client.h"
#ifdef _WIN32
#include "../win32/win_local.h"
#endif

#define SDL_MAIN_HANDLED
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

extern SDL_Window *SDL_window;   // renderer/sdl_glimp.c

#ifdef _WIN32
WinVars_t	g_wv;
#endif

cvar_t		*vid_xpos;			// window position (client area)
cvar_t		*vid_ypos;
static cvar_t	*in_mouse;
static cvar_t	*in_fullscreen;		// r_fullscreen

static qboolean		in_sdlStarted;
static SDL_WindowID	in_windowID;	// the window the state below belongs to
static SDL_Window	*in_window;
static qboolean		in_focused, in_minimized, in_appactive;
static qboolean		in_mouseActive;
static float		in_mouseX, in_mouseY;	// motion not posted yet

/*
============================================================

KEYS

============================================================
*/

/*
===============
IN_TranslateScancode

The key number for a scancode, as the Win32 scancode table gave it.
===============
*/
static int IN_TranslateScancode( SDL_Scancode sc )
{
	if ( sc >= SDL_SCANCODE_A && sc <= SDL_SCANCODE_Z ) {
		return 'a' + ( sc - SDL_SCANCODE_A );
	}
	if ( sc >= SDL_SCANCODE_1 && sc <= SDL_SCANCODE_9 ) {
		return '1' + ( sc - SDL_SCANCODE_1 );
	}
	if ( sc >= SDL_SCANCODE_F1 && sc <= SDL_SCANCODE_F12 ) {
		return K_F1 + ( sc - SDL_SCANCODE_F1 );
	}
	if ( sc >= SDL_SCANCODE_F13 && sc <= SDL_SCANCODE_F15 ) {
		return K_F13 + ( sc - SDL_SCANCODE_F13 );
	}

	switch ( sc ) {
	case SDL_SCANCODE_0:			return '0';
	case SDL_SCANCODE_RETURN:		return K_ENTER;
	case SDL_SCANCODE_ESCAPE:		return K_ESCAPE;
	case SDL_SCANCODE_BACKSPACE:	return K_BACKSPACE;
	case SDL_SCANCODE_TAB:			return K_TAB;
	case SDL_SCANCODE_SPACE:		return K_SPACE;
	case SDL_SCANCODE_MINUS:		return '-';
	case SDL_SCANCODE_EQUALS:		return '=';
	case SDL_SCANCODE_LEFTBRACKET:	return '[';
	case SDL_SCANCODE_RIGHTBRACKET:	return ']';
	case SDL_SCANCODE_BACKSLASH:	return '\\';
	case SDL_SCANCODE_SEMICOLON:	return ';';
	case SDL_SCANCODE_APOSTROPHE:	return '\'';
	case SDL_SCANCODE_GRAVE:		return '`';
	case SDL_SCANCODE_COMMA:		return ',';
	case SDL_SCANCODE_PERIOD:		return '.';
	case SDL_SCANCODE_SLASH:		return '/';

	case SDL_SCANCODE_LCTRL:
	case SDL_SCANCODE_RCTRL:		return K_CTRL;
	case SDL_SCANCODE_LSHIFT:
	case SDL_SCANCODE_RSHIFT:		return K_SHIFT;
	case SDL_SCANCODE_LALT:
	case SDL_SCANCODE_RALT:			return K_ALT;
	case SDL_SCANCODE_CAPSLOCK:		return K_CAPSLOCK;
	case SDL_SCANCODE_PAUSE:		return K_PAUSE;

	case SDL_SCANCODE_HOME:			return K_HOME;
	case SDL_SCANCODE_END:			return K_END;
	case SDL_SCANCODE_PAGEUP:		return K_PGUP;
	case SDL_SCANCODE_PAGEDOWN:		return K_PGDN;
	case SDL_SCANCODE_INSERT:		return K_INS;
	case SDL_SCANCODE_DELETE:		return K_DEL;
	case SDL_SCANCODE_UP:			return K_UPARROW;
	case SDL_SCANCODE_DOWN:			return K_DOWNARROW;
	case SDL_SCANCODE_LEFT:			return K_LEFTARROW;
	case SDL_SCANCODE_RIGHT:		return K_RIGHTARROW;

	case SDL_SCANCODE_NUMLOCKCLEAR:	return K_KP_NUMLOCK;
	case SDL_SCANCODE_KP_DIVIDE:	return K_KP_SLASH;
	case SDL_SCANCODE_KP_MULTIPLY:	return '*';		// as the Win32 table
	case SDL_SCANCODE_KP_MINUS:		return K_KP_MINUS;
	case SDL_SCANCODE_KP_PLUS:		return K_KP_PLUS;
	case SDL_SCANCODE_KP_ENTER:		return K_KP_ENTER;
	case SDL_SCANCODE_KP_7:			return K_KP_HOME;
	case SDL_SCANCODE_KP_8:			return K_KP_UPARROW;
	case SDL_SCANCODE_KP_9:			return K_KP_PGUP;
	case SDL_SCANCODE_KP_4:			return K_KP_LEFTARROW;
	case SDL_SCANCODE_KP_5:			return K_KP_5;
	case SDL_SCANCODE_KP_6:			return K_KP_RIGHTARROW;
	case SDL_SCANCODE_KP_1:			return K_KP_END;
	case SDL_SCANCODE_KP_2:			return K_KP_DOWNARROW;
	case SDL_SCANCODE_KP_3:			return K_KP_PGDN;
	case SDL_SCANCODE_KP_0:			return K_KP_INS;
	case SDL_SCANCODE_KP_PERIOD:	return K_KP_DEL;

	default:						return 0;
	}
}

/*
===============
IN_KeyEvent
===============
*/
static void IN_KeyEvent( const SDL_KeyboardEvent *e, qboolean down )
{
	int key = IN_TranslateScancode( e->scancode );
	int ch = 0;

	// Alt+Enter toggles fullscreen, as the Win32 window procedure did
	if ( down && ( e->scancode == SDL_SCANCODE_RETURN || e->scancode == SDL_SCANCODE_KP_ENTER ) &&
		( e->mod & SDL_KMOD_ALT ) ) {
		if ( !e->repeat ) {
			Cvar_SetValue( "r_fullscreen", !in_fullscreen->integer );
			Cbuf_AddText( "vid_restart\n" );
		}
		return;
	}

	if ( key ) {
		Sys_QueEvent( 0, SE_KEY, key, down, 0, NULL );
	}
	if ( !down ) {
		return;
	}

	// the control characters WM_CHAR sent; the text input event has the rest
	switch ( e->scancode ) {
	case SDL_SCANCODE_BACKSPACE:	ch = 8; break;
	case SDL_SCANCODE_TAB:			ch = 9; break;
	case SDL_SCANCODE_RETURN:
	case SDL_SCANCODE_KP_ENTER:		ch = 13; break;
	case SDL_SCANCODE_ESCAPE:		ch = 27; break;
	default:
		if ( ( e->mod & SDL_KMOD_CTRL ) && !( e->mod & SDL_KMOD_ALT ) &&
			e->key >= SDLK_A && e->key <= SDLK_Z ) {
			ch = 1 + (int)( e->key - SDLK_A );
		}
		break;
	}
	if ( ch ) {
		Sys_QueEvent( 0, SE_CHAR, ch, 0, 0, NULL );
	}
}

/*
===============
IN_TextEvent

Sends each character of the typed text that fits in a byte (Latin-1).
===============
*/
static void IN_TextEvent( const char *text )
{
	const unsigned char *s = (const unsigned char *)text;

	while ( *s ) {
		unsigned int c = *s++;

		if ( c >= 0xC0 && c < 0xE0 && ( *s & 0xC0 ) == 0x80 ) {
			c = ( ( c & 0x1F ) << 6 ) | ( *s++ & 0x3F );
		} else if ( c >= 0x80 ) {
			// a longer sequence: skip its continuation bytes
			while ( ( *s & 0xC0 ) == 0x80 ) {
				s++;
			}
			continue;
		}
		if ( c >= 32 && c != 127 && c < 256 ) {
			Sys_QueEvent( 0, SE_CHAR, (int)c, 0, 0, NULL );
		}
	}
}

/*
============================================================

MOUSE AND WINDOW

============================================================
*/

static void IN_ActivateMouse( void )
{
	if ( in_mouseActive || !in_window ) {
		return;
	}
	if ( !SDL_SetWindowRelativeMouseMode( in_window, true ) ) {
		Com_DPrintf( "SDL_SetWindowRelativeMouseMode failed: %s\n", SDL_GetError() );
		return;
	}
	in_mouseActive = qtrue;
	in_mouseX = in_mouseY = 0;
}

static void IN_DeactivateMouse( void )
{
	if ( !in_mouseActive ) {
		return;
	}
	if ( in_window ) {
		SDL_SetWindowRelativeMouseMode( in_window, false );
	}
	in_mouseActive = qfalse;
	in_mouseX = in_mouseY = 0;
}

/*
===============
IN_AppActivate

The window gained or lost focus, or was minimized or restored.
===============
*/
static void IN_AppActivate( void )
{
	in_appactive = in_focused && !in_minimized;
#ifdef _WIN32
	g_wv.isMinimized = in_minimized;
	g_wv.activeApp = in_appactive;
#endif
	Com_DPrintf( "IN_AppActivate: %i\n", in_appactive );

	Key_ClearStates();
	if ( !in_appactive ) {
		IN_DeactivateMouse();
	}
#ifdef _WIN32
	SNDDMA_Activate();
#endif
}

/*
===============
IN_CheckWindow

Follows the renderer's window, which vid_restart replaces.
===============
*/
static void IN_CheckWindow( void )
{
	SDL_WindowID id = SDL_window ? SDL_GetWindowID( SDL_window ) : 0;
	SDL_WindowFlags flags;

	if ( id == in_windowID ) {
		return;
	}
	// the old window is gone, and its relative mode with it
	in_windowID = id;
	in_window = id ? SDL_window : NULL;
	in_mouseActive = qfalse;
	in_mouseX = in_mouseY = 0;
	if ( !in_window ) {
		in_focused = in_minimized = qfalse;
		IN_AppActivate();
		return;
	}
	flags = SDL_GetWindowFlags( in_window );
	in_focused = ( flags & SDL_WINDOW_INPUT_FOCUS ) != 0;
	in_minimized = ( flags & SDL_WINDOW_MINIMIZED ) != 0;
	SDL_StartTextInput( in_window );
	IN_AppActivate();
}

static void IN_MouseButton( Uint8 button, qboolean down )
{
	int key;

	switch ( button ) {
	case SDL_BUTTON_LEFT:	key = K_MOUSE1; break;
	case SDL_BUTTON_RIGHT:	key = K_MOUSE2; break;
	case SDL_BUTTON_MIDDLE:	key = K_MOUSE3; break;
	case SDL_BUTTON_X1:		key = K_MOUSE4; break;
	case SDL_BUTTON_X2:		key = K_MOUSE5; break;
	default:				return;
	}
	Sys_QueEvent( 0, SE_KEY, key, down, 0, NULL );
}

static void IN_MouseWheel( const SDL_MouseWheelEvent *e )
{
	int steps = e->integer_y;
	int key, i;

	if ( e->direction == SDL_MOUSEWHEEL_FLIPPED ) {
		steps = -steps;
	}
	key = steps > 0 ? K_MWHEELUP : K_MWHEELDOWN;
	if ( steps < 0 ) {
		steps = -steps;
	}
	for ( i = 0; i < steps; i++ ) {
		Sys_QueEvent( 0, SE_KEY, key, qtrue, 0, NULL );
		Sys_QueEvent( 0, SE_KEY, key, qfalse, 0, NULL );
	}
}

/*
===============
IN_PumpEvents

Reads SDL's events into the system event queue. qfalse while SDL's video
is not running (Sys_GetEvent then pumps the Win32 messages itself).
===============
*/
qboolean IN_PumpEvents( void )
{
	SDL_Event e;
	int dx, dy;

	if ( !in_sdlStarted ) {
		return qfalse;
	}
	IN_CheckWindow();

	while ( SDL_PollEvent( &e ) ) {
		switch ( e.type ) {
		case SDL_EVENT_KEY_DOWN:
			IN_KeyEvent( &e.key, qtrue );
			break;
		case SDL_EVENT_KEY_UP:
			IN_KeyEvent( &e.key, qfalse );
			break;
		case SDL_EVENT_TEXT_INPUT:
			IN_TextEvent( e.text.text );
			break;

		case SDL_EVENT_MOUSE_MOTION:
			if ( in_mouseActive ) {
				in_mouseX += e.motion.xrel;
				in_mouseY += e.motion.yrel;
			}
			break;
		case SDL_EVENT_MOUSE_BUTTON_DOWN:
			IN_MouseButton( e.button.button, qtrue );
			break;
		case SDL_EVENT_MOUSE_BUTTON_UP:
			IN_MouseButton( e.button.button, qfalse );
			break;
		case SDL_EVENT_MOUSE_WHEEL:
			IN_MouseWheel( &e.wheel );
			break;

		case SDL_EVENT_WINDOW_FOCUS_GAINED:
		case SDL_EVENT_WINDOW_FOCUS_LOST:
			if ( e.window.windowID == in_windowID ) {
				in_focused = e.type == SDL_EVENT_WINDOW_FOCUS_GAINED;
				IN_AppActivate();
			}
			break;
		case SDL_EVENT_WINDOW_MINIMIZED:
		case SDL_EVENT_WINDOW_RESTORED:
			if ( e.window.windowID == in_windowID ) {
				in_minimized = e.type == SDL_EVENT_WINDOW_MINIMIZED;
				IN_AppActivate();
			}
			break;
		case SDL_EVENT_WINDOW_MOVED:
			if ( e.window.windowID == in_windowID && in_window &&
				!( SDL_GetWindowFlags( in_window ) & SDL_WINDOW_FULLSCREEN ) ) {
				Cvar_SetValue( "vid_xpos", e.window.data1 );
				Cvar_SetValue( "vid_ypos", e.window.data2 );
				vid_xpos->modified = qfalse;
				vid_ypos->modified = qfalse;
			}
			break;

		case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
		case SDL_EVENT_QUIT:
			Cbuf_ExecuteText( EXEC_APPEND, "quit\n" );
			break;

		default:
			break;
		}
	}

	// one mouse event for all the motion read, keeping the fractions
	if ( in_mouseActive ) {
		dx = (int)in_mouseX;
		dy = (int)in_mouseY;
		if ( dx || dy ) {
			in_mouseX -= dx;
			in_mouseY -= dy;
			Sys_QueEvent( 0, SE_MOUSE, dx, dy, 0, NULL );
		}
	}
	return qtrue;
}

/*
============================================================

IN_ API

============================================================
*/

/*
===========
IN_Init
===========
*/
void IN_Init( void ) {
	Com_Printf( "\n------- Input Initialization -------\n" );

	in_mouse		= Cvar_Get( "in_mouse",		"-1",	CVAR_ARCHIVE|CVAR_LATCH );
	in_fullscreen	= Cvar_Get( "r_fullscreen",	"1",	CVAR_ARCHIVE|CVAR_LATCH );
	vid_xpos		= Cvar_Get( "vid_xpos",		"3",	CVAR_ARCHIVE );
	vid_ypos		= Cvar_Get( "vid_ypos",		"22",	CVAR_ARCHIVE );

	if ( !in_sdlStarted ) {
#ifdef _WIN32
		// the window class takes the game's icon (resource 1, IDI_ICON1)
		SDL_SetHint( SDL_HINT_WINDOWS_INTRESOURCE_ICON, "1" );
		SDL_SetHint( SDL_HINT_WINDOWS_INTRESOURCE_ICON_SMALL, "1" );
#endif
		SDL_SetMainReady();
		if ( SDL_InitSubSystem( SDL_INIT_VIDEO ) ) {
			in_sdlStarted = qtrue;
		} else {
			Com_Printf( "SDL video initialization failed: %s\n", SDL_GetError() );
		}
	}

	if ( !in_mouse->integer ) {
		Com_Printf( "Mouse control not active.\n" );
	} else {
		Com_Printf( "Mouse: SDL relative mode\n" );
	}
	Com_Printf( "------------------------------------\n" );
}

/*
===========
IN_Shutdown
===========
*/
void IN_Shutdown( void ) {
	IN_DeactivateMouse();
	if ( in_window ) {
		SDL_StopTextInput( in_window );
	}
	in_window = NULL;
	in_windowID = 0;
	if ( in_sdlStarted ) {
		SDL_QuitSubSystem( SDL_INIT_VIDEO );
		in_sdlStarted = qfalse;
	}
}

/*
===========
IN_Activate
===========
*/
void IN_Activate( qboolean active ) {
	if ( !active ) {
		IN_DeactivateMouse();
	}
}

/*
==================
IN_Frame

Called every frame, even if not generating commands
==================
*/
void IN_Frame( void ) {
	if ( !in_sdlStarted ) {
		return;
	}
	IN_CheckWindow();

	if ( !in_window || !in_mouse->integer ) {
		IN_DeactivateMouse();
		return;
	}

	// release the mouse while the console is open in a window
	if ( ( cls.keyCatchers & KEYCATCH_CONSOLE ) && !in_fullscreen->integer ) {
		IN_DeactivateMouse();
		return;
	}

	if ( !in_appactive ) {
		IN_DeactivateMouse();
		return;
	}

	IN_ActivateMouse();
}

#else
/* keeps the translation unit from being empty */
typedef int sdl_input_unused_t;
#endif
