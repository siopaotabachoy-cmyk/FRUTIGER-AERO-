// Step 4: a big Frutiger Aero world to explore - now with a Customize screen
#include <3ds.h>
#include <citro3d.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <sys/stat.h>
#include "model.h"
#include "furniture.h"
#include "ui_font.h"

#define TRANSFER_FLAGS \
    (GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(0) | GX_TRANSFER_RAW_COPY(0) | \
     GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8) | GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGB8) | \
     GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO))

// HD: the world is drawn at twice the size, then shrunk 2x2 by the GPU (supersampling = smooth edges)
#define TRANSFER_FLAGS_HD \
    (GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(0) | GX_TRANSFER_RAW_COPY(0) | \
     GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8) | GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGB8) | \
     GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_XY))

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
#define ROOM_CEIL 6.5f
#define MAX_PLACED 16
#define FURN_VERTS (MAX_PLACED * FURN_MAXT * 3) // every slot can hold the biggest piece
#define RING_VERTS 300
// A small lagoon with a sandy beach
#define LAKE_X -44.0f
#define LAKE_Z -26.0f
#define LAKE_RX 22.0f
#define LAKE_RZ 27.0f
#define WATER_Y -0.15f
#define WRINGS 10
#define WSEGS 48
#define WATERV (WRINGS * WSEGS * 6)
#define DOLPHINV 800 // the dolphin you can ride
#define MAXVERTS (SKYBANDS * 6 + GX * GZ * 6 + BLADES * 3 + HOUSEV + INTV + MODEL_TRIS * 3 + 16 * 24 * 6 + 64 + FURN_VERTS + RING_VERTS + WATERV + DOLPHINV)

static Vertex *vbo;
static int count, heroStart, bubbleStart, bubbleCount, propsStart, intStart, intCount, waterStart, waterCount;
static float wX[WATERV], wZ[WATERV], wD[WATERV]; // each water vertex: where it is, and how deep the water is there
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

// ---- Decorating the room: furniture you place, wall/floor colours -------
#define ROOM_WALL_X 5.9f
#define ROOM_BACK_Z -6.9f
#define ROOM_FRONT_Z 1.2f

typedef struct { signed char type; float x, z, rot; } Placed; // type -1 = empty slot
static Placed placed[MAX_PLACED];
static int furnStart, ringStart, ringCount;
static int slotVerts[MAX_PLACED];         // vertices each slot currently has in the buffer
static unsigned char slotDirty[MAX_PLACED]; // needs to be redrawn into the buffer
static int selSlot = -1;
static int styleWall, styleFloor, styleCeil;

static const float wallCols[6][3] = {
    {0.78f, 0.92f, 1.00f}, {0.78f, 1.00f, 0.86f}, {1.00f, 0.97f, 0.72f},
    {0.60f, 0.96f, 0.98f}, {1.00f, 0.84f, 0.90f}, {0.97f, 0.98f, 1.00f}};
static const float floorCols[6][3] = {
    {0.92f, 0.96f, 1.00f}, {0.72f, 0.95f, 0.45f}, {0.30f, 0.68f, 0.98f},
    {0.98f, 0.92f, 0.75f}, {0.74f, 0.62f, 0.95f}, {0.70f, 0.98f, 0.84f}};
static const float ceilCols[6][3] = {
    {0.15f, 0.58f, 0.97f}, {0.45f, 0.85f, 0.15f}, {0.10f, 0.85f, 0.90f},
    {1.00f, 0.55f, 0.15f}, {0.55f, 0.30f, 0.85f}, {0.96f, 0.98f, 1.00f}};

static float furnScale(const FItem *it) { return it->cat == 4 ? 1.5f : 1.0f; } // small decor is drawn a bit bigger

// Half-size of the footprint on the floor, after turning
static void furnExtent(int s, float *ex, float *ez)
{
    const FItem *it = &furn[placed[s].type];
    float k = furnScale(it), ca = fabsf(cosf(placed[s].rot)), sa = fabsf(sinf(placed[s].rot));
    *ex = (ca * it->hx + sa * it->hz) * k;
    *ez = (sa * it->hx + ca * it->hz) * k;
}

// Keep a piece inside the room (and off the doormat)
static void furnClamp(int s)
{
    float ex, ez;
    furnExtent(s, &ex, &ez);
    Placed *p = &placed[s];
    float x0 = -ROOM_WALL_X + ex, x1 = ROOM_WALL_X - ex;
    float z0 = ROOM_BACK_Z + ez, z1 = ROOM_FRONT_Z - ez;
    if (x0 > x1) x0 = x1 = 0;
    if (z0 > z1) z0 = z1 = (z0 + z1) * 0.5f;
    p->x = p->x < x0 ? x0 : p->x > x1 ? x1 : p->x;
    p->z = p->z < z0 ? z0 : p->z > z1 ? z1 : p->z;
    while (p->rot > (float)M_PI) p->rot -= 2 * (float)M_PI;
    while (p->rot < -(float)M_PI) p->rot += 2 * (float)M_PI;
}

// Is the point inside the (turned) footprint of a placed piece? grow = extra margin
static int inFootprint(int s, float x, float z, float grow)
{
    const FItem *it = &furn[placed[s].type];
    float k = furnScale(it);
    float dx = x - placed[s].x, dz = z - placed[s].z;
    float ca = cosf(placed[s].rot), sa = sinf(placed[s].rot);
    float lx = dx * ca - dz * sa, lz = dx * sa + dz * ca;
    return fabsf(lx) < it->hx * k * 0.9f + grow && fabsf(lz) < it->hz * k * 0.9f + grow;
}

// Height a piece stands at: floor, hanging from the ceiling, or on top of a desk or shelf
static float furnBase(int s)
{
    const FItem *it = &furn[placed[s].type];
    if (it->hang) return ROOM_CEIL;
    if (it->cat != 4) return 0;
    float best = 0;
    for (int j = 0; j < MAX_PLACED; j++) {
        if (j == s || placed[j].type < 0) continue;
        const FItem *o = &furn[placed[j].type];
        if (o->hang || o->cat == 4 || o->cat == 0 || o->cat == 3) continue;
        if (inFootprint(j, placed[s].x, placed[s].z, 0.0f) && o->h > best) best = o->h;
    }
    return best;
}

// Something about this piece changed. Small decor may sit on top of it, so it is refreshed too.
static void markSlot(int s)
{
    slotDirty[s] = 1;
    if (placed[s].type >= 0 && furn[placed[s].type].cat == 4) return;
    for (int j = 0; j < MAX_PLACED; j++)
        if (placed[j].type >= 0 && furn[placed[j].type].cat == 4) slotDirty[j] = 1;
}

static int blockedFurn(float x, float z)
{
    for (int i = 0; i < MAX_PLACED; i++) {
        if (placed[i].type < 0 || furn[placed[i].type].hang) continue;
        if (inFootprint(i, x, z, 0.35f)) return 1;
    }
    return 0;
}

static void defaultRoom(void)
{
    static const struct { signed char t; float x, z, r; } d[] = {
        {6, -4.95f, -1.5f, 1.5708f},  // study desk against the left wall
        {1, -3.20f, -1.5f, -1.5708f}, // chair facing it
        {16, -4.95f, -2.7f, 0.0f},    // tall vase on the desk
        {13, -4.20f, -1.5f, 0.0f},    // orb light above
        {11, 5.25f, -3.2f, -1.5708f}, // tall shelf on the right
        {15, 5.25f, -3.2f, 0.0f},     // round vase on top of it
        {12, 5.30f, 0.3f, 0.0f},      // floor lamp near the door
    };
    for (int i = 0; i < MAX_PLACED; i++) placed[i].type = -1;
    for (int i = 0; i < (int)(sizeof(d) / sizeof(d[0])); i++) {
        placed[i].type = d[i].t; placed[i].x = d[i].x; placed[i].z = d[i].z; placed[i].rot = d[i].r;
        furnClamp(i);
    }
    styleWall = styleFloor = styleCeil = 0;
}

// ---- Saving your room to the SD card ---------------------------------------
#define SAVE_DIR "sdmc:/3ds/BubbleHunt"
#define SAVE_FILE SAVE_DIR "/room.sav"

static int saveRoom(void)
{
    mkdir("sdmc:/3ds", 0777);
    mkdir(SAVE_DIR, 0777);
    FILE *f = fopen(SAVE_FILE, "wb");
    if (!f) return 0;
    int n = 0;
    for (int i = 0; i < MAX_PLACED; i++) if (placed[i].type >= 0) n++;
    unsigned char head[9] = {'B', 'H', 'R', 'M', 1, (unsigned char)styleWall, (unsigned char)styleFloor,
                             (unsigned char)styleCeil, (unsigned char)n};
    int ok = fwrite(head, 1, 9, f) == 9;
    for (int i = 0; i < MAX_PLACED && ok; i++) {
        if (placed[i].type < 0) continue;
        unsigned char t = (unsigned char)placed[i].type;
        float v[3] = {placed[i].x, placed[i].z, placed[i].rot};
        ok = fwrite(&t, 1, 1, f) == 1 && fwrite(v, sizeof(float), 3, f) == 3;
    }
    fclose(f);
    return ok;
}

// ---- Settings (graphics) ------------------------------------------------------
#define SETTINGS_FILE SAVE_DIR "/settings.sav"
static int gfxHD = 0; // 0 = Standard, 1 = HD

static void saveSettings(void)
{
    mkdir("sdmc:/3ds", 0777);
    mkdir(SAVE_DIR, 0777);
    FILE *f = fopen(SETTINGS_FILE, "wb");
    if (!f) return;
    unsigned char d[5] = {'B', 'H', 'S', 1, (unsigned char)gfxHD};
    fwrite(d, 1, 5, f);
    fclose(f);
}

static void loadSettings(void)
{
    FILE *f = fopen(SETTINGS_FILE, "rb");
    if (!f) return;
    unsigned char d[5];
    if (fread(d, 1, 5, f) == 5 && memcmp(d, "BHS", 3) == 0 && d[3] == 1) gfxHD = d[4] ? 1 : 0;
    fclose(f);
}

static int loadRoom(void)
{
    FILE *f = fopen(SAVE_FILE, "rb");
    if (!f) return 0;
    unsigned char head[9];
    if (fread(head, 1, 9, f) != 9 || memcmp(head, "BHRM", 4) != 0 || head[4] != 1 ||
        head[5] > 5 || head[6] > 5 || head[7] > 5 || head[8] > MAX_PLACED) { fclose(f); return 0; }
    Placed tmp[MAX_PLACED];
    for (int i = 0; i < MAX_PLACED; i++) tmp[i].type = -1;
    for (int i = 0; i < head[8]; i++) {
        unsigned char t;
        float v[3];
        if (fread(&t, 1, 1, f) != 1 || fread(v, sizeof(float), 3, f) != 3 || t >= FURN_COUNT) { fclose(f); return 0; }
        tmp[i].type = (signed char)t; tmp[i].x = v[0]; tmp[i].z = v[1]; tmp[i].rot = v[2];
    }
    fclose(f);
    memcpy(placed, tmp, sizeof(placed));
    for (int i = 0; i < MAX_PLACED; i++) if (placed[i].type >= 0) furnClamp(i);
    styleWall = head[5]; styleFloor = head[6]; styleCeil = head[7];
    return 1;
}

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

// How far out from the middle of the lagoon (1 = its rim)
static float lakeD(float x, float z)
{
    float dx = (x - LAKE_X) / LAKE_RX, dz = (z - LAKE_Z) / LAKE_RZ;
    return sqrtf(dx * dx + dz * dz);
}

// The ground is flattened around the house, and dips into a basin for the lagoon
static float height(float x, float z)
{
    float dx = (x - HX) / (8.0f * HS), dz = (z - (HZ + 2.2f * HS)) / (6.5f * HS);
    float w = 1 - smooth01((sqrtf(dx * dx + dz * dz) - 0.9f) / 0.45f);
    float h = mix(heightRaw(x, z), padY, w);
    float lw = 1 - smooth01((lakeD(x, z) - 0.6f) / 0.5f);
    return mix(h, -0.8f, lw);
}

// Is this spot inside the house, its path or its pond? (no grass there, and you can't walk through)
static int inZone(float x, float z)
{
    if (lakeD(x, z) < 1.0f) return 1; // sand and water
    float lx = (x - HX) / HS, lz = (z - HZ) / HS;
    if (lx > -3.7f && lx < 3.7f && lz > -2.8f && lz < 2.6f) return 1;
    if (lx > -0.4f && lx < 1.7f && lz > 2.0f && lz < 7.7f) return 1;
    float ex = lx + 4.6f, ez = lz - 3.9f;
    return ex * ex + ez * ez < 4.0f;
}

static int blocked(float x, float z)
{
    if (lakeD(x, z) < 1.2f && height(x, z) < WATER_Y + 0.1f) return 1; // the water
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
    if (dx * dx + dz * dz < 3.6f) return 1;                          // plant
    return blockedFurn(x, z);                                        // furniture you placed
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
    float h = height(x, z), d = lakeD(x, z);
    if (d < 1.4f) {
        float sand = 1 - smooth01((d - 0.9f) / 0.4f);
        float wet = clamp01((WATER_Y - h) / 0.6f);
        c[0] = mix(mix(c[0], 0.96f, sand), 0.12f, wet);
        c[1] = mix(mix(c[1], 0.90f, sand), 0.45f, wet);
        c[2] = mix(mix(c[2], 0.62f, sand), 0.55f, wet);
    }
    add(x, h, z, c[0], c[1], c[2]);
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
    const float *L = wallCols[styleWall];
    const float *FL = floorCols[styleFloor];
    const float *CE = ceilCols[styleCeil];

    box(-6.4f, -0.3f, -7.4f, 6.4f, 0, 3.0f, FL[0], FL[1], FL[2]);      // floor
    box(-6.4f, 0, -7.4f, 6.4f, 6.5f, -7.0f, L[0], L[1], L[2]);        // back wall
    box(-6.4f, 0, -7.4f, -6.0f, 6.5f, 3.0f, L[0], L[1], L[2]);        // left wall
    box(6.0f, 0, -7.4f, 6.4f, 6.5f, 3.0f, L[0], L[1], L[2]);          // right wall
    box(-6.4f, 6.5f, -7.4f, 6.4f, 6.8f, 3.0f, CE[0], CE[1], CE[2]);      // ceiling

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


// ---- Placed furniture: written into its own part of the vertex buffer ----
static void shadeFurn(float nx, float ny, float nz, const FTri *t, float *out)
{
    float r = t->r / 255.0f, g = t->g / 255.0f, b = t->b / 255.0f;
    if (t->fl & 2) { r = r * 0.55f + 0.20f; g = g * 0.55f + 0.36f; b = b * 0.55f + 0.45f; } // glass
    glossy(nx, ny, nz, r, g, b, out);
    if (t->fl & 4) { out[0] += 0.08f; out[1] += 0.08f; out[2] += 0.10f; }                   // metal
    if (t->fl & 1) {                                                                         // glowing
        out[0] = fmaxf(out[0], 0.62f + 0.38f * r);
        out[1] = fmaxf(out[1], 0.62f + 0.38f * g);
        out[2] = fmaxf(out[2], 0.62f + 0.38f * b);
    }
}

// Write one piece into its own fixed slot of the buffer (so moving it only redoes that piece)
static void stampSlot(int i)
{
    slotDirty[i] = 0;
    if (placed[i].type < 0) { slotVerts[i] = 0; return; }
    Vertex *o = vbo + furnStart + i * FURN_MAXT * 3;
    int n = 0;
    const FItem *it = &furn[placed[i].type];
    float k = furnScale(it), ca = cosf(placed[i].rot), sa = sinf(placed[i].rot);
    float by = furnBase(i);
    for (int q = 0; q < it->nt; q++) {
        const FTri *t = &it->t[q];
        for (int c = 0; c < 3; c++) {
            const float *v = it->v[t->v[c]];
            float vx = v[0] * k, vy = v[1] * k, vz = v[2] * k;
            float nx = t->n[c * 3] / 127.0f, ny = t->n[c * 3 + 1] / 127.0f, nz = t->n[c * 3 + 2] / 127.0f;
            float col[3];
            shadeFurn(ca * nx + sa * nz, ny, -sa * nx + ca * nz, t, col);
            Vertex *d = &o[n++];
            d->pos[0] = placed[i].x + ca * vx + sa * vz;
            d->pos[1] = by + vy;
            d->pos[2] = placed[i].z - sa * vx + ca * vz;
            d->color[0] = clamp01(col[0]); d->color[1] = clamp01(col[1]); d->color[2] = clamp01(col[2]);
        }
    }
    slotVerts[i] = n;
    GSPGPU_FlushDataCache(o, n * sizeof(Vertex));
}

static void stampDirty(void)
{
    for (int i = 0; i < MAX_PLACED; i++) if (slotDirty[i]) stampSlot(i);
}

static void ringV(Vertex *o, int *n, float x, float y, float z, float r, float g, float b)
{
    Vertex *d = &o[(*n)++];
    d->pos[0] = x; d->pos[1] = y; d->pos[2] = z;
    d->color[0] = clamp01(r); d->color[1] = clamp01(g); d->color[2] = clamp01(b);
}

// A glowing ring on the floor and a floating diamond above the piece you are moving
static void stampRing(float t)
{
    Vertex *o = vbo + ringStart;
    int n = 0;
    if (selSlot >= 0 && placed[selSlot].type >= 0) {
        const FItem *it = &furn[placed[selSlot].type];
        float ex, ez;
        furnExtent(selSlot, &ex, &ez);
        float px0 = placed[selSlot].x, pz0 = placed[selSlot].z;
        float pulse = 0.5f + 0.5f * sinf(t * 5.0f);
        float rad = sqrtf(ex * ex + ez * ez) * 0.85f + 0.3f + 0.08f * pulse;
        const int SEG = 40;
        for (int i = 0; i < SEG; i++) {
            float a0 = 2 * (float)M_PI * i / SEG, a1 = 2 * (float)M_PI * (i + 1) / SEG;
            float ri = rad - 0.16f, ro = rad + 0.04f;
            float cr = 0.55f + 0.45f * pulse, cg = 0.95f, cb = 1.0f;
            ringV(o, &n, px0 + cosf(a0) * ri, 0.09f, pz0 + sinf(a0) * ri, cr, cg, cb);
            ringV(o, &n, px0 + cosf(a0) * ro, 0.09f, pz0 + sinf(a0) * ro, 0.2f, 0.75f, 1.0f);
            ringV(o, &n, px0 + cosf(a1) * ro, 0.09f, pz0 + sinf(a1) * ro, 0.2f, 0.75f, 1.0f);
            ringV(o, &n, px0 + cosf(a0) * ri, 0.09f, pz0 + sinf(a0) * ri, cr, cg, cb);
            ringV(o, &n, px0 + cosf(a1) * ro, 0.09f, pz0 + sinf(a1) * ro, 0.2f, 0.75f, 1.0f);
            ringV(o, &n, px0 + cosf(a1) * ri, 0.09f, pz0 + sinf(a1) * ri, cr, cg, cb);
        }
        // floating diamond (two little pyramids), bobbing up and down
        float k = furnScale(it), by = furnBase(selSlot);
        float cy = it->hang ? ROOM_CEIL - it->h * k - 0.75f : by + it->h * k + 0.75f;
        cy += 0.12f * sinf(t * 3.0f);
        const float s = 0.32f, hh = 0.5f;
        float px[4] = {s, 0, -s, 0}, pzz[4] = {0, s, 0, -s};
        for (int i = 0; i < 4; i++) {
            int j = (i + 1) & 3;
            float lt = 0.75f + 0.25f * (i & 1);
            ringV(o, &n, px0, cy + hh, pz0, 0.80f, 1.0f, 0.55f);
            ringV(o, &n, px0 + px[i], cy, pz0 + pzz[i], 0.35f * lt + 0.4f, 0.95f * lt, 0.30f * lt);
            ringV(o, &n, px0 + px[j], cy, pz0 + pzz[j], 0.35f * lt + 0.4f, 0.95f * lt, 0.30f * lt);
            ringV(o, &n, px0, cy - hh, pz0, 0.20f, 0.70f, 0.20f);
            ringV(o, &n, px0 + px[j], cy, pz0 + pzz[j], 0.35f * lt, 0.85f * lt, 0.25f * lt);
            ringV(o, &n, px0 + px[i], cy, pz0 + pzz[i], 0.35f * lt, 0.85f * lt, 0.25f * lt);
        }
    }
    ringCount = n;
    if (n) GSPGPU_FlushDataCache(o, n * sizeof(Vertex));
}

// Repaint the room (new wall / floor / ceiling colours) in the same place in the buffer
static void rebuildInterior(void)
{
    int save = count;
    count = intStart;
    buildInterior();
    count = save;
    GSPGPU_FlushDataCache(vbo + intStart, intCount * sizeof(Vertex));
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

// The water: a see-through glossy sheet. Its colours are worked out per vertex:
// clear aqua that is lighter in the shallows, drifting light patterns, twinkles and rolling foam.
static float sinT[256];
static float fsin(float x) { return sinT[(int)(x * 40.7437f) & 255]; } // quick sine

static void waterPoint(float f, float a)
{
    float x = LAKE_X + cosf(a) * LAKE_RX * f, z = LAKE_Z + sinf(a) * LAKE_RZ * f;
    add(x, WATER_Y, z, 0, 0, 0);
    wX[waterCount] = x; wZ[waterCount] = z; wD[waterCount] = WATER_Y - height(x, z);
    waterCount++;
}

static void buildWater(void)
{
    for (int i = 0; i < 256; i++) sinT[i] = sinf(i * 6.2831853f / 256.0f);
    waterStart = count; waterCount = 0;
    for (int i = 0; i < WRINGS; i++)
        for (int j = 0; j < WSEGS; j++) {
            float f0 = 1.05f * i / WRINGS, f1 = 1.05f * (i + 1) / WRINGS;
            float a0 = 6.2832f * j / WSEGS, a1 = 6.2832f * (j + 1) / WSEGS;
            waterPoint(f0, a0); waterPoint(f1, a0); waterPoint(f1, a1);
            waterPoint(f0, a0); waterPoint(f1, a1); waterPoint(f0, a1);
        }
}

static void waterColors(float t)
{
    for (int k = 0; k < waterCount; k++) {
        float x = wX[k], z = wZ[k], d = wD[k];
        float e = 1 - clamp01(d / 0.65f);                       // 0 deep ... 1 shallow
        float r = mix(0.00f, 0.30f, e), g = mix(0.42f, 0.88f, e), b = mix(0.62f, 0.85f, e);
        // soft patches of light drifting through the water
        float c = fsin(x * 0.7f + t * 1.2f) * fsin(z * 0.6f - t * 0.9f) + 0.6f * fsin((x + z) * 0.5f + t * 1.7f);
        float lit = c > 0.3f ? (c - 0.3f) * 0.18f : 0;
        // little twinkles
        float tw = fsin(x * 2.3f + t * 3.1f) * fsin(z * 2.1f - t * 2.7f) * fsin((x - z) * 1.7f + t * 1.9f);
        float glint = tw > 0.55f ? (tw - 0.55f) * 1.6f : 0;
        // foam that rolls in towards the beach
        float foam = clamp01(1 - d / 0.3f) * (0.45f + 0.55f * (0.5f + 0.5f * fsin(d * 10 - t * 2.2f)));
        if (d < 0.06f) foam = 1;
        float glow = lit + glint + foam * 0.9f;
        float *col = vbo[waterStart + k].color;
        col[0] = clamp01(r + glow);
        col[1] = clamp01(g + glow);
        col[2] = clamp01(b + glow);
    }
}

// ---- The dolphin you can ride ------------------------------------------------
// Built along +z (the nose points that way), like the character. Glossy aqua blue with a pale belly.
#define DHL 2.5f // half the dolphin's length
#define DR 0.72f // body radius at its widest
static int dolStart, dolCount, dn, rideOn;
static float dBase[DOLPHINV][3];
static float dolX = -40.0f, dolZ = -24.0f, dolH = 0, dolPh = 0, dolY = WATER_Y, dolSp = 0, dolOrbit = 0;

static void dv(float x, float y, float z, float r, float g, float b)
{
    if (dn >= DOLPHINV) return;
    add(x, y, z, r, g, b);
    dBase[dn][0] = x; dBase[dn][1] = y; dBase[dn][2] = z; dn++;
}

static void dcol(float s, float lit, float *c)
{
    // s = how far up the body the point is (-1 belly ... 1 back): pale belly, aqua sides, deeper blue back
    float k0 = smooth01((s + 0.35f) / 0.6f), k1 = smooth01((s - 0.3f) / 0.6f);
    float belly[3] = {0.88f, 0.98f, 1.00f}, side[3] = {0.25f, 0.75f, 1.00f}, top[3] = {0.04f, 0.46f, 0.95f};
    float gloss = 0.6f * expf(-(s - 0.72f) * (s - 0.72f) / 0.025f); // the shiny stripe
    for (int i = 0; i < 3; i++) {
        float v = mix(mix(belly[i], side[i], k0), top[i], k1);
        c[i] = clamp01(mix(v, 1.0f, gloss) * lit);
    }
}

static void dolPt(int i, int j)
{
    static const float zf[11] = {-1.00f, -0.82f, -0.58f, -0.30f, 0.00f, 0.28f, 0.52f, 0.72f, 0.84f, 0.92f, 1.00f};
    static const float mu[11] = {0.06f, 0.14f, 0.30f, 0.58f, 0.86f, 1.00f, 0.88f, 0.62f, 0.40f, 0.26f, 0.10f};
    float ph = 6.2832f * j / 12.0f, cs = cosf(ph), sn = sinf(ph);
    float rw = 0.85f * mu[i] * DR, rh = mu[i] * DR;
    float y = rh * sn * (sn < 0 ? 0.85f : 1.0f);
    float c[3];
    dcol(sn, 0.92f + 0.08f * (zf[i] + 1) * 0.5f, c);
    dv(rw * cs, y, zf[i] * DHL, c[0], c[1], c[2]);
}

static void buildDolphin(void)
{
    dolStart = count; dn = 0;
    for (int i = 0; i < 10; i++)
        for (int j = 0; j < 12; j++) {
            dolPt(i, j); dolPt(i + 1, j); dolPt(i + 1, j + 1);
            dolPt(i, j); dolPt(i + 1, j + 1); dolPt(i, j + 1);
        }
    // back fin
    dv(0, 0.58f, 0.35f, 0.05f, 0.48f, 0.95f); dv(0, 0.58f, -0.55f, 0.05f, 0.48f, 0.95f); dv(0, 1.30f, -0.30f, 0.45f, 0.88f, 1.00f);
    // side fins
    for (int sx = -1; sx <= 1; sx += 2) {
        dv(sx * 0.45f, -0.28f, 0.65f, 0.20f, 0.70f, 1.00f); dv(sx * 0.50f, -0.25f, 0.05f, 0.20f, 0.70f, 1.00f);
        dv(sx * 1.15f, -0.75f, 0.00f, 0.55f, 0.92f, 1.00f);
    }
    // tail flukes
    dv(0, 0, -2.30f, 0.10f, 0.58f, 0.98f); dv(-1.10f, 0.06f, -2.95f, 0.50f, 0.90f, 1.00f); dv(0, 0.02f, -2.62f, 0.10f, 0.58f, 0.98f);
    dv(0, 0, -2.30f, 0.10f, 0.58f, 0.98f); dv(0, 0.02f, -2.62f, 0.10f, 0.58f, 0.98f); dv(1.10f, 0.06f, -2.95f, 0.50f, 0.90f, 1.00f);
    // eyes
    for (int sx = -1; sx <= 1; sx += 2) {
        dv(sx * 0.46f, 0.20f, 1.78f, 0.02f, 0.10f, 0.30f); dv(sx * 0.46f, 0.08f, 1.68f, 0.02f, 0.10f, 0.30f);
        dv(sx * 0.46f, 0.08f, 1.88f, 0.02f, 0.10f, 0.30f);
    }
    dolCount = dn;
}

// Swimming wiggle: the back half of the body waves up and down
static void dolphinAnim(void)
{
    for (int k = 0; k < dolCount; k++) {
        float z = dBase[k][2], a = (DHL - z) / (2 * DHL + 0.6f);
        vbo[dolStart + k].pos[1] = dBase[k][1] + 0.28f * a * a * fsin(dolPh - z * 1.6f);
    }
    GSPGPU_FlushDataCache(vbo + dolStart, dolCount * sizeof(Vertex));
    dolY = WATER_Y + 0.05f + 0.07f * fsin(dolPh * 0.6f);
}

static int inWater(float x, float z) { return lakeD(x, z) < 1.1f && height(x, z) < WATER_Y - 0.3f; }

static int nearDolphin(float px, float pz)
{
    float dx = px - dolX, dz = pz - dolZ;
    return !rideOn && dx * dx + dz * dz < 49.0f;
}

// When nobody rides it, the dolphin swims over to wait for you near the beach (or loops around the ocean when you are far away)
static void dolphinStep(float px, float pz)
{
    float tx, tz;
    int near = 0;
    if (lakeD(px, pz) < 2.4f) {
        float ux = LAKE_X - px, uz = LAKE_Z - pz, len = sqrtf(ux * ux + uz * uz);
        if (len > 0.01f) { ux /= len; uz /= len; }
        for (float sd = 0; sd < len; sd += 0.6f)
            if (inWater(px + ux * sd, pz + uz * sd)) {
                tx = px + ux * sd; tz = pz + uz * sd;
                if (inWater(tx + ux * 2.0f, tz + uz * 2.0f)) { tx += ux * 2.0f; tz += uz * 2.0f; }
                near = 1;
                break;
            }
    }
    if (!near) {
        dolOrbit += 0.012f;
        tx = LAKE_X + 2.0f + 8.0f * cosf(dolOrbit);
        tz = LAKE_Z + 12.0f * sinf(dolOrbit);
    }
    float dx = tx - dolX, dz = tz - dolZ, dist = sqrtf(dx * dx + dz * dz);
    float want = atan2f(dx, dz);
    if (near && dist < 2.5f) want = atan2f(px - dolX, pz - dolZ); // waiting: look at you
    float dh = want - dolH;
    while (dh > 3.14159f) dh -= 6.28318f;
    while (dh < -3.14159f) dh += 6.28318f;
    dolH += dh * 0.08f;
    float sp = dist > 3.0f ? 0.14f : (near && dist < 2.5f) ? 0 : 0.05f;
    float nx = dolX + sinf(dolH) * sp, nz = dolZ + cosf(dolH) * sp;
    if (inWater(nx, nz)) { dolX = nx; dolZ = nz; } else sp = 0;
    dolSp = sp;
}

// Hop off onto the nearest bit of beach
static int dolphinDismount(float *px, float *pz)
{
    for (float r = 2.0f; r <= 16.0f; r += 0.5f)
        for (int k = 0; k < 16; k++) {
            float a = dolH + k * 0.3927f;
            float x = *px + sinf(a) * r, z = *pz + cosf(a) * r;
            if (x < -WORLD_X || x > WORLD_X || z < WORLD_ZMIN || z > WORLD_ZMAX) continue;
            if (lakeD(x, z) < 1.3f && height(x, z) < WATER_Y + 0.2f) continue;
            if (blocked(x, z)) continue;
            *px = x; *pz = z;
            return 1;
        }
    return 0;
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

    buildWater();
    waterColors(0);
    buildDolphin();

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


// =======================================================================
// Touch screen (bottom): drawn in software, Frutiger Aero style.
// Everything is drawn into uiBuf (320x240, stored in framebuffer order) and copied to the screen.
// =======================================================================
#define UI_W 320
#define UI_H 240
#define UIX(x, y) ((x) * UI_H + (UI_H - 1 - (y)))
#define RGB(r, g, b) (((u32)(r) << 16) | ((u32)(g) << 8) | (u32)(b))
#define WHITE RGB(255, 255, 255)
#define NAVY RGB(8, 52, 120)

static u32 uiBuf[UI_W * UI_H];  // what is on screen
static u32 uiBase[UI_W * UI_H]; // the parts that rarely change (panels, buttons)
static u32 uiBg[UI_W * UI_H];   // sky and hills

static inline void uiBlend(int x, int y, u32 c, int a)
{
    if ((unsigned)x >= UI_W || (unsigned)y >= UI_H || a <= 0) return;
    u32 *p = &uiBuf[UIX(x, y)];
    if (a >= 255) { *p = c; return; }
    u32 d = *p;
    int dr = (d >> 16) & 255, dg = (d >> 8) & 255, db = d & 255;
    dr += ((((int)(c >> 16) & 255) - dr) * a) >> 8;
    dg += ((((int)(c >> 8) & 255) - dg) * a) >> 8;
    db += ((((int)c & 255) - db) * a) >> 8;
    *p = RGB(dr, dg, db);
}

static u32 uiLerp(u32 a, u32 b, float t)
{
    int ar = (a >> 16) & 255, ag = (a >> 8) & 255, ab = a & 255;
    int br = (b >> 16) & 255, bg = (b >> 8) & 255, bb = b & 255;
    return RGB(ar + (int)((br - ar) * t), ag + (int)((bg - ag) * t), ab + (int)((bb - ab) * t));
}

static u32 uiMul(u32 c, float k)
{
    int r = (int)(((c >> 16) & 255) * k), g = (int)(((c >> 8) & 255) * k), b = (int)((c & 255) * k);
    return RGB(r > 255 ? 255 : r, g > 255 ? 255 : g, b > 255 ? 255 : b);
}

static u32 uiFromF(const float *c)
{
    return RGB((int)(clamp01(c[0]) * 255), (int)(clamp01(c[1]) * 255), (int)(clamp01(c[2]) * 255));
}

// A rounded rectangle (optionally turned). Colour and opacity fade from top to bottom.
// stroke > 0 draws only an outline of that width, on the inside of the edge.
static void uiRR(float cx, float cy, float hx, float hy, float rad, float rot,
                 u32 c0, u32 c1, int a0, int a1, float stroke)
{
    float cs = cosf(rot), sn = sinf(rot);
    float ex = rot == 0 ? hx : fabsf(cs) * hx + fabsf(sn) * hy;
    float ey = rot == 0 ? hy : fabsf(sn) * hx + fabsf(cs) * hy;
    int xa = (int)floorf(cx - ex - 1), xb = (int)ceilf(cx + ex + 1);
    int ya = (int)floorf(cy - ey - 1), yb = (int)ceilf(cy + ey + 1);
    if (rad > hx) rad = hx;
    if (rad > hy) rad = hy;
    if (rad < 0) rad = 0;
    float ix = hx - rad, iy = hy - rad;
    for (int y = ya; y <= yb; y++) {
        if (y < 0 || y >= UI_H) continue;
        float ty = clamp01((y + 0.5f - (cy - ey)) / (2 * ey));
        u32 col = uiLerp(c0, c1, ty);
        int al = a0 + (int)((a1 - a0) * ty);
        for (int x = xa; x <= xb; x++) {
            if (x < 0 || x >= UI_W) continue;
            float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
            float lx = dx, ly = dy;
            if (rot != 0) { lx = dx * cs + dy * sn; ly = -dx * sn + dy * cs; }
            float qx = fabsf(lx) - ix, qy = fabsf(ly) - iy, d;
            if (qx > 0 && qy > 0) d = sqrtf(qx * qx + qy * qy) - rad;
            else d = (qx > qy ? qx : qy) - rad;
            float cov = clamp01(0.5f - d);
            if (stroke > 0) cov *= clamp01(d + stroke + 0.5f);
            if (cov > 0) uiBlend(x, y, col, (int)(al * cov));
        }
    }
}

// x1, y1 are one past the last pixel
static void uiBox(int x0, int y0, int x1, int y1, float rad, u32 c0, u32 c1, int a0, int a1, float stroke)
{
    uiRR((x0 + x1) * 0.5f, (y0 + y1) * 0.5f, (x1 - x0) * 0.5f, (y1 - y0) * 0.5f, rad, 0, c0, c1, a0, a1, stroke);
}

static void uiDisc(float cx, float cy, float r, u32 c0, u32 c1, int a0, int a1, float stroke)
{
    uiRR(cx, cy, r, r, r, 0, c0, c1, a0, a1, stroke);
}

static void uiLine(float x0, float y0, float x1, float y1, float w, u32 col, int a)
{
    float minx = fminf(x0, x1) - w - 1, maxx = fmaxf(x0, x1) + w + 1;
    float miny = fminf(y0, y1) - w - 1, maxy = fmaxf(y0, y1) + w + 1;
    float vx = x1 - x0, vy = y1 - y0, l2 = vx * vx + vy * vy;
    for (int y = (int)miny; y <= (int)maxy; y++)
        for (int x = (int)minx; x <= (int)maxx; x++) {
            float px = x + 0.5f - x0, py = y + 0.5f - y0;
            float t = l2 > 0 ? clamp01((px * vx + py * vy) / l2) : 0;
            float dx = px - vx * t, dy = py - vy * t;
            float cov = clamp01(w * 0.5f + 0.5f - sqrtf(dx * dx + dy * dy));
            if (cov > 0) uiBlend(x, y, col, (int)(a * cov));
        }
}

static void uiTri(float x0, float y0, float x1, float y1, float x2, float y2, u32 col, int a)
{
    int xa = (int)floorf(fminf(x0, fminf(x1, x2))), xb = (int)ceilf(fmaxf(x0, fmaxf(x1, x2)));
    int ya = (int)floorf(fminf(y0, fminf(y1, y2))), yb = (int)ceilf(fmaxf(y0, fmaxf(y1, y2)));
    float den = (y1 - y2) * (x0 - x2) + (x2 - x1) * (y0 - y2);
    if (fabsf(den) < 1e-6f) return;
    for (int y = ya; y <= yb; y++)
        for (int x = xa; x <= xb; x++) {
            float px = x + 0.5f, py = y + 0.5f;
            float w0 = ((y1 - y2) * (px - x2) + (x2 - x1) * (py - y2)) / den;
            float w1 = ((y2 - y0) * (px - x2) + (x0 - x2) * (py - y2)) / den;
            float w2 = 1 - w0 - w1;
            float m = fminf(w0, fminf(w1, w2));
            float cov = clamp01(m * 6.0f + 0.5f);
            if (cov > 0) uiBlend(x, y, col, (int)(a * cov));
        }
}

static void uiArc(float cx, float cy, float r, float a0, float a1, float w, u32 col)
{
    int steps = (int)(fabsf(a1 - a0) * r / 1.2f) + 2;
    for (int i = 0; i <= steps; i++) {
        float a = a0 + (a1 - a0) * i / steps;
        uiDisc(cx + cosf(a) * r, cy + sinf(a) * r, w * 0.5f, col, col, 255, 255, 0);
    }
}

// Soft round glow (clouds, sun)
static void uiSoft(float cx, float cy, float r, u32 col, int amax)
{
    for (int y = (int)(cy - r); y <= (int)(cy + r); y++)
        for (int x = (int)(cx - r); x <= (int)(cx + r); x++) {
            float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
            float d = sqrtf(dx * dx + dy * dy) / r;
            if (d >= 1) continue;
            float k = 1 - d * d;
            uiBlend(x, y, col, (int)(amax * k * k));
        }
}

// ---- Text -------------------------------------------------------------------
typedef struct { const FGlyph *g; const unsigned char *bits; int h; } UiFont;
static const UiFont fontS = {fontSmallG, fontSmallBits, FONTSMALL_H};
static const UiFont fontB = {fontBigG, fontBigBits, FONTBIG_H};

static int uiTextW(const UiFont *f, const char *s)
{
    int w = 0;
    for (; *s; s++) {
        int c = (unsigned char)*s;
        if (c < 32 || c > 126) c = '?';
        w += f->g[c - 32].adv;
    }
    return w;
}

static void uiText(const UiFont *f, int x, int y, const char *s, u32 col, int alpha)
{
    for (; *s; s++) {
        int c = (unsigned char)*s;
        if (c < 32 || c > 126) c = '?';
        const FGlyph *g = &f->g[c - 32];
        const unsigned char *b = f->bits + g->off;
        for (int yy = 0; yy < f->h; yy++)
            for (int xx = 0; xx < g->gw; xx++) {
                int a = b[yy * g->gw + xx];
                if (a) uiBlend(x + g->xo + xx, y + yy, col, (a * alpha) >> 8);
            }
        x += g->adv;
    }
}

static void uiTextC(const UiFont *f, int cx, int y, const char *s, u32 col, int alpha)
{
    uiText(f, cx - uiTextW(f, s) / 2, y, s, col, alpha);
}

static void uiTextSh(const UiFont *f, int x, int y, const char *s, u32 col)
{
    uiText(f, x, y + 1, s, RGB(0, 40, 100), 150);
    uiText(f, x, y, s, col, 255);
}

static void uiTextShC(const UiFont *f, int cx, int y, const char *s, u32 col)
{
    uiTextSh(f, cx - uiTextW(f, s) / 2, y, s, col);
}

// ---- Aero widgets -----------------------------------------------------------
// Glossy candy button: dark edge, colour gradient, white sheen on the top half, glow at the bottom
static void uiGloss(int x0, int y0, int x1, int y1, float rad, u32 top, u32 bot)
{
    uiBox(x0 - 1, y0 + 2, x1 + 1, y1 + 3, rad + 2, RGB(0, 40, 90), RGB(0, 40, 90), 36, 36, 0);
    uiBox(x0, y0 + 1, x1, y1 + 2, rad + 1, RGB(0, 30, 80), RGB(0, 30, 80), 70, 70, 0);
    uiBox(x0, y0, x1, y1, rad, uiMul(top, 0.55f), uiMul(bot, 0.55f), 255, 255, 0);
    uiBox(x0 + 1, y0 + 1, x1 - 1, y1 - 1, rad - 1, top, bot, 255, 255, 0);
    int mid = y0 + (y1 - y0) * 52 / 100;
    uiBox(x0 + 2, y0 + 2, x1 - 2, mid, rad - 2, WHITE, WHITE, 165, 50, 0);
    int gy = y1 - (y1 - y0) / 3;
    uiBox(x0 + 3, gy, x1 - 3, y1 - 2, rad - 3, uiLerp(bot, WHITE, 0.6f), uiLerp(bot, WHITE, 0.6f), 0, 80, 0);
    uiBox(x0 + 1, y0 + 1, x1 - 1, y1 - 1, rad - 1, WHITE, WHITE, 150, 25, 1);
}

// Frosted glass panel
static void uiGlass(int x0, int y0, int x1, int y1, float rad)
{
    uiBox(x0, y0 + 2, x1, y1 + 2, rad, RGB(0, 40, 100), RGB(0, 40, 100), 40, 40, 0);
    uiBox(x0, y0, x1, y1, rad, WHITE, RGB(190, 230, 255), 150, 100, 0);
    uiBox(x0 + 2, y0 + 2, x1 - 2, y0 + (y1 - y0) / 2, rad - 2, WHITE, WHITE, 110, 10, 0);
    uiBox(x0, y0, x1, y1, rad, WHITE, WHITE, 235, 160, 1);
}

static void uiBubbleIcon(float cx, float cy, float r)
{
    uiDisc(cx, cy, r, RGB(210, 245, 255), RGB(60, 170, 245), 150, 210, 0);
    uiDisc(cx, cy, r, WHITE, WHITE, 255, 255, 1.4f);
    uiRR(cx - r * 0.3f, cy - r * 0.45f, r * 0.45f, r * 0.25f, r * 0.25f, -0.6f, WHITE, WHITE, 230, 120, 0);
}

static void uiIconHouse(float cx, float cy)
{
    uiBox((int)cx - 9, (int)cy - 1, (int)cx + 9, (int)cy + 11, 2, WHITE, RGB(200, 240, 255), 255, 255, 0);
    uiTri(cx - 13, cy - 0.5f, cx, cy - 12, cx + 13, cy - 0.5f, RGB(30, 140, 235), 255);
    uiBox((int)cx - 3, (int)cy + 3, (int)cx + 3, (int)cy + 11, 2, RGB(30, 140, 235), RGB(10, 90, 200), 255, 255, 0);
    uiLine(cx + 12, cy - 12, cx + 12, cy - 4, 2.2f, RGB(255, 245, 120), 255);   // little sparkle
    uiLine(cx + 8, cy - 8, cx + 16, cy - 8, 2.2f, RGB(255, 245, 120), 255);
}

static void uiIconDoor(float cx, float cy, int out)
{
    uiBox((int)cx - 7, (int)cy - 11, (int)cx + 3, (int)cy + 11, 2, WHITE, RGB(200, 235, 255), 255, 255, 0);
    uiDisc(cx + 0.5f, cy + 1, 1.2f, RGB(30, 120, 220), RGB(30, 120, 220), 255, 255, 0);
    float dir = out ? 1.0f : -1.0f;
    uiLine(cx + 3 + 3 * dir, cy, cx + 3 + 12 * dir, cy, 2.6f, WHITE, 255);
    uiTri(cx + 3 + 15 * dir, cy, cx + 3 + 8 * dir, cy - 5, cx + 3 + 8 * dir, cy + 5, WHITE, 255);
}

static void uiIconRun(float cx, float cy)
{
    for (int i = 0; i < 2; i++) {
        float o = i * 9 - 7;
        uiLine(cx + o, cy - 8, cx + o + 7, cy, 3.0f, WHITE, 255);
        uiLine(cx + o + 7, cy, cx + o, cy + 8, 3.0f, WHITE, 255);
    }
}

static void uiIconQuit(float cx, float cy)
{
    uiArc(cx, cy + 1, 8, -1.0f, 4.15f, 3.0f, WHITE);
    uiLine(cx, cy - 10, cx, cy - 1, 3.0f, WHITE, 255);
}

static void uiIconHelp(float cx, float cy)
{
    uiDisc(cx, cy, 11, WHITE, RGB(190, 220, 255), 255, 255, 0);
    uiTextC(&fontB, (int)cx, (int)cy - 9, "?", RGB(90, 50, 200), 255);
}

static void uiIconRot(float cx, float cy, int left)
{
    float dir = left ? -1.0f : 1.0f;
    uiArc(cx, cy + 1, 7, left ? 3.9f : -0.75f, left ? 8.3f : 3.65f + 0.0f, 2.8f, WHITE);
    float ax = cx + dir * 7 * 0.7f, ay = cy - 5;
    uiTri(ax - dir * 6, ay - 3, ax + dir * 3, ay - 5, ax, ay + 4, WHITE, 255);
}

static void uiIconTrash(float cx, float cy)
{
    uiBox((int)cx - 6, (int)cy - 3, (int)cx + 6, (int)cy + 10, 2, WHITE, RGB(220, 235, 255), 255, 255, 0);
    uiBox((int)cx - 8, (int)cy - 7, (int)cx + 8, (int)cy - 4, 1, WHITE, WHITE, 255, 255, 0);
    uiBox((int)cx - 3, (int)cy - 10, (int)cx + 3, (int)cy - 7, 1, WHITE, WHITE, 255, 255, 0);
    for (int i = -1; i <= 1; i++) uiLine(cx + i * 3.0f, cy, cx + i * 3.0f, cy + 7, 1.6f, RGB(230, 110, 40), 255);
}

static void uiIconNext(float cx, float cy)
{
    uiTri(cx - 5, cy - 6, cx - 5, cy + 6, cx + 5, cy, WHITE, 255);
    uiLine(cx + 7, cy - 6, cx + 7, cy + 6, 2.4f, WHITE, 255);
}

static void uiToggle(int x, int y, int on)
{
    uiBox(x, y, x + 40, y + 20, 10, on ? RGB(120, 235, 90) : RGB(120, 150, 190),
          on ? RGB(40, 170, 40) : RGB(70, 100, 150), 255, 255, 0);
    uiBox(x, y, x + 40, y + 20, 10, WHITE, WHITE, 120, 20, 1);
    int kx = on ? x + 30 : x + 10;
    uiDisc(kx, y + 10, 8, WHITE, RGB(200, 225, 250), 255, 255, 0);
    uiDisc(kx, y + 10, 8, RGB(0, 60, 120), RGB(0, 60, 120), 90, 90, 1);
    uiText(&fontS, on ? x + 6 : x + 22, y + 3, on ? "ON" : "OFF", WHITE, 255);
}

// ---- Little pictures of each piece for the catalog (drawn once, 2x then shrunk) ----
#define THW 46
#define THH 40
#define SSX 2
#define SW_W (THW * SSX)
#define SW_H (THH * SSX)
static u32 uiThumb[FURN_COUNT][THW * THH]; // ARGB, alpha = coverage
static unsigned char thumbOk[FURN_COUNT];
static u32 furnAvg[FURN_COUNT];           // average colour of each piece (for the room map)
static float swZ[SW_W * SW_H];
static unsigned char swC[SW_W * SW_H][3];

static void swTri(const float *a, const float *b, const float *c,
                  const float *ca, const float *cb, const float *cc)
{
    int x0 = (int)floorf(fminf(a[0], fminf(b[0], c[0]))), x1 = (int)ceilf(fmaxf(a[0], fmaxf(b[0], c[0])));
    int y0 = (int)floorf(fminf(a[1], fminf(b[1], c[1]))), y1 = (int)ceilf(fmaxf(a[1], fmaxf(b[1], c[1])));
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > SW_W - 1) x1 = SW_W - 1;
    if (y1 > SW_H - 1) y1 = SW_H - 1;
    float den = (b[1] - c[1]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[1] - c[1]);
    if (fabsf(den) < 1e-6f) return;
    float inv = 1.0f / den;
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            float px = x + 0.5f, py = y + 0.5f;
            float w0 = ((b[1] - c[1]) * (px - c[0]) + (c[0] - b[0]) * (py - c[1])) * inv;
            float w1 = ((c[1] - a[1]) * (px - c[0]) + (a[0] - c[0]) * (py - c[1])) * inv;
            float w2 = 1 - w0 - w1;
            if (w0 < -0.002f || w1 < -0.002f || w2 < -0.002f) continue;
            float z = w0 * a[2] + w1 * b[2] + w2 * c[2];
            int i = y * SW_W + x;
            if (z >= swZ[i]) continue;
            swZ[i] = z;
            for (int k = 0; k < 3; k++) {
                float v = w0 * ca[k] + w1 * cb[k] + w2 * cc[k];
                swC[i][k] = (unsigned char)(clamp01(v) * 255);
            }
        }
}

static void uiMakeThumb(int idx)
{
    static float tv[1024][3];
    const FItem *it = &furn[idx];
    if (it->nv > 1024) return;
    float yaw = 0.6f, pitch = 0.42f;
    float cyw = cosf(yaw), syw = sinf(yaw), cp = cosf(pitch), sp = sinf(pitch);
    float minx = 1e9f, maxx = -1e9f, miny = 1e9f, maxy = -1e9f;
    for (int i = 0; i < it->nv; i++) {
        float x = it->v[i][0], y = it->v[i][1], z = it->v[i][2];
        float x1 = x * cyw + z * syw, z1 = -x * syw + z * cyw;
        tv[i][0] = x1; tv[i][1] = y * cp - z1 * sp; tv[i][2] = y * sp + z1 * cp;
        minx = fminf(minx, tv[i][0]); maxx = fmaxf(maxx, tv[i][0]);
        miny = fminf(miny, tv[i][1]); maxy = fmaxf(maxy, tv[i][1]);
    }
    float sc = fminf((SW_W - 6) / (maxx - minx), (SW_H - 6) / (maxy - miny));
    float ox = SW_W * 0.5f - (minx + maxx) * 0.5f * sc, oy = SW_H * 0.5f + (miny + maxy) * 0.5f * sc;
    for (int i = 0; i < SW_W * SW_H; i++) swZ[i] = 1e9f;
    for (int q = 0; q < it->nt; q++) {
        const FTri *t = &it->t[q];
        float p[3][3], col[3][3];
        for (int c = 0; c < 3; c++) {
            const float *v = tv[t->v[c]];
            p[c][0] = ox + v[0] * sc; p[c][1] = oy - v[1] * sc; p[c][2] = -v[2];
            float nx = t->n[c * 3] / 127.0f, ny = t->n[c * 3 + 1] / 127.0f, nz = t->n[c * 3 + 2] / 127.0f;
            float x1 = nx * cyw + nz * syw, z1 = -nx * syw + nz * cyw;
            shadeFurn(x1, ny * cp - z1 * sp, ny * sp + z1 * cp, t, col[c]);
        }
        swTri(p[0], p[1], p[2], col[0], col[1], col[2]);
    }
    for (int y = 0; y < THH; y++)
        for (int x = 0; x < THW; x++) {
            int n = 0, r = 0, g = 0, b = 0;
            for (int sy = 0; sy < SSX; sy++)
                for (int sx = 0; sx < SSX; sx++) {
                    int i = (y * SSX + sy) * SW_W + x * SSX + sx;
                    if (swZ[i] < 1e8f) { n++; r += swC[i][0]; g += swC[i][1]; b += swC[i][2]; }
                }
            uiThumb[idx][y * THW + x] = n ? ((u32)(n * 255 / (SSX * SSX)) << 24) | RGB(r / n, g / n, b / n) : 0;
        }
    thumbOk[idx] = 1;
}

static void uiBlitThumb(int x0, int y0, int idx)
{
    for (int y = 0; y < THH; y++)
        for (int x = 0; x < THW; x++) {
            u32 p = uiThumb[idx][y * THW + x];
            if (p >> 24) uiBlend(x0 + x, y0 + y, p & 0xFFFFFF, (int)(p >> 24));
        }
}

// ---- Sky and hills behind everything ------------------------------------------
static void uiBuildBg(void)
{
    for (int y = 0; y < UI_H; y++) {
        float t = y / 170.0f;
        u32 c = t < 0.7f ? uiLerp(RGB(0, 107, 237), RGB(110, 200, 255), t / 0.7f)
                         : uiLerp(RGB(110, 200, 255), RGB(220, 246, 255), clamp01((t - 0.7f) / 0.3f));
        for (int x = 0; x < UI_W; x++) uiBuf[UIX(x, y)] = c;
    }
    uiSoft(272, 40, 70, RGB(255, 255, 220), 150);
    uiSoft(60, 64, 44, WHITE, 120); uiSoft(100, 54, 34, WHITE, 110); uiSoft(30, 52, 30, WHITE, 100);
    uiSoft(200, 120, 38, WHITE, 90); uiSoft(236, 126, 30, WHITE, 80); uiSoft(40, 140, 36, WHITE, 80);
    for (int x = 0; x < UI_W; x++) {
        float h1 = 164 + 9 * sinf(x * 0.021f + 0.7f) + 6 * sinf(x * 0.047f);
        float h2 = 192 + 10 * sinf(x * 0.016f + 2.0f) + 5 * sinf(x * 0.05f);
        for (int y = (int)h1; y < UI_H; y++) {
            float cov = y == (int)h1 ? 1 - (h1 - floorf(h1)) : 1;
            uiBlend(x, y, uiLerp(RGB(150, 232, 130), RGB(70, 180, 70), clamp01((y - h1) / 60.0f)), (int)(255 * cov));
        }
        for (int y = (int)h2; y < UI_H; y++) {
            float cov = y == (int)h2 ? 1 - (h2 - floorf(h2)) : 1;
            uiBlend(x, y, uiLerp(RGB(170, 240, 60), RGB(40, 150, 30), clamp01((y - h2) / 50.0f)), (int)(255 * cov));
        }
    }
    uiBox(-40, -70, 360, 56, 60, WHITE, WHITE, 50, 0, 0); // glass reflection across the top
    memcpy(uiBg, uiBuf, sizeof(uiBuf));
}

// ---- UI state ----------------------------------------------------------------
enum { UI_PLAY, UI_EDIT, UI_HELP, UI_QUIT };
enum { ACT_NONE, ACT_ENTER, ACT_EXIT, ACT_CUSTOMIZE, ACT_QUIT, ACT_EDIT_DONE };
enum { B_CUSTOMIZE = 0, B_ENTER, B_AUTORUN, B_CONTROLS, B_QUIT, B_QUIT_YES, B_QUIT_NO, B_HELP_BACK, B_DONE,
       B_TAB, B_CARD = B_TAB + 6, B_ROTL = B_CARD + 6, B_ROTR, B_DEL, B_NEXT, B_MAP,
       B_SW_WALL, B_SW_FLOOR = B_SW_WALL + 6, B_SW_CEIL = B_SW_FLOOR + 6,
       B_GFX_STD = B_SW_CEIL + 6, B_GFX_HD };

typedef struct { int score, inside, hint; } UiCtx; // hint: 0 nothing, 1 at the door, 2 at the doormat
static UiCtx uic, uicPrev;
static int uiMode = UI_PLAY, uiTab, uiPressed = -1, uiBaseDirty = 1, uiDyn = 1, autoRun;
static int uiFrameN, uiLastTx, uiLastTy, toastT, uiCardItem[6], uiCardN;
static float dragDX, dragDZ;
static char toastMsg[64];
static struct { short x0, y0, x1, y1, id; } uiBtns[64];
static int uiBtnN;
static struct { float x, y, r, sp; } uiBub[8];

static void uiBtnAdd(int id, int x0, int y0, int x1, int y1)
{
    if (uiBtnN < 64) { uiBtns[uiBtnN].x0 = x0; uiBtns[uiBtnN].y0 = y0; uiBtns[uiBtnN].x1 = x1; uiBtns[uiBtnN].y1 = y1; uiBtns[uiBtnN++].id = id; }
}

static int uiHit(int tx, int ty)
{
    for (int i = uiBtnN - 1; i >= 0; i--)
        if (tx >= uiBtns[i].x0 && tx < uiBtns[i].x1 && ty >= uiBtns[i].y0 && ty < uiBtns[i].y1) return uiBtns[i].id;
    return -1;
}

static void uiToast(const char *m)
{
    snprintf(toastMsg, sizeof(toastMsg), "%s", m);
    toastT = 150;
    uiDyn = 1;
}

// A glossy button that is also a touch target
static void uiButton(int id, int x0, int y0, int x1, int y1, float rad, u32 top, u32 bot)
{
    uiGloss(x0, y0, x1, y1, rad, top, bot);
    uiBtnAdd(id, x0, y0, x1, y1);
}

// ---- Main menu ---------------------------------------------------------------
static void uiBasePlay(void)
{
    memcpy(uiBuf, uiBg, sizeof(uiBuf));
    uiGlass(6, 4, 314, 36, 12);
    uiBubbleIcon(27, 20, 11);
    uiText(&fontB, 46, 9, "Bubble Hunt", NAVY, 255);

    uiButton(B_CUSTOMIZE, 6, 42, 314, 80, 14, RGB(175, 245, 95), RGB(35, 165, 50));
    uiIconHouse(38, 61);
    uiTextSh(&fontB, 70, 44, "Customize House", WHITE);
    uiTextSh(&fontS, 70, 62, "Place furniture, pick colours", WHITE);

    uiButton(B_ENTER, 6, 85, 157, 121, 12, RGB(120, 205, 255), RGB(15, 95, 230));
    uiIconDoor(28, 103, uic.inside);
    uiTextSh(&fontS, 50, 96, uic.inside ? "Go Outside" : "Enter House", WHITE);

    uiButton(B_AUTORUN, 163, 85, 314, 121, 12, RGB(120, 245, 235), RGB(0, 165, 190));
    uiIconRun(185, 103);
    uiTextSh(&fontS, 203, 96, "Auto-Run", WHITE);
    uiToggle(264, 93, autoRun);

    uiButton(B_CONTROLS, 6, 126, 157, 162, 12, RGB(195, 175, 255), RGB(105, 65, 220));
    uiIconHelp(28, 144);
    uiTextSh(&fontS, 50, 137, "Controls", WHITE);

    uiButton(B_QUIT, 163, 126, 314, 162, 12, RGB(255, 195, 95), RGB(235, 100, 20));
    uiIconQuit(185, 144);
    uiTextSh(&fontS, 203, 137, "Quit Game", WHITE);

    // Graphics: Standard / HD
    uiGlass(6, 167, 314, 203, 12);
    uiText(&fontS, 16, 178, "Graphics", NAVY, 255);
    uiButton(B_GFX_STD, 100, 171, 204, 199, 11,
             gfxHD ? RGB(190, 215, 245) : RGB(175, 245, 95), gfxHD ? RGB(110, 150, 205) : RGB(35, 165, 50));
    uiTextShC(&fontS, 152, 178, "Standard", WHITE);
    uiButton(B_GFX_HD, 208, 171, 310, 199, 11,
             gfxHD ? RGB(175, 245, 95) : RGB(190, 215, 245), gfxHD ? RGB(35, 165, 50) : RGB(110, 150, 205));
    uiTextShC(&fontS, 259, 178, "HD", WHITE);
}

static void uiDynPlay(void)
{
    // twinkling lens sparkles on the glass bar
    for (int i = 0; i < 4; i++) {
        float ph = sinf(uiFrameN * 0.05f + i * 1.7f);
        if (ph < 0.2f) continue;
        static const short sx[4] = {150, 192, 234, 278}, sy[4] = {13, 25, 15, 23};
        float sz = 7.0f * ph;
        int a = (int)(255 * ph);
        uiLine(sx[i] - sz, sy[i], sx[i] + sz, sy[i], 2.0f, RGB(255, 245, 120), a);
        uiLine(sx[i], sy[i] - sz, sx[i], sy[i] + sz, 2.0f, RGB(255, 245, 120), a);
        uiLine(sx[i] - sz * 0.5f, sy[i] - sz * 0.5f, sx[i] + sz * 0.5f, sy[i] + sz * 0.5f, 1.2f, WHITE, a);
        uiLine(sx[i] - sz * 0.5f, sy[i] + sz * 0.5f, sx[i] + sz * 0.5f, sy[i] - sz * 0.5f, 1.2f, WHITE, a);
    }
    // floating bubbles
    for (int i = 0; i < 8; i++) {
        float x = uiBub[i].x, y = uiBub[i].y, r = uiBub[i].r;
        uiDisc(x, y, r, WHITE, WHITE, 14, 38, 0);
        uiDisc(x, y, r, WHITE, WHITE, 130, 80, 1.2f);
        uiRR(x - r * 0.35f, y - r * 0.45f, r * 0.35f, r * 0.2f, r * 0.2f, -0.7f, WHITE, WHITE, 150, 70, 0);
    }
    // hint bar
    uiGlass(6, 208, 314, 236, 12);
    const char *h = toastT > 0 ? toastMsg
                    : uic.hint == 3 ? "Press A to ride the dolphin"
                    : uic.hint == 4 ? "Circle Pad: swim   B: faster   A: hop off"
                    : uic.hint == 1 ? "Press A to enter the house"
                    : uic.hint == 2 ? "Press A to go outside"
                    : uic.inside ? "Walk to the doormat to leave  -  tap Customize" : "Circle Pad: walk   B: run   A: jump";
    uiTextC(&fontS, 160, 215, h, NAVY, 255);
}

// ---- Controls screen / quit question ---------------------------------------------
static void uiBaseHelp(void)
{
    memcpy(uiBuf, uiBg, sizeof(uiBuf));
    uiBtnN = 0;
    uiGlass(8, 8, 312, 232, 14);
    uiText(&fontB, 22, 14, "Controls", NAVY, 255);
    static const char *const rows[][2] = {
        {"Circle Pad / D-Pad", "Walk"}, {"B", "Run (hold)"}, {"A", "Jump / use the door"},
        {"Touch screen", "Menu and decorating"}, {"START", "Quit"}, {"", ""},
        {"Customize:", ""}, {"Circle Pad / D-Pad", "Move the piece"}, {"L / R", "Turn it"},
        {"A", "Pick the next piece"}, {"X", "Remove it"}, {"B or START", "Done"}};
    for (int i = 0; i < 12; i++) {
        int y = 40 + i * 14;
        if (i == 6) uiText(&fontS, 22, y, rows[i][0], RGB(40, 120, 30), 255);
        else {
            uiText(&fontS, 22, y, rows[i][0], RGB(20, 80, 190), 255);
            uiText(&fontS, 160, y, rows[i][1], NAVY, 255);
        }
    }
    uiButton(B_HELP_BACK, 112, 206, 208, 228, 10, RGB(175, 245, 95), RGB(35, 165, 50));
    uiTextShC(&fontS, 160, 210, "Back", WHITE);
}

static void uiBaseQuit(void)
{
    uiBasePlay();
    uiBtnN = 0;
    uiBox(0, 0, UI_W, UI_H, 0, RGB(0, 30, 80), RGB(0, 30, 80), 140, 140, 0);
    uiGlass(36, 64, 284, 176, 16);
    uiTextC(&fontB, 160, 76, "Quit the game?", NAVY, 255);
    uiTextC(&fontS, 160, 100, "Your room is saved automatically.", NAVY, 255);
    uiButton(B_QUIT_YES, 52, 128, 152, 160, 12, RGB(255, 195, 95), RGB(235, 100, 20));
    uiTextShC(&fontS, 102, 137, "Quit", WHITE);
    uiButton(B_QUIT_NO, 168, 128, 268, 160, 12, RGB(175, 245, 95), RGB(35, 165, 50));
    uiTextShC(&fontS, 218, 137, "Keep playing", WHITE);
}

// ---- Customize screen -----------------------------------------------------------
#define MM_X0 214
#define MM_Y0 54
#define MM_SC 8.0f
#define MM_W 96
#define MM_H 80
static const char *const tabNames[6] = {"Chairs", "Desks", "Shelves", "Lights", "Decor", "Style"};

static void uiBaseEdit(void)
{
    memcpy(uiBuf, uiBg, sizeof(uiBuf));
    uiBtnN = 0;
    uiGloss(-10, -14, 330, 27, 12, RGB(100, 195, 255), RGB(10, 100, 225));
    uiTextSh(&fontB, 10, 4, "Customize Room", WHITE);
    uiButton(B_DONE, 246, 4, 312, 24, 10, RGB(175, 245, 95), RGB(35, 165, 50));
    uiTextShC(&fontS, 279, 7, "Done", WHITE);

    for (int i = 0; i < 6; i++) {
        int x0 = 6 + i * 51, x1 = x0 + 49;
        if (i == uiTab) {
            uiButton(B_TAB + i, x0, 30, x1, 51, 8, RGB(255, 255, 255), RGB(150, 225, 255));
            uiTextC(&fontS, (x0 + x1) / 2, 33, tabNames[i], NAVY, 255);
        } else {
            uiButton(B_TAB + i, x0, 30, x1, 51, 8, RGB(95, 175, 240), RGB(25, 105, 210));
            uiTextShC(&fontS, (x0 + x1) / 2, 33, tabNames[i], WHITE);
        }
    }

    uiCardN = 0;
    if (uiTab < 5) {
        for (int i = 0; i < FURN_COUNT && uiCardN < 6; i++) if (furn[i].cat == uiTab) uiCardItem[uiCardN++] = i;
        for (int c = 0; c < uiCardN; c++) {
            int x0 = 6 + (c % 3) * 68, y0 = 55 + (c / 3) * 66, idx = uiCardItem[c];
            uiGlass(x0, y0, x0 + 64, y0 + 62, 9);
            uiBtnAdd(B_CARD + c, x0, y0, x0 + 64, y0 + 62);
            if (!thumbOk[idx]) uiMakeThumb(idx);
            uiBlitThumb(x0 + 9, y0 + 3, idx);
            uiTextC(&fontS, x0 + 32, y0 + 45, furn[idx].name, NAVY, 255);
            uiDisc(x0 + 55, y0 + 9, 6.5f, RGB(170, 245, 90), RGB(40, 170, 40), 255, 255, 0);
            uiLine(x0 + 55, y0 + 5.5f, x0 + 55, y0 + 12.5f, 1.8f, WHITE, 255);
            uiLine(x0 + 51.5f, y0 + 9, x0 + 58.5f, y0 + 9, 1.8f, WHITE, 255);
        }
    } else {
        uiGlass(6, 55, 206, 184, 9);
        static const char *const lab[3] = {"Walls", "Floor", "Ceiling"};
        const float (*cols[3])[3] = {wallCols, floorCols, ceilCols};
        for (int k = 0; k < 3; k++) {
            int ly = 58 + k * 42;
            uiText(&fontS, 16, ly, lab[k], NAVY, 255);
            for (int i = 0; i < 6; i++) {
                float cx = 26 + i * 33, cy = ly + 28;
                u32 c = uiFromF(cols[k][i]);
                uiDisc(cx, cy, 13, uiMul(c, 0.5f), uiMul(c, 0.5f), 255, 255, 0);
                uiDisc(cx, cy, 12, uiLerp(c, WHITE, 0.45f), uiMul(c, 0.82f), 255, 255, 0);
                uiRR(cx - 2, cy - 5, 6, 3, 3, -0.4f, WHITE, WHITE, 200, 60, 0);
                uiBtnAdd((k == 0 ? B_SW_WALL : k == 1 ? B_SW_FLOOR : B_SW_CEIL) + i, (int)cx - 14, (int)cy - 14, (int)cx + 14, (int)cy + 14);
            }
        }
    }

    uiGlass(210, 50, 314, 140, 8);
    uiBtnAdd(B_MAP, MM_X0, MM_Y0, MM_X0 + MM_W, MM_Y0 + MM_H);
    uiButton(B_ROTL, 212, 144, 242, 168, 9, RGB(110, 200, 255), RGB(20, 100, 225));
    uiIconRot(227, 156, 1);
    uiButton(B_ROTR, 246, 144, 276, 168, 9, RGB(110, 200, 255), RGB(20, 100, 225));
    uiIconRot(261, 156, 0);
    uiButton(B_DEL, 280, 144, 312, 168, 9, RGB(255, 195, 95), RGB(235, 100, 20));
    uiIconTrash(296, 157);
    uiButton(B_NEXT, 212, 172, 312, 190, 9, RGB(120, 245, 235), RGB(0, 165, 190));
    uiIconNext(228, 181);
    uiTextSh(&fontS, 240, 174, "Next piece", WHITE);

    uiGlass(6, 194, 314, 236, 10);
}

// Room -> little map and back
static float mmX(float x) { return MM_X0 + (x + 6.0f) * MM_SC; }
static float mmY(float z) { return MM_Y0 + (z + 7.0f) * MM_SC; }

static void uiDynEdit(void)
{
    // the room map
    u32 fl = uiFromF(floorCols[styleFloor]), wl = uiFromF(wallCols[styleWall]), ce = uiFromF(ceilCols[styleCeil]);
    uiBox(MM_X0, MM_Y0, MM_X0 + MM_W, MM_Y0 + MM_H, 4, fl, uiMul(fl, 0.88f), 255, 255, 0);
    uiBox(MM_X0, MM_Y0, MM_X0 + MM_W, MM_Y0 + MM_H, 4, uiMul(wl, 0.8f), uiMul(wl, 0.8f), 255, 255, 3.0f);
    uiBox(MM_X0, MM_Y0, MM_X0 + MM_W, MM_Y0 + 3, 2, ce, ce, 255, 255, 0);
    uiDisc(mmX(-1.5f), mmY(-1.0f), 2.1f * MM_SC, RGB(150, 225, 255), RGB(60, 170, 245), 200, 200, 0);              // rug
    uiBox((int)mmX(-5.5f), (int)mmY(-6.6f), (int)mmX(-1.5f), (int)mmY(-4.8f), 3, RGB(60, 160, 250), RGB(20, 100, 220), 255, 255, 0); // sofa
    uiDisc(mmX(3.2f), mmY(-2.5f), 1.3f * MM_SC, RGB(215, 245, 255), RGB(150, 220, 250), 255, 255, 0);               // glass table
    uiDisc(mmX(5.0f), mmY(-6.0f), 1.2f * MM_SC, RGB(120, 225, 90), RGB(40, 160, 40), 255, 255, 0);                 // plant
    uiBox((int)mmX(-1.8f), (int)mmY(1.6f), (int)mmX(1.8f), (int)MM_Y0 + MM_H - 1, 2, RGB(60, 160, 250), RGB(30, 120, 230), 255, 255, 0); // doormat
    for (int pass = 0; pass < 3; pass++)
        for (int i = 0; i < MAX_PLACED; i++) {
            if (placed[i].type < 0) continue;
            const FItem *it = &furn[placed[i].type];
            int layer = it->hang ? 2 : it->cat == 4 ? 1 : 0;
            if (layer != pass) continue;
            float k = furnScale(it), cx = mmX(placed[i].x), cy = mmY(placed[i].z);
            float hx = it->hx * k * MM_SC, hy = it->hz * k * MM_SC;
            u32 c = furnAvg[placed[i].type];
            float rot = -placed[i].rot; // map y points down (+z), so turn the other way
            if (layer == 2) {
                uiRR(cx, cy, hx, hy, 3, rot, c, c, 120, 120, 0);
                uiRR(cx, cy, hx, hy, 3, rot, WHITE, WHITE, 220, 220, 1.0f);
            } else {
                uiRR(cx, cy, hx + 0.5f, hy + 0.5f, 2.5f, rot, uiMul(c, 0.45f), uiMul(c, 0.45f), 255, 255, 0);
                uiRR(cx, cy, hx - 0.5f, hy - 0.5f, 2.0f, rot, uiLerp(c, WHITE, 0.45f), c, 255, 255, 0);
            }
            // a little dot on the front side so you can see where it faces
            uiDisc(cx + sinf(placed[i].rot) * (hy > hx ? hx : hy) * 0.7f, cy + cosf(placed[i].rot) * (hy > hx ? hx : hy) * 0.7f,
                   1.6f, WHITE, WHITE, 230, 230, 0);
            if (i == selSlot) {
                float pulse = 0.5f + 0.5f * sinf(uiFrameN * 0.25f);
                uiRR(cx, cy, hx + 2, hy + 2, 3.5f, rot, WHITE, RGB(255, 255, 120), 255, 255, 1.6f + pulse);
            }
        }
    uiBox(MM_X0, MM_Y0, MM_X0 + MM_W, MM_Y0 + MM_H, 4, WHITE, WHITE, 255, 200, 1.0f);

    // style tab: ring on the chosen colours
    if (uiTab == 5) {
        int sel[3] = {styleWall, styleFloor, styleCeil};
        for (int k = 0; k < 3; k++) {
            float cx = 26 + sel[k] * 33, cy = 58 + k * 42 + 28;
            uiDisc(cx, cy, 16, WHITE, WHITE, 255, 255, 2.2f);
            uiDisc(cx, cy, 17, RGB(0, 80, 170), RGB(0, 80, 170), 140, 140, 1.0f);
        }
    }

    // status text
    char buf[96];
    int n = 0;
    for (int i = 0; i < MAX_PLACED; i++) if (placed[i].type >= 0) n++;
    if (toastT > 0) snprintf(buf, sizeof(buf), "%s", toastMsg);
    else if (selSlot >= 0 && placed[selSlot].type >= 0)
        snprintf(buf, sizeof(buf), "%s  -  %d of %d pieces placed", furn[placed[selSlot].type].name, n, MAX_PLACED);
    else snprintf(buf, sizeof(buf), "Tap a piece to add it  -  %d of %d placed", n, MAX_PLACED);
    uiText(&fontS, 16, 199, buf, NAVY, 255);
    uiText(&fontS, 16, 217, "Pad: move   L/R: turn   X: delete   A: next   B: done", RGB(20, 80, 190), 255);
}

// ---- Editing the room -------------------------------------------------------------
static void editSelect(int s)
{
    selSlot = s;
    uiDyn = 1;
}

static void editNext(void)
{
    for (int k = 1; k <= MAX_PLACED; k++) {
        int s = (selSlot + k + MAX_PLACED) % MAX_PLACED;
        if (placed[s].type >= 0) { editSelect(s); return; }
    }
}

static void editAdd(int type)
{
    int n = 0, s = -1;
    for (int i = 0; i < MAX_PLACED; i++) { if (placed[i].type < 0 && s < 0) s = i; if (placed[i].type >= 0) n++; }
    if (s < 0) { uiToast("The room is full - delete a piece first"); return; }
    placed[s].type = (signed char)type;
    placed[s].x = ((n % 3) - 1) * 1.6f;
    placed[s].z = -2.5f + (n % 2) * 0.8f;
    placed[s].rot = 0;
    furnClamp(s);
    markSlot(s);
    editSelect(s);
}

static void editDelete(void)
{
    if (selSlot < 0 || placed[selSlot].type < 0) return;
    int s = selSlot;
    placed[s].type = -1;
    markSlot(s);
    selSlot = -1;
    editNext();
    uiDyn = 1;
}

static void editMove(float dx, float dz, float drot)
{
    if (selSlot < 0 || placed[selSlot].type < 0) return;
    placed[selSlot].x += dx;
    placed[selSlot].z += dz;
    placed[selSlot].rot += drot;
    furnClamp(selSlot);
    markSlot(selSlot);
    uiDyn = 1;
}

static void editBegin(void)
{
    uiMode = UI_EDIT;
    uiBaseDirty = 1;
    if (selSlot < 0) editNext();
}

static void editEnd(void)
{
    uiMode = UI_PLAY;
    uiBaseDirty = 1;
    selSlot = -1;
    ringCount = 0;
    uiToast(saveRoom() ? "Room saved to the SD card" : "Could not save to the SD card");
}

// Circle Pad / buttons while decorating. Returns 1 when the player is done.
static int editInput(u32 down, u32 held, float mx, float mz)
{
    if (down & KEY_A) editNext();
    if (mx != 0 || mz != 0) editMove(mx * 0.09f, mz * 0.09f, 0);
    if (held & KEY_L) editMove(0, 0, -0.05f);
    if (held & KEY_R) editMove(0, 0, 0.05f);
    if (down & KEY_X) editDelete();
    return (down & (KEY_B | KEY_START)) ? 1 : 0;
}

// Touch on the room map: pick a piece up, drag it around
static void uiMapTouch(int tx, int ty, int first)
{
    float wx = (tx - MM_X0) / MM_SC - 6.0f, wz = (ty - MM_Y0) / MM_SC - 7.0f;
    if (first) {
        int hit = -1;
        for (int layer = 2; layer >= 0 && hit < 0; layer--)
            for (int i = MAX_PLACED - 1; i >= 0; i--) {
                if (placed[i].type < 0) continue;
                const FItem *it = &furn[placed[i].type];
                int l = it->hang ? 2 : it->cat == 4 ? 1 : 0;
                if (l == layer && inFootprint(i, wx, wz, 0.2f)) { hit = i; break; }
            }
        if (hit >= 0) { editSelect(hit); dragDX = placed[hit].x - wx; dragDZ = placed[hit].z - wz; }
        else { dragDX = dragDZ = 0; }
    }
    if (selSlot >= 0 && placed[selSlot].type >= 0) {
        float nx = wx + dragDX, nz = wz + dragDZ;
        editMove(nx - placed[selSlot].x, nz - placed[selSlot].z, 0);
    }
}

static int uiActivate(int id)
{
    if (id == B_CUSTOMIZE) return ACT_CUSTOMIZE;
    if (id == B_ENTER) return uic.inside ? ACT_EXIT : ACT_ENTER;
    if (id == B_AUTORUN) { autoRun ^= 1; uiBaseDirty = 1; }
    else if (id == B_GFX_STD || id == B_GFX_HD) {
        int hd = id == B_GFX_HD;
        if (hd != gfxHD) {
            gfxHD = hd;
            saveSettings();
            uiBaseDirty = 1;
            uiToast(hd ? "HD graphics on - smoother edges" : "Standard graphics - fastest");
        }
    }
    else if (id == B_CONTROLS) { uiMode = UI_HELP; uiBaseDirty = 1; }
    else if (id == B_QUIT) { uiMode = UI_QUIT; uiBaseDirty = 1; }
    else if (id == B_QUIT_YES) return ACT_QUIT;
    else if (id == B_QUIT_NO || id == B_HELP_BACK) { uiMode = UI_PLAY; uiBaseDirty = 1; }
    else if (id == B_DONE) { editEnd(); return ACT_EDIT_DONE; }
    else if (id >= B_TAB && id < B_TAB + 6) { uiTab = id - B_TAB; uiBaseDirty = 1; }
    else if (id >= B_CARD && id < B_CARD + 6) { if (id - B_CARD < uiCardN) editAdd(uiCardItem[id - B_CARD]); }
    else if (id == B_ROTL) editMove(0, 0, -(float)M_PI / 8);
    else if (id == B_ROTR) editMove(0, 0, (float)M_PI / 8);
    else if (id == B_DEL) editDelete();
    else if (id == B_NEXT) editNext();
    else if (id >= B_SW_WALL && id < B_SW_WALL + 6) { styleWall = id - B_SW_WALL; rebuildInterior(); uiDyn = 1; }
    else if (id >= B_SW_FLOOR && id < B_SW_FLOOR + 6) { styleFloor = id - B_SW_FLOOR; rebuildInterior(); uiDyn = 1; }
    else if (id >= B_SW_CEIL && id < B_SW_CEIL + 6) { styleCeil = id - B_SW_CEIL; rebuildInterior(); uiDyn = 1; }
    return ACT_NONE;
}

static void uiBuildBase(void)
{
    uiBtnN = 0;
    switch (uiMode) {
    case UI_PLAY: uiBasePlay(); break;
    case UI_EDIT: uiBaseEdit(); break;
    case UI_HELP: uiBaseHelp(); break;
    default: uiBaseQuit(); break;
    }
    memcpy(uiBase, uiBuf, sizeof(uiBuf));
}

// Base picture + the parts that move or change
static void uiCompose(void)
{
    memcpy(uiBuf, uiBase, sizeof(uiBuf));
    if (uiMode == UI_PLAY) uiDynPlay();
    else if (uiMode == UI_EDIT) uiDynEdit();
    if (uiPressed >= 0 && uiPressed != B_MAP)
        for (int i = uiBtnN - 1; i >= 0; i--)
            if (uiBtns[i].id == uiPressed) {
                uiBox(uiBtns[i].x0, uiBtns[i].y0, uiBtns[i].x1, uiBtns[i].y1, 9, RGB(0, 30, 90), RGB(0, 30, 90), 70, 90, 0);
                break;
            }
}

static void uiPresent(void)
{
    u16 w, h;
    u8 *fb = gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, &w, &h);
    for (int i = 0; i < UI_W * UI_H; i++) {
        u32 c = uiBuf[i];
        fb[i * 3] = c & 255; fb[i * 3 + 1] = (c >> 8) & 255; fb[i * 3 + 2] = (c >> 16) & 255;
    }
    GSPGPU_FlushDataCache(fb, UI_W * UI_H * 3);
}

static void uiInit(void)
{
    uiBuildBg();
    for (int i = 0; i < FURN_COUNT; i++) {
        float r = 0, g = 0, b = 0;
        for (int q = 0; q < furn[i].nt; q++) { r += furn[i].t[q].r; g += furn[i].t[q].g; b += furn[i].t[q].b; }
        int n = furn[i].nt ? furn[i].nt : 1;
        furnAvg[i] = RGB((int)(r / n), (int)(g / n), (int)(b / n));
    }
    for (int i = 0; i < 8; i++) {
        uiBub[i].x = 20 + i * 41 + (i * 17 % 13);
        uiBub[i].y = 60 + (i * 53) % 150;
        uiBub[i].r = 5 + (i * 7) % 9;
        uiBub[i].sp = 0.5f + (i % 4) * 0.35f;
    }
    uiBaseDirty = uiDyn = 1;
}

// Call once per frame. Returns what the player asked for with the touch screen.
static int uiFrame(u32 down, u32 held, u32 up, int tx, int ty)
{
    int act = ACT_NONE;
    uiFrameN++;
    if (down & KEY_TOUCH) {
        uiPressed = uiHit(tx, ty);
        uiLastTx = tx; uiLastTy = ty;
        if (uiPressed == B_MAP && uiMode == UI_EDIT) uiMapTouch(tx, ty, 1);
        uiDyn = 1;
    } else if (held & KEY_TOUCH) {
        if (uiPressed == B_MAP && uiMode == UI_EDIT && (tx != uiLastTx || ty != uiLastTy)) uiMapTouch(tx, ty, 0);
        uiLastTx = tx; uiLastTy = ty;
    }
    if (up & KEY_TOUCH) {
        int id = uiPressed;
        uiPressed = -1;
        uiDyn = 1;
        if (id >= 0 && id != B_MAP && uiHit(uiLastTx, uiLastTy) == id) act = uiActivate(id);
    }
    if (uiMode == UI_PLAY && (uiFrameN & 3) == 0) {
        for (int i = 0; i < 8; i++) {
            uiBub[i].y -= uiBub[i].sp;
            uiBub[i].x += sinf(uiFrameN * 0.02f + i) * 0.4f;
            if (uiBub[i].y < -12) { uiBub[i].y = 250; uiBub[i].x = 15 + (uiFrameN * 7 + i * 61) % 290; }
        }
        uiDyn = 1;
    }
    if (uiMode == UI_EDIT && (uiFrameN & 3) == 0 && selSlot >= 0) uiDyn = 1; // pulsing outline
    if (toastT > 0 && --toastT == 0) uiDyn = 1;
    if (memcmp(&uic, &uicPrev, sizeof(uic)) != 0) {
        if (uic.inside != uicPrev.inside) uiBaseDirty = 1; // the Enter / Go Outside label
        uicPrev = uic;
        uiDyn = 1;
    }
    if (uiBaseDirty) { uiBuildBase(); uiBaseDirty = 0; uiDyn = 1; }
    if (uiDyn) { uiCompose(); uiPresent(); uiDyn = 0; }
    return act;
}

// Put the character on the doormat inside, or on the path outside
static void heroInside(float *px, float *pz, float *angle) { *px = 0; *pz = 1.4f; *angle = (float)M_PI; }

int main(void)
{
    osSetSpeedupEnable(true); // New 3DS: use the faster CPU if allowed (does nothing on Old 3DS)
    gfxInitDefault();
    gfxSetDoubleBuffering(GFX_BOTTOM, false); // we draw the touch screen ourselves
    C3D_Init(C3D_DEFAULT_CMDBUF_SIZE * 2);

    // Standard = 400x240. HD = drawn at 800x480 and shrunk by the GPU when it is shown.
    C3D_RenderTarget *targetSD = C3D_RenderTargetCreate(240, 400, GPU_RB_RGBA8, GPU_RB_DEPTH24_STENCIL8);
    C3D_RenderTarget *targetHD = C3D_RenderTargetCreate(480, 800, GPU_RB_RGBA8, GPU_RB_DEPTH24_STENCIL8);
    C3D_RenderTarget *target = targetSD;
    int gfxApplied = -1;
    loadSettings();
    if (gfxHD && !targetHD) gfxHD = 0;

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
        consoleInit(GFX_BOTTOM, NULL);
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
    furnStart = count;                       // room for the pieces you place...
    ringStart = furnStart + FURN_VERTS;      // ...and the glow that shows which one you hold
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
    int score = 0, inside = 0, quit = 0;
    for (int i = 0; i < BUBBLES; i++) spawn(i, px, pz);

    // Your saved room (or the starter room), then the touch screen
    if (!loadRoom()) defaultRoom();
    rebuildInterior();
    for (int i = 0; i < MAX_PLACED; i++) slotDirty[i] = 1;
    stampDirty();
    uiInit();

    while (aptMainLoop() && !quit) {
        hidScanInput();
        u32 pressed = hidKeysDown(), held = hidKeysHeld(), released = hidKeysUp();
        touchPosition touch;
        touch.px = touch.py = 0;
        if (held & KEY_TOUCH) hidTouchRead(&touch);

        // Circle Pad / D-pad
        circlePosition pad;
        hidCircleRead(&pad);
        float mx = abs(pad.dx) > 20 ? pad.dx / 156.0f : 0;
        float mz = abs(pad.dy) > 20 ? -pad.dy / 156.0f : 0;
        if (held & KEY_DLEFT) mx = -1;
        if (held & KEY_DRIGHT) mx = 1;
        if (held & KEY_DUP) mz = -1;
        if (held & KEY_DDOWN) mz = 1;

        float bob = 0;
        int jumpNow = 0;
        if (uiMode == UI_EDIT) {
            // decorating: the pad moves the piece you hold instead of the character
            if (editInput(pressed, held, mx, mz)) { editEnd(); inside = 1; heroInside(&px, &pz, &angle); }
        } else if (uiMode == UI_PLAY) {
            if (pressed & KEY_START) break;
            // Walk with the Circle Pad or D-pad, hold B to run (or turn on Auto-Run)
            if (rideOn) {
                // Riding: steer with the pad (hold B to swim faster), press A to hop off
                float sp = 0;
                if (mx != 0 || mz != 0) {
                    float dh = atan2f(mx, mz) - dolH;
                    while (dh > 3.14159f) dh -= 6.28318f;
                    while (dh < -3.14159f) dh += 6.28318f;
                    dolH += dh * 0.12f;
                    sp = (held & KEY_B) ? 0.26f : 0.16f;
                }
                float nx = px + sinf(dolH) * sp, nz = pz + cosf(dolH) * sp;
                if (inWater(nx, nz)) { px = nx; pz = nz; }
                else if (inWater(nx, pz)) px = nx;
                else if (inWater(px, nz)) pz = nz;
                else sp = 0;
                dolSp = sp;
                angle = dolH;
                if ((pressed & KEY_A) && dolphinDismount(&px, &pz)) { rideOn = 0; jumpNow = 1; }
            } else {
            float ox = px, oz = pz;
            if (mx != 0 || mz != 0) {
                int running = ((held & KEY_B) != 0) != (autoRun != 0);
                float run = running ? 0.13f : 0.07f;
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
                step += running ? 0.35f : 0.25f;
                bob = fabsf(sinf(step)) * 0.12f;
            }

            // Press A at the front door to go in, on the doormat to go out, anywhere else to jump
            int atDoor = !inside && nearDoor(px, pz);
            int atExit = inside && pz > EXIT_Z && fabsf(px) < 2.2f;
            if (pressed & KEY_A) {
                if (atDoor) {
                    inside = 1; heroInside(&px, &pz, &angle); jump = 0; speed = 0;
                } else if (atExit) {
                    inside = 0; px = HX + 0.65f * HS; pz = HZ + 3.0f * HS + 0.5f; angle = 0; jump = 0; speed = 0;
                } else if (!inside && nearDolphin(px, pz)) {
                    rideOn = 1; px = dolX; pz = dolZ; dolH = angle; jump = 0; speed = 0;
                } else {
                    jumpNow = 1;
                }
            }
            }
        }

        // What the touch screen should say, and what it asks for
        int atDoor = !inside && nearDoor(px, pz);
        int atExit = inside && pz > EXIT_Z && fabsf(px) < 2.2f;
        uic.score = score;
        uic.inside = inside;
        uic.hint = uiMode == UI_PLAY ? (atDoor ? 1 : atExit ? 2 : rideOn ? 4 : (!inside && nearDolphin(px, pz)) ? 3 : 0) : 0;
        int act = uiFrame(pressed, held, released, touch.px, touch.py);
        if (rideOn && (act == ACT_ENTER || act == ACT_EXIT || act == ACT_CUSTOMIZE)) act = ACT_NONE;
        if (act == ACT_QUIT) quit = 1;
        else if (act == ACT_ENTER) { inside = 1; heroInside(&px, &pz, &angle); jump = 0; speed = 0; }
        else if (act == ACT_EXIT) { inside = 0; px = HX + 0.65f * HS; pz = HZ + 3.0f * HS + 0.5f; angle = 0; jump = 0; speed = 0; }
        else if (act == ACT_CUSTOMIZE) {
            inside = 1; heroInside(&px, &pz, &angle); jump = 0; speed = 0;
            editBegin();
        } else if (act == ACT_EDIT_DONE) { inside = 1; heroInside(&px, &pz, &angle); }

        float gh = inside ? 0.0f : rideOn ? WATER_Y : height(px, pz);
        float ground_y = gh;

        // Press A to jump
        if (jumpNow && jump <= 0) speed = 0.2f;
        jump += speed;
        speed -= 0.01f;
        if (jump <= 0) { jump = 0; speed = 0; }
        if (jump > 0) bob = 0;
        if (!inside && !rideOn) bendGrass(px, pz, jump);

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

        // Ripple the lagoon (every other frame is plenty)
        if (!inside && ((int)(t * 20) & 1) == 0) {
            waterColors(t);
            GSPGPU_FlushDataCache(vbo + waterStart, waterCount * sizeof(Vertex));
        }

        // The dolphin: it follows you while you ride, otherwise it swims to the beach to wait for you
        if (!inside && uiMode == UI_PLAY) {
            if (rideOn) { dolX = px; dolZ = pz; } else dolphinStep(px, pz);
            dolPh += 0.10f + dolSp * 0.8f;
        }

        // Redraw any furniture that moved, and the glow around the piece you hold
        stampDirty();
        if (uiMode == UI_EDIT) stampRing(t);

        // The camera follows the character - or looks down at the whole room while decorating
        int editing = uiMode == UI_EDIT;
        if (editing) {
            Mtx_Identity(&view);
            Mtx_RotateX(&view, C3D_AngleFromDegrees(20.0f), true);
            Mtx_Translate(&view, 0.0f, -5.5f, -9.2f, true);
        } else {
            Mtx_Identity(&view);
            Mtx_Translate(&view, -px, -2.4f - ground_y, -5.0f - pz, true);
        }

        int dolShow = !inside && !editing && (dolX - px) * (dolX - px) + (dolZ - pz) * (dolZ - pz) < 70.0f * 70.0f;
        if (dolShow) dolphinAnim();

        if (gfxHD && !targetHD) { gfxHD = 0; uiBaseDirty = 1; uiToast("HD needs more video memory"); }
        if (gfxHD != gfxApplied) {
            target = gfxHD ? targetHD : targetSD;
            C3D_RenderTargetSetOutput(target, GFX_TOP, GFX_LEFT, gfxHD ? TRANSFER_FLAGS_HD : TRANSFER_FLAGS);
            gfxApplied = gfxHD;
        }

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
            // The room inside the house, and the furniture in it
            C3D_DrawArrays(GPU_TRIANGLES, intStart, intCount);
            for (int i = 0; i < MAX_PLACED; i++)
                if (slotVerts[i] > 0) C3D_DrawArrays(GPU_TRIANGLES, furnStart + i * FURN_MAXT * 3, slotVerts[i]);
            if (editing && ringCount > 0) C3D_DrawArrays(GPU_TRIANGLES, ringStart, ringCount);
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

        if (dolShow) {
            Mtx_Copy(&m, &view);
            Mtx_Translate(&m, dolX, dolY, dolZ, true);
            Mtx_RotateY(&m, dolH, true);
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &m);
            C3D_DrawArrays(GPU_TRIANGLES, dolStart, dolCount);
        }

        if (!editing) {
            Mtx_Copy(&m, &view);
            Mtx_Translate(&m, px, rideOn ? dolY + 0.55f + jump : ground_y + bob + jump, pz, true);
            Mtx_RotateY(&m, angle, true);
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &m);
            C3D_DrawArrays(GPU_TRIANGLES, heroStart, heroCount);
        }

        // The lagoon and the bubbles are see-through, so they are drawn last
        C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_COLOR);
        C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ONE_MINUS_SRC_COLOR,
                       GPU_ONE, GPU_ZERO);
        if (!inside) {
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &view);
            C3D_DrawArrays(GPU_TRIANGLES, waterStart, waterCount);
        }
        for (int i = 0; i < BUBBLES && !inside; i++) {
            Mtx_Copy(&m, &view);
            Mtx_Translate(&m, bx[i], height(bx[i], bz[i]) + bh[i] + sinf(t + i) * 0.15f, bz[i], true);
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &m);
            C3D_DrawArrays(GPU_TRIANGLES, bubbleStart, bubbleCount);
        }
        C3D_FrameEnd(0);
    }

    if (uiMode == UI_EDIT) saveRoom();
    linearFree(vbo);
    shaderProgramFree(&program);
    DVLB_Free(dvlb);
    if (targetHD) C3D_RenderTargetDelete(targetHD);
    if (targetSD) C3D_RenderTargetDelete(targetSD);
    C3D_Fini();
    gfxExit();
    return 0;
}
