/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

/* tr_sun_flare.cpp: lens flares for the sun, for entities (torches) and for
 * dynamic lights, read from scripts/lensflare2.txt. */
#include "tr_local.h"
#include "tr_public.h"
#include <stdlib.h>
#include <stdio.h>

class lens_flare
{
public:
    static const int max_flares = 20;

    lens_flare();
    virtual void Try();
    virtual void Init(const char *which);
    void SetVect(const float *vector);
    bool CheckRange();
    bool CheckRay();
    bool ScreenCalc();
    void ScreenBlend();

    float dotMin;
    float fullScale;
    int32_t numFlares;
    flareItem_t flares[max_flares];
    shader_t *fullscreenShader;
    int32_t fullFade;
    int32_t blendActive;
    float tracePosition[3];
    float position[3];
    float color[3];
    float alpha;
    float screen[2];
    float dot;
    int32_t lastTime;
    float lastBrightness;
    uint8_t inPortalSky;
    int32_t initialized;
};

/* a dynamic light's flare also draws a corona at the light */
class dlight_lens_flare : public lens_flare
{
public:
    virtual void Try();
    virtual void Init(const char *which);

    shader_t *coronaShader;
};

static lens_flare lens;
static lens_flare torches;
static dlight_lens_flare dlights;
static uint8_t sunFlareActive;
static float sunFlarePosition[3];

lens_flare::lens_flare()
{
    color[0] = color[1] = color[2] = alpha = 1.0f;
}

void lens_flare::SetVect(const float *vector)
{
    int i;
    if (inPortalSky)
    {
        float offset[3], rotated[3];
        for (i = 0; i < 3; i++)
            offset[i] = vector[i] - tr.refdef.sky_origin[i];
        VectorRotate(offset, tr.refdef.sky_axis, rotated);
        for (i = 0; i < 3; i++)
            position[i] = tr.refdef.vieworg[i] + rotated[i];
        VectorNormalize(offset);
        for (i = 0; i < 3; i++)
            tracePosition[i] = (float)(tr.refdef.vieworg[i] + 16384.0 * (double)offset[i]);
    }
    else
    {
        for (i = 0; i < 3; i++)
            position[i] = vector[i];
        for (i = 0; i < 3; i++)
            tracePosition[i] = vector[i];
    }
}

bool lens_flare::CheckRange()
{
    float direction[3];
    int i;
    for (i = 0; i < 3; i++)
        direction[i] = position[i] - backEnd.view.origin[i];
    VectorNormalizeFast(direction);
    dot = (float)((double)backEnd.view.axis[0][0] * direction[0] +
                  (double)backEnd.view.axis[0][1] * direction[1] +
                  (double)backEnd.view.axis[0][2] * direction[2]);
    return dot > dotMin;
}

bool lens_flare::ScreenCalc()
{
    float eye[4], clip[4], point[4];
    volatile float sum;
    int i, j;
    bool visible = true;
    for (i = 0; i < 3; i++)
        point[i] = position[i];
    point[3] = 1.0f;
    for (i = 0; i < 4; i++)
    {
        sum = 0.0f;
        for (j = 0; j < 3; j++)
            sum = (float)((double)sum + (double)point[j] * tr.orModelMatrix[i + j * 4]);
        eye[i] = (float)((double)sum + tr.orModelMatrix[i + 12]);
    }
    for (i = 0; i < 4; i++)
    {
        sum = 0.0f;
        for (j = 0; j < 4; j++)
            sum = (float)((double)sum + (double)eye[j] * tr.view.known.projectionMatrix[i + j * 4]);
        clip[i] = sum;
    }
    for (i = 0; i < 3; i++)
        if (clip[i] >= clip[3] || clip[i] <= -clip[3])
            visible = false;
    for (i = 0; i < 2; i++)
        screen[i] = clip[i] / clip[3];
    return visible;
}

typedef struct flare_trace_s
{
    uint8_t unknown_000[8];
    float fraction;
    uint8_t unknown_00c[0x20];
    int32_t surfaceFlags;
    int32_t contents;
    uint8_t unknown_034[8];
} flare_trace_t;
typedef void(__cdecl *flare_trace_fn)(void *, const float *, const float *, const float *, const float *, int, int, int, int, const char *);
typedef char flare_trace_surface_offset[(offsetof(flare_trace_t, surfaceFlags) == 0x2c) ? 1 : -1];
typedef char flare_trace_contents_offset[(offsetof(flare_trace_t, contents) == 0x30) ? 1 : -1];

bool lens_flare::CheckRay()
{
    flare_trace_t trace;
    const unsigned char *interfaceBytes = (const unsigned char *)ri.GetTraceInterface();
    flare_trace_fn traceFn = *(const flare_trace_fn *)(const void *)(interfaceBytes + 0x1c);
    traceFn(&trace, backEnd.view.origin, NULL, NULL, tracePosition, -1, 0x2010001, 0, 1, "lens_flare::CheckRay");
    if (trace.contents & 0x2000000)
        return false;
    if (inPortalSky)
        return (trace.surfaceFlags & 4) != 0;
    return trace.fraction == 1.0f;
}

void lens_flare::ScreenBlend()
{
    int32_t elapsed;
    float fraction, opacity;
    if (!fullscreenShader || !blendActive)
        return;
    elapsed = backEnd.refdef.time - lastTime;
    if (elapsed > fullFade)
    {
        blendActive = 0;
        return;
    }
    fraction = (float)((double)(fullFade - elapsed) / (double)fullFade);
    opacity = (float)((double)fraction * lastBrightness);
    if (opacity <= 0.0001f)
    {
        blendActive = 0;
        return;
    }
    RB_Color4f(1.0f, 1.0f, 1.0f, opacity);
    RB_StreamBegin((void *)(uintptr_t)fullscreenShader, 0);
    RB_Vertex2f(-1.0f, -1.0f);
    RB_Vertex2f(1.0f, -1.0f);
    RB_Vertex2f(-1.0f, 1.0f);
    RB_Vertex2f(1.0f, 1.0f);
    RB_StreamEnd();
}

void lens_flare::Try()
{
    float diff[2], strength, square;
    int i;
    if (!ScreenCalc() || !CheckRange() || !CheckRay())
        return;
    diff[0] = (float)((double)screen[0] * -2.0);
    diff[1] = (float)((double)screen[1] * -2.0);
    strength = (float)(((double)dot - dotMin) / (1.0 - (double)dotMin));
    for (i = 0; i < numFlares; i++)
    {
        flareItem_t *item = &flares[i];
        float x = (float)((double)diff[0] * item->position + screen[0]);
        float y = (float)((double)diff[1] * item->position + screen[1]);
        float opacity = (float)((double)strength * alpha * item->alphaScale);
        RB_Color4f(color[0], color[1], color[2], opacity);
        RB_StreamBegin((void *)(uintptr_t)item->shader, 0);
        RB_Texcoord2f(0.0f, 0.0f);
        RB_Vertex2f(x - item->size, y + item->size);
        RB_Texcoord2f(1.0f, 0.0f);
        RB_Vertex2f(x + item->size, y + item->size);
        RB_Texcoord2f(0.0f, 1.0f);
        RB_Vertex2f(x - item->size, y - item->size);
        RB_Texcoord2f(1.0f, 1.0f);
        RB_Vertex2f(x + item->size, y - item->size);
        RB_StreamEnd();
    }
    lastTime = backEnd.refdef.time;
    blendActive = 1;
    square = (float)((double)strength * strength);
    square = (float)((double)square * square);
    lastBrightness = (float)((double)square * fullScale);
}

void dlight_lens_flare::Try()
{
    float size = r_lightcoronasize->value;
    lens_flare::Try();
    if (!CheckRay())
        return;
    CheckRange();
    if (dot <= 0.0f)
        return;
    RB_Color4f(color[0], color[1], color[2], alpha);
    RB_StreamBegin((void *)(uintptr_t)coronaShader, 0);
    RB_Texcoord2f(0.0f, 0.0f);
    RB_Vertex2f(screen[0] - size, screen[1] + size);
    RB_Texcoord2f(1.0f, 0.0f);
    RB_Vertex2f(screen[0] + size, screen[1] + size);
    RB_Texcoord2f(0.0f, 1.0f);
    RB_Vertex2f(screen[0] - size, screen[1] - size);
    RB_Texcoord2f(1.0f, 1.0f);
    RB_Vertex2f(screen[0] + size, screen[1] - size);
    RB_StreamEnd();
}

void lens_flare::Init(const char *which)
{
    char *data, *file, *token;
    initialized = 0;
    if (ri.FS_ReadFile("scripts/lensflare2.txt", (void **)&file) == -1)
    {
        ri.Printf(3, "WARNING: Could not open lens flare info file!\n");
        return;
    }
    data = file;
    while ((token = COM_ParseExt(&data, qtrue)) != NULL)
    {
        if (!data)
        {
            ri.Printf(3, "WARNING: could not find begin for section '%s' in lensflares\n", which);
            ri.FS_FreeFile(file);
            return;
        }
        if (!Q_stricmp(token, "begin"))
        {
            token = COM_ParseExt(&data, qfalse);
            if (!Q_stricmp(token, which))
                break;
        }
    }
    dotMin = 0.8f;
    fullScale = 0.7f;
    numFlares = 0;
    fullscreenShader = 0;
    initialized = 1;
    fullFade = 0;
    blendActive = 0;
    while ((token = COM_ParseExt(&data, qtrue)) != NULL)
    {
        if (!data)
        {
            ri.Printf(3, "WARNING: could not find end for section '%s' in lensflares\n", which);
            break;
        }
        if (!Q_stricmp(token, "dot_min"))
        {
            token = COM_ParseExt(&data, qfalse);
            if (!*token)
                ri.Printf(3, "WARNING: invalid dot_min in lensflares\n");
            else
                dotMin = (float)atof(token);
        }
        else if (!Q_stricmp(token, "flare"))
        {
            if (numFlares >= max_flares)
            {
                ri.Printf(3, "WARNING: more than %d flares in section '%s' in lensflares, ignoring the rest\n", max_flares, which);
                SkipRestOfLine(&data);
                continue;
            }
            flareItem_t *item = &flares[numFlares];
            item->alphaScale = 1.0f;
            token = COM_ParseExt(&data, qfalse);
            if (!*token)
            {
                ri.Printf(3, "WARNING: no flare arg 1 for flare '%d' in lensflares\n", numFlares);
                continue;
            }
            item->size = (float)atof(token);
            token = COM_ParseExt(&data, qfalse);
            if (!*token)
            {
                ri.Printf(3, "WARNING: no flare arg 2 for flare '%d' in lensflares\n", numFlares);
                continue;
            }
            item->position = (float)atof(token);
            token = COM_ParseExt(&data, qfalse);
            if (!*token)
            {
                ri.Printf(3, "WARNING: no flare arg 3 for flare '%d' in lensflares\n", numFlares);
                continue;
            }
            item->shader = (shader_t *)R_FindShader(token, -1, 0, 0, 0);
            token = COM_ParseExt(&data, qfalse);
            if (*token)
                item->alphaScale = (float)atof(token);
            numFlares++;
        }
        else if (!Q_stricmp(token, "fullscale"))
        {
            token = COM_ParseExt(&data, qfalse);
            if (!*token)
                ri.Printf(3, "WARNING: no arg for fullscale, assuming default (in lensflares)\n");
            else
                fullScale = (float)atof(token);
        }
        else if (!Q_stricmp(token, "fullscreen"))
        {
            token = COM_ParseExt(&data, qfalse);
            if (!*token)
                ri.Printf(3, "WARNING: no arg for fullsreen in lensflares\n");
            else
                fullscreenShader = (shader_t *)R_FindShader(token, -1, 0, 0, 0);
        }
        else if (!Q_stricmp(token, "fullfade"))
        {
            token = COM_ParseExt(&data, qfalse);
            if (!*token)
                ri.Printf(3, "WARNING: no arg for fullfade in lensflares\n");
            else
                fullFade = atoi(token);
        }
        else if (!Q_stricmp(token, "end"))
            break;
    }
    if (!numFlares)
        ri.Printf(3, "WARNING: no lensflares defined!\n");
    if (!fullscreenShader && !Q_stricmp("sun", which))
        ri.Printf(3, "WARNING: no full screen blend shader!\n");
    lastTime = backEnd.refdef.time - fullFade;
    ri.FS_FreeFile(file);
}

void dlight_lens_flare::Init(const char *which)
{
    lens_flare::Init(which);
    coronaShader = (shader_t *)R_FindShader("textures/sprites/corona", -1, 0, 0, 0);
}

void __cdecl R_InitLensFlare(void)
{
    sunFlareActive = 0;
    lens.Init("sun");
    torches.Init("entity");
    dlights.Init("dlight");
}

void __cdecl R_SetSunFlare(const float *position)
{
    int i;
    sunFlareActive = 1;
    for (i = 0; i < 3; i++)
        sunFlarePosition[i] = position[i];
}

void __cdecl R_SunFlareInPortalSky(void)
{
    lens.inPortalSky = 1;
}

typedef void(__cdecl *flare_placement_trace_fn)(void *, const float *, const float *, const float *, const float *, int, int, int);

void __cdecl R_DrawLensFlares(void)
{
    int i, j;
    if (!lens.numFlares || tr.renderingSkyPortal || !lens.initialized)
        return;
    R_RotateForViewer();
    if (r_place_sunflare->integer)
    {
        flare_trace_t result;
        float end[3], position[3];
        flare_placement_trace_fn traceFn = (flare_placement_trace_fn)ri.CM_BoxTrace;
        for (i = 0; i < 3; i++)
            end[i] = (float)((double)backEnd.view.axis[0][i] * 16384.0 + backEnd.view.origin[i]);
        traceFn(&result, backEnd.view.origin, end, NULL, NULL, 0, 1, 0);
        for (i = 0; i < 3; i++)
            position[i] = (float)((double)((const float *)(const void *)&result)[3 + i] - (double)backEnd.view.axis[0][i] * 0.01);
        ri.Cvar_Set("r_sunflare", va("%f %f %f", (double)position[0], (double)position[1], (double)position[2]));
    }
    qglPushMatrix();
    qglLoadIdentity();
    qglMatrixMode(0x1701);
    qglPushMatrix();
    qglLoadIdentity();
    qglOrtho(-1.0, 1.0, -1.0, 1.0, -99999.0, 99999.0);
    if (Q_stricmp(r_sunflare->string, "0"))
    {
        float position[3];
        lens.inPortalSky = (uint8_t)(r_sunflare_inportalsky->integer != 0);
        (void)VectorFromString(r_sunflare->string, position);
        lens.SetVect(position);
        lens.Try();
    }
    else if (sunFlareActive)
    {
        lens.SetVect(sunFlarePosition);
        lens.Try();
    }
    tess.noGlobalFog = 1;
    for (i = 0; i < backEnd.refdef.num_entities; i++)
    {
        trRefEntity_t *entities = (trRefEntity_t *)(uintptr_t)backEnd.refdef.entities;
        refEntity_t *entity = &entities[i].e;
        int sky = (entity->renderfx & RF_SKYENTITY) != 0;
        if (sky != (tr.renderingSkyPortal != 0))
            continue;
        if (entity->renderfx & 0x100)
        {
            dlights.inPortalSky = (uint8_t)sky;
            dlights.SetVect(entity->origin);
            entities = (trRefEntity_t *)(uintptr_t)backEnd.refdef.entities;
            entity = &entities[i].e;
            for (j = 0; j < 3; j++)
                dlights.color[j] = (float)((double)entity->shaderRGBA[j] / 255.0);
            dlights.Try();
        }
        entities = (trRefEntity_t *)(uintptr_t)backEnd.refdef.entities;
        entity = &entities[i].e;
        if (entity->renderfx & 8)
        {
            torches.inPortalSky = (uint8_t)((entity->renderfx & RF_SKYENTITY) != 0);
            torches.SetVect(entity->origin);
            entities = (trRefEntity_t *)(uintptr_t)backEnd.refdef.entities;
            entity = &entities[i].e;
            for (j = 0; j < 3; j++)
                torches.color[j] = (float)((double)entity->shaderRGBA[j] / 255.0);
            torches.Try();
        }
    }
    for (i = 0; i < backEnd.refdef.num_dlights; i++)
    {
        dlight_t *lights = (dlight_t *)(uintptr_t)backEnd.refdef.dlights;
        if (!(lights[i].type & 3))
            continue;
        dlights.inPortalSky = 0;
        dlights.SetVect(lights[i].origin);
        lights = (dlight_t *)(uintptr_t)backEnd.refdef.dlights;
        for (j = 0; j < 3; j++)
            dlights.color[j] = lights[i].color[j];
        dlights.Try();
    }
    if (!r_place_sunflare->integer)
        lens.ScreenBlend();
    tess.noGlobalFog = 0;
    qglPopMatrix();
    qglMatrixMode(0x1700);
    qglPopMatrix();
}
