/*
 * ui_main.cpp -- uilib entry points (UILib_GetAPI, the uiexport_t functions
 * and the console commands)
 */
#include "ui_local.h"
#include "ui_widget.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

uiimport_t uii;
uiGlobals_t ui;

static const char MAIN_MENU[] = "main"; // both games' main menu, ui/main.urc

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

void UI_Execute( const std::string &command )
{
	if ( command.empty() )
	{
		return;
	}
	if ( command.back() == '\n' )
	{
		uii.Cmd_Execute( command.c_str() );
	}
	else
	{
		uii.Cmd_Execute( ( command + "\n" ).c_str() );
	}
}

void UI_Warning( const char *fmt, ... )
{
	char text[1024];
	va_list args;

	va_start( args, fmt );
	vsnprintf( text, sizeof( text ), fmt, args );
	va_end( args );

	uii.DPrintf( "uilib: %s", text );
}

/*
==============================================================================
Console commands
==============================================================================
*/

static void UI_ListMenus_f( void )
{
	UI_ListMenus();
}

static void UI_PushMenu_f( void )
{
	if ( uii.Cmd_Argc() < 2 )
	{
		uii.Printf( "usage: pushmenu <menu>\n" );
		return;
	}
	UI_PushMenu( uii.Cmd_Argv( 1 ) );
}

// Alice's forcemenu skips the menu's slide in, which uilib does not draw
static void UI_ForceMenu_f( void )
{
	if ( uii.Cmd_Argc() < 2 )
	{
		uii.Printf( "usage: forcemenu <menu>\n" );
		return;
	}
	UI_PushMenu( uii.Cmd_Argv( 1 ) );
}

static void UI_PopMenu_f( void )
{
	UI_PopMenu();
}

static void UI_ToggleMenu_f( void )
{
	if ( uii.Cmd_Argc() < 2 )
	{
		uii.Printf( "usage: togglemenu <menu>\n" );
		return;
	}
	UI_ToggleMenu( uii.Cmd_Argv( 1 ) );
}

static void UI_ShowMenu_f( void )
{
	if ( uii.Cmd_Argc() < 2 )
	{
		uii.Printf( "usage: showmenu <menu>\n" );
		return;
	}
	UI_ShowMenu( uii.Cmd_Argv( 1 ) );
}

static void UI_HideMenu_f( void )
{
	if ( uii.Cmd_Argc() < 2 )
	{
		uii.Printf( "usage: hidemenu <menu>\n" );
		return;
	}
	UI_HideMenu( uii.Cmd_Argv( 1 ) );
}

// widgetcommand <widget> <keyword> [args]: runs a .urc keyword on a widget
// (or on a menu, by its name)
static void UI_WidgetCommand_f( void )
{
	int argc = uii.Cmd_Argc();

	if ( argc < 3 )
	{
		uii.Printf( "usage: widgetcommand <widget> <keyword> [args]\n" );
		return;
	}

	std::string name = uii.Cmd_Argv( 1 );
	std::string keyword = uii.Cmd_Argv( 2 );
	UIArgs args;
	for ( int i = 3; i < argc; i++ )
	{
		args.push_back( uii.Cmd_Argv( i ) );
	}

	UIWidget *widget = UI_FindWidget( name );
	if ( !widget )
	{
		widget = UI_FindMenu( name );
	}
	if ( !widget )
	{
		UI_Warning( "widgetcommand: no widget %s\n", name.c_str() );
		return;
	}
	if ( !widget->Command( keyword, args ) )
	{
		UI_Warning( "widgetcommand: %s: unknown keyword %s\n", name.c_str(), keyword.c_str() );
	}
}

static void UI_ShowMouse_f( void )
{
	ui.showMouse = true;
}

static void UI_HideMouse_f( void )
{
	ui.showMouse = false;
}

struct uiCommand_t
{
	const char *name;
	void ( *func )( void );
};

static const uiCommand_t s_commands[] =
{
	{ "listmenus",     UI_ListMenus_f },
	{ "pushmenu",      UI_PushMenu_f },
	{ "forcemenu",     UI_ForceMenu_f },
	{ "popmenu",       UI_PopMenu_f },
	{ "togglemenu",    UI_ToggleMenu_f },
	{ "showmenu",      UI_ShowMenu_f },
	{ "hidemenu",      UI_HideMenu_f },
	{ "widgetcommand", UI_WidgetCommand_f },
	{ "ui_showmouse",  UI_ShowMouse_f },
	{ "ui_hidemouse",  UI_HideMouse_f },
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
	ui.showMouse = true;
	ui.requestedMenu = UILIB_MENU_NONE;
	ui.realtime = uii.Milliseconds();

	uii.Printf( "uilib: %s UI, %dx%d\n", UI_GameName(), vidWidth, vidHeight );

	UI_ClearDrawCache();
	UI_LoadMenus();
}

static void UIE_Shutdown( void )
{
	UI_FreeMenus(); // no hidecommands: the engine is going down
	UI_ClearDrawCache();
	UI_SetKeyCatcher( false );
}

static void UIE_Refresh( int realtime )
{
	ui.realtime = realtime;
	UI_DrawMenus();
}

static void UIE_DrawConnectScreen( int overlay )
{
	(void)overlay;
}

static int UIE_IsFullscreen( void )
{
	return UI_MenuIsFullscreen() ? 1 : 0;
}

static void UIE_SetActiveMenu( int menu )
{
	bool changed = menu != ui.requestedMenu;
	ui.requestedMenu = menu;

	if ( menu == UILIB_MENU_NONE )
	{
		UI_ClearMenus();
		return;
	}

	// main and in-game are the same menu; its back-to-game button shows only
	// while the player is alive. The engine asks for the main menu every frame
	// while disconnected: push it only when no menu is up.
	if ( UI_CurrentMenu() )
	{
		return;
	}
	if ( !UI_FindMenu( MAIN_MENU ) )
	{
		if ( changed )
		{
			uii.DPrintf( "uilib: no %s menu loaded\n", MAIN_MENU );
		}
		return;
	}
	UI_PushMenu( MAIN_MENU );
}

static void UIE_KeyEvent( int key, int down )
{
	UI_MenuKeyEvent( key, down != 0 );
}

static void UIE_CharEvent( int ch )
{
	(void)ch; // text fields: not yet
}

static void UIE_MouseEvent( int dx, int dy )
{
	ui.mouseX += dx;
	ui.mouseY += dy;

	if ( ui.mouseX < 0 )                ui.mouseX = 0;
	if ( ui.mouseX > ui.vidWidth - 1 )  ui.mouseX = ui.vidWidth - 1;
	if ( ui.mouseY < 0 )                ui.mouseY = 0;
	if ( ui.mouseY > ui.vidHeight - 1 ) ui.mouseY = ui.vidHeight - 1;

	UI_MenuMouseMoved();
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
