/*
 * ui_menu.cpp -- loading the .urc menus and the menu stack
 *
 * Like Alice, every .urc file in ui/ is loaded when the UI starts, one menu
 * per file. A file is a menu line, the menu's keywords, `resource <Type> { }`
 * blocks of widget keywords, and `end.`; `include "file"` reads another file
 * into the current menu (FAKK2's ui/common.inc).
 *
 * The stack follows OpenMOHAA's MenuManager: pushing hides the current menu
 * and shows the new one, popping shows the menu below again. The UI holds the
 * engine's key catcher while the stack is not empty. showmenu menus are drawn
 * over the stack but take no input.
 */
#include "ui_local.h"
#include "ui_script.h"
#include "ui_widget.h"
#include "../qcommon/keycodes.h"

#include <stdlib.h>
#include <string.h>

static std::vector<std::unique_ptr<UIMenu>> s_menus;
static std::vector<UIMenu *> s_stack;   // the last is the current menu
static std::vector<UIMenu *> s_overlays; // showmenu

static std::vector<std::string> s_savedStack; // UI_SaveMenuStack

static const int MAX_INCLUDE_DEPTH = 8;

/*
==============================================================================
Loading
==============================================================================
*/

static void UI_ParseLayout( UIScript &script, UIMenu *&menu, int depth );

static void UI_ParseInclude( const std::string &path, UIMenu *&menu, int depth )
{
	UIScript include;

	if ( depth >= MAX_INCLUDE_DEPTH )
	{
		UI_Warning( "include %s: too deep\n", path.c_str() );
		return;
	}
	if ( !include.Load( path.c_str() ) )
	{
		UI_Warning( "include %s: file not found\n", path.c_str() );
		return;
	}
	UI_ParseLayout( include, menu, depth + 1 );
}

static void UI_ParseResource( UIScript &script, UIMenu *menu )
{
	std::string type, token;
	UIArgs args;

	if ( !script.GetToken( true, type ) )
	{
		UI_Warning( "%s:%d: resource without a type\n", script.Name(), script.Line() );
		return;
	}
	if ( !script.GetToken( true, token ) || token != "{" )
	{
		UI_Warning( "%s:%d: expected { after resource %s\n", script.Name(), script.Line(), type.c_str() );
		return;
	}

	std::unique_ptr<UIWidget> widget = UI_CreateWidget( type );
	widget->m_menu = menu;

	for ( ;; )
	{
		if ( !script.GetToken( true, token ) )
		{
			UI_Warning( "%s:%d: resource %s has no }\n", script.Name(), script.Line(), type.c_str() );
			break;
		}
		if ( token == "}" )
		{
			break;
		}

		int line = script.Line();
		script.GetLineArgs( args );
		if ( !widget->Command( token, args ) )
		{
			UI_Warning( "%s:%d: %s: unknown keyword %s\n", script.Name(), line, type.c_str(), token.c_str() );
		}
	}

	if ( !menu )
	{
		UI_Warning( "%s: resource %s before the menu line\n", script.Name(), type.c_str() );
		return;
	}
	menu->AddWidget( std::move( widget ) );
}

static void UI_ParseLayout( UIScript &script, UIMenu *&menu, int depth )
{
	std::string token;
	UIArgs args;

	while ( script.GetToken( true, token ) )
	{
		if ( !_stricmp( token.c_str(), "end." ) )
		{
			break;
		}
		if ( !_stricmp( token.c_str(), "menu" ) )
		{
			script.GetLineArgs( args );
			if ( menu )
			{
				UI_Warning( "%s:%d: a second menu line\n", script.Name(), script.Line() );
				continue;
			}
			if ( args.empty() )
			{
				UI_Warning( "%s:%d: menu without a name\n", script.Name(), script.Line() );
				continue;
			}

			float width = args.size() > 1 ? (float)atof( args[1].c_str() ) : 640.0f;
			float height = args.size() > 2 ? (float)atof( args[2].c_str() ) : 480.0f;
			std::string direction = args.size() > 3 ? args[3] : std::string();
			float motion = args.size() > 4 ? (float)atof( args[4].c_str() ) : 0.0f;

			auto created = std::make_unique<UIMenu>( args[0], width, height, direction, motion );
			menu = created.get();
			s_menus.push_back( std::move( created ) );
		}
		else if ( !_stricmp( token.c_str(), "include" ) || !_stricmp( token.c_str(), "postinclude" ) )
		{
			std::string path;
			script.GetToken( false, path );
			script.GetLineArgs( args );
			UI_ParseInclude( path, menu, depth );
		}
		else if ( !_stricmp( token.c_str(), "resource" ) )
		{
			UI_ParseResource( script, menu );
		}
		else
		{
			int line = script.Line();
			script.GetLineArgs( args );
			if ( !menu )
			{
				UI_Warning( "%s:%d: %s before the menu line\n", script.Name(), line, token.c_str() );
			}
			else if ( !menu->Command( token, args ) )
			{
				UI_Warning( "%s:%d: menu: unknown keyword %s\n", script.Name(), line, token.c_str() );
			}
		}
	}
}

static void UI_LoadLayout( const char *path )
{
	UIScript script;
	UIMenu *menu = nullptr;

	if ( !script.Load( path ) )
	{
		uii.Printf( "uilib: couldn't load %s\n", path );
		return;
	}

	size_t before = s_menus.size();
	UI_ParseLayout( script, menu, 0 );

	if ( !menu )
	{
		UI_Warning( "%s: no menu line\n", path );
		return;
	}

	// a later file with a menu's name does not replace it
	for ( size_t i = 0; i < before; i++ )
	{
		if ( !_stricmp( s_menus[i]->Name().c_str(), menu->Name().c_str() ) )
		{
			UI_Warning( "%s: menu %s is already loaded\n", path, menu->Name().c_str() );
			s_menus.pop_back();
			return;
		}
	}
}

// Alice reads its localized settings menu from the root, not ui/controls.urc
static std::string UI_LayoutPath( const char *fileName )
{
	if ( ui.game == GAME_ALICE && !_stricmp( fileName, "controls.urc" ) )
	{
		static const char localized[] = "controls_pc_int.urc";
		if ( uii.FS_ReadFile( localized, nullptr ) > 0 )
		{
			return localized;
		}
	}
	return std::string( "ui/" ) + fileName;
}

void UI_LoadMenus( void )
{
	int count = 0;
	char **files = uii.FS_ListFiles( "ui", "urc", &count );

	for ( int i = 0; i < count; i++ )
	{
		UI_LoadLayout( UI_LayoutPath( files[i] ).c_str() );
	}
	if ( files )
	{
		uii.FS_FreeFileList( files );
	}

	uii.Printf( "uilib: %d menus loaded\n", (int)s_menus.size() );
}

void UI_FreeMenus( void )
{
	s_stack.clear();
	s_overlays.clear();
	s_menus.clear();
}

int UI_NumMenus( void )
{
	return (int)s_menus.size();
}

void UI_ListMenus( void )
{
	for ( auto &menu : s_menus )
	{
		bool onStack = false;
		for ( UIMenu *m : s_stack )
		{
			onStack |= m == menu.get();
		}
		uii.Printf( "%c %s\n", onStack ? '*' : ' ', menu->Name().c_str() );
	}
	uii.Printf( "%d menus, %d on the stack\n", (int)s_menus.size(), (int)s_stack.size() );
}

/*
==============================================================================
The menu stack
==============================================================================
*/

UIMenu *UI_FindMenu( const std::string &name )
{
	for ( auto &menu : s_menus )
	{
		if ( !_stricmp( menu->Name().c_str(), name.c_str() ) )
		{
			return menu.get();
		}
	}
	return nullptr;
}

UIMenu *UI_CurrentMenu( void )
{
	return s_stack.empty() ? nullptr : s_stack.back();
}

UIWidget *UI_FindWidget( const std::string &name )
{
	for ( auto it = s_stack.rbegin(); it != s_stack.rend(); ++it )
	{
		if ( UIWidget *widget = ( *it )->FindWidget( name ) )
		{
			return widget;
		}
	}
	for ( auto &menu : s_menus )
	{
		if ( UIWidget *widget = menu->FindWidget( name ) )
		{
			return widget;
		}
	}
	return nullptr;
}

// the menus take keyboard and mouse; FAKK2's inventory opened for the mouse
// takes them too, but the game goes on
void UI_UpdateKeyCatcher( void )
{
	UI_SetKeyCatcher( !s_stack.empty() ? UILIB_CATCH_MENU
	                  : UI_InventoryWantsMouse() ? UILIB_CATCH_GAME : UILIB_CATCH_NONE );
}

bool UI_PushMenu( const std::string &name )
{
	UIMenu *menu = UI_FindMenu( name );

	if ( !menu )
	{
		uii.Printf( "Couldn't find menu %s\n", name.c_str() );
		return false;
	}

	UIMenu *current = UI_CurrentMenu();
	if ( current == menu )
	{
		return true;
	}
	if ( current )
	{
		current->Hide();
	}

	UI_CloseInventory();
	s_stack.push_back( menu );
	menu->Show();
	UI_MenuMouseMoved();
	UI_UpdateKeyCatcher();
	return true;
}

void UI_PopMenu( void )
{
	if ( s_stack.empty() )
	{
		return;
	}

	s_stack.back()->Hide();
	s_stack.pop_back();

	if ( UIMenu *current = UI_CurrentMenu() )
	{
		current->Show();
		UI_MenuMouseMoved();
	}
	UI_UpdateKeyCatcher();
}

void UI_ClearMenus( void )
{
	while ( !s_stack.empty() )
	{
		s_stack.back()->Hide();
		s_stack.pop_back();
	}
	UI_UpdateKeyCatcher();
}

// closes every menu if one is up, and opens name unless it was the current one
void UI_ToggleMenu( const std::string &name )
{
	UIMenu *current = UI_CurrentMenu();

	if ( current )
	{
		UI_ClearMenus();
		if ( !_stricmp( current->Name().c_str(), name.c_str() ) )
		{
			return;
		}
	}
	UI_PushMenu( name );
}

void UI_ShowMenu( const std::string &name )
{
	UIMenu *menu = UI_FindMenu( name );

	if ( !menu )
	{
		uii.Printf( "Couldn't find menu %s\n", name.c_str() );
		return;
	}
	for ( UIMenu *shown : s_overlays )
	{
		if ( shown == menu )
		{
			return;
		}
	}
	s_overlays.push_back( menu );
	menu->Show();
}

void UI_HideMenu( const std::string &name )
{
	for ( auto it = s_overlays.begin(); it != s_overlays.end(); ++it )
	{
		if ( !_stricmp( ( *it )->Name().c_str(), name.c_str() ) )
		{
			( *it )->Hide();
			s_overlays.erase( it );
			return;
		}
	}
}

bool UI_MenuIsFullscreen( void )
{
	UIMenu *current = UI_CurrentMenu();
	return current && current->IsFullscreen();
}

void UI_DrawMenus( void )
{
	UIMenu *current = UI_CurrentMenu();
	bool cursor = ui.showMouse && ( current || UI_InventoryWantsMouse() );

	if ( !current && s_overlays.empty() )
	{
		if ( cursor )
		{
			UI_BeginFrame();
			UI_DrawCursor();
		}
		return;
	}

	UI_BeginFrame();

	if ( current && current->IsFullscreen() )
	{
		static const UIColor black = { 0.0f, 0.0f, 0.0f, 1.0f };
		UI_FillScreen( current->HasBgFill() ? current->BgFill() : black );
	}

	UI_ClipToVirtualScreen( true );
	if ( current )
	{
		current->Display( 1.0f );
	}
	for ( UIMenu *menu : s_overlays )
	{
		menu->Display( 1.0f );
	}
	UI_ClipToVirtualScreen( false );

	if ( cursor )
	{
		UI_DrawCursor();
	}
}

/*
==============================================================================
Input
==============================================================================
*/

static bool s_padInput; // the last key came from the gamepad, the mouse still since

bool UI_PadInput( void )
{
	return s_padInput;
}

void UI_MenuMouseMoved( void )
{
	UIMenu *current = UI_CurrentMenu();

	s_padInput = false;

	if ( current )
	{
		float x, y;
		UI_CursorPosition( &x, &y );
		current->MouseMoved( x, y );
	}
}

// the gamepad drives the menus like the keyboard: the D-pad (and the left
// stick, which the engine sends as the D-pad while a menu is open) moves the
// selection and the sliders, A activates, B goes back, X is backspace (clears
// a bind list's keys, deletes in a field). Start is the engine's second
// escape key. A bind list waiting for a key gets the pad's own keys, A and B
// included; Start (escape) cancels the wait.
static int UI_PadMenuKey( int key )
{
	switch ( key )
	{
	case K_PAD_UP:		return K_UPARROW;
	case K_PAD_DOWN:	return K_DOWNARROW;
	case K_PAD_LEFT:	return K_LEFTARROW;
	case K_PAD_RIGHT:	return K_RIGHTARROW;
	case K_PAD_A:		return K_ENTER;
	case K_PAD_B:		return K_ESCAPE;
	case K_PAD_X:		return K_BACKSPACE;
	default:			return key;
	}
}

void UI_MenuKeyEvent( int key, bool down )
{
	UIMenu *current = UI_CurrentMenu();

	if ( !current )
	{
		return;
	}

	if ( !down )
	{
		current->KeyUp( key );
		return;
	}

	s_padInput = key >= K_PAD_A && key <= K_PAD_RT;
	if ( !current->SelectedCapturesKeys() )
	{
		// Y saves on FAKK2's load and save screen
		if ( key == K_PAD_Y )
		{
			if ( UIWidget *list = current->FindWidget( "LoadSaveList" ) )
			{
				list->Command( "savegame", {} );
				return;
			}
		}
		key = UI_PadMenuKey( key );
	}

	if ( key == K_ESCAPE && !current->SelectedCapturesKeys() )
	{
		// UI_MenuEscape (ref: 30dc87b2): on a settings page, Escape cancels the page
		// and goes back to the settings' main page instead of closing the menu
		if ( ui.game == GAME_ALICE && !_stricmp( current->Name().c_str(), "controls" ) &&
		     !current->ActiveGroup().empty() && _stricmp( current->ActiveGroup().c_str(), "group_main" ) )
		{
			UI_Execute( "ui_restorecvars " + current->ActiveGroup() + "; widgetcommand TitleBar activategroup group_main" );
			return;
		}

		// while disconnected the last menu stays: there is no game to go back to
		if ( s_stack.size() == 1 && !uii.Client_IsActive() )
		{
			return;
		}
		UI_PopMenu();
		return;
	}

	current->KeyDown( key );
}

void UI_MenuCharEvent( int ch )
{
	if ( UIMenu *current = UI_CurrentMenu() )
	{
		current->CharEvent( ch );
	}
}

/*
==============================================================================
Restarts
==============================================================================
*/

// vid_restart and snd_restart restart the UI with the renderer. Alice's UI
// outlives them; uilib keeps the names of the open menus and reopens them
void UI_SaveMenuStack( void )
{
	s_savedStack.clear();
	for ( UIMenu *menu : s_stack )
	{
		s_savedStack.push_back( menu->Name() );
	}
}

void UI_RestoreMenuStack( void )
{
	std::vector<std::string> names;
	names.swap( s_savedStack );

	for ( const std::string &name : names )
	{
		UI_PushMenu( name );
	}
}
