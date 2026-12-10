/*
 * ui_main.cpp -- uilib entry points (UILib_GetAPI and the uiexport_t functions)
 *
 * Phase 1: the bridge only. No menus are loaded yet, so asking for a menu does
 * not take the key catcher and the engine keeps its console fallback.
 */
#include "ui_local.h"

#include <string.h>

uiimport_t uii;
uiGlobals_t ui;

static const char *UI_MenuName( int menu )
{
	switch ( menu )
	{
	case UILIB_MENU_NONE:   return "none";
	case UILIB_MENU_MAIN:   return "main";
	case UILIB_MENU_INGAME: return "ingame";
	default:                return "unknown";
	}
}

const char *UI_GameName( void )
{
	return ui.game == UILIB_GAME_ALICE ? "Alice" : "FAKK2";
}

void UI_SetKeyCatcher( bool wantsInput )
{
	if ( ui.hasCatcher == wantsInput )
	{
		return;
	}
	ui.hasCatcher = wantsInput;
	uii.SetKeyCatcher( wantsInput ? 1 : 0 );
}

/*
==============================================================================
Console commands
==============================================================================
*/

static void UI_ListMenus_f( void )
{
	uii.Printf( "No menus loaded.\n" );
}

struct uiCommand_t
{
	const char *name;
	void ( *func )( void );
};

static const uiCommand_t s_commands[] =
{
	{ "listmenus", UI_ListMenus_f },
};

static const int NUM_COMMANDS = (int)( sizeof( s_commands ) / sizeof( s_commands[0] ) );

static const char *s_commandNames[NUM_COMMANDS + 1];

static void UIE_ConsoleCommand( void )
{
	const char *cmd = uii.Cmd_Argv( 0 );

	for ( int i = 0; i < NUM_COMMANDS; i++ )
	{
		if ( !_stricmp( cmd, s_commands[i].name ) )
		{
			s_commands[i].func();
			return;
		}
	}
}

/*
==============================================================================
uiexport_t
==============================================================================
*/

static void UIE_Init( int game, int vidWidth, int vidHeight )
{
	memset( &ui, 0, sizeof( ui ) );
	ui.game = game;
	ui.vidWidth = vidWidth;
	ui.vidHeight = vidHeight;
	ui.mouseX = vidWidth / 2;
	ui.mouseY = vidHeight / 2;
	ui.requestedMenu = UILIB_MENU_NONE;

	uii.Printf( "uilib: %s UI, %dx%d\n", UI_GameName(), vidWidth, vidHeight );
}

static void UIE_Shutdown( void )
{
	UI_SetKeyCatcher( false );
}

static void UIE_Refresh( int realtime )
{
	ui.realtime = realtime;
}

static void UIE_DrawConnectScreen( int overlay )
{
	(void)overlay;
}

static int UIE_IsFullscreen( void )
{
	return 0;
}

static void UIE_SetActiveMenu( int menu )
{
	// the engine asks for the main menu every frame while disconnected:
	// report only the changes
	if ( menu != ui.requestedMenu && menu != UILIB_MENU_NONE )
	{
		uii.DPrintf( "uilib: no %s menu loaded\n", UI_MenuName( menu ) );
	}
	ui.requestedMenu = menu;

	if ( menu == UILIB_MENU_NONE )
	{
		UI_SetKeyCatcher( false );
	}
}

static void UIE_KeyEvent( int key, int down )
{
	(void)key;
	(void)down;
}

static void UIE_CharEvent( int ch )
{
	(void)ch;
}

static void UIE_MouseEvent( int dx, int dy )
{
	ui.mouseX += dx;
	ui.mouseY += dy;

	if ( ui.mouseX < 0 )              ui.mouseX = 0;
	if ( ui.mouseX > ui.vidWidth - 1 )  ui.mouseX = ui.vidWidth - 1;
	if ( ui.mouseY < 0 )              ui.mouseY = 0;
	if ( ui.mouseY > ui.vidHeight - 1 ) ui.mouseY = ui.vidHeight - 1;
}

static uiexport_t s_exports;

extern "C" uiexport_t *UILib_GetAPI( int apiVersion, const uiimport_t *imports )
{
	if ( apiVersion != UILIB_API_VERSION || !imports )
	{
		return NULL;
	}

	uii = *imports;

	for ( int i = 0; i < NUM_COMMANDS; i++ )
	{
		s_commandNames[i] = s_commands[i].name;
	}
	s_commandNames[NUM_COMMANDS] = NULL;

	s_exports.Init = UIE_Init;
	s_exports.Shutdown = UIE_Shutdown;
	s_exports.Refresh = UIE_Refresh;
	s_exports.DrawConnectScreen = UIE_DrawConnectScreen;
	s_exports.IsFullscreen = UIE_IsFullscreen;
	s_exports.SetActiveMenu = UIE_SetActiveMenu;
	s_exports.KeyEvent = UIE_KeyEvent;
	s_exports.CharEvent = UIE_CharEvent;
	s_exports.MouseEvent = UIE_MouseEvent;
	s_exports.consoleCommands = s_commandNames;
	s_exports.ConsoleCommand = UIE_ConsoleCommand;

	return &s_exports;
}
