/*
 * qcommon/tiki.c -- Shared Engine TIKI & Alias subsystem for hazardkdrive.
 */

#include <ctype.h>
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "../qcommon/q_shared.h"
#include "qcommon.h"
#include "tiki.h"

/* -------------------------------------------------------------------------
 * Internal structures
 * ------------------------------------------------------------------------- */

#define TIKI_MAX_DEFINES       128
#define TIKI_MAX_SURFS_PARSE   64
#define TIKI_MAX_ANIMS_PARSE   1024
#define TIKI_MAX_CMDS_STORE    2048
#define TIKI_MAX_ALIASES       1024

typedef struct
{
	char key[64];
	char val[256];
} tiki_define_t;

typedef struct
{
	int  frameNum;
	int  numArgs;
	char **args;
} tiki_stored_cmd_t;

typedef struct
{
	char   alias[64];
	char   name[128];
	float  weight;
} tiki_alias_entry_t;

typedef struct
{
	char              name[128];
	qboolean          inUse;
	int               refCount;
	dtiki_t    *dtiki; /* contiguous block matching alice_tiki.h */

	tiki_stored_cmd_t *serverInitCmds;
	int                numServerInitCmds;
	tiki_stored_cmd_t *clientInitCmds;
	int                numClientInitCmds;

	tiki_stored_cmd_t **animServerCmds;
	int                *animNumServerCmds;
	tiki_stored_cmd_t **animClientCmds;
	int                *animNumClientCmds;

	tiki_alias_entry_t *aliases;
	int                 numAliases;
	int                 maxAliases;
} tiki_slot_t;

typedef struct
{
	char     name[128];
	qboolean inUse;
	void    *data;
	int      size;
} tiki_skel_slot_t;

typedef struct
{
	char     name[128];
	qboolean inUse;
	qboolean isSkel;
	void    *data;
	int      size;
} tiki_anim_slot_t;

static tiki_slot_t      s_tikis[TIKI_MAX_MODELS];
static tiki_skel_slot_t s_skels[TIKI_MAX_SKELS];
static tiki_anim_slot_t s_anims[TIKI_MAX_ANIMS];

static tiki_alias_entry_t s_globalAliases[TIKI_MAX_ALIASES];
static int                s_numGlobalAliases = 0;

/* -------------------------------------------------------------------------
 * String / path helpers
 * ------------------------------------------------------------------------- */

static void TIKI_NormalizePath( const char *in, char *out, int outSize )
{
	int i = 0;
	if ( !in )
	{
		out[0] = '\0';
		return;
	}
	while ( in[i] && i < outSize - 1 )
	{
		char c = in[i];
		if ( c == '\\' ) c = '/';
		out[i] = (char)tolower( (unsigned char)c );
		i++;
	}
	out[i] = '\0';
}

static void *TIKI_Alloc( int size )
{
	void *p = calloc( 1, (size_t)( size > 0 ? size : 1 ) );
	if ( !p )
	{
		Com_Error( ERR_FATAL, "TIKI_Alloc: out of memory (%d bytes)", size );
	}
	return p;
}

static void TIKI_Free( void *p )
{
	free( p );
}

static char *TIKI_StrDup( const char *s )
{
	int len = (int)strlen( s ) + 1;
	char *p = (char *)TIKI_Alloc( len );
	Com_Memcpy( p, s, len );
	return p;
}

/* The setup's "path" goes in front of every skelmodel and animation name,
 * subfolders in the name included: item_healthplant.tik's
 * "healthplant/healthplant.tan" under "models/items/health". Taking a name
 * with a slash as already complete left that TIKI with no animations.
 * A "/" is added only if the path does not end in one (ammo_plasma.tik's
 * does): a second one would not be found in a pk3 (ref: 3f9bf932). */
static void TIKI_JoinPath( const char *baseDir, const char *file, char *out, int outSize )
{
	int len;

	if ( !baseDir || !baseDir[0] )
	{
		TIKI_NormalizePath( file, out, outSize );
		return;
	}
	len = (int)strlen( baseDir );
	if ( baseDir[len - 1] == '/' || baseDir[len - 1] == '\\' )
		Com_sprintf( out, outSize, "%s%s", baseDir, file );
	else
		Com_sprintf( out, outSize, "%s/%s", baseDir, file );
	TIKI_NormalizePath( out, out, outSize );
}

/* -------------------------------------------------------------------------
 * Binary .skb / .ska / .tan loaders
 * ------------------------------------------------------------------------- */

static int TIKI_RegisterSkel( const char *path )
{
	char norm[128];
	void *buf = NULL;
	int len, i, freeSlot = -1;
	skelHeader_t *hdr;

	TIKI_NormalizePath( path, norm, sizeof( norm ) );
	for ( i = 0; i < TIKI_MAX_SKELS; i++ )
	{
		if ( s_skels[i].inUse )
		{
			if ( !strcmp( s_skels[i].name, norm ) )
			{
				return i;
			}
		}
		else if ( freeSlot < 0 )
		{
			freeSlot = i;
		}
	}
	if ( freeSlot < 0 )
	{
		return -1;
	}

	len = FS_ReadFile( norm, &buf );
	if ( len <= (int)sizeof( skelHeader_t ) || !buf )
	{
		if ( buf ) FS_FreeFile( buf );
		return -1;
	}
	hdr = (skelHeader_t *)buf;
	if ( hdr->ident != *(const int *)"SKL " || ( hdr->version != TIKI_SKEL_VERSION && hdr->version != 2 ) )
	{
		Com_Printf( "TIKI_RegisterSkel: '%s' bad ident/version (%d)\n", norm, hdr->version );
		FS_FreeFile( buf );
		return -1;
	}

	s_skels[freeSlot].inUse = qtrue;
	Q_strncpyz( s_skels[freeSlot].name, norm, sizeof( s_skels[freeSlot].name ) );
	s_skels[freeSlot].size = len;
	s_skels[freeSlot].data = TIKI_Alloc( len );
	Com_Memcpy( s_skels[freeSlot].data, buf, len );
	FS_FreeFile( buf );
	return freeSlot;
}

static int TIKI_RegisterAnim( const char *path, qboolean *outIsSkel )
{
	char norm[128];
	void *buf = NULL;
	int len, i, freeSlot = -1;
	const int *ident;
	qboolean isSkel = qfalse;

	TIKI_NormalizePath( path, norm, sizeof( norm ) );
	for ( i = 0; i < TIKI_MAX_ANIMS; i++ )
	{
		if ( s_anims[i].inUse )
		{
			if ( !strcmp( s_anims[i].name, norm ) )
			{
				if ( outIsSkel ) *outIsSkel = s_anims[i].isSkel;
				return i;
			}
		}
		else if ( freeSlot < 0 )
		{
			freeSlot = i;
		}
	}
	if ( freeSlot < 0 )
	{
		return -1;
	}

	len = FS_ReadFile( norm, &buf );
	if ( len <= 64 || !buf )
	{
		if ( buf ) FS_FreeFile( buf );
		return -1;
	}
	ident = (const int *)buf;
	if ( *ident == *(const int *)"SKAN" )
	{
		isSkel = qtrue;
	}
	else if ( *ident == *(const int *)"TAN " )
	{
		isSkel = qfalse;
	}
	else
	{
		FS_FreeFile( buf );
		return -1;
	}

	s_anims[freeSlot].inUse = qtrue;
	s_anims[freeSlot].isSkel = isSkel;
	Q_strncpyz( s_anims[freeSlot].name, norm, sizeof( s_anims[freeSlot].name ) );
	s_anims[freeSlot].size = len;
	s_anims[freeSlot].data = TIKI_Alloc( len );
	Com_Memcpy( s_anims[freeSlot].data, buf, len );
	FS_FreeFile( buf );
	if ( outIsSkel ) *outIsSkel = isSkel;
	return freeSlot;
}

void *TIKI_GetSkel( int skelHandle )
{
	if ( skelHandle < 0 || skelHandle >= TIKI_MAX_SKELS || !s_skels[skelHandle].inUse )
	{
		return NULL;
	}
	return s_skels[skelHandle].data;
}

void *TIKI_GetAnim( int animHandle )
{
	if ( animHandle < 0 || animHandle >= TIKI_MAX_ANIMS || !s_anims[animHandle].inUse )
	{
		return NULL;
	}
	return s_anims[animHandle].data;
}

/* -------------------------------------------------------------------------
 * .tik Text Tokenizer / Preprocessor ($define, $include)
 * ------------------------------------------------------------------------- */

typedef struct
{
	const char *p;
	char       *buf;
} tiki_file_cursor_t;

typedef struct
{
	tiki_file_cursor_t stack[8];
	int                depth;
	tiki_define_t      defines[TIKI_MAX_DEFINES];
	int                numDefines;
	qboolean           hasUngot;
	char               ungot[1024];
} tiki_lexer_t;

static qboolean TIKI_Lexer_PushFile( tiki_lexer_t *lex, const char *path )
{
	void *raw = NULL;
	int len;
	char norm[128];

	if ( lex->depth >= 8 )
	{
		return qfalse;
	}
	TIKI_NormalizePath( path, norm, sizeof( norm ) );
	len = FS_ReadFile( norm, &raw );
	if ( len <= 0 || !raw )
	{
		if ( raw ) FS_FreeFile( raw );
		return qfalse;
	}
	lex->stack[lex->depth].buf = (char *)TIKI_Alloc( len + 1 );
	Com_Memcpy( lex->stack[lex->depth].buf, raw, len );
	lex->stack[lex->depth].buf[len] = '\0';
	lex->stack[lex->depth].p = lex->stack[lex->depth].buf;
	lex->depth++;
	FS_FreeFile( raw );
	return qtrue;
}

static void TIKI_Lexer_Destroy( tiki_lexer_t *lex )
{
	while ( lex->depth > 0 )
	{
		lex->depth--;
		TIKI_Free( lex->stack[lex->depth].buf );
	}
}

static void TIKI_Lexer_Expand( const tiki_lexer_t *lex, const char *in, char *out, int outSize )
{
	int oi = 0;
	const char *s = in;

	while ( *s && oi < outSize - 1 )
	{
		if ( *s == '$' )
		{
			const char *end = strchr( s + 1, '$' );
			if ( end && (int)( end - ( s + 1 ) ) < 64 )
			{
				char key[64];
				int klen = (int)( end - ( s + 1 ) );
				int i;
				Com_Memcpy( key, s + 1, klen );
				key[klen] = '\0';
				for ( i = lex->numDefines - 1; i >= 0; i-- )
				{
					if ( !Q_stricmp( lex->defines[i].key, key ) )
					{
						int vlen = (int)strlen( lex->defines[i].val );
						if ( oi + vlen < outSize - 1 )
						{
							Com_Memcpy( out + oi, lex->defines[i].val, vlen );
							oi += vlen;
						}
						s = end + 1;
						key[0] = '\0';
						break;
					}
				}
				if ( key[0] == '\0' )
				{
					continue;
				}
			}
		}
		out[oi++] = *s++;
	}
	out[oi] = '\0';
}

static qboolean TIKI_Lexer_NextRaw( tiki_lexer_t *lex, char *out, int outSize, qboolean crossLines )
{
	while ( lex->depth > 0 )
	{
		const char *p = lex->stack[lex->depth - 1].p;
		int len = 0;

		for ( ;; )
		{
			while ( *p && (unsigned char)*p <= ' ' )
			{
				if ( !crossLines && *p == '\n' )
				{
					lex->stack[lex->depth - 1].p = p;
					out[0] = '\0';
					return qfalse;
				}
				p++;
			}
			if ( p[0] == '/' && p[1] == '/' )
			{
				while ( *p && *p != '\n' ) p++;
				continue;
			}
			if ( p[0] == '/' && p[1] == '*' )
			{
				p += 2;
				while ( *p && !( p[0] == '*' && p[1] == '/' ) ) p++;
				if ( *p ) p += 2;
				continue;
			}
			break;
		}

		if ( !*p )
		{
			lex->depth--;
			TIKI_Free( lex->stack[lex->depth].buf );
			continue;
		}

		if ( *p == '"' )
		{
			p++;
			while ( *p && *p != '"' )
			{
				if ( len < outSize - 1 ) out[len++] = *p;
				p++;
			}
			if ( *p == '"' ) p++;
			out[len] = '\0';
			lex->stack[lex->depth - 1].p = p;
			return qtrue;
		}

		if ( *p == '{' || *p == '}' )
		{
			out[0] = *p++;
			out[1] = '\0';
			lex->stack[lex->depth - 1].p = p;
			return qtrue;
		}

		while ( *p && (unsigned char)*p > ' ' && *p != '{' && *p != '}' )
		{
			if ( p[0] == '/' && ( p[1] == '/' || p[1] == '*' ) ) break;
			if ( len < outSize - 1 ) out[len++] = *p;
			p++;
		}
		out[len] = '\0';
		lex->stack[lex->depth - 1].p = p;
		return qtrue;
	}
	out[0] = '\0';
	return qfalse;
}

static qboolean TIKI_Lexer_Next( tiki_lexer_t *lex, char *out, int outSize, qboolean crossLines )
{
	char raw[1024];

	if ( lex->hasUngot )
	{
		if ( !crossLines && lex->ungot[0] == '\n' )
		{
			return qfalse;
		}
		Q_strncpyz( out, lex->ungot, outSize );
		lex->hasUngot = qfalse;
		return qtrue;
	}

	for ( ;; )
	{
		if ( !TIKI_Lexer_NextRaw( lex, raw, sizeof( raw ), crossLines ) )
		{
			out[0] = '\0';
			return qfalse;
		}
		if ( !Q_stricmp( raw, "$include" ) )
		{
			char inc[256];
			if ( TIKI_Lexer_NextRaw( lex, inc, sizeof( inc ), qfalse ) )
			{
				TIKI_Lexer_PushFile( lex, inc );
			}
			continue;
		}
		if ( !Q_stricmp( raw, "$define" ) )
		{
			char k[64], v[256];
			if ( TIKI_Lexer_NextRaw( lex, k, sizeof( k ), qfalse ) &&
			     TIKI_Lexer_NextRaw( lex, v, sizeof( v ), qfalse ) &&
			     lex->numDefines < TIKI_MAX_DEFINES )
			{
				Q_strncpyz( lex->defines[lex->numDefines].key, k, sizeof( lex->defines[0].key ) );
				TIKI_Lexer_Expand( lex, v, lex->defines[lex->numDefines].val, sizeof( lex->defines[0].val ) );
				lex->numDefines++;
			}
			continue;
		}
		TIKI_Lexer_Expand( lex, raw, out, outSize );
		return qtrue;
	}
}

static void TIKI_Lexer_SkipLine( tiki_lexer_t *lex )
{
	char dummy[256];
	while ( TIKI_Lexer_Next( lex, dummy, sizeof( dummy ), qfalse ) ) {}
}

static void TIKI_Lexer_SkipBlock( tiki_lexer_t *lex )
{
	char tok[256];
	int depth = 1;
	while ( depth > 0 && TIKI_Lexer_Next( lex, tok, sizeof( tok ), qtrue ) )
	{
		if ( !strcmp( tok, "{" ) ) depth++;
		else if ( !strcmp( tok, "}" ) ) depth--;
	}
}

/* -------------------------------------------------------------------------
 * .tik Parser
 * ------------------------------------------------------------------------- */

typedef struct
{
	dtikisurface_t surfs[TIKI_MAX_SURFS_PARSE];
	int                  numSurfs;
	dtikisurface_t allSurf;
	qboolean             hasAllSurf;

	dtikianimdef_t anims[TIKI_MAX_ANIMS_PARSE];
	int                  numAnims;

	tiki_stored_cmd_t    serverInit[256];
	int                  numServerInit;
	tiki_stored_cmd_t    clientInit[256];
	int                  numClientInit;

	tiki_stored_cmd_t   *animServerCmds[TIKI_MAX_ANIMS_PARSE];
	int                  animNumServerCmds[TIKI_MAX_ANIMS_PARSE];
	tiki_stored_cmd_t   *animClientCmds[TIKI_MAX_ANIMS_PARSE];
	int                  animNumClientCmds[TIKI_MAX_ANIMS_PARSE];

	tiki_alias_entry_t   aliases[TIKI_MAX_ALIASES];
	int                  numAliases;

	char                 basePath[128];
	char                 skelName[128];
	int                  skelIndex;
	float                loadScale;
	float                lodScale;
	float                lodBias;
	float                lightOffset[3];
	float                loadOrigin[3];
	float                radius;
} tiki_parse_state_t;

static void TIKI_ParseAddAlias( tiki_parse_state_t *ps, const char *alias, const char *name, float weight )
{
	tiki_alias_entry_t *e;
	if ( ps->numAliases >= TIKI_MAX_ALIASES ) return;
	e = &ps->aliases[ps->numAliases++];
	Q_strncpyz( e->alias, alias, sizeof( e->alias ) );
	Q_strncpyz( e->name, name, sizeof( e->name ) );
	e->weight = weight > 0.0f ? weight : 1.0f;
}

static int TIKI_FindOrAddSurface( tiki_parse_state_t *ps, const char *name )
{
	int i;
	for ( i = 0; i < ps->numSurfs; i++ )
	{
		if ( !Q_stricmp( ps->surfs[i].name, name ) ) return i;
	}
	if ( ps->numSurfs >= TIKI_MAX_SURFS_PARSE ) return -1;
	i = ps->numSurfs++;
	Com_Memset( &ps->surfs[i], 0, sizeof( ps->surfs[i] ) );
	Q_strncpyz( ps->surfs[i].name, name, sizeof( ps->surfs[i].name ) );
	ps->surfs[i].damage_multiplier = 1.0f;
	return i;
}

static void TIKI_PopulateSurfacesFromSkel( tiki_parse_state_t *ps )
{
	const skelHeader_t *skel = (const skelHeader_t *)TIKI_GetSkel( ps->skelIndex );
	const uint8_t *p;
	int i;

	if ( !skel ) return;
	p = (const uint8_t *)skel + skel->ofsSurfaces;
	for ( i = 0; i < skel->numsurfaces; i++ )
	{
		const skelSurface_t *ss = (const skelSurface_t *)p;
		TIKI_FindOrAddSurface( ps, ss->name );
		p += ss->ofsEnd;
	}
}

static void TIKI_ParseSurfaceLine( tiki_parse_state_t *ps, tiki_lexer_t *lex )
{
	char surfName[64], cmd[64], arg[128];
	int targetIdx = -1, startIdx, endIdx, i;

	if ( !TIKI_Lexer_Next( lex, surfName, sizeof( surfName ), qfalse ) ) return;
	if ( !Q_stricmp( surfName, "all" ) )
	{
		startIdx = 0;
		endIdx = ps->numSurfs;
		ps->hasAllSurf = qtrue;
	}
	else
	{
		targetIdx = TIKI_FindOrAddSurface( ps, surfName );
		if ( targetIdx < 0 ) { TIKI_Lexer_SkipLine( lex ); return; }
		startIdx = targetIdx;
		endIdx = targetIdx + 1;
	}

	while ( TIKI_Lexer_Next( lex, cmd, sizeof( cmd ), qfalse ) )
	{
		if ( !Q_stricmp( cmd, "shader" ) )
		{
			if ( TIKI_Lexer_Next( lex, arg, sizeof( arg ), qfalse ) )
			{
				char resolved[128];
				if ( strchr( arg, '.' ) && ps->basePath[0] &&
				     arg[0] != '/' && arg[0] != '\\' &&
				     Q_stricmpn( arg, "models/", 7 ) != 0 &&
				     Q_stricmpn( arg, "textures/", 9 ) != 0 &&
				     Q_stricmpn( arg, "gfx/", 4 ) != 0 &&
				     Q_stricmpn( arg, "sprites/", 8 ) != 0 )
				{
					int blen = (int)strlen( ps->basePath );
					if ( ps->basePath[blen - 1] == '/' || ps->basePath[blen - 1] == '\\' )
						Com_sprintf( resolved, sizeof( resolved ), "%s%s", ps->basePath, arg );
					else
						Com_sprintf( resolved, sizeof( resolved ), "%s/%s", ps->basePath, arg );
				}
				else
				{
					Q_strncpyz( resolved, arg, sizeof( resolved ) );
				}
				for ( i = startIdx; i < endIdx; i++ )
				{
					if ( ps->surfs[i].numskins < TIKI_MAX_SKINS )
					{
						Q_strncpyz( ps->surfs[i].shader[ps->surfs[i].numskins++], resolved, 64 );
					}
				}
				if ( targetIdx < 0 && ps->allSurf.numskins < TIKI_MAX_SKINS )
				{
					Q_strncpyz( ps->allSurf.shader[ps->allSurf.numskins++], resolved, 64 );
				}
			}
		}
		else if ( !Q_stricmp( cmd, "flags" ) )
		{
			while ( TIKI_Lexer_Next( lex, arg, sizeof( arg ), qfalse ) )
			{
				int flag = 0;
				if ( !Q_stricmp( arg, "nomipmaps" ) ) flag = 0x100;
				else if ( !Q_stricmp( arg, "nopicmip" ) ) flag = 0x200;
				else if ( !Q_stricmp( arg, "nodraw" ) ) flag = 0x001;
				else if ( !Q_stricmp( arg, "two_sided" ) || !Q_stricmp( arg, "twosided" ) ) flag = 0x002;
				for ( i = startIdx; i < endIdx; i++ ) ps->surfs[i].flags |= flag;
				if ( targetIdx < 0 ) ps->allSurf.flags |= flag;
			}
		}
		else if ( !Q_stricmp( cmd, "damage" ) )
		{
			if ( TIKI_Lexer_Next( lex, arg, sizeof( arg ), qfalse ) )
			{
				float dmg = (float)atof( arg );
				for ( i = startIdx; i < endIdx; i++ ) ps->surfs[i].damage_multiplier = dmg;
				if ( targetIdx < 0 ) ps->allSurf.damage_multiplier = dmg;
			}
		}
	}
}

static void TIKI_ParseSetup( tiki_parse_state_t *ps, tiki_lexer_t *lex )
{
	char tok[256];
	if ( !TIKI_Lexer_Next( lex, tok, sizeof( tok ), qtrue ) || strcmp( tok, "{" ) ) return;

	while ( TIKI_Lexer_Next( lex, tok, sizeof( tok ), qtrue ) )
	{
		if ( !strcmp( tok, "}" ) ) break;
		if ( !Q_stricmp( tok, "scale" ) )
		{
			if ( TIKI_Lexer_Next( lex, tok, sizeof( tok ), qfalse ) ) ps->loadScale = (float)atof( tok );
		}
		else if ( !Q_stricmp( tok, "lod_scale" ) )
		{
			if ( TIKI_Lexer_Next( lex, tok, sizeof( tok ), qfalse ) ) ps->lodScale = (float)atof( tok );
		}
		else if ( !Q_stricmp( tok, "lod_bias" ) )
		{
			if ( TIKI_Lexer_Next( lex, tok, sizeof( tok ), qfalse ) ) ps->lodBias = (float)atof( tok );
		}
		else if ( !Q_stricmp( tok, "radius" ) )
		{
			if ( TIKI_Lexer_Next( lex, tok, sizeof( tok ), qfalse ) ) ps->radius = (float)atof( tok );
		}
		else if ( !Q_stricmp( tok, "path" ) )
		{
			if ( TIKI_Lexer_Next( lex, tok, sizeof( tok ), qfalse ) )
			{
				TIKI_NormalizePath( tok, ps->basePath, sizeof( ps->basePath ) );
			}
		}
		else if ( !Q_stricmp( tok, "skelmodel" ) )
		{
			if ( TIKI_Lexer_Next( lex, tok, sizeof( tok ), qfalse ) )
			{
				TIKI_JoinPath( ps->basePath, tok, ps->skelName, sizeof( ps->skelName ) );
				ps->skelIndex = TIKI_RegisterSkel( ps->skelName );
				TIKI_PopulateSurfacesFromSkel( ps );
			}
		}
		else if ( !Q_stricmp( tok, "origin" ) )
		{
			int k;
			for ( k = 0; k < 3 && TIKI_Lexer_Next( lex, tok, sizeof( tok ), qfalse ); k++ )
				ps->loadOrigin[k] = (float)atof( tok );
		}
		else if ( !Q_stricmp( tok, "lightoffset" ) )
		{
			int k;
			for ( k = 0; k < 3 && TIKI_Lexer_Next( lex, tok, sizeof( tok ), qfalse ); k++ )
				ps->lightOffset[k] = (float)atof( tok );
		}
		else if ( !Q_stricmp( tok, "surface" ) )
		{
			TIKI_ParseSurfaceLine( ps, lex );
		}
		else
		{
			TIKI_Lexer_SkipLine( lex );
		}
	}
}

static void TIKI_ParseCmdList( tiki_parse_state_t *ps, tiki_lexer_t *lex, qboolean isInit,
                              tiki_stored_cmd_t *outCmds, int *outCount, int maxCmds )
{
	char tok[256];
	char *args[TIKI_CMD_MAX_ARGS_E];
	int argc;
	int frameNum = 0;
	qboolean inBlock = qfalse;

	if ( !TIKI_Lexer_Next( lex, tok, sizeof( tok ), qtrue ) || strcmp( tok, "{" ) ) return;

	while ( TIKI_Lexer_Next( lex, tok, sizeof( tok ), qtrue ) )
	{
		if ( !strcmp( tok, "}" ) ) break;

		argc = 0;
		if ( !isInit )
		{
			/* A "(" line opens an emitter/spawn block: it and every line up
			 * to the closing ")" carry no frame number and reuse the frame
			 * of the command that opened the block. Reading their first word
			 * as a frame number turned "scalemin 0.2" into a command "0.2"
			 * (ref: 54aa8494). */
			if ( !strcmp( tok, "(" ) )
				inBlock = qtrue;
			else if ( !strcmp( tok, ")" ) )
				inBlock = qfalse;
			else if ( inBlock )
				;
			else if ( !Q_stricmp( tok, "every" ) )
				frameNum = -1; /* TIKI_FRAME_CMD_EVERY_FRAME */
			else if ( !Q_stricmp( tok, "exit" ) )
				frameNum = -2; /* TIKI_FRAME_CMD_EXIT */
			else if ( !Q_stricmp( tok, "entry" ) || !Q_stricmp( tok, "enter" ) )
				frameNum = -3; /* TIKI_FRAME_CMD_ENTRY */
			else if ( !Q_stricmp( tok, "last" ) || !Q_stricmp( tok, "end" ) )
				frameNum = -4; /* resolved to numFrames - 1 in TIKI_Frame_Commands */
			else if ( !Q_stricmp( tok, "first" ) )
				frameNum = 0;
			else
				frameNum = atoi( tok );
			if ( !inBlock && strcmp( tok, ")" ) &&
			     !TIKI_Lexer_Next( lex, tok, sizeof( tok ), qfalse ) ) continue;
		}

		args[argc++] = TIKI_StrDup( tok );
		while ( argc < TIKI_CMD_MAX_ARGS_E && TIKI_Lexer_Next( lex, tok, sizeof( tok ), qfalse ) )
		{
			args[argc++] = TIKI_StrDup( tok );
		}
		if ( argc == TIKI_CMD_MAX_ARGS_E ) TIKI_Lexer_SkipLine( lex );

		if ( argc >= 3 && ( !Q_stricmp( args[0], "aliascache" ) || !Q_stricmp( args[0], "alias" ) ) )
		{
			TIKI_ParseAddAlias( ps, args[1], args[2], 1.0f );
		}

		if ( *outCount < maxCmds )
		{
			tiki_stored_cmd_t *sc = &outCmds[( *outCount )++];
			int k;
			sc->frameNum = frameNum;
			sc->numArgs = argc;
			sc->args = (char **)TIKI_Alloc( sizeof( char * ) * argc );
			for ( k = 0; k < argc; k++ ) sc->args[k] = args[k];
		}
		else
		{
			int k;
			for ( k = 0; k < argc; k++ ) TIKI_Free( args[k] );
		}
	}
}

static void TIKI_ParseInit( tiki_parse_state_t *ps, tiki_lexer_t *lex )
{
	char tok[256];
	if ( !TIKI_Lexer_Next( lex, tok, sizeof( tok ), qtrue ) || strcmp( tok, "{" ) ) return;
	while ( TIKI_Lexer_Next( lex, tok, sizeof( tok ), qtrue ) )
	{
		if ( !strcmp( tok, "}" ) ) break;
		if ( !Q_stricmp( tok, "server" ) )
		{
			TIKI_ParseCmdList( ps, lex, qtrue, ps->serverInit, &ps->numServerInit, 256 );
		}
		else if ( !Q_stricmp( tok, "client" ) )
		{
			TIKI_ParseCmdList( ps, lex, qtrue, ps->clientInit, &ps->numClientInit, 256 );
		}
		else if ( !strcmp( tok, "{" ) )
		{
			TIKI_Lexer_SkipBlock( lex );
		}
	}
}

static void TIKI_ParseAnimations( tiki_parse_state_t *ps, tiki_lexer_t *lex )
{
	char tok[256], fileTok[256];
	if ( !TIKI_Lexer_Next( lex, tok, sizeof( tok ), qtrue ) || strcmp( tok, "{" ) ) return;

	while ( TIKI_Lexer_Next( lex, tok, sizeof( tok ), qtrue ) )
	{
		dtikianimdef_t *ad;
		char animPath[128];
		qboolean isSkel = qfalse;
		int animIdx;

		if ( !strcmp( tok, "}" ) ) break;
		if ( !TIKI_Lexer_Next( lex, fileTok, sizeof( fileTok ), qfalse ) ) continue;

		if ( ps->numAnims >= TIKI_MAX_ANIMS_PARSE )
		{
			TIKI_Lexer_SkipLine( lex );
			continue;
		}

		animIdx = ps->numAnims;
		ad = &ps->anims[animIdx];
		Com_Memset( ad, 0, sizeof( *ad ) );
		Q_strncpyz( ad->alias, tok, sizeof( ad->alias ) );
		TIKI_JoinPath( ps->basePath, fileTok, animPath, sizeof( animPath ) );
		Q_strncpyz( ad->fullname, animPath, sizeof( ad->fullname ) );
		ad->weight = 1.0f;
		ad->blendtime = 200;
		ad->handle = TIKI_RegisterAnim( animPath, &isSkel );

		while ( TIKI_Lexer_Next( lex, tok, sizeof( tok ), qfalse ) )
		{
			if ( !Q_stricmp( tok, "weight" ) && TIKI_Lexer_Next( lex, tok, sizeof( tok ), qfalse ) )
			{
				ad->weight = (float)atof( tok );
			}
			else if ( !Q_stricmp( tok, "blendtime" ) && TIKI_Lexer_Next( lex, tok, sizeof( tok ), qfalse ) )
			{
				ad->blendtime = (int)( atof( tok ) * 1000.0 );
			}
			else if ( !Q_stricmp( tok, "deltadriven" ) ) ad->flags |= ( 1 << 0 );    /* MDL_ANIM_DELTA_DRIVEN */
			else if ( !Q_stricmp( tok, "default_angles" ) ) ad->flags |= ( 1 << 3 ); /* MDL_ANIM_DEFAULT_ANGLES */
			else if ( !Q_stricmp( tok, "notimecheck" ) ) ad->flags |= ( 1 << 4 );    /* MDL_ANIM_NO_TIMECHECK */
		}

		/* Check for optional { server { ... } client { ... } } block on next token */
		if ( TIKI_Lexer_Next( lex, tok, sizeof( tok ), qtrue ) )
		{
			if ( !strcmp( tok, "{" ) )
			{
				tiki_stored_cmd_t tmpS[64], tmpC[64];
				int nS = 0, nC = 0;
				while ( TIKI_Lexer_Next( lex, tok, sizeof( tok ), qtrue ) )
				{
					if ( !strcmp( tok, "}" ) ) break;
					if ( !Q_stricmp( tok, "server" ) )
						TIKI_ParseCmdList( ps, lex, qfalse, tmpS, &nS, 64 );
					else if ( !Q_stricmp( tok, "client" ) )
						TIKI_ParseCmdList( ps, lex, qfalse, tmpC, &nC, 64 );
					else if ( !strcmp( tok, "{" ) )
						TIKI_Lexer_SkipBlock( lex );
				}
				if ( nS > 0 )
				{
					ps->animServerCmds[animIdx] = (tiki_stored_cmd_t *)TIKI_Alloc( sizeof( tiki_stored_cmd_t ) * nS );
					Com_Memcpy( ps->animServerCmds[animIdx], tmpS, sizeof( tiki_stored_cmd_t ) * nS );
					ps->animNumServerCmds[animIdx] = nS;
					ad->num_server_cmds = nS;
				}
				if ( nC > 0 )
				{
					ps->animClientCmds[animIdx] = (tiki_stored_cmd_t *)TIKI_Alloc( sizeof( tiki_stored_cmd_t ) * nC );
					Com_Memcpy( ps->animClientCmds[animIdx], tmpC, sizeof( tiki_stored_cmd_t ) * nC );
					ps->animNumClientCmds[animIdx] = nC;
					ad->num_client_cmds = nC;
				}
			}
			else
			{
				Q_strncpyz( lex->ungot, tok, sizeof( lex->ungot ) );
				lex->hasUngot = qtrue;
			}
		}

		if ( ad->handle >= 0 )
		{
			ps->numAnims++;
		}
	}
}

static int TIKI_SkelFrameStride( const skelAnimHeader_t *sah );

/* Skeletal animation header fields by version. Version 2 (.ska written by the
 * older exporter: cardguard club, fire imp, magma men, both queens, eyestaff, ...)
 * has no 'type' field, so numFrames, numbones, totaltime, frametime and
 * totaldelta sit 4 bytes earlier than in version 3; ofsFrames is at 0x68 in
 * both (as in the renderer's R_ValidateSkelFrame_V2). */
static int TIKI_SkelNumFrames( const skelAnimHeader_t *sah )
{
	return sah->version == 2 ? *(const int32_t *)( (const uint8_t *)sah + 0x48 ) : sah->numFrames;
}

static int TIKI_SkelNumBones( const skelAnimHeader_t *sah )
{
	return sah->version == 2 ? *(const int32_t *)( (const uint8_t *)sah + 0x4c ) : sah->numbones;
}

static float TIKI_SkelTotalTime( const skelAnimHeader_t *sah )
{
	return sah->version == 2 ? *(const float *)( (const uint8_t *)sah + 0x50 ) : sah->totaltime;
}

static float TIKI_SkelFrameTime( const skelAnimHeader_t *sah )
{
	return sah->version == 2 ? *(const float *)( (const uint8_t *)sah + 0x54 ) : sah->frametime;
}

static const float *TIKI_SkelTotalDelta( const skelAnimHeader_t *sah )
{
	return sah->version == 2 ? (const float *)( (const uint8_t *)sah + 0x58 ) : sah->totaldelta;
}

/* -------------------------------------------------------------------------
 * Registration & Cache
 * ------------------------------------------------------------------------- */

static void TIKI_MergeSurfaceDefaults( dtikisurface_t *dst, const dtikisurface_t *src )
{
	dst->flags |= src->flags;
	if ( dst->numskins == 0 && src->numskins > 0 )
	{
		int sk;
		for ( sk = 0; sk < src->numskins && sk < TIKI_MAX_SKINS; sk++ )
		{
			Q_strncpyz( dst->shader[sk], src->shader[sk], 64 );
		}
		dst->numskins = src->numskins;
	}
	if ( dst->damage_multiplier == 1.0f && src->damage_multiplier != 1.0f )
	{
		dst->damage_multiplier = src->damage_multiplier;
	}
}

static void TIKI_BuildOrderedSurface( dtikisurface_t *dst, const char *geomName, const tiki_parse_state_t *ps )
{
	int sj;
	qboolean matched = qfalse;

	for ( sj = 0; sj < ps->numSurfs; sj++ )
	{
		if ( !Q_stricmp( ps->surfs[sj].name, geomName ) )
		{
			*dst = ps->surfs[sj];
			matched = qtrue;
			break;
		}
	}
	if ( !matched )
	{
		Q_strncpyz( dst->name, geomName, sizeof( dst->name ) );
		dst->damage_multiplier = 1.0f;
	}
	for ( sj = 0; sj < ps->numSurfs; sj++ )
	{
		if ( ( strchr( ps->surfs[sj].name, '*' ) || strchr( ps->surfs[sj].name, '?' ) ) &&
		     Com_Filter( (char *)ps->surfs[sj].name, (char *)geomName, qfalse ) )
		{
			TIKI_MergeSurfaceDefaults( dst, &ps->surfs[sj] );
		}
	}
	if ( ps->hasAllSurf )
	{
		TIKI_MergeSurfaceDefaults( dst, &ps->allSurf );
	}
}

int TIKI_RegisterTiki( const char *name )
{
	char norm[128], tok[256];
	int i, freeSlot = -1;
	tiki_lexer_t lex;
	tiki_parse_state_t *ps;
	int headerSize, surfsSize, animsSize, totalSize, ofs;
	dtiki_t *dt;

	if ( !name || !name[0] ) return -1;
	TIKI_NormalizePath( name, norm, sizeof( norm ) );

	for ( i = 0; i < TIKI_MAX_MODELS; i++ )
	{
		if ( s_tikis[i].inUse )
		{
			if ( !strcmp( s_tikis[i].name, norm ) )
			{
				s_tikis[i].refCount++;
				return i;
			}
		}
		else if ( freeSlot < 0 )
		{
			freeSlot = i;
		}
	}
	if ( freeSlot < 0 ) return -1;

	Com_Memset( &lex, 0, sizeof( lex ) );
	if ( !TIKI_Lexer_PushFile( &lex, norm ) )
	{
		return -1;
	}

	ps = (tiki_parse_state_t *)TIKI_Alloc( sizeof( tiki_parse_state_t ) );
	Com_Memset( ps, 0, sizeof( *ps ) );
	ps->skelIndex = -1;
	ps->loadScale = 1.0f;
	ps->lodScale = 1.0f;

	/* until a "path" line, names are relative to the .tik's own folder:
	 * ammo_gasplant.tik has its surface shader before its path */
	{
		char *slash;
		Q_strncpyz( ps->basePath, norm, sizeof( ps->basePath ) );
		slash = strrchr( ps->basePath, '/' );
		if ( slash ) *slash = '\0';
		else ps->basePath[0] = '\0';
	}

	while ( TIKI_Lexer_Next( &lex, tok, sizeof( tok ), qtrue ) )
	{
		if ( !Q_stricmp( tok, "TIKI" ) ) continue;
		if ( !Q_stricmp( tok, "setup" ) ) TIKI_ParseSetup( ps, &lex );
		else if ( !Q_stricmp( tok, "init" ) ) TIKI_ParseInit( ps, &lex );
		else if ( !Q_stricmp( tok, "animations" ) ) TIKI_ParseAnimations( ps, &lex );
		else if ( !strcmp( tok, "{" ) ) TIKI_Lexer_SkipBlock( &lex );
	}
	TIKI_Lexer_Destroy( &lex );

	/* For skeletal (.skb) TIKIs, reorder ps->surfs[] to match skel->ofsSurfaces,
	 * apply wildcard `surface leg*` entries, and apply deferred `surface all`
	 * shaders/flags (Alice .tik files often declare `surface ...` or
	 * `surface all shader ...` before `skelmodel`). */
	if ( ps->skelIndex >= 0 )
	{
		const skelHeader_t *skel = (const skelHeader_t *)TIKI_GetSkel( ps->skelIndex );
		if ( skel && skel->numsurfaces > 0 && skel->numsurfaces <= TIKI_MAX_SURFS_PARSE )
		{
			dtikisurface_t ordered[TIKI_MAX_SURFS_PARSE];
			const uint8_t *sp = (const uint8_t *)skel + skel->ofsSurfaces;
			int si;
			Com_Memset( ordered, 0, sizeof( ordered ) );
			for ( si = 0; si < skel->numsurfaces; si++ )
			{
				const skelSurface_t *ss = (const skelSurface_t *)sp;
				TIKI_BuildOrderedSurface( &ordered[si], ss->name, ps );
				sp += ss->ofsEnd;
			}
			Com_Memcpy( ps->surfs, ordered, skel->numsurfaces * sizeof( dtikisurface_t ) );
			ps->numSurfs = skel->numsurfaces;
		}
	}

	/* For vertex-animated (.tan) TIKIs, reorder ps->surfs[] to match the exact
	 * surface order inside the .tan header so R_AddTikiSurfaces and +nodraw
	 * surface indices align 1:1 with the geometry surfaces. */
	if ( ps->skelIndex < 0 && ps->numAnims > 0 )
	{
		const tikiHeader_t *th = (const tikiHeader_t *)TIKI_GetAnim( ps->anims[0].handle );
		if ( th && *(const int *)th == *(const int *)"TAN " && th->numSurfaces > 0 && th->numSurfaces <= TIKI_MAX_SURFS_PARSE )
		{
			dtikisurface_t ordered[TIKI_MAX_SURFS_PARSE];
			const uint8_t *sp = (const uint8_t *)th + th->ofsSurfaces;
			int si;
			Com_Memset( ordered, 0, sizeof( ordered ) );
			for ( si = 0; si < th->numSurfaces; si++ )
			{
				const tikiSurface_t *ts = (const tikiSurface_t *)sp;
				TIKI_BuildOrderedSurface( &ordered[si], ts->name, ps );
				sp += ts->ofsEnd;
			}
			Com_Memcpy( ps->surfs, ordered, th->numSurfaces * sizeof( dtikisurface_t ) );
			ps->numSurfs = th->numSurfaces;
		}
	}

	/* Build contiguous dtiki_t block matching alice_tiki.h */
	headerSize = (int)offsetof( dtiki_t, ofs_animdefs ) +
	             ( ps->numAnims > 0 ? ps->numAnims : 1 ) * (int)sizeof( int32_t );
	surfsSize = ps->numSurfs * (int)sizeof( dtikisurface_t );
	animsSize = ps->numAnims * (int)sizeof( dtikianimdef_t );
	totalSize = headerSize + surfsSize + animsSize;

	dt = (dtiki_t *)TIKI_Alloc( totalSize );
	Com_Memset( dt, 0, totalSize );
	Q_strncpyz( dt->name, norm, sizeof( dt->name ) );
	dt->num_surfaces = ps->numSurfs;
	dt->num_anims = ps->numAnims;
	dt->load_scale = ps->loadScale;
	dt->lod_scale = ps->lodScale;
	dt->lod_bias = ps->lodBias;
	VectorCopy( ps->lightOffset, dt->light_offset );
	VectorCopy( ps->loadOrigin, dt->load_origin );
	dt->radius = ps->radius > 0.0f ? ps->radius : 32.0f;
	dt->skelIndex = ps->skelIndex;
	Q_strncpyz( dt->skelName, ps->skelName, sizeof( dt->skelName ) );
	if ( ps->skelIndex >= 0 )
	{
		const skelHeader_t *skel = (const skelHeader_t *)TIKI_GetSkel( ps->skelIndex );
		dt->num_tags = skel ? skel->numbones : 0;
	}
	else if ( ps->numAnims > 0 )
	{
		const tikiHeader_t *th = (const tikiHeader_t *)TIKI_GetAnim( ps->anims[0].handle );
		dt->num_tags = ( th && *(const int *)th == *(const int *)"TAN " ) ? th->numTags : 0;
	}

	/* Model bounds: Alice's TIKI_FillTIKIStructure/Skel add every frame's
	 * bounds of every animation, offset by the tiki "origin", to a cleared box;
	 * TIKI_CalculateBounds then scales them by load_scale. Stored here
	 * pre-scaled (ref: 3907d24f). */
	{
		vec3_t bmins, bmaxs, pt;
		int a, f, c;
		qboolean any = qfalse;
		ClearBounds( bmins, bmaxs );
		for ( a = 0; a < ps->numAnims; a++ )
		{
			const uint8_t *anim = (const uint8_t *)TIKI_GetAnim( ps->anims[a].handle );
			int numFrames, stride, animSize;
			const uint8_t *frames;
			if ( !anim ) continue;
			animSize = s_anims[ps->anims[a].handle].size;
			/* Go by each animation file's own ident: a skeletal TIKI can list a
			 * .tan animation (and a .tan TIKI a .ska one), and reading one with the
			 * other's layout ran off the end of the file (jlair1, qlair, wforest). */
			if ( *(const int *)anim == *(const int *)"SKAN" )
			{
				const skelAnimHeader_t *sah = (const skelAnimHeader_t *)anim;
				numFrames = TIKI_SkelNumFrames( sah );
				stride = TIKI_SkelFrameStride( sah );
				frames = anim + sah->ofsFrames;
			}
			else
			{
				const tikiHeader_t *th = (const tikiHeader_t *)anim;
				numFrames = th->numFrames;
				stride = (int)sizeof( tikiFrame_t );
				frames = anim + th->ofsFrames;
			}
			/* Never read past the file: skip an animation whose frame block does not fit */
			if ( numFrames < 0 || stride < 24 || frames < anim ||
			     (int64_t)( frames - anim ) + (int64_t)numFrames * stride > animSize )
			{
				Com_DPrintf( "TIKI_RegisterTiki: '%s': animation '%s' frames out of range, skipped for bounds\n",
				             norm, s_anims[ps->anims[a].handle].name );
				continue;
			}
			for ( f = 0; f < numFrames; f++ )
			{
				/* skelFrame_t and tikiFrame_t both start with bounds[2][3] */
				const float *b = (const float *)( frames + f * stride );
				for ( c = 0; c < 2; c++ )
				{
					VectorAdd( b + c * 3, ps->loadOrigin, pt );
					AddPointToBounds( pt, bmins, bmaxs );
				}
				any = qtrue;
			}
		}
		/* A model with no geometry has empty frame bounds (+99999 / -99999),
		 * which add up to a box the size of the world: Alice's TIKI_LoadTIKIfile
		 * replaces any box with a diagonal over 100000 by -4..4. Without this the
		 * eyestaff blast projectile spawned far above the map (ref: 6c1e9a42). */
		if ( any )
		{
			vec3_t size;
			VectorSubtract( bmaxs, bmins, size );
			if ( VectorLength( size ) > 100000.0f )
			{
				VectorSet( bmins, -4.0f, -4.0f, -4.0f );
				VectorSet( bmaxs, 4.0f, 4.0f, 4.0f );
			}
			VectorScale( bmins, ps->loadScale, dt->mins );
			VectorScale( bmaxs, ps->loadScale, dt->maxs );
		}
		else
		{
			VectorSet( dt->mins, -16.0f, -16.0f, 0.0f );
			VectorSet( dt->maxs, 16.0f, 16.0f, 64.0f );
		}
	}

	ofs = headerSize;
	dt->ofs_surfaces = ofs;
	if ( surfsSize > 0 )
	{
		Com_Memcpy( (uint8_t *)dt + ofs, ps->surfs, surfsSize );
		ofs += surfsSize;
	}
	for ( i = 0; i < ps->numAnims; i++ )
	{
		dt->ofs_animdefs[i] = ofs + i * (int)sizeof( dtikianimdef_t );
		Com_Memcpy( (uint8_t *)dt + dt->ofs_animdefs[i], &ps->anims[i], sizeof( dtikianimdef_t ) );
	}

	Com_Memset( &s_tikis[freeSlot], 0, sizeof( s_tikis[freeSlot] ) );
	s_tikis[freeSlot].inUse = qtrue;
	s_tikis[freeSlot].refCount = 1;
	Q_strncpyz( s_tikis[freeSlot].name, norm, sizeof( s_tikis[freeSlot].name ) );
	s_tikis[freeSlot].dtiki = dt;

	if ( ps->numServerInit > 0 )
	{
		s_tikis[freeSlot].serverInitCmds = (tiki_stored_cmd_t *)TIKI_Alloc( sizeof( tiki_stored_cmd_t ) * ps->numServerInit );
		Com_Memcpy( s_tikis[freeSlot].serverInitCmds, ps->serverInit, sizeof( tiki_stored_cmd_t ) * ps->numServerInit );
		s_tikis[freeSlot].numServerInitCmds = ps->numServerInit;
	}
	if ( ps->numClientInit > 0 )
	{
		s_tikis[freeSlot].clientInitCmds = (tiki_stored_cmd_t *)TIKI_Alloc( sizeof( tiki_stored_cmd_t ) * ps->numClientInit );
		Com_Memcpy( s_tikis[freeSlot].clientInitCmds, ps->clientInit, sizeof( tiki_stored_cmd_t ) * ps->numClientInit );
		s_tikis[freeSlot].numClientInitCmds = ps->numClientInit;
	}
	if ( ps->numAnims > 0 )
	{
		int n = ps->numAnims;
		s_tikis[freeSlot].animServerCmds = (tiki_stored_cmd_t **)TIKI_Alloc( sizeof( tiki_stored_cmd_t * ) * n );
		s_tikis[freeSlot].animNumServerCmds = (int *)TIKI_Alloc( sizeof( int ) * n );
		s_tikis[freeSlot].animClientCmds = (tiki_stored_cmd_t **)TIKI_Alloc( sizeof( tiki_stored_cmd_t * ) * n );
		s_tikis[freeSlot].animNumClientCmds = (int *)TIKI_Alloc( sizeof( int ) * n );
		Com_Memcpy( s_tikis[freeSlot].animServerCmds, ps->animServerCmds, sizeof( tiki_stored_cmd_t * ) * n );
		Com_Memcpy( s_tikis[freeSlot].animNumServerCmds, ps->animNumServerCmds, sizeof( int ) * n );
		Com_Memcpy( s_tikis[freeSlot].animClientCmds, ps->animClientCmds, sizeof( tiki_stored_cmd_t * ) * n );
		Com_Memcpy( s_tikis[freeSlot].animNumClientCmds, ps->animNumClientCmds, sizeof( int ) * n );
	}
	if ( ps->numAliases > 0 )
	{
		s_tikis[freeSlot].maxAliases = ps->numAliases + 32;
		s_tikis[freeSlot].aliases = (tiki_alias_entry_t *)TIKI_Alloc( sizeof( tiki_alias_entry_t ) * s_tikis[freeSlot].maxAliases );
		Com_Memcpy( s_tikis[freeSlot].aliases, ps->aliases, sizeof( tiki_alias_entry_t ) * ps->numAliases );
		s_tikis[freeSlot].numAliases = ps->numAliases;
	}

	TIKI_Free( ps );
	return freeSlot;
}

static void TIKI_FreeCmdList( tiki_stored_cmd_t *cmds, int count )
{
	int i, j;
	if ( !cmds ) return;
	for ( i = 0; i < count; i++ )
	{
		for ( j = 0; j < cmds[i].numArgs; j++ ) TIKI_Free( cmds[i].args[j] );
		if ( cmds[i].args ) TIKI_Free( cmds[i].args );
	}
	TIKI_Free( cmds );
}

void TIKI_FreeTiki( int handle )
{
	int i;
	if ( handle < 0 || handle >= TIKI_MAX_MODELS || !s_tikis[handle].inUse ) return;
	if ( --s_tikis[handle].refCount > 0 ) return;

	if ( s_tikis[handle].dtiki )
	{
		int n = s_tikis[handle].dtiki->num_anims;
		for ( i = 0; i < n; i++ )
		{
			if ( s_tikis[handle].animServerCmds && s_tikis[handle].animServerCmds[i] )
				TIKI_FreeCmdList( s_tikis[handle].animServerCmds[i], s_tikis[handle].animNumServerCmds[i] );
			if ( s_tikis[handle].animClientCmds && s_tikis[handle].animClientCmds[i] )
				TIKI_FreeCmdList( s_tikis[handle].animClientCmds[i], s_tikis[handle].animNumClientCmds[i] );
		}
		if ( s_tikis[handle].animServerCmds ) TIKI_Free( s_tikis[handle].animServerCmds );
		if ( s_tikis[handle].animNumServerCmds ) TIKI_Free( s_tikis[handle].animNumServerCmds );
		if ( s_tikis[handle].animClientCmds ) TIKI_Free( s_tikis[handle].animClientCmds );
		if ( s_tikis[handle].animNumClientCmds ) TIKI_Free( s_tikis[handle].animNumClientCmds );
		TIKI_Free( s_tikis[handle].dtiki );
	}
	TIKI_FreeCmdList( s_tikis[handle].serverInitCmds, s_tikis[handle].numServerInitCmds );
	TIKI_FreeCmdList( s_tikis[handle].clientInitCmds, s_tikis[handle].numClientInitCmds );
	if ( s_tikis[handle].aliases ) TIKI_Free( s_tikis[handle].aliases );
	Com_Memset( &s_tikis[handle], 0, sizeof( s_tikis[handle] ) );
}

void TIKI_FreeAll( void )
{
	int i;
	for ( i = 0; i < TIKI_MAX_MODELS; i++ )
	{
		if ( s_tikis[i].inUse )
		{
			s_tikis[i].refCount = 1;
			TIKI_FreeTiki( i );
		}
	}
}

dtiki_t *TIKI_GetTiki( int handle )
{
	if ( handle < 0 || handle >= TIKI_MAX_MODELS || !s_tikis[handle].inUse ) return NULL;
	return s_tikis[handle].dtiki;
}

/* -------------------------------------------------------------------------
 * Query APIs
 * ------------------------------------------------------------------------- */

static const dtikianimdef_t *TIKI_GetAnimDef( const dtiki_t *dt, int animnum )
{
	if ( !dt || animnum < 0 || animnum >= dt->num_anims ) return NULL;
	return (const dtikianimdef_t *)( (const uint8_t *)dt + dt->ofs_animdefs[animnum] );
}

qboolean TIKI_IsModel( int handle ) { return TIKI_GetTiki( handle ) != NULL; }

const char *TIKI_NameForNum( int handle )
{
	dtiki_t *dt = TIKI_GetTiki( handle );
	return dt ? dt->name : "";
}

int TIKI_NumAnims( int handle )
{
	dtiki_t *dt = TIKI_GetTiki( handle );
	return dt ? dt->num_anims : 0;
}

int TIKI_NumSkins( int handle )
{
	(void)handle;
	return 1;
}

int TIKI_NumSurfaces( int handle )
{
	dtiki_t *dt = TIKI_GetTiki( handle );
	return dt ? dt->num_surfaces : 0;
}

int TIKI_NumTags( int handle )
{
	dtiki_t *dt = TIKI_GetTiki( handle );
	return dt ? dt->num_tags : 0;
}

void TIKI_CalculateBounds( int handle, float scale, vec3_t mins, vec3_t maxs )
{
	dtiki_t *dt = TIKI_GetTiki( handle );
	if ( !dt )
	{
		VectorClear( mins ); VectorClear( maxs );
		return;
	}
	VectorScale( dt->mins, scale, mins );
	VectorScale( dt->maxs, scale, maxs );
}

float TIKI_GlobalRadius( int handle )
{
	dtiki_t *dt = TIKI_GetTiki( handle );
	return dt ? dt->radius : 0.0f;
}

qboolean TIKI_InitCommands( int handle, qboolean isServer, tiki_cmd_engine_t *outCmd )
{
	tiki_slot_t *slot;
	tiki_stored_cmd_t *src;
	int count, i, j;

	if ( outCmd ) outCmd->num_cmds = 0;
	if ( handle < 0 || handle >= TIKI_MAX_MODELS || !s_tikis[handle].inUse || !outCmd ) return qfalse;
	slot = &s_tikis[handle];
	src = isServer ? slot->serverInitCmds : slot->clientInitCmds;
	count = isServer ? slot->numServerInitCmds : slot->numClientInitCmds;
	if ( count <= 0 || !src ) return qfalse;

	if ( count > TIKI_CMD_MAX_CMDS_E ) count = TIKI_CMD_MAX_CMDS_E;
	outCmd->num_cmds = count;
	for ( i = 0; i < count; i++ )
	{
		int n = src[i].numArgs;
		if ( n > TIKI_CMD_MAX_ARGS_E ) n = TIKI_CMD_MAX_ARGS_E;
		outCmd->cmds[i].num_args = n;
		for ( j = 0; j < n; j++ ) outCmd->cmds[i].args[j] = src[i].args[j];
	}
	return qtrue;
}

const char *TIKI_Anim_NameForNum( int handle, int animnum )
{
	const dtikianimdef_t *ad = TIKI_GetAnimDef( TIKI_GetTiki( handle ), animnum );
	return ad ? ad->alias : "";
}

static qboolean TIKI_AnimNameMatches( const char *alias, const char *name, int nameLen )
{
	if ( Q_stricmpn( alias, name, nameLen ) != 0 )
	{
		return qfalse;
	}
	/* Ritual TIKI matches "<name>" if exact or followed by any character except '_'
	 * (e.g. "death_3" matches "death_3a/b/c", "idle_s" matches "idle_spin/scratch",
	 * while "idle" matches "idle"/"idle2" but not "idle_spin"). */
	return ( alias[nameLen] != '_' ) ? qtrue : qfalse;
}

int TIKI_Anim_NumForName( int handle, const char *name )
{
	dtiki_t *dt = TIKI_GetTiki( handle );
	int i;
	if ( !dt || !name || !name[0] ) return -1;
	for ( i = 0; i < dt->num_anims; i++ )
	{
		const dtikianimdef_t *ad = TIKI_GetAnimDef( dt, i );
		if ( !ad ) continue;
		if ( !Q_stricmp( ad->alias, name ) ) return i;
	}
	return -1;
}

static int ( *s_tikiRand )( void ) = rand;

void TIKI_SetRandSource( int ( *fn )( void ) )
{
	s_tikiRand = fn ? fn : rand;
}

int TIKI_Anim_Random( int handle, const char *name )
{
	dtiki_t *dt = TIKI_GetTiki( handle );
	int i, nameLen, matchCount = 0;
	int matches[64];
	float totalWeight = 0.0f;

	if ( !dt || !name || !name[0] )
	{
		return -1;
	}
	nameLen = (int)strlen( name );
	for ( i = 0; i < dt->num_anims; i++ )
	{
		const dtikianimdef_t *ad = TIKI_GetAnimDef( dt, i );
		if ( ad && TIKI_AnimNameMatches( ad->alias, name, nameLen ) )
		{
			if ( matchCount < 64 )
			{
				matches[matchCount++] = i;
				totalWeight += ( ad->weight > 0.0f ) ? ad->weight : 1.0f;
			}
		}
	}
	if ( matchCount == 0 )
	{
		return -1;
	}
	if ( matchCount == 1 )
	{
		return matches[0];
	}
	{
		float r = ( (float)( s_tikiRand() & 0x7FFF ) / 32768.0f ) * totalWeight;
		float acc = 0.0f;
		for ( i = 0; i < matchCount; i++ )
		{
			const dtikianimdef_t *ad = TIKI_GetAnimDef( dt, matches[i] );
			acc += ( ad && ad->weight > 0.0f ) ? ad->weight : 1.0f;
			if ( r < acc )
			{
				return matches[i];
			}
		}
		return matches[matchCount - 1];
	}
}

int TIKI_Anim_NumFrames( int handle, int animnum )
{
	dtiki_t *dt = TIKI_GetTiki( handle );
	const dtikianimdef_t *ad = TIKI_GetAnimDef( dt, animnum );
	void *anim;
	if ( !ad ) return 0;
	anim = TIKI_GetAnim( ad->handle );
	if ( !anim ) return 0;
	return ( dt->skelIndex >= 0 ) ? TIKI_SkelNumFrames( (const skelAnimHeader_t *)anim )
	                              : ( (const tikiHeader_t *)anim )->numFrames;
}

float TIKI_Anim_Time( int handle, int animnum )
{
	dtiki_t *dt = TIKI_GetTiki( handle );
	const dtikianimdef_t *ad = TIKI_GetAnimDef( dt, animnum );
	void *anim;
	if ( !ad ) return 0.0f;
	anim = TIKI_GetAnim( ad->handle );
	if ( !anim ) return 0.0f;
	return ( dt->skelIndex >= 0 ) ? TIKI_SkelTotalTime( (const skelAnimHeader_t *)anim )
	                              : ( (const tikiHeader_t *)anim )->totaltime;
}

void TIKI_Anim_Delta( int handle, int animnum, vec3_t delta )
{
	dtiki_t *dt = TIKI_GetTiki( handle );
	const dtikianimdef_t *ad = TIKI_GetAnimDef( dt, animnum );
	void *anim;
	if ( !ad ) { VectorClear( delta ); return; }
	anim = TIKI_GetAnim( ad->handle );
	if ( !anim ) { VectorClear( delta ); return; }
	if ( dt->skelIndex >= 0 )
		VectorScale( TIKI_SkelTotalDelta( (const skelAnimHeader_t *)anim ), dt->load_scale, delta );
	else
		VectorScale( ( (const tikiHeader_t *)anim )->totaldelta, dt->load_scale, delta );
}

static int TIKI_SkelFrameStride( const skelAnimHeader_t *sah )
{
	int boneSize = ( sah->version == 2 ) ? 28 : (int)sizeof( skelBone_t );
	return (int)offsetof( skelFrame_t, bones ) + TIKI_SkelNumBones( sah ) * boneSize;
}

void TIKI_Anim_AbsoluteDelta( int handle, int animnum, vec3_t delta )
{
	dtiki_t *dt = TIKI_GetTiki( handle );
	const dtikianimdef_t *ad = TIKI_GetAnimDef( dt, animnum );
	void *anim;
	int f, k;

	VectorClear( delta );
	if ( !ad ) return;
	anim = TIKI_GetAnim( ad->handle );
	if ( !anim ) return;
	if ( dt->skelIndex >= 0 )
	{
		const skelAnimHeader_t *sah = (const skelAnimHeader_t *)anim;
		int stride = TIKI_SkelFrameStride( sah );
		for ( f = 0; f < TIKI_SkelNumFrames( sah ); f++ )
		{
			const skelFrame_t *sf = (const skelFrame_t *)( (const uint8_t *)sah + sah->ofsFrames + f * stride );
			for ( k = 0; k < 3; k++ )
				delta[k] += (float)fabs( sf->delta[k] );
		}
		VectorScale( delta, dt->load_scale, delta );
	}
	else
	{
		const tikiHeader_t *th = (const tikiHeader_t *)anim;
		const tikiFrame_t *frames = (const tikiFrame_t *)( (const uint8_t *)th + th->ofsFrames );
		for ( f = 0; f < th->numFrames; f++ )
		{
			for ( k = 0; k < 3; k++ )
				delta[k] += (float)fabs( frames[f].delta[k] );
		}
		VectorScale( delta, dt->load_scale, delta );
	}
}

int TIKI_Anim_Flags( int handle, int animnum )
{
	const dtikianimdef_t *ad = TIKI_GetAnimDef( TIKI_GetTiki( handle ), animnum );
	return ad ? ad->flags : 0;
}

int TIKI_Anim_CrossblendTime( int handle, int animnum )
{
	const dtikianimdef_t *ad = TIKI_GetAnimDef( TIKI_GetTiki( handle ), animnum );
	return ad ? ad->blendtime : 0;
}

/*
 * Each side counts only its own commands. The game restarts an animation for as
 * long as it has commands, which makes the clients run theirs again: with the
 * client's counted too, one-frame effects such as the FAKK2 tortoise shield's
 * impact never ended. (ref: 5be2c8d4)
 */
qboolean TIKI_Anim_HasCommands( int handle, int animnum, qboolean isServer )
{
	const dtikianimdef_t *ad = TIKI_GetAnimDef( TIKI_GetTiki( handle ), animnum );
	if ( !ad ) return qfalse;
	return ( ( isServer ? ad->num_server_cmds : ad->num_client_cmds ) > 0 ) ? qtrue : qfalse;
}

qboolean TIKI_Frame_Commands( int handle, int animnum, int framenum, qboolean isServer, tiki_cmd_engine_t *outCmd )
{
	tiki_slot_t *slot;
	tiki_stored_cmd_t *src;
	int count, i, j, outN = 0;

	if ( outCmd ) outCmd->num_cmds = 0;
	if ( handle < 0 || handle >= TIKI_MAX_MODELS || !s_tikis[handle].inUse || !outCmd ) return qfalse;
	slot = &s_tikis[handle];
	if ( !slot->dtiki || animnum < 0 || animnum >= slot->dtiki->num_anims ) return qfalse;
	src = isServer ? slot->animServerCmds[animnum] : slot->animClientCmds[animnum];
	count = isServer ? slot->animNumServerCmds[animnum] : slot->animNumClientCmds[animnum];
	if ( !src || count <= 0 ) return qfalse;

	{
		int lastFrame = TIKI_Anim_NumFrames( handle, animnum ) - 1;
		for ( i = 0; i < count && outN < TIKI_CMD_MAX_CMDS_E; i++ )
		{
			int cmdFrame = src[i].frameNum;
			qboolean match = ( cmdFrame == framenum ) ||
			                 ( cmdFrame == -4 && framenum >= 0 && framenum == lastFrame ) ||
			                 ( cmdFrame == -1 && framenum >= 0 );
			if ( match )
			{
				int n = src[i].numArgs;
				if ( n > TIKI_CMD_MAX_ARGS_E ) n = TIKI_CMD_MAX_ARGS_E;
				outCmd->cmds[outN].num_args = n;
				for ( j = 0; j < n; j++ ) outCmd->cmds[outN].args[j] = src[i].args[j];
				outN++;
			}
		}
	}
	outCmd->num_cmds = outN;
	return outN > 0;
}

void TIKI_Frame_Delta( int handle, int animnum, int framenum, vec3_t delta )
{
	dtiki_t *dt = TIKI_GetTiki( handle );
	const dtikianimdef_t *ad = TIKI_GetAnimDef( dt, animnum );
	void *anim;
	VectorClear( delta );
	if ( !ad ) return;
	anim = TIKI_GetAnim( ad->handle );
	if ( !anim ) return;
	if ( dt->skelIndex >= 0 )
	{
		const skelAnimHeader_t *sah = (const skelAnimHeader_t *)anim;
		if ( framenum >= 0 && framenum < TIKI_SkelNumFrames( sah ) )
		{
			int stride = TIKI_SkelFrameStride( sah );
			const skelFrame_t *sf = (const skelFrame_t *)( (const uint8_t *)sah + sah->ofsFrames + framenum * stride );
			VectorScale( sf->delta, dt->load_scale, delta );
		}
	}
	else
	{
		const tikiHeader_t *th = (const tikiHeader_t *)anim;
		if ( framenum >= 0 && framenum < th->numFrames )
		{
			const tikiFrame_t *tf = (const tikiFrame_t *)( (const uint8_t *)th + th->ofsFrames ) + framenum;
			VectorScale( tf->delta, dt->load_scale, delta );
		}
	}
}

float TIKI_Frame_Time( int handle, int animnum, int framenum )
{
	dtiki_t *dt = TIKI_GetTiki( handle );
	const dtikianimdef_t *ad = TIKI_GetAnimDef( dt, animnum );
	void *anim;
	if ( !ad ) return 0.0f;
	anim = TIKI_GetAnim( ad->handle );
	if ( !anim ) return 0.0f;
	if ( dt->skelIndex >= 0 ) return TIKI_SkelFrameTime( (const skelAnimHeader_t *)anim );
	else
	{
		const tikiHeader_t *th = (const tikiHeader_t *)anim;
		if ( framenum >= 0 && framenum < th->numFrames )
			return ( (const tikiFrame_t *)( (const uint8_t *)th + th->ofsFrames ) + framenum )->frametime;
	}
	return 0.0f;
}

void TIKI_Frame_Bounds( int handle, int animnum, int framenum, float scale, vec3_t mins, vec3_t maxs )
{
	dtiki_t *dt = TIKI_GetTiki( handle );
	const dtikianimdef_t *ad = TIKI_GetAnimDef( dt, animnum );
	void *anim;
	if ( !ad ) { TIKI_CalculateBounds( handle, scale, mins, maxs ); return; }
	anim = TIKI_GetAnim( ad->handle );
	if ( !anim ) { TIKI_CalculateBounds( handle, scale, mins, maxs ); return; }
	if ( dt->skelIndex >= 0 )
	{
		const skelAnimHeader_t *sah = (const skelAnimHeader_t *)anim;
		if ( framenum < 0 || framenum >= TIKI_SkelNumFrames( sah ) ) framenum = 0;
		if ( TIKI_SkelNumFrames( sah ) > 0 )
		{
			int stride = TIKI_SkelFrameStride( sah );
			const skelFrame_t *sf = (const skelFrame_t *)( (const uint8_t *)sah + sah->ofsFrames + framenum * stride );
			VectorScale( sf->bounds[0], dt->load_scale * scale, mins );
			VectorScale( sf->bounds[1], dt->load_scale * scale, maxs );
			return;
		}
	}
	TIKI_CalculateBounds( handle, scale, mins, maxs );
}

float TIKI_Frame_Radius( int handle, int animnum, int framenum )
{
	dtiki_t *dt = TIKI_GetTiki( handle );
	const dtikianimdef_t *ad = TIKI_GetAnimDef( dt, animnum );
	void *anim;
	if ( !ad ) return TIKI_GlobalRadius( handle );
	anim = TIKI_GetAnim( ad->handle );
	if ( !anim ) return TIKI_GlobalRadius( handle );
	if ( dt->skelIndex >= 0 )
	{
		const skelAnimHeader_t *sah = (const skelAnimHeader_t *)anim;
		if ( framenum >= 0 && framenum < TIKI_SkelNumFrames( sah ) )
		{
			int stride = TIKI_SkelFrameStride( sah );
			const skelFrame_t *sf = (const skelFrame_t *)( (const uint8_t *)sah + sah->ofsFrames + framenum * stride );
			return sf->radius * dt->load_scale;
		}
	}
	return TIKI_GlobalRadius( handle );
}

/* -------------------------------------------------------------------------
 * Surfaces
 * ------------------------------------------------------------------------- */

int TIKI_Surface_NameToNum( int handle, const char *name )
{
	dtiki_t *dt = TIKI_GetTiki( handle );
	const dtikisurface_t *surfs;
	int i;
	if ( !dt || !name ) return -1;
	surfs = (const dtikisurface_t *)( (const uint8_t *)dt + dt->ofs_surfaces );
	for ( i = 0; i < dt->num_surfaces; i++ )
	{
		if ( !Q_stricmp( surfs[i].name, name ) ) return i;
	}
	return -1;
}

const char *TIKI_Surface_NumToName( int handle, int surfnum )
{
	dtiki_t *dt = TIKI_GetTiki( handle );
	const dtikisurface_t *surfs;
	if ( !dt || surfnum < 0 || surfnum >= dt->num_surfaces ) return "";
	surfs = (const dtikisurface_t *)( (const uint8_t *)dt + dt->ofs_surfaces );
	return surfs[surfnum].name;
}

int TIKI_Surface_Flags( int handle, int surfnum )
{
	dtiki_t *dt = TIKI_GetTiki( handle );
	const dtikisurface_t *surfs;
	if ( !dt || surfnum < 0 || surfnum >= dt->num_surfaces ) return 0;
	surfs = (const dtikisurface_t *)( (const uint8_t *)dt + dt->ofs_surfaces );
	return surfs[surfnum].flags;
}

int TIKI_Surface_NumSkins( int handle, int surfnum )
{
	dtiki_t *dt = TIKI_GetTiki( handle );
	const dtikisurface_t *surfs;
	if ( !dt || surfnum < 0 || surfnum >= dt->num_surfaces ) return 0;
	surfs = (const dtikisurface_t *)( (const uint8_t *)dt + dt->ofs_surfaces );
	return surfs[surfnum].numskins;
}

/* -------------------------------------------------------------------------
 * Tags & Bone Hierarchy
 * ------------------------------------------------------------------------- */

int TIKI_Tag_NumForName( int handle, const char *name )
{
	dtiki_t *dt = TIKI_GetTiki( handle );
	int i;

	if ( !dt || !name ) return -1;
	if ( dt->skelIndex < 0 )
	{
		const dtikianimdef_t *ad = TIKI_GetAnimDef( dt, 0 );
		const tikiHeader_t *th;
		int numTags;
		if ( !ad ) return -1;
		th = (const tikiHeader_t *)TIKI_GetAnim( ad->handle );
		if ( !th ) return -1;
		numTags = dt->num_tags;
		if ( numTags > th->numTags ) numTags = th->numTags;
		if ( numTags > TIKI_MAX_TAGS ) numTags = TIKI_MAX_TAGS;
		for ( i = 0; i < numTags; i++ )
		{
			if ( th->ofsTags[i] > 0 )
			{
				const char *tagName = (const char *)( (const uint8_t *)th + th->ofsTags[i] );
				if ( !Q_stricmp( tagName, name ) ) return i;
			}
		}
		return -1;
	}
	else
	{
		const skelHeader_t *skel = (const skelHeader_t *)TIKI_GetSkel( dt->skelIndex );
		const skelBoneName_t *bones;
		if ( !skel ) return -1;
		bones = (const skelBoneName_t *)( (const uint8_t *)skel + skel->ofsBones );
		for ( i = 0; i < skel->numbones; i++ )
		{
			if ( !Q_stricmp( bones[i].name, name ) ) return i;
		}
		return -1;
	}
}

const char *TIKI_Tag_NameForNum( int handle, int tagnum )
{
	dtiki_t *dt = TIKI_GetTiki( handle );

	if ( !dt || tagnum < 0 ) return "";
	if ( dt->skelIndex < 0 )
	{
		const dtikianimdef_t *ad = TIKI_GetAnimDef( dt, 0 );
		const tikiHeader_t *th;
		if ( !ad || tagnum >= dt->num_tags || tagnum >= TIKI_MAX_TAGS ) return "";
		th = (const tikiHeader_t *)TIKI_GetAnim( ad->handle );
		if ( !th || tagnum >= th->numTags || th->ofsTags[tagnum] <= 0 ) return "";
		return (const char *)( (const uint8_t *)th + th->ofsTags[tagnum] );
	}
	else
	{
		const skelHeader_t *skel = (const skelHeader_t *)TIKI_GetSkel( dt->skelIndex );
		const skelBoneName_t *bones;
		if ( !skel || tagnum >= skel->numbones ) return "";
		bones = (const skelBoneName_t *)( (const uint8_t *)skel + skel->ofsBones );
		return bones[tagnum].name;
	}
}

static void TIKI_QuatMult( const float a[4], const float b[4], float out[4] )
{
	out[0] = a[0] * b[3] + b[0] * a[3] + a[1] * b[2] - a[2] * b[1];
	out[1] = b[1] * a[3] + a[1] * b[3] + a[2] * b[0] - a[0] * b[2];
	out[2] = a[2] * b[3] + b[2] * a[3] + b[1] * a[0] - a[1] * b[0];
	out[3] = a[3] * b[3] - a[0] * b[0] - b[1] * a[1] - a[2] * b[2];
}

/* Matches QuatToMat / ScaleQuatToMat in renderer_glue.c and tr_mesh.c */
static void TIKI_QuatToMat3( const float q[4], vec3_t m[3] )
{
	float x2 = q[0] + q[0], y2 = q[1] + q[1], z2 = q[2] + q[2];
	float xx = q[0] * x2, xy = q[0] * y2, xz = q[0] * z2;
	float yy = q[1] * y2, yz = q[1] * z2, zz = q[2] * z2;
	float wx = q[3] * x2, wy = q[3] * y2, wz = q[3] * z2;

	m[0][0] = 1.0f - ( yy + zz );
	m[0][1] = xy - wz;
	m[0][2] = xz + wy;
	m[1][0] = xy + wz;
	m[1][1] = 1.0f - ( xx + zz );
	m[1][2] = yz - wx;
	m[2][0] = xz - wy;
	m[2][1] = yz + wx;
	m[2][2] = 1.0f - ( xx + yy );
}

static void TIKI_ReadSkelBone( int version, const skelAnimHeader_t *sah, int frame, int bone,
                               float q[4], float offset[3] )
{
	int k;
	if ( !sah || TIKI_SkelNumFrames( sah ) <= 0 || bone < 0 || bone >= TIKI_SkelNumBones( sah ) )
	{
		q[0] = q[1] = q[2] = 0.0f; q[3] = 1.0f;
		offset[0] = offset[1] = offset[2] = 0.0f;
		return;
	}
	if ( frame < 0 || frame >= TIKI_SkelNumFrames( sah ) ) frame = 0;

	if ( version == 2 )
	{
		/* Alice v2: 0x28-byte frame header + 28-byte float bones (quat[4], offset[3]) */
		int stride = 0x28 + TIKI_SkelNumBones( sah ) * 28;
		const float *bf = (const float *)( (const uint8_t *)sah + sah->ofsFrames + frame * stride + 0x28 + bone * 28 );
		for ( k = 0; k < 4; k++ ) q[k] = bf[k];
		for ( k = 0; k < 3; k++ ) offset[k] = bf[4 + k];
	}
	else
	{
		/* FAKK2 v3: compressed short bones */
		int stride = (int)offsetof( skelFrame_t, bones ) + TIKI_SkelNumBones( sah ) * (int)sizeof( skelBone_t );
		const skelFrame_t *sf = (const skelFrame_t *)( (const uint8_t *)sah + sah->ofsFrames + frame * stride );
		const skelBone_t *sb = &sf->bones[bone];
		for ( k = 0; k < 4; k++ ) q[k] = (float)sb->shortQuat[k] / (float)TIKI_BONE_QUAT_MULTIPLIER;
		for ( k = 0; k < 3; k++ ) offset[k] = (float)sb->shortOffset[k] / (float)TIKI_BONE_OFFSET_MULTIPLIER;
	}
}

static void TIKI_QuatSlerp( const float from[4], const float to[4], float t, float out[4] )
{
	float cosom, abs_cosom, sinom, omega, scale0, scale1;
	float to1[4];

	cosom = from[0] * to[0] + from[1] * to[1] + from[2] * to[2] + from[3] * to[3];
	if ( cosom < 0.0f )
	{
		abs_cosom = -cosom;
		to1[0] = -to[0];
		to1[1] = -to[1];
		to1[2] = -to[2];
		to1[3] = -to[3];
	}
	else
	{
		abs_cosom = cosom;
		to1[0] = to[0];
		to1[1] = to[1];
		to1[2] = to[2];
		to1[3] = to[3];
	}

	if ( ( 1.0f - abs_cosom ) > 0.0001f )
	{
		omega = (float)acos( (double)abs_cosom );
		sinom = (float)sin( (double)omega );
		scale0 = (float)sin( (double)( ( 1.0f - t ) * omega ) ) / sinom;
		scale1 = (float)sin( (double)( t * omega ) ) / sinom;
	}
	else
	{
		scale0 = 1.0f - t;
		scale1 = t;
	}

	out[0] = scale0 * from[0] + scale1 * to1[0];
	out[1] = scale0 * from[1] + scale1 * to1[1];
	out[2] = scale0 * from[2] + scale1 * to1[2];
	out[3] = scale0 * from[3] + scale1 * to1[3];
}

static orientation_t TIKI_EvalTagOrientation( int handle, int anim, int frame, int tagnum, float scale,
                                              int *bone_tag, vec4_t *bone_quat,
                                              int crossblend_anim, int crossblend_frame, float crossblend_lerp,
                                              qboolean uselegs, qboolean usetorso,
                                              int torso_anim, int torso_frame,
                                              int torso_crossblend_anim, int torso_crossblend_frame,
                                              float torso_crossblend_lerp, const tiki_lerp_t *lerp )
{
	orientation_t out;
	dtiki_t *dt = TIKI_GetTiki( handle );
	const dtikianimdef_t *adLeg, *adTorso, *adLegCB, *adTorsoCB;
	const skelHeader_t *skel;
	const skelAnimHeader_t *sahLeg = NULL, *sahTorso = NULL;
	const skelAnimHeader_t *sahLegCB = NULL, *sahTorsoCB = NULL;
	const skelAnimHeader_t *sahLegOld = NULL, *sahTorsoOld = NULL;
	const skelBoneName_t *boneDefs;
	int chain[TIKI_SKEL_MAXBONES], chainLen = 0, cur;
	vec3_t curAxis[3], curOrigin;
	float curQuat[4];
	qboolean hasParent = qfalse;
	float totalScale;

	Com_Memset( &out, 0, sizeof( out ) );
	AxisClear( out.axis );
	if ( !dt || tagnum < 0 ) return out;
	if ( dt->skelIndex < 0 )
	{
		const tikiHeader_t *th;
		const float *td;
		int useFrame = frame;
		if ( tagnum >= dt->num_tags || tagnum >= TIKI_MAX_TAGS ) return out;
		adLeg = TIKI_GetAnimDef( dt, anim >= 0 ? anim : 0 );
		if ( !adLeg ) return out;
		th = (const tikiHeader_t *)TIKI_GetAnim( adLeg->handle );
		if ( !th || th->numFrames <= 0 || tagnum >= th->numTags || th->ofsTags[tagnum] <= 0 ) return out;
		if ( useFrame < 0 || useFrame >= th->numFrames ) useFrame = 0;
		/* Each .tan tag entry is char name[64] followed by numFrames * (vec3_t origin + vec3_t axis[3]) (48 bytes) */
		td = (const float *)( (const uint8_t *)th + th->ofsTags[tagnum] + 64 + useFrame * 48 );
		totalScale = dt->load_scale * scale;
		out.origin[0] = ( dt->load_origin[0] + td[0] ) * totalScale;
		out.origin[1] = ( dt->load_origin[1] + td[1] ) * totalScale;
		out.origin[2] = ( dt->load_origin[2] + td[2] ) * totalScale;
		out.axis[0][0] = td[3];  out.axis[0][1] = td[4];  out.axis[0][2] = td[5];
		out.axis[1][0] = td[6];  out.axis[1][1] = td[7];  out.axis[1][2] = td[8];
		out.axis[2][0] = td[9];  out.axis[2][1] = td[10]; out.axis[2][2] = td[11];
		if ( lerp && lerp->backlerp > 0.0f && ( lerp->oldanim != anim || lerp->oldframe != frame ) )
		{
			const tikiHeader_t *oldth = NULL;
			const dtikianimdef_t *adOld = TIKI_GetAnimDef( dt, lerp->oldanim );
			if ( adOld ) oldth = (const tikiHeader_t *)TIKI_GetAnim( adOld->handle );
			if ( oldth && lerp->oldframe >= 0 && lerp->oldframe < oldth->numFrames
			     && tagnum < oldth->numTags && oldth->ofsTags[tagnum] > 0 )
			{
				const float *otd = (const float *)( (const uint8_t *)oldth + oldth->ofsTags[tagnum] + 64 + lerp->oldframe * 48 );
				int r, c;
				for ( r = 0; r < 3; r++ )
				{
					out.origin[r] += lerp->backlerp * ( otd[r] - td[r] ) * totalScale;
					for ( c = 0; c < 3; c++ )
						out.axis[r][c] += lerp->backlerp * ( otd[3 + r * 3 + c] - out.axis[r][c] );
					VectorNormalize( out.axis[r] );
				}
			}
		}
		return out;
	}
	skel = (const skelHeader_t *)TIKI_GetSkel( dt->skelIndex );
	if ( !skel || tagnum < 0 || tagnum >= skel->numbones ) return out;

	if ( uselegs || !usetorso )
	{
		adLeg = TIKI_GetAnimDef( dt, anim >= 0 ? anim : 0 );
		if ( adLeg ) sahLeg = (const skelAnimHeader_t *)TIKI_GetAnim( adLeg->handle );
		if ( crossblend_lerp >= 0.0f && crossblend_lerp < 1.0f && crossblend_anim >= 0 )
		{
			adLegCB = TIKI_GetAnimDef( dt, crossblend_anim );
			if ( adLegCB ) sahLegCB = (const skelAnimHeader_t *)TIKI_GetAnim( adLegCB->handle );
		}
	}
	if ( usetorso )
	{
		adTorso = TIKI_GetAnimDef( dt, torso_anim >= 0 ? torso_anim : 0 );
		if ( adTorso ) sahTorso = (const skelAnimHeader_t *)TIKI_GetAnim( adTorso->handle );
		if ( torso_crossblend_lerp >= 0.0f && torso_crossblend_lerp < 1.0f && torso_crossblend_anim >= 0 )
		{
			adTorsoCB = TIKI_GetAnimDef( dt, torso_crossblend_anim );
			if ( adTorsoCB ) sahTorsoCB = (const skelAnimHeader_t *)TIKI_GetAnim( adTorsoCB->handle );
		}
	}
	if ( lerp )
	{
		const dtikianimdef_t *adOld;
		if ( sahLeg && lerp->backlerp > 0.0f && ( lerp->oldanim != anim || lerp->oldframe != frame ) )
		{
			adOld = TIKI_GetAnimDef( dt, lerp->oldanim );
			if ( adOld ) sahLegOld = (const skelAnimHeader_t *)TIKI_GetAnim( adOld->handle );
		}
		if ( sahTorso && lerp->torso_backlerp > 0.0f
		     && ( lerp->torso_oldanim != torso_anim || lerp->torso_oldframe != torso_frame ) )
		{
			adOld = TIKI_GetAnimDef( dt, lerp->torso_oldanim );
			if ( adOld ) sahTorsoOld = (const skelAnimHeader_t *)TIKI_GetAnim( adOld->handle );
		}
	}
	if ( !sahLeg && !sahTorso ) return out;
	if ( !sahLeg ) sahLeg = sahTorso;
	if ( !sahTorso ) sahTorso = sahLeg;

	boneDefs = (const skelBoneName_t *)( (const uint8_t *)skel + skel->ofsBones );

	cur = tagnum;
	while ( cur >= 0 && cur < skel->numbones && chainLen < TIKI_SKEL_MAXBONES )
	{
		chain[chainLen++] = cur;
		cur = boneDefs[cur].parent;
	}

	AxisClear( curAxis );
	VectorClear( curOrigin );
	curQuat[0] = curQuat[1] = curQuat[2] = 0.0f; curQuat[3] = 1.0f;
	totalScale = dt->load_scale * scale;

	while ( chainLen > 0 )
	{
		int b = chain[--chainLen];
		const skelAnimHeader_t *sah, *sahCB, *sahOld;
		int useFrame, useCBFrame, useOldFrame = 0;
		float useCBLerp, useBacklerp = 0.0f;
		float q[4], offset[3], nextQuat[4];
		vec3_t worldOff;
		int k;

		if ( usetorso && ( !uselegs || boneDefs[b].flags != 1 ) )
		{
			sah = sahTorso;
			useFrame = torso_frame;
			sahCB = sahTorsoCB;
			useCBFrame = torso_crossblend_frame;
			useCBLerp = torso_crossblend_lerp;
			sahOld = sahTorsoOld;
			if ( sahOld )
			{
				useOldFrame = lerp->torso_oldframe;
				useBacklerp = lerp->torso_backlerp;
			}
		}
		else
		{
			sah = sahLeg;
			useFrame = frame;
			sahCB = sahLegCB;
			useCBFrame = crossblend_frame;
			useCBLerp = crossblend_lerp;
			sahOld = sahLegOld;
			if ( sahOld )
			{
				useOldFrame = lerp->oldframe;
				useBacklerp = lerp->backlerp;
			}
		}

		TIKI_ReadSkelBone( skel->version, sah, useFrame, b, q, offset );
		if ( sahOld )
		{
			float qOld[4], offsetOld[3], qBlend[4];
			TIKI_ReadSkelBone( skel->version, sahOld, useOldFrame, b, qOld, offsetOld );
			TIKI_QuatSlerp( qOld, q, 1.0f - useBacklerp, qBlend );
			for ( k = 0; k < 4; k++ ) q[k] = qBlend[k];
			for ( k = 0; k < 3; k++ ) offset[k] += useBacklerp * ( offsetOld[k] - offset[k] );
		}
		if ( sahCB && useCBLerp >= 0.0f && useCBLerp < 1.0f )
		{
			float qCB[4], offsetCB[3], qBlend[4];
			TIKI_ReadSkelBone( skel->version, sahCB, useCBFrame, b, qCB, offsetCB );
			TIKI_QuatSlerp( qCB, q, useCBLerp, qBlend );
			for ( k = 0; k < 4; k++ ) q[k] = qBlend[k];
			for ( k = 0; k < 3; k++ ) offset[k] = offsetCB[k] + useCBLerp * ( offset[k] - offsetCB[k] );
		}

		if ( !hasParent )
		{
			VectorCopy( offset, curOrigin );
			for ( k = 0; k < 4; k++ ) curQuat[k] = q[k];
			hasParent = qtrue;
		}
		else
		{
			for ( k = 0; k < 3; k++ )
			{
				worldOff[k] = curAxis[0][k] * offset[0] + curAxis[1][k] * offset[1] + curAxis[2][k] * offset[2];
				curOrigin[k] += worldOff[k];
			}
			TIKI_QuatMult( q, curQuat, nextQuat );
			for ( k = 0; k < 4; k++ ) curQuat[k] = nextQuat[k];
		}

		/* Apply bone controller rotation if present (NUM_BONE_CONTROLLERS = 5) */
		if ( bone_tag && bone_quat )
		{
			for ( k = 0; k < 5; k++ )
			{
				if ( bone_tag[k] == b )
				{
					TIKI_QuatMult( curQuat, bone_quat[k], nextQuat );
					curQuat[0] = nextQuat[0];
					curQuat[1] = nextQuat[1];
					curQuat[2] = nextQuat[2];
					curQuat[3] = nextQuat[3];
					break;
				}
			}
		}

		TIKI_QuatToMat3( curQuat, curAxis );
	}

	out.origin[0] = ( curOrigin[0] + dt->load_origin[0] ) * totalScale;
	out.origin[1] = ( curOrigin[1] + dt->load_origin[1] ) * totalScale;
	out.origin[2] = ( curOrigin[2] + dt->load_origin[2] ) * totalScale;
	AxisCopy( curAxis, out.axis );
	return out;
}

orientation_t TIKI_Tag_Orientation( int handle, int anim, int frame, int tagnum, float scale,
                                    int *bone_tag, vec4_t *bone_quat )
{
	return TIKI_EvalTagOrientation( handle, anim, frame, tagnum, scale, bone_tag, bone_quat,
	                                -1, 0, -1.0f, qtrue, qfalse, 0, 0, -1, 0, -1.0f, NULL );
}

orientation_t TIKI_Tag_OrientationEx( int handle, int anim, int frame, int tagnum, float scale,
                                      int *bone_tag, vec4_t *bone_quat, int crossblend_anim,
                                      int crossblend_frame, float crossblend_lerp, qboolean uselegs,
                                      qboolean usetorso, int torso_anim, int torso_frame,
                                      int torso_crossblend_anim, int torso_crossblend_frame,
                                      float torso_crossblend_lerp )
{
	return TIKI_EvalTagOrientation( handle, anim, frame, tagnum, scale, bone_tag, bone_quat,
	                                crossblend_anim, crossblend_frame, crossblend_lerp,
	                                uselegs, usetorso, torso_anim, torso_frame,
	                                torso_crossblend_anim, torso_crossblend_frame, torso_crossblend_lerp, NULL );
}

/*
 * What is attached to a tag has to move with the drawn model, which blends
 * from the old frame to the current one and then with the cross-blend. Without
 * the old frame it jumped once per animation frame, such as the sword on
 * Julie's back while running. (ref: a47d10e6)
 */
orientation_t TIKI_Tag_LerpedOrientation( int handle, int anim, int frame, int tagnum, float scale,
                                          int *bone_tag, vec4_t *bone_quat, int crossblend_anim,
                                          int crossblend_frame, float crossblend_lerp, qboolean uselegs,
                                          qboolean usetorso, int torso_anim, int torso_frame,
                                          int torso_crossblend_anim, int torso_crossblend_frame,
                                          float torso_crossblend_lerp, const tiki_lerp_t *lerp )
{
	return TIKI_EvalTagOrientation( handle, anim, frame, tagnum, scale, bone_tag, bone_quat,
	                                crossblend_anim, crossblend_frame, crossblend_lerp,
	                                uselegs, usetorso, torso_anim, torso_frame,
	                                torso_crossblend_anim, torso_crossblend_frame, torso_crossblend_lerp, lerp );
}

/* -------------------------------------------------------------------------
 * Alias System
 * ------------------------------------------------------------------------- */

qboolean TIKI_Alias_Add( int handle, const char *alias, const char *name, const char *parameters )
{
	tiki_slot_t *slot;
	tiki_alias_entry_t *e;
	int i;
	(void)parameters;
	if ( handle < 0 || handle >= TIKI_MAX_MODELS || !s_tikis[handle].inUse || !alias || !name ) return qfalse;
	slot = &s_tikis[handle];
	if ( !slot->aliases )
	{
		slot->maxAliases = 64;
		slot->aliases = (tiki_alias_entry_t *)TIKI_Alloc( sizeof( tiki_alias_entry_t ) * slot->maxAliases );
	}
	/* an alias name is unique, as in the original engine: the game and cgame both register a
	   model's aliases on a listen server, and a second copy would change the random picks */
	for ( i = 0; i < slot->numAliases; i++ )
	{
		if ( !Q_stricmp( slot->aliases[i].alias, alias ) ) return qtrue;
	}
	if ( slot->numAliases >= slot->maxAliases ) return qfalse;
	e = &slot->aliases[slot->numAliases++];
	Q_strncpyz( e->alias, alias, sizeof( e->alias ) );
	Q_strncpyz( e->name, name, sizeof( e->name ) );
	e->weight = 1.0f;
	return qtrue;
}

const char *TIKI_Alias_FindRandom( int handle, const char *alias )
{
	tiki_slot_t *slot;
	int i, nameLen, matches = 0, pick;
	if ( handle < 0 || handle >= TIKI_MAX_MODELS || !s_tikis[handle].inUse || !alias || !alias[0] ) return NULL;
	slot = &s_tikis[handle];
	nameLen = (int)strlen( alias );
	for ( i = 0; i < slot->numAliases; i++ )
	{
		if ( TIKI_AnimNameMatches( slot->aliases[i].alias, alias, nameLen ) ) matches++;
	}
	if ( matches == 0 ) return NULL;
	pick = s_tikiRand() % matches;
	for ( i = 0; i < slot->numAliases; i++ )
	{
		if ( TIKI_AnimNameMatches( slot->aliases[i].alias, alias, nameLen ) && pick-- == 0 )
		{
			return slot->aliases[i].name;
		}
	}
	return NULL;
}

void TIKI_Alias_Dump( int handle ) { (void)handle; }
void TIKI_Alias_Clear( int handle )
{
	if ( handle >= 0 && handle < TIKI_MAX_MODELS && s_tikis[handle].inUse )
	{
		s_tikis[handle].numAliases = 0;
	}
}

const char *TIKI_Alias_FindDialog( int handle, const char *alias, int random, int entity_number )
{
	(void)random; (void)entity_number;
	return TIKI_Alias_FindRandom( handle, alias );
}

static int s_globalAliasGen;

qboolean TIKI_GlobalAlias_Add( const char *alias, const char *name, const char *parameters )
{
	tiki_alias_entry_t *e;
	(void)parameters;
	int i;
	if ( !alias || !name ) return qfalse;
	for ( i = 0; i < s_numGlobalAliases; i++ )
	{
		if ( !Q_stricmp( s_globalAliases[i].alias, alias ) ) return qtrue; /* unique, as above */
	}
	if ( s_numGlobalAliases >= TIKI_MAX_ALIASES ) return qfalse;
	e = &s_globalAliases[s_numGlobalAliases++];
	Q_strncpyz( e->alias, alias, sizeof( e->alias ) );
	Q_strncpyz( e->name, name, sizeof( e->name ) );
	e->weight = 1.0f;
	s_globalAliasGen++;
	return qtrue;
}

const char *TIKI_GlobalAlias_FindRandom( const char *alias )
{
	int i, nameLen, matches = 0, pick;
	if ( !alias || !alias[0] ) return NULL;
	nameLen = (int)strlen( alias );
	for ( i = 0; i < s_numGlobalAliases; i++ )
	{
		if ( TIKI_AnimNameMatches( s_globalAliases[i].alias, alias, nameLen ) ) matches++;
	}
	if ( matches == 0 ) return NULL;
	pick = s_tikiRand() % matches;
	for ( i = 0; i < s_numGlobalAliases; i++ )
	{
		if ( TIKI_AnimNameMatches( s_globalAliases[i].alias, alias, nameLen ) && pick-- == 0 )
		{
			return s_globalAliases[i].name;
		}
	}
	return NULL;
}

void TIKI_GlobalAlias_Dump( void ) {}
void TIKI_GlobalAlias_Clear( void )
{
	s_numGlobalAliases = 0;
	s_globalAliasGen++;
}

int TIKI_GlobalAlias_Generation( void ) { return s_globalAliasGen; }
int TIKI_GlobalAlias_Count( void ) { return s_numGlobalAliases; }

qboolean TIKI_GlobalAlias_Get( int index, const char **alias, const char **name )
{
	if ( index < 0 || index >= s_numGlobalAliases ) return qfalse;
	*alias = s_globalAliases[index].alias;
	*name = s_globalAliases[index].name;
	return qtrue;
}
