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
#include <math.h>
#include "tr_local.h"

#define MAX_GRID_SIZE 65
#define MAX_PATCH_SIZE 32

static void LerpDrawVert(const drawVert_t *a, const drawVert_t *b, drawVert_t *out)
{
    int i;
    for (i = 0; i < 3; i++)
        out->xyz[i] = 0.5f * (a->xyz[i] + b->xyz[i]);
    for (i = 0; i < 2; i++)
        out->st[i] = 0.5f * (a->st[i] + b->st[i]);
    for (i = 0; i < 2; i++)
        out->lightmap[i] = 0.5f * (a->lightmap[i] + b->lightmap[i]);
    /* As in the original (and OpenMoHAA), normals are not interpolated:
       MakeMeshNormals recomputes every vertex normal from the final grid. */
    for (i = 0; i < 4; i++)
        out->color[i] = (uint8_t)(((unsigned)a->color[i] + (unsigned)b->color[i]) >> 1);
}

static void Transpose(int width, int height, drawVert_t ctrl[MAX_GRID_SIZE][MAX_GRID_SIZE])
{
    int i, j;
    drawVert_t temp;
    if (width > height)
    {
        for (i = 0; i < height; i++)
            for (j = i + 1; j < width; j++)
            {
                if (j < height)
                {
                    temp = ctrl[j][i];
                    ctrl[j][i] = ctrl[i][j];
                    ctrl[i][j] = temp;
                }
                else
                    ctrl[j][i] = ctrl[i][j];
            }
    }
    else
    {
        for (i = 0; i < width; i++)
            for (j = i + 1; j < height; j++)
            {
                if (j < width)
                {
                    temp = ctrl[i][j];
                    ctrl[i][j] = ctrl[j][i];
                    ctrl[j][i] = temp;
                }
                else
                    ctrl[i][j] = ctrl[j][i];
            }
    }
}

static void Subtract3(const float *a, const float *b, float *o)
{
    o[0] = a[0] - b[0];
    o[1] = a[1] - b[1];
    o[2] = a[2] - b[2];
}
static void Add3(const float *a, const float *b, float *o)
{
    o[0] = a[0] + b[0];
    o[1] = a[1] + b[1];
    o[2] = a[2] + b[2];
}
static float Dot3(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static void Scale3(const float *a, float s, float *o)
{
    o[0] = a[0] * s;
    o[1] = a[1] * s;
    o[2] = a[2] * s;
}

static void MakeMeshNormals(int width, int height, drawVert_t ctrl[MAX_GRID_SIZE][MAX_GRID_SIZE])
{
    static const int neighbors[8][2] = {{0, 1}, {1, 1}, {1, 0}, {1, -1}, {0, -1}, {-1, -1}, {-1, 0}, {-1, 1}};
    int i, j, k, dist, x, y, count;
    int wrapWidth = 0, wrapHeight = 0;
    float normal[3], sum[3], base[3], delta[3], around[8][3], temp[3];
    uint8_t good[8];
    for (i = 0; i < height; i++)
    {
        Subtract3(ctrl[i][0].xyz, ctrl[i][width - 1].xyz, delta);
        if (VectorLength(delta) > 1.0f)
            break;
    }
    if (i == height)
        wrapWidth = 1;
    for (i = 0; i < width; i++)
    {
        Subtract3(ctrl[0][i].xyz, ctrl[height - 1][i].xyz, delta);
        if (VectorLength(delta) > 1.0f)
            break;
    }
    if (i == width)
        wrapHeight = 1;

    for (i = 0; i < width; i++)
        for (j = 0; j < height; j++)
        {
            count = 0;
            memcpy(base, ctrl[j][i].xyz, 12);
            for (k = 0; k < 8; k++)
            {
                memset(around[k], 0, 12);
                good[k] = 0;
                for (dist = 1; dist <= 3; dist++)
                {
                    x = i + neighbors[k][0] * dist;
                    y = j + neighbors[k][1] * dist;
                    if (wrapWidth)
                    {
                        if (x < 0)
                            x = width - 1 + x;
                        else if (x >= width)
                            x = 1 + x - width;
                    }
                    if (wrapHeight)
                    {
                        if (y < 0)
                            y = height - 1 + y;
                        else if (y >= height)
                            y = 1 + y - height;
                    }
                    if (x < 0 || x >= width || y < 0 || y >= height)
                        break;
                    Subtract3(ctrl[y][x].xyz, base, temp);
                    if (VectorNormalize2(temp, temp) == 0.0f)
                        continue;
                    good[k] = 1;
                    memcpy(around[k], temp, 12);
                    break;
                }
            }
            memset(sum, 0, 12);
            for (k = 0; k < 8; k++)
            {
                if (!good[k] || !good[(k + 1) & 7])
                    continue;
                CrossProduct(around[(k + 1) & 7], around[k], normal);
                if (VectorNormalize2(normal, normal) == 0.0f)
                    continue;
                Add3(normal, sum, sum);
                count++;
            }
            if (count == 0)
                count = 1;
            VectorNormalize2(sum, ctrl[j][i].normal);
        }
}

static void InvertCtrl(int width, int height, drawVert_t ctrl[MAX_GRID_SIZE][MAX_GRID_SIZE])
{
    int i, j;
    drawVert_t temp;
    for (i = 0; i < height; i++)
        for (j = 0; j < width / 2; j++)
        {
            temp = ctrl[i][j];
            ctrl[i][j] = ctrl[i][width - 1 - j];
            ctrl[i][width - 1 - j] = temp;
        }
}

static void InvertErrorTable(float errorTable[2][MAX_GRID_SIZE], int width, int height)
{
    int i;
    float copy[2][MAX_GRID_SIZE];
    memcpy(copy, errorTable, sizeof(copy));
    for (i = 0; i < width; i++)
        errorTable[1][i] = copy[0][i];
    for (i = 0; i < height; i++)
        errorTable[0][i] = copy[1][height - 1 - i];
}

static void PutPointsOnCurve(drawVert_t ctrl[MAX_GRID_SIZE][MAX_GRID_SIZE], int width, int height)
{
    int i, j;
    drawVert_t prev, next;
    for (i = 0; i < width; i++)
        for (j = 1; j < height; j += 2)
        {
            LerpDrawVert(&ctrl[j][i], &ctrl[j + 1][i], &prev);
            LerpDrawVert(&ctrl[j][i], &ctrl[j - 1][i], &next);
            LerpDrawVert(&prev, &next, &ctrl[j][i]);
        }
    for (j = 0; j < height; j++)
        for (i = 1; i < width; i += 2)
        {
            LerpDrawVert(&ctrl[j][i], &ctrl[j][i + 1], &prev);
            LerpDrawVert(&ctrl[j][i], &ctrl[j][i - 1], &next);
            LerpDrawVert(&prev, &next, &ctrl[j][i]);
        }
}

static srfGridMesh_t *CreateSurfaceGridMesh(int width, int height, drawVert_t ctrl[MAX_GRID_SIZE][MAX_GRID_SIZE], float errorTable[2][MAX_GRID_SIZE])
{
    int i, j, size;
    drawVert_t *vert;
    float tmp[3];
    srfGridMesh_t *grid;
    size = (int)(offsetof(srfGridMesh_t, verts) + (size_t)(width * height) * sizeof(drawVert_t));
    /* As in the original, no memset: Hunk_Alloc returns zeroed memory in the
       related Quake 3 and OpenMoHAA engines. */
    grid = (srfGridMesh_t *)ri.Hunk_Alloc(size);
    grid->widthLodError = (float *)ri.Hunk_Alloc(width * 4);
    memcpy(grid->widthLodError, errorTable[0], (size_t)width * 4);
    grid->heightLodError = (float *)ri.Hunk_Alloc(height * 4);
    memcpy(grid->heightLodError, errorTable[1], (size_t)height * 4);
    grid->width = width;
    grid->height = height;
    grid->surfaceType = SF_GRID;
    ClearBounds(&grid->meshBounds[0][0], &grid->meshBounds[1][0]);
    for (i = 0; i < width; i++)
        for (j = 0; j < height; j++)
        {
            vert = &grid->verts[j * width + i];
            *vert = ctrl[j][i];
            AddPointToBounds(vert->xyz, &grid->meshBounds[0][0], &grid->meshBounds[1][0]);
        }
    Add3(grid->meshBounds[0], grid->meshBounds[1], grid->localOrigin);
    Scale3(grid->localOrigin, 0.5f, grid->localOrigin);
    Subtract3(grid->meshBounds[0], grid->localOrigin, tmp);
    grid->meshRadius = VectorLength(tmp);
    memcpy(grid->lodOrigin, grid->localOrigin, 12);
    grid->lodRadius = grid->meshRadius;
    return grid;
}

srfGridMesh_t *__cdecl R_SubdividePatchToGrid(int width, int height, float subdivide, const drawVert_t *points)
{
    int i, j, k, l, dir, t;
    drawVert_t prev, next, mid;
    float len, maxLen, errorTable[2][MAX_GRID_SIZE];
    drawVert_t ctrl[MAX_GRID_SIZE][MAX_GRID_SIZE];
    for (i = 0; i < width; i++)
        for (j = 0; j < height; j++)
            ctrl[j][i] = points[j * width + i];
    for (dir = 0; dir < 2; dir++)
    {
        for (j = 0; j < MAX_GRID_SIZE; j++)
            errorTable[dir][j] = 0.0f;
        for (j = 0; j + 2 < width; j += 2)
        {
            maxLen = 0.0f;
            for (i = 0; i < height; i++)
            {
                float midxyz[3], midxyz2[3], direction[3], projected[3], d;
                /* The deviation decides the subdivision count, so reproduce
                   the original x87 arithmetic: the midpoint and the
                   projection length are unrounded until stored, and each
                   row's deviation is measured with VectorLength. */
                for (l = 0; l < 3; l++)
                    midxyz[l] = (float)((((double)ctrl[i][j + 1].xyz[l] * 2.0 + ctrl[i][j].xyz[l]) + ctrl[i][j + 2].xyz[l]) * 0.25);
                Subtract3(midxyz, ctrl[i][j].xyz, midxyz);
                Subtract3(ctrl[i][j + 2].xyz, ctrl[i][j].xyz, direction);
                VectorNormalize(direction);
                d = (float)(((double)direction[1] * midxyz[1] + (double)direction[0] * midxyz[0]) + (double)direction[2] * midxyz[2]);
                Scale3(direction, d, projected);
                Subtract3(midxyz, projected, midxyz2);
                len = VectorLength(midxyz2);
                if (len > maxLen)
                    maxLen = len;
            }
            if (maxLen < 0.1f)
            {
                errorTable[dir][j + 1] = 999.0f;
                continue;
            }
            if (width + 2 > MAX_GRID_SIZE)
            {
                errorTable[dir][j + 1] = 1.0f / maxLen;
                continue;
            }
            if (maxLen <= subdivide)
            {
                errorTable[dir][j + 1] = 1.0f / maxLen;
                continue;
            }
            errorTable[dir][j + 2] = 1.0f / maxLen;
            width += 2;
            for (i = 0; i < height; i++)
            {
                LerpDrawVert(&ctrl[i][j], &ctrl[i][j + 1], &prev);
                LerpDrawVert(&ctrl[i][j + 1], &ctrl[i][j + 2], &next);
                LerpDrawVert(&prev, &next, &mid);
                for (k = width - 1; k > j + 3; k--)
                    ctrl[i][k] = ctrl[i][k - 2];
                ctrl[i][j + 1] = prev;
                ctrl[i][j + 2] = mid;
                ctrl[i][j + 3] = next;
            }
            j -= 2;
        }
        Transpose(width, height, ctrl);
        t = width;
        width = height;
        height = t;
    }
    PutPointsOnCurve(ctrl, width, height);
    for (i = 1; i < width - 1; i++)
        if (errorTable[0][i] == 999.0f)
        {
            for (j = i + 1; j < width; j++)
            {
                for (k = 0; k < height; k++)
                    ctrl[k][j - 1] = ctrl[k][j];
                errorTable[0][j - 1] = errorTable[0][j];
            }
            width--;
        }
    for (i = 1; i < height - 1; i++)
        if (errorTable[1][i] == 999.0f)
        {
            for (j = i + 1; j < height; j++)
            {
                for (k = 0; k < width; k++)
                    ctrl[j - 1][k] = ctrl[j][k];
                errorTable[1][j - 1] = errorTable[1][j];
            }
            height--;
        }
    if (height > width)
    {
        Transpose(width, height, ctrl);
        InvertErrorTable(errorTable, width, height);
        t = width;
        width = height;
        height = t;
        InvertCtrl(width, height, ctrl);
    }
    MakeMeshNormals(width, height, ctrl);
    return CreateSurfaceGridMesh(width, height, ctrl, errorTable);
}
