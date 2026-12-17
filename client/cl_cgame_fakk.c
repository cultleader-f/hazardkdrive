/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

/*
 * cl_cgame_fakk.c -- Native GetCGameAPI (FAKK2 / Alice) client bridge.
 * The only cgame the client runs: FAKK2's or Alice's, as com_game chose.
 */

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

#include <stdarg.h>
#include "client.h"
#include "cl_cgame_fakk_public.h"
#include "../qcommon/tiki.h"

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

/* Listen-server raw state helpers in server/sv_fgame.c */
extern qboolean SV_FGame_Active( void );
extern void *SV_FGame_GetAliceSharedData( void );
extern const char *SV_FGame_GetConfigstringByIndex( int index );
extern qboolean SV_FGame_CopyRawPlayerStateForTime( int clientNum, int serverTime, fgame_playerState_t *out );
extern qboolean SV_FGame_CopyRawEntityState( int entNum, fgame_entityState_t *out );
extern qboolean SV_FGame_CopyRawEntityStateEx( int entNum, void *out, int outSize );
extern qboolean SV_FGame_GetSkyOrigin( vec3_t origin, vec3_t axis[3] );
extern int SV_FGame_MarkBrushEntities( vec3_t mins, vec3_t maxs, int *numbers, clipHandle_t *models, int max );

static fcgame_import_t s_fcgi;
static alice_cgame_import_t s_acgi;
static fcgame_export_t *s_fcge = NULL;

static int s_fcg_lastSnapEnts = 0;
static int s_fcg_frameAddEnts = 0;
static int s_fcg_frameAddWithModel = 0;
static int s_fcg_lastAddEnts = 0;
static int s_fcg_lastAddWithModel = 0;
static refdef_t s_fcg_lastRefdef;

#define FCG_MAX_CACHED_REFENTS 1024
static fcgame_refEntity_t s_fakkRefEnts[FCG_MAX_CACHED_REFENTS];
static int s_numFakkRefEnts = 0;

static void FCG_R_ClearScene( void )
{
	s_numFakkRefEnts = 0;
	re.ClearScene();
}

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

// the loading screen's last glows: Alice's RE_LoadWorldMap sets them
static void FCG_R_LoadWorldMap( const char *mapname )
{
	CL_LoadingProgress( 7 );
	re.LoadWorld( mapname );
	CL_LoadingProgress( 8 );
}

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
	if ( cls.state < CA_ACTIVE )
	{
		SCR_UpdateScreen();
	}
}

static int FCG_CM_TransformedPointContents( const vec3_t p, int headnode, vec3_t origin, vec3_t angles )
{
	(void)origin;
	(void)angles;
	return CM_PointContents( p, headnode );
}

static void FCG_CM_BoxTrace( fgame_trace_t *results, const vec3_t start, const vec3_t end, const vec3_t mins,
                             const vec3_t maxs, int headnode, int brushmask, qboolean cylinder )
{
	trace_t q3res;
	CM_BoxTrace( &q3res, start, end, (float *)( mins ? mins : vec3_origin ),
	             (float *)( maxs ? maxs : vec3_origin ), headnode, brushmask, cylinder );
	Com_Memcpy( results, &q3res, sizeof( q3res ) );
	results->ent = NULL;
}

static void FCG_CM_TransformedBoxTrace( fgame_trace_t *results, const vec3_t start, const vec3_t end, const vec3_t mins,
                                        const vec3_t maxs, int headnode, int brushmask, const vec3_t origin,
                                        const vec3_t angles, qboolean cylinder )
{
	trace_t q3res;
	CM_TransformedBoxTrace( &q3res, start, end, (float *)( mins ? mins : vec3_origin ),
	                        (float *)( maxs ? maxs : vec3_origin ), headnode, brushmask,
	                        origin ? origin : vec3_origin, angles ? angles : vec3_origin, cylinder );
	Com_Memcpy( results, &q3res, sizeof( q3res ) );
	results->ent = NULL;
}

static clipHandle_t FCG_CM_TempBoxModel( const vec3_t mins, const vec3_t maxs, int contents )
{
	(void)contents;
	return CM_TempBoxModel( mins, maxs, qfalse );
}

/* FAKK2's cgame gets the engine's brush mark fragments (CM_BrushMarkFragments,
   ref: 19207677), as in the original, not the renderer's: Alice's renderer
   fills 24-byte fragments (Q3's two ints, then the fragment's plane), the
   cgame Q3's 8-byte ones (ref: 65cd3c82), and its surface clipping drops
   the cgame's mirrored marks on walls. */

/* Alice's engine mark fragments (ref: 3a314051), for Alice's cgame and the
   renderer's projected shadows: the renderer's marks on the world surfaces,
   then marks on the solid brush model entities (doors, platforms) where
   Alice's cgame draws them. Fragments are the renderer's 24-byte records. */
int CM_MarkFragments( int numPoints, const vec3_t *points, const vec3_t projection, int maxPoints,
                      vec3_t pointBuffer, int maxFragments, cmPlaneFragment_t *fragmentBuffer )
{
	void ( *entityLerp )( int entnum, vec3_t origin, vec3_t angles );
	int numbers[30];
	clipHandle_t models[30];
	vec3_t mins, maxs, end, origin, angles;
	int count, used = 0, num, i;
	qboolean full = qfalse;

	count = re.MarkFragments( numPoints, points, projection, maxPoints, pointBuffer, maxFragments,
	                          (markFragment_t *)fragmentBuffer );
	if ( count > 0 )
	{
		used = fragmentBuffer[count - 1].firstPoint + fragmentBuffer[count - 1].numPoints;
	}
	/* The original goes on with a full fragment buffer and writes past it. */
	if ( count >= maxFragments || !s_fcge || Com_TargetGame() != GAME_ALICE )
	{
		return count;
	}

	ClearBounds( mins, maxs );
	for ( i = 0; i < numPoints; i++ )
	{
		AddPointToBounds( points[i], mins, maxs );
		VectorAdd( points[i], projection, end );
		AddPointToBounds( end, mins, maxs );
	}

	/* Alice's cgame export 6 gives an entity's drawn origin and angles;
	   FAKK2's slot 6 is CG_EyePosition. */
	entityLerp = (void ( * )( int, vec3_t, vec3_t ))s_fcge->CG_EyePosition;
	num = SV_FGame_MarkBrushEntities( mins, maxs, numbers, models, 30 );
	for ( i = 0; i < num && !full; i++ )
	{
		entityLerp( numbers[i], origin, angles );		count = CM_ModelPlaneMarkFragments( models[i], origin, angles, numPoints, points, projection,
		                                    maxPoints, pointBuffer, &used, maxFragments, count,
		                                    fragmentBuffer, &full );
	}
	return count;
}

/* -------------------------------------------------------------------------
 * Sound / Music / Lip / Camera callbacks
 * ------------------------------------------------------------------------- */

static void FCG_S_StartSound( vec3_t origin, int entnum, int entchannel, sfxHandle_t sfx, float volume, float min_dist )
{
	S_StartSoundEx( origin, entnum, entchannel, sfx, volume, min_dist );
}

static const char *FCG_ResolveSoundPath( const char *name )
{
	const char *resolved;
	if ( !name || !name[0] )
	{
		return NULL;
	}
	if ( !strchr( name, '/' ) && !strchr( name, '\\' ) && !strchr( name, '.' ) )
	{
		resolved = TIKI_GlobalAlias_FindRandom( name );
		if ( resolved && resolved[0] )
		{
			return resolved;
		}
	}
	return name;
}

static void FCG_S_StartLocalSound( const char *sound_name )
{
	const char *path = FCG_ResolveSoundPath( sound_name );
	if ( path && path[0] )
	{
		sfxHandle_t sfx = S_RegisterSound( path, qfalse );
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
	S_AddLoopingSoundEx( origin, velocity, sfx, volume, min_dist );
}

static void FCG_S_Respatialize( int entityNum, vec3_t origin, vec3_t axis[3] )
{
	vec3_t listenerAxis[3];
	int    i, j;

	// The cgame negates the view yaw for the sound axis (the originals hand
	// it to Miles), and the originals read it by columns, which undoes the
	// negation. Do the same, or left and right swap as the view turns
	// (ref: 1d6b7e04).
	for( i = 0; i < 3; i++ )
	{
		for( j = 0; j < 3; j++ )
		{
			listenerAxis[i][j] = axis[j][i];
		}
	}

	S_Respatialize( entityNum, origin, listenerAxis, qfalse );
}

static sfxHandle_t FCG_S_RegisterSound( const char *sample )
{
	const char *path = FCG_ResolveSoundPath( sample );
	return path ? S_RegisterSound( path, qfalse ) : 0;
}

static void FCG_S_EndRegistration( void ) {}

static void FCG_S_UpdateEntity( int entityNum, const vec3_t origin, const vec3_t velocity, qboolean use_listener )
{
	(void)velocity;
	(void)use_listener;
	S_UpdateEntityPosition( entityNum, origin );
}

static void FCG_S_SetReverb( int reverb_type, float reverb_level ) { S_SetReverb( reverb_type, reverb_level ); }
static void FCG_S_SetGlobalAmbientVolumeLevel( float volume ) { (void)volume; }

static void FCG_MUSIC_NewSoundtrack( const char *name ) { S_Music_NewSoundtrack( name ); }
static void FCG_MUSIC_UpdateMood( int current_mood, int fallback_mood ) { S_Music_UpdateMood( current_mood, fallback_mood ); }
static void FCG_MUSIC_UpdateVolume( float volume, float fade_time ) { S_Music_UpdateVolume( volume, fade_time ); }

static float FCG_GetLipLength( const char *name ) { return S_GetSoundLength( name ); }
static byte *FCG_GetLipAmplitudes( const char *name, int *num )
{
	const char *resolved = FCG_ResolveSoundPath( name );
	return resolved ? S_GetSoundAmplitudes( resolved, num ) : NULL;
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

static void FCG_R_SetColor( const vec4_t rgba ) { re.SetColor( rgba ); }
static void FCG_R_DrawStretchPic( float x, float y, float w, float h, float s1, float t1, float s2, float t2, qhandle_t hShader )
{
	re.DrawStretchPic( x, y, w, h, s1, t1, s2, t2, hShader );
}
static int FCG_R_GetShaderWidth( qhandle_t shader ) { return re.GetShaderWidth( shader ); }
static int FCG_R_GetShaderHeight( qhandle_t shader ) { return re.GetShaderHeight( shader ); }
static void FCG_R_DrawBox( float x, float y, float w, float h ) { re.DrawBox( x, y, w, h ); }

static void FCG_R_BeginRegistration( void )
{
	glconfig_t unused;
	re.BeginRegistration( &unused );
}

/* Alice's renderer refEntity_t (0x1cc bytes, renderer/alice_renderer_api.h).
 * Differs from FAKK2's fcgame_refEntity_t:
 *   +0x008: int unknown08 (shifts hModel..entityNumber by +4)
 *   +0x0d0: surfaces[32] (0x20 bytes)
 *   +0x0f0: shader_data[2] (0x04 bytes)
 *   +0x0f4 + 0x24 * k (k=0..4): bone controller { int index; byte pad[12]; float quat[4]; float scale; }
 *   +0x1b8: float radius
 *   +0x1bc: float rotation
 */
static void FCG_ConvertRefEntityToAlice( const fcgame_refEntity_t *src, refEntity_t *dst )
{
	int k;

	Com_Memset( dst, 0, sizeof( *dst ) );
	if ( !src )
	{
		return;
	}

	dst->reType = src->reType;
	dst->renderfx = src->renderfx;
	dst->unknown08 = 0;
	/* hModel (+0x008 in FAKK2 -> +0x00c in Alice) through entityNumber (+0x0c8 -> +0x0cc):
	 * contiguous block of identical fields (0x0c4 bytes = 0x0cc + 4 - 0x00c). */
	Com_Memcpy( &dst->hModel, &src->hModel,
	            (size_t)( (const byte *)( &src->entityNumber + 1 ) - (const byte *)&src->hModel ) );

	Com_Memcpy( dst->surfaces, src->surfaces, FCGAME_MAX_MODEL_SURFACES );
	Com_Memcpy( dst->shader_data, src->shader_data, sizeof( src->shader_data ) );

	for ( k = 0; k < FCGAME_NUM_BONE_CONTROLLERS; k++ )
	{
		dst->controllers[k].tag = src->bone_tag[k];
		Com_Memcpy( dst->controllers[k].quat, src->bone_quat[k], sizeof( vec4_t ) );
		dst->controllers[k].weight = 1.0f;
	}

	dst->radius = src->radius;
	dst->rotation = src->rotation;
}

static void FCG_R_RenderScene( const refdef_t *fd )
{
	refdef_t local;

	if ( !fd )
	{
		return;
	}
	Com_Memset( &local, 0, sizeof( local ) );
	switch ( Com_TargetGame() )
	{
	case GAME_ALICE:
		Com_Memcpy( &local, fd, sizeof( local ) );
		break;
	case GAME_FAKK:
		/* FAKK2 refdef_t matches Alice refdef_t up to offsetof(refdef_t, extension1bc) (0x1bc bytes). */
		Com_Memcpy( &local, fd, offsetof( refdef_t, extension1bc ) );
		break;
	}
	/* If portal sky is enabled but cgame hasn't received a valid sky_axis yet
	 * (e.g. $skycam has modelindex 0 or SVF_NOCLIENT), pull it directly from
	 * the server's RF_SKYORIGIN entity on the listen server. */
	if ( local.sky_portal &&
	     local.sky_axis[0][0] == 0.0f && local.sky_axis[0][1] == 0.0f && local.sky_axis[0][2] == 0.0f )
	{
		SV_FGame_GetSkyOrigin( local.sky_origin, local.sky_axis );
	}
	re.RenderScene( &local );
	s_fcg_lastRefdef = local;
	s_fcg_lastAddEnts = s_fcg_frameAddEnts;
	s_fcg_lastAddWithModel = s_fcg_frameAddWithModel;
	s_fcg_frameAddEnts = 0;
	s_fcg_frameAddWithModel = 0;
}

static void FCG_R_AddRefEntityToScene( fcgame_refEntity_t *ent )
{
	s_fcg_frameAddEnts++;
	switch ( Com_TargetGame() )
	{
	case GAME_ALICE:
	{
		const refEntity_t *aent = (const refEntity_t *)ent;
		if ( aent && aent->hModel ) s_fcg_frameAddWithModel++;
		re.AddRefEntityToScene( aent );
		break;
	}
	case GAME_FAKK:
	{
		refEntity_t aliceEnt;
		if ( ent && ent->hModel ) s_fcg_frameAddWithModel++;
		if ( ent && s_numFakkRefEnts < FCG_MAX_CACHED_REFENTS )
		{
			s_fakkRefEnts[s_numFakkRefEnts++] = *ent;
		}
		FCG_ConvertRefEntityToAlice( ent, &aliceEnt );
		re.AddRefEntityToScene( &aliceEnt );
		break;
	}
	}
}

static void FCG_R_AddRefSpriteToScene( fcgame_refEntity_t *ent )
{
	switch ( Com_TargetGame() )
	{
	case GAME_ALICE:
		re.AddRefSpriteToScene( (const refEntity_t *)ent );
		break;
	case GAME_FAKK:
	{
		refEntity_t aliceEnt;
		FCG_ConvertRefEntityToAlice( ent, &aliceEnt );
		re.AddRefSpriteToScene( &aliceEnt );
		break;
	}
	}
}

static fcgame_refEntity_t *FCG_R_GetRenderEntity( int entityNumber )
{
	switch ( Com_TargetGame() )
	{
	case GAME_ALICE:
		return (fcgame_refEntity_t *)re.GetRenderEntity( entityNumber );
	case GAME_FAKK:
	default:
	{
		int i;
		for ( i = 0; i < s_numFakkRefEnts; i++ )
		{
			if ( s_fakkRefEnts[i].entityNumber == entityNumber )
			{
				return &s_fakkRefEnts[i];
			}
		}
		return NULL;
	}
	}
}

static void FCG_GetGlconfig( fcgame_glconfig_t *out )
{
	glconfig_t gl;

	if ( !out )
	{
		return;
	}
	CL_GetGlconfig( &gl );
	if ( Com_TargetGame() == GAME_ALICE )
	{
		/* Alice glconfig_t (0x1448 bytes) matches Q3's glconfig_t natively */
		Com_Memcpy( out, &gl, sizeof( gl ) );
		return;
	}
	Com_Memset( out, 0, sizeof( *out ) );
	Com_Memcpy( out->renderer_string, gl.renderer_string, sizeof( out->renderer_string ) );
	Com_Memcpy( out->vendor_string, gl.vendor_string, sizeof( out->vendor_string ) );
	Com_Memcpy( out->version_string, gl.version_string, sizeof( out->version_string ) );
	Com_Memcpy( out->extensions_string, gl.extensions_string, sizeof( out->extensions_string ) );
	out->maxTextureSize = gl.maxTextureSize;
	out->maxActiveTextures = gl.maxActiveTextures;
	out->colorBits = gl.colorBits;
	out->depthBits = gl.depthBits;
	out->stencilBits = gl.stencilBits;
	out->driverType = gl.driverType;
	out->hardwareType = gl.hardwareType;
	out->deviceSupportsGamma = gl.deviceSupportsGamma;
	out->textureCompression = gl.textureCompression;
	out->textureEnvAddAvailable = gl.textureEnvAddAvailable;
	/* Note: intentionally skip Alice's gl.loadingNarrow so vidWidth/vidHeight align! */
	out->vidWidth = gl.vidWidth;
	out->vidHeight = gl.vidHeight;
	out->windowAspect = gl.windowAspect;
	out->displayFrequency = gl.displayFrequency;
	out->isFullscreen = gl.isFullscreen;
	out->stereoEnabled = gl.stereoEnabled;
	out->smpActive = gl.smpActive;
}

static void FCG_R_AddLightToScene( vec3_t origin, float intensity, float r, float g, float b, int type )
{
	re.AddLightToScene( origin, intensity, r, g, b, type );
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

static void FCG_EulerToQuat( const vec3_t ang, vec4_t q )
{
	vec3_t mat[3];
	double trace, s;
	int i, j, k;
	static const int next[3] = { 1, 2, 0 };

	if ( ang[0] == 0.0f && ang[1] == 0.0f && ang[2] == 0.0f )
	{
		q[0] = 0.0f;
		q[1] = 0.0f;
		q[2] = 0.0f;
		q[3] = 1.0f;
		return;
	}
	AnglesToAxis( ang, mat );
	trace = mat[0][0] + mat[1][1] + mat[2][2];
	if ( trace > 0.0 )
	{
		s = sqrt( trace + 1.0 );
		q[3] = (float)( s * 0.5 );
		s = 0.5 / s;
		q[0] = (float)( ( mat[2][1] - mat[1][2] ) * s );
		q[1] = (float)( ( mat[0][2] - mat[2][0] ) * s );
		q[2] = (float)( ( mat[1][0] - mat[0][1] ) * s );
	}
	else
	{
		i = 0;
		if ( mat[1][1] > mat[0][0] ) i = 1;
		if ( mat[2][2] > mat[i][i] ) i = 2;
		j = next[i];
		k = next[j];
		s = sqrt( ( mat[i][i] - ( mat[j][j] + mat[k][k] ) ) + 1.0 );
		q[i] = (float)( s * 0.5 );
		s = 0.5 / s;
		q[3] = (float)( ( mat[k][j] - mat[j][k] ) * s );
		q[j] = (float)( ( mat[j][i] + mat[i][j] ) * s );
		q[k] = (float)( ( mat[k][i] + mat[i][k] ) * s );
	}
}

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
	dst->parent = ENTITYNUM_NONE;
	dst->tag_num = -1;
	FCG_EulerToQuat( dst->angles, dst->quat );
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
	if ( Com_TargetGame() == GAME_ALICE )
	{
		alice_gameState_t *ags = (alice_gameState_t *)gs;
		Com_Memset( ags, 0, sizeof( *ags ) );
		for ( i = 0; i < MAX_CONFIGSTRINGS; i++ )
		{
			ags->stringOffsets[i] = q3gs.stringOffsets[i];
		}
		Com_Memcpy( ags->stringData, q3gs.stringData, sizeof( q3gs.stringData ) );
		ags->dataCount = q3gs.dataCount;
		/* Append Alice extra configstrings (1024..1327, e.g. CS_ITEMS) from listen server */
		for ( i = MAX_CONFIGSTRINGS; i < ALICE_MAX_CONFIGSTRINGS; i++ )
		{
			const char *s = SV_FGame_GetConfigstringByIndex( i );
			if ( s && s[0] )
			{
				int len = (int)strlen( s ) + 1;
				if ( ags->dataCount + len < FCGAME_MAX_GAMESTATE_CHARS )
				{
					ags->stringOffsets[i] = ags->dataCount;
					Com_Memcpy( ags->stringData + ags->dataCount, s, len );
					ags->dataCount += len;
				}
			}
		}
		return;
	}
	Com_Memset( gs, 0, sizeof( *gs ) );
	for ( i = 0; i < MAX_CONFIGSTRINGS && i < FCGAME_MAX_CONFIGSTRINGS; i++ )
	{
		gs->stringOffsets[i] = q3gs.stringOffsets[i];
	}
	Com_Memcpy( gs->stringData, q3gs.stringData, sizeof( q3gs.stringData ) );
	gs->dataCount = q3gs.dataCount;
}

/* Order the snapshot's entities so that every attached entity comes after its
 * parent, as fakk2's and alice's CL_GetSnapshot do: the cgame adds
 * entities in this order and attaches each one to its parent's render entity
 * of this frame. Entities whose parent is not in the snapshot after eight
 * passes are reported (developer) and left out (ref: 4a91c7e2).
 * Returns the new entity count. */
static int FCG_OrderByParent( void *entities, int count, int stride, int numberOfs, int parentOfs )
{
	static byte sorted[FCGAME_MAX_SNAP_ENTITIES * sizeof( alice_entityState_t )];
	static int state[MAX_GENTITIES]; /* -1 not seen, -2 placed, else the parent it waits for */
	byte *base = (byte *)entities;
	int i, pass, out = 0;

#define FCG_ENT_INT( idx, ofs ) ( *(const int *)( base + (idx) * stride + (ofs) ) )
	if ( count <= 1 || stride > (int)sizeof( alice_entityState_t ) || count > FCGAME_MAX_SNAP_ENTITIES )
	{
		return count;
	}
	for ( i = 0; i < MAX_GENTITIES; i++ )
	{
		state[i] = -1;
	}
	for ( i = 0; i < count; i++ )
	{
		int num = FCG_ENT_INT( i, numberOfs ) & ( MAX_GENTITIES - 1 );
		int parent = FCG_ENT_INT( i, parentOfs );
		if ( parent == ENTITYNUM_NONE || ( parent >= 0 && parent < MAX_GENTITIES && state[parent] == -2 ) )
		{
			state[num] = -2;
			Com_Memcpy( sorted + out++ * stride, base + i * stride, stride );
		}
		else
		{
			state[num] = parent & ( MAX_GENTITIES - 1 );
		}
	}
	for ( pass = 0; pass < 8 && out < count; pass++ )
	{
		for ( i = 0; i < count; i++ )
		{
			int num = FCG_ENT_INT( i, numberOfs ) & ( MAX_GENTITIES - 1 );
			if ( state[num] >= 0 && state[state[num]] == -2 )
			{
				state[num] = -2;
				Com_Memcpy( sorted + out++ * stride, base + i * stride, stride );
			}
		}
	}
	if ( out < count )
	{
		Com_DPrintf( "CL_GetSnapshot: Not all children could find their parents.\n" );
		for ( i = 0; i < count; i++ )
		{
			int num = FCG_ENT_INT( i, numberOfs ) & ( MAX_GENTITIES - 1 );
			if ( state[num] >= 0 )
			{
				Com_DPrintf( "CL_GetSnapshot: entity %d with parent %d could not find parent.\n", num, state[num] );
				state[num] = -2;
			}
		}
	}
#undef FCG_ENT_INT
	Com_Memcpy( base, sorted, (size_t)out * stride );
	return out;
}

static int FCG_GetSnapshot( int snapshotNumber, fcgame_snapshot_t *snapshot )
{
	snapshot_t q3snap;
	int i;

	if ( !snapshot )
	{
		return 0;
	}
	if ( Com_TargetGame() == GAME_ALICE )
	{
		alice_snapshot_t *asnap = (alice_snapshot_t *)snapshot;
		Com_Memset( asnap, 0, sizeof( *asnap ) );
		if ( !CL_GetSnapshot( snapshotNumber, &q3snap ) )
		{
			return 0;
		}
		asnap->snapFlags = q3snap.snapFlags;
		asnap->ping = q3snap.ping;
		asnap->serverTime = q3snap.serverTime;
		Com_Memcpy( asnap->areamask, q3snap.areamask, sizeof( asnap->areamask ) );

		if ( !SV_FGame_CopyRawPlayerStateForTime( q3snap.ps.clientNum, q3snap.serverTime, &asnap->ps ) )
		{
			asnap->ps.commandTime = q3snap.ps.commandTime;
			asnap->ps.pm_type = q3snap.ps.pm_type;
			asnap->ps.bobCycle = q3snap.ps.bobCycle;
			asnap->ps.pm_flags = q3snap.ps.pm_flags;
			asnap->ps.pm_time = q3snap.ps.pm_time;
			VectorCopy( q3snap.ps.origin, asnap->ps.origin );
			VectorCopy( q3snap.ps.velocity, asnap->ps.velocity );
			asnap->ps.gravity = q3snap.ps.gravity;
			asnap->ps.speed = q3snap.ps.speed;
			VectorCopy( q3snap.ps.delta_angles, asnap->ps.delta_angles );
			asnap->ps.groundEntityNum = q3snap.ps.groundEntityNum;
			asnap->ps.clientNum = q3snap.ps.clientNum;
			VectorCopy( q3snap.ps.viewangles, asnap->ps.viewangles );
			asnap->ps.viewheight = q3snap.ps.viewheight;
			asnap->ps.fov = 90.0f;
			asnap->ps.ping = q3snap.ps.ping;
			for ( i = 0; i < MAX_STATS && i < FGAME_MAX_STATS; i++ )
			{
				asnap->ps.stats[i] = q3snap.ps.stats[i];
			}
		}
		if ( asnap->ps.fov < 1.0f )
		{
			asnap->ps.fov = 90.0f;
		}

		asnap->numEntities = q3snap.numEntities;
		if ( asnap->numEntities > FCGAME_MAX_SNAP_ENTITIES )
		{
			asnap->numEntities = FCGAME_MAX_SNAP_ENTITIES;
		}
		for ( i = 0; i < asnap->numEntities; i++ )
		{
			const entityState_t *q3e = &q3snap.entities[i];
			alice_entityState_t *ae = &asnap->entities[i];
			if ( SV_FGame_CopyRawEntityStateEx( q3e->number, ae, (int)sizeof( *ae ) ) )
			{
				ae->pos = q3e->pos;
				ae->apos = q3e->apos;
				VectorCopy( q3e->origin, ae->netorigin );
				VectorCopy( q3e->origin, ae->origin );
				VectorCopy( q3e->origin2, ae->origin2 );
				VectorCopy( q3e->angles, ae->netangles );
				VectorCopy( q3e->angles, ae->angles );
				FCG_EulerToQuat( ae->angles, ae->quat );
			}
		}

		asnap->numEntities = FCG_OrderByParent( asnap->entities, asnap->numEntities, (int)sizeof( asnap->entities[0] ),
			(int)offsetof( alice_entityState_t, number ), (int)offsetof( alice_entityState_t, parent ) );

		asnap->numServerCommands = q3snap.numServerCommands;
		asnap->serverCommandSequence = q3snap.serverCommandSequence;
		s_fcg_lastSnapEnts = asnap->numEntities;
		return 1;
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

	if ( !SV_FGame_CopyRawPlayerStateForTime( q3snap.ps.clientNum, q3snap.serverTime, &snapshot->ps ) )
	{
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
	}
	if ( snapshot->ps.fov < 1.0f )
	{
		snapshot->ps.fov = 90.0f;
	}

	snapshot->numEntities = q3snap.numEntities;
	if ( snapshot->numEntities > FCGAME_MAX_SNAP_ENTITIES )
	{
		snapshot->numEntities = FCGAME_MAX_SNAP_ENTITIES;
	}
	for ( i = 0; i < snapshot->numEntities; i++ )
	{
		const entityState_t *q3e = &q3snap.entities[i];
		fgame_entityState_t *fe = &snapshot->entities[i];
		if ( SV_FGame_CopyRawEntityState( q3e->number, fe ) )
		{
			/* Preserve the snapshot's historical position/angles/trajectories
			 * instead of live server state so CG_CalcEntityLerpPositions
			 * interpolates smoothly between cg.snap and cg.nextSnap. */
			fe->pos = q3e->pos;
			fe->apos = q3e->apos;
			VectorCopy( q3e->origin, fe->netorigin );
			VectorCopy( q3e->origin, fe->origin );
			VectorCopy( q3e->origin2, fe->origin2 );
			VectorCopy( q3e->angles, fe->netangles );
			VectorCopy( q3e->angles, fe->angles );
			FCG_EulerToQuat( fe->angles, fe->quat );
		}
		else
		{
			FCG_ConvertEntityState( q3e, fe );
		}
	}

	snapshot->numEntities = FCG_OrderByParent( snapshot->entities, snapshot->numEntities, (int)sizeof( snapshot->entities[0] ),
		(int)offsetof( fgame_entityState_t, number ), (int)offsetof( fgame_entityState_t, parent ) );

	snapshot->numServerCommands = q3snap.numServerCommands;
	snapshot->serverCommandSequence = q3snap.serverCommandSequence;
	s_fcg_lastSnapEnts = snapshot->numEntities;
	return 1;
}

static qboolean FCG_GetUserCmd( int cmdNumber, fgame_usercmd_t *ucmd )
{
	usercmd_t q3cmd, prevCmd;
	int msec = 50;

	if ( !ucmd || !CL_GetUserCmd( cmdNumber, &q3cmd ) )
	{
		return qfalse;
	}
	if ( CL_GetUserCmd( cmdNumber - 1, &prevCmd ) && q3cmd.serverTime > prevCmd.serverTime )
	{
		msec = q3cmd.serverTime - prevCmd.serverTime;
		if ( msec < 1 ) msec = 1;
		if ( msec > 200 ) msec = 200;
	}
	Com_Memset( ucmd, 0, sizeof( *ucmd ) );
	ucmd->serverTime = q3cmd.serverTime;
	ucmd->msec = (byte)msec;
	{
		byte fb = 0;
		if ( q3cmd.buttons & BUTTON_ATTACK ) fb |= ( 1 << 0 );       /* BUTTON_ATTACKRIGHT */
		if ( q3cmd.buttons & BUTTON_AFFIRMATIVE ) fb |= ( 1 << 1 );  /* BUTTON_ATTACKLEFT */
		if ( q3cmd.buttons & BUTTON_NEGATIVE ) fb |= ( 1 << 2 );     /* BUTTON_SNEAK */
		if ( !( q3cmd.buttons & BUTTON_WALKING ) ) fb |= ( 1 << 3 ); /* BUTTON_RUN */
		if ( q3cmd.buttons & BUTTON_GETFLAG ) fb |= ( 1 << 4 );      /* BUTTON_HOLSTERWEAPON */
		if ( q3cmd.buttons & BUTTON_USE_HOLDABLE ) fb |= ( 1 << 5 ); /* BUTTON_USE */
		if ( q3cmd.buttons & BUTTON_TALK ) fb |= ( 1 << 6 );         /* BUTTON_TALK */
		if ( q3cmd.buttons & BUTTON_ANY ) fb |= ( 1 << 7 );          /* BUTTON_ANY */
		ucmd->buttons = fb;
	}
	ucmd->weapon = q3cmd.weapon;
	ucmd->angles[0] = (short)q3cmd.angles[0];
	ucmd->angles[1] = (short)q3cmd.angles[1];
	ucmd->angles[2] = (short)q3cmd.angles[2];
	ucmd->forwardmove = q3cmd.forwardmove;
	ucmd->rightmove = q3cmd.rightmove;
	ucmd->upmove = q3cmd.upmove;
	return qtrue;
}

static qboolean FCG_GetParseEntityState( int parseEntityNumber, fgame_entityState_t *state )
{
	entityState_t q3state;

	if ( !state || !CL_GetParseEntityState( parseEntityNumber, &q3state ) )
	{
		return qfalse;
	}
	if ( Com_TargetGame() == GAME_ALICE )
	{
		alice_entityState_t *ae = (alice_entityState_t *)state;
		if ( SV_FGame_CopyRawEntityStateEx( q3state.number, ae, (int)sizeof( *ae ) ) )
		{
			ae->pos = q3state.pos;
			ae->apos = q3state.apos;
			VectorCopy( q3state.origin, ae->netorigin );
			VectorCopy( q3state.origin, ae->origin );
			VectorCopy( q3state.origin2, ae->origin2 );
			VectorCopy( q3state.angles, ae->netangles );
			VectorCopy( q3state.angles, ae->angles );
			FCG_EulerToQuat( ae->angles, ae->quat );
		}
		return qtrue;
	}
	if ( SV_FGame_CopyRawEntityState( q3state.number, state ) )
	{
		state->pos = q3state.pos;
		state->apos = q3state.apos;
		VectorCopy( q3state.origin, state->netorigin );
		VectorCopy( q3state.origin, state->origin );
		VectorCopy( q3state.origin2, state->origin2 );
		VectorCopy( q3state.angles, state->netangles );
		VectorCopy( q3state.angles, state->angles );
		FCG_EulerToQuat( state->angles, state->quat );
	}
	else
	{
		FCG_ConvertEntityState( &q3state, state );
	}
	return qtrue;
}

/* -------------------------------------------------------------------------
 * Alias & TIKI stubs (logged / safe defaults for Step 2 bring-up)
 * ------------------------------------------------------------------------- */

static qboolean FCG_Alias_Add( const char *al, const char *n, const char *p )
{
	return TIKI_GlobalAlias_Add( al, n, p );
}
static const char *FCG_Alias_FindRandom( const char *al ) { return TIKI_GlobalAlias_FindRandom( al ); }
static void FCG_Alias_Dump( void ) { TIKI_GlobalAlias_Dump(); }
static void FCG_Alias_Clear( void ) { TIKI_GlobalAlias_Clear(); }

static int FCG_TIKI_GetHandle( qhandle_t handle )
{
	return re.TIKI_GetHandle ? re.TIKI_GetHandle( handle ) : -1;
}
static int FCG_NumAnims( int t ) { return TIKI_NumAnims( t ); }
static int FCG_NumSkins( int t ) { return TIKI_NumSkins( t ); }
static int FCG_NumSurfaces( int t ) { return TIKI_NumSurfaces( t ); }
static int FCG_NumTags( int t ) { return TIKI_NumTags( t ); }
static void FCG_CopyTikiCmd( const tiki_cmd_engine_t *src, fgame_tiki_cmd_t *dst )
{
	int i, j;
	switch ( Com_TargetGame() )
	{
	case GAME_ALICE:
	{
		alice_tiki_cmd_t *ac = (alice_tiki_cmd_t *)dst;
		ac->num_cmds = src->num_cmds;
		for ( i = 0; i < src->num_cmds; i++ )
		{
			int n = src->cmds[i].num_args;
			if ( n > ALICE_TIKI_CMD_MAX_ARGS ) n = ALICE_TIKI_CMD_MAX_ARGS;
			ac->cmds[i].num_args = n;
			for ( j = 0; j < n; j++ )
				ac->cmds[i].args[j] = src->cmds[i].args[j];
		}
		break;
	}
	case GAME_FAKK:
		dst->num_cmds = src->num_cmds;
		for ( i = 0; i < src->num_cmds; i++ )
		{
			int n = src->cmds[i].num_args;
			if ( n > FGAME_TIKI_CMD_MAX_ARGS ) n = FGAME_TIKI_CMD_MAX_ARGS;
			dst->cmds[i].num_args = n;
			for ( j = 0; j < n; j++ )
				dst->cmds[i].args[j] = src->cmds[i].args[j];
		}
		break;
	}
}

static qboolean FCG_InitCommands( int t, fgame_tiki_cmd_t *c )
{
	tiki_cmd_engine_t tmp;

	if ( !c ) return qfalse;
	c->num_cmds = 0;
	if ( !TIKI_InitCommands( t, qfalse, &tmp ) ) return qfalse;
	FCG_CopyTikiCmd( &tmp, c );
	return qtrue;
}
static void FCG_CalculateBounds( int t, float s, vec3_t mins, vec3_t maxs )
{
	TIKI_CalculateBounds( t, s, mins, maxs );
}
static void FCG_FlushAll( void )
{
	if ( re.TIKI_FlushAll ) re.TIKI_FlushAll();
}
static const char *FCG_TIKI_NameForNum( int t ) { return TIKI_NameForNum( t ); }

static const char *FCG_Anim_NameForNum( int t, int a ) { return TIKI_Anim_NameForNum( t, a ); }
static int FCG_Anim_NumForName( int t, const char *n ) { return TIKI_Anim_NumForName( t, n ); }
static int FCG_Anim_Random( int t, const char *n ) { return TIKI_Anim_Random( t, n ); }
static int FCG_Anim_NumFrames( int t, int a ) { return TIKI_Anim_NumFrames( t, a ); }
static float FCG_Anim_Time( int t, int a ) { return TIKI_Anim_Time( t, a ); }
static void FCG_Anim_Delta( int t, int a, vec3_t d ) { TIKI_Anim_Delta( t, a, d ); }
static int FCG_Anim_Flags( int t, int a ) { return TIKI_Anim_Flags( t, a ); }
static int FCG_Anim_CrossblendTime( int t, int a ) { return TIKI_Anim_CrossblendTime( t, a ); }
static qboolean FCG_Anim_HasCommands( int t, int a ) { return TIKI_Anim_HasCommands( t, a ); }

static qboolean FCG_Frame_Commands( int t, int a, int f, fgame_tiki_cmd_t *c )
{
	tiki_cmd_engine_t tmp;

	if ( !c ) return qfalse;
	c->num_cmds = 0;
	if ( !TIKI_Frame_Commands( t, a, f, qfalse, &tmp ) ) return qfalse;
	FCG_CopyTikiCmd( &tmp, c );
	return qtrue;
}
static void FCG_Frame_Delta( int t, int a, int f, vec3_t d ) { TIKI_Frame_Delta( t, a, f, d ); }
static float FCG_Frame_Time( int t, int a, int f ) { return TIKI_Frame_Time( t, a, f ); }
static void FCG_Frame_Bounds( int t, int a, int f, float s, vec3_t mins, vec3_t maxs )
{
	TIKI_Frame_Bounds( t, a, f, s, mins, maxs );
}
static float FCG_Frame_Radius( int t, int a, int f ) { return TIKI_Frame_Radius( t, a, f ); }

static int FCG_Surface_NameToNum( int t, const char *n ) { return TIKI_Surface_NameToNum( t, n ); }
static const char *FCG_Surface_NumToName( int t, int n ) { return TIKI_Surface_NumToName( t, n ); }
static int FCG_Surface_Flags( int t, int n ) { return TIKI_Surface_Flags( t, n ); }
static int FCG_Surface_NumSkins( int t, int n ) { return TIKI_Surface_NumSkins( t, n ); }

static int FCG_Tag_NumForName( int t, const char *n ) { return TIKI_Tag_NumForName( t, n ); }
static const char *FCG_Tag_NameForNum( int t, int n ) { return TIKI_Tag_NameForNum( t, n ); }
static orientation_t FCG_Tag_OrientationAlice( int t, int a, int f, int n, float s,
                                               const alice_bone_controller_t *ctrls )
{
	if ( ctrls )
	{
		int btags[FGAME_NUM_BONE_CTRLS];
		vec4_t bquats[FGAME_NUM_BONE_CTRLS];
		int k;
		for ( k = 0; k < FGAME_NUM_BONE_CTRLS; k++ )
		{
			btags[k] = ctrls[k].tag;
			bquats[k][0] = ctrls[k].quat[0];
			bquats[k][1] = ctrls[k].quat[1];
			bquats[k][2] = ctrls[k].quat[2];
			bquats[k][3] = ctrls[k].quat[3];
		}
		return TIKI_Tag_Orientation( t, a, f, n, s, btags, bquats );
	}
	return TIKI_Tag_Orientation( t, a, f, n, s, NULL, NULL );
}

static orientation_t FCG_Tag_OrientationExAlice( int t, int a, int f, int n, float s,
                                                 const alice_bone_controller_t *ctrls,
                                                 int ca, int cf, float cl, qboolean ul, qboolean ut,
                                                 int ta, int tf, int tca, int tcf, float tcl )
{
	if ( ctrls )
	{
		int btags[FGAME_NUM_BONE_CTRLS];
		vec4_t bquats[FGAME_NUM_BONE_CTRLS];
		int k;
		for ( k = 0; k < FGAME_NUM_BONE_CTRLS; k++ )
		{
			btags[k] = ctrls[k].tag;
			bquats[k][0] = ctrls[k].quat[0];
			bquats[k][1] = ctrls[k].quat[1];
			bquats[k][2] = ctrls[k].quat[2];
			bquats[k][3] = ctrls[k].quat[3];
		}
		return TIKI_Tag_OrientationEx( t, a, f, n, s, btags, bquats,
		                               ca, cf, cl, ul, ut, ta, tf, tca, tcf, tcl );
	}
	return TIKI_Tag_OrientationEx( t, a, f, n, s, NULL, NULL,
	                               ca, cf, cl, ul, ut, ta, tf, tca, tcf, tcl );
}

static orientation_t FCG_Tag_NamedOrientationAlice( int t, int a, int f, float s, const char *name,
                                                    const alice_bone_controller_t *ctrls )
{
	return FCG_Tag_OrientationAlice( t, a, f, TIKI_Tag_NumForName( t, name ), s, ctrls );
}

static orientation_t FCG_Tag_Orientation( int t, int a, int f, int n, float s, int *bt, vec4_t *bq )
{
	return TIKI_Tag_Orientation( t, a, f, n, s, bt, bq );
}
static orientation_t FCG_Tag_OrientationEx( int t, int a, int f, int n, float s, int *bt, vec4_t *bq,
                                            int ca, int cf, float cl, qboolean ul, qboolean ut,
                                            int ta, int tf, int tca, int tcf, float tcl )
{
	return TIKI_Tag_OrientationEx( t, a, f, n, s, bt, bq,
	                               ca, cf, cl, ul, ut, ta, tf, tca, tcf, tcl );
}
static orientation_t FCG_Tag_NamedOrientation( int t, int a, int f, float s, const char *tn, int *bt, vec4_t *bq )
{
	int tagnum = TIKI_Tag_NumForName( t, tn );
	return TIKI_Tag_Orientation( t, a, f, tagnum, s, bt, bq );
}
static orientation_t FCG_Tag_LerpedOrientation( int t, fcgame_refEntity_t *m, int n )
{
	if ( !m )
	{
		return TIKI_Tag_Orientation( t, 0, 0, n, 1.0f, NULL, NULL );
	}
	switch ( Com_TargetGame() )
	{
	case GAME_ALICE:
	{
		/* Alice refEntity_t has +4 B unknown08 before hModel..entityNumber, and
		 * 5 alice_bone_controller_t entries at +0x0f4. */
		const fcgame_refEntity_t *am = (const fcgame_refEntity_t *)( (const byte *)m + 4 );
		const alice_bone_controller_t *ctrls = (const alice_bone_controller_t *)( (const refEntity_t *)m )->controllers;
		float sc = ( am->scale > 0.0f ) ? am->scale : 1.0f;
		return FCG_Tag_OrientationExAlice( t, am->anim, am->frame, n, sc, ctrls,
		                                   am->crossblend_anim, am->crossblend_frame, am->crossblend_lerp,
		                                   am->uselegs, am->usetorso, am->torso_anim, am->torso_frame,
		                                   am->torso_crossblend_anim, am->torso_crossblend_frame, am->torso_crossblend_lerp );
	}
	case GAME_FAKK:
	default:
	{
		float sc = ( m->scale > 0.0f ) ? m->scale : 1.0f;
		return TIKI_Tag_OrientationEx( t, m->anim, m->frame, n, sc, m->bone_tag, m->bone_quat,
		                               m->crossblend_anim, m->crossblend_frame, m->crossblend_lerp,
		                               m->uselegs, m->usetorso, m->torso_anim, m->torso_frame,
		                               m->torso_crossblend_anim, m->torso_crossblend_frame, m->torso_crossblend_lerp );
	}
	}
}

static qboolean FCG_TIKI_Alias_Add( int t, const char *al, const char *n, const char *p )
{
	return TIKI_Alias_Add( t, al, n, p );
}
static const char *FCG_TIKI_Alias_FindRandom( int t, const char *al ) { return TIKI_Alias_FindRandom( t, al ); }
static void FCG_TIKI_Alias_Dump( int t ) { TIKI_Alias_Dump( t ); }
static void FCG_TIKI_Alias_Clear( int t ) { TIKI_Alias_Clear( t ); }
static const char *FCG_TIKI_Alias_FindDialog( int t, const char *al, int r, int e )
{
	return TIKI_Alias_FindDialog( t, al, r, e );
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
	s_fcgi.CM_MarkFragments = CM_BrushMarkFragments;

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
	s_fcgi.R_ClearScene = FCG_R_ClearScene;
	s_fcgi.R_RenderScene = FCG_R_RenderScene;
	s_fcgi.R_LoadWorldMap = FCG_R_LoadWorldMap;
	s_fcgi.R_RegisterModel = re.RegisterModel;
	s_fcgi.R_RegisterSkin = re.RegisterSkin;
	s_fcgi.R_RegisterShader = re.RegisterShader;
	s_fcgi.R_RegisterShaderNoMip = re.RegisterShaderNoMip;
	s_fcgi.R_AddRefEntityToScene = FCG_R_AddRefEntityToScene;
	s_fcgi.R_AddRefSpriteToScene = FCG_R_AddRefSpriteToScene;
	s_fcgi.R_AddLightToScene = FCG_R_AddLightToScene;
	s_fcgi.R_AddPolyToScene = re.AddPolyToScene;
	s_fcgi.R_SetColor = FCG_R_SetColor;
	s_fcgi.R_DrawStretchPic = FCG_R_DrawStretchPic;
	s_fcgi.R_GetRenderEntity = FCG_R_GetRenderEntity;
	s_fcgi.R_ModelBounds = FCG_R_ModelBounds;
	s_fcgi.R_ModelRadius = FCG_R_ModelRadius;
	s_fcgi.R_Noise = re.NoiseGet4f;
	s_fcgi.R_DebugLine = re.DebugLine;
	s_fcgi.R_SwipeBegin = re.SwipeBegin;
	s_fcgi.R_SwipePoint = re.SwipePoint;
	s_fcgi.R_SwipeEnd = re.SwipeEnd;
	s_fcgi.R_GetShaderWidth = FCG_R_GetShaderWidth;
	s_fcgi.R_GetShaderHeight = FCG_R_GetShaderHeight;
	s_fcgi.R_DrawBox = FCG_R_DrawBox;

	s_fcgi.GetGameState = FCG_GetGameState;
	s_fcgi.GetSnapshot = FCG_GetSnapshot;
	s_fcgi.GetCurrentSnapshotNumber = CL_GetCurrentSnapshotNumber;
	s_fcgi.GetGlconfig = FCG_GetGlconfig;
	s_fcgi.GetParseEntityState = FCG_GetParseEntityState;
	s_fcgi.GetCurrentCmdNumber = CL_GetCurrentCmdNumber;
	s_fcgi.GetUserCmd = FCG_GetUserCmd;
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

	/* Alice 0x1F4-byte clientGameImport_t: fcgame_import_t + GetSharedData at +0x1F0,
	 * with Alice single-pointer bone_controller_t* Tag_Orientation callbacks. */
	s_acgi.base = s_fcgi;
	s_acgi.base.Tag_Orientation = (orientation_t (*)( int, int, int, int, float, int *, vec4_t * ))FCG_Tag_OrientationAlice;
	s_acgi.base.Tag_OrientationEx = (orientation_t (*)( int, int, int, int, float, int *, vec4_t *, int, int, float, qboolean, qboolean, int, int, int, int, float ))FCG_Tag_OrientationExAlice;
	s_acgi.base.Tag_NamedOrientation = (orientation_t (*)( int, int, int, float, const char *, int *, vec4_t * ))FCG_Tag_NamedOrientationAlice;
	/* Alice's cgame gets the engine's mark fragments, in the renderer's
	   24-byte layout (ref: 3a314051) */
	s_acgi.base.CM_MarkFragments = (int ( * )( int, const vec3_t *, const vec3_t, int, vec3_t, int, markFragment_t * ))CM_MarkFragments;
	s_acgi.GetSharedData = SV_FGame_GetAliceSharedData;
}

/* -------------------------------------------------------------------------
 * Lifecycle
 * ------------------------------------------------------------------------- */

qboolean CL_FCGame_Active( void )
{
	return s_fcge != NULL;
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
	gamedirs[2] = Com_BaseGame();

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
	cl.cgameSensitivity = 1.0f;
	s_fcge->CG_Init( Com_TargetGame() == GAME_ALICE ? (fcgame_import_t *)&s_acgi : &s_fcgi,
	                 clc.serverMessageSequence, clc.lastExecutedServerCommand );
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
		cl.cgameSensitivity = 1.0f;
		s_fcge->CG_DrawActiveFrame( cl.serverTime, stereo, clc.demoplaying );
	}
}

void CL_FCGame_Draw2D( void )
{
	if ( s_fcge && s_fcge->CG_Draw2D )
	{
		s_fcge->CG_Draw2D();
	}
}

void CL_FCGame_DumpStats( void )
{
	Com_Printf( "CGAME: lastSnapEnts=%d lastAddRefEnts=%d (withModel=%d) vieworg=(%.1f %.1f %.1f)\n",
	            s_fcg_lastSnapEnts, s_fcg_lastAddEnts, s_fcg_lastAddWithModel,
	            s_fcg_lastRefdef.vieworg[0], s_fcg_lastRefdef.vieworg[1], s_fcg_lastRefdef.vieworg[2] );
	Com_Printf( "CGAME REFDEF: rect=(%d %d %d %d) fov=(%.1f %.1f) rdflags=0x%x farplane=(%.1f cull=%d) axis0=(%.2f %.2f %.2f)\n",
	            s_fcg_lastRefdef.x, s_fcg_lastRefdef.y, s_fcg_lastRefdef.width, s_fcg_lastRefdef.height,
	            s_fcg_lastRefdef.fov_x, s_fcg_lastRefdef.fov_y, s_fcg_lastRefdef.rdflags,
	            s_fcg_lastRefdef.farplane_distance, s_fcg_lastRefdef.farplane_cull,
	            s_fcg_lastRefdef.viewaxis[0][0], s_fcg_lastRefdef.viewaxis[0][1], s_fcg_lastRefdef.viewaxis[0][2] );
	Com_Printf( "CGAME SKY: sky_portal=%d sky_alpha=%.2f sky_org=(%.1f %.1f %.1f) sky_axis0=(%.2f %.2f %.2f)\n",
	            s_fcg_lastRefdef.sky_portal, s_fcg_lastRefdef.sky_alpha,
	            s_fcg_lastRefdef.sky_origin[0], s_fcg_lastRefdef.sky_origin[1], s_fcg_lastRefdef.sky_origin[2],
	            s_fcg_lastRefdef.sky_axis[0][0], s_fcg_lastRefdef.sky_axis[0][1], s_fcg_lastRefdef.sky_axis[0][2] );
}
