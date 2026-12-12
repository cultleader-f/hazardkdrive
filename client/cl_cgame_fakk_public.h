/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

#ifndef __CL_CGAME_FAKK_PUBLIC_H__
#define __CL_CGAME_FAKK_PUBLIC_H__

/*
 * Standalone FAKK2 CGame API (CGAME_IMPORT_API_VERSION = 3) definitions.
 * Prefixed with fcgame_ so they can coexist with the engine's q_shared.h structs.
 */

#include "../server/sv_fgame_public.h"
#include "../qcommon/tr_types.h"

#define FCGAME_IMPORT_API_VERSION  3
#define FCGAME_MAX_SNAP_ENTITIES   256
#define FCGAME_MAX_SERVER_SOUNDS   32
#define FCGAME_MAX_CONFIGSTRINGS   1200
#define FCGAME_MAX_GAMESTATE_CHARS 16000
#define FCGAME_MAX_MODEL_SURFACES  32
#define FCGAME_NUM_BONE_CONTROLLERS 5

typedef struct
{
	int  stringOffsets[FCGAME_MAX_CONFIGSTRINGS];
	char stringData[FCGAME_MAX_GAMESTATE_CHARS];
	int  dataCount;
} fcgame_gameState_t;

/* Alice gameState_t (0x5344 bytes): 1328 configstrings + 16000 chars + dataCount */
typedef struct
{
	int  stringOffsets[ALICE_MAX_CONFIGSTRINGS];
	char stringData[FCGAME_MAX_GAMESTATE_CHARS];
	int  dataCount;
} alice_gameState_t;

/* FAKK2 glconfig_t (cgame/tr_types.h): identical to Q3's glconfig_t
 * EXCEPT it does NOT have Alice's `int loadingNarrow` before vidWidth/vidHeight. */
typedef struct
{
	char                 renderer_string[MAX_STRING_CHARS];
	char                 vendor_string[MAX_STRING_CHARS];
	char                 version_string[MAX_STRING_CHARS];
	char                 extensions_string[MAX_STRING_CHARS * 2];

	int                  maxTextureSize;
	int                  maxActiveTextures;

	int                  colorBits, depthBits, stencilBits;

	glDriverType_t       driverType;
	glHardwareType_t     hardwareType;

	qboolean             deviceSupportsGamma;
	textureCompression_t textureCompression;
	qboolean             textureEnvAddAvailable;

	int                  vidWidth, vidHeight;
	float                windowAspect;
	int                  displayFrequency;

	qboolean             isFullscreen;
	qboolean             stereoEnabled;
	qboolean             smpActive;
} fcgame_glconfig_t;

/* FAKK2 refEntity_t (cgame/tr_types.h): differs from Alice's renderer refEntity_t
 * (no unknown08 at +0x08, and flat bone_tag[5] / bone_quat[5] arrays). */
typedef struct
{
	refEntityType_t    reType;
	int                renderfx;
	qhandle_t          hModel;

	vec3_t             lightingOrigin;
	float              shadowPlane;

	vec3_t             axis[3];
	qboolean           nonNormalizedAxes;
	float              origin[3];
	int                anim;
	int                oldanim;
	short              oldframe;
	short              frame;
	float              scale;

	qboolean           useAngles;

	int                torso_anim;
	int                torso_oldanim;
	short              torso_frame;
	short              torso_oldframe;

	float              crossblend_lerp;
	float              crossblend_backlerp;
	int                crossblend_anim;
	short              crossblend_frame;
	short              crossblend_oldframe;
	int                uselegs;

	float              torso_crossblend_lerp;
	float              torso_crossblend_backlerp;
	int                torso_crossblend_anim;
	short              torso_crossblend_frame;
	short              torso_crossblend_oldframe;
	int                usetorso;

	float              oldorigin[3];
	float              backlerp;
	float              torso_backlerp;

	int                skinNum;
	qhandle_t          customSkin;
	qhandle_t          customShader;

	byte               shaderRGBA[4];
	float              shaderTexCoord[2];
	float              shaderTime;

	int                entityNumber;

	byte               surfaces[FCGAME_MAX_MODEL_SURFACES];
	short              shader_data[2];

	int                bone_tag[FCGAME_NUM_BONE_CONTROLLERS];
	vec4_t             bone_quat[FCGAME_NUM_BONE_CONTROLLERS];

	void              *of;
	void              *nf;
	void              *tiki;
	int                bonestart;

	float              radius;
	float              rotation;
} fcgame_refEntity_t;

typedef struct
{
	vec3_t   origin;
	int      entity_number;
	int      channel;
	short    sound_index;
	float    volume;
	float    min_dist;
	qboolean stop_flag;
} fcgame_server_sound_t;

typedef struct
{
	int                   snapFlags;
	int                   ping;

	int                   serverTime;

	byte                  areamask[MAX_MAP_AREA_BYTES];

	fgame_playerState_t   ps;

	int                   numEntities;
	fgame_entityState_t   entities[FCGAME_MAX_SNAP_ENTITIES];

	int                   numServerCommands;
	int                   serverCommandSequence;

	int                   number_of_sounds;
	fcgame_server_sound_t sounds[FCGAME_MAX_SERVER_SOUNDS];
} fcgame_snapshot_t;

/* Alice snapshot_t: identical layout with 0x200-byte alice_entityState_t entities[256] */
typedef struct
{
	int                   snapFlags;
	int                   ping;

	int                   serverTime;

	byte                  areamask[MAX_MAP_AREA_BYTES];

	fgame_playerState_t   ps;

	int                   numEntities;
	alice_entityState_t   entities[FCGAME_MAX_SNAP_ENTITIES];

	int                   numServerCommands;
	int                   serverCommandSequence;

	int                   number_of_sounds;
	fcgame_server_sound_t sounds[FCGAME_MAX_SERVER_SOUNDS];
} alice_snapshot_t;

typedef struct
{
	int apiversion;

	void (*Printf)( const char *fmt, ... );
	void (*DPrintf)( const char *fmt, ... );
	void (*DebugPrintf)( const char *fmt, ... );

	void *(*Malloc)( int size );
	void (*Free)( void *block );

	void (*Error)( int errorLevel, const char *fmt, ... );

	int (*Milliseconds)( void );

	cvar_t *(*Cvar_Get)( const char *var_name, const char *value, int flags );
	void (*Cvar_Set)( const char *var_name, const char *value );

	int (*Argc)( void );
	char *(*Argv)( int n );
	char *(*Args)( void );
	void (*AddCommand)( const char *cmd );

	int (*FS_ReadFile)( const char *name, void **buf, qboolean quiet );
	void (*FS_FreeFile)( void *buf );
	void (*FS_WriteFile)( const char *qpath, const void *buffer, int size );
	void (*FS_WriteTextFile)( const char *qpath, const void *buffer, int size );
	void (*SendConsoleCommand)( const char *text );

	void (*UpdateLoadingScreen)( void );

	void (*SendClientCommand)( const char *s );

	/* CM functions */
	void (*CM_LoadMap)( const char *name );
	clipHandle_t (*CM_InlineModel)( int index );
	int (*CM_NumInlineModels)( void );
	int (*CM_PointContents)( const vec3_t p, int headnode );
	int (*CM_TransformedPointContents)( const vec3_t p, int headnode, vec3_t origin, vec3_t angles );
	void (*CM_BoxTrace)( fgame_trace_t *results, const vec3_t start, const vec3_t end, const vec3_t mins,
	                      const vec3_t maxs, int headnode, int brushmask, qboolean cylinder );
	void (*CM_TransformedBoxTrace)( fgame_trace_t *results, const vec3_t start, const vec3_t end, const vec3_t mins,
	                                 const vec3_t maxs, int headnode, int brushmask, const vec3_t origin,
	                                 const vec3_t angles, qboolean cylinder );
	clipHandle_t (*CM_TempBoxModel)( const vec3_t mins, const vec3_t maxs, int contents );
	int (*CM_MarkFragments)( int numPoints, const vec3_t *points, const vec3_t projection, int maxPoints,
	                         vec3_t pointBuffer, int maxFragments, markFragment_t *fragmentBuffer );

	/* Sound */
	void (*S_StartSound)( vec3_t origin, int entnum, int entchannel, sfxHandle_t sfx, float volume, float min_dist );
	void (*S_StartLocalSound)( const char *sound_name );
	void (*S_StopSound)( int entnum, int channel );
	void (*S_ClearLoopingSounds)( void );
	void (*S_AddLoopingSound)( const vec3_t origin, const vec3_t velocity, sfxHandle_t sfx, float volume, float min_dist );
	void (*S_Respatialize)( int entityNum, vec3_t origin, vec3_t axis[3] );
	void (*S_BeginRegistration)( void );
	sfxHandle_t (*S_RegisterSound)( const char *sample );
	void (*S_EndRegistration)( void );
	void (*S_UpdateEntity)( int entityNum, const vec3_t origin, const vec3_t velocity, qboolean use_listener );
	void (*S_SetReverb)( int reverb_type, float reverb_level );
	void (*S_SetGlobalAmbientVolumeLevel)( float volume );

	/* Music */
	void (*MUSIC_NewSoundtrack)( const char *name );
	void (*MUSIC_UpdateMood)( int current_mood, int fallback_mood );
	void (*MUSIC_UpdateVolume)( float volume, float fade_time );

	/* Lip sync */
	float (*get_lip_length)( const char *name );
	byte *(*get_lip_amplitudes)( const char *name, int *number_of_amplitudes );

	/* Camera */
	float *(*get_camera_offset)( qboolean *lookactive, qboolean *resetview );

	/* Renderer */
	void (*BeginRegistration)( void );
	void (*EndRegistration)( void );

	void (*R_ClearScene)( void );
	void (*R_RenderScene)( const refdef_t *fd );
	void (*R_LoadWorldMap)( const char *mapname );
	qhandle_t (*R_RegisterModel)( const char *name );
	qhandle_t (*R_RegisterSkin)( const char *name );
	qhandle_t (*R_RegisterShader)( const char *name );
	qhandle_t (*R_RegisterShaderNoMip)( const char *name );
	void (*R_AddRefEntityToScene)( fcgame_refEntity_t *ent );
	void (*R_AddRefSpriteToScene)( fcgame_refEntity_t *ent );
	void (*R_AddLightToScene)( vec3_t origin, float intensity, float r, float g, float b, int type );
	void (*R_AddPolyToScene)( qhandle_t hShader, int numVerts, const polyVert_t *verts, int renderfx );
	void (*R_SetColor)( const vec4_t rgba );
	void (*R_DrawStretchPic)( float x, float y, float w, float h, float s1, float t1, float s2, float t2, qhandle_t hShader );
	fcgame_refEntity_t *(*R_GetRenderEntity)( int entityNumber );
	void (*R_ModelBounds)( clipHandle_t model, vec3_t mins, vec3_t maxs );
	float (*R_ModelRadius)( clipHandle_t model );
	float (*R_Noise)( float x, float y, float z, float t );
	void (*R_DebugLine)( vec3_t start, vec3_t end, float r, float g, float b, float alpha );

	void (*R_SwipeBegin)( float thistime, float life, qhandle_t shader );
	void (*R_SwipePoint)( vec3_t p1, vec3_t p2, float time );
	void (*R_SwipeEnd)( void );
	int (*R_GetShaderWidth)( qhandle_t shader );
	int (*R_GetShaderHeight)( qhandle_t shader );
	void (*R_DrawBox)( float x, float y, float w, float h );

	/* Client shared state */
	void (*GetGameState)( fcgame_gameState_t *gamestate );
	int (*GetSnapshot)( int snapshotNumber, fcgame_snapshot_t *snapshot );
	void (*GetCurrentSnapshotNumber)( int *snapshotNumber, int *serverTime );
	void (*GetGlconfig)( fcgame_glconfig_t *glconfig );

	qboolean (*GetParseEntityState)( int parseEntityNumber, fgame_entityState_t *state );
	int (*GetCurrentCmdNumber)( void );
	qboolean (*GetUserCmd)( int cmdNumber, fgame_usercmd_t *ucmd );
	qboolean (*GetServerCommand)( int serverCommandNumber );

	/* Alias */
	qboolean (*Alias_Add)( const char *alias, const char *name, const char *parameters );
	const char *(*Alias_FindRandom)( const char *alias );
	void (*Alias_Dump)( void );
	void (*Alias_Clear)( void );

	/* TIKI */
	int (*TIKI_GetHandle)( qhandle_t handle );
	int (*NumAnims)( int tikihandle );
	int (*NumSkins)( int tikihandle );
	int (*NumSurfaces)( int tikihandle );
	int (*NumTags)( int tikihandle );
	qboolean (*InitCommands)( int tikihandle, fgame_tiki_cmd_t *tiki_cmd );
	void (*CalculateBounds)( int tikihandle, float scale, vec3_t mins, vec3_t maxs );
	void (*FlushAll)( void );
	const char *(*TIKI_NameForNum)( int tikihandle );

	const char *(*Anim_NameForNum)( int tikihandle, int animnum );
	int (*Anim_NumForName)( int tikihandle, const char *name );
	int (*Anim_Random)( int tikihandle, const char *name );
	int (*Anim_NumFrames)( int tikihandle, int animnum );
	float (*Anim_Time)( int tikihandle, int animnum );
	void (*Anim_Delta)( int tikihandle, int animnum, vec3_t delta );
	int (*Anim_Flags)( int tikihandle, int animnum );
	int (*Anim_CrossblendTime)( int tikihandle, int animnum );
	qboolean (*Anim_HasCommands)( int tikihandle, int animnum );

	qboolean (*Frame_Commands)( int tikihandle, int animnum, int framenum, fgame_tiki_cmd_t *tiki_cmd );
	void (*Frame_Delta)( int tikihandle, int animnum, int framenum, vec3_t delta );
	float (*Frame_Time)( int tikihandle, int animnum, int framenum );
	void (*Frame_Bounds)( int tikihandle, int animnum, int framenum, float scale, vec3_t mins, vec3_t maxs );
	float (*Frame_Radius)( int tikihandle, int animnum, int framenum );

	int (*Surface_NameToNum)( int tikihandle, const char *name );
	const char *(*Surface_NumToName)( int tikihandle, int num );
	int (*Surface_Flags)( int tikihandle, int num );
	int (*Surface_NumSkins)( int tikihandle, int num );

	int (*Tag_NumForName)( int tikihandle, const char *name );
	const char *(*Tag_NameForNum)( int tikihandle, int num );
	orientation_t (*Tag_Orientation)( int tikihandle, int anim, int frame, int tagnum, float scale,
	                                  int *bone_tag, vec4_t *bone_quat );
	orientation_t (*Tag_OrientationEx)( int tikihandle, int anim, int frame, int tagnum, float scale,
	                                    int *bone_tag, vec4_t *bone_quat, int crossblend_anim,
	                                    int crossblend_frame, float crossblend_lerp, qboolean uselegs,
	                                    qboolean usetorso, int torso_anim, int torso_frame,
	                                    int torso_crossblend_anim, int torso_crossblend_frame,
	                                    float torso_crossblend_lerp );

	orientation_t (*Tag_NamedOrientation)( int tikihandle, int anim, int frame, float scale,
	                                       const char *tagName, int *bone_tag, vec4_t *bone_quat );
	orientation_t (*Tag_LerpedOrientation)( int tikihandle, fcgame_refEntity_t *model, int tagnum );

	qboolean (*TIKI_Alias_Add)( int tikihandle, const char *alias, const char *name, const char *parameters );
	const char *(*TIKI_Alias_FindRandom)( int tikihandle, const char *alias );
	void (*TIKI_Alias_Dump)( int tikihandle );
	void (*TIKI_Alias_Clear)( int tikihandle );
	const char *(*TIKI_Alias_FindDialog)( int tikihandle, const char *alias, int random, int entity_number );
} fcgame_import_t;

/* Alice clientGameImport_t (0x1F4 = 500 bytes = 125 dwords, verified from Alice's engine):
 * Slots 0..123 (+0x000..+0x1EC) match fcgame_import_t identically;
 * Slot 124 (+0x1F0) returns the 60-byte shared engine/game/cgame struct. */
typedef struct
{
	fcgame_import_t base;
	void *(*GetSharedData)( void );
} alice_cgame_import_t;

typedef struct
{
	void (*CG_Init)( fcgame_import_t *imported, int serverMessageNum, int serverCommandSequence );
	void (*CG_Shutdown)( void );
	void (*CG_DrawActiveFrame)( int serverTime, stereoFrame_t stereoView, qboolean demoPlayback );
	qboolean (*CG_ConsoleCommand)( void );
	void (*CG_GetRendererConfig)( void );
	void (*CG_Draw2D)( void );
	void (*CG_EyePosition)( vec3_t *eye_pos );
} fcgame_export_t;

typedef fcgame_export_t *(__cdecl *GetCGameAPI_t)( void );

#endif /* __CL_CGAME_FAKK_PUBLIC_H__ */
