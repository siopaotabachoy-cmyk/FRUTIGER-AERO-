// Step 4: a big Frutiger Aero world to explore - now with a Customize screen, background music and Bubble Beach
#include <3ds.h>
#include <citro3d.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <sys/stat.h>
#include <stddef.h>
#include "model.h"
#include "furniture.h"
#include "ui_font.h"
#include "mall.h"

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

// The Frutiger Aero mall: a tall white tower with green glass, out on the left side of the grass.
// mall.h holds the model; it is drawn MALL_S times bigger than that data (about 29 high).
#define MALL_X (-27.0f)
#define MALL_Z (-34.0f)
#define MALL_S 2.4f
#define MALL_HW (MALL_W * MALL_S * 0.5f) // half width and half depth of the part you can't walk through
#define MALL_HD (MALL_D * MALL_S * 0.5f)
#define MALL_PLINTH 1.0f                 // the white plaza around its foot sticks out this far
#define MALLV (MALL_NT * 3 + 700)        // the building plus its plaza and welcome mat
#define MALLINTV 14000                   // the hall inside the mall

#define GX 80
#define GZ 64
#define SKYBANDS 24
#define CELL 8.0f
#define CELLS_X 18 // (reaches out over the strip to the beach)
#define CELLS_Z 10
#define BPC 360
#define BLADES (CELLS_X * CELLS_Z * BPC)
#define BUBBLES 10
#define ROOM_CEIL 6.5f
#define MAX_PLACED 16
#define FURN_VERTS (MAX_PLACED * FURN_MAXT * 3) // every slot can hold the biggest piece
#define RING_VERTS 300
#define WEAR_TRIS 23000                       // room for the accessories
#define CHAR_STATIC_TRIS (MODEL_TRIS)         // the body
#define CHAR_VERTS ((CHAR_STATIC_TRIS + WEAR_TRIS) * 3)
#define STAGE_VERTS 1600                      // the round stage in the character screen
#define MAXVERTS (SKYBANDS * 6 + GX * GZ * 6 + BLADES * 3 + HOUSEV + INTV + CHAR_VERTS + STAGE_VERTS + 16 * 24 * 6 + 64 + FURN_VERTS + RING_VERTS + BEACHV + MALLV + MALLINTV + RAINBOWV + FISHV + DROPV)

static Vertex *vbo;
static int count, heroStart, bubbleStart, bubbleCount, propsStart, intStart, intCount;
static float padY; // height of the flat ground the house stands on
static float mallY; // and the mall
static int mallStart, mallCount, mallIntStart, mallIntCount;
static int cellStart[CELLS_X * CELLS_Z];

// Remember every blade so it can bend when you walk through it
static float bladeX[BLADES], bladeY[BLADES], bladeZ[BLADES], bladeLean[BLADES], bladeH[BLADES];
static float bendAmt[BLADES], bendX[BLADES], bendZ[BLADES], bendVel[BLADES];
#define GRASS_MIN 0.30f // shortest blade: about ankle height on the character
#define GRASS_VAR 0.38f // random extra height, so the tallest blade is GRASS_MIN + GRASS_VAR
static unsigned char cellBent[CELLS_X * CELLS_Z];

static float mix(float a, float b, float t) { return a + (b - a) * t; }
static float clamp01(float x) { return x < 0 ? 0 : x > 1 ? 1 : x; }
static float smooth01(float t) { t = clamp01(t); return t * t * (3 - 2 * t); }
static float rnd(void) { return rand() / (float)RAND_MAX; }

// ---- Bubble Beach: a small tropical pool area far out on the right of the world ----------
// The world gets a strip on the right (past the old edge) that leads out to the beach.
// Everything on the beach is placed in "beach units": metres from the middle of the pool.
#define BEACH_K 2.4f        // how much bigger the pool is than the first version
#define SAND_A (24.0f)      // half width and half depth of the (wobbly oval) sand
#define SAND_B (16.0f)
#define BEACH_X 66.0f       // middle of the pool in the world
#define BEACH_Z (-18.0f)
#define STRIP_XMAX 95.0f    // how far right you can walk in the strip
#define STRIP_ZMIN (-38.0f) // the strip runs from here to the front edge of the world
#define BEACH_Y 0.0f        // height of the flat ground under the sand
#define POOL_HW (5.5f * BEACH_K)        // half width and half depth of the pool, and how round its corners are
#define POOL_HD (3.2f * BEACH_K)
#define POOL_RAD (2.2f * BEACH_K)
#define POOL_RIM 0.55f      // width of the white edge around the water
#define SAND_Y (BEACH_Y + 0.06f)
#define RIM_Y (BEACH_Y + 0.17f)
#define WATER_Y (BEACH_Y - 0.05f)
#define WATER_NX 52         // the water is a fine grid that is re-coloured every frame (waves and light patterns)
#define WATER_NZ 30
#define WATER_VERTS (WATER_NX * WATER_NZ * 6)
#define BEACHV 50000        // sand, pool, palms, beach bar, umbrella... and the water
#define RAINBOWV 2000
#define DROPV 24            // one little water drop (drawn many times for splashes)
#define FISHV 1500
#define FISH_N 7            // yellow fish swimming through the air above the beach
#define HUT_X (-13.5f)      // the beach bar
#define HUT_Z (-11.5f)
#define UMB_X 6.0f          // the beach umbrellas
#define UMB_Z (-11.5f)
#define UMB2_X (-4.5f)
#define UMB2_Z (-11.5f)
#define BALL_X 0.7f         // the beach ball
#define BALL_Z (-10.5f)
#define PALMS 6
// Everything on the beach is drawn bigger than the model data, so it towers over the 2.9 tall characters
#define HUT_S 1.5f          // beach bar scale
#define PALM_S 1.65f        // palm tree scale
#define UMB_S 1.45f         // umbrella scale
#define PROP_S 1.5f         // beach ball, bushes

// Keep a spot inside the walkable world: the main area plus the strip out to the beach
static void clampWorld(float *x, float *z)
{
    *z = *z < WORLD_ZMIN ? WORLD_ZMIN : *z > WORLD_ZMAX ? WORLD_ZMAX : *z;
    if (*x > WORLD_X && *z < STRIP_ZMIN) *z = STRIP_ZMIN;            // out in the strip: stay in it
    float xmax = *z >= STRIP_ZMIN ? STRIP_XMAX : WORLD_X;
    *x = *x < -WORLD_X ? -WORLD_X : *x > xmax ? xmax : *x;
}
static int inWorld(float x, float z)
{
    float cx = x, cz = z;
    clampWorld(&cx, &cz);
    return cx == x && cz == z;
}

static int waterStart, rainbowStart, rainbowCount, fishStart, fishCount;

// Signed distance to the edge of the pool (negative = in the water)
static float sdPool(float lx, float lz)
{
    float qx = fabsf(lx) - (POOL_HW - POOL_RAD), qz = fabsf(lz) - (POOL_HD - POOL_RAD);
    float ox = fmaxf(qx, 0.0f), oz = fmaxf(qz, 0.0f);
    return sqrtf(ox * ox + oz * oz) + fminf(fmaxf(qx, qz), 0.0f) - POOL_RAD;
}

// How far the sand reaches from the middle of the pool in direction a (a wobbly oval)
static float sandR(float a)
{
    float c = cosf(a), s = sinf(a);
    float e = 1.0f / sqrtf(c * c / (SAND_A * SAND_A) + s * s / (SAND_B * SAND_B));
    return e * (1.0f + 0.04f * sinf(a * 3 + 0.7f) + 0.025f * sinf(a * 5 + 2.1f) + 0.015f * sinf(a * 9 + 0.3f));
}

static int onSand(float x, float z, float grow)
{
    float lx = x - BEACH_X, lz = z - BEACH_Z;
    if (fabsf(lx) > SAND_A * 1.12f || fabsf(lz) > SAND_B * 1.12f) return 0;
    return sqrtf(lx * lx + lz * lz) < sandR(atan2f(lz, lx)) + grow;
}

// The wooden boardwalk: one long piece in front of the pool and a short one up to the beach bar
static const float walkRect[2][4] = {{-17.0f, 8.9f, 15.5f, 11.1f}, {-17.0f, -8.0f, -14.8f, 8.9f}};
static int onBoardwalk(float lx, float lz, float grow)
{
    for (int i = 0; i < 2; i++)
        if (lx > walkRect[i][0] - grow && lx < walkRect[i][2] + grow && lz > walkRect[i][1] - grow && lz < walkRect[i][3] + grow)
            return 1;
    return 0;
}

// The grass ground dips down under the pool so the water can sit below the sand (only the drawn ground,
// not the height you walk at). It reaches one ground square past the edge so no grass pokes through the water.
static float poolDip(float x, float z)
{
    float d = sdPool(x - BEACH_X, z - BEACH_Z);
    return 1.2f * (1.0f - smooth01((d - 3.2f) / 1.2f));
}

// Palm trees: x, z, height, the way they lean (angle), how far the top leans over
static const float palmDef[PALMS][5] = {
    {-21.0f, 3.0f, 5.2f, 0.3f, 1.1f},
    {-0.5f, -15.0f, 6.0f, -2.0f, 1.0f},
    {13.5f, -12.0f, 5.0f, -1.2f, 1.3f},
    {19.5f, -6.0f, 5.6f, -0.5f, 1.2f},
    {20.5f, 4.5f, 4.6f, 0.4f, 1.4f},
    {-21.5f, -4.0f, 5.8f, 2.6f, 1.2f},
};
// Rocks: x, z, size
static const float rockDef[4][3] = {{3.0f, -14.8f, 1.35f}, {22.0f, -0.5f, 1.1f}, {-2.0f, 14.5f, 1.05f}, {-12.0f, 13.0f, 0.8f}};

// Is this spot over the water (or the very inner lip of the pool)?
static int inPool(float x, float z) { return sdPool(x - BEACH_X, z - BEACH_Z) < 0.1f; }

static int beachBlocked(float x, float z)
{
    float lx = x - BEACH_X, lz = z - BEACH_Z;
    if (fabsf(lx) > SAND_A * 1.12f || fabsf(lz) > SAND_B * 1.12f) return 0;
    if (sdPool(lx, lz) < 0.1f) return 1;                         // the pool (you can stand on its white edge)
    float dx = lx - HUT_X, dz = lz - HUT_Z;
    if (dx * dx + dz * dz < (2.35f * HUT_S) * (2.35f * HUT_S)) return 1; // the beach bar
    for (int i = 0; i < PALMS; i++) {                            // palm trunks
        dx = lx - palmDef[i][0]; dz = lz - palmDef[i][1];
        if (dx * dx + dz * dz < 0.62f * 0.62f) return 1;
    }
    for (int i = 0; i < 4; i++) {                                // rocks
        dx = lx - rockDef[i][0]; dz = lz - rockDef[i][1];
        if (dx * dx + dz * dz < rockDef[i][2] * rockDef[i][2] * 0.8f) return 1;
    }
    dx = lx - UMB2_X; dz = lz - UMB2_Z;
    if (dx * dx + dz * dz < 0.45f * 0.45f) return 1;             // second umbrella pole
    dx = lx - UMB_X; dz = lz - UMB_Z;
    return dx * dx + dz * dz < 0.45f * 0.45f;                      // umbrella pole
}

// ---- Beach bar stools: press A next to one to sit down and order from the vendor ----
#define STOOL_N 3
#define STOOL_R (1.8f * HUT_S) // how far the stools are from the middle of the bar
#define STOOL_SEAT 0.86f       // seat height in the bar's own units (before the bar is scaled up)
static const float stoolCol[STOOL_N][3] = {{0.95f, 0.25f, 0.25f}, {1.0f, 0.80f, 0.20f}, {0.20f, 0.80f, 0.45f}}; // red, yellow, green
static void stoolPos(int k, float *x, float *z)
{
    float a = (float)M_PI / 6 + k * (float)M_PI / 3;
    *x = BEACH_X + HUT_X + cosf(a) * STOOL_R;
    *z = BEACH_Z + HUT_Z + sinf(a) * STOOL_R;
}
static float stoolSeatY(void) { return BEACH_Y + (1 - HUT_S) * SAND_Y + HUT_S * STOOL_SEAT; }
static int stoolFind(float px, float pz) // the stool you are standing next to (-1 = none)
{
    int best = -1;
    float bd = 1.6f * 1.6f;
    for (int k = 0; k < STOOL_N; k++) {
        float sx, sz;
        stoolPos(k, &sx, &sz);
        float d = (px - sx) * (px - sx) + (pz - sz) * (pz - sz);
        if (d < bd) { bd = d; best = k; }
    }
    return best;
}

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
static int styleWall, styleFloor, styleCeil; // wall / floor / ceiling colours of your room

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


// A room to a file. st = its three style numbers.
static int saveSetFile(const char *path, const char *magic, const Placed *pl, const int *st)
{
    mkdir("sdmc:/3ds", 0777);
    mkdir(SAVE_DIR, 0777);
    FILE *f = fopen(path, "wb");
    if (!f) return 0;
    int n = 0;
    for (int i = 0; i < MAX_PLACED; i++) if (pl[i].type >= 0) n++;
    unsigned char head[9] = {(unsigned char)magic[0], (unsigned char)magic[1], (unsigned char)magic[2], (unsigned char)magic[3], 1,
                             (unsigned char)st[0], (unsigned char)st[1], (unsigned char)st[2], (unsigned char)n};
    int ok = fwrite(head, 1, 9, f) == 9;
    for (int i = 0; i < MAX_PLACED && ok; i++) {
        if (pl[i].type < 0) continue;
        unsigned char t = (unsigned char)pl[i].type;
        float v[3] = {pl[i].x, pl[i].z, pl[i].rot};
        ok = fwrite(&t, 1, 1, f) == 1 && fwrite(v, sizeof(float), 3, f) == 3;
    }
    fclose(f);
    return ok;
}

static int saveRoom(void)
{
    int st[3] = {styleWall, styleFloor, styleCeil};
    return saveSetFile(SAVE_FILE, "BHRM", placed, st);
}

// ---- Settings (graphics) ------------------------------------------------------
#define SETTINGS_FILE SAVE_DIR "/settings.sav"
static int gfxHD = 0; // 0 = Standard, 1 = HD
static int musicOn = 1; // background music on / off

static void saveSettings(void)
{
    mkdir("sdmc:/3ds", 0777);
    mkdir(SAVE_DIR, 0777);
    FILE *f = fopen(SETTINGS_FILE, "wb");
    if (!f) return;
    unsigned char d[6] = {'B', 'H', 'S', 2, (unsigned char)gfxHD, (unsigned char)musicOn};
    fwrite(d, 1, 6, f);
    fclose(f);
}

static void loadSettings(void)
{
    FILE *f = fopen(SETTINGS_FILE, "rb");
    if (!f) return;
    unsigned char d[6];
    int n = (int)fread(d, 1, 6, f);
    if (n >= 5 && memcmp(d, "BHS", 3) == 0 && (d[3] == 1 || d[3] == 2)) {
        gfxHD = d[4] ? 1 : 0;
        if (d[3] == 2 && n == 6) musicOn = d[5] ? 1 : 0;
    }
    fclose(f);
}

static int loadSetFile(const char *path, const char *magic, Placed *pl, int *st)
{
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    unsigned char head[9];
    if (fread(head, 1, 9, f) != 9 || memcmp(head, magic, 4) != 0 || head[4] != 1 ||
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
    memcpy(pl, tmp, sizeof(tmp));
    st[0] = head[5]; st[1] = head[6]; st[2] = head[7];
    return 1;
}

static int loadRoom(void)
{
    int st[3];
    if (!loadSetFile(SAVE_FILE, "BHRM", placed, st)) return 0;
    styleWall = st[0]; styleFloor = st[1]; styleCeil = st[2];
    for (int i = 0; i < MAX_PLACED; i++) if (placed[i].type >= 0) furnClamp(i);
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

// The ground is flattened around the house
static float height(float x, float z)
{
    float dx = (x - HX) / (8.0f * HS), dz = (z - (HZ + 2.2f * HS)) / (6.5f * HS);
    float w = 1 - smooth01((sqrtf(dx * dx + dz * dz) - 0.9f) / 0.45f);
    float h = mix(heightRaw(x, z), padY, w);
    float mx = (x - MALL_X) / ((MALL_HW + MALL_PLINTH) * 1.45f), mz = (z - MALL_Z) / ((MALL_HD + MALL_PLINTH) * 1.45f);
    h = mix(h, mallY, 1 - smooth01((sqrtf(mx * mx + mz * mz) - 1.0f) / 0.55f)); // flat ground under the mall
    // flat ground under the beach (fading into the hills over 6 units)
    float bxo = fmaxf(fabsf(x - BEACH_X) - (SAND_A * 1.12f + 3.0f), 0.0f), bzo = fmaxf(fabsf(z - BEACH_Z) - (SAND_B * 1.12f + 3.0f), 0.0f);
    float w3 = 1 - smooth01(sqrtf(bxo * bxo + bzo * bzo) / 8.0f);
    return mix(h, BEACH_Y, w3);
}

// Is this spot inside the house, its path or its pond? (no grass there, and you can't walk through)
static int inZone(float x, float z)
{
    if (onSand(x, z, 0.4f) || onBoardwalk(x - BEACH_X, z - BEACH_Z, 0.35f)) return 1; // the beach
    if (fabsf(x - MALL_X) < MALL_HW + MALL_PLINTH + 0.4f && fabsf(z - MALL_Z) < MALL_HD + MALL_PLINTH + 0.4f) return 1; // the mall and its plaza
    float lx = (x - HX) / HS, lz = (z - HZ) / HS;
    if (lx > -3.7f && lx < 3.7f && lz > -2.8f && lz < 2.6f) return 1;
    if (lx > -0.4f && lx < 1.7f && lz > 2.0f && lz < 7.7f) return 1;
    float ex = lx + 4.6f, ez = lz - 3.9f;
    return ex * ex + ez * ez < 4.0f;
}

static int blocked(float x, float z)
{
    if (beachBlocked(x, z)) return 1;
    if (fabsf(x - MALL_X) < MALL_HW && fabsf(z - MALL_Z) < MALL_HD) return 1; // the mall (the plaza around it is walkable)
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

// The hall inside the mall (inside == 2): where you can walk, and what is in the way
#define MI_PX 8.0f
#define MI_ZMIN (-12.0f)
#define MI_ZMAX 3.6f
static const float miPlant[4][2] = {{-7.0f, 1.5f}, {7.0f, 1.5f}, {-7.0f, -9.5f}, {7.0f, -9.5f}};
static int blockedMall(float x, float z)
{
    float dz = z + 6.0f;
    if (x * x + dz * dz < 3.8f * 3.8f) return 1;                       // the fountain
    for (int i = 0; i < 4; i++) {                                       // plants
        float px = x - miPlant[i][0], pz = z - miPlant[i][1];
        if (px * px + pz * pz < 1.3f * 1.3f) return 1;
    }
    if (fabsf(z + 1.0f) < 0.75f && fabsf(x) > 1.3f && fabsf(x) < 4.7f) return 1; // the two benches
    return 0;
}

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
    add(x, height(x, z) - poolDip(x, z), z, c[0], c[1], c[2]);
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


// ---- Bubble Beach: building it ---------------------------------------------------------
static float bhash(int n) { n = (n << 13) ^ n; return ((n * (n * n * 15731 + 789221) + 1376312589) & 0x7fffffff) / 2147483647.0f; }

// Flat round top
static void pdisc(float cx, float y, float cz, float r, int seg, float cr, float cg, float cb)
{
    float col[3];
    glossy(0, 1, 0, cr, cg, cb, col);
    for (int i = 0; i < seg; i++) {
        float a0 = 2 * (float)M_PI * i / seg, a1 = 2 * (float)M_PI * (i + 1) / seg;
        addT(cx, y, cz, col[0], col[1], col[2]);
        addT(cx + cosf(a1) * r, y, cz + sinf(a1) * r, col[0], col[1], col[2]);
        addT(cx + cosf(a0) * r, y, cz + sinf(a0) * r, col[0], col[1], col[2]);
    }
}

// One side of a round thing between angles a0 and a1: a wall (r0 == r1) or a slice of a cone
static void coneBand(float cx, float cz, float r0, float y0, float r1, float y1, float a0, float a1,
                     float cr, float cg, float cb)
{
    float am = (a0 + a1) * 0.5f, h = y1 - y0;
    float col[3];
    glossy(cosf(am) * h, r0 - r1, sinf(am) * h, cr, cg, cb, col);
    float c0 = cosf(a0), s0 = sinf(a0), c1 = cosf(a1), s1 = sinf(a1);
    addT(cx + c0 * r0, y0, cz + s0 * r0, col[0], col[1], col[2]);
    addT(cx + c1 * r0, y0, cz + s1 * r0, col[0], col[1], col[2]);
    addT(cx + c1 * r1, y1, cz + s1 * r1, col[0], col[1], col[2]);
    addT(cx + c0 * r0, y0, cz + s0 * r0, col[0], col[1], col[2]);
    addT(cx + c1 * r1, y1, cz + s1 * r1, col[0], col[1], col[2]);
    addT(cx + c0 * r1, y1, cz + s0 * r1, col[0], col[1], col[2]);
}

// A tube between two points (the rings stay level, so it can lean a little)
static void slantTube(const float *p0, const float *p1, float r0, float r1, int sides, float cr, float cg, float cb)
{
    for (int i = 0; i < sides; i++) {
        float a0 = 2 * (float)M_PI * i / sides, a1 = 2 * (float)M_PI * (i + 1) / sides, am = (a0 + a1) * 0.5f;
        float col[3];
        glossy(cosf(am), 0.15f, sinf(am), cr, cg, cb, col);
        float c0 = cosf(a0), s0 = sinf(a0), c1 = cosf(a1), s1 = sinf(a1);
        addT(p0[0] + c0 * r0, p0[1], p0[2] + s0 * r0, col[0], col[1], col[2]);
        addT(p0[0] + c1 * r0, p0[1], p0[2] + s1 * r0, col[0], col[1], col[2]);
        addT(p1[0] + c1 * r1, p1[1], p1[2] + s1 * r1, col[0], col[1], col[2]);
        addT(p0[0] + c0 * r0, p0[1], p0[2] + s0 * r0, col[0], col[1], col[2]);
        addT(p1[0] + c1 * r1, p1[1], p1[2] + s1 * r1, col[0], col[1], col[2]);
        addT(p1[0] + c0 * r1, p1[1], p1[2] + s0 * r1, col[0], col[1], col[2]);
    }
}

// A squashed or stretched ball
static void ellPoint(float cx, float cy, float cz, float rx, float ry, float rz, int i, int j, int rows, int cols,
                     float r, float g, float b)
{
    float a = (float)M_PI * i / rows, t = 2 * (float)M_PI * j / cols;
    float ux = sinf(a) * cosf(t), uy = cosf(a), uz = sinf(a) * sinf(t);
    float col[3];
    glossy(ux / rx, uy / ry, uz / rz, r, g, b, col);
    addT(cx + ux * rx, cy + uy * ry, cz + uz * rz, col[0], col[1], col[2]);
}

static void ell(float cx, float cy, float cz, float rx, float ry, float rz, int rows, int cols, float r, float g, float b)
{
#define EP(i, j) ellPoint(cx, cy, cz, rx, ry, rz, i, j, rows, cols, r, g, b)
    for (int i = 0; i < rows; i++)
        for (int j = 0; j < cols; j++) {
            EP(i, j); EP(i + 1, j); EP(i + 1, j + 1);
            EP(i, j); EP(i + 1, j + 1); EP(i, j + 1);
        }
#undef EP
}

// Distance from the middle of the pool to where sdPool == target, going in direction (c, s)
static float poolRay(float c, float s, float target)
{
    float lo = 0, hi = 30;
    for (int k = 0; k < 24; k++) {
        float m = (lo + hi) * 0.5f;
        if (sdPool(c * m, s * m) < target) lo = m; else hi = m;
    }
    return (lo + hi) * 0.5f;
}

#define BEACH_SEG 72 // steps around the pool for the sand and the pool edge

// Soft white sand with faint wind ripples, a little darker (wet) next to the pool
static void sandCol(float lx, float lz, float u, float *o)
{
    float v = 0.022f * sinf(lx * 1.3f + lz * 0.7f) + 0.018f * sinf(lz * 2.1f - lx * 0.5f) + 0.012f * sinf(lx * 3.7f + lz * 2.9f);
    float rip = 0.035f * (0.5f + 0.5f * sinf(lx * 2.0f + 0.8f * sinf(lz * 0.9f)));
    float wet = powf(1.0f - u, 5.0f) * 0.55f;
    float edge = smooth01((u - 0.85f) / 0.15f) * 0.5f; // the outer edge blends a little towards the grass
    o[0] = mix(mix(1.00f, 0.86f, wet), 0.86f, edge) + v - rip;
    o[1] = mix(mix(0.97f, 0.86f, wet), 0.88f, edge) + v - rip;
    o[2] = mix(mix(0.88f, 0.80f, wet), 0.62f, edge) + v * 0.8f - rip;
}

static void buildSand(void)
{
    const int K = 8;
    for (int i = 0; i < BEACH_SEG; i++) {
        float pp[2][9][2], pc[2][9][3];
        for (int e = 0; e < 2; e++) {
            float a = 2 * (float)M_PI * (i + e) / BEACH_SEG, c = cosf(a), s = sinf(a);
            float r0 = poolRay(c, s, POOL_RIM) - 0.02f, r1 = sandR(a);
            for (int k = 0; k <= K; k++) {
                float u = (float)k / K;
                float r = mix(r0, r1, powf(u, 1.25f));
                pp[e][k][0] = c * r; pp[e][k][1] = s * r;
                sandCol(c * r, s * r, u, pc[e][k]);
            }
        }
        for (int k = 0; k < K; k++) {
#define SV(e, kk) addT(pp[e][kk][0], SAND_Y, pp[e][kk][1], pc[e][kk][0], pc[e][kk][1], pc[e][kk][2])
            SV(0, k); SV(1, k); SV(1, k + 1);
            SV(0, k); SV(1, k + 1); SV(0, k + 1);
#undef SV
        }
    }
}

// The white edge around the pool, its tiled inner wall, and the little step down to the sand
static void buildPoolEdge(void)
{
    for (int i = 0; i < BEACH_SEG; i++) {
        float in[2][2], out[2][2];
        for (int e = 0; e < 2; e++) {
            float a = 2 * (float)M_PI * (i + e) / BEACH_SEG, c = cosf(a), s = sinf(a);
            float ri = poolRay(c, s, 0.0f), ro = poolRay(c, s, POOL_RIM);
            in[e][0] = c * ri; in[e][1] = s * ri;
            out[e][0] = c * ro; out[e][1] = s * ro;
        }
        // flat top: bright white, with a pale aqua line along the water
        float wt[3], aq[3];
        glossy(0, 1, 0.25f, 0.97f, 0.99f, 1.0f, wt);
        glossy(0, 1, 0.25f, 0.70f, 0.93f, 1.0f, aq);
        addT(in[0][0], RIM_Y, in[0][1], aq[0], aq[1], aq[2]);
        addT(in[1][0], RIM_Y, in[1][1], aq[0], aq[1], aq[2]);
        addT(out[1][0], RIM_Y, out[1][1], wt[0], wt[1], wt[2]);
        addT(in[0][0], RIM_Y, in[0][1], aq[0], aq[1], aq[2]);
        addT(out[1][0], RIM_Y, out[1][1], wt[0], wt[1], wt[2]);
        addT(out[0][0], RIM_Y, out[0][1], wt[0], wt[1], wt[2]);
        // outer side down to the sand
        float ex = out[1][0] - out[0][0], ez = out[1][1] - out[0][1], col[3];
        glossy(ez, 0.1f, -ex, 0.93f, 0.96f, 1.0f, col);
        if (col[0] < 0.7f) glossy(-ez, 0.1f, ex, 0.93f, 0.96f, 1.0f, col);
        addT(out[0][0], SAND_Y - 0.02f, out[0][1], col[0], col[1], col[2]);
        addT(out[1][0], SAND_Y - 0.02f, out[1][1], col[0], col[1], col[2]);
        addT(out[1][0], RIM_Y, out[1][1], col[0], col[1], col[2]);
        addT(out[0][0], SAND_Y - 0.02f, out[0][1], col[0], col[1], col[2]);
        addT(out[1][0], RIM_Y, out[1][1], col[0], col[1], col[2]);
        addT(out[0][0], RIM_Y, out[0][1], col[0], col[1], col[2]);
        // inner wall: little aqua tiles, light at the top and deeper blue under the water
        float tint = (i & 1) ? 1.0f : 0.94f;
        float top[3] = {0.80f * tint, 0.96f * tint, 1.0f}, bot[3] = {0.10f, 0.55f, 0.90f};
        float yb = WATER_Y - 0.45f;
        addT(in[0][0], RIM_Y, in[0][1], top[0], top[1], top[2]);
        addT(in[1][0], RIM_Y, in[1][1], top[0], top[1], top[2]);
        addT(in[1][0], yb, in[1][1], bot[0], bot[1], bot[2]);
        addT(in[0][0], RIM_Y, in[0][1], top[0], top[1], top[2]);
        addT(in[1][0], yb, in[1][1], bot[0], bot[1], bot[2]);
        addT(in[0][0], yb, in[0][1], bot[0], bot[1], bot[2]);
    }
}

// The water: a grid inside the pool. Its corners are pulled in to the round edge.
static float wLX[(WATER_NX + 1) * (WATER_NZ + 1)], wLZ[(WATER_NX + 1) * (WATER_NZ + 1)];
static float wDeep[(WATER_NX + 1) * (WATER_NZ + 1)], wEdge[(WATER_NX + 1) * (WATER_NZ + 1)];
static float wY[(WATER_NX + 1) * (WATER_NZ + 1)], wC[(WATER_NX + 1) * (WATER_NZ + 1)][3];

// Fast sine from a table (the water needs a few thousand of them every frame)
#define WSIN_N 2048
static float wsinTab[WSIN_N];
static inline float wsin(float x) { return wsinTab[(int)(x * (WSIN_N / 6.2831853f)) & (WSIN_N - 1)]; }

// ---- Ripples: white rings that spread out on the water around a swimmer ----
#define RIP_N 10
#define RIP_LIFE 45
typedef struct { float x, z, str; int age; } Ripple; // x, z in beach units; str 0 = unused
static Ripple rip[RIP_N];
static int ripNext;
static void addRipple(float x, float z, float str)
{
    Ripple *r = &rip[ripNext];
    ripNext = (ripNext + 1) % RIP_N;
    r->x = x - BEACH_X; r->z = z - BEACH_Z; r->str = str; r->age = 0;
}

// Called every frame while you are outside: moving light patterns (caustics), sparkles, foam
// along the edge and gentle waves. Shallow water is bright turquoise, the deep middle is blue.
static void beachWater(float t, float camx, float camz)
{
    float ddx = BEACH_X - camx, ddz = BEACH_Z - camz;
    if (ddx * ddx + ddz * ddz > 80.0f * 80.0f) return; // too far away to see it move
    float T = t * 0.9f;
    const int NV = (WATER_NX + 1) * (WATER_NZ + 1);
    float rr[RIP_N], rs[RIP_N]; // radius and strength of each ripple right now
    int ri[RIP_N], rn = 0;
    for (int k = 0; k < RIP_N; k++) {
        if (rip[k].str <= 0) continue;
        if (++rip[k].age >= RIP_LIFE) { rip[k].str = 0; continue; }
        ri[rn] = k;
        rr[rn] = 0.55f + rip[k].age * 0.05f;
        rs[rn] = rip[k].str * (1.0f - (float)rip[k].age / RIP_LIFE);
        rn++;
    }
    for (int v = 0; v < NV; v++) {
        float x = wLX[v], z = wLZ[v], deep = wDeep[v], in = wEdge[v];
        float a = x * 1.55f + 1.25f * wsin(z * 1.20f + T * 0.80f) + T * 0.65f;
        float b = z * 1.85f + 1.15f * wsin(x * 1.05f - T * 0.70f) - T * 0.55f;
        float c = (x - z) * 1.15f + 0.9f * wsin((x + z) * 0.8f + T * 0.5f) + T * 0.45f;
        float f = wsin(a) + wsin(b) + 0.7f * wsin(c);
        float cau = 1 - clamp01(fabsf(f) * 0.85f);
        cau = cau * cau * cau;
        float sp = wsin(x * 4.1f + T * 2.3f) * wsin(z * 3.6f - T * 2.0f) * wsin((x + z) * 2.7f - T * 1.4f);
        sp = sp > 0.70f ? (sp - 0.70f) * 3.3f : 0;
        float foam = in < 0.32f ? (1 - in / 0.32f) * (0.50f + 0.25f * wsin(x * 3.0f + z * 2.0f + T * 2.0f)) : 0;
        float r = mix(0.40f, 0.00f, deep), g = mix(0.95f, 0.52f, deep), bl = mix(1.00f, 0.94f, deep);
        float k = 0.55f - 0.22f * deep; // the light patterns show more where the water is shallow
        r += cau * k * 0.85f; g += cau * k; bl += cau * k * 0.6f;
        float wx = BEACH_X + x - camx, wz = BEACH_Z + z - camz; // far away it reflects the sky
        float far = clamp01((sqrtf(wx * wx + wz * wz) - 6.0f) / 28.0f) * 0.45f;
        r = mix(r, 0.62f, far); g = mix(g, 0.88f, far); bl = mix(bl, 1.0f, far);
        r += foam + sp; g += foam + sp; bl += foam + sp;
        float ring = 0;
        for (int k = 0; k < rn; k++) {
            float dx = x - rip[ri[k]].x, dz = z - rip[ri[k]].z, d2 = dx * dx + dz * dz;
            float lo = rr[k] - 0.45f, hi = rr[k] + 0.45f;
            if (d2 >= hi * hi || (lo > 0 && d2 <= lo * lo)) continue;
            ring += rs[k] * (1.0f - fabsf(sqrtf(d2) - rr[k]) / 0.45f);
        }
        r += ring * 0.75f; g += ring * 0.65f; bl += ring * 0.45f;
        wC[v][0] = clamp01(r); wC[v][1] = clamp01(g); wC[v][2] = clamp01(bl);
        wY[v] = WATER_Y + (0.025f * (wsin(a * 0.8f) + wsin(b * 0.7f)) + 0.07f * fminf(ring, 1.0f)) * clamp01(in / 0.4f);
    }
    Vertex *o = vbo + waterStart;
    for (int j = 0; j < WATER_NZ; j++)
        for (int i = 0; i < WATER_NX; i++) {
            int v00 = j * (WATER_NX + 1) + i, v10 = v00 + 1, v01 = v00 + WATER_NX + 1, v11 = v01 + 1;
            int q[6] = {v00, v10, v11, v00, v11, v01};
            for (int n = 0; n < 6; n++) {
                int v = q[n];
                o->pos[0] = BEACH_X + wLX[v]; o->pos[1] = wY[v]; o->pos[2] = BEACH_Z + wLZ[v];
                o->color[0] = wC[v][0]; o->color[1] = wC[v][1]; o->color[2] = wC[v][2];
                o++;
            }
        }
    GSPGPU_FlushDataCache(vbo + waterStart, WATER_VERTS * sizeof(Vertex));
}

static void buildWater(void)
{
    for (int i = 0; i < WSIN_N; i++) wsinTab[i] = sinf(6.2831853f * (i + 0.5f) / WSIN_N);
    for (int j = 0; j <= WATER_NZ; j++)
        for (int i = 0; i <= WATER_NX; i++) {
            int v = j * (WATER_NX + 1) + i;
            float lx = -POOL_HW + 2 * POOL_HW * i / WATER_NX, lz = -POOL_HD + 2 * POOL_HD * j / WATER_NZ;
            float cx = POOL_HW - POOL_RAD, cz = POOL_HD - POOL_RAD;
            float ox = fabsf(lx) - cx, oz = fabsf(lz) - cz;
            if (ox > 0 && oz > 0) {
                float l = sqrtf(ox * ox + oz * oz);
                if (l > POOL_RAD) {
                    float k = POOL_RAD / l;
                    lx = copysignf(cx + ox * k, lx);
                    lz = copysignf(cz + oz * k, lz);
                }
            }
            wLX[v] = lx; wLZ[v] = lz;
            float in = fmaxf(-sdPool(lx, lz), 0.0f);
            wEdge[v] = in;
            // deep in the middle, with a shallow end on the right (like a beach entry)
            wDeep[v] = smooth01(in / (1.7f * BEACH_K)) * mix(1.0f, 0.38f, smooth01((lx / BEACH_K - 1.0f) / 2.4f));
        }
    waterStart = count;
    for (int k = 0; k < WATER_VERTS; k++) add(0, 0, 0, 0, 0, 0); // filled in by beachWater()
}

static void buildBoardwalk(void)
{
    const float BL[3] = {0.15f, 0.58f, 0.97f};
    // the long piece: planks across it, one after another
    for (int k = 0; walkRect[0][0] + k * 0.34f < walkRect[0][2] - 0.1f; k++) {
        float x = walkRect[0][0] + k * 0.34f, sh = 0.86f + 0.14f * bhash(k * 7 + 1);
        box(x, 0.13f, walkRect[0][1], x + 0.30f, 0.21f, walkRect[0][3], 0.84f * sh, 0.64f * sh, 0.43f * sh);
    }
    // the short piece up to the beach bar
    for (int k = 0; walkRect[1][1] + k * 0.34f < walkRect[1][3] - 0.1f; k++) {
        float z = walkRect[1][1] + k * 0.34f, sh = 0.86f + 0.14f * bhash(k * 11 + 5);
        box(walkRect[1][0], 0.13f, z, walkRect[1][2], 0.21f, z + 0.30f, 0.84f * sh, 0.64f * sh, 0.43f * sh);
    }
    // glossy blue trim along the sides
    box(walkRect[0][0] - 0.08f, 0.09f, walkRect[0][3], walkRect[0][2] + 0.08f, 0.22f, walkRect[0][3] + 0.08f, BL[0], BL[1], BL[2]);
    box(walkRect[1][2], 0.09f, walkRect[0][1] - 0.08f, walkRect[0][2] + 0.08f, 0.22f, walkRect[0][1], BL[0], BL[1], BL[2]);
    box(walkRect[0][2], 0.09f, walkRect[0][1], walkRect[0][2] + 0.08f, 0.22f, walkRect[0][3], BL[0], BL[1], BL[2]);
    box(walkRect[1][0] - 0.08f, 0.09f, walkRect[1][1], walkRect[1][0], 0.22f, walkRect[0][3] + 0.08f, BL[0], BL[1], BL[2]);
    box(walkRect[1][2], 0.09f, walkRect[1][1], walkRect[1][2] + 0.08f, 0.22f, walkRect[0][1], BL[0], BL[1], BL[2]);
}

// The beach bar: a round wooden deck, a colourful counter with stools and a two-layer straw roof
static void buildHut(void)
{
    const float hx = HUT_X, hz = HUT_Z, W[3] = {0.96f, 0.98f, 1.0f};
    // deck: planks cut to a circle
    for (int i = 0; i < 24; i++)
        coneBand(hx, hz, 2.5f, SAND_Y - 0.02f, 2.5f, 0.19f, 2 * (float)M_PI * i / 24, 2 * (float)M_PI * (i + 1) / 24, 0.66f, 0.48f, 0.30f);
    for (int k = 0; k < 16; k++) {
        float x0 = -2.5f + k * 5.0f / 16, x1 = x0 + 5.0f / 16 - 0.03f;
        float z0 = sqrtf(fmaxf(6.25f - x0 * x0, 0)), z1 = sqrtf(fmaxf(6.25f - x1 * x1, 0));
        float sh = 0.88f + 0.12f * bhash(k * 3 + 17), col[3];
        glossy(0, 1, 0, 0.84f * sh, 0.65f * sh, 0.44f * sh, col);
        addT(hx + x0, 0.19f, hz - z0, col[0], col[1], col[2]);
        addT(hx + x1, 0.19f, hz - z1, col[0], col[1], col[2]);
        addT(hx + x1, 0.19f, hz + z1, col[0], col[1], col[2]);
        addT(hx + x0, 0.19f, hz - z0, col[0], col[1], col[2]);
        addT(hx + x1, 0.19f, hz + z1, col[0], col[1], col[2]);
        addT(hx + x0, 0.19f, hz + z0, col[0], col[1], col[2]);
    }
    // posts
    for (int k = 0; k < 6; k++) {
        float a = k * (float)M_PI / 3;
        tube(hx + cosf(a) * 2.15f, 0.19f, 2.8f, hz + sinf(a) * 2.15f, 0.13f, 0.10f, 7, 0.58f, 0.40f, 0.24f);
    }
    // counter with glossy coloured panels, white top, two drinks
    static const float pan[4][3] = {{0.30f, 0.78f, 1.0f}, {0.50f, 0.90f, 0.35f}, {1.0f, 0.72f, 0.28f}, {0.70f, 0.55f, 0.98f}};
    for (int i = 0; i < 12; i++)
        coneBand(hx, hz, 1.3f, 0.19f, 1.3f, 1.18f, 2 * (float)M_PI * i / 12, 2 * (float)M_PI * (i + 1) / 12, pan[i & 3][0], pan[i & 3][1], pan[i & 3][2]);
    tube(hx, 1.18f, 1.28f, hz, 1.45f, 1.45f, 16, W[0], W[1], W[2]);
    pdisc(hx, 1.28f, hz, 1.45f, 16, W[0], W[1], W[2]);
    tube(hx + 0.4f, 1.28f, 1.52f, hz + 1.0f, 0.09f, 0.11f, 8, 1.0f, 0.62f, 0.18f);
    tube(hx - 0.3f, 1.28f, 1.52f, hz + 1.05f, 0.09f, 0.11f, 8, 0.30f, 0.85f, 0.95f);
    ball(hx + 0.4f, 1.56f, hz + 1.0f, 0.05f, 3, 5, 0.4f, 0.9f, 0.3f);
    // stools facing the pool
    for (int k = 0; k < 3; k++) {
        float a = (float)M_PI / 6 + k * (float)M_PI / 3, sx = hx + cosf(a) * 1.8f, sz = hz + sinf(a) * 1.8f;
        tube(sx, 0.19f, 0.76f, sz, 0.05f, 0.05f, 6, W[0], W[1], W[2]);
        tube(sx, 0.76f, 0.86f, sz, 0.28f, 0.28f, 10, stoolCol[k][0], stoolCol[k][1], stoolCol[k][2]);
        pdisc(sx, 0.86f, sz, 0.28f, 10, stoolCol[k][0], stoolCol[k][1], stoolCol[k][2]);
    }
    // the vendor behind the counter: plain yellow head and upper body, only a red flower in her hair (she faces the stools)
    {
        const float sk[3] = {1.0f, 0.82f, 0.18f};
        float a0[3] = {hx - 0.40f, 1.66f, hz}, a1[3] = {hx - 0.46f, 1.32f, hz + 0.62f};
        float b0[3] = {hx + 0.40f, 1.66f, hz}, b1[3] = {hx + 0.46f, 1.32f, hz + 0.62f};
        ell(hx, 1.50f, hz, 0.44f, 0.40f, 0.30f, 5, 10, sk[0], sk[1], sk[2]);
        slantTube(a0, a1, 0.09f, 0.08f, 6, sk[0], sk[1], sk[2]);
        slantTube(b0, b1, 0.09f, 0.08f, 6, sk[0], sk[1], sk[2]);
        ball(hx - 0.46f, 1.34f, hz + 0.64f, 0.09f, 4, 6, sk[0], sk[1], sk[2]);
        ball(hx + 0.46f, 1.34f, hz + 0.64f, 0.09f, 4, 6, sk[0], sk[1], sk[2]);
        ball(hx, 2.02f, hz, 0.30f, 6, 10, sk[0], sk[1], sk[2]);
        for (int i = 0; i < 5; i++) { // red flower on the left side of her head
            float fa = i * 2.0f * (float)M_PI / 5 + 0.3f;
            ball(hx - 0.22f + cosf(fa) * 0.10f, 2.28f + sinf(fa) * 0.10f, hz + 0.12f, 0.08f, 4, 6, 0.95f, 0.15f, 0.28f);
        }
        ball(hx - 0.22f, 2.28f, hz + 0.16f, 0.05f, 3, 5, 1.0f, 0.85f, 0.20f);
    }
    // straw roof: dark underside, a lower and an upper layer, each with a ragged fringe
    pdisc(hx, 2.70f, hz, 3.2f, 24, 0.40f, 0.29f, 0.17f);
    for (int tier = 0; tier < 2; tier++) {
        float rB = tier ? 2.45f : 3.2f, yB = tier ? 3.15f : 2.70f, rT = tier ? 0.0f : 1.9f, yT = tier ? 4.45f : 3.30f;
        int n = tier ? 20 : 26;
        for (int i = 0; i < n; i++) {
            float a0 = 2 * (float)M_PI * i / n, a1 = 2 * (float)M_PI * (i + 1) / n;
            float sh = (i & 1 ? 0.88f : 1.0f) * (0.92f + 0.08f * bhash(i * 13 + tier * 101));
            for (int b = 0; b < 2; b++) { // two bands so the straw shading varies up the roof
                float u0 = b * 0.5f, u1 = u0 + 0.5f, sb = b ? 1.04f : 0.96f;
                coneBand(hx, hz, mix(rB, rT, u0), mix(yB, yT, u0), mix(rB, rT, u1), mix(yB, yT, u1), a0, a1,
                         0.88f * sh * sb, 0.73f * sh * sb, 0.48f * sh * sb);
            }
        }
        int fr = n * 2;
        for (int i = 0; i < fr; i++) {
            float a0 = 2 * (float)M_PI * i / fr, a1 = 2 * (float)M_PI * (i + 1) / fr, am = (a0 + a1) * 0.5f;
            float drop = 0.22f + 0.14f * bhash(i * 5 + tier * 37), sh = 0.70f + 0.2f * bhash(i * 9 + 3);
            float col[3];
            glossy(cosf(am), 0.1f, sinf(am), 0.86f * sh, 0.70f * sh, 0.44f * sh, col);
            addT(hx + cosf(a0) * rB, yB + 0.01f, hz + sinf(a0) * rB, col[0], col[1], col[2]);
            addT(hx + cosf(a1) * rB, yB + 0.01f, hz + sinf(a1) * rB, col[0], col[1], col[2]);
            addT(hx + cosf(am) * (rB + 0.04f), yB - drop, hz + sinf(am) * (rB + 0.04f), col[0], col[1], col[2]);
        }
    }
    ball(hx, 4.55f, hz, 0.28f, 7, 10, 0.55f, 0.90f, 1.0f); // a glass bubble on the very top
}

static void buildPalm(const float *d, int seed)
{
    const int S = 9;
    float bx = d[0], bz = d[1], H = d[2], lc = cosf(d[3]), ls = sinf(d[3]), lean = d[4];
    float p[10][3];
    for (int k = 0; k <= S; k++) {
        float u = (float)k / S, off = lean * u * u;
        p[k][0] = bx + lc * off; p[k][1] = SAND_Y - 0.05f + H * u; p[k][2] = bz + ls * off;
    }
    // trunk: rings that get a little thinner towards the top
    for (int k = 0; k < S; k++) {
        float r0 = mix(0.27f, 0.15f, (float)k / S), r1 = mix(0.27f, 0.15f, (float)(k + 1) / S) * 0.86f;
        float sh = (k & 1) ? 1.0f : 0.86f;
        slantTube(p[k], p[k + 1], r0, r1, 8, 0.70f * sh, 0.53f * sh, 0.34f * sh);
    }
    float *T = p[S];
    // coconuts
    for (int k = 0; k < 3; k++) {
        float a = k * 2.1f + seed;
        ball(T[0] + cosf(a) * 0.17f, T[1] - 0.15f, T[2] + sinf(a) * 0.17f, 0.15f, 4, 6, 0.45f, 0.34f, 0.14f);
    }
    // fronds: long arching leaves with a jagged edge
    const int NF = 8, SP = 8;
    for (int f = 0; f < NF; f++) {
        float ang = seed * 0.7f + f * 2 * (float)M_PI / NF + 0.25f * sinf(f * 2.3f + seed);
        float dx = cosf(ang), dz = sinf(ang), sx = -dz, sz = dx;
        float L = 2.5f + 0.35f * sinf(f * 1.7f + seed * 3.0f), lift = 0.85f + 0.25f * sinf(f * 2.9f + seed);
        float sp[9][3], ed[2][9][3];
        for (int i = 0; i <= SP; i++) {
            float u = (float)i / SP;
            sp[i][0] = T[0] + dx * L * u;
            sp[i][1] = T[1] + 0.08f + lift * u - 1.75f * u * u;
            sp[i][2] = T[2] + dz * L * u;
            float w = 0.62f * sinf((float)M_PI * powf(u, 0.8f)) * ((i & 1) ? 1.0f : 0.6f);
            for (int e = 0; e < 2; e++) {
                float sg = e ? -1.0f : 1.0f;
                ed[e][i][0] = sp[i][0] + sx * w * sg - dx * 0.12f * w;
                ed[e][i][1] = sp[i][1] - 0.28f * w;
                ed[e][i][2] = sp[i][2] + sz * w * sg - dz * 0.12f * w;
            }
        }
        for (int e = 0; e < 2; e++) {
            float lt = e ? 0.82f : 1.08f;
            for (int i = 0; i < SP; i++) {
                float u0 = (float)i / SP, u1 = (float)(i + 1) / SP;
                float c0[3] = {mix(0.10f, 0.40f, u0) * lt, mix(0.50f, 0.86f, u0) * lt, mix(0.14f, 0.20f, u0) * lt};
                float c1[3] = {mix(0.10f, 0.40f, u1) * lt, mix(0.50f, 0.86f, u1) * lt, mix(0.14f, 0.20f, u1) * lt};
                float m = 0.10f; // the middle of the leaf is a little lighter
                addT(sp[i][0], sp[i][1], sp[i][2], c0[0] + m, c0[1] + m, c0[2] + m * 0.5f);
                addT(sp[i + 1][0], sp[i + 1][1], sp[i + 1][2], c1[0] + m, c1[1] + m, c1[2] + m * 0.5f);
                addT(ed[e][i + 1][0], ed[e][i + 1][1], ed[e][i + 1][2], c1[0], c1[1], c1[2]);
                addT(sp[i][0], sp[i][1], sp[i][2], c0[0] + m, c0[1] + m, c0[2] + m * 0.5f);
                addT(ed[e][i + 1][0], ed[e][i + 1][1], ed[e][i + 1][2], c1[0], c1[1], c1[2]);
                addT(ed[e][i][0], ed[e][i][1], ed[e][i][2], c0[0], c0[1], c0[2]);
            }
        }
    }
}

// Blue and white beach umbrella with a striped towel under it
static void buildUmbrella(float ux, float uz)
{
    const float W[3] = {0.97f, 0.98f, 1.0f}, B[3] = {0.10f, 0.48f, 0.97f};
    float ta = 0.35f, tc = cosf(ta), ts_ = sinf(ta);
    for (int k = 0; k < 6; k++) { // towel stripes
        const float *c = (k & 1) ? W : (k % 4 == 0 ? B : (const float[3]){0.30f, 0.85f, 0.95f});
        float z0 = -1.05f + k * 0.35f, z1 = z0 + 0.35f;
        float px[4] = {-0.5f, 0.5f, 0.5f, -0.5f}, pz[4] = {z0, z0, z1, z1}, wx[4], wz[4];
        for (int n = 0; n < 4; n++) { wx[n] = ux + 0.4f + px[n] * tc - pz[n] * ts_; wz[n] = uz + 0.2f + px[n] * ts_ + pz[n] * tc; }
        float y = SAND_Y + 0.015f;
        addT(wx[0], y, wz[0], c[0], c[1], c[2]); addT(wx[1], y, wz[1], c[0], c[1], c[2]); addT(wx[2], y, wz[2], c[0], c[1], c[2]);
        addT(wx[0], y, wz[0], c[0], c[1], c[2]); addT(wx[2], y, wz[2], c[0], c[1], c[2]); addT(wx[3], y, wz[3], c[0], c[1], c[2]);
    }
    tube(ux, SAND_Y, 3.1f, uz, 0.05f, 0.05f, 6, W[0], W[1], W[2]);
    const int n = 16;
    for (int i = 0; i < n; i++) {
        float a0 = 2 * (float)M_PI * i / n, a1 = 2 * (float)M_PI * (i + 1) / n, am = (a0 + a1) * 0.5f;
        const float *c = (i & 1) ? W : B;
        coneBand(ux, uz, 2.1f, 2.55f, 0.0f, 3.1f, a0, a1, c[0], c[1], c[2]);
        float col[3]; // scalloped edge
        glossy(cosf(am), 0.2f, sinf(am), c[0], c[1], c[2], col);
        addT(ux + cosf(a0) * 2.1f, 2.55f, uz + sinf(a0) * 2.1f, col[0], col[1], col[2]);
        addT(ux + cosf(a1) * 2.1f, 2.55f, uz + sinf(a1) * 2.1f, col[0], col[1], col[2]);
        addT(ux + cosf(am) * 2.02f, 2.40f, uz + sinf(am) * 2.02f, col[0], col[1], col[2]);
    }
    ball(ux, 3.12f, uz, 0.08f, 4, 6, W[0], W[1], W[2]);
}

static void buildBeachBall(float cx, float cz, float rad)
{
    static const float st[3][3] = {{1.0f, 0.22f, 0.20f}, {0.15f, 0.50f, 1.0f}, {1.0f, 0.85f, 0.10f}};
    const int rows = 8, cols = 12;
    float cy = SAND_Y + rad - 0.02f;
    for (int i = 0; i < rows; i++)
        for (int j = 0; j < cols; j++) {
            int s = j / 2;
            float r = 1, g = 1, b = 1;
            if (!(s & 1)) { r = st[s / 2][0]; g = st[s / 2][1]; b = st[s / 2][2]; }
            if (i == 0 || i == rows - 1) { r = g = b = 1; } // white caps
#define BBP(ii, jj) ballPoint(cx, cy, cz, rad, ii, jj, rows, cols, r, g, b)
            BBP(i, j); BBP(i + 1, j); BBP(i + 1, j + 1);
            BBP(i, j); BBP(i + 1, j + 1); BBP(i, j + 1);
#undef BBP
        }
}

// Build one piece of scenery bigger: scales everything drawn until the next call around (cx, cz) on the sand
static void beachScale(float cx, float cz, float k)
{
    tx = BEACH_X + (1 - k) * cx; tz = BEACH_Z + (1 - k) * cz;
    ty = BEACH_Y + (1 - k) * SAND_Y; ts = k;
}

static void buildBeach(void)
{
    tx = BEACH_X; ty = BEACH_Y; tz = BEACH_Z; ts = 1;
    buildSand();
    buildPoolEdge();
    buildWater();
    buildBoardwalk();
    beachScale(HUT_X, HUT_Z, HUT_S);
    buildHut();
    for (int i = 0; i < PALMS; i++) {
        beachScale(palmDef[i][0], palmDef[i][1], PALM_S);
        buildPalm(palmDef[i], i * 3 + 1);
    }
    beachScale(UMB_X, UMB_Z, UMB_S);
    buildUmbrella(UMB_X, UMB_Z);
    beachScale(UMB2_X, UMB2_Z, UMB_S);
    buildUmbrella(UMB2_X, UMB2_Z);
    beachScale(BALL_X, BALL_Z, PROP_S);
    buildBeachBall(BALL_X, BALL_Z, 0.38f);
    for (int i = 0; i < 4; i++) { // smooth grey-blue rocks, half sunk into the sand
        float r = rockDef[i][2];
        beachScale(rockDef[i][0], rockDef[i][1], 1.0f);
        ell(rockDef[i][0], SAND_Y - r * 0.25f, rockDef[i][1], r, r * 0.7f, r * 0.85f, 5, 9, 0.66f, 0.72f, 0.80f);
    }
    static const float bush[5][3] = {{-7.5f, -14.0f, 0.9f}, {8.0f, -14.0f, 0.7f}, {18.5f, -9.0f, 0.85f}, {-19.5f, -1.0f, 0.75f}, {11.0f, 13.0f, 0.6f}};
    for (int i = 0; i < 5; i++) { // round tropical bushes along the back
        beachScale(bush[i][0], bush[i][1], PROP_S);
        ball(bush[i][0], SAND_Y + bush[i][2] * 0.55f, bush[i][1], bush[i][2], 6, 8, 0.30f, 0.80f, 0.26f);
    }
    tx = BEACH_X; ty = BEACH_Y; tz = BEACH_Z; ts = 1;
    beachWater(0, BEACH_X, BEACH_Z + 10);
}

// A see-through rainbow behind the beach (drawn with the bubbles, so it glows instead of covering things)
static void buildRainbow(void)
{
    tx = BEACH_X; ty = 0; tz = BEACH_Z; ts = 1;
    static const float rc[9][3] = {{0, 0, 0}, {0.26f, 0.05f, 0.34f}, {0.10f, 0.08f, 0.42f}, {0.00f, 0.24f, 0.46f},
                                   {0.08f, 0.40f, 0.06f}, {0.42f, 0.40f, 0.00f}, {0.46f, 0.22f, 0.00f}, {0.46f, 0.04f, 0.04f}, {0, 0, 0}};
    const float cx = 4.0f, cy = -6.0f, cz = -28.0f, r0 = 24.0f, step = 1.0f;
    const int seg = 40;
    rainbowStart = count;
    for (int b = 0; b < 8; b++) {
        float ra = r0 + b * step, rb = ra + step;
        for (int i = 0; i < seg; i++) {
            float a0 = (float)M_PI * i / seg, a1 = (float)M_PI * (i + 1) / seg;
            const float *ca = rc[b], *cb = rc[b + 1];
            addT(cx + cosf(a0) * ra, cy + sinf(a0) * ra, cz, ca[0], ca[1], ca[2]);
            addT(cx + cosf(a1) * ra, cy + sinf(a1) * ra, cz, ca[0], ca[1], ca[2]);
            addT(cx + cosf(a1) * rb, cy + sinf(a1) * rb, cz, cb[0], cb[1], cb[2]);
            addT(cx + cosf(a0) * ra, cy + sinf(a0) * ra, cz, ca[0], ca[1], ca[2]);
            addT(cx + cosf(a1) * rb, cy + sinf(a1) * rb, cz, cb[0], cb[1], cb[2]);
            addT(cx + cosf(a0) * rb, cy + sinf(a0) * rb, cz, cb[0], cb[1], cb[2]);
        }
    }
    rainbowCount = count - rainbowStart;
}

// A little yellow tang fish (faces +z), drawn several times with its own position every frame
static void buildFish(void)
{
    tx = 0; ty = 0; tz = 0; ts = 1;
    fishStart = count;
    const float Y[3] = {1.0f, 0.86f, 0.10f};
    ell(0, 0, 0, 0.09f, 0.30f, 0.38f, 6, 12, Y[0], Y[1], Y[2]);         // body
    ell(0, -0.04f, 0.33f, 0.045f, 0.07f, 0.12f, 3, 6, Y[0], Y[1], Y[2]); // snout
    float tc[3], fc[3];
    glossy(1, 0.3f, 0.2f, 1.0f, 0.74f, 0.06f, tc);
    glossy(1, 0.5f, 0.0f, 1.0f, 0.80f, 0.08f, fc);
    addT(0, 0, -0.33f, tc[0], tc[1], tc[2]); addT(0, 0.22f, -0.62f, tc[0], tc[1], tc[2]); addT(0, 0.02f, -0.54f, tc[0], tc[1], tc[2]); // tail
    addT(0, 0, -0.33f, tc[0], tc[1], tc[2]); addT(0, 0.02f, -0.54f, tc[0], tc[1], tc[2]); addT(0, -0.22f, -0.62f, tc[0], tc[1], tc[2]);
    addT(0, 0.26f, 0.12f, fc[0], fc[1], fc[2]); addT(0, 0.37f, -0.12f, fc[0], fc[1], fc[2]); addT(0, 0.18f, -0.30f, fc[0], fc[1], fc[2]); // fins
    addT(0, -0.26f, 0.08f, fc[0], fc[1], fc[2]); addT(0, -0.35f, -0.14f, fc[0], fc[1], fc[2]); addT(0, -0.18f, -0.30f, fc[0], fc[1], fc[2]);
    for (int s = -1; s <= 1; s += 2) { // eyes with a white shine
        ball(s * 0.07f, 0.07f, 0.20f, 0.045f, 3, 6, 0.04f, 0.05f, 0.12f);
        ball(s * 0.105f, 0.085f, 0.215f, 0.016f, 2, 4, 1.0f, 1.0f, 1.0f);
    }
    fishCount = count - fishStart;
}

// Where fish i is now: big lazy loops above the beach, at different heights
static void fishAt(int i, float t, float *x, float *y, float *z, float *yaw, float *s)
{
    float dir = (i & 1) ? 1.0f : -1.0f, sp = 0.22f + 0.04f * (i % 3);
    float th = t * sp * dir + i * 0.9f;
    float R1 = (4.0f + 1.1f * i) * 1.7f, R2 = (2.6f + 0.8f * i) * 1.7f;
    float cx = BEACH_X + 1.2f * ((i % 3) - 1), cz = BEACH_Z - 3.0f;
    *x = cx + cosf(th) * R1;
    *z = cz + sinf(th) * R2;
    *y = BEACH_Y + 5.2f + (i % 4) * 1.1f + 0.45f * sinf(t * 0.9f + i);
    float vx = -sinf(th) * R1 * dir, vz = cosf(th) * R2 * dir;
    *yaw = atan2f(vx, vz) + 0.15f * sinf(t * 6.0f + i * 1.3f); // a little tail wiggle
    *s = 0.95f + 0.15f * (i % 4);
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

// CHAR_MESH_BEGIN
// ---- Your chibi: body parts and items --------------------------
// The body is made of 6 separate floating parts (head, body, 2 arms, 2 legs), so each part can be moved,
// resized and turned on its own. Clothes are "shells" copied from the body mesh and puffed out a little;
// accessories are small shapes built in code. Lighting is baked per vertex and redone whenever the character
// turns or changes.
#define CPI 3.14159265f
enum { P_HEAD, P_BODY, P_LARM, P_RARM, P_LLEG, P_RLEG, P_N };
enum { W_HEADSET, W_HAIR, W_GLASSES, W_TIE, W_BAG, W_BOWL, W_DOLPHIN, W_NECKLACE, W_BUDDY, W_N };
#define SAVE_SLOTS 7  // the first item slots live in wst / wcol of the save file...
#define SAVE_XSLOTS 8 // ...and the rest in xst / xcol (added later, so older save files still load)
enum { S_WHITE = 4, S_DARK = 5, S_PINK = 6, S_ORANGE, S_LIME, S_AQUA, S_BLUE, S_SUN, S_N }; // fixed colours
typedef struct { float off[3], rot[3], size, ax[3]; } PartCfg; // rot: x, y, z (radians)
static PartCfg pcfg[P_N];
static unsigned char pcol[P_N], eyeCol, wearSt[W_N], wearCol[W_N];
static int mirrorOn = 1, charDirty = 1, swingOn = 1;

// ---- Bubble wallet and shop: popped bubbles are the money ----
#define SHOP_N 4
#define COINS_MAX 999999
static int coins, walletDirty;  // bubbles you have popped and not spent yet
static unsigned int shopOwned;  // bit i = the item in slot i has been bought
typedef struct { int slot, price; const char *name, *shortName, *where, *desc; } ShopItem;
static const ShopItem shopList[SHOP_N] = {
    {W_NECKLACE, 100, "Water Drop Necklace", "Water Drop", "Neck", "A bead chain with a water drop"},
    {W_BOWL, 150, "Goldfish Bowl Hat", "Fish Bowl", "Head", "A goldfish swims on your head"},
    {W_BUDDY, 200, "Bubble Buddy", "Buddy", "Floats by you", "A bubble friend that floats by you"},
    {W_DOLPHIN, 250, "Dolphin Backpack", "Dolphin", "Back", "A dolphin that hugs your back"}};
static int wearOwned(int i) { return i < W_BOWL || ((shopOwned >> i) & 1); } // the first five items are free
#define GLOSS_MAX 10
#define GLOSS_DEFAULT 5
static int glossLvl = GLOSS_DEFAULT; // 0 = matte .. 10 = super shiny (5 = the original look)
static float charSwing; // walking swing of arms and legs, -1..1
static float camYaw, camYawT, camPitch, camPitchT, camDist = 5.0f, camDistT = 5.0f; // free camera: orbit turn, tilt and distance (T = where it is heading)
static float emRot[P_N][3], emBob, emYaw; // emote pose: extra turn of each part, hop height, spin of the whole character
static float charJumpArm, charJumpLeg; // jump pose: how far the arms are raised (radians) and how much the legs tuck

#define NPAL 41 // 18 classic colours + 23 glossy gradient colours
#define NPAL_OLD 18
static float pal[NPAL][3], palTop[NPAL][3], palBot[NPAL][3]; // pal = main colour, palTop/palBot = the gradient from the top of a part to its bottom
static const float palOld[NPAL_OLD][3] = {
    {0.45f, 0.80f, 1.00f}, {0.15f, 0.40f, 0.95f}, {0.40f, 0.95f, 0.75f}, {0.55f, 0.88f, 0.15f},
    {1.00f, 0.85f, 0.20f}, {1.00f, 0.55f, 0.15f}, {0.95f, 0.20f, 0.25f}, {1.00f, 0.50f, 0.75f},
    {0.60f, 0.35f, 0.95f}, {1.00f, 0.80f, 0.65f}, {0.97f, 0.98f, 1.00f}, {0.12f, 0.16f, 0.30f},
    {0.10f, 0.75f, 0.75f}, {0.50f, 0.30f, 0.15f}, {0.60f, 0.65f, 0.72f}, {0.90f, 0.15f, 0.60f},
    {0.55f, 0.10f, 0.20f}, {0.85f, 0.68f, 0.20f}};
// Glossy gradient colours: top of the part, bottom of the part
static const float palGrad[NPAL - NPAL_OLD][2][3] = {
    {{0.85f, 0.06f, 0.08f}, {0.45f, 0.01f, 0.03f}}, // Crimson
    {{0.80f, 0.18f, 0.40f}, {1.00f, 0.72f, 0.30f}}, // Sunset
    {{0.95f, 0.30f, 0.60f}, {1.00f, 0.90f, 0.55f}}, // Flamingo
    {{0.97f, 0.45f, 0.52f}, {1.00f, 0.85f, 0.88f}}, // Rose
    {{1.00f, 0.80f, 0.10f}, {0.98f, 0.52f, 0.08f}}, // Amber
    {{0.99f, 0.78f, 0.15f}, {1.00f, 0.93f, 0.65f}}, // Lemon
    {{0.70f, 0.85f, 0.45f}, {0.85f, 0.93f, 0.70f}}, // Pistachio
    {{0.10f, 0.50f, 0.08f}, {0.60f, 0.90f, 0.30f}}, // Emerald
    {{0.20f, 0.60f, 0.45f}, {0.80f, 0.97f, 0.35f}}, // Meadow
    {{0.20f, 0.78f, 0.78f}, {0.60f, 0.93f, 0.75f}}, // Lagoon
    {{0.20f, 0.42f, 0.92f}, {0.30f, 0.92f, 0.97f}}, // Azure
    {{0.03f, 0.40f, 0.68f}, {0.25f, 0.75f, 0.92f}}, // Deep Sea
    {{0.55f, 0.30f, 0.72f}, {0.75f, 0.92f, 0.97f}}, // Aurora
    {{0.48f, 0.38f, 0.90f}, {0.88f, 0.86f, 1.00f}}, // Violet
    {{0.55f, 0.08f, 0.50f}, {0.97f, 0.60f, 0.78f}}, // Berry
    {{0.82f, 0.55f, 0.82f}, {0.60f, 0.93f, 0.99f}}, // Orchid
    {{0.98f, 0.45f, 0.56f}, {1.00f, 0.92f, 0.92f}}, // Candy
    {{0.74f, 0.79f, 0.85f}, {0.93f, 0.96f, 0.99f}}, // Pearl
    {{0.35f, 0.38f, 0.40f}, {0.80f, 0.82f, 0.84f}}, // Steel
    {{0.12f, 0.08f, 0.08f}, {0.40f, 0.40f, 0.43f}}, // Onyx
    {{0.40f, 0.72f, 0.98f}, {0.85f, 0.95f, 1.00f}}, // Ice
    {{0.92f, 0.25f, 0.68f}, {0.40f, 0.04f, 0.28f}}, // Magenta Pop
    {{0.40f, 0.65f, 0.08f}, {0.12f, 0.32f, 0.04f}}  // Olive
};
static void palInit(void)
{
    for (int i = 0; i < NPAL; i++)
        for (int k = 0; k < 3; k++) {
            if (i < NPAL_OLD) pal[i][k] = palTop[i][k] = palBot[i][k] = palOld[i][k];
            else {
                palTop[i][k] = palGrad[i - NPAL_OLD][0][k];
                palBot[i][k] = palGrad[i - NPAL_OLD][1][k];
                pal[i][k] = (palTop[i][k] + palBot[i][k]) * 0.5f;
            }
        }
}
static const char *const palName[NPAL] = {"Sky", "Blue", "Mint", "Lime", "Sun", "Orange",
                                          "Red", "Pink", "Purple", "Peach", "White", "Night",
                                          "Teal", "Brown", "Gray", "Magenta", "Maroon", "Gold",
                                          "Crimson", "Sunset", "Flamingo", "Rose", "Amber", "Lemon",
                                          "Pistachio", "Emerald", "Meadow", "Lagoon", "Azure", "Deep Sea",
                                          "Aurora", "Violet", "Berry", "Orchid", "Candy", "Pearl",
                                          "Steel", "Onyx", "Ice", "Magenta Pop", "Olive"};
static const char *const wearNames[W_N][2] = {
    {"None", "Bubble headset"}, {"None", "Wave pigtails"}, {"None", "Splash glasses"},
    {"None", "Ocean tie"}, {"None", "Aquarium bag"}, {"None", "Goldfish bowl hat"}, {"None", "Dolphin backpack"},
    {"None", "Water drop necklace"}, {"None", "Bubble buddy"}};
static const unsigned char wearCount[W_N] = {2, 2, 2, 2, 2, 2, 2, 2, 2};
static const unsigned char wearDefault[W_N] = {1, 12, 1, 3, 3, 0, 1, 0, 0}; // starting colour of each item

// Where each part joins the rest (it turns and scales around this point)
static const float pivot[P_N][3] = {{0, 1.91f, -0.10f},        {0, 0.88f, -0.10f},
                                    {-0.584f, 1.622f, -0.10f}, {0.584f, 1.622f, -0.10f},
                                    {-0.264f, 0.58f, -0.10f},  {0.264f, 0.58f, -0.10f}};
static int partOnBody(int p) { return p == P_HEAD || p == P_LARM || p == P_RARM; } // these follow the body

static float clampR(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

static void charDefaults(void)
{
    for (int p = 0; p < P_N; p++) {
        PartCfg *c = &pcfg[p];
        for (int k = 0; k < 3; k++) { c->off[k] = 0; c->rot[k] = 0; c->ax[k] = 1; }
        c->size = 1;
        pcol[p] = 0;
    }
    eyeCol = 11;
    for (int i = 0; i < W_N; i++) { wearSt[i] = 0; wearCol[i] = wearDefault[i]; }
    mirrorOn = 1;
    swingOn = 1;
    glossLvl = GLOSS_DEFAULT;
}

// ---- Small maths ----
static void mulMat(const float *A, const float *B, float *C)
{
    float T[9];
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) T[i * 3 + j] = A[i * 3] * B[j] + A[i * 3 + 1] * B[3 + j] + A[i * 3 + 2] * B[6 + j];
    for (int i = 0; i < 9; i++) C[i] = T[i];
}

// R = Ry * Rx * Rz  (the same order the 3DS matrices are applied in)
static void rotMat(float rx, float ry, float rz, float R[9])
{
    float cy = cosf(ry), sy = sinf(ry), cx = cosf(rx), sx = sinf(rx), cz = cosf(rz), sz = sinf(rz);
    float M[9] = {cy, sy * sx, sy * cx, 0, cx, -sx, -sy, cy * sx, cy * cx};
    for (int i = 0; i < 3; i++) {
        float a = M[i * 3], b = M[i * 3 + 1], c = M[i * 3 + 2];
        R[i * 3] = a * cz + b * sz;
        R[i * 3 + 1] = -a * sz + b * cz;
        R[i * 3 + 2] = c;
    }
}

static void rotVec(const float *rot, const float *v, float *o)
{
    float R[9];
    rotMat(rot[0], rot[1], rot[2], R);
    float x = R[0] * v[0] + R[1] * v[1] + R[2] * v[2];
    float y = R[3] * v[0] + R[4] * v[1] + R[5] * v[2];
    float z = R[6] * v[0] + R[7] * v[1] + R[8] * v[2];
    o[0] = x; o[1] = y; o[2] = z;
}

// Turn of a part in the world (the character's own turn, the body's lean for parts that follow it, its own turn)
static void partRot(int p, const float *Rroot, float *out)
{
    float Rp[9], t[9];
    rotMat(pcfg[p].rot[0], pcfg[p].rot[1], pcfg[p].rot[2], Rp);
    if (partOnBody(p)) {
        float Rb[9];
        rotMat(pcfg[P_BODY].rot[0], pcfg[P_BODY].rot[1], pcfg[P_BODY].rot[2], Rb);
        mulMat(Rb, Rp, t);
        mulMat(Rroot, t, out);
    } else mulMat(Rroot, Rp, out);
}

// Where a part's joint is (the body's size and lean carry the head and arms along with it)
static void partJoint(int p, float *j)
{
    const PartCfg *c = &pcfg[p], *b = &pcfg[P_BODY];
    if (partOnBody(p)) {
        float v[3], br[3] = {b->rot[0] + emRot[P_BODY][0], b->rot[1] + emRot[P_BODY][1], b->rot[2] + emRot[P_BODY][2]};
        for (int k = 0; k < 3; k++) v[k] = (pivot[p][k] - pivot[P_BODY][k]) * b->size * b->ax[k];
        rotVec(br, v, v);
        for (int k = 0; k < 3; k++) j[k] = pivot[P_BODY][k] + b->off[k] + v[k] + c->off[k];
    } else for (int k = 0; k < 3; k++) j[k] = pivot[p][k] + c->off[k];
}

// ---- Mesh storage ----
typedef struct { float p[3], n[3]; unsigned char slot; } CVert; // slot: 0..2 piece colours, 3 eyes, 4 and up fixed colours
typedef struct { int part, wslot, v0, nv, i0, ni, out0; float col[3][3]; float top[3], bot[3]; int grad; } Piece;
#define CV_MAX 34000
#define CI_MAX ((CHAR_STATIC_TRIS + WEAR_TRIS) * 3)
#define PIECE_MAX 40
static CVert cvs[CV_MAX];
static float ccol[CV_MAX][3];
static unsigned short cix[CI_MAX];
static Piece pieces[PIECE_MAX];
static int cvn, cixn, pieceN, cvStaticN, cixStaticN, pieceStaticN, cixLimit = CI_MAX;
static int charVbo, charVboWear, charVboEnd, charVboUsed;

static unsigned char tpart[MODEL_TRIS]; // which part each triangle belongs to

static int cvPush(const float *p, const float *n, int slot)
{
    if (cvn >= CV_MAX) return 0;
    CVert *v = &cvs[cvn];
    v->p[0] = p[0]; v->p[1] = p[1]; v->p[2] = p[2];
    v->n[0] = n[0]; v->n[1] = n[1]; v->n[2] = n[2];
    v->slot = (unsigned char)slot;
    return cvn++;
}

static void triPush(int a, int b, int c)
{
    if (cixn + 3 > cixLimit) return;
    cix[cixn++] = (unsigned short)a; cix[cixn++] = (unsigned short)b; cix[cixn++] = (unsigned short)c;
}

static int pieceBegin(int part, int wslot)
{
    if (pieceN >= PIECE_MAX) return -1;
    Piece *pc = &pieces[pieceN];
    pc->part = part; pc->wslot = wslot; pc->v0 = cvn; pc->i0 = cixn; pc->nv = pc->ni = pc->out0 = 0;
    return pieceN++;
}

static void pieceEnd(int pi)
{
    if (pi < 0) return;
    pieces[pi].nv = cvn - pieces[pi].v0;
    pieces[pi].ni = cixn - pieces[pi].i0;
}

// ---- Cutting the model into parts ----
static int triPart(int t)
{
    int p = 0;
    while (p < P_N - 1 && t >= partStart[p + 1]) p++;
    return p;
}

static int charUpload(int from, int n)
{
    for (int i = from; i < pieceN; i++) {
        Piece *pc = &pieces[i];
        pc->out0 = n;
        for (int j = 0; j < pc->ni; j++, n++) {
            const CVert *v = &cvs[cix[pc->i0 + j]];
            vbo[n].pos[0] = v->p[0]; vbo[n].pos[1] = v->p[1]; vbo[n].pos[2] = v->p[2];
            vbo[n].color[0] = vbo[n].color[1] = vbo[n].color[2] = 0;
        }
    }
    return n;
}

static void charBuildStatic(void)
{
    for (int t = 0; t < MODEL_TRIS; t++) tpart[t] = (unsigned char)triPart(t);

    cvn = cixn = pieceN = 0;
    cixLimit = CHAR_STATIC_TRIS * 3;
    int *map = (int *)malloc(sizeof(int) * MODEL_VERTS);
    for (int p = 0; p < P_N; p++) {
        int pi = pieceBegin(p, -1);
        if (pi < 0 || !map) break;
        for (int i = 0; i < MODEL_VERTS; i++) map[i] = -1;
        for (int t = 0; t < MODEL_TRIS; t++) {
            if (tpart[t] != p) continue;
            int id[3];
            for (int k = 0; k < 3; k++) {
                int v = faces[t][k];
                if (map[v] < 0) map[v] = cvPush(model[v], model[v] + 3, 0);
                id[k] = map[v];
            }
            triPush(id[0], id[1], id[2]);
        }
        pieceEnd(pi);
    }
    free(map);
    cvStaticN = cvn; cixStaticN = cixn; pieceStaticN = pieceN;
    charVboWear = charUpload(0, charVbo);
}

// ---- Shapes for accessories (everything lives in the model's own space) ----
static float xfRX, xfRZ, xfCX, xfCY, xfCZ;
static void xfSet(float cx, float cy, float cz, float rx, float rz) { xfCX = cx; xfCY = cy; xfCZ = cz; xfRX = rx; xfRZ = rz; }
static void xfDir(float x, float y, float z, float *o)
{
    float cx = cosf(xfRX), sx = sinf(xfRX), cz = cosf(xfRZ), sz = sinf(xfRZ);
    float y1 = y * cx - z * sx, z1 = y * sx + z * cx;
    o[0] = x * cz - y1 * sz; o[1] = x * sz + y1 * cz; o[2] = z1;
}
static void xfPos(float x, float y, float z, float *o)
{
    xfDir(x, y, z, o);
    o[0] += xfCX; o[1] += xfCY; o[2] += xfCZ;
}
static void pushN(float x, float y, float z, float nx, float ny, float nz, int slot)
{
    float l = sqrtf(nx * nx + ny * ny + nz * nz);
    if (l < 1e-6f) l = 1;
    float p[3], n[3];
    xfPos(x, y, z, p);
    xfDir(nx / l, ny / l, nz / l, n);
    cvPush(p, n, slot);
}

// Ball / egg / dome (tmax = how much of the ball from the top: 1 = all of it)
static void primEll(float cx, float cy, float cz, float rx, float ry, float rz, float rotx, float rotz,
                    int rows, int cols, float tmax, int slot)
{
    if (cvn + (rows + 1) * cols > CV_MAX) return;
    xfSet(cx, cy, cz, rotx, rotz);
    int base = cvn;
    for (int i = 0; i <= rows; i++) {
        float th = tmax * CPI * i / rows, st = sinf(th), ct = cosf(th);
        for (int j = 0; j < cols; j++) {
            float ph = 2 * CPI * j / cols, sp = sinf(ph), cp = cosf(ph);
            pushN(rx * st * cp, ry * ct, rz * st * sp, st * cp / rx, ct / ry, st * sp / rz, slot);
        }
    }
    for (int i = 0; i < rows; i++)
        for (int j = 0; j < cols; j++) {
            int a = base + i * cols + j, b = base + i * cols + (j + 1) % cols;
            int c = base + (i + 1) * cols + j, d = base + (i + 1) * cols + (j + 1) % cols;
            triPush(a, c, b); triPush(b, c, d);
        }
}

// Cylinder or cone standing along y (r0 at the bottom, r1 at the top)
static void primCyl(float cx, float cy, float cz, float r0, float r1, float h, int sides, float rotx, float rotz,
                    int slot, int caps)
{
    if (cvn + sides * 2 + (caps ? 2 * (sides + 1) : 0) > CV_MAX) return;
    xfSet(cx, cy, cz, rotx, rotz);
    int base = cvn;
    float sl = (r0 - r1) / h;
    for (int j = 0; j < sides; j++) {
        float ph = 2 * CPI * j / sides, sp = sinf(ph), cp = cosf(ph);
        pushN(r0 * cp, -h / 2, r0 * sp, cp, sl, sp, slot);
    }
    for (int j = 0; j < sides; j++) {
        float ph = 2 * CPI * j / sides, sp = sinf(ph), cp = cosf(ph);
        pushN(r1 * cp, h / 2, r1 * sp, cp, sl, sp, slot);
    }
    for (int j = 0; j < sides; j++) {
        int a = base + j, b = base + (j + 1) % sides, c = base + sides + j, d = base + sides + (j + 1) % sides;
        triPush(a, c, b); triPush(b, c, d);
    }
    if (!caps) return;
    for (int s = 0; s < 2; s++) {
        float y = s ? h / 2 : -h / 2, r = s ? r1 : r0, ny = s ? 1.0f : -1.0f;
        int cen = cvn;
        pushN(0, y, 0, 0, ny, 0, slot);
        for (int j = 0; j < sides; j++) {
            float ph = 2 * CPI * j / sides;
            pushN(r * cosf(ph), y, r * sinf(ph), 0, ny, 0, slot);
        }
        for (int j = 0; j < sides; j++) triPush(cen, cen + 1 + j, cen + 1 + (j + 1) % sides);
    }
}

// Doughnut ring lying flat (turn it with rotx to stand it up)
static void primTorus(float cx, float cy, float cz, float R, float r, int segs, int sides, float rotx, float rotz, int slot)
{
    if (cvn + segs * sides > CV_MAX) return;
    xfSet(cx, cy, cz, rotx, rotz);
    int base = cvn;
    for (int i = 0; i < segs; i++) {
        float a = 2 * CPI * i / segs, ca = cosf(a), sa = sinf(a);
        for (int j = 0; j < sides; j++) {
            float ph = 2 * CPI * j / sides, cp = cosf(ph), sp = sinf(ph);
            float nx = cp * ca, ny = sp, nz = cp * sa;
            pushN(R * ca + r * nx, r * ny, R * sa + r * nz, nx, ny, nz, slot);
        }
    }
    for (int i = 0; i < segs; i++)
        for (int j = 0; j < sides; j++) {
            int a = base + i * sides + j, b = base + i * sides + (j + 1) % sides;
            int c = base + ((i + 1) % segs) * sides + j, d = base + ((i + 1) % segs) * sides + (j + 1) % sides;
            triPush(a, c, b); triPush(b, c, d);
        }
}

// ---- Accessories ----
static float headFront(float x, float y) // how far forward the head is at this spot
{
    float u = x / 0.52f, v = (y - 2.40f) / 0.49f, q = 1 - u * u - v * v;
    return -0.10f + 0.49f * sqrtf(q > 0.04f ? q : 0.04f);
}

static float torsoHalf(float y) // half width of the torso at this height (same curve the mesh was made from)
{
    float w = (((0.62469f) * y + (-2.93896f)) * y + (4.33844f)) * y + (-1.60761f);
    float e = fminf(y - 0.88f, 1.76f - y);
    if (e < 0) e = 0;
    if (e < 0.16f) { float k = 1 - e / 0.16f; w -= 0.16f * (1 - sqrtf(1 - k * k)); }
    return w;
}
static float torsoDepth(float x, float y) // distance from the middle of the torso to its front (or back)
{
    float w = torsoHalf(y), u = fabsf(x) / w;
    if (u > 0.98f) u = 0.98f;
    return 0.78f * w * powf(1 - powf(u, 2.353f), 0.425f);
}

// A smooth tube through a list of points, getting thinner or thicker from r0 to r1
#define TUBE_MAX 48
static void primTube(const float (*pt)[3], int n, float r0, float r1, int sides, int slot)
{
    if (n < 2 || n > TUBE_MAX || cvn + n * sides + 2 > CV_MAX) return;
    xfSet(0, 0, 0, 0, 0);
    int base = cvn;
    float u[3] = {0, 0, 0};
    for (int i = 0; i < n; i++) {
        const float *a = pt[i > 0 ? i - 1 : 0], *b = pt[i < n - 1 ? i + 1 : n - 1];
        float d[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
        float l = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        if (l < 1e-6f) l = 1;
        for (int k = 0; k < 3; k++) d[k] /= l;
        if (i == 0) { u[0] = fabsf(d[2]) < 0.9f ? 0 : 1; u[1] = 0; u[2] = fabsf(d[2]) < 0.9f ? 1 : 0; }
        float dot = u[0] * d[0] + u[1] * d[1] + u[2] * d[2]; // keep the ring from twisting
        for (int k = 0; k < 3; k++) u[k] -= d[k] * dot;
        l = sqrtf(u[0] * u[0] + u[1] * u[1] + u[2] * u[2]);
        if (l < 1e-6f) l = 1;
        for (int k = 0; k < 3; k++) u[k] /= l;
        float w[3] = {d[1] * u[2] - d[2] * u[1], d[2] * u[0] - d[0] * u[2], d[0] * u[1] - d[1] * u[0]};
        float r = r0 + (r1 - r0) * i / (n - 1);
        for (int j = 0; j < sides; j++) {
            float f = 2 * CPI * j / sides, c = cosf(f), s = sinf(f);
            float nx = u[0] * c + w[0] * s, ny = u[1] * c + w[1] * s, nz = u[2] * c + w[2] * s;
            pushN(pt[i][0] + nx * r, pt[i][1] + ny * r, pt[i][2] + nz * r, nx, ny, nz, slot);
        }
    }
    for (int i = 0; i < n - 1; i++)
        for (int j = 0; j < sides; j++) {
            int a = base + i * sides + j, b = base + i * sides + (j + 1) % sides;
            triPush(a, a + sides, b); triPush(b, a + sides, b + sides);
        }
}

// A curve that starts at a, bends towards b and ends at c
static void primCurve(float ax, float ay, float az, float bx_, float by_, float bz_, float cx, float cy, float cz,
                      float r0, float r1, int slot)
{
    float pt[9][3];
    for (int i = 0; i < 9; i++) {
        float t = i / 8.0f, s = 1 - t;
        pt[i][0] = s * s * ax + 2 * s * t * bx_ + t * t * cx;
        pt[i][1] = s * s * ay + 2 * s * t * by_ + t * t * cy;
        pt[i][2] = s * s * az + 2 * s * t * bz_ + t * t * cz;
    }
    primTube((const float (*)[3])pt, 9, r0, r1, 6, slot);
    primEll(cx, cy, cz, r1, r1, r1, 0, 0, 3, 6, 1.0f, slot);
}

static void primBall(float x, float y, float z, float r, int slot) { primEll(x, y, z, r, r, r, 0, 0, 4, 8, 1.0f, slot); }

// A box with soft round edges
static float spw(float v) { return v < 0 ? -powf(-v, 0.35f) : powf(v, 0.35f); }
static void primBox(float cx, float cy, float cz, float rx, float ry, float rz, int slot)
{
    const int rows = 10, cols = 20;
    if (cvn + (rows + 1) * cols > CV_MAX) return;
    xfSet(cx, cy, cz, 0, 0);
    int base = cvn;
    for (int i = 0; i <= rows; i++) {
        float th = CPI * i / rows - CPI / 2, ct = cosf(th), st = sinf(th);
        for (int j = 0; j < cols; j++) {
            float ph = 2 * CPI * j / cols, cp = cosf(ph), sp = sinf(ph);
            float x = spw(ct) * spw(cp), y = spw(st), z = spw(ct) * spw(sp);
            pushN(rx * x, ry * y, rz * z, x * x * x * x * x / rx, y * y * y * y * y / ry, z * z * z * z * z / rz, slot);
        }
    }
    for (int i = 0; i < rows; i++)
        for (int j = 0; j < cols; j++) {
            int a = base + i * cols + j, b = base + i * cols + (j + 1) % cols;
            triPush(a, a + cols, b); triPush(b, a + cols, b + cols);
        }
}

static void primStarfish(float x, float y, float z, float r, float roty, int slot)
{
    for (int k = 0; k < 5; k++) {
        float a = 2 * CPI * k / 5 + CPI / 2, ca = cosf(a), sa = sinf(a);
        float pt[3][3];
        for (int i = 0; i < 3; i++) {
            float q = r * i / 2;
            pt[i][0] = x + ca * q * cosf(roty); pt[i][1] = y + sa * q; pt[i][2] = z - ca * q * sinf(roty);
        }
        primTube((const float (*)[3])pt, 3, r * 0.34f, r * 0.12f, 6, slot);
        primEll(pt[2][0], pt[2][1], pt[2][2], r * 0.12f, r * 0.12f, r * 0.12f, 0, 0, 3, 6, 1.0f, slot);
    }
}

// A little orange fish swimming to the left (s = size)
static void primFish(float x, float y, float z, float s)
{
    primEll(x, y, z, s, s * 0.62f, s * 0.36f, 0, 0, 8, 12, 1.0f, S_ORANGE);
    primEll(x + s * 1.08f, y + s * 0.28f, z, s * 0.44f, s * 0.20f, s * 0.14f, 0, 0.6f, 5, 8, 1.0f, S_ORANGE);
    primEll(x + s * 1.08f, y - s * 0.28f, z, s * 0.44f, s * 0.20f, s * 0.14f, 0, -0.6f, 5, 8, 1.0f, S_ORANGE);
    primEll(x - s * 0.12f, y, z, s * 0.15f, s * 0.60f, s * 0.38f, 0, 0, 6, 10, 1.0f, S_WHITE);
    primBall(x - s * 0.58f, y + s * 0.14f, z + s * 0.29f, s * 0.13f, S_DARK);
}

// 1) Headset: glossy band, bubble-dome ear cups and two little leaf sprouts
static void buildHeadset(void)
{
    int pi = pieceBegin(P_HEAD, W_HEADSET);
    if (pi < 0) return;
    float pt[25][3];
    for (int layer = 0; layer < 2; layer++) {
        for (int i = 0; i < 25; i++) {
            float a = CPI * (0.04f + 0.92f * i / 24);
            pt[i][0] = (0.625f + 0.026f * layer) * cosf(a);
            pt[i][1] = 2.36f + (0.615f + 0.026f * layer) * sinf(a);
            pt[i][2] = -0.08f;
        }
        primTube((const float (*)[3])pt, 25, layer ? 0.022f : 0.045f, layer ? 0.022f : 0.045f, 10, layer ? S_LIME : 0);
    }
    for (int s = -1; s <= 1; s += 2) {
        float x = s * 0.59f, y = 2.31f, z = -0.08f;
        primEll(x, y, z, 0.105f, 0.21f, 0.21f, 0, 0, 10, 18, 1.0f, 0);
        primTorus(x + s * 0.075f, y, z, 0.145f, 0.030f, 22, 6, 0, CPI / 2, S_LIME);
        primEll(x + s * 0.085f, y, z, 0.075f, 0.125f, 0.125f, 0, 0, 8, 14, 1.0f, S_AQUA);
        primBall(x + s * 0.155f, y + 0.05f, z + 0.035f, 0.026f, S_WHITE);
        // sprout on top of the band
        primCurve(s * 0.30f, 2.90f, -0.08f, s * 0.34f, 3.00f, -0.08f, s * 0.42f, 3.04f, -0.08f, 0.018f, 0.014f, S_LIME);
        primEll(s * 0.50f, 3.07f, -0.08f, 0.11f, 0.055f, 0.025f, 0, s * 0.35f, 8, 12, 1.0f, S_LIME);
        primEll(s * 0.40f, 3.12f, -0.08f, 0.045f, 0.085f, 0.022f, 0, -s * 0.15f, 6, 10, 1.0f, S_LIME);
    }
    pieceEnd(pi);
}

// 2) Wave pigtails with starfish clips
static void buildHair(void)
{
    int pi = pieceBegin(P_HEAD, W_HAIR);
    if (pi < 0) return;
    primEll(0, 2.40f, -0.10f, 0.545f, 0.525f, 0.525f, -0.76f, 0, 13, 26, 0.55f, 0);
    for (int k = -3; k <= 3; k++) { // soft fringe swept to one side
        float x = k * 0.115f, tx = x - 0.07f, ty = 2.53f + 0.012f * (k & 1) + 0.012f * abs(k);
        primCurve(x * 0.6f, 2.88f, 0.08f, x, 2.80f, headFront(x, 2.76f) + 0.10f, tx, ty, headFront(tx, ty) + 0.025f,
                  0.075f, 0.012f, (k & 1) ? 2 : 0);
    }
    for (int s = -1; s <= 1; s += 2) {
        float rx = s * 0.50f, ry = 2.62f, rz = -0.24f;
        for (int k = 0; k < 7; k++) {
            float t = k / 6.0f, a = 2 * CPI * k / 7;
            float ex = s * (0.66f + 0.30f * t), ey = 1.84f + 0.30f * t + 0.05f * (k & 1), ez = rz + 0.15f * sinf(a);
            primCurve(rx, ry, rz, s * (0.80f + 0.20f * t), 2.62f + 0.14f * t, rz + 0.10f * cosf(a),
                      ex, ey, ez, 0.095f, 0.012f, (k & 1) ? 2 : 0);
        }
        primBall(rx + s * 0.04f, ry, rz, 0.12f, S_BLUE);
        primStarfish(rx + s * 0.08f, ry + 0.07f, rz + 0.30f, 0.115f, -s * 0.5f, s < 0 ? S_SUN : S_PINK);
        primBall(s * 0.98f, 2.40f, -0.12f, 0.036f, S_WHITE);
        primBall(s * 0.90f, 1.86f, -0.04f, 0.026f, S_WHITE);
    }
    pieceEnd(pi);
}

// 3) Glasses with a water drop and a tiny starfish on the corners
static void buildGlasses(void)
{
    int pi = pieceBegin(P_HEAD, W_GLASSES);
    if (pi < 0) return;
    const float ex = 0.20f, ey = 2.29f;
    float pt[33][3];
    for (int s = -1; s <= 1; s += 2) {
        for (int i = 0; i < 33; i++) {
            float a = 2 * CPI * i / 32, c = cosf(a), q = sinf(a);
            float x = s * ex + (c < 0 ? -1 : 1) * 0.145f * sqrtf(fabsf(c));
            float y = ey + (q < 0 ? -1 : 1) * 0.105f * sqrtf(fabsf(q));
            pt[i][0] = x; pt[i][1] = y; pt[i][2] = 0.435f - 0.22f * x * x;
        }
        primTube((const float (*)[3])pt, 33, 0.024f, 0.024f, 8, 0);
        primCurve(s * 0.34f, ey + 0.05f, 0.41f, s * 0.60f, ey + 0.07f, 0.30f, s * 0.54f, ey + 0.03f, -0.12f, 0.022f, 0.020f, 0);
        primEll(s * (ex - 0.055f), ey + 0.045f, 0.435f, 0.012f, 0.045f, 0.006f, 0, -0.7f, 5, 6, 1.0f, S_WHITE);
    }
    primCurve(-0.056f, ey + 0.035f, 0.43f, 0, ey + 0.085f, 0.46f, 0.056f, ey + 0.035f, 0.43f, 0.020f, 0.020f, 0);
    primStarfish(-0.345f, ey + 0.115f, 0.45f, 0.070f, 0, S_SUN);
    primEll(0.355f, ey + 0.095f, 0.445f, 0.040f, 0.040f, 0.032f, 0, 0, 6, 10, 1.0f, S_AQUA);
    primCyl(0.355f, ey + 0.145f, 0.445f, 0.034f, 0.0f, 0.065f, 10, 0, 0, S_AQUA, 0);
    primBall(0.342f, ey + 0.105f, 0.478f, 0.012f, S_WHITE);
    pieceEnd(pi);
}

// 4) Ocean tie: lies on the chest, with waves, bubbles and a fish
static float tieZ(float x, float y) { return -0.10f + torsoDepth(x, y) + 0.030f; }
static void buildTie(void)
{
    int pi = pieceBegin(P_BODY, W_TIE);
    if (pi < 0) return;
    const int rows = 30, cols = 8;
    int base = cvn;
    xfSet(0, 0, 0, 0, 0);
    for (int i = 0; i <= rows; i++) {
        float y = 1.62f - 0.60f * i / rows, t = (1.62f - y) / 0.60f;
        float hw = t < 0.77f ? 0.050f + 0.085f * t / 0.77f : 0.135f * (1 - t) / 0.23f;
        for (int j = 0; j <= cols; j++) {
            float u = 2.0f * j / cols - 1, x = u * hw;
            float wave = y - 1.24f - 0.030f * sinf(x * 38.0f);
            int sl = wave < 0 && wave > -0.045f ? S_WHITE : wave <= -0.045f ? 1 : 0;
            pushN(x, y, tieZ(x, y) + 0.018f * (1 - u * u), u * 0.45f, 0.1f, 1, sl);
        }
    }
    for (int i = 0; i < rows; i++)
        for (int j = 0; j < cols; j++) {
            int a = base + i * (cols + 1) + j, c = a + cols + 1;
            triPush(a, c, a + 1); triPush(a + 1, c, c + 1);
        }
    primEll(0, 1.665f, tieZ(0, 1.65f) + 0.01f, 0.078f, 0.056f, 0.040f, 0, 0, 8, 12, 1.0f, 0); // knot
    primFish(-0.012f, 1.37f, tieZ(0, 1.37f) + 0.035f, 0.054f);
    primBall(0.040f, 1.52f, tieZ(0.04f, 1.52f) + 0.022f, 0.024f, S_AQUA);
    primBall(0.008f, 1.57f, tieZ(0.01f, 1.57f) + 0.022f, 0.014f, S_WHITE);
    primStarfish(0.012f, 1.155f, tieZ(0.01f, 1.155f) + 0.030f, 0.050f, 0, S_SUN);
    pieceEnd(pi);
}

// 5) Aquarium side bag on a strap across the body
static void buildBag(void)
{
    int pi = pieceBegin(P_BODY, W_BAG);
    if (pi < 0) return;
    float pt[TUBE_MAX][3];
    for (int side = 1; side >= -1; side -= 2) { // front of the strap, then the back
        for (int i = 0; i < 24; i++) {
            float t = i / 23.0f, x = 0.40f - 0.66f * t, y = 1.10f + 0.62f * t;
            pt[i][0] = x; pt[i][1] = y; pt[i][2] = -0.10f + side * (torsoDepth(x, y) + 0.058f);
        }
        primTube((const float (*)[3])pt, 24, 0.028f, 0.028f, 8, 0);
    }
    primCurve(pt[23][0], pt[23][1], 0.10f, -0.31f, 1.82f, -0.10f, pt[23][0], pt[23][1], -0.30f, 0.030f, 0.030f, 0); // over the shoulder
    primCurve(0.40f, 1.10f, 0.12f, 0.52f, 1.06f, -0.10f, 0.40f, 1.10f, -0.32f, 0.030f, 0.030f, 0);             // round the hip
    const float x = 0.25f, y = 1.04f, z = 0.375f;
    primBox(x, y, z, 0.215f, 0.165f, 0.095f, 0);
    primBox(x, y - 0.008f, z + 0.062f, 0.172f, 0.120f, 0.045f, S_AQUA); // water window
    primBox(x, y - 0.100f, z + 0.100f, 0.158f, 0.024f, 0.014f, S_SUN);  // sand
    primFish(x + 0.020f, y + 0.012f, z + 0.122f, 0.050f);
    for (int k = 0; k < 3; k++) {
        float sx = x - 0.130f + 0.028f * k, h = 0.075f + 0.030f * (k == 1);
        primCurve(sx, y - 0.095f, z + 0.115f, sx + 0.035f, y - 0.095f + h * 0.5f, z + 0.115f, sx, y - 0.095f + h, z + 0.115f,
                  0.012f, 0.005f, S_LIME);
    }
    primStarfish(x + 0.105f, y - 0.070f, z + 0.120f, 0.032f, 0, S_PINK);
    primBall(x - 0.070f, y + 0.040f, z + 0.115f, 0.017f, S_WHITE);
    primBall(x - 0.095f, y + 0.074f, z + 0.112f, 0.011f, S_WHITE);
    primBall(x + 0.180f, y + 0.140f, z + 0.060f, 0.030f, S_SUN); // clasp
    pieceEnd(pi);
}

// 6) Goldfish bowl hat: a glass bowl on top of the head with a gold base, a white rim, a goldfish, bubbles and weed
static void buildBowl(void)
{
    int pi = pieceBegin(P_HEAD, W_BOWL);
    if (pi < 0) return;
    const float cy = 3.07f, cz = -0.10f, rx = 0.34f, ry = 0.27f;
    primEll(0, cy, cz, rx, ry, rx, CPI, 0, 10, 20, 0.84f, 0);                 // the glass (a ball with its top cut open)
    primTorus(0, cy + 0.236f, cz, 0.166f, 0.020f, 20, 5, 0, 0, S_WHITE);       // white rim
    primCyl(0, cy + 0.19f, cz, 0.225f, 0.225f, 0.012f, 18, 0, 0, 1, 1);        // water
    primTorus(0, cy - 0.20f, cz, 0.226f, 0.022f, 20, 5, 0, 0, S_SUN);          // gold band round the bottom
    primFish(-0.035f, cy + 0.02f, cz + 0.335f, 0.070f);                        // the goldfish, seen through the glass
    primCurve(0.10f, cy - 0.18f, cz + 0.02f, 0.15f, cy + 0.05f, cz, 0.07f, cy + 0.30f, cz + 0.02f, 0.014f, 0.007f, S_LIME);
    primCurve(-0.08f, cy - 0.18f, cz - 0.02f, -0.13f, cy + 0.06f, cz, -0.05f, cy + 0.28f, cz - 0.02f, 0.012f, 0.006f, S_LIME);
    primBall(0.05f, cy + 0.43f, cz, 0.026f, S_WHITE);                           // bubbles rising from the bowl
    primBall(-0.03f, cy + 0.54f, cz + 0.02f, 0.018f, S_WHITE);
    primBall(0.04f, cy + 0.62f, cz, 0.012f, S_WHITE);
    pieceEnd(pi);
}

// 7) Dolphin backpack: a little dolphin on a pair of straps, clinging to your back
static void buildDolphin(void)
{
    int pi = pieceBegin(P_BODY, W_DOLPHIN);
    if (pi < 0) return;
    float pt[TUBE_MAX][3];
    const float sx = 0.25f, yTop = 1.745f, yFront = 1.32f, yBack = 1.35f;
    for (int s = -1; s <= 1; s += 2) { // each strap goes down the front, over the shoulder and down the back
        int n = 0;
        for (int i = 0; i < 8; i++, n++) {
            float y = yFront + (yTop - yFront) * i / 7.0f, x = s * sx;
            pt[n][0] = x; pt[n][1] = y; pt[n][2] = -0.10f + torsoDepth(x, y) + 0.030f;
        }
        pt[n][0] = s * sx; pt[n][1] = 1.790f; pt[n][2] = -0.10f + 0.12f; n++;
        pt[n][0] = s * sx; pt[n][1] = 1.800f; pt[n][2] = -0.10f; n++;
        pt[n][0] = s * sx; pt[n][1] = 1.790f; pt[n][2] = -0.10f - 0.12f; n++;
        for (int i = 0; i < 8; i++, n++) {
            float y = yTop - (yTop - yBack) * i / 7.0f, x = s * sx;
            pt[n][0] = x; pt[n][1] = y; pt[n][2] = -0.10f - torsoDepth(x, y) - 0.030f;
        }
        primTube((const float (*)[3])pt, n, 0.022f, 0.022f, 6, S_AQUA);
        primBall(s * sx, yFront - 0.005f, -0.10f + torsoDepth(s * sx, yFront) + 0.032f, 0.030f, S_WHITE); // strap end
        primBall(s * sx, yBack - 0.010f, -0.10f - torsoDepth(s * sx, yBack) - 0.034f, 0.030f, S_WHITE);
    }
    // the dolphin lies across the back with its nose to the left of the picture (+x), flank facing out (-z)
    const float x0 = 0.0f, y0 = 1.29f, o = -1.0f; // o: which way is "out" along z
    float z0 = -0.10f - torsoDepth(0, y0) - 0.045f;
    primEll(x0, y0, z0, 0.25f, 0.105f, 0.088f, 0, 0, 9, 16, 1.0f, 0);                      // body
    primEll(x0 + 0.21f, y0 + 0.020f, z0, 0.105f, 0.092f, 0.085f, 0, 0, 7, 12, 1.0f, 0);    // forehead
    primEll(x0 + 0.325f, y0 - 0.012f, z0, 0.085f, 0.030f, 0.030f, 0, 0.12f, 5, 8, 1.0f, 0); // snout
    primEll(x0 + 0.02f, y0 - 0.050f, z0 + o * 0.020f, 0.215f, 0.062f, 0.075f, 0, 0, 7, 14, 1.0f, S_WHITE); // belly
    primCurve(x0 - 0.18f, y0 + 0.005f, z0, x0 - 0.30f, y0 + 0.02f, z0, x0 - 0.39f, y0 + 0.10f, z0, 0.060f, 0.022f, 0); // tail
    primEll(x0 - 0.405f, y0 + 0.165f, z0, 0.030f, 0.080f, 0.014f, 0, -0.45f, 5, 8, 1.0f, 2);  // flukes
    primEll(x0 - 0.405f, y0 + 0.040f, z0, 0.030f, 0.080f, 0.014f, 0, 0.45f, 5, 8, 1.0f, 2);
    primEll(x0 - 0.02f, y0 + 0.125f, z0, 0.050f, 0.062f, 0.014f, 0, -0.55f, 5, 8, 1.0f, 2);   // back fin
    primEll(x0 + 0.10f, y0 - 0.060f, z0 + o * 0.082f, 0.062f, 0.026f, 0.013f, 0, 0.7f, 5, 8, 1.0f, 2); // side fin
    primEll(x0 + 0.245f, y0 + 0.030f, z0 + o * 0.083f, 0.017f, 0.017f, 0.010f, 0, 0, 4, 8, 1.0f, S_DARK); // eye
    primBall(x0 + 0.250f, y0 + 0.036f, z0 + o * 0.091f, 0.006f, S_WHITE);
    primEll(x0 + 0.185f, y0 - 0.020f, z0 + o * 0.078f, 0.028f, 0.018f, 0.009f, 0, 0, 4, 8, 1.0f, S_PINK); // cheek
    pieceEnd(pi);
}

// 8) Water drop necklace: a chain of beads round the neck with a drop and a gold ring on the chest
static void buildNecklace(void)
{
    int pi = pieceBegin(P_BODY, W_NECKLACE);
    if (pi < 0) return;
    float pt[TUBE_MAX][3];
    const float hw = 0.215f, yEnd = 1.735f, yLow = 1.545f;
    int n = 0;
    for (int i = 0; i < 17; i++, n++) { // front: a V that dips to the middle
        float u = -1 + 2.0f * i / 16, x = u * hw;
        float y = yLow + (yEnd - yLow) * powf(fabsf(u), 1.7f);
        pt[n][0] = x; pt[n][1] = y; pt[n][2] = -0.10f + torsoDepth(x, y) + 0.026f;
    }
    int front = n;
    // the chain carries on over the top of the shoulders and round the back of the neck
    float fl[3] = {pt[0][0], pt[0][1], pt[0][2]}, fr[3] = {pt[front - 1][0], pt[front - 1][1], pt[front - 1][2]};
    float bz = -0.10f - torsoDepth(hw, 1.73f) - 0.026f;
    float back[TUBE_MAX][3];
    int m = 0;
    back[m][0] = fr[0]; back[m][1] = fr[1]; back[m][2] = fr[2]; m++;
    back[m][0] = fr[0] + 0.02f; back[m][1] = 1.785f; back[m][2] = -0.10f; m++;
    for (int i = 0; i <= 8; i++, m++) {
        float u = 1 - 2.0f * i / 8;
        back[m][0] = u * hw; back[m][1] = 1.735f; back[m][2] = bz;
    }
    back[m][0] = fl[0] - 0.02f; back[m][1] = 1.785f; back[m][2] = -0.10f; m++;
    back[m][0] = fl[0]; back[m][1] = fl[1]; back[m][2] = fl[2]; m++;
    primTube((const float (*)[3])pt, front, 0.0075f, 0.0075f, 5, S_WHITE);
    primTube((const float (*)[3])back, m, 0.0075f, 0.0075f, 5, S_WHITE);
    for (int i = 0; i < front; i += 2) // beads (the one in the middle is left out for the ring)
        if (i != 8) primEll(pt[i][0], pt[i][1], pt[i][2] + 0.008f, 0.022f, 0.022f, 0.022f, 0, 0, 3, 6, 1.0f, (i & 2) ? 0 : S_WHITE);
    for (int i = 2; i < m - 2; i += 3) primBall(back[i][0], back[i][1], back[i][2], 0.020f, (i % 2) ? 0 : S_WHITE);
    float zc = -0.10f + torsoDepth(0, 1.46f) + 0.045f;
    primTorus(0, yLow + 0.002f, zc - 0.012f, 0.020f, 0.006f, 12, 5, CPI / 2, 0, S_SUN);                    // gold ring
    primCyl(0, 1.495f, zc, 0.044f, 0.007f, 0.075f, 10, 0, 0, 0, 0);                                         // the drop: pointed top...
    primEll(0, 1.432f, zc, 0.052f, 0.060f, 0.034f, 0, 0, 7, 12, 1.0f, 0);                                   // ...round bottom
    primEll(-0.018f, 1.445f, zc + 0.027f, 0.011f, 0.026f, 0.008f, 0, 0.25f, 4, 6, 1.0f, S_WHITE);           // shine
    pieceEnd(pi);
}

// 9) Bubble buddy: a smiling bubble with a sprout that floats beside you and bobs up and down
static void buildBuddy(void)
{
    int pi = pieceBegin(P_BODY, W_BUDDY);
    if (pi < 0) return;
    const float bx = 0.77f, by = 2.12f, bz = 0.08f, r = 0.17f;
    primEll(bx, by, bz, r, r * 0.97f, r, 0, 0, 10, 18, 1.0f, 0);
    primEll(bx - 0.075f, by + 0.092f, bz + 0.112f, 0.034f, 0.016f, 0.010f, 0, 0.75f, 4, 8, 1.0f, S_WHITE); // shine
    for (int s = -1; s <= 1; s += 2) {
        float ex = s * 0.058f, ey = 0.022f, ez = sqrtf(r * r - ex * ex - ey * ey);
        primEll(bx + ex, by + ey, bz + ez, 0.019f, 0.027f, 0.012f, 0, 0, 5, 8, 1.0f, S_DARK);               // eye
        primBall(bx + ex + 0.005f, by + ey + 0.012f, bz + ez + 0.010f, 0.007f, S_WHITE);
        float cx = s * 0.108f, cyy = -0.038f, cz = sqrtf(r * r - cx * cx - cyy * cyy);
        primEll(bx + cx, by + cyy, bz + cz, 0.028f, 0.017f, 0.008f, 0, s * 0.2f, 4, 8, 1.0f, S_PINK);      // blush
    }
    float mz = sqrtf(r * r - 0.025f * 0.025f - 0.05f * 0.05f) + 0.004f;
    primCurve(bx - 0.026f, by - 0.040f, bz + mz, bx, by - 0.068f, bz + mz + 0.004f, bx + 0.026f, by - 0.040f, bz + mz, 0.005f, 0.005f, S_DARK);
    primCurve(bx, by + 0.160f, bz, bx - 0.005f, by + 0.250f, bz, bx + 0.065f, by + 0.262f, bz, 0.010f, 0.008f, S_LIME); // sprout
    primEll(bx + 0.105f, by + 0.282f, bz, 0.052f, 0.024f, 0.012f, 0, 0.45f, 5, 10, 1.0f, S_LIME);
    primEll(bx + 0.015f, by + 0.262f, bz, 0.026f, 0.042f, 0.010f, 0, -0.25f, 4, 8, 1.0f, S_LIME);
    primBall(bx - 0.045f, by - 0.235f, bz, 0.018f, S_WHITE); // little bubbles trailing behind
    primBall(bx + 0.040f, by - 0.300f, bz, 0.012f, S_WHITE);
    primBall(bx - 0.020f, by - 0.350f, bz, 0.008f, S_WHITE);
    pieceEnd(pi);
}

// Colours of every piece (body parts use their own colour, clothes/accessories theirs)
static void charRecolor(void)
{
    for (int i = 0; i < pieceN; i++) {
        Piece *pc = &pieces[i];
        int ci = pc->wslot < 0 ? pcol[pc->part] : wearCol[pc->wslot];
        const float *c = pal[ci];
        pc->grad = pc->wslot < 0 && ci >= NPAL_OLD; // body parts of the glossy colours fade from top to bottom
        for (int k = 0; k < 3; k++) { pc->top[k] = palTop[ci][k]; pc->bot[k] = palBot[ci][k]; }
        float lum = 0.3f * c[0] + 0.59f * c[1] + 0.11f * c[2];
        for (int k = 0; k < 3; k++) {
            pc->col[0][k] = c[k];
            pc->col[1][k] = lum > 0.62f ? c[k] * 0.62f : c[k] * 0.55f + 0.45f;
            pc->col[2][k] = c[k] * 0.8f;
        }
    }
}

// Rebuild everything that is worn
static void charBuildWear(void)
{
    cvn = cvStaticN; cixn = cixStaticN; pieceN = pieceStaticN;
    cixLimit = cixStaticN + WEAR_TRIS * 3;
    if (wearSt[W_HEADSET]) buildHeadset();
    if (wearSt[W_HAIR]) buildHair();
    if (wearSt[W_GLASSES]) buildGlasses();
    if (wearSt[W_TIE]) buildTie();
    if (wearSt[W_BAG]) buildBag();
    if (wearSt[W_BOWL]) buildBowl();
    if (wearSt[W_DOLPHIN]) buildDolphin();
    if (wearSt[W_NECKLACE]) buildNecklace();
    if (wearSt[W_BUDDY]) buildBuddy();
    charVboUsed = charUpload(pieceStaticN, charVboWear);
    charRecolor();
    charDirty = 1;
}

// Light the character: the light stays put while the character (and each part) turns
static void shadeHero(float angle)
{
    static const float cWhite[3] = {1, 1, 1}, cDark[3] = {0.05f, 0.08f, 0.18f}, cPink[3] = {1.0f, 0.50f, 0.72f},
                       cOrange[3] = {1.0f, 0.50f, 0.08f}, cLime[3] = {0.55f, 0.90f, 0.12f}, cAqua[3] = {0.35f, 0.86f, 0.95f},
                       cBlue[3] = {0.12f, 0.36f, 0.92f}, cSun[3] = {1.0f, 0.84f, 0.22f};
    float Rroot[9];
    float gl = glossLvl * (1.0f / GLOSS_DEFAULT); // 0 .. 2, 1 = the original look
    rotMat(0, angle, 0, Rroot);
    for (int i = 0; i < pieceN; i++) {
        const Piece *pc = &pieces[i];
        float R[9];
        partRot(pc->part, Rroot, R);
        const float L[3] = {-0.45f, 0.7f, 0.55f}, H[3] = {-0.3f, 0.52f, 0.8f}, H2[3] = {0.55f, 0.35f, 0.75f};
        float Ld[3], Hd[3], H2d[3], Gd[3], Vd[3] = {R[6], R[7], R[8]}; // the lights and the camera, seen from the part's own side
        for (int j = 0; j < 3; j++) {
            Ld[j] = R[j] * L[0] + R[3 + j] * L[1] + R[6 + j] * L[2];
            Hd[j] = R[j] * H[0] + R[3 + j] * H[1] + R[6 + j] * H[2];
            H2d[j] = R[j] * H2[0] + R[3 + j] * H2[1] + R[6 + j] * H2[2];
            Gd[j] = -R[3 + j]; // straight down: the glow bouncing up from below
        }
        float ymin = 1e9f, ymax = -1e9f; // height range of this part, for the colour gradient
        if (pc->grad)
            for (int v = pc->v0; v < pc->v0 + pc->nv; v++) {
                if (cvs[v].p[1] < ymin) ymin = cvs[v].p[1];
                if (cvs[v].p[1] > ymax) ymax = cvs[v].p[1];
            }
        float yr = ymax - ymin < 0.001f ? 1.0f : ymax - ymin;
        const float *base[S_N] = {pc->col[0], pc->col[1], pc->col[2], pal[eyeCol], cWhite, cDark, cPink,
                                   cOrange, cLime, cAqua, cBlue, cSun};
        for (int v = pc->v0; v < pc->v0 + pc->nv; v++) {
            const float *n = cvs[v].n;
            float d = clamp01(Ld[0] * n[0] + Ld[1] * n[1] + Ld[2] * n[2]);
            float h = clamp01(Hd[0] * n[0] + Hd[1] * n[1] + Hd[2] * n[2]);
            float h2 = h * h, h4 = h2 * h2, h8 = h4 * h4, h16 = h8 * h8;
            float shine = h16 * h8 * h4 * h2;
            float edge = 1 - clamp01(Vd[0] * n[0] + Vd[1] * n[1] + Vd[2] * n[2]);
            float rim = edge * edge * edge * 0.4f;
            float k = 0.68f + 0.38f * d;
            const float *b = base[cvs[v].slot];
            float bg[3];
            if (pc->grad && cvs[v].slot == 0) { // glossy colours: fade from the top colour to the bottom colour
                float tt = smooth01((cvs[v].p[1] - ymin) / yr);
                for (int c = 0; c < 3; c++) bg[c] = pc->bot[c] + (pc->top[c] - pc->bot[c]) * tt;
                b = bg;
            }
            // Gloss: a bright spot, a window reflection, a soft sheen, and light bouncing up from below
            float gq = clamp01(H2d[0] * n[0] + H2d[1] * n[1] + H2d[2] * n[2]);
            float g2 = gq * gq, g4 = g2 * g2, g8 = g4 * g4;
            float window = g8 * g4 * 0.9f;                 // window reflection (power 12)
            float sheen = h4 * h2 * 0.5f;                  // soft sheen (power 6)
            float up = clamp01(Gd[0] * n[0] + Gd[1] * n[1] + Gd[2] * n[2]);
            float glow = up * up * 0.5f;
            float spec = shine * 1.3f + window + sheen;
            float rimK = rim;
            if (cvs[v].slot != 3) { spec *= gl; rimK *= gl; } // gloss slider (the eyes keep their own shine)
            for (int c = 0; c < 3; c++) {
                float lit = b[c] * k;
                float bounce = (b[c] + (1 - b[c]) * 0.6f) * k;
                ccol[v][c] = clamp01(lit * (1 - glow) + bounce * glow + spec + rimK * (0.3f + 0.7f * b[c]));
            }
        }
        int n = pc->out0;
        for (int j = 0; j < pc->ni; j++, n++) {
            const float *c = ccol[cix[pc->i0 + j]];
            vbo[n].color[0] = c[0]; vbo[n].color[1] = c[1]; vbo[n].color[2] = c[2];
        }
    }
    GSPGPU_FlushDataCache(vbo + charVbo, (charVboUsed - charVbo) * sizeof(Vertex));
}

static void hero(void)
{
    charVbo = count;
    charBuildStatic();
    charVboEnd = charVboWear + WEAR_TRIS * 3;
    count = charVboEnd; // room for the clothes and accessories
    charBuildWear();
    shadeHero(0);
}
// CHAR_MESH_END

// ---- Saving the character ----
#define CHAR_FILE SAVE_DIR "/hero.sav"
typedef struct {
    char magic[4];
    unsigned int ver;
    PartCfg part[P_N];
    unsigned char pcol[P_N], eye, wst[SAVE_SLOTS], wcol[SAVE_SLOTS], mirror, pad[3];
    unsigned char xst[SAVE_XSLOTS], xcol[SAVE_XSLOTS]; // items after the first SAVE_SLOTS (older files stop before this)
} CharSave;

static int saveChar(void)
{
    mkdir("sdmc:/3ds", 0777);
    mkdir(SAVE_DIR, 0777);
    FILE *f = fopen(CHAR_FILE, "wb");
    if (!f) return 0;
    CharSave sv;
    memset(&sv, 0, sizeof(sv));
    memcpy(sv.magic, "BHCH", 4);
    sv.ver = 4; // 2 = the floating-parts body, 3 = the new items, 4 = more item slots
    memcpy(sv.part, pcfg, sizeof(pcfg));
    memcpy(sv.pcol, pcol, sizeof(pcol));
    sv.eye = eyeCol;
    for (int i = 0; i < W_N; i++) {
        if (i < SAVE_SLOTS) { sv.wst[i] = wearSt[i]; sv.wcol[i] = wearCol[i]; }
        else if (i - SAVE_SLOTS < SAVE_XSLOTS) { sv.xst[i - SAVE_SLOTS] = wearSt[i]; sv.xcol[i - SAVE_SLOTS] = wearCol[i]; }
    }
    sv.mirror = (unsigned char)mirrorOn;
    sv.pad[0] = (unsigned char)!swingOn;
    sv.pad[1] = (unsigned char)(glossLvl + 1); // 0 = never set (older save)
    int ok = fwrite(&sv, sizeof(sv), 1, f) == 1;
    fclose(f);
    return ok;
}

static void loadChar(void)
{
    FILE *f = fopen(CHAR_FILE, "rb");
    if (!f) return;
    CharSave sv;
    memset(&sv, 0, sizeof(sv)); // a shorter (older) file leaves the newer fields empty
    size_t got = fread(&sv, 1, sizeof(sv), f);
    int ok = got >= offsetof(CharSave, pad) + sizeof(sv.pad) && memcmp(sv.magic, "BHCH", 4) == 0 && sv.ver >= 1 && sv.ver <= 4;
    fclose(f);
    if (!ok) return;
    for (int p = 0; p < P_N; p++) {
        PartCfg *c = &pcfg[p];
        *c = sv.part[p];
        for (int k = 0; k < 3; k++) {
            if (!(c->off[k] == c->off[k])) c->off[k] = 0; // (NaN guard)
            if (!(c->rot[k] == c->rot[k])) c->rot[k] = 0;
            if (!(c->ax[k] == c->ax[k])) c->ax[k] = 1;
            c->off[k] = clampR(c->off[k], -1.2f, 1.2f);
            c->rot[k] = clampR(c->rot[k], -3.2f, 3.2f);
            c->ax[k] = clampR(c->ax[k], 0.4f, 2.0f);
        }
        if (!(c->size == c->size)) c->size = 1;
        c->size = clampR(c->size, 0.4f, 2.2f);
        pcol[p] = sv.pcol[p] < NPAL ? sv.pcol[p] : 0;
    }
    if (sv.ver == 1) // moves / sizes / turns made for the old body would bend the new one
        for (int p = 0; p < P_N; p++) {
            PartCfg *c = &pcfg[p];
            for (int k = 0; k < 3; k++) { c->off[k] = 0; c->rot[k] = 0; c->ax[k] = 1; }
            c->size = 1;
        }
    eyeCol = sv.eye < NPAL ? sv.eye : 11;
    for (int i = 0; i < W_N && sv.ver >= 3; i++) { // old clothes no longer exist
        int st = 0, col = 0;
        if (i < SAVE_SLOTS) { st = sv.wst[i]; col = sv.wcol[i]; }
        else if (i - SAVE_SLOTS < SAVE_XSLOTS && sv.ver >= 4) { st = sv.xst[i - SAVE_SLOTS]; col = sv.xcol[i - SAVE_SLOTS]; }
        else col = wearDefault[i];
        if (i >= 5 && i < SAVE_SLOTS && sv.ver == 3 && st == 0 && col == 0) col = wearDefault[i]; // new item in an old file: its normal colour
        wearSt[i] = (unsigned char)(st < wearCount[i] ? st : 0);
        wearCol[i] = (unsigned char)(col < NPAL ? col : 0);
        if (!wearOwned(i)) wearSt[i] = 0; // shop items you have not bought stay off
    }
    mirrorOn = sv.mirror ? 1 : 0;
    swingOn = sv.pad[0] ? 0 : 1;
    glossLvl = (sv.pad[1] >= 1 && sv.pad[1] <= GLOSS_MAX + 1) ? sv.pad[1] - 1 : GLOSS_DEFAULT;
}

// ---- Saving the bubbles and what you bought ----
#define WALLET_FILE SAVE_DIR "/wallet.sav"
typedef struct { char magic[4]; int coins; unsigned int owned; } WalletSave;

static int saveWallet(void)
{
    mkdir("sdmc:/3ds", 0777);
    mkdir(SAVE_DIR, 0777);
    FILE *f = fopen(WALLET_FILE, "wb");
    if (!f) return 0;
    WalletSave sv;
    memset(&sv, 0, sizeof(sv));
    memcpy(sv.magic, "BHWL", 4);
    sv.coins = coins;
    sv.owned = shopOwned;
    int ok = fwrite(&sv, sizeof(sv), 1, f) == 1;
    fclose(f);
    walletDirty = 0;
    return ok;
}

static void loadWallet(void)
{
    FILE *f = fopen(WALLET_FILE, "rb");
    if (!f) return;
    WalletSave sv;
    int ok = fread(&sv, sizeof(sv), 1, f) == 1 && memcmp(sv.magic, "BHWL", 4) == 0;
    fclose(f);
    if (!ok) return;
    coins = sv.coins < 0 ? 0 : sv.coins > COINS_MAX ? COINS_MAX : sv.coins;
    shopOwned = sv.owned & (((1u << W_N) - 1) & ~((1u << W_BOWL) - 1)); // only the shop items can be owned
}

// ---- Drawing the character: every part with its own matrix ----
static int gUView;

// Own turn of a part, plus the walking swing (arms and legs go opposite ways)
static void effRot(int p, float *r)
{
    r[0] = pcfg[p].rot[0] + emRot[p][0]; r[1] = pcfg[p].rot[1] + emRot[p][1]; r[2] = pcfg[p].rot[2] + emRot[p][2];
    if (p >= P_LARM && (charJumpArm != 0 || charJumpLeg != 0)) { // jump pose: arms up and out, legs tucked
        if (p == P_LARM) r[2] -= charJumpArm;
        else if (p == P_RARM) r[2] += charJumpArm;
        else if (p == P_LLEG) { r[2] -= charJumpLeg; r[0] += charJumpLeg * 0.25f; } // legs spread apart a little
        else { r[2] += charJumpLeg; r[0] -= charJumpLeg * 0.15f; }
    }
    if (charSwing == 0 || p < P_LARM) return;
    float s = charSwing * 0.55f;
    if (p == P_LLEG) r[0] += s;
    else if (p == P_RLEG) r[0] -= s;
    else {
        float rz = r[2];
        r[0] += (p == P_LARM ? -s : s) * fabsf(cosf(rz)); // hanging arms swing forward and back
        r[1] += s * 0.6f * fabsf(sinf(rz));               // arms held out to the side flap a little
    }
}

static void partMatrix(C3D_Mtx *out, const C3D_Mtx *root, int p)
{
    const PartCfg *c = &pcfg[p];
    float er[3];
    effRot(p, er);
    float j[3];
    partJoint(p, j);
    Mtx_Copy(out, root);
    Mtx_Translate(out, j[0], j[1], j[2], true);
    if (partOnBody(p)) {
        const PartCfg *b = &pcfg[P_BODY];
        Mtx_RotateY(out, b->rot[1] + emRot[P_BODY][1], true);
        Mtx_RotateX(out, b->rot[0] + emRot[P_BODY][0], true);
        Mtx_RotateZ(out, b->rot[2] + emRot[P_BODY][2], true);
    }
    Mtx_RotateY(out, er[1], true);
    Mtx_RotateX(out, er[0], true);
    Mtx_RotateZ(out, er[2], true);
    Mtx_Scale(out, c->size * c->ax[0], c->size * c->ax[1], c->size * c->ax[2]);
    Mtx_Translate(out, -pivot[p][0], -pivot[p][1], -pivot[p][2], true);
}

static void drawChar(const C3D_Mtx *root)
{
    C3D_Mtx pm[P_N];
    for (int p = 0; p < P_N; p++) partMatrix(&pm[p], root, p);
    float tt = (float)(osGetTime() % 600000) * 0.001f; // seconds, for the bubble buddy's bobbing
    for (int i = 0; i < pieceN; i++) {
        if (pieces[i].ni <= 0) continue;
        if (pieces[i].wslot == W_BUDDY) { // the buddy floats: it drifts up and down and sways a little
            C3D_Mtx bm;
            Mtx_Copy(&bm, &pm[pieces[i].part]);
            Mtx_Translate(&bm, 0.020f * sinf(tt * 1.3f + 1.0f), 0.055f * sinf(tt * 2.1f), 0.018f * cosf(tt * 1.7f), true);
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, gUView, &bm);
        } else C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, gUView, &pm[pieces[i].part]);
        C3D_DrawArrays(GPU_TRIANGLES, pieces[i].out0, pieces[i].ni);
    }
}

// =======================================================================
// NPCs: characters you place in the world (up to MAX_NPC).
// An NPC has a "look" (exactly the same data as your own character: shape of every part, colours, items), a name,
// a line it says, a home spot, and a behaviour. The look is lit once and copied into the NPC's own vertex buffer
// ("baked"), so an NPC costs very little to draw and never disturbs your own character's mesh.
// =======================================================================
#define MAX_NPC 6
#define NPC_WEAR_TRIS 9000        // how many triangles of items an NPC may wear (your own character may wear all 23000)
#define NPC_NAME_MAX 12
#define NPC_LINE_MAX 60           // (keep this under 64: the touch-screen text helpers use 64-byte buffers)
#define NPC_FILE SAVE_DIR "/npcs.sav"
#define NPC_DRAW_DIST 22.0f       // NPCs further away than this are not drawn
#define NPC_RADIUS 0.9f           // how close you can walk to an NPC
#define NPC_SPEED 0.035f          // walking speed (you walk at 0.07)
#define NPC_MEM_RESERVE (4 * 1024 * 1024) // linear memory that always stays free for music and the rest
enum { NPC_STAND, NPC_WANDER, NPC_WAVE, NPC_DANCE, NPC_MODES };
static const char *const npcModeName[NPC_MODES] = {"Stand still", "Wander", "Wave at you", "Dance"};
static const char *const npcAreaName[2] = {"Standing outside", "Standing in the house"};

// Everything that makes a character look the way it does
typedef struct {
    PartCfg part[P_N];
    unsigned char pcol[P_N], eye, wst[W_N], wcol[W_N], gloss, mirror, swing;
} LookCfg;

typedef struct {
    char name[NPC_NAME_MAX + 4], line[NPC_LINE_MAX + 4];
    float x, z;                    // home spot
    unsigned char area, mode, pad[2]; // area: 0 outside, 1 your house
    LookCfg look;
} NpcRec;                          // (this is what gets saved)

typedef struct { signed char part, wslot; int out0, ni; } NpcPiece;
typedef struct {
    float x, z, ang, tx, tz, phase, swing, t, pe; // where it is, where it walks to, walk swing, animation clock, emote strength
    int pause, near;
    Vertex *vbo;                   // the lit mesh (own linear memory)
    int nv, np;
    NpcPiece pc[16];
} NpcRt;                           // (runtime only)

static NpcRec npcRec[MAX_NPC];
static NpcRt npcRt[MAX_NPC];
static int npcN, npcSel;
static int talkNpc = -1, talkT;     // the NPC you are talking to, and how long the speech bubble stays
static float npcPX, npcPZ, npcPAng; // where the player is (filled in by the main loop every frame)
static int npcPArea;

static void lookGet(LookCfg *l)
{
    memcpy(l->part, pcfg, sizeof(pcfg));
    memcpy(l->pcol, pcol, sizeof(pcol));
    l->eye = eyeCol;
    for (int i = 0; i < W_N; i++) { l->wst[i] = wearSt[i]; l->wcol[i] = wearCol[i]; }
    l->gloss = (unsigned char)glossLvl; l->mirror = (unsigned char)mirrorOn; l->swing = (unsigned char)swingOn;
}

static void lookSet(const LookCfg *l)
{
    memcpy(pcfg, l->part, sizeof(pcfg));
    memcpy(pcol, l->pcol, sizeof(pcol));
    eyeCol = l->eye;
    for (int i = 0; i < W_N; i++) { wearSt[i] = l->wst[i]; wearCol[i] = l->wcol[i]; }
    glossLvl = l->gloss; mirrorOn = l->mirror; swingOn = l->swing;
}

static void lookDefault(LookCfg *l)
{
    memset(l, 0, sizeof(*l));
    for (int p = 0; p < P_N; p++) {
        PartCfg *c = &l->part[p];
        c->size = 1;
        for (int k = 0; k < 3; k++) c->ax[k] = 1;
    }
    l->eye = 11;
    for (int i = 0; i < W_N; i++) l->wcol[i] = wearDefault[i];
    l->gloss = GLOSS_DEFAULT; l->mirror = 1; l->swing = 1;
}

static void lookClean(LookCfg *l) // a damaged or hand-edited save must never crash the game
{
    for (int p = 0; p < P_N; p++) {
        PartCfg *c = &l->part[p];
        for (int k = 0; k < 3; k++) {
            if (!(c->off[k] == c->off[k])) c->off[k] = 0;
            if (!(c->rot[k] == c->rot[k])) c->rot[k] = 0;
            if (!(c->ax[k] == c->ax[k])) c->ax[k] = 1;
            c->off[k] = clampR(c->off[k], -1.2f, 1.2f);
            c->rot[k] = clampR(c->rot[k], -3.2f, 3.2f);
            c->ax[k] = clampR(c->ax[k], 0.4f, 2.0f);
        }
        if (!(c->size == c->size)) c->size = 1;
        c->size = clampR(c->size, 0.4f, 2.2f);
        if (l->pcol[p] >= NPAL) l->pcol[p] = 0;
    }
    if (l->eye >= NPAL) l->eye = 11;
    for (int i = 0; i < W_N; i++) {
        if (l->wst[i] >= wearCount[i]) l->wst[i] = 0;
        if (l->wcol[i] >= NPAL) l->wcol[i] = wearDefault[i];
    }
    if (l->gloss > GLOSS_MAX) l->gloss = GLOSS_DEFAULT;
    l->mirror = l->mirror ? 1 : 0;
    l->swing = l->swing ? 1 : 0;
}

// ---- Saving the NPCs ----
typedef struct { char magic[4]; unsigned int ver; int count; } NpcHead;

static int saveNpcs(void)
{
    mkdir("sdmc:/3ds", 0777);
    mkdir(SAVE_DIR, 0777);
    FILE *f = fopen(NPC_FILE, "wb");
    if (!f) return 0;
    NpcHead h;
    memset(&h, 0, sizeof(h));
    memcpy(h.magic, "BHNP", 4);
    h.ver = 1;
    h.count = npcN;
    int ok = fwrite(&h, sizeof(h), 1, f) == 1;
    if (ok && npcN > 0) ok = fwrite(npcRec, sizeof(NpcRec), npcN, f) == (size_t)npcN;
    fclose(f);
    return ok;
}

static void loadNpcs(void)
{
    npcN = 0;
    FILE *f = fopen(NPC_FILE, "rb");
    if (!f) return;
    NpcHead h;
    int ok = fread(&h, sizeof(h), 1, f) == 1 && memcmp(h.magic, "BHNP", 4) == 0 && h.ver == 1 && h.count >= 0;
    if (ok) {
        int n = h.count > MAX_NPC ? MAX_NPC : h.count;
        npcN = (int)fread(npcRec, sizeof(NpcRec), n, f);
    }
    fclose(f);
    for (int i = 0; i < npcN; i++) {
        NpcRec *r = &npcRec[i];
        r->name[NPC_NAME_MAX + 3] = 0;
        r->line[NPC_LINE_MAX + 3] = 0;
        r->name[NPC_NAME_MAX] = 0;
        r->line[NPC_LINE_MAX] = 0;
        if (r->area == 2) { // it stood in the mall, which is gone: it waits outside near where you start
            r->area = 0; r->x = -4.5f + (i % 4) * 3.0f; r->z = -2.0f - (i / 4) * 2.0f;
        }
        if (r->area > 1) r->area = 0;
        if (r->mode >= NPC_MODES) r->mode = NPC_STAND;
        if (!(r->x == r->x)) r->x = 0;
        if (!(r->z == r->z)) r->z = 0;
        clampWorld(&r->x, &r->z);
        lookClean(&r->look);
    }
}

// ---- Lighting an NPC and copying it into its own buffer ----
// Needs: the NPC's look is loaded into the character globals (lookSet) and charBuildWear() has run.
// Returns 0 when there is not enough memory (the old mesh, if any, stays).
static int npcBake(int i)
{
    NpcRt *rt = &npcRt[i];
    int nv = charVboUsed - charVbo;
    if (nv <= 0) return 0;
    size_t bytes = (size_t)nv * sizeof(Vertex);
    if ((size_t)linearSpaceFree() < bytes + NPC_MEM_RESERVE) return 0;
    Vertex *nb = (Vertex *)linearAlloc(bytes);
    if (!nb) return 0;
    shadeHero(0); // the light stays in front of the NPC, whichever way it turns
    memcpy(nb, vbo + charVbo, bytes);
    GSPGPU_FlushDataCache(nb, bytes);
    if (rt->vbo) linearFree(rt->vbo);
    rt->vbo = nb;
    rt->nv = nv;
    rt->np = 0;
    for (int k = 0; k < pieceN && rt->np < 16; k++)
        if (pieces[k].ni > 0) {
            NpcPiece *q = &rt->pc[rt->np++];
            q->part = (signed char)pieces[k].part;
            q->wslot = (signed char)pieces[k].wslot;
            q->out0 = pieces[k].out0 - charVbo;
            q->ni = pieces[k].ni;
        }
    return 1;
}

// ---- Where an NPC may stand ----
static int npcFree(int area, float x, float z) // only for the area you are in right now
{
    if (area == 0) {
        if (!inWorld(x, z)) return 0;
        return !blocked(x, z);
    }
    if (area == 2) {
        if (x < -MI_PX || x > MI_PX || z < MI_ZMIN || z > MI_ZMAX) return 0;
        return !blockedMall(x, z);
    }
    if (x < -ROOM_PX || x > ROOM_PX || z < ROOM_ZMIN || z > ROOM_ZMAX) return 0;
    return !blockedIn(x, z);
}

static void npcPickTarget(int i)
{
    NpcRec *r = &npcRec[i];
    NpcRt *rt = &npcRt[i];
    for (int k = 0; k < 8; k++) {
        float a = rnd() * 2 * CPI, rr = 0.8f + rnd() * 2.4f;
        float x = r->x + sinf(a) * rr, z = r->z + cosf(a) * rr;
        if (npcFree(r->area, x, z)) { rt->tx = x; rt->tz = z; return; }
    }
    rt->tx = r->x; rt->tz = r->z;
}

static void npcResetRt(int i) // (keeps the mesh)
{
    NpcRec *r = &npcRec[i];
    NpcRt *rt = &npcRt[i];
    rt->x = rt->tx = r->x; rt->z = rt->tz = r->z;
    rt->ang = rnd() * 2 * CPI;
    rt->phase = rt->swing = rt->t = rt->pe = 0;
    rt->pause = rand() % 120;
    rt->near = 0;
}

// Put NPC i next to the player (in the area the player is in)
static void npcPlaceNear(int i)
{
    static const float offs[6][2] = {{1.8f, 0}, {1.3f, 1.5f}, {1.3f, -1.5f}, {0, 1.8f}, {0, -1.8f}, {-1.8f, 0}}; // forward, right
    float sa = sinf(npcPAng), ca = cosf(npcPAng), x = npcPX, z = npcPZ;
    for (int k = 0; k < 6; k++) {
        float cx = npcPX + offs[k][0] * sa + offs[k][1] * ca, cz = npcPZ + offs[k][0] * ca - offs[k][1] * sa;
        if (npcFree(npcPArea, cx, cz)) { x = cx; z = cz; break; }
    }
    if (npcPArea == 0 && inPool(x, z)) { // you are swimming: the NPC waits on the edge of the pool
        float a = atan2f(z - BEACH_Z, x - BEACH_X), c = cosf(a), s = sinf(a), r = poolRay(c, s, POOL_RIM + 0.3f);
        x = BEACH_X + c * r; z = BEACH_Z + s * r;
    }
    npcRec[i].area = (unsigned char)npcPArea;
    npcRec[i].x = x;
    npcRec[i].z = z;
    npcResetRt(i);
    npcRt[i].ang = atan2f(npcPX - x, npcPZ - z); // looking at you
}

static float angApproach(float a, float b, float k)
{
    float d = b - a;
    while (d > CPI) d -= 2 * CPI;
    while (d < -CPI) d += 2 * CPI;
    return a + d * k;
}

// ---- Life: walking around, turning to face you ----
static void npcUpdate(int area, float px, float pz)
{
    for (int i = 0; i < npcN; i++) {
        NpcRec *r = &npcRec[i];
        NpcRt *rt = &npcRt[i];
        if (r->area != area) continue;
        rt->t += 1.0f;
        float dxp = px - rt->x, dzp = pz - rt->z, dp = sqrtf(dxp * dxp + dzp * dzp);
        int talking = talkT > 0 && talkNpc == i;
        rt->near = dp < 6.0f;
        int moving = 0, turn = 0;
        float want = rt->ang;
        if (r->mode == NPC_WANDER && !talking) {
            if (rt->pause > 0) rt->pause--;
            else {
                float ddx = rt->tx - rt->x, ddz = rt->tz - rt->z, dd = sqrtf(ddx * ddx + ddz * ddz);
                if (dd < 0.15f) { rt->pause = 80 + rand() % 160; npcPickTarget(i); }
                else {
                    float nx = rt->x + ddx / dd * NPC_SPEED, nz = rt->z + ddz / dd * NPC_SPEED;
                    float ex = px - nx, ez = pz - nz, dn = sqrtf(ex * ex + ez * ez);
                    if (npcFree(area, nx, nz) && !(dn < NPC_RADIUS + 0.05f && dn < dp)) { // (never walks into you)
                        rt->x = nx; rt->z = nz; moving = 1; turn = 1; want = atan2f(ddx, ddz);
                    } else { rt->pause = 40; npcPickTarget(i); }
                }
            }
        }
        if (!moving && (talking || dp < 3.2f) && r->mode != NPC_DANCE) { want = atan2f(dxp, dzp); turn = 1; }
        if (turn) rt->ang = angApproach(rt->ang, want, moving ? 0.2f : 0.12f);
        rt->swing += ((moving ? 1.0f : 0.0f) - rt->swing) * 0.25f;
        if (moving) rt->phase += 0.2f;
        float tgt = ((r->mode == NPC_WAVE && (rt->near || talking)) || r->mode == NPC_DANCE) ? 1.0f : 0.0f;
        rt->pe += (tgt - rt->pe) * 0.12f;
    }
}

// The NPC you could talk to right now (-1 = none)
static int npcFindNear(int area, float px, float pz)
{
    int best = -1;
    float bd = 2.4f * 2.4f;
    for (int i = 0; i < npcN; i++) {
        if (npcRec[i].area != area) continue;
        float dx = npcRt[i].x - px, dz = npcRt[i].z - pz, d = dx * dx + dz * dz;
        if (d < bd) { bd = d; best = i; }
    }
    return best;
}

// NPCs are solid: you can't walk into one (but you can always walk away from one you are stuck in)
static int npcBlockMove(int area, float nx, float nz, float ox, float oz)
{
    for (int i = 0; i < npcN; i++) {
        if (npcRec[i].area != area) continue;
        float dn = sqrtf((nx - npcRt[i].x) * (nx - npcRt[i].x) + (nz - npcRt[i].z) * (nz - npcRt[i].z));
        float dold = sqrtf((ox - npcRt[i].x) * (ox - npcRt[i].x) + (oz - npcRt[i].z) * (oz - npcRt[i].z));
        if (dn < NPC_RADIUS && dn < dold) return 1;
    }
    return 0;
}

static int walkBlocked(int inside, float x, float z, float ox, float oz)
{
    int solid = inside == 2 ? blockedMall(x, z) : inside ? blockedIn(x, z) : (blocked(x, z) && !inPool(x, z)); // you can swim in the pool (NPCs stay out)
    return solid || npcBlockMove(inside, x, z, ox, oz);
}

// ---- Drawing ----
static void npcUseBuf(Vertex *p) // the GPU reads vertices from whichever buffer was set last
{
    C3D_BufInfo *b = C3D_GetBufInfo();
    BufInfo_Init(b);
    BufInfo_Add(b, p, sizeof(Vertex), 2, 0x10);
}

// Emote pose of an NPC (the same moves as the X-button emotes), e = how strongly (0..1)
static void npcPose(int mode, float t, float e, float *bob)
{
    memset(emRot, 0, sizeof(emRot));
    *bob = 0;
    if (e < 0.001f) return;
    if (mode == NPC_WAVE) {
        emRot[P_RARM][2] = (2.4f + 0.35f * sinf(t * 0.45f)) * e;
        emRot[P_LARM][2] = -0.12f * e;
        emRot[P_HEAD][2] = 0.12f * e;
        emRot[P_BODY][2] = 0.04f * e;
    } else if (mode == NPC_DANCE) {
        float ph = t * 0.28f;
        *bob = fabsf(sinf(ph)) * 0.14f * e;
        emRot[P_BODY][2] = 0.12f * sinf(ph) * e;
        emRot[P_BODY][1] = 0.25f * sinf(ph * 0.5f) * e;
        emRot[P_RARM][2] = (1.9f + 0.6f * sinf(ph)) * e;
        emRot[P_LARM][2] = -(1.9f - 0.6f * sinf(ph)) * e;
        emRot[P_LLEG][0] = 0.35f * sinf(ph) * e;
        emRot[P_RLEG][0] = -0.35f * sinf(ph) * e;
        emRot[P_HEAD][2] = -0.15f * sinf(ph) * e;
    }
}

static void npcDrawOne(const C3D_Mtx *view, int i, float x, float y, float z, float ang, float t, float e)
{
    NpcRt *rt = &npcRt[i];
    const NpcRec *r = &npcRec[i];
    if (!rt->vbo || rt->np <= 0) return;
    PartCfg keep[P_N]; // the part matrices read the character globals: lend them this NPC's shape for a moment
    memcpy(keep, pcfg, sizeof(pcfg));
    memcpy(pcfg, r->look.part, sizeof(pcfg));
    float keepSwing = charSwing, keepArm = charJumpArm, keepLeg = charJumpLeg;
    float bob;
    npcPose(r->mode, t, e, &bob);
    charJumpArm = charJumpLeg = 0;
    charSwing = sinf(rt->phase) * rt->swing;
    npcUseBuf(rt->vbo);
    C3D_Mtx root, pm[P_N];
    Mtx_Copy(&root, view);
    Mtx_Translate(&root, x, y + bob, z, true);
    Mtx_RotateY(&root, ang, true);
    for (int p = 0; p < P_N; p++) partMatrix(&pm[p], &root, p);
    float tt = (float)(osGetTime() % 600000) * 0.001f;
    for (int k = 0; k < rt->np; k++) {
        const NpcPiece *q = &rt->pc[k];
        if (q->wslot == W_BUDDY) { // the bubble buddy floats
            C3D_Mtx bm;
            Mtx_Copy(&bm, &pm[(int)q->part]);
            Mtx_Translate(&bm, 0.020f * sinf(tt * 1.3f + 1.0f), 0.055f * sinf(tt * 2.1f), 0.018f * cosf(tt * 1.7f), true);
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, gUView, &bm);
        } else C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, gUView, &pm[(int)q->part]);
        C3D_DrawArrays(GPU_TRIANGLES, q->out0, q->ni);
    }
    memcpy(pcfg, keep, sizeof(pcfg));
    charSwing = keepSwing; charJumpArm = keepArm; charJumpLeg = keepLeg;
}

// All NPCs of the area you are in (only the ones near you and in front of the camera)
static void npcDrawAll(const C3D_Mtx *view, int area, float px, float pz, float vyaw)
{
    int any = 0;
    for (int i = 0; i < npcN; i++) {
        const NpcRt *rt = &npcRt[i];
        if (npcRec[i].area != area || !rt->vbo) continue;
        float dx = rt->x - px, dz = rt->z - pz;
        if (dx * dx + dz * dz > NPC_DRAW_DIST * NPC_DRAW_DIST) continue;
        if (dx * sinf(vyaw) - dz * cosf(vyaw) < -(camDist + 3.0f)) continue; // behind the camera
        npcDrawOne(view, i, rt->x, area ? 0.0f : height(rt->x, rt->z), rt->z, rt->ang, rt->t, rt->pe);
        any = 1;
    }
    if (any) npcUseBuf(vbo); // back to the world's buffer
}

// The NPC shown on the round stage while the NPC Book is open
static void npcDrawStage(const C3D_Mtx *view, float ang)
{
    if (npcSel < 0 || npcSel >= npcN) return;
    NpcRt *rt = &npcRt[npcSel];
    int mode = npcRec[npcSel].mode;
    rt->t += 1.0f;
    rt->phase += 0.2f;
    rt->swing = mode == NPC_WANDER ? 1.0f : 0.0f; // (wanderers walk on the spot)
    npcDrawOne(view, npcSel, 0, 0, 0, ang, rt->t, (mode == NPC_WAVE || mode == NPC_DANCE) ? 1.0f : 0.0f);
    npcUseBuf(vbo);
}

static void npcFreeAll(void)
{
    for (int i = 0; i < MAX_NPC; i++) if (npcRt[i].vbo) { linearFree(npcRt[i].vbo); npcRt[i].vbo = NULL; }
}

// At start-up: read the save and light every NPC (borrowing the character mesh, then giving it back)
static void npcLoadAll(void)
{
    loadNpcs();
    if (npcN <= 0) return;
    LookCfg hero;
    lookGet(&hero);
    for (int i = 0; i < npcN; i++) {
        memset(&npcRt[i], 0, sizeof(NpcRt));
        lookSet(&npcRec[i].look);
        charBuildWear();
        npcBake(i); // (when memory is short this NPC is simply not shown)
        npcResetRt(i);
    }
    lookSet(&hero);
    charBuildWear();
    charDirty = 1;
}

// ---- The round glassy stage the character stands on while you customize ----
static int stageStart, stageCount;
static void stageCol(float t, int rim, float *c)
{
    if (rim) { c[0] = 0.25f; c[1] = 0.62f; c[2] = 0.95f; return; }
    c[0] = mix(0.93f, 0.50f, t); c[1] = mix(0.99f, 0.86f, t); c[2] = 1.0f;
}

static void buildStage(void)
{
    const int seg = 36, rings = 5;
    const float R = 2.6f;
    for (int k = 0; k < rings; k++) {
        float r0 = R * k / rings, r1 = R * (k + 1) / rings, t0 = (float)k / rings, t1 = (float)(k + 1) / rings;
        int rim = k == rings - 1;
        for (int i = 0; i < seg; i++) {
            float a0 = 2 * CPI * i / seg, a1 = 2 * CPI * (i + 1) / seg;
            float c0[3], c1[3];
            stageCol(t0, 0, c0);
            stageCol(t1, rim, c1);
            add(r0 * cosf(a0), 0, r0 * sinf(a0), c0[0], c0[1], c0[2]);
            add(r1 * cosf(a0), 0, r1 * sinf(a0), c1[0], c1[1], c1[2]);
            add(r0 * cosf(a1), 0, r0 * sinf(a1), c0[0], c0[1], c0[2]);
            add(r0 * cosf(a1), 0, r0 * sinf(a1), c0[0], c0[1], c0[2]);
            add(r1 * cosf(a0), 0, r1 * sinf(a0), c1[0], c1[1], c1[2]);
            add(r1 * cosf(a1), 0, r1 * sinf(a1), c1[0], c1[1], c1[2]);
        }
    }
    for (int i = 0; i < seg; i++) { // the side of the stage
        float a0 = 2 * CPI * i / seg, a1 = 2 * CPI * (i + 1) / seg;
        add(R * cosf(a0), 0, R * sinf(a0), 0.25f, 0.62f, 0.95f);
        add(R * cosf(a0), -0.3f, R * sinf(a0), 0.08f, 0.32f, 0.78f);
        add(R * cosf(a1), 0, R * sinf(a1), 0.25f, 0.62f, 0.95f);
        add(R * cosf(a1), 0, R * sinf(a1), 0.25f, 0.62f, 0.95f);
        add(R * cosf(a0), -0.3f, R * sinf(a0), 0.08f, 0.32f, 0.78f);
        add(R * cosf(a1), -0.3f, R * sinf(a1), 0.08f, 0.32f, 0.78f);
    }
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

// ---- Bubble blower: soap bubbles you blow out of your mouth -------------------
#define MAX_BLOWN 40
typedef struct { float x, y, z, vx, vy, vz, size, ph; int life, maxLife; } BlownB;
static BlownB blown[MAX_BLOWN];
static int blownNext;

// A little burst of bubbles in front of the character (py = mouth height, ang = the way you face)
static void blowBubbles(float px, float py, float pz, float ang)
{
    for (int k = 0; k < 3; k++) {
        BlownB *b = &blown[blownNext];
        blownNext = (blownNext + 1) % MAX_BLOWN;
        float a = ang + (rnd() - 0.5f) * 0.7f, sp = 0.05f + rnd() * 0.07f;
        b->x = px + sinf(ang) * 0.55f + (rnd() - 0.5f) * 0.12f;
        b->y = py + (rnd() - 0.5f) * 0.12f;
        b->z = pz + cosf(ang) * 0.55f + (rnd() - 0.5f) * 0.12f;
        b->vx = sinf(a) * sp;
        b->vz = cosf(a) * sp;
        b->vy = 0.006f + rnd() * 0.010f;
        b->size = 0.35f + rnd() * 0.6f; // 1.0 = the size of a world bubble
        b->ph = rnd() * 6.2832f;
        b->maxLife = b->life = 90 + rand() % 50;
    }
}

static void blowUpdate(float t)
{
    for (int i = 0; i < MAX_BLOWN; i++) {
        BlownB *b = &blown[i];
        if (b->life <= 0) continue;
        b->x += b->vx + sinf(t * 2.0f + b->ph) * 0.004f;
        b->z += b->vz + cosf(t * 2.3f + b->ph) * 0.004f;
        b->y += b->vy;
        b->vx *= 0.97f; b->vz *= 0.97f;
        b->vy = b->vy * 0.97f + 0.00018f; // drifts slowly upwards
        b->life--;
    }
}

// ---- The mall: the converted model from mall.h, lit like the house and set on a white plaza ----
static void buildMall(void)
{
    tx = MALL_X; ty = mallY; tz = MALL_Z; ts = 1;
    const float W[3] = {0.96f, 0.98f, 1.0f};
    extrude(MALL_HW + MALL_PLINTH, MALL_HD + MALL_PLINTH, 2.2f, 0, 0.28f, W[0], W[1], W[2], 1, 0); // plaza
    for (int q = 0; q < MALL_NT; q++) {
        const MTri *t = &mallT[q];
        for (int c = 0; c < 3; c++) {
            const float *v = mallV[t->v[c]];
            float nx = t->n[c * 3] / 127.0f, ny = t->n[c * 3 + 1] / 127.0f, nz = t->n[c * 3 + 2] / 127.0f;
            float r = t->r / 255.0f, g = t->g / 255.0f, b = t->b / 255.0f;
            float col[3];
            glossy(nx, ny, nz, r, g, b, col);
            if (t->fl & 2) { col[0] += 0.05f; col[1] += 0.06f; col[2] += 0.08f; } // glass panels shine a little more
            add(MALL_X + MALL_S * v[0], mallY + 0.26f + MALL_S * v[1], MALL_Z + MALL_S * v[2], col[0], col[1], col[2]);
        }
    }
    box(-2.6f, 0.28f, MALL_HD + 0.08f, 2.6f, 0.34f, MALL_HD + 0.95f, 0.15f, 0.58f, 0.97f); // blue welcome mat at the door
}

// ---- The hall inside the mall: shops along the walls, a fountain, benches and plants ----
static void buildMallInterior(void)
{
    tx = 0; ty = 0; tz = 0; ts = 1;
    const float W[3] = {0.96f, 0.98f, 1.0f};
    const float B[3] = {0.15f, 0.58f, 0.97f};
    static const float pan[4][3] = {{0.30f, 0.78f, 1.0f}, {0.50f, 0.90f, 0.35f}, {1.0f, 0.72f, 0.28f}, {0.70f, 0.55f, 0.98f}};
    for (int i = 0; i < 5; i++) // shiny checkered floor
        for (int j = 0; j < 4; j++) {
            int c = (i + j) & 1;
            box(-10.0f + i * 4, -0.3f, -14.0f + j * 4, -6.0f + i * 4, 0, -10.0f + j * 4, c ? 0.80f : 0.97f, c ? 0.93f : 0.99f, 1.0f);
        }
    box(-10.0f, -0.3f, 2.0f, 10.0f, 0, 4.6f, 0.97f, 0.99f, 1.0f);
    box(-10.4f, 0, -14.4f, 10.4f, 7.5f, -14.0f, 0.55f, 0.88f, 0.80f);   // back wall (green glass look)
    box(-10.4f, 0, -14.4f, -10.0f, 7.5f, 4.6f, 0.80f, 0.93f, 1.0f);    // left wall
    box(10.0f, 0, -14.4f, 10.4f, 7.5f, 4.6f, 0.80f, 0.93f, 1.0f);      // right wall
    box(-10.4f, 7.5f, -14.4f, 10.4f, 7.8f, 4.6f, W[0], W[1], W[2]);    // ceiling
    for (int k = 0; k < 4; k++) { // four shops on the back wall
        float xc = -7.5f + k * 5.0f;
        box(xc - 1.8f, 0, -14.0f, xc + 1.8f, 1.1f, -12.7f, pan[k][0], pan[k][1], pan[k][2]);
        box(xc - 1.9f, 1.1f, -14.0f, xc + 1.9f, 1.2f, -12.6f, W[0], W[1], W[2]);
        box(xc - 2.0f, 4.0f, -14.0f, xc + 2.0f, 5.0f, -13.7f, pan[(k + 1) & 3][0], pan[(k + 1) & 3][1], pan[(k + 1) & 3][2]);
        glassRect(xc - 1.8f, 1.4f, xc + 1.8f, 3.6f, -13.95f);
    }
    for (int sd = 0; sd < 2; sd++) // three shops on each side wall
        for (int k = 0; k < 3; k++) {
            float zc = -10.0f + k * 4.5f, xa = sd ? 8.7f : -10.0f, xb = sd ? 10.0f : -8.7f, xf = sd ? 9.8f : -9.95f;
            const float *pc = pan[(k + sd * 2) & 3], *ps = pan[(k + sd * 2 + 1) & 3];
            box(xa, 0, zc - 1.6f, xb, 1.1f, zc + 1.6f, pc[0], pc[1], pc[2]);
            box(xf, 1.4f, zc - 1.6f, xf + 0.15f, 3.6f, zc + 1.6f, 0.62f, 0.92f, 1.0f);
            box(sd ? 9.6f : -10.0f, 4.0f, zc - 1.8f, sd ? 10.0f : -9.6f, 5.0f, zc + 1.8f, ps[0], ps[1], ps[2]);
        }
    // fountain in the middle
    tube(0, 0, 0.6f, -6.0f, 3.3f, 3.3f, 20, W[0], W[1], W[2]);
    pondDisc(0, 0.6f, -6.0f, 3.0f, 2, 1);
    tube(0, 0.6f, 2.6f, -6.0f, 0.25f, 0.20f, 8, W[0], W[1], W[2]);
    ball(0, 3.0f, -6.0f, 0.5f, 6, 10, 0.55f, 0.90f, 1.0f);
    // benches
    for (int sd = 0; sd < 2; sd++) {
        float xa = sd ? 1.5f : -4.5f, xb = sd ? 4.5f : -1.5f;
        box(xa, 0.4f, -1.4f, xb, 0.55f, -0.6f, B[0], B[1], B[2]);
        box(xa + 0.1f, 0, -1.3f, xa + 0.3f, 0.4f, -0.7f, W[0], W[1], W[2]);
        box(xb - 0.3f, 0, -1.3f, xb - 0.1f, 0.4f, -0.7f, W[0], W[1], W[2]);
    }
    // plants in white pots
    for (int i = 0; i < 4; i++) {
        tube(miPlant[i][0], 0, 1.0f, miPlant[i][1], 0.6f, 0.5f, 10, W[0], W[1], W[2]);
        ball(miPlant[i][0], 2.0f, miPlant[i][1], 0.95f, 6, 9, 0.3f, 0.85f, 0.3f);
    }
    // hanging green bubble lamps
    static const float lamp[3][2] = {{0, -11.0f}, {-5.0f, -2.0f}, {5.0f, -2.0f}};
    for (int i = 0; i < 3; i++) {
        tube(lamp[i][0], 5.8f, 7.5f, lamp[i][1], 0.05f, 0.05f, 6, W[0], W[1], W[2]);
        ball(lamp[i][0], 5.3f, lamp[i][1], 0.6f, 6, 10, 0.45f, 0.90f, 0.40f);
    }
    // blue doormat where you leave
    box(-2.2f, 0, 2.6f, 2.2f, 0.05f, 4.4f, B[0], B[1], B[2]);
}

static void buildScene(void)
{
    padY = heightRaw(HX, HZ);
    mallY = heightRaw(MALL_X, MALL_Z);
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
                float h = GRASS_MIN + rnd() * GRASS_VAR, w = 0.03f + rnd() * 0.03f;
                float lean = (rnd() - 0.4f) * 0.30f, light = rnd() * 0.2f;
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
    buildBeach();
    mallStart = count;           // the mall is last, so it can be skipped when it is behind you
    buildMall();
    mallCount = count - mallStart;

    intStart = count;
    buildInterior();
    intCount = count - intStart;
    mallIntStart = count;
    buildMallInterior();
    mallIntCount = count - mallIntStart;

    heroStart = count;
    hero();
    stageStart = count;
    buildStage();
    stageCount = count - stageStart;
    buildRainbow();
    buildFish();
}

// Grass near the character gets pressed down and pushed away from the foot (and swished the way you walk).
// Each blade is a little spring: it keeps its length and tilts, taller blades are floppier, and after you
// step off it rises back slowly with a small wobble. Landing from a jump stomps a wider ring.
static void bendGrass(float px, float pz, float jump)
{
    static float prevX = 0, prevZ = 0, prevJump = 0;
    static int first = 1, stomp = 0;
    if (first) { prevX = px; prevZ = pz; first = 0; }
    float vx = px - prevX, vz = pz - prevZ;
    prevX = px; prevZ = pz;
    float spd = sqrtf(vx * vx + vz * vz);
    if (spd > 1.0f) spd = 0;                          // teleported (door / respawn): not a real step
    float mvx = spd > 0.01f ? vx / spd : 0, mvz = spd > 0.01f ? vz / spd : 0;
    if (prevJump > 0.05f && jump <= 0.0f) stomp = 4;  // just landed
    prevJump = jump;
    float R = 1.3f + (stomp > 0 ? 0.6f : 0.0f);
    if (stomp > 0) stomp--;

    int pcx = (int)floorf((px + 48) / CELL), pcz = (int)floorf((8 - pz) / CELL);
    for (int c = 0; c < CELLS_X * CELLS_Z; c++) {
        int cx = c % CELLS_X, cz = c / CELLS_X;
        int near = abs(cx - pcx) <= 1 && abs(cz - pcz) <= 1 && jump < 0.5f;
        if (!near && !cellBent[c]) continue;
        int any = 0, changed = 0;
        for (int i = 0; i < BPC; i++) {
            int b = c * BPC + i;
            if (bladeH[b] <= 0) continue;
            float dx = bladeX[b] - px, dz = bladeZ[b] - pz;
            float d2 = dx * dx + dz * dz;
            float target = 0, d = 0;
            if (near && d2 < R * R) { d = sqrtf(d2); target = smooth01(1 - d / R); } // flat under the foot, gentle further out
            float a = bendAmt[b], v = bendVel[b];
            if (target > 0 && target > a) {
                // The foot pushes the blade down: quick and firm
                a += (target - a) * 0.55f;
                v = 0;
                float ox, oz;
                if (d < 0.001f) { ox = mvx; oz = mvz != 0 || mvx != 0 ? mvz : 1; }
                else { ox = dx / d; oz = dz / d; }
                ox += mvx * 0.7f; oz += mvz * 0.7f;  // walking swishes the grass along
                float ol = sqrtf(ox * ox + oz * oz);
                if (ol > 0.001f) { bendX[b] = ox / ol; bendZ[b] = oz / ol; }
            } else {
                // Free spring: taller blades are softer, so they rise slower and wobble more
                float soft = 1.15f - 0.5f * (bladeH[b] - GRASS_MIN) / GRASS_VAR;
                v += -0.003f * soft * (a - target);
                v *= 0.94f;
                a += v;
                if (a < -0.25f) { a = -0.25f; v = 0; }
            }
            if (target == 0 && fabsf(a) < 0.003f && fabsf(v) < 0.0006f) {
                if (a == 0 && v == 0) continue; // at rest
                a = 0; v = 0;
            }
            bendAmt[b] = a; bendVel[b] = v;
            float th = a * 1.35f;               // tilt angle (radians); the blade keeps its length
            float sn = sinf(th), cs = cosf(th);
            Vertex *vt = &vbo[cellStart[c] + i * 3 + 2]; // the tip of the blade
            vt->pos[0] = bladeX[b] + bladeLean[b] * (1 - a) + bendX[b] * bladeH[b] * sn;
            vt->pos[1] = bladeY[b] + bladeH[b] * cs;
            vt->pos[2] = bladeZ[b] + bendZ[b] * bladeH[b] * sn;
            changed = 1;
            if (a != 0 || v != 0) any = 1;
        }
        cellBent[c] = any;
        if (changed) GSPGPU_FlushDataCache(vbo + cellStart[c], BPC * 3 * sizeof(Vertex));
    }
}


// ---- Background music: "Glass Skies" -------------------------------------------
// A dreamy Frutiger Aero loop (glass bells, soft pads, water drops) that the game makes by
// itself when it starts, so no music file is needed. It is built in a background thread while
// you play, then looped forever by the 3DS sound chip.
#define MUS_SR 22050
#define MUS_SPB 13780                    // samples per beat (96 BPM)
#define MUS_BARS 16
#define MUS_N (MUS_SPB * 4 * MUS_BARS)   // the whole loop (40 seconds)
#define MUS_TRACK "Glass Skies"

static short *musPcm;                    // the finished loop (in memory the sound chip can read)
static float *musMix;                    // working buffer while it is being made
static float musTab[4096];               // one sine wave, for fast lookups
static volatile int musAbort, musReady;
static unsigned int musSeed = 12345;

static float musRnd(void) { musSeed = musSeed * 1664525u + 1013904223u; return (musSeed >> 8) / 16777216.0f; }
static float musFreq(float m) { return 440.0f * powf(2.0f, (m - 69.0f) / 12.0f); }
static inline float mSin(float cyc) { return musTab[(int)((cyc - floorf(cyc)) * 4096.0f) & 4095]; }
static inline void musPut(int at, float v)
{
    while (at >= MUS_N) at -= MUS_N; // notes that ring past the end wrap round to the start: a seamless loop
    musMix[at] += v;
}
static int musAt(float beat) { return (int)(beat * MUS_SPB); }

// Glass bell / vibraphone: a bright FM tone that rings out
static void musBell(float beat, float note, float vel)
{
    int s0 = musAt(beat), len = (int)(1.8f * MUS_SR);
    float f = musFreq(note), dc = 1.0f / MUS_SR, cp = 0, mp = 0, sp = 0;
    for (int i = 0; i < len; i++) {
        float t = i * dc;
        float env = (1 - expf(-t * 500)) * expf(-t * 2.6f);
        float idx = 0.55f * expf(-t * 7) + 0.06f;
        float m = mSin(mp);
        float v = mSin(cp + m * idx) + 0.18f * mSin(sp) * expf(-t * 9);
        musPut(s0 + i, v * env * vel);
        cp += f * dc; mp += f * 2.0f * dc; sp += f * 4.0f * dc;
    }
}

// Soft airy pad: two slightly detuned oscillators, slow swell in and out
static void musPad(float beat, float beats, float note, float vel)
{
    int s0 = musAt(beat), hold = musAt(beats), rel = (int)(1.2f * MUS_SR), len = hold + rel;
    float f = musFreq(note), dc = 1.0f / MUS_SR, p1 = musRnd(), p2 = musRnd();
    for (int i = 0; i < len; i++) {
        float t = i * dc;
        float a = t < 0.9f ? t / 0.9f : 1.0f;
        if (i > hold) a *= 1.0f - (float)(i - hold) / rel;
        a = a * a * (3 - 2 * a);
        float wob = 1.0f + 0.004f * mSin(t * 0.37f);
        float v = mSin(p1) + 0.22f * mSin(p1 * 2) + 0.08f * mSin(p1 * 3)
                + mSin(p2) + 0.22f * mSin(p2 * 2) + 0.08f * mSin(p2 * 3);
        musPut(s0 + i, v * a * vel * (0.85f + 0.15f * mSin(t * 0.21f + p1)));
        p1 += f * 1.0025f * wob * dc; p2 += f * 0.9975f * dc;
    }
}

// Lead: a round, glassy flute with a little vibrato
static void musLead(float beat, float beats, float note, float vel)
{
    int s0 = musAt(beat), hold = musAt(beats) - 200, rel = (int)(0.35f * MUS_SR), len = hold + rel;
    float f = musFreq(note), dc = 1.0f / MUS_SR, p = 0;
    for (int i = 0; i < len; i++) {
        float t = i * dc;
        float a = t < 0.03f ? t / 0.03f : 0.72f + 0.28f * expf(-(t - 0.03f) * 5);
        if (i > hold) a *= expf(-(float)(i - hold) / rel * 5);
        float vib = 1.0f + 0.006f * mSin(t * 5.2f) * clamp01((t - 0.25f) * 3);
        float m = mSin(p) * (0.10f + 0.15f * expf(-t * 12));
        float v = mSin(p + m) + 0.20f * mSin(p * 2) + 0.05f * mSin(p * 3);
        musPut(s0 + i, v * a * vel);
        p += f * vib * dc;
    }
}

// Round, warm bass
static void musBass(float beat, float beats, float note, float vel)
{
    int s0 = musAt(beat), hold = musAt(beats) - 300, rel = (int)(0.12f * MUS_SR), len = hold + rel;
    float f = musFreq(note), dc = 1.0f / MUS_SR, p = 0;
    for (int i = 0; i < len; i++) {
        float t = i * dc;
        float a = (t < 0.01f ? t / 0.01f : 1.0f) * (0.55f + 0.45f * expf(-t * 3));
        if (i > hold) a *= 1.0f - (float)(i - hold) / rel;
        float v = mSin(p) + 0.30f * mSin(p * 2) * expf(-t * 4) + 0.10f * mSin(p * 3) * expf(-t * 8);
        musPut(s0 + i, v * a * vel);
        p += f * dc;
    }
}

// Water drop: a little "bloop" that slides upwards
static void musDrop(float beat, float note, float vel)
{
    int s0 = musAt(beat), len = (int)(0.32f * MUS_SR);
    float f = musFreq(note), dc = 1.0f / MUS_SR, p = 0;
    for (int i = 0; i < len; i++) {
        float t = i * dc;
        float env = (1 - expf(-t * 900)) * expf(-t * 14);
        musPut(s0 + i, mSin(p) * env * vel);
        p += f * (1.0f + 0.9f * (1 - expf(-t * 30))) * dc;
    }
}

static void musKick(float beat, float vel)
{
    int s0 = musAt(beat), len = (int)(0.35f * MUS_SR);
    float dc = 1.0f / MUS_SR, p = 0;
    for (int i = 0; i < len; i++) {
        float t = i * dc;
        musPut(s0 + i, mSin(p) * expf(-t * 11) * vel);
        p += (48.0f + 95.0f * expf(-t * 35)) * dc;
    }
}

static void musShaker(float beat, float vel)
{
    int s0 = musAt(beat), len = (int)(0.09f * MUS_SR);
    float prev = 0, lp = 0;
    for (int i = 0; i < len; i++) {
        float t = (float)i / MUS_SR, n = musRnd() * 2 - 1;
        float hp = n - prev; prev = n;          // keep only the hiss
        lp += (hp - lp) * 0.6f;
        musPut(s0 + i, lp * (1 - expf(-t * 600)) * expf(-t * 55) * vel);
    }
}

// Echo + a soft room, run over the loop so the tail of the end flows into the start
#define MUS_DLY (MUS_SPB * 3 / 4)  // dotted eighth echo
static float musDl[MUS_DLY], musCb[4][700], musAp[2][300];
static void musEffects(void)
{
    static const int cl[4] = {557, 593, 641, 677}, al[2] = {277, 221};
    int ci[4] = {0, 0, 0, 0}, ai[2] = {0, 0}, di = 0;
    float cf[4] = {0, 0, 0, 0}, dlp = 0;
    int prime = 4 * MUS_SR; // listen to the last 4 seconds first so the echo is already ringing at the start
    for (int pass = 0; pass < 2 && !musAbort; pass++) {
        int from = pass ? 0 : MUS_N - prime, to = MUS_N;
        for (int i = from; i < to; i++) {
            float x = musMix[i];
            // echo with a darker, softer repeat each time
            float d = musDl[di];
            dlp += (d - dlp) * 0.45f;
            musDl[di] = x + dlp * 0.42f;
            if (++di >= MUS_DLY) di = 0;
            float in = (x + d * 0.6f) * 0.25f;
            // room: four combs into two all-passes
            float r = 0;
            for (int k = 0; k < 4; k++) {
                float o = musCb[k][ci[k]];
                cf[k] += (o - cf[k]) * 0.55f;
                musCb[k][ci[k]] = in + cf[k] * 0.84f;
                if (++ci[k] >= cl[k]) ci[k] = 0;
                r += o;
            }
            for (int k = 0; k < 2; k++) {
                float b = musAp[k][ai[k]];
                float o = b - r;
                musAp[k][ai[k]] = r + b * 0.5f;
                if (++ai[k] >= al[k]) ai[k] = 0;
                r = o;
            }
            if (pass) musMix[i] = x + d * 0.30f + r * 0.55f;
        }
    }
}

static void musCompose(void)
{
    // 8 chords, two bars each: Dmaj9  Bm9  Gmaj9  A6  D/F#  Em9  Gmaj7#11  Asus4-A
    static const signed char pad[9][4] = {
        {54, 57, 61, 64}, {54, 57, 61, 62}, {55, 59, 62, 66}, {57, 61, 64, 66},
        {54, 57, 61, 64}, {55, 59, 62, 66}, {55, 59, 61, 66}, {57, 62, 64, 69}, {57, 61, 64, 69}};
    static const signed char arp[9][5] = {
        {62, 66, 69, 73, 76}, {62, 66, 69, 71, 73}, {62, 66, 67, 69, 71}, {61, 64, 66, 69, 73},
        {62, 66, 69, 73, 76}, {64, 66, 67, 71, 74}, {62, 66, 67, 71, 73}, {62, 64, 69, 71, 76}, {61, 64, 69, 71, 76}};
    static const signed char bass[8] = {38, 35, 43, 45, 42, 40, 43, 45};
    static const signed char pat[16] = {0, 2, 4, 3, 1, 3, 2, 4, 0, 2, 4, 3, 2, 4, 3, 1};
    // melody: start beat, length in beats, note (D major pentatonic, so it always fits)
    static const float mel[][3] = {
        {8, 1.5f, 78}, {9.5f, 0.5f, 81}, {10, 1, 83}, {11, 1, 81}, {12, 2.5f, 78}, {14.5f, 0.5f, 76}, {15, 1, 74},
        {16, 1, 71}, {17, 1, 74}, {18, 1.5f, 78}, {19.5f, 0.5f, 76}, {20, 3, 74},
        {24, 1, 76}, {25, 1, 78}, {26, 2, 81}, {28, 1.5f, 83}, {29.5f, 0.5f, 81}, {30, 2, 78},
        {40, 1.5f, 83}, {41.5f, 0.5f, 81}, {42, 1, 78}, {43, 1, 76}, {44, 2, 74}, {46, 1, 76}, {47, 1, 78},
        {48, 1.5f, 86}, {49.5f, 0.5f, 83}, {50, 1, 81}, {51, 1, 78}, {52, 3, 81}, {55, 1, 76},
        {56, 1, 76}, {57, 1, 81}, {58, 1.5f, 83}, {59.5f, 0.5f, 81}, {60, 1, 76}, {61, 2.5f, 78}};
    static const signed char penta[7] = {86, 88, 90, 93, 95, 98, 100};

    for (int c = 0; c < 8 && !musAbort; c++) {
        float b0 = c * 8.0f;
        int last = c == 7;
        for (int k = 0; k < 4; k++) {
            if (last) { musPad(b0, 4, pad[7][k], 0.045f); musPad(b0 + 4, 4, pad[8][k], 0.045f); }
            else musPad(b0, 8, pad[c][k], 0.045f);
        }
        for (int s = 0; s < 16 && !musAbort; s++) {
            const signed char *a = arp[last && s >= 8 ? 8 : c];
            float vel = (s & 1) ? 0.07f : 0.10f;
            if (c < 1) vel *= 0.6f + 0.4f * s / 16.0f; // the loop starts a little softer
            musBell(b0 + s * 0.5f, a[pat[s]] + 12, vel);
        }
        // bass: on the one, a little push before beat three
        for (int bar = 0; bar < 2; bar++) {
            float bb = b0 + bar * 4;
            musBass(bb, 2.5f, bass[c], 0.30f);
            musBass(bb + 2.5f, 1.5f, bass[c] + (bar ? 7 : 0), 0.24f);
        }
    }
    for (int i = 0; i < (int)(sizeof(mel) / sizeof(mel[0])) && !musAbort; i++) {
        musLead(mel[i][0], mel[i][1], mel[i][2], 0.085f);
        musBell(mel[i][0], mel[i][2] + 12, 0.022f); // a faint bell doubles the tune for sparkle
    }
    for (int bar = 0; bar < MUS_BARS && !musAbort; bar++) {
        for (int k = 0; k < 2; k++) { // water drops here and there
            float at = bar * 4 + (int)(musRnd() * 16) * 0.25f;
            musDrop(at, penta[(int)(musRnd() * 7) % 7], 0.06f + musRnd() * 0.04f);
        }
        if (bar >= 4) { musKick(bar * 4, 0.26f); musKick(bar * 4 + 2, 0.20f); if (bar & 1) musKick(bar * 4 + 3.5f, 0.12f); }
        for (int e = 0; e < 8; e++) musShaker(bar * 4 + e * 0.5f, (e & 1) ? 0.05f : 0.022f);
    }
}

// Makes the whole loop into musPcm. Returns 1 when it worked.
static int musGenerate(void)
{
    musMix = (float *)calloc(MUS_N, sizeof(float));
    if (!musMix) return 0;
    for (int i = 0; i < 4096; i++) musTab[i] = sinf(2 * (float)M_PI * i / 4096.0f);
    musCompose();
    musEffects();
    float peak = 0.0001f;
    for (int i = 0; i < MUS_N; i++) peak = fmaxf(peak, fabsf(musMix[i]));
    float g = 0.92f / peak;
    for (int i = 0; i < MUS_N && !musAbort; i++) {
        float v = musMix[i] * g;
        v = v / (1.0f + 0.15f * fabsf(v)) * 1.15f; // gentle soft limit
        musPcm[i] = (short)(clampR(v, -1.0f, 1.0f) * 32000.0f);
    }
    free(musMix);
    musMix = NULL;
    return !musAbort;
}

// ---- Playing the music -----------------------------------------------------------
static int musDsp, musStarted, musPaused = -1;
static float musVol, musVolSet = -1;
static Thread musThread;
static ndspWaveBuf musWave;

static void musGenThread(void *arg)
{
    (void)arg;
    if (musGenerate()) musReady = 1;
}

// Start the sound chip and begin making the music in the background
static void musicInit(void)
{
    musDsp = R_SUCCEEDED(ndspInit()); // needs sdmc:/3ds/dspfirm.cdc (made by the DSP1 app)
    if (!musDsp) return;
    musPcm = (short *)linearAlloc(MUS_N * sizeof(short));
    if (!musPcm) { ndspExit(); musDsp = 0; return; }
    ndspSetOutputMode(NDSP_OUTPUT_STEREO);
    ndspChnReset(0);
    ndspChnSetInterp(0, NDSP_INTERP_LINEAR);
    ndspChnSetRate(0, MUS_SR);
    ndspChnSetFormat(0, NDSP_FORMAT_MONO_PCM16);
    s32 prio = 0x30;
    svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
    prio = prio + 1 > 0x3F ? 0x3F : prio + 1; // a bit lower than the game, so the game never slows down
    musThread = threadCreate(musGenThread, NULL, 64 * 1024, prio, -2, false);
    if (!musThread) musGenThread(NULL); // could not make a thread: build it right now instead
}

// Once per frame: start the loop when it is ready, and fade in / out when the music is switched
static void musicUpdate(void)
{
    if (!musDsp) return;
    if (musReady && !musStarted) {
        DSP_FlushDataCache(musPcm, MUS_N * sizeof(short));
        memset(&musWave, 0, sizeof(musWave));
        musWave.data_vaddr = musPcm;
        musWave.nsamples = MUS_N;
        musWave.looping = true;
        float mix[12] = {0};
        ndspChnSetMix(0, mix);
        ndspChnWaveBufAdd(0, &musWave);
        musStarted = 1;
        musVol = 0;
    }
    if (!musStarted) return;
    float target = musicOn ? 0.85f : 0.0f;
    musVol += (target - musVol) * (musicOn ? 0.03f : 0.08f);
    if (fabsf(target - musVol) < 0.003f) musVol = target;
    int pause = !musicOn && musVol <= 0.0f;
    if (pause != musPaused) { ndspChnSetPaused(0, pause); musPaused = pause; }
    if (musVol != musVolSet) {
        float mix[12] = {0};
        mix[0] = mix[1] = musVol; // left and right speaker
        ndspChnSetMix(0, mix);
        musVolSet = musVol;
    }
}

static void musicExit(void)
{
    musAbort = 1;
    if (musThread) { threadJoin(musThread, U64_MAX); threadFree(musThread); musThread = NULL; }
    if (musDsp) {
        ndspChnWaveBufClear(0);
        ndspExit();
    }
    if (musPcm) { linearFree(musPcm); musPcm = NULL; }
    musDsp = 0;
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
// Shape of a button: small, nearly square ones become round glass orbs, the rest become pills
static float uiOrbRad(int x0, int y0, int x1, int y1, float rad)
{
    int w = x1 - x0, h = y1 - y0, m = w < h ? w : h;
    float r = (w <= 48 && h <= 48 && abs(w - h) <= 8) ? m * 0.5f : rad + 3;
    if (r > m * 0.5f) r = m * 0.5f;
    return r;
}

// Glass-bubble button: see-through tinted body, bright rim, a curved shine on top,
// bounced light at the bottom, a soft coloured glow around it and a tiny sparkle.
static void uiGloss(int x0, int y0, int x1, int y1, float rad, u32 top, u32 bot)
{
    float r = uiOrbRad(x0, y0, x1, y1, rad);
    int w = x1 - x0, h = y1 - y0;
    u32 mid = uiLerp(top, bot, 0.5f);
    // glow around the glass, then the shadow it throws
    uiBox(x0 - 3, y0 - 2, x1 + 3, y1 + 4, r + 3, mid, mid, 26, 8, 0);
    uiBox(x0 - 1, y0 + 2, x1 + 1, y1 + 3, r + 2, RGB(0, 40, 90), RGB(0, 40, 90), 36, 36, 0);
    uiBox(x0, y0 + 1, x1, y1 + 2, r + 1, RGB(0, 30, 80), RGB(0, 30, 80), 60, 60, 0);
    // tinted glass body (the sky and hills show through a little)
    uiBox(x0, y0, x1, y1, r, uiLerp(top, WHITE, 0.12f), bot, 222, 242, 0);
    // darker edge so the orb holds its shape, and a bright rim inside it
    uiBox(x0, y0, x1, y1, r, uiMul(bot, 0.55f), uiMul(bot, 0.55f), 210, 210, 1.3f);
    uiBox(x0 + 1, y0 + 1, x1 - 1, y1 - 1, r - 1, WHITE, WHITE, 200, 45, 1.2f);
    // light bouncing around inside, near the bottom
    int gy = y1 - (int)(h * 0.38f), gi = 3 + w / 10;
    uiBox(x0 + gi, gy, x1 - gi, y1 - 2, r * 0.7f, uiLerp(bot, WHITE, 0.7f), uiLerp(bot, WHITE, 0.7f), 0, 125, 0);
    // curved shine on top
    int si = 2 + w / 12;
    uiBox(x0 + si, y0 + 2, x1 - si, y0 + (int)(h * 0.46f), r * 0.75f > 3 ? r * 0.75f : 3, WHITE, WHITE, 215, 25, 0);
    // tiny sparkle
    if (h >= 20) {
        uiDisc(x1 - w * 0.2f, y1 - h * 0.2f, 2.6f, WHITE, WHITE, 55, 55, 0);
        uiDisc(x1 - w * 0.2f, y1 - h * 0.2f, 1.3f, WHITE, WHITE, 235, 235, 0);
    }
}

// Frosted glass panel
static void uiGlass(int x0, int y0, int x1, int y1, float rad)
{
    uiBox(x0 - 2, y0 - 1, x1 + 2, y1 + 3, rad + 2, RGB(150, 225, 255), RGB(150, 225, 255), 30, 10, 0);
    uiBox(x0, y0 + 2, x1, y1 + 2, rad, RGB(0, 40, 100), RGB(0, 40, 100), 40, 40, 0);
    uiBox(x0, y0, x1, y1, rad, WHITE, RGB(190, 230, 255), 150, 100, 0);
    uiBox(x0 + 6, y1 - (y1 - y0) / 4, x1 - 6, y1 - 2, rad - 3, RGB(190, 240, 255), RGB(190, 240, 255), 0, 80, 0);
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

static void uiIconChar(float cx, float cy)
{
    uiDisc(cx, cy - 6, 7, WHITE, RGB(200, 230, 255), 255, 255, 0);
    uiBox((int)cx - 6, (int)cy + 2, (int)cx + 6, (int)cy + 12, 4, WHITE, RGB(200, 230, 255), 255, 255, 0);
    uiDisc(cx - 2.5f, cy - 7, 1.3f, NAVY, NAVY, 255, 255, 0);
    uiDisc(cx + 2.5f, cy - 7, 1.3f, NAVY, NAVY, 255, 255, 0);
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
enum { UI_PLAY, UI_EDIT, UI_HELP, UI_QUIT, UI_CHAR, UI_TITLE, UI_SHOP, UI_NPC, UI_BAR };
enum { ACT_NONE, ACT_ENTER, ACT_EXIT, ACT_CUSTOMIZE, ACT_QUIT, ACT_EDIT_DONE, ACT_START, ACT_STAND };
enum { B_CUSTOMIZE = 0, B_ENTER, B_AUTORUN, B_CONTROLS, B_QUIT, B_QUIT_YES, B_QUIT_NO, B_HELP_BACK, B_DONE,
       B_TAB, B_CARD = B_TAB + 6, B_ROTL = B_CARD + 6, B_ROTR, B_DEL, B_NEXT, B_MAP,
       B_SW_WALL, B_SW_FLOOR = B_SW_WALL + 6, B_SW_CEIL = B_SW_FLOOR + 6,
       B_GFX_STD = B_SW_CEIL + 6, B_GFX_HD,
       B_CH_OPEN, B_CH_DONE, B_CH_TAB, B_CH_PART = B_CH_TAB + 4, B_CH_MODE = B_CH_PART + 6, B_CH_MIRROR = B_CH_MODE + 3,
       B_CH_MINUS, B_CH_PLUS = B_CH_MINUS + 4, B_CH_RESET = B_CH_PLUS + 4, B_CH_TGT, B_CH_SW = B_CH_TGT + 6,
       B_CH_SLOT = B_CH_SW + NPAL, B_CH_PREV = B_CH_SLOT + W_N, B_CH_NEXT, B_CH_SWING, B_CH_WALK, B_CH_RANDOM, B_CH_PAGE, B_CH_GLOSSM, B_CH_GLOSSP,
       B_SHOP, B_INV, B_MUSIC, B_NAME, B_BIO, B_GFX_TOGGLE, B_START,
       B_SHOP_BACK, B_SHOP_CARD, B_SHOP_BUY = B_SHOP_CARD + SHOP_N,
       B_NPC_BACK, B_NPC_ADD, B_NPC_PREV, B_NPC_NEXT, B_NPC_EDIT, B_NPC_NAME, B_NPC_SAY, B_NPC_MODE, B_NPC_MOVE, B_NPC_DEL, B_HOT,
       B_BAR_X = B_HOT + 9, B_BAR_TALK, B_BAR_DRINKS, B_BAR_FOODS, B_BAR_BACK, B_BAR_ITEM };

typedef struct { int score, inside, hint, npc; } UiCtx; // hint: 0 nothing, 1 house door, 2 doormat, 6 an NPC (npc = its number + 1), 3 mall door, 4 mall doormat, 7 swimming, 8 a bar stool
static UiCtx uic, uicPrev;
static int uiMode = UI_TITLE, uiTab, uiPressed = -1, uiBaseDirty = 1, uiDyn = 1, autoRun;
static int uiFrameN, uiLastTx, uiLastTy, toastT, uiCardItem[6], uiCardN;
static float dragDX, dragDZ;
static int chTab, chPart, chMode, chColTgt, chWSlot, stepHold; // character screen
static int chNpc = -1; // >= 0 while the character screen is editing that NPC instead of your own character
static int wearAvail(int i) { return chNpc >= 0 || wearOwned(i); } // NPCs can wear everything
static int chWalk;     // preview walking on the character screen
static float chAngle;                                           // which way the preview faces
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

// ---- Player profile (name and bio shown on the home screen) -------------------
#define PROFILE_FILE SAVE_DIR "/profile.sav"
#define NAME_MAX_LEN 12
#define BIO_MAX_LEN 40
static char profName[NAME_MAX_LEN + 4] = "mhycakes", profBio[BIO_MAX_LEN + 8] = "hello!";

typedef struct { char magic[4]; char name[NAME_MAX_LEN + 4]; char bio[BIO_MAX_LEN + 8]; } ProfileSave;

static void saveProfile(void)
{
    mkdir("sdmc:/3ds", 0777);
    mkdir(SAVE_DIR, 0777);
    FILE *f = fopen(PROFILE_FILE, "wb");
    if (!f) return;
    ProfileSave sv;
    memset(&sv, 0, sizeof(sv));
    memcpy(sv.magic, "BHPR", 4);
    snprintf(sv.name, sizeof(sv.name), "%s", profName);
    snprintf(sv.bio, sizeof(sv.bio), "%s", profBio);
    fwrite(&sv, sizeof(sv), 1, f);
    fclose(f);
}

static void loadProfile(void)
{
    FILE *f = fopen(PROFILE_FILE, "rb");
    if (!f) return;
    ProfileSave sv;
    int ok = fread(&sv, sizeof(sv), 1, f) == 1 && memcmp(sv.magic, "BHPR", 4) == 0;
    fclose(f);
    if (!ok) return;
    sv.name[sizeof(sv.name) - 1] = 0;
    sv.bio[sizeof(sv.bio) - 1] = 0;
    snprintf(profName, sizeof(profName), "%s", sv.name);
    snprintf(profBio, sizeof(profBio), "%s", sv.bio);
}

// Opens the 3DS keyboard. Returns 1 when the player confirmed a new text.
static int uiAskText(char *dst, int maxLen, const char *hint, int mustFill)
{
    SwkbdState kb;
    char tmp[160];
    memset(tmp, 0, sizeof(tmp));
    swkbdInit(&kb, SWKBD_TYPE_NORMAL, 2, maxLen);
    swkbdSetInitialText(&kb, dst);
    swkbdSetHintText(&kb, hint);
    swkbdSetValidation(&kb, mustFill ? SWKBD_NOTEMPTY_NOTBLANK : SWKBD_ANYTHING, 0, 0);
    if (swkbdInputText(&kb, tmp, sizeof(tmp)) != SWKBD_BUTTON_CONFIRM) return 0;
    int n = 0; // the font only has plain letters, so keep printable ASCII
    for (const unsigned char *p = (const unsigned char *)tmp; *p && n < maxLen; p++)
        if (*p >= 32 && *p < 127) dst[n++] = (char)*p;
    dst[n] = 0;
    return 1;
}

// Text that is cut off instead of running out of its box
static void uiTextClip(const UiFont *f, int x, int y, const char *s, int maxw, u32 col)
{
    char b[64];
    snprintf(b, sizeof(b), "%s", s);
    for (int n = (int)strlen(b); n > 0 && uiTextW(f, b) > maxw; n--) b[n - 1] = 0;
    uiText(f, x, y, b, col, 255);
}

// Up to two lines of text, broken at a space
static void uiTextWrap2(const UiFont *f, int x, int y, int dy, const char *s, int maxw, u32 col)
{
    char tmp[64];
    int len = (int)strlen(s), fit = len;
    for (; fit > 0; fit--) {
        memcpy(tmp, s, fit); tmp[fit] = 0;
        if (uiTextW(f, tmp) <= maxw) break;
    }
    if (fit >= len) { uiText(f, x, y, s, col, 255); return; }
    int brk = fit;
    for (int i = fit; i > 0; i--) if (s[i] == ' ') { brk = i; break; }
    memcpy(tmp, s, brk); tmp[brk] = 0;
    uiText(f, x, y, tmp, col, 255);
    const char *rest = s + brk;
    while (*rest == ' ') rest++;
    uiTextClip(f, x, y + dy, rest, maxw, col);
}

static void uiIconNote(float cx, float cy)
{
    uiDisc(cx - 4, cy + 8, 5, WHITE, RGB(200, 225, 255), 255, 255, 0);
    uiLine(cx + 1, cy + 7, cx + 1, cy - 10, 2.6f, WHITE, 255);
    uiLine(cx + 1, cy - 10, cx + 9, cy - 5, 2.6f, WHITE, 255);
}

static void uiIconBag(float cx, float cy)
{
    uiLine(cx - 4, cy - 3, cx - 4, cy - 8, 2.2f, WHITE, 255);
    uiLine(cx + 4, cy - 3, cx + 4, cy - 8, 2.2f, WHITE, 255);
    uiLine(cx - 4, cy - 8, cx + 4, cy - 8, 2.2f, WHITE, 255);
    uiBox((int)cx - 10, (int)cy - 3, (int)cx + 10, (int)cy + 11, 4, WHITE, RGB(200, 225, 255), 255, 255, 0);
    uiDisc(cx, cy + 4, 2.5f, RGB(205, 40, 150), RGB(205, 40, 150), 255, 255, 0);
}

static void uiIconShop(float cx, float cy)
{
    uiDisc(cx, cy, 12, WHITE, RGB(255, 225, 140), 255, 255, 0);
    uiTextC(&fontB, (int)cx, (int)cy - 9, "$", RGB(220, 120, 0), 255);
}

// The player's little picture: floating head and body in the colours picked on the Character screen
static void uiAvatar(int x0, int y0, int x1, int y1)
{
    int cx = (x0 + x1) / 2;
    u32 hc = uiFromF(pal[pcol[P_HEAD]]), bc = uiFromF(pal[pcol[P_BODY]]);
    uiBox(x0, y0, x1, y1, 10, RGB(235, 247, 255), RGB(150, 205, 250), 255, 255, 0);
    uiBox(x0, y0, x1, y1, 10, WHITE, WHITE, 220, 220, 1);
    uiDisc(cx, y0 + 20, 13, uiLerp(hc, WHITE, 0.35f), hc, 255, 255, 0);
    uiDisc(cx, y0 + 20, 13, uiMul(hc, 0.6f), uiMul(hc, 0.6f), 255, 255, 1.2f);
    uiDisc(cx - 4, y0 + 19, 1.8f, NAVY, NAVY, 255, 255, 0);
    uiDisc(cx + 4, y0 + 19, 1.8f, NAVY, NAVY, 255, 255, 0);
    uiBox(cx - 13, y1 - 18, cx + 13, y1 - 3, 7, uiLerp(bc, WHITE, 0.3f), bc, 255, 255, 0);
    uiBox(cx - 13, y1 - 18, cx + 13, y1 - 3, 7, uiMul(bc, 0.6f), uiMul(bc, 0.6f), 255, 255, 1.2f);
    // little pencil badge: tap to change the look
    uiDisc(x1 - 7, y0 + 7, 7, WHITE, RGB(200, 230, 255), 255, 255, 0);
    uiDisc(x1 - 7, y0 + 7, 7, RGB(20, 100, 225), RGB(20, 100, 225), 255, 255, 1.0f);
    uiLine(x1 - 10, y0 + 10, x1 - 4, y0 + 4, 2.2f, RGB(20, 100, 225), 255);
}

// ---- Inventory / hotbar ----------------------------------------------------------
// Nine hotbar slots. Each one holds an item id (IT_NONE = empty). Tap a slot to hold that item.
enum { IT_NONE, IT_BLOWER, IT_NPC, IT_N };
static unsigned char hotItem[9] = {IT_BLOWER, IT_NPC}; // the first slot starts with the bubble blower, the second one is the NPC Book
static int hotSel;                             // which slot is held (0..8)
static const char *const itemHint[IT_N] = {"", "Bubble Blower: hold X to blow bubbles", "NPC Book: add and customize NPCs"};

// A bubble wand: handle, glowing ring and a couple of soap bubbles
static void uiIconBlower(float cx, float cy)
{
    uiLine(cx - 9, cy + 10, cx + 1, cy, 3.0f, RGB(255, 225, 120), 255);
    uiDisc(cx + 4, cy - 3, 7, WHITE, WHITE, 70, 30, 0);
    uiDisc(cx + 4, cy - 3, 7, RGB(170, 240, 255), RGB(60, 170, 255), 255, 255, 2.2f);
    uiDisc(cx + 10, cy - 10, 2.5f, WHITE, RGB(150, 220, 255), 230, 230, 0);
    uiDisc(cx - 3, cy - 9, 1.8f, WHITE, RGB(150, 220, 255), 200, 200, 0);
}

// A little person for the NPC Book
static void uiIconNpc(float cx, float cy)
{
    uiBox((int)cx - 8, (int)cy + 1, (int)cx + 8, (int)cy + 11, 4, WHITE, RGB(200, 225, 255), 255, 255, 0);
    uiDisc(cx, cy - 4, 7, WHITE, RGB(255, 215, 170), 255, 255, 0);
    uiDisc(cx - 2.5f, cy - 5, 1.3f, NAVY, NAVY, 255, 255, 0);
    uiDisc(cx + 2.5f, cy - 5, 1.3f, NAVY, NAVY, 255, 255, 0);
}

static void uiHotItem(int i, float cx, float cy)
{
    if (hotItem[i] == IT_BLOWER) uiIconBlower(cx, cy);
    else if (hotItem[i] == IT_NPC) uiIconNpc(cx, cy);
}

// ---- Main menu ---------------------------------------------------------------
// Layout: title bar on top; Home / Shop / small buttons on the left; profile card with name,
// bio and music on the right; auto-run switch and inventory underneath.
static void uiBasePlay(void)
{
    memcpy(uiBuf, uiBg, sizeof(uiBuf));

    // hotbar: nine slots, the chosen one is framed in white (tap a slot to pick it)
    uiGlass(6, 4, 314, 36, 12);
    for (int i = 0; i < 9; i++) {
        int x = 18 + i * 32, sel = i == hotSel;
        uiBox(x, 8, x + 28, 32, 11, RGB(0, 70, 150), RGB(20, 130, 215), 165, 120, 0);
        uiBox(x, 8, x + 28, 32, 11, WHITE, WHITE, 170, 50, 1);
        uiBox(x + 4, 10, x + 24, 19, 5, WHITE, WHITE, 85, 5, 0);
        uiHotItem(i, x + 14, 20);
        if (sel) {
            uiBox(x - 4, 4, x + 32, 36, 15, RGB(150, 245, 255), RGB(150, 245, 255), 55, 15, 0);
            uiBox(x - 2, 6, x + 30, 34, 13, WHITE, WHITE, 255, 255, 2.2f);
        }
        uiBtnAdd(B_HOT + i, x - 2, 4, x + 30, 36);
    }

    // left column
    uiButton(B_CUSTOMIZE, 6, 42, 112, 78, 13, RGB(175, 245, 95), RGB(35, 165, 50));
    uiIconHouse(25, 60);
    uiTextSh(&fontB, 44, 51, "Home", WHITE);

    uiButton(B_SHOP, 6, 83, 112, 119, 13, RGB(255, 225, 100), RGB(235, 150, 10));
    uiIconShop(25, 101);
    uiTextSh(&fontB, 44, 92, "Shop", WHITE);

    uiButton(B_CONTROLS, 6, 124, 38, 156, 10, RGB(195, 175, 255), RGB(105, 65, 220));
    uiIconHelp(22, 140);
    uiButton(B_QUIT, 43, 124, 75, 156, 10, RGB(255, 195, 95), RGB(235, 100, 20));
    uiIconQuit(59, 140);
    uiButton(B_GFX_TOGGLE, 80, 124, 112, 156, 10, RGB(120, 245, 235), RGB(0, 165, 190));
    uiTextShC(&fontB, 96, 131, gfxHD ? "HD" : "SD", WHITE);

    // profile card
    uiGlass(118, 42, 314, 156, 13);
    uiAvatar(124, 48, 178, 100);
    uiBtnAdd(B_CH_OPEN, 124, 48, 178, 100);

    uiTextClip(&fontB, 186, 48, profName, 122, NAVY);
    uiLine(186, 69, 308, 69, 1.5f, RGB(90, 150, 220), 200);
    uiBtnAdd(B_NAME, 184, 46, 312, 72);
    uiTextWrap2(&fontS, 186, 74, 14, profBio, 122, RGB(40, 90, 160));
    uiLine(186, 103, 308, 103, 1.5f, RGB(90, 150, 220), 200);
    uiBtnAdd(B_BIO, 184, 73, 312, 106);

    // music
    uiButton(B_MUSIC, 124, 110, 160, 150, 11, RGB(190, 160, 255), RGB(110, 70, 225));
    uiIconNote(142, 130);
    if (!musicOn) uiLine(131, 141, 153, 119, 3.0f, RGB(255, 90, 90), 255); // crossed out when the music is off
    uiBox(165, 110, 308, 150, 11, WHITE, RGB(215, 235, 255), 200, 170, 0);
    uiBox(165, 110, 308, 150, 11, RGB(90, 150, 220), RGB(90, 150, 220), 150, 150, 1);
    if (uiMode != UI_PLAY) { // under the quit question the moving bars are not redrawn, so show still ones
        static const unsigned char wave[22] = {4, 8, 7, 5, 9, 6, 3, 8, 6, 9, 4, 7, 8, 5, 3, 7, 6, 4, 9, 6, 3, 7};
        uiText(&fontS, 173, 112, MUS_TRACK, NAVY, 255);
        for (int i = 0; i < 22; i++) {
            int x = 173 + i * 6, h = wave[i];
            uiBox(x, 138 - h, x + 3, 138 + h, 1.5f, RGB(150, 195, 245), RGB(80, 140, 220), 220, 220, 0);
        }
    }
    uiBtnAdd(B_MUSIC, 165, 110, 308, 150);

    // auto-run switch and inventory
    uiButton(B_AUTORUN, 118, 161, 256, 202, 13, RGB(120, 205, 255), RGB(15, 95, 230));
    uiIconRun(137, 181);
    uiTextSh(&fontS, 153, 174, "Auto-Run", WHITE);
    uiToggle(209, 171, autoRun);

    uiButton(B_INV, 261, 161, 314, 202, 13, RGB(255, 150, 215), RGB(205, 40, 150));
    uiIconBag(287, 180);
}

static void uiDynPlay(void)
{
    // bubble counter
    char buf[32];
    uiGloss(6, 161, 112, 202, 13, RGB(130, 230, 255), RGB(10, 130, 225));
    uiTextShC(&fontS, 59, 163, "Bubbles", WHITE);
    snprintf(buf, sizeof(buf), "%d", uic.score);
    uiTextShC(&fontB, 59, 178, buf, WHITE);
    // floating bubbles
    for (int i = 0; i < 8; i++) {
        float x = uiBub[i].x, y = uiBub[i].y, r = uiBub[i].r;
        uiDisc(x, y, r, WHITE, WHITE, 14, 38, 0);
        uiDisc(x, y, r, WHITE, WHITE, 130, 80, 1.2f);
        uiRR(x + r * 0.35f, y + r * 0.45f, r * 0.35f, r * 0.18f, r * 0.18f, -0.7f, RGB(170, 255, 235), RGB(255, 190, 240), 110, 40, 0);
        uiRR(x - r * 0.35f, y - r * 0.45f, r * 0.35f, r * 0.2f, r * 0.2f, -0.7f, WHITE, WHITE, 150, 70, 0);
    }
    // music player: song name, what it is doing, and bars that dance to the music
    uiText(&fontS, 173, 112, MUS_TRACK, NAVY, 255);
    const char *mst = !musDsp ? "no sound" : !musStarted ? "loading..." : musicOn ? "playing" : "off";
    uiText(&fontS, 301 - uiTextW(&fontS, mst), 112, mst, RGB(40, 110, 190), 255);
    int mpos = musStarted ? (int)ndspChnGetSamplePos(0) : 0;
    for (int i = 0; i < 22; i++) {
        float lv = 0.1f;
        if (musStarted && musVol > 0.01f) {
            int a = mpos + i * 300, sum = 0;
            for (int k = 0; k < 300; k += 6) sum += abs(musPcm[(a + k) % MUS_N]);
            lv = 0.1f + clamp01(sum / 50.0f / 8000.0f) * 0.9f * clamp01(musVol / 0.85f);
        }
        int x = 173 + i * 6, h = 1 + (int)(lv * 8);
        uiBox(x, 138 - h, x + 3, 138 + h, 1.5f, RGB(150, 195, 245), RGB(80, 140, 220), 220, 220, 0);
    }
    // hint bar
    uiGlass(6, 208, 314, 236, 12);
    char hb[64];
    if (uic.hint == 6 && uic.npc >= 1 && uic.npc <= npcN) snprintf(hb, sizeof(hb), "Press A to talk to %s", npcRec[uic.npc - 1].name);
    else hb[0] = 0;
    const char *h = toastT > 0 ? toastMsg
                    : uic.hint == 1 ? "Press A to enter the house"
                    : uic.hint == 2 ? "Press A to go outside"
                    : uic.hint == 3 ? "Press A to enter the mall"
                    : uic.hint == 4 ? "Press A to go outside"
                    : uic.hint == 8 ? "Press A to sit at the beach bar"
                    : (uic.hint == 6 && hb[0]) ? hb
                    : uic.hint == 7 ? (hotItem[hotSel] == IT_BLOWER ? "Swimming!  B: fast   A: leap   X: blow bubbles"
                                       : hotItem[hotSel] == IT_NPC ? "Swimming!  B: fast   A: leap   X: NPC Book"
                                       : "Swimming!  B: fast   A: leap   X: splash")
                    : uic.inside == 2 ? "Walk to the blue doormat to leave the mall"
                    : uic.inside ? "Walk to the doormat to leave  -  tap Home to decorate"
                    : hotItem[hotSel] == IT_BLOWER ? "Pad: walk   B: run   A: jump   X: blow bubbles"
                    : "Pad: walk   B: run   A: jump   X: emote";
    uiTextC(&fontS, 160, 215, h, NAVY, 255);
    // an NPC is talking to you
    if (talkT > 0 && talkNpc >= 0 && talkNpc < npcN) {
        const NpcRec *r = &npcRec[talkNpc];
        uiBox(6, 154, 314, 236, 12, WHITE, RGB(200, 228, 255), 255, 255, 0);
        uiBox(6, 154, 314, 236, 12, RGB(20, 100, 225), RGB(20, 100, 225), 255, 255, 2.5f);
        uiText(&fontB, 16, 158, r->name, RGB(20, 80, 190), 255);
        uiTextWrap2(&fontS, 16, 184, 15, r->line[0] ? r->line : "...", 288, NAVY);
        uiTextC(&fontS, 160, 217, "Press A to close", RGB(40, 110, 190), 255);
    }
}

// ---- Character screen --------------------------------------------------------
static const char *const chTabNames[3] = {"Shape", "Colours", "Items"};
static const char *const chPartNames[P_N] = {"Head", "Body", "L.Arm", "R.Arm", "L.Leg", "R.Leg"};
static const char *const chTgtNames[5] = {"All", "Head", "Body", "Arms", "Legs"};
static const char *const chModeNames[3] = {"Move", "Size", "Turn"};
static const char *const chSlotNames[W_N] = {"Headset", "Hair", "Glasses", "Tie", "Bag", "Bowl hat", "Dolphin", "Necklace", "Buddy"};

static int chPartIsArm(void) { return chPart == P_LARM || chPart == P_RARM; }

static const char *chRowLabel(int row)
{
    static const char *const lab[3][4] = {{"Left / Right", "Down / Up", "Back / Front", ""},
                                          {"Size", "Width", "Height", "Depth"},
                                          {"Turn", "Tilt", "Roll", ""}};
    if (chMode == 1 && row == 2 && chPartIsArm()) return "Length";
    if (chMode == 2 && row == 2 && chPartIsArm()) return "Raise / lower";
    return lab[chMode][row];
}

static int chColIdx(void)
{
    switch (chColTgt) {
    case 0: case 2: return pcol[P_BODY];
    case 1: return pcol[P_HEAD];
    case 3: return pcol[P_LARM];
    case 4: return pcol[P_LLEG];
    default: return eyeCol;
    }
}

static int chPartner(int p) { return p == P_LARM ? P_RARM : p == P_RARM ? P_LARM : p == P_LLEG ? P_RLEG : p == P_RLEG ? P_LLEG : -1; }

static void chMirror(int p) // copy this part, flipped, onto its partner
{
    int q = chPartner(p);
    if (q < 0) return;
    pcfg[q] = pcfg[p];
    pcfg[q].off[0] = -pcfg[p].off[0];
    pcfg[q].rot[1] = -pcfg[p].rot[1];
    pcfg[q].rot[2] = -pcfg[p].rot[2];
}

static float chRound(float v) { return roundf(v * 100.0f) / 100.0f; }

static void chStep(int row, int dir)
{
    PartCfg *c = &pcfg[chPart];
    if (chMode == 0) c->off[row] = chRound(clampR(c->off[row] + dir * 0.04f, -1.2f, 1.2f));
    else if (chMode == 1) {
        if (row == 0) c->size = chRound(clampR(c->size + dir * 0.05f, 0.4f, 2.2f));
        else c->ax[row - 1] = chRound(clampR(c->ax[row - 1] + dir * 0.05f, 0.4f, 2.0f));
    } else {
        int k = row == 0 ? 1 : row == 1 ? 0 : 2; // Turn = around y, Tilt = around x, Roll = around z
        c->rot[k] = clampR(c->rot[k] + dir * (CPI / 36.0f), -3.2f, 3.2f);
        if (fabsf(c->rot[k]) < 0.001f) c->rot[k] = 0;
    }
    if (mirrorOn) chMirror(chPart);
    charDirty = 1;
    uiDyn = 1;
}

static void chSetColour(int ci)
{
    switch (chColTgt) {
    case 0: for (int p = 0; p < P_N; p++) pcol[p] = (unsigned char)ci; break;
    case 1: pcol[P_HEAD] = (unsigned char)ci; break;
    case 2: pcol[P_BODY] = (unsigned char)ci; break;
    case 3: pcol[P_LARM] = pcol[P_RARM] = (unsigned char)ci; break;
    case 4: pcol[P_LLEG] = pcol[P_RLEG] = (unsigned char)ci; break;
    default: eyeCol = (unsigned char)ci; break;
    }
    charRecolor();
    charDirty = 1;
}

static void chResetPart(int p)
{
    PartCfg *c = &pcfg[p];
    for (int k = 0; k < 3; k++) { c->off[k] = 0; c->rot[k] = 0; c->ax[k] = 1; }
    c->size = 1;
}

// ---- NPCs: adding, removing, customizing, talking ----------------------------------------
static LookCfg heroLook;      // your own look, put aside while an NPC is being edited
static int npcNameN;          // so every new NPC gets the next name from the list
static const char *const npcDefName[6] = {"Bubbles", "Splash", "Coral", "Aqua", "Misty", "Pearl"};
static const unsigned short npcItemTris[W_N] = {3672, 4432, 2044, 1636, 3624, 1864, 2064, 1116, 1460}; // triangles per item (for picking a first outfit)

// After charBuildWear(): do the worn items fit an NPC's budget?
static int npcWearFits(void) { return (cixn - cixStaticN) / 3 <= NPC_WEAR_TRIS; }

static void npcTalk(int i)
{
    talkNpc = i;
    talkT = 420;
    uiDyn = 1;
}

// A new NPC next to you, with a random colour and a small first outfit. Returns its number or -1.
static int npcAdd(void)
{
    if (npcN >= MAX_NPC) { uiToast("The NPC Book is full (6 NPCs)"); return -1; }
    int i = npcN;
    NpcRec *r = &npcRec[i];
    memset(r, 0, sizeof(*r));
    memset(&npcRt[i], 0, sizeof(NpcRt));
    snprintf(r->name, sizeof(r->name), "%s", npcDefName[npcNameN++ % 6]);
    snprintf(r->line, sizeof(r->line), "Hi! I'm %s. Welcome to Bubble Hunt!", r->name);
    r->mode = NPC_WANDER;
    lookDefault(&r->look);
    int skin = rand() % NPAL;
    for (int p = 0; p < P_N; p++) r->look.pcol[p] = (unsigned char)skin;
    int a = rand() % W_N, b = rand() % W_N; // one or two items, as long as they stay in the budget
    r->look.wst[a] = 1;
    if (b != a && npcItemTris[a] + npcItemTris[b] <= NPC_WEAR_TRIS) r->look.wst[b] = 1;

    LookCfg hero;
    lookGet(&hero);
    lookSet(&r->look);
    charBuildWear();
    if (!npcWearFits()) { // (should not happen) start with nothing on
        for (int w = 0; w < W_N; w++) wearSt[w] = 0;
        charBuildWear();
    }
    lookGet(&r->look);
    int ok = npcBake(i);
    lookSet(&hero);
    charBuildWear();
    charDirty = 1;
    if (!ok) { uiToast("Not enough memory for another NPC"); return -1; }
    npcPlaceNear(i);
    npcN++;
    npcSel = i;
    return i;
}

static void npcDelete(int i)
{
    if (i < 0 || i >= npcN) return;
    if (npcRt[i].vbo) linearFree(npcRt[i].vbo);
    for (int k = i; k < npcN - 1; k++) { npcRec[k] = npcRec[k + 1]; npcRt[k] = npcRt[k + 1]; }
    memset(&npcRec[npcN - 1], 0, sizeof(NpcRec));
    memset(&npcRt[npcN - 1], 0, sizeof(NpcRt));
    npcN--;
    if (npcSel >= npcN) npcSel = npcN - 1;
    if (npcSel < 0) npcSel = 0;
    talkT = 0;
    talkNpc = -1;
}

// Customize an NPC with the same screen you use for your own character
static void npcEditStart(int i)
{
    npcSel = i;
    lookGet(&heroLook);
    lookSet(&npcRec[i].look);
    charBuildWear();
    chNpc = i;
    uiMode = UI_CHAR;
    chTab = 0;
    chAngle = 0;
    chWalk = 0;
    uiBaseDirty = 1;
    charDirty = 1;
}

static void npcEditFinish(void)
{
    int i = chNpc;
    LookCfg cur;
    lookGet(&cur);
    int ok = npcBake(i); // light the edited look and copy it into the NPC
    if (ok) { npcRec[i].look = cur; saveNpcs(); }
    lookSet(&heroLook); // your own character comes back
    charBuildWear();
    charDirty = 1;
    chNpc = -1;
    uiMode = UI_NPC;
    uiBaseDirty = 1;
    uiToast(ok ? "NPC saved" : "Not enough memory - the old look was kept");
}

static void chRandomize(void)
{
    int skin = rand() % NPAL;
    for (int p = 0; p < P_N; p++) pcol[p] = (unsigned char)skin;
    for (int i = 0; i < W_N; i++) {
        wearSt[i] = (unsigned char)(wearAvail(i) ? rand() % 2 : 0);
        wearCol[i] = (unsigned char)(rand() % NPAL);
    }
    charBuildWear();
    while (chNpc >= 0 && !npcWearFits()) { // an NPC can only wear so much: take random items off until it fits
        int w = rand() % W_N;
        if (!wearSt[w]) continue;
        wearSt[w] = 0;
        charBuildWear();
    }
}

static void chEnd(void)
{
    if (chNpc >= 0) { npcEditFinish(); return; } // an NPC was being edited: back to the NPC Book
    uiMode = UI_PLAY;
    uiBaseDirty = 1;
    uiToast(saveChar() ? "Character saved" : "Could not save to the SD card");
}

static void uiChip(int id, int x0, int y0, int x1, int y1, const char *txt, int sel)
{
    if (sel) {
        uiButton(id, x0, y0, x1, y1, 8, WHITE, RGB(150, 225, 255));
        uiTextC(&fontS, (x0 + x1) / 2, y0 + 3, txt, NAVY, 255);
    } else {
        uiButton(id, x0, y0, x1, y1, 8, RGB(95, 175, 240), RGB(25, 105, 210));
        uiTextShC(&fontS, (x0 + x1) / 2, y0 + 3, txt, WHITE);
    }
}

static void uiSwatch(int id, float cx, float cy, float r, int ci, int sel)
{
    u32 c = uiFromF(pal[ci]);
    int gradient = ci >= NPAL_OLD;
    u32 ct = gradient ? uiFromF(palTop[ci]) : c, cb = gradient ? uiFromF(palBot[ci]) : c;
    if (sel) {
        uiDisc(cx, cy, r + 4, WHITE, WHITE, 255, 255, 0);
        uiDisc(cx, cy, r + 4, NAVY, NAVY, 255, 255, 2.0f);
    }
    uiDisc(cx, cy, r + 1, uiMul(c, 0.5f), uiMul(c, 0.5f), 255, 255, 0);
    uiDisc(cx, cy, r, gradient ? uiLerp(ct, WHITE, 0.2f) : uiLerp(c, WHITE, 0.45f), gradient ? cb : uiMul(c, 0.82f), 255, 255, 0);
    uiRR(cx - r * 0.15f, cy - r * 0.4f, r * 0.5f, r * 0.25f, r * 0.25f, -0.4f, WHITE, WHITE, 200, 60, 0);
    uiBtnAdd(id, (int)(cx - r - 5), (int)(cy - r - 5), (int)(cx + r + 6), (int)(cy + r + 6));
}

// The colour grid: 23 colours per page (8 across), and the last cell flips to the other page
#define PAL_PER_PAGE 23
static int chPalPage;
static void uiPalGrid(int y0, int dy, float r, int cur)
{
    int pages = (NPAL + PAL_PER_PAGE - 1) / PAL_PER_PAGE;
    if (chPalPage >= pages) chPalPage = 0;
    for (int sl = 0; sl < PAL_PER_PAGE; sl++) {
        int i = chPalPage * PAL_PER_PAGE + sl;
        if (i >= NPAL) break;
        uiSwatch(B_CH_SW + i, 24 + (sl % 8) * 38, y0 + (sl / 8) * dy, r, i, i == cur);
    }
    float cx = 24 + 7 * 38, cy = (float)(y0 + 2 * dy);
    uiDisc(cx, cy, r + 1, RGB(20, 100, 225), RGB(20, 100, 225), 255, 255, 0);
    uiDisc(cx, cy, r, RGB(150, 220, 255), RGB(40, 130, 235), 255, 255, 0);
    if (chPalPage + 1 < pages) uiTri(cx - r * 0.3f, cy - r * 0.5f, cx - r * 0.3f, cy + r * 0.5f, cx + r * 0.55f, cy, WHITE, 255);
    else uiTri(cx + r * 0.3f, cy - r * 0.5f, cx + r * 0.3f, cy + r * 0.5f, cx - r * 0.55f, cy, WHITE, 255);
    uiBtnAdd(B_CH_PAGE, (int)(cx - r - 5), (int)(cy - r - 5), (int)(cx + r + 6), (int)(cy + r + 6));
}

static void uiBaseChar(void)
{
    memcpy(uiBuf, uiBg, sizeof(uiBuf));
    uiBtnN = 0;
    uiGloss(-10, -14, 330, 27, 12, RGB(100, 195, 255), RGB(10, 100, 225));
    uiTextSh(&fontB, 10, 4, chNpc >= 0 ? npcRec[chNpc].name : "My Character", WHITE);
    uiButton(B_CH_DONE, 246, 4, 312, 24, 10, RGB(175, 245, 95), RGB(35, 165, 50));
    uiTextShC(&fontS, 279, 7, "Done", WHITE);
    if (chWalk) uiButton(B_CH_WALK, 128, 4, 184, 24, 10, RGB(175, 245, 95), RGB(35, 165, 50));
    else uiButton(B_CH_WALK, 128, 4, 184, 24, 10, RGB(190, 215, 245), RGB(110, 150, 205));
    uiTextShC(&fontS, 156, 7, "Walk", WHITE);
    uiButton(B_CH_RANDOM, 188, 4, 242, 24, 10, RGB(255, 150, 215), RGB(205, 40, 150));
    uiTextShC(&fontS, 215, 7, "Random", WHITE);
    for (int i = 0; i < 3; i++) uiChip(B_CH_TAB + i, 6 + i * 103, 30, 6 + i * 103 + 101, 51, chTabNames[i], i == chTab);

    if (chTab == 0) { // Shape: pick a part, then move / size / turn it
        for (int i = 0; i < P_N; i++) uiChip(B_CH_PART + i, 6 + i * 51, 55, 6 + i * 51 + 49, 76, chPartNames[i], i == chPart);
        for (int i = 0; i < 3; i++) uiChip(B_CH_MODE + i, 6 + i * 68, 81, 6 + i * 68 + 66, 102, chModeNames[i], i == chMode);
        uiText(&fontS, 222, 84, "Mirror", NAVY, 255);
        uiToggle(272, 81, mirrorOn);
        uiBtnAdd(B_CH_MIRROR, 214, 79, 314, 104);
        uiGlass(6, 108, 314, 208, 10);
        int rows = chMode == 1 ? 4 : 3;
        for (int r = 0; r < rows; r++) {
            int y = 113 + r * 23;
            uiText(&fontS, 16, y + 3, chRowLabel(r), NAVY, 255);
            uiButton(B_CH_MINUS + r, 150, y, 186, y + 20, 9, RGB(255, 195, 95), RGB(235, 100, 20));
            uiLine(160, y + 10, 176, y + 10, 3, WHITE, 255);
            uiBox(190, y + 1, 250, y + 19, 7, WHITE, RGB(215, 235, 255), 170, 170, 0);
            uiButton(B_CH_PLUS + r, 254, y, 290, y + 20, 9, RGB(175, 245, 95), RGB(35, 165, 50));
            uiLine(264, y + 10, 280, y + 10, 3, WHITE, 255);
            uiLine(272, y + 4, 272, y + 16, 3, WHITE, 255);
        }
        uiText(&fontS, 12, 217, "Walk swing", NAVY, 255);
        uiToggle(84, 213, swingOn);
        uiBtnAdd(B_CH_SWING, 8, 209, 130, 236);
        uiText(&fontS, 134, 217, "Hold + / -", NAVY, 255);
        uiButton(B_CH_RESET, 214, 211, 314, 233, 10, RGB(255, 195, 95), RGB(235, 100, 20));
        uiTextShC(&fontS, 264, 215, "Reset part", WHITE);
    } else if (chTab == 1) { // Colours
        for (int i = 0; i < 5; i++) uiChip(B_CH_TGT + i, 6 + i * 62, 55, 6 + i * 62 + 60, 76, chTgtNames[i], i == chColTgt);
        uiGlass(6, 82, 314, 179, 10);
        int cur = chColIdx();
        uiPalGrid(97, 34, 14, cur);
        uiText(&fontS, 16, 187, "Gloss", NAVY, 255);
        uiButton(B_CH_GLOSSM, 70, 183, 106, 203, 9, RGB(255, 195, 95), RGB(235, 100, 20));
        uiLine(80, 193, 96, 193, 3, WHITE, 255);
        uiBox(110, 184, 250, 202, 7, WHITE, RGB(215, 235, 255), 170, 170, 0);
        for (int i = 0; i < GLOSS_MAX; i++) { // little bubbles fill up as the gloss goes up
            float bx = 116 + i * 13.0f;
            if (i < glossLvl) uiDisc(bx + 4, 193, 4.5f, RGB(190, 240, 255), RGB(20, 120, 230), 255, 255, 0);
            else uiDisc(bx + 4, 193, 3.5f, RGB(190, 205, 225), RGB(190, 205, 225), 150, 150, 0);
        }
        uiButton(B_CH_GLOSSP, 254, 183, 290, 203, 9, RGB(175, 245, 95), RGB(35, 165, 50));
        uiLine(264, 193, 280, 193, 3, WHITE, 255);
        uiLine(272, 187, 272, 199, 3, WHITE, 255);
        uiText(&fontS, 12, 217, "Pick part, then colour", NAVY, 255);
        uiButton(B_CH_RESET, 214, 211, 314, 233, 10, RGB(255, 195, 95), RGB(235, 100, 20));
        uiTextShC(&fontS, 264, 215, "Reset colours", WHITE);
    } else { // Items
        if (chWSlot < 0 || chWSlot >= W_N) chWSlot = 0;
        for (int i = 0; i < W_N; i++) { // two rows of item chips: 5 on top, the rest below
            int row = i < 5 ? 0 : 1, col = i < 5 ? i : i - 5, w = row ? 77 : 62, y0 = 55 + row * 20;
            uiChip(B_CH_SLOT + i, 6 + col * w, y0, 6 + col * w + w - 2, y0 + 18, chSlotNames[i], i == chWSlot);
        }
        uiButton(B_CH_PREV, 6, 97, 46, 123, 10, RGB(110, 200, 255), RGB(20, 100, 225));
        uiTri(30, 104, 30, 116, 20, 110, WHITE, 255);
        uiGlass(50, 97, 270, 123, 10);
        uiTextC(&fontB, 160, 101, wearAvail(chWSlot) ? wearNames[chWSlot][wearSt[chWSlot]] : "Locked - buy in Shop", NAVY, 255);
        uiButton(B_CH_NEXT, 274, 97, 314, 123, 10, RGB(110, 200, 255), RGB(20, 100, 225));
        uiTri(290, 104, 290, 116, 300, 110, WHITE, 255);
        uiGlass(6, 128, 314, 207, 10);
        uiPalGrid(144, 25, 10, wearCol[chWSlot]);
        uiText(&fontS, 12, 217, !wearAvail(chWSlot) ? "Pop bubbles to buy it" : wearSt[chWSlot] ? "Pick a colour" : "Tap arrows to wear", NAVY, 255);
        uiButton(B_CH_RESET, 214, 211, 314, 233, 10, RGB(255, 195, 95), RGB(235, 100, 20));
        uiTextShC(&fontS, 264, 215, "Take all off", WHITE);
    }
}

static void uiDynChar(void)
{
    char buf[24];
    if (chTab == 0) {
        const PartCfg *c = &pcfg[chPart];
        int rows = chMode == 1 ? 4 : 3;
        for (int r = 0; r < rows; r++) {
            if (chMode == 0) snprintf(buf, sizeof(buf), "%+d", (int)lroundf(c->off[r] * 100));
            else if (chMode == 1) snprintf(buf, sizeof(buf), "%d%%", (int)lroundf((r == 0 ? c->size : c->ax[r - 1]) * 100));
            else snprintf(buf, sizeof(buf), "%+d deg", (int)lroundf(c->rot[r == 0 ? 1 : r == 1 ? 0 : 2] * 57.2958f));
            uiTextC(&fontS, 220, 113 + r * 23 + 3, buf, NAVY, 255);
        }
    } else {
        uiTextC(&fontS, 186, 217, palName[chTab == 1 ? chColIdx() : wearCol[chWSlot]], NAVY, 255);
    }
}

// ---- Shop: spend the bubbles you popped ---------------------------------------------
static int shopSel;                      // the card that is selected
static unsigned char shopSaved[W_N];     // what you were wearing when you came in

static void uiBubbleCoin(float cx, float cy, float r)
{
    uiDisc(cx, cy, r + 1, RGB(20, 100, 225), RGB(20, 100, 225), 255, 255, 0);
    uiDisc(cx, cy, r, RGB(190, 240, 255), RGB(20, 130, 235), 255, 255, 0);
    uiDisc(cx - r * 0.35f, cy - r * 0.4f, r * 0.28f, WHITE, WHITE, 230, 230, 0);
}

static void uiShopIcon(int slot, float cx, float cy)
{
    u32 blue = RGB(40, 120, 235), aqua = RGB(110, 220, 245);
    if (slot == W_NECKLACE) {
        uiLine(cx - 13, cy - 13, cx, cy - 8, 1.6f, RGB(150, 160, 175), 255);
        uiLine(cx + 13, cy - 13, cx, cy - 8, 1.6f, RGB(150, 160, 175), 255);
        uiDisc(cx, cy - 8, 2.5f, RGB(240, 190, 40), RGB(240, 190, 40), 255, 255, 0);
        uiTri(cx - 6.5f, cy + 5, cx + 6.5f, cy + 5, cx, cy - 7, aqua, 255);
        uiDisc(cx, cy + 6, 8, WHITE, aqua, 255, 255, 0);
    } else if (slot == W_BOWL) {
        uiDisc(cx, cy + 3, 13, RGB(190, 235, 255), blue, 255, 255, 0);
        uiLine(cx - 8, cy - 8, cx + 8, cy - 8, 2.5f, WHITE, 255);
        uiDisc(cx - 1, cy + 3, 4, RGB(255, 150, 30), RGB(255, 150, 30), 255, 255, 0);
        uiTri(cx + 3, cy + 3, cx + 9, cy - 1, cx + 9, cy + 7, RGB(255, 150, 30), 255);
        uiDisc(cx + 4, cy - 12, 2, WHITE, WHITE, 255, 255, 0);
    } else if (slot == W_BUDDY) {
        uiLine(cx, cy - 10, cx + 3, cy - 16, 2, RGB(110, 210, 30), 255);
        uiDisc(cx + 7, cy - 16, 3.5f, RGB(130, 230, 40), RGB(130, 230, 40), 255, 255, 0);
        uiDisc(cx, cy, 12, RGB(190, 240, 255), blue, 255, 255, 0);
        uiDisc(cx - 4.5f, cy - 1, 1.8f, NAVY, NAVY, 255, 255, 0);
        uiDisc(cx + 4.5f, cy - 1, 1.8f, NAVY, NAVY, 255, 255, 0);
        uiDisc(cx - 8, cy + 4, 2.2f, RGB(255, 150, 190), RGB(255, 150, 190), 200, 200, 0);
        uiDisc(cx + 8, cy + 4, 2.2f, RGB(255, 150, 190), RGB(255, 150, 190), 200, 200, 0);
    } else {
        uiTri(cx - 9, cy, cx - 17, cy - 9, cx - 17, cy + 5, blue, 255);
        uiTri(cx - 3, cy - 5, cx - 9, cy - 14, cx + 3, cy - 5, blue, 255);
        uiBox((int)cx - 10, (int)cy - 7, (int)cx + 15, (int)cy + 6, 6, RGB(90, 170, 255), blue, 255, 255, 0);
        uiBox((int)cx - 6, (int)cy + 1, (int)cx + 13, (int)cy + 6, 3, WHITE, WHITE, 255, 255, 0);
        uiDisc(cx + 9, cy - 2, 1.6f, NAVY, NAVY, 255, 255, 0);
    }
}

// Try the selected item on (an item you do not own yet is shown on you for a look)
static void shopPreview(void)
{
    for (int i = 0; i < W_N; i++) wearSt[i] = shopSaved[i];
    for (int k = 0; k < SHOP_N; k++)
        if (!wearOwned(shopList[k].slot)) wearSt[shopList[k].slot] = 0;
    if (!wearOwned(shopList[shopSel].slot)) wearSt[shopList[shopSel].slot] = 1;
    charBuildWear();
}

static void shopOpen(void)
{
    uiMode = UI_SHOP;
    shopSel = 0;
    chAngle = 0;
    chWalk = 0;
    memcpy(shopSaved, wearSt, sizeof(shopSaved));
    shopPreview();
    uiBaseDirty = 1;
    charDirty = 1;
}

static void shopLeave(void)
{
    for (int i = 0; i < W_N; i++) wearSt[i] = shopSaved[i]; // what you tried on but did not buy comes off again
    charBuildWear();
    saveChar();
    saveWallet();
    uiMode = UI_PLAY;
    uiBaseDirty = 1;
}

static void shopBuyOrWear(void)
{
    const ShopItem *it = &shopList[shopSel];
    char msg[64];
    if (wearOwned(it->slot)) { // already yours: put it on or take it off
        shopSaved[it->slot] ^= 1;
        shopPreview();
        snprintf(msg, sizeof(msg), shopSaved[it->slot] ? "Wearing the %s" : "Took off the %s", it->shortName);
        uiToast(msg);
    } else if (coins < it->price) {
        snprintf(msg, sizeof(msg), "You need %d more bubbles", it->price - coins);
        uiToast(msg);
    } else {
        coins -= it->price;
        shopOwned |= 1u << it->slot;
        shopSaved[it->slot] = 1;
        shopPreview();
        saveWallet();
        saveChar();
        snprintf(msg, sizeof(msg), "You bought the %s!", it->shortName);
        uiToast(msg);
    }
    uiBaseDirty = 1;
}

static void uiBaseShop(void)
{
    memcpy(uiBuf, uiBg, sizeof(uiBuf));
    uiBtnN = 0;
    uiGloss(-10, -14, 330, 27, 12, RGB(255, 225, 100), RGB(235, 150, 10));
    uiTextSh(&fontB, 10, 4, "Bubble Shop", WHITE);
    uiBox(128, 4, 238, 24, 10, WHITE, RGB(215, 235, 255), 235, 235, 0);
    uiBubbleCoin(142, 14, 6.5f);
    char buf[24];
    snprintf(buf, sizeof(buf), "%d", coins);
    uiTextC(&fontS, 195, 7, buf, NAVY, 255);
    uiButton(B_SHOP_BACK, 246, 4, 312, 24, 10, RGB(175, 245, 95), RGB(35, 165, 50));
    uiTextShC(&fontS, 279, 7, "Back", WHITE);

    for (int k = 0; k < SHOP_N; k++) {
        const ShopItem *it = &shopList[k];
        int x0 = 6 + (k % 2) * 158, y0 = 32 + (k / 2) * 70, x1 = x0 + 150, y1 = y0 + 66, own = wearOwned(it->slot);
        uiBox(x0, y0, x1, y1, 12, WHITE, RGB(200, 228, 255), 255, 255, 0);
        if (k == shopSel) uiBox(x0, y0, x1, y1, 12, RGB(20, 100, 225), RGB(20, 100, 225), 255, 255, 3.0f);
        else uiBox(x0, y0, x1, y1, 12, RGB(130, 190, 245), RGB(130, 190, 245), 255, 255, 1.2f);
        uiShopIcon(it->slot, x0 + 30, y0 + 33);
        uiText(&fontS, x0 + 58, y0 + 8, it->shortName, NAVY, 255);
        uiText(&fontS, x0 + 58, y0 + 24, it->where, RGB(40, 110, 190), 255);
        if (own) uiText(&fontS, x0 + 58, y0 + 44, shopSaved[it->slot] ? "Owned - worn" : "Owned", RGB(30, 140, 40), 255);
        else {
            uiBubbleCoin(x0 + 64, y0 + 51, 6);
            snprintf(buf, sizeof(buf), "%d", it->price);
            uiText(&fontS, x0 + 75, y0 + 44, buf, NAVY, 255);
        }
        uiBtnAdd(B_SHOP_CARD + k, x0, y0, x1, y1);
    }

    // the selected item, and the button to buy / wear it
    const ShopItem *it = &shopList[shopSel];
    int own = wearOwned(it->slot);
    uiGlass(6, 174, 314, 236, 12);
    uiText(&fontB, 16, 178, it->name, NAVY, 255);
    uiText(&fontS, 16, 198, it->desc, RGB(20, 80, 190), 255);
    if (own) uiButton(B_SHOP_BUY, 222, 202, 306, 230, 11, RGB(110, 200, 255), RGB(20, 100, 225));
    else if (coins >= it->price) uiButton(B_SHOP_BUY, 222, 202, 306, 230, 11, RGB(175, 245, 95), RGB(35, 165, 50));
    else uiButton(B_SHOP_BUY, 222, 202, 306, 230, 11, RGB(200, 210, 225), RGB(130, 145, 170));
    if (own) uiTextShC(&fontS, 264, 209, shopSaved[it->slot] ? "Take off" : "Wear", WHITE);
    else {
        snprintf(buf, sizeof(buf), "Buy %d", it->price);
        uiTextShC(&fontS, 264, 209, buf, WHITE);
    }
}

static void uiDynShop(void)
{
    const ShopItem *it = &shopList[shopSel];
    char buf[48];
    if (toastT > 0) uiText(&fontS, 16, 216, toastMsg, RGB(200, 90, 0), 255);
    else if (wearOwned(it->slot)) uiText(&fontS, 16, 216, "You own this one", RGB(30, 140, 40), 255);
    else {
        snprintf(buf, sizeof(buf), "Costs %d bubbles - pop more to earn them", it->price);
        uiText(&fontS, 16, 216, buf, NAVY, 255);
    }
}

// ---- Controls screen / quit question ---------------------------------------------
// ---- NPC Book (touch screen): add, pick, customize, rename, move and delete NPCs ----------------
static int npcDelArm; // the Delete button was tapped once and waits for a second tap

static void uiNpcAvatar(int x0, int y0, int x1, int y1, const LookCfg *l)
{
    int cx = (x0 + x1) / 2;
    u32 hc = uiFromF(pal[l->pcol[P_HEAD]]), bc = uiFromF(pal[l->pcol[P_BODY]]);
    uiBox(x0, y0, x1, y1, 10, RGB(235, 247, 255), RGB(150, 205, 250), 255, 255, 0);
    uiBox(x0, y0, x1, y1, 10, WHITE, WHITE, 220, 220, 1);
    uiDisc(cx, y0 + 22, 14, uiLerp(hc, WHITE, 0.35f), hc, 255, 255, 0);
    uiDisc(cx, y0 + 22, 14, uiMul(hc, 0.6f), uiMul(hc, 0.6f), 255, 255, 1.2f);
    uiDisc(cx - 4, y0 + 21, 1.8f, NAVY, NAVY, 255, 255, 0);
    uiDisc(cx + 4, y0 + 21, 1.8f, NAVY, NAVY, 255, 255, 0);
    uiBox(cx - 14, y1 - 22, cx + 14, y1 - 4, 8, uiLerp(bc, WHITE, 0.3f), bc, 255, 255, 0);
    uiBox(cx - 14, y1 - 22, cx + 14, y1 - 4, 8, uiMul(bc, 0.6f), uiMul(bc, 0.6f), 255, 255, 1.2f);
}

static void npcBookOpen(void)
{
    if (npcSel >= npcN) npcSel = npcN - 1;
    if (npcSel < 0) npcSel = 0;
    uiMode = UI_NPC;
    chAngle = 0;
    npcDelArm = 0;
    talkT = 0;
    uiBaseDirty = 1;
}

static void npcBookLeave(void)
{
    saveNpcs();
    uiMode = UI_PLAY;
    uiBaseDirty = 1;
}

static void uiBaseNpc(void)
{
    memcpy(uiBuf, uiBg, sizeof(uiBuf));
    uiBtnN = 0;
    uiGloss(-10, -14, 330, 27, 12, RGB(195, 175, 255), RGB(105, 65, 220));
    uiTextSh(&fontB, 10, 4, "NPC Book", WHITE);
    if (npcN < MAX_NPC) uiButton(B_NPC_ADD, 112, 4, 238, 24, 10, RGB(175, 245, 95), RGB(35, 165, 50));
    else uiButton(B_NPC_ADD, 112, 4, 238, 24, 10, RGB(200, 210, 225), RGB(130, 145, 170));
    uiTextShC(&fontS, 175, 7, "+ Add NPC", WHITE);
    uiButton(B_NPC_BACK, 246, 4, 312, 24, 10, RGB(255, 195, 95), RGB(235, 100, 20));
    uiTextShC(&fontS, 279, 7, "Back", WHITE);
    uiGlass(6, 212, 314, 236, 12); // status line (drawn in uiDynNpc)

    if (npcN == 0) {
        uiGlass(6, 32, 314, 140, 12);
        uiTextC(&fontB, 160, 52, "No NPCs yet", NAVY, 255);
        uiTextC(&fontS, 160, 82, "Tap  + Add NPC  to place one next to you.", RGB(20, 80, 190), 255);
        uiTextC(&fontS, 160, 98, "Then change how it looks and what it says.", RGB(20, 80, 190), 255);
        return;
    }
    const NpcRec *r = &npcRec[npcSel];
    char buf[48];

    // which NPC
    uiButton(B_NPC_PREV, 6, 30, 46, 56, 10, RGB(110, 200, 255), RGB(20, 100, 225));
    uiTri(30, 37, 30, 49, 20, 43, WHITE, 255);
    uiGlass(50, 30, 270, 56, 10);
    snprintf(buf, sizeof(buf), "NPC %d of %d", npcSel + 1, npcN);
    uiTextC(&fontB, 160, 34, buf, NAVY, 255);
    uiButton(B_NPC_NEXT, 274, 30, 314, 56, 10, RGB(110, 200, 255), RGB(20, 100, 225));
    uiTri(290, 37, 290, 49, 300, 43, WHITE, 255);

    // the card: picture, name (tap to rename), what it says (tap to change), where it stands
    uiGlass(6, 62, 314, 142, 12);
    uiNpcAvatar(12, 68, 70, 136, &r->look);
    uiTextClip(&fontB, 80, 66, r->name, 218, NAVY);
    uiLine(80, 86, 296, 86, 1.5f, RGB(90, 150, 220), 200);
    uiBtnAdd(B_NPC_NAME, 78, 64, 312, 88);
    uiTextWrap2(&fontS, 80, 90, 14, r->line[0] ? r->line : "(says nothing - tap to write)", 224, RGB(40, 90, 160));
    uiLine(80, 119, 296, 119, 1.5f, RGB(90, 150, 220), 200);
    uiBtnAdd(B_NPC_SAY, 78, 88, 312, 121);
    uiText(&fontS, 80, 123, npcAreaName[r->area], RGB(40, 110, 190), 255);

    uiButton(B_NPC_EDIT, 6, 148, 158, 176, 11, RGB(175, 245, 95), RGB(35, 165, 50));
    uiTextShC(&fontS, 82, 155, "Customize look", WHITE);
    uiButton(B_NPC_MODE, 162, 148, 314, 176, 11, RGB(110, 200, 255), RGB(20, 100, 225));
    snprintf(buf, sizeof(buf), "Acts: %s", npcModeName[r->mode]);
    uiTextShC(&fontS, 238, 155, buf, WHITE);
    uiButton(B_NPC_MOVE, 6, 182, 158, 210, 11, RGB(255, 195, 95), RGB(235, 100, 20));
    uiTextShC(&fontS, 82, 189, "Move to me", WHITE);
    uiButton(B_NPC_DEL, 162, 182, 314, 210, 11, RGB(255, 140, 130), RGB(205, 40, 40));
    uiTextShC(&fontS, 238, 189, npcDelArm ? "Tap again to delete" : "Delete", WHITE);
}

static void uiDynNpc(void)
{
    char buf[64];
    if (toastT > 0) uiTextC(&fontS, 160, 217, toastMsg, RGB(200, 90, 0), 255);
    else {
        snprintf(buf, sizeof(buf), "%d of %d NPCs placed   Pad: turn the preview", npcN, MAX_NPC);
        uiTextC(&fontS, 160, 217, buf, NAVY, 255);
    }
}

static void npcAction(int id)
{
    NpcRec *r = (npcSel >= 0 && npcSel < npcN) ? &npcRec[npcSel] : NULL;
    if (id != B_NPC_DEL && npcDelArm) { npcDelArm = 0; uiBaseDirty = 1; }
    switch (id) {
    case B_NPC_BACK: npcBookLeave(); break;
    case B_NPC_ADD:
        if (npcAdd() >= 0) { saveNpcs(); uiToast("NPC added next to you"); }
        uiBaseDirty = 1;
        break;
    case B_NPC_PREV:
    case B_NPC_NEXT:
        if (npcN > 0) npcSel = (npcSel + (id == B_NPC_NEXT ? 1 : npcN - 1)) % npcN;
        chAngle = 0;
        uiBaseDirty = 1;
        break;
    case B_NPC_EDIT: if (r) npcEditStart(npcSel); break;
    case B_NPC_NAME:
        if (r && uiAskText(r->name, NPC_NAME_MAX, "NPC name", 1)) { saveNpcs(); uiToast("Name saved"); }
        uiBaseDirty = 1;
        break;
    case B_NPC_SAY:
        if (r && uiAskText(r->line, NPC_LINE_MAX, "What does it say?", 0)) { saveNpcs(); uiToast("Saved - press A next to it to hear it"); }
        uiBaseDirty = 1;
        break;
    case B_NPC_MODE:
        if (r) { r->mode = (unsigned char)((r->mode + 1) % NPC_MODES); saveNpcs(); }
        uiBaseDirty = 1;
        break;
    case B_NPC_MOVE:
        if (r) { npcPlaceNear(npcSel); saveNpcs(); uiToast("Moved next to you"); }
        uiBaseDirty = 1;
        break;
    case B_NPC_DEL:
        if (!r) break;
        if (!npcDelArm) { npcDelArm = 1; uiToast("Tap Delete again to remove it"); }
        else { npcDelArm = 0; npcDelete(npcSel); saveNpcs(); uiToast("NPC deleted"); }
        uiBaseDirty = 1;
        break;
    }
}

static void uiBaseHelp(void)
{
    memcpy(uiBuf, uiBg, sizeof(uiBuf));
    uiBtnN = 0;
    uiGlass(8, 8, 312, 232, 14);
    uiText(&fontB, 22, 14, "Controls", NAVY, 255);
    static const char *const rows[][2] = {
        {"Circle Pad / D-Pad", "Walk"}, {"B", "Run / swim fast"}, {"A", "Jump / door / talk"},
        {"X", "Emote (again: next one)"}, {"L / R", "Turn the camera"},
        {"Y / SELECT", "Camera view / reset"}, {"Touch screen", "Menu and decorating"}, {"START", "Quit"},
        {"Customize:", ""}, {"Circle Pad / D-Pad", "Move the piece"}, {"L / R", "Turn it"},
        {"A", "Pick the next piece"}, {"X", "Remove it"}, {"B or START", "Done"}};
    for (int i = 0; i < 14; i++) {
        int y = 34 + i * 12;
        if (i == 8) uiText(&fontS, 22, y, rows[i][0], RGB(40, 120, 30), 255);
        else {
            uiText(&fontS, 22, y, rows[i][0], RGB(20, 80, 190), 255);
            uiText(&fontS, 160, y, rows[i][1], NAVY, 255);
        }
    }
    uiButton(B_HELP_BACK, 112, 206, 208, 228, 10, RGB(175, 245, 95), RGB(35, 165, 50));
    uiTextShC(&fontS, 160, 210, "Back", WHITE);
}

// ---- Title screen: big glossy "Frutiger Aero" with flowing swooshes ----------------
static unsigned char titleMask[UI_W * UI_H]; // how much of each pixel is title letter (for the shimmer)
static int titleY0 = UI_H, titleY1 = 0;

// A flowing ribbon: soft edges, thickest in the middle, pointed at both ends
static void uiRibbon(float y0, float amp, float freq, float phase, float slope, float thick, u32 c0, u32 c1, int a)
{
    for (int x = 0; x < UI_W; x++) {
        float u = x / (float)(UI_W - 1);
        float cy = y0 + slope * (u - 0.5f) + amp * sinf(u * freq + phase);
        float th = thick * sinf(u * CPI);
        if (th < 0.4f) continue;
        u32 col = uiLerp(c0, c1, u);
        for (int y = (int)(cy - th) - 1; y <= (int)(cy + th) + 1; y++) {
            float d = fabsf(y + 0.5f - cy) / th;
            if (d >= 1) continue;
            uiBlend(x, y, col, (int)(a * (1 - d * d)));
            if (d < 0.25f) uiBlend(x, y, WHITE, (int)(a * 0.7f * (1 - d * 4)));
        }
    }
}

// Big glossy text: soft white glow, dark-blue outline, aqua-to-blue fill with a shine on the top half.
// The 18px font is scaled up smoothly to targetW pixels wide. Returns the height it used.
#define TT_PAD 8
static unsigned char tcA[160 * 24], tcB[UI_W * 90], tcC[UI_W * 90], tcD[UI_W * 90];
static int uiTitleText(const UiFont *f, const char *s, int cx, int top, int targetW)
{
    int w1 = uiTextW(f, s) + 2, h1 = f->h;
    if (w1 > 160) w1 = 160;
    memset(tcA, 0, sizeof(tcA));
    int pen = 1;
    for (const char *p = s; *p; p++) {
        int c = (unsigned char)*p;
        if (c < 32 || c > 126) c = '?';
        const FGlyph *g = &f->g[c - 32];
        const unsigned char *b = f->bits + g->off;
        for (int yy = 0; yy < h1; yy++)
            for (int xx = 0; xx < g->gw; xx++) {
                int x = pen + g->xo + xx;
                if (x < 0 || x >= w1) continue;
                if (b[yy * g->gw + xx] > tcA[yy * 160 + x]) tcA[yy * 160 + x] = b[yy * g->gw + xx];
            }
        pen += g->adv;
    }
    float sc = targetW / (float)w1;
    int W = (int)(w1 * sc), H = (int)(h1 * sc);
    while (W + 2 * TT_PAD > UI_W || H + 2 * TT_PAD > 90) { sc *= 0.95f; W = (int)(w1 * sc); H = (int)(h1 * sc); }
    int BW = W + 2 * TT_PAD, BH = H + 2 * TT_PAD;
    memset(tcB, 0, BW * BH);
    // smooth (bilinear) enlargement
    for (int Y = 0; Y < H; Y++) {
        float sy = (Y + 0.5f) / sc - 0.5f;
        int y0 = (int)floorf(sy); float fy = sy - y0;
        for (int X = 0; X < W; X++) {
            float sx = (X + 0.5f) / sc - 0.5f;
            int x0 = (int)floorf(sx); float fx = sx - x0;
            float v = 0;
            for (int j = 0; j < 2; j++)
                for (int i = 0; i < 2; i++) {
                    int xx = x0 + i, yy = y0 + j;
                    float wgt = (i ? fx : 1 - fx) * (j ? fy : 1 - fy);
                    if (xx >= 0 && xx < w1 && yy >= 0 && yy < h1) v += tcA[yy * 160 + xx] * wgt;
                }
            tcB[(Y + TT_PAD) * BW + X + TT_PAD] = (unsigned char)(v > 255 ? 255 : v);
        }
    }
    // blurred copy for the glow (box blur, across then down)
    const int R = 4;
    for (int y = 0; y < BH; y++) {
        int sum = 0;
        for (int x = 0; x < R; x++) sum += tcB[y * BW + x];
        for (int x = 0; x < BW; x++) {
            if (x + R < BW) sum += tcB[y * BW + x + R];
            if (x - R - 1 >= 0) sum -= tcB[y * BW + x - R - 1];
            tcC[y * BW + x] = (unsigned char)(sum / (2 * R + 1));
        }
    }
    for (int x = 0; x < BW; x++) {
        int sum = 0;
        for (int y = 0; y < R; y++) sum += tcC[y * BW + x];
        for (int y = 0; y < BH; y++) {
            if (y + R < BH) sum += tcC[(y + R) * BW + x];
            if (y - R - 1 >= 0) sum -= tcC[(y - R - 1) * BW + x];
            tcD[y * BW + x] = (unsigned char)(sum / (2 * R + 1));
        }
    }
    int ox = cx - BW / 2, oy = top - TT_PAD;
    // 1: glow   2: shadow   3: outline   4: fill and shine
    for (int y = 0; y < BH; y++)
        for (int x = 0; x < BW; x++) {
            int g = tcD[y * BW + x] * 3;
            if (g > 255) g = 255;
            if (g > 0) uiBlend(ox + x, oy + y, RGB(200, 248, 255), g * 7 / 10);
        }
    for (int y = 3; y < BH; y++)
        for (int x = 0; x < BW; x++) {
            int c = tcB[(y - 3) * BW + x];
            if (c) uiBlend(ox + x, oy + y, RGB(0, 35, 100), c / 2);
        }
    for (int y = 0; y < BH; y++)
        for (int x = 0; x < BW; x++) {
            int m = 0;
            for (int j = -1; j <= 1; j++)
                for (int i = -1; i <= 1; i++) {
                    int xx = x + i, yy = y + j;
                    if (xx >= 0 && xx < BW && yy >= 0 && yy < BH && tcB[yy * BW + xx] > m) m = tcB[yy * BW + xx];
                }
            if (m) uiBlend(ox + x, oy + y, RGB(0, 52, 138), m * 15 / 16);
        }
    for (int y = TT_PAD; y < TT_PAD + H; y++) {
        float t = (y - TT_PAD) / (float)H;
        u32 col = t < 0.5f ? uiLerp(RGB(235, 252, 255), RGB(90, 205, 255), t * 2)
                           : uiLerp(RGB(90, 205, 255), RGB(0, 120, 230), (t - 0.5f) * 2);
        if (t > 0.82f) col = uiLerp(col, RGB(130, 240, 255), (t - 0.82f) / 0.18f * 0.55f); // light bouncing at the bottom
        for (int x = 0; x < BW; x++) {
            int c = tcB[y * BW + x];
            if (!c) continue;
            uiBlend(ox + x, oy + y, col, c);
            if (t < 0.5f) uiBlend(ox + x, oy + y, WHITE, (int)(c * (0.62f - 0.4f * (t / 0.5f)))); // the shine ends in a sharp edge
            int px = ox + x, py = oy + y;
            if ((unsigned)px < UI_W && (unsigned)py < UI_H) titleMask[py * UI_W + px] = (unsigned char)c;
        }
    }
    if (oy + TT_PAD < titleY0) titleY0 = oy + TT_PAD;
    if (oy + TT_PAD + H > titleY1) titleY1 = oy + TT_PAD + H;
    return H;
}

static void uiBaseTitle(void)
{
    memcpy(uiBuf, uiBg, sizeof(uiBuf));
    // flowing swooshes behind the logo
    uiRibbon(96, 16, 6.8f, 0.4f, -26, 26, RGB(255, 255, 255), RGB(150, 235, 255), 120);
    uiRibbon(118, 12, 6.0f, 2.2f, 22, 17, RGB(170, 255, 220), RGB(255, 255, 255), 105);
    uiRibbon(86, 10, 7.4f, 3.9f, 30, 12, RGB(120, 215, 255), RGB(255, 255, 255), 95);
    memset(titleMask, 0, sizeof(titleMask));
    titleY0 = UI_H; titleY1 = 0;
    int h1 = uiTitleText(&fontB, "Frutiger", 160, 10, 236);
    uiTitleText(&fontB, "Aero", 160, 10 + h1 - 4, 160);
    uiGlass(88, 146, 232, 164, 9);
    uiTextC(&fontS, 160, 148, "made by mhycakes", NAVY, 255);
    uiButton(B_START, 92, 172, 228, 208, 18, RGB(175, 245, 95), RGB(35, 165, 50));
    uiTextShC(&fontB, 160, 181, "Start", WHITE);
}

static void uiDynTitle(void)
{
    // floating bubbles
    for (int i = 0; i < 8; i++) {
        float x = uiBub[i].x, y = uiBub[i].y, r = uiBub[i].r;
        uiDisc(x, y, r, WHITE, WHITE, 14, 38, 0);
        uiDisc(x, y, r, WHITE, WHITE, 130, 80, 1.2f);
        uiRR(x + r * 0.35f, y + r * 0.45f, r * 0.35f, r * 0.18f, r * 0.18f, -0.7f, RGB(170, 255, 235), RGB(255, 190, 240), 110, 40, 0);
        uiRR(x - r * 0.35f, y - r * 0.45f, r * 0.35f, r * 0.2f, r * 0.2f, -0.7f, WHITE, WHITE, 150, 70, 0);
    }
    // a shine sweeps across the letters, then rests a moment
    int ph = uiFrameN % 300;
    if (ph < 150 && titleY1 > titleY0) {
        float xc = -40 + ph * (UI_W + 120) / 150.0f;
        for (int y = titleY0; y < titleY1; y++) {
            float cx = xc - (y - titleY0) * 0.6f;
            for (int x = (int)cx - 16; x <= (int)cx + 16; x++) {
                if ((unsigned)x >= UI_W) continue;
                int m = titleMask[y * UI_W + x];
                if (!m) continue;
                float k = 1 - fabsf(x - cx) / 17.0f;
                uiBlend(x, y, WHITE, (int)(m * k * 0.85f));
            }
        }
    }
    // twinkling stars
    static const short st[6][3] = {{36, 30, 8}, {286, 24, 9}, {250, 100, 6}, {58, 112, 7}, {290, 140, 6}, {150, 6, 5}};
    for (int i = 0; i < 6; i++) {
        float tw = (sinf(uiFrameN * 0.09f + i * 1.9f) + 1) * 0.5f;
        float sz = st[i][2] * (0.4f + 0.6f * tw);
        int a = (int)(230 * tw);
        uiSoft(st[i][0], st[i][1], sz * 1.4f, WHITE, a / 2);
        uiLine(st[i][0] - sz, st[i][1], st[i][0] + sz, st[i][1], 1.3f, WHITE, a);
        uiLine(st[i][0], st[i][1] - sz, st[i][0], st[i][1] + sz, 1.3f, WHITE, a);
    }
    // the Start button glows gently
    float pu = (sinf(uiFrameN * 0.1f) + 1) * 0.5f;
    uiBox(90, 170, 230, 210, 20, RGB(210, 255, 170), RGB(210, 255, 170), (int)(8 + 36 * pu), 0, 0);
    uiTextShC(&fontS, 160, 216, toastT > 0 ? toastMsg : "Press A or tap Start   -   START quits", WHITE);
}

// Leave the title: the camera swings round to behind the character
static void titleBegin(void)
{
    uiMode = UI_PLAY;
    uiBaseDirty = 1;
    camYaw = fmodf(camYaw, 2 * CPI);
    if (camYaw > CPI) camYaw -= 2 * CPI;
    else if (camYaw < -CPI) camYaw += 2 * CPI;
    camYawT = 0; camPitchT = 0; camDistT = 5.0f;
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
    float sc = MM_SC;
    {
        u32 fl = uiFromF(floorCols[styleFloor]), wl = uiFromF(wallCols[styleWall]), ce = uiFromF(ceilCols[styleCeil]);
        uiBox(MM_X0, MM_Y0, MM_X0 + MM_W, MM_Y0 + MM_H, 4, fl, uiMul(fl, 0.88f), 255, 255, 0);
        uiBox(MM_X0, MM_Y0, MM_X0 + MM_W, MM_Y0 + MM_H, 4, uiMul(wl, 0.8f), uiMul(wl, 0.8f), 255, 255, 3.0f);
        uiBox(MM_X0, MM_Y0, MM_X0 + MM_W, MM_Y0 + 3, 2, ce, ce, 255, 255, 0);
        uiDisc(mmX(-1.5f), mmY(-1.0f), 2.1f * MM_SC, RGB(150, 225, 255), RGB(60, 170, 245), 200, 200, 0);              // rug
        uiBox((int)mmX(-5.5f), (int)mmY(-6.6f), (int)mmX(-1.5f), (int)mmY(-4.8f), 3, RGB(60, 160, 250), RGB(20, 100, 220), 255, 255, 0); // sofa
        uiDisc(mmX(3.2f), mmY(-2.5f), 1.3f * MM_SC, RGB(215, 245, 255), RGB(150, 220, 250), 255, 255, 0);               // glass table
        uiDisc(mmX(5.0f), mmY(-6.0f), 1.2f * MM_SC, RGB(120, 225, 90), RGB(40, 160, 40), 255, 255, 0);                 // plant
        uiBox((int)mmX(-1.8f), (int)mmY(1.6f), (int)mmX(1.8f), (int)MM_Y0 + MM_H - 1, 2, RGB(60, 160, 250), RGB(30, 120, 230), 255, 255, 0); // doormat
    }
    for (int pass = 0; pass < 3; pass++)
        for (int i = 0; i < MAX_PLACED; i++) {
            if (placed[i].type < 0) continue;
            const FItem *it = &furn[placed[i].type];
            int layer = it->hang ? 2 : it->cat == 4 ? 1 : 0;
            if (layer != pass) continue;
            float k = furnScale(it), cx = mmX(placed[i].x), cy = mmY(placed[i].z);
            float hx = it->hx * k * sc, hy = it->hz * k * sc;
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

// ---- Beach bar: sit on a stool, talk to the vendor, order drinks and food ----------------
enum { BAR_MAIN, BAR_DRINKS, BAR_FOODS };
#define BAR_ITEMS 4
#define BAR_CHAT_N 5
static const char *const barDrinks[BAR_ITEMS] = {"Blue Lagoon", "Mango Smoothie", "Buko Juice", "Pink Lemonade"};
static const char *const barFoods[BAR_ITEMS] = {"Fish Tacos", "Halo-Halo", "Grilled Corn", "Fruit Bowl"};
static const char *const barChat[BAR_CHAT_N] = {"Welcome to the beach bar! What can I get you?", "The pool looks so shiny today, doesn't it?",
                                                "Try the Mango Smoothie. It's my favourite!", "Pop lots of bubbles and come back any time!",
                                                "Sit back and relax. There's no rush here."};
static int barPage, barStool, barChatN, barTalkT;
static float barSitAmt; // 0 = standing .. 1 = sitting (eases, so you sink onto the stool)
static char barSay[64];

static void barSayNow(const char *s)
{
    snprintf(barSay, sizeof(barSay), "%s", s);
    barTalkT = 90;
    uiDyn = 1;
}

static void barSit(int k, float *px, float *pz, float *angle)
{
    float sx, sz;
    stoolPos(k, &sx, &sz);
    float cx = BEACH_X + HUT_X, cz = BEACH_Z + HUT_Z, dx = sx - cx, dz = sz - cz, d = sqrtf(dx * dx + dz * dz);
    *px = sx + dx / d * 0.12f; // (a little behind the middle of the seat, so your legs clear the counter)
    *pz = sz + dz / d * 0.12f;
    *angle = atan2f(-dx, -dz); // facing the counter
    barStool = k;
    barPage = BAR_MAIN;
    barChatN = 0;
    camPitchT = 0.2f;
    camDistT = 4.4f;
    uiMode = UI_BAR;
    uiBaseDirty = 1;
    barSayNow(barChat[0]);
}

static void barStand(float *px, float *pz, float *angle) // get up and step back out onto the sand
{
    float cx = BEACH_X + HUT_X, cz = BEACH_Z + HUT_Z, sx, sz;
    stoolPos(barStool, &sx, &sz);
    float dx = sx - cx, dz = sz - cz, d = sqrtf(dx * dx + dz * dz);
    static const float rr[5] = {3.9f, 4.3f, 4.8f, 3.7f, 5.5f};
    for (int i = 0; i < 5; i++) {
        float x = cx + dx / d * rr[i], z = cz + dz / d * rr[i];
        if (i == 4 || !blocked(x, z)) { *px = x; *pz = z; break; }
    }
    *angle = atan2f(dx, dz); // looking away from the bar
    barSitAmt = 0;
    barTalkT = 0;
    uiMode = UI_PLAY;
    uiBaseDirty = 1;
}

// Text broken at spaces into up to maxLines lines
static void uiTextWrapN(const UiFont *f, int x, int y, int dy, const char *s, int maxw, u32 col, int maxLines)
{
    char line[64] = "", trial[64], word[40];
    int ln = 0;
    const char *p = s;
    while (*p && ln < maxLines) {
        const char *e = p;
        while (*e && *e != ' ') e++;
        int wl = (int)(e - p);
        if (wl > 39) wl = 39;
        memcpy(word, p, wl);
        word[wl] = 0;
        snprintf(trial, sizeof(trial), line[0] ? "%s %s" : "%s%s", line, word);
        if (!line[0] || uiTextW(f, trial) <= maxw) {
            memcpy(line, trial, sizeof(line));
        } else {
            uiText(f, x, y + ln * dy, line, col, 255);
            ln++;
            line[0] = 0;
            continue; // try the same word again on the next line
        }
        p = e;
        while (*p == ' ') p++;
    }
    if (line[0] && ln < maxLines) uiText(f, x, y + ln * dy, line, col, 255);
}

static void uiBaseBar(void)
{
    memcpy(uiBuf, uiBg, sizeof(uiBuf));
    uiBtnN = 0;
    // X: stand up and leave the bar
    uiButton(B_BAR_X, 6, 6, 36, 36, 15, RGB(120, 205, 255), RGB(20, 100, 225));
    uiTextShC(&fontB, 21, 10, "X", WHITE);
    uiBtnAdd(B_BAR_TALK, 124, 8, 314, 80); // tap the speech bubble to hear something else
    if (barPage == BAR_MAIN) {
        uiButton(B_BAR_DRINKS, 124, 90, 314, 148, 14, RGB(120, 205, 255), RGB(20, 100, 225));
        uiTextShC(&fontB, 219, 108, "Drinks", WHITE);
        uiButton(B_BAR_FOODS, 124, 158, 314, 216, 14, RGB(175, 245, 95), RGB(35, 165, 50));
        uiTextShC(&fontB, 219, 176, "Foods", WHITE);
    } else {
        const char *const *list = barPage == BAR_DRINKS ? barDrinks : barFoods;
        u32 top = barPage == BAR_DRINKS ? RGB(120, 205, 255) : RGB(175, 245, 95), bot = barPage == BAR_DRINKS ? RGB(20, 100, 225) : RGB(35, 165, 50);
        for (int i = 0; i < BAR_ITEMS; i++) {
            int y0 = 88 + i * 33;
            uiButton(B_BAR_ITEM + i, 124, y0, 314, y0 + 29, 11, top, bot);
            uiTextShC(&fontS, 219, y0 + 7, list[i], WHITE);
        }
        uiButton(B_BAR_BACK, 6, 200, 112, 228, 11, RGB(255, 225, 100), RGB(235, 150, 10));
        uiTextShC(&fontS, 59, 207, "Back", WHITE);
    }
}

static void uiDynBar(void)
{
    // the vendor: plain yellow head and upper body (no face, no clothes), only a red flower on her head
    int by = (int)(sinf(uiFrameN * 0.07f) * 1.5f), cx = 66, cy = 104 + by;
    u32 skin = RGB(255, 205, 40), skinHi = uiLerp(skin, WHITE, 0.4f);
    uiBox(cx - 52, 150 + by, cx - 30, 208 + by, 10, skinHi, skin, 255, 255, 0); // arms
    uiBox(cx + 30, 150 + by, cx + 52, 208 + by, 10, skinHi, skin, 255, 255, 0);
    uiBox(cx - 36, 144 + by, cx + 36, 214, 18, skinHi, skin, 255, 255, 0); // body, cut off at the waist
    uiBox(cx - 36, 144 + by, cx + 36, 214, 18, uiMul(skin, 0.6f), uiMul(skin, 0.6f), 255, 255, 1.4f);
    uiDisc(cx, cy, 34, skinHi, skin, 255, 255, 0); // head
    uiDisc(cx, cy, 34, uiMul(skin, 0.6f), uiMul(skin, 0.6f), 255, 255, 1.5f);
    uiDisc(cx, cy + 14, 24, RGB(255, 245, 170), RGB(255, 245, 170), 0, 110, 0);        // light bouncing inside the bottom of the head
    uiBox(cx - 22, cy - 30, cx + 22, cy - 6, 12, WHITE, WHITE, 210, 20, 0);             // curved shine on top
    uiBox(cx - 28, 148 + by, cx + 28, 168 + by, 9, WHITE, WHITE, 170, 15, 0);           // shine on the shoulders
    uiBox(cx - 36, 144 + by, cx + 36, 214, 18, WHITE, WHITE, 200, 60, 1.2f);            // bright rim
    {   // the red flower on the left of her head
        float fx = cx - 24, fy = cy - 27;
        for (int i = 0; i < 5; i++) {
            float fa = i * 2.0f * CPI / 5 + 0.3f;
            uiDisc(fx + cosf(fa) * 8, fy + sinf(fa) * 8, 7, RGB(255, 120, 150), RGB(225, 25, 65), 255, 255, 0);
        }
        uiDisc(fx, fy, 4, RGB(255, 235, 90), RGB(240, 170, 0), 255, 255, 0);
        uiDisc(fx - 3, fy - 6, 3, WHITE, WHITE, 190, 190, 0); // little glint on the petals
    }
    // what she says
    uiTri(126, 36, 108, 48, 126, 58, RGB(215, 238, 255), 255); // tail (glass too)
    uiTri(126, 36, 108, 48, 126, 58, RGB(20, 100, 225), 120);
    uiGlass(124, 8, 314, 80, 14);
    uiTextWrapN(&fontS, 134, 14, 15, barSay, 170, NAVY, 3);
    uiText(&fontS, 134, 62, "tap for more", RGB(40, 110, 190), 255);
    uiTextC(&fontS, 219, 221, "Tap X when you are done", NAVY, 255);
}

static int uiActivate(int id)
{
    if (id == B_START) return ACT_START;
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
    else if (id == B_GFX_TOGGLE) return uiActivate(gfxHD ? B_GFX_STD : B_GFX_HD);
    else if (id >= B_HOT && id < B_HOT + 9) {
        hotSel = id - B_HOT;
        if (hotItem[hotSel] == IT_NPC) npcBookOpen();
        else {
            if (hotItem[hotSel]) uiToast(itemHint[hotItem[hotSel]]);
            uiBaseDirty = 1;
        }
    }
    else if (id >= B_NPC_BACK && id < B_HOT) npcAction(id);
    else if (id == B_BAR_X) return ACT_STAND;
    else if (id == B_BAR_TALK) { barChatN = (barChatN + 1) % BAR_CHAT_N; barSayNow(barChat[barChatN]); }
    else if (id == B_BAR_DRINKS) { barPage = BAR_DRINKS; barSayNow("What would you like to drink?"); uiBaseDirty = 1; }
    else if (id == B_BAR_FOODS) { barPage = BAR_FOODS; barSayNow("Hungry? Everything is fresh today!"); uiBaseDirty = 1; }
    else if (id == B_BAR_BACK) { barPage = BAR_MAIN; barSayNow("Anything else I can get you?"); uiBaseDirty = 1; }
    else if (id >= B_BAR_ITEM && id < B_BAR_ITEM + BAR_ITEMS) {
        char b[64];
        snprintf(b, sizeof(b), barPage == BAR_DRINKS ? "One %s, coming right up! Enjoy!" : "One %s, fresh for you! Enjoy!",
                 (barPage == BAR_DRINKS ? barDrinks : barFoods)[id - B_BAR_ITEM]);
        barSayNow(b);
    }
    else if (id == B_SHOP) shopOpen();
    else if (id == B_SHOP_BACK) shopLeave();
    else if (id >= B_SHOP_CARD && id < B_SHOP_CARD + SHOP_N) { shopSel = id - B_SHOP_CARD; shopPreview(); uiBaseDirty = 1; charDirty = 1; }
    else if (id == B_SHOP_BUY) shopBuyOrWear();
    else if (id == B_INV) uiToast("Inventory is coming soon");
    else if (id == B_MUSIC) {
        if (!musDsp) uiToast("No sound: needs sdmc:/3ds/dspfirm.cdc (run DSP1)");
        else {
            musicOn ^= 1;
            saveSettings();
            uiBaseDirty = 1;
            uiToast(musicOn ? "Music on - " MUS_TRACK : "Music off");
        }
    }
    else if (id == B_NAME) {
        if (uiAskText(profName, NAME_MAX_LEN, "Your name", 1)) { saveProfile(); uiToast("Name saved"); }
        uiBaseDirty = 1;
    }
    else if (id == B_BIO) {
        if (uiAskText(profBio, BIO_MAX_LEN, "Say something about yourself", 0)) { saveProfile(); uiToast("Bio saved"); }
        uiBaseDirty = 1;
    }
    else if (id == B_CH_OPEN) { uiMode = UI_CHAR; chTab = 0; chAngle = 0; chWalk = 0; uiBaseDirty = 1; charDirty = 1; }
    else if (id == B_CH_DONE) chEnd();
    else if (id >= B_CH_TAB && id < B_CH_TAB + 3) { chTab = id - B_CH_TAB; chWSlot = 0; uiBaseDirty = 1; }
    else if (id >= B_CH_PART && id < B_CH_PART + P_N) { chPart = id - B_CH_PART; uiBaseDirty = 1; }
    else if (id >= B_CH_MODE && id < B_CH_MODE + 3) { chMode = id - B_CH_MODE; uiBaseDirty = 1; }
    else if (id == B_CH_MIRROR) {
        mirrorOn ^= 1;
        if (mirrorOn) { chMirror(P_LARM); chMirror(P_LLEG); charDirty = 1; }
        uiBaseDirty = 1;
    }
    else if (id >= B_CH_MINUS && id < B_CH_MINUS + 4) chStep(id - B_CH_MINUS, -1);
    else if (id >= B_CH_PLUS && id < B_CH_PLUS + 4) chStep(id - B_CH_PLUS, 1);
    else if (id == B_CH_RESET) {
        if (chTab == 0) { chResetPart(chPart); if (chPartner(chPart) >= 0) chResetPart(chPartner(chPart)); charDirty = 1; uiDyn = 1; }
        else if (chTab == 1) { for (int p = 0; p < P_N; p++) pcol[p] = 0; eyeCol = 11; glossLvl = GLOSS_DEFAULT; charRecolor(); charDirty = 1; }
        else { for (int i = 0; i < W_N; i++) wearSt[i] = 0; charBuildWear(); }
        uiBaseDirty = 1;
    }
    else if (id >= B_CH_TGT && id < B_CH_TGT + 5) { chColTgt = id - B_CH_TGT; uiBaseDirty = 1; }
    else if (id >= B_CH_SW && id < B_CH_SW + NPAL) {
        if (chTab == 1) chSetColour(id - B_CH_SW);
        else { wearCol[chWSlot] = (unsigned char)(id - B_CH_SW); charRecolor(); charDirty = 1; }
        uiBaseDirty = 1;
    }
    else if (id == B_CH_PAGE) { chPalPage = (chPalPage + 1) % ((NPAL + PAL_PER_PAGE - 1) / PAL_PER_PAGE); uiBaseDirty = 1; }
    else if (id == B_CH_WALK) { chWalk ^= 1; uiBaseDirty = 1; }
    else if (id == B_CH_RANDOM) { chRandomize(); uiBaseDirty = 1; }
    else if (id == B_CH_SWING) { swingOn ^= 1; uiBaseDirty = 1; }
    else if (id == B_CH_GLOSSM || id == B_CH_GLOSSP) {
        glossLvl = (int)clampR((float)(glossLvl + (id == B_CH_GLOSSP ? 1 : -1)), 0, GLOSS_MAX);
        charDirty = 1; uiBaseDirty = 1;
    }
    else if (id >= B_CH_SLOT && id < B_CH_SLOT + W_N) { chWSlot = id - B_CH_SLOT; uiBaseDirty = 1; }
    else if (id == B_CH_PREV || id == B_CH_NEXT) {
        if (!wearAvail(chWSlot)) uiToast("Buy it in the Shop first");
        else {
            int n = wearCount[chWSlot], old = wearSt[chWSlot], v = old + (id == B_CH_NEXT ? 1 : n - 1);
            wearSt[chWSlot] = (unsigned char)(v % n);
            charBuildWear();
            if (chNpc >= 0 && !npcWearFits()) { // too much for an NPC: undo
                wearSt[chWSlot] = (unsigned char)old;
                charBuildWear();
                uiToast("Too many items for an NPC - take one off first");
            }
        }
        uiBaseDirty = 1;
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
    case UI_CHAR: uiBaseChar(); break;
    case UI_SHOP: uiBaseShop(); break;
    case UI_NPC: uiBaseNpc(); break;
    case UI_BAR: uiBaseBar(); break;
    case UI_TITLE: uiBaseTitle(); break;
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
    else if (uiMode == UI_CHAR) uiDynChar();
    else if (uiMode == UI_SHOP) uiDynShop();
    else if (uiMode == UI_NPC) uiDynNpc();
    else if (uiMode == UI_BAR) uiDynBar();
    else if (uiMode == UI_TITLE) uiDynTitle();
    if (uiPressed >= 0 && uiPressed != B_MAP)
        for (int i = uiBtnN - 1; i >= 0; i--)
            if (uiBtns[i].id == uiPressed) {
                {
                    float pr = uiOrbRad(uiBtns[i].x0, uiBtns[i].y0, uiBtns[i].x1, uiBtns[i].y1, 9);
                    uiBox(uiBtns[i].x0, uiBtns[i].y0, uiBtns[i].x1, uiBtns[i].y1, pr, RGB(0, 30, 90), RGB(0, 30, 90), 70, 90, 0);
                    uiBox(uiBtns[i].x0, uiBtns[i].y0, uiBtns[i].x1, uiBtns[i].y1, pr, WHITE, WHITE, 230, 230, 1.5f);
                }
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
        if (uiMode == UI_CHAR && uiPressed >= B_CH_MINUS && uiPressed < B_CH_PLUS + 4) { stepHold = 0; act = uiActivate(uiPressed); }
        uiDyn = 1;
    } else if (held & KEY_TOUCH) {
        if (uiPressed == B_MAP && uiMode == UI_EDIT && (tx != uiLastTx || ty != uiLastTy)) uiMapTouch(tx, ty, 0);
        if (uiMode == UI_CHAR && uiPressed >= B_CH_MINUS && uiPressed < B_CH_PLUS + 4 && uiHit(tx, ty) == uiPressed &&
            ++stepHold > 14 && stepHold % 3 == 0)
            uiActivate(uiPressed);
        uiLastTx = tx; uiLastTy = ty;
    }
    if (up & KEY_TOUCH) {
        int id = uiPressed;
        uiPressed = -1;
        uiDyn = 1;
        int stepper = id >= B_CH_MINUS && id < B_CH_PLUS + 4; // those already acted when pressed
        if (id >= 0 && id != B_MAP && !stepper && uiHit(uiLastTx, uiLastTy) == id) act = uiActivate(id);
    }
    if ((uiMode == UI_PLAY || uiMode == UI_TITLE) && (uiFrameN & 3) == 0) {
        for (int i = 0; i < 8; i++) {
            uiBub[i].y -= uiBub[i].sp;
            uiBub[i].x += sinf(uiFrameN * 0.02f + i) * 0.4f;
            if (uiBub[i].y < -12) { uiBub[i].y = 250; uiBub[i].x = 15 + (uiFrameN * 7 + i * 61) % 290; }
        }
        uiDyn = 1;
    }
    if (uiMode == UI_EDIT && (uiFrameN & 3) == 0 && selSlot >= 0) uiDyn = 1; // pulsing outline
    if (uiMode == UI_BAR) { if (barTalkT > 0) barTalkT--; if ((uiFrameN & 3) == 0) uiDyn = 1; } // the vendor breathes, blinks and talks
    if (toastT > 0 && --toastT == 0) uiDyn = 1;
    if (talkT > 0 && --talkT == 0) uiDyn = 1;
    if (memcmp(&uic, &uicPrev, sizeof(uic)) != 0) {
        if (uic.inside != uicPrev.inside) uiBaseDirty = 1; // the Enter / Go Outside labels
        uicPrev = uic;
        uiDyn = 1;
    }
    if (uiBaseDirty) { uiBuildBase(); uiBaseDirty = 0; uiDyn = 1; }
    if (uiDyn) { uiCompose(); uiPresent(); uiDyn = 0; }
    return act;
}

// What the A button would do here: 0 jump, 1 house door, 2 house doormat
static int nearMallDoor(float px, float pz) // on the plaza in front of the mall's door
{
    return fabsf(px - MALL_X) < 3.0f && pz > MALL_Z + MALL_HD - 0.3f && pz < MALL_Z + MALL_HD + MALL_PLINTH + 1.6f;
}
static void heroMallIn(float *px, float *pz, float *angle) { *px = 0; *pz = 1.4f; *angle = (float)M_PI; }
static void heroMallOut(float *px, float *pz, float *angle) { *px = MALL_X; *pz = MALL_Z + MALL_HD + MALL_PLINTH + 2.4f; *angle = 0; }
static int doorHint(int inside, float px, float pz)
{
    if (inside == 2) return (pz > 2.7f && fabsf(px) < 2.4f) ? 4 : 0;
    if (!inside) return nearDoor(px, pz) ? 1 : nearMallDoor(px, pz) ? 3 : 0;
    return (pz > EXIT_Z && fabsf(px) < 2.2f) ? 2 : 0;
}

// Put the character on the doormat inside, or on the path outside
static void heroInside(float *px, float *pz, float *angle) { *px = 0; *pz = 1.4f; *angle = (float)M_PI; }

// ---- Emotes: press X to play one (press again for the next); moving or jumping stops it ----
enum { EM_WAVE, EM_DANCE, EM_CHEER, EM_BOW, EM_SPIN, EM_N };
static void emoteUpdate(int trigger, int cancel)
{
    static const char *const names[EM_N] = {"Wave", "Dance", "Cheer", "Bow", "Spin"};
    static const float lens[EM_N] = {150, 240, 150, 100, 80};
    static int cur = -1, next = 0;
    static float t = 0;
    if (cancel == 2) cur = -1; // left the play screen: stop at once
    if (trigger) { cur = next; next = (next + 1) % EM_N; t = 0; uiToast(names[cur]); }
    else if (cancel && cur >= 0 && t < lens[cur] - 12) t = lens[cur] - 12; // ease out instead of snapping
    memset(emRot, 0, sizeof(emRot));
    emBob = 0; emYaw = 0;
    if (cur < 0) return;
    t += 1;
    float dur = lens[cur];
    if (t >= dur) { cur = -1; return; }
    float e = smooth01(fminf(t / 12.0f, (dur - t) / 12.0f)); // fade in and out
    float ph;
    switch (cur) {
    case EM_WAVE:
        emRot[P_RARM][2] = (2.4f + 0.35f * sinf(t * 0.45f)) * e; // right arm up, hand waving
        emRot[P_LARM][2] = -0.12f * e;
        emRot[P_HEAD][2] = 0.12f * e;
        emRot[P_BODY][2] = 0.04f * e;
        break;
    case EM_DANCE:
        ph = t * 0.28f;
        emBob = fabsf(sinf(ph)) * 0.14f * e;
        emRot[P_BODY][2] = 0.12f * sinf(ph) * e;
        emRot[P_BODY][1] = 0.25f * sinf(ph * 0.5f) * e;
        emRot[P_RARM][2] = (1.9f + 0.6f * sinf(ph)) * e;
        emRot[P_LARM][2] = -(1.9f - 0.6f * sinf(ph)) * e;
        emRot[P_LLEG][0] = 0.35f * sinf(ph) * e;
        emRot[P_RLEG][0] = -0.35f * sinf(ph) * e;
        emRot[P_HEAD][2] = -0.15f * sinf(ph) * e;
        break;
    case EM_CHEER:
        ph = t * 0.3f;
        {
            float hop = fabsf(sinf(ph));
            emBob = hop * 0.3f * e;
            emRot[P_RARM][2] = (2.7f + 0.15f * sinf(ph * 2)) * e;
            emRot[P_LARM][2] = -(2.7f + 0.15f * sinf(ph * 2 + 1)) * e;
            emRot[P_LLEG][0] = 0.5f * hop * e;
            emRot[P_RLEG][0] = -0.3f * hop * e;
            emRot[P_HEAD][0] = -0.15f * e;
        }
        break;
    case EM_BOW: {
        float b = smooth01(sinf(CPI * t / dur) * 1.6f); // down, hold, up
        emRot[P_BODY][0] = 0.85f * b;
        emRot[P_HEAD][0] = 0.25f * b;
        emRot[P_LARM][0] = -0.7f * b; // keep the arms hanging instead of swinging back
        emRot[P_RARM][0] = -0.7f * b;
        break;
    }
    case EM_SPIN: {
        float p = t / dur;
        emYaw = smooth01(p) * 2.0f * CPI;
        emBob = sinf(CPI * p) * 0.35f;
        emRot[P_RARM][2] = 1.45f * e;
        emRot[P_LARM][2] = -1.45f * e;
        emRot[P_LLEG][0] = 0.3f * e;
        emRot[P_RLEG][0] = -0.2f * e;
        break;
    }
    }
}

// ---- Swimming in the pool at Bubble Beach ----
// Walk (or jump) into the water to swim. Standing still you tread water, moving you swim lying forward.
// B swims fast, A leaps out of the water, X splashes.
#define SWIM_PIVOT 1.40f   // the character tips forward around this height (its chest)
#define SWIM_TREAD 1.28f   // how deep you sit while treading water...
#define SWIM_PRONE 1.50f   // ...and while swimming forward
#define SWIM_LEAN 1.15f    // how far forward you lie while swimming (radians)
#define DROP_N 48
typedef struct { float x, y, z, vx, vy, vz, size; int life; } Drop;
static Drop drops[DROP_N];
static int dropNext, dropStart;
static float swimAmt, swimMove, swimSink, swimPitch; // in the water 0..1, swimming forward 0..1, depth, forward lean
static int swimming;                                 // 1 while you are in the water (not leaping above it)

static void buildDrop(void) // a tiny eight-sided drop
{
    static const float p[6][3] = {{1, 0, 0}, {0, 0, 1}, {-1, 0, 0}, {0, 0, -1}, {0, 1.35f, 0}, {0, -1, 0}};
    dropStart = count;
    for (int i = 0; i < 4; i++) {
        const float *a = p[i], *b = p[(i + 1) % 4], *u = p[4], *d = p[5];
        float k = (i & 1) ? 0.0f : 0.08f;
        add(a[0], a[1], a[2], 0.72f + k, 0.93f, 1.0f); add(b[0], b[1], b[2], 0.72f + k, 0.93f, 1.0f); add(u[0], u[1], u[2], 1, 1, 1);
        add(b[0], b[1], b[2], 0.45f + k, 0.80f, 1.0f); add(a[0], a[1], a[2], 0.45f + k, 0.80f, 1.0f); add(d[0], d[1], d[2], 0.25f, 0.62f, 0.95f);
    }
}

static void splash(float x, float z, int n, float power)
{
    for (int k = 0; k < n; k++) {
        Drop *d = &drops[dropNext];
        dropNext = (dropNext + 1) % DROP_N;
        float a = rnd() * 6.2832f, out = (0.015f + rnd() * 0.045f) * power;
        d->x = x + cosf(a) * 0.45f; d->z = z + sinf(a) * 0.45f; d->y = WATER_Y + 0.05f;
        d->vx = cosf(a) * out; d->vz = sinf(a) * out;
        d->vy = (0.06f + rnd() * 0.09f) * power;
        d->size = 0.045f + rnd() * 0.065f;
        d->life = 60;
    }
}

static void dropUpdate(void)
{
    for (int i = 0; i < DROP_N; i++) {
        Drop *d = &drops[i];
        if (d->life <= 0) continue;
        d->x += d->vx; d->y += d->vy; d->z += d->vz;
        d->vy -= 0.008f;
        d->life--;
        if (d->y < WATER_Y - 0.1f) d->life = 0;
    }
}

// Every frame: works out how deep you are, poses your body and makes the splashes and ripples.
// (call it after emoteUpdate, which clears the extra pose first)
static void swimUpdate(int inside, float px, float pz, float angle, float jump, int moving, int fast, int splashNow, float t)
{
    static float ph = 0, plunge = 0, plungeV = 0;
    static int wasIn = 0, wasAir = 0, ripT = 0, splashT = 0;
    int over = !inside && sdPool(px - BEACH_X, pz - BEACH_Z) < -0.1f;
    int in = over && jump <= 0.0f;
    if (inside) { // went through a door or menu: dry at once
        swimAmt = swimMove = swimSink = swimPitch = plunge = plungeV = 0;
        swimming = wasIn = wasAir = splashT = 0;
        memset(drops, 0, sizeof(drops));
        return;
    }
    if (in && !wasIn) { // splashing in: a big one if you jumped
        splash(px, pz, wasAir ? 30 : 14, wasAir ? 1.35f : 0.85f);
        addRipple(px, pz, wasAir ? 1.0f : 0.7f);
        plungeV = wasAir ? 0.11f : 0.035f;
    }
    if (!in && wasIn && jump > 0) { splash(px, pz, 16, 1.0f); addRipple(px, pz, 0.8f); } // leaping out
    wasIn = in;
    wasAir = jump > 0.25f;
    swimming = in;

    swimAmt += ((in ? 1.0f : 0.0f) - swimAmt) * (jump > 0 ? 0.30f : 0.18f);
    swimMove += ((in && moving ? 1.0f : 0.0f) - swimMove) * 0.12f;
    if (!in && swimAmt < 0.01f) swimAmt = 0;
    if (swimMove < 0.01f && !moving) swimMove = 0;
    plunge += plungeV; // dip under after jumping in, then float back up
    plungeV = (plungeV - plunge * 0.025f) * 0.88f;

    ph += in && moving ? (fast ? 0.27f : 0.18f) : 0.09f;
    if (ph > 628.318f) ph -= 628.318f;
    float s = swimAmt, m = swimMove, idle = 1.0f - m;
    float bobW = 0.055f * sinf(t * 2.2f) * idle + 0.025f * sinf(ph * 2.0f) * m;
    swimSink = s * (mix(SWIM_TREAD, SWIM_PRONE, m) + plunge - bobW);
    swimPitch = s * m * SWIM_LEAN;

    if (splashNow && in) { splashT = 36; }
    if (splashT > 0) {
        splashT--;
        if (splashT % 7 == 0) {
            splash(px + sinf(angle) * 0.8f, pz + cosf(angle) * 0.8f, 9, 1.1f);
            addRipple(px + sinf(angle) * 0.8f, pz + cosf(angle) * 0.8f, 0.6f);
        }
    }
    if (s <= 0) return;

    // Treading water: arms out, sculling slowly, legs pedalling
    float sc = sinf(ph);
    float tArm = 1.20f + 0.22f * sc;
    // Swimming: arms take big strokes one after the other, legs kick fast
    float lStroke = -1.60f - 1.45f * sinf(ph), rStroke = -1.60f + 1.45f * sinf(ph);
    float lLift = 0.20f + 0.60f * fmaxf(-cosf(ph), 0.0f), rLift = 0.20f + 0.60f * fmaxf(cosf(ph), 0.0f);
    emRot[P_LARM][2] -= s * (idle * tArm + m * lLift);
    emRot[P_RARM][2] += s * (idle * tArm + m * rLift);
    emRot[P_LARM][0] += s * (idle * (-0.35f + 0.30f * cosf(ph)) + m * lStroke);
    emRot[P_RARM][0] += s * (idle * (-0.35f + 0.30f * cosf(ph)) + m * rStroke);
    float kick = idle * 0.40f * sc + m * 0.50f * sinf(ph * 2.4f);
    emRot[P_LLEG][0] += s * kick;
    emRot[P_RLEG][0] -= s * kick;
    emRot[P_HEAD][0] -= s * m * 0.80f; // keep your face up, out of the water
    emRot[P_BODY][2] += s * m * 0.10f * sinf(ph); // roll with each stroke
    if (splashT > 0) { // slapping the water with both hands
        float k = s * smooth01(splashT / 8.0f), w = sinf(splashT * 0.9f);
        emRot[P_LARM][0] += (-1.3f + 0.6f * w - emRot[P_LARM][0]) * k;
        emRot[P_RARM][0] += (-1.3f - 0.6f * w - emRot[P_RARM][0]) * k;
        emRot[P_LARM][2] += (-0.6f - emRot[P_LARM][2]) * k;
        emRot[P_RARM][2] += (0.6f - emRot[P_RARM][2]) * k;
    }

    if (in) { // ripples around you, a foamy wake behind your kicking feet
        if (++ripT >= (moving ? 8 : 30)) {
            ripT = 0;
            float back = moving ? 0.7f : 0.0f;
            addRipple(px - sinf(angle) * back, pz - cosf(angle) * back, moving ? 0.55f : 0.35f);
        }
        if (moving && (rand() % (fast ? 3 : 6)) == 0) splash(px - sinf(angle) * 1.0f, pz - cosf(angle) * 1.0f, 2, 0.55f);
    }
}

// Where your character is drawn: sunk into the water and tipped forward while swimming
static void heroMatrix(C3D_Mtx *m, const C3D_Mtx *view, float x, float y, float z, float ang, float sink, float pitch)
{
    Mtx_Copy(m, view);
    Mtx_Translate(m, x, y - sink, z, true);
    Mtx_RotateY(m, ang, true);
    if (pitch != 0) {
        Mtx_Translate(m, 0.0f, SWIM_PIVOT, 0.0f, true);
        Mtx_RotateX(m, pitch, true);
        Mtx_Translate(m, 0.0f, -SWIM_PIVOT, 0.0f, true);
    }
}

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
    loadProfile();
    if (gfxHD && !targetHD) gfxHD = 0;

    DVLB_s *dvlb = DVLB_ParseFile((u32 *)shader_shbin, shader_shbin_size);
    shaderProgram_s program;
    shaderProgramInit(&program);
    shaderProgramSetVsh(&program, &dvlb->DVLE[0]);
    C3D_BindProgram(&program);
    int uProj = shaderInstanceGetUniformLocation(program.vertexShader, "projection");
    int uView = shaderInstanceGetUniformLocation(program.vertexShader, "modelView");
    gUView = uView;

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
    palInit();
    charDefaults();
    loadWallet(); // (before the character, which needs to know what you own)
    loadChar();
    buildScene();
    buildBubble();
    buildDrop();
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
    int inside = 0, quit = 0;
    for (int i = 0; i < BUBBLES; i++) spawn(i, px, pz);

    // Your saved room (or the starter room), then the touch screen
    if (!loadRoom()) defaultRoom();
    rebuildInterior();
    for (int i = 0; i < MAX_PLACED; i++) slotDirty[i] = 1;
    stampDirty();
    npcLoadAll(); // the NPCs you placed last time
    uiInit();
    musicInit(); // background music: made while you play, starts by itself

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
        int jumpNow = 0, emoTrig = 0, blowNow = 0, splashNow = 0, npcNear = -1, stoolNear = -1;
        npcPX = px; npcPZ = pz; npcPAng = angle; npcPArea = inside;
        float wx = mx, wz = mz; // walking direction in the world (the pad is relative to where the camera looks)
        if (uiMode == UI_EDIT) {
            // decorating: the pad moves the piece you hold instead of the character
            if (editInput(pressed, held, mx, mz)) { editEnd(); inside = 1; heroInside(&px, &pz, &angle); }
        } else if (uiMode == UI_CHAR) {
            // customizing the character: the pad turns the preview around
            chAngle += mx * 0.08f;
            if (held & KEY_L) chAngle -= 0.05f;
            if (held & KEY_R) chAngle += 0.05f;
            if (pressed & (KEY_B | KEY_START)) chEnd();
        } else if (uiMode == UI_SHOP) {
            // shopping: the pad turns the preview, B leaves
            chAngle += mx * 0.08f;
            if (held & KEY_L) chAngle -= 0.05f;
            if (held & KEY_R) chAngle += 0.05f;
            if (pressed & (KEY_B | KEY_START)) shopLeave();
        } else if (uiMode == UI_NPC) {
            // NPC Book: the pad turns the NPC on the stage, B leaves
            chAngle += mx * 0.08f;
            if (held & KEY_L) chAngle -= 0.05f;
            if (held & KEY_R) chAngle += 0.05f;
            if (pressed & (KEY_B | KEY_START)) npcBookLeave();
        } else if (uiMode == UI_BAR) {
            // sitting at the beach bar: L / R turn the camera, B (or the X on the touch screen) gets you up
            if (held & KEY_L) camYawT += 0.04f;
            if (held & KEY_R) camYawT -= 0.04f;
            camYaw += (camYawT - camYaw) * 0.3f;
            camPitch += (camPitchT - camPitch) * 0.2f;
            camDist += (camDistT - camDist) * 0.2f;
            if (pressed & (KEY_B | KEY_START)) barStand(&px, &pz, &angle);
        } else if (uiMode == UI_TITLE) {
            // title screen: the camera slowly circles the character
            static float titleT = 0;
            titleT += 0.012f;
            camYaw = camYawT = titleT;
            camPitch = camPitchT = 0.16f + 0.05f * sinf(titleT * 1.7f);
            camDist = camDistT = 4.6f;
            if (pressed & KEY_START) break;
            if (pressed & KEY_A) titleBegin();
        } else if (uiMode == UI_PLAY) {
            if (pressed & KEY_START) break;
            if (hotItem[hotSel] == IT_BLOWER) { if (held & KEY_X) blowNow = 1; } // X: blow bubbles while holding the blower
            else if (hotItem[hotSel] == IT_NPC) { if (pressed & KEY_X) npcBookOpen(); } // X: open the NPC Book
            else if ((pressed & KEY_X) && swimming) splashNow = 1; // X in the water: splash
            else if ((pressed & KEY_X) && jump <= 0 && mx == 0 && mz == 0) emoTrig = 1; // X: play an emote
            // Free camera: L/R (or the C-stick) orbit, C-stick up/down tilts, ZL/ZR zoom, Y changes view, SELECT resets
            {
                static int camPre = 0;
                static const float preD[4] = {5.0f, 3.2f, 9.0f, 8.0f}, preP[4] = {0.0f, 0.15f, 0.35f, 0.9f};
                static const char *const preN[4] = {"Camera: normal", "Camera: close", "Camera: far", "Camera: high"};
                circlePosition cs;
                hidCstickRead(&cs);
                if (held & KEY_L) camYawT += 0.04f;
                if (held & KEY_R) camYawT -= 0.04f;
                if (abs(cs.dx) > 20) camYawT -= cs.dx / 156.0f * 0.05f;
                if (abs(cs.dy) > 20) camPitchT -= cs.dy / 156.0f * 0.03f;
                if (held & KEY_ZL) camDistT -= 0.12f;
                if (held & KEY_ZR) camDistT += 0.12f;
                if (pressed & KEY_Y) { camPre = (camPre + 1) % 4; camDistT = preD[camPre]; camPitchT = preP[camPre]; uiToast(preN[camPre]); }
                if (pressed & KEY_SELECT) { camPre = 0; camYawT = 0; camDistT = 5.0f; camPitchT = 0; uiToast("Camera reset"); }
                if (inside) { // inside the house the camera can only move a little, so it stays in the room
                    while (camYawT > CPI) { camYawT -= 2 * CPI; camYaw -= 2 * CPI; }
                    while (camYawT < -CPI) { camYawT += 2 * CPI; camYaw += 2 * CPI; }
                    camYawT = clampR(camYawT, -0.5f, 0.5f);
                    camDistT = clampR(camDistT, 3.0f, 5.0f);
                    camPitchT = clampR(camPitchT, 0.0f, 0.6f);
                } else {
                    camDistT = clampR(camDistT, 2.5f, 12.0f);
                    camPitchT = clampR(camPitchT, 0.0f, 1.2f);
                }
                camYaw += (camYawT - camYaw) * 0.3f;
                camPitch += (camPitchT - camPitch) * 0.2f;
                camDist += (camDistT - camDist) * 0.2f;
                float cyw = cosf(camYaw), syw = sinf(camYaw);
                wx = mx * cyw - mz * syw;
                wz = mx * syw + mz * cyw;
            }
            // Walk with the Circle Pad or D-pad, hold B to run (or turn on Auto-Run)
            float ox = px, oz = pz;
            if (mx != 0 || mz != 0) {
                int running = ((held & KEY_B) != 0) != (autoRun != 0);
                float run = running ? 0.13f : 0.07f;
                if (swimming) run = running ? 0.095f : 0.055f; // water slows you down a little
                px += wx * run;
                pz += wz * run;
                if (inside == 2) {
                    px = px < -MI_PX ? -MI_PX : px > MI_PX ? MI_PX : px;
                    pz = pz < MI_ZMIN ? MI_ZMIN : pz > MI_ZMAX ? MI_ZMAX : pz;
                } else if (inside) {
                    px = px < -ROOM_PX ? -ROOM_PX : px > ROOM_PX ? ROOM_PX : px;
                    pz = pz < ROOM_ZMIN ? ROOM_ZMIN : pz > ROOM_ZMAX ? ROOM_ZMAX : pz;
                } else {
                    clampWorld(&px, &pz); // (the world plus the strip out to the beach)
                }
                if (walkBlocked(inside, px, pz, ox, oz)) { // slide along things (and NPCs) instead of walking through them
                    if (!walkBlocked(inside, px, oz, ox, oz)) pz = oz;
                    else if (!walkBlocked(inside, ox, pz, ox, oz)) px = ox;
                    else { px = ox; pz = oz; }
                }
                angle = atan2f(wx, wz);
                step += running ? 0.35f : 0.25f;
                bob = fabsf(sinf(step)) * 0.12f;
            }

            npcNear = npcFindNear(inside, px, pz);
            stoolNear = (!inside && !swimming) ? stoolFind(px, pz) : -1;
            // Press A at the front door to go in, on the doormat to go out, next to an NPC to talk, anywhere else to jump
            int here = doorHint(inside, px, pz);
            if (pressed & KEY_A) {
                if (here == 1) {
                    inside = 1; heroInside(&px, &pz, &angle); jump = 0; speed = 0;
                } else if (here == 2) {
                    inside = 0; px = HX + 0.65f * HS; pz = HZ + 3.0f * HS + 0.5f; angle = 0; jump = 0; speed = 0;
                } else if (here == 3) {
                    inside = 2; heroMallIn(&px, &pz, &angle); jump = 0; speed = 0; // into the mall
                } else if (here == 4) {
                    inside = 0; heroMallOut(&px, &pz, &angle); jump = 0; speed = 0; // back out onto the plaza
                } else if (talkT > 0) {
                    talkT = 0; uiDyn = 1; // close the speech bubble
                } else if (npcNear >= 0) {
                    npcTalk(npcNear);
                } else if (stoolNear >= 0) {
                    barSit(stoolNear, &px, &pz, &angle); jump = 0; speed = 0; // sit on the bar stool
                } else {
                    jumpNow = 1;
                }
            }
        }

        // What the touch screen should say, and what it asks for
        uic.score = coins;
        {
            static int walletT = 0; // save the bubbles every few seconds after they change
            if (walletDirty && ++walletT > 300) { saveWallet(); walletT = 0; }
        }
        uic.inside = inside;
        {
            int dh = uiMode == UI_PLAY ? doorHint(inside, px, pz) : 0;
            uic.hint = dh ? dh : (uiMode == UI_PLAY && npcNear >= 0) ? 6 : (uiMode == UI_PLAY && stoolNear >= 0) ? 8 : (uiMode == UI_PLAY && swimming) ? 7 : 0;
            uic.npc = uic.hint == 6 ? npcNear + 1 : 0;
        }
        musicUpdate();
        int act = uiFrame(pressed, held, released, touch.px, touch.py);
        if (act == ACT_QUIT) quit = 1;
        else if (act == ACT_START) titleBegin();
        else if (act == ACT_ENTER) { inside = 1; heroInside(&px, &pz, &angle); jump = 0; speed = 0; }
        else if (act == ACT_EXIT) {
            if (inside == 2) { inside = 0; heroMallOut(&px, &pz, &angle); }
            else { inside = 0; px = HX + 0.65f * HS; pz = HZ + 3.0f * HS + 0.5f; angle = 0; }
            jump = 0; speed = 0;
        }
        else if (act == ACT_CUSTOMIZE) {
            inside = 1; heroInside(&px, &pz, &angle); jump = 0; speed = 0;
            editBegin();
        } else if (act == ACT_EDIT_DONE) { inside = 1; heroInside(&px, &pz, &angle); }
        else if (act == ACT_STAND) barStand(&px, &pz, &angle);

        float gh = inside ? 0.0f : height(px, pz);
        float ground_y = gh;

        // Press A to jump
        if (jumpNow && jump <= 0) speed = 0.2f;
        jump += speed;
        speed -= 0.01f;
        if (jump <= 0) { jump = 0; speed = 0; }
        if (jump > 0) bob = 0;
        if (!inside) bendGrass(px, pz, jump);
        if (!inside) beachWater(t, px, pz); // the pool water moves

        // Pop the bubbles you touch; bubbles follow you around the world
        t += 0.05f;
        for (int i = 0; i < BUBBLES && !inside && uiMode != UI_TITLE && uiMode != UI_CHAR && uiMode != UI_SHOP && uiMode != UI_NPC && uiMode != UI_BAR; i++) {
            float dx = bx[i] - px, dz = bz[i] - pz;
            if (dx * dx + dz * dz > 400) { spawn(i, px, pz); continue; }
            float rise = height(bx[i], bz[i]) + bh[i] - ground_y - jump;
            if (dx * dx + dz * dz < 0.9f && rise > -0.3f && rise < 3.2f) {
                if (coins < COINS_MAX) coins++;
                walletDirty = 1;
                spawn(i, px, pz);
            }
        }

        // Bubble blower: a burst every few frames while X is held
        {
            static int blowCool = 0;
            if (blowCool > 0) blowCool--;
            if (blowNow && blowCool <= 0) { blowBubbles(px, ground_y + jump + bob + 2.0f - swimSink, pz, angle); blowCool = 16; }
            blowUpdate(t);
        }

        {   // NPCs live while you play (not while decorating or customizing); a speech bubble ends when you walk away
            int npcArea = inside;
            int npcLive = uiMode == UI_PLAY || uiMode == UI_HELP || uiMode == UI_QUIT || uiMode == UI_BAR;
            if (npcLive) npcUpdate(npcArea, px, pz);
            if (talkT > 0) {
                float tdx = talkNpc >= 0 && talkNpc < npcN ? npcRt[talkNpc].x - px : 99, tdz = talkNpc >= 0 && talkNpc < npcN ? npcRt[talkNpc].z - pz : 99;
                if (!npcLive || talkNpc < 0 || talkNpc >= npcN || npcRec[talkNpc].area != npcArea || tdx * tdx + tdz * tdz > 3.6f * 3.6f) { talkT = 0; uiDyn = 1; }
            }
        }
        // Redraw any furniture that moved, and the glow around the piece you hold
        stampDirty();
        if (uiMode == UI_EDIT) stampRing(t);

        emoteUpdate(emoTrig, uiMode != UI_PLAY || swimming ? 2 : (mx != 0 || mz != 0 || jumpNow || jump > 0));
        // Sitting at the beach bar: lowered onto the stool, legs forward, hands resting on the counter
        barSitAmt += ((uiMode == UI_BAR ? 1.0f : 0.0f) - barSitAmt) * 0.25f;
        if (barSitAmt < 0.01f) barSitAmt = 0;
        if (barSitAmt > 0) {
            emRot[P_LLEG][0] = emRot[P_RLEG][0] = -1.2f * barSitAmt;
            emRot[P_LARM][0] = emRot[P_RARM][0] = -0.5f * barSitAmt;
        }
        float sitLift = barSitAmt * (stoolSeatY() - ground_y - 0.45f);

        // The camera follows the character - or looks down at the whole room while decorating
        int editing = uiMode == UI_EDIT, charMode = uiMode == UI_CHAR || uiMode == UI_SHOP || uiMode == UI_NPC;
        float dpx = charMode ? 0 : px, dpz = charMode ? 0 : pz, dgy = charMode ? 0 : ground_y;
        {
            int moving = uiMode == UI_PLAY && (mx != 0 || mz != 0);
            int fast = ((held & KEY_B) != 0) != (autoRun != 0);
            if (!charMode && !editing) swimUpdate(inside, px, pz, angle, jump, moving, fast, splashNow, t);
            dropUpdate();
        }
        bob *= 1.0f - swimAmt; // no footstep bounce in the water
        float dang = charMode ? chAngle : angle + emYaw, dbob = charMode ? 0 : bob + emBob, djump = charMode ? 0 : jump + sitLift;
        float dsink = charMode ? 0 : swimSink, dpitch = charMode ? 0 : swimPitch;
        static float swingAmt = 0; // eases in when you start walking, out when you stop
        swingAmt += (((mx != 0 || mz != 0) && uiMode == UI_PLAY && jump <= 0 ? 1.0f : 0.0f) - swingAmt) * 0.25f;
        static float prevStep = 0;
        if (charMode && chWalk) prevStep += 0.25f;
        charSwing = !swingOn ? 0 : charMode ? (chWalk ? sinf(prevStep) : 0) : editing ? 0 : sinf(step) * swingAmt * (1.0f - swimAmt);
        // Jump animation: arms fly up when you leave the ground, spread out as you fall, legs tuck in
        static float jArm = 0, jLeg = 0;
        {
            float tArm = 0, tLeg = 0;
            if (jump > 0 && uiMode == UI_PLAY) {
                tArm = speed > 0 ? 2.5f : 1.6f; // arms swing up over the head, then drift out to the sides
                tLeg = speed > 0 ? 0.30f : 0.45f; // legs open up a little
                if (speed <= 0) tArm += sinf(t * 12.0f) * 0.12f; // little flutter while falling
            }
            jArm += (tArm - jArm) * 0.5f;
            jLeg += (tLeg - jLeg) * 0.5f;
            if (fabsf(jArm) < 0.01f && tArm == 0) jArm = 0;
            if (fabsf(jLeg) < 0.01f && tLeg == 0) jLeg = 0;
            charJumpArm = jArm; charJumpLeg = jLeg;
        }
        if (charMode) {
            Mtx_Identity(&view);
            Mtx_RotateX(&view, C3D_AngleFromDegrees(8.0f), true);
            Mtx_Translate(&view, 0.0f, -1.6f, -6.0f, true);
        } else if (editing) {
            Mtx_Identity(&view);
            Mtx_RotateX(&view, C3D_AngleFromDegrees(20.0f), true);
            Mtx_Translate(&view, 0.0f, -5.5f, -9.2f, true);
        } else {
            Mtx_Identity(&view); // free camera: orbits around the character
            Mtx_Translate(&view, 0.0f, 0.0f, -camDist, true);
            Mtx_RotateX(&view, camPitch, true);
            Mtx_RotateY(&view, camYaw, true);
            Mtx_Translate(&view, -px, -2.4f - ground_y + swimAmt * 0.8f, -pz, true); // (looks a bit lower while you swim)
        }

        if (gfxHD && !targetHD) { gfxHD = 0; uiBaseDirty = 1; uiToast("HD needs more video memory"); }
        if (gfxHD != gfxApplied) {
            target = gfxHD ? targetHD : targetSD;
            C3D_RenderTargetSetOutput(target, GFX_TOP, GFX_LEFT, gfxHD ? TRANSFER_FLAGS_HD : TRANSFER_FLAGS);
            gfxApplied = gfxHD;
        }

        C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
        C3D_RenderTargetClear(target, C3D_CLEAR_ALL, 0x006BEDFF, 0);
        C3D_FrameDrawOn(target);
        if (dang != shaded || charDirty) { shadeHero(dang); shaded = dang; charDirty = 0; }
        C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uProj, &proj);
        C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &view);
        C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_ALL);
        C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA,
                       GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);
        C3D_Mtx m;
        Mtx_Copy(&m, &view);
        float vyaw = (charMode || editing) ? 0.0f : camYaw;
        Mtx_Translate(&m, dpx, dgy, dpz, true);
        Mtx_RotateY(&m, -vyaw, true); // the sky turns with the camera so it is always behind you
        Mtx_Translate(&m, 0.0f, 0.0f, -2.0f, true);
        C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &m);
        C3D_DrawArrays(GPU_TRIANGLES, 0, SKYBANDS * 6);

        C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &view);
        if (charMode) {
            C3D_DrawArrays(GPU_TRIANGLES, stageStart, stageCount);
        } else if (inside == 2) {
            C3D_DrawArrays(GPU_TRIANGLES, mallIntStart, mallIntCount); // the hall inside the mall
        } else if (inside) {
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
                if (ex * ex + ez * ez < 24 * 24 && ex * sinf(vyaw) - ez * cosf(vyaw) > -(camDist + 4.0f))
                    C3D_DrawArrays(GPU_TRIANGLES, cellStart[c], BPC * 3);
            }
            // The house (outside)
            C3D_DrawArrays(GPU_TRIANGLES, propsStart, mallStart - propsStart);
            // The mall (not drawn when it is well behind the camera)
            if ((MALL_X - px) * sinf(vyaw) - (MALL_Z - pz) * cosf(vyaw) > -(camDist + 4.0f + MALL_HW + MALL_HD + 4.0f))
                C3D_DrawArrays(GPU_TRIANGLES, mallStart, mallCount);
            // Yellow fish swimming through the air above the beach
            for (int i = 0; i < FISH_N; i++) {
                float fx, fy, fz, fyaw, fs;
                fishAt(i, t, &fx, &fy, &fz, &fyaw, &fs);
                Mtx_Copy(&m, &view);
                Mtx_Translate(&m, fx, fy, fz, true);
                Mtx_RotateY(&m, fyaw, true);
                Mtx_Scale(&m, fs, fs, fs);
                C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &m);
                C3D_DrawArrays(GPU_TRIANGLES, fishStart, fishCount);
            }
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &view);
        }

        if (!editing && uiMode != UI_NPC) {
            heroMatrix(&m, &view, dpx, dgy + dbob + djump, dpz, dang, dsink, dpitch);
            drawChar(&m);
        }
        for (int i = 0; i < DROP_N && !inside && !charMode; i++) { // splashes
            const Drop *d = &drops[i];
            if (d->life <= 0) continue;
            Mtx_Copy(&m, &view);
            Mtx_Translate(&m, d->x, d->y, d->z, true);
            Mtx_Scale(&m, d->size, d->size, d->size);
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &m);
            C3D_DrawArrays(GPU_TRIANGLES, dropStart, DROPV);
        }
        if (uiMode == UI_NPC) npcDrawStage(&view, chAngle); // the NPC you are looking at in the NPC Book
        else if (!editing && !charMode && uiMode != UI_TITLE) npcDrawAll(&view, inside, px, pz, vyaw);

        // Bubbles are see-through, so they are drawn last
        C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_COLOR);
        C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ONE_MINUS_SRC_COLOR,
                       GPU_ONE, GPU_ZERO);
        if (!inside && !charMode) { // the rainbow behind the beach glows through
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &view);
            C3D_DrawArrays(GPU_TRIANGLES, rainbowStart, rainbowCount);
        }
        for (int i = 0; i < BUBBLES && !inside && !charMode; i++) {
            Mtx_Copy(&m, &view);
            float bby = height(bx[i], bz[i]) + bh[i] + sinf(t + i) * 0.15f;
            Mtx_Translate(&m, bx[i], bby, bz[i], true);
            {   // each bubble is half a sphere: turn its open side away from the camera so it always looks whole
                float cpx = px - camDist * cosf(camPitch) * sinf(camYaw);
                float cpy = 2.4f + ground_y + camDist * sinf(camPitch);
                float cpz = pz + camDist * cosf(camPitch) * cosf(camYaw);
                float vx = cpx - bx[i], vy = cpy - bby, vz = cpz - bz[i];
                float vl = sqrtf(vx * vx + vy * vy + vz * vz);
                if (vl > 0.001f) {
                    Mtx_RotateY(&m, atan2f(vx, vz), true);
                    Mtx_RotateX(&m, -asinf(clampR(vy / vl, -1.0f, 1.0f)), true);
                }
            }
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &m);
            C3D_DrawArrays(GPU_TRIANGLES, bubbleStart, bubbleCount);
        }
        for (int i = 0; i < MAX_BLOWN && !charMode && !editing; i++) { // the bubbles you blew
            const BlownB *b = &blown[i];
            if (b->life <= 0) continue;
            Mtx_Copy(&m, &view);
            Mtx_Translate(&m, b->x, b->y, b->z, true);
            float cpx = px - camDist * cosf(camPitch) * sinf(camYaw);
            float cpy = 2.4f + ground_y + camDist * sinf(camPitch);
            float cpz = pz + camDist * cosf(camPitch) * cosf(camYaw);
            float vx = cpx - b->x, vy = cpy - b->y, vz = cpz - b->z;
            float vl = sqrtf(vx * vx + vy * vy + vz * vz);
            if (vl > 0.001f) {
                Mtx_RotateY(&m, atan2f(vx, vz), true);
                Mtx_RotateX(&m, -asinf(clampR(vy / vl, -1.0f, 1.0f)), true);
            }
            int age = b->maxLife - b->life;
            float s = b->size * (age < 10 ? 0.2f + 0.08f * age : 1.0f); // grows out of your mouth
            if (b->life < 6) s *= 1.0f + (6 - b->life) * 0.1f;          // swells just before it pops
            Mtx_Scale(&m, s, s, s);
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &m);
            C3D_DrawArrays(GPU_TRIANGLES, bubbleStart, bubbleCount);
        }
        C3D_FrameEnd(0);
    }

    if (uiMode == UI_EDIT) saveRoom();
    if (uiMode == UI_SHOP) shopLeave();
    if (uiMode == UI_CHAR && chNpc >= 0) npcEditFinish(); // (puts your own character back first)
    else if (uiMode == UI_CHAR) saveChar();
    saveNpcs();
    saveWallet();
    musicExit();
    npcFreeAll();
    linearFree(vbo);
    shaderProgramFree(&program);
    DVLB_Free(dvlb);
    if (targetHD) C3D_RenderTargetDelete(targetHD);
    if (targetSD) C3D_RenderTargetDelete(targetSD);
    C3D_Fini();
    gfxExit();
    return 0;
}
