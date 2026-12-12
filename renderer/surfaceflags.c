/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

#include <stdint.h>

#include "../qcommon/q_shared.h"
#include "../qcommon/surfaceflags.h"

/* Same layout as the Quake 3 infoParm_t: 16 bytes per record. */
typedef struct {
    const char *name;
    uint32_t clearSolid;     /* clear CONTENTS_SOLID (bit 0) from the contents */
    uint32_t surfaceFlags;   /* SURF_* */
    uint32_t contents;       /* CONTENTS_* */
} infoParm_t;

infoParm_t infoParms[] = {
    { "water",       1, 0,                 CONTENTS_WATER },
    { "slime",       1, 0,                 CONTENTS_SLIME },
    { "lava",        1, 0,                 CONTENTS_LAVA },
    { "playerclip",  1, 0,                 CONTENTS_PLAYERCLIP },
    { "monsterclip", 1, 0,                 CONTENTS_MONSTERCLIP },
    { "cameraclip",  1, 0,                 CONTENTS_CAMERACLIP },
    { "weaponclip",  1, 0,                 CONTENTS_WEAPONCLIP },
    { "nodrop",      1, 0,                 CONTENTS_NODROP },
    { "nonsolid",    1, SURF_NONSOLID,     0 },
    { "origin",      1, 0,                 CONTENTS_ORIGIN },
    { "trans",       0, 0,                 CONTENTS_TRANSLUCENT },
    { "detail",      0, 0,                 CONTENTS_DETAIL },
    { "structural",  0, 0,                 CONTENTS_STRUCTURAL },
    { "areaportal",  1, 0,                 CONTENTS_AREAPORTAL },
    { "fog",         1, 0,                 CONTENTS_FOG },
    { "sky",         0, SURF_SKY,          0 },
    { "alphashadow", 0, SURF_ALPHASHADOW,  0 },
    { "slick",       0, SURF_SLICK,        0 },
    { "noimpact",    0, SURF_NOIMPACT,     0 },
    { "nomarks",     0, SURF_NOMARKS,      0 },
    { "ladder",      0, SURF_LADDER,       0 },
    { "nodamage",    0, SURF_NODAMAGE,     0 },
    { "nosteps",     0, SURF_NOSTEPS,      0 },
    { "wood",        0, SURF_TYPE_WOOD,    0 },
    { "metal",       0, SURF_TYPE_METAL,   0 },
    { "rock",        0, SURF_TYPE_ROCK,    0 },
    { "dirt",        0, SURF_TYPE_DIRT,    0 },
    { "grill",       0, SURF_TYPE_GRILL,   0 },
    { "organic",     0, SURF_TYPE_ORGANIC, 0 },
    { "squishy",     0, SURF_TYPE_SQUISHY, 0 },
    { "slide",       0, SURF_SLIDE,        0 },
    { "nodraw",      0, SURF_NODRAW,       0 },
    { "castshadow",  0, SURF_CASTSHADOW,   0 },
    { "nolightmap",  0, SURF_NOLIGHTMAP,   0 },
    { "nodlight",    0, SURF_NODLIGHT,     0 },
    { "hint",        0, SURF_HINT,         0 }
};

void __cdecl ParseSurfaceParm(const char *name, uint32_t *surfaceFlags, uint32_t *contents)
{
    unsigned int i;
    for (i = 0; i < sizeof(infoParms) / sizeof(infoParms[0]); ++i) {
        const infoParm_t *parm = &infoParms[i];
        if (Q_stricmp(name, parm->name) == 0) {
            *surfaceFlags |= parm->surfaceFlags;
            *contents |= parm->contents;
            if (parm->clearSolid)
                *contents &= ~(uint32_t)CONTENTS_SOLID;
            return;
        }
    }
}
