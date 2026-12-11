/*
 * cl_fakk_ui.c -- the client's UI dispatcher and the native uilib bridge
 *
 * Every place that used to call the Q3A `uivm` goes through the CL_UI_*
 * functions here. They pick one of two UIs when the UI starts:
 *
 *   - the native .urc UI (uilib, ../uilib/ui_public.h) when a Ritual game is
 *     running (sv_fgame or cl_fgame not 0) and cl_nativeui is 1;
 *   - otherwise the Q3A `uivm` loaded by cl_ui.c, unchanged.
 *
 * The choice is kept until the UI is shut down, so changing sv_fgame or
 * cl_nativeui takes effect at the next vid_restart.
 */
#include "client.h"
#include "../uilib/ui_public.h"

/* uilib mirrors these engine values instead of including engine headers */
typedef char cl_ui_menu_none_matches[( UILIB_MENU_NONE == UIMENU_NONE ) ? 1 : -1];
typedef char cl_ui_menu_main_matches[( UILIB_MENU_MAIN == UIMENU_MAIN ) ? 1 : -1];
typedef char cl_ui_menu_ingame_matches[( UILIB_MENU_INGAME == UIMENU_INGAME ) ? 1 : -1];
typedef char cl_ui_err_fatal_matches[( UILIB_ERR_FATAL == ERR_FATAL ) ? 1 : -1];
typedef char cl_ui_err_drop_matches[( UILIB_ERR_DROP == ERR_DROP ) ? 1 : -1];
typedef char cl_ui_cvar_archive_matches[( UILIB_CVAR_ARCHIVE == CVAR_ARCHIVE ) ? 1 : -1];
typedef char cl_ui_cvar_latch_matches[( UILIB_CVAR_LATCH == CVAR_LATCH ) ? 1 : -1];

static cvar_t     *cl_nativeui;
static uiexport_t *uie; /* non-NULL while the native UI is running */

/*
==============================================================================
uiimport_t wrappers, where the engine's signature differs
==============================================================================
*/

static void CL_NUI_Cvar_Create( const char *name, const char *defaultValue, int flags )
{
	Cvar_Get( name, defaultValue, flags );
}

static const char *CL_NUI_Cmd_Argv( int arg )
{
	return Cmd_Argv( arg );
}

static const char *CL_NUI_Cmd_Args( void )
{
	return Cmd_Args();
}

static void CL_NUI_Cmd_Execute( const char *text )
{
	Cbuf_ExecuteText( EXEC_APPEND, text );
}

static const char *CL_NUI_Key_KeynumToString( int keynum )
{
	return Key_KeynumToString( keynum );
}

static int CL_NUI_Key_StringToKeynum( const char *str )
{
	return Key_StringToKeynum( (char *)str );
}

static const char *CL_NUI_Key_GetBinding( int keynum )
{
	const char *binding;

	if( keynum < 0 || keynum >= MAX_KEYS )
	{
		return NULL;
	}
	binding = Key_GetBinding( keynum );
	return ( binding && binding[0] ) ? binding : NULL;
}

static int CL_NUI_Key_IsDown( int keynum )
{
	if( keynum < 0 || keynum >= MAX_KEYS )
	{
		return 0;
	}
	return Key_IsDown( keynum ) ? 1 : 0;
}

static void CL_NUI_SetKeyCatcher( int wantsInput )
{
	if( wantsInput )
	{
		cls.keyCatchers |= KEYCATCH_UI;
	}
	else
	{
		cls.keyCatchers &= ~KEYCATCH_UI;
	}
}

/* GLW_GetValidModes' deduplicated resolutions, indexed by r_mode (renderer/win_glimp_mode.c) */
extern int g_NumValidRes;
extern int g_ValidResolutions[1024][2];

static int CL_NUI_Vid_GetModeInfo( int mode, int *width, int *height )
{
	if( mode < 0 || mode >= g_NumValidRes )
	{
		return 0;
	}
	*width = g_ValidResolutions[mode][0];
	*height = g_ValidResolutions[mode][1];
	return 1;
}

static int CL_NUI_Cvar_GetPending( const char *name, char *buffer, int bufsize, int *flags )
{
	return Cvar_PendingValue( name, buffer, bufsize, flags );
}

static int CL_NUI_Client_IsActive( void )
{
	return cls.state == CA_ACTIVE;
}

/* stats[0] is STAT_HEALTH in both games (game/bg_public.h) */
static int CL_NUI_Client_GetHealth( void )
{
	if( cls.state != CA_ACTIVE )
	{
		return 0;
	}
	return cl.snap.ps.stats[0];
}

static int CL_NUI_Snd_RegisterSound( const char *name )
{
	return S_RegisterSound( name, qfalse );
}

static void CL_NUI_Snd_StartLocalSound( int sfx )
{
	S_StartLocalSound( sfx, CHAN_LOCAL_SOUND );
}

/*
==============================================================================
Native UI start and stop
==============================================================================
*/

static void CL_NUI_Command_f( void )
{
	if( uie )
	{
		uie->ConsoleCommand();
	}
}

static void CL_NUI_Init( void )
{
	uiimport_t  imp;
	int         game;
	int         i;

	Com_Memset( &imp, 0, sizeof( imp ));

	imp.Printf = Com_Printf;
	imp.DPrintf = Com_DPrintf;
	imp.Error = Com_Error;
	imp.Milliseconds = Sys_Milliseconds;

	imp.Cvar_Create = CL_NUI_Cvar_Create;
	imp.Cvar_GetString = Cvar_VariableStringBuffer;
	imp.Cvar_GetValue = Cvar_VariableValue;
	imp.Cvar_Set = Cvar_SetLatched; /* the settings menus' ui_setcvars restarts for latched cvars */

	imp.Cmd_Argc = Cmd_Argc;
	imp.Cmd_Argv = CL_NUI_Cmd_Argv;
	imp.Cmd_Args = CL_NUI_Cmd_Args;
	imp.Cmd_Execute = CL_NUI_Cmd_Execute;

	imp.FS_ReadFile = FS_ReadFile;
	imp.FS_FreeFile = FS_FreeFile;
	imp.FS_WriteFile = FS_WriteFile;
	imp.FS_ListFiles = FS_ListFiles;
	imp.FS_FreeFileList = FS_FreeFileList;

	imp.Key_KeynumToString = CL_NUI_Key_KeynumToString;
	imp.Key_StringToKeynum = CL_NUI_Key_StringToKeynum;
	imp.Key_GetBinding = CL_NUI_Key_GetBinding;
	imp.Key_SetBinding = Key_SetBinding;
	imp.Key_IsDown = CL_NUI_Key_IsDown;
	imp.SetKeyCatcher = CL_NUI_SetKeyCatcher;

	imp.Snd_RegisterSound = CL_NUI_Snd_RegisterSound;
	imp.Snd_StartLocalSound = CL_NUI_Snd_StartLocalSound;

	imp.Rend_RegisterShaderNoMip = re.RegisterShaderNoMip;
	imp.Rend_RefreshShaderNoMip = re.RefreshShaderNoMip;
	imp.Rend_RefreshStaticShaderNoMip = re.RefreshStaticShaderNoMip;
	imp.Rend_GetShaderWidth = re.GetShaderWidth;
	imp.Rend_GetShaderHeight = re.GetShaderHeight;
	imp.Rend_SetColor = re.SetColor;
	imp.Rend_SetFull2DWindow = re.SetFull2DWindow;
	imp.Rend_Set2DWindow = re.Set2DWindow;
	imp.Rend_Scissor = re.Scissor;
	imp.Rend_DrawStretchPic = re.DrawStretchPic;
	imp.Rend_DrawTilePic = re.DrawTilePic;
	imp.Rend_DrawTilePicOffset = re.DrawTilePicOffset;
	imp.Rend_DrawBox = re.DrawBox;
	imp.Rend_AddBox = re.AddBox;
	imp.Rend_DrawLineLoop = re.DrawLineLoop;

	imp.Client_IsActive = CL_NUI_Client_IsActive;
	imp.Client_GetHealth = CL_NUI_Client_GetHealth;
	imp.Vid_GetModeInfo = CL_NUI_Vid_GetModeInfo;
	imp.Cvar_Reset = Cvar_Reset;
	imp.Cvar_GetPending = CL_NUI_Cvar_GetPending;

	imp.Rend_LoadFont = re.LoadFont;
	imp.Rend_DrawString = re.DrawString;
	imp.Rend_GetFontHeight = re.GetFontHeight;
	imp.Rend_GetFontStringWidth = re.GetFontStringWidth;

	uie = UILib_GetAPI( UILIB_API_VERSION, &imp );
	if( !uie )
	{
		Com_Error( ERR_FATAL, "uilib is not version %d", UILIB_API_VERSION );
	}

	for( i = 0; uie->consoleCommands[i]; i++ )
	{
		Cmd_AddCommand( uie->consoleCommands[i], CL_NUI_Command_f );
	}

	game = ( Cvar_VariableIntegerValue( "sv_fgame" ) == 2 || Cvar_VariableIntegerValue( "cl_fgame" ) == 2 )
		   ? UILIB_GAME_ALICE : UILIB_GAME_FAKK2;
	uie->Init( game, cls.glconfig.vidWidth, cls.glconfig.vidHeight );
}

static void CL_NUI_Shutdown( void )
{
	int i;

	uie->Shutdown();
	for( i = 0; uie->consoleCommands[i]; i++ )
	{
		Cmd_RemoveCommand( uie->consoleCommands[i] );
	}
	uie = NULL;
}

/*
==============================================================================
Dispatcher
==============================================================================
*/

void CL_UI_Init( void )
{
	if( !cl_nativeui )
	{
		cl_nativeui = Cvar_Get( "cl_nativeui", "1", 0 );
	}

	if( CL_FCGame_Enabled() && cl_nativeui->integer )
	{
		CL_NUI_Init();
	}
	else
	{
		CL_InitUI();
	}
}

void CL_UI_Shutdown( void )
{
	if( uie )
	{
		CL_NUI_Shutdown();
	}
	CL_ShutdownUI(); /* clears KEYCATCH_UI and uiStarted; frees uivm if loaded */
}

qboolean CL_UI_Loaded( void )
{
	return ( uie || uivm ) ? qtrue : qfalse;
}

qboolean CL_UI_IsNative( void )
{
	return uie ? qtrue : qfalse;
}

qboolean CL_UI_IsFullscreen( void )
{
	if( uie )
	{
		return uie->IsFullscreen() ? qtrue : qfalse;
	}
	if( uivm )
	{
		return VM_Call( uivm, UI_IS_FULLSCREEN ) ? qtrue : qfalse;
	}
	return qfalse;
}

void CL_UI_SetActiveMenu( uiMenuCommand_t menu )
{
	if( uie )
	{
		/* the CD-key, team and postgame menus are Q3A-only */
		if( menu == UIMENU_NONE || menu == UIMENU_MAIN || menu == UIMENU_INGAME )
		{
			/* the save thumbnail: the frame on screen is the game's, before the
			   menu draws (savegame copies save/current.tga into the save) */
			if( menu == UIMENU_INGAME && cls.state == CA_ACTIVE && !( cls.keyCatchers & KEYCATCH_UI ) )
			{
				Cmd_ExecuteString( "screenshot save/current.tga 256 256" );
			}
			uie->SetActiveMenu( menu );
		}
		return;
	}
	if( uivm )
	{
		VM_Call( uivm, UI_SET_ACTIVE_MENU, menu );
	}
}

void CL_UI_Refresh( int realtime )
{
	if( uie )
	{
		uie->Refresh( realtime );
		return;
	}
	if( uivm )
	{
		VM_Call( uivm, UI_REFRESH, realtime );
	}
}

void CL_UI_DrawConnectScreen( qboolean overlay )
{
	if( uie )
	{
		uie->DrawConnectScreen( overlay );
		return;
	}
	if( uivm )
	{
		VM_Call( uivm, UI_DRAW_CONNECT_SCREEN, overlay );
	}
}

void CL_UI_KeyEvent( int key, qboolean down )
{
	if( uie )
	{
		uie->KeyEvent( key, down );
		return;
	}
	if( uivm )
	{
		VM_Call( uivm, UI_KEY_EVENT, key, down );
	}
}

void CL_UI_CharEvent( int ch )
{
	if( uie )
	{
		uie->CharEvent( ch );
		return;
	}
	if( uivm )
	{
		VM_Call( uivm, UI_KEY_EVENT, ch | K_CHAR_FLAG, qtrue );
	}
}

void CL_UI_MouseEvent( int dx, int dy )
{
	if( uie )
	{
		uie->MouseEvent( dx, dy );
		return;
	}
	if( uivm )
	{
		VM_Call( uivm, UI_MOUSE_EVENT, dx, dy );
	}
}
