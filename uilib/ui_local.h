/*
 * ui_local.h -- uilib internals shared by the library's source files
 */
#pragma once

#include "ui_public.h"

#include <string>

extern uiimport_t uii; // the engine's services, copied in UILib_GetAPI

struct uiGlobals_t
{
	gameType_t game;
	int vidWidth;
	int vidHeight;
	int realtime;      // last Refresh time, in msec

	int mouseX;        // cursor, in screen pixels
	int mouseY;
	bool showMouse;    // ui_showmouse / ui_hidemouse

	int catcher;       // the engine's key catcher the UI holds: UILIB_CATCH_*
	int requestedMenu; // last UILIB_MENU_* asked for by the engine
};

extern uiGlobals_t ui;

/* ui_main.cpp */
const char *UI_GameName( void );
void UI_SetKeyCatcher( int catcher ); // UILIB_CATCH_*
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
void  UI_DrawPicColor( const UIRect &rect, int shader, bool tile, const UIColor &color, float alpha );
void  UI_DrawSubPic( const UIRect &rect, int shader, float s1, float t1, float s2, float t2, const UIColor &color );
void  UI_RectToScreen( const UIRect &rect, float *x, float *y, float *w, float *h ); // under the origin
void  UI_DrawString( fontheader_t *font, const char *text, float x, float y, float scale, float angle,
                     float spacingX, float spacingY, const UIColor &color, float alpha );
float UI_TextWidth( fontheader_t *font, const char *text );  // virtual pixels at scale 1
float UI_FontHeight( fontheader_t *font );                   // virtual pixels at scale 1
fontheader_t *UI_DefaultFont( void );
void  UI_ScreenTransform( float *scale, float *offsetX, float *offsetY ); // virtual to screen: screen = offset + virtual * scale
void  UI_SetDrawScale( float mult );
void  UI_ClipToVirtualScreen( bool clip );
void  UI_ClipToRect( const UIRect &rect );                // the scissor to a virtual rect (under the origin)

/* ui_worldmap.cpp: Alice's loading screen */
void  UI_DrawWorldMap( void );
void  UI_ShutdownWorldMap( void );
void  UI_CursorPosition( float *x, float *y );               // the cursor in virtual coordinates
void  UI_SetCursorPosition( float x, float y );               // virtual coordinates (ui_click)
void  UI_DrawCursor( void );
void  UI_ClearDrawCache( void );                             // forgets shader, sound and font handles

int   UI_RegisterShader( const std::string &name );
int   UI_RegisterSound( const std::string &name );
void  UI_PlaySound( const std::string &name ); // by name: an alias picks at each play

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
bool  UI_PadInput( void );      // the last key in a menu came from the gamepad, and the mouse has not moved since
void  UI_MenuCharEvent( int ch );
void  UI_UpdateKeyCatcher( void ); // the menus' catcher, or the inventory's
void  UI_SaveMenuStack( void );    // remembers the open menus across a UI restart (vid_restart)
void  UI_RestoreMenuStack( void );
bool  UI_MenuIsFullscreen( void );
int   UI_NumMenus( void );
void  UI_ListMenus( void );

/* ui_hud.cpp: 3D models and Alice's HUD */
int   UI_RegisterModel( const std::string &name );
// the scene for a model whose centre lands at (320 + posX, 240 + posY) virtual
void  UI_ModelView( float posX, float posY, int anchor, uiModelDraw_t *draw, float hudScale = 1.0f );
// where a model's centre goes so its largest side is 1/size of the view
void  UI_ModelCenter( int model, float size, float origin[3] );
void  UI_DrawModel3D( int model, const char *anim, int frame, const float angles[3],
                      float posX, float posY, float size, int anchor, float hudScale = 1.0f );
void  UI_InitHUD( void );
void  UI_ShutdownHUD( void );
void  UI_DrawHUD( int realtime );
void  UI_WidgetPrint( const char *widget, const char *text );
void  UI_Hud_f( void );

/* ui_fakklabel.cpp: FAKK2's HUD menus and the inventory's HUD models */
void  UI_InitFakkHud( void );
void  UI_ShutdownFakkHud( void );
void  UI_DrawFakkHud( void );
void  UI_CenterPrint_f( void );
void  UI_LocationPrint_f( void );
void  UI_CenterPrint( const char *text, float alpha );

/* ui_inventory.cpp: FAKK2's inventory screen */
bool  UI_InventoryOpen( void );
bool  UI_InventoryWantsMouse( void );  // opened by inventory: the cursor and the mouse buttons
void  UI_CloseInventory( void );
void  UI_ShutdownInventory( void );
void  UI_DrawInventory( void );
void  UI_InventoryMouseMoved( void );
bool  UI_InventoryKeyEvent( int key, bool down ); // false: the key runs its binding
void  UI_Inventory_f( void );
void  UI_WarpInv_f( void );
void  UI_NextInv_f( void );
void  UI_PrevInv_f( void );
