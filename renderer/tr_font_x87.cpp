/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "tr_public.h"
#include "tr_local.h"

enum
{
    MAX_FONTS = 255
};

extern "C" {

fontheader_t s_loadedFonts[MAX_FONTS];
int s_numLoadedFonts;

void __cdecl R_DrawString(fontheader_t *font, const unsigned char *text,
                                 float x, float y, float angle, float xspacing,
                                 float yspacing, float widthScale, float heightScale, int maxlen)
{
    float startX = x, startY = y, lineY = y, charHeight;
    int i;
    if (!font) return;
    R_SyncRenderThread();
    if (font->trhandle != r_sequencenumber) font->shader = 0;
    if (!font->shader) R_LoadFontShader(font);
    charHeight = s_fontHeightScale * s_fontGeneralScale * font->height;
    charHeight *= heightScale;
    RB_BeginSurface((shader_t *)font->shader, 0);
    for (i = 0; text[i] && (maxlen == -1 || i < maxlen); ++i) {
        unsigned ch = text[i];
        int glyph;
        if (ch == '\t') {
            /* A tab advances by three spaces. */
            glyph = font->indirection[' '];
            if (glyph != -1) x += (float)((double)font->locations[glyph].size[0] * 256.0 * s_fontGeneralScale * 3.0);
        } else if (ch == '\n') {
            lineY = charHeight + yspacing + lineY;
            y = lineY; x = startX;
        } else if (ch == '\r') {
            x = startX;
        } else if ((glyph = font->indirection[ch]) != -1) {
            const float *loc = &font->locations[glyph].pos[0]; /* pos[2], size[2] */
            float width, right, bottom;
            int n, idx, j;
            float tex[4][2], pos[4][3];
            RB_CheckOverflow(4, 6);
            n = tess.numVertices; idx = tess.numIndices;
            width = (float)((double)loc[2] * 256.0 * s_fontGeneralScale);
            width *= widthScale;
            right = x + width; bottom = y + charHeight;
            tex[0][0]=loc[0]; tex[0][1]=loc[1]; tex[1][0]=loc[0]+loc[2]; tex[1][1]=loc[1];
            tex[2][0]=loc[0]; tex[2][1]=loc[1]+loc[3]; tex[3][0]=loc[0]+loc[2]; tex[3][1]=loc[1]+loc[3];
            pos[0][0]=x; pos[0][1]=y; pos[1][0]=right; pos[1][1]=y;
            pos[2][0]=x; pos[2][1]=bottom; pos[3][0]=right; pos[3][1]=bottom;
            for (j=0; j<4; ++j) {
                float *dst = tess.positions[n+j];
                float *uv = tess.texcoords[n+j];
                uv[0]=tex[j][0]; uv[1]=tex[j][1];
                dst[0]=pos[j][0]; dst[1]=pos[j][1]; dst[2]=s_fontZ;
                if (angle != 0.0f) {
                    float axis[3]={0.0f,0.0f,-1.0f};
                    float point[3]={dst[0]-startX,dst[1]-startY,dst[2]};
                    RotatePointAroundVector(dst,axis,point,angle);
                    dst[0]+=startX; dst[1]+=startY;
                }
            }
            tess.indices[idx]=n; tess.indices[idx+1]=n+1; tess.indices[idx+2]=n+2;
            tess.indices[idx+3]=n+1; tess.indices[idx+4]=n+3; tess.indices[idx+5]=n+2;
            tess.numVertices=n+4; tess.numIndices=idx+6;
            x += width + xspacing;
        }
    }
    RB_EndSurface(); GLimp_Suspend();
}

fontheader_t *__cdecl R_LoadFont(const char *name)
{
    fontheader_t *font;
    char *file, *cursor, *token;
    int i, error=0;
    for (i=0; i<s_numLoadedFonts; ++i) {
        font=&s_loadedFonts[i];
        if (!Q_stricmp(name,font->name)) return font;
    }
    if (s_numLoadedFonts >= MAX_FONTS) { ri.Printf(3,"LoadFont: Too many fonts loaded!  Couldn't load %s\n",name); return 0; }
    if (ri.FS_ReadFile(va("fonts/%s.RitualFont",name),(void **)&file)==-1) {
        ri.Printf(3,"LoadFont: Couldn't load font %s\n",name); return 0;
    }
    font=&s_loadedFonts[s_numLoadedFonts];
    font->height=0; font->aspectRatio=0;
    /* Unbounded copy, as in the original. */
    memcpy(font->name,name,strlen(name)+1); cursor=file;
    while (cursor) {
        token=COM_Parse(&cursor);
        if (!Q_stricmp(token,"RitFont")) continue;
        if (!Q_stricmp(token,"indirections")) {
            if (Q_stricmp(COM_Parse(&cursor),"{")) {error=1; break;}
            for(i=0;i<256;i++) { token=COM_Parse(&cursor); if(!*token){error=1;break;} font->indirection[i]=atoi(token); }
            if(error || Q_stricmp(COM_Parse(&cursor),"}")) {error=1;break;}
        } else if (!Q_stricmp(token,"locations")) {
            if (Q_stricmp(COM_Parse(&cursor),"{")) {error=1;break;}
            for(i=0;i<256;i++) {
                letterloc_t *loc=&font->locations[i];
                if (Q_stricmp(COM_Parse(&cursor),"{")) {error=1;break;}
                if (font->aspectRatio==0.0f) {
                    ri.Printf(3,"WARNING: aspect decl must be before locations in font '%s'",name); error=1;break;
                }
                loc->pos[0]=(float)(atof(COM_Parse(&cursor)) * (1.0/256.0));
                loc->pos[1]=(float)(atof(COM_Parse(&cursor)) * font->aspectRatio * (1.0/256.0));
                loc->size[0]=(float)(atof(COM_Parse(&cursor)) * (1.0/256.0));
                loc->size[1]=(float)(atof(COM_Parse(&cursor)) * font->aspectRatio * (1.0/256.0));
                if (Q_stricmp(COM_Parse(&cursor),"}")) {error=1;break;}
            }
            if(error || Q_stricmp(COM_Parse(&cursor),"}")) {error=1;break;}
        } else if (!Q_stricmp(token,"height")) font->height=(float)atof(COM_Parse(&cursor));
        else if (!Q_stricmp(token,"aspect")) font->aspectRatio=(float)atof(COM_Parse(&cursor));
        else if (!*token) break;
        else { ri.Printf(3,"WARNING: Unknown token '%s' parsing font '%s'\n",token,name); error=1;break; }
    }
    R_LoadFontShader(font);
    if (font->height==0.0f || font->aspectRatio==0.0f) error=1;
    ri.FS_FreeFile(file);
    if (error) {ri.Printf(3,"WARNING: Error parsing font %s.\n",name); return 0;}
    ++s_numLoadedFonts;
    return font;
}

} /* extern "C" */
