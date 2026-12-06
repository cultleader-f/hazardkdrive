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
#include <math.h>

typedef struct flare_s {
    struct flare_s *next;           /* 0x00 */
    int added_frame;                /* 0x04 */
    int portal;                     /* 0x08 */
    int scene_num;                  /* 0x0c */
    void *surface;                  /* 0x10 */
    int fogNum;                     /* 0x14 */
    int fade_time;                  /* 0x18 */
    int visible;                    /* 0x1c */
    float draw_intensity;           /* 0x20 */
    int window_x;                   /* 0x24 */
    int window_y;                   /* 0x28 */
    float eye_z;                    /* 0x2c */
    float color[3];                 /* 0x30 */
} flare_t;

typedef char flare_record_size[(sizeof(flare_t) == 0x3c) ? 1 : -1];
typedef char flare_color_offset[(offsetof(flare_t, color) == 0x30) ? 1 : -1];

enum
{
    MAX_FLARES = 128
};

flare_t r_flareStructs[MAX_FLARES];
flare_t *r_activeFlares, *r_inactiveFlares;

void __cdecl R_ClearFlares(void)
{
    int i;
    memset(r_flareStructs,0,sizeof(r_flareStructs));
    r_activeFlares=0;
    for(i=0;i<MAX_FLARES;i++){
        r_inactiveFlares=&r_flareStructs[i];
        r_inactiveFlares->next=(i==0)?0:&r_flareStructs[i-1];
    }
}

void __cdecl RB_AddFlare(void *surface, int fog_num, const float *point, const float *color, const float *normal)
{
    float facing=0.0f,local[3],eye[4]={0},clip[4]={0},normalized[4]={0},window[4]={0};
    flare_t *f,*first;
    int i;
    ++backEnd.pc.c_flareAdds;
    if(normal){
        for(i=0;i<3;i++)local[i]=backEnd.view.origin[i]-point[i];
        VectorNormalizeFast(local);
        facing=normal[0]*local[0]+normal[1]*local[1]+normal[2]*local[2];
        if(facing<0.01f)return;
    }
    R_TransformModelToClip(point,backEnd.modelViewMatrix,backEnd.view.projectionMatrix,eye,clip);
    for(i=0;i<3;i++)if(clip[i]>=clip[3]||clip[i]<=-clip[3])return;
    R_TransformClipToWindow(clip,&backEnd.view,normalized,window);
    if(window[0]<0.0f||window[0]>=backEnd.view.viewportWidth||window[1]<0.0f||window[1]>=backEnd.view.viewportHeight)return;
    first=r_activeFlares;
    for(f=r_activeFlares;f;f=f->next)
        if(f->surface==surface&&f->scene_num==backEnd.view.frameSceneNum&&f->portal==backEnd.view.isPortal)break;
    if(!f){
        if(!r_inactiveFlares)return;
        f=r_inactiveFlares;r_inactiveFlares=f->next;f->next=first;r_activeFlares=f;
        f->surface=surface;f->scene_num=backEnd.view.frameSceneNum;f->portal=backEnd.view.isPortal;f->added_frame=-1;
    }
    if(f->added_frame!=backEnd.view.frameCount-1){f->visible=0;f->fade_time=backEnd.refdef.time-2000;}
    f->added_frame=backEnd.view.frameCount;f->fogNum=fog_num;
    for(i=0;i<3;i++)f->color[i]=color[i]*(normal?facing:1.0f);
    /* Add in double before truncating, as the original x87 code does; a float
       sum can round up across an integer and select the neighbouring pixel. */
    f->window_x=(int)((double)backEnd.view.viewportX+window[0]);
    f->window_y=(int)((double)backEnd.view.viewportY+window[1]);
    f->eye_z=eye[2];
}

__declspec(noinline) void __cdecl RB_TestFlare(flare_t *f)
{
    float depth=0.0f,screen_z,fade;
    double diff;
    int time;
    const float *projection=backEnd.view.projectionMatrix;
    ++backEnd.pc.c_flareTests;
    glState.finishCalled=0;
    qglReadPixels(f->window_x,f->window_y,1,1,GL_DEPTH_COMPONENT,GL_FLOAT,&depth);
    /* Double arithmetic reproduces the original's 53-bit x87 results. Only
       screen_z is rounded to float; the visibility difference is compared
       with 24 unrounded, so a float diff could flip visibility at the edge. */
    screen_z=(float)((double)projection[14]/(((double)depth+depth-1.0)*projection[11]-projection[10]));
    diff=(double)screen_z-f->eye_z;
    time=backEnd.refdef.time;
    if(diff<24.0){
        if(!f->visible){f->visible=1;f->fade_time=time-1;}
        fade=((float)(time-f->fade_time)/1000.0f)*r_flareFade->value;
    }else{
        if(f->visible){f->visible=0;f->fade_time=time-1;}
        fade=1.0f-((float)(time-f->fade_time)/1000.0f)*r_flareFade->value;
    }
    if(fade<0.0f)fade=0.0f;
    if(fade>1.0f)fade=1.0f;
    f->draw_intensity=fade;
}

__declspec(noinline) void __cdecl RB_RenderFlare(flare_t *f)
{
    float scale;
    uint32_t base_v,base_i;
    unsigned char rgb[3];
    int i;
    ++backEnd.pc.c_flareRenders;
    for(i=0;i<3;i++)rgb[i]=(unsigned char)(int)(f->draw_intensity*tr.identityLight*f->color[i]*255.0f);
    scale=(r_flareSize->value/640.0f-8.0f/f->eye_z)*(float)backEnd.view.viewportWidth;
    RB_BeginSurface((void *)(uintptr_t)tr.flareShader,f->fogNum);
    base_v=(uint32_t)tess.numVertices;base_i=(uint32_t)tess.numIndices;
    {
        const float xy[4][2]={{(float)f->window_x-scale,(float)f->window_y-scale},
                             {(float)f->window_x-scale,(float)f->window_y+scale},
                             {(float)f->window_x+scale,(float)f->window_y+scale},
                             {(float)f->window_x+scale,(float)f->window_y-scale}};
        const float uv[4][2]={{0,0},{0,1},{1,1},{1,0}};
        const uint32_t ix[6]={0,1,2,0,2,3};
        for(i=0;i<4;i++){
            size_t v=(size_t)(base_v+(uint32_t)i);
            tess.positions[v][0]=xy[i][0];tess.positions[v][1]=xy[i][1];
            tess.texcoords[v][0]=uv[i][0];tess.texcoords[v][1]=uv[i][1];
            memcpy(tess.vertexColors[v],rgb,3);tess.vertexColors[v][3]=255;
        }
        for(i=0;i<6;i++)tess.indices[base_i+(uint32_t)i]=(int32_t)ix[i];
    }
    tess.numVertices=(int32_t)(base_v+4);tess.numIndices=(int32_t)(base_i+6);tess.hasVertexColors=1;
    RB_EndSurface();
}

void __cdecl RB_RenderFlares(void)
{
    int draw=0;
    flare_t **previous=&r_activeFlares,*f;
    if(!r_flares||!r_flares->integer)return;
    while((f=*previous)!=0){
        if(f->added_frame<backEnd.view.frameCount-1){*previous=f->next;f->next=r_inactiveFlares;r_inactiveFlares=f;continue;}
        f->draw_intensity=0.0f;
        if(f->scene_num==backEnd.view.frameSceneNum&&f->portal==backEnd.view.isPortal){
            RB_TestFlare(f);
            /* The original keeps any non-zero intensity (including NaN). */
            if(f->draw_intensity!=0.0f)draw=1;
            else {*previous=f->next;f->next=r_inactiveFlares;r_inactiveFlares=f;continue;}
        }
        previous=&f->next;
    }
    if(!draw)return;
    if(backEnd.view.isPortal!=0)qglDisable(GL_CLIP_PLANE0);
    qglPushMatrix();qglLoadIdentity();qglMatrixMode(GL_PROJECTION);qglPushMatrix();qglLoadIdentity();
    qglOrtho(backEnd.view.viewportX,backEnd.view.viewportX+backEnd.view.viewportWidth,
             backEnd.view.viewportY,backEnd.view.viewportY+backEnd.view.viewportHeight,-99999.0,99999.0);
    for(f=r_activeFlares;f;f=f->next)
        if(f->scene_num==backEnd.view.frameSceneNum&&f->portal==backEnd.view.isPortal&&f->draw_intensity!=0.0f)RB_RenderFlare(f);
    qglPopMatrix();qglMatrixMode(GL_MODELVIEW);qglPopMatrix();
}
