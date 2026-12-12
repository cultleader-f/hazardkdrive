/*
===========================================================================
Copyright (C) 1999-2005 Id Software, Inc.

This file is part of Quake III Arena source code.

Quake III Arena source code is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License as
published by the Free Software Foundation; either version 2 of the License,
or (at your option) any later version.

Quake III Arena source code is distributed in the hope that it will be
useful, but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with Foobar; if not, write to the Free Software
Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA  02110-1301  USA
===========================================================================
*/
#ifndef __TR_PUBLIC_H
#define __TR_PUBLIC_H

#include "../qcommon/q_shared.h"
#include "../qcommon/tr_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define REF_API_VERSION 8

typedef struct dtiki_s dtiki_t;

typedef struct letterloc_s
{
	float pos[2];
	float size[2];
} letterloc_t;

typedef struct fontheader_t
{
	int         indirection[256];
	letterloc_t locations[256];
	char        name[256];
	float       height;
	float       aspectRatio;
	void       *shader;
	int         trhandle;
} fontheader_t;

/*
 * 54-entry refexport_t (0xd8 bytes on 32-bit).
 */
typedef struct refexport_s
{
	void          ( *Shutdown )( qboolean destroyWindow );                                      /* 00 */
	void          ( *BeginRegistration )( glconfig_t *config );                                 /* 01 */
	qhandle_t     ( *RegisterModel )( const char *name );                                       /* 02 */
	qhandle_t     ( *RegisterSkin )( const char *name );                                        /* 03 */
	qhandle_t     ( *RegisterShader )( const char *name );                                      /* 04 */
	qhandle_t     ( *RegisterShaderNoMip )( const char *name );                                 /* 05 */
	qhandle_t     ( *RefreshShaderNoMip )( const char *name );                                  /* 06 */
	qhandle_t     ( *RefreshStaticShaderNoMip )( const char *name, const char *imageName );     /* 07 */
	void          ( *EndRegistration )( void );                                                 /* 08 */
	void          ( *SetWorldVisData )( const byte *vis );                                      /* 09 */
	void          ( *LoadWorld )( const char *name );                                           /* 10 */
	void          ( *ClearScene )( void );                                                      /* 11 */
	void          ( *AddRefEntityToScene )( const refEntity_t *re );                            /* 12 */
	void          ( *AddRefSpriteToScene )( const refEntity_t *re );                            /* 13 */
	void          ( *AddPolyToScene )( qhandle_t hShader, int numVerts, const polyVert_t *verts, int num ); /* 14 */
	void          ( *AddLightToScene )( const vec3_t org, float intensity, float r, float g, float b, int type ); /* 15: type is the dlight flags (FAKK2 dlighttype_t) */
	void          ( *RenderScene )( const refdef_t *fd );                                       /* 16 */
	refEntity_t  *( *GetRenderEntity )( int entityNumber );                                     /* 17 */
	void          ( *SavePerformanceCounter )( void );                                          /* 18 */
	void          ( *SetColor )( const float *rgba );                                           /* 19 */
	void          ( *SetFull2DWindow )( void );                                                 /* 20 */
	void          ( *Set2DWindow )( int x, int y, int w, int h, float left, float right, float bottom, float top, float n, float f ); /* 21 */
	void          ( *DrawStretchPic )( float x, float y, float w, float h, float s1, float t1, float s2, float t2, qhandle_t hShader ); /* 22 */
	void          ( *DrawTilePic )( float x, float y, float w, float h, qhandle_t hShader );    /* 23 */
	void          ( *DrawTilePicOffset )( float x, float y, float w, float h, qhandle_t hShader, int offsetX, int offsetY ); /* 24 */
	void          ( *DrawStretchRaw )( int x, int y, int w, int h, int cols, int rows, const byte *data ); /* 25 */
	void          ( *DebugLine )( vec3_t start, vec3_t end, float r, float g, float b, float alpha ); /* 26 */
	void          ( *DrawBox )( float x, float y, float width, float height );                  /* 27 */
	void          ( *AddBox )( float x, float y, float width, float height );                   /* 28 */
	void          ( *BeginFrame )( stereoFrame_t stereoFrame );                                 /* 29 */
	void          ( *Scissor )( int x, int y, int width, int height );                          /* 30 */
	void          ( *DrawLineLoop )( vec2_t *points, int count, int stipple_factor, int stipple_mask ); /* 31 */
	void          ( *EndFrame )( int *frontEndMsec, int *backEndMsec );                         /* 32 */
	int           ( *MarkFragments )( int numPoints, const vec3_t *points, const vec3_t projection, int maxPoints, vec3_t pointBuffer, int maxFragments, markFragment_t *fragmentBuffer ); /* 33 */
	int           ( *LerpTag )( orientation_t *tag, qhandle_t model, int startFrame, int endFrame, float frac, const char *tagName ); /* 34 */
	void          ( *ModelBounds )( qhandle_t model, vec3_t mins, vec3_t maxs );                /* 35 */
	float         ( *ModelRadius )( qhandle_t model );                                          /* 36 */
	int           ( *TIKI_GetHandle )( qhandle_t handle );                                      /* 37 */
	void          ( *TIKI_FlushAll )( void );                                                   /* 38 */
	void          ( *DrawString )( fontheader_t *font, const char *text, float x, float y, float angle, float xspacing, float yspacing, float widthScale, float heightScale, int maxlen ); /* 39 */
	float         ( *GetFontHeight )( fontheader_t *font );                                     /* 40 */
	float         ( *GetFontStringWidth )( fontheader_t *font, const char *s );                 /* 41 */
	fontheader_t *( *LoadFont )( const char *name );                                            /* 42 */
	void          ( *SwipeBegin )( float thistime, float life, qhandle_t shader );              /* 43 */
	void          ( *SwipePoint )( vec3_t point1, vec3_t point2, float time );                  /* 44 */
	void          ( *SwipeEnd )( void );                                                        /* 45 */
	void          ( *SetRenderTime )( int t );                                                  /* 46 */
	int           ( *GetRenderTime )( void );                                                   /* 47 */
	float         ( *NoiseGet4f )( float x, float y, float z, float t );                        /* 48 */
	qboolean      ( *SetMode )( int mode, glconfig_t *glConfig );                               /* 49 */
	qboolean      ( *SetFullscreen )( qboolean fullscreen, glconfig_t *glConfig );              /* 50 */
	int           ( *GetShaderWidth )( qhandle_t handle );                                      /* 51 */
	int           ( *GetShaderHeight )( qhandle_t handle );                                     /* 52 */
	const char   *( *GetGraphicsInfo )( void );                                                 /* 53 */
} refexport_t;

/*
 * Matches Alice's 39-entry refimport_t (0x9c bytes) expected by RendererLib.
 */
typedef struct refimport_s
{
	void       ( *Printf )( int printLevel, const char *fmt, ... );                             /* 00 */
	void       ( *Error )( int errorLevel, const char *fmt, ... );                              /* 01 */
	int        ( *Milliseconds )( void );                                                       /* 02 */
	void       ( *Hunk_Clear )( void );                                                         /* 03 */
	void      *( *Hunk_Alloc )( int size );                                                     /* 04 */
	void      *( *Hunk_AllocateTempMemory )( int size );                                        /* 05 */
	void       ( *Hunk_FreeTempMemory )( void *block );                                         /* 06 */
	void      *( *Malloc )( int bytes );                                                        /* 07 */
	void       ( *Free )( void *buf );                                                          /* 08 */
	cvar_t    *( *Cvar_Get )( const char *name, const char *value, int flags );                 /* 09 */
	void       ( *Cvar_Set )( const char *name, const char *value );                            /* 10 */
	void       ( *Cmd_AddCommand )( const char *name, void ( *cmd )( void ) );                  /* 11 */
	void       ( *Cmd_RemoveCommand )( const char *name );                                      /* 12 */
	int        ( *Cmd_Argc )( void );                                                           /* 13 */
	char      *( *Cmd_Argv )( int i );                                                          /* 14 */
	void       ( *Cmd_ExecuteText )( int exec_when, const char *text );                         /* 15 */
	void       ( *CM_DrawDebugSurface )( void ( *drawPoly )( int color, int numPoints, float *points ) ); /* 16 */
	int        ( *FS_FOpenFileRead )( const char *filename, fileHandle_t *file, qboolean uniqueFILE, int flags ); /* 17 */
	int        ( *FS_Read )( void *buffer, int len, fileHandle_t f );                           /* 18 */
	void       ( *FS_FCloseFile )( fileHandle_t f );                                            /* 19 */
	int        ( *FS_Seek )( fileHandle_t f, long offset, int origin );                         /* 20 */
	int        ( *FS_FileIsInPAK )( const char *name, int *pCheckSum );                         /* 21 */
	int        ( *FS_ReadFile )( const char *name, void **buf );                                /* 22 */
	void       ( *FS_FreeFile )( void *buf );                                                   /* 23 */
	char     **( *FS_ListFiles )( const char *name, const char *extension, int *numfilesfound ); /* 24 */
	void       ( *FS_FreeFileList )( char **filelist );                                         /* 25 */
	void       ( *FS_WriteFile )( const char *qpath, const void *buffer, int size );            /* 26 */
	void      *( *TIKI_GetAnim )( int tikihandle );                                             /* 27 */
	dtiki_t   *( *TIKI_GetTiki )( int tikihandle );                                             /* 28 */
	void       ( *TIKI_FreeTiki )( int tikihandle );                                            /* 29 */
	int        ( *TIKI_RegisterTiki )( const char *path );                                      /* 30 */
	void       ( *TIKI_CalculateBounds )( int tikihandle, float scale, vec3_t mins, vec3_t maxs ); /* 31 */
	float      ( *TIKI_GlobalRadius )( int tikihandle );                                        /* 32 */
	void       ( *CM_BoxTrace )( trace_t *results, float *start, float *end, float *mins, float *maxs, clipHandle_t model, int brushmask, int capsule ); /* 33 */
	const char *( *CM_EntityString )( void );                                                   /* 34 */
	void       ( *CL_RefSetPerformanceCounters )( int total_tris, int total_verts, int total_texels, int world_tris, int world_verts, int character_lights ); /* 35 */
	void      *( *GetTraceInterface )( void );                                                  /* 36 */
	void      **DebugLines;                                                                     /* 37 */
	int       *numDebugLines;                                                                   /* 38 */
} refimport_t;

refexport_t *GetRefAPI( int apiVersion, refimport_t *rimp );

#ifdef __cplusplus
}
#endif

#endif // __TR_PUBLIC_H
