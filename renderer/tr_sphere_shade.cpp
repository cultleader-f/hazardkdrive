/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

/* tr_sphere_shade.cpp: sphere lighting. R_Sphere_SetupEntity gathers the lights
 * around the current entity into six directional colours
 * (backEnd.spherePointColors) and picks the RB_Light_* function that colours
 * its vertices by their normals. */
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "tr_local.h"
#include "../qcommon/qfiles.h"
#include "tr_public.h"

static float sphereAmbient[3];
static int32_t sphereLightReferenceCount;
static sphereSun_t sphereSun;

static void __cdecl R_Sphere_SetupLightDir(void);
static void __cdecl R_Sphere_NormalizeColors(void);
static void __cdecl R_Sphere_EmphasizeColors(void);
static void __cdecl R_Sphere_AddSpotLight(sphereLight_t *light);
static void __cdecl R_Sphere_DrawDebugLine(sphereLight_t *light, float brightness, const float *position);
static void __cdecl RB_Light_Sphere(unsigned char *colors);
static void __cdecl RB_Light_Sphere_ExactDLights(unsigned char *colors);

static const float sphereDirections[6][3] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};

static void __cdecl RB_Light_FullbrightSphere(unsigned char *colors)
{
    int i;
    for (i = 0; i < tess.numVertices; i++)
    {
        colors[i * 4] = 255;
        colors[i * 4 + 1] = 255;
        colors[i * 4 + 2] = 255;
        colors[i * 4 + 3] = 255;
    }
}

static bool __cdecl R_Sphere_CalculateSphereOrigin(void)
{
    trRefEntity_t *entity = (trRefEntity_t *)(uintptr_t)backEnd.currentEntity;
    const dtiki_t *tiki = (const dtiki_t *)(uintptr_t)entity->e.sphereTikiAddress;
    const sphereFrame_t *frame = (const sphereFrame_t *)(uintptr_t)entity->e.sphereFrameAddress;
    const float *base;
    float radius, local[3];
    int i, j;
    if (!tiki || !frame)
        return false;
    radius = (float)((double)(tiki->skelIndex < 0 ? frame->tanRadius : frame->skeletalRadius) * entity->e.scale * tiki->load_scale);
    backEnd.sphereRadius = (float)((double)radius * 0.5);
    base = (entity->e.renderfx & 0x80000) ? entity->e.lightingOrigin : entity->e.origin;
    for (i = 0; i < 3; i++)
    {
        float midpoint = (float)((double)frame->bounds[1][i] + frame->bounds[0][i]);
        midpoint = (float)((double)midpoint * 0.5 + tiki->load_origin[i]);
        midpoint = (float)((double)tiki->light_offset[i] + midpoint);
        local[i] = (float)((double)entity->e.scale * tiki->load_scale * midpoint);
    }
    for (i = 0; i < 3; i++)
    {
        float sum = (float)((double)entity->e.axis[0][i] * local[0]);
        for (j = 1; j < 3; j++)
            sum = (float)((double)entity->e.axis[j][i] * local[j] + sum);
        backEnd.sphereOrigin[i] = (float)((double)sum + base[i]);
    }
    for (i = 0; i < 3; i++)
        backEnd.sphereLocalOrigin[i] = local[i];
    return true;
}

static bool __cdecl R_Sphere_ResetPointColors(void)
{
    const trRefEntity_t *entity = (const trRefEntity_t *)(uintptr_t)backEnd.currentEntity;
    float additive[3] = {0, 0, 0}, base[3];
    int i, j, hasAdditive = 0, usesLights;
    if (entity)
    {
        if (entity->e.renderfx & RF_LIGHTOFFSET)
        {
            for (j = 0; j < 3; j++)
                additive[j] = (float)entity->e.shaderRGBA[j];
            hasAdditive = 1;
        }
        else if (entity->e.renderfx & RF_MINLIGHT)
        {
            additive[0] = additive[1] = additive[2] = (float)((double)tr.identityLight * 32.0);
            hasAdditive = 1;
        }
    }
    usesLights = tr.numSphereStaticLights != 0 && !r_fullbright->integer && backEnd.sphereLeaves[0] != 0;
    for (j = 0; j < 3; j++)
    {
        base[j] = usesLights ? sphereAmbient[j] : (float)tr.identityLightByte;
        if (hasAdditive)
            base[j] = (float)((double)base[j] + additive[j]);
    }
    for (i = 0; i < 6; i++)
        for (j = 0; j < 3; j++)
            backEnd.spherePointColors[i][j] = base[j];
    return usesLights != 0;
}

static void __cdecl R_Sphere_BuildStaticLights(sphereLight_t **out)
{
    world_t *world = (world_t *)(uintptr_t)tr.world;
    int i, j;
    if (world->vis)
    {
        for (i = 0; i < 4; i++)
        {
            mnode_t *leaf = (mnode_t *)(uintptr_t)backEnd.sphereLeaves[i];
            if (!leaf)
                return;
            for (j = 0; j < leaf->numSphereLights; j++)
            {
                uint32_t *addresses = (uint32_t *)(uintptr_t)leaf->sphereLights;
                sphereLight_t *light = (sphereLight_t *)(uintptr_t)addresses[j];
                const mnode_t *lightLeaf = (const mnode_t *)(uintptr_t)light->leaf;
                int area = lightLeaf->area;
                if (!(backEnd.refdef.areamask[area >> 3] & (1u << (area & 7))) && light->referenceCount != sphereLightReferenceCount)
                {
                    out[backEnd.sphereLightCount++] = light;
                    light->referenceCount = sphereLightReferenceCount;
                }
            }
        }
    }
    else
    {
        for (i = 0; i < tr.numSphereStaticLights; i++)
            out[backEnd.sphereLightCount++] = &tr.sphereStaticLights[i];
    }
}

static void __cdecl R_Sphere_BuildDLights(sphereLight_t **out)
{
    int i, j;
    int count = backEnd.refdef.num_dlights;
    backEnd.numSphereDynamicLights = 0;
    backEnd.sphereNoColorNormalize = (count > 0);
    if (count <= 0)
    {
        backEnd.sphereColorFunction = (void (*)(void))RB_Light_Sphere;
        return;
    }
    backEnd.sphereColorFunction = (void (*)(void))RB_Light_Sphere_ExactDLights;
    for (i = 0; i < backEnd.refdef.num_dlights; i++)
    {
        const dlight_t *lights = (const dlight_t *)(uintptr_t)backEnd.refdef.dlights;
        const dlight_t *light = &lights[i];
        const trRefEntity_t *entity;
        float direction[3], relative[3];
        if (backEnd.numSphereDynamicLights == 32)
            return;
        for (j = 0; j < 3; j++)
            direction[j] = light->origin[j] - backEnd.sphereOrigin[j];
        if (VectorLength(direction) > (double)light->radius + backEnd.sphereRadius)
            continue;
        entity = (const trRefEntity_t *)(uintptr_t)backEnd.currentEntity;
        for (j = 0; j < 3; j++)
            relative[j] = light->origin[j] - entity->e.origin[j];
        for (j = 0; j < 3; j++)
        {
            backEnd.sphereDynamicLights[backEnd.numSphereDynamicLights].localOrigin[j] = (float)((double)entity->e.axis[j][0] * relative[0] + (double)entity->e.axis[j][1] * relative[1] +
                                                                                                 (double)entity->e.axis[j][2] * relative[2]);
        }
        backEnd.sphereDynamicLights[backEnd.numSphereDynamicLights].lightIndex = i;
        backEnd.numSphereDynamicLights++;
    }
    (void)out;
}

static bool __cdecl R_Sphere_SetupGlobals(void)
{
    static const int8_t sampleOffsets[9][3] = {
        {0, 0, 0}, {0, 0, 1}, {1, 0, 0}, {0, 1, 0}, {-1, 0, 0}, {0, -1, 0}, {1, 1, 0}, {-1, -1, 0}, {0, 0, -1}};
    trRefEntity_t *entity = (trRefEntity_t *)(uintptr_t)backEnd.currentEntity;
    int i, j, count;
    if ((backEnd.refdef.rdflags & 1) || (entity && (entity->e.renderfx & RF_FULLBRIGHT)))
    {
        float light = (float)tr.identityLightByte;
        for (i = 0; i < 6; i++)
            for (j = 0; j < 3; j++)
                backEnd.spherePointColors[i][j] = light;
        return false;
    }
    if (!R_Sphere_CalculateSphereOrigin())
        return false;
    sphereLightReferenceCount++;
    for (i = 0; i < 4; i++)
        backEnd.sphereLeaves[i] = 0;
    count = 0;
    for (i = 0; i < 9; i++)
    {
        float point[3];
        mnode_t *leaf;
        for (j = 0; j < 3; j++)
            point[j] = (float)((double)backEnd.sphereRadius * sampleOffsets[i][j] + backEnd.sphereOrigin[j]);
        leaf = R_PointInLeaf(point);
        if (leaf->area == -1)
            continue;
        for (j = 0; j < 4; j++)
            if (backEnd.sphereLeaves[j] == leaf)
                break;
        if (j == 4 && count < 4)
            backEnd.sphereLeaves[count++] = leaf;
    }
    backEnd.sphereLightCount = 0;
    backEnd.sphereColorFunction = (void (*)(void))RB_Light_Sphere;
    return true;
}

void __cdecl R_Sphere_InitLights(void)
{
    char *data = (char *)ri.CM_EntityString();
    int i;
    sphereSun.exists = 0;
    for (i = 0; i < 3; i++)
        sphereAmbient[i] = 0;
    backEnd.sphereNoColorNormalize = 0;
    backEnd.sphereColorFunction = (void (*)(void))RB_Light_Sphere;
    while (data)
    {
        const char *key = COM_Parse(&data);
        if (!strcmp(key, "suncolor"))
        {
            float multiplier = (float)(int32_t)(1u << ((unsigned)tr.overbrightBits & 31));
            const char *value = COM_Parse(&data);
            (void)sscanf(value, "%f %f %f", &sphereSun.color[0], &sphereSun.color[1], &sphereSun.color[2]);
            sphereSun.exists = 1;
            for (i = 0; i < 3; i++)
                sphereSun.color[i] = (float)((double)multiplier * sphereSun.color[i]);
        }
        else if (!strcmp(key, "sundirection"))
        {
            float angles[3];
            const char *value = COM_Parse(&data);
            (void)sscanf(value, "%f %f %f", &angles[0], &angles[1], &angles[2]);
            AngleVectors(angles, sphereSun.direction, NULL, NULL);
            sphereSun.exists = 1;
        }
        else if (!strcmp(key, "sunflare"))
        {
            float position[3];
            const char *value = COM_Parse(&data);
            (void)sscanf(value, "%f %f %f", &position[0], &position[1], &position[2]);
            R_SetSunFlare(position);
        }
        else if (!strcmp(key, "sunflare_inportalsky"))
        {
            const char *value = COM_Parse(&data);
            if (atof(value) != 0.0)
                R_SunFlareInPortalSky();
        }
        else if (!strcmp(key, "ambientlight"))
        {
            const char *value = COM_Parse(&data);
            (void)sscanf(value, "%f %f %f", &sphereAmbient[0], &sphereAmbient[1], &sphereAmbient[2]);
        }
    }
}

typedef struct sphere_trace_s
{
    uint8_t unknown_000[8];
    float fraction;
    float endPosition[3];
    uint8_t unknown_018[0x14];
    int32_t surfaceFlags;
    uint8_t remaining[0x0c];
} sphere_trace_t;
typedef void(__cdecl *sphere_box_trace_fn)(void *, const float *, const float *, const float *, const float *, int, int, int);

static void __cdecl R_Sphere_AddLight(sphereLight_t *light)
{
    trRefEntity_t *entity = (trRefEntity_t *)(uintptr_t)backEnd.currentEntity;
    float relative[3], local[3], difference[3], distanceSquared, inverse, brightness;
    int i, j;
    if ((light->intensity > 0 && (entity->e.renderfx & 0x08000000)) ||
        (light->intensity < 0 && !(entity->e.renderfx & 0x08000000)))
        return;
    if (light->needsTrace)
    {
        sphere_trace_t trace;
        sphere_box_trace_fn traceFn = (sphere_box_trace_fn)ri.CM_BoxTrace;
        traceFn(&trace, backEnd.sphereOrigin, light->origin, NULL, NULL, 0, 1, 0);
        if (trace.fraction < 1.0f)
            return;
        entity = (trRefEntity_t *)(uintptr_t)backEnd.currentEntity;
    }
    if (light->spotLight)
    {
        R_Sphere_AddSpotLight(light);
        return;
    }
    for (i = 0; i < 3; i++)
        relative[i] = light->origin[i] - entity->e.origin[i];
    for (i = 0; i < 3; i++)
        local[i] = (float)((double)entity->e.axis[i][0] * relative[0] + (double)entity->e.axis[i][1] * relative[1] + (double)entity->e.axis[i][2] * relative[2]);
    for (i = 0; i < 3; i++)
        difference[i] = local[i] - backEnd.sphereLocalOrigin[i];
    distanceSquared = (float)((double)difference[0] * difference[0] + (double)difference[1] * difference[1] + (double)difference[2] * difference[2]);
    inverse = Q_rsqrt(distanceSquared);
    inverse = (float)((double)inverse * inverse);
    brightness = light->intensity;
    if (brightness < 0)
        brightness = (float)((double)brightness * -1.0);
    brightness = (float)((double)brightness * 30000.0 * inverse);
    if (brightness < 1.0f)
        return;
    if (light->maxIntensity != 0.0f && light->maxIntensity < brightness)
        brightness = light->maxIntensity;
    R_Sphere_DrawDebugLine(light, brightness, local);
    for (i = 0; i < 6; i++)
    {
        float direction[3], dot;
        for (j = 0; j < 3; j++)
            direction[j] = (float)((double)backEnd.sphereRadius * sphereDirections[i][j] + difference[j]);
        VectorNormalizeFast(direction);
        dot = (float)((double)sphereDirections[i][0] * direction[0] + (double)sphereDirections[i][1] * direction[1] + (double)sphereDirections[i][2] * direction[2]);
        if (dot < 0)
            continue;
        dot = (float)((double)dot * brightness);
        for (j = 0; j < 3; j++)
            backEnd.spherePointColors[i][j] = (float)((double)light->color[j] * dot + backEnd.spherePointColors[i][j]);
    }
}

static void __cdecl R_Sphere_AddSpotLight(sphereLight_t *light)
{
    trRefEntity_t *entity = (trRefEntity_t *)(uintptr_t)backEnd.currentEntity;
    float relative[3], local[3], difference[3], localDirection[3], slope = light->spotRadiusByDistance;
    float lengthSquared, inverse, brightness, depth;
    int i, j;
    if (slope < 0)
    {
        float projected, closest[3], offset[3];
        projected = (float)((double)backEnd.sphereOrigin[0] * light->spotDirection[0] + (double)backEnd.sphereOrigin[1] * light->spotDirection[1] + (double)backEnd.sphereOrigin[2] * light->spotDirection[2] -
                            ((double)light->origin[0] * light->spotDirection[0] + (double)light->origin[1] * light->spotDirection[1] + (double)light->origin[2] * light->spotDirection[2]));
        projected = -projected;
        for (i = 0; i < 3; i++)
        {
            closest[i] = (float)((double)projected * light->spotDirection[i] + backEnd.sphereOrigin[i]);
            offset[i] = closest[i] - light->origin[i];
        }
        lengthSquared = (float)((double)offset[0] * offset[0] + (double)offset[1] * offset[1] + (double)offset[2] * offset[2]);
        if ((double)slope * slope < lengthSquared)
        {
            float scale = (float)(-(double)slope * Q_rsqrt(lengthSquared));
            for (i = 0; i < 3; i++)
                offset[i] = (float)((double)offset[i] * scale);
        }
        for (i = 0; i < 3; i++)
            relative[i] = (float)((double)(float)(light->origin[i] - entity->e.origin[i]) + offset[i]);
        slope = 1.25f;
    }
    else
    {
        for (i = 0; i < 3; i++)
            relative[i] = light->origin[i] - entity->e.origin[i];
    }
    for (i = 0; i < 3; i++)
    {
        local[i] = (float)((double)entity->e.axis[i][0] * relative[0] + (double)entity->e.axis[i][1] * relative[1] + (double)entity->e.axis[i][2] * relative[2]);
        difference[i] = local[i] - backEnd.sphereLocalOrigin[i];
    }
    lengthSquared = (float)((double)difference[0] * difference[0] + (double)difference[1] * difference[1] + (double)difference[2] * difference[2]);
    inverse = Q_rsqrt(lengthSquared);
    inverse = (float)((double)inverse * inverse);
    brightness = (float)((double)light->intensity * 30000.0 * inverse);
    if (brightness < 1.0f)
        return;
    entity = (trRefEntity_t *)(uintptr_t)backEnd.currentEntity;
    for (i = 0; i < 3; i++)
        localDirection[i] = (float)((double)entity->e.axis[i][0] * light->spotDirection[0] + (double)entity->e.axis[i][1] * light->spotDirection[1] + (double)entity->e.axis[i][2] * light->spotDirection[2]);
    depth = (float)(-((double)localDirection[0] * difference[0] + (double)localDirection[1] * difference[1] + (double)localDirection[2] * difference[2]));
    if (depth < -backEnd.sphereRadius)
        return;
    for (i = 0; i < 6; i++)
    {
        float facing = (float)(-((double)localDirection[0] * sphereDirections[i][0] + (double)localDirection[1] * sphereDirections[i][1] + (double)localDirection[2] * sphereDirections[i][2]));
        float closest[3], cone, length, factor, intensity;
        if (facing < 0 || depth < 0)
            continue;
        for (j = 0; j < 3; j++)
            closest[j] = (float)((double)depth * localDirection[j] + difference[j]);
        cone = (float)((double)depth * slope);
        length = VectorLength(closest);
        if (length >= cone)
            continue;
        factor = ((double)cone - 32.0 < length) ? (float)(((double)cone - length) * 0.03125) : 1.0f;
        intensity = (float)((double)facing * brightness * factor);
        if (intensity < 0)
            continue;
        for (j = 0; j < 3; j++)
            backEnd.spherePointColors[i][j] = (float)((double)light->color[j] * intensity + backEnd.spherePointColors[i][j]);
    }
    R_Sphere_DrawDebugLine(light, brightness, local);
}

static void __cdecl R_Sphere_DrawDebugLine(sphereLight_t *light, float brightness, const float *position)
{
    float color[3];
    int i, j;
    if (!r_light_lines->integer || !(brightness >= r_light_lines->value))
        return;
    qglPushMatrix();
    qglLoadMatrixf(backEnd.modelViewMatrix);
    GL_State(0x300);
    qglDepthRange(0.0, 0.0);
    qglDisable(0xde1);
    for (j = 0; j < 3; j++)
        color[j] = (float)((double)brightness / 255.0 * light->color[j]);
    if (color[0] > 1.0f || color[1] > 1.0f || color[2] > 1.0f)
        NormalizeColor(color, color);
    qglColor3fv(color);
    qglBegin(1);
    qglVertex3fv(position);
    qglVertex3fv(backEnd.sphereLocalOrigin);
    for (i = 0; i < 6; i++)
    {
        float point[3];
        for (j = 0; j < 3; j++)
            point[j] = (float)((double)sphereDirections[i][j] * backEnd.sphereRadius + position[j]);
        qglVertex3fv(position);
        qglVertex3fv(point);
    }
    qglEnd();
    qglEnable(0xde1);
    qglDepthRange(0.0, 1.0);
    qglPopMatrix();
}

static void __cdecl R_Sphere_Light_Sun(void)
{
    sphere_trace_t trace;
    sphere_box_trace_fn traceFn;
    float end[3], direction[3];
    trRefEntity_t *entity;
    int i, j, visible;
    if (!sphereSun.exists)
        return;
    for (i = 0; i < 3; i++)
        end[i] = (float)((double)sphereSun.direction[i] * 16384.0 + backEnd.sphereOrigin[i]);
    traceFn = (sphere_box_trace_fn)ri.CM_BoxTrace;
    traceFn(&trace, backEnd.sphereOrigin, end, NULL, NULL, 0, 1, 0);
    visible = (trace.surfaceFlags & 4) != 0;
    if (r_light_sun_line->integer)
    {
        float relative[3], local[3];
        entity = (trRefEntity_t *)(uintptr_t)backEnd.currentEntity;
        for (i = 0; i < 3; i++)
            relative[i] = trace.endPosition[i] - entity->e.origin[i];
        for (i = 0; i < 3; i++)
            local[i] = (float)((double)entity->e.axis[i][0] * relative[0] + (double)entity->e.axis[i][1] * relative[1] + (double)entity->e.axis[i][2] * relative[2]);
        GL_State(0x300);
        qglPushMatrix();
        qglLoadMatrixf(backEnd.modelViewMatrix);
        qglDepthRange(0.0, 0.0);
        qglDisable(0xde1);
        qglBegin(1);
        qglColor3f(visible ? 1.0f : 0.0f, visible ? 1.0f : 0.0f, 0.0f);
        qglVertex3fv(backEnd.sphereLocalOrigin);
        qglColor3f(1.0f, 1.0f, 1.0f);
        qglVertex3fv(local);
        qglEnd();
        qglEnable(0xde1);
        qglDepthRange(0.0, 1.0);
        qglPopMatrix();
    }
    if (!visible)
        return;
    entity = (trRefEntity_t *)(uintptr_t)backEnd.currentEntity;
    for (i = 0; i < 3; i++)
        direction[i] = (float)((double)entity->e.axis[i][0] * sphereSun.direction[0] + (double)entity->e.axis[i][1] * sphereSun.direction[1] + (double)entity->e.axis[i][2] * sphereSun.direction[2]);
    VectorNormalizeFast(direction);
    for (i = 0; i < 6; i++)
    {
        float dot = (float)((double)direction[0] * sphereDirections[i][0] + (double)direction[1] * sphereDirections[i][1] + (double)direction[2] * sphereDirections[i][2]);
        if (dot > 0)
            for (j = 0; j < 3; j++)
                backEnd.spherePointColors[i][j] = (float)((double)sphereSun.color[j] * dot + backEnd.spherePointColors[i][j]);
    }
}

void __cdecl R_Sphere_SetupEntity(void)
{
    sphereLight_t *lights[1532];
    trRefEntity_t *entity = (trRefEntity_t *)(uintptr_t)backEnd.currentEntity;
    int i;
    if (!(entity->e.renderfx & 0x08000200))
    {
        backEnd.sphereColorFunction = (void (*)(void))RB_CalcDiffuseColor;
        (void)R_Sphere_CalculateSphereOrigin();
        entity = (trRefEntity_t *)(uintptr_t)backEnd.currentEntity;
        R_SetupEntityLighting(&tr.refdef, entity, backEnd.sphereOrigin);
        return;
    }
    if ((entity->e.renderfx & RF_FULLBRIGHT) || r_light_nolight->integer)
    {
        backEnd.sphereColorFunction = (void (*)(void))RB_Light_FullbrightSphere;
        return;
    }
    if (!R_Sphere_SetupGlobals() || !R_Sphere_ResetPointColors())
        return;
    if (sphereSun.exists)
        R_Sphere_Light_Sun();
    R_Sphere_BuildStaticLights(lights);
    R_Sphere_BuildDLights(lights);
    backEnd.pc.c_characterlights += backEnd.sphereLightCount;
    for (i = 0; i < backEnd.sphereLightCount; i++)
        R_Sphere_AddLight(lights[i]);
    R_Sphere_SetupLightDir();
    R_Sphere_EmphasizeColors();
    R_Sphere_NormalizeColors();
}

static uint32_t float_bits(float v)
{
    uint32_t bits;
    memcpy(&bits, &v, sizeof(bits));
    return bits;
}
static float bits_float(uint32_t bits)
{
    float v;
    memcpy(&v, &bits, sizeof(v));
    return v;
}

static void __cdecl RB_Light_Sphere(unsigned char *colors)
{
    int i, j;
    for (i = 0; i < tess.numVertices; i++)
    {
        uint32_t raw[3];
        float magnitude[3];
        unsigned index[3];
        for (j = 0; j < 3; j++)
        {
            raw[j] = float_bits(tess.normals[i][j]);
            index[j] = (unsigned)(2 * j) + (raw[j] >> 31);
            magnitude[j] = bits_float(raw[j] & 0x7fffffffu);
        }
        for (j = 0; j < 3; j++)
        {
            float light = (float)((double)magnitude[0] * backEnd.spherePointColors[index[0]][j] +
                                  (double)magnitude[1] * backEnd.spherePointColors[index[1]][j] +
                                  (double)magnitude[2] * backEnd.spherePointColors[index[2]][j]);
            float excess = (float)((double)light - 255.0);
            uint32_t excessBits = float_bits(excess);
            if (excessBits >> 31)
                excessBits = 0;
            light = (float)((double)light - bits_float(excessBits));
            colors[i * 4 + j] = (unsigned char)myftol(light);
        }
        colors[i * 4 + 3] = 255;
    }
}

static void __cdecl RB_Light_Sphere_ExactDLights(unsigned char *colors)
{
    float overbright = (float)(int32_t)(1u << ((unsigned)r_mapLightShift & 31));
    int vertex, channel, i;
    for (vertex = 0; vertex < tess.numVertices; vertex++)
    {
        uint32_t raw[3];
        unsigned index[3];
        float magnitude[3];
        int result[3];
        for (i = 0; i < 3; i++)
        {
            raw[i] = float_bits(tess.normals[vertex][i]);
            index[i] = (unsigned)(2 * i) + (raw[i] >> 31);
            magnitude[i] = bits_float(raw[i] & 0x7fffffffu);
        }
        for (channel = 0; channel < 3; channel++)
        {
            float initial = (float)((double)backEnd.spherePointColors[index[0]][channel] * magnitude[0]);
            float excess;
            uint32_t bits;
            initial = (float)((double)backEnd.spherePointColors[index[1]][channel] * magnitude[1] + initial);
            initial = (float)((double)backEnd.spherePointColors[index[2]][channel] * magnitude[2] + initial);
            excess = (float)((double)initial - 255.0);
            bits = float_bits(excess);
            if (bits >> 31)
                bits = 0;
            initial = (float)((double)initial - bits_float(bits));
            result[channel] = (int)initial;
            if (overbright != 0.0f)
                result[channel] = (int)((double)result[channel] * overbright);
        }
        for (i = 0; i < backEnd.numSphereDynamicLights; i++)
        {
            const sphereDynamicLight_t *stored = &backEnd.sphereDynamicLights[i];
            const dlight_t *lights = (const dlight_t *)(uintptr_t)backEnd.refdef.dlights;
            const dlight_t *light = &lights[stored->lightIndex];
            float delta[3], dot, distanceSquared, inverse, strength;
            for (channel = 0; channel < 3; channel++)
                delta[channel] = stored->localOrigin[channel] - tess.positions[vertex][channel];
            dot = (float)((double)delta[0] * tess.normals[vertex][0] + (double)delta[1] * tess.normals[vertex][1] + (double)delta[2] * tess.normals[vertex][2]);
            if (dot < 0)
                continue;
            distanceSquared = (float)((double)delta[0] * delta[0] + (double)delta[1] * delta[1] + (double)delta[2] * delta[2]);
            inverse = Q_rsqrt(distanceSquared);
            strength = (float)((double)light->radius * 30000.0 * inverse * inverse * inverse * dot);
            for (channel = 0; channel < 3; channel++)
                result[channel] = (int)((double)result[channel] + (double)light->color[channel] * strength);
        }
        if (((uint32_t)(result[0] | result[1] | result[2]) & 0xffffff00u) != 0)
        {
            int maximum = result[0] > result[1] ? result[0] : result[1];
            float scale;
            if (result[2] > maximum)
                maximum = result[2];
            scale = (float)(255.0 / (double)maximum);
            for (channel = 0; channel < 3; channel++)
                result[channel] = (int)((double)result[channel] * scale);
        }
        for (channel = 0; channel < 3; channel++)
            colors[vertex * 4 + channel] = (unsigned char)result[channel];
        colors[vertex * 4 + 3] = 255;
    }
}

static void __cdecl R_Sphere_SetupLightDir(void)
{
    float result[3] = {0, 0, 0};
    int i, j;
    for (i = 0; i < 6; i++)
    {
        float length = VectorLength(backEnd.spherePointColors[i]);
        for (j = 0; j < 3; j++)
            result[j] = (float)((double)result[j] + (double)sphereDirections[i][j] * length);
    }
    VectorNormalize(result);
    for (j = 0; j < 3; j++)
    {
        trRefEntity_t *entity = (trRefEntity_t *)(uintptr_t)backEnd.currentEntity;
        entity->lightDir[j] = result[j];
    }
}

static void __cdecl R_Sphere_NormalizeColors(void)
{
    float multiplier;
    int i, j;
    if (backEnd.sphereNoColorNormalize)
        return;
    multiplier = (float)(int32_t)(1u << ((unsigned)r_mapLightShift & 31));
    for (i = 0; i < 6; i++)
    {
        float *color = backEnd.spherePointColors[i];
        for (j = 0; j < 3; j++)
            color[j] = (float)((double)color[j] * multiplier);
        if (color[0] > 255.0 || color[1] > 255.0 || color[2] > 255.0)
        {
            NormalizeColor(color, color);
            for (j = 0; j < 3; j++)
                color[j] = (float)((double)color[j] * 255.0);
        }
    }
}

static void __cdecl R_Sphere_EmphasizeColors(void)
{
    int i, j;
    if (r_light_emphasizePercent->integer)
    {
        /* The original multiplies by the double __real@3f847ae140000000, which is 0.01f widened. */
        float scale = (float)((double)r_light_emphasizePercent->value * (double)0.01f + 1.0);
        for (i = 0; i < 6; i++)
            for (j = 0; j < 3; j++)
                backEnd.spherePointColors[i][j] = (float)((double)backEnd.spherePointColors[i][j] * scale);
    }
    if (r_light_emphasize->integer > 1)
    {
        for (i = 0; i < 6; i++)
            for (j = 0; j < 3; j++)
                backEnd.spherePointColors[i][j] = (float)((double)backEnd.spherePointColors[i][j] + r_light_emphasize->value);
    }
}
