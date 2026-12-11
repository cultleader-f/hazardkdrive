/*
 * ui_local.h -- uilib internals shared by the library's source files
 */
#pragma once

#include "ui_public.h"

#include <string>

extern uiimport_t uii; // the engine's services, copied in UILib_GetAPI

struct uiGlobals_t
{
	int game;          // uilibGame_t
	int vidWidth;
	int vidHeight;
	int realtime;      // last Refresh time, in msec

	int mouseX;        // cursor, in screen pixels
	int mouseY;
	bool showMouse;    // ui_showmouse / ui_hidemouse

	bool hasCatcher;   // the UI holds the engine's key catcher
	int requestedMenu; // last UILIB_MENU_* asked for by the engine
};

extern uiGlobals_t ui;

/* ui_main.cpp */
const char *UI_GameName( void );
void UI_SetKeyCatcher( bool wantsInput );
void UI_Execute( const std::string &command ); // appends to the command buffer, with a newline
void UI_Warning( const char *fmt, ... );       // developer messages

// a cvar's value after the next restart: its latched value if a change waits
std::string UI_CvarValue( const std::string &name, bool *pending = nullptr, int *flags = nullptr );
void UI_SetCvar( const std::string &name, const std::string &value );

/* ui_draw.cpp: the 640x480 virtual screen, pillarboxed and centered */
struct UIColor;
struct UIRect;
struct fontheader_t;

void  UI_BeginFrame( void );
void  UI_SetOrigin( float x, float y );       // the menu's corner, added to every rect
void  UI_FillScreen( const UIColor &color );  // the whole screen, black bars included
void  UI_FillRect( const UIRect &rect, const UIColor &color, float alpha );
void  UI_DrawPic( const UIRect &rect, int shader, bool tile, float alpha );
void  UI_DrawString( fontheader_t *font, const char *text, float x, float y, float scale, float angle,
                     float spacingX, float spacingY, const UIColor &color, float alpha );
float UI_TextWidth( fontheader_t *font, const char *text );  // virtual pixels at scale 1
float UI_FontHeight( fontheader_t *font );                   // virtual pixels at scale 1
fontheader_t *UI_DefaultFont( void );
void  UI_CursorPosition( float *x, float *y );               // the cursor in virtual coordinates
void  UI_SetCursorPosition( float x, float y );               // virtual coordinates (ui_click)
void  UI_DrawCursor( void );
void  UI_ClearDrawCache( void );                             // forgets shader, sound and font handles

int   UI_RegisterShader( const std::string &name );
int   UI_RegisterSound( const std::string &name );

/* ui_menu.cpp: the menu stack */
class UIMenu;
class UIWidget;

void  UI_LoadMenus( void );
void  UI_FreeMenus( void );
UIMenu *UI_FindMenu( const std::string &name );
UIMenu *UI_CurrentMenu( void );
UIWidget *UI_FindWidget( const std::string &name ); // the current menu first, then every menu
bool  UI_PushMenu( const std::string &name );
void  UI_PopMenu( void );
void  UI_ToggleMenu( const std::string &name );
void  UI_ShowMenu( const std::string &name );        // a non-modal overlay
void  UI_HideMenu( const std::string &name );
void  UI_ClearMenus( void );
void  UI_DrawMenus( void );
void  UI_MenuKeyEvent( int key, bool down );
void  UI_MenuMouseMoved( void );
void  UI_MenuCharEvent( int ch );
void  UI_SaveMenuStack( void );    // remembers the open menus across a UI restart (vid_restart)
void  UI_RestoreMenuStack( void );
bool  UI_MenuIsFullscreen( void );
int   UI_NumMenus( void );
void  UI_ListMenus( void );
