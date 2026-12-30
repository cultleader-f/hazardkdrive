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
//   - gamepads instead of the winmm joystick (in_gamepad, on by default):
//     any gamepad SDL knows, plugged in at any time; its buttons are the keys
//     PAD_A ... PAD_RT (keycodes.h), bound like any key; the sticks move,
//     strafe, turn and look (see IN_PadAxes; j_*_axis picks the axes);
//   - no MIDI input.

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
static cvar_t	*in_gamepad;
static cvar_t	*in_padDeadzone;
static cvar_t	*in_padMoveSnap;
static cvar_t	*j_forward_axis, *j_side_axis, *j_yaw_axis, *j_pitch_axis;
static cvar_t	*j_forward, *j_side, *j_yaw, *j_pitch;
static cvar_t	*in_fullscreen;		// r_fullscreen

static qboolean		in_sdlStarted;
static SDL_WindowID	in_windowID;	// the window the state below belongs to
static SDL_Window	*in_window;
static qboolean		in_focused, in_minimized, in_appactive;
static qboolean		in_mouseActive;
static float		in_mouseX, in_mouseY;	// motion not posted yet

static qboolean		in_gamepadStarted;
static qboolean		in_padDown[K_PAD_RT - K_PAD_A + 1];	// the PAD_ keys held
static qboolean		in_padDpad[4];		// the D-pad held, up down left right
static qboolean		in_padStickDir[4];	// the left stick pushed that way in a menu
static int			in_padRepeatKey;	// a direction held in a menu, and when it repeats
static int			in_padRepeatTime;

#define	PAD_TRIGGER_PRESS	16384	// of 32767: a trigger is pressed past half way
#define	PAD_TRIGGER_RELEASE	12288	// and released below this

static float		in_padAxis[SDL_GAMEPAD_AXIS_COUNT];	// the gamepad's axes, -1..1 (triggers 0..1)
static int			in_padSent[MAX_JOYSTICK_AXIS];		// the values last sent to the client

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
	Com_Memset( in_padDown, 0, sizeof( in_padDown ) );	// Key_ClearStates released them
	Com_Memset( in_padDpad, 0, sizeof( in_padDpad ) );
	Com_Memset( in_padStickDir, 0, sizeof( in_padStickDir ) );
	Com_Memset( in_padAxis, 0, sizeof( in_padAxis ) );	// SDL sends no axis events in the background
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
============================================================

GAMEPAD

============================================================
*/

static void IN_PadKey( int key, qboolean down )
{
	qboolean *held = &in_padDown[key - K_PAD_A];

	if ( *held == down ) {
		return;
	}
	*held = down;
	Sys_QueEvent( 0, SE_KEY, key, down, 0, NULL );
}

static void IN_ReleasePadKeys( void )
{
	int i;

	for ( i = 0; i <= K_PAD_RT - K_PAD_A; i++ ) {
		IN_PadKey( K_PAD_A + i, qfalse );
	}
	Com_Memset( in_padAxis, 0, sizeof( in_padAxis ) );	// IN_PadAxes then stops the movement
	Com_Memset( in_padDpad, 0, sizeof( in_padDpad ) );
	Com_Memset( in_padStickDir, 0, sizeof( in_padStickDir ) );
}

// PAD_UP, PAD_DOWN, PAD_LEFT or PAD_RIGHT is held while the D-pad or, in a
// menu, the left stick holds it
static void IN_PadDir( int dir )
{
	IN_PadKey( K_PAD_UP + dir, in_padDpad[dir] || in_padStickDir[dir] );
}

/*
===============
IN_PadStick

One gamepad axis after the dead zone, -1..1. A stick's dead zone is round
(both of its axes together), and the deflection past it is stretched back to
0..1, so the movement starts gently at its edge.
===============
*/
static float IN_PadStick( int axis )
{
	float deadzone = in_padDeadzone->value;
	float x, y, length, scale;

	if ( axis < 0 || axis >= SDL_GAMEPAD_AXIS_COUNT ) {
		return 0.0f;
	}
	if ( deadzone < 0.0f ) {
		deadzone = 0.0f;
	} else if ( deadzone > 0.9f ) {
		deadzone = 0.9f;
	}

	if ( axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER ) {
		x = in_padAxis[axis];
		return x <= deadzone ? 0.0f : ( x - deadzone ) / ( 1.0f - deadzone );
	}

	// the stick's two axes: left 0 and 1, right 2 and 3
	x = in_padAxis[axis & ~1];
	y = in_padAxis[axis | 1];
	length = sqrtf( x * x + y * y );
	if ( length <= deadzone ) {
		return 0.0f;
	}
	scale = ( length > 1.0f ? 1.0f : length ) - deadzone;
	scale /= ( 1.0f - deadzone ) * length;
	return in_padAxis[axis] * scale;
}

static void IN_PadSend( int axis, float value )
{
	int v = (int)( value * 127.0f );

	if ( v != in_padSent[axis] ) {
		in_padSent[axis] = v;
		Sys_QueEvent( 0, SE_JOYSTICK_AXIS, axis, v, 0, NULL );
	}
}

/*
===============
IN_PadAxes

Sends the client the four movement axes (CL_JoystickMove). j_forward_axis,
j_side_axis, j_yaw_axis and j_pitch_axis pick the gamepad axis of each (SDL's
numbers: 0 left stick x, 1 left stick y, 2 right stick x, 3 right stick y,
4 left trigger, 5 right trigger; -1 none); j_forward, j_side, j_yaw and
j_pitch scale them, a negative value inverts. With the defaults the left
stick moves and strafes, the right one turns and looks, pushing up looks up.
Nothing moves while a menu or the console is open.
===============
*/
static void IN_PadAxes( void )
{
	float forward, side, length;
	// FAKK2's inventory has the keys but Julie still moves (CL_UI_GameGoesOn)
	qboolean idle = !in_gamepadStarted || !in_appactive ||
		( cls.keyCatchers & KEYCATCH_CONSOLE ) ||
		( ( cls.keyCatchers & KEYCATCH_UI ) && !CL_UI_GameGoesOn() );

	if ( idle ) {
		IN_PadSend( AXIS_FORWARD, 0.0f );
		IN_PadSend( AXIS_SIDE, 0.0f );
		IN_PadSend( AXIS_YAW, 0.0f );
		IN_PadSend( AXIS_PITCH, 0.0f );
		return;
	}
	// a stick's y grows downwards: pushing up moves forward and looks up
	forward = -IN_PadStick( j_forward_axis->integer );
	side = IN_PadStick( j_side_axis->integer );

	// Snap the move to straight forward, back, left or right when the stick
	// points within in_padMoveSnap degrees of it, keeping the speed. A stick
	// is never pushed exactly straight, and the games read any sideways move
	// as a strafe: Julie's jumps, walks and runs have diagonal versions
	// (global/julie_legs.st) that a small rightmove picks.
	length = sqrtf( forward * forward + side * side );
	if ( length > 0.0f && in_padMoveSnap->value > 0.0f ) {
		float limit = sinf( DEG2RAD( in_padMoveSnap->value < 45.0f ? in_padMoveSnap->value : 45.0f ) ) * length;

		if ( fabsf( side ) <= limit ) {
			side = 0.0f;
			forward = forward < 0.0f ? -length : length;
		} else if ( fabsf( forward ) <= limit ) {
			forward = 0.0f;
			side = side < 0.0f ? -length : length;
		}
	}
	IN_PadSend( AXIS_FORWARD, forward * j_forward->value );
	IN_PadSend( AXIS_SIDE, side * j_side->value );
	IN_PadSend( AXIS_YAW, IN_PadStick( j_yaw_axis->integer ) * j_yaw->value );
	IN_PadSend( AXIS_PITCH, IN_PadStick( j_pitch_axis->integer ) * j_pitch->value );
}

#define	PAD_NAV_PRESS		0.5f	// the left stick moves the menu selection past this
#define	PAD_NAV_RELEASE		0.35f	// and lets go below it
#define	PAD_NAV_DELAY		400		// msec a direction is held before it repeats
#define	PAD_NAV_REPEAT		100		// msec between repeats

/*
===============
IN_PadMenu

While a menu is open the left stick acts as the D-pad, one direction at a
time (the one pushed furthest), and a direction held from either repeats like
a held key. The menus (uilib) move the selection with PAD_UP, PAD_DOWN,
PAD_LEFT and PAD_RIGHT, activate with PAD_A and go back with PAD_B.
===============
*/
static void IN_PadMenu( void )
{
	static const float sign[4] = { -1.0f, 1.0f, -1.0f, 1.0f };	// up is a negative y
	qboolean menu = in_gamepadStarted && in_appactive &&
		( cls.keyCatchers & KEYCATCH_UI ) && !( cls.keyCatchers & KEYCATCH_CONSOLE ) &&
		CL_UI_MenuOpen();
	float x = in_padAxis[SDL_GAMEPAD_AXIS_LEFTX];
	float y = in_padAxis[SDL_GAMEPAD_AXIS_LEFTY];
	int dir = -1, key = 0, now, i;

	if ( menu ) {
		for ( i = 0; i < 4; i++ ) {
			if ( in_padStickDir[i] && sign[i] * ( i < 2 ? y : x ) > PAD_NAV_RELEASE ) {
				dir = i;	// still pushed that way
			}
		}
		if ( dir < 0 && ( fabsf( x ) > PAD_NAV_PRESS || fabsf( y ) > PAD_NAV_PRESS ) ) {
			if ( fabsf( y ) >= fabsf( x ) ) {
				dir = y < 0.0f ? 0 : 1;
			} else {
				dir = x < 0.0f ? 2 : 3;
			}
		}
	}
	for ( i = 0; i < 4; i++ ) {
		if ( in_padStickDir[i] != ( i == dir ) ) {
			in_padStickDir[i] = ( i == dir );
			IN_PadDir( i );
		}
	}

	// repeat the direction held
	for ( i = 0; i < 4 && menu; i++ ) {
		if ( in_padDown[K_PAD_UP + i - K_PAD_A] ) {
			key = K_PAD_UP + i;
			break;
		}
	}
	now = Sys_Milliseconds();
	if ( key != in_padRepeatKey ) {
		in_padRepeatKey = key;
		in_padRepeatTime = now + PAD_NAV_DELAY;
	} else if ( key && now >= in_padRepeatTime ) {
		in_padRepeatTime = now + PAD_NAV_REPEAT;
		Sys_QueEvent( 0, SE_KEY, key, qtrue, 0, NULL );
	}
}

static void IN_PadButton( Uint8 button, qboolean down )
{
	int key;

	switch ( button ) {
	case SDL_GAMEPAD_BUTTON_SOUTH:			key = K_PAD_A; break;
	case SDL_GAMEPAD_BUTTON_EAST:			key = K_PAD_B; break;
	case SDL_GAMEPAD_BUTTON_WEST:			key = K_PAD_X; break;
	case SDL_GAMEPAD_BUTTON_NORTH:			key = K_PAD_Y; break;
	case SDL_GAMEPAD_BUTTON_BACK:			key = K_PAD_BACK; break;
	case SDL_GAMEPAD_BUTTON_GUIDE:			key = K_PAD_GUIDE; break;
	case SDL_GAMEPAD_BUTTON_START:			key = K_PAD_START; break;
	case SDL_GAMEPAD_BUTTON_LEFT_STICK:		key = K_PAD_LS; break;
	case SDL_GAMEPAD_BUTTON_RIGHT_STICK:	key = K_PAD_RS; break;
	case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER:	key = K_PAD_LB; break;
	case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER:	key = K_PAD_RB; break;
	case SDL_GAMEPAD_BUTTON_DPAD_UP:		key = K_PAD_UP; break;
	case SDL_GAMEPAD_BUTTON_DPAD_DOWN:		key = K_PAD_DOWN; break;
	case SDL_GAMEPAD_BUTTON_DPAD_LEFT:		key = K_PAD_LEFT; break;
	case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:		key = K_PAD_RIGHT; break;
	default:								return;	// paddles, touchpad, ...
	}
	if ( key >= K_PAD_UP && key <= K_PAD_RIGHT ) {
		in_padDpad[key - K_PAD_UP] = down;
		IN_PadDir( key - K_PAD_UP );
		return;
	}
	IN_PadKey( key, down );
}

static void IN_PadAxis( Uint8 axis, Sint16 value )
{
	int key;

	if ( axis < SDL_GAMEPAD_AXIS_COUNT ) {
		in_padAxis[axis] = value / 32767.0f;
		if ( in_padAxis[axis] < -1.0f ) {
			in_padAxis[axis] = -1.0f;
		}
	}

	switch ( axis ) {
	case SDL_GAMEPAD_AXIS_LEFT_TRIGGER:		key = K_PAD_LT; break;
	case SDL_GAMEPAD_AXIS_RIGHT_TRIGGER:	key = K_PAD_RT; break;
	default:								return;	// the sticks: IN_PadAxes
	}
	if ( value > PAD_TRIGGER_PRESS ) {
		IN_PadKey( key, qtrue );
	} else if ( value < PAD_TRIGGER_RELEASE ) {
		IN_PadKey( key, qfalse );
	}
}

static void IN_PadAdded( SDL_JoystickID id )
{
	SDL_Gamepad *pad;

	if ( !in_gamepadStarted || SDL_GetGamepadFromID( id ) ) {
		return;
	}
	pad = SDL_OpenGamepad( id );
	if ( !pad ) {
		Com_Printf( "Could not open gamepad %u: %s\n", (unsigned)id, SDL_GetError() );
		return;
	}
	Com_Printf( "Gamepad connected: %s\n", SDL_GetGamepadName( pad ) ? SDL_GetGamepadName( pad ) : "(unnamed)" );
}

static void IN_PadRemoved( SDL_JoystickID id )
{
	SDL_Gamepad *pad = SDL_GetGamepadFromID( id );

	if ( !pad ) {
		return;
	}
	Com_Printf( "Gamepad disconnected: %s\n", SDL_GetGamepadName( pad ) ? SDL_GetGamepadName( pad ) : "(unnamed)" );
	SDL_CloseGamepad( pad );
	IN_ReleasePadKeys();
}

/*
===============
IN_StartupGamepad

SDL then reports every gamepad, those already plugged in included, with an
added event, which opens it. All open gamepads drive the same PAD_ keys.
===============
*/
static void IN_StartupGamepad( void )
{
	if ( in_gamepadStarted || !in_gamepad->integer || !in_sdlStarted ) {
		return;
	}
	if ( !SDL_InitSubSystem( SDL_INIT_GAMEPAD ) ) {
		Com_Printf( "Gamepad initialization failed: %s\n", SDL_GetError() );
		return;
	}
	in_gamepadStarted = qtrue;
	Com_Printf( "Gamepad: on (SDL_Gamepad)\n" );
}

static void IN_ShutdownGamepad( void )
{
	if ( !in_gamepadStarted ) {
		return;
	}
	IN_ReleasePadKeys();
	SDL_QuitSubSystem( SDL_INIT_GAMEPAD );	// closes the open gamepads
	in_gamepadStarted = qfalse;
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

		case SDL_EVENT_GAMEPAD_ADDED:
			IN_PadAdded( e.gdevice.which );
			break;
		case SDL_EVENT_GAMEPAD_REMOVED:
			IN_PadRemoved( e.gdevice.which );
			break;
		case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
		case SDL_EVENT_GAMEPAD_BUTTON_UP:
			if ( in_gamepadStarted ) {
				IN_PadButton( e.gbutton.button, e.gbutton.down );
			}
			break;
		case SDL_EVENT_GAMEPAD_AXIS_MOTION:
			if ( in_gamepadStarted ) {
				IN_PadAxis( e.gaxis.axis, e.gaxis.value );
			}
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

	IN_PadAxes();
	IN_PadMenu();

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
	in_gamepad		= Cvar_Get( "in_gamepad",	"1",	CVAR_ARCHIVE );
	in_padDeadzone	= Cvar_Get( "in_padDeadzone", "0.2", CVAR_ARCHIVE );
	in_padMoveSnap	= Cvar_Get( "in_padMoveSnap", "20", CVAR_ARCHIVE );
	j_forward_axis	= Cvar_Get( "j_forward_axis", "1",	CVAR_ARCHIVE );
	j_side_axis		= Cvar_Get( "j_side_axis",	"0",	CVAR_ARCHIVE );
	j_yaw_axis		= Cvar_Get( "j_yaw_axis",	"2",	CVAR_ARCHIVE );
	j_pitch_axis	= Cvar_Get( "j_pitch_axis",	"3",	CVAR_ARCHIVE );
	j_forward		= Cvar_Get( "j_forward",	"1",	CVAR_ARCHIVE );
	j_side			= Cvar_Get( "j_side",		"1",	CVAR_ARCHIVE );
	j_yaw			= Cvar_Get( "j_yaw",		"1",	CVAR_ARCHIVE );
	j_pitch			= Cvar_Get( "j_pitch",		"1",	CVAR_ARCHIVE );
	in_fullscreen	= Cvar_Get( "r_fullscreen",	"1",	CVAR_ARCHIVE|CVAR_LATCH );
	vid_xpos		= Cvar_Get( "vid_xpos",		"3",	CVAR_ARCHIVE );
	vid_ypos		= Cvar_Get( "vid_ypos",		"22",	CVAR_ARCHIVE );

	if ( !in_sdlStarted ) {
#ifdef _WIN32
		// the window class takes the game's icon (resource 1, IDI_ICON1)
		const char *icon = Com_TargetGame() == GAME_FAKK ? "1" : "2";
		SDL_SetHint( SDL_HINT_WINDOWS_INTRESOURCE_ICON, icon );
		SDL_SetHint( SDL_HINT_WINDOWS_INTRESOURCE_ICON_SMALL, icon );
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
	IN_StartupGamepad();
	if ( !in_gamepadStarted ) {
		Com_Printf( "Gamepad: off\n" );
	}
	in_gamepad->modified = qfalse;
	Com_Printf( "------------------------------------\n" );
}

/*
===========
IN_Shutdown
===========
*/
void IN_Shutdown( void ) {
	IN_DeactivateMouse();
	IN_ShutdownGamepad();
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

	// in_gamepad applies at once
	if ( in_gamepad->modified ) {
		in_gamepad->modified = qfalse;
		if ( in_gamepad->integer ) {
			IN_StartupGamepad();
		} else {
			IN_ShutdownGamepad();
			Com_Printf( "Gamepad: off\n" );
		}
	}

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
