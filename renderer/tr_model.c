/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

/* tr_model: the model table (tr.models), model registration (TIKI,
 * sprite, md3 with LODs, md4), MD3/MD4 loading, R_LerpTag,
 * R_ModelBounds/R_ModelRadius and the registration sequence.
 *
 * The structure follows id Tech 3 tr_model.c, with Alice's TIKI and sprite
 * models (as OpenMoHAA has them) and these differences:
 * - RE_RegisterModel keeps TIKI models across registrations
 *   (RE_BeginRegistration and R_FreeModels skip MOD_TIKI), and models carry
 *   a registration sequence that RE_EndRegistration uses to free the ones
 *   not used since RE_BeginRegistration (-1: never).
 * - Hunk_Alloc takes one argument and LittleFloat a pointer.
 * - R_LoadMD4 does not set the surface ident, and RE_RegisterModel sets the
 *   LOD to 3 after loading an md4 (see there).
 *
 * Deliberate fixes (both md4 only; Alice ships no md4 models): R_LoadMD4's
 * LOD loop has its own counter, and RE_RegisterModel stops after an md4
 * instead of looping forever when r_lodbias < 3. See the comments there.
 *
 * Floating-point code reproduces the original x87 arithmetic (53-bit
 * precision): float products are summed in double and rounded to float
 * where the original stores. */
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include "tr_local.h"

/* Com_Printf, Q_strncpyz and PRINT_ / ERR_ come from qtypes.h; LittleFloat comes from tr_local.h */

int r_sequencenumber = 1;
int r_registration_active;

model_t *loadmodel;

enum
{
    SF_MD3 = 6
};
#undef SHADER_MAX_VERTEXES
#undef SHADER_MAX_INDEXES
enum
{
    SHADER_MAX_VERTEXES = 30000,
    SHADER_MAX_INDEXES = 180000,
    SHADER_MAX_TRIANGLES = 60000
};
enum
{
    TIKI_SURF_NOMIPMAPS = 0x100,
    TIKI_SURF_NOPICMIP = 0x200
};

/* Alice's md4 vertex has three floats before the id Tech 3 normal; the
 * loader does not swap them. */
typedef struct
{
    float unknown[3], normal[3], texCoords[2];
    int numWeights;
    md4Weight_t weights[1];
} md4VertexCompat_t;
enum
{
    DTIKI_NUM_SURFACES = 0x80,
    DTIKI_SURFACES = 0xa0
};

typedef char md4_vertex_weights[(offsetof(md4VertexCompat_t, numWeights) == 0x20 && offsetof(md4VertexCompat_t, weights) == 0x24) ? 1 : -1];

#define BYTE_OFFSET(type, base, offset) ((type *)(void *)((uint8_t *)(base) + (offset)))

/* md3[lod] for lod 0..3: the original indexes model+0x50 directly, and lod 3
 * (after an md4) is the md4 slot at 0x5c. */
static void **ModelLodSlot(model_t *mod, int lod)
{
    return BYTE_OFFSET(void *, mod, offsetof(model_t, md3) + lod * sizeof(void *));
}

/* ---- model table ----------------------------------------------------------- */

model_t *__cdecl R_GetModelByHandle(int index)
{
    if (index < 1 || index >= tr.numModels)
        return &tr.models[0];
    return &tr.models[index];
}

void __cdecl R_FreeModel(model_t *mod)
{
    if (mod->type == MOD_TIKI)
        ri.TIKI_FreeTiki(mod->tikiHandle);
    memset(mod, 0, sizeof(*mod));
}

model_t *__cdecl R_AllocModel(void)
{
    int i;

    for (i = 0; i < tr.numModels; i++)
        if (!tr.models[i].name[0])
            break;
    if (i == tr.numModels) {
        if (tr.numModels == MAX_MOD_KNOWN)
            return NULL;
        tr.numModels++;
    }
    tr.models[i].index = i;
    tr.models[i].registrationSequence = r_sequencenumber;
    return &tr.models[i];
}

/* Clears every model except TIKI models, model 0 included. */
void __cdecl R_FreeModels(void)
{
    int i;

    for (i = 0; i < tr.numModels; i++) {
        model_t *mod = &tr.models[i];
        if (mod->name[0] && mod->type != MOD_TIKI)
            memset(mod, 0, sizeof(*mod));
    }
}

/* Marks a model as used by this registration (unless it is permanent) and
 * re-finds the shaders of a TIKI model's surfaces. */
void __cdecl R_CacheModel(model_t *mod)
{
    if (mod->registrationSequence != -1)
        mod->registrationSequence = r_sequencenumber;
    if (mod->type == MOD_TIKI && mod->tikiHandle >= 0) {
        uint8_t *tiki = (uint8_t *)ri.TIKI_GetTiki(mod->tikiHandle);
        int i, j;

        if (!tiki)
            return;
        for (i = 0; i < *BYTE_OFFSET(int, tiki, DTIKI_NUM_SURFACES); i++) {
            dtikisurface_t *surf = BYTE_OFFSET(dtikisurface_t, tiki, *BYTE_OFFSET(int, tiki, DTIKI_SURFACES) + i * (int)sizeof(dtikisurface_t));
            for (j = 0; j < surf->numskins; j++) {
                if (surf->shader[j][0])
                    surf->hShader[j] = R_FindShader(surf->shader[j], LIGHTMAP_NONE, !(surf->flags & TIKI_SURF_NOMIPMAPS),
                                                    !(surf->flags & TIKI_SURF_NOPICMIP), 1)->index;
            }
        }
    }
}

/* ---- MD3 / MD4 loading ------------------------------------------------- */

static int R_LoadMD3(model_t *mod, int lod, void *buffer, const char *mod_name)
{
    md3Header_t *pinmodel = (md3Header_t *)buffer, *md3;
    md3Frame_t *frame;
    md3Tag_t *tag;
    md3Surface_t *surf;
    int i, j, version, size;

    version = LittleLong(pinmodel->version);
    if (version != MD3_VERSION) {
        ri.Printf(PRINT_WARNING, "R_LoadMD3: %s has wrong version (%i should be %i)\n", mod_name, version, MD3_VERSION);
        return 0;
    }

    mod->type = MOD_MESH;
    size = LittleLong(pinmodel->ofsEnd);
    mod->dataSize += size;
    mod->md3[lod] = ri.Hunk_Alloc(size);
    md3 = ((md3Header_t *)(mod->md3[lod]));
    memcpy(md3, buffer, LittleLong(pinmodel->ofsEnd));

    md3->ident = LittleLong(md3->ident);
    md3->version = LittleLong(md3->version);
    md3->numFrames = LittleLong(md3->numFrames);
    md3->numTags = LittleLong(md3->numTags);
    md3->numSurfaces = LittleLong(md3->numSurfaces);
    md3->ofsFrames = LittleLong(md3->ofsFrames);
    md3->ofsTags = LittleLong(md3->ofsTags);
    md3->ofsSurfaces = LittleLong(md3->ofsSurfaces);
    md3->ofsEnd = LittleLong(md3->ofsEnd);

    if (md3->numFrames < 1) {
        ri.Printf(PRINT_WARNING, "R_LoadMD3: %s has no frames\n", mod_name);
        return 0;
    }

    frame = BYTE_OFFSET(md3Frame_t, md3, md3->ofsFrames);
    for (i = 0; i < md3->numFrames; i++, frame++) {
        frame->radius = LittleFloat(&frame->radius);
        for (j = 0; j < 3; j++) {
            frame->bounds[0][j] = LittleFloat(&frame->bounds[0][j]);
            frame->bounds[1][j] = LittleFloat(&frame->bounds[1][j]);
            frame->localOrigin[j] = LittleFloat(&frame->localOrigin[j]);
        }
    }

    tag = BYTE_OFFSET(md3Tag_t, md3, md3->ofsTags);
    for (i = 0; i < md3->numTags * md3->numFrames; i++, tag++) {
        for (j = 0; j < 3; j++) {
            tag->origin[j] = LittleFloat(&tag->origin[j]);
            tag->axis[0][j] = LittleFloat(&tag->axis[0][j]);
            tag->axis[1][j] = LittleFloat(&tag->axis[1][j]);
            tag->axis[2][j] = LittleFloat(&tag->axis[2][j]);
        }
    }

    surf = BYTE_OFFSET(md3Surface_t, md3, md3->ofsSurfaces);
    for (i = 0; i < md3->numSurfaces; i++) {
        md3Shader_t *shader;
        md3Triangle_t *tri;
        md3St_t *st;
        md3XyzNormal_t *xyz;

        surf->ident = LittleLong(surf->ident);
        surf->flags = LittleLong(surf->flags);
        surf->numFrames = LittleLong(surf->numFrames);
        surf->numShaders = LittleLong(surf->numShaders);
        surf->numTriangles = LittleLong(surf->numTriangles);
        surf->ofsTriangles = LittleLong(surf->ofsTriangles);
        surf->numVerts = LittleLong(surf->numVerts);
        surf->ofsShaders = LittleLong(surf->ofsShaders);
        surf->ofsSt = LittleLong(surf->ofsSt);
        surf->ofsXyzNormals = LittleLong(surf->ofsXyzNormals);
        surf->ofsEnd = LittleLong(surf->ofsEnd);

        /* ri.Error does not return in the game */
        if (surf->numVerts > SHADER_MAX_VERTEXES)
            ri.Error(ERR_DROP, "R_LoadMD3: %s has more than %i verts on a surface (%i)", mod_name, SHADER_MAX_VERTEXES,
                     surf->numVerts);
        if (surf->numTriangles * 3 > SHADER_MAX_INDEXES)
            ri.Error(ERR_DROP, "R_LoadMD3: %s has more than %i triangles on a surface (%i)", mod_name,
                     SHADER_MAX_INDEXES / 3, surf->numTriangles);

        /* change to surface identifier, lowercase the name and strip a
         * trailing "_1"-style suffix */
        surf->ident = SF_MD3;
        Q_strlwr(surf->name);
        j = (int)strlen(surf->name);
        if (j > 2 && surf->name[j - 2] == '_')
            surf->name[j - 2] = 0;

        shader = BYTE_OFFSET(md3Shader_t, surf, surf->ofsShaders);
        for (j = 0; j < surf->numShaders; j++, shader++) {
            shader_t *sh = R_FindShader(shader->name, LIGHTMAP_NONE, 1, 1, 1);
            /* defaultShader (OpenMoHAA shader_t +0x50) */
            if (*BYTE_OFFSET(int, sh, 0x50))
                shader->shaderIndex = 0;
            else
                shader->shaderIndex = sh->index;
        }

        tri = BYTE_OFFSET(md3Triangle_t, surf, surf->ofsTriangles);
        for (j = 0; j < surf->numTriangles; j++, tri++) {
            tri->indexes[0] = LittleLong(tri->indexes[0]);
            tri->indexes[1] = LittleLong(tri->indexes[1]);
            tri->indexes[2] = LittleLong(tri->indexes[2]);
        }

        st = BYTE_OFFSET(md3St_t, surf, surf->ofsSt);
        for (j = 0; j < surf->numVerts; j++, st++) {
            st->st[0] = LittleFloat(&st->st[0]);
            st->st[1] = LittleFloat(&st->st[1]);
        }

        xyz = BYTE_OFFSET(md3XyzNormal_t, surf, surf->ofsXyzNormals);
        for (j = 0; j < surf->numVerts * surf->numFrames; j++, xyz++) {
            xyz->xyz[0] = LittleShort(xyz->xyz[0]);
            xyz->xyz[1] = LittleShort(xyz->xyz[1]);
            xyz->xyz[2] = LittleShort(xyz->xyz[2]);
            xyz->normal = LittleShort(xyz->normal);
        }

        surf = BYTE_OFFSET(md3Surface_t, surf, surf->ofsEnd);
    }
    return 1;
}

static int R_LoadMD4(model_t *mod, void *buffer, const char *mod_name)
{
    md4Header_t *pinmodel = (md4Header_t *)buffer, *md4;
    md4LOD_t *lod;
    md4Surface_t *surf;
    int i, j, k, l, version, size, frameSize;

    version = LittleLong(pinmodel->version);
    if (version != MD4_VERSION) {
        ri.Printf(PRINT_WARNING, "R_LoadMD4: %s has wrong version (%i should be %i)\n", mod_name, version, MD4_VERSION);
        return 0;
    }

    mod->type = MOD_ANIM;
    size = LittleLong(pinmodel->ofsEnd);
    mod->dataSize += size;
    md4 = (md4Header_t *)ri.Hunk_Alloc(size);
    mod->animData = md4;
    memcpy(md4, buffer, LittleLong(pinmodel->ofsEnd));

    md4->ident = LittleLong(md4->ident);
    md4->version = LittleLong(md4->version);
    md4->numFrames = LittleLong(md4->numFrames);
    md4->numBones = LittleLong(md4->numBones);
    md4->numLODs = LittleLong(md4->numLODs);
    md4->ofsFrames = LittleLong(md4->ofsFrames);
    md4->ofsLODs = LittleLong(md4->ofsLODs);
    md4->ofsEnd = LittleLong(md4->ofsEnd);

    if (md4->numFrames < 1) {
        ri.Printf(PRINT_WARNING, "R_LoadMD4: %s has no frames\n", mod_name);
        return 0;
    }

    frameSize = (int)offsetof(md4Frame_t, bones) + md4->numBones * 48;
    for (i = 0; i < md4->numFrames; i++) {
        md4Frame_t *frame = BYTE_OFFSET(md4Frame_t, md4, md4->ofsFrames + i * frameSize);
        unsigned b;
        frame->radius = LittleFloat(&frame->radius);
        for (j = 0; j < 3; j++) {
            frame->bounds[0][j] = LittleFloat(&frame->bounds[0][j]);
            frame->bounds[1][j] = LittleFloat(&frame->bounds[1][j]);
            frame->localOrigin[j] = LittleFloat(&frame->localOrigin[j]);
        }
        for (b = 0; b < (unsigned)(md4->numBones * 48) / 4; b++)
            ((float *)frame->bones)[b] = LittleFloat(&((float *)frame->bones)[b]);
    }

    /* Fixed: the original uses one counter (i) for this LOD loop and the
     * surface loop inside it, so after a LOD it goes on only while that
     * LOD's surface count + 1 < numLODs. It then skips LODs (their surfaces
     * keep unresolved shader indexes) or walks past the last LOD record into
     * whatever follows. The LOD loop has its own counter here, as in id
     * Tech 3, and visits exactly numLODs records. */
    lod = BYTE_OFFSET(md4LOD_t, md4, md4->ofsLODs);
    for (l = 0; l < md4->numLODs; l++) {
        surf = BYTE_OFFSET(md4Surface_t, lod, lod->ofsSurfaces);
        for (i = 0; i < lod->numSurfaces; i++) {
            shader_t *sh;
            int *tri;
            md4Vertex_t *v;

            surf->ident = LittleLong(surf->ident);
            surf->numTriangles = LittleLong(surf->numTriangles);
            surf->ofsTriangles = LittleLong(surf->ofsTriangles);
            surf->numVerts = LittleLong(surf->numVerts);
            surf->ofsVerts = LittleLong(surf->ofsVerts);
            surf->ofsEnd = LittleLong(surf->ofsEnd);

            /* the original uses the R_LoadMD3 messages */
            if (surf->numVerts > SHADER_MAX_VERTEXES)
                ri.Error(ERR_DROP, "R_LoadMD3: %s has more than %i verts on a surface (%i)", mod_name, SHADER_MAX_VERTEXES,
                         surf->numVerts);
            if (surf->numTriangles * 3 > SHADER_MAX_INDEXES)
                ri.Error(ERR_DROP, "R_LoadMD3: %s has more than %i triangles on a surface (%i)", mod_name,
                         SHADER_MAX_INDEXES / 3, surf->numTriangles);

            sh = R_FindShader(surf->shader, LIGHTMAP_NONE, 1, 1, 1);
            if (*BYTE_OFFSET(int, sh, 0x50))
                surf->shaderIndex = 0;
            else
                surf->shaderIndex = sh->index;

            tri = BYTE_OFFSET(int, surf, surf->ofsTriangles);
            for (j = 0; j < surf->numTriangles; j++, tri += 3) {
                tri[0] = LittleLong(tri[0]);
                tri[1] = LittleLong(tri[1]);
                tri[2] = LittleLong(tri[2]);
            }

            v = BYTE_OFFSET(md4Vertex_t, surf, surf->ofsVerts);
            for (j = 0; j < surf->numVerts; j++) {
                v->normal[0] = LittleFloat(&v->normal[0]);
                v->normal[1] = LittleFloat(&v->normal[1]);
                v->normal[2] = LittleFloat(&v->normal[2]);
                v->texCoords[0] = LittleFloat(&v->texCoords[0]);
                v->texCoords[1] = LittleFloat(&v->texCoords[1]);
                v->numWeights = LittleLong(v->numWeights);
                for (k = 0; k < v->numWeights; k++) {
                    v->weights[k].boneIndex = LittleLong(v->weights[k].boneIndex);
                    v->weights[k].boneWeight = LittleFloat(&v->weights[k].boneWeight);
                    v->weights[k].offset[0] = LittleFloat(&v->weights[k].offset[0]);
                    v->weights[k].offset[1] = LittleFloat(&v->weights[k].offset[1]);
                    v->weights[k].offset[2] = LittleFloat(&v->weights[k].offset[2]);
                }
                v = (md4Vertex_t *)(void *)&v->weights[v->numWeights];
            }

            surf = BYTE_OFFSET(md4Surface_t, surf, surf->ofsEnd);
        }
        lod = BYTE_OFFSET(md4LOD_t, lod, lod->ofsEnd);
    }
    return 1;
}

/* ---- registration ------------------------------------------------------ */

/* TIKI_FlushAll calls this through the public entry, where _dllmain.cpp
 * installs its RE_RegisterModel detour. */
__declspec(noinline) int __cdecl RE_RegisterModel(const char *name)
{
    model_t *mod;
    void *buf;
    int lod, ident, loaded, numLoaded, hModel;
    char *ext;
    char filename[1024], namebuf[80];

    if (!name || !name[0]) {
        ri.Printf(PRINT_ALL, "RE_RegisterModel: NULL name\n");
        return 0;
    }
    if (strlen(name) >= 64) {
        Com_Printf("Model name exceeds MAX_QPATH\n");
        return 0;
    }

    /* search the currently loaded models */
    for (hModel = 1; hModel < tr.numModels; hModel++) {
        mod = &tr.models[hModel];
        if (!strcmp(mod->name, name)) {
            if (r_registration_active && mod->registrationSequence != r_sequencenumber)
                R_CacheModel(mod);
            return mod->type ? hModel : 0;
        }
    }

    /* allocate a new model_t */
    mod = R_AllocModel();
    if (!mod) {
        ri.Printf(PRINT_WARNING, "RE_RegisterModel: R_AllocModel() failed for '%s'\n", name);
        return 0;
    }
    Q_strncpyz(mod->name, name, 64);
    R_SyncRenderThread();
    hModel = mod->index;
    mod->registrationSequence = r_sequencenumber;

    ext = strrchr(name, '.');
    if (ext && ++ext) {
        if (!Q_stricmp(ext, "spr")) {
            mod->sprite = SPR_RegisterSprite(name);
            strcpy(mod->name, name);
            if (!mod->sprite)
                goto fail;
            mod->dataSize = 0;
            mod->type = MOD_SPRITE;
            GLimp_Suspend();
            return hModel;
        }
        if (!Q_stricmp(ext, "tik")) {
            uint8_t *tiki;
            mod->tikiHandle = ri.TIKI_RegisterTiki(name);
            strcpy(mod->name, name);
            if (mod->tikiHandle < 0)
                goto fail;
            tiki = (uint8_t *)ri.TIKI_GetTiki(mod->tikiHandle);
            if (tiki) {
                int i, j;
                for (i = 0; i < *BYTE_OFFSET(int, tiki, DTIKI_NUM_SURFACES); i++) {
                    dtikisurface_t *surf =
                        BYTE_OFFSET(dtikisurface_t, tiki, *BYTE_OFFSET(int, tiki, DTIKI_SURFACES) + i * (int)sizeof(dtikisurface_t));
                    for (j = 0; j < surf->numskins; j++) {
                        if (!surf->shader[j][0])
                            surf->hShader[j] = 0;
                        else
                            surf->hShader[j] = R_FindShader(surf->shader[j], LIGHTMAP_NONE, !(surf->flags & TIKI_SURF_NOMIPMAPS),
                                                            !(surf->flags & TIKI_SURF_NOPICMIP), 1)->index;
                    }
                }
            }
            mod->type = MOD_TIKI;
            mod->dataSize = 0;
            GLimp_Suspend();
            return hModel;
        }
    }

    /* load the files */
    mod->numLods = 0;
    numLoaded = 0;
    for (lod = MD3_MAX_LODS - 1; lod >= 0; lod--) {
        strcpy(filename, name);
        if (lod != 0) {
            if (strrchr(filename, '.'))
                *strrchr(filename, '.') = 0;
            sprintf(namebuf, "_%d.md3", lod);
            strcat(filename, namebuf);
        }

        ri.FS_ReadFile(filename, &buf);
        if (!buf)
            continue;

        loadmodel = mod;
        ident = LittleLong(*(int *)buf);
        if (ident == MD4_IDENT) {
            loaded = R_LoadMD4(mod, buf, name);
            /* Alice sets the LOD to 3 after an md4 (the md4 slot follows the
             * three md3 slots); the duplicate loop below then copies the md4
             * into md3[0..2]. */
            lod = MD3_MAX_LODS;
        } else {
            if (ident != MD3_IDENT) {
                ri.Printf(PRINT_WARNING, "RE_RegisterModel: unknown fileid for %s\n", name);
                goto fail;
            }
            loaded = R_LoadMD3(mod, lod, buf, name);
        }

        ri.FS_FreeFile(buf);

        if (!loaded) {
            if (lod == 0)
                goto fail;
            break;
        }
        mod->numLods++;
        numLoaded++;
        /* if we have a valid model and are biased so that we won't see any
         * higher detail ones, stop loading them.
         * Fixed: an md4 (lod 3) stops the loop too. The original stops only
         * when r_lodbias >= 3; otherwise the LOD goes back to 2, the same files
         * are read again, the md4 is reached again and resets the LOD, and
         * the loop never ends (in the game it allocates until the hunk runs
         * out). Stopping gives what the original gives with r_lodbias >= 3,
         * its only terminating case. */
        if (lod <= r_lodbias->integer || lod == MD3_MAX_LODS)
            break;
    }

    if (numLoaded) {
        /* duplicate into higher lod spots that weren't loaded, in case the
         * user changes r_lodbias on the fly */
        for (lod--; lod >= 0; lod--) {
            mod->numLods++;
            *ModelLodSlot(mod, lod) = *ModelLodSlot(mod, lod + 1);
        }
        GLimp_Suspend();
        return mod->index;
    }

fail:
    /* we still keep the model_t around, so if the model name is asked for
     * again, we won't bother scanning the filesystem */
    mod->type = MOD_BAD;
    GLimp_Suspend();
    return 0;
}

void __cdecl RE_BeginRegistration(void *glconfigOut)
{
    int i;

    if (!backEndData[0])
        R_Init();

    R_SyncRenderThread();
    for (i = 1; i < tr.numModels; i++) {
        model_t *mod = &tr.models[i];
        if (mod->name[0] && mod->type != MOD_TIKI)
            memset(mod, 0, sizeof(*mod));
    }
    ri.Hunk_Clear();
    memcpy(glconfigOut, &glConfig, 0x1448);
    r_sequencenumber++;
    r_registration_active = 1;
    tr.viewCluster = -1;   /* force markleafs to regenerate */
    R_ClearFlares();
    RE_ClearScene();
    R_SetupShaders();
    R_InitLensFlare();
    tr.registered = 1;
    GLimp_Suspend();
}

/* Frees the models not used since RE_BeginRegistration. */
void __cdecl RE_EndRegistration(void)
{
    int i;

    r_registration_active = 0;
    R_SyncRenderThread();
    RB_ShowImages(1);
    for (i = 1; i < tr.numModels; i++) {
        model_t *mod = &tr.models[i];
        if (mod->name[0] && mod->registrationSequence != r_sequencenumber && mod->registrationSequence != -1) {
            if (mod->type == MOD_TIKI)
                ri.TIKI_FreeTiki(mod->tikiHandle);
            memset(mod, 0, sizeof(*mod));
        }
    }
    R_FreeUnusedImages();
    GLimp_Suspend();
}

void __cdecl R_ModelInit(void)
{
    model_t *mod;

    /* leave a space for NULL model */
    tr.numModels = 0;
    mod = R_AllocModel();
    strcpy(mod->name, "** BAD MODEL **");
    mod->type = MOD_BAD;
}

void __cdecl R_Modellist_f(void)
{
    int i, j, lods, total = 0;

    for (i = 1; i < tr.numModels; i++) {
        model_t *mod = &tr.models[i];
        lods = 1;
        for (j = 1; j < MD3_MAX_LODS; j++)
            if (mod->md3[j] && mod->md3[j] != mod->md3[j - 1])
                lods++;
        ri.Printf(PRINT_ALL, "%8i : (%i) %s\n", mod->dataSize, lods, mod->name);
        total += mod->dataSize;
    }
    ri.Printf(PRINT_ALL, "%8i : Total models\n", total);
}

/* ---- tags and bounds --------------------------------------------------- */

static md3Tag_t *R_GetTag(md3Header_t *mod, int frame, const char *tagName)
{
    md3Tag_t *tag;
    int i;

    if (frame >= mod->numFrames)
        frame = mod->numFrames - 1;   /* it is possible to have a bad frame while changing models */
    tag = BYTE_OFFSET(md3Tag_t, mod, mod->ofsTags + frame * mod->numTags * (int)sizeof(md3Tag_t));
    for (i = 0; i < mod->numTags; i++, tag++)
        if (!strcmp(tag->name, tagName))
            return tag;
    return NULL;
}

/* orientation_t: origin and three axes. */
void __cdecl R_LerpTag(float *tag, int handle, int startFrame, int endFrame, float frac, const char *tagName)
{
    model_t *model = R_GetModelByHandle(handle);
    md3Header_t *md3 = ((md3Header_t *)(model->md3[0]));
    md3Tag_t *start, *end;
    float backLerp;
    int i;

    if (!md3) {
        AxisClear((float (*)[3])(tag + 3));
        tag[0] = tag[1] = tag[2] = 0.0f;
        return;
    }
    start = R_GetTag(md3, startFrame, tagName);
    end = R_GetTag(md3, endFrame, tagName);
    if (!start || !end) {
        AxisClear((float (*)[3])(tag + 3));
        tag[0] = tag[1] = tag[2] = 0.0f;
        return;
    }

    backLerp = (float)(1.0 - frac);
    for (i = 0; i < 3; i++) {
        tag[i] = (float)((double)start->origin[i] * backLerp + (double)end->origin[i] * frac);
        tag[3 + i] = (float)((double)start->axis[0][i] * backLerp + (double)end->axis[0][i] * frac);
        tag[6 + i] = (float)((double)start->axis[1][i] * backLerp + (double)end->axis[1][i] * frac);
        tag[9 + i] = (float)((double)start->axis[2][i] * backLerp + (double)end->axis[2][i] * frac);
    }
    VectorNormalize(tag + 3);
    VectorNormalize(tag + 6);
    VectorNormalize(tag + 9);
}

void __cdecl R_ModelBounds(int handle, float *mins, float *maxs)
{
    model_t *model = R_GetModelByHandle(handle);
    int k;

    if (model->bmodel) {
        const float *bounds = ((const float *)(model->bmodel));
        for (k = 0; k < 3; k++) {
            mins[k] = bounds[k];
        }
        for (k = 0; k < 3; k++)
            maxs[k] = bounds[3 + k];
        return;
    }
    if (model->type == MOD_TIKI) {
        ri.TIKI_CalculateBounds(model->tikiHandle, 1.0f, mins, maxs);
        return;
    }
    if (model->type == MOD_SPRITE) {
        const sprite_t *sprite = ((const sprite_t *)(model->sprite));
        float halfWidth = (float)((double)sprite->scale * sprite->width * 0.5);
        float halfHeight = (float)((double)sprite->height * sprite->scale * 0.5);
        mins[0] = -halfWidth;
        mins[1] = -halfHeight;
        mins[2] = 0.0f;
        maxs[0] = halfWidth;
        maxs[1] = halfHeight;
        maxs[2] = 0.0f;
        return;
    }
    if (model->md3[0]) {
        const md3Header_t *md3 = ((const md3Header_t *)(model->md3[0]));
        const md3Frame_t *frame = BYTE_OFFSET(const md3Frame_t, md3, md3->ofsFrames);
        for (k = 0; k < 3; k++)
            mins[k] = frame->bounds[0][k];
        for (k = 0; k < 3; k++)
            maxs[k] = frame->bounds[1][k];
        return;
    }
    for (k = 2; k >= 0; k--)
        mins[k] = 0.0f;
    for (k = 2; k >= 0; k--)
        maxs[k] = 0.0f;
}

/* The radius of the bounds' farthest corner from the origin; sprites use
 * the larger half extent and TIKI models ri.TIKI_GlobalRadius. */
float __cdecl R_ModelRadius(int handle)
{
    model_t *model = R_GetModelByHandle(handle);
    float bounds[2][3], corner[3], maxRadius;
    int i, k;

    if (model->bmodel) {
        const float *b = ((const float *)(model->bmodel));
        for (k = 0; k < 6; k++)
            bounds[k / 3][k % 3] = b[k];
    } else if (model->type == MOD_TIKI) {
        return ri.TIKI_GlobalRadius(model->tikiHandle);
    } else if (model->type == MOD_SPRITE) {
        const sprite_t *sprite = ((const sprite_t *)(model->sprite));
        float halfWidth = (float)((double)sprite->width * sprite->scale * 0.5);
        float halfHeight = (float)((double)sprite->height * sprite->scale * 0.5);
        return halfHeight < halfWidth ? halfWidth : halfHeight;
    } else if (model->md3[0]) {
        const md3Header_t *md3 = ((const md3Header_t *)(model->md3[0]));
        const float *b = BYTE_OFFSET(const float, md3, md3->ofsFrames);
        for (k = 0; k < 6; k++)
            bounds[k / 3][k % 3] = b[k];
    } else {
        return 0.0f;
    }

    maxRadius = 0.0f;
    for (i = 0; i < 8; i++) {
        float r;
        corner[0] = bounds[i & 1][0];
        corner[1] = bounds[(i >> 1) & 1][1];
        corner[2] = bounds[(i >> 2) & 1][2];
        r = VectorLength(corner);
        if (maxRadius < r)
            maxRadius = r;
    }
    return maxRadius;
}

int __cdecl TIKI_GetHandle(int handle)
{
    model_t *model = R_GetModelByHandle(handle);

    if (model->type == MOD_TIKI)
        return model->tikiHandle;
    return -1;
}

/* Frees and re-registers every TIKI model (in the slot R_AllocModel finds
 * for it). */
void __cdecl TIKI_FlushAll(void)
{
    char name[128];
    int i;

    for (i = 1; i < tr.numModels; i++) {
        model_t *mod = &tr.models[i];
        if (mod->name[0] && mod->type == MOD_TIKI) {
            strcpy(name, mod->name);
            ri.TIKI_FreeTiki(mod->tikiHandle);
            memset(mod, 0, sizeof(*mod));
            RE_RegisterModel(name);
        }
    }
}
