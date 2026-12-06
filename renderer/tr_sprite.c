/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

#include <stdint.h>
#include <stddef.h>
#include <math.h>
#include <string.h>
#include "tr_local.h"

 /* returns the length on the x87 stack */

/* shader_t sprite.type values (OpenMoHAA SPRITE_*). */
enum
{
    SPRITE_PARALLEL = 0,
    SPRITE_PARALLEL_ORIENTED = 1,
    SPRITE_ORIENTED = 2,
    SPRITE_PARALLEL_UPRIGHT = 3
};

static int cull_sprite(const float corners[4][3])
{
    int plane_count = backEnd.view.extraFrustumPlanes + 4;
    int any_outside = 0;
    int p;
    for (p=0; p<plane_count; ++p) {
        const frustumPlane_t *plane = &backEnd.view.frustum[p];
        float nx=plane->normal[0], ny=plane->normal[1], nz=plane->normal[2], dist=plane->distance;
        int outside=0, inside=0, v;
        for (v=0;v<4;++v) {
            float d=nx*corners[v][0]+ny*corners[v][1]+nz*corners[v][2];
            if (dist < d) inside=1;
            else outside=1;
            if (inside && outside) break;
        }
        if (!inside) return 2;
        if (outside) any_outside=1;
    }
    return any_outside ? 1 : 0;
}

void __cdecl RB_DrawSprite(const refSprite_t *sprite)
{
    const model_t *model;
    const sprite_t *sprite_data;
    const shader_t *model_shader;
    int sprite_type;
    float right[3], up[3], origin[3], radius_x, radius_y, scale;
    float corners[4][3];
    int i,k;
    uint32_t base_vertex, base_index;

    if (!sprite->hModel) {
        ri.Printf(3,"No model found for Sprite\n");
        return;
    }
    model=(const model_t *)R_GetModelByHandle(sprite->hModel);
    if (!model) return;
    sprite_data=((const sprite_t *)(model->sprite));
    radius_x=sprite_data->origin_x;
    radius_y=sprite_data->origin_y;
    scale=sprite_data->scale*sprite->scale;
    model_shader=((const shader_t *)(sprite_data->shader));
    sprite_type=model_shader->spriteType;

    if (sprite_type==SPRITE_PARALLEL) {
        int flip=backEnd.view.isMirror;
        for(i=0;i<3;++i) {
            right[i]=backEnd.view.axis[1][i]*(flip ? 1.0f : -1.0f);
            up[i]=backEnd.view.axis[2][i];
        }
    } else if (sprite_type==SPRITE_ORIENTED) {
        for(i=0;i<3;++i) { right[i]=sprite->axis[1][i]; up[i]=sprite->axis[2][i]; }
    } else if (sprite_type==SPRITE_PARALLEL_UPRIGHT) {
        float z=backEnd.view.axis[0][2];
        if ((double)z>0.999848 || (double)z < -0.999848) return;
        right[0]=backEnd.view.axis[0][1]; right[1]=-backEnd.view.axis[0][0]; right[2]=0.0f;
        up[0]=0.0f; up[1]=0.0f; up[2]=1.0f;
        (void)VectorNormalize(right);
    } else if (sprite_type==SPRITE_PARALLEL_ORIENTED) {
        float angle=atan2f(sprite->axis[1][2],sprite->axis[1][1]);
        float sn=sinf(angle), cs=cosf(angle);
        for(i=0;i<3;++i) {
            float a=backEnd.view.axis[1][i], b=backEnd.view.axis[2][i];
            right[i]=cs*a+sn*b; up[i]=cs*b-sn*a;
        }
    } else {
        /* Deliberate deviation: the original continues with uninitialized
           right/up vectors for unknown sprite types; the C draws nothing. */
        return;
    }

    for(i=0;i<3;++i){right[i]*=scale;up[i]*=scale;origin[i]=sprite->origin[i];}
    radius_x*=1.0f; radius_y*=1.0f;
    for(k=0;k<3;++k){
        float top=origin[k]+radius_y*up[k], bottom=origin[k]-radius_y*up[k];
        corners[0][k]=top-radius_x*right[k];
        corners[1][k]=top+radius_x*right[k];
        corners[2][k]=bottom-radius_x*right[k];
        corners[3][k]=bottom+radius_x*right[k];
    }
    if(cull_sprite(corners)==2) return;
    RB_CheckOverflow(4,6);

    base_vertex=(uint32_t)tess.numVertices;
    base_index=(uint32_t)tess.numIndices;
    for(i=0;i<4;++i){
        for(k=0;k<3;++k) tess.positions[base_vertex+(uint32_t)i][k]=corners[i][k];
        memcpy(tess.vertexColors[base_vertex+(uint32_t)i],sprite->shaderRGBA,4);
    }
    /* Sprite quad texture coordinates in the engine's vertex format. */
    tess.texcoords[base_vertex][0]=0.0f;   tess.texcoords[base_vertex][1]=0.0f;
    tess.texcoords[base_vertex+1][0]=1.0f; tess.texcoords[base_vertex+1][1]=0.0f;
    tess.texcoords[base_vertex+2][0]=0.0f; tess.texcoords[base_vertex+2][1]=1.0f;
    tess.texcoords[base_vertex+3][0]=1.0f; tess.texcoords[base_vertex+3][1]=1.0f;
    tess.hasVertexColors=1;
    {
        static const uint32_t index_pattern[6]={2,1,0,2,3,1};
        for(i=0;i<6;++i) tess.indices[base_index+(uint32_t)i]=(int32_t)(base_vertex+index_pattern[i]);
    }
    tess.numVertices=(int32_t)(base_vertex+4);
    tess.numIndices=(int32_t)(base_index+6);
    tess.spriteByte=sprite->byte44;
}

sprite_t *__cdecl SPR_RegisterSprite(const char *name)
{
    char stripped[260];
    const shader_t *shader;
    const shaderStagePrefix_t *stage;
    const image_t *image;
    sprite_t *asset;
    COM_StripExtension(name,stripped);
    shader=(const shader_t *)R_FindShader(stripped,-1,0,0,0);
    if(!shader) return 0;
    /* Deliberate deviation: if ri.Error returns, the original continues with a
       null pointer; the C returns 0 instead. */
    asset=(sprite_t *)ri.Hunk_Alloc((int)sizeof(*asset));
    if(!asset){ ri.Error(1,"Could not allocate memory for sprite %s\n",name); return 0; }
    asset->shader=(shader_t *)shader;
    stage=((const shaderStagePrefix_t *)(shader->unfoggedStages[0]));
    if(!stage || !stage->bundle0Image) stage=((const shaderStagePrefix_t *)(shader->foggedStages[0]));
    if(!stage || !stage->bundle0Image){ ri.Error(1,"Could not find image for sprite in shader %s\n",name); return 0; }
    image=((const image_t *)(stage->bundle0Image));
    asset->width=(float)image->width;
    asset->height=(float)image->height;
    asset->origin_x=asset->width*0.5f;
    asset->origin_y=asset->height*0.5f;
    asset->scale=shader->spriteScale;
    return asset;
}
