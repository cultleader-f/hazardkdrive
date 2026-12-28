/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

/* tr_world: world and brush-model surface selection (PVS, frustum, face
 * culling and dynamic-light masks). The structure follows id Tech 3 /
 * OpenMoHAA tr_world.c; the Alice differences are noted where they occur. */
#include <stdint.h>
#include <stddef.h>
#include "tr_local.h"

/* CULL_* and BoxOnPlaneSide results, RDF_NOWORLDMODEL, the world entity,
 * CONTENTS_SOLID, ERR_DROP and PRINT_ALL: the id Tech 3 values. */
enum
{
    SIDE_FRONT = 1,
    SIDE_BACK = 2
};
enum
{
    ENTITYNUM_SHIFT = 12
};
/* R_AddWorldSurfaces tests all five frustum planes (id Tech 3 uses four). */
enum
{
    WORLD_PLANE_BITS = 31,
    MAX_WORLD_DLIGHTS = 32
};

/* Bit i of a dlight mask. The original rotates the mask left once per light,
 * which equals 1 << (i & 31); at most 32 lights reach these loops. */
static uint32_t dlight_bit(int i)
{
    return 1u << (i & 31);
}

/* DotProduct(a, b) evaluated as the original x87 code does: float products
 * summed in double precision, left to right. */
static double dot_double(const float *a, const float *b)
{
    return (double)a[0] * b[0] + (double)a[1] * b[1] + (double)a[2] * b[2];
}

static int R_CullTriSurf(srfTriangles_t *tri)
{
    return R_CullLocalBox((const float (*)[3])tri->bounds) == CULL_OUT;
}

static int R_CullGrid(srfGridMesh_t *grid)
{
    int sphereCull, boxCull;

    if (r_nocurves->integer)
        return 1;
    if (tr.currentEntityNum != ENTITYNUM_WORLD)
        sphereCull = R_CullLocalPointAndRadius(grid->localOrigin, grid->meshRadius);
    else
        sphereCull = R_CullPointAndRadius(grid->localOrigin, grid->meshRadius);

    if (sphereCull == CULL_OUT) {
        tr.pc.c_sphere_cull_patch_out++;
        return 1;
    }
    if (sphereCull == CULL_CLIP) {
        tr.pc.c_sphere_cull_patch_clip++;
        boxCull = R_CullLocalBox((const float (*)[3])grid->meshBounds);
        if (boxCull == CULL_OUT) {
            tr.pc.c_box_cull_patch_out++;
            return 1;
        }
        if (boxCull == CULL_IN)
            tr.pc.c_box_cull_patch_in++;
        else
            tr.pc.c_box_cull_patch_clip++;
        return 0;
    }
    tr.pc.c_sphere_cull_patch_in++;
    return 0;
}

/* Back-face culls a face against tr.or.viewOrigin with an 8-unit margin.
 * The dot product is rounded to float; the margin is applied in double. */
static int R_CullSurface(int32_t *surface, const shader_t *shader)
{
    const srfSurfaceFace_t *face;
    float d;

    if (r_nocull->integer)
        return 0;
    if (*surface == SF_GRID)
        return R_CullGrid((srfGridMesh_t *)surface);
    if (*surface == SF_TRIANGLES)
        return R_CullTriSurf((srfTriangles_t *)surface);
    if (*surface != SF_FACE)
        return 0;
    if (shader->cullType == CT_TWO_SIDED)
        return 0;
    if (!r_facePlaneCull->integer)
        return 0;

    face = (const srfSurfaceFace_t *)surface;
    d = (float)dot_double(tr.viewOrigin, face->plane.normal);
    if (shader->cullType == CT_FRONT_SIDED)
        return d < (double)face->plane.dist - 8.0;
    return d > (double)face->plane.dist + 8.0;
}

static uint32_t R_DlightFace(srfSurfaceFace_t *face, uint32_t dlightBits)
{
    const dlight_t *dlights = ((const dlight_t *)(tr.refdef.dlights));
    int i;

    for (i = 0; i < tr.refdef.num_dlights; i++) {
        const dlight_t *dl = &dlights[i];
        float d;
        if (!(dlightBits & dlight_bit(i)))
            continue;
        d = (float)(dot_double(dl->transformed, face->plane.normal) - face->plane.dist);
        if (d < -dl->radius || d > dl->radius)
            dlightBits &= ~dlight_bit(i);
    }
    if (!dlightBits)
        tr.pc.c_dlightSurfacesCulled++;
    face->dlightBits[tr.smpFrame] = dlightBits;
    return dlightBits;
}

/* The light's extent is compared unrounded (double) with the mesh bounds. */
static uint32_t R_DlightGrid(srfGridMesh_t *grid, uint32_t dlightBits)
{
    const dlight_t *dlights = ((const dlight_t *)(tr.refdef.dlights));
    int i;

    for (i = 0; i < tr.refdef.num_dlights; i++) {
        const dlight_t *dl = &dlights[i];
        int axis;
        if (!(dlightBits & dlight_bit(i)))
            continue;
        for (axis = 0; axis < 3; axis++) {
            if ((double)dl->transformed[axis] - dl->radius > grid->meshBounds[1][axis] ||
                (double)dl->transformed[axis] + dl->radius < grid->meshBounds[0][axis]) {
                dlightBits &= ~dlight_bit(i);
                break;
            }
        }
    }
    if (!dlightBits)
        tr.pc.c_dlightSurfacesCulled++;
    grid->dlightBits[tr.smpFrame] = dlightBits;
    return dlightBits;
}

static uint32_t R_DlightTrisurf(srfTriangles_t *tri, uint32_t dlightBits)
{
    tri->dlightBits[tr.smpFrame] = dlightBits;
    return dlightBits;
}

static uint32_t R_DlightSurface(msurface_t *surf, uint32_t dlightBits)
{
    int32_t *data = ((int32_t *)(surf->data));

    if (*data == SF_FACE)
        dlightBits = R_DlightFace((srfSurfaceFace_t *)data, dlightBits);
    else if (*data == SF_GRID)
        dlightBits = R_DlightGrid((srfGridMesh_t *)data, dlightBits);
    else if (*data == SF_TRIANGLES)
        dlightBits = R_DlightTrisurf((srfTriangles_t *)data, dlightBits);
    else
        return 0;
    if (dlightBits)
        tr.pc.c_dlightSurfaces++;
    return dlightBits;
}

/* Alice passes R_AddDrawSurf only whether any light touches the surface. */
static void R_AddWorldSurface(msurface_t *surf, uint32_t dlightBits)
{
    shader_t *shader;

    if (surf->viewCount == tr.viewCount)
        return;
    surf->viewCount = tr.viewCount;
    if (R_CullSurface(((int32_t *)(surf->data)), ((const shader_t *)(surf->shader))))
        return;
    if (dlightBits)
        dlightBits = R_DlightSurface(surf, dlightBits) != 0;
    shader = ((shader_t *)(surf->shader));
    if (shader && shader->isPortalSky) {
        R_Sky_AddSurf(surf);
        return;
    }
    R_AddDrawSurf(((void *)(surf->data)), shader, surf->fogIndex, (int)dlightBits);
}

/* Alice skips brush models flagged RF_THIRD_PERSON outside portal views. */
void __cdecl R_AddBrushModelSurfaces(trRefEntity_t *ent)
{
    bmodel_t *bmodel;
    int i;

    if ((ent->e.renderfx & RF_THIRD_PERSON) && !tr.view.known.isPortal)
        return;
    bmodel = ((bmodel_t *)(R_GetModelByHandle(ent->e.hModel)->bmodel));
    if (R_CullLocalBox((const float (*)[3])bmodel->bounds) == CULL_OUT)
        return;
    R_DlightBmodel(bmodel);
    for (i = 0; i < bmodel->numSurfaces; i++) {
        msurface_t *surf = ((msurface_t *)(bmodel->firstSurface)) + i;
        R_AddWorldSurface(surf, (uint32_t)((trRefEntity_t *)(tr.currentEntity))->needDlights);
    }
}

/* Returns nonzero when the node is completely outside the frustum plane. */
static int cull_node_plane(const mnode_t *node, int plane, int *planeBits)
{
    int r = BoxOnPlaneSide((float *)node->mins, (float *)node->maxs, (cplane_t *)&tr.view.known.frustum[plane]);
    if (r == SIDE_BACK)
        return 1;
    if (r == SIDE_FRONT)
        *planeBits &= ~(1 << plane);    /* all descendants are in front too */
    return 0;
}

/* Unlike id Tech 3, the dlight mask is passed down unchanged, frustum[4] is
 * tested only while tr.viewParms.extraFrustumPlanes is set, and each leaf is
 * recorded as portalsky.cntNode before its surfaces are added. */
static void R_RecursiveWorldNode(mnode_t *node, int planeBits, uint32_t dlightBits)
{
    const uint32_t *mark;
    int c;

    for (;;) {
        if (node->visframe != tr.visCount)
            return;
        if (!r_nocull->integer) {
            int plane;
            for (plane = 0; plane < 4; plane++)
                if ((planeBits & (1 << plane)) && cull_node_plane(node, plane, &planeBits))
                    return;
            if (tr.view.known.extraFrustumPlanes && (planeBits & 16) && cull_node_plane(node, 4, &planeBits))
                return;
        }
        if (node->contents != -1)
            break;
        R_RecursiveWorldNode(((mnode_t *)(node->children[0])), planeBits, dlightBits);
        node = ((mnode_t *)(node->children[1]));    /* tail recursion */
    }

    tr.pc.c_leafs++;
    for (c = 0; c < 3; c++) {
        if (node->mins[c] < tr.view.known.visBounds[0][c])
            tr.view.known.visBounds[0][c] = node->mins[c];
    }
    for (c = 0; c < 3; c++) {
        if (node->maxs[c] > tr.view.known.visBounds[1][c])
            tr.view.known.visBounds[1][c] = node->maxs[c];
    }
    tr.skyBoundsNode = node;

    mark = ((const uint32_t *)(node->markSurfaces));
    c = node->numMarkSurfaces;
    while (c) {
        c--;
        R_AddWorldSurface(((msurface_t *)(*mark)), dlightBits);
        mark++;
    }
}

mnode_t *__cdecl R_PointInLeaf(const float *p)
{
    mnode_t *node;

    if (!tr.world)
        ri.Error(ERR_DROP, "R_PointInLeaf: bad model");
    node = ((mnode_t *)(((world_t *)(tr.world))->nodes));
    while (node->contents == -1) {
        const cplane_t *plane = ((const cplane_t *)(node->plane));
        float d = (float)(dot_double(p, plane->normal) - plane->dist);
        node = ((mnode_t *)(node->children[d > 0.0f ? 0 : 1]));
    }
    return node;
}

/* Like id Tech 3, this reads tr.world without a NULL check; its only caller
 * has already passed R_PointInLeaf's check. */
static const uint8_t *R_ClusterPVS(int cluster)
{
    const world_t *world = ((const world_t *)(tr.world));

    if (!world || !world->vis || cluster < 0 || cluster >= world->numClusters)
        return ((const uint8_t *)(world->novis));
    return ((const uint8_t *)(world->vis)) + cluster * world->clusterBytes;
}

static void R_MarkLeaves(void)
{
    static int s_lastRenderingSkyPortal = -1;
    static int s_lastNovis = -1;
    const mnode_t *leaf;
    const world_t *world;
    const uint8_t *vis;
    mnode_t *nodes;
    int cluster, i;

    if (r_lockpvs->integer)
        return;

    leaf = R_PointInLeaf(tr.view.known.pvsOrigin);
    cluster = leaf->cluster;
    if (tr.viewCluster == cluster && !tr.refdef.areamaskModified && !r_showcluster->modified &&
        s_lastRenderingSkyPortal == tr.renderingSkyPortal && s_lastNovis == r_novis->integer)
        return;
    s_lastRenderingSkyPortal = tr.renderingSkyPortal;
    s_lastNovis = r_novis->integer;
    if (r_showcluster->modified || r_showcluster->integer) {
        r_showcluster->modified = 0;
        if (r_showcluster->integer)
            ri.Printf(PRINT_ALL, "cluster:%i  area:%i\n", cluster, leaf->area);
    }

    tr.visCount++;
    tr.viewCluster = cluster;

    /* Even with r_novis 1, keep real PVS for the sky portal so the main world
     * isn't drawn inside the skybox view. */
    if ((r_novis->integer && !tr.renderingSkyPortal) || tr.viewCluster == -1) {
        world = ((const world_t *)(tr.world));
        for (i = 0; i < world->numnodes; i++) {
            nodes = ((mnode_t *)(world->nodes));
            if (nodes[i].contents != CONTENTS_SOLID)
                nodes[i].visframe = tr.visCount;
        }
        return;
    }

    vis = R_ClusterPVS(tr.viewCluster);
    world = ((const world_t *)(tr.world));
    nodes = ((mnode_t *)(world->nodes));
    for (i = 0; i < world->numnodes; i++) {
        mnode_t *parent;
        cluster = nodes[i].cluster;
        if (cluster < 0 || cluster >= world->numClusters)
            continue;
        if (!(vis[cluster >> 3] & (1 << (cluster & 7))))
            continue;
        if (!tr.renderingSkyPortal && tr.refdef.areamask[nodes[i].area >> 3] & (1 << (nodes[i].area & 7)))
            continue;    /* not visible */
        parent = &nodes[i];
        do {
            if (parent->visframe == tr.visCount)
                break;
            parent->visframe = tr.visCount;
            parent = ((mnode_t *)(parent->parent));
        } while (parent);
        world = ((const world_t *)(tr.world));
    }
}

/* Alice clamps the scene to 32 lights here and leaves lights with
 * DLIGHT_NO_WORLD out of the world surfaces' mask. */
void __cdecl R_AddWorldSurfaces(void)
{
    const dlight_t *dlights;
    uint32_t dlightBits = 0;
    int i;

    if (!r_drawworld->integer)
        return;
    if (tr.refdef.rdflags & RDF_NOWORLDMODEL)
        return;

    tr.currentEntityNum = ENTITYNUM_WORLD;
    tr.shiftedEntityNum = ENTITYNUM_WORLD << ENTITYNUM_SHIFT;

    R_MarkLeaves();
    ClearBounds(tr.view.known.visBounds[0], tr.view.known.visBounds[1]);

    if (tr.refdef.num_dlights > MAX_WORLD_DLIGHTS)
        tr.refdef.num_dlights = MAX_WORLD_DLIGHTS;
    dlights = ((const dlight_t *)(tr.refdef.dlights));
    for (i = 0; i < tr.refdef.num_dlights; i++) {
        if (!(dlights[i].type & DLIGHT_NO_WORLD))
            dlightBits |= 1u << i;
    }
    R_RecursiveWorldNode(((mnode_t *)(((world_t *)(tr.world))->nodes)),
                         WORLD_PLANE_BITS, dlightBits);
}
