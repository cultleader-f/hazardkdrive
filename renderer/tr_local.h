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
along with Quake III Arena source code; if not, write to the Free Software
Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA  02110-1301  USA
===========================================================================
*/

#ifndef TR_LOCAL_H
#define TR_LOCAL_H

#include <stddef.h>
#include <stdint.h>

#include "../qcommon/q_shared.h"
#include "../qcommon/qfiles.h"
#include "tr_public.h"
#include "qgl.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Forward declarations ----------------------------------------------- */

typedef struct dlight_s dlight_t;
typedef struct trRefEntity_s trRefEntity_t;
typedef struct srfPoly_s srfPoly_t;
typedef struct refSprite_s refSprite_t;
typedef struct drawSurf_s drawSurf_t;
typedef struct image_s image_t;
typedef struct shaderStage_s shaderStage_t;
typedef struct shader_s shader_t;
typedef struct skinSurface_s skinSurface_t;
typedef struct skin_s skin_t;
typedef struct sphereLight_s sphereLight_t;
typedef struct mnode_s mnode_t;
typedef struct msurface_s msurface_t;
typedef struct bmodel_s bmodel_t;
typedef struct fog_s fog_t;
typedef struct world_s world_t;
typedef struct sprite_s sprite_t;
typedef struct model_s model_t;

/* ---- Limits & constants ------------------------------------------------- */

enum {
	ENTITY_MAX_DLIGHTS         = 8,
	MAX_DRAWSURFS              = 0x10000,
	MAX_RENDER_COMMANDS        = 0x40000,
	MAX_SPRITES                = 1024,
	MAX_POLYVERTS              = 3072,
	MAX_POLYS                  = 768,
	MAX_IMAGE_ANIMATIONS       = 64,
	SHADER_MAX_UNFOGGED_STAGES = 8,
	MAX_MOD_KNOWN              = 700,
	MAX_DRAWIMAGES             = 1536,
	FUNCTABLE_SIZE             = 1024,
	FUNCTABLE_MASK             = FUNCTABLE_SIZE - 1,
	TESS_MAX_INDICES           = 180000,
	TESS_MAX_VERTICES          = 30000
};

enum {
	DLIGHT_LENSFLARE     = 1 << 0,
	DLIGHT_VIEWLENSFLARE = 1 << 1,
	DLIGHT_ADDITIVE      = 1 << 2,
	DLIGHT_NO_WORLD      = 1 << 3
};

enum {
	CT_FRONT_SIDED = 0,
	CT_BACK_SIDED  = 1,
	CT_TWO_SIDED   = 2
};

enum {
	SF_FACE      = 2,
	SF_GRID      = 3,
	SF_TRIANGLES = 4,
	SF_POLY      = 5,
	SF_SPRITE    = 14
};

enum {
	MOD_BAD    = 0,
	MOD_BRUSH  = 1,
	MOD_MESH   = 2,
	MOD_ANIM   = 3,
	MOD_TIKI   = 5,
	MOD_SPRITE = 6
};

/* ---- View, scene, and backend state ------------------------------------- */

typedef struct frustumPlane_s {
	float   normal[3];
	float   distance;
	uint8_t metadata[4];
} frustumPlane_t;

typedef struct orientationr_s {
	float origin[3];
	float axis[3][3];
	float viewOrigin[3];
	float modelMatrix[16];
} orientationr_t;

typedef struct viewParmsPrefix_s {
	float          origin[3];
	float          axis[3][3];
	float          orViewOrigin[3];
	float          orModelMatrix[16];
	float          worldOrigin[3];
	float          worldAxis[3][3];
	float          worldViewOrigin[3];
	float          worldModelMatrix[16];
	float          pvsOrigin[3];
	int32_t        isPortal;
	int32_t        isMirror;
	int32_t        frameSceneNum;
	int32_t        frameCount;
	frustumPlane_t portalPlane;
	int32_t        viewportX, viewportY;
	int32_t        viewportWidth, viewportHeight;
	float          fovX, fovY;
	float          projectionMatrix[16];
	frustumPlane_t frustum[5];
	float          visBounds[2][3];
	float          zFar;
	float          fogLen;
	float          fogOolen;
	uint8_t        unknown_208[0x1c];
	uint32_t       fogColorInt;
	float          fogTcScale;
	float          fogColor[3];
	uint8_t        unknown_238[0x2c];
	int32_t        fogEnabled;
	int32_t        extraFrustumPlanes;
} viewParmsPrefix_t;

typedef struct viewParms_s {
	viewParmsPrefix_t known;
	float             farplane_distance;
	float             farplane_color[3];
	int32_t           farplane_cull;
} viewParms_t;

typedef struct trRefdef_s {
	int32_t        x, y, width, height;
	float          fov_x, fov_y;
	float          vieworg[3];
	float          viewaxis[3][3];
	int32_t        time;
	int32_t        rdflags;
	uint8_t        areamask[32];
	int32_t        areamaskModified;
	float          floatTime;
	char           text[8][32];
	int32_t        num_entities;
	trRefEntity_t *entities;
	int32_t        num_sprites;
	refSprite_t   *sprites;
	int32_t        num_dlights;
	dlight_t      *dlights;
	int32_t        numPolys;
	srfPoly_t     *polys;
	int32_t        numDrawSurfs;
	drawSurf_t    *drawSurfs;
	int32_t        numSpriteSurfs;
	drawSurf_t    *spriteSurfs;
	int32_t        sky_portal;
	float          sky_alpha;
	float          sky_origin[3];
	float          sky_axis[3][3];
	int32_t        refdefTail1bc;
} trRefdef_t;

typedef struct backEndCounters_s {
	int32_t c_surfaces;
	int32_t c_shaders;
	int32_t c_vertexes;
	int32_t c_indexes;
	int32_t c_totalIndexes;
	int32_t c_characterlights;
	float   c_overDraw;
	int32_t c_dlightVertexes;
	int32_t c_dlightIndexes;
	int32_t c_flareAdds;
	int32_t c_flareTests;
	int32_t c_flareRenders;
} backEndCounters_t;

typedef struct sphereDynamicLight_s {
	float   localOrigin[3];
	int32_t lightIndex;
} sphereDynamicLight_t;

typedef struct backEndState_s {
	int32_t              smpFrame;
	trRefdef_t           refdef;
	viewParmsPrefix_t    view;
	uint8_t              unknown_0454[0x14];
	float                orOrigin[3];
	float                orAxis[3][3];
	float                orViewOrigin[3];
	float                modelViewMatrix[16];
	backEndCounters_t    pc;
	int32_t              isHyperspace;
	trRefEntity_t       *currentEntity;
	int32_t              skyRenderedThisView;
	float                spherePointColors[6][3];
	float                sphereLocalOrigin[3];
	float                sphereOrigin[3];
	float                sphereRadius;
	mnode_t             *sphereLeaves[4];
	uint8_t              unknown_0594[4];
	int32_t              sphereLightCount;
	sphereDynamicLight_t sphereDynamicLights[32];
	int32_t              numSphereDynamicLights;
	int32_t              sphereNoColorNormalize;
	void               (*sphereColorFunction)(void);
	int32_t              streamFirstVertex;
	int32_t              projection2D;
	uint8_t              color2D[4];
	uint8_t              unknown_07b4[0x2d0];
	int32_t              backEndMsec;
} backEndState_t;

typedef struct glstate_s {
	uint32_t currentTextures[2];
	int32_t  currentTmu;
	int32_t  finishCalled;
	int32_t  texEnv[2];
	int32_t  faceCulling;
	int32_t  combineState[2];
	uint32_t glStateBits;
	uint32_t forcedStateBits;
} glstate_t;

extern glstate_t glState;

struct trRefEntity_s {
	refEntity_t e;
	uint8_t     unknown_1cc[0x04];
	int32_t     needDlights;
	int32_t     lightingCalculated;
	float       lightDir[3];
	float       ambientLight[3];
	uint8_t     ambientLightInt[4];
	float       directedLight[3];
	uint8_t     unknown_200[0x08];
	float       dlightDirection[ENTITY_MAX_DLIGHTS][3];
	float       dlightColor[ENTITY_MAX_DLIGHTS][3];
	int32_t     numDlights;
};

struct dlight_s {
	float    origin[3];
	float    color[3];
	float    radius;
	uint32_t type;
	float    transformed[3];
};

struct srfPoly_s {
	int32_t     surfaceType;
	int32_t     hShader;
	int32_t     fogIndex;
	int32_t     numVerts;
	polyVert_t *verts;
	uint32_t    flags;
};

struct refSprite_s {
	int32_t surftype;
	int32_t hModel;
	int32_t shaderNum;
	float   origin[3];
	float   scale;
	float   axis[3][3];
	uint8_t shaderRGBA[4];
	uint8_t byte44;
	uint8_t unknown_45[0x03];
	int32_t renderfx;
	float   shaderTime;
	int32_t fogNum;
};

struct drawSurf_s {
	uint32_t sort;
	void    *surface;
};

typedef struct backEndData_s {
	drawSurf_t    drawSurfs[MAX_DRAWSURFS];
	drawSurf_t    spriteSurfs[MAX_DRAWSURFS];
	dlight_t      dlights[MAX_DLIGHTS];
	trRefEntity_t entities[MAX_ENTITIES];
	srfPoly_t     polys[MAX_POLYS];
	polyVert_t    polyVerts[MAX_POLYVERTS];
	refSprite_t   sprites[MAX_SPRITES];
	uint8_t       commandBytes[MAX_RENDER_COMMANDS];
	int32_t       commandsUsed;
} backEndData_t;

/* ---- Images & shaders --------------------------------------------------- */

struct image_s {
	char            imgName[64];
	int32_t         width;
	int32_t         height;
	int32_t         uploadWidth;
	int32_t         uploadHeight;
	uint32_t        texnum;
	int32_t         frameUsed;
	int32_t         internalFormat;
	int32_t         TMU;
	int32_t         mipmap;
	int32_t         dynamicLightmap;
	int32_t         allowPicmip;
	int32_t         force32bit;
	int32_t         wrapClampMode;
	int32_t         registrationSequence;
	int32_t         unknown_78;
	struct image_s *next;
};

typedef struct shaderStagePrefix_s {
	int32_t  active;
	uint8_t  unknown_004[0x04];
	image_t *bundle0Image;
	uint8_t  unknown_00c[0x28c];
	int32_t  rgbGen;
	uint8_t  unknown_29c[0x14];
	int32_t  alphaGen;
} shaderStagePrefix_t;

typedef struct waveForm_s {
	int32_t func;
	float   base, amplitude, phase, frequency;
} waveForm_t;

typedef struct texModInfo_s {
	int32_t    type;
	waveForm_t wave;
	float      matrix[2][2];
	float      translate[2];
	float      scale[2];
	float      parallax[2];
	float      scroll[2];
	float      rotateSpeed;
} texModInfo_t;

typedef struct textureBundle_s {
	image_t      *image[MAX_IMAGE_ANIMATIONS];
	int32_t       numImageAnimations;
	float         imageAnimationSpeed;
	int32_t       tcGen;
	float         tcGenVectors[2][3];
	int32_t       numTexMods;
	texModInfo_t *texMods;
	int32_t       isLightmap;
	int32_t       vertexLightmap;
	int32_t       entityFrameAnimation;
	int32_t       animationFlags;
} textureBundle_t;

struct shaderStage_s {
	int32_t         active;
	int32_t         fogAlphaVariant;
	textureBundle_t bundle[2];
	int32_t         multitextureEnv;
	waveForm_t      rgbWave;
	int32_t         rgbGen;
	waveForm_t      alphaWave;
	int32_t         alphaGen;
	uint32_t        stateBits;
	int32_t         adjustColorsForFog;
	int32_t         isFogPass;
	int32_t         isDetail;
	int32_t         noMipMaps;
	int32_t         noPicMip;
	int32_t         force32bit;
	float           alphaMin;
	float           alphaMax;
	float           specOrigin[3];
	uint8_t         constantColor[4];
	int32_t         unknown_2e8;
};

struct shader_s {
	char           name[64];
	int32_t        lightmapIndex;
	int32_t        index;
	int32_t        sortedIndex;
	float          sort;
	int32_t        defaultShader;
	uint8_t        unknown_054[0x04];
	int32_t        surfaceFlags;
	int32_t        contentFlags;
	int32_t        entityMergable;
	int32_t        isSky;
	float          cloudHeight;
	image_t       *outerbox[6];
	uint8_t        unknown_084[0x18];
	int32_t        spriteType;
	float          spriteScale;
	int32_t        isPortalSky;
	float          subdivisions;
	float          fDistRange;
	float          fDistNear;
	int32_t        cullType;
	int32_t        polygonOffset;
	int32_t        needsNormal;
	uint8_t        unknown_0c0[0x0c];
	float          fogParms[9];
	uint8_t        unknown_0f0[0xa0];
	int32_t        numUnfoggedPasses;
	shaderStage_t *unfoggedStages[SHADER_MAX_UNFOGGED_STAGES];
	int32_t        numFoggedPasses;
	shaderStage_t *foggedStages[SHADER_MAX_UNFOGGED_STAGES];
	int32_t        numGlobalFogPasses;
	shaderStage_t *globalFogStages[SHADER_MAX_UNFOGGED_STAGES];
	int32_t        needsSphereLighting;
	int32_t        useGLFog;
	int32_t        fogDensityFlags;
	int32_t        flags;
	void         (*optimalStageIteratorFunc)(void);
};

struct skinSurface_s {
	char      name[64];
	shader_t *shader;
};

struct skin_s {
	char           name[64];
	int32_t        numSurfaces;
	skinSurface_t *surfaces[1];
};

/* ---- Sphere lighting ---------------------------------------------------- */

typedef struct sphereFrame_s {
	float   bounds[2][3];
	float   skeletalRadius;
	uint8_t unknown_01c[0x20];
	float   tanRadius;
} sphereFrame_t;

struct sphereLight_s {
	float    origin[3];
	float    color[3];
	float    intensity;
	mnode_t *leaf;
	int32_t  needsTrace;
	int32_t  spotLight;
	float    spotRadiusByDistance;
	float    spotDirection[3];
	float    maxIntensity;
	int32_t  referenceCount;
};

typedef struct sphereSun_s {
	float   color[3];
	float   direction[3];
	uint8_t exists;
	uint8_t unknown_019[3];
} sphereSun_t;

/* ---- Lens flares -------------------------------------------------------- */

typedef struct flareItem_s {
	float     size;
	float     position;
	shader_t *shader;
	float     alphaScale;
} flareItem_t;

typedef struct lensFlare_s {
	void       *vtable;
	float       dotMin;
	float       fullScale;
	int32_t     numFlares;
	flareItem_t flares[20];
	shader_t   *fullscreenShader;
	int32_t     fullFade;
	int32_t     blendActive;
	float       tracePosition[3];
	float       position[3];
	float       color[3];
	float       alpha;
	float       screen[2];
	float       dot;
	int32_t     lastTime;
	float       lastBrightness;
	uint8_t     inPortalSky;
	uint8_t     unknown_199[3];
	int32_t     initialized;
} lensFlare_t;

typedef struct dlightLensFlare_s {
	lensFlare_t base;
	shader_t   *coronaShader;
} dlightLensFlare_t;

/* ---- Tessellation buffer (shaderCommands_t) ----------------------------- */

typedef struct shaderCommands_s {
	int32_t         indices[TESS_MAX_INDICES];
	float           positions[TESS_MAX_VERTICES][4];
	float           normals[TESS_MAX_VERTICES][4];
	float           texcoords[TESS_MAX_VERTICES][4];
	uint8_t         vertexColors[TESS_MAX_VERTICES][4];
	uint32_t        vertexDlightBits[TESS_MAX_VERTICES];
	uint8_t         svarsColors[TESS_MAX_VERTICES][4];
	float           svarsTexcoords[2][TESS_MAX_VERTICES][2];
	uint8_t         constantColor255[TESS_MAX_VERTICES][4];
	float           fogDensity[TESS_MAX_VERTICES];
	shader_t       *shader;
	int32_t         fogNum;
	uint32_t        dlightBits;
	int32_t         noDlightProjection;
	int32_t         numIndices;
	int32_t         numVertices;
	int32_t         numPasses;
	void          (*currentStageIteratorFunc)(void);
	shaderStage_t **xstages;
	uint8_t         spriteByte;
	uint8_t         unknown_317065[0x03];
	int32_t         noGlobalFog;
	int32_t         hasVertexColors;
} shaderCommands_t;

/* ---- BSP world, surfaces, models, and trGlobals_t ----------------------- */

struct mnode_s {
	int32_t         contents;
	int32_t         visframe;
	float           mins[3];
	float           maxs[3];
	struct mnode_s *parent;
	cplane_t       *plane;
	struct mnode_s *children[2];
	int32_t         cluster;
	int32_t         area;
	sphereLight_t **sphereLights;
	int32_t         numSphereLights;
	msurface_t    **markSurfaces;
	int32_t         numMarkSurfaces;
};

struct msurface_s {
	int32_t   viewCount;
	shader_t *shader;
	int32_t   fogIndex;
	void     *data;
};

typedef struct srfSurfaceFace_s {
	int32_t  surfaceType;
	cplane_t plane;
	uint32_t dlightBits[2];
	int32_t  numPoints;
	int32_t  numIndices;
	int32_t  ofsIndices;
	float    points[1][8];
} srfSurfaceFace_t;

typedef struct srfTriangles_s {
	int32_t     surfaceType;
	uint32_t    dlightBits[2];
	float       bounds[2][3];
	float       localOrigin[3];
	float       radius;
	int32_t     numIndexes;
	int        *indexes;
	int32_t     numVerts;
	drawVert_t *verts;
} srfTriangles_t;

typedef struct srfGridMesh_s {
	int32_t    surfaceType;
	uint32_t   dlightBits[2];
	float      meshBounds[2][3];
	float      localOrigin[3];
	float      meshRadius;
	float      lodOrigin[3];
	float      lodRadius;
	int32_t    lodFixed;
	int32_t    width;
	int32_t    height;
	float     *widthLodError;
	float     *heightLodError;
	drawVert_t verts[1];
} srfGridMesh_t;

struct bmodel_s {
	float       bounds[2][3];
	msurface_t *firstSurface;
	int32_t     numSurfaces;
};

typedef struct fogParms_s {
	float   color[3];
	float   depthForOpaque;
	uint8_t unknown_10[0x14];
} fogParms_t;

struct fog_s {
	int32_t    originalBrushNumber;
	float      bounds[2][3];
	uint32_t   colorInt;
	float      tcScale;
	fogParms_t parms;
	float      surface[4];
	int32_t    hasSurface;
};

struct world_s {
	char        name[64];
	char        baseName[64];
	int32_t     dataSize;
	int32_t     numShaders;
	dshader_t  *shaders;
	bmodel_t   *bmodels;
	int32_t     numplanes;
	cplane_t   *planes;
	int32_t     numnodes;
	int32_t     numDecisionNodes;
	mnode_t    *nodes;
	int32_t     numsurfaces;
	msurface_t *surfaces;
	int32_t     nummarksurfaces;
	msurface_t **marksurfaces;
	int32_t     numfogs;
	fog_t      *fogs;
	float       lightGridOrigin[3];
	float       lightGridSize[3];
	float       lightGridInverseSize[3];
	int32_t     lightGridBounds[3];
	byte       *lightGridData;
	int32_t     numClusters;
	int32_t     clusterBytes;
	const byte *vis;
	byte       *novis;
	uint8_t     unknown_100[0x04];
};

struct sprite_s {
	float     width;
	float     height;
	float     origin_x;
	float     origin_y;
	float     scale;
	shader_t *shader;
};

struct model_s {
	char         name[64];
	int32_t      type;
	int32_t      index;
	int32_t      dataSize;
	bmodel_t    *bmodel;
	md3Header_t *md3[MD3_MAX_LODS];
	void        *animData;
	int32_t      tikiHandle;
	sprite_t    *sprite;
	int32_t      numLods;
	int32_t      registrationSequence;
};

typedef struct frontEndCounters_s {
	int32_t c_sphere_cull_patch_in;
	int32_t c_sphere_cull_patch_clip;
	int32_t c_sphere_cull_patch_out;
	int32_t c_box_cull_patch_in;
	int32_t c_box_cull_patch_clip;
	int32_t c_box_cull_patch_out;
	int32_t c_sphere_cull_md3_in, c_sphere_cull_md3_clip, c_sphere_cull_md3_out;
	int32_t c_box_cull_md3_in, c_box_cull_md3_clip, c_box_cull_md3_out;
	int32_t c_leafs;
	int32_t c_dlightSurfaces;
	int32_t c_dlightSurfacesCulled;
	int32_t c_dlightMaps;
	int32_t c_dlightTexels;
} frontEndCounters_t;

typedef struct trGlobals_s {
	int32_t            registered;
	int32_t            visCount;
	int32_t            frameCount;
	int32_t            sceneCount;
	int32_t            viewCount;
	int32_t            smpFrame;
	int32_t            frameSceneNum;
	int32_t            worldMapLoaded;
	world_t           *world;
	const byte        *externalVisData;
	image_t           *defaultImage;
	image_t           *scratchImage;
	image_t           *fogImage;
	image_t           *dlightImage;
	uint8_t            unknown_038[0x04];
	image_t           *whiteImage;
	image_t           *identityLightImage;
	shader_t          *defaultShader;
	shader_t          *shadowShader;
	shader_t          *projectionShadowShader;
	shader_t          *flareShader;
	shader_t          *sunShader;
	int32_t            numLightmaps;
	image_t           *lightmaps[256];
	trRefEntity_t     *currentEntity;
	trRefEntity_t      worldEntity;
	int32_t            currentEntityNum;
	int32_t            currentSpriteNum;
	int32_t            shiftedEntityNum;
	model_t           *currentModel;
	viewParms_t        view;
	float              identityLight;
	int32_t            identityLightByte;
	int32_t            overbrightBits;
	int32_t            lightScaleImages;
	float              orientation[12];
	float              viewOrigin[3];
	float              orModelMatrix[16];
	mnode_t           *skyBoundsNode;
	int32_t            renderingSkyPortal;
	void              *skySurfaces[32];
	int32_t            numSkySurfaces;
	uint8_t            unknown_ad4[0x0c];
	float              skyBoundsMin[3];
	float              skyBoundsMax[3];
	int32_t            skyRendered;
	int32_t            portalRendered;
	trRefdef_t         refdef;
	int32_t            viewCluster;
	float              sunLight[3];
	float              sunDirection[3];
	frontEndCounters_t pc;
	int32_t            frontEndMsec;
	model_t            models[MAX_MOD_KNOWN];
	int32_t            numModels;
	int32_t            numImages;
	uint8_t            images[MAX_DRAWIMAGES][0x80];
	int32_t            numShaders;
	shader_t          *shaders[1024];
	shader_t          *sortedShaders[1024];
	int32_t            numSkins;
	skin_t            *skins[1024];
	float              sinTable[FUNCTABLE_SIZE];
	float              squareTable[FUNCTABLE_SIZE];
	float              triangleTable[FUNCTABLE_SIZE];
	float              sawToothTable[FUNCTABLE_SIZE];
	float              inverseSawToothTable[FUNCTABLE_SIZE];
	float              fogTable[256];
	sphereLight_t      sphereStaticLights[1532];
	int32_t            numSphereStaticLights;
	int32_t            initMsec;
	uint8_t            unknown_642a0[0x04];
} trGlobals_t;

extern trGlobals_t tr;
extern backEndState_t backEnd;
extern shaderCommands_t tess;

/* ---- Shared renderer enums ---------------------------------------------- */

enum {
	RC_END_OF_LIST = 0,
	RC_DRAW_SURFS = 1,
	RC_SPRITE_SURFS = 2,
	RC_DRAW_BUFFER = 3,
	RC_SWAP_BUFFERS = 4
};

enum {
	LIGHTMAP_BY_VERTEX = -3,
	LIGHTMAP_WHITEIMAGE = -2,
	LIGHTMAP_NONE = -1
};

enum {
	CULL_IN = 0,
	CULL_CLIP = 1,
	CULL_OUT = 2
};

enum {
	GLS_SRCBLEND_ONE = 0x2,
	GLS_SRCBLEND_DST_COLOR = 0x3,
	GLS_SRCBLEND_BITS = 0x0f,
	GLS_DSTBLEND_ZERO = 0x10,
	GLS_DSTBLEND_ONE = 0x20,
	GLS_SRCBLEND_ONE_DSTBLEND_ONE = 0x22,
	GLS_DSTBLEND_BITS = 0xf0,
	GLS_DEPTHMASK_TRUE = 0x100,
	GLS_POLYMODE_LINE = 0x200,
	GLS_DEPTHTEST_DISABLE = 0x400,
	GLS_ADD_NODEPTH = 0x422,
	GLS_BLEND_NODEPTH = 0x465,
	GLS_DEFAULT = 0x500,
	GLS_DEPTHFUNC_EQUAL = 0x800,
	GLS_DLIGHT_BLEND = 0x823,
	GLS_DLIGHT_BLEND_ADDITIVE = 0x824,
	GLS_CLAMP = 0x1000,
	GLS_COMBINE = 0x2000,
	GLS_ENV_8503 = 0x4000,
	GLS_FOG = 0x8000,
	GLS_ALPHAREF_SHIFT = 16,
	GLS_ALPHAMODE_SHIFT = 24,
	GLS_ATEST_BITS = 0x70000000,
	GLS_ATEST_GT_0 = 0x10000000,
	GLS_ATEST_LT_80 = 0x20000000,
	GLS_ATEST_GE_80 = 0x40000000
};

enum {
	CGEN_IDENTITY = 1,
	CGEN_IDENTITY_LIGHTING,
	CGEN_ENTITY,
	CGEN_ONE_MINUS_ENTITY,
	CGEN_EXACT_VERTEX,
	CGEN_VERTEX,
	CGEN_ONE_MINUS_VERTEX,
	CGEN_WAVEFORM,
	CGEN_MULTIPLY_BY_WAVEFORM,
	CGEN_SPHERE_LIGHTING,
	CGEN_FOG,
	CGEN_CONST,
	CGEN_13,
	CGEN_ALPHA_FOG_14,
	CGEN_GLOBAL_COLOR,
	CGEN_ALPHA_FOG
};

enum {
	AGEN_IDENTITY,
	AGEN_SKIP,
	AGEN_ENTITY,
	AGEN_ONE_MINUS_ENTITY,
	AGEN_VERTEX,
	AGEN_ONE_MINUS_VERTEX,
	AGEN_LIGHTING_SPECULAR,
	AGEN_WAVEFORM,
	AGEN_PORTAL,
	AGEN_DOT = 13,
	AGEN_ONE_MINUS_DOT,
	AGEN_CONST,
	AGEN_GLOBAL_ALPHA,
	AGEN_SKY_ALPHA = 19,
	AGEN_ONE_MINUS_SKY_ALPHA
};

enum {
	ACFF_NONE,
	ACFF_MODULATE_RGB,
	ACFF_MODULATE_RGBA,
	ACFF_MODULATE_ALPHA
};

enum {
	TCGEN_IDENTITY = 1,
	TCGEN_LIGHTMAP,
	TCGEN_TEXTURE,
	TCGEN_ENVIRONMENT_MAPPED,
	TCGEN_FOG,
	TCGEN_VECTOR
};

enum {
	TMOD_NONE,
	TMOD_TRANSFORM,
	TMOD_TURBULENT,
	TMOD_SCROLL,
	TMOD_SCALE,
	TMOD_STRETCH,
	TMOD_ROTATE,
	TMOD_ENTITY_TRANSLATE,
	TMOD_8,
	TMOD_OFFSET,
	TMOD_PARALLAX,
	TMOD_MACRO,
	TR_MAX_TEXMODS = 4
};

/* ---- Shared renderer globals -------------------------------------------- */

extern refimport_t ri;
extern glconfig_t glConfig;
extern volatile int renderThreadActive;
extern backEndData_t *backEndData[2];
extern int r_sequencenumber;
extern int qglTextureEnvCombineExists;
extern float gl_maxAnisotropy;
extern char gl_extensions_string[32768];

extern cvar_t *r_glDriver;
extern cvar_t *r_allowExtensions;
extern cvar_t *r_ext_compressed_textures;
extern cvar_t *r_ext_compressed_lightmaps;
extern cvar_t *r_ext_gamma_control;
extern cvar_t *r_ext_multitexture;
extern cvar_t *r_ext_compiled_vertex_array;
extern cvar_t *r_ext_texture_env_add;
extern cvar_t *r_ext_texture_env_combine;
extern cvar_t *r_colorMipLevels;
extern cvar_t *r_detailTextures;
extern cvar_t *r_colorbits;
extern cvar_t *r_stereo;
extern cvar_t *r_stencilbits;
extern cvar_t *r_depthbits;
extern cvar_t *r_overBrightBits;
extern cvar_t *r_ignorehwgamma;
extern cvar_t *r_mode;
extern cvar_t *r_fullscreen;
extern cvar_t *r_customwidth;
extern cvar_t *r_customheight;
extern cvar_t *r_customaspect;
extern cvar_t *r_vertexLight;
extern cvar_t *r_smp;
extern cvar_t *r_ignoreFastPath;
extern cvar_t *r_subdivisions;
extern cvar_t *r_displayRefresh;
extern cvar_t *r_fullbright;
extern cvar_t *r_mapOverBrightBits;
extern cvar_t *r_intensity;
extern cvar_t *r_numdebuglines;
extern cvar_t *r_singleShader;
extern cvar_t *r_lerpmodels;
extern cvar_t *r_lodCurveError;
extern cvar_t *r_lodbias;
extern cvar_t *r_flares;
extern cvar_t *r_znear;
extern cvar_t *r_ignoreGLErrors;
extern cvar_t *r_fastsky;
extern cvar_t *r_fastdlights;
extern cvar_t *r_drawSun;
extern cvar_t *r_dynamiclight;
extern cvar_t *r_dlightBacks;
extern cvar_t *r_finish;
extern cvar_t *r_swapInterval;
extern cvar_t *r_gamma;
extern cvar_t *r_facePlaneCull;
extern cvar_t *r_railWidth;
extern cvar_t *r_railCoreWidth;
extern cvar_t *r_railSegmentLength;
extern cvar_t *r_primitives;
extern cvar_t *r_ambientScale;
extern cvar_t *r_directedScale;
extern cvar_t *r_showImages;
extern cvar_t *r_showlod;
extern cvar_t *r_debugLight;
extern cvar_t *r_debugSort;
extern cvar_t *r_printShaders;
extern cvar_t *r_nocurves;
extern cvar_t *r_drawworld;
extern cvar_t *r_lightmap;
extern cvar_t *r_portalOnly;
extern cvar_t *r_flareSize;
extern cvar_t *r_flareFade;
extern cvar_t *r_showSmp;
extern cvar_t *r_skipBackEnd;
extern cvar_t *r_measureOverdraw;
extern cvar_t *r_lodscale;
extern cvar_t *r_norefresh;
extern cvar_t *r_drawentities;
extern cvar_t *r_drawsprites;
extern cvar_t *r_ignore;
extern cvar_t *r_nocull;
extern cvar_t *r_novis;
extern cvar_t *r_showcluster;
extern cvar_t *r_speeds;
extern cvar_t *r_verbose;
extern cvar_t *r_logFile;
extern cvar_t *r_debugSurface;
extern cvar_t *r_showtris;
extern cvar_t *r_showsky;
extern cvar_t *r_shownormals;
extern cvar_t *r_showskel;
extern cvar_t *r_clear;
extern cvar_t *r_offsetFactor;
extern cvar_t *r_offsetUnits;
extern cvar_t *r_drawBuffer;
extern cvar_t *r_lockpvs;
extern cvar_t *r_noportals;
extern cvar_t *r_shadows;
extern cvar_t *r_stipplelines;
extern cvar_t *r_light_lines;
extern cvar_t *r_light_sun_line;
extern cvar_t *r_light_int_scale;
extern cvar_t *r_light_emphasize;
extern cvar_t *r_light_emphasizePercent;
extern cvar_t *r_light_nolight;
extern cvar_t *r_skyportal;
extern cvar_t *r_skyportal_origin;
extern cvar_t *r_farplane;
extern cvar_t *r_farplane_color;
extern cvar_t *r_farplane_nocull;
extern cvar_t *r_farplane_nofog;
extern cvar_t *r_farplane_pulse;
extern cvar_t *r_farplane_pulseFrequency;
extern cvar_t *r_shaderlod;
extern cvar_t *r_sunflare;
extern cvar_t *r_place_sunflare;
extern cvar_t *r_sunflare_inportalsky;
extern cvar_t *r_lightcoronasize;
extern cvar_t *r_useglfog;
extern cvar_t *r_debuglines_depthmask;
extern cvar_t *r_skelsubdivision;
extern cvar_t *r_fps;
extern cvar_t *r_toggle;
extern cvar_t *r_texturebits;
extern cvar_t *r_shadowFadeParms;
extern cvar_t *r_lensflares;
extern cvar_t *r_nobind;
extern cvar_t *r_roundImagesDown;
extern cvar_t *r_picmip;
extern cvar_t *r_textureMode;
extern cvar_t *r_ext_max_anisotropy;
extern cvar_t *r_simpleMipMaps;
extern cvar_t *r_skyportal_nocull;

/* sdl_glimp.c, or win_glimp_mode.c in a build without USE_SDL */
extern cvar_t *r_allowSoftwareGL;
extern cvar_t *r_maskMinidriver;

/* ---- Shared renderer functions, by the file that defines them ----------- */

/* renderer_glue.c: math and byte order helpers */
extern int bigendian;
extern int g_eLanguage;

void __cdecl Swap_Init(void);
#ifndef LittleShort
short __cdecl LittleShort(short l);
#endif
#ifndef LittleLong
int __cdecl LittleLong(int l);
#endif
#ifdef LittleFloat
#undef LittleFloat
static inline float LittleFloat(const float *l) { return *l; }
#else
float __cdecl LittleFloat(const float *l);
#endif
void __cdecl MatrixTransformVector(const float in[3], const float mat[3][3], float out[3]);
void __cdecl TransposeMatrix(const float in[3][3], float out[3][3]);
void __cdecl SlerpQuaternion(const float from[4], const float to[4], float t, float res[4]);
void __cdecl QuatToMat(const float q[4], float m[3][3]);
void __cdecl IN_ChangeResolution(void);
void __cdecl CL_UpdateLoadingScreen(void);
void __cdecl UI_SetLoadingStage(int stage);

/* win32/win_shared.c, sdl/sdl_sys.c */
int Sys_Milliseconds(void);

/* surfaceflags.c */
void __cdecl ParseSurfaceParm(const char *name, uint32_t *surfaceFlags, uint32_t *contents);

/* tr_animation.c */
void __cdecl R_AddAnimSurfaces(trRefEntity_t *ent);
void __cdecl RB_SurfaceAnim(void *surface);

/* tr_backend.c */
void __cdecl GL_Bind(image_t *image);
void __cdecl GL_SelectTexture(int unit);
void __cdecl GL_TexEnv(int env);
void __cdecl GL_State(unsigned int stateBits);
void __cdecl GL_Cull(int cullType);
void __cdecl RB_ShowImages(int quiet);
void __cdecl RB_ExecuteRenderCommands(const void *data);
void __cdecl RB_RenderThread(void);

/* tr_bsp.c */
void __cdecl RE_LoadWorldMap(const char *name);
void __cdecl RE_SetWorldVisData(const unsigned char *vis);

/* tr_cmds.c */
void __cdecl R_InitCommandBuffers(void);
void __cdecl R_ShutdownCommandBuffers(void);
void __cdecl R_SyncRenderThread(void);
void __cdecl R_SavePerformanceCounters(void);
void __cdecl R_AddDrawSurfCmd(void *drawSurfs, int numDrawSurfs);
void __cdecl R_AddSpriteSurfCmd(void *drawSurfs, int numDrawSurfs);
void __cdecl RE_BeginFrame(int stereoFrame);
void __cdecl RE_EndFrame(int *frontEndMsec, int *backEndMsec);

/* tr_curve.c */
srfGridMesh_t *__cdecl R_SubdividePatchToGrid(int width, int height, float subdivide, const drawVert_t *points);

/* tr_draw.c */
void __cdecl Draw_SetColor(const float *rgba);
void __cdecl Draw_StretchPic(float x, float y, float w, float h, float s1, float t1, float s2, float t2, int hShader);
void __cdecl Draw_TilePic(float x, float y, float w, float h, int hShader);
void __cdecl Draw_TilePicOffset(float x, float y, float w, float h, int hShader, int offsetX, int offsetY);
void __cdecl RE_StretchRaw(int x, int y, int w, int h, int cols, int rows, const void *data);
void __cdecl DrawBox(float x, float y, float w, float h);
void __cdecl AddBox(float x, float y, float w, float h);
void __cdecl DrawLineLoop(const float (*points)[2], int count, int stipple_factor, int stipple_mask);
void __cdecl Set2DWindow(int x, int y, int w, int h, float left, float right, float bottom, float top, float n, float f);
void __cdecl SetFull2DWindow(void);
void __cdecl RE_Scissor(int x, int y, int width, int height);

/* tr_flares.c */
void __cdecl R_ClearFlares(void);
void __cdecl RB_RenderFlares(void);

/* tr_font.cpp, tr_font_x87.cpp (R_LoadFontShader is at the end of this file) */
extern volatile float s_fontHeightScale, s_fontGeneralScale, s_fontZ;

fontheader_t *__cdecl R_LoadFont(const char *name);
void __cdecl R_DrawString(fontheader_t *font, const unsigned char *text, float x, float y, float angle,
                          float xspacing, float yspacing, float widthScale, float heightScale, int maxlen);
float __cdecl R_GetFontHeight(const fontheader_t *font);
float __cdecl R_GetFontStringWidth(const fontheader_t *font, const unsigned char *text);

/* tr_ghost.cpp */
void __cdecl LoadGHOST(const char *name, unsigned char **pic, int *width, int *height);
void __cdecl R_SetGhostImage(const char *name, image_t *image);
void __cdecl R_UpdateGhostTextures(void);

/* tr_image.c */
extern int r_mapLightShift;

void __cdecl GL_TextureMode(const char *string);
void __cdecl R_ImageList_f(void);
int __cdecl R_SumOfUsedImages(void);
image_t *__cdecl R_CreateImage(const char *name, const unsigned char *pic, int width, int height, int mipmap,
                               int allowPicmip, int force32bit, int hasAlpha, int glWrapClampMode);
image_t *__cdecl R_FindImageFile(const char *name, int mipmap, int allowPicmip, int force32bit, int glWrapClampMode);
image_t *__cdecl R_RefreshImageFile(const char *name, int mipmap, int allowPicmip, int force32bit, int glWrapClampMode);
void __cdecl R_FreeImage(image_t *image);
void __cdecl R_FreeUnusedImages(void);
void __cdecl R_InitImages(void);
void __cdecl R_DeleteTextures(void);
void __cdecl R_InitFogTable(void);
void __cdecl R_GammaCorrect(unsigned char *buffer, int bufSize);
void __cdecl R_SetColorMappings(void);
void __cdecl R_InitSkins(void);
void __cdecl R_SkinList_f(void);
skin_t *__cdecl R_GetSkinByHandle(int hSkin);
int __cdecl RE_RegisterSkin(const char *name);

/* tr_init.c */
extern int pc_imageTime;

void __cdecl R_Init(void);
void __cdecl GL_CheckErrors(void);

/* tr_light.c */
void __cdecl R_TransformDlights(int count, dlight_t *dlights, const float *orientation);
void __cdecl R_DlightBmodel(bmodel_t *bmodel);
void __cdecl R_SetupEntityLighting(const trRefdef_t *refdef, trRefEntity_t *entity, float *origin);

/* tr_main.c */
void __cdecl R_RenderView(const viewParms_t *parms);
void __cdecl R_RotateForViewer(void);
void __cdecl R_RotateForEntity(const trRefEntity_t *ent, const viewParmsPrefix_t *viewParms, orientationr_t *orientation);
void __cdecl R_SetupFrustum(void);
void __cdecl R_TransformModelToClip(const float *src, const float *modelMatrix, const float *projectionMatrix,
                                    float *eye, float *dst);
void __cdecl R_TransformClipToWindow(const float *clip, const viewParmsPrefix_t *view, float *normalized, float *window);
int __cdecl R_CullLocalBox(const float bounds[2][3]);
int __cdecl R_CullPointAndRadius(const float *pt, float radius);
int __cdecl R_CullLocalPointAndRadius(const float *pt, float radius);
int __cdecl SurfIsOffscreen(const srfSurfaceFace_t *face, const shader_t *shader, int entityNum);
void __cdecl R_AddDrawSurf(void *surface, const shader_t *shader, int fogIndex, int dlightMap);
void __cdecl R_DecomposeSort(unsigned sort, int *entityNum, shader_t **shader, int *fogNum, int *dlightMap);
void __cdecl R_DebugLine(const float *start, const float *end, float r, float g, float b, float alpha);

/* tr_main_x87.c (built for x87) trig expressions */
double __cdecl tr_main_sin_scale(float angle, float scale);
double __cdecl tr_main_cos_scale(float angle, float scale);
double __cdecl tr_main_tan_scale(float fov, float scale);
float __cdecl tr_main_sinf(float angle);
float __cdecl tr_main_cosf(float angle);

/* tr_marks.c */
int __cdecl R_MarkFragments(int numPoints, const float *points, const float *projection, int maxPoints,
                            float *pointBuffer, int maxFragments, markFragment_t *fragmentBuffer);

/* tr_mesh.c */
extern int TIKI_Skel_boneindex;
extern unsigned char TIKI_Skel_Bones[];

float __cdecl R_CalcLod(const float *origin, float radius, float lodScale, float lodBias);
void __cdecl R_AddMD3Surfaces(trRefEntity_t *ent);
void __cdecl R_AddTikiSurfaces(trRefEntity_t *ent);
void __cdecl R_ResetTikiSurfArena(int smpFrame);
void __cdecl R_FreeTikiSurfArenas(void);

/* tr_model.c */
extern int r_registration_active;

void __cdecl R_ModelInit(void);
model_t *__cdecl R_AllocModel(void);
void __cdecl R_FreeModels(void);
model_t *__cdecl R_GetModelByHandle(int index);
void __cdecl R_Modellist_f(void);
void __cdecl R_LerpTag(float *tag, int handle, int startFrame, int endFrame, float frac, const char *tagName);
void __cdecl R_ModelBounds(int handle, float *mins, float *maxs);
float __cdecl R_ModelRadius(int handle);
void __cdecl RE_BeginRegistration(void *glconfigOut);
void __cdecl RE_EndRegistration(void);
int __cdecl RE_RegisterModel(const char *name);
int __cdecl TIKI_GetHandle(int handle);
void __cdecl TIKI_FlushAll(void);

/* tr_noise.c */
void __cdecl R_NoiseInit(void);
float __cdecl R_NoiseGet4f(float x, float y, float z, float t);

/* tr_scene.c */
void __cdecl R_ToggleSmpFrame(void);
void __cdecl R_AddPolygonSurfaces(void);
void __cdecl RE_ClearScene(void);
void __cdecl RE_AddRefEntityToScene(const refEntity_t *entity);
void __cdecl RE_AddRefSpriteToScene(const refEntity_t *entity);
void __cdecl RE_AddPolyToScene(int shader, int count, const polyVert_t *vertices, int flags);
void __cdecl RE_AddLightToScene(const float *origin, float intensity, uint32_t red, uint32_t green, uint32_t blue,
                                uint32_t type);
void __cdecl RE_RenderScene(const refdef_t *fd);
trRefEntity_t *__cdecl RE_GetRenderEntity(int entityNumber);

/* tr_shade.c */
void __cdecl RB_BeginSurface(shader_t *shader, int fogNum);
void __cdecl RB_EndSurface(void);
void __cdecl RB_StageIteratorGeneric(void);
void __cdecl RB_StageIteratorVertexLitTextureUnfogged(void);
void __cdecl RB_StageIteratorLightmappedMultitextureUnfogged(void);

/* tr_shade_calc.c */
int __cdecl myftol(float f);
void __cdecl RB_DeformTessGeometry(void);
void __cdecl RB_TikiMesh(const uint32_t *surface);
void __cdecl RB_SkelMesh(const unsigned char *surf);
void __cdecl RB_CalcDiffuseColor(unsigned char *colors);
void __cdecl RB_CalcWaveColor(const waveForm_t *wf, unsigned char *dstColors, const unsigned char *constantColor);
void __cdecl RB_CalcColorFromEntity(unsigned char *dstColors);
void __cdecl RB_CalcColorFromOneMinusEntity(unsigned char *dstColors);
void __cdecl RB_CalcColorFromConstant(unsigned char *dstColors, const unsigned char *constantColor);
void __cdecl RB_CalcWaveAlpha(const waveForm_t *wf, unsigned char *dstColors);
void __cdecl RB_CalcSpecularAlpha(unsigned char *alphas, float alphaMax, const float *lightOrigin);
void __cdecl RB_CalcAlphaFromEntity(unsigned char *dstColors);
void __cdecl RB_CalcAlphaFromOneMinusEntity(unsigned char *dstColors);
void __cdecl RB_CalcAlphaFromDot(unsigned char *dstColors, float alphaMin, float alphaMax);
void __cdecl RB_CalcAlphaFromOneMinusDot(unsigned char *dstColors, float alphaMin, float alphaMax);
void __cdecl RB_CalcAlphaFromConstant(unsigned char *dstColors, int constAlpha);
void __cdecl RB_CalcAlphaFogBlend(unsigned char *colors);
void __cdecl RB_CalcAlphaFogDensities(void);
void __cdecl RB_CalcModulateColorsByFog(unsigned char *colors);
void __cdecl RB_CalcModulateRGBAsByFog(unsigned char *colors);
void __cdecl RB_CalcModulateAlphasByFog(unsigned char *colors);
void __cdecl RB_CalcModulateColorsByFog_Alpha(unsigned char *colors);
void __cdecl RB_CalcModulateRGBAsByFog_Alpha(unsigned char *colors);
void __cdecl RB_CalcModulateAlphasByFog_Alpha(unsigned char *colors);
void __cdecl RB_CalcFogTexCoords(float *st);
void __cdecl RB_CalcEnvironmentTexCoords(float *st);
void __cdecl RB_CalcTurbulentTexCoords(const waveForm_t *wf, float *st);
void __cdecl RB_CalcScrollTexCoords(const float scrollSpeed[2], float *st);
void __cdecl RB_CalcScaleTexCoords(const float scale[2], float *st);
void __cdecl RB_CalcStretchTexCoords(const waveForm_t *wf, float *st);
void __cdecl RB_CalcTransformTexCoords(const texModInfo_t *tmi, float *st);
void __cdecl RB_CalcRotateTexCoords(float degsPerSecond, float *st);
void __cdecl RB_CalcOffsetTexCoords(const float offset[2], float *st);
void __cdecl RB_CalcParallaxTexCoords(const float rate[2], float *st);
void __cdecl RB_CalcMacroTexCoords(const float scale[2], float *st);

/* tr_shader.c */
void __cdecl R_StartupShaders(void);
void __cdecl R_SetupShaders(void);
void __cdecl R_ShutdownShaders(void);
void __cdecl R_ShaderList_f(void);
shader_t *__cdecl R_FindShader(const char *name, int lightmapIndex, int mipRawImage, int allowPicmip, int repeat);
shader_t *__cdecl R_GetShaderByHandle(int hShader);
int __cdecl RE_RegisterShader(const char *name);
int __cdecl RE_RegisterShaderNoMip(const char *name);
int __cdecl RE_RefreshShaderNoMip(const char *name);
int __cdecl RE_RefreshStaticShaderNoMip(const char *name, const char *imageName);

/* tr_shadows.c */
void __cdecl RB_ShadowTessEnd(void);
void __cdecl RB_ShadowFinish(void);
void __cdecl RB_ProjectionShadowDeform(void);
void RB_ProjectionShadowMaskReset(void);
int RB_ProjectionShadowMaskBegin(void);
void RB_ProjectionShadowMaskEnd(int masked);

/* tr_sky.c */
void __cdecl R_InitSkyTexCoords(float heightCloud);
void __cdecl RB_StageIteratorSky(void);

/* tr_sky_x87.c (built for x87): acos */
float __cdecl tr_sky_acosf(float x);

/* tr_sky_portal.cpp */
void __cdecl R_Sky_Init(void);
void __cdecl R_Sky_Reset(void);
void __cdecl R_Sky_AddSurf(void *surface);
void __cdecl R_Sky_Render(void);
#ifdef __cplusplus
bool __cdecl VectorFromString(const char *text, float *out);
#endif

/* tr_sphere_shade.cpp */
void __cdecl R_Sphere_InitLights(void);
void __cdecl R_Sphere_SetupEntity(void);

/* tr_sprite.c */
sprite_t *__cdecl SPR_RegisterSprite(const char *name);
void __cdecl RB_DrawSprite(const refSprite_t *sprite);

/* tr_sun_flare.cpp */
void __cdecl R_InitLensFlare(void);
void __cdecl R_DrawLensFlares(void);
void __cdecl R_SetSunFlare(const float *position);
void __cdecl R_SunFlareInPortalSky(void);

/* tr_surface.c */
typedef void (__cdecl *surface_function_t)(void *surface);
extern surface_function_t rb_surfaceTable[];

void __cdecl RB_CheckOverflow(int verts, int indexes);
void __cdecl RB_AddQuadStamp(const float *origin, const float *left, const float *up, const unsigned char *color);
void __cdecl RB_AddQuadStampExt(const float *origin, const float *left, const float *up, const unsigned char *color,
                                float s1, float t1, float s2, float t2);

/* tr_swipe.c */
void __cdecl RE_SwipeBegin(float start_age, float duration, int shader_handle);
void __cdecl RE_SwipePoint(const float top[3], const float bottom[3], float time);
void __cdecl RE_SwipeEnd(void);
void __cdecl R_AddSwipeSurfaces(void);
void __cdecl RB_DrawSwipeSurface(void *surface);

/* tr_util.c */
void __cdecl RB_StreamBegin(void *shader, int fog_number);
void __cdecl RB_StreamEnd(void);
void __cdecl RB_StreamBeginDrawSurf(void);
void __cdecl RB_StreamEndDrawSurf(void);
void __cdecl RB_Color4f(float red, float green, float blue, float alpha);
void __cdecl RB_Color4bv(const unsigned char *color);
void __cdecl RB_Texcoord2f(float s, float t);
void __cdecl RB_Vertex2f(float x, float y);
void __cdecl RB_Vertex3f(float x, float y, float z);
void __cdecl RB_Vertex3fv(const float *v);
void __cdecl R_DrawDebugNumber(const float *org, float number, float scale, float r, float g, float b, int precision);
int __cdecl RE_GetShaderHeight(int handle);
int __cdecl RE_GetShaderWidth(int handle);

/* tr_world.c */
mnode_t *__cdecl R_PointInLeaf(const float *p);
void __cdecl R_AddBrushModelSurfaces(trRefEntity_t *ent);
void __cdecl R_AddWorldSurfaces(void);

/* win_gamma.c */
void __cdecl GLimp_Suspend(void);
void __cdecl GLimp_Resume(void);
void __cdecl GLimp_SetGamma(const unsigned char *red, const unsigned char *green, const unsigned char *blue);
void __cdecl WG_CheckHardwareGamma(void);
void __cdecl WG_RestoreGamma(void);

/* win_glimp_init.c, win_glimp_start.c, win_glimp_extensions.c */
void GLimp_Init(void);
void GLW_StartOpenGL(void);
void GLW_InitExtensions(void);

/* sdl_glimp.c, or win_glimp_frame.c, win_glimp_mode.c and win_glimp_thread.c
 * in a build without USE_SDL */
#ifdef USE_SDL
int GLimp_StartSDL(void);
#else
int GLW_CheckOSVersion(void);
#endif
void GLimp_Shutdown(void);
void __cdecl GLimp_LogComment(const char *comment);
void __cdecl GLimp_EndFrame(void);
int __cdecl GLimp_ChangeMode(int requested);
int __cdecl GLimp_ChangeFullscreen(int fullscreen);
int GLW_SetMode(const char *driver, int modeIndex, int color, int fullscreen);
void GLW_GetValidModes(void);
int GLW_ModeResolution(int mode, int *width, int *height);
int __cdecl GLimp_SpawnRenderThread(void (__cdecl *thread)(void));
void *__cdecl GLimp_RendererSleep(void);
void __cdecl GLimp_FrontEndSleep(void);
void __cdecl GLimp_WakeRenderer(void *data);

/* win_qgl.c */
qboolean QGL_Init(const char *dllname);
void QGL_Shutdown(void);
void QGL_EnableLogging(qboolean enable);

#ifdef __cplusplus
}

/* tr_font.cpp: C++ linkage */
void __cdecl R_LoadFontShader(fontheader_t *font);
#endif

#endif /* TR_LOCAL_H */
