/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

/* tr_bsp.c: loading the BSP world (RE_LoadWorldMap) and its lumps. */
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <math.h>
#include "tr_local.h"

int c_gridVerts;
int c_subdivisions;

/* ---- file formats (Alice BSP version 42 & FAKK2 BSP version 12) -------- */

enum
{
    LUMP_SPHERELIGHTS = 17,
    LUMP_SPHERELIGHTVIS = 18
};

/* A lump read into temporary memory (R_LoadLump). */
typedef struct
{
    unsigned char *data;
    int length;
} loadedLump_t;

/* The sphere-light record (Alice: 60 bytes; FAKK2 v12: 56 bytes without maxIntensity). */
typedef struct {
    float origin[3], color[3], intensity;
    int leaf, needsTrace, spotLight;
    float spotDirection[3], spotRadiusByDistance;
} dspherel_v12_t;
typedef struct {
    float origin[3], color[3], intensity;
    int leaf, needsTrace, spotLight;
    float spotDirection[3], spotRadiusByDistance, maxIntensity;
} dspherel_t;

typedef char dshader_size[(sizeof(dshader_t) == 76) ? 1 : -1];
typedef char dsurface_size[(sizeof(dsurface_t) == 108 && offsetof(dsurface_t, subdivisions) == 0x68) ? 1 : -1];
typedef char dheader_size[(sizeof(dheader_t) == 172) ? 1 : -1];
typedef char dspherel_v12_size[(sizeof(dspherel_v12_t) == 56) ? 1 : -1];
typedef char dspherel_size[(sizeof(dspherel_t) == 60) ? 1 : -1];

enum
{
    SF_SKIP = 1,
    SF_FLARE = 8
};
enum
{
    CONTENTS_NODE = -1
};
enum
{
    LIGHTMAP_SIZE = 128,
    MAX_FACE_POINTS = 64,
    MAX_PATCH_POINTS = 32 * 32,
    MAX_SPHERE_LIGHTS = 1532
};

typedef struct
{
    int surfaceType;
    float origin[3], color[3], normal[3];
} srfFlare_t;
typedef char face_size[(offsetof(srfSurfaceFace_t, points) == 0x2c) ? 1 : -1];
typedef char flare_size[(sizeof(srfFlare_t) == 40) ? 1 : -1];
typedef char triangles_size[(sizeof(srfTriangles_t) == 0x44) ? 1 : -1]; /* verts follow the header */

enum
{
    FACE_HEADER = 0x2c
};

static world_t s_worldData;

#define WORLD_SHADERS ((dshader_t *)(s_worldData.shaders))
#define WORLD_PLANES ((cplane_t *)(s_worldData.planes))
#define WORLD_NODES ((mnode_t *)(s_worldData.nodes))
#define WORLD_SURFACES ((msurface_t *)(s_worldData.surfaces))

/* ---- lightmaps ------------------------------------------------------------- */

/* Colour shift by r_mapLightShift (R_SetColorMappings), scaled back when a
 * channel overflows. */
static void R_ColorShiftLightingBytes(const unsigned char in[4], unsigned char out[4])
{
    int shift = r_mapLightShift & 31;
    int r = in[0] << shift, g = in[1] << shift, b = in[2] << shift;

    if ((r | g | b) > 255) {
        int max = r > g ? r : g;
        max = max > b ? max : b;
        r = r * 255 / max;
        g = g * 255 / max;
        b = b * 255 / max;
    }
    out[0] = (unsigned char)r;
    out[1] = (unsigned char)g;
    out[2] = (unsigned char)b;
    out[3] = in[3];
}

static void HSVtoRGB(float h, float s, float v, float rgb[3])
{
    int i;
    float f, p, q, t;

    h = (float)((double)h * 5.0);
    i = (int)floor(h);
    f = (float)((double)h - i);
    p = (float)((1.0 - (double)s) * v);
    q = (float)((1.0 - (double)f * s) * v);
    t = (float)((1.0 - (double)s * (1.0 - (double)f)) * v);

    switch (i) {
    case 0: rgb[0] = v; rgb[1] = t; rgb[2] = p; break;
    case 1: rgb[0] = q; rgb[1] = v; rgb[2] = p; break;
    case 2: rgb[0] = p; rgb[1] = v; rgb[2] = t; break;
    case 3: rgb[0] = p; rgb[1] = q; rgb[2] = v; break;
    case 4: rgb[0] = t; rgb[1] = p; rgb[2] = v; break;
    case 5: rgb[0] = v; rgb[1] = p; rgb[2] = q; break;
    }
}

static void R_LoadLightmaps(const loadedLump_t *l)
{
    unsigned char image[LIGHTMAP_SIZE * LIGHTMAP_SIZE * 4];
    char name[64];
    const unsigned char *buf;
    float maxIntensity = 0;
    int i, j;

    tr.numLightmaps = 0;
    if (!l->length)
        return;
    buf = l->data;

    R_SyncRenderThread();

    /* create all the lightmaps */
    tr.numLightmaps = l->length / (LIGHTMAP_SIZE * LIGHTMAP_SIZE * 3);

    /* if we are in r_vertexLight mode, we don't need the lightmaps at all */
    if (r_vertexLight->integer || glConfig.hardwareType == GLHW_PERMEDIA2) {
        GLimp_Suspend();
        return;
    }

    for (i = 0; i < tr.numLightmaps; i++) {
        if (r_lightmap->integer == 2) {
            /* color code by intensity as development tool (FIXME: check range) */
            for (j = 0; j < LIGHTMAP_SIZE * LIGHTMAP_SIZE; j++) {
                const unsigned char *p = buf + j * 3;
                float intensity = (float)((double)p[1] * 0.685 + (double)p[0] * (double)0.33f +
                                          (double)p[2] * (double)0.063f);
                float out[3];

                if (intensity > 255.0f)
                    intensity = 1.0f;
                else
                    intensity = (float)(intensity / 255.0);
                if (intensity > maxIntensity)
                    maxIntensity = intensity;

                HSVtoRGB(intensity, 1.00f, 0.50f, out);

                image[j * 4 + 0] = (unsigned char)(int)((double)out[0] * 255.0);
                image[j * 4 + 1] = (unsigned char)(int)((double)out[1] * 255.0);
                image[j * 4 + 2] = (unsigned char)(int)((double)out[2] * 255.0);
                image[j * 4 + 3] = 255;
            }
        } else {
            for (j = 0; j < LIGHTMAP_SIZE * LIGHTMAP_SIZE; j++) {
                R_ColorShiftLightingBytes(&buf[j * 3], &image[j * 4]);
                image[j * 4 + 3] = 255;
            }
        }
        Com_sprintf(name, sizeof(name), "*lightmap%d", i);
        tr.lightmaps[i] = R_CreateImage(name, image, LIGHTMAP_SIZE, LIGHTMAP_SIZE, 0, 0, 0, 0, GL_CLAMP);
        buf += LIGHTMAP_SIZE * LIGHTMAP_SIZE * 3;
    }

    if (r_lightmap->integer == 2)
        ri.Printf(PRINT_ALL, "Brightest lightmap value: %d\n", (int)((double)maxIntensity * 255.0));
    GLimp_Suspend();
}

/* ---- visibility ------------------------------------------------------------ */

void __cdecl RE_SetWorldVisData(const unsigned char *vis)
{
    tr.externalVisData = vis;
}

static void R_LoadVisibility(const loadedLump_t *l)
{
    int len = (s_worldData.numClusters + 63) & ~63;
    void *novis = ri.Hunk_Alloc(len);
    const unsigned char *buf;

    s_worldData.novis = novis;
    memset(novis, 0xff, len);

    len = l->length;
    if (!len)
        return;
    buf = l->data;

    s_worldData.numClusters = LittleLong(((const int *)buf)[0]);
    s_worldData.clusterBytes = LittleLong(((const int *)buf)[1]);

    /* CM_Load should have given us the vis data to share, so we don't need
     * to allocate another copy */
    if (tr.externalVisData) {
        s_worldData.vis = tr.externalVisData;
    } else {
        unsigned char *dest = ri.Hunk_Alloc(len - 8);
        memcpy(dest, buf + 8, len - 8);
        s_worldData.vis = dest;
    }
}

/* ---- sphere lights (Alice) --------------------------------------------------- */

static void R_LoadSphereLightsForVersion(const loadedLump_t *l, int bspVersion)
{
    const unsigned char *p;
    size_t recordSize;
    sphereLight_t *out;
    unsigned int count;
    int i, j;

    recordSize = (bspVersion == BSP_VERSION_FAKK2) ? sizeof(dspherel_v12_t) : sizeof(dspherel_t);
    count = (unsigned int)l->length / (unsigned int)recordSize;
    if ((unsigned int)l->length % (unsigned int)recordSize) {
        ri.Error(ERR_DROP, "LoadMap: funny lump size in spherelight data for %s\n", s_worldData.name);
        return;
    }
    if ((int)count > MAX_SPHERE_LIGHTS) {
        ri.Error(ERR_DROP, "LoadMap: Too many spherelights on map %s, limit is %d\n", s_worldData.name,
                 MAX_SPHERE_LIGHTS);
        return;
    }

    p = l->data;
    out = tr.sphereStaticLights;
    for (i = 0; i < (int)count; i++, p += recordSize, out++) {
        const dspherel_v12_t *in = (const dspherel_v12_t *)p;
        /* the vectors are copied first and swapped in place */
        for (j = 0; j < 3; j++) {
            out->origin[j] = in->origin[j];
            out->color[j] = in->color[j];
            out->spotDirection[j] = in->spotDirection[j];
        }
        for (j = 0; j < 3; j++) {
            out->origin[j] = LittleFloat(&out->origin[j]);
            out->color[j] = LittleFloat(&out->color[j]);
            out->spotDirection[j] = LittleFloat(&out->spotDirection[j]);
        }
        out->spotRadiusByDistance = LittleFloat(&in->spotRadiusByDistance);
        out->intensity = LittleFloat(&in->intensity);
        out->spotLight = LittleLong(in->spotLight);
        out->needsTrace = LittleLong(in->needsTrace);
        out->leaf = &WORLD_NODES[LittleLong(in->leaf) + s_worldData.numDecisionNodes];
        if (bspVersion == BSP_VERSION_FAKK2) {
            out->maxIntensity = out->intensity;
        } else {
            const dspherel_t *in42 = (const dspherel_t *)p;
            out->maxIntensity = LittleFloat(&in42->maxIntensity);
        }
    }
    tr.numSphereStaticLights = (int)count;
}

void __cdecl R_LoadSphereLights(const loadedLump_t *l)
{
    R_LoadSphereLightsForVersion(l, BSP_VERSION_ALICE);
}

/* Per leaf: the indexes of the sphere lights that can reach it, ended by -1.
 * Leaves without lights have a lone -1. */
void __cdecl R_LoadSphereLightVis(const loadedLump_t *l)
{
    int *data;
    int count, i, n;
    mnode_t *leaf;

    if (l->length & 3) {
        ri.Error(ERR_DROP, "LoadMap: funny lump size in spherelight vis data for %s\n", s_worldData.name);
        return;
    }
    count = (int)((unsigned int)l->length >> 2);
    data = (int *)l->data;
    if (!count || count == s_worldData.numnodes - s_worldData.numDecisionNodes)
        return;

    if (bigendian)
        for (i = 0; i < count; i++)
            data[i] = LittleLong(data[i]);

    leaf = &WORLD_NODES[s_worldData.numDecisionNodes];
    do {
        n = 0;
        if (data[0] != -1)
            do
                n++;
            while (data[n] != -1);
        if (!n) {
            count--;
            data++;
        } else {
            sphereLight_t **lights = ri.Hunk_Alloc(n * 64);   /* sic: 64 bytes per pointer */
            leaf->sphereLights = lights;
            leaf->numSphereLights = n;
            for (i = 0; data[i] != -1; i++)
                lights[i] = &tr.sphereStaticLights[data[i]];
            count += -1 - i;
            data += i + 1;
        }
        leaf++;
    } while (count);
}

/* ---- surfaces ---------------------------------------------------------------- */

static shader_t *ShaderForShaderNum(int shaderNum, int lightmapNum)
{
    shader_t *shader;
    const dshader_t *dsh;
    int _shaderNum = LittleLong(shaderNum);

    if (_shaderNum < 0 || _shaderNum >= s_worldData.numShaders)
        ri.Error(ERR_DROP, "ShaderForShaderNum: bad num %i", _shaderNum);
    dsh = &WORLD_SHADERS[_shaderNum];

    if (r_vertexLight->integer || glConfig.hardwareType == GLHW_PERMEDIA2)
        lightmapNum = LIGHTMAP_BY_VERTEX;
    if (r_fullbright->integer || !tr.numLightmaps)
        lightmapNum = LIGHTMAP_WHITEIMAGE;

    shader = R_FindShader(dsh->shader, lightmapNum, 1, 1, 1);

    /* if the shader had errors, just use default shader */
    if (shader->defaultShader)
        return ((shader_t *)(tr.defaultShader));
    return shader;
}

/* r_singleShader replaces every shader except skies. */
static void SingleShader(msurface_t *surf)
{
    if (r_singleShader->integer && !((shader_t *)(surf->shader))->isSky)
        surf->shader = tr.defaultShader;
}

static void ParseFace(const dsurface_t *ds, const drawVert_t *verts, msurface_t *surf, const int *indexes)
{
    static int skipData = SF_SKIP;
    srfSurfaceFace_t *cv;
    int *cvIndexes;
    int i, j, numPoints, numIndexes, sfaceSize, ofsIndexes;
    int lightmapNum = LittleLong(ds->lightmapNum);

    /* get shader value */
    surf->shader = ShaderForShaderNum(ds->shaderNum, lightmapNum);
    SingleShader(surf);
    CL_UpdateLoadingScreen();
    if (((shader_t *)(surf->shader))->surfaceFlags & SURF_NODRAW) {
        surf->data = &skipData;
        return;
    }

    surf->fogIndex = LittleLong(ds->fogNum) + 1;

    numPoints = LittleLong(ds->numVerts);
    if (numPoints > MAX_FACE_POINTS) {
        ri.Printf(PRINT_WARNING, "WARNING: MAX_FACE_POINTS exceeded: %i\n", numPoints);
        numPoints = MAX_FACE_POINTS;
        surf->shader = tr.defaultShader;
    }

    numIndexes = LittleLong(ds->numIndexes);

    /* create the srfSurfaceFace_t */
    ofsIndexes = FACE_HEADER + numPoints * (int)sizeof(cv->points[0]);
    sfaceSize = ofsIndexes + numIndexes * (int)sizeof(int);

    cv = ri.Hunk_Alloc(sfaceSize);
    cv->surfaceType = SF_FACE;
    cv->numPoints = numPoints;
    cv->numIndices = numIndexes;
    cv->ofsIndices = ofsIndexes;

    verts += LittleLong(ds->firstVert);
    for (i = 0; i < numPoints; i++) {
        for (j = 0; j < 3; j++)
            cv->points[i][j] = LittleFloat(&verts[i].xyz[j]);
        for (j = 0; j < 2; j++) {
            cv->points[i][3 + j] = LittleFloat(&verts[i].st[j]);
            cv->points[i][5 + j] = LittleFloat(&verts[i].lightmap[j]);
        }
        R_ColorShiftLightingBytes(verts[i].color, (unsigned char *)&cv->points[i][7]);
    }
    CL_UpdateLoadingScreen();

    indexes += LittleLong(ds->firstIndex);
    cvIndexes = (int *)((unsigned char *)cv + cv->ofsIndices);
    for (i = 0; i < numIndexes; i++)
        cvIndexes[i] = LittleLong(indexes[i]);

    /* take the plane information from the lightmap vector */
    for (i = 0; i < 3; i++)
        cv->plane.normal[i] = LittleFloat(&ds->lightmapVecs[2][i]);
    cv->plane.dist = (float)(((double)cv->points[0][1] * cv->plane.normal[1] +
                              (double)cv->points[0][0] * cv->plane.normal[0]) +
                             (double)cv->points[0][2] * cv->plane.normal[2]);
    SetPlaneSignbits((cplane_t *)&cv->plane);
    cv->plane.type = (uint8_t)PlaneTypeForNormal(cv->plane.normal);

    surf->data = cv;
}

static void ParseMesh(const dsurface_t *ds, const drawVert_t *verts, msurface_t *surf)
{
    static int skipData = SF_SKIP;
    srfGridMesh_t *grid;
    int i, j, width, height, numPoints;
    drawVert_t points[MAX_PATCH_POINTS];
    float subdivisions, bounds[2][3], tmp[3];
    int lightmapNum = LittleLong(ds->lightmapNum);

    surf->fogIndex = LittleLong(ds->fogNum) + 1;

    /* get shader value */
    surf->shader = ShaderForShaderNum(ds->shaderNum, lightmapNum);
    SingleShader(surf);

    /* Alice tests the BSP's own surface flags here */
    if (WORLD_SHADERS[LittleLong(ds->shaderNum)].surfaceFlags & SURF_NODRAW) {
        surf->data = &skipData;
        return;
    }

    width = LittleLong(ds->patchWidth);
    height = LittleLong(ds->patchHeight);

    verts += LittleLong(ds->firstVert);
    numPoints = width * height;
    for (i = 0; i < numPoints; i++) {
        for (j = 0; j < 3; j++) {
            points[i].xyz[j] = LittleFloat(&verts[i].xyz[j]);
            points[i].normal[j] = LittleFloat(&verts[i].normal[j]);
        }
        for (j = 0; j < 2; j++) {
            points[i].st[j] = LittleFloat(&verts[i].st[j]);
            points[i].lightmap[j] = LittleFloat(&verts[i].lightmap[j]);
        }
        R_ColorShiftLightingBytes(verts[i].color, points[i].color);
    }
    CL_UpdateLoadingScreen();

    /* Alice: a per-surface subdivision scale, else the shader's, else r_subdivisions */
    if (LittleFloat(&ds->subdivisions) != 0) {
        subdivisions = (float)((double)LittleFloat(&ds->subdivisions) * ((double)r_subdivisions->value * 0.25));
    } else {
        float shaderSubdivisions = ((shader_t *)(surf->shader))->subdivisions;
        if (shaderSubdivisions != 0)
            subdivisions = (float)((double)r_subdivisions->value * 0.25 * shaderSubdivisions);
        else
            subdivisions = r_subdivisions->value;
    }

    /* pre-tesseleate */
    grid = R_SubdividePatchToGrid(width, height, subdivisions, points);
    surf->data = grid;

    /* copy the level of detail origin, which is the center of the group of
     * all curves that must subdivide the same to avoid cracking */
    for (i = 0; i < 3; i++) {
        bounds[0][i] = LittleFloat(&ds->lightmapVecs[0][i]);
        bounds[1][i] = LittleFloat(&ds->lightmapVecs[1][i]);
    }
    for (i = 0; i < 3; i++)
        bounds[1][i] = (float)((double)bounds[1][i] + bounds[0][i]);
    for (i = 0; i < 3; i++)
        grid->lodOrigin[i] = (float)((double)bounds[1][i] * 0.5);
    for (i = 0; i < 3; i++)
        tmp[i] = (float)((double)bounds[0][i] - grid->lodOrigin[i]);
    grid->lodRadius = VectorLength(tmp);
}

static void ParseTriSurf(const dsurface_t *ds, const drawVert_t *verts, msurface_t *surf, const int *indexes)
{
    srfTriangles_t *tri;
    drawVert_t *triVerts;
    int *triIndexes;
    int i, j, numVerts, numIndexes;
    float tmp[3];

    /* get fog volume */
    surf->fogIndex = LittleLong(ds->fogNum) + 1;

    /* get shader */
    surf->shader = ShaderForShaderNum(ds->shaderNum, LIGHTMAP_BY_VERTEX);
    SingleShader(surf);

    numVerts = LittleLong(ds->numVerts);
    numIndexes = LittleLong(ds->numIndexes);

    tri = ri.Hunk_Alloc((int)sizeof(*tri) + numVerts * (int)sizeof(drawVert_t) + numIndexes * 4);
    tri->surfaceType = SF_TRIANGLES;
    tri->numVerts = numVerts;
    tri->numIndexes = numIndexes;
    triVerts = (drawVert_t *)(tri + 1);
    triIndexes = (int *)(triVerts + numVerts);
    tri->verts = triVerts;
    tri->indexes = triIndexes;

    surf->data = tri;

    /* copy vertexes; Alice keeps the level-of-detail data in the lightmap
     * fields (see tr_surface: lightmap[0] is an index, swapped as an int) */
    ClearBounds(tri->bounds[0], tri->bounds[1]);
    verts += LittleLong(ds->firstVert);
    for (i = 0; i < numVerts; i++) {
        for (j = 0; j < 3; j++) {
            triVerts[i].xyz[j] = LittleFloat(&verts[i].xyz[j]);
            triVerts[i].normal[j] = LittleFloat(&verts[i].normal[j]);
        }
        AddPointToBounds(triVerts[i].xyz, tri->bounds[0], tri->bounds[1]);
        for (j = 0; j < 2; j++)
            triVerts[i].st[j] = LittleFloat(&verts[i].st[j]);
        *(int *)&triVerts[i].lightmap[0] = LittleLong(*(const int *)&verts[i].lightmap[0]);
        triVerts[i].lightmap[1] = LittleFloat(&verts[i].lightmap[1]);
        R_ColorShiftLightingBytes(verts[i].color, triVerts[i].color);
    }
    CL_UpdateLoadingScreen();

    /* Alice: a bounding sphere for R_CalcLod; the radius is the full diagonal */
    for (i = 0; i < 3; i++)
        tmp[i] = (float)((double)tri->bounds[1][i] - tri->bounds[0][i]);
    for (i = 0; i < 3; i++)
        tri->localOrigin[i] = (float)((double)tmp[i] * 0.5 + tri->bounds[0][i]);
    tri->radius = VectorLength(tmp);

    /* copy indexes */
    indexes += LittleLong(ds->firstIndex);
    for (i = 0; i < numIndexes; i++) {
        triIndexes[i] = LittleLong(indexes[i]);
        if (triIndexes[i] < 0 || triIndexes[i] >= numVerts)
            ri.Error(ERR_DROP, "Bad index in triangle surface");
    }
}

static void ParseFlare(const dsurface_t *ds, msurface_t *surf)
{
    srfFlare_t *flare;
    int i;

    /* get fog volume */
    surf->fogIndex = LittleLong(ds->fogNum) + 1;

    /* get shader */
    surf->shader = ShaderForShaderNum(ds->shaderNum, LIGHTMAP_BY_VERTEX);
    SingleShader(surf);

    flare = ri.Hunk_Alloc(sizeof(*flare));
    flare->surfaceType = SF_FLARE;
    surf->data = flare;

    for (i = 0; i < 3; i++) {
        flare->origin[i] = LittleFloat(&ds->lightmapOrigin[i]);
        flare->normal[i] = LittleFloat(&ds->lightmapVecs[0][i]);
        flare->color[i] = LittleFloat(&ds->lightmapVecs[2][i]);
    }
}

/* Returns true if there are grid points merged on a width edge. */
int __cdecl R_MergedWidthPoints(srfGridMesh_t *grid, int offset)
{
    int i, j;

    for (i = 1; i < grid->width - 1; i++) {
        for (j = i + 1; j < grid->width - 1; j++) {
            if (fabs((double)grid->verts[i + offset].xyz[0] - grid->verts[j + offset].xyz[0]) > .1) continue;
            if (fabs((double)grid->verts[i + offset].xyz[1] - grid->verts[j + offset].xyz[1]) > .1) continue;
            if (fabs((double)grid->verts[i + offset].xyz[2] - grid->verts[j + offset].xyz[2]) > .1) continue;
            return 1;
        }
    }
    return 0;
}

/* Returns true if there are grid points merged on a height edge. */
int __cdecl R_MergedHeightPoints(srfGridMesh_t *grid, int offset)
{
    int i, j;

    for (i = 1; i < grid->height - 1; i++) {
        for (j = i + 1; j < grid->height - 1; j++) {
            if (fabs((double)grid->verts[grid->width * i + offset].xyz[0] - grid->verts[grid->width * j + offset].xyz[0]) > .1) continue;
            if (fabs((double)grid->verts[grid->width * i + offset].xyz[1] - grid->verts[grid->width * j + offset].xyz[1]) > .1) continue;
            if (fabs((double)grid->verts[grid->width * i + offset].xyz[2] - grid->verts[grid->width * j + offset].xyz[2]) > .1) continue;
            return 1;
        }
    }
    return 0;
}

static int PointsMatch(const float *a, const float *b)
{
    if (fabs((double)a[0] - b[0]) > .1) return 0;
    if (fabs((double)a[1] - b[1]) > .1) return 0;
    if (fabs((double)a[2] - b[2]) > .1) return 0;
    return 1;
}

/* NOTE: never sync LoD through grid edges with merged points!
 * FIXME: write generalized version that also avoids cracks between a patch
 * and one that meets half way? */
void __cdecl R_FixSharedVertexLodError_r(int start, srfGridMesh_t *grid1)
{
    int j, k, l, m, n, offset1, offset2, touch;
    srfGridMesh_t *grid2;

    for (j = start; j < s_worldData.numsurfaces; j++) {
        grid2 = ((srfGridMesh_t *)(WORLD_SURFACES[j].data));
        /* if this surface is not a grid */
        if (grid2->surfaceType != SF_GRID) continue;
        /* if the LOD errors are already fixed for this patch */
        if (grid2->lodFixed == 2) continue;
        /* grids in the same LOD group should have the exact same lod radius */
        if (grid1->lodRadius != grid2->lodRadius) continue;
        /* grids in the same LOD group should have the exact same lod origin */
        if (grid1->lodOrigin[0] != grid2->lodOrigin[0]) continue;
        if (grid1->lodOrigin[1] != grid2->lodOrigin[1]) continue;
        if (grid1->lodOrigin[2] != grid2->lodOrigin[2]) continue;

        touch = 0;
        for (n = 0; n < 2; n++) {
            offset1 = n ? (grid1->height - 1) * grid1->width : 0;
            if (R_MergedWidthPoints(grid1, offset1)) continue;
            for (k = 1; k < grid1->width - 1; k++) {
                for (m = 0; m < 2; m++) {
                    offset2 = m ? (grid2->height - 1) * grid2->width : 0;
                    if (R_MergedWidthPoints(grid2, offset2)) continue;
                    for (l = 1; l < grid2->width - 1; l++) {
                        if (!PointsMatch(grid1->verts[k + offset1].xyz, grid2->verts[l + offset2].xyz)) continue;
                        /* ok the points are equal and should have the same lod error */
                        ((float *)(grid2->widthLodError))[l] = ((float *)(grid1->widthLodError))[k];
                        touch = 1;
                    }
                }
                for (m = 0; m < 2; m++) {
                    offset2 = m ? grid2->width - 1 : 0;
                    if (R_MergedHeightPoints(grid2, offset2)) continue;
                    for (l = 1; l < grid2->height - 1; l++) {
                        if (!PointsMatch(grid1->verts[k + offset1].xyz, grid2->verts[grid2->width * l + offset2].xyz)) continue;
                        ((float *)(grid2->heightLodError))[l] = ((float *)(grid1->widthLodError))[k];
                        touch = 1;
                    }
                }
            }
        }
        for (n = 0; n < 2; n++) {
            offset1 = n ? grid1->width - 1 : 0;
            if (R_MergedHeightPoints(grid1, offset1)) continue;
            for (k = 1; k < grid1->height - 1; k++) {
                for (m = 0; m < 2; m++) {
                    offset2 = m ? (grid2->height - 1) * grid2->width : 0;
                    if (R_MergedWidthPoints(grid2, offset2)) continue;
                    for (l = 1; l < grid2->width - 1; l++) {
                        if (!PointsMatch(grid1->verts[grid1->width * k + offset1].xyz, grid2->verts[l + offset2].xyz)) continue;
                        ((float *)(grid2->widthLodError))[l] = ((float *)(grid1->heightLodError))[k];
                        touch = 1;
                    }
                }
                for (m = 0; m < 2; m++) {
                    offset2 = m ? grid2->width - 1 : 0;
                    if (R_MergedHeightPoints(grid2, offset2)) continue;
                    for (l = 1; l < grid2->height - 1; l++) {
                        if (!PointsMatch(grid1->verts[grid1->width * k + offset1].xyz,
                                         grid2->verts[grid2->width * l + offset2].xyz)) continue;
                        ((float *)(grid2->heightLodError))[l] = ((float *)(grid1->heightLodError))[k];
                        touch = 1;
                    }
                }
            }
        }
        if (touch) {
            grid2->lodFixed = 2;
            R_FixSharedVertexLodError_r(start, grid2);
        }
    }
}

/* This function assumes that all patches in one group are nicely stitched
 * together for the highest LoD. If this is not the case this function will
 * still do its job but won't fix the highest LoD cracks. */
void __cdecl R_FixSharedVertexLodError(void)
{
    int i;
    srfGridMesh_t *grid1;

    for (i = 0; i < s_worldData.numsurfaces; i++) {
        grid1 = ((srfGridMesh_t *)(WORLD_SURFACES[i].data));
        /* if this surface is not a grid */
        if (grid1->surfaceType != SF_GRID) continue;
        if (grid1->lodFixed) continue;
        grid1->lodFixed = 2;
        /* recursively fix other patches in the same LOD group */
        R_FixSharedVertexLodError_r(i + 1, grid1);
        CL_UpdateLoadingScreen();   /* Alice */
    }
}

static void R_LoadSurfaces(const loadedLump_t *surfs, const loadedLump_t *verts, const loadedLump_t *indexLump)
{
    const dsurface_t *in;
    msurface_t *out;
    const drawVert_t *dv;
    const int *indexes;
    int count, i;
    int numFaces = 0, numMeshes = 0, numTriSurfs = 0, numFlares = 0;

    in = (const dsurface_t *)surfs->data;
    if ((unsigned int)surfs->length % sizeof(*in))
        ri.Error(ERR_DROP, "LoadMap: funny lump size in %s", s_worldData.name);
    count = (int)((unsigned int)surfs->length / sizeof(*in));

    dv = (const drawVert_t *)verts->data;
    if ((unsigned int)verts->length % sizeof(*dv))
        ri.Error(ERR_DROP, "LoadMap: funny lump size in %s", s_worldData.name);

    indexes = (const int *)indexLump->data;
    if (indexLump->length & 3)
        ri.Error(ERR_DROP, "LoadMap: funny lump size in %s", s_worldData.name);

    out = ri.Hunk_Alloc(count * (int)sizeof(*out));
    s_worldData.surfaces = out;
    s_worldData.numsurfaces = count;

    for (i = 0; i < count; i++, in++, out++) {
        switch (LittleLong(in->surfaceType)) {
        case MST_PATCH:
            ParseMesh(in, dv, out);
            numMeshes++;
            break;
        case MST_TRIANGLE_SOUP:
            ParseTriSurf(in, dv, out, indexes);
            numTriSurfs++;
            break;
        case MST_PLANAR:
            ParseFace(in, dv, out, indexes);
            numFaces++;
            break;
        case MST_FLARE:
            ParseFlare(in, out);
            numFlares++;
            break;
        default:
            ri.Error(ERR_DROP, "Bad surfaceType");
        }
        CL_UpdateLoadingScreen();
    }

    R_FixSharedVertexLodError();

    ri.Printf(PRINT_ALL, "...loaded %d faces, %i meshes, %i trisurfs, %i flares\n", numFaces, numMeshes,
              numTriSurfs, numFlares);
}

/* ---- models, nodes and leaves ------------------------------------------------ */

static void R_LoadSubmodels(const loadedLump_t *l)
{
    const dmodel_t *in = (const dmodel_t *)l->data;
    bmodel_t *out;
    int i, j, count;

    if ((unsigned int)l->length % sizeof(*in))
        ri.Error(ERR_DROP, "LoadMap: funny lump size in %s", s_worldData.name);
    count = (int)((unsigned int)l->length / sizeof(*in));

    s_worldData.bmodels = out = ri.Hunk_Alloc(count * (int)sizeof(*out));

    for (i = 0; i < count; i++, in++, out++) {
        model_t *model = R_AllocModel();

        model->type = MOD_BRUSH;
        model->bmodel = out;
        Com_sprintf(model->name, sizeof(model->name), "*%d", i);

        for (j = 0; j < 3; j++) {
            out->bounds[0][j] = LittleFloat(&in->mins[j]);
            out->bounds[1][j] = LittleFloat(&in->maxs[j]);
        }
        out->firstSurface = &WORLD_SURFACES[LittleLong(in->firstSurface)];
        out->numSurfaces = LittleLong(in->numSurfaces);
    }
}

static void __cdecl R_SetParent(mnode_t *node, mnode_t *parent)
{
    node->parent = parent;
    if (node->contents != CONTENTS_NODE)
        return;
    R_SetParent(((mnode_t *)(node->children[0])), node);
    R_SetParent(((mnode_t *)(node->children[1])), node);
}

static void R_LoadNodesAndLeafs(const loadedLump_t *nodeLump, const loadedLump_t *leafLump)
{
    int i, j, p;
    const dnode_t *in = (const dnode_t *)nodeLump->data;
    const dleaf_t *inLeaf;
    mnode_t *out;
    int numNodes, numLeafs;

    if ((unsigned int)nodeLump->length % sizeof(dnode_t) || (unsigned int)leafLump->length % sizeof(dleaf_t))
        ri.Error(ERR_DROP, "LoadMap: funny lump size in %s", s_worldData.name);
    numNodes = (int)((unsigned int)nodeLump->length / sizeof(dnode_t));
    numLeafs = (int)((unsigned int)leafLump->length / sizeof(dleaf_t));

    out = ri.Hunk_Alloc((numNodes + numLeafs) * (int)sizeof(*out));

    s_worldData.nodes = out;
    s_worldData.numnodes = numNodes + numLeafs;
    s_worldData.numDecisionNodes = numNodes;

    /* load nodes */
    for (i = 0; i < numNodes; i++, in++, out++) {
        for (j = 0; j < 3; j++) {
            out->mins[j] = (float)LittleLong(in->mins[j]);
            out->maxs[j] = (float)LittleLong(in->maxs[j]);
        }

        p = LittleLong(in->planeNum);
        out->plane = &WORLD_PLANES[p];

        out->contents = CONTENTS_NODE;   /* differentiate from leafs */

        for (j = 0; j < 2; j++) {
            p = LittleLong(in->children[j]);
            if (p >= 0)
                out->children[j] = &WORLD_NODES[p];
            else
                out->children[j] = &WORLD_NODES[numNodes + (-1 - p)];
        }
    }

    /* load leafs */
    inLeaf = (const dleaf_t *)leafLump->data;
    for (i = 0; i < numLeafs; i++, inLeaf++, out++) {
        for (j = 0; j < 3; j++) {
            out->mins[j] = (float)LittleLong(inLeaf->mins[j]);
            out->maxs[j] = (float)LittleLong(inLeaf->maxs[j]);
        }

        out->cluster = LittleLong(inLeaf->cluster);
        out->area = LittleLong(inLeaf->area);

        if (out->cluster >= s_worldData.numClusters)
            s_worldData.numClusters = out->cluster + 1;

        out->markSurfaces = s_worldData.marksurfaces + LittleLong(inLeaf->firstLeafSurface);
        out->numMarkSurfaces = LittleLong(inLeaf->numLeafSurfaces);
    }

    /* chain decendants */
    R_SetParent(WORLD_NODES, NULL);
}

/* ---- shaders, marks, planes and fogs ------------------------------------------- */

static void R_LoadShaders(const loadedLump_t *l)
{
    int i, count;
    const dshader_t *in = (const dshader_t *)l->data;
    dshader_t *out;

    if ((unsigned int)l->length % sizeof(*in))
        ri.Error(ERR_DROP, "LoadMap: funny lump size in %s", s_worldData.name);
    count = (int)((unsigned int)l->length / sizeof(*in));
    out = ri.Hunk_Alloc(count * (int)sizeof(*out));

    s_worldData.shaders = out;
    s_worldData.numShaders = count;

    memcpy(out, in, count * sizeof(*out));

    if (bigendian)
        for (i = 0; i < count; i++) {
            out[i].surfaceFlags = LittleLong(out[i].surfaceFlags);
            out[i].contentFlags = LittleLong(out[i].contentFlags);
            out[i].subdivisions = LittleLong(out[i].subdivisions);
        }
}

static void R_LoadMarksurfaces(const loadedLump_t *l)
{
    int i, j, count;
    const int *in = (const int *)l->data;
    msurface_t **out;

    if (l->length & 3)
        ri.Error(ERR_DROP, "LoadMap: funny lump size in %s", s_worldData.name);
    count = (int)((unsigned int)l->length >> 2);
    out = ri.Hunk_Alloc(count * (int)sizeof(*out));

    s_worldData.marksurfaces = out;
    s_worldData.nummarksurfaces = count;

    for (i = 0; i < count; i++) {
        j = LittleLong(in[i]);
        out[i] = &WORLD_SURFACES[j];
    }
}

static void R_LoadPlanes(const loadedLump_t *l)
{
    int i, j;
    cplane_t *out;
    const dplane_t *in = (const dplane_t *)l->data;
    int count;
    int bits;

    if (l->length & (sizeof(*in) - 1))
        ri.Error(ERR_DROP, "LoadMap: funny lump size in %s", s_worldData.name);
    count = (int)((unsigned int)l->length / sizeof(*in));
    out = ri.Hunk_Alloc(count * 2 * (int)sizeof(*out));

    s_worldData.planes = out;
    s_worldData.numplanes = count;

    for (i = 0; i < count; i++, in++, out++) {
        bits = 0;
        for (j = 0; j < 3; j++) {
            out->normal[j] = LittleFloat(&in->normal[j]);
            if (out->normal[j] < 0)
                bits |= 1 << j;
        }

        out->dist = LittleFloat(&in->dist);
        out->type = (uint8_t)PlaneTypeForNormal(out->normal);
        out->signbits = (uint8_t)bits;
    }
}

static void R_LoadFogs(const loadedLump_t *l, const loadedLump_t *brushesLump, const loadedLump_t *sidesLump)
{
    int i;
    fog_t *out;
    const dfog_t *fogs = (const dfog_t *)l->data;
    const dbrush_t *brushes, *brush;
    const dbrushside_t *sides;
    int count, brushesCount, sidesCount;
    int sideNum, planeNum, firstSide;
    shader_t *shader;
    const fogParms_t *parms;
    float d;

    if ((unsigned int)l->length % sizeof(*fogs))
        ri.Error(ERR_DROP, "LoadMap: funny lump size in %s", s_worldData.name);
    count = (int)((unsigned int)l->length / sizeof(*fogs));

    /* create fog strucutres for them */
    s_worldData.numfogs = count + 1;
    s_worldData.fogs = ri.Hunk_Alloc(s_worldData.numfogs * (int)sizeof(*out));
    out = ((fog_t *)(s_worldData.fogs)) + 1;

    if (!count)
        return;

    brushes = (const dbrush_t *)brushesLump->data;
    if ((unsigned int)brushesLump->length % sizeof(*brushes))
        ri.Error(ERR_DROP, "LoadMap: funny lump size in %s", s_worldData.name);
    brushesCount = (int)((unsigned int)brushesLump->length / sizeof(*brushes));

    sides = (const dbrushside_t *)sidesLump->data;
    if (sidesLump->length & (sizeof(*sides) - 1))
        ri.Error(ERR_DROP, "LoadMap: funny lump size in %s", s_worldData.name);
    sidesCount = (int)((unsigned int)sidesLump->length / sizeof(*sides));

    for (i = 0; i < count; i++, fogs++, out++) {
        out->originalBrushNumber = LittleLong(fogs->brushNum);

        if ((unsigned int)out->originalBrushNumber >= (unsigned int)brushesCount)
            ri.Error(ERR_DROP, "fog brushNumber out of range");
        brush = brushes + out->originalBrushNumber;

        firstSide = LittleLong(brush->firstSide);

        if ((unsigned int)firstSide > (unsigned int)(sidesCount - 6))
            ri.Error(ERR_DROP, "fog brush sideNumber out of range");

        /* brushes are always sorted with the axial sides first */
        sideNum = firstSide + 0;
        planeNum = LittleLong(sides[sideNum].planeNum);
        out->bounds[0][0] = -WORLD_PLANES[planeNum].dist;

        sideNum = firstSide + 1;
        planeNum = LittleLong(sides[sideNum].planeNum);
        out->bounds[1][0] = WORLD_PLANES[planeNum].dist;

        sideNum = firstSide + 2;
        planeNum = LittleLong(sides[sideNum].planeNum);
        out->bounds[0][1] = -WORLD_PLANES[planeNum].dist;

        sideNum = firstSide + 3;
        planeNum = LittleLong(sides[sideNum].planeNum);
        out->bounds[1][1] = WORLD_PLANES[planeNum].dist;

        sideNum = firstSide + 4;
        planeNum = LittleLong(sides[sideNum].planeNum);
        out->bounds[0][2] = -WORLD_PLANES[planeNum].dist;

        sideNum = firstSide + 5;
        planeNum = LittleLong(sides[sideNum].planeNum);
        out->bounds[1][2] = WORLD_PLANES[planeNum].dist;

        /* get information from the shader for fog parameters */
        shader = R_FindShader(fogs->shader, LIGHTMAP_NONE, 1, 1, 1);
        parms = (const fogParms_t *)shader->fogParms;

        out->parms = *parms;

        out->colorInt = ColorBytes4((float)((double)parms->color[0] * tr.identityLight),
                                    (float)((double)parms->color[1] * tr.identityLight),
                                    (float)((double)parms->color[2] * tr.identityLight), 1.0f);

        d = parms->depthForOpaque < 1 ? 1 : parms->depthForOpaque;
        out->tcScale = (float)(1.0 / ((double)d * 8));

        /* set the gradient vector */
        sideNum = LittleLong(fogs->visibleSide);

        if (sideNum == -1) {
            out->hasSurface = 0;
        } else {
            out->hasSurface = 1;
            planeNum = LittleLong(sides[firstSide + sideNum].planeNum);
            out->surface[0] = (float)((double)vec3_origin[0] - WORLD_PLANES[planeNum].normal[0]);
            out->surface[1] = (float)((double)vec3_origin[1] - WORLD_PLANES[planeNum].normal[1]);
            out->surface[2] = (float)((double)vec3_origin[2] - WORLD_PLANES[planeNum].normal[2]);
            out->surface[3] = -WORLD_PLANES[planeNum].dist;
        }
    }
}

/* ---- light grid -------------------------------------------------------------- */

void __cdecl R_LoadLightGrid(const loadedLump_t *l)
{
    int i;
    float maxs[3];
    int numGridPoints;
    world_t *w = &s_worldData;
    const bmodel_t *model = ((bmodel_t *)(w->bmodels));
    unsigned char *data;

    /* Alice: a fixed 192 x 192 x 320 grid */
    w->lightGridSize[0] = 192;
    w->lightGridSize[1] = 192;
    w->lightGridSize[2] = 320;
    w->lightGridInverseSize[0] = 1.0f / 192;
    w->lightGridInverseSize[1] = 1.0f / 192;
    w->lightGridInverseSize[2] = 1.0f / 320;

    for (i = 0; i < 3; i++) {
        w->lightGridOrigin[i] = (float)(ceil((double)model->bounds[0][i] / w->lightGridSize[i]) * w->lightGridSize[i]);
        maxs[i] = (float)(floor((double)model->bounds[1][i] / w->lightGridSize[i]) * w->lightGridSize[i]);
        w->lightGridBounds[i] = (int)(((double)maxs[i] - w->lightGridOrigin[i]) / w->lightGridSize[i] + 1.0);
    }

    numGridPoints = w->lightGridBounds[0] * w->lightGridBounds[1] * w->lightGridBounds[2];

    if (l->length != numGridPoints * 8) {
        ri.Printf(PRINT_DEVELOPER_2, "WARNING: light grid mismatch\n");
        w->lightGridData = 0;
        return;
    }

    data = ri.Hunk_Alloc(l->length);
    w->lightGridData = data;
    memcpy(data, l->data, l->length);

    /* deal with overbright bits */
    for (i = 0; i < numGridPoints; i++) {
        R_ColorShiftLightingBytes(&data[i * 8], &data[i * 8]);
        R_ColorShiftLightingBytes(&data[i * 8 + 3], &data[i * 8 + 3]);
    }
}

/* ---- loading ------------------------------------------------------------------- */

void __cdecl R_LoadLump(fileHandle_t f, const lump_t *l, loadedLump_t *out)
{
    out->data = NULL;
    out->length = l->filelen;
    if (!l->filelen)
        return;

    out->data = ri.Hunk_AllocateTempMemory(l->filelen);
    if (ri.FS_Seek(f, l->fileofs, FS_SEEK_SET))
        Com_Error(ERR_DROP, "CM_LoadLump: Error seeking to lump.");
    ri.FS_Read(out->data, l->filelen, f);
}

void __cdecl R_FreeLump(loadedLump_t *l)
{
    if (l->data) {
        ri.Hunk_FreeTempMemory(l->data);
        l->data = NULL;
        l->length = 0;
    }
}

/* Called directly from cgame. */
void __cdecl RE_LoadWorldMap(const char *name)
{
    int i;
    dheader_t header;
    fileHandle_t f;
    loadedLump_t a, b, c;

    UI_SetLoadingStage(7);
    CL_UpdateLoadingScreen();

    tr.sunDirection[0] = 0.45f;
    tr.sunDirection[1] = 0.3f;
    tr.sunDirection[2] = 0.9f;
    VectorNormalize(tr.sunDirection);

    tr.worldMapLoaded = 1;

    if (ri.FS_FOpenFileRead(name, &f, 1, 1) <= 0)
        ri.Error(ERR_DROP, "RE_LoadWorldMap: %s not found", name);
    ri.FS_Read(&header, sizeof(header), f);
    if (bigendian)
        for (i = 0; i < (int)(sizeof(dheader_t) / 4); i++)
            ((int *)&header)[i] = LittleLong(((int *)&header)[i]);

    /* clear tr.world so if the level fails to load, the next try will not
     * look at the partially loaded version */
    tr.world = 0;

    memset(&s_worldData, 0, sizeof(s_worldData));
    Q_strncpyz(s_worldData.name, name, sizeof(s_worldData.name));

    Q_strncpyz(s_worldData.baseName, COM_SkipPath(s_worldData.name), sizeof(s_worldData.name));
    COM_StripExtension(s_worldData.baseName, s_worldData.baseName);

    c_gridVerts = 0;
    tr.refdef.numDrawSurfs = 0;
    tr.numLightmaps = 0;

    if (header.version != BSP_VERSION_ALICE && header.version != BSP_VERSION_FAKK2)
        ri.Error(ERR_DROP, "RE_LoadWorldMap: %s has wrong version number (%i should be %i or %i)", name,
                 header.version, BSP_VERSION_FAKK2, BSP_VERSION_ALICE);

    /* load into heap; each lump is read into temporary memory and freed
     * after use */
    R_LoadLump(f, &header.lumps[LUMP_SHADERS], &a);
    R_LoadShaders(&a);
    R_FreeLump(&a);
    CL_UpdateLoadingScreen();

    R_LoadLump(f, &header.lumps[LUMP_PLANES], &a);
    R_LoadPlanes(&a);
    R_FreeLump(&a);
    CL_UpdateLoadingScreen();

    R_LoadLump(f, &header.lumps[LUMP_LIGHTMAPS], &a);
    R_LoadLightmaps(&a);
    R_FreeLump(&a);
    CL_UpdateLoadingScreen();

    R_LoadLump(f, &header.lumps[LUMP_SURFACES], &a);
    CL_UpdateLoadingScreen();
    R_LoadLump(f, &header.lumps[LUMP_DRAWVERTS], &b);
    CL_UpdateLoadingScreen();
    R_LoadLump(f, &header.lumps[LUMP_DRAWINDEXES], &c);
    CL_UpdateLoadingScreen();
    R_LoadSurfaces(&a, &b, &c);
    R_FreeLump(&c);
    R_FreeLump(&b);
    R_FreeLump(&a);
    CL_UpdateLoadingScreen();

    R_LoadLump(f, &header.lumps[LUMP_LEAFSURFACES], &a);
    R_LoadMarksurfaces(&a);
    R_FreeLump(&a);
    CL_UpdateLoadingScreen();

    R_LoadLump(f, &header.lumps[LUMP_LEAFS], &b);
    R_LoadLump(f, &header.lumps[LUMP_NODES], &a);
    R_LoadNodesAndLeafs(&a, &b);
    R_FreeLump(&a);
    R_FreeLump(&b);
    CL_UpdateLoadingScreen();

    R_LoadLump(f, &header.lumps[LUMP_BRUSHSIDES], &c);
    R_LoadLump(f, &header.lumps[LUMP_BRUSHES], &b);
    R_LoadLump(f, &header.lumps[LUMP_FOGS], &a);
    R_LoadFogs(&a, &b, &c);
    R_FreeLump(&a);
    R_FreeLump(&b);
    R_FreeLump(&c);
    CL_UpdateLoadingScreen();

    R_LoadLump(f, &header.lumps[LUMP_MODELS], &a);
    R_LoadSubmodels(&a);
    R_FreeLump(&a);
    CL_UpdateLoadingScreen();

    R_LoadLump(f, &header.lumps[LUMP_VISIBILITY], &a);
    R_LoadVisibility(&a);
    R_FreeLump(&a);
    CL_UpdateLoadingScreen();

    R_LoadLump(f, &header.lumps[LUMP_LIGHTGRID], &a);
    R_LoadLightGrid(&a);
    R_FreeLump(&a);
    CL_UpdateLoadingScreen();

    R_LoadLump(f, &header.lumps[LUMP_SPHERELIGHTS], &a);
    R_LoadSphereLightsForVersion(&a, header.version);
    R_FreeLump(&a);
    CL_UpdateLoadingScreen();

    R_LoadLump(f, &header.lumps[LUMP_SPHERELIGHTVIS], &a);
    R_LoadSphereLightVis(&a);
    R_FreeLump(&a);
    CL_UpdateLoadingScreen();

    tr.world = &s_worldData;

    R_Sphere_InitLights();

    ri.FS_FCloseFile(f);

    UI_SetLoadingStage(8);
    CL_UpdateLoadingScreen();
}
