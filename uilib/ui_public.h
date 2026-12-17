/*
 * ui_public.h -- interface between the engine and the native .urc UI library
 *
 * uilib is the lean C++ re-implementation of Ritual's `uilib` that Alice and
 * FAKK2 embed in their executables. The engine (client/cl_ui.c) fills a
 * uiimport_t with its services and gets a uiexport_t back from UILib_GetAPI.
 *
 * This header is plain C and includes no engine header but q_game.h, so uilib
 * stays engine-agnostic: handles are ints, booleans are ints, colors are
 * float[4], and fonts are the renderer's opaque `struct fontheader_t`.
 */
#ifndef UILIB_UI_PUBLIC_H
#define UILIB_UI_PUBLIC_H

#ifdef __cplusplus
extern "C" {
#endif

#include "../qcommon/q_game.h" /* gameType_t: which game's .urc dialect and engine-side menus */

#define UILIB_API_VERSION 5

/* Menus for SetActiveMenu: same values as the engine's UIMENU_*; it checks this. */
#define UILIB_MENU_NONE   0
#define UILIB_MENU_MAIN   1
#define UILIB_MENU_INGAME 2

/* Same values as the engine's errorParm_t (ERR_FATAL, ERR_DROP). */
#define UILIB_ERR_FATAL 0
#define UILIB_ERR_DROP  1

/* SetKeyCatcher's modes */
#define UILIB_CATCH_NONE 0
#define UILIB_CATCH_MENU 1 /* the menus take keyboard and mouse */
#define UILIB_CATCH_GAME 2 /* the UI takes them in the game (FAKK2's inventory), and the
                              game goes on: KeyEvent passes back the keys it does not use */

/* Flags for Cvar_Create: same values as the engine's CVAR_ARCHIVE etc. */
#define UILIB_CVAR_ARCHIVE  0x0001
#define UILIB_CVAR_LATCH    0x0020
#define UILIB_CVAR_USER_CREATED 0x0080 /* only set from a command or a config: the engine has not registered it */

struct fontheader_t;

typedef struct uiLight_s
{
	float origin[3];
	float intensity;
	float color[3];
} uiLight_t;

/* One model drawn by Model_Draw in its own scene, with no world: Alice's
   UIWidget3D path (ref: 10f3a281). The camera is at the origin looking down +x. */
typedef struct uiModelDraw_s
{
	float       x, y, width, height; /* the viewport, in screen pixels; may reach off screen */
	float       fovX, fovY;
	int         model;               /* Model_Register */
	const char *anim;                /* animation name; NULL or "" for the first one */
	int         frame;
	int         oldFrame;            /* lerped from: backlerp 1 draws oldFrame, 0 draws frame */
	float       backlerp;
	float       origin[3];
	float       angles[3];           /* pitch, yaw, roll in degrees */
	float       scale;
	int         time;                /* the scene's time, msec (shader animation) */
	const char *boneName;            /* a bone turned by boneAngles, or NULL (the mirror Alice's head) */
	float       boneAngles[3];
	const char *hiddenSurface;       /* a surface not drawn, or NULL (the mirror Alice's blink) */
	int         numLights;
	uiLight_t   lights[2];
	int         ambient;             /* 0..255 added to the model's ambient light: a scene with
	                                    no world has none */
} uiModelDraw_t;

typedef struct uiimport_s
{
	/* system */
	void        ( *Printf )( const char *fmt, ... );
	void        ( *DPrintf )( const char *fmt, ... );
	void        ( *Error )( int level, const char *fmt, ... );
	int         ( *Milliseconds )( void ); /* the clock Refresh and DrawHUD are given */

	/* cvars */
	void        ( *Cvar_Create )( const char *name, const char *defaultValue, int flags );
	void        ( *Cvar_GetString )( const char *name, char *buffer, int bufsize );
	float       ( *Cvar_GetValue )( const char *name );
	void        ( *Cvar_Set )( const char *name, const char *value );
	void        ( *Cvar_Reset )( const char *name ); /* back to its default */
	/* the value after the next restart (a latched change if one waits, else the
	   value); returns nonzero if a latched change waits; flags: UILIB_CVAR_* */
	int         ( *Cvar_GetPending )( const char *name, char *buffer, int bufsize, int *flags );

	/* commands: the arguments of the command being run by ConsoleCommand */
	int         ( *Cmd_Argc )( void );
	const char *( *Cmd_Argv )( int arg );
	const char *( *Cmd_Args )( void );
	void        ( *Cmd_Execute )( const char *text ); /* appended to the command buffer */

	/* files */
	int         ( *FS_ReadFile )( const char *qpath, void **buffer ); /* -1 if missing; buffer may be NULL to test */
	void        ( *FS_FreeFile )( void *buffer );
	void        ( *FS_WriteFile )( const char *qpath, const void *buffer, int size );
	char      **( *FS_ListFiles )( const char *path, const char *extension, int *numfiles );
	void        ( *FS_FreeFileList )( char **list );

	/* keys */
	const char *( *Key_KeynumToString )( int keynum );
	int         ( *Key_StringToKeynum )( const char *str );
	const char *( *Key_GetBinding )( int keynum ); /* NULL if unbound */
	void        ( *Key_SetBinding )( int keynum, const char *binding );
	int         ( *Key_IsDown )( int keynum );
	void        ( *SetKeyCatcher )( int mode ); /* the UI takes or releases keyboard and mouse: UILIB_CATCH_* */

	/* client state */
	int         ( *Client_IsActive )( void );  /* nonzero when connected and in the game */
	int         ( *Client_GetHealth )( void ); /* the player's STAT_HEALTH, 0 when not in the game */
	/* the playerState's ints from stats[0] on, as Alice reads them: past the
	   32 stats come activeItems[] and inventory_name_index[]; 0 when not in the game */
	int         ( *Client_GetPlayerStat )( int index );
	const char *( *Client_GetConfigString )( int index );  /* "" if unset or out of range */
	const void *( *Client_GetSharedData )( void );         /* the game's 60-byte Alice shared block, or NULL */
	/* the map being loaded, as given to the map command (spawn point included),
	   and the load's step (0..8); -1 and "" when no map is loading */
	int         ( *Client_GetLoadingInfo )( char *mapname, int size );

	/* video: r_mode's resolutions; 0 if mode is not one */
	int         ( *Vid_GetModeInfo )( int mode, int *width, int *height );
	/* 1 if the menus list that mode: at the display's refresh rate when it offers several */
	int         ( *Vid_ModeListed )( int mode );

	/* sound */
	int         ( *Snd_RegisterSound )( const char *name );
	void        ( *Snd_StartLocalSound )( int sfx );
	/* plays a sound by name: a global alias picks one of its sounds at each
	   play, any other name is the file */
	void        ( *Snd_PlayLocalSound )( const char *name );
	/* a urc's aliascache: adds a global alias */
	void        ( *Snd_AliasAdd )( const char *alias, const char *path, const char *parameters );

	/* renderer: shaders and 2D */
	int         ( *Rend_RegisterShaderNoMip )( const char *name );
	int         ( *Rend_RefreshShaderNoMip )( const char *name );
	int         ( *Rend_RefreshStaticShaderNoMip )( const char *name, const char *imageName ); /* puts imageName into the registered shader name */
	int         ( *Rend_GetShaderWidth )( int shader );
	int         ( *Rend_GetShaderHeight )( int shader );
	void        ( *Rend_SetColor )( const float *rgba ); /* NULL for white */
	void        ( *Rend_SetFull2DWindow )( void );
	void        ( *Rend_Set2DWindow )( int x, int y, int w, int h, float left, float right, float bottom, float top, float n, float f );
	void        ( *Rend_Scissor )( int x, int y, int width, int height );
	void        ( *Rend_DrawStretchPic )( float x, float y, float w, float h, float s1, float t1, float s2, float t2, int shader );
	void        ( *Rend_DrawTilePic )( float x, float y, float w, float h, int shader );
	void        ( *Rend_DrawTilePicOffset )( float x, float y, float w, float h, int shader, int offsetX, int offsetY );
	void        ( *Rend_DrawBox )( float x, float y, float w, float h );
	void        ( *Rend_AddBox )( float x, float y, float w, float h );
	void        ( *Rend_DrawLineLoop )( float ( *points )[2], int count, int stippleFactor, int stippleMask );

	/* renderer: fonts */
	/* renderer: models */
	int         ( *Model_Register )( const char *name );
	void        ( *Model_Bounds )( int model, float mins[3], float maxs[3] );
	void        ( *Model_Draw )( const uiModelDraw_t *draw );
	int         ( *Model_AnimFrames )( int model, const char *anim ); /* 0 if the model or animation is unknown */
	float       ( *Rend_Noise )( float x, float y, float z, float t );  /* the renderer's noise, -1..1 */

	struct fontheader_t *( *Rend_LoadFont )( const char *name );
	void        ( *Rend_DrawString )( struct fontheader_t *font, const char *text, float x, float y, float angle,
	                                  float xspacing, float yspacing, float widthScale, float heightScale, int maxlen ); /* maxlen -1: whole string */
	float       ( *Rend_GetFontHeight )( struct fontheader_t *font );                   /* pixels, unscaled */
	float       ( *Rend_GetFontStringWidth )( struct fontheader_t *font, const char *s ); /* pixels, unscaled */
} uiimport_t;

typedef struct uiexport_s
{
	void ( *Init )( gameType_t game, int vidWidth, int vidHeight );
	void ( *Shutdown )( void );

	/* drawing, once per frame */
	void ( *Refresh )( int realtime );               /* draws the menus while the UI has the key catcher */
	void ( *DrawHUD )( int realtime );               /* every frame in the game, after the cgame's 2D */
	void ( *WidgetPrint )( const char *widget, const char *text ); /* the game's text for a widget (subtitles) */
	void ( *DrawConnectScreen )( int overlay );      /* while connecting and loading: Alice's world map */
	int  ( *IsFullscreen )( void );                  /* nonzero if a menu covers the whole screen */

	/* menus and input */
	void ( *SetActiveMenu )( int menu );             /* UILIB_MENU_* */
	/* engine keycodes (ui/keycodes.h), while the UI has the catcher; 0 if the
	   UI did not use a key down: in the game the engine runs its binding */
	int  ( *KeyEvent )( int key, int down );
	/* a key down in the game without the UI's catcher, before its binding
	   runs (FAKK2's inventory opened from the keyboard); nonzero if used */
	int  ( *GameKeyEvent )( int key );
	void ( *CharEvent )( int ch );
	void ( *MouseEvent )( int dx, int dy );

	/* console commands: the engine adds every name in this NULL-terminated
	   list and runs ConsoleCommand when one is typed or executed */
	const char *const *consoleCommands;
	void ( *ConsoleCommand )( void );
} uiexport_t;

/* Returns NULL if apiVersion is not UILIB_API_VERSION. */
uiexport_t *UILib_GetAPI( int apiVersion, const uiimport_t *imports );

#ifdef __cplusplus
}
#endif

#endif /* UILIB_UI_PUBLIC_H */
