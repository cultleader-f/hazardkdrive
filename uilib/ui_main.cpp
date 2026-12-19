/*
 * ui_main.cpp -- uilib entry points (UILib_GetAPI, the uiexport_t functions
 * and the console commands)
 */
#include "ui_local.h"
#include "ui_widget.h"
#include "../qcommon/keycodes.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

uiimport_t uii;
uiGlobals_t ui;

static const char MAIN_MENU[] = "main"; // both games' main menu, ui/main.urc

const char *UI_GameName( void )
{
	return ui.game == GAME_ALICE ? "Alice" : "FAKK2";
}

void UI_SetKeyCatcher( int catcher )
{
	if ( ui.catcher == catcher )
	{
		return;
	}
	ui.catcher = catcher;
	uii.SetKeyCatcher( catcher );
}

// a key while the UI has the catcher: to the menus, or to the inventory when
// it is open without one; false if not used
static bool UI_KeyEvent( int key, bool down )
{
	if ( !UI_CurrentMenu() && UI_InventoryOpen() )
	{
		return UI_InventoryKeyEvent( key, down );
	}
	UI_MenuKeyEvent( key, down );
	return true;
}

static void UI_MouseMoved( void )
{
	if ( UI_CurrentMenu() )
	{
		UI_MenuMouseMoved();
	}
	else
	{
		UI_InventoryMouseMoved();
	}
}

// whole-word occurrences of one command name in a command line
static std::string UI_RenameCommand( const std::string &text, const char *from, const char *to )
{
	std::string result;
	size_t length = strlen( from );
	size_t start = 0;

	for ( size_t pos; ( pos = text.find( from, start ) ) != std::string::npos; start = pos + length )
	{
		bool wordStart = pos == 0 || strchr( "; \t\n", text[pos - 1] );
		bool wordEnd = pos + length == text.size() || strchr( "; \t\n", text[pos + length] );
		result.append( text, start, pos - start );
		result += wordStart && wordEnd ? to : from;
	}
	result.append( text, start, std::string::npos );
	return result;
}

void UI_Execute( const std::string &rawCommand )
{
	// Alice's menus mean its own toggleconsole (UI_ToggleConsole_f)
	std::string command = ui.game == GAME_ALICE
	                    ? UI_RenameCommand( rawCommand, "toggleconsole", "ui_toggleconsole" ) : rawCommand;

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

std::string UI_CvarValue( const std::string &name, bool *pending, int *flags )
{
	char value[256];
	int cvarFlags = 0;
	int isPending = uii.Cvar_GetPending( name.c_str(), value, sizeof( value ), &cvarFlags );

	if ( pending )
	{
		*pending = isPending != 0;
	}
	if ( flags )
	{
		*flags = cvarFlags;
	}
	return value;
}

void UI_SetCvar( const std::string &name, const std::string &value )
{
	uii.Cvar_Set( name.c_str(), value.c_str() );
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

// ui_setcvars, ui_restorecvars, ui_resetcvars [group]: the current menu's
// linkcvar widgets, as Alice's commands and MenuManager (ref: 574ca82b)
static std::string UI_GroupArg( void )
{
	return uii.Cmd_Argc() > 1 ? uii.Cmd_Argv( 1 ) : "";
}

static void UI_SetCvars_f( void )
{
	if ( UIMenu *menu = UI_CurrentMenu() )
	{
		menu->SetCvars( UI_GroupArg() );
	}
}

static void UI_RestoreCvars_f( void )
{
	if ( UIMenu *menu = UI_CurrentMenu() )
	{
		menu->RestoreCvars( UI_GroupArg() );
	}
}

static void UI_ResetCvars_f( void )
{
	if ( UIMenu *menu = UI_CurrentMenu() )
	{
		menu->ResetCvars( UI_GroupArg() );
	}
}

// The menus' Apply (ref: 5d2a9c61): the restarts the changed settings wait
// for, after the rest of the button's command
static void UI_CheckRestart_f( void )
{
	UIMenu *menu = UI_CurrentMenu();
	bool video, sound;

	if ( !menu )
	{
		return;
	}
	menu->PendingRestarts( &video, &sound );
	if ( video )
	{
		UI_Execute( "vid_restart; in_restart" );
	}
	if ( sound )
	{
		UI_Execute( "snd_restart; in_restart" );
	}
}

// Alice's toggleconsole (ref: 10140821) is not Q3's: it creates its hidden
// console window while ui_console is set and destroys it when cleared, so the
// console key works or not. The Console checkbox and the game page's Cancel
// run it. our console is always there, so it does nothing here
static void UI_ToggleConsole_f( void )
{
}

// ui_click <x> <y> [down|up|move]: a developer test, a mouse1 click at
// virtual coordinates; or only the press, the release or the move, for a drag
static void UI_Click_f( void )
{
	if ( uii.Cmd_Argc() < 3 )
	{
		uii.Printf( "usage: ui_click <x> <y> [down|up|move]\n" );
		return;
	}
	const char *part = uii.Cmd_Argc() > 3 ? uii.Cmd_Argv( 3 ) : "";
	UI_SetCursorPosition( (float)atof( uii.Cmd_Argv( 1 ) ), (float)atof( uii.Cmd_Argv( 2 ) ) );
	UI_MouseMoved();
	if ( !_stricmp( part, "move" ) )
	{
		return;
	}
	if ( _stricmp( part, "up" ) )
	{
		UI_KeyEvent( K_MOUSE1, true );
	}
	if ( _stricmp( part, "down" ) )
	{
		UI_KeyEvent( K_MOUSE1, false );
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
	{ "ui_setcvars",     UI_SetCvars_f },
	{ "ui_restorecvars", UI_RestoreCvars_f },
	{ "ui_resetcvars",   UI_ResetCvars_f },
	{ "ui_checkrestart", UI_CheckRestart_f },
	{ "ui_toggleconsole", UI_ToggleConsole_f },
	{ "ui_click",        UI_Click_f },
	{ "ui_showmouse",  UI_ShowMouse_f },
	{ "ui_hidemouse",  UI_HideMouse_f },
	{ "ui_hud",        UI_Hud_f },
	{ "centerprint",   UI_CenterPrint_f },
	{ "locationprint", UI_LocationPrint_f },
};

// FAKK2's inventory; Alice has no commands of these names
static const uiCommand_t s_fakkCommands[] =
{
	{ "inventory",     UI_Inventory_f },
	{ "warpinv",       UI_WarpInv_f },
	{ "nextinv",       UI_NextInv_f },
	{ "previnv",       UI_PrevInv_f },
};

static const int NUM_FAKK_COMMANDS = (int)( sizeof( s_fakkCommands ) / sizeof( s_fakkCommands[0] ) );

static const int NUM_COMMANDS = (int)( sizeof( s_commands ) / sizeof( s_commands[0] ) );

static const char *s_commandNames[NUM_COMMANDS + NUM_FAKK_COMMANDS + 1];

// the commands of the game being played, for the engine to add after Init
static void UI_ListCommands( void )
{
	int count = 0;
	for ( const uiCommand_t &command : s_commands )
	{
		s_commandNames[count++] = command.name;
	}
	if ( ui.game == GAME_FAKK )
	{
		for ( const uiCommand_t &command : s_fakkCommands )
		{
			s_commandNames[count++] = command.name;
		}
	}
	s_commandNames[count] = NULL;
}

static void UIE_ConsoleCommand( void )
{
	const char *cmd = uii.Cmd_Argv( 0 );

	for ( const uiCommand_t &command : s_commands )
	{
		if ( !_stricmp( cmd, command.name ) )
		{
			command.func();
			return;
		}
	}
	if ( ui.game == GAME_FAKK )
	{
		for ( const uiCommand_t &command : s_fakkCommands )
		{
			if ( !_stricmp( cmd, command.name ) )
			{
				command.func();
				return;
			}
		}
	}
}

/*
==============================================================================
uiexport_t
==============================================================================
*/

static void UIE_Init( gameType_t game, int vidWidth, int vidHeight )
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
	UI_ListCommands();

	// 0 silences the buttons' hover sounds (FAKK2 says each button's name)
	uii.Cvar_Create( "ui_hoversounds", "1", UILIB_CVAR_ARCHIVE );
	uii.Cvar_Create( "ui_mouseSpeed", "1", UILIB_CVAR_ARCHIVE );

	UI_ClearDrawCache();
	UI_LoadMenus();
	UI_RestoreMenuStack();
	UI_InitHUD();
}

static void UIE_Shutdown( void )
{
	UI_SaveMenuStack(); // a vid_restart from the settings menu comes back to it
	UI_FreeMenus();     // no hidecommands: the engine is going down
	UI_ShutdownHUD();
	UI_ShutdownInventory();
	UI_ShutdownWorldMap();
	UI_ClearDrawCache();
	UI_SetKeyCatcher( UILIB_CATCH_NONE );
}

static void UIE_Refresh( int realtime )
{
	ui.realtime = realtime;
	UI_DrawMenus();
}

static void UIE_DrawHUD( int realtime )
{
	UI_DrawHUD( realtime );
}

// FAKK2's screen until the game is entered (ref: 76155677): black, and while
// a map loads its "loading" picture (256x256, its shader pulses) centred.
// fakk2 draws it at its own size in screen pixels; we scale it as
// the menus (the 640x480 screen's scale), so it keeps its size at any resolution
static void UI_DrawFakkLoading( void )
{
	char server[256];

	UI_BeginFrame();
	UI_FillScreen( UIColor{ 0.0f, 0.0f, 0.0f, 1.0f } );
	if ( uii.Client_GetLoadingInfo( server, sizeof( server ) ) < 0 )
	{
		return;
	}

	int shader = UI_RegisterShader( "textures/menu/loading" );
	if ( !shader )
	{
		return;
	}
	float scale, offsetX, offsetY;
	UI_ScreenTransform( &scale, &offsetX, &offsetY );
	float w = uii.Rend_GetShaderWidth( shader ) * scale;
	float h = uii.Rend_GetShaderHeight( shader ) * scale;
	uii.Rend_SetColor( nullptr );
	uii.Rend_DrawStretchPic( ( ui.vidWidth - w ) * 0.5f, ( ui.vidHeight - h ) * 0.5f, w, h, 0.0f, 0.0f, 1.0f, 1.0f,
	                         shader );
}

static void UIE_DrawConnectScreen( int overlay )
{
	(void)overlay;
	if ( ui.game == GAME_ALICE )
	{
		UI_DrawWorldMap();
	}
	else
	{
		UI_DrawFakkLoading();
	}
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

static int UIE_KeyEvent( int key, int down )
{
	return UI_KeyEvent( key, down != 0 ) ? 1 : 0;
}

static int UIE_GameKeyEvent( int key )
{
	return !UI_CurrentMenu() && UI_InventoryOpen() && UI_InventoryKeyEvent( key, true ) ? 1 : 0;
}

static void UIE_CharEvent( int ch )
{
	UI_MenuCharEvent( ch );
}

static void UIE_MouseEvent( int dx, int dy )
{
	static float fracX = 0.0f;
	static float fracY = 0.0f;
	float speed = uii.Cvar_GetValue( "ui_mouseSpeed" );
	if ( speed < 0.1f ) speed = 0.1f;
	if ( speed > 5.0f ) speed = 5.0f;
	float scale = ( ( ui.vidHeight > 480 ) ? ( ui.vidHeight / 480.0f ) : 1.0f ) * speed;

	fracX += dx * scale;
	fracY += dy * scale;
	int stepX = (int)fracX;
	int stepY = (int)fracY;
	fracX -= stepX;
	fracY -= stepY;

	ui.mouseX += stepX;
	ui.mouseY += stepY;

	if ( ui.mouseX < 0 )                { ui.mouseX = 0; fracX = 0.0f; }
	if ( ui.mouseX > ui.vidWidth - 1 )  { ui.mouseX = ui.vidWidth - 1; fracX = 0.0f; }
	if ( ui.mouseY < 0 )                { ui.mouseY = 0; fracY = 0.0f; }
	if ( ui.mouseY > ui.vidHeight - 1 ) { ui.mouseY = ui.vidHeight - 1; fracY = 0.0f; }

	UI_MouseMoved();
}

static uiexport_t s_exports;

extern "C" uiexport_t *UILib_GetAPI( int apiVersion, const uiimport_t *imports )
{
	if ( apiVersion != UILIB_API_VERSION || !imports )
	{
		return NULL;
	}

	uii = *imports;

	s_commandNames[0] = NULL; // filled by Init

	s_exports.Init = UIE_Init;
	s_exports.Shutdown = UIE_Shutdown;
	s_exports.Refresh = UIE_Refresh;
	s_exports.DrawHUD = UIE_DrawHUD;
	s_exports.WidgetPrint = UI_WidgetPrint;
	s_exports.DrawConnectScreen = UIE_DrawConnectScreen;
	s_exports.IsFullscreen = UIE_IsFullscreen;
	s_exports.SetActiveMenu = UIE_SetActiveMenu;
	s_exports.KeyEvent = UIE_KeyEvent;
	s_exports.GameKeyEvent = UIE_GameKeyEvent;
	s_exports.CharEvent = UIE_CharEvent;
	s_exports.MouseEvent = UIE_MouseEvent;
	s_exports.consoleCommands = s_commandNames;
	s_exports.ConsoleCommand = UIE_ConsoleCommand;

	return &s_exports;
}
