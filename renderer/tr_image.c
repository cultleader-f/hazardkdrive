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
#include <ctype.h>
#include <math.h>
#include "tr_local.h"

#define IMAGES ((image_t *)(void *)tr.images)

enum
{
    FILE_HASH_SIZE = 1024,
    MAX_SKINS = 1024,
    FOG_S = 256,
    FOG_T = 32,
    DEFAULT_SIZE = 16
};

/* imgSkin_t (196 bytes) and imgSkinSurface_t (68 bytes), as in id Tech 3 */
typedef struct
{
    char name[MAX_QPATH];
    void *shader;
} imgSkinSurface_t;
typedef struct
{
    char name[MAX_QPATH];
    int numSurfaces;
    imgSkinSurface_t *surfaces[32];
} imgSkin_t;
typedef char skin_size[(sizeof(imgSkin_t) == 196 && sizeof(imgSkinSurface_t) == 68) ? 1 : -1];
#define SKINS ((imgSkin_t **)(void *)tr.skins)

int gl_filter_min = GL_LINEAR_MIPMAP_NEAREST;
int gl_filter_max = GL_LINEAR;

typedef struct
{
    const char *name;
    int minimize, maximize;
} textureMode_t;
textureMode_t modes[] = {
    { "GL_NEAREST", GL_NEAREST, GL_NEAREST },
    { "GL_LINEAR", GL_LINEAR, GL_LINEAR },
    { "GL_NEAREST_MIPMAP_NEAREST", GL_NEAREST_MIPMAP_NEAREST, GL_NEAREST },
    { "GL_LINEAR_MIPMAP_NEAREST", GL_LINEAR_MIPMAP_NEAREST, GL_LINEAR },
    { "GL_NEAREST_MIPMAP_LINEAR", GL_NEAREST_MIPMAP_LINEAR, GL_NEAREST },
    { "GL_LINEAR_MIPMAP_LINEAR", GL_LINEAR_MIPMAP_LINEAR, GL_LINEAR }
};

unsigned char mipBlendColors[16][4] = {
    { 0, 0, 0, 0 }, { 255, 0, 0, 128 }, { 0, 255, 0, 128 }, { 0, 0, 255, 128 },
    { 255, 0, 0, 128 }, { 0, 255, 0, 128 }, { 0, 0, 255, 128 }, { 255, 0, 0, 128 },
    { 0, 255, 0, 128 }, { 0, 0, 255, 128 }, { 255, 0, 0, 128 }, { 0, 255, 0, 128 },
    { 0, 0, 255, 128 }, { 255, 0, 0, 128 }, { 0, 255, 0, 128 }, { 0, 0, 255, 128 }
};

static unsigned char s_gammatable[256];
static unsigned char s_intensitytable[256];
static image_t *hashTable[FILE_HASH_SIZE];

void __cdecl R_GammaCorrect(unsigned char *buffer, int bufSize)
{
    int i;

    for (i = 0; i < bufSize; i++)
        buffer[i] = s_gammatable[buffer[i]];
}

/* Return a hash value for the filename. */
static long generateHashValue(const char *fname)
{
    int i = 0;
    long hash = 0;
    char letter;

    while (fname[i] != '\0') {
        letter = (char)tolower(fname[i]);
        if (letter == '.') break;   /* don't include extension */
        if (letter == '\\') letter = '/';   /* damn path names */
        hash += (long)(letter) * (i + 119);
        i++;
    }
    hash &= (FILE_HASH_SIZE - 1);
    return hash;
}

static float GL_GetAnisotropy(void)
{
    float val;

    if (gl_maxAnisotropy <= 1.0f) return 0.0f;
    val = r_ext_max_anisotropy ? r_ext_max_anisotropy->value : 1.0f;
    if (val < 1.0f) val = 1.0f;
    if (val > gl_maxAnisotropy) val = gl_maxAnisotropy;
    return val;
}

void __cdecl GL_TextureMode(const char *string)
{
    int i;
    image_t *glt;

    for (i = 0; i < 6; i++)
        if (!Q_stricmp(modes[i].name, string))
            break;

    /* hack to prevent trilinear from being set on voodoo, because their
     * driver freaks... */
    if (i == 5 && glConfig.hardwareType == GLHW_3DFX_2D3D) {
        ri.Printf(PRINT_ALL, "Refusing to set trilinear on a voodoo.\n");
        i = 3;
    }

    if (i == 6) {
        ri.Printf(PRINT_ALL, "bad filter name\n");
        return;
    }

    gl_filter_min = modes[i].minimize;
    gl_filter_max = modes[i].maximize;

    /* change all the existing mipmap texture objects */
    {
        float aniso = GL_GetAnisotropy();
        for (i = 0; i < tr.numImages; i++) {
            glt = &IMAGES[i];
            if (glt->mipmap && glt->texnum) {
                GL_Bind(glt);
                qglTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, (float)gl_filter_min);
                qglTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, (float)gl_filter_max);
                if (aniso >= 1.0f) {
                    qglTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, aniso);
                }
            }
        }
    }
}

int __cdecl R_SumOfUsedImages(void)
{
    int total = 0, i;

    for (i = 0; i < tr.numImages; i++)
        if (IMAGES[i].frameUsed == tr.frameCount)
            total += IMAGES[i].uploadWidth * IMAGES[i].uploadHeight;
    return total;
}

void __cdecl R_ImageList_f(void)
{
    int i, texels = 0;
    image_t *image;
    const char *yesno[] = { "no ", "yes" };

    ri.Printf(PRINT_ALL, "\n      -w-- -h-- -mm- -TMU- -if--  wrap --name-------\n");
    for (i = 0; i < tr.numImages; i++) {
        image = &IMAGES[i];

        texels += image->uploadWidth * image->uploadHeight;
        ri.Printf(PRINT_ALL, "%4i: %4i %4i  %s   %d   ", i, image->uploadWidth, image->uploadHeight,
                  yesno[image->mipmap], image->TMU);
        switch (image->internalFormat) {
        case 1: ri.Printf(PRINT_ALL, "I     "); break;
        case 2: ri.Printf(PRINT_ALL, "IA    "); break;
        case 3: ri.Printf(PRINT_ALL, "RGB   "); break;
        case 4: ri.Printf(PRINT_ALL, "RGBA  "); break;
        case GL_RGBA8: ri.Printf(PRINT_ALL, "RGBA8 "); break;
        case GL_RGB8: ri.Printf(PRINT_ALL, "RGB8  "); break;
        case GL_RGB4_S3TC: ri.Printf(PRINT_ALL, "S3TC  "); break;
        case GL_RGBA4: ri.Printf(PRINT_ALL, "RGBA4 "); break;
        case GL_RGB5: ri.Printf(PRINT_ALL, "RGB5  "); break;
        default: ri.Printf(PRINT_ALL, "????  ");
        }

        switch (image->wrapClampMode) {
        case GL_REPEAT: ri.Printf(PRINT_ALL, "rept "); break;
        case GL_CLAMP: ri.Printf(PRINT_ALL, "clmp "); break;
        default: ri.Printf(PRINT_ALL, "%4i ", image->wrapClampMode); break;
        }

        ri.Printf(PRINT_ALL, " %s\n", image->imgName);
    }
    ri.Printf(PRINT_ALL, " ---------\n");
    ri.Printf(PRINT_ALL, " %i total texels (not including mipmaps)\n", texels);
    ri.Printf(PRINT_ALL, " %i total images\n\n", tr.numImages);
}

/* ---- upload ------------------------------------------------------------------ */

/* Used to resample images in a more general than quartering fashion. This
 * will only be filtered properly if the resampled size is greater than half
 * the original size. If a larger shrinking is needed, use the mipmap
 * function before or after. */
static void ResampleTexture(const unsigned *in, int inwidth, int inheight, unsigned *out, int outwidth, int outheight)
{
    int i, j;
    const unsigned *inrow, *inrow2;
    unsigned frac, fracstep;
    unsigned p1[1024], p2[1024];
    const unsigned char *pix1, *pix2, *pix3, *pix4;

    fracstep = (unsigned)(inwidth * 0x10000 / outwidth);

    frac = fracstep >> 2;
    for (i = 0; i < outwidth; i++) {
        p1[i] = 4 * (frac >> 16);
        frac += fracstep;
    }
    frac = 3 * (fracstep >> 2);
    for (i = 0; i < outwidth; i++) {
        p2[i] = 4 * (frac >> 16);
        frac += fracstep;
    }

    for (i = 0; i < outheight; i++, out += outwidth) {
        inrow = in + inwidth * (int)((i + 0.25) * inheight / outheight);
        inrow2 = in + inwidth * (int)((i + 0.75) * inheight / outheight);
        for (j = 0; j < outwidth; j++) {
            pix1 = (const unsigned char *)inrow + p1[j];
            pix2 = (const unsigned char *)inrow + p2[j];
            pix3 = (const unsigned char *)inrow2 + p1[j];
            pix4 = (const unsigned char *)inrow2 + p2[j];
            ((unsigned char *)(out + j))[0] = (unsigned char)((pix1[0] + pix2[0] + pix3[0] + pix4[0]) >> 2);
            ((unsigned char *)(out + j))[1] = (unsigned char)((pix1[1] + pix2[1] + pix3[1] + pix4[1]) >> 2);
            ((unsigned char *)(out + j))[2] = (unsigned char)((pix1[2] + pix2[2] + pix3[2] + pix4[2]) >> 2);
            ((unsigned char *)(out + j))[3] = (unsigned char)((pix1[3] + pix2[3] + pix3[3] + pix4[3]) >> 2);
        }
    }
}

/* Scale up the pixel values in a texture to increase the lighting range.
 * Alice does nothing unless R_SetColorMappings found it needed. */
void __cdecl R_LightScaleTexture(unsigned *in, int inwidth, int inheight, int only_gamma)
{
    int i, c;
    unsigned char *p;

    if (!tr.lightScaleImages)
        return;

    if (only_gamma) {
        if (!glConfig.deviceSupportsGamma) {
            p = (unsigned char *)in;
            c = inwidth * inheight;
            for (i = 0; i < c; i++, p += 4) {
                p[0] = s_gammatable[p[0]];
                p[1] = s_gammatable[p[1]];
                p[2] = s_gammatable[p[2]];
            }
        }
    } else {
        p = (unsigned char *)in;
        c = inwidth * inheight;
        if (glConfig.deviceSupportsGamma) {
            for (i = 0; i < c; i++, p += 4) {
                p[0] = s_intensitytable[p[0]];
                p[1] = s_intensitytable[p[1]];
                p[2] = s_intensitytable[p[2]];
            }
        } else {
            for (i = 0; i < c; i++, p += 4) {
                p[0] = s_gammatable[s_intensitytable[p[0]]];
                p[1] = s_gammatable[s_intensitytable[p[1]]];
                p[2] = s_gammatable[s_intensitytable[p[2]]];
            }
        }
    }
}

/* Operates in place, quartering the size of the texture. Proper linear
 * filter. */
static void R_MipMap2(unsigned *in, int inWidth, int inHeight)
{
    int i, j, k;
    unsigned char *outpix;
    int inWidthMask, inHeightMask;
    int total;
    int outWidth, outHeight;
    unsigned *temp;

    outWidth = inWidth >> 1;
    outHeight = inHeight >> 1;
    temp = ri.Hunk_AllocateTempMemory(outWidth * outHeight * 4);

    inWidthMask = inWidth - 1;
    inHeightMask = inHeight - 1;

    for (i = 0; i < outHeight; i++) {
        for (j = 0; j < outWidth; j++) {
            outpix = (unsigned char *)(temp + i * outWidth + j);
            for (k = 0; k < 4; k++) {
                total =
                    1 * ((unsigned char *)&in[((i * 2 - 1) & inHeightMask) * inWidth + ((j * 2 - 1) & inWidthMask)])[k] +
                    2 * ((unsigned char *)&in[((i * 2 - 1) & inHeightMask) * inWidth + ((j * 2) & inWidthMask)])[k] +
                    2 * ((unsigned char *)&in[((i * 2 - 1) & inHeightMask) * inWidth + ((j * 2 + 1) & inWidthMask)])[k] +
                    1 * ((unsigned char *)&in[((i * 2 - 1) & inHeightMask) * inWidth + ((j * 2 + 2) & inWidthMask)])[k] +

                    2 * ((unsigned char *)&in[((i * 2) & inHeightMask) * inWidth + ((j * 2 - 1) & inWidthMask)])[k] +
                    4 * ((unsigned char *)&in[((i * 2) & inHeightMask) * inWidth + ((j * 2) & inWidthMask)])[k] +
                    4 * ((unsigned char *)&in[((i * 2) & inHeightMask) * inWidth + ((j * 2 + 1) & inWidthMask)])[k] +
                    2 * ((unsigned char *)&in[((i * 2) & inHeightMask) * inWidth + ((j * 2 + 2) & inWidthMask)])[k] +

                    2 * ((unsigned char *)&in[((i * 2 + 1) & inHeightMask) * inWidth + ((j * 2 - 1) & inWidthMask)])[k] +
                    4 * ((unsigned char *)&in[((i * 2 + 1) & inHeightMask) * inWidth + ((j * 2) & inWidthMask)])[k] +
                    4 * ((unsigned char *)&in[((i * 2 + 1) & inHeightMask) * inWidth + ((j * 2 + 1) & inWidthMask)])[k] +
                    2 * ((unsigned char *)&in[((i * 2 + 1) & inHeightMask) * inWidth + ((j * 2 + 2) & inWidthMask)])[k] +

                    1 * ((unsigned char *)&in[((i * 2 + 2) & inHeightMask) * inWidth + ((j * 2 - 1) & inWidthMask)])[k] +
                    2 * ((unsigned char *)&in[((i * 2 + 2) & inHeightMask) * inWidth + ((j * 2) & inWidthMask)])[k] +
                    2 * ((unsigned char *)&in[((i * 2 + 2) & inHeightMask) * inWidth + ((j * 2 + 1) & inWidthMask)])[k] +
                    1 * ((unsigned char *)&in[((i * 2 + 2) & inHeightMask) * inWidth + ((j * 2 + 2) & inWidthMask)])[k];
                outpix[k] = (unsigned char)(total / 36);
            }
        }
    }

    memcpy(in, temp, outWidth * outHeight * 4);
    ri.Hunk_FreeTempMemory(temp);
}

/* Operates in place, quartering the size of the texture. */
static void R_MipMap(unsigned char *in, int width, int height)
{
    int i, j;
    unsigned char *out;
    int row;

    /* Alice tests the cvar pointer first */
    if (r_simpleMipMaps && !r_simpleMipMaps->integer) {
        R_MipMap2((unsigned *)in, width, height);
        return;
    }

    if (width == 1 && height == 1)
        return;

    row = width * 4;
    out = in;
    width >>= 1;
    height >>= 1;

    if (width == 0 || height == 0) {
        width += height;   /* get largest */
        for (i = 0; i < width; i++, out += 4, in += 8) {
            out[0] = (unsigned char)((in[0] + in[4]) >> 1);
            out[1] = (unsigned char)((in[1] + in[5]) >> 1);
            out[2] = (unsigned char)((in[2] + in[6]) >> 1);
            out[3] = (unsigned char)((in[3] + in[7]) >> 1);
        }
        return;
    }

    for (i = 0; i < height; i++, in += row) {
        for (j = 0; j < width; j++, out += 4, in += 8) {
            out[0] = (unsigned char)((in[0] + in[4] + in[row + 0] + in[row + 4]) >> 2);
            out[1] = (unsigned char)((in[1] + in[5] + in[row + 1] + in[row + 5]) >> 2);
            out[2] = (unsigned char)((in[2] + in[6] + in[row + 2] + in[row + 6]) >> 2);
            out[3] = (unsigned char)((in[3] + in[7] + in[row + 3] + in[row + 7]) >> 2);
        }
    }
}

/* Apply a color blend over a set of pixels. */
static void R_BlendOverTexture(unsigned char *data, int pixelCount, const unsigned char blend[4])
{
    int i;
    int inverseAlpha;
    int premult[3];

    inverseAlpha = 255 - blend[3];
    premult[0] = blend[0] * blend[3];
    premult[1] = blend[1] * blend[3];
    premult[2] = blend[2] * blend[3];

    for (i = 0; i < pixelCount; i++, data += 4) {
        data[0] = (unsigned char)((data[0] * inverseAlpha + premult[0]) >> 9);
        data[1] = (unsigned char)((data[1] * inverseAlpha + premult[1]) >> 9);
        data[2] = (unsigned char)((data[2] * inverseAlpha + premult[2]) >> 9);
    }
}

/* Alice: the caller decides alpha and compression; picmip applies only when
 * both sides stay above 1; one-pixel mipmapped images are an error. */
static void Upload32(unsigned *data, int width, int height, int mipmap, int picmip, int dynamicLightmap,
                     int force32bit, int hasAlpha, int noCompress, int *format, int *pUploadWidth,
                     int *pUploadHeight)
{
    int scaled_width, scaled_height;
    unsigned *resampledBuffer = NULL;
    int internalFormat;
    int miplevel;
    const unsigned char *blend;

    GLimp_Resume();

    /* convert to exact power of 2 sizes */
    for (scaled_width = 1; scaled_width < width; scaled_width <<= 1)
        ;
    for (scaled_height = 1; scaled_height < height; scaled_height <<= 1)
        ;
    if (r_roundImagesDown && r_roundImagesDown->integer) {
        if (scaled_width > width) scaled_width >>= 1;
        if (scaled_height > height) scaled_height >>= 1;
    }

    if (scaled_width != width || scaled_height != height) {
        resampledBuffer = ri.Hunk_AllocateTempMemory(scaled_width * scaled_height * 4);
        ResampleTexture(data, width, height, resampledBuffer, scaled_width, scaled_height);
        data = resampledBuffer;
        width = scaled_width;
        height = scaled_height;
    }

    /* perform optional picmip operation */
    if (picmip) {
        int w = scaled_width >> ((r_picmip ? r_picmip->integer : 0) & 31);
        int h = scaled_height >> ((r_picmip ? r_picmip->integer : 0) & 31);
        if (w > 1 && h > 1) {
            scaled_width = w;
            scaled_height = h;
        }
    }

    /* clamp to minimum size */
    if (scaled_width < 1) scaled_width = 1;
    if (scaled_height < 1) scaled_height = 1;

    if (mipmap && (scaled_width == 1 || scaled_height == 1))
        ri.Error(ERR_DROP, "Upload32: Image with width or height of 1, and mipmap enabled.\n");

    /* clamp to the current upper OpenGL limit; scale both axis down
     * equally so we don't have to deal with a half mip resampling */
    while (scaled_width > glConfig.maxTextureSize || scaled_height > glConfig.maxTextureSize) {
        scaled_width >>= 1;
        scaled_height >>= 1;
    }

    /* select proper internal format */
    if (!hasAlpha) {
        if (glConfig.textureCompression == TC_S3TC && !dynamicLightmap && !(noCompress & 1))
            internalFormat = GL_RGB4_S3TC;
        else if (!r_texturebits)
            internalFormat = GL_RGB8;
        else if (r_texturebits->integer == 16)
            internalFormat = force32bit ? 3 : GL_RGB5;
        else if (r_texturebits->integer == 32)
            internalFormat = GL_RGB8;
        else if (r_colorbits->integer == 16)
            internalFormat = force32bit ? 3 : GL_RGB5;
        else
            internalFormat = r_colorbits->integer == 32 ? GL_RGB8 : 3;
    } else {
        if (r_texturebits->integer == 16)
            internalFormat = force32bit ? GL_RGBA8 : GL_RGBA4;
        else if (r_texturebits->integer == 32)
            internalFormat = GL_RGBA8;
        else if (r_colorbits->integer == 16)
            internalFormat = force32bit ? GL_RGBA8 : GL_RGBA4;
        else
            internalFormat = r_colorbits->integer == 32 ? GL_RGBA8 : 4;
    }

    /* copy or resample data as appropriate for first MIP level */
    if (scaled_width == width && scaled_height == height) {
        if (!mipmap) {
            qglTexImage2D(GL_TEXTURE_2D, 0, internalFormat, scaled_width, scaled_height, 0, GL_RGBA,
                          GL_UNSIGNED_BYTE, data);
            *pUploadWidth = scaled_width;
            *pUploadHeight = scaled_height;
            *format = internalFormat;
            goto done_linear;
        }
    } else {
        /* use the normal mip-mapping function to go down from here */
        while (width > scaled_width || height > scaled_height) {
            R_MipMap((unsigned char *)data, width, height);
            width >>= 1;
            height >>= 1;
            if (width < 1) width = 1;
            if (height < 1) height = 1;
        }
    }

    R_LightScaleTexture(data, scaled_width, scaled_height, !mipmap);

    *pUploadWidth = scaled_width;
    *pUploadHeight = scaled_height;
    *format = internalFormat;

    qglTexImage2D(GL_TEXTURE_2D, 0, internalFormat, scaled_width, scaled_height, 0, GL_RGBA, GL_UNSIGNED_BYTE, data);

    if (!mipmap)
        goto done_linear;

    miplevel = 0;
    blend = mipBlendColors[0];
    while (scaled_width > 1 || scaled_height > 1) {
        R_MipMap((unsigned char *)data, scaled_width, scaled_height);
        scaled_width >>= 1;
        scaled_height >>= 1;
        if (scaled_width < 1) scaled_width = 1;
        if (scaled_height < 1) scaled_height = 1;
        blend += 4;
        miplevel++;

        if (r_colorMipLevels->integer)
            R_BlendOverTexture((unsigned char *)data, scaled_width * scaled_height, blend);

        qglTexImage2D(GL_TEXTURE_2D, miplevel, internalFormat, scaled_width, scaled_height, 0, GL_RGBA,
                      GL_UNSIGNED_BYTE, data);
    }

    qglTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, (float)gl_filter_min);
    qglTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, (float)gl_filter_max);
    {
        float aniso = GL_GetAnisotropy();
        if (aniso >= 1.0f) {
            qglTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, aniso);
        }
    }
    goto done;

done_linear:
    qglTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, (float)GL_LINEAR);
    qglTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, (float)GL_LINEAR);

done:
    GL_CheckErrors();

    if (resampledBuffer)
        ri.Hunk_FreeTempMemory(resampledBuffer);

    GLimp_Suspend();
}

/* This is the only way any image_t are created. */
image_t *__cdecl R_CreateImage(const char *name, const unsigned char *pic, int width, int height, int mipmap,
                               int allowPicmip, int force32bit, int hasAlpha, int glWrapClampMode)
{
    image_t *image;
    int isLightmap = 0, dynamicLightmap = 0, noCompress = 0;
    long hash;
    int i;

    if (strlen(name) >= MAX_QPATH)
        ri.Error(ERR_DROP, "R_CreateImage: \"%s\" is too long\n", name);
    if (!strncmp(name, "*lightmap", 9))
        isLightmap = 1;
    if (!strncmp(name, "*lightmapD", 10))
        dynamicLightmap = 1;

    if (tr.numImages == MAX_DRAWIMAGES)
        ri.Error(ERR_DROP, "R_CreateImage: MAX_DRAWIMAGES hit\n");

    if (isLightmap && !r_ext_compressed_lightmaps->integer)
        noCompress = 1;

    /* Alice reuses a slot freed by R_FreeImage */
    for (i = 0; i < tr.numImages && IMAGES[i].imgName[0]; i++)
        ;
    if (i == tr.numImages) {
        if (tr.numImages == MAX_DRAWIMAGES)
            ri.Error(ERR_DROP, "MAX_DRAWIMAGES");
        else
            tr.numImages++;
    }

    image = &IMAGES[i];
    image->mipmap = mipmap;
    image->dynamicLightmap = dynamicLightmap;
    image->wrapClampMode = glWrapClampMode;
    image->allowPicmip = allowPicmip;
    image->force32bit = force32bit;
    strcpy(image->imgName, name);

    image->texnum = 1024 + i;
    image->width = width;
    image->height = height;
    image->unknown_78 = 0;

    /* lightmaps are always allocated on TMU 1 */
    image->TMU = qglActiveTextureARB && isLightmap ? 1 : 0;
    if (qglActiveTextureARB)
        GL_SelectTexture(image->TMU);

    GL_Bind(image);

    Upload32((unsigned *)pic, image->width, image->height, image->mipmap, allowPicmip, image->dynamicLightmap,
             force32bit, hasAlpha, noCompress, &image->internalFormat, &image->uploadWidth, &image->uploadHeight);

    qglTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, (float)glWrapClampMode);
    qglTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, (float)glWrapClampMode);

    qglBindTexture(GL_TEXTURE_2D, 0);

    glState.currentTextures[image->TMU] = (uint32_t)-1;
    if (image->TMU == 1)
        GL_SelectTexture(0);

    hash = generateHashValue(name);
    image->next = hashTable[hash];
    hashTable[hash] = image;
    image->registrationSequence = r_sequencenumber;

    return image;
}

/* ---- loading ----------------------------------------------------------------- */

/* Alice's raw RGBA format: width, height and an alpha flag, then pixels. */
static void LoadFTX(const char *name, unsigned char **pic, int *width, int *height, int *hasAlpha)
{
    fileHandle_t f;
    int header[3];
    int size;

    *pic = NULL;
    if (ri.FS_FOpenFileRead(name, &f, 1, 1) <= 0)
        return;

    ri.FS_Read(header, sizeof(header), f);
    if (bigendian) {
        header[2] = LittleLong(header[2]);
        header[1] = LittleLong(header[1]);
        header[0] = LittleLong(header[0]);
    }
    *height = header[1];
    *width = header[0];
    size = header[0] * header[1] * 4;
    *hasAlpha = header[2];
    *pic = ri.Malloc(size);
    ri.FS_Read(*pic, size, f);
    ri.FS_FCloseFile(f);
}

static void LoadTGA(const char *name, unsigned char **pic, int *width, int *height, int *hasAlpha)
{
    int columns, rows, numPixels;
    unsigned char *pixbuf;
    int row, column;
    unsigned char *buf_p;
    unsigned char *buffer;
    unsigned char id_length, colormap_type, image_type, pixel_size;
    unsigned short twidth, theight;
    unsigned char *targa_rgba;
    unsigned char red = 0, green = 0, blue = 0, alphabyte = 255;

    *pic = NULL;

    /* load the file */
    ri.FS_ReadFile(name, (void **)&buffer);
    if (!buffer)
        return;

    buf_p = buffer;

    id_length = *buf_p++;
    colormap_type = *buf_p++;
    image_type = *buf_p++;

    (void)LittleShort(*(short *)buf_p);   /* colormap_index */
    buf_p += 2;
    (void)LittleShort(*(short *)buf_p);   /* colormap_length */
    buf_p += 2;
    buf_p++;                              /* colormap_size */
    (void)LittleShort(*(short *)buf_p);   /* x_origin */
    buf_p += 2;
    (void)LittleShort(*(short *)buf_p);   /* y_origin */
    buf_p += 2;
    twidth = (unsigned short)LittleShort(*(short *)buf_p);
    buf_p += 2;
    theight = (unsigned short)LittleShort(*(short *)buf_p);
    buf_p += 2;
    pixel_size = *buf_p++;
    buf_p++;                              /* attributes */

    if (image_type != 2 && image_type != 10 && image_type != 3)
        ri.Error(ERR_DROP, "LoadTGA: Only type 2 (RGB), 3 (gray), and 10 (RGB) TGA images supported\n");

    if (colormap_type != 0)
        ri.Error(ERR_DROP, "LoadTGA: colormaps not supported\n");

    if (pixel_size == 32)
        *hasAlpha = 1;   /* Alice */
    else if (pixel_size != 24 && image_type != 3)
        ri.Error(ERR_DROP, "LoadTGA: Only 32 or 24 bit images supported (no colormaps)\n");

    columns = twidth;
    rows = theight;
    numPixels = columns * rows;

    if (width)
        *width = columns;
    if (height)
        *height = rows;

    targa_rgba = ri.Malloc(numPixels * 4);
    *pic = targa_rgba;

    if (id_length != 0)
        buf_p += id_length;   /* skip TARGA image comment */

    if (image_type == 2 || image_type == 3) {
        /* uncompressed RGB or gray scale image */
        for (row = rows - 1; row >= 0; row--) {
            pixbuf = targa_rgba + row * columns * 4;
            for (column = 0; column < columns; column++) {
                unsigned char r, g, b, a;
                switch (pixel_size) {
                case 8:
                    b = *buf_p++;
                    *pixbuf++ = b;
                    *pixbuf++ = b;
                    *pixbuf++ = b;
                    *pixbuf++ = 255;
                    break;
                case 24:
                    b = *buf_p++;
                    g = *buf_p++;
                    r = *buf_p++;
                    *pixbuf++ = r;
                    *pixbuf++ = g;
                    *pixbuf++ = b;
                    *pixbuf++ = 255;
                    break;
                case 32:
                    b = *buf_p++;
                    g = *buf_p++;
                    r = *buf_p++;
                    a = *buf_p++;
                    *pixbuf++ = r;
                    *pixbuf++ = g;
                    *pixbuf++ = b;
                    *pixbuf++ = a;
                    break;
                default:
                    ri.Error(ERR_DROP, "LoadTGA: illegal pixel_size '%d' in file '%s'\n", pixel_size, name);
                    break;
                }
            }
        }
    } else if (image_type == 10) {
        /* runlength encoded RGB images */
        unsigned char packetHeader, packetSize, j;

        for (row = rows - 1; row >= 0; row--) {
            pixbuf = targa_rgba + row * columns * 4;
            for (column = 0; column < columns;) {
                packetHeader = *buf_p++;
                packetSize = (unsigned char)(1 + (packetHeader & 0x7f));
                if (packetHeader & 0x80) {
                    /* run-length packet */
                    switch (pixel_size) {
                    case 24:
                        blue = *buf_p++;
                        green = *buf_p++;
                        red = *buf_p++;
                        alphabyte = 255;
                        break;
                    case 32:
                        blue = *buf_p++;
                        green = *buf_p++;
                        red = *buf_p++;
                        alphabyte = *buf_p++;
                        break;
                    default:
                        ri.Error(ERR_DROP, "LoadTGA: illegal pixel_size '%d' in file '%s'\n", pixel_size, name);
                        break;
                    }

                    for (j = 0; j < packetSize; j++) {
                        *pixbuf++ = red;
                        *pixbuf++ = green;
                        *pixbuf++ = blue;
                        *pixbuf++ = alphabyte;
                        column++;
                        if (column == columns) {   /* run spans across rows */
                            column = 0;
                            if (row > 0)
                                row--;
                            else
                                goto breakOut;
                            pixbuf = targa_rgba + row * columns * 4;
                        }
                    }
                } else {
                    /* non run-length packet */
                    for (j = 0; j < packetSize; j++) {
                        switch (pixel_size) {
                        case 24:
                            blue = *buf_p++;
                            green = *buf_p++;
                            red = *buf_p++;
                            *pixbuf++ = red;
                            *pixbuf++ = green;
                            *pixbuf++ = blue;
                            *pixbuf++ = 255;
                            break;
                        case 32:
                            blue = *buf_p++;
                            green = *buf_p++;
                            red = *buf_p++;
                            alphabyte = *buf_p++;
                            *pixbuf++ = red;
                            *pixbuf++ = green;
                            *pixbuf++ = blue;
                            *pixbuf++ = alphabyte;
                            break;
                        default:
                            ri.Error(ERR_DROP, "LoadTGA: illegal pixel_size '%d' in file '%s'\n", pixel_size, name);
                            break;
                        }
                        column++;
                        if (column == columns) {   /* pixel packet run spans across rows */
                            column = 0;
                            if (row > 0)
                                row--;
                            else
                                goto breakOut;
                            pixbuf = targa_rgba + row * columns * 4;
                        }
                    }
                }
            }
breakOut:;
        }
    }

    ri.FS_FreeFile(buffer);
}

/* Loads any of the supported image types into a canonical 32 bit format.
 * Alice tries "name.ftx" before a .tga and loads .gst ghost images. */
void __cdecl R_LoadImage(const char *name, unsigned char **pic, int *width, int *height, int *hasAlpha)
{
    int startTime = 0, isFTX = 1;
    int len;
    char ftxName[MAX_QPATH];

    *hasAlpha = 0;
    *pic = NULL;
    *width = 0;
    *height = 0;

    if (r_verbose->integer)
        startTime = ri.Milliseconds();

    len = (int)strlen(name);
    if (len < 5)
        return;

    if (!Q_stricmp(name + len - 4, ".tga")) {
        strncpy(ftxName, name, MAX_QPATH);
        len = (int)strlen(ftxName);
        ftxName[len - 3] = 'f';
        ftxName[len - 2] = 't';
        ftxName[len - 1] = 'x';
        LoadFTX(ftxName, pic, width, height, hasAlpha);
        if (!*pic) {
            isFTX = 0;
            LoadTGA(name, pic, width, height, hasAlpha);
        }
    } else if (!Q_stricmp(name + len - 4, ".gst")) {
        LoadGHOST(name, pic, width, height);
    }

    if (r_verbose->integer) {
        int msec = ri.Milliseconds() - startTime;
        pc_imageTime += msec;
        if (isFTX)
            ri.Printf(PRINT_DEVELOPER, "Loaded FTX: %s in %i ms.  Total time: %i\n", name, msec, pc_imageTime);
        else
            ri.Printf(PRINT_DEVELOPER, "Loaded %s in %i ms.  Total time: %i\n", name, msec, pc_imageTime);
    }
}

/* Finds or loads the given image. Returns NULL if it fails, not a default
 * image. */
image_t *__cdecl R_FindImageFile(const char *name, int mipmap, int allowPicmip, int force32bit, int glWrapClampMode)
{
    image_t *image;
    int width, height, hasAlpha;
    unsigned char *pic;
    long hash;
    size_t len;

    if (!name)
        return NULL;

    hash = generateHashValue(name);

    /* see if the image is already loaded */
    for (image = hashTable[hash]; image; image = ((image_t *)(image->next))) {
        if (!strcmp(name, image->imgName)) {
            /* the white image can be used with any set of parms, but other
             * mismatches are errors */
            if (strcmp(name, "*white")) {
                if (image->mipmap != mipmap)
                    ri.Printf(PRINT_DEVELOPER, "WARNING: reused image %s with mixed mipmap parm\n", name);
                if (image->allowPicmip != allowPicmip)
                    ri.Printf(PRINT_DEVELOPER, "WARNING: reused image %s with mixed allowPicmip parm\n", name);
                if (image->wrapClampMode != glWrapClampMode)
                    ri.Printf(PRINT_ALL, "WARNING: reused image %s with mixed glWrapClampMode parm\n", name);
            }
            if (r_registration_active && image->registrationSequence != -1)
                image->registrationSequence = r_sequencenumber;
            return image;
        }
    }

    /* load the pic from disk */
    R_LoadImage(name, &pic, &width, &height, &hasAlpha);
    if (pic == NULL)
        return NULL;

    image = R_CreateImage(name, pic, width, height, mipmap, allowPicmip, force32bit, hasAlpha, glWrapClampMode);

    len = strlen(name);
    if (len >= 5 && !strcmp(name + len - 4, ".gst"))
        R_SetGhostImage(name, image);

    ri.Free(pic);
    return image;
}

static void R_CreateDlightImage(void)
{
    image_t *image = R_FindImageFile("gfx/2d/proj_lobe.tga", 0, 0, 1, GL_CLAMP);

    if (!image) {
        enum { DLIGHT_FALLBACK_SIZE = 64 };
        unsigned char data[DLIGHT_FALLBACK_SIZE][DLIGHT_FALLBACK_SIZE][4];
        int x, y;

        /* Procedural radial falloff fallback when gfx/2d/proj_lobe.tga is absent (e.g. FAKK2 assets). */
        for (y = 0; y < DLIGHT_FALLBACK_SIZE; y++) {
            float dy = (y + 0.5f) / (DLIGHT_FALLBACK_SIZE * 0.5f) - 1.0f;
            for (x = 0; x < DLIGHT_FALLBACK_SIZE; x++) {
                float dx = (x + 0.5f) / (DLIGHT_FALLBACK_SIZE * 0.5f) - 1.0f;
                float r = (float)sqrt((double)(dx * dx + dy * dy));
                int v = 0;
                if (r < 1.0f) {
                    float falloff = 1.0f - r;
                    v = (int)(255.0f * falloff * falloff + 0.5f);
                    if (v > 255)
                        v = 255;
                }
                data[y][x][0] = (unsigned char)v;
                data[y][x][1] = (unsigned char)v;
                data[y][x][2] = (unsigned char)v;
                data[y][x][3] = 255;
            }
        }
        ri.Printf(PRINT_DEVELOPER, "R_CreateDlightImage: gfx/2d/proj_lobe.tga missing, using procedural fallback\n");
        image = R_CreateImage("*dlight", (const unsigned char *)data, DLIGHT_FALLBACK_SIZE, DLIGHT_FALLBACK_SIZE,
                              0, 0, 0, 1, GL_CLAMP);
    }

    tr.dlightImage = image;
    if (image)
        image->registrationSequence = -1;
    else
        ri.Error(ERR_DROP, "R_CreateDlightImage: couldnt load gfx/2d/proj_lobe.tga\n");
}

/* ---- fog ----------------------------------------------------------------------- */

void __cdecl R_InitFogTable(void)
{
    int i;

    for (i = 0; i < 256; i++)
        tr.fogTable[i] = (float)pow(i / 255.0, 0.5);
}

/* Returns a 0.0 to 1.0 fog density value. This is called for each texel of
 * the fog texture on startup and for each vertex of transparent shaders in
 * fog dynamically. Alice's ramp: 1/512, 1/32, 255/256 and 1/256. */
float __cdecl R_FogFactor(float s, float t)
{
    float d;

    s = (float)((double)s - 0.001953125);   /* 1/512 */
    if (s < 0)
        return 0;
    if (t < 0.03125f)
        return 0;
    if (t < 0.99609375)
        s = (float)((double)s * (((double)t - 0.00390625) / 7.9375));

    /* we need to leave a lot of clamp range */
    s = (float)((double)s * 8.0);

    if (s > 1.0f)
        s = 1.0f;

    d = tr.fogTable[-(int)((double)s * -255.0)];
    return d;
}

static void R_CreateFogImage(void)
{
    int x, y;
    unsigned char *data;
    float d;
    float borderColor[4];

    data = ri.Hunk_AllocateTempMemory(FOG_S * FOG_T * 4);

    /* S is distance, T is depth */
    for (x = 0; x < FOG_S; x++) {
        float s = (float)((x + 0.5) * 0.00390625);   /* 1/256 */
        for (y = 0; y < FOG_T; y++) {
            d = R_FogFactor(s, (float)((y + 0.5) * 0.03125));   /* 1/32 */

            data[(y * FOG_S + x) * 4 + 0] =
            data[(y * FOG_S + x) * 4 + 1] =
            data[(y * FOG_S + x) * 4 + 2] = 255;
            data[(y * FOG_S + x) * 4 + 3] = (unsigned char)(int)((double)d * 255.0);
        }
    }
    /* standard openGL clamping doesn't really do what we want -- it includes
     * the border color at the edges. OpenGL 1.2 has clamp-to-edge, which does
     * what we want. */
    tr.fogImage = R_CreateImage("*fog", data, FOG_S, FOG_T, 0, 0, 0, 1, GL_CLAMP);
    ((image_t *)(tr.fogImage))->registrationSequence = -1;
    ri.Hunk_FreeTempMemory(data);

    borderColor[0] = 1.0;
    borderColor[1] = 1.0;
    borderColor[2] = 1.0;
    borderColor[3] = 1;

    qglTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, borderColor);
}

/* ---- built-in images ----------------------------------------------------------- */

static void R_CreateDefaultImage(void)
{
    int x;
    unsigned char data[DEFAULT_SIZE][DEFAULT_SIZE][4];

    /* the default image will be a box, to allow you to see the mapping
     * coordinates */
    memset(data, 32, sizeof(data));
    for (x = 0; x < DEFAULT_SIZE; x++) {
        data[0][x][0] = data[0][x][1] = data[0][x][2] = data[0][x][3] = 255;
        data[x][0][0] = data[x][0][1] = data[x][0][2] = data[x][0][3] = 255;
        data[DEFAULT_SIZE - 1][x][0] = data[DEFAULT_SIZE - 1][x][1] = data[DEFAULT_SIZE - 1][x][2] =
            data[DEFAULT_SIZE - 1][x][3] = 255;
        data[x][DEFAULT_SIZE - 1][0] = data[x][DEFAULT_SIZE - 1][1] = data[x][DEFAULT_SIZE - 1][2] =
            data[x][DEFAULT_SIZE - 1][3] = 255;
    }
    tr.defaultImage = R_CreateImage("*default", (unsigned char *)data, DEFAULT_SIZE, DEFAULT_SIZE, 1,
                                                   0, 0, 0, GL_REPEAT);
    ((image_t *)(tr.defaultImage))->registrationSequence = -1;
}

void __cdecl R_CreateBuiltinImages(void)
{
    int x, y;
    unsigned char data[DEFAULT_SIZE][DEFAULT_SIZE][4];
    image_t *image;

    R_CreateDefaultImage();

    /* we use a solid white image instead of disabling texturing */
    memset(data, 255, sizeof(data));
    image = R_CreateImage("*white", (unsigned char *)data, 8, 8, 0, 0, 0, 0, GL_REPEAT);
    tr.whiteImage = image;
    image->registrationSequence = -1;

    /* with overbright bits active, we need an image which is some fraction
     * of full color, for default lightmaps, etc */
    for (x = 0; x < DEFAULT_SIZE; x++) {
        for (y = 0; y < DEFAULT_SIZE; y++) {
            data[y][x][0] = data[y][x][1] = data[y][x][2] = (unsigned char)tr.identityLightByte;
            data[y][x][3] = 255;
        }
    }

    image = R_CreateImage("*identityLight", (unsigned char *)data, 8, 8, 0, 0, 0, 0, GL_REPEAT);
    tr.identityLightImage = image;
    image->registrationSequence = -1;

    image = R_CreateImage("*scratch", (unsigned char *)data, DEFAULT_SIZE, DEFAULT_SIZE, 0, 1, 0, 0, GL_CLAMP);
    tr.scratchImage = image;
    image->registrationSequence = -1;

    R_CreateDlightImage();
    R_CreateFogImage();
}

/* ---- color mappings ------------------------------------------------------------ */

int r_mapLightShift;

void __cdecl R_SetColorMappings(void)
{
    int i, j;
    float g;
    int inf;
    int shift;

    /* setup the overbright lighting */
    tr.overbrightBits = r_overBrightBits ? r_overBrightBits->integer : 0;
    if (!glConfig.deviceSupportsGamma)
        tr.overbrightBits = 0;   /* need hardware gamma for overbright */

    /* never overbright in windowed mode */
    if (!glConfig.isFullscreen)
        tr.overbrightBits = 0;

    /* allow 2 overbright bits in 24 bit, but only 1 in 16 bit */
    if (glConfig.colorBits > 16) {
        if (tr.overbrightBits > 2)
            tr.overbrightBits = 2;
    } else {
        if (tr.overbrightBits > 1)
            tr.overbrightBits = 1;
    }
    if (tr.overbrightBits < 0)
        tr.overbrightBits = 0;

    /* The shift for the map's baked lighting (lightmaps, vertex colours, the
     * light grid) and for the sphere-lit models. Alice shifts by the overbright
     * bits alone and registers r_mapOverBrightBits without reading it. FAKK2
     * shifts by r_mapOverBrightBits - r_overBrightBits, with r_mapOverBrightBits
     * 2 by default, so a window (no overbright) still gets the lighting x4 that
     * fullscreen gets from the shift and the gamma ramp together. A positive
     * r_mapOverBrightBits picks FAKK2's rule in either game (ref: 9c4a17e3). */
    if (r_mapOverBrightBits && r_mapOverBrightBits->integer > 0) {
        r_mapLightShift = r_mapOverBrightBits->integer - tr.overbrightBits;
        if (r_mapLightShift < 0)
            r_mapLightShift = 0;
    } else {
        r_mapLightShift = tr.overbrightBits;
    }

    tr.identityLight = (float)(1.0 / (1 << tr.overbrightBits));
    tr.identityLightByte = (int)((double)tr.identityLight * 255.0);

    if (r_intensity && r_intensity->value <= 1)
        ri.Cvar_Set("r_intensity", "1");

    if (r_gamma) {
        if (r_gamma->value < 0.5f)
            ri.Cvar_Set("r_gamma", "0.5");
        else if (r_gamma->value > 3.0f)
            ri.Cvar_Set("r_gamma", "3.0");
    }

    {
        /* the original loads 1.2 as a double and stores it as a float */
        double gamma = r_gamma ? r_gamma->value : 1.2;
        g = (float)gamma;
    }

    /* Alice: whether R_LightScaleTexture has anything to do */
    if ((!glConfig.deviceSupportsGamma && g != 1) || (r_intensity && r_intensity->value != 1))
        tr.lightScaleImages = 1;
    else
        tr.lightScaleImages = 0;

    shift = tr.overbrightBits;

    for (i = 0; i < 256; i++) {
        if (g == 1)
            inf = i;
        else
            inf = (int)(255.0 * pow(i / 255.0, 1.0 / g) + 0.5);
        inf <<= shift & 31;
        if (inf < 0)
            inf = 0;
        if (inf > 255)
            inf = 255;
        s_gammatable[i] = (unsigned char)inf;
    }

    for (i = 0; i < 256; i++) {
        float intensity = r_intensity ? r_intensity->value : 1.0f;
        j = (int)((double)i * intensity);
        if (j > 255)
            j = 255;
        s_intensitytable[i] = (unsigned char)j;
    }

    if (glConfig.deviceSupportsGamma)
        GLimp_SetGamma(s_gammatable, s_gammatable, s_gammatable);
}

void __cdecl R_InitImages(void)
{
    memset(hashTable, 0, sizeof(hashTable));
    memset(tr.images, 0, sizeof(tr.images));
    tr.numImages = 0;

    /* build brightness translation tables */
    R_SetColorMappings();

    /* create default texture and white texture */
    R_CreateBuiltinImages();
}

/* ---- freeing ------------------------------------------------------------------- */

void __cdecl R_DeleteImageFromHash(image_t *image)
{
    long hash = generateHashValue(image->imgName);
    image_t *prev = NULL, *it;

    for (it = hashTable[hash]; it; prev = it, it = ((image_t *)(it->next))) {
        if (it == image) {
            if (prev)
                prev->next = it->next;
            else
                hashTable[hash] = ((image_t *)(it->next));
            return;
        }
    }
}

void __cdecl R_FreeImage(image_t *image)
{
    if (image->texnum)
        qglDeleteTextures(1, &image->texnum);
    R_DeleteImageFromHash(image);
    memset(image, 0, sizeof(*image));
}

void __cdecl R_DeleteTextures(void)
{
    int i;

    for (i = 0; i < tr.numImages; i++) {
        image_t *image = &IMAGES[i];
        if (image->texnum)
            qglDeleteTextures(1, &image->texnum);
        R_DeleteImageFromHash(image);
        memset(image, 0, sizeof(*image));
    }
    memset(tr.images, 0, sizeof(tr.images));
    glState.currentTextures[0] = 0;
    glState.currentTextures[1] = 0;
    tr.numImages = 0;
    if (qglBindTexture) {
        if (qglActiveTextureARB) {
            GL_SelectTexture(1);
            qglBindTexture(GL_TEXTURE_2D, 0);
            GL_SelectTexture(0);
            qglBindTexture(GL_TEXTURE_2D, 0);
        } else {
            qglBindTexture(GL_TEXTURE_2D, 0);
        }
    }
}

/* Alice: frees the images not used since the registration began. */
void __cdecl R_FreeUnusedImages(void)
{
    int i;

    for (i = 0; i < tr.numImages; i++) {
        image_t *image = &IMAGES[i];
        if (image->imgName[0] && image->registrationSequence != r_sequencenumber && image->registrationSequence != -1) {
            if (image->texnum)
                qglDeleteTextures(1, &image->texnum);
            R_DeleteImageFromHash(image);
            memset(image, 0, sizeof(*image));
        }
    }
}

/* ---- skins ----------------------------------------------------------------------- */

/* This is unfortunate, but the skin files aren't compatible with our normal
 * parsing rules. */
static const char *CommaParse(char **data_p)
{
    int c = 0, len;
    char *data;
    static char com_token[MAX_TOKEN_CHARS];

    data = *data_p;
    len = 0;
    com_token[0] = 0;

    /* make sure incoming data is valid */
    if (!data) {
        *data_p = NULL;
        return com_token;
    }

    while (1) {
        /* skip whitespace */
        while ((c = *data) <= ' ') {
            if (!c)
                break;
            data++;
        }

        c = *data;

        /* skip double slash comments */
        if (c == '/' && data[1] == '/') {
            while (*data && *data != '\n')
                data++;
        }
        /* skip block comments */
        else if (c == '/' && data[1] == '*') {
            while (*data && (*data != '*' || data[1] != '/'))
                data++;
            if (*data)
                data += 2;
        } else {
            break;
        }
    }

    if (c == 0)
        return "";

    /* handle quoted strings */
    if (c == '\"') {
        data++;
        while (1) {
            c = *data++;
            if (c == '\"' || !c) {
                com_token[len] = 0;
                *data_p = data;
                return com_token;
            }
            if (len < MAX_TOKEN_CHARS) {
                com_token[len] = (char)c;
                len++;
            }
        }
    }

    /* parse a regular word */
    do {
        if (len < MAX_TOKEN_CHARS) {
            com_token[len] = (char)c;
            len++;
        }
        data++;
        c = *data;
    } while (c > 32 && c != ',');

    if (len == MAX_TOKEN_CHARS)
        len = 0;
    com_token[len] = 0;

    *data_p = data;
    return com_token;
}

int __cdecl RE_RegisterSkin(const char *name)
{
    int hSkin;
    imgSkin_t *skin;
    imgSkinSurface_t *surf;
    char *text, *text_p;
    const char *token;
    char surfName[MAX_QPATH];

    if (!name || !name[0]) {
        Com_Printf("Empty name passed to RE_RegisterSkin\n");
        return 0;
    }

    if (strlen(name) >= MAX_QPATH) {
        Com_Printf("Skin name exceeds MAX_QPATH\n");
        return 0;
    }

    /* see if the skin is already loaded (Alice: case sensitive) */
    for (hSkin = 1; hSkin < tr.numSkins; hSkin++) {
        skin = SKINS[hSkin];
        if (!strcmp(skin->name, name)) {
            if (skin->numSurfaces == 0)
                return 0;   /* default skin */
            return hSkin;
        }
    }

    /* allocate a new skin */
    if (tr.numSkins == MAX_SKINS) {
        ri.Printf(PRINT_WARNING, "WARNING: RE_RegisterSkin( '%s' ) MAX_SKINS hit\n", name);
        return 0;
    }
    tr.numSkins++;
    skin = ri.Hunk_Alloc(sizeof(imgSkin_t));
    SKINS[hSkin] = skin;
    Q_strncpyz(skin->name, name, sizeof(skin->name));
    skin->numSurfaces = 0;

    /* make sure the render thread is stopped */
    R_SyncRenderThread();

    /* if not a .skin file, load as a single shader */
    if (strcmp(name + strlen(name) - 5, ".skin")) {
        skin->numSurfaces = 1;
        skin->surfaces[0] = ri.Hunk_Alloc(sizeof(skin->surfaces[0]));   /* sic: the pointer's size */
        skin->surfaces[0]->shader = R_FindShader(name, LIGHTMAP_NONE, 1, 1, 1);
        GLimp_Suspend();
        return hSkin;
    }

    /* load and parse the skin file */
    ri.FS_ReadFile(name, (void **)&text);
    if (!text) {
        GLimp_Suspend();
        return 0;
    }

    text_p = text;
    while (text_p && *text_p) {
        /* get surface name */
        token = CommaParse(&text_p);
        Q_strncpyz(surfName, token, sizeof(surfName));

        if (!token[0])
            break;
        /* lowercase the surface name so skin compares are faster */
        Q_strlwr(surfName);

        if (*text_p == ',')
            text_p++;

        if (strstr(token, "tag_"))
            continue;

        /* parse the shader name */
        token = CommaParse(&text_p);

        surf = skin->surfaces[skin->numSurfaces] = ri.Hunk_Alloc(sizeof(*skin->surfaces[0]));
        Q_strncpyz(surf->name, surfName, sizeof(surf->name));
        surf->shader = R_FindShader(token, LIGHTMAP_NONE, 1, 1, 1);
        skin->numSurfaces++;
    }

    ri.FS_FreeFile(text);

    /* never let a skin have 0 shaders */
    if (skin->numSurfaces == 0) {
        GLimp_Suspend();
        return 0;   /* use default skin */
    }

    GLimp_Suspend();
    return hSkin;
}

void __cdecl R_InitSkins(void)
{
    imgSkin_t *skin;

    tr.numSkins = 1;

    /* make the default skin have all default shaders */
    skin = SKINS[0] = ri.Hunk_Alloc(sizeof(imgSkin_t));
    Q_strncpyz(skin->name, "<default skin>", sizeof(skin->name));
    skin->numSurfaces = 1;
    skin->surfaces[0] = ri.Hunk_Alloc(sizeof(*skin->surfaces[0]));
    skin->surfaces[0]->shader = ((void *)(tr.defaultShader));
}

skin_t *__cdecl R_GetSkinByHandle(int hSkin)
{
    if (hSkin < 1 || hSkin >= tr.numSkins)
        return (skin_t *)SKINS[0];
    return (skin_t *)SKINS[hSkin];
}

void __cdecl R_SkinList_f(void)
{
    int i, j;
    imgSkin_t *skin;

    ri.Printf(PRINT_ALL, "------------------\n");

    for (i = 0; i < tr.numSkins; i++) {
        skin = SKINS[i];

        ri.Printf(PRINT_ALL, "%3i:%s\n", i, skin->name);
        for (j = 0; j < skin->numSurfaces; j++)
            ri.Printf(PRINT_ALL, "       %s = %s\n", skin->surfaces[j]->name, (const char *)skin->surfaces[j]->shader);
    }
    ri.Printf(PRINT_ALL, "------------------\n");
}

/* Alice: drops a loaded image so the next lookup reads the file again. */
image_t *__cdecl R_RefreshImageFile(const char *name, int mipmap, int allowPicmip, int force32bit, int glWrapClampMode)
{
    char localName[MAX_QPATH];
    image_t *image;
    long hash;

    if (!name)
        return NULL;

    strncpy(localName, name, MAX_QPATH);

    hash = generateHashValue(name);
    for (image = hashTable[hash]; image; image = ((image_t *)(image->next))) {
        if (!strcmp(name, image->imgName)) {
            if (image->texnum)
                qglDeleteTextures(1, &image->texnum);
            R_DeleteImageFromHash(image);
            memset(image, 0, sizeof(*image));
            break;
        }
    }

    return R_FindImageFile(localName, mipmap, allowPicmip, force32bit, glWrapClampMode);
}
