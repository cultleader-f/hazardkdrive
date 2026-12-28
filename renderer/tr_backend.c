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

backEndState_t backEnd;
backEndData_t *backEndData[2];

/* OpenGL extension constant */
enum
{
    GL_ENV_8503 = 0x8503
};

/* GL_State bits */

enum
{
    ERR_DROP_LEVEL = 1,
    PRINT_DEVELOPER_LEVEL = 1,
    PRINT_WARNING_LEVEL = 3
};

/* the clip-plane view matrix for portals (id Tech 3's s_flipMatrix) */
static float s_flipMatrix[16] =
{
    0, 0, -1, 0,
    -1, 0, 0, 0,
    0, 1, 0, 0,
    0, 0, 0, 1
};

/* ---- the GL state cache --------------------------------------------------- */

/* Alice's: every call enables GL_TEXTURE_2D and binds, even when the texture
 * is already bound. */
void __cdecl GL_Bind(image_t *image)
{
    unsigned int texnum;

    if (!image) {
        ri.Printf(PRINT_WARNING_LEVEL, "GL_Bind: NULL image\n");
        texnum = ((image_t *)(tr.defaultImage))->texnum;
    } else {
        texnum = image->texnum;
    }

    if (r_nobind && r_nobind->integer && tr.dlightImage) {
        texnum = ((image_t *)(tr.dlightImage))->texnum;
    }

    if (image) {
        image->frameUsed = tr.frameCount;
    }
    glState.currentTextures[glState.currentTmu] = texnum;
    qglEnable(GL_TEXTURE_2D);
    qglBindTexture(GL_TEXTURE_2D, texnum);
}

/* An invalid unit is an error; if ri.Error returns, the unit is still
 * recorded. */
void __cdecl GL_SelectTexture(int unit)
{
    if (glState.currentTmu == unit) {
        return;
    }
    if (unit == 0 || unit == 1) {
        qglActiveTextureARB(GL_TEXTURE0_ARB + (unsigned int)unit);
        qglClientActiveTextureARB(GL_TEXTURE0_ARB + (unsigned int)unit);
    } else {
        ri.Error(ERR_DROP_LEVEL, "GL_SelectTexture: unit = %i", unit);
    }
    glState.currentTmu = unit;
}

static void select_unit_directly(int unit)
{
    qglActiveTextureARB(GL_TEXTURE0_ARB + (unsigned int)unit);
    qglClientActiveTextureARB(GL_TEXTURE0_ARB + (unsigned int)unit);
    glState.currentTmu = unit;
}

/* Unit 1 first, then unit 0. The environments are not used; with r_nobind
 * both units get the dlight image, but the images passed get frameUsed. */
void __cdecl GL_BindMultitexture(image_t *image0, unsigned int env0, image_t *image1,
                                 unsigned int env1)
{
    unsigned int texnum0 = image0->texnum, texnum1 = image1->texnum;
    (void)env0;
    (void)env1;

    if (r_nobind->integer && tr.dlightImage) {
        texnum0 = texnum1 = ((image_t *)(tr.dlightImage))->texnum;
    }

    if (glState.currentTextures[1] != texnum1) {
        if (glState.currentTmu != 1) {
            select_unit_directly(1);
        }
        image1->frameUsed = tr.frameCount;
        glState.currentTextures[1] = texnum1;
        qglBindTexture(GL_TEXTURE_2D, texnum1);
    }
    if (glState.currentTextures[0] != texnum0) {
        if (glState.currentTmu != 0) {
            select_unit_directly(0);
        }
        image0->frameUsed = tr.frameCount;
        glState.currentTextures[0] = texnum0;
        qglBindTexture(GL_TEXTURE_2D, texnum0);
    }
}

/* 0 front, 1 back, 2 two-sided; a mirror swaps front and back */
void __cdecl GL_Cull(int cullType)
{
    if (glState.faceCulling == cullType) {
        return;
    }
    glState.faceCulling = cullType;

    if (cullType == 2) {
        qglDisable(GL_CULL_FACE);
        return;
    }
    qglEnable(GL_CULL_FACE);
    if (cullType == 1) {
        qglCullFace(backEnd.view.isMirror ? GL_FRONT : GL_BACK);
    } else {
        qglCullFace(backEnd.view.isMirror ? GL_BACK : GL_FRONT);
    }
}

/* The mode is recorded before it is checked: an invalid one stays recorded. */
void __cdecl GL_TexEnv(int env)
{
    if (env == glState.texEnv[glState.currentTmu]) {
        return;
    }
    glState.texEnv[glState.currentTmu] = env;

    switch (env) {
    case GL_MODULATE:
    case GL_DECAL:
    case GL_ADD:
    case GL_REPLACE:
    case GL_ENV_8503:
    case GL_COMBINE_EXT:
        qglTexEnvf(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, (float)env);
        break;
    default:
        ri.Error(ERR_DROP_LEVEL, "GL_TexEnv: invalid env '%d' passed\n", env);
        break;
    }
}

static void set_wrap(float mode)
{
    qglTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, mode);
    qglTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, mode);
}

/* id Tech 3's state cache with Alice's additions: glState.forcedStateBits is
 * ORed into every request (and alone decides GL_FOG), the combine and 0x8503
 * texture environments, an alpha reference in bits 16-23 with a function in
 * bits 24-27, and a clamp bit that sets both units' wrap modes. */
void __cdecl GL_State(unsigned int stateBits)
{
    unsigned int diff = (glState.forcedStateBits | stateBits) ^ glState.glStateBits;

    if (!diff) {
        return;
    }

    if (diff & GLS_DEPTHFUNC_EQUAL) {
        qglDepthFunc((stateBits & GLS_DEPTHFUNC_EQUAL) ? GL_EQUAL : GL_LEQUAL);
    }

    if (diff & (GLS_SRCBLEND_BITS | GLS_DSTBLEND_BITS)) {
        if (stateBits & (GLS_SRCBLEND_BITS | GLS_DSTBLEND_BITS)) {
            unsigned int src, dst;

            switch (stateBits & GLS_SRCBLEND_BITS) {
            case 1: src = GL_ZERO; break;
            case 2: src = GL_ONE; break;
            case 3: src = GL_DST_COLOR; break;
            case 4: src = GL_ONE_MINUS_DST_COLOR; break;
            case 5: src = GL_SRC_ALPHA; break;
            case 6: src = GL_ONE_MINUS_SRC_ALPHA; break;
            case 7: src = GL_DST_ALPHA; break;
            case 8: src = GL_ONE_MINUS_DST_ALPHA; break;
            case 9: src = GL_SRC_ALPHA_SATURATE; break;
            default:
                src = GL_ONE;
                ri.Error(ERR_DROP_LEVEL, "GL_State: invalid src blend state bits\n");
                break;
            }

            switch (stateBits & GLS_DSTBLEND_BITS) {
            case 0x10: dst = GL_ZERO; break;
            case 0x20: dst = GL_ONE; break;
            case 0x30: dst = GL_SRC_COLOR; break;
            case 0x40: dst = GL_ONE_MINUS_SRC_COLOR; break;
            case 0x50: dst = GL_SRC_ALPHA; break;
            case 0x60: dst = GL_ONE_MINUS_SRC_ALPHA; break;
            case 0x70: dst = GL_DST_ALPHA; break;
            case 0x80: dst = GL_ONE_MINUS_DST_ALPHA; break;
            default:
                dst = GL_ONE;
                ri.Error(ERR_DROP_LEVEL, "GL_State: invalid dst blend state bits\n");
                break;
            }

            qglEnable(GL_BLEND);
            qglBlendFunc(src, dst);
        } else {
            qglDisable(GL_BLEND);
        }
    }

    if (diff & GLS_DEPTHMASK_TRUE) {
        qglDepthMask((stateBits & GLS_DEPTHMASK_TRUE) ? 1 : 0);
    }

    if (diff & GLS_POLYMODE_LINE) {
        qglPolygonMode(GL_FRONT_AND_BACK, (stateBits & GLS_POLYMODE_LINE) ? GL_LINE : GL_FILL);
    }

    if (diff & GLS_DEPTHTEST_DISABLE) {
        if (stateBits & GLS_DEPTHTEST_DISABLE) {
            qglDisable(GL_DEPTH_TEST);
        } else {
            qglEnable(GL_DEPTH_TEST);
        }
    }

    if (diff & (GLS_COMBINE | GLS_ENV_8503)) {
        int mode;

        if (stateBits & GLS_ENV_8503) {
            mode = GL_ENV_8503;
        } else if (stateBits & GLS_COMBINE) {
            /* texture interpolated with the vertex colour by its alpha */
            if (glState.combineState[0] != GLS_COMBINE) {
                qglTexEnvf(GL_TEXTURE_ENV, GL_COMBINE_RGB_EXT, (float)GL_INTERPOLATE_EXT);
                qglTexEnvf(GL_TEXTURE_ENV, GL_COMBINE_ALPHA_EXT, (float)GL_MODULATE);
                qglTexEnvf(GL_TEXTURE_ENV, GL_SOURCE0_RGB_EXT, (float)GL_PRIMARY_COLOR_EXT);
                qglTexEnvf(GL_TEXTURE_ENV, GL_OPERAND0_RGB_EXT, (float)GL_SRC_COLOR);
                qglTexEnvf(GL_TEXTURE_ENV, GL_SOURCE1_RGB_EXT, (float)GL_TEXTURE);
                qglTexEnvf(GL_TEXTURE_ENV, GL_OPERAND1_RGB_EXT, (float)GL_SRC_COLOR);
                qglTexEnvf(GL_TEXTURE_ENV, GL_SOURCE2_RGB_EXT, (float)GL_PRIMARY_COLOR_EXT);
                qglTexEnvf(GL_TEXTURE_ENV, GL_OPERAND2_RGB_EXT, (float)GL_SRC_ALPHA);
                glState.combineState[0] = GLS_COMBINE;
            }
            mode = GL_COMBINE_EXT;
        } else {
            mode = GL_MODULATE;
        }
        if (glState.texEnv[glState.currentTmu] != mode) {
            glState.texEnv[glState.currentTmu] = mode;
            qglTexEnvf(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, (float)mode);
        }
    }

    if (diff & (0xffu << GLS_ALPHAREF_SHIFT)) {
        unsigned int value = (stateBits >> GLS_ALPHAREF_SHIFT) & 0xff;
        unsigned int function;

        switch ((stateBits >> GLS_ALPHAMODE_SHIFT) & 0x0f) {
        case 0: qglDisable(GL_ALPHA_TEST); function = 0; break;
        case 1: function = GL_EQUAL; break;
        case 2: function = GL_NOTEQUAL; break;
        case 3: function = GL_GREATER; break;
        case 4: function = GL_LESS; break;
        case 5: function = GL_GEQUAL; break;
        case 6: function = GL_LEQUAL; break;
        default: function = 0; break;
        }
        if (function) {
            qglEnable(GL_ALPHA_TEST);
            qglAlphaFunc(function, (float)((double)value * 0.00390625));
        }
    }

    if (diff & GLS_ATEST_BITS) {
        switch (stateBits & GLS_ATEST_BITS) {
        case 0:
            qglDisable(GL_ALPHA_TEST);
            break;
        case GLS_ATEST_GT_0:
            qglEnable(GL_ALPHA_TEST);
            qglAlphaFunc(GL_GREATER, 0.0f);
            break;
        case GLS_ATEST_LT_80:
            qglEnable(GL_ALPHA_TEST);
            qglAlphaFunc(GL_LESS, 0.5f);
            break;
        case GLS_ATEST_GE_80:
            qglEnable(GL_ALPHA_TEST);
            qglAlphaFunc(GL_GEQUAL, 0.5f);
            break;
        default:
            break;
        }
    }

    if (diff & GLS_CLAMP) {
        float mode = (float)((stateBits & GLS_CLAMP) ? GL_CLAMP_TO_EDGE : GL_REPEAT);

        if (qglActiveTextureARB) {
            int unit = glState.currentTmu;
            if (unit != 0) {
                select_unit_directly(0);
            }
            set_wrap(mode);
            if (glState.currentTmu != 1) {
                select_unit_directly(1);
            }
            set_wrap(mode);
            GL_SelectTexture(unit);
        } else {
            set_wrap(mode);
        }
    }

    if (diff & GLS_FOG) {
        if (glState.forcedStateBits & GLS_FOG) {
            qglEnable(GL_FOG);
        } else {
            qglDisable(GL_FOG);
        }
    }

    glState.glStateBits = glState.forcedStateBits | stateBits;
}

/* ---- views ------------------------------------------------------------- */

/* A grey from the low byte of the time. */
static void RB_Hyperspace(void)
{
    float c = (float)((double)(backEnd.refdef.time & 0xff) / 255.0);

    qglClearColor(c, c, c, 1.0f);
    qglClear(GL_COLOR_BUFFER_BIT);
    backEnd.isHyperspace = 1;
}

static void SetViewportAndScissor(void)
{
    qglMatrixMode(GL_PROJECTION);
    qglLoadMatrixf(backEnd.view.projectionMatrix);
    qglMatrixMode(GL_MODELVIEW);
    qglViewport(backEnd.view.viewportX, backEnd.view.viewportY, backEnd.view.viewportWidth,
                backEnd.view.viewportHeight);
    qglScissor(backEnd.view.viewportX, backEnd.view.viewportY, backEnd.view.viewportWidth,
               backEnd.view.viewportHeight);
}

static const viewParms_t *full_view(void)
{
    return (const viewParms_t *)(const void *)&backEnd.view;
}

/* The depth buffer is cleared unless the refdef's last word is set. With a
 * world, the far plane's colour (scaled by tr.identityLight) is the clear
 * colour unless a sky or portal was drawn; otherwise r_fastsky clears to
 * Alice's purple-grey. */
void __cdecl RB_BeginDrawingView(void)
{
    unsigned int clearBits = 0;

    if (r_finish->integer == 1 && !glState.finishCalled) {
        qglFinish();
        glState.finishCalled = 1;
    }
    if (r_finish->integer == 0) {
        glState.finishCalled = 1;
    }

    backEnd.projection2D = 0;
    SetViewportAndScissor();
    GL_State(GLS_DEPTHMASK_TRUE);

    if (!backEnd.refdef.refdefTail1bc) {
        clearBits = GL_DEPTH_BUFFER_BIT;
    }
    /* not in the original: r_shadows 3 masks each projected shadow in the stencil */
    if (r_measureOverdraw->integer || r_shadows->integer == 2 || r_shadows->integer == 3) {
        clearBits |= GL_STENCIL_BUFFER_BIT;
        RB_ProjectionShadowMaskReset();
    }
    if (!(backEnd.refdef.rdflags & RDF_NOWORLDMODEL)) {
        if (full_view()->farplane_distance != 0 && !tr.skyRendered && !tr.portalRendered) {
            qglClearColor(tr.identityLight * backEnd.view.fogColor[0], tr.identityLight * backEnd.view.fogColor[1],
                          tr.identityLight * backEnd.view.fogColor[2], 0.0f);
            clearBits |= GL_COLOR_BUFFER_BIT;
        } else if (r_fastsky->integer) {
            clearBits |= GL_COLOR_BUFFER_BIT;
            qglClearColor(0.8f, 0.7f, 0.4f, 1.0f);
        }
    }
    qglClear(clearBits);

    if (backEnd.refdef.rdflags & RDF_HYPERSPACE) {
        RB_Hyperspace();
        return;
    }

    backEnd.isHyperspace = 0;
    glState.faceCulling = -1;
    backEnd.skyRenderedThisView = 0;

    if (backEnd.view.isPortal) {
        float plane[4];
        double plane2[4];
        const float *axis0 = backEnd.view.axis[0], *axis1 = backEnd.view.axis[1], *axis2 = backEnd.view.axis[2];
        const float *origin = backEnd.view.origin;

        plane[0] = backEnd.view.portalPlane.normal[0];
        plane[1] = backEnd.view.portalPlane.normal[1];
        plane[2] = backEnd.view.portalPlane.normal[2];
        plane[3] = backEnd.view.portalPlane.distance;

        plane2[0] = (double)axis0[0] * plane[0] + (double)axis0[1] * plane[1] + (double)axis0[2] * plane[2];
        plane2[1] = (double)axis1[0] * plane[0] + (double)axis1[1] * plane[1] + (double)axis1[2] * plane[2];
        plane2[2] = (double)axis2[0] * plane[0] + (double)axis2[1] * plane[1] + (double)axis2[2] * plane[2];
        plane2[3] = (double)plane[0] * origin[0] + (double)plane[1] * origin[1] + (double)plane[2] * origin[2]
                  - plane[3];

        qglLoadMatrixf(s_flipMatrix);
        qglClipPlane(GL_CLIP_PLANE0, plane2);
        qglEnable(GL_CLIP_PLANE0);
    } else {
        qglDisable(GL_CLIP_PLANE0);
    }
}

/* ---- surface lists --------------------------------------------------------- */


/* id Tech 3's loop with Alice's additions: sprite surfaces (SF_SPRITE) carry
 * their shader and fog and run with the world entity and their own time;
 * shaders with flags bit 0 start a new surface every time; sphere-lit
 * entities get R_Sphere_SetupEntity; shadows, flares and lens flares follow. */
void __cdecl RB_RenderDrawSurfList(drawSurf_t *drawSurfs, int numDrawSurfs)
{
    shader_t *shader = NULL, *oldShader = NULL;
    int fogNum = 0, oldFogNum = -1, entityNum = 0, oldEntityNum = -1, dlighted = 0, oldDlighted = 0;
    int depthRange = 0, oldDepthRange = 0, shadowFinished = 0, i;
    unsigned int oldSort = 0xffffffffu;
    float originalTime = backEnd.refdef.floatTime;
    drawSurf_t *drawSurf;

    RB_BeginDrawingView();
    backEnd.pc.c_surfaces += numDrawSurfs;
    backEnd.currentEntity = &tr.worldEntity;

    for (i = 0, drawSurf = drawSurfs; i < numDrawSurfs; i++, drawSurf++) {
        int *surface = ((int *)(drawSurf->surface));

        if (drawSurf->sort == oldSort && *surface != SF_SPRITE) {
            rb_surfaceTable[*surface](surface);
            continue;
        }
        oldSort = drawSurf->sort;

        if (*surface == SF_SPRITE) {
            const refSprite_t *sprite = (const refSprite_t *)surface;
            shader = ((shader_t *)(tr.sortedShaders[sprite->shaderNum]));
            entityNum = ENTITYNUM_WORLD;
            fogNum = sprite->fogNum;
            dlighted = 0;
        } else {
            R_DecomposeSort(drawSurf->sort, &entityNum, &shader, &fogNum, &dlighted);
        }

        if (shader != oldShader || fogNum != oldFogNum || dlighted != oldDlighted || (shader->flags & 1)
            || (entityNum != oldEntityNum && !shader->entityMergable)) {
            if (oldShader) {
                RB_EndSurface();
            }
            if (oldShader == tr.shadowShader && shader != tr.shadowShader && !shadowFinished) {
                RB_ShadowFinish();
                shadowFinished = 1;
            }
            RB_BeginSurface(shader, fogNum);
            oldShader = shader;
            oldFogNum = fogNum;
            oldDlighted = dlighted;
        }

        if (entityNum != oldEntityNum) {
            depthRange = 0;
            backEnd.sphereColorFunction = 0;

            if (entityNum != ENTITYNUM_WORLD) {
                trRefEntity_t *ent =
                    ((trRefEntity_t *)(backEnd.refdef.entities)) + entityNum;
                backEnd.currentEntity = ent;
                backEnd.refdef.floatTime = originalTime - ent->e.shaderTime;
                R_RotateForEntity(ent, &backEnd.view, (orientationr_t *)(void *)backEnd.orOrigin);
                if (ent->needDlights) {
                    R_TransformDlights(backEnd.refdef.num_dlights,
                                       ((dlight_t *)(backEnd.refdef.dlights)), backEnd.orOrigin);
                }
                if (ent->e.renderfx & RF_DEPTHHACK) {
                    depthRange = 1;
                }
            } else {
                backEnd.currentEntity = &tr.worldEntity;
                backEnd.refdef.floatTime = originalTime;
                memcpy(backEnd.orOrigin, backEnd.view.worldOrigin, sizeof(orientationr_t));
                R_TransformDlights(backEnd.refdef.num_dlights, ((dlight_t *)(backEnd.refdef.dlights)),
                                   backEnd.orOrigin);
            }

            qglLoadMatrixf(backEnd.modelViewMatrix);

            if (oldDepthRange != depthRange) {
                qglDepthRange(0, depthRange ? 0.3 : 1.0);
                oldDepthRange = depthRange;
            }
            oldEntityNum = entityNum;
        }

        if (((trRefEntity_t *)(backEnd.currentEntity))->e.sphereTikiAddress
            && shader->needsSphereLighting) {
            R_Sphere_SetupEntity();
        }
        if (*surface == SF_SPRITE) {
            backEnd.refdef.floatTime = originalTime - ((const refSprite_t *)surface)->shaderTime;
        }
        rb_surfaceTable[*surface](surface);
    }

    if (oldShader) {
        RB_EndSurface();
    }

    backEnd.refdef.floatTime = originalTime;
    qglLoadMatrixf(backEnd.view.worldModelMatrix);
    if (depthRange) {
        qglDepthRange(0, 1);
    }

    if (!shadowFinished) {
        RB_ShadowFinish();
    }
    RB_RenderFlares();
    if (!r_lensflares || r_lensflares->integer) {
        R_DrawLensFlares();
    }
}

/* All with the world entity. A shader starts a new surface when it changes
 * or has flags bit 0, unless it is entity-mergable. */
void __cdecl RB_RenderSpriteSurfList(drawSurf_t *drawSurfs, int numSpriteSurfs)
{
    shader_t *oldShader = NULL;
    float originalTime = backEnd.refdef.floatTime;
    int i;

    backEnd.pc.c_surfaces += numSpriteSurfs;
    backEnd.currentEntity = &tr.worldEntity;
    memcpy(backEnd.orOrigin, backEnd.view.worldOrigin, sizeof(orientationr_t));

    for (i = 0; i < numSpriteSurfs; i++) {
        refSprite_t *sprite = ((refSprite_t *)(drawSurfs[i].surface));
        shader_t *shader = ((shader_t *)(tr.sortedShaders[sprite->shaderNum]));
        int fogNum = sprite->fogNum;

        if ((shader != oldShader || (shader->flags & 1)) && !shader->entityMergable) {
            if (oldShader) {
                RB_EndSurface();
            }
            RB_BeginSurface(shader, fogNum);
            oldShader = shader;
        }

        backEnd.refdef.floatTime = originalTime;
        qglLoadMatrixf(backEnd.modelViewMatrix);
        backEnd.refdef.floatTime = originalTime - sprite->shaderTime;
        rb_surfaceTable[sprite->surftype](sprite);
    }

    if (oldShader) {
        RB_EndSurface();
    }

    backEnd.refdef.floatTime = originalTime;
    qglLoadMatrixf(backEnd.view.worldModelMatrix);
}

/* ---- render commands ---------------------------------------------------- */

/* drawSurfsCommand_t: commandId, refdef, viewParms, drawSurfs, numDrawSurfs */
typedef struct {
    int32_t commandId;
    trRefdef_t refdef;     /* 0x004 */
    viewParms_t viewParms;      /* 0x1e8 */
    drawSurf_t *drawSurfs;   /* 0x468 */
    int32_t numDrawSurfs;        /* 0x46c */
} drawSurfsCommand_t;
typedef char draw_surfs_command_size[(sizeof(drawSurfsCommand_t) == 0x470) ? 1 : -1];

static void copy_view(const drawSurfsCommand_t *cmd)
{
    if (tess.numIndices) {
        RB_EndSurface();
    }
    memcpy(&backEnd.refdef, &cmd->refdef, sizeof(cmd->refdef));
    memcpy(&backEnd.view, &cmd->viewParms, sizeof(cmd->viewParms));
}

const void *__cdecl RB_DrawSurfs(const void *data)
{
    const drawSurfsCommand_t *cmd = (const drawSurfsCommand_t *)data;
    copy_view(cmd);
    RB_RenderDrawSurfList(((drawSurf_t *)(cmd->drawSurfs)), cmd->numDrawSurfs);
    return cmd + 1;
}

const void *__cdecl RB_SpriteSurfs(const void *data)
{
    const drawSurfsCommand_t *cmd = (const drawSurfsCommand_t *)data;
    copy_view(cmd);
    RB_RenderSpriteSurfList(((drawSurf_t *)(cmd->drawSurfs)), cmd->numDrawSurfs);
    return cmd + 1;
}

/* r_clear clears to (1, 0, 0.5) */
const void *__cdecl RB_DrawBuffer(const void *data)
{
    const int32_t *cmd = (const int32_t *)data;

    qglDrawBuffer((unsigned int)cmd[1]);
    if (r_clear->integer) {
        qglClearColor(1, 0, 0.5f, 1);
        qglClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    }
    return cmd + 2;
}

void __cdecl RB_SetGL2D(void)
{
    Set2DWindow(0, 0, glConfig.vidWidth, glConfig.vidHeight, 0.0f, (float)glConfig.vidWidth,
                (float)glConfig.vidHeight, 0.0f, 0.0f, 1.0f);
}

/* Every image in a 20 x 15 grid; with r_showImages 2 scaled by its upload
 * size / 512. */
void __cdecl RB_ShowImages(int quiet)
{
    int i, start, end;

    Set2DWindow(0, 0, glConfig.vidWidth, glConfig.vidHeight, 0.0f, (float)glConfig.vidWidth,
                (float)glConfig.vidHeight, 0.0f, 0.0f, 1.0f);
    qglClear(GL_COLOR_BUFFER_BIT);
    qglFinish();

    start = ri.Milliseconds();

    for (i = 0; i < tr.numImages; i++) {
        image_t *image = (image_t *)(void *)tr.images[i];
        float w = (float)(glConfig.vidWidth / 20);
        float h = (float)(glConfig.vidHeight / 15);
        float x = (float)((double)(i % 20) * w);
        float y = (float)((double)(i / 20) * h);
        float right, bottom;

        if (r_showImages->integer == 2) {
            w = (float)((double)image->uploadWidth * 0.001953125 * w);
            h = (float)((double)image->uploadHeight * 0.001953125 * h);
        }
        right = x + w;
        bottom = y + h;

        GL_Bind(image);
        qglBegin(GL_QUADS);
        qglTexCoord2f(0, 0);
        qglVertex2f(x, y);
        qglTexCoord2f(1, 0);
        qglVertex2f(right, y);
        qglTexCoord2f(1, 1);
        qglVertex2f(right, bottom);
        qglTexCoord2f(0, 1);
        qglVertex2f(x, bottom);
        qglEnd();
    }

    qglFinish();
    end = ri.Milliseconds();
    if (!quiet) {
        ri.Printf(PRINT_DEVELOPER_LEVEL, "%i msec to draw all images\n", end - start);
    } else {
        /* the precache at the end of registration: the images are uploaded
         * now; clear the grid, which otherwise shows for the frames until the
         * game draws a whole screen (FAKK2 draws nothing while loading) */
        qglClear(GL_COLOR_BUFFER_BIT);
    }
}

/* r_measureOverdraw adds the stencil buffer's sum to the (float) overdraw
 * counter. Unlike id Tech 3, finishCalled is not cleared here. */
const void *__cdecl RB_SwapBuffers(const void *data)
{
    const int32_t *cmd = (const int32_t *)data;

    if (tess.numIndices) {
        RB_EndSurface();
    }
    if (r_showImages->integer) {
        RB_ShowImages(0);
    }

    if (r_measureOverdraw->integer) {
        int i, sum = 0;
        int pixels = glConfig.vidWidth * glConfig.vidHeight;
        unsigned char *stencilReadback = (unsigned char *)ri.Hunk_AllocateTempMemory(pixels);

        qglReadPixels(0, 0, glConfig.vidWidth, glConfig.vidHeight, GL_STENCIL_INDEX, GL_UNSIGNED_BYTE,
                      stencilReadback);
        for (i = 0; i < glConfig.vidWidth * glConfig.vidHeight; i++) {
            sum += stencilReadback[i];
        }
        backEnd.pc.c_overDraw = (float)((double)sum + backEnd.pc.c_overDraw);
        ri.Hunk_FreeTempMemory(stencilReadback);
    }

    if (!glState.finishCalled) {
        qglFinish();
    }

    GLimp_LogComment("***************** RB_SwapBuffers *****************\n\n\n");
    GLimp_EndFrame();
    backEnd.projection2D = 0;
    return cmd + 1;
}

/* An unknown command is reported and read again, without end, as in the
 * original. */
void __cdecl RB_ExecuteRenderCommands(const void *data)
{
    int t1 = ri.Milliseconds(), t2;

    if (!r_smp->integer || data == backEndData[0]->commandBytes) {
        backEnd.smpFrame = 0;
    } else {
        backEnd.smpFrame = 1;
    }

    for (;;) {
        switch (*(const int32_t *)data) {
        case RC_DRAW_SURFS:
            data = RB_DrawSurfs(data);
            break;
        case RC_SPRITE_SURFS:
            data = RB_SpriteSurfs(data);
            break;
        case RC_DRAW_BUFFER:
            data = RB_DrawBuffer(data);
            break;
        case RC_SWAP_BUFFERS:
            data = RB_SwapBuffers(data);
            break;
        case RC_END_OF_LIST:
            t2 = ri.Milliseconds();
            backEnd.backEndMsec += t2 - t1;
            return;
        default:
            ri.Printf(PRINT_DEVELOPER_LEVEL, "Unknown render command %i\n", *(const int32_t *)data);
            break;
        }
    }
}

void __cdecl RB_RenderThread(void)
{
    const void *data;

    while ((data = GLimp_RendererSleep()) != NULL) {
        renderThreadActive = 1;
        RB_ExecuteRenderCommands(data);
        renderThreadActive = 0;
    }
}
