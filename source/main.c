// Step 3: a big Frutiger Aero world to explore
#include <3ds.h>
#include <citro3d.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "model.h"

#define TRANSFER_FLAGS \
    (GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(0) | GX_TRANSFER_RAW_COPY(0) | \
     GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8) | GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGB8) | \
     GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO))

extern const u8 shader_shbin[];
extern const u32 shader_shbin_size;

typedef struct { float pos[3]; float color[3]; } Vertex;

// World layout
#define WORLD_X 46.0f
#define WORLD_ZMIN -70.0f
#define WORLD_ZMAX 6.0f

// The Frutiger Aero house (centre of its floor), and how much bigger than the drawing it is
#define HX 9.0f
#define HZ -30.0f
#define HS 2.6f
#define HOUSEV 4600
#define INTV 4400 // vertices for the room inside

#define GX 80
#define GZ 64
#define SKYBANDS 24
#define CELL 8.0f
#define CELLS_X 12
#define CELLS_Z 10
#define BPC 360
#define BLADES (CELLS_X * CELLS_Z * BPC)
#define BUBBLES 10
#define MAXVERTS (SKYBANDS * 6 + GX * GZ * 6 + BLADES * 3 + HOUSEV + INTV + MODEL_TRIS * 3 + 16 * 24 * 6 + 64)

static Vertex *vbo;
static int count, heroStart, bubbleStart, bubbleCount, propsStart, intStart, intCount;
static float padY; // height of the flat ground the house stands on
static int cellStart[CELLS_X * CELLS_Z];

// Remember every blade so it can bend when you walk through it
static float bladeX[BLADES], bladeY[BLADES], bladeZ[BLADES], bladeLean[BLADES], bladeH[BLADES];
static float bendAmt[BLADES], bendX[BLADES], bendZ[BLADES];
static unsigned char cellBent[CELLS_X * CELLS_Z];

static float mix(float a, float b, float t) { return a + (b - a) * t; }
static float clamp01(float x) { return x < 0 ? 0 : x > 1 ? 1 : x; }
static float smooth01(float t) { t = clamp01(t); return t * t * (3 - 2 * t); }
static float rnd(void) { return rand() / (float)RAND_MAX; }

static void add(float x, float y, float z, float r, float g, float b)
{
    if (count >= MAXVERTS) return;
    Vertex v = {{x, y, z}, {clamp01(r), clamp01(g), clamp01(b)}};
    vbo[count++] = v;
}

// Soft rolling hills
static float heightRaw(float x, float z)
{
    float far = clamp01((-z - 4) / 20.0f);
    return far * (2.2f + 1.3f * sinf(x * 0.16f + 1.0f) + 0.5f * sinf(x * 0.07f - z * 0.2f)
                  + 0.45f * sinf(z * 0.11f + x * 0.05f));
}

// The ground is flattened around the house
static float height(float x, float z)
{
    float dx = (x - HX) / (8.0f * HS), dz = (z - (HZ + 2.2f * HS)) / (6.5f * HS);
    float w = 1 - smooth01((sqrtf(dx * dx + dz * dz) - 0.9f) / 0.45f);
    return mix(heightRaw(x, z), padY, w);
}

// Is this spot inside the house, its path or its pond? (no grass there, and you can't walk through)
static int inZone(float x, float z)
{
    float lx = (x - HX) / HS, lz = (z - HZ) / HS;
    if (lx > -3.7f && lx < 3.7f && lz > -2.8f && lz < 2.6f) return 1;
    if (lx > -0.4f && lx < 1.7f && lz > 2.0f && lz < 7.7f) return 1;
    float ex = lx + 4.6f, ez = lz - 3.9f;
    return ex * ex + ez * ez < 4.0f;
}

static int blocked(float x, float z)
{
    float dx = x - HX, dz = z - HZ;
    if (dx > -3.8f * HS && dx < 3.8f * HS && dz > -2.8f * HS && dz < 3.0f * HS) return 1;
    float ex = dx + 4.6f * HS, ez = dz - 3.9f * HS;
    return ex * ex + ez * ez < (1.2f * HS) * (1.2f * HS);
}

// Standing in front of the door (just outside the blocked area)?
static int nearDoor(float x, float z)
{
    float dx = x - HX, dz = z - HZ;
    return dx > -0.4f * HS && dx < 1.7f * HS && dz > 3.0f * HS - 0.01f && dz < 3.0f * HS + 4.0f;
}

// The room inside the house
#define ROOM_PX 4.4f
#define ROOM_ZMIN -6.0f
#define ROOM_ZMAX 2.9f
#define EXIT_Z 1.7f

static int blockedIn(float x, float z)
{
    if (x > -6.2f && x < -0.9f && z > -7.2f && z < -4.2f) return 1; // sofa
    float dx = x - 3.2f, dz = z + 2.5f;
    if (dx * dx + dz * dz < 4.0f) return 1;                          // glass table
    dx = x - 5.0f; dz = z + 6.0f;
    return dx * dx + dz * dz < 3.6f;                                 // plant
}

static void grassColor(float x, float z, float *c)
{
    float sun = clamp01(0.5f + 0.35f * sinf(x * 0.23f + z * 0.11f) + 0.25f * sinf(z * 0.31f - x * 0.09f));
    float haze = clamp01((-z - 12) / 35.0f);
    c[0] = mix(mix(0.12f, 0.58f, sun), 0.65f, haze * 0.6f);
    c[1] = mix(mix(0.55f, 0.90f, sun), 0.93f, haze * 0.6f);
    c[2] = mix(mix(0.05f, 0.10f, sun), 0.60f, haze * 0.6f);
}

static void ground(float x, float z)
{
    float c[3];
    grassColor(x, z, c);
    add(x, height(x, z), z, c[0], c[1], c[2]);
}

static void skyPoint(float x, float t)
{
    // t: 0 = horizon, 1 = top of the screen
    float k = powf(t, 0.7f);
    add(x, -3 + t * 27, -42, mix(0.85f, 0.00f, k), mix(0.97f, 0.42f, k), mix(1.00f, 0.93f, k));
}

// ---- The house -------------------------------------------------------
// Everything below is drawn in the house's own units, then moved and scaled into the world.
static float tx, ty, tz, ts;
static float scx, scy, scz; // centre of the shape being built (keeps flat faces pointing outwards)

static void addT(float x, float y, float z, float r, float g, float b)
{
    add(tx + ts * x, ty + ts * y, tz + ts * z, r, g, b);
}

// Glossy light-from-the-top-left look
static void glossy(float nx, float ny, float nz, float r, float g, float b, float *out)
{
    float l = sqrtf(nx * nx + ny * ny + nz * nz);
    if (l > 0) { nx /= l; ny /= l; nz /= l; }
    float d = clamp01(-0.45f * nx + 0.7f * ny + 0.55f * nz);
    float h = clamp01(-0.3f * nx + 0.52f * ny + 0.8f * nz);
    float h2 = h * h, h4 = h2 * h2, h8 = h4 * h4;
    float shine = h8 * h8 * h4;
    float edge = 1 - clamp01(nz);
    float rim = edge * edge * 0.2f;
    float k = 0.70f + 0.40f * d;
    out[0] = clamp01(r * k + shine + rim * 0.5f);
    out[1] = clamp01(g * k + shine + rim * 0.8f);
    out[2] = clamp01(b * k + shine + rim);
}

static void facet(const float *a, const float *b, const float *c, float r, float g, float bl)
{
    float ux = b[0] - a[0], uy = b[1] - a[1], uz = b[2] - a[2];
    float vx = c[0] - a[0], vy = c[1] - a[1], vz = c[2] - a[2];
    float nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
    float mx = (a[0] + b[0] + c[0]) / 3 - scx;
    float my = (a[1] + b[1] + c[1]) / 3 - scy;
    float mz = (a[2] + b[2] + c[2]) / 3 - scz;
    if (nx * mx + ny * my + nz * mz < 0) { nx = -nx; ny = -ny; nz = -nz; }
    float col[3];
    glossy(nx, ny, nz, r, g, bl, col);
    addT(a[0], a[1], a[2], col[0], col[1], col[2]);
    addT(b[0], b[1], b[2], col[0], col[1], col[2]);
    addT(c[0], c[1], c[2], col[0], col[1], col[2]);
}

static void box(float x0, float y0, float z0, float x1, float y1, float z1, float r, float g, float b)
{
    scx = (x0 + x1) / 2; scy = (y0 + y1) / 2; scz = (z0 + z1) / 2;
    float p[8][3] = {{x0, y0, z0}, {x1, y0, z0}, {x1, y1, z0}, {x0, y1, z0},
                     {x0, y0, z1}, {x1, y0, z1}, {x1, y1, z1}, {x0, y1, z1}};
    static const int f[12][3] = {{0, 1, 2}, {0, 2, 3}, {4, 6, 5}, {4, 7, 6}, {0, 4, 5}, {0, 5, 1},
                                 {3, 2, 6}, {3, 6, 7}, {0, 3, 7}, {0, 7, 4}, {1, 5, 6}, {1, 6, 2}};
    for (int i = 0; i < 12; i++) facet(p[f[i][0]], p[f[i][1]], p[f[i][2]], r, g, b);
}

#define OUTN 28
// A rectangle with rounded corners, as 28 points going round (counter-clockwise)
static void roundRect(float hw, float hd, float rad, float p[OUTN][2])
{
    float ccx[4] = {hw - rad, -(hw - rad), -(hw - rad), hw - rad};
    float ccz[4] = {hd - rad, hd - rad, -(hd - rad), -(hd - rad)};
    int n = 0;
    for (int c = 0; c < 4; c++)
        for (int k = 0; k < 7; k++) {
            float a = ((c * 90) + k * 15) * (float)M_PI / 180.0f;
            p[n][0] = ccx[c] + rad * cosf(a);
            p[n][1] = ccz[c] + rad * sinf(a);
            n++;
        }
}

// Curvy walls: the rounded rectangle pulled up from y0 to y1, with optional flat tops/bottoms
static void extrude(float hw, float hd, float rad, float y0, float y1,
                    float r, float g, float b, int capTop, int capBot)
{
    float p[OUTN][2];
    roundRect(hw, hd, rad, p);
    for (int i = 0; i < OUTN; i++) {
        int j = (i + 1) % OUTN;
        float ex = p[j][0] - p[i][0], ez = p[j][1] - p[i][1];
        float col[3];
        glossy(ez, 0.12f, -ex, r, g, b, col);
        addT(p[i][0], y0, p[i][1], col[0], col[1], col[2]);
        addT(p[j][0], y0, p[j][1], col[0], col[1], col[2]);
        addT(p[j][0], y1, p[j][1], col[0], col[1], col[2]);
        addT(p[i][0], y0, p[i][1], col[0], col[1], col[2]);
        addT(p[j][0], y1, p[j][1], col[0], col[1], col[2]);
        addT(p[i][0], y1, p[i][1], col[0], col[1], col[2]);
        if (capTop) {
            glossy(0, 1, 0, r, g, b, col);
            addT(0, y1, 0, col[0], col[1], col[2]);
            addT(p[j][0], y1, p[j][1], col[0], col[1], col[2]);
            addT(p[i][0], y1, p[i][1], col[0], col[1], col[2]);
        }
        if (capBot) {
            glossy(0, -0.4f, 0, r, g, b, col);
            addT(0, y0, 0, col[0], col[1], col[2]);
            addT(p[i][0], y0, p[i][1], col[0], col[1], col[2]);
            addT(p[j][0], y0, p[j][1], col[0], col[1], col[2]);
        }
    }
}

static void tube(float x, float y0, float y1, float z, float r0, float r1, int sides,
                 float r, float g, float b)
{
    for (int i = 0; i < sides; i++) {
        float a0 = 2 * (float)M_PI * i / sides, a1 = 2 * (float)M_PI * (i + 1) / sides;
        float am = (a0 + a1) * 0.5f;
        float col[3];
        glossy(cosf(am), 0.2f, sinf(am), r, g, b, col);
        float x0 = cosf(a0), z0 = sinf(a0), x1 = cosf(a1), z1 = sinf(a1);
        addT(x + x0 * r0, y0, z + z0 * r0, col[0], col[1], col[2]);
        addT(x + x1 * r0, y0, z + z1 * r0, col[0], col[1], col[2]);
        addT(x + x1 * r1, y1, z + z1 * r1, col[0], col[1], col[2]);
        addT(x + x0 * r0, y0, z + z0 * r0, col[0], col[1], col[2]);
        addT(x + x1 * r1, y1, z + z1 * r1, col[0], col[1], col[2]);
        addT(x + x0 * r1, y1, z + z0 * r1, col[0], col[1], col[2]);
    }
}

static void ballPoint(float cx, float cy, float cz, float rad, int i, int j, int rows, int cols,
                      float r, float g, float b)
{
    float a = (float)M_PI * i / rows, t = 2 * (float)M_PI * j / cols;
    float nx = sinf(a) * cosf(t), ny = cosf(a), nz = sinf(a) * sinf(t);
    float col[3];
    glossy(nx, ny, nz, r, g, b, col);
    addT(cx + nx * rad, cy + ny * rad, cz + nz * rad, col[0], col[1], col[2]);
}

static void ball(float cx, float cy, float cz, float rad, int rows, int cols, float r, float g, float b)
{
#define BP(i, j) ballPoint(cx, cy, cz, rad, i, j, rows, cols, r, g, b)
    for (int i = 0; i < rows; i++)
        for (int j = 0; j < cols; j++) {
            BP(i, j); BP(i + 1, j); BP(i + 1, j + 1);
            BP(i, j); BP(i + 1, j + 1); BP(i, j + 1);
        }
#undef BP
}

// Glass: deep blue at the bottom left fading to pale, shiny blue at the top right
static void glassCol(float u, float v, float *o)
{
    float t = clamp01(0.5f + 0.28f * u + 0.38f * v);
    t = t * t;
    o[0] = mix(0.05f, 0.82f, t);
    o[1] = mix(0.42f, 0.97f, t);
    o[2] = mix(0.85f, 1.0f, t);
}

static void glassRect(float x0, float y0, float x1, float y1, float z)
{
    float c[4][3];
    glassCol(-1, -1, c[0]); glassCol(1, -1, c[1]); glassCol(1, 1, c[2]); glassCol(-1, 1, c[3]);
    addT(x0, y0, z, c[0][0], c[0][1], c[0][2]); addT(x1, y0, z, c[1][0], c[1][1], c[1][2]);
    addT(x1, y1, z, c[2][0], c[2][1], c[2][2]);
    addT(x0, y0, z, c[0][0], c[0][1], c[0][2]); addT(x1, y1, z, c[2][0], c[2][1], c[2][2]);
    addT(x0, y1, z, c[3][0], c[3][1], c[3][2]);
}

// Round window; glass = 1 for the shiny glass, 0 for a flat white frame
static void oval(float cx, float cy, float z, float rx, float ry, int glass)
{
    float cc[3], c0[3], c1[3];
    for (int i = 0; i < 20; i++) {
        float a0 = 2 * (float)M_PI * i / 20, a1 = 2 * (float)M_PI * (i + 1) / 20;
        if (glass) {
            glassCol(0, 0, cc); glassCol(cosf(a0), sinf(a0), c0); glassCol(cosf(a1), sinf(a1), c1);
        } else {
            cc[0] = c0[0] = c1[0] = 0.96f; cc[1] = c0[1] = c1[1] = 0.98f; cc[2] = c0[2] = c1[2] = 1.0f;
        }
        addT(cx, cy, z, cc[0], cc[1], cc[2]);
        addT(cx + rx * cosf(a0), cy + ry * sinf(a0), z, c0[0], c0[1], c0[2]);
        addT(cx + rx * cosf(a1), cy + ry * sinf(a1), z, c1[0], c1[1], c1[2]);
    }
}

// Flat round pad on the ground: white rim, or rippling water
static void pondDisc(float cx, float y, float cz, float rad, int rings, int water)
{
    for (int k = 0; k < rings; k++) {
        float r0 = rad * k / rings, r1 = rad * (k + 1) / rings;
        for (int j = 0; j < 24; j++) {
            float a0 = 2 * (float)M_PI * j / 24, a1 = 2 * (float)M_PI * (j + 1) / 24;
            float rr[6] = {r0, r1, r1, r0, r1, r0};
            float aa[6] = {a0, a0, a1, a0, a1, a1};
            for (int q = 0; q < 6; q++) {
                float t = rr[q] / rad, k2 = t * t;
                float rip = 0.04f * sinf(rr[q] * 5.0f + aa[q] * 4.0f);
                if (water)
                    addT(cx + cosf(aa[q]) * rr[q], y, cz + sinf(aa[q]) * rr[q],
                         mix(0.10f, 0.45f, k2) + rip, mix(0.55f, 0.92f, k2) + rip, mix(0.88f, 0.98f, k2) + rip);
                else
                    addT(cx + cosf(aa[q]) * rr[q], y, cz + sinf(aa[q]) * rr[q], 0.95f, 0.97f, 1.0f);
            }
        }
    }
}

static void stone(float cx, float cz, float hw, float hd, float shade)
{
    float y = 0.025f;
    addT(cx - hw, y, cz - hd, shade, shade + 0.03f, shade + 0.08f);
    addT(cx + hw, y, cz - hd, shade, shade + 0.03f, shade + 0.08f);
    addT(cx + hw, y, cz + hd, shade, shade + 0.03f, shade + 0.08f);
    addT(cx - hw, y, cz - hd, shade, shade + 0.03f, shade + 0.08f);
    addT(cx + hw, y, cz + hd, shade, shade + 0.03f, shade + 0.08f);
    addT(cx - hw, y, cz + hd, shade, shade + 0.03f, shade + 0.08f);
}

static void buildHouse(void)
{
    tx = HX; ty = padY; tz = HZ; ts = HS;
    const float W[3] = {0.96f, 0.98f, 1.0f};       // glossy white
    const float B[3] = {0.15f, 0.58f, 0.97f};      // aero blue

    // Walls: low plinth, curvy body, overhanging blue roof
    extrude(3.4f, 2.3f, 1.15f, 0, 0.1f, W[0], W[1], W[2], 1, 0);
    extrude(3.2f, 2.1f, 1.0f, 0, 2.5f, W[0], W[1], W[2], 0, 0);
    extrude(3.55f, 2.45f, 1.3f, 2.5f, 2.72f, B[0], B[1], B[2], 1, 1);

    // Round tower at the back corner, with a glass dome and a blue band
    tube(2.5f, 0, 3.4f, -1.3f, 0.95f, 0.95f, 14, W[0], W[1], W[2]);
    tube(2.5f, 2.85f, 3.1f, -1.3f, 1.0f, 1.0f, 14, B[0], B[1], B[2]);
    ball(2.5f, 3.4f, -1.3f, 0.95f, 8, 12, 0.35f, 0.82f, 1.0f);

    // Green glass bubble on the roof
    ball(-1.5f, 2.72f, -0.1f, 1.0f, 8, 12, 0.45f, 0.9f, 0.4f);

    // Front: round window, door with a blue canopy, tall blue glass panel
    oval(-1.4f, 1.35f, 2.12f, 1.08f, 0.93f, 0);
    oval(-1.4f, 1.35f, 2.14f, 1.0f, 0.85f, 1);
    box(0.0f, 0, 2.1f, 1.3f, 2.1f, 2.14f, W[0], W[1], W[2]);
    glassRect(0.08f, 0.02f, 1.22f, 2.02f, 2.16f);
    box(-0.15f, 2.12f, 2.1f, 1.45f, 2.28f, 2.85f, B[0], B[1], B[2]);
    box(1.5f, 0.2f, 2.1f, 2.15f, 2.3f, 2.13f, W[0], W[1], W[2]);
    glassRect(1.55f, 0.25f, 2.1f, 2.25f, 2.15f);

    // Little pond with a glass ball, and a stone path to the door
    pondDisc(-4.6f, 0.04f, 3.9f, 1.6f, 1, 0);
    pondDisc(-4.6f, 0.07f, 3.9f, 1.4f, 3, 1);
    tube(-4.6f, 0.07f, 0.45f, 3.9f, 0.55f, 0.4f, 10, W[0], W[1], W[2]);
    ball(-4.6f, 1.25f, 3.9f, 0.85f, 10, 14, 0.55f, 0.9f, 1.0f);
    for (int k = 0; k < 6; k++)
        stone(0.65f + ((k & 1) ? 0.12f : -0.12f), 2.8f + k * 0.92f, 0.62f, 0.36f, (k & 1) ? 0.72f : 0.80f);
}

// ---- Inside the house: an open "dollhouse" room so the camera can see in --
static void buildInterior(void)
{
    tx = 0; ty = 0; tz = 0; ts = 1;
    const float W[3] = {0.96f, 0.98f, 1.0f};
    const float B[3] = {0.15f, 0.58f, 0.97f};
    const float L[3] = {0.78f, 0.92f, 1.0f};

    box(-6.4f, -0.3f, -7.4f, 6.4f, 0, 3.0f, 0.92f, 0.96f, 1.0f);      // floor
    box(-6.4f, 0, -7.4f, 6.4f, 6.5f, -7.0f, L[0], L[1], L[2]);        // back wall
    box(-6.4f, 0, -7.4f, -6.0f, 6.5f, 3.0f, L[0], L[1], L[2]);        // left wall
    box(6.0f, 0, -7.4f, 6.4f, 6.5f, 3.0f, L[0], L[1], L[2]);          // right wall
    box(-6.4f, 6.5f, -7.4f, 6.4f, 6.8f, 3.0f, B[0], B[1], B[2]);      // ceiling

    // Round window and a tall glass panel on the back wall
    oval(-3.5f, 4.2f, -6.97f, 2.3f, 1.9f, 0);
    oval(-3.5f, 4.2f, -6.94f, 2.15f, 1.75f, 1);
    box(2.4f, 0.3f, -7.0f, 4.6f, 5.4f, -6.95f, W[0], W[1], W[2]);
    glassRect(2.5f, 0.4f, 4.5f, 5.3f, -6.93f);

    // Blue sofa under the window
    box(-5.5f, 0, -6.6f, -1.5f, 1.1f, -4.8f, B[0], B[1], B[2]);
    box(-5.5f, 1.1f, -6.6f, -1.5f, 2.5f, -6.0f, B[0], B[1], B[2]);
    box(-5.5f, 1.1f, -6.0f, -5.0f, 1.8f, -4.8f, B[0], B[1], B[2]);
    box(-2.0f, 1.1f, -6.0f, -1.5f, 1.8f, -4.8f, B[0], B[1], B[2]);
    box(-5.0f, 1.1f, -6.0f, -2.0f, 1.5f, -4.9f, W[0], W[1], W[2]);

    // Water rug
    pondDisc(-1.5f, 0.03f, -1.0f, 2.4f, 1, 0);
    pondDisc(-1.5f, 0.06f, -1.0f, 2.1f, 3, 1);

    // Glass table with a glowing bubble
    tube(3.2f, 0, 1.4f, -2.5f, 0.35f, 0.28f, 10, W[0], W[1], W[2]);
    tube(3.2f, 1.4f, 1.5f, -2.5f, 1.3f, 1.3f, 16, 0.6f, 0.9f, 1.0f);
    pondDisc(3.2f, 1.5f, -2.5f, 1.3f, 2, 1);
    ball(3.2f, 2.2f, -2.5f, 0.6f, 8, 12, 0.55f, 0.9f, 1.0f);

    // Plant in the corner
    tube(5.0f, 0, 1.3f, -6.0f, 0.8f, 0.65f, 10, W[0], W[1], W[2]);
    ball(5.0f, 2.5f, -6.0f, 1.2f, 8, 12, 0.3f, 0.85f, 0.3f);

    // Hanging green bubble lamp
    tube(0, 5.2f, 6.5f, -2.0f, 0.05f, 0.05f, 6, W[0], W[1], W[2]);
    ball(0, 4.6f, -2.0f, 0.8f, 8, 12, 0.45f, 0.9f, 0.4f);

    // Blue doormat where you leave
    box(-1.8f, 0, 1.6f, 1.8f, 0.05f, 3.0f, B[0], B[1], B[2]);
}

// ---- Your chibi model, light blue glossy, shape unchanged ---------------
static float heroColor[MODEL_VERTS][3];

// Redo the shine whenever the character turns, so the light stays in place
static void shadeHero(float angle)
{
    float ca = cosf(angle), sa = sinf(angle);
    for (int i = 0; i < MODEL_VERTS; i++) {
        const float *m = model[i];
        float nx = ca * m[3] + sa * m[5], ny = m[4], nz = -sa * m[3] + ca * m[5];
        float d = clamp01(-0.45f * nx + 0.7f * ny + 0.55f * nz);
        float h = clamp01(-0.3f * nx + 0.52f * ny + 0.8f * nz);
        float h2 = h * h, h4 = h2 * h2, h8 = h4 * h4, h16 = h8 * h8;
        float shine = h16 * h8 * h4 * h2;
        float edge = 1 - clamp01(nz);
        float rim = edge * edge * edge * 0.4f;
        float k = 0.68f + 0.38f * d;
        heroColor[i][0] = clamp01(0.45f * k + shine + rim * 0.6f);
        heroColor[i][1] = clamp01(0.80f * k + shine + rim);
        heroColor[i][2] = clamp01(1.00f * k + shine + rim);
    }
    int n = heroStart;
    for (int i = 0; i < MODEL_TRIS; i++)
        for (int k = 0; k < 3; k++, n++)
            for (int c = 0; c < 3; c++)
                vbo[n].color[c] = heroColor[faces[i][k]][c];
    GSPGPU_FlushDataCache(vbo + heroStart, MODEL_TRIS * 3 * sizeof(Vertex));
}

static void hero(void)
{
    for (int i = 0; i < MODEL_TRIS; i++)
        for (int k = 0; k < 3; k++) {
            const float *m = model[faces[i][k]];
            add(m[0], m[1], m[2], 1, 1, 1);
        }
    shadeHero(0);
}

// A clear soap bubble: bright rim, empty middle, white shine
static void bubblePoint(int i, int j)
{
    float a = M_PI * i / 16, b = 2 * M_PI * j / 24;
    float x = sinf(a) * cosf(b), y = cosf(a), z = sinf(a) * sinf(b);
    float edge = 1 - clamp01(z);
    float rim = edge * edge * 0.85f + 0.06f;
    float shine = powf(clamp01(-0.45f * x + 0.55f * y + 0.70f * z), 40);
    float low = powf(clamp01(0.5f * x - 0.6f * y + 0.62f * z), 24) * 0.6f;
    add(x * 0.45f, y * 0.45f, z * 0.45f,
        rim * (0.70f + 0.3f * clamp01(x)) + shine + low,
        rim * (0.90f + 0.1f * clamp01(y)) + shine + low,
        rim + shine + low);
}

static void buildBubble(void)
{
    bubbleStart = count;
    for (int i = 0; i < 16; i++)
        for (int j = 0; j < 24; j++) {
            if (sinf(M_PI * (i + 0.5f) / 16) * sinf(2 * M_PI * (j + 0.5f) / 24) < 0) continue;
            bubblePoint(i, j); bubblePoint(i + 1, j); bubblePoint(i + 1, j + 1);
            bubblePoint(i, j); bubblePoint(i + 1, j + 1); bubblePoint(i, j + 1);
        }
    bubbleCount = count - bubbleStart;
}

static float bx[BUBBLES], bz[BUBBLES], bh[BUBBLES];

// Put a bubble near the player; some float high up
static void spawn(int i, float px, float pz)
{
    do {
        bx[i] = px + (rnd() - 0.5f) * 30;
        bz[i] = pz + (rnd() - 0.5f) * 30;
    } while (fabsf(bx[i] - px) < 2 && fabsf(bz[i] - pz) < 2);
    bh[i] = (i % 3 == 0) ? 3.9f : 1.2f;
}

static void buildScene(void)
{
    padY = heightRaw(HX, HZ);
    for (int i = 0; i < SKYBANDS; i++) {
        float a = i / (float)SKYBANDS, b = (i + 1) / (float)SKYBANDS;
        skyPoint(-50, a); skyPoint(50, a); skyPoint(50, b);
        skyPoint(-50, a); skyPoint(50, b); skyPoint(-50, b);
    }

    // The ground reaches far past the edge of the walking area
    for (int i = 0; i < GX; i++)
        for (int j = 0; j < GZ; j++) {
            float x0 = -100 + 200.0f * i / GX, x1 = -100 + 200.0f * (i + 1) / GX;
            float z0 = 12 - 122.0f * j / GZ, z1 = 12 - 122.0f * (j + 1) / GZ;
            ground(x0, z0); ground(x1, z0); ground(x1, z1);
            ground(x0, z0); ground(x1, z1); ground(x0, z1);
        }

    // Grass blades, in cells so only the ones near you get drawn
    for (int cz = 0; cz < CELLS_Z; cz++)
        for (int cx = 0; cx < CELLS_X; cx++) {
            cellStart[cz * CELLS_X + cx] = count;
            for (int i = 0; i < BPC; i++) {
                float x = -48 + (cx + rnd()) * CELL;
                float z = 8 - (cz + rnd()) * CELL;
                float y = height(x, z) - 0.02f;
                float h = 0.18f + rnd() * 0.30f, w = 0.025f + rnd() * 0.025f;
                float lean = (rnd() - 0.4f) * 0.25f, light = rnd() * 0.2f;
                if (inZone(x, z)) { h = 0; w = 0; lean = 0; } // no grass inside the house, path or pond
                int bi = (cz * CELLS_X + cx) * BPC + i;
                bladeX[bi] = x; bladeY[bi] = y; bladeZ[bi] = z; bladeLean[bi] = lean; bladeH[bi] = h;
                float c[3];
                grassColor(x, z, c);
                add(x - w, y, z, c[0] * 0.85f, c[1] * 0.85f, c[2]);
                add(x + w, y, z, c[0] * 0.85f, c[1] * 0.85f, c[2]);
                add(x + lean, y + h, z, c[0] + 0.15f + light, c[1] + 0.08f + light, c[2] + 0.05f);
            }
        }

    propsStart = count;
    buildHouse();

    intStart = count;
    buildInterior();
    intCount = count - intStart;

    heroStart = count;
    hero();
}

// Grass near the character gets pushed flat, then slowly springs back up
static void bendGrass(float px, float pz, float jump)
{
    const float R = 1.3f;
    int pcx = (int)floorf((px + 48) / CELL), pcz = (int)floorf((8 - pz) / CELL);
    for (int c = 0; c < CELLS_X * CELLS_Z; c++) {
        int cx = c % CELLS_X, cz = c / CELLS_X;
        int near = abs(cx - pcx) <= 1 && abs(cz - pcz) <= 1 && jump < 0.5f;
        if (!near && !cellBent[c]) continue;
        int any = 0, changed = 0;
        for (int i = 0; i < BPC; i++) {
            int b = c * BPC + i;
            float dx = bladeX[b] - px, dz = bladeZ[b] - pz;
            float d2 = dx * dx + dz * dz;
            float target = 0, d = 0;
            if (near && d2 < R * R) { d = sqrtf(d2); target = 1 - d / R; }
            float a = bendAmt[b];
            if (target > 0 && target >= a) {
                a = target;
                if (d < 0.001f) { bendX[b] = 0; bendZ[b] = 1; }
                else { bendX[b] = dx / d; bendZ[b] = dz / d; }
            } else if (a > 0) {
                a -= 0.004f;
                if (a < 0) a = 0;
            } else {
                continue;
            }
            bendAmt[b] = a;
            Vertex *v = &vbo[cellStart[c] + i * 3 + 2]; // the tip of the blade
            v->pos[0] = bladeX[b] + bladeLean[b] + bendX[b] * 0.35f * a;
            v->pos[1] = bladeY[b] + bladeH[b] * (1 - 0.8f * a);
            v->pos[2] = bladeZ[b] + bendZ[b] * 0.35f * a;
            changed = 1;
            if (a > 0) any = 1;
        }
        cellBent[c] = any;
        if (changed) GSPGPU_FlushDataCache(vbo + cellStart[c], BPC * 3 * sizeof(Vertex));
    }
}

int main(void)
{
    gfxInitDefault();
    consoleInit(GFX_BOTTOM, NULL);
    C3D_Init(C3D_DEFAULT_CMDBUF_SIZE * 2);

    C3D_RenderTarget *target = C3D_RenderTargetCreate(240, 400, GPU_RB_RGBA8, GPU_RB_DEPTH24_STENCIL8);
    C3D_RenderTargetSetOutput(target, GFX_TOP, GFX_LEFT, TRANSFER_FLAGS);

    DVLB_s *dvlb = DVLB_ParseFile((u32 *)shader_shbin, shader_shbin_size);
    shaderProgram_s program;
    shaderProgramInit(&program);
    shaderProgramSetVsh(&program, &dvlb->DVLE[0]);
    C3D_BindProgram(&program);
    int uProj = shaderInstanceGetUniformLocation(program.vertexShader, "projection");
    int uView = shaderInstanceGetUniformLocation(program.vertexShader, "modelView");

    C3D_AttrInfo *attr = C3D_GetAttrInfo();
    AttrInfo_Init(attr);
    AttrInfo_AddLoader(attr, 0, GPU_FLOAT, 3);
    AttrInfo_AddLoader(attr, 1, GPU_FLOAT, 3);

    vbo = (Vertex *)linearAlloc(MAXVERTS * sizeof(Vertex));
    if (!vbo) {
        printf("Not enough memory to build the world.\nPress START to quit.");
        while (aptMainLoop()) {
            hidScanInput();
            if (hidKeysDown() & KEY_START) break;
            gspWaitForVBlank();
        }
        C3D_Fini();
        gfxExit();
        return 0;
    }
    buildScene();
    int heroCount = count - heroStart;
    buildBubble();
    GSPGPU_FlushDataCache(vbo, count * sizeof(Vertex));
    C3D_BufInfo *buf = C3D_GetBufInfo();
    BufInfo_Init(buf);
    BufInfo_Add(buf, vbo, sizeof(Vertex), 2, 0x10);

    C3D_TexEnv *env = C3D_GetTexEnv(0);
    C3D_TexEnvInit(env);
    C3D_TexEnvSrc(env, C3D_Both, GPU_PRIMARY_COLOR, 0, 0);
    C3D_TexEnvFunc(env, C3D_Both, GPU_REPLACE);
    C3D_CullFace(GPU_CULL_NONE);

    C3D_Mtx proj, view;
    Mtx_PerspTilt(&proj, C3D_AngleFromDegrees(55.0f), C3D_AspectRatioTop, 0.1f, 140.0f, false);
    float px = 0, pz = 2, angle = 0, shaded = 0, step = 0;
    float jump = 0, speed = 0, t = 0;
    int score = 0, inside = 0;
    for (int i = 0; i < BUBBLES; i++) spawn(i, px, pz);

    printf("\x1b[6;7HFRUTIGER AERO WORLD");
    printf("\x1b[20;6HCircle Pad / D-pad: walk");
    printf("\x1b[22;6HB: run  A: jump / door  START: quit");

    while (aptMainLoop()) {
        hidScanInput();
        if (hidKeysDown() & KEY_START) break;

        // Walk with the Circle Pad or D-pad, hold B to run
        u32 held = hidKeysHeld();
        circlePosition pad;
        hidCircleRead(&pad);
        float mx = abs(pad.dx) > 20 ? pad.dx / 156.0f : 0;
        float mz = abs(pad.dy) > 20 ? -pad.dy / 156.0f : 0;
        if (held & KEY_DLEFT) mx = -1;
        if (held & KEY_DRIGHT) mx = 1;
        if (held & KEY_DUP) mz = -1;
        if (held & KEY_DDOWN) mz = 1;
        float bob = 0;
        float ox = px, oz = pz;
        if (mx != 0 || mz != 0) {
            float run = (held & KEY_B) ? 0.13f : 0.07f;
            px += mx * run;
            pz += mz * run;
            if (inside) {
                px = px < -ROOM_PX ? -ROOM_PX : px > ROOM_PX ? ROOM_PX : px;
                pz = pz < ROOM_ZMIN ? ROOM_ZMIN : pz > ROOM_ZMAX ? ROOM_ZMAX : pz;
            } else {
                px = px < -WORLD_X ? -WORLD_X : px > WORLD_X ? WORLD_X : px;
                pz = pz < WORLD_ZMIN ? WORLD_ZMIN : pz > WORLD_ZMAX ? WORLD_ZMAX : pz;
            }
            if (inside ? blockedIn(px, pz) : blocked(px, pz)) { // slide along things instead of walking through them
                if (!(inside ? blockedIn(px, oz) : blocked(px, oz))) pz = oz;
                else if (!(inside ? blockedIn(ox, pz) : blocked(ox, pz))) px = ox;
                else { px = ox; pz = oz; }
            }
            angle = atan2f(mx, mz);
            step += (held & KEY_B) ? 0.35f : 0.25f;
            bob = fabsf(sinf(step)) * 0.12f;
        }

        // Press A at the front door to go in, on the doormat to go out, anywhere else to jump
        int atDoor = !inside && nearDoor(px, pz);
        int atExit = inside && pz > EXIT_Z && fabsf(px) < 2.2f;
        u32 pressed = hidKeysDown();
        int jumpNow = 0;
        if (pressed & KEY_A) {
            if (atDoor) {
                inside = 1; px = 0; pz = 1.4f; angle = (float)M_PI; jump = 0; speed = 0;
            } else if (atExit) {
                inside = 0; px = HX + 0.65f * HS; pz = HZ + 3.0f * HS + 0.5f; angle = 0; jump = 0; speed = 0;
            } else {
                jumpNow = 1;
            }
        }
        atDoor = !inside && nearDoor(px, pz);
        atExit = inside && pz > EXIT_Z && fabsf(px) < 2.2f;
        printf("\x1b[16;8H%s", atDoor ? "A: Enter the house   " : atExit ? "A: Go outside       " : "                    ");

        float gh = inside ? 0.0f : height(px, pz);
        float ground_y = gh;

        // Press A to jump
        if (jumpNow && jump <= 0) speed = 0.2f;
        jump += speed;
        speed -= 0.01f;
        if (jump <= 0) { jump = 0; speed = 0; }
        if (jump > 0) bob = 0;
        if (!inside) bendGrass(px, pz, jump);

        // Pop the bubbles you touch; bubbles follow you around the world
        t += 0.05f;
        for (int i = 0; i < BUBBLES && !inside; i++) {
            float dx = bx[i] - px, dz = bz[i] - pz;
            if (dx * dx + dz * dz > 400) { spawn(i, px, pz); continue; }
            float rise = height(bx[i], bz[i]) + bh[i] - ground_y - jump;
            if (dx * dx + dz * dz < 0.9f && rise > -0.3f && rise < 3.2f) {
                score++;
                spawn(i, px, pz);
            }
        }

        printf("\x1b[12;12HBubbles: %d   ", score);

        // The camera follows the character
        Mtx_Identity(&view);
        Mtx_Translate(&view, -px, -2.4f - ground_y, -5.0f - pz, true);

        C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
        C3D_RenderTargetClear(target, C3D_CLEAR_ALL, 0x006BEDFF, 0);
        C3D_FrameDrawOn(target);
        if (angle != shaded) { shadeHero(angle); shaded = angle; }
        C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uProj, &proj);
        C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &view);
        C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_ALL);
        C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA,
                       GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);
        C3D_Mtx m;
        Mtx_Copy(&m, &view);
        Mtx_Translate(&m, px, ground_y, pz - 2, true); // sky stays behind you
        C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &m);
        C3D_DrawArrays(GPU_TRIANGLES, 0, SKYBANDS * 6);

        C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &view);
        if (inside) {
            // The room inside the house
            C3D_DrawArrays(GPU_TRIANGLES, intStart, intCount);
        } else {
            C3D_DrawArrays(GPU_TRIANGLES, SKYBANDS * 6, GX * GZ * 6);

            // Only draw the grass that is near you and in front of the camera
            for (int c = 0; c < CELLS_X * CELLS_Z; c++) {
                float ex = -48 + ((c % CELLS_X) + 0.5f) * CELL - px;
                float ez = 8 - ((c / CELLS_X) + 0.5f) * CELL - pz;
                if (ex * ex + ez * ez < 24 * 24 && ez < 9)
                    C3D_DrawArrays(GPU_TRIANGLES, cellStart[c], BPC * 3);
            }
            // The house (outside)
            C3D_DrawArrays(GPU_TRIANGLES, propsStart, intStart - propsStart);
        }

        Mtx_Copy(&m, &view);
        Mtx_Translate(&m, px, ground_y + bob + jump, pz, true);
        Mtx_RotateY(&m, angle, true);
        C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &m);
        C3D_DrawArrays(GPU_TRIANGLES, heroStart, heroCount);

        // Bubbles are see-through, so they are drawn last
        C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_COLOR);
        C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ONE_MINUS_SRC_COLOR,
                       GPU_ONE, GPU_ZERO);
        for (int i = 0; i < BUBBLES && !inside; i++) {
            Mtx_Copy(&m, &view);
            Mtx_Translate(&m, bx[i], height(bx[i], bz[i]) + bh[i] + sinf(t + i) * 0.15f, bz[i], true);
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &m);
            C3D_DrawArrays(GPU_TRIANGLES, bubbleStart, bubbleCount);
        }
        C3D_FrameEnd(0);
    }

    linearFree(vbo);
    shaderProgramFree(&program);
    DVLB_Free(dvlb);
    C3D_Fini();
    gfxExit();
    return 0;
}
