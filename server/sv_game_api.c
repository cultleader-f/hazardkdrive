/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

/*
 * sv_game_api.c -- Native GetGameApi (FAKK2 / Alice) server bridge.
 * The only game the server runs: FAKK2's or Alice's, as com_game chose.
 */

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

#include <stdarg.h>
#include "server.h"
#include "g_public.h"
#include "../qcommon/tiki.h"
#include "../client/snd_public.h"

static game_import_t s_fgi;
static alice_game_import_t s_agi;
static game_export_t *s_fge = NULL;
static byte s_aliceSharedData[60];
static char *s_fgameExtraCS[ALICE_MAX_CONFIGSTRINGS - MAX_CONFIGSTRINGS];
static int s_lastCmdTime[MAX_CLIENTS];
static int s_lastGatheredCount = 0;
static byte s_isSkyEntity[MAX_GENTITIES];
static char s_pendingPersistant[MAX_QPATH];
static char s_pendingLoadLevel[MAX_QPATH];
static char s_pendingLoadPortals[MAX_QPATH];
static int  s_pendingLoadTime = 0;

#define FGAME_PS_HIST_CLIENTS 8
#define FGAME_PS_HIST_SIZE    32
typedef struct
{
	int                 serverTime;
	qboolean            valid;
	fakk_playerState_t ps;
} ps_hist_t;
static ps_hist_t s_psHist[FGAME_PS_HIST_CLIENTS][FGAME_PS_HIST_SIZE];
static int             s_psHistWrite[FGAME_PS_HIST_CLIENTS];
extern void CL_FCGame_DumpStats( void );
extern void CL_UI_WidgetPrint( const char *widget, const char *text );
static int FG_ModelIndex( const char *name );
qboolean SV_FGame_GetSkyOrigin( vec3_t origin, vec3_t axis[3] );
static void FGT_NoteSound( const char *sound_name );
static void FGT_NoteWidget( const char *widget, const char *text );
static void FGT_NoteConfigstring( int index, const char *val );
static void SV_FGame_ReadPortals( const char *path );
static void FGT_AliasesChangedByGame( void );

static void SV_FGame_ConvertUserCmd( int clientNum, const usercmd_t *src, fakk_usercmd_t *dst )
{
	int msec = 50;

	Com_Memset( dst, 0, sizeof( *dst ) );
	if ( !src )
	{
		return;
	}
	if ( clientNum >= 0 && clientNum < MAX_CLIENTS )
	{
		if ( s_lastCmdTime[clientNum] > 0 && src->serverTime > s_lastCmdTime[clientNum] )
		{
			msec = src->serverTime - s_lastCmdTime[clientNum];
			if ( msec < 1 ) msec = 1;
			if ( msec > 200 ) msec = 200;
		}
		s_lastCmdTime[clientNum] = src->serverTime;
	}
	dst->serverTime = src->serverTime;
	dst->msec = (byte)msec;
	{
		byte fb = 0;
		if ( src->buttons & BUTTON_ATTACK ) fb |= ( 1 << 0 );       /* BUTTON_ATTACKRIGHT */
		if ( src->buttons & BUTTON_AFFIRMATIVE ) fb |= ( 1 << 1 );  /* BUTTON_ATTACKLEFT (+attackleft) */
		if ( src->buttons & BUTTON_NEGATIVE ) fb |= ( 1 << 2 );     /* BUTTON_SNEAK (+sneak) */
		if ( !( src->buttons & BUTTON_WALKING ) ) fb |= ( 1 << 3 ); /* BUTTON_RUN (Q3A runs unless walking) */
		if ( src->buttons & BUTTON_GETFLAG ) fb |= ( 1 << 4 );      /* BUTTON_HOLSTERWEAPON (+holsterweapon) */
		if ( src->buttons & BUTTON_USE_HOLDABLE ) fb |= ( 1 << 5 ); /* BUTTON_USE (+use) */
		if ( src->buttons & BUTTON_TALK ) fb |= ( 1 << 6 );         /* BUTTON_TALK */
		if ( src->buttons & BUTTON_ANY ) fb |= ( 1 << 7 );          /* BUTTON_ANY */
		dst->buttons = fb;
	}
	dst->weapon = src->weapon;
	dst->angles[0] = (short)src->angles[0];
	dst->angles[1] = (short)src->angles[1];
	dst->angles[2] = (short)src->angles[2];
	dst->forwardmove = src->forwardmove;
	dst->rightmove = src->rightmove;
	dst->upmove = src->upmove;
}

#ifdef _WIN32
static void *s_fgameDll = NULL;
#else
static void *s_fgameDll = NULL;
#endif
static char s_fgameDllPath[MAX_OSPATH]; /* file the fgame DLL was loaded from (snapshot header) */

static debugline_t *s_fgameDebugLines = NULL;
static int s_fgameNumDebugLines = 0;

/* -------------------------------------------------------------------------
 * Helpers
 * ------------------------------------------------------------------------- */

gentity_t *SV_FGame_GentityNum( int num )
{
	if ( !s_fge || !s_fge->gentities || num < 0 || num >= s_fge->max_entities )
	{
		return NULL;
	}
	return (gentity_t *)( (byte *)s_fge->gentities + s_fge->gentitySize * num );
}

void *SV_FGame_GetAliceSharedData( void )
{
	return s_aliceSharedData;
}

static gentity_tail_t *FG_EntTail( gentity_t *ent )
{
	return (gentity_tail_t *)( (byte *)ent + ( Com_TargetGame() == GAME_ALICE ? ALICE_ENTITYSTATE_SIZE : FGAME_ENTITYSTATE_SIZE ) );
}

static const gentity_tail_t *FG_EntTailConst( const gentity_t *ent )
{
	return (const gentity_tail_t *)( (const byte *)ent + ( Com_TargetGame() == GAME_ALICE ? ALICE_ENTITYSTATE_SIZE : FGAME_ENTITYSTATE_SIZE ) );
}

/* The client's player state: through its entity, else the LocateGameData array. */
static fakk_playerState_t *FG_ClientPS( int clientNum )
{
	gentity_t *ent = SV_FGame_GentityNum( clientNum );

	if ( ent && FG_EntTail( ent )->client )
	{
		return FG_EntTail( ent )->client;
	}
	if ( sv.gameClients && sv.gameClientSize > 0 && clientNum >= 0 && clientNum < sv_maxclients->integer )
	{
		return (fakk_playerState_t *)( (byte *)sv.gameClients + sv.gameClientSize * clientNum );
	}
	return NULL;
}

static int *FG_EntSolidPtr( gentity_t *ent )
{
	return Com_TargetGame() == GAME_ALICE ? &( (alice_entityState_t *)&ent->s )->solid : &ent->s.solid;
}

static int *FG_EntRenderfxPtr( gentity_t *ent )
{
	return Com_TargetGame() == GAME_ALICE ? &( (alice_entityState_t *)&ent->s )->renderfx : &ent->s.renderfx;
}

/* The entity this one is attached to: s.parent, else bindparent; ENTITYNUM_NONE
 * when neither is set (ref: 8e3b5d20). */
static int FG_EntParentNum( gentity_t *ent )
{
	int parent, bindparent;

	if ( Com_TargetGame() == GAME_ALICE )
	{
		const alice_entityState_t *as = (const alice_entityState_t *)&ent->s;
		parent = as->parent;
		bindparent = as->bindparent;
	}
	else
	{
		parent = ent->s.parent;
		bindparent = ent->s.bindparent;
	}
	return parent != ENTITYNUM_NONE ? parent : bindparent;
}

/* The entity is attached to one that is not sent (SVF_NOCLIENT) or not drawn
 * (RF_DONTDRAW): the original snapshot code leaves such an entity out. */
static qboolean FG_ParentHidden( gentity_t *ent )
{
	gentity_t *parent;
	int parentNum = FG_EntParentNum( ent );

	if ( parentNum == ENTITYNUM_NONE )
	{
		return qfalse;
	}
	parent = SV_FGame_GentityNum( parentNum );
	if ( !parent )
	{
		return qfalse;
	}
	return ( FG_EntTail( parent )->svFlags & FGAME_SVF_NOCLIENT ) || ( *FG_EntRenderfxPtr( parent ) & FGAME_RF_DONTDRAW );
}

static void SV_FGame_ClearExtraConfigstrings( void )
{
	int i;
	for ( i = 0; i < ( ALICE_MAX_CONFIGSTRINGS - MAX_CONFIGSTRINGS ); i++ )
	{
		if ( s_fgameExtraCS[i] )
		{
			Z_Free( s_fgameExtraCS[i] );
			s_fgameExtraCS[i] = NULL;
		}
	}
}

const char *SV_FGame_GetConfigstringByIndex( int index )
{
	if ( index < 0 )
	{
		return "";
	}
	if ( index < MAX_CONFIGSTRINGS )
	{
		return sv.configstrings[index] ? sv.configstrings[index] : "";
	}
	if ( index < ALICE_MAX_CONFIGSTRINGS )
	{
		const char *s = s_fgameExtraCS[index - MAX_CONFIGSTRINGS];
		return s ? s : "";
	}
	return "";
}

static void FG_SetConfigstring( int index, const char *val )
{
	if ( index < 0 )
	{
		return;
	}
	FGT_NoteConfigstring( index, val );
	if ( index < MAX_CONFIGSTRINGS )
	{
		SV_SetConfigstring( index, val ? val : "" );
		return;
	}
	if ( index < ALICE_MAX_CONFIGSTRINGS )
	{
		int slot = index - MAX_CONFIGSTRINGS;
		if ( s_fgameExtraCS[slot] )
		{
			Z_Free( s_fgameExtraCS[slot] );
		}
		s_fgameExtraCS[slot] = CopyString( val ? val : "" );
	}
}

int SV_FGame_NumForGentity( const gentity_t *ent )
{
	if ( !s_fge || !s_fge->gentities || !ent || s_fge->gentitySize <= 0 )
	{
		return -1;
	}
	return (int)( ( (const byte *)ent - (const byte *)s_fge->gentities ) / s_fge->gentitySize );
}

static int SV_FGame_FindConfigstringIndex( const char *name, int start, int max )
{
	int i;
	int maxCS = Com_TargetGame() == GAME_ALICE ? ALICE_MAX_CONFIGSTRINGS : MAX_CONFIGSTRINGS;

	if ( !name || !name[0] )
	{
		return 0;
	}
	for ( i = 1; i < max && ( start + i ) < maxCS; i++ )
	{
		const char *cur = SV_FGame_GetConfigstringByIndex( start + i );
		if ( !cur || !cur[0] )
		{
			FG_SetConfigstring( start + i, name );
			return i;
		}
		if ( !strcmp( cur, name ) )
		{
			return i;
		}
	}
	Com_Printf( "SV_FGame_FindConfigstringIndex: overflow for '%s'\n", name );
	return 0;
}

/* -------------------------------------------------------------------------
 * game_import_t callbacks
 * ------------------------------------------------------------------------- */

static void FG_Printf( const char *fmt, ... )
{
	va_list argptr;
	char msg[4096];

	va_start( argptr, fmt );
	Q_vsnprintf( msg, sizeof( msg ), fmt, argptr );
	va_end( argptr );
	Com_Printf( "%s", msg );
}

static void FG_DPrintf( const char *fmt, ... )
{
	va_list argptr;
	char msg[4096];

	va_start( argptr, fmt );
	Q_vsnprintf( msg, sizeof( msg ), fmt, argptr );
	va_end( argptr );
	Com_DPrintf( "%s", msg );
}

static void FG_Error( int errorLevel, const char *fmt, ... )
{
	va_list argptr;
	char msg[4096];

	va_start( argptr, fmt );
	Q_vsnprintf( msg, sizeof( msg ), fmt, argptr );
	va_end( argptr );
	Com_Error( errorLevel, "%s", msg );
}

static void *FG_Malloc( int size )
{
	return Z_Malloc( size );
}

static void FG_Free( void *block )
{
	Z_Free( block );
}

static cvar_t *FG_Cvar( const char *var_name, const char *value, int flags )
{
	return Cvar_Get( var_name, value ? value : "", flags );
}

static int FG_Argc( void )
{
	return Cmd_Argc();
}

static char *FG_Argv( int n )
{
	return Cmd_Argv( n );
}

static const char *FG_Args( void )
{
	return Cmd_Args();
}

static void FG_AddCommand( const char *cmd )
{
	Cmd_AddCommand( cmd, NULL );
}

static int FG_FS_ReadFile( const char *name, void **buf, qboolean quiet )
{
	(void)quiet;
	return FS_ReadFile( name, buf );
}

static fileHandle_t FG_FS_FOpenFileAppend( const char *filename )
{
	fileHandle_t f = 0;
	FS_FOpenFileByMode( filename, &f, FS_APPEND );
	return f;
}

static char *FG_FS_PrepFileWrite( const char *filename )
{
	static char path[MAX_OSPATH];
	const char *gamedir = Cvar_VariableString( "fs_game" );

	if ( !gamedir || !gamedir[0] )
	{
		gamedir = Cvar_VariableString( "fs_basegame" );
	}
	if ( !gamedir || !gamedir[0] )
	{
		gamedir = Com_BaseGame();
	}
	Com_sprintf( path, sizeof( path ), "%s/%s/%s",
	             Cvar_VariableString( "fs_homepath" ), gamedir, filename ? filename : "" );
	return path;
}

static const char *FG_GetArchiveFileName( const char *filename, const char *extension )
{
	static char name[MAX_QPATH];
	Com_sprintf( name, sizeof( name ), "save/%s%s", filename ? filename : "", extension ? extension : "" );
	return name;
}

static void FG_SendConsoleCommand( const char *text )
{
	Cbuf_ExecuteText( EXEC_APPEND, text );
}

static void FG_DebugGraph( float value, int color )
{
	(void)value;
	(void)color;
}

static void FG_SendServerCommand( int clientnum, const char *fmt, ... )
{
	va_list argptr;
	char msg[4096];

	va_start( argptr, fmt );
	Q_vsnprintf( msg, sizeof( msg ), fmt, argptr );
	va_end( argptr );
	SV_GameSendServerCommand( clientnum, msg );
}

static char *FG_GetConfigstring( int index )
{
	return (char *)SV_FGame_GetConfigstringByIndex( index );
}

static int FG_AreaEntities( vec3_t mins, vec3_t maxs, int *list, int maxcount );
static void FG_LinkEntity( gentity_t *ent );

static void FG_SetBrushModel( gentity_t *ent, const char *name )
{
	clipHandle_t h;
	vec3_t mins, maxs;
	gentity_tail_t *tail;

	if ( !ent || !name )
	{
		return;
	}
	if ( name[0] != '*' )
	{
		Com_Error( ERR_DROP, "FG_SetBrushModel: %s isn't a brush model", name );
		return;
	}
	tail = FG_EntTail( ent );
	ent->s.modelindex = FG_ModelIndex( name );
	*FG_EntSolidPtr( ent ) = SOLID_BMODEL;
	h = CM_InlineModel( atoi( name + 1 ) );
	CM_ModelBounds( h, mins, maxs );
	VectorCopy( mins, tail->mins );
	VectorCopy( maxs, tail->maxs );
	tail->bmodel = qtrue;
	if ( !tail->contents )
	{
		tail->contents = -1;
	}
	/* A loaded game links its entities before it sets their models, so without
	 * bmodel and with the bounds not turned: Julie fell through the rotated
	 * platforms she was saved on (ref: 9a41c6e8). */
	FG_LinkEntity( ent );
}

static clipHandle_t FG_ClipHandleForEntity( const gentity_t *ent )
{
	const gentity_tail_t *tail = FG_EntTailConst( ent );
	if ( tail->bmodel )
	{
		const char *mname = ( ent->s.modelindex > 0 )
		                    ? SV_FGame_GetConfigstringByIndex( FGAME_CS_MODELS + ent->s.modelindex ) : NULL;
		int inlineIdx = ( mname && mname[0] == '*' ) ? atoi( mname + 1 ) : ent->s.modelindex;
		return CM_InlineModel( inlineIdx );
	}
	return CM_TempBoxModel( tail->mins, tail->maxs, qfalse );
}

static void FG_Trace( fakk_trace_t *result, const vec3_t start, const vec3_t mins, const vec3_t maxs,
                      const vec3_t end, int passEntityNum, int contentmask, qboolean cylinder )
{
	trace_t best, tr;
	vec3_t boxmins, boxmaxs;
	int touchlist[MAX_GENTITIES];
	int i, num, passOwnerNum = -1;

	if ( !mins )
	{
		mins = vec3_origin;
	}
	if ( !maxs )
	{
		maxs = vec3_origin;
	}

	/* Clip against world first */
	CM_BoxTrace( &best, start, end, (float *)mins, (float *)maxs, 0, contentmask, cylinder );
	best.entityNum = ( best.fraction < 1.0f || best.startsolid || best.allsolid )
	                 ? ENTITYNUM_WORLD : ENTITYNUM_NONE;

	/* Clip against solid/matching linked entities if not immediately blocked by world */
	if ( best.fraction > 0.0f && !best.allsolid && s_fge && s_fge->gentities )
	{
		for ( i = 0; i < 3; i++ )
		{
			if ( end[i] > start[i] )
			{
				boxmins[i] = start[i] + mins[i] - 1.0f;
				boxmaxs[i] = end[i] + maxs[i] + 1.0f;
			}
			else
			{
				boxmins[i] = end[i] + mins[i] - 1.0f;
				boxmaxs[i] = start[i] + maxs[i] + 1.0f;
			}
		}

		num = FG_AreaEntities( boxmins, boxmaxs, touchlist, MAX_GENTITIES );

		if ( passEntityNum >= 0 && passEntityNum < ENTITYNUM_MAX_NORMAL )
		{
			gentity_t *passEnt = SV_FGame_GentityNum( passEntityNum );
			if ( passEnt && FG_EntTail( passEnt )->ownerNum != ENTITYNUM_NONE )
			{
				passOwnerNum = FG_EntTail( passEnt )->ownerNum;
			}
		}

		for ( i = 0; i < num; i++ )
		{
			int touchNum = touchlist[i];
			gentity_t *touch;
			gentity_tail_t *touchTail;
			clipHandle_t h;
			const float *angles;
			int brushMask;

			if ( best.allsolid )
			{
				break;
			}
			touch = SV_FGame_GentityNum( touchNum );
			if ( !touch )
			{
				continue;
			}
			touchTail = FG_EntTail( touch );
			if ( passEntityNum != ENTITYNUM_NONE )
			{
				if ( touchNum == passEntityNum )
				{
					continue;
				}
				if ( touchTail->ownerNum == passEntityNum )
				{
					continue;
				}
				if ( passOwnerNum >= 0 && ( touchNum == passOwnerNum || touchTail->ownerNum == passOwnerNum ) )
				{
					continue;
				}
			}
			if ( touchTail->solid == FGAME_SOLID_NOT || touchTail->solid == FGAME_SOLID_TRIGGER )
			{
				continue;
			}
			if ( !( contentmask & touchTail->contents ) )
			{
				continue;
			}

			h = FG_ClipHandleForEntity( touch );
			angles = touchTail->bmodel ? touchTail->currentAngles : vec3_origin;
			/* CM_TempBoxModel's box_brush has CONTENTS_BODY; since we already
			 * filtered by (contentmask & touchTail->contents), pass CONTENTS_BODY
			 * for non-bmodels so MASK_SOLID / CONTENTS_TRIGGER etc. still hit. */
			brushMask = touchTail->bmodel ? contentmask : CONTENTS_BODY;

			CM_TransformedBoxTrace( &tr, start, end, (float *)mins, (float *)maxs,
			                        h, brushMask, touchTail->currentOrigin, angles, cylinder );
			if ( !touchTail->bmodel && ( tr.fraction < 1.0f || tr.startsolid || tr.allsolid ) )
			{
				tr.contents = touchTail->contents;
			}

			if ( tr.allsolid )
			{
				best.allsolid = qtrue;
				tr.entityNum = touchNum;
			}
			else if ( tr.startsolid )
			{
				best.startsolid = qtrue;
				tr.entityNum = touchNum;
			}

			if ( tr.fraction < best.fraction )
			{
				qboolean oldStart = best.startsolid;
				tr.entityNum = touchNum;
				best = tr;
				best.startsolid |= oldStart;
			}
		}
	}

	Com_Memcpy( result, &best, sizeof( best ) );
	result->ent = ( best.entityNum >= 0 && best.entityNum < ENTITYNUM_NONE )
	              ? SV_FGame_GentityNum( best.entityNum ) : NULL;
}

static int FG_PointContents( const vec3_t point, int passEntityNum )
{
	int contents, i, num;
	int touch[MAX_GENTITIES];
	vec3_t p;

	contents = CM_PointContents( point, 0 );
	if ( !s_fge || !s_fge->gentities )
	{
		return contents;
	}

	VectorCopy( point, p );
	num = FG_AreaEntities( p, p, touch, MAX_GENTITIES );
	for ( i = 0; i < num; i++ )
	{
		gentity_t *hit;
		gentity_tail_t *hitTail;
		clipHandle_t h;
		const float *angles;
		int c2;

		if ( touch[i] == passEntityNum )
		{
			continue;
		}
		hit = SV_FGame_GentityNum( touch[i] );
		if ( !hit )
		{
			continue;
		}
		hitTail = FG_EntTail( hit );
		if ( hitTail->solid == FGAME_SOLID_NOT || hitTail->solid == FGAME_SOLID_TRIGGER || !hitTail->contents )
		{
			continue;
		}
		h = FG_ClipHandleForEntity( hit );
		angles = hitTail->bmodel ? hitTail->currentAngles : vec3_origin;
		c2 = CM_TransformedPointContents( point, h, hitTail->currentOrigin, angles );
		if ( c2 )
		{
			contents |= hitTail->bmodel ? c2 : hitTail->contents;
		}
	}
	return contents;
}

static int FG_PointBrushNum( const vec3_t point, int passEntityNum )
{
	(void)point;
	(void)passEntityNum;
	return -1;
}

static qboolean FG_InPVS( vec3_t p1, vec3_t p2 )
{
	return SV_inPVS( p1, p2 );
}

static qboolean FG_InPVSIgnorePortals( vec3_t p1, vec3_t p2 )
{
	return SV_inPVSIgnorePortals( p1, p2 );
}

static void FG_AdjustAreaPortalState( gentity_t *ent, qboolean open )
{
	if ( !ent || !s_fge )
	{
		return;
	}
	svEntity_t *svEnt = &sv.svEntities[ent->s.number];
	if ( svEnt->areanum2 == -1 )
	{
		return;
	}
	CM_AdjustAreaPortalState( svEnt->areanum, svEnt->areanum2, open );
}

/* The box around mins/maxs once they are turned by angles. */
static void FG_RotatedBounds( const vec3_t angles, const vec3_t mins, const vec3_t maxs, vec3_t outmins, vec3_t outmaxs )
{
	vec3_t axis[3], corner;
	float x, y, z;
	int i, j;

	AnglesToAxis( angles, axis );
	ClearBounds( outmins, outmaxs );
	for ( i = 0; i < 8; i++ )
	{
		x = ( i & 1 ) ? maxs[0] : mins[0];
		y = ( i & 2 ) ? maxs[1] : mins[1];
		z = ( i & 4 ) ? maxs[2] : mins[2];
		for ( j = 0; j < 3; j++ )
		{
			corner[j] = x * axis[0][j] + y * axis[1][j] + z * axis[2][j];
		}
		AddPointToBounds( corner, outmins, outmaxs );
	}
}

static void FG_LinkEntity( gentity_t *ent )
{
	svEntity_t *svEnt;
	int leafs[MAX_ENT_CLUSTERS * 4];
	int num_leafs, lastLeaf, i, j, area;
	vec3_t mins, maxs;
	gentity_tail_t *tail;

	if ( !ent )
	{
		return;
	}
	tail = FG_EntTail( ent );
	if ( tail->bmodel )
	{
		*FG_EntSolidPtr( ent ) = SOLID_BMODEL;
		/* Rotate the bounds, as the original does. Q3's radius around the origin
		 * is far too big for a bmodel without an origin brush: swamp2's falling
		 * log got a 3300 unit box, and a claw stuck in the ground far away
		 * blocked its move for good. */
		if ( tail->currentAngles[0] || tail->currentAngles[1] || tail->currentAngles[2] )
		{
			FG_RotatedBounds( tail->currentAngles, tail->mins, tail->maxs, mins, maxs );
			VectorAdd( tail->currentOrigin, mins, tail->absmin );
			VectorAdd( tail->currentOrigin, maxs, tail->absmax );
		}
		else
		{
			VectorAdd( tail->currentOrigin, tail->mins, tail->absmin );
			VectorAdd( tail->currentOrigin, tail->maxs, tail->absmax );
		}
	}
	else
	{
		VectorAdd( tail->currentOrigin, tail->mins, tail->absmin );
		VectorAdd( tail->currentOrigin, tail->maxs, tail->absmax );
	}

	/* Pad absmin/absmax by 1 unit so entities on planes touch both sides */
	for ( i = 0; i < 3; i++ )
	{
		mins[i] = tail->absmin[i] - 1.0f;
		maxs[i] = tail->absmax[i] + 1.0f;
	}

	if ( ent->s.number >= 0 && ent->s.number < MAX_GENTITIES )
	{
		svEnt = &sv.svEntities[ent->s.number];
		svEnt->numClusters = 0;
		svEnt->lastCluster = 0;
		svEnt->areanum = -1;
		svEnt->areanum2 = -1;

		num_leafs = CM_BoxLeafnums( mins, maxs, leafs, (int)( sizeof( leafs ) / sizeof( leafs[0] ) ), &lastLeaf );
		for ( i = 0; i < num_leafs; i++ )
		{
			int cluster = CM_LeafCluster( leafs[i] );
			area = CM_LeafArea( leafs[i] );
			if ( area != -1 )
			{
				if ( svEnt->areanum != -1 && svEnt->areanum != area )
				{
					svEnt->areanum2 = area;
				}
				else
				{
					svEnt->areanum = area;
				}
			}
			if ( cluster != -1 )
			{
				for ( j = 0; j < svEnt->numClusters; j++ )
				{
					if ( svEnt->clusternums[j] == cluster )
					{
						break;
					}
				}
				if ( j == svEnt->numClusters )
				{
					if ( svEnt->numClusters < MAX_ENT_CLUSTERS )
					{
						svEnt->clusternums[svEnt->numClusters++] = cluster;
					}
					else
					{
						svEnt->numClusters = -1;
						svEnt->lastCluster = lastLeaf;
						break;
					}
				}
			}
		}
		tail->areanum = svEnt->areanum;
	}
	else
	{
		tail->areanum = CM_LeafArea( CM_PointLeafnum( tail->currentOrigin ) );
	}
	tail->linked = qtrue;
	tail->linkcount++;
}

static void FG_UnlinkEntity( gentity_t *ent )
{
	if ( ent )
	{
		FG_EntTail( ent )->linked = qfalse;
	}
}

static int FG_AreaEntities( vec3_t mins, vec3_t maxs, int *list, int maxcount )
{
	int i, limit, count = 0;

	if ( !s_fge || !s_fge->gentities || !mins || !maxs || !list || maxcount <= 0 )
	{
		return 0;
	}
	limit = s_fge->num_entities;
	if ( limit > MAX_GENTITIES )
	{
		limit = MAX_GENTITIES;
	}
	for ( i = 0; i < limit; i++ )
	{
		gentity_t *ent = SV_FGame_GentityNum( i );
		gentity_tail_t *tail;
		if ( !ent )
		{
			continue;
		}
		tail = FG_EntTail( ent );
		if ( !tail->inuse || !tail->linked )
		{
			continue;
		}
		if ( tail->absmin[0] > maxs[0] ||
		     tail->absmin[1] > maxs[1] ||
		     tail->absmin[2] > maxs[2] ||
		     tail->absmax[0] < mins[0] ||
		     tail->absmax[1] < mins[1] ||
		     tail->absmax[2] < mins[2] )
		{
			continue;
		}
		list[count++] = i;
		if ( count >= maxcount )
		{
			break;
		}
	}
	return count;
}

/* The solid brush model entities in a box, for Alice's mark fragments:
 * up to 30 entities in the box are looked at, as in the original
 * (ref: 3a314051). Gives each entity's number and collision model. */
int SV_FGame_MarkBrushEntities( vec3_t mins, vec3_t maxs, int *numbers, clipHandle_t *models, int max )
{
	int touch[30];
	int i, num, count = 0;

	num = FG_AreaEntities( mins, maxs, touch, 30 );
	for ( i = 0; i < num && count < max; i++ )
	{
		const gentity_t *ent = SV_FGame_GentityNum( touch[i] );
		const gentity_tail_t *tail;
		if ( !ent )
		{
			continue;
		}
		tail = FG_EntTailConst( ent );
		if ( !tail->contents || !tail->bmodel )
		{
			continue;
		}
		numbers[count] = ent->s.number;
		models[count] = FG_ClipHandleForEntity( ent );
		count++;
	}
	return count;
}

static void FG_ClipToEntity( fakk_trace_t *trace, const vec3_t start, const vec3_t mins, const vec3_t maxs,
                             const vec3_t end, int entityNum, int contentmask )
{
	gentity_t *ent = SV_FGame_GentityNum( entityNum );
	gentity_tail_t *tail = ent ? FG_EntTail( ent ) : NULL;
	clipHandle_t h;
	trace_t q3res;
	const float *angles;
	int brushMask;

	if ( !ent || tail->solid == FGAME_SOLID_NOT || tail->solid == FGAME_SOLID_TRIGGER ||
	     !( contentmask & tail->contents ) )
	{
		Com_Memset( trace, 0, sizeof( *trace ) );
		trace->fraction = 1.0f;
		trace->entityNum = ENTITYNUM_NONE;
		trace->ent = NULL;
		return;
	}
	h = FG_ClipHandleForEntity( ent );
	angles = tail->bmodel ? tail->currentAngles : vec3_origin;
	brushMask = tail->bmodel ? contentmask : CONTENTS_BODY;
	CM_TransformedBoxTrace( &q3res, start, end, (float *)( mins ? mins : vec3_origin ),
	                        (float *)( maxs ? maxs : vec3_origin ), h, brushMask,
	                        tail->currentOrigin, angles, qfalse );
	if ( q3res.fraction < 1.0f || q3res.startsolid || q3res.allsolid )
	{
		q3res.entityNum = entityNum;
		if ( !tail->bmodel )
		{
			q3res.contents = tail->contents;
		}
	}
	else
	{
		q3res.entityNum = ENTITYNUM_NONE;
	}
	Com_Memcpy( trace, &q3res, sizeof( q3res ) );
	trace->ent = ( q3res.entityNum == entityNum ) ? ent : NULL;
}

static int FG_ImageIndex( const char *name )
{
	int base = Com_TargetGame() == GAME_ALICE ? ALICE_CS_IMAGES : FGAME_CS_IMAGES;
	return SV_FGame_FindConfigstringIndex( name, base, FGAME_MAX_IMAGES );
}

static int FG_ItemIndex( const char *name )
{
	int base = Com_TargetGame() == GAME_ALICE ? ALICE_CS_ITEMS : FGAME_CS_ITEMS;
	return SV_FGame_FindConfigstringIndex( name, base, FGAME_MAX_ITEMS );
}

static int FG_SoundIndex( const char *name )
{
	int base = Com_TargetGame() == GAME_ALICE ? ALICE_CS_SOUNDS : FGAME_CS_SOUNDS;
	return SV_FGame_FindConfigstringIndex( name, base, MAX_SOUNDS );
}

static int FG_ModelIndex( const char *name )
{
	int maxModels = Com_TargetGame() == GAME_ALICE ? ALICE_MAX_MODELS : FGAME_MAX_MODELS;
	return SV_FGame_FindConfigstringIndex( name, FGAME_CS_MODELS, maxModels );
}

static void FG_SetLightStyle( int i, const char *data )
{
	int base = Com_TargetGame() == GAME_ALICE ? ALICE_CS_LIGHTSTYLES : FGAME_CS_LIGHTSTYLES;
	if ( i >= 0 && i < FGAME_MAX_LIGHTSTYLES )
	{
		FG_SetConfigstring( base + i, data ? data : "" );
	}
}

static const char *FG_GameDir( void )
{
	const char *gd = Cvar_VariableString( "fs_game" );
	if ( !gd || !gd[0] )
	{
		gd = Cvar_VariableString( "fs_basegame" );
	}
	return ( gd && gd[0] ) ? gd : Com_BaseGame();
}

static int FG_TikiHandle( int modelindex )
{
	const char *name;
	if ( modelindex <= 0 || ( FGAME_CS_MODELS + modelindex ) >= MAX_CONFIGSTRINGS )
	{
		return -1;
	}
	name = sv.configstrings[FGAME_CS_MODELS + modelindex];
	if ( !name || !name[0] || name[0] == '*' )
	{
		return -1;
	}
	return TIKI_RegisterTiki( name );
}

static qboolean FG_IsModel( int index )
{
	return TIKI_IsModel( FG_TikiHandle( index ) );
}

static void FG_SetModel( gentity_t *ent, const char *name )
{
	if ( !ent )
	{
		return;
	}
	if ( name && name[0] == '*' )
	{
		FG_SetBrushModel( ent, name );
		return;
	}
	ent->s.modelindex = FG_ModelIndex( name );
	/* Clear bmodel and leave mins/maxs alone: the game takes the entity's size
	 * from them right after setmodel; when they are zero it asks for the TIKI
	 * bounds itself (ref: dfde1775). */
	FG_EntTail( ent )->bmodel = qfalse;
	if ( name && strstr( name, ".tik" ) )
	{
		TIKI_RegisterTiki( name );
	}
}

static int FG_NumAnims( int modelindex ) { return TIKI_NumAnims( FG_TikiHandle( modelindex ) ); }
static int FG_NumSkins( int modelindex ) { return TIKI_NumSkins( FG_TikiHandle( modelindex ) ); }
static int FG_NumSurfaces( int modelindex ) { return TIKI_NumSurfaces( FG_TikiHandle( modelindex ) ); }
static int FG_NumTags( int modelindex ) { return TIKI_NumTags( FG_TikiHandle( modelindex ) ); }

static void FG_CopyTikiCmd( const tiki_cmd_engine_t *src, tiki_cmd_t *dst )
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

static qboolean FG_InitCommands( int modelindex, tiki_cmd_t *tiki_cmd )
{
	tiki_cmd_engine_t tmp;

	if ( !tiki_cmd ) return qfalse;
	tiki_cmd->num_cmds = 0;
	if ( !TIKI_InitCommands( FG_TikiHandle( modelindex ), qtrue, &tmp ) ) return qfalse;
	FG_CopyTikiCmd( &tmp, tiki_cmd );
	return qtrue;
}

static void FG_CalculateBounds( int modelindex, float scale, vec3_t mins, vec3_t maxs )
{
	TIKI_CalculateBounds( FG_TikiHandle( modelindex ), scale, mins, maxs );
}

static const char *FG_Anim_NameForNum( int m, int a ) { return TIKI_Anim_NameForNum( FG_TikiHandle( m ), a ); }
static int FG_Anim_NumForName( int m, const char *n ) { return TIKI_Anim_NumForName( FG_TikiHandle( m ), n ); }
/* The game's random TIKI picks draw from a server-owned generator, seeded with the game at Init:
   the CRT rand() is shared with the client, cgame and renderer, so recordings could not replay them. */
static unsigned int s_fgRandSeed = 1;

static int FG_Rand( void )
{
	s_fgRandSeed = s_fgRandSeed * 214013u + 2531011u;
	return (int)( ( s_fgRandSeed >> 16 ) & 0x7FFF );
}

static int FG_Anim_Random( int m, const char *n )
{
	int r;
	TIKI_SetRandSource( FG_Rand );
	r = TIKI_Anim_Random( FG_TikiHandle( m ), n );
	TIKI_SetRandSource( NULL );
	return r;
}
static int FG_Anim_NumFrames( int m, int a ) { return TIKI_Anim_NumFrames( FG_TikiHandle( m ), a ); }
static float FG_Anim_Time( int m, int a ) { return TIKI_Anim_Time( FG_TikiHandle( m ), a ); }
static void FG_Anim_Delta( int m, int a, vec3_t d ) { TIKI_Anim_Delta( FG_TikiHandle( m ), a, d ); }
static void FG_Anim_AbsoluteDelta( int m, int a, vec3_t d ) { TIKI_Anim_AbsoluteDelta( FG_TikiHandle( m ), a, d ); }
static int FG_Anim_Flags( int m, int a ) { return TIKI_Anim_Flags( FG_TikiHandle( m ), a ); }
static qboolean FG_Anim_HasCommands( int m, int a ) { return TIKI_Anim_HasCommands( FG_TikiHandle( m ), a, qtrue ); }

static qboolean FG_Frame_Commands( int m, int a, int f, tiki_cmd_t *c )
{
	tiki_cmd_engine_t tmp;

	if ( !c ) return qfalse;
	c->num_cmds = 0;
	if ( !TIKI_Frame_Commands( FG_TikiHandle( m ), a, f, qtrue, &tmp ) ) return qfalse;
	FG_CopyTikiCmd( &tmp, c );
	return qtrue;
}
static void FG_Frame_Delta( int m, int a, int f, vec3_t d ) { TIKI_Frame_Delta( FG_TikiHandle( m ), a, f, d ); }
static float FG_Frame_Time( int m, int a, int f ) { return TIKI_Frame_Time( FG_TikiHandle( m ), a, f ); }
static void FG_Frame_Bounds( int m, int a, int f, float s, vec3_t mins, vec3_t maxs )
{
	TIKI_Frame_Bounds( FG_TikiHandle( m ), a, f, s, mins, maxs );
}

static int FG_Surface_NameToNum( int m, const char *n ) { return TIKI_Surface_NameToNum( FG_TikiHandle( m ), n ); }
static const char *FG_Surface_NumToName( int m, int n ) { return TIKI_Surface_NumToName( FG_TikiHandle( m ), n ); }
static int FG_Surface_Flags( int m, int n ) { return TIKI_Surface_Flags( FG_TikiHandle( m ), n ); }
static int FG_Surface_NumSkins( int m, int n ) { return TIKI_Surface_NumSkins( FG_TikiHandle( m ), n ); }

static int FG_Tag_NumForName( int m, const char *n ) { return TIKI_Tag_NumForName( FG_TikiHandle( m ), n ); }
static const char *FG_Tag_NameForNum( int m, int n ) { return TIKI_Tag_NameForNum( FG_TikiHandle( m ), n ); }

static orientation_t FG_Tag_OrientationAlice( int m, int a, int f, int n, float s,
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
		return TIKI_Tag_Orientation( FG_TikiHandle( m ), a, f, n, s, btags, bquats );
	}
	return TIKI_Tag_Orientation( FG_TikiHandle( m ), a, f, n, s, NULL, NULL );
}

static orientation_t FG_Tag_OrientationExAlice( int m, int a, int f, int n, float s,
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
		return TIKI_Tag_OrientationEx( FG_TikiHandle( m ), a, f, n, s, btags, bquats,
		                               ca, cf, cl, ul, ut, ta, tf, tca, tcf, tcl );
	}
	return TIKI_Tag_OrientationEx( FG_TikiHandle( m ), a, f, n, s, NULL, NULL,
	                               ca, cf, cl, ul, ut, ta, tf, tca, tcf, tcl );
}

static orientation_t FG_Tag_Orientation( int m, int a, int f, int n, float s, int *bt, vec4_t *bq )
{
	return TIKI_Tag_Orientation( FG_TikiHandle( m ), a, f, n, s, bt, bq );
}

static orientation_t FG_Tag_OrientationEx( int m, int a, int f, int n, float s, int *bt, vec4_t *bq,
                                           int ca, int cf, float cl, qboolean ul, qboolean ut,
                                           int ta, int tf, int tca, int tcf, float tcl )
{
	return TIKI_Tag_OrientationEx( FG_TikiHandle( m ), a, f, n, s, bt, bq,
	                               ca, cf, cl, ul, ut, ta, tf, tca, tcf, tcl );
}

/* --- Alias & Sound --- */

static qboolean FG_Alias_Add( int m, const char *al, const char *n, const char *p )
{
	return TIKI_Alias_Add( FG_TikiHandle( m ), al, n, p );
}
static const char *FG_Alias_FindRandom( int m, const char *al )
{
	const char *s;
	TIKI_SetRandSource( FG_Rand );
	s = TIKI_Alias_FindRandom( FG_TikiHandle( m ), al );
	TIKI_SetRandSource( NULL );
	return s;
}
static void FG_Alias_Dump( int m ) { TIKI_Alias_Dump( FG_TikiHandle( m ) ); }
static void FG_Alias_Clear( int m ) { TIKI_Alias_Clear( FG_TikiHandle( m ) ); }
static const char *FG_Alias_FindDialog( int m, const char *al, int r, int e )
{
	const char *s;
	TIKI_SetRandSource( FG_Rand );
	s = TIKI_Alias_FindDialog( FG_TikiHandle( m ), al, r, e );
	TIKI_SetRandSource( NULL );
	return s;
}
static void *FG_Alias_GetList( int m ) { (void)m; return NULL; }
static void FG_Alias_UpdateDialog( int m, const char *al, int n, byte b, int t )
{
	(void)m; (void)al; (void)n; (void)b; (void)t;
}
static void FG_Alias_AddActorDialog( int m, const char *al, int a, int n, byte b, int t )
{
	(void)m; (void)al; (void)a; (void)n; (void)b; (void)t;
}

static const char *FG_NameForNum( int modelindex )
{
	if ( modelindex > 0 && ( FGAME_CS_MODELS + modelindex ) < MAX_CONFIGSTRINGS )
	{
		return sv.configstrings[FGAME_CS_MODELS + modelindex];
	}
	return "";
}

static qboolean FG_GlobalAlias_Add( const char *al, const char *n, const char *p )
{
	qboolean ok = TIKI_GlobalAlias_Add( al, n, p );
	FGT_AliasesChangedByGame();
	return ok;
}
static const char *FG_GlobalAlias_FindRandom( const char *al )
{
	const char *s;
	TIKI_SetRandSource( FG_Rand );
	s = TIKI_GlobalAlias_FindRandom( al );
	TIKI_SetRandSource( NULL );
	return s;
}
static void FG_GlobalAlias_Dump( void ) { TIKI_GlobalAlias_Dump(); }
static void FG_GlobalAlias_Clear( void )
{
	TIKI_GlobalAlias_Clear();
	FGT_AliasesChangedByGame();
}

static void FG_CenterPrintf( gentity_t *ent, const char *fmt, ... )
{
	va_list argptr;
	char msg[1024];
	int clientNum;

	if ( !ent ) return;
	clientNum = SV_FGame_NumForGentity( ent );
	if ( clientNum < 0 || clientNum >= sv_maxclients->integer ) return;
	va_start( argptr, fmt );
	Q_vsnprintf( msg, sizeof( msg ), fmt, argptr );
	va_end( argptr );
	SV_GameSendServerCommand( clientNum, va( "cp \"%s\"", msg ) );
}

static void FG_LocationPrintf( gentity_t *ent, int x, int y, const char *fmt, ... )
{
	va_list argptr;
	char msg[1024];
	int clientNum;

	if ( !ent ) return;
	clientNum = SV_FGame_NumForGentity( ent );
	if ( clientNum < 0 || clientNum >= sv_maxclients->integer ) return;
	va_start( argptr, fmt );
	Q_vsnprintf( msg, sizeof( msg ), fmt, argptr );
	va_end( argptr );
	SV_GameSendServerCommand( clientNum, va( "lp %d %d \"%s\"", x, y, msg ) );
}

static const char *FG_ResolveSoundPath( const char *sound_name )
{
	const char *resolved;
	if ( !sound_name || !sound_name[0] )
	{
		return NULL;
	}
	if ( !strchr( sound_name, '/' ) && !strchr( sound_name, '\\' ) && !strchr( sound_name, '.' ) )
	{
		resolved = FG_GlobalAlias_FindRandom( sound_name );
		if ( resolved && resolved[0] )
		{
			return resolved;
		}
	}
	return sound_name;
}

static void FG_Sound( vec3_t *org, int entnum, int channel, const char *sound_name, float volume, float attenuation )
{
	const char *path;
	sfxHandle_t sfx;

	if ( !sound_name || !sound_name[0] )
	{
		return;
	}
	/* resolved on a dedicated server too: the random alias pick keeps the game's random
	   sequence the same with or without a local client, and traces note the sound */
	path = FG_ResolveSoundPath( sound_name );
	if ( !path || !path[0] )
	{
		return;
	}
	FGT_NoteSound( path );
	if ( com_dedicated->integer )
	{
		return;
	}
	sfx = S_RegisterSound( path, qfalse );
	if ( !sfx )
	{
		return;
	}
	/* CHAN_DIALOG (6), CHAN_DIALOG_SECONDARY (7), or LEVEL_WIDE_MIN_DIST (10000) play unattenuated.
	   The game's channels run CHAN_AUTO, LOCAL, WEAPON, VOICE, ITEM, BODY (5), DIALOG...;
	   BODY is playsound's default, a sound in the world like any other */
	if ( channel == 6 || channel == 7 || attenuation >= 9000.0f )
	{
		S_StartEntityLocalSound( entnum, channel, sfx );
	}
	else
	{
		int e = ( entnum >= 0 && entnum < MAX_GENTITIES ) ? entnum : ENTITYNUM_NONE;
		vec3_t resolvedOrg;
		vec_t *useOrg = NULL;

		if ( org )
		{
			VectorCopy( *org, resolvedOrg );
			useOrg = resolvedOrg;
		}
		else if ( e >= 0 && s_fge && s_fge->gentities )
		{
			const gentity_t *gent = SV_FGame_GentityNum( e );
			if ( gent && FG_EntTailConst( gent )->inuse )
			{
				VectorCopy( gent->s.origin, resolvedOrg );
				useOrg = resolvedOrg;
			}
		}

		/* Skip non-levelwide sounds from disconnected BSP areas (e.g. behind closed area-portal doors) */
		if ( useOrg && s_fge && s_fge->gentities )
		{
			const gentity_t *player = SV_FGame_GentityNum( 0 );
			if ( player && FG_EntTailConst( player )->inuse )
			{
				int a1 = CM_LeafArea( CM_PointLeafnum( useOrg ) );
				int a2 = CM_LeafArea( CM_PointLeafnum( player->s.origin ) );
				if ( a1 >= 0 && a2 >= 0 && !CM_AreasConnected( a1, a2 ) )
				{
					return;
				}
			}
		}

		S_StartSoundEx( useOrg, e, channel, sfx, volume, attenuation );
	}
}
static void FG_StopSound( int entnum, int channel )
{
	if ( com_dedicated->integer )
	{
		return;
	}
	S_StopSound( entnum, channel );
}
static float FG_SoundLength( const char *path )
{
	const char *resolved = FG_ResolveSoundPath( path );
	return resolved ? S_GetSoundLength( resolved ) : 0.0f;
}
static byte *FG_SoundAmplitudes( const char *name, int *num )
{
	const char *resolved = FG_ResolveSoundPath( name );
	return resolved ? S_GetSoundAmplitudes( resolved, num ) : NULL;
}

static unsigned short FG_CalcCRC( const unsigned char *start, int count )
{
	unsigned short crc = 0xFFFF;
	int i, b;
	for ( i = 0; i < count; i++ )
	{
		crc ^= start[i];
		for ( b = 0; b < 8; b++ )
		{
			crc = ( crc & 1 ) ? ( ( crc >> 1 ) ^ 0xA001 ) : ( crc >> 1 );
		}
	}
	return crc;
}

static void FG_LocateGameData( gentity_t *gEnts, int numGEntities, int sizeofGEntity_t,
                                 fakk_playerState_t *clients, int sizeofGameClient )
{
	sv.gentities = gEnts;
	sv.gentitySize = sizeofGEntity_t;
	sv.num_entities = numGEntities;
	sv.gameClients = clients;
	sv.gameClientSize = sizeofGameClient;
}

static void FG_SetFarPlane( int farplane )
{
	Cvar_Set( "r_farplane", va( "%i", farplane ) );
}

static void FG_SetSkyPortal( qboolean skyportal )
{
	Cvar_Set( "r_skyportal", skyportal ? "0" : "0" );
}

static void FG_WidgetPrintf( const char *widget, const char *fmt, ... )
{
	va_list argptr;
	char msg[4096];
	va_start( argptr, fmt );
	Q_vsnprintf( msg, sizeof( msg ), fmt, argptr );
	va_end( argptr );
	FGT_NoteWidget( widget, msg );
	if ( !com_dedicated || !com_dedicated->integer )
	{
		CL_UI_WidgetPrint( widget, msg );
	}
}

static void FG_SetAllowSave( int allow ) { (void)allow; }
static void FG_SetUIStatus( int status ) { (void)status; }
static void FG_UpdateLoadingScreen( void ) {}

#include "sv_game_trace.h"

static void SV_FGame_InitImports( void )
{
	Com_Memset( &s_fgi, 0, sizeof( s_fgi ) );

	s_fgi.Printf = FG_Printf;
	s_fgi.DPrintf = FG_DPrintf;
	s_fgi.DebugPrintf = FG_DPrintf;
	s_fgi.Error = FG_Error;
	s_fgi.Milliseconds = Com_Milliseconds;
	s_fgi.Malloc = FG_Malloc;
	s_fgi.Free = FG_Free;
	s_fgi.cvar = FG_Cvar;
	s_fgi.cvar_set = Cvar_Set;

	s_fgi.argc = FG_Argc;
	s_fgi.argv = FG_Argv;
	s_fgi.args = FG_Args;
	s_fgi.AddCommand = FG_AddCommand;

	s_fgi.FS_ReadFile = FG_FS_ReadFile;
	s_fgi.FS_FreeFile = FS_FreeFile;
	s_fgi.FS_WriteFile = FS_WriteFile;
	s_fgi.FS_FOpenFileWrite = FS_FOpenFileWrite;
	s_fgi.FS_FOpenFileAppend = FG_FS_FOpenFileAppend;
	s_fgi.FS_PrepFileWrite = FG_FS_PrepFileWrite;
	s_fgi.FS_Write = FS_Write;
	s_fgi.FS_Read = FS_Read;
	s_fgi.FS_FCloseFile = FS_FCloseFile;
	s_fgi.FS_FTell = FS_FTell;
	s_fgi.FS_FSeek = FS_Seek;
	s_fgi.FS_Flush = FS_ForceFlush;

	s_fgi.GetArchiveFileName = FG_GetArchiveFileName;
	s_fgi.SendConsoleCommand = FG_SendConsoleCommand;
	s_fgi.DebugGraph = FG_DebugGraph;

	s_fgi.SendServerCommand = FG_SendServerCommand;
	s_fgi.setConfigstring = FG_SetConfigstring;
	s_fgi.getConfigstring = FG_GetConfigstring;
	s_fgi.setUserinfo = SV_SetUserinfo;
	s_fgi.getUserinfo = SV_GetUserinfo;

	s_fgi.SetBrushModel = FG_SetBrushModel;
	s_fgi.trace = FG_Trace;
	s_fgi.pointcontents = FG_PointContents;
	s_fgi.pointbrushnum = FG_PointBrushNum;
	s_fgi.inPVS = FG_InPVS;
	s_fgi.inPVSIgnorePortals = FG_InPVSIgnorePortals;
	s_fgi.AdjustAreaPortalState = FG_AdjustAreaPortalState;
	s_fgi.AreasConnected = CM_AreasConnected;

	s_fgi.linkentity = FG_LinkEntity;
	s_fgi.unlinkentity = FG_UnlinkEntity;
	s_fgi.AreaEntities = FG_AreaEntities;
	s_fgi.ClipToEntity = FG_ClipToEntity;

	s_fgi.imageindex = FG_ImageIndex;
	s_fgi.itemindex = FG_ItemIndex;
	s_fgi.soundindex = FG_SoundIndex;
	s_fgi.modelindex = FG_ModelIndex;
	s_fgi.SetLightStyle = FG_SetLightStyle;
	s_fgi.GameDir = FG_GameDir;

	s_fgi.IsModel = FG_IsModel;
	s_fgi.setmodel = FG_SetModel;
	s_fgi.NumAnims = FG_NumAnims;
	s_fgi.NumSkins = FG_NumSkins;
	s_fgi.NumSurfaces = FG_NumSurfaces;
	s_fgi.NumTags = FG_NumTags;
	s_fgi.InitCommands = FG_InitCommands;
	s_fgi.CalculateBounds = FG_CalculateBounds;

	s_fgi.Anim_NameForNum = FG_Anim_NameForNum;
	s_fgi.Anim_NumForName = FG_Anim_NumForName;
	s_fgi.Anim_Random = FG_Anim_Random;
	s_fgi.Anim_NumFrames = FG_Anim_NumFrames;
	s_fgi.Anim_Time = FG_Anim_Time;
	s_fgi.Anim_Delta = FG_Anim_Delta;
	s_fgi.Anim_AbsoluteDelta = FG_Anim_AbsoluteDelta;
	s_fgi.Anim_Flags = FG_Anim_Flags;
	s_fgi.Anim_HasCommands = FG_Anim_HasCommands;

	s_fgi.Frame_Commands = FG_Frame_Commands;
	s_fgi.Frame_Delta = FG_Frame_Delta;
	s_fgi.Frame_Time = FG_Frame_Time;
	s_fgi.Frame_Bounds = FG_Frame_Bounds;

	s_fgi.Surface_NameToNum = FG_Surface_NameToNum;
	s_fgi.Surface_NumToName = FG_Surface_NumToName;
	s_fgi.Surface_Flags = FG_Surface_Flags;
	s_fgi.Surface_NumSkins = FG_Surface_NumSkins;

	s_fgi.Tag_NumForName = FG_Tag_NumForName;
	s_fgi.Tag_NameForNum = FG_Tag_NameForNum;
	s_fgi.Tag_Orientation = FG_Tag_Orientation;
	s_fgi.Tag_OrientationEx = FG_Tag_OrientationEx;

	s_fgi.Alias_Add = FG_Alias_Add;
	s_fgi.Alias_FindRandom = FG_Alias_FindRandom;
	s_fgi.Alias_Dump = FG_Alias_Dump;
	s_fgi.Alias_Clear = FG_Alias_Clear;
	s_fgi.Alias_FindDialog = FG_Alias_FindDialog;
	s_fgi.Alias_GetList = FG_Alias_GetList;
	s_fgi.Alias_UpdateDialog = FG_Alias_UpdateDialog;
	s_fgi.Alias_AddActorDialog = FG_Alias_AddActorDialog;
	s_fgi.NameForNum = FG_NameForNum;

	s_fgi.GlobalAlias_Add = FG_GlobalAlias_Add;
	s_fgi.GlobalAlias_FindRandom = FG_GlobalAlias_FindRandom;
	s_fgi.GlobalAlias_Dump = FG_GlobalAlias_Dump;
	s_fgi.GlobalAlias_Clear = FG_GlobalAlias_Clear;

	s_fgi.centerprintf = FG_CenterPrintf;
	s_fgi.locationprintf = FG_LocationPrintf;

	s_fgi.Sound = FG_Sound;
	s_fgi.StopSound = FG_StopSound;
	s_fgi.SoundLength = FG_SoundLength;
	s_fgi.SoundAmplitudes = FG_SoundAmplitudes;

	s_fgi.CalcCRC = FG_CalcCRC;
	s_fgi.DebugLines = &s_fgameDebugLines;
	s_fgi.numDebugLines = &s_fgameNumDebugLines;
	s_fgi.LocateGameData = FG_LocateGameData;
	s_fgi.SetFarPlane = FG_SetFarPlane;
	s_fgi.SetSkyPortal = FG_SetSkyPortal;

	/* Alice 0x1C0-byte game_import_t (slots 0..99 match s_fgi, slot 100 reserved,
	 * slots 101..105 DebugLines..SetSkyPortal, slots 106..111 Alice-specific).
	 * Override slots 78 & 79 (Tag_Orientation / Tag_OrientationEx) for Alice's
	 * single-pointer alice_bone_controller_t* ABI. */
	Com_Memset( &s_agi, 0, sizeof( s_agi ) );
	Com_Memcpy( s_agi.common, &s_fgi, sizeof( s_agi.common ) );
	s_agi.common[78] = (void *)FG_Tag_OrientationAlice;
	s_agi.common[79] = (void *)FG_Tag_OrientationExAlice;
	s_agi.reserved_190 = NULL;
	s_agi.DebugLines = &s_fgameDebugLines;
	s_agi.numDebugLines = &s_fgameNumDebugLines;
	s_agi.LocateGameData = FG_LocateGameData;
	s_agi.SetFarPlane = FG_SetFarPlane;
	s_agi.SetSkyPortal = FG_SetSkyPortal;
	s_agi.WidgetPrintf = FG_WidgetPrintf;
	s_agi.GetSharedData = SV_FGame_GetAliceSharedData;
	s_agi.SetAllowSave = FG_SetAllowSave;
	s_agi.SetUIStatus = FG_SetUIStatus;
	s_agi.UpdateLoadingScreen = FG_UpdateLoadingScreen;
	s_agi.Cbuf_ExecuteText = Cbuf_ExecuteText;
}

/* -------------------------------------------------------------------------
 * Lifecycle
 * ------------------------------------------------------------------------- */

qboolean SV_FGame_Active( void )
{
	return s_fge != NULL;
}

void SV_FGame_InitProgs( void )
{
	GetGameApi_t getGameApi;
	const char *dllNames[2];
	const char *loadedName = NULL;
	char dllPath[MAX_OSPATH];
	int i, j;

	if ( s_fge )
	{
		SV_FGame_ShutdownProgs();
	}

	switch ( Com_TargetGame() )
	{
	case GAME_ALICE:
		dllNames[0] = FGAME_LIBRARY;
		dllNames[1] = GAME_LIBRARY;
		break;
	case GAME_FAKK:
		dllNames[0] = GAME_LIBRARY;
		dllNames[1] = FGAME_LIBRARY;
		break;
	}

	{
		/* sv_fgame_library: an explicit DLL path, e.g. the retail fgamex86.dll for snapshot sweeps */
		const char *lib = Cvar_VariableString( "sv_fgame_library" );
		if ( lib && lib[0] )
		{
			Q_strncpyz( dllPath, lib, sizeof( dllPath ) );
			s_fgameDll = Sys_LoadLibrary( dllPath );
			if ( s_fgameDll )
			{
				loadedName = dllPath;
			}
			else
			{
				Com_Error( ERR_FATAL, "SV_FGame_InitProgs: sv_fgame_library '%s' failed to load", lib );
				return;
			}
		}
	}

	for ( j = 0; j < 2 && !s_fgameDll; j++ )
	{
		s_fgameDll = Sys_LoadGameLibrary( dllNames[j], dllPath, sizeof( dllPath ) );
		if ( s_fgameDll )
		{
			loadedName = dllPath;
		}
	}
	if ( !s_fgameDll )
	{
		Com_Error( ERR_FATAL, "SV_FGame_InitProgs: failed to load " GAME_LIBRARY " / " FGAME_LIBRARY );
		return;
	}

	getGameApi = (GetGameApi_t)Sys_LoadFunction( s_fgameDll, "GetGameAPI" );
	if ( !getGameApi )
	{
		getGameApi = (GetGameApi_t)Sys_LoadFunction( s_fgameDll, "GetGameApi" );
	}
	if ( !getGameApi )
	{
		Sys_UnloadDll( s_fgameDll );
		s_fgameDll = NULL;
		Com_Error( ERR_FATAL, "SV_FGame_InitProgs: GetGameAPI export not found in %s", loadedName );
		return;
	}

	Com_Memset( s_aliceSharedData, 0, sizeof( s_aliceSharedData ) );
	SV_FGame_ClearExtraConfigstrings();
	SV_FGame_InitImports();
	s_fge = getGameApi( Com_TargetGame() == GAME_ALICE ? (game_import_t *)&s_agi : &s_fgi );
	if ( !s_fge || s_fge->apiversion != FGAME_API_VERSION )
	{
		int ver = s_fge ? s_fge->apiversion : -1;
		s_fge = NULL;
		Sys_UnloadDll( s_fgameDll );
		s_fgameDll = NULL;
		Com_Error( ERR_FATAL, "SV_FGame_InitProgs: %s API version mismatch (%i != %i)",
		           loadedName, ver, FGAME_API_VERSION );
		return;
	}

	Com_Memset( s_lastCmdTime, 0, sizeof( s_lastCmdTime ) );
	Com_Memset( s_psHist, 0, sizeof( s_psHist ) );
	Com_Memset( s_psHistWrite, 0, sizeof( s_psHistWrite ) );
	for ( i = 0; i < sv_maxclients->integer; i++ )
	{
		svs.clients[i].gentity = NULL;
	}

	Q_strncpyz( s_fgameDllPath, loadedName, sizeof( s_fgameDllPath ) );
	Com_Printf( "----- SV_FGame_InitProgs: loaded %s (API v%i) -----\n", loadedName, s_fge->apiversion );
	{
		extern void SV_FGame_Dump_f( void );
		extern void SV_FGame_Cmd_f( void );
		Cmd_RemoveCommand( "fgame_dump" );
		Cmd_AddCommand( "fgame_dump", SV_FGame_Dump_f );
		Cmd_RemoveCommand( "fgame_cmd" );
		Cmd_AddCommand( "fgame_cmd", SV_FGame_Cmd_f );
		Cmd_RemoveCommand( "fgame_record" );
		Cmd_AddCommand( "fgame_record", SV_FGame_Record_f );
		Cmd_RemoveCommand( "fgame_stop" );
		Cmd_AddCommand( "fgame_stop", SV_FGame_Stop_f );
		Cmd_RemoveCommand( "fgame_replay" );
		Cmd_AddCommand( "fgame_replay", SV_FGame_Replay_f );
		Cmd_RemoveCommand( "fgame_snapshot" );
		Cmd_AddCommand( "fgame_snapshot", SV_FGame_Snapshot_f );
	}
	{
		const char *rec = Cvar_VariableString( "sv_fgame_record" );
		int         seed = s_fgt.replaying ? s_fgtReplaySeed
		                   : ( ( rec && rec[0] ) || FGT_SnapshotArmed() ) ? FGT_PINNED_SEED : Com_Milliseconds();
		s_fgRandSeed = (unsigned int)seed;
		FGT_ReplayAliasesForInit();
		FGT_RecordInit( svs.time, seed );
		s_fge->Init( svs.time, seed );
	}
	if ( s_fge->gentities )
	{
		FG_LocateGameData( s_fge->gentities, s_fge->num_entities, s_fge->gentitySize,
		                   NULL, 0 );
	}
}

void SV_FGame_ShutdownProgs( void )
{
	FGT_StopRecording();
	if ( s_fge )
	{
		if ( s_fge->Shutdown )
		{
			s_fge->Shutdown();
		}
		s_fge = NULL;
	}
	/* the game can't be started twice in the same copy: its Shutdown frees the
	 * event table that only the DLL's static constructors fill */
	if ( s_fgameDll )
	{
		Sys_UnloadDll( s_fgameDll );
		s_fgameDll = NULL;
	}
}

/* What the player brought into the level, once the game has the player: the
 * originals make it with the entities when sv_maxclients is 1, so the scripts
 * that wait for the player find the game's variables set; the Alice SDK makes
 * it when the client begins (ref: b3d07f52). */
static void SV_FGame_ReadPendingPersistant( void )
{
	char path[MAX_QPATH];
	gentity_t *player = SV_FGame_GentityNum( 0 );

	if ( !s_pendingPersistant[0] || !s_fge->ReadPersistant || !player || !FG_EntTail( player )->inuse )
	{
		return;
	}
	Q_strncpyz( path, s_pendingPersistant, sizeof( path ) );
	s_pendingPersistant[0] = '\0';
	FGT_RecordPersist( path );
	if ( s_fge->ReadPersistant( path ) )
	{
		Com_Printf( "SV_FGame: restored persistant data from '%s'\n", path );
	}
}

void SV_FGame_SpawnEntities( const char *mapname )
{
	if ( s_fge && s_fge->SpawnEntities )
	{
		int i, numInline = CM_NumInlineModels();
		/* Pre-register inline brush models "*1"..*(numInline-1) at FGAME_CS_MODELS+1..N
		 * BEFORE SpawnEntities so that s->modelindex matches BOTH CM_InlineModel(i)
		 * and cgs.model_draw[i], and .tik models start at index numInline. */
		for ( i = 1; i < numInline && i < FGAME_MAX_MODELS; i++ )
		{
			SV_SetConfigstring( FGAME_CS_MODELS + i, va( "*%i", i ) );
		}
		FGT_RecordSpawn( mapname, svs.time );
		s_fge->SpawnEntities( mapname, CM_EntityString(), svs.time );
		FGT_SnapshotOnSpawn();
		SV_FGame_ReadPendingPersistant();
	}
}

char *SV_FGame_ClientConnect( int clientNum, qboolean firstTime )
{
	if ( clientNum >= 0 && clientNum < MAX_CLIENTS )
	{
		s_lastCmdTime[clientNum] = 0;
	}
	if ( s_fge && s_fge->ClientConnect )
	{
		FGT_RecordConnect( clientNum, firstTime );
		return s_fge->ClientConnect( clientNum, firstTime );
	}
	return NULL;
}

void SV_FGame_ClientBegin( int clientNum )
{
	gentity_t *ent = SV_FGame_GentityNum( clientNum );
	if ( s_fge && s_fge->ClientBegin && ent )
	{
		fakk_usercmd_t fcmd;
		SV_FGame_ConvertUserCmd( clientNum, &svs.clients[clientNum].lastUsercmd, &fcmd );
		FGT_RecordBegin( clientNum, &fcmd );
		s_fge->ClientBegin( ent, &fcmd );
		if ( clientNum == 0 )
		{
			SV_FGame_ReadPendingPersistant();
		}
	}
}

void SV_FGame_ClientUserinfoChanged( int clientNum )
{
	gentity_t *ent = SV_FGame_GentityNum( clientNum );
	if ( svs.clients[clientNum].state < CS_ACTIVE )
	{
		return;
	}
	if ( s_fge && s_fge->ClientUserinfoChanged && ent )
	{
		FGT_RecordUserinfo( clientNum, svs.clients[clientNum].userinfo );
		s_fge->ClientUserinfoChanged( ent, svs.clients[clientNum].userinfo );
	}
}

void SV_FGame_ClientDisconnect( int clientNum )
{
	gentity_t *ent = SV_FGame_GentityNum( clientNum );
	if ( s_fge && s_fge->ClientDisconnect && ent )
	{
		s_fge->ClientDisconnect( ent );
	}
}

void SV_FGame_ClientCommand( int clientNum )
{
	gentity_t *ent = SV_FGame_GentityNum( clientNum );
	if ( s_fge && s_fge->ClientCommand && ent )
	{
		FGT_RecordClientCommand( clientNum );
		s_fge->ClientCommand( ent );
	}
}

void SV_FGame_ClientThink( int clientNum, usercmd_t *cmd )
{
	gentity_t *ent = SV_FGame_GentityNum( clientNum );
	if ( s_fge && s_fge->ClientThink && ent )
	{
		fakk_usercmd_t fcmd;
		SV_FGame_ConvertUserCmd( clientNum, cmd, &fcmd );
		FGT_RecordClientThink( clientNum, &fcmd );
		s_fge->ClientThink( ent, &fcmd );
	}
}

void SV_FGame_RunFrame( int levelTime, int frameTime )
{
	if ( !s_fge ) return;
	FGT_SyncAliases(); /* before the frame: its record is written after it */
	if ( s_fge->PrepFrame )
	{
		s_fge->PrepFrame();
	}
	if ( s_fge->RunFrame )
	{
		s_fge->RunFrame( levelTime, frameTime );
		FGT_RecordRunFrame( levelTime, frameTime );
		FGT_SnapshotOnRunFrame( levelTime );
	}
}

qboolean SV_FGame_ConsoleCommand( void )
{
	if ( s_fge && s_fge->ConsoleCommand )
	{
		qboolean ok;
		FGT_SyncAliases();
		ok = s_fge->ConsoleCommand();
		if ( ok )
		{
			FGT_RecordConsoleCommand();
		}
		return ok;
	}
	return qfalse;
}

void SV_FGame_WritePersistant( const char *filename )
{
	if ( s_fge && s_fge->WritePersistant && filename && filename[0] )
	{
		s_fge->WritePersistant( filename );
	}
}

void SV_FGame_SetPendingPersistant( const char *filename )
{
	if ( filename && filename[0] )
	{
		Q_strncpyz( s_pendingPersistant, filename, sizeof( s_pendingPersistant ) );
	}
	else
	{
		s_pendingPersistant[0] = '\0';
	}
}

void SV_FGame_WriteLevel( const char *filename, qboolean autosave )
{
	if ( s_fge && s_fge->WriteLevel && filename && filename[0] )
	{
		s_fge->WriteLevel( filename, autosave );
	}
}

void SV_FGame_SetPendingLoadLevel( const char *filename, int savedTime, const char *portalFile )
{
	if ( filename && filename[0] )
	{
		Q_strncpyz( s_pendingLoadLevel, filename, sizeof( s_pendingLoadLevel ) );
		Q_strncpyz( s_pendingLoadPortals, portalFile ? portalFile : "", sizeof( s_pendingLoadPortals ) );
		s_pendingLoadTime = savedTime;
	}
	else
	{
		s_pendingLoadLevel[0] = '\0';
		s_pendingLoadPortals[0] = '\0';
		s_pendingLoadTime = 0;
	}
}

// the area portals of a save, once the game has read its level (ref: f13b411a);
// saves from before portals.dat keep the portals the map spawned with
static void SV_FGame_ReadPortals( const char *path )
{
	void *state;
	int size;

	if ( !path[0] )
	{
		return;
	}
	size = FS_ReadFile( path, &state );
	if ( size <= 0 || !state )
	{
		return;
	}
	if ( !CM_SetPortalState( (const int *)state, size ))
	{
		// Alice drops the game here; the level itself has loaded
		Com_Printf( "SV_FGame: '%s' is for another version of the map, portals not restored\n", path );
	}
	FS_FreeFile( state );
}

qboolean SV_FGame_HasPendingLoadLevel( void )
{
	return s_pendingLoadLevel[0] != '\0';
}

qboolean SV_FGame_ReadPendingLevel( void )
{
	char path[MAX_QPATH];
	char portals[MAX_QPATH];
	int savedTime;

	if ( !s_pendingLoadLevel[0] )
	{
		return qfalse;
	}
	Q_strncpyz( path, s_pendingLoadLevel, sizeof( path ) );
	Q_strncpyz( portals, s_pendingLoadPortals, sizeof( portals ) );
	savedTime = s_pendingLoadTime;
	s_pendingLoadLevel[0] = '\0';
	s_pendingLoadPortals[0] = '\0';
	s_pendingLoadTime = 0;

	if ( !s_fge || !s_fge->ReadLevel )
	{
		return qfalse;
	}
	if ( savedTime > 0 )
	{
		svs.time = savedTime;
	}
	FGT_RecordLoadLevel( path, savedTime, portals );
	if ( !s_fge->ReadLevel( path ) )
	{
		Com_Printf( "SV_FGame_ReadPendingLevel: ReadLevel('%s') failed\n", path );
		return qfalse;
	}
	SV_FGame_ReadPortals( portals );
	Com_Printf( "SV_FGame: loaded level state from '%s'\n", path );
	return qtrue;
}

/* stats[0] is STAT_HEALTH in both games (game/bg_public.h) */
int SV_FGame_ClientHealth( int clientNum )
{
	const fakk_playerState_t *fps = FG_ClientPS( clientNum );

	return fps ? fps->stats[0] : 0;
}

void SV_FGame_GetPlayerState( int clientNum, playerState_t *out )
{
	const fakk_playerState_t *fps;
	int i;

	Com_Memset( out, 0, sizeof( *out ) );
	out->clientNum = clientNum;
	fps = FG_ClientPS( clientNum );
	if ( !fps )
	{
		return;
	}

	/* Snapshot raw FAKK2 playerState keyed by svs.time so FCG_GetSnapshot
	 * receives the exact historical camera_origin/camera_angles/fov for
	 * cg.snap vs cg.nextSnap interpolation instead of live server state. */
	if ( clientNum >= 0 && clientNum < FGAME_PS_HIST_CLIENTS )
	{
		int slot = s_psHistWrite[clientNum] % FGAME_PS_HIST_SIZE;
		s_psHistWrite[clientNum]++;
		s_psHist[clientNum][slot].serverTime = svs.time;
		s_psHist[clientNum][slot].valid = qtrue;
		Com_Memcpy( &s_psHist[clientNum][slot].ps, fps, sizeof( *fps ) );
		s_psHist[clientNum][slot].ps.clientNum = clientNum;
	}

	out->commandTime = fps->commandTime;
	out->pm_type = fps->pm_type;
	out->bobCycle = fps->bobCycle;
	out->pm_flags = fps->pm_flags;
	out->pm_time = fps->pm_time;
	VectorCopy( fps->origin, out->origin );
	VectorCopy( fps->velocity, out->velocity );
	out->gravity = fps->gravity;
	out->speed = fps->speed;
	VectorCopy( fps->delta_angles, out->delta_angles );
	out->groundEntityNum = fps->groundEntityNum;
	out->clientNum = clientNum;
	VectorCopy( fps->viewangles, out->viewangles );
	out->viewheight = fps->viewheight;
	out->ping = fps->ping;
	for ( i = 0; i < MAX_STATS && i < FGAME_MAX_STATS; i++ )
	{
		out->stats[i] = fps->stats[i];
	}
}

void SV_FGame_GetEntityState( int entNum, entityState_t *out )
{
	gentity_t *ent = SV_FGame_GentityNum( entNum );

	Com_Memset( out, 0, sizeof( *out ) );
	if ( !ent )
	{
		out->number = entNum;
		return;
	}
	out->number = ent->s.number;
	out->eType = ent->s.eType;
	out->eFlags = ent->s.eFlags;
	out->pos = ent->s.pos;
	out->apos = ent->s.apos;
	VectorCopy( ent->s.netorigin, out->origin );
	VectorCopy( ent->s.origin2, out->origin2 );
	VectorCopy( ent->s.angles, out->angles );
	out->constantLight = ent->s.constantLight;
	out->loopSound = ent->s.loopSound;
	out->modelindex = ent->s.modelindex;
	out->frame = ent->s.frame;
	switch ( Com_TargetGame() )
	{
	case GAME_ALICE:
	{
		const alice_entityState_t *as = (const alice_entityState_t *)&ent->s;
		out->clientNum = as->clientNum;
		out->groundEntityNum = as->groundEntityNum;
		out->solid = as->solid;
		break;
	}
	case GAME_FAKK:
		out->clientNum = ent->s.clientNum;
		out->groundEntityNum = ent->s.groundEntityNum;
		out->solid = ent->s.solid;
		break;
	}
}

int SV_FGame_GatherSnapshotEntities( int *outNums, int maxNums, int skipClientNum, const vec3_t viewOrg, byte *areabits, int *areabytes )
{
	byte added[MAX_GENTITIES];
	int i, k, count = 0;
	int limit;
	int clientleaf, clientcluster, clientarea;
	const byte *bitvector = NULL;
	vec3_t skyOrg, skyAxis[3];
	int skyleaf, skycluster = -1, skyarea = -1;
	const byte *skyBitvector = NULL;

	if ( !s_fge || !s_fge->gentities )
	{
		return 0;
	}
	limit = s_fge->num_entities;
	if ( limit > MAX_GENTITIES )
	{
		limit = MAX_GENTITIES;
	}
	Com_Memset( added, 0, sizeof( added ) );
	Com_Memset( s_isSkyEntity, 0, sizeof( s_isSkyEntity ) );

	clientleaf = CM_PointLeafnum( viewOrg );
	clientcluster = CM_LeafCluster( clientleaf );
	clientarea = CM_LeafArea( clientleaf );
	if ( clientcluster >= 0 )
	{
		bitvector = CM_ClusterPVS( clientcluster );
	}
	if ( SV_FGame_GetSkyOrigin( skyOrg, skyAxis ) )
	{
		skyleaf = CM_PointLeafnum( skyOrg );
		skycluster = CM_LeafCluster( skyleaf );
		skyarea = CM_LeafArea( skyleaf );
		if ( skycluster >= 0 )
		{
			skyBitvector = CM_ClusterPVS( skycluster );
		}
	}

	/* Pass 1: always include the player entity itself (FAKK2 is 3rd-person and
	 * cgame renders entity 0 from snap->entities), all RF_SKYORIGIN entities
	 * (even if hidden / SVF_NOCLIENT), all RF_SKYENTITY entities (skybox dome
	 * and sky props), and all FAKK2 SVF_BROADCAST (1<<2) and SVF_SENDONCE (1<<14)
	 * entities.
	 * Every in-use entity looked at is marked SVF_SENT, linked or not, as the
	 * original snapshot code does: the game removes a send-once entity (one-shot
	 * effects such as spark hits) only once it is marked sent. Without this they
	 * pile up, and their effects refire whenever they come into view, filling the
	 * cgame's temp model pool and pushing out other sprites (ref: 5b2e8f71). */
	for ( i = 0; i < limit && count < maxNums; i++ )
	{
		gentity_t *ent = SV_FGame_GentityNum( i );
		gentity_tail_t *tail;
		int rfx;
		qboolean isSkyOrigin, isPriority;
		if ( !ent )
		{
			continue;
		}
		tail = FG_EntTail( ent );
		if ( !tail->inuse )
		{
			continue;
		}
		tail->svFlags |= FGAME_SVF_SENT;
		rfx = *FG_EntRenderfxPtr( ent );
		isSkyOrigin = ( rfx & FGAME_RF_SKYORIGIN ) != 0;
		if ( !isSkyOrigin && ( tail->svFlags & FGAME_SVF_NOCLIENT ) )
		{
			continue;
		}
		if ( !isSkyOrigin && i != skipClientNum && FG_ParentHidden( ent ) )
		{
			continue;
		}
		isPriority = ( i == skipClientNum ) || isSkyOrigin ||
		             ( ( rfx & FGAME_RF_SKYENTITY ) != 0 ) ||
		             ( ( tail->svFlags & FGAME_SVF_BROADCAST ) != 0 ) ||
		             ( ( tail->svFlags & FGAME_SVF_SENDONCE ) && tail->linked );
		if ( !isPriority )
		{
			continue;
		}
		added[i] = 1;
		outNums[count++] = i;
	}

	/* Pass 2: PVS-visible linked entities from either the viewer OR the portal skybox. */
	for ( i = 0; i < limit && count < maxNums; i++ )
	{
		gentity_t *ent;
		gentity_tail_t *tail;
		svEntity_t *svEnt;
		qboolean inPlayerView = qtrue;
		qboolean inSkyView = qfalse;
		int parentNum;
		if ( added[i] )
		{
			continue;
		}
		ent = SV_FGame_GentityNum( i );
		if ( !ent )
		{
			continue;
		}
		tail = FG_EntTail( ent );
		if ( !tail->inuse || !tail->linked )
		{
			continue;
		}
		if ( tail->svFlags & FGAME_SVF_NOCLIENT )
		{
			continue;
		}
		/* An attached entity goes with its parent: not at all when the parent
		 * is hidden, always when the parent is already in, and otherwise when
		 * the parent's leaves are visible (ref: 8e3b5d20). */
		if ( FG_ParentHidden( ent ) )
		{
			continue;
		}
		parentNum = FG_EntParentNum( ent );
		svEnt = &sv.svEntities[i];
		if ( parentNum != ENTITYNUM_NONE && parentNum >= 0 && parentNum < limit )
		{
			if ( added[parentNum] )
			{
				added[i] = 1;
				outNums[count++] = i;
				continue;
			}
			svEnt = &sv.svEntities[parentNum];
		}
		if ( clientarea >= 0 && svEnt->areanum >= 0 )
		{
			if ( !CM_AreasConnected( clientarea, svEnt->areanum ) &&
			     ( svEnt->areanum2 < 0 || !CM_AreasConnected( clientarea, svEnt->areanum2 ) ) )
			{
				inPlayerView = qfalse;
			}
		}
		if ( inPlayerView && bitvector && svEnt->numClusters > 0 )
		{
			inPlayerView = qfalse;
			for ( k = 0; k < svEnt->numClusters; k++ )
			{
				int c = svEnt->clusternums[k];
				if ( bitvector[c >> 3] & ( 1 << ( c & 7 ) ) )
				{
					inPlayerView = qtrue;
					break;
				}
			}
		}
		if ( !inPlayerView && skyBitvector )
		{
			qboolean skyAreaOk = qtrue;
			if ( skyarea >= 0 && svEnt->areanum >= 0 )
			{
				if ( !CM_AreasConnected( skyarea, svEnt->areanum ) &&
				     ( svEnt->areanum2 < 0 || !CM_AreasConnected( skyarea, svEnt->areanum2 ) ) )
				{
					skyAreaOk = qfalse;
				}
			}
			if ( skyAreaOk )
			{
				if ( svEnt->numClusters <= 0 )
				{
					inSkyView = qtrue;
				}
				else
				{
					for ( k = 0; k < svEnt->numClusters; k++ )
					{
						int c = svEnt->clusternums[k];
						if ( skyBitvector[c >> 3] & ( 1 << ( c & 7 ) ) )
						{
							inSkyView = qtrue;
							break;
						}
					}
				}
			}
		}
		if ( !inPlayerView && !inSkyView )
		{
			continue;
		}
		if ( inSkyView && !inPlayerView )
		{
			s_isSkyEntity[i] = 1;
		}
		added[i] = 1;
		outNums[count++] = i;
	}

	/* Pass 3: for any visible SVF_PORTAL entity, merge its origin2 areabits
	 * into the snapshot areabits (so the renderer doesn't area-cull the portal
	 * destination room) and include entities visible from origin2. */
	{
		int baseCount = count;
		int p;
		for ( p = 0; p < baseCount; p++ )
		{
			gentity_t *pent = SV_FGame_GentityNum( outNums[p] );
			gentity_tail_t *ptail;
			int pleaf, pcluster, parea;
			const byte *pbitvector;

			if ( !pent ) continue;
			ptail = FG_EntTail( pent );
			if ( !( ptail->svFlags & FGAME_SVF_PORTAL ) ) continue;

			pleaf = CM_PointLeafnum( pent->s.origin2 );
			pcluster = CM_LeafCluster( pleaf );
			parea = CM_LeafArea( pleaf );
			if ( areabits && parea >= 0 )
			{
				byte portalBits[MAX_MAP_AREA_BYTES];
				int pbytes, b;
				Com_Memset( portalBits, 0, sizeof( portalBits ) );
				pbytes = CM_WriteAreaBits( portalBits, parea );
				if ( areabytes && pbytes > *areabytes ) *areabytes = pbytes;
				for ( b = 0; b < MAX_MAP_AREA_BYTES; b++ )
				{
					areabits[b] |= portalBits[b];
				}
			}
			if ( pcluster < 0 ) continue;
			pbitvector = CM_ClusterPVS( pcluster );
			if ( !pbitvector ) continue;

			for ( i = 0; i < limit && count < maxNums; i++ )
			{
				gentity_t *ent;
				gentity_tail_t *tail;
				svEntity_t *svEnt;
				int parentNum;
				qboolean vis = qfalse;

				if ( added[i] ) continue;
				ent = SV_FGame_GentityNum( i );
				if ( !ent ) continue;
				tail = FG_EntTail( ent );
				if ( !tail->inuse || !tail->linked || ( tail->svFlags & FGAME_SVF_NOCLIENT ) ) continue;
				if ( FG_ParentHidden( ent ) ) continue;

				parentNum = FG_EntParentNum( ent );
				svEnt = &sv.svEntities[i];
				if ( parentNum != ENTITYNUM_NONE && parentNum >= 0 && parentNum < limit )
				{
					if ( added[parentNum] )
					{
						added[i] = 1;
						outNums[count++] = i;
						continue;
					}
					svEnt = &sv.svEntities[parentNum];
				}
				if ( parea >= 0 && svEnt->areanum >= 0 )
				{
					if ( !CM_AreasConnected( parea, svEnt->areanum ) &&
					     ( svEnt->areanum2 < 0 || !CM_AreasConnected( parea, svEnt->areanum2 ) ) )
					{
						continue;
					}
				}
				if ( svEnt->numClusters <= 0 )
				{
					vis = qtrue;
				}
				else
				{
					for ( k = 0; k < svEnt->numClusters; k++ )
					{
						int c = svEnt->clusternums[k];
						if ( pbitvector[c >> 3] & ( 1 << ( c & 7 ) ) )
						{
							vis = qtrue;
							break;
						}
					}
				}
				if ( vis )
				{
					added[i] = 1;
					outNums[count++] = i;
				}
			}
		}
	}

	s_lastGatheredCount = count;
	return count;
}

qboolean SV_FGame_GetSkyOrigin( vec3_t origin, vec3_t axis[3] )
{
	int i, limit;

	if ( !SV_FGame_Active() || !s_fge || !s_fge->gentities )
	{
		return qfalse;
	}
	limit = s_fge->num_entities;
	if ( limit > MAX_GENTITIES )
	{
		limit = MAX_GENTITIES;
	}
	for ( i = 0; i < limit; i++ )
	{
		gentity_t *ent = SV_FGame_GentityNum( i );
		if ( ent && FG_EntTail( ent )->inuse && ( *FG_EntRenderfxPtr( ent ) & FGAME_RF_SKYORIGIN ) )
		{
			VectorCopy( ent->s.origin, origin );
			AnglesToAxis( ent->s.angles, axis );
			return qtrue;
		}
	}
	return qfalse;
}

/* Tell the game the client's ping. The engine used to write it through
 * the Q3 playerState_t layout, which lands on inventory_name_index[5]. */
void SV_FGame_SetClientPing( int clientNum, int ping )
{
	fakk_playerState_t *fps = FG_ClientPS( clientNum );

	if ( fps )
	{
		fps->ping = ping;
	}
}

void SV_FGame_GetSnapshotOrigin( int clientNum, vec3_t out )
{
	gentity_t *ent = SV_FGame_GentityNum( clientNum );
	if ( ent && FG_EntTail( ent )->client && ( FG_EntTail( ent )->client->pm_flags & FGAME_PMF_CAMERA_VIEW ) )
	{
		VectorCopy( FG_EntTail( ent )->client->camera_origin, out );
	}
}

qboolean SV_FGame_CopyRawPlayerState( int clientNum, fakk_playerState_t *out )
{
	const fakk_playerState_t *fps;

	if ( !SV_FGame_Active() || !out )
	{
		return qfalse;
	}
	fps = FG_ClientPS( clientNum );
	if ( !fps )
	{
		return qfalse;
	}
	Com_Memcpy( out, fps, sizeof( *out ) );
	out->clientNum = clientNum;
	return qtrue;
}

qboolean SV_FGame_CopyRawPlayerStateForTime( int clientNum, int serverTime, fakk_playerState_t *out )
{
	int i;

	if ( !SV_FGame_Active() || !out )
	{
		return qfalse;
	}
	if ( clientNum >= 0 && clientNum < FGAME_PS_HIST_CLIENTS )
	{
		for ( i = 0; i < FGAME_PS_HIST_SIZE; i++ )
		{
			if ( s_psHist[clientNum][i].valid && s_psHist[clientNum][i].serverTime == serverTime )
			{
				Com_Memcpy( out, &s_psHist[clientNum][i].ps, sizeof( *out ) );
				return qtrue;
			}
		}
	}
	return SV_FGame_CopyRawPlayerState( clientNum, out );
}

qboolean SV_FGame_CopyRawEntityStateEx( int entNum, void *out, int outSize )
{
	gentity_t *ent;
	int srcSize;

	if ( !SV_FGame_Active() || !out || outSize <= 0 )
	{
		return qfalse;
	}
	ent = SV_FGame_GentityNum( entNum );
	if ( !ent )
	{
		return qfalse;
	}
	srcSize = Com_TargetGame() == GAME_ALICE ? ALICE_ENTITYSTATE_SIZE : FGAME_ENTITYSTATE_SIZE;
	if ( outSize < srcSize )
	{
		srcSize = outSize;
	}
	Com_Memcpy( out, &ent->s, srcSize );
	if ( entNum >= 0 && entNum < MAX_GENTITIES && s_isSkyEntity[entNum] )
	{
		switch ( Com_TargetGame() )
		{
		case GAME_ALICE:
			if ( outSize >= ALICE_ENTITYSTATE_SIZE )
			{
				( (alice_entityState_t *)out )->renderfx |= FGAME_RF_SKYENTITY;
			}
			break;
		case GAME_FAKK:
			if ( outSize >= FGAME_ENTITYSTATE_SIZE )
			{
				( (fakk_entityState_t *)out )->renderfx |= FGAME_RF_SKYENTITY;
			}
			break;
		}
	}
	return qtrue;
}

qboolean SV_FGame_CopyRawEntityState( int entNum, fakk_entityState_t *out )
{
	return SV_FGame_CopyRawEntityStateEx( entNum, out, (int)sizeof( *out ) );
}

void SV_FGame_Cmd_f( void )
{
	char buf[1024];
	if ( !SV_FGame_Active() || !s_fge || !s_fge->ConsoleCommand )
	{
		Com_Printf( "fgame_cmd: the game is not running\n" );
		return;
	}
	if ( Cmd_Argc() < 2 )
	{
		Com_Printf( "usage: fgame_cmd <game_console_cmd> [args...]\n" );
		return;
	}
	Q_strncpyz( buf, Cmd_Args(), sizeof( buf ) );
	Cmd_TokenizeString( buf );
	if ( !s_fge->ConsoleCommand() )
	{
		Com_Printf( "fgame_cmd: unknown command '%s'\n", Cmd_Argv( 0 ) );
	}
}

void SV_FGame_Dump_f( void )
{
	int i, limit;
	int nInuse = 0, nLinked = 0, nNoClient = 0, nBmodel = 0, nModelAnim = 0, nMover = 0, nSky = 0;
	int shownAnim = 0, shownMover = 0;

	if ( !SV_FGame_Active() || !s_fge || !s_fge->gentities )
	{
		Com_Printf( "fgame_dump: the game is not running\n" );
		return;
	}
	limit = s_fge->num_entities;
	if ( limit > MAX_GENTITIES ) limit = MAX_GENTITIES;

	Com_Printf( "=== fgame_dump: num_entities=%d gentitySize=%d sizeof(gentity_t)=%d lastGathered=%d ===\n",
	            s_fge->num_entities, s_fge->gentitySize, (int)sizeof( gentity_t ), s_lastGatheredCount );
	Com_Printf( "CS_SKYINFO[10]='%s' CS_FOGINFO[9]='%s'\n",
	            sv.configstrings[10] ? sv.configstrings[10] : "",
	            sv.configstrings[9] ? sv.configstrings[9] : "" );

	for ( i = 0; i < limit; i++ )
	{
		gentity_t *e = SV_FGame_GentityNum( i );
		gentity_tail_t *t;
		int rfx, esolid;
		if ( !e ) continue;
		t = FG_EntTail( e );
		if ( !t->inuse ) continue;
		rfx = *FG_EntRenderfxPtr( e );
		esolid = *FG_EntSolidPtr( e );
		nInuse++;
		if ( t->linked ) nLinked++;
		if ( t->svFlags & FGAME_SVF_NOCLIENT ) nNoClient++;
		if ( t->bmodel ) nBmodel++;
		if ( e->s.eType == 0 || e->s.eType == 1 ) nModelAnim++;
		if ( e->s.eType == 4 ) nMover++;
		if ( rfx & FGAME_RF_SKYORIGIN )
		{
			nSky++;
			Com_Printf( "  SKY #%d: eType=%d model=%d solid=0x%x svF=0x%x rfx=0x%x linked=%d org=(%.1f %.1f %.1f) ang=(%.1f %.1f %.1f)\n",
			            i, e->s.eType, e->s.modelindex, esolid, t->svFlags, rfx, t->linked,
			            e->s.origin[0], e->s.origin[1], e->s.origin[2],
			            e->s.angles[0], e->s.angles[1], e->s.angles[2] );
		}
		if ( ( e->s.eType == 0 || e->s.eType == 1 ) && shownAnim < 8 )
		{
			const char *mname = ( e->s.modelindex > 0 ) ? SV_FGame_GetConfigstringByIndex( FGAME_CS_MODELS + e->s.modelindex ) : "";
			float escale = Com_TargetGame() == GAME_ALICE ? ( (alice_entityState_t *)&e->s )->scale : e->s.scale;
			float ealpha = Com_TargetGame() == GAME_ALICE ? ( (alice_entityState_t *)&e->s )->alpha : e->s.alpha;
			Com_Printf( "  ANIM #%d: eType=%d model=%d('%s') svF=0x%x rfx=0x%x linked=%d clus=%d scale=%.2f alpha=%.2f anim=%d org=(%.0f %.0f %.0f)\n",
			            i, e->s.eType, e->s.modelindex, mname, t->svFlags, rfx, t->linked,
			            sv.svEntities[i].numClusters, escale, ealpha, e->s.anim,
			            e->s.origin[0], e->s.origin[1], e->s.origin[2] );
			shownAnim++;
		}
		if ( ( t->bmodel || e->s.eType == 4 ) && shownMover < 8 )
		{
			Com_Printf( "  BMOD #%d: eType=%d model=%d solid=0x%x svF=0x%x rfx=0x%x linked=%d clus=%d org=(%.0f %.0f %.0f)\n",
			            i, e->s.eType, e->s.modelindex, esolid, t->svFlags, rfx, t->linked,
			            sv.svEntities[i].numClusters, e->s.origin[0], e->s.origin[1], e->s.origin[2] );
			shownMover++;
		}
	}
	Com_Printf( "Totals: inuse=%d linked=%d noclient=%d bmodel=%d player/anim=%d mover=%d skyorigin=%d\n",
	            nInuse, nLinked, nNoClient, nBmodel, nModelAnim, nMover, nSky );
	CL_FCGame_DumpStats();
	{
		extern void __cdecl R_Sky_DumpStats( void );
		R_Sky_DumpStats();
	}
}
