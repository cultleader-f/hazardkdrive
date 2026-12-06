/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

#include <stddef.h>
#include <stdint.h>
#include <math.h>
#include <string.h>
#include "tr_local.h"


void __cdecl R_TransformDlights(int count,dlight_t *dlights,const float *orientation)
{
    int i,axis;
    for(i=0;i<count;i++){
        dlight_t *light=dlights+i;
        float x=light->origin[0]-orientation[0];
        float y=light->origin[1]-orientation[1];
        float z=light->origin[2]-orientation[2];
        for(axis=0;axis<3;axis++){
            const float *basis=orientation+3+axis*3;
            light->transformed[axis]=x*basis[0]+y*basis[1]+z*basis[2];
        }
    }
}

void __cdecl R_DlightBmodel(bmodel_t *bmodel)
{
    int count=tr.refdef.num_dlights;
    dlight_t *lights=((dlight_t *)(tr.refdef.dlights));
    uint32_t mask=0;
    int i,j,frame=tr.smpFrame;
    trRefEntity_t *entity=((trRefEntity_t *)(tr.currentEntity));
    R_TransformDlights(count,lights,tr.orientation);
    for(i=0;i<count;i++){
        const dlight_t *light=lights+i;
        int affects=1;
        for(j=0;j<3;j++){
            if(light->radius < light->transformed[j]-bmodel->bounds[1][j] ||
               light->radius < bmodel->bounds[0][j]-light->transformed[j]){
                affects=0;break;
            }
        }
        if(affects)mask|=(uint32_t)1u<<(i&31);
    }
    entity->needDlights=(mask!=0);
    count=bmodel->numSurfaces;
    for(i=0;i<count;i++){
        const msurface_t *surface=((const msurface_t *)(bmodel->firstSurface))+i;
        int32_t *surfaceType=((int32_t *)(surface->data));
        if(*surfaceType==SF_FACE)
            ((srfSurfaceFace_t *)surfaceType)->dlightBits[frame]=mask;
        else if(*surfaceType==SF_GRID)
            ((srfGridMesh_t *)surfaceType)->dlightBits[frame]=mask;
        else if(*surfaceType==SF_TRIANGLES)
            ((srfTriangles_t *)surfaceType)->dlightBits[frame]=mask;
    }
}

/* R_SetupEntityLightingGrid: light-grid samples are 8 bytes (ambient RGB,
 * directed RGB, longitude, latitude), as in id Tech 3. */
static void setup_entity_lighting_grid(trRefEntity_t *entity,float *origin)
{
    const world_t *world=((const world_t *)(tr.world));
    float fraction[3];
    int cell[3],size[3],x,corner;
    int strideY,strideZ;
    const unsigned char *base;
    float weightSum=0.0f,direction[3]={0,0,0};
    const float *sinTable=tr.sinTable;

    /* The original subtracts the grid origin in place before sampling and
       the caller continues to use this modified position for dynamic lights. */
    for(x=0;x<3;x++)origin[x]-=world->lightGridOrigin[x];
    for(x=0;x<3;x++){
        float scaled=origin[x]*world->lightGridInverseSize[x];
        float floored=floorf(scaled);
        int index=(int)floored;
        fraction[x]=scaled-floored;
        size[x]=world->lightGridBounds[x];
        if(index<0)index=0;
        else if(index>=size[x])index=size[x]-1;
        cell[x]=index;
    }
    strideY=size[0]*8;
    strideZ=size[0]*size[1]*8;
    base=((const unsigned char *)(world->lightGridData))+cell[0]*8+cell[1]*strideY+cell[2]*strideZ;
    memset(entity->ambientLight,0,sizeof(entity->ambientLight));
    memset(entity->directedLight,0,sizeof(entity->directedLight));

    for(corner=0;corner<8;corner++){
        const unsigned char *sample=base+((corner&1)?8:0)+((corner&2)?strideY:0)+((corner&4)?strideZ:0);
        float wx=(corner&1)?fraction[0]:1.0f-fraction[0];
        float wy=(corner&2)?fraction[1]:1.0f-fraction[1];
        float wz=(corner&4)?fraction[2]:1.0f-fraction[2];
        /* The original rounds wy*wx to float before multiplying by wz. */
        float weight=wy*wx;
        weight=wz*weight;
        if((unsigned int)sample[0]+sample[1]+sample[2]){
            unsigned int lat=(unsigned int)sample[7]*(FUNCTABLE_SIZE/256);
            unsigned int lng=(unsigned int)sample[6]*(FUNCTABLE_SIZE/256);
            weightSum+=weight;
            entity->ambientLight[0]+=(float)sample[0]*weight;
            entity->ambientLight[1]+=(float)sample[1]*weight;
            entity->ambientLight[2]+=(float)sample[2]*weight;
            entity->directedLight[0]+=(float)sample[3]*weight;
            entity->directedLight[1]+=(float)sample[4]*weight;
            entity->directedLight[2]+=(float)sample[5]*weight;
            /* The original addresses sinTable[lng] as tr + 0x46b98 + (lng + 256) * 4. */
            direction[0]+=sinTable[(lat+FUNCTABLE_SIZE/4)&FUNCTABLE_MASK]*sinTable[lng]*weight;
            direction[1]+=sinTable[lat]*sinTable[lng]*weight;
            direction[2]+=sinTable[(lng+FUNCTABLE_SIZE/4)&FUNCTABLE_MASK]*weight;
        }
    }
    if(weightSum>0.0f && weightSum<0.99f){
        float inverse=1.0f/weightSum;
        int i;for(i=0;i<3;i++){entity->ambientLight[i]*=inverse;entity->directedLight[i]*=inverse;}
    }
    {
        int i;float ambientScale=r_ambientScale->value,directedScale=r_directedScale->value;
        for(i=0;i<3;i++){entity->ambientLight[i]*=ambientScale;entity->directedLight[i]*=directedScale;}
    }
    (void)VectorNormalize2(direction,entity->lightDir);
}

void __cdecl R_SetupEntityLighting(const trRefdef_t *refdef,trRefEntity_t *entity,float *origin)
{
    float lightDirection[3],distanceScale;
    int i,count;
    float *ambient=entity->ambientLight,*directed=entity->directedLight;
    if(entity->lightingCalculated!=0)return;
    entity->lightingCalculated=1;
    if((refdef->rdflags&RDF_NOWORLDMODEL)==0 &&
       ((const world_t *)(tr.world))->lightGridData!=0 &&
       (entity->e.renderfx&RF_FULLBRIGHT)==0){
        setup_entity_lighting_grid(entity,origin);
    }else if((refdef->rdflags&RDF_NOWORLDMODEL)==0){
        float light=tr.identityLight*150.0f;
        ambient[0]=light;ambient[1]=light;ambient[2]=light;
        directed[0]=light;directed[1]=light;directed[2]=light;
    }else{
        memset(ambient,0,sizeof(entity->ambientLight));memset(directed,0,sizeof(entity->directedLight));
    }
    if(entity->e.renderfx&RF_MINLIGHT){
        float add=tr.identityLight*32.0f;int c;for(c=0;c<3;c++)ambient[c]+=add;
    }
    distanceScale=VectorLength(directed);
    entity->numDlights=0;
    lightDirection[0]=distanceScale*entity->lightDir[0];
    lightDirection[1]=distanceScale*entity->lightDir[1];
    lightDirection[2]=distanceScale*entity->lightDir[2];
    count=refdef->num_dlights;
    for(i=0;i<count;i++){
        const dlight_t *light=((const dlight_t *)(refdef->dlights))+i;
        float delta[3]={light->origin[0]-origin[0],light->origin[1]-origin[1],light->origin[2]-origin[2]};
        float distance=VectorLength(delta);
        if(!(light->radius<distance)){
            /* Double arithmetic reproduces the original's x87 (53-bit) results:
               the products are exact and only the stores round to float. */
            float power=(float)(((double)light->radius*30000.0)/((double)distance*distance));
            int c;
            for(c=0;c<3;c++)directed[c]=(float)((double)power*light->color[c]+directed[c]);
            if(refdef->rdflags&RDF_NOWORLDMODEL){
                if(i==0){memcpy(entity->lightDir,delta,sizeof(delta));memcpy(lightDirection,delta,sizeof(delta));}
                if(entity->numDlights<ENTITY_MAX_DLIGHTS){
                    VectorNormalize(delta);
                    /* Indexed by the scene light, not by numDlights, as in the original. */
                    memcpy(entity->dlightDirection[i],delta,sizeof(delta));
                    for(c=0;c<3;c++)entity->dlightColor[i][c]=power*light->color[c];
                    ++entity->numDlights;
                }
            }
        }
    }
    {
        float max=255.0f,directedMax;
        directedMax=directed[0];if(directedMax<directed[1])directedMax=directed[1];if(directedMax<directed[2])directedMax=directed[2];
        /* Divide in double, as the original does with its double 255.0 constant:
           the scaled maximum feeds integer truncation in the debug log. */
        if(directedMax>max){float scale=(float)(255.0/(double)directedMax);for(i=0;i<3;i++){directed[i]*=scale;ambient[i]*=scale;}}
        if(entity->e.renderfx&RF_LIGHTOFFSET)for(i=0;i<3;i++)ambient[i]+=(float)entity->e.shaderRGBA[i];
        for(i=0;i<3;i++)if(ambient[i]>tr.identityLightByte)ambient[i]=(float)tr.identityLightByte;
    }
    if(r_debugLight->integer && (entity->e.renderfx&RF_FIRST_PERSON)){
        /* As in the original LogLight: integer maxima, and the third channel
           is only considered when the second does not exceed the first. */
        int amb=(int)ambient[0],dir=(int)directed[0];
        if((float)amb<ambient[1])amb=(int)ambient[1];
        else if(ambient[2]>(float)amb)amb=(int)ambient[2];
        if((float)dir<directed[1])dir=(int)directed[1];
        else if(directed[2]>(float)dir)dir=(int)directed[2];
        ri.Printf(0,"amb:%i  dir:%i\n",amb,dir);
    }
    for(i=0;i<3;i++)entity->ambientLightInt[i]=(unsigned char)myftol(ambient[i]);
    entity->ambientLightInt[3]=255;
    VectorNormalize(lightDirection);
    {
        float (*axis)[3]=entity->e.axis;
        entity->lightDir[0]=lightDirection[1]*axis[0][1]+lightDirection[0]*axis[0][0]+lightDirection[2]*axis[0][2];
        entity->lightDir[1]=lightDirection[2]*axis[1][2]+lightDirection[0]*axis[1][0]+lightDirection[1]*axis[1][1];
        entity->lightDir[2]=lightDirection[2]*axis[2][2]+lightDirection[1]*axis[2][1]+lightDirection[0]*axis[2][0];
    }
}
