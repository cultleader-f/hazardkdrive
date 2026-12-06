/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "tr_local.h"

/* The sky portal object was C++ in the original: R_Sky_ChangeFrustum keeps
 * C++ linkage (?R_Sky_ChangeFrustum@@YAXXZ), everything else is extern "C".
 * All entries are plain __cdecl: the original R_Sky_AddSurf's leading
 * `push ecx` only reserves a stack slot, and its only caller (tr_world) pushes
 * the surface as a normal stack argument. The public float atan2 entries are
 * in tr_sky_math.cpp, which is built /arch:IA32. */
extern "C" {

/* Other original objects also emit this helper as a selectable COMDAT; the
 * same linkage lets the linker coalesce the definitions. The reference keeps
 * this object's copy. */
__declspec(noinline) inline bool __cdecl VectorFromString(const char *text, float *out)
{
    return sscanf(text, "%f %f %f", &out[0], &out[1], &out[2]) == 3;
}
extern bool(__cdecl *const sky_vector_export_reference)(const char *, float *) = &VectorFromString;

void __cdecl R_Sky_Init(void)
{
    tr.renderingSkyPortal = 0;
    tr.numSkySurfaces = 0;
}

void __cdecl R_Sky_Reset(void)
{
    if (tr.renderingSkyPortal == 0)
    {
        tr.skyBoundsNode = 0;
        tr.skyBoundsMin[0] = 8192.0f;
        tr.skyBoundsMin[1] = 8192.0f;
        tr.skyBoundsMin[2] = 8192.0f;
        tr.numSkySurfaces = 0;
        tr.skyBoundsMax[0] = -8192.0f;
        tr.skyBoundsMax[1] = -8192.0f;
        tr.skyBoundsMax[2] = -8192.0f;
    }
}

void __cdecl R_Sky_AddSurf(void *surface)
{
    const mnode_t *node;
    int count;
    if(tr.renderingSkyPortal!=0){
        static int lastSkyWarning;
        int frame=tr.refdef.time;
        if(frame-1000>lastSkyWarning){
            ri.Printf(3,"WARNING: sky being drawn in a sky portal!  Bad!  Bad!\n");
            lastSkyWarning=frame;
        }
        return;
    }
    count=tr.numSkySurfaces;
    if(count<32){
        tr.skySurfaces[count]=surface;
        tr.numSkySurfaces=count+1;
    }
    node=((const mnode_t *)(tr.skyBoundsNode));
    if(!node)return;
    if(node->mins[0]<=tr.skyBoundsMin[0])tr.skyBoundsMin[0]=node->mins[0];
    if(node->maxs[0]> tr.skyBoundsMax[0])tr.skyBoundsMax[0]=node->maxs[0];
    if(node->mins[1]<=tr.skyBoundsMin[1])tr.skyBoundsMin[1]=node->mins[1];
    if(node->maxs[1]> tr.skyBoundsMax[1])tr.skyBoundsMax[1]=node->maxs[1];
    if(node->mins[2]<=tr.skyBoundsMin[2])tr.skyBoundsMin[2]=node->mins[2];
    if(node->maxs[2]> tr.skyBoundsMax[2])tr.skyBoundsMax[2]=node->maxs[2];
}

void __cdecl R_Sky_Render(void)
{
    viewParms_t savedView, portalView;
    float axes[9];
    int i, count=tr.numSkySurfaces;
    if (!count || (!tr.refdef.sky_portal && !r_skyportal->integer) || tr.skyRendered) return;
    if (tr.renderingSkyPortal) {
        ri.Printf(3,"WARNING: Recursive skies found!  Make that not happen!\n");
        return;
    }
    for (i=0; i<count; ++i) {
        const msurface_t *surface=((const msurface_t *)(tr.skySurfaces[i]));
        int offscreen=SurfIsOffscreen(((void *)(surface->data)),((void *)(surface->shader)),ENTITYNUM_WORLD);
        count=tr.numSkySurfaces;
        if (!offscreen) break;
    }
    if (i==count) return;
    tr.skyRendered=1;
    memcpy(&savedView,&tr.view,sizeof(savedView));
    memcpy(&portalView,&tr.view,sizeof(portalView));
    if (r_skyportal->integer) {
        const char *origin=r_skyportal_origin->string;
        if (sscanf(origin,"%f %f %f",&portalView.known.origin[0],&portalView.known.origin[1],&portalView.known.origin[2])!=3) {
            ri.Printf(3,"WARNING: Invalid sky portal origin: %s\n",origin);
            return;
        }
    } else {
        memcpy(portalView.known.origin,tr.refdef.sky_origin,sizeof(tr.refdef.sky_origin));
        MatrixMultiply(portalView.known.axis,tr.refdef.sky_axis,(float (*)[3])axes);
        memcpy(portalView.known.axis,axes,sizeof(axes));
    }
    memcpy(portalView.known.pvsOrigin,portalView.known.origin,sizeof(portalView.known.pvsOrigin));
    tr.renderingSkyPortal=1;
    if (R_PointInLeaf(portalView.known.pvsOrigin)) R_RenderView(&portalView);
    memcpy(&tr.view,&savedView,sizeof(savedView));
    tr.renderingSkyPortal=0;
    tr.numSkySurfaces=0;
    R_RotateForViewer();
    R_SetupFrustum();
}

} /* extern "C" */

void __cdecl R_Sky_ChangeFrustum(void)
{
    float bounds[2][3];
    float origin[3];
    float abouts[4][5]={{0}};
    frustumPlane_t *planes=tr.view.known.frustum;
    int i,corner;

    for(i=0;i<3;i++){
        bounds[0][i]=tr.skyBoundsMin[i];
        bounds[1][i]=tr.skyBoundsMax[i];
        origin[i]=tr.view.known.origin[i];
        /* The original reads the view's third and second axes (tr+0x760, tr+0x754). */
        abouts[0][i]=tr.view.known.axis[2][i];
        abouts[1][i]=-abouts[0][i];
        abouts[2][i]=tr.view.known.axis[1][i];
        abouts[3][i]=-abouts[2][i];
    }

    for(i=0;i<4;i++){
        frustumPlane_t *plane=&planes[i];
        float out[3];
        float leastAngle=99999.0f;
        float dotOrigin=origin[0]*abouts[i][0]+origin[1]*abouts[i][1]+origin[2]*abouts[i][2];
        abouts[i][3]=dotOrigin;
        CrossProduct(plane->normal,abouts[i],out);
        for(corner=0;corner<8;corner++){
            float point[3];
            float pointDot;
            float angle;
            int axis;
            for(axis=0;axis<3;axis++)point[axis]=bounds[(corner>>axis)&1][axis]-origin[axis];
            pointDot=point[0]*plane->normal[0]+point[1]*plane->normal[1]+point[2]*plane->normal[2];
            if(pointDot<=0.0f)break;
            angle=atan2f(point[0]*out[0]+point[1]*out[1]+point[2]*out[2],pointDot);
            if(angle>=0.0f){
                /* Same double-constant operation order as the original x87 code. */
                angle=(float)((double)angle*180.0/3.141592653589793);
                if(leastAngle>angle)leastAngle=angle;
            }
        }
        if(leastAngle>0.0f && leastAngle<180.0f){
            RotatePointAroundVector(plane->normal,abouts[i],plane->normal,leastAngle);
            VectorNormalize(plane->normal);
            plane->metadata[0]=3;
            plane->distance=origin[0]*plane->normal[0]+origin[1]*plane->normal[1]+origin[2]*plane->normal[2];
            SetPlaneSignbits((cplane_t *)plane);
        }
    }
}
