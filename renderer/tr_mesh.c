/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

/* tr_mesh.c: MD3 and TIKI/SKL mesh submission. */
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "tr_local.h"
#include "../qcommon/qfiles.h"
#include "../qcommon/tiki.h"

static const md3Frame_t *Md3Frame(const md3Header_t *header, int frame)
{
    return (const md3Frame_t *)((const unsigned char *)header + header->ofsFrames) + frame;
}

/* The radius's projected size on screen, at most 1. */
static float ProjectRadius(float r, const float *location)
{
    const viewParmsPrefix_t *view = &tr.view.known;
    const float *pm = view->projectionMatrix;
    float c, dist, pr, p1, p2, projected1, projected3;
    const float p0 = 0;

    c = (float)((double)view->axis[0][0] * view->origin[0] + (double)view->axis[0][1] * view->origin[1] +
                (double)view->axis[0][2] * view->origin[2]);
    dist = (float)(((double)location[0] * view->axis[0][0] + (double)location[1] * view->axis[0][1] +
                    (double)location[2] * view->axis[0][2]) - c);
    if (dist <= 0)
        return 0;

    p1 = (float)fabs(r);   /* the fabs instruction: it also clears a NaN's sign */
    p2 = -dist;
    projected1 = (float)((((double)p0 * pm[1] + (double)p1 * pm[5]) + (double)p2 * pm[9]) + pm[13]);
    projected3 = (float)((((double)p0 * pm[3] + (double)p1 * pm[7]) + (double)p2 * pm[11]) + pm[15]);
    pr = projected1 / projected3;
    if (pr > 1.0f)
        pr = 1.0f;
    return pr;
}

static int R_CullModel(const md3Header_t *header, trRefEntity_t *ent)
{
    const md3Frame_t *newFrame = Md3Frame(header, (short)ent->e.frame);
    const md3Frame_t *oldFrame = Md3Frame(header, (short)ent->e.oldframe);
    float bounds[2][3];
    int i;

    /* cull bounding sphere ONLY if this is not an upscaled entity */
    if (!ent->e.nonNormalizedAxes) {
        if (ent->e.frame == ent->e.oldframe) {
            switch (R_CullLocalPointAndRadius(newFrame->localOrigin, newFrame->radius)) {
            case CULL_OUT:
                tr.pc.c_sphere_cull_md3_out++;
                return CULL_OUT;
            case CULL_IN:
                tr.pc.c_sphere_cull_md3_in++;
                return CULL_IN;
            case CULL_CLIP:
                tr.pc.c_sphere_cull_md3_clip++;
                break;
            }
        } else {
            int sphereCull, sphereCullB;

            sphereCull = R_CullLocalPointAndRadius(newFrame->localOrigin, newFrame->radius);
            if (newFrame == oldFrame)
                sphereCullB = sphereCull;
            else
                sphereCullB = R_CullLocalPointAndRadius(oldFrame->localOrigin, oldFrame->radius);

            if (sphereCull == sphereCullB) {
                if (sphereCull == CULL_OUT) {
                    tr.pc.c_sphere_cull_md3_out++;
                    return CULL_OUT;
                } else if (sphereCull == CULL_IN) {
                    tr.pc.c_sphere_cull_md3_in++;
                    return CULL_IN;
                } else {
                    tr.pc.c_sphere_cull_md3_clip++;
                }
            }
        }
    }

    /* calculate a bounding box in the current coordinate system */
    for (i = 0; i < 3; i++) {
        bounds[0][i] = oldFrame->bounds[0][i] < newFrame->bounds[0][i] ? oldFrame->bounds[0][i] : newFrame->bounds[0][i];
        bounds[1][i] = oldFrame->bounds[1][i] > newFrame->bounds[1][i] ? oldFrame->bounds[1][i] : newFrame->bounds[1][i];
    }

    switch (R_CullLocalBox((const float (*)[3])bounds)) {
    case CULL_IN:
        tr.pc.c_box_cull_md3_in++;
        return CULL_IN;
    case CULL_CLIP:
        tr.pc.c_box_cull_md3_clip++;
        return CULL_CLIP;
    default:
        tr.pc.c_box_cull_md3_out++;
        return CULL_OUT;
    }
}

static int R_ComputeLOD(trRefEntity_t *ent)
{
    const model_t *model = ((model_t *)(uintptr_t)(tr.currentModel));
    int lod;

    if (model->numLods < 2) {
        /* model has only 1 LOD level, skip computations and bias */
        lod = 0;
    } else {
        const md3Frame_t *frame = Md3Frame(((md3Header_t *)(uintptr_t)(model->md3[0])), (short)ent->e.frame);
        float radius, projectedRadius, flod, lodscale;

        radius = RadiusFromBounds(frame->bounds[0], frame->bounds[1]);
        projectedRadius = ProjectRadius(radius, ent->e.origin);
        if (projectedRadius != 0) {
            lodscale = r_lodscale->value;
            if (lodscale > 20)
                lodscale = 20;
            flod = (float)(1.0 - (double)projectedRadius * lodscale);
        } else {
            /* object intersects near view plane, e.g. view weapon */
            flod = 0;
        }

        flod = (float)((double)model->numLods * flod);
        lod = myftol(flod);
        if (lod < 0)
            lod = 0;
        else if (lod >= model->numLods)
            lod = model->numLods - 1;
    }

    lod += r_lodbias->integer;
    if (lod >= model->numLods)
        lod = model->numLods - 1;
    if (lod < 0)
        lod = 0;
    return lod;
}

static int R_ComputeFogNum(const md3Header_t *header, trRefEntity_t *ent)
{
    const world_t *world;
    const md3Frame_t *frame;
    float localOrigin[3];
    int i, j;

    if (tr.refdef.rdflags & RDF_NOWORLDMODEL)
        return 0;
    /* Alice: no fog while rendering the sky portal */
    if (tr.renderingSkyPortal)
        return 0;

    frame = Md3Frame(header, (short)ent->e.frame);
    localOrigin[0] = ent->e.origin[0] + frame->localOrigin[0];
    localOrigin[1] = ent->e.origin[1] + frame->localOrigin[1];
    localOrigin[2] = ent->e.origin[2] + frame->localOrigin[2];

    world = ((world_t *)(uintptr_t)(tr.world));
    for (i = 1; i < world->numfogs; i++) {
        const fog_t *fog = ((fog_t *)(uintptr_t)(world->fogs)) + i;
        for (j = 0; j < 3; j++) {
            if ((double)localOrigin[j] - frame->radius >= fog->bounds[1][j])
                break;
            if ((double)localOrigin[j] + frame->radius <= fog->bounds[0][j])
                break;
        }
        if (j == 3)
            return i;
    }
    return 0;
}

void __cdecl R_AddMD3Surfaces(trRefEntity_t *ent)
{
    const model_t *model = ((model_t *)(uintptr_t)(tr.currentModel));
    const md3Header_t *header;
    const md3Surface_t *surface;
    void *shader = NULL;
    int personalModel, lod, fogNum, i;

    /* don't add third_person objects if not in a portal */
    personalModel = (ent->e.renderfx & RF_THIRD_PERSON) && !tr.view.known.isPortal;

    if (ent->e.renderfx & RF_WRAP_FRAMES) {
        ent->e.frame = (unsigned short)((short)ent->e.frame % ((md3Header_t *)(uintptr_t)(model->md3[0]))->numFrames);
        ent->e.oldframe = (unsigned short)((short)ent->e.oldframe %
                                           ((md3Header_t *)(uintptr_t)(model->md3[0]))->numFrames);
    }

    /* Validate the frames so there is no chance of a crash. Alice checks only
     * the upper bound. */
    {
        const int numFrames = ((md3Header_t *)(uintptr_t)(model->md3[0]))->numFrames;
        if ((short)ent->e.frame >= numFrames || (short)ent->e.oldframe >= numFrames) {
            ri.Printf(PRINT_DEVELOPER, "R_AddMD3Surfaces: no such frame %d to %d for '%s'\n", (short)ent->e.oldframe,
                      (short)ent->e.frame, model->name);
            ent->e.frame = 0;
            ent->e.oldframe = 0;
        }
    }

    /* compute LOD */
    lod = R_ComputeLOD(ent);
    header = ((md3Header_t *)(uintptr_t)(model->md3[lod]));

    /* cull the entire model if merged bounding box of both frames is outside the view frustum */
    if (R_CullModel(header, ent) == CULL_OUT)
        return;

    /* set up lighting now that we know we aren't culled */
    if (r_shadows->integer > 1) {
        float lightOrigin[3];
        if (ent->e.renderfx & RF_LIGHTING_ORIGIN) {
            lightOrigin[0] = ent->e.lightingOrigin[0];
            lightOrigin[1] = ent->e.lightingOrigin[1];
            lightOrigin[2] = ent->e.lightingOrigin[2];
        } else {
            lightOrigin[0] = ent->e.origin[0];
            lightOrigin[1] = ent->e.origin[1];
            lightOrigin[2] = ent->e.origin[2];
        }
        R_SetupEntityLighting(&tr.refdef, ent, lightOrigin);
    }

    /* see if we are in a fog volume */
    fogNum = R_ComputeFogNum(header, ent);

    /* draw all surfaces */
    surface = (const md3Surface_t *)((const unsigned char *)header + header->ofsSurfaces);
    for (i = 0; i < header->numSurfaces; i++) {
        if (ent->e.customShader) {
            shader = R_GetShaderByHandle(ent->e.customShader);
        } else if (ent->e.customSkin > 0 && ent->e.customSkin < tr.numSkins) {
            const skin_t *skin = R_GetSkinByHandle(ent->e.customSkin);
            int j;

            /* match the surface name to something in the skin file */
            shader = ((void *)(uintptr_t)(tr.defaultShader));
            for (j = 0; j < skin->numSurfaces; j++) {
                const skinSurface_t *skinSurface = ((skinSurface_t *)(uintptr_t)(skin->surfaces[j]));
                if (!strcmp(skinSurface->name, surface->name)) {
                    shader = ((void *)(uintptr_t)(skinSurface->shader));
                    break;
                }
            }
        } else if (surface->numShaders <= 0) {
            shader = ((void *)(uintptr_t)(tr.defaultShader));
        } else {
            const md3Shader_t *md3Shader =
                (const md3Shader_t *)((const unsigned char *)surface + surface->ofsShaders) +
                ent->e.skinNum % surface->numShaders;
            shader = ((void *)(uintptr_t)(tr.shaders[md3Shader->shaderIndex]));
        }

        /* we will add shadows even if the main object isn't visible in the view */

        /* stencil shadows can't do personal models unless I polyhedron clip */
        if (!personalModel && r_shadows->integer == 2 && fogNum == 0 && !(ent->e.renderfx & RF_DEPTHHACK) &&
            (ent->e.renderfx & RF_SHADOW) && (ent->e.renderfx & RF_SHADOW_PRECISE) &&
            ((const shader_t *)shader)->sort == 4.0f) {
            R_AddDrawSurf((void *)surface, ((void *)(uintptr_t)(tr.shadowShader)), 0, 0);
        }

        /* projection shadows work fine with personal models */
        if (r_shadows->integer == 3 && fogNum == 0 && (ent->e.renderfx & RF_SHADOW_PLANE) &&
            (ent->e.renderfx & RF_SHADOW_PRECISE) && ((const shader_t *)shader)->sort == 4.0f) {
            R_AddDrawSurf((void *)surface, ((void *)(uintptr_t)(tr.projectionShadowShader)), 0, 0);
        }

        /* don't add third_person objects if not viewing through a portal */
        if (!personalModel)
            R_AddDrawSurf((void *)surface, shader, fogNum, 0);

        surface = (const md3Surface_t *)((const unsigned char *)surface + surface->ofsEnd);
    }
}

/* Alice's level-of-detail fraction for a sphere: the projected radius
 * scaled by r_lodscale (at most 20) and the caller's scale, less
 * r_lodbias and the caller's bias, clamped to 0..1 (1 when the projected
 * radius is 0). */
float __cdecl R_CalcLod(const float *origin, float radius, float lodScale, float lodBias)
{
    const float projectedRadius = ProjectRadius(radius, origin);
    float lod;

    if (projectedRadius != 0) {
        float lodscale = r_lodscale->value;
        if (lodscale > 20)
            lodscale = 20;
        lod = (float)((double)projectedRadius * lodscale * lodScale);
    } else {
        lod = 1.0f;
    }

    lod = (float)(lod - ((double)r_lodbias->value + lodBias));
    if (lod < 0)
        return 0;
    if (lod > 1)
        return 1;
    return lod;
}

/* ==========================================================================
 * The TIKI and skeletal path (R_AddTikiSurfaces, R_AddSkelSurfaces and the
 * version 2 skeleton path R_AddSkelSurfaces_V2)
 * ========================================================================== */

enum { RF_FRAMELERP = 1 << 4, PRINT_DEVELOPER_LEVEL = 1 };

/* module state */
static int32_t modifier_V2[200];         /* R_AddSkelSurfaces_V2's static modifier */
static float tiki_localorigin[3];
static float tiki_scale;
static int32_t modifier[200];             /* R_AddSkelSurfaces's static modifier */
static const unsigned char *newFrame;

/* Per-frame chunked arena for type 11 (SF_TIKI) 12-byte draw-surface records.
 * Replaces the fixed 2048-entry tess_surfaces ring so frames with >2048 .tan
 * surfaces never overwrite queued records; pointer-stable and SMP-safe. */
#define TIKI_SURF_CHUNK_SIZE 2048
typedef struct tikiSurfChunk_s {
    uint32_t records[TIKI_SURF_CHUNK_SIZE][3];
    struct tikiSurfChunk_s *next;
} tikiSurfChunk_t;

typedef struct tikiSurfArena_s {
    tikiSurfChunk_t head;
    tikiSurfChunk_t *cur;
    int index;
} tikiSurfArena_t;

static tikiSurfArena_t s_tikiSurfArena[2];

void __cdecl R_ResetTikiSurfArena(int smpFrame)
{
    tikiSurfArena_t *a = &s_tikiSurfArena[smpFrame & 1];
    a->cur = &a->head;
    a->index = 0;
}

void __cdecl R_FreeTikiSurfArenas(void)
{
    int f;
    for (f = 0; f < 2; f++) {
        tikiSurfChunk_t *c = s_tikiSurfArena[f].head.next;
        while (c) {
            tikiSurfChunk_t *next = c->next;
            free(c);
            c = next;
        }
        s_tikiSurfArena[f].head.next = NULL;
        s_tikiSurfArena[f].cur = &s_tikiSurfArena[f].head;
        s_tikiSurfArena[f].index = 0;
    }
}

static uint32_t *R_AllocTikiSurfRecord(void)
{
    tikiSurfArena_t *a = &s_tikiSurfArena[tr.smpFrame & 1];
    if (!a->cur) {
        a->cur = &a->head;
        a->index = 0;
    }
    if (a->index >= TIKI_SURF_CHUNK_SIZE) {
        if (!a->cur->next) {
            tikiSurfChunk_t *next = (tikiSurfChunk_t *)calloc(1, sizeof(tikiSurfChunk_t));
            if (!next) {
                a->index = 0;
                return a->cur->records[a->index++];
            }
            a->cur->next = next;
        }
        a->cur = a->cur->next;
        a->index = 0;
    }
    return a->cur->records[a->index++];
}
static const unsigned char *oldFrame;
int TIKI_Skel_boneindex;

/* the posed bones of the skeletal models drawn this frame (64 bytes each,
 * TIKI_SKEL_MAX_TOTAL_BONES of them); the object is its only provider, a
 * global symbol */
unsigned char TIKI_Skel_Bones[4000 * 64];

/* R_CullTikiModel and R_CullSkelModel: id Tech 3's R_CullModel for the
 * frames' radius and bounds (radius at +0x3c for a TIKI frame, +0x18 for a
 * skeletal frame), scaled by tiki_scale around tiki_localorigin; the box
 * grows by the frame delta (origin - oldorigin) under RF_FRAMELERP of
 * tr.currentEntity. Deliberate fix: the box's maxima are the larger of the
 * two frames' maxima, as id Tech 3's R_CullModel (and Alice's own MD3 cull
 * above) takes them; the original applies its minimum to the maxima too, a
 * copy of the line before, so a model between two frames could be culled
 * while part of it was on screen. The fix only grows the box. */
static float BoundMin(float a, float b)
{
    /* the original keeps b unless it is greater than a (NaN keeps b) */
    return b > a ? a : b;
}

static float BoundMax(float a, float b)
{
    /* keeps b unless a is greater (NaN keeps b), as id's comparison does */
    return a > b ? a : b;
}

static int CullFrames(const trRefEntity_t *ent, const unsigned char *frameNew, const unsigned char *frameOld,
                      int radiusOffset)
{
    float delta[3], bounds[2][3];
    int j;

    if (!ent->e.nonNormalizedAxes) {
        float radius = (float)((double)*(const float *)(frameNew + radiusOffset) * tiki_scale);
        if (frameOld == frameNew) {
            switch (R_CullLocalPointAndRadius(tiki_localorigin, radius)) {
            case CULL_OUT:
                tr.pc.c_sphere_cull_md3_out++;
                return CULL_OUT;
            case CULL_IN:
                tr.pc.c_sphere_cull_md3_in++;
                return CULL_IN;
            case CULL_CLIP:
                tr.pc.c_sphere_cull_md3_clip++;
                break;
            }
        } else {
            int sphereCull = R_CullLocalPointAndRadius(tiki_localorigin, radius);
            int sphereCullB = R_CullLocalPointAndRadius(
                tiki_localorigin, (float)((double)*(const float *)(frameOld + radiusOffset) * tiki_scale));
            if (sphereCull == sphereCullB) {
                if (sphereCull == CULL_OUT) {
                    tr.pc.c_sphere_cull_md3_out++;
                    return CULL_OUT;
                }
                if (sphereCull == CULL_IN) {
                    tr.pc.c_sphere_cull_md3_in++;
                    return CULL_IN;
                }
                tr.pc.c_sphere_cull_md3_clip++;
            }
        }
    }

    if (((trRefEntity_t *)(uintptr_t)(tr.currentEntity))->e.renderfx & RF_FRAMELERP) {
        delta[0] = ent->e.origin[0] - ent->e.oldorigin[0];
        delta[1] = ent->e.origin[1] - ent->e.oldorigin[1];
        delta[2] = ent->e.origin[2] - ent->e.oldorigin[2];
    } else {
        delta[0] = delta[1] = delta[2] = 0;
    }

    for (j = 0; j < 3; j++) {
        const float *boundsNew = (const float *)(const void *)frameNew;
        const float *boundsOld = (const float *)(const void *)frameOld;
        if (frameOld == frameNew) {
            bounds[0][j] = (float)((double)boundsNew[j] * tiki_scale + tiki_localorigin[j]);
            bounds[1][j] = (float)((double)boundsNew[3 + j] * tiki_scale + tiki_localorigin[j]);
        } else {
            bounds[0][j] = BoundMin((float)((double)boundsOld[j] * tiki_scale + tiki_localorigin[j]),
                                    (float)((double)boundsNew[j] * tiki_scale + tiki_localorigin[j]));
            bounds[1][j] = BoundMax((float)((double)boundsOld[3 + j] * tiki_scale + tiki_localorigin[j]),
                                    (float)((double)boundsNew[3 + j] * tiki_scale + tiki_localorigin[j]));
        }
        if (0 < delta[j])
            bounds[1][j] = bounds[1][j] + delta[j];
        else
            bounds[0][j] = delta[j] + bounds[0][j];
    }

    switch (R_CullLocalBox((const float (*)[3])bounds)) {
    case CULL_IN:
        tr.pc.c_box_cull_md3_in++;
        return CULL_IN;
    case CULL_CLIP:
        tr.pc.c_box_cull_md3_clip++;
        return CULL_CLIP;
    default:
        tr.pc.c_box_cull_md3_out++;
        return CULL_OUT;
    }
}

static int R_CullTikiModel(const trRefEntity_t *ent)
{
    return CullFrames(ent, newFrame, oldFrame, 0x3c);
}

static int R_CullSkelModel(const trRefEntity_t *ent, const unsigned char *frameNew,
                           const unsigned char *frameOld)
{
    return CullFrames(ent, frameNew, frameOld, 0x18);
}

/* R_TikiCalcLod (Alice): R_CalcLod with the TIKI's own lod_scale and
 * lod_bias; 1 when the projected radius is 0, held to 0..1 */
float __cdecl R_TikiCalcLod(const float *origin, const dtiki_t *tiki, float radius)
{
    float projectedRadius = ProjectRadius(radius, origin);
    float lod;

    if (projectedRadius != 0) {
        float lodscale = r_lodscale->value;
        if (20 < lodscale) lodscale = 20;
        lod = (float)((double)projectedRadius * lodscale * tiki->lod_scale);
    } else {
        lod = 1.0f;
    }
    lod = (float)(lod - ((double)r_lodbias->value + tiki->lod_bias));
    if (lod < 0) return 0;
    if (1 < lod) return 1;
    return lod;
}

/* R_CalcFogNum (Alice): the fog volume holding a sphere centred half its
 * radius above origin, of half the radius */
int __cdecl R_CalcFogNum(const float *origin, float radius)
{
    const world_t *world;
    float position[3], half;
    int i, j;

    if (tr.refdef.rdflags & RDF_NOWORLDMODEL) return 0;
    world = ((world_t *)(uintptr_t)(tr.world));
    if (world->numfogs <= 1 || tr.renderingSkyPortal) return 0;

    position[0] = origin[0];
    position[1] = origin[1];
    half = (float)(radius * 0.5);
    position[2] = origin[2] + half;
    for (i = 1; i < world->numfogs; i++) {
        const fog_t *fog = ((fog_t *)(uintptr_t)(world->fogs)) + i;
        /* an unordered (NaN) comparison does not rule the fog out */
        for (j = 0; j < 3; j++) {
            if (fog->bounds[1][j] <= (double)position[j] - half) break;
            if (fog->bounds[0][j] >= (double)position[j] + half) break;
        }
        if (j == 3) return i;
    }
    return 0;
}

/* the frame of an animation, after checking the animation and frame numbers
 * (a bad one becomes 0 with a developer message); NULL when the client has
 * no such animation. frameSize gives the size of a frame from the
 * animation header. */
static const unsigned char *ValidateSkelFrame(const char *name, const dtiki_t *tiki, int *anim, int16_t *frame,
                                              int numFramesOffset, int version)
{
    const unsigned char *animHeader;
    int numbones;

    if (*anim >= tiki->num_anims || *anim < 0) {
        ri.Printf(PRINT_DEVELOPER_LEVEL, "R_AddSkelSurfaces: no such anim %d for '%s'\n", *anim, name);
        *anim = 0;
        *frame = 0;
    }
    {
        const dtikianimdef_t *animdef =
            (const dtikianimdef_t *)(const void *)((const unsigned char *)tiki + tiki->ofs_animdefs[*anim]);
        animHeader = (const unsigned char *)TIKI_GetAnim(animdef->handle);
    }
    if (!animHeader) {
        ri.Printf(PRINT_DEVELOPER_LEVEL, "R_AddSkelSurfaces: couldn't get anim %d in '%s'\n", *anim, name);
        return NULL;
    }
    if (*frame >= *(const int32_t *)(const void *)(animHeader + numFramesOffset) || *frame < 0) {
        ri.Printf(PRINT_DEVELOPER_LEVEL, "R_AddSkelSurfaces: no such frame %d in anim %d for '%s'\n", (int)*frame,
                  *anim, name);
        *frame = 0;
    }
    numbones = *(const int32_t *)(const void *)(animHeader + numFramesOffset + 4);
    return animHeader + *(const int32_t *)(const void *)(animHeader + 0x68)
           + (version == 2 ? 28 * numbones + 0x28 : 16 * numbones + 0x28) * *frame;
}

/* version 3 animation: numFrames at +0x4c, numbones +0x50, 16-byte bones */
const unsigned char *__cdecl R_ValidateSkelFrame(const char *name, const dtiki_t *tiki, int *anim,
                                                  int16_t *frame)
{
    return ValidateSkelFrame(name, tiki, anim, frame, 0x4c, 3);
}

/* version 2 animation: numFrames at +0x48, numbones +0x4c, 28-byte bones */
const unsigned char *__cdecl R_ValidateSkelFrame_V2(const char *name, const dtiki_t *tiki, int *anim,
                                                     int16_t *frame)
{
    return ValidateSkelFrame(name, tiki, anim, frame, 0x48, 2);
}

/* out = a * b, each component summed in the original's order */
void __cdecl QuatMult(const float *a, const float *b, float *out)
{
    out[0] = (float)((((double)a[0] * b[3] + (double)b[0] * a[3]) + (double)a[1] * b[2]) - (double)a[2] * b[1]);
    out[1] = (float)((((double)b[1] * a[3] + (double)a[1] * b[3]) + (double)a[2] * b[0]) - (double)a[0] * b[2]);
    out[2] = (float)((((double)a[2] * b[3] + (double)b[2] * a[3]) + (double)b[1] * a[0]) - (double)a[1] * b[0]);
    out[3] = (float)((((double)a[3] * b[3] - (double)a[0] * b[0]) - (double)b[1] * a[1]) - (double)a[2] * b[2]);
}

/* a compressed bone of a version 3 frame: the quaternion in 1/32767 units,
 * the offset in 1/63 */
void __cdecl R_GetBone(int bone, const unsigned char *frame, const void *unused, skelBoneCache_t *cache)
{
    const skelBone_t *b = (const skelBone_t *)(const void *)(frame + 0x28) + bone;
    int i;
    (void)unused;
    for (i = 0; i < 3; i++) cache->offset[i] = (float)(b->shortOffset[i] * 0.01587301678955555);
    for (i = 0; i < 4; i++) cache->quat[i] = (float)(b->shortQuat[i] * 3.0518509447574615e-05);
}

/* the rotation matrix of a quaternion, scaled: each product is rounded to
 * float before the sums, as in the original */
void __cdecl ScaleQuatToMat(const float *q, float *m, float scale)
{
    float s2 = scale + scale;
    float x2 = (float)((double)q[0] * s2), y2 = (float)((double)q[1] * s2), z2 = (float)((double)q[2] * s2);
    float xx = (float)((double)q[0] * x2), xy = (float)((double)q[0] * y2), xz = (float)((double)q[0] * z2);
    float yy = (float)((double)q[1] * y2), yz = (float)((double)q[1] * z2), zz = (float)((double)q[2] * z2);
    float wx = (float)((double)x2 * q[3]), wy = (float)((double)y2 * q[3]), wz = (float)((double)z2 * q[3]);

    m[0] = (float)((double)scale - ((double)zz + yy));
    m[1] = (float)((double)xy - wz);
    m[2] = (float)((double)wy + xz);
    m[3] = (float)((double)xy + wz);
    m[4] = (float)((double)scale - ((double)zz + xx));
    m[5] = (float)((double)yz - wx);
    m[6] = (float)((double)xz - wy);
    m[7] = (float)((double)wx + yz);
    m[8] = (float)((double)scale - ((double)yy + xx));
}

/* the version 2 skeleton's cull: R_CullSkelModel with the frames passed */
int __cdecl R_CullSkelModel_V2(const void *unused, const trRefEntity_t *ent, const unsigned char *frameNew,
                               const unsigned char *frameOld)
{
    (void)unused;
    return CullFrames(ent, frameNew, frameOld, 0x18);
}

/* __ftol2_sse: truncation, 0x80000000 outside the int range or for a NaN */
static int FloatToInt(double value)
{
    if (!(value > -2147483649.0 && value < 2147483648.0)) return (int)0x80000000;
    return (int)value;
}

enum { TIKI_MAX_COLLAPSE = 4800 };

/* the vertices a surface keeps at a level of detail: lod * numVerts, at
 * least the surface's minimum (0 if that is not positive), at most all */
static int LodVertexCount(int numVerts, int minLod, float lod)
{
    int render = FloatToInt((double)numVerts * lod);
    if (render < minLod) {
        render = minLod;
        if (render <= 0) render = 0;
    }
    if (render > numVerts) render = numVerts;
    return render;
}

/* the triangles that stay distinct after the collapse map. Deliberate fix:
 * the callers skip a surface that renders no vertices (RB_TikiMesh and
 * RB_SkelMesh draw nothing then); the original counts it anyway, comparing
 * collapse entries it never initialized. */
static int CountCollapsedTriangles(int render, int numVerts, const int32_t *collapseMap, const int32_t *triangles,
                                   int numTriangles)
{
    int collapse[TIKI_MAX_COLLAPSE];
    int i, count = 0;
    for (i = 0; i < render; i++) collapse[i] = i;
    for (i = render; i < numVerts; i++) collapse[i] = collapse[collapseMap[i]];
    for (i = 0; i < numTriangles * 3; i += 3) {
        int a = collapse[triangles[i]], b = collapse[triangles[i + 1]], c = collapse[triangles[i + 2]];
        if (a != b && b != c && c != a) count++;
    }
    return count;
}

/* R_CountTikiLodTris (Alice): the triangles the current entity's TIKI
 * draws at a level of detail, and its total, over the TIKI's surfaces (the
 * skeleton's surfaces when skeletal, otherwise the animation's). It also
 * sets tiki_scale and tiki_localorigin. */
void __cdecl R_CountTikiLodTris(const trRefEntity_t *ent, float lod, int *renderTris, int *totalTris,
                                int skeletal)
{
    const trRefEntity_t *current = ((trRefEntity_t *)(uintptr_t)(tr.currentEntity));
    const dtiki_t *tiki = ((dtiki_t *)(uintptr_t)(current->e.sphereTikiAddress));
    int rendered = 0, total = 0, n;

    *renderTris = 0;
    *totalTris = 0;
    tiki_scale = (float)((double)current->e.scale * tiki->load_scale);
    tiki_localorigin[0] = (float)((double)tiki->load_origin[0] * tiki_scale);
    tiki_localorigin[1] = (float)((double)tiki->load_origin[1] * tiki_scale);
    tiki_localorigin[2] = (float)((double)tiki_scale * tiki->load_origin[2]);

    if (skeletal) {
        const skelHeader_t *skel = (const skelHeader_t *)TIKI_GetSkel(tiki->skelIndex);
        const unsigned char *surface = (const unsigned char *)skel + skel->ofsSurfaces;
        for (n = tiki->num_surfaces; n > 0; n--) {
            const skelSurface_t *s = (const skelSurface_t *)(const void *)surface;
            int render = LodVertexCount(s->numVerts, s->minLod, lod);
            total += s->numTriangles;
            if (render > 0) /* deliberate fix, see CountCollapsedTriangles */
                rendered += CountCollapsedTriangles(render, s->numVerts,
                                                    (const int32_t *)(const void *)(surface + s->ofsCollapse),
                                                    (const int32_t *)(const void *)(surface + s->ofsTriangles),
                                                    s->numTriangles);
            surface += s->ofsEnd;
        }
    } else {
        const dtikianimdef_t *animdef = (const dtikianimdef_t *)(const void *)(
            (const unsigned char *)tiki + tiki->ofs_animdefs[ent->e.animation]);
        const tikiHeader_t *header = (const tikiHeader_t *)TIKI_GetAnim(animdef->handle);
        const unsigned char *surface = (const unsigned char *)header + header->ofsSurfaces;
        for (n = tiki->num_surfaces; n > 0; n--) {
            const tikiSurface_t *s = (const tikiSurface_t *)(const void *)surface;
            int render = LodVertexCount(s->numVerts, s->minLod, lod);
            total += s->numTriangles;
            if (render > 0) /* deliberate fix, see CountCollapsedTriangles */
                rendered += CountCollapsedTriangles(render, s->numVerts,
                                                    (const int32_t *)(const void *)(surface + s->ofsCollapseMap),
                                                    (const int32_t *)(const void *)(surface + s->ofsTriangles),
                                                    s->numTriangles);
            surface += s->ofsEnd;
        }
    }
    *renderTris = rendered;
    *totalTris = total;
}

void __cdecl R_AddSkelSurfaces(trRefEntity_t *ent, const model_t *model, const dtiki_t *tiki,
                               int personalModel);

enum { RF_CUSTOMSHADERPASS = 1 << 16, TESS_SURFACE_TIKI = 11 };

static const tikiHeader_t *TikiAnimHeader(const dtiki_t *tiki, int anim)
{
    const dtikianimdef_t *animdef =
        (const dtikianimdef_t *)(const void *)((const unsigned char *)tiki + tiki->ofs_animdefs[anim]);
    return (const tikiHeader_t *)TIKI_GetAnim(animdef->handle);
}

static const unsigned char *TikiFrame(const tikiHeader_t *header, int frame)
{
    return (const unsigned char *)header + header->ofsFrames + frame * (int)sizeof(tikiFrame_t);
}

/* the shader of a TIKI surface: the entity's custom shader (unless it is
 * drawn as an extra pass), a custom skin's surface by number, or the
 * surface's skin (falling back to the first) */
static void *TikiSurfaceShader(const trRefEntity_t *ent, const dtikisurface_t *dsurf, int surfaceIndex,
                               int skin)
{
    if (ent->e.customShader && !(ent->e.renderfx & RF_CUSTOMSHADERPASS))
        return R_GetShaderByHandle(ent->e.customShader);
    if (ent->e.customSkin > 0 && ent->e.customSkin < tr.numSkins) {
        const skin_t *customSkin = ((skin_t *)(uintptr_t)(tr.skins[ent->e.customSkin]));
        /* deliberate fix: a skin without surfaces falls through to the
         * surface's own skins; the original divides by zero */
        if (customSkin->numSurfaces > 0)
            return ((void *)(uintptr_t)(((skinSurface_t *)(uintptr_t)(customSkin->surfaces[surfaceIndex % customSkin->numSurfaces]))->shader));
    }
    if (skin < dsurf->numskins) return ((void *)(uintptr_t)(tr.shaders[dsurf->hShader[skin]]));
    return ((void *)(uintptr_t)(tr.shaders[dsurf->hShader[0]]));
}

/* the shadow and model draw surfaces of one TIKI or skeletal surface
 * record */
static void AddTikiDrawSurfaces(const trRefEntity_t *ent, void *record, const void *shader,
                                const dtikisurface_t *dsurf, int surfaceFlags, int personalModel, int fogNum)
{
    const float sort = ((const shader_t *)shader)->sort;

    /* stencil shadows can't do personal models unless I polyhedron clip */
    if (!personalModel && r_shadows->integer == 2 && fogNum == 0 && !(ent->e.renderfx & RF_DEPTHHACK)
        && (ent->e.renderfx & RF_SHADOW) && (ent->e.renderfx & RF_SHADOW_PRECISE) && sort == 4.0f)
        R_AddDrawSurf(record, ((void *)(uintptr_t)(tr.shadowShader)), fogNum, fogNum);

    /* projection shadows work fine with personal models */
    if (r_shadows->integer == 3 && fogNum == 0 && (ent->e.renderfx & RF_SHADOW_PLANE)
        && (ent->e.renderfx & RF_SHADOW_PRECISE) && sort == 4.0f)
        R_AddDrawSurf(record, ((void *)(uintptr_t)(tr.projectionShadowShader)), fogNum, fogNum);

    if (!personalModel) {
        /* Alice: surface flag 0x40 draws two consecutive skins. Deliberate
         * fix: only when the second one exists (else the one shader, as
         * without the flag); the original reads past the skin handles. */
        const int skin = (surfaceFlags & 2) + ent->e.skinNum;
        if ((surfaceFlags & 0x40) && dsurf->numskins > 1 && skin + 1 < dsurf->numskins) {
            R_AddDrawSurf(record, ((void *)(uintptr_t)(tr.shaders[dsurf->hShader[skin]])), fogNum, 0);
            R_AddDrawSurf(record, ((void *)(uintptr_t)(tr.shaders[dsurf->hShader[skin + 1]])), fogNum, 0);
        } else {
            R_AddDrawSurf(record, (void *)shader, fogNum, 0);
        }
    }

    /* RF_CUSTOMSHADERPASS draws the custom shader as an extra pass */
    if (ent->e.customShader && (ent->e.renderfx & RF_CUSTOMSHADERPASS))
        R_AddDrawSurf(record, R_GetShaderByHandle(ent->e.customShader), fogNum, 0);
}

/* the r_showlod number above an entity: rendered.total triangles, sized by
 * 1 / lod */
static void ShowLod(trRefEntity_t *ent, int skeletal)
{
    float position[3];
    int rendered, total, decimals;
    double fraction;

    position[0] = ent->e.origin[0];
    position[1] = ent->e.origin[1];
    position[2] = (float)(ent->e.origin[2] + 100.0);
    R_CountTikiLodTris(ent, *(const float *)(const void *)((const unsigned char *)ent + 0x200), &rendered, &total,
                       skeletal);
    if (total < 10) {
        fraction = total / 10.0;
        decimals = 1;
    } else if (total < 100) {
        fraction = total / 100.0;
        decimals = 2;
    } else if (total < 1000) {
        fraction = total / 1000.0;
        decimals = 3;
    } else {
        fraction = total / 10000.0;
        decimals = 4;
    }
    R_DrawDebugNumber(position, (float)(fraction + rendered),
                      (float)(1.0 / *(const float *)(const void *)((const unsigned char *)ent + 0x200)), 1.0f, 1.0f,
                      0.0f, decimals);
}

/* R_AddTikiSurfaces (Alice): a TIKI model; skeletal ones go to
 * R_AddSkelSurfaces. A vertex-animated TIKI is culled with its two frames,
 * gets its level of detail (entity +0x200, +0x204 in portal views), and
 * queues every surface not hidden by its entity flag byte (+0xd0 + i, bit 2)
 * through a type 11 record {11, surface, old surface} in tess_surfaces. */
__declspec(noinline) void __cdecl R_AddTikiSurfaces(trRefEntity_t *ent)
{
    const int personalModel = (ent->e.renderfx & RF_THIRD_PERSON) && !tr.view.known.isPortal;
    const model_t *model = R_GetModelByHandle(ent->e.hModel);
    const dtiki_t *tiki = (const dtiki_t *)ri.TIKI_GetTiki(model->tikiHandle);
    const tikiHeader_t *header, *oldHeader;
    const unsigned char *surface, *oldSurface;
    const dtikisurface_t *dsurf;
    float center[3], radius;
    int fogNum, i;

    if (!tiki) {
        ri.Printf(PRINT_DEVELOPER_LEVEL, "R_AddTikiSurfaces: couldn't get tiki '%s'\n", model->name);
        return;
    }
    /* deliberate fix: a TIKI whose animations could not be loaded is skipped;
     * its ofs_animdefs[0] is not set, and reading through it drew the first
     * animation in memory, another model's. Warns once per model and map load. */
    if (tiki->num_anims <= 0) {
        static int warned[MAX_MOD_KNOWN]; /* the r_sequencenumber of the last warning */
        const int index = (int)(model - tr.models);
        if (warned[index] != r_sequencenumber) {
            warned[index] = r_sequencenumber;
            ri.Printf(PRINT_WARNING, "WARNING: no animations in '%s', not drawn\n", model->name);
        }
        return;
    }
    if (tiki->skelIndex >= 0) {
        R_AddSkelSurfaces(ent, model, tiki, personalModel);
        return;
    }

    if (ent->e.animation >= tiki->num_anims || ent->e.animation < 0) {
        ri.Printf(PRINT_DEVELOPER_LEVEL, "R_AddTikiSurfaces: no such anim %d for '%s'\n", ent->e.animation,
                  model->name);
        ent->e.animation = 0;
        ent->e.frame = 0;
    }
    header = TikiAnimHeader(tiki, ent->e.animation);
    if (!header) {
        ri.Printf(PRINT_DEVELOPER_LEVEL, "R_AddTikiSurfaces: couldn't get anim %d in '%s'\n", ent->e.animation,
                  model->name);
        return;
    }
    if ((short)ent->e.frame >= header->numFrames || (short)ent->e.frame < 0) {
        ri.Printf(PRINT_DEVELOPER_LEVEL, "R_AddTikiSurfaces: no such frame %d in anim %d for '%s'\n",
                  (short)ent->e.frame, ent->e.animation, model->name);
        ent->e.frame = 0;
    }
    newFrame = TikiFrame(header, (short)ent->e.frame);

    if (ent->e.oldAnimation >= tiki->num_anims || ent->e.oldAnimation < 0) {
        /* deliberate fix: the original prints the current animation's number */
        ri.Printf(PRINT_DEVELOPER_LEVEL, "R_AddTikiSurfaces: no such oldanim %d for '%s'\n", ent->e.oldAnimation,
                  model->name);
        ent->e.oldAnimation = 0;
        ent->e.oldframe = 0;
    }
    oldHeader = TikiAnimHeader(tiki, ent->e.oldAnimation);
    if (!oldHeader) {
        ri.Printf(PRINT_DEVELOPER_LEVEL, "R_AddTikiSurfaces: couldn't get anim %d in '%s'\n", ent->e.oldAnimation,
                  model->name);
        return;
    }
    if ((short)ent->e.oldframe >= oldHeader->numFrames || (short)ent->e.oldframe < 0) {
        ri.Printf(PRINT_DEVELOPER_LEVEL, "R_AddTikiSurfaces: no such oldframe %d in anim %d for '%s'\n",
                  (short)ent->e.oldframe, ent->e.oldAnimation, model->name);
        ent->e.oldframe = 0;
    }

    tiki_scale = (float)((double)tiki->load_scale * ent->e.scale);
    oldFrame = TikiFrame(oldHeader, (short)ent->e.oldframe);
    tiki_localorigin[0] = (float)((double)tiki->load_origin[0] * tiki_scale);
    tiki_localorigin[1] = (float)((double)tiki->load_origin[1] * tiki_scale);
    tiki_localorigin[2] = (float)((double)tiki_scale * tiki->load_origin[2]);

    if (R_CullTikiModel(ent) == CULL_OUT) return;

    radius = (float)((double)((const tikiFrame_t *)(const void *)newFrame)->radius * tiki_scale);
    center[0] = tiki_localorigin[0] + ent->e.origin[0];
    center[1] = tiki_localorigin[1] + ent->e.origin[1];
    center[2] = tiki_localorigin[2] + ent->e.origin[2];
    if (tr.view.known.isPortal)
        *(float *)(void *)((unsigned char *)ent + 0x204) = R_TikiCalcLod(center, tiki, radius);
    else
        *(float *)(void *)((unsigned char *)ent + 0x200) = R_TikiCalcLod(center, tiki, radius);
    fogNum = R_CalcFogNum(center, radius);

    surface = (const unsigned char *)header + header->ofsSurfaces;
    oldSurface = (const unsigned char *)oldHeader + oldHeader->ofsSurfaces;
    dsurf = (const dtikisurface_t *)(const void *)((const unsigned char *)tiki + tiki->ofs_surfaces);
    for (i = 0; i < tiki->num_surfaces; i++, dsurf++) {
        const int surfaceFlags = ent->e.surfaces[i];
        if (surfaceFlags & 4) {
            oldSurface += ((const tikiSurface_t *)(const void *)oldSurface)->ofsEnd;
        } else {
            uint32_t *record = R_AllocTikiSurfRecord();
            const void *shader = TikiSurfaceShader(ent, dsurf, i, (surfaceFlags & 3) + ent->e.skinNum);
            record[0] = TESS_SURFACE_TIKI;
            record[1] = ((uint32_t)(uintptr_t)(surface));
            record[2] = ((uint32_t)(uintptr_t)(oldSurface));
            AddTikiDrawSurfaces(ent, record, shader, dsurf, surfaceFlags, personalModel, fogNum);
            oldSurface += ((const tikiSurface_t *)(const void *)oldSurface)->ofsEnd;
        }
        surface += ((const tikiSurface_t *)(const void *)surface)->ofsEnd;
    }

    /* the frames and TIKI tr_shade_calc's RB_TikiMesh and the sphere lighting
     * read */
    ent->e.sphereOldFrameAddress = ((uint32_t)(uintptr_t)(oldFrame));
    ent->e.sphereFrameAddress = ((uint32_t)(uintptr_t)(newFrame));
    ent->e.sphereTikiAddress = ((uint32_t)(uintptr_t)(tiki));

    if (r_showlod->integer) ShowLod(ent, 0);
}

/* ==========================================================================
 * R_AddSkelSurfaces and R_AddSkelSurfaces_V2: the skeletal TIKI. Version 3
 * skeletons (FAKK2's format) store compressed bones read through R_GetBone;
 * version 2 skeletons (Alice's) store 28-byte float bones the original reads
 * in place. Otherwise the two original functions are the same code, each
 * with its own modifier array.
 * ========================================================================== */

enum {
    TIKI_SKEL_MAX_TOTAL_BONES = 4000, /* the TIKI_Skel_Bones cache */
    SKEL_MAX_BONES = 200,             /* the original's local scale array and modifier */
    TESS_SURFACE_SKEL = 12,
    SKEL_BONE_LEGS = 1,               /* a bone name's flags value for a leg bone */
    SKEL_V2_BONE_SIZE = 28            /* a version 2 frame's float quat[4] and offset[3] */
};

/* the five bone controllers of a refEntity_t */
#define CONTROLLER_INDEX(ent, k) ((ent)->e.controllers[k].tag)
#define CONTROLLER_QUAT(ent, k) ((ent)->e.controllers[k].quat)
#define CONTROLLER_SCALE(ent, k) ((ent)->e.controllers[k].weight)

/* one animation channel's blend (the legs or the torso): mode 1 copies the
 * new frame, 2 slerps old to new, 3 also slerps the cross-blend frame in */
typedef struct {
    const unsigned char *oldFrame, *newFrame, *crossFrame;
    float backlerp, frontlerp, crosslerp, crossfront;
    int mode;
} SkelBlend;

static void SetupSkelBlend(SkelBlend *b, const unsigned char *frameOld, const unsigned char *frameNew,
                           const unsigned char *frameCross, float backlerp, float crosslerp)
{
    b->oldFrame = frameOld;
    b->newFrame = frameNew;
    if (r_lerpmodels->integer && frameOld != frameNew && frameOld) {
        b->backlerp = backlerp;
        b->frontlerp = (float)(1.0 - b->backlerp);
    } else {
        b->backlerp = 0;
        b->frontlerp = 1;
    }
    if (0 <= crosslerp) {
        /* without a lerp the cross-blend frame takes the old frame's place */
        b->crossFrame = frameCross;
        b->crosslerp = crosslerp;
        b->crossfront = (float)(1.0 - b->crosslerp);
        if (b->backlerp == 0) {
            b->backlerp = b->crossfront;
            b->oldFrame = frameCross;
            b->frontlerp = b->crosslerp;
            b->mode = 2;
        } else {
            b->mode = 3;
        }
        if (!frameCross) b->mode--;
    } else {
        b->crossFrame = NULL;
        b->crosslerp = 0;
        b->crossfront = 0;
        b->mode = b->backlerp != 0 ? 2 : 1;
    }
}

/* a frame's bone as quat[4] then offset[3]: version 2 in place, version 3
 * decompressed into cache */
static const float *SkelFrameBone(int version, const unsigned char *frame, int bone,
                                  const skelBoneName_t *name, skelBoneCache_t *cache)
{
    if (version == 2) return (const float *)(const void *)(frame + 0x28 + SKEL_V2_BONE_SIZE * bone);
    R_GetBone(bone, frame, name, cache);
    return cache->quat;
}

enum { BONES_ALL, BONES_LEGS, BONES_TORSO };

/* the blended quaternion and offset of the channel's bones (the leg bones,
 * the others, or all) into the bone cache */
static void BlendSkelBones(int version, const SkelBlend *b, const skelHeader_t *skel,
                           skelBoneCache_t *bones, int which)
{
    const skelBoneName_t *names =
        (const skelBoneName_t *)(const void *)((const unsigned char *)skel + skel->ofsBones);
    skelBoneCache_t oldCache, newCache, crossCache;
    const float *oldBone, *newBone, *crossBone;
    float tmp[4];
    int i, j;

    for (i = 0; i < skel->numbones; i++) {
        skelBoneCache_t *out = bones + i;
        if (which == BONES_LEGS && names[i].flags != SKEL_BONE_LEGS) continue;
        if (which == BONES_TORSO && names[i].flags == SKEL_BONE_LEGS) continue;
        switch (b->mode) {
        case 3:
            oldBone = SkelFrameBone(version, b->oldFrame, i, names + i, &oldCache);
            newBone = SkelFrameBone(version, b->newFrame, i, names + i, &newCache);
            crossBone = SkelFrameBone(version, b->crossFrame, i, names + i, &crossCache);
            SlerpQuaternion(oldBone, newBone, b->frontlerp, tmp);
            SlerpQuaternion(crossBone, tmp, b->crosslerp, out->quat);
            for (j = 0; j < 3; j++)
                out->offset[j] = (float)(((double)newBone[4 + j] * b->frontlerp
                                          + (double)oldBone[4 + j] * b->backlerp) * b->crosslerp
                                         + (double)crossBone[4 + j] * b->crossfront);
            break;
        case 2:
            oldBone = SkelFrameBone(version, b->oldFrame, i, names + i, &oldCache);
            newBone = SkelFrameBone(version, b->newFrame, i, names + i, &newCache);
            SlerpQuaternion(oldBone, newBone, b->frontlerp, out->quat);
            for (j = 0; j < 3; j++)
                out->offset[j] = (float)((double)newBone[4 + j] * b->frontlerp
                                         + (double)oldBone[4 + j] * b->backlerp);
            break;
        case 1:
            newBone = SkelFrameBone(version, b->newFrame, i, names + i, &newCache);
            for (j = 0; j < 3; j++) out->offset[j] = newBone[4 + j];
            for (j = 0; j < 4; j++) out->quat[j] = newBone[j];
            break;
        }
    }
}

/* each bone relative to its parent (parents come first), with the entity's
 * bone controllers applied; the root's matrix is not scaled */
static void FinishSkelBones(const trRefEntity_t *ent, const skelHeader_t *skel,
                            skelBoneCache_t *bones, int32_t *boneModifier)
{
    const skelBoneName_t *names =
        (const skelBoneName_t *)(const void *)((const unsigned char *)skel + skel->ofsBones);
    float scales[SKEL_MAX_BONES];
    float tmp[4], offset[3];
    int i, j;

    for (i = 0; i < skel->numbones; i++) {
        skelBoneCache_t *bone = bones + i;
        const int parent = names[i].parent;
        if (parent >= 0) {
            const skelBoneCache_t *p = bones + parent;
            scales[i] = scales[parent];
            QuatMult(bone->quat, p->quat, tmp);
            MatrixTransformVector(bone->offset, (const float (*)[3])p->matrix, offset);
            for (j = 0; j < 3; j++) bone->offset[j] = p->offset[j] + offset[j];
            if (boneModifier[i]) {
                const int k = boneModifier[i] - 1;
                scales[i] = (float)((double)CONTROLLER_SCALE(ent, k) * scales[i]);
                QuatMult(tmp, CONTROLLER_QUAT(ent, k), bone->quat);
                ScaleQuatToMat(bone->quat, &bone->matrix[0][0], scales[i]);
                boneModifier[i] = 0;
            } else {
                ScaleQuatToMat(tmp, &bone->matrix[0][0], scales[i]);
                for (j = 0; j < 4; j++) bone->quat[j] = tmp[j];
            }
        } else {
            if (boneModifier[i]) {
                const int k = boneModifier[i] - 1;
                scales[i] = CONTROLLER_SCALE(ent, k);
                QuatMult(bone->quat, CONTROLLER_QUAT(ent, k), tmp);
                for (j = 0; j < 4; j++) bone->quat[j] = tmp[j];
                boneModifier[i] = 0;
            } else {
                scales[i] = 1;
            }
            QuatToMat(bone->quat, bone->matrix);
        }
    }
}

static const unsigned char *ValidateFrame(int version, const char *name, const dtiki_t *tiki, int *anim,
                                          int16_t *frame)
{
    return version == 2 ? R_ValidateSkelFrame_V2(name, tiki, anim, frame)
                        : R_ValidateSkelFrame(name, tiki, anim, frame);
}

static int CullSkelFrames(int version, const dtiki_t *tiki, const trRefEntity_t *ent,
                          const unsigned char *frameNew, const unsigned char *frameOld)
{
    return version == 2 ? R_CullSkelModel_V2(tiki, ent, frameNew, frameOld)
                        : R_CullSkelModel(ent, frameNew, frameOld);
}

void __cdecl R_AddSkelSurfaces_V2(trRefEntity_t *ent, const model_t *model,
                                  const dtiki_t *tiki, int personalModel);

/* the legs and torso animations (each with an old frame and a cross-blend
 * frame) blended into the entity's bones in TIKI_Skel_Bones, and every
 * surface not hidden by its entity flag byte queued as the skeleton's own
 * surface, its ident set to 12 */
static void AddSkelSurfaces(int version, trRefEntity_t *ent, const model_t *model,
                            const dtiki_t *tiki, int personalModel)
{
    const skelHeader_t *skel;
    const unsigned char *legNew = NULL, *legOld = NULL, *torsoNew = NULL, *torsoOld = NULL, *torsoCross = NULL;
    skelBoneCache_t *bones;
    const dtikisurface_t *dsurf;
    unsigned char *surface;
    float center[3], radius;
    int fogNum, i;

    if (!ent->e.uselegs && !ent->e.usetorso) {
        ri.Printf(PRINT_DEVELOPER_LEVEL, "R_AddSkelSurfaces: model '%s' with no torso or leg anim set\n",
                  model->name);
        return;
    }
    skel = (const skelHeader_t *)TIKI_GetSkel(tiki->skelIndex);
    if (!skel) {
        ri.Printf(PRINT_DEVELOPER_LEVEL, "R_AddSkelSurfaces: couldn't get skel model in '%s'\n", model->name);
        return;
    }
    if (version == 3 && skel->version == 2) {
        R_AddSkelSurfaces_V2(ent, model, tiki, personalModel);
        return;
    }
    /* deliberate fix: a skeleton of more than SKEL_MAX_BONES bones is skipped
     * as well (the original overruns its scale array) */
    if (skel->numbones + TIKI_Skel_boneindex > TIKI_SKEL_MAX_TOTAL_BONES || skel->numbones > SKEL_MAX_BONES) {
        ri.Printf(PRINT_DEVELOPER_LEVEL, "R_AddSkelSurfaces: too many skeleton models visible on '%s'\n",
                  model->name);
        return;
    }

    tiki_scale = (float)((double)tiki->load_scale * ent->e.scale);
    radius = 0;
    tiki_localorigin[0] = (float)((double)tiki->load_origin[0] * tiki_scale);
    tiki_localorigin[1] = (float)((double)tiki->load_origin[1] * tiki_scale);
    tiki_localorigin[2] = (float)((double)tiki_scale * tiki->load_origin[2]);

    if (ent->e.uselegs) {
        legNew = ValidateFrame(version, model->name, tiki, &ent->e.animation, (int16_t *)&ent->e.frame);
        if (!legNew) return;
        legOld = ValidateFrame(version, model->name, tiki, &ent->e.oldAnimation, (int16_t *)&ent->e.oldframe);
        /* deliberate fix: a missing old frame (its animation could not be
         * loaded) is culled as the new frame; the original reads through NULL */
        if (CullSkelFrames(version, tiki, ent, legNew, legOld ? legOld : legNew) == CULL_OUT) return;
        *(uint32_t *)(void *)((unsigned char *)ent + 0x1a8) = ((uint32_t)(uintptr_t)(legOld));
        ent->e.sphereFrameAddress = ((uint32_t)(uintptr_t)(legNew));
        radius = (float)((double)((const skelFrame_t *)(const void *)legNew)->radius * tiki_scale);
    }
    if (ent->e.usetorso) {
        torsoNew = ValidateFrame(version, model->name, tiki, &ent->e.torso_anim, &ent->e.torso_frame);
        if (!torsoNew) return;
        torsoOld = ValidateFrame(version, model->name, tiki, &ent->e.torso_oldanim, &ent->e.torso_oldframe);
        torsoCross = ValidateFrame(version, model->name, tiki, &ent->e.torso_crossblend_anim,
                                   &ent->e.torso_crossblend_frame);
        if (!ent->e.uselegs) {
            /* deliberate fix, as for the legs */
            if (CullSkelFrames(version, tiki, ent, torsoNew, torsoOld ? torsoOld : torsoNew) == CULL_OUT) return;
            *(uint32_t *)(void *)((unsigned char *)ent + 0x1a8) = ((uint32_t)(uintptr_t)(torsoOld));
            ent->e.sphereFrameAddress = ((uint32_t)(uintptr_t)(torsoNew));
            radius = (float)((double)((const skelFrame_t *)(const void *)torsoNew)->radius * tiki_scale);
        }
    }

    center[0] = ent->e.origin[0] + tiki_localorigin[0];
    center[1] = ent->e.origin[1] + tiki_localorigin[1];
    center[2] = ent->e.origin[2] + tiki_localorigin[2];
    if (tr.view.known.isPortal)
        *(float *)(void *)((unsigned char *)ent + 0x204) = R_TikiCalcLod(center, tiki, radius);
    else
        *(float *)(void *)((unsigned char *)ent + 0x200) = R_TikiCalcLod(center, tiki, radius);
    fogNum = R_CalcFogNum(center, radius);

    if (ent->e.useAngles) {
        int32_t *boneModifier = version == 2 ? modifier_V2 : modifier;
        /* deliberate fix: an index past the skeleton's bones is ignored. The
         * original marks any index, so one past the modifier array writes
         * past it, and one past this skeleton's bones is never applied and
         * cleared here and leaks to the next skeleton drawn (numbones is at
         * most SKEL_MAX_BONES, checked above) */
        for (i = 0; i < 5; i++)
            if (CONTROLLER_INDEX(ent, i) >= 0 && CONTROLLER_INDEX(ent, i) < skel->numbones)
                boneModifier[CONTROLLER_INDEX(ent, i)] = i + 1;
    }

    bones = (skelBoneCache_t *)(void *)TIKI_Skel_Bones + TIKI_Skel_boneindex;
    if (ent->e.uselegs) {
        SkelBlend legs;
        const unsigned char *legCross =
            0 <= ent->e.crossblend_lerp
                ? ValidateFrame(version, model->name, tiki, &ent->e.crossblend_anim, &ent->e.crossblend_frame)
                : NULL;
        SetupSkelBlend(&legs, legOld, legNew, legCross, ent->e.backlerp, ent->e.crossblend_lerp);
        BlendSkelBones(version, &legs, skel, bones, ent->e.usetorso ? BONES_LEGS : BONES_ALL);
    }
    if (ent->e.usetorso) {
        SkelBlend torso;
        SetupSkelBlend(&torso, torsoOld, torsoNew, torsoCross, ent->e.torso_backlerp, ent->e.torso_crossblend_lerp);
        BlendSkelBones(version, &torso, skel, bones, ent->e.uselegs ? BONES_TORSO : BONES_ALL);
    }
    FinishSkelBones(ent, skel, bones, version == 2 ? modifier_V2 : modifier);

    surface = (unsigned char *)skel + skel->ofsSurfaces;
    dsurf = (const dtikisurface_t *)(const void *)((const unsigned char *)tiki + tiki->ofs_surfaces);
    for (i = 0; i < tiki->num_surfaces; i++, dsurf++) {
        const int surfaceFlags = ent->e.surfaces[i];
        if (!(surfaceFlags & 4)) {
            const void *shader = TikiSurfaceShader(ent, dsurf, i, (surfaceFlags & 3) + ent->e.skinNum);
            *(int32_t *)(void *)surface = TESS_SURFACE_SKEL;
            AddTikiDrawSurfaces(ent, surface, shader, dsurf, surfaceFlags, personalModel, fogNum);
        }
        surface += ((const skelSurface_t *)(const void *)surface)->ofsEnd;
    }

    /* the TIKI and bones tr_shade_calc's RB_SkelMesh reads */
    ent->e.sphereTikiAddress = ((uint32_t)(uintptr_t)(tiki));
    *(int32_t *)(void *)((unsigned char *)ent + 0x1b4) = TIKI_Skel_boneindex;
    TIKI_Skel_boneindex += skel->numbones;

    if (r_showlod->integer) ShowLod(ent, 1);
}

/* R_AddSkelSurfaces: a skeletal TIKI; version 2 skeletons go to
 * R_AddSkelSurfaces_V2 */
void __cdecl R_AddSkelSurfaces(trRefEntity_t *ent, const model_t *model, const dtiki_t *tiki,
                               int personalModel)
{
    AddSkelSurfaces(3, ent, model, tiki, personalModel);
}

/* R_AddSkelSurfaces_V2 (Alice): the same for a version 2 skeleton, without
 * the version check */
void __cdecl R_AddSkelSurfaces_V2(trRefEntity_t *ent, const model_t *model,
                                  const dtiki_t *tiki, int personalModel)
{
    AddSkelSurfaces(2, ent, model, tiki, personalModel);
}
