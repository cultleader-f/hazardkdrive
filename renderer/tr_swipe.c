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

typedef struct {
    int type;                       /* 0x00 */
    float duration;                 /* 0x04 */
    float age;                      /* 0x08 */
    int last_update;                /* 0x0c */
    int shader_handle;              /* 0x10 */
    int point_count;                /* 0x14 */
    float points[1024][7];          /* 0x18: top xyz, bottom xyz, time */
} swipe_t;

static swipe_t swipes[32];
static int last_swipe_frame;
static int num_swipes;

/* Swipes are drawn as the world entity (REFENTITYNUM_WORLD). */
enum
{
    ENTITYNUM_SHIFT = 12
};

void __cdecl RE_SwipeBegin(float start_age, float duration, int shader_handle)
{
    int frame = tr.frameCount;
    int index;
    swipe_t *swipe;

    if (frame == last_swipe_frame) {
        index = num_swipes;
        if (index > 31)
            return;
    } else {
        index = 0;
    }
    num_swipes = index + 1;
    swipe = &swipes[index];
    swipe->age = start_age;
    swipe->duration = duration;
    swipe->type = 13;
    swipe->point_count = 0;
    swipe->last_update = 0;
    swipe->shader_handle = shader_handle;

    if (shader_handle < 0 && duration != 0.0f) {
        ri.Printf(1, "RE_SwipeBegin: Invalid shader handle\n");
        last_swipe_frame = frame;
        return;
    }
    last_swipe_frame = frame;
}

void __cdecl RE_SwipePoint(const float top[3], const float bottom[3], float time)
{
    swipe_t *swipe;
    int count;
    /* Deliberate deviation: the original has no check here and writes into
       swipes[-1] (memory before the array) if no swipe was begun. */
    if (num_swipes <= 0)
        return;
    swipe = &swipes[num_swipes - 1];
    count = swipe->point_count;
    if (count >= 1024)
        return;
    memcpy(swipe->points[count], top, 3 * sizeof(float));
    memcpy(swipe->points[count] + 3, bottom, 3 * sizeof(float));
    swipe->points[count][6] = time;
    swipe->point_count = count + 1;
}

void __cdecl RE_SwipeEnd(void)
{
}

void __cdecl R_AddSwipeSurfaces(void)
{
    int frame = tr.frameCount;
    int now, i;
    if (frame != last_swipe_frame) {
        num_swipes = 0;
        return;
    }
    if (num_swipes == 0)
        return;

    tr.currentEntityNum = ENTITYNUM_WORLD;
    tr.shiftedEntityNum = ENTITYNUM_WORLD << ENTITYNUM_SHIFT;
    now = tr.refdef.time;
    for (i = 0; i < num_swipes; ++i) {
        swipe_t *swipe = &swipes[i];
        int delta = 0;
        if (swipe->point_count != 0) {
            if (swipe->last_update != 0)
                delta = now - swipe->last_update;
            swipe->last_update = now;
            if (delta != 0)
                swipe->age = (float)delta + swipe->age;
            R_AddDrawSurf(swipe, R_GetShaderByHandle(swipe->shader_handle), 0, 0);
        }
    }
}

void __cdecl RB_DrawSwipeSurface(void *surface)
{
    swipe_t *swipe = (swipe_t *)surface;
    float duration, age, inverse_duration;
    int point_count, i;
    const float *points;
    if (!surface)
        return;
    duration = swipe->duration;
    age = swipe->age;
    point_count = swipe->point_count;
    inverse_duration = 1.0f / duration;
    RB_CheckOverflow(point_count * 2, point_count * 6);
    RB_StreamBeginDrawSurf();
    /* points walks the per-point time (element 6); the vertices precede it. */
    points = &swipe->points[0][6];
    for (i = 0; i < point_count; ++i, points += 7) {
        float color = (float)(1.0 - ((double)age - (double)*points) * (double)inverse_duration);
        /* The original skips points with intensity <= 0 (not just < 0). */
        if (color <= 0.0f || age < *points) {
            /* The original stores the cleared count in the swipe record, so a
               fully expired swipe is not added again. */
            if (i == point_count - 1) {
                point_count = 0;
                swipe->point_count = 0;
            }
        } else {
            if (color > 1.0f)
                color = 1.0f;
            RB_Color4f(color, color, color, color);
            RB_Texcoord2f((float)i / (float)point_count, 1.0f);
            RB_Vertex3fv(points - 6);
            RB_Texcoord2f((float)i / (float)point_count, 0.0f);
            RB_Vertex3fv(points - 3);
        }
    }
    RB_StreamEndDrawSurf();
}
