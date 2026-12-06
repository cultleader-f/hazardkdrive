/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <new>
#include "str.h"

extern "C" {
#include "tr_local.h"
#include "tr_public.h"
}

/* RAND_MAX, and the original's folded constants M_PI / 180 and M_PI / 2 */
#define GHOST_RAND_MAX 32767.0
#define GHOST_DEG2RAD 0.017453292519943295
#define GHOST_HALF_PI 1.5707963267948966

/* the float overloads of the original's <math.h>: (float)f((double)x) */
static inline float cos_float(float x) { return (float)cos((double)x); }
static inline float sin_float(float x) { return (float)sin((double)x); }

/* ---- Vector --------------------------------------------------------------- */

class Vector
{
public:
    float x, y, z;

    Vector() : x(0), y(0), z(0) {}
    Vector(float ix, float iy, float iz) : x(ix), y(iy), z(iz) {}

    float& operator[](int index) { return (&x)[index]; }

    /* The squares are summed in double; the sum is rounded to float before
     * the square root, as in the original. */
    float length() const
    {
        float sum = (float)((double)x * x + (double)y * y + (double)z * z);
        return (float)sqrt((double)sum);
    }

    float normalize()
    {
        float len = length();
        if (len != 0) {
            float ilength = (float)(1.0 / len);
            x *= ilength;
            y *= ilength;
            z *= ilength;
        }
        return len;
    }

    Vector& operator+=(const Vector& a)
    {
        x += a.x;
        y += a.y;
        z += a.z;
        return *this;
    }

    Vector& operator*=(float f)
    {
        x *= f;
        y *= f;
        z *= f;
        return *this;
    }
};

static inline Vector operator+(const Vector& a, const Vector& b) { return Vector(a.x + b.x, a.y + b.y, a.z + b.z); }
static inline Vector operator-(const Vector& a, const Vector& b) { return Vector(a.x - b.x, a.y - b.y, a.z - b.z); }
static inline Vector operator*(const Vector& a, float f) { return Vector(a.x * f, a.y * f, a.z * f); }

/* ---- Container ------------------------------------------------------------ */

/* FAKK2's 1-based pointer list. Only the members the ghost code uses. */
template <class Type> class Container
{
private:
    Type *objlist;
    int numobjects;
    int maxobjects;

public:
    Container() : objlist(NULL), numobjects(0), maxobjects(0) {}
    ~Container() { FreeObjectList(); }

    void FreeObjectList()
    {
        if (objlist) {
            delete[] objlist;
        }
        objlist = NULL;
        numobjects = 0;
        maxobjects = 0;
    }

    int NumObjects() const { return numobjects; }

    void Resize(int maxelements)
    {
        Type *temp;
        int i;

        if (maxelements <= 0) {
            FreeObjectList();
            return;
        }

        if (!objlist) {
            maxobjects = maxelements;
            objlist = new Type[maxobjects];
            return;
        }

        temp = objlist;
        maxobjects = maxelements;
        if (maxobjects < numobjects) {
            maxobjects = numobjects;
        }

        objlist = new Type[maxobjects];
        for (i = 0; i < numobjects; i++) {
            objlist[i] = temp[i];
        }
        delete[] temp;
    }

    int AddObject(const Type& obj)
    {
        if (!objlist) {
            Resize(10);
        }
        if (numobjects == maxobjects) {
            Resize(maxobjects * 2);
        }
        objlist[numobjects] = obj;
        numobjects++;
        return numobjects;
    }

    Type& ObjectAt(int index) const
    {
        if (index <= 0 || index > numobjects) {
            Com_Error(ERR_DROP, "Container::ObjectAt : index out of range");
        }
        return objlist[index - 1];
    }

    void RemoveObjectAt(int index)
    {
        int i;

        if (!objlist) {
            ri.Printf(PRINT_WARNING, "Container::RemoveObjectAt : Empty list\n");
            return;
        }

        if (index <= 0 || index > numobjects) {
            ri.Error(ERR_DROP, "Container::RemoveObjectAt : index out of range");
            return;
        }

        numobjects--;
        for (i = index - 1; i < numobjects; i++) {
            objlist[i] = objlist[i + 1];
        }
    }
};

/* ---- random helpers ------------------------------------------------------- */

/* min + (max - min) * rand() / RAND_MAX, with the difference and the product
 * kept in double and only the result rounded. */
float RandomizeRange(float min, float max)
{
    double r = (double)rand() / GHOST_RAND_MAX;
    return (float)(((double)max - (double)min) * r + (double)min);
}

/* ---- Particle ------------------------------------------------------------- */

class Particle
{
private:
    float m_startTime;           /* 0x00 */
    float m_dieTime;             /* 0x04 */
    Vector m_velocity;           /* 0x08 */
    Vector m_acceleration;       /* 0x14 */
    Vector m_perp;               /* 0x20 */
    qboolean m_wavy;             /* 0x2c */
    float m_wavyDist;            /* 0x30 */
    float m_wavyOffset;          /* 0x34 */
    int m_srcColor;              /* 0x38 */
    int m_dstColor;              /* 0x3c */
    int m_deltaR;                /* 0x40 */
    int m_deltaG;                /* 0x44 */
    int m_deltaB;                /* 0x48 */
    int m_srcR;                  /* 0x4c */
    int m_srcG;                  /* 0x50 */
    int m_srcB;                  /* 0x54 */
    int m_dstR;                  /* 0x58 */
    int m_dstG;                  /* 0x5c */
    int m_dstB;                  /* 0x60 */
    float m_colorRate;           /* 0x64 */
    Vector m_realposition;       /* 0x68 */
    float m_life;                /* 0x74 */
    float m_maxspeed;            /* 0x78 */
    qboolean m_swarm;            /* 0x7c */
    int m_swarmfrequency;        /* 0x80 */
    int m_swarmdelta;            /* 0x84 */
    Vector m_parentOrigin;       /* 0x88 */

public:
    Vector m_position;           /* 0x94 */
    int m_color;                 /* 0xa0 */

    Particle(Vector pos, Vector vel, Vector acc, int srcColor, int dstColor, float colorRate, qboolean wavy,
             float wavyDist, float currentTime, float dieTime, float maxspeed, Vector parentOrg, qboolean swarm,
             int freq, int delta);

    void Update(float currentTime);
    float GetDieTime() const { return m_dieTime; }
};

extern int frameTime;
extern int lastTime;

Particle::Particle(Vector pos, Vector vel, Vector acc, int srcColor, int dstColor, float colorRate, qboolean wavy,
                   float wavyDist, float currentTime, float dieTime, float maxspeed, Vector parentOrg,
                   qboolean swarm, int freq, int delta)
{
    Vector tempvec;
    double c, s;

    m_position = pos;
    m_realposition = pos;
    m_velocity = vel;
    m_acceleration = acc;

    m_srcColor = srcColor;
    m_dstColor = dstColor;
    m_color = srcColor;
    m_colorRate = colorRate;

    m_wavy = wavy;
    m_wavyDist = wavyDist;
    m_wavyOffset = RandomizeRange(-wavyDist, wavyDist);

    m_swarm = swarm;
    m_swarmfrequency = freq;
    m_swarmdelta = delta;

    m_startTime = currentTime;
    m_dieTime = dieTime;
    m_life = dieTime - currentTime;

    m_maxspeed = maxspeed;
    m_parentOrigin = parentOrg;

    tempvec = m_velocity;
    tempvec.normalize();

    /* the velocity turned by 90 degrees; cos and sin stay double */
    c = cos(GHOST_HALF_PI);
    s = sin(GHOST_HALF_PI);
    m_perp.x = (float)(tempvec.x * c - tempvec.y * s);
    m_perp.y = (float)(tempvec.x * s + tempvec.y * c);

    m_srcR = m_srcColor & 0xff;
    m_srcG = (m_srcColor >> 8) & 0xff;
    m_srcB = (m_srcColor >> 16) & 0xff;

    m_dstR = m_dstColor & 0xff;
    m_dstG = (m_dstColor >> 8) & 0xff;
    m_dstB = (m_dstColor >> 16) & 0xff;

    m_deltaR = m_dstR - m_srcR;
    m_deltaG = m_dstG - m_srcG;
    m_deltaB = m_dstB - m_srcB;
}

/* crandom(): 2 * (random() - 0.5), kept in double (the original doubles it
 * with an addition) */
static inline double ghost_crandom(void)
{
    double r = (double)(rand() & 0x7fff) / GHOST_RAND_MAX - 0.5;
    return r + r;
}

void Particle::Update(float currentTime)
{
    float ftime, time2, rest, factor, wave;
    float swarmdelta;
    int r, g, b;

    ftime = (float)(frameTime / 1000.0);
    time2 = (float)((double)ftime * ftime * 0.5);

    if (m_swarm) {
        if (!(rand() % m_swarmfrequency)) {
            m_velocity[0] = (float)(ghost_crandom() * m_maxspeed);
            m_velocity[1] = (float)(ghost_crandom() * m_maxspeed);
            m_velocity[2] = (float)(ghost_crandom() * m_maxspeed);
        }

        swarmdelta = (float)m_swarmdelta;
        if (m_parentOrigin[0] > m_position[0]) {
            m_velocity[0] += swarmdelta;
        } else {
            m_velocity[0] -= swarmdelta;
        }
        if (m_parentOrigin[1] > m_position[1]) {
            m_velocity[1] += swarmdelta;
        } else {
            m_velocity[1] -= swarmdelta;
        }
        if (m_parentOrigin[2] > m_position[2]) {
            m_velocity[2] += swarmdelta;
        } else {
            m_velocity[2] -= swarmdelta;
        }
    }

    m_position = m_realposition;
    m_position = m_position + m_velocity * ftime + m_acceleration * time2;
    m_velocity = m_velocity + m_acceleration * ftime;
    m_realposition = m_position;

    if (m_wavy) {
        wave = sin_float(currentTime + m_wavyOffset);
        wave = (float)(wave * ((double)m_wavyDist + m_wavyOffset));
        m_position += m_perp * wave;
    }

    /* the colour moves from the source colour towards the destination */
    rest = m_dieTime - currentTime;
    factor = (float)(1.0 - rest / (double)m_life);
    b = (int)((double)m_deltaB * factor + m_srcB);
    g = (int)((double)m_deltaG * factor + m_srcG);
    r = (int)((double)m_deltaR * factor + m_srcR);
    m_color = (((b & 0xff) << 8 | (g & 0xff)) << 8) | (r & 0xff);
}

/* ---- ParticleEmitter ------------------------------------------------------ */

class ParticleEmitter
{
private:
    float m_time;                       /* 0x00: never set */
    float m_lasttime;                   /* 0x04 */
    Vector m_position;                  /* 0x08 */
    int m_srcColor;                     /* 0x14 */
    int m_dstColor;                     /* 0x18 */
    float m_minColorRate;               /* 0x1c */
    float m_maxColorRate;               /* 0x20 */
    float m_minRate;                    /* 0x24 */
    float m_maxRate;                    /* 0x28 */
    float m_minLife;                    /* 0x2c */
    float m_maxLife;                    /* 0x30 */
    float m_angle;                      /* 0x34 */
    float m_angleVar;                   /* 0x38 */
    float m_minSpeed;                   /* 0x3c */
    float m_maxSpeed;                   /* 0x40 */
    float m_accAngle;                   /* 0x44 */
    float m_accAngleVar;                /* 0x48 */
    float m_minAccSpeed;                /* 0x4c */
    float m_maxAccSpeed;                /* 0x50 */
    float m_minWavyDist;                /* 0x54 */
    float m_maxWavyDist;                /* 0x58 */
    qboolean m_wavy;                    /* 0x5c */
    qboolean m_gravityWell;             /* 0x60 */
    float m_gravityWellStrength;        /* 0x64 */
    qboolean m_particles;               /* 0x68 */
    Vector m_gravityEffectVector;       /* 0x6c */
    qboolean m_ballLightning;           /* 0x78 */
    int m_minBallLightningRadius;       /* 0x7c */
    int m_maxBallLightningRadius;       /* 0x80 */
    float m_lightningVar;               /* 0x84 */
    int m_lightningSubdivisions;        /* 0x88 */
    qboolean m_swarm;                   /* 0x8c */
    int m_swarmfrequency;               /* 0x90 */
    int m_swarmdelta;                   /* 0x94 */
    int m_maxspeed;                     /* 0x98: never set */

public:
    Container<Particle *> particleList; /* 0x9c */

    ParticleEmitter();

    void Load(char **buf_p);
    void Emit(float currentTime);

    Vector GetPosition() const { return m_position; }
    Vector GetVelocity();
    Vector GetAcceleration();
    int GetSrcColor() const { return m_srcColor; }
    float GetRate() { return RandomizeRange(m_minRate, m_maxRate); }
    float GetColorRate() { return RandomizeRange(m_minColorRate, m_maxColorRate); }
    float GetWavyDistance() { return RandomizeRange(m_minWavyDist, m_maxWavyDist); }
    float GetDieTime(float currentTime) { return RandomizeRange(m_minLife, m_maxLife) + currentTime; }
    int GetBallLightningRadius()
    {
        return (int)RandomizeRange((float)m_minBallLightningRadius, (float)m_maxBallLightningRadius);
    }
    float GetLightningVar() const { return m_lightningVar; }
    int GetLightningSubdivisions() const { return m_lightningSubdivisions; }
    qboolean IsGravityWell() const { return m_gravityWell; }
    qboolean IsParticles() const { return m_particles; }
    qboolean IsBallLightning() const { return m_ballLightning; }

private:
    /* min + ((rand() - RAND_MAX / 2) / RAND_MAX) * max; the fraction is
     * rounded to float first */
    static float RandomizeAngle(float min, float max)
    {
        float r = (float)((double)(rand() - 16383) / GHOST_RAND_MAX);
        return (float)((double)r * max + min);
    }

    /* (cos, -sin, 0) of an angle in degrees; the radians stay double */
    static Vector CalculateDirection(float value)
    {
        double deg = value * GHOST_DEG2RAD;
        return Vector((float)cos(deg), (float)-sin(deg), 0);
    }
};

ParticleEmitter::ParticleEmitter()
{
    m_lasttime = (float)(tr.refdef.time / 1000.0);
}

Vector ParticleEmitter::GetVelocity()
{
    Vector v;
    float angle, speed;

    angle = RandomizeAngle(m_angle, m_angleVar);
    v = CalculateDirection(angle);
    speed = RandomizeRange(m_minSpeed, m_maxSpeed);
    v *= speed;
    return v;
}

/* Alice uses the acceleration speeds here (openmohaa uses the velocity ones)
 * and adds the gravity vector after scaling. */
Vector ParticleEmitter::GetAcceleration()
{
    Vector v;
    float angle, speed;

    angle = RandomizeAngle(m_accAngle, m_accAngleVar);
    v = CalculateDirection(angle);
    speed = RandomizeRange(m_minAccSpeed, m_maxAccSpeed);
    v = v * speed + m_gravityEffectVector;
    return v;
}

void ParticleEmitter::Emit(float currentTime)
{
    float rate, delta;

    rate = GetRate();
    delta = currentTime - m_lasttime;

    if (!rate) {
        m_lasttime = currentTime;
        return;
    }

    for (; delta > rate; delta -= rate) {
        Particle *p = NULL;
        /* The original allocates first and only then evaluates the
         * constructor arguments, right to left; NULL skips them. */
        void *memory = operator new(sizeof(Particle));
        if (memory) {
            float dieTime = GetDieTime(currentTime);
            float wavyDist = GetWavyDistance();
            float colorRate = GetColorRate();
            Vector acc = GetAcceleration();
            Vector vel = GetVelocity();
            p = new (memory) Particle(m_position, vel, acc, m_srcColor, m_dstColor, colorRate, m_wavy, wavyDist,
                                      currentTime, dieTime, m_maxSpeed, m_position, m_swarm, m_swarmfrequency,
                                      m_swarmdelta);
        }
        particleList.AddObject(p);
        m_lasttime = currentTime;
    }
}

/* Integers are read with atoi and converted; flags become 0 or 1. */
void ParticleEmitter::Load(char **buf_p)
{
    m_position[0] = (float)atoi(COM_ParseExt(buf_p, qtrue));
    m_position[1] = (float)atoi(COM_ParseExt(buf_p, qtrue));
    m_position[2] = (float)atoi(COM_ParseExt(buf_p, qtrue));

    m_srcColor = atoi(COM_ParseExt(buf_p, qtrue));
    m_dstColor = atoi(COM_ParseExt(buf_p, qtrue));
    m_minColorRate = (float)atoi(COM_ParseExt(buf_p, qtrue));
    m_maxColorRate = (float)atoi(COM_ParseExt(buf_p, qtrue));

    m_minRate = (float)atof(COM_ParseExt(buf_p, qtrue));
    m_maxRate = (float)atof(COM_ParseExt(buf_p, qtrue));
    m_minLife = (float)atoi(COM_ParseExt(buf_p, qtrue));
    m_maxLife = (float)atoi(COM_ParseExt(buf_p, qtrue));

    m_angle = (float)atoi(COM_ParseExt(buf_p, qtrue));
    m_angleVar = (float)atoi(COM_ParseExt(buf_p, qtrue));
    m_accAngle = (float)atoi(COM_ParseExt(buf_p, qtrue));
    m_accAngleVar = (float)atoi(COM_ParseExt(buf_p, qtrue));

    m_minSpeed = (float)atof(COM_ParseExt(buf_p, qtrue));
    m_maxSpeed = (float)atof(COM_ParseExt(buf_p, qtrue));
    m_minAccSpeed = (float)atof(COM_ParseExt(buf_p, qtrue));
    m_maxAccSpeed = (float)atof(COM_ParseExt(buf_p, qtrue));

    m_minWavyDist = (float)atof(COM_ParseExt(buf_p, qtrue));
    m_maxWavyDist = (float)atof(COM_ParseExt(buf_p, qtrue));
    m_wavy = (qboolean)(atoi(COM_ParseExt(buf_p, qtrue)) != 0);

    m_particles = (qboolean)(atoi(COM_ParseExt(buf_p, qtrue)) != 0);

    m_gravityWell = (qboolean)(atoi(COM_ParseExt(buf_p, qtrue)) != 0);
    m_gravityWellStrength = (float)atof(COM_ParseExt(buf_p, qtrue));

    m_ballLightning = (qboolean)(atoi(COM_ParseExt(buf_p, qtrue)) != 0);
    m_minBallLightningRadius = (int)atof(COM_ParseExt(buf_p, qtrue));
    m_maxBallLightningRadius = (int)atof(COM_ParseExt(buf_p, qtrue));
    m_lightningVar = (float)atof(COM_ParseExt(buf_p, qtrue));
    m_lightningSubdivisions = (int)atof(COM_ParseExt(buf_p, qtrue));

    m_swarm = (qboolean)(atoi(COM_ParseExt(buf_p, qtrue)) != 0);
    m_swarmfrequency = atoi(COM_ParseExt(buf_p, qtrue));
    m_swarmdelta = atoi(COM_ParseExt(buf_p, qtrue));
}

/* ---- GhostTexture --------------------------------------------------------- */

typedef unsigned int outcode;

class GhostTexture
{
public:
    Container<ParticleEmitter *> m_emitterList;  /* 0x00 */
    int m_width;                                 /* 0x0c */
    int m_height;                                /* 0x10 */
    image_t *m_image;                            /* 0x14 */
    unsigned int *m_texture;                     /* 0x18 */
    str m_name;                                  /* 0x1c */
    qboolean m_isburn;                           /* 0x20 */
    qboolean m_isfade;                           /* 0x24 */
    int m_faderate;                              /* 0x28 */
    int m_burnrate;                              /* 0x2c */

    GhostTexture() : m_image(NULL), m_texture(NULL) {}

    void Update();
    void Burn();

private:
    void SetTexel(int x, int y, unsigned int color) { m_texture[x + m_width * y] = color; }
    static outcode ComputeOutCode(int x, int y, int xmin, int xmax, int ymin, int ymax);
    void ClipAndDrawLine(Vector p0, Vector p1, int color);
    static Vector RotateVector(Vector v, float angle);
    void GenerateLightning(Vector p1, Vector p2, int color, float angleVar, int numSubdivisions,
                           int maxSubdivisions);
};

/* Fade lowers every channel by the fade rate; burn averages each texel with
 * its left, right and lower neighbours (in place, so the left one is already
 * new) and lowers that by the burn rate. Channels are clamped at 0 and the
 * texels on the border are cleared. */
void GhostTexture::Burn()
{
    int x, y, r, g, b;
    unsigned int *line, *below, pixel;

    if (m_isfade) {
        for (y = 1; y < m_height - 1; y++) {
            line = &m_texture[m_width * y];
            for (x = 1; x < m_width - 1; x++) {
                r = (int)(line[x] & 0xff) - m_faderate;
                g = (int)((line[x] >> 8) & 0xff) - m_faderate;
                b = (int)((line[x] >> 16) & 0xff) - m_faderate;
                if (r < 0) {
                    r = 0;
                }
                if (g < 0) {
                    g = 0;
                }
                if (b < 0) {
                    b = 0;
                }
                line[x] = ((unsigned int)(b & 0xff) << 16) | ((unsigned int)(g & 0xff) << 8) | (unsigned int)(r & 0xff);
            }
        }
    } else if (m_isburn) {
        for (y = 1; y < m_height - 1; y++) {
            line = &m_texture[m_width * y];
            for (x = 1; x < m_width - 1; x++) {
                below = &line[m_width + x];
                r = (int)(((line[x - 1] & 0xff) + (line[x + 1] & 0xff) + (*below & 0xff) + (line[x] & 0xff)) >> 2)
                  - m_burnrate;
                g = (int)((((line[x - 1] >> 8) & 0xff) + ((line[x] >> 8) & 0xff) + ((line[x + 1] >> 8) & 0xff)
                           + ((*below >> 8) & 0xff)) >> 2)
                  - m_burnrate;
                b = (int)((((line[x - 1] >> 16) & 0xff) + ((line[x] >> 16) & 0xff) + ((line[x + 1] >> 16) & 0xff)
                           + ((*below >> 16) & 0xff)) >> 2)
                  - m_burnrate;
                if (r < 0) {
                    r = 0;
                }
                if (g < 0) {
                    g = 0;
                }
                if (b < 0) {
                    b = 0;
                }
                pixel = ((unsigned int)(b & 0xff) << 16) | ((unsigned int)(g & 0xff) << 8) | (unsigned int)(r & 0xff);
                if ((int)pixel > 0) {
                    line[x] = pixel;
                }
            }
        }
    }

    line = m_texture;
    for (x = 0; x < m_width; x++) {
        line[x] = 0;
    }
    for (y = 0; y < m_height; y++) {
        line[m_width * y] = 0;
        line[m_width * (y + 1) - 1] = 0;
    }
    line = &m_texture[m_width * (m_height - 1)];
    for (x = 0; x < m_width; x++) {
        line[x] = 0;
    }
}

outcode GhostTexture::ComputeOutCode(int x, int y, int xmin, int xmax, int ymin, int ymax)
{
    outcode code = 0;

    if (y > ymax) {
        code = 1;
    } else if (y < ymin) {
        code = 2;
    }

    if (x > xmax) {
        code |= 4;
    } else if (x < xmin) {
        code |= 8;
    }

    return code;
}

/* Cohen-Sutherland clipping to the texture, then Bresenham. A line wholly on
 * one side is not drawn. */
void GhostTexture::ClipAndDrawLine(Vector p0, Vector p1, int color)
{
    int x0, y0, x1, y1, x, y, d, ax, ay, sx, sy, dx, dy, xmax, ymax;
    outcode outcode0, outcode1, outCodeOut;

    x0 = (int)p0.x;
    y0 = (int)p0.y;
    x1 = (int)p1.x;
    y1 = (int)p1.y;
    xmax = m_width - 1;
    ymax = m_height - 1;

    outcode0 = ComputeOutCode(x0, y0, 0, xmax, 0, ymax);
    outcode1 = ComputeOutCode(x1, y1, 0, xmax, 0, ymax);

    while (outcode0 | outcode1) {
        if (outcode0 & outcode1) {
            return;
        }

        outCodeOut = outcode0 ? outcode0 : outcode1;

        if (outCodeOut & 1) {
            x = x0 + (x1 - x0) * (ymax - y0) / (y1 - y0);
            y = ymax;
        } else if (outCodeOut & 2) {
            x = x0 - y0 * (x1 - x0) / (y1 - y0);
            y = 0;
        } else if (outCodeOut & 4) {
            y = y0 + (y1 - y0) * (xmax - x0) / (x1 - x0);
            x = xmax;
        } else if (outCodeOut * 8) {
            /* sic: '*' for '&', but no other bit is left here */
            y = y0 - x0 * (y1 - y0) / (x1 - x0);
            x = 0;
        } else {
            x = x0;
            y = y0;
        }

        if (outCodeOut == outcode0) {
            x0 = x;
            y0 = y;
            outcode0 = ComputeOutCode(x0, y0, 0, xmax, 0, ymax);
        } else {
            x1 = x;
            y1 = y;
            outcode1 = ComputeOutCode(x1, y1, 0, xmax, 0, ymax);
        }
    }

    dx = x1 - x0;
    ax = (dx < 0 ? -dx : dx) * 2;
    sx = dx >= 0 ? 1 : -1;
    dy = y1 - y0;
    ay = (dy < 0 ? -dy : dy) * 2;
    sy = dy >= 0 ? 1 : -1;

    x = x0;
    y = y0;

    if (ax > ay) {
        d = ay - (ax >> 1);
        for (;;) {
            SetTexel(x, y, (unsigned int)color);
            if (x == x1) {
                return;
            }
            if (d >= 0) {
                y += sy;
                d -= ax;
            }
            x += sx;
            d += ay;
        }
    } else {
        d = ax - (ay >> 1);
        for (;;) {
            SetTexel(x, y, (unsigned int)color);
            if (y == y1) {
                return;
            }
            if (d >= 0) {
                x += sx;
                d -= ay;
            }
            y += sy;
            d += ax;
        }
    }
}

/* The angle in radians, its cosine and its sine are rounded to float. */
Vector GhostTexture::RotateVector(Vector v, float angle)
{
    Vector vec;
    float rad, c, s;

    rad = (float)(angle * GHOST_DEG2RAD);
    c = cos_float(rad);
    s = sin_float(rad);
    vec.x = (float)((double)c * v.x - (double)s * v.y);
    vec.y = (float)((double)c * v.y + (double)s * v.x);
    vec.z = 0;
    return vec;
}

void GhostTexture::GenerateLightning(Vector p1, Vector p2, int color, float angleVar, int numSubdivisions,
                                     int maxSubdivisions)
{
    Vector mid, delta;
    float length;

    if (numSubdivisions == maxSubdivisions) {
        p1[0] = (float)(p1[0] + 0.5);
        p1[1] = (float)(p1[1] + 0.5);
        p2[0] = (float)(p2[0] + 0.5);
        p2[1] = (float)(p2[1] + 0.5);
        ClipAndDrawLine(p1, p2, color);
        return;
    }

    delta = p2 - p1;
    length = (float)(delta.length() * 0.5);
    delta.normalize();

    mid = RotateVector(delta, RandomizeRange(-angleVar, angleVar));
    mid = p1 + mid * length;

    GenerateLightning(p1, mid, color, angleVar, numSubdivisions + 1, maxSubdivisions);
    GenerateLightning(mid, p2, color, angleVar, numSubdivisions + 1, maxSubdivisions);
}

void GhostTexture::Update()
{
    float currentTime;
    int i, j, numEmitters;

    currentTime = (float)(tr.refdef.time / 1000.0);
    numEmitters = m_emitterList.NumObjects();

    for (i = 1; i <= numEmitters; i++) {
        ParticleEmitter *pe = m_emitterList.ObjectAt(i);

        if (pe->IsGravityWell()) {
            return;
        }

        if (pe->IsBallLightning()) {
            Vector p1, p2;

            if (pe->GetBallLightningRadius()) {
                p1 = pe->GetPosition();
                p2 = pe->GetVelocity();
                p2.normalize();
                p2 = p1 + p2 * (float)pe->GetBallLightningRadius();
                GenerateLightning(p1, p2, pe->GetSrcColor(), pe->GetLightningVar(), 0,
                                  pe->GetLightningSubdivisions());
            }
        } else if (pe->IsParticles()) {
            pe->Emit(currentTime);
        } else {
            Vector p = pe->GetPosition();
            SetTexel((int)p.x, (int)p.y, (unsigned int)pe->GetSrcColor());
        }

        for (j = pe->particleList.NumObjects(); j > 0; j--) {
            Particle *p = pe->particleList.ObjectAt(j);

            p->Update(currentTime);
            if (p->m_position.x < m_width && p->m_position.x >= 0 && p->m_position.y < m_height
                && p->m_position.y >= 0 && currentTime <= p->GetDieTime()) {
                SetTexel((int)p->m_position.x, (int)p->m_position.y, (unsigned int)p->m_color);
            } else {
                delete p;
                pe->particleList.RemoveObjectAt(j);
            }
        }
    }
}

/* ---- GhostManager and the entry points ------------------------------------ */

class GhostManager
{
public:
    Container<GhostTexture *> m_textureList;
};

static_assert(sizeof(Vector) == 0xc, "Vector layout");
static_assert(sizeof(Particle) == 0xa4, "Particle layout");
static_assert(sizeof(ParticleEmitter) == 0xa8, "ParticleEmitter layout");
static_assert(sizeof(GhostTexture) == 0x30, "GhostTexture layout");
static_assert(sizeof(GhostManager) == 0xc, "GhostManager layout");

GhostManager ghostManager;
int frameTime;
int lastTime;

extern "C" void __cdecl R_UpdateGhostTextures(void)
{
    int i, numTextures;

    frameTime = tr.refdef.time - lastTime;
    lastTime = tr.refdef.time;

    numTextures = ghostManager.m_textureList.NumObjects();
    for (i = 1; i <= numTextures; i++) {
        GhostTexture *gt = ghostManager.m_textureList.ObjectAt(i);

        gt->Update();
        gt->Burn();

        GL_Bind(gt->m_image);
        qglTexImage2D(GL_TEXTURE_2D, 0, 3, gt->m_width, gt->m_height, 0, GL_RGBA, GL_UNSIGNED_BYTE, gt->m_texture);
    }
}

extern "C" void __cdecl R_SetGhostImage(const char *name, image_t *image)
{
    int i, numTextures;

    numTextures = ghostManager.m_textureList.NumObjects();
    for (i = 1; i <= numTextures; i++) {
        GhostTexture *gt = ghostManager.m_textureList.ObjectAt(i);

        if (name && gt->m_name == name) {
            gt->m_image = image;
        }
    }
}

/* A .ghost file: a header token, width, height, the number of emitters, the
 * burn and fade settings, then each emitter's 33 values. The file is not
 * freed, as in the original. The picture returned is calloc'd and left zero;
 * the texture itself is redrawn every frame by R_UpdateGhostTextures. */
extern "C" void __cdecl LoadGHOST(const char *name, unsigned char **pic, int *width, int *height)
{
    char *buffer = NULL;
    char *buf_p;
    int numPixels, numEmitters, i;
    GhostTexture *gt;

    ri.FS_ReadFile(name, (void **)&buffer);
    if (!buffer) {
        return;
    }

    buf_p = buffer;
    COM_ParseExt(&buf_p, qtrue);

    *width = atoi(COM_ParseExt(&buf_p, qtrue));
    *height = atoi(COM_ParseExt(&buf_p, qtrue));
    numEmitters = atoi(COM_ParseExt(&buf_p, qtrue));

    numPixels = *width * *height;
    *pic = (unsigned char *)calloc(1, (size_t)(numPixels * 4));

    gt = new GhostTexture();
    gt->m_width = *width;
    gt->m_height = *height;
    gt->m_name = name;
    gt->m_texture = (unsigned int *)calloc(4, (size_t)numPixels);

    gt->m_isburn = (qboolean)(atoi(COM_ParseExt(&buf_p, qtrue)) != 0);
    gt->m_burnrate = (int)atof(COM_ParseExt(&buf_p, qtrue));
    gt->m_isfade = (qboolean)(atoi(COM_ParseExt(&buf_p, qtrue)) != 0);
    gt->m_faderate = atoi(COM_ParseExt(&buf_p, qtrue));

    ghostManager.m_textureList.AddObject(gt);

    for (i = 0; i < numEmitters; i++) {
        ParticleEmitter *pe = new ParticleEmitter();
        gt->m_emitterList.AddObject(pe);
        pe->Load(&buf_p);
    }
}
