/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

#ifndef __SV_FGAME_PUBLIC_H__
#define __SV_FGAME_PUBLIC_H__

/*
 * Standalone FAKK2 Game API (GAME_API_VERSION = 4) definitions.
 * Prefixed with fgame_ so they can coexist with q_shared.h's structs,
 * which the network protocol still uses.
 */

#include "../qcommon/q_shared.h"

#define FGAME_API_VERSION       4

#define FGAME_MAX_STATS         32
#define FGAME_MAX_ACTIVE_ITEMS  32
#define FGAME_MAX_INVENTORY     32
#define FGAME_MAX_AMMO          32
#define FGAME_MAX_AMMOCOUNT     32
#define FGAME_NUM_BONE_CTRLS    5
#define FGAME_MAX_MODEL_SURFS   32
#define FGAME_TIKI_CMD_MAX_CMDS 128
#define FGAME_TIKI_CMD_MAX_ARGS 10
#define ALICE_TIKI_CMD_MAX_ARGS 13
#define FGAME_RF_DONTDRAW       ( 1 << 7 )
#define FGAME_RF_SKYORIGIN      ( 1 << 13 )
#define FGAME_RF_SKYENTITY      ( 1 << 14 )
#define FGAME_PMF_CAMERA_VIEW   ( 1 << 8 )
#define FGAME_SVF_NOCLIENT      ( 1 << 0 )
#define FGAME_SVF_BROADCAST     ( 1 << 2 )
#define FGAME_SVF_SENDONCE      ( 1 << 14 )
#define FGAME_SVF_SENT          ( 1 << 15 )

/* FAKK2 usercmd_t (fgame/q_shared.h): differs from Q3A's usercmd_t
 * (has byte msec/buttons/weapon and short angles[3] instead of int angles[3]). */
typedef struct
{
	int         serverTime;
	byte        msec;
	byte        buttons;
	byte        weapon;
	short       angles[3];
	signed char forwardmove, rightmove, upmove;
} fgame_usercmd_t;

#define FGAME_MAX_MODELS        384
#define FGAME_MAX_IMAGES        64
#define FGAME_MAX_LIGHTSTYLES   32
#define FGAME_MAX_ITEMS         64
#define FGAME_CS_MODELS         32
#define FGAME_CS_SOUNDS         ( FGAME_CS_MODELS + FGAME_MAX_MODELS )
#define FGAME_CS_IMAGES         ( FGAME_CS_SOUNDS + MAX_SOUNDS )
#define FGAME_CS_LIGHTSTYLES    ( FGAME_CS_IMAGES + FGAME_MAX_IMAGES )
#define FGAME_CS_PLAYERS        ( FGAME_CS_LIGHTSTYLES + FGAME_MAX_LIGHTSTYLES )
#define FGAME_MAX_CLIENTS       128 /* FAKK2's MAX_CLIENTS; Q3's is 64 */
#define FGAME_CS_ITEMS          ( FGAME_CS_PLAYERS + FGAME_MAX_CLIENTS ) /* 0x380, as FAKK2's HUD reads them */

/* Alice configstring layout (verified from Alice): MAX_MODELS = 512, MAX_CONFIGSTRINGS = 1328 */
#define ALICE_MAX_MODELS        512
#define ALICE_CS_MODELS         32
#define ALICE_CS_SOUNDS         0x220
#define ALICE_CS_IMAGES         0x320
#define ALICE_CS_LIGHTSTYLES    0x360
#define ALICE_CS_PLAYERS        0x380
#define ALICE_CS_ITEMS          0x400
#define ALICE_MAX_CONFIGSTRINGS 1328
#define ALICE_ENTITYSTATE_SIZE  0x200
#define FGAME_ENTITYSTATE_SIZE  0x1E8

typedef struct fgame_gentity_s fgame_gentity_t;

/* FAKK2 trace_t (fgame/q_shared.h): Q3A trace_t + trailing `gentity_t *ent` (+4 bytes).
 * Critical because playerState_t embeds `trace_t groundTrace`! */
typedef struct
{
	qboolean        allsolid;
	qboolean        startsolid;
	float           fraction;
	vec3_t          endpos;
	cplane_t        plane;
	int             surfaceFlags;
	int             contents;
	int             entityNum;
	fgame_gentity_t *ent;
} fgame_trace_t;

typedef enum
{
	FGAME_SOLID_NOT,
	FGAME_SOLID_TRIGGER,
	FGAME_SOLID_BBOX,
	FGAME_SOLID_BSP
} fgame_solid_t;

typedef struct
{
	int  num_args;
	char *args[FGAME_TIKI_CMD_MAX_ARGS];
} fgame_tiki_singlecmd_t;

typedef struct
{
	int                    num_cmds;
	fgame_tiki_singlecmd_t cmds[FGAME_TIKI_CMD_MAX_CMDS];
} fgame_tiki_cmd_t;

/* Alice tiki_singlecmd_t (0x38 = 56 bytes: num_args + 13 char* pointers) */
typedef struct
{
	int  num_args;
	char *args[ALICE_TIKI_CMD_MAX_ARGS];
} alice_tiki_singlecmd_t;

typedef struct
{
	int                    num_cmds;
	alice_tiki_singlecmd_t cmds[FGAME_TIKI_CMD_MAX_CMDS];
} alice_tiki_cmd_t;

typedef struct
{
	vec3_t         start;
	vec3_t         end;
	vec3_t         color;
	float          alpha;
	float          width;
	unsigned short factor;
	unsigned short pattern;
} fgame_debugline_t;

typedef struct fgame_playerState_s
{
	int      commandTime;
	int      pm_type;
	int      bobCycle;
	int      pm_flags;
	int      pm_time;
	int      pm_runtime;

	vec3_t   origin;
	vec3_t   velocity;
	int      gravity;
	int      speed;
	int      delta_angles[3];

	int      groundEntityNum;
	qboolean walking;
	qboolean groundPlane;
	int           feetfalling;
	vec3_t        falldir;
	fgame_trace_t groundTrace;

	int           clientNum;

	vec3_t   viewangles;
	int      viewheight;

	int      stats[FGAME_MAX_STATS];
	int      activeItems[FGAME_MAX_ACTIVE_ITEMS];
	int      inventory_name_index[FGAME_MAX_INVENTORY];
	int      ammo_name_index[FGAME_MAX_AMMO];
	int      ammo_amount[FGAME_MAX_AMMOCOUNT];
	int      max_ammo_amount[FGAME_MAX_AMMOCOUNT];

	int      current_music_mood;
	int      fallback_music_mood;
	float    music_volume;
	float    music_volume_fade_time;

	int      reverb_type;
	float    reverb_level;

	float    blend[4];
	float    fov;

	vec3_t   camera_origin;
	vec3_t   camera_angles;
	float    camera_time;

	vec3_t   camera_offset;
	vec3_t   damage_angles;
	int      camera_flags;

	int      ping;
} fgame_playerState_t;

typedef struct fgame_entityState_s
{
	int          number;
	int          eType;
	int          eFlags;

	trajectory_t pos;
	trajectory_t apos;

	vec3_t       netorigin;
	vec3_t       origin;
	vec3_t       origin2;

	vec3_t       netangles;
	vec3_t       angles;

	int          constantLight;
	int          loopSound;
	float        loopSoundVolume;
	float        loopSoundMinDist;

	int          parent;
	int          tag_num;
	qboolean     attach_use_angles;
	vec3_t       attach_offset;

	int          modelindex;
	int          skinNum;
	int          anim;
	int          frame;
	int          crossblend_time;

	int          torso_anim;
	int          torso_frame;
	int          torso_crossblend_time;

	int          bone_tag[FGAME_NUM_BONE_CTRLS];
	vec3_t       bone_angles[FGAME_NUM_BONE_CTRLS];
	vec4_t       bone_quat[FGAME_NUM_BONE_CTRLS];

	byte         surfaces[FGAME_MAX_MODEL_SURFS];

	int          clientNum;

	int          groundEntityNum;
	int          solid;

	float        scale;
	float        alpha;

	int          renderfx;

	int          bindparent;
	float        quat[4];
	float        mat[3][3];
} fgame_entityState_t;

/* Alice bone controller entry (0x24 = 36 bytes, 5 per entityState_t / Tag_Orientation) */
typedef struct
{
	int    tag;
	vec3_t angles;
	vec4_t quat;
	float  scale;
} alice_bone_controller_t;

/* Alice entityState_t (0x200 bytes): uses alice_bone_controller_t[5] (180 B) */
typedef struct alice_entityState_s
{
	int          number;
	int          eType;
	int          eFlags;

	trajectory_t pos;
	trajectory_t apos;

	vec3_t       netorigin;
	vec3_t       origin;
	vec3_t       origin2;

	vec3_t       netangles;
	vec3_t       angles;

	int          constantLight;
	int          loopSound;
	float        loopSoundVolume;
	float        loopSoundMinDist;

	int          parent;
	int          tag_num;
	qboolean     attach_use_angles;
	vec3_t       attach_offset;

	int          modelindex;
	int          skinNum;
	int          anim;
	int          frame;
	int          crossblend_time;

	int          torso_anim;
	int          torso_frame;
	int          torso_crossblend_time;

	alice_bone_controller_t bone_controllers[FGAME_NUM_BONE_CTRLS];

	byte         surfaces[FGAME_MAX_MODEL_SURFS];

	int          clientNum;

	int          groundEntityNum;
	int          solid;

	float        scale;
	float        alpha;

	int          renderfx;
	int          renderfx2;

	int          bindparent;
	float        quat[4];
	float        mat[3][3];
} alice_entityState_t;

/* Common gentity_t fields immediately following entityState_t (+0x1E8 in FAKK2, +0x200 in Alice). */
typedef struct
{
	fgame_playerState_t *client;
	qboolean            inuse;
	qboolean            linked;
	int                 linkcount;

	int                 svFlags;

	qboolean            bmodel;
	vec3_t              mins, maxs;
	int                 contents;

	vec3_t              absmin, absmax;

	float               radius;
	vec3_t              centroid;
	int                 areanum;

	vec3_t              currentOrigin;
	vec3_t              currentAngles;

	int                 ownerNum;
	fgame_solid_t       solid;
} fgame_gentity_tail_t;

struct fgame_gentity_s
{
	fgame_entityState_t s;
	fgame_playerState_t *client;
	qboolean            inuse;
	qboolean            linked;
	int                 linkcount;

	int                 svFlags;

	qboolean            bmodel;
	vec3_t              mins, maxs;
	int                 contents;

	vec3_t              absmin, absmax;

	float               radius;
	vec3_t              centroid;
	int                 areanum;

	vec3_t              currentOrigin;
	vec3_t              currentAngles;

	int                 ownerNum;
	fgame_solid_t       solid;
};

typedef struct
{
	void (*Printf)( const char *fmt, ... );
	void (*DPrintf)( const char *fmt, ... );
	void (*DebugPrintf)( const char *fmt, ... );

	void (*Error)( int errorLevel, const char *fmt, ... );

	int (*Milliseconds)( void );

	void *(*Malloc)( int size );
	void (*Free)( void *block );

	cvar_t *(*cvar)( const char *var_name, const char *value, int flags );
	void (*cvar_set)( const char *var_name, const char *value );

	int (*argc)( void );
	char *(*argv)( int n );
	const char *(*args)( void );
	void (*AddCommand)( const char *cmd );

	int (*FS_ReadFile)( const char *name, void **buf, qboolean quiet );
	void (*FS_FreeFile)( void *buf );
	void (*FS_WriteFile)( const char *qpath, const void *buffer, int size );
	fileHandle_t (*FS_FOpenFileWrite)( const char *qpath );
	fileHandle_t (*FS_FOpenFileAppend)( const char *filename );

	char *(*FS_PrepFileWrite)( const char *filename );
	int (*FS_Write)( const void *buffer, int len, fileHandle_t f );
	int (*FS_Read)( void *buffer, int len, fileHandle_t f );
	void (*FS_FCloseFile)( fileHandle_t f );
	int (*FS_FTell)( fileHandle_t f );
	int (*FS_FSeek)( fileHandle_t f, long offset, int origin );
	void (*FS_Flush)( fileHandle_t f );

	const char *(*GetArchiveFileName)( const char *filename, const char *extension );
	void (*SendConsoleCommand)( const char *text );
	void (*DebugGraph)( float value, int color );

	void (*SendServerCommand)( int clientnum, const char *fmt, ... );

	void (*setConfigstring)( int index, const char *val );
	char *(*getConfigstring)( int index );

	void (*setUserinfo)( int index, const char *val );
	void (*getUserinfo)( int index, char *buffer, int bufferSize );

	void (*SetBrushModel)( fgame_gentity_t *ent, const char *name );

	void (*trace)( fgame_trace_t *result, const vec3_t start, const vec3_t mins, const vec3_t maxs,
	               const vec3_t end, int passEntityNum, int contentmask, qboolean cylinder );
	int (*pointcontents)( const vec3_t point, int passEntityNum );
	int (*pointbrushnum)( const vec3_t point, int passEntityNum );
	qboolean (*inPVS)( vec3_t p1, vec3_t p2 );
	qboolean (*inPVSIgnorePortals)( vec3_t p1, vec3_t p2 );
	void (*AdjustAreaPortalState)( fgame_gentity_t *ent, qboolean open );
	qboolean (*AreasConnected)( int area1, int area2 );

	void (*linkentity)( fgame_gentity_t *ent );
	void (*unlinkentity)( fgame_gentity_t *ent );

	int (*AreaEntities)( vec3_t mins, vec3_t maxs, int *list, int maxcount );
	void (*ClipToEntity)( fgame_trace_t *trace, const vec3_t start, const vec3_t mins, const vec3_t maxs,
	                      const vec3_t end, int entityNum, int contentmask );

	int (*imageindex)( const char *name );
	int (*itemindex)( const char *name );
	int (*soundindex)( const char *name );
	int (*modelindex)( const char *name );

	void (*SetLightStyle)( int i, const char *data );

	const char *(*GameDir)( void );

	qboolean (*IsModel)( int index );
	void (*setmodel)( fgame_gentity_t *ent, const char *name );

	int (*NumAnims)( int modelindex );
	int (*NumSkins)( int modelindex );
	int (*NumSurfaces)( int modelindex );
	int (*NumTags)( int modelindex );
	qboolean (*InitCommands)( int modelindex, fgame_tiki_cmd_t *tiki_cmd );
	void (*CalculateBounds)( int modelindex, float scale, vec3_t mins, vec3_t maxs );

	const char *(*Anim_NameForNum)( int modelindex, int animnum );
	int (*Anim_NumForName)( int modelindex, const char *name );
	int (*Anim_Random)( int modelindex, const char *name );
	int (*Anim_NumFrames)( int modelindex, int animnum );
	float (*Anim_Time)( int modelindex, int animnum );
	void (*Anim_Delta)( int modelindex, int animnum, vec3_t delta );
	void (*Anim_AbsoluteDelta)( int modelindex, int animnum, vec3_t delta );
	int (*Anim_Flags)( int modelindex, int animnum );
	qboolean (*Anim_HasCommands)( int modelindex, int animnum );

	qboolean (*Frame_Commands)( int modelindex, int animnum, int framenum, fgame_tiki_cmd_t *tiki_cmd );
	void (*Frame_Delta)( int modelindex, int animnum, int framenum, vec3_t delta );
	float (*Frame_Time)( int modelindex, int animnum, int framenum );
	void (*Frame_Bounds)( int modelindex, int animnum, int framenum, float scale, vec3_t mins, vec3_t maxs );

	int (*Surface_NameToNum)( int modelindex, const char *name );
	const char *(*Surface_NumToName)( int modelindex, int num );
	int (*Surface_Flags)( int modelindex, int num );
	int (*Surface_NumSkins)( int modelindex, int num );

	int (*Tag_NumForName)( int modelindex, const char *name );
	const char *(*Tag_NameForNum)( int modelindex, int num );
	orientation_t (*Tag_Orientation)( int modelindex, int anim, int frame, int num, float scale,
	                                  int *bone_tag, vec4_t *bone_quat );
	orientation_t (*Tag_OrientationEx)( int modelindex, int anim, int frame, int num, float scale,
	                                    int *bone_tag, vec4_t *bone_quat, int crossblend_anim,
	                                    int crossblend_frame, float crossblend_lerp, qboolean uselegs,
	                                    qboolean usetorso, int torso_anim, int torso_frame,
	                                    int torso_crossblend_anim, int torso_crossblend_frame,
	                                    float torso_crossblend_lerp );

	qboolean (*Alias_Add)( int modelindex, const char *alias, const char *name, const char *parameters );
	const char *(*Alias_FindRandom)( int modelindex, const char *alias );
	void (*Alias_Dump)( int modelindex );
	void (*Alias_Clear)( int modelindex );
	const char *(*Alias_FindDialog)( int modelindex, const char *alias, int random, int entity_number );
	void *(*Alias_GetList)( int modelindex );
	void (*Alias_UpdateDialog)( int model_index, const char *alias, int number_of_times_played,
	                            byte been_played_this_loop, int last_time_played );
	void (*Alias_AddActorDialog)( int model_index, const char *alias, int actor_number,
	                              int number_of_times_played, byte been_played_this_loop,
	                              int last_time_played );

	const char *(*NameForNum)( int modelindex );

	qboolean (*GlobalAlias_Add)( const char *alias, const char *name, const char *parameters );
	const char *(*GlobalAlias_FindRandom)( const char *alias );
	void (*GlobalAlias_Dump)( void );
	void (*GlobalAlias_Clear)( void );

	void (*centerprintf)( fgame_gentity_t *ent, const char *fmt, ... );
	void (*locationprintf)( fgame_gentity_t *ent, int x, int y, const char *fmt, ... );

	void (*Sound)( vec3_t *org, int entnum, int channel, const char *sound_name, float volume, float attenuation );
	void (*StopSound)( int entnum, int channel );
	float (*SoundLength)( const char *path );
	byte *(*SoundAmplitudes)( const char *name, int *number_of_amplitudes );

	unsigned short (*CalcCRC)( const unsigned char *start, int count );

	fgame_debugline_t **DebugLines;
	int               *numDebugLines;

	void (*LocateGameData)( fgame_gentity_t *gEnts, int numGEntities, int sizeofGEntity_t,
	                        fgame_playerState_t *clients, int sizeofGameClient );

	void (*SetFarPlane)( int farplane );
	void (*SetSkyPortal)( qboolean skyportal );
} fgame_import_t;

/* Alice game_import_t (0x1C0 bytes = 112 dwords, verified from Alice's SV_InitGameProgs):
 * Slots 0..99 (+0x000..+0x18C) match fgame_import_t identically;
 * Slot 100 (+0x190) is reserved/NULL;
 * Slots 101..105 (+0x194..+0x1A4) are DebugLines..SetSkyPortal;
 * Slots 106..111 (+0x1A8..+0x1BC) are 6 Alice-specific callbacks. */
typedef struct
{
	void               *common[100]; /* +0x000..+0x18C: copied from fgame_import_t */
	void               *reserved_190;
	fgame_debugline_t **DebugLines;
	int                *numDebugLines;
	void (*LocateGameData)( fgame_gentity_t *gEnts, int numGEntities, int sizeofGEntity_t,
	                        fgame_playerState_t *clients, int sizeofGameClient );
	void (*SetFarPlane)( int farplane );
	void (*SetSkyPortal)( qboolean skyportal );
	/* 106: formats the text and, unless dedicated, hands it to the UI widget
	 * of that name (UI_WidgetPrint): the game sends its subtitles to
	 * "aliceDialog" (ref: 351b6b07) */
	void (*WidgetPrintf)( const char *widget, const char *fmt, ... );
	void *(*GetSharedData)( void );
	void (*SetAllowSave)( int allow );
	void (*SetUIStatus)( int status );
	void (*UpdateLoadingScreen)( void );
	void (*Cbuf_ExecuteText)( int exec_when, const char *text );
} alice_game_import_t;

typedef struct
{
	int apiversion;

	void (*Init)( int startTime, int randomSeed );
	void (*Shutdown)( void );
	void (*Cleanup)( void );

	void (*SpawnEntities)( const char *mapname, const char *entstring, int levelTime );

	char *(*ClientConnect)( int clientNum, qboolean firstTime );

	void (*ClientBegin)( fgame_gentity_t *ent, fgame_usercmd_t *cmd );
	void (*ClientUserinfoChanged)( fgame_gentity_t *ent, const char *userinfo );
	void (*ClientDisconnect)( fgame_gentity_t *ent );
	void (*ClientCommand)( fgame_gentity_t *ent );
	void (*ClientThink)( fgame_gentity_t *ent, fgame_usercmd_t *cmd );

	void (*BotBegin)( fgame_gentity_t *ent );
	void (*BotThink)( fgame_gentity_t *ent, int msec );

	void (*PrepFrame)( void );
	void (*RunFrame)( int levelTime, int frameTime );

	qboolean (*ConsoleCommand)( void );

	void (*WritePersistant)( const char *filename );
	qboolean (*ReadPersistant)( const char *filename );

	void (*WriteLevel)( const char *filename, qboolean autosave );
	qboolean (*ReadLevel)( const char *filename );
	qboolean (*LevelArchiveValid)( const char *filename );

	fgame_gentity_t *gentities;
	int             gentitySize;
	int             num_entities;
	int             max_entities;

	const char      *error_message;
} fgame_export_t;

typedef fgame_export_t *(__cdecl *GetGameApi_t)( fgame_import_t *import );

#endif /* __SV_FGAME_PUBLIC_H__ */
