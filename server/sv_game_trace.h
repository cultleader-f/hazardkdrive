/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

/*
 * sv_game_trace.h — Record/Replay Differential Testing Harness for fgamex86.dll
 *
 * Included directly by sv_game_api.c so no build-project file changes are required.
 *
 * Usage:
 *   1. Record under retail fgamex86.dll (e.g. +set com_maxfps 30):
 *        set sv_fgame_record gvillage_intro
 *        map gvillage
 *        ... play 15-60 seconds ...
 *        fgame_stop
 *      Writes: base/fgame_traces/gvillage_intro.fgt
 *
 *   2. Replay & diff under SDK fgamex86.dll:
 *        map gvillage
 *        fgame_replay gvillage_intro
 *      Writes: base/fgame_traces/gvillage_intro_diff.txt
 */

#ifndef __SV_GAME_TRACE_H__
#define __SV_GAME_TRACE_H__

#define FGT_MAGIC_V1        0x31544746u /* 'FGT1' */
#define FGT_MAGIC_V2        0x32544746u /* 'FGT2' */
#define FGT_PINNED_SEED     12345
#define FGT_MAX_SOUNDS      16
#define FGT_MAX_WIDGETS     8
#define FGT_MAX_CS          8
#define FGT_MAX_ENTS        128

typedef enum
{
	FGT_REC_INIT        = 1,
	FGT_REC_SPAWN       = 2,
	FGT_REC_CONNECT     = 3,
	FGT_REC_BEGIN       = 4,
	FGT_REC_USERINFO    = 5,
	FGT_REC_CLIENTCMD   = 6,
	FGT_REC_CLIENTTHINK = 7,
	FGT_REC_RUNFRAME    = 8,
	FGT_REC_CONSOLECMD  = 9
} fgt_rectype_t;

typedef struct
{
	int  index;
	char val[128];
} fgt_cs_event_t;

typedef struct
{
	short  eType;
	short  anim;
	short  torso_anim;
	short  solid;
	vec3_t origin;
	vec3_t angles;
	float  alpha;
	float  scale;
	char   model[32]; /* basename of model (e.g. "white_rabbit.tik", "*12") */
} fgt_ent_snap_t;

typedef struct
{
	vec3_t         origin;
	vec3_t         velocity;
	vec3_t         viewangles;
	vec3_t         camera_origin;
	vec3_t         camera_angles;
	float          fov;
	float          blend[4];
	int            pm_type;
	int            pm_flags;
	int            groundEntityNum;
	int            stats[12];
	int            playerAnim;
	int            playerTorsoAnim;
	int            numInUseEnts;

	int            numSounds;
	char           sounds[FGT_MAX_SOUNDS][96];
	int            numWidgets;
	char           widgets[FGT_MAX_WIDGETS][160];
	int            numCS;
	fgt_cs_event_t cs[FGT_MAX_CS];
} fgt_frame_golden_t;

typedef struct
{
	qboolean           recording;
	qboolean           replaying;
	char               traceName[64];
	byte              *buf;
	int                bufLen;
	int                bufCap;
	int                frameCount;

	/* Per-frame side-effect accumulator (used during both record and replay) */
	fgt_frame_golden_t curSideEffects;
} fgt_state_t;

static fgt_state_t s_fgt;

static void FGT_ResetSideEffects( void )
{
	s_fgt.curSideEffects.numSounds = 0;
	s_fgt.curSideEffects.numWidgets = 0;
	s_fgt.curSideEffects.numCS = 0;
}

static void FGT_NoteSound( const char *sound_name )
{
	if ( ( !s_fgt.recording && !s_fgt.replaying ) || !sound_name || !sound_name[0] )
	{
		return;
	}
	if ( s_fgt.curSideEffects.numSounds < FGT_MAX_SOUNDS )
	{
		Q_strncpyz( s_fgt.curSideEffects.sounds[s_fgt.curSideEffects.numSounds++], sound_name, 96 );
	}
}

static void FGT_NoteWidget( const char *widget, const char *text )
{
	if ( !s_fgt.recording && !s_fgt.replaying )
	{
		return;
	}
	if ( s_fgt.curSideEffects.numWidgets < FGT_MAX_WIDGETS )
	{
		char *dst = s_fgt.curSideEffects.widgets[s_fgt.curSideEffects.numWidgets++];
		Q_strncpyz( dst, widget ? widget : "", 160 );
		Q_strcat( dst, 160, ":" );
		Q_strcat( dst, 160, text ? text : "" );
	}
}

static void FGT_NoteConfigstring( int index, const char *val )
{
	if ( !s_fgt.recording && !s_fgt.replaying )
	{
		return;
	}
	/* Skip model/sound precache churn during SpawnEntities; track dynamic gameplay CS */
	if ( index >= 32 )
	{
		return;
	}
	if ( s_fgt.curSideEffects.numCS < FGT_MAX_CS )
	{
		fgt_cs_event_t *e = &s_fgt.curSideEffects.cs[s_fgt.curSideEffects.numCS++];
		e->index = index;
		Q_strncpyz( e->val, val ? val : "", sizeof( e->val ) );
	}
}

static void FGT_StopRecording( void );

static void FGT_WriteBytes( const void *data, int len )
{
	if ( !s_fgt.recording || len <= 0 ) return;
	if ( s_fgt.bufLen + len > s_fgt.bufCap )
	{
		int   newCap = ( s_fgt.bufCap > 0 ) ? ( s_fgt.bufCap * 2 ) : ( 1024 * 1024 );
		byte *newBuf;
		while ( newCap < s_fgt.bufLen + len ) newCap *= 2;
		newBuf = (byte *)realloc( s_fgt.buf, (size_t)newCap );
		if ( !newBuf )
		{
			Com_Printf( "fgame_record: out of memory growing trace buffer to %d bytes — stopping\n", newCap );
			FGT_StopRecording();
			return;
		}
		s_fgt.buf = newBuf;
		s_fgt.bufCap = newCap;
	}
	Com_Memcpy( s_fgt.buf + s_fgt.bufLen, data, len );
	s_fgt.bufLen += len;
}

static void FGT_CaptureGolden( fgt_frame_golden_t *out )
{
	fakk_playerState_t *ps = FG_ClientPS( 0 );
	gentity_t     *pEnt = SV_FGame_GentityNum( 0 );
	int                  i, limit, inuseCount = 0;

	Com_Memset( out, 0, sizeof( *out ) );
	if ( ps )
	{
		VectorCopy( ps->origin, out->origin );
		VectorCopy( ps->velocity, out->velocity );
		VectorCopy( ps->viewangles, out->viewangles );
		VectorCopy( ps->camera_origin, out->camera_origin );
		VectorCopy( ps->camera_angles, out->camera_angles );
		out->fov = ps->fov;
		for ( i = 0; i < 4; i++ ) out->blend[i] = ps->blend[i];
		out->pm_type = ps->pm_type;
		out->pm_flags = ps->pm_flags;
		out->groundEntityNum = ps->groundEntityNum;
		for ( i = 0; i < 12; i++ ) out->stats[i] = ps->stats[i];
	}
	if ( pEnt )
	{
		out->playerAnim = pEnt->s.anim & ~( ( 1 << 9 ) | ( 1 << 10 ) | ( 1 << 12 ) );
		out->playerTorsoAnim = pEnt->s.torso_anim & ~( ( 1 << 9 ) | ( 1 << 10 ) | ( 1 << 12 ) );
	}
	if ( s_fge && s_fge->gentities )
	{
		limit = s_fge->num_entities;
		if ( limit > MAX_GENTITIES ) limit = MAX_GENTITIES;
		for ( i = 0; i < limit; i++ )
		{
			gentity_t *e = SV_FGame_GentityNum( i );
			if ( e && FG_EntTail( e )->inuse ) inuseCount++;
		}
	}
	out->numInUseEnts = inuseCount;

	out->numSounds = s_fgt.curSideEffects.numSounds;
	for ( i = 0; i < out->numSounds; i++ )
	{
		Q_strncpyz( out->sounds[i], s_fgt.curSideEffects.sounds[i], sizeof( out->sounds[i] ) );
	}
	out->numWidgets = s_fgt.curSideEffects.numWidgets;
	for ( i = 0; i < out->numWidgets; i++ )
	{
		Q_strncpyz( out->widgets[i], s_fgt.curSideEffects.widgets[i], sizeof( out->widgets[i] ) );
	}
	out->numCS = s_fgt.curSideEffects.numCS;
	for ( i = 0; i < out->numCS; i++ )
	{
		out->cs[i] = s_fgt.curSideEffects.cs[i];
	}
}

static void FGT_ModelBasename( const char *full, char *out, int outSize )
{
	const char *p, *slash;
	if ( !full || !full[0] )
	{
		out[0] = '\0';
		return;
	}
	slash = full;
	for ( p = full; *p; p++ )
	{
		if ( *p == '/' || *p == '\\' ) slash = p + 1;
	}
	Q_strncpyz( out, slash, outSize );
}

static int FGT_CaptureEntities( fgt_ent_snap_t *outEnts, int maxEnts )
{
	int      i, limit, count = 0;
	qboolean isAlice = ( Com_TargetGame() == GAME_ALICE );

	if ( !s_fge || !s_fge->gentities || !outEnts || maxEnts <= 0 ) return 0;

	limit = s_fge->num_entities;
	if ( limit > MAX_GENTITIES ) limit = MAX_GENTITIES;

	for ( i = 1; i < limit && count < maxEnts; i++ )
	{
		gentity_t      *e = SV_FGame_GentityNum( i );
		gentity_tail_t *t;
		const char           *mname;
		fgt_ent_snap_t       *dst;
		int                   solidVal;
		float                 alphaVal, scaleVal;

		if ( !e ) continue;
		t = FG_EntTail( e );
		if ( !t->inuse ) continue;
		if ( t->svFlags & FGAME_SVF_NOCLIENT ) continue;
		if ( e->s.modelindex <= 0 && e->s.eType != 5 /* ET_BEAM */ ) continue;

		if ( isAlice )
		{
			const alice_entityState_t *as = (const alice_entityState_t *)&e->s;
			solidVal = as->solid;
			alphaVal = as->alpha;
			scaleVal = as->scale;
		}
		else
		{
			solidVal = e->s.solid;
			alphaVal = e->s.alpha;
			scaleVal = e->s.scale;
		}

		dst = &outEnts[count++];
		Com_Memset( dst, 0, sizeof( *dst ) );
		dst->eType = (short)e->s.eType;
		dst->anim = (short)( e->s.anim & ~( ( 1 << 9 ) | ( 1 << 10 ) | ( 1 << 12 ) ) );
		dst->torso_anim = (short)( e->s.torso_anim & ~( ( 1 << 9 ) | ( 1 << 10 ) | ( 1 << 12 ) ) );
		dst->solid = (short)( solidVal ? 1 : 0 );
		VectorCopy( e->s.origin, dst->origin );
		VectorCopy( e->s.angles, dst->angles );
		dst->alpha = alphaVal;
		dst->scale = scaleVal;

		mname = ( e->s.modelindex > 0 )
		        ? SV_FGame_GetConfigstringByIndex( FGAME_CS_MODELS + e->s.modelindex )
		        : ( e->s.eType == 5 ? "<beam>" : "" );
		FGT_ModelBasename( mname, dst->model, sizeof( dst->model ) );
	}
	return count;
}

static void FGT_StartRecording( const char *name )
{
	unsigned int magic = FGT_MAGIC_V2;
	if ( !name || !name[0] ) return;

	if ( s_fgt.buf )
	{
		free( s_fgt.buf );
		s_fgt.buf = NULL;
	}
	s_fgt.bufLen = 0;
	s_fgt.bufCap = 0;
	s_fgt.frameCount = 0;
	s_fgt.recording = qtrue;
	Q_strncpyz( s_fgt.traceName, name, sizeof( s_fgt.traceName ) );
	FGT_ResetSideEffects();
	FGT_WriteBytes( &magic, sizeof( magic ) );
	Com_Printf( "fgame_record: recording trace '%s' (seed=%d)\n", s_fgt.traceName, FGT_PINNED_SEED );
}

static void FGT_StopRecording( void )
{
	char path[MAX_QPATH];
	if ( !s_fgt.recording ) return;

	Com_sprintf( path, sizeof( path ), "fgame_traces/%s.fgt", s_fgt.traceName );
	if ( s_fgt.buf && s_fgt.bufLen > 4 )
	{
		FS_WriteFile( path, s_fgt.buf, s_fgt.bufLen );
		Com_Printf( "fgame_record: wrote '%s' (%d frames, %d bytes)\n",
		            path, s_fgt.frameCount, s_fgt.bufLen );
	}
	if ( s_fgt.buf )
	{
		free( s_fgt.buf );
		s_fgt.buf = NULL;
	}
	s_fgt.bufLen = 0;
	s_fgt.bufCap = 0;
	s_fgt.recording = qfalse;
	s_fgt.traceName[0] = '\0';
}

static void FGT_RecordInit( int startTime, int randomSeed )
{
	const char *rec = Cvar_VariableString( "sv_fgame_record" );
	if ( rec && rec[0] && !s_fgt.recording )
	{
		FGT_StartRecording( rec );
	}
	if ( !s_fgt.recording ) return;
	{
		byte tag = (byte)FGT_REC_INIT;
		FGT_WriteBytes( &tag, 1 );
		FGT_WriteBytes( &startTime, sizeof( int ) );
		FGT_WriteBytes( &randomSeed, sizeof( int ) );
	}
}

static void FGT_RecordSpawn( const char *mapname, int levelTime )
{
	byte tag = (byte)FGT_REC_SPAWN;
	char mapBuf[64];
	if ( !s_fgt.recording ) return;
	Com_Memset( mapBuf, 0, sizeof( mapBuf ) );
	Q_strncpyz( mapBuf, mapname ? mapname : "", sizeof( mapBuf ) );
	FGT_WriteBytes( &tag, 1 );
	FGT_WriteBytes( mapBuf, sizeof( mapBuf ) );
	FGT_WriteBytes( &levelTime, sizeof( int ) );
	FGT_ResetSideEffects();
}

static void FGT_RecordConnect( int clientNum, qboolean firstTime )
{
	byte tag = (byte)FGT_REC_CONNECT;
	int  ft = firstTime ? 1 : 0;
	if ( !s_fgt.recording ) return;
	FGT_WriteBytes( &tag, 1 );
	FGT_WriteBytes( &clientNum, sizeof( int ) );
	FGT_WriteBytes( &ft, sizeof( int ) );
}

static void FGT_RecordBegin( int clientNum, const fakk_usercmd_t *fcmd )
{
	byte tag = (byte)FGT_REC_BEGIN;
	if ( !s_fgt.recording || !fcmd ) return;
	FGT_WriteBytes( &tag, 1 );
	FGT_WriteBytes( &clientNum, sizeof( int ) );
	FGT_WriteBytes( fcmd, sizeof( fakk_usercmd_t ) );
}

static void FGT_RecordUserinfo( int clientNum, const char *userinfo )
{
	byte tag = (byte)FGT_REC_USERINFO;
	char ui[1024];
	if ( !s_fgt.recording ) return;
	Com_Memset( ui, 0, sizeof( ui ) );
	Q_strncpyz( ui, userinfo ? userinfo : "", sizeof( ui ) );
	FGT_WriteBytes( &tag, 1 );
	FGT_WriteBytes( &clientNum, sizeof( int ) );
	FGT_WriteBytes( ui, sizeof( ui ) );
}

static void FGT_RecordConsoleCommand( void )
{
	byte tag = (byte)FGT_REC_CONSOLECMD;
	char line[256];
	int  i, argc = Cmd_Argc();
	if ( !s_fgt.recording || argc <= 0 ) return;
	line[0] = '\0';
	for ( i = 0; i < argc; i++ )
	{
		if ( i > 0 ) Q_strcat( line, sizeof( line ), " " );
		Q_strcat( line, sizeof( line ), Cmd_Argv( i ) );
	}
	FGT_WriteBytes( &tag, 1 );
	FGT_WriteBytes( line, sizeof( line ) );
}

static void FGT_RecordClientCommand( int clientNum )
{
	byte tag = (byte)FGT_REC_CLIENTCMD;
	char line[256];
	int  i, argc = Cmd_Argc();
	if ( !s_fgt.recording ) return;
	line[0] = '\0';
	for ( i = 0; i < argc; i++ )
	{
		if ( i > 0 ) Q_strcat( line, sizeof( line ), " " );
		Q_strcat( line, sizeof( line ), Cmd_Argv( i ) );
	}
	FGT_WriteBytes( &tag, 1 );
	FGT_WriteBytes( &clientNum, sizeof( int ) );
	FGT_WriteBytes( line, sizeof( line ) );
}

static void FGT_RecordClientThink( int clientNum, const fakk_usercmd_t *fcmd )
{
	byte tag = (byte)FGT_REC_CLIENTTHINK;
	if ( !s_fgt.recording || !fcmd ) return;
	FGT_WriteBytes( &tag, 1 );
	FGT_WriteBytes( &clientNum, sizeof( int ) );
	FGT_WriteBytes( fcmd, sizeof( fakk_usercmd_t ) );
}

static void FGT_RecordRunFrame( int levelTime, int frameTime )
{
	byte               tag = (byte)FGT_REC_RUNFRAME;
	fgt_frame_golden_t g;
	fgt_ent_snap_t     ents[FGT_MAX_ENTS];
	int                numEnts;
	if ( !s_fgt.recording ) return;
	FGT_CaptureGolden( &g );
	numEnts = FGT_CaptureEntities( ents, FGT_MAX_ENTS );
	FGT_WriteBytes( &tag, 1 );
	FGT_WriteBytes( &levelTime, sizeof( int ) );
	FGT_WriteBytes( &frameTime, sizeof( int ) );
	FGT_WriteBytes( &g, sizeof( g ) );
	FGT_WriteBytes( &numEnts, sizeof( int ) );
	if ( numEnts > 0 )
	{
		FGT_WriteBytes( ents, numEnts * (int)sizeof( fgt_ent_snap_t ) );
	}
	s_fgt.frameCount++;
	FGT_ResetSideEffects();
}

/* --------------------------------------------------------------------------
 * World snapshots (FGSNAP1)
 *
 * A text dump of every in-use entity and every non-empty configstring, taken
 * after a fixed number of server frames following SpawnEntities. Taken once
 * under the retail fgamex86.dll and once under the SDK one, two snapshots of
 * the same map are compared offline by alice_sdk/tools/fgame_snapdiff.py.
 *
 *   +set sv_fgame_snapshot <name>      arm: write base/fgame_snapshots/<name>.txt
 *   +set sv_fgame_snapshot_frame <n>   after the n-th RunFrame since spawn (default 1)
 *   +set sv_fgame_snapshot_quit 1      quit once it is written
 *   +set sv_fgame_library <path>       optional: load this fgame DLL (absolute path)
 *   fgame_snapshot <name>              write one now
 *
 * An armed snapshot pins the random seed, as recording does.
 * -------------------------------------------------------------------------- */

static int s_fgtSnapFrames = -1; /* RunFrames since SpawnEntities while armed, -1 when idle */

static qboolean FGT_SnapshotArmed( void )
{
	const char *s = Cvar_VariableString( "sv_fgame_snapshot" );
	return ( s && s[0] ) ? qtrue : qfalse;
}

static void FGT_SnapAppend( char **buf, int *len, int *cap, const char *fmt, ... )
{
	va_list ap;
	char    line[2048];
	int     n;

	va_start( ap, fmt );
	n = Q_vsnprintf( line, sizeof( line ), fmt, ap );
	va_end( ap );
	line[sizeof( line ) - 1] = '\0'; /* _vsnprintf neither terminates nor counts on truncation */
	if ( n < 0 || n >= (int)sizeof( line ) ) n = (int)strlen( line );

	if ( *len + n + 1 > *cap )
	{
		int   newCap = *cap ? *cap : 256 * 1024;
		char *nb;
		while ( newCap < *len + n + 1 ) newCap *= 2;
		nb = (char *)realloc( *buf, (size_t)newCap );
		if ( !nb ) return;
		*buf = nb;
		*cap = newCap;
	}
	Com_Memcpy( *buf + *len, line, n );
	*len += n;
	( *buf )[*len] = '\0';
}

/* Configstring values on one line: escape backslash and newline */
static const char *FGT_SnapEscape( const char *s, char *out, int outSize )
{
	int o = 0;
	for ( ; s && *s && o < outSize - 2; s++ )
	{
		if ( *s == '\n' ) { out[o++] = '\\'; out[o++] = 'n'; }
		else if ( *s == '\\' ) { out[o++] = '\\'; out[o++] = '\\'; }
		else out[o++] = *s;
	}
	out[o] = '\0';
	return out;
}

static void FGT_WriteSnapshot( const char *name, const char *mapname, int levelTime, int frame )
{
	char     *buf = NULL;
	int       len = 0, cap = 0;
	int       i, limit, maxCS;
	char      path[MAX_QPATH], esc[1100];
	qboolean  isAlice = ( Com_TargetGame() == GAME_ALICE );

	if ( !s_fge || !name || !name[0] ) return;

	FGT_SnapAppend( &buf, &len, &cap, "FGSNAP1\n" );
	FGT_SnapAppend( &buf, &len, &cap, "map %s\n", mapname ? mapname : "" );
	FGT_SnapAppend( &buf, &len, &cap, "dll %s\n", s_fgameDllPath );
	FGT_SnapAppend( &buf, &len, &cap, "levelTime %d\nframe %d\n", levelTime, frame );

	maxCS = isAlice ? ALICE_MAX_CONFIGSTRINGS : MAX_CONFIGSTRINGS;
	for ( i = 0; i < maxCS; i++ )
	{
		const char *v = SV_FGame_GetConfigstringByIndex( i );
		if ( v && v[0] )
		{
			FGT_SnapAppend( &buf, &len, &cap, "cs %d %s\n", i, FGT_SnapEscape( v, esc, sizeof( esc ) ) );
		}
	}

	limit = s_fge->gentities ? s_fge->num_entities : 0;
	if ( limit > MAX_GENTITIES ) limit = MAX_GENTITIES;
	for ( i = 0; i < limit; i++ )
	{
		gentity_t      *e = SV_FGame_GentityNum( i );
		gentity_tail_t *t;
		const char     *model;
		char            surf[FGAME_MAX_MODEL_SURFS * 6 + 1];
		int             k, so = 0, solid, renderfx, renderfx2 = 0, skin, constantLight, loopSound, groundEnt;
		int             parent, tagNum, bindparent, anim, frameNum, torsoAnim, torsoFrame;
		float           scale, alpha;
		const byte     *surfaces;

		if ( !e ) continue;
		t = FG_EntTail( e );
		if ( !t->inuse ) continue;

		if ( isAlice )
		{
			const alice_entityState_t *as = (const alice_entityState_t *)&e->s;
			solid = as->solid; scale = as->scale; alpha = as->alpha; renderfx = as->renderfx; renderfx2 = as->renderfx2;
			skin = as->skinNum; constantLight = as->constantLight; loopSound = as->loopSound;
			groundEnt = as->groundEntityNum; parent = as->parent; tagNum = as->tag_num;
			bindparent = as->bindparent; anim = as->anim; frameNum = as->frame;
			torsoAnim = as->torso_anim; torsoFrame = as->torso_frame; surfaces = as->surfaces;
		}
		else
		{
			solid = e->s.solid; scale = e->s.scale; alpha = e->s.alpha; renderfx = e->s.renderfx;
			skin = e->s.skinNum; constantLight = e->s.constantLight; loopSound = e->s.loopSound;
			groundEnt = e->s.groundEntityNum; parent = e->s.parent; tagNum = e->s.tag_num;
			bindparent = e->s.bindparent; anim = e->s.anim; frameNum = e->s.frame;
			torsoAnim = e->s.torso_anim; torsoFrame = e->s.torso_frame; surfaces = e->s.surfaces;
		}

		surf[0] = '\0';
		for ( k = 0; k < FGAME_MAX_MODEL_SURFS && so < (int)sizeof( surf ) - 8; k++ )
		{
			if ( surfaces[k] )
			{
				Com_sprintf( surf + so, (int)sizeof( surf ) - so, "%s%d:%x", so ? "," : "", k, surfaces[k] );
				so += (int)strlen( surf + so );
			}
		}

		model = ( e->s.modelindex > 0 ) ? SV_FGame_GetConfigstringByIndex( FGAME_CS_MODELS + e->s.modelindex ) : "";

		/* anim/torso_anim keep their toggle bits (9, 10, 12) masked off, as in the traces */
		FGT_SnapAppend( &buf, &len, &cap,
		                "ent %d type=%d eflags=%x model=\"%s\" skin=%d org=%.2f %.2f %.2f ang=%.2f %.2f %.2f"
		                " anim=%d frame=%d torso=%d tframe=%d parent=%d tag=%d bind=%d"
		                " ssolid=%x scale=%.3f alpha=%.3f rfx=%x rfx2=%x light=%x loop=%d ground=%d"
		                " svflags=%x contents=%x bmodel=%d linked=%d owner=%d solid=%d"
		                " mins=%.2f %.2f %.2f maxs=%.2f %.2f %.2f surf=%s\n",
		                i, e->s.eType, e->s.eFlags, model ? model : "", skin,
		                e->s.origin[0], e->s.origin[1], e->s.origin[2],
		                e->s.angles[0], e->s.angles[1], e->s.angles[2],
		                anim & ~( ( 1 << 9 ) | ( 1 << 10 ) | ( 1 << 12 ) ), frameNum,
		                torsoAnim & ~( ( 1 << 9 ) | ( 1 << 10 ) | ( 1 << 12 ) ), torsoFrame,
		                parent, tagNum, bindparent,
		                solid, scale, alpha, renderfx, renderfx2, constantLight, loopSound, groundEnt,
		                t->svFlags, t->contents, t->bmodel ? 1 : 0, t->linked ? 1 : 0, t->ownerNum, (int)t->solid,
		                t->mins[0], t->mins[1], t->mins[2], t->maxs[0], t->maxs[1], t->maxs[2],
		                surf[0] ? surf : "-" );
	}

	Com_sprintf( path, sizeof( path ), "fgame_snapshots/%s.txt", name );
	if ( buf )
	{
		FS_WriteFile( path, buf, len );
		free( buf );
	}
	Com_Printf( "fgame_snapshot: wrote '%s' (map %s, frame %d, levelTime %d)\n", path, mapname ? mapname : "", frame, levelTime );
}

static void FGT_SnapshotOnSpawn( void )
{
	s_fgtSnapFrames = FGT_SnapshotArmed() ? 0 : -1;
}

static void FGT_SnapshotOnRunFrame( int levelTime )
{
	int want;

	if ( s_fgtSnapFrames < 0 ) return;
	s_fgtSnapFrames++;
	want = Cvar_VariableIntegerValue( "sv_fgame_snapshot_frame" );
	if ( want < 1 ) want = 1;
	if ( s_fgtSnapFrames != want ) return;

	FGT_WriteSnapshot( Cvar_VariableString( "sv_fgame_snapshot" ), sv_mapname->string, levelTime, s_fgtSnapFrames );
	s_fgtSnapFrames = -1;
	if ( Cvar_VariableIntegerValue( "sv_fgame_snapshot_quit" ) )
	{
		Cbuf_AddText( "quit\n" );
	}
}

static void SV_FGame_Snapshot_f( void )
{
	if ( Cmd_Argc() < 2 )
	{
		Com_Printf( "Usage: fgame_snapshot <name>   (writes fgame_snapshots/<name>.txt)\n" );
		return;
	}
	if ( !SV_FGame_Active() || !s_fge )
	{
		Com_Printf( "fgame_snapshot: no map loaded\n" );
		return;
	}
	FGT_WriteSnapshot( Cmd_Argv( 1 ), sv_mapname->string, svs.time, -1 );
}

/* --------------------------------------------------------------------------
 * Differential Replayer
 * -------------------------------------------------------------------------- */

static qboolean FGT_ReadBytes( const byte *data, int totalLen, int *pos, void *out, int len )
{
	if ( *pos + len > totalLen ) return qfalse;
	Com_Memcpy( out, data + *pos, len );
	*pos += len;
	return qtrue;
}

static float FGT_VecDist( const vec3_t a, const vec3_t b )
{
	vec3_t d;
	VectorSubtract( a, b, d );
	return VectorLength( d );
}

static float FGT_AngleDiff( float a, float b )
{
	float d = fmodf( a - b + 540.0f, 360.0f ) - 180.0f;
	return d < 0.0f ? -d : d;
}

static float FGT_MaxAnglesDiff( const vec3_t a, const vec3_t b )
{
	float d0 = FGT_AngleDiff( a[0], b[0] );
	float d1 = FGT_AngleDiff( a[1], b[1] );
	float d2 = FGT_AngleDiff( a[2], b[2] );
	float m = d0 > d1 ? d0 : d1;
	return m > d2 ? m : d2;
}

static void FGT_AppendDiff( char *logBuf, int logSize, int *diffLines, const char *fmt, ... )
{
	va_list ap;
	char    line[512];
	if ( *diffLines >= 12000 ) return;
	va_start( ap, fmt );
	Q_vsnprintf( line, sizeof( line ), fmt, ap );
	va_end( ap );
	Q_strcat( logBuf, logSize, line );
	(*diffLines)++;
}

static void SV_FGame_Record_f( void )
{
	if ( Cmd_Argc() < 2 )
	{
		Com_Printf( "Usage: fgame_record <trace_name> (tip: set sv_fgame_record <name> before 'map' to capture from Init)\n" );
		return;
	}
	Cvar_Set( "sv_fgame_record", Cmd_Argv( 1 ) );
	if ( SV_FGame_Active() )
	{
		FGT_StartRecording( Cmd_Argv( 1 ) );
	}
	else
	{
		Com_Printf( "fgame_record: armed '%s' — will start on next map load\n", Cmd_Argv( 1 ) );
	}
}

static void SV_FGame_Stop_f( void )
{
	Cvar_Set( "sv_fgame_record", "" );
	if ( s_fgt.recording )
	{
		FGT_StopRecording();
	}
	else
	{
		Com_Printf( "fgame_stop: not currently recording\n" );
	}
}

static qboolean FGT_EntSame( const fgt_ent_snap_t *a, const fgt_ent_snap_t *b )
{
	if ( Q_stricmp( a->model, b->model ) != 0 ) return qfalse;
	if ( a->anim != b->anim || a->torso_anim != b->torso_anim || a->solid != b->solid ) return qfalse;
	if ( fabsf( a->alpha - b->alpha ) > 0.02f || fabsf( a->scale - b->scale ) > 0.02f ) return qfalse;
	if ( FGT_VecDist( a->origin, b->origin ) > 0.5f ) return qfalse;
	if ( FGT_MaxAnglesDiff( a->angles, b->angles ) > 2.0f ) return qfalse;
	return qtrue;
}

static qboolean FGT_EntInList( const fgt_ent_snap_t *e, const fgt_ent_snap_t *list, int count )
{
	int k;
	for ( k = 0; k < count; k++ )
	{
		if ( FGT_EntSame( e, &list[k] ) ) return qtrue;
	}
	return qfalse;
}

static void SV_FGame_Replay_f( void )
{
	static fgt_ent_snap_t s_expEnts[FGT_MAX_ENTS];
	static fgt_ent_snap_t s_actEnts[FGT_MAX_ENTS];
	static fgt_ent_snap_t s_prevExpEnts[FGT_MAX_ENTS];
	static fgt_ent_snap_t s_prevActEnts[FGT_MAX_ENTS];
	static int            s_expMatch[FGT_MAX_ENTS];
	static qboolean       s_actUsed[FGT_MAX_ENTS];
	int                   prevExpNumEnts = 0, prevActNumEnts = 0;

	char         traceName[64];
	char         path[MAX_QPATH], diffPath[MAX_QPATH];
	void        *raw = NULL;
	int          len, pos = 0;
	unsigned int magic = 0;
	qboolean     hasEntities = qfalse;
	const byte  *data;
	char        *diffLog;
	int          diffLogSize = 2 * 1024 * 1024;
	int          diffLines = 0;
	int          totalFrames = 0, framesWithDiffs = 0;
	int          dOrg = 0, dVel = 0, dAng = 0, dAnim = 0, dStats = 0, dCam = 0;
	int          dFov = 0, dBlend = 0, dPm = 0, dEntCount = 0;
	int          dSound = 0, dWidget = 0, dCS = 0, dEnts = 0;
	int          prevEntDelta = -99999;
	char         summaryLine[512];

	if ( Cmd_Argc() < 2 )
	{
		Com_Printf( "Usage: fgame_replay <trace_name>\n" );
		return;
	}
	if ( !SV_FGame_Active() || !s_fge )
	{
		Com_Printf( "fgame_replay: load the target map first before replaying\n" );
		return;
	}

	/* Cancel any active recording without saving so replay never overwrites a golden trace */
	if ( s_fgt.recording )
	{
		if ( s_fgt.buf )
		{
			free( s_fgt.buf );
			s_fgt.buf = NULL;
		}
		s_fgt.bufLen = 0;
		s_fgt.bufCap = 0;
		s_fgt.recording = qfalse;
		s_fgt.traceName[0] = '\0';
		Cvar_Set( "sv_fgame_record", "" );
		Com_Printf( "fgame_replay: cancelled active recording to protect trace file\n" );
	}

	Q_strncpyz( traceName, Cmd_Argv( 1 ), sizeof( traceName ) );
	Com_sprintf( path, sizeof( path ), "fgame_traces/%s.fgt", traceName );
	{
		fileHandle_t fh = 0;
		len = FS_FOpenFileRead( path, &fh, qtrue );
		if ( len < 4 || !fh )
		{
			if ( fh ) FS_FCloseFile( fh );
			Com_Printf( "fgame_replay: could not read '%s'\n", path );
			return;
		}
		raw = malloc( (size_t)len );
		if ( !raw )
		{
			FS_FCloseFile( fh );
			Com_Printf( "fgame_replay: out of memory reading '%s' (%d bytes)\n", path, len );
			return;
		}
		FS_Read( raw, len, fh );
		FS_FCloseFile( fh );
	}
	data = (const byte *)raw;

	if ( !FGT_ReadBytes( data, len, &pos, &magic, sizeof( magic ) ) ||
	     ( magic != FGT_MAGIC_V1 && magic != FGT_MAGIC_V2 ) )
	{
		free( raw );
		Com_Printf( "fgame_replay: invalid trace magic in '%s'\n", path );
		return;
	}
	hasEntities = ( magic == FGT_MAGIC_V2 ) ? qtrue : qfalse;

	diffLog = (char *)malloc( (size_t)diffLogSize );
	if ( !diffLog )
	{
		free( raw );
		Com_Printf( "fgame_replay: out of memory allocating diff log\n" );
		return;
	}
	diffLog[0] = '\0';
	Com_sprintf( diffLog, diffLogSize, "=== fgame_replay diff for '%s' (format=%s) ===\n",
	             traceName, hasEntities ? "FGT2+entities" : "FGT1" );

	s_fgt.replaying = qtrue;
	FGT_ResetSideEffects();

	while ( pos < len )
	{
		byte tag = 0;
		if ( !FGT_ReadBytes( data, len, &pos, &tag, 1 ) ) break;

		if ( tag == FGT_REC_INIT )
		{
			int startTime = 0, seed = FGT_PINNED_SEED;
			if ( !FGT_ReadBytes( data, len, &pos, &startTime, sizeof( int ) ) ||
			     !FGT_ReadBytes( data, len, &pos, &seed, sizeof( int ) ) ) break;
			if ( s_fge->Cleanup ) s_fge->Cleanup();
			if ( s_fge->Init ) s_fge->Init( startTime, seed );
			if ( s_fge->gentities )
			{
				FG_LocateGameData( s_fge->gentities, s_fge->num_entities, s_fge->gentitySize, NULL, 0 );
			}
		}
		else if ( tag == FGT_REC_SPAWN )
		{
			char mapBuf[64];
			int  levelTime = 0;
			if ( !FGT_ReadBytes( data, len, &pos, mapBuf, sizeof( mapBuf ) ) ||
			     !FGT_ReadBytes( data, len, &pos, &levelTime, sizeof( int ) ) ) break;
			if ( s_fge->SpawnEntities )
			{
				s_fge->SpawnEntities( mapBuf, CM_EntityString(), levelTime );
			}
			FGT_ResetSideEffects();
		}
		else if ( tag == FGT_REC_CONNECT )
		{
			int clientNum = 0, ft = 1;
			if ( !FGT_ReadBytes( data, len, &pos, &clientNum, sizeof( int ) ) ||
			     !FGT_ReadBytes( data, len, &pos, &ft, sizeof( int ) ) ) break;
			if ( s_fge->ClientConnect )
			{
				s_fge->ClientConnect( clientNum, ft ? qtrue : qfalse );
			}
		}
		else if ( tag == FGT_REC_BEGIN )
		{
			int             clientNum = 0;
			fakk_usercmd_t fcmd;
			gentity_t *ent;
			if ( !FGT_ReadBytes( data, len, &pos, &clientNum, sizeof( int ) ) ||
			     !FGT_ReadBytes( data, len, &pos, &fcmd, sizeof( fcmd ) ) ) break;
			ent = SV_FGame_GentityNum( clientNum );
			if ( s_fge->ClientBegin && ent )
			{
				s_fge->ClientBegin( ent, &fcmd );
			}
		}
		else if ( tag == FGT_REC_USERINFO )
		{
			int              clientNum = 0;
			char             ui[1024];
			gentity_t *ent;
			if ( !FGT_ReadBytes( data, len, &pos, &clientNum, sizeof( int ) ) ||
			     !FGT_ReadBytes( data, len, &pos, ui, sizeof( ui ) ) ) break;
			ent = SV_FGame_GentityNum( clientNum );
			if ( s_fge->ClientUserinfoChanged && ent )
			{
				s_fge->ClientUserinfoChanged( ent, ui );
			}
		}
		else if ( tag == FGT_REC_CONSOLECMD )
		{
			char line[256];
			if ( !FGT_ReadBytes( data, len, &pos, line, sizeof( line ) ) ) break;
			Cmd_TokenizeString( line );
			if ( s_fge->ConsoleCommand && !s_fge->ConsoleCommand() )
			{
				gentity_t *ent = SV_FGame_GentityNum( 0 );
				if ( s_fge->ClientCommand && ent ) s_fge->ClientCommand( ent );
			}
		}
		else if ( tag == FGT_REC_CLIENTCMD )
		{
			int              clientNum = 0;
			char             line[256];
			gentity_t *ent;
			if ( !FGT_ReadBytes( data, len, &pos, &clientNum, sizeof( int ) ) ||
			     !FGT_ReadBytes( data, len, &pos, line, sizeof( line ) ) ) break;
			ent = SV_FGame_GentityNum( clientNum );
			if ( s_fge->ClientCommand && ent )
			{
				Cmd_TokenizeString( line );
				s_fge->ClientCommand( ent );
			}
		}
		else if ( tag == FGT_REC_CLIENTTHINK )
		{
			int              clientNum = 0;
			fakk_usercmd_t  fcmd;
			gentity_t *ent;
			if ( !FGT_ReadBytes( data, len, &pos, &clientNum, sizeof( int ) ) ||
			     !FGT_ReadBytes( data, len, &pos, &fcmd, sizeof( fcmd ) ) ) break;
			ent = SV_FGame_GentityNum( clientNum );
			if ( s_fge->ClientThink && ent )
			{
				s_fge->ClientThink( ent, &fcmd );
			}
		}
		else if ( tag == FGT_REC_RUNFRAME )
		{
			int                levelTime = 0, frameTime = 50;
			fgt_frame_golden_t expected, actual;
			int                expNumEnts = 0, actNumEnts = 0;
			qboolean           anyDiff = qfalse;
			int                i, j;

			if ( !FGT_ReadBytes( data, len, &pos, &levelTime, sizeof( int ) ) ||
			     !FGT_ReadBytes( data, len, &pos, &frameTime, sizeof( int ) ) ||
			     !FGT_ReadBytes( data, len, &pos, &expected, sizeof( expected ) ) ) break;

			if ( hasEntities )
			{
				if ( !FGT_ReadBytes( data, len, &pos, &expNumEnts, sizeof( int ) ) ) break;
				if ( expNumEnts < 0 || expNumEnts > FGT_MAX_ENTS ) break;
				if ( expNumEnts > 0 &&
				     !FGT_ReadBytes( data, len, &pos, s_expEnts, expNumEnts * (int)sizeof( fgt_ent_snap_t ) ) ) break;
			}

			if ( s_fge->PrepFrame ) s_fge->PrepFrame();
			if ( s_fge->RunFrame ) s_fge->RunFrame( levelTime, frameTime );

			FGT_CaptureGolden( &actual );
			if ( hasEntities )
			{
				actNumEnts = FGT_CaptureEntities( s_actEnts, FGT_MAX_ENTS );
			}
			totalFrames++;

			/* 1. Player origin, velocity, viewangles */
			if ( FGT_VecDist( expected.origin, actual.origin ) > 2.0f )
			{
				FGT_AppendDiff( diffLog, diffLogSize, &diffLines,
				                "[f%d t=%d] origin: retail=(%.1f %.1f %.1f) sdk=(%.1f %.1f %.1f)\n",
				                totalFrames, levelTime,
				                expected.origin[0], expected.origin[1], expected.origin[2],
				                actual.origin[0], actual.origin[1], actual.origin[2] );
				dOrg++;
				anyDiff = qtrue;
			}
			if ( FGT_VecDist( expected.velocity, actual.velocity ) > 5.0f )
			{
				FGT_AppendDiff( diffLog, diffLogSize, &diffLines,
				                "[f%d t=%d] velocity: retail=(%.1f %.1f %.1f) sdk=(%.1f %.1f %.1f)\n",
				                totalFrames, levelTime,
				                expected.velocity[0], expected.velocity[1], expected.velocity[2],
				                actual.velocity[0], actual.velocity[1], actual.velocity[2] );
				dVel++;
				anyDiff = qtrue;
			}
			if ( FGT_MaxAnglesDiff( expected.viewangles, actual.viewangles ) > 2.0f )
			{
				FGT_AppendDiff( diffLog, diffLogSize, &diffLines,
				                "[f%d t=%d] viewangles: retail=(%.1f %.1f %.1f) sdk=(%.1f %.1f %.1f)\n",
				                totalFrames, levelTime,
				                expected.viewangles[0], expected.viewangles[1], expected.viewangles[2],
				                actual.viewangles[0], actual.viewangles[1], actual.viewangles[2] );
				dAng++;
				anyDiff = qtrue;
			}

			/* 2. Player animations */
			if ( expected.playerAnim != actual.playerAnim || expected.playerTorsoAnim != actual.playerTorsoAnim )
			{
				FGT_AppendDiff( diffLog, diffLogSize, &diffLines,
				                "[f%d t=%d] playerAnim: retail=(%d/%d) sdk=(%d/%d)\n",
				                totalFrames, levelTime,
				                expected.playerAnim, expected.playerTorsoAnim,
				                actual.playerAnim, actual.playerTorsoAnim );
				dAnim++;
				anyDiff = qtrue;
			}

			/* 3. Full stats[12] */
			for ( i = 0; i < 12; i++ )
			{
				if ( expected.stats[i] != actual.stats[i] )
				{
					FGT_AppendDiff( diffLog, diffLogSize, &diffLines,
					                "[f%d t=%d] stats[%d]: retail=%d sdk=%d\n",
					                totalFrames, levelTime, i, expected.stats[i], actual.stats[i] );
					dStats++;
					anyDiff = qtrue;
				}
			}

			/* 4. Camera view, origin, angles, FOV, screen blend */
			if ( ( ( expected.pm_flags & ( 1 << 8 ) ) != ( actual.pm_flags & ( 1 << 8 ) ) ) ||
			     ( ( expected.pm_flags & ( 1 << 8 ) ) &&
			       ( FGT_VecDist( expected.camera_origin, actual.camera_origin ) > 4.0f ||
			         FGT_MaxAnglesDiff( expected.camera_angles, actual.camera_angles ) > 2.0f ) ) )
			{
				FGT_AppendDiff( diffLog, diffLogSize, &diffLines,
				                "[f%d t=%d] camera: retail=(view=%d org=%.1f %.1f %.1f ang=%.1f %.1f %.1f) sdk=(view=%d org=%.1f %.1f %.1f ang=%.1f %.1f %.1f)\n",
				                totalFrames, levelTime,
				                ( expected.pm_flags & ( 1 << 8 ) ) ? 1 : 0,
				                expected.camera_origin[0], expected.camera_origin[1], expected.camera_origin[2],
				                expected.camera_angles[0], expected.camera_angles[1], expected.camera_angles[2],
				                ( actual.pm_flags & ( 1 << 8 ) ) ? 1 : 0,
				                actual.camera_origin[0], actual.camera_origin[1], actual.camera_origin[2],
				                actual.camera_angles[0], actual.camera_angles[1], actual.camera_angles[2] );
				dCam++;
				anyDiff = qtrue;
			}
			if ( fabsf( expected.fov - actual.fov ) > 0.5f )
			{
				FGT_AppendDiff( diffLog, diffLogSize, &diffLines,
				                "[f%d t=%d] fov: retail=%.1f sdk=%.1f\n",
				                totalFrames, levelTime, expected.fov, actual.fov );
				dFov++;
				anyDiff = qtrue;
			}
			if ( fabsf( expected.blend[0] - actual.blend[0] ) > 0.05f ||
			     fabsf( expected.blend[1] - actual.blend[1] ) > 0.05f ||
			     fabsf( expected.blend[2] - actual.blend[2] ) > 0.05f ||
			     fabsf( expected.blend[3] - actual.blend[3] ) > 0.05f )
			{
				FGT_AppendDiff( diffLog, diffLogSize, &diffLines,
				                "[f%d t=%d] blend: retail=(%.2f %.2f %.2f %.2f) sdk=(%.2f %.2f %.2f %.2f)\n",
				                totalFrames, levelTime,
				                expected.blend[0], expected.blend[1], expected.blend[2], expected.blend[3],
				                actual.blend[0], actual.blend[1], actual.blend[2], actual.blend[3] );
				dBlend++;
				anyDiff = qtrue;
			}

			/* 5. pm_type & grounded state */
			{
				qboolean expAir = ( expected.groundEntityNum == ENTITYNUM_NONE ) ? qtrue : qfalse;
				qboolean actAir = ( actual.groundEntityNum == ENTITYNUM_NONE ) ? qtrue : qfalse;
				if ( expected.pm_type != actual.pm_type || expAir != actAir )
				{
					FGT_AppendDiff( diffLog, diffLogSize, &diffLines,
					                "[f%d t=%d] pm: retail=(type=%d ground=%d) sdk=(type=%d ground=%d)\n",
					                totalFrames, levelTime,
					                expected.pm_type, expected.groundEntityNum,
					                actual.pm_type, actual.groundEntityNum );
					dPm++;
					anyDiff = qtrue;
				}
			}

			/* 6. numInUseEnts (log when delta changes) */
			if ( expected.numInUseEnts != actual.numInUseEnts )
			{
				int delta = actual.numInUseEnts - expected.numInUseEnts;
				if ( delta != prevEntDelta )
				{
					FGT_AppendDiff( diffLog, diffLogSize, &diffLines,
					                "[f%d t=%d] numInUseEnts: retail=%d sdk=%d (delta=%+d)\n",
					                totalFrames, levelTime,
					                expected.numInUseEnts, actual.numInUseEnts, delta );
					prevEntDelta = delta;
				}
				dEntCount++;
			}

			/* 7. Sounds */
			if ( expected.numSounds != actual.numSounds )
			{
				FGT_AppendDiff( diffLog, diffLogSize, &diffLines,
				                "[f%d t=%d] sounds: retail=%d('%s') sdk=%d('%s')\n",
				                totalFrames, levelTime,
				                expected.numSounds, expected.numSounds > 0 ? expected.sounds[0] : "",
				                actual.numSounds, actual.numSounds > 0 ? actual.sounds[0] : "" );
				dSound++;
				anyDiff = qtrue;
			}
			else
			{
				for ( i = 0; i < expected.numSounds; i++ )
				{
					if ( Q_stricmp( expected.sounds[i], actual.sounds[i] ) != 0 )
					{
						FGT_AppendDiff( diffLog, diffLogSize, &diffLines,
						                "[f%d t=%d] sound[%d]: retail='%s' sdk='%s'\n",
						                totalFrames, levelTime, i, expected.sounds[i], actual.sounds[i] );
						dSound++;
						anyDiff = qtrue;
					}
				}
			}

			/* 8. Widgets (count + exact string-by-string) */
			if ( expected.numWidgets != actual.numWidgets )
			{
				FGT_AppendDiff( diffLog, diffLogSize, &diffLines,
				                "[f%d t=%d] widgets: retail=%d('%s') sdk=%d('%s')\n",
				                totalFrames, levelTime,
				                expected.numWidgets, expected.numWidgets > 0 ? expected.widgets[0] : "",
				                actual.numWidgets, actual.numWidgets > 0 ? actual.widgets[0] : "" );
				dWidget++;
				anyDiff = qtrue;
			}
			else
			{
				for ( i = 0; i < expected.numWidgets; i++ )
				{
					if ( strcmp( expected.widgets[i], actual.widgets[i] ) != 0 )
					{
						FGT_AppendDiff( diffLog, diffLogSize, &diffLines,
						                "[f%d t=%d] widget[%d]: retail='%s' sdk='%s'\n",
						                totalFrames, levelTime, i, expected.widgets[i], actual.widgets[i] );
						dWidget++;
						anyDiff = qtrue;
					}
				}
			}

			/* 9. Configstrings (dynamic indices < 32) */
			if ( expected.numCS != actual.numCS )
			{
				FGT_AppendDiff( diffLog, diffLogSize, &diffLines,
				                "[f%d t=%d] configstrings: retail=%d(cs[%d]='%s') sdk=%d(cs[%d]='%s')\n",
				                totalFrames, levelTime,
				                expected.numCS, expected.numCS > 0 ? expected.cs[0].index : -1,
				                expected.numCS > 0 ? expected.cs[0].val : "",
				                actual.numCS, actual.numCS > 0 ? actual.cs[0].index : -1,
				                actual.numCS > 0 ? actual.cs[0].val : "" );
				dCS++;
				anyDiff = qtrue;
			}
			else
			{
				for ( i = 0; i < expected.numCS; i++ )
				{
					if ( expected.cs[i].index != actual.cs[i].index ||
					     strcmp( expected.cs[i].val, actual.cs[i].val ) != 0 )
					{
						FGT_AppendDiff( diffLog, diffLogSize, &diffLines,
						                "[f%d t=%d] cs[%d]: retail=(%d:'%s') sdk=(%d:'%s')\n",
						                totalFrames, levelTime, i,
						                expected.cs[i].index, expected.cs[i].val,
						                actual.cs[i].index, actual.cs[i].val );
						dCS++;
						anyDiff = qtrue;
					}
				}
			}

			/* 10. Non-player visible entities (FGT2): match by model + nearest origin.
			 *     Log missing/extra (projectiles/beams/FX) first, and suppress unchanged static diffs. */
			if ( hasEntities )
			{
				int missingLogged = 0, matchedLogged = 0;
				Com_Memset( s_actUsed, 0, sizeof( qboolean ) * (size_t)actNumEnts );

				/* Pass 1: match retail entities to nearest SDK entity of same model */
				for ( i = 0; i < expNumEnts; i++ )
				{
					const fgt_ent_snap_t *re = &s_expEnts[i];
					int                   bestIdx = -1;
					float                 bestDist = 1e9f;

					for ( j = 0; j < actNumEnts; j++ )
					{
						float d;
						if ( s_actUsed[j] ) continue;
						if ( Q_stricmp( re->model, s_actEnts[j].model ) != 0 ) continue;
						d = FGT_VecDist( re->origin, s_actEnts[j].origin );
						if ( d < bestDist )
						{
							bestDist = d;
							bestIdx = j;
						}
					}
					s_expMatch[i] = bestIdx;
					if ( bestIdx >= 0 ) s_actUsed[bestIdx] = qtrue;
				}

				/* Pass 2: missing & extra entities FIRST (projectiles, beams, FX) */
				for ( i = 0; i < expNumEnts; i++ )
				{
					if ( s_expMatch[i] < 0 )
					{
						const fgt_ent_snap_t *re = &s_expEnts[i];
						if ( missingLogged < 16 && !FGT_EntInList( re, s_prevExpEnts, prevExpNumEnts ) )
						{
							FGT_AppendDiff( diffLog, diffLogSize, &diffLines,
							                "[f%d t=%d] ent missing '%s' at (%.1f %.1f %.1f) ang=(%.0f %.0f %.0f) anim=%d alpha=%.2f\n",
							                totalFrames, levelTime, re->model,
							                re->origin[0], re->origin[1], re->origin[2],
							                re->angles[0], re->angles[1], re->angles[2], re->anim, re->alpha );
							missingLogged++;
						}
						dEnts++;
						anyDiff = qtrue;
					}
				}
				for ( j = 0; j < actNumEnts; j++ )
				{
					if ( !s_actUsed[j] )
					{
						const fgt_ent_snap_t *ae = &s_actEnts[j];
						if ( missingLogged < 16 && !FGT_EntInList( ae, s_prevActEnts, prevActNumEnts ) )
						{
							FGT_AppendDiff( diffLog, diffLogSize, &diffLines,
							                "[f%d t=%d] ent extra '%s' at (%.1f %.1f %.1f) ang=(%.0f %.0f %.0f) anim=%d alpha=%.2f\n",
							                totalFrames, levelTime, ae->model,
							                ae->origin[0], ae->origin[1], ae->origin[2],
							                ae->angles[0], ae->angles[1], ae->angles[2], ae->anim, ae->alpha );
							missingLogged++;
						}
						dEnts++;
						anyDiff = qtrue;
					}
				}

				/* Pass 3: matched entities with diffs (suppress unchanged static map entities) */
				for ( i = 0; i < expNumEnts; i++ )
				{
					int bestIdx = s_expMatch[i];
					if ( bestIdx >= 0 )
					{
						const fgt_ent_snap_t *re = &s_expEnts[i];
						const fgt_ent_snap_t *ae = &s_actEnts[bestIdx];
						float                 dist = FGT_VecDist( re->origin, ae->origin );
						qboolean              orgDiff = ( dist > 4.0f ) ? qtrue : qfalse;
						qboolean              angDiff = ( FGT_MaxAnglesDiff( re->angles, ae->angles ) > 5.0f ) ? qtrue : qfalse;
						qboolean              animDiff = ( re->anim != ae->anim || re->torso_anim != ae->torso_anim ) ? qtrue : qfalse;
						qboolean              alphaDiff = ( fabsf( re->alpha - ae->alpha ) > 0.05f ) ? qtrue : qfalse;
						qboolean              scaleDiff = ( fabsf( re->scale - ae->scale ) > 0.05f ) ? qtrue : qfalse;
						qboolean              solidDiff = ( re->solid != ae->solid ) ? qtrue : qfalse;

						if ( orgDiff || angDiff || animDiff || alphaDiff || scaleDiff || solidDiff )
						{
							if ( re->model[0] != '*' && matchedLogged < 8 &&
							     ( !FGT_EntInList( re, s_prevExpEnts, prevExpNumEnts ) ||
							       !FGT_EntInList( ae, s_prevActEnts, prevActNumEnts ) ) )
							{
								FGT_AppendDiff( diffLog, diffLogSize, &diffLines,
								                "[f%d t=%d] ent '%s': retail=(org=%.1f %.1f %.1f ang=%.0f %.0f %.0f anim=%d/%d a=%.2f sc=%.2f sol=%d) sdk=(org=%.1f %.1f %.1f ang=%.0f %.0f %.0f anim=%d/%d a=%.2f sc=%.2f sol=%d)\n",
								                totalFrames, levelTime, re->model,
								                re->origin[0], re->origin[1], re->origin[2], re->angles[0], re->angles[1], re->angles[2], re->anim, re->torso_anim, re->alpha, re->scale, re->solid,
								                ae->origin[0], ae->origin[1], ae->origin[2], ae->angles[0], ae->angles[1], ae->angles[2], ae->anim, ae->torso_anim, ae->alpha, ae->scale, ae->solid );
								matchedLogged++;
							}
							dEnts++;
							anyDiff = qtrue;
						}
					}
				}

				if ( expNumEnts > 0 ) Com_Memcpy( s_prevExpEnts, s_expEnts, (size_t)expNumEnts * sizeof( fgt_ent_snap_t ) );
				if ( actNumEnts > 0 ) Com_Memcpy( s_prevActEnts, s_actEnts, (size_t)actNumEnts * sizeof( fgt_ent_snap_t ) );
				prevExpNumEnts = expNumEnts;
				prevActNumEnts = actNumEnts;
			}

			if ( anyDiff ) framesWithDiffs++;
			FGT_ResetSideEffects();
		}
		else
		{
			break;
		}
	}

	s_fgt.replaying = qfalse;
	free( raw );

	Com_sprintf( diffPath, sizeof( diffPath ), "fgame_traces/%s_diff.txt", traceName );
	Com_sprintf( summaryLine, sizeof( summaryLine ),
	             "=== SUMMARY '%s': %d frames (%d matched, %d diff: org=%d vel=%d ang=%d anim=%d stats=%d cam=%d fov=%d blend=%d pm=%d entCnt=%d snd=%d wdg=%d cs=%d ents=%d) ===\n",
	             traceName, totalFrames, totalFrames - framesWithDiffs, framesWithDiffs,
	             dOrg, dVel, dAng, dAnim, dStats, dCam, dFov, dBlend, dPm, dEntCount,
	             dSound, dWidget, dCS, dEnts );
	Q_strcat( diffLog, diffLogSize, summaryLine );
	FS_WriteFile( diffPath, diffLog, (int)strlen( diffLog ) );
	free( diffLog );

	Com_Printf( "fgame_replay '%s': %d frames (%d matched, %d diff: org=%d vel=%d ang=%d anim=%d stats=%d cam=%d fov=%d blend=%d pm=%d entCnt=%d snd=%d wdg=%d cs=%d ents=%d) -> %s\n",
	            traceName, totalFrames, totalFrames - framesWithDiffs, framesWithDiffs,
	            dOrg, dVel, dAng, dAnim, dStats, dCam, dFov, dBlend, dPm, dEntCount,
	            dSound, dWidget, dCS, dEnts, diffPath );
}

#endif /* __SV_GAME_TRACE_H__ */
