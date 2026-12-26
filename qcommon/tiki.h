#ifndef __TIKI_H__
#define __TIKI_H__

/*
 * qcommon/tiki.h -- Shared Engine TIKI & Alias subsystem for hazardkdrive.
 * Serves renderer/ (refimport_t + TIKI_GetSkel/TIKI_GetAnim),
 * server/sv_game_api.c (game_import_t), and client/cl_cgame_api.c (clientGameImport_t).
 */

#include "q_shared.h"
#include "qfiles.h"

#ifdef __cplusplus
extern "C" {
#endif

#define TIKI_MAX_MODELS        512
#define TIKI_MAX_SKELS         256
#define TIKI_MAX_ANIMS         4096

#define TIKI_CMD_MAX_ARGS_E    13
#define TIKI_CMD_MAX_CMDS_E    128

typedef struct
{
	int  num_args;
	char *args[TIKI_CMD_MAX_ARGS_E];
} tiki_singlecmd_engine_t;

typedef struct
{
	int                     num_cmds;
	tiki_singlecmd_engine_t cmds[TIKI_CMD_MAX_CMDS_E];
} tiki_cmd_engine_t;

/* Core registration / cache */
int              TIKI_RegisterTiki( const char *name );
void             TIKI_FreeTiki( int handle );
dtiki_t         *TIKI_GetTiki( int handle );
void            *TIKI_GetSkel( int skelHandle );
void            *TIKI_GetAnim( int animHandle );
void             TIKI_FreeAll( void );

/* Model queries */
qboolean         TIKI_IsModel( int handle );
const char      *TIKI_NameForNum( int handle );
int              TIKI_NumAnims( int handle );
int              TIKI_NumSkins( int handle );
int              TIKI_NumSurfaces( int handle );
int              TIKI_NumTags( int handle );
void             TIKI_CalculateBounds( int handle, float scale, vec3_t mins, vec3_t maxs );
float            TIKI_GlobalRadius( int handle );
qboolean         TIKI_InitCommands( int handle, qboolean isServer, tiki_cmd_engine_t *outCmd );

/* Animation queries */
const char      *TIKI_Anim_NameForNum( int handle, int animnum );
int              TIKI_Anim_NumForName( int handle, const char *name );
int              TIKI_Anim_Random( int handle, const char *name );
/* random source for the *_Random / FindRandom picks; NULL restores the CRT rand() */
void             TIKI_SetRandSource( int ( *fn )( void ) );
int              TIKI_Anim_NumFrames( int handle, int animnum );
float            TIKI_Anim_Time( int handle, int animnum );
void             TIKI_Anim_Delta( int handle, int animnum, vec3_t delta );
void             TIKI_Anim_AbsoluteDelta( int handle, int animnum, vec3_t delta );
int              TIKI_Anim_Flags( int handle, int animnum );
int              TIKI_Anim_CrossblendTime( int handle, int animnum );
qboolean         TIKI_Anim_HasCommands( int handle, int animnum, qboolean isServer );

/* Frame queries */
qboolean         TIKI_Frame_Commands( int handle, int animnum, int framenum, qboolean isServer, tiki_cmd_engine_t *outCmd );
void             TIKI_Frame_Delta( int handle, int animnum, int framenum, vec3_t delta );
float            TIKI_Frame_Time( int handle, int animnum, int framenum );
void             TIKI_Frame_Bounds( int handle, int animnum, int framenum, float scale, vec3_t mins, vec3_t maxs );
float            TIKI_Frame_Radius( int handle, int animnum, int framenum );

/* Surface queries */
int              TIKI_Surface_NameToNum( int handle, const char *name );
const char      *TIKI_Surface_NumToName( int handle, int surfnum );
int              TIKI_Surface_Flags( int handle, int surfnum );
int              TIKI_Surface_NumSkins( int handle, int surfnum );

/* Tag / bone queries */
int              TIKI_Tag_NumForName( int handle, const char *name );
const char      *TIKI_Tag_NameForNum( int handle, int tagnum );
orientation_t    TIKI_Tag_Orientation( int handle, int anim, int frame, int tagnum, float scale,
                                       int *bone_tag, vec4_t *bone_quat );
orientation_t    TIKI_Tag_OrientationEx( int handle, int anim, int frame, int tagnum, float scale,
                                         int *bone_tag, vec4_t *bone_quat, int crossblend_anim,
                                         int crossblend_frame, float crossblend_lerp, qboolean uselegs,
                                         qboolean usetorso, int torso_anim, int torso_frame,
                                         int torso_crossblend_anim, int torso_crossblend_frame,
                                         float torso_crossblend_lerp );

/* the frame a pose is coming from: backlerp is what is left of it (1 = all) */
typedef struct
{
	int   oldanim, oldframe;
	float backlerp;
	int   torso_oldanim, torso_oldframe;
	float torso_backlerp;
} tiki_lerp_t;

/* TIKI_Tag_OrientationEx between the old and the current frames, as the renderer draws them */
orientation_t    TIKI_Tag_LerpedOrientation( int handle, int anim, int frame, int tagnum, float scale,
                                             int *bone_tag, vec4_t *bone_quat, int crossblend_anim,
                                             int crossblend_frame, float crossblend_lerp, qboolean uselegs,
                                             qboolean usetorso, int torso_anim, int torso_frame,
                                             int torso_crossblend_anim, int torso_crossblend_frame,
                                             float torso_crossblend_lerp, const tiki_lerp_t *lerp );

/* Alias system (per-TIKI & global) */
qboolean         TIKI_Alias_Add( int handle, const char *alias, const char *name, const char *parameters );
const char      *TIKI_Alias_FindRandom( int handle, const char *alias );
void             TIKI_Alias_Dump( int handle );
void             TIKI_Alias_Clear( int handle );
const char      *TIKI_Alias_FindDialog( int handle, const char *alias, int random, int entity_number );

qboolean         TIKI_GlobalAlias_Add( const char *alias, const char *name, const char *parameters );
const char      *TIKI_GlobalAlias_FindRandom( const char *alias );
/* the table is shared by the game, cgame and UI; the generation changes on every Add and Clear */
int              TIKI_GlobalAlias_Generation( void );
int              TIKI_GlobalAlias_Count( void );
qboolean         TIKI_GlobalAlias_Get( int index, const char **alias, const char **name );
void             TIKI_GlobalAlias_Dump( void );
void             TIKI_GlobalAlias_Clear( void );

#ifdef __cplusplus
}
#endif

#endif /* __TIKI_H__ */
