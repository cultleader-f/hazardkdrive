/*
 * ui_public.h -- interface between the engine and the native .urc UI library
 *
 * uilib is the lean C++ re-implementation of Ritual's `uilib` that Alice and
 * FAKK2 embed in their executables. The engine (client/cl_fakk_ui.c) fills a
 * uiimport_t with its services and gets a uiexport_t back from UILib_GetAPI.
 *
 * This header is plain C and does not include any engine header, so uilib
 * stays engine-agnostic: handles are ints, booleans are ints, colors are
 * float[4], and fonts are the renderer's opaque `struct fontheader_t`.
 *
 * Not to be confused with ../ui/ui_public.h, the Q3A `uivm` interface that is
 * still used when sv_fgame is 0.
 */
#ifndef UILIB_UI_PUBLIC_H
#define UILIB_UI_PUBLIC_H

#ifdef __cplusplus
extern "C" {
#endif

#define UILIB_API_VERSION 1

/* Which game's .urc dialect and engine-side menus to use; same values as sv_fgame. */
typedef enum
{
	UILIB_GAME_FAKK2 = 1,
	UILIB_GAME_ALICE = 2
} uilibGame_t;

/* Menus for SetActiveMenu: same values as Q3A's UIMENU_*; the engine checks this. */
#define UILIB_MENU_NONE   0
#define UILIB_MENU_MAIN   1
#define UILIB_MENU_INGAME 2

/* Same values as the engine's errorParm_t (ERR_FATAL, ERR_DROP). */
#define UILIB_ERR_FATAL 0
#define UILIB_ERR_DROP  1

/* Flags for Cvar_Create: same values as the engine's CVAR_ARCHIVE etc. */
#define UILIB_CVAR_ARCHIVE  0x0001
#define UILIB_CVAR_LATCH    0x0020

struct fontheader_t;

typedef struct uiimport_s
{
	/* system */
	void        ( *Printf )( const char *fmt, ... );
	void        ( *DPrintf )( const char *fmt, ... );
	void        ( *Error )( int level, const char *fmt, ... );
	int         ( *Milliseconds )( void );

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
	void        ( *SetKeyCatcher )( int wantsInput ); /* the UI takes or releases keyboard and mouse */

	/* client state */
	int         ( *Client_IsActive )( void );  /* nonzero when connected and in the game */
	int         ( *Client_GetHealth )( void ); /* the player's STAT_HEALTH, 0 when not in the game */

	/* video: r_mode's resolutions; 0 if mode is not one */
	int         ( *Vid_GetModeInfo )( int mode, int *width, int *height );

	/* sound */
	int         ( *Snd_RegisterSound )( const char *name );
	void        ( *Snd_StartLocalSound )( int sfx );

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
	struct fontheader_t *( *Rend_LoadFont )( const char *name );
	void        ( *Rend_DrawString )( struct fontheader_t *font, const char *text, float x, float y, float angle,
	                                  float xspacing, float yspacing, float widthScale, float heightScale, int maxlen ); /* maxlen -1: whole string */
	float       ( *Rend_GetFontHeight )( struct fontheader_t *font );                   /* pixels, unscaled */
	float       ( *Rend_GetFontStringWidth )( struct fontheader_t *font, const char *s ); /* pixels, unscaled */
} uiimport_t;

typedef struct uiexport_s
{
	void ( *Init )( int game, int vidWidth, int vidHeight ); /* game: uilibGame_t */
	void ( *Shutdown )( void );

	/* drawing, once per frame */
	void ( *Refresh )( int realtime );               /* draws the menus while the UI has the key catcher */
	void ( *DrawConnectScreen )( int overlay );
	int  ( *IsFullscreen )( void );                  /* nonzero if a menu covers the whole screen */

	/* menus and input */
	void ( *SetActiveMenu )( int menu );             /* UILIB_MENU_* */
	void ( *KeyEvent )( int key, int down );         /* engine keycodes (ui/keycodes.h) */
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
