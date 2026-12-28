/*
 * cl_ui.c -- the client's UI dispatcher and the native uilib bridge
 *
 * The client reaches the UI only through the CL_UI_* functions here. They
 * run the native .urc UI (uilib, ../uilib/ui_public.h) of the game com_game
 * chose.
 */
#include <stddef.h>
#include "client.h"
#include "cg_public.h"
#include "../qcommon/tiki.h"
#include "../uilib/ui_public.h"

extern qboolean SV_FGame_Active( void );
extern void *SV_FGame_GetAliceSharedData( void );
extern const char *SV_FGame_GetConfigstringByIndex( int index );
extern qboolean SV_FGame_CopyRawPlayerStateForTime( int clientNum, int serverTime, fakk_playerState_t *out );

/* uilib mirrors these engine values instead of including engine headers */
typedef char cl_ui_menu_none_matches[( UILIB_MENU_NONE == UIMENU_NONE ) ? 1 : -1];
typedef char cl_ui_menu_main_matches[( UILIB_MENU_MAIN == UIMENU_MAIN ) ? 1 : -1];
typedef char cl_ui_menu_ingame_matches[( UILIB_MENU_INGAME == UIMENU_INGAME ) ? 1 : -1];
typedef char cl_ui_err_fatal_matches[( UILIB_ERR_FATAL == ERR_FATAL ) ? 1 : -1];
typedef char cl_ui_err_drop_matches[( UILIB_ERR_DROP == ERR_DROP ) ? 1 : -1];
typedef char cl_ui_cvar_archive_matches[( UILIB_CVAR_ARCHIVE == CVAR_ARCHIVE ) ? 1 : -1];
typedef char cl_ui_cvar_latch_matches[( UILIB_CVAR_LATCH == CVAR_LATCH ) ? 1 : -1];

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

/* UILIB_CATCH_GAME: FAKK2's inventory has keyboard and mouse, and the player
   still moves (CL_UI_GameGoesOn) */
static int s_nuiCatcher;

static void CL_NUI_SetKeyCatcher( int mode )
{
	s_nuiCatcher = mode;
	if( mode != UILIB_CATCH_NONE )
	{
		cls.keyCatchers |= KEYCATCH_UI;
	}
	else
	{
		cls.keyCatchers &= ~KEYCATCH_UI;
	}
}

/* r_mode's resolution: -1 is r_customwidth x r_customheight, 0 and up the
 * display's deduplicated resolutions (renderer/win_glimp_mode.c) */
extern int GLW_ModeResolution( int mode, int *width, int *height );

static int CL_NUI_Vid_GetModeInfo( int mode, int *width, int *height )
{
	return GLW_ModeResolution( mode, width, height );
}

/* the resolutions the menus list: those at the display's refresh rate (renderer/win_glimp_mode.c) */
extern int GLW_ModeListed( int mode );

static int CL_NUI_Vid_ModeListed( int mode )
{
	return GLW_ModeListed( mode );
}

/* the client's frame time, the clock uilib's Refresh and DrawHUD get. Not
   Sys_Milliseconds: that one runs ahead of it by the time spent starting up
   and loading, so a menu shown at uilib's start (main, after a vid_restart)
   began its fadein in the future, stood at full alpha until then, and
   dropped to black: a flash */
static int CL_NUI_Milliseconds( void )
{
	return cls.realtime;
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

/* the menus' sounds resolve through the global aliases at each play, so a
   numbered set (name1, name2, ...) picks one at random; each stops the one
   playing (ref: 5f0c2a7e) */
static void CL_NUI_Snd_PlayLocalSound( const char *name )
{
	const char *resolved;

	if( !name || !name[0] )
	{
		return;
	}
	resolved = TIKI_GlobalAlias_FindRandom( name );
	if( resolved && resolved[0] )
	{
		name = resolved;
	}
	S_StartMenuSound( S_RegisterSound( name, qfalse ));
}

/* a urc's aliascache adds a global alias and loads its sound (ref: 5f0c2a7e) */
static void CL_NUI_Snd_AliasAdd( const char *alias, const char *path, const char *parameters )
{
	if( !alias || !alias[0] || !path || !path[0] )
	{
		return;
	}
	TIKI_GlobalAlias_Add( alias, path, parameters );
	if( strstr( path, ".wav" ) || strstr( path, ".mp3" ))
	{
		S_RegisterSound( path, qfalse );
	}
}

/*
==============================================================================
Player state, configstrings and models for the HUD and the 3D widgets
==============================================================================
*/

/* the raw Alice playerState of the snapshot on screen, copied once a frame by
   CL_UI_DrawHUD: Alice's UI reads cl.snap.ps, which has the game's layout */
static fakk_playerState_t s_nuiPlayerState;
static int                 s_nuiPlayerStateTime = -1;

static const fakk_playerState_t *CL_NUI_PlayerState( void )
{
	if( cls.state != CA_ACTIVE || !SV_FGame_Active() )
	{
		return NULL;
	}
	if( s_nuiPlayerStateTime != cl.snap.serverTime )
	{
		if( !SV_FGame_CopyRawPlayerStateForTime( cl.snap.ps.clientNum, cl.snap.serverTime, &s_nuiPlayerState ) )
		{
			return NULL;
		}
		s_nuiPlayerStateTime = cl.snap.serverTime;
	}
	return &s_nuiPlayerState;
}

static int CL_NUI_Client_GetPlayerStat( int index )
{
	const fakk_playerState_t *ps = CL_NUI_PlayerState();
	const int count = (int)( ( sizeof( *ps ) - offsetof( fakk_playerState_t, stats ) ) / sizeof( int ) );

	if( !ps || index < 0 || index >= count )
	{
		return 0;
	}
	return ps->stats[index];
}

/*
   The level is in a cinematic: bit 0 of FAKK2's STAT_CINEMATIC (stats[14],
   level.cinematic), and in Alice bit 0 of stats[5], the bit that also hides
   its HUD (ref: 072daa0b)
*/
qboolean CL_FGame_InCinematic( void )
{
	const int stat = Com_TargetGame() == GAME_ALICE ? 5 : 14;

	return ( CL_NUI_Client_GetPlayerStat( stat ) & 1 ) ? qtrue : qfalse;
}

/*
   FAKK2's game view, over the 3D scene and under the cgame's 2D
   (ref: ee7b175f):
   - the script fades (fadein/fadeout): a box of ps.blend over the whole
     screen, added when STAT_ADDFADE is set, else blended;
   - the cinematics' letterbox: black bars of stats[16] / 32767 of the screen
     at the top and bottom.
*/
void CL_FGame_DrawViewBlends( void )
{
	const fakk_playerState_t *ps = CL_NUI_PlayerState();
	float w, h, frac;

	if( !ps )
	{
		return;
	}
	w = (float)cls.glconfig.vidWidth;
	h = (float)cls.glconfig.vidHeight;

	/*
	   Alice's fade (ref: eb5ef51e): ps.blend over the whole screen while its
	   alpha is not 0, drawn as stats[6] says: blended, added, or the drug or
	   ice fade shader tinted by it. Alice's engine has no letterbox.
	*/
	if( Com_TargetGame() == GAME_ALICE )
	{
		if( ps->blend[3] != 0.0f )
		{
			re.SetColor( ps->blend );
			switch( ps->stats[6] )
			{
			case 0:
				re.DrawBox( 0, 0, w, h );
				break;
			case 1:
				re.AddBox( 0, 0, w, h );
				break;
			case 2:
				re.DrawStretchPic( 0, 0, w, h, 0, 0, 1, 1, re.RegisterShaderNoMip( "textures/special/drugfade" ));
				break;
			case 3:
				re.DrawStretchPic( 0, 0, w, h, 0, 0, 1, 1, re.RegisterShaderNoMip( "textures/special/icefade" ));
				break;
			}
			re.SetColor( NULL );
		}
		return;
	}

	if( ps->blend[3] > 0.0f )
	{
		re.SetColor( ps->blend );
		if( ps->stats[15] )
		{
			re.AddBox( 0, 0, w, h );
		}
		else
		{
			re.DrawBox( 0, 0, w, h );
		}
		re.SetColor( NULL );
	}

	frac = ps->stats[16] * ( 1.0f / 32767.0f );
	if( frac > 0.0f )
	{
		static const float black[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
		if( frac > 0.5f )
		{
			frac = 0.5f;
		}
		re.SetColor( black );
		re.DrawBox( 0, 0, w, frac * h );
		re.DrawBox( 0, h - frac * h, w, frac * h );
		re.SetColor( NULL );
	}
}

static const char *CL_NUI_Client_GetConfigString( int index )
{
	const char *s;

	if( index < 0 )
	{
		return "";
	}
	if( index < MAX_CONFIGSTRINGS )
	{
		return cl.gameState.stringData + cl.gameState.stringOffsets[index];
	}
	s = SV_FGame_Active() ? SV_FGame_GetConfigstringByIndex( index ) : NULL;
	return s ? s : "";
}

/*
 * The loading screen's state. Alice keeps it in its UI (a flag, the map and
 * the step); the engine keeps it here, because uilib restarts with the
 * renderer during a load (ref: 7c71d0d5).
 */
static char cl_loadingMap[MAX_QPATH];
static int  cl_loadingStep = -1;
static int  cl_loadingDrawTime;

void CL_SetLoadingMap( const char *mapname )
{
	if( !mapname || !mapname[0] )
	{
		cl_loadingMap[0] = 0;
		cl_loadingStep = -1;
		return;
	}
	Q_strncpyz( cl_loadingMap, mapname, sizeof( cl_loadingMap ));
	cl_loadingStep = 0;
}

void CL_LoadingProgress( int step )
{
	int now;

	if( cl_loadingStep < 0 )
	{
		return;
	}
	cl_loadingStep = step;

	// a redraw at most every 16 ms, until the game is entered, as in Alice (ref: 92c97f8c)
	if( !uie || !cls.rendererStarted || cls.state >= CA_ACTIVE )
	{
		return;
	}
	now = Sys_Milliseconds();
	if( now - cl_loadingDrawTime <= 16 )
	{
		return;
	}
	cl_loadingDrawTime = now;
	SCR_UpdateScreen();
}

static int CL_NUI_Client_GetLoadingInfo( char *mapname, int size )
{
	if( cl_loadingStep < 0 )
	{
		if( size > 0 )
		{
			mapname[0] = 0;
		}
		return -1;
	}
	Q_strncpyz( mapname, cl_loadingMap, size );
	return cl_loadingStep;
}

static const void *CL_NUI_Client_GetSharedData( void )
{
	return SV_FGame_Active() ? SV_FGame_GetAliceSharedData() : NULL;
}

static int CL_NUI_Model_Register( const char *name )
{
	return re.RegisterModel( name );
}

static void CL_NUI_Model_Bounds( int model, float mins[3], float maxs[3] )
{
	VectorClear( mins );
	VectorClear( maxs );
	if( model )
	{
		re.ModelBounds( model, mins, maxs );
	}
}

static int CL_NUI_Model_Anim( int model, const char *anim, int *tikiOut )
{
	int tiki = ( model && re.TIKI_GetHandle ) ? re.TIKI_GetHandle( model ) : -1;
	int num = 0;

	if( tiki >= 0 && anim && anim[0] )
	{
		num = TIKI_Anim_NumForName( tiki, anim );
		if( num < 0 )
		{
			num = 0;
		}
	}
	if( tikiOut )
	{
		*tikiOut = tiki;
	}
	return num;
}

static int CL_NUI_Model_AnimFrames( int model, const char *anim )
{
	int tiki;
	int num = CL_NUI_Model_Anim( model, anim, &tiki );

	return tiki >= 0 ? TIKI_Anim_NumFrames( tiki, num ) : 0;
}

static float CL_NUI_Rend_Noise( float x, float y, float z, float t )
{
	return re.NoiseGet4f ? re.NoiseGet4f( x, y, z, t ) : 0.0f;
}

/* the FAKK2 SDK's EulerToQuat (q_math.c), as in Alice (ref: 1983cb06) */
static void CL_NUI_EulerToQuat( const vec3_t angles, float q[4] )
{
	vec3_t m[3];
	double trace, scale;
	int    i, j, k;
	static const int next[3] = { 1, 2, 0 };

	if( angles[0] == 0.0f && angles[1] == 0.0f && angles[2] == 0.0f )
	{
		q[0] = q[1] = q[2] = 0.0f;
		q[3] = 1.0f;
		return;
	}
	AnglesToAxis( angles, m );
	trace = m[0][0] + m[1][1] + m[2][2];
	if( trace > 0.0 )
	{
		scale = sqrt( trace + 1.0 );
		q[3] = (float)( scale * 0.5 );
		scale = 0.5 / scale;
		q[0] = (float)( ( m[2][1] - m[1][2] ) * scale );
		q[1] = (float)( ( m[0][2] - m[2][0] ) * scale );
		q[2] = (float)( ( m[1][0] - m[0][1] ) * scale );
		return;
	}
	i = 0;
	if( m[1][1] > m[0][0] )
	{
		i = 1;
	}
	if( m[2][2] > m[i][i] )
	{
		i = 2;
	}
	j = next[i];
	k = next[j];
	scale = sqrt( ( m[i][i] - ( m[j][j] + m[k][k] ) ) + 1.0 );
	q[i] = (float)( scale * 0.5 );
	scale = 0.5 / scale;
	q[3] = (float)( ( m[k][j] - m[j][k] ) * scale );
	q[j] = (float)( ( m[j][i] + m[i][j] ) * scale );
	q[k] = (float)( ( m[k][i] + m[i][k] ) * scale );
}

/* as Alice draws its UI models (ref: 10f3a281): a refEntity_t
   alone in a scene without a world */
static void CL_NUI_Model_Draw( const uiModelDraw_t *draw )
{
	refEntity_t ent;
	refdef_t    rd;
	int         tiki;
	int         anim;
	int         i;

	if( !draw || !draw->model )
	{
		return;
	}

	Com_Memset( &ent, 0, sizeof( ent ));
	ent.reType = RT_MODEL;
	ent.hModel = draw->model;
	AnglesToAxis( draw->angles, ent.axis );
	VectorCopy( draw->origin, ent.origin );
	anim = CL_NUI_Model_Anim( draw->model, draw->anim, &tiki );
	ent.animation = anim;
	ent.oldAnimation = anim;
	ent.oldframe = (unsigned short)( draw->backlerp != 0.0f ? draw->oldFrame : draw->frame );
	ent.frame = (unsigned short)draw->frame;
	ent.scale = draw->scale;
	ent.useAngles = 1;
	ent.crossblend_lerp = -1.0f; /* as Alice sets it */
	VectorCopy( draw->origin, ent.oldorigin );
	/* shaderTime stays 0, as Alice leaves it: the renderer subtracts it
	   from the scene's time, so the scene time would stop the shaders' scrolling */
	ent.uselegs = 1;
	ent.backlerp = draw->backlerp;
	if( draw->ambient > 0 )
	{
		int ambient = draw->ambient > 255 ? 255 : draw->ambient;
		ent.renderfx |= RF_LIGHTOFFSET; /* shaderRGBA adds to the ambient light */
		ent.shaderRGBA[0] = ent.shaderRGBA[1] = ent.shaderRGBA[2] = (byte)ambient;
		ent.shaderRGBA[3] = 255;
	}
	if( tiki >= 0 && draw->hiddenSurface )
	{
		int surface = TIKI_Surface_NameToNum( tiki, draw->hiddenSurface );
		if( surface >= 0 && surface < 32 )
		{
			ent.surfaces[surface] |= 1; /* not drawn */
		}
	}
	if( tiki >= 0 && draw->boneName )
	{
		/* the first bone controller: tag, angles, quaternion, weight */
		refEntityController_t *ctrl = &ent.controllers[0];
		ctrl->tag = TIKI_Tag_NumForName( tiki, draw->boneName );
		VectorCopy( draw->boneAngles, ctrl->angles );
		CL_NUI_EulerToQuat( draw->boneAngles, ctrl->quat );
		ctrl->weight = 1.0f;
	}

	Com_Memset( &rd, 0, sizeof( rd ));
	rd.x = (int)draw->x;
	rd.y = (int)draw->y;
	rd.width = (int)draw->width;
	rd.height = (int)draw->height;
	rd.fov_x = draw->fovX;
	rd.fov_y = draw->fovY;
	AxisClear( rd.viewaxis );
	rd.time = draw->time;
	rd.rdflags = RDF_NOWORLDMODEL;

	re.ClearScene();
	for( i = 0; i < draw->numLights && i < 2; i++ )
	{
		const uiLight_t *light = &draw->lights[i];
		re.AddLightToScene( light->origin, light->intensity, light->color[0], light->color[1], light->color[2], 0 );
	}
	re.AddRefEntityToScene( &ent );
	re.RenderScene( &rd );
	re.SetFull2DWindow(); /* the UI goes on drawing in 2D */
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
	int         i;

	Com_Memset( &imp, 0, sizeof( imp ));

	imp.Printf = Com_Printf;
	imp.DPrintf = Com_DPrintf;
	imp.Error = Com_Error;
	imp.Milliseconds = CL_NUI_Milliseconds;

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
	imp.Snd_PlayLocalSound = CL_NUI_Snd_PlayLocalSound;
	imp.Snd_AliasAdd = CL_NUI_Snd_AliasAdd;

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
	imp.Client_GetPlayerStat = CL_NUI_Client_GetPlayerStat;
	imp.Client_GetConfigString = CL_NUI_Client_GetConfigString;
	imp.Client_GetSharedData = CL_NUI_Client_GetSharedData;
	imp.Client_GetLoadingInfo = CL_NUI_Client_GetLoadingInfo;
	imp.Model_Register = CL_NUI_Model_Register;
	imp.Model_Bounds = CL_NUI_Model_Bounds;
	imp.Model_Draw = CL_NUI_Model_Draw;
	imp.Model_AnimFrames = CL_NUI_Model_AnimFrames;
	imp.Rend_Noise = CL_NUI_Rend_Noise;
	imp.Vid_GetModeInfo = CL_NUI_Vid_GetModeInfo;
	imp.Vid_ModeListed = CL_NUI_Vid_ModeListed;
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

	uie->Init( Com_TargetGame(), cls.glconfig.vidWidth, cls.glconfig.vidHeight );

	/* the game's commands, listed by Init */
	for( i = 0; uie->consoleCommands[i]; i++ )
	{
		Cmd_AddCommand( uie->consoleCommands[i], CL_NUI_Command_f );
	}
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
	s_nuiCatcher = UILIB_CATCH_NONE;
}

/*
==============================================================================
Dispatcher
==============================================================================
*/

void CL_UI_Init( void )
{
	CL_NUI_Init();
}

void CL_UI_Shutdown( void )
{
	cls.keyCatchers &= ~KEYCATCH_UI;
	cls.uiStarted = qfalse;
	if( uie )
	{
		CL_NUI_Shutdown();
	}
}

/* Hunk_Clear: the UI starts again at the next CL_StartHunkUsers. uilib keeps
   nothing on the hunk, so it stays loaded. */
void CL_UI_HunkCleared( void )
{
	cls.keyCatchers &= ~KEYCATCH_UI;
	cls.uiStarted = qfalse;
}

qboolean CL_UI_Loaded( void )
{
	return uie ? qtrue : qfalse;
}

qboolean CL_UI_IsNative( void )
{
	return uie ? qtrue : qfalse;
}

/*
   The game's centerprintf and locationprintf reach the client as "cp <text>"
   and "lp <x> <y> <text>" server commands. fakk2 sends them as their own
   messages (svc_centerprint, svc_locprint) and its game view draws them; the
   cgame knows neither, so uilib's centerprint/locationprint draw them here
   (ref: 3e9b07c1). Called with the server command tokenized; qtrue if it
   was one of them. The text is only ever an argument.
*/
qboolean CL_UI_ServerPrint( void )
{
	const char *cmd = Cmd_Argv( 0 );
	char        text[MAX_STRING_CHARS];
	char       *quote;
	int         x, y;

	if( !uie )
	{
		return qfalse;
	}
	if( !strcmp( cmd, "cp" ) && Cmd_Argc() >= 2 )
	{
		Q_strncpyz( text, Cmd_Argv( 1 ), sizeof( text ));
		x = y = 0;
	}
	else if( !strcmp( cmd, "lp" ) && Cmd_Argc() >= 4 )
	{
		x = atoi( Cmd_Argv( 1 ));
		y = atoi( Cmd_Argv( 2 ));
		Q_strncpyz( text, Cmd_Argv( 3 ), sizeof( text ));
	}
	else
	{
		return qfalse;
	}

	while(( quote = strchr( text, '"' )) != NULL )
	{
		*quote = '\'';
	}
	if( cmd[0] == 'c' )
	{
		Cmd_TokenizeString( va( "centerprint \"%s\"", text ));
	}
	else
	{
		Cmd_TokenizeString( va( "locationprint %d %d \"%s\"", x, y, text ));
	}
	uie->ConsoleCommand();
	return qtrue;
}

qboolean CL_UI_IsFullscreen( void )
{
	if( uie )
	{
		return uie->IsFullscreen() ? qtrue : qfalse;
	}
	return qfalse;
}

static int s_framesSinceMenuClosed = 0;

/*
   The main menu's music, while no game is running: both games play their
   "intro" soundtrack from startup and again after a vid_restart. Asking for
   the soundtrack that is already playing changes nothing. (ref: d84e2f16)
*/
void CL_StartMenuMusic( void )
{
	if( cls.state != CA_DISCONNECTED || !cl_menuMusic->integer )
	{
		return;
	}
	S_Music_NewSoundtrack( Com_TargetGame() == GAME_ALICE ? "sound/music/intro.mus" : "music/intro.mus" );
	S_Music_UpdateMood( 1, 1 ); // normal
}

void CL_UI_SetActiveMenu( uiMenuCommand_t menu )
{
	if( uie )
	{
		/* the CD-key menu is Q3A's */
		if( menu == UIMENU_NONE || menu == UIMENU_MAIN || menu == UIMENU_INGAME )
		{
			/* the save thumbnail: the frame on screen is the game's, before the
			   menu draws (savegame copies save/current.tga into the save) */
			if( menu == UIMENU_INGAME && cls.state == CA_ACTIVE && !( cls.keyCatchers & KEYCATCH_UI ) )
			{
				Cmd_ExecuteString( "screenshot save/current.tga 256 256" );
			}
			if( menu != UIMENU_NONE )
			{
				s_framesSinceMenuClosed = 0;
			}
			uie->SetActiveMenu( menu );
			if( menu == UIMENU_MAIN )
			{
				CL_StartMenuMusic();
			}
		}
	}
}

void CL_UI_Refresh( int realtime )
{
	s_framesSinceMenuClosed = 0;
	if( uie )
	{
		uie->Refresh( realtime );
	}
}

/* the game's WidgetPrintf (Alice game import 106): to a named UI widget, or
   the console when uilib is not running */
void CL_UI_WidgetPrint( const char *widget, const char *text )
{
	if( uie && uie->WidgetPrint )
	{
		uie->WidgetPrint( widget, text );
		return;
	}
	Com_Printf( "%s", text );
}

/* the native UI's in-game HUD (Alice's AliceHud) */
void CL_UI_DrawHUD( int realtime )
{
	if( !CL_UI_MenuOpen() && !( cls.keyCatchers & ( KEYCATCH_UI | KEYCATCH_CONSOLE ) ) )
	{
		if( s_framesSinceMenuClosed < 10 ) s_framesSinceMenuClosed++;
	}
	else
	{
		s_framesSinceMenuClosed = 0;
	}
	if( uie )
	{
		uie->DrawHUD( realtime );
		re.SetFull2DWindow();
	}
}

void CL_UI_DrawConnectScreen( qboolean overlay )
{
	if( uie )
	{
		uie->DrawConnectScreen( overlay );
	}
}

/* qfalse if the UI did not use the key: FAKK2's inventory passes back the
   keys it does not move through, and their bindings run */
qboolean CL_UI_KeyEvent( int key, qboolean down )
{
	if( uie )
	{
		return uie->KeyEvent( key, down ) ? qtrue : qfalse;
	}
	return qtrue;
}

/* a key down in the game, before its binding runs: qtrue if the UI used it
   (FAKK2's inventory opened from the keyboard) */
qboolean CL_UI_GameKeyEvent( int key )
{
	if( uie && cls.state == CA_ACTIVE )
	{
		return uie->GameKeyEvent( key ) ? qtrue : qfalse;
	}
	return qfalse;
}

/* a menu has the keys and the mouse (not FAKK2's inventory) */
qboolean CL_UI_MenuOpen( void )
{
	return ( uie && s_nuiCatcher == UILIB_CATCH_MENU ) ? qtrue : qfalse;
}

void CL_UpdateSaveThumbnail( void )
{
	if( cls.state == CA_ACTIVE &&
	    !( cls.keyCatchers & ( KEYCATCH_UI | KEYCATCH_CONSOLE ) ) &&
	    !CL_UI_MenuOpen() &&
	    s_framesSinceMenuClosed >= 2 )
	{
		Cmd_ExecuteString( "screenshot save/current.tga 256 256" );
	}
}

/* the UI has the keys but the player still moves: not talking */
qboolean CL_UI_GameGoesOn( void )
{
	return ( uie && s_nuiCatcher == UILIB_CATCH_GAME ) ? qtrue : qfalse;
}

void CL_UI_CharEvent( int ch )
{
	if( uie )
	{
		uie->CharEvent( ch );
	}
}

void CL_UI_MouseEvent( int dx, int dy )
{
	if( uie )
	{
		uie->MouseEvent( dx, dy );
	}
}
