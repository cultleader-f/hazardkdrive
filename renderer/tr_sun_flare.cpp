/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

/* lens and sun flares. */
#include "tr_local.h"
#include "tr_public.h"
#include <stdlib.h>
#include <stdio.h>


extern "C" {

lensFlare_t *__cdecl flare_get_lens(void);
lensFlare_t *__cdecl flare_get_torches(void);
dlightLensFlare_t *__cdecl flare_get_dlights(void);
#define flare_lens (*flare_get_lens())
#define flare_torches (*flare_get_torches())
#define flare_dlights (*flare_get_dlights())
extern uint8_t flare_sun_active;
extern float flare_sun_position[3];

void __cdecl flare_set_color(lensFlare_t *flare, const float *color)
{
    flare->color[0]=color[0];
    flare->color[1]=color[1];
    flare->color[2]=color[2];
}

void __cdecl flare_in_portal(lensFlare_t *flare)
{
    flare->inPortalSky=1;
}

void __cdecl flare_not_in_portal(lensFlare_t *flare)
{
    flare->inPortalSky=0;
}

void __cdecl flare_set_vector(lensFlare_t *flare,const float *vector)
{
    int i;
    if(flare->inPortalSky){
        float offset[3], rotated[3];
        for(i=0;i<3;i++) offset[i]=vector[i]-tr.refdef.sky_origin[i];
        VectorRotate(offset,tr.refdef.sky_axis,rotated);
        for(i=0;i<3;i++) flare->position[i]=tr.refdef.vieworg[i]+rotated[i];
        VectorNormalize(offset);
        for(i=0;i<3;i++) flare->tracePosition[i]=(float)(tr.refdef.vieworg[i]+16384.0*(double)offset[i]);
    } else {
        for(i=0;i<3;i++) flare->position[i]=vector[i];
        for(i=0;i<3;i++) flare->tracePosition[i]=vector[i];
    }
}

int __cdecl flare_check_range(lensFlare_t *flare)
{
    float direction[3];
    int i;
    for(i=0;i<3;i++) direction[i]=flare->position[i]-backEnd.view.origin[i];
    VectorNormalizeFast(direction);
    flare->dot=(float)((double)backEnd.view.axis[0][0]*direction[0]+
        (double)backEnd.view.axis[0][1]*direction[1]+
        (double)backEnd.view.axis[0][2]*direction[2]);
    return flare->dot>flare->dotMin;
}

int __cdecl flare_screen_calc(lensFlare_t *flare)
{
    float eye[4],clip[4],point[4];
    volatile float sum;
    int i,j,visible=1;
    for(i=0;i<3;i++)point[i]=flare->position[i];
    point[3]=1.0f;
    for(i=0;i<4;i++){
        sum=0.0f;
        for(j=0;j<3;j++)sum=(float)((double)sum+(double)point[j]*tr.orModelMatrix[i+j*4]);
        eye[i]=(float)((double)sum+tr.orModelMatrix[i+12]);
    }
    for(i=0;i<4;i++){
        sum=0.0f;
        for(j=0;j<4;j++)sum=(float)((double)sum+(double)eye[j]*tr.view.known.projectionMatrix[i+j*4]);
        clip[i]=sum;
    }
    for(i=0;i<3;i++)if(clip[i]>=clip[3]||clip[i]<=-clip[3])visible=0;
    for(i=0;i<2;i++)flare->screen[i]=clip[i]/clip[3];
    return visible;
}

typedef struct flare_trace_s {
    uint8_t unknown_000[8];
    float fraction;
    uint8_t unknown_00c[0x20];
    int32_t surfaceFlags;
    int32_t contents;
    uint8_t unknown_034[8];
} flare_trace_t;
typedef void (__cdecl *flare_trace_fn)(void *,const float *,const float *,const float *,const float *,int,int,int,int,const char *);
typedef char flare_trace_surface_offset[(offsetof(flare_trace_t,surfaceFlags)==0x2c)?1:-1];
typedef char flare_trace_contents_offset[(offsetof(flare_trace_t,contents)==0x30)?1:-1];

int __cdecl flare_check_ray(lensFlare_t *flare)
{
    flare_trace_t trace;
    const unsigned char *interfaceBytes=(const unsigned char *)ri.GetTraceInterface();
    flare_trace_fn traceFn=*(const flare_trace_fn *)(const void *)(interfaceBytes+0x1c);
    traceFn(&trace,backEnd.view.origin,NULL,NULL,flare->tracePosition,-1,0x2010001,0,1,"lens_flare::CheckRay");
    if(trace.contents&0x2000000)return 0;
    if(flare->inPortalSky)return (trace.surfaceFlags&4)!=0;
    return trace.fraction==1.0f;
}

void __cdecl flare_screen_blend(lensFlare_t *flare)
{
    int32_t elapsed;
    float fraction,alpha;
    if(!flare->fullscreenShader || !flare->blendActive)return;
    elapsed=backEnd.refdef.time-flare->lastTime;
    if(elapsed>flare->fullFade){flare->blendActive=0;return;}
    fraction=(float)((double)(flare->fullFade-elapsed)/(double)flare->fullFade);
    alpha=(float)((double)fraction*flare->lastBrightness);
    if(alpha<=0.0001f){flare->blendActive=0;return;}
    RB_Color4f(1.0f,1.0f,1.0f,alpha);
    RB_StreamBegin((void *)(uintptr_t)flare->fullscreenShader,0);
    RB_Vertex2f(-1.0f,-1.0f);RB_Vertex2f(1.0f,-1.0f);
    RB_Vertex2f(-1.0f,1.0f);RB_Vertex2f(1.0f,1.0f);
    RB_StreamEnd();
}

void __cdecl flare_try(lensFlare_t *flare)
{
    float diff[2],alpha,square;
    int i;
    if(!flare_screen_calc(flare) || !flare_check_range(flare) || !flare_check_ray(flare))return;
    diff[0]=(float)((double)flare->screen[0]*-2.0);
    diff[1]=(float)((double)flare->screen[1]*-2.0);
    alpha=(float)(((double)flare->dot-flare->dotMin)/(1.0-(double)flare->dotMin));
    for(i=0;i<flare->numFlares;i++){
        flareItem_t *item=&flare->flares[i];
        float x=(float)((double)diff[0]*item->position+flare->screen[0]);
        float y=(float)((double)diff[1]*item->position+flare->screen[1]);
        float opacity=(float)((double)alpha*flare->alpha*item->alphaScale);
        RB_Color4f(flare->color[0],flare->color[1],flare->color[2],opacity);
        RB_StreamBegin((void *)(uintptr_t)item->shader,0);
        RB_Texcoord2f(0.0f,0.0f);RB_Vertex2f(x-item->size,y+item->size);
        RB_Texcoord2f(1.0f,0.0f);RB_Vertex2f(x+item->size,y+item->size);
        RB_Texcoord2f(0.0f,1.0f);RB_Vertex2f(x-item->size,y-item->size);
        RB_Texcoord2f(1.0f,1.0f);RB_Vertex2f(x+item->size,y-item->size);
        RB_StreamEnd();
    }
    flare->lastTime=backEnd.refdef.time;
    flare->blendActive=1;
    square=(float)((double)alpha*alpha);
    square=(float)((double)square*square);
    flare->lastBrightness=(float)((double)square*flare->fullScale);
}

void __cdecl flare_dlight_try(dlightLensFlare_t *dlight)
{
    lensFlare_t *flare=&dlight->base;
    float size=r_lightcoronasize->value;
    flare_try(flare);
    if(!flare_check_ray(flare))return;
    flare_check_range(flare);
    if(flare->dot<=0.0f)return;
    RB_Color4f(flare->color[0],flare->color[1],flare->color[2],flare->alpha);
    RB_StreamBegin((void *)(uintptr_t)dlight->coronaShader,0);
    RB_Texcoord2f(0.0f,0.0f);RB_Vertex2f(flare->screen[0]-size,flare->screen[1]+size);
    RB_Texcoord2f(1.0f,0.0f);RB_Vertex2f(flare->screen[0]+size,flare->screen[1]+size);
    RB_Texcoord2f(0.0f,1.0f);RB_Vertex2f(flare->screen[0]-size,flare->screen[1]-size);
    RB_Texcoord2f(1.0f,1.0f);RB_Vertex2f(flare->screen[0]+size,flare->screen[1]-size);
    RB_StreamEnd();
}

void __cdecl flare_init(lensFlare_t *flare,const char *which)
{
    char *data,*file,*token;
    flare->initialized=0;
    if(ri.FS_ReadFile("scripts/lensflare2.txt",(void **)&file)==-1){
        ri.Printf(3,"WARNING: Could not open lens flare info file!\n");
        return;
    }
    data=file;
    while((token=COM_ParseExt(&data,qtrue))!=NULL){
        if(!data){
            ri.Printf(3,"WARNING: could not find begin for section '%s' in lensflares\n",which);
            ri.FS_FreeFile(file);
            return;
        }
        if(!Q_stricmp(token,"begin")){
            token=COM_ParseExt(&data,qfalse);
            if(!Q_stricmp(token,which))break;
        }
    }
    flare->dotMin=0.8f;flare->fullScale=0.7f;flare->numFlares=0;
    flare->fullscreenShader=0;flare->initialized=1;flare->fullFade=0;flare->blendActive=0;
    while((token=COM_ParseExt(&data,qtrue))!=NULL){
        if(!data){ri.Printf(3,"WARNING: could not find end for section '%s' in lensflares\n",which);break;}
        if(!Q_stricmp(token,"dot_min")){
            token=COM_ParseExt(&data,qfalse);
            if(!*token)ri.Printf(3,"WARNING: invalid dot_min in lensflares\n");
            else flare->dotMin=(float)atof(token);
        } else if(!Q_stricmp(token,"flare")){
            flareItem_t *item=&flare->flares[flare->numFlares];
            item->alphaScale=1.0f;
            token=COM_ParseExt(&data,qfalse);
            if(!*token){ri.Printf(3,"WARNING: no flare arg 1 for flare '%d' in lensflares\n",flare->numFlares);continue;}
            item->size=(float)atof(token);
            token=COM_ParseExt(&data,qfalse);
            if(!*token){ri.Printf(3,"WARNING: no flare arg 2 for flare '%d' in lensflares\n",flare->numFlares);continue;}
            item->position=(float)atof(token);
            token=COM_ParseExt(&data,qfalse);
            if(!*token){ri.Printf(3,"WARNING: no flare arg 3 for flare '%d' in lensflares\n",flare->numFlares);continue;}
            item->shader=(shader_t *)R_FindShader(token,-1,0,0,0);
            token=COM_ParseExt(&data,qfalse);
            if(*token)item->alphaScale=(float)atof(token);
            flare->numFlares++;
        } else if(!Q_stricmp(token,"fullscale")){
            token=COM_ParseExt(&data,qfalse);
            if(!*token)ri.Printf(3,"WARNING: no arg for fullscale, assuming default (in lensflares)\n");
            else flare->fullScale=(float)atof(token);
        } else if(!Q_stricmp(token,"fullscreen")){
            token=COM_ParseExt(&data,qfalse);
            if(!*token)ri.Printf(3,"WARNING: no arg for fullsreen in lensflares\n");
            else flare->fullscreenShader=(shader_t *)R_FindShader(token,-1,0,0,0);
        } else if(!Q_stricmp(token,"fullfade")){
            token=COM_ParseExt(&data,qfalse);
            if(!*token)ri.Printf(3,"WARNING: no arg for fullfade in lensflares\n");
            else flare->fullFade=atoi(token);
        } else if(!Q_stricmp(token,"end"))break;
    }
    if(!flare->numFlares)ri.Printf(3,"WARNING: no lensflares defined!\n");
    if(!flare->fullscreenShader && !Q_stricmp("sun",which))ri.Printf(3,"WARNING: no full screen blend shader!\n");
    flare->lastTime=backEnd.refdef.time-flare->fullFade;
    ri.FS_FreeFile(file);
}

void __cdecl flare_dlight_init(dlightLensFlare_t *flare,const char *which)
{
    flare_init(&flare->base,which);
    flare->coronaShader=(shader_t *)R_FindShader("textures/sprites/corona",-1,0,0,0);
}

void __cdecl flare_init_all(void)
{
    flare_sun_active=0;
    flare_init(&flare_lens,"sun");
    flare_init(&flare_torches,"entity");
    flare_init(&flare_dlights.base,"dlight");
    flare_dlights.coronaShader=(shader_t *)R_FindShader("textures/sprites/corona",-1,0,0,0);
}

void __cdecl flare_set_sun(const float *position)
{
    int i;
    flare_sun_active=1;
    for(i=0;i<3;i++)flare_sun_position[i]=position[i];
}

void __cdecl flare_sun_in_portal(void)
{
    flare_lens.inPortalSky=1;
}

typedef void (__cdecl *flare_placement_trace_fn)(void *,const float *,const float *,const float *,const float *,int,int,int);

void __cdecl flare_draw_all(void)
{
    int i,j;
    if(!flare_lens.numFlares || tr.renderingSkyPortal || !flare_lens.initialized)return;
    R_RotateForViewer();
    if(r_place_sunflare->integer){
        flare_trace_t result;
        float end[3],position[3];
        flare_placement_trace_fn traceFn=(flare_placement_trace_fn)ri.CM_BoxTrace;
        for(i=0;i<3;i++)end[i]=(float)((double)backEnd.view.axis[0][i]*16384.0+backEnd.view.origin[i]);
        traceFn(&result,backEnd.view.origin,end,NULL,NULL,0,1,0);
        for(i=0;i<3;i++)position[i]=(float)((double)((const float *)(const void *)&result)[3+i]-(double)backEnd.view.axis[0][i]*0.01);
        ri.Cvar_Set("r_sunflare",va("%f %f %f",(double)position[0],(double)position[1],(double)position[2]));
    }
    qglPushMatrix();qglLoadIdentity();qglMatrixMode(0x1701);qglPushMatrix();qglLoadIdentity();
    qglOrtho(-1.0,1.0,-1.0,1.0,-99999.0,99999.0);
    if(Q_stricmp(r_sunflare->string,"0")){
        float position[3];
        flare_lens.inPortalSky=(uint8_t)(r_sunflare_inportalsky->integer!=0);
        (void)VectorFromString(r_sunflare->string,position);
        flare_set_vector(&flare_lens,position);flare_try(&flare_lens);
    } else if(flare_sun_active){flare_set_vector(&flare_lens,flare_sun_position);flare_try(&flare_lens);}
    tess.noGlobalFog=1;
    for(i=0;i<backEnd.refdef.num_entities;i++){
        trRefEntity_t *entities=(trRefEntity_t *)(uintptr_t)backEnd.refdef.entities;
        refEntity_t *entity=&entities[i].e;
        int sky=(entity->renderfx&RF_SKYENTITY)!=0;
        if(sky!=(tr.renderingSkyPortal!=0))continue;
        if(entity->renderfx&0x100){
            flare_dlights.base.inPortalSky=(uint8_t)sky;flare_set_vector(&flare_dlights.base,entity->origin);
            entities=(trRefEntity_t *)(uintptr_t)backEnd.refdef.entities;entity=&entities[i].e;
            for(j=0;j<3;j++)flare_dlights.base.color[j]=(float)((double)entity->shaderRGBA[j]/255.0);
            flare_dlight_try(&flare_dlights);
        }
        entities=(trRefEntity_t *)(uintptr_t)backEnd.refdef.entities;entity=&entities[i].e;
        if(entity->renderfx&8){
            flare_torches.inPortalSky=(uint8_t)((entity->renderfx&RF_SKYENTITY)!=0);flare_set_vector(&flare_torches,entity->origin);
            entities=(trRefEntity_t *)(uintptr_t)backEnd.refdef.entities;entity=&entities[i].e;
            for(j=0;j<3;j++)flare_torches.color[j]=(float)((double)entity->shaderRGBA[j]/255.0);
            flare_try(&flare_torches);
        }
    }
    for(i=0;i<backEnd.refdef.num_dlights;i++){
        dlight_t *lights=(dlight_t *)(uintptr_t)backEnd.refdef.dlights;
        if(!(lights[i].type&3))continue;
        flare_dlights.base.inPortalSky=0;flare_set_vector(&flare_dlights.base,lights[i].origin);
        lights=(dlight_t *)(uintptr_t)backEnd.refdef.dlights;
        for(j=0;j<3;j++)flare_dlights.base.color[j]=lights[i].color[j];
        flare_dlight_try(&flare_dlights);
    }
    if(!r_place_sunflare->integer)flare_screen_blend(&flare_lens);
    tess.noGlobalFog=0;
    qglPopMatrix();qglMatrixMode(0x1700);qglPopMatrix();
}

} /* extern "C" */

/* The classes and engine entries (the original C++ symbols) */
/* No inlining across the seam: the entries below don't inline the
 * implementation, and the ones it calls are noinline, so the entries compile
 * as the ABI test builds them. The library still compiles both halves
 * together, and the optimizer sees the whole file: flare_draw_all and flare_init_all
 * differ from the core test's build (an inlining choice, a repeated call to a
 * constant-returning entry folded). The behaviour is the same; these are the
 * only functions not covered bit for bit. */
#pragma inline_depth(0)
extern "C" {
void __cdecl flare_set_color(lensFlare_t *,const float *);
void __cdecl flare_in_portal(lensFlare_t *);
void __cdecl flare_not_in_portal(lensFlare_t *);
void __cdecl flare_set_vector(lensFlare_t *,const float *);
int __cdecl flare_check_range(lensFlare_t *);
int __cdecl flare_check_ray(lensFlare_t *);
int __cdecl flare_screen_calc(lensFlare_t *);
void __cdecl flare_try(lensFlare_t *);
void __cdecl flare_screen_blend(lensFlare_t *);
void __cdecl flare_init(lensFlare_t *,const char *);
void __cdecl flare_dlight_try(dlightLensFlare_t *);
void __cdecl flare_dlight_init(dlightLensFlare_t *,const char *);
void __cdecl flare_init_all(void);
void __cdecl flare_draw_all(void);
void __cdecl flare_set_sun(const float *);
void __cdecl flare_sun_in_portal(void);
uint8_t flare_sun_active;
float flare_sun_position[3];
}

class lens_flare {
public:
    static const int max_flares = 20;
    __declspec(noinline) lens_flare();
    virtual __declspec(noinline) ~lens_flare();
    virtual __declspec(noinline) void Try();
    virtual __declspec(noinline) void Init(const char *which);
    __declspec(noinline) void SetColor(const float *const color);
    __declspec(noinline) void SetVect(const float *const vector);
    __declspec(noinline) void InPortalSky();
    __declspec(noinline) void NotInPortalSky();
    __declspec(noinline) bool CheckRange();
    __declspec(noinline) bool CheckRay();
    __declspec(noinline) bool ScreenCalc();
    __declspec(noinline) void ScreenBlend();
    uint8_t data[0x19c];
};

class dlight_lens_flare : public lens_flare {
public:
    __declspec(noinline) dlight_lens_flare();
    virtual __declspec(noinline) ~dlight_lens_flare();
    virtual __declspec(noinline) void Try();
    virtual __declspec(noinline) void Init(const char *which);
    uint32_t coronaShaderAddress;
};

typedef char flare_base_size_check[(sizeof(lens_flare)==0x1a0)?1:-1];
typedef char flare_derived_size_check[(sizeof(dlight_lens_flare)==0x1a4)?1:-1];
const int lens_flare::max_flares;
extern "C" const int *const flare_max_flares_reference=&lens_flare::max_flares;
static __forceinline lensFlare_t *as_flare(lens_flare *p){return reinterpret_cast<lensFlare_t *>(p);}
static __forceinline dlightLensFlare_t *as_dlight(dlight_lens_flare *p){return reinterpret_cast<dlightLensFlare_t *>(p);}

lens_flare::lens_flare(){lensFlare_t *p=as_flare(this);p->color[0]=p->color[1]=p->color[2]=p->alpha=1.0f;}
lens_flare::~lens_flare(){}
void lens_flare::Try(){flare_try(as_flare(this));}
void lens_flare::Init(const char *which){flare_init(as_flare(this),which);}
void lens_flare::SetColor(const float *const color){flare_set_color(as_flare(this),color);}
void lens_flare::SetVect(const float *const vector){flare_set_vector(as_flare(this),vector);}
void lens_flare::InPortalSky(){flare_in_portal(as_flare(this));}
void lens_flare::NotInPortalSky(){flare_not_in_portal(as_flare(this));}
bool lens_flare::CheckRange(){return flare_check_range(as_flare(this))!=0;}
bool lens_flare::CheckRay(){return flare_check_ray(as_flare(this))!=0;}
bool lens_flare::ScreenCalc(){return flare_screen_calc(as_flare(this))!=0;}
void lens_flare::ScreenBlend(){flare_screen_blend(as_flare(this));}
dlight_lens_flare::dlight_lens_flare(){}
dlight_lens_flare::~dlight_lens_flare(){}
void dlight_lens_flare::Try(){flare_dlight_try(as_dlight(this));}
void dlight_lens_flare::Init(const char *which){flare_dlight_init(as_dlight(this),which);}

lens_flare lens;
lens_flare torches;
dlight_lens_flare dlights;
extern "C" __declspec(noinline) lensFlare_t *__cdecl flare_get_lens(){return as_flare(&lens);}
extern "C" __declspec(noinline) lensFlare_t *__cdecl flare_get_torches(){return as_flare(&torches);}
extern "C" __declspec(noinline) dlightLensFlare_t *__cdecl flare_get_dlights(){return as_dlight(&dlights);}
extern "C" void __cdecl R_InitLensFlare(){flare_init_all();}
extern "C" void __cdecl R_DrawLensFlares(){flare_draw_all();}
extern "C" void __cdecl R_SetSunFlare(const float *position){flare_set_sun(position);}
extern "C" void __cdecl R_SunFlareInPortalSky(){flare_sun_in_portal();}

class tmpRiFile {
public:
    bool fileExists;
    void *buffer;
    __declspec(noinline) tmpRiFile();
    __declspec(noinline) ~tmpRiFile();
    __declspec(noinline) bool exists();
    __declspec(noinline) void close();
    __declspec(noinline) int open(const char *,void **);
};
tmpRiFile::tmpRiFile():fileExists(false),buffer(NULL){}
tmpRiFile::~tmpRiFile(){close();}
bool tmpRiFile::exists(){return fileExists;}
void tmpRiFile::close(){if(fileExists){ri.FS_FreeFile(buffer);fileExists=false;}}
int tmpRiFile::open(const char *name,void **out){int result;close();result=ri.FS_ReadFile(name,out);if(result!=-1){fileExists=true;buffer=*out;}return result;}
