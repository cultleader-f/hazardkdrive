/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

/* tr_cmds: render command buffer, frame begin/end and performance counters.
 * The structure follows id Tech 3 / OpenMoHAA tr_cmds.c; the Alice
 * differences are noted where they occur. */
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include "tr_local.h"


volatile int renderThreadActive;
int c_blockedOnRender, c_blockedOnMain;
volatile void *renderCommandList;



/* renderCommand_t values: id Tech 3's, with Alice's sprite list as 2. */
/* drawSurfsCommand_t (0x470): the refdef and view are copied whole. */
typedef struct {
    int32_t commandId;                  /* 0x000 */
    trRefdef_t refdef;            /* 0x004 */
    viewParms_t viewParms;             /* 0x1e8 */
    drawSurf_t *drawSurfs;              /* 0x468 */
    int32_t numDrawSurfs;               /* 0x46c */
} drawSurfsCommand_t;

typedef struct {
    int32_t commandId;
    int32_t buffer;
} drawBufferCommand_t;

typedef char draw_surfs_command_size[(sizeof(drawSurfsCommand_t) == 0x470 && offsetof(drawSurfsCommand_t, drawSurfs) == 0x468) ? 1 : -1];

/* Alice: R_SavePerformanceCounters keeps a copy of the backend counters,
 * which R_PerformanceCounters reports next to the live ones. */
static backEndCounters_t pc_save;

void __cdecl R_SavePerformanceCounters(void)
{
    pc_save = backEnd.pc;
}

/* Alice: r_fps hands the triangle, vertex and texture totals to the client.
 * The r_speeds 1 overdraw ratio divides by the integer pixel count in double
 * precision, as the original's fidiv does. */
void __cdecl R_PerformanceCounters(void)
{
    if (r_fps->integer)
        ri.CL_RefSetPerformanceCounters(backEnd.pc.c_totalIndexes / 3, backEnd.pc.c_vertexes, R_SumOfUsedImages(),
                                        pc_save.c_totalIndexes / 3, pc_save.c_vertexes, backEnd.pc.c_characterlights);

    if (!r_speeds->integer) {
        memset(&tr.pc, 0, sizeof(tr.pc));
        memset(&backEnd.pc, 0, sizeof(backEnd.pc));
        return;
    }

    if (r_speeds->integer == 1) {
        double overdraw = (double)backEnd.pc.c_overDraw / (double)(glConfig.vidWidth * glConfig.vidHeight);
        ri.Printf(PRINT_ALL, "%i/%i shaders/surfs %i leafs %i verts %i/%i tris %.2f mtex %.2f dc\n",
                  backEnd.pc.c_shaders, backEnd.pc.c_surfaces, tr.pc.c_leafs, backEnd.pc.c_vertexes,
                  backEnd.pc.c_indexes / 3, backEnd.pc.c_totalIndexes / 3,
                  (double)R_SumOfUsedImages() / 1000000.0, overdraw);
    } else if (r_speeds->integer == 2) {
        ri.Printf(PRINT_ALL, "\x07" "(patch) %i sin %i sclip  %i sout %i bin %i bclip %i bout\n",
                  tr.pc.c_sphere_cull_patch_in, tr.pc.c_sphere_cull_patch_clip, tr.pc.c_sphere_cull_patch_out,
                  tr.pc.c_box_cull_patch_in, tr.pc.c_box_cull_patch_clip, tr.pc.c_box_cull_patch_out);
        ri.Printf(PRINT_ALL, "\x07" "(md3) %i sin %i sclip  %i sout %i bin %i bclip %i bout\n",
                  tr.pc.c_sphere_cull_md3_in, tr.pc.c_sphere_cull_md3_clip, tr.pc.c_sphere_cull_md3_out,
                  tr.pc.c_box_cull_md3_in, tr.pc.c_box_cull_md3_clip, tr.pc.c_box_cull_md3_out);
    } else if (r_speeds->integer == 3) {
        ri.Printf(PRINT_ALL, "\x07" "viewcluster: %i\n", tr.viewCluster);
    } else if (r_speeds->integer == 4) {
        if (backEnd.pc.c_dlightVertexes) {
            ri.Printf(PRINT_ALL, "\x07" "dlight srf:%i  culled:%i  verts:%i  tris:%i\n",
                      tr.pc.c_dlightSurfaces, tr.pc.c_dlightSurfacesCulled,
                      backEnd.pc.c_dlightVertexes, backEnd.pc.c_dlightIndexes / 3);
            ri.Printf(PRINT_ALL, "\x07" "realdlights maps:%i  texels:%i\n",
                      tr.pc.c_dlightMaps, tr.pc.c_dlightTexels);
        }
    } else if (r_speeds->integer == 5) {
        ri.Printf(PRINT_ALL, "\x07" "zFar: %.0f\n", (double)tr.view.known.zFar);
    } else if (r_speeds->integer == 6) {
        ri.Printf(PRINT_ALL, "\x07" "flare adds:%i tests:%i renders:%i\n",
                  backEnd.pc.c_flareAdds, backEnd.pc.c_flareTests, backEnd.pc.c_flareRenders);
    }

    memset(&tr.pc, 0, sizeof(tr.pc));
    memset(&backEnd.pc, 0, sizeof(backEnd.pc));
}

void __cdecl R_InitCommandBuffers(void)
{
    glConfig.smpActive = 0;
    if (r_smp->integer) {
        ri.Printf(PRINT_ALL, "Trying SMP acceleration...\n");
        if (GLimp_SpawnRenderThread(RB_RenderThread)) {
            ri.Printf(PRINT_ALL, "...succeeded.\n");
            glConfig.smpActive = 1;
        } else {
            ri.Printf(PRINT_ALL, "...failed.\n");
        }
    }
}

void __cdecl R_ShutdownCommandBuffers(void)
{
    if (glConfig.smpActive) {
        GLimp_WakeRenderer(NULL);
        glConfig.smpActive = 0;
    }
}

void __cdecl R_IssueRenderCommands(int runPerformanceCounters)
{
    backEndData_t *data = backEndData[tr.smpFrame];
    unsigned char *cmds;
    if (!data)
        return;
    cmds = data->commandBytes;

    /* add an end-of-list command */
    *(int32_t *)(void *)(cmds + data->commandsUsed) = RC_END_OF_LIST;
    data->commandsUsed = 0;    /* clear it out, in case this is a sync and not a buffer flip */

    if (glConfig.smpActive) {
        if (renderThreadActive) {
            c_blockedOnRender++;
            if (r_showSmp->integer)
                ri.Printf(PRINT_ALL, "R");
        } else {
            c_blockedOnMain++;
            if (r_showSmp->integer)
                ri.Printf(PRINT_ALL, ".");
        }
        GLimp_FrontEndSleep();
    }

    if (runPerformanceCounters)
        R_PerformanceCounters();

    if (!r_skipBackEnd->integer) {
        if (!glConfig.smpActive)
            RB_ExecuteRenderCommands(cmds);
        else
            GLimp_WakeRenderer(cmds);
    }
}

/* Alice: the caller holds the GL context through GLimp_Resume here and
 * releases it with GLimp_Suspend after its GL work. */
void __cdecl R_SyncRenderThread(void)
{
    GLimp_Resume();
    if (!tr.registered)
        return;
    R_IssueRenderCommands(0);
    if (!glConfig.smpActive)
        return;
    GLimp_FrontEndSleep();
}

void *__cdecl R_GetCommandBuffer(int bytes)
{
    backEndData_t *data = backEndData[tr.smpFrame];
    if (!data)
        return NULL;

    /* always leave room for the end of list command */
    if (data->commandsUsed + bytes + 4 > MAX_RENDER_COMMANDS) {
        if (bytes > MAX_RENDER_COMMANDS - 4)
            ri.Error(ERR_FATAL, "R_GetCommandBuffer: bad size %i", bytes);
        /* if we run out of room, just start dropping commands */
        return NULL;
    }
    data->commandsUsed += bytes;
    return data->commandBytes + data->commandsUsed - bytes;
}

static void add_surfs_command(int commandId, void *drawSurfs, int numDrawSurfs)
{
    drawSurfsCommand_t *cmd = R_GetCommandBuffer(sizeof(*cmd));
    if (!cmd)
        return;
    cmd->drawSurfs = drawSurfs;
    cmd->commandId = commandId;
    cmd->numDrawSurfs = numDrawSurfs;
    cmd->refdef = tr.refdef;
    cmd->viewParms = tr.view;
}

void __cdecl R_AddDrawSurfCmd(void *drawSurfs, int numDrawSurfs)
{
    add_surfs_command(RC_DRAW_SURFS, drawSurfs, numDrawSurfs);
}

void __cdecl R_AddSpriteSurfCmd(void *drawSurfs, int numDrawSurfs)
{
    add_surfs_command(RC_SPRITE_SURFS, drawSurfs, numDrawSurfs);
}

/* Alice: every block that touches GL state ends with GLimp_Suspend, the
 * pair of the GLimp_Resume in R_SyncRenderThread. */
void __cdecl RE_BeginFrame(int stereoFrame)
{
    drawBufferCommand_t *cmd;

    if (!tr.registered)
        return;
    glState.finishCalled = 0;
    tr.frameCount++;
    tr.frameSceneNum = 0;
    R_ResetTikiSurfArena(tr.smpFrame);

    /* overdraw measurement */
    if (r_measureOverdraw->integer) {
        if (glConfig.stencilBits < 4) {
            ri.Printf(PRINT_ALL, "Warning: not enough stencil bits to measure overdraw: %d\n", glConfig.stencilBits);
            ri.Cvar_Set("r_measureOverdraw", "0");
            r_measureOverdraw->modified = 0;
        } else if (r_shadows->integer == 2) {
            ri.Printf(PRINT_ALL, "Warning: stencil shadows and overdraw measurement are mutually exclusive\n");
            ri.Cvar_Set("r_measureOverdraw", "0");
            r_measureOverdraw->modified = 0;
        } else {
            R_SyncRenderThread();
            qglEnable(GL_STENCIL_TEST);
            qglStencilMask(~0u);
            qglClearStencil(0);
            qglStencilFunc(GL_ALWAYS, 0, ~0u);
            qglStencilOp(GL_KEEP, GL_INCR, GL_INCR);
            GLimp_Suspend();
        }
        r_measureOverdraw->modified = 0;
    } else {
        /* this is only reached if it was on and is now off */
        if (r_measureOverdraw->modified) {
            R_SyncRenderThread();
            qglDisable(GL_STENCIL_TEST);
            GLimp_Suspend();
        }
        r_measureOverdraw->modified = 0;
    }

    /* texturemode / anisotropy stuff */
    if (r_textureMode->modified || (r_ext_max_anisotropy && r_ext_max_anisotropy->modified)) {
        R_SyncRenderThread();
        GL_TextureMode(r_textureMode->string);
        r_textureMode->modified = 0;
        if (r_ext_max_anisotropy) r_ext_max_anisotropy->modified = 0;
        GLimp_Suspend();
    }

    /* gamma stuff */
    if (r_gamma->modified) {
        r_gamma->modified = 0;
        R_SyncRenderThread();
        R_SetColorMappings();
        GLimp_Suspend();
    }

    /* check for errors */
    if (!r_ignoreGLErrors->integer) {
        unsigned int err;
        R_SyncRenderThread();
        if ((err = qglGetError()) != GL_NO_ERROR)
            ri.Error(ERR_FATAL, "RE_BeginFrame() - glGetError() failed (0x%x)!\n", err);
        GLimp_Suspend();
    }

    /* draw buffer stuff */
    cmd = R_GetCommandBuffer(sizeof(*cmd));
    if (!cmd)
        return;
    cmd->commandId = RC_DRAW_BUFFER;

    if (glConfig.stereoEnabled) {
        if (stereoFrame == STEREO_LEFT)
            cmd->buffer = GL_BACK_LEFT;
        else if (stereoFrame == STEREO_RIGHT)
            cmd->buffer = GL_BACK_RIGHT;
        else
            ri.Error(ERR_FATAL, "RE_BeginFrame: Stereo is enabled, but stereoFrame was %i", stereoFrame);
    } else {
        if (stereoFrame != STEREO_CENTER)
            ri.Error(ERR_FATAL, "RE_BeginFrame: Stereo is disabled, but stereoFrame was %i", stereoFrame);
        cmd->buffer = Q_stricmp(r_drawBuffer->string, "GL_FRONT") ? GL_BACK : GL_FRONT;
    }
}

/* Alice: RE_EndFrame switches the SMP frame itself after issuing the
 * commands, and reports the backend time from backEnd.backEndMsec. */
void __cdecl RE_EndFrame(int *frontEndMsec, int *backEndMsec)
{
    int32_t *cmd;

    if (!tr.registered)
        return;
    cmd = R_GetCommandBuffer(sizeof(*cmd));
    if (!cmd)
        return;
    *cmd = RC_SWAP_BUFFERS;

    R_IssueRenderCommands(1);
    R_ToggleSmpFrame();

    if (frontEndMsec)
        *frontEndMsec = tr.frontEndMsec;
    tr.frontEndMsec = 0;
    if (backEndMsec)
        *backEndMsec = backEnd.backEndMsec;
    backEnd.backEndMsec = 0;
}
