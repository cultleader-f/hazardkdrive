/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

/*
 * cl_cgame_fakk.c -- Native GetCGameAPI (FAKK2 / Alice) client bridge.
 * Coexists with Q3A's VM_Create("cgame") path; enabled when `sv_fgame 1` or `cl_fgame 1`.
 */

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

#include <stdarg.h>
#include "client.h"
#include "cl_cgame_fakk_public.h"

/* Existing helpers in cl_cgame.c */
extern void CL_GetGameState( gameState_t *gs );
extern void CL_GetGlconfig( glconfig_t *glconfig );
extern qboolean CL_GetUserCmd( int cmdNumber, usercmd_t *ucmd );
extern int CL_GetCurrentCmdNumber( void );
extern qboolean CL_GetParseEntityState( int parseEntityNumber, entityState_t *state );
extern void CL_GetCurrentSnapshotNumber( int *snapshotNumber, int *serverTime );
extern qboolean CL_GetSnapshot( int snapshotNumber, snapshot_t *snapshot );
extern void CL_AddCgameCommand( const char *cmdName );
extern qboolean CL_GetServerCommand( int serverCommandNumber );
extern void CL_CM_LoadMap( const char *mapname );

cvar_t *cl_fgame = NULL;

static fcgame_import_t s_fcgi;
static fcgame_export_t *s_fcge = NULL;

#ifdef _WIN32
static HMODULE s_fcgameDll = NULL;
#else
static void *s_fcgameDll = NULL;
#endif

/* -------------------------------------------------------------------------
 * General / FS / CM callbacks
 * ------------------------------------------------------------------------- */

static void FCG_Printf( const char *fmt, ... )
{
	va_list argptr;
	char msg[4096];

	va_start( argptr, fmt );
	Q_vsnprintf( msg, sizeof( msg ), fmt, argptr );
	va_end( argptr );
	Com_Printf( "%s", msg );
}

static void FCG_DPrintf( const char *fmt, ... )
{
	va_list argptr;
	char msg[4096];

	va_start( argptr, fmt );
	Q_vsnprintf( msg, sizeof( msg ), fmt, argptr );
	va_end( argptr );
	Com_DPrintf( "%s", msg );
}

static void FCG_Error( int errorLevel, const char *fmt, ... )
{
	va_list argptr;
	char msg[4096];

	va_start( argptr, fmt );
	Q_vsnprintf( msg, sizeof( msg ), fmt, argptr );
	va_end( argptr );
	Com_Error( errorLevel, "%s", msg );
}

static void *FCG_Malloc( int size ) { return Z_Malloc( size ); }
static void FCG_Free( void *block ) { Z_Free( block ); }

static cvar_t *FCG_Cvar_Get( const char *var_name, const char *value, int flags )
{
	return Cvar_Get( var_name, value ? value : "", flags );
}

static int FCG_Argc( void ) { return Cmd_Argc(); }
static char *FCG_Argv( int n ) { return Cmd_Argv( n ); }
static char *FCG_Args( void ) { return Cmd_Args(); }

static int FCG_FS_ReadFile( const char *name, void **buf, qboolean quiet )
{
	(void)quiet;
	return FS_ReadFile( name, buf );
}

static void FCG_SendConsoleCommand( const char *text )
{
	Cbuf_ExecuteText( EXEC_APPEND, text );
}

static void FCG_UpdateLoadingScreen( void )
{
	SCR_UpdateScreen();
}

static int FCG_CM_TransformedPointContents( const vec3_t p, int headnode, vec3_t origin, vec3_t angles )
{
	(void)origin;
	(void)angles;
	return CM_PointContents( p, headnode );
}

static void FCG_CM_BoxTrace( trace_t *results, const vec3_t start, const vec3_t end, const vec3_t mins,
                             const vec3_t maxs, int headnode, int brushmask, qboolean cylinder )
{
	CM_BoxTrace( results, start, end, (float *)( mins ? mins : vec3_origin ),
	             (float *)( maxs ? maxs : vec3_origin ), headnode, brushmask, cylinder );
}

static void FCG_CM_TransformedBoxTrace( trace_t *results, const vec3_t start, const vec3_t end, const vec3_t mins,
                                        const vec3_t maxs, int headnode, int brushmask, const vec3_t origin,
                                        const vec3_t angles, qboolean cylinder )
{
	CM_TransformedBoxTrace( results, start, end, (float *)( mins ? mins : vec3_origin ),
	                        (float *)( maxs ? maxs : vec3_origin ), headnode, brushmask,
	                        origin ? origin : vec3_origin, angles ? angles : vec3_origin, cylinder );
}

static clipHandle_t FCG_CM_TempBoxModel( const vec3_t mins, const vec3_t maxs, int contents )
{
	(void)contents;
	return CM_TempBoxModel( mins, maxs, qfalse );
}

static int FCG_CM_MarkFragments( int numPoints, const vec3_t *points, const vec3_t projection, int maxPoints,
                                 vec3_t pointBuffer, int maxFragments, markFragment_t *fragmentBuffer )
{
	return re.MarkFragments( numPoints, points, projection, maxPoints, pointBuffer, maxFragments, fragmentBuffer );
}

/* -------------------------------------------------------------------------
 * Sound / Music / Lip / Camera callbacks
 * ------------------------------------------------------------------------- */

static void FCG_S_StartSound( vec3_t origin, int entnum, int entchannel, sfxHandle_t sfx, float volume, float min_dist )
{
	(void)volume;
	(void)min_dist;
	S_StartSound( origin, entnum, entchannel, sfx );
}

static void FCG_S_StartLocalSound( const char *sound_name )
{
	if ( sound_name && sound_name[0] )
	{
		sfxHandle_t sfx = S_RegisterSound( sound_name, qfalse );
		S_StartLocalSound( sfx, CHAN_LOCAL_SOUND );
	}
}

static void FCG_S_StopSound( int entnum, int channel )
{
	(void)channel;
	S_StopLoopingSound( entnum );
}

static void FCG_S_ClearLoopingSounds( void )
{
	S_ClearLoopingSounds( qfalse );
}

static void FCG_S_AddLoopingSound( const vec3_t origin, const vec3_t velocity, sfxHandle_t sfx, float volume, float min_dist )
{
	(void)volume;
	(void)min_dist;
	S_AddLoopingSound( ENTITYNUM_NONE, origin, velocity, sfx );
}

static void FCG_S_Respatialize( int entityNum, vec3_t origin, vec3_t axis[3] )
{
	S_Respatialize( entityNum, origin, axis, qfalse );
}

static sfxHandle_t FCG_S_RegisterSound( const char *sample )
{
	return S_RegisterSound( sample, qfalse );
}

static void FCG_S_EndRegistration( void ) {}

static void FCG_S_UpdateEntity( int entityNum, const vec3_t origin, const vec3_t velocity, qboolean use_listener )
{
	(void)velocity;
	(void)use_listener;
	S_UpdateEntityPosition( entityNum, origin );
}

static void FCG_S_SetReverb( int reverb_type, float reverb_level ) { (void)reverb_type; (void)reverb_level; }
static void FCG_S_SetGlobalAmbientVolumeLevel( float volume ) { (void)volume; }

static void FCG_MUSIC_NewSoundtrack( const char *name ) { (void)name; }
static void FCG_MUSIC_UpdateMood( int current_mood, int fallback_mood ) { (void)current_mood; (void)fallback_mood; }
static void FCG_MUSIC_UpdateVolume( float volume, float fade_time ) { (void)volume; (void)fade_time; }

static float FCG_GetLipLength( const char *name ) { (void)name; return 0.0f; }
static byte *FCG_GetLipAmplitudes( const char *name, int *num )
{
	(void)name;
	if ( num ) *num = 0;
	return NULL;
}

static float *FCG_GetCameraOffset( qboolean *lookactive, qboolean *resetview )
{
	static vec3_t zero = { 0.0f, 0.0f, 0.0f };
	if ( lookactive ) *lookactive = qfalse;
	if ( resetview ) *resetview = qfalse;
	return zero;
}

/* -------------------------------------------------------------------------
 * Renderer callbacks (wired directly to Alice's refexport_t)
 * ------------------------------------------------------------------------- */

static void FCG_R_BeginRegistration( void )
{
	glconfig_t unused;
	re.BeginRegistration( &unused );
}

static void FCG_R_AddRefEntityToScene( refEntity_t *ent )
{
	re.AddRefEntityToScene( ent );
}

static void FCG_R_AddRefSpriteToScene( refEntity_t *ent )
{
	re.AddRefSpriteToScene( ent );
}

static void FCG_R_AddLightToScene( vec3_t origin, float intensity, float r, float g, float b, int type )
{
	(void)type;
	re.AddLightToScene( origin, intensity, r, g, b );
}

static void FCG_R_ModelBounds( clipHandle_t model, vec3_t mins, vec3_t maxs )
{
	re.ModelBounds( (qhandle_t)model, mins, maxs );
}

static float FCG_R_ModelRadius( clipHandle_t model )
{
	return re.ModelRadius( (qhandle_t)model );
}

/* -------------------------------------------------------------------------
 * Snapshot / EntityState translation helpers
 * ------------------------------------------------------------------------- */

static void FCG_ConvertEntityState( const entityState_t *src, fgame_entityState_t *dst )
{
	Com_Memset( dst, 0, sizeof( *dst ) );
	dst->number = src->number;
	dst->eType = src->eType;
	dst->eFlags = src->eFlags;
	dst->pos = src->pos;
	dst->apos = src->apos;
	VectorCopy( src->origin, dst->netorigin );
	VectorCopy( src->origin, dst->origin );
	VectorCopy( src->origin2, dst->origin2 );
	VectorCopy( src->angles, dst->netangles );
	VectorCopy( src->angles, dst->angles );
	dst->constantLight = src->constantLight;
	dst->loopSound = src->loopSound;
	dst->loopSoundVolume = 1.0f;
	dst->modelindex = src->modelindex;
	dst->frame = src->frame;
	dst->clientNum = src->clientNum;
	dst->groundEntityNum = src->groundEntityNum;
	dst->solid = src->solid;
	dst->scale = 1.0f;
	dst->alpha = 1.0f;
}

static void FCG_GetGameState( fcgame_gameState_t *gs )
{
	gameState_t q3gs;
	int i;

	if ( !gs )
	{
		return;
	}
	CL_GetGameState( &q3gs );
	Com_Memset( gs, 0, sizeof( *gs ) );
	for ( i = 0; i < MAX_CONFIGSTRINGS && i < FCGAME_MAX_CONFIGSTRINGS; i++ )
	{
		gs->stringOffsets[i] = q3gs.stringOffsets[i];
	}
	Com_Memcpy( gs->stringData, q3gs.stringData, sizeof( q3gs.stringData ) );
	gs->dataCount = q3gs.dataCount;
}

static int FCG_GetSnapshot( int snapshotNumber, fcgame_snapshot_t *snapshot )
{
	snapshot_t q3snap;
	int i;

	if ( !snapshot )
	{
		return 0;
	}
	Com_Memset( snapshot, 0, sizeof( *snapshot ) );
	if ( !CL_GetSnapshot( snapshotNumber, &q3snap ) )
	{
		return 0;
	}

	snapshot->snapFlags = q3snap.snapFlags;
	snapshot->ping = q3snap.ping;
	snapshot->serverTime = q3snap.serverTime;
	Com_Memcpy( snapshot->areamask, q3snap.areamask, sizeof( snapshot->areamask ) );

	snapshot->ps.commandTime = q3snap.ps.commandTime;
	snapshot->ps.pm_type = q3snap.ps.pm_type;
	snapshot->ps.bobCycle = q3snap.ps.bobCycle;
	snapshot->ps.pm_flags = q3snap.ps.pm_flags;
	snapshot->ps.pm_time = q3snap.ps.pm_time;
	VectorCopy( q3snap.ps.origin, snapshot->ps.origin );
	VectorCopy( q3snap.ps.velocity, snapshot->ps.velocity );
	snapshot->ps.gravity = q3snap.ps.gravity;
	snapshot->ps.speed = q3snap.ps.speed;
	VectorCopy( q3snap.ps.delta_angles, snapshot->ps.delta_angles );
	snapshot->ps.groundEntityNum = q3snap.ps.groundEntityNum;
	snapshot->ps.clientNum = q3snap.ps.clientNum;
	VectorCopy( q3snap.ps.viewangles, snapshot->ps.viewangles );
	snapshot->ps.viewheight = q3snap.ps.viewheight;
	snapshot->ps.fov = 90.0f;
	snapshot->ps.ping = q3snap.ps.ping;
	for ( i = 0; i < MAX_STATS && i < FGAME_MAX_STATS; i++ )
	{
		snapshot->ps.stats[i] = q3snap.ps.stats[i];
	}

	snapshot->numEntities = q3snap.numEntities;
	if ( snapshot->numEntities > FCGAME_MAX_SNAP_ENTITIES )
	{
		snapshot->numEntities = FCGAME_MAX_SNAP_ENTITIES;
	}
	for ( i = 0; i < snapshot->numEntities; i++ )
	{
		FCG_ConvertEntityState( &q3snap.entities[i], &snapshot->entities[i] );
	}

	snapshot->numServerCommands = q3snap.numServerCommands;
	snapshot->serverCommandSequence = q3snap.serverCommandSequence;
	return 1;
}

static qboolean FCG_GetParseEntityState( int parseEntityNumber, fgame_entityState_t *state )
{
	entityState_t q3state;

	if ( !state || !CL_GetParseEntityState( parseEntityNumber, &q3state ) )
	{
		return qfalse;
	}
	FCG_ConvertEntityState( &q3state, state );
	return qtrue;
}

/* -------------------------------------------------------------------------
 * Alias & TIKI stubs (logged / safe defaults for Step 2 bring-up)
 * ------------------------------------------------------------------------- */

static qboolean FCG_Alias_Add( const char *al, const char *n, const char *p )
{
	(void)al; (void)n; (void)p; return qfalse;
}
static const char *FCG_Alias_FindRandom( const char *al ) { (void)al; return NULL; }
static void FCG_Alias_Dump( void ) {}
static void FCG_Alias_Clear( void ) {}

static int FCG_TIKI_GetHandle( qhandle_t handle )
{
	return re.TIKI_GetHandle ? re.TIKI_GetHandle( handle ) : -1;
}
static int FCG_NumAnims( int t ) { (void)t; return 0; }
static int FCG_NumSkins( int t ) { (void)t; return 0; }
static int FCG_NumSurfaces( int t ) { (void)t; return 0; }
static int FCG_NumTags( int t ) { (void)t; return 0; }
static qboolean FCG_InitCommands( int t, fgame_tiki_cmd_t *c )
{
	(void)t;
	if ( c ) c->num_cmds = 0;
	return qfalse;
}
static void FCG_CalculateBounds( int t, float s, vec3_t mins, vec3_t maxs )
{
	(void)t; (void)s;
	VectorClear( mins ); VectorClear( maxs );
}
static void FCG_FlushAll( void )
{
	if ( re.TIKI_FlushAll ) re.TIKI_FlushAll();
}
static const char *FCG_TIKI_NameForNum( int t ) { (void)t; return ""; }

static const char *FCG_Anim_NameForNum( int t, int a ) { (void)t; (void)a; return ""; }
static int FCG_Anim_NumForName( int t, const char *n ) { (void)t; (void)n; return -1; }
static int FCG_Anim_Random( int t, const char *n ) { (void)t; (void)n; return -1; }
static int FCG_Anim_NumFrames( int t, int a ) { (void)t; (void)a; return 0; }
static float FCG_Anim_Time( int t, int a ) { (void)t; (void)a; return 0.0f; }
static void FCG_Anim_Delta( int t, int a, vec3_t d ) { (void)t; (void)a; VectorClear( d ); }
static int FCG_Anim_Flags( int t, int a ) { (void)t; (void)a; return 0; }
static int FCG_Anim_CrossblendTime( int t, int a ) { (void)t; (void)a; return 0; }
static qboolean FCG_Anim_HasCommands( int t, int a ) { (void)t; (void)a; return qfalse; }

static qboolean FCG_Frame_Commands( int t, int a, int f, fgame_tiki_cmd_t *c )
{
	(void)t; (void)a; (void)f;
	if ( c ) c->num_cmds = 0;
	return qfalse;
}
static void FCG_Frame_Delta( int t, int a, int f, vec3_t d ) { (void)t; (void)a; (void)f; VectorClear( d ); }
static float FCG_Frame_Time( int t, int a, int f ) { (void)t; (void)a; (void)f; return 0.0f; }
static void FCG_Frame_Bounds( int t, int a, int f, float s, vec3_t mins, vec3_t maxs )
{
	(void)t; (void)a; (void)f; (void)s;
	VectorClear( mins ); VectorClear( maxs );
}
static float FCG_Frame_Radius( int t, int a, int f ) { (void)t; (void)a; (void)f; return 0.0f; }

static int FCG_Surface_NameToNum( int t, const char *n ) { (void)t; (void)n; return -1; }
static const char *FCG_Surface_NumToName( int t, int n ) { (void)t; (void)n; return ""; }
static int FCG_Surface_Flags( int t, int n ) { (void)t; (void)n; return 0; }
static int FCG_Surface_NumSkins( int t, int n ) { (void)t; (void)n; return 0; }

static int FCG_Tag_NumForName( int t, const char *n ) { (void)t; (void)n; return -1; }
static const char *FCG_Tag_NameForNum( int t, int n ) { (void)t; (void)n; return ""; }
static orientation_t FCG_Tag_Orientation( int t, int a, int f, int n, float s, int *bt, vec4_t *bq )
{
	orientation_t o;
	(void)t; (void)a; (void)f; (void)n; (void)s; (void)bt; (void)bq;
	Com_Memset( &o, 0, sizeof( o ) );
	AxisClear( o.axis );
	return o;
}
static orientation_t FCG_Tag_OrientationEx( int t, int a, int f, int n, float s, int *bt, vec4_t *bq,
                                            int ca, int cf, float cl, qboolean ul, qboolean ut,
                                            int ta, int tf, int tca, int tcf, float tcl )
{
	(void)ca; (void)cf; (void)cl; (void)ul; (void)ut; (void)ta; (void)tf; (void)tca; (void)tcf; (void)tcl;
	return FCG_Tag_Orientation( t, a, f, n, s, bt, bq );
}
static orientation_t FCG_Tag_NamedOrientation( int t, int a, int f, float s, const char *tn, int *bt, vec4_t *bq )
{
	(void)tn;
	return FCG_Tag_Orientation( t, a, f, 0, s, bt, bq );
}
static orientation_t FCG_Tag_LerpedOrientation( int t, refEntity_t *m, int n )
{
	(void)m;
	return FCG_Tag_Orientation( t, 0, 0, n, 1.0f, NULL, NULL );
}

static qboolean FCG_TIKI_Alias_Add( int t, const char *al, const char *n, const char *p )
{
	(void)t; (void)al; (void)n; (void)p; return qfalse;
}
static const char *FCG_TIKI_Alias_FindRandom( int t, const char *al ) { (void)t; (void)al; return NULL; }
static void FCG_TIKI_Alias_Dump( int t ) { (void)t; }
static void FCG_TIKI_Alias_Clear( int t ) { (void)t; }
static const char *FCG_TIKI_Alias_FindDialog( int t, const char *al, int r, int e )
{
	(void)t; (void)al; (void)r; (void)e; return NULL;
}

static void CL_FCGame_InitImports( void )
{
	Com_Memset( &s_fcgi, 0, sizeof( s_fcgi ) );
	s_fcgi.apiversion = FCGAME_IMPORT_API_VERSION;

	s_fcgi.Printf = FCG_Printf;
	s_fcgi.DPrintf = FCG_DPrintf;
	s_fcgi.DebugPrintf = FCG_DPrintf;
	s_fcgi.Malloc = FCG_Malloc;
	s_fcgi.Free = FCG_Free;
	s_fcgi.Error = FCG_Error;
	s_fcgi.Milliseconds = Sys_Milliseconds;
	s_fcgi.Cvar_Get = FCG_Cvar_Get;
	s_fcgi.Cvar_Set = Cvar_Set;
	s_fcgi.Argc = FCG_Argc;
	s_fcgi.Argv = FCG_Argv;
	s_fcgi.Args = FCG_Args;
	s_fcgi.AddCommand = CL_AddCgameCommand;
	s_fcgi.FS_ReadFile = FCG_FS_ReadFile;
	s_fcgi.FS_FreeFile = FS_FreeFile;
	s_fcgi.FS_WriteFile = FS_WriteFile;
	s_fcgi.FS_WriteTextFile = FS_WriteFile;
	s_fcgi.SendConsoleCommand = FCG_SendConsoleCommand;
	s_fcgi.UpdateLoadingScreen = FCG_UpdateLoadingScreen;
	s_fcgi.SendClientCommand = CL_AddReliableCommand;

	s_fcgi.CM_LoadMap = CL_CM_LoadMap;
	s_fcgi.CM_InlineModel = CM_InlineModel;
	s_fcgi.CM_NumInlineModels = CM_NumInlineModels;
	s_fcgi.CM_PointContents = CM_PointContents;
	s_fcgi.CM_TransformedPointContents = FCG_CM_TransformedPointContents;
	s_fcgi.CM_BoxTrace = FCG_CM_BoxTrace;
	s_fcgi.CM_TransformedBoxTrace = FCG_CM_TransformedBoxTrace;
	s_fcgi.CM_TempBoxModel = FCG_CM_TempBoxModel;
	s_fcgi.CM_MarkFragments = FCG_CM_MarkFragments;

	s_fcgi.S_StartSound = FCG_S_StartSound;
	s_fcgi.S_StartLocalSound = FCG_S_StartLocalSound;
	s_fcgi.S_StopSound = FCG_S_StopSound;
	s_fcgi.S_ClearLoopingSounds = FCG_S_ClearLoopingSounds;
	s_fcgi.S_AddLoopingSound = FCG_S_AddLoopingSound;
	s_fcgi.S_Respatialize = FCG_S_Respatialize;
	s_fcgi.S_BeginRegistration = S_BeginRegistration;
	s_fcgi.S_RegisterSound = FCG_S_RegisterSound;
	s_fcgi.S_EndRegistration = FCG_S_EndRegistration;
	s_fcgi.S_UpdateEntity = FCG_S_UpdateEntity;
	s_fcgi.S_SetReverb = FCG_S_SetReverb;
	s_fcgi.S_SetGlobalAmbientVolumeLevel = FCG_S_SetGlobalAmbientVolumeLevel;

	s_fcgi.MUSIC_NewSoundtrack = FCG_MUSIC_NewSoundtrack;
	s_fcgi.MUSIC_UpdateMood = FCG_MUSIC_UpdateMood;
	s_fcgi.MUSIC_UpdateVolume = FCG_MUSIC_UpdateVolume;

	s_fcgi.get_lip_length = FCG_GetLipLength;
	s_fcgi.get_lip_amplitudes = FCG_GetLipAmplitudes;
	s_fcgi.get_camera_offset = FCG_GetCameraOffset;

	s_fcgi.BeginRegistration = FCG_R_BeginRegistration;
	s_fcgi.EndRegistration = re.EndRegistration;
	s_fcgi.R_ClearScene = re.ClearScene;
	s_fcgi.R_RenderScene = re.RenderScene;
	s_fcgi.R_LoadWorldMap = re.LoadWorld;
	s_fcgi.R_RegisterModel = re.RegisterModel;
	s_fcgi.R_RegisterSkin = re.RegisterSkin;
	s_fcgi.R_RegisterShader = re.RegisterShader;
	s_fcgi.R_RegisterShaderNoMip = re.RegisterShaderNoMip;
	s_fcgi.R_AddRefEntityToScene = FCG_R_AddRefEntityToScene;
	s_fcgi.R_AddRefSpriteToScene = FCG_R_AddRefSpriteToScene;
	s_fcgi.R_AddLightToScene = FCG_R_AddLightToScene;
	s_fcgi.R_AddPolyToScene = re.AddPolyToScene;
	s_fcgi.R_SetColor = re.SetColor;
	s_fcgi.R_DrawStretchPic = re.DrawStretchPic;
	s_fcgi.R_GetRenderEntity = re.GetRenderEntity;
	s_fcgi.R_ModelBounds = FCG_R_ModelBounds;
	s_fcgi.R_ModelRadius = FCG_R_ModelRadius;
	s_fcgi.R_Noise = re.NoiseGet4f;
	s_fcgi.R_DebugLine = re.DebugLine;
	s_fcgi.R_SwipeBegin = re.SwipeBegin;
	s_fcgi.R_SwipePoint = re.SwipePoint;
	s_fcgi.R_SwipeEnd = re.SwipeEnd;
	s_fcgi.R_GetShaderWidth = re.GetShaderWidth;
	s_fcgi.R_GetShaderHeight = re.GetShaderHeight;
	s_fcgi.R_DrawBox = re.DrawBox;

	s_fcgi.GetGameState = FCG_GetGameState;
	s_fcgi.GetSnapshot = FCG_GetSnapshot;
	s_fcgi.GetCurrentSnapshotNumber = CL_GetCurrentSnapshotNumber;
	s_fcgi.GetGlconfig = CL_GetGlconfig;
	s_fcgi.GetParseEntityState = FCG_GetParseEntityState;
	s_fcgi.GetCurrentCmdNumber = CL_GetCurrentCmdNumber;
	s_fcgi.GetUserCmd = CL_GetUserCmd;
	s_fcgi.GetServerCommand = CL_GetServerCommand;

	s_fcgi.Alias_Add = FCG_Alias_Add;
	s_fcgi.Alias_FindRandom = FCG_Alias_FindRandom;
	s_fcgi.Alias_Dump = FCG_Alias_Dump;
	s_fcgi.Alias_Clear = FCG_Alias_Clear;

	s_fcgi.TIKI_GetHandle = FCG_TIKI_GetHandle;
	s_fcgi.NumAnims = FCG_NumAnims;
	s_fcgi.NumSkins = FCG_NumSkins;
	s_fcgi.NumSurfaces = FCG_NumSurfaces;
	s_fcgi.NumTags = FCG_NumTags;
	s_fcgi.InitCommands = FCG_InitCommands;
	s_fcgi.CalculateBounds = FCG_CalculateBounds;
	s_fcgi.FlushAll = FCG_FlushAll;
	s_fcgi.TIKI_NameForNum = FCG_TIKI_NameForNum;

	s_fcgi.Anim_NameForNum = FCG_Anim_NameForNum;
	s_fcgi.Anim_NumForName = FCG_Anim_NumForName;
	s_fcgi.Anim_Random = FCG_Anim_Random;
	s_fcgi.Anim_NumFrames = FCG_Anim_NumFrames;
	s_fcgi.Anim_Time = FCG_Anim_Time;
	s_fcgi.Anim_Delta = FCG_Anim_Delta;
	s_fcgi.Anim_Flags = FCG_Anim_Flags;
	s_fcgi.Anim_CrossblendTime = FCG_Anim_CrossblendTime;
	s_fcgi.Anim_HasCommands = FCG_Anim_HasCommands;

	s_fcgi.Frame_Commands = FCG_Frame_Commands;
	s_fcgi.Frame_Delta = FCG_Frame_Delta;
	s_fcgi.Frame_Time = FCG_Frame_Time;
	s_fcgi.Frame_Bounds = FCG_Frame_Bounds;
	s_fcgi.Frame_Radius = FCG_Frame_Radius;

	s_fcgi.Surface_NameToNum = FCG_Surface_NameToNum;
	s_fcgi.Surface_NumToName = FCG_Surface_NumToName;
	s_fcgi.Surface_Flags = FCG_Surface_Flags;
	s_fcgi.Surface_NumSkins = FCG_Surface_NumSkins;

	s_fcgi.Tag_NumForName = FCG_Tag_NumForName;
	s_fcgi.Tag_NameForNum = FCG_Tag_NameForNum;
	s_fcgi.Tag_Orientation = FCG_Tag_Orientation;
	s_fcgi.Tag_OrientationEx = FCG_Tag_OrientationEx;
	s_fcgi.Tag_NamedOrientation = FCG_Tag_NamedOrientation;
	s_fcgi.Tag_LerpedOrientation = FCG_Tag_LerpedOrientation;

	s_fcgi.TIKI_Alias_Add = FCG_TIKI_Alias_Add;
	s_fcgi.TIKI_Alias_FindRandom = FCG_TIKI_Alias_FindRandom;
	s_fcgi.TIKI_Alias_Dump = FCG_TIKI_Alias_Dump;
	s_fcgi.TIKI_Alias_Clear = FCG_TIKI_Alias_Clear;
	s_fcgi.TIKI_Alias_FindDialog = FCG_TIKI_Alias_FindDialog;
}

/* -------------------------------------------------------------------------
 * Lifecycle
 * ------------------------------------------------------------------------- */

qboolean CL_FCGame_Active( void )
{
	return s_fcge != NULL;
}

qboolean CL_FCGame_Enabled( void )
{
	if ( !cl_fgame )
	{
		cl_fgame = Cvar_Get( "cl_fgame", "0", 0 );
	}
	return ( cl_fgame && cl_fgame->integer ) || ( Cvar_VariableIntegerValue( "sv_fgame" ) != 0 );
}

void CL_FCGame_Init( void )
{
#ifdef _WIN32
	GetCGameAPI_t getCGameApi = NULL;
	const char *gamedirs[3];
	const char *loadedName = NULL;
	char dllPath[MAX_OSPATH];
	int i;

	if ( s_fcge )
	{
		CL_FCGame_Shutdown();
	}

	gamedirs[0] = Cvar_VariableString( "fs_game" );
	gamedirs[1] = Cvar_VariableString( "fs_basegame" );
	gamedirs[2] = BASEGAME;

	for ( i = 0; i < 3 && !getCGameApi; i++ )
	{
		HMODULE mod;
		if ( !gamedirs[i] || !gamedirs[i][0] )
		{
			continue;
		}
		Com_sprintf( dllPath, sizeof( dllPath ), "%s\\cgamex86.dll", gamedirs[i] );
		mod = LoadLibraryA( dllPath );
		if ( mod )
		{
			getCGameApi = (GetCGameAPI_t)GetProcAddress( mod, "GetCGameAPI" );
			if ( getCGameApi )
			{
				s_fcgameDll = mod;
				loadedName = dllPath;
			}
			else
			{
				FreeLibrary( mod );
			}
		}
	}
	if ( !getCGameApi )
	{
		HMODULE mod = LoadLibraryA( "cgamex86.dll" );
		if ( mod )
		{
			getCGameApi = (GetCGameAPI_t)GetProcAddress( mod, "GetCGameAPI" );
			if ( getCGameApi )
			{
				s_fcgameDll = mod;
				loadedName = "cgamex86.dll";
			}
			else
			{
				FreeLibrary( mod );
			}
		}
	}
	if ( !s_fcgameDll || !getCGameApi )
	{
		Com_Error( ERR_DROP, "CL_FCGame_Init: failed to find a cgamex86.dll exporting GetCGameAPI" );
		return;
	}

	s_fcge = getCGameApi();
	if ( !s_fcge || !s_fcge->CG_Init )
	{
		s_fcge = NULL;
		FreeLibrary( s_fcgameDll );
		s_fcgameDll = NULL;
		Com_Error( ERR_DROP, "CL_FCGame_Init: GetCGameAPI returned invalid export table in %s", loadedName );
		return;
	}

	CL_FCGame_InitImports();
	{
		void **ptrs = (void **)&s_fcgi.Printf;
		int count = (int)( ( sizeof( s_fcgi ) - sizeof( int ) ) / sizeof( void * ) );
		int k;
		for ( k = 0; k < count; k++ )
		{
			if ( !ptrs[k] )
			{
				Com_Printf( "CL_FCGame_Init: WARNING s_fcgi slot %d is NULL!\n", k );
			}
		}
	}
	Com_Printf( "----- CL_FCGame_Init: loaded %s (DrawActiveFrame=%p, Draw2D=%p) -----\n",
	            loadedName, (void *)s_fcge->CG_DrawActiveFrame, (void *)s_fcge->CG_Draw2D );
	cls.state = CA_LOADING;
	s_fcge->CG_Init( &s_fcgi, clc.serverMessageSequence, clc.lastExecutedServerCommand );
	cls.state = CA_PRIMED;
#else
	Com_Error( ERR_DROP, "CL_FCGame_Init: native cgamex86.dll loader is Win32-only right now" );
#endif
}

void CL_FCGame_Shutdown( void )
{
	if ( s_fcge )
	{
		if ( s_fcge->CG_Shutdown )
		{
			s_fcge->CG_Shutdown();
		}
		s_fcge = NULL;
	}
#ifdef _WIN32
	if ( s_fcgameDll )
	{
		FreeLibrary( s_fcgameDll );
		s_fcgameDll = NULL;
	}
#endif
}

qboolean CL_FCGame_ConsoleCommand( void )
{
	if ( s_fcge && s_fcge->CG_ConsoleCommand )
	{
		return s_fcge->CG_ConsoleCommand();
	}
	return qfalse;
}

void CL_FCGame_DrawActiveFrame( stereoFrame_t stereo )
{
	if ( s_fcge && s_fcge->CG_DrawActiveFrame )
	{
		s_fcge->CG_DrawActiveFrame( cl.serverTime, stereo, clc.demoplaying );
	}
}

void CL_FCGame_Draw2D( void )
{
	if ( s_fcge && s_fcge->CG_Draw2D )
	{
		Com_Printf( "[FCG] CG_Draw2D enter\n" );
		s_fcge->CG_Draw2D();
		Com_Printf( "[FCG] CG_Draw2D exit\n" );
	}
}
