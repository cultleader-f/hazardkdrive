/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

#include <stdint.h>
#include <string.h>
#include "tr_local.h"

/* The original scene object supplied these zero-initialized common symbols. */
int r_firstSceneDrawSurf = 0, r_firstSceneSpriteSurf = 0;
int r_numdlights = 0, r_firstSceneDlight = 0;
int r_numentities = 0, r_firstSceneEntity = 0;
int r_numsprites = 0, r_firstSceneSprite = 0;
int r_numpolys = 0, r_firstScenePoly = 0, r_numpolyverts = 0;

/* Alice values: RDF_NOWORLDMODEL and REFENTITYNUM_WORLD (polygons are drawn
 * as the world entity); the GLHW_* types that disable dynamic lights are in
 * alice_glconfig.h. */
enum
{
    ENTITYNUM_SHIFT = 12
};

/* R_AddPolygonSurfaces tests the RE_AddPolyToScene flags as renderfx bits. */

void __cdecl RE_RenderScene(const refdef_t *fd)
{
    viewParms_t view;
    backEndData_t *backend;
    int startTime, changed = 0, i;
    if (tr.registered == 0)
        return;
    GLimp_LogComment("====== RE_RenderScene =====\n");
    if (r_norefresh->integer != 0)
        return;
    startTime = ri.Milliseconds();
    if (!tr.world && !(fd->rdflags & RDF_NOWORLDMODEL))
        ri.Error(1, "R_RenderScene: NULL worldmodel");
    memcpy(tr.refdef.text, fd->text, sizeof(tr.refdef.text));
    TIKI_Skel_boneindex = 0;
    backEnd.projection2D = 0;
    /* x .. rdflags are copied as one block. */
    memcpy(&tr.refdef, fd, offsetof(refdef_t, areamask));
    tr.refdef.refdefTail1bc = fd->extension1bc;
    tr.refdef.areamaskModified = 0;
    if (!(fd->rdflags & RDF_NOWORLDMODEL))
    {
        for (i = 0; i < 8; ++i)
        {
            int value, old;
            memcpy(&value, fd->areamask + i * 4, 4);
            memcpy(&old, tr.refdef.areamask + i * 4, 4);
            changed |= value ^ old;
            memcpy(tr.refdef.areamask + i * 4, &value, 4);
        }
        tr.refdef.areamaskModified = changed != 0;
    }
    /* sky_portal .. sky_axis are copied as one block. */
    memcpy(&tr.refdef.sky_portal, &fd->sky_portal, offsetof(refdef_t, extension1bc) - offsetof(refdef_t, sky_portal));
    backend = backEndData[tr.smpFrame];
    tr.refdef.numDrawSurfs = r_firstSceneDrawSurf;
    tr.refdef.numSpriteSurfs = r_firstSceneSpriteSurf;
    tr.refdef.spriteSurfs = backend->spriteSurfs;
    tr.refdef.floatTime = (float)((double)tr.refdef.time * 0.001);
    tr.refdef.num_entities = r_numentities - r_firstSceneEntity;
    tr.refdef.entities = &backend->entities[r_firstSceneEntity];
    tr.refdef.num_sprites = r_numsprites - r_firstSceneSprite;
    tr.refdef.sprites = &backend->sprites[r_firstSceneSprite];
    tr.refdef.num_dlights = r_numdlights - r_firstSceneDlight;
    tr.refdef.dlights = &backend->dlights[r_firstSceneDlight];
    tr.refdef.numPolys = r_numpolys - r_firstScenePoly;
    tr.refdef.polys = &backend->polys[r_firstScenePoly];
    tr.refdef.drawSurfs = backend->drawSurfs;
    if (!r_dynamiclight->integer || r_vertexLight->integer == 1 ||
        glConfig.hardwareType == GLHW_PERMEDIA2)
        tr.refdef.num_dlights = 0;
    ++tr.frameSceneNum;
    ++tr.sceneCount;
    tr.skyRendered = 0;
    tr.portalRendered = 0;
    memset(&view, 0, sizeof(view));
    memcpy(view.known.origin, fd->vieworg, sizeof(view.known.origin));
    memcpy(view.known.axis, fd->viewaxis, sizeof(view.known.axis));
    memcpy(view.known.pvsOrigin, fd->vieworg, sizeof(view.known.pvsOrigin));
    view.known.viewportX = fd->x;
    view.known.viewportY = glConfig.vidHeight - fd->height - tr.refdef.y;
    view.known.viewportWidth = tr.refdef.width;
    view.known.viewportHeight = fd->height;
    memcpy(&view.known.fovX, &tr.refdef.fov_x, 2 * sizeof(float));
    /* farplane_distance and farplane_color are copied as one 16-byte block. */
    memcpy(&view.farplane_distance, &fd->farplane_distance, 4 * sizeof(float));
    view.farplane_cull = fd->farplane_cull;
    R_RenderView(&view);
    r_firstSceneDrawSurf = tr.refdef.numDrawSurfs;
    r_firstSceneSpriteSurf = tr.refdef.numSpriteSurfs;
    r_firstSceneEntity = r_numentities;
    r_firstSceneSprite = r_numsprites;
    r_firstSceneDlight = r_numdlights;
    r_firstScenePoly = r_numpolys;
    tr.frontEndMsec += ri.Milliseconds() - startTime;
}

void __cdecl RE_AddPolyToScene(int shader, int count, const polyVert_t *vertices, int flags)
{
    srfPoly_t *poly;
    const world_t *world;
    float mins[3], maxs[3];
    int i, axis, fogIndex, fogCount;
    if (tr.registered == 0)
        return;
    if (r_numpolyverts + count > MAX_POLYVERTS || r_numpolys >= MAX_POLYS)
    {
        ri.Printf(3, "Exceeded MAX POLYS\n");
        return;
    }
    poly = &backEndData[tr.smpFrame]->polys[r_numpolys];
    poly->surfaceType = SF_POLY;
    poly->hShader = shader;
    poly->numVerts = count;
    poly->verts = &backEndData[tr.smpFrame]->polyVerts[r_numpolyverts];
    poly->flags = (uint32_t)flags;
    memcpy(((polyVert_t *)(poly->verts)), vertices, count * sizeof(polyVert_t));
    world = ((const world_t *)(tr.world));
    r_numpolyverts += count;
    ++r_numpolys;
    fogIndex = 0;
    if (world->numfogs != 1 && tr.renderingSkyPortal == 0)
    {
        const polyVert_t *copied = ((const polyVert_t *)(poly->verts));
        for (axis = 0; axis < 3; ++axis)
            mins[axis] = maxs[axis] = copied[0].xyz[axis];
        for (i = 1; i < count; ++i)
            AddPointToBounds(copied[i].xyz, mins, maxs);
        world = ((const world_t *)(tr.world));
        fogCount = world->numfogs;
        fogIndex = 1;
        for (; fogIndex < fogCount; ++fogIndex)
        {
            const fog_t *fog = ((const fog_t *)(world->fogs)) + fogIndex;
            for (axis = 0; axis < 3; ++axis)
            {
                if (!(fog->bounds[0][axis] <= maxs[axis]) ||
                    !(fog->bounds[1][axis] >= mins[axis]))
                    break;
            }
            if (axis == 3)
                break;
        }
        if (fogIndex == fogCount)
            fogIndex = 0;
    }
    poly->fogIndex = fogIndex;
}

void __cdecl R_AddPolygonSurfaces(void)
{
    srfPoly_t *poly = ((srfPoly_t *)(tr.refdef.polys));
    int view = tr.view.known.isPortal;
    int i = 0;
    tr.currentEntityNum = ENTITYNUM_WORLD;
    tr.shiftedEntityNum = ENTITYNUM_WORLD << ENTITYNUM_SHIFT;
    while (i < tr.refdef.numPolys)
    {
        uint32_t flags = poly->flags;
        int portal = tr.renderingSkyPortal;
        if (!(flags & RF_THIRD_PERSON) || view != 0)
        {
            if ((portal != 0) == ((flags & RF_SKYENTITY) != 0))
            {
                if ((view != 0 && (flags & (RF_PORTALENTITY | RF_DUALENTITY)) != 0) ||
                    (view == 0 && (flags & RF_PORTALENTITY) == 0))
                {
                    void *shader = R_GetShaderByHandle(poly->hShader);
                    R_AddDrawSurf(poly, shader, poly->fogIndex, 0);
                    view = tr.view.known.isPortal;
                }
            }
        }
        ++i;
        ++poly;
    }
}

void __cdecl R_ToggleSmpFrame(void)
{
    int frame = tr.smpFrame;
    if (r_smp->integer == 0)
        frame = 0;
    else
        frame ^= 1;
    tr.smpFrame = frame;
    backEndData[frame]->commandsUsed = 0;
    r_firstSceneDrawSurf = 0;
    r_firstSceneSpriteSurf = 0;
    r_numdlights = 0;
    r_firstSceneDlight = 0;
    r_numentities = 0;
    r_firstSceneEntity = 0;
    r_numsprites = 0;
    r_firstSceneSprite = 0;
    r_numpolys = 0;
    r_firstScenePoly = 0;
    r_numpolyverts = 0;
}

void __cdecl RE_ClearScene(void)
{
    r_firstSceneDlight = r_numdlights;
    r_firstSceneEntity = r_numentities;
    r_firstSceneSprite = r_numsprites;
    r_firstScenePoly = r_numpolys;
}

trRefEntity_t *__cdecl RE_GetRenderEntity(int entityNumber)
{
    int i;
    backEndData_t *backend = backEndData[tr.smpFrame];
    for (i = 0; i < r_numentities; i++)
    {
        if (backend->entities[i].e.entityNumber == entityNumber)
            return &backend->entities[i];
    }
    return 0;
}

/* The original rejects entities at 0x3fd (REFENTITYNUM_WORLD - 1), two short of the array. */
enum
{
    SCENE_ENTITY_LIMIT = ENTITYNUM_WORLD - 1
};

void __cdecl RE_AddRefEntityToScene(const refEntity_t *entity)
{
    int count;
    trRefEntity_t *record;
    if (tr.registered == 0)
        return;
    count = r_numentities;
    if (count >= SCENE_ENTITY_LIMIT)
        return;
    /* Signed compare, as in the original; if Error returns, the record is still added. */
    if ((int32_t)entity->reType >= 8)
    {
        ri.Error(1, "RE_AddRefEntityToScene: bad reType %i", (int32_t)entity->reType);
        count = r_numentities;
    }
    record = &backEndData[tr.smpFrame]->entities[count];
    memcpy(&record->e, entity, sizeof(record->e));
    record->lightingCalculated = 0;
    r_numentities = count + 1;
}

void __cdecl RE_AddRefSpriteToScene(const refEntity_t *entity)
{
    refSprite_t *sprite;
    int count;
    if (tr.registered == 0)
        return;
    count = r_numsprites;
    if (count >= MAX_SPRITES)
        return;
    sprite = &backEndData[tr.smpFrame]->sprites[count];
    /* Bit copies: none of these values pass through float registers in the original. */
    sprite->surftype = SF_SPRITE;
    sprite->hModel = entity->hModel;
    memcpy(sprite->origin, entity->origin, sizeof(sprite->origin));
    memcpy(&sprite->scale, &entity->scale, sizeof(sprite->scale));
    memcpy(sprite->axis, entity->axis, sizeof(sprite->axis));
    memcpy(sprite->shaderRGBA, entity->shaderRGBA, sizeof(sprite->shaderRGBA));
    sprite->byte44 = (uint8_t)entity->frame;
    sprite->renderfx = entity->renderfx;
    memcpy(&sprite->shaderTime, &entity->shaderTime, sizeof(sprite->shaderTime));
    r_numsprites = count + 1;
}

void __cdecl RE_AddLightToScene(const float *origin, float intensity, uint32_t red, uint32_t green, uint32_t blue, uint32_t type)
{
    int count;
    dlight_t *light;
    if (tr.registered == 0)
        return;
    count = r_numdlights;
    if (count >= MAX_DLIGHTS || intensity < 0.0f || intensity == 0.0f)
        return;
    if (glConfig.hardwareType == GLHW_RIVA128 || glConfig.hardwareType == GLHW_PERMEDIA2)
        return;
    light = &backEndData[tr.smpFrame]->dlights[count];
    r_numdlights = count + 1;
    memcpy(light->origin, origin, sizeof(light->origin));
    /* The colour arguments are float bit patterns passed through unchanged. */
    memcpy(&light->color[0], &red, 4);
    memcpy(&light->color[1], &green, 4);
    memcpy(&light->color[2], &blue, 4);
    memcpy(&light->radius, &intensity, 4);
    light->type = type;
}
