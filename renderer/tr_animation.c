/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include "tr_local.h"

/* Private views of Alice's animation file data (loaded by the model code;
 * offsets are relative to the loaded blocks, not shared renderer state). */
#pragma pack(push, 4)
typedef struct {
    unsigned char opaque00[0x58];
    int surface_list_offset;         /* 0x58, relative to the animation data */
} anim_data_view_t;

typedef struct {
    int count;                       /* 0x00 */
    int first_surface_offset;        /* 0x04, relative to the list */
} anim_surface_list_view_t;

typedef struct {
    unsigned char opaque00[0x4c];
    int num_xyz;                     /* 0x4c */
    int frames_offset;               /* 0x50, relative to model header */
} anim_model_view_t;

typedef struct {
    unsigned char opaque00[0x84];
    int shader_handle;               /* 0x84 */
    int model_offset;                /* 0x88, relative to surface */
    int num_vertices;                /* 0x8c */
    int vertex_data_offset;          /* 0x90, relative to surface */
    int num_triangles;               /* 0x94 */
    int index_data_offset;           /* 0x98, relative to surface */
    unsigned char opaque9c[0x08];
    int next_surface_offset;         /* 0xa4, relative to surface */
} anim_surface_view_t;

typedef struct {
    int bone;                        /* 0x00 */
    float influence;                 /* 0x04 */
    float offset[3];                 /* 0x08: position in bone space */
} anim_weight_view_t;

typedef struct {
    unsigned char opaque00[0x0c];
    float normal[3];                 /* 0x0c */
    float texcoord[2];               /* 0x18 */
    int num_weights;                 /* 0x20 */
    anim_weight_view_t weights[1];   /* 0x24, variable count */
} anim_weighted_vertex_view_t;

/* Per-frame bone data: a 0x38-byte header, then 3x4 matrices. */
enum
{
    ANIM_FRAME_HEADER_BYTES = 0x38,
    ANIM_BONE_FLOATS = 12
};
#pragma pack(pop)

typedef char anim_surface_model_offset[(offsetof(anim_surface_view_t, model_offset) == 0x88) ? 1 : -1];
typedef char anim_surface_indices_offset[(offsetof(anim_surface_view_t, index_data_offset) == 0x98) ? 1 : -1];
typedef char anim_vertex_weights_offset[(offsetof(anim_weighted_vertex_view_t, weights) == 0x24) ? 1 : -1];
typedef char anim_weight_size[(sizeof(anim_weight_view_t) == 0x14) ? 1 : -1];
typedef char anim_surface_next_offset[(offsetof(anim_surface_view_t, next_surface_offset) == 0xa4) ? 1 : -1];

/* ent is not used: the model comes from tr.currentModel */
void __cdecl R_AddAnimSurfaces(trRefEntity_t *ent)
{
    const model_t *model = ((const model_t *)(tr.currentModel));
    const anim_data_view_t *anim_data = ((const anim_data_view_t *)(model->animData));
    const anim_surface_list_view_t *list = (const anim_surface_list_view_t *)
        ((const unsigned char *)anim_data + anim_data->surface_list_offset);
    int count = list->count;
    anim_surface_view_t *surface = (anim_surface_view_t *)
        ((unsigned char *)(uintptr_t)list + list->first_surface_offset);
    int i;

    (void)ent;
    for (i = 0; i < count; ++i) {
        int stride = surface->next_surface_offset;
        R_AddDrawSurf(surface, R_GetShaderByHandle(surface->shader_handle), 0, 0);
        surface = (anim_surface_view_t *)((unsigned char *)surface + stride);
    }
}

static void lerp_frame_vertices(float *out, const float *old_frame,
                                const float *frame, int num_xyz, float back_lerp)
{
    int i;
    float front_lerp = 1.0f - back_lerp;
    int count = num_xyz * ANIM_BONE_FLOATS;
    const float *old_values = old_frame + ANIM_FRAME_HEADER_BYTES / sizeof(float);
    const float *new_values = frame + ANIM_FRAME_HEADER_BYTES / sizeof(float);
    for (i = 0; i < count; ++i)
        out[i] = old_values[i] * back_lerp + new_values[i] * front_lerp;
}

void __cdecl RB_SurfaceAnim(void *surf)
{
    anim_surface_view_t *surface = (anim_surface_view_t *)surf;
    const refEntity_t *entity = &((const trRefEntity_t *)(backEnd.currentEntity))->e;
    anim_model_view_t *model = (anim_model_view_t *)((unsigned char *)surface + surface->model_offset);
    int num_xyz = model->num_xyz;
    int frame_stride = num_xyz * ANIM_BONE_FLOATS * (int)sizeof(float) + ANIM_FRAME_HEADER_BYTES;
    unsigned char *frames_base = (unsigned char *)model + model->frames_offset;
    unsigned char *new_frame = frames_base + (int16_t)entity->frame * frame_stride;
    unsigned char *old_frame = frames_base + (int16_t)entity->oldframe * frame_stride;
    int num_vertices = surface->num_vertices;
    int num_triangles = surface->num_triangles;
    int num_indices = num_triangles * 3;
    const uint32_t *source_indices = (const uint32_t *)((unsigned char *)surface + surface->index_data_offset);
    const unsigned char *vertices = (const unsigned char *)surface + surface->vertex_data_offset;
    int base_index = tess.numIndices;
    int base_vertex = tess.numVertices;
    float back_lerp = entity->frame == entity->oldframe ? 0.0f : entity->backlerp;
    float interpolated[1536];
    const float *frame_vertices;
    int i;

    RB_CheckOverflow(num_vertices, num_indices);
    for (i = 0; i < num_indices; ++i)
        tess.indices[base_index + i] = (int32_t)(source_indices[i] + (uint32_t)base_vertex);
    tess.numIndices = base_index + num_indices;

    /* Deliberate deviation: the original interpolates into a 128-bone stack
       buffer without checking num_xyz, overflowing it for larger models. The
       C draws such a surface from the new frame without interpolation, as
       the original does when back_lerp is 0. */
    if (back_lerp != 0.0f && num_xyz <= 128) {
        lerp_frame_vertices(interpolated, (const float *)old_frame,
                            (const float *)new_frame, num_xyz, back_lerp);
        frame_vertices = interpolated;
    } else {
        frame_vertices = (const float *)(new_frame + ANIM_FRAME_HEADER_BYTES);
    }

    for (i = 0; i < num_vertices; ++i) {
        const anim_weighted_vertex_view_t *vertex = (const anim_weighted_vertex_view_t *)vertices;
        int weight_count = vertex->num_weights;
        float position[3] = { 0.0f, 0.0f, 0.0f };
        float normal[3] = { 0.0f, 0.0f, 0.0f };
        int j;
        for (j = 0; j < weight_count; ++j) {
            const anim_weight_view_t *weight = &vertex->weights[j];
            float influence = weight->influence;
            const float *matrix = frame_vertices + weight->bone * ANIM_BONE_FLOATS;
            float px = vertex->normal[0];
            float py = vertex->normal[1];
            float pz = vertex->normal[2];
            float qx = weight->offset[0];
            float qy = weight->offset[1];
            float qz = weight->offset[2];

            /* Same operation order as the original: ((m1*y + m0*x) + m2*z) + m3. */
            position[0] += (((matrix[1] * qy + matrix[0] * qx) + matrix[2] * qz) + matrix[3]) * influence;
            position[1] += (((matrix[5] * qy + matrix[4] * qx) + matrix[6] * qz) + matrix[7]) * influence;
            position[2] += (((matrix[9] * qy + matrix[8] * qx) + matrix[10] * qz) + matrix[11]) * influence;
            normal[0] += ((matrix[1] * py + matrix[0] * px) + matrix[2] * pz) * influence;
            normal[1] += ((matrix[5] * py + matrix[4] * px) + matrix[6] * pz) * influence;
            normal[2] += ((matrix[9] * py + matrix[8] * px) + matrix[10] * pz) * influence;
        }

        {
            int v = base_vertex + i;
            tess.positions[v][0] = position[0];
            tess.positions[v][1] = position[1];
            tess.positions[v][2] = position[2];
            tess.normals[v][0] = normal[0];
            tess.normals[v][1] = normal[1];
            tess.normals[v][2] = normal[2];
            tess.texcoords[v][0] = vertex->texcoord[0];
            tess.texcoords[v][1] = vertex->texcoord[1];
        }
        vertices += offsetof(anim_weighted_vertex_view_t, weights) + (size_t)weight_count * sizeof(anim_weight_view_t);
    }
    tess.numVertices = base_vertex + num_vertices;
}
