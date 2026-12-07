/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

/*
 * sv_fgame.c -- Native GetGameApi (FAKK2 / Alice) server bridge.
 * Coexists with Q3A's VM_Create("qagame") path; enabled via `sv_fgame 1`.
 */

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

#include <stdarg.h>
#include "server.h"
#include "sv_fgame_public.h"

cvar_t *sv_fgame = NULL;

static fgame_import_t s_fgi;
static fgame_export_t *s_fge = NULL;

#ifdef _WIN32
static HMODULE s_fgameDll = NULL;
#else
static void *s_fgameDll = NULL;
#endif

static fgame_debugline_t *s_fgameDebugLines = NULL;
static int s_fgameNumDebugLines = 0;

/* -------------------------------------------------------------------------
 * Helpers
 * ------------------------------------------------------------------------- */

fgame_gentity_t *SV_FGame_GentityNum( int num )
{
	if ( !s_fge || !s_fge->gentities || num < 0 || num >= s_fge->max_entities )
	{
		return NULL;
	}
	return (fgame_gentity_t *)( (byte *)s_fge->gentities + s_fge->gentitySize * num );
}

int SV_FGame_NumForGentity( const fgame_gentity_t *ent )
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

	if ( !name || !name[0] )
	{
		return 0;
	}
	for ( i = 1; i < max && ( start + i ) < MAX_CONFIGSTRINGS; i++ )
	{
		if ( !sv.configstrings[start + i] || !sv.configstrings[start + i][0] )
		{
			SV_SetConfigstring( start + i, name );
			return i;
		}
		if ( !strcmp( sv.configstrings[start + i], name ) )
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
		gamedir = BASEGAME;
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
	if ( index < 0 || index >= MAX_CONFIGSTRINGS )
	{
		return "";
	}
	return sv.configstrings[index] ? sv.configstrings[index] : "";
}

static void FG_SetBrushModel( fgame_gentity_t *ent, const char *name )
{
	clipHandle_t h;
	vec3_t mins, maxs;

	if ( !ent || !name )
	{
		return;
	}
	if ( name[0] != '*' )
	{
		Com_Error( ERR_DROP, "FG_SetBrushModel: %s isn't a brush model", name );
		return;
	}
	ent->s.modelindex = atoi( name + 1 );
	h = CM_InlineModel( ent->s.modelindex );
	CM_ModelBounds( h, mins, maxs );
	VectorCopy( mins, ent->mins );
	VectorCopy( maxs, ent->maxs );
	ent->bmodel = qtrue;
	ent->contents = -1;
}

static void FG_Trace( trace_t *result, const vec3_t start, const vec3_t mins, const vec3_t maxs,
                      const vec3_t end, int passEntityNum, int contentmask, qboolean cylinder )
{
	if ( !mins )
	{
		mins = vec3_origin;
	}
	if ( !maxs )
	{
		maxs = vec3_origin;
	}
	CM_BoxTrace( result, start, end, (float *)mins, (float *)maxs, 0, contentmask, cylinder );
	if ( result->fraction < 1.0f )
	{
		result->entityNum = ENTITYNUM_WORLD;
	}
	(void)passEntityNum;
}

static int FG_PointContents( const vec3_t point, int passEntityNum )
{
	(void)passEntityNum;
	return CM_PointContents( point, 0 );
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

static void FG_AdjustAreaPortalState( fgame_gentity_t *ent, qboolean open )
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

static void FG_LinkEntity( fgame_gentity_t *ent )
{
	int leafnum;

	if ( !ent )
	{
		return;
	}
	VectorAdd( ent->currentOrigin, ent->mins, ent->absmin );
	VectorAdd( ent->currentOrigin, ent->maxs, ent->absmax );
	leafnum = CM_PointLeafnum( ent->currentOrigin );
	ent->areanum = CM_LeafArea( leafnum );
	ent->linked = qtrue;
	ent->linkcount++;
}

static void FG_UnlinkEntity( fgame_gentity_t *ent )
{
	if ( ent )
	{
		ent->linked = qfalse;
	}
}

static int FG_AreaEntities( vec3_t mins, vec3_t maxs, int *list, int maxcount )
{
	(void)mins;
	(void)maxs;
	(void)list;
	(void)maxcount;
	return 0;
}

static void FG_ClipToEntity( trace_t *trace, const vec3_t start, const vec3_t mins, const vec3_t maxs,
                             const vec3_t end, int entityNum, int contentmask )
{
	fgame_gentity_t *ent = SV_FGame_GentityNum( entityNum );
	clipHandle_t h;

	if ( !ent )
	{
		Com_Memset( trace, 0, sizeof( *trace ) );
		trace->fraction = 1.0f;
		return;
	}
	h = ent->bmodel ? CM_InlineModel( ent->s.modelindex ) : CM_TempBoxModel( ent->mins, ent->maxs, qfalse );
	CM_TransformedBoxTrace( trace, start, end, (float *)( mins ? mins : vec3_origin ),
	                        (float *)( maxs ? maxs : vec3_origin ), h, contentmask,
	                        ent->currentOrigin, ent->currentAngles, qfalse );
	if ( trace->fraction < 1.0f )
	{
		trace->entityNum = entityNum;
	}
}

static int FG_ImageIndex( const char *name )
{
	(void)name;
	return 0;
}

static int FG_ItemIndex( const char *name )
{
	return SV_FGame_FindConfigstringIndex( name, CS_ITEMS, MAX_ITEMS );
}

static int FG_SoundIndex( const char *name )
{
	return SV_FGame_FindConfigstringIndex( name, CS_SOUNDS, MAX_SOUNDS );
}

static int FG_ModelIndex( const char *name )
{
	return SV_FGame_FindConfigstringIndex( name, CS_MODELS, MAX_MODELS );
}

static void FG_SetLightStyle( int i, const char *data )
{
	(void)i;
	(void)data;
}

static const char *FG_GameDir( void )
{
	const char *gd = Cvar_VariableString( "fs_game" );
	if ( !gd || !gd[0] )
	{
		gd = Cvar_VariableString( "fs_basegame" );
	}
	return ( gd && gd[0] ) ? gd : BASEGAME;
}

/* --- TIKI stubs (logged on first use so Milestone 3 bring-up is transparent) --- */

static qboolean FG_IsModel( int index )
{
	Com_Printf( "[FG_STUB] IsModel(%d)\n", index );
	return qfalse;
}

static void FG_SetModel( fgame_gentity_t *ent, const char *name )
{
	Com_Printf( "[FG_STUB] setmodel(%d, '%s')\n", ent ? ent->s.number : -1, name ? name : "(null)" );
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
}

static int FG_NumAnims( int modelindex ) { (void)modelindex; return 0; }
static int FG_NumSkins( int modelindex ) { (void)modelindex; return 0; }
static int FG_NumSurfaces( int modelindex ) { (void)modelindex; return 0; }
static int FG_NumTags( int modelindex ) { (void)modelindex; return 0; }
static qboolean FG_InitCommands( int modelindex, fgame_tiki_cmd_t *tiki_cmd )
{
	(void)modelindex;
	if ( tiki_cmd ) tiki_cmd->num_cmds = 0;
	return qfalse;
}
static void FG_CalculateBounds( int modelindex, float scale, vec3_t mins, vec3_t maxs )
{
	(void)modelindex; (void)scale;
	VectorClear( mins ); VectorClear( maxs );
}

static const char *FG_Anim_NameForNum( int m, int a ) { (void)m; (void)a; return ""; }
static int FG_Anim_NumForName( int m, const char *n )
{
	Com_Printf( "[FG_STUB] Anim_NumForName(%d, '%s')\n", m, n ? n : "(null)" );
	return -1;
}
static int FG_Anim_Random( int m, const char *n ) { (void)m; (void)n; return -1; }
static int FG_Anim_NumFrames( int m, int a ) { (void)m; (void)a; return 0; }
static float FG_Anim_Time( int m, int a ) { (void)m; (void)a; return 0.0f; }
static void FG_Anim_Delta( int m, int a, vec3_t d ) { (void)m; (void)a; VectorClear( d ); }
static void FG_Anim_AbsoluteDelta( int m, int a, vec3_t d ) { (void)m; (void)a; VectorClear( d ); }
static int FG_Anim_Flags( int m, int a ) { (void)m; (void)a; return 0; }
static qboolean FG_Anim_HasCommands( int m, int a ) { (void)m; (void)a; return qfalse; }

static qboolean FG_Frame_Commands( int m, int a, int f, fgame_tiki_cmd_t *c )
{
	(void)m; (void)a; (void)f;
	if ( c ) c->num_cmds = 0;
	return qfalse;
}
static void FG_Frame_Delta( int m, int a, int f, vec3_t d ) { (void)m; (void)a; (void)f; VectorClear( d ); }
static float FG_Frame_Time( int m, int a, int f ) { (void)m; (void)a; (void)f; return 0.0f; }
static void FG_Frame_Bounds( int m, int a, int f, float s, vec3_t mins, vec3_t maxs )
{
	(void)m; (void)a; (void)f; (void)s;
	VectorClear( mins ); VectorClear( maxs );
}

static int FG_Surface_NameToNum( int m, const char *n ) { (void)m; (void)n; return -1; }
static const char *FG_Surface_NumToName( int m, int n ) { (void)m; (void)n; return ""; }
static int FG_Surface_Flags( int m, int n ) { (void)m; (void)n; return 0; }
static int FG_Surface_NumSkins( int m, int n ) { (void)m; (void)n; return 0; }

static int FG_Tag_NumForName( int m, const char *n )
{
	Com_Printf( "[FG_STUB] Tag_NumForName(%d, '%s')\n", m, n ? n : "(null)" );
	return -1;
}
static const char *FG_Tag_NameForNum( int m, int n ) { (void)m; (void)n; return ""; }

static orientation_t FG_Tag_Orientation( int m, int a, int f, int n, float s, int *bt, vec4_t *bq )
{
	orientation_t o;
	(void)m; (void)a; (void)f; (void)n; (void)s; (void)bt; (void)bq;
	Com_Memset( &o, 0, sizeof( o ) );
	AxisClear( o.axis );
	return o;
}

static orientation_t FG_Tag_OrientationEx( int m, int a, int f, int n, float s, int *bt, vec4_t *bq,
                                           int ca, int cf, float cl, qboolean ul, qboolean ut,
                                           int ta, int tf, int tca, int tcf, float tcl )
{
	(void)ca; (void)cf; (void)cl; (void)ul; (void)ut; (void)ta; (void)tf; (void)tca; (void)tcf; (void)tcl;
	return FG_Tag_Orientation( m, a, f, n, s, bt, bq );
}

/* --- Alias & Sound stubs --- */

static qboolean FG_Alias_Add( int m, const char *al, const char *n, const char *p )
{
	(void)m; (void)al; (void)n; (void)p; return qfalse;
}
static const char *FG_Alias_FindRandom( int m, const char *al )
{
	Com_Printf( "[FG_STUB] Alias_FindRandom(%d, '%s')\n", m, al ? al : "(null)" );
	return NULL;
}
static void FG_Alias_Dump( int m ) { (void)m; }
static void FG_Alias_Clear( int m ) { (void)m; }
static const char *FG_Alias_FindDialog( int m, const char *al, int r, int e )
{
	(void)m; (void)al; (void)r; (void)e; return NULL;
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
	if ( modelindex > 0 && ( CS_MODELS + modelindex ) < MAX_CONFIGSTRINGS )
	{
		return sv.configstrings[CS_MODELS + modelindex];
	}
	return "";
}

static qboolean FG_GlobalAlias_Add( const char *al, const char *n, const char *p )
{
	(void)al; (void)n; (void)p; return qfalse;
}
static const char *FG_GlobalAlias_FindRandom( const char *al ) { (void)al; return NULL; }
static void FG_GlobalAlias_Dump( void ) {}
static void FG_GlobalAlias_Clear( void ) {}

static void FG_CenterPrintf( fgame_gentity_t *ent, const char *fmt, ... )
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

static void FG_LocationPrintf( fgame_gentity_t *ent, int x, int y, const char *fmt, ... )
{
	va_list argptr;
	char msg[1024];
	int clientNum;

	(void)x; (void)y;
	if ( !ent ) return;
	clientNum = SV_FGame_NumForGentity( ent );
	if ( clientNum < 0 || clientNum >= sv_maxclients->integer ) return;
	va_start( argptr, fmt );
	Q_vsnprintf( msg, sizeof( msg ), fmt, argptr );
	va_end( argptr );
	SV_GameSendServerCommand( clientNum, va( "cp \"%s\"", msg ) );
}

static void FG_Sound( vec3_t *org, int entnum, int channel, const char *sound_name, float volume, float attenuation )
{
	(void)org; (void)entnum; (void)channel; (void)sound_name; (void)volume; (void)attenuation;
}
static void FG_StopSound( int entnum, int channel ) { (void)entnum; (void)channel; }
static float FG_SoundLength( const char *path ) { (void)path; return 0.0f; }
static byte *FG_SoundAmplitudes( const char *name, int *num )
{
	(void)name;
	if ( num ) *num = 0;
	return NULL;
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

static void FG_LocateGameData( fgame_gentity_t *gEnts, int numGEntities, int sizeofGEntity_t,
                                 fgame_playerState_t *clients, int sizeofGameClient )
{
	sv.gentities = (sharedEntity_t *)gEnts;
	sv.gentitySize = sizeofGEntity_t;
	sv.num_entities = numGEntities;
	sv.gameClients = (playerState_t *)clients;
	sv.gameClientSize = sizeofGameClient;
}

static void FG_SetFarPlane( int farplane )
{
	Cvar_Set( "r_farplane", va( "%i", farplane ) );
}

static void FG_SetSkyPortal( qboolean skyportal )
{
	Cvar_Set( "r_skyportal", skyportal ? "1" : "0" );
}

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
	s_fgi.setConfigstring = SV_SetConfigstring;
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
}

/* -------------------------------------------------------------------------
 * Lifecycle
 * ------------------------------------------------------------------------- */

qboolean SV_FGame_Active( void )
{
	return s_fge != NULL;
}

qboolean SV_FGame_Enabled( void )
{
	if ( !sv_fgame )
	{
		sv_fgame = Cvar_Get( "sv_fgame", "0", CVAR_LATCH );
	}
	return sv_fgame && sv_fgame->integer != 0;
}

void SV_FGame_InitProgs( void )
{
#ifdef _WIN32
	GetGameApi_t getGameApi;
	const char *gamedirs[3];
	const char *dllNames[2] = { "gamex86.dll", "fgamex86.dll" };
	const char *loadedName = NULL;
	char dllPath[MAX_OSPATH];
	int i, j;

	if ( s_fge )
	{
		SV_FGame_ShutdownProgs();
	}

	gamedirs[0] = Cvar_VariableString( "fs_game" );
	gamedirs[1] = Cvar_VariableString( "fs_basegame" );
	gamedirs[2] = BASEGAME;

	for ( j = 0; j < 2 && !s_fgameDll; j++ )
	{
		for ( i = 0; i < 3 && !s_fgameDll; i++ )
		{
			if ( !gamedirs[i] || !gamedirs[i][0] )
			{
				continue;
			}
			Com_sprintf( dllPath, sizeof( dllPath ), "%s\\%s", gamedirs[i], dllNames[j] );
			s_fgameDll = LoadLibraryA( dllPath );
			if ( s_fgameDll )
			{
				loadedName = dllPath;
			}
		}
		if ( !s_fgameDll )
		{
			s_fgameDll = LoadLibraryA( dllNames[j] );
			if ( s_fgameDll )
			{
				loadedName = dllNames[j];
			}
		}
	}
	if ( !s_fgameDll )
	{
		Com_Error( ERR_FATAL, "SV_FGame_InitProgs: failed to load gamex86.dll / fgamex86.dll" );
		return;
	}

	getGameApi = (GetGameApi_t)GetProcAddress( s_fgameDll, "GetGameAPI" );
	if ( !getGameApi )
	{
		getGameApi = (GetGameApi_t)GetProcAddress( s_fgameDll, "GetGameApi" );
	}
	if ( !getGameApi )
	{
		FreeLibrary( s_fgameDll );
		s_fgameDll = NULL;
		Com_Error( ERR_FATAL, "SV_FGame_InitProgs: GetGameAPI export not found in %s", loadedName );
		return;
	}

	SV_FGame_InitImports();
	s_fge = getGameApi( &s_fgi );
	if ( !s_fge || s_fge->apiversion != FGAME_API_VERSION )
	{
		int ver = s_fge ? s_fge->apiversion : -1;
		s_fge = NULL;
		FreeLibrary( s_fgameDll );
		s_fgameDll = NULL;
		Com_Error( ERR_FATAL, "SV_FGame_InitProgs: %s API version mismatch (%i != %i)",
		           loadedName, ver, FGAME_API_VERSION );
		return;
	}

	for ( i = 0; i < sv_maxclients->integer; i++ )
	{
		svs.clients[i].gentity = NULL;
	}

	Com_Printf( "----- SV_FGame_InitProgs: loaded %s (API v%i) -----\n", loadedName, s_fge->apiversion );
	s_fge->Init( svs.time, Com_Milliseconds() );
	if ( s_fge->gentities )
	{
		FG_LocateGameData( s_fge->gentities, s_fge->num_entities, s_fge->gentitySize,
		                   NULL, 0 );
	}
#else
	Com_Error( ERR_FATAL, "SV_FGame_InitProgs: native fgamex86.dll loader is Win32-only right now" );
#endif
}

void SV_FGame_ShutdownProgs( void )
{
	if ( s_fge )
	{
		if ( s_fge->Shutdown )
		{
			s_fge->Shutdown();
		}
		s_fge = NULL;
	}
#ifdef _WIN32
	if ( s_fgameDll )
	{
		FreeLibrary( s_fgameDll );
		s_fgameDll = NULL;
	}
#endif
}

void SV_FGame_SpawnEntities( const char *mapname )
{
	if ( s_fge && s_fge->SpawnEntities )
	{
		s_fge->SpawnEntities( mapname, CM_EntityString(), svs.time );
	}
}

char *SV_FGame_ClientConnect( int clientNum, qboolean firstTime )
{
	if ( s_fge && s_fge->ClientConnect )
	{
		return s_fge->ClientConnect( clientNum, firstTime );
	}
	return NULL;
}

void SV_FGame_ClientBegin( int clientNum )
{
	fgame_gentity_t *ent = SV_FGame_GentityNum( clientNum );
	if ( s_fge && s_fge->ClientBegin && ent )
	{
		s_fge->ClientBegin( ent, &svs.clients[clientNum].lastUsercmd );
	}
}

void SV_FGame_ClientUserinfoChanged( int clientNum )
{
	fgame_gentity_t *ent = SV_FGame_GentityNum( clientNum );
	if ( s_fge && s_fge->ClientUserinfoChanged && ent )
	{
		s_fge->ClientUserinfoChanged( ent, svs.clients[clientNum].userinfo );
	}
}

void SV_FGame_ClientDisconnect( int clientNum )
{
	fgame_gentity_t *ent = SV_FGame_GentityNum( clientNum );
	if ( s_fge && s_fge->ClientDisconnect && ent )
	{
		s_fge->ClientDisconnect( ent );
	}
}

void SV_FGame_ClientCommand( int clientNum )
{
	fgame_gentity_t *ent = SV_FGame_GentityNum( clientNum );
	if ( s_fge && s_fge->ClientCommand && ent )
	{
		s_fge->ClientCommand( ent );
	}
}

void SV_FGame_ClientThink( int clientNum, usercmd_t *cmd )
{
	fgame_gentity_t *ent = SV_FGame_GentityNum( clientNum );
	if ( s_fge && s_fge->ClientThink && ent )
	{
		s_fge->ClientThink( ent, cmd );
	}
}

void SV_FGame_RunFrame( int levelTime, int frameTime )
{
	if ( !s_fge ) return;
	if ( s_fge->PrepFrame )
	{
		s_fge->PrepFrame();
	}
	if ( s_fge->RunFrame )
	{
		s_fge->RunFrame( levelTime, frameTime );
	}
}

qboolean SV_FGame_ConsoleCommand( void )
{
	if ( s_fge && s_fge->ConsoleCommand )
	{
		return s_fge->ConsoleCommand();
	}
	return qfalse;
}
