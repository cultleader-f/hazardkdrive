/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

/*
 * sv_game_trace.h — Record/Replay Differential Testing Harness for fgamex86.dll (FGT3)
 *
 * Included directly by sv_game_api.c so no build-project file changes are required.
 *
 * Usage:
 *   1. Record under the retail fgamex86.dll (e.g. +set sv_fgame_library <retail dll> +set com_maxfps 30):
 *        set sv_fgame_record gvillage_intro
 *        map gvillage
 *        ... play ...
 *        fgame_stop
 *      Writes: base/fgame_traces/gvillage_intro.fgt
 *      A level change or a save load during the recording ends the segment and starts the next one:
 *      gvillage_intro_2.fgt, _3, ... Each segment is self-contained: it carries the persistant data
 *      and the loaded level it starts from.
 *
 *   2. Replay under another fgamex86.dll, on the segment's own map:
 *        map gvillage
 *        fgame_replay gvillage_intro [outname]
 *      Feeds the recorded inputs to the loaded game and writes what it does, in the same format, to
 *      base/fgame_traces/<outname>.fgt (default <trace>_replay). alice_sdk/tools/fgame_tracerun.py
 *      runs the replays and alice_sdk/tools/fgame_tracediff.py compares the traces.
 *
 * File format (FGT3): the magic, then records: tag (1 byte), payload length (int), payload.
 * Values are little-endian ints and floats; a string is a ushort length and its bytes.
 * The header record lists the entity fields, so readers need no copy of fgt_ent_t.
 * Each RUNFRAME record holds the player state and the entities that changed since the previous
 * frame: entnum, a mask of the changed fields, their values; then the entities freed.
 * The global alias table (sound aliases the game picks from at random) is shared with the client
 * and UI: a GALIASES record holds the whole table before the game call that first sees it changed.
 */

#ifndef __SV_GAME_TRACE_H__
#define __SV_GAME_TRACE_H__

#include <stddef.h>

#define FGT_MAGIC_V3        0x33544746u /* 'FGT3' */
#define FGT_VERSION         3
#define FGT_PINNED_SEED     12345
#define FGT_MAX_SOUNDS      32
#define FGT_MAX_WIDGETS     16
#define FGT_MAX_CS          16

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
	FGT_REC_CONSOLECMD  = 9,
	FGT_REC_PERSIST     = 10, /* persistant data read at ClientBegin after a level change */
	FGT_REC_LOADLEVEL   = 11, /* a saved level read after the spawn */
	FGT_REC_HEADER      = 12,
	FGT_REC_GALIASES    = 13  /* the global alias table, when something besides the game changed it */
} fgt_rectype_t;

typedef struct
{
	int  index;
	char val[128];
} fgt_cs_event_t;

/* One entity as the trace sees it. Fields are listed in s_fgtEntFields. */
typedef struct
{
	int    eType;
	int    eFlags;
	char   model[64];
	int    skin;
	vec3_t origin;
	vec3_t angles;
	int    anim;
	int    frame;
	int    torso_anim;
	int    torso_frame;
	int    parent;
	int    tag_num;
	int    bindparent;
	int    groundEnt;
	int    ssolid;
	float  scale;
	float  alpha;
	int    renderfx;
	int    renderfx2;
	int    constantLight;
	char   loopSound[64];
	int    svflags;
	int    contents;
	int    linked;
	int    bmodel;
	int    solid;
	vec3_t mins;
	vec3_t maxs;
	int    owner;
	char   surf[FGAME_MAX_MODEL_SURFS * 6 + 1];
} fgt_ent_t;

typedef enum { FGT_FT_INT, FGT_FT_FLOAT, FGT_FT_VEC, FGT_FT_STR } fgt_fieldtype_t;

typedef struct
{
	const char *name;
	int         ofs;
	int         size;
	int         type;
} fgt_field_t;

#define FGTF( n, t ) { #n, (int)offsetof( fgt_ent_t, n ), (int)sizeof( ( (fgt_ent_t *)0 )->n ), t }
static const fgt_field_t s_fgtEntFields[] =
{
	FGTF( eType, FGT_FT_INT ), FGTF( eFlags, FGT_FT_INT ), FGTF( model, FGT_FT_STR ), FGTF( skin, FGT_FT_INT ),
	FGTF( origin, FGT_FT_VEC ), FGTF( angles, FGT_FT_VEC ), FGTF( anim, FGT_FT_INT ), FGTF( frame, FGT_FT_INT ),
	FGTF( torso_anim, FGT_FT_INT ), FGTF( torso_frame, FGT_FT_INT ), FGTF( parent, FGT_FT_INT ),
	FGTF( tag_num, FGT_FT_INT ), FGTF( bindparent, FGT_FT_INT ), FGTF( groundEnt, FGT_FT_INT ),
	FGTF( ssolid, FGT_FT_INT ), FGTF( scale, FGT_FT_FLOAT ), FGTF( alpha, FGT_FT_FLOAT ),
	FGTF( renderfx, FGT_FT_INT ), FGTF( renderfx2, FGT_FT_INT ), FGTF( constantLight, FGT_FT_INT ),
	FGTF( loopSound, FGT_FT_STR ), FGTF( svflags, FGT_FT_INT ), FGTF( contents, FGT_FT_INT ),
	FGTF( linked, FGT_FT_INT ), FGTF( bmodel, FGT_FT_INT ), FGTF( solid, FGT_FT_INT ),
	FGTF( mins, FGT_FT_VEC ), FGTF( maxs, FGT_FT_VEC ), FGTF( owner, FGT_FT_INT ), FGTF( surf, FGT_FT_STR )
};
#undef FGTF
#define FGT_NUM_ENT_FIELDS ( (int)( sizeof( s_fgtEntFields ) / sizeof( s_fgtEntFields[0] ) ) )

typedef struct
{
	qboolean  recording;      /* recording the live game */
	qboolean  replaying;      /* a replay is running (side effects are noted) */
	qboolean  capturing;      /* the writer is active: recording, or a replay's output */
	char      recBase[64];    /* sv_fgame_record name of the running recording session */
	int       recSegment;     /* 1 for <name>.fgt, 2 for <name>_2.fgt, ... */
	char      fileName[80];   /* file the writer goes to (without folder and extension) */
	byte     *buf;
	int       bufLen;
	int       bufCap;
	int       frameCount;

	/* entity state written last frame (delta base) */
	fgt_ent_t prevEnts[MAX_GENTITIES];
	byte      prevInUse[MAX_GENTITIES];

	/* per-frame side effects (recording and replay) */
	int            numSounds;
	char           sounds[FGT_MAX_SOUNDS][96];
	int            numWidgets;
	char           widgets[FGT_MAX_WIDGETS][160];
	int            numCS;
	fgt_cs_event_t cs[FGT_MAX_CS];
} fgt_state_t;

static fgt_state_t s_fgt;
static int         s_fgtReplaySeed; /* seed for the game's Init while a replay restarts it */
static int         s_fgtAliasGen = -1; /* global alias generation the trace holds; -1: none yet */
static const byte *s_fgtAliasInit;     /* replay: the table for the game's Init (restarting it can clear it) */
static int         s_fgtAliasInitLen;

static void FGT_ResetSideEffects( void )
{
	s_fgt.numSounds = 0;
	s_fgt.numWidgets = 0;
	s_fgt.numCS = 0;
}

static void FGT_NoteSound( const char *sound_name )
{
	if ( !s_fgt.capturing || !sound_name || !sound_name[0] )
	{
		return;
	}
	if ( s_fgt.numSounds < FGT_MAX_SOUNDS )
	{
		Q_strncpyz( s_fgt.sounds[s_fgt.numSounds++], sound_name, 96 );
	}
}

static void FGT_NoteWidget( const char *widget, const char *text )
{
	if ( !s_fgt.capturing )
	{
		return;
	}
	if ( s_fgt.numWidgets < FGT_MAX_WIDGETS )
	{
		char *dst = s_fgt.widgets[s_fgt.numWidgets++];
		Q_strncpyz( dst, widget ? widget : "", 160 );
		Q_strcat( dst, 160, ":" );
		Q_strcat( dst, 160, text ? text : "" );
	}
}

static void FGT_NoteConfigstring( int index, const char *val )
{
	if ( !s_fgt.capturing )
	{
		return;
	}
	/* Skip model/sound precache churn during SpawnEntities; track dynamic gameplay CS */
	if ( index >= 32 )
	{
		return;
	}
	if ( s_fgt.numCS < FGT_MAX_CS )
	{
		fgt_cs_event_t *e = &s_fgt.cs[s_fgt.numCS++];
		e->index = index;
		Q_strncpyz( e->val, val ? val : "", sizeof( e->val ) );
	}
}

/* --------------------------------------------------------------------------
 * Writer
 * -------------------------------------------------------------------------- */

static void FGT_CloseWriter( qboolean save );

static void FGT_WriteBytes( const void *data, int len )
{
	if ( !s_fgt.capturing || len <= 0 ) return;
	if ( s_fgt.bufLen + len > s_fgt.bufCap )
	{
		int   newCap = ( s_fgt.bufCap > 0 ) ? ( s_fgt.bufCap * 2 ) : ( 1024 * 1024 );
		byte *newBuf;
		while ( newCap < s_fgt.bufLen + len ) newCap *= 2;
		newBuf = (byte *)realloc( s_fgt.buf, (size_t)newCap );
		if ( !newBuf )
		{
			Com_Printf( "fgame trace: out of memory growing the buffer to %d bytes, stopping\n", newCap );
			FGT_CloseWriter( qtrue );
			return;
		}
		s_fgt.buf = newBuf;
		s_fgt.bufCap = newCap;
	}
	Com_Memcpy( s_fgt.buf + s_fgt.bufLen, data, len );
	s_fgt.bufLen += len;
}

static void FGT_PutInt( int v ) { FGT_WriteBytes( &v, 4 ); }
static void FGT_PutFloat( float v ) { FGT_WriteBytes( &v, 4 ); }
static void FGT_PutVec( const vec3_t v ) { FGT_WriteBytes( v, 12 ); }

static void FGT_PutStr( const char *s )
{
	unsigned short n = (unsigned short)( s ? strlen( s ) : 0 );
	FGT_WriteBytes( &n, 2 );
	FGT_WriteBytes( s, n );
}

static void FGT_PutBlob( const void *data, int len )
{
	FGT_PutInt( len );
	FGT_WriteBytes( data, len );
}

/* starts a record; returns the offset to pass to FGT_EndRec */
static int FGT_BeginRec( int tag )
{
	byte t = (byte)tag;
	int  start;
	FGT_WriteBytes( &t, 1 );
	start = s_fgt.bufLen;
	FGT_PutInt( 0 );
	return start;
}

static void FGT_EndRec( int start )
{
	int len;
	if ( !s_fgt.capturing || start + 4 > s_fgt.bufLen ) return;
	len = s_fgt.bufLen - start - 4;
	Com_Memcpy( s_fgt.buf + start, &len, 4 );
}

/* copies a whole record (tag + length + payload) */
static void FGT_CopyRec( int tag, const byte *payload, int len )
{
	int r = FGT_BeginRec( tag );
	FGT_WriteBytes( payload, len );
	FGT_EndRec( r );
}

/* settings that change what the game does; a replay must run with the recording's values
   (sv_maxclients 1 makes the game create the player at the spawn, 8 at ClientBegin) */
static const char *s_fgtCvars[] = { "sv_maxclients", "skill", "sv_cheats", "g_gametype", "sv_fps" };

static void FGT_WriteHeader( void )
{
	int  r = FGT_BeginRec( FGT_REC_HEADER );
	int  i;
	char cvars[512];
	FGT_PutInt( FGT_VERSION );
	FGT_PutStr( s_fgameDllPath );
	FGT_PutInt( FGT_NUM_ENT_FIELDS );
	for ( i = 0; i < FGT_NUM_ENT_FIELDS; i++ )
	{
		FGT_PutStr( s_fgtEntFields[i].name );
		FGT_PutInt( s_fgtEntFields[i].type );
	}
	cvars[0] = '\0';
	for ( i = 0; i < (int)( sizeof( s_fgtCvars ) / sizeof( s_fgtCvars[0] ) ); i++ )
	{
		Q_strcat( cvars, sizeof( cvars ), va( "%s%s %s", i ? "\n" : "", s_fgtCvars[i], Cvar_VariableString( s_fgtCvars[i] ) ) );
	}
	FGT_PutStr( cvars );
	FGT_EndRec( r );
}

static void FGT_ResetDelta( void )
{
	Com_Memset( s_fgt.prevInUse, 0, sizeof( s_fgt.prevInUse ) );
}

static void FGT_OpenWriter( const char *fileName )
{
	unsigned int magic = FGT_MAGIC_V3;
	if ( s_fgt.buf )
	{
		free( s_fgt.buf );
		s_fgt.buf = NULL;
	}
	s_fgt.bufLen = 0;
	s_fgt.bufCap = 0;
	s_fgt.frameCount = 0;
	s_fgt.capturing = qtrue;
	Q_strncpyz( s_fgt.fileName, fileName, sizeof( s_fgt.fileName ) );
	FGT_ResetSideEffects();
	FGT_ResetDelta();
	FGT_WriteBytes( &magic, sizeof( magic ) );
	FGT_WriteHeader();
}

static void FGT_CloseWriter( qboolean save )
{
	char path[MAX_QPATH];
	if ( !s_fgt.capturing ) return;
	s_fgt.capturing = qfalse;
	if ( save && s_fgt.buf && s_fgt.bufLen > 4 )
	{
		Com_sprintf( path, sizeof( path ), "fgame_traces/%s.fgt", s_fgt.fileName );
		FS_WriteFile( path, s_fgt.buf, s_fgt.bufLen );
		Com_Printf( "fgame trace: wrote '%s' (%d frames, %d bytes)\n", path, s_fgt.frameCount, s_fgt.bufLen );
	}
	if ( s_fgt.buf )
	{
		free( s_fgt.buf );
		s_fgt.buf = NULL;
	}
	s_fgt.bufLen = 0;
	s_fgt.bufCap = 0;
}

/* --------------------------------------------------------------------------
 * Capture
 * -------------------------------------------------------------------------- */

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

#define FGT_ANIM_MASK( a ) ( ( a ) & ~( ( 1 << 9 ) | ( 1 << 10 ) | ( 1 << 12 ) ) ) /* toggle bits off */

static void FGT_CaptureEnt( gentity_t *e, fgt_ent_t *o )
{
	gentity_tail_t *t = FG_EntTail( e );
	qboolean        isAlice = ( Com_TargetGame() == GAME_ALICE );
	const byte     *surfaces;
	const char     *s;
	int             k, so = 0, loop;

	Com_Memset( o, 0, sizeof( *o ) );
	o->eType = e->s.eType;
	o->eFlags = e->s.eFlags;
	s = ( e->s.modelindex > 0 ) ? SV_FGame_GetConfigstringByIndex( FGAME_CS_MODELS + e->s.modelindex ) : "";
	Q_strncpyz( o->model, s ? s : "", sizeof( o->model ) );
	VectorCopy( e->s.origin, o->origin );
	VectorCopy( e->s.angles, o->angles );
	if ( isAlice )
	{
		const alice_entityState_t *as = (const alice_entityState_t *)&e->s;
		o->skin = as->skinNum;
		o->anim = FGT_ANIM_MASK( as->anim );
		o->frame = as->frame;
		o->torso_anim = FGT_ANIM_MASK( as->torso_anim );
		o->torso_frame = as->torso_frame;
		o->parent = as->parent;
		o->tag_num = as->tag_num;
		o->bindparent = as->bindparent;
		o->groundEnt = as->groundEntityNum;
		o->ssolid = as->solid;
		o->scale = as->scale;
		o->alpha = as->alpha;
		o->renderfx = as->renderfx;
		o->renderfx2 = as->renderfx2;
		o->constantLight = as->constantLight;
		loop = as->loopSound;
		surfaces = as->surfaces;
	}
	else
	{
		o->skin = e->s.skinNum;
		o->anim = FGT_ANIM_MASK( e->s.anim );
		o->frame = e->s.frame;
		o->torso_anim = FGT_ANIM_MASK( e->s.torso_anim );
		o->torso_frame = e->s.torso_frame;
		o->parent = e->s.parent;
		o->tag_num = e->s.tag_num;
		o->bindparent = e->s.bindparent;
		o->groundEnt = e->s.groundEntityNum;
		o->ssolid = e->s.solid;
		o->scale = e->s.scale;
		o->alpha = e->s.alpha;
		o->renderfx = e->s.renderfx;
		o->constantLight = e->s.constantLight;
		loop = e->s.loopSound;
		surfaces = e->s.surfaces;
	}
	if ( loop > 0 )
	{
		s = SV_FGame_GetConfigstringByIndex( ( isAlice ? ALICE_CS_SOUNDS : FGAME_CS_SOUNDS ) + loop );
		Q_strncpyz( o->loopSound, s ? s : "", sizeof( o->loopSound ) );
	}
	o->svflags = t->svFlags;
	o->contents = t->contents;
	o->linked = t->linked ? 1 : 0;
	o->bmodel = t->bmodel ? 1 : 0;
	o->solid = (int)t->solid;
	VectorCopy( t->mins, o->mins );
	VectorCopy( t->maxs, o->maxs );
	o->owner = t->ownerNum;
	for ( k = 0; k < FGAME_MAX_MODEL_SURFS && so < (int)sizeof( o->surf ) - 8; k++ )
	{
		if ( surfaces[k] )
		{
			Com_sprintf( o->surf + so, (int)sizeof( o->surf ) - so, "%s%d:%x", so ? "," : "", k, surfaces[k] );
			so += (int)strlen( o->surf + so );
		}
	}
}

static qboolean FGT_FieldSame( const fgt_field_t *f, const fgt_ent_t *a, const fgt_ent_t *b )
{
	const byte *pa = (const byte *)a + f->ofs;
	const byte *pb = (const byte *)b + f->ofs;
	if ( f->type == FGT_FT_STR )
	{
		return strcmp( (const char *)pa, (const char *)pb ) == 0 ? qtrue : qfalse;
	}
	return memcmp( pa, pb, f->size ) == 0 ? qtrue : qfalse;
}

static void FGT_PutField( const fgt_field_t *f, const fgt_ent_t *e )
{
	const byte *p = (const byte *)e + f->ofs;
	if ( f->type == FGT_FT_STR )
	{
		FGT_PutStr( (const char *)p );
	}
	else
	{
		FGT_WriteBytes( p, f->size );
	}
}

/* player state and side effects of this frame */
static void FGT_WritePlayer( void )
{
	fakk_playerState_t *ps = FG_ClientPS( 0 );
	gentity_t          *pEnt = SV_FGame_GentityNum( 0 );
	vec3_t              zero = { 0, 0, 0 };
	int                 i, limit, inuse = 0;

	FGT_PutInt( ps ? 1 : 0 );
	FGT_PutVec( ps ? ps->origin : zero );
	FGT_PutVec( ps ? ps->velocity : zero );
	FGT_PutVec( ps ? ps->viewangles : zero );
	FGT_PutVec( ps ? ps->camera_origin : zero );
	FGT_PutVec( ps ? ps->camera_angles : zero );
	FGT_PutFloat( ps ? ps->fov : 0.0f );
	for ( i = 0; i < 4; i++ ) FGT_PutFloat( ps ? ps->blend[i] : 0.0f );
	FGT_PutInt( ps ? ps->pm_type : 0 );
	FGT_PutInt( ps ? ps->pm_flags : 0 );
	FGT_PutInt( ps ? ps->groundEntityNum : ENTITYNUM_NONE );
	FGT_PutInt( FGAME_MAX_STATS );
	for ( i = 0; i < FGAME_MAX_STATS; i++ ) FGT_PutInt( ps ? ps->stats[i] : 0 );
	FGT_PutInt( pEnt ? FGT_ANIM_MASK( pEnt->s.anim ) : 0 );
	FGT_PutInt( pEnt ? FGT_ANIM_MASK( pEnt->s.torso_anim ) : 0 );

	limit = ( s_fge && s_fge->gentities ) ? s_fge->num_entities : 0;
	if ( limit > MAX_GENTITIES ) limit = MAX_GENTITIES;
	for ( i = 0; i < limit; i++ )
	{
		gentity_t *e = SV_FGame_GentityNum( i );
		if ( e && FG_EntTail( e )->inuse ) inuse++;
	}
	FGT_PutInt( inuse );

	FGT_PutInt( s_fgt.numSounds );
	for ( i = 0; i < s_fgt.numSounds; i++ ) FGT_PutStr( s_fgt.sounds[i] );
	FGT_PutInt( s_fgt.numWidgets );
	for ( i = 0; i < s_fgt.numWidgets; i++ ) FGT_PutStr( s_fgt.widgets[i] );
	FGT_PutInt( s_fgt.numCS );
	for ( i = 0; i < s_fgt.numCS; i++ )
	{
		FGT_PutInt( s_fgt.cs[i].index );
		FGT_PutStr( s_fgt.cs[i].val );
	}
}

/* every entity that changed since the last frame, then the entities freed */
static void FGT_WriteEntities( void )
{
	static fgt_ent_t cur;
	int              i, f, limit, countPos, count = 0, removed = 0;

	limit = ( s_fge && s_fge->gentities ) ? s_fge->num_entities : 0;
	if ( limit > MAX_GENTITIES ) limit = MAX_GENTITIES;

	countPos = s_fgt.bufLen;
	FGT_PutInt( 0 );
	for ( i = 0; i < limit; i++ )
	{
		gentity_t    *e = SV_FGame_GentityNum( i );
		unsigned int  mask = 0;
		if ( !e || !FG_EntTail( e )->inuse ) continue;
		FGT_CaptureEnt( e, &cur );
		for ( f = 0; f < FGT_NUM_ENT_FIELDS; f++ )
		{
			if ( !s_fgt.prevInUse[i] || !FGT_FieldSame( &s_fgtEntFields[f], &cur, &s_fgt.prevEnts[i] ) )
			{
				mask |= 1u << f;
			}
		}
		if ( !mask ) continue;
		FGT_PutInt( i );
		FGT_WriteBytes( &mask, 4 );
		for ( f = 0; f < FGT_NUM_ENT_FIELDS; f++ )
		{
			if ( mask & ( 1u << f ) ) FGT_PutField( &s_fgtEntFields[f], &cur );
		}
		s_fgt.prevEnts[i] = cur;
		s_fgt.prevInUse[i] = 1;
		count++;
	}
	if ( s_fgt.capturing ) Com_Memcpy( s_fgt.buf + countPos, &count, 4 );

	countPos = s_fgt.bufLen;
	FGT_PutInt( 0 );
	for ( i = 0; i < MAX_GENTITIES; i++ )
	{
		gentity_t *e;
		if ( !s_fgt.prevInUse[i] ) continue;
		e = ( i < limit ) ? SV_FGame_GentityNum( i ) : NULL;
		if ( e && FG_EntTail( e )->inuse ) continue;
		FGT_PutInt( i );
		s_fgt.prevInUse[i] = 0;
		removed++;
	}
	if ( s_fgt.capturing ) Com_Memcpy( s_fgt.buf + countPos, &removed, 4 );
}

static void FGT_WriteFrame( int levelTime, int frameTime )
{
	int r;
	if ( !s_fgt.capturing ) return;
	r = FGT_BeginRec( FGT_REC_RUNFRAME );
	FGT_PutInt( levelTime );
	FGT_PutInt( frameTime );
	FGT_WritePlayer();
	FGT_WriteEntities();
	FGT_EndRec( r );
	s_fgt.frameCount++;
	FGT_ResetSideEffects();
}

/* --------------------------------------------------------------------------
 * Recording
 * -------------------------------------------------------------------------- */

/* writes the global alias table if it changed outside the game since the trace last held it */
static void FGT_SyncAliases( void )
{
	int r, i, n;
	if ( !s_fgt.recording || TIKI_GlobalAlias_Generation() == s_fgtAliasGen ) return;
	n = TIKI_GlobalAlias_Count();
	r = FGT_BeginRec( FGT_REC_GALIASES );
	FGT_PutInt( n );
	for ( i = 0; i < n; i++ )
	{
		const char *alias, *name;
		TIKI_GlobalAlias_Get( i, &alias, &name );
		FGT_PutStr( alias );
		FGT_PutStr( name );
	}
	FGT_EndRec( r );
	s_fgtAliasGen = TIKI_GlobalAlias_Generation();
}

/* the game changed the table itself: a replay repeats that, so the trace needs no copy */
static void FGT_AliasesChangedByGame( void )
{
	if ( s_fgt.recording ) s_fgtAliasGen = TIKI_GlobalAlias_Generation();
}

/* the running recording segment ends: on fgame_stop, a level change or a save load */
static void FGT_StopRecording( void )
{
	if ( !s_fgt.recording ) return;
	s_fgt.recording = qfalse;
	FGT_CloseWriter( qtrue );
}

/* starts a recording session (segment 1) or its next segment */
static void FGT_StartRecording( const char *name )
{
	char fileName[80];
	if ( !name || !name[0] ) return;
	FGT_StopRecording();
	if ( Q_stricmp( name, s_fgt.recBase ) != 0 )
	{
		Q_strncpyz( s_fgt.recBase, name, sizeof( s_fgt.recBase ) );
		s_fgt.recSegment = 0;
	}
	s_fgt.recSegment++;
	if ( s_fgt.recSegment == 1 )
	{
		Q_strncpyz( fileName, name, sizeof( fileName ) );
	}
	else
	{
		Com_sprintf( fileName, sizeof( fileName ), "%s_%d", name, s_fgt.recSegment );
	}
	FGT_OpenWriter( fileName );
	s_fgt.recording = qtrue;
	s_fgtAliasGen = -1; /* each segment starts with the whole table */
	Com_Printf( "fgame_record: recording '%s' (seed=%d)\n", fileName, FGT_PINNED_SEED );
}

static void FGT_RecordInit( int startTime, int randomSeed )
{
	const char *rec = Cvar_VariableString( "sv_fgame_record" );
	int         r;
	if ( rec && rec[0] && !s_fgt.recording )
	{
		FGT_StartRecording( rec );
	}
	if ( !s_fgt.recording ) return;
	FGT_SyncAliases();
	FGT_ResetDelta();
	r = FGT_BeginRec( FGT_REC_INIT );
	FGT_PutInt( startTime );
	FGT_PutInt( randomSeed );
	FGT_EndRec( r );
}

static void FGT_RecordSpawn( const char *mapname, int levelTime )
{
	int r;
	if ( !s_fgt.recording ) return;
	FGT_SyncAliases();
	r = FGT_BeginRec( FGT_REC_SPAWN );
	FGT_PutStr( mapname ? mapname : "" );
	FGT_PutInt( levelTime );
	FGT_EndRec( r );
	FGT_ResetSideEffects();
}

static void FGT_RecordConnect( int clientNum, qboolean firstTime )
{
	int r;
	if ( !s_fgt.recording ) return;
	FGT_SyncAliases();
	r = FGT_BeginRec( FGT_REC_CONNECT );
	FGT_PutInt( clientNum );
	FGT_PutInt( firstTime ? 1 : 0 );
	FGT_EndRec( r );
}

static void FGT_RecordBegin( int clientNum, const fakk_usercmd_t *fcmd )
{
	int r;
	if ( !s_fgt.recording || !fcmd ) return;
	FGT_SyncAliases();
	r = FGT_BeginRec( FGT_REC_BEGIN );
	FGT_PutInt( clientNum );
	FGT_WriteBytes( fcmd, sizeof( fakk_usercmd_t ) );
	FGT_EndRec( r );
}

static void FGT_RecordUserinfo( int clientNum, const char *userinfo )
{
	int r;
	if ( !s_fgt.recording ) return;
	FGT_SyncAliases();
	r = FGT_BeginRec( FGT_REC_USERINFO );
	FGT_PutInt( clientNum );
	FGT_PutStr( userinfo ? userinfo : "" );
	FGT_EndRec( r );
}

static void FGT_ArgsLine( char *line, int size )
{
	int i, argc = Cmd_Argc();
	line[0] = '\0';
	for ( i = 0; i < argc; i++ )
	{
		if ( i > 0 ) Q_strcat( line, size, " " );
		Q_strcat( line, size, Cmd_Argv( i ) );
	}
}

static void FGT_RecordConsoleCommand( void )
{
	char line[1024];
	int  r;
	if ( !s_fgt.recording || Cmd_Argc() <= 0 ) return;
	FGT_ArgsLine( line, sizeof( line ) );
	r = FGT_BeginRec( FGT_REC_CONSOLECMD );
	FGT_PutStr( line );
	FGT_EndRec( r );
}

static void FGT_RecordClientCommand( int clientNum )
{
	char line[1024];
	int  r;
	if ( !s_fgt.recording ) return;
	FGT_SyncAliases();
	FGT_ArgsLine( line, sizeof( line ) );
	r = FGT_BeginRec( FGT_REC_CLIENTCMD );
	FGT_PutInt( clientNum );
	FGT_PutStr( line );
	FGT_EndRec( r );
}

static void FGT_RecordClientThink( int clientNum, const fakk_usercmd_t *fcmd )
{
	int r;
	if ( !s_fgt.recording || !fcmd ) return;
	FGT_SyncAliases();
	r = FGT_BeginRec( FGT_REC_CLIENTTHINK );
	FGT_PutInt( clientNum );
	FGT_WriteBytes( fcmd, sizeof( fakk_usercmd_t ) );
	FGT_EndRec( r );
}

/* the file contents go into the trace, so the segment replays without it */
static void FGT_PutFile( const char *path )
{
	void *data = NULL;
	int   len = ( path && path[0] ) ? FS_ReadFile( path, &data ) : -1;
	if ( len > 0 && data )
	{
		FGT_PutBlob( data, len );
	}
	else
	{
		FGT_PutInt( 0 );
	}
	if ( data ) FS_FreeFile( data );
}

static void FGT_RecordPersist( const char *path )
{
	int r;
	if ( !s_fgt.recording ) return;
	FGT_SyncAliases();
	r = FGT_BeginRec( FGT_REC_PERSIST );
	FGT_PutStr( path );
	FGT_PutFile( path );
	FGT_EndRec( r );
}

static void FGT_RecordLoadLevel( const char *path, int savedTime, const char *portals )
{
	int r;
	if ( !s_fgt.recording ) return;
	FGT_SyncAliases();
	r = FGT_BeginRec( FGT_REC_LOADLEVEL );
	FGT_PutStr( path );
	FGT_PutInt( savedTime );
	FGT_PutFile( path );
	FGT_PutFile( portals );
	FGT_EndRec( r );
}

static void FGT_RecordRunFrame( int levelTime, int frameTime )
{
	if ( !s_fgt.recording ) return;
	FGT_WriteFrame( levelTime, frameTime );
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
 * Recording commands
 * -------------------------------------------------------------------------- */

static void SV_FGame_Record_f( void )
{
	if ( Cmd_Argc() < 2 )
	{
		Com_Printf( "Usage: fgame_record <trace_name>   (starts at the next map load: map, devmap or a save load)\n" );
		return;
	}
	FGT_StopRecording();
	s_fgt.recBase[0] = '\0';
	s_fgt.recSegment = 0;
	Cvar_Set( "sv_fgame_record", Cmd_Argv( 1 ) );
	Com_Printf( "fgame_record: armed '%s', recording starts at the next map load\n", Cmd_Argv( 1 ) );
}

static void SV_FGame_Stop_f( void )
{
	qboolean was = s_fgt.recording;
	Cvar_Set( "sv_fgame_record", "" );
	FGT_StopRecording();
	if ( !was )
	{
		Com_Printf( "fgame_stop: not recording\n" );
	}
	else if ( s_fgt.recSegment > 1 )
	{
		Com_Printf( "fgame_stop: '%s' has %d segments\n", s_fgt.recBase, s_fgt.recSegment );
	}
	s_fgt.recBase[0] = '\0';
	s_fgt.recSegment = 0;
}

/* --------------------------------------------------------------------------
 * Replay
 * -------------------------------------------------------------------------- */

typedef struct
{
	const byte *p;
	int         left;
	qboolean    bad;
} fgt_reader_t;

static void FGT_Get( fgt_reader_t *r, void *out, int len )
{
	if ( r->bad || len < 0 || len > r->left )
	{
		r->bad = qtrue;
		if ( out && len > 0 ) Com_Memset( out, 0, len );
		return;
	}
	if ( out ) Com_Memcpy( out, r->p, len );
	r->p += len;
	r->left -= len;
}

static int FGT_GetInt( fgt_reader_t *r )
{
	int v = 0;
	FGT_Get( r, &v, 4 );
	return v;
}

static void FGT_GetStr( fgt_reader_t *r, char *out, int outSize )
{
	unsigned short n = 0;
	FGT_Get( r, &n, 2 );
	if ( r->bad || n > r->left )
	{
		r->bad = qtrue;
		out[0] = '\0';
		return;
	}
	Q_strncpyz( out, (const char *)r->p, ( n + 1 < outSize ) ? n + 1 : outSize );
	r->p += n;
	r->left -= n;
}

/* a blob from the trace written back to a file the game can read */
static qboolean FGT_GetFileTo( fgt_reader_t *r, const char *qpath )
{
	int len = FGT_GetInt( r );
	if ( r->bad || len <= 0 || len > r->left ) return qfalse;
	FS_WriteFile( qpath, r->p, len );
	r->p += len;
	r->left -= len;
	return qtrue;
}

/* a GALIASES record's table put back in place of the current one */
static void FGT_RestoreAliases( const byte *p, int len )
{
	fgt_reader_t r;
	int          i, n;
	r.p = p;
	r.left = len;
	r.bad = qfalse;
	n = FGT_GetInt( &r );
	TIKI_GlobalAlias_Clear();
	for ( i = 0; i < n && !r.bad; i++ )
	{
		char alias[128], name[128];
		FGT_GetStr( &r, alias, sizeof( alias ) );
		FGT_GetStr( &r, name, sizeof( name ) );
		TIKI_GlobalAlias_Add( alias, name, "" );
	}
}

/* replay: the INIT record restarts the game; the table the recording had for its Init goes back first */
static void FGT_ReplayAliasesForInit( void )
{
	if ( s_fgt.replaying && s_fgtAliasInit )
	{
		FGT_RestoreAliases( s_fgtAliasInit, s_fgtAliasInitLen );
	}
}

static void SV_FGame_Replay_f( void )
{
	char         traceName[64], outName[80], path[MAX_QPATH];
	void        *raw = NULL;
	int          len, pos, frames = 0;
	unsigned int magic = 0;
	const byte  *data;
	qboolean     ok = qtrue;

	if ( Cmd_Argc() < 2 )
	{
		Com_Printf( "Usage: fgame_replay <trace_name> [outname]   (load the trace's map first)\n" );
		return;
	}
	if ( !SV_FGame_Active() || !s_fge )
	{
		Com_Printf( "fgame_replay: load the target map first before replaying\n" );
		return;
	}
	if ( s_fgt.recording )
	{
		/* never let a replay end up in a recording */
		s_fgt.recording = qfalse;
		FGT_CloseWriter( qfalse );
		Cvar_Set( "sv_fgame_record", "" );
		Com_Printf( "fgame_replay: cancelled the running recording\n" );
	}

	Q_strncpyz( traceName, Cmd_Argv( 1 ), sizeof( traceName ) );
	if ( Cmd_Argc() > 2 )
	{
		Q_strncpyz( outName, Cmd_Argv( 2 ), sizeof( outName ) );
	}
	else
	{
		Com_sprintf( outName, sizeof( outName ), "%s_replay", traceName );
	}
	Com_sprintf( path, sizeof( path ), "fgame_traces/%s.fgt", traceName );
	len = FS_ReadFile( path, &raw );
	if ( len < 4 || !raw )
	{
		if ( raw ) FS_FreeFile( raw );
		Com_Printf( "fgame_replay: could not read '%s'\n", path );
		return;
	}
	data = (const byte *)raw;
	Com_Memcpy( &magic, data, 4 );
	if ( magic != FGT_MAGIC_V3 )
	{
		FS_FreeFile( raw );
		Com_Printf( "fgame_replay: '%s' is not an FGT3 trace (older traces can't be replayed; record it again)\n", path );
		return;
	}

	FGT_OpenWriter( outName );
	s_fgt.replaying = qtrue;
	pos = 4;
	while ( ok && pos + 5 <= len )
	{
		byte         tag = data[pos];
		int          recLen;
		fgt_reader_t r;

		Com_Memcpy( &recLen, data + pos + 1, 4 );
		if ( recLen < 0 || pos + 5 + recLen > len )
		{
			Com_Printf( "fgame_replay: '%s' is truncated at byte %d\n", path, pos );
			break;
		}
		r.p = data + pos + 5;
		r.left = recLen;
		r.bad = qfalse;
		pos += 5 + recLen;

		switch ( tag )
		{
		case FGT_REC_HEADER:
			break; /* the output has its own header */

		case FGT_REC_GALIASES:
			FGT_RestoreAliases( r.p, r.left );
			s_fgtAliasInit = r.p; /* again at the game's Init, if an INIT record follows */
			s_fgtAliasInitLen = r.left;
			continue;

		case FGT_REC_INIT:
		{
			/* restart the game as a map load does: a fresh copy of the DLL (Cleanup and Init on the same
			   copy aren't supported; the retail DLL loses its event table) */
			int startTime = FGT_GetInt( &r );
			s_fgtReplaySeed = FGT_GetInt( &r );
			FGT_CopyRec( tag, data + pos - recLen, recLen );
			FGT_ResetDelta();
			SV_FGame_ShutdownProgs();
			svs.time = startTime;
			SV_FGame_InitProgs();
			if ( !s_fge )
			{
				ok = qfalse;
			}
			break;
		}
		case FGT_REC_SPAWN:
		{
			char mapBuf[64];
			int  levelTime, mapLen;
			FGT_GetStr( &r, mapBuf, sizeof( mapBuf ) );
			levelTime = FGT_GetInt( &r );
			/* a level change names the spawn point: "map$target" */
			mapLen = strchr( mapBuf, '$' ) ? (int)( strchr( mapBuf, '$' ) - mapBuf ) : (int)strlen( mapBuf );
			if ( mapLen != (int)strlen( sv_mapname->string ) || Q_stricmpn( mapBuf, sv_mapname->string, mapLen ) != 0 )
			{
				Com_Printf( "fgame_replay: '%s' spawns map '%s', but '%s' is loaded; stopping\n",
				            traceName, mapBuf, sv_mapname->string );
				ok = qfalse;
				break;
			}
			FGT_CopyRec( tag, data + pos - recLen, recLen );
			svs.time = levelTime;
			FGT_ResetSideEffects(); /* as FGT_RecordSpawn: what the spawn notes belongs to frame 1 */
			SV_FGame_SpawnEntities( mapBuf );
			break;
		}
		case FGT_REC_CONNECT:
		{
			int clientNum = FGT_GetInt( &r );
			int ft = FGT_GetInt( &r );
			if ( s_fge->ClientConnect ) s_fge->ClientConnect( clientNum, ft ? qtrue : qfalse );
			break;
		}
		case FGT_REC_BEGIN:
		{
			int             clientNum = FGT_GetInt( &r );
			fakk_usercmd_t fcmd;
			gentity_t      *ent;
			FGT_Get( &r, &fcmd, sizeof( fcmd ) );
			ent = SV_FGame_GentityNum( clientNum );
			if ( s_fge->ClientBegin && ent ) s_fge->ClientBegin( ent, &fcmd );
			break;
		}
		case FGT_REC_USERINFO:
		{
			int        clientNum = FGT_GetInt( &r );
			char       ui[MAX_INFO_STRING];
			gentity_t *ent;
			FGT_GetStr( &r, ui, sizeof( ui ) );
			ent = SV_FGame_GentityNum( clientNum );
			if ( s_fge->ClientUserinfoChanged && ent ) s_fge->ClientUserinfoChanged( ent, ui );
			break;
		}
		case FGT_REC_CONSOLECMD:
		{
			char line[1024];
			FGT_GetStr( &r, line, sizeof( line ) );
			Cmd_TokenizeString( line );
			if ( s_fge->ConsoleCommand ) s_fge->ConsoleCommand();
			break;
		}
		case FGT_REC_CLIENTCMD:
		{
			int        clientNum = FGT_GetInt( &r );
			char       line[1024];
			gentity_t *ent;
			FGT_GetStr( &r, line, sizeof( line ) );
			ent = SV_FGame_GentityNum( clientNum );
			if ( s_fge->ClientCommand && ent )
			{
				Cmd_TokenizeString( line );
				s_fge->ClientCommand( ent );
			}
			break;
		}
		case FGT_REC_CLIENTTHINK:
		{
			int             clientNum = FGT_GetInt( &r );
			fakk_usercmd_t fcmd;
			gentity_t      *ent;
			FGT_Get( &r, &fcmd, sizeof( fcmd ) );
			ent = SV_FGame_GentityNum( clientNum );
			if ( s_fge->ClientThink && ent ) s_fge->ClientThink( ent, &fcmd );
			break;
		}
		case FGT_REC_PERSIST:
		{
			char orig[MAX_QPATH];
			FGT_GetStr( &r, orig, sizeof( orig ) );
			FGT_CopyRec( tag, data + pos - recLen, recLen );
			if ( FGT_GetFileTo( &r, "fgame_traces/replay_tmp/persistant.sav" ) && s_fge->ReadPersistant )
			{
				if ( !s_fge->ReadPersistant( "fgame_traces/replay_tmp/persistant.sav" ) )
				{
					Com_Printf( "fgame_replay: the game could not read the persistant data from '%s'\n", orig );
				}
			}
			break;
		}
		case FGT_REC_LOADLEVEL:
		{
			char orig[MAX_QPATH];
			int  savedTime;
			FGT_GetStr( &r, orig, sizeof( orig ) );
			savedTime = FGT_GetInt( &r );
			FGT_CopyRec( tag, data + pos - recLen, recLen );
			if ( FGT_GetFileTo( &r, "fgame_traces/replay_tmp/level.sav" ) && s_fge->ReadLevel )
			{
				if ( savedTime > 0 ) svs.time = savedTime;
				if ( !s_fge->ReadLevel( "fgame_traces/replay_tmp/level.sav" ) )
				{
					Com_Printf( "fgame_replay: the game could not read the level '%s'; stopping\n", orig );
					ok = qfalse;
					break;
				}
			}
			if ( FGT_GetFileTo( &r, "fgame_traces/replay_tmp/portals.dat" ) )
			{
				SV_FGame_ReadPortals( "fgame_traces/replay_tmp/portals.dat" );
			}
			break;
		}
		case FGT_REC_RUNFRAME:
		{
			int levelTime = FGT_GetInt( &r );
			int frameTime = FGT_GetInt( &r );
			if ( s_fge->PrepFrame ) s_fge->PrepFrame();
			if ( s_fge->RunFrame ) s_fge->RunFrame( levelTime, frameTime );
			FGT_WriteFrame( levelTime, frameTime );
			frames++;
			break;
		}
		default:
			Com_Printf( "fgame_replay: unknown record %d in '%s' at byte %d; stopping\n", tag, path, pos - recLen - 5 );
			ok = qfalse;
			break;
		}
		if ( r.bad )
		{
			Com_Printf( "fgame_replay: bad record %d in '%s'; stopping\n", tag, path );
			ok = qfalse;
		}
		s_fgtAliasInit = NULL;
	}
	s_fgtAliasInit = NULL;

	s_fgt.replaying = qfalse;
	FGT_CloseWriter( qtrue );
	FS_FreeFile( raw );
	Com_Printf( "fgame_replay: '%s' replayed %d frames%s -> fgame_traces/%s.fgt\n",
	            traceName, frames, ok ? "" : " (stopped early)", outName );
}

#endif /* __SV_GAME_TRACE_H__ */
