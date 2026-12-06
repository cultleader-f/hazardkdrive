/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

/* tr_surface.c: the back-end surface tessellators and rb_surfaceTable. */
#include <stdint.h>
#include <stddef.h>
#include <math.h>
#include "tr_local.h"
#include "../qcommon/qfiles.h"

#define SHADER ((shader_t *)(tess.shader))
#define ENTITY ((trRefEntity_t *)(backEnd.currentEntity))

#undef SHADER_MAX_VERTEXES
#undef SHADER_MAX_INDEXES
enum
{
    SHADER_MAX_VERTEXES = TESS_MAX_VERTICES,
    SHADER_MAX_INDEXES = TESS_MAX_INDICES
};
enum
{
    MAX_GRID_SIZE = 65,
    MAX_TRIANGLE_VERTS = 4800
};
/* surfaceFlags that drop the batch's dlights (SURF_SKY and 0x800000). */
enum
{
    SURF_NO_DLIGHTS = 0x800004
};

#define RB_CHECKOVERFLOW(v, i) \
    if (tess.numVertices + (v) >= SHADER_MAX_VERTEXES || tess.numIndices + (i) >= SHADER_MAX_INDEXES) \
        RB_CheckOverflow(v, i)

/* Alice copies normals when the shader asks for them, when it uses sphere
 * lighting, or when the scene has dynamic lights. */
static int SurfaceNeedsNormals(void)
{
    const shader_t *shader = SHADER;
    return shader->needsNormal || shader->needsSphereLighting || tr.refdef.num_dlights;
}

/* Alice clears the batch's dlights for some shaders. */
static void AddDlightBits(uint32_t dlightBits)
{
    tess.dlightBits |= dlightBits;
    if (SHADER->surfaceFlags & SURF_NO_DLIGHTS)
        tess.dlightBits = 0;
}

void __cdecl RB_CheckOverflow(int verts, int indexes)
{
    if (tess.numVertices + verts < SHADER_MAX_VERTEXES && tess.numIndices + indexes < SHADER_MAX_INDEXES)
        return;

    RB_EndSurface();

    if (verts >= SHADER_MAX_VERTEXES)
        ri.Error(ERR_DROP, "RB_CheckOverflow: verts > MAX (%d > %d)", verts, SHADER_MAX_VERTEXES);
    if (indexes >= SHADER_MAX_INDEXES)
        ri.Error(ERR_DROP, "RB_CheckOverflow: indices > MAX (%d > %d)", indexes, SHADER_MAX_INDEXES);

    RB_BeginSurface(((void *)(tess.shader)), tess.fogNum);
}

void __cdecl RB_AddQuadStampExt(const float *origin, const float *left, const float *up, const unsigned char *color,
                                float s1, float t1, float s2, float t2)
{
    float normal[3];
    int ndx, i;

    RB_CHECKOVERFLOW(4, 6);

    ndx = tess.numVertices;

    /* triangle indexes for a simple quad */
    tess.indices[tess.numIndices] = ndx;
    tess.indices[tess.numIndices + 1] = ndx + 1;
    tess.indices[tess.numIndices + 2] = ndx + 3;
    tess.indices[tess.numIndices + 3] = ndx + 3;
    tess.indices[tess.numIndices + 4] = ndx + 1;
    tess.indices[tess.numIndices + 5] = ndx + 2;

    for (i = 0; i < 3; i++) {
        tess.positions[ndx][i] = (float)(((double)left[i] + origin[i]) + up[i]);
        tess.positions[ndx + 1][i] = (float)(((double)origin[i] - left[i]) + up[i]);
        tess.positions[ndx + 2][i] = (float)(((double)origin[i] - left[i]) - up[i]);
        tess.positions[ndx + 3][i] = (float)(((double)left[i] + origin[i]) - up[i]);
    }

    /* constant normal all the way around */
    for (i = 0; i < 3; i++)
        normal[i] = vec3_origin[i] - backEnd.view.axis[0][i];
    for (i = 0; i < 3; i++)
        tess.normals[ndx][i] = tess.normals[ndx + 1][i] = tess.normals[ndx + 2][i] = tess.normals[ndx + 3][i] = normal[i];

    /* standard square texture coordinates */
    tess.texcoords[ndx][0] = tess.texcoords[ndx][2] = s1;
    tess.texcoords[ndx][1] = tess.texcoords[ndx][3] = t1;
    tess.texcoords[ndx + 1][0] = tess.texcoords[ndx + 1][2] = s2;
    tess.texcoords[ndx + 1][1] = tess.texcoords[ndx + 1][3] = t1;
    tess.texcoords[ndx + 2][0] = tess.texcoords[ndx + 2][2] = s2;
    tess.texcoords[ndx + 2][1] = tess.texcoords[ndx + 2][3] = t2;
    tess.texcoords[ndx + 3][0] = tess.texcoords[ndx + 3][2] = s1;
    tess.texcoords[ndx + 3][1] = tess.texcoords[ndx + 3][3] = t2;

    /* constant color all the way around */
    *(uint32_t *)tess.vertexColors[ndx] = *(uint32_t *)tess.vertexColors[ndx + 1] =
        *(uint32_t *)tess.vertexColors[ndx + 2] = *(uint32_t *)tess.vertexColors[ndx + 3] = *(const uint32_t *)color;

    tess.numVertices += 4;
    tess.numIndices += 6;
    tess.hasVertexColors = 1;
}

void __cdecl RB_AddQuadStamp(const float *origin, const float *left, const float *up, const unsigned char *color)
{
    RB_AddQuadStampExt(origin, left, up, color, 0, 0, 1, 1);
}

static void RB_SurfaceSprite(void)
{
    const trRefEntity_t *ent = ENTITY;
    float (*axis)[3] = backEnd.view.axis;
    float left[3], up[3], radius;
    int i;

    /* calculate the xyz locations for the four corners */
    radius = ent->e.radius;
    if (ent->e.rotation == 0) {
        for (i = 0; i < 3; i++) {
            left[i] = (float)((double)axis[1][i] * radius);
            up[i] = (float)((double)axis[2][i] * radius);
        }
    } else {
        float s, c, ang;
        double cr, sr, negsr;

        ang = (float)((double)ent->e.rotation * 3.141592653589793 / 180.0);
        s = (float)sin(ang);
        c = (float)cos(ang);
        cr = (double)c * radius;
        negsr = -(double)s * radius;
        sr = (double)radius * s;

        for (i = 0; i < 3; i++)
            left[i] = (float)(axis[1][i] * cr);
        for (i = 0; i < 3; i++)
            left[i] = (float)(axis[2][i] * negsr + left[i]);
        for (i = 0; i < 3; i++)
            up[i] = (float)(axis[2][i] * cr);
        for (i = 0; i < 3; i++)
            up[i] = (float)(axis[1][i] * sr + up[i]);
    }
    if (backEnd.view.isMirror) {
        for (i = 0; i < 3; i++)
            left[i] = vec3_origin[i] - left[i];
    }

    RB_AddQuadStamp(ent->e.origin, left, up, ent->e.shaderRGBA);
}

void __cdecl RB_SurfacePolychain(srfPoly_t *p)
{
    const polyVert_t *verts = ((const polyVert_t *)(p->verts));
    float normal[3];
    int i, numv;

    RB_CHECKOVERFLOW(p->numVerts, (p->numVerts - 2) * 3);

    /* Alice gives the polygon one normal, from its first three vertices. */
    if (SHADER->needsNormal && p->numVerts >= 3) {
        float a[3], b[3];
        for (i = 0; i < 3; i++) {
            a[i] = verts[0].xyz[i] - verts[2].xyz[i];
            b[i] = verts[0].xyz[i] - verts[1].xyz[i];
        }
        CrossProduct(a, b, normal);
        VectorNormalize(normal);
    } else {
        normal[0] = normal[1] = 0;
        normal[2] = 1;
    }

    /* fan triangles into the tess array */
    numv = tess.numVertices;
    for (i = 0; i < p->numVerts; i++) {
        tess.positions[numv][0] = verts[i].xyz[0];
        tess.positions[numv][1] = verts[i].xyz[1];
        tess.positions[numv][2] = verts[i].xyz[2];
        tess.normals[numv][0] = normal[0];
        tess.normals[numv][1] = normal[1];
        tess.normals[numv][2] = normal[2];
        tess.texcoords[numv][0] = verts[i].st[0];
        tess.texcoords[numv][1] = verts[i].st[1];
        *(uint32_t *)tess.vertexColors[numv] = *(const uint32_t *)verts[i].modulate;
        numv++;
    }

    /* generate fan indexes into the tess array */
    for (i = 0; i < p->numVerts - 2; i++) {
        tess.indices[tess.numIndices + 0] = tess.numVertices;
        tess.indices[tess.numIndices + 1] = tess.numVertices + i + 1;
        tess.indices[tess.numIndices + 2] = tess.numVertices + i + 2;
        tess.numIndices += 3;
    }

    tess.numVertices = numv;
    tess.hasVertexColors = 1;
}

/* Alice's triangle soups carry level of detail: R_CalcLod picks how many of
 * the vertices to keep, and each dropped vertex collapses to an earlier one
 * (alice_tr.h, drawVert_t). Triangles that collapse to a line are skipped. */
__declspec(noinline) void __cdecl RB_SurfaceTriangles(srfTriangles_t *srf)
{
    const drawVert_t *verts = ((const drawVert_t *)(srf->verts));
    const int32_t *indexes = ((const int32_t *)(srf->indexes));
    int collapse[MAX_TRIANGLE_VERTS];
    uint32_t dlightBits;
    float lod, minVerts;
    int i, numVerts, count, needsNormal;

    dlightBits = srf->dlightBits[backEnd.smpFrame];
    AddDlightBits(dlightBits);

    minVerts = verts[0].lightmap[1];
    lod = R_CalcLod(srf->localOrigin, (float)(srf->radius * 1.5), verts[1].lightmap[1], verts[2].lightmap[1]);
    numVerts = srf->numVerts;
    count = (int)((double)numVerts * lod);
    if (minVerts > (double)count) {
        count = (int)minVerts;
        if (count <= 0)
            return;
    }
    if (count > numVerts)
        count = numVerts;

    RB_CHECKOVERFLOW(count, srf->numIndexes);

    if (count == srf->numVerts) {
        for (i = 0; i < srf->numIndexes; i++)
            tess.indices[tess.numIndices + i] = indexes[i] + tess.numVertices;
        tess.numIndices += srf->numIndexes;
    } else {
        for (i = 0; i < count; i++)
            collapse[i] = i;
        for (; i < srf->numVerts; i++)
            collapse[i] = collapse[*(const int32_t *)&verts[i].lightmap[0]];
        for (i = 0; i < srf->numIndexes; i += 3) {
            int a = collapse[indexes[i]], b = collapse[indexes[i + 1]], c = collapse[indexes[i + 2]];
            if (a == b || b == c || c == a)
                continue;
            tess.indices[tess.numIndices] = tess.numVertices + a;
            tess.indices[tess.numIndices + 1] = tess.numVertices + b;
            tess.indices[tess.numIndices + 2] = tess.numVertices + c;
            tess.numIndices += 3;
        }
    }

    /* The lightmap fields hold the level of detail, so only st is copied. */
    needsNormal = SurfaceNeedsNormals();
    tess.hasVertexColors = 1;
    for (i = 0; i < count; i++) {
        const drawVert_t *dv = &verts[i];
        int n = tess.numVertices + i;
        tess.positions[n][0] = dv->xyz[0];
        tess.positions[n][1] = dv->xyz[1];
        tess.positions[n][2] = dv->xyz[2];
        if (needsNormal) {
            tess.normals[n][0] = dv->normal[0];
            tess.normals[n][1] = dv->normal[1];
            tess.normals[n][2] = dv->normal[2];
        }
        tess.texcoords[n][0] = dv->st[0];
        tess.texcoords[n][1] = dv->st[1];
        *(uint32_t *)tess.vertexColors[n] = *(const uint32_t *)dv->color;
    }

    /* Alice writes the dlight bits for every vertex, kept or not. */
    for (i = 0; i < srf->numVerts; i++)
        tess.vertexDlightBits[tess.numVertices + i] = dlightBits;

    tess.numVertices += count;
}

void __cdecl RB_SurfaceBeam(void)
{
#define NUM_BEAM_SEGS 6
    const refEntity_t *e = &ENTITY->e;
    float perpvec[3], direction[3], normalized_direction[3];
    float start_points[NUM_BEAM_SEGS][3], end_points[NUM_BEAM_SEGS][3];
    float oldorigin[3], origin[3];
    int i, j;

    for (i = 0; i < 3; i++) {
        oldorigin[i] = e->oldorigin[i];
        origin[i] = e->origin[i];
    }
    for (i = 0; i < 3; i++)
        normalized_direction[i] = direction[i] = oldorigin[i] - origin[i];

    if (VectorNormalize(normalized_direction) == 0)
        return;

    PerpendicularVector(perpvec, normalized_direction);
    for (i = 0; i < 3; i++)
        perpvec[i] = (float)(perpvec[i] * 4.0);

    for (i = 0; i < NUM_BEAM_SEGS; i++) {
        RotatePointAroundVector(start_points[i], normalized_direction, perpvec, (float)(i * 60.0));
        for (j = 0; j < 3; j++)
            end_points[i][j] = start_points[i][j] + direction[j];
    }

    GL_Bind(((void *)(tr.whiteImage)));
    GL_State(GLS_SRCBLEND_ONE_DSTBLEND_ONE);
    qglColor3f(1, 0, 0);
    qglBegin(GL_TRIANGLE_STRIP);
    for (i = 0; i <= NUM_BEAM_SEGS; i++) {
        qglVertex3fv(start_points[i % NUM_BEAM_SEGS]);
        qglVertex3fv(end_points[i % NUM_BEAM_SEGS]);
    }
    qglEnd();
}

static void DoRailCore(const float *start, const float *end, const float *up, float len, float spanWidth)
{
    const unsigned char *rgba = ENTITY->e.shaderRGBA;
    float spanWidth2, t;
    int vbase, i;

    t = (float)(len * 0.00390625);
    vbase = tess.numVertices;
    spanWidth2 = -spanWidth;

    for (i = 0; i < 3; i++)
        tess.positions[tess.numVertices][i] = (float)(up[i] * (double)spanWidth + start[i]);
    tess.texcoords[tess.numVertices][0] = 0;
    tess.texcoords[tess.numVertices][1] = 0;
    for (i = 0; i < 3; i++)
        tess.vertexColors[tess.numVertices][i] = (unsigned char)(int)(rgba[i] * 0.25);
    tess.numVertices++;

    for (i = 0; i < 3; i++)
        tess.positions[tess.numVertices][i] = (float)(up[i] * (double)spanWidth2 + start[i]);
    tess.texcoords[tess.numVertices][0] = 0;
    tess.texcoords[tess.numVertices][1] = 1;
    for (i = 0; i < 3; i++)
        tess.vertexColors[tess.numVertices][i] = rgba[i];
    tess.numVertices++;

    for (i = 0; i < 3; i++)
        tess.positions[tess.numVertices][i] = (float)(up[i] * (double)spanWidth + end[i]);
    tess.texcoords[tess.numVertices][0] = t;
    tess.texcoords[tess.numVertices][1] = 0;
    for (i = 0; i < 3; i++)
        tess.vertexColors[tess.numVertices][i] = rgba[i];
    tess.numVertices++;

    for (i = 0; i < 3; i++)
        tess.positions[tess.numVertices][i] = (float)(up[i] * (double)spanWidth2 + end[i]);
    tess.texcoords[tess.numVertices][0] = t;
    tess.texcoords[tess.numVertices][1] = 1;
    for (i = 0; i < 3; i++)
        tess.vertexColors[tess.numVertices][i] = rgba[i];
    tess.numVertices++;

    tess.indices[tess.numIndices++] = vbase;
    tess.indices[tess.numIndices++] = vbase + 1;
    tess.indices[tess.numIndices++] = vbase + 2;
    tess.indices[tess.numIndices++] = vbase + 2;
    tess.indices[tess.numIndices++] = vbase + 1;
    tess.indices[tess.numIndices++] = vbase + 3;
    tess.hasVertexColors = 1;
}

static void DoRailDiscs(int numSegs, const float *start, const float *dir, const float *right, const float *up)
{
    float pos[4][3], v[3], c, s, spanWidth;
    int i, j, deg;

    if (numSegs > 1)
        numSegs--;
    if (!numSegs)
        return;

    spanWidth = (float)r_railWidth->integer;
    for (i = 0, deg = 45; i < 4; i++, deg += 90) {
        double angle = (double)deg * 3.141592653589793 / 180.0;
        c = (float)cos(angle);
        s = (float)sin(angle);
        for (j = 0; j < 3; j++)
            v[j] = (float)(((double)right[j] * c + (double)up[j] * s) * 0.25 * spanWidth);
        for (j = 0; j < 3; j++)
            pos[i][j] = start[j] + v[j];
        if (numSegs > 1) {
            /* offset by 1 segment if we're doing a long distance shot */
            for (j = 0; j < 3; j++)
                pos[i][j] = pos[i][j] + dir[j];
        }
    }

    for (i = 0; i < numSegs; i++) {
        RB_CHECKOVERFLOW(4, 6);

        for (j = 0; j < 4; j++) {
            const unsigned char *rgba = ENTITY->e.shaderRGBA;
            int k;
            for (k = 0; k < 3; k++)
                tess.positions[tess.numVertices][k] = pos[j][k];
            tess.texcoords[tess.numVertices][0] = (float)(j < 2);
            tess.texcoords[tess.numVertices][1] = (float)(j && j != 3);
            for (k = 0; k < 3; k++)
                tess.vertexColors[tess.numVertices][k] = rgba[k];
            tess.hasVertexColors = 1;
            tess.numVertices++;

            for (k = 0; k < 3; k++)
                pos[j][k] = pos[j][k] + dir[k];
        }

        tess.indices[tess.numIndices++] = tess.numVertices - 4 + 0;
        tess.indices[tess.numIndices++] = tess.numVertices - 4 + 1;
        tess.indices[tess.numIndices++] = tess.numVertices - 4 + 3;
        tess.indices[tess.numIndices++] = tess.numVertices - 4 + 3;
        tess.indices[tess.numIndices++] = tess.numVertices - 4 + 1;
        tess.indices[tess.numIndices++] = tess.numVertices - 4 + 2;
    }
}

void __cdecl RB_SurfaceRailRings(void)
{
    const refEntity_t *e = &ENTITY->e;
    float vec[3], right[3], up[3], start[3], end[3];
    int numSegs, len, i;

    for (i = 0; i < 3; i++) {
        start[i] = e->oldorigin[i];
        end[i] = e->origin[i];
    }

    /* compute variables */
    for (i = 0; i < 3; i++)
        vec[i] = end[i] - start[i];
    len = (int)VectorNormalize(vec);
    MakeNormalVectors(vec, right, up);
    numSegs = (int)((double)len / r_railSegmentLength->value);
    if (numSegs <= 0)
        numSegs = 1;

    for (i = 0; i < 3; i++)
        vec[i] = vec[i] * r_railSegmentLength->value;

    DoRailDiscs(numSegs, start, vec, right, up);
}

/* The side vector of a rail or bolt, perpendicular to it and to the view. */
static void RailSideVector(const float *start, const float *end, float *right)
{
    float v1[3], v2[3];
    int i;

    for (i = 0; i < 3; i++)
        v1[i] = start[i] - backEnd.view.origin[i];
    VectorNormalize(v1);
    for (i = 0; i < 3; i++)
        v2[i] = end[i] - backEnd.view.origin[i];
    VectorNormalize(v2);
    CrossProduct(v1, v2, right);
    VectorNormalize(right);
}

void __cdecl RB_SurfaceRailCore(void)
{
    const refEntity_t *e = &ENTITY->e;
    float right[3], vec[3], start[3], end[3];
    int len, i;

    for (i = 0; i < 3; i++) {
        start[i] = e->oldorigin[i];
        end[i] = e->origin[i];
    }

    for (i = 0; i < 3; i++)
        vec[i] = end[i] - start[i];
    len = (int)VectorNormalize(vec);

    /* compute side vector */
    RailSideVector(start, end, right);

    DoRailCore(start, end, right, (float)len, (float)r_railCoreWidth->integer);
}

void __cdecl RB_SurfaceLightningBolt(void)
{
    const refEntity_t *e = &ENTITY->e;
    float right[3], vec[3], start[3], end[3];
    int len, i;

    for (i = 0; i < 3; i++) {
        end[i] = e->oldorigin[i];
        start[i] = e->origin[i];
    }

    /* compute variables */
    for (i = 0; i < 3; i++)
        vec[i] = end[i] - start[i];
    len = (int)VectorNormalize(vec);

    /* compute side vector */
    RailSideVector(start, end, right);

    for (i = 0; i < 4; i++) {
        float temp[3];

        DoRailCore(start, end, right, (float)len, 8.0f);
        RotatePointAroundVector(temp, vec, right, 45.0f);
        right[0] = temp[0];
        right[1] = temp[1];
        right[2] = temp[2];
    }
}

/* Decodes a lat/long MD3 normal. */
static void DecodeMd3Normal(short packed, float *out)
{
    unsigned lat = (((unsigned)(int)packed >> 8) & 0xff) * 4;
    unsigned lng = ((unsigned)packed & 0xff) * 4;

    /* decode X as cos( lat ) * sin( long )
     * decode Y as sin( lat ) * sin( long )
     * decode Z as cos( long ) */
    out[0] = tr.sinTable[(lat + FUNCTABLE_SIZE / 4) & FUNCTABLE_MASK] * tr.sinTable[lng];
    out[1] = tr.sinTable[lat] * tr.sinTable[lng];
    out[2] = tr.sinTable[(lng + FUNCTABLE_SIZE / 4) & FUNCTABLE_MASK];
}

static void LerpMeshVertexes(const md3Surface_t *surf, float backlerp)
{
    const trRefEntity_t *ent = ENTITY;
    const short *oldXyz, *newXyz, *oldNormals, *newNormals;
    float *outXyz, *outNormal;
    float oldXyzScale, newXyzScale, newNormalScale;
    int vertNum, numVerts;

    outXyz = tess.positions[tess.numVertices];
    outNormal = tess.normals[tess.numVertices];

    numVerts = surf->numVerts;
    newXyz = (const short *)((const unsigned char *)surf + surf->ofsXyzNormals) + (short)ent->e.frame * numVerts * 4;
    newNormals = newXyz + 3;

    newXyzScale = (float)((1.0 - backlerp) * 0.015625);
    newNormalScale = (float)(1.0 - backlerp);

    if (backlerp == 0) {
        /* just copy the vertexes */
        for (vertNum = 0; vertNum < numVerts; vertNum++, newXyz += 4, newNormals += 4, outXyz += 4, outNormal += 4) {
            outXyz[0] = (float)(newXyz[0] * (double)newXyzScale);
            outXyz[1] = (float)(newXyz[1] * (double)newXyzScale);
            outXyz[2] = (float)(newXyz[2] * (double)newXyzScale);
            DecodeMd3Normal(newNormals[0], outNormal);
        }
        return;
    }

    /* interpolate and copy the vertex and normal */
    oldXyz = (const short *)((const unsigned char *)surf + surf->ofsXyzNormals) + (short)ent->e.oldframe * numVerts * 4;
    oldNormals = oldXyz + 3;
    oldXyzScale = (float)(0.015625 * backlerp);

    for (vertNum = 0; vertNum < numVerts; vertNum++, oldXyz += 4, newXyz += 4, oldNormals += 4, newNormals += 4,
         outXyz += 4, outNormal += 4) {
        float uncompressedOldNormal[3], uncompressedNewNormal[3];
        int k;

        /* interpolate the xyz */
        for (k = 0; k < 3; k++)
            outXyz[k] = (float)(oldXyz[k] * (double)oldXyzScale + newXyz[k] * (double)newXyzScale);

        DecodeMd3Normal(newNormals[0], uncompressedNewNormal);
        DecodeMd3Normal(oldNormals[0], uncompressedOldNormal);
        for (k = 0; k < 3; k++)
            outNormal[k] = (float)((double)uncompressedNewNormal[k] * newNormalScale +
                                   (double)uncompressedOldNormal[k] * backlerp);

        /* Alice normalizes each vertex (id: VectorArrayNormalize afterwards). */
        VectorNormalize(outNormal);
    }
}

void __cdecl RB_SurfaceMesh(md3Surface_t *surface)
{
    const trRefEntity_t *ent = ENTITY;
    const int32_t *triangles;
    const float *texCoords;
    float backlerp;
    int j, indexes, Bob, Doug, numVerts;

    if (ent->e.oldframe == ent->e.frame)
        backlerp = 0;
    else
        backlerp = ent->e.backlerp;

    RB_CHECKOVERFLOW(surface->numVerts, surface->numTriangles * 3);

    LerpMeshVertexes(surface, backlerp);

    triangles = (const int32_t *)((const unsigned char *)surface + surface->ofsTriangles);
    indexes = surface->numTriangles * 3;
    Bob = tess.numIndices;
    Doug = tess.numVertices;
    for (j = 0; j < indexes; j++)
        tess.indices[Bob + j] = Doug + triangles[j];
    tess.numIndices += indexes;

    texCoords = (const float *)((const unsigned char *)surface + surface->ofsSt);

    numVerts = surface->numVerts;
    for (j = 0; j < numVerts; j++) {
        tess.texcoords[Doug + j][0] = texCoords[j * 2 + 0];
        tess.texcoords[Doug + j][1] = texCoords[j * 2 + 1];
    }

    tess.numVertices += surface->numVerts;
}

__declspec(noinline) void __cdecl RB_SurfaceFace(srfSurfaceFace_t *surf)
{
    const uint32_t *indices;
    int32_t *tessIndexes;
    const float *v;
    uint32_t dlightBits;
    int i, ndx, Bob, numPoints;

    RB_CHECKOVERFLOW(surf->numPoints, surf->numIndices);

    dlightBits = surf->dlightBits[backEnd.smpFrame];
    AddDlightBits(dlightBits);

    indices = (const uint32_t *)((const unsigned char *)surf + surf->ofsIndices);

    Bob = tess.numVertices;
    tessIndexes = tess.indices + tess.numIndices;
    for (i = surf->numIndices - 1; i >= 0; i--)
        tessIndexes[i] = (int32_t)(indices[i] + Bob);

    tess.numIndices += surf->numIndices;

    numPoints = surf->numPoints;

    if (SurfaceNeedsNormals()) {
        const float *normal = surf->plane.normal;
        for (i = 0, ndx = tess.numVertices; i < numPoints; i++, ndx++) {
            tess.normals[ndx][0] = normal[0];
            tess.normals[ndx][1] = normal[1];
            tess.normals[ndx][2] = normal[2];
        }
    }

    for (i = 0, v = surf->points[0], ndx = tess.numVertices; i < numPoints; i++, v += 8, ndx++) {
        tess.positions[ndx][0] = v[0];
        tess.positions[ndx][1] = v[1];
        tess.positions[ndx][2] = v[2];
        tess.texcoords[ndx][0] = v[3];
        tess.texcoords[ndx][1] = v[4];
        tess.texcoords[ndx][2] = v[5];
        tess.texcoords[ndx][3] = v[6];
        *(uint32_t *)tess.vertexColors[ndx] = *(const uint32_t *)&v[7];
        tess.vertexDlightBits[ndx] = dlightBits;
    }

    tess.numVertices += surf->numPoints;
}

/* Alice has no negative r_lodCurveError guard, and sums the view-axis dot
 * product as y, x, z. */
static float LodErrorForVolume(const float *local, float radius)
{
    const backEndState_t *be = &backEnd;
    float world[3], d;
    int i;

    for (i = 0; i < 3; i++)
        world[i] = (float)((((double)local[0] * be->orAxis[0][i] + (double)be->orAxis[1][i] * local[1]) +
                            (double)be->orAxis[2][i] * local[2]) + be->orOrigin[i]);
    for (i = 0; i < 3; i++)
        world[i] = world[i] - be->view.origin[i];

    d = (float)(((double)be->view.axis[0][1] * world[1] + (double)be->view.axis[0][0] * world[0]) +
                (double)be->view.axis[0][2] * world[2]);
    if (d < 0)
        d = -d;
    d = d - radius;
    if (d < 1)
        d = 1;

    return r_lodCurveError->value / d;
}

/* Just copy the grid of points and triangulate. */
__declspec(noinline) void __cdecl RB_SurfaceGrid(srfGridMesh_t *cv)
{
    const float *widthLodError = ((const float *)(cv->widthLodError));
    const float *heightLodError = ((const float *)(cv->heightLodError));
    int widthTable[MAX_GRID_SIZE], heightTable[MAX_GRID_SIZE];
    uint32_t dlightBits;
    float lodError;
    int i, j, rows, irows, vrows, used, lodWidth, lodHeight, numVertexes, needsNormal;

    dlightBits = cv->dlightBits[backEnd.smpFrame];
    AddDlightBits(dlightBits);

    /* determine the allowable discrepance */
    lodError = LodErrorForVolume(cv->lodOrigin, cv->lodRadius);

    /* determine which rows and columns of the subdivision we are actually going to use */
    widthTable[0] = 0;
    lodWidth = 1;
    for (i = 1; i < cv->width - 1; i++) {
        if (widthLodError[i] <= lodError) {
            widthTable[lodWidth] = i;
            lodWidth++;
        }
    }
    widthTable[lodWidth] = cv->width - 1;
    lodWidth++;

    heightTable[0] = 0;
    lodHeight = 1;
    for (i = 1; i < cv->height - 1; i++) {
        if (heightLodError[i] <= lodError) {
            heightTable[lodHeight] = i;
            lodHeight++;
        }
    }
    heightTable[lodHeight] = cv->height - 1;
    lodHeight++;

    /* very large grids may have more points or indexes than can be fit in the
     * tess structure, so we may have to issue it in multiple passes */
    used = 0;
    while (used < lodHeight - 1) {
        float *xyz, *normal, *texCoords;
        unsigned char *color;
        uint32_t *vDlightBits;

        /* see how many rows of both verts and indexes we can add without overflowing */
        for (;;) {
            vrows = (SHADER_MAX_VERTEXES - tess.numVertices) / lodWidth;
            irows = (SHADER_MAX_INDEXES - tess.numIndices) / (lodWidth * 6);

            /* if we don't have enough space for at least one strip, flush the buffer */
            if (vrows < 2 || irows < 1) {
                RB_EndSurface();
                RB_BeginSurface(((void *)(tess.shader)), tess.fogNum);
            } else {
                break;
            }
        }

        rows = irows;
        if (vrows < irows + 1)
            rows = vrows - 1;
        if (used + rows > lodHeight)
            rows = lodHeight - used;

        numVertexes = tess.numVertices;

        xyz = tess.positions[numVertexes];
        normal = tess.normals[numVertexes];
        texCoords = tess.texcoords[numVertexes];
        color = tess.vertexColors[numVertexes];
        vDlightBits = &tess.vertexDlightBits[numVertexes];
        needsNormal = SurfaceNeedsNormals();

        for (i = 0; i < rows; i++) {
            for (j = 0; j < lodWidth; j++) {
                const drawVert_t *dv = cv->verts + heightTable[used + i] * cv->width + widthTable[j];

                xyz[0] = dv->xyz[0];
                xyz[1] = dv->xyz[1];
                xyz[2] = dv->xyz[2];
                texCoords[0] = dv->st[0];
                texCoords[1] = dv->st[1];
                texCoords[2] = dv->lightmap[0];
                texCoords[3] = dv->lightmap[1];
                if (needsNormal) {
                    normal[0] = dv->normal[0];
                    normal[1] = dv->normal[1];
                    normal[2] = dv->normal[2];
                }
                *(uint32_t *)color = *(const uint32_t *)dv->color;
                *vDlightBits++ = dlightBits;
                xyz += 4;
                normal += 4;
                texCoords += 4;
                color += 4;
            }
        }

        /* add the indexes */
        {
            int numIndexes = tess.numIndices;
            int w = lodWidth - 1, h = rows - 1;

            for (i = 0; i < h; i++) {
                for (j = 0; j < w; j++) {
                    /* vertex order to be reckognized as tristrips */
                    int v1 = numVertexes + i * lodWidth + j + 1;
                    int v2 = v1 - 1;
                    int v3 = v2 + lodWidth;
                    int v4 = v3 + 1;

                    tess.indices[numIndexes] = v2;
                    tess.indices[numIndexes + 1] = v3;
                    tess.indices[numIndexes + 2] = v1;
                    tess.indices[numIndexes + 3] = v1;
                    tess.indices[numIndexes + 4] = v3;
                    tess.indices[numIndexes + 5] = v4;
                    numIndexes += 6;
                }
            }

            tess.numIndices = numIndexes;
        }

        tess.numVertices += rows * lodWidth;

        used += rows - 1;
    }
}

/* Draws x/y/z lines from the origin for orientation debugging. */
void __cdecl RB_SurfaceAxis(void)
{
    GL_Bind(((void *)(tr.whiteImage)));
    qglLineWidth(3.0f);
    qglBegin(GL_LINES);
    qglColor3f(1, 0, 0);
    qglVertex3f(0, 0, 0);
    qglVertex3f(16.0f, 0, 0);
    qglColor3f(0, 1, 0);
    qglVertex3f(0, 0, 0);
    qglVertex3f(0, 16.0f, 0);
    qglColor3f(0, 0, 1);
    qglVertex3f(0, 0, 0);
    qglVertex3f(0, 0, 16.0f);
    qglEnd();
    qglLineWidth(1);
}

/* Entities that have a single procedurally generated surface. */
void __cdecl RB_SurfaceEntity(void *surfType)
{
    (void)surfType;
    switch (ENTITY->e.reType) {
    case RT_SPRITE:
        RB_SurfaceSprite();
        break;
    case RT_BEAM:
        RB_SurfaceBeam();
        break;
    case RT_RAIL_CORE:
        RB_SurfaceRailCore();
        break;
    case RT_RAIL_RINGS:
        RB_SurfaceRailRings();
        break;
    case RT_LIGHTNING:
        RB_SurfaceLightningBolt();
        break;
    default:
        RB_SurfaceAxis();
        break;
    }
}

void __cdecl RB_SurfaceBad(void *surfType)
{
    (void)surfType;
    ri.Printf(PRINT_ALL, "Bad surface tesselated.\n");
}

void __cdecl RB_SurfaceFlare(void *surf)
{
    (void)surf;
}

void __cdecl RB_SurfaceDisplayList(void *surf)
{
    /* all apropriate state must be set in RB_BeginSurface; srfDisplayList_t's listNum is at +4 */
    qglCallList(*(const uint32_t *)((const unsigned char *)surf + 4));
}

void __cdecl RB_SurfaceSkip(void *surf)
{
    (void)surf;
}

#pragma warning(push)
#pragma warning(disable : 4054 4113)
surface_function_t rb_surfaceTable[15] = {
    (surface_function_t)RB_SurfaceBad,         /* SF_BAD */
    (surface_function_t)RB_SurfaceSkip,        /* SF_SKIP */
    (surface_function_t)RB_SurfaceFace,        /* SF_FACE */
    (surface_function_t)RB_SurfaceGrid,        /* SF_GRID */
    (surface_function_t)RB_SurfaceTriangles,   /* SF_TRIANGLES */
    (surface_function_t)RB_SurfacePolychain,   /* SF_POLY */
    (surface_function_t)RB_SurfaceMesh,        /* SF_MD3 */
    (surface_function_t)RB_SurfaceAnim,        /* SF_MD4 */
    (surface_function_t)RB_SurfaceFlare,       /* SF_FLARE */
    (surface_function_t)RB_SurfaceEntity,      /* SF_ENTITY */
    (surface_function_t)RB_SurfaceDisplayList, /* SF_DISPLAY_LIST */
    (surface_function_t)RB_TikiMesh,           /* SF_TIKI_SKEL */
    (surface_function_t)RB_SkelMesh,           /* SF_SKEL */
    (surface_function_t)RB_DrawSwipeSurface,   /* SF_SWIPE */
    (surface_function_t)RB_DrawSprite,         /* SF_SPRITE */
};
#pragma warning(pop)
