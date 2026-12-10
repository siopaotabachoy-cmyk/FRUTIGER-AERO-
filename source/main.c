// Step 4: a big Frutiger Aero world to explore - now with a Customize screen, background music and Bubble Beach
#include <3ds.h>
// Memory: the whole world (about 23 MB of vertices) and the music sit in "linear" memory, which the graphics and sound chips read.
// By default the 3DS gives linear memory only half of what the game gets, and that is not enough on a normal 3DS ("Not enough
// memory to build the world"). So the ordinary heap gets a small fixed share and linear memory gets everything that is left.
u32 __ctru_heap_size = 6 * 1024 * 1024; // (was 16 MB: the game only mallocs well under 1 MB, so the rest goes to linear memory)
#include <citro3d.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <ctype.h>
#include <sys/stat.h>
#include <stddef.h>
#include "model.h"
#include "furniture.h"
#include "ui_font.h"
#include "mall.h"
#include "tower.h"       // the little Bubble Car shop (the green and white Aero Tower; needs mall.h first)
#include "room.h"
#include "wallpapers.h"
#include "bacteria.h"   // the Backrooms monster
#define BOOT_STEPS 70
static void bootMark(int step, int total) __attribute__((unused)); // (debug progress bar, not used any more)

#define TRANSFER_FLAGS \
    (GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(0) | GX_TRANSFER_RAW_COPY(0) | \
     GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8) | GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGB8) | \
     GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO))

// HD: the world is drawn twice as tall, then shrunk 2x1 by the GPU (supersampling = smoother edges).
// (2x2 meant 4x the pixels every frame, which the 3DS GPU can't keep up with; 2x1 is half that cost.)
#define TRANSFER_FLAGS_HD \
    (GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(0) | GX_TRANSFER_RAW_COPY(0) | \
     GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8) | GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGB8) | \
     GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_X))

extern const u8 shader_shbin[];
extern const u32 shader_shbin_size;
extern const u8 shader_tex_shbin[];      // the second shader: the same, plus texture coordinates (used only by the wallpapers)
extern const u32 shader_tex_shbin_size;

typedef struct { float pos[3]; float color[3]; } Vertex;

// World layout
#define WORLD_X 46.0f
#define WORLD_ZMIN -100.0f
#define WORLD_ZMAX 6.0f

// The Frutiger Aero house (centre of its floor), and how much bigger than the drawing it is
#define HX 9.0f
#define HZ -30.0f
#define HS 2.6f
#define HOUSEV 11100        // room reserved for the house (your House Builder choices can add a lot)
// Wallpapers (wallpapers.h and wallpapers.bin) are real pictures on four flat panels (back wall, two side walls, floor):
// 4 panels of 2 triangles go at the very end of the room's space, after the room itself, and are drawn with a texture.
#define WPV 42   // 4 panels of the room (back, left, right, floor) and 3 more wall panels for the second floor
#define NSTY (6 + WP_N)           // wall / floor styles: 6 plain colours, then the wallpapers
#define INTV (ROOM_NT * 3 + 400 + 3800 + WPV) // vertices for the room inside (the converted Frutiger Aero room and its walls), then the wallpaper panels

// The Frutiger Aero mall: a tall white tower with green glass, out on the left side of the grass.
// mall.h holds the model; it is drawn MALL_S times bigger than that data (about 29 high).
#define MALL_X (-27.0f)
#define MALL_Z (-34.0f)
#define MALL_S 2.4f
#define MALL_HW (MALL_W * MALL_S * 0.5f) // half width and half depth of the part you can't walk through
#define MALL_HD (MALL_D * MALL_S * 0.5f)
#define MALL_PLINTH 1.0f                 // the white plaza around its foot sticks out this far
#define MALLV (MALL_NT * 3 + 700)        // the building plus its plaza and welcome mat
#define MALLINTV 22000                   // the hall inside the mall
// The Bubble Car shop: the small Aero Tower (tower.h) on the left side of the grass, in front of the mall. Press A at its door.
#define TWR_X (-36.0f)
#define TWR_Z (-14.0f)
#define TWR_S 1.2f                       // drawn this much bigger than the data (about 12.6 high: less than half the mall)
#define TWR_HW (TOW_W * TWR_S * 0.5f)    // half width and half depth of the part you can't walk through
#define TWR_HD (TOW_D * TWR_S * 0.5f)
#define TWR_PLINTH 0.8f                  // the white plaza round its foot
#define SUNV 800                         // the sun glare: a soft glow disc and a ring (see buildSunGlow)
#define TWRV (TOW_NT * 3 + 400)          // the building plus its plaza and mat
// The Aero Dome: a big green half globe (a glass dome with a blue frame), out on the right side of the grass.
// You walk in through its entrance. Inside, a yellow pad under a floating sign teleports you to the Backrooms,
// and a blue pad next to it opens the Games menu on both screens.
#define DOME_X 32.0f
#define DOME_Z (-66.0f)
#define DOME_R 9.0f                  // radius of the half globe
#define DOME_PLINTH 1.6f             // the white plaza round its foot sticks out this far
#define DOME_GATE_HW 2.2f            // half the width you can walk through at the entrance (it faces +z)
#define DOME_FY 0.03f                // height of the dome floor above the ground
#define DOME_PAD_X (-3.2f)           // the yellow Backrooms pad (from the middle of the dome)
#define DOME_PAD_Z (-2.2f)
#define DOME_PAD_R 1.15f
#define DOME_SIGN_Y 4.1f             // the middle of the floating sign above the pad
#define GAMES_PAD_X 3.2f             // the blue Games pad (from the middle of the dome), mirror of the yellow one
static int gamesSignStart, gamesSignCount;

// ---- Aero Garden (inside == 4), Game 1 of the Games menu: buy seeds, plant, wait, harvest, sell ----
#define GD_KINDS 5
#define GD_COLS 6
#define GD_ROWS 4
#define GD_PLOTS (GD_COLS * GD_ROWS)
#define GD_RESTOCK 300               // seconds between new seeds in the shop
#define GD_STALL_X 4.6f              // the seed stall is at -x, the sell stall at +x (both by the gate, like the shops in Grow a Garden)
#define GD_STALL_Z 4.4f
#define GD_EXIT_Z 7.0f               // walk past this (on the blue mat) to leave
#define GARDENV 48000
static float gdPlotX(int i) { return (i % GD_COLS - (GD_COLS - 1) * 0.5f) * 1.7f; }
static float gdPlotZ(int i) { return -4.6f + (i / GD_COLS) * 1.7f; }
typedef struct { const char *name; int price, sell, grow, regrow, stock; float col[3]; } GdCrop; // grow / regrow in seconds (regrow 0 = picked once)
static const GdCrop gdCrop[GD_KINDS] = {
    {"Carrot",      10,   18,  30,  0, 20, {1.00f, 0.52f, 0.05f}},
    {"Strawberry",  50,   30,  60, 30,  6, {0.92f, 0.08f, 0.16f}},
    {"Blueberry",  150,   60,  90, 40,  4, {0.22f, 0.32f, 0.92f}},
    {"Tomato",     300,  100, 150, 60,  3, {1.00f, 0.22f, 0.08f}},
    {"Pumpkin",    600, 1100, 300,  0,  2, {1.00f, 0.66f, 0.04f}}};
static int gdStart, gdCount, gdSproutStart, gdSproutCount, gdMarkStart, gdMarkCount;
static int gdLeafStart[GD_KINDS], gdLeafCount[GD_KINDS], gdFruitStart[GD_KINDS], gdFruitCount[GD_KINDS];
static char gdHintText[48] = "";
static int gdGo;                     // the Games menu asked to go to the garden
// ---- Bubble Car Race (Game 3 of the Games menu): fly through 12 rings against the clock ----
#define RACE_RINGS 12
#define RACE_R 3.2f                  // radius of a ring (its bottom touches the ground)
#define RACEV 1400                   // vertices of the one ring that is drawn again and again
#define RACE_GOLD (24 * 60)          // medal times, in frames (60 a second)
#define RACE_SILVER (30 * 60)
#define RACE_BRONZE (40 * 60)
enum { RACE_OFF, RACE_COUNT, RACE_RUN, RACE_DONE };
static int raceState, raceGo, raceReq, raceHop; // raceReq (from the buttons): 1 = leave, 2 = again
static int raceNext, raceT, raceCountT, raceGoT, raceBest, raceMedal, racePrize, raceNew;
static int raceStartV, raceVCount;
static const float raceSpot[RACE_RINGS][2] = { // [0] is the start and the finish line
    {0, -10}, {-16, -20}, {-36, -24}, {-40, -48}, {-38, -66}, {-26, -80},
    {-16, -66}, {0, -58}, {16, -52}, {32, -48}, {36, -30}, {20, -14}};

#define DOMEV 40000                  // plaza, floor, frame, the pad, the sign, the glass and the fluffy bushes round its foot
static float domeY;
static int domeStart, domeCount, domeGlassStart, domeGlassCount, domeSignStart, domeSignCount;

// The Backrooms (inside == 3): dim, stained yellow rooms with failing lights. The only way in is a secret:
// a patch of wrong wallpaper on the BACK of the mall. Keep walking into it and you fall out of the world.
#define BK_N 14                      // the maze is BK_N x BK_N cells
#define BK_CELL 5.0f
#define BK_HALF (BK_N * BK_CELL * 0.5f)
#define BK_H 3.9f                    // ceiling height (low, so it feels shut in)
#define BK_WT 0.2f                   // half the thickness of a wall
#define BK_WALLS_MAX 440
// Level 0 = the yellow rooms. Level 1 = the Habitable Zone (concrete halls and pillars); its EXIT is in the opposite corner.
#define BK_EX (bkLevel ? BK_HALF - 1.5f * BK_CELL : -BK_HALF + 1.5f * BK_CELL)    // the EXIT door: on the outside wall, far from where you land
#define BK_SX (bkLevel ? -BK_HALF + 2.5f * BK_CELL : -BK_HALF + 9.5f * BK_CELL)   // where you land
#define BK_SZ (bkLevel ? BK_HALF - 1.5f * BK_CELL : -BK_HALF + 10.5f * BK_CELL)
#define BK_EXCOL (bkLevel ? 12 : 1)          // the column of the cell in front of the EXIT door
#define BK_EXCH (bkLevel ? 6 : 0)            // the maze block that holds the EXIT door
#define BKC 7                        // the maze is drawn in BKC x BKC blocks, so only the near ones are drawn
#define BKS 1600                     // only the 3 x 3 blocks round you are kept in memory, this many corners each
#define BKPROPV 600                  // the lockers, the Almond Water bottles and the bars on the locked door
#define BACKV (9 * BKS + 60 + BACT_NT * 3 + 6 + BKPROPV)
#define LOCK_MAX 40                  // hiding lockers
#define ALMOND_N 3                   // bottles you need before the EXIT door opens
#define ALMOND_PAY 150               // bubbles you earn for finishing Level 0
#define ALMOND_PAY2 250              // bubbles you earn for escaping Level 1 (the way out of the Backrooms)
static char bkHintText[48] = "...the lights are humming"; // the line on the touch screen while you are there
static float bkStam = 1.0f;          // sprint stamina in the Backrooms (1 = full): running drains it, walking refills it
static int bkTired, bkRunNow;        // bkTired: out of breath, no running until it has refilled a bit; bkRunNow: you ran this frame
static int bkRecT;                   // milliseconds you have been in the Backrooms on this visit (the REC timer on the touch screen)
static int backStart, backCount;
static int bkSlotCh[9], bkSlotCount[9];  // which block each slot holds, and how many corners
static int bkFigStart, bkFigCount;   // somebody standing far away...
static int bactStart, bactWallStart; // the Bacteria (only ever in the Backrooms), and the red backdrop of its jumpscare
static int bkHere;                   // 1 while you are in the Backrooms (changes the sound)
static int bkLevel;                  // which level you are on: 0 = the yellow rooms, 1 = the Habitable Zone
#define SEC_X (MALL_X + 3.6f)        // the secret patch on the back of the mall
#define SEC_Z (MALL_Z - MALL_HD)
#define SEC_FRAMES 150               // how long you must keep pushing (about 2.5 seconds)

#define CAR_R 1.6f                   // the Bubble Car: a big floating bubble you sit on top of
#define CAR_HOVER 0.35f              // gap between the ground and the bottom of the bubble
#define CAR_PRICE 500
#define OUTFIT_BIT (1u << 27)           // bit of shopOwned: you own the Aero Outfit (mall boutique)
#define CAR_BIT (1u << 28)           // bit of shopOwned: you own the Bubble Car
#define CARV 2600                    // the seat and handlebar on top of the bubble
static int riding;                   // 1 while you ride your Bubble Car
static float rideAmt;                // 0 = walking .. 1 = on the bubble (eases, so the bubble grows under you)
static int carSeatStart, carSeatCount;
static int swimming;                 // (set further down, by the swimming code)

// ---- Bubble Fountain Court: a round plaza of its own, far out behind the house and the mall, with a stone statue fountain ----
#define PZ_X (0.0f)
#define PZ_Z (-81.5f)
#define PZ_K 1.25f                   // how much bigger the floor and fountain are than their drawing
#define PZ_R (13.0f * PZ_K)               // the floor reaches this far (a roomy plaza)
#define PZ_BENCH_R 9.4f              // how far out the benches stand (before PZ_K)
#define PZ_LAMP_R 11.4f              // and the lamps
#define PLAZAV 168000                // floor, fountain, statues, benches, lamps, hedge, bushes and moving water
#define PZ_FOUNT_R (4.5f * PZ_K)             // the big lower basin
#define PZ_SEG 64                    // steps around the falling water
#define PZ_ROWS 10                   // steps from the top of the falling water to the bottom
#define PZ_POOL_RINGS 5
#define PZ_WATER_VERTS (PZ_SEG * (PZ_ROWS * 6 + PZ_POOL_RINGS * 6 + 2 * 6))
#define PZ_HEDGE_R (13.7f * PZ_K)    // the hedge wall runs in a circle just outside the plaza floor
#define PZ_HEDGE_HW 0.75f            // half the thickness of the hedge wall
#define PZ_HEDGE_N 48                // pieces the hedge wall is made of
#define PZ_ARCH_R 2.0f               // the round hedge arch of the entrance (half of its width)
#define PZ_GATE_A ((float)M_PI * 0.5f) // the entrance faces the house side (+z)
#define PZ_PATH_HW 1.4f              // half the width of the stone path
#define PZ_PATH_START (PZ_R + 0.05f) // the stone path starts at the edge of the plaza floor (nothing inside the plaza) ...
#define PZ_PATH_END 26.0f            // ... goes out under the arch and ends on the grass
#define PZ_CORNERS 8                 // a big round bush on the hedge at each corner of the plaza
static float plazaY;                 // height of the flat ground under the plaza
static int plazaStart, plazaCount, plazaWaterStart;
#define PZ_SECTORS 8                 // slices of the hedge wall (one corner bush in each)
static int pzSector[PZ_SECTORS + 1]; // where each slice begins in the vertex list
static int pzLeaves[PZ_SECTORS];     // where the little leaves of each slice begin
// benches on the diagonals (you can sit on them), lamps in between
// ---- The Broken Globe (top left corner of the map): a cracked glass globe with water pouring out of it ----
#define GLOBE_X (-38.0f)             // where its water column stands (world units)
#define GLOBE_Z (-88.0f)
#define GL_R 6.5f                    // radius of the glass ball
#define GL_CY 13.5f                  // height of the middle of the ball above the ground
#define GL_COLX 7.4f                 // the water column pours out of the break on the right of the ball and falls this far to the right of its middle
#define GL_COLR 2.3f                 // radius of the water column (it widens a little towards the ground)
#define GL_POOL_R 9.0f               // the pond the water falls into
#define GL_BLOCK_R 3.0f              // you can't walk through the column
#define GL_SEG 20                    // steps around the water column
#define GL_ROWS 28                   // steps from the ball down to the pool
#define GL_SH_R 48                   // rows and columns of squares in the glass
#define GL_SH_C 80
#define GL_PB_N 16                   // bubbles floating over the pond and drifting up round the globe
#define GL_FISH_N 8                  // fish floating over the pond and in big loops round the globe
#define GLOBEV 46000
static float globeY;                 // height of the flat ground under the globe
static int globeCount, globeShellStart, globeShellCount, globeLineStart, globeLineCount, globeWaterStart, globeColStart;

static void pzSpot(float turn, float r, float *x, float *z)
{
    float a = turn * 2.0f * (float)M_PI;
    *x = PZ_X + cosf(a) * r * PZ_K;
    *z = PZ_Z + sinf(a) * r * PZ_K;
}
static int pzNear(float x, float z, float cx, float cz, float r) { return (x - cx) * (x - cx) + (z - cz) * (z - cz) < r * r; }
static int plazaBlocked(float x, float z)
{
    if (pzNear(x, z, PZ_X, PZ_Z, PZ_FOUNT_R + 0.25f)) return 1;
    for (int i = 0; i < 4; i++) {
        float cx, cz;
        pzSpot(i * 0.25f + 0.125f, PZ_BENCH_R, &cx, &cz);
        float ba = (i * 0.25f + 0.125f) * 2.0f * (float)M_PI, bcx = cosf(ba), bcz = sinf(ba);
        float bo = (x - cx) * bcx + (z - cz) * bcz, bl = -(x - cx) * bcz + (z - cz) * bcx; // outwards, and along the bench
        if (fabsf(bl) < 1.65f && bo > -0.75f && bo < 0.85f) return 1; // wooden bench
    }
    for (int i = 0; i < 8; i++) {
        float cx, cz;
        pzSpot((i + 0.5f) / 8.0f, PZ_LAMP_R, &cx, &cz);
        if (pzNear(x, z, cx, cz, 0.58f)) return 1;      // lamp
    }
    {
        float dx = x - PZ_X, dz = z - PZ_Z, d = sqrtf(dx * dx + dz * dz);
        if (d > PZ_HEDGE_R - PZ_HEDGE_HW - 0.1f && d < PZ_HEDGE_R + PZ_HEDGE_HW + 0.1f) { // the hedge wall (except the entrance)
            float out = dx * cosf(PZ_GATE_A) + dz * sinf(PZ_GATE_A), along = -dx * sinf(PZ_GATE_A) + dz * cosf(PZ_GATE_A);
            if (!(out > 0 && fabsf(along) < PZ_ARCH_R - 0.55f)) return 1;
        }
        for (int i = 0; i < PZ_CORNERS; i++) { // round corner bushes
            float a = ((i + 0.5f) / PZ_CORNERS) * 2.0f * (float)M_PI + PZ_GATE_A;
            if (pzNear(x, z, PZ_X + cosf(a) * PZ_HEDGE_R, PZ_Z + sinf(a) * PZ_HEDGE_R, 1.7f)) return 1;
        }
    }
    return 0;
}

// ---- Plaza benches: press A in front of one to sit on it, B / A / the pad to get up ----
#define PZ_BENCHES 4
static int benchSeat = -1;   // the bench you are sitting on (-1 = none)
static float benchSitAmt;    // 0 = standing .. 1 = sitting (eases, so you sink onto the seat)
#define PZ_SEAT_TOP 0.86f    // height of the seat above the plaza floor (the wooden bench fits the character's legs)
static void benchSpot(int i, float *x, float *z, float *ox, float *oz) // middle of bench i, and which way its back faces (away from the fountain)
{
    float a = (i * 0.25f + 0.125f) * 2.0f * (float)M_PI;
    pzSpot(i * 0.25f + 0.125f, PZ_BENCH_R, x, z);
    *ox = cosf(a); *oz = sinf(a);
}
static int benchFind(float px, float pz) // the bench you are standing in front of (-1 = none)
{
    int best = -1;
    float bd = 1e9f;
    for (int i = 0; i < PZ_BENCHES; i++) {
        float bx, bz, ox, oz;
        benchSpot(i, &bx, &bz, &ox, &oz);
        float dx = px - bx, dz = pz - bz;
        float o = dx * ox + dz * oz, al = -dx * oz + dz * ox; // outwards, and along the bench
        if (fabsf(al) < 1.6f && o > -2.6f && o < -0.3f && dx * dx + dz * dz < bd) { bd = dx * dx + dz * dz; best = i; }
    }
    return best;
}
static void benchSit(int i, float *px, float *pz, float *angle)
{
    float bx, bz, ox, oz;
    benchSpot(i, &bx, &bz, &ox, &oz);
    *px = bx - ox * 0.02f; // in the middle of the seat, back against the back rest
    *pz = bz - oz * 0.02f;
    *angle = atan2f(-ox, -oz); // looking at the fountain
    benchSeat = i;
}
static void benchStand(float *px, float *pz, float *angle) // get up and step out in front of the bench
{
    float bx, bz, ox, oz;
    benchSpot(benchSeat, &bx, &bz, &ox, &oz);
    *px = bx - ox * 1.7f;
    *pz = bz - oz * 1.7f;
    *angle = atan2f(-ox, -oz);
    benchSeat = -1;
}

#define GX 80
#define GZ 76
#define SKYBANDS 24
#define CELL 8.0f
#define CELLS_X 18 // (reaches out over the strip to the beach)
#define CELLS_Z 14
#define BPC 360
#define BLADES (CELLS_X * CELLS_Z * BPC)
#define BUBBLES 10
#define ROOM_CEIL 5.05f
#define MAX_PLACED 16
#define FURN_VERTS (MAX_PLACED * FURN_MAXT * 3) // every slot can hold the biggest piece
#define RING_VERTS 300
#define WEAR_TRIS 25500                       // room for the accessories
#define CHAR_STATIC_TRIS (MODEL_TRIS)         // the body
#define CHAR_VERTS ((CHAR_STATIC_TRIS + WEAR_TRIS) * 3)
#define STAGE_VERTS 3400                      // the green glass room and round platform in the character screen
#define STARS 90                     // little stars in the night sky (must come before MAXVERTS, which add() uses)
#define PATHV 30000                  // the white sand paths, their street lamps and the bench
#define SKY_V 54000                 // the skyline: blue glass towers with window grids and night lights, the land under them and their little gardens (see buildSkyline)
#define MAXVERTS (RACEV + SKY_V + SKYBANDS * 6 + GX * GZ * 6 + BLADES * 3 + HOUSEV + INTV + CHAR_VERTS + STAGE_VERTS + 16 * 24 * 6 + 64 + FURN_VERTS + RING_VERTS + BEACHV + MALLV + TWRV + SUNV + DOMEV + BACKV + GARDENV + MALLINTV + 18 + 120 + RAINBOWV + FISHV + DROPV + BALLV + PLAZAV + GLOBEV + PATHV + STARS * 6 + CARV + TREEV + MANNV + 4000)

static Vertex *vbo;
static int count, heroStart, bubbleStart, bubbleCount, propsStart, intStart, intCount;
static float padY; // height of the flat ground the house stands on
static float mallY; // (the Aero Dome has its own, domeY)
static int mallStart, mallCount, mallIntStart, mallIntCount;
static float twrY;               // ground height under the Bubble Car shop
static int twrStart, twrCount;
static void buildSunGlow(void); // (the sun glare, further down)
static int posterStart; // the three picture quads of the mall posters (18 vertices, drawn with the picture shader)
static int cellStart[CELLS_X * CELLS_Z];
#define GB 8                                         // the ground is cut into blocks of 8 x 8 squares
#define GB_N (((GX + GB - 1) / GB) * ((GZ + GB - 1) / GB))
static int gbStart[GB_N], gbCount[GB_N], gbN;
static float gbX[GB_N], gbZ[GB_N];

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
#define BEACH_K 3.0f        // how much bigger the pool is than the first version
#define SAND_A (30.0f)      // half width and half depth of the (wobbly oval) sand
#define SAND_B (24.0f)
#define BEACH_X 66.0f       // middle of the pool in the world
#define BEACH_Z (-18.0f)
#define STRIP_XMAX 98.0f    // how far right you can walk in the strip
#define STRIP_ZMIN (-42.0f) // the strip runs from here to the front edge of the world
#define BEACH_Y 0.0f        // height of the flat ground under the sand
#define POOL_HW (5.5f * BEACH_K)        // half width and half depth of the pool, and how round its corners are
#define POOL_HD (3.2f * BEACH_K)
#define POOL_RAD (2.2f * BEACH_K)
#define POOL_RIM 0.55f      // width of the white edge around the water
#define SAND_Y (BEACH_Y + 0.06f)
#define RIM_Y (BEACH_Y + 0.17f)
#define WATER_Y (BEACH_Y - 0.05f)
#define WATER_NX 64         // the water is a fine grid that is re-coloured every frame (waves and light patterns)
#define WATER_NZ 36
#define WATER_VERTS (WATER_NX * WATER_NZ * 6)
#define BEACHV 75000        // sand, pool, palms, beach bar, umbrella... and the water
#define RAINBOWV 2000
#define BALLV (8 * 12 * 6)  // the beach ball you can kick (keep-up game)
#define DROPV 24            // one little water drop (drawn many times for splashes)
#define FISHV 1500
#define FISH_N 7            // yellow fish swimming through the air above the beach
#define HUT_X (-21.0f)      // the beach bar
#define HUT_Z (-12.5f)
#define UMB_X 8.0f          // the beach umbrellas
#define UMB_Z 18.5f
#define UMB2_X (-8.0f)
#define UMB2_Z 18.5f
#define BALL_X 0.7f         // the beach ball
#define BALL_Z 18.0f
#define PALMS 6
// Everything on the beach is drawn bigger than the model data, so it towers over the 2.9 tall characters
#define HUT_S 1.5f          // beach bar scale
#define PALM_S 1.65f        // palm tree scale
#define UMB_S 1.45f         // umbrella scale
#define PROP_S 1.5f         // beach ball, bushes
// The grassy cliff behind the pool, with a waterfall that pours down into the water
#define CLIFF_CZ (-23.3f)   // middle of the cliff (beach units)
#define CLIFF_RX 16.0f      // half width and half depth of its foot
#define CLIFF_RZ 13.0f
#define CLIFF_R 6.0f        // how round its corners are
#define CLIFF_H 12.0f       // how tall it is
#define FALL_W 3.4f         // half width of the waterfall at the top
#define FALL_NX 12          // the waterfall is a grid of squares that shimmer and run down every frame
#define FALL_NY 36
#define FALL_VERTS (FALL_NX * FALL_NY * 6)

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
static const float walkRect[2][4] = {{-22.0f, 11.7f, 19.0f, 13.9f}, {-22.0f, -9.5f, -19.8f, 11.7f}};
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
    {-26.0f, 3.0f, 5.2f, 0.3f, 1.1f},
    {-17.0f, -17.0f, 6.0f, -2.0f, 1.0f},
    {16.5f, -16.0f, 5.0f, -1.2f, 1.3f},
    {25.0f, -6.0f, 5.6f, -0.5f, 1.2f},
    {26.0f, 5.0f, 4.6f, 0.4f, 1.4f},
    {-27.0f, -4.0f, 5.8f, 2.6f, 1.2f},
};
// Rocks: x, z, size
static const float rockDef[4][3] = {{16.5f, -12.5f, 1.35f}, {25.0f, -0.5f, 1.1f}, {-2.0f, 17.0f, 1.05f}, {-13.0f, 17.0f, 0.8f}};

// Is this spot over the water (or the very inner lip of the pool)?
static int inPool(float x, float z) { return sdPool(x - BEACH_X, z - BEACH_Z) < 0.1f; }

// The cliff behind the pool (beach units): its height, and whether a spot is on its foot
static float cliffSd(float x, float z) // distance to the foot of the cliff (negative = on it)
{
    float qx = fabsf(x) - (CLIFF_RX - CLIFF_R), qz = fabsf(z - CLIFF_CZ) - (CLIFF_RZ - CLIFF_R);
    float ox = fmaxf(qx, 0.0f), oz = fmaxf(qz, 0.0f);
    return sqrtf(ox * ox + oz * oz) + fminf(fmaxf(qx, qz), 0.0f) - CLIFF_R;
}
static float cliffH(float x, float z)
{
    float sd = cliffSd(x, z);
    if (sd >= 0) return 0;
    // steep rock wall on the pool side (front), gentle grassy slopes on the sides and back, a flat top
    float f = smooth01(((z - CLIFF_CZ) / CLIFF_RZ + 0.35f) / 0.9f);
    float w = mix(10.0f, 4.5f, f);
    float t = smooth01(-sd / w);
    float h = CLIFF_H * t;
    h += (0.55f * sinf(x * 0.8f + z * 0.5f) + 0.40f * sinf(x * 1.9f - z * 1.4f + 1.0f)) * t * (1.0f - t) * 3.2f; // lumps and ledges
    // a shallow channel down the front, where the water runs
    float ch = (1.0f - smooth01(fabsf(x) / (FALL_W + 0.8f))) * smooth01((z - (CLIFF_CZ - 7.0f)) / 3.0f);
    h -= 1.0f * ch * smooth01(h / 3.0f);
    return h < 0 ? 0 : h;
}
static int onCliff(float x, float z, float grow) // world coordinates
{
    return cliffSd(x - BEACH_X, z - BEACH_Z) < grow;
}

static int beachBlocked(float x, float z)
{
    float lx = x - BEACH_X, lz = z - BEACH_Z;
    if (onCliff(x, z, 0.4f)) return 1;                           // the cliff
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

// The lift pad inside the house: stand on it and press A to go up to the second floor (and back down)
#define HOME_UP (ROOM_CEIL + 0.3f)   // the second floor stands this high (on top of the first ceiling)
#define HLIFT_X 4.3f                 // the pad, on the right side towards the back
#define HLIFT_Z (-3.9f)
#define HLIFT_R 1.1f
#define HLIFT_BR 0.7f                // half the width of the little bridge from the pad to the second floor
#define HHOLE_X0 (HLIFT_X - 1.45f)   // the opening in the first ceiling where the lift goes through
#define HHOLE_X1 (HLIFT_X + 1.45f)
#define HHOLE_Z0 (HLIFT_Z - 1.3f)
#define HHOLE_Z1 (HLIFT_Z + 1.35f)
static int homeFloor;    // 0 = ground floor, 1 = second floor (where you are heading)
static float homeLiftY;  // the height you are at right now (it glides between the floors)

typedef struct { signed char type; float x, z, rot; } Placed; // type -1 = empty slot
static Placed placed[MAX_PLACED];
static int furnStart, ringStart, ringCount;
static int slotVerts[MAX_PLACED];         // vertices each slot currently has in the buffer
static unsigned char slotDirty[MAX_PLACED]; // needs to be redrawn into the buffer
static int selSlot = -1;
static int netVisit;   // multiplayer: whose house the world is showing (0 = your own, else that player's number)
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

// ---- Wallpapers ----
static const float *wpAvg(int w) // the average colour of a wallpaper (for the room map and the wood behind it)
{
    static float avg[WP_N][3];
    static unsigned char done[WP_N];
    if (!done[w]) {
        double t[3] = {0, 0, 0};
        for (int i = 0; i < WP_TUW * WP_TUH; i++)
            for (int c = 0; c < 3; c++) t[c] += wpThumb[w][i * 3 + c];
        for (int c = 0; c < 3; c++) avg[w][c] = (float)(t[c] / (WP_TUW * WP_TUH * 255.0));
        done[w] = 1;
    }
    return avg[w];
}

// The colour of a wall / floor style: a plain colour (0 to 5) or a wallpaper's average (6 and up)
static const float *styleCol(const float (*cols)[3], int st) { return st < 6 ? cols[st] : wpAvg(st - 6); }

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
    { // not on the lift pad: slide the piece off it the shortest way (that stays inside the room)
        float px0 = HLIFT_X - HLIFT_R - 0.2f - ex, px1 = HLIFT_X + HLIFT_R + 0.2f + ex;
        float pz0 = HLIFT_Z - HLIFT_R - 0.2f - ez, pz1 = HLIFT_Z + HLIFT_R + 0.2f + ez;
        if (p->x > px0 && p->x < px1 && p->z > pz0 && p->z < pz1) {
            float cx[4] = {px0, px1, p->x, p->x}, cz[4] = {p->z, p->z, pz0, pz1};
            float bd = 1e9f; int bi = -1;
            for (int k = 0; k < 4; k++) {
                if (cx[k] < x0 || cx[k] > x1 || cz[k] < z0 || cz[k] > z1) continue;
                float d = fabsf(cx[k] - p->x) + fabsf(cz[k] - p->z);
                if (d < bd) { bd = d; bi = k; }
            }
            if (bi >= 0) { p->x = cx[bi]; p->z = cz[bi]; }
        }
    }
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
        {11, 5.25f, -1.2f, -1.5708f}, // tall shelf on the right
        {15, 5.25f, -1.2f, 0.0f},     // round vase on top of it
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
    if (netVisit) return 1; // never save a friend's room over your own
    int st[3] = {styleWall, styleFloor, styleCeil};
    return saveSetFile(SAVE_FILE, "BHRM", placed, st);
}

// ---- Settings (graphics) ------------------------------------------------------
#define SETTINGS_FILE SAVE_DIR "/settings.sav"
static int gfxHD = 0; // 0 = Standard, 1 = HD
static int gfxLow;     // 1 = Low quality: shorter view distance, less grass and detail (for the Old 3DS)
static int musicOn = 1; // background music on / off
static int musicSong = 0; // which song: 0 = Glass Skies, 1 = 2000s Again, 2 = Song 3

static void saveSettings(void)
{
    mkdir("sdmc:/3ds", 0777);
    mkdir(SAVE_DIR, 0777);
    FILE *f = fopen(SETTINGS_FILE, "wb");
    if (!f) return;
    unsigned char d[7] = {'B', 'H', 'S', 3, (unsigned char)(gfxLow ? 2 : gfxHD), (unsigned char)musicOn, (unsigned char)musicSong};
    fwrite(d, 1, 7, f);
    fclose(f);
}

static void loadSettings(void)
{
    FILE *f = fopen(SETTINGS_FILE, "rb");
    if (!f) { // first time: an Old 3DS starts on Low, a New 3DS on Standard
        bool isNew = false;
        APT_CheckNew3DS(&isNew);
        gfxLow = isNew ? 0 : 1;
        return;
    }
    unsigned char d[7];
    int n = (int)fread(d, 1, 7, f);
    if (n >= 5 && memcmp(d, "BHS", 3) == 0 && d[3] >= 1 && d[3] <= 3) {
        gfxHD = d[4] == 1;
        gfxLow = d[4] == 2;
        if (d[3] >= 2 && n >= 6) musicOn = d[5] ? 1 : 0;
        if (d[3] == 3 && n == 7) musicSong = d[6] <= 2 ? d[6] : 0;
    }
    fclose(f);
}

static int loadSetFile(const char *path, const char *magic, Placed *pl, int *st)
{
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    unsigned char head[9];
    if (fread(head, 1, 9, f) != 9 || memcmp(head, magic, 4) != 0 || head[4] != 1 ||
        head[5] >= NSTY || head[6] >= NSTY || head[7] > 5 || head[8] > MAX_PLACED) { fclose(f); return 0; }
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

// ---- House Builder: how your house looks (saved in house.sav) ---------------------
enum { HC_WALL, HC_TRIM, HC_ROOF, HC_ROOFCOL, HC_FLOORS, HC_WINDOW, HC_DOOR, HC_TOWER, HC_TOWERTOP,
       HC_BUBBLE, HC_CHIMNEY, HC_POND, HC_BALL, HC_FENCE, HC_LAMPS, HC_FLOWERS, HC_RAMP, HC_ROWS, HC_N }; // (HC_ROWS is no longer used: kept so old house.sav files still load)
#define HB_NCOL 8
// how many choices each setting has (colours, roof 4 = flat / dome / peaked / tiered, windows 4 = round / square / arch / wide, ...)
static const unsigned char hcMax[HC_N] = {HB_NCOL, HB_NCOL, 4, HB_NCOL, 2, 4, 2, 4, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2};
static const unsigned char hcDefault[HC_N] = {0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0}; // the starter house: white box, mint glass cap, side ramp
static unsigned char hc[HC_N] = {0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
static const float hbWallCol[HB_NCOL][3] = {
    {0.96f, 0.98f, 1.00f}, {0.72f, 0.88f, 1.00f}, {0.72f, 0.96f, 0.82f}, {1.00f, 0.96f, 0.64f},
    {1.00f, 0.80f, 0.90f}, {1.00f, 0.85f, 0.70f}, {0.84f, 0.78f, 1.00f}, {0.82f, 0.96f, 0.50f}};
static const float hbCol[HB_NCOL][3] = { // trim and roof colours: aero blue, green, orange, pink, purple, teal, red, sun
    {0.15f, 0.58f, 0.97f}, {0.30f, 0.84f, 0.60f}, {1.00f, 0.55f, 0.12f}, {1.00f, 0.36f, 0.66f},
    {0.56f, 0.36f, 0.95f}, {0.06f, 0.76f, 0.78f}, {0.92f, 0.23f, 0.23f}, {1.00f, 0.80f, 0.16f}};
static const float hbRoofCol[HB_NCOL][3] = { // glass roof colours: mint, sky, pink, lilac, lemon, white, aqua, lime
    {0.62f, 0.95f, 0.80f}, {0.62f, 0.85f, 1.00f}, {1.00f, 0.75f, 0.88f}, {0.80f, 0.74f, 1.00f},
    {1.00f, 0.95f, 0.62f}, {0.92f, 0.97f, 1.00f}, {0.50f, 0.95f, 0.95f}, {0.78f, 0.96f, 0.50f}};
#define HOUSE_FILE SAVE_DIR "/house.sav"
static int houseCount;           // vertices the house uses right now (it has HOUSEV of room)
static int addLimit = 0x7fffffff; // while the house is built, nothing may spill past its room

static int saveHouse(void)
{
    if (netVisit) return 1; // never save a friend's house over your own
    mkdir("sdmc:/3ds", 0777);
    mkdir(SAVE_DIR, 0777);
    FILE *f = fopen(HOUSE_FILE, "wb");
    if (!f) return 0;
    unsigned char head[6] = {'B', 'H', 'H', 'S', 1, HC_N};
    int ok = fwrite(head, 1, 6, f) == 6 && fwrite(hc, 1, HC_N, f) == HC_N;
    fclose(f);
    return ok;
}

static void loadHouse(void)
{
    FILE *f = fopen(HOUSE_FILE, "rb");
    if (!f) return;
    unsigned char head[6], v[HC_N];
    if (fread(head, 1, 6, f) == 6 && memcmp(head, "BHHS", 4) == 0 && head[4] == 1 && head[5] == HC_N &&
        fread(v, 1, HC_N, f) == HC_N) {
        int ok = 1;
        for (int i = 0; i < HC_N; i++) if (v[i] >= hcMax[i]) ok = 0; // a damaged file must never crash the game
        if (ok) memcpy(hc, v, HC_N);
    }
    fclose(f);
}

// ---- Your trees: planted with the Tree Planter, saved in trees.sav ------------------
#define TREE_MAX 40          // how many you can plant
#define TREEV 8400           // room for the one tree model (a fluffy one for close up, a simple one for far away)
                             // (every planted tree is a copy of it)
#define TREE_FILE SAVE_DIR "/trees.sav"
#define MANNV 24000          // the two standard mall mannequins (clothes and glass)
typedef struct { float x, z, turn, size; } TreeRec;
static TreeRec trees[TREE_MAX];
static float treeY[TREE_MAX];      // ground height under each tree
static int treeN, treeStart, treeCount, treeFluffStart, treeFluffCount; // the far model, then the fluffy one
#define TREE_FLUFF_MAX 8     // only this many (the closest ones) are drawn fluffy at once, to keep the game smooth

static int saveTrees(void)
{
    mkdir("sdmc:/3ds", 0777);
    mkdir(SAVE_DIR, 0777);
    FILE *f = fopen(TREE_FILE, "wb");
    if (!f) return 0;
    unsigned char head[6] = {'B', 'H', 'T', 'R', 1, (unsigned char)treeN};
    int ok = fwrite(head, 1, 6, f) == 6 && fwrite(trees, sizeof(TreeRec), treeN, f) == (size_t)treeN;
    fclose(f);
    return ok;
}

static int treeBlocked(float x, float z) // you can't walk through a trunk
{
    for (int i = 0; i < treeN; i++) {
        float dx = x - trees[i].x, dz = z - trees[i].z, r = 0.5f * trees[i].size;
        if (dx * dx + dz * dz < r * r) return 1;
    }
    return 0;
}

static void add(float x, float y, float z, float r, float g, float b)
{
    if (count >= MAXVERTS || count >= addLimit) return;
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
    {   float tx2 = (x - TWR_X) / ((TWR_HW + TWR_PLINTH) * 1.45f), tz2 = (z - TWR_Z) / ((TWR_HD + TWR_PLINTH) * 1.45f);
        h = mix(h, twrY, 1 - smooth01((sqrtf(tx2 * tx2 + tz2 * tz2) - 1.0f) / 0.55f)); // flat ground under the Bubble Car shop
    }
    {   float ax = x - DOME_X, az = z - DOME_Z, rr = sqrtf(ax * ax + az * az) / ((DOME_R + DOME_PLINTH) * 1.25f);
        h = mix(h, domeY, 1 - smooth01((rr - 1.0f) / 0.55f)); // flat ground under the Aero Dome
    }
    // flat ground under the beach (fading into the hills over 6 units)
    float bxo = fmaxf(fabsf(x - BEACH_X) - (SAND_A * 1.12f + 3.0f), 0.0f), bzo = fmaxf(fabsf(z - BEACH_Z) - (SAND_B * 1.12f + 3.0f), 0.0f);
    float w3 = 1 - smooth01(sqrtf(bxo * bxo + bzo * bzo) / 8.0f);
    h = mix(h, BEACH_Y, w3);
    float qx = x - PZ_X, qz = z - PZ_Z; // flat ground under the fountain plaza
    h = mix(h, plazaY, 1 - smooth01((sqrtf(qx * qx + qz * qz) - (PZ_R + 0.8f)) / 4.5f));
    float gx = x - (GLOBE_X + GL_COLX), gz = z - GLOBE_Z; // flat ground under the Broken Globe and its pool
    return mix(h, globeY, 1 - smooth01((sqrtf(gx * gx + gz * gz) - (GL_POOL_R + 3.0f)) / 4.0f));
}

// The height of the ground exactly as it is DRAWN: the ground is a grid of big triangles (same split as buildScene),
// so between the grid corners it is flat, not curved like height(). The paths sit on this so no hill ever pokes through them.
static float groundMeshY(float x, float z)
{
    float fx = (x + 100.0f) * GX / 200.0f, fz = (12.0f - z) * GZ / 146.0f;
    int i = (int)floorf(fx), j = (int)floorf(fz);
    i = i < 0 ? 0 : i > GX - 1 ? GX - 1 : i;
    j = j < 0 ? 0 : j > GZ - 1 ? GZ - 1 : j;
    float u = fx - i, v = fz - j;
    float x0 = -100 + 200.0f * i / GX, x1 = -100 + 200.0f * (i + 1) / GX;
    float z0 = 12 - 146.0f * j / GZ, z1 = 12 - 146.0f * (j + 1) / GZ;
    float hA = height(x0, z0) - poolDip(x0, z0), hB = height(x1, z0) - poolDip(x1, z0);
    float hC = height(x1, z1) - poolDip(x1, z1), hD = height(x0, z1) - poolDip(x0, z1);
    return u >= v ? hA + u * (hB - hA) + v * (hC - hB) : hA + v * (hD - hA) + u * (hC - hD);
}

// ---- White sand paths: soft beach sand, winding between the plaza, the house, the mall and the beach ----
#define PATH_N 4
#define PATH_MAXS 260
#define PATH_HW 1.5f                 // half the width of a path
#define PATH_LAMPS 18
static const float pathC0[][2] = {{0, -55.5f}, {-3, -49}, {-8, -42}, {-9, -34}, {-7, -26}, {-5, -18}, {-8, -11}, {-15, -8.5f}}; // plaza -> down the left -> bench
static const float pathC1[][2] = {{-27, -25.8f}, {-27, -19}, {-24, -13}, {-19, -9.5f}, {-15, -8.5f}};                      // mall door -> bench
// bench -> beach. It runs along the front of the grass, well away from the house: NO path goes to the house.
// It carries on over the sand and ends at the wooden boardwalk of the beach (x 44), so it is joined to the beach.
static const float pathC2[][2] = {{-15, -8.5f}, {-8, -7}, {-1, -6.0f}, {6, -6.0f}, {13, -7.5f}, {20, -9}, {27, -10.5f}, {32, -12.4f}, {37, -13.8f}, {41, -14.7f}, {43.6f, -15.1f}};
// the Bubble Car shop: a branch off the mall path (at its bend near the bench) that curves round and ends at the shop's door
static const float pathC3[][2] = {{-24, -13}, {-28, -10.4f}, {-33, -8.4f}, {-35.5f, -8.8f}, {-36, -10.2f}, {-36, -11.6f}}; // (it turns and walks straight into the door mat; the last bit goes under the shop plaza)
typedef struct { const float (*p)[2]; int n; } PathDef;
static const PathDef pathDefs[PATH_N] = {
    {pathC0, (int)(sizeof(pathC0) / sizeof(pathC0[0]))}, {pathC1, (int)(sizeof(pathC1) / sizeof(pathC1[0]))},
    {pathC2, (int)(sizeof(pathC2) / sizeof(pathC2[0]))}, {pathC3, (int)(sizeof(pathC3) / sizeof(pathC3[0]))}};
static float pathS[PATH_N][PATH_MAXS][2];
static int pathSN[PATH_N];
static float pathBox[PATH_N][4];     // x0, z0, x1, z1 around each path
static int pathStart, pathCount;
static float pathLampX[PATH_LAMPS], pathLampZ[PATH_LAMPS];
static int pathLampN;
#define LAMP_H 7.2f                  // the street lamps are tall: about 2.5 times the height of the character
static int pathBubStart[PATH_LAMPS], pathBubCount;       // each lamp's glowing bubbles (they are drawn again, bright, at night)
static int pathHaloStart, pathHaloCount, pathDiscStart, pathDiscCount; // soft glow around each lamp, and its light on the ground
static float pathLampTopY[PATH_LAMPS];
#define BENCH2_X (-15.0f)            // the bench by the end of the paths
#define BENCH2_Z (-12.5f)
#define BENCH2_HX 2.6f               // half length and half depth of the (big) bench, for walking round it
#define BENCH2_HZ 1.1f

static void pathInit(void) // turns the corner points of each path into a smooth curve of little steps
{
    for (int k = 0; k < PATH_N; k++) {
        const float (*c)[2] = pathDefs[k].p;
        int cn = pathDefs[k].n, n = 0;
        for (int i = 0; i < cn - 1; i++) {
            const float *p0 = c[i > 0 ? i - 1 : 0], *p1 = c[i], *p2 = c[i + 1], *p3 = c[i + 2 < cn ? i + 2 : cn - 1];
            float len = sqrtf((p2[0] - p1[0]) * (p2[0] - p1[0]) + (p2[1] - p1[1]) * (p2[1] - p1[1]));
            int steps = (int)ceilf(len / 0.5f); // small steps: the path follows the ground smoothly
            if (steps < 1) steps = 1;
            for (int st = 0; st < steps && n < PATH_MAXS - 1; st++) {
                float t = (float)st / steps, t2 = t * t, t3 = t2 * t;
                for (int a = 0; a < 2; a++)
                    pathS[k][n][a] = 0.5f * (2 * p1[a] + (-p0[a] + p2[a]) * t + (2 * p0[a] - 5 * p1[a] + 4 * p2[a] - p3[a]) * t2 + (-p0[a] + 3 * p1[a] - 3 * p2[a] + p3[a]) * t3);
                n++;
            }
        }
        pathS[k][n][0] = c[cn - 1][0]; pathS[k][n][1] = c[cn - 1][1]; n++;
        pathSN[k] = n;
        float x0 = 1e9f, z0 = 1e9f, x1 = -1e9f, z1 = -1e9f;
        for (int i = 0; i < n; i++) {
            if (pathS[k][i][0] < x0) x0 = pathS[k][i][0];
            if (pathS[k][i][0] > x1) x1 = pathS[k][i][0];
            if (pathS[k][i][1] < z0) z0 = pathS[k][i][1];
            if (pathS[k][i][1] > z1) z1 = pathS[k][i][1];
        }
        pathBox[k][0] = x0; pathBox[k][1] = z0; pathBox[k][2] = x1; pathBox[k][3] = z1;
    }
}
static int pathNear(float x, float z, float r) // is this spot on (or right next to) one of the paths?
{
    for (int k = 0; k < PATH_N; k++) {
        if (x < pathBox[k][0] - r || x > pathBox[k][2] + r || z < pathBox[k][1] - r || z > pathBox[k][3] + r) continue;
        for (int i = 0; i < pathSN[k]; i++) {
            float dx = x - pathS[k][i][0], dz = z - pathS[k][i][1];
            if (dx * dx + dz * dz < r * r) return 1;
        }
    }
    return 0;
}

// Is this spot inside the house, its path or its pond? (no grass there, and you can't walk through)
static int inZone(float x, float z)
{
    if (pathNear(x, z, PATH_HW + 0.5f)) return 1; // the white sand paths: no grass on them
    if (pzNear(x, z, PZ_X, PZ_Z, PZ_R + 2.0f)) return 1; // the fountain plaza and its hedge
    if (pzNear(x, z, GLOBE_X + GL_COLX, GLOBE_Z, GL_POOL_R + 1.5f)) return 1; // the pool of the Broken Globe
    {   // the stone path leading out of the entrance
        float dx = x - PZ_X, dz = z - PZ_Z;
        float out = dx * cosf(PZ_GATE_A) + dz * sinf(PZ_GATE_A), along = -dx * sinf(PZ_GATE_A) + dz * cosf(PZ_GATE_A);
        if (out > 0 && out < PZ_PATH_END + 0.5f && fabsf(along) < PZ_PATH_HW + 0.4f) return 1;
    }
    if (onSand(x, z, 0.4f) || onBoardwalk(x - BEACH_X, z - BEACH_Z, 0.35f) || onCliff(x, z, 0.6f)) return 1; // the beach and the cliff
    if (fabsf(x - MALL_X) < MALL_HW + MALL_PLINTH + 0.4f && fabsf(z - MALL_Z) < MALL_HD + MALL_PLINTH + 0.4f) return 1; // the mall and its plaza
    if (fabsf(x - TWR_X) < TWR_HW + TWR_PLINTH + 0.4f && fabsf(z - TWR_Z) < TWR_HD + TWR_PLINTH + 0.4f) return 1; // the Bubble Car shop and its plaza
    if (pzNear(x, z, DOME_X, DOME_Z, DOME_R + DOME_PLINTH + 0.4f)) return 1; // the Aero Dome and its plaza
    float lx = (x - HX) / HS, lz = (z - HZ) / HS;
    if (lx > -3.7f && lx < 3.7f && lz > -2.8f && lz < 2.6f) return 1;
    if (lx > -0.4f && lx < 1.7f && lz > 2.0f && lz < 7.7f) return 1;
    return 0; // (no pond: grass can grow there)
}

static int blocked(float x, float z)
{
    if (beachBlocked(x, z)) return 1;
    if (plazaBlocked(x, z)) return 1;
    if (treeBlocked(x, z)) return 1; // the trees you planted
    if (pzNear(x, z, GLOBE_X + GL_COLX, GLOBE_Z, GL_BLOCK_R)) return 1; // the water column of the Broken Globe
    if (fabsf(x - MALL_X) < MALL_HW && fabsf(z - MALL_Z) < MALL_HD) return 1; // the mall (the plaza around it is walkable)
    if (fabsf(x - TWR_X) < TWR_HW && fabsf(z - TWR_Z) < TWR_HD) return 1; // the Bubble Car shop (its plaza is walkable)
    {   // the glass wall of the Aero Dome: solid all the way round, except the entrance (it faces +z)
        float dx = x - DOME_X, dz = z - DOME_Z;
        if (fabsf(dx) < DOME_R + 1.0f && fabsf(dz) < DOME_R + 1.0f) {
            float rr = sqrtf(dx * dx + dz * dz);
            if (rr > DOME_R - 0.45f && rr < DOME_R + 0.45f && !(dz > 0 && fabsf(dx) < DOME_GATE_HW)) return 1;
        }
    }
    if (fabsf(x - BENCH2_X) < BENCH2_HX && fabsf(z - BENCH2_Z) < BENCH2_HZ) return 1; // the bench by the paths
    for (int i = 0; i < pathLampN; i++) if (pzNear(x, z, pathLampX[i], pathLampZ[i], 0.4f)) return 1; // the street lamps
    float dx = x - HX, dz = z - HZ;
    if (dx > -3.8f * HS && dx < 3.8f * HS && dz > -2.8f * HS && dz < 3.0f * HS) return 1;
    return 0; // (no pond any more: nothing else to walk around)
}

// Standing in front of the door (just outside the blocked area)?
static int nearDoor(float x, float z)
{
    float dx = x - HX, dz = z - HZ;
    return dx > -0.4f * HS && dx < 1.7f * HS && dz > 3.0f * HS - 0.01f && dz < 3.0f * HS + 4.0f;
}

// The room inside the house
#define ROOM_PX 5.6f
#define ROOM_ZMIN -6.6f
#define ROOM_ZMAX 2.9f
#define EXIT_Z 1.7f

// The hall inside the mall (inside == 2): where you can walk, and what is in the way.
// Floor 1 is the lobby (sign, carpet, two glass mannequins, posters, the lift); floor 2 is the same hall one storey up.
#define MI_PX 8.0f
#define MI_ZMIN (-12.0f)
#define MI_ZMAX 3.6f
#define MB_FX (-7.5f)   // the female glass mannequin (on her square pedestal)
#define MB_MX (-5.1f)   // the male glass mannequin
#define MB_Z (-11.8f)
#define MB_CX (-6.3f)   // the middle of the two (the boutique hint works around here)
#define PED_H 0.45f     // height of a mannequin pedestal
static float mannPos[2][3] = {{MB_FX, MB_Z, 0.35f}, {MB_MX, MB_Z, -0.35f}}; // where each mannequin stands: x, z, turn (you move them in the Mannequin Studio)
#define LIFT_X 6.4f     // the floating lift pad: stand on it and press A to go up or down
#define LIFT_Z (-11.9f)
#define LIFT_R 1.4f
#define LIFT_BR 0.8f    // half the width of the little bridge from the lift pad to the second floor
#define MALL_UP 7.8f    // height of the second floor
#define HOLE_X0 (LIFT_X - 1.7f) // the opening in the first ceiling where the lift goes through
#define HOLE_X1 (LIFT_X + 1.7f)
#define HOLE_Z0 (LIFT_Z - 1.9f)
#define HOLE_Z1 (LIFT_Z + 1.7f)
static int mallFloor;    // 0 = ground floor, 1 = second floor (where you are heading)
static float mallLiftY;  // the height you are at right now (it glides between the floors)
static int blockedMall(float x, float z)
{
    if (mallFloor) { // upstairs: only the opening round the lift pad is in the way
        float dx = x - LIFT_X, dz = z - LIFT_Z;
        if (x > HOLE_X0 && x < HOLE_X1 && z > HOLE_Z0 && z < HOLE_Z1 && dx * dx + dz * dz > (LIFT_R - 0.05f) * (LIFT_R - 0.05f) &&
            !(fabsf(dx) < LIFT_BR && dz > 0)) return 1; // (the bridge: you can step off the pad towards the front)
        return 0;
    }
    for (int m = 0; m < 2; m++) if (fabsf(x - mannPos[m][0]) < 1.0f && fabsf(z - mannPos[m][1]) < 1.0f) return 1; // the pedestals
    return 0;
}

// ---- The Backrooms: the maze (made the same way every time), where you can walk, and the camera ----
static unsigned char bkHW[BK_N + 1][BK_N]; // a wall along x, on the line above row r, in column c
static unsigned char bkVW[BK_N][BK_N + 1]; // a wall along z, on the line left of column c, in row r
static float bkWall[BK_WALLS_MAX][4];      // every wall as a box: x0, z0, x1, z1 (thickness included)
static int bkWallN;
static unsigned int bkRng;
static int bkRand(void) { bkRng = bkRng * 1103515245u + 12345u; return (int)((bkRng >> 16) & 0x7fff); }
static void bkGenerate(void)
{
    unsigned char seen[BK_N][BK_N];
    int stack[BK_N * BK_N][2], sp = 0;
    memset(bkHW, 1, sizeof(bkHW)); memset(bkVW, 1, sizeof(bkVW)); memset(seen, 0, sizeof(seen));
    bkRng = bkLevel ? 20261209u : 20261207u;
    stack[sp][0] = 0; stack[sp][1] = 0; sp++; seen[0][0] = 1; // [0] = column, [1] = row
    while (sp > 0) {
        int c = stack[sp - 1][0], r = stack[sp - 1][1], dirs[4], nd = 0;
        if (c > 0 && !seen[r][c - 1]) dirs[nd++] = 0;
        if (c < BK_N - 1 && !seen[r][c + 1]) dirs[nd++] = 1;
        if (r > 0 && !seen[r - 1][c]) dirs[nd++] = 2;
        if (r < BK_N - 1 && !seen[r + 1][c]) dirs[nd++] = 3;
        if (!nd) { sp--; continue; }
        int d = dirs[bkRand() % nd], nc = c, nr = r;
        if (d == 0) { nc = c - 1; bkVW[r][c] = 0; }
        else if (d == 1) { nc = c + 1; bkVW[r][c + 1] = 0; }
        else if (d == 2) { nr = r - 1; bkHW[r][c] = 0; }
        else { nr = r + 1; bkHW[r + 1][c] = 0; }
        seen[nr][nc] = 1; stack[sp][0] = nc; stack[sp][1] = nr; sp++;
    }
    for (int r = 1; r < BK_N; r++) for (int c = 0; c < BK_N; c++) if (bkHW[r][c] && bkRand() % 100 < (bkLevel ? 90 : 34)) bkHW[r][c] = 0; // knock some walls out: rooms and loops
    for (int r = 0; r < BK_N; r++) for (int c = 1; c < BK_N; c++) if (bkVW[r][c] && bkRand() % 100 < (bkLevel ? 90 : 34)) bkVW[r][c] = 0;
    bkWallN = 0;
    for (int r = 0; r <= BK_N; r++)
        for (int c = 0; c < BK_N; c++)
            if (bkHW[r][c] && bkWallN < BK_WALLS_MAX) {
                float x0 = -BK_HALF + c * BK_CELL, z = -BK_HALF + r * BK_CELL;
                bkWall[bkWallN][0] = x0 - BK_WT; bkWall[bkWallN][1] = z - BK_WT; bkWall[bkWallN][2] = x0 + BK_CELL + BK_WT; bkWall[bkWallN][3] = z + BK_WT; bkWallN++;
            }
    for (int r = 0; r < BK_N; r++)
        for (int c = 0; c <= BK_N; c++)
            if (bkVW[r][c] && bkWallN < BK_WALLS_MAX) {
                float x = -BK_HALF + c * BK_CELL, z0 = -BK_HALF + r * BK_CELL;
                bkWall[bkWallN][0] = x - BK_WT; bkWall[bkWallN][1] = z0 - BK_WT; bkWall[bkWallN][2] = x + BK_WT; bkWall[bkWallN][3] = z0 + BK_CELL + BK_WT; bkWallN++;
            }
    for (int r = 1; r < BK_N; r++)         // square pillars standing alone in the open parts (Level 1: one at every second corner, in a grid)
        for (int c = 1; c < BK_N; c++)
            if ((bkLevel ? ((r & 1) && (c & 1)) : (!bkHW[r][c - 1] && !bkHW[r][c] && !bkVW[r - 1][c] && !bkVW[r][c] && bkRand() % 100 < 60)) && bkWallN < BK_WALLS_MAX) {
                float x = -BK_HALF + c * BK_CELL, z = -BK_HALF + r * BK_CELL;
                bkWall[bkWallN][0] = x - 0.55f; bkWall[bkWallN][1] = z - 0.55f; bkWall[bkWallN][2] = x + 0.55f; bkWall[bkWallN][3] = z + 0.55f; bkWallN++;
            }
}
static float lockX[LOCK_MAX], lockZ[LOCK_MAX], lockNX[LOCK_MAX], lockNZ[LOCK_MAX]; // where each locker is, and which way its door faces
static int lockN;
static void lockPlace(void) // against a wall in every 7th cell or so (the same places every time)
{
    lockN = 0;
    for (int r = 0; r < BK_N; r++)
        for (int c = 0; c < BK_N; c++) {
            if ((r * 5 + c * 3) % 7 != 0 || (r == 0 && c == BK_EXCOL) || lockN >= LOCK_MAX) continue; // (never in front of the EXIT)
            float x = -BK_HALF + (c + 0.5f) * BK_CELL, z = -BK_HALF + (r + 0.5f) * BK_CELL, off = BK_CELL * 0.5f - BK_WT - 0.36f;
            int nx = 0, nz = 0;
            if (bkHW[r][c]) nz = 1;
            else if (bkVW[r][c]) nx = 1;
            else if (bkHW[r + 1][c]) nz = -1;
            else if (bkVW[r][c + 1]) nx = -1;
            else continue;
            lockX[lockN] = x - nx * off; lockZ[lockN] = z - nz * off;
            lockNX[lockN] = (float)nx; lockNZ[lockN] = (float)nz;
            lockN++;
        }
}
static int lockSolid(float x, float z)
{
    for (int i = 0; i < lockN; i++)
        if (fabsf(x - lockX[i]) < (lockNZ[i] != 0 ? 0.75f : 0.60f) && fabsf(z - lockZ[i]) < (lockNZ[i] != 0 ? 0.60f : 0.75f)) return 1;
    return 0;
}
static int blockedBackM(float x, float z, float m)
{
    if (x < -BK_HALF + 0.4f || x > BK_HALF - 0.4f || z < -BK_HALF + 0.4f || z > BK_HALF - 0.4f) return 1;
    for (int i = 0; i < bkWallN; i++)
        if (x > bkWall[i][0] - m && x < bkWall[i][2] + m && z > bkWall[i][1] - m && z < bkWall[i][3] + m) return 1;
    return 0;
}
static int blockedBack(float x, float z) { return blockedBackM(x, z, 0.28f) || lockSolid(x, z); }
// How far behind you the camera may be in the Backrooms: it comes closer when a wall is in the way
static float backCamDist(float px, float pz, float yaw, float pitch, float want)
{
    static float cur = 3.0f;
    float best = 0.9f;
    for (float d = 1.1f; d <= want; d += 0.2f) {
        float h = d * cosf(pitch);
        if (blockedBackM(px - h * sinf(yaw), pz + h * cosf(yaw), 0.3f)) break;
        best = d;
    }
    if (best < cur) cur = best; else cur += (best - cur) * 0.12f;
    return cur;
}

static int blockedIn(float x, float z)
{
    if (homeFloor) { // upstairs: only the opening round the lift pad is in the way (and the back wall)
        float dx = x - HLIFT_X, dz = z - HLIFT_Z;
        if (x > HHOLE_X0 && x < HHOLE_X1 && z > HHOLE_Z0 && z < HHOLE_Z1 && dx * dx + dz * dz > (HLIFT_R - 0.05f) * (HLIFT_R - 0.05f) &&
            !(fabsf(dx) < HLIFT_BR && dz > 0)) return 1; // (the bridge: you can step off the pad towards the front)
        return z < -6.6f;
    }
    if (z < -6.6f) return 1;                                          // the back wall (the built-in desks, chairs, cabinets, door and pillars are gone)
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

// ---- Day and night -----------------------------------------------------
// One full day lasts DAY_LEN seconds: a long day, a sunset, a starry night, then a sunrise.
// Everything outside is tinted by the time of day (the shader multiplies each colour by "tint").
#define DAY_LEN 600.0f               // 10 minutes for a whole day
// (STARS: little stars in the night sky, defined up with MAXVERTS)
static float dayT = DAY_LEN * 0.05f; // the game starts in the morning
static int starStart;
#define PZ_LAMPS 8
static int lampOrbStart[PZ_LAMPS], lampOrbCount, lampOrbN; // the big glowing bubble of each plaza lamp
// The colour of the light at this moment, and how much it is night (0 = day .. 1 = night)
static void dayLight(float *r, float *g, float *b, float *night)
{
    static const float key[][5] = { // part of the day, light r g b, night
        {0.00f, 1.00f, 1.00f, 1.00f, 0.0f},
        {0.55f, 1.00f, 1.00f, 1.00f, 0.0f},  // day
        {0.61f, 1.00f, 0.70f, 0.55f, 0.2f},  // sunset (orange)
        {0.68f, 0.30f, 0.34f, 0.60f, 1.0f},  // night (dark blue)
        {0.90f, 0.30f, 0.34f, 0.60f, 1.0f},
        {0.95f, 1.00f, 0.76f, 0.66f, 0.2f},  // sunrise (pink-orange)
        {1.00f, 1.00f, 1.00f, 1.00f, 0.0f}};
    float p = dayT / DAY_LEN;
    int k = 0;
    while (k < 5 && p > key[k + 1][0]) k++;
    float f = (p - key[k][0]) / (key[k + 1][0] - key[k][0]);
    if (f < 0) f = 0;
    if (f > 1) f = 1;
    f = f * f * (3 - 2 * f); // smooth
    *r = key[k][1] + (key[k + 1][1] - key[k][1]) * f;
    *g = key[k][2] + (key[k + 1][2] - key[k][2]) * f;
    *b = key[k][3] + (key[k + 1][3] - key[k][3]) * f;
    *night = key[k][4] + (key[k + 1][4] - key[k][4]) * f;
}
static void buildStars(void) // small white squares on the sky (drawn only at night)
{
    unsigned int seed = 12345;
    starStart = count;
    for (int i = 0; i < STARS; i++) {
        seed = seed * 1103515245u + 12345u; float x = -48.0f + 96.0f * ((seed >> 8) & 0xFFFF) / 65535.0f;
        seed = seed * 1103515245u + 12345u; float y = 6.0f + 17.0f * ((seed >> 8) & 0xFFFF) / 65535.0f;
        seed = seed * 1103515245u + 12345u; float sz = 0.08f + 0.12f * ((seed >> 8) & 0xFF) / 255.0f;
        float c = 0.85f + 0.15f * (i % 3) / 2.0f;
        add(x - sz, y - sz, -41.8f, c, c, 1.0f); add(x + sz, y - sz, -41.8f, c, c, 1.0f); add(x + sz, y + sz, -41.8f, c, c, 1.0f);
        add(x - sz, y - sz, -41.8f, c, c, 1.0f); add(x + sz, y + sz, -41.8f, c, c, 1.0f); add(x - sz, y + sz, -41.8f, c, c, 1.0f);
    }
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

// ---- Your house: built from the choices in hc[] (see the House Builder) -----------------
// Rounded slab (walls, roof layers): the corner roundness never goes above what the size allows
static void hbSlab(float hw, float hd, float rad, float y0, float y1, const float *c, int capTop, int capBot)
{
    float m = (hw < hd ? hw : hd) * 0.9f;
    extrude(hw, hd, rad > m ? m : rad, y0, y1, c[0], c[1], c[2], capTop, capBot);
}

// Half a glossy ball, squashed into a dome
static void hbDome(float cx, float y, float cz, float rx, float ry, float rz, const float *c)
{
    const int rows = 5, cols = 16;
    for (int i = 0; i < rows; i++)
        for (int j = 0; j < cols; j++) {
            const int ii[6] = {i, i + 1, i + 1, i, i + 1, i}, jj[6] = {j, j, j + 1, j, j + 1, j + 1};
            for (int q = 0; q < 6; q++) {
                float a = (float)M_PI * 0.5f * ii[q] / rows, t = 2 * (float)M_PI * jj[q] / cols;
                float ux = sinf(a) * cosf(t), uy = cosf(a), uz = sinf(a) * sinf(t), col[3];
                glossy(ux / rx, uy / ry, uz / rz, c[0], c[1], c[2], col);
                addT(cx + ux * rx, y + uy * ry, cz + uz * rz, col[0], col[1], col[2]);
            }
        }
}

// A peaked roof: a thin slab, two sloping sides and two three-cornered ends
static void hbGable(float ox, float oz, float y, float rh, const float *c)
{
    box(-ox, y, -oz, ox, y + 0.14f, oz, c[0], c[1], c[2]);
    float y0 = y + 0.14f;
    scx = 0; scy = y0 + rh * 0.35f; scz = 0; // (the middle of the roof: keeps the shading pointing outwards)
    const float a[3] = {-ox, y0, oz}, b[3] = {ox, y0, oz}, d[3] = {ox, y0 + rh, 0}, e[3] = {-ox, y0 + rh, 0};
    const float f[3] = {-ox, y0, -oz}, g[3] = {ox, y0, -oz};
    facet(a, b, d, c[0], c[1], c[2]); facet(a, d, e, c[0], c[1], c[2]);   // front slope
    facet(g, f, e, c[0], c[1], c[2]); facet(g, e, d, c[0], c[1], c[2]);   // back slope
    facet(b, g, d, c[0], c[1], c[2]); facet(f, a, e, c[0], c[1], c[2]);   // the two ends
}

// The round corner tower: white body, trim band, and a glass dome or a pointed cap
static void hbTower(float x, float th, int cone, const float *W, const float *A)
{
    tube(x, 0, th, -1.3f, 0.95f, 0.95f, 14, W[0], W[1], W[2]);
    tube(x, th - 0.55f, th - 0.3f, -1.3f, 1.0f, 1.0f, 14, A[0], A[1], A[2]);
    if (!cone) ball(x, th, -1.3f, 0.95f, 8, 12, 0.35f, 0.82f, 1.0f);
    else {
        tube(x, th, th + 1.7f, -1.3f, 1.12f, 0.03f, 14, A[0], A[1], A[2]);
        ball(x, th + 1.75f, -1.3f, 0.2f, 4, 8, 1.0f, 1.0f, 1.0f);
    }
}

static void hbPost(float x, float z, const float *c)
{
    box(x - 0.08f, 0, z - 0.08f, x + 0.08f, 0.7f, z + 0.08f, c[0], c[1], c[2]);
}

static void hbRail(float x0, float z0, float x1, float z1, float y, const float *c)
{
    float xa = x0 < x1 ? x0 : x1, xb = x0 < x1 ? x1 : x0, za = z0 < z1 ? z0 : z1, zb = z0 < z1 ? z1 : z0;
    box(xa - 0.04f, y, za - 0.04f, xb + 0.04f, y + 0.08f, zb + 0.04f, c[0], c[1], c[2]);
}

// A straight piece of fence: posts about every 1.2 units and two rails
static void hbFenceRun(float x0, float z0, float x1, float z1, const float *post, const float *rail)
{
    float len = sqrtf((x1 - x0) * (x1 - x0) + (z1 - z0) * (z1 - z0));
    int n = (int)ceilf(len / 1.2f);
    if (n < 1) n = 1;
    for (int i = 0; i <= n; i++) hbPost(x0 + (x1 - x0) * i / n, z0 + (z1 - z0) * i / n, post);
    hbRail(x0, z0, x1, z1, 0.22f, rail);
    hbRail(x0, z0, x1, z1, 0.46f, rail);
}

// Bubble lamp: a thin white post with a softly glowing ball on top
static void hbLamp(float x, float z, const float *W)
{
    tube(x, 0, 1.55f, z, 0.08f, 0.06f, 6, W[0], W[1], W[2]);
    ball(x, 1.85f, z, 0.32f, 6, 8, 0.75f, 1.0f, 0.95f);
}

// A low green planter with little round flowers
static void hbFlowerBed(float x0, float x1, float z, int n)
{
    static const float fc[5][3] = {{1.0f, 0.35f, 0.45f}, {1.0f, 0.85f, 0.2f}, {1.0f, 0.55f, 0.8f}, {1.0f, 1.0f, 1.0f}, {1.0f, 0.6f, 0.2f}};
    box(x0, 0, z - 0.3f, x1, 0.28f, z + 0.3f, 0.22f, 0.68f, 0.26f);
    for (int i = 0; i < n; i++) {
        float fx = x0 + (x1 - x0) * (i + 0.5f) / n;
        const float *c = fc[i % 5];
        ball(fx, 0.45f, z + ((i & 1) ? 0.06f : -0.06f), 0.17f, 4, 6, c[0], c[1], c[2]);
    }
}

// A thin sloping ramp / slide up the left wall to the roof
static void hbRamp(float xa, float xb, float yTop, float z0, float z1, const float *c, const float *side)
{
    scx = (xa + xb) * 0.5f; scy = yTop * 0.5f; scz = (z0 + z1) * 0.5f;
    const float t = 0.16f;
    const float a0[3] = {xa, 0.02f, z0}, a1[3] = {xa, 0.02f, z1}, b0[3] = {xb, yTop, z0}, b1[3] = {xb, yTop, z1};
    const float d0[3] = {xa, 0.02f - t * 0.1f, z0}, d1[3] = {xa, 0.02f - t * 0.1f, z1}, e0[3] = {xb, yTop - t, z0}, e1[3] = {xb, yTop - t, z1};
    facet(a0, a1, b1, c[0], c[1], c[2]); facet(a0, b1, b0, c[0], c[1], c[2]);       // the surface you slide on
    facet(d0, d1, e1, side[0], side[1], side[2]); facet(d0, e1, e0, side[0], side[1], side[2]); // underneath
    facet(a0, b0, e0, side[0], side[1], side[2]); facet(a0, e0, d0, side[0], side[1], side[2]); // side at z0
    facet(a1, b1, e1, side[0], side[1], side[2]); facet(a1, e1, d1, side[0], side[1], side[2]); // side at z1
}

static void buildHouse(void)
{
    tx = HX; ty = padY; tz = HZ; ts = HS;
    const unsigned char *h = hc;
    const float W[3] = {0.96f, 0.98f, 1.0f};         // glossy white (plinth, frames)
    const float *Wc = hbWallCol[h[HC_WALL]];         // your wall colour
    const float *A = hbCol[h[HC_TRIM]];              // trim: stripe, bands, canopy, ramp
    const float *R = hbRoofCol[h[HC_ROOFCOL]];       // your roof (glass) colour
    const int two = h[HC_FLOORS];
    const float top = two ? 4.7f : 2.5f;             // where the walls end and the roof starts
    const float hw = two ? 2.7f : 3.2f, hd = two ? 1.7f : 2.1f; // half width and depth of the top floor

    // Walls: low plinth, boxy rounded body with a thin trim stripe, and a second floor if you want one
    extrude(3.4f, 2.3f, 0.7f, 0, 0.1f, W[0], W[1], W[2], 1, 0);
    extrude(3.2f, 2.1f, 0.55f, 0, 2.5f, Wc[0], Wc[1], Wc[2], 0, 0);
    extrude(3.24f, 2.14f, 0.58f, 2.12f, 2.22f, A[0], A[1], A[2], 0, 0);
    if (two) {
        extrude(3.45f, 2.35f, 0.7f, 2.5f, 2.62f, W[0], W[1], W[2], 1, 1);
        extrude(2.7f, 1.7f, 0.5f, 2.5f, 4.7f, Wc[0], Wc[1], Wc[2], 0, 0);
        extrude(2.74f, 1.74f, 0.52f, 4.32f, 4.42f, A[0], A[1], A[2], 0, 0);
    }

    // The roof: a rounded glass cap (like the picture), a glass dome, peaked, or a plain flat roof
    float rtop = 1.0f; // how far the roof rises above the walls
    switch (h[HC_ROOF]) {
    case 1: {
        hbSlab(hw + 0.3f, hd + 0.3f, 0.9f, top, top + 0.16f, W, 1, 1);
        const float dm[3] = {mix(R[0], 0.6f, 0.2f), mix(R[1], 0.92f, 0.2f), mix(R[2], 1.0f, 0.2f)};
        hbDome(0, top + 0.16f, 0, hw - 0.1f, 1.6f, hd - 0.05f, dm);
        rtop = 1.76f;
        break; }
    case 2:
        hbGable(hw + 0.5f, hd + 0.5f, top, 1.5f, R);
        rtop = 1.64f;
        break;
    case 3:
        hbSlab(hw + 0.3f, hd + 0.3f, 0.9f, top, top + 0.22f, R, 1, 1);
        rtop = 0.22f;
        break;
    default: {
        const float gl[3] = {mix(R[0], 1.0f, 0.3f), mix(R[1], 1.0f, 0.3f), mix(R[2], 1.0f, 0.3f)};
        hbSlab(hw + 0.1f, hd + 0.1f, 0.6f, top, top + 0.14f, W, 1, 1);               // white rim
        hbSlab(hw - 0.05f, hd - 0.05f, 1.0f, top + 0.14f, top + 0.95f, gl, 1, 0);    // the glass cap
        hbSlab(hw - 0.3f, hd - 0.3f, 0.9f, top + 0.95f, top + 1.05f, W, 1, 0);       // white line on top of it
        break; }
    }

    // Glass bubble on the roof
    if (h[HC_BUBBLE]) {
        switch (h[HC_ROOF]) {
        case 1: ball(0, top + 0.16f + 1.6f + 0.15f, 0, 0.5f, 6, 10, 0.45f, 0.9f, 0.4f); break;
        case 2: ball(-(hw + 0.2f), top + 0.14f + 1.5f + 0.2f, 0, 0.45f, 6, 10, 0.45f, 0.9f, 0.4f); break;
        case 3: ball(-1.5f, top + 0.22f, -0.1f, 1.0f, 8, 12, 0.45f, 0.9f, 0.4f); break;
        default: ball(-1.4f, top + 1.0f, -0.1f, 0.8f, 8, 12, 0.45f, 0.9f, 0.4f); break;
        }
    }

    // Chimney (towards the front on the right, away from the tower and the bubble)
    if (h[HC_CHIMNEY]) {
        float cx = hw * 0.5f, cz = hd * 0.35f, cy1;
        switch (h[HC_ROOF]) {
        case 1: {
            float u = cx / (hw - 0.1f), v = cz / (hd - 0.05f), q = 1 - u * u - v * v;
            cy1 = top + 0.16f + 1.6f * sqrtf(q > 0 ? q : 0) + 0.5f;
            break; }
        case 2: cy1 = top + 0.14f + 1.5f + 0.4f; break;
        case 3: cy1 = top + 1.5f; break;
        default: cy1 = top + 1.6f; break;
        }
        box(cx - 0.35f, top, cz - 0.35f, cx + 0.35f, cy1, cz + 0.35f, Wc[0] * 0.85f, Wc[1] * 0.85f, Wc[2] * 0.85f);
        box(cx - 0.45f, cy1, cz - 0.45f, cx + 0.45f, cy1 + 0.16f, cz + 0.45f, A[0], A[1], A[2]);
    }

    // Round tower(s) at the back corners
    {
        float th = top + (0.9f > rtop + 0.4f ? 0.9f : rtop + 0.4f);
        if (h[HC_TOWER] & 1) hbTower(2.5f, th, h[HC_TOWERTOP], W, A);
        if (h[HC_TOWER] & 2) hbTower(-2.5f, th, h[HC_TOWERTOP], W, A);
    }

    // Side ramp up to the roof
    if (h[HC_RAMP]) hbRamp(-5.4f, -3.2f, top + 0.1f, 0.0f, 1.1f, A, W);

    // Front: big glass window, door, tall glass panel
    switch (h[HC_WINDOW]) {
    case 1: // square, four panes
        box(-2.2f, 0.4f, 2.1f, -0.4f, 2.35f, 2.13f, W[0], W[1], W[2]);
        glassRect(-2.1f, 0.5f, -0.5f, 2.25f, 2.15f);
        box(-1.35f, 0.5f, 2.15f, -1.25f, 2.25f, 2.17f, W[0], W[1], W[2]);
        box(-2.1f, 1.33f, 2.15f, -0.5f, 1.43f, 2.17f, W[0], W[1], W[2]);
        break;
    case 2: // arch
        box(-2.1f, 0.35f, 2.1f, -0.5f, 1.5f, 2.13f, W[0], W[1], W[2]);
        oval(-1.3f, 1.5f, 2.12f, 0.8f, 0.95f, 0);
        glassRect(-2.0f, 0.45f, -0.6f, 1.5f, 2.15f);
        oval(-1.3f, 1.5f, 2.14f, 0.7f, 0.85f, 1);
        break;
    case 3: // round
        oval(-1.4f, 1.35f, 2.12f, 1.08f, 0.93f, 0);
        oval(-1.4f, 1.35f, 2.14f, 1.0f, 0.85f, 1);
        break;
    default: // a wall of glass in three panes
        box(-2.2f, 0.3f, 2.1f, -0.4f, 2.4f, 2.13f, W[0], W[1], W[2]);
        glassRect(-2.12f, 0.38f, -0.48f, 2.32f, 2.15f);
        box(-1.62f, 0.38f, 2.15f, -1.54f, 2.32f, 2.17f, W[0], W[1], W[2]);
        box(-1.04f, 0.38f, 2.15f, -0.96f, 2.32f, 2.17f, W[0], W[1], W[2]);
        box(-2.12f, 1.78f, 2.15f, -0.48f, 1.86f, 2.17f, W[0], W[1], W[2]);
        break;
    }
    if (h[HC_DOOR] == 1) { // a coloured door with a round glass window and a canopy
        box(0.0f, 0, 2.1f, 1.3f, 2.1f, 2.14f, A[0], A[1], A[2]);
        oval(0.65f, 1.5f, 2.15f, 0.38f, 0.38f, 0);
        oval(0.65f, 1.5f, 2.17f, 0.3f, 0.3f, 1);
        ball(1.05f, 0.95f, 2.2f, 0.08f, 4, 6, W[0], W[1], W[2]);
        box(-0.15f, 2.12f, 2.1f, 1.45f, 2.28f, 2.85f, A[0], A[1], A[2]);
    } else { // an arched glass door
        box(0.0f, 0, 2.1f, 1.3f, 1.5f, 2.14f, W[0], W[1], W[2]);
        oval(0.65f, 1.5f, 2.13f, 0.65f, 0.65f, 0);
        glassRect(0.08f, 0.02f, 1.22f, 1.5f, 2.16f);
        oval(0.65f, 1.5f, 2.17f, 0.57f, 0.57f, 1);
    }
    box(1.5f, 0.2f, 2.1f, 2.15f, 2.3f, 2.13f, W[0], W[1], W[2]);
    glassRect(1.55f, 0.25f, 2.1f, 2.25f, 2.15f);

    // Two windows on the second floor
    if (two)
        for (int k = 0; k < 2; k++) {
            float wx = k ? 0.95f : -0.95f;
            box(wx - 0.55f, 3.1f, 1.7f, wx + 0.55f, 4.0f, 1.73f, W[0], W[1], W[2]);
            glassRect(wx - 0.47f, 3.18f, wx + 0.47f, 3.92f, 1.75f);
        }

    // Little pond with a glass ball, and a stone path to the door
    for (int k = 0; k < 6; k++)
        stone(0.65f + ((k & 1) ? 0.12f : -0.12f), 2.8f + k * 0.92f, 0.62f, 0.36f, (k & 1) ? 0.72f : 0.80f);

    // Yard: fence round the front (with a gap for the path), bubble lamps, flower beds (the old garden rows are gone)
    if (h[HC_FENCE]) {
        hbFenceRun(-6.4f, 7.9f, -0.55f, 7.9f, W, A);
        hbFenceRun(1.85f, 7.9f, 6.4f, 7.9f, W, A);
        hbFenceRun(-6.4f, 7.9f, -6.4f, -1.0f, W, A);
        hbFenceRun(6.4f, 7.9f, 6.4f, -1.0f, W, A);
    }
    if (h[HC_LAMPS]) {
        hbLamp(-0.7f, 5.0f, W);
        hbLamp(2.0f, 5.0f, W);
    }
    if (h[HC_FLOWERS]) {
        hbFlowerBed(-2.15f, -0.5f, 2.45f, 5);
        hbFlowerBed(1.6f, 2.2f, 2.45f, 2);
    }
}

// Redo the house in its own place in the buffer (the House Builder does this every time you change something)
static void rebuildHouse(void)
{
    int save = count;
    count = propsStart;
    addLimit = propsStart + HOUSEV; // (nothing may spill into the beach that comes after the house)
    buildHouse();
    addLimit = 0x7fffffff;
    count -= (count - propsStart) % 3;
    houseCount = count - propsStart;
    count = save;
    GSPGPU_FlushDataCache(vbo + propsStart, houseCount * sizeof(Vertex));
}

// ---- Wallpapers: four flat panels with the whole picture on each ----
// If your wallpapers ever show upside down, change this 0 to a 1.
#define WP_FLIPV 0
// A panel: a = its bottom-left corner as you see it from inside the room, eu = along the bottom to the right, ev = up the left side.
// The picture's corners go into the "colour" slots as texture coordinates (u, v, 0).
static void wpPanel(Vertex *o, const float *a, const float *eu, const float *ev)
{
    static const int tri[6] = {0, 1, 2, 0, 2, 3};
    static const float cu[4] = {0, 1, 1, 0}, cv[4] = {0, 0, 1, 1};
    for (int t = 0; t < 6; t++) {
        int c = tri[t];
        for (int k = 0; k < 3; k++) o[t].pos[k] = a[k] + eu[k] * cu[c] + ev[k] * cv[c];
        o[t].color[0] = cu[c];
        o[t].color[1] = WP_FLIPV ? 1.0f - cv[c] : cv[c];
        o[t].color[2] = 0;
    }
}

static void wpRoom(void)
{
    if (styleWall < 6 && styleFloor < 6) return;
    Vertex *o = vbo + intStart + INTV - WPV;
    const float h = ROOM_CEIL;
    const float up[3] = {0, h, 0};
    { const float a[3] = {-6.0f, 0, -7.0f}, eu[3] = {12, 0, 0};  wpPanel(o, a, eu, up); }       // back wall
    { const float a[3] = {-6.0f, 0, 3.0f}, eu[3] = {0, 0, -10};  wpPanel(o + 6, a, eu, up); }   // left wall
    { const float a[3] = {6.0f, 0, -7.0f}, eu[3] = {0, 0, 10};   wpPanel(o + 12, a, eu, up); }  // right wall
    { const float a[3] = {-6.0f, 0, 3.0f}, eu[3] = {12, 0, 0}, ev[3] = {0, 0, -10}; wpPanel(o + 18, a, eu, ev); } // floor (the picture's top edge is the back)
    { const float a[3] = {-6.0f, HOME_UP, -7.0f}, eu[3] = {12, 0, 0};  wpPanel(o + 24, a, eu, up); }   // second floor: back wall
    { const float a[3] = {-6.0f, HOME_UP, 3.0f}, eu[3] = {0, 0, -10};  wpPanel(o + 30, a, eu, up); }   // left wall
    { const float a[3] = {6.0f, HOME_UP, -7.0f}, eu[3] = {0, 0, 10};   wpPanel(o + 36, a, eu, up); }   // right wall
}

// The floating lift pad in your house: a white disc just over the floor with a glowing ring and a few bubbles
static void homeLiftPad(void)
{
    const float W[3] = {0.97f, 0.99f, 1.0f};
    pondDisc(HLIFT_X, 0.012f, HLIFT_Z, HLIFT_R + 0.3f, 1, 0);                                       // pale glow on the floor under it
    tube(HLIFT_X, 0.10f, 0.20f, HLIFT_Z, HLIFT_R, HLIFT_R, 20, W[0], W[1], W[2]);                  // the pad itself
    tube(HLIFT_X, 0.20f, 0.23f, HLIFT_Z, HLIFT_R - 0.12f, HLIFT_R - 0.12f, 20, 0.15f, 0.58f, 0.97f); // blue ring on top
    tube(HLIFT_X, 0.23f, 0.26f, HLIFT_Z, HLIFT_R - 0.38f, HLIFT_R - 0.38f, 16, 0.50f, 0.90f, 0.35f); // green ring inside it
    for (int i = 0; i < 3; i++) {
        float a = i * 2.1f;
        ball(HLIFT_X + sinf(a) * 0.55f, 0.9f + i * 0.45f, HLIFT_Z + cosf(a) * 0.55f, 0.12f + 0.03f * (i & 1), 3, 5, 0.75f, 0.95f, 1.0f);
    }
}

// ---- Inside the house: an open "dollhouse" room so the camera can see in --
static int homeFrontStart, homeFrontCount, mallFrontStart, mallFrontCount; // front walls, drawn only in first person
static void frontQuad(float x0, float y0, float x1, float y1, float z, float r, float g, float b) // a flat piece facing into the room
{
    add(x0, y0, z, r, g, b); add(x1, y0, z, r, g, b); add(x1, y1, z, r, g, b);
    add(x0, y0, z, r, g, b); add(x1, y1, z, r, g, b); add(x0, y1, z, r, g, b);
}
static void frontDoor(float z, float hw, float top) // a white frame with two blue glass doors, on a front wall
{
    frontQuad(-hw - 0.16f, 0, hw + 0.16f, top + 0.16f, z - 0.004f, 0.97f, 0.99f, 1.0f);
    for (int s = -1; s <= 1; s += 2) {
        float x0 = s < 0 ? -hw : 0.05f, x1 = s < 0 ? -0.05f : hw;
        frontQuad(x0, 0.05f, x1, top * 0.5f, z - 0.008f, 0.22f, 0.66f, 0.96f);
        frontQuad(x0, top * 0.5f, x1, top, z - 0.008f, 0.42f, 0.80f, 1.0f);
        frontQuad(s * 0.18f - 0.04f, top * 0.34f, s * 0.18f + 0.04f, top * 0.52f, z - 0.012f, 1.0f, 1.0f, 1.0f); // handle
    }
}

static void buildInterior(void)
{
    tx = 0; ty = 0; tz = 0; ts = 1;
    const float B[3] = {0.15f, 0.58f, 0.97f};
    const float W[3] = {0.97f, 0.99f, 1.0f};
    const float *L = styleCol(wallCols, styleWall);
    const float *FL = styleCol(floorCols, styleFloor);
    const float *CE = ceilCols[styleCeil];
    const float e = 0.01f; // with a wallpaper the plain wood sits this far behind it

    box(-6.4f, -0.3f, -7.4f, 6.4f, styleFloor >= 6 ? -e : 0, 3.0f, FL[0], FL[1], FL[2]);                        // floor
    box(-6.4f, 0, -7.4f, 6.4f, ROOM_CEIL, styleWall >= 6 ? -7.0f - e : -7.0f, L[0], L[1], L[2]);               // back wall
    box(-6.4f, 0, -7.4f, styleWall >= 6 ? -6.0f - e : -6.0f, ROOM_CEIL, 3.0f, L[0], L[1], L[2]);               // left wall
    box(styleWall >= 6 ? 6.0f + e : 6.0f, 0, -7.4f, 6.4f, ROOM_CEIL, 3.0f, L[0], L[1], L[2]);                  // right wall
    // the ceiling of the ground floor is the floor of the second floor, with an opening for the lift
    box(-6.4f, ROOM_CEIL, -7.4f, HHOLE_X0, ROOM_CEIL + 0.2f, 3.0f, CE[0], CE[1], CE[2]);
    box(HHOLE_X1, ROOM_CEIL, -7.4f, 6.4f, ROOM_CEIL + 0.2f, 3.0f, CE[0], CE[1], CE[2]);
    box(HHOLE_X0, ROOM_CEIL, HHOLE_Z1, HHOLE_X1, ROOM_CEIL + 0.2f, 3.0f, CE[0], CE[1], CE[2]);
    box(HHOLE_X0, ROOM_CEIL, -7.4f, HHOLE_X1, ROOM_CEIL + 0.2f, HHOLE_Z0, CE[0], CE[1], CE[2]);
    box(-6.4f, ROOM_CEIL + 0.2f, -7.4f, HHOLE_X0, HOME_UP, 3.0f, FL[0], FL[1], FL[2]);              // (the floor you walk on upstairs)
    box(HHOLE_X1, ROOM_CEIL + 0.2f, -7.4f, 6.4f, HOME_UP, 3.0f, FL[0], FL[1], FL[2]);
    box(HHOLE_X0, ROOM_CEIL + 0.2f, HHOLE_Z1, HHOLE_X1, HOME_UP, 3.0f, FL[0], FL[1], FL[2]);
    box(HHOLE_X0, ROOM_CEIL + 0.2f, -7.4f, HHOLE_X1, HOME_UP, HHOLE_Z0, FL[0], FL[1], FL[2]);
    wpRoom();

    // The Frutiger Aero room (room.h): the green ceiling and its bubble lamps (the built-in desks, chairs, cabinets, door and pillars were removed)
    for (int q = 0; q < ROOM_NT; q++) {
        const RTri *t = &roomT[q];
        for (int c = 0; c < 3; c++) {
            const float *v = roomV[t->v[c]];
            float nx = t->n[c * 3] / 127.0f, ny = t->n[c * 3 + 1] / 127.0f, nz = t->n[c * 3 + 2] / 127.0f;
            float col[3];
            glossy(nx, ny, nz, t->r / 255.0f, t->g / 255.0f, t->b / 255.0f, col);
            add(v[0], v[1], v[2], col[0], col[1], col[2]);
        }
    }

    // Blue doormat where you leave
    box(-1.8f, 0, 1.6f, 1.8f, 0.05f, 3.0f, B[0], B[1], B[2]);

    // The lift up to the second floor: the same pad sits at the same spot on both floors
    homeLiftPad();

    // The second floor: the same room one storey up. It is empty; it only has the lift pad and two bubble lamps.
    const float U = HOME_UP;
    box(-6.4f, U, -7.4f, 6.4f, U + ROOM_CEIL, styleWall >= 6 ? -7.0f - e : -7.0f, L[0], L[1], L[2]);                     // back wall
    box(-6.4f, U, -7.4f, styleWall >= 6 ? -6.0f - e : -6.0f, U + ROOM_CEIL, 3.0f, L[0], L[1], L[2]);                     // left wall
    box(styleWall >= 6 ? 6.0f + e : 6.0f, U, -7.4f, 6.4f, U + ROOM_CEIL, 3.0f, L[0], L[1], L[2]);                        // right wall
    box(-6.4f, U + ROOM_CEIL, -7.4f, 6.4f, U + ROOM_CEIL + 0.3f, 3.0f, CE[0], CE[1], CE[2]);                             // ceiling
    box(HHOLE_X0 - 0.12f, U, HHOLE_Z0, HHOLE_X0, U + 0.1f, HHOLE_Z1 + 0.12f, B[0], B[1], B[2]);                          // blue edge round the opening
    box(HHOLE_X0 - 0.12f, U, HHOLE_Z1, HLIFT_X - HLIFT_BR, U + 0.1f, HHOLE_Z1 + 0.12f, B[0], B[1], B[2]);                // (a gap where the bridge comes in)
    box(HLIFT_X + HLIFT_BR, U, HHOLE_Z1, HHOLE_X1, U + 0.1f, HHOLE_Z1 + 0.12f, B[0], B[1], B[2]);
    box(HHOLE_X1, U, HHOLE_Z0, HHOLE_X1 + 0.12f, U + 0.1f, HHOLE_Z1 + 0.12f, B[0], B[1], B[2]);
    box(-2.2f, U, -1.0f, 2.2f, U + 0.04f, -0.9f, B[0], B[1], B[2]);                                                       // a blue stripe along the floor
    for (int i = 0; i < 2; i++) { // two bubble lamps hanging from the ceiling
        float lx = i ? 2.0f : -3.0f, lz = -2.0f;
        tube(lx, U + ROOM_CEIL - 1.3f, U + ROOM_CEIL, lz, 0.04f, 0.04f, 6, 0.97f, 0.99f, 1.0f);
        ball(lx, U + ROOM_CEIL - 1.5f, lz, 0.45f, 4, 7, i ? 0.50f : 0.40f, i ? 0.92f : 0.80f, i ? 0.45f : 1.0f);
    }
    ty = U;
    homeLiftPad();
    box(HLIFT_X - HLIFT_BR, -0.3f, HLIFT_Z + 0.8f, HLIFT_X + HLIFT_BR, 0.0f, HHOLE_Z1, W[0], W[1], W[2]); // the bridge from the pad to the floor
    ty = 0;

    // The front wall with the door (this must stay the last thing built here)
    homeFrontStart = count;
    frontQuad(-6.4f, 0, 6.4f, HOME_UP, 3.0f, L[0] * 0.93f, L[1] * 0.93f, L[2] * 0.93f);
    frontQuad(-6.4f, U, 6.4f, U + ROOM_CEIL, 3.0f, L[0] * 0.93f, L[1] * 0.93f, L[2] * 0.93f);
    frontDoor(3.0f, 1.6f, 3.4f);
    homeFrontCount = count - homeFrontStart;
}


// ---- Bubble Beach: building it ---------------------------------------------------------
static float bhash(int n0) { unsigned int n = (unsigned int)n0; n = (n << 13) ^ n; return (float)((int)((n * (n * n * 15731u + 789221u) + 1376312589u) & 0x7fffffffu)) / 2147483647.0f; } // (unsigned maths: same numbers, but no undefined overflow)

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

// ---- The waterfall: a sheet that follows the front of the cliff down into the pool ----
static int fallStart;
static float fX[(FALL_NX + 1) * (FALL_NY + 1)], fY[(FALL_NX + 1) * (FALL_NY + 1)], fZ[(FALL_NX + 1) * (FALL_NY + 1)];
static void fallShape(void)
{
    const float zTop = CLIFF_CZ - 6.0f, zEnd = -POOL_HD + 0.6f; // from the top of the cliff to just inside the water
    for (int j = 0; j <= FALL_NY; j++) {
        float t = (float)j / FALL_NY, tz = 1.0f - (1.0f - t) * (1.0f - t); // more rows near the bottom, where it is steepest
        float z = zTop + (zEnd - zTop) * tz;
        for (int i = 0; i <= FALL_NX; i++) {
            int v = j * (FALL_NX + 1) + i;
            float x = FALL_W * (2.0f * i / FALL_NX - 1.0f) * (1.0f + 0.3f * t); // it fans out a little as it falls
            float y = cliffH(x, z) + 0.14f;
            if (z > CLIFF_CZ + CLIFF_RZ - 0.3f && y < RIM_Y + 0.1f) y = RIM_Y + 0.1f;  // over the white edge of the pool
            if (j == FALL_NY) y = WATER_Y + 0.07f;                                      // and down into the water
            fX[v] = x; fY[v] = y; fZ[v] = z + 0.45f * smooth01(t * 3.0f); // it leaves the wall a little so it never sinks into the rock
        }
    }
}
// Shimmering streaks that run down, white at the edges and a mist of foam at the bottom
static void fallUpdate(float T)
{
    Vertex *o = vbo + fallStart;
    static float c[(FALL_NX + 1) * (FALL_NY + 1)][3];
    for (int j = 0; j <= FALL_NY; j++)
        for (int i = 0; i <= FALL_NX; i++) {
            int v = j * (FALL_NX + 1) + i;
            float x = fX[v], y = fY[v], t = (float)j / FALL_NY;
            float f = 0.5f + 0.5f * wsin(x * 2.6f + 0.8f * wsin(x * 1.7f + 1.0f) + 2.0f);
            float g = 0.5f + 0.5f * wsin(y * 1.3f - T * 6.0f + x * 2.1f + 3.0f);
            float w = clamp01(f * 0.55f + g * 0.65f - 0.30f);
            float edge = smooth01((fabsf((float)i / FALL_NX - 0.5f) * 2.0f - 0.55f) / 0.45f);
            float base = smooth01((t - 0.86f) / 0.14f);
            w = clamp01(w + edge * 0.5f + base * 0.8f);
            c[v][0] = mix(0.45f, 1.0f, w); c[v][1] = mix(0.85f, 1.0f, w); c[v][2] = 1.0f;
        }
    for (int j = 0; j < FALL_NY; j++)
        for (int i = 0; i < FALL_NX; i++) {
            int v00 = j * (FALL_NX + 1) + i, v10 = v00 + 1, v01 = v00 + FALL_NX + 1, v11 = v01 + 1;
            int q[6] = {v00, v10, v11, v00, v11, v01};
            for (int n = 0; n < 6; n++) {
                int v = q[n];
                o->pos[0] = BEACH_X + fX[v]; o->pos[1] = BEACH_Y + fY[v] + 0.0f; o->pos[2] = BEACH_Z + fZ[v];
                o->color[0] = c[v][0]; o->color[1] = c[v][1]; o->color[2] = c[v][2];
                o++;
            }
        }
    GSPGPU_FlushDataCache(vbo + fallStart, FALL_VERTS * sizeof(Vertex));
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
        {   // white foam where the waterfall lands
            float fx = x / (FALL_W + 2.0f), fz = (z + POOL_HD - 0.8f) / 2.8f, fd = fx * fx + fz * fz;
            if (fd < 1.0f) foam += (1.0f - fd) * (0.55f + 0.30f * wsin(x * 3.3f + z * 2.7f + T * 3.0f));
        }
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
    fallUpdate(T);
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

// The leafy puffs from the fountain court (pzCloud: bumpy clumps with little pointed leaves and flowers), defined further down
static void pzCloud(const float *c, float rx, float ry, int n, float puff, int flowers, const float *G, int seed);

// A fluffy tropical bush: one big cloud of leafy clumps with a smaller cloud on each side, sprinkled with flowers
static void fluffyBush(float x, float y, float z, float r, int seed)
{
    float g = 0.92f + 0.16f * bhash(seed * 3 + 7), a = 6.2832f * bhash(seed * 11 + 5);
    const float G[3] = {0.24f * g, 0.70f * g, 0.16f * g}; // a bright, juicy tropical green
    const float mid[3] = {x, y + 0.15f * r, z};
    pzCloud(mid, 1.15f * r, 1.0f * r, 19, 0.49f * r, 4, G, seed + 300);
    for (int m = -1; m <= 1; m += 2) {
        float aa = a + (m > 0 ? 0 : 3.1416f) + (bhash(seed * 7 + m + 2) - 0.5f) * 0.9f;
        const float side[3] = {x + cosf(aa) * 0.95f * r, y - 0.2f * r, z + sinf(aa) * 0.95f * r};
        pzCloud(side, 0.70f * r, 0.62f * r, 6, 0.38f * r, 1, G, seed + 340 + m);
    }
}

// The grassy cliff: green on top, grey rock where it is steep
static void buildCliff(void)
{
    const int NXC = 56, NZC = 44;
    const float x0 = -CLIFF_RX - 0.2f, x1 = CLIFF_RX + 0.2f, z0 = CLIFF_CZ - CLIFF_RZ - 0.2f, z1 = CLIFF_CZ + CLIFF_RZ + 0.2f;
    static float hh[57][45], cc[57][45][3];
    for (int i = 0; i <= NXC; i++)
        for (int j = 0; j <= NZC; j++) {
            float x = x0 + (x1 - x0) * i / NXC, z = z0 + (z1 - z0) * j / NZC;
            float h = cliffH(x, z), e = 0.3f;
            float dx = (cliffH(x + e, z) - cliffH(x - e, z)) / (2 * e), dz = (cliffH(x, z + e) - cliffH(x, z - e)) / (2 * e);
            float l = sqrtf(dx * dx + 1 + dz * dz), nx = -dx / l, ny = 1 / l, nz = -dz / l;
            float n1 = 0.5f + 0.5f * sinf(x * 1.7f + z * 1.3f) * sinf(z * 2.1f - x * 0.9f);
            float rock = smooth01((1.0f - ny - 0.48f) / 0.20f); // bare rock only where it is really steep
            float band = 0.5f + 0.5f * sinf(h * 2.6f + n1 * 1.5f + x * 0.35f); // layers in the rock
            float gr[3] = {0.18f + 0.14f * n1, 0.66f + 0.16f * n1, 0.10f + 0.06f * n1};
            float rk[3] = {0.60f + 0.12f * band, 0.57f + 0.10f * band, 0.54f + 0.08f * band};
            float r = mix(gr[0], rk[0], rock), g = mix(gr[1], rk[1], rock), b = mix(gr[2], rk[2], rock);
            float wet = (1.0f - smooth01(fabsf(x) / (FALL_W + 1.2f))) * smooth01((z - (CLIFF_CZ - 7.0f)) / 3.0f) * rock; // dark wet rock by the water
            r *= 1.0f - 0.22f * wet; g *= 1.0f - 0.14f * wet; b *= 1.0f - 0.05f * wet;
            float sa = 1.0f - smooth01(h / 0.7f); // at the foot it fades into the sand
            r = mix(r, 0.93f, sa * 0.6f); g = mix(g, 0.90f, sa * 0.6f); b = mix(b, 0.76f, sa * 0.6f);
            glossy(nx, ny, nz, r, g, b, cc[i][j]);
            hh[i][j] = h;
        }
    for (int i = 0; i < NXC; i++)
        for (int j = 0; j < NZC; j++) {
            if (hh[i][j] + hh[i + 1][j] + hh[i][j + 1] + hh[i + 1][j + 1] < 0.02f) continue;
            float x[2] = {x0 + (x1 - x0) * i / NXC, x0 + (x1 - x0) * (i + 1) / NXC};
            float z[2] = {z0 + (z1 - z0) * j / NZC, z0 + (z1 - z0) * (j + 1) / NZC};
#define CV(a, b) addT(x[a], hh[i + a][j + b] + SAND_Y - 0.02f, z[b], cc[i + a][j + b][0], cc[i + a][j + b][1], cc[i + a][j + b][2])
            CV(0, 0); CV(0, 1); CV(1, 1);
            CV(0, 0); CV(1, 1); CV(1, 0);
#undef CV
        }
    // fluffy bushes up on the top
    static const float tb[7][3] = {{-8.0f, -28.0f, 1.8f}, {7.0f, -29.0f, 2.0f}, {-11.5f, -23.0f, 1.5f}, {11.0f, -24.0f, 1.7f}, {2.0f, -31.0f, 1.5f}, {-3.5f, -30.0f, 1.3f}, {-9.0f, -17.5f, 1.3f}};
    for (int k = 0; k < 7; k++)
        fluffyBush(tb[k][0], cliffH(tb[k][0], tb[k][1]) + SAND_Y + tb[k][2] * 0.45f, tb[k][1], tb[k][2], k + 20);
}

static void buildFall(void)
{
    fallShape();
    fallStart = count;
    for (int k = 0; k < FALL_VERTS; k++) add(0, 0, 0, 0, 0, 0); // filled in by fallUpdate()
}

// ---- The Broken Globe: a see-through glass ball with a jagged hole, water inside, and a column of water pouring down into a pool ----
static float glAx[3], glU[3], glV[3];
static void glBiteInit(void) // the hole is a jagged cap looking up, right and towards you
{
    float l = sqrtf(0.30f * 0.30f + 0.55f * 0.55f + 0.78f * 0.78f);
    glAx[0] = 0.30f / l; glAx[1] = 0.55f / l; glAx[2] = 0.78f / l;
    glU[0] = -glAx[1]; glU[1] = glAx[0]; glU[2] = 0; // any two directions across the cap
    float ul = sqrtf(glU[0] * glU[0] + glU[1] * glU[1]);
    glU[0] /= ul; glU[1] /= ul;
    glV[0] = glAx[1] * glU[2] - glAx[2] * glU[1];
    glV[1] = glAx[2] * glU[0] - glAx[0] * glU[2];
    glV[2] = glAx[0] * glU[1] - glAx[1] * glU[0];
}
static float glBite(float a, float t) // above 0 = this bit of glass is broken away; just below 0 = the broken edge
{
    float dx = sinf(a) * cosf(t), dy = cosf(a), dz = sinf(a) * sinf(t);
    float dot = dx * glAx[0] + dy * glAx[1] + dz * glAx[2];
    float phi = atan2f(dx * glV[0] + dy * glV[1] + dz * glV[2], dx * glU[0] + dy * glU[1] + dz * glU[2]);
    float th = 1.02f + 0.16f * sinf(2.0f * phi + 0.6f) + 0.20f * (2.0f * fabsf(sinf(2.5f * phi + 1.0f)) - 1.0f) * 1.0f
             + 0.12f * (2.0f * fabsf(sinf(4.0f * phi + 0.3f)) - 1.0f) + 0.06f * (2.0f * fabsf(sinf(9.0f * phi)) - 1.0f);
    return dot - cosf(th);
}
static void glShellV(float a, float t, int rim)
{
    float nx = sinf(a) * cosf(t), ny = cosf(a), nz = sinf(a) * sinf(t);
    float k = clamp01(0.45f + 0.38f * ny - 0.30f * nx + 0.12f * nz);
    k *= k;
    float r, g, b;
    if (rim) { r = 0.80f; g = 0.90f; b = 1.0f; }
    else { r = mix(0.04f, 0.38f, k); g = mix(0.22f, 0.80f, k); b = mix(0.66f, 1.0f, k); }
    addT(nx * GL_R, GL_CY + ny * GL_R, nz * GL_R, r, g, b);
}
// A thin dark-blue ribbon of the grid on the glass, from (a0, t0) to (a1, t1), half a width of da (polar) and dt (around)
static void glRibbon(float a0, float t0, float a1, float t1, float da, float dt)
{
    const float R = GL_R * 1.012f;
    float p[4][3], n[4][3];
    float aa[4] = {a0 - da, a0 + da, a1 - da, a1 + da}, tt[4] = {t0 - dt, t0 + dt, t1 - dt, t1 + dt};
    for (int k = 0; k < 4; k++) {
        n[k][0] = sinf(aa[k]) * cosf(tt[k]); n[k][1] = cosf(aa[k]); n[k][2] = sinf(aa[k]) * sinf(tt[k]);
        p[k][0] = n[k][0] * R; p[k][1] = GL_CY + n[k][1] * R; p[k][2] = n[k][2] * R;
    }
    int q[6] = {0, 1, 3, 0, 3, 2};
    {   // wound like the glass: the face normal points into the ball
        float ux = p[1][0] - p[0][0], uy = p[1][1] - p[0][1], uz = p[1][2] - p[0][2];
        float vx = p[3][0] - p[0][0], vy = p[3][1] - p[0][1], vz = p[3][2] - p[0][2];
        float nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
        if (nx * n[0][0] + ny * n[0][1] + nz * n[0][2] > 0) { q[1] = 3; q[2] = 1; q[4] = 2; q[5] = 3; }
    }
    for (int k = 0; k < 6; k++) {
        float col[3];
        col[0] = 0.80f; col[1] = 0.89f; col[2] = 0.97f; (void)n;
        addT(p[q[k]][0], p[q[k]][1], p[q[k]][2], col[0], col[1], col[2]);
    }
}

// The water column: its corners are kept so the colours can run down it every frame
static float gcX[(GL_SEG + 1) * (GL_ROWS + 1)], gcY[(GL_SEG + 1) * (GL_ROWS + 1)], gcZ[(GL_SEG + 1) * (GL_ROWS + 1)];
static float gcA[(GL_SEG + 1) * (GL_ROWS + 1)], gcNx[(GL_SEG + 1) * (GL_ROWS + 1)], gcNz[(GL_SEG + 1) * (GL_ROWS + 1)];
static void globeUpdate(float T) // glassy water: soft streaks of light running down it, white foam where it lands
{
    Vertex *o = vbo + globeColStart;
    static float c[(GL_SEG + 1) * (GL_ROWS + 1)][3];
    for (int j = 0; j <= GL_ROWS; j++)
        for (int i = 0; i <= GL_SEG; i++) {
            int v = j * (GL_SEG + 1) + i;
            float a = gcA[v], t = (float)j / GL_ROWS;
            float f = 0.5f + 0.5f * wsin(a * 3.0f + 0.8f * wsin(a * 5.0f + 1.0f) + 2.0f);
            float g = 0.5f + 0.5f * wsin(gcY[v] * 0.35f - T * 3.0f + a * 9.0f);
            float w = clamp01(f * 0.40f + g * 0.55f - 0.34f) * 0.80f;           // white foam streaks running down
            w = clamp01(w + smooth01((t - 0.86f) / 0.14f) * 0.7f);               // thick foam where it lands
            float cs = 0.5f + 0.5f * wsin(gcY[v] * 0.9f - T * 2.2f + a * 4.0f);  // shimmering light inside the water (caustics)
            float nx = gcNx[v], nz = gcNz[v];
            float d = clamp01(-0.45f * nx + 0.6f * nz);
            float h = clamp01(-0.35f * nx + 0.85f * nz);
            float h2 = h * h, h4 = h2 * h2, h8 = h4 * h4, spec = h8 * h8 * 0.95f; // a narrow glassy highlight
            float edge = 1.0f - clamp01(nz < 0 ? -nz : nz);
            float fres = edge * edge * edge;                                      // edges of the water look lighter and thicker
            float k = 0.82f + 0.28f * d;
            c[v][0] = clamp01(mix(0.06f, 0.92f, w) * k + 0.05f * cs + spec + fres * 0.45f);
            c[v][1] = clamp01(mix(0.58f, 0.99f, w) * k + 0.14f * cs + spec + fres * 0.50f); // aqua, leaning a little green in the light
            c[v][2] = clamp01(mix(0.97f, 1.00f, w) * (0.92f + 0.08f * k) + spec + fres * 0.30f);
        }
    for (int j = 0; j < GL_ROWS; j++)
        for (int i = 0; i < GL_SEG; i++) {
            int v00 = j * (GL_SEG + 1) + i, v10 = v00 + 1, v01 = v00 + GL_SEG + 1, v11 = v01 + 1;
            int q[6] = {v00, v11, v10, v00, v01, v11}; // (wound like the glass, so the far half and the near half can be drawn one after the other)
            for (int n = 0; n < 6; n++) {
                int v = q[n];
                o->pos[0] = GLOBE_X + gcX[v]; o->pos[1] = globeY + gcY[v]; o->pos[2] = GLOBE_Z + gcZ[v];
                o->color[0] = c[v][0]; o->color[1] = c[v][1]; o->color[2] = c[v][2];
                o++;
            }
        }
    GSPGPU_FlushDataCache(vbo + globeColStart, GL_SEG * GL_ROWS * 6 * sizeof(Vertex));
}

// Where fish i and bubble k float above the pond (slow loops, like the fish over the beach)
static void globeFishAt(int i, float t, float *x, float *y, float *z, float *yaw, float *s)
{
    float dir = (i & 1) ? 1.0f : -1.0f, sp = 0.24f + 0.04f * (i % 3);
    float th = t * sp * dir + i * 1.7f, R1, R2, cx;
    if (i < 4) {   // low loops over the pond
        R1 = 5.5f + 1.2f * i; R2 = 0.75f * R1; cx = GLOBE_X + GL_COLX;
        *y = globeY + 1.8f + (i % 3) * 1.1f + 0.4f * sinf(t * 0.9f + i);
    } else {       // big lazy loops high round the whole globe, like the fish over the beach (wide enough to stay clear of the glass and the water)
        int n = i - 4;
        sp = 0.17f + 0.03f * (n % 3); th = t * sp * dir + i * 1.7f;
        R1 = 13.0f + 1.6f * n; R2 = 0.75f * R1; cx = GLOBE_X + 4.4f;
        *y = globeY + 5.5f + n * 2.6f + 0.5f * sinf(t * 0.9f + i);
    }
    *x = cx + cosf(th) * R1;
    *z = GLOBE_Z + sinf(th) * R2;
    float vx = -sinf(th) * R1 * dir, vz = cosf(th) * R2 * dir;
    *yaw = atan2f(vx, vz) + 0.15f * sinf(t * 6.0f + i * 1.3f);
    *s = 0.95f + 0.15f * (i % 4) + (i >= 4 ? 0.25f : 0.0f);
}
static void globeBubbleAt(int k, float t, float *x, float *y, float *z, float *rad)
{
    float dir = (k & 1) ? 1.0f : -1.0f;
    if (k < 7) {   // little bubbles bobbing over the pond
        float th = t * 0.12f * dir + k * 0.9f, r = 4.2f + 0.7f * k;
        *x = GLOBE_X + GL_COLX + cosf(th) * r;
        *z = GLOBE_Z + sinf(th) * r * 0.8f;
        *y = globeY + 0.9f + (k % 4) * 0.8f + 0.25f * sinf(t * 1.1f + k);
        *rad = 0.30f + 0.10f * (k % 4);
    } else {       // bubbles that drift slowly up round the globe, grow in at the bottom and fade away at the top
        int n = k - 7;
        float top = 22.0f, h = fmodf(t * (0.55f + 0.08f * (n % 3)) + n * 2.6f, top);
        float th = t * 0.10f * dir + k * 0.9f, r = 11.0f + 2.0f * sinf(k * 2.1f);
        *x = GLOBE_X + 3.0f + cosf(th) * r + 0.5f * sinf(t * 0.8f + k);
        *z = GLOBE_Z + sinf(th) * r * 0.8f + 0.5f * cosf(t * 0.7f + k);
        *y = globeY + 0.8f + h;
        float fade = smooth01(h / 2.0f) * smooth01((top - h) / 3.0f);
        *rad = (0.38f + 0.14f * (k % 4)) * fade + 0.001f;
    }
}

static void glPondCol(float x, float z, float *c)
{
    float d = sqrtf(x * x + z * z), r = d / GL_POOL_R;
    float sh = smooth01((r - 0.15f) / 0.85f);                              // deep in the middle, shallow near the edge
    float cr = mix(0.03f, 0.30f, sh), cg = mix(0.38f, 0.90f, sh), cb = mix(0.80f, 0.96f, sh);
    float sg = smooth01((r - 0.78f) / 0.22f);                              // the shallows turn aqua-green
    cr = mix(cr, 0.38f, sg); cg = mix(cg, 0.96f, sg); cb = mix(cb, 0.88f, sg);
    float c1 = sinf(x * 1.3f + 1.5f * sinf(z * 1.1f)), c2 = sinf(z * 1.5f - x * 0.9f + 1.0f);
    float ca = 1.0f - fabsf(c1 * c2);                                      // light nets dancing on the bottom
    ca *= ca; ca *= ca; ca *= ca;
    float rip = 0.5f + 0.5f * cosf(d * 3.4f);                              // ripples spreading out from the splash
    float rm = (1.0f - smooth01((d - 3.0f) / 5.0f)) * smooth01((d - 2.0f) / 1.5f);
    float fa = atan2f(z, x);
    float foam = clamp01(1.0f - fabsf(d - 4.2f) / 1.9f) * (0.55f + 0.45f * sinf(fa * 7.0f + d * 3.0f)); // white foam in a ring where the water lands
    float sky = r * r * r * 0.14f;                                         // a little sky reflected towards the far edge
    float w = clamp01(foam * 1.2f + ca * 0.40f + rip * rm * 0.22f + sky);
    c[0] = clamp01(mix(cr, 0.97f, w)); c[1] = clamp01(mix(cg, 0.99f, w)); c[2] = clamp01(mix(cb, 1.0f, w));
}
static void buildGlobe(void)
{
    glBiteInit();
    tx = GLOBE_X; ty = globeY; tz = GLOBE_Z; ts = 1;
    int start = count;
    // 1. the glass ball, with the broken part left out and a white edge along the break
    globeShellStart = count;
    for (int i = 0; i < GL_SH_R; i++)
        for (int j = 0; j < GL_SH_C; j++) {
            float am = (float)M_PI * (i + 0.5f) / GL_SH_R, tm = 2.0f * (float)M_PI * (j + 0.5f) / GL_SH_C;
            float b = glBite(am, tm);
            if (b > 0) continue;
            int rim = b > -0.045f;
            float a0 = (float)M_PI * i / GL_SH_R, a1 = (float)M_PI * (i + 1) / GL_SH_R;
            float t0 = 2.0f * (float)M_PI * j / GL_SH_C, t1 = 2.0f * (float)M_PI * (j + 1) / GL_SH_C;
            glShellV(a0, t0, rim); glShellV(a1, t0, rim); glShellV(a1, t1, rim);
            glShellV(a0, t0, rim); glShellV(a1, t1, rim); glShellV(a0, t1, rim);
        }
    // 1b. the inside of the glass seen through the break: dark slate wall (only the part facing the hole), and the bright water inside
    for (int i = 0; i < GL_SH_R; i++)
        for (int j = 0; j < GL_SH_C; j++) {
            float am = (float)M_PI * (i + 0.5f) / GL_SH_R, tm = 2.0f * (float)M_PI * (j + 0.5f) / GL_SH_C;
            if (glBite(am, tm) > 0) continue;
            float mx = sinf(am) * cosf(tm), my = cosf(am), mz = sinf(am) * sinf(tm);
            if (mx * glAx[0] + my * glAx[1] + mz * glAx[2] > 0.25f) continue; // only the far wall
            if (GL_CY + my * GL_R < GL_CY - 1.6f) continue;                  // below the water is hidden anyway
            float a0 = (float)M_PI * i / GL_SH_R, a1 = (float)M_PI * (i + 1) / GL_SH_R;
            float t0 = 2.0f * (float)M_PI * j / GL_SH_C, t1 = 2.0f * (float)M_PI * (j + 1) / GL_SH_C;
            float aa[6] = {a0, a1, a1, a0, a1, a0}, tt[6] = {t0, t0, t1, t0, t1, t1};
            for (int k = 0; k < 6; k++) {
                float nx = sinf(aa[k]) * cosf(tt[k]), ny = cosf(aa[k]), nz = sinf(aa[k]) * sinf(tt[k]);
                float sh = 0.80f + 0.20f * clamp01(0.5f - 0.5f * ny);
                addT(nx * GL_R * 0.97f, GL_CY + ny * GL_R * 0.97f, nz * GL_R * 0.97f, 0.27f * sh, 0.34f * sh, 0.52f * sh);
            }
        }
    {   // the water inside: a glossy aqua surface with soft swirls of white light, sloping down towards the spill on the right
        const float wy = GL_CY - 0.6f, wr = 0.88f * sqrtf(GL_R * 0.97f * GL_R * 0.97f - 0.6f * 0.6f);
        const int RINGS = 6, SEGS = 24;
        for (int r = 0; r < RINGS; r++)
            for (int j = 0; j < SEGS; j++) {
                float rr[2] = {wr * r / RINGS, wr * (r + 1) / RINGS};
                float aa[2] = {2.0f * (float)M_PI * j / SEGS, 2.0f * (float)M_PI * (j + 1) / SEGS};
                static const int qi[6][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 1}};
                for (int n = 0; n < 6; n++) {
                    float x = rr[qi[n][0]] * cosf(aa[qi[n][1]]), z = rr[qi[n][0]] * sinf(aa[qi[n][1]]);
                    float sw = 0.5f + 0.5f * sinf(x * 0.9f + 1.4f * sinf(z * 1.3f) + z * 0.6f);
                    float sw2 = 0.5f + 0.5f * sinf(z * 1.7f - x * 0.8f + 2.0f);
                    float foam = clamp01(sw * sw2 * 1.7f - 0.35f);
                    float e = rr[qi[n][0]] / wr;
                    float cr = mix(0.18f, 0.50f, sw * 0.6f), cg = mix(0.72f, 0.97f, sw), cb = 1.0f;
                    cr = mix(cr, 0.96f, foam); cg = mix(cg, 0.99f, foam); cb = mix(cb, 1.0f, foam);
                    float dk = 1.0f - 0.12f * e;
                    addT(x, wy - 0.20f * x, z, cr * dk, cg * dk, cb);
                }
            }
        for (int k = 0; k < 5; k++) { // bubbles in the water
            float a = 1.3f * k + 0.4f, rq = 0.25f + 0.17f * (k % 3), bx = 3.0f * cosf(a) * (0.5f + 0.1f * k), bz = 2.6f * sinf(a);
            ball(bx, wy - 0.20f * bx + 0.25f, bz, rq, 5, 10, 0.86f, 0.98f, 1.0f);
        }
    }
    // little bubbles floating round it
    static const float bb[7][4] = {{-9.0f, 19.0f, 3.0f, 0.75f}, {-10.5f, 9.0f, -1.0f, 0.45f}, {11.5f, 21.0f, 2.0f, 0.9f}, {12.0f, 12.5f, 3.5f, 0.55f},
                                   {-4.0f, 24.0f, 2.0f, 0.5f}, {13.0f, 6.0f, 1.0f, 0.4f}, {1.5f, 2.0f, 6.5f, 0.35f}};
    for (int k = 0; k < 7; k++) ball(bb[k][0], bb[k][1], bb[k][2], bb[k][3], 7, 12, 0.80f, 0.93f, 1.0f);
    globeShellCount = count - globeShellStart;
    // 2. the grid lines on the glass (they are not drawn where the glass is broken)
    globeLineStart = count;
    for (int k = 1; k < 11; k++) // rings round the ball
        for (int s = 0; s < 40; s++) {
            float a = (float)M_PI * k / 11, t0 = 2.0f * (float)M_PI * s / 40, t1 = 2.0f * (float)M_PI * (s + 1) / 40;
            if (glBite(a, (t0 + t1) * 0.5f) > -0.09f) continue;
            glRibbon(a, t0, a, t1, 0.024f, 0.0f);
        }
    for (int m = 0; m < 18; m++) // lines from the top to the bottom
        for (int s = 0; s < 24; s++) {
            float t = 2.0f * (float)M_PI * m / 18, a0 = (float)M_PI * s / 24, a1 = (float)M_PI * (s + 1) / 24;
            if (glBite((a0 + a1) * 0.5f, t) > -0.09f) continue;
            float sn = sinf((a0 + a1) * 0.5f);
            glRibbon(a0, t, a1, t, 0.0f, 0.024f * 6.5f / (GL_R * (sn < 0.1f ? 0.1f : sn)));
        }
    globeLineCount = count - globeLineStart;
    // 3. the water: first the column (its colours change every frame), then the water inside the ball, the pool, its white edge and the splashes
    globeWaterStart = count;
    globeColStart = count;
    {   // the water spills out of the break, runs over the side of the ball and falls: a wide, flat tube that widens as it lands
        const float yTop = GL_CY - 0.8f, yBot = 0.14f;
        for (int j = 0; j <= GL_ROWS; j++) {
            float t = (float)j / GL_ROWS, s = smooth01(t * 2.2f);
            float cx = 4.2f + (GL_COLX - 4.2f) * s;
            float rx = (2.3f + 0.4f * s + 1.6f * t * t * t) * (0.25f + 0.75f * smooth01(t * 9.0f)); // (pinched shut at the top, inside the ball)
            float rz = 0.5f * rx;
            for (int i = 0; i <= GL_SEG; i++) {
                int v = j * (GL_SEG + 1) + i;
                float a = 2.0f * (float)M_PI * i / GL_SEG, wob = 1.0f + 0.03f * sinf(t * 9.0f + 3.0f * sinf(a * 2.0f));
                gcA[v] = a;
                gcX[v] = cx + cosf(a) * rx * wob; gcZ[v] = sinf(a) * rz * wob;
                gcY[v] = yTop + (yBot - yTop) * t;
                float nx = cosf(a) / rx, nz = sinf(a) / rz, nl = sqrtf(nx * nx + nz * nz);
                gcNx[v] = nx / nl; gcNz[v] = nz / nl;
            }
        }
        for (int k = 0; k < GL_SEG * GL_ROWS * 6; k++) add(0, 0, 0, 0, 0, 0); // filled in by globeUpdate()
    }
    for (int k = 0; k < 12; k++)                        // the pond on the ground: deep blue in the middle, aqua shallows, light nets, ripples and foam
        for (int j = 0; j < 40; j++) {
            float rr[2] = {GL_POOL_R * k / 12, GL_POOL_R * (k + 1) / 12};
            float aa[2] = {2.0f * (float)M_PI * j / 40, 2.0f * (float)M_PI * (j + 1) / 40};
            static const int pq[6][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 1}};
            for (int q = 0; q < 6; q++) {
                float x = rr[pq[q][0]] * cosf(aa[pq[q][1]]), z = rr[pq[q][0]] * sinf(aa[pq[q][1]]), c[3];
                glPondCol(x, z, c);
                addT(GL_COLX + x, 0.12f, z, c[0], c[1], c[2]);
            }
        }
    for (int k = 0; k < 16; k++) {                      // little glints of light on the water
        float a = 2.4f * k + 0.7f, rq = 2.5f + 5.2f * (0.5f + 0.5f * sinf(k * 1.9f)), gx = GL_COLX + cosf(a) * rq, gz = sinf(a) * rq * 0.9f, gs = 0.16f + 0.10f * (k % 3);
        addT(gx - gs, 0.17f, gz, 1, 1, 1); addT(gx, 0.17f, gz - gs * 0.5f, 1, 1, 1); addT(gx + gs, 0.17f, gz, 1, 1, 1);
        addT(gx - gs, 0.17f, gz, 1, 1, 1); addT(gx + gs, 0.17f, gz, 1, 1, 1); addT(gx, 0.17f, gz + gs * 0.5f, 1, 1, 1);
    }
    for (int j = 0; j < 32; j++) {                      // white edge round the pond
        float a0 = 2.0f * (float)M_PI * j / 32, a1 = 2.0f * (float)M_PI * (j + 1) / 32, r0 = GL_POOL_R - 0.05f, r1 = GL_POOL_R + 0.7f;
        float px[6] = {r0 * cosf(a0), r1 * cosf(a0), r1 * cosf(a1), r0 * cosf(a0), r1 * cosf(a1), r0 * cosf(a1)};
        float pz[6] = {r0 * sinf(a0), r1 * sinf(a0), r1 * sinf(a1), r0 * sinf(a0), r1 * sinf(a1), r0 * sinf(a1)};
        for (int q = 0; q < 6; q++) addT(GL_COLX + px[q], 0.15f, pz[q], 0.80f, 0.97f, 0.98f);
    }
    for (int k = 0; k < 8; k++) { // splash bubbles where the water lands
        float a = 2.0f * (float)M_PI * k / 8 + 0.3f, r = 3.6f + 0.7f * (k % 3);
        ball(GL_COLX + cosf(a) * r, 0.45f + 0.3f * sinf(k * 2.3f), sinf(a) * r, 0.35f + 0.12f * (k % 3), 4, 8, 0.88f, 0.96f, 1.0f);
    }
    globeUpdate(0.0f);
    globeCount = count - start;
}

// The beach is drawn in pieces (sand, water, cliff, hut, each palm, each bush...), so the ones you can't see are skipped
#define BP_MAX 48
static int bpStart[BP_MAX + 1], bpN, bpWater = -1, bpFall = -1;
static float bpX[BP_MAX], bpZ[BP_MAX], bpR[BP_MAX];
static void bpMark(void) { if (bpN < BP_MAX) bpStart[bpN++] = count; }

static void buildBeach(void)
{
    bpN = 0;
    tx = BEACH_X; ty = BEACH_Y; tz = BEACH_Z; ts = 1;
    bpMark(); buildSand();
    bpMark(); buildPoolEdge();
    bpWater = bpN; bpMark(); buildWater();
    bpMark(); buildCliff();
    bpFall = bpN; bpMark(); buildFall();
    bpMark(); buildBoardwalk();
    bpMark();
    beachScale(HUT_X, HUT_Z, HUT_S);
    buildHut();
    for (int i = 0; i < PALMS; i++) {
        bpMark();
        beachScale(palmDef[i][0], palmDef[i][1], PALM_S);
        buildPalm(palmDef[i], i * 3 + 1);
    }
    bpMark();
    beachScale(UMB_X, UMB_Z, UMB_S);
    buildUmbrella(UMB_X, UMB_Z);
    bpMark();
    beachScale(UMB2_X, UMB2_Z, UMB_S);
    buildUmbrella(UMB2_X, UMB2_Z);
    for (int i = 0; i < 4; i++) { // smooth grey-blue rocks, half sunk into the sand
        float r = rockDef[i][2];
        bpMark();
        beachScale(rockDef[i][0], rockDef[i][1], 1.0f);
        ell(rockDef[i][0], SAND_Y - r * 0.25f, rockDef[i][1], r, r * 0.7f, r * 0.85f, 5, 9, 0.66f, 0.72f, 0.80f);
    }
    static const float bush[5][3] = {{-15.5f, -12.0f, 0.9f}, {15.0f, -12.0f, 0.7f}, {20.5f, -8.0f, 0.85f}, {-26.0f, -1.0f, 0.75f}, {11.0f, 17.5f, 0.6f}};
    for (int i = 0; i < 5; i++) { // round tropical bushes along the back
        bpMark();
        beachScale(bush[i][0], bush[i][1], PROP_S);
        fluffyBush(bush[i][0], SAND_Y + bush[i][2] * 0.45f, bush[i][1], bush[i][2], i + 3);
    }
    if (bpN > BP_MAX) bpN = BP_MAX;
    bpStart[bpN] = count;
    tx = BEACH_X; ty = BEACH_Y; tz = BEACH_Z; ts = 1;
    beachWater(0, BEACH_X, BEACH_Z + 10);
    // a circle round each piece (measured from its real corners, after the water has been filled in)
    for (int k = 0; k < bpN; k++) {
        float x0 = 1e9f, x1 = -1e9f, z0 = 1e9f, z1 = -1e9f;
        for (int v = bpStart[k]; v < bpStart[k + 1]; v++) {
            const float *q = vbo[v].pos;
            if (q[0] == 0 && q[1] == 0 && q[2] == 0) continue;
            if (q[0] < x0) x0 = q[0]; if (q[0] > x1) x1 = q[0];
            if (q[2] < z0) z0 = q[2]; if (q[2] > z1) z1 = q[2];
        }
        if (x0 > x1) { bpX[k] = BEACH_X; bpZ[k] = BEACH_Z; bpR[k] = 60; continue; }
        bpX[k] = (x0 + x1) * 0.5f; bpZ[k] = (z0 + z1) * 0.5f;
        bpR[k] = 0.5f * sqrtf((x1 - x0) * (x1 - x0) + (z1 - z0) * (z1 - z0)) + 0.5f;
    }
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

// The wallpaper pictures (wallpapers.bin: every picture is WP_TW x WP_TH, 16-bit colour, already in the 3DS's texture layout)
extern const u8 wallpapers_bin[];
extern const u32 wallpapers_bin_size;
#define WP_BYTES (WP_TW * WP_TH * 2)
static C3D_Tex wpTex[2];                 // 0: the one on the walls, 1: the one on the floor
static int wpTexReady[2], wpTexHas[2] = {-1, -1};
// The 9th wallpaper (Aero Glass Hall) is one bigger, sharper picture (wallpaper9.bin: 1024 x 512, same 16-bit tiled layout),
// shared by the walls and the floor
extern const u8 wallpaper9_bin[];
extern const u32 wallpaper9_bin_size;
#define WP_BIG 8
#define WPB_W 1024
#define WPB_H 512
static C3D_Tex wpBigTex;
static int wpBigReady;

// Put the picked wallpapers into the two textures (only when they changed)
static void wpPrepare(void)
{
    int st[2] = {styleWall, styleFloor};
    for (int k = 0; k < 2; k++) {
        int w = st[k] - 6;
        if (w == WP_BIG) {
            if (wpTexHas[k] == w) continue;
            if (!wpBigReady) {
                if (wallpaper9_bin_size < (u32)(WPB_W * WPB_H * 2)) continue;
                if (!C3D_TexInit(&wpBigTex, WPB_W, WPB_H, GPU_RGB565)) continue;
                C3D_TexSetFilter(&wpBigTex, GPU_LINEAR, GPU_LINEAR);
                C3D_TexSetWrap(&wpBigTex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
                C3D_TexLoadImage(&wpBigTex, wallpaper9_bin, GPU_TEXFACE_2D, 0);
                wpBigReady = 1;
            }
            wpTexHas[k] = w;
            continue;
        }
        if (w < 0 || w >= WP_N || (unsigned)(w + 1) * WP_BYTES > wallpapers_bin_size || wpTexHas[k] == w) continue;
        if (!wpTexReady[k]) {
            if (!C3D_TexInit(&wpTex[k], WP_TW, WP_TH, GPU_RGB565)) continue;
            C3D_TexSetFilter(&wpTex[k], GPU_LINEAR, GPU_LINEAR);
            C3D_TexSetWrap(&wpTex[k], GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
            wpTexReady[k] = 1;
        }
        C3D_TexLoadImage(&wpTex[k], wallpapers_bin + (size_t)w * WP_BYTES, GPU_TEXFACE_2D, 0);
        wpTexHas[k] = w;
    }
}

// Give the wallpaper pictures back to the linear memory (they are put in again by wpPrepare when you are in your room).
// Inside the mall they are not needed, and the glass mannequins need the room they take.
static void wpRelease(void)
{
    for (int k = 0; k < 2; k++) {
        if (wpTexReady[k]) { C3D_TexDelete(&wpTex[k]); wpTexReady[k] = 0; }
        wpTexHas[k] = -1;
    }
    if (wpBigReady) { C3D_TexDelete(&wpBigTex); wpBigReady = 0; }
}

// Draw the wallpaper panels (after the room): the picture times the same light the plain walls get
static void wpDraw(shaderProgram_s *progTex, shaderProgram_s *progMain, int uProj, int uView, int uTint, const C3D_Mtx *proj, const C3D_Mtx *view)
{
    int onWall = styleWall >= 6 && wpTexHas[0] == styleWall - 6;
    int onFloor = styleFloor >= 6 && wpTexHas[1] == styleFloor - 6;
    if (!onWall && !onFloor) return;
    static const float nrm[4][3] = {{0, 0, 1}, {1, 0, 0}, {-1, 0, 0}, {0, 1, 0}}; // back, left, right, floor
    // the wallpaper shader (everything else in the game keeps using the normal one)
    int tProj = shaderInstanceGetUniformLocation(progTex->vertexShader, "projection");
    int tView = shaderInstanceGetUniformLocation(progTex->vertexShader, "modelView");
    int tTint = shaderInstanceGetUniformLocation(progTex->vertexShader, "tint");
    if (tProj < 0 || tView < 0) return; // (the wallpaper shader did not load: leave the plain wood showing)
    C3D_BindProgram(progTex);
    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, tProj, proj);
    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, tView, view);
    if (tTint >= 0) C3D_FVUnifSet(GPU_VERTEX_SHADER, tTint, 1.0f, 1.0f, 1.0f, 1.0f);
    // NOTE: citro3d only sends the texture environment to the GPU when it was marked "changed", and that mark is
    // made by C3D_GetTexEnv(). So we ask for it again every time we change it. Without that, the "back to plain
    // colours" reset below was never sent, and the wallpaper stayed on EVERYTHING in the world.
    C3D_TexEnv *env;
    for (int p = 0; p < 7; p++) {
        int q = p < 4 ? p : p - 4; // panels 4 to 6 are the same three walls on the second floor
        if (q < 3 ? !onWall : !onFloor) continue;
        float l[3];
        glossy(nrm[q][0], nrm[q][1], nrm[q][2], 1, 1, 1, l);
        u32 g = (u32)(clamp01(l[0]) * 255.0f);
        env = C3D_GetTexEnv(0);
        C3D_TexEnvInit(env);
        C3D_TexEnvSrc(env, C3D_Both, GPU_TEXTURE0, GPU_CONSTANT, 0);
        C3D_TexEnvFunc(env, C3D_RGB, GPU_MODULATE);
        C3D_TexEnvFunc(env, C3D_Alpha, GPU_REPLACE);
        C3D_TexEnvColor(env, g * 0x01010101u);
        C3D_TexBind(0, wpTexHas[q < 3 ? 0 : 1] == WP_BIG ? &wpBigTex : &wpTex[q < 3 ? 0 : 1]);
        C3D_DrawArrays(GPU_TRIANGLES, intStart + INTV - WPV + p * 6, 6);
    }
    env = C3D_GetTexEnv(0); // (this call is what makes the change get sent)
    C3D_TexEnvInit(env); // back to plain colours for everything else
    C3D_TexEnvSrc(env, C3D_Both, GPU_PRIMARY_COLOR, 0, 0);
    C3D_TexEnvFunc(env, C3D_Both, GPU_REPLACE);
    C3D_BindProgram(progMain); // and the normal shader again, set up as it was
    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uProj, proj);
    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, view);
    C3D_FVUnifSet(GPU_VERTEX_SHADER, uTint, 1.0f, 1.0f, 1.0f, 1.0f); // (indoors the light is always plain white)
}

// Repaint the room (new wall / floor / ceiling colours) in the same place in the buffer
static void rebuildInterior(void)
{
    int save = count;
    count = intStart;
    addLimit = intStart + INTV; // never more than the room that was kept for it (the mall's hall comes right after)
    buildInterior();
    addLimit = 0x7fffffff;
    intCount = count - intStart;
    count = save;
    GSPGPU_FlushDataCache(vbo + intStart, intCount * sizeof(Vertex));
    GSPGPU_FlushDataCache(vbo + intStart + INTV - WPV, WPV * sizeof(Vertex));
    wpPrepare();
}

// CHAR_MESH_BEGIN
// ---- Your chibi: body parts and items --------------------------
// The body is made of 6 separate floating parts (head, body, 2 arms, 2 legs), so each part can be moved,
// resized and turned on its own. Clothes are "shells" copied from the body mesh and puffed out a little;
// accessories are small shapes built in code. Lighting is baked per vertex and redone whenever the character
// turns or changes.
#define CPI 3.14159265f
enum { P_HEAD, P_BODY, P_LARM, P_RARM, P_LLEG, P_RLEG, P_N };
enum { W_HEADSET, W_HAIR, W_GLASSES, W_TIE, W_BAG, W_BOWL, W_DOLPHIN, W_NECKLACE, W_BUDDY, W_SHADES, W_JACKET, W_SKIRT, W_ANTENNA, W_N };
#define SAVE_SLOTS 7  // the first item slots live in wst / wcol of the save file...
#define SAVE_XSLOTS 8 // ...and the rest in xst / xcol (added later, so older save files still load)
enum { S_WHITE = 4, S_DARK = 5, S_PINK = 6, S_ORANGE, S_LIME, S_AQUA, S_BLUE, S_SUN, S_LENS, S_N }; // fixed colours
typedef struct { float off[3], rot[3], size, ax[3]; } PartCfg; // rot: x, y, z (radians)
static PartCfg pcfg[P_N];
static unsigned char pcol[P_N], eyeCol, wearSt[W_N], wearCol[W_N];
static int mirrorOn = 1, charDirty = 1, swingOn = 1;

// ---- Bubble wallet and shop: popped bubbles are the money ----
#define SHOP_N 9
#define COINS_MAX 999999
#define SHADE_N 5                       // lens colours of the shades: 1 green, 2 blue, 3 pink, 4 orange, 5 purple
#define SHADE_BIT(v) (1u << (15 + (v))) // bits 16..20 of shopOwned: which shades you have bought
static int coins, walletDirty;  // bubbles you have popped and not spent yet
static unsigned int shopOwned;  // bit i = the item in slot i has been bought (the shades use SHADE_BIT)
typedef struct { int slot, style, price; const char *name, *shortName, *where, *desc; } ShopItem; // style: which shades (0 = other items)
static const ShopItem shopList[SHOP_N] = {
    {W_NECKLACE, 0, 100, "Water Drop Necklace", "Necklace", "Neck", "A bead chain with a water drop"},
    {W_BOWL, 0, 150, "Goldfish Bowl Hat", "Fish Bowl", "Head", "A goldfish swims on your head"},
    {W_BUDDY, 0, 200, "Bubble Buddy", "Buddy", "Floats by you", "A bubble friend that floats by you"},
    {W_DOLPHIN, 0, 250, "Dolphin Backpack", "Dolphin", "Back", "A dolphin that hugs your back"},
    {W_SHADES, 1, 300, "Green Shades", "Green", "Face", "Sunglasses with green lenses"},
    {W_SHADES, 2, 300, "Blue Shades", "Blue", "Face", "Sunglasses with blue lenses"},
    {W_SHADES, 3, 300, "Pink Shades", "Pink", "Face", "Sunglasses with pink lenses"},
    {W_SHADES, 4, 300, "Orange Shades", "Orange", "Face", "Sunglasses with orange lenses"},
    {W_SHADES, 5, 300, "Purple Shades", "Purple", "Face", "Sunglasses with purple lenses"}};
static int shadeOwned(int v) { return v >= 1 && v <= SHADE_N && (shopOwned & SHADE_BIT(v)); }
static int wearOwned(int i) // the first five items are free; the shades count once you have any of them
{
    if (i == W_SHADES) { for (int v = 1; v <= SHADE_N; v++) if (shadeOwned(v)) return 1; return 0; }
    if (i >= W_JACKET) return (shopOwned & OUTFIT_BIT) != 0; // the Aero Outfit from the mall boutique
    return i < W_BOWL || ((shopOwned >> i) & 1);
}
static int itemOwned(const ShopItem *it) { return it->style ? shadeOwned(it->style) : wearOwned(it->slot); }
static int itemWorn(const unsigned char *st, const ShopItem *it) { return it->style ? st[it->slot] == it->style : st[it->slot] != 0; }
static const float lensCol[SHADE_N + 1][3] = {{0.20f, 0.72f, 0.04f}, {0.20f, 0.72f, 0.04f}, {0.10f, 0.42f, 0.98f},
                                              {1.00f, 0.42f, 0.72f}, {1.00f, 0.50f, 0.05f}, {0.58f, 0.22f, 0.92f}};
#define GLOSS_MAX 10
#define GLOSS_DEFAULT 5
static int glossLvl = GLOSS_DEFAULT; // 0 = matte .. 10 = super shiny (5 = the original look)
static float charSwing; // walking swing of arms and legs, -1..1
static float camYaw, camYawT, camPitch, camPitchT, camDist = 5.0f, camDistT = 5.0f; // free camera: orbit turn, tilt and distance (T = where it is heading)
static int camFP;           // 1 = you picked the first person view (Y button)
static int fpNow;           // 1 = the picture is really first person right now (some screens still need to see you)
static float fpEyeH = 2.2f; // how high your eyes are above the ground (first person)
// ---- Speed-up: only draw (and animate) what the camera can actually see ----
// The camera sits behind the character and looks the way camYaw points. A thing at (x, z) with
// radius r is skipped when it is behind the camera or off to the left/right of the picture.
static float cullX, cullZ, cullS, cullC, cullH, cullFar = 140.0f;
static void cullSetup(float px, float pz, float yaw, float pitch, float dist)
{
    cullS = sinf(yaw); cullC = cosf(yaw);
    if (fpNow) dist = 0; // first person: you look out from where you stand
    cullX = px - dist * cosf(pitch) * cullS;
    cullZ = pz + dist * cosf(pitch) * cullC;
    cullH = dist * fabsf(sinf(pitch)) + 2.4f + 6.0f + 5.0f; // how high the camera can be above things (plus the hills)
    cullFar = gfxLow ? 78.0f : 140.0f;                     // Low: things far away are left out
}
static int inView(float x, float z, float r)
{
    float dx = x - cullX, dz = z - cullZ;
    float fwd = dx * cullS - dz * cullC, side = dx * cullC + dz * cullS;
    if (fwd < -(r + cullH * 2.6f)) return 0;                                 // behind the camera (looking down you can see a bit below you)
    if (fwd - r > cullFar) return 0;                                         // past the far end of the view
    if (fabsf(side) > (fwd + cullH) * 0.95f + r * 1.4f) return 0;            // off the side of the picture (it is about 83 degrees wide)
    return 1;
}
static float camDist2(float x, float z, float px, float pz) { float dx = x - px, dz = z - pz; return dx * dx + dz * dz; }

static float emRot[P_N][3], emBob, emYaw; // emote pose: extra turn of each part, hop height, spin of the whole character
static float charJumpArm, charJumpLeg; // jump pose: how far the arms are raised (radians) and how much the legs tuck

#define NPAL 42 // 18 classic colours + 24 glossy gradient colours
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
    {{0.40f, 0.65f, 0.08f}, {0.12f, 0.32f, 0.04f}}, // Olive
    {{0.46f, 0.62f, 0.82f}, {0.30f, 0.45f, 0.68f}}  // Denim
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
                                          "Steel", "Onyx", "Ice", "Magenta Pop", "Olive", "Denim"};
static const char *const wearNames[W_N][SHADE_N + 1] = {
    {"None", "Bubble headset"}, {"None", "Wave pigtails"}, {"None", "Splash glasses"},
    {"None", "Ocean tie"}, {"None", "Aquarium bag"}, {"None", "Goldfish bowl hat"}, {"None", "Dolphin backpack"},
    {"None", "Water drop necklace"}, {"None", "Bubble buddy"},
    {"None", "Green shades", "Blue shades", "Pink shades", "Orange shades", "Purple shades"},
    {"None", "Aero jacket"}, {"None", "Denim skirt"}, {"None", "Antenna clip"}};
static const unsigned char wearCount[W_N] = {2, 2, 2, 2, 2, 2, 2, 2, 2, SHADE_N + 1, 2, 2, 2};
static const unsigned char wearDefault[W_N] = {1, 12, 1, 3, 3, 0, 1, 0, 0, 14, 0, 41, 11}; // starting colour of each item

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
#define CV_MAX 38000
#define CI_MAX ((CHAR_STATIC_TRIS + WEAR_TRIS) * 3)
#define PIECE_MAX 40
static CVert cvs[CV_MAX];
static float ccol[CV_MAX][3];
static unsigned short cix[CI_MAX];
static Piece pieces[PIECE_MAX];
static int cvn, cixn, pieceN, cvStaticN, cixStaticN, pieceStaticN, cixLimit = CI_MAX, cixOver; // cixOver: something did not fit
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
    if (cixn + 3 > cixLimit) { cixOver = 1; return; }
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

// Shades (sunglasses): converted from Model_12_5_2026_2_31PM.glb, cut down to 2194 triangles and fitted to the head
// SUNGLASSES_DATA_V1 - generated: positions are model space * 4096, normals * 127
#define SG_VERTS 1857
#define SG_TRIS 2194
#define JACKET_TRIS 5632
#define SKIRT_TRIS 2196
#define ANTENNA_TRIS 300
static const short sgPos[SG_VERTS][3] = {
 {-2234,9845,541},{-2148,9957,746},{-2217,9945,535},{-2191,9556,600},{-2218,9465,341},{-2274,9615,273},{-2251,9579,436},{-2265,9752,417},
 {-2274,9615,273},{-2260,9916,359},{-2295,9526,130},{-2218,9489,154},{-2304,9625,51},{-2297,9452,-38},{-2297,9452,-38},{-2322,9600,-69},
 {-2287,9823,172},{-2323,9719,-53},{-2280,9778,88},{-2330,9847,-20},{-2325,9579,-195},{-2330,9718,-219},{-2310,9425,-191},{-2335,9565,-381},
 {-2330,9847,-20},{-2354,9668,-956},{-2355,9799,-416},{-2354,9668,-956},{-2335,9565,-381},{-2354,9668,-956},{-2310,9564,-604},{-2310,9564,-604},
 {-2354,9668,-956},{-2353,9597,-745},{-2341,9788,-632},{-2330,9524,-896},{-2283,9490,-894},{-2275,9441,-713},{-2353,9597,-745},{-2310,9564,-604},
 {-2331,9506,-1179},{-2336,9556,-1299},{-2303,9410,-1457},{-2044,9520,1012},{-2118,9693,923},{-2128,9618,863},{-2053,9673,1023},{-2058,9803,1054},
 {-2007,9273,926},{-2096,9437,834},{-2133,9421,727},{-2149,9537,753},{-2170,9830,759},{-2170,9830,759},{-2164,9706,771},{-2149,9609,689},
 {-2133,9421,727},{-2149,9609,689},{-2170,9830,759},{-2107,9933,886},{-2148,9957,746},{-2174,9432,532},{-2191,9556,600},{-1869,9308,1238},
 {-1964,9409,1148},{-1952,9280,1085},{-2020,9366,995},{-2007,9508,1083},{-1980,9667,1139},{-1736,9082,1345},{-1837,9135,1217},{-2220,9648,454},
 {-2149,9609,689},{-2049,9622,677},{-2191,9556,600},{-2265,9752,417},{-2220,9648,454},{-2170,9828,427},{-2135,9571,522},{-2153,9537,409},
 {-2096,9747,683},{-2170,9830,759},{-2170,9830,759},{-2071,9854,644},{-2234,9845,541},{-2071,9854,644},{-2170,9830,759},{-2134,9848,513},
 {-2234,9845,541},{-2159,9949,493},{-2217,9945,535},{-2274,9615,273},{-2235,9583,83},{-2295,9526,130},{-2304,9625,51},{-2235,9583,83},
 {-2322,9600,-69},{-2325,9579,-195},{-2260,9671,-275},{-2330,9718,-219},{-2307,9831,-222},{-2266,9584,-424},{-2310,9564,-604},{-2335,9565,-381},
 {-2310,9564,-604},{-2334,9675,-1014},{-1901,9164,1071},{-2330,9847,-20},{-2307,9831,-222},{-2355,9799,-416},{-2341,9788,-632},{-2301,9770,-750},
 {-2354,9668,-956},{-2354,9668,-956},{-2334,9675,-1014},{-2284,9629,-1146},{-2284,9629,-1146},{-2336,9556,-1299},{-2129,9986,653},{-2217,9945,535},
 {-2248,9413,-128},{-2006,9315,817},{-2133,9421,727},{-2029,9418,702},{-2007,9273,926},{-1905,9255,930},{-1830,9139,1032},{-2007,9273,926},
 {-1905,9255,930},{-1901,9164,1071},{-2007,9273,926},{-2006,9315,817},{-1905,9255,930},{-2006,9315,817},{-1792,9050,1147},{-1656,8953,1340},
 {-1672,8960,1245},{-1672,8960,1245},{-1533,8918,1493},{-1581,8888,1366},{-1054,8802,1728},{-1007,8740,1628},{-937,8741,1753},{-2297,9452,-38},
 {-2218,9489,154},{-2248,9413,-128},{-2335,9565,-381},{-2266,9584,-424},{-2262,9477,-279},{-1533,8918,1493},{-1463,8827,1454},{-1475,8862,1355},
 {-1383,8820,1577},{-1251,8764,1518},{-2191,9556,600},{-2135,9571,522},{-2149,9609,689},{-2088,9482,577},{-2170,9828,427},{-2234,9845,541},
 {-2170,9828,427},{-2248,9872,124},{-2307,9831,-222},{-2341,9788,-632},{-2334,9675,-1014},{-2285,9509,-1409},{-2050,9934,1000},{-2260,9916,359},
 {-2248,9872,124},{-2223,9918,281},{-2341,9788,-632},{-2301,9770,-750},{-1923,10005,1110},{-2006,10005,870},{-1839,10013,1041},{-2148,9957,746},
 {-2006,10005,870},{-1918,9912,895},{-2129,9986,653},{-2003,9886,756},{-1669,10016,1190},{-1834,10013,1214},{-1923,10005,1110},{-1725,10022,1312},
 {-1602,10039,1340},{-1496,10040,1433},{-1468,10017,1358},{-1298,10024,1451},{-1602,10039,1340},{-1202,10013,1596},{-1343,10007,1558},{-1298,10024,1451},
 {-1202,10013,1596},{-1035,9955,1552},{-1039,9984,1681},{-788,9893,1782},{-908,9973,1674},{-718,9921,1735},{-908,9973,1674},{-929,9937,1597},
 {-753,9903,1666},{-718,9921,1735},{-344,9782,1832},{-553,9851,1782},{-254,9714,1768},{-155,9716,1861},{119,9714,1816},{89,9619,1909},
 {204,9699,1772},{390,9761,1751},{394,9801,1814},{622,9867,1710},{577,9849,1814},{622,9867,1710},{852,9936,1743},{860,9938,1632},
 {852,9936,1743},{852,9936,1743},{860,9938,1632},{962,9990,1658},{962,9990,1658},{1105,10003,1583},{1085,9935,1702},{1105,10003,1583},
 {1413,10017,1516},{1237,9983,1627},{1413,10017,1516},{1230,9976,1471},{1514,10036,1406},{1514,10036,1406},{1609,10004,1236},{1687,10031,1299},
 {1609,10004,1236},{1745,9980,1116},{1687,10031,1299},{1898,10008,1145},{1822,9932,1267},{1745,9980,1116},{1898,10008,1145},{1898,10008,1145},
 {1745,9980,1116},{1872,10011,1029},{2059,9978,956},{1989,9890,1107},{2048,10013,869},{2107,9976,636},{2122,9973,805},{2171,9933,472},
 {2238,9919,302},{2260,9896,401},{2243,9882,109},{2317,9834,-55},{2300,9827,143},{2245,9796,-90},{2278,9792,-349},{2317,9834,-55},
 {2276,9787,-579},{2332,9816,-323},{2332,9816,-323},{2276,9787,-579},{2344,9785,-612},{2336,9734,-800},{2344,9785,-612},{2254,9724,-738},
 {2291,9707,-925},{2247,9536,-1264},{2338,9545,-1279},{2279,9635,-1165},{2247,9536,-1264},{2306,9537,-1372},{2338,9545,-1279},{-2217,9945,535},
 {-2159,9949,493},{-2260,9916,359},{-2223,9918,281},{-2248,9872,124},{-2233,9804,-14},{-2330,9847,-20},{-2233,9804,-14},{-2267,9789,-365},
 {-2307,9831,-222},{-2242,9675,-613},{-2242,9585,-895},{-2268,9674,-996},{-2301,9770,-750},{-2334,9675,-1014},{-2301,9770,-750},{-2268,9674,-996},
 {-2284,9629,-1146},{-2285,9509,-1409},{-2129,9986,653},{-2129,9986,653},{-1839,10013,1041},{-1646,9979,1398},{-1496,10040,1433},{-1669,10016,1190},
 {-753,9903,1666},{-197,9690,1886},{172,9704,1885},{119,9714,1816},{172,9704,1885},{394,9801,1814},{204,9699,1772},{119,9714,1816},
 {390,9761,1751},{119,9714,1816},{390,9761,1751},{577,9849,1814},{622,9867,1710},{1105,10003,1583},{860,9938,1632},{1413,10017,1516},
 {1230,9976,1471},{1872,10011,1029},{1609,10004,1236},{1609,10004,1236},{1745,9980,1116},{1872,10011,1029},{1822,9932,1267},{1898,10008,1145},
 {2048,10013,869},{1955,9966,879},{2048,10013,869},{2107,9976,636},{2190,9920,665},{2107,9976,636},{2190,9920,665},{2171,9933,472},
 {2243,9882,109},{2243,9882,109},{2317,9834,-55},{2278,9792,-349},{2243,9882,109},{2247,9775,-199},{2317,9834,-55},{2344,9785,-612},
 {2336,9734,-800},{2254,9724,-738},{2254,9724,-738},{2291,9707,-925},{2248,9662,-947},{2279,9635,-1165},{2291,9707,-925},{2340,9662,-1027},
 {2247,9536,-1264},{2306,9537,-1372},{2269,9445,-1363},{2293,9418,-1462},{-2102,9385,625},{-1672,8960,1245},{-1703,9064,1131},{-1792,9050,1147},
 {-1475,8862,1355},{-1957,9485,818},{-2029,9418,702},{-1475,8862,1355},{-1347,8856,1421},{-1415,8947,1390},{-1475,8862,1355},{-1472,8988,1361},
 {-1137,8873,1543},{-1281,8905,1481},{-1137,8873,1543},{-1234,8896,1505},{-1251,8764,1518},{-1007,8740,1628},{-1137,8873,1543},{-1013,8857,1594},
 {-1137,8873,1543},{-870,8871,1651},{-1013,8857,1594},{-870,8871,1651},{-975,8873,1630},{-739,8748,1753},{-724,8854,1688},{-724,8854,1688},
 {-788,8858,1662},{-626,8805,1724},{-667,8927,1727},{-465,8911,1718},{-667,8927,1727},{-581,8946,1731},{-427,8876,1795},{-318,8983,1776},
 {-318,8983,1776},{-364,9141,1776},{-243,9131,1757},{-243,9131,1757},{-207,9128,1862},{-116,9314,1778},{-153,9421,1767},{-276,9238,1802},
 {-116,9314,1778},{-32,9353,1850},{-116,9314,1778},{-2310,9425,-191},{-2238,9563,-714},{-2283,9490,-894},{-2331,9506,-1179},{-2270,9488,-1224},
 {-2133,9421,727},{-2102,9385,625},{-2029,9418,702},{-2274,9615,273},{-2207,9606,233},{-2235,9583,83},{-2274,9615,273},{-2207,9606,233},
 {-2265,9752,417},{-2203,9752,264},{-2287,9823,172},{-2203,9752,264},{-2248,9872,124},{-2233,9804,-14},{-2242,9606,-96},{-2235,9583,83},
 {-2304,9625,51},{-2262,9477,-279},{-2248,9413,-128},{-2242,9606,-96},{-2253,9758,-162},{-2260,9671,-275},{-2242,9675,-613},{-2270,9488,-1224},
 {-2071,9854,644},{-2088,9482,577},{-2223,9918,281},{-2220,9648,454},{-2170,9828,427},{-2153,9537,409},{-2170,9828,427},{-2159,9949,493},
 {-2235,9583,83},{-2242,9675,-613},{-2310,9564,-604},{-2310,9564,-604},{-2283,9490,-894},{-2242,9585,-895},{-2253,9758,-162},{-2049,9622,677},
 {-2049,9622,677},{-2129,9986,653},{-2134,9848,513},{-2218,9489,154},{-2207,9606,233},{-2270,9488,-1224},{-2331,9506,-1179},{-2303,9410,-1457},
 {-2248,9413,-128},{-2262,9477,-279},{-2310,9425,-191},{-2322,9600,-69},{-2325,9579,-195},{-2242,9606,-96},{-2330,9718,-219},{-2260,9671,-275},
 {-2253,9758,-162},{-1964,9409,1148},{-1887,9598,1190},{-1979,9805,1142},{-1925,9766,1205},{-1887,9598,1190},{-1787,9800,1329},{-1838,9860,1272},
 {-1834,10013,1214},{-1725,10022,1312},{-1797,9387,1152},{-1666,9094,1398},{-1625,9861,1442},{-1533,8918,1493},{-1427,8944,1550},{-1568,9063,1431},
 {-1383,8820,1577},{-1235,8815,1657},{-1383,8820,1577},{-1427,8944,1550},{-1468,9814,1515},{-1335,9835,1572},{-1519,9922,1500},{-1343,10007,1558},
 {-1235,8815,1657},{-1067,8867,1704},{-1255,8906,1595},{-1209,9877,1647},{-1202,10013,1596},{-1343,10007,1558},{-1235,8815,1657},{-1054,8802,1728},
 {-940,8801,1795},{-775,8880,1802},{-1003,9843,1716},{-740,9785,1793},{-1039,9984,1681},{-754,8783,1826},{-646,8939,1862},{-614,8852,1884},
 {-345,9068,1938},{-501,9032,1877},{-244,9575,1895},{-197,9690,1886},{-435,9694,1861},{-360,9160,1898},{-345,9068,1938},{-220,9370,1902},
 {-2102,9385,625},{-1905,9255,930},{-1892,9738,908},{-1954,9663,814},{-2049,9622,677},{-1851,9566,1094},{-1823,9574,1112},{-1798,9641,1135},
 {-1830,9139,1032},{-1800,9254,1020},{-1800,9254,1020},{-1866,9443,935},{-1800,9254,1020},{-1823,9574,1112},{-1819,9562,997},{-1822,9736,1098},
 {-1819,9562,997},{-1806,9807,1018},{-1641,9149,1212},{-1624,9133,1273},{-1693,9202,1223},{-1609,9758,1284},{-1614,9799,1259},{-1654,9748,1236},
 {-1780,9310,1138},{-1703,9064,1131},{-1641,9149,1212},{-1746,9168,1092},{-1704,9242,1208},{-1756,9328,1149},{-1693,9202,1223},{-1754,9306,1184},
 {-1780,9310,1138},{-1797,9385,1119},{-1715,9714,1217},{-1739,9707,1167},{-1761,9667,1149},{-1663,9876,1161},{-1533,9909,1277},{-1669,10016,1190},
 {-1779,9934,1060},{-1669,10016,1190},{-1830,9139,1032},{-1533,9005,1312},{-1472,8988,1361},{-1521,9061,1357},{-1569,9031,1236},{-1472,8988,1361},
 {-1533,9005,1312},{-1569,9031,1236},{-1569,9073,1297},{-1596,9134,1309},{-1468,10017,1358},{-1353,8933,1447},{-1421,8978,1413},{-1472,8988,1361},
 {-1323,8957,1477},{-1353,8933,1447},{-1281,8905,1481},{-1169,8887,1547},{-1137,8873,1543},{-1070,8873,1581},{-2096,9747,683},{-2049,9622,677},
 {-2153,9537,409},{-1703,9064,1131},{-1569,9031,1236},{-1672,8960,1245},{-1007,8740,1628},{-739,8748,1753},{-739,8748,1753},{-318,8983,1776},
 {-32,9353,1850},{46,9425,1770},{-1797,9385,1119},{-1797,9385,1119},{-1827,9439,1106},{-1769,9745,1068},{-1643,9200,1251},{-1643,9200,1251},
 {-1704,9242,1208},{-1643,9200,1251},{-1693,9202,1223},{-1754,9306,1184},{-1654,9782,1174},{-1569,9031,1236},{-1521,9061,1357},{-1521,9061,1357},
 {-1533,9005,1312},{-1533,9005,1312},{-1569,9031,1236},{-1569,9073,1297},{-1504,9811,1334},{-1443,9842,1361},{-1393,9877,1367},{-1344,9804,1439},
 {-1351,9860,1419},{-1298,10024,1451},{-1262,9809,1493},{-1260,9871,1448},{-1184,9816,1514},{-1172,9897,1496},{-1344,9804,1439},{-1042,9812,1591},
 {-1078,9861,1555},{-958,9853,1598},{-1035,9955,1552},{-1132,9862,1522},{-1012,9803,1589},{-953,9796,1621},{-850,9834,1653},{-863,9795,1664},
 {-753,9903,1666},{-607,9798,1700},{-254,9714,1768},{-155,9716,1861},{-100,9661,1774},{-155,9716,1861},{72,9602,1766},{119,9714,1816},
 {-1923,10005,1110},{-1869,9308,1238},{-1732,9201,1327},{-1779,9703,1284},{-1964,9409,1148},{-1797,9387,1152},{-1869,9308,1238},{-1674,9779,1397},
 {-1732,9201,1327},{-1725,10022,1312},{-1666,9094,1398},{-1427,8944,1550},{-1235,8815,1657},{-1216,8744,1611},{-1343,10007,1558},{-1235,8815,1657},
 {-1054,8802,1728},{-1054,8802,1728},{-940,8801,1795},{-739,8748,1753},{-940,8801,1795},{-754,8783,1826},{-581,9763,1834},{-455,8880,1867},
 {-614,8852,1884},{-614,8852,1884},{-321,8992,1890},{-455,8880,1867},{-345,9068,1938},{-1797,9387,1152},{-1887,9598,1190},{-1797,9387,1152},
 {-1887,9598,1190},{-1732,9201,1327},{-1643,9200,1251},{-1666,9094,1398},{-1666,9094,1398},{-1624,9133,1273},{-1643,9200,1251},{-1732,9201,1327},
 {-1693,9202,1223},{-1643,9200,1251},{-1732,9201,1327},{-1568,9063,1431},{-1427,8944,1550},{-1521,9061,1357},{-1596,9134,1309},{-1427,8944,1550},
 {-1353,8933,1447},{-1255,8906,1595},{-1427,8944,1550},{-1255,8906,1595},{-1323,8957,1477},{-1255,8906,1595},{-1323,8957,1477},{-1169,8887,1547},
 {-1067,8867,1704},{-829,8885,1688},{-775,8880,1802},{-1674,9779,1397},{-1335,9835,1572},{-1262,9809,1493},{-1145,9822,1555},{-1145,9822,1555},
 {-1209,9877,1647},{-1003,9843,1716},{-1042,9812,1591},{-1012,9803,1589},{-953,9796,1621},{-863,9795,1664},{-788,9779,1697},{-740,9785,1793},
 {-581,9763,1834},{-670,9754,1729},{-571,9720,1748},{-495,9709,1758},{-571,9720,1748},{-461,9674,1772},{-435,9694,1861},{-495,9709,1758},
 {-461,9674,1772},{-435,9694,1861},{-347,9586,1799},{-244,9575,1895},{-435,9694,1861},{-1779,9703,1284},{-1798,9641,1135},{-1887,9598,1190},
 {-1468,9814,1515},{-435,9694,1861},{-197,9690,1886},{-553,9851,1782},{-435,9694,1861},{-344,9782,1832},{-435,9694,1861},{-155,9716,1861},
 {852,9936,1743},{1085,9935,1702},{1237,9983,1627},{1413,10017,1516},{1566,9913,1469},{1514,10036,1406},{-1827,9439,1106},{-1541,9806,1290},
 {-1235,8815,1657},{-501,9032,1877},{-220,9370,1902},{-78,9545,1920},{-188,9199,1915},{0,9396,1915},{0,9396,1915},{-244,9575,1895},
 {-244,9575,1895},{142,9399,1918},{164,9530,1913},{195,9160,1891},{285,9142,1941},{329,9017,1910},{142,9399,1918},{285,9142,1941},
 {285,9142,1941},{142,9399,1918},{222,9295,1921},{266,9492,1856},{172,9704,1885},{332,9624,1872},{266,9492,1856},{592,8819,1872},
 {493,8971,1919},{622,8961,1860},{329,9017,1910},{395,9109,1926},{493,8971,1919},{868,9820,1772},{772,9806,1802},{852,9936,1743},
 {-1869,9308,1238},{-1732,9201,1327},{-1754,9306,1184},{-1797,9387,1152},{-1797,9387,1152},{-1823,9574,1112},{-1704,9242,1208},{-1666,9094,1398},
 {-1596,9134,1309},{-1666,9094,1398},{-1624,9133,1273},{-1472,8988,1361},{-1823,9574,1112},{-1761,9667,1149},{-1654,9748,1236},{-1674,9779,1397},
 {-1654,9748,1236},{-1609,9758,1284},{-1674,9779,1397},{-1715,9714,1217},{-1717,9694,1194},{-1468,9814,1515},{-1517,9765,1346},{-1457,9787,1391},
 {-1517,9765,1346},{-1457,9787,1391},{-1344,9804,1439},{-1739,9707,1167},{-1504,9811,1334},{-1609,9758,1284},{-1674,9779,1397},{-1344,9804,1439},
 {-1425,9811,1414},{-600,9751,1730},{-571,9720,1748},{-495,9709,1758},{-1704,9242,1208},{-1756,9328,1149},{-1797,9387,1152},{-1696,9437,1226},
 {-1705,9595,1208},{-1545,9203,1336},{-1595,9295,1309},{-1605,9408,1294},{-1619,9618,1276},{-1717,9694,1194},{-1413,9236,1429},{-1466,9359,1397},
 {-1509,9559,1355},{-1389,9490,1445},{-1517,9765,1346},{-1394,9735,1411},{-1421,8978,1413},{-1276,9080,1501},{-1401,9100,1432},{-1278,9198,1506},
 {-1375,9647,1438},{-1279,9636,1496},{-1457,9787,1391},{-1110,9321,1598},{-1338,9317,1479},{-1189,9416,1558},{-1062,9694,1593},{-1145,9822,1555},
 {-1234,8896,1505},{-1169,8887,1547},{-1191,9032,1542},{-1262,9809,1493},{-1070,8873,1581},{-1073,9005,1588},{-1013,8857,1594},{-1059,9422,1607},
 {-1030,9535,1618},{-1115,9579,1591},{-1231,9532,1526},{-1042,9812,1591},{-953,9796,1621},{-975,8873,1630},{-883,9047,1675},{-870,8871,1651},
 {-1001,9156,1635},{-873,9211,1690},{-953,9349,1661},{-913,9524,1673},{-877,9643,1674},{-1012,9803,1589},{-1797,9385,1119},{-1506,9714,1340},
 {-1504,9811,1334},{-1344,9804,1439},{-1184,9816,1514},{-1614,9799,1259},{-1541,9806,1290},{-1819,9562,997},{-1761,9667,1149},{-1739,9707,1167},
 {-1654,9782,1174},{-1614,9799,1259},{-1541,9806,1290},{-1254,9868,1473},{-1425,9811,1414},{-1351,9860,1419},{-1254,9868,1473},{-1443,9842,1361},
 {-1172,9897,1496},{-1132,9862,1522},{-1078,9861,1555},{-958,9853,1598},{-863,9795,1664},{-788,9779,1697},{-743,9783,1680},{-850,9834,1653},
 {-1343,10007,1558},{-254,9714,1768},{204,9699,1772},{172,9704,1885},{435,9766,1865},{577,9849,1814},{577,9849,1814},{-1504,9811,1334},
 {-1172,9897,1496},{-1254,9868,1473},{-929,9937,1597},{-607,9798,1700},{-367,9667,1760},{-607,9798,1700},{-367,9667,1760},{-367,9667,1760},
 {-254,9714,1768},{-553,9851,1782},{-1323,8957,1477},{-1421,8978,1413},{-1054,8802,1728},{-829,8885,1688},{-783,8892,1693},{-614,8852,1884},
 {-626,8805,1724},{-455,8880,1867},{-427,8876,1795},{-455,8880,1867},{-318,8983,1776},{-188,9199,1915},{-116,9314,1778},{-207,9128,1862},
 {-188,9199,1915},{-116,9314,1778},{-1415,8947,1390},{-1137,8873,1543},{-1013,8857,1594},{-1137,8873,1543},{-1013,8857,1594},{-1007,8740,1628},
 {-975,8873,1630},{-799,9396,1714},{-694,9168,1734},{-783,8892,1693},{-655,9437,1745},{-730,9528,1725},{-705,9687,1712},{-685,9034,1728},
 {-717,8913,1704},{-667,8927,1727},{-627,8926,1705},{-530,9211,1774},{-538,9015,1756},{-613,9267,1749},{-535,9434,1771},{-593,9564,1754},
 {-670,9754,1729},{-600,9751,1730},{-717,8913,1704},{-493,9112,1771},{-448,9061,1774},{-487,9029,1774},{-414,9103,1778},{-351,9209,1794},
 {-266,9409,1807},{-277,9283,1822},{-347,9586,1799},{-283,9482,1800},{-338,9582,1784},{-1260,9871,1448},{-188,9199,1915},{-188,9199,1915},
 {-220,9370,1902},{-220,9370,1902},{285,9142,1941},{315,9209,1900},{222,9295,1921},{276,9310,1816},{261,9439,1828},{266,9492,1856},
 {142,9399,1918},{222,9295,1921},{222,9295,1921},{266,9492,1856},{332,9624,1872},{172,9704,1885},{276,9310,1816},{286,9259,1795},
 {342,9302,1798},{286,9471,1800},{289,9533,1803},{329,9017,1910},{395,9109,1926},{285,9142,1941},{395,9109,1926},{315,9209,1900},
 {530,9725,1842},{445,9081,1797},{453,9198,1793},{368,9140,1797},{341,9218,1804},{289,9533,1803},{286,9471,1800},{438,9552,1789},
 {408,9651,1787},{325,9596,1794},{693,8825,1853},{622,8961,1860},{577,9849,1814},{456,9051,1770},{540,9019,1772},{553,9254,1766},
 {589,8964,1731},{627,9156,1750},{648,9077,1740},{549,9473,1764},{643,9346,1757},{652,9618,1745},{555,9722,1751},{472,9688,1776},
 {653,8941,1728},{889,9273,1687},{818,9421,1713},{667,9435,1744},{633,9747,1733},{705,9735,1718},{659,9774,1718},{809,8883,1677},
 {797,8974,1686},{727,8894,1700},{917,8957,1649},{893,9062,1682},{764,9445,1716},{746,9562,1721},{836,9553,1700},{906,9377,1679},
 {818,9780,1678},{902,9714,1664},{772,9806,1802},{868,9820,1772},{874,8873,1650},{921,8875,1646},{992,9697,1626},{1044,8863,1591},
 {1026,9034,1617},{1036,9167,1625},{993,9346,1647},{1117,9471,1596},{949,9559,1655},{1090,9572,1592},{925,9797,1620},{1023,9808,1607},
 {991,8767,1754},{1172,8731,1635},{1164,8861,1662},{991,8767,1754},{1012,8855,1729},{1090,8888,1582},{1153,8877,1546},{1172,9121,1560},
 {1159,9236,1580},{1084,9282,1611},{1085,9340,1603},{1139,9338,1588},{1212,9453,1546},{1216,9589,1534},{1102,9817,1563},{1222,9814,1519},
 {1314,8800,1605},{1311,8900,1609},{1205,9863,1640},{1353,9908,1589},{1205,9863,1640},{1237,9983,1627},{1085,9935,1702},{1525,8880,1460},
 {1400,8943,1553},{1525,8880,1460},{1643,8966,1382},{1515,9007,1486},{1654,9806,1420},{1727,9897,1364},{1776,9138,1316},{1903,9376,1202},
 {1832,9298,1255},{1910,9733,1220},{1890,9568,1181},{1989,9677,1130},{1916,9896,1195},{1978,9521,1132},{2046,9606,1034},{2070,9784,1029},
 {-788,8858,1662},{-724,8854,1688},{-829,8885,1688},{-743,9783,1680},{-607,9798,1700},{-581,8946,1731},{-538,9015,1756},{-448,9061,1774},
 {-600,9751,1730},{-414,9103,1778},{-338,9582,1784},{-291,9568,1787},{-364,9141,1776},{-276,9238,1802},{-324,9181,1803},{-221,9437,1761},
 {-221,9437,1761},{-283,9482,1800},{46,9425,1770},{-291,9568,1787},{-283,9482,1800},{-291,9568,1787},{-116,9314,1778},{-291,9568,1787},
 {98,9321,1791},{252,9286,1799},{142,9508,1768},{190,9172,1789},{332,9000,1753},{244,9216,1747},{252,9286,1799},{244,9216,1747},
 {286,9259,1795},{244,9216,1747},{309,9196,1802},{252,9286,1799},{98,9321,1791},{190,9172,1789},{221,9450,1763},{325,9596,1794},
 {332,9000,1753},{456,9051,1770},{364,9159,1778},{496,8882,1716},{456,9051,1770},{368,9140,1797},{364,9159,1778},{332,9000,1753},
 {364,9159,1778},{368,9140,1797},{368,9140,1797},{244,9216,1747},{244,9216,1747},{368,9140,1797},{364,9159,1778},{358,9657,1781},
 {390,9761,1751},{454,9705,1748},{390,9761,1751},{204,9699,1772},{408,9651,1787},{653,8941,1728},{589,8964,1731},{633,9747,1733},
 {622,9867,1710},{792,8766,1679},{809,8883,1677},{684,8797,1702},{653,8941,1728},{727,8894,1700},{772,9802,1668},{860,9938,1632},
 {819,8847,1654},{917,8749,1642},{921,8875,1646},{819,8847,1654},{921,8875,1646},{1044,8863,1591},{953,8856,1608},{1090,9862,1546},
 {1105,10003,1583},{1079,9939,1528},{1079,9939,1528},{860,9938,1632},{1090,9862,1546},{1230,9976,1471},{1176,9842,1507},{1230,9976,1471},
 {1105,10003,1583},{1357,9866,1408},{1265,9861,1454},{1410,9945,1362},{1514,10036,1406},{1469,9856,1333},{1573,9870,1236},{1609,10004,1236},
 {1609,10004,1236},{-607,9798,1700},{-455,8880,1867},{-754,8783,1826},{-318,8983,1776},{-220,9370,1902},{-220,9370,1902},{-188,9199,1915},
 {0,9396,1915},{-32,9353,1850},{-405,9639,1798},{-373,9161,1807},{-282,9524,1813},{119,9714,1816},{-717,8913,1704},{-627,8926,1705},
 {-667,8927,1727},{-667,8927,1727},{-627,8926,1705},{-581,8946,1731},{-607,9798,1700},{-538,9015,1756},{-627,8926,1705},{-487,9029,1774},
 {-487,9029,1774},{-495,9709,1758},{-367,9667,1760},{-364,9141,1776},{-351,9209,1794},{-324,9181,1803},{-277,9283,1822},{-266,9409,1807},
 {-221,9437,1761},{-291,9568,1787},{-367,9667,1760},{-367,9667,1760},{-367,9667,1760},{-254,9714,1768},{244,9216,1747},{136,9539,1750},
 {261,9439,1828},{244,9216,1747},{390,9761,1751},{364,9159,1778},{439,9265,1780},{366,9585,1780},{504,9022,1752},{622,9867,1710},
 {678,8912,1692},{-614,8852,1884},{-646,8939,1862},{-581,8946,1731},{-501,9032,1877},{-501,9032,1877},{-538,9015,1756},{-581,8946,1731},
 {-667,8927,1727},{-538,9015,1756},{-448,9061,1774},{-538,9015,1756},{-351,9209,1794},{-373,9161,1807},{-277,9283,1822},{-667,8927,1727},
 {-538,9015,1756},{-581,8946,1731},{-538,9015,1756},{-487,9029,1774},{-487,9029,1774},{-448,9061,1774},{-538,9015,1756},{-448,9061,1774},
 {-360,9160,1898},{-414,9103,1778},{-501,9032,1877},{-414,9103,1778},{-414,9103,1778},{-373,9161,1807},{-324,9181,1803},{-360,9160,1898},
 {-324,9181,1803},{-351,9209,1794},{-220,9370,1902},{-220,9370,1902},{-283,9482,1800},{-670,9754,1729},{-461,9674,1772},{-495,9709,1758},
 {-282,9524,1813},{-338,9582,1784},{-291,9568,1787},{-324,9181,1803},{-282,9524,1813},{-244,9575,1895},{-338,9582,1784},{-405,9639,1798},
 {-266,9409,1807},{-291,9568,1787},{-291,9568,1787},{-367,9667,1760},{-282,9524,1813},{-291,9568,1787},{-291,9568,1787},{142,9399,1918},
 {98,9321,1791},{-32,9353,1850},{0,9396,1915},{98,9321,1791},{389,8915,1840},{329,9017,1910},{195,9160,1891},{332,9000,1753},
 {195,9160,1891},{222,9295,1921},{222,9295,1921},{142,9399,1918},{190,9172,1789},{98,9321,1791},{0,9396,1915},{-32,9353,1850},
 {190,9172,1789},{389,8915,1840},{496,8882,1716},{332,9000,1753},{592,8819,1872},{583,8796,1795},{583,8796,1795},{496,8882,1716},
 {999,8718,1694},{917,8749,1642},{799,8759,1792},{792,8766,1679},{999,8718,1694},{1236,8755,1519},{1084,8783,1568},{1275,8826,1462},
 {1612,8951,1248},{1662,9147,1182},{1534,9006,1312},{1753,9108,1088},{1864,9121,1081},{1812,9269,1006},{1891,9209,952},{2158,9426,495},
 {2226,9478,280},{2148,9517,397},{329,9017,1910},{592,8819,1872},{493,8971,1919},{693,8825,1853},{799,8759,1792},{815,8865,1799},
 {693,8825,1853},{1172,8731,1635},{1236,8755,1519},{98,9321,1791},{244,9216,1747},{999,8718,1694},{1408,8801,1488},{1408,8801,1488},
 {1275,8826,1462},{1504,8872,1355},{1444,8923,1351},{1504,8872,1355},{1612,8951,1248},{1525,8880,1460},{1643,8966,1382},{1612,8951,1248},
 {1705,8989,1213},{1891,9209,952},{2018,9294,916},{1864,9121,1081},{2045,9326,785},{2202,9516,144},{2275,9451,-24},{2226,9478,280},
 {2254,9427,-205},{2311,9409,-176},{2254,9427,-205},{2296,9541,-365},{2311,9409,-176},{1398,8965,1423},{1476,9001,1361},{1516,9038,1323},
 {1585,9083,1292},{1585,9083,1292},{1646,9144,1237},{1659,9184,1187},{1585,9083,1292},{1659,9184,1187},{1646,9144,1237},{1633,9162,1252},
 {1659,9184,1187},{1631,9778,1230},{1613,9810,1262},{1668,9867,1157},{1609,10004,1236},{1725,9230,1138},{1739,9691,1173},{1728,9735,1096},
 {1807,9597,1105},{1754,9870,1077},{1745,9980,1116},{1795,9365,1110},{1834,9444,974},{1812,9269,1006},{1846,9601,969},{1807,9597,1105},
 {1871,9815,947},{1839,9873,987},{1872,10011,1029},{1905,9436,887},{1922,9565,860},{1956,9773,827},{1968,9912,822},{2045,9326,785},
 {1973,9567,782},{2066,9431,638},{2039,9546,667},{2034,9751,691},{2016,9789,726},{2051,9894,679},{2110,9856,581},{2162,9807,470},
 {2107,9976,636},{2141,9596,474},{315,9209,1900},{286,9259,1795},{285,9142,1941},{493,8971,1919},{395,9109,1926},{445,9081,1797},
 {815,8865,1799},{809,8883,1677},{874,8873,1650},{921,8875,1646},{1012,8855,1729},{1044,8863,1591},{1153,8877,1546},{341,9218,1804},
 {395,9109,1926},{341,9218,1804},{493,8971,1919},{395,9109,1926},{622,8961,1860},{445,9081,1797},{622,8961,1860},{540,9019,1772},
 {456,9051,1770},{456,9051,1770},{727,8894,1700},{653,8941,1728},{540,9019,1772},{653,8941,1728},{589,8964,1731},{252,9286,1799},
 {309,9196,1802},{315,9209,1900},{309,9196,1802},{315,9209,1900},{368,9140,1797},{309,9196,1802},{504,9022,1752},{589,8964,1731},
 {142,9399,1918},{276,9310,1816},{266,9492,1856},{261,9439,1828},{772,9806,1802},{712,9793,1691},{659,9774,1718},{772,9806,1802},
 {818,9780,1678},{712,9793,1691},{1205,9863,1640},{1205,9863,1640},{1353,9908,1589},{1102,9817,1563},{1205,9863,1640},{1353,9908,1589},
 {1222,9814,1519},{1353,9908,1589},{1466,9803,1488},{289,9533,1803},{325,9596,1794},{332,9624,1872},{408,9651,1787},{530,9725,1842},
 {472,9688,1776},{555,9722,1751},{633,9747,1733},{705,9735,1718},{868,9820,1772},{925,9797,1620},{1023,9808,1607},{1205,9863,1640},
 {1341,9793,1461},{1472,9790,1375},{1466,9803,1488},{1466,9803,1488},{1472,9790,1375},{1519,9764,1344},{1519,9764,1344},{1654,9806,1420},
 {1606,9761,1285},{1796,9708,1286},{1663,9739,1246},{1689,9698,1213},{1739,9691,1173},{1796,9708,1286},{266,9492,1856},{659,9774,1718},
 {837,9834,1651},{868,9820,1772},{1023,9808,1607},{837,9834,1651},{678,8912,1692},{712,9793,1691},{874,8873,1650},{953,8856,1608},
 {837,9834,1651},{818,9780,1678},{837,9834,1651},{925,9797,1620},{1044,8863,1591},{953,8856,1608},{1044,8863,1591},{953,8856,1608},
 {966,9867,1595},{1102,9817,1563},{860,9938,1632},{1090,8888,1582},{1153,8877,1546},{1271,9072,1503},{1311,9412,1490},{1246,9720,1506},
 {1176,9842,1507},{1243,8899,1494},{1339,8922,1442},{1243,8899,1494},{1198,8899,1546},{1336,9059,1456},{1339,8922,1442},{1331,8956,1475},
 {1301,9225,1492},{1337,9649,1460},{1341,9793,1461},{1282,9819,1469},{1349,9811,1433},{1282,9819,1469},{1349,9811,1433},{1398,8965,1423},
 {1419,9004,1422},{1476,9001,1361},{1489,9075,1376},{1417,9161,1427},{1427,9339,1423},{1517,9183,1357},{1335,9556,1481},{1456,9517,1395},
 {1463,9644,1390},{1472,9790,1375},{1531,9800,1314},{1519,9764,1344},{1349,9811,1433},{1469,9856,1333},{1431,9841,1370},{1612,8951,1248},
 {1516,9038,1323},{1585,9083,1292},{1596,9127,1312},{1633,9162,1252},{1589,9355,1311},{1625,9422,1267},{1708,9399,1214},{1568,9619,1317},
 {1606,9761,1285},{1663,9739,1246},{1531,9800,1314},{1710,9561,1210},{1612,8951,1248},{1705,8989,1213},{1725,9230,1138},{1753,9108,1088},
 {1678,9217,1261},{1704,9247,1211},{1747,9299,1179},{1795,9365,1110},{1823,9435,1094},{1813,9591,1139},{1836,9535,1093},{1689,9698,1213},
 {1739,9691,1173},{1800,9646,1139},{1807,9597,1105},{266,9492,1856},{358,9657,1781},{456,9051,1770},{244,9216,1747},{364,9159,1778},
 {286,9471,1800},{289,9533,1803},{289,9533,1803},{366,9585,1780},{366,9585,1780},{454,9705,1748},{472,9688,1776},{555,9722,1751},
 {659,9774,1718},{712,9793,1691},{705,9735,1718},{772,9802,1668},{925,9797,1620},{1102,9817,1563},{799,8759,1792},{991,8767,1754},
 {999,8718,1694},{999,8718,1694},{1353,9908,1589},{1466,9803,1488},{1353,9908,1589},{1657,9127,1379},{837,9834,1651},{966,9867,1595},
 {1090,9862,1546},{1265,9861,1454},{1357,9866,1408},{1431,9841,1370},{1469,9856,1333},{1613,9810,1262},{1631,9778,1230},{1901,9591,1034},
 {1774,9673,1136},{1164,8861,1662},{1090,8888,1582},{1198,8899,1546},{1311,8900,1609},{1243,8899,1494},{1400,8943,1553},{1331,8956,1475},
 {1419,9004,1422},{1515,9007,1486},{1198,8899,1546},{1398,8965,1423},{1398,8965,1423},{1398,8965,1423},{1515,9007,1486},{1398,8965,1423},
 {1419,9004,1422},{1419,9004,1422},{1398,8965,1423},{1468,9005,1386},{1468,9005,1386},{1468,9005,1386},{1585,9083,1292},{1657,9127,1379},
 {1585,9083,1292},{1596,9127,1312},{1657,9127,1379},{1678,9217,1261},{1832,9298,1255},{1657,9127,1379},{1678,9217,1261},{1704,9247,1211},
 {1678,9217,1261},{1711,9225,1195},{1704,9247,1211},{1747,9299,1179},{1807,9371,1145},{1832,9298,1255},{1807,9371,1145},{1903,9376,1202},
 {1833,9460,1120},{1890,9568,1181},{1903,9376,1202},{1836,9535,1093},{1468,9005,1386},{1534,9006,1312},{1468,9005,1386},{1646,9144,1237},
 {1725,9230,1138},{1711,9225,1195},{1807,9371,1145},{1745,9980,1116},{1774,9673,1136},{1823,9435,1094},{1812,9269,1006},{2039,9546,667},
 {2169,9610,734},{2034,9751,691},{2171,9933,472},{1431,9841,1370},{1833,9460,1120},{1222,9814,1519},{1282,9819,1469},{1472,9790,1375},
 {1282,9819,1469},{1349,9811,1433},{1606,9761,1285},{1663,9739,1246},{1796,9708,1286},{1172,8731,1635},{1408,8801,1488},{1314,8800,1605},
 {1408,8801,1488},{1525,8880,1460},{1848,9129,1192},{1657,9127,1379},{1942,9268,1119},{2010,9410,1058},{2045,9326,785},{2106,9410,786},
 {2173,9462,647},{2237,9496,415},{2273,9482,92},{1236,8755,1519},{1275,8826,1462},{1314,8800,1605},{1275,8826,1462},{1236,8755,1519},
 {1275,8826,1462},{1643,8966,1382},{1612,8951,1248},{1864,9121,1081},{1753,9108,1088},{2158,9426,495},{1864,9121,1081},{2050,9462,982},
 {2123,9672,891},{2145,9578,815},{2160,9783,687},{2203,9561,552},{2158,9426,495},{2226,9478,280},{2327,9537,-91},{1468,9005,1386},
 {1468,9005,1386},{1489,9075,1376},{1489,9075,1376},{1596,9127,1312},{1633,9162,1252},{1633,9162,1252},{1833,9460,1120},{1472,9790,1375},
 {1431,9841,1370},{1689,9698,1213},{1800,9646,1139},{1739,9691,1173},{1807,9597,1105},{1782,9804,1128},{1585,9083,1292},{1646,9144,1237},
 {1704,9247,1211},{1725,9230,1138},{1890,9568,1181},{1813,9591,1139},{1813,9591,1139},{1800,9646,1139},{1739,9691,1173},{1800,9646,1139},
 {2139,9845,868},{2169,9610,734},{2160,9783,687},{2190,9920,665},{2254,9791,442},{2260,9896,401},{2226,9634,464},{2272,9726,328},
 {2278,9617,262},{2162,9807,470},{2254,9791,442},{2260,9896,401},{2226,9478,280},{2237,9572,123},{2237,9572,123},{2300,9827,143},
 {2317,9834,-55},{2299,9636,58},{2272,9726,328},{2321,9728,-77},{2317,9834,-55},{2298,9612,-219},{2269,9609,-95},{2345,9719,-229},
 {2332,9816,-323},{2311,9409,-176},{2296,9541,-365},{2296,9541,-365},{2296,9541,-365},{2310,9573,-545},{2332,9816,-323},{2344,9785,-612},
 {2336,9734,-800},{2333,9521,-733},{2361,9720,-635},{2336,9734,-800},{2344,9785,-612},{2267,9488,-843},{2285,9459,-695},{2315,9522,-949},
 {2340,9662,-1027},{2314,9497,-1146},{2334,9453,-1376},{2338,9545,-1279},{2278,9617,262},{2226,9634,464},{2300,9827,143},{2317,9834,-55},
 {2344,9785,-612},{2296,9541,-365},{2285,9459,-695},{2162,9807,470},{2141,9596,474},{2202,9516,144},{2192,9627,276},{2192,9627,276},
 {2191,9784,278},{2162,9807,470},{2235,9787,99},{2243,9882,109},{2221,9537,-75},{2219,9605,7},{2245,9796,-90},{2243,9882,109},
 {2245,9796,-90},{2317,9834,-55},{2254,9427,-205},{2248,9583,-273},{2245,9796,-90},{2247,9756,-487},{2248,9595,-604},{2254,9724,-738},
 {2254,9724,-738},{2260,9510,-1161},{2226,9478,280},{2148,9517,397},{2202,9516,144},{2148,9517,397},{2296,9541,-365},{2248,9595,-604},
 {2310,9573,-545},{2260,9510,-1161},{2247,9536,-1264},{2269,9445,-1363},{2260,9510,-1161},{2269,9445,-1363},{2314,9497,-1146},{2160,9783,687},
 {2110,9856,581},{2160,9783,687},{2162,9807,470},{2254,9791,442},{2160,9783,687},{2203,9561,552},{2141,9596,474},{2226,9634,464},
 {2110,9856,581},{2254,9791,442},{2162,9807,470},{2141,9596,474},{2226,9634,464},{2162,9807,470},{2192,9627,276},{2237,9572,123},
 {2278,9617,262},{2192,9627,276},{2278,9617,262},{2191,9784,278},{2299,9636,58},{2300,9827,143},{2235,9787,99},{2272,9726,328},
 {2300,9827,143},{2300,9827,143},{2219,9605,7},{2327,9537,-91},{2269,9609,-95},{2321,9728,-77},{2245,9796,-90},{2245,9796,-90},
 {2247,9775,-199},{2345,9719,-229},{2248,9583,-273},{2338,9545,-1279},{2336,9734,-800},{2334,9453,-1376},{2293,9418,-1462},{2306,9537,-1372},
 {2285,9459,-695},{2310,9573,-545},{2248,9595,-604},{2334,9453,-1376},{2315,9522,-949},{2260,9510,-1161},{2291,9707,-925},{2340,9662,-1027},
 {2293,9418,-1462},
};
static const signed char sgNrm[SG_VERTS][3] = {
 {-121,32,23},{-104,58,44},{-116,46,25},{-122,-23,25},{-123,-23,19},{-124,-24,10},{-126,-15,11},{-127,0,10},{-125,-20,9},{-125,18,14},
 {-122,-30,18},{-119,-38,21},{-125,-17,15},{-120,-38,20},{-124,-25,16},{-126,-13,5},{-126,-4,12},{-127,-4,-4},{-127,-3,9},{-126,-13,3},
 {-127,2,9},{-127,2,4},{-126,-6,10},{-127,-3,2},{-127,-8,2},{-127,-6,-1},{-124,-28,2},{-126,-12,1},{-127,-6,1},{-127,-8,0},
 {-126,-12,-3},{-94,86,-5},{-64,107,-23},{-38,115,39},{-126,9,-9},{-126,-14,5},{-124,-26,10},{-124,-26,3},{-125,-25,4},{-126,-18,-3},
 {-127,-6,4},{-127,-9,1},{-127,2,-9},{-114,-21,53},{-117,-7,49},{-119,-15,40},{-108,-12,65},{-112,11,59},{-113,-48,34},{-116,-32,39},
 {-115,-40,35},{-124,-12,27},{-121,20,32},{-123,18,24},{-127,-5,1},{-127,2,9},{-117,-35,34},{-126,-10,10},{-104,64,35},{-102,61,44},
 {-99,71,36},{-121,-10,39},{-124,-11,24},{-102,-31,69},{-80,-17,97},{-110,-47,44},{-114,-33,45},{-107,-13,68},{-73,-12,103},{-96,-56,61},
 {-100,-64,44},{-125,-21,10},{22,-68,105},{22,-68,105},{23,-92,84},{-126,-2,14},{-122,-23,26},{-125,2,24},{-118,-39,27},{-126,-5,13},
 {-106,-4,-70},{-125,11,22},{-124,-7,-28},{-92,-8,-87},{-34,122,2},{-12,126,7},{-28,123,14},{-15,126,2},{-113,46,-36},{-75,7,-102},
 {-75,7,-102},{-122,-29,17},{-126,-13,8},{-41,22,118},{-102,7,75},{-102,7,75},{-127,-3,6},{-126,12,10},{-127,-4,7},{-127,-3,6},
 {-110,-62,14},{-125,22,2},{-126,11,-3},{-127,-1,2},{-127,-3,-4},{-127,-9,0},{-104,-71,16},{-27,123,-13},{-25,124,-14},{-25,124,-14},
 {-118,45,-18},{-58,110,-25},{-127,6,-3},{-127,10,-3},{-127,4,-4},{-126,-18,5},{-26,116,-44},{-26,116,-44},{-113,5,57},{-108,64,20},
 {-125,-16,16},{22,95,81},{22,95,81},{22,95,81},{-110,-56,29},{-110,-55,33},{-109,-56,34},{-35,80,92},{-83,32,91},{-35,80,92},
 {-84,-95,-7},{-19,-117,-45},{-69,-104,-22},{-112,-9,60},{-97,-76,30},{-95,-62,57},{-97,-68,47},{-92,-82,31},{-89,-42,80},{-79,-96,25},
 {-39,-95,75},{-24,-105,67},{-22,-98,77},{-118,-43,21},{-110,-60,23},{-74,-97,35},{-22,-102,-73},{-22,-102,-73},{-22,-102,-73},{-90,-56,70},
 {-72,-99,34},{-68,-105,23},{-76,-83,58},{-43,-118,19},{-121,32,21},{-80,98,-3},{-125,21,-7},{22,-67,106},{-90,88,-12},{-95,84,13},
 {-126,7,13},{-126,6,12},{-118,-44,14},{-73,99,-32},{-56,108,-35},{-127,-7,-5},{-85,78,53},{-119,44,10},{-126,14,8},{-126,5,17},
 {-126,-18,-2},{-96,-82,13},{-61,103,42},{-66,104,29},{-14,126,2},{-117,13,48},{-88,-50,77},{-94,-32,79},{-108,-28,60},{-101,-27,72},
 {-6,127,-1},{-5,127,-3},{-30,123,9},{-13,126,7},{-42,107,55},{-17,-122,31},{-20,-122,30},{-27,-122,23},{-24,-121,29},{0,126,19},
 {-21,109,62},{-6,124,28},{-30,-122,22},{-28,-121,26},{-25,-121,29},{-21,54,113},{-27,58,110},{-15,70,105},{-35,-113,47},{-36,-111,50},
 {-55,-74,87},{-59,-79,81},{-42,-103,61},{-47,-68,96},{-28,-50,113},{-4,46,118},{-4,69,107},{1,35,122},{31,-70,101},{45,-92,74},
 {46,-99,65},{55,-98,59},{-30,117,39},{-36,121,12},{-24,120,33},{-36,122,-1},{-37,122,2},{50,-113,32},{53,-87,76},{48,-109,44},
 {22,68,105},{20,102,73},{25,59,109},{30,86,89},{41,83,87},{40,64,102},{3,120,42},{-27,124,-2},{-27,124,-2},{56,-80,81},
 {66,-73,80},{29,-118,38},{40,-108,53},{47,-104,56},{70,69,81},{80,79,59},{82,41,88},{67,-72,80},{33,-119,29},{41,116,31},
 {-24,124,9},{60,100,51},{84,77,56},{93,46,72},{80,88,46},{107,58,35},{109,55,36},{110,54,34},{124,22,19},{122,20,28},
 {123,31,10},{120,40,13},{122,31,20},{122,-29,22},{98,-80,10},{118,-40,24},{77,-99,22},{120,-40,6},{-1,127,-9},{-1,127,-9},
 {36,121,13},{119,-41,13},{125,-24,4},{108,-65,16},{113,-55,18},{32,108,-58},{30,106,-63},{31,110,-56},{107,-61,30},{104,-64,35},
 {125,-24,2},{-68,107,6},{-32,122,-9},{-43,119,-15},{-54,114,-17},{-126,0,15},{-125,-23,7},{-126,-16,4},{-124,-26,7},{-110,-62,10},
 {-102,-74,15},{-120,-42,6},{-127,-9,5},{-126,-15,4},{-101,-76,10},{-14,-119,42},{-72,-103,17},{-14,-119,42},{-13,-121,37},{-2,118,-47},
 {-110,54,34},{-88,88,24},{-86,-40,84},{-71,45,95},{-30,102,69},{-73,-67,80},{-53,-30,112},{-8,40,120},{6,48,117},{-8,96,83},
 {-5,74,103},{-16,100,76},{20,-45,117},{16,-61,110},{14,-19,125},{16,-69,106},{15,-28,123},{0,81,98},{-31,117,39},{42,-87,82},
 {55,-69,92},{15,-118,44},{44,-79,90},{68,-83,68},{63,-79,78},{68,-67,84},{70,-67,83},{73,81,65},{34,-121,20},{71,90,55},
 {98,-55,60},{94,-51,68},{107,9,67},{102,-47,59},{118,37,27},{83,96,11},{97,80,20},{87,92,16},{121,39,9},{109,65,8},
 {116,52,9},{39,120,-11},{126,-4,17},{127,5,4},{87,-89,25},{125,-23,4},{61,-108,29},{84,-92,24},{118,-45,12},{119,-42,13},
 {126,-14,5},{121,-35,15},{72,99,-32},{54,104,-49},{115,-48,26},{112,-53,27},{114,-46,33},{115,-46,29},{-107,-41,54},{-59,51,100},
 {-68,41,99},{-35,77,95},{-61,-111,8},{-104,5,72},{-108,1,66},{-73,11,103},{-70,-16,105},{-72,-12,104},{-77,1,101},{-87,-24,89},
 {-62,11,110},{-75,-71,73},{-71,-35,99},{-66,-92,58},{-55,25,112},{-46,34,114},{-61,15,110},{-48,26,115},{-61,14,110},{-43,25,117},
 {-13,-126,11},{3,-126,12},{-11,-126,4},{-44,40,113},{-39,29,117},{10,-124,24},{-3,-117,48},{-19,5,125},{-13,-7,126},{-12,-9,126},
 {-12,-10,126},{4,-27,124},{-38,34,116},{-42,12,119},{-8,-18,126},{-7,-12,126},{10,-6,126},{-104,63,37},{-107,59,34},{-85,70,64},
 {4,4,127},{24,-6,125},{1,5,127},{-57,63,95},{-27,27,121},{-22,-102,-73},{-124,25,-10},{-58,-112,16},{-21,-124,19},{-21,-124,19},
 {-114,-45,35},{-75,-98,29},{-43,-116,27},{-120,-38,20},{-118,-42,24},{-111,-57,24},{-127,-9,6},{-127,4,-4},{-127,0,5},{-127,-6,9},
 {-14,94,85},{-14,94,85},{-14,94,85},{-126,-15,6},{-127,-4,4},{-126,-12,12},{-124,-16,20},{-127,-1,9},{-126,-5,12},{-127,0,4},
 {-126,-17,0},{-126,-10,9},{-127,-11,-1},{-127,-2,4},{-110,-17,62},{-118,-5,47},{-126,-6,18},{-124,-26,-3},{-127,1,10},{-126,-8,11},
 {-126,1,14},{-120,-13,39},{-125,-19,9},{-126,12,-4},{-127,3,-3},{-127,0,-2},{-127,-5,7},{-21,-124,19},{-126,-12,-2},{-109,-5,64},
 {-115,15,52},{-112,-8,60},{-117,-22,43},{-122,-30,18},{-127,-6,-1},{-2,118,-47},{-2,118,-47},{-2,118,-47},{-29,113,51},{-29,113,51},
 {-29,113,51},{-116,49,18},{-122,33,15},{-125,18,14},{-115,-49,21},{-110,-62,11},{-115,-53,12},{-74,-13,103},{-58,-19,112},{-93,27,82},
 {-78,-21,98},{-65,-21,107},{-78,3,100},{-86,25,90},{-88,34,85},{-78,34,94},{-31,5,123},{-91,-34,81},{-74,15,102},{-89,-35,84},
 {-68,-2,107},{-55,44,105},{-80,-48,86},{-47,28,115},{-78,-72,70},{-87,-51,77},{-53,1,116},{-50,11,116},{-53,27,112},{-49,22,115},
 {-41,54,107},{-43,59,104},{-34,70,100},{-47,27,115},{-47,28,115},{-48,36,112},{-47,42,110},{-54,34,110},{-39,-5,121},{-44,20,118},
 {-33,45,114},{-27,43,116},{-33,45,114},{-28,-56,111},{-34,21,121},{10,-42,119},{19,-24,123},{-16,-3,126},{-41,-5,120},{-10,34,122},
 {-28,-10,123},{-87,56,74},{-12,-2,126},{-49,9,117},{-114,-12,55},{-91,22,86},{-102,-8,75},{-105,-1,72},{-111,4,61},{-81,7,97},
 {-81,6,98},{-81,7,97},{-63,48,99},{-101,11,77},{-118,-2,48},{-103,6,74},{-120,-9,42},{-126,-6,-16},{-119,7,43},{-80,8,99},
 {-119,5,44},{-99,-7,79},{-84,-9,95},{-82,-11,96},{-84,-7,95},{-74,8,103},{-77,8,101},{-77,7,101},{-84,-6,95},{-77,23,98},
 {-104,-38,62},{-103,-28,68},{-106,-67,20},{-109,-39,52},{-102,-67,35},{-83,-3,96},{-110,-24,59},{-122,-20,28},{-78,8,100},{-79,8,99},
 {-81,4,98},{-86,-10,93},{-80,5,98},{-82,-24,94},{-90,-19,88},{-79,-39,91},{-94,7,85},{-77,-11,101},{-69,-8,107},{-75,-9,102},
 {-81,18,96},{-74,-4,103},{-77,23,98},{-90,5,89},{-80,-11,98},{-80,-10,98},{-75,-17,101},{-74,-22,101},{-62,-110,-12},{-95,-65,53},
 {-59,-8,112},{-63,-8,110},{-58,-9,113},{-29,-123,15},{-43,-111,45},{-17,-126,5},{20,-46,117},{-98,71,-38},{-125,-5,20},{-73,32,99},
 {-87,10,92},{-74,30,99},{-19,-115,51},{12,-108,65},{-33,-33,118},{-91,46,76},{-74,70,76},{-70,103,26},{-123,-20,23},{-124,-20,20},
 {-125,-18,-9},{-101,20,74},{-82,-6,97},{-88,-90,-20},{-108,-60,31},{-105,-67,25},{-103,-59,45},{-106,-66,20},{-99,48,63},{-94,-2,85},
 {-97,-80,15},{-104,-66,31},{-92,1,87},{-101,-17,75},{-91,4,89},{-106,-32,62},{-61,84,73},{-61,57,96},{-66,10,108},{-57,78,83},
 {-58,58,97},{-57,-6,113},{-57,53,100},{-61,10,111},{-53,32,111},{-51,5,116},{-59,57,97},{-50,30,113},{-48,30,114},{-45,27,115},
 {-50,10,116},{-50,26,114},{-46,18,117},{-46,29,115},{-42,26,117},{-34,26,120},{-51,-12,116},{-46,-57,104},{-27,-46,115},{-22,-96,81},
 {-3,-27,124},{-18,-55,113},{2,-8,127},{14,-30,123},{-79,81,57},{-90,-23,86},{-101,-48,59},{-70,-33,101},{-37,-1,121},{-25,6,124},
 {-6,55,114},{-72,16,104},{-103,-64,39},{-59,90,67},{-83,-13,95},{-82,-82,52},{-60,-28,109},{-32,-107,60},{-44,53,106},{-50,-23,114},
 {-47,-70,95},{-53,-41,108},{-25,-60,109},{7,-102,76},{-18,-79,98},{-19,-66,107},{-3,43,119},{3,-21,125},{-1,-21,125},{13,-57,113},
 {54,-68,92},{31,-79,94},{34,-35,117},{-124,-23,-15},{-110,-27,57},{-35,-4,122},{-116,21,-48},{-87,-90,-20},{-82,-92,-32},{-75,-93,-42},
 {-97,-58,58},{-106,-62,33},{-85,-91,-24},{-92,-87,-4},{-102,-69,33},{-97,-82,-2},{-100,-75,20},{-76,-101,-13},{-69,-107,7},{-93,-86,6},
 {-93,-86,-4},{-63,-110,-3},{-41,-119,-17},{-37,-122,4},{-56,-113,-16},{-58,15,112},{-81,-63,74},{-40,-120,8},{-63,-99,49},{-35,69,101},
 {-2,-127,5},{6,-127,9},{22,-125,3},{-67,-17,107},{-9,-119,43},{-1,-122,34},{-19,-116,49},{-30,97,77},{-20,-114,52},{-27,-117,40},
 {-25,-118,38},{-27,-118,40},{-28,-118,38},{-30,-119,32},{-32,-120,24},{-33,-120,26},{-49,-106,50},{-35,-119,29},{-52,-101,56},{-23,12,124},
 {-24,10,124},{-22,7,125},{-52,-75,88},{-55,-95,65},{-66,-102,38},{-49,-58,102},{-46,-39,112},{-48,-13,117},{-40,-41,114},{-68,105,-19},
 {-91,80,-39},{-110,32,-54},{2,-124,29},{-35,-24,120},{-11,27,124},{-5,42,120},{-16,14,125},{-5,39,121},{-24,-2,125},{-3,22,125},
 {13,68,106},{21,66,106},{36,77,94},{54,59,99},{64,33,104},{66,24,106},{-81,3,98},{-73,9,104},{-42,39,113},{-36,14,121},
 {-32,4,123},{-7,13,126},{-6,6,127},{-2,-17,126},{-2,-3,127},{-38,-4,121},{-34,9,122},{-2,-33,123},{16,6,126},{-90,-50,75},
 {-66,-32,103},{-65,-58,93},{-10,-38,121},{-51,-24,114},{14,24,124},{14,-7,126},{61,22,109},{50,8,117},{9,37,121},{29,5,124},
 {47,9,118},{1,-47,118},{30,7,123},{49,27,114},{-46,-44,110},{23,13,124},{11,-20,125},{24,58,110},{18,41,119},{22,51,114},
 {26,70,103},{39,90,81},{34,89,84},{-21,11,125},{-81,-17,96},{-126,-9,-12},{-106,-68,18},{-42,68,99},{-9,99,78},{-9,99,78},
 {-1,116,52},{-85,-95,-1},{-125,-5,-20},{-103,70,24},{-78,99,14},{-45,119,5},{-2,-125,23},{-1,-124,27},{1,-124,29},{-72,104,-4},
 {-89,88,23},{-24,124,6},{-55,100,55},{-45,108,49},{0,-124,29},{3,-123,30},{1,-124,29},{-87,89,23},{-54,98,60},{-58,105,41},
 {-57,110,27},{-52,91,72},{-30,123,2},{-41,-112,42},{13,85,94},{6,71,105},{-83,-5,96},{-83,-2,96},{-82,1,97},{-82,0,97},
 {-79,5,99},{-79,-8,99},{-81,-5,98},{-79,0,100},{-76,6,102},{-77,7,101},{-70,-5,106},{-73,-1,104},{-71,6,105},{-65,5,109},
 {-71,8,105},{-66,9,108},{-65,-8,109},{-61,-7,111},{-67,-7,108},{-59,-4,112},{-63,10,110},{-57,11,113},{-66,10,108},{-55,-3,114},
 {-61,0,111},{-57,2,114},{-52,13,115},{-54,14,114},{-57,-9,113},{-54,-9,114},{-56,-7,114},{-58,13,112},{-48,-11,117},{-49,-10,117},
 {-45,-11,118},{-49,5,117},{-47,11,117},{-54,9,115},{-57,8,113},{-51,15,116},{-46,13,118},{-41,-12,119},{-38,-9,121},{-38,-12,121},
 {-48,-6,118},{-37,-4,121},{-41,2,120},{-40,8,120},{-39,12,120},{-48,16,116},{-83,-1,96},{-70,9,105},{-70,10,106},{-61,12,111},
 {-55,13,114},{-84,61,73},{-83,46,84},{-125,12,22},{54,-69,92},{54,-69,92},{20,-115,50},{2,-125,24},{2,-125,24},{-54,3,115},
 {-63,11,110},{-61,12,111},{-58,13,112},{-64,12,109},{-55,16,114},{-53,16,114},{-53,16,114},{-45,17,117},{-43,15,119},{-36,15,121},
 {-36,16,121},{-40,17,119},{-37,81,91},{-36,-76,95},{-34,115,42},{31,-60,107},{9,25,124},{3,72,104},{10,56,114},{-67,64,87},
 {-35,-121,18},{-35,-121,18},{-44,31,115},{-46,-61,101},{-3,6,127},{-11,30,123},{-15,-21,124},{-12,-8,126},{-24,-38,119},{-38,-36,116},
 {-70,51,92},{-53,92,70},{-52,9,115},{-50,70,93},{21,-124,17},{24,-76,99},{36,-118,32},{42,-99,68},{47,-111,41},{35,-88,85},
 {75,-79,65},{99,-60,52},{116,-47,21},{81,-43,88},{-32,15,122},{-44,36,114},{-67,-10,107},{-68,-20,106},{-49,-7,117},{-53,-10,115},
 {-47,28,114},{-50,24,114},{-44,17,118},{-34,0,122},{-31,-4,123},{-35,-11,122},{-28,0,124},{-33,6,122},{-34,12,122},{-29,-8,123},
 {-34,-10,122},{-30,-10,123},{-29,-8,123},{-27,-4,124},{-27,-7,124},{-26,-2,124},{-23,3,125},{-27,5,124},{-30,12,123},{-27,13,124},
 {-27,4,124},{-22,-2,125},{-25,-6,124},{-26,-7,124},{-23,-5,125},{-22,-4,125},{-20,-1,125},{-16,-4,126},{-21,1,125},{-17,2,126},
 {-20,4,125},{-58,12,112},{27,-16,123},{6,-2,127},{-9,-1,127},{-26,1,124},{59,41,105},{82,56,79},{81,27,94},{92,18,86},
 {103,8,73},{56,3,114},{22,-5,125},{69,24,104},{-75,-7,102},{-97,34,75},{-97,37,73},{13,26,124},{20,1,125},{20,-2,125},
 {20,0,125},{78,-39,92},{95,-65,53},{-50,-46,107},{4,0,127},{-38,-14,120},{48,39,111},{71,52,92},{16,25,123},{20,-5,125},
 {21,0,125},{18,-5,126},{20,-3,125},{21,1,125},{20,1,125},{21,3,125},{22,3,125},{22,2,125},{40,-2,120},{49,33,112},
 {16,43,118},{22,-8,125},{24,-8,124},{23,-4,125},{25,-11,124},{27,-5,124},{29,-9,123},{23,1,125},{27,-1,124},{28,8,124},
 {24,7,124},{23,4,125},{33,-11,122},{34,-6,122},{32,1,123},{27,3,124},{30,11,123},{33,13,122},{33,14,122},{37,-14,121},
 {35,-12,122},{33,-14,122},{42,-11,119},{39,-10,120},{32,3,123},{34,9,122},{38,11,121},{43,4,120},{37,14,121},{42,15,119},
 {14,49,116},{23,45,116},{39,-13,120},{43,-11,119},{48,15,116},{45,-11,118},{49,-10,117},{47,-6,118},{47,1,118},{51,5,116},
 {46,7,118},{50,10,116},{43,17,118},{47,20,116},{49,-16,116},{58,-29,109},{53,-14,115},{44,-30,115},{44,-26,116},{54,-10,115},
 {54,-10,114},{55,-7,114},{57,-3,114},{52,-4,116},{54,0,115},{55,0,114},{58,4,113},{56,10,113},{52,19,114},{55,17,113},
 {68,-31,103},{60,-17,111},{37,-42,114},{50,-25,114},{38,-54,109},{45,50,108},{27,51,113},{79,-30,95},{73,-16,102},{75,-18,101},
 {93,-57,66},{71,-9,105},{72,3,105},{77,23,98},{99,-44,67},{99,-18,77},{97,-15,81},{86,1,94},{80,-19,97},{96,-2,83},
 {94,24,82},{102,-11,75},{110,-12,62},{108,18,64},{-35,-13,121},{-34,-13,122},{-36,-12,121},{-33,14,122},{-40,-37,115},{15,-46,117},
 {22,-62,109},{29,-67,104},{-7,62,111},{31,-64,105},{-51,-39,110},{-7,-7,127},{-101,73,23},{-101,73,23},{-101,73,23},{7,0,127},
 {4,-2,127},{-52,9,116},{4,4,127},{-3,-4,127},{44,19,117},{4,0,127},{-10,12,126},{-2,-4,127},{-16,1,126},{-28,3,124},
 {-1,5,127},{33,9,122},{11,2,126},{7,-1,127},{-35,2,122},{-19,-10,125},{-84,-35,88},{-23,-12,124},{-100,-64,45},{-13,7,126},
 {-23,-39,119},{-4,-5,127},{-36,9,121},{-17,24,123},{-17,-30,122},{-16,-28,123},{-42,-30,116},{4,-12,126},{-5,-14,126},{-17,-8,126},
 {-9,-8,126},{-60,-59,95},{-54,-40,108},{-81,-59,78},{-68,-47,96},{-8,-8,127},{13,2,126},{55,46,105},{-4,-5,127},{-2,17,126},
 {2,1,127},{11,34,122},{-2,11,127},{9,-18,125},{20,30,122},{7,-23,125},{1,-40,121},{8,38,121},{21,27,122},{38,18,120},
 {35,-3,122},{28,12,123},{12,-15,126},{29,-7,123},{35,22,120},{45,-5,119},{37,5,121},{38,17,120},{39,-7,121},{38,-13,120},
 {16,-108,64},{19,-114,52},{39,-10,120},{113,2,-57},{113,2,-57},{113,2,-57},{53,-14,114},{51,-33,112},{52,13,115},{60,-8,112},
 {57,6,113},{57,-30,110},{51,-53,104},{66,15,108},{63,15,110},{70,-17,104},{71,-26,102},{76,25,99},{82,1,97},{79,-33,94},
 {72,-59,86},{-32,15,122},{29,-51,113},{4,-103,74},{27,-43,116},{4,-5,127},{-99,22,76},{-100,55,56},{30,-108,60},{30,-108,60},
 {-20,4,125},{-23,-5,125},{-17,3,126},{-1,60,112},{45,-119,1},{42,-113,41},{48,-116,19},{40,-108,54},{25,-88,88},{36,-79,92},
 {-33,-19,121},{9,-41,120},{13,-61,111},{-1,-42,120},{21,-64,107},{-52,-87,77},{-15,-18,125},{-22,-5,125},{40,-23,118},{30,-22,121},
 {70,-21,104},{49,5,117},{-23,-9,125},{-37,-23,119},{-27,-34,119},{-10,-6,126},{-4,6,127},{-21,-29,122},{-5,-5,127},{-2,4,127},
 {21,0,125},{-7,-7,127},{-4,16,126},{20,-4,125},{21,-2,125},{21,2,125},{24,-9,124},{12,49,117},{30,-14,122},{35,-95,76},
 {56,-113,14},{57,-107,36},{71,-104,18},{-59,45,103},{-99,44,67},{-102,52,55},{4,-42,120},{42,-85,84},{70,-104,20},{66,-107,18},
 {-96,66,50},{-89,64,64},{-102,35,67},{48,-117,7},{64,-106,28},{54,-102,53},{50,-93,70},{72,-102,23},{55,-94,65},{44,-85,83},
 {-14,-27,123},{6,-44,119},{81,-97,9},{80,-97,17},{63,-100,47},{65,-91,59},{-89,65,64},{78,-100,5},{78,-100,5},{75,90,49},
 {75,90,49},{75,90,49},{-65,12,109},{-58,11,113},{-98,-3,81},{-17,44,118},{-7,7,127},{2,64,110},{-87,-26,89},{-47,-21,116},
 {0,-1,127},{-21,-6,125},{-88,-26,88},{-53,-17,114},{-53,-45,106},{-61,-95,58},{-107,16,67},{-15,-11,126},{-15,-12,126},{-17,5,126},
 {-90,-29,85},{-25,-16,124},{-17,4,126},{-41,-61,103},{-28,-42,116},{30,-92,82},{4,-23,125},{-34,-76,96},{-49,-76,89},{-83,-76,58},
 {-94,-55,65},{-92,-83,29},{-78,-30,95},{7,4,127},{-67,-5,108},{-23,-47,116},{-97,-55,61},{-82,-30,92},{5,-27,124},{-43,20,118},
 {-105,-68,18},{73,97,37},{65,91,60},{81,63,75},{-17,-66,107},{-23,-112,56},{56,86,75},{21,11,125},{-13,-126,10},{-23,-125,-2},
 {-16,-124,24},{-22,-125,9},{47,32,113},{57,10,113},{58,11,113},{59,16,111},{94,-18,83},{98,-19,79},{91,-14,87},{80,22,96},
 {54,57,100},{99,14,78},{74,38,96},{121,-21,32},{124,9,24},{123,4,32},{-74,-61,84},{15,-27,123},{3,-33,123},{12,-91,88},
 {19,-74,102},{35,-18,121},{34,-31,118},{46,-118,4},{42,-120,-7},{5,12,126},{6,-1,127},{40,53,108},{61,-111,9},{44,50,108},
 {58,18,111},{55,41,107},{74,-13,102},{74,-104,1},{93,-80,33},{86,-62,70},{92,-64,59},{98,-41,70},{92,-79,39},{83,-96,-6},
 {107,-66,20},{98,-77,23},{107,-66,16},{123,21,22},{124,19,16},{123,19,25},{127,2,3},{127,-1,5},{120,-34,-23},{122,-29,-19},
 {125,-22,-10},{78,-41,92},{79,-27,96},{80,-17,98},{86,-32,88},{52,7,116},{90,-5,89},{80,7,98},{94,-79,31},{101,-42,65},
 {96,-18,81},{98,-76,27},{99,-34,72},{97,52,63},{80,43,89},{88,5,92},{77,-43,91},{103,-24,71},{89,91,4},{100,39,67},
 {109,31,58},{88,-14,91},{75,-55,87},{121,-26,27},{117,-8,49},{101,12,76},{116,-3,53},{108,29,61},{101,4,77},{92,-38,79},
 {84,-50,81},{102,20,74},{106,-4,70},{106,-7,69},{106,-23,67},{111,9,62},{108,-1,67},{113,19,55},{112,4,59},{108,-7,66},
 {109,-7,65},{107,-21,65},{113,24,52},{118,20,41},{114,-14,55},{121,-11,36},{-48,-19,116},{99,58,54},{73,52,90},{55,40,107},
 {65,63,89},{70,78,72},{-24,-124,-8},{-27,-124,-8},{-15,-125,-16},{-8,-126,-8},{-4,-126,-13},{-5,-127,-7},{6,-126,-16},{91,67,59},
 {-86,-85,38},{-88,-53,75},{49,32,112},{-90,-88,20},{-66,-108,10},{-76,-100,17},{54,42,107},{41,102,63},{45,87,81},{-79,-84,54},
 {-50,-117,5},{-65,-108,15},{-68,-106,21},{-40,-86,84},{-28,-75,98},{20,0,125},{20,-3,125},{-104,-72,14},{-101,-66,40},{-102,-61,46},
 {-96,-73,39},{-96,-59,59},{-3,-53,115},{-67,-106,21},{39,-2,121},{-94,19,83},{-31,23,121},{-75,11,102},{-12,97,82},{-33,119,30},
 {-26,114,50},{33,-118,34},{38,-117,32},{22,-117,44},{39,17,120},{27,-112,54},{23,-104,70},{28,-117,40},{31,-105,64},{35,-87,86},
 {25,-104,69},{39,-77,94},{30,-94,80},{101,-71,31},{97,-80,18},{84,-93,19},{82,-95,20},{49,-115,24},{63,-109,17},{38,-118,29},
 {32,-118,33},{34,-117,35},{33,-119,30},{35,-119,27},{25,-120,35},{35,-99,72},{9,-117,49},{4,-124,28},{18,-110,60},{27,124,9},
 {42,117,27},{53,103,53},{10,-121,37},{3,-120,41},{-1,-120,43},{-22,-115,50},{-29,-113,49},{-26,-114,50},{-5,-101,77},{82,-6,97},
 {84,-4,95},{0,88,92},{55,-111,27},{24,71,102},{15,124,21},{21,121,33},{16,-3,126},{39,25,118},{40,4,120},{39,0,121},
 {40,74,95},{41,38,114},{44,23,117},{44,23,117},{46,-1,118},{39,13,120},{46,5,118},{44,-11,119},{48,11,117},{47,30,114},
 {48,-20,116},{55,14,113},{63,-5,110},{58,-8,113},{61,2,111},{58,15,112},{56,17,113},{63,0,110},{72,-22,102},{60,-9,111},
 {57,-9,113},{65,-9,109},{62,-9,110},{62,-9,110},{61,-4,111},{64,10,110},{64,13,109},{60,15,111},{63,14,109},{63,30,106},
 {67,38,101},{65,-10,109},{67,-9,107},{70,-9,106},{73,-9,104},{68,-7,107},{71,-1,105},{79,-7,99},{64,7,110},{70,5,106},
 {70,9,106},{67,11,107},{72,10,104},{73,9,103},{37,116,36},{21,125,-10},{68,80,71},{91,-6,88},{74,-10,103},{78,-10,100},
 {79,-9,99},{82,-8,97},{78,-5,100},{78,1,101},{83,-5,96},{77,6,101},{75,8,102},{79,6,99},{75,47,91},{82,3,97},
 {86,6,93},{25,77,98},{105,-31,65},{85,15,93},{82,-8,97},{84,-8,95},{85,-7,94},{85,-4,94},{85,-2,95},{84,0,95},
 {84,0,95},{81,5,98},{83,5,96},{84,2,95},{85,2,95},{21,0,125},{23,3,125},{-24,-38,119},{-37,-23,119},{-48,-35,112},
 {-80,19,96},{-52,14,115},{-44,10,119},{-3,31,123},{68,-105,20},{68,-105,20},{13,41,119},{8,38,121},{18,57,112},{37,18,120},
 {29,28,120},{36,18,121},{-13,126,5},{-13,126,5},{-5,-115,53},{38,-42,114},{-3,-124,27},{47,-37,112},{58,25,110},{37,-73,97},
 {49,-38,111},{76,-13,101},{42,19,118},{46,20,117},{48,21,116},{61,16,110},{64,15,109},{68,14,106},{72,12,104},{82,8,97},
 {79,9,99},{85,1,95},{84,3,95},{15,-125,-19},{2,-126,-15},{21,-123,-22},{31,-120,-27},{34,-119,-28},{37,-118,-29},{39,-117,-30},
 {36,-117,-34},{47,-117,-19},{65,-5,109},{73,-92,47},{50,-116,-6},{63,-109,17},{-68,39,100},{-68,39,100},{-68,39,100},{83,-53,81},
 {75,-80,63},{77,-96,30},{61,-110,-18},{71,-105,3},{93,-83,24},{78,-100,-9},{24,22,123},{-33,11,122},{65,0,109},{102,-70,30},
 {71,-95,-45},{68,-104,-26},{71,-96,-43},{89,-89,-15},{73,-96,-40},{103,-55,50},{91,-88,-10},{83,-91,-31},{91,-85,-25},{-56,73,88},
 {-56,73,88},{-56,73,88},{113,-8,-58},{104,35,-64},{103,-11,-73},{127,-1,-7},{83,-75,60},{76,-11,101},{73,-10,103},{82,-10,96},
 {86,-9,93},{84,-9,95},{85,-4,94},{80,-30,94},{94,85,-5},{123,-13,29},{108,-1,67},{-33,6,123},{-32,17,122},{-28,30,120},
 {118,11,47},{71,43,96},{85,-2,95},{20,123,26},{19,125,10},{35,121,15},{42,108,53},{67,42,99},{63,104,37},{78,100,11},
 {76,97,-29},{62,-71,84},{69,-103,28},{73,-61,84},{60,13,111},{73,-104,-2},{100,-49,61},{91,-71,52},{107,-43,54},{110,-22,59},
 {113,0,59},{116,-38,36},{118,-37,27},{123,-21,26},{125,1,20},{67,-14,107},{67,-10,107},{58,-113,10},{55,-114,0},{48,-117,5},
 {63,-109,20},{93,-77,40},{78,-100,6},{35,75,97},{57,55,99},{122,-9,35},{104,-33,65},{114,-26,49},{121,-12,37},{120,-24,36},
 {120,28,30},{123,-18,26},{119,-34,28},{123,-24,21},{126,-3,17},{66,-108,-10},{65,-23,106},{46,0,118},{72,-104,-13},{75,-102,-12},
 {93,-86,3},{88,-92,-9},{-66,24,106},{56,105,44},{71,45,95},{94,79,32},{78,22,98},{26,-79,96},{101,19,74},{83,7,96},
 {96,-74,38},{102,-34,68},{98,-81,5},{105,-32,63},{-65,-25,106},{-65,-25,106},{85,87,-38},{89,39,81},{91,88,11},{96,75,35},
 {123,4,31},{122,-27,24},{122,19,30},{122,18,31},{114,34,45},{121,37,16},{120,-6,40},{125,5,23},{122,-30,20},{114,20,52},
 {116,23,47},{123,8,30},{125,-2,24},{120,-38,17},{123,-27,16},{125,20,14},{123,30,14},{125,-12,20},{124,12,26},{123,30,14},
 {126,9,17},{127,-9,5},{125,-12,19},{127,8,1},{127,4,7},{127,-5,0},{127,3,4},{127,-5,-1},{126,7,9},{127,-7,6},
 {125,-19,8},{126,-18,6},{125,-20,6},{125,-21,1},{127,-3,5},{127,-7,3},{126,-14,5},{123,-30,-2},{118,-47,-2},{119,-44,-2},
 {126,-17,1},{120,-38,13},{122,-32,14},{125,-20,1},{123,-23,19},{116,-5,51},{119,38,20},{125,17,17},{127,4,4},{125,17,11},
 {123,-30,-13},{115,7,53},{123,-11,29},{125,13,22},{122,-27,24},{124,-16,23},{125,-10,20},{120,7,42},{126,-10,16},{125,15,13},
 {126,4,16},{125,-12,19},{126,0,15},{100,-71,31},{76,-98,28},{65,-106,24},{127,-5,-5},{127,-6,3},{125,-10,18},{127,-10,5},
 {127,-2,-3},{123,-30,7},{126,-17,5},{124,-24,7},{112,53,29},{122,10,34},{115,50,21},{123,-7,32},{61,101,47},{65,105,-28},
 {65,105,-28},{126,-16,3},{119,-37,23},{123,-25,22},{86,90,-26},{105,65,-28},{45,113,-36},{-24,47,116},{-13,65,109},{8,79,99},
 {101,56,53},{107,46,51},{110,47,43},{35,-98,-73},{35,-98,-73},{35,-98,-73},{-5,-117,49},{-5,-117,49},{-5,-117,49},{105,-4,71},
 {92,1,88},{91,2,88},{120,-34,24},{112,-58,13},{120,-36,19},{20,-1,125},{20,-1,125},{40,67,100},{47,49,-108},{47,49,-108},
 {47,49,-108},{79,87,48},{97,76,31},{126,10,12},{47,49,-108},{24,8,-124},{24,8,-124},{24,8,-124},{24,8,-124},{126,13,14},
 {11,-46,118},{11,-46,118},{11,-46,118},{126,-16,0},{124,-28,8},{125,-20,8},{123,-23,20},{124,-21,15},{126,-6,-11},{127,-3,7},
 {127,5,-2},{120,-37,19},{33,122,-15},{45,113,-36},{127,-7,5},{127,3,-8},{104,-60,41},
};
static const unsigned char sgLens[SG_VERTS] = { // 1 = green lens, 0 = frame (the colour you pick)
 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,1,1,0,0,0,0,0,0,0,1,0,0,1,1,1,1,1,1,1,0,0,0,0,0,0,1,0,0,1,1,
 1,0,0,0,0,0,0,1,1,1,0,0,0,0,1,1,0,0,0,0,1,1,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,1,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
 0,0,0,0,0,0,1,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,
 1,1,1,1,1,1,1,1,1,1,1,0,0,0,0,0,0,0,0,0,1,1,1,1,1,1,1,1,1,1,1,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
 0,0,0,0,0,0,1,0,0,1,0,0,0,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,0,1,1,1,1,1,1,1,1,1,1,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,1,
 1,0,0,0,0,0,0,0,0,1,1,1,1,1,1,1,1,1,0,0,0,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,0,0,1,1,1,1,1,1,1,1,
 1,1,1,1,0,0,0,0,0,1,1,1,1,1,1,1,1,1,1,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,1,1,0,0,0,0,0,0,0,0,0,0,0,0,0,
 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,
 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,0,0,0,0,0,1,1,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,0,0,0,0,0,0,0,0,0,
 1,0,0,1,1,1,1,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,0,0,0,0,1,
 0,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,0,0,1,1,1,1,0,0,1,
 1,1,1,1,1,1,1,1,1,0,0,1,1,1,1,1,1,1,1,1,1,1,1,1,0,0,0,0,1,1,1,1,1,1,1,1,1,1,0,1,0,0,0,0,1,1,1,1,1,1,1,1,1,1,1,1,1,0,0,0,
 0,0,0,0,0,0,0,0,0,1,0,1,0,0,0,0,0,0,0,0,0,0,1,1,1,1,1,1,1,1,1,1,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,1,1,1,1,1,0,0,0,0,0,0,0,0,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
};
static const unsigned short sgTri[SG_TRIS][3] = {
 {0,1,2},{3,4,5},{3,6,4},{4,6,5},{6,7,8},{0,2,9},{10,11,4},{5,10,4},
 {10,5,12},{10,12,13},{14,12,15},{12,16,17},{18,16,12},{17,16,19},{20,21,22},{22,21,23},
 {21,24,23},{23,19,25},{19,26,27},{28,29,30},{31,32,33},{25,26,34},{35,36,37},{37,38,35},
 {39,38,37},{35,38,25},{35,25,40},{25,41,40},{42,40,41},{43,44,45},{46,47,44},{48,49,50},
 {45,51,49},{44,52,45},{44,47,52},{45,53,54},{51,54,55},{51,55,56},{50,57,3},{52,1,0},
 {58,59,60},{50,3,61},{4,61,62},{63,64,65},{65,64,66},{65,66,48},{64,43,66},{64,67,43},
 {67,44,43},{44,67,46},{67,68,46},{48,66,49},{66,43,49},{69,63,70},{70,63,65},{3,71,6},
 {72,73,74},{75,76,77},{71,78,79},{80,54,81},{80,82,83},{84,85,86},{85,84,87},{71,3,4},
 {71,4,6},{4,7,6},{6,75,76},{4,5,7},{0,7,9},{88,89,90},{11,10,91},{7,16,9},
 {10,92,8},{93,94,95},{18,19,16},{13,15,10},{13,22,15},{10,15,12},{12,15,17},{12,17,18},
 {17,19,18},{96,22,97},{17,21,19},{22,23,20},{20,21,98},{20,23,21},{23,26,21},{99,26,100},
 {101,102,103},{23,104,26},{104,105,26},{26,105,34},{37,35,30},{104,35,105},{35,40,105},{49,45,43},
 {45,54,44},{44,54,53},{50,51,49},{62,51,56},{51,62,55},{45,51,54},{66,67,64},{66,43,67},
 {67,43,46},{46,43,44},{48,50,66},{50,49,66},{70,106,65},{84,86,87},{86,85,87},{107,108,109},
 {110,111,112},{113,111,114},{25,105,115},{32,116,117},{1,118,119},{11,10,13},{13,22,120},{121,122,123},
 {106,65,124},{106,125,126},{127,128,129},{130,131,132},{133,48,50},{134,70,106},{135,69,136},{69,134,137},
 {70,134,69},{138,135,139},{140,141,142},{4,11,91},{143,144,145},{146,147,148},{134,126,106},{135,137,70},
 {137,69,70},{70,69,135},{70,137,134},{149,150,139},{139,150,151},{152,153,150},{154,155,156},{73,72,157},
 {3,71,78},{84,87,158},{159,160,7},{9,16,161},{16,24,161},{19,21,162},{163,164,111},{105,40,41},
 {164,117,116},{41,42,165},{47,52,59},{59,60,166},{47,59,166},{167,168,169},{108,109,111},{26,170,171},
 {172,173,174},{166,60,173},{175,176,177},{178,179,176},{174,180,181},{182,174,181},{183,180,184},{180,183,181},
 {185,186,187},{185,188,186},{189,190,191},{192,193,194},{195,196,197},{198,199,200},{198,200,201},{202,203,204},
 {205,206,207},{208,209,210},{210,209,211},{212,213,214},{213,215,216},{217,218,219},{220,221,222},{223,224,225},
 {226,227,228},{229,230,231},{231,232,233},{234,235,236},{231,237,238},{239,240,241},{241,242,243},{244,245,246},
 {247,248,249},{250,251,252},{253,254,255},{254,256,257},{258,259,260},{256,261,262},{263,264,261},{265,266,267},
 {268,269,270},{271,272,273},{273,272,274},{275,276,19},{277,278,100},{276,279,100},{280,279,26},{26,279,171},
 {281,171,279},{282,283,284},{285,286,287},{285,287,288},{117,116,289},{166,173,59},{59,173,60},{60,173,290},
 {119,291,272},{181,183,182},{182,183,174},{176,292,177},{183,180,174},{293,294,184},{188,186,295},{190,294,189},
 {294,189,191},{192,193,187},{194,198,193},{201,203,296},{297,298,299},{300,301,299},{302,303,304},{305,210,306},
 {301,307,308},{219,309,310},{309,311,312},{231,313,314},{315,313,316},{234,236,317},{318,238,313},{319,242,241},
 {241,242,244},{313,320,321},{242,246,322},{321,320,323},{246,324,245},{325,326,327},{328,248,251},{329,330,331},
 {332,254,333},{254,334,257},{259,331,260},{254,257,335},{256,336,337},{338,339,340},{340,339,341},{342,343,267},
 {344,345,346},{346,345,347},{346,347,344},{61,50,348},{349,350,351},{135,139,137},{139,352,137},{4,61,79},
 {133,353,354},{355,356,357},{358,357,359},{360,361,356},{362,363,361},{364,365,366},{365,367,368},{365,369,367},
 {370,371,372},{373,374,365},{365,374,369},{375,376,371},{377,378,374},{378,377,379},{380,379,381},{379,382,383},
 {379,384,385},{384,386,385},{387,388,389},{386,390,391},{386,392,390},{390,393,394},{146,148,395},{104,37,396},
 {102,396,101},{397,398,399},{400,401,402},{403,404,405},{406,407,408},{407,409,7},{406,409,407},{8,7,409},
 {7,18,16},{7,409,16},{410,411,412},{16,161,413},{92,18,414},{415,416,18},{18,276,414},{414,417,418},
 {97,98,419},{276,100,420},{414,98,417},{417,98,101},{420,100,279},{421,420,279},{101,98,279},{101,279,422},
 {423,283,115},{423,115,165},{179,178,424},{425,57,78},{79,426,409},{427,428,429},{79,430,426},{430,431,426},
 {11,432,414},{101,433,434},{435,433,396},{37,396,282},{396,422,282},{37,282,436},{436,282,40},{398,437,399},
 {282,283,423},{92,414,438},{92,438,276},{18,92,276},{161,18,276},{418,417,101},{418,101,419},{276,438,279},
 {414,101,98},{101,396,433},{422,282,284},{423,282,436},{423,42,165},{439,425,78},{154,440,155},{424,431,441},
 {79,409,430},{442,430,431},{430,409,426},{4,443,79},{79,443,444},{79,407,409},{409,161,426},{11,432,444},
 {418,414,443},{12,91,432},{16,18,409},{409,18,161},{16,276,18},{15,17,414},{17,438,414},{414,276,438},
 {280,171,279},{445,446,447},{448,449,450},{451,452,453},{17,21,438},{454,455,456},{436,40,35},{68,457,458},
 {68,459,47},{460,459,68},{459,166,47},{68,47,46},{460,461,462},{460,462,463},{464,463,465},{457,466,458},
 {138,467,69},{138,69,135},{462,468,465},{465,468,293},{469,470,471},{472,473,470},{474,475,138},{476,477,478},
 {477,479,478},{150,474,138},{480,481,482},{483,484,485},{486,487,481},{488,489,487},{490,491,195},{490,195,492},
 {489,493,494},{495,496,497},{498,499,500},{501,502,503},{504,354,425},{504,425,61},{133,505,353},{506,179,507},
 {177,176,179},{507,354,353},{354,507,508},{509,510,511},{128,512,513},{514,515,128},{516,517,518},{509,511,519},
 {520,521,506},{353,128,515},{515,507,353},{520,506,507},{506,521,177},{522,523,524},{525,526,527},{522,524,528},
 {529,530,531},{531,532,533},{534,532,531},{524,535,528},{536,537,533},{538,539,519},{538,527,519},{540,539,519},
 {519,527,526},{541,542,543},{544,541,545},{545,292,544},{546,531,514},{547,548,549},{550,551,552},{355,359,553},
 {547,549,554},{554,555,523},{542,556,543},{356,557,357},{357,558,559},{560,561,562},{362,563,363},{564,565,563},
 {72,566,73},{54,55,80},{567,83,80},{425,61,568},{512,569,351},{512,531,569},{349,569,570},{571,553,355},
 {553,569,355},{569,530,553},{355,359,356},{364,356,360},{365,364,367},{142,572,573},{574,374,377},{382,377,379},
 {575,387,388},{576,389,577},{425,79,78},{442,431,424},{506,179,177},{353,354,508},{354,425,439},{353,508,507},
 {507,439,424},{507,424,179},{578,516,518},{579,518,580},{515,518,514},{580,518,517},{581,520,521},{521,177,544},
 {544,177,292},{520,515,507},{523,522,582},{530,532,583},{584,585,586},{531,533,530},{532,530,533},{532,533,587},
 {581,541,588},{581,544,541},{531,514,533},{533,516,578},{581,521,544},{559,589,590},{591,553,592},{593,594,595},
 {595,553,530},{541,543,556},{541,556,542},{596,542,597},{598,597,599},{597,542,598},{599,597,600},{598,556,601},
 {602,603,604},{604,603,605},{606,603,602},{600,603,606},{603,601,605},{607,608,609},{608,610,609},{604,605,611},
 {604,611,607},{607,611,608},{601,610,605},{612,609,613},{607,609,612},{609,614,613},{193,198,199},{615,614,616},
 {615,613,614},{203,617,296},{617,203,618},{618,619,620},{620,621,305},{622,623,302},{457,68,466},{67,68,457},
 {68,460,461},{459,166,624},{69,625,626},{460,462,627},{628,629,630},{463,460,459},{459,464,463},{459,624,464},
 {467,135,69},{462,468,631},{462,293,468},{69,632,467},{463,465,462},{465,293,462},{633,184,293},{467,138,135},
 {469,634,471},{468,478,476},{468,293,478},{635,474,150},{474,636,637},{476,479,477},{476,478,479},{478,294,638},
 {477,485,483},{639,640,637},{490,483,492},{483,484,492},{641,642,142},{490,196,195},{643,644,645},{491,195,646},
 {647,494,648},{649,650,651},{649,652,650},{587,653,578},{587,578,536},{578,653,580},{536,578,653},{653,654,580},
 {68,458,655},{580,656,517},{657,658,659},{660,583,661},{662,663,664},{661,665,534},{666,587,534},{667,558,668},
 {667,669,558},{667,670,590},{671,672,673},{674,558,672},{675,557,676},{558,590,559},{677,678,361},{677,361,363},
 {480,679,481},{482,679,480},{563,565,680},{680,565,370},{680,681,682},{680,370,372},{371,681,680},{461,627,462},
 {683,476,468},{684,685,686},{602,604,687},{688,684,689},{689,684,686},{686,690,689},{689,691,692},{689,690,691},
 {689,692,693},{693,694,695},{696,697,698},{695,697,696},{695,694,697},{699,700,701},{702,703,704},{696,698,703},
 {696,703,705},{706,707,708},{461,460,627},{709,710,711},{462,683,627},{684,685,712},{688,686,684},{686,688,689},
 {695,697,689},{698,696,702},{713,714,706},{706,499,498},{166,172,173},{478,294,293},{492,195,196},{646,715,195},
 {716,717,646},{646,717,715},{716,499,205},{718,719,717},{720,222,220},{721,722,221},{723,724,725},{519,511,510},
 {511,519,540},{726,509,510},{509,519,510},{539,519,527},{525,526,727},{470,482,728},{494,729,648},{729,501,502},
 {718,646,499},{499,646,717},{730,498,731},{732,730,733},{730,731,733},{734,731,207},{731,735,207},{736,499,207},
 {737,733,738},{733,207,738},{739,740,741},{739,742,743},{744,745,746},{738,747,745},{738,748,747},{748,749,750},
 {751,752,753},{754,755,756},{757,758,759},{757,759,220},{757,220,222},{760,761,762},{760,762,763},{653,517,656},
 {764,580,765},{663,662,766},{666,532,587},{767,471,768},{769,768,770},{671,558,771},{771,669,667},{656,772,710},
 {710,773,709},{709,774,775},{776,777,778},{709,779,774},{709,773,780},{709,780,779},{781,782,783},{778,777,784},
 {778,784,712},{684,712,785},{684,785,786},{684,786,685},{773,709,787},{709,779,787},{775,788,789},{790,783,596},
 {778,712,785},{781,791,792},{712,685,786},{781,792,783},{689,695,693},{689,693,690},{696,698,793},{696,793,697},
 {794,716,795},{530,534,531},{796,528,797},{594,595,661},{594,661,530},{510,798,540},{798,799,540},{540,799,800},
 {540,511,510},{523,801,582},{582,801,796},{796,801,802},{802,803,799},{799,803,804},{804,527,800},{804,525,527},
 {535,799,798},{796,802,799},{726,799,798},{800,538,805},{538,800,527},{555,554,801},{554,549,801},{801,549,806},
 {555,801,523},{801,582,802},{807,808,803},{808,807,809},{808,804,810},{808,811,810},{804,810,525},{812,560,813},
 {812,814,548},{548,814,549},{813,814,812},{814,815,806},{809,816,808},{809,817,816},{810,811,818},{815,813,819},
 {815,819,820},{820,819,821},{817,822,823},{824,825,826},{562,824,826},{560,824,826},{560,826,813},{816,817,827},
 {817,823,827},{825,828,829},{828,830,829},{813,826,819},{821,819,831},{821,831,832},{821,833,832},{834,833,817},
 {817,833,822},{822,835,823},{835,822,836},{828,837,830},{830,837,838},{839,838,837},{830,838,829},{838,840,829},
 {840,841,842},{840,842,819},{819,842,831},{832,831,843},{832,843,836},{843,844,836},{845,835,836},{580,516,578},
 {580,517,516},{846,799,797},{846,726,799},{510,540,726},{799,803,582},{796,535,799},{796,799,582},{797,799,535},
 {726,800,799},{726,540,800},{799,800,804},{804,800,805},{800,540,805},{805,527,804},{555,549,554},{555,801,549},
 {801,807,806},{523,582,555},{555,582,801},{802,807,801},{802,803,807},{582,803,802},{804,808,803},{847,808,804},
 {847,804,810},{810,848,847},{548,813,812},{812,813,561},{561,813,560},{548,814,813},{807,820,806},{807,809,820},
 {808,811,816},{816,849,817},{811,849,816},{811,818,849},{814,549,806},{808,847,811},{847,848,818},{811,847,818},
 {815,821,819},{560,813,562},{562,813,826},{814,815,813},{806,820,815},{821,815,820},{820,834,821},{820,809,834},
 {809,817,834},{817,827,850},{834,850,822},{834,817,850},{816,849,827},{816,850,827},{826,813,815},{826,815,819},
 {780,773,588},{780,588,774},{773,518,588},{588,518,581},{789,851,782},{782,851,852},{782,852,596},{596,852,542},
 {774,588,789},{789,588,851},{596,597,783},{783,597,599},{710,773,853},{710,518,517},{787,780,588},{787,774,588},
 {854,855,856},{773,588,581},{774,851,588},{773,581,518},{857,858,856},{600,598,597},{596,597,598},{859,603,601},
 {600,603,598},{796,524,522},{522,528,796},{554,522,523},{525,848,727},{860,849,861},{849,862,861},{860,861,863},
 {818,860,863},{849,827,862},{827,850,864},{827,864,862},{850,827,862},{850,823,864},{823,865,864},{823,866,865},
 {823,835,866},{836,867,835},{868,869,870},{835,868,867},{868,871,867},{191,872,294},{490,492,196},{499,717,205},
 {619,202,873},{499,719,207},{207,299,298},{299,874,300},{208,210,875},{298,301,876},{301,877,876},{878,759,758},
 {588,852,542},{542,879,598},{598,556,542},{588,542,541},{598,603,601},{611,608,610},{880,193,881},{605,611,610},
 {601,859,610},{609,616,882},{609,882,610},{617,203,201},{296,883,201},{795,884,885},{883,886,203},{887,888,889},
 {667,668,771},{673,558,671},{482,890,891},{677,563,363},{677,363,678},{680,372,673},{673,372,565},{673,565,563},
 {892,489,481},{682,371,680},{369,489,893},{680,371,372},{682,894,681},{150,153,352},{364,356,355},{152,637,153},
 {637,572,153},{637,140,572},{573,895,896},{897,898,896},{899,900,898},{901,902,903},{904,393,905},{356,557,361},
 {812,561,906},{356,359,357},{356,363,360},{356,361,363},{907,565,908},{909,825,829},{909,829,828},{825,826,829},
 {826,840,829},{826,819,840},{821,834,833},{833,822,832},{834,822,833},{850,835,822},{850,823,835},{364,366,910},
 {911,912,369},{367,912,365},{830,828,838},{829,838,828},{840,841,838},{913,841,842},{831,843,842},{836,832,822},
 {832,844,843},{832,836,868},{832,868,844},{838,914,915},{838,913,914},{914,913,916},{842,843,913},{913,843,917},
 {917,843,918},{843,844,918},{918,869,870},{839,838,915},{838,841,913},{915,919,920},{377,380,381},{920,919,921},
 {921,919,922},{919,923,922},{922,923,924},{915,914,919},{919,914,923},{914,916,923},{914,925,923},{914,916,925},
 {916,926,925},{913,917,916},{917,918,927},{918,870,928},{927,929,700},{918,928,927},{918,929,928},{928,929,927},
 {374,930,377},{377,930,378},{377,381,379},{924,931,932},{924,931,933},{923,926,931},{925,926,923},{916,927,926},
 {927,700,926},{926,700,701},{927,700,701},{379,386,384},{934,931,935},{935,931,936},{935,936,937},{931,938,936},
 {931,926,938},{936,938,939},{938,940,939},{926,940,938},{926,701,940},{861,862,941},{642,493,489},{142,645,644},
 {648,494,493},{652,903,942},{496,943,944},{945,732,731},{732,733,731},{731,499,498},{733,738,731},{731,738,207},
 {207,298,731},{731,298,499},{499,298,207},{946,947,948},{948,949,950},{948,950,951},{952,953,749},{954,955,956},
 {738,745,749},{207,738,748},{738,749,748},{957,749,876},{958,959,960},{950,961,962},{963,964,965},{744,966,967},
 {749,968,876},{969,970,971},{971,970,972},{959,972,960},{972,970,960},{973,974,975},{960,970,974},{974,970,975},
 {973,976,977},{975,976,973},{978,979,752},{876,968,878},{968,758,980},{981,982,983},{984,985,982},{984,986,985},
 {982,985,983},{969,981,983},{969,983,970},{983,987,970},{987,983,988},{970,987,975},{988,989,987},{975,989,990},
 {991,975,990},{986,992,993},{986,993,985},{985,993,994},{994,988,985},{988,995,989},{994,995,988},{989,996,990},
 {996,997,998},{999,1000,1001},{1000,992,1001},{1000,1002,1003},{1000,1003,992},{1003,993,992},{994,1004,995},{995,1004,1005},
 {1005,1004,1006},{1004,994,1006},{994,1007,1006},{989,1005,1006},{989,1006,1008},{1008,1006,1009},{989,1008,997},{1010,757,878},
 {1011,759,878},{1012,1013,1002},{1014,1009,1006},{757,222,759},{1013,1015,1016},{1013,1016,1002},{1002,1016,1003},{1016,1017,1003},
 {993,1017,1018},{1018,1019,1007},{1007,1019,1020},{1020,1019,1021},{1006,1007,1020},{1006,1020,1014},{1014,1022,1009},{1009,1022,1008},
 {1014,1023,1022},{1024,1025,1026},{1027,1026,1028},{1015,1029,1016},{1029,1030,1016},{1016,1030,1031},{1016,1031,1017},{1031,1032,1017},
 {1017,1032,1033},{1033,1018,1017},{1033,1034,1018},{1033,1032,1035},{1033,1035,1034},{1018,1034,1035},{1034,1035,1019},{1035,1036,1019},
 {1021,1037,1014},{1038,1014,1039},{1040,1041,1025},{1025,1041,1026},{1042,1043,225},{1044,1045,1046},{1040,1047,1041},{1047,1048,1041},
 {1049,1050,1051},{1052,1053,724},{724,1053,234},{1053,234,236},{1054,1055,1056},{236,1057,1053},{1057,1058,1059},{1057,1059,1060},
 {236,1060,235},{1061,1062,1059},{1059,243,1060},{1059,1063,243},{243,242,235},{614,616,609},{1064,920,915},{1064,1065,920},
 {371,376,681},{1064,915,1066},{614,1067,616},{374,378,930},{1068,296,1067},{1069,379,1070},{1070,379,1071},{1072,795,885},
 {379,1073,1071},{379,385,1073},{1074,1075,887},{1076,1077,1078},{391,390,1079},{1080,390,1081},{390,1082,1083},{1084,390,1085},
 {1075,888,887},{1075,620,888},{390,1086,1082},{1087,1082,620},{622,623,620},{1088,1089,1090},{1082,1088,1090},{1082,622,620},
 {1082,1090,622},{1090,302,622},{1091,1092,1093},{1094,1095,1096},{1097,1098,1096},{1091,1093,1099},{1100,1101,1089},{1089,1102,1090},
 {1102,1103,1090},{1104,1105,1106},{1104,1107,1105},{1108,1109,1110},{1111,1112,1113},{1104,1114,1115},{1116,1117,1118},{1090,1103,1119},
 {1090,1119,1120},{1119,1121,1122},{1090,1120,1123},{1119,1124,1121},{1107,1125,1126},{1121,1127,1128},{1129,1130,1131},{1132,1131,1133},
 {1128,1134,1135},{1131,1130,1133},{1130,1129,1136},{1137,1138,1136},{1139,1012,999},{1139,1013,1012},{1140,1141,1142},{1143,1144,1145},
 {1146,309,1147},{1146,1148,1149},{1146,1150,1148},{1146,1151,1152},{1153,1149,1154},{1153,1155,1149},{1155,1156,1151},{1157,1158,1155},
 {1157,1159,1158},{1155,1158,1160},{869,1161,870},{868,870,871},{928,929,1161},{869,928,1161},{700,699,929},{142,643,645},
 {495,1162,496},{644,643,142},{1163,895,573},{899,650,1164},{650,652,903},{652,1165,903},{388,1166,1167},{901,1168,1169},
 {844,868,836},{1066,915,838},{915,920,838},{838,920,914},{838,914,841},{914,913,841},{842,913,917},{842,917,843},
 {914,917,913},{917,844,843},{844,917,918},{844,918,869},{868,844,869},{839,1066,838},{921,924,919},{920,919,914},
 {924,923,919},{914,916,917},{914,927,916},{916,927,917},{918,928,869},{927,928,917},{917,928,918},{928,927,700},
 {924,931,923},{923,927,914},{927,923,926},{926,1170,701},{932,934,931},{934,1171,931},{931,1171,935},{926,938,1170},
 {939,1172,940},{195,715,197},{205,499,1173},{371,894,376},{615,616,1067},{614,882,616},{609,882,614},{1174,1175,1176},
 {1177,1178,1179},{1072,1067,1180},{1181,381,1182},{1070,1183,379},{1184,1071,379},{1072,885,794},{1185,698,1186},{794,885,884},
 {934,935,1187},{379,385,386},{385,1188,1189},{1188,391,1189},{887,1068,618},{385,391,386},{1188,1190,391},{391,1079,386},
 {386,1079,392},{1190,1191,391},{1191,1084,1079},{1084,1085,1079},{1192,1193,1194},{1079,1195,622},{622,887,620},{1196,1197,620},
 {1086,1080,622},{1086,622,1082},{1088,1082,1198},{1082,1199,1198},{1082,622,1199},{1097,1102,1094},{958,1200,974},{1201,1199,1102},
 {1102,1202,1103},{622,302,1199},{1199,1120,1102},{1199,1123,1120},{1104,1201,1107},{972,960,1203},{983,1203,1204},{1203,960,1204},
 {958,974,960},{974,973,1205},{960,974,975},{974,1205,975},{1205,976,975},{1103,1120,1121},{984,1206,986},{1206,985,986},
 {981,1203,969},{1203,983,969},{981,983,1206},{1206,983,985},{1204,987,983},{1204,960,987},{983,987,995},{960,975,987},
 {975,989,987},{976,991,975},{1122,1207,1121},{1208,984,992},{1001,1208,1000},{1208,992,1000},{984,986,992},{985,983,988},
 {985,988,993},{983,995,988},{988,995,1004},{987,989,995},{995,989,1005},{989,996,997},{992,993,1000},{1000,993,1003},
 {993,1004,994},{988,1004,993},{994,1007,993},{1004,1005,994},{994,1005,1006},{989,997,1005},{1005,997,1008},{1139,1012,1002},
 {1012,999,1002},{1000,1002,999},{1005,1008,1006},{1006,1008,1014},{1014,1008,1009},{1209,896,897},{652,899,650},{650,900,903},
 {894,682,1174},{682,1210,1174},{1210,1176,1174},{1176,1210,1211},{1210,1212,1211},{1213,1214,1215},{1216,1179,1217},{1212,1218,1219},
 {501,1220,1221},{501,1222,1220},{682,1223,1210},{682,1174,1223},{1210,1224,1212},{1210,1225,1226},{1224,1227,1212},{1212,1228,1229},
 {1183,1230,1231},{1232,1212,1233},{1234,1229,1235},{1236,1221,501},{1232,1237,1238},{1239,1240,1241},{501,1222,1242},{1243,1222,1244},
 {1245,1067,1072},{1246,1247,1196},{1248,1249,1250},{1246,887,1074},{934,1187,1171},{1171,1187,1251},{1243,1252,1244},{498,1252,503},
 {1252,1253,1074},{707,706,1254},{708,1255,706},{702,704,1255},{1222,1243,1256},{1243,1244,1256},{1252,498,706},{1252,1257,498},
 {707,1258,1254},{938,1259,1170},{1170,1259,701},{1191,391,1079},{1260,1244,1261},{940,938,1262},{938,940,1259},{937,936,939},
 {739,1263,1264},{1265,737,1266},{1169,1267,1263},{741,1111,1268},{1269,1270,1271},{1272,963,1273},{739,1274,1275},{739,1276,1277},
 {1169,1278,1267},{1278,1263,1267},{1279,1088,1082},{1271,1280,1270},{1281,1282,1283},{1107,1131,1125},{1268,1284,1285},{1286,1282,1281},
 {1286,1131,1287},{1288,1289,1290},{1290,1289,1291},{1292,1293,1294},{1293,1295,1294},{1296,1297,1298},{1299,1300,1301},{1301,1300,1302},
 {1299,1302,1300},{1303,1304,1305},{1306,740,954},{1307,978,752},{1268,751,1308},{1284,1285,1309},{1310,1311,1312},{1310,1027,1311},
 {1290,1291,1288},{1313,1288,1314},{1091,1315,1316},{1286,1131,1129},{1291,1289,1288},{1137,1294,1317},{1313,1314,1318},{1293,1295,1319},
 {1320,1321,1319},{1295,1322,1321},{1323,1324,1325},{1326,1327,1328},{1329,1330,1331},{1329,1332,1330},{1333,1334,1335},{1334,1336,1337},
 {1338,1339,1340},{1154,1149,1155},{1341,1342,1322},{1322,1342,1343},{1343,1298,1322},{1298,1343,1344},{229,315,1155},{1345,1346,1347},
 {1348,1349,1298},{1350,1351,1352},{1353,1354,1355},{1354,1158,1355},{1158,1356,1355},{1352,1357,1298},{1358,1359,1360},{1353,1355,1359},
 {1359,1355,1361},{1355,1362,1361},{1355,1160,1362},{1363,1364,1365},{1363,1366,1364},{1367,1359,1368},{1368,1361,1369},{1361,1370,1369},
 {1369,313,321},{1365,1364,1371},{1364,1372,1371},{1364,1366,1372},{1368,1373,1366},{1368,1374,1373},{1368,1369,321},{1368,321,1374},
 {1302,1371,1375},{1371,1372,1376},{1375,1371,1377},{1371,1378,1377},{1376,1379,1378},{1372,1373,1380},{1372,1380,1376},{1376,1380,1379},
 {1380,1373,1376},{1380,1373,1381},{1373,1374,1381},{1374,321,323},{1382,247,1383},{1381,1384,1382},{1377,1385,1305},{1386,743,1096},
 {948,1387,1388},{1389,1390,1391},{1389,1391,979},{978,979,1311},{1392,1393,1394},{1392,1395,1396},{1395,1397,1396},{1396,1397,1398},
 {947,1387,948},{1390,1399,947},{1399,1387,947},{1400,1113,1401},{1402,979,966},{1403,1404,1405},{1406,1407,1408},{1405,1404,1409},
 {1404,1392,1410},{1410,1392,1393},{1404,1410,1411},{1404,1411,1412},{1412,1413,1414},{1415,1416,959},{1403,1417,1418},{1403,1098,1113},
 {1419,1096,1098},{971,981,969},{1405,1403,1420},{1401,1421,1096},{1405,1422,1412},{1405,1412,1404},{1404,1412,1423},{1206,984,982},
 {969,981,1206},{1404,1423,1411},{1387,948,949},{1424,951,953},{953,951,949},{1425,1426,1427},{1428,1429,1430},{1431,1432,1433},
 {1011,222,1434},{1435,1436,1437},{1438,1439,1440},{1441,1442,1440},{1443,1444,1445},{1445,1444,1446},{1447,1445,1448},{1448,1449,1447},
 {1431,1449,1450},{1450,1451,1431},{1431,1451,1432},{1431,1432,1452},{1452,1432,1453},{1452,1453,1454},{1454,1435,1452},{1435,1437,1440},
 {1455,1440,1442},{1455,1442,1441},{1440,1456,1442},{1456,1457,1458},{1459,1460,1461},{1462,1463,1458},{1462,1464,1463},{1463,1464,1465},
 {1465,1466,1467},{1465,1467,1468},{1469,1058,1057},{1445,1443,1470},{1445,1448,1446},{1447,1431,1449},{1010,1471,1127},{1452,1472,1432},
 {1473,1474,1475},{1435,1437,1454},{1131,1107,1476},{1107,1126,1476},{1129,1131,1136},{1131,1133,1136},{1131,1476,1133},{1477,1128,1134},
 {1133,1130,1136},{1129,1136,1137},{1136,1478,1137},{1136,1137,1479},{1134,1480,1481},{1481,1482,1483},{1134,1135,1482},{1294,1137,1484},
 {1137,1138,1479},{1137,1478,1138},{1137,1485,1486},{1013,1002,1487},{1002,1003,1017},{1487,1016,1015},{1487,1002,1016},{1002,1017,1016},
 {1003,993,1017},{993,1007,1018},{1007,1020,1018},{1020,1019,1018},{1483,1488,1489},{1023,1038,1014},{1483,1482,1488},{1482,1135,1488},
 {1488,1490,1146},{1488,1146,1148},{1486,1491,1294},{1294,1491,1492},{1029,1493,1030},{1029,1016,1493},{1016,1031,1493},{1017,1033,1031},
 {1017,1034,1033},{1031,1033,1034},{1031,1034,1032},{1032,1034,1035},{1017,1018,1034},{1035,1034,1494},{1034,1036,1494},{1034,1018,1019},
 {1034,1019,1036},{1036,1019,1037},{1021,1037,1019},{1020,1014,1021},{1037,1014,1495},{1014,1038,1495},{1038,1496,1495},{1489,1488,1148},
 {1294,1492,1295},{1295,1492,1497},{1038,1496,1039},{1489,1148,1150},{1150,1148,1149},{1497,1498,1295},{1499,1030,1500},{1030,1493,1500},
 {1499,1501,1502},{1502,1501,1503},{1031,1504,1493},{1031,1032,1504},{1035,1494,1032},{1494,1036,1505},{1037,1505,1036},{1037,1495,1505},
 {1496,1039,1495},{1495,1039,1506},{1039,1496,1506},{1496,1507,1039},{1039,1507,1506},{1495,1506,1507},{1495,1507,1508},{1509,1153,1510},
 {1154,1155,1509},{1509,1155,1153},{1503,1501,1511},{1511,1501,1512},{1511,1512,1513},{1512,1501,1513},{1501,1514,1513},{1501,1515,1514},
 {1501,1493,1515},{1493,1504,1515},{1515,1516,1517},{1494,1505,1518},{1505,1519,1518},{1519,1505,1520},{1495,1521,1505},{1520,1505,1521},
 {1495,1506,1521},{1506,1508,1521},{1506,1495,1508},{1515,1517,1514},{1520,1522,1523},{1520,1521,1522},{1153,1157,1510},{1153,1155,1157},
 {1524,1525,1526},{1298,1527,1321},{1513,1514,1528},{1528,1514,1529},{1514,1530,1529},{1514,1517,1530},{1530,1517,1529},{1529,1530,1531},
 {1530,1517,1531},{1516,1532,1517},{1517,1532,1533},{1517,1533,1534},{1516,1533,1532},{1516,1519,1533},{1519,1535,1533},{1520,1523,1536},
 {1520,1536,1535},{1535,1536,1537},{1538,1157,1354},{1157,1158,1354},{1517,1534,1531},{1535,1537,1539},{1540,1299,1541},{1527,1298,1299},
 {1298,1542,1543},{1544,1531,1545},{1531,1534,1545},{1545,1534,1546},{1546,1534,1547},{1534,1548,1547},{1549,1550,1534},{1539,1537,1551},
 {1551,1552,1539},{1549,1553,1554},{1539,1552,1549},{1534,1550,1548},{1549,1554,1550},{1415,959,958},{1200,1555,973},{977,976,1556},
 {971,1416,1203},{1105,1107,1201},{1097,1112,1557},{1112,1558,1098},{1401,1559,1098},{1105,1422,1107},{1107,1422,1126},{958,1200,1415},
 {1200,973,1415},{1427,1094,1102},{1560,1427,1102},{1560,1102,1561},{1561,1102,1103},{1562,1103,1563},{1103,1121,1563},{1564,1565,1446},
 {1124,1121,1566},{1566,1121,1567},{1121,1127,1567},{1127,1128,1568},{998,1569,997},{1477,1134,1570},{997,1571,1008},{1474,1572,1573},
 {1102,1089,1561},{741,1308,1268},{1309,1574,1285},{1285,1290,1291},{1574,1575,1576},{1027,1025,1577},{1307,979,978},{1027,1311,1028},
 {1025,1026,1040},{1040,1026,1041},{225,723,1578},{1041,1048,1040},{1048,1051,1049},{1579,1580,724},{724,1578,723},{1051,1581,1050},
 {1579,724,1052},{1054,1581,1056},{1052,1053,1469},{724,725,234},{1469,1053,236},{1469,236,1057},{1057,1060,243},{236,1060,1057},
 {1058,1061,1055},{1058,1059,1061},{1057,243,1059},{1060,235,243},{243,242,1063},{1568,1477,1128},{1569,1582,1571},{1008,1582,1569},
 {1023,1583,1582},{1023,1038,1584},{1583,1023,1584},{1507,1508,1585},{1507,1585,1496},{1508,1586,1585},{1508,1587,1586},{1521,1588,1587},
 {1521,1522,1536},{1589,1536,1590},{1588,1521,1522},{1536,1537,1590},{1590,1537,1589},{1537,1552,1589},{1549,1550,1553},{1550,1591,1553},
 {1553,1591,1592},{1394,1392,1395},{1392,1397,1395},{1392,1396,1397},{1396,1593,1594},{1396,1594,1397},{1593,1398,1594},{1398,1593,1595},
 {1593,1596,1595},{1596,1597,1595},{1596,1598,1597},{1597,1598,1599},{1598,1600,1599},{1598,1601,1600},{1396,1398,1593},{1026,1602,1497},
 {1593,1597,1596},{1596,1599,1598},{1596,1597,1599},{1499,1502,1503},{1599,1498,1603},{1599,1604,1598},{1598,1605,1601},{1606,1607,1608},
 {1609,1610,1611},{1600,1612,1601},{1613,1614,1615},{1616,1617,1618},{1619,1351,1350},{1620,1621,1622},{1620,1622,1623},{1624,1625,1626},
 {1626,1627,1620},{1620,1627,1628},{1629,1630,1631},{1632,1633,1634},{1632,1635,1633},{1137,1484,1138},{1484,1294,1492},{1294,1295,1602},
 {1294,1602,1492},{1602,1295,1497},{1295,1322,1498},{1498,1322,1610},{1341,1322,1636},{1322,1342,1611},{1342,1322,1298},{1513,1637,1638},
 {1322,1321,1298},{1638,1637,1529},{1637,1639,1529},{1529,1639,1530},{1530,1639,1531},{1298,1297,1348},{1529,1639,1531},{1527,1543,1297},
 {1639,1640,1641},{1297,1543,1542},{1639,1641,1544},{1641,1640,1545},{1545,1640,1546},{1546,1640,1642},{1355,1643,1158},{1158,1362,1160},
 {1543,1365,1542},{1360,1359,1644},{1632,1645,1635},{1299,1365,1302},{1302,1371,1365},{1363,1646,1645},{1645,1365,1364},{1548,1591,1550},
 {1366,1368,1367},{1359,1368,1361},{1361,1370,316},{1364,1371,1366},{1371,1372,1366},{1372,1376,1373},{1372,1373,1366},{1371,1375,1378},
 {1375,1377,1378},{1371,1378,1376},{1647,1648,1649},{1376,1378,1380},{1378,1379,1380},{1380,1374,1373},{1374,1380,1381},{1380,1379,1381},
 {1377,1385,1378},{1379,1382,1381},{1382,1650,1384},{1150,1154,1149},{1153,1651,1155},{1651,1157,1155},{1157,1158,1538},{1354,1355,1538},
 {1538,1355,1158},{1358,1644,1359},{1030,1500,1031},{1035,1032,1036},{1014,1495,1039},{1031,1493,1032},{1032,1494,1036},{1500,1499,1493},
 {1500,1493,1031},{1499,1501,1493},{1503,1501,1499},{1493,1504,1032},{1032,1504,1494},{1036,1494,1518},{1036,1518,1037},{1037,1518,1505},
 {1518,1520,1505},{1503,1511,1512},{1503,1512,1501},{1512,1514,1515},{1512,1515,1501},{1512,1638,1514},{1515,1516,1504},{1504,1516,1494},
 {1516,1519,1494},{1494,1519,1518},{1519,1520,1518},{1495,1505,1506},{1505,1520,1506},{1520,1521,1506},{1505,1521,1506},{1520,1523,1521},
 {1533,1539,1535},{1519,1535,1520},{1535,1523,1520},{1535,1536,1523},{1531,1544,1530},{1530,1544,1517},{1517,1534,1532},{1517,1544,1534},
 {1532,1534,1533},{1533,1534,1539},{1535,1539,1551},{1535,1551,1537},{1544,1545,1534},{1546,1642,1534},{1539,1534,1549},{1539,1553,1552},
 {1539,1553,1549},{1534,1642,1549},{1642,1652,1549},{1653,1459,1654},{1654,1459,1655},{1656,1460,1657},{1459,1658,1460},{1458,1463,1464},
 {1659,1660,1358},{1658,1660,1659},{1661,1662,1663},{1040,1664,1047},{1318,1323,1665},{1328,1666,1326},{1326,1054,1667},{1326,1666,1054},
 {1054,1666,1055},{1055,1666,1668},{1331,1330,1668},{1668,1330,1669},{1330,1670,1671},{1670,1672,1671},{1672,1303,1673},{1334,1674,1304},
 {1675,1025,1676},{1313,1677,1678},{1677,1318,1314},{1677,1679,1680},{1665,1681,1682},{1328,1666,1331},{1541,1683,1684},{1377,1375,1685},
 {1040,1048,1047},{1326,1054,1328},{1328,1054,1666},{1054,1056,1666},{1056,1668,1666},{1666,1668,1686},{1056,1055,1668},{1055,1669,1668},
 {1330,1669,1687},{1061,1687,1669},{1061,1062,1687},{1688,1687,1689},{1689,1688,1690},{1670,1672,1303},{1671,1689,1672},{1689,1691,1672},
 {1692,1673,1693},{1334,1694,1337},{1695,1601,1615},{1696,1581,1697},{1698,1615,1699},{1615,1700,1699},{1701,1615,1622},{1622,1620,1627},
 {1624,1627,1626},{1630,1631,1702},{1510,1651,1703},{1460,1704,1538},{1651,1157,1538},{1658,1354,1659},{1461,1538,1658},{1538,1354,1658},
 {1354,1705,1659},{1706,1707,1708},{1705,1353,1359},{1705,1359,1358},{1551,1590,1589},{1551,1589,1552},{1589,1709,1552},{1554,1592,1591},
 {1592,1552,1709},{1550,1554,1591},{1554,1553,1591},{1710,1297,1350},{1711,1297,1625},{1297,1352,1625},{1297,1542,1625},{1365,1363,1542},
 {1542,1363,1628},{1645,1364,1366},{1645,1366,1635},{1642,1547,1548},{1642,1548,1652},{1700,1626,1349},{1712,1625,1349},{1626,1627,1625},
 {1349,1625,1542},{1625,1627,1713},{1627,1363,1713},{1645,1635,1363},{1363,1635,1366},{1635,1360,1366},{1714,1715,1702},{1633,1635,1716},
 {1716,1660,1633},{1660,1716,1358},{1716,1717,1718},{1719,1644,1358},{241,243,319},{1720,1063,246},{1689,1721,1691},{1689,1690,1721},
 {1688,1720,1722},{1720,1723,1690},{1720,246,324},{1672,1691,1673},{1690,1724,1382},{327,1725,326},{1691,1726,1673},{1673,1727,1728},
 {1673,1726,1727},{1724,1729,249},{1730,1731,1727},{249,248,1727},{1727,248,250},{1732,1728,1733},{1304,1734,1674},{1735,1736,1737},
 {252,1738,250},{1334,1674,1737},{1334,1737,1694},{1694,1737,1739},{1737,1740,1739},{1741,1694,1742},{1337,1694,1741},{1743,1739,1744},
 {1739,251,1744},{1745,1741,1746},{1747,1741,1743},{1748,1743,1749},{1743,1750,1749},{1749,1751,1752},{1749,1750,1751},{1753,1749,1752},
 {1754,1755,1756},{1757,1758,1753},{1757,1753,1759},{1753,1752,1760},{1753,1760,1759},{1759,1760,1761},{1761,1760,1762},{1762,1760,1763},
 {1762,1763,345},{1055,1669,1061},{1669,1687,1062},{1669,1062,1061},{1687,1688,1062},{1059,1062,1063},{1062,1688,1063},{1063,1688,1720},
 {1330,1671,1687},{1687,1671,1689},{246,242,1063},{1689,1672,1721},{1721,1672,1691},{1688,1722,1723},{1688,1723,1720},{1690,1724,324},
 {1724,1731,1723},{1726,1673,1728},{1726,1764,1727},{1765,1727,1731},{1726,1731,1730},{1673,1732,1728},{1727,1735,249},{1735,248,249},
 {1732,1674,1728},{1728,1674,1737},{1766,251,248},{1674,1334,1694},{1674,1694,1737},{1737,1694,1767},{1694,1739,1736},{1739,1743,251},
 {1743,1744,251},{1741,1751,1743},{1741,1694,1768},{1694,1745,1751},{1337,1754,1751},{1743,1751,1750},{1769,1754,1337},{1748,1749,1754},
 {1749,1753,1754},{1770,1753,1749},{1759,1763,1753},{1753,1763,1754},{1759,1761,1763},{1761,1762,1763},{1374,1381,323},{1771,248,1650},
 {1305,1333,1772},{1773,1774,1772},{1772,1775,1776},{1777,1776,248},{1776,1778,1779},{1780,1781,1333},{1773,1781,1733},{1781,1780,1734},
 {1781,1780,1742},{1781,1742,1778},{1742,1782,1778},{1782,1779,1778},{1783,1784,1785},{1334,1336,1780},{1780,1336,1742},{1786,1741,1742},
 {1786,1787,1741},{1788,333,254},{1336,1748,1787},{1787,1789,333},{333,1789,254},{1789,256,254},{1789,1790,1791},{1770,1757,1790},
 {1757,340,1790},{1790,340,1792},{1757,1759,1793},{340,1793,339},{1793,341,339},{1793,344,341},{1377,1305,1303},{1305,1772,1776},
 {1777,1776,1772},{1794,1795,1796},{1797,1774,1773},{1305,1776,1774},{1776,248,1779},{1333,1780,1334},{1780,1782,1742},{1780,1781,1782},
 {1781,1778,1782},{1742,1741,1780},{1780,1741,1787},{1780,1787,1336},{1782,1779,333},{1748,1787,1789},{1748,1789,1790},{1798,1799,1800},
 {1789,256,338},{1757,340,1793},{1793,340,341},{1801,1802,1803},{1804,1805,1806},{1649,1648,1807},{1649,1808,1809},{1690,1382,1383},
 {1810,1811,1812},{1721,1772,1691},{1813,1814,1815},{1726,1730,1727},{1378,1721,1772},{1816,1817,1818},{1819,1820,1821},{1765,1724,1729},
 {1333,1335,1674},{1674,1780,1333},{1674,1334,1780},{1822,1823,1824},{1674,1734,1737},{1773,1774,1733},{1825,1826,1827},{1764,1727,1776},
 {1733,1728,1737},{1733,1737,1781},{1828,1829,1830},{1827,1831,1832},{1776,1833,1778},{1830,1828,1834},{1835,1836,1837},{1838,1837,1836},
 {1839,333,1743},{1839,1739,333},{333,1739,1743},{1840,1841,1842},{1839,1743,1739},{1741,1743,1787},{1843,1755,1754},{1763,1760,1844},
 {1845,1846,1847},{1848,1849,1850},{1758,1757,1759},{1770,1759,1753},{1761,346,1851},{346,347,1762},{1852,1806,1853},{1854,1855,1755},
 {343,267,266},{344,1856,269},
};

// 10) Bubble shades: sunglasses made from a 3D model (the frame takes the colour you pick, the lens colour depends on which shades)
static void buildShades(void)
{
    int pi = pieceBegin(P_HEAD, W_SHADES);
    if (pi < 0) return;
    if (cvn + SG_VERTS <= CV_MAX) {
        int base = cvn;
        for (int i = 0; i < SG_VERTS; i++) {
            float p[3], n[3];
            for (int k = 0; k < 3; k++) { p[k] = sgPos[i][k] * (1.0f / 4096.0f); n[k] = sgNrm[i][k] * (1.0f / 127.0f); }
            cvPush(p, n, sgLens[i] ? S_LENS : 0);
        }
        for (int t = 0; t < SG_TRIS; t++) triPush(base + sgTri[t][0], base + sgTri[t][1], base + sgTri[t][2]);
    }
    pieceEnd(pi);
}

// ---- Clothes: shells copied from the body mesh and puffed out a little, plus small details on top ----
// A shell takes the triangles of one body part, keeps only the ones the "slot" function wants (it also says which
// colour each triangle gets) and moves every vertex outwards. A vertex used by two colours is copied, so colours
// change with a crisp edge.
typedef int (*ShellSlot)(const float *c, const float *n);    // middle and normal of a triangle -> colour slot, or -1 for no cloth
typedef void (*ShellMove)(float *p, const float *n);          // moves a copied vertex outwards
static float shellSide = 1; // which arm is being dressed: -1 = the one at -x, +1 = the one at +x

static int shellIdx(int slot) { return slot == 0 ? 0 : slot == S_WHITE ? 1 : slot == S_BLUE ? 2 : slot == S_AQUA ? 3 : 4; }

static void shellAdd(int part, ShellSlot slotOf, ShellMove move)
{
    int *map = (int *)malloc(sizeof(int) * MODEL_VERTS * 5);
    if (!map) return;
    for (int i = 0; i < MODEL_VERTS * 5; i++) map[i] = -1;
    for (int t = partStart[part]; t < partStart[part + 1]; t++) {
        const unsigned short *f = faces[t];
        float c[3] = {0, 0, 0}, n[3] = {0, 0, 0};
        for (int k = 0; k < 3; k++)
            for (int a = 0; a < 3; a++) { c[a] += model[f[k]][a] * (1.0f / 3); n[a] += model[f[k]][3 + a] * (1.0f / 3); }
        int sl = slotOf(c, n);
        if (sl < 0) continue;
        int id[3];
        for (int k = 0; k < 3; k++) {
            int v = f[k], key = v * 5 + shellIdx(sl);
            if (map[key] < 0) {
                float p[3] = {model[v][0], model[v][1], model[v][2]};
                move(p, model[v] + 3);
                map[key] = cvPush(p, model[v] + 3, sl);
            }
            id[k] = map[key];
        }
        triPush(id[0], id[1], id[2]);
    }
    free(map);
}

// a triangle that faces the way the first vertex's normal points
static void triOut(int a, int b, int c)
{
    const float *pa = cvs[a].p, *pb = cvs[b].p, *pc = cvs[c].p, *na = cvs[a].n;
    float u[3] = {pb[0] - pa[0], pb[1] - pa[1], pb[2] - pa[2]}, w[3] = {pc[0] - pa[0], pc[1] - pa[1], pc[2] - pa[2]};
    float cr[3] = {u[1] * w[2] - u[2] * w[1], u[2] * w[0] - u[0] * w[2], u[0] * w[1] - u[1] * w[0]};
    if (cr[0] * na[0] + cr[1] * na[1] + cr[2] * na[2] <= 0) triPush(a, b, c); // (the game draws the other winding)
    else triPush(a, c, b);
}

static float skirtFlare(float y);
static void skirtPt(float y, float th, float out, float *o);

// 11) Aero jacket: a light blue zip-up with white shoulders, white side panels, blue ribbed hem and cuffs and a tall white collar
static int jacketBodySlot(const float *c, const float *n)
{
    (void)n;
    if (c[1] < 1.13f) return -1;                             // (a blue ribbed hem ring covers the edge)
    float ax = fabsf(c[0]);
    if (c[1] > 1.62f && ax > 0.19f) return S_WHITE;          // shoulder yokes
    if (ax > 0.355f && c[1] < 1.52f) return S_WHITE;         // side panels
    return 0;
}
static int jacketArmSlot(const float *c, const float *n)
{
    (void)n;
    if (c[1] < 1.245f) return -1;                            // the hand stays bare (a blue cuff ring covers the edge)
    float lat = shellSide * (c[0] - shellSide * 0.584f) * 0.92f + (c[1] - 1.622f) * 0.39f; // how far towards the outer, upper side
    if (lat > 0.115f) return 0;                              // the blue stripe down the sleeve
    return S_WHITE;
}
static void jacketMove(float *p, const float *n) { for (int k = 0; k < 3; k++) p[k] += n[k] * 0.030f; }

// A ring (a closed tube) round an arm at height y, following the arm's own outline there
static void armRing(int part, float y, float out, float r, int slot)
{
    float x0 = 9, x1 = -9, z0 = 9, z1 = -9;
    for (int t = partStart[part]; t < partStart[part + 1]; t++)
        for (int k = 0; k < 3; k++) {
            const float *v = model[faces[t][k]];
            if (fabsf(v[1] - y) > 0.03f) continue;
            if (v[0] < x0) x0 = v[0];
            if (v[0] > x1) x1 = v[0];
            if (v[2] < z0) z0 = v[2];
            if (v[2] > z1) z1 = v[2];
        }
    if (x1 < x0) return;
    float cx = (x0 + x1) * 0.5f, cz = (z0 + z1) * 0.5f, rx = (x1 - x0) * 0.5f + out, rz = (z1 - z0) * 0.5f + out;
    float pt[25][3];
    for (int i = 0; i < 25; i++) {
        float a = 2 * CPI * i / 24;
        pt[i][0] = cx + rx * cosf(a); pt[i][1] = y; pt[i][2] = cz + rz * sinf(a);
    }
    primTube((const float (*)[3])pt, 25, r, r, 6, slot);
}

static void buildJacket(void)
{
    int pi = pieceBegin(P_BODY, W_JACKET);
    if (pi >= 0) {
        shellAdd(P_BODY, jacketBodySlot, jacketMove);
        float pt[24][3];
        for (int i = 0; i < 24; i++) { // zip down the front
            float y = 1.745f - 0.62f * i / 23.0f;
            pt[i][0] = 0; pt[i][1] = y; pt[i][2] = -0.10f + torsoDepth(0, y) + 0.040f;
        }
        primTube((const float (*)[3])pt, 24, 0.010f, 0.010f, 6, S_DARK);
        primBall(0, 1.12f, pt[23][2] + 0.008f, 0.020f, S_SUN);   // zip pull
        float ring[25][3];
        for (int i = 0; i < 25; i++) { // tall collar
            float a = 2 * CPI * i / 24;
            ring[i][0] = 0.205f * cosf(a); ring[i][1] = 1.775f; ring[i][2] = -0.10f + 0.150f * sinf(a);
        }
        primTube((const float (*)[3])ring, 25, 0.050f, 0.050f, 6, S_WHITE);
        float hem[25][3];
        for (int i = 0; i < 25; i++) skirtPt(1.125f, 2 * CPI * i / 24, 0.036f, hem[i]); // blue ribbed hem
        primTube((const float (*)[3])hem, 25, 0.030f, 0.030f, 6, S_BLUE);
        for (int s = 0; s < 2; s++) { // little "oo" logo on the chest
            float x = 0.19f + 0.075f * s, y = 1.47f;
            primTorus(x, y, -0.10f + torsoDepth(x, y) + 0.034f, 0.026f, 0.0085f, 12, 5, CPI / 2, 0, S_BLUE);
        }
        pieceEnd(pi);
    }
    for (int s = -1; s <= 1; s += 2) {
        int part = s < 0 ? P_LARM : P_RARM;
        pi = pieceBegin(part, W_JACKET);
        if (pi < 0) continue;
        shellSide = (float)s;
        shellAdd(part, jacketArmSlot, jacketMove);
        armRing(part, 1.248f, 0.040f, 0.034f, S_BLUE);
        pieceEnd(pi);
    }
}

// 12) Denim skirt: flares out round the hips, white stitching, and a heart and Tamagotchi hanging from the belt
static float skirtFlare(float y) { return 1.0f + 0.26f * clamp01((1.12f - y) / 0.24f); }
static int skirtSlot(const float *c, const float *n)
{
    if (c[1] > 1.10f) return -1;                             // (the waistband covers the top edge)
    if (n[1] < -0.75f) return -1;                            // no bottom: it is a skirt
    return 0;
}
static void skirtMove(float *p, const float *n)
{
    float f = clamp01((1.12f - p[1]) / 0.24f), k = skirtFlare(p[1]);
    p[0] *= k; p[2] = -0.10f + (p[2] + 0.10f) * k;
    for (int a = 0; a < 3; a++) p[a] += n[a] * 0.040f;
    p[1] -= 0.075f * f * f;                                  // the hem hangs down over the legs a little
}
static void skirtPt(float y, float th, float out, float *o) // a point on the skirt surface at height y (before the hem drops), angle th
{
    float w = torsoHalf(y), x = w * cosf(th), k = skirtFlare(y), f = clamp01((1.12f - y) / 0.24f);
    float d = torsoDepth(x, y) * (sinf(th) < 0 ? -1.0f : 1.0f);
    o[0] = x * k; o[2] = -0.10f + d * k; o[1] = y - 0.075f * f * f;
    float l = sqrtf(o[0] * o[0] + (o[2] + 0.10f) * (o[2] + 0.10f));
    if (l > 1e-4f) { o[0] += o[0] / l * out; o[2] += (o[2] + 0.10f) / l * out; }
}
static void primHeart(float x, float y, float z, float s, int slot)
{
    primEll(x - s * 0.21f, y + s * 0.10f, z, s * 0.36f, s * 0.62f, s * 0.26f, 0, 0.75f, 6, 10, 1.0f, slot);
    primEll(x + s * 0.21f, y + s * 0.10f, z, s * 0.36f, s * 0.62f, s * 0.26f, 0, -0.75f, 6, 10, 1.0f, slot);
}
static void buildSkirt(void)
{
    int pi = pieceBegin(P_BODY, W_SKIRT);
    if (pi < 0) return;
    shellAdd(P_BODY, skirtSlot, skirtMove);
    float pt[25][3];
    for (int i = 0; i < 25; i++) skirtPt(1.085f, 2 * CPI * i / 24, 0.050f, pt[i]);      // waistband
    primTube((const float (*)[3])pt, 25, 0.030f, 0.030f, 6, 0);
    for (int i = 0; i < 25; i++) skirtPt(0.885f, 2 * CPI * i / 24, 0.052f, pt[i]);      // hem band
    primTube((const float (*)[3])pt, 25, 0.022f, 0.022f, 5, 0);
    const float ys[2] = {1.035f, 0.945f}; // two lines of stitching
    for (int r = 0; r < 2; r++) {
        for (int i = 0; i < 25; i++) skirtPt(ys[r], 2 * CPI * i / 24, 0.047f, pt[i]);
        primTube((const float (*)[3])pt, 25, 0.0075f, 0.0075f, 4, S_WHITE);
    }
    // the charms hang from the belt on the front right hip
    float a[3], z;
    skirtPt(1.085f, 0.62f, 0.060f, a);
    float hx = a[0] - 0.015f, hy = 0.90f;
    skirtPt(0.92f, 0.62f, 0.075f, pt[0]);
    z = pt[0][2];
    float ch[5][3] = {{a[0], a[1], a[2]}, {a[0] - 0.01f, 1.03f, a[2] + 0.02f}, {hx, 0.99f, (a[2] + z) * 0.5f + 0.02f},
                      {hx, 0.95f, z + 0.01f}, {hx, hy + 0.05f, z + 0.015f}};
    primTube((const float (*)[3])ch, 5, 0.006f, 0.006f, 5, S_WHITE);
    primBall(a[0], a[1], a[2], 0.014f, S_SUN);               // belt ring
    primHeart(hx, hy, z + 0.020f, 0.085f, S_AQUA);
    primEll(hx - 0.03f, hy + 0.045f, z + 0.045f, 0.012f, 0.026f, 0.006f, 0, 0.5f, 4, 6, 1.0f, S_WHITE); // shine
    // Tamagotchi: a white egg with a little screen and three buttons
    float tx = hx + 0.115f, ty = 0.865f;
    skirtPt(0.9f, 0.45f, 0.060f, pt[1]);
    float tz = pt[1][2] + 0.025f;
    float ch2[4][3] = {{a[0] + 0.01f, a[1] - 0.01f, a[2] + 0.01f}, {a[0] + 0.05f, 1.01f, a[2] + 0.04f}, {tx, ty + 0.10f, tz}, {tx, ty + 0.075f, tz}};
    primTube((const float (*)[3])ch2, 4, 0.006f, 0.006f, 5, S_WHITE);
    primEll(tx, ty, tz, 0.056f, 0.068f, 0.030f, 0, 0, 8, 12, 1.0f, S_WHITE);
    primEll(tx, ty + 0.012f, tz + 0.020f, 0.032f, 0.030f, 0.012f, 0, 0, 6, 10, 1.0f, S_AQUA);
    primBall(tx - 0.022f, ty - 0.038f, tz + 0.024f, 0.009f, S_BLUE);
    primBall(tx, ty - 0.046f, tz + 0.026f, 0.009f, S_PINK);
    primBall(tx + 0.022f, ty - 0.038f, tz + 0.024f, 0.009f, S_BLUE);
    pieceEnd(pi);
}

// 13) Antenna clip: a little bubble clip on top of the hair with a thin antenna and a blue bead on the tip
static void buildAntenna(void)
{
    int pi = pieceBegin(P_HEAD, W_ANTENNA);
    if (pi < 0) return;
    primEll(-0.40f, 2.70f, -0.10f, 0.075f, 0.050f, 0.075f, 0, 0.5f, 6, 10, 1.0f, S_AQUA);   // clip
    primEll(-0.40f, 2.715f, -0.10f, 0.042f, 0.026f, 0.042f, 0, 0.5f, 5, 8, 1.0f, S_WHITE);
    float pt[7][3];
    for (int i = 0; i < 7; i++) {
        float t = i / 6.0f;
        pt[i][0] = -0.40f - 0.24f * t - 0.03f * t * t; pt[i][1] = 2.72f + 0.62f * t; pt[i][2] = -0.10f;
    }
    primTube((const float (*)[3])pt, 7, 0.014f, 0.010f, 5, 0);                               // the rod
    primBall(pt[6][0], pt[6][1] + 0.01f, pt[6][2], 0.040f, S_BLUE);                          // bead
    primBall(pt[6][0] - 0.012f, pt[6][1] + 0.025f, pt[6][2] + 0.026f, 0.011f, S_WHITE);
    primBall(pt[3][0], pt[3][1], pt[3][2], 0.022f, S_AQUA);                                  // little joint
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
    cixOver = 0;
    if (wearSt[W_HEADSET]) buildHeadset();
    if (wearSt[W_HAIR]) buildHair();
    if (wearSt[W_GLASSES]) buildGlasses();
    if (wearSt[W_TIE]) buildTie();
    if (wearSt[W_BAG]) buildBag();
    if (wearSt[W_BOWL]) buildBowl();
    if (wearSt[W_DOLPHIN]) buildDolphin();
    if (wearSt[W_NECKLACE]) buildNecklace();
    if (wearSt[W_BUDDY]) buildBuddy();
    if (wearSt[W_SHADES]) buildShades();
    if (wearSt[W_JACKET]) buildJacket();
    if (wearSt[W_SKIRT]) buildSkirt();
    if (wearSt[W_ANTENNA]) buildAntenna();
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
    const float *cLens = lensCol[wearSt[W_SHADES] <= SHADE_N ? wearSt[W_SHADES] : 0];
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
                                   cOrange, cLime, cAqua, cBlue, cSun, cLens};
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
    sv.ver = 6; // 2 = the floating-parts body, 3 = the new items, 4 = more item slots, 5 = the shades, 6 = jacket, skirt and antenna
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
    int ok = got >= offsetof(CharSave, pad) + sizeof(sv.pad) && memcmp(sv.magic, "BHCH", 4) == 0 && sv.ver >= 1 && sv.ver <= 6;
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
        if (i == W_SHADES && sv.ver < 5) { st = 0; col = wearDefault[i]; }                          // (the shades came in version 5)
        if (i >= W_JACKET && sv.ver < 6) { st = 0; col = wearDefault[i]; }                          // (the clothes came in version 6)
        wearSt[i] = (unsigned char)(st < wearCount[i] ? st : 0);
        wearCol[i] = (unsigned char)(col < NPAL ? col : 0);
        if (!wearOwned(i)) wearSt[i] = 0; // shop items you have not bought stay off
        if (i == W_SHADES && wearSt[i] && !shadeOwned(wearSt[i])) wearSt[i] = 0;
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
    shopOwned = sv.owned & (((1u << W_SHADES) - 1) & ~((1u << W_BOWL) - 1)); // only the shop items can be owned
    for (int v = 1; v <= SHADE_N; v++) shopOwned |= sv.owned & SHADE_BIT(v);
    if (sv.owned & (1u << W_SHADES)) shopOwned |= SHADE_BIT(1); // (the first shades were the green ones)
    shopOwned |= sv.owned & (CAR_BIT | OUTFIT_BIT); // the Bubble Car and the Aero Outfit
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
#define MAX_PEERS 3               // other players in a multiplayer room (4 with you); their meshes live after the NPCs'
#define NPC_WEAR_TRIS 9000        // how many triangles of items an NPC may wear (your own character may wear all 25500)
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
    NpcPiece pc[PIECE_MAX];
} NpcRt;                           // (runtime only)

// What NPC files of version 2 and 3 hold (the shades, but not the clothes yet)
#define W_N_V2 10
typedef struct {
    PartCfg part[P_N];
    unsigned char pcol[P_N], eye, wst[W_N_V2], wcol[W_N_V2], gloss, mirror, swing;
} LookCfgV2;
typedef struct {
    char name[NPC_NAME_MAX + 4], line[NPC_LINE_MAX + 4];
    float x, z;
    unsigned char area, mode, pad[2];
    LookCfgV2 look;
} NpcRecV2;

// What NPC files of version 1 hold (before the shades: one item fewer)
#define W_N_V1 9
typedef struct {
    PartCfg part[P_N];
    unsigned char pcol[P_N], eye, wst[W_N_V1], wcol[W_N_V1], gloss, mirror, swing;
} LookCfgV1;
typedef struct {
    char name[NPC_NAME_MAX + 4], line[NPC_LINE_MAX + 4];
    float x, z;
    unsigned char area, mode, pad[2];
    LookCfgV1 look;
} NpcRecV1;

static NpcRec npcRec[MAX_NPC];
#define MANN (MAX_NPC + MAX_PEERS) // the two glass mannequins in the mall (MANN = she, MANN + 1 = he)
static NpcRt npcRt[MAX_NPC + MAX_PEERS + 2]; // (the last two are the glass mannequins in the mall)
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
    h.ver = 4; // 2 = the looks have the shades, 3 = (same data) the NPCs by the plaza benches were cleared once, 4 = the looks have the clothes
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
    int ok = fread(&h, sizeof(h), 1, f) == 1 && memcmp(h.magic, "BHNP", 4) == 0 && (h.ver >= 1 && h.ver <= 4) && h.count >= 0;
    if (ok) {
        int n = h.count > MAX_NPC ? MAX_NPC : h.count;
        if (h.ver >= 4) npcN = (int)fread(npcRec, sizeof(NpcRec), n, f);
        else if (h.ver >= 2) { // a file from before the clothes: copy each NPC over, with the clothes off
            for (npcN = 0; npcN < n; npcN++) {
                NpcRecV2 o;
                if (fread(&o, sizeof(o), 1, f) != 1) break;
                NpcRec *r = &npcRec[npcN];
                memset(r, 0, sizeof(*r));
                memcpy(r->name, o.name, sizeof(r->name));
                memcpy(r->line, o.line, sizeof(r->line));
                r->x = o.x; r->z = o.z; r->area = o.area; r->mode = o.mode;
                lookDefault(&r->look);
                memcpy(r->look.part, o.look.part, sizeof(r->look.part));
                memcpy(r->look.pcol, o.look.pcol, sizeof(r->look.pcol));
                r->look.eye = o.look.eye;
                for (int w = 0; w < W_N_V2; w++) { r->look.wst[w] = o.look.wst[w]; r->look.wcol[w] = o.look.wcol[w]; }
                r->look.gloss = o.look.gloss; r->look.mirror = o.look.mirror; r->look.swing = o.look.swing;
            }
        }
        else { // an older file: copy each NPC over, with the new items off
            for (npcN = 0; npcN < n; npcN++) {
                NpcRecV1 o;
                if (fread(&o, sizeof(o), 1, f) != 1) break;
                NpcRec *r = &npcRec[npcN];
                memset(r, 0, sizeof(*r));
                memcpy(r->name, o.name, sizeof(r->name));
                memcpy(r->line, o.line, sizeof(r->line));
                r->x = o.x; r->z = o.z; r->area = o.area; r->mode = o.mode;
                lookDefault(&r->look);
                memcpy(r->look.part, o.look.part, sizeof(r->look.part));
                memcpy(r->look.pcol, o.look.pcol, sizeof(r->look.pcol));
                r->look.eye = o.look.eye;
                for (int w = 0; w < W_N_V1; w++) { r->look.wst[w] = o.look.wst[w]; r->look.wcol[w] = o.look.wcol[w]; }
                r->look.gloss = o.look.gloss; r->look.mirror = o.look.mirror; r->look.swing = o.look.swing;
            }
        }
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
    if (ok && h.ver < 3) { // one time only: take away any NPC standing at one of the plaza benches, then remember that in the save
        int keep = 0;
        for (int i = 0; i < npcN; i++) {
            int atBench = 0;
            if (npcRec[i].area == 0)
                for (int b = 0; b < PZ_BENCHES; b++) {
                    float bx, bz, ox, oz;
                    benchSpot(b, &bx, &bz, &ox, &oz);
                    if (pzNear(npcRec[i].x, npcRec[i].z, bx, bz, 3.2f)) atBench = 1;
                }
            if (!atBench) { if (keep != i) npcRec[keep] = npcRec[i]; keep++; }
        }
        for (int i = keep; i < npcN; i++) memset(&npcRec[i], 0, sizeof(NpcRec));
        npcN = keep;
        saveNpcs();
    }
}

// ---- The two glass mannequins in the mall: their own looks (you can adjust their bodies in the Aero Boutique) ----
// mannHas[w] = 0: the standard mannequin (posed glass doll wearing the Aero Outfit); 1: the look you made, saved in mannequins.sav
#define MANN_FILE SAVE_DIR "/mannequins.sav"
static LookCfg mannLook[2];
static int mannHas[2];
static void mannLookDefault(int w, LookCfg *ml) // w = 0 she, 1 he
{
    lookDefault(ml);
    for (int p = 0; p < P_N; p++) ml->pcol[p] = 35; // Pearl (the glass look comes from how it is drawn)
    ml->wst[W_JACKET] = ml->wst[W_ANTENNA] = 1;
    ml->wst[W_SKIRT] = w == 0 ? 1 : 0;              // she wears the whole Aero Outfit, he wears the jacket and antenna clip
}
static int mannSave(void)
{
    mkdir("sdmc:/3ds", 0777);
    mkdir(SAVE_DIR, 0777);
    FILE *f = fopen(MANN_FILE, "wb");
    if (!f) return 0;
    unsigned int hd[3] = {0x52424D48u /* "HMBR" */, (unsigned int)sizeof(LookCfg), 0};
    int ok = fwrite(hd, sizeof(hd), 1, f) == 1 && fwrite(mannHas, sizeof(mannHas), 1, f) == 1 && fwrite(mannLook, sizeof(mannLook), 1, f) == 1 && fwrite(mannPos, sizeof(mannPos), 1, f) == 1;
    fclose(f);
    return ok;
}
static void mannLoad(void)
{
    mannHas[0] = mannHas[1] = 0;
    FILE *f = fopen(MANN_FILE, "rb");
    if (!f) return;
    unsigned int hd[3];
    int h[2];
    LookCfg l[2];
    if (fread(hd, sizeof(hd), 1, f) == 1 && (hd[0] == 0x52424D48u || hd[0] == 0x51424D48u) && hd[1] == (unsigned int)sizeof(LookCfg) &&
        fread(h, sizeof(h), 1, f) == 1 && fread(l, sizeof(l), 1, f) == 1) // (a file from another version of the game is ignored)
        for (int w = 0; w < 2; w++)
            if (h[w] && hd[0] == 0x52424D48u) { mannLook[w] = l[w]; lookClean(&mannLook[w]); mannHas[w] = 1; }
    float pos[2][3];
    if (fread(pos, sizeof(pos), 1, f) == 1)
        for (int w = 0; w < 2; w++) {
            if (!(pos[w][0] == pos[w][0]) || !(pos[w][1] == pos[w][1]) || !(pos[w][2] == pos[w][2])) continue; // (never trust a number from a file)
            mannPos[w][0] = clampR(pos[w][0], -8.9f, 8.9f);
            mannPos[w][1] = clampR(pos[w][1], -12.9f, 2.2f);
            mannPos[w][2] = clampR(pos[w][2], -6.3f, 6.3f);
        }
    fclose(f);
}

// ---- Lighting an NPC and copying it into its own buffer ----
// Needs: the NPC's look is loaded into the character globals (lookSet) and charBuildWear() has run.
// Returns 0 when there is not enough memory (the old mesh, if any, stays).
#define MANN_MEM_RESERVE (1024 * 1024) // the glass mannequins may use more of the memory that is kept free (they are what the mall is for)
static int npcBakeR(int i, size_t reserve)
{
    NpcRt *rt = &npcRt[i];
    int nv = charVboUsed - charVbo;
    if (nv <= 0) return 0;
    size_t bytes = (size_t)nv * sizeof(Vertex);
    if ((size_t)linearSpaceFree() < bytes + reserve) return 0;
    Vertex *nb = (Vertex *)linearAlloc(bytes);
    if (!nb) return 0;
    shadeHero(0); // the light stays in front of the NPC, whichever way it turns
    memcpy(nb, vbo + charVbo, bytes);
    GSPGPU_FlushDataCache(nb, bytes);
    if (rt->vbo) linearFree(rt->vbo);
    rt->vbo = nb;
    rt->nv = nv;
    rt->np = 0;
    for (int k = 0; k < pieceN && rt->np < PIECE_MAX; k++)
        if (pieces[k].ni > 0) {
            NpcPiece *q = &rt->pc[rt->np++];
            q->part = (signed char)pieces[k].part;
            q->wslot = (signed char)pieces[k].wslot;
            q->out0 = pieces[k].out0 - charVbo;
            q->ni = pieces[k].ni;
        }
    return 1;
}
static int npcBake(int i) { return npcBakeR(i, NPC_MEM_RESERVE); }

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
        if (r->area != area || (netVisit && area == 1)) continue;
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
        if (npcRec[i].area != area || (netVisit && area == 1)) continue;
        float dx = npcRt[i].x - px, dz = npcRt[i].z - pz, d = dx * dx + dz * dz;
        if (d < bd) { bd = d; best = i; }
    }
    return best;
}

// NPCs are solid: you can't walk into one (but you can always walk away from one you are stuck in)
static int npcBlockMove(int area, float nx, float nz, float ox, float oz)
{
    for (int i = 0; i < npcN; i++) {
        if (npcRec[i].area != area || (netVisit && area == 1)) continue;
        float dn = sqrtf((nx - npcRt[i].x) * (nx - npcRt[i].x) + (nz - npcRt[i].z) * (nz - npcRt[i].z));
        float dold = sqrtf((ox - npcRt[i].x) * (ox - npcRt[i].x) + (oz - npcRt[i].z) * (oz - npcRt[i].z));
        if (dn < NPC_RADIUS && dn < dold) return 1;
    }
    return 0;
}

static int blockedGarden(float x, float z)
{
    if (x < -10.6f || x > 10.6f || z < -11.6f || z > 7.6f) return 1;           // the fence
    // things you can't walk through: centre x, centre z, half width, half depth
    static const float solid[][4] = {
        {-GD_STALL_X, GD_STALL_Z, 2.0f, 1.1f}, {GD_STALL_X, GD_STALL_Z, 2.0f, 1.1f}, // the two stalls
        {-7.4f, -2.9f, 1.15f, 3.25f}, {7.4f, -2.9f, 1.15f, 3.25f},                   // the two side beds
        {-9.4f, -7.6f, 0.55f, 0.55f}, {-10.0f, -10.3f, 0.45f, 0.45f},                // trunks
        {9.6f, -8.0f, 0.65f, 0.65f}, {10.0f, 3.9f, 0.45f, 0.45f}, {0.0f, -10.6f, 0.45f, 0.45f},
        {-10.0f, -3.0f, 0.6f, 0.6f}, {10.4f, -3.2f, 0.6f, 0.6f},                     // bamboo
        {-8.4f, 3.6f, 1.4f, 1.4f}, {-5.0f, -8.4f, 0.7f, 0.7f},                        // fountain, umbrella table
        {5.6f, -8.8f, 0.95f, 0.95f}, {8.2f, 2.3f, 1.15f, 0.5f},                       // well, hay
        {-2.05f, 7.1f, 0.2f, 0.2f}, {2.05f, 7.1f, 0.2f, 0.2f},                       // the gate posts
        {-8.6f, 7.3f, 1.7f, 0.15f}, {8.6f, 7.3f, 1.35f, 0.15f}};                     // the two signs by the gate
    for (unsigned i = 0; i < sizeof(solid) / sizeof(solid[0]); i++)
        if (fabsf(x - solid[i][0]) < solid[i][2] && fabsf(z - solid[i][1]) < solid[i][3]) return 1;
    return 0;
}

static int walkBlocked(int inside, float x, float z, float ox, float oz)
{
    int solid = inside == 4 ? blockedGarden(x, z) : inside == 3 ? blockedBack(x, z) : inside == 2 ? blockedMall(x, z) : inside ? blockedIn(x, z) : (blocked(x, z) && !inPool(x, z)); // you can swim in the pool (NPCs stay out)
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
        if (npcRec[i].area != area || (netVisit && area == 1) || !rt->vbo) continue;
        float dx = rt->x - px, dz = rt->z - pz;
        float nd = gfxLow ? 15.0f : NPC_DRAW_DIST;
        if (dx * dx + dz * dz > nd * nd) continue;
        if (!area && !inView(rt->x, rt->z, 2.5f)) continue; // out of the picture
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
    for (int i = 0; i < MAX_NPC + MAX_PEERS; i++) if (npcRt[i].vbo) { linearFree(npcRt[i].vbo); npcRt[i].vbo = NULL; }
}

// At start-up: read the save and light every NPC (borrowing the character mesh, then giving it back)
static void npcLoadAll(void)
{
    loadNpcs();
    mannLoad();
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

// ---- The glowing green glass room (a bit like Frutiger Space) with the round white platform the character stands on ----
static int stageStart, stageCount;
#define ST_SEG 32
#define ST_WALL_R 12.0f
#define ST_FLOOR_Y (-0.3f)

static void stQ(const float p[4][3], const float c[4][3]) // one quad, corners in order
{
    static const int o[6] = {0, 1, 2, 0, 2, 3};
    for (int k = 0; k < 6; k++) add(p[o[k]][0], p[o[k]][1], p[o[k]][2], c[o[k]][0], c[o[k]][1], c[o[k]][2]);
}

static void stRing(float r0, float r1, float y, const float *c0, const float *c1) // flat ring, colour fades inner -> outer
{
    for (int i = 0; i < ST_SEG; i++) {
        float a0 = 2 * CPI * i / ST_SEG, a1 = 2 * CPI * (i + 1) / ST_SEG;
        const float p[4][3] = {{r0 * cosf(a0), y, r0 * sinf(a0)}, {r1 * cosf(a0), y, r1 * sinf(a0)},
                               {r1 * cosf(a1), y, r1 * sinf(a1)}, {r0 * cosf(a1), y, r0 * sinf(a1)}};
        const float c[4][3] = {{c0[0], c0[1], c0[2]}, {c1[0], c1[1], c1[2]}, {c1[0], c1[1], c1[2]}, {c0[0], c0[1], c0[2]}};
        stQ(p, c);
    }
}

static void stArc(float r0, float r1, float a0, float a1, float y, int segs, const float *col) // part of a flat ring
{
    for (int i = 0; i < segs; i++) {
        float s0 = a0 + (a1 - a0) * i / segs, s1 = a0 + (a1 - a0) * (i + 1) / segs;
        const float p[4][3] = {{r0 * cosf(s0), y, r0 * sinf(s0)}, {r1 * cosf(s0), y, r1 * sinf(s0)},
                               {r1 * cosf(s1), y, r1 * sinf(s1)}, {r0 * cosf(s1), y, r0 * sinf(s1)}};
        const float c[4][3] = {{col[0], col[1], col[2]}, {col[0], col[1], col[2]}, {col[0], col[1], col[2]}, {col[0], col[1], col[2]}};
        stQ(p, c);
    }
}

static void stArrowHead(float r, float half, float ang, float dir, float y, const float *col) // points the way round the ring
{
    float tipA = ang + dir * 0.30f;
    add((r + half) * cosf(ang), y, (r + half) * sinf(ang), col[0], col[1], col[2]);
    add((r - half) * cosf(ang), y, (r - half) * sinf(ang), col[0], col[1], col[2]);
    add(r * cosf(tipA), y, r * sinf(tipA), col[0], col[1], col[2]);
}

static void stWall(float R, float y0, float y1, const float *c0, const float *c1) // a band of the round wall, pane by pane
{
    for (int i = 0; i < ST_SEG; i++) {
        float a0 = 2 * CPI * i / ST_SEG, a1 = 2 * CPI * (i + 1) / ST_SEG;
        float f = (i % 4 == 0) ? 1.07f : (i & 1) ? 0.94f : 1.0f; // lighter and darker glass panes
        const float p[4][3] = {{R * cosf(a0), y0, R * sinf(a0)}, {R * cosf(a0), y1, R * sinf(a0)},
                               {R * cosf(a1), y1, R * sinf(a1)}, {R * cosf(a1), y0, R * sinf(a1)}};
        const float c[4][3] = {{c0[0] * f, c0[1] * f, c0[2] * f}, {c1[0] * f, c1[1] * f, c1[2] * f},
                               {c1[0] * f, c1[1] * f, c1[2] * f}, {c0[0] * f, c0[1] * f, c0[2] * f}};
        stQ(p, c);
    }
}

// An outlined hexagon hanging on the wall: ang = where round the wall, v = height, r = size, w = line width
static void stHex(float ang, float v, float r, float w, const float *col)
{
    float R = ST_WALL_R - 0.25f, bx = R * cosf(ang), bz = R * sinf(ang), tx = -sinf(ang), tz = cosf(ang);
    for (int k = 0; k < 6; k++) {
        float a0 = CPI / 3 * k + CPI / 6, a1 = a0 + CPI / 3;
        float o0 = r, i0 = r - w;
        const float p[4][3] = {{bx + tx * o0 * cosf(a0), v + o0 * sinf(a0), bz + tz * o0 * cosf(a0)},
                               {bx + tx * o0 * cosf(a1), v + o0 * sinf(a1), bz + tz * o0 * cosf(a1)},
                               {bx + tx * i0 * cosf(a1), v + i0 * sinf(a1), bz + tz * i0 * cosf(a1)},
                               {bx + tx * i0 * cosf(a0), v + i0 * sinf(a0), bz + tz * i0 * cosf(a0)}};
        const float c[4][3] = {{col[0], col[1], col[2]}, {col[0], col[1], col[2]}, {col[0], col[1], col[2]}, {col[0], col[1], col[2]}};
        stQ(p, c);
    }
}

static void buildStage(void)
{
    const float R = 2.75f; // the platform
    const float wallBot[3] = {0.22f, 0.76f, 0.14f}, wallA[3] = {0.45f, 0.88f, 0.25f}, wallB[3] = {0.66f, 0.96f, 0.48f},
                wallC[3] = {0.84f, 0.99f, 0.74f}, wallTop[3] = {0.96f, 1.0f, 0.92f};
    stWall(ST_WALL_R, ST_FLOOR_Y, 1.0f, wallBot, wallA);
    stWall(ST_WALL_R, 1.0f, 3.5f, wallA, wallB);
    stWall(ST_WALL_R, 3.5f, 7.0f, wallB, wallC);
    stWall(ST_WALL_R, 7.0f, 16.0f, wallC, wallTop);
    { // white rails along the glass
        const float rail[3] = {0.97f, 1.0f, 0.97f};
        stWall(ST_WALL_R - 0.05f, 1.90f, 2.15f, rail, rail);
        stWall(ST_WALL_R - 0.05f, 5.60f, 5.80f, rail, rail);
    }
    { // a pale column of light on the glass
        float a0 = -CPI / 2 + 0.22f, a1 = a0 + 0.12f, R2 = ST_WALL_R - 0.12f;
        const float p[4][3] = {{R2 * cosf(a0), ST_FLOOR_Y, R2 * sinf(a0)}, {R2 * cosf(a0), 15.0f, R2 * sinf(a0)},
                               {R2 * cosf(a1), 15.0f, R2 * sinf(a1)}, {R2 * cosf(a1), ST_FLOOR_Y, R2 * sinf(a1)}};
        const float lo[3] = {0.88f, 1.0f, 0.80f}, hi[3] = {1.0f, 1.0f, 1.0f};
        const float c[4][3] = {{lo[0], lo[1], lo[2]}, {hi[0], hi[1], hi[2]}, {hi[0], hi[1], hi[2]}, {lo[0], lo[1], lo[2]}};
        stQ(p, c);
    }
    { // hexagon outlines, in little honeycomb groups
        const float amber[3] = {1.0f, 0.78f, 0.12f}, pale[3] = {1.0f, 0.97f, 0.75f};
        const float hr = 1.9f, dx = 1.732f * hr / (ST_WALL_R - 0.25f), base = -CPI / 2;
        stHex(base - 0.62f, 3.1f, hr, 0.16f, amber);
        stHex(base - 0.62f + dx, 3.1f, hr, 0.16f, amber);
        stHex(base - 0.62f + dx * 0.5f, 3.1f + 1.5f * hr, hr, 0.16f, amber);
        stHex(base - 0.62f - dx * 0.5f, 3.1f + 1.5f * hr, hr, 0.16f, pale);
        stHex(base + 0.30f, 4.6f, hr, 0.16f, amber);
        stHex(base + 0.30f + dx, 4.6f, hr, 0.16f, pale);
        stHex(base + 0.30f + dx * 0.5f, 4.6f - 1.5f * hr, hr, 0.16f, amber);
        stHex(base - 0.20f, 6.7f, hr * 0.8f, 0.14f, pale);
    }

    // the floor of the room: pale mint around the platform, greener further out
    {
        const float f0[3] = {0.90f, 0.99f, 0.86f}, f1[3] = {0.66f, 0.93f, 0.50f}, f2[3] = {0.36f, 0.78f, 0.22f};
        stRing(R, 5.0f, ST_FLOOR_Y, f0, f1);
        stRing(5.0f, ST_WALL_R, ST_FLOOR_Y, f1, f2);
        const float yel[3] = {1.0f, 0.86f, 0.22f};
        stArc(3.3f, 3.95f, CPI * 0.62f, CPI * 1.12f, ST_FLOOR_Y + 0.02f, 12, yel); // a yellow swoosh on the floor, front left
    }

    // the platform: white, a yellow band, a white band and a green rim, with glossy green sides
    {
        const float w0[3] = {0.99f, 1.0f, 1.0f}, w1[3] = {0.92f, 0.99f, 0.96f}, y0[3] = {1.0f, 0.90f, 0.30f}, y1[3] = {1.0f, 0.80f, 0.14f},
                    g0[3] = {0.40f, 0.85f, 0.30f}, g1[3] = {0.22f, 0.70f, 0.22f};
        stRing(0.0f, 1.70f, 0.0f, w0, w1);
        stRing(1.70f, 2.05f, 0.0f, y0, y1);
        stRing(2.05f, 2.50f, 0.0f, w1, w0);
        stRing(2.50f, R, 0.0f, g0, g1);
        for (int i = 0; i < ST_SEG; i++) { // the side
            float a0 = 2 * CPI * i / ST_SEG, a1 = 2 * CPI * (i + 1) / ST_SEG;
            const float p[4][3] = {{R * cosf(a0), 0, R * sinf(a0)}, {R * cosf(a0), ST_FLOOR_Y, R * sinf(a0)},
                                   {R * cosf(a1), ST_FLOOR_Y, R * sinf(a1)}, {R * cosf(a1), 0, R * sinf(a1)}};
            const float c[4][3] = {{0.30f, 0.80f, 0.28f}, {0.08f, 0.48f, 0.20f}, {0.08f, 0.48f, 0.20f}, {0.30f, 0.80f, 0.28f}};
            stQ(p, c);
        }
        // two green arrows on the platform in front of the character: turn the character round
        const float dark[3] = {0.06f, 0.50f, 0.16f}, lite[3] = {0.28f, 0.88f, 0.34f};
        const float ar = 2.20f;
        stArc(ar - 0.20f, ar + 0.20f, CPI * 0.62f, CPI * 0.90f, 0.03f, 8, dark);   // left arrow
        stArrowHead(ar, 0.50f, CPI * 0.90f, 1.0f, 0.03f, dark);
        stArc(ar - 0.13f, ar + 0.13f, CPI * 0.62f, CPI * 0.90f, 0.06f, 8, lite);
        stArrowHead(ar, 0.40f, CPI * 0.90f, 1.0f, 0.06f, lite);
        stArc(ar - 0.20f, ar + 0.20f, CPI * 0.10f, CPI * 0.38f, 0.03f, 8, dark);   // right arrow
        stArrowHead(ar, 0.50f, CPI * 0.10f, -1.0f, 0.03f, dark);
        stArc(ar - 0.13f, ar + 0.13f, CPI * 0.10f, CPI * 0.38f, 0.06f, 8, lite);
        stArrowHead(ar, 0.40f, CPI * 0.10f, -1.0f, 0.06f, lite);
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
    for (int i = 0; i < 5; i++) { // round the back: a little patch of wallpaper that does not belong here
        float x0 = SEC_X - MALL_X - 0.375f + i * 0.15f, k = i % 2 ? 0.86f : 1.0f, top = 1.85f + ((i * 5) % 3) * 0.09f;
        addT(x0, 0.28f, -MALL_HD - 0.04f, 0.74f * k, 0.72f * k, 0.50f * k);
        addT(x0 + 0.15f, 0.28f, -MALL_HD - 0.04f, 0.74f * k, 0.72f * k, 0.50f * k);
        addT(x0 + 0.15f, top, -MALL_HD - 0.04f, 0.81f * k, 0.80f * k, 0.60f * k);
        addT(x0, 0.28f, -MALL_HD - 0.04f, 0.74f * k, 0.72f * k, 0.50f * k);
        addT(x0 + 0.15f, top, -MALL_HD - 0.04f, 0.81f * k, 0.80f * k, 0.60f * k);
        addT(x0, top, -MALL_HD - 0.04f, 0.81f * k, 0.80f * k, 0.60f * k);
    }
}

// ---- The Bubble Car shop: the small Aero Tower from tower.h, lit like the mall, on a white plaza ----
static void buildTower(void)
{
    tx = TWR_X; ty = twrY; tz = TWR_Z; ts = 1;
    const float W[3] = {0.96f, 0.98f, 1.0f};
    extrude(TWR_HW + TWR_PLINTH, TWR_HD + TWR_PLINTH, 1.6f, 0, 0.28f, W[0], W[1], W[2], 1, 0); // plaza
    for (int q = 0; q < TOW_NT; q++) {
        const MTri *t = &towT[q];
        for (int c = 0; c < 3; c++) {
            const float *v = towV[t->v[c]];
            float nx = t->n[c * 3] / 127.0f, ny = t->n[c * 3 + 1] / 127.0f, nz = t->n[c * 3 + 2] / 127.0f;
            float r = t->r / 255.0f, g = t->g / 255.0f, b = t->b / 255.0f;
            float col[3];
            glossy(nx, ny, nz, r, g, b, col);
            if (t->fl & 2) { col[0] += 0.05f; col[1] += 0.06f; col[2] += 0.08f; } // glass panels shine a little more
            add(TWR_X + TWR_S * v[0], twrY + 0.26f + TWR_S * v[1], TWR_Z + TWR_S * v[2], col[0], col[1], col[2]);
        }
    }
    box(-1.8f, 0.28f, TWR_HD + 0.08f, 1.8f, 0.34f, TWR_HD + 0.85f, 0.15f, 0.58f, 0.97f); // blue welcome mat at the door
}

// ---- The Aero Dome: a green glass half globe with a blue frame, an entrance, and a yellow teleport pad inside ----
// (flat shapes with plain colours, put down on the floor)
static void domeDisc(float cx, float y, float cz, float rad, int seg, float r, float g, float b)
{
    for (int i = 0; i < seg; i++) {
        float a0 = 2.0f * (float)M_PI * i / seg, a1 = 2.0f * (float)M_PI * (i + 1) / seg;
        addT(cx, y, cz, r, g, b);
        addT(cx + cosf(a0) * rad, y, cz + sinf(a0) * rad, r, g, b);
        addT(cx + cosf(a1) * rad, y, cz + sinf(a1) * rad, r, g, b);
    }
}
static void domeRing(float cx, float y, float cz, float r0, float r1, int seg, float r, float g, float b)
{
    for (int i = 0; i < seg; i++) {
        float a0 = 2.0f * (float)M_PI * i / seg, a1 = 2.0f * (float)M_PI * (i + 1) / seg;
        addT(cx + cosf(a0) * r0, y, cz + sinf(a0) * r0, r, g, b); addT(cx + cosf(a0) * r1, y, cz + sinf(a0) * r1, r, g, b); addT(cx + cosf(a1) * r1, y, cz + sinf(a1) * r1, r, g, b);
        addT(cx + cosf(a0) * r0, y, cz + sinf(a0) * r0, r, g, b); addT(cx + cosf(a1) * r1, y, cz + sinf(a1) * r1, r, g, b); addT(cx + cosf(a1) * r0, y, cz + sinf(a1) * r0, r, g, b);
    }
}
// Chunky letters lying on the floor (5 x 7 squares each), readable from the entrance side
static const char fgLetters[] = "ABCEIKMORSTXLPGDHNUVF";
static const char fgGlyph[21][7][6] = {
    {"01110", "10001", "10001", "11111", "10001", "10001", "10001"}, // A
    {"11110", "10001", "10001", "11110", "10001", "10001", "11110"}, // B
    {"01111", "10000", "10000", "10000", "10000", "10000", "01111"}, // C
    {"11111", "10000", "10000", "11110", "10000", "10000", "11111"}, // E
    {"11111", "00100", "00100", "00100", "00100", "00100", "11111"}, // I
    {"10001", "10010", "10100", "11000", "10100", "10010", "10001"}, // K
    {"10001", "11011", "10101", "10101", "10001", "10001", "10001"}, // M
    {"01110", "10001", "10001", "10001", "10001", "10001", "01110"}, // O
    {"11110", "10001", "10001", "11110", "10100", "10010", "10001"}, // R
    {"01111", "10000", "10000", "01110", "00001", "00001", "11110"}, // S
    {"11111", "00100", "00100", "00100", "00100", "00100", "00100"}, // T
    {"10001", "10001", "01010", "00100", "01010", "10001", "10001"}, // X
    {"10000", "10000", "10000", "10000", "10000", "10000", "11111"}, // L
    {"11110", "10001", "10001", "11110", "10000", "10000", "10000"}, // P
    {"01111", "10000", "10000", "10111", "10001", "10001", "01111"}, // G
    {"11110", "10001", "10001", "10001", "10001", "10001", "11110"}, // D
    {"10001", "10001", "10001", "11111", "10001", "10001", "10001"}, // H
    {"10001", "11001", "10101", "10101", "10011", "10001", "10001"}, // N
    {"10001", "10001", "10001", "10001", "10001", "10001", "01110"}, // U
    {"10001", "10001", "10001", "10001", "01010", "01010", "00100"}, // V
    {"11111", "10000", "10000", "11110", "10000", "10000", "10000"}, // F
};
static void floorText(const char *txt, float cx, float y, float cz, float px, float r, float g, float b)
{
    int n = (int)strlen(txt);
    float x0 = cx - (n * 6 - 1) * px * 0.5f;
    for (int c = 0; c < n; c++) {
        const char *ix = txt[c] == ' ' ? NULL : strchr(fgLetters, txt[c]);
        if (!ix) continue;
        int gi = (int)(ix - fgLetters);
        for (int row = 0; row < 7; row++)
            for (int col = 0; col < 5;) { // one flat piece for each run of squares in a row
                if (fgGlyph[gi][row][col] != '1') { col++; continue; }
                int e = col;
                while (e < 5 && fgGlyph[gi][row][e] == '1') e++;
                float xa = x0 + (c * 6 + col) * px, xb = x0 + (c * 6 + e) * px;
                float za = cz + (row - 3.5f) * px, zb = za + px;
                addT(xa, y, za, r, g, b); addT(xa, y, zb, r, g, b); addT(xb, y, zb, r, g, b);
                addT(xa, y, za, r, g, b); addT(xb, y, zb, r, g, b); addT(xb, y, za, r, g, b);
                col = e;
            }
    }
}
static void mlQuad(float x0, float y0, float x1, float y1, float z, float r, float g, float b) // a flat piece facing the door
{
    addT(x0, y0, z, r, g, b); addT(x1, y0, z, r, g, b); addT(x1, y1, z, r, g, b);
    addT(x0, y0, z, r, g, b); addT(x1, y1, z, r, g, b); addT(x0, y1, z, r, g, b);
}
#define DOME_ROWS 12                 // the glass is 12 rings high and 48 slices round (the entrance leaves out 4 slices x 3 rings)
#define DOME_COLS 48
static int domeGate(int i, int j) { return i >= 9 && j >= 10 && j <= 13; } // a glass cell that is part of the entrance
static void domeV(float a, float t) // one corner of the glass: pale green on top, deeper green low down
{
    float nx = sinf(a) * cosf(t), ny = cosf(a), nz = sinf(a) * sinf(t);
    float k = clamp01(0.35f + 0.50f * ny - 0.25f * nx + 0.15f * nz);
    k *= k;
    addT(nx * DOME_R, DOME_FY + ny * DOME_R, nz * DOME_R, mix(0.16f, 0.60f, k), mix(0.66f, 0.98f, k), mix(0.28f, 0.58f, k));
}
// A ribbon of the blue frame on the glass, from (a0, t0) to (a1, t1), half a width of da (up and down) and dt (round)
static void domeRib(float a0, float t0, float a1, float t1, float da, float dt)
{
    const float R = DOME_R * 1.012f;
    const float aa[4] = {a0 - da, a0 + da, a1 - da, a1 + da}, tt[4] = {t0 - dt, t0 + dt, t1 - dt, t1 + dt};
    float p[4][3];
    for (int k = 0; k < 4; k++) {
        p[k][0] = sinf(aa[k]) * cosf(tt[k]) * R; p[k][1] = DOME_FY + cosf(aa[k]) * R; p[k][2] = sinf(aa[k]) * sinf(tt[k]) * R;
    }
    static const int q[6] = {0, 1, 3, 0, 3, 2};
    for (int k = 0; k < 6; k++) addT(p[q[k]][0], p[q[k]][1], p[q[k]][2], 0.10f, 0.50f, 0.96f);
}
// The floating sign: a rotten black board with a torn yellow edge, claw marks and BACKROOMS dripping in red on both
// sides. Built round (0, 0, 0); while you play it hangs crooked over the pad, twitching and flickering.
static void buildDomeSign(void)
{
    tx = 0; ty = 0; tz = 0; ts = 1;
    domeSignStart = count;
    box(-2.15f, -0.52f, -0.07f, 2.15f, 0.52f, 0.07f, 0.30f, 0.25f, 0.09f);
    for (int i = 0; i < 17; i++) { // ragged bits sticking out of the top and bottom edges
        float x = -2.15f + i * 0.253f, up = 0.05f + ((i * 7) % 5) * 0.045f, dn = 0.05f + ((i * 3) % 4) * 0.06f;
        for (int k = 0; k < 2; k++) {
            float y = k ? -0.52f : 0.52f, tip = k ? -0.52f - dn : 0.52f + up;
            addT(x, y, 0, 0.26f, 0.21f, 0.07f); addT(x + 0.25f, y, 0, 0.26f, 0.21f, 0.07f); addT(x + 0.09f, tip, 0, 0.14f, 0.11f, 0.04f);
        }
    }
    const char *txt = "BACKROOMS";
    const float px = 0.07f, x0 = -(9 * 6 - 1) * 0.07f * 0.5f;
    for (int side = 1; side >= -1; side -= 2) { // front (+z), then back
        float z = side * 0.09f;
        mlQuad(-2.03f, -0.42f, 2.03f, 0.42f, z, 0.035f, 0.025f, 0.015f);
        for (int s = 0; s < 3; s++) { // three claw marks
            float x = 0.55f + s * 0.22f;
            addT(side * x, 0.42f, z + side * 0.004f, 0.30f, 0.26f, 0.14f);
            addT(side * (x + 0.05f), 0.42f, z + side * 0.004f, 0.30f, 0.26f, 0.14f);
            addT(side * (x - 0.50f), -0.40f, z + side * 0.004f, 0.12f, 0.10f, 0.05f);
        }
        for (int c = 0; c < 9; c++) {
            int gi = (int)(strchr(fgLetters, txt[c]) - fgLetters);
            float jolt = (((c * 5) % 7) - 3) * 0.018f; // no letter sits quite straight
            for (int row = 0; row < 7; row++)
                for (int col = 0; col < 5; col++)
                    if (fgGlyph[gi][row][col] == '1') {
                        float xa = x0 + (c * 6 + col) * px, y = (3.5f - row) * px + jolt;
                        mlQuad(side * xa, y - px, side * (xa + px), y, z + side * 0.012f, 0.80f, 0.02f, 0.01f);
                    }
            for (int d = 0; d < 2; d++) { // drips running down from the foot of the letter
                int col = d ? 4 - c % 2 : c % 3;
                if (fgGlyph[gi][6][col] != '1' || (d && c % 3 == 1)) col = 0;
                if (fgGlyph[gi][6][col] != '1') continue;
                float xa = x0 + (c * 6 + col) * px + 0.012f, y = -3.5f * px + jolt;
                float len = 0.10f + ((c * 11 + d * 5) % 7) * 0.055f;
                mlQuad(side * xa, y - len, side * (xa + 0.035f), y, z + side * 0.016f, 0.55f, 0.0f, 0.0f);
                mlQuad(side * (xa - 0.012f), y - len - 0.055f, side * (xa + 0.047f), y - len, z + side * 0.016f, 0.62f, 0.0f, 0.0f);
            }
        }
    }
    domeSignCount = count - domeSignStart;
}
// The floating sign over the blue pad: a bright blue glass board with GAMES in white on both sides
static void buildGamesSign(void)
{
    tx = 0; ty = 0; tz = 0; ts = 1;
    gamesSignStart = count;
    box(-1.45f, -0.52f, -0.07f, 1.45f, 0.52f, 0.07f, 0.10f, 0.45f, 0.90f);
    box(-1.45f, 0.46f, -0.08f, 1.45f, 0.52f, 0.08f, 0.80f, 0.97f, 1.0f);
    box(-1.45f, -0.52f, -0.08f, 1.45f, -0.46f, 0.08f, 0.80f, 0.97f, 1.0f);
    const char *txt = "GAMES";
    const float px = 0.08f, x0 = -(5 * 6 - 1) * 0.08f * 0.5f;
    for (int side = 1; side >= -1; side -= 2) { // front (+z), then back
        float z = side * 0.09f;
        mlQuad(-1.33f, -0.42f, 1.33f, 0.42f, z, 0.05f, 0.33f, 0.78f);
        for (int c = 0; c < 5; c++) {
            int gi = (int)(strchr(fgLetters, txt[c]) - fgLetters);
            for (int row = 0; row < 7; row++)
                for (int col = 0; col < 5; col++)
                    if (fgGlyph[gi][row][col] == '1') {
                        float xa = x0 + (c * 6 + col) * px, y = (3.5f - row) * px;
                        mlQuad(side * xa, y - px, side * (xa + px), y, z + side * 0.012f, 0.93f, 1.0f, 1.0f);
                    }
        }
    }
    gamesSignCount = count - gamesSignStart;
}
// GARDEN_V2_BEGIN
// ---- Aero Garden look: chunky toy bricks (flat colours, square blocks, light from above, nothing shiny) ----
static const float vShadeHard[6] = {1.00f, 0.55f, 0.84f, 0.66f, 0.76f, 0.60f}; // top, bottom, +z, -z, +x, -x
static const float vShadeSoft[6] = {1.00f, 0.90f, 0.95f, 0.88f, 0.92f, 0.86f};  // (the clouds: soft, so they stay white)
static const float *vSh = vShadeHard;

static void vface(int f, float x0, float y0, float z0, float x1, float y1, float z1, float r, float g, float b)
{
    float p[4][3], s = vSh[f];
    if (f < 2) {
        float y = f ? y0 : y1;
        float q[4][3] = {{x0, y, z0}, {x1, y, z0}, {x1, y, z1}, {x0, y, z1}};
        memcpy(p, q, sizeof(p));
    } else if (f < 4) {
        float z = f == 2 ? z1 : z0;
        float q[4][3] = {{x0, y0, z}, {x1, y0, z}, {x1, y1, z}, {x0, y1, z}};
        memcpy(p, q, sizeof(p));
    } else {
        float x = f == 4 ? x1 : x0;
        float q[4][3] = {{x, y0, z0}, {x, y0, z1}, {x, y1, z1}, {x, y1, z0}};
        memcpy(p, q, sizeof(p));
    }
    r *= s; g *= s; b *= s;
    static const int o[6] = {0, 1, 2, 0, 2, 3};
    for (int k = 0; k < 6; k++) addT(p[o[k]][0], p[o[k]][1], p[o[k]][2], r, g, b);
}
static void vbox(float x0, float y0, float z0, float x1, float y1, float z1, float r, float g, float b) // a square block (no underside when it sits on the ground)
{
    vface(0, x0, y0, z0, x1, y1, z1, r, g, b);
    vface(2, x0, y0, z0, x1, y1, z1, r, g, b);
    vface(3, x0, y0, z0, x1, y1, z1, r, g, b);
    vface(4, x0, y0, z0, x1, y1, z1, r, g, b);
    vface(5, x0, y0, z0, x1, y1, z1, r, g, b);
    if (y0 > 0.02f) vface(1, x0, y0, z0, x1, y1, z1, r, g, b);
}
static void vflat(float x0, float z0, float x1, float z1, float y, float r, float g, float b) // a flat tile on the ground
{
    vface(0, x0, y, z0, x1, y, z1, r, g, b);
}

// A little 3D grid of cubes: fill it in, then gvMesh() turns it into blocks and only builds the faces you can see
#define GVX 20
#define GVY 24
static unsigned char gvc[GVY][GVX][GVX];   // [y][z][x]: 0 = empty, otherwise a colour number (1..8)
static float gvPal[8][3];
static void gvClear(void) { memset(gvc, 0, sizeof(gvc)); }
static void gvSet(int x, int y, int z, int c)
{
    if (x >= 0 && x < GVX && y >= 0 && y < GVY && z >= 0 && z < GVX) gvc[y][z][x] = (unsigned char)c;
}
static void gvFill(int x0, int y0, int z0, int x1, int y1, int z1, int c)
{
    for (int y = y0; y <= y1; y++)
        for (int z = z0; z <= z1; z++)
            for (int x = x0; x <= x1; x++) gvSet(x, y, z, c);
}
static void gvPalSet(int i, float r, float g, float b) { gvPal[i][0] = r; gvPal[i][1] = g; gvPal[i][2] = b; }
static int gvEmpty(int x, int y, int z)
{
    return x < 0 || x >= GVX || y < 0 || y >= GVY || z < 0 || z >= GVX || !gvc[y][z][x];
}
static void gvMesh(float ox, float oy, float oz, float cs, int seed) // cell (GVX/2, 0, GVX/2) starts at (ox, oy, oz)
{
    for (int y = 0; y < GVY; y++)
    {
        for (int z = 0; z < GVX; z++)
            for (int x = 0; x < GVX; x++) {
                int c = gvc[y][z][x];
                if (!c) continue;
                const float *p = gvPal[c - 1];
                float j = 0.94f + 0.12f * bhash(x * 7 + y * 131 + z * 29 + seed * 17); // every block is a hair different
                float r = p[0] * j, g = p[1] * j, b = p[2] * j;
                float X0 = ox + (x - GVX / 2) * cs, Y0 = oy + y * cs, Z0 = oz + (z - GVX / 2) * cs;
                float X1 = X0 + cs, Y1 = Y0 + cs, Z1 = Z0 + cs;
                if (gvEmpty(x, y + 1, z)) vface(0, X0, Y0, Z0, X1, Y1, Z1, r, g, b);
                if (y > 0 && gvEmpty(x, y - 1, z)) vface(1, X0, Y0, Z0, X1, Y1, Z1, r, g, b);
                if (gvEmpty(x, y, z + 1)) vface(2, X0, Y0, Z0, X1, Y1, Z1, r, g, b);
                if (gvEmpty(x, y, z - 1)) vface(3, X0, Y0, Z0, X1, Y1, Z1, r, g, b);
                if (gvEmpty(x + 1, y, z)) vface(4, X0, Y0, Z0, X1, Y1, Z1, r, g, b);
                if (gvEmpty(x - 1, y, z)) vface(5, X0, Y0, Z0, X1, Y1, Z1, r, g, b);
            }
    }
}

// A blocky tree: a square trunk with a few branches and a canopy of overlapping lumps of cubes in three leaf colours
static void voxTree(float cx, float cz, int trunkH, int rad, int thick, float cs, const float pal[3][3], int seed)
{
    gvClear();
    gvPalSet(0, 0.50f, 0.31f, 0.15f);
    for (int i = 0; i < 3; i++) gvPalSet(1 + i, pal[i][0], pal[i][1], pal[i][2]);
    const int c0 = GVX / 2;
    for (int y = 0; y < trunkH + 3; y++) gvFill(c0, y, c0, c0 + thick - 1, y, c0 + thick - 1, 1);
    int side = bhash(seed) < 0.5f ? 1 : -1;                  // two stubby branches reaching out under the leaves
    for (int k = 1; k <= 2; k++) {
        gvSet(c0 + (thick - 1) * (side > 0) + side * k, trunkH - 1 + k, c0, 1);
        gvSet(c0, trunkH + k - 1, c0 + (thick - 1) * (side < 0) - side * k, 1);
    }
    int nb = 5 + rad / 2;
    for (int n = 0; n < nb; n++) {
        float ang = 6.2832f * bhash(seed * 5 + n * 3 + 1);
        float d = n == 0 ? 0.0f : rad * 0.62f * (0.55f + 0.6f * bhash(seed * 7 + n));
        float bx = c0 + thick * 0.5f + cosf(ang) * d, bz = c0 + thick * 0.5f + sinf(ang) * d;
        float by = trunkH + 1.0f + (n == 0 ? 2.0f : (bhash(seed * 11 + n) - 0.25f) * 2.4f);
        float br = rad * (n == 0 ? 1.0f : 0.60f + 0.28f * bhash(seed * 13 + n));
        for (int y = (int)(by - br); y <= (int)(by + br) + 1; y++)
            for (int z = (int)(bz - br); z <= (int)(bz + br) + 1; z++)
                for (int x = (int)(bx - br); x <= (int)(bx + br) + 1; x++) {
                    float dx = x + 0.5f - bx, dy = (y + 0.5f - by) * 1.30f, dz = z + 0.5f - bz;
                    if (dx * dx + dy * dy + dz * dz > br * br) continue;
                    int col = 2 + (int)(bhash(x * 3 + y * 5 + z * 7 + seed * 3) * 2.999f);
                    if (x >= 0 && x < GVX && y >= 0 && y < GVY && z >= 0 && z < GVX && gvc[y][z][x] == 1) continue; // (keep the trunk)
                    gvSet(x, y, z, col);
                }
    }
    gvMesh(cx - thick * cs * 0.5f, 0.0f, cz - thick * cs * 0.5f, cs, seed);
}

// Tall bamboo: slim green stalks with darker joints and a few leaf blades at the top
static void gdBamboo(float x, float z, int seed)
{
    for (int i = 0; i < 4; i++) {
        float bx = x + (bhash(seed * 7 + i) - 0.5f) * 1.0f, bz = z + (bhash(seed * 11 + i) - 0.5f) * 1.0f;
        float h = 5.5f + 3.8f * bhash(seed * 13 + i), s = 0.07f + 0.02f * bhash(seed * 3 + i);
        vbox(bx - s, 0.0f, bz - s, bx + s, h, bz + s, 0.46f, 0.74f, 0.24f);
        for (float y = 1.2f; y < h - 0.5f; y += 1.7f) vbox(bx - s - 0.025f, y, bz - s - 0.025f, bx + s + 0.025f, y + 0.08f, bz + s + 0.025f, 0.30f, 0.56f, 0.14f);
        vbox(bx - 0.50f, h - 0.15f, bz - 0.06f, bx + 0.50f, h - 0.07f, bz + 0.06f, 0.36f, 0.72f, 0.22f);
    }
}

// Upright block letters facing +z (or mirrored, for the back of a sign)
static void gdTextC(const char *txt, float cx, float ytop, float z, float px, int mirror, float r, float g, float b)
{
    int n = (int)strlen(txt);
    float x0 = -(n * 6 - 1) * px * 0.5f;
    for (int c = 0; c < n; c++) {
        const char *ix = txt[c] == ' ' ? NULL : strchr(fgLetters, txt[c]);
        if (!ix) continue;
        int gi = (int)(ix - fgLetters);
        for (int row = 0; row < 7; row++)
            for (int col = 0; col < 5;) {
                if (fgGlyph[gi][row][col] != '1') { col++; continue; }
                int e = col;
                while (e < 5 && fgGlyph[gi][row][e] == '1') e++;
                float xa = x0 + (c * 6 + col) * px, xb = x0 + (c * 6 + e) * px, y = ytop - row * px;
                if (mirror) mlQuad(cx - xb, y - px, cx - xa, y, z, r, g, b);
                else mlQuad(cx + xa, y - px, cx + xb, y, z, r, g, b);
                col = e;
            }
    }
}

// A wooden sign board on two posts, with the words on the front (+z)
static void gdSign(float x, float z, const char *txt, float w, float px)
{
    vbox(x - w + 0.25f, 0.0f, z - 0.07f, x - w + 0.43f, 1.0f, z + 0.07f, 0.50f, 0.30f, 0.14f);
    vbox(x + w - 0.43f, 0.0f, z - 0.07f, x + w - 0.25f, 1.0f, z + 0.07f, 0.50f, 0.30f, 0.14f);
    vbox(x - w, 0.72f, z - 0.07f, x + w, 1.56f, z + 0.07f, 0.70f, 0.47f, 0.24f);
    float ytop = 1.14f + 3.5f * px;
    gdTextC(txt, x, ytop, z + 0.085f, px, 0, 1.0f, 0.97f, 0.86f);
}

// A wooden market stall: posts, a plank back, a counter with little crates on it, a striped awning and a blocky shop kid
static void gdStall(float x, float z, float r, float g, float b, const char *name)
{
    const float W[3] = {0.52f, 0.31f, 0.14f}, P[3] = {0.66f, 0.43f, 0.21f}, L[3] = {0.84f, 0.64f, 0.36f};
    for (int k = 0; k < 4; k++) {
        float px = x + ((k & 1) ? 1.75f : -1.75f), pz = z + ((k & 2) ? 0.85f : -0.85f);
        vbox(px - 0.12f, 0.0f, pz - 0.12f, px + 0.12f, 2.8f, pz + 0.12f, W[0], W[1], W[2]);
    }
    vbox(x - 1.7f, 0.0f, z - 0.95f, x + 1.7f, 2.3f, z - 0.82f, P[0], P[1], P[2]);                // the plank back
    for (int i = 1; i < 6; i++) vbox(x - 1.7f + i * 0.567f - 0.02f, 0.0f, z - 0.82f, x - 1.7f + i * 0.567f + 0.02f, 2.3f, z - 0.80f, W[0], W[1], W[2]);
    vbox(x - 1.8f, 0.0f, z + 0.45f, x + 1.8f, 0.95f, z + 0.85f, P[0], P[1], P[2]);              // the counter
    vbox(x - 1.9f, 0.95f, z + 0.40f, x + 1.9f, 1.10f, z + 1.02f, L[0], L[1], L[2]);
    for (int i = 0; i < 5; i++) {                                                                  // little crates / seed packets
        float cx = x - 1.45f + i * 0.72f, hh = 0.22f + 0.12f * (i & 1);
        int w = i % 3;
        vbox(cx - 0.20f, 1.10f, z + 0.52f, cx + 0.20f, 1.10f + hh, z + 0.92f, w == 0 ? r : 1.0f, w == 0 ? g : w == 1 ? 0.92f : 0.80f, w == 0 ? b : w == 1 ? 0.55f : 0.60f);
    }
    for (int i = 0; i < 8; i++) {                                                                  // the striped awning
        float x0 = x - 2.0f + i * 0.5f;
        int w = i & 1;
        float cr = w ? 1.0f : r, cg = w ? 1.0f : g, cb = w ? 1.0f : b;
        vbox(x0, 2.8f, z - 1.1f, x0 + 0.5f, 3.0f, z + 1.25f, cr, cg, cb);
        vbox(x0, 2.55f, z + 1.25f, x0 + 0.5f, 2.8f, z + 1.35f, cr, cg, cb);
    }
    const float Y[3] = {1.0f, 0.82f, 0.20f};                                                       // the shop kid (blocky, like a toy figure)
    float sr = 0.5f * r + 0.5f, sg = 0.5f * g + 0.5f, sb = 0.5f * b + 0.5f;
    vbox(x - 0.32f, 0.0f, z - 0.30f, x - 0.02f, 0.58f, z + 0.04f, 0.22f, 0.32f, 0.66f);
    vbox(x + 0.02f, 0.0f, z - 0.30f, x + 0.32f, 0.58f, z + 0.04f, 0.22f, 0.32f, 0.66f);
    vbox(x - 0.40f, 0.58f, z - 0.32f, x + 0.40f, 1.34f, z + 0.08f, sr, sg, sb);
    vbox(x - 0.64f, 0.64f, z - 0.26f, x - 0.40f, 1.30f, z + 0.02f, Y[0], Y[1], Y[2]);
    vbox(x + 0.40f, 0.64f, z - 0.26f, x + 0.64f, 1.30f, z + 0.02f, Y[0], Y[1], Y[2]);
    vbox(x - 0.28f, 1.34f, z - 0.28f, x + 0.28f, 1.90f, z + 0.08f, Y[0], Y[1], Y[2]);
    vbox(x - 0.16f, 1.60f, z + 0.08f, x - 0.08f, 1.74f, z + 0.10f, 0.10f, 0.10f, 0.12f);
    vbox(x + 0.08f, 1.60f, z + 0.08f, x + 0.16f, 1.74f, z + 0.10f, 0.10f, 0.10f, 0.12f);
    vbox(x - 0.13f, 1.44f, z + 0.08f, x + 0.13f, 1.50f, z + 0.10f, 0.55f, 0.18f, 0.12f);
    vbox(x - 0.31f, 1.90f, z - 0.31f, x + 0.31f, 2.04f, z + 0.11f, r, g, b);                       // a cap in the stall's colour
    vbox(x - 0.31f, 1.90f, z + 0.08f, x + 0.31f, 1.96f, z + 0.28f, r, g, b);
    vbox(x - 1.7f, 3.0f, z + 1.15f, x + 1.7f, 3.8f, z + 1.27f, 0.70f, 0.47f, 0.24f);              // the name board over the awning
    vbox(x - 1.76f, 2.96f, z + 1.12f, x + 1.76f, 3.04f, z + 1.30f, 0.50f, 0.30f, 0.14f);
    vbox(x - 1.76f, 3.76f, z + 1.12f, x + 1.76f, 3.84f, z + 1.30f, 0.50f, 0.30f, 0.14f);
    gdTextC(name, x, 3.40f + 3.5f * 0.05f, z + 1.285f, 0.05f, 0, 1.0f, 0.97f, 0.86f);
}

static void gdFountain(float fx, float fz)
{
    const float S[3] = {0.68f, 0.70f, 0.72f}, D[3] = {0.56f, 0.58f, 0.62f}, Wt[3] = {0.30f, 0.70f, 1.0f}, Wl[3] = {0.72f, 0.92f, 1.0f};
    vbox(fx - 1.35f, 0.0f, fz - 1.35f, fx + 1.35f, 0.30f, fz + 1.35f, D[0], D[1], D[2]);
    vbox(fx - 1.35f, 0.30f, fz - 1.35f, fx + 1.35f, 0.62f, fz - 1.08f, S[0], S[1], S[2]);       // the rim
    vbox(fx - 1.35f, 0.30f, fz + 1.08f, fx + 1.35f, 0.62f, fz + 1.35f, S[0], S[1], S[2]);
    vbox(fx - 1.35f, 0.30f, fz - 1.08f, fx - 1.08f, 0.62f, fz + 1.08f, S[0], S[1], S[2]);
    vbox(fx + 1.08f, 0.30f, fz - 1.08f, fx + 1.35f, 0.62f, fz + 1.08f, S[0], S[1], S[2]);
    vbox(fx - 1.08f, 0.30f, fz - 1.08f, fx + 1.08f, 0.50f, fz + 1.08f, Wt[0], Wt[1], Wt[2]);    // the water
    vbox(fx - 0.24f, 0.30f, fz - 0.24f, fx + 0.24f, 1.35f, fz + 0.24f, S[0], S[1], S[2]);       // pillar
    vbox(fx - 0.75f, 1.35f, fz - 0.75f, fx + 0.75f, 1.50f, fz + 0.75f, D[0], D[1], D[2]);       // upper bowl
    vbox(fx - 0.75f, 1.50f, fz - 0.75f, fx + 0.75f, 1.62f, fz - 0.62f, S[0], S[1], S[2]);
    vbox(fx - 0.75f, 1.50f, fz + 0.62f, fx + 0.75f, 1.62f, fz + 0.75f, S[0], S[1], S[2]);
    vbox(fx - 0.75f, 1.50f, fz - 0.62f, fx - 0.62f, 1.62f, fz + 0.62f, S[0], S[1], S[2]);
    vbox(fx + 0.62f, 1.50f, fz - 0.62f, fx + 0.75f, 1.62f, fz + 0.62f, S[0], S[1], S[2]);
    vbox(fx - 0.62f, 1.50f, fz - 0.62f, fx + 0.62f, 1.58f, fz + 0.62f, Wt[0], Wt[1], Wt[2]);
    vbox(fx - 0.12f, 1.58f, fz - 0.12f, fx + 0.12f, 2.15f, fz + 0.12f, Wl[0], Wl[1], Wl[2]);    // the jet
    vbox(fx - 0.22f, 2.15f, fz - 0.22f, fx + 0.22f, 2.30f, fz + 0.22f, Wl[0], Wl[1], Wl[2]);
    for (int k = 0; k < 4; k++) {                                                                 // water falling into the basin
        float sx = (k & 1) ? 0.55f : -0.55f, sz = (k & 2) ? 0.55f : -0.55f;
        vbox(fx + sx - 0.05f, 0.50f, fz + sz - 0.05f, fx + sx + 0.05f, 1.35f, fz + sz + 0.05f, Wl[0], Wl[1], Wl[2]);
    }
}

static void gdUmbrellaSet(float ux, float uz)   // a table, a blue and white umbrella and two wooden benches
{
    vbox(ux - 0.08f, 0.0f, uz - 0.08f, ux + 0.08f, 2.45f, uz + 0.08f, 1.0f, 1.0f, 1.0f);
    vbox(ux - 0.60f, 0.72f, uz - 0.60f, ux + 0.60f, 0.84f, uz + 0.60f, 0.84f, 0.64f, 0.36f);
    vbox(ux - 0.35f, 0.0f, uz - 0.35f, ux + 0.35f, 0.10f, uz + 0.35f, 0.52f, 0.31f, 0.14f);
    vbox(ux - 1.25f, 2.25f, uz - 1.25f, ux + 1.25f, 2.37f, uz + 1.25f, 0.20f, 0.52f, 0.96f);
    vbox(ux - 0.95f, 2.37f, uz - 0.95f, ux + 0.95f, 2.49f, uz + 0.95f, 1.0f, 1.0f, 1.0f);
    vbox(ux - 0.65f, 2.49f, uz - 0.65f, ux + 0.65f, 2.61f, uz + 0.65f, 0.20f, 0.52f, 0.96f);
    vbox(ux - 0.35f, 2.61f, uz - 0.35f, ux + 0.35f, 2.73f, uz + 0.35f, 1.0f, 1.0f, 1.0f);
    vbox(ux - 0.12f, 2.73f, uz - 0.12f, ux + 0.12f, 2.86f, uz + 0.12f, 0.20f, 0.52f, 0.96f);
    for (int s = -1; s <= 1; s += 2) {
        float bx = ux + s * 1.25f;
        vbox(bx - 0.22f, 0.40f, uz - 0.65f, bx + 0.22f, 0.50f, uz + 0.65f, 0.66f, 0.43f, 0.21f);
        for (int k = 0; k < 4; k++) vbox(bx + ((k & 1) ? 0.14f : -0.18f), 0.0f, uz + ((k & 2) ? 0.52f : -0.58f), bx + ((k & 1) ? 0.18f : -0.14f), 0.40f, uz + ((k & 2) ? 0.58f : -0.52f), 0.50f, 0.30f, 0.14f);
        vbox(bx + s * 0.18f - 0.04f, 0.50f, uz - 0.65f, bx + s * 0.18f + 0.04f, 1.00f, uz + 0.65f, 0.66f, 0.43f, 0.21f);
    }
}

static void gdWell(float wx, float wz)
{
    const float S[3] = {0.68f, 0.70f, 0.72f}, R[3] = {0.84f, 0.16f, 0.12f};
    vbox(wx - 0.90f, 0.0f, wz - 0.90f, wx + 0.90f, 0.75f, wz + 0.90f, S[0], S[1], S[2]);
    vbox(wx - 0.90f, 0.75f, wz - 0.90f, wx + 0.90f, 0.95f, wz - 0.68f, 0.58f, 0.60f, 0.64f);
    vbox(wx - 0.90f, 0.75f, wz + 0.68f, wx + 0.90f, 0.95f, wz + 0.90f, 0.58f, 0.60f, 0.64f);
    vbox(wx - 0.90f, 0.75f, wz - 0.68f, wx - 0.68f, 0.95f, wz + 0.68f, 0.58f, 0.60f, 0.64f);
    vbox(wx + 0.68f, 0.75f, wz - 0.68f, wx + 0.90f, 0.95f, wz + 0.68f, 0.58f, 0.60f, 0.64f);
    vbox(wx - 0.68f, 0.75f, wz - 0.68f, wx + 0.68f, 0.82f, wz + 0.68f, 0.28f, 0.62f, 0.95f);   // water down in the well
    vbox(wx - 0.82f, 0.95f, wz - 0.07f, wx - 0.68f, 2.40f, wz + 0.07f, 0.52f, 0.31f, 0.14f);
    vbox(wx + 0.68f, 0.95f, wz - 0.07f, wx + 0.82f, 2.40f, wz + 0.07f, 0.52f, 0.31f, 0.14f);
    vbox(wx - 0.72f, 1.80f, wz - 0.05f, wx + 0.72f, 1.90f, wz + 0.05f, 0.66f, 0.43f, 0.21f);   // the windlass
    vbox(wx - 1.20f, 2.40f, wz - 1.00f, wx + 1.20f, 2.55f, wz + 1.00f, R[0], R[1], R[2]);       // red stepped roof
    vbox(wx - 0.85f, 2.55f, wz - 0.72f, wx + 0.85f, 2.70f, wz + 0.72f, R[0] * 0.92f, R[1], R[2]);
    vbox(wx - 0.50f, 2.70f, wz - 0.44f, wx + 0.50f, 2.85f, wz + 0.44f, R[0], R[1], R[2]);
    vbox(wx - 0.20f, 2.85f, wz - 0.20f, wx + 0.20f, 3.00f, wz + 0.20f, 1.0f, 0.95f, 0.90f);
}

static void gdHay(float hx, float hz)           // three straw bales with straps
{
    const float H[3] = {0.92f, 0.76f, 0.26f}, T[3] = {0.72f, 0.55f, 0.16f};
    for (int k = 0; k < 3; k++) {
        float bx = hx + (k == 0 ? -0.58f : k == 1 ? 0.58f : 0.0f), by = k == 2 ? 0.52f : 0.0f;
        vbox(bx - 0.55f, by, hz - 0.42f, bx + 0.55f, by + 0.52f, hz + 0.42f, H[0], H[1], H[2]);
        for (int s = -1; s <= 1; s += 2) vbox(bx + s * 0.25f - 0.04f, by - 0.0f, hz - 0.44f, bx + s * 0.25f + 0.04f, by + 0.54f, hz + 0.44f, T[0], T[1], T[2]);
    }
}

// A tall tomato vine with red tomatoes, and a corn stalk with a golden cob (for the pretty beds beside the garden)
static void gdVine(float x, float z, int seed)
{
    gvClear();
    gvPalSet(0, 0.52f, 0.34f, 0.16f);   // stake
    gvPalSet(1, 0.18f, 0.56f, 0.14f);   // leaf
    gvPalSet(2, 0.34f, 0.76f, 0.20f);   // light leaf
    gvPalSet(3, 0.92f, 0.16f, 0.10f);   // tomato
    const int c = GVX / 2;
    gvFill(c, 0, c, c, 10, c, 1);
    for (int lv = 0; lv < 3; lv++) {
        int y = 2 + lv * 3;
        gvFill(c - 1, y, c - 1, c + 1, y + 1, c + 1, 2 + (lv & 1));
        int dx = (bhash(seed * 5 + lv) < 0.5f) ? -2 : 2;
        gvFill(c + dx - (dx > 0 ? 0 : 1), y - 1, c, c + dx + (dx > 0 ? 1 : 0), y, c + 1, 4);   // a red tomato (2 x 2)
    }
    gvFill(c - 1, 10, c - 1, c + 1, 11, c + 1, 3);
    gvMesh(x, 0.0f, z, 0.26f, seed);
}
static void gdCorn(float x, float z, int seed)
{
    gvClear();
    gvPalSet(0, 0.34f, 0.68f, 0.18f);   // stalk
    gvPalSet(1, 0.50f, 0.82f, 0.28f);   // leaf
    gvPalSet(2, 0.98f, 0.80f, 0.20f);   // cob
    gvPalSet(3, 0.90f, 0.70f, 0.22f);   // tassel
    const int c = GVX / 2;
    gvFill(c, 0, c, c, 10, c, 1);
    for (int i = 0; i < 3; i++) {
        int sd = (i & 1) ? 1 : -1, y = 3 + i * 2;
        gvSet(c + sd, y, c, 2); gvSet(c + 2 * sd, y + 1, c, 2);
    }
    gvFill(c + 1, 6, c, c + 1, 8, c, 3);
    gvFill(c, 11, c, c, 12, c, 4);
    gvMesh(x, 0.0f, z, 0.24f, seed);
}

// Blocky clouds floating round the garden
static void gdClouds(void)
{
    vSh = vShadeSoft;
    for (int k = 0; k < 11; k++) {
        float a = k * 0.58f + 0.3f, d = 30.0f + (k * 7 % 5) * 6.0f, y = 9.0f + (k * 3 % 5) * 1.7f;
        float cx = cosf(a) * d, cz = sinf(a) * d - 2.0f, sx = 2.5f + 1.2f * bhash(k * 3 + 1);
        vbox(cx - sx, y, cz - 1.4f, cx + sx, y + 1.0f, cz + 1.4f, 1.0f, 1.0f, 1.0f);
        vbox(cx - sx * 0.55f - 1.0f, y + 1.0f, cz - 1.0f, cx + sx * 0.3f, y + 2.0f, cz + 1.0f, 1.0f, 1.0f, 1.0f);
        vbox(cx + sx * 0.35f, y + 1.0f, cz - 0.7f, cx + sx * 0.85f, y + 1.7f, cz + 0.7f, 1.0f, 1.0f, 1.0f);
        vbox(cx - sx - 1.2f, y, cz - 0.8f, cx - sx, y + 0.7f, cz + 0.8f, 1.0f, 1.0f, 1.0f);
    }
    vSh = vShadeHard;
}

// The plants you grow, made of cubes. Drawn at the middle of a soil square; "fruit" = the ripe part only
static void gdCropMesh(int k, int fruit)
{
    const float *c = gdCrop[k].col;
    gvClear();
    gvPalSet(0, 0.18f, 0.56f, 0.14f);        // 1 leaf
    gvPalSet(1, 0.36f, 0.78f, 0.20f);        // 2 light leaf
    gvPalSet(2, 0.52f, 0.34f, 0.16f);        // 3 stake / stem
    gvPalSet(3, c[0], c[1], c[2]);           // 4 fruit
    gvPalSet(4, c[0] * 0.72f, c[1] * 0.72f, c[2] * 0.72f); // 5 fruit, darker
    const int m = GVX / 2;
    if (k == 0) {                             // carrot: feathery leaves, orange tops in the soil
        if (!fruit) {
            gvFill(m, 0, m, m, 3, m, 1);
            for (int d = 0; d < 4; d++) {
                int dx = d == 0 ? 1 : d == 1 ? -1 : 0, dz = d == 2 ? 1 : d == 3 ? -1 : 0;
                gvSet(m + dx, 2, m + dz, 1); gvSet(m + 2 * dx, 3, m + 2 * dz, 2); gvSet(m + 2 * dx, 4, m + 2 * dz, 2); gvSet(m + dx, 4, m + dz, 2);
            }
            gvSet(m, 4, m, 2);
        } else {
            for (int d = 0; d < 4; d++) {
                int dx = (d & 1) ? 2 : -2, dz = (d & 2) ? 2 : -2;
                gvFill(m + dx - (dx > 0 ? 0 : 1), 0, m + dz - (dz > 0 ? 0 : 1), m + dx - (dx > 0 ? 0 : 1) + 1, 1, m + dz - (dz > 0 ? 0 : 1) + 1, 4);
                gvFill(m + dx - (dx > 0 ? 0 : 1), 1, m + dz - (dz > 0 ? 0 : 1), m + dx - (dx > 0 ? 0 : 1) + 1, 1, m + dz - (dz > 0 ? 0 : 1) + 1, 5);
            }
        }
    } else if (k == 1 || k == 2) {            // strawberry / blueberry: a leafy bush with little fruit cubes
        int tall = k == 2 ? 1 : 0;
        if (!fruit) {
            gvFill(m - 3, 0, m - 2, m + 2, 0 + tall, m + 2, 1);
            gvFill(m - 2, 0, m - 3, m + 2, 0 + tall, m + 3, 1);
            gvFill(m - 2, 1 + tall, m - 2, m + 1, 2 + tall, m + 1, 2);
            gvFill(m - 1, 3 + tall, m - 1, m, 3 + tall, m, 1);
        } else {
            static const int P[7][3] = {{-3, 1, 0}, {2, 1, -1}, {-1, 1, 3}, {1, 1, -3}, {-2, 2, -2}, {1, 2, 2}, {2, 2, 0}};
            for (int i = 0; i < (k == 1 ? 5 : 7); i++) gvSet(m + P[i][0], P[i][1] + tall, m + P[i][2], i & 1 ? 4 : 5);
            gvSet(m - 1, 3 + tall, m, 4);
        }
    } else if (k == 3) {                      // tomato: a stake, leafy tiers and big red tomatoes
        if (!fruit) {
            gvFill(m, 0, m, m, 9, m, 3);
            for (int lv = 0; lv < 3; lv++) {
                int y = 2 + lv * 2;
                gvFill(m - 2, y, m - 1, m + 2, y, m + 1, 1 + (lv & 1));
                gvFill(m - 1, y, m - 2, m + 1, y, m + 2, 2 - (lv & 1));
            }
            gvFill(m - 1, 8, m - 1, m + 1, 9, m + 1, 2);
        } else {
            gvFill(m - 3, 2, m, m - 2, 3, m + 1, 4);
            gvFill(m + 2, 3, m - 1, m + 3, 4, m, 4);
            gvFill(m, 1, m + 2, m + 1, 2, m + 3, 5);
            gvFill(m - 1, 5, m - 3, m, 6, m - 2, 4);
            gvFill(m + 1, 6, m + 2, m + 2, 7, m + 3, 5);
        }
    } else {                                  // pumpkin: big flat leaves, a fat orange cube with a stem
        if (!fruit) {
            for (int i = 0; i < 4; i++) {
                int dx = (i & 1) ? 3 : -4, dz = (i & 2) ? 3 : -4;
                gvFill(m + dx, 0, m + dz, m + dx + 1, 0, m + dz + 1, 1 + (i & 1));
            }
            gvFill(m - 1, 1, m - 4, m, 1, m - 3, 1);
        } else {
            gvFill(m - 2, 0, m - 2, m + 2, 3, m + 2, 4);
            for (int y = 0; y <= 3; y++) {
                gvSet(m - 2, y, m - 2, 0); gvSet(m + 2, y, m - 2, 0); gvSet(m - 2, y, m + 2, 0); gvSet(m + 2, y, m + 2, 0);
                gvSet(m, y, m - 2, 5); gvSet(m, y, m + 2, 5); gvSet(m - 2, y, m, 5); gvSet(m + 2, y, m, 5);
            }
            gvFill(m, 4, m, m, 5, m, 3);
            gvSet(m + 1, 4, m, 1);
        }
    }
    gvMesh(0.0f, 0.0f, 0.0f, 0.17f, 40 + k * 3 + fruit);
}

static void gdSproutMesh(void)
{
    gvClear();
    gvPalSet(0, 0.28f, 0.66f, 0.16f);
    gvPalSet(1, 0.46f, 0.90f, 0.24f);
    const int m = GVX / 2;
    gvFill(m, 0, m, m, 1, m, 1);
    gvSet(m - 1, 2, m, 2); gvSet(m + 1, 2, m, 2); gvSet(m, 2, m - 1, 2); gvSet(m, 2, m + 1, 2); gvSet(m, 2, m, 2);
    gvMesh(0.0f, 0.0f, 0.0f, 0.17f, 99);
}

static void gdFence(void)   // brown wooden fence with two rails, all round, with a gap at the gate
{
    const float W[3] = {0.52f, 0.31f, 0.14f}, R[3] = {0.64f, 0.41f, 0.20f};
    const float X0 = -11.2f, X1 = 11.2f, ZB = -12.2f, ZF = 8.2f, GATE = 2.8f;
    for (int i = 0; i <= 14; i++) {         // back
        float x = X0 + i * 1.6f;
        vbox(x - 0.11f, 0.0f, ZB - 0.11f, x + 0.11f, 1.15f, ZB + 0.11f, W[0], W[1], W[2]);
    }
    for (int i = 1; i <= 12; i++) {         // the two sides
        float z = ZB + i * 1.7f;
        for (int s = -1; s <= 1; s += 2) {
            vbox(s * X1 - 0.11f, 0.0f, z - 0.11f, s * X1 + 0.11f, 1.15f, z + 0.11f, W[0], W[1], W[2]);
        }
    }
    for (int i = 0; i <= 6; i++)            // front, left and right of the gate
        for (int s = -1; s <= 1; s += 2) {
            float x = s * (X1 - i * 1.4f);
            vbox(x - 0.11f, 0.0f, ZF - 0.11f, x + 0.11f, 1.15f, ZF + 0.11f, W[0], W[1], W[2]);
        }
    for (int lv = 0; lv < 2; lv++) {        // the rails
        float y0 = lv ? 0.80f : 0.38f, y1 = y0 + 0.16f;
        vbox(X0, y0, ZB - 0.05f, X1, y1, ZB + 0.05f, R[0], R[1], R[2]);
        vbox(X0 - 0.05f, y0, ZB, X0 + 0.05f, y1, ZF, R[0], R[1], R[2]);
        vbox(X1 - 0.05f, y0, ZB, X1 + 0.05f, y1, ZF, R[0], R[1], R[2]);
        vbox(X0, y0, ZF - 0.05f, -GATE, y1, ZF + 0.05f, R[0], R[1], R[2]);
        vbox(GATE, y0, ZF - 0.05f, X1, y1, ZF + 0.05f, R[0], R[1], R[2]);
    }
}

static void gdPergola(float z)   // a tall wooden arch over the gate (high and thin, so the camera sees under it)
{
    const float W[3] = {0.52f, 0.31f, 0.14f}, R[3] = {0.66f, 0.43f, 0.21f};
    for (int s = -1; s <= 1; s += 2)
        for (int e = 0; e < 2; e++) {
            float x = s * 2.05f, pz = z + e * 1.2f;
            vbox(x - 0.09f, 0.0f, pz - 0.09f, x + 0.09f, 3.60f, pz + 0.09f, W[0], W[1], W[2]);
        }
    for (int s = -1; s <= 1; s += 2) vbox(s * 2.05f - 0.07f, 3.60f, z - 0.15f, s * 2.05f + 0.07f, 3.74f, z + 1.35f, W[0], W[1], W[2]);
    for (int i = 0; i < 3; i++) vbox(-2.30f, 3.74f, z - 0.05f + i * 0.60f, 2.30f, 3.84f, z + 0.05f + i * 0.60f, R[0], R[1], R[2]);
    for (int i = 0; i < 5; i++) {            // a few leafy tufts on top
        float vx = -1.9f + i * 0.95f, vz = z + 0.05f + 1.1f * bhash(i * 5 + 3);
        vbox(vx, 3.84f, vz, vx + 0.22f, 3.96f, vz + 0.20f, 0.22f + 0.12f * bhash(i), 0.62f + 0.15f * bhash(i + 9), 0.16f);
    }
}

static void buildGarden(void)
{
    tx = 0; ty = 0; tz = 0; ts = 1;
    vSh = vShadeHard;
    gdStart = count;
    // the baseplate: a bright toy green, a faint checker round the garden and a big flat plain reaching far out
    const float GR[3] = {0.46f, 0.79f, 0.27f};
    for (int i = -7; i < 7; i++)
        for (int j = -8; j < 6; j++) {
            float k = ((i + j) & 1) ? 0.95f : 1.0f;
            vflat(i * 2.0f, j * 2.0f, i * 2.0f + 2.0f, j * 2.0f + 2.0f, 0.0f, GR[0] * k, GR[1] * k, GR[2] * k);
        }
    vflat(-150.0f, -150.0f, -14.0f, 150.0f, 0.0f, GR[0], GR[1], GR[2]);
    vflat(14.0f, -150.0f, 150.0f, 150.0f, 0.0f, GR[0], GR[1], GR[2]);
    vflat(-14.0f, -150.0f, 14.0f, -16.0f, 0.0f, GR[0], GR[1], GR[2]);
    vflat(-14.0f, 12.0f, 14.0f, 150.0f, 0.0f, GR[0], GR[1], GR[2]);

    // the big bed (orange soil) with a darker, tilled square for every plot
    vbox(-5.75f, 0.0f, -5.70f, 5.75f, 0.04f, 1.55f, 0.82f, 0.43f, 0.16f);
    for (int i = 0; i < GD_PLOTS; i++) {
        float x = gdPlotX(i), z = gdPlotZ(i);
        vbox(x - 0.78f, 0.0f, z - 0.78f, x + 0.78f, 0.06f, z + 0.78f, 0.93f, 0.60f, 0.29f);
        vbox(x - 0.64f, 0.0f, z - 0.64f, x + 0.64f, 0.08f, z + 0.64f, 0.60f, 0.29f, 0.11f);
    }
    // two pretty side beds: tomato vines on the left, corn on the right
    vbox(-8.50f, 0.0f, -6.10f, -6.30f, 0.05f, 0.30f, 0.82f, 0.43f, 0.16f);
    vbox(6.30f, 0.0f, -6.10f, 8.50f, 0.05f, 0.30f, 0.82f, 0.43f, 0.16f);
    for (int i = 0; i < 4; i++) {
        float z = -5.4f + i * 1.7f;
        gdVine(-7.40f, z, i + 1);
        gdCorn(7.40f, z, i + 5);
    }
    // stone paths: from the gate to the bed, and a plaza in front of each stall
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 10; j++) {
            float k = 0.92f + 0.10f * bhash(i * 13 + j * 7 + 2);
            vflat(-1.0f + i * 0.5f + 0.02f, 1.9f + j * 0.5f + 0.02f, -1.0f + i * 0.5f + 0.48f, 1.9f + j * 0.5f + 0.48f, 0.01f, 0.78f * k, 0.76f * k, 0.70f * k);
        }
    for (int s = -1; s <= 1; s += 2)
        for (int i = 0; i < 6; i++)
            for (int j = 0; j < 4; j++) {
                float k = 0.92f + 0.10f * bhash(i * 11 + j * 5 + s * 3 + 40);
                float x0 = s * GD_STALL_X - 2.1f + i * 0.7f, z0 = GD_STALL_Z + 0.9f + j * 0.7f;
                vflat(x0 + 0.02f, z0 + 0.02f, x0 + 0.68f, z0 + 0.68f, 0.01f, 0.78f * k, 0.76f * k, 0.70f * k);
            }

    gdFence();
    gdPergola(7.1f);
    gdStall(-GD_STALL_X, GD_STALL_Z, 0.20f, 0.52f, 0.98f, "SEED SHOP");
    gdStall(GD_STALL_X, GD_STALL_Z, 1.00f, 0.55f, 0.10f, "SELL");
    gdSign(-8.6f, 7.3f, "AERO GARDEN", 1.70f, 0.047f);
    gdSign(8.6f, 7.3f, "HAVE FUN", 1.35f, 0.05f);
    vbox(-1.8f, 0.0f, GD_EXIT_Z, 1.8f, 0.04f, GD_EXIT_Z + 0.9f, 0.15f, 0.58f, 0.97f); // the way out (the blue mat)
    floorText("EXIT", 0.0f, 0.05f, GD_EXIT_Z + 0.45f, 0.09f, 1.0f, 1.0f, 1.0f);

    // the scenery: blocky trees, bamboo, fountain, umbrella, well and hay
    static const float PINK[3][3] = {{0.99f, 0.74f, 0.84f}, {0.95f, 0.58f, 0.74f}, {1.0f, 0.86f, 0.92f}};
    static const float PURP[3][3] = {{0.56f, 0.32f, 0.82f}, {0.44f, 0.22f, 0.70f}, {0.68f, 0.46f, 0.90f}};
    static const float GRN[3][3] = {{0.30f, 0.68f, 0.18f}, {0.22f, 0.56f, 0.14f}, {0.42f, 0.80f, 0.26f}};
    static const float LGRN[3][3] = {{0.50f, 0.82f, 0.28f}, {0.38f, 0.72f, 0.20f}, {0.62f, 0.90f, 0.38f}};
    voxTree(-9.4f, -7.6f, 5, 4, 2, 0.62f, PINK, 3);
    voxTree(-10.0f, -10.3f, 5, 3, 1, 0.65f, PURP, 8);
    voxTree(9.6f, -8.0f, 5, 4, 2, 0.66f, GRN, 21);
    voxTree(10.0f, 3.9f, 4, 3, 1, 0.60f, LGRN, 14);
    voxTree(0.0f, -10.6f, 4, 3, 1, 0.60f, LGRN, 30);
    voxTree(-7.0f, 19.0f, 5, 3, 1, 0.90f, GRN, 36);    // (a few outside the fence, so the garden has a background)
    voxTree(15.0f, -4.0f, 5, 3, 1, 0.90f, PINK, 41);
    voxTree(-15.0f, -1.0f, 5, 3, 1, 0.90f, GRN, 47);
    voxTree(8.0f, 20.0f, 5, 3, 1, 0.90f, PURP, 52);
    gdBamboo(-10.0f, -3.0f, 5);
    gdBamboo(10.4f, -3.2f, 9);
    gdFountain(-8.4f, 3.6f);
    gdUmbrellaSet(-5.0f, -8.4f);
    gdWell(5.6f, -8.8f);
    gdHay(8.2f, 2.3f);
    for (int i = 0; i < 20; i++) {              // flowers along the fence
        float t = bhash(i * 3 + 100), u = bhash(i * 7 + 101), x, z;
        switch (i & 3) {
        case 0: x = -10.5f + 21.0f * t; z = -11.6f + 0.4f * u; break;
        case 1: x = -10.9f + 0.4f * u; z = -11.0f + 18.4f * t; break;
        case 2: x = 10.5f + 0.4f * u; z = -11.0f + 18.4f * t; break;
        default: x = (t < 0.5f ? -1.0f : 1.0f) * (3.4f + 7.0f * u); z = 7.7f + 0.3f * t; break;
        }
        int w = (int)(bhash(i * 5 + 102) * 4.999f);
        static const float FC[5][3] = {{0.95f, 0.18f, 0.20f}, {1.0f, 0.88f, 0.15f}, {1.0f, 1.0f, 1.0f}, {1.0f, 0.55f, 0.75f}, {1.0f, 0.55f, 0.12f}};
        vbox(x - 0.03f, 0.0f, z - 0.03f, x + 0.03f, 0.34f, z + 0.03f, 0.28f, 0.66f, 0.18f);
        vbox(x - 0.11f, 0.34f, z - 0.11f, x + 0.11f, 0.50f, z + 0.11f, FC[w][0], FC[w][1], FC[w][2]);
    }
    gdClouds();
    gdCount = count - gdStart;

    gdMarkStart = count;                    // the bright frame round the soil square you stand on
    vbox(-0.82f, 0.07f, -0.82f, 0.82f, 0.13f, -0.70f, 1.0f, 1.0f, 0.82f);
    vbox(-0.82f, 0.07f, 0.70f, 0.82f, 0.13f, 0.82f, 1.0f, 1.0f, 0.82f);
    vbox(-0.82f, 0.07f, -0.70f, -0.70f, 0.13f, 0.70f, 1.0f, 1.0f, 0.82f);
    vbox(0.70f, 0.07f, -0.70f, 0.82f, 0.13f, 0.70f, 1.0f, 1.0f, 0.82f);
    gdMarkCount = count - gdMarkStart;

    gdSproutStart = count;
    gdSproutMesh();
    gdSproutCount = count - gdSproutStart;

    for (int k = 0; k < GD_KINDS; k++) {
        gdLeafStart[k] = count;
        gdCropMesh(k, 0);
        gdLeafCount[k] = count - gdLeafStart[k];
        gdFruitStart[k] = count;
        gdCropMesh(k, 1);
        gdFruitCount[k] = count - gdFruitStart[k];
    }
}

// GARDEN_V2_END

// A fluffy bush for the foot of the dome: a big round clump with smaller clumps round it (and a tiny pale flower on top)
static void domeBush(float x, float z, float r, int seed)
{
    float g = 0.90f + 0.20f * bhash(seed * 5 + 1), ang = 6.2832f * bhash(seed * 3 + 2);
    ball(x, DOME_FY + r * 0.55f, z, r, 4, 7, 0.22f * g, 0.68f * g, 0.15f * g);
    for (int m = 0; m < 6; m++) {
        float a = ang + m * 1.0472f + (bhash(seed * 7 + m) - 0.5f) * 0.5f;
        float rr = r * (0.55f + 0.20f * bhash(seed * 13 + m)), d = r * 0.82f;
        float sh = 0.90f + 0.35f * bhash(seed * 17 + m);
        ball(x + cosf(a) * d, DOME_FY + rr * 0.60f + r * 0.12f * bhash(seed * 19 + m), z + sinf(a) * d, rr, 4, 7, 0.28f * sh, 0.74f * sh, 0.18f * sh);
    }
    ball(x + cosf(ang) * r * 0.25f, DOME_FY + r * 1.50f, z + sinf(ang) * r * 0.25f, r * 0.16f, 3, 5, 1.0f, 0.82f, 0.92f);
}
// Bushes all round the foot of the dome, except in front of the entrance
static void domeBushes(void)
{
    for (int k = 0; k < 14; k++) {
        float t = (float)M_PI * 2.0f * k / 14 + 0.12f;
        float dt = fabsf(fmodf(t - (float)M_PI * 0.5f + 3.0f * (float)M_PI, 2.0f * (float)M_PI) - (float)M_PI); // how far from straight ahead of the entrance (+z)
        if (dt < 0.42f) continue;                                                                             // leave the entrance open
        float r = 1.00f + 0.40f * bhash(k * 31 + 9);
        domeBush(cosf(t) * (DOME_R + 0.85f), sinf(t) * (DOME_R + 0.85f), r, k + 11);
    }
}

static void buildDome(void)
{
    tx = DOME_X; ty = domeY; tz = DOME_Z; ts = 1;
    const float RP = DOME_R + DOME_PLINTH;
    domeStart = count;
    // the white plaza all round it, and the pale green floor inside
    domeDisc(0, DOME_FY, 0, RP, 48, 0.96f, 0.98f, 1.0f);
    tube(0.0f, 0.0f, DOME_FY, 0.0f, RP, RP, 48, 0.96f, 0.98f, 1.0f);
    domeDisc(0, DOME_FY + 0.03f, 0, DOME_R - 0.25f, 48, 0.70f, 0.94f, 0.78f);
    domeRing(0, DOME_FY + 0.045f, 0, DOME_R * 0.60f, DOME_R * 0.60f + 0.16f, 48, 0.55f, 0.85f, 0.98f); // a thin blue ring on the floor
    box(-2.0f, DOME_FY, DOME_R + 0.15f, 2.0f, DOME_FY + 0.05f, DOME_R + 1.2f, 0.15f, 0.58f, 0.97f); // blue welcome mat at the entrance
    // the yellow pad that takes you to the Backrooms (its name floats above it, see buildDomeSign)
    domeDisc(DOME_PAD_X, DOME_FY + 0.06f, DOME_PAD_Z, DOME_PAD_R + 0.22f, 40, 1.0f, 1.0f, 1.0f);
    domeDisc(DOME_PAD_X, DOME_FY + 0.09f, DOME_PAD_Z, DOME_PAD_R, 40, 1.0f, 0.80f, 0.10f);
    domeRing(DOME_PAD_X, DOME_FY + 0.12f, DOME_PAD_Z, DOME_PAD_R * 0.45f, DOME_PAD_R * 0.55f, 32, 1.0f, 0.94f, 0.55f);
    // the blue pad next to it that opens the Games menu (its name floats above it, see buildGamesSign)
    domeDisc(GAMES_PAD_X, DOME_FY + 0.06f, DOME_PAD_Z, DOME_PAD_R + 0.22f, 40, 1.0f, 1.0f, 1.0f);
    domeDisc(GAMES_PAD_X, DOME_FY + 0.09f, DOME_PAD_Z, DOME_PAD_R, 40, 0.10f, 0.52f, 1.0f);
    domeRing(GAMES_PAD_X, DOME_FY + 0.12f, DOME_PAD_Z, DOME_PAD_R * 0.45f, DOME_PAD_R * 0.55f, 32, 0.62f, 0.92f, 1.0f);
    // the blue frame: rings, ribs, a thick ring at the foot, and a stronger frame round the entrance
    for (int i = 1; i <= DOME_ROWS; i++) {
        float a = (float)M_PI * 0.5f * i / DOME_ROWS;
        for (int j = 0; j < DOME_COLS; j++) {
            if (i >= 10 && j >= 10 && j <= 13) continue;                      // the entrance is open
            float t0 = 2.0f * (float)M_PI * j / DOME_COLS, t1 = 2.0f * (float)M_PI * (j + 1) / DOME_COLS;
            float wu = i == DOME_ROWS ? 0.17f : (i == 9 && j >= 10 && j <= 13) ? 0.15f : 0.08f;
            domeRib(a, t0, a, t1, wu / DOME_R, 0.0f);
        }
    }
    for (int j = 0; j < DOME_COLS; j += 2) {
        float t = 2.0f * (float)M_PI * j / DOME_COLS;
        for (int i = 0; i < DOME_ROWS; i++) {
            if (j == 12 && i >= 9) continue;                                  // (not across the entrance)
            float a0 = (float)M_PI * 0.5f * i / DOME_ROWS, a1 = (float)M_PI * 0.5f * (i + 1) / DOME_ROWS;
            float sn = sinf((a0 + a1) * 0.5f);
            float wu = ((j == 10 || j == 14) && i >= 9) ? 0.16f : 0.08f;
            domeRib(a0, t, a1, t, 0.0f, wu / (DOME_R * (sn < 0.12f ? 0.12f : sn)));
        }
    }
    domeBushes();
    domeCount = count - domeStart;
    // the glass itself (see-through, drawn later)
    domeGlassStart = count;
    for (int i = 0; i < DOME_ROWS; i++)
        for (int j = 0; j < DOME_COLS; j++) {
            if (domeGate(i, j)) continue;
            float a0 = (float)M_PI * 0.5f * i / DOME_ROWS, a1 = (float)M_PI * 0.5f * (i + 1) / DOME_ROWS;
            float t0 = 2.0f * (float)M_PI * j / DOME_COLS, t1 = 2.0f * (float)M_PI * (j + 1) / DOME_COLS;
            domeV(a0, t0); domeV(a1, t0); domeV(a1, t1);
            domeV(a0, t0); domeV(a1, t1); domeV(a0, t1);
        }
    domeGlassCount = count - domeGlassStart;
}


// ---- The Backrooms: mono-yellow wallpaper, damp stained carpet, a drop ceiling and failing tube lights ----
// There are no real lamps: each corner remembers how much steady and flickering light reaches it, and
// bkUpdate() mixes them every other frame, fading everything into darkness further from you.
typedef struct { unsigned char r, g, b, steady, flick, group; } BkInfo; // group 0..2 flicker, 3 = glows by itself
static BkInfo bkInfo[9 * BKS];
static int bkEnd; // the block being built may not go past this
static unsigned char bkLamp[BK_N][BK_N]; // 0 dead, 1 on, 2..4 flickering (group 0..2)
static unsigned int bkHash(int a, int b) { unsigned int h = (unsigned int)a * 374761393u + (unsigned int)b * 668265263u; h = (h ^ (h >> 13)) * 1274126177u; return h ^ (h >> 16); }

static void bkVert(float x, float y, float z, float r, float g, float b, int glow)
{
    int i = count - backStart;
    if (i < 0 || i >= bkEnd || count >= MAXVERTS) return;
    float steady = 0.11f, fl[3] = {0, 0, 0};
    if (!glow) {
        int c0 = (int)((x + BK_HALF) / BK_CELL), r0 = (int)((z + BK_HALF) / BK_CELL);
        for (int rr = r0 - 1; rr <= r0 + 1; rr++)
            for (int cc = c0 - 1; cc <= c0 + 1; cc++) {
                if (rr < 0 || rr >= BK_N || cc < 0 || cc >= BK_N || !bkLamp[rr][cc]) continue;
                float dx = x + BK_HALF - (cc + 0.5f) * BK_CELL, dz = z + BK_HALF - (rr + 0.5f) * BK_CELL, dy = (BK_H - y) * 0.6f;
                float w = 1.0f - (dx * dx + dz * dz + dy * dy) / 49.0f;
                if (w <= 0) continue;
                w *= w * 0.66f;
                if (bkLamp[rr][cc] == 1) steady += w; else fl[bkLamp[rr][cc] - 2] += w;
            }
    }
    int g0 = fl[1] > fl[0] ? 1 : 0;
    if (fl[2] > fl[g0]) g0 = 2;
    float flick = fl[g0];
    for (int k = 0; k < 3; k++) if (k != g0) steady += fl[k] * 0.5f;
    BkInfo *n = &bkInfo[i];
    n->r = (unsigned char)(clamp01(r) * 255); n->g = (unsigned char)(clamp01(g) * 255); n->b = (unsigned char)(clamp01(b) * 255);
    n->steady = (unsigned char)(fminf(steady, 1.5f) * 160); n->flick = (unsigned char)(fminf(flick, 1.5f) * 160);
    n->group = (unsigned char)(glow ? 3 : g0);
    add(x, y, z, r * steady, g * steady, b * steady);
}
// a flat four-cornered piece; s0 / s1 darken the first edge (corners 0, 1) and the far edge (corners 2, 3)
static void bkQuad(const float p[4][3], float r, float g, float b, float s0, float s1, int glow)
{
    static const int q[6] = {0, 1, 2, 0, 2, 3};
    for (int k = 0; k < 6; k++) {
        int v = q[k];
        float s = v < 2 ? s0 : s1;
        bkVert(p[v][0], p[v][1], p[v][2], r * s, g * s, b * s, glow);
    }
}
static void bkFlat(float x0, float z0, float x1, float z1, float y, float r, float g, float b, int glow) // lying flat
{
    const float p[4][3] = {{x0, y, z0}, {x1, y, z0}, {x1, y, z1}, {x0, y, z1}};
    bkQuad(p, r, g, b, 1, 1, glow);
}
static void bkUp(float xa, float za, float xb, float zb, float y0, float y1, float r, float g, float b, float s0, float s1, int glow) // standing up
{
    const float p[4][3] = {{xa, y0, za}, {xb, y0, zb}, {xb, y1, zb}, {xa, y1, za}};
    bkQuad(p, r, g, b, s0, s1, glow);
}
// One side of a wall: striped wallpaper, grime near the floor, a skirting board
static void bkFace(float xa, float za, float xb, float zb, int cols, int seed)
{
    float len = fabsf(xb - xa) + fabsf(zb - za);
    if (len < 0.01f) return;
    if (bkLevel == 1) { // Level 1: bare grey concrete slabs, a dark grimy foot, a damp tide mark
        if (cols > 2) cols = 2;
        bkUp(xa, za, xb, zb, 0.0f, 0.16f, 0.17f, 0.17f, 0.16f, 1, 1, 0);
        for (int i = 0; i < cols; i++) {
            unsigned int h = bkHash(seed, i);
            float v = 0.88f + (h % 9) * 0.015f;
            float damp = (h >> 8) % 5 == 0 ? 0.68f : 1.0f; // some slabs are stained dark
            float t0 = (float)i / cols, t1 = (i + 0.96f) / cols, t2 = (float)(i + 1) / cols;
            float x0 = mix(xa, xb, t0), x1 = mix(xa, xb, t1), x2 = mix(xa, xb, t2), z0 = mix(za, zb, t0), z1 = mix(za, zb, t1), z2 = mix(za, zb, t2);
            bkUp(x0, z0, x1, z1, 0.16f, 0.90f, 0.50f * v, 0.51f * v, 0.50f * v, 0.66f * damp, 0.95f, 0);
            bkUp(x0, z0, x1, z1, 0.90f, 1.10f, 0.42f * v, 0.42f * v, 0.41f * v, 1, 1, 0);
            bkUp(x0, z0, x1, z1, 1.10f, BK_H, 0.50f * v, 0.51f * v, 0.50f * v, 1.0f, 0.74f, 0);
            bkUp(x1, z1, x2, z2, 0.16f, BK_H, 0.24f, 0.24f, 0.23f, 0.7f, 0.8f, 0); // the seam between two slabs
        }
        return;
    }
    bkUp(xa, za, xb, zb, 0.0f, 0.16f, 0.36f, 0.30f, 0.12f, 1, 1, 0);
    for (int i = 0; i < cols; i++) {
        unsigned int h = bkHash(seed, i);
        float v = 0.92f + (h % 9) * 0.01f;
        float damp = (h >> 8) % 6 == 0 ? 0.62f : 1.0f; // some strips have gone brown from the wet
        for (int st = 0; st < 2; st++) {   // a wide stripe and a thin darker one
            float t0 = (i + (st ? 0.80f : 0.0f)) / cols, t1 = (i + (st ? 1.0f : 0.80f)) / cols;
            float x0 = mix(xa, xb, t0), x1 = mix(xa, xb, t1), z0 = mix(za, zb, t0), z1 = mix(za, zb, t1);
            float k = st ? v * 0.84f : v;
            bkUp(x0, z0, x1, z1, 0.16f, 1.25f, 0.80f * k, 0.71f * k, 0.31f * k, 0.70f * damp, 1.0f, 0);
            bkUp(x0, z0, x1, z1, 1.25f, BK_H, 0.80f * k, 0.71f * k, 0.31f * k, 1.0f, 0.78f, 0);
        }
    }
}
static int bkCovered(int self, float x, float z) // is this wall end buried in another wall?
{
    for (int j = 0; j < bkWallN; j++)
        if (j != self && x > bkWall[j][0] - 0.01f && x < bkWall[j][2] + 0.01f && z > bkWall[j][1] - 0.01f && z < bkWall[j][3] + 0.01f) return 1;
    return 0;
}
// Upright block letters (E, X, I, T) facing +z
static void bkSign(const char *txt, float cx, float ytop, float z, float px)
{
    int n = (int)strlen(txt);
    float x0 = cx - (n * 6 - 1) * px * 0.5f;
    for (int c = 0; c < n; c++) {
        const char *ix = strchr(fgLetters, txt[c]);
        if (!ix) continue;
        for (int row = 0; row < 7; row++)
            for (int col = 0; col < 5; col++)
                if (fgGlyph[ix - fgLetters][row][col] == '1') {
                    float xa = x0 + (c * 6 + col) * px, y = ytop - row * px;
                    bkUp(xa, z, xa + px, z, y - px, y, 0.20f, 1.0f, 0.35f, 1, 1, 1);
                }
    }
}
// A digit (0..9) in a 3 x 5 pixel font, standing on the face A -> B of a pillar (A -> B runs left to right as seen from outside)
static void bkDigit(int num, float xa, float za, float xb, float zb)
{
    static const unsigned char g[10][5] = {{7,5,5,5,7},{2,6,2,2,7},{7,1,7,4,7},{7,1,7,1,7},{5,5,7,1,1},{7,4,7,1,7},{7,4,7,5,7},{7,1,2,2,2},{7,5,7,5,7},{7,5,7,1,7}};
    if (num < 0 || num > 9) return;
    const float px = 0.16f, len = 1.1f, u0 = (len - 3 * px) * 0.5f;
    for (int row = 0; row < 5; row++) {
        int col = 0;
        while (col < 3) {
            if (!(g[num][row] & (4 >> col))) { col++; continue; }
            int c1 = col;
            while (c1 < 3 && (g[num][row] & (4 >> c1))) c1++;
            float ta = (u0 + col * px) / len, tb = (u0 + c1 * px) / len, y1 = 2.35f - row * px;
            bkUp(mix(xa, xb, ta), mix(za, zb, ta), mix(xa, xb, tb), mix(za, zb, tb), y1 - px, y1, 0.68f, 0.66f, 0.61f, 1, 1, 0);
            col = c1;
        }
    }
}
static void bkPillarMarks(float x0, float z0, float x1, float z1, int num) // on all four sides of a pillar
{
    const float e = 0.012f;
    const float fa[4][4] = {{x0, z1 + e, x1, z1 + e}, {x1, z0 - e, x0, z0 - e}, {x1 + e, z1, x1 + e, z0}, {x0 - e, z0, x0 - e, z1}};
    for (int f = 0; f < 4; f++) {
        bkUp(fa[f][0], fa[f][1], fa[f][2], fa[f][3], 0.0f, 0.17f, 0.78f, 0.62f, 0.10f, 1, 1, 0); // the yellow bollard stripe at the foot
        bkDigit(num, fa[f][0], fa[f][1], fa[f][2], fa[f][3]);
    }
}
// Build one block of the maze into one of the 9 slots
static void bkBuildChunk(int ch, int slot)
{
    int keep = count;
    const float CW = BK_HALF * 2 / BKC;
    tx = 0; ty = 0; tz = 0; ts = 1;
    count = backStart + slot * BKS;
    bkEnd = (slot + 1) * BKS;
    {
        for (int r = (ch / BKC) * 2; r < (ch / BKC) * 2 + 2; r++)
            for (int c = (ch % BKC) * 2; c < (ch % BKC) * 2 + 2; c++) {
                float x0 = -BK_HALF + c * BK_CELL, z0 = -BK_HALF + r * BK_CELL, h2 = BK_CELL * 0.5f;
                for (int j = 0; j < 2; j++)
                    for (int i = 0; i < 2; i++) {
                        float v = 0.90f + (bkHash(r * 2 + j, c * 2 + i) % 11) * 0.012f;
                        bkFlat(x0 + i * h2, z0 + j * h2, x0 + (i + 1) * h2, z0 + (j + 1) * h2, 0, (bkLevel ? 0.47f : 0.56f) * v, (bkLevel ? 0.44f : 0.47f) * v, (bkLevel ? 0.40f : 0.22f) * v, 0);     // carpet
                        bkFlat(x0 + i * h2, z0 + j * h2, x0 + (i + 1) * h2, z0 + (j + 1) * h2, BK_H, (bkLevel ? 0.30f : 0.74f) * v, (bkLevel ? 0.29f : 0.69f) * v, (bkLevel ? 0.28f : 0.46f) * v, 0); // ceiling tiles
                    }
                for (int k = 0; k < (bkLevel ? 0 : 2); k++) { // the metal grid of the drop ceiling (Level 1 has concrete beams instead, see below)
                    float o = k * h2;
                    bkFlat(x0, z0 + o, x0 + BK_CELL, z0 + o + 0.05f, BK_H - 0.01f, bkLevel ? 0.19f : 0.36f, bkLevel ? 0.19f : 0.33f, bkLevel ? 0.19f : 0.20f, 0);
                    bkFlat(x0 + o, z0, x0 + o + 0.05f, z0 + BK_CELL, BK_H - 0.012f, bkLevel ? 0.19f : 0.36f, bkLevel ? 0.19f : 0.33f, bkLevel ? 0.19f : 0.20f, 0);
                }
                if (bkLevel == 1) { // a concrete beam across the cell, and two red sprinkler pipes under the ceiling
                    bkFlat(x0, z0, x0 + BK_CELL, z0 + 0.45f, BK_H - 0.4f, 0.20f, 0.19f, 0.18f, 0);
                    bkUp(x0, z0 + 0.45f, x0 + BK_CELL, z0 + 0.45f, BK_H - 0.4f, BK_H, 0.30f, 0.29f, 0.28f, 1, 1, 0);
                    bkUp(x0 + BK_CELL, z0, x0, z0, BK_H - 0.4f, BK_H, 0.26f, 0.25f, 0.24f, 1, 1, 0);
                    bkFlat(x0, z0 + 1.30f, x0 + BK_CELL, z0 + 1.42f, BK_H - 0.45f, 0.55f, 0.10f, 0.08f, 0);
                    bkFlat(x0 + 3.60f, z0, x0 + 3.72f, z0 + BK_CELL, BK_H - 0.50f, 0.50f, 0.09f, 0.07f, 0);
                }
                unsigned int h = bkHash(r + 101, c + 55);
                for (int s = 0; s < (int)(bkLevel ? 1 + h % 3 : h % 3); s++) { // damp stains in the carpet (Level 1: puddles and dark patches on the concrete)
                    unsigned int q = bkHash((int)h, s);
                    float sx = x0 + 0.9f + (q % 320) * 0.01f, sz = z0 + 0.9f + ((q >> 10) % 320) * 0.01f, rad = (bkLevel ? 2.0f : 1.0f) * (0.35f + ((q >> 20) % 50) * 0.01f);
                    for (int a = 0; a < 7; a++) {
                        float a0 = a * 0.8976f, a1 = (a + 1) * 0.8976f;
                        float r0 = rad * (0.6f + (bkHash((int)q, a) % 80) * 0.01f), r1 = rad * (0.6f + (bkHash((int)q, (a + 1) % 7) % 80) * 0.01f);
                        bkVert(sx, 0.012f + s * 0.003f, sz, bkLevel ? 0.09f : 0.24f, bkLevel ? 0.10f : 0.18f, bkLevel ? 0.12f : 0.07f, 0);
                        bkVert(sx + cosf(a0) * r0, 0.012f + s * 0.003f, sz + sinf(a0) * r0, bkLevel ? 0.16f : 0.46f, bkLevel ? 0.18f : 0.38f, bkLevel ? 0.20f : 0.17f, 0);
                        bkVert(sx + cosf(a1) * r1, 0.012f + s * 0.003f, sz + sinf(a1) * r1, bkLevel ? 0.16f : 0.46f, bkLevel ? 0.18f : 0.38f, bkLevel ? 0.20f : 0.17f, 0);
                    }
                }
                float cx = x0 + h2, cz = z0 + h2; // the tube light
                if (bkLamp[r][c] == 0) bkFlat(cx - 0.9f, cz - 0.35f, cx + 0.9f, cz + 0.35f, BK_H - 0.025f, 0.30f, 0.29f, 0.22f, 0);
                else {
                    int i0 = count - backStart;
                    bkFlat(cx - 0.9f, cz - 0.35f, cx + 0.9f, cz + 0.35f, BK_H - 0.025f, 1.0f, 0.99f, 0.82f, 1);
                    if (bkLamp[r][c] >= 2) // a flickering tube goes dark with its group
                        for (int i = i0; i < count - backStart; i++) { bkInfo[i].steady = 0; bkInfo[i].flick = bkLamp[r][c] - 2; }
                }
            }
        for (int i = 0; i < bkWallN; i++) {
            float x0 = bkWall[i][0], z0 = bkWall[i][1], x1 = bkWall[i][2], z1 = bkWall[i][3];
            float mx = (x0 + x1) * 0.5f, mz = (z0 + z1) * 0.5f;
            int own = (int)clampR((mx + BK_HALF) / CW, 0, BKC - 0.5f) + BKC * (int)clampR((mz + BK_HALF) / CW, 0, BKC - 0.5f);
            if (own != ch) continue;
            int xl = x1 - x0 > 2.0f ? 4 : 1, zl = z1 - z0 > 2.0f ? 4 : 1;
            for (int j = 0; j < bkWallN; j++) { // where the next wall carries straight on, stop where it starts (no flickering overlap)
                if (j == i) continue;
                if (xl > 1 && bkWall[j][2] - bkWall[j][0] > 2.0f && fabsf(bkWall[j][1] - z0) < 0.01f && fabsf(bkWall[j][0] - (x1 - 2 * BK_WT)) < 0.01f) x1 = bkWall[j][0];
                if (zl > 1 && bkWall[j][3] - bkWall[j][1] > 2.0f && fabsf(bkWall[j][0] - x0) < 0.01f && fabsf(bkWall[j][1] - (z1 - 2 * BK_WT)) < 0.01f) z1 = bkWall[j][1];
            }
            if (z1 < BK_HALF && !(xl == 1 && zl > 1 && bkCovered(i, mx, z1))) bkFace(x0, z1, x1, z1, xl, i * 4); // (the outsides of the outer walls are never seen)
            if (z0 > -BK_HALF && !(xl == 1 && zl > 1 && bkCovered(i, mx, z0))) bkFace(x1, z0, x0, z0, xl, i * 4 + 1);
            if (x1 < BK_HALF && !(zl == 1 && xl > 1 && bkCovered(i, x1, mz))) bkFace(x1, z1, x1, z0, zl, i * 4 + 2);
            if (x0 > -BK_HALF && !(zl == 1 && xl > 1 && bkCovered(i, x0, mz))) bkFace(x0, z0, x0, z1, zl, i * 4 + 3);
            if (bkLevel == 1 && xl == 1 && zl == 1) bkPillarMarks(x0, z0, x1, z1, ((int)((mx + BK_HALF) / BK_CELL + 0.5f) + 1) / 2); // a pillar: its number (1..7 across the hall)
        }
        if (ch == BK_EXCH) { // the way out: a black doorway in the outside wall with a small green sign
            float z = -BK_HALF + BK_WT + 0.02f;
            bkUp(BK_EX - 1.0f, z, BK_EX + 1.0f, z, 0, 2.85f, bkLevel ? 0.26f : 0.42f, bkLevel ? 0.32f : 0.36f, bkLevel ? 0.27f : 0.16f, 1, 1, 0);
            bkUp(BK_EX - 0.82f, z + 0.01f, BK_EX + 0.82f, z + 0.01f, 0, 2.68f, 0.01f, 0.01f, 0.01f, 1, 1, 1);
            bkSign("EXIT", BK_EX, 3.55f, z + 0.02f, 0.085f);
        }
    }
    bkSlotCh[slot] = ch;
    bkSlotCount[slot] = count - (backStart + slot * BKS);
    count = keep;
}
static int lockStart, lockCount, bottleStart, bottleCount, barsStart, barsCount;
static void bkBox(float x0, float y0, float z0, float x1, float y1, float z1, float r, float g, float b)
{
    const float p[8][3] = {{x0, y0, z0}, {x1, y0, z0}, {x1, y1, z0}, {x0, y1, z0}, {x0, y0, z1}, {x1, y0, z1}, {x1, y1, z1}, {x0, y1, z1}};
    static const int f[6][4] = {{4, 5, 6, 7}, {1, 0, 3, 2}, {0, 4, 7, 3}, {5, 1, 2, 6}, {7, 6, 2, 3}, {0, 1, 5, 4}};
    static const float lit[6] = {1.0f, 0.6f, 0.72f, 0.72f, 1.1f, 0.5f};
    static const int q[6] = {0, 1, 2, 0, 2, 3};
    for (int i = 0; i < 6; i++)
        for (int k = 0; k < 6; k++) {
            const float *v = p[f[i][q[k]]];
            add(v[0], v[1], v[2], r * lit[i], g * lit[i], b * lit[i]);
        }
}
static void buildBkProps(void)
{
    lockStart = count; // a tall grey-green metal locker, its door facing +z
    bkBox(-0.50f, 0.0f, -0.35f, 0.50f, 2.70f, 0.35f, 0.30f, 0.37f, 0.33f);
    for (int i = 0; i < 4; i++) bkBox(-0.30f, 2.05f + i * 0.12f, 0.351f, 0.30f, 2.10f + i * 0.12f, 0.36f, 0.04f, 0.05f, 0.04f); // air slits
    bkBox(0.28f, 1.20f, 0.35f, 0.36f, 1.55f, 0.41f, 0.70f, 0.70f, 0.64f); // handle
    lockCount = count - lockStart;
    bottleStart = count; // Almond Water
    bkBox(-0.17f, 0.00f, -0.17f, 0.17f, 0.48f, 0.17f, 0.93f, 0.90f, 0.78f);
    bkBox(-0.18f, 0.10f, -0.18f, 0.18f, 0.32f, 0.18f, 0.62f, 0.40f, 0.18f); // label
    bkBox(-0.08f, 0.48f, -0.08f, 0.08f, 0.66f, 0.08f, 0.93f, 0.90f, 0.78f);
    bkBox(-0.10f, 0.66f, -0.10f, 0.10f, 0.75f, 0.10f, 0.20f, 0.60f, 0.95f); // cap
    bottleCount = count - bottleStart;
    barsStart = count; // red bars across the EXIT door while it is locked
    for (int i = 0; i < 3; i++) bkBox(-0.95f, 0.55f + i * 0.75f, -0.03f, 0.95f, 0.69f + i * 0.75f, 0.03f, 0.75f, 0.08f, 0.05f);
    barsCount = count - barsStart;
}
// Make the maze, the lockers and the lamps of one level (0 or 1). The 3D blocks are rebuilt as you walk (bkStream).
static void bkLevelInit(int lv)
{
    bkLevel = lv;
    bkGenerate();
    lockPlace();
    for (int r = 0; r < BK_N; r++)
        for (int c = 0; c < BK_N; c++) {
            unsigned int h = (lv ? bkHash(r + 53, c + 19) : bkHash(r + 31, c + 7)) % 100;
            if (lv) bkLamp[r][c] = h < 40 ? 1 : h < 58 ? (unsigned char)(2 + h % 3) : 0; // Level 1 is darker: fewer lamps
            else bkLamp[r][c] = h < 48 ? 1 : h < 70 ? (unsigned char)(2 + h % 3) : 0;
        }
    if (lv) { bkLamp[13][2] = 2; bkLamp[0][12] = 1; } // a stuttering lamp over where you land, a good one by the door
    else { bkLamp[10][9] = 2; bkLamp[0][1] = 1; }
    for (int k = 0; k < 9; k++) { bkSlotCh[k] = -1; bkSlotCount[k] = 0; }
}
static void buildBackrooms(void)
{
    tx = 0; ty = 0; tz = 0; ts = 1;
    bkLevelInit(0);
    count = backStart + 9 * BKS; // the blocks are built later, round wherever you are
    // somebody tall and thin, all black, with two pale eyes (drawn facing +z, moved around while you play)
    bkFigStart = count;
    const float K[3] = {0.015f, 0.012f, 0.008f};
    mlQuad(-0.20f, 0.0f, -0.07f, 1.35f, 0, K[0], K[1], K[2]);
    mlQuad(0.07f, 0.0f, 0.20f, 1.35f, 0, K[0], K[1], K[2]);
    mlQuad(-0.28f, 1.30f, 0.28f, 2.45f, 0, K[0], K[1], K[2]);
    mlQuad(-0.45f, 0.85f, -0.30f, 2.40f, 0, K[0], K[1], K[2]);
    mlQuad(0.30f, 0.85f, 0.45f, 2.40f, 0, K[0], K[1], K[2]);
    mlQuad(-0.19f, 2.50f, 0.19f, 3.05f, 0, K[0], K[1], K[2]);
    mlQuad(-0.12f, 2.78f, -0.05f, 2.84f, 0.01f, 0.85f, 0.85f, 0.70f);
    mlQuad(0.05f, 2.78f, 0.12f, 2.84f, 0.01f, 0.85f, 0.85f, 0.70f);
    bkFigCount = count - bkFigStart;
    bactStart = count; // the Bacteria: nearly black, with a faint sickly shine (its legs and arms are moved in bactPose)
    for (int i = 0; i < BACT_NT; i++)
        for (int k = 0; k < 3; k++) {
            int v = bactTri[i][k];
            float l = bactShine[v] / 255.0f;
            add(bactPos[v][0], bactPos[v][1], bactPos[v][2], 0.018f + 0.085f * l, 0.015f + 0.070f * l, 0.008f + 0.040f * l);
        }
    bactWallStart = count; // a big flat sheet right in front of the camera (its colour comes from the tint)
    {
        static const float q[6][2] = {{-7, -4}, {7, -4}, {7, 4}, {-7, -4}, {7, 4}, {-7, 4}};
        for (int i = 0; i < 6; i++) add(q[i][0], q[i][1], -5.0f, 1.0f, 1.0f, 1.0f);
    }
    buildBkProps();
    count = backStart + BACKV;
}

static float bkFlicker[3] = {1, 1, 1};
static float bkFarDist(void) { return bkLevel ? (gfxLow ? 14.0f : 17.0f) : (gfxLow ? 12.0f : 14.0f); }
// Keep the 3 x 3 blocks round you built (only the new ones are made as you walk). Returns 1 if any were made.
static int bkStream(float px, float pz)
{
    const float CW = BK_HALF * 2 / BKC;
    int cx = (int)clampR((px + BK_HALF) / CW - 1.0f, 0, BKC - 3), cz = (int)clampR((pz + BK_HALF) / CW - 1.0f, 0, BKC - 3);
    int made = 0;
    for (int z = cz; z < cz + 3; z++)
        for (int x = cx; x < cx + 3; x++) {
            int ch = x + z * BKC, slot = x % 3 + (z % 3) * 3;
            if (bkSlotCh[slot] != ch) { bkBuildChunk(ch, slot); made = 1; }
        }
    return made;
}
static int bkChunkSeen(int ch, float px, float pz, float yaw)
{
    const float CW = BK_HALF * 2 / BKC;
    float dx = -BK_HALF + (ch % BKC + 0.5f) * CW - px, dz = -BK_HALF + (ch / BKC + 0.5f) * CW - pz;
    float far = bkFarDist() + CW * 0.71f;
    return dx * dx + dz * dz < far * far && dx * sinf(yaw) - dz * cosf(yaw) > -CW - 3.0f; // near, and not behind the camera
}
// Once a frame while you are there: make the lamps stutter, and light the walls around you
static void bkUpdate(float px, float pz, float yaw, float t)
{
    static int tick = 0;
    tick++;
    (void)yaw;
    for (int g = 0; g < 3; g++) { // mostly on, then a fit of stuttering, sometimes out for a moment
        unsigned int slow = bkHash((int)(t * 0.8f + g * 0.37f), g), fast = bkHash((int)(t * 14.0f), g + 9);
        bkFlicker[g] = slow % 7 == 0 ? 0.05f : slow % 4 == 0 ? (fast % 3 == 0 ? 0.1f : 1.0f) : 0.92f + (fast % 9) * 0.01f;
    }
    if (!bkStream(px, pz) && tick % (gfxLow ? 3 : 2)) return;
    static float fog[65];
    float far = bkFarDist(), far2 = far * far;
    for (int i = 0; i <= 64; i++) {
        float d = sqrtf(far2 * i / 64.0f), k = 1.0f - smooth01((d - 3.5f) / (far - 3.5f));
        fog[i] = k * k;
    }
    for (int s = 0; s < 9; s++) {
        int first = backStart + s * BKS;
        if (bkSlotCh[s] < 0) continue;
        for (int v = first; v < first + bkSlotCount[s]; v++) {
            const BkInfo *n = &bkInfo[v - backStart];
            float dx = vbo[v].pos[0] - px, dz = vbo[v].pos[2] - pz, d2 = dx * dx + dz * dz;
            float f = d2 >= far2 ? 0.0f : fog[(int)(d2 * 64.0f / far2)], l;
            if (n->group == 3) { // glows by itself: a good tube, the sign; or a flickering tube
                l = n->steady ? 1.0f : bkFlicker[n->flick % 3];
                f = 0.12f + 0.88f * f;
            } else l = (n->steady + n->flick * bkFlicker[n->group]) * (1.0f / 160.0f);
            float k = l * f * (1.0f / 255.0f);
            // far things sink into a murky brown-black
            vbo[v].color[0] = clamp01(n->r * k + (bkLevel ? 0.17f : 0.030f) * (1 - f));
            vbo[v].color[1] = clamp01(n->g * k + (bkLevel ? 0.18f : 0.025f) * (1 - f));
            vbo[v].color[2] = clamp01(n->b * k + (bkLevel ? 0.18f : 0.008f) * (1 - f));
        }
        GSPGPU_FlushDataCache(vbo + first, bkSlotCount[s] * sizeof(Vertex));
    }
}

// The one who watches: now and then it stands at the far end of a clear line of sight, and it is gone when you come near
static float bkFigX, bkFigZ;
static int bkFigOn, bkFigWait = 600;
static void bkFigReset(void) { bkFigOn = 0; bkFigWait = 900; }
static void bkFigUpdate(float px, float pz, float yaw)
{
    if (bkFigOn) {
        float dx = bkFigX - px, dz = bkFigZ - pz;
        if (dx * dx + dz * dz < 6.0f * 6.0f || --bkFigOn == 0) { bkFigOn = 0; bkFigWait = 900 + rand() % 900; }
        return;
    }
    if (bkFigWait > 0) { bkFigWait--; return; }
    float a = yaw + (rand() % 100 - 50) * 0.01f, d = 8.0f + rand() % 3;
    float fx = px + sinf(a) * d, fz = pz - cosf(a) * d;
    for (float s = 0.5f; s <= d; s += 0.5f)
        if (blockedBackM(px + (fx - px) * s / d, pz + (fz - pz) * s / d, 0.3f)) { bkFigWait = 20; return; }
    bkFigX = fx; bkFigZ = fz; bkFigOn = 480; // it waits 8 seconds at most
}

// ---- The Bacteria: it wanders the maze, chases you when it sees you, and sends you back to where you fell ----
#define BACT_WANDER 0.035f           // speeds, per frame (you walk at 0.07 and run at 0.13)
#define BACT_CHASE 0.090f
#define BACT_SIGHT 14.0f             // how far it can see down a clear line
#define BACT_CATCH 0.9f              // this close and it has you
#define BACT_MEMORY 240              // frames it keeps hunting after it loses sight of you
#define BACT_SPOTTED 1               // what bactUpdate() tells the game
#define BACT_CAUGHT 2                // the jumpscare starts
#define BACT_RESPAWN 3               // the jumpscare is over
#define BACT_JUMP 75                 // how long the jumpscare lasts (frames)
static float bactX, bactZ, bactAng, bactPhase;
static int bactOn, bactWait = 600, bactHunt, bactGoal = -1, bactScare, bactJump;
static int hideAt = -1, bactSawHide;            // the locker you are in (-1 = none), and whether it watched you get in
static int almondGot, almondTaken[ALMOND_N];
static float almondX[ALMOND_N], almondZ[ALMOND_N];
static void bkGameReset(void) // a new visit: empty hands, and the bottles somewhere new
{
    hideAt = -1; bactSawHide = 0; almondGot = 0; bkRecT = 0; bkStam = 1.0f; bkTired = 0;
    for (int i = 0; i < ALMOND_N; i++) {
        almondTaken[i] = 0;
        for (int tries = 0; tries < 200; tries++) {
            int k = rand() % (BK_N * BK_N);
            float x = -BK_HALF + (k % BK_N + 0.5f) * BK_CELL, z = -BK_HALF + (k / BK_N + 0.5f) * BK_CELL;
            int ok = hypotf(x - BK_SX, z - BK_SZ) > 15.0f && hypotf(x - BK_EX, z + BK_HALF) > 12.0f;
            for (int j = 0; j < i; j++) if (hypotf(x - almondX[j], z - almondZ[j]) < (tries < 150 ? 20.0f : 6.0f)) ok = 0;
            almondX[i] = x; almondZ[i] = z;
            if (ok) break;
        }
    }
}
static int almondPickUp(float px, float pz) // 1 if you just took a bottle
{
    for (int i = 0; i < ALMOND_N; i++)
        if (!almondTaken[i] && hypotf(px - almondX[i], pz - almondZ[i]) < 1.0f) { almondTaken[i] = 1; almondGot++; return 1; }
    return 0;
}
static int lockerNear(float px, float pz) // the locker whose door you are standing at, or -1
{
    for (int i = 0; i < lockN; i++)
        if (hypotf(px - (lockX[i] + lockNX[i] * 0.9f), pz - (lockZ[i] + lockNZ[i] * 0.9f)) < 0.9f) return i;
    return -1;
}
static void bactReset(void) { bactOn = 0; bactWait = 600; bactHunt = 0; bactGoal = -1; bactScare = 0; bactJump = 0; } // 10 quiet seconds
static int bactCell(float x, float z)
{
    int c = (int)clampR((x + BK_HALF) / BK_CELL, 0, BK_N - 1), r = (int)clampR((z + BK_HALF) / BK_CELL, 0, BK_N - 1);
    return r * BK_N + c;
}
static float bactMidX(int cell) { return -BK_HALF + (cell % BK_N + 0.5f) * BK_CELL; }
static float bactMidZ(int cell) { return -BK_HALF + (cell / BK_N + 0.5f) * BK_CELL; }
static int bactClear(float ax, float az, float bx2, float bz2, float m) // no wall between the two spots?
{
    float dx = bx2 - ax, dz = bz2 - az;
    int n = (int)(sqrtf(dx * dx + dz * dz) / 0.2f) + 1;
    for (int i = 0; i <= n; i++)
        if (blockedBackM(ax + dx * i / n, az + dz * i / n, m)) return 0;
    return 1;
}
static void lockerEnter(int i, float *px, float *pz)
{
    // if it is chasing you and can see the door, hiding does not fool it
    bactSawHide = bactOn && bactHunt > 0 && hypotf(bactX - *px, bactZ - *pz) < BACT_SIGHT && bactClear(bactX, bactZ, *px, *pz, 0.05f);
    hideAt = i; *px = lockX[i]; *pz = lockZ[i];
}
static void lockerLeave(float *px, float *pz, float *angle)
{
    *px = lockX[hideAt] + lockNX[hideAt] * 1.4f; *pz = lockZ[hideAt] + lockNZ[hideAt] * 1.4f;
    *angle = atan2f(lockNX[hideAt], lockNZ[hideAt]);
    hideAt = -1; bactSawHide = 0;
}
static int bactNext(int from, int to) // the next cell on the shortest way through the maze
{
    short prev[BK_N * BK_N], queue[BK_N * BK_N];
    int head = 0, tail = 0;
    for (int i = 0; i < BK_N * BK_N; i++) prev[i] = -1;
    prev[to] = (short)to; queue[tail++] = (short)to; // (searched from the far end, so prev[from] is the next step)
    while (head < tail && prev[from] < 0) {
        int k = queue[head++], c = k % BK_N, r = k / BK_N;
        const int nb[4] = {c > 0 && !bkVW[r][c] ? k - 1 : -1, c < BK_N - 1 && !bkVW[r][c + 1] ? k + 1 : -1,
                           r > 0 && !bkHW[r][c] ? k - BK_N : -1, r < BK_N - 1 && !bkHW[r + 1][c] ? k + BK_N : -1};
        for (int i = 0; i < 4; i++)
            if (nb[i] >= 0 && prev[nb[i]] < 0) { prev[nb[i]] = (short)k; queue[tail++] = (short)nb[i]; }
    }
    return prev[from] < 0 ? from : prev[from];
}
static void bactSpawn(float px, float pz) // somewhere well away from you
{
    float best = -1;
    for (int i = 0; i < 12; i++) {
        int k = rand() % (BK_N * BK_N);
        float dx = bactMidX(k) - px, dz = bactMidZ(k) - pz, d = dx * dx + dz * dz;
        if (d > best) { best = d; bactX = bactMidX(k); bactZ = bactMidZ(k); }
        if (d > 22.0f * 22.0f) break;
    }
    bactOn = 1; bactHunt = 0; bactGoal = -1;
}
static int bactUpdate(float px, float pz) // once a frame while you play in the Backrooms
{
    if (!bactOn) {
        if (bactWait > 0) bactWait--;
        else bactSpawn(px, pz);
        return 0;
    }
    if (bactJump > 0) { // in your face
        bactPhase += 0.12f;
        if (--bactJump > 0) return 0;
        bactOn = 0; bactWait = 900; bactHunt = 0; bactScare = 45; // it leaves you alone for 15 seconds
        return BACT_RESPAWN;
    }
    int what = 0;
    float dx = px - bactX, dz = pz - bactZ, dist = sqrtf(dx * dx + dz * dz);
    int hidden = hideAt >= 0 && !bactSawHide;
    if (hidden) bactHunt = 0;
    else if (dist < BACT_SIGHT && bactClear(bactX, bactZ, px, pz, 0.05f)) {
        if (!bactHunt) what = BACT_SPOTTED;
        bactHunt = BACT_MEMORY;
    } else if (bactHunt > 0) bactHunt--;

    int here = bactCell(bactX, bactZ), you = bactCell(px, pz), goal;
    if (bactHunt) { goal = you; bactGoal = -1; }
    else {
        if (bactGoal < 0 || bactGoal == here) bactGoal = rand() % 2 ? you : rand() % (BK_N * BK_N); // (half the time it drifts your way)
        goal = bactGoal;
    }
    float tx2, tz2;
    if (bactHunt && (here == you || bactClear(bactX, bactZ, px, pz, 0.45f))) { tx2 = px; tz2 = pz; }
    else {
        int nx = here == goal ? here : bactNext(here, goal);
        if (!bactClear(bactX, bactZ, bactMidX(nx), bactMidZ(nx), 0.45f)) nx = here; // (back to the middle first, never through a corner)
        tx2 = bactMidX(nx); tz2 = bactMidZ(nx);
    }
    float mx2 = tx2 - bactX, mz2 = tz2 - bactZ, md = sqrtf(mx2 * mx2 + mz2 * mz2);
    float sp = (bactHunt ? BACT_CHASE + 0.008f * almondGot : BACT_WANDER + 0.006f * almondGot) + 0.005f * bkLevel; // angrier with every bottle you take
    if (md > 0.001f) {
        float go = md < sp ? md : sp;
        bactX += mx2 / md * go; bactZ += mz2 / md * go;
        float turn = atan2f(mx2, mz2) - bactAng;
        while (turn > (float)M_PI) turn -= 2 * (float)M_PI;
        while (turn < -(float)M_PI) turn += 2 * (float)M_PI;
        bactAng += turn * 0.2f;
        bactPhase += go * 3.2f;
    } else if (!bactHunt) bactGoal = -1;

    dx = px - bactX; dz = pz - bactZ;
    if (!hidden && dx * dx + dz * dz < BACT_CATCH * BACT_CATCH && bactClear(bactX, bactZ, px, pz, 0.0f)) {
        bactJump = BACT_JUMP; bactHunt = BACT_MEMORY;
        return BACT_CAUGHT;
    }
    return what;
}
// Swing the legs and arms (the model has no skeleton, so points move more the further they hang below hip or shoulder)
static void bactPose(float t)
{
    static float p[BACT_NV][3];
    float s = sinf(bactPhase), c = cosf(bactPhase), bobb = 0.06f * fabsf(c);
    for (int v = 0; v < BACT_NV; v++) {
        float x = bactPos[v][0], y = bactPos[v][1], z = bactPos[v][2];
        float up = bobb;
        if (bactPart[v] == 1) {
            float w = clamp01((1.50f - y) / 1.50f), side = clampR(x * 4.0f, -1.0f, 1.0f);
            z += s * side * w * 0.55f;
            up = bobb * (1.0f - w) + fmaxf(0.0f, c * side) * w * 0.22f;
        } else if (bactPart[v] == 2) {
            float w = clamp01((2.85f - y) / 2.85f), side = x > 0.12f ? 1.0f : -1.0f;
            z -= s * side * w * 0.40f;
            if (bactHunt) { z += w * 0.45f; up += w * 0.20f; } // reaching for you
        }
        if (y > 2.9f) x += 0.025f * sinf(t * 23.0f + y * 9.0f); // the head twitches
        p[v][0] = x; p[v][1] = y + up; p[v][2] = z;
    }
    Vertex *out = vbo + bactStart;
    for (int i = 0; i < BACT_NT; i++)
        for (int k = 0; k < 3; k++, out++) memcpy(out->pos, p[bactTri[i][k]], sizeof(out->pos));
    GSPGPU_FlushDataCache(vbo + bactStart, BACT_NT * 3 * sizeof(Vertex));
}

// The seat on top of the Bubble Car: a green cushion with a white rim and a little handlebar in front (it faces +z)
static void buildCarSeat(void)
{
    tx = 0; ty = 0; tz = 0; ts = 1;
    carSeatStart = count;
    ell(0, -0.02f, 0, 0.52f, 0.07f, 0.48f, 4, 16, 1.0f, 1.0f, 1.0f);   // white rim
    ell(0, 0.07f, -0.04f, 0.45f, 0.12f, 0.40f, 6, 16, 0.25f, 0.85f, 0.35f); // green cushion
    for (int k = -1; k <= 1; k += 2) {
        tube(k * 0.40f, 0.0f, 0.86f, 0.52f, 0.045f, 0.04f, 8, 1.0f, 1.0f, 1.0f); // posts
        ball(k * 0.43f, 0.88f, 0.52f, 0.075f, 4, 8, 0.30f, 0.90f, 0.40f);      // green grips
    }
    box(-0.40f, 0.84f, 0.49f, 0.40f, 0.91f, 0.55f, 1.0f, 1.0f, 1.0f);          // the bar
    carSeatCount = count - carSeatStart;
}

// ---- The hall inside the mall: the Aero Mall lobby ----
// Block letters for the sign (5 x 7 dots each; only the letters the sign needs)
static const unsigned char *mlLetter(char c)
{
    static const unsigned char G[9][7] = {
        {17, 17, 17, 21, 21, 27, 17}, // W
        {31, 16, 16, 30, 16, 16, 31}, // E
        {16, 16, 16, 16, 16, 16, 31}, // L
        {14, 17, 16, 16, 16, 17, 14}, // C
        {14, 17, 17, 17, 17, 17, 14}, // O
        {17, 27, 21, 21, 17, 17, 17}, // M
        {31, 4, 4, 4, 4, 4, 4},       // T
        {14, 17, 17, 31, 17, 17, 17}, // A
        {30, 17, 17, 30, 20, 18, 17}, // R
    };
    const char *k = "WELCOMTAR";
    const char *p = c ? strchr(k, c) : NULL;
    return p ? G[p - k] : NULL;
}


// A line of block letters (a soft shadow first, then the letters on top; runs of dots are joined to save triangles)
static void mlText(const char *str, float cx, float ytop, float cell, float z, const float *c, const float *sh)
{
    int n = (int)strlen(str);
    float x0 = cx - (n * 6 - 1) * cell * 0.5f;
    for (int pass = 0; pass < 2; pass++) {
        const float *col = pass ? c : sh;
        float ox = pass ? 0.0f : cell * 0.25f, oy = pass ? 0.0f : -cell * 0.25f, zz = pass ? z + 0.02f : z;
        for (int i = 0; i < n; i++) {
            const unsigned char *g = mlLetter(str[i]);
            if (!g) continue;
            for (int r = 0; r < 7; r++) {
                int cl = 0;
                while (cl < 5) {
                    if (!((g[r] >> (4 - cl)) & 1)) { cl++; continue; }
                    int e = cl;
                    while (e < 5 && ((g[r] >> (4 - e)) & 1)) e++;
                    mlQuad(x0 + (i * 6 + cl) * cell + ox, ytop - (r + 1) * cell + oy, x0 + (i * 6 + e) * cell + ox, ytop - r * cell + oy, zz, col[0], col[1], col[2]);
                    cl = e;
                }
            }
        }
    }
}

static void mlFlatEll(float cx, float y, float cz, float rx, float rz, float r, float g, float b) // a flat oval on the floor
{
    for (int i = 0; i < 24; i++) {
        float a0 = 2 * (float)M_PI * i / 24, a1 = 2 * (float)M_PI * (i + 1) / 24;
        addT(cx, y, cz, r, g, b);
        addT(cx + cosf(a0) * rx, y, cz + sinf(a0) * rz, r, g, b);
        addT(cx + cosf(a1) * rx, y, cz + sinf(a1) * rz, r, g, b);
    }
}

static void mlFlatArc(float cx, float cz, float r0, float r1, float a0, float a1, float y, float r, float g, float b) // a curved stripe on the floor
{
    for (int i = 0; i < 8; i++) {
        float p = a0 + (a1 - a0) * i / 8, q = a0 + (a1 - a0) * (i + 1) / 8;
        addT(cx + cosf(p) * r0, y, cz + sinf(p) * r0, r, g, b); addT(cx + cosf(p) * r1, y, cz + sinf(p) * r1, r, g, b);
        addT(cx + cosf(q) * r1, y, cz + sinf(q) * r1, r, g, b);
        addT(cx + cosf(p) * r0, y, cz + sinf(p) * r0, r, g, b); addT(cx + cosf(q) * r1, y, cz + sinf(q) * r1, r, g, b);
        addT(cx + cosf(q) * r0, y, cz + sinf(q) * r0, r, g, b);
    }
}

// ---- The three posters on the back wall of the mall (posters.bin: three pictures, 16-bit colour, already in the 3DS texture layout) ----
// 0: Hello Kitty Minami Alps 256 x 512, 1: Hello iMac G3 512 x 512, 2: Blue lemon shaved ice 512 x 512
extern const u8 posters_bin[];
extern const u32 posters_bin_size;
#define POSTER_N 3
static const int posterW[POSTER_N] = {256, 512, 512};
static const int posterH[POSTER_N] = {512, 512, 512};
static const float posterRect[POSTER_N][4] = {{4.895f, 4.9f, 1.05f, 2.0f}, {6.67f, 4.9f, 1.42f, 2.0f}, {8.63f, 4.9f, 1.42f, 2.0f}}; // centre x, centre y, width, height
static C3D_Tex posterTex[POSTER_N];
static int posterReady;

// The frame and a pale backing (this is all you see if posters.bin is missing); the picture itself is drawn later by posterDraw
static void mlPoster(int k)
{
    float xc = posterRect[k][0], yc = posterRect[k][1], w = posterRect[k][2], h = posterRect[k][3];
    box(xc - w * 0.5f - 0.12f, yc - h * 0.5f - 0.12f, -14.0f, xc + w * 0.5f + 0.12f, yc + h * 0.5f + 0.12f, -13.92f, 0.97f, 0.99f, 1.0f); // white frame
    mlQuad(xc - w * 0.5f, yc - h * 0.5f, xc + w * 0.5f, yc + h * 0.5f, -13.91f, 0.80f, 0.93f, 1.0f);
}

// The picture quads: u, v go into the "colour" slots (v = 0 at the bottom of the poster)
static void buildMallPosters(void)
{
    posterStart = count;
    static const float cu[6] = {0, 1, 1, 0, 1, 0}, cv[6] = {0, 0, 1, 0, 1, 1};
    for (int k = 0; k < POSTER_N; k++) {
        float xc = posterRect[k][0], yc = posterRect[k][1], w = posterRect[k][2], h = posterRect[k][3];
        for (int i = 0; i < 6; i++) add(xc + (cu[i] - 0.5f) * w, yc + (cv[i] - 0.5f) * h, -13.89f, cu[i], cv[i], 0);
    }
}

static int pedStart, pedCount;
static void buildMannPed(void) // one pedestal, centred on the origin (mannPedDraw moves it to each mannequin)
{
    tx = 0; ty = 0; tz = 0; ts = 1;
    box(-0.9f, 0, -0.9f, 0.9f, 0.14f, 0.9f, 0.13f, 0.45f, 0.26f);              // green wooden step
    box(-0.78f, 0.14f, -0.78f, 0.78f, PED_H - 0.05f, 0.78f, 0.17f, 0.55f, 0.32f);
    box(-0.84f, PED_H - 0.05f, -0.84f, 0.84f, PED_H, 0.84f, 0.30f, 0.70f, 0.42f);
    tube(0, PED_H, PED_H + 0.03f, 0, 0.64f, 0.62f, 24, 0.78f, 0.62f, 0.24f);   // round gold plate
    pdisc(0, PED_H + 0.03f, 0, 0.62f, 24, 0.86f, 0.70f, 0.30f);
}

// ---- The standard mannequins: posed glass dolls wearing the Aero Outfit ----
// Built with the world (no extra memory is needed in the mall). Feet at y = 0, facing +z. w = 0 she, 1 he.
// Each is two meshes: the clothes (solid), then the glass body (drawn see-through, after everything solid).
static int mannStatStart[2], mannStatCount[2], mannGlassStart[2], mannGlassCount[2];
static int mannGlass; // 1 while the glass parts are being built
static void pzNorm(float *v); // (defined with the plaza, further down)

static void mannV(float x, float y, float z, float nx, float ny, float nz, const float *c)
{
    float o[3], l = sqrtf(nx * nx + ny * ny + nz * nz);
    if (l > 0) { nx /= l; ny /= l; nz /= l; }
    if (!mannGlass) glossy(nx, ny, nz, c[0], c[1], c[2], o);
    else { // glass: pale aqua in the middle, deeper blue round the edges, with two bright reflections
        float edge = smooth01(1.0f - fabsf(nz));
        float h = clamp01(-0.3f * nx + 0.52f * ny + 0.8f * nz), h2 = h * h, h4 = h2 * h2, h8 = h4 * h4;
        float g = clamp01(0.75f * nx + 0.15f * ny + 0.65f * nz), g2 = g * g, g4 = g2 * g2, g8 = g4 * g4;
        float shine = h8 * h8 + g8 * g8 * 0.7f;
        o[0] = mix(0.62f, 0.08f, edge) + shine;
        o[1] = mix(0.90f, 0.48f, edge) + shine;
        o[2] = mix(0.96f, 0.80f, edge) + shine;
    }
    add(x, y, z, o[0], o[1], o[2]);
}

static void mannEll(float cx, float cy, float cz, float rx, float ry, float rz, int rows, int cols, float r, float g, float b)
{
    const float c[3] = {r, g, b};
    for (int i = 0; i < rows; i++)
        for (int j = 0; j < cols; j++) {
            static const int q[6][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 1}};
            for (int k = 0; k < 6; k++) {
                float a = (float)M_PI * (i + q[k][0]) / rows, t = 2 * (float)M_PI * (j + q[k][1]) / cols;
                float ux = sinf(a) * cosf(t), uy = cosf(a), uz = sinf(a) * sinf(t);
                mannV(cx + ux * rx, cy + uy * ry, cz + uz * rz, ux / rx, uy / ry, uz / rz, c);
            }
        }
}

// A rounded rod from a to b, pointing any way (arms and legs in any pose)
static void mannLimb(const float *a, const float *b, float r0, float r1, int sides, float r, float g, float bl)
{
    const float c[3] = {r, g, bl};
    float d[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
    pzNorm(d);
    float u[3] = {d[1], -d[0], 0};
    if (fabsf(d[2]) > 0.9f) { u[0] = 0; u[1] = d[2]; u[2] = -d[1]; }
    pzNorm(u);
    float v[3] = {d[1] * u[2] - d[2] * u[1], d[2] * u[0] - d[0] * u[2], d[0] * u[1] - d[1] * u[0]};
    for (int i = 0; i < sides; i++) {
        static const int q[6][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 1}};
        for (int k = 0; k < 6; k++) {
            float t = 2 * (float)M_PI * (i + q[k][0]) / sides;
            const float *p = q[k][1] ? b : a;
            float rad = q[k][1] ? r1 : r0;
            float n[3] = {u[0] * cosf(t) + v[0] * sinf(t), u[1] * cosf(t) + v[1] * sinf(t), u[2] * cosf(t) + v[2] * sinf(t)};
            mannV(p[0] + n[0] * rad, p[1] + n[1] * rad, p[2] + n[2] * rad, n[0], n[1], n[2], c);
        }
    }
}

static void mannBand(float y, float r, float h, float cr, float cg, float cb) // a ring round the body
{
    tube(0, y, y + h, 0, r, r, 18, cr, cg, cb);
}

// The poses: shoulder, elbow, hand for the left and right arm; hip, knee, ankle for the left and right leg
static const float mannArm[2][2][3][3] = {
    {{{-0.26f, 1.38f, 0}, {-0.60f, 1.08f, 0.02f}, {-0.34f, 0.93f, 0.14f}},     // she: one hand on her hip...
     {{0.26f, 1.38f, 0}, {0.68f, 1.38f, 0.08f}, {0.82f, 1.80f, 0.16f}}},       // ...and the other waving
    {{{-0.26f, 1.38f, 0}, {-0.62f, 1.40f, 0.12f}, {-0.86f, 1.12f, 0.24f}},     // he: one hand held out, showing off the jacket...
     {{0.26f, 1.38f, 0}, {0.58f, 1.62f, 0.06f}, {0.74f, 2.08f, 0.12f}}}};      // ...and the other pointing up to the sky
static const float mannLeg[2][2][3][3] = {
    {{{-0.15f, 0.86f, 0}, {-0.15f, 0.50f, 0.02f}, {-0.15f, 0.15f, 0}},         // she: one foot kicked up behind
     {{0.15f, 0.86f, 0}, {0.18f, 0.52f, 0.10f}, {0.24f, 0.44f, -0.30f}}},
    {{{-0.16f, 0.86f, 0}, {-0.26f, 0.50f, 0.01f}, {-0.36f, 0.15f, 0}},         // he: feet wide apart
     {{0.16f, 0.86f, 0}, {0.26f, 0.50f, 0.01f}, {0.36f, 0.15f, 0}}}};

static void buildMannStatic(int w)
{
    tx = 0; ty = 0; tz = 0; ts = 1;
    // ---- solid: shoes, sleeves, jacket, skirt and antenna ----
    mannGlass = 0;
    mannStatStart[w] = count;
    for (int s = 0; s < 2; s++) {
        const float *an = mannLeg[w][s][2];
        mannEll(an[0], an[1] - 0.02f, an[2] + 0.06f, 0.15f, 0.12f, 0.22f, 8, 12, 0.92f, 0.95f, 0.98f); // sneakers
        mannEll(an[0], an[1] - 0.10f, an[2] + 0.06f, 0.16f, 0.05f, 0.23f, 5, 12, 0.15f, 0.55f, 0.95f); // blue soles
        const float *sh = mannArm[w][s][0], *el = mannArm[w][s][1], *ha = mannArm[w][s][2];
        float cuff[3], wrist[3];
        for (int k = 0; k < 3; k++) { cuff[k] = mix(el[k], ha[k], 0.62f); wrist[k] = mix(el[k], ha[k], 0.80f); }
        mannLimb(sh, el, 0.11f, 0.10f, 10, 0.93f, 0.95f, 0.98f);                  // white sleeve
        mannEll(el[0], el[1], el[2], 0.10f, 0.10f, 0.10f, 7, 10, 0.35f, 0.75f, 0.98f); // blue elbow patch
        mannLimb(el, cuff, 0.10f, 0.095f, 10, 0.93f, 0.95f, 0.98f);
        mannLimb(cuff, wrist, 0.11f, 0.11f, 10, 0.10f, 0.35f, 0.90f);             // blue cuff
    }
    tube(0, 0.90f, 1.28f, 0, 0.34f, 0.31f, 18, 0.35f, 0.75f, 0.98f);
    tube(0, 1.28f, 1.46f, 0, 0.31f, 0.21f, 18, 0.93f, 0.95f, 0.98f);           // white shoulders
    mannBand(0.88f, 0.355f, 0.07f, 0.10f, 0.35f, 0.90f);                       // blue hem
    mannBand(1.44f, 0.22f, 0.09f, 0.96f, 0.98f, 1.00f);                        // tall collar
    box(-0.014f, 0.95f, 0.30f, 0.014f, 1.30f, 0.345f, 0.05f, 0.08f, 0.18f);    // zip
    mannEll(0, 0.95f, 0.355f, 0.028f, 0.035f, 0.02f, 5, 8, 1.0f, 0.84f, 0.22f);    // zip pull
    mannEll(0.12f, 1.20f, 0.31f, 0.04f, 0.04f, 0.02f, 5, 8, 0.10f, 0.35f, 0.90f);  // "oo" logo
    mannEll(0.20f, 1.20f, 0.27f, 0.04f, 0.04f, 0.02f, 5, 8, 0.10f, 0.35f, 0.90f);
    if (w == 0) { // the denim skirt with its charms
        tube(0, 0.58f, 0.92f, 0, 0.50f, 0.335f, 20, 0.24f, 0.42f, 0.68f);
        mannBand(0.58f, 0.505f, 0.04f, 0.18f, 0.32f, 0.56f);
        tube(0, 0.66f, 0.675f, 0, 0.472f, 0.466f, 20, 0.95f, 0.96f, 0.98f);    // stitching
        mannEll(0.17f, 0.70f, 0.45f, 0.07f, 0.065f, 0.03f, 6, 10, 0.35f, 0.90f, 0.95f); // heart charm
        mannEll(0.31f, 0.67f, 0.37f, 0.06f, 0.075f, 0.04f, 6, 10, 0.97f, 0.98f, 1.0f);  // Tamagotchi
        mannEll(0.315f, 0.685f, 0.405f, 0.03f, 0.03f, 0.012f, 4, 8, 0.35f, 0.86f, 0.95f);
    }
    float lean = w == 0 ? 0.09f : -0.04f; // the head tilts a little to one side
    float a0[3] = {-0.30f + lean, 2.48f, 0.04f}, a1[3] = {-0.55f + lean, 2.94f, 0.04f};
    mannEll(a0[0], a0[1], a0[2], 0.10f, 0.065f, 0.10f, 6, 10, 0.35f, 0.86f, 0.95f);  // antenna clip
    mannLimb(a0, a1, 0.022f, 0.016f, 6, 0.55f, 0.65f, 0.80f);
    mannEll(a1[0], a1[1] + 0.03f, a1[2], 0.07f, 0.07f, 0.07f, 8, 10, 0.12f, 0.36f, 0.92f);
    mannStatCount[w] = count - mannStatStart[w];

    // ---- glass: head, neck, hands, hips and legs ----
    mannGlass = 1;
    mannGlassStart[w] = count;
    mannEll(lean, 2.02f, 0, 0.54f, 0.52f, 0.50f, 16, 22, 0, 0, 0);
    const float n0[3] = {0, 1.42f, 0}, n1[3] = {lean * 0.6f, 1.60f, 0};
    mannLimb(n0, n1, 0.12f, 0.12f, 10, 0, 0, 0);
    mannEll(0, 0.86f, 0, 0.29f, 0.16f, 0.22f, 8, 14, 0, 0, 0);
    for (int s = 0; s < 2; s++) {
        const float *el = mannArm[w][s][1], *ha = mannArm[w][s][2];
        float wrist[3];
        for (int k = 0; k < 3; k++) wrist[k] = mix(el[k], ha[k], 0.80f);
        mannLimb(wrist, ha, 0.075f, 0.075f, 8, 0, 0, 0);
        mannEll(ha[0], ha[1], ha[2], 0.11f, 0.12f, 0.10f, 8, 12, 0, 0, 0);
        const float *hip = mannLeg[w][s][0], *kn = mannLeg[w][s][1], *an = mannLeg[w][s][2];
        mannLimb(hip, kn, 0.13f, 0.11f, 10, 0, 0, 0);
        mannEll(kn[0], kn[1], kn[2], 0.11f, 0.11f, 0.11f, 7, 10, 0, 0, 0);
        mannLimb(kn, an, 0.11f, 0.095f, 10, 0, 0, 0);
    }
    mannGlassCount[w] = count - mannGlassStart[w];
    mannGlass = 0;
}

static int posterFailed;
// Give the poster pictures back to the memory (they are loaded again the next time you walk into the mall)
static void posterRelease(void)
{
    if (posterReady) for (int k = 0; k < POSTER_N; k++) C3D_TexDelete(&posterTex[k]);
    posterReady = 0;
    posterFailed = 0;
}

static void posterDraw(shaderProgram_s *progTex, shaderProgram_s *progMain, int uProj, int uView, int uTint, const C3D_Mtx *proj, const C3D_Mtx *view)
{
    if (!posterReady) {
        if (posterFailed) return; // (not enough memory just now: the pale backing stays until you come back)
        size_t need = 0;
        for (int k = 0; k < POSTER_N; k++) need += (size_t)posterW[k] * posterH[k] * 2;
        if (posters_bin_size < need) return; // (no posters.bin: the pale backing stays)
        size_t off = 0;
        for (int k = 0; k < POSTER_N; k++) {
            if (!C3D_TexInit(&posterTex[k], posterW[k], posterH[k], GPU_RGB565)) {
                for (int j = 0; j < k; j++) C3D_TexDelete(&posterTex[j]); // (never keep half of them, and never try again every frame)
                posterFailed = 1;
                return;
            }
            C3D_TexSetFilter(&posterTex[k], GPU_LINEAR, GPU_LINEAR);
            C3D_TexSetWrap(&posterTex[k], GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
            C3D_TexLoadImage(&posterTex[k], posters_bin + off, GPU_TEXFACE_2D, 0);
            off += (size_t)posterW[k] * posterH[k] * 2;
        }
        posterReady = 1;
    }
    int tProj = shaderInstanceGetUniformLocation(progTex->vertexShader, "projection");
    int tView = shaderInstanceGetUniformLocation(progTex->vertexShader, "modelView");
    int tTint = shaderInstanceGetUniformLocation(progTex->vertexShader, "tint");
    if (tProj < 0 || tView < 0) return;
    C3D_BindProgram(progTex);
    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, tProj, proj);
    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, tView, view);
    if (tTint >= 0) C3D_FVUnifSet(GPU_VERTEX_SHADER, tTint, 1.0f, 1.0f, 1.0f, 1.0f);
    C3D_TexEnv *env;
    for (int k = 0; k < POSTER_N; k++) {
        env = C3D_GetTexEnv(0); // (this call is what makes the change get sent)
        C3D_TexEnvInit(env);
        C3D_TexEnvSrc(env, C3D_Both, GPU_TEXTURE0, 0, 0);
        C3D_TexEnvFunc(env, C3D_Both, GPU_REPLACE);
        C3D_TexBind(0, &posterTex[k]);
        C3D_DrawArrays(GPU_TRIANGLES, posterStart + k * 6, 6);
    }
    env = C3D_GetTexEnv(0);
    C3D_TexEnvInit(env); // back to plain colours for everything else
    C3D_TexEnvSrc(env, C3D_Both, GPU_PRIMARY_COLOR, 0, 0);
    C3D_TexEnvFunc(env, C3D_Both, GPU_REPLACE);
    C3D_BindProgram(progMain);
    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uProj, proj);
    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, view);
    C3D_FVUnifSet(GPU_VERTEX_SHADER, uTint, 1.0f, 1.0f, 1.0f, 1.0f);
}

// Hanging bubble lamps (the same on both floors; the caller sets ty for the floor)
static void mlLamps(void)
{
    static const float lamp[6][2] = {{-6.0f, -3.0f}, {6.0f, -3.0f}, {-6.0f, -8.0f}, {5.0f, -7.5f}, {-3.8f, 0.5f}, {3.8f, 0.5f}}; // (kept to the sides so they never hide the sign)
    for (int i = 0; i < 6; i++) {
        tube(lamp[i][0], 6.0f, 7.2f, lamp[i][1], 0.04f, 0.04f, 6, 0.97f, 0.99f, 1.0f);
        ball(lamp[i][0], 5.6f, lamp[i][1], 0.5f, 5, 8, (i & 1) ? 0.50f : 0.40f, (i & 1) ? 0.92f : 0.80f, (i & 1) ? 0.45f : 1.0f);
    }
}

// The floating lift pad: a white disc hovering just over the floor with a glowing ring and a few bubbles rising off it
static void mlLiftPad(float y)
{
    const float W[3] = {0.97f, 0.99f, 1.0f};
    pondDisc(LIFT_X, y + 0.012f, LIFT_Z, LIFT_R + 0.35f, 2, 0);                     // pale glow on the floor under it
    tube(LIFT_X, y + 0.015f, y + 0.045f, LIFT_Z, LIFT_R + 0.3f, LIFT_R + 0.3f, 28, 0.45f, 0.88f, 0.95f);
    tube(LIFT_X, y + 0.10f, y + 0.20f, LIFT_Z, LIFT_R, LIFT_R, 28, W[0], W[1], W[2]); // the pad itself
    tube(LIFT_X, y + 0.20f, y + 0.23f, LIFT_Z, LIFT_R - 0.15f, LIFT_R - 0.15f, 28, 0.15f, 0.58f, 0.97f);   // blue ring on top
    tube(LIFT_X, y + 0.23f, y + 0.26f, LIFT_Z, LIFT_R - 0.45f, LIFT_R - 0.45f, 24, 0.50f, 0.90f, 0.35f);   // green ring inside it
    for (int i = 0; i < 4; i++) {
        float a = i * 1.7f;
        ball(LIFT_X + sinf(a) * 0.7f, y + 0.9f + i * 0.45f, LIFT_Z + cosf(a) * 0.7f, 0.13f + 0.03f * (i & 1), 4, 6, 0.75f, 0.95f, 1.0f);
    }
}

static void buildMallInterior(void)
{
    tx = 0; ty = 0; tz = 0; ts = 1;
    const float W[3] = {0.97f, 0.99f, 1.0f};
    const float B[3] = {0.15f, 0.58f, 0.97f};
    const float AQ[3] = {0.45f, 0.88f, 0.95f};
    const float GR[3] = {0.50f, 0.90f, 0.35f};
    const float NV[3] = {0.05f, 0.25f, 0.62f};
    const float TOP = MALL_UP * 2 - 0.3f; // the top of the walls (two storeys)

    // ---- the shell: a pearl floor with pale aqua lines, aqua glass walls, a ceiling between the floors, and a roof ----
    box(-10.4f, -0.3f, -14.4f, 10.4f, 0, 4.6f, 0.97f, 0.99f, 1.0f);
    for (int i = 0; i < 6; i++) box(-10.0f + i * 4, 0, -14.0f, -9.94f + i * 4, 0.012f, 4.6f, 0.78f, 0.94f, 0.98f);
    for (int j = 0; j < 5; j++) box(-10.4f, 0, -12.0f + j * 4, 10.4f, 0.012f, -11.94f + j * 4, 0.78f, 0.94f, 0.98f);
    box(-10.4f, 0, -14.4f, 10.4f, TOP, -14.0f, 0.70f, 0.94f, 0.95f);   // back wall
    box(-10.4f, 0, -14.4f, -10.0f, TOP, 4.6f, 0.82f, 0.95f, 1.0f);    // left wall
    box(10.0f, 0, -14.4f, 10.4f, TOP, 4.6f, 0.82f, 0.95f, 1.0f);      // right wall
    box(-10.4f, TOP, -14.4f, 10.4f, TOP + 0.3f, 4.6f, W[0], W[1], W[2]); // roof
    // the ceiling of floor 1 is the floor of floor 2, with an opening for the lift
    box(-10.4f, MALL_UP - 0.3f, -14.4f, HOLE_X0, MALL_UP, 4.6f, W[0], W[1], W[2]);
    box(HOLE_X1, MALL_UP - 0.3f, -14.4f, 10.4f, MALL_UP, 4.6f, W[0], W[1], W[2]);
    box(HOLE_X0, MALL_UP - 0.3f, HOLE_Z1, HOLE_X1, MALL_UP, 4.6f, W[0], W[1], W[2]);
    box(HOLE_X0, MALL_UP - 0.3f, -14.4f, HOLE_X1, MALL_UP, HOLE_Z0, W[0], W[1], W[2]);
    box(HOLE_X0 - 0.12f, MALL_UP, HOLE_Z0, HOLE_X0, MALL_UP + 0.1f, HOLE_Z1 + 0.12f, B[0], B[1], B[2]); // blue edge round the opening
    box(HOLE_X0 - 0.12f, MALL_UP, HOLE_Z1, LIFT_X - LIFT_BR, MALL_UP + 0.1f, HOLE_Z1 + 0.12f, B[0], B[1], B[2]); // (a gap where the bridge comes in)
    box(LIFT_X + LIFT_BR, MALL_UP, HOLE_Z1, HOLE_X1, MALL_UP + 0.1f, HOLE_Z1 + 0.12f, B[0], B[1], B[2]);
    box(HOLE_X1, MALL_UP, HOLE_Z0, HOLE_X1 + 0.12f, MALL_UP + 0.1f, HOLE_Z1 + 0.12f, B[0], B[1], B[2]);
    for (int k = 0; k < 3; k++) { // a glowing blue bar across each ceiling (floor 1 ceiling only; the lift opening stays clear)
        float zc = -9.0f + k * 5.0f;
        box(-10.0f, MALL_UP - 0.4f, zc - 0.08f, HOLE_X0 - 0.2f, MALL_UP - 0.3f, zc + 0.08f, 0.35f, 0.80f, 1.0f);
    }
    box(-2.2f, 0, 2.6f, 2.2f, 0.05f, 4.4f, B[0], B[1], B[2]); // blue doormat where you leave
    box(-2.4f, 0, 2.5f, -2.2f, 0.06f, 4.5f, W[0], W[1], W[2]);
    box(2.2f, 0, 2.5f, 2.4f, 0.06f, 4.5f, W[0], W[1], W[2]);
    mlLamps();

    // ---- the big sign: "Welcome to Aero Mall" on the back wall, in blue glass with block letters ----
    box(-3.75f, 2.65f, -14.0f, 3.75f, 7.35f, -13.88f, W[0], W[1], W[2]); // white frame
    for (int s = 0; s < 12; s++) { // the glass panel: deep blue at the top fading to aqua at the bottom
        float t0 = s / 12.0f, tm = (s + 0.5f) / 12.0f;
        mlQuad(-3.6f, 7.2f - (t0 + 1 / 12.0f) * 4.4f, 3.6f, 7.2f - t0 * 4.4f, -13.86f, mix(0.08f, 0.22f, tm), mix(0.42f, 0.68f, tm), mix(0.90f, 0.98f, tm));
    }
    mlQuad(-3.6f, 6.0f, 3.6f, 6.08f, -13.855f, 0.85f, 0.97f, 1.0f); // a thin glint across the glass
    static const float white[3] = {1, 1, 1};
    mlText("WELCOME TO", 0, 7.0f, 0.095f, -13.84f, white, NV);
    mlText("AERO", 0, 6.0f, 0.2f, -13.84f, GR, NV);
    mlText("MALL", 0, 4.4f, 0.2f, -13.84f, white, NV);
    oval(2.7f, 3.3f, -13.83f, 0.26f, 0.26f, 1); // two little bubbles in the corner of the sign
    oval(3.15f, 3.75f, -13.83f, 0.14f, 0.14f, 1);
    // the light that floats under the sign (nothing holds it up)
    box(-2.9f, 2.22f, -13.75f, 2.9f, 2.5f, -13.05f, 0.97f, 1.0f, 1.0f);
    box(-2.8f, 2.16f, -13.7f, 2.8f, 2.22f, -13.1f, 0.40f, 0.90f, 1.0f);
    mlFlatEll(0, 0.014f, -8.6f, 4.6f, 4.9f, 0.86f, 0.98f, 1.0f); // its pale glow on the floor

    // ---- the white Aero carpet in front of the sign, with green and blue swooshes in the corners and an aqua blob in the middle ----
    box(-3.6f, 0, -11.0f, 3.6f, 0.04f, -4.6f, 1.0f, 1.0f, 1.0f);
    for (int sx = -1; sx <= 1; sx += 2)
        for (int sz = -1; sz <= 1; sz += 2) {
            float cx = sx * 3.3f, cz = -7.8f + sz * 2.9f, a = atan2f((float)-sz, (float)-sx);
            mlFlatArc(cx, cz, 0.70f, 0.86f, a - 0.8f, a + 0.8f, 0.046f, B[0], B[1], B[2]);
            mlFlatArc(cx, cz, 1.05f, 1.21f, a - 0.8f, a + 0.8f, 0.047f, GR[0], GR[1], GR[2]);
        }
    mlFlatEll(0, 0.046f, -7.8f, 1.5f, 0.85f, AQ[0], AQ[1], AQ[2]);
    mlFlatEll(0, 0.048f, -7.8f, 1.0f, 0.5f, 0.85f, 0.98f, 1.0f);
    mlFlatEll(-0.5f, 0.05f, -7.9f, 0.22f, 0.14f, 1.0f, 1.0f, 1.0f);

    // ---- two glass mannequins on square pedestals, left of the sign (see mannDraw: they wear the clothes that are for sale) ----
    // (the pedestals are drawn by mannPedDraw, so you can move them)

    // ---- three posters on the wall right of the sign (the pictures are drawn by posterDraw) ----
    for (int k = 0; k < POSTER_N; k++) mlPoster(k);

    // ---- the lift up to floor 2: the same pad sits at the same spot on both floors ----
    mlLiftPad(0);

    // ---- floor 2: the same hall one storey up. It is empty on purpose; it only has its lamps and the lift pad. ----
    ty = MALL_UP;
    mlLamps();
    mlLiftPad(0);
    box(LIFT_X - LIFT_BR, -0.3f, LIFT_Z + 1.0f, LIFT_X + LIFT_BR, 0.0f, HOLE_Z1, W[0], W[1], W[2]); // the bridge from the pad to the floor
    box(-2.2f, 0, -2.0f, 2.2f, 0.04f, -1.9f, B[0], B[1], B[2]); // a blue stripe along the floor
    ty = 0;

    // The front wall with the entrance (this must stay the last thing built here)
    mallFrontStart = count;
    frontQuad(-10.4f, 0, 10.4f, TOP, 4.6f, 0.76f, 0.92f, 0.98f);
    for (int i = -4; i <= 4; i++) frontQuad(i * 2.4f - 0.04f, 0, i * 2.4f + 0.04f, TOP, 4.598f, 0.95f, 0.99f, 1.0f); // window posts
    frontQuad(-10.4f, MALL_UP - 0.3f, 10.4f, MALL_UP, 4.596f, W[0], W[1], W[2]);
    frontDoor(4.594f, 2.2f, 4.0f);
    mallFrontCount = count - mallFrontStart;
}

// ---- Bubble Fountain Court ---------------------------------------------------
// A ring of colour on the floor (rings never overlap, so nothing flickers)
static void pzRing(float r0, float r1, float y, float r, float g, float b)
{
    for (int i = 0; i < PZ_SEG; i++) {
        float a0 = 2 * (float)M_PI * i / PZ_SEG, a1 = 2 * (float)M_PI * (i + 1) / PZ_SEG;
        float c0 = cosf(a0), s0 = sinf(a0), c1 = cosf(a1), s1 = sinf(a1);
        addT(c0 * r0, y, s0 * r0, r, g, b); addT(c0 * r1, y, s0 * r1, r, g, b); addT(c1 * r1, y, s1 * r1, r, g, b);
        addT(c0 * r0, y, s0 * r0, r, g, b); addT(c1 * r1, y, s1 * r1, r, g, b); addT(c1 * r0, y, s1 * r0, r, g, b);
    }
}

// A glossy round side wall or slope from (r0, y0) to (r1, y1)
static void pzBand(float r0, float y0, float r1, float y1, const float *c)
{
    float dr = r1 - r0, dy = y1 - y0, len = sqrtf(dr * dr + dy * dy);
    if (len < 1e-5f) return;
    for (int i = 0; i < PZ_SEG; i++) {
        float a[2] = {2 * (float)M_PI * i / PZ_SEG, 2 * (float)M_PI * (i + 1) / PZ_SEG};
        float col[2][3];
        for (int k = 0; k < 2; k++) {
            float nx = cosf(a[k]) * dy / len, nz = sinf(a[k]) * dy / len, ny = -dr / len;
            if (fabsf(dy) < 1e-4f) { nx = nz = 0; ny = 1; }
            glossy(nx, ny, nz, c[0], c[1], c[2], col[k]);
        }
        const int q[6][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 1}};
        for (int n = 0; n < 6; n++) {
            int k = q[n][0], e = q[n][1];
            float r = e ? r1 : r0, y = e ? y1 : y0;
            addT(cosf(a[k]) * r, y, sinf(a[k]) * r, col[k][0], col[k][1], col[k][2]);
        }
    }
}

// ---- Rock: grey stone with blotches, speckles, dark veins and a little moss, painted on every corner ----
static float pzHash(int x, int y, int z)
{
    unsigned int n = (unsigned int)x * 73856093u ^ (unsigned int)y * 19349663u ^ (unsigned int)z * 83492791u;
    n = (n ^ (n >> 13)) * 1274126177u;
    return ((n >> 8) & 1023) / 1023.0f;
}
static float pzNoise(float x, float y, float z)
{
    int ix = (int)floorf(x), iy = (int)floorf(y), iz = (int)floorf(z);
    float fx = smooth01(x - ix), fy = smooth01(y - iy), fz = smooth01(z - iz), v[2];
    for (int k = 0; k < 2; k++)
        v[k] = mix(mix(pzHash(ix, iy, iz + k), pzHash(ix + 1, iy, iz + k), fx),
                   mix(pzHash(ix, iy + 1, iz + k), pzHash(ix + 1, iy + 1, iz + k), fx), fy);
    return mix(v[0], v[1], fz);
}
static void pzStoneV(const float *p, const float *n) // p and n in world space
{
    float l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    if (l < 1e-6f) l = 1;
    float light = 0.52f + 0.58f * clamp01((-0.45f * n[0] + 0.70f * n[1] + 0.55f * n[2]) / l);
    float big = pzNoise(p[0] * 2.1f, p[1] * 2.1f, p[2] * 2.1f);
    float mid = pzNoise(p[0] * 6.0f + 11, p[1] * 6.0f, p[2] * 6.0f);
    float fine = pzNoise(p[0] * 13.0f, p[1] * 13.0f + 5, p[2] * 13.0f);
    float k = 1.0f + (big - 0.5f) * 0.55f + (mid - 0.5f) * 0.45f + (fine - 0.5f) * 0.40f;
    if (fine > 0.72f) k *= 0.78f;                                   // dark speckles
    if (fabsf(pzNoise(p[0] * 3.2f + 31, p[1] * 3.2f, p[2] * 3.2f) - 0.5f) < 0.035f) k *= 0.72f; // veins
    float moss = clamp01((pzNoise(p[0] * 2.7f + 77, p[1] * 2.7f, p[2] * 2.7f) - 0.62f) * 4.0f) * 0.6f;
    k *= 0.84f + 0.32f * pzHash((int)floorf(p[0] * 40.0f), (int)floorf(p[1] * 40.0f), (int)floorf(p[2] * 40.0f)); // grain
    float s = light * k;
    add(p[0], p[1], p[2], mix(0.66f, 0.40f, moss) * s, mix(0.65f, 0.58f, moss) * s, mix(0.61f, 0.30f, moss) * s);
}

// A stone block of revolution (pedestals); cut into many small rows so the rock pattern shows
static void pzPlinth(float cx, float y0, float cz, float h, float rad)
{
    const float prof[8][2] = {{1.18f, 0}, {1.18f, 0.14f}, {0.98f, 0.19f}, {0.90f, 0.82f}, {1.10f, 0.87f}, {1.10f, 1.0f}, {0.60f, 1.0f}, {0.0f, 1.0f}};
    const int seg = 24;
    for (int s = 0; s < 7; s++) {
        float r0 = prof[s][0] * rad, y_0 = prof[s][1] * h, r1 = prof[s + 1][0] * rad, y_1 = prof[s + 1][1] * h;
        float dr = r1 - r0, dy = y_1 - y_0, len = sqrtf(dr * dr + dy * dy);
        int rows = 1 + (int)(len / 0.14f);
        for (int j = 0; j < rows; j++)
            for (int i = 0; i < seg; i++) {
                const int q[6][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 1}};
                for (int n = 0; n < 6; n++) {
                    float a = 2 * (float)M_PI * (i + q[n][0]) / seg, t = (j + q[n][1]) / (float)rows;
                    float r = r0 + dr * t;
                    float p[3] = {cx + cosf(a) * r, y0 + y_0 + dy * t, cz + sinf(a) * r};
                    float nn[3] = {cosf(a) * dy / len, -dr / len, sinf(a) * dy / len};
                    pzStoneV(p, nn);
                }
            }
    }
}

// ---- The three statues: your own character, lighter (fewer triangles), posed and carved in stone ----
static void pzRot(const float *deg, const float *v, float *o) // turn about x, then z, then y
{
    float rx = deg[0] * (float)M_PI / 180, ry = deg[1] * (float)M_PI / 180, rz = deg[2] * (float)M_PI / 180;
    float y1 = v[1] * cosf(rx) - v[2] * sinf(rx), z1 = v[1] * sinf(rx) + v[2] * cosf(rx);
    float x2 = v[0] * cosf(rz) - y1 * sinf(rz), y2 = v[0] * sinf(rz) + y1 * cosf(rz);
    o[0] = x2 * cosf(ry) + z1 * sinf(ry);
    o[1] = y2;
    o[2] = -x2 * sinf(ry) + z1 * cosf(ry);
}
// rotations in degrees for: head, body, left arm, right arm, left leg, right leg
static const float pzPose[3][6][3] = {
    {{-6, 0, 0},    {0, 0, 0},   {0, 0, -148},   {0, 0, 148},  {0, 0, -9},  {0, 0, 9}},   // cheering
    {{0, 10, 14},   {0, 0, 5},   {0, 0, -32},    {-10, 0, 158},{0, 0, -4},  {0, 0, 7}},   // waving
    {{4, -8, -12},  {0, 0, -10}, {0, 0, -92},    {0, 0, 128},  {0, 0, -2},  {-18, 0, 62}},// kick dance
};
static void pzPosed(int pose, int part, const float *v, float *o, int isNormal)
{
    float a[3], b[3];
    for (int k = 0; k < 3; k++) a[k] = v[k] - (isNormal ? 0 : pivot[part][k]);
    pzRot(pzPose[pose][part], a, b);
    for (int k = 0; k < 3; k++) b[k] += isNormal ? 0 : pivot[part][k];
    if (part == 0 || part == 2 || part == 3) { // the head and arms follow the body
        for (int k = 0; k < 3; k++) a[k] = b[k] - (isNormal ? 0 : pivot[1][k]);
        pzRot(pzPose[pose][1], a, b);
        for (int k = 0; k < 3; k++) b[k] += isNormal ? 0 : pivot[1][k];
    }
    for (int k = 0; k < 3; k++) o[k] = b[k];
}
typedef struct { float at[3], sc, yaw; } PzPlace;
static void pzToWorld(const PzPlace *s, float low, const float *v, float *o, int isNormal)
{
    float x = v[0], y = v[1] - (isNormal ? 0 : low), z = v[2];
    float c = cosf(s->yaw), sn = sinf(s->yaw);
    float k = isNormal ? 1 : s->sc;
    o[0] = (x * c + z * sn) * k + (isNormal ? 0 : s->at[0]);
    o[1] = y * k + (isNormal ? 0 : s->at[1]);
    o[2] = (-x * sn + z * c) * k + (isNormal ? 0 : s->at[2]);
}
// Short stone pieces that join the floating head, arms and legs, so each statue is one carving
static void pzLink(const PzPlace *s, float low, const float *a, const float *b, float rad)
{
    float d[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
    float l = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if (l < 1e-4f) return;
    for (int k = 0; k < 3; k++) d[k] /= l;
    float ref[3] = {0, fabsf(d[1]) < 0.9f ? 1.0f : 0, fabsf(d[1]) < 0.9f ? 0 : 1.0f};
    float u[3] = {d[1] * ref[2] - d[2] * ref[1], d[2] * ref[0] - d[0] * ref[2], d[0] * ref[1] - d[1] * ref[0]};
    float ul = sqrtf(u[0] * u[0] + u[1] * u[1] + u[2] * u[2]);
    for (int k = 0; k < 3; k++) u[k] /= ul;
    float w[3] = {d[1] * u[2] - d[2] * u[1], d[2] * u[0] - d[0] * u[2], d[0] * u[1] - d[1] * u[0]};
    for (int j = 0; j < 4; j++)
        for (int i = 0; i < 10; i++) {
            const int q[6][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 1}};
            for (int n = 0; n < 6; n++) {
                float an = 2 * (float)M_PI * (i + q[n][0]) / 10, t = (j + q[n][1]) / 4.0f;
                float p[3], nn[3], wp[3], wn[3];
                for (int k = 0; k < 3; k++) {
                    nn[k] = u[k] * cosf(an) + w[k] * sinf(an);
                    p[k] = a[k] + (b[k] - a[k]) * t + nn[k] * rad;
                }
                pzToWorld(s, low, p, wp, 0);
                pzToWorld(s, 0, nn, wn, 1);
                pzStoneV(wp, wn);
            }
        }
}
#define PZ_CELL 0.108f // corners closer than this are merged to make the lighter statue model
static void pzStatues(const PzPlace *places)
{
    int *rep = (int *)malloc(sizeof(int) * MODEL_VERTS);
    int *key = (int *)malloc(sizeof(int) * MODEL_VERTS);
    float (*sum)[7] = (float (*)[7])malloc(sizeof(float) * 7 * MODEL_VERTS);
    if (!rep || !key || !sum) { free(rep); free(key); free(sum); return; }
    for (int part = 0; part < 6; part++) {
        int n = 0;
        for (int i = 0; i < MODEL_VERTS; i++) rep[i] = -1;
        for (int t = partStart[part]; t < partStart[part + 1]; t++)
            for (int k = 0; k < 3; k++) {
                int v = faces[t][k];
                if (rep[v] >= 0) continue;
                int kx = (int)floorf(model[v][0] / PZ_CELL) + 64, ky = (int)floorf(model[v][1] / PZ_CELL) + 64, kz = (int)floorf(model[v][2] / PZ_CELL) + 64;
                int id = (kx << 16) | (ky << 8) | kz, c = 0;
                while (c < n && key[c] != id) c++;
                if (c == n) { key[n] = id; for (int q = 0; q < 7; q++) sum[n][q] = 0; n++; }
                rep[v] = c;
                for (int q = 0; q < 6; q++) sum[c][q] += model[v][q];
                sum[c][6] += 1;
            }
        for (int c = 0; c < n; c++) for (int q = 0; q < 6; q++) sum[c][q] /= sum[c][6];
        for (int s = 0; s < 3; s++) {
            float low = 9;
            for (int leg = 4; leg < 6; leg++) // stand the lowest foot on the pedestal
                for (int t = partStart[leg]; t < partStart[leg + 1]; t++) {
                    float o[3];
                    pzPosed(s, leg, model[faces[t][0]], o, 0);
                    if (o[1] < low) low = o[1];
                }
            for (int t = partStart[part]; t < partStart[part + 1]; t++) {
                int a = rep[faces[t][0]], b = rep[faces[t][1]], c = rep[faces[t][2]];
                if (a == b || b == c || a == c) continue; // squashed flat by the merging
                int id[3] = {a, b, c};
                for (int k = 0; k < 3; k++) {
                    float p[3], nn[3], wp[3], wn[3];
                    pzPosed(s, part, sum[id[k]], p, 0);
                    pzPosed(s, part, sum[id[k]] + 3, nn, 1);
                    pzToWorld(&places[s], low, p, wp, 0);
                    pzToWorld(&places[s], 0, nn, wn, 1);
                    pzStoneV(wp, wn);
                }
            }
            if (part == 5) { // joints
                const float link[5][2][4] = { // {part, x, y, z} to {part, x, y, z}
                    {{1, 0, 1.55f, -0.1f}, {0, 0, 2.10f, -0.1f}},
                    {{1, -0.22f, 1.48f, -0.1f}, {2, -0.62f, 1.55f, -0.1f}},
                    {{1, 0.22f, 1.48f, -0.1f}, {3, 0.62f, 1.55f, -0.1f}},
                    {{1, -0.18f, 0.98f, -0.1f}, {4, -0.27f, 0.45f, -0.1f}},
                    {{1, 0.18f, 0.98f, -0.1f}, {5, 0.27f, 0.45f, -0.1f}}};
                for (int j = 0; j < 5; j++) {
                    float a[3], b[3];
                    pzPosed(s, (int)link[j][0][0], &link[j][0][1], a, 0);
                    pzPosed(s, (int)link[j][1][0], &link[j][1][1], b, 0);
                    pzLink(&places[s], low, a, b, (j == 1 || j == 2) ? 0.11f : 0.14f);
                }
            }
        }
    }
    free(rep); free(key); free(sum);
}

// ---- The moving water: a thick curtain pouring off the top bowl (it hides the middle of the fountain),
// the pool below with its ripples, and the white foam where the two meet ----
static void pzWV(Vertex **o, float a, float r, float y, float cr, float cg, float cb)
{
    Vertex v = {{PZ_X + cosf(a) * r * PZ_K, plazaY + y * PZ_K, PZ_Z + sinf(a) * r * PZ_K}, {clamp01(cr), clamp01(cg), clamp01(cb)}};
    *(*o)++ = v;
}
static void pzCurtainPoint(Vertex **o, int i, int j, float t)
{
    int w = i % PZ_SEG;
    float a = 2 * (float)M_PI * w / PZ_SEG, d = j / (float)PZ_ROWS; // d: 0 at the lip, 1 in the pool
    float flow = d * 7.0f - t * 5.0f;
    float streak = sinf(flow + w * 2.39f) * 0.5f + sinf(flow * 1.7f + w * 5.1f) * 0.5f;
    float bulge = 0.07f * sinf(a * 16.0f) + 0.05f * sinf(flow + w * 1.3f) * d;
    float r = 2.74f + 0.92f * sqrtf(d) + bulge;
    float y = 2.70f - 2.07f * d * d;
    float white = clamp01(streak) * 0.55f + clamp01(d - 0.72f) * 2.6f + (j == 0 ? 0.55f : 0);
    float shade = 0.90f + 0.16f * sinf(a * 16.0f + 1.2f) + 0.10f * clamp01(-cosf(a - 2.2f));
    pzWV(o, a, r, y, mix(0.36f * shade, 1.0f, white), mix(0.80f * shade, 1.0f, white), mix(0.99f * shade, 1.0f, white));
}
static void pzPoolPoint(Vertex **o, int i, int j, float t)
{
    float a = 2 * (float)M_PI * (i % PZ_SEG) / PZ_SEG;
    float r = mix(3.3f, 4.22f, j / (float)PZ_POOL_RINGS);
    float w = sinf(r * 9.0f - t * 4.0f + sinf(a * 5.0f)) * 0.5f + 0.5f;
    float foam = clamp01(1.0f - (r - 3.62f) / 0.35f);
    pzWV(o, a, r, 0.62f + 0.025f * w, mix(0.14f + 0.22f * w * w, 0.97f, foam), mix(0.64f + 0.24f * w * w, 1.0f, foam), mix(0.93f + 0.06f * w, 1.0f, foam));
}
static void plazaWater(float t, float camx, float camz)
{
    if (!pzNear(camx, camz, PZ_X, PZ_Z, 55.0f)) return; // too far away to see it move
    Vertex *o = vbo + plazaWaterStart;
    const int q[6][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 1}};
    for (int i = 0; i < PZ_SEG; i++) {
        for (int j = 0; j < PZ_ROWS; j++)
            for (int n = 0; n < 6; n++) pzCurtainPoint(&o, i + q[n][0], j + q[n][1], t);
        for (int j = 0; j < PZ_POOL_RINGS; j++)
            for (int n = 0; n < 6; n++) pzPoolPoint(&o, i + q[n][0], j + q[n][1], t);
        for (int side = 0; side < 2; side++) // a rolling bank of foam at the foot of the curtain
            for (int n = 0; n < 6; n++) {
                int k = (i + q[n][0]) % PZ_SEG, e = q[n][1] ^ side;
                float a = 2 * (float)M_PI * k / PZ_SEG;
                float hump = 0.20f + 0.10f * sinf(k * 2.1f + t * 6.0f) + 0.05f * sinf(k * 4.7f - t * 8.0f);
                float r = e == 0 ? 3.66f : (side ? 3.40f : 4.00f);
                pzWV(&o, a, r, 0.64f + (e == 0 ? hump : 0), e ? 0.80f : 1.0f, e ? 0.95f : 1.0f, 1.0f);
            }
    }
    GSPGPU_FlushDataCache(vbo + plazaWaterStart, PZ_WATER_VERTS * sizeof(Vertex));
}

// ---- the hedge wall, the round entrance arch and the round bushes around the court ----
// Everything leafy is made of many small bumpy "puffs" with little leaves sticking out, so it looks fluffy.
static int pzPass; // while building the slices: 0 = both, 1 = only the clumps, 2 = only the little leaves
static void pzLeaf(float nx, float ny, float nz, int seed, const float *c, float *o)
{
    float k = 0.82f + 0.30f * bhash(seed); // every leafy piece is a little lighter or darker
    float l = sqrtf(nx * nx + ny * ny + nz * nz);
    if (l < 1e-5f) l = 1;
    float d = clamp01((-0.45f * nx + 0.70f * ny + 0.55f * nz) / l), up = clamp01(0.5f + 0.5f * ny / l);
    k *= 0.66f + 0.42f * d;
    o[0] = clamp01(c[0] * k + 0.16f * up * up * d); // soft yellow-green sunlight on top, no plastic shine
    o[1] = clamp01(c[1] * k + 0.16f * up * up * d);
    o[2] = clamp01(c[2] * k + 0.02f * up);
}

static void pzNorm(float *v)
{
    float l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (l < 1e-5f) { v[0] = 0; v[1] = 1; v[2] = 0; return; }
    v[0] /= l; v[1] /= l; v[2] /= l;
}

// One clump of foliage: a lumpy 20-sided ball. "out" is the way it faces on the bush, used for the light
static void pzPuff(const float *p, float rad, const float *out, const float *c, int seed)
{
    if (pzPass == 2) return;
    static const float iv[12][3] = {
        {-0.526f, 0.851f, 0}, {0.526f, 0.851f, 0}, {-0.526f, -0.851f, 0}, {0.526f, -0.851f, 0},
        {0, -0.526f, 0.851f}, {0, 0.526f, 0.851f}, {0, -0.526f, -0.851f}, {0, 0.526f, -0.851f},
        {0.851f, 0, -0.526f}, {0.851f, 0, 0.526f}, {-0.851f, 0, -0.526f}, {-0.851f, 0, 0.526f}};
    static const unsigned char f[20][3] = {
        {0, 11, 5}, {0, 5, 1}, {0, 1, 7}, {0, 7, 10}, {0, 10, 11}, {1, 5, 9}, {5, 11, 4}, {11, 10, 2}, {10, 7, 6}, {7, 1, 8},
        {3, 9, 4}, {3, 4, 2}, {3, 2, 6}, {3, 6, 8}, {3, 8, 9}, {4, 9, 5}, {2, 4, 11}, {6, 2, 10}, {8, 6, 7}, {9, 8, 1}};
    float v[12][3], col[12][3];
    float ca = cosf(seed * 2.3f), sa = sinf(seed * 2.3f); // every clump is turned differently
    for (int i = 0; i < 12; i++) {
        float n[3] = {iv[i][0] * ca - iv[i][2] * sa, iv[i][1], iv[i][0] * sa + iv[i][2] * ca};
        float bump = 0.80f + 0.42f * bhash(seed * 13 + i);
        for (int k = 0; k < 3; k++) v[i][k] = p[k] + n[k] * rad * bump;
        float ln[3] = {n[0] * 0.40f + out[0] * 0.80f, n[1] * 0.40f + out[1] * 0.80f, n[2] * 0.40f + out[2] * 0.80f};
        pzLeaf(ln[0], ln[1], ln[2], seed * 31 + i, c, col[i]);
        if (bump < 0.95f) for (int k = 0; k < 3; k++) col[i][k] *= 0.86f; // the dips are shadier
    }
    for (int t = 0; t < 20; t++)
        for (int k = 0; k < 3; k++) { int i = f[t][k]; addT(v[i][0], v[i][1], v[i][2], col[i][0], col[i][1], col[i][2]); }
}

// A small pointed leaf poking out of a clump (these make the fuzzy edge)
static void pzSprig(const float *p, float rad, const float *out, const float *c, int seed, float size)
{
    if (pzPass == 1) return;
    float n[3] = {out[0] + (bhash(seed) - 0.5f) * 1.9f, out[1] + (bhash(seed + 1) - 0.35f) * 1.7f, out[2] + (bhash(seed + 2) - 0.5f) * 1.9f};
    pzNorm(n);
    float ref[3] = {bhash(seed + 3) - 0.5f, bhash(seed + 4) - 0.5f, bhash(seed + 5) - 0.5f};
    float s[3] = {n[1] * ref[2] - n[2] * ref[1], n[2] * ref[0] - n[0] * ref[2], n[0] * ref[1] - n[1] * ref[0]};
    pzNorm(s);
    float tip[3], l[3], r[3], col[3];
    for (int k = 0; k < 3; k++) {
        float base = p[k] + n[k] * rad * 0.74f;
        tip[k] = base + n[k] * size * 1.15f;
        l[k] = base + s[k] * size * 0.48f;
        r[k] = base - s[k] * size * 0.48f;
    }
    pzLeaf(out[0] * 0.7f + n[0] * 0.6f, out[1] * 0.7f + n[1] * 0.6f + 0.25f, out[2] * 0.7f + n[2] * 0.6f, seed + 6, c, col);
    addT(l[0], l[1], l[2], col[0] * 0.95f, col[1] * 0.95f, col[2] * 0.95f);
    addT(tip[0], tip[1], tip[2], col[0] * 1.24f, col[1] * 1.20f, col[2] * 1.15f);
    addT(r[0], r[1], r[2], col[0] * 0.95f, col[1] * 0.95f, col[2] * 0.95f);
}

// A flower with five round petals and a yellow middle, lying on the leaves and facing "out"
static void pzFlower(const float *p, const float *out, float size, int kind)
{
    if (pzPass == 2) return;
    static const float fc[3][3] = {{1.0f, 0.52f, 0.76f}, {1.0f, 0.97f, 1.0f}, {0.72f, 0.62f, 1.0f}};
    float n[3] = {out[0], out[1], out[2]};
    pzNorm(n);
    float ref[3] = {0, fabsf(n[1]) < 0.9f ? 1.0f : 0, fabsf(n[1]) < 0.9f ? 0 : 1.0f};
    float u[3] = {n[1] * ref[2] - n[2] * ref[1], n[2] * ref[0] - n[0] * ref[2], n[0] * ref[1] - n[1] * ref[0]};
    pzNorm(u);
    float w[3] = {n[1] * u[2] - n[2] * u[1], n[2] * u[0] - n[0] * u[2], n[0] * u[1] - n[1] * u[0]};
#define PZF(a, d, h, cr, cg, cb) addT(p[0] + (u[0] * cosf(a) + w[0] * sinf(a)) * (d) + n[0] * (h), \
                                      p[1] + (u[1] * cosf(a) + w[1] * sinf(a)) * (d) + n[1] * (h), \
                                      p[2] + (u[2] * cosf(a) + w[2] * sinf(a)) * (d) + n[2] * (h), cr, cg, cb)
    const float *c = fc[kind % 3];
    for (int i = 0; i < 5; i++) {
        float a = i * 2.0f * (float)M_PI / 5;
        PZF(0, 0, 0, c[0] * 0.85f, c[1] * 0.80f, c[2] * 0.88f);
        PZF(a - 0.62f, size * 0.80f, size * 0.18f, c[0], c[1], c[2]);
        PZF(a, size * 1.10f, size * 0.22f, c[0], c[1], c[2]);
        PZF(0, 0, 0, c[0] * 0.85f, c[1] * 0.80f, c[2] * 0.88f);
        PZF(a, size * 1.10f, size * 0.22f, c[0], c[1], c[2]);
        PZF(a + 0.62f, size * 0.80f, size * 0.18f, c[0], c[1], c[2]);
    }
    for (int i = 0; i < 5; i++) {
        float a = i * 2.0f * (float)M_PI / 5, b = (i + 1) * 2.0f * (float)M_PI / 5;
        PZF(0, 0, size * 0.45f, 1.0f, 0.93f, 0.35f);
        PZF(a, size * 0.38f, size * 0.24f, 0.98f, 0.74f, 0.08f);
        PZF(b, size * 0.38f, size * 0.24f, 0.98f, 0.74f, 0.08f);
    }
#undef PZF
}

// The pieces of the hedge wall between index first and last (the entrance is left open)
static void pzHedge(int first, int last)
{
    static const float prof[6][2] = {{-0.52f, -0.3f}, {-0.52f, 0.9f}, {-0.25f, 1.35f},
                                     {0.25f, 1.35f}, {0.52f, 0.9f}, {0.52f, -0.3f}}; // the dark inside
    static const float lump[4][3] = {{-0.48f, 0.38f, 0.60f}, {-0.30f, 1.20f, 0.58f}, {0.30f, 1.20f, 0.58f}, {0.48f, 0.38f, 0.60f}}; // out, up, size
    const float D[3] = {0.16f, 0.46f, 0.11f}, G[3] = {0.26f, 0.63f, 0.15f};
    int gate = (int)(PZ_GATE_A / (2.0f * (float)M_PI / PZ_HEDGE_N) + 0.5f);
    for (int i = first; i < last; i++) {
        if (i == gate - 1 || i == gate) continue; // the opening for the entrance
        float a0 = 2.0f * (float)M_PI * i / PZ_HEDGE_N, a1 = 2.0f * (float)M_PI * (i + 1) / PZ_HEDGE_N, am = (a0 + a1) * 0.5f;
        for (int s = 0; s < 5 && pzPass != 2; s++) {
            float dd = prof[s + 1][0] - prof[s][0], dy = prof[s + 1][1] - prof[s][1], col[3];
            pzLeaf(-dy * cosf(am), dd, -dy * sinf(am), i * 16 + s, D, col);
            float r0 = PZ_HEDGE_R + prof[s][0], y0 = prof[s][1], r1 = PZ_HEDGE_R + prof[s + 1][0], y1 = prof[s + 1][1];
            addT(cosf(a0) * r0, y0, sinf(a0) * r0, col[0], col[1], col[2]);
            addT(cosf(a1) * r0, y0, sinf(a1) * r0, col[0], col[1], col[2]);
            addT(cosf(a1) * r1, y1, sinf(a1) * r1, col[0], col[1], col[2]);
            addT(cosf(a0) * r0, y0, sinf(a0) * r0, col[0], col[1], col[2]);
            addT(cosf(a1) * r1, y1, sinf(a1) * r1, col[0], col[1], col[2]);
            addT(cosf(a0) * r1, y1, sinf(a0) * r1, col[0], col[1], col[2]);
        }
        for (int h = 0; h < 2; h++)
            for (int j = 0; j < 4; j++) {
                int seed = 1000 + i * 8 + h * 4 + j;
                float a = mix(a0, a1, 0.25f + 0.5f * h + (j & 1 ? 0.12f : -0.12f)) + (bhash(seed) - 0.5f) * 0.02f;
                float r = PZ_HEDGE_R + lump[j][0] + (bhash(seed + 50) - 0.5f) * 0.14f;
                float p[3] = {cosf(a) * r, lump[j][1] + (bhash(seed + 90) - 0.5f) * 0.22f, sinf(a) * r};
                float side = lump[j][0] < 0 ? -1.0f : 1.0f, top = lump[j][1] > 1.0f ? 0.85f : 0.25f;
                float o[3] = {cosf(a) * side * (1.0f - top * 0.6f), top, sinf(a) * side * (1.0f - top * 0.6f)};
                pzNorm(o);
                pzPuff(p, lump[j][2], o, G, seed);
                for (int m = 0; m < 7; m++) pzSprig(p, lump[j][2], o, G, seed * 29 + m * 7, 0.25f);
                if (bhash(seed + 777) > 0.93f) { // a few little flowers here and there
                    float q[3] = {p[0] + o[0] * 0.66f, p[1] + o[1] * 0.66f, p[2] + o[2] * 0.66f};
                    pzFlower(q, o, 0.15f, seed);
                }
            }
    }
}

// one point (and its outward direction) on the thick hedge arch, in the entrance's own frame
static void pzArchPt(const float *P, const float *N, float th, float *pos, float *nrm)
{
    const float a = 0.50f, b = 0.85f; // half thickness across the arch, half depth through it
    float cA = cosf(PZ_GATE_A), sA = sinf(PZ_GATE_A);
    float u = P[0] + N[0] * a * cosf(th), y = P[1] + N[1] * a * cosf(th), o = b * sinf(th), R = PZ_HEDGE_R + o;
    pos[0] = cA * R - sA * u; pos[1] = y; pos[2] = sA * R + cA * u;
    float nu = N[0] * cosf(th) / a, ny = N[1] * cosf(th) / a, no = sinf(th) / b;
    nrm[0] = cA * no - sA * nu; nrm[1] = ny; nrm[2] = sA * no + cA * nu;
}

static void pzArch(void)
{
    const float D[3] = {0.12f, 0.38f, 0.09f}, G[3] = {0.24f, 0.61f, 0.15f};
    enum { NP = 17, NS = 8 };
    float P[NP][2], N[NP][2];
    int n = 0;
    P[n][0] = -PZ_ARCH_R; P[n++][1] = -0.4f;      // left post
    P[n][0] = -PZ_ARCH_R; P[n++][1] = 0.8f;
    for (int k = 0; k <= 12; k++) {               // the round top
        float t = (float)M_PI * (1.0f - k / 12.0f);
        P[n][0] = PZ_ARCH_R * cosf(t); P[n++][1] = 2.0f + PZ_ARCH_R * sinf(t);
    }
    P[n][0] = PZ_ARCH_R; P[n++][1] = 0.8f;        // right post
    P[n][0] = PZ_ARCH_R; P[n++][1] = -0.4f;
    for (int k = 0; k < NP; k++) {
        int k0 = k > 0 ? k - 1 : k, k1 = k < NP - 1 ? k + 1 : k;
        float tu = P[k1][0] - P[k0][0], ty2 = P[k1][1] - P[k0][1], l = sqrtf(tu * tu + ty2 * ty2);
        if (l < 1e-5f) l = 1;
        N[k][0] = -ty2 / l; N[k][1] = tu / l;
    }
    for (int k = 0; k < NP - 1; k++) // a slim dark core, so you cannot see through the leaves
        for (int j = 0; j < NS; j++) {
            const int q[6][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 1}};
            for (int m = 0; m < 6; m++) {
                int kk = k + q[m][0], jj = j + q[m][1];
                float pos[3], nrm[3], mid[3], mn[3], col[3];
                pzArchPt(P[kk], N[kk], 2.0f * (float)M_PI * jj / NS, pos, nrm);
                pzArchPt(P[kk], N[kk], (float)M_PI * 0.5f, mid, mn);
                float cA = cosf(PZ_GATE_A), sA = sinf(PZ_GATE_A);
                mid[0] -= cA * 0.85f; mid[2] -= sA * 0.85f; // the middle line of the arch
                pzLeaf(nrm[0], nrm[1], nrm[2], k * 16 + j, D, col);
                addT(mix(mid[0], pos[0], 0.65f), mix(mid[1], pos[1], 0.65f), mix(mid[2], pos[2], 0.65f), col[0], col[1], col[2]);
            }
        }
    // clumps of leaves all the way along the arch
    int seed = 5000, ring = 0;
    for (int k = 0; k < NP - 1; k++) {
        float du = P[k + 1][0] - P[k][0], dy = P[k + 1][1] - P[k][1], len = sqrtf(du * du + dy * dy);
        int steps = 1 + (int)(len / 0.50f);
        for (int s = 0; s < steps; s++, ring++) {
            float t = (s + 0.5f) / steps;
            float Q[2] = {mix(P[k][0], P[k + 1][0], t), mix(P[k][1], P[k + 1][1], t)};
            float Nq[2] = {mix(N[k][0], N[k + 1][0], t), mix(N[k][1], N[k + 1][1], t)};
            for (int j = 0; j < 6; j++, seed++) {
                float th = 2.0f * (float)M_PI * (j + 0.5f * (ring & 1)) / 6;
                float pos[3], nrm[3], mid[3], mn[3];
                pzArchPt(Q, Nq, th, pos, nrm);
                pzArchPt(Q, Nq, (float)M_PI * 0.5f, mid, mn);
                mid[0] -= cosf(PZ_GATE_A) * 0.85f; mid[2] -= sinf(PZ_GATE_A) * 0.85f;
                float p[3];
                for (int i = 0; i < 3; i++) p[i] = mix(mid[i], pos[i], 0.74f);
                pzNorm(nrm);
                pzPuff(p, 0.34f + 0.07f * bhash(seed), nrm, G, seed);
                for (int m = 0; m < 6; m++) pzSprig(p, 0.36f, nrm, G, seed * 23 + m * 7, 0.21f);
                if (seed % 11 == 3) { // pink and white blossoms climbing over the entrance
                    float f[3] = {p[0] + nrm[0] * 0.43f, p[1] + nrm[1] * 0.43f, p[2] + nrm[2] * 0.43f};
                    pzFlower(f, nrm, 0.17f, seed / 11);
                }
            }
        }
    }
}

// a round bush: one big cloud of leaves with a smaller one on each side, sprinkled with flowers
// (cx, cz measured from the middle of the court)
static void pzCloud(const float *c, float rx, float ry, int n, float puff, int flowers, const float *G, int seed)
{
    const float D[3] = {0.13f, 0.40f, 0.09f};
    if (pzPass != 2) ball(c[0], c[1], c[2], rx * 0.68f, 5, 8, D[0], D[1], D[2]); // dark inside
    for (int i = 0; i < n; i++) { // clumps spread evenly over the top and sides
        int s = seed * 101 + i;
        float y = 1.0f - 1.65f * (i + 0.5f) / n, r = sqrtf(1.0f - y * y), a = i * 2.39996f + seed;
        float o[3] = {cosf(a) * r, y, sinf(a) * r};
        float reach = 0.78f + 0.16f * bhash(s);
        float p[3] = {c[0] + o[0] * rx * reach, c[1] + o[1] * ry * reach, c[2] + o[2] * rx * reach};
        float rad = puff * (0.85f + 0.32f * bhash(s + 40));
        pzPuff(p, rad, o, G, s);
        for (int m = 0; m < 9; m++) pzSprig(p, rad, o, G, s * 17 + m * 7, puff * 0.46f);
        if (flowers > 0 && i % (n / flowers) == 1 && y > -0.2f) {
            float q[3] = {p[0] + o[0] * rad * 1.12f, p[1] + o[1] * rad * 1.12f, p[2] + o[2] * rad * 1.12f};
            pzFlower(q, o, puff * 0.34f, seed + i);
        }
    }
}

static void pzRoundBush(float cx, float cz, float k, float tanA, int seed)
{
    float sx = tx, sy = ty, sz = tz;
    tx = PZ_X + cx; tz = PZ_Z + cz;
    float g = 0.92f + 0.16f * bhash(seed), tc = cosf(tanA), ts2 = sinf(tanA);
    const float G[3] = {0.27f * g, 0.65f * g, 0.15f * g};
    const float mid[3] = {0, 1.05f * k, 0};
    pzCloud(mid, 1.30f * k, 1.25f * k, 24, 0.52f * k, 6, G, seed);
    for (int m = -1; m <= 1; m += 2) {
        const float side[3] = {tc * 1.35f * k * m, 0.55f * k, ts2 * 1.35f * k * m};
        pzCloud(side, 0.80f * k, 0.75f * k, 10, 0.39f * k, 2, G, seed + 40 + m);
    }
    tx = sx; ty = sy; tz = sz;
}

static void pzEntranceBushes(void)
{
    float cA = cosf(PZ_GATE_A), sA = sinf(PZ_GATE_A);
    for (int m = -1; m <= 1; m += 2) { // one either side of the entrance
        float u = 3.7f * m;
        pzRoundBush(cA * (PZ_HEDGE_R + 0.2f) - sA * u, sA * (PZ_HEDGE_R + 0.2f) + cA * u, 0.8f, PZ_GATE_A + (float)M_PI * 0.5f, 20 + m);
    }
}

// The wall and the corner bushes are built in slices, so slices behind the camera are not drawn
static void pzHedgeSector(int s)
{
    pzHedge(s * PZ_HEDGE_N / PZ_SECTORS, (s + 1) * PZ_HEDGE_N / PZ_SECTORS);
    float am = (s + 0.5f) / PZ_SECTORS * 2.0f * (float)M_PI; // the corner bush in the middle of this slice
    pzRoundBush(cosf(am) * (PZ_HEDGE_R - 0.15f), sinf(am) * (PZ_HEDGE_R - 0.15f), 1.2f, am + (float)M_PI * 0.5f, s + 1);
}

// A stone path: only outside the plaza, from the arch out onto the grass, with a ground-hugging height
static float pzPathY(float wx, float wz, float lift)
{
    float dx = wx - PZ_X, dz = wz - PZ_Z;
    if (sqrtf(dx * dx + dz * dz) <= PZ_R) return plazaY + 0.07f * PZ_K + lift; // on the plaza floor
    return height(wx, wz) + 0.07f * PZ_K + lift;                              // out on the grass
}
static void pzPathQuad(float d0, float d1, float u0, float u1, float lift, const float *c)
{
    float cA = cosf(PZ_GATE_A), sA = sinf(PZ_GATE_A);
    const float dd[4] = {d0, d1, d1, d0}, uu[4] = {u0, u0, u1, u1};
    float p[4][3];
    for (int k = 0; k < 4; k++) {
        p[k][0] = PZ_X + cA * dd[k] - sA * uu[k]; p[k][2] = PZ_Z + sA * dd[k] + cA * uu[k];
        p[k][1] = pzPathY(p[k][0], p[k][2], lift);
    }
    const int t[6] = {0, 1, 2, 0, 2, 3};
    for (int n = 0; n < 6; n++) add(p[t[n]][0], p[t[n]][1], p[t[n]][2], c[0], c[1], c[2]);
}
static void pzStonePath(void)
{
    const float mortar[3] = {0.55f, 0.55f, 0.58f};
    const float len = 1.25f;
    int rows = (int)((PZ_PATH_END - PZ_PATH_START) / len);
    for (int r = 0; r < rows; r++) { // the joints between the stones, in one long strip under them (in short pieces so it follows the ground)
        float d0 = PZ_PATH_START + r * len;
        pzPathQuad(d0, d0 + len, -PZ_PATH_HW, PZ_PATH_HW, 0.03f, mortar);
    }
    for (int r = 0; r < rows; r++) {
        float d0 = PZ_PATH_START + r * len + 0.05f, d1 = PZ_PATH_START + (r + 1) * len - 0.05f;
        for (int k = 0; k < 3; k++) { // three flat stones in every row, each a slightly different grey-cream
            float sh = 0.84f + 0.22f * bhash(r * 7 + k + 300);
            const float c[3] = {0.80f * sh, 0.78f * sh, 0.72f * sh};
            float u0 = -PZ_PATH_HW + 0.05f + k * (2.0f * PZ_PATH_HW / 3), u1 = -PZ_PATH_HW - 0.05f + (k + 1) * (2.0f * PZ_PATH_HW / 3);
            pzPathQuad(d0, d1, u0, u1, 0.06f, c);
        }
    }
}

static void pzHedgeCourt(float baseY)
{
    tx = PZ_X; ty = baseY; tz = PZ_Z; ts = 1;
    pzArch();
    pzEntranceBushes();
    tx = 0; ty = 0; tz = 0; ts = 1;
    pzStonePath();
    tx = PZ_X; ty = baseY; tz = PZ_Z; ts = 1;
    for (int s = 0; s < PZ_SECTORS; s++) {
        pzSector[s] = count;
        pzPass = 1;
        pzHedgeSector(s);
        pzLeaves[s] = count;
        pzPass = 2;
        pzHedgeSector(s);
        pzPass = 0;
    }
    pzSector[PZ_SECTORS] = count;
    tx = 0; ty = 0; tz = 0; ts = 1;
}

// ---- Giant Bubble street lamps -----------------------------------------------
// A glassy glowing bubble: deep blue on top, pale glow underneath, a white shine at the top left
static void pzOrbPt(float cy, float cx, float rad, float a, float t)
{
    static const float deep[3] = {0.10f, 0.55f, 0.93f}, lite[3] = {0.86f, 1.0f, 1.0f};
    float n[3] = {sinf(a) * cosf(t), cosf(a), sinf(a) * sinf(t)}, c[3];
    float shine = powf(clamp01((-0.45f * n[0] + 0.71f * n[1] + 0.84f * n[2]) / 1.18f), 18.0f) * 1.1f;
    float k = clamp01(0.62f - 0.55f * n[1] + 0.25f * n[2]);
    for (int i = 0; i < 3; i++) c[i] = mix(deep[i], lite[i], k) + shine;
    addT(cx + n[0] * rad, cy + n[1] * rad, n[2] * rad, c[0], c[1], c[2]);
}
static void pzOrb(float cx, float cy, float rad, int rows, int cols)
{
    const int q[6][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 1}};
    for (int i = 0; i < rows; i++)
        for (int j = 0; j < cols; j++)
            for (int n = 0; n < 6; n++)
                pzOrbPt(cy, cx, rad, (float)M_PI * (i + q[n][0]) / rows, 2.0f * (float)M_PI * (j + q[n][1]) / cols);
}
// A smooth round part of the post, shaped by a list of (radius, height) points
static void pzTurned(const float (*p)[2], int n, int seg, const float *c)
{
    for (int s = 0; s < n - 1; s++)
        for (int i = 0; i < seg; i++) {
            float a[2] = {2.0f * (float)M_PI * i / seg, 2.0f * (float)M_PI * (i + 1) / seg}, col[2][3];
            float r0 = p[s][0], y0 = p[s][1], r1 = p[s + 1][0], y1 = p[s + 1][1];
            for (int k = 0; k < 2; k++) glossy(cosf(a[k]) * (y1 - y0), r0 - r1, sinf(a[k]) * (y1 - y0), c[0], c[1], c[2], col[k]);
            const int q[6][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 1}};
            for (int m = 0; m < 6; m++) {
                int k = q[m][0], e = q[m][1];
                float r = e ? r1 : r0;
                addT(cosf(a[k]) * r, e ? y1 : y0, sinf(a[k]) * r, col[k][0], col[k][1], col[k][2]);
            }
        }
}
static void pzLamp(void) // stands at tx, ty, tz
{
    const float W[3] = {0.90f, 0.94f, 0.98f}, S[3] = {0.72f, 0.80f, 0.88f}, B[3] = {0.12f, 0.52f, 0.95f};
    static const float foot[6][2] = {{0.46f, 0}, {0.46f, 0.12f}, {0.34f, 0.18f}, {0.30f, 0.42f}, {0.17f, 0.62f}, {0.14f, 0.72f}};
    static const float trim[3][2] = {{0.35f, 0.19f}, {0.37f, 0.27f}, {0.325f, 0.34f}};
    static const float post[2][2] = {{0.14f, 0.70f}, {0.10f, 3.45f}};
    static const float band[4][2] = {{0.12f, 1.92f}, {0.17f, 1.97f}, {0.17f, 2.04f}, {0.12f, 2.09f}};
    static const float neck[4][2] = {{0.12f, 3.36f}, {0.23f, 3.41f}, {0.23f, 3.49f}, {0.14f, 3.54f}};
    static const float cup[4][2] = {{0.12f, 3.45f}, {0.30f, 3.62f}, {0.48f, 3.80f}, {0.50f, 3.90f}};
    static const float cap[4][2] = {{0.34f, 5.08f}, {0.28f, 5.19f}, {0.12f, 5.25f}, {0, 5.27f}};
    pzTurned(foot, 6, 10, W);
    pzTurned(trim, 3, 10, B);
    pzTurned(post, 2, 8, W);
    pzTurned(band, 4, 8, B);
    pzTurned(neck, 4, 10, S);
    pzTurned(cup, 4, 12, W);
    int orb0 = count;
    pzOrb(0, 4.42f, 0.77f, 9, 14);    // the big bubble (it glows at night)
    if (lampOrbN < PZ_LAMPS) { lampOrbStart[lampOrbN++] = orb0; lampOrbCount = count - orb0; }
    pzTurned(cap, 4, 10, W);
    pzOrb(0.50f, 5.34f, 0.17f, 5, 8); // and a little one floating up from it
}

static void buildPlaza(void)
{
    const float W[3] = {0.90f, 0.94f, 0.98f}, B[3] = {0.15f, 0.58f, 0.97f};
    const float S[3] = {0.40f, 0.78f, 0.98f}, L[3] = {0.62f, 0.87f, 0.36f};
    plazaStart = count;
    lampOrbN = 0;
    tx = PZ_X; ty = plazaY; tz = PZ_Z; ts = 1;

    // the floor, from the fountain outwards
    const float fy = 0.07f;
    pzRing(4.4f, 4.9f, fy, 0.88f, 0.94f, 0.97f);
    pzRing(4.9f, 5.3f, fy, S[0], S[1], S[2]);
    pzRing(5.3f, 6.9f, fy, 0.86f, 0.91f, 0.95f);
    pzRing(6.9f, 7.25f, fy, L[0], L[1], L[2]);
    pzRing(7.25f, 12.0f, fy, 0.86f, 0.91f, 0.95f);
    pzRing(12.0f, 12.5f, fy, S[0], S[1], S[2]);
    pzRing(12.5f, 13.0f, fy, 0.89f, 0.93f, 0.97f);
    pzBand(13.1f, -0.05f, 13.0f, fy, W);
    for (int i = 0; i < 16; i++) { // spokes
        float a = 2 * (float)M_PI * (i + 0.25f) / 16, c = cosf(a), s = sinf(a), px = -s * 0.07f, pz = c * 0.07f;
        const float seg[2][2] = {{5.3f, 6.9f}, {7.25f, 12.0f}};
        for (int k = 0; k < 2; k++) {
            float r0 = seg[k][0], r1 = seg[k][1], y = fy + 0.025f;
            addT(c * r0 + px, y, s * r0 + pz, S[0], S[1], S[2]); addT(c * r1 + px, y, s * r1 + pz, S[0], S[1], S[2]); addT(c * r1 - px, y, s * r1 - pz, S[0], S[1], S[2]);
            addT(c * r0 + px, y, s * r0 + pz, S[0], S[1], S[2]); addT(c * r1 - px, y, s * r1 - pz, S[0], S[1], S[2]); addT(c * r0 - px, y, s * r0 - pz, S[0], S[1], S[2]);
        }
    }

    // the fountain: big basin, the stem (hidden behind the water) and the top bowl
    pzBand(4.5f, 0, 4.5f, 0.76f, W);
    pzBand(4.5f, 0.76f, 4.34f, 0.88f, W);
    pzBand(4.34f, 0.88f, 4.20f, 0.60f, W);
    pzRing(0, 3.3f, 0.60f, 0.20f, 0.66f, 0.94f);
    pzBand(1.4f, 0.6f, 0.9f, 1.6f, W);
    pzBand(0.9f, 1.6f, 2.55f, 2.35f, W);
    pzBand(2.55f, 2.35f, 2.74f, 2.52f, B);
    pzBand(2.74f, 2.52f, 2.72f, 2.68f, W);
    for (int k = 0; k < 4; k++) { // water brimming in the top bowl
        float w = (k & 1) ? 0.06f : 0;
        pzRing(2.72f * k / 4, 2.72f * (k + 1) / 4, 2.69f, 0.14f + 0.13f * k + w, 0.60f + 0.10f * k + w, 0.92f + 0.025f * k);
    }

    // three stone pedestals and statues
    const float bowl = 2.68f;
    pzPlinth(PZ_X, plazaY + bowl, PZ_Z - 0.42f, 1.65f, 0.72f);
    pzPlinth(PZ_X - 1.62f, plazaY + bowl, PZ_Z + 0.40f, 0.85f, 0.60f);
    pzPlinth(PZ_X + 1.62f, plazaY + bowl, PZ_Z + 0.40f, 0.85f, 0.60f);
    const PzPlace places[3] = {
        {{PZ_X, plazaY + bowl + 1.65f, PZ_Z - 0.42f}, 1.10f, 0.0f},            // middle: cheering
        {{PZ_X - 1.62f, plazaY + bowl + 0.85f, PZ_Z + 0.40f}, 0.96f, -0.25f},  // left: waving
        {{PZ_X + 1.62f, plazaY + bowl + 0.85f, PZ_Z + 0.40f}, 0.96f, 0.28f}};  // right: kick dance
    pzStatues(places);
    for (int i = plazaStart; i < count; i++) { // make the floor, fountain and statues bigger, all together
        vbo[i].pos[0] = PZ_X + (vbo[i].pos[0] - PZ_X) * PZ_K;
        vbo[i].pos[1] = plazaY + (vbo[i].pos[1] - plazaY) * PZ_K;
        vbo[i].pos[2] = PZ_Z + (vbo[i].pos[2] - PZ_Z) * PZ_K;
    }

    // wooden park benches (they face the fountain): plank seat, leaning plank back, wooden legs and arm rests
    {
        const float wd[4][3] = {{0.75f, 0.51f, 0.29f}, {0.71f, 0.48f, 0.26f}, {0.79f, 0.55f, 0.33f}, {0.70f, 0.45f, 0.26f}}; // light wood
        const float dk[3] = {0.54f, 0.34f, 0.19f};                                                                      // dark wood
        const float S0 = PZ_SEAT_TOP;
        const float part[][7] = { // along from/to, outwards from/to, height from/to, colour (0-3 light wood, 4 dark wood)
            {-1.35f, 1.35f, 0.220f, 0.375f, S0 - 0.08f, S0, 0},   // seat planks, back to front
            {-1.35f, 1.35f, 0.015f, 0.170f, S0 - 0.08f, S0, 1},
            {-1.35f, 1.35f, -0.190f, -0.035f, S0 - 0.08f, S0, 2},
            {-1.35f, 1.35f, -0.395f, -0.240f, S0 - 0.08f, S0, 3},
            {-1.35f, 1.35f, 0.40f, 0.48f, 1.12f, 1.31f, 1},      // back planks, each one leaning a bit further back
            {-1.35f, 1.35f, 0.45f, 0.53f, 1.39f, 1.58f, 2},
            {-1.35f, 1.35f, 0.50f, 0.58f, 1.66f, 1.85f, 3},
            {-1.25f, -1.11f, -0.38f, -0.24f, 0.0f, S0 - 0.08f, 4}, // left front leg
            {1.11f, 1.25f, -0.38f, -0.24f, 0.0f, S0 - 0.08f, 4},   // right front leg
            {-1.25f, -1.11f, 0.44f, 0.60f, 0.0f, 1.95f, 4},        // left back post (holds the back planks)
            {1.11f, 1.25f, 0.44f, 0.60f, 0.0f, 1.95f, 4},          // right back post
            {-1.25f, -1.11f, -0.40f, 0.48f, S0 - 0.20f, S0 - 0.08f, 4}, // left rail under the seat
            {1.11f, 1.25f, -0.40f, 0.48f, S0 - 0.20f, S0 - 0.08f, 4},   // right rail
            {-1.39f, -1.21f, -0.46f, 0.52f, 1.22f, 1.30f, 0},      // left arm rest
            {1.21f, 1.39f, -0.46f, 0.52f, 1.22f, 1.30f, 0},        // right arm rest
            {-1.35f, -1.25f, -0.41f, -0.33f, S0, 1.22f, 4},        // left arm rest post
            {1.25f, 1.35f, -0.41f, -0.33f, S0, 1.22f, 4},          // right arm rest post
            {-1.18f, 1.18f, -0.05f, 0.05f, 0.18f, 0.26f, 4}};      // bar between the legs
        const int nParts = sizeof(part) / sizeof(part[0]);
        for (int i = 0; i < 4; i++) {
            float bxw, bzw;
            pzSpot(i * 0.25f + 0.125f, PZ_BENCH_R, &bxw, &bzw);
            float a = (i * 0.25f + 0.125f) * 2 * (float)M_PI;
            float ox = cosf(a), oz = sinf(a), sx = -oz, sz = ox; // outwards, and along the bench
            tx = bxw; ty = plazaY + fy * PZ_K; tz = bzw;
            for (int p = 0; p < nParts; p++) {
                const float *d = part[p];
                int ci = (int)d[6];
                const float *c = ci < 4 ? wd[ci] : dk;
                float v[8][3];
                for (int k = 0; k < 8; k++) {
                    float al = d[(k & 1) ? 1 : 0], ou = d[(k & 2) ? 3 : 2];
                    v[k][0] = sx * al + ox * ou; v[k][1] = d[(k & 4) ? 5 : 4]; v[k][2] = sz * al + oz * ou;
                }
                const int f[6][4] = {{0, 1, 3, 2}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 3, 7, 5}};
                for (int q = 0; q < 6; q++) {
                    float sh = q == 1 ? 1.08f : q == 0 ? 0.62f : 0.76f + 0.07f * (q - 2);
                    const int tri[6] = {0, 1, 2, 0, 2, 3};
                    for (int n = 0; n < 6; n++) { const float *pv = v[f[q][tri[n]]]; addT(pv[0], pv[1], pv[2], c[0] * sh, c[1] * sh, c[2] * sh); }
                }
            }
        }
    }
    ty = plazaY + fy * PZ_K;
    for (int i = 0; i < 8; i++) { // bubble lamps
        pzSpot((i + 0.5f) / 8.0f, PZ_LAMP_R, &tx, &tz);
        pzLamp();
    }

    pzHedgeCourt(plazaY + fy * PZ_K);

    plazaWaterStart = count;
    for (int k = 0; k < PZ_WATER_VERTS; k++) add(0, 0, 0, 0, 0, 0); // filled in by plazaWater()
    plazaCount = count - plazaStart;
    plazaWater(0, PZ_X, PZ_Z);
}

// A triangle that always faces up (whatever order it was given in)
static void pathTri(const float *a, const float *b, const float *c, const float *ca, const float *cb, const float *cc)
{
    float ny = (b[2] - a[2]) * (c[0] - a[0]) - (b[0] - a[0]) * (c[2] - a[2]);
    if (ny < 0) { const float *t = b; b = c; c = t; t = cb; cb = cc; cc = t; }
    add(a[0], a[1], a[2], ca[0], ca[1], ca[2]);
    add(b[0], b[1], b[2], cb[0], cb[1], cb[2]);
    add(c[0], c[1], c[2], cc[0], cc[1], cc[2]);
}

// One slice across a path: five points from the left edge to the right edge, in the beach sand colour
static void pathSlice(int k, int i, float pos[5][3], float col[5][3])
{
    int n = pathSN[k];
    int a = i > 0 ? i - 1 : 0, b = i < n - 1 ? i + 1 : n - 1;
    float tx2 = pathS[k][b][0] - pathS[k][a][0], tz2 = pathS[k][b][1] - pathS[k][a][1];
    float tl = sqrtf(tx2 * tx2 + tz2 * tz2);
    if (tl < 0.0001f) { tx2 = 0; tz2 = 1; tl = 1; }
    float nx = -tz2 / tl, nz = tx2 / tl;
    static const float U[5] = {-1.0f, -0.55f, 0.0f, 0.55f, 1.0f};
    for (int c = 0; c < 5; c++) {
        float x = pathS[k][i][0] + nx * U[c] * PATH_HW, z = pathS[k][i][1] + nz * U[c] * PATH_HW;
        float au = fabsf(U[c]);
        pos[c][0] = x; pos[c][2] = z;
        pos[c][1] = groundMeshY(x, z) + (au > 0.9f ? 0.10f : 0.12f) + 0.012f * k; // sits on the ground as it is drawn
        if (onSand(x, z, 0.0f)) sandCol(x, z, 0.80f, col[c]);                      // on the beach it melts into the sand
        else sandCol(x, z, 0.80f + 0.20f * au * au * au, col[c]); // white in the middle, easing into the grass at the very edge
    }
}

// A glass bubble that is almost the same pale colour all over, so it can glow evenly at night
static void pathBubble(float cx, float cy, float cz, float rad, int rows, int cols)
{
    const int q[6][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 1}};
    for (int i = 0; i < rows; i++)
        for (int j = 0; j < cols; j++)
            for (int n = 0; n < 6; n++) {
                float a = (float)M_PI * (i + q[n][0]) / rows, t = 2.0f * (float)M_PI * (j + q[n][1]) / cols;
                float nx = sinf(a) * cosf(t), ny = cosf(a), nz = sinf(a) * sinf(t);
                float k = clamp01(0.5f + 0.5f * ny);
                float shine = powf(clamp01((-0.45f * nx + 0.71f * ny + 0.84f * nz) / 1.18f), 18.0f) * 0.6f;
                addT(cx + nx * rad, cy + ny * rad, cz + nz * rad, 0.80f + 0.20f * k + shine, 0.93f + 0.07f * k + shine, 1.0f);
            }
}

// ---- Frutiger Aero street lamp parts ----
// A glossy tinted glass orb (the same colour all over, so it can glow evenly at night)
static void pathOrb(float cx, float cy, float cz, float rad, int rows, int cols, float cr, float cg, float cb)
{
    const int q[6][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 1}};
    for (int i = 0; i < rows; i++)
        for (int j = 0; j < cols; j++)
            for (int n = 0; n < 6; n++) {
                float a = (float)M_PI * (i + q[n][0]) / rows, t = 2.0f * (float)M_PI * (j + q[n][1]) / cols;
                float nx = sinf(a) * cosf(t), ny = cosf(a), nz = sinf(a) * sinf(t);
                float k = clamp01(0.5f + 0.5f * ny);
                float shine = powf(clamp01((-0.45f * nx + 0.71f * ny + 0.84f * nz) / 1.18f), 18.0f) * 0.7f;
                addT(cx + nx * rad, cy + ny * rad, cz + nz * rad, cr * (0.70f + 0.30f * k) + shine, cg * (0.70f + 0.30f * k) + shine, cb * (0.70f + 0.30f * k) + shine);
            }
}

// A thin glowing ring (a squashed torus) tilted about the x axis and turned about the y axis: it orbits the orb like a Y2K Saturn ring
static void pathRing(float cx, float cy, float cz, float R, float rr, float tilt, float yaw, int segs, float cr, float cg, float cb)
{
    float ct = cosf(tilt), st = sinf(tilt), cyw = cosf(yaw), syw = sinf(yaw);
    for (int i = 0; i < segs; i++)
        for (int j = 0; j < 4; j++) {
            float a[2] = {2.0f * (float)M_PI * i / segs, 2.0f * (float)M_PI * (i + 1) / segs};
            float b[2] = {2.0f * (float)M_PI * j / 4 + 0.7854f, 2.0f * (float)M_PI * (j + 1) / 4 + 0.7854f};
            float p[4][3];
            for (int n = 0; n < 4; n++) {
                float aa = a[(n == 1 || n == 2) ? 1 : 0], bb = b[n >= 2 ? 1 : 0];
                float rad = R + rr * cosf(bb), ox = rad * cosf(aa), oy = rr * sinf(bb), oz = rad * sinf(aa);
                float y1 = oy * ct - oz * st, z1 = oy * st + oz * ct;
                p[n][0] = cx + ox * cyw + z1 * syw; p[n][1] = cy + y1; p[n][2] = cz - ox * syw + z1 * cyw;
            }
            float nm = (a[0] + a[1]) * 0.5f, nb = (b[0] + b[1]) * 0.5f;
            float nx = cosf(nb) * cosf(nm), ny = sinf(nb), nz = cosf(nb) * sinf(nm);
            float ny1 = ny * ct - nz * st, nz1 = ny * st + nz * ct;
            float col[3];
            glossy(nx * cyw + nz1 * syw, ny1, -nx * syw + nz1 * cyw, cr, cg, cb, col);
            addT(p[0][0], p[0][1], p[0][2], col[0], col[1], col[2]); addT(p[1][0], p[1][1], p[1][2], col[0], col[1], col[2]); addT(p[2][0], p[2][1], p[2][2], col[0], col[1], col[2]);
            addT(p[0][0], p[0][1], p[0][2], col[0], col[1], col[2]); addT(p[2][0], p[2][1], p[2][2], col[0], col[1], col[2]); addT(p[3][0], p[3][1], p[3][2], col[0], col[1], col[2]);
        }
}

// A curved glossy green leaf that grows up and outwards from the post (a gradient from deep green at the stem to fresh lime at the tip)
static void pathLeaf(float ang, float r0, float y0, float outR, float rise, float wid)
{
    const int N = 5;
    float ca = cosf(ang), sa = sinf(ang);
    float pl[N + 1][3], pr[N + 1][3], col[N + 1][3];
    for (int i = 0; i <= N; i++) {
        float t = (float)i / N, r = r0 + outR * powf(t, 1.4f), y = y0 + rise * (t - 0.25f * t * t);
        float w = wid * sinf((float)M_PI * (0.12f + 0.88f * t) * 0.92f); // narrow at the stem, widest in the middle, pointed at the tip
        if (i == N) w = 0;
        // along the leaf is the (ca, sa) direction; across it is (-sa, ca)
        pl[i][0] = ca * r - sa * w; pl[i][1] = y; pl[i][2] = sa * r + ca * w;
        pr[i][0] = ca * r + sa * w; pr[i][1] = y; pr[i][2] = sa * r - ca * w;
        col[i][0] = 0.22f + 0.40f * t; col[i][1] = 0.68f + 0.27f * t; col[i][2] = 0.22f + 0.28f * t;
    }
    for (int i = 0; i < N; i++) {
        addT(pl[i][0], pl[i][1], pl[i][2], col[i][0], col[i][1], col[i][2]);
        addT(pr[i][0], pr[i][1], pr[i][2], col[i][0], col[i][1], col[i][2]);
        addT(pr[i + 1][0], pr[i + 1][1], pr[i + 1][2], col[i + 1][0], col[i + 1][1], col[i + 1][2]);
        addT(pl[i][0], pl[i][1], pl[i][2], col[i][0], col[i][1], col[i][2]);
        addT(pr[i + 1][0], pr[i + 1][1], pr[i + 1][2], col[i + 1][0], col[i + 1][1], col[i + 1][2]);
        addT(pl[i + 1][0], pl[i + 1][1], pl[i + 1][2], col[i + 1][0], col[i + 1][1], col[i + 1][2]);
    }
}

static void buildPaths(void)
{
    pathStart = count;
    tx = 0; ty = 0; tz = 0; ts = 1;
    for (int k = 0; k < PATH_N; k++) {
        float pp[5][3], pc[5][3], qp[5][3], qc[5][3];
        pathSlice(k, 0, pp, pc);
        for (int i = 0; i < pathSN[k] - 1; i++) {
            pathSlice(k, i + 1, qp, qc);
            for (int c = 0; c < 4; c++) {
                pathTri(pp[c], qp[c], qp[c + 1], pc[c], qc[c], qc[c + 1]);
                pathTri(pp[c], qp[c + 1], pp[c + 1], pc[c], qc[c + 1], pc[c + 1]);
            }
            memcpy(pp, qp, sizeof(pp)); memcpy(pc, qc, sizeof(pc));
        }
    }
    // Street lamps along the paths, on alternate sides
    pathLampN = 0;
    for (int k = 0; k < PATH_N && pathLampN < PATH_LAMPS; k++) {
        float acc = 0, next = 5.0f;
        int side = (k & 1) ? 1 : -1;
        for (int i = 1; i < pathSN[k] - 1 && pathLampN < PATH_LAMPS; i++) {
            float dx = pathS[k][i][0] - pathS[k][i - 1][0], dz = pathS[k][i][1] - pathS[k][i - 1][1];
            acc += sqrtf(dx * dx + dz * dz);
            if (acc < next) continue;
            next = acc + 11.0f;
            float tx2 = pathS[k][i + 1][0] - pathS[k][i - 1][0], tz2 = pathS[k][i + 1][1] - pathS[k][i - 1][1];
            float tl = sqrtf(tx2 * tx2 + tz2 * tz2);
            if (tl < 0.0001f) continue;
            float lx = pathS[k][i][0] - tz2 / tl * side * (PATH_HW + 1.3f), lz = pathS[k][i][1] + tx2 / tl * side * (PATH_HW + 1.3f);
            side = -side;
            int ok = 1;
            for (int j = 0; j < pathLampN; j++) if (pzNear(lx, lz, pathLampX[j], pathLampZ[j], 5.0f)) ok = 0;
            if (pathNear(lx, lz, PATH_HW + 0.8f) || onSand(lx, lz, 2.0f)) ok = 0; // (only on grass: no sand under or right next to a lamp)
            if (!ok) continue;
            pathLampX[pathLampN] = lx; pathLampZ[pathLampN] = lz; pathLampN++;
        }
    }
    // No street lamp in front of the house: take out the one standing on the grass across from the house door
    {
        int kept = 0;
        for (int i = 0; i < pathLampN; i++) {
            if (pathLampX[i] > HX - 2.0f && pathLampX[i] < HX + 6.0f && pathLampZ[i] > -14.0f && pathLampZ[i] < -6.0f) continue;
            pathLampX[kept] = pathLampX[i]; pathLampZ[kept] = pathLampZ[i]; kept++;
        }
        pathLampN = kept;
    }
    // Frutiger Aero street lamp: glossy pearl post on an aqua base, fresh green leaves, and a glass orb with a floating ring and bubbles
    const float PW[3] = {0.95f, 0.98f, 1.0f}, AQ[3] = {0.10f, 0.72f, 0.98f}, GR[3] = {0.40f, 0.86f, 0.25f};
    for (int i = 0; i < pathLampN; i++) {
        tx = pathLampX[i]; ty = height(pathLampX[i], pathLampZ[i]); tz = pathLampZ[i]; ts = 1;
        tube(0, 0.00f, 0.16f, 0, 0.30f, 0.24f, 10, AQ[0], AQ[1], AQ[2]);  // aqua glass base (small, nothing white on the ground)
        tube(0, 0.16f, 0.45f, 0, 0.24f, 0.12f, 10, AQ[0], AQ[1], AQ[2]);  // it curves up into the post
        tube(0, 0.45f, 5.00f, 0, 0.11f, 0.07f, 8, PW[0], PW[1], PW[2]);   // glossy pearl post
        tube(0, 1.25f, 1.50f, 0, 0.13f, 0.13f, 8, AQ[0], AQ[1], AQ[2]);   // aqua band
        tube(0, 3.00f, 3.14f, 0, 0.12f, 0.12f, 8, GR[0], GR[1], GR[2]);   // fresh green band
        tube(0, 4.95f, 5.15f, 0, 0.07f, 0.20f, 8, AQ[0], AQ[1], AQ[2]);   // aqua cup that opens like a flower
        for (int l = 0; l < 4; l++) pathLeaf(1.5708f * l + 0.4f, 0.10f, 4.55f, 0.50f, 1.15f, 0.20f); // four leaves round the post
        pathBubStart[i] = count;                                           // (from here on it glows at night)
        pathOrb(0.00f, 5.55f, 0.00f, 0.34f, 5, 8, 0.45f, 0.90f, 1.0f);     // small aqua glass orb
        pathRing(0.00f, 5.55f, 0.00f, 0.56f, 0.03f, 0.40f, 0.0f, 12, 0.85f, 0.98f, 1.0f); // thin glass ring floating round it
        pathOrb(0.62f, 6.05f, 0.18f, 0.10f, 4, 6, 0.70f, 0.95f, 1.0f);     // three tiny floating bubbles
        pathOrb(-0.50f, 6.35f, -0.10f, 0.075f, 4, 6, 0.70f, 0.95f, 1.0f);
        pathOrb(0.14f, 6.70f, 0.30f, 0.06f, 4, 6, 0.70f, 0.95f, 1.0f);
        pathLampTopY[i] = 5.55f;
    }
    pathBubCount = pathLampN ? (count - pathBubStart[pathLampN - 1]) : 0; // (the orb, rings and star of one lamp)
    // Night glow: a big soft pale ball round each lamp's bubbles, and a pool of light on the ground (drawn see-through)
    pathHaloStart = count;
    for (int i = 0; i < pathLampN; i++) {
        tx = pathLampX[i]; ty = height(pathLampX[i], pathLampZ[i]); tz = pathLampZ[i]; ts = 1;
        pathBubble(0, 5.70f, 0, 0.95f, 5, 8);
    }
    pathHaloCount = count - pathHaloStart;
    pathDiscStart = count; pathDiscCount = 0; // (no pool of light on the ground any more: nothing white under the lamps)
    // The bench by the end of the paths, big and Frutiger Aero: pearl white frame, aqua glass seat and backrest, glass orbs on the back posts, green leaves at the ends.
    // It is about 4.4 long and its seat is 1.0 high (the character is about 2.9 tall). Its back is towards the mall, its seat faces the paths.
    {
        const float SKY[3] = {0.55f, 0.88f, 1.0f};
        tx = BENCH2_X; ty = height(BENCH2_X, BENCH2_Z); tz = BENCH2_Z; ts = 1;
        for (int sx = -1; sx <= 1; sx += 2)
            for (int sz = -1; sz <= 1; sz += 2)
                tube(sx * 1.75f, -0.20f, 0.88f, sz * 0.55f, 0.09f, 0.07f, 8, PW[0], PW[1], PW[2]);         // four pearl legs (they go a little under the grass so the hills never lift the bench)
        box(-1.85f, 0.28f, -0.62f, 1.85f, 0.38f, -0.48f, AQ[0], AQ[1], AQ[2]);                           // aqua rails between the legs
        box(-1.85f, 0.28f, 0.48f, 1.85f, 0.38f, 0.62f, AQ[0], AQ[1], AQ[2]);
        box(-2.20f, 0.88f, -0.80f, 2.20f, 1.00f, -0.04f, AQ[0], AQ[1], AQ[2]);                           // seat: two aqua glass slats ...
        box(-2.20f, 0.88f, 0.06f, 2.20f, 1.00f, 0.80f, AQ[0], AQ[1], AQ[2]);
        box(-2.20f, 0.88f, -0.04f, 2.20f, 0.98f, 0.06f, PW[0], PW[1], PW[2]);                            // ... with a pearl strip between them
        for (int sx = -1; sx <= 1; sx += 2) {
            tube(sx * 2.05f, 0.90f, 2.30f, -0.78f, 0.09f, 0.09f, 8, PW[0], PW[1], PW[2]);                // back posts
            tube(sx * 2.20f, 0.90f, 1.55f, 0.72f, 0.07f, 0.07f, 8, PW[0], PW[1], PW[2]);                 // front arm posts
            box(sx * 2.20f - 0.10f, 1.55f, -0.85f, sx * 2.20f + 0.10f, 1.65f, 0.80f, PW[0], PW[1], PW[2]); // armrests
            pathOrb(sx * 2.05f, 2.46f, -0.78f, 0.14f, 4, 6, 0.45f, 0.90f, 1.0f);                         // little glass orb on each back post
        }
        box(-2.05f, 1.35f, -0.86f, 2.05f, 2.05f, -0.76f, SKY[0], SKY[1], SKY[2]);                        // the glass backrest ...
        box(-2.05f, 1.25f, -0.88f, 2.05f, 1.35f, -0.74f, PW[0], PW[1], PW[2]);                           // ... with a pearl rail under it
        box(-2.15f, 2.05f, -0.90f, 2.15f, 2.20f, -0.72f, PW[0], PW[1], PW[2]);                           // ... and one over it
        for (int sx = -1; sx <= 1; sx += 2) {                                                            // a pair of small green leaves growing at each end
            tx = BENCH2_X + sx * 2.45f; tz = BENCH2_Z + 0.95f;
            pathLeaf(sx > 0 ? 0.35f : 2.79f, 0.05f, 0.10f, 0.55f, 0.55f, 0.15f);
            pathLeaf(sx > 0 ? -0.5f : 3.64f, 0.05f, 0.10f, 0.50f, 0.50f, 0.14f);
        }
    }
    tx = 0; ty = 0; tz = 0; ts = 1;
    pathCount = count - pathStart;
}

// ---- The skyline: a far-away city of blue glass towers, standing all the way round the map ----
// Like the Frutiger Aero picture: shiny blue glass skyscrapers (slabs, stepped towers, a spire tower, a white tower
// with blue windows and a twin tower), grouped into districts with a few tall ones in the middle of each group.
// Close ones have real window grids: dark frame, glass panes that reflect the sky (every pane a little different).
// At night the panes go dark and a part of the windows light up warm, with a red light on the roof.
// They are made from simple boxes, so a whole city costs very little to draw. They are never placed on the land:
// the ring is far outside the walking area and moves with you a little, so you only ever see them in the distance.
#define SKY_N1 32                      // buildings in the nearer ring
#define SKY_N2 20                      // buildings in the farther ring (drawn only when Low graphics is off)
#define SKY_NB (SKY_N1 + SKY_N2)
#define SKY_TYPES 6                    // kinds of tower (each one has its own blues)
#define SKY_FOLLOW 0.90f               // how much the ring follows you (1 = like the sky, less = a little parallax)
#define SKY_CX 0.0f                    // middle of the map, the ring is centred on it
#define SKY_CZ (-47.0f)
typedef struct { int start, count, gStart, gCount; } SkyMesh; // a tower: solid triangles, then glass ones
typedef struct { float x, z, yaw, sx, sy, sz, r; unsigned char mesh; } SkyBld; // x, z: offset from the ring's middle
static SkyMesh skyMesh[SKY_TYPES * 2]; // the six towers nearer (clearer, with window grids), then the six farther (hazier)
static SkyMesh skyLit[SKY_TYPES];      // the lit windows of each tower (start, count): drawn only at night
static SkyBld skyB[SKY_NB];
static int skyN, skyStartV, skyCountV;

typedef struct { float dr, dg, db, lr, lg, lb; } SkyPal; // glass colour at the bottom of a tower and at the top
static const SkyPal skyPal[SKY_TYPES] = {
    {0.05f, 0.22f, 0.60f, 0.30f, 0.62f, 0.96f},   // 0 deep blue slab
    {0.10f, 0.36f, 0.80f, 0.50f, 0.80f, 0.99f},   // 1 bright blue, one step
    {0.22f, 0.52f, 0.90f, 0.72f, 0.92f, 1.00f},   // 2 light sky-blue, stepped
    {0.04f, 0.28f, 0.68f, 0.34f, 0.70f, 0.98f},   // 3 blue with a spire
    {0.30f, 0.58f, 0.92f, 0.70f, 0.90f, 1.00f},   // 4 white tower, blue windows
    {0.08f, 0.32f, 0.74f, 0.42f, 0.76f, 0.98f}    // 5 twin towers
};

// the colour of the sky behind a building, for a point h units above the ground (the sky is a gradient, see skyPoint)
static void skyBehind(float h, float *c)
{
    float wy = 2.4f + (h - 2.4f) * 0.45f;         // the same spot on the sky wall, which is nearer
    float t = clamp01((wy + 3.0f) / 27.0f), k = powf(t, 0.7f);
    c[0] = mix(0.85f, 0.00f, k); c[1] = mix(0.97f, 0.42f, k); c[2] = mix(1.00f, 0.93f, k);
}
// one corner of a tower (y is 0..1 over the whole tower): a little haze, and mist round the foot
static void skyPut(float x, float y, float z, const float *col, float haze)
{
    float sky[3];
    skyBehind(clamp01(y) * 45.0f, sky);
    float mist = clamp01(haze + 0.12f * (1.0f - smooth01(y / 0.15f)));  // (only a little mist at the foot, so a tower looks planted, not floating)
    add(x, y, z, mix(col[0], sky[0], mist), mix(col[1], sky[1], mist), mix(col[2], sky[2], mist));
}
// a wall piece from (xa,za) to (xb,zb), from ya to yb; c = colours of: bottom a, bottom b, top b, top a
static void skyWall(float xa, float za, float xb, float zb, float ya, float yb, const float c[4][3], float haze)
{
    skyPut(xa, ya, za, c[0], haze); skyPut(xb, ya, zb, c[1], haze); skyPut(xb, yb, zb, c[2], haze);
    skyPut(xa, ya, za, c[0], haze); skyPut(xb, yb, zb, c[2], haze); skyPut(xa, yb, za, c[3], haze);
}
// the same, in one flat colour and with no haze (lit windows glow)
static void skyGlow(float xa, float za, float xb, float zb, float ya, float yb, float r, float g, float b)
{
    add(xa, ya, za, r, g, b); add(xb, ya, zb, r, g, b); add(xb, yb, zb, r, g, b);
    add(xa, ya, za, r, g, b); add(xb, yb, zb, r, g, b); add(xa, yb, za, r, g, b);
}
static unsigned int skyHash(unsigned int a, unsigned int b, unsigned int c, unsigned int d)
{
    unsigned int h = a * 374761393u + b * 668265263u + c * 2246822519u + d * 3266489917u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}
static float skyH01(unsigned int a, unsigned int b, unsigned int c, unsigned int d) { return (skyHash(a, b, c, d) & 0xFFFF) / 65535.0f; }

// One block of a tower, centred on (cx,cz), w wide and d deep, from y0 up to y1.
// white: 0 = all glass, 1 = white floors between the glass ones, 2 = all white and solid (a spire)
// det: 1 = window grid (the nearer ring), 0 = plain glass floors (the far ring)
// pass 0 = the solid parts (white, frame, roof), pass 1 = the glass panes, pass 2 = the windows that light up at night
// (the wall that faces away from the map's middle is never seen, so it is left out)
static void skyTier(float cx, float cz, float w, float d, float y0, float y1, int pal, int white, float haze, int det, int tid, int pass)
{
    const SkyPal *P = &skyPal[pal];
    float x0 = cx - w * 0.5f, x1 = cx + w * 0.5f, z0 = cz - d * 0.5f, z1 = cz + d * 0.5f;
    int nb = (int)((y1 - y0) * 14.0f + 0.5f);
    if (nb < 2) nb = 2;
    if (white == 1 && (nb & 1)) nb++;
    float ax[4] = {x0, x1, x1, x0}, az[4] = {z1, z0, z1, z0};   // the four walls: front, back, right, left
    float bx[4] = {x1, x0, x1, x0}, bz[4] = {z1, z0, z0, z1};
    float nx[4] = {0, 0, 1, -1}, nz[4] = {1, -1, 0, 0};
    static const float shade[4] = {1.00f, 0.78f, 0.90f, 0.70f}; // the front faces the middle of the map
    static const int sides[3] = {0, 2, 3};
    const float offG = 0.006f, offL = 0.012f, offT = 0.018f;    // glass, lit windows and white trims stand out a little, in that order
    for (int si = 0; si < 3; si++) {
        int s = sides[si];
        int nc = det ? (s == 0 ? 6 : 3) : 1;
        float ex = bx[s] - ax[s], ez = bz[s] - az[s];
        if (pass == 0 && det && white != 2) {                    // the dark frame behind the panes, in four strips (for the haze)
            for (int q = 0; q < 4; q++) {
                float ya = y0 + (y1 - y0) * q / 4.0f, yb = y0 + (y1 - y0) * (q + 1) / 4.0f;
                float fr = shade[s] * 0.42f, fc[4][3] = {{0.30f * fr * 2, 0.40f * fr * 2, 0.55f * fr * 2}, {0.30f * fr * 2, 0.40f * fr * 2, 0.55f * fr * 2}, {0.34f * fr * 2, 0.46f * fr * 2, 0.62f * fr * 2}, {0.34f * fr * 2, 0.46f * fr * 2, 0.62f * fr * 2}};
                skyWall(ax[s], az[s], bx[s], bz[s], ya, yb, fc, haze);
            }
        }
        for (int k = 0; k < nb; k++) {
            int wb = white == 2 || (white == 1 && (k & 1));       // this floor is white
            float ya = y0 + (y1 - y0) * k / nb, yb = y0 + (y1 - y0) * (k + 1) / nb, fc = (ya + yb) * 0.5f;
            if (pass == 0 && wb) {                                // a white floor: one solid strip
                float c[4][3];
                for (int q = 0; q < 3; q++) { float v = (q == 2 ? 1.0f : 0.96f) * shade[s]; c[0][q] = c[1][q] = c[2][q] = c[3][q] = v; }
                skyWall(ax[s], az[s], bx[s], bz[s], ya, yb, c, haze);
                continue;
            }
            if (wb || pass == 0) continue;
            for (int c = 0; c < nc; c++) {
                float u0 = (float)c / nc, u1 = (float)(c + 1) / nc;
                float gap = det ? 0.07f : 0.0f;                   // the frame shows between the panes
                float pa = u0 + (u1 - u0) * gap, pb = u1 - (u1 - u0) * gap;
                float ya2 = ya + (yb - ya) * gap * 1.4f, yb2 = yb - (yb - ya) * gap * 1.4f;
                if (pass == 1) {
                    float hv = skyH01(tid, s, k, c);
                    float t = 0.10f + 0.62f * powf(fc, 1.2f) + ((k & 1) ? 0.06f : 0.0f) + (hv - 0.5f) * (det ? 0.20f : 0.0f);
                    if (det && skyH01(tid, s + 7, k, c) < 0.10f) t += 0.20f;        // a pane that reflects a bright cloud
                    t = clamp01(t);
                    float base[3] = {mix(P->dr, P->lr, t), mix(P->dg, P->lg, t), mix(P->db, P->lb, t)};
                    float L = shade[s] * 1.08f, R = shade[s] * 0.92f, cc[4][3];
                    for (int q = 0; q < 3; q++) { cc[0][q] = base[q] * L; cc[1][q] = base[q] * R; cc[2][q] = base[q] * R * 1.08f; cc[3][q] = base[q] * L * 1.08f; }
                    float o = det ? offG : 0.0f;
                    skyWall(ax[s] + ex * pa + nx[s] * o, az[s] + ez * pa + nz[s] * o, ax[s] + ex * pb + nx[s] * o, az[s] + ez * pb + nz[s] * o, ya2, yb2, cc, haze);
                } else {                                                            // pass 2: some windows are lit
                    float hv = skyH01(tid + 31, s, k, c), fl = skyH01(tid + 57, s, k, 99);
                    if (hv > 0.20f + 0.32f * fl) continue;                          // some floors are lit more than others
                    float wa = u0 + (u1 - u0) * 0.20f, wbb = u1 - (u1 - u0) * 0.20f;
                    float wy0 = ya + (yb - ya) * 0.24f, wy1 = yb - (yb - ya) * 0.24f;
                    float warm = skyH01(tid + 91, s, k, c);                          // mostly warm yellow, a few white
                    float r = 1.00f, g = 0.80f + 0.16f * warm, b = 0.40f + 0.45f * warm * warm;
                    float sh = 0.8f + 0.2f * shade[s];
                    skyGlow(ax[s] + ex * wa + nx[s] * offL, az[s] + ez * wa + nz[s] * offL, ax[s] + ex * wbb + nx[s] * offL, az[s] + ez * wbb + nz[s] * offL, wy0, wy1, r * sh, g * sh, b * sh);
                }
            }
        }
    }
    if (pass != 0) return;
    static const float white3[4][3] = {{0.97f, 0.98f, 1.0f}, {0.97f, 0.98f, 1.0f}, {0.97f, 0.98f, 1.0f}, {0.97f, 0.98f, 1.0f}};
    static const float roof3[4][3] = {{0.80f, 0.88f, 0.96f}, {0.88f, 0.94f, 1.0f}, {0.88f, 0.94f, 1.0f}, {0.80f, 0.88f, 0.96f}};
    skyPut(x0, y1, z1, roof3[0], haze); skyPut(x1, y1, z1, roof3[1], haze); skyPut(x1, y1, z0, roof3[2], haze);
    skyPut(x0, y1, z1, roof3[0], haze); skyPut(x1, y1, z0, roof3[2], haze); skyPut(x0, y1, z0, roof3[3], haze);
    if (white == 2) return;
    for (int si = 0; si < 3; si++) {
        int s = sides[si];
        float ox = nx[s] * offT, oz = nz[s] * offT;
        float ex = bx[s] - ax[s], ez = bz[s] - az[s];
        skyWall(ax[s] + ox, az[s] + oz, bx[s] + ox, bz[s] + oz, y1 - 0.012f, y1, white3, haze);             // white band round the roof
        skyWall(ax[s] + ox, az[s] + oz, ax[s] + ex * 0.05f + ox, az[s] + ez * 0.05f + oz, y0, y1, white3, haze); // white edges
        skyWall(bx[s] - ex * 0.05f + ox, bz[s] - ez * 0.05f + oz, bx[s] + ox, bz[s] + oz, y0, y1, white3, haze);
    }
}
// a small red light on a roof (only drawn at night, in the lit pass)
static void skyBeacon(float x, float y, float z)
{
    float h = 0.025f, hw = 0.03f;
    skyGlow(x - hw, z + hw, x + hw, z + hw, y, y + h, 1.0f, 0.12f, 0.10f);
    skyGlow(x + hw, z + hw, x + hw, z - hw, y, y + h, 1.0f, 0.12f, 0.10f);
    skyGlow(x + hw, z - hw, x - hw, z - hw, y, y + h, 1.0f, 0.12f, 0.10f);
    skyGlow(x - hw, z - hw, x - hw, z + hw, y, y + h, 1.0f, 0.12f, 0.10f);
}
static void skyTiers(int type, float haze, int det, int pass)
{
    switch (type) {
    case 0: skyTier(0, 0, 1.00f, 1.00f, 0.00f, 1.00f, 0, 0, haze, det, 0, pass);                              // a plain deep-blue slab
            if (pass == 2) { skyBeacon(0, 1.0f, 0); }
            break;
    case 1: skyTier(0, 0, 1.00f, 1.00f, 0.00f, 0.62f, 1, 0, haze, det, 1, pass);                              // one step
            skyTier(0, 0, 0.68f, 0.68f, 0.62f, 1.00f, 1, 0, haze, det, 2, pass);
            if (pass == 2) { skyBeacon(0, 1.0f, 0); }
            break;
    case 2: skyTier(0, 0, 1.00f, 1.00f, 0.00f, 0.50f, 2, 0, haze, det, 3, pass);                              // stepped like a wedding cake
            skyTier(0, 0, 0.76f, 0.76f, 0.50f, 0.80f, 2, 0, haze, det, 4, pass);
            skyTier(0, 0, 0.50f, 0.50f, 0.80f, 1.00f, 2, 0, haze, det, 5, pass);
            if (pass == 2) { skyBeacon(0, 1.0f, 0); }
            break;
    case 3: skyTier(0, 0, 1.00f, 1.00f, 0.00f, 0.88f, 3, 0, haze, det, 6, pass);                              // a tower with a white spire
            skyTier(0, 0, 0.07f, 0.07f, 0.88f, 1.00f, 3, 2, haze, det, 7, pass);
            if (pass == 2) { skyBeacon(0, 1.0f, 0); }
            break;
    case 4: skyTier(0, 0, 1.00f, 1.00f, 0.00f, 0.84f, 4, 1, haze, det, 8, pass);                              // white floors, blue windows
            skyTier(0, 0, 0.62f, 0.62f, 0.84f, 1.00f, 4, 1, haze, det, 9, pass);
            if (pass == 2) { skyBeacon(0, 1.0f, 0); }
            break;
    default: skyTier(0, 0, 1.00f, 0.90f, 0.00f, 0.30f, 5, 0, haze, det, 10, pass);                            // twin towers on one base
            skyTier(-0.27f, 0, 0.40f, 0.66f, 0.30f, 1.00f, 5, 0, haze, det, 11, pass);
            skyTier(0.27f, 0, 0.40f, 0.66f, 0.30f, 0.82f, 5, 0, haze, det, 12, pass);
            if (pass == 2) { skyBeacon(-0.27f, 1.0f, 0); skyBeacon(0.27f, 0.82f, 0); }
            break;
    }
}
static void skyBuildType(int type, float haze, int det, SkyMesh *out)
{
    out->start = out->gStart = count; out->count = out->gCount = 0;
    for (int pass = 0; pass < 2; pass++) {         // solid triangles first, then the glass ones
        if (pass == 1) { out->count = count - out->start; out->gStart = count; }
        skyTiers(type, haze, det, pass);
    }
    out->gCount = count - out->gStart;
}
static float skyRnd(unsigned int *s) { *s = *s * 1664525u + 1013904223u; return ((*s >> 8) & 0xFFFF) / 65535.0f; }
// ---- The land under the city, and a little garden at the foot of every tower (so nothing floats in the sky) ----
// The world's ground ends long before the towers, so the city used to stand in empty sky. Now a big flat green land
// lies under all of it. It is a bit lower than the lowest ground of the world, so the real ground always covers it,
// and it fades to the pale colour of the horizon far away. Each tower stands a little way into the land, on a small
// paved square with a few small bushes (with leaves) and fluffy trees in front of it.
#define SKY_LAND_Y (-1.6f)               // the height of the flat land
#define SKY_BASE_Y (SKY_LAND_Y - 0.15f)  // the towers stand a little way into the land
#define SKY_LAND_SEG 48
static int skyLandStart, skyLandCount;
static int skyGardenStart[SKY_NB], skyGardenCount[SKY_NB]; // each tower's garden: its own triangles, in the tower's own frame
#define IA 0.525731f
#define IB 0.850651f
static const float icoV[12][3] = {{-IA, IB, 0}, {IA, IB, 0}, {-IA, -IB, 0}, {IA, -IB, 0}, {0, -IA, IB}, {0, IA, IB},
                                  {0, -IA, -IB}, {0, IA, -IB}, {IB, 0, -IA}, {IB, 0, IA}, {-IB, 0, -IA}, {-IB, 0, IA}};
static const unsigned char icoF[20][3] = {{0, 11, 5}, {0, 5, 1}, {0, 1, 7}, {0, 7, 10}, {0, 10, 11}, {1, 5, 9}, {5, 11, 4}, {11, 10, 2}, {10, 7, 6}, {7, 1, 8},
                                          {3, 9, 4}, {3, 4, 2}, {3, 2, 6}, {3, 6, 8}, {3, 8, 9}, {4, 9, 5}, {2, 4, 11}, {6, 2, 10}, {8, 6, 7}, {9, 8, 1}};

static void skyLandPut(float a, float r)
{
    float x = SKY_CX + cosf(a) * r, z = SKY_CZ + sinf(a) * r;
    float hz = clamp01((-z - 12.0f) / 35.0f) * 0.6f;            // paler far away, like the real grass (see grassColor)
    float g0 = mix(0.35f, 0.65f, hz), g1 = mix(0.725f, 0.93f, hz), g2 = mix(0.075f, 0.60f, hz);
    float fog = 0.9f * smooth01((r - 100.0f) / 150.0f);         // the farther, the paler: it melts into the sky at the horizon
    add(x, SKY_LAND_Y, z, mix(g0, 0.85f, fog), mix(g1, 0.97f, fog), mix(g2, 1.00f, fog));
}
static void skyBuildLand(void)
{
    static const float rr[] = {0.0f, 40.0f, 80.0f, 110.0f, 130.0f, 150.0f, 170.0f, 195.0f, 225.0f, 260.0f, 300.0f};
    int nr = (int)(sizeof(rr) / sizeof(rr[0]));
    skyLandStart = count;
    for (int i = 0; i < nr - 1; i++)
        for (int s = 0; s < SKY_LAND_SEG; s++) {
            float a0 = 2.0f * (float)M_PI * s / SKY_LAND_SEG, a1 = 2.0f * (float)M_PI * (s + 1) / SKY_LAND_SEG;
            skyLandPut(a0, rr[i]); skyLandPut(a1, rr[i]); skyLandPut(a1, rr[i + 1]);
            skyLandPut(a0, rr[i]); skyLandPut(a1, rr[i + 1]); skyLandPut(a0, rr[i + 1]);
        }
    skyLandCount = count - skyLandStart;
}

static void skyHazeCol(const float *c, float haze, float *o)
{
    o[0] = mix(c[0], 0.85f, haze); o[1] = mix(c[1], 0.97f, haze); o[2] = mix(c[2], 1.00f, haze);
}
// A round puff of leaves: a lumpy ball (an icosahedron with bumpy corners), light on top and darker underneath.
// sq squashes it a little from above, jit is how lumpy it is, dk / lt are the colours of its underside and its top.
static void skyBlob(float cx, float cy, float cz, float r, float sq, float jit, unsigned int seed, const float *dk, const float *lt, float haze)
{
    float p[12][3], c[12][3];
    for (int i = 0; i < 12; i++) {
        float j = 1.0f + jit * (skyH01(seed, (unsigned)i, 7, 3) * 2.0f - 1.0f);
        p[i][0] = cx + icoV[i][0] * r * j; p[i][1] = cy + icoV[i][1] * r * j * sq; p[i][2] = cz + icoV[i][2] * r * j;
        float t = clamp01(0.5f + 0.42f * icoV[i][1] + 0.16f * icoV[i][2]);   // light comes from above and the front
        float v = 0.90f + 0.20f * skyH01(seed, (unsigned)i, 9, 5);
        float m[3] = {mix(dk[0], lt[0], t) * v, mix(dk[1], lt[1], t) * v, mix(dk[2], lt[2], t) * v};
        skyHazeCol(m, haze, c[i]);
    }
    for (int f = 0; f < 20; f++)
        for (int k = 0; k < 3; k++) { int i = icoF[f][k]; add(p[i][0], p[i][1], p[i][2], c[i][0], c[i][1], c[i][2]); }
}
// One pointed leaf sticking out of a bush (a flat triangle): ang = which way round, up = how much it points up (0..1)
static void skyLeaf(float cx, float cy, float cz, float r, float ang, float up, float len, float haze)
{
    float rad = sqrtf(1.0f - up * up), dx = cosf(ang) * rad, dz = sinf(ang) * rad;
    float bx = cx + dx * r, by = cy + up * r, bz = cz + dz * r;
    float tx = -dz * r * 0.24f, tz = dx * r * 0.24f;
    static const float base[3] = {0.40f, 0.82f, 0.22f}, tip[3] = {0.72f, 0.98f, 0.40f};
    float cb[3], ct[3];
    skyHazeCol(base, haze, cb); skyHazeCol(tip, haze, ct);
    add(bx - tx, by, bz - tz, cb[0], cb[1], cb[2]);
    add(bx + tx, by, bz + tz, cb[0], cb[1], cb[2]);
    add(bx + dx * len, by + up * len + len * 0.30f, bz + dz * len, ct[0], ct[1], ct[2]);
}
// A small bush: two lumpy puffs with pointed leaves round them
static void skyBush(float x, float y, float z, float r, unsigned int seed, float haze)
{
    static const float dk[3] = {0.05f, 0.38f, 0.13f}, lt[3] = {0.40f, 0.84f, 0.24f};
    float sd = (seed & 1u) ? 1.0f : -1.0f;
    skyBlob(x, y + r * 0.52f, z, r, 0.78f, 0.17f, seed, dk, lt, haze);
    skyBlob(x + sd * r * 0.80f, y + r * 0.38f, z + r * 0.20f, r * 0.62f, 0.80f, 0.17f, seed + 1u, dk, lt, haze);
    for (int i = 0; i < 6; i++)
        skyLeaf(x, y + r * 0.52f, z, r * 0.92f, (i + skyH01(seed, (unsigned)i, 2, 8)) * 1.0472f, 0.25f + 0.55f * skyH01(seed, (unsigned)i, 4, 1), r * 0.55f, haze);
}
// A small tree: a thin brown trunk and a fluffy crown of four overlapping puffs (h = its height)
static void skyTree(float x, float y, float z, float h, unsigned int seed, float haze)
{
    static const float dk[3] = {0.10f, 0.50f, 0.20f}, lt[3] = {0.62f, 0.94f, 0.34f};
    static const float tb[3] = {0.38f, 0.26f, 0.15f}, tt[3] = {0.56f, 0.40f, 0.24f};
    float rb = h * 0.07f, rt = h * 0.045f, th = h * 0.50f, cb[3], ct[3];
    skyHazeCol(tb, haze, cb); skyHazeCol(tt, haze, ct);
    for (int s = 0; s < 4; s++) {
        float a0 = 0.4f + s * 1.5708f, a1 = a0 + 1.5708f;
        float x0 = x + cosf(a0) * rb, z0 = z + sinf(a0) * rb, x1 = x + cosf(a1) * rb, z1 = z + sinf(a1) * rb;
        float u0 = x + cosf(a0) * rt, w0 = z + sinf(a0) * rt, u1 = x + cosf(a1) * rt, w1 = z + sinf(a1) * rt;
        add(x0, y, z0, cb[0], cb[1], cb[2]); add(x1, y, z1, cb[0], cb[1], cb[2]); add(u1, y + th, w1, ct[0], ct[1], ct[2]);
        add(x0, y, z0, cb[0], cb[1], cb[2]); add(u1, y + th, w1, ct[0], ct[1], ct[2]); add(u0, y + th, w0, ct[0], ct[1], ct[2]);
    }
    skyBlob(x, y + th + h * 0.24f, z, h * 0.30f, 0.90f, 0.10f, seed, dk, lt, haze);
    skyBlob(x - h * 0.20f, y + th + h * 0.12f, z + h * 0.04f, h * 0.22f, 0.90f, 0.10f, seed + 3u, dk, lt, haze);
    skyBlob(x + h * 0.19f, y + th + h * 0.14f, z - h * 0.05f, h * 0.23f, 0.90f, 0.10f, seed + 5u, dk, lt, haze);
    skyBlob(x + h * 0.03f, y + th + h * 0.40f, z + h * 0.02f, h * 0.20f, 0.90f, 0.10f, seed + 7u, dk, lt, haze);
}
// The garden of tower idx, in the tower's own frame (the front is +z): a paved square, then bushes and a few trees
// along the front and a bush at each side. They are small on purpose: a tree is only a couple of floors high.
static void skyGarden(int idx, const SkyBld *b, int ring)
{
    float haze = ring ? 0.26f : 0.08f;
    unsigned int sd = 4001u + (unsigned)idx * 977u;
    float hx = b->sx * 0.5f, hz = b->sz * 0.5f, y0 = 0.25f;
    skyGardenStart[idx] = count;
    float ax0 = -hx - 3.0f, ax1 = hx + 3.0f, az0 = -hz - 3.0f, az1 = hz + 5.0f;
    static const float paveC[3] = {0.90f, 0.95f, 0.97f};
    float pc[3];
    skyHazeCol(paveC, haze, pc);
    add(ax0, y0, az1, pc[0], pc[1], pc[2]); add(ax1, y0, az1, pc[0], pc[1], pc[2]); add(ax1, y0, az0, pc[0], pc[1], pc[2]);
    add(ax0, y0, az1, pc[0], pc[1], pc[2]); add(ax1, y0, az0, pc[0], pc[1], pc[2]); add(ax0, y0, az0, pc[0], pc[1], pc[2]);
    int m = ring ? 3 : 3 + (b->sx > 13.0f) + (b->sx > 18.0f);
    float slot = (b->sx + 4.0f) / m;
    for (int k = 0; k < m; k++) {
        float x = -hx - 2.0f + (k + 0.5f) * slot + (skyRnd(&sd) - 0.5f) * slot * 0.35f;
        float z = hz + 1.4f + 2.0f * skyRnd(&sd);
        float pick = skyRnd(&sd), size = skyRnd(&sd);
        if (!ring && pick < 0.38f) skyTree(x, y0, z, 4.2f + 2.6f * size, sd, haze);
        else skyBush(x, y0, z, 0.9f + 0.6f * size, sd, haze);
    }
    if (!ring)
        for (int side = -1; side <= 1; side += 2) {
            float x = side * (hx + 1.6f + skyRnd(&sd)), z = (skyRnd(&sd) - 0.4f) * hz * 1.2f;
            skyBush(x, y0, z, 0.9f + 0.5f * skyRnd(&sd), sd + (unsigned)side, haze);
        }
    skyGardenCount[idx] = count - skyGardenStart[idx];
}

static void buildSkyline(void)
{
    skyStartV = count;
    for (int t = 0; t < SKY_TYPES; t++) skyBuildType(t, 0.08f, 1, &skyMesh[t]);               // the nearer ring: clear, with window grids
    for (int t = 0; t < SKY_TYPES; t++) skyBuildType(t, 0.26f, 0, &skyMesh[SKY_TYPES + t]);   // the farther ring: hazier, plain floors
    for (int t = 0; t < SKY_TYPES; t++) {                                                      // the windows that light up at night
        skyLit[t].start = count; skyTiers(t, 0.0f, 1, 2); skyLit[t].count = count - skyLit[t].start;
    }
    skyCountV = count - skyStartV;
    // The ring: districts of towers, tall in the middle of a district and smaller at its edges
    unsigned int seed = 777u;
    skyN = 0;
    for (int ring = 0; ring < 2; ring++) {
        int n = ring == 0 ? SKY_N1 : SKY_N2;
        for (int i = 0; i < n; i++) {
            SkyBld *b = &skyB[skyN++];
            float a = ((i + 0.15f + 0.7f * skyRnd(&seed)) / n + (ring ? 0.5f / n : 0.0f)) * 2.0f * (float)M_PI;
            float rr = ring == 0 ? 134.0f + 10.0f * skyRnd(&seed) : 154.0f + 12.0f * skyRnd(&seed); // (a little farther away than before)
            float dist = 0.5f + 0.5f * sinf(a * 5.0f + 1.3f + 1.7f * ring) * (0.7f + 0.3f * sinf(a * 2.0f + 0.4f)); // 1 = middle of a district
            float s = 0.40f + 0.85f * powf(clamp01(dist), 1.3f);
            float hgt = (16.0f + 38.0f * skyRnd(&seed)) * s;
            if (skyRnd(&seed) < 0.12f) hgt += 14.0f;                    // a few extra tall ones
            if (hgt < 13.0f) hgt = 13.0f;
            if (ring) hgt *= 1.25f;                                     // the farther ring peeks out above the nearer one
            int type = (int)(skyRnd(&seed) * SKY_TYPES); if (type >= SKY_TYPES) type = SKY_TYPES - 1;
            float w = hgt * (0.30f + 0.22f * skyRnd(&seed));
            if (w < 9.0f) w = 9.0f;
            if (w > 22.0f) w = 22.0f;
            b->x = cosf(a) * rr; b->z = sinf(a) * rr;
            b->yaw = atan2f(-cosf(a), -sinf(a)) + (skyRnd(&seed) - 0.5f) * 0.4f; // the front looks towards the middle of the map
            b->sx = w; b->sy = hgt; b->sz = w * (0.85f + 0.2f * skyRnd(&seed));
            b->mesh = (unsigned char)(type + SKY_TYPES * ring);
            b->r = 0.5f * sqrtf(b->sx * b->sx + b->sz * b->sz) + 2.0f;
            skyGarden(skyN - 1, b, ring); // the paved square, bushes and trees at its foot
        }
    }
    skyBuildLand(); // the flat land under the whole city
    skyCountV = count - skyStartV;
}

// Draws the skyline ring. It is called right after the sky and before everything else, with the world's view matrix:
// the buildings are far past the sky wall, so the sky wall is drawn once more afterwards (see the main loop) to keep
// the world exactly as it looked before. At night the glass is dark and a part of the windows glow (and the roofs blink red).
static void drawSkyline(const C3D_Mtx *view, int uView, int uTint, float px, float pz, float yaw, float lr, float lg, float lb, float night)
{
    float cx = SKY_CX + SKY_FOLLOW * (px - SKY_CX), cz = SKY_CZ + SKY_FOLLOW * (pz - SKY_CZ); // the ring follows you a little (parallax)
    cullSetup(px, pz, yaw, camPitch, camDist);
    cullFar = 100000.0f; // (they are far away on purpose: only the sideways and behind tests matter)
    int vis[SKY_NB], nv = 0;
    for (int i = 0; i < skyN; i++) {
        if (gfxLow && i >= SKY_N1) continue; // Low: only the nearer ring
        const SkyMesh *sm = &skyMesh[skyB[i].mesh];
        if (sm->count + sm->gCount <= 0) continue;
        if (inView(cx + skyB[i].x, cz + skyB[i].z, skyB[i].r)) vis[nv++] = i;
    }
    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, view);   // the land under the city first
    if (skyLandCount > 0) C3D_DrawArrays(GPU_TRIANGLES, skyLandStart, skyLandCount);
    int lit = night > 0.02f;
    for (int pass = 0; pass < (lit ? 2 : 1); pass++) {
        for (int k = 0; k < nv; k++) {
            const SkyBld *b = &skyB[vis[k]];
            const SkyMesh *sm = &skyMesh[b->mesh];
            C3D_Mtx bm;
            Mtx_Copy(&bm, view);
            Mtx_Translate(&bm, cx + b->x, SKY_BASE_Y, cz + b->z, true);
            Mtx_RotateY(&bm, b->yaw, true);
            if (pass == 0 && skyGardenCount[vis[k]] > 0) {                      // its garden first (not scaled with the tower)
                C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &bm);
                C3D_DrawArrays(GPU_TRIANGLES, skyGardenStart[vis[k]], skyGardenCount[vis[k]]);
            }
            Mtx_Scale(&bm, b->sx, b->sy, b->sz);
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &bm);
            if (pass == 1) {                                                   // the lit windows: their own colours, faded in with the night
                const SkyMesh *lm = &skyLit[b->mesh % SKY_TYPES];
                C3D_FVUnifSet(GPU_VERTEX_SHADER, uTint, 1.0f, 1.0f, 1.0f, night * (vis[k] >= SKY_N1 ? 0.6f : 1.0f));
                if (lm->count > 0) C3D_DrawArrays(GPU_TRIANGLES, lm->start, lm->count);
            } else C3D_DrawArrays(GPU_TRIANGLES, sm->start, sm->count + sm->gCount);
        }
    }
    if (lit) C3D_FVUnifSet(GPU_VERTEX_SHADER, uTint, lr, lg, lb, 1.0f);
}


// The tree you plant: a slim dark trunk, a few branches and a wide, layered green crown.
// Built once at (0, 0, 0); each planted tree is this model moved, turned and resized.
static void treeLimb(float x0, float y0, float z0, float x1, float y1, float z1, float r0, float r1)
{
    static const float lo[3] = {0.17f, 0.12f, 0.08f}, hi[3] = {0.40f, 0.29f, 0.17f};
    for (int s = 0; s < 5; s++) {
        float a0 = s * 1.25664f, a1 = a0 + 1.25664f;
        float k = 0.5f + 0.5f * cosf(a0 + 0.6f); // one side catches the sun
        float c[3] = {mix(lo[0], hi[0], k), mix(lo[1], hi[1], k), mix(lo[2], hi[2], k)};
        float ax = cosf(a0), az = sinf(a0), bx = cosf(a1), bz = sinf(a1);
        add(x0 + ax * r0, y0, z0 + az * r0, c[0], c[1], c[2]);
        add(x0 + bx * r0, y0, z0 + bz * r0, c[0], c[1], c[2]);
        add(x1 + bx * r1, y1, z1 + bz * r1, c[0], c[1], c[2]);
        add(x0 + ax * r0, y0, z0 + az * r0, c[0], c[1], c[2]);
        add(x1 + bx * r1, y1, z1 + bz * r1, c[0], c[1], c[2]);
        add(x1 + ax * r1, y1, z1 + az * r1, c[0], c[1], c[2]);
    }
}

// Leaf colour at a spot on a clump: n = which way the surface faces, y = height. The same rule everywhere,
// so the clumps melt into one soft crown.
static void treeShade(float nx, float ny, float nz, float y, float lift, float *c)
{
    float t = smooth01(0.42f + 0.40f * ny + 0.10f * nz - 0.08f * nx + (y - 5.0f) * 0.16f);
    c[0] = mix(0.10f, 0.58f, t) + lift * 0.7f;
    c[1] = mix(0.40f, 0.88f, t) + lift;
    c[2] = mix(0.07f, 0.22f, t) + lift * 0.3f;
}

static void treePuffV(const float *cl, const float *n) // one corner of a round, softly bumpy puff
{
    float k = cl[3] * 0.88f * (1.0f + 0.10f * sinf(n[0] * 7.0f + cl[0] * 3.0f) * sinf(n[1] * 8.0f + 1.0f) + 0.07f * sinf(n[2] * 9.0f + cl[2]));
    float y = cl[1] + n[1] * k * 0.80f, c[3];
    treeShade(n[0], n[1], n[2], y, 0.0f, c);
    add(cl[0] + n[0] * k, y, cl[2] + n[2] * k, c[0], c[1], c[2]);
}

static void treeTrunk(void)
{
    treeLimb(0.0f, -0.15f, 0.0f, 0.0f, 0.5f, 0.0f, 0.36f, 0.22f); // the foot
    treeLimb(0.0f, 0.5f, 0.0f, 0.03f, 3.0f, 0.0f, 0.22f, 0.17f);
    treeLimb(0.03f, 3.0f, 0.0f, 0.0f, 5.2f, 0.0f, 0.17f, 0.07f);
    treeLimb(0.02f, 2.7f, 0.0f, -1.6f, 4.3f, 0.3f, 0.11f, 0.04f);
    treeLimb(0.02f, 2.9f, 0.0f, 1.6f, 4.4f, -0.2f, 0.11f, 0.04f);
    treeLimb(0.02f, 3.2f, 0.0f, 0.3f, 4.3f, 1.4f, 0.09f, 0.04f);
    treeLimb(0.02f, 3.3f, 0.0f, -0.2f, 4.4f, -1.4f, 0.09f, 0.04f);
}

static void buildTree(void)
{
    // clumps of leaves: x, y, z, radius
    static const float cl[17][4] = {
        {0.0f, 4.9f, 0.0f, 1.45f},
        {-1.6f, 4.4f, 0.3f, 1.05f}, {1.6f, 4.5f, -0.2f, 1.10f}, {0.3f, 4.3f, 1.4f, 1.00f}, {-0.2f, 4.4f, -1.4f, 1.05f},
        {-2.4f, 4.8f, -0.3f, 0.72f}, {2.5f, 4.2f, 0.4f, 0.72f}, {-1.3f, 3.9f, -0.9f, 0.75f}, {1.2f, 3.9f, 1.0f, 0.75f},
        {-1.1f, 5.5f, 0.7f, 1.00f}, {1.1f, 5.6f, 0.5f, 1.00f}, {0.1f, 5.5f, -1.0f, 1.00f},
        {-0.5f, 6.2f, -0.1f, 0.95f}, {0.7f, 6.1f, -0.4f, 0.80f}, {0.2f, 6.0f, 0.8f, 0.80f},
        {-1.9f, 5.4f, -0.8f, 0.70f}, {2.0f, 5.2f, -0.8f, 0.70f}};
    static const float dk[3] = {0.10f, 0.42f, 0.07f}, lt[3] = {0.52f, 0.85f, 0.18f};

    // far away: simple lumps
    treeStart = count;
    addLimit = treeStart + TREEV;
    treeTrunk();
    for (int i = 0; i < 17; i++)
        skyBlob(cl[i][0], cl[i][1], cl[i][2], cl[i][3] * 0.95f, 0.78f, 0.10f, 900u + i * 13u, dk, lt, 0.0f);
    treeCount = count - treeStart;

    // close up: round puffs covered in lots of little tufts
    treeFluffStart = count;
    treeTrunk();
    for (int i = 0; i < 17; i++) {
        for (int f = 0; f < 20; f++) { // each of the 20 faces is cut into 4, which makes the puff round
            float v[6][3];
            for (int k = 0; k < 3; k++)
                for (int a = 0; a < 3; a++) v[k][a] = icoV[icoF[f][k]][a];
            for (int k = 0; k < 3; k++)
                for (int a = 0; a < 3; a++) v[3 + k][a] = v[k][a] + v[(k + 1) % 3][a];
            for (int k = 0; k < 6; k++) pzNorm(v[k]);
            static const int q[12] = {0, 3, 5, 3, 1, 4, 5, 4, 2, 3, 4, 5};
            for (int k = 0; k < 12; k++) treePuffV(cl[i], v[q[k]]);
        }
        for (int j = 0; j < 46; j++) {
            float h1 = skyH01(71u, (unsigned)i, (unsigned)j, 1), h2 = skyH01(71u, (unsigned)i, (unsigned)j, 2);
            float ny = 1.0f - (j + 0.5f) / 23.0f, rad = sqrtf(1.0f - ny * ny), a = j * 2.39996f + i;
            float nx = cosf(a) * rad, nz = sinf(a) * rad, r = cl[i][3] * 0.86f;
            float bx = cl[i][0] + nx * r, by = cl[i][1] + ny * r * 0.80f, bz = cl[i][2] + nz * r;
            float ux = -sinf(a), uz = cosf(a);                          // two directions lying on the puff's surface
            float vx = ny * uz, vy = nz * ux - nx * uz, vz = -ny * ux;
            float ph = h2 * 6.2832f, cs = cosf(ph), sn = sinf(ph);
            float ex = ux * cs + vx * sn, ey = vy * sn, ez = uz * cs + vz * sn; // across the tuft
            float dx = vx * cs - ux * sn, dy = vy * cs, dz = vz * cs - uz * sn; // the way it leans
            float w = 0.11f, out = 0.16f + 0.14f * h1, lean = 0.16f;
            float c0[3], c1[3];
            treeShade(nx, ny, nz, by, 0.0f, c0);
            treeShade(nx, ny, nz, by, 0.07f + 0.07f * h2, c1);
            add(bx + ex * w, by + ey * w, bz + ez * w, c0[0], c0[1], c0[2]);
            add(bx - ex * w, by - ey * w, bz - ez * w, c0[0], c0[1], c0[2]);
            add(bx + nx * out + dx * lean, by + ny * out + dy * lean, bz + nz * out + dz * lean, c1[0], c1[1], c1[2]);
        }
    }
    treeFluffCount = count - treeFluffStart;
    addLimit = 0x7fffffff;
}

static void loadTrees(void) // (after the world is built, so the ground heights are known)
{
    treeN = 0;
    FILE *f = fopen(TREE_FILE, "rb");
    if (!f) return;
    unsigned char head[6];
    if (fread(head, 1, 6, f) == 6 && memcmp(head, "BHTR", 4) == 0 && head[4] == 1) {
        TreeRec r;
        for (int i = 0; i < head[5] && treeN < TREE_MAX && fread(&r, sizeof(r), 1, f) == 1; i++) {
            if (!(r.size > 0.5f && r.size < 1.5f && r.turn > -10.0f && r.turn < 10.0f && inWorld(r.x, r.z))) continue; // damaged file
            trees[treeN] = r;
            treeY[treeN++] = groundMeshY(r.x, r.z);
        }
    }
    fclose(f);
}

static void buildScene(void)
{
    padY = heightRaw(HX, HZ);
    mallY = heightRaw(MALL_X, MALL_Z);
    twrY = heightRaw(TWR_X, TWR_Z);
    domeY = heightRaw(DOME_X, DOME_Z);
    plazaY = heightRaw(PZ_X, PZ_Z);
    globeY = heightRaw(GLOBE_X + GL_COLX, GLOBE_Z);
    pathInit();
    for (int i = 0; i < SKYBANDS; i++) {
        float a = i / (float)SKYBANDS, b = (i + 1) / (float)SKYBANDS;
        skyPoint(-50, a); skyPoint(50, a); skyPoint(50, b);
        skyPoint(-50, a); skyPoint(50, b); skyPoint(-50, b);
    }

    // The ground reaches far past the edge of the walking area (built in blocks, so only the ones you can see get drawn)
    gbN = 0;
    for (int bi = 0; bi < GX; bi += GB)
        for (int bj = 0; bj < GZ; bj += GB) {
            gbStart[gbN] = count;
            for (int i = bi; i < bi + GB && i < GX; i++)
                for (int j = bj; j < bj + GB && j < GZ; j++) {
                    float x0 = -100 + 200.0f * i / GX, x1 = -100 + 200.0f * (i + 1) / GX;
                    float z0 = 12 - 146.0f * j / GZ, z1 = 12 - 146.0f * (j + 1) / GZ;
                    ground(x0, z0); ground(x1, z0); ground(x1, z1);
                    ground(x0, z0); ground(x1, z1); ground(x0, z1);
                }
            gbCount[gbN] = count - gbStart[gbN];
            int ni = (bi + GB < GX ? GB : GX - bi), nj = (bj + GB < GZ ? GB : GZ - bj);
            gbX[gbN] = -100 + 200.0f * (bi + ni * 0.5f) / GX;
            gbZ[gbN] = 12 - 146.0f * (bj + nj * 0.5f) / GZ;
            gbN++;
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
    addLimit = propsStart + HOUSEV;
    buildHouse();
    addLimit = 0x7fffffff;
    count -= (count - propsStart) % 3;
    houseCount = count - propsStart;
    count = propsStart + HOUSEV; // the house always keeps this much room, so the House Builder can redo it in place
    buildBeach();
    mallStart = count;           // the mall is last, so it can be skipped when it is behind you
    buildMall();
    mallCount = count - mallStart;
    twrStart = count;            // the Bubble Car shop comes right after the mall (its own piece, so it can be skipped too)
    buildTower();
    twrCount = count - twrStart;
    buildDome();   // the Aero Dome (it notes down where its own vertices are)
    buildDomeSign();
    buildGamesSign();
    buildSunGlow();
    backStart = count;
    buildBackrooms();
    backCount = count - backStart;
    buildGarden(); // Aero Garden (Game 1)
    buildSkyline(); // the far-away city all round the map
    buildPlaza();
    buildGlobe(); // the Broken Globe in the top left corner of the map
    buildPaths();

    intStart = count;
    addLimit = intStart + INTV;
    buildInterior();
    addLimit = 0x7fffffff;
    intCount = count - intStart;
    count = intStart + INTV; // keep room for wallpapers: the room is rebuilt in this same space whenever you change the walls or floor
    mallIntStart = count;
    buildMallInterior();
    mallIntCount = count - mallIntStart;
    pedStart = count;
    buildMannPed();
    pedCount = count - pedStart;
    buildMannStatic(0);
    buildMannStatic(1);
    buildMallPosters(); // (the picture quads come right after the hall, so they are not part of its plain-colour draw)

    heroStart = count;
    hero();
    stageStart = count;
    buildStage();
    stageCount = count - stageStart;
    buildRainbow();
    buildFish();
    buildTree();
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

// The second song, "2000s Again", is a recording kept in song2.bin (22050 Hz, mono, 16-bit).
// The build turns that file into these two symbols.
#define MUS2_TRACK "2000s Again"
extern const u8 song2_bin[];
extern const u32 song2_bin_size;

// The third song is a recording kept in song3.bin (22050 Hz, mono, 16-bit), built in the same way.
#define MUS3_TRACK "Aquatic Ambience"
extern const u8 song3_bin[];
extern const u32 song3_bin_size;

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
static int musDsp, musPaused = -1;
static int musWhy; // why there is no sound: 1 = the sound chip would not start (dspfirm.cdc), 2 = no memory for the music
static int musCur = -1;                  // the song the sound chip is holding now (-1 = none yet)
static float musVol, musVolSet = -1;
static Thread musThread;
static ndspWaveBuf musWave;
static short *mus2Pcm;                   // "2000s Again", copied into memory the sound chip can read
static int mus2N;                        // its length in samples
static short *mus3Pcm;                   // "Song 3", copied into memory the sound chip can read
static int mus3N;                        // its length in samples

static void musGenThread(void *arg)
{
    (void)arg;
    if (musGenerate()) musReady = 1;
}

// The song that should be playing (falls back to Glass Skies if the second one could not be loaded)
#define HUM_N (MUS_SR * 3)               // the Backrooms: 3 seconds of buzzing tubes, looped
static short *humPcm;
static void humMake(void)
{
    humPcm = (short *)linearAlloc(HUM_N * sizeof(short));
    if (!humPcm) return;
    unsigned int n = 1;
    float low = 0;
    for (int i = 0; i < HUM_N; i++) {
        float t = (float)i / MUS_SR, w = 2.0f * (float)M_PI * t; // (every pitch is a whole number of Hz, so the loop has no click)
        n = n * 1103515245u + 12345u;
        float noise = (float)((n >> 16) & 0x7fff) / 16384.0f - 1.0f;
        low += (noise - low) * 0.02f;
        float v = 0.20f * sinf(w * 60) + 0.22f * sinf(w * 120) + 0.07f * sinf(w * 240) + 0.04f * sinf(w * 360);
        v += (0.025f * sinf(w * 1920) + 0.03f * noise) * (0.6f + 0.4f * sinf(w * 120)); // the fizz of the tubes
        v += 0.55f * low;
        float d = t - 1.7f; // something heavy, far away
        if (d > 0) v += 0.55f * sinf(2.0f * (float)M_PI * 43 * d) * expf(-d * 5.0f) * fminf(d * 200.0f, 1.0f);
        humPcm[i] = (short)(fmaxf(-1.0f, fminf(1.0f, v * 0.55f)) * 30000);
    }
    DSP_FlushDataCache(humPcm, HUM_N * sizeof(short));
}

#define SCREAM_N (MUS_SR * 5 / 4)        // the Bacteria's jumpscare: 1.25 seconds of screech
static short *screamPcm;
static ndspWaveBuf screamWave;
static void screamMake(void)
{
    screamPcm = (short *)linearAlloc(SCREAM_N * sizeof(short));
    if (!screamPcm) return;
    unsigned int n = 13;
    float a = 0, b = 0;
    for (int i = 0; i < SCREAM_N; i++) {
        float t = (float)i / MUS_SR, left = (float)(SCREAM_N - i) / MUS_SR;
        n = n * 1103515245u + 12345u;
        float noise = (float)((n >> 16) & 0x7fff) / 16384.0f - 1.0f;
        float f = 820.0f - 330.0f * t + 140.0f * sinf(2.0f * (float)M_PI * 31.0f * t); // a falling, rattling shriek
        a += f / MUS_SR; a -= (int)a;
        b += f * 1.47f / MUS_SR; b -= (int)b;
        float v = 0.55f * (2 * a - 1) + 0.40f * (2 * b - 1) + 0.45f * noise + 0.50f * sinf(2.0f * (float)M_PI * 55.0f * t);
        v = fmaxf(-1.0f, fminf(1.0f, v * 1.3f)) * fminf(1.0f, t * 200.0f) * fminf(1.0f, left * 4.0f);
        screamPcm[i] = (short)(v * 28000);
    }
    DSP_FlushDataCache(screamPcm, SCREAM_N * sizeof(short));
}
static void bactScream(void) // on its own channel, over the hum
{
    if (!musDsp || !screamPcm) return;
    ndspChnWaveBufClear(1);
    memset(&screamWave, 0, sizeof(screamWave));
    screamWave.data_vaddr = screamPcm;
    screamWave.nsamples = SCREAM_N;
    ndspChnWaveBufAdd(1, &screamWave);
}

// ---- Backrooms sound effects (made in code, like the hum and the screech): channel 2 = one-shots, channel 3 = heartbeat ----
#define PICK_N (MUS_SR * 7 / 10)         // picking up a bottle of Almond Water: a glug and a two-note chime
#define LOCK_N (MUS_SR * 2 / 5)          // the EXIT door is locked: a clunk and a rattle of bars
#define OPEN_N (MUS_SR * 9 / 10)         // the last bottle: the lock clunks open, then a rising chime
#define BEAT_N (MUS_SR * 11 / 20)        // one heartbeat: lub-dub
static short *pickPcm, *lockPcm, *openPcm, *beatPcm;
static ndspWaveBuf sfxWave, beatWave;
static int beatT, beatOn;                // frames until the next beat; 1 while the heartbeat is going

static float sfxNoise(unsigned int *n) { *n = *n * 1103515245u + 12345u; return (float)((*n >> 16) & 0x7fff) / 16384.0f - 1.0f; }
static float sfxPing(float d, float f, float decay) // a bell-like note that starts at d = 0 (0 before that)
{
    if (d < 0) return 0;
    return sinf(2.0f * (float)M_PI * f * d) * expf(-d * decay) * fminf(1.0f, d * 400.0f);
}
static float sfxClunk(float d, float f, float amt) // a dull knock with a metal ring and a puff of noise
{
    if (d < 0) return 0;
    static unsigned int cn = 7;
    float k = fminf(1.0f, d * 800.0f);
    return amt * (0.7f * sinf(2.0f * (float)M_PI * f * d) + 0.35f * sinf(2.0f * (float)M_PI * f * 3.3f * d)) * expf(-d * 28.0f) * k
         + amt * 0.5f * sfxNoise(&cn) * expf(-d * 90.0f) * k
         + amt * 0.14f * sinf(2.0f * (float)M_PI * 1480.0f * d) * expf(-d * 18.0f) * k;
}

static short *sfxAlloc(int n)
{
    short *b = (short *)linearAlloc(n * sizeof(short));
    if (b) memset(b, 0, n * sizeof(short));
    return b;
}
static short sfxOut(float v, int i, int n) // soft limit, short fade at the very end so it never clicks
{
    float e = fminf(1.0f, (float)(n - 1 - i) / (MUS_SR * 0.03f));
    return (short)(fmaxf(-1.0f, fminf(1.0f, v)) * e * 26000);
}
static void sfxMake(void)
{
    pickPcm = sfxAlloc(PICK_N); lockPcm = sfxAlloc(LOCK_N); openPcm = sfxAlloc(OPEN_N); beatPcm = sfxAlloc(BEAT_N);
    float ph = 0;
    if (pickPcm) {
        for (int i = 0; i < PICK_N; i++) {
            float t = (float)i / MUS_SR, v = 0;
            if (t < 0.16f) { ph += (220.0f + 700.0f * t) / MUS_SR; v += 0.45f * sinf(2.0f * (float)M_PI * ph) * sinf((float)M_PI * t / 0.16f); } // the glug
            v += 0.34f * sfxPing(t - 0.04f, 1174.7f, 7.0f) + 0.34f * sfxPing(t - 0.15f, 1568.0f, 6.0f);                                      // the chime
            pickPcm[i] = sfxOut(v, i, PICK_N);
        }
        DSP_FlushDataCache(pickPcm, PICK_N * sizeof(short));
    }
    if (lockPcm) {
        for (int i = 0; i < LOCK_N; i++) {
            float t = (float)i / MUS_SR;
            lockPcm[i] = sfxOut(0.8f * (sfxClunk(t, 95.0f, 1.0f) + sfxClunk(t - 0.11f, 120.0f, 0.8f)), i, LOCK_N); // clunk, clunk
        }
        DSP_FlushDataCache(lockPcm, LOCK_N * sizeof(short));
    }
    if (openPcm) {
        for (int i = 0; i < OPEN_N; i++) {
            float t = (float)i / MUS_SR;
            float v = sfxClunk(t, 70.0f, 1.0f);                                                // the lock lets go...
            v += 0.30f * (sfxPing(t - 0.25f, 1046.5f, 8.0f) + sfxPing(t - 0.35f, 1318.5f, 8.0f) // ...and a rising chime
                        + sfxPing(t - 0.45f, 1568.0f, 8.0f) + sfxPing(t - 0.55f, 2093.0f, 8.0f));
            openPcm[i] = sfxOut(0.8f * v, i, OPEN_N);
        }
        DSP_FlushDataCache(openPcm, OPEN_N * sizeof(short));
    }
    if (beatPcm) {
        for (int i = 0; i < BEAT_N; i++) {
            float t = (float)i / MUS_SR, v = 0;
            float d = t, k = fminf(1.0f, d * 500.0f); // "lub"
            v += (0.8f * sinf(2.0f * (float)M_PI * 95.0f * d) + 0.4f * sinf(2.0f * (float)M_PI * 190.0f * d)) * expf(-d * 20.0f) * k;
            d = t - 0.16f; k = fminf(1.0f, d * 500.0f); // "dub"
            if (d > 0) v += (0.6f * sinf(2.0f * (float)M_PI * 80.0f * d) + 0.3f * sinf(2.0f * (float)M_PI * 160.0f * d)) * expf(-d * 24.0f) * k;
            beatPcm[i] = sfxOut(v * 0.85f, i, BEAT_N);
        }
        DSP_FlushDataCache(beatPcm, BEAT_N * sizeof(short));
    }
}
static void sfxPlay(short *pcm, int n) // one-shot on channel 2
{
    if (!musDsp || !pcm) return;
    ndspChnWaveBufClear(2);
    memset(&sfxWave, 0, sizeof(sfxWave));
    sfxWave.data_vaddr = pcm;
    sfxWave.nsamples = n;
    ndspChnWaveBufAdd(2, &sfxWave);
}
// Once a frame in the Backrooms: the closer the Bacteria, the louder and faster your heart beats (active = 0 stops it)
static void bkHeartUpdate(float px, float pz, int active)
{
    if (!musDsp || !beatPcm) return;
    if (!active || !bactOn || bactJump > 0) {
        if (beatOn) { ndspChnWaveBufClear(3); beatOn = 0; }
        beatT = 0;
        return;
    }
    float dx = px - bactX, dz = pz - bactZ, dist = sqrtf(dx * dx + dz * dz);
    float nearK = clamp01((22.0f - dist) / 18.0f); // 0 when it is 22 or more away, 1 when it is 4 or closer
    if (bactHunt && nearK < 0.55f) nearK = 0.55f;  // while it hunts you, your heart is racing anyway
    if (nearK < 0.03f) { beatT = 0; return; }       // (a beat that already started plays out)
    if (--beatT > 0) return;
    beatT = 90 - (int)(54.0f * nearK);              // from one beat every 1.5 s to one every 0.6 s
    float mix[12] = {0};
    mix[0] = mix[1] = 0.25f + 0.75f * nearK;
    ndspChnSetMix(3, mix);
    ndspChnWaveBufClear(3);
    memset(&beatWave, 0, sizeof(beatWave));
    beatWave.data_vaddr = beatPcm;
    beatWave.nsamples = BEAT_N;
    ndspChnWaveBufAdd(3, &beatWave);
    beatOn = 1;
}

// ---- The Backrooms through a camcorder (top screen): corner brackets, a REC mark, vignette, grain and a rolling band ----
// Everything is flat shapes drawn on the big sheet in front of the camera (the one the jumpscare uses): a rectangle is the sheet moved, turned and scaled.
// Screen size in these units: about 8.6 wide and 5.2 high, with (0, 0) in the middle.
static void ovRect(int uView, int uTint, float cx, float cy, float w, float h, float rot, float r, float g, float b, float a)
{
    C3D_Mtx m;
    Mtx_Identity(&m);
    Mtx_Translate(&m, cx, cy, 0.0f, true);
    if (rot != 0.0f) Mtx_RotateZ(&m, rot, true);
    Mtx_Scale(&m, w / 14.0f, h / 8.0f, 1.0f); // (the sheet is 14 x 8)
    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &m);
    C3D_FVUnifSet(GPU_VERTEX_SHADER, uTint, r, g, b, a);
    C3D_DrawArrays(GPU_TRIANGLES, bactWallStart, 6);
}

static float ovRnd(void) { return (float)(rand() % 1000) / 1000.0f; }

static void gamesTopDraw(int uView, int uTint); // (further down, with the menu)
static void camcorderDraw(int uView, int uTint)
{
    static int fr = 0;
    fr++;
    C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
    C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA,
                   GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);
    const float OVHX = 4.4f, OVHY = 2.65f;

    // vignette: three dark frames, thinner and thinner, so the corners are darkest
    if (!gfxLow) {
        static const float th[3] = {1.0f, 0.6f, 0.25f};
        for (int j = 0; j < 3; j++) {
            float t = th[j];
            ovRect(uView, uTint, 0, OVHY - t * 0.5f, 2 * OVHX + 0.4f, t, 0, 0, 0, 0, 0.08f);
            ovRect(uView, uTint, 0, -OVHY + t * 0.5f, 2 * OVHX + 0.4f, t, 0, 0, 0, 0, 0.08f);
            ovRect(uView, uTint, -OVHX + t * 0.5f, 0, t, 2 * OVHY, 0, 0, 0, 0, 0.08f);
            ovRect(uView, uTint, OVHX - t * 0.5f, 0, t, 2 * OVHY, 0, 0, 0, 0, 0.08f);
        }
    }

    // a pale band rolling down the picture, like a tape that is not quite tracking
    {
        float y = OVHY + 0.4f - fmodf(fr * 0.018f, 2 * OVHY + 0.8f);
        ovRect(uView, uTint, 0, y, 2 * OVHX + 0.4f, 0.3f, 0, 1.0f, 1.0f, 0.9f, 0.045f);
    }

    // grain: little light and dark specks, in new places every frame
    {
        int n = gfxLow ? 14 : 40;
        for (int i = 0; i < n; i++) {
            float x = (ovRnd() * 2 - 1) * OVHX, y = (ovRnd() * 2 - 1) * OVHY, sz = 0.035f + 0.03f * ovRnd(), a = 0.10f + 0.15f * ovRnd();
            float c = (i & 1) ? 1.0f : 0.0f;
            ovRect(uView, uTint, x, y, sz, sz, 0, c, c, c, a);
        }
    }

    // viewfinder corners
    for (int k = 0; k < 4; k++) {
        float sx = (k & 1) ? 1.0f : -1.0f, sy = (k & 2) ? 1.0f : -1.0f;
        ovRect(uView, uTint, sx * 3.65f, sy * 2.2f, 0.5f, 0.05f, 0, 1.0f, 0.97f, 0.80f, 0.6f);
        ovRect(uView, uTint, sx * 3.9f, sy * 1.95f, 0.05f, 0.5f, 0, 1.0f, 0.97f, 0.80f, 0.6f);
    }

    // REC: a red dot that blinks, and the three letters made of little bars
    if (((fr / 30) & 1) == 0) {
        ovRect(uView, uTint, -3.5f, 1.95f, 0.17f, 0.17f, 0, 1.0f, 0.12f, 0.08f, 0.95f); // (a square and a turned square make a round dot)
        ovRect(uView, uTint, -3.5f, 1.95f, 0.17f, 0.17f, 0.7854f, 1.0f, 0.12f, 0.08f, 0.95f);
    }
    {
        // each bar: x, y, width, height from the middle of its letter (a letter is 0.15 x 0.22)
        static const float R[6][4] = {{-0.052f, 0, 0.045f, 0.22f}, {0, 0.088f, 0.15f, 0.045f}, {0, 0.0f, 0.15f, 0.045f}, {0.052f, 0.044f, 0.045f, 0.1f},
                                      {0.032f, -0.05f, 0.04f, 0.055f}, {0.064f, -0.094f, 0.04f, 0.046f}};
        static const float E[4][4] = {{-0.052f, 0, 0.045f, 0.22f}, {0, 0.088f, 0.15f, 0.045f}, {-0.005f, 0, 0.12f, 0.04f}, {0, -0.088f, 0.15f, 0.045f}};
        static const float C[3][4] = {{-0.052f, 0, 0.045f, 0.22f}, {0, 0.088f, 0.15f, 0.045f}, {0, -0.088f, 0.15f, 0.045f}};
        for (int i = 0; i < 6; i++) ovRect(uView, uTint, -3.27f + R[i][0], 1.95f + R[i][1], R[i][2], R[i][3], 0, 1.0f, 0.97f, 0.80f, 0.85f);
        for (int i = 0; i < 4; i++) ovRect(uView, uTint, -3.05f + E[i][0], 1.95f + E[i][1], E[i][2], E[i][3], 0, 1.0f, 0.97f, 0.80f, 0.85f);
        for (int i = 0; i < 3; i++) ovRect(uView, uTint, -2.83f + C[i][0], 1.95f + C[i][1], C[i][2], C[i][3], 0, 1.0f, 0.97f, 0.80f, 0.85f);
    }
}

// Song numbers on the sound chip: 0 = Glass Skies, 1 = 2000s Again, 2 = Backrooms hum, 3 = Song 3
static int musWanted(void) { return bkHere && humPcm ? 2 : musicSong == 2 && mus3Pcm ? 3 : musicSong == 1 && mus2Pcm ? 1 : 0; }
static const char *musName(void) { return musicSong == 2 && mus3Pcm ? MUS3_TRACK : musicSong == 1 && mus2Pcm ? MUS2_TRACK : MUS_TRACK; }
static int musSongReady(int song) { return song == 3 ? mus3Pcm != NULL : song == 2 ? humPcm != NULL : song == 1 ? mus2Pcm != NULL : musReady; }

// Start the sound chip, load the recorded song and begin making the other one in the background
static void musicInit(void)
{
    musDsp = R_SUCCEEDED(ndspInit()); // needs sdmc:/3ds/dspfirm.cdc (made by the DSP1 app)
    if (!musDsp) { musWhy = 1; return; }
    musPcm = (short *)linearAlloc(MUS_N * sizeof(short));
    if (!musPcm) { ndspExit(); musDsp = 0; musWhy = 2; return; }
    mus2N = song2_bin_size / sizeof(short);
    mus2Pcm = mus2N > 0 ? (short *)linearAlloc(mus2N * sizeof(short)) : NULL;
    if (mus2Pcm) {
        memcpy(mus2Pcm, song2_bin, mus2N * sizeof(short));
        DSP_FlushDataCache(mus2Pcm, mus2N * sizeof(short));
    }
    mus3N = song3_bin_size / sizeof(short);
    mus3Pcm = mus3N > 100 ? (short *)linearAlloc(mus3N * sizeof(short)) : NULL;
    if (mus3Pcm) {
        memcpy(mus3Pcm, song3_bin, mus3N * sizeof(short));
        DSP_FlushDataCache(mus3Pcm, mus3N * sizeof(short));
    }
    humMake();
    screamMake();
    sfxMake();
    ndspSetOutputMode(NDSP_OUTPUT_STEREO);
    ndspChnReset(0);
    ndspChnSetInterp(0, NDSP_INTERP_LINEAR);
    ndspChnSetRate(0, MUS_SR);
    ndspChnSetFormat(0, NDSP_FORMAT_MONO_PCM16);
    ndspChnReset(1); // the jumpscare screech
    ndspChnSetInterp(1, NDSP_INTERP_LINEAR);
    ndspChnSetRate(1, MUS_SR);
    ndspChnSetFormat(1, NDSP_FORMAT_MONO_PCM16);
    {
        float mix[12] = {0};
        mix[0] = mix[1] = 1.0f;
        ndspChnSetMix(1, mix);
    }
    for (int ch = 2; ch <= 3; ch++) { // 2: bottle / door sounds, 3: heartbeat
        float mix[12] = {0};
        mix[0] = mix[1] = 1.0f;
        ndspChnReset(ch);
        ndspChnSetInterp(ch, NDSP_INTERP_LINEAR);
        ndspChnSetRate(ch, MUS_SR);
        ndspChnSetFormat(ch, NDSP_FORMAT_MONO_PCM16);
        ndspChnSetMix(ch, mix);
    }
    s32 prio = 0x30;
    svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
    prio = prio + 1 > 0x3F ? 0x3F : prio + 1; // a bit lower than the game, so the game never slows down
    musThread = threadCreate(musGenThread, NULL, 64 * 1024, prio, -2, false);
    if (!musThread) musGenThread(NULL); // could not make a thread: build it right now instead
}

// Put a song on the sound chip, looping from the start (silent until it fades in)
static void musStart(int song)
{
    if (song == 0) DSP_FlushDataCache(musPcm, MUS_N * sizeof(short));
    memset(&musWave, 0, sizeof(musWave));
    musWave.data_vaddr = song == 3 ? mus3Pcm : song == 2 ? humPcm : song ? mus2Pcm : musPcm;
    musWave.nsamples = song == 3 ? mus3N : song == 2 ? HUM_N : song ? mus2N : MUS_N;
    musWave.looping = true;
    float mix[12] = {0};
    ndspChnSetMix(0, mix);
    ndspChnWaveBufAdd(0, &musWave);
    musCur = song;
    musVol = 0;
    musVolSet = 0;
    musPaused = -1;
}

// Once per frame: change songs when asked, and fade in / out
static void musicUpdate(void)
{
    if (!musDsp) return;
    int want = musWanted();
    int change = musCur != want;
    if (change && (musCur < 0 || musVol <= 0.0f)) { // the old song has faded away: swap
        if (musCur >= 0) { ndspChnWaveBufClear(0); musCur = -1; }
        if (musSongReady(want)) { musStart(want); change = 0; }
    }
    if (musCur < 0) return;
    float target = musicOn && !change ? 0.85f : 0.0f;
    musVol += (target - musVol) * (target > 0 ? 0.03f : 0.08f);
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
        ndspChnWaveBufClear(1);
        ndspChnWaveBufClear(2);
        ndspChnWaveBufClear(3);
        ndspExit();
    }
    if (pickPcm) { linearFree(pickPcm); pickPcm = NULL; }
    if (lockPcm) { linearFree(lockPcm); lockPcm = NULL; }
    if (openPcm) { linearFree(openPcm); openPcm = NULL; }
    if (beatPcm) { linearFree(beatPcm); beatPcm = NULL; }
    if (screamPcm) { linearFree(screamPcm); screamPcm = NULL; }
    if (musPcm) { linearFree(musPcm); musPcm = NULL; }
    if (mus2Pcm) { linearFree(mus2Pcm); mus2Pcm = NULL; }
    if (mus3Pcm) { linearFree(mus3Pcm); mus3Pcm = NULL; }
    if (humPcm) { linearFree(humPcm); humPcm = NULL; }
    musCur = -1;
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
static const UiFont fontT = {fontTitleG, fontTitleBits, FONTTITLE_H}; // big title font, drawn at its own size so it stays sharp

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
enum { UI_PLAY, UI_EDIT, UI_HELP, UI_QUIT, UI_CHAR, UI_TITLE, UI_SHOP, UI_NPC, UI_BAR, UI_BUILD, UI_MULTI, UI_CARS, UI_DAILY, UI_GAMES, UI_SEEDS, UI_GEMS };
enum { ACT_NONE, ACT_ENTER, ACT_EXIT, ACT_CUSTOMIZE, ACT_QUIT, ACT_EDIT_DONE, ACT_START, ACT_STAND };
enum { B_CUSTOMIZE = 0, B_ENTER, B_AUTORUN, B_CONTROLS, B_QUIT, B_QUIT_YES, B_QUIT_NO, B_HELP_BACK, B_DONE,
       B_TAB, B_CARD = B_TAB + 6, B_ROTL = B_CARD + 6, B_ROTR, B_DEL, B_NEXT, B_MAP, B_CARD_PAGE,
       B_SW_WALL, B_SW_FLOOR = B_SW_WALL + NSTY, B_SW_CEIL = B_SW_FLOOR + NSTY, B_SW_PAGE = B_SW_CEIL + 6,
       B_GFX_STD = B_SW_PAGE + 1, B_GFX_HD, B_GFX_LOW,
       B_CH_OPEN, B_CH_DONE, B_CH_TAB, B_CH_PART = B_CH_TAB + 4, B_CH_MODE = B_CH_PART + 6, B_CH_MIRROR = B_CH_MODE + 3,
       B_CH_MINUS, B_CH_PLUS = B_CH_MINUS + 4, B_CH_RESET = B_CH_PLUS + 4, B_CH_TGT, B_CH_SW = B_CH_TGT + 6,
       B_CH_SLOT = B_CH_SW + NPAL, B_CH_PREV = B_CH_SLOT + W_N, B_CH_NEXT, B_CH_SWING, B_CH_WALK, B_CH_RANDOM, B_CH_PAGE, B_CH_GLOSSM, B_CH_GLOSSP, B_CH_MORE,
       B_SHOP, B_INV, B_MUSIC, B_NAME, B_BIO, B_GFX_TOGGLE, B_START, B_MULTI, B_ACCT_NAME, B_ACCT_PASS, B_ACCT_CREATE, B_ACCT_LOGIN, B_INTRO_NEXT, B_INTRO_SKIP, B_DISCORD, B_DISCORD_CLOSE,
       B_SHOP_BACK, B_SHOP_CARD, B_SHOP_BUY = B_SHOP_CARD + SHOP_N,
       B_NPC_BACK, B_NPC_ADD, B_NPC_PREV, B_NPC_NEXT, B_NPC_EDIT, B_NPC_NAME, B_NPC_SAY, B_NPC_MODE, B_NPC_MOVE, B_NPC_DEL, B_HOT,
       B_BAR_X = B_HOT + 9, B_BAR_TALK, B_BAR_DRINKS, B_BAR_FOODS, B_BAR_BACK, B_BAR_ITEM,
       B_HB_BACK = B_BAR_ITEM + 8, B_HB_RESET, B_HB_TAB, B_HB_OPT = B_HB_TAB + 4,
       B_MP_OPEN = B_HB_OPT + HC_N * 16, B_MP_HOST, B_MP_JOIN, B_MP_BACK, B_MP_PLAY, B_MP_LEAVE, B_MP_ROOM, B_MP_FIND = B_MP_ROOM + 4, B_MP_HOME, B_MP_VISIT,
       B_CAR_BACK = B_MP_VISIT + MAX_PEERS, B_CAR_BUY, B_CAR_RIDE, B_MANN_G, B_MANN_B, B_MS_OPEN, B_MS_BODY, B_MS_RESET, B_MS_STEP, B_MS_END = B_MS_STEP + 6, B_DAILY, B_DAILY_BACK, B_DAILY_CLAIM, B_GM_X, B_GM_SEARCH, B_GM_CARD, B_SEED_BACK = B_GM_CARD + 3, B_SEED_ROW, B_SEED_BUY = B_SEED_ROW + GD_KINDS, B_GEM_X = B_SEED_BUY + GD_KINDS, B_GEM_BOARD, B_GEM_NEW, B_RACE_QUIT, B_RACE_AGAIN };

typedef struct { int score, inside, hint, npc; } UiCtx; // hint: 0 nothing, 1 house door, 2 doormat, 6 an NPC (npc = its number + 1), 3 mall door, 4 mall doormat, 7 swimming, 8 a bar stool, 9 a plaza bench, 10 sitting on a bench, 14 in the Aero Dome
static UiCtx uic, uicPrev;
static int uiStylePage; // style tab: 0 = plain colours, 1 = wallpapers
static int uiMode = UI_TITLE, uiTab, uiPressed = -1, uiBaseDirty = 1, uiDyn = 1, autoRun;
static int uiFrameN, uiLastTx, uiLastTy, toastT, uiCardItem[6], uiCardN, uiCardPage[5];
static float dragDX, dragDZ;
static int chTab, chPart, chMode, chColTgt, chWSlot, stepHold; // character screen
static int chNpc = -1; // >= 0 while the character screen is editing that NPC instead of your own character
static int chMann = -1; // >= 0 while it is editing a glass mannequin of the mall (0 she, 1 he)
#define CH_OTHER (chNpc >= 0 || chMann >= 0) // editing somebody else's body
static int wearAvail(int i) { return CH_OTHER || wearOwned(i); } // NPCs and mannequins can wear everything
static int styleAvail(int i, int v) { return v == 0 || i != W_SHADES || CH_OTHER || shadeOwned(v); }
static int randomStyle(int i) // nothing, or one of the styles you may wear
{
    int ok[SHADE_N + 1], n = 0;
    for (int v = 1; v < wearCount[i]; v++) if (styleAvail(i, v)) ok[n++] = v;
    return n && rand() % 2 ? ok[rand() % n] : 0;
}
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

// ---- Daily tasks: three new tasks every day (by the console's clock) and a Daily Gift that is different every day ----
// Finish a task and you get bubbles at once. Finish all three and you can claim the Daily Gift.
// The gift goes round a 7-day cycle (it grows while you come back every day; miss a day and it starts again):
//   day 1: 100 bubbles, 2: 150, 3: a free shop item, 4: 200, 5: 300, 6: another free shop item, 7: the Aero Outfit (only once; after that 600 bubbles).
#define DAILY_FILE SAVE_DIR "/daily.sav"
#define DT_N 3
#define GIFT_DAYS 7
enum { DK_POP, DK_WALK, DK_JUMP, DK_EMOTE, DK_SWIM, DK_BLOW, DK_NPC, DK_BENCH, DK_TREE, DK_BALL,
       DK_HOME, DK_MALL, DK_BEACH, DK_PLAZA, DK_GLOBE, DK_BACKROOMS, DK_GAMES, DK_N };
typedef struct { const char *fmt; short tg[3]; short pay; } DailyDef; // tg: how much for an easy / medium / hard day; pay: bubbles (x1, x1.5 or x2)
static const DailyDef dailyDef[DK_N] = {
    {"Pop %d bubbles", {25, 45, 70}, 30},
    {"Walk %d steps", {200, 350, 550}, 30},
    {"Jump %d times", {10, 20, 35}, 20},
    {"Play %d emotes (X)", {3, 5, 8}, 25},
    {"Swim for %d seconds", {20, 40, 70}, 30},
    {"Blow %d bubble puffs", {30, 60, 100}, 20},
    {"Talk to NPCs %d times", {2, 3, 4}, 25},
    {"Sit on a bench %d times", {2, 3, 4}, 25},
    {"Plant %d tree(s)", {1, 2, 2}, 40},
    {"Kick the beach ball %d times", {5, 10, 20}, 30},
    {"Visit your house", {1, 1, 1}, 20},
    {"Go into the mall", {1, 1, 1}, 20},
    {"Visit Bubble Beach", {1, 1, 1}, 25},
    {"Visit the Fountain Court", {1, 1, 1}, 25},
    {"Visit the Broken Globe", {1, 1, 1}, 25},
    {"Enter the Backrooms", {1, 1, 1}, 40},
    {"Open the Games menu", {1, 1, 1}, 40}};
static const int giftAmt[GIFT_DAYS] = {100, 150, 0, 200, 300, 0, 600}; // 0 = a free shop item (250 bubbles if you own them all)

static int dDay = -1;                   // the day these tasks are for (days since 1970 by the console clock)
static int dStreak, dLastClaim = -1;    // days in a row you claimed the gift, and the day of the last claim
#define GIFT_OUTFIT SHOP_N              // dGiftGot value: today's gift was the Aero Outfit
static int dClaimed, dGiftGot = -1, dGiftAmt, dTotal; // claimed today?, what today's gift was (shop item or -1), how many gifts so far
static int dKind[DT_N], dTarget[DT_N], dPay[DT_N], dProg[DT_N], dDone[DT_N];
static int dDirty, dSeen = -1;          // dSeen: the day whose tasks you have looked at (the "!" on the Daily button)

typedef struct { char magic[4]; int day, streak, lastClaim, claimed, giftGot, giftAmt, total; int prog[DT_N]; int done[DT_N]; } DailySave;

static int dailyToday(void) // today, by the console's own clock (it keeps local time)
{
    long long s = (long long)(osGetTime() / 1000ULL) - 2208988800LL;
    return s < 0 ? 0 : (int)(s / 86400);
}

static int dailySecsLeft(void)
{
    long long s = (long long)(osGetTime() / 1000ULL) - 2208988800LL;
    return s < 0 ? 0 : (int)(86400 - s % 86400);
}

static int dailySave(void)
{
    mkdir("sdmc:/3ds", 0777);
    mkdir(SAVE_DIR, 0777);
    FILE *f = fopen(DAILY_FILE, "wb");
    if (!f) return 0;
    DailySave sv;
    memset(&sv, 0, sizeof(sv));
    memcpy(sv.magic, "DLY1", 4);
    sv.day = dDay; sv.streak = dStreak; sv.lastClaim = dLastClaim; sv.claimed = dClaimed;
    sv.giftGot = dGiftGot; sv.giftAmt = dGiftAmt; sv.total = dTotal;
    for (int i = 0; i < DT_N; i++) { sv.prog[i] = dProg[i]; sv.done[i] = dDone[i]; }
    int ok = fwrite(&sv, sizeof(sv), 1, f) == 1;
    fclose(f);
    dDirty = 0;
    return ok;
}

static void dailyPlan(int day) // the same three tasks for everybody on the same day
{
    unsigned int h = (unsigned int)day * 2654435761u + 12345u;
    int n = 0, guard = 0;
    while (n < DT_N && guard++ < 200) {
        h = h * 1664525u + 1013904223u;
        int k = (int)((h >> 12) % DK_N), dup = 0, tier = (int)((h >> 5) % 3);
        for (int j = 0; j < n; j++) if (dKind[j] == k) dup = 1;
        if (dup) continue;
        dKind[n] = k;
        dTarget[n] = dailyDef[k].tg[tier];
        dPay[n] = dailyDef[k].pay * (2 + tier) / 2;
        n++;
    }
}

static void dailyNewDay(int day)
{
    dDay = day;
    dClaimed = 0; dGiftGot = -1; dGiftAmt = 0;
    for (int i = 0; i < DT_N; i++) dProg[i] = dDone[i] = 0;
    dailyPlan(day);
    dDirty = 1;
}

static void dailyLoad(void)
{
    DailySave sv;
    FILE *f = fopen(DAILY_FILE, "rb");
    int ok = 0;
    if (f) { ok = fread(&sv, sizeof(sv), 1, f) == 1 && memcmp(sv.magic, "DLY1", 4) == 0; fclose(f); }
    int today = dailyToday();
    if (ok) {
        dStreak = sv.streak < 0 ? 0 : sv.streak > 100000 ? 100000 : sv.streak;
        dLastClaim = sv.lastClaim;
        dTotal = sv.total < 0 ? 0 : sv.total > 1000000 ? 1000000 : sv.total;
    }
    if (ok && sv.day == today) { // the same day: carry on where you were
        dDay = today;
        dailyPlan(today);
        dClaimed = sv.claimed ? 1 : 0;
        dGiftGot = sv.giftGot >= -1 && sv.giftGot <= GIFT_OUTFIT ? sv.giftGot : -1;
        dGiftAmt = sv.giftAmt < 0 ? 0 : sv.giftAmt > COINS_MAX ? COINS_MAX : sv.giftAmt;
        for (int i = 0; i < DT_N; i++) {
            dDone[i] = sv.done[i] ? 1 : 0;
            dProg[i] = sv.prog[i] < 0 ? 0 : sv.prog[i] > dTarget[i] ? dTarget[i] : sv.prog[i];
            if (dDone[i]) dProg[i] = dTarget[i];
        }
    } else dailyNewDay(today);
}

static int dailyAllDone(void) { for (int i = 0; i < DT_N; i++) if (!dDone[i]) return 0; return 1; }
static int dailyStreakNow(void) { return (dLastClaim == dDay - 1 || dLastClaim == dDay) ? dStreak : 0; } // 0 when you missed a day
static int dailyGiftIdx(void) // which of the 7 gifts today is
{
    int s = dailyStreakNow() - (dClaimed ? 1 : 0);
    return (s < 0 ? 0 : s) % GIFT_DAYS;
}
static int dailyOutfitDay(int d) { return d == GIFT_DAYS - 1 && !(shopOwned & OUTFIT_BIT); } // day 7 gives the Aero Outfit, if you do not have it yet
static int dailyBadge(void) { return dSeen != dDay || (dailyAllDone() && !dClaimed); } // something new, or a gift to claim

static int dailyGiftItem(void) // the shop item today's gift would be (-1 = you own them all)
{
    int s = (int)((((unsigned int)dDay * 2246822519u) >> 8) % SHOP_N);
    for (int k = 0; k < SHOP_N; k++) {
        int i = (s + k) % SHOP_N;
        if (!itemOwned(&shopList[i])) return i;
    }
    return -1;
}

static void dailyTaskText(int i, char *out, size_t n) { snprintf(out, n, dailyDef[dKind[i]].fmt, dTarget[i]); }

static void dailyAdd(int kind, int n) // something happened in the game: count it for the tasks of today
{
    for (int i = 0; i < DT_N; i++) {
        if (dKind[i] != kind || dDone[i]) continue;
        dProg[i] += n;
        dDirty = 1;
        if (uiMode == UI_DAILY) uiBaseDirty = 1;
        if (dProg[i] >= dTarget[i]) {
            char m[64];
            dProg[i] = dTarget[i];
            dDone[i] = 1;
            coins = coins > COINS_MAX - dPay[i] ? COINS_MAX : coins + dPay[i];
            walletDirty = 1;
            dailySave();
            if (dailyAllDone()) snprintf(m, sizeof(m), "Task done +%d! Claim your Daily Gift", dPay[i]);
            else snprintf(m, sizeof(m), "Daily task done!  +%d bubbles", dPay[i]);
            uiToast(m);
            uiBaseDirty = 1;
        }
    }
}

static void dailyClaim(void)
{
    char m[64];
    if (dClaimed) { uiToast("Already claimed. Come back tomorrow!"); return; }
    if (!dailyAllDone()) { uiToast("Finish all 3 tasks to open the gift"); return; }
    int idx = dailyGiftIdx(), s = dailyStreakNow(), amt = giftAmt[idx], item = -1;
    if (amt == 0) {
        item = dailyGiftItem();
        if (item < 0) amt = 250;
    }
    if (idx == GIFT_DAYS - 1 && dailyOutfitDay(idx)) { // the 7th day: the Aero Outfit, once
        shopOwned |= OUTFIT_BIT;
        item = GIFT_OUTFIT; amt = 0;
        snprintf(m, sizeof(m), "You got the Aero Outfit!");
    } else if (item >= 0) {
        const ShopItem *it = &shopList[item];
        shopOwned |= it->style ? SHADE_BIT(it->style) : 1u << it->slot;
        snprintf(m, sizeof(m), "You got the %s!", it->name);
        amt = 0;
    } else {
        coins = coins > COINS_MAX - amt ? COINS_MAX : coins + amt;
        snprintf(m, sizeof(m), "You got %d bubbles!", amt);
    }
    dStreak = s + 1; dLastClaim = dDay; dClaimed = 1; dGiftGot = item; dGiftAmt = amt; dTotal++;
    walletDirty = 1;
    saveWallet();
    dailySave();
    uiToast(m);
    uiBaseDirty = 1;
}

// Called every frame from the game loop: works out what you did (walked, jumped, swam, went somewhere new ...)
static void dailyFrame(int inside, float px, float pz, float jump)
{
    static int lastIn = -1, lastBench = -1, lastTalk = 0, inBeach = 0, inPlaza = 0, inGlobe = 0, secT = 0;
    static float lpx = 0, lpz = 0, jmpPrev = 0, walkAcc = 0;
    static unsigned long long lastMs = 0;
    static int swimMs = 0;
    unsigned long long now = osGetTime();
    int dt = lastMs ? (int)(now - lastMs) : 0;
    lastMs = now;
    if (dt < 0 || dt > 250) dt = 0;

    if (++secT >= 120) { // new day? (and save now and then)
        secT = 0;
        int d = dailyToday();
        if (d != dDay) { dailyNewDay(d); if (uiMode == UI_DAILY) uiBaseDirty = 1; uiToast("A new day!  New daily tasks"); }
        else if (dDirty) dailySave();
    }
    if (uiMode == UI_TITLE) return;

    // going through a door / pad
    if (lastIn >= 0 && inside != lastIn && inside != 0) {
        if (inside == 1 && !netVisit) dailyAdd(DK_HOME, 1);
        else if (inside == 2) dailyAdd(DK_MALL, 1);
        else if (inside == 3) dailyAdd(DK_BACKROOMS, 1);
    }
    lastIn = inside;

    // walking
    float ddx = px - lpx, ddz = pz - lpz;
    float dist = sqrtf(ddx * ddx + ddz * ddz);
    lpx = px; lpz = pz;
    if (uiMode == UI_PLAY && dist > 0.001f && dist < 1.5f && benchSeat < 0) {
        walkAcc += dist;
        if (walkAcc >= 1.0f) { int w = (int)walkAcc; walkAcc -= w; dailyAdd(DK_WALK, w); }
    }
    // jumping
    if (jump > 0.0f && jmpPrev <= 0.0f && uiMode == UI_PLAY && !riding) dailyAdd(DK_JUMP, 1);
    jmpPrev = jump;
    // swimming (counted in whole seconds)
    if (swimming) {
        swimMs += dt;
        if (swimMs >= 1000) { int sec = swimMs / 1000; swimMs -= sec * 1000; dailyAdd(DK_SWIM, sec); }
    }
    // sitting on a bench, talking to an NPC
    if (benchSeat >= 0 && lastBench < 0) dailyAdd(DK_BENCH, 1);
    lastBench = benchSeat;
    if (talkT > 0 && !lastTalk) dailyAdd(DK_NPC, 1);
    lastTalk = talkT > 0;
    // places outdoors
    if (inside == 0) {
        float bx = px - BEACH_X, bz = pz - BEACH_Z, fx = px - PZ_X, fz = pz - PZ_Z, gx = px - GLOBE_X, gz = pz - GLOBE_Z;
        int b = bx * bx + bz * bz < 24.0f * 24.0f, p = fx * fx + fz * fz < (PZ_R - 1.0f) * (PZ_R - 1.0f), g = gx * gx + gz * gz < (GL_POOL_R + 5.0f) * (GL_POOL_R + 5.0f);
        if (b && !inBeach) dailyAdd(DK_BEACH, 1);
        if (p && !inPlaza) dailyAdd(DK_PLAZA, 1);
        if (g && !inGlobe) dailyAdd(DK_GLOBE, 1);
        inBeach = b; inPlaza = p; inGlobe = g;
    } else inBeach = inPlaza = inGlobe = 0;
}

// ---- Player profile (name and bio shown on the home screen) -------------------
#define PROFILE_FILE SAVE_DIR "/profile.sav"
#define NAME_MAX_LEN 12
#define BIO_MAX_LEN 40
static char profName[NAME_MAX_LEN + 4] = "mhycakes", profBio[BIO_MAX_LEN + 8] = "hello!";
#define PASS_MAX 16
static int acctOpen;           // title screen card: 1 = "Create account" (first time), 2 = "Log in" (an account with a password exists)
static int introStep = -1, introT, flashT; // welcome scene: which talk (-1 = not showing), frames into it, white flash when it ends
static char acctPass[PASS_MAX + 4]; // the password being typed (cleared as soon as it is used)
static u32 profPass;           // the saved password, scrambled (0 = this account has no password)
#define REMEMBER_MAGIC 0x52454D31u
static u32 profRemember;       // REMEMBER_MAGIC once the password has been typed on this 3DS (so it is only asked once)

static u32 passHash(const char *pw) // (a local lock for this 3DS, not bank-grade security)
{
    u32 h = 2166136261u;
    for (const char *t = "AeroLife:"; *t; t++) h = (h ^ (u8)*t) * 16777619u;
    for (; *pw; pw++) h = (h ^ (u8)*pw) * 16777619u;
    return h ? h : 1;
}

typedef struct { char magic[4]; char name[NAME_MAX_LEN + 4]; char bio[BIO_MAX_LEN + 8]; u32 pass; u32 remember; } ProfileSave; // (older saves end before "pass" / "remember")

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
    sv.pass = profPass;
    sv.remember = profRemember;
    fwrite(&sv, sizeof(sv), 1, f);
    fclose(f);
}

static void loadProfile(void)
{
    acctOpen = 1; introStep = 0; // no saved account yet: the welcome scene plays, then the title screen asks you to create one
    FILE *f = fopen(PROFILE_FILE, "rb");
    if (!f) return;
    ProfileSave sv;
    memset(&sv, 0, sizeof(sv));
    int ok = fread(&sv, 1, sizeof(sv), f) >= offsetof(ProfileSave, pass) && memcmp(sv.magic, "BHPR", 4) == 0;
    fclose(f);
    if (!ok) return;
    profPass = sv.pass;
    profRemember = sv.remember == REMEMBER_MAGIC ? REMEMBER_MAGIC : 0;
    introStep = -1;
    acctOpen = (profPass && !profRemember) ? 2 : 0; // (only asked until the password has been typed once)
    sv.name[sizeof(sv.name) - 1] = 0;
    sv.bio[sizeof(sv.bio) - 1] = 0;
    snprintf(profName, sizeof(profName), "%s", sv.name);
    snprintf(profBio, sizeof(profBio), "%s", sv.bio);
}

// The 3DS keyboard for a password (letters hide after a moment). Returns 1 when confirmed.
static int uiAskPassword(char *dst, int maxLen, const char *hint)
{
    SwkbdState kb;
    char tmp[160];
    memset(tmp, 0, sizeof(tmp));
    swkbdInit(&kb, SWKBD_TYPE_NORMAL, 2, maxLen);
    swkbdSetHintText(&kb, hint);
    swkbdSetPasswordMode(&kb, SWKBD_PASSWORD_HIDE_DELAY);
    swkbdSetValidation(&kb, SWKBD_NOTEMPTY, 0, 0);
    if (swkbdInputText(&kb, tmp, sizeof(tmp)) != SWKBD_BUTTON_CONFIRM) return 0;
    int n = 0;
    for (const unsigned char *p = (const unsigned char *)tmp; *p && n < maxLen; p++)
        if (*p >= 32 && *p < 127) dst[n++] = (char)*p;
    dst[n] = 0;
    return 1;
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

// =======================================================================
// Multiplayer: up to 4 players over 3DS local wireless (nearby, no server needed).
// One player hosts a room, the others join it. Everybody broadcasts a few small packets:
//   STATE (20 times a second): where you are and how you are posed
//   LOOK  (when it changes, and every 2 seconds): your name and your character
// Everyone keeps their own bubbles, house, furniture and NPCs. The time of day follows the host.
// =======================================================================
#define NET_WLANCOMM_ID 0x0C4E7A10u
#define NET_ID8 0
#define NET_CHANNEL 1
#define NET_PASS "AeroLife-room-1"
#define NET_MAGIC 0x4F524541u        // "AERO"
#define NET_VER 3
#define NET_MAX_ROOMS 4
#define NET_SEND_EVERY 3             // frames
#define NET_LOOK_EVERY 120
#define NET_HOUSE_EVERY 240
#define NET_TIMEOUT_MS 60000         // (long, because the on-screen keyboard pauses a player's game)
enum { NET_OFF, NET_HOST, NET_CLIENT };
enum { NJOB_NONE, NJOB_HOST, NJOB_SCAN, NJOB_JOIN, NJOB_FIND };
enum { NMOVE_NONE, NMOVE_VISIT, NMOVE_HOME, NMOVE_UNSTICK };
enum { NPK_STATE = 1, NPK_LOOK, NPK_BYE, NPK_HOUSE };
enum { NF_HIDDEN = 1, NF_BLOW = 2 };

typedef struct { u32 magic; u8 ver, type; u16 size; } NetHdr;
typedef struct {
    NetHdr h;
    float x, y, z, ang, dayT;
    s16 jArm, jLeg, swing, sink, pitch; // thousandths
    s16 em[P_N][3];                     // the pose of every part (emotes, swimming, sitting), thousandths
    u8 area, flags, pad[2];
    u32 house;                          // house: whose house you mean when area is "in the house"
} NetState;
typedef struct { NetHdr h; char name[NAME_MAX_LEN + 4]; LookCfg look; } NetLook;
typedef struct { u32 magic; u8 ver, pad[3]; char name[MAX_PEERS + 1][NAME_MAX_LEN + 4]; } NetBeacon; // what a room tells people who search: who is in it (the host first)
typedef struct { s8 type; u8 pad; s16 x, z, rot; } NetPiece;
typedef struct {
    NetHdr h;
    u8 hc[HC_N], style[3], pad;
    NetPiece piece[MAX_PLACED];         // positions in thousandths
} NetHouse;                             // a house: how it looks outside, and the room inside

typedef struct {
    int used, node, hasState, hasLook, hasHouse, bake, blowCool;
    u64 heard;
    char name[NAME_MAX_LEN + 4];
    NetState st;           // the newest news
    float x, y, z, ang;    // where it is drawn (eases towards the news)
    LookCfg look;
    NetHouse house;
} Peer;

static int netMode = NET_OFF, netJob = NJOB_NONE, netJoinSel, netMyNode, netFromTitle;
static int netSendLook, netTick, netPlaceMe;
static Peer peers[MAX_PEERS];
static udsBindContext netBind;
static udsNetworkStruct netRooms[NET_MAX_ROOMS];
static char netRoomName[NET_MAX_ROOMS][64];
static char netQuery[NAME_MAX_LEN + 4];   // the name you are searching for
static NetHouse netMyHouse, netOwnHouse;  // what you tell others / your own house, kept safe while you visit
static Placed netOwnPlaced[MAX_PLACED];
static int netSendHouse, netMove, netHouseDirty;
static char netVisitName[NAME_MAX_LEN + 4];
static NetBeacon netBeacon;               // (host) what the room is advertising now
static int netRoomN;
static char netMsg[64];
static NetLook netMyLook;
static NetState netMyState;
static int netHaveState;

static void netPackHouse(NetHouse *n) // your house as it is now
{
    memset(n, 0, sizeof(*n));
    memcpy(n->hc, hc, HC_N);
    n->style[0] = (u8)styleWall; n->style[1] = (u8)styleFloor; n->style[2] = (u8)styleCeil;
    for (int i = 0; i < MAX_PLACED; i++) {
        n->piece[i].type = placed[i].type;
        if (placed[i].type < 0) continue;
        n->piece[i].x = (s16)(placed[i].x * 1000.0f);
        n->piece[i].z = (s16)(placed[i].z * 1000.0f);
        n->piece[i].rot = (s16)(placed[i].rot * 1000.0f);
    }
}

static void netShowHouse(const NetHouse *n) // put a house into the world (the pictures are rebuilt in netBake)
{
    for (int i = 0; i < HC_N; i++) hc[i] = n->hc[i] < hcMax[i] ? n->hc[i] : hcDefault[i];
    styleWall = n->style[0] < NSTY ? n->style[0] : 0;
    styleFloor = n->style[1] < NSTY ? n->style[1] : 0;
    styleCeil = n->style[2] < 6 ? n->style[2] : 0;
    for (int i = 0; i < MAX_PLACED; i++) {
        const NetPiece *q = &n->piece[i];
        placed[i].type = q->type >= 0 && q->type < FURN_COUNT ? q->type : -1;
        if (placed[i].type < 0) continue;
        placed[i].x = q->x * 0.001f; placed[i].z = q->z * 0.001f; placed[i].rot = q->rot * 0.001f;
        furnClamp(i);
    }
    selSlot = -1;
    netHouseDirty = 1;
}

static void netBeginVisit(const Peer *p)
{
    if (!p->used || !p->hasHouse) return;
    if (!netVisit) { // put your own house somewhere safe first
        netPackHouse(&netOwnHouse);
        memcpy(netOwnPlaced, placed, sizeof(placed)); // (exactly, without rounding)
    }
    netVisit = p->node;
    snprintf(netVisitName, sizeof(netVisitName), "%s", p->name);
    netShowHouse(&p->house);
    netMove = NMOVE_VISIT;
    talkT = 0;
    uiBaseDirty = 1;
}

static void netEndVisit(void) // your own house comes back
{
    if (!netVisit) return;
    netShowHouse(&netOwnHouse);
    memcpy(placed, netOwnPlaced, sizeof(placed));
    netVisit = 0;
    netMove = NMOVE_HOME;
    uiBaseDirty = 1;
}

static int netHouseNow(void) { return netVisit ? netVisit : netMyNode; } // whose house you would walk into

static int netSameSpace(const Peer *p, int area) { return p->st.area == area && (area != 1 || p->st.house == netHouseNow()); }

static int netPeerCount(void)
{
    int n = 0;
    for (int k = 0; k < MAX_PEERS; k++) if (peers[k].used && peers[k].hasLook) n++;
    return n;
}

static void netSay(const char *m) { snprintf(netMsg, sizeof(netMsg), "%s", m); uiBaseDirty = 1; }

static void netSendRaw(void *pk, int type, size_t size)
{
    NetHdr *h = (NetHdr *)pk;
    h->magic = NET_MAGIC; h->ver = NET_VER; h->type = (u8)type; h->size = (u16)size;
    udsSendTo(UDS_BROADCAST_NETWORKNODEID, NET_CHANNEL, UDS_SENDFLAG_Default, pk, size); // (a lost packet is fine: another follows)
}

static void netReset(void)
{
    netEndVisit();
    memset(peers, 0, sizeof(peers)); // (their meshes are freed in netBake, when the GPU is not using them)
    netTick = 0; netSendLook = 1; netHaveState = 0; netPlaceMe = 0;
    netSendHouse = 1;
    memset(&netMyHouse, 0, sizeof(netMyHouse));
    memset(&netMyLook, 0, sizeof(netMyLook));
}

static Peer *netFindPeer(int node)
{
    for (int k = 0; k < MAX_PEERS; k++) if (peers[k].used && peers[k].node == node) return &peers[k];
    return NULL;
}

static void netLeave(void)
{
    if (netMode == NET_OFF) return;
    NetHdr bye;
    netSendRaw(&bye, NPK_BYE, sizeof(bye));
    svcSleepThread(30000000LL); // give the goodbye a moment to go out
    if (netMode == NET_HOST) udsDestroyNetwork();
    else udsDisconnectNetwork();
    udsUnbind(&netBind);
    udsExit();
    netMode = NET_OFF;
    aptSetSleepAllowed(true);
    netReset();
}

static int netStart(void) // turns the wireless service on
{
    if (R_FAILED(udsInit(0x3000, NULL))) {
        netSay("Wireless failed. Is the wireless switch on?");
        return 0;
    }
    return 1;
}

static void netConnected(int mode)
{
    udsConnectionStatus cs;
    netReset();
    netMode = mode;
    netMyNode = mode == NET_HOST ? UDS_HOST_NETWORKNODEID : 0;
    if (R_SUCCEEDED(udsGetConnectionStatus(&cs))) netMyNode = cs.cur_NetworkNodeID;
    netPlaceMe = netFromTitle;
    aptSetSleepAllowed(false); // closing the lid would drop the room
}

static void netAdvertise(void) // (host) tell searchers who is in the room
{
    NetBeacon bc;
    memset(&bc, 0, sizeof(bc));
    bc.magic = NET_MAGIC; bc.ver = NET_VER;
    snprintf(bc.name[0], sizeof(bc.name[0]), "%s", profName);
    int n = 1;
    for (int k = 0; k < MAX_PEERS; k++)
        if (peers[k].used && peers[k].hasLook) snprintf(bc.name[n++], sizeof(bc.name[0]), "%s", peers[k].name);
    if (memcmp(&bc, &netBeacon, sizeof(bc)) == 0) return;
    netBeacon = bc;
    udsSetApplicationData(&netBeacon, sizeof(netBeacon));
}

static int netNameHas(const char *name, const char *part) // is "part" somewhere in the name? (capitals don't matter)
{
    for (; *name; name++) {
        int i = 0;
        while (part[i] && tolower((unsigned char)name[i]) == tolower((unsigned char)part[i])) i++;
        if (!part[i]) return 1;
    }
    return 0;
}

static void netDoHost(void)
{
    if (!netStart()) return;
    udsNetworkStruct nw;
    udsGenerateDefaultNetworkStruct(&nw, NET_WLANCOMM_ID, NET_ID8, MAX_PEERS + 1);
    Result r = udsCreateNetwork(&nw, NET_PASS, sizeof(NET_PASS), &netBind, NET_CHANNEL, UDS_DEFAULT_RECVBUFSIZE);
    if (R_FAILED(r)) {
        char b[64];
        snprintf(b, sizeof(b), "Could not host (error %08lX)", (unsigned long)r);
        udsExit();
        netSay(b);
        return;
    }
    netConnected(NET_HOST);
    memset(&netBeacon, 0, sizeof(netBeacon));
    netAdvertise();
    netSay("Room open! Friends can tap Join now.");
}

static void netDoScan(const char *want) // want = a player's name to look for, or NULL for every room
{
    netRoomN = 0;
    if (!netStart()) return;
    const size_t bufSize = 0x4000;
    void *buf = malloc(bufSize);
    if (!buf) { udsExit(); netSay("Not enough memory to search"); return; }
    for (int tryN = 0; tryN < 4 && netRoomN == 0; tryN++) {
        udsNetworkScanInfo *found = NULL;
        size_t total = 0;
        memset(buf, 0, bufSize);
        Result r = udsScanBeacons(buf, bufSize, &found, &total, NET_WLANCOMM_ID, NET_ID8, NULL, false);
        if (R_SUCCEEDED(r) && found) {
            for (size_t i = 0; i < total && netRoomN < NET_MAX_ROOMS; i++) {
                NetBeacon bc;
                size_t got = 0;
                memset(&bc, 0, sizeof(bc));
                if (R_FAILED(udsGetNetworkStructApplicationData(&found[i].network, &bc, sizeof(bc), &got))) continue;
                if (got != sizeof(bc) || bc.magic != NET_MAGIC || bc.ver != NET_VER) continue;
                for (int m = 0; m <= MAX_PEERS; m++) bc.name[m][NAME_MAX_LEN] = 0;
                int who = 0;
                if (want) {
                    for (who = 0; who <= MAX_PEERS; who++) if (bc.name[who][0] && netNameHas(bc.name[who], want)) break;
                    if (who > MAX_PEERS) continue; // not in this room
                }
                netRooms[netRoomN] = found[i].network;
                if (who) snprintf(netRoomName[netRoomN], sizeof(netRoomName[0]), "%s (with %s)", bc.name[who], bc.name[0]);
                else snprintf(netRoomName[netRoomN], sizeof(netRoomName[0]), "%s's room", bc.name[0]);
                netRoomN++;
            }
        }
        free(found);
        if (netRoomN == 0) svcSleepThread(250000000LL);
    }
    free(buf);
    udsExit();
    if (!want) netSay(netRoomN ? "Tap a room to join it" : "No rooms found. Is your friend hosting?");
    else {
        char b[64];
        snprintf(b, sizeof(b), netRoomN ? "Found \"%s\". Tap to join." : "Nobody nearby is called \"%s\"", want);
        netSay(b);
    }
}

static void netDoJoin(int i)
{
    if (i < 0 || i >= netRoomN || !netStart()) return;
    Result r = -1;
    for (int tryN = 0; tryN < 3 && R_FAILED(r); tryN++)
        r = udsConnectNetwork(&netRooms[i], NET_PASS, sizeof(NET_PASS), &netBind, UDS_BROADCAST_NETWORKNODEID,
                              UDSCONTYPE_Client, NET_CHANNEL, UDS_DEFAULT_RECVBUFSIZE);
    if (R_FAILED(r)) {
        udsExit();
        netRoomN = 0;
        netSay("Could not join. The room may be full or gone.");
        return;
    }
    netConnected(NET_CLIENT);
    netRoomN = 0;
    netSay("You are in! Tap Play, or Visit a friend.");
}

// The slow wireless calls run here, one frame after the "please wait" message is on the screen
static void netRunJob(void)
{
    int job = netJob;
    netJob = NJOB_NONE;
    if (job == NJOB_HOST) netDoHost();
    else if (job == NJOB_SCAN) netDoScan(NULL);
    else if (job == NJOB_FIND) {
        netRoomN = 0;
        if (uiAskText(netQuery, NAME_MAX_LEN, "Player name to search for", 1)) netDoScan(netQuery);
        else netSay("Search cancelled");
        uiBaseDirty = 1;
    }
    else if (job == NJOB_JOIN) netDoJoin(netJoinSel);
}

static void netOpenScreen(void)
{
    netFromTitle = uiMode == UI_TITLE;
    uiMode = UI_MULTI;
    netRoomN = 0;
    netSay(netMode == NET_OFF ? "Nearby play: stay close to your friends." : "Tap Visit to see a friend's house");
}

static void netCloseScreen(void)
{
    uiMode = netFromTitle ? UI_TITLE : UI_PLAY;
    netRoomN = 0;
    uiBaseDirty = 1;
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
enum { IT_NONE, IT_BLOWER, IT_NPC, IT_HOUSE, IT_CAR, IT_TREE, IT_N };
static unsigned char hotItem[9] = {IT_BLOWER, IT_NPC, IT_HOUSE, IT_TREE}; // bubble blower, NPC Book, House Builder, Tree Planter
static int hotSel;                             // which slot is held (0..8)
static const char *const itemHint[IT_N] = {"", "Bubble Blower: hold X to blow bubbles", "NPC Book: add and customize NPCs", "House Builder: build your own house", "Bubble Car: press X to hop on or off", "Tree Planter: X plants or removes a tree"};
static int carOwned(void) { return (shopOwned & CAR_BIT) != 0; }

// Once you own the Bubble Car it sits in the first free hotbar slot
static void carGiveSlot(void)
{
    if (!carOwned()) return;
    for (int i = 0; i < 9; i++) if (hotItem[i] == IT_CAR) return;
    for (int i = 0; i < 9; i++) if (hotItem[i] == IT_NONE) { hotItem[i] = IT_CAR; uiBaseDirty = 1; return; }
}

// A clear bubble with a green seat on top
static void uiIconCar(float cx, float cy)
{
    uiDisc(cx, cy + 2, 9, WHITE, RGB(120, 215, 255), 80, 170, 0);
    uiDisc(cx, cy + 2, 9, RGB(210, 250, 255), RGB(40, 150, 245), 255, 255, 1.8f);
    uiDisc(cx - 3.5f, cy - 1.5f, 2.2f, WHITE, WHITE, 230, 230, 0);
    uiBox((int)cx - 6, (int)cy - 11, (int)cx + 6, (int)cy - 6, 2.5f, RGB(160, 250, 120), RGB(30, 160, 50), 255, 255, 0);
    uiLine(cx + 5, cy - 9, cx + 7, cy - 14, 1.6f, WHITE, 255);
}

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

// A little house with a blue roof for the House Builder
static void uiIconBuild(float cx, float cy)
{
    uiBox((int)cx - 8, (int)cy - 1, (int)cx + 8, (int)cy + 10, 3, WHITE, RGB(200, 225, 255), 255, 255, 0);
    uiTri(cx - 12, cy - 0.5f, cx, cy - 11, cx + 12, cy - 0.5f, RGB(40, 150, 250), 255);
    uiBox((int)cx - 2, (int)cy + 3, (int)cx + 3, (int)cy + 10, 1, RGB(60, 160, 250), RGB(30, 110, 230), 255, 255, 0);
}

// A little tree for the Tree Planter
static void uiIconTree(float cx, float cy)
{
    uiLine(cx, cy + 11, cx, cy, 3.0f, RGB(120, 80, 40), 255);
    uiDisc(cx - 5, cy - 1, 5.5f, RGB(130, 230, 70), RGB(30, 140, 40), 255, 255, 0);
    uiDisc(cx + 5, cy - 1, 5.5f, RGB(130, 230, 70), RGB(30, 140, 40), 255, 255, 0);
    uiDisc(cx, cy - 6, 7, RGB(190, 250, 100), RGB(50, 165, 45), 255, 255, 0);
}

// X with the Tree Planter: a tree just in front of you is removed, otherwise a new one is planted there
static void treeUse(float px, float pz, float angle)
{
    float x = px + sinf(angle) * 2.4f, z = pz + cosf(angle) * 2.4f;
    int hit = -1;
    float best = 1.7f * 1.7f;
    for (int i = 0; i < treeN; i++) {
        float d = (x - trees[i].x) * (x - trees[i].x) + (z - trees[i].z) * (z - trees[i].z);
        if (d < best) { best = d; hit = i; }
    }
    if (hit >= 0) {
        treeN--;
        trees[hit] = trees[treeN];
        treeY[hit] = treeY[treeN];
        uiToast(saveTrees() ? "Tree removed" : "Tree removed (could not save)");
        return;
    }
    if (treeN >= TREE_MAX) { uiToast("You have 40 trees. Remove one first"); return; }
    // not on paths, buildings, sand or water, not where you start the game, not on top of an NPC
    int bad = !inWorld(x, z) || inZone(x, z) || blocked(x, z) || pzNear(x, z, 0.0f, 2.0f, 1.8f);
    for (int i = 0; i < npcN && !bad; i++)
        if (npcRec[i].area == 0 && pzNear(x, z, npcRt[i].x, npcRt[i].z, 1.4f)) bad = 1;
    if (bad) { uiToast("A tree can't grow there"); return; }
    for (int i = 0; i < treeN; i++)
        if (pzNear(x, z, trees[i].x, trees[i].z, 2.5f)) { uiToast("Too close to another tree"); return; }
    TreeRec r = {x, z, rnd() * 6.28f, 0.85f + rnd() * 0.3f};
    trees[treeN] = r;
    treeY[treeN++] = groundMeshY(x, z);
    uiToast(saveTrees() ? "Tree planted!" : "Tree planted (could not save)");
    dailyAdd(DK_TREE, 1);
}

static void uiHotItem(int i, float cx, float cy)
{
    if (hotItem[i] == IT_BLOWER) uiIconBlower(cx, cy);
    else if (hotItem[i] == IT_NPC) uiIconNpc(cx, cy);
    else if (hotItem[i] == IT_HOUSE) uiIconBuild(cx, cy);
    else if (hotItem[i] == IT_CAR) uiIconCar(cx, cy);
    else if (hotItem[i] == IT_TREE) uiIconTree(cx, cy);
}

// ---- Backrooms touch screen: dark yellow wallpaper, a REC timer, the Almond Water you found and the EXIT door ----
// (only shown while you are in the Backrooms; everywhere else the normal screen is used)
#define BK_CREAM RGB(245, 232, 160)
#define BK_TXT RGB(236, 228, 196)

static void uiTextBold(const UiFont *f, int x, int y, const char *s, u32 col) // the same text drawn twice, one pixel apart
{
    uiText(f, x, y, s, col, 255);
    uiText(f, x + 1, y, s, col, 255);
}

static void uiTextBoldC(const UiFont *f, int cx, int y, const char *s, u32 col)
{
    uiTextBold(f, cx - (uiTextW(f, s) + 1) / 2, y, s, col);
}

static void uiBkPanel(int x0, int y0, int x1, int y1)
{
    uiBox(x0, y0, x1, y1, 5, bkLevel ? RGB(30, 32, 34) : RGB(36, 29, 12), bkLevel ? RGB(20, 22, 24) : RGB(24, 19, 8), 244, 244, 0);
    uiBox(x0, y0, x1, y1, 5, bkLevel ? RGB(112, 118, 122) : RGB(128, 106, 42), bkLevel ? RGB(84, 90, 94) : RGB(96, 80, 30), 215, 215, 1.0f);
}

// One bottle of Almond Water, centred on cx, from y = 82 down to y = 128
static void uiBkBottle(int cx, int got)
{
    u32 cap0 = got ? RGB(80, 180, 255) : RGB(52, 52, 46), cap1 = got ? RGB(30, 120, 230) : RGB(40, 40, 36);
    u32 body0 = got ? RGB(246, 238, 214) : RGB(76, 66, 40), body1 = got ? RGB(232, 222, 190) : RGB(64, 55, 32);
    u32 lab = got ? RGB(168, 108, 52) : RGB(84, 64, 34);
    uiBox(cx - 7, 88, cx + 7, 99, 4, body0, body1, 255, 255, 0);    // neck and shoulders
    uiBox(cx - 11, 93, cx + 11, 128, 5, body0, body1, 255, 255, 0); // body
    uiBox(cx - 11, 106, cx + 11, 119, 0, lab, lab, 255, 255, 0);    // brown label
    uiBox(cx - 6, 82, cx + 6, 89, 2, cap0, cap1, 255, 255, 0);      // blue cap
}

static void uiDynPlayBk(void)
{
    char buf[40];

    // REC timer, top right
    int sec = bkRecT / 1000;
    snprintf(buf, sizeof(buf), "REC %02d:%02d", (sec / 60) % 100, sec % 60);
    int tx = 305 - uiTextW(&fontS, buf);
    uiText(&fontS, tx, 16, buf, BK_TXT, 255);
    uiDisc(tx - 10, 23, 8, RGB(255, 40, 30), RGB(255, 40, 30), 40, 0, 0); // a little glow
    uiDisc(tx - 10, 23, 5, RGB(255, 80, 70), RGB(215, 20, 20), 255, 255, 0);

    // sprint stamina: a pale bar that shrinks while you run, and turns red when you are low or out of breath
    {
        int w = (int)(bkStam * 180.0f);
        int low = bkTired || bkStam < 0.25f;
        if (w >= 3) {
            u32 c0 = low ? RGB(255, 140, 100) : RGB(255, 250, 190), c1 = low ? RGB(225, 60, 40) : RGB(250, 238, 150);
            uiBox(70, 44, 70 + w, 52, 4, c0, c1, 255, 255, 0);
        }
    }

    // Almond Water: three bottles, dark until you have found them
    for (int i = 0; i < ALMOND_N; i++) uiBkBottle(45 + i * 36, i < almondGot);

    // EXIT door
    if (almondGot >= ALMOND_N) {
        uiTextBoldC(&fontB, 239, 79, "OPEN", RGB(105, 232, 105));
        uiTextBoldC(&fontB, 239, 113, "RUN!", RGB(232, 66, 52));
    } else {
        uiTextBoldC(&fontB, 239, 79, "LOCKED", RGB(228, 72, 56));
        uiTextBoldC(&fontB, 239, 110, "...", BK_CREAM);
    }

    // what to do now (or a message like "Locked. Find all the Almond Water.")
    uiTextClip(&fontS, 160 - uiTextW(&fontS, toastT > 0 ? toastMsg : bkHintText) / 2, 215, toastT > 0 ? toastMsg : bkHintText, 296, BK_TXT);
}

static void uiBasePlayBk(void)
{
    // dark yellow wallpaper: stripes, light at the top middle, dark in the corners
    for (int y = 0; y < UI_H; y++)
        for (int x = 0; x < UI_W; x++) {
            float dx = (x - 160) / 190.0f, dy = (y - 60) / 200.0f;
            float k = 1.0f - sqrtf(dx * dx + dy * dy);
            k = k < 0 ? 0 : sqrtf(k) * k;
            u32 c = bkLevel ? uiLerp(RGB(32, 34, 36), RGB(126, 132, 136), k) : uiLerp(RGB(78, 64, 16), RGB(196, 166, 58), k);
            int m = x % 7;
            if (!bkLevel) c = uiMul(c, m == 0 ? 0.80f : ((x / 7) & 1) ? 1.0f : 0.93f); // (concrete has no stripes)
            uiBuf[UIX(x, y)] = c;
        }

    // title bar with the pale bar under it
    uiBkPanel(6, 7, 314, 39);
    uiTextBold(&fontB, 16, 14, bkLevel ? "LEVEL 1" : "LEVEL 0", BK_CREAM);
    uiBox(70, 44, 250, 52, 4, RGB(30, 24, 9), RGB(22, 18, 7), 235, 235, 0); // the stamina bar's track (filled in by uiDynPlayBk)
    uiBox(70, 44, 250, 52, 4, RGB(128, 106, 42), RGB(128, 106, 42), 200, 200, 1.0f);

    // Almond Water and EXIT door panels
    uiBkPanel(6, 57, 155, 139);
    uiTextC(&fontS, 81, 64, "ALMOND WATER", BK_TXT, 255);
    uiBkPanel(165, 57, 314, 139);
    uiTextC(&fontS, 239, 64, "EXIT DOOR", BK_TXT, 255);
    uiLine(173, 103, 305, 103, 1.5f, RGB(96, 78, 28), 255);

    // Auto-Run switch, help, quit, graphics
    uiBkPanel(6, 151, 149, 199);
    uiText(&fontS, 18, 168, "Auto-Run", BK_TXT, 255);
    uiToggle(92, 165, autoRun);
    uiBtnAdd(B_AUTORUN, 6, 151, 149, 199);

    uiBkPanel(159, 151, 205, 199);
    uiIconHelp(182, 175);
    uiBtnAdd(B_CONTROLS, 159, 151, 205, 199);

    uiBkPanel(213, 151, 259, 199);
    uiArc(236, 177, 9.5f, -1.0f, 4.15f, 3.4f, WHITE);
    uiLine(236, 165, 236, 176, 3.4f, WHITE, 255);
    uiBtnAdd(B_QUIT, 213, 151, 259, 199);

    uiBkPanel(267, 151, 313, 199);
    uiTextBoldC(&fontB, 290, 166, gfxLow ? "LO" : gfxHD ? "HD" : "SD", BK_CREAM);
    uiBtnAdd(B_GFX_TOGGLE, 267, 151, 313, 199);

    // hint bar at the bottom (the words are drawn by uiDynPlayBk)
    uiBkPanel(6, 209, 314, 235);

    if (uiMode != UI_PLAY) uiDynPlayBk(); // under the quit question the moving parts are not redrawn
}

// ---- Daily Tasks screen (touch screen): three task cards, and the Daily Gift with its 7-day streak ----
static void uiBubbleCoin(float cx, float cy, float r); // (drawn further down, with the shop)

static void uiIconGift(float cx, float cy) // a little wrapped present with a bow
{
    int x = (int)cx, y = (int)cy;
    uiBox(x - 10, y - 4, x + 10, y + 11, 3, RGB(255, 190, 235), RGB(225, 70, 170), 255, 255, 0);
    uiBox(x - 11, y - 8, x + 11, y - 2, 3, RGB(255, 215, 245), RGB(240, 100, 190), 255, 255, 0);
    uiBox(x - 2, y - 8, x + 2, y + 11, 1, WHITE, RGB(255, 240, 150), 255, 255, 0);
    uiDisc(cx - 4.5f, y - 11, 4.0f, WHITE, RGB(255, 225, 100), 255, 255, 1.2f);
    uiDisc(cx + 4.5f, y - 11, 4.0f, WHITE, RGB(255, 225, 100), 255, 255, 1.2f);
}

static void uiCheck(float cx, float cy, float s)
{
    uiLine(cx - 5 * s, cy, cx - 1.5f * s, cy + 4 * s, 3.0f, WHITE, 255);
    uiLine(cx - 1.5f * s, cy + 4 * s, cx + 6 * s, cy - 5 * s, 3.0f, WHITE, 255);
}

static void dailyGiftName(char *out, size_t n) // what today's gift is (or was)
{
    if (dClaimed) {
        if (dGiftGot == GIFT_OUTFIT) snprintf(out, n, "Aero Outfit");
        else if (dGiftGot >= 0) snprintf(out, n, "%s", shopList[dGiftGot].name);
        else snprintf(out, n, "%d bubbles", dGiftAmt);
        return;
    }
    int a = giftAmt[dailyGiftIdx()];
    if (dailyOutfitDay(dailyGiftIdx())) { snprintf(out, n, "Aero Outfit (only once!)"); return; }
    if (a > 0) { snprintf(out, n, "%d bubbles", a); return; }
    int it = dailyGiftItem();
    if (it >= 0) snprintf(out, n, "%s (free!)", shopList[it].name);
    else snprintf(out, n, "250 bubbles");
}

// ---- Aero Garden: what you own, what grows, and saving it ----
#define GARDEN_FILE SAVE_DIR "/garden.sav"
typedef struct {
    char magic[4];
    int seeds[GD_KINDS], crops[GD_KINDS], stock[GD_KINDS];
    int sel;                              // the seed you plant
    long long slot;                       // which 5 minutes the shop stock belongs to
    signed char kind[GD_PLOTS];           // -1 = empty soil
    long long planted[GD_PLOTS];          // when (seconds, console clock): plants keep growing while you are away
} GdSave;
static GdSave gd;

static long long gdNow(void) { return (long long)(osGetTime() / 1000ULL); }

static void gdSaveFile(void)
{
    mkdir("sdmc:/3ds", 0777);
    mkdir(SAVE_DIR, 0777);
    FILE *f = fopen(GARDEN_FILE, "wb");
    if (f) { fwrite(&gd, sizeof(gd), 1, f); fclose(f); }
    saveWallet();
}

static void gdRestock(void)
{
    long long slot = gdNow() / GD_RESTOCK;
    if (slot == gd.slot) return;
    gd.slot = slot;
    for (int k = 0; k < GD_KINDS; k++) gd.stock[k] = gdCrop[k].stock;
    uiBaseDirty = 1;
}

static void gdLoad(void)
{
    GdSave sv;
    FILE *f = fopen(GARDEN_FILE, "rb");
    int ok = 0;
    if (f) { ok = fread(&sv, sizeof(sv), 1, f) == 1 && memcmp(sv.magic, "GDN1", 4) == 0; fclose(f); }
    if (ok) gd = sv;
    else {                                // a new garden: five free carrot seeds
        memset(&gd, 0, sizeof(gd));
        memcpy(gd.magic, "GDN1", 4);
        memset(gd.kind, -1, sizeof(gd.kind));
        gd.seeds[0] = 5;
        gd.slot = -1;
    }
    for (int k = 0; k < GD_KINDS; k++) {
        gd.seeds[k] = gd.seeds[k] < 0 ? 0 : gd.seeds[k] > 999 ? 999 : gd.seeds[k];
        gd.crops[k] = gd.crops[k] < 0 ? 0 : gd.crops[k] > 999 ? 999 : gd.crops[k];
        gd.stock[k] = gd.stock[k] < 0 || gd.stock[k] > gdCrop[k].stock ? 0 : gd.stock[k];
    }
    if (gd.sel < 0 || gd.sel >= GD_KINDS) gd.sel = 0;
    for (int i = 0; i < GD_PLOTS; i++) if (gd.kind[i] < -1 || gd.kind[i] >= GD_KINDS) gd.kind[i] = -1;
    gdRestock();
}

static float gdGrown(int i) // 0 = just planted .. 1 = ready to pick
{
    long long now = gdNow();
    if (gd.planted[i] > now) gd.planted[i] = now; // (the console clock was turned back)
    float f = (float)(now - gd.planted[i]) / gdCrop[gd.kind[i]].grow;
    return f > 1.0f ? 1.0f : f;
}

static int gdPlotAt(float px, float pz) // the soil square you stand on (-1 = none)
{
    for (int i = 0; i < GD_PLOTS; i++)
        if (fabsf(px - gdPlotX(i)) < 0.82f && fabsf(pz - gdPlotZ(i)) < 0.82f) return i;
    return -1;
}

static int gdAtStall(float px, float pz) // 1 = in front of the seed stall, 2 = the sell stall
{
    if (fabsf(pz - (GD_STALL_Z + 2.0f)) > 1.4f) return 0;
    return fabsf(px + GD_STALL_X) < 2.0f ? 1 : fabsf(px - GD_STALL_X) < 2.0f ? 2 : 0;
}

static void gdPickSeed(void) // used up the chosen seed: take the next kind you do have
{
    for (int n = 0; n < GD_KINDS && !gd.seeds[gd.sel]; n++) gd.sel = (gd.sel + 1) % GD_KINDS;
}

static void gdCycle(void) // X: change the seed you plant
{
    char m[48];
    for (int n = 1; n <= GD_KINDS; n++) {
        int k = (gd.sel + n) % GD_KINDS;
        if (!gd.seeds[k]) continue;
        gd.sel = k;
        snprintf(m, sizeof(m), "Seed: %s (x%d)", gdCrop[k].name, gd.seeds[k]);
        uiToast(m);
        return;
    }
    uiToast("No seeds. Visit the Seed Shop!");
}

static int gdSellValue(void)
{
    int v = 0;
    for (int k = 0; k < GD_KINDS; k++) v += gd.crops[k] * gdCrop[k].sell;
    return v;
}

static void gdSell(void)
{
    char m[48];
    int v = gdSellValue();
    if (!v) { uiToast("Nothing to sell yet. Harvest first!"); return; }
    coins = v > COINS_MAX - coins ? COINS_MAX : coins + v;
    memset(gd.crops, 0, sizeof(gd.crops));
    walletDirty = 1;
    gdSaveFile();
    snprintf(m, sizeof(m), "Sold!  +%d bubbles", v);
    uiToast(m);
    uiBaseDirty = 1;
}

static void gdPlot(int i) // A on a soil square: plant, or pick
{
    char m[48];
    int k = gd.kind[i];
    if (k < 0) {
        gdPickSeed();
        k = gd.sel;
        if (!gd.seeds[k]) { uiToast("No seeds. Visit the Seed Shop!"); return; }
        gd.seeds[k]--;
        gd.kind[i] = (signed char)k;
        gd.planted[i] = gdNow();
        snprintf(m, sizeof(m), "Planted %s", gdCrop[k].name);
    } else if (gdGrown(i) < 1.0f) {
        snprintf(m, sizeof(m), "%s is still growing", gdCrop[k].name);
        uiToast(m);
        return;
    } else {
        if (gd.crops[k] >= 999) { uiToast("Your basket is full. Go sell!"); return; }
        gd.crops[k]++;
        if (gdCrop[k].regrow) gd.planted[i] = gdNow() - (gdCrop[k].grow - gdCrop[k].regrow); // the bush grows new fruit
        else gd.kind[i] = -1;
        snprintf(m, sizeof(m), "Picked %s!", gdCrop[k].name);
    }
    gdSaveFile();
    uiToast(m);
}

static void gdBuy(int k)
{
    gdRestock();
    if (!gd.stock[k]) { uiToast("Sold out. Wait for the restock"); return; }
    if (coins < gdCrop[k].price) { uiToast("Not enough bubbles"); return; }
    if (gd.seeds[k] >= 999) return;
    coins -= gdCrop[k].price;
    gd.stock[k]--;
    gd.seeds[k]++;
    gd.sel = k;
    walletDirty = 1;
    gdSaveFile();
    char m[48];
    snprintf(m, sizeof(m), "Bought a %s seed! (you have %d)", gdCrop[k].name, gd.seeds[k]);
    uiToast(m);
    uiBaseDirty = 1;
}

static void gdEnter(void)
{
    gdRestock();
    int any = coins >= gdCrop[0].price || gdSellValue();
    for (int k = 0; k < GD_KINDS; k++) any |= gd.seeds[k];
    for (int i = 0; i < GD_PLOTS; i++) any |= gd.kind[i] >= 0;
    if (!any) { gd.seeds[0] = 3; gdSaveFile(); } // (never stuck with nothing)
    gdPickSeed();
}

static void gdHint(float px, float pz) // the line on the touch screen
{
    char line[sizeof(gdHintText)];
    int stall = gdAtStall(px, pz), i = gdPlotAt(px, pz);
    if (stall == 1) snprintf(line, sizeof(line), "Press A: Seed Shop");
    else if (stall == 2) snprintf(line, sizeof(line), "Press A: sell (worth %d)", gdSellValue());
    else if (i >= 0 && gd.kind[i] < 0) {
        gdPickSeed();
        if (gd.seeds[gd.sel]) snprintf(line, sizeof(line), "A: plant %s (x%d)  X: change", gdCrop[gd.sel].name, gd.seeds[gd.sel]);
        else snprintf(line, sizeof(line), "No seeds. Visit the Seed Shop");
    } else if (i >= 0) {
        int k = gd.kind[i];
        if (gdGrown(i) >= 1.0f) snprintf(line, sizeof(line), "A: pick the %s", gdCrop[k].name);
        else snprintf(line, sizeof(line), "%s ready in %ds", gdCrop[k].name, (int)(gdCrop[k].grow - (gdNow() - gd.planted[i])));
    } else snprintf(line, sizeof(line), "Plant on the soil.  Blue mat: leave");
    if (strcmp(line, gdHintText)) { memcpy(gdHintText, line, sizeof(line)); uiDyn = 1; }
}

// ---- The Seed Shop on the touch screen ----
static void gdShopOpen(void) { gdRestock(); uiMode = UI_SEEDS; toastT = 0; uiBaseDirty = uiDyn = 1; }
static void gdShopClose(void) { uiMode = UI_PLAY; toastT = 0; uiBaseDirty = uiDyn = 1; }

static void uiBaseSeeds(void)
{
    char b[48];
    memcpy(uiBuf, uiBg, sizeof(uiBuf));
    uiBtnN = 0;
    uiGloss(-10, -14, 330, 27, 12, RGB(120, 200, 255), RGB(20, 110, 220));
    uiTextSh(&fontB, 10, 4, "Seed Shop", WHITE);
    uiBox(128, 4, 238, 24, 10, WHITE, RGB(215, 235, 255), 235, 235, 0);
    uiBubbleCoin(142, 14, 6.5f);
    snprintf(b, sizeof(b), "%d", coins);
    uiTextC(&fontS, 195, 7, b, NAVY, 255);
    uiButton(B_SEED_BACK, 246, 4, 312, 24, 10, RGB(255, 150, 150), RGB(210, 40, 60));
    uiTextShC(&fontS, 279, 7, "Close", WHITE);
    for (int k = 0; k < GD_KINDS; k++) {
        int y0 = 30 + k * 36, y1 = y0 + 33;
        u32 col = RGB((int)(gdCrop[k].col[0] * 255), (int)(gdCrop[k].col[1] * 255), (int)(gdCrop[k].col[2] * 255));
        uiBox(6, y0, 314, y1, 10, WHITE, RGB(200, 228, 255), 255, 255, 0);
        if (k == gd.sel) uiBox(6, y0, 314, y1, 10, NAVY, NAVY, 255, 255, 2.0f);
        uiBtnAdd(B_SEED_ROW + k, 6, y0, 240, y1);
        uiDisc(23, y0 + 16, 10, WHITE, col, 255, 255, 0);
        uiText(&fontS, 40, y0 + 2, gdCrop[k].name, NAVY, 255);
        snprintf(b, sizeof(b), "x%d in stock    you have %d", gd.stock[k], gd.seeds[k]);
        uiText(&fontS, 40, y0 + 17, b, RGB(20, 80, 190), 255);
        uiButton(B_SEED_BUY + k, 244, y0 + 4, 308, y1 - 4, 9, gd.stock[k] ? RGB(175, 245, 95) : RGB(205, 205, 205), gd.stock[k] ? RGB(35, 165, 50) : RGB(130, 130, 130));
        snprintf(b, sizeof(b), "%d", gdCrop[k].price);
        uiTextShC(&fontS, 276, y0 + 9, b, WHITE);
    }
}

static void uiDynSeeds(void)
{
    char b[48];
    int left = GD_RESTOCK - (int)(gdNow() % GD_RESTOCK);
    snprintf(b, sizeof(b), "New seeds in %d:%02d", left / 60, left % 60);
    uiTextC(&fontS, 160, 218, toastT > 0 ? toastMsg : b, NAVY, 255);
}

// ---- Aero Gems (Game 2 in the Aero Dome): swap two gems next to each other to make a line of 3 or more ----
// The board is on the touch screen (tap a gem, then a gem next to it, or drag from one to the other);
// the top screen shows it big. The pad moves a cursor and A picks. 30 moves a game; the score turns into bubbles.
#define GM_ROWS 8
#define GM_COLS 8
#define GM_KINDS 7
#define GM_CELL 25                    // pixels per square on the touch screen
#define GM_BX 8                       // where the board starts on the touch screen
#define GM_BY 32
#define GM_MOVES 30
#define GEMS_FILE SAVE_DIR "/gems.sav"
enum { GP_IDLE, GP_SWAP, GP_BACK, GP_CLEAR, GP_FALL, GP_OVER };
static signed char gmB[GM_ROWS][GM_COLS];
static unsigned char gmHit[GM_ROWS][GM_COLS];
static float gmOx[GM_ROWS][GM_COLS], gmOy[GM_ROWS][GM_COLS]; // where a gem is still sliding in from (pixels)
static int gmScore, gmMovesLeft, gmBest, gmPhase = GP_OVER, gmT, gmCombo, gmStarted;
static int gmGemSel = -1, gmCur, gmDown = -1, gmPad, gmSwA, gmSwB; // cells are row * 8 + col

static void gemsSaveBest(void)
{
    mkdir("sdmc:/3ds", 0777);
    mkdir(SAVE_DIR, 0777);
    FILE *f = fopen(GEMS_FILE, "wb");
    if (f) { fwrite("GEM1", 4, 1, f); fwrite(&gmBest, sizeof(gmBest), 1, f); fclose(f); }
}

static void gemsLoadBest(void)
{
    char mg[4];
    int b = 0;
    FILE *f = fopen(GEMS_FILE, "rb");
    if (f) {
        if (fread(mg, 4, 1, f) == 1 && memcmp(mg, "GEM1", 4) == 0 && fread(&b, sizeof(b), 1, f) == 1) gmBest = b < 0 ? 0 : b;
        fclose(f);
    }
}

static int gemsAdj(int a, int b) { int ra = a / GM_COLS, ca = a % GM_COLS, rb = b / GM_COLS, cb = b % GM_COLS; return abs(ra - rb) + abs(ca - cb) == 1; }

static int gemsLineAt(int r, int c) // does the gem here sit in a line of 3 or more?
{
    int k = gmB[r][c], n = 1;
    if (k < 0) return 0;
    for (int x = c - 1; x >= 0 && gmB[r][x] == k; x--) n++;
    for (int x = c + 1; x < GM_COLS && gmB[r][x] == k; x++) n++;
    if (n >= 3) return 1;
    n = 1;
    for (int y = r - 1; y >= 0 && gmB[y][c] == k; y--) n++;
    for (int y = r + 1; y < GM_ROWS && gmB[y][c] == k; y++) n++;
    return n >= 3;
}

static void gemsSwapCells(int a, int b)
{
    int ra = a / GM_COLS, ca = a % GM_COLS, rb = b / GM_COLS, cb = b % GM_COLS;
    signed char t = gmB[ra][ca]; gmB[ra][ca] = gmB[rb][cb]; gmB[rb][cb] = t;
    gmOx[ra][ca] = (float)((cb - ca) * GM_CELL); gmOy[ra][ca] = (float)((rb - ra) * GM_CELL); // each slides from where it was
    gmOx[rb][cb] = (float)((ca - cb) * GM_CELL); gmOy[rb][cb] = (float)((ra - rb) * GM_CELL);
}

static int gemsHasMove(void)
{
    for (int r = 0; r < GM_ROWS; r++)
        for (int c = 0; c < GM_COLS; c++)
            for (int d = 0; d < 2; d++) {
                int r2 = r + d, c2 = c + !d;
                if (r2 >= GM_ROWS || c2 >= GM_COLS) continue;
                signed char t = gmB[r][c]; gmB[r][c] = gmB[r2][c2]; gmB[r2][c2] = t;
                int ok = gemsLineAt(r, c) || gemsLineAt(r2, c2);
                t = gmB[r][c]; gmB[r][c] = gmB[r2][c2]; gmB[r2][c2] = t;
                if (ok) return 1;
            }
    return 0;
}

static void gemsFill(void) // a fresh board with no lines yet and at least one move; the gems drop in
{
    do {
        for (int r = 0; r < GM_ROWS; r++)
            for (int c = 0; c < GM_COLS; c++) {
                int k;
                do k = rand() % GM_KINDS;
                while ((c >= 2 && gmB[r][c - 1] == k && gmB[r][c - 2] == k) || (r >= 2 && gmB[r - 1][c] == k && gmB[r - 2][c] == k));
                gmB[r][c] = (signed char)k;
            }
    } while (!gemsHasMove());
    for (int r = 0; r < GM_ROWS; r++)
        for (int c = 0; c < GM_COLS; c++) { gmOx[r][c] = 0; gmOy[r][c] = (float)(-(GM_ROWS + 1) * GM_CELL); }
}

static void gemsNew(void)
{
    gmScore = 0; gmMovesLeft = GM_MOVES; gmCombo = 0; gmGemSel = -1; gmDown = -1;
    gemsFill();
    gmPhase = GP_FALL; gmStarted = 1;
    uiBaseDirty = uiDyn = 1;
}

static int gemsFindLines(void) // marks every gem in a line; returns how many
{
    int n = 0;
    memset(gmHit, 0, sizeof(gmHit));
    for (int r = 0; r < GM_ROWS; r++)
        for (int c = 0; c < GM_COLS; c++)
            if (gemsLineAt(r, c)) { gmHit[r][c] = 1; n++; }
    return n;
}

static void gemsDrop(void) // take out the popped gems; the ones above fall and new ones come in from the top
{
    for (int c = 0; c < GM_COLS; c++) {
        int w = GM_ROWS - 1;
        for (int r = GM_ROWS - 1; r >= 0; r--) {
            if (gmHit[r][c]) continue;
            gmB[w][c] = gmB[r][c];
            gmOx[w][c] = 0; gmOy[w][c] = (float)((r - w) * GM_CELL);
            w--;
        }
        for (int r = w; r >= 0; r--) {
            gmB[r][c] = (signed char)(rand() % GM_KINDS);
            gmOx[r][c] = 0; gmOy[r][c] = (float)(-(w + 1) * GM_CELL);
        }
    }
    memset(gmHit, 0, sizeof(gmHit));
}

static int gemsSlide(void) // moves every sliding gem a step; 1 while any are still moving
{
    int moving = 0;
    for (int r = 0; r < GM_ROWS; r++)
        for (int c = 0; c < GM_COLS; c++) {
            float *o[2] = {&gmOx[r][c], &gmOy[r][c]};
            for (int i = 0; i < 2; i++) {
                if (*o[i] > 0) { *o[i] -= 5.0f; if (*o[i] < 0) *o[i] = 0; moving = 1; }
                else if (*o[i] < 0) { *o[i] += 5.0f; if (*o[i] > 0) *o[i] = 0; moving = 1; }
            }
        }
    return moving;
}

static void gemsTrySwap(int a, int b)
{
    if (gmPhase != GP_IDLE) return;
    if (gmMovesLeft <= 0) { uiToast("No moves left. Tap New game"); return; }
    gmGemSel = -1; gmCur = b;
    gmSwA = a; gmSwB = b;
    gemsSwapCells(a, b);
    gmPhase = GP_SWAP;
}

static void gemsTap(int cell)
{
    if (gmPhase == GP_OVER) return;
    gmCur = cell;
    if (gmGemSel < 0) gmGemSel = cell;
    else if (gmGemSel == cell) gmGemSel = -1;
    else if (gemsAdj(gmGemSel, cell)) gemsTrySwap(gmGemSel, cell);
    else gmGemSel = cell;
    uiDyn = 1;
}

static int gemsCellAt(int tx, int ty)
{
    int c = (tx - GM_BX) / GM_CELL, r = (ty - GM_BY) / GM_CELL;
    if (tx < GM_BX || ty < GM_BY || c >= GM_COLS || r >= GM_ROWS) return -1;
    return r * GM_COLS + c;
}

static void gemsTouchDown(int tx, int ty) { gmDown = gemsCellAt(tx, ty); gmPad = 0; }

static void gemsTouchUp(int tx, int ty)
{
    int u = gemsCellAt(tx, ty), d = gmDown;
    gmDown = -1;
    if (u < 0) return;
    if (d >= 0 && u != d && gemsAdj(d, u)) gemsTrySwap(d, u); // dragged onto a neighbour
    else if (d == u) gemsTap(u);
}

static void gemsTick(void) // once a frame while the game is open
{
    int moving = gemsSlide();
    if (gmPhase == GP_SWAP && !moving) {
        int n = gemsFindLines();
        if (n) { gmMovesLeft--; gmCombo = 0; gmPhase = GP_CLEAR; gmT = 12; }
        else { gemsSwapCells(gmSwA, gmSwB); gmPhase = GP_BACK; } // no line: the gems go back
    }
    if (gmPhase == GP_BACK && !moving) gmPhase = GP_IDLE;
    if (gmPhase == GP_CLEAR) {
        if (gmT == 12) {
            int n = 0;
            for (int r = 0; r < GM_ROWS; r++) for (int c = 0; c < GM_COLS; c++) n += gmHit[r][c];
            gmCombo++;
            gmScore += n * 10 * gmCombo + (n > 3 ? (n - 3) * 15 : 0);
            if (gmCombo > 1) { char m[32]; snprintf(m, sizeof(m), "Combo x%d!", gmCombo); uiToast(m); }
        }
        if (--gmT <= 0) { gemsDrop(); gmPhase = GP_FALL; }
        moving = 1;
    }
    if (gmPhase == GP_FALL && !moving) {
        if (gemsFindLines()) { gmPhase = GP_CLEAR; gmT = 12; } // the falling gems made new lines
        else if (gmMovesLeft <= 0) {
            int reward = gmScore / 50;
            coins = reward > COINS_MAX - coins ? COINS_MAX : coins + reward;
            walletDirty = 1;
            saveWallet();
            char m[48];
            if (gmScore > gmBest) { gmBest = gmScore; gemsSaveBest(); snprintf(m, sizeof(m), "New best!  +%d bubbles", reward); }
            else snprintf(m, sizeof(m), "Game over!  +%d bubbles", reward);
            uiToast(m);
            gmPhase = GP_OVER;
            uiBaseDirty = 1;
        } else if (!gemsHasMove()) { uiToast("No moves - fresh gems!"); gemsFill(); }
        else gmPhase = GP_IDLE;
    }
    if (moving && (uiFrameN & 1) == 0) uiDyn = 1;
}

static void gemsInput(u32 pressed)
{
    int r = gmCur / GM_COLS, c = gmCur % GM_COLS, moved = 0;
    if (pressed & KEY_LEFT)  { if (c > 0) c--; moved = 1; }
    if (pressed & KEY_RIGHT) { if (c < GM_COLS - 1) c++; moved = 1; }
    if (pressed & KEY_UP)    { if (r > 0) r--; moved = 1; }
    if (pressed & KEY_DOWN)  { if (r < GM_ROWS - 1) r++; moved = 1; }
    if (moved) { gmCur = r * GM_COLS + c; gmPad = 1; uiDyn = 1; }
    if (pressed & KEY_A) { gmPad = 1; if (gmPhase == GP_OVER) gemsNew(); else gemsTap(gmCur); }
}

static void gemsOpen(void)
{
    static int loaded = 0;
    if (!loaded) { gemsLoadBest(); loaded = 1; }
    uiMode = UI_GEMS;
    toastT = 0;
    if (!gmStarted || gmPhase == GP_OVER) gemsNew();
    uiBaseDirty = uiDyn = 1;
}

static void gemsClose(void) { uiMode = UI_PLAY; toastT = 0; gmGemSel = -1; uiBaseDirty = uiDyn = 1; }

// the colours (top, bottom) and shape of each kind: 0 = round, 1 = diamond, 2 = square
static const u32 gemTop[GM_KINDS] = {RGB(255, 140, 150), RGB(255, 215, 120), RGB(255, 250, 160), RGB(160, 255, 150), RGB(150, 235, 255), RGB(210, 170, 255), RGB(255, 255, 255)};
static const u32 gemBot[GM_KINDS] = {RGB(220, 20, 50),   RGB(235, 120, 10),  RGB(225, 180, 0),   RGB(20, 170, 60),   RGB(10, 110, 230),  RGB(130, 50, 220),  RGB(150, 175, 205)};
static const unsigned char gemShape[GM_KINDS] = {0, 1, 2, 1, 0, 2, 1};

static void gemDraw(float x, float y, int k, float s)
{
    float h = 9.0f * s;
    if (gemShape[k] == 0) uiDisc(x, y, h, gemTop[k], gemBot[k], 255, 255, 0);
    else if (gemShape[k] == 1) uiRR(x, y, h * 0.85f, h * 0.85f, 1.5f, 0.785f, gemTop[k], gemBot[k], 255, 255, 0);
    else uiRR(x, y, h * 0.9f, h * 0.9f, 3.0f, 0, gemTop[k], gemBot[k], 255, 255, 0);
    uiDisc(x - h * 0.35f, y - h * 0.4f, h * 0.28f, WHITE, WHITE, 190, 190, 0); // shine
}

static void uiBaseGems(void)
{
    memcpy(uiBuf, uiBg, sizeof(uiBuf));
    uiBtnN = 0;
    uiGloss(-10, -14, 330, 27, 12, RGB(150, 235, 255), RGB(10, 110, 230));
    uiTextSh(&fontB, 10, 4, "Aero Gems", WHITE);
    uiButton(B_GEM_X, 246, 4, 312, 24, 10, RGB(255, 150, 150), RGB(210, 40, 60));
    uiTextShC(&fontS, 279, 7, "Close", WHITE);
    uiGlass(GM_BX - 4, GM_BY - 4, GM_BX + GM_COLS * GM_CELL + 4, GM_BY + GM_ROWS * GM_CELL + 4, 10);
    for (int r = 0; r < GM_ROWS; r++)
        for (int c = 0; c < GM_COLS; c++)
            if ((r + c) & 1) uiBox(GM_BX + c * GM_CELL, GM_BY + r * GM_CELL, GM_BX + (c + 1) * GM_CELL, GM_BY + (r + 1) * GM_CELL, 3, WHITE, WHITE, 60, 60, 0);
    uiBtnAdd(B_GEM_BOARD, GM_BX, GM_BY, GM_BX + GM_COLS * GM_CELL, GM_BY + GM_ROWS * GM_CELL);
    uiGlass(216, 32, 314, 190, 10);
    uiText(&fontS, 224, 38, "Score", NAVY, 255);
    uiText(&fontS, 224, 88, "Moves", NAVY, 255);
    uiText(&fontS, 224, 138, "Best", NAVY, 255);
    uiButton(B_GEM_NEW, 216, 196, 314, 228, 11, RGB(175, 245, 95), RGB(35, 165, 50));
    uiTextShC(&fontS, 265, 205, "New game", WHITE);
}

static void uiDynGems(void)
{
    char b[24];
    for (int r = 0; r < GM_ROWS; r++)
        for (int c = 0; c < GM_COLS; c++) {
            int k = gmB[r][c];
            float x = GM_BX + c * GM_CELL + GM_CELL * 0.5f + gmOx[r][c], y = GM_BY + r * GM_CELL + GM_CELL * 0.5f + gmOy[r][c];
            if (k < 0 || y < GM_BY + 4) continue; // (still above the board)
            if (gmPhase == GP_CLEAR && gmHit[r][c]) { // popping: a white flash that shrinks away
                float s = gmT / 12.0f;
                uiDisc(x, y, 11.0f * s + 1, WHITE, gemTop[k], 230, 160, 0);
                continue;
            }
            int cell = r * GM_COLS + c;
            if (cell == gmGemSel) uiBox(x - 12, y - 12, x + 13, y + 13, 6, WHITE, RGB(190, 240, 255), 230, 230, 0);
            gemDraw(x, y, k, 1.0f);
            if (cell == gmGemSel) uiBox(x - 12, y - 12, x + 13, y + 13, 6, NAVY, NAVY, 255, 255, 2.0f);
        }
    if (gmPad && gmPhase != GP_OVER) {
        float x = GM_BX + (gmCur % GM_COLS) * GM_CELL, y = GM_BY + (gmCur / GM_COLS) * GM_CELL;
        uiBox((int)x, (int)y, (int)x + GM_CELL, (int)y + GM_CELL, 5, RGB(255, 120, 200), RGB(255, 120, 200), 255, 255, 2.5f);
    }
    snprintf(b, sizeof(b), "%d", gmScore);
    uiTextC(&fontB, 265, 56, b, NAVY, 255);
    snprintf(b, sizeof(b), "%d", gmMovesLeft);
    uiTextC(&fontB, 265, 106, b, gmMovesLeft <= 5 ? RGB(220, 40, 60) : NAVY, 255);
    snprintf(b, sizeof(b), "%d", gmBest);
    uiTextC(&fontB, 265, 156, b, NAVY, 255);
    if (toastT > 0) {
        uiBox(30, 108, 290, 132, 10, WHITE, RGB(215, 235, 255), 235, 235, 0);
        uiTextC(&fontS, 160, 112, toastMsg, NAVY, 255);
    } else if (gmPhase == GP_OVER) {
        uiBox(30, 108, 290, 132, 10, WHITE, RGB(215, 235, 255), 235, 235, 0);
        uiTextC(&fontS, 160, 112, "Game over! A or New game: play again", NAVY, 255);
    }
}

// The top screen while you play: the same board, big
static void gemsTopDraw(int uView, int uTint)
{
    const float cs = 0.6f, x0 = -2.1f, y0 = 2.1f; // a square is 0.6 units; the top-left gem sits at (x0, y0)
    C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
    C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);
    for (int i = 0; i < 12; i++) { // deep blue to aqua
        float k = i / 11.0f;
        ovRect(uView, uTint, 0, 2.75f - i * 0.5f, 10.0f, 0.52f, 0, 0.05f + 0.10f * k, 0.30f + 0.45f * k, 0.80f + 0.15f * k, 1.0f);
    }
    ovRect(uView, uTint, 0, 0, cs * GM_COLS + 0.3f, cs * GM_ROWS + 0.3f, 0, 1.0f, 1.0f, 1.0f, 0.30f); // the glass board
    for (int r = 0; r < GM_ROWS; r++)
        for (int c = 0; c < GM_COLS; c++) {
            float x = x0 + c * cs, y = y0 - r * cs;
            if ((r + c) & 1) ovRect(uView, uTint, x, y, cs, cs, 0, 1.0f, 1.0f, 1.0f, 0.12f);
            int k = gmB[r][c];
            float gx = x + gmOx[r][c] / GM_CELL * cs, gy = y - gmOy[r][c] / GM_CELL * cs;
            if (k < 0 || gy > y0 + cs * 0.3f) continue;
            int cell = r * GM_COLS + c;
            float s = (gmPhase == GP_CLEAR && gmHit[r][c]) ? gmT / 12.0f : 1.0f;
            float cr = ((gemBot[k] >> 16) & 255) / 255.0f, cg = ((gemBot[k] >> 8) & 255) / 255.0f, cb = (gemBot[k] & 255) / 255.0f;
            if (cell == gmGemSel) ovRect(uView, uTint, gx, gy, cs * 0.95f, cs * 0.95f, 0, 1.0f, 1.0f, 1.0f, 0.8f);
            if (gmPhase == GP_CLEAR && gmHit[r][c]) { cr = cg = cb = 1.0f; }
            float w = (gemShape[k] == 1 ? 0.36f : gemShape[k] == 0 ? 0.40f : 0.42f) * s;
            if (gemShape[k] == 0) for (int q = 0; q < 6; q++) ovRect(uView, uTint, gx, gy, w * 0.86f, w * 0.86f, q * 0.2618f, cr, cg, cb, 1.0f); // six squares 15 degrees apart: a round gem
            else ovRect(uView, uTint, gx, gy, w, w, gemShape[k] == 1 ? 0.785f : 0.0f, cr, cg, cb, 1.0f);
            ovRect(uView, uTint, gx - 0.06f * s, gy + 0.07f * s, 0.12f * s, 0.08f * s, 0, 1.0f, 1.0f, 1.0f, 0.7f); // shine
        }
    if (gmPad && gmPhase != GP_OVER) { // the pad cursor
        float x = x0 + (gmCur % GM_COLS) * cs, y = y0 - (gmCur / GM_COLS) * cs;
        ovRect(uView, uTint, x, y + cs * 0.46f, cs, 0.06f, 0, 1.0f, 0.45f, 0.8f, 1.0f);
        ovRect(uView, uTint, x, y - cs * 0.46f, cs, 0.06f, 0, 1.0f, 0.45f, 0.8f, 1.0f);
        ovRect(uView, uTint, x - cs * 0.46f, y, 0.06f, cs, 0, 1.0f, 0.45f, 0.8f, 1.0f);
        ovRect(uView, uTint, x + cs * 0.46f, y, 0.06f, cs, 0, 1.0f, 0.45f, 0.8f, 1.0f);
    }
    float mv = (float)gmMovesLeft / GM_MOVES; // moves left, as a bar beside the board
    ovRect(uView, uTint, 3.3f, 0, 0.36f, 4.8f, 0, 1.0f, 1.0f, 1.0f, 0.3f);
    ovRect(uView, uTint, 3.3f, -2.4f + 2.4f * mv, 0.26f, 4.8f * mv, 0, mv < 0.2f ? 1.0f : 0.3f, mv < 0.2f ? 0.3f : 0.9f, 0.4f, 1.0f);
}

// ---- The Games menu (blue pad in the Aero Dome): eight boxes on the top screen; X, Search and three boxes below ----
#define GM_N 8
static const char *const gmName[GM_N] = {"Aero Garden", "Aero Gems", "Bubble Race", "Game 4", "Game 5", "Game 6", "Game 7", "Game 8"}; // change the names here
static const float gmCol[GM_N][3] = {{1.0f, 0.45f, 0.45f}, {1.0f, 0.70f, 0.20f}, {1.0f, 0.88f, 0.20f}, {0.45f, 0.85f, 0.25f},
                                     {0.15f, 0.82f, 0.75f}, {0.25f, 0.60f, 1.0f}, {0.62f, 0.48f, 1.0f}, {1.0f, 0.48f, 0.80f}};
static char gmQuery[13];        // what you typed in Search
static int gmSel, gmFlash;      // the chosen game; frames left of the white flash when the menu opens
static int gmList[GM_N], gmListN;

static int gmMatch(int g) // does the name hold what was typed? (big and small letters are the same)
{
    for (const char *n = gmName[g]; ; n++) {
        int i = 0;
        while (gmQuery[i] && tolower((unsigned char)n[i]) == tolower((unsigned char)gmQuery[i])) i++;
        if (!gmQuery[i]) return 1;
        if (!*n) return 0;
    }
}

static void gmFilter(void)
{
    gmListN = 0;
    for (int g = 0; g < GM_N; g++) if (gmMatch(g)) gmList[gmListN++] = g;
    if (gmListN && !gmMatch(gmSel)) gmSel = gmList[0];
}

static void gamesOpen(void)
{
    uiMode = UI_GAMES;
    gmQuery[0] = 0;
    gmSel = 0;
    gmFlash = 18;
    toastT = 0;
    gmFilter();
    dailyAdd(DK_GAMES, 1);
    uiBaseDirty = uiDyn = 1;
}

static void gamesClose(void)
{
    uiMode = UI_PLAY;
    toastT = 0;
    uiBaseDirty = uiDyn = 1;
}

static void gmPick(int g)
{
    gmSel = g;
    if (g == 0) { gdGo = 1; gamesClose(); return; } // Game 1: the garden
    if (g == 1) { gemsOpen(); return; }               // Game 2: Aero Gems
    if (g == 2) { // Game 3: the Bubble Car Race
        if (!carOwned()) { uiToast("Buy the Bubble Car first (500 bubbles)"); uiBaseDirty = 1; return; }
        raceGo = 1; gamesClose(); return;
    }
    uiToast("Coming soon!");
    uiBaseDirty = 1;
}

static void gmMove(int step) // the pad: go to another game among the ones found
{
    int at = 0;
    for (int i = 0; i < gmListN; i++) if (gmList[i] == gmSel) at = i;
    at += step;
    if (at < 0 || at >= gmListN) return;
    gmSel = gmList[at];
    uiBaseDirty = uiDyn = 1;
}

static int gmPageStart(void) // the three boxes below show the page that holds the chosen game
{
    for (int i = 0; i < gmListN; i++) if (gmList[i] == gmSel) return i / 3 * 3;
    return 0;
}

static void uiBaseGames(void)
{
    memcpy(uiBuf, uiBg, sizeof(uiBuf));
    uiBtnN = 0;
    uiButton(B_GM_X, 8, 10, 50, 46, 10, RGB(255, 150, 150), RGB(210, 40, 60));
    uiTextShC(&fontB, 29, 19, "X", WHITE);
    uiBox(58, 10, 312, 46, 16, WHITE, RGB(220, 240, 255), 250, 250, 0);
    uiBox(58, 10, 312, 46, 16, RGB(60, 150, 235), RGB(60, 150, 235), 255, 255, 1.5f);
    uiBtnAdd(B_GM_SEARCH, 58, 10, 312, 46);
    uiTextC(&fontB, 185, 19, gmQuery[0] ? gmQuery : "Search", NAVY, gmQuery[0] ? 255 : 150);

    int first = gmPageStart();
    for (int k = 0; k < 3 && first + k < gmListN; k++) {
        int g = gmList[first + k], x0 = 14 + k * 101, x1 = x0 + 90;
        u32 col = RGB((int)(gmCol[g][0] * 255), (int)(gmCol[g][1] * 255), (int)(gmCol[g][2] * 255));
        uiButton(B_GM_CARD + k, x0, 72, x1, 162, 14, WHITE, col);
        if (g == gmSel) uiBox(x0 - 3, 69, x1 + 3, 165, 16, NAVY, NAVY, 255, 255, 2.5f);
        uiTextC(&fontS, x0 + 45, 172, gmName[g], NAVY, 255);
    }
    if (!gmListN) uiTextC(&fontB, 160, 108, "No games found", NAVY, 255);
}

static void uiDynGames(void)
{
    uiTextC(&fontS, 160, 212, toastT > 0 ? toastMsg : "Tap a box     B: close", NAVY, 255);
}

// The top screen while the menu is open: 4 x 2 boxes (the visible screen is about 8.8 x 5.3 of these units)
static void gamesTopDraw(int uView, int uTint)
{
    C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
    C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA,
                   GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);
    for (int i = 0; i < 12; i++) { // sky blue at the top, fresh green at the bottom
        float k = i / 11.0f;
        ovRect(uView, uTint, 0, 2.75f - i * 0.5f, 10.0f, 0.52f, 0, 0.05f + 0.50f * k, 0.45f + 0.45f * k, 0.95f - 0.55f * k, 1.0f);
    }
    ovRect(uView, uTint, 0, 0, 7.5f, 4.1f, 0, 1.0f, 1.0f, 1.0f, 0.30f); // a glass panel
    for (int g = 0; g < GM_N; g++) {
        float x = -2.7f + (g % 4) * 1.8f, y = g < 4 ? 0.9f : -0.9f, a = gmMatch(g) ? 1.0f : 0.25f;
        if (g == gmSel && gmListN) ovRect(uView, uTint, x, y, 1.64f, 1.64f, 0, 0.02f, 0.15f, 0.45f, 1.0f);
        ovRect(uView, uTint, x, y, 1.48f, 1.48f, 0, 1.0f, 1.0f, 1.0f, a);
        ovRect(uView, uTint, x, y, 1.34f, 1.34f, 0, gmCol[g][0], gmCol[g][1], gmCol[g][2], a);
        ovRect(uView, uTint, x, y + 0.34f, 1.22f, 0.54f, 0, 1.0f, 1.0f, 1.0f, 0.35f * a); // shine
    }
    {   // the picture on the first box: a carrot
        float a = gmMatch(0) ? 1.0f : 0.25f;
        for (int i = 0; i < 6; i++) ovRect(uView, uTint, -2.7f, 1.05f - i * 0.13f, 0.52f - i * 0.075f, 0.14f, 0, 1.0f, 0.50f, 0.05f, a);
        ovRect(uView, uTint, -2.84f, 1.28f, 0.12f, 0.34f, 0.45f, 0.12f, 0.60f, 0.12f, a);
        ovRect(uView, uTint, -2.70f, 1.32f, 0.12f, 0.38f, 0.0f, 0.12f, 0.60f, 0.12f, a);
        ovRect(uView, uTint, -2.56f, 1.28f, 0.12f, 0.34f, -0.45f, 0.12f, 0.60f, 0.12f, a);
    }
    {   // the picture on the second box: three gems
        float a = gmMatch(1) ? 1.0f : 0.25f;
        ovRect(uView, uTint, -1.12f, 0.80f, 0.34f, 0.34f, 0.785f, 0.86f, 0.08f, 0.20f, a);
        ovRect(uView, uTint, -0.68f, 0.80f, 0.34f, 0.34f, 0.785f, 0.04f, 0.43f, 0.90f, a);
        ovRect(uView, uTint, -0.90f, 1.16f, 0.34f, 0.34f, 0.785f, 0.08f, 0.67f, 0.24f, a);
    }
    {   // the picture on the third box: a bubble flying through an orange ring
        float a = gmMatch(2) ? 1.0f : 0.25f;
        for (int i = 0; i < 16; i++) {
            float q = i * 0.3927f;
            ovRect(uView, uTint, 0.9f + 0.46f * cosf(q), 0.9f + 0.46f * sinf(q), 0.20f, 0.13f, q + 1.5708f, 1.0f, 0.55f, 0.0f, a);
        }
        ovRect(uView, uTint, 0.9f, 0.86f, 0.38f, 0.38f, 0, 0.80f, 0.95f, 1.0f, a);
        ovRect(uView, uTint, 0.9f, 0.86f, 0.38f, 0.38f, 0.7854f, 0.80f, 0.95f, 1.0f, a);
        ovRect(uView, uTint, 0.82f, 0.94f, 0.10f, 0.10f, 0.7854f, 1.0f, 1.0f, 1.0f, a);
    }
    if (gmFlash > 0) { ovRect(uView, uTint, 0, 0, 10.0f, 6.0f, 0, 1.0f, 1.0f, 1.0f, gmFlash / 18.0f); gmFlash--; } // the flash
}

static void uiBaseDaily(void)
{
    char b[64];
    dSeen = dDay;
    memcpy(uiBuf, uiBg, sizeof(uiBuf));
    uiBtnN = 0;
    uiGloss(-10, -14, 330, 27, 12, RGB(255, 150, 215), RGB(205, 40, 150));
    uiTextSh(&fontB, 10, 4, "Daily Tasks", WHITE);
    uiBox(128, 4, 238, 24, 10, WHITE, RGB(215, 235, 255), 235, 235, 0);
    uiBubbleCoin(142, 14, 6.5f);
    snprintf(b, sizeof(b), "%d", coins);
    uiTextC(&fontS, 195, 7, b, NAVY, 255);
    uiButton(B_DAILY_BACK, 246, 4, 312, 24, 10, RGB(175, 245, 95), RGB(35, 165, 50));
    uiTextShC(&fontS, 279, 7, "Back", WHITE);

    for (int i = 0; i < DT_N; i++) {
        int y0 = 31 + i * 41, y1 = y0 + 37, done = dDone[i];
        uiBox(6, y0, 314, y1, 10, WHITE, done ? RGB(205, 245, 205) : RGB(200, 228, 255), 255, 255, 0);
        uiBox(6, y0, 314, y1, 10, done ? RGB(40, 170, 60) : RGB(130, 190, 245), done ? RGB(40, 170, 60) : RGB(130, 190, 245), 255, 255, 1.5f);
        uiDisc(25, y0 + 18, 11, done ? RGB(150, 240, 110) : RGB(190, 240, 255), done ? RGB(30, 160, 50) : RGB(20, 130, 235), 255, 255, 0);
        if (done) uiCheck(25, y0 + 18, 1.0f);
        else { snprintf(b, sizeof(b), "%d", i + 1); uiTextShC(&fontS, 25, y0 + 11, b, WHITE); }
        dailyTaskText(i, b, sizeof(b));
        uiText(&fontS, 44, y0 + 4, b, NAVY, 255);
        // progress bar
        uiBox(44, y0 + 21, 226, y0 + 30, 4, RGB(185, 205, 232), RGB(215, 230, 250), 255, 255, 0);
        if (dProg[i] > 0) {
            int w = 182 * dProg[i] / (dTarget[i] > 0 ? dTarget[i] : 1);
            if (w < 9) w = 9;
            if (w > 182) w = 182;
            uiBox(44, y0 + 21, 44 + w, y0 + 30, 4, RGB(175, 245, 95), RGB(35, 165, 50), 255, 255, 0);
        }
        snprintf(b, sizeof(b), "%d/%d", dProg[i], dTarget[i]);
        uiTextC(&fontS, 270, y0 + 4, b, done ? RGB(30, 140, 40) : RGB(20, 80, 190), 255);
        uiBubbleCoin(255, y0 + 27, 5);
        snprintf(b, sizeof(b), "+%d", dPay[i]);
        uiText(&fontS, 263, y0 + 20, b, NAVY, 255);
    }

    // the Daily Gift: seven days in a row, each with a different reward
    uiGlass(6, 156, 314, 236, 12);
    int idx = dailyGiftIdx(), filled = idx + (dClaimed ? 1 : 0);
    for (int d = 0; d < GIFT_DAYS; d++) {
        float cx = 26 + d * 44, cy = 173;
        int got = d < filled, today = d == idx && !dClaimed;
        if (today) uiDisc(cx, cy, 15, RGB(255, 245, 160), RGB(255, 245, 160), 200, 200, 0);
        uiDisc(cx, cy, 12, got ? RGB(150, 240, 110) : RGB(225, 240, 255), got ? RGB(30, 160, 50) : RGB(150, 200, 245), 255, 255, 0);
        uiDisc(cx, cy, 12, today ? RGB(235, 150, 10) : RGB(90, 150, 220), today ? RGB(235, 150, 10) : RGB(90, 150, 220), 255, 255, today ? 2.5f : 1.0f);
        if (got) uiCheck(cx, cy, 0.9f);
        else if (giftAmt[d] == 0 || dailyOutfitDay(d)) uiIconGift(cx, cy + 1);
        else { snprintf(b, sizeof(b), "%d", giftAmt[d]); uiTextC(&fontS, (int)cx, (int)cy - 6, b, NAVY, 255); }
    }
    dailyGiftName(b, sizeof(b));
    char line[96];
    snprintf(line, sizeof(line), dClaimed ? "Today you got: %s" : "Today's gift: %s", b);
    uiText(&fontS, 14, 193, line, NAVY, 255);
    snprintf(line, sizeof(line), "Streak: %d day%s   Gifts: %d", dailyStreakNow(), dailyStreakNow() == 1 ? "" : "s", dTotal);
    uiText(&fontS, 14, 207, line, RGB(40, 110, 190), 255);

    int ready = dailyAllDone() && !dClaimed;
    if (ready) uiButton(B_DAILY_CLAIM, 226, 198, 308, 230, 11, RGB(175, 245, 95), RGB(35, 165, 50));
    else uiButton(B_DAILY_CLAIM, 226, 198, 308, 230, 11, RGB(200, 210, 225), RGB(130, 145, 170));
    uiTextShC(&fontS, 267, 207, dClaimed ? "Claimed" : ready ? "Claim!" : "Locked", WHITE);
}

static void uiDynDaily(void)
{
    char b[64];
    if (toastT > 0) uiText(&fontS, 14, 220, toastMsg, RGB(200, 90, 0), 255);
    else {
        int s = dailySecsLeft();
        snprintf(b, sizeof(b), "New tasks in %dh %02dm", s / 3600, (s / 60) % 60);
        uiText(&fontS, 14, 220, b, RGB(20, 80, 190), 255);
    }
}

// ---- Main menu ---------------------------------------------------------------
// Layout: title bar on top; Home / Shop / small buttons on the left; profile card with name,
// bio and music on the right; auto-run switch and inventory underneath.
static void uiBasePlay(void)
{
    if (uic.inside == 3) { uiBasePlayBk(); return; } // the Backrooms have their own touch screen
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
    uiTextSh(&fontB, 44, 51, netVisit ? "Go back" : "Home", WHITE);

    uiButton(B_SHOP, 6, 83, 112, 119, 13, RGB(255, 225, 100), RGB(235, 150, 10));
    uiIconShop(25, 101);
    uiTextSh(&fontB, 44, 92, "Shop", WHITE);

    uiButton(B_CONTROLS, 6, 124, 38, 156, 10, RGB(195, 175, 255), RGB(105, 65, 220));
    uiIconHelp(22, 140);
    uiButton(B_QUIT, 43, 124, 75, 156, 10, RGB(255, 195, 95), RGB(235, 100, 20));
    uiIconQuit(59, 140);
    uiButton(B_GFX_TOGGLE, 80, 124, 112, 156, 10, RGB(120, 245, 235), RGB(0, 165, 190));
    uiTextShC(&fontB, 96, 131, gfxLow ? "LO" : gfxHD ? "HD" : "SD", WHITE);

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
        uiText(&fontS, 173, 112, musName(), NAVY, 255);
        for (int i = 0; i < 22; i++) {
            int x = 173 + i * 6, h = wave[i];
            uiBox(x, 138 - h, x + 3, 138 + h, 1.5f, RGB(150, 195, 245), RGB(80, 140, 220), 220, 220, 0);
        }
    }
    uiBtnAdd(B_MUSIC, 165, 110, 308, 150);

    // Daily Tasks
    uiButton(B_DAILY, 80, 161, 112, 202, 11, RGB(255, 185, 225), RGB(215, 50, 160));
    uiIconGift(94, 176);
    uiTextShC(&fontS, 96, 190, "Daily", WHITE);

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
    if (uic.inside == 3) { uiDynPlayBk(); return; }
    // bubble counter
    char buf[32];
    uiGloss(6, 161, 76, 202, 13, RGB(130, 230, 255), RGB(10, 130, 225));
    uiTextShC(&fontS, 41, 163, "Bubbles", WHITE);
    snprintf(buf, sizeof(buf), "%d", uic.score);
    uiTextShC(&fontB, 41, 178, buf, WHITE);
    if (dailyBadge()) { // a red "!" on the Daily button: new tasks, or a gift to claim
        uiDisc(107, 166, 5, RGB(255, 120, 120), RGB(220, 20, 20), 255, 255, 0);
        uiTextShC(&fontS, 107, 160, "!", WHITE);
    }
    // floating bubbles
    for (int i = 0; i < 8; i++) {
        float x = uiBub[i].x, y = uiBub[i].y, r = uiBub[i].r;
        uiDisc(x, y, r, WHITE, WHITE, 14, 38, 0);
        uiDisc(x, y, r, WHITE, WHITE, 130, 80, 1.2f);
        uiRR(x + r * 0.35f, y + r * 0.45f, r * 0.35f, r * 0.18f, r * 0.18f, -0.7f, RGB(170, 255, 235), RGB(255, 190, 240), 110, 40, 0);
        uiRR(x - r * 0.35f, y - r * 0.45f, r * 0.35f, r * 0.2f, r * 0.2f, -0.7f, WHITE, WHITE, 150, 70, 0);
    }
    // music player: song name, what it is doing, and bars that dance to the music
    uiText(&fontS, 173, 112, musName(), NAVY, 255);
    const char *mst = !musDsp ? (musWhy == 2 ? "low memory" : musWhy == 1 ? "no DSP" : "no sound") : !musicOn ? "off" : !musSongReady(musWanted()) ? "loading..." : "playing";
    uiText(&fontS, 301 - uiTextW(&fontS, mst), 112, mst, RGB(40, 110, 190), 255);
    const short *mpcm = musCur == 3 ? mus3Pcm : musCur == 1 ? mus2Pcm : musPcm;
    int mlen = musCur == 3 ? mus3N : musCur == 1 ? mus2N : MUS_N;
    int mpos = musCur >= 0 ? (int)ndspChnGetSamplePos(0) : 0;
    for (int i = 0; i < 22; i++) {
        float lv = 0.1f;
        if (musCur >= 0 && musVol > 0.01f) {
            int a = mpos + i * 300, sum = 0;
            for (int k = 0; k < 300; k += 6) sum += abs(mpcm[(a + k) % mlen]);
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
    char ob[96];
    ob[0] = 0;
    if (netVisit && uic.inside == 1 && uic.hint == 0) snprintf(ob, sizeof(ob), "Visiting %s's house", netVisitName);
    else if (netMode != NET_OFF && uic.hint == 0 && uic.inside != 3) {
        int len = snprintf(ob, sizeof(ob), netPeerCount() ? "With:" : "Waiting for friends...");
        for (int k = 0; k < MAX_PEERS && len < (int)sizeof(ob); k++)
            if (peers[k].used && peers[k].hasLook)
                len += snprintf(ob + len, sizeof(ob) - len, " %s%s", peers[k].name,
                                !peers[k].hasState || (peers[k].st.flags & NF_HIDDEN) ? " (busy)" : peers[k].st.area == uic.inside && (uic.inside != 1 || peers[k].st.house == netHouseNow()) ? "" : peers[k].st.area == 2 ? " (mall)" : peers[k].st.area == 4 ? " (garden)" : peers[k].st.area == 3 ? " (backrooms)" : peers[k].st.area ? " (house)" : " (outside)");
        while (len > 0 && uiTextW(&fontS, ob) > 296) { len = (int)strlen(ob) - 1; ob[len] = 0; }
    }
    const char *h = toastT > 0 ? toastMsg
                    : ob[0] ? ob
                    : uic.hint == 1 ? "Press A to enter the house"
                    : uic.hint == 2 ? "Press A to go outside"
                    : uic.hint == 3 ? "Press A to enter the mall"
                    : uic.hint == 4 ? "Press A to go outside"
                    : uic.hint == 15 ? "Press A: Bubble Car Shop"
                    : uic.hint == 14 ? "Yellow pad: Backrooms     Blue pad: Games"
                    : uic.hint == 12 ? "Press A: Aero Outfit and mannequins"
                    : uic.hint == 13 ? "Press A to ride the lift up or down"
                    : uic.hint == 8 ? "Press A to sit at the beach bar"
                    : uic.hint == 9 ? "Press A to sit on the bench"
                    : uic.hint == 10 ? "Sitting  -  press B or A, or move, to get up"
                    : (uic.hint == 6 && hb[0]) ? hb
                    : uic.hint == 7 ? (hotItem[hotSel] == IT_BLOWER ? "Swimming!  B: fast   A: leap   X: blow bubbles"
                                       : hotItem[hotSel] == IT_NPC ? "Swimming!  B: fast   A: leap   X: NPC Book"
                                       : "Swimming!  B: fast   A: leap   X: splash")
                    : uic.inside == 4 ? gdHintText
                    : uic.inside == 3 ? bkHintText
                    : uic.inside == 2 ? "Walk to the blue doormat to leave the mall"
                    : uic.inside ? "Walk to the doormat to leave  -  tap Home to decorate"
                    : riding ? "Riding!  Pad: glide   B: zoom   A: hop   X: get off"
                    : hotItem[hotSel] == IT_CAR ? "Pad: walk   B: run   A: jump   X: ride Bubble Car"
                    : hotItem[hotSel] == IT_TREE ? "Pad: walk   B: run   A: jump   X: plant tree"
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
static const char *const chSlotNames[W_N] = {"Headset", "Hair", "Glasses", "Tie", "Bag", "Bowl hat", "Dolphin", "Necklace", "Buddy", "Shades", "Jacket", "Skirt", "Antenna"};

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
static const unsigned short npcItemTris[W_N] = {3672, 4432, 2044, 1636, 3624, 1864, 2064, 1116, 1460, SG_TRIS, JACKET_TRIS, SKIRT_TRIS, ANTENNA_TRIS}; // triangles per item (for picking a first outfit)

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
    snprintf(r->line, sizeof(r->line), "Hi! I'm %s. Welcome to Aero Life!", r->name);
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
        wearSt[i] = (unsigned char)(wearAvail(i) ? randomStyle(i) : 0);
        wearCol[i] = (unsigned char)(rand() % NPAL);
    }
    charBuildWear();
    while ((CH_OTHER && !npcWearFits()) || cixOver) { // an NPC (or the mesh space) can only hold so much: take random items off until it fits
        int w = rand() % W_N;
        if (!wearSt[w]) continue;
        wearSt[w] = 0;
        charBuildWear();
    }
}

static void mannEditFinish(void);
static void chEnd(void)
{
    if (chMann >= 0) { mannEditFinish(); return; } // a mannequin was being edited: back to the boutique
    if (chNpc >= 0) { npcEditFinish(); return; } // an NPC was being edited: back to the NPC Book
    uiMode = UI_PLAY;
    uiBaseDirty = 1;
    uiToast(saveChar() ? "Character saved" : "Could not save to the SD card");
}

// ---- Look of the character screens (bottom screen): a green glass room with hexagons, teal glass panels and item tiles ----
static u32 uiSpaceBg[UI_W * UI_H];
static int uiSpaceReady;

static void uiHexLine(float cx, float cy, float r, float w, u32 col, int a)
{
    for (int k = 0; k < 6; k++) {
        float a0 = CPI / 3 * k + CPI / 6, a1 = a0 + CPI / 3;
        uiLine(cx + r * cosf(a0), cy + r * sinf(a0), cx + r * cosf(a1), cy + r * sinf(a1), w, col, a);
    }
}

static void uiSpaceBuild(void)
{
    for (int y = 0; y < UI_H; y++) {
        u32 c = uiLerp(RGB(158, 236, 86), RGB(36, 168, 84), y / (float)UI_H);
        for (int x = 0; x < UI_W; x++) uiBuf[UIX(x, y)] = c;
    }
    for (int k = 0; k < 6; k++) { // soft glows
        uiDisc(70, 30, 100 - k * 14, WHITE, WHITE, 14, 14, 0);
        uiDisc(290, 215, 90 - k * 13, RGB(255, 255, 170), RGB(255, 255, 170), 14, 14, 0);
    }
    uiRR(70, 236, 230, 26, 26, -0.16f, WHITE, WHITE, 70, 0, 0); // a pale swoosh
    static const float hx[7][3] = {{36, 66, 34}, {92, 38, 25}, {262, 30, 32}, {302, 92, 22}, {18, 176, 27}, {298, 196, 36}, {150, 222, 20}};
    for (int i = 0; i < 7; i++) {
        uiHexLine(hx[i][0], hx[i][1], hx[i][2], 3.0f, RGB(255, 196, 40), 150);
        uiHexLine(hx[i][0], hx[i][1], hx[i][2] - 5, 1.4f, WHITE, 90);
    }
    memcpy(uiSpaceBg, uiBuf, sizeof(uiBuf));
    uiSpaceReady = 1;
}

// Teal glass panel
static void uiTeal(int x0, int y0, int x1, int y1, float rad)
{
    uiBox(x0 - 2, y0 - 1, x1 + 2, y1 + 3, rad + 2, RGB(210, 255, 230), RGB(210, 255, 230), 34, 10, 0);
    uiBox(x0, y0 + 2, x1, y1 + 2, rad, RGB(0, 70, 60), RGB(0, 70, 60), 46, 46, 0);
    uiBox(x0, y0, x1, y1, rad, RGB(160, 248, 220), RGB(48, 190, 168), 220, 208, 0);
    uiBox(x0 + 3, y0 + 3, x1 - 3, y0 + (y1 - y0) / 2, rad > 3 ? rad - 2 : 2, WHITE, WHITE, 95, 8, 0);
    uiBox(x0, y0, x1, y1, rad, WHITE, WHITE, 235, 150, 1);
}

static void uiChipG(int id, int x0, int y0, int x1, int y1, const char *txt, int sel)
{
    if (sel) {
        uiButton(id, x0, y0, x1, y1, 8, WHITE, RGB(190, 255, 210));
        uiTextC(&fontS, (x0 + x1) / 2, y0 + 3, txt, RGB(0, 90, 60), 255);
    } else {
        uiButton(id, x0, y0, x1, y1, 8, RGB(105, 228, 195), RGB(15, 140, 125));
        uiTextShC(&fontS, (x0 + x1) / 2, y0 + 3, txt, WHITE);
    }
}

// One item of the item grid: a little glass tile with the item's colour, a green dot when it is worn, and its name
static void uiItemTile(int slot, int x0, int y0, int x1, int y1, int sel)
{
    int avail = wearAvail(slot), worn = avail && wearSt[slot] != 0;
    if (sel) uiButton(B_CH_SLOT + slot, x0, y0, x1, y1, 8, WHITE, RGB(190, 255, 210));
    else uiButton(B_CH_SLOT + slot, x0, y0, x1, y1, 8, RGB(120, 236, 206), RGB(22, 150, 135));
    float cx = (x0 + x1) * 0.5f, cy = y0 + 10.0f;
    if (!avail) {
        uiDisc(cx, cy, 6.5f, RGB(215, 220, 225), RGB(130, 140, 150), 255, 255, 0);
    } else {
        u32 c = uiFromF(pal[wearCol[slot]]);
        uiDisc(cx, cy, 7.0f, WHITE, WHITE, 255, 255, 0);
        uiDisc(cx, cy, 6.0f, worn ? uiLerp(c, WHITE, 0.35f) : RGB(205, 225, 235), worn ? uiMul(c, 0.8f) : RGB(165, 190, 205), 255, 255, 0);
        uiRR(cx - 1.5f, cy - 2.5f, 2.6f, 1.4f, 1.4f, -0.5f, WHITE, WHITE, 220, 80, 0);
    }
    if (worn) {
        uiDisc(x1 - 8, y0 + 7, 4.6f, RGB(150, 255, 100), RGB(20, 170, 50), 255, 255, 0);
        uiDisc(x1 - 8, y0 + 7, 4.6f, WHITE, WHITE, 255, 255, 1.0f);
    }
    uiTextC(&fontS, (x0 + x1) / 2, y0 + 18, chSlotNames[slot], sel ? RGB(0, 90, 60) : WHITE, 255); // (tile is 35 high)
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
    if (!uiSpaceReady) uiSpaceBuild();
    memcpy(uiBuf, uiSpaceBg, sizeof(uiBuf));
    uiBtnN = 0;
    uiGloss(-10, -14, 330, 27, 12, RGB(120, 238, 205), RGB(14, 140, 125));
    uiTextSh(&fontB, 10, 4, chMann >= 0 ? (chMann ? "Boy Mannequin" : "Girl Mannequin") : chNpc >= 0 ? npcRec[chNpc].name : "My Character", WHITE);
    uiButton(B_CH_DONE, 246, 4, 312, 24, 10, RGB(110, 200, 255), RGB(20, 100, 225));
    uiTextShC(&fontS, 279, 7, "Done", WHITE);
    if (chWalk) uiButton(B_CH_WALK, 128, 4, 184, 24, 10, RGB(175, 245, 95), RGB(35, 165, 50));
    else uiButton(B_CH_WALK, 128, 4, 184, 24, 10, RGB(190, 215, 245), RGB(110, 150, 205));
    uiTextShC(&fontS, 156, 7, "Walk", WHITE);
    uiButton(B_CH_RANDOM, 188, 4, 242, 24, 10, RGB(255, 150, 215), RGB(205, 40, 150));
    uiTextShC(&fontS, 215, 7, "Random", WHITE);
    for (int i = 0; i < 3; i++) uiChipG(B_CH_TAB + i, 6 + i * 103, 30, 6 + i * 103 + 101, 51, chTabNames[i], i == chTab);

    if (chTab == 0) { // Shape: pick a part, then move / size / turn it
        for (int i = 0; i < P_N; i++) uiChipG(B_CH_PART + i, 6 + i * 51, 55, 6 + i * 51 + 49, 76, chPartNames[i], i == chPart);
        for (int i = 0; i < 3; i++) uiChipG(B_CH_MODE + i, 6 + i * 68, 81, 6 + i * 68 + 66, 102, chModeNames[i], i == chMode);
        uiText(&fontS, 222, 84, "Mirror", NAVY, 255);
        uiToggle(272, 81, mirrorOn);
        uiBtnAdd(B_CH_MIRROR, 214, 79, 314, 104);
        uiTeal(6, 108, 314, 208, 10);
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
        for (int i = 0; i < 5; i++) uiChipG(B_CH_TGT + i, 6 + i * 62, 55, 6 + i * 62 + 60, 76, chTgtNames[i], i == chColTgt);
        uiTeal(6, 82, 314, 179, 10);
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
        int itemPage = chWSlot / 9; // the item grid: five tiles across, two rows; 9 items a page, the tenth tile flips the page
        for (int cell = 0; cell < 9 && itemPage * 9 + cell < W_N; cell++) {
            int i = itemPage * 9 + cell, row = cell / 5, col = cell % 5, x0 = 6 + col * 62, y0 = 55 + row * 37;
            uiItemTile(i, x0, y0, x0 + 60, y0 + 35, i == chWSlot);
        }
        uiButton(B_CH_MORE, 6 + 4 * 62, 55 + 37, 6 + 4 * 62 + 60, 55 + 37 + 35, 8, RGB(110, 200, 255), RGB(20, 100, 225));
        uiTextShC(&fontS, 6 + 4 * 62 + 30, 55 + 37 + 10, itemPage ? "< Back" : "More >", WHITE);
        uiButton(B_CH_PREV, 6, 131, 46, 151, 10, RGB(110, 200, 255), RGB(20, 100, 225));
        uiTri(30, 135, 30, 147, 20, 141, WHITE, 255);
        uiTeal(50, 131, 270, 151, 10);
        uiTextC(&fontB, 160, 132, wearAvail(chWSlot) ? wearNames[chWSlot][wearSt[chWSlot]] : chWSlot >= W_JACKET ? "Locked - mall boutique" : "Locked - buy in Shop", NAVY, 255);
        uiButton(B_CH_NEXT, 274, 131, 314, 151, 10, RGB(110, 200, 255), RGB(20, 100, 225));
        uiTri(290, 135, 290, 147, 300, 141, WHITE, 255);
        uiTeal(6, 155, 314, 208, 10);
        uiPalGrid(164, 17, 7.0f, wearCol[chWSlot]);
        uiText(&fontS, 12, 217, !wearAvail(chWSlot) ? (chWSlot >= W_JACKET ? "Sold in the mall: 800 bubbles" : "Pop bubbles to buy it") : wearSt[chWSlot] ? "Tap again: next style" : "Tap an item to wear it", NAVY, 255);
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

static void uiShopIcon(int slot, int style, float cx, float cy)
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
    } else if (slot == W_SHADES) {
        const float *lc = lensCol[style >= 1 && style <= SHADE_N ? style : 1];
        u32 frame = RGB(110, 118, 132), lens = RGB((int)(lc[0] * 255), (int)(lc[1] * 255), (int)(lc[2] * 255));
        u32 light = RGB((int)(lc[0] * 127 + 128), (int)(lc[1] * 127 + 128), (int)(lc[2] * 127 + 128));
        uiLine(cx - 14, cy - 3, cx - 16, cy + 3, 2.0f, frame, 255);
        uiLine(cx + 14, cy - 3, cx + 16, cy + 3, 2.0f, frame, 255);
        uiBox((int)cx - 15, (int)cy - 6, (int)cx - 2, (int)cy + 5, 5, light, lens, 255, 255, 0);
        uiBox((int)cx + 2, (int)cy - 6, (int)cx + 15, (int)cy + 5, 5, light, lens, 255, 255, 0);
        uiBox((int)cx - 15, (int)cy - 6, (int)cx - 2, (int)cy + 5, 5, frame, frame, 255, 255, 1.6f);
        uiBox((int)cx + 2, (int)cy - 6, (int)cx + 15, (int)cy + 5, 5, frame, frame, 255, 255, 1.6f);
        uiLine(cx - 3, cy - 3, cx + 3, cy - 3, 2.0f, frame, 255);
        uiDisc(cx - 11, cy - 2, 1.5f, WHITE, WHITE, 220, 220, 0);
        uiDisc(cx + 6, cy - 2, 1.5f, WHITE, WHITE, 220, 220, 0);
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
    const ShopItem *it = &shopList[shopSel];
    if (!itemOwned(it)) wearSt[it->slot] = (unsigned char)(it->style ? it->style : 1);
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
    if (itemOwned(it)) { // already yours: put it on or take it off
        int on = !itemWorn(shopSaved, it);
        shopSaved[it->slot] = (unsigned char)(on ? (it->style ? it->style : 1) : 0);
        shopPreview();
        snprintf(msg, sizeof(msg), on ? "Wearing the %s" : "Took off the %s", it->name);
        uiToast(msg);
    } else if (coins < it->price) {
        snprintf(msg, sizeof(msg), "You need %d more bubbles", it->price - coins);
        uiToast(msg);
    } else {
        coins -= it->price;
        shopOwned |= it->style ? SHADE_BIT(it->style) : 1u << it->slot;
        shopSaved[it->slot] = (unsigned char)(it->style ? it->style : 1);
        shopPreview();
        saveWallet();
        saveChar();
        snprintf(msg, sizeof(msg), "You bought the %s!", it->name);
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
        int x0 = 6 + (k % 3) * 104, y0 = 30 + (k / 3) * 47, x1 = x0 + 100, y1 = y0 + 44, own = itemOwned(it), tx = x0 + 44;
        uiBox(x0, y0, x1, y1, 10, WHITE, RGB(200, 228, 255), 255, 255, 0);
        if (k == shopSel) uiBox(x0, y0, x1, y1, 10, RGB(20, 100, 225), RGB(20, 100, 225), 255, 255, 3.0f);
        else uiBox(x0, y0, x1, y1, 10, RGB(130, 190, 245), RGB(130, 190, 245), 255, 255, 1.2f);
        uiShopIcon(it->slot, it->style, x0 + 22, y0 + 23);
        uiText(&fontS, tx, y0 + 6, it->shortName, NAVY, 255);
        if (own) uiText(&fontS, tx, y0 + 24, itemWorn(shopSaved, it) ? "Worn" : "Owned", RGB(30, 140, 40), 255);
        else {
            snprintf(buf, sizeof(buf), "%d", it->price);
            uiBubbleCoin(tx + 5, y0 + 31, 5);
            uiText(&fontS, tx + 13, y0 + 24, buf, NAVY, 255);
        }
        uiBtnAdd(B_SHOP_CARD + k, x0, y0, x1, y1);
    }

    // the selected item, and the button to buy / wear it
    const ShopItem *it = &shopList[shopSel];
    int own = itemOwned(it);
    uiGlass(6, 174, 314, 236, 12);
    uiText(&fontB, 16, 178, it->name, NAVY, 255);
    uiText(&fontS, 304 - uiTextW(&fontS, it->where), 181, it->where, RGB(40, 110, 190), 255); // where you wear it
    uiText(&fontS, 16, 198, it->desc, RGB(20, 80, 190), 255);
    if (own) uiButton(B_SHOP_BUY, 222, 202, 306, 230, 11, RGB(110, 200, 255), RGB(20, 100, 225));
    else if (coins >= it->price) uiButton(B_SHOP_BUY, 222, 202, 306, 230, 11, RGB(175, 245, 95), RGB(35, 165, 50));
    else uiButton(B_SHOP_BUY, 222, 202, 306, 230, 11, RGB(200, 210, 225), RGB(130, 145, 170));
    if (own) uiTextShC(&fontS, 264, 209, itemWorn(shopSaved, it) ? "Take off" : "Wear", WHITE);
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
    else if (itemOwned(it)) uiText(&fontS, 16, 216, "You own this one", RGB(30, 140, 40), 255);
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
    if (netVisit) { uiToast("Go back home first"); return; }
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

// ---- Title screen: big glossy "Aero Life" with flowing swooshes ----------------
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
// Draws the title word with a glow, shadow, outline and glossy fill. With targetW = 0 the font is used
// at its own size (sharp); otherwise it is scaled to targetW pixels wide. Returns the height it used.
#define TT_PAD 8
#define TA_W 256
#define TA_H 72
static unsigned char tcA[TA_W * TA_H], tcB[UI_W * 100], tcC[UI_W * 100], tcD[UI_W * 100];
static int uiTitleText(const UiFont *f, const char *s, int cx, int top, int targetW)
{
    int w1 = uiTextW(f, s) + 2, h1 = f->h;
    if (w1 > TA_W) w1 = TA_W;
    if (h1 > TA_H) h1 = TA_H;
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
                if (b[yy * g->gw + xx] > tcA[yy * TA_W + x]) tcA[yy * TA_W + x] = b[yy * g->gw + xx];
            }
        pen += g->adv;
    }
    float sc = targetW > 0 ? targetW / (float)w1 : 1.0f;
    int W = (int)(w1 * sc), H = (int)(h1 * sc);
    while (W + 2 * TT_PAD > UI_W || H + 2 * TT_PAD > 100) { sc *= 0.95f; W = (int)(w1 * sc); H = (int)(h1 * sc); }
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
                    if (xx >= 0 && xx < w1 && yy >= 0 && yy < h1) v += tcA[yy * TA_W + xx] * wgt;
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

// The welcome scene's own Frutiger Aero backdrop: aqua sky, bright sun with rays and lens flares, glass bubbles, glossy swooshes
static void uiBuildIntroBg(void)
{
    for (int y = 0; y < UI_H; y++) {
        float t = y / 140.0f;
        u32 c = t < 0.55f ? uiLerp(RGB(0, 105, 235), RGB(35, 190, 255), t / 0.55f)
                          : uiLerp(RGB(35, 190, 255), RGB(205, 249, 255), clamp01((t - 0.55f) / 0.45f));
        for (int x = 0; x < UI_W; x++) uiBuf[UIX(x, y)] = c;
    }
    const float sx = 246, sy = 60;
    uiSoft(sx, sy, 125, RGB(255, 255, 205), 200);
    for (int k = 0; k < 8; k++) { // sunbeams
        float a = 1.75f + k * 0.22f, w = 0.045f + 0.012f * (k & 1);
        uiTri(sx, sy, sx + cosf(a - w) * 420, sy + sinf(a - w) * 420, sx + cosf(a + w) * 420, sy + sinf(a + w) * 420, WHITE, 24);
    }
    uiSoft(sx, sy, 44, WHITE, 255);
    uiDisc(sx, sy, 12, WHITE, RGB(255, 255, 220), 255, 255, 0);
    static const u32 flareCol[5] = {RGB(120, 255, 230), RGB(210, 255, 120), RGB(255, 175, 240), RGB(130, 215, 255), RGB(255, 245, 150)};
    static const float flareK[5] = {0.28f, 0.42f, 0.58f, 0.76f, 0.92f};
    for (int k = 0; k < 5; k++) { // lens flares along a line from the sun
        float fx = sx + (40 - sx) * flareK[k], fy = sy + (124 - sy) * flareK[k], fr = 7 + 14 * flareK[k] * (k & 1 ? 0.6f : 1.0f);
        uiDisc(fx, fy, fr, flareCol[k], flareCol[k], 70, 30, 0);
        uiDisc(fx, fy, fr, WHITE, WHITE, 120, 70, 1.3f);
    }
    uiBox(-20, -40, 340, 66, 50, WHITE, WHITE, 60, 0, 0); // glassy shine across the top
    uiRibbon(96, 16, 6.8f, 0.4f, -26, 26, RGB(255, 255, 255), RGB(150, 235, 255), 130);
    uiRibbon(118, 12, 6.0f, 2.2f, 22, 17, RGB(170, 255, 220), RGB(255, 255, 255), 115);
    uiRibbon(86, 10, 7.4f, 3.9f, 30, 12, RGB(120, 215, 255), RGB(255, 255, 255), 105);
    uiRibbon(60, 9, 5.2f, 1.1f, -18, 10, RGB(200, 255, 235), RGB(255, 255, 255), 90);
    static const short bub[5][3] = {{36, 66, 22}, {290, 96, 16}, {112, 28, 12}, {214, 112, 18}, {262, 62, 9}};
    for (int i = 0; i < 5; i++) { // big glass bubbles
        float x = bub[i][0], y = bub[i][1], r = bub[i][2];
        uiDisc(x, y, r, WHITE, WHITE, 14, 42, 0);
        uiDisc(x, y, r, WHITE, WHITE, 160, 90, 1.4f);
        uiRR(x + r * 0.35f, y + r * 0.45f, r * 0.35f, r * 0.18f, r * 0.18f, -0.7f, RGB(170, 255, 235), RGB(255, 190, 240), 120, 40, 0);
        uiRR(x - r * 0.35f, y - r * 0.45f, r * 0.35f, r * 0.2f, r * 0.2f, -0.7f, WHITE, WHITE, 170, 70, 0);
    }
    for (int y = 146; y < UI_H; y++) { // lush green below the horizon (the talk box sits on it)
        u32 c = uiLerp(RGB(190, 250, 80), RGB(35, 150, 45), clamp01((y - 146) / 90.0f));
        for (int x = 0; x < UI_W; x++) uiBuf[UIX(x, y)] = c;
    }
}

// ---- Discord invite on the title screen: a "Discord" button (top left) that flashes up the QR code + link ----
// 25x25 QR code for https://discord.gg/ez2xe4kQRn (one row per number, bit 24 = leftmost module)
#define DQ_N 25
#define DQ_S 6                         // pixels per module (150 px wide, big enough to scan from a phone)
#define DQ_X 85                        // top-left of the code
#define DQ_Y 16
static int discordOpen;                // 1 = the QR code is showing
static const unsigned int discordQR[DQ_N] = {
    0x1FCD67FU, 0x1052E41U, 0x175C65DU, 0x174C25DU, 0x175275DU, 0x1058241U, 0x1FD557FU, 0x0018400U, 0x1A66F76U, 0x16A78C1U, 0x03CC833U, 0x0E00B90U, 0x16E09CBU, 0x0787C6DU, 0x17CA9F5U, 0x0FA4852U, 0x195F5FCU, 0x0017919U, 0x1FDDF5BU, 0x104F11CU, 0x1746DF8U, 0x175453CU, 0x174CF35U, 0x1051F08U, 0x1FD5BA3U
};

// the code itself: a white square with a quiet border, then a block for every dark module
static void uiDiscordQR(void)
{
    for (int y = DQ_Y - 8; y < DQ_Y + DQ_N * DQ_S + 8; y++)
        for (int x = DQ_X - 8; x < DQ_X + DQ_N * DQ_S + 8; x++) uiBlend(x, y, WHITE, 255);
    for (int r = 0; r < DQ_N; r++)
        for (int c = 0; c < DQ_N; c++)
            if ((discordQR[r] >> (DQ_N - 1 - c)) & 1)
                for (int yy = 0; yy < DQ_S; yy++)
                    for (int xx = 0; xx < DQ_S; xx++)
                        uiBlend(DQ_X + c * DQ_S + xx, DQ_Y + r * DQ_S + yy, RGB(0, 0, 0), 255);
}

// the popup (still parts): dimmed title, white card, link, and a full-screen "tap to close" touch area
static void uiDiscordPopup(void)
{
    uiBox(0, 0, UI_W, UI_H, 0, RGB(0, 30, 80), RGB(0, 30, 80), 150, 150, 0);
    uiBox(73, 7, 247, 181, 12, RGB(0, 40, 100), RGB(0, 40, 100), 60, 60, 0); // soft shadow
    uiBox(73, 4, 247, 178, 12, WHITE, WHITE, 255, 255, 0);
    uiBox(73, 4, 247, 178, 12, RGB(20, 100, 225), RGB(20, 100, 225), 255, 255, 2.0f);
    uiGlass(60, 183, 260, 205, 10);
    uiTextC(&fontS, 160, 186, "discord.gg/ez2xe4kQRn", NAVY, 255);
    uiTextShC(&fontS, 160, 214, "Tap anywhere to close", WHITE);
    uiBtnAdd(B_DISCORD_CLOSE, 0, 0, UI_W, UI_H);
}

// the popup (moving parts): a pulsing glow ring, the QR code kept clear of the bubbles, and the white flash when it opens
static void uiDiscordDyn(void)
{
    int a = (int)(90 + 165 * (sinf(uiFrameN * 0.2f) + 1) * 0.5f);
    uiBox(69, 0, 251, 182, 14, WHITE, WHITE, a, a, 3.0f);
    uiDiscordQR();
    if (flashT > 0) uiBox(0, 0, UI_W, UI_H, 0, WHITE, WHITE, flashT * 14, flashT * 14, 0);
}

static void uiBaseTitle(void)
{
    memcpy(uiBuf, uiBg, sizeof(uiBuf));
    // flowing swooshes behind the logo
    uiRibbon(96, 16, 6.8f, 0.4f, -26, 26, RGB(255, 255, 255), RGB(150, 235, 255), 120);
    uiRibbon(118, 12, 6.0f, 2.2f, 22, 17, RGB(170, 255, 220), RGB(255, 255, 255), 105);
    uiRibbon(86, 10, 7.4f, 3.9f, 30, 12, RGB(120, 215, 255), RGB(255, 255, 255), 95);
    if (introStep >= 0) { // the welcome scene: its own backdrop here, the moving parts are drawn live (uiDynTitle)
        uiBuildIntroBg();
        uiBtnAdd(B_INTRO_NEXT, 0, 0, UI_W, UI_H);
        uiBtnAdd(B_INTRO_SKIP, 262, 8, 312, 28);
        return;
    }
    memset(titleMask, 0, sizeof(titleMask));
    titleY0 = UI_H; titleY1 = 0;
    int h1 = uiTitleText(&fontT, "Aero", 160, 4, 0);
    uiTitleText(&fontT, "Life", 160, 4 + h1 - 14, 0);
    if (acctOpen) { // create your account (first time) or log in (later)
        uiGlass(10, 108, 310, 238, 16);
        uiTextC(&fontB, 160, 112, acctOpen == 1 ? "Create your account" : "Welcome back!", NAVY, 255);
        for (int r = 0; r < 2; r++) { // row 0: name, row 1: password
            int y0 = 136 + r * 25;
            uiBox(24, y0, 296, y0 + 22, 11, WHITE, RGB(214, 236, 255), 255, 255, 0);
            uiBox(24, y0, 296, y0 + 22, 11, RGB(20, 100, 225), RGB(20, 100, 225), 255, 255, 1.5f);
        }
        uiText(&fontS, 34, 139, "Name", RGB(40, 110, 190), 255);
        uiTextClip(&fontB, 100, 136, profName, 150, NAVY);
        uiText(&fontS, 34, 164, "Password", RGB(40, 110, 190), 255);
        int pn = (int)strlen(acctPass);
        if (pn > 0) {
            char dots[PASS_MAX + 4];
            memset(dots, '*', pn);
            dots[pn] = 0;
            uiText(&fontB, 100, 163, dots, NAVY, 255);
        } else {
            uiText(&fontS, 100, 164, "tap to type", RGB(110, 140, 185), 255);
        }
        if (acctOpen == 1) {
            uiTextClip(&fontS, 262, 139, "edit", 30, RGB(110, 140, 185));
            uiBtnAdd(B_ACCT_NAME, 24, 136, 296, 158);
        }
        uiBtnAdd(B_ACCT_PASS, 24, 161, 296, 183);
        uiButton(acctOpen == 1 ? B_ACCT_CREATE : B_ACCT_LOGIN, 60, 189, 260, 215, 13, RGB(175, 245, 95), RGB(35, 165, 50));
        uiTextShC(&fontB, 160, 193, acctOpen == 1 ? "Create account" : "Log in", WHITE);
        return;
    }
    uiGlass(88, 146, 232, 164, 9);
    uiTextC(&fontS, 160, 148, "made by mhycakes", NAVY, 255);
    uiButton(B_START, 20, 172, 152, 208, 18, RGB(175, 245, 95), RGB(35, 165, 50));
    uiTextShC(&fontB, 86, 181, "Start", WHITE);
    uiButton(B_MULTI, 168, 172, 300, 208, 18, RGB(120, 205, 255), RGB(15, 95, 230));
    uiTextShC(&fontB, 234, 181, "Multiplayer", WHITE);
    uiButton(B_DISCORD, 8, 8, 84, 30, 11, RGB(195, 175, 255), RGB(105, 65, 220));
    uiTextShC(&fontS, 46, 12, "Discord", WHITE);
    if (discordOpen) uiDiscordPopup();
}

// ---- Welcome scene (first time the game opens): Siopao the cat chats while the scenery drifts past ----

#define INTRO_N 5
static const char *const introTxt[INTRO_N][2] = {
    {"Meow! Welcome to Aero Life!", "I'm Siopao, and I'll be your guide."},
    {"Everything here is sunny and shiny,", "and the sky is full of bubbles!"},
    {"You can decorate your own house, swim", "at the beach, and shop at the mall."},
    {"You can even visit friends who are", "nearby, using wireless play!"},
    {"But first, I need to know who you are.", "Let's make your account!"},
};
static int introLen(void) { return (int)(strlen(introTxt[introStep][0]) + strlen(introTxt[introStep][1])); }
static int introShown(void) { return introT / 2; } // letters showing so far

static float introWrap(float v, float span) { v = fmodf(v, span); return v < 0 ? v + span : v; }

static void uiDrawIntro(void)
{
    const float t = (float)uiFrameN;
    // twinkling sparkles
    static const short st[6][3] = {{30, 40, 8}, {74, 104, 6}, {240, 90, 7}, {300, 130, 6}, {124, 20, 5}, {206, 58, 6}};
    for (int i = 0; i < 6; i++) {
        float tw = (sinf(t * 0.09f + i * 1.9f) + 1) * 0.5f, sz = st[i][2] * (0.4f + 0.6f * tw);
        int a = (int)(230 * tw);
        uiSoft(st[i][0], st[i][1], sz * 1.4f, WHITE, a / 2);
        uiLine(st[i][0] - sz, st[i][1], st[i][0] + sz, st[i][1], 1.3f, WHITE, a);
        uiLine(st[i][0], st[i][1] - sz, st[i][0], st[i][1] + sz, 1.3f, WHITE, a);
    }
    // clouds drifting by
    for (int k = 0; k < 4; k++) {
        float x = introWrap(k * 110 - t * (0.25f + 0.07f * k), 440) - 60, y = 40 + (k * 37) % 70;
        uiSoft(x, y, 30, WHITE, 120); uiSoft(x + 24, y + 4, 22, WHITE, 110); uiSoft(x - 22, y + 6, 20, WHITE, 100);
    }
    // two rolling hills sliding past (like looking out of a train window)
    for (int layer = 0; layer < 2; layer++) {
        float sp = layer ? 1.5f : 0.6f, base = layer ? 138.0f : 126.0f;
        u32 ca = layer ? RGB(205, 255, 90) : RGB(130, 238, 175), cb = layer ? RGB(40, 150, 50) : RGB(35, 165, 115);
        for (int x = 0; x < UI_W; x++) {
            float o = x + t * sp * 0.5f * (layer ? 2 : 1);
            float h = base + (layer ? 7 : 9) * sinf(o * (layer ? 0.034f : 0.021f) + layer) + 4 * sinf(o * 0.071f + 1.3f * layer);
            for (int y = (int)h; y < 154; y++)
                uiBlend(x, y, uiLerp(ca, cb, clamp01((y - h) / 26.0f)), y == (int)h ? (int)(255 * (1 - (h - floorf(h)))) : 255);
            uiBlend(x, (int)h + 1, WHITE, layer ? 120 : 80); // a glossy highlight along the crest
            uiBlend(x, (int)h + 2, WHITE, layer ? 50 : 30);
        }
        if (layer) // little round trees on the near hill
            for (int k = 0; k < 5; k++) {
                float x = introWrap(k * 91 - t * sp, 455) - 45, o = x + t * sp;
                float h = base + 7 * sinf(o * 0.034f + 1) + 4 * sinf(o * 0.071f + 1.3f);
                uiLine(x, h + 2, x, h - 8, 2.6f, RGB(130, 85, 45), 255);
                uiDisc(x, h - 15, 8, RGB(200, 255, 120), RGB(40, 160, 60), 255, 255, 0);
                uiRR(x - 2.5f, h - 18, 2.6f, 1.6f, 1.6f, -0.6f, WHITE, WHITE, 170, 60, 0);
            }
    }
    // Siopao, the guide: a round, bun-shaped cat that bobs, blinks, wiggles its ears and talks
    const int typing = introShown() < introLen();
    float cx = 160, cy = 82 + 3.5f * sinf(t * 0.08f), r = 29;
    const u32 fur0 = RGB(255, 246, 228), fur1 = RGB(246, 196, 138), earIn = RGB(255, 165, 190);
    uiSoft(160, 134, 24, RGB(0, 90, 40), 38);
    uiSoft(cx, cy, r * 1.9f, RGB(255, 250, 225), 100);
    for (int k = 0; k < 3; k++) { // a little steam rising off the bun
        float ph = fmodf(t * 0.35f + k * 9.0f, 27.0f);
        uiSoft(cx + (k - 1) * 11 + 3 * sinf(t * 0.07f + k * 2), cy - 36 - ph, 5.5f + ph * 0.12f, WHITE, (int)(150 * (1 - ph / 27.0f)));
    }
    float wig = 1.2f * sinf(t * 0.06f);
    for (int e = -1; e <= 1; e += 2) { // ears (behind the head)
        float ox = cx + e * 25, base = cy - 8;
        uiTri(cx + e * 29.0f, base + 2, ox - e * 2 + wig * e, cy - r - 11, cx + e * 7.0f, cy - r + 3, RGB(240, 175, 112), 255);
        uiTri(cx + e * 27.5f, base, ox - e * 2 + wig * e, cy - r - 8.5f, cx + e * 9.0f, cy - r + 4, fur0, 255);
        uiTri(cx + e * 24.0f, base - 3, ox - e * 2 + wig * e, cy - r - 3, cx + e * 13.0f, cy - r + 6, earIn, 255);
    }
    uiDisc(cx, cy, r, fur0, fur1, 255, 255, 0);
    uiDisc(cx, cy, r, RGB(225, 160, 100), RGB(225, 160, 100), 200, 120, 1.5f);
    uiRR(cx - r * 0.3f, cy - r * 0.55f, r * 0.42f, r * 0.15f, r * 0.15f, -0.45f, WHITE, WHITE, 215, 60, 0);
    uiLine(cx, cy - r + 3, cx, cy - r + 11, 2.4f, RGB(230, 150, 90), 220); // tabby stripes
    uiLine(cx - 6, cy - r + 4, cx - 4.5f, cy - r + 9.5f, 2.2f, RGB(230, 150, 90), 220);
    uiLine(cx + 6, cy - r + 4, cx + 4.5f, cy - r + 9.5f, 2.2f, RGB(230, 150, 90), 220);
    int blink = ((uiFrameN + 30) % 160) < 6;
    for (int e = -1; e <= 1; e += 2) {
        float ex = cx + e * 11.5f, ey = cy - 1;
        if (blink) uiLine(ex - 4, ey, ex + 4, ey, 2.2f, NAVY, 255);
        else { uiDisc(ex, ey, 4.8f, RGB(40, 70, 130), RGB(8, 25, 70), 255, 255, 0); uiDisc(ex - 1.3f, ey - 1.8f, 1.7f, WHITE, WHITE, 255, 255, 0); }
        uiSoft(cx + e * 20.0f, cy + 8, 6.5f, RGB(255, 130, 170), 150);
        for (int w = 0; w < 3; w++) // whiskers
            uiLine(cx + e * 17.0f, cy + 6 + w * 3.2f, cx + e * 33.0f, cy + 2 + w * 6.0f, 1.2f, RGB(150, 105, 75), 190);
    }
    uiDisc(cx, cy + 5.5f, 2.6f, RGB(255, 150, 175), RGB(235, 95, 135), 255, 255, 0); // nose
    if (typing) {
        float o = 0.5f + 0.5f * sinf(t * 0.9f);
        uiRR(cx, cy + 12, 3.4f, 1.3f + 3.0f * o, 1.8f + 1.5f * o, 0, RGB(120, 30, 60), RGB(215, 80, 120), 255, 255, 0);
    } else { // a little "w" smile
        uiLine(cx, cy + 8, cx, cy + 10, 1.6f, RGB(120, 60, 50), 255);
        uiLine(cx, cy + 10, cx - 3, cy + 12, 1.7f, RGB(120, 60, 50), 255);
        uiLine(cx, cy + 10, cx + 3, cy + 12, 1.7f, RGB(120, 60, 50), 255);
        uiLine(cx - 3, cy + 12, cx - 5, cy + 10.5f, 1.7f, RGB(120, 60, 50), 255);
        uiLine(cx + 3, cy + 12, cx + 5, cy + 10.5f, 1.7f, RGB(120, 60, 50), 255);
    }
    // top bar and skip
    uiGlass(80, 8, 240, 30, 10);
    uiTextC(&fontS, 160, 12, "Welcome to Aero Life", NAVY, 255);
    uiGloss(262, 8, 312, 28, 9, RGB(255, 225, 100), RGB(235, 150, 10));
    uiTextShC(&fontS, 287, 11, "Skip", WHITE);
    // the talk box
    uiBox(6, 154, 314, 236, 12, WHITE, RGB(200, 228, 255), 255, 255, 0);
    uiBox(6, 154, 314, 236, 12, RGB(20, 100, 225), RGB(20, 100, 225), 255, 255, 2.5f);
    uiText(&fontB, 16, 158, "Siopao", RGB(20, 80, 190), 255);
    int shown = introShown();
    for (int ln = 0; ln < 2; ln++) {
        char b[48];
        int n = (int)strlen(introTxt[introStep][ln]), take = shown < n ? shown : n;
        if (take < 0) take = 0;
        memcpy(b, introTxt[introStep][ln], take);
        b[take] = 0;
        uiTextClip(&fontS, 16, 182 + ln * 16, b, 290, NAVY);
        shown -= n;
    }
    for (int d = 0; d < INTRO_N; d++) // which talk you are on
        uiDisc(20 + d * 11, 227, 3.2f, d == introStep ? RGB(20, 100, 225) : RGB(190, 215, 240), d == introStep ? RGB(10, 60, 170) : RGB(160, 195, 230), 255, 255, 0);
    if (!typing && (uiFrameN / 14) % 2 == 0) uiTextC(&fontS, 240, 214, introStep == INTRO_N - 1 ? "Press A  -  let's go!" : "Press A  -  next", RGB(40, 110, 190), 255);
}

static void uiTitleFlash(void)
{
    if (flashT > 0) uiBox(0, 0, UI_W, UI_H, 0, WHITE, WHITE, flashT * 14, flashT * 14, 0);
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
    if (introStep >= 0) { uiDrawIntro(); uiTitleFlash(); return; }
    if (discordOpen) { uiDiscordDyn(); return; }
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
    static const short st[6][3] = {{300, 66, 8}, {286, 24, 9}, {250, 100, 6}, {64, 136, 7}, {290, 140, 6}, {150, 6, 5}};
    for (int i = 0; i < 6; i++) {
        float tw = (sinf(uiFrameN * 0.09f + i * 1.9f) + 1) * 0.5f;
        float sz = st[i][2] * (0.4f + 0.6f * tw);
        int a = (int)(230 * tw);
        uiSoft(st[i][0], st[i][1], sz * 1.4f, WHITE, a / 2);
        uiLine(st[i][0] - sz, st[i][1], st[i][0] + sz, st[i][1], 1.3f, WHITE, a);
        uiLine(st[i][0], st[i][1] - sz, st[i][0], st[i][1] + sz, 1.3f, WHITE, a);
    }
    float pu = (sinf(uiFrameN * 0.1f) + 1) * 0.5f;
    if (acctOpen) { // the main button flashes so you see it straight away
        float fl = (sinf(uiFrameN * 0.22f) + 1) * 0.5f;
        uiBox(56, 186, 264, 218, 17, RGB(235, 255, 190), RGB(235, 255, 190), (int)(10 + 70 * fl), 0, 0);
        uiBox(60, 189, 260, 215, 13, WHITE, WHITE, (int)(60 * fl), (int)(20 * fl), 0);
        uiTextC(&fontS, 160, 220, toastT > 0 ? toastMsg : acctOpen == 1 ? "Pick a name and a password to begin" : "Type your password to continue",
                toastT > 0 ? RGB(200, 90, 0) : NAVY, 255);
        uiTitleFlash();
        return;
    }
    // the Start button glows gently
    uiBox(18, 170, 154, 210, 20, RGB(210, 255, 170), RGB(210, 255, 170), (int)(8 + 36 * pu), 0, 0);
    uiTextShC(&fontS, 160, 216, toastT > 0 ? toastMsg : "Press A or tap Start   -   START quits", WHITE);
}

// ---- Title screen fly-through ---------------------------------------------------------------
// Instead of circling the character, the title screen flies the camera on a loop through the park:
// the mall, the sand path, the Bubble Fountain Court, the Broken Globe, the Aero Dome and the beach
// with its waterfall. The route is a smooth curve through the points below.
//   x, z = where the camera is, h = its height above the ground,
//   yo   = how far it looks away from the way it is moving, in degrees (+ = to the right, - = to the left),
//   pt   = tilt up or down in radians (+ = down, - = up)
typedef struct { float x, z, h, yo, pt; } TfWp;
static const TfWp tfWp[] = {
    // along the path from the beach back to the bench, then round the front of the mall
    {-13.0f,  -8.5f, 2.4f,  35,  0.05f},
    {-19.5f, -10.0f, 2.4f,  40,  0.04f},
    {-24.5f, -14.0f, 2.5f,  15,  0.02f},
    {-27.0f, -19.5f, 2.8f, -25, -0.02f},
    {-25.5f, -23.5f, 3.0f, -55, -0.04f},
    {-18.5f, -25.5f, 2.8f, -60, -0.02f},
    {-11.5f, -30.0f, 2.5f, -25,  0.02f},
    // up the sand path to the fountain court
    { -9.0f, -35.0f, 2.4f,   0,  0.04f},
    { -8.0f, -42.0f, 2.4f,   0,  0.05f},
    { -3.5f, -49.0f, 2.4f,   0,  0.05f},
    {  0.0f, -56.0f, 2.5f,   0,  0.04f},
    {  0.0f, -64.5f, 2.6f,   0,  0.02f},   // under the hedge arch
    // round the fountain (the camera keeps looking at the statues)
    {  1.5f, -69.0f, 3.0f, -40,  0.04f},
    {  6.5f, -73.5f, 3.2f, -75,  0.02f},
    { 10.0f, -81.5f, 3.2f, -80,  0.00f},
    {  7.1f, -88.6f, 3.2f, -80,  0.00f},
    {  0.0f, -91.5f, 3.2f, -80,  0.00f},
    { -7.1f, -88.6f, 3.2f, -80,  0.00f},
    {-10.0f, -81.5f, 3.2f, -80,  0.02f},
    { -7.5f, -74.0f, 3.0f, -70,  0.03f},
    { -3.5f, -68.0f, 2.8f, -30,  0.03f},
    { -1.0f, -64.5f, 2.6f,   0,  0.03f},   // back out through the arch
    // out on the grass: look up at the Broken Globe, then turn and head east
    { -1.5f, -61.0f, 2.6f,   0,  0.04f},
    { -5.5f, -57.8f, 2.7f,  10,  0.02f},
    {-12.0f, -57.0f, 2.8f,  15,  0.00f},
    {-19.0f, -60.0f, 3.2f,  25, -0.20f},
    {-27.0f, -66.0f, 3.6f,  15, -0.34f},
    {-34.0f, -62.0f, 3.2f,  20, -0.26f},
    {-33.0f, -54.0f, 2.8f,   5, -0.08f},
    {-26.0f, -49.0f, 2.5f,   0,  0.04f},
    // east along the grass to the Aero Dome
    {-14.0f, -48.0f, 2.4f,   0,  0.05f},
    {  0.0f, -48.5f, 2.4f,   0,  0.05f},
    { 14.0f, -50.0f, 2.4f, -20,  0.05f},
    { 22.0f, -51.0f, 2.5f, -50,  0.03f},
    { 31.0f, -52.5f, 2.6f, -70,  0.02f},
    { 38.0f, -53.5f, 2.6f, -55,  0.03f},
    { 42.5f, -49.5f, 2.6f, -35,  0.03f},
    // south past the beach bar and the grassy cliff
    { 41.0f, -42.0f, 2.5f, -25,  0.03f},
    { 38.5f, -35.0f, 2.5f, -45, -0.02f},
    { 38.0f, -27.0f, 2.5f, -30, -0.02f},
    { 40.0f, -19.0f, 2.4f,  -5,  0.04f},
    // along the front of the pool, looking at the waterfall
    { 46.0f, -12.0f, 2.2f,   0,  0.05f},
    { 51.0f,  -6.5f, 2.0f, -40,  0.00f},
    { 58.0f,  -5.0f, 1.8f, -60, -0.10f},
    // glide out over the water towards the waterfall, then turn east over the water
    { 63.0f,  -8.0f, 1.6f, -20, -0.14f},
    { 66.0f, -12.0f, 1.5f,   0, -0.28f},
    { 67.5f, -14.5f, 1.5f,   0, -0.30f},
    { 71.5f, -15.0f, 1.4f,  25, -0.06f},
    { 77.0f, -13.5f, 1.4f,  10,  0.06f},
    { 79.0f,  -8.5f, 1.8f,   0,  0.08f},
    // back round the front of the sand, and west along the path to the start
    { 72.0f,  -3.5f, 2.2f,   0,  0.06f},
    { 62.0f,  -3.0f, 2.2f,   0,  0.05f},
    { 53.0f,  -5.0f, 2.2f,   0,  0.05f},
    { 46.0f,  -9.5f, 2.3f,   0,  0.05f},
    { 41.0f, -14.7f, 2.4f,   0,  0.05f},
    { 37.0f, -13.8f, 2.4f,   0,  0.05f},
    { 32.0f, -12.4f, 2.4f,   0,  0.05f},
    { 27.0f, -10.5f, 2.4f,   0,  0.05f},
    { 20.0f,  -9.0f, 2.4f,   0,  0.05f},
    { 13.0f,  -7.5f, 2.4f,   0,  0.05f},
    {  6.0f,  -6.0f, 2.4f,   0,  0.05f},
    { -1.0f,  -6.0f, 2.4f,   0,  0.05f},
    { -8.0f,  -7.0f, 2.4f,  10,  0.05f},
};
#define TF_N ((int)(sizeof(tfWp) / sizeof(tfWp[0])))
#define TF_SUB 24                   // little steps along each stretch of the curve
#define TF_MAXN 80                  // most points the route may have
#define TF_SPEED 5.0f               // how fast the camera flies (units per second)
static float tfX[TF_MAXN * TF_SUB], tfZ[TF_MAXN * TF_SUB], tfH[TF_MAXN * TF_SUB], tfYo[TF_MAXN * TF_SUB], tfPt[TF_MAXN * TF_SUB];
static float tfTan[TF_MAXN * TF_SUB];      // the way the route points at each step (a yaw)
static float tfLen[TF_MAXN * TF_SUB + 1];  // how far along the route each step is
static int tfSteps;
static float tfDist;                       // how far along the route the camera is now
static int tfBuilt;

static float tfWrap(float a) { while (a > 3.14159265f) a -= 6.2831853f; while (a < -3.14159265f) a += 6.2831853f; return a; }
static float tfCR(float p0, float p1, float p2, float p3, float u) // Catmull-Rom: a smooth curve through p1 and p2
{
    return 0.5f * ((2.0f * p1) + (-p0 + p2) * u + (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3) * u * u + (-p0 + 3.0f * p1 - 3.0f * p2 + p3) * u * u * u);
}
static void tfBuild(void)
{
    int n = TF_N < TF_MAXN ? TF_N : TF_MAXN;
    tfSteps = 0;
    for (int i = 0; i < n; i++) {
        const TfWp *a = &tfWp[(i + n - 1) % n], *b = &tfWp[i], *c = &tfWp[(i + 1) % n], *d = &tfWp[(i + 2) % n];
        for (int k = 0; k < TF_SUB; k++) {
            float u = (float)k / TF_SUB;
            int j = tfSteps++;
            tfX[j] = tfCR(a->x, b->x, c->x, d->x, u);
            tfZ[j] = tfCR(a->z, b->z, c->z, d->z, u);
            tfH[j] = tfCR(a->h, b->h, c->h, d->h, u);
            tfYo[j] = tfCR(a->yo, b->yo, c->yo, d->yo, u);
            tfPt[j] = tfCR(a->pt, b->pt, c->pt, d->pt, u);
        }
    }
    tfLen[0] = 0;
    for (int j = 0; j < tfSteps; j++) {
        int k = (j + 1) % tfSteps;
        tfLen[j + 1] = tfLen[j] + sqrtf((tfX[k] - tfX[j]) * (tfX[k] - tfX[j]) + (tfZ[k] - tfZ[j]) * (tfZ[k] - tfZ[j]));
    }
    for (int j = 0; j < tfSteps; j++) { // the way the route points: from two steps back to two steps ahead
        int p = (j + tfSteps - 2) % tfSteps, q = (j + 2) % tfSteps;
        tfTan[j] = atan2f(tfX[q] - tfX[p], -(tfZ[q] - tfZ[p]));
    }
    tfBuilt = 1;
}
// Moves the camera one frame along the route. Gives where it is, how high, and where it looks.
// first = 1 on the very first frame (the camera snaps to the start instead of easing round to it).
static void tfStep(int first, float *x, float *z, float *h, float *yaw, float *pitch)
{
    if (!tfBuilt) tfBuild();
    if (first) tfDist = 0;
    else tfDist += TF_SPEED / 60.0f;
    float total = tfLen[tfSteps];
    if (tfDist >= total) tfDist -= total;
    int lo = 0, hi = tfSteps - 1; // the step we are on (binary search)
    while (lo < hi) { int mid = (lo + hi + 1) / 2; if (tfLen[mid] <= tfDist) lo = mid; else hi = mid - 1; }
    int j = lo, k = (j + 1) % tfSteps;
    float seg = tfLen[j + 1] - tfLen[j], f = seg > 0.0001f ? (tfDist - tfLen[j]) / seg : 0.0f;
    *x = tfX[j] + (tfX[k] - tfX[j]) * f;
    *z = tfZ[j] + (tfZ[k] - tfZ[j]) * f;
    *h = tfH[j] + (tfH[k] - tfH[j]) * f;
    float want = tfTan[j] + tfWrap(tfTan[k] - tfTan[j]) * f + (tfYo[j] + (tfYo[k] - tfYo[j]) * f) * (3.14159265f / 180.0f);
    float wp = tfPt[j] + (tfPt[k] - tfPt[j]) * f;
    if (first) { *yaw = tfWrap(want); *pitch = wp; }
    else { *yaw = tfWrap(*yaw + tfWrap(want - *yaw) * 0.10f); *pitch += (wp - *pitch) * 0.10f; } // (eases, so the picture glides)
}

// Leave the title: the camera swings round to behind the character
static void titleBegin(void)
{
    discordOpen = 0;
    uiMode = UI_PLAY;
    uiBaseDirty = 1;
    camYaw = fmodf(camYaw, 2 * CPI);
    if (camYaw > CPI) camYaw -= 2 * CPI;
    else if (camYaw < -CPI) camYaw += 2 * CPI;
    camYawT = 0; camPitchT = 0; camDistT = 5.0f;
}

// ---- The Multiplayer screen ----------------------------------------------
static void uiBaseMulti(void)
{
    char b[64];
    memcpy(uiBuf, uiBg, sizeof(uiBuf));
    uiGlass(10, 6, 310, 34, 12);
    uiTextC(&fontB, 160, 11, "Multiplayer", NAVY, 255);
    uiGlass(10, 40, 310, 190, 14);
    if (netJob != NJOB_NONE) {
        uiTextC(&fontB, 160, 100, "Please wait...", NAVY, 255);
    } else if (netMode != NET_OFF) {
        uiTextC(&fontB, 160, 45, netMode == NET_HOST ? "You are hosting" : "Joined a room", NAVY, 255);
        snprintf(b, sizeof(b), "%s (you)", profName);
        uiText(&fontS, 24, 72, b, NAVY, 255);
        if (netVisit) {
            uiButton(B_MP_HOME, 214, 68, 296, 90, 10, RGB(255, 225, 100), RGB(235, 150, 10));
            uiTextShC(&fontS, 255, 72, "Go home", WHITE);
        }
        int row = 1;
        for (int k = 0; k < MAX_PEERS; k++)
            if (peers[k].used && peers[k].hasLook) {
                int y = 68 + row * 26;
                snprintf(b, sizeof(b), "%s%s", peers[k].name, peers[k].node == UDS_HOST_NETWORKNODEID ? " (host)" : "");
                uiText(&fontS, 24, y + 4, b, NAVY, 255);
                if (netVisit == peers[k].node) uiText(&fontS, 224, y + 4, "visiting", RGB(40, 110, 190), 255);
                else if (peers[k].hasHouse) {
                    uiButton(B_MP_VISIT + k, 214, y, 296, y + 22, 10, RGB(120, 205, 255), RGB(15, 95, 230));
                    uiTextShC(&fontS, 255, y + 4, "Visit", WHITE);
                }
                row++;
            }
        if (row == 1) uiText(&fontS, 24, 98, "Waiting for friends...", RGB(40, 110, 190), 255);
        uiButton(B_MP_PLAY, 30, 154, 156, 186, 14, RGB(175, 245, 95), RGB(35, 165, 50));
        uiTextShC(&fontB, 93, 161, "Play", WHITE);
        uiButton(B_MP_LEAVE, 164, 154, 290, 186, 14, RGB(255, 195, 95), RGB(235, 100, 20));
        uiTextShC(&fontB, 227, 161, "Leave", WHITE);
    } else if (netRoomN > 0) {
        for (int i = 0; i < netRoomN; i++) {
            int y = 46 + i * 35;
            uiButton(B_MP_ROOM + i, 30, y, 290, y + 31, 13, RGB(120, 205, 255), RGB(15, 95, 230));
            uiTextShC(&fontB, 160, y + 7, netRoomName[i], WHITE);
        }
    } else {
        uiButton(B_MP_HOST, 40, 50, 280, 84, 15, RGB(175, 245, 95), RGB(35, 165, 50));
        uiTextShC(&fontB, 160, 59, "Host a room (nearby)", WHITE);
        uiButton(B_MP_JOIN, 40, 94, 280, 128, 15, RGB(120, 205, 255), RGB(15, 95, 230));
        uiTextShC(&fontB, 160, 103, "Join a room (nearby)", WHITE);
        uiButton(B_MP_FIND, 40, 138, 280, 172, 15, RGB(255, 225, 100), RGB(235, 150, 10));
        uiTextShC(&fontB, 160, 147, "Search by name (nearby)", WHITE);
    }
    uiGlass(10, 196, 238, 234, 11);
    uiTextWrap2(&fontS, 18, 200, 15, netMsg, 212, NAVY);
    if (netJob == NJOB_NONE) {
        uiButton(B_MP_BACK, 244, 198, 310, 232, 13, RGB(195, 175, 255), RGB(105, 65, 220));
        uiTextShC(&fontS, 277, 208, "Back", WHITE);
    }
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
    uiButton(B_MP_OPEN, 90, 186, 230, 218, 14, RGB(120, 205, 255), RGB(15, 95, 230));
    uiTextShC(&fontS, 160, 195, "Multiplayer", WHITE);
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
        int total = 0;
        for (int i = 0; i < FURN_COUNT; i++) if (furn[i].cat == uiTab) total++;
        int pages = (total + 5) / 6;
        if (uiCardPage[uiTab] >= pages) uiCardPage[uiTab] = 0;
        int skip = uiCardPage[uiTab] * 6;
        for (int i = 0; i < FURN_COUNT && uiCardN < 6; i++) if (furn[i].cat == uiTab && skip-- <= 0) uiCardItem[uiCardN++] = i;
        for (int c = 0; c < uiCardN; c++) {
            int x0 = 6 + (c % 3) * 68, y0 = 55 + (c / 3) * 60, idx = uiCardItem[c];
            uiGlass(x0, y0, x0 + 64, y0 + 58, 9);
            uiBtnAdd(B_CARD + c, x0, y0, x0 + 64, y0 + 58);
            if (!thumbOk[idx]) uiMakeThumb(idx);
            uiBlitThumb(x0 + 9, y0 + 3, idx);
            uiTextC(&fontS, x0 + 32, y0 + 44, furn[idx].name, NAVY, 255);
            uiDisc(x0 + 55, y0 + 9, 6.5f, RGB(170, 245, 90), RGB(40, 170, 40), 255, 255, 0);
            uiLine(x0 + 55, y0 + 5.5f, x0 + 55, y0 + 12.5f, 1.8f, WHITE, 255);
            uiLine(x0 + 51.5f, y0 + 9, x0 + 58.5f, y0 + 9, 1.8f, WHITE, 255);
        }
        if (pages > 1) {
            char pb[40];
            snprintf(pb, sizeof(pb), "More  %d / %d  >", uiCardPage[uiTab] + 1, pages);
            uiButton(B_CARD_PAGE, 6, 175, 206, 192, 8, RGB(120, 245, 235), RGB(0, 165, 190));
            uiTextShC(&fontS, 106, 178, pb, WHITE);
        }
    } else {
        uiGlass(6, 55, 210, 184, 9);
        static const char *const lab[3] = {"Walls", "Floor", "Ceiling"};
        const float (*cols[3])[3] = {wallCols, floorCols, ceilCols};
        uiButton(B_SW_PAGE, 112, 56, 202, 72, 8, RGB(120, 245, 235), RGB(0, 165, 190));
        uiTextShC(&fontS, 157, 57, uiStylePage ? "< Colours" : "Wallpapers >", WHITE);
        for (int k = 0; k < 3; k++) {
            int ly = 58 + k * 42;
            uiText(&fontS, 16, ly, lab[k], NAVY, 255);
            if (uiStylePage) {
                if (k == 2) { uiText(&fontS, 16, ly + 4, "The ceiling stays a colour", RGB(20, 80, 190), 255); continue; }
                for (int i = 0; i < WP_N; i++) {
                    int x0 = 9 + i * 22, y0 = ly + 17;
                    uiBox(x0 - 1, y0 - 1, x0 + 23, y0 + 19, 3, RGB(0, 70, 150), RGB(0, 70, 150), 255, 255, 0);
                    for (int y = 0; y < WP_TUH; y++)
                        for (int x = 0; x < WP_TUW; x++) {
                            const unsigned char *px = &wpThumb[i][(y * WP_TUW + x) * 3];
                            uiBlend(x0 + 1 + x, y0 + y, RGB(px[0], px[1], px[2]), 255);
                        }
                    uiBox(x0 + 1, y0, x0 + 23, y0 + 7, 2, WHITE, WHITE, 85, 0, 0); // glassy shine
                    uiBtnAdd((k == 0 ? B_SW_WALL : B_SW_FLOOR) + 6 + i, x0 - 1, y0 - 3, x0 + 23, y0 + 21);
                }
                continue;
            }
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
        u32 fl = uiFromF(styleCol(floorCols, styleFloor)), wl = uiFromF(styleCol(wallCols, styleWall)), ce = uiFromF(ceilCols[styleCeil]);
        uiBox(MM_X0, MM_Y0, MM_X0 + MM_W, MM_Y0 + MM_H, 4, fl, uiMul(fl, 0.88f), 255, 255, 0);
        uiBox(MM_X0, MM_Y0, MM_X0 + MM_W, MM_Y0 + MM_H, 4, uiMul(wl, 0.8f), uiMul(wl, 0.8f), 255, 255, 3.0f);
        uiBox(MM_X0, MM_Y0, MM_X0 + MM_W, MM_Y0 + 3, 2, ce, ce, 255, 255, 0);
        uiDisc(mmX(HLIFT_X), mmY(HLIFT_Z), (HLIFT_R + 0.2f) * MM_SC, RGB(150, 225, 255), RGB(60, 170, 245), 255, 255, 0); // the lift pad
        uiDisc(mmX(HLIFT_X), mmY(HLIFT_Z), (HLIFT_R - 0.4f) * MM_SC, RGB(235, 250, 255), RGB(120, 225, 90), 255, 255, 0);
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

    // style tab: ring on the chosen colours / wallpapers
    if (uiTab == 5) {
        int sel[3] = {styleWall, styleFloor, styleCeil};
        for (int k = 0; k < 3; k++) {
            if (uiStylePage) {
                if (k == 2 || sel[k] < 6) continue;
                int x0 = 9 + (sel[k] - 6) * 22, y0 = 58 + k * 42 + 17;
                uiBox(x0 - 3, y0 - 3, x0 + 25, y0 + 21, 5, WHITE, WHITE, 255, 255, 2.2f);
                uiBox(x0 - 4, y0 - 4, x0 + 26, y0 + 22, 6, RGB(0, 80, 170), RGB(0, 80, 170), 140, 140, 1.0f);
            } else {
                if (sel[k] >= 6) continue;
                float cx = 26 + sel[k] * 33, cy = 58 + k * 42 + 28;
                uiDisc(cx, cy, 16, WHITE, WHITE, 255, 255, 2.2f);
                uiDisc(cx, cy, 17, RGB(0, 80, 170), RGB(0, 80, 170), 140, 140, 1.0f);
            }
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

// ---- The mannequins in the mall, wearing the clothes that are for sale ----
// Normally the ready-made dolls are shown. A mannequin you changed in the boutique is a copy of the character:
// it is lit and copied into its own buffer when you walk into the mall, and freed again when you leave.
// If there is no memory for that, the ready-made doll is shown instead, so a pedestal is never empty.
static int mannFail;
static void mannUpdate(int inside)
{
    NpcRt *r0 = &npcRt[MANN], *r1 = &npcRt[MANN + 1];
    if (inside != 2) {
        if (r0->vbo) { linearFree(r0->vbo); r0->vbo = NULL; r0->np = 0; }
        if (r1->vbo) { linearFree(r1->vbo); r1->vbo = NULL; r1->np = 0; }
        mannFail = 0;
        return;
    }
    if (((r0->vbo || !mannHas[0]) && (r1->vbo || !mannHas[1])) || mannFail) return;
    if (uiMode == UI_CHAR || uiMode == UI_SHOP || uiMode == UI_NPC) return; // those screens are using your character mesh
    LookCfg mine, ml;
    lookGet(&mine);
    for (int w = 0; w < 2; w++) {
        if (npcRt[MANN + w].vbo || !mannHas[w]) continue;
        ml = mannLook[w];                              // the look you made in the boutique
        lookSet(&ml);
        charBuildWear();
        if (!npcBakeR(MANN + w, MANN_MEM_RESERVE)) mannFail = 1; // (not enough memory: the ready-made doll is shown)
    }
    lookSet(&mine);
    charBuildWear();
    charDirty = 1;
    if (mannFail) uiToast("Low memory: showing standard mannequins");
}

// glass = 0: the clothes (solid). glass = 1: the bodies (see-through, drawn after everything solid).
static void mannDraw(const C3D_Mtx *view, int glass, int uTint, float lr, float lg, float lb)
{
    PartCfg keep[P_N];
    float keepEm[P_N][3], keepSwing = charSwing, keepArm = charJumpArm, keepLeg = charJumpLeg;
    memcpy(keep, pcfg, sizeof(pcfg));
    memcpy(keepEm, emRot, sizeof(emRot));
    memset(emRot, 0, sizeof(emRot));
    charSwing = charJumpArm = charJumpLeg = 0;
    static float tm; // set by the solid pass, so every pass of a frame draws them in exactly the same place
    if (!glass) tm = (float)(osGetTime() % 100000) * 0.0008f;
    if (glass) { // normal see-through blending: the glass keeps its colour even in front of a white wall
        C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);
        C3D_FVUnifSet(GPU_VERTEX_SHADER, uTint, 1.0f, 1.0f, 1.0f, 0.62f);
    }
    // glass is drawn twice: first only the depth, then the colour of the nearest surface (no muddy inside parts)
    for (int pass = 0; pass < (glass ? 2 : 1); pass++) {
    if (glass) C3D_DepthTest(true, pass ? GPU_GEQUAL : GPU_GREATER, pass ? GPU_WRITE_COLOR : GPU_WRITE_DEPTH);
    for (int w = 0; w < 2; w++) {
        NpcRt *rt = &npcRt[MANN + w];
        C3D_Mtx root, pm[P_N];
        Mtx_Copy(&root, view);
        Mtx_Translate(&root, mannPos[w][0], PED_H + 0.03f, mannPos[w][1], true);
        Mtx_RotateY(&root, mannPos[w][2] + 0.18f * sinf(tm + w * 2.0f), true); // they turn a little towards each other, as if on show
        if (!mannHas[w] || !rt->vbo || rt->np <= 0) { // the ready-made doll
            npcUseBuf(vbo);
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, gUView, &root);
            C3D_DrawArrays(GPU_TRIANGLES, glass ? mannGlassStart[w] : mannStatStart[w], glass ? mannGlassCount[w] : mannStatCount[w]);
            continue;
        }
        npcUseBuf(rt->vbo);
        memcpy(pcfg, mannLook[w].part, sizeof(pcfg)); // the shape of this mannequin's body
        for (int p = 0; p < P_N; p++) partMatrix(&pm[p], &root, p);
        if (glass) C3D_FVUnifSet(GPU_VERTEX_SHADER, uTint, 0.50f, 0.82f, 0.92f, 0.62f); // pale aqua glass
        for (int k = 0; k < rt->np; k++) {
            if ((rt->pc[k].wslot < 0) != (glass != 0)) continue;
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, gUView, &pm[(int)rt->pc[k].part]);
            C3D_DrawArrays(GPU_TRIANGLES, rt->pc[k].out0, rt->pc[k].ni);
        }
        if (glass) C3D_FVUnifSet(GPU_VERTEX_SHADER, uTint, 1.0f, 1.0f, 1.0f, 0.62f);
    }
    }
    if (glass) { // back to how the see-through things after this are drawn
        C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_COLOR);
        C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ONE_MINUS_SRC_COLOR, GPU_ONE, GPU_ZERO);
        C3D_FVUnifSet(GPU_VERTEX_SHADER, uTint, lr, lg, lb, 1.0f);
    }
    memcpy(pcfg, keep, sizeof(pcfg));
    memcpy(emRot, keepEm, sizeof(emRot));
    charSwing = keepSwing; charJumpArm = keepArm; charJumpLeg = keepLeg;
    npcUseBuf(vbo);
    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, gUView, view);
}

static void mannPedDraw(const C3D_Mtx *view) // the two square pedestals, wherever you put them
{
    if (pedCount <= 0) return;
    npcUseBuf(vbo);
    for (int w = 0; w < 2; w++) {
        C3D_Mtx m;
        Mtx_Copy(&m, view);
        Mtx_Translate(&m, mannPos[w][0], 0, mannPos[w][1], true);
        Mtx_RotateY(&m, mannPos[w][2], true);
        C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, gUView, &m);
        C3D_DrawArrays(GPU_TRIANGLES, pedStart, pedCount);
    }
    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, gUView, view);
}

static int shopOutfit; // 1 while the Bubble Car shop screen is showing the Aero Outfit instead
// ---- Bubble Car shop (the green and white Aero Tower on the right of the map) ----------
static void carShopOpen(void)
{
    shopOutfit = 0;
    uiMode = UI_CARS;
    camPitchT = 0.25f;
    camDistT = 7.0f;
    uiBaseDirty = 1;
}

static void carShopLeave(void)
{
    saveWallet();
    uiMode = UI_PLAY;
    uiBaseDirty = 1;
}

static void carRideStart(void) // hop on (from the shop, or with X while holding the Bubble Car)
{
    if (!carOwned()) return;
    if (swimming) { uiToast("Climb out of the pool first"); return; }
    if (benchSeat >= 0) { uiToast("Get up from the bench first"); return; }
    riding = 1;
    for (int i = 0; i < 9; i++) if (hotItem[i] == IT_CAR) { hotSel = i; break; } // so X gets you off again
    uiBaseDirty = 1;
}

// ---- Bubble Car Race -----------------------------------------------------------------
#define RACE_FILE SAVE_DIR "/race.sav"
typedef struct { char magic[4]; int best; } RaceSave;
static void raceLoad(void)
{
    RaceSave sv;
    FILE *f = fopen(RACE_FILE, "rb");
    if (!f) return;
    if (fread(&sv, sizeof(sv), 1, f) == 1 && !memcmp(sv.magic, "BHRC", 4) && sv.best > 0) raceBest = sv.best;
    fclose(f);
}
static void raceSave(void)
{
    RaceSave sv = {{'B', 'H', 'R', 'C'}, raceBest};
    mkdir("sdmc:/3ds", 0777);
    mkdir(SAVE_DIR, 0777);
    FILE *f = fopen(RACE_FILE, "wb");
    if (!f) return;
    fwrite(&sv, sizeof(sv), 1, f);
    fclose(f);
}

static void raceVert(int i, int j) // a point of the ring: it stands in the x-y plane, around the middle
{
    float a = 2 * (float)M_PI * i / 28, b = 2 * (float)M_PI * j / 8;
    float r = RACE_R + 0.24f * cosf(b);
    float k = 0.72f + 0.28f * clamp01(0.5f + 0.5f * sinf(b + 0.8f)); // a little shading, so it looks round
    float shine = (i >= 6 && i <= 11 && (j == 1 || j == 2)) ? 0.35f : 0.0f;
    add(cosf(a) * r, sinf(a) * r, 0.24f * sinf(b), k + shine, k + shine, k + shine); // (white: the colour comes from the tint)
}
static void buildRaceRing(void)
{
    raceStartV = count;
    for (int i = 0; i < 28; i++)
        for (int j = 0; j < 8; j++) {
            raceVert(i, j); raceVert(i + 1, j); raceVert(i + 1, j + 1);
            raceVert(i, j); raceVert(i + 1, j + 1); raceVert(i, j + 1);
        }
    raceVCount = count - raceStartV;
}

static const float *raceRing(int n) { return raceSpot[n % RACE_RINGS]; } // ring 1..12 (12 = the finish, back at the start)

static void raceBegin(float *px, float *pz, float *angle) // line up at the start and count down
{
    *px = raceSpot[0][0]; *pz = raceSpot[0][1];
    *angle = atan2f(raceSpot[1][0] - raceSpot[0][0], raceSpot[1][1] - raceSpot[0][1]);
    raceState = RACE_COUNT;
    raceNext = 1; raceT = 0; raceCountT = 180; raceGoT = 0; raceMedal = 0; racePrize = 0; raceNew = 0;
    talkT = 0; toastT = 0;
    uiBaseDirty = uiDyn = 1;
}

static void raceEnd(void)
{
    raceState = RACE_OFF;
    toastT = 0;
    uiBaseDirty = uiDyn = 1;
}

// Once a frame while racing
static void raceTick(float px, float pz)
{
    if (raceGoT > 0) raceGoT--;
    if (raceState == RACE_COUNT) {
        if (--raceCountT <= 0) { raceState = RACE_RUN; raceGoT = 40; }
        return;
    }
    if (raceState != RACE_RUN) return;
    if (raceT < 99 * 60 * 60) raceT++;
    const float *r = raceRing(raceNext);
    float dx = px - r[0], dz = pz - r[1];
    if (dx * dx + dz * dz > RACE_R * RACE_R) return;
    sfxPlay(pickPcm, PICK_N);
    if (++raceNext <= RACE_RINGS) { uiBaseDirty = 1; return; }
    raceNext = RACE_RINGS;
    raceState = RACE_DONE;
    raceMedal = raceT <= RACE_GOLD ? 3 : raceT <= RACE_SILVER ? 2 : raceT <= RACE_BRONZE ? 1 : 0;
    racePrize = raceMedal == 3 ? 150 : raceMedal == 2 ? 80 : raceMedal == 1 ? 40 : 0;
    coins = coins > COINS_MAX - racePrize ? COINS_MAX : coins + racePrize;
    walletDirty = 1;
    saveWallet();
    if (!raceBest || raceT < raceBest) { raceBest = raceT; raceNew = 1; raceSave(); }
    uiBaseDirty = uiDyn = 1;
}

static void raceTimeText(int frames, char *out, size_t n)
{
    int cs = frames * 100 / 60;
    snprintf(out, n, "%d:%02d.%02d", cs / 6000, cs / 100 % 60, cs % 100);
}

static void raceMapPos(float x, float z, float *mx, float *my) // world -> the little map on the touch screen
{
    *mx = 22 + (x + 44.0f) / 84.0f * 176.0f;
    *my = 46 + (z + 94.0f) / 90.0f * 176.0f;
}

static void raceSideBox(int y0, int y1, const char *a, const char *b, u32 top, u32 bot)
{
    uiGloss(220, y0, 312, y1, 9, top, bot);
    uiTextShC(&fontS, 266, y0 + 1, a, WHITE);
    uiTextShC(&fontS, 266, y1 - 17, b, WHITE);
}

static void uiBaseRace(void)
{
    memcpy(uiBuf, uiBg, sizeof(uiBuf));
    uiBtnN = 0;
    uiTextC(&fontB, 160, 8, "Bubble Car Race", NAVY, 255);
    uiBox(8, 32, 212, 232, 10, RGB(175, 235, 120), RGB(95, 185, 50), 255, 255, 0);
    static const struct { float x, z, r; const char *name; } place[4] = {
        {MALL_X, MALL_Z, 15, "Mall"}, {PZ_X, PZ_Z, 15, "Plaza"}, {GLOBE_X, GLOBE_Z, 12, "Globe"}, {DOME_X, DOME_Z, 16, "Dome"}};
    for (int i = 0; i < 4; i++) {
        float x, y;
        raceMapPos(place[i].x, place[i].z, &x, &y);
        uiDisc(x, y, place[i].r, RGB(150, 205, 240), RGB(60, 140, 215), 230, 230, 0);
        uiTextShC(&fontS, (int)x, (int)y - 7, place[i].name, WHITE);
    }
    for (int i = 0; i < RACE_RINGS; i++) {
        float x0, y0, x1, y1;
        raceMapPos(raceRing(i)[0], raceRing(i)[1], &x0, &y0);
        raceMapPos(raceRing(i + 1)[0], raceRing(i + 1)[1], &x1, &y1);
        uiLine(x0, y0, x1, y1, 2.5f, WHITE, 210);
    }
    for (int n = 1; n <= RACE_RINGS; n++) {
        float x, y;
        raceMapPos(raceRing(n)[0], raceRing(n)[1], &x, &y);
        u32 col = n < raceNext || raceState == RACE_DONE ? RGB(150, 160, 170) : n == raceNext ? RGB(255, 150, 0) : RGB(20, 120, 215);
        uiDisc(x, y, n == raceNext ? 7.0f : 5.0f, col, col, 255, 255, 0);
    }
    char b[24];
    if (raceBest) raceTimeText(raceBest, b, sizeof(b)); else snprintf(b, sizeof(b), "--:--");
    raceSideBox(32, 70, "Best", b, RGB(150, 235, 255), RGB(10, 110, 230));
    raceSideBox(74, 110, "Gold +150", "0:24", RGB(255, 225, 90), RGB(225, 150, 0));
    raceSideBox(114, 150, "Silver +80", "0:30", RGB(215, 230, 245), RGB(125, 150, 180));
    raceSideBox(154, 190, "Bronze +40", "0:40", RGB(245, 180, 120), RGB(170, 90, 40));
    uiButton(B_RACE_QUIT, 220, 196, 312, 232, 11, RGB(255, 150, 150), RGB(210, 40, 60));
    uiTextShC(&fontB, 266, 205, raceState == RACE_DONE ? "Done" : "Quit", WHITE);
    if (raceState == RACE_DONE) { // the result card over the map
        static const char *const medal[4] = {"Finished!", "Bronze medal!", "Silver medal!", "Gold medal!"};
        uiBox(18, 62, 202, 204, 14, WHITE, RGB(215, 238, 255), 248, 248, 0);
        uiTextC(&fontB, 110, 70, medal[raceMedal], NAVY, 255);
        raceTimeText(raceT, b, sizeof(b));
        uiTextC(&fontB, 110, 96, b, NAVY, 255);
        if (racePrize) snprintf(b, sizeof(b), "+%d bubbles", racePrize); else snprintf(b, sizeof(b), "Under 0:40 wins bubbles");
        uiTextC(&fontS, 110, 122, b, NAVY, 255);
        if (raceNew) uiTextC(&fontS, 110, 139, "New best time!", RGB(220, 40, 110), 255);
        uiButton(B_RACE_AGAIN, 38, 164, 182, 196, 11, RGB(175, 245, 95), RGB(35, 165, 50));
        uiTextShC(&fontS, 110, 173, "Race again (A)", WHITE);
    }
}

static float raceMeX, raceMeZ; // where you are, for the dot on the map
static void uiDynRace(void)
{
    if (raceState != RACE_DONE) {
        float x, y;
        raceMapPos(raceMeX, raceMeZ, &x, &y);
        x = clampR(x, 12, 208); y = clampR(y, 36, 228);
        uiDisc(x, y, 6.0f, WHITE, WHITE, 255, 255, 0);
        uiDisc(x, y, 4.0f, RGB(235, 40, 130), RGB(235, 40, 130), 255, 255, 0);
    }
    if (toastT > 0) {
        uiBox(30, 108, 290, 132, 10, WHITE, RGB(215, 235, 255), 235, 235, 0);
        uiTextC(&fontS, 160, 112, toastMsg, NAVY, 255);
    }
}

// The top screen: ring number, timer, arrow to the next ring, countdown (everything is made of little bars)
static void raceDigit(int uView, int uTint, float x, float y, float h, int d, float r, float g, float b)
{
    static const unsigned char seg[10] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F};
    float w = h * 0.55f, t = h * 0.15f;
    const float s[7][4] = {{0, h / 2, w, t}, {w / 2, h / 4, t, h / 2}, {w / 2, -h / 4, t, h / 2}, {0, -h / 2, w, t},
                           {-w / 2, -h / 4, t, h / 2}, {-w / 2, h / 4, t, h / 2}, {0, 0, w, t}};
    for (int i = 0; i < 7; i++)
        if (seg[d] >> i & 1) ovRect(uView, uTint, x + s[i][0], y + s[i][1], s[i][2] + t * 0.3f, s[i][3] + t * 0.3f, 0, r, g, b, 1.0f);
}


// ---- Sun glare (a lens flare): when you look towards the sun it shines at you, with a halo, a blue streak and coloured rings ----
// The sun crosses the sky once a day (dayT): it comes up pink, goes high at midday, and sets orange, before the night.
// Everything is drawn as soft glowing discs on top of the picture (added to it, so they only make it brighter).
#define SUN_SEG 20
static int sunStart, sunCount, sunRingStart, sunRingCount;
static float sunOcc; // 0 = the sun is clear .. 1 = a building is in front of it (smoothed, so it fades)
static void sunBand(float r0, float c0, float r1, float c1)
{
    for (int i = 0; i < SUN_SEG; i++) {
        float a0 = 2.0f * (float)M_PI * i / SUN_SEG, a1 = 2.0f * (float)M_PI * (i + 1) / SUN_SEG;
        float x00 = cosf(a0) * r0, y00 = sinf(a0) * r0, x01 = cosf(a1) * r0, y01 = sinf(a1) * r0;
        float x10 = cosf(a0) * r1, y10 = sinf(a0) * r1, x11 = cosf(a1) * r1, y11 = sinf(a1) * r1;
        add(x00, y00, -5.0f, c0, c0, c0); add(x10, y10, -5.0f, c1, c1, c1); add(x11, y11, -5.0f, c1, c1, c1);
        add(x00, y00, -5.0f, c0, c0, c0); add(x11, y11, -5.0f, c1, c1, c1); add(x01, y01, -5.0f, c0, c0, c0);
    }
}
static void buildSunGlow(void)
{
    sunStart = count; // a disc that is bright in the middle and fades to nothing at the edge (radius 1)
    sunBand(0.0f, 1.0f, 0.30f, 0.60f); sunBand(0.30f, 0.60f, 0.65f, 0.16f); sunBand(0.65f, 0.16f, 1.0f, 0.0f);
    sunCount = count - sunStart;
    sunRingStart = count; // a thin glowing ring
    sunBand(0.70f, 0.0f, 0.88f, 1.0f); sunBand(0.88f, 1.0f, 1.0f, 0.0f);
    sunRingCount = count - sunRingStart;
}
static void sunDirNow(float *dx, float *dy, float *dz, float *elev) // where the sun is in the sky right now (elev is in radians, below 0 = under the ground)
{
    float p = dayT / DAY_LEN;
    float u = p < 0.64f ? p : (p > 0.93f ? p - 1.0f : -1.0f); // -0.07 is sunrise, 0.64 is sunset
    float e = u < -0.07f ? -0.1f : 0.75f * sinf((float)M_PI * (u + 0.07f) / 0.71f);
    float h = cosf(e);
    *dx = 0.35f * h; *dz = -0.94f * h; *dy = sinf(e); // it stands over the far side of the map, a little to the right
    *elev = e;
}
static int sunBlockedBy(float px, float pz, float eyeY, float dx, float dy, float dz) // is a building between you and the sun?
{
    const float O[4][5] = {
        {MALL_X, MALL_Z, MALL_HW, MALL_HD, MALL_H_TOTAL * MALL_S},
        {TWR_X, TWR_Z, TWR_HW, TWR_HD, TOW_H_TOTAL * TWR_S},
        {HX, HZ, 3.7f * HS, 2.8f * HS, 9.0f},
        {DOME_X, DOME_Z, DOME_R, DOME_R, DOME_R}};
    float hl = sqrtf(dx * dx + dz * dz);
    if (hl < 0.02f) return 0;
    float ux = dx / hl, uz = dz / hl, slope = dy / hl;
    for (float d = 1.5f; d < 90.0f; d += 1.5f) {
        float x = px + ux * d, z = pz + uz * d, y = eyeY + slope * d;
        for (int k = 0; k < 4; k++)
            if (fabsf(x - O[k][0]) < O[k][2] && fabsf(z - O[k][1]) < O[k][3] && y < O[k][4]) return 1;
    }
    return 0;
}
static void sunGlowAt(int uView, int uTint, int ring, float x, float y, float sx, float sy, float r, float g, float b)
{
    C3D_Mtx m;
    Mtx_Identity(&m);
    Mtx_Translate(&m, x, y, 0.0f, true);
    Mtx_Scale(&m, sx, sy, 1.0f);
    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &m);
    C3D_FVUnifSet(GPU_VERTEX_SHADER, uTint, r, g, b, 1.0f);
    if (ring) C3D_DrawArrays(GPU_TRIANGLES, sunRingStart, sunRingCount);
    else C3D_DrawArrays(GPU_TRIANGLES, sunStart, sunCount);
}
static void sunGlareDraw(int uView, int uTint, float px, float pz, float groundY, float lr, float lg, float lb, float night)
{
    float dx, dy, dz, e;
    sunDirNow(&dx, &dy, &dz, &e);
    float vis = clamp01((e - 0.02f) / 0.15f) * (1.0f - clamp01(night * 1.3f));
    sunOcc += ((sunBlockedBy(px, pz, groundY + 2.5f, dx, dy, dz) ? 1.0f : 0.0f) - sunOcc) * 0.10f;
    if (vis <= 0.01f) return;
    // the sun's direction as the camera sees it (the same turns as the camera: first round, then tilt)
    float cyw = cosf(camYaw), syw = sinf(camYaw), cpt = cosf(camPitch), spt = sinf(camPitch);
    float x1 = cyw * dx + syw * dz, y1 = dy, z1 = -syw * dx + cyw * dz;
    float y2 = cpt * y1 - spt * z1, z2 = spt * y1 + cpt * z1;
    if (z2 > -0.15f) return; // the sun is behind you
    float sx = x1 / -z2 * 5.0f, sy = y2 / -z2 * 5.0f; // on the screen sheet (it is 5 away, about 8.8 wide and 5.3 high)
    float dn = sqrtf((sx / 4.4f) * (sx / 4.4f) + (sy / 2.65f) * (sy / 2.65f)); // 0 = middle of the screen, 1 = the edge
    float I = vis * clamp01((1.7f - dn) / 0.7f) * (1.0f - sunOcc);
    if (I <= 0.01f) return;
    float cr = 1.0f * lr, cg = 0.96f * lg, cb = 0.82f * lb; // warm white, orange at sunset
    C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
    C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE, GPU_ZERO, GPU_ONE); // added to the picture
    if (!gfxLow) { // the whole picture glows when the sun is near the middle
        float w = 0.30f * I * clamp01(1.25f - dn);
        if (w > 0.01f) {
            C3D_Mtx m;
            Mtx_Identity(&m);
            Mtx_Scale(&m, (2 * 4.4f + 0.4f) / 14.0f, (2 * 2.65f + 0.2f) / 8.0f, 1.0f);
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &m);
            C3D_FVUnifSet(GPU_VERTEX_SHADER, uTint, cr, cg, cb, w);
            C3D_DrawArrays(GPU_TRIANGLES, bactWallStart, 6);
        }
    }
    sunGlowAt(uView, uTint, 0, sx, sy, 3.6f, 3.6f, cr * 0.32f * I, cg * 0.32f * I, cb * 0.30f * I);  // the big halo
    if (!gfxLow) {
        sunGlowAt(uView, uTint, 0, sx, sy, 6.5f, 0.17f, 0.45f * I, 0.80f * I, 1.0f * I);               // a long aqua streak
        static const float gt[4] = {-0.35f, -0.70f, -1.15f, -1.65f};                                   // ghosts along the line through the middle
        static const float gs[4] = {0.30f, 0.20f, 0.45f, 0.28f};
        static const float gc[4][3] = {{0.45f, 1.0f, 0.90f}, {0.80f, 1.0f, 0.40f}, {1.0f, 0.65f, 0.95f}, {0.50f, 0.85f, 1.0f}};
        for (int k = 0; k < 4; k++) {
            float gx = sx * gt[k], gy = sy * gt[k], f = 0.55f * I;
            sunGlowAt(uView, uTint, k == 2, gx, gy, gs[k], gs[k], gc[k][0] * f, gc[k][1] * f, gc[k][2] * f);
        }
    }
    sunGlowAt(uView, uTint, 0, sx, sy, 1.1f, 1.1f, cr * I, cg * I, cb * 0.95f * I);                    // the sun itself
    sunGlowAt(uView, uTint, 0, sx, sy, 0.45f, 0.45f, I, I, I);                                          // its white hot middle
}

static void raceTopDraw(int uView, int uTint, float px, float pz, float yaw)
{
    C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
    C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA,
                   GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);
    // ring number / 12 (top left)
    ovRect(uView, uTint, -3.2f, 2.2f, 1.9f, 0.62f, 0, 1.0f, 1.0f, 1.0f, 0.85f);
    ovRect(uView, uTint, -3.2f, 2.2f, 1.8f, 0.52f, 0, 0.05f, 0.45f, 0.85f, 1.0f);
    if (raceNext >= 10) raceDigit(uView, uTint, -3.82f, 2.2f, 0.32f, raceNext / 10, 1, 1, 1);
    raceDigit(uView, uTint, -3.55f, 2.2f, 0.32f, raceNext % 10, 1, 1, 1);
    ovRect(uView, uTint, -3.2f, 2.2f, 0.05f, 0.40f, -0.45f, 1, 1, 1, 1);
    raceDigit(uView, uTint, -2.84f, 2.2f, 0.32f, 1, 1, 1, 1);
    raceDigit(uView, uTint, -2.57f, 2.2f, 0.32f, 2, 1, 1, 1);
    // the clock (top right): m:ss.cc
    {
        int cs = raceT * 100 / 60;
        int d[5] = {cs / 6000 % 10, cs / 1000 % 6, cs / 100 % 10, cs / 10 % 10, cs % 10};
        static const float x[5] = {2.38f, 2.83f, 3.10f, 3.55f, 3.82f};
        ovRect(uView, uTint, 3.1f, 2.2f, 2.05f, 0.62f, 0, 1.0f, 1.0f, 1.0f, 0.85f);
        ovRect(uView, uTint, 3.1f, 2.2f, 1.95f, 0.52f, 0, 0.20f, 0.60f, 0.10f, 1.0f);
        for (int i = 0; i < 5; i++) raceDigit(uView, uTint, x[i], 2.2f, 0.32f, d[i], 1, 1, 1);
        ovRect(uView, uTint, 2.605f, 2.28f, 0.06f, 0.06f, 0, 1, 1, 1, 1);
        ovRect(uView, uTint, 2.605f, 2.12f, 0.06f, 0.06f, 0, 1, 1, 1, 1);
        ovRect(uView, uTint, 3.325f, 2.05f, 0.06f, 0.06f, 0, 1, 1, 1, 1);
    }
    if (raceState != RACE_DONE) { // the arrow points the way to the next ring (up = straight ahead)
        const float *r = raceRing(raceNext);
        float a = -(atan2f(r[0] - px, -(r[1] - pz)) - yaw), c = cosf(a), s = sinf(a), cy = 2.05f;
        for (int pass = 0; pass < 2; pass++) {
            float g = pass ? 0.0f : 0.07f, cr = 1.0f, cg = pass ? 0.65f : 1.0f, cb = pass ? 0.0f : 1.0f;
            for (int i = 0; i < 6; i++) { // the head: bars that get narrower
                float oy = 0.30f - i * 0.06f, wd = 0.07f + i * 0.09f;
                ovRect(uView, uTint, -s * oy, cy + c * oy, wd + g * 2, 0.065f + g * 2, a, cr, cg, cb, 1.0f);
            }
            ovRect(uView, uTint, s * 0.16f, cy - c * 0.16f, 0.17f + g * 2, 0.34f + g * 2, a, cr, cg, cb, 1.0f);
        }
    }
    if (raceState == RACE_COUNT) {
        int n = (raceCountT + 59) / 60;
        raceDigit(uView, uTint, 0.06f, 0.54f, 1.3f, n, 0.0f, 0.2f, 0.45f);
        raceDigit(uView, uTint, 0.0f, 0.6f, 1.3f, n, 1.0f, 0.85f, 0.1f);
    } else if (raceGoT > 0) { // GO
        for (int pass = 0; pass < 2; pass++) {
            float o = pass ? 0.0f : 0.06f, cr = pass ? 0.55f : 0.0f, cg = pass ? 1.0f : 0.25f, cb = pass ? 0.2f : 0.1f;
            raceDigit(uView, uTint, -0.55f + o, 0.6f - o, 1.1f, 6, cr, cg, cb);
            raceDigit(uView, uTint, 0.55f + o, 0.6f - o, 1.1f, 0, cr, cg, cb);
        }
    }
}

// The rings in the world: the next one is orange, the two after it are pale blue
static void raceRingsDraw(const C3D_Mtx *view, int uView, int uTint, float lr, float lg, float lb)
{
    for (int k = 2; k >= 0; k--) {
        int n = raceNext + k;
        if (n > RACE_RINGS) continue;
        const float *at = raceRing(n), *from = raceRing(n - 1);
        C3D_Mtx m;
        Mtx_Copy(&m, view);
        Mtx_Translate(&m, at[0], height(at[0], at[1]) + RACE_R, at[1], true);
        Mtx_RotateY(&m, atan2f(at[0] - from[0], at[1] - from[1]), true);
        C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &m);
        if (k == 0) C3D_FVUnifSet(GPU_VERTEX_SHADER, uTint, 1.0f, 0.62f, 0.02f, 1.0f); // (bright even at night)
        else C3D_FVUnifSet(GPU_VERTEX_SHADER, uTint, 0.70f, 0.90f, 1.0f, 1.0f);
        C3D_DrawArrays(GPU_TRIANGLES, raceStartV, raceVCount);
    }
    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, view);
    C3D_FVUnifSet(GPU_VERTEX_SHADER, uTint, lr, lg, lb, 1.0f);
}

static void carBuy(void)
{
    char msg[64];
    if (carOwned()) { uiToast("You already own the Bubble Car"); return; }
    if (coins < CAR_PRICE) {
        snprintf(msg, sizeof(msg), "You need %d more bubbles", CAR_PRICE - coins);
        uiToast(msg);
        return;
    }
    coins -= CAR_PRICE;
    shopOwned |= CAR_BIT;
    walletDirty = 1;
    saveWallet();
    carGiveSlot();
    uiToast("You bought the Bubble Car!");
    uiBaseDirty = 1;
}

// ---- Aero Boutique (in the mall): the mannequin's Aero Outfit costs 800 bubbles ----
#define OUTFIT_PRICE 800
static int outfitOwned(void) { return (shopOwned & OUTFIT_BIT) != 0; }
static int outfitWorn(void) { return wearSt[W_JACKET] && wearSt[W_SKIRT] && wearSt[W_ANTENNA]; }

static void outfitSet(int on) // put the whole outfit on or take it off, and remember it
{
    unsigned char keep[3] = {wearSt[W_JACKET], wearSt[W_SKIRT], wearSt[W_ANTENNA]};
    wearSt[W_JACKET] = wearSt[W_SKIRT] = wearSt[W_ANTENNA] = (unsigned char)on;
    charBuildWear();
    if (cixOver) { // no room for it next to everything else you wear
        wearSt[W_JACKET] = keep[0]; wearSt[W_SKIRT] = keep[1]; wearSt[W_ANTENNA] = keep[2];
        charBuildWear();
        uiToast("Too many items at once - take some off in My Character");
        return;
    }
    saveChar();
}

static void outfitShopOpen(void)
{
    shopOutfit = 1;
    uiMode = UI_CARS; // (the Bubble Car shop screen is reused for this)
    camPitchT = 0.25f;
    camDistT = 7.0f;
    uiBaseDirty = 1;
}

// ---- Mannequin Studio (bottom screen of the boutique): pick a mannequin, move and turn it, or adjust its body ----
static int mannSel; // 0 she, 1 he
static void mannStep(int k) // 0/1 left/right, 2/3 back/front, 4/5 turn
{
    int w = mannSel;
    float nx = mannPos[w][0], nz = mannPos[w][1], ny = mannPos[w][2];
    if (k < 2) nx += (k ? 0.1f : -0.1f);
    else if (k < 4) nz += (k == 3 ? 0.1f : -0.1f);
    else ny += (k == 5 ? 0.1f : -0.1f);
    nx = clampR(nx, -8.9f, 8.9f); nz = clampR(nz, -12.9f, 2.2f); ny = clampR(ny, -6.3f, 6.3f);
    const char *why = NULL;
    if (fabsf(nx - mannPos[1 - w][0]) < 1.9f && fabsf(nz - mannPos[1 - w][1]) < 1.9f) why = "Too close to the other mannequin";
    else if (fabsf(nx - npcPX) < 1.5f && fabsf(nz - npcPZ) < 1.5f && npcPArea == 2) why = "You are standing there - step aside";
    else if (fabsf(nx - LIFT_X) < 2.3f && fabsf(nz - LIFT_Z) < 2.3f) why = "That spot is the lift";
    else if (nz > 0.2f && fabsf(nx) < 2.8f) why = "Keep the door clear";
    if (why) { uiToast(why); uiDyn = 1; return; }
    mannPos[w][0] = nx; mannPos[w][1] = nz; mannPos[w][2] = ny;
    uiDyn = 1;
}

static void uiBaseMannStudio(void)
{
    memcpy(uiBuf, uiBg, sizeof(uiBuf));
    uiBtnN = 0;
    uiGloss(-10, -14, 330, 27, 12, RGB(120, 238, 205), RGB(14, 140, 125));
    uiTextSh(&fontB, 10, 4, "Mannequin Studio", WHITE);
    uiButton(B_CAR_BACK, 246, 4, 312, 24, 10, RGB(120, 205, 255), RGB(20, 100, 225));
    uiTextShC(&fontS, 279, 7, "Back", WHITE);
    uiChipG(B_MANN_G, 6, 34, 156, 56, "Girl mannequin", mannSel == 0);
    uiChipG(B_MANN_B, 164, 34, 314, 56, "Boy mannequin", mannSel == 1);
    uiGlass(6, 62, 314, 150, 14);
    static const char *const lab[3] = {"Left / right", "Back / front", "Turn"};
    for (int r = 0; r < 3; r++) {
        int y = 68 + r * 26;
        uiText(&fontS, 18, y + 5, lab[r], NAVY, 255);
        uiButton(B_MS_STEP + r * 2, 176, y, 236, y + 22, 9, RGB(255, 195, 95), RGB(235, 100, 20));
        uiTextShC(&fontB, 206, y + 2, "-", WHITE);
        uiButton(B_MS_STEP + r * 2 + 1, 244, y, 304, y + 22, 9, RGB(255, 195, 95), RGB(235, 100, 20));
        uiTextShC(&fontB, 274, y + 2, "+", WHITE);
    }
    uiButton(B_MS_BODY, 6, 156, 156, 190, 12, RGB(175, 245, 95), RGB(35, 165, 50));
    uiTextShC(&fontS, 81, 166, "Adjust body", WHITE);
    uiButton(B_MS_RESET, 164, 156, 314, 190, 12, RGB(120, 205, 255), RGB(20, 100, 225));
    uiTextShC(&fontS, 239, 166, "Reset spot", WHITE);
    uiGlass(6, 208, 314, 236, 12);
}

static void uiDynMannStudio(void)
{
    char buf[64];
    const char *h = buf;
    if (toastT > 0) h = toastMsg;
    else snprintf(buf, sizeof(buf), "%s: x %.1f  z %.1f  (hold - / + to keep moving)", mannSel ? "Boy" : "Girl", mannPos[mannSel][0], mannPos[mannSel][1]);
    uiTextC(&fontS, 160, 215, h, NAVY, 255);
}

// Adjust a mannequin's body with the same screen you use for your own character
static void mannEditStart(int w)
{
    LookCfg src;
    mannLookDefault(w, &src);
    if (mannHas[w]) src = mannLook[w];
    lookGet(&heroLook);
    lookSet(&src);
    charBuildWear();
    chMann = w;
    uiMode = UI_CHAR;
    chTab = 0;
    chAngle = 0;
    chWalk = 0;
    uiBaseDirty = 1;
    charDirty = 1;
}

static void mannEditFinish(void)
{
    int w = chMann;
    LookCfg cur;
    lookGet(&cur);
    int ok = npcBakeR(MANN + w, MANN_MEM_RESERVE); // light the edited look and copy it into the mannequin
    if (ok) { mannLook[w] = cur; mannHas[w] = 1; mannSave(); }
    lookSet(&heroLook); // your own character comes back
    charBuildWear();
    charDirty = 1;
    chMann = -1;
    uiMode = UI_CARS; // back to the Mannequin Studio
    shopOutfit = 2;
    mannSel = w;
    uiBaseDirty = 1;
    uiToast(ok ? (w ? "Boy mannequin saved" : "Girl mannequin saved") : "Not enough memory - the old look was kept");
}

static void outfitBuy(void)
{
    char msg[64];
    if (outfitOwned()) { uiToast("You already own the Aero Outfit"); return; }
    if (coins < OUTFIT_PRICE) {
        snprintf(msg, sizeof(msg), "You need %d more bubbles", OUTFIT_PRICE - coins);
        uiToast(msg);
        return;
    }
    coins -= OUTFIT_PRICE;
    shopOwned |= OUTFIT_BIT;
    walletDirty = 1;
    saveWallet();
    outfitSet(1);
    uiToast("You bought the Aero Outfit!");
    uiBaseDirty = 1;
}

// The mannequin as a picture
static void uiOutfitPicture(float cx, float by)
{
    u32 pearlT = RGB(238, 245, 252), pearlB = RGB(175, 195, 215), skyT = RGB(170, 225, 255), skyB = RGB(70, 170, 245);
    u32 blue = RGB(30, 105, 230), aqua = RGB(110, 235, 245);
    uiBox((int)cx - 30, 188, (int)cx + 30, 196, 4, RGB(240, 248, 255), RGB(150, 190, 230), 255, 255, 0);        // stand
    uiLine(cx, 160, cx, 190, 3, RGB(200, 215, 235), 255);
    uiBox((int)cx - 17, 148, (int)cx - 4, 176, 6, pearlT, pearlB, 255, 255, 0);                               // legs
    uiBox((int)cx + 4, 148, (int)cx + 17, 176, 6, pearlT, pearlB, 255, 255, 0);
    uiBox((int)cx - 30, 126 + (int)by, (int)cx + 30, 158 + (int)by, 8, RGB(150, 185, 230), RGB(70, 105, 165), 255, 255, 0); // denim skirt
    uiLine(cx - 26, 153 + by, cx + 26, 153 + by, 1.5f, WHITE, 210);
    uiBox((int)cx - 48, 84 + (int)by, (int)cx - 24, 130 + (int)by, 9, WHITE, RGB(210, 232, 255), 255, 255, 0);  // sleeves
    uiBox((int)cx + 24, 84 + (int)by, (int)cx + 48, 130 + (int)by, 9, WHITE, RGB(210, 232, 255), 255, 255, 0);
    uiBox((int)cx - 48, 124 + (int)by, (int)cx - 24, 131 + (int)by, 3, blue, blue, 255, 255, 0);
    uiBox((int)cx + 24, 124 + (int)by, (int)cx + 48, 131 + (int)by, 3, blue, blue, 255, 255, 0);
    uiLine(cx - 44, 90 + by, cx - 41, 120 + by, 2.4f, skyB, 255);
    uiLine(cx + 44, 90 + by, cx + 41, 120 + by, 2.4f, skyB, 255);
    uiBox((int)cx - 27, 80 + (int)by, (int)cx + 27, 134 + (int)by, 10, skyT, skyB, 255, 255, 0);              // jacket
    uiBox((int)cx - 27, 98 + (int)by, (int)cx - 17, 132 + (int)by, 5, WHITE, RGB(225, 240, 255), 255, 255, 0);
    uiBox((int)cx + 17, 98 + (int)by, (int)cx + 27, 132 + (int)by, 5, WHITE, RGB(225, 240, 255), 255, 255, 0);
    uiBox((int)cx - 27, 128 + (int)by, (int)cx + 27, 135 + (int)by, 3, blue, blue, 255, 255, 0);
    uiBox((int)cx - 13, 73 + (int)by, (int)cx + 13, 84 + (int)by, 5, WHITE, RGB(225, 240, 255), 255, 255, 0);  // collar
    uiLine(cx, 84 + by, cx, 130 + by, 1.6f, NAVY, 255);
    uiDisc(cx, 50 + by, 21, pearlT, pearlB, 255, 255, 0);                                                    // head
    uiLine(cx - 12, 36 + by, cx - 27, 10 + by, 2.2f, NAVY, 255);                                              // antenna
    uiDisc(cx - 28, 8 + by, 4.6f, RGB(150, 205, 255), blue, 255, 255, 0);
    uiDisc(cx - 12, 37 + by, 5, WHITE, aqua, 255, 255, 0);
    uiDisc(cx + 25, 160 + by, 4.5f, RGB(190, 250, 255), aqua, 255, 255, 0);                                   // charms
    uiDisc(cx + 35, 166 + by, 5.2f, WHITE, RGB(205, 225, 245), 255, 255, 0);
}

static void uiBaseOutfit(void)
{
    memcpy(uiBuf, uiBg, sizeof(uiBuf));
    uiBtnN = 0;
    uiGloss(-10, -14, 330, 27, 12, RGB(120, 215, 255), RGB(30, 120, 235));
    uiTextSh(&fontB, 10, 4, "Aero Boutique", WHITE);
    uiBox(128, 4, 238, 24, 10, WHITE, RGB(215, 235, 255), 235, 235, 0);
    uiBubbleCoin(142, 14, 6.5f);
    char buf[32];
    snprintf(buf, sizeof(buf), "%d", coins);
    uiTextC(&fontS, 195, 7, buf, NAVY, 255);
    uiButton(B_CAR_BACK, 246, 4, 312, 24, 10, RGB(120, 205, 255), RGB(20, 100, 225));
    uiTextShC(&fontS, 279, 7, "Back", WHITE);
    uiGlass(6, 32, 150, 202, 14);
    uiBox(156, 32, 314, 202, 12, WHITE, RGB(200, 228, 255), 255, 255, 0);
    uiBox(156, 32, 314, 202, 12, RGB(30, 120, 235), RGB(30, 120, 235), 255, 255, 2.0f);
    uiText(&fontB, 166, 38, "Aero Outfit", NAVY, 255);
    uiTextWrapN(&fontS, 166, 64, 15, "Blue zip jacket, denim skirt with charms and an antenna clip.", 140, RGB(20, 80, 190), 4);
    int own = outfitOwned();
    if (own) uiText(&fontS, 166, 128, "Owned", RGB(30, 140, 40), 255);
    else {
        uiBubbleCoin(172, 136, 6);
        snprintf(buf, sizeof(buf), "%d bubbles", OUTFIT_PRICE);
        uiText(&fontS, 182, 128, buf, NAVY, 255);
    }
    if (own) {
        uiButton(B_CAR_RIDE, 166, 146, 304, 170, 11, RGB(120, 205, 255), RGB(20, 100, 225));
        uiTextShC(&fontB, 235, 149, outfitWorn() ? "Take off" : "Wear it", WHITE);
    } else {
        if (coins >= OUTFIT_PRICE) uiButton(B_CAR_BUY, 166, 146, 304, 170, 11, RGB(175, 245, 95), RGB(35, 165, 50));
        else uiButton(B_CAR_BUY, 166, 146, 304, 170, 11, RGB(200, 210, 225), RGB(130, 145, 170));
        snprintf(buf, sizeof(buf), "Buy %d", OUTFIT_PRICE);
        uiTextShC(&fontB, 235, 149, buf, WHITE);
    }
    uiButton(B_MS_OPEN, 166, 176, 304, 198, 10, RGB(120, 238, 205), RGB(14, 140, 125)); // the Mannequin Studio
    uiTextShC(&fontS, 235, 181, "Mannequin Studio", WHITE);
    uiGlass(6, 208, 314, 236, 12);
}

static void uiDynOutfit(void)
{
    uiOutfitPicture(78, sinf(uiFrameN * 0.05f) * 1.5f);
    char buf[64];
    const char *h = buf;
    if (toastT > 0) h = toastMsg;
    else if (outfitOwned()) h = "Wear the outfit, or open the Mannequin Studio";
    else if (coins >= OUTFIT_PRICE) h = "Tap Buy to get the Aero Outfit!";
    else snprintf(buf, sizeof(buf), "Pop %d more bubbles to buy it", OUTFIT_PRICE - coins);
    uiTextC(&fontS, 160, 215, h, NAVY, 255);
}

// The Bubble Car as a picture: a big clear bubble, a green seat on top, a soft shadow underneath
static void uiCarPicture(float cx, float cy, float r, float ph)
{
    float by = sinf(ph) * r * 0.07f, sh = 1.0f - 0.12f * sinf(ph);
    uiRR(cx, cy + r * 1.28f, r * 0.72f * sh, r * 0.11f * sh, r * 0.11f, 0, RGB(0, 70, 140), RGB(0, 70, 140), 60, 60, 0);
    cy += by;
    uiDisc(cx, cy, r, WHITE, RGB(120, 215, 255), 40, 125, 0);             // clear body, bluer at the bottom
    uiArc(cx, cy, r - 5, 0.3f, 1.3f, 3.0f, RGB(255, 190, 240));          // rainbow film
    uiArc(cx, cy, r - 5, 1.3f, 2.2f, 3.0f, RGB(170, 255, 225));
    uiDisc(cx, cy, r, RGB(215, 250, 255), RGB(40, 150, 245), 255, 255, 2.6f); // bright rim
    uiRR(cx - r * 0.38f, cy - r * 0.42f, r * 0.30f, r * 0.15f, r * 0.15f, -0.7f, WHITE, WHITE, 220, 90, 0); // shine
    uiDisc(cx + r * 0.42f, cy + r * 0.40f, r * 0.08f, WHITE, WHITE, 200, 200, 0);
    float top = cy - r;
    uiLine(cx + r * 0.30f, top + 2, cx + r * 0.38f, top - r * 0.36f, 2.4f, WHITE, 255);   // handlebar post
    uiLine(cx + r * 0.24f, top - r * 0.36f, cx + r * 0.50f, top - r * 0.36f, 3.0f, WHITE, 255);
    uiDisc(cx + r * 0.52f, top - r * 0.36f, 3.2f, RGB(160, 250, 120), RGB(30, 160, 50), 255, 255, 0);
    uiBox((int)(cx - r * 0.42f), (int)(top - r * 0.17f), (int)(cx + r * 0.42f), (int)(top + r * 0.05f), r * 0.11f,
          RGB(160, 250, 120), RGB(30, 160, 50), 255, 255, 0);            // green cushion
    uiBox((int)(cx - r * 0.47f), (int)(top + r * 0.01f), (int)(cx + r * 0.47f), (int)(top + r * 0.09f), r * 0.04f,
          WHITE, RGB(210, 230, 245), 255, 255, 0);                        // white rim
    for (int i = 0; i < 4; i++) { // sparkles drifting round it
        float a = ph * 0.6f + i * 1.57f;
        float sx = cx + cosf(a) * r * 1.25f, sy = cy + sinf(a) * r * 0.9f, s = 2.0f + (i & 1);
        uiLine(sx - s, sy, sx + s, sy, 1.2f, WHITE, 230);
        uiLine(sx, sy - s, sx, sy + s, 1.2f, WHITE, 230);
    }
}

static void uiBaseCars(void)
{
    if (shopOutfit == 2) { uiBaseMannStudio(); return; }
    if (shopOutfit) { uiBaseOutfit(); return; }
    memcpy(uiBuf, uiBg, sizeof(uiBuf));
    uiBtnN = 0;
    uiGloss(-10, -14, 330, 27, 12, RGB(175, 245, 95), RGB(35, 165, 50));
    uiTextSh(&fontB, 10, 4, "Bubble Cars", WHITE);
    uiBox(128, 4, 238, 24, 10, WHITE, RGB(215, 235, 255), 235, 235, 0);
    uiBubbleCoin(142, 14, 6.5f);
    char buf[32];
    snprintf(buf, sizeof(buf), "%d", coins);
    uiTextC(&fontS, 195, 7, buf, NAVY, 255);
    uiButton(B_CAR_BACK, 246, 4, 312, 24, 10, RGB(120, 205, 255), RGB(20, 100, 225));
    uiTextShC(&fontS, 279, 7, "Back", WHITE);

    uiGlass(6, 32, 150, 202, 14);                                        // the picture (drawn moving in uiDynCars)
    uiBox(156, 32, 314, 202, 12, WHITE, RGB(200, 228, 255), 255, 255, 0); // the card
    uiBox(156, 32, 314, 202, 12, RGB(30, 160, 50), RGB(30, 160, 50), 255, 255, 2.0f);
    uiText(&fontB, 166, 38, "Bubble Car", NAVY, 255);
    uiTextWrapN(&fontS, 166, 64, 15, "A floating bubble you can ride! Sit on top and glide over the grass, the paths and even the pool.", 140, RGB(20, 80, 190), 4);
    int own = carOwned();
    if (own) uiText(&fontS, 166, 128, "Owned", RGB(30, 140, 40), 255);
    else {
        uiBubbleCoin(172, 136, 6);
        snprintf(buf, sizeof(buf), "%d bubbles", CAR_PRICE);
        uiText(&fontS, 182, 128, buf, NAVY, 255);
    }
    if (own) {
        uiButton(B_CAR_RIDE, 166, 152, 304, 192, 13, RGB(120, 205, 255), RGB(20, 100, 225));
        uiTextShC(&fontB, 235, 161, "Ride", WHITE);
    } else {
        if (coins >= CAR_PRICE) uiButton(B_CAR_BUY, 166, 152, 304, 192, 13, RGB(175, 245, 95), RGB(35, 165, 50));
        else uiButton(B_CAR_BUY, 166, 152, 304, 192, 13, RGB(200, 210, 225), RGB(130, 145, 170));
        snprintf(buf, sizeof(buf), "Buy %d", CAR_PRICE);
        uiTextShC(&fontB, 235, 161, buf, WHITE);
    }
    uiGlass(6, 208, 314, 236, 12);
}

static void uiDynCars(void)
{
    if (shopOutfit == 2) { uiDynMannStudio(); return; }
    if (shopOutfit) { uiDynOutfit(); return; }
    uiCarPicture(78, 112, 46, uiFrameN * 0.05f);
    char buf[64];
    const char *h = buf;
    if (toastT > 0) h = toastMsg;
    else if (carOwned()) h = "Tap Ride, or pick it on the hotbar and press X";
    else if (coins >= CAR_PRICE) h = "Tap Buy to get your own Bubble Car!";
    else snprintf(buf, sizeof(buf), "Pop %d more bubbles to buy it", CAR_PRICE - coins);
    uiTextC(&fontS, 160, 215, h, NAVY, 255);
}

// Change the style of the item you are looking at (dir = +1 next, -1 back); the first press puts it on
static void chWearStep(int dir)
{
    if (!wearAvail(chWSlot)) { uiToast(chWSlot >= W_JACKET ? "Buy the Aero Outfit at the mall boutique" : "Buy it in the Shop first"); uiBaseDirty = 1; return; }
    int n = wearCount[chWSlot], old = wearSt[chWSlot], v = old;
    do v = (v + (dir > 0 ? 1 : n - 1)) % n; while (!styleAvail(chWSlot, v)); // skip shades you have not bought
    wearSt[chWSlot] = (unsigned char)v;
    charBuildWear();
    if ((CH_OTHER && !npcWearFits()) || cixOver) { // too much for an NPC (or for the character's mesh space): undo
        wearSt[chWSlot] = (unsigned char)old;
        charBuildWear();
        uiToast(CH_OTHER ? "Too many items for an NPC - take one off first" : "Too many items at once - take one off first");
    }
    uiBaseDirty = 1;
}

// ---- House Builder: the touch-screen part (the house itself is redone live on the top screen) ----
static int hbTab;
static const char *const hbTabName[4] = {"Walls", "Roof", "Front", "Yard"};
enum { HR_CHIPS, HR_COLS, HR_TOGGLE };
typedef struct { unsigned char tab, kind, field; const char *label; const char *const *names; const float (*cols)[3]; } HbRow;
static const char *const hbNFloors[2] = {"1 floor", "2 floors"};
static const char *const hbNRoof[4] = {"Glass", "Dome", "Peaked", "Flat"};
static const char *const hbNWindow[4] = {"Glass", "Square", "Arch", "Round"};
static const char *const hbNDoor[2] = {"Arched", "Coloured"};
static const char *const hbNTower[4] = {"None", "Right", "Left", "Both"};
static const char *const hbNTop[2] = {"Dome", "Cone"};
static const HbRow hbRows[] = {
    {0, HR_CHIPS, HC_FLOORS, "Floors", hbNFloors, NULL},
    {0, HR_COLS, HC_WALL, "Wall colour", NULL, hbWallCol},
    {0, HR_COLS, HC_TRIM, "Trim colour", NULL, hbCol},
    {1, HR_CHIPS, HC_ROOF, "Roof style", hbNRoof, NULL},
    {1, HR_COLS, HC_ROOFCOL, "Roof colour", NULL, hbRoofCol},
    {1, HR_TOGGLE, HC_BUBBLE, "Roof bubble", NULL, NULL},
    {1, HR_TOGGLE, HC_CHIMNEY, "Chimney", NULL, NULL},
    {1, HR_TOGGLE, HC_RAMP, "Side ramp", NULL, NULL},
    {2, HR_CHIPS, HC_WINDOW, "Windows", hbNWindow, NULL},
    {2, HR_CHIPS, HC_DOOR, "Front door", hbNDoor, NULL},
    {2, HR_CHIPS, HC_TOWER, "Tower", hbNTower, NULL},
    {2, HR_CHIPS, HC_TOWERTOP, "Tower top", hbNTop, NULL},
    {3, HR_TOGGLE, HC_FENCE, "Fence", NULL, NULL},
    {3, HR_TOGGLE, HC_LAMPS, "Lamps", NULL, NULL},
    {3, HR_TOGGLE, HC_FLOWERS, "Flowers", NULL, NULL},
};
#define HB_ROWS ((int)(sizeof(hbRows) / sizeof(hbRows[0])))

// A round glossy colour dot (like the character colours, but with the house colours)
static void uiHbSwatch(int id, float cx, float cy, const float *col, int sel)
{
    u32 c = uiFromF(col);
    float r = 11.0f;
    if (sel) {
        uiDisc(cx, cy, r + 4, WHITE, WHITE, 255, 255, 0);
        uiDisc(cx, cy, r + 4, NAVY, NAVY, 255, 255, 2.0f);
    }
    uiDisc(cx, cy, r + 1, uiMul(c, 0.5f), uiMul(c, 0.5f), 255, 255, 0);
    uiDisc(cx, cy, r, uiLerp(c, WHITE, 0.45f), uiMul(c, 0.82f), 255, 255, 0);
    uiRR(cx - r * 0.15f, cy - r * 0.4f, r * 0.5f, r * 0.25f, r * 0.25f, -0.4f, WHITE, WHITE, 200, 60, 0);
    uiBtnAdd(id, (int)(cx - r - 5), (int)(cy - r - 5), (int)(cx + r + 6), (int)(cy + r + 6));
}

static void houseBuildOpen(void)
{
    if (netVisit) { uiToast("Go back home first"); return; }
    hbTab = 0;
    uiMode = UI_BUILD;
    uiBaseDirty = 1;
    uiToast("Change your house - see it on the top screen");
}

static void houseBuildLeave(void)
{
    saveHouse();
    uiMode = UI_PLAY;
    uiBaseDirty = 1;
    uiToast("House saved");
}

static void hbApply(void) // a choice changed: redo the house, keep the choice
{
    rebuildHouse();
    saveHouse();
    uiBaseDirty = 1;
}

static void hbAction(int id)
{
    if (id == B_HB_BACK) { houseBuildLeave(); return; }
    if (id == B_HB_RESET) {
        memcpy(hc, hcDefault, HC_N);
        hbApply();
        uiToast("Back to the original house");
        return;
    }
    if (id >= B_HB_TAB && id < B_HB_TAB + 4) { hbTab = id - B_HB_TAB; uiBaseDirty = 1; return; }
    if (id >= B_HB_OPT && id < B_HB_OPT + HC_N * 16) {
        int f = (id - B_HB_OPT) / 16, v = (id - B_HB_OPT) % 16;
        if (f < HC_N && v < hcMax[f] && hc[f] != v) { hc[f] = (unsigned char)v; hbApply(); }
    }
}

static void uiBaseBuild(void)
{
    memcpy(uiBuf, uiBg, sizeof(uiBuf));
    uiBtnN = 0;
    uiGloss(-10, -14, 330, 27, 12, RGB(100, 195, 255), RGB(10, 100, 225));
    uiTextSh(&fontB, 10, 4, "House Builder", WHITE);
    uiButton(B_HB_RESET, 160, 4, 238, 24, 10, RGB(255, 195, 95), RGB(235, 100, 20));
    uiTextShC(&fontS, 199, 7, "Original", WHITE);
    uiButton(B_HB_BACK, 246, 4, 312, 24, 10, RGB(175, 245, 95), RGB(35, 165, 50));
    uiTextShC(&fontS, 279, 7, "Done", WHITE);

    for (int i = 0; i < 4; i++) {
        int x0 = 6 + i * 78, x1 = x0 + 74;
        if (i == hbTab) {
            uiButton(B_HB_TAB + i, x0, 30, x1, 51, 8, RGB(255, 255, 255), RGB(150, 225, 255));
            uiTextC(&fontS, (x0 + x1) / 2, 33, hbTabName[i], NAVY, 255);
        } else {
            uiButton(B_HB_TAB + i, x0, 30, x1, 51, 8, RGB(95, 175, 240), RGB(25, 105, 210));
            uiTextShC(&fontS, (x0 + x1) / 2, 33, hbTabName[i], WHITE);
        }
    }

    uiGlass(6, 54, 314, 208, 10);
    int y = 58, tg = 0;
    for (int i = 0; i < HB_ROWS; i++) {
        const HbRow *r = &hbRows[i];
        if (r->tab != hbTab) continue;
        int cur = hc[r->field];
        if (r->kind == HR_CHIPS) {
            uiText(&fontS, 14, y, r->label, NAVY, 255);
            int n = hcMax[r->field], w = (296 - (n - 1) * 4) / n;
            for (int k = 0; k < n; k++) {
                int x0 = 12 + k * (w + 4);
                uiChip(B_HB_OPT + r->field * 16 + k, x0, y + 13, x0 + w, y + 35, r->names[k], k == cur);
            }
            y += 38;
        } else if (r->kind == HR_COLS) {
            uiText(&fontS, 14, y, r->label, NAVY, 255);
            for (int k = 0; k < HB_NCOL; k++) uiHbSwatch(B_HB_OPT + r->field * 16 + k, 30.0f + k * 36, (float)(y + 27), r->cols[k], k == cur);
            y += 46;
        } else { // on / off buttons, two to a row
            int col = tg & 1, x0 = 12 + col * 152;
            char b[32];
            snprintf(b, sizeof(b), "%s: %s", r->label, cur ? "On" : "Off");
            uiChip(B_HB_OPT + r->field * 16 + (cur ? 0 : 1), x0, y, x0 + 144, y + 26, b, cur);
            tg++;
            if (col == 1) y += 32;
        }
    }
    uiGlass(6, 212, 314, 236, 12); // status line (drawn in uiDynBuild)
}

static void uiDynBuild(void)
{
    if (toastT > 0) uiTextC(&fontS, 160, 217, toastMsg, RGB(200, 90, 0), 255);
    else uiTextC(&fontS, 160, 217, "Pad: turn the house   Y: zoom   B: done", NAVY, 255);
}

static int uiActivate(int id)
{
    if (id == B_RACE_QUIT) { raceReq = 1; return ACT_NONE; }
    if (id == B_RACE_AGAIN) { raceReq = 2; return ACT_NONE; }
    if (id == B_INTRO_SKIP) { introStep = -1; flashT = 18; uiBaseDirty = 1; return ACT_NONE; }
    if (id == B_INTRO_NEXT) {
        if (introShown() < introLen()) introT = 2 * introLen(); // show the rest of the words at once
        else if (++introStep >= INTRO_N) { introStep = -1; flashT = 18; uiBaseDirty = 1; } // flash, then the account card
        else introT = 0;
        uiDyn = 1;
        return ACT_NONE;
    }
    if (id == B_DISCORD) { discordOpen = 1; flashT = 18; uiBaseDirty = 1; uiDyn = 1; return ACT_NONE; } // flash up the QR code
    if (id == B_DISCORD_CLOSE) { discordOpen = 0; uiBaseDirty = 1; uiDyn = 1; return ACT_NONE; }
    if (id == B_ACCT_NAME) {
        if (uiAskText(profName, NAME_MAX_LEN, "Pick a name for your account", 1)) uiBaseDirty = 1;
        return ACT_NONE;
    }
    if (id == B_ACCT_PASS) {
        if (uiAskPassword(acctPass, PASS_MAX, acctOpen == 1 ? "Choose a password (4 or more)" : "Your password")) uiBaseDirty = 1;
        return ACT_NONE;
    }
    if (id == B_ACCT_CREATE || id == B_ACCT_LOGIN) {
        if (!acctPass[0] && !uiAskPassword(acctPass, PASS_MAX, id == B_ACCT_CREATE ? "Choose a password (4 or more)" : "Your password")) { uiBaseDirty = 1; return ACT_NONE; }
        char b[64];
        uiBaseDirty = 1;
        if (id == B_ACCT_CREATE) {
            if (strlen(acctPass) < 4) { uiToast("Password needs 4 or more characters"); return ACT_NONE; }
            profPass = passHash(acctPass); // save the account
            profRemember = REMEMBER_MAGIC; // just typed it: no need to ask again at every start
            saveProfile();
            snprintf(b, sizeof(b), "Welcome, %s!", profName);
        } else {
            if (passHash(acctPass) != profPass) { acctPass[0] = 0; uiToast("Wrong password. Try again."); return ACT_NONE; }
            profRemember = REMEMBER_MAGIC; // remember this 3DS from now on
            saveProfile();
            snprintf(b, sizeof(b), "Welcome back, %s!", profName);
        }
        memset(acctPass, 0, sizeof(acctPass));
        acctOpen = 0;
        uiToast(b);
        return ACT_NONE;
    }
    if (id == B_START) return ACT_START;
    if (id == B_MULTI || id == B_MP_OPEN) { netOpenScreen(); return ACT_NONE; }
    if (id >= B_MP_HOST && id < B_MP_VISIT + MAX_PEERS) { // only the multiplayer buttons (Daily, cars, games... come after them)
        if (netJob != NJOB_NONE) return ACT_NONE;
        if (id == B_MP_HOST) netJob = NJOB_HOST;
        else if (id == B_MP_JOIN) netJob = NJOB_SCAN;
        else if (id == B_MP_FIND) netJob = NJOB_FIND;
        else if (id == B_MP_HOME) netEndVisit();
        else if (id >= B_MP_VISIT && id < B_MP_VISIT + MAX_PEERS) {
            netBeginVisit(&peers[id - B_MP_VISIT]);
            if (netVisit) { // straight to the visit
                if (netFromTitle) return ACT_START;
                netCloseScreen();
            }
        }
        else if (id == B_MP_BACK) netCloseScreen();
        else if (id == B_MP_PLAY) {
            if (netFromTitle) return ACT_START;
            netCloseScreen();
        }
        else if (id == B_MP_LEAVE) { netLeave(); netSay("You left the room"); }
        else if (id >= B_MP_ROOM && id < B_MP_ROOM + netRoomN) { netJoinSel = id - B_MP_ROOM; netJob = NJOB_JOIN; }
        uiBaseDirty = 1;
        return ACT_NONE;
    }
    if (id == B_CUSTOMIZE) {
        if (netVisit) { netEndVisit(); uiToast("Back to your own house"); return ACT_NONE; }
        return ACT_CUSTOMIZE;
    }
    if (id == B_ENTER) return uic.inside ? ACT_EXIT : ACT_ENTER;
    if (id == B_AUTORUN) { autoRun ^= 1; uiBaseDirty = 1; }
    else if (id == B_GFX_STD || id == B_GFX_HD || id == B_GFX_LOW) {
        int hd = id == B_GFX_HD, low = id == B_GFX_LOW;
        if (hd != gfxHD || low != gfxLow) {
            gfxHD = hd; gfxLow = low;
            saveSettings();
            uiBaseDirty = 1;
            uiToast(low ? "Low graphics - best for Old 3DS" : hd ? "HD graphics on - smoother edges" : "Standard graphics");
        }
    }
    else if (id == B_GFX_TOGGLE) return uiActivate(gfxLow ? B_GFX_STD : gfxHD ? B_GFX_LOW : B_GFX_HD); // LO -> SD -> HD -> LO
    else if (id >= B_HOT && id < B_HOT + 9) {
        hotSel = id - B_HOT;
        if (hotItem[hotSel] == IT_NPC) npcBookOpen();
        else if (hotItem[hotSel] == IT_HOUSE) houseBuildOpen();
        else {
            if (hotItem[hotSel]) uiToast(itemHint[hotItem[hotSel]]);
            uiBaseDirty = 1;
        }
    }
    else if (id >= B_NPC_BACK && id < B_HOT) npcAction(id);
    else if (id >= B_HB_BACK && id < B_HB_OPT + HC_N * 16) hbAction(id);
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
    else if (id == B_MS_OPEN) { shopOutfit = 2; uiBaseDirty = 1; }
    else if (id == B_MANN_G || id == B_MANN_B) { mannSel = id - B_MANN_G; uiBaseDirty = 1; }
    else if (id == B_MS_BODY) mannEditStart(mannSel);
    else if (id == B_MS_RESET) { mannPos[mannSel][0] = mannSel ? MB_MX : MB_FX; mannPos[mannSel][1] = MB_Z; mannPos[mannSel][2] = mannSel ? -0.35f : 0.35f; mannSave(); uiDyn = 1; }
    else if (id >= B_MS_STEP && id < B_MS_END) mannStep(id - B_MS_STEP);
    else if (id == B_CAR_BACK) { if (shopOutfit == 2) { shopOutfit = 1; mannSave(); uiBaseDirty = 1; } else carShopLeave(); }
    else if (id == B_CAR_BUY) { if (shopOutfit) outfitBuy(); else carBuy(); }
    else if (id == B_CAR_RIDE) { if (shopOutfit) { outfitSet(!outfitWorn()); uiBaseDirty = 1; } else { carShopLeave(); carRideStart(); } }
    else if (id == B_DAILY) { uiMode = UI_DAILY; uiBaseDirty = 1; }
    else if (id == B_DAILY_BACK) { dailySave(); uiMode = UI_PLAY; uiBaseDirty = 1; }
    else if (id == B_DAILY_CLAIM) dailyClaim();
    else if (id == B_GM_X) gamesClose();
    else if (id == B_GM_SEARCH) { uiAskText(gmQuery, (int)sizeof(gmQuery) - 1, "Search games", 0); gmFilter(); uiBaseDirty = 1; }
    else if (id >= B_GM_CARD && id < B_GM_CARD + 3) { int i = gmPageStart() + id - B_GM_CARD; if (i < gmListN) gmPick(gmList[i]); }
    else if (id == B_SEED_BACK) gdShopClose();
    else if (id == B_GEM_X) gemsClose();
    else if (id == B_GEM_NEW) gemsNew();
    else if (id == B_GEM_BOARD) gemsTouchUp(uiLastTx, uiLastTy);
    else if (id >= B_SEED_ROW && id < B_SEED_ROW + GD_KINDS) { gd.sel = id - B_SEED_ROW; uiBaseDirty = 1; }
    else if (id >= B_SEED_BUY && id < B_SEED_BUY + GD_KINDS) gdBuy(id - B_SEED_BUY);
    else if (id == B_SHOP) shopOpen();
    else if (id == B_SHOP_BACK) shopLeave();
    else if (id >= B_SHOP_CARD && id < B_SHOP_CARD + SHOP_N) { shopSel = id - B_SHOP_CARD; shopPreview(); uiBaseDirty = 1; charDirty = 1; }
    else if (id == B_SHOP_BUY) shopBuyOrWear();
    else if (id == B_INV) uiToast("Inventory is coming soon");
    else if (id == B_MUSIC) {
        if (!musDsp) uiToast("No sound: needs sdmc:/3ds/dspfirm.cdc (run DSP1)");
        else {
            // each tap moves on: Glass Skies -> 2000s Again -> Song 3 -> off -> Glass Skies ...
            if (!musicOn) { musicOn = 1; musicSong = 0; }
            else if (musicSong == 0 && mus2Pcm) musicSong = 1;
            else if (musicSong <= 1 && mus3Pcm) musicSong = 2;
            else musicOn = 0;
            saveSettings();
            uiBaseDirty = 1;
            char b[64];
            snprintf(b, sizeof(b), "Music: %s", musName());
            uiToast(musicOn ? b : "Music off");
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
    else if (id == B_CH_MORE) { chWSlot = chWSlot < 9 ? 9 : 0; uiBaseDirty = 1; } // the other page of items
    else if (id == B_CH_WALK) { chWalk ^= 1; uiBaseDirty = 1; }
    else if (id == B_CH_RANDOM) { chRandomize(); uiBaseDirty = 1; }
    else if (id == B_CH_SWING) { swingOn ^= 1; uiBaseDirty = 1; }
    else if (id == B_CH_GLOSSM || id == B_CH_GLOSSP) {
        glossLvl = (int)clampR((float)(glossLvl + (id == B_CH_GLOSSP ? 1 : -1)), 0, GLOSS_MAX);
        charDirty = 1; uiBaseDirty = 1;
    }
    else if (id >= B_CH_SLOT && id < B_CH_SLOT + W_N) {
        int sl = id - B_CH_SLOT, was = sl == chWSlot;
        chWSlot = sl;
        if (wearAvail(sl) && (was || wearSt[sl] == 0)) chWearStep(1); // tap an item to put it on; tap again for its next style
        else if (!wearAvail(sl)) uiToast(sl >= W_JACKET ? "Buy the Aero Outfit at the mall boutique" : "Buy it in the Shop first");
        uiBaseDirty = 1;
    }
    else if (id == B_CH_PREV || id == B_CH_NEXT) chWearStep(id == B_CH_NEXT ? 1 : -1);
    else if (id == B_CONTROLS) { uiMode = UI_HELP; uiBaseDirty = 1; }
    else if (id == B_QUIT) { uiMode = UI_QUIT; uiBaseDirty = 1; }
    else if (id == B_QUIT_YES) return ACT_QUIT;
    else if (id == B_QUIT_NO || id == B_HELP_BACK) { uiMode = UI_PLAY; uiBaseDirty = 1; }
    else if (id == B_DONE) { editEnd(); return ACT_EDIT_DONE; }
    else if (id >= B_TAB && id < B_TAB + 6) { uiTab = id - B_TAB; uiBaseDirty = 1; }
    else if (id == B_CARD_PAGE) { if (uiTab < 5) uiCardPage[uiTab]++; uiBaseDirty = 1; }
    else if (id >= B_CARD && id < B_CARD + 6) { if (id - B_CARD < uiCardN) editAdd(uiCardItem[id - B_CARD]); }
    else if (id == B_ROTL) editMove(0, 0, -(float)M_PI / 8);
    else if (id == B_ROTR) editMove(0, 0, (float)M_PI / 8);
    else if (id == B_DEL) editDelete();
    else if (id == B_NEXT) editNext();
    else if (id == B_SW_PAGE) { uiStylePage ^= 1; uiBaseDirty = 1; }
    else if (id >= B_SW_WALL && id < B_SW_WALL + NSTY) {
        styleWall = id - B_SW_WALL; rebuildInterior(); uiDyn = 1;
        if (styleWall >= 6) uiToast(wpName[styleWall - 6]);
    }
    else if (id >= B_SW_FLOOR && id < B_SW_FLOOR + NSTY) {
        styleFloor = id - B_SW_FLOOR; rebuildInterior(); uiDyn = 1;
        if (styleFloor >= 6) uiToast(wpName[styleFloor - 6]);
    }
    else if (id >= B_SW_CEIL && id < B_SW_CEIL + 6) { styleCeil = id - B_SW_CEIL; rebuildInterior(); uiDyn = 1; }
    return ACT_NONE;
}

static void uiBuildBase(void)
{
    uiBtnN = 0;
    switch (uiMode) {
    case UI_PLAY: if (raceState) uiBaseRace(); else uiBasePlay(); break;
    case UI_EDIT: uiBaseEdit(); break;
    case UI_HELP: uiBaseHelp(); break;
    case UI_CHAR: uiBaseChar(); break;
    case UI_SHOP: uiBaseShop(); break;
    case UI_NPC: uiBaseNpc(); break;
    case UI_BAR: uiBaseBar(); break;
    case UI_CARS: uiBaseCars(); break;
    case UI_DAILY: uiBaseDaily(); break;
    case UI_GAMES: uiBaseGames(); break;
    case UI_SEEDS: uiBaseSeeds(); break;
    case UI_GEMS: uiBaseGems(); break;
    case UI_BUILD: uiBaseBuild(); break;
    case UI_TITLE: uiBaseTitle(); break;
    case UI_MULTI: uiBaseMulti(); break;
    default: uiBaseQuit(); break;
    }
    memcpy(uiBase, uiBuf, sizeof(uiBuf));
}

// Base picture + the parts that move or change
static void uiCompose(void)
{
    memcpy(uiBuf, uiBase, sizeof(uiBuf));
    if (uiMode == UI_PLAY) { if (raceState) uiDynRace(); else uiDynPlay(); }
    else if (uiMode == UI_EDIT) uiDynEdit();
    else if (uiMode == UI_CHAR) uiDynChar();
    else if (uiMode == UI_SHOP) uiDynShop();
    else if (uiMode == UI_NPC) uiDynNpc();
    else if (uiMode == UI_BAR) uiDynBar();
    else if (uiMode == UI_CARS) uiDynCars();
    else if (uiMode == UI_DAILY) uiDynDaily();
    else if (uiMode == UI_GAMES) uiDynGames();
    else if (uiMode == UI_SEEDS) uiDynSeeds();
    else if (uiMode == UI_GEMS) uiDynGems();
    else if (uiMode == UI_BUILD) uiDynBuild();
    else if (uiMode == UI_TITLE) uiDynTitle();
    if (uiPressed >= 0 && uiPressed != B_MAP && uiPressed != B_GEM_BOARD && uiPressed != B_INTRO_NEXT && uiPressed != B_DISCORD_CLOSE)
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
    if (introStep >= 0) { introT++; if ((uiFrameN & 1) == 0) uiDyn = 1; }
    if (flashT > 0) { flashT--; uiDyn = 1; }
    if (down & KEY_TOUCH) {
        uiPressed = uiHit(tx, ty);
        uiLastTx = tx; uiLastTy = ty;
        if (uiPressed == B_MAP && uiMode == UI_EDIT) uiMapTouch(tx, ty, 1);
        if (uiPressed == B_GEM_BOARD) gemsTouchDown(tx, ty);
        if ((uiMode == UI_CHAR && uiPressed >= B_CH_MINUS && uiPressed < B_CH_PLUS + 4) || (uiMode == UI_CARS && shopOutfit == 2 && uiPressed >= B_MS_STEP && uiPressed < B_MS_END)) { stepHold = 0; act = uiActivate(uiPressed); }
        uiDyn = 1;
    } else if (held & KEY_TOUCH) {
        if (uiPressed == B_MAP && uiMode == UI_EDIT && (tx != uiLastTx || ty != uiLastTy)) uiMapTouch(tx, ty, 0);
        if (((uiMode == UI_CHAR && uiPressed >= B_CH_MINUS && uiPressed < B_CH_PLUS + 4) || (uiMode == UI_CARS && shopOutfit == 2 && uiPressed >= B_MS_STEP && uiPressed < B_MS_END)) && uiHit(tx, ty) == uiPressed &&
            ++stepHold > 14 && stepHold % 3 == 0)
            uiActivate(uiPressed);
        uiLastTx = tx; uiLastTy = ty;
    }
    if (up & KEY_TOUCH) {
        int id = uiPressed;
        uiPressed = -1;
        uiDyn = 1;
        int stepper = (id >= B_CH_MINUS && id < B_CH_PLUS + 4) || (id >= B_MS_STEP && id < B_MS_END); // those already acted when pressed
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
    if (uiMode == UI_CARS && (uiFrameN & 3) == 0) uiDyn = 1; // the Bubble Car bobs
    if (uiMode == UI_DAILY && (uiFrameN & 63) == 0) uiDyn = 1; // the clock to the next day
    if (uiMode == UI_GAMES && (uiFrameN & 15) == 0) uiDyn = 1; // (so the message goes away)
    if (uiMode == UI_GEMS && (uiFrameN & 15) == 0) uiDyn = 1;
    if (uiMode == UI_SEEDS && (uiFrameN & 15) == 0) { gdRestock(); uiDyn = 1; } // the restock clock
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
static int nearTowerDoor(float px, float pz) // on the plaza in front of the Bubble Car shop
{
    return fabsf(px - TWR_X) < 2.4f && pz > TWR_Z + TWR_HD - 0.3f && pz < TWR_Z + TWR_HD + TWR_PLINTH + 1.4f;
}
static void heroMallIn(float *px, float *pz, float *angle) { *px = 0; *pz = 1.4f; *angle = (float)M_PI; }
static void heroMallOut(float *px, float *pz, float *angle) { *px = MALL_X; *pz = MALL_Z + MALL_HD + MALL_PLINTH + 2.4f; *angle = 0; }
static int domeInside(float px, float pz) // anywhere inside the Aero Dome
{
    float dx = px - DOME_X, dz = pz - DOME_Z;
    return dx * dx + dz * dz < (DOME_R - 0.6f) * (DOME_R - 0.6f);
}
static int domePadHit(float px, float pz) // standing on the yellow Backrooms pad
{
    float dx = px - (DOME_X + DOME_PAD_X), dz = pz - (DOME_Z + DOME_PAD_Z);
    return dx * dx + dz * dz < (DOME_PAD_R - 0.1f) * (DOME_PAD_R - 0.1f);
}
static int gamesPadHit(float px, float pz) // standing on the blue Games pad
{
    float dx = px - (DOME_X + GAMES_PAD_X), dz = pz - (DOME_Z + DOME_PAD_Z);
    return dx * dx + dz * dz < (DOME_PAD_R - 0.1f) * (DOME_PAD_R - 0.1f);
}
static int bkViaPad; // how you got in, so the door takes you back there
static int secretPush(float px, float pz, float wz) // walking into the patch behind the mall
{
    return fabsf(px - SEC_X) < 0.7f && pz > SEC_Z - 0.8f && pz < SEC_Z + 0.05f && wz > 0.7f;
}
static int backExitHit(float px, float pz) // at the black doorway
{
    return fabsf(px - BK_EX) < 0.8f && pz < -BK_HALF + 1.1f;
}
static void heroBackIn(float *px, float *pz, float *angle) { *px = BK_SX; *pz = BK_SZ; *angle = (float)M_PI; }
static void heroBackOut(float *px, float *pz, float *angle) // back where you came from
{
    if (bkViaPad) { *px = DOME_X + DOME_PAD_X; *pz = DOME_Z + DOME_PAD_Z + 2.6f; *angle = 0; } // in front of the pad
    else { *px = SEC_X; *pz = SEC_Z - 2.4f; *angle = (float)M_PI; }                            // behind the mall
}
static int doorHint(int inside, float px, float pz)
{
    if (inside == 2) {
        if ((px - LIFT_X) * (px - LIFT_X) + (pz - LIFT_Z) * (pz - LIFT_Z) < 1.3f * 1.3f) return 13; // on the lift pad
        if (mallFloor) return 0;
        if (pz > 2.7f && fabsf(px) < 2.4f) return 4;
        for (int m = 0; m < 2; m++) // at the glass mannequins (the boutique)
            if ((px - mannPos[m][0]) * (px - mannPos[m][0]) + (pz - mannPos[m][1]) * (pz - mannPos[m][1]) < 3.6f * 3.6f) return 12;
        return 0;
    }
    if (inside == 3 || inside == 4) return 0; // (the Backrooms: just walk. The garden has its own hints)
    if (!inside) return nearDoor(px, pz) ? 1 : nearMallDoor(px, pz) ? 3 : nearTowerDoor(px, pz) ? 15 : domeInside(px, pz) ? 14 : 0;
    if ((px - HLIFT_X) * (px - HLIFT_X) + (pz - HLIFT_Z) * (pz - HLIFT_Z) < 1.0f * 1.0f) return 13; // on the lift pad
    if (homeFloor) return 0;
    return (pz > EXIT_Z && fabsf(px) < 2.2f) ? 2 : 0;
}

// Put the character on the doormat inside, or on the path outside
static void heroInside(float *px, float *pz, float *angle) { *px = 0; *pz = 1.4f; *angle = (float)M_PI; homeFloor = 0; homeLiftY = 0; }

// ---- Emotes: press X to play one (press again for the next); moving or jumping stops it ----
enum { EM_WAVE, EM_DANCE, EM_CHEER, EM_BOW, EM_SPIN, EM_CLAP, EM_FLEX, EM_SHRUG, EM_STRETCH, EM_KICK, EM_ROBOT, EM_DIZZY, EM_N };
static void emoteUpdate(int trigger, int cancel)
{
    static const char *const names[EM_N] = {"Wave", "Dance", "Cheer", "Bow", "Spin", "Clap", "Flex", "Shrug", "Stretch", "Kick", "Robot", "Dizzy"};
    static const float lens[EM_N] = {150, 240, 150, 100, 80, 150, 150, 130, 170, 130, 180, 180};
    static int cur = -1, next = 0;
    static float t = 0;
    if (cancel == 2) cur = -1; // left the play screen: stop at once
    if (trigger) { cur = next; next = (next + 1) % EM_N; t = 0; uiToast(names[cur]); dailyAdd(DK_EMOTE, 1); }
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
    case EM_CLAP: { // arms out in front, hands meeting again and again
        float c = sinf(t * 0.55f);
        emBob = fabsf(c) * 0.04f * e;
        emRot[P_RARM][0] = -1.35f * e;
        emRot[P_LARM][0] = -1.35f * e;
        emRot[P_RARM][2] = (0.22f + 0.22f * c) * e;
        emRot[P_LARM][2] = -(0.22f + 0.22f * c) * e;
        emRot[P_HEAD][0] = 0.10f * e;
        emRot[P_HEAD][2] = 0.06f * sinf(t * 0.275f) * e;
        break;
    }
    case EM_FLEX: { // arms out wide, showing off to the left and to the right
        ph = t * 0.16f;
        float pump = 0.10f * sinf(t * 0.5f);
        emRot[P_RARM][2] = (1.45f + pump) * e;
        emRot[P_LARM][2] = -(1.45f - pump) * e;
        emRot[P_RARM][0] = -0.45f * e;
        emRot[P_LARM][0] = -0.45f * e;
        emRot[P_BODY][1] = 0.40f * sinf(ph) * e;
        emRot[P_HEAD][1] = -0.25f * sinf(ph) * e;
        emRot[P_HEAD][0] = -0.12f * e;
        emRot[P_LLEG][0] = 0.12f * e;
        emRot[P_RLEG][0] = -0.12f * e;
        emBob = fabsf(sinf(ph)) * 0.03f * e;
        break;
    }
    case EM_SHRUG: { // two little "who knows?" shrugs
        float s = smooth01(fabsf(sinf(2.0f * CPI * t / dur)) * 1.4f);
        emBob = 0.05f * s * e;
        emRot[P_RARM][2] = 0.55f * s * e;
        emRot[P_LARM][2] = -0.55f * s * e;
        emRot[P_RARM][0] = -0.60f * s * e;
        emRot[P_LARM][0] = -0.60f * s * e;
        emRot[P_HEAD][2] = 0.28f * s * e;
        emRot[P_BODY][2] = -0.05f * s * e;
        break;
    }
    case EM_STRETCH: { // a big sleepy stretch, arms right up, leaning back
        float u = smooth01(sinf(CPI * t / dur) * 1.8f);
        float tr = 0.04f * sinf(t * 0.9f) * u;
        emRot[P_RARM][2] = (0.15f + 2.75f * u + tr) * e;
        emRot[P_LARM][2] = -(0.15f + 2.75f * u - tr) * e;
        emRot[P_BODY][0] = -0.22f * u * e;
        emRot[P_HEAD][0] = -0.35f * u * e;
        emBob = 0.06f * u * e;
        break;
    }
    case EM_KICK: { // a little football kick, arms out for balance
        float k = fmaxf(0.0f, sinf(t * 0.2f));
        emRot[P_RLEG][0] = -1.30f * k * e;
        emRot[P_LLEG][0] = 0.10f * k * e;
        emRot[P_BODY][0] = -0.16f * k * e;
        emRot[P_RARM][2] = (0.95f + 0.15f * k) * e;
        emRot[P_LARM][2] = -(0.95f + 0.15f * k) * e;
        emRot[P_HEAD][0] = 0.12f * k * e;
        emBob = 0.05f * k * e;
        break;
    }
    case EM_ROBOT: { // stiff robot moves: every few moments it snaps into a new pose
        static const float hy[4] = {0.0f, 0.9f, 0.0f, -0.9f};
        static const float ra[4] = {1.57f, 0.10f, 1.57f, 0.10f};
        static const float la[4] = {0.10f, 1.57f, 0.10f, 1.57f};
        int step = (int)(t / 22.0f) % 4, prev = (step + 3) % 4;
        float sn = smooth01((t - floorf(t / 22.0f) * 22.0f) / 4.0f); // a very quick snap
        emRot[P_HEAD][1] = (hy[prev] + (hy[step] - hy[prev]) * sn) * e;
        emRot[P_RARM][2] = (ra[prev] + (ra[step] - ra[prev]) * sn) * e;
        emRot[P_LARM][2] = -(la[prev] + (la[step] - la[prev]) * sn) * e;
        emRot[P_RLEG][0] = ((step & 1) ? 0.22f : -0.22f) * e;
        emRot[P_LLEG][0] = ((step & 1) ? -0.22f : 0.22f) * e;
        break;
    }
    case EM_DIZZY: { // wobbling about, head lolling around
        ph = t * 0.22f;
        emRot[P_BODY][0] = 0.18f * sinf(ph) * e;
        emRot[P_BODY][2] = 0.18f * cosf(ph) * e;
        emRot[P_HEAD][0] = -0.22f * sinf(ph) * e;
        emRot[P_HEAD][2] = -0.28f * cosf(ph) * e;
        emRot[P_RARM][2] = (0.35f + 0.25f * sinf(ph * 1.3f)) * e;
        emRot[P_LARM][2] = -(0.35f + 0.25f * sinf(ph * 1.3f + 2.0f)) * e;
        emRot[P_LLEG][0] = 0.15f * sinf(ph * 2.0f) * e;
        emRot[P_RLEG][0] = -0.15f * sinf(ph * 2.0f) * e;
        emYaw = 0.5f * sinf(ph * 0.7f) * e;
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

// ---- Beach ball keep-up -------------------------------------------------------
// Press A next to the ball to kick it. Keep it in the air: every kick before it lands adds one to your combo.
#define BALL_FILE SAVE_DIR "/ball.sav"
static float kbX, kbY, kbZ, kbVX, kbVY, kbVZ, kbSpinY, kbSpinX, kbSpinVY, kbSpinVX;
static int kbInit, kbCombo, kbBest, kbStart, kbKickReq;

static float kbRad(void) { return 0.38f * PROP_S; }
static float kbFloor(float x, float z) { return (onSand(x, z, 0.0f) ? SAND_Y : height(x, z)) + kbRad() - 0.02f; }

static void buildBallDyn(void) // a unit ball with beach-ball stripes, drawn at any size and spin
{
    static const float st[3][3] = {{1.0f, 0.22f, 0.20f}, {0.15f, 0.50f, 1.0f}, {1.0f, 0.85f, 0.10f}};
    const int rows = 8, cols = 12;
    float stx = tx, sty = ty, stz = tz, sts = ts;
    tx = 0; ty = 0; tz = 0; ts = 1;
    kbStart = count;
    for (int i = 0; i < rows; i++)
        for (int j = 0; j < cols; j++) {
            int sg = j / 2;
            float r = 1, g = 1, b = 1;
            if (!(sg & 1)) { r = st[sg / 2][0]; g = st[sg / 2][1]; b = st[sg / 2][2]; }
            if (i == 0 || i == rows - 1) { r = g = b = 1; }
#define KBP(ii, jj) ballPoint(0, 0, 0, 1.0f, ii, jj, rows, cols, r, g, b)
            KBP(i, j); KBP(i + 1, j); KBP(i + 1, j + 1);
            KBP(i, j); KBP(i + 1, j + 1); KBP(i, j + 1);
#undef KBP
        }
    tx = stx; ty = sty; tz = stz; ts = sts;
}

static void kbReset(void)
{
    kbX = BEACH_X + BALL_X; kbZ = BEACH_Z + BALL_Z;
    kbY = kbFloor(kbX, kbZ);
    kbVX = kbVY = kbVZ = 0; kbCombo = 0;
}

static void kbSaveBest(void)
{
    mkdir("sdmc:/3ds", 0777);
    mkdir(SAVE_DIR, 0777);
    FILE *f = fopen(BALL_FILE, "wb");
    if (!f) return;
    fwrite(&kbBest, sizeof(int), 1, f);
    fclose(f);
}

static void kbLoadBest(void)
{
    FILE *f = fopen(BALL_FILE, "rb");
    if (!f) return;
    int v = 0;
    if (fread(&v, sizeof(int), 1, f) == 1 && v > 0 && v < 100000) kbBest = v;
    fclose(f);
}

// Is the ball close enough (and low enough) to kick?
static int kbCanKick(int inside, float px, float pz)
{
    if (inside || !kbInit) return 0;
    float dx = kbX - px, dz = kbZ - pz;
    return dx * dx + dz * dz < 2.0f * 2.0f && kbY - kbFloor(kbX, kbZ) < 2.6f;
}

static void kbEndCombo(void)
{
    char m[64];
    if (kbCombo > kbBest) {
        kbBest = kbCombo; kbSaveBest();
        snprintf(m, sizeof(m), "New best keep-up: %d!", kbCombo);
        uiToast(m);
    } else if (kbCombo >= 3) {
        snprintf(m, sizeof(m), "Keep-up: %d   (best %d)", kbCombo, kbBest);
        uiToast(m);
    }
    kbCombo = 0;
}

static void kbUpdate(int inside, float px, float pz)
{
    if (!kbInit) { kbInit = 1; kbReset(); kbLoadBest(); }
    int kick = kbKickReq; kbKickReq = 0;
    float fl = kbFloor(kbX, kbZ);
    if (kick && kbCanKick(inside, px, pz)) {
        float dx = kbX - px, dz = kbZ - pz, d = sqrtf(dx * dx + dz * dz);
        if (d < 0.05f) { dx = 0; dz = 1; d = 1; }
        dx /= d; dz /= d;
        if (kbY - fl > 0.25f) kbCombo++; else kbCombo = 1;
        dailyAdd(DK_BALL, 1);
        kbVY = 0.19f;
        kbVX = dx * 0.022f + (rnd() - 0.5f) * 0.012f;
        kbVZ = dz * 0.022f + (rnd() - 0.5f) * 0.012f;
        kbSpinVY = (rnd() - 0.5f) * 0.3f; kbSpinVX = 0.1f + rnd() * 0.12f;
        if (kbCombo >= 5 && kbCombo % 5 == 0) {
            char m[40];
            snprintf(m, sizeof(m), "Keep-up x%d!", kbCombo);
            uiToast(m);
        }
    }
    // gravity and drift
    kbVY -= 0.0085f;
    kbX += kbVX; kbY += kbVY; kbZ += kbVZ;
    kbVX *= 0.992f; kbVZ *= 0.992f;
    fl = kbFloor(kbX, kbZ);
    if (kbY <= fl) {
        kbY = fl;
        if (kbVY < -0.03f) { // it lands: the combo ends, and it bounces a little
            if (kbCombo > 0) kbEndCombo();
            kbVY = -kbVY * 0.6f; kbVX *= 0.85f; kbVZ *= 0.85f;
        } else {
            kbVY = 0; kbVX *= 0.95f; kbVZ *= 0.95f; // rolling to a stop
        }
    }
    // walking into a resting ball nudges it
    if (!inside && kbY <= fl + 0.02f) {
        float dx = kbX - px, dz = kbZ - pz, d2 = dx * dx + dz * dz;
        if (d2 < 0.8f * 0.8f && d2 > 0.0001f) { float d = sqrtf(d2); kbVX += dx / d * 0.012f; kbVZ += dz / d * 0.012f; }
    }
    // it must stay on the beach: if it rolls into the pool or far away, it goes back to its spot
    float hx = kbX - (BEACH_X + BALL_X), hz = kbZ - (BEACH_Z + BALL_Z);
    if (inPool(kbX, kbZ) || hx * hx + hz * hz > 18.0f * 18.0f) {
        if (kbCombo > 0) kbEndCombo();
        kbReset();
    }
    kbSpinY += kbSpinVY; kbSpinX += kbSpinVX;
    if (kbY <= fl + 0.02f) { kbSpinVY *= 0.95f; kbSpinVX = sqrtf(kbVX * kbVX + kbVZ * kbVZ) * 2.0f; } // rolls when on the ground
}

// Every frame: works out how deep you are, poses your body and makes the splashes and ripples.
// (call it after emoteUpdate, which clears the extra pose first)
static void swimUpdate(int inside, float px, float pz, float angle, float jump, int moving, int fast, int splashNow, float t)
{
    static float ph = 0, plunge = 0, plungeV = 0;
    static int wasIn = 0, wasAir = 0, ripT = 0, splashT = 0, lastArea = -1;
    if (inside != lastArea) { lastArea = inside; memset(drops, 0, sizeof(drops)); wasIn = wasAir = 0; } // (new place: no old splashes)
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

// One big see-through bubble (the Bubble Car), turned so its open side faces away from the camera
static void carBubbleDraw(const C3D_Mtx *view, float x, float y, float z, float rad, float cpx, float cpy, float cpz)
{
    C3D_Mtx m;
    Mtx_Copy(&m, view);
    Mtx_Translate(&m, x, y, z, true);
    float vx = cpx - x, vy = cpy - y, vz = cpz - z, vl = sqrtf(vx * vx + vy * vy + vz * vz);
    if (vl > 0.001f) {
        Mtx_RotateY(&m, atan2f(vx, vz), true);
        Mtx_RotateX(&m, -asinf(clampR(vy / vl, -1.0f, 1.0f)), true);
    }
    float s = rad / 0.45f; // (the bubble mesh is 0.45 across its middle)
    Mtx_Scale(&m, s, s, s);
    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, gUView, &m);
    C3D_DrawArrays(GPU_TRIANGLES, bubbleStart, bubbleCount);
    Mtx_Scale(&m, 0.93f, 0.93f, 0.93f); // a second, slightly smaller skin: the glass looks thicker and shinier
    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, gUView, &m);
    C3D_DrawArrays(GPU_TRIANGLES, bubbleStart, bubbleCount);
}

// The seat on top of a Bubble Car
static void carSeatDraw(const C3D_Mtx *view, float x, float y, float z, float ang, float k)
{
    C3D_Mtx m;
    Mtx_Copy(&m, view);
    Mtx_Translate(&m, x, y, z, true);
    Mtx_RotateY(&m, ang, true);
    Mtx_Scale(&m, k, k, k);
    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, gUView, &m);
    C3D_DrawArrays(GPU_TRIANGLES, carSeatStart, carSeatCount);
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

// ---- Multiplayer: every frame ----------------------------------------------
static s16 netPack(float v) { return (s16)clampR(v * 1000.0f, -32000.0f, 32000.0f); }
static float netNum(float v, float lo, float hi) { return v == v ? clampR(v, lo, hi) : 0.0f; } // never trust a number from the air

static Peer *netPeer(int node)
{
    Peer *fr = NULL;
    for (int k = 0; k < MAX_PEERS; k++) {
        if (peers[k].used && peers[k].node == node) return &peers[k];
        if (!peers[k].used && !fr) fr = &peers[k];
    }
    if (!fr) return NULL;
    memset(fr, 0, sizeof(*fr));
    fr->used = 1; fr->node = node; fr->heard = osGetTime();
    netSendLook = netSendHouse = 1; // introduce yourself to the newcomer
    return fr;
}

static void netDrop(Peer *p)
{
    if (p->hasLook) {
        char b[64];
        snprintf(b, sizeof(b), "%s left", p->name);
        uiToast(b);
    }
    if (netVisit == p->node) netEndVisit();
    p->used = p->hasLook = p->hasState = p->hasHouse = 0;
    if (uiMode == UI_MULTI) uiBaseDirty = 1;
}

static void netLost(const char *why)
{
    netLeave();
    uiToast(why);
    if (uiMode == UI_MULTI) netSay(why);
}

// One packet from another player (src = who). Returns 1 when the whole session just ended.
static int netHandle(int src, const void *rawp, size_t got)
{
    const NetHdr *h = (const NetHdr *)rawp;
    if (got < sizeof(NetHdr) || h->magic != NET_MAGIC || h->ver != NET_VER || h->size != got || src == netMyNode) return 0;
    if (h->type == NPK_BYE) {
        if (netMode == NET_CLIENT && src == UDS_HOST_NETWORKNODEID) { netLost("The host closed the room"); return 1; }
        for (int k = 0; k < MAX_PEERS; k++) if (peers[k].used && peers[k].node == src) netDrop(&peers[k]);
        return 0;
    }
    if (!((h->type == NPK_STATE && got == sizeof(NetState)) || (h->type == NPK_LOOK && got == sizeof(NetLook)) ||
          (h->type == NPK_HOUSE && got == sizeof(NetHouse)))) return 0;
    Peer *p = netPeer(src);
    if (!p) return 0;
    p->heard = osGetTime();
    if (h->type == NPK_STATE) {
        NetState s;
        memcpy(&s, rawp, sizeof(s));
        s.x = netNum(s.x, -500, 500); s.y = netNum(s.y, -50, 100); s.z = netNum(s.z, -500, 500); s.ang = netNum(s.ang, -1000, 1000);
        if (s.area > 4) s.area = 0;
        int snap = !p->hasState || (p->st.flags & NF_HIDDEN) || p->st.area != s.area || fabsf(s.x - p->x) + fabsf(s.z - p->z) > 5.0f;
        p->st = s;
        p->hasState = 1;
        if (snap) { p->x = s.x; p->y = s.y; p->z = s.z; p->ang = s.ang; }
        if (src == UDS_HOST_NETWORKNODEID && s.dayT >= 0 && s.dayT < DAY_LEN) dayT = s.dayT; // the host's clock
        if (p->hasHouse && p->hasLook && uiMode == UI_MULTI && snap) uiBaseDirty = 1;
    } else if (h->type == NPK_HOUSE) {
        NetHouse nh;
        memcpy(&nh, rawp, sizeof(nh));
        int fresh = !p->hasHouse, changed = fresh || memcmp(&p->house, &nh, sizeof(nh)) != 0;
        p->house = nh;
        p->hasHouse = 1;
        if (fresh && uiMode == UI_MULTI) uiBaseDirty = 1; // the Visit button appears
        if (changed && netVisit == p->node) { netShowHouse(&p->house); netMove = NMOVE_UNSTICK; }
    } else {
        NetLook l;
        memcpy(&l, rawp, sizeof(l));
        l.name[NAME_MAX_LEN] = 0;
        lookClean(&l.look);
        if (!p->hasLook) {
            char b[64];
            snprintf(b, sizeof(b), "%s joined!", l.name);
            uiToast(b);
        }
        if (!p->hasLook || memcmp(&p->look, &l.look, sizeof(LookCfg)) != 0) { p->look = l.look; p->bake = 1; }
        if (!p->hasLook || strcmp(p->name, l.name) != 0) {
            snprintf(p->name, sizeof(p->name), "%s", l.name);
            if (uiMode == UI_MULTI) uiBaseDirty = 1;
        }
        p->hasLook = 1;
    }
    return 0;
}

static void netReceive(void)
{
    static u32 raw[UDS_DATAFRAME_MAXSIZE / 4 + 1];
    for (int n = 0; n < 32; n++) { // (a limit, so a flood can never freeze the game)
        size_t got = 0;
        u16 src = 0;
        if (R_FAILED(udsPullPacket(&netBind, raw, sizeof(raw), &got, &src)) || got == 0) break;
        if (netHandle(src, raw, got)) return;
    }
}

// Receive, send, and move the others smoothly. "live" = your character is out in the world right now
static void netUpdate(int live, int area, float x, float y, float z, float ang, float sink, float pitch, int blowing)
{
    if (netMode == NET_OFF) return;
    netTick++;
    netReceive();
    if (netMode == NET_OFF) return;

    if (netTick % 30 == 0) { // who is still connected?
        udsConnectionStatus cs;
        if (R_SUCCEEDED(udsGetConnectionStatus(&cs))) {
            if (netMode == NET_CLIENT && !(cs.node_bitmask & 1)) { netLost("Lost the connection to the room"); return; }
            u64 now = osGetTime();
            for (int k = 0; k < MAX_PEERS; k++) {
                Peer *p = &peers[k];
                if (!p->used) continue;
                int gone = p->node >= 1 && p->node <= 16 && !(cs.node_bitmask & (1 << (p->node - 1)));
                if (gone || (now > p->heard && now - p->heard > NET_TIMEOUT_MS)) {
                    if (netMode == NET_CLIENT && p->node == UDS_HOST_NETWORKNODEID) { netLost("Lost the connection to the room"); return; }
                    netDrop(p);
                }
            }
        }
    }

    // your own news
    if (live) {
        NetState *s = &netMyState;
        memset(s, 0, sizeof(*s));
        s->house = (u32)netHouseNow();
        s->x = x; s->y = y; s->z = z; s->ang = ang; s->area = (u8)area;
        s->jArm = netPack(charJumpArm); s->jLeg = netPack(charJumpLeg); s->swing = netPack(charSwing);
        s->sink = netPack(sink); s->pitch = netPack(pitch);
        for (int p = 0; p < P_N; p++) for (int c = 0; c < 3; c++) s->em[p][c] = netPack(emRot[p][c]);
        if (blowing) s->flags |= NF_BLOW;
        netHaveState = 1;
    } else { // in a menu: you stay where you were, standing still
        netMyState.jArm = netMyState.jLeg = netMyState.swing = 0;
        memset(netMyState.em, 0, sizeof(netMyState.em));
        netMyState.flags = netHaveState ? 0 : NF_HIDDEN;
    }
    if (netTick % NET_SEND_EVERY == 0) {
        netMyState.dayT = dayT;
        netSendRaw(&netMyState, NPK_STATE, sizeof(netMyState));
    }

    // your name and character (not read while a menu is trying things on)
    if ((uiMode == UI_PLAY || uiMode == UI_TITLE || uiMode == UI_MULTI || uiMode == UI_QUIT || uiMode == UI_HELP || uiMode == UI_DAILY || uiMode == UI_GAMES || uiMode == UI_GEMS || uiMode == UI_SEEDS || uiMode == UI_BAR || uiMode == UI_CARS) && netTick % 10 == 1) {
        NetLook l;
        memset(&l, 0, sizeof(l));
        snprintf(l.name, sizeof(l.name), "%s", profName);
        lookGet(&l.look);
        if (strcmp(l.name, netMyLook.name) != 0 || memcmp(&l.look, &netMyLook.look, sizeof(LookCfg)) != 0) { netMyLook = l; netSendLook = 1; }
    }
    if (netMyLook.name[0] && (netSendLook || netTick % NET_LOOK_EVERY == 0) && netTick % NET_SEND_EVERY == 1) {
        netSendRaw(&netMyLook, NPK_LOOK, sizeof(netMyLook));
        netSendLook = 0;
    }

    // your house (your own one, even while you are visiting somebody)
    if (netTick % 30 == 7) {
        NetHouse nh;
        if (netVisit) nh = netOwnHouse; else netPackHouse(&nh);
        memcpy(&nh.h, &netMyHouse.h, sizeof(NetHdr));
        if (memcmp(&nh, &netMyHouse, sizeof(nh)) != 0) { netMyHouse = nh; netSendHouse = 1; }
    }
    if (netTick % 30 == 8 && (netSendHouse || netTick % NET_HOUSE_EVERY == 8)) {
        netSendRaw(&netMyHouse, NPK_HOUSE, sizeof(netMyHouse));
        netSendHouse = 0;
    }
    if (netMode == NET_HOST && netTick % 60 == 0) netAdvertise();

    // ease the others towards their newest position
    for (int k = 0; k < MAX_PEERS; k++) {
        Peer *p = &peers[k];
        if (!p->used || !p->hasState) continue;
        p->x += (p->st.x - p->x) * 0.3f;
        p->y += (p->st.y - p->y) * 0.45f;
        p->z += (p->st.z - p->z) * 0.3f;
        float d = fmodf(p->st.ang - p->ang, 2 * CPI);
        if (d > CPI) d -= 2 * CPI;
        if (d < -CPI) d += 2 * CPI;
        p->ang += d * 0.35f;
        if (p->blowCool > 0) p->blowCool--;
        if ((p->st.flags & NF_BLOW) && netSameSpace(p, area) && p->blowCool == 0) { // their bubbles
            blowBubbles(p->x, p->y + 2.0f - p->st.sink * 0.001f, p->z, p->ang);
            p->blowCool = 16;
        }
    }
}

// Rebuilds a visited house and lights the other players' characters into their own buffers. Call only while the GPU is idle (just after C3D_FrameBegin).
static void netBake(void)
{
    if (netHouseDirty) { // a different house (or a change to the one you are visiting): build it again
        netHouseDirty = 0;
        rebuildHouse();
        rebuildInterior();
        for (int i = 0; i < MAX_PLACED; i++) slotDirty[i] = 1;
        stampDirty();
    }
    for (int k = 0; k < MAX_PEERS; k++)
        if (!peers[k].used && npcRt[MAX_NPC + k].vbo) { linearFree(npcRt[MAX_NPC + k].vbo); npcRt[MAX_NPC + k].vbo = NULL; }
    if (uiMode == UI_CHAR || uiMode == UI_SHOP || uiMode == UI_NPC) return; // those screens are using your character mesh
    for (int k = 0; k < MAX_PEERS; k++) {
        Peer *p = &peers[k];
        if (!p->used || !p->bake) continue;
        LookCfg mine;
        lookGet(&mine);
        lookSet(&p->look);
        charBuildWear(); // borrow your character's mesh...
        if (!npcBake(MAX_NPC + k)) uiToast("Not enough memory to show a player");
        lookSet(&mine);
        charBuildWear(); // ...and give it back
        charDirty = 1;
        p->bake = 0;
        break; // one per frame
    }
}

static void netDrawAll(const C3D_Mtx *view, int area, float px, float pz)
{
    int any = 0;
    for (int k = 0; k < MAX_PEERS; k++) {
        const Peer *p = &peers[k];
        const NpcRt *rt = &npcRt[MAX_NPC + k];
        if (!p->used || !p->hasLook || !p->hasState || !rt->vbo || (p->st.flags & NF_HIDDEN) || !netSameSpace(p, area)) continue;
        float dx = p->x - px, dz = p->z - pz, nd = gfxLow ? 25.0f : 45.0f;
        if (dx * dx + dz * dz > nd * nd) continue;
        if (!area && !inView(p->x, p->z, 2.5f)) continue;

        // lend the drawing code this player's shape and pose for a moment
        PartCfg keep[P_N];
        float keepEm[P_N][3], keepSwing = charSwing, keepArm = charJumpArm, keepLeg = charJumpLeg;
        memcpy(keep, pcfg, sizeof(pcfg));
        memcpy(keepEm, emRot, sizeof(emRot));
        memcpy(pcfg, p->look.part, sizeof(pcfg));
        for (int a = 0; a < P_N; a++) for (int c = 0; c < 3; c++) emRot[a][c] = p->st.em[a][c] * 0.001f;
        charSwing = p->st.swing * 0.001f; charJumpArm = p->st.jArm * 0.001f; charJumpLeg = p->st.jLeg * 0.001f;

        npcUseBuf(rt->vbo);
        C3D_Mtx root, pm[P_N];
        heroMatrix(&root, view, p->x, p->y, p->z, p->ang, p->st.sink * 0.001f, p->st.pitch * 0.001f);
        for (int a = 0; a < P_N; a++) partMatrix(&pm[a], &root, a);
        float tt = (float)(osGetTime() % 600000) * 0.001f;
        for (int i = 0; i < rt->np; i++) {
            const NpcPiece *q = &rt->pc[i];
            C3D_Mtx mm;
            Mtx_Copy(&mm, &pm[(int)q->part]);
            if (q->wslot == W_BUDDY) Mtx_Translate(&mm, 0.020f * sinf(tt * 1.3f + 1.0f), 0.055f * sinf(tt * 2.1f), 0.018f * cosf(tt * 1.7f), true);
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, gUView, &mm);
            C3D_DrawArrays(GPU_TRIANGLES, q->out0, q->ni);
        }
        memcpy(pcfg, keep, sizeof(pcfg));
        memcpy(emRot, keepEm, sizeof(emRot));
        charSwing = keepSwing; charJumpArm = keepArm; charJumpLeg = keepLeg;
        any = 1;
    }
    if (any) npcUseBuf(vbo); // back to the world's buffer
}

// ---- Boot progress bar (bottom screen): the game used to show two black screens while it loaded, and a hang looked like a crash.
// The bar grows with every start-up step. If it stops growing, the step it stopped at is the one that hangs (see the numbers in main).
static void __attribute__((unused)) bootMark(int step, int total)
{
    u16 fw, fh;
    u8 *fb = gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, &fw, &fh);
    if (!fb) return;
    static const unsigned char dg[10][5] = {{7,5,5,5,7},{2,6,2,2,7},{7,1,7,4,7},{7,1,7,1,7},{5,5,7,1,1},{7,4,7,1,7},{7,4,7,5,7},{7,1,2,2,2},{7,5,7,5,7},{7,5,7,1,7}};
    int barEnd = 20 + (280 * (step > total ? total : step)) / total;
    int d2 = (step / 100) % 10, d1 = (step / 10) % 10, d0 = step % 10;
    for (int col = 0; col < 320; col++)
        for (int row = 0; row < 240; row++) {
            int y = 239 - row;
            int inBar = y >= 150 && y < 174 && col >= 20 && col < 300;
            u8 b = 90, g = 40, r = 0; // dark blue background
            if (inBar) { if (col < barEnd) { b = 80; g = 230; r = 140; } else { b = 150; g = 90; r = 30; } }
            if (y >= 50 && y < 90) { // the step number, big white digits (so a photo of the screen says exactly where it stopped)
                int dy = (y - 50) / 8;
                for (int k = 0; k < 3; k++) {
                    int x0 = 96 + k * 48, dx = (col - x0) / 8;
                    if (col >= x0 && col < x0 + 24 && (dg[k == 0 ? d2 : k == 1 ? d1 : d0][dy] & (4 >> dx))) { b = g = r = 255; }
                }
            }
            u8 *p = fb + (col * 240 + row) * 3;
            p[0] = b; p[1] = g; p[2] = r;
        }
    GSPGPU_FlushDataCache(fb, 320 * 240 * 3);
    gfxFlushBuffers();
    gfxSwapBuffers();
    gspWaitForVBlank();
}
int main(void)
{
    osSetSpeedupEnable(true); // New 3DS: use the faster CPU if allowed (does nothing on Old 3DS)
    gfxInitDefault();
    gfxSetDoubleBuffering(GFX_BOTTOM, false); // we draw the touch screen ourselves
    C3D_Init(C3D_DEFAULT_CMDBUF_SIZE * 2);

    // Standard = 400x240. HD = drawn at 400x480 and shrunk by the GPU when it is shown.
    C3D_RenderTarget *targetSD = C3D_RenderTargetCreate(240, 400, GPU_RB_RGBA8, GPU_RB_DEPTH24_STENCIL8);
    C3D_RenderTarget *targetHD = C3D_RenderTargetCreate(480, 400, GPU_RB_RGBA8, GPU_RB_DEPTH24_STENCIL8);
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
    DVLB_s *dvlbTex = DVLB_ParseFile((u32 *)shader_tex_shbin, shader_tex_shbin_size);
    shaderProgram_s programTex;
    shaderProgramInit(&programTex);
    shaderProgramSetVsh(&programTex, &dvlbTex->DVLE[0]);
    int uProj = shaderInstanceGetUniformLocation(program.vertexShader, "projection");
    int uView = shaderInstanceGetUniformLocation(program.vertexShader, "modelView");
    gUView = uView;
    int uTint = shaderInstanceGetUniformLocation(program.vertexShader, "tint");

    C3D_AttrInfo *attr = C3D_GetAttrInfo();
    AttrInfo_Init(attr);
    AttrInfo_AddLoader(attr, 0, GPU_FLOAT, 3);
    AttrInfo_AddLoader(attr, 1, GPU_FLOAT, 3);

    vbo = (Vertex *)linearAlloc(MAXVERTS * sizeof(Vertex));
    if (!vbo) {
        consoleInit(GFX_BOTTOM, NULL);
        printf("Not enough memory to build the world.\nNeeded %u KB of linear memory, only %u KB free.\nPress START to quit.",
               (unsigned)(MAXVERTS * sizeof(Vertex) / 1024), (unsigned)(linearSpaceFree() / 1024));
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
    dailyLoad();
    gdLoad();
    raceLoad();
    carGiveSlot(); // your Bubble Car goes on the hotbar if you own it
    loadChar();
    loadHouse(); // your House Builder choices (before the world is built)
    buildScene();
    loadTrees();
    buildStars();
    buildBubble();
    buildDrop();
    buildBallDyn();
    buildCarSeat();
    buildRaceRing();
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
    Mtx_PerspTilt(&proj, C3D_AngleFromDegrees(55.0f), C3D_AspectRatioTop, 0.1f, 300.0f, false); // (far enough for the skyline and the land under it)
    float px = 0, pz = 2, angle = 0, shaded = 0, step = 0;
    float jump = 0, speed = 0, t = 0;
    int inside = 0, quit = 0;
    int tfNow = 0, tfWas = 0, tfFirst = 0, tfSvIn = 0; // title fly-through: on now / was on / first frame / where you really stand meanwhile
    float tfSvX = 0, tfSvZ = 2, tfSvA = 0, tfCamH = 2.4f;
    float rideLift = 0, carCY = 0, carTop = 0; // Bubble Car: how far it lifts you, and its middle and top above the ground
    for (int i = 0; i < BUBBLES; i++) spawn(i, px, pz);

    musicInit(); // background music FIRST: its memory is set aside before the wallpaper pictures, the NPCs and the posters can take it

    // Your saved room (or the starter room), then the touch screen
    if (!loadRoom()) defaultRoom();
    rebuildInterior();
    for (int i = 0; i < MAX_PLACED; i++) slotDirty[i] = 1;
    stampDirty();
    npcLoadAll(); // the NPCs you placed last time
    uiInit();

    while (aptMainLoop() && !quit) {
        if (netJob != NJOB_NONE) netRunJob();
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
        if (bactJump > 0 && uiMode == UI_PLAY) { pressed = held = released = 0; mx = mz = 0; } // frozen while it has you

        // House Builder: the camera goes out to your house; everything is put back when you leave
        {
            static int wasBuild = 0, svInside = 0;
            static float svPx, svPz, svAngle, svYaw, svYawT, svPitch, svPitchT, svDist, svDistT;
            if (uiMode == UI_BUILD && !wasBuild) {
                wasBuild = 1;
                svPx = px; svPz = pz; svAngle = angle; svInside = inside;
                svYaw = camYaw; svYawT = camYawT; svPitch = camPitch; svPitchT = camPitchT; svDist = camDist; svDistT = camDistT;
                inside = 0; px = HX; pz = HZ; // the camera orbits the house (you are hidden meanwhile)
                camYaw = camYawT = 0.5f; camPitch = camPitchT = 0.3f; camDist = camDistT = 32.0f;
            } else if (uiMode != UI_BUILD && wasBuild) {
                wasBuild = 0;
                px = svPx; pz = svPz; angle = svAngle; inside = svInside;
                camYaw = svYaw; camYawT = svYawT; camPitch = svPitch; camPitchT = svPitchT; camDist = svDist; camDistT = svDistT;
            }
        }

        // Title screen: the camera flies through the park. The character's real place is kept and put back when the title is left.
        if (!tfWas && (uiMode == UI_TITLE || (uiMode == UI_MULTI && netFromTitle))) { tfSvX = px; tfSvZ = pz; tfSvA = angle; tfSvIn = inside; inside = 0; tfFirst = 1; }

        raceHop = 0;
        if (raceState && uiMode == UI_PLAY) { // racing: A only hops, START leaves, nothing else gets in the way
            if (pressed & KEY_START) raceReq = 1;
            if (raceState == RACE_DONE) {
                if (pressed & KEY_A) raceReq = 2;
                if (pressed & KEY_B) raceReq = 1;
            } else if (raceState == RACE_RUN && (pressed & KEY_A)) raceHop = 1;
            pressed &= ~(u32)(KEY_START | KEY_A | KEY_B | KEY_X);
            held &= ~(u32)KEY_X;
            if (raceState != RACE_RUN) mx = mz = 0;
        }

        float bob = 0;
        int jumpNow = 0, emoTrig = 0, blowNow = 0, splashNow = 0, npcNear = -1, stoolNear = -1, benchNear = -1;
        jumpNow = raceHop;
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
        } else if (uiMode == UI_CARS) {
            // in the Bubble Car shop: L / R turn the camera, B leaves
            if (held & KEY_L) camYawT += 0.04f;
            if (held & KEY_R) camYawT -= 0.04f;
            camYaw += (camYawT - camYaw) * 0.3f;
            camPitch += (camPitchT - camPitch) * 0.2f;
            camDist += (camDistT - camDist) * 0.2f;
            if (pressed & (KEY_B | KEY_START)) carShopLeave();
        } else if (uiMode == UI_GAMES) {
            // the Games menu: the pad chooses, A picks, B closes
            if (pressed & KEY_LEFT) gmMove(-1);
            if (pressed & KEY_RIGHT) gmMove(1);
            if (pressed & KEY_UP) gmMove(-4);
            if (pressed & KEY_DOWN) gmMove(4);
            if ((pressed & KEY_A) && gmListN) gmPick(gmSel);
            if (pressed & (KEY_B | KEY_START)) gamesClose();
        } else if (uiMode == UI_SEEDS) {
            if (pressed & (KEY_B | KEY_START)) gdShopClose();
        } else if (uiMode == UI_GEMS) {
            gemsInput(pressed);
            gemsTick();
            if (pressed & (KEY_B | KEY_START)) gemsClose();
        } else if (uiMode == UI_BUILD) {
            // House Builder: the pad / L / R / C-stick turn the camera round the house, ZL / ZR or Y zoom, B leaves
            circlePosition cs;
            hidCstickRead(&cs);
            if (mx != 0) camYawT -= mx * 0.05f;
            if (mz != 0) camPitchT -= mz * 0.02f;
            if (held & KEY_L) camYawT += 0.04f;
            if (held & KEY_R) camYawT -= 0.04f;
            if (abs(cs.dx) > 20) camYawT -= cs.dx / 156.0f * 0.05f;
            if (abs(cs.dy) > 20) camPitchT -= cs.dy / 156.0f * 0.03f;
            if (held & KEY_ZL) camDistT -= 0.4f;
            if (held & KEY_ZR) camDistT += 0.4f;
            if (pressed & KEY_Y) camDistT = camDistT < 22.0f ? 32.0f : camDistT < 38.0f ? 42.0f : 18.0f;
            camDistT = clampR(camDistT, 10.0f, 44.0f);
            camPitchT = clampR(camPitchT, 0.02f, 1.3f);
            camYaw += (camYawT - camYaw) * 0.3f;
            camPitch += (camPitchT - camPitch) * 0.2f;
            camDist += (camDistT - camDist) * 0.2f;
            if (pressed & (KEY_B | KEY_START)) houseBuildLeave();
        } else if (uiMode == UI_MULTI && !netFromTitle) {
            if (pressed & (KEY_B | KEY_START)) netCloseScreen();
        } else if (uiMode == UI_TITLE || uiMode == UI_MULTI) {
            // title screen: the camera flies a loop through the park (see tfWp, the route, near titleBegin)
            {
                float fx, fz;
                tfStep(tfFirst, &fx, &fz, &tfCamH, &camYaw, &camPitch);
                tfFirst = 0;
                px = fx; pz = fz;
                camYawT = camYaw; camPitchT = camPitch;
                camDist = camDistT = 4.6f; // (not used while flying: it is what the camera swings out from when you press Start)
            }
            if (uiMode == UI_MULTI) { if (pressed & (KEY_B | KEY_START)) netCloseScreen(); }
            else if (introStep >= 0) { if (pressed & KEY_A) uiActivate(B_INTRO_NEXT); } // (the welcome scene comes first)
            else if (acctOpen) { if (pressed & KEY_A) uiActivate(acctOpen == 1 ? B_ACCT_CREATE : B_ACCT_LOGIN); } // (the account comes first)
            else if (discordOpen) { if (pressed & (KEY_A | KEY_B | KEY_START)) uiActivate(B_DISCORD_CLOSE); }
            else if (pressed & KEY_START) break;
            else if (pressed & KEY_A) titleBegin();
        } else if (uiMode == UI_PLAY) {
            if (pressed & KEY_START) break;
            if (inside == 4) { if (pressed & KEY_X) gdCycle(); }                 // in the garden X changes the seed
            else if (hotItem[hotSel] == IT_BLOWER) { if (held & KEY_X) blowNow = 1; } // X: blow bubbles while holding the blower
            else if (hotItem[hotSel] == IT_NPC) { if (pressed & KEY_X) npcBookOpen(); } // X: open the NPC Book
            else if (hotItem[hotSel] == IT_HOUSE) { if (pressed & KEY_X) houseBuildOpen(); } // X: open the House Builder
            else if (hotItem[hotSel] == IT_CAR) { // X: hop on or off the Bubble Car
                if (pressed & KEY_X) {
                    if (riding) riding = 0;
                    else if (inside) uiToast("Take your Bubble Car outside to ride it");
                    else if (jump <= 0) carRideStart();
                }
            }
            else if (hotItem[hotSel] == IT_TREE) { // X: plant a tree in front of you (or remove the one there)
                if (pressed & KEY_X) {
                    if (inside) uiToast("Trees grow outside");
                    else if (swimming || riding || jump > 0 || benchSeat >= 0) uiToast("Stand on the ground to plant");
                    else treeUse(px, pz, angle);
                }
            }
            else if ((pressed & KEY_X) && swimming) splashNow = 1; // X in the water: splash
            else if ((pressed & KEY_X) && jump <= 0 && benchSeat < 0 && mx == 0 && mz == 0) emoTrig = 1; // X: play an emote
            // Free camera: L/R (or the C-stick) orbit, C-stick up/down tilts, ZL/ZR zoom, Y changes view, SELECT resets
            {
                static int camPre = 0;
                static const float preD[5] = {5.0f, 5.0f, 3.2f, 9.0f, 8.0f}, preP[5] = {0.0f, 0.05f, 0.15f, 0.35f, 0.9f};
                static const char *const preN[5] = {"Camera: normal", "Camera: first person", "Camera: close", "Camera: far", "Camera: high"};
                circlePosition cs;
                hidCstickRead(&cs);
                if (held & KEY_L) camYawT += 0.04f;
                if (held & KEY_R) camYawT -= 0.04f;
                if (abs(cs.dx) > 20) camYawT -= cs.dx / 156.0f * 0.05f;
                if (abs(cs.dy) > 20) camPitchT -= cs.dy / 156.0f * 0.03f;
                if (held & KEY_ZL) camDistT -= 0.12f;
                if (held & KEY_ZR) camDistT += 0.12f;
                if (pressed & KEY_Y) { camPre = (camPre + 1) % 5; camDistT = preD[camPre]; camPitchT = preP[camPre]; uiToast(preN[camPre]); }
                if (pressed & KEY_SELECT) { camPre = 0; camYawT = 0; camDistT = 5.0f; camPitchT = 0; uiToast("Camera reset"); }
                camFP = camPre == 1; // (the second view is first person)
                if (camFP) { // first person: turn all the way round, and look up or down
                    while (camYawT > CPI) { camYawT -= 2 * CPI; camYaw -= 2 * CPI; }
                    while (camYawT < -CPI) { camYawT += 2 * CPI; camYaw += 2 * CPI; }
                    camPitchT = clampR(camPitchT, -0.6f, 0.9f);
                } else if (inside == 3) { // the Backrooms: turn all the way round, but stay close so the camera stays in the corridors
                    camDistT = clampR(camDistT, 2.0f, 3.6f);
                    camPitchT = clampR(camPitchT, 0.0f, 0.2f);
                } else if (inside && inside != 4) { // inside the house the camera can only move a little, so it stays in the room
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
                if (camFP && benchSeat < 0) angle = atan2f(syw, -cyw); // first person: you face where you look
            }
            // Sitting on a plaza bench: B (or the pad) gets you up, and you stay put until then
            if (benchSeat >= 0 && (inside || swimming)) benchSeat = -1;
            if (benchSeat >= 0) {
                if ((pressed & KEY_B) || mx != 0 || mz != 0) benchStand(&px, &pz, &angle);
                mx = 0; mz = 0; wx = 0; wz = 0;
            }
            if (inside == 3 && hideAt >= 0) { mx = 0; mz = 0; wx = 0; wz = 0; } // stay still in the locker
            // Walk with the Circle Pad or D-pad, hold B to run (or turn on Auto-Run)
            float ox = px, oz = pz;
            if (mx != 0 || mz != 0) {
                int running = ((held & KEY_B) != 0) != (autoRun != 0);
                if (inside == 3 && uiMode == UI_PLAY) { // the Backrooms: running tires you out
                    if (bkTired) running = 0;
                    if (running) {
                        bkStam -= 0.0028f; // about 6 seconds of running from full
                        if (bkStam <= 0) { bkStam = 0; bkTired = 1; running = 0; }
                        bkRunNow = 1;
                    }
                }
                float run = running ? 0.13f : 0.07f;
                if (swimming) run = running ? 0.095f : 0.055f; // water slows you down a little
                if (riding) run = running ? 0.24f : 0.15f;     // the Bubble Car glides much faster
                px += wx * run;
                pz += wz * run;
                if (inside == 3) {
                    px = px < -BK_HALF ? -BK_HALF : px > BK_HALF ? BK_HALF : px;
                    pz = pz < -BK_HALF ? -BK_HALF : pz > BK_HALF ? BK_HALF : pz;
                } else if (inside == 2) {
                    px = px < -MI_PX ? -MI_PX : px > MI_PX ? MI_PX : px;
                    pz = pz < MI_ZMIN ? MI_ZMIN : pz > MI_ZMAX ? MI_ZMAX : pz;
                } else if (inside == 4) {
                    // (the fence holds you in, see blockedGarden)
                } else if (inside) {
                    px = px < -ROOM_PX ? -ROOM_PX : px > ROOM_PX ? ROOM_PX : px;
                    float zmax = camFP ? ROOM_ZMAX - 0.15f : ROOM_ZMAX; // (first person: don't put your nose through the front wall)
                    pz = pz < ROOM_ZMIN ? ROOM_ZMIN : pz > zmax ? zmax : pz;
                } else {
                    clampWorld(&px, &pz); // (the world plus the strip out to the beach)
                }
                if (walkBlocked(inside, px, pz, ox, oz)) { // slide along things (and NPCs) instead of walking through them
                    if (!walkBlocked(inside, px, oz, ox, oz)) pz = oz;
                    else if (!walkBlocked(inside, ox, pz, ox, oz)) px = ox;
                    else { px = ox; pz = oz; }
                }
                if (!camFP) angle = atan2f(wx, wz); // (in first person you can walk backwards and sideways)
                step += running ? 0.35f : 0.25f;
                bob = riding ? 0 : fabsf(sinf(step)) * 0.12f; // (no footsteps on the bubble)
            }

            npcNear = npcFindNear(inside, px, pz);
            stoolNear = (!inside && !swimming && !riding) ? stoolFind(px, pz) : -1;
            benchNear = (!inside && !swimming && !riding && benchSeat < 0) ? benchFind(px, pz) : -1;
            // Press A at the front door to go in, on the doormat to go out, next to an NPC to talk, anywhere else to jump
            int here = doorHint(inside, px, pz);
            if (pressed & KEY_A) {
                if (benchSeat >= 0) {
                    benchStand(&px, &pz, &angle); jump = 0; speed = 0; // get up from the bench
                } else if (inside == 3 && hideAt >= 0) {
                    lockerLeave(&px, &pz, &angle); jump = 0; speed = 0;
                } else if (inside == 3 && jump <= 0 && lockerNear(px, pz) >= 0) {
                    lockerEnter(lockerNear(px, pz), &px, &pz); jump = 0; speed = 0;
                    uiToast(bactSawHide ? "It saw you get in!" : "You hold your breath...");
                } else if (inside == 4 && jump <= 0 && gdAtStall(px, pz) == 1) {
                    gdShopOpen();
                } else if (inside == 4 && jump <= 0 && gdAtStall(px, pz) == 2) {
                    gdSell();
                } else if (inside == 4 && jump <= 0 && gdPlotAt(px, pz) >= 0) {
                    gdPlot(gdPlotAt(px, pz));
                } else if (here == 1) {
                    inside = 1; heroInside(&px, &pz, &angle); jump = 0; speed = 0;
                } else if (here == 2) {
                    inside = 0; px = HX + 0.65f * HS; pz = HZ + 3.0f * HS + 0.5f; angle = 0; jump = 0; speed = 0;
                } else if (here == 3) {
                    inside = 2; heroMallIn(&px, &pz, &angle); jump = 0; speed = 0; // into the mall
                } else if (here == 4) {
                    inside = 0; heroMallOut(&px, &pz, &angle); jump = 0; speed = 0; // back out onto the plaza
                } else if (here == 13) {
                    if (inside == 1) { homeFloor = !homeFloor; jump = 0; speed = 0; uiToast(homeFloor ? "Going up" : "Going down"); } // the lift in your house
                    else { mallFloor = !mallFloor; jump = 0; speed = 0; // the lift: up to floor 2 and back down
                    uiToast(mallFloor ? "Going up" : "Going down"); }
                } else if (here == 15) {
                    carShopOpen(); // the Bubble Car Shop
                } else if (here == 12) {
                    outfitShopOpen(); // the Aero Boutique in the mall
                } else if (talkT > 0) {
                    talkT = 0; uiDyn = 1; // close the speech bubble
                } else if (npcNear >= 0) {
                    npcTalk(npcNear);
                } else if (stoolNear >= 0) {
                    barSit(stoolNear, &px, &pz, &angle); jump = 0; speed = 0; // sit on the bar stool
                } else if (benchNear >= 0) {
                    benchSit(benchNear, &px, &pz, &angle); jump = 0; speed = 0; // sit on a plaza bench
                } else if (kbCanKick(inside, px, pz)) {
                    kbKickReq = 1; // kick the beach ball
                } else {
                    jumpNow = 1;
                }
            }
        }

        // The secret way into the Backrooms (keep walking into the patch behind the mall), and the way out
        static int secT = 0;
        if (uiMode == UI_PLAY) {
            if (inside == 0 && !swimming && !riding && jump <= 0.0f && (mx != 0 || mz != 0) && secretPush(px, pz, wz)) secT++;
            else secT = 0;
            int onPad = inside == 0 && !swimming && jump <= 0.0f && domePadHit(px, pz);
            static int wasOnGames = 0; // opens when you step ON it, so closing the menu does not open it again
            int onGames = inside == 0 && !swimming && !riding && jump <= 0.0f && gamesPadHit(px, pz);
            if (onGames && !wasOnGames) { gamesOpen(); speed = 0; benchSeat = -1; }
            wasOnGames = onGames;
            if (secT >= SEC_FRAMES || onPad) {
                bkViaPad = onPad;
                secT = 0; inside = 3; if (bkLevel) bkLevelInit(0); /* you always start on Level 0 */ heroBackIn(&px, &pz, &angle); jump = 0; speed = 0; benchSeat = -1; camYaw = camYawT = 0;
                bkFigReset();
                bactReset();
                bkGameReset();
                uiToast(onPad ? "Teleporting to the Backrooms..." : "You fell out of the world.");
            } else if (inside == 4 && pz > GD_EXIT_Z && fabsf(px) < 1.8f) { // the blue mat: back to the Aero Dome
                inside = 0; px = DOME_X + GAMES_PAD_X; pz = DOME_Z + DOME_PAD_Z + 2.6f; angle = 0; jump = 0; speed = 0; camYaw = camYawT = 0;
            } else if (inside == 3 && almondGot >= ALMOND_N && backExitHit(px, pz)) {
                if (bkLevel == 0) { // the EXIT door of Level 0 leads down to Level 1
                    int recKeep = bkRecT;
                    bkLevelInit(1);
                    heroBackIn(&px, &pz, &angle); jump = 0; speed = 0; camYaw = camYawT = 0;
                    bkFigReset(); bactReset(); bkGameReset(); bkRecT = recKeep;
                    coins = coins > COINS_MAX - ALMOND_PAY ? COINS_MAX : coins + ALMOND_PAY; walletDirty = 1;
                    uiBaseDirty = 1; uiDyn = 1;
                    uiToast("LEVEL 1!  +150 bubbles");
                } else { // the EXIT door of Level 1 is the way out of the Backrooms
                    inside = 0; heroBackOut(&px, &pz, &angle); jump = 0; speed = 0; camYaw = camYawT = 0;
                    coins = coins > COINS_MAX - ALMOND_PAY2 ? COINS_MAX : coins + ALMOND_PAY2; walletDirty = 1;
                    uiToast("You escaped!  +250 bubbles");
                }
            }
        } else secT = 0;
        if (inside == 3 && uiMode == UI_PLAY) { // the Bacteria only lives here, and waits while a menu is open
            {   // the REC timer on the touch screen
                static u64 recLast = 0;
                u64 now = osGetTime();
                u64 d = now - recLast;
                recLast = now;
                if (d > 200) d = 16; // first frame after a menu or a new visit
                int sec0 = bkRecT / 1000;
                bkRecT += (int)d;
                if (bkRecT / 1000 != sec0) uiDyn = 1;
            }
            {   // sprint stamina: refills (about 10 seconds from empty) whenever you are not running
                static int stamPx = -1;
                if (!bkRunNow && bkStam < 1.0f) {
                    bkStam += 0.0017f;
                    if (bkStam > 1.0f) bkStam = 1.0f;
                    if (bkTired && bkStam >= 0.3f) bkTired = 0;
                }
                bkRunNow = 0;
                int px2 = (int)(bkStam * 180.0f) + bkTired;
                if (px2 != stamPx) { stamPx = px2; uiDyn = 1; }
            }
            {   // the EXIT stays locked until you have all the bottles
                static int atDoor = 0;
                int locked = almondGot < ALMOND_N && backExitHit(px, pz);
                if (locked && !atDoor) { uiToast("Locked. Find all the Almond Water."); sfxPlay(lockPcm, LOCK_N); }
                atDoor = locked;
            }
            if (bactJump <= 0 && hideAt < 0 && almondPickUp(px, pz)) {
                if (almondGot >= ALMOND_N) sfxPlay(openPcm, OPEN_N); else sfxPlay(pickPcm, PICK_N); // (the last one also unlocks the door)
                uiToast(almondGot >= ALMOND_N ? "3/3!  The EXIT door is open" : almondGot == 2 ? "Almond Water 2/3" : "Almond Water 1/3");
            }
            int what = bactUpdate(px, pz);
            bkHeartUpdate(px, pz, 1);
            if (what == BACT_SPOTTED) uiToast("Something saw you. RUN!");
            else if (what == BACT_CAUGHT) {
                bactScream();
                uiToast("It got you...");
            } else if (what == BACT_RESPAWN) {
                hideAt = -1; bactSawHide = 0;
                heroBackIn(&px, &pz, &angle); jump = 0; speed = 0; camYaw = camYawT = 0; bkFigReset();
            }
        }
        if (inside != 3) { bactScare = bactJump = bactSawHide = 0; hideAt = -1; bkHeartUpdate(px, pz, 0); }
        else {
            if (hideAt >= 0) { camYaw = camYawT = atan2f(lockNX[hideAt], -lockNZ[hideAt]); camPitch = camPitchT = 0; } // looking out through the slits
            char line[sizeof(bkHintText)];
            if (hideAt >= 0) snprintf(line, sizeof(line), "Hiding...  press A to come out");
            else if (lockerNear(px, pz) >= 0) snprintf(line, sizeof(line), "Press A to hide in the locker");
            else if (almondGot < ALMOND_N) snprintf(line, sizeof(line), "Find the Almond Water: %d/%d", almondGot, ALMOND_N);
            else snprintf(line, sizeof(line), "Got them all!  Find the EXIT door");
            if (strcmp(line, bkHintText)) { memcpy(bkHintText, line, sizeof(line)); uiDyn = 1; }
        }
        if (inside == 4) gdHint(px, pz);
        bkHere = inside == 3;

        // What the touch screen should say, and what it asks for
        uic.score = coins;
        {
            static int walletT = 0; // save the bubbles every few seconds after they change
            if (walletDirty && ++walletT > 300) { saveWallet(); walletT = 0; }
        }
        uic.inside = inside;
        {
            int dh = uiMode == UI_PLAY ? doorHint(inside, px, pz) : 0;
            uic.hint = dh ? dh : (uiMode == UI_PLAY && npcNear >= 0) ? 6 : (uiMode == UI_PLAY && stoolNear >= 0) ? 8 : (uiMode == UI_PLAY && benchSeat >= 0) ? 10 : (uiMode == UI_PLAY && benchNear >= 0) ? 9 : (uiMode == UI_PLAY && swimming) ? 7 : 0;
            uic.npc = uic.hint == 6 ? npcNear + 1 : 0;
        }
        musicUpdate();
        int act = uiFrame(pressed, held, released, touch.px, touch.py);
        if (act == ACT_QUIT) quit = 1;
        else if (act == ACT_START) titleBegin();
        else if (act == ACT_ENTER) { inside = 1; heroInside(&px, &pz, &angle); jump = 0; speed = 0; }
        else if (act == ACT_EXIT) {
            if (inside == 2) { inside = 0; heroMallOut(&px, &pz, &angle); }
            else if (inside == 4) { inside = 0; px = DOME_X + GAMES_PAD_X; pz = DOME_Z + DOME_PAD_Z + 2.6f; angle = 0; camYaw = camYawT = 0; }
            else if (inside == 3) uiToast("That does not work here. Find the door."); // no shortcut out
            else { inside = 0; px = HX + 0.65f * HS; pz = HZ + 3.0f * HS + 0.5f; angle = 0; }
            jump = 0; speed = 0;
        }
        else if (act == ACT_CUSTOMIZE && inside >= 3) uiToast("Your house is very far away.");
        else if (act == ACT_CUSTOMIZE) {
            inside = 1; heroInside(&px, &pz, &angle); jump = 0; speed = 0;
            editBegin();
        } else if (act == ACT_EDIT_DONE) { inside = 1; heroInside(&px, &pz, &angle); }
        else if (act == ACT_STAND) barStand(&px, &pz, &angle);

        {   // left the title (Start, A, ...): the character is back where it was, and the camera swings round behind it
            int tf2 = uiMode == UI_TITLE || (uiMode == UI_MULTI && netFromTitle);
            if (tfWas && !tf2) { px = tfSvX; pz = tfSvZ; angle = tfSvA; inside = tfSvIn; }
            tfWas = tfNow = tf2;
        }

        if (gdGo) { // picked Aero Garden in the Games menu
            gdGo = 0; gdEnter();
            inside = 4; px = 0; pz = 4.5f; angle = (float)M_PI; jump = 0; speed = 0; benchSeat = -1;
            camYaw = camYawT = 0; camDist = camDistT = 6.0f; camPitch = camPitchT = 0.35f;
            uiToast("Welcome to Aero Garden!");
        }
        if (raceGo || (raceState && raceReq == 2)) { // picked Bubble Race in the Games menu, or "Race again"
            raceGo = 0; raceReq = 0; inside = 0; jump = 0; speed = 0; benchSeat = -1;
            raceBegin(&px, &pz, &angle);
            carRideStart();
            camYaw = camYawT = atan2f(sinf(angle), -cosf(angle));
            camDist = camDistT = 10.0f; camPitch = camPitchT = 0.28f;
        }
        if (raceState && raceReq == 1) { // leave: back in front of the Games pad
            raceEnd();
            riding = 0; rideAmt = 0; jump = 0; speed = 0;
            inside = 0; px = DOME_X + GAMES_PAD_X; pz = DOME_Z + DOME_PAD_Z + 2.6f; angle = 0;
            camYaw = camYawT = 0; camDist = camDistT = 5.0f; camPitch = camPitchT = 0;
        }
        raceReq = 0;
        if (raceState && (inside || !riding)) raceEnd(); // (something else moved you)
        if (raceState && uiMode == UI_PLAY) {
            raceTick(px, pz);
            raceMeX = px; raceMeZ = pz;
            if (raceState == RACE_RUN && mz < -0.2f) { // the camera swings round behind you as you steer
                float d = atan2f(sinf(angle), -cosf(angle)) - camYawT;
                while (d > CPI) d -= 2 * CPI;
                while (d < -CPI) d += 2 * CPI;
                camYawT += d * 0.04f;
            }
        }
        if (inside) { riding = 0; rideAmt = 0; } // (the Bubble Car waits outside)

        if (netPlaceMe && uiMode == UI_PLAY) { // just after joining: everybody starts side by side, not inside each other
            if (!inside) px = ((netMyNode >= 1 ? netMyNode : 1) - 1) * 1.4f;
            netPlaceMe = 0;
        }

        if (netMove != NMOVE_NONE && uiMode == UI_PLAY) {
            if (netMove == NMOVE_VISIT) { inside = 1; heroInside(&px, &pz, &angle); jump = 0; speed = 0; benchSeat = -1; camYawT = 0; }
            else if (inside == 1 && (netMove == NMOVE_HOME || blockedIn(px, pz))) { heroInside(&px, &pz, &angle); jump = 0; speed = 0; } // (never stuck inside furniture)
            netMove = NMOVE_NONE;
        }

        if (inside != 2) { mallFloor = 0; mallLiftY = 0; } // (the mall always starts on its ground floor)
        else { float tgt = mallFloor ? MALL_UP : 0.0f; mallLiftY += (tgt - mallLiftY) * 0.08f; if (fabsf(tgt - mallLiftY) < 0.02f) mallLiftY = tgt; } // the lift glides
        if (inside != 1 || uiMode == UI_EDIT) { homeFloor = 0; homeLiftY = 0; } // (your house always starts on its ground floor, and you decorate that one)
        else { float tgt = homeFloor ? HOME_UP : 0.0f; homeLiftY += (tgt - homeLiftY) * 0.08f; if (fabsf(tgt - homeLiftY) < 0.02f) homeLiftY = tgt; } // the lift glides
        float gh = inside == 2 ? mallLiftY : inside == 4 ? 0.0f : inside ? homeLiftY : height(px, pz);
        float ground_y = gh;

        // Press A to jump
        if (jumpNow && jump <= 0) speed = 0.2f;
        jump += speed;
        speed -= 0.01f;
        if (jump <= 0) { jump = 0; speed = 0; }
        if (jump > 0) bob = 0;
        if (!inside) bendGrass(px, pz, jump);
        // First person: only while you are walking about (the character, shop, bar and building screens still show you)
        fpNow = camFP && !(inside == 3 && hideAt >= 0)
             && (uiMode == UI_PLAY || uiMode == UI_HELP || uiMode == UI_DAILY || uiMode == UI_GAMES || uiMode == UI_GEMS || uiMode == UI_SEEDS || uiMode == UI_QUIT || (uiMode == UI_MULTI && !netFromTitle));
        {   // gone through a door, sat down, or been moved: look the way you are now facing
            static int lastIn = 0, lastSeat = -1;
            static float lastX = 0, lastZ = 2;
            if (fpNow && (inside != lastIn || benchSeat != lastSeat || camDist2(px, pz, lastX, lastZ) > 1.0f)) {
                camYaw = camYawT = atan2f(sinf(angle), -cosf(angle));
                camPitch = camPitchT = 0.05f;
            }
            lastIn = inside; lastSeat = benchSeat; lastX = px; lastZ = pz;
        }
        // The pool water and the fountain move - but only while you can see them, and half as often when they are far away
        cullSetup(px, pz, camYaw, camPitch, tfNow ? 0.0f : camDist);
        {
            static int waterTick = 0;
            waterTick++;
            int scene = !inside && uiMode != UI_CHAR && uiMode != UI_SHOP && uiMode != UI_NPC;
            float bd = camDist2(BEACH_X, BEACH_Z, px, pz), pd = camDist2(PZ_X, PZ_Z, px, pz);
            int every = gfxLow ? 3 : 2; // far away (and on Low) the water moves less often
            if (scene && bd < (gfxLow ? 45.0f : 60.0f) * (gfxLow ? 45.0f : 60.0f) && bpWater >= 0 && (inView(bpX[bpWater], bpZ[bpWater], bpR[bpWater]) || inView(bpX[bpFall], bpZ[bpFall], bpR[bpFall]))
                && ((!gfxLow && bd < 32.0f * 32.0f) || waterTick % every == 0))
                beachWater(t, px, pz);
            if (scene && pd < 48.0f * 48.0f && inView(PZ_X, PZ_Z, 5.0f) && ((!gfxLow && pd < 26.0f * 26.0f) || waterTick % every == 1))
                plazaWater(t, px, pz);
            {
                float gd = camDist2(GLOBE_X + GL_COLX, GLOBE_Z, px, pz);
                if (scene && globeCount > 0 && gd < 70.0f * 70.0f && inView(GLOBE_X + 1.0f, GLOBE_Z, GL_R + 6.0f) && ((!gfxLow && gd < 40.0f * 40.0f) || waterTick % every == 0))
                    globeUpdate(t);
            }
        }

        // Pop the bubbles you touch; bubbles follow you around the world
        t += 0.05f;
        for (int i = 0; i < BUBBLES && !inside && uiMode != UI_TITLE && !(uiMode == UI_MULTI && netFromTitle) && uiMode != UI_CHAR && uiMode != UI_SHOP && uiMode != UI_NPC && uiMode != UI_BAR && uiMode != UI_BUILD && uiMode != UI_CARS; i++) {
            float dx = bx[i] - px, dz = bz[i] - pz;
            if (dx * dx + dz * dz > 400) { spawn(i, px, pz); continue; }
            float rise = height(bx[i], bz[i]) + bh[i] - ground_y - jump - rideLift;
            if (dx * dx + dz * dz < (riding ? CAR_R * CAR_R : 0.9f) && rise > -0.3f - rideLift && rise < 3.2f) { // (on the Bubble Car the bubble under you pops them too)
                if (coins < COINS_MAX) coins++;
                walletDirty = 1;
                dailyAdd(DK_POP, 1);
                spawn(i, px, pz);
            }
        }

        // Bubble blower: a burst every few frames while X is held
        {
            static int blowCool = 0;
            if (blowCool > 0) blowCool--;
            if (blowNow && blowCool <= 0) { blowBubbles(px, ground_y + jump + bob + 2.0f - swimSink + rideLift, pz, angle); blowCool = 16; dailyAdd(DK_BLOW, 1); }
            blowUpdate(t);
        }

        {   // NPCs live while you play (not while decorating or customizing); a speech bubble ends when you walk away
            int npcArea = inside;
            int npcLive = uiMode == UI_PLAY || uiMode == UI_HELP || uiMode == UI_DAILY || uiMode == UI_GAMES || uiMode == UI_GEMS || uiMode == UI_SEEDS || uiMode == UI_QUIT || uiMode == UI_BAR || uiMode == UI_CARS || (uiMode == UI_MULTI && !netFromTitle);
            if (inside == 1) wpPrepare(); else wpRelease(); // (the wallpaper pictures only sit in memory while you are in your room)
            if (inside != 2) posterRelease();               // (and the mall posters only while you are in the mall)
            { static int musRetry = 0; if (musWhy == 2 && ++musRetry == 90) { musWhy = 0; musicInit(); } } // (no memory for the music at the start: try once more now that the pictures are gone)
            mannUpdate(inside);
            if (npcLive) npcUpdate(npcArea, px, pz);
            if (talkT > 0) {
                float tdx = talkNpc >= 0 && talkNpc < npcN ? npcRt[talkNpc].x - px : 99, tdz = talkNpc >= 0 && talkNpc < npcN ? npcRt[talkNpc].z - pz : 99;
                if (!npcLive || talkNpc < 0 || talkNpc >= npcN || npcRec[talkNpc].area != npcArea || tdx * tdx + tdz * tdz > 3.6f * 3.6f) { talkT = 0; uiDyn = 1; }
            }
        }
        // Redraw any furniture that moved, and the glow around the piece you hold
        stampDirty();
        if (uiMode == UI_EDIT) stampRing(t);

        dailyFrame(inside, px, pz, jump);
        emoteUpdate(emoTrig, uiMode != UI_PLAY || swimming || benchSeat >= 0 || riding ? 2 : (mx != 0 || mz != 0 || jumpNow || jump > 0));
        // Sitting at the beach bar: lowered onto the stool, legs forward, hands resting on the counter
        barSitAmt += ((uiMode == UI_BAR ? 1.0f : 0.0f) - barSitAmt) * 0.25f;
        if (barSitAmt < 0.01f) barSitAmt = 0;
        if (barSitAmt > 0) {
            emRot[P_LLEG][0] = emRot[P_RLEG][0] = -1.2f * barSitAmt;
            emRot[P_LARM][0] = emRot[P_RARM][0] = -0.5f * barSitAmt;
        }
        // Sitting on a plaza bench: lowered onto the seat, legs out in front, hands on the knees
        benchSitAmt += (((uiMode == UI_PLAY && benchSeat >= 0) ? 1.0f : 0.0f) - benchSitAmt) * 0.25f;
        if (benchSitAmt < 0.01f) benchSitAmt = 0;
        if (benchSitAmt > 0) {
            emRot[P_LLEG][0] = emRot[P_RLEG][0] = -1.35f * benchSitAmt;
            emRot[P_LARM][0] = emRot[P_RARM][0] = -0.45f * benchSitAmt;
        }
        float sitLift = barSitAmt * (stoolSeatY() - ground_y - 0.45f)
                      + benchSitAmt * (plazaY + 0.07f * PZ_K + PZ_SEAT_TOP - ground_y - 0.45f);
        // The Bubble Car: it grows under you when you hop on, floats and bobs, and you sit on its seat with your hands on the bar
        {
            static int wasRiding = 0;
            if (riding != wasRiding) { // a little burst of bubbles as it appears or pops
                for (int k = 0; k < 4; k++) blowBubbles(px, ground_y + jump + 1.0f + rideLift * 0.5f, pz, angle + k * 1.5708f);
                wasRiding = riding;
                uiDyn = 1;
            }
            rideAmt += ((riding ? 1.0f : 0.0f) - rideAmt) * 0.16f;
            if (!riding && rideAmt < 0.01f) rideAmt = 0;
            int gliding = riding && uiMode == UI_PLAY && (mx != 0 || mz != 0);
            float k = rideAmt, bobv = 0.12f * sinf(t * 2.2f);
            carCY = k * (CAR_HOVER + CAR_R + bobv);
            carTop = carCY + CAR_R * k;
            rideLift = carTop + (0.08f - 0.45f) * k;
            if (k > 0) {
                emRot[P_LLEG][0] = -1.35f * k;
                emRot[P_RLEG][0] = -1.35f * k;
                emRot[P_LARM][0] = -1.05f * k;
                emRot[P_RARM][0] = -1.05f * k;
                emRot[P_LARM][2] -= 0.15f * k;
                emRot[P_RARM][2] += 0.15f * k;
                emRot[P_BODY][0] += (gliding ? 0.10f : 0.0f) * k; // lean into the ride
            }
            sitLift += rideLift;
        }

        // On the character screens the character is alive: it breathes, shifts its weight, looks around and now and then waves
        static float idleT = 0;
        float idleBob = 0, idleSX = 1.0f, idleSY = 1.0f;
        idleT += 1.0f / 60.0f;
        if (uiMode == UI_CHAR || uiMode == UI_SHOP) {
            float it = idleT, br = sinf(it * 2.1f), w = sinf(it * 0.45f);
            idleSY = 1.0f + 0.016f * br; // the chest rises and falls
            idleSX = 1.0f - 0.006f * br;
            idleBob = 0.0f;
            if (!chWalk) {
                float look = sinf(it * 0.37f) * sinf(it * 0.61f + 1.0f);
                emRot[P_BODY][2] += 0.025f * w;
                emRot[P_BODY][0] += 0.012f * br;
                emRot[P_HEAD][1] += 0.45f * look;
                emRot[P_HEAD][2] += 0.07f * sinf(it * 0.53f + 2.0f);
                emRot[P_HEAD][0] += 0.05f * sinf(it * 0.29f) - 0.02f * br;
                emRot[P_LARM][2] -= 0.05f + 0.035f * br + 0.03f * w;
                emRot[P_RARM][2] += 0.05f + 0.035f * br - 0.03f * w;
                emRot[P_LARM][0] += 0.10f * sinf(it * 0.8f + 1.0f);
                emRot[P_RARM][0] += 0.10f * sinf(it * 0.8f + 4.0f);
                emRot[P_LLEG][0] += 0.03f * w;
                emRot[P_RLEG][0] -= 0.03f * w;
                float cyc = fmodf(it, 9.0f);          // every nine seconds: a little wave
                if (cyc > 6.2f && cyc < 8.6f) {
                    float k = smooth01(fminf((cyc - 6.2f) / 0.4f, (8.6f - cyc) / 0.4f));
                    emRot[P_RARM][2] += (2.3f + 0.35f * sinf(it * 9.0f)) * k;
                    emRot[P_HEAD][2] += 0.10f * k;
                }
                float cy2 = fmodf(it + 4.0f, 14.0f);  // and a tiny happy hop every fourteen seconds
                if (cy2 < 0.7f) idleBob = sinf(CPI * cy2 / 0.7f) * 0.18f;
            }
        }

        // The camera follows the character - or looks down at the whole room while decorating
        int editing = uiMode == UI_EDIT, charMode = uiMode == UI_CHAR || uiMode == UI_SHOP || uiMode == UI_NPC;
        float dpx = charMode ? 0 : px, dpz = charMode ? 0 : pz, dgy = charMode ? 0 : ground_y;
        {
            int moving = uiMode == UI_PLAY && (mx != 0 || mz != 0);
            int fast = ((held & KEY_B) != 0) != (autoRun != 0);
            if (!charMode && !editing && uiMode != UI_BUILD && !tfNow) swimUpdate(inside, px, pz, angle, rideAmt > 0.3f ? fmaxf(jump, 1.0f) : jump, moving, fast, splashNow, t); // (the Bubble Car floats over the pool)
            dropUpdate();
            if (!tfNow) kbUpdate(inside, px, pz); // (the camera flying over the beach does not kick the ball)
        }
        bob *= 1.0f - swimAmt; // no footstep bounce in the water
        float dang = charMode ? chAngle : angle + emYaw, dbob = charMode ? idleBob : bob + emBob, djump = charMode ? 0 : jump + sitLift;
        float dsink = charMode ? 0 : swimSink, dpitch = charMode ? 0 : swimPitch;
        static float swingAmt = 0; // eases in when you start walking, out when you stop
        swingAmt += (((mx != 0 || mz != 0) && uiMode == UI_PLAY && jump <= 0 && !riding ? 1.0f : 0.0f) - swingAmt) * 0.25f;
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
        {   // multiplayer: swap news with the others
            int live = uiMode == UI_PLAY || uiMode == UI_HELP || uiMode == UI_DAILY || uiMode == UI_GAMES || uiMode == UI_GEMS || uiMode == UI_SEEDS || uiMode == UI_QUIT || uiMode == UI_BAR || uiMode == UI_CARS || (uiMode == UI_MULTI && !netFromTitle);
            netUpdate(live, inside, px, ground_y + bob + emBob + jump + sitLift, pz, angle + emYaw, swimSink, swimPitch, blowNow);
        }
        float camUse = tfNow || fpNow ? 0.0f : inside == 3 ? (hideAt >= 0 ? 0.0f : backCamDist(px, pz, camYaw, camPitch, camDist)) : camDist; // (in the Backrooms walls push the camera in)
        // First person: the camera sits at your eyes, and follows jumps, steps, seats, the Bubble Car and the water
        fpEyeH = SWIM_PIVOT + (EYE_Y - SWIM_PIVOT) * cosf(dpitch) + djump + dbob * 0.5f - dsink;
        float bbDist = tfNow || fpNow ? 0.0f : camDist; // where the camera is, for the see-through bubbles that turn towards it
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
            Mtx_Translate(&view, 0.0f, 0.0f, -camUse, true);
            Mtx_RotateX(&view, camPitch, true);
            Mtx_RotateY(&view, camYaw, true);
            float lookY = tfNow ? ground_y + tfCamH : fpNow ? ground_y + fpEyeH : 2.4f + ground_y + rideLift * 0.75f - swimAmt * 0.8f + (uiMode == UI_BUILD ? 5.5f : 0.0f); // (a bit lower while you swim; up at the roof in the House Builder)
            Mtx_Translate(&view, -px, -lookY, -pz, true);
        }

        if (gfxHD && !targetHD) { gfxHD = 0; uiBaseDirty = 1; uiToast("HD needs more video memory"); }
        if (gfxHD != gfxApplied) {
            target = gfxHD ? targetHD : targetSD;
            C3D_RenderTargetSetOutput(target, GFX_TOP, GFX_LEFT, gfxHD ? TRANSFER_FLAGS_HD : TRANSFER_FLAGS);
            gfxApplied = gfxHD;
        }

        // Day and night: the clock runs on, and the light outside changes colour
        dayT += 1.0f / 60.0f;
        if (dayT >= DAY_LEN) dayT -= DAY_LEN;
        float lr, lg, lb, night;
        dayLight(&lr, &lg, &lb, &night);
        int outdoors = !(uiMode == UI_CHAR || uiMode == UI_SHOP || uiMode == UI_NPC) && !inside;
        if (!outdoors) { lr = lg = lb = 1.0f; night = 0; } // indoors and on the character screens the lights are on
        u32 clearCol = ((u32)(0x00 * lr) << 24) | ((u32)(0x6B * lg) << 16) | ((u32)(0xED * lb) << 8) | 0xFF;
        int inBack = inside == 3 && !charMode;
        if (inBack) clearCol = bkLevel ? 0x2D2F2EFF : 0x080602FF;
        if (secT > 40 && (rand() % SEC_FRAMES) < secT - 40) { lr *= 0.35f; lg *= 0.30f; lb *= 0.15f; } // reality stutters as you push

        if (inBack && bactScare > 0) { // caught: everything floods red, then clears
            float k = bactScare-- / 90.0f;
            lg *= 1.0f - k; lb *= 1.0f - k;
        }
        if (inBack) { // the camcorder: the picture flickers a little, and now and then a quick dark glitch
            static int glitch = 0;
            if (glitch > 0) glitch--;
            else if (rand() % 300 == 0) glitch = 2 + rand() % 3;
            float fl = glitch ? 0.84f + 0.04f * (rand() % 4) : 0.97f + 0.03f * (rand() % 100) / 100.0f;
            lr *= fl; lg *= fl; lb *= fl;
        }

        C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
        C3D_RenderTargetClear(target, C3D_CLEAR_ALL, clearCol, 0);
        C3D_FVUnifSet(GPU_VERTEX_SHADER, uTint, lr, lg, lb, 1.0f);
        C3D_FrameDrawOn(target);
        netBake();
        if (inBack) { bkUpdate(px, pz, camYaw, t); bkFigUpdate(px, pz, camYaw); }
        if (inBack && bactOn) bactPose(t);
        if (fabsf(dang - shaded) > (gfxLow ? 0.12f : 0.05f) || charDirty) { shadeHero(dang); shaded = dang; charDirty = 0; } // (re-light the character only when it has turned a little)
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
        int skyCity = !charMode && !inside; // out in the open world the skyline stands far behind the sky wall
        int inGarden = inside == 4 && !charMode;
        if (skyCity || inGarden) C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_COLOR); // (so the sky wall does not hide it: colour only for now)
        if (!inBack) C3D_DrawArrays(GPU_TRIANGLES, 0, SKYBANDS * 6);
        if (outdoors && night > 0.02f) { // the stars fade in as it gets dark
            C3D_FVUnifSet(GPU_VERTEX_SHADER, uTint, 1.0f, 1.0f, 1.0f, night);
            C3D_DrawArrays(GPU_TRIANGLES, starStart, STARS * 6);
            C3D_FVUnifSet(GPU_VERTEX_SHADER, uTint, lr, lg, lb, 1.0f);
        }
        if (inGarden) C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_ALL);
        if (skyCity) {
            C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_ALL);
            drawSkyline(&view, uView, uTint, px, pz, vyaw, lr, lg, lb, outdoors ? night : 0.0f); // the city all round the map
            C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_DEPTH); // the sky wall again, depth only: it hides the far end of the world as before
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &m);
            C3D_DrawArrays(GPU_TRIANGLES, 0, SKYBANDS * 6);
            C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_ALL);
        }

        C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &view);
        if (charMode) {
            C3D_DrawArrays(GPU_TRIANGLES, stageStart, stageCount);
        } else if (inside == 3) {
            for (int s = 0; s < 9; s++) // the Backrooms: only the blocks round you
                if (bkSlotCh[s] >= 0 && bkChunkSeen(bkSlotCh[s], px, pz, camYaw)) C3D_DrawArrays(GPU_TRIANGLES, backStart + s * BKS, bkSlotCount[s]);
            if (bkFigOn) {
                C3D_Mtx fm;
                Mtx_Copy(&fm, &view);
                Mtx_Translate(&fm, bkFigX, 0, bkFigZ, true);
                Mtx_RotateY(&fm, atan2f(px - bkFigX, pz - bkFigZ), true);
                C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &fm);
                C3D_DrawArrays(GPU_TRIANGLES, bkFigStart, bkFigCount);
                C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &view);
            }
            {
                float bdx = bactX - px, bdz = bactZ - pz, bfar = bkFarDist() + 2.0f;
                if (bactOn && bdx * bdx + bdz * bdz < bfar * bfar) {
                    C3D_Mtx bm;
                    Mtx_Copy(&bm, &view);
                    Mtx_Translate(&bm, bactX, 0, bactZ, true);
                    Mtx_RotateY(&bm, bactAng, true);
                    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &bm);
                    C3D_DrawArrays(GPU_TRIANGLES, bactStart, BACT_NT * 3);
                    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &view);
                }
            }
            {   // lockers, Almond Water and the bars on the locked door
                C3D_Mtx om;
                float far = bkFarDist();
                for (int i = 0; i < lockN; i++) {
                    float d = hypotf(lockX[i] - px, lockZ[i] - pz);
                    float h = camUse * cosf(camPitch), ex = px - h * sinf(camYaw) - lockX[i], ez = pz + h * cosf(camYaw) - lockZ[i];
                    if (i == hideAt || d > far || (fabsf(ex) < 0.5f && fabsf(ez) < 0.5f)) continue; // (not the one the camera is inside)
                    float l = 0.12f + 0.80f * (1.0f - smooth01((d - 3.5f) / (far - 3.5f)));
                    Mtx_Copy(&om, &view);
                    Mtx_Translate(&om, lockX[i], 0, lockZ[i], true);
                    Mtx_RotateY(&om, atan2f(lockNX[i], lockNZ[i]), true);
                    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &om);
                    C3D_FVUnifSet(GPU_VERTEX_SHADER, uTint, l * lr, l * lg, l * lb, 1.0f);
                    C3D_DrawArrays(GPU_TRIANGLES, lockStart, lockCount);
                }
                for (int i = 0; i < ALMOND_N; i++) {
                    float d = hypotf(almondX[i] - px, almondZ[i] - pz);
                    if (almondTaken[i] || d > far) continue;
                    float l = 0.55f + 0.45f * (1.0f - smooth01((d - 3.5f) / (far - 3.5f))); // they glow, so you can spot them
                    Mtx_Copy(&om, &view);
                    Mtx_Translate(&om, almondX[i], 0.55f + 0.10f * sinf(t * 2.0f + i), almondZ[i], true);
                    Mtx_RotateY(&om, t * 0.9f + i, true);
                    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &om);
                    C3D_FVUnifSet(GPU_VERTEX_SHADER, uTint, l * lr, l * lg, l * lb, 1.0f);
                    C3D_DrawArrays(GPU_TRIANGLES, bottleStart, bottleCount);
                }
                if (almondGot < ALMOND_N && hypotf(BK_EX - px, -BK_HALF - pz) < far) {
                    Mtx_Copy(&om, &view);
                    Mtx_Translate(&om, BK_EX, 0, -BK_HALF + BK_WT + 0.09f, true);
                    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &om);
                    C3D_FVUnifSet(GPU_VERTEX_SHADER, uTint, 0.8f * lr, 0.8f * lg, 0.8f * lb, 1.0f);
                    C3D_DrawArrays(GPU_TRIANGLES, barsStart, barsCount);
                }
                C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &view);
            }
            float dim = 0.55f + 0.25f * bkFlicker[0]; // you (and your friends) are in the same bad light
            C3D_FVUnifSet(GPU_VERTEX_SHADER, uTint, dim, dim * (bkLevel ? 0.97f : 0.90f), dim * (bkLevel ? 0.92f : 0.62f), 1.0f);
        } else if (inside == 2) {
            C3D_DrawArrays(GPU_TRIANGLES, mallIntStart, mallIntCount - (fpNow ? 0 : mallFrontCount)); // the hall inside the mall (and its front wall in first person)
            posterDraw(&programTex, &program, uProj, uView, uTint, &proj, &view); // the three posters on its back wall
        } else if (inside == 4) {
            C3D_DrawArrays(GPU_TRIANGLES, gdStart, gdCount);
            C3D_Mtx gm;
            int at = gdPlotAt(px, pz);
            if (at >= 0) {
                Mtx_Copy(&gm, &view);
                Mtx_Translate(&gm, gdPlotX(at), 0.0f, gdPlotZ(at), true);
                C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &gm);
                C3D_DrawArrays(GPU_TRIANGLES, gdMarkStart, gdMarkCount);
            }
            for (int i = 0; i < GD_PLOTS; i++) { // your plants: a sprout first, then the plant grows, then the fruit
                int k = gd.kind[i];
                if (k < 0) continue;
                float f = gdGrown(i), sc = f < 0.35f ? 0.6f + f * 1.4f : 0.35f + 0.65f * f;
                if (f >= 1.0f) sc = 1.0f + 0.04f * sinf(t * 3.0f + i);
                Mtx_Copy(&gm, &view);
                Mtx_Translate(&gm, gdPlotX(i), 0.04f, gdPlotZ(i), true);
                Mtx_Scale(&gm, sc, sc, sc);
                C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &gm);
                if (f < 0.35f) C3D_DrawArrays(GPU_TRIANGLES, gdSproutStart, gdSproutCount);
                else C3D_DrawArrays(GPU_TRIANGLES, gdLeafStart[k], gdLeafCount[k]);
                if (f >= 1.0f) C3D_DrawArrays(GPU_TRIANGLES, gdFruitStart[k], gdFruitCount[k]);
            }
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &view);
        } else if (inside) {
            // The room inside the house, and the furniture in it
            C3D_DrawArrays(GPU_TRIANGLES, intStart, intCount - (fpNow ? 0 : homeFrontCount)); // (the front wall only in first person)
            wpDraw(&programTex, &program, uProj, uView, uTint, &proj, &view);
            for (int i = 0; i < MAX_PLACED; i++)
                if (slotVerts[i] > 0) C3D_DrawArrays(GPU_TRIANGLES, furnStart + i * FURN_MAXT * 3, slotVerts[i]);
            if (editing && ringCount > 0) C3D_DrawArrays(GPU_TRIANGLES, ringStart, ringCount);
        } else {
            cullSetup(px, pz, vyaw, camPitch, camDist);
            // The ground: only the blocks the camera can see
            {
                float keepFar = cullFar;
                cullFar = 140.0f; // (the ground always reaches the horizon)
                for (int b = 0; b < gbN; b++)
                    if (inView(gbX[b], gbZ[b], 15.0f)) C3D_DrawArrays(GPU_TRIANGLES, gbStart[b], gbCount[b]);
                cullFar = keepFar;
            }

            // Only draw the grass that is near you and in the picture
            for (int c = 0; c < CELLS_X * CELLS_Z; c++) {
                float cx = -48 + ((c % CELLS_X) + 0.5f) * CELL, cz = 8 - ((c / CELLS_X) + 0.5f) * CELL;
                float gr = gfxLow ? 13.0f : 24.0f; // Low: grass only close to you
                if (camDist2(cx, cz, px, pz) < gr * gr && inView(cx, cz, CELL * 0.75f))
                    C3D_DrawArrays(GPU_TRIANGLES, cellStart[c], BPC * 3);
            }
            // The trees you planted: the closest ones are fluffy, the rest use the simple model
            for (int i = 0; i < treeN; i++) {
                float far = gfxLow ? 55.0f : 100.0f, fluffD = gfxLow ? 13.0f : 24.0f;
                float d2 = camDist2(trees[i].x, trees[i].z, px, pz);
                if (d2 > far * far || !inView(trees[i].x, trees[i].z, 4.0f)) continue;
                int closer = 0;
                for (int j = 0; j < treeN && d2 < fluffD * fluffD; j++)
                    if (j != i && camDist2(trees[j].x, trees[j].z, px, pz) < d2 && inView(trees[j].x, trees[j].z, 4.0f)) closer++;
                int fluffy = d2 < fluffD * fluffD && closer < (gfxLow ? TREE_FLUFF_MAX / 2 : TREE_FLUFF_MAX);
                C3D_Mtx tm;
                Mtx_Copy(&tm, &view);
                Mtx_Translate(&tm, trees[i].x, treeY[i], trees[i].z, true);
                Mtx_RotateY(&tm, trees[i].turn, true);
                Mtx_Scale(&tm, trees[i].size, trees[i].size, trees[i].size);
                C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &tm);
                C3D_DrawArrays(GPU_TRIANGLES, fluffy ? treeFluffStart : treeStart, fluffy ? treeFluffCount : treeCount);
            }
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &view);
            // The house (outside)
            if (inView(HX, HZ + 2.0f * HS, 9.0f * HS)) C3D_DrawArrays(GPU_TRIANGLES, propsStart, houseCount);
            // The beach, piece by piece (far away the little bushes and rocks are left out)
            {
                float bd = camDist2(BEACH_X, BEACH_Z, px, pz);
                for (int k = 0; k < bpN; k++) {
                    float smallD = gfxLow ? 38.0f : 75.0f;
                    if (bpR[k] < 4.0f && bd > smallD * smallD) continue;
                    if (inView(bpX[k], bpZ[k], bpR[k])) C3D_DrawArrays(GPU_TRIANGLES, bpStart[k], bpStart[k + 1] - bpStart[k]);
                }
            }
            // The mall (only when it is in the picture)
            if (inView(MALL_X, MALL_Z, MALL_HW + MALL_HD + MALL_PLINTH + 2.0f))
                C3D_DrawArrays(GPU_TRIANGLES, mallStart, mallCount);
            // The Bubble Car shop (only when it is in the picture)
            if (inView(TWR_X, TWR_Z, TWR_HW + TWR_HD + TWR_PLINTH + 2.0f))
                C3D_DrawArrays(GPU_TRIANGLES, twrStart, twrCount);
            // The Aero Dome on the right (only when it is in the picture): plaza, floor, frame and pad. Its glass comes later.
            if (inView(DOME_X, DOME_Z, DOME_R + DOME_PLINTH + 2.0f))
                {
                C3D_DrawArrays(GPU_TRIANGLES, domeStart, domeCount);
                C3D_Mtx sm; // the BACKROOMS sign hangs crooked; now and then it jerks and its light stutters
                unsigned int fit = bkHash((int)(t * 1.3f), 77), jit = bkHash((int)(t * 18.0f), 78);
                int bad = fit % 4 == 0; // a bad moment
                float shake = bad ? ((int)(jit % 21) - 10) * 0.009f : 0.0f;
                float lit = bad && jit % 3 == 0 ? 0.18f : 1.0f;
                Mtx_Copy(&sm, &view);
                Mtx_Translate(&sm, DOME_X + DOME_PAD_X + shake, domeY + DOME_SIGN_Y + sinf(t * 0.9f) * 0.10f, DOME_Z + DOME_PAD_Z, true);
                Mtx_RotateZ(&sm, -0.09f + sinf(t * 0.7f) * 0.035f + shake * 0.8f, true);
                C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &sm);
                C3D_FVUnifSet(GPU_VERTEX_SHADER, uTint, lit, lit, lit, 1.0f); // (it keeps its own glow, day and night)
                C3D_DrawArrays(GPU_TRIANGLES, domeSignStart, domeSignCount);
                // the GAMES sign over the blue pad: it sways calmly
                Mtx_Copy(&sm, &view);
                Mtx_Translate(&sm, DOME_X + GAMES_PAD_X, domeY + DOME_SIGN_Y + sinf(t * 0.8f + 1.3f) * 0.12f, DOME_Z + DOME_PAD_Z, true);
                C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &sm);
                C3D_FVUnifSet(GPU_VERTEX_SHADER, uTint, 1.0f, 1.0f, 1.0f, 1.0f);
                C3D_DrawArrays(GPU_TRIANGLES, gamesSignStart, gamesSignCount);
                C3D_FVUnifSet(GPU_VERTEX_SHADER, uTint, lr, lg, lb, 1.0f);
                C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &view);
                }
            if (pathCount > 0 && inView(8.0f, -31.0f, 52.0f)) C3D_DrawArrays(GPU_TRIANGLES, pathStart, pathCount); // the white sand paths, lamps and bench
            if (pathCount > 0 && night > 0.02f && inView(8.0f, -31.0f, 52.0f)) { // at night the street lamps glow
                float gl = night;
                C3D_FVUnifSet(GPU_VERTEX_SHADER, uTint, lr + (0.95f - lr) * gl, lg + (1.20f - lg) * gl, lb + (1.30f - lb) * gl, 1.0f); // cool neon glow
                C3D_DepthTest(true, GPU_GEQUAL, GPU_WRITE_ALL);
                for (int l = 0; l < pathLampN; l++) // the bubbles again, bright warm white
                    if (camDist2(pathLampX[l], pathLampZ[l], px, pz) < 70.0f * 70.0f && inView(pathLampX[l], pathLampZ[l], 3.0f))
                        C3D_DrawArrays(GPU_TRIANGLES, pathBubStart[l], pathBubCount);
                C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_COLOR); // the soft glow and the pool of light: see-through, they don't hide anything
                C3D_FVUnifSet(GPU_VERTEX_SHADER, uTint, 0.55f, 0.95f, 1.0f, 0.26f * gl);
                int per = pathHaloCount / (pathLampN ? pathLampN : 1);
                for (int l = 0; l < pathLampN; l++)
                    if (camDist2(pathLampX[l], pathLampZ[l], px, pz) < 70.0f * 70.0f && inView(pathLampX[l], pathLampZ[l], 3.0f))
                        C3D_DrawArrays(GPU_TRIANGLES, pathHaloStart + l * per, per);
                C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_ALL);
                C3D_FVUnifSet(GPU_VERTEX_SHADER, uTint, lr, lg, lb, 1.0f);
            }
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &view);
            // The fountain plaza (not drawn when it is far away or out of the picture)
            if (pzNear(px, pz, PZ_X, PZ_Z, gfxLow ? 52.0f : 70.0f) && inView(PZ_X, PZ_Z, PZ_R + 3.0f))
            {
                if (inView(PZ_X, PZ_Z, PZ_R * 0.8f)) C3D_DrawArrays(GPU_TRIANGLES, plazaStart, pzSector[0] - plazaStart); // floor, fountain, entrance
                for (int s = 0; s < PZ_SECTORS; s++) { // hedge slices that are in the picture
                    float am = (s + 0.5f) / PZ_SECTORS * 2.0f * (float)M_PI;
                    float ex = PZ_X + cosf(am) * PZ_HEDGE_R - px, ez = PZ_Z + sinf(am) * PZ_HEDGE_R - pz;
                    if (inView(PZ_X + cosf(am) * PZ_HEDGE_R, PZ_Z + sinf(am) * PZ_HEDGE_R, PZ_HEDGE_R * 0.42f + 3.0f))
                    {
                        float leafD = gfxLow ? 11.0f : 22.0f;
                        int end = ex * ex + ez * ez < leafD * leafD ? pzSector[s + 1] : pzLeaves[s]; // far away: skip the tiny leaves
                        C3D_DrawArrays(GPU_TRIANGLES, pzSector[s], end - pzSector[s]);
                    }
                }
                if (inView(PZ_X, PZ_Z, 5.0f)) C3D_DrawArrays(GPU_TRIANGLES, plazaWaterStart, PZ_WATER_VERTS);
                if (night > 0.02f) { // at night the bubble lamps light up: draw their bubbles again, bright
                    float gl = night;
                    C3D_FVUnifSet(GPU_VERTEX_SHADER, uTint, lr + (1.15f - lr) * gl, lg + (1.10f - lg) * gl, lb + (0.85f - lb) * gl, 1.0f);
                    C3D_DepthTest(true, GPU_GEQUAL, GPU_WRITE_ALL);
                    for (int l = 0; l < lampOrbN; l++) C3D_DrawArrays(GPU_TRIANGLES, lampOrbStart[l], lampOrbCount);
                    C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_ALL);
                    C3D_FVUnifSet(GPU_VERTEX_SHADER, uTint, lr, lg, lb, 1.0f);
                }
            }
            // The Broken Globe (top left of the map): the glass is solid; the water is see-through and drawn twice
            // (far half first, then the near half) so the layers blend in the right order from every side.
            if (globeCount > 0 && camDist2(GLOBE_X + GL_COLX, GLOBE_Z, px, pz) < (gfxLow ? 75.0f : 135.0f) * (gfxLow ? 75.0f : 135.0f) && inView(GLOBE_X + 1.0f, GLOBE_Z, GL_R + 6.0f))
            {
                C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &view);
                C3D_FVUnifSet(GPU_VERTEX_SHADER, uTint, lr, lg, lb, 1.0f);
                C3D_DrawArrays(GPU_TRIANGLES, globeShellStart, globeShellCount); // the glass ball
                C3D_DrawArrays(GPU_TRIANGLES, globeLineStart, globeLineCount);   // its grid lines
                C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_COLOR);               // the water does not hide anything behind it
                C3D_FVUnifSet(GPU_VERTEX_SHADER, uTint, lr, lg, lb, 0.78f);
                for (int pass = 0; pass < 2; pass++) {
                    C3D_CullFace(pass == 0 ? GPU_CULL_BACK_CCW : GPU_CULL_FRONT_CCW);
                    C3D_DrawArrays(GPU_TRIANGLES, globeWaterStart, globeShellStart + globeCount - globeWaterStart);
                }
                C3D_CullFace(GPU_CULL_NONE);
                C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_ALL);
                C3D_FVUnifSet(GPU_VERTEX_SHADER, uTint, lr, lg, lb, 1.0f);
            }
            // Fish swimming through the air over the pond under the globe
            for (int i = 0; i < GL_FISH_N; i++) {
                float fx, fy, fz, fyaw, fs;
                globeFishAt(i, t, &fx, &fy, &fz, &fyaw, &fs);
                if (!inView(fx, fz, 2.0f) || camDist2(fx, fz, px, pz) > (gfxLow ? 60.0f : 110.0f) * (gfxLow ? 60.0f : 110.0f)) continue;
                Mtx_Copy(&m, &view);
                Mtx_Translate(&m, fx, fy, fz, true);
                Mtx_RotateY(&m, fyaw, true);
                Mtx_Scale(&m, fs, fs, fs);
                C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &m);
                C3D_DrawArrays(GPU_TRIANGLES, fishStart, fishCount);
            }
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &view);
            // Yellow fish swimming through the air above the beach
            for (int i = 0; i < FISH_N; i++) {
                float fx, fy, fz, fyaw, fs;
                fishAt(i, t, &fx, &fy, &fz, &fyaw, &fs);
                if (!inView(fx, fz, 2.0f) || (gfxLow && camDist2(fx, fz, px, pz) > 45.0f * 45.0f)) continue;
                Mtx_Copy(&m, &view);
                Mtx_Translate(&m, fx, fy, fz, true);
                Mtx_RotateY(&m, fyaw, true);
                Mtx_Scale(&m, fs, fs, fs);
                C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &m);
                C3D_DrawArrays(GPU_TRIANGLES, fishStart, fishCount);
            }
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &view);
        }

        if (!editing && uiMode != UI_NPC && uiMode != UI_BUILD && !(inBack && hideAt >= 0)) {
            heroMatrix(&m, &view, dpx, dgy + dbob + djump, dpz, dang, dsink, dpitch);
            if (charMode) Mtx_Scale(&m, idleSX, idleSY, idleSX); // breathing
            if (!fpNow && !tfNow) drawChar(&m); // (in first person you are the camera)
            if (rideAmt > 0.01f && !charMode) { // the seat of your Bubble Car, under you
                carSeatDraw(&view, px, ground_y + jump + carTop, pz, angle, rideAmt);
                C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &view);
            }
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
        if (!inside && !charMode && !editing && kbInit && camDist2(kbX, kbZ, px, pz) < 90.0f * 90.0f) { // the beach ball
            Mtx_Copy(&m, &view);
            Mtx_Translate(&m, kbX, kbY, kbZ, true);
            Mtx_RotateY(&m, kbSpinY, true);
            Mtx_RotateX(&m, kbSpinX, true);
            Mtx_Scale(&m, kbRad(), kbRad(), kbRad());
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &m);
            C3D_DrawArrays(GPU_TRIANGLES, kbStart, BALLV);
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &view);
        }
        if (uiMode == UI_NPC) npcDrawStage(&view, chAngle); // the NPC you are looking at in the NPC Book
        else if (!editing && !charMode && uiMode != UI_TITLE && !(uiMode == UI_MULTI && netFromTitle)) {
            npcDrawAll(&view, inside, px, pz, vyaw);
            if (inside == 2 && !mallFloor) { mannPedDraw(&view); mannDraw(&view, 0, uTint, lr, lg, lb); } // the clothes on the mannequins (the glass bodies come in the see-through pass)
            netDrawAll(&view, inside, px, pz);
        }

        // The glass of the Aero Dome: see-through, so it comes after the characters (far half first, then the near half)
        if (!inside && !charMode && !editing && uiMode != UI_NPC && uiMode != UI_BUILD && domeGlassCount > 0
            && camDist2(DOME_X, DOME_Z, px, pz) < (gfxLow ? 80.0f : 140.0f) * (gfxLow ? 80.0f : 140.0f) && inView(DOME_X, DOME_Z, DOME_R + 3.0f)) {
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &view);
            C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_COLOR); // the glass does not hide anything behind it
            C3D_FVUnifSet(GPU_VERTEX_SHADER, uTint, lr, lg, lb, 0.42f);
            for (int pass = 0; pass < 2; pass++) {
                C3D_CullFace(pass == 0 ? GPU_CULL_BACK_CCW : GPU_CULL_FRONT_CCW);
                C3D_DrawArrays(GPU_TRIANGLES, domeGlassStart, domeGlassCount);
            }
            C3D_CullFace(GPU_CULL_NONE);
            C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_ALL);
            C3D_FVUnifSet(GPU_VERTEX_SHADER, uTint, lr, lg, lb, 1.0f);
        }

        if (raceState && !inside && !charMode) raceRingsDraw(&view, uView, uTint, lr, lg, lb);

        // Bubbles are see-through, so they are drawn last
        C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_COLOR);
        C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ONE_MINUS_SRC_COLOR,
                       GPU_ONE, GPU_ZERO);
        if (inside == 2 && !mallFloor && !editing && !charMode && uiMode != UI_TITLE && uiMode != UI_NPC && !(uiMode == UI_MULTI && netFromTitle))
            mannDraw(&view, 1, uTint, lr, lg, lb); // the glass bodies of the mannequins
        if (!inside && !charMode) { // the rainbow behind the beach glows through
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &view);
            C3D_DrawArrays(GPU_TRIANGLES, rainbowStart, rainbowCount);
        }
        if (!inside && !charMode && !editing) { // Bubble Cars: yours
            float cpx = px - bbDist * cosf(camPitch) * sinf(camYaw);
            float cpy = (fpNow ? fpEyeH : 2.4f + rideLift * 0.75f) + ground_y + bbDist * sinf(camPitch);
            float cpz = pz + bbDist * cosf(camPitch) * cosf(camYaw);
            if (rideAmt > 0.01f && uiMode != UI_NPC && uiMode != UI_BUILD && !fpNow) // (not your own bubble from inside it)
                carBubbleDraw(&view, px, ground_y + jump + carCY, pz, CAR_R * rideAmt, cpx, cpy, cpz);
            if (globeCount > 0 && camDist2(GLOBE_X + GL_COLX, GLOBE_Z, px, pz) < (gfxLow ? 60.0f : 110.0f) * (gfxLow ? 60.0f : 110.0f) && inView(GLOBE_X + 3.0f, GLOBE_Z, 18.0f))
                for (int k = 0; k < GL_PB_N; k++) { // bubbles floating over the pond
                    float bx2, by2, bz2, br2;
                    globeBubbleAt(k, t, &bx2, &by2, &bz2, &br2);
                    carBubbleDraw(&view, bx2, by2, bz2, br2, cpx, cpy, cpz);
                }
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &view);
        }
        for (int i = 0; i < BUBBLES && !inside && !charMode; i++) {
            Mtx_Copy(&m, &view);
            float bby = height(bx[i], bz[i]) + bh[i] + sinf(t + i) * 0.15f;
            Mtx_Translate(&m, bx[i], bby, bz[i], true);
            {   // each bubble is half a sphere: turn its open side away from the camera so it always looks whole
                float cpx = px - bbDist * cosf(camPitch) * sinf(camYaw);
                float cpy = (fpNow ? fpEyeH : 2.4f) + ground_y + bbDist * sinf(camPitch);
                float cpz = pz + bbDist * cosf(camPitch) * cosf(camYaw);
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
            float cpx = px - bbDist * cosf(camPitch) * sinf(camYaw);
            float cpy = (fpNow ? fpEyeH : 2.4f) + ground_y + bbDist * sinf(camPitch);
            float cpz = pz + bbDist * cosf(camPitch) * cosf(camYaw);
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
        if (outdoors && !inBack && !charMode && !editing && uiMode != UI_NPC && uiMode != UI_BUILD && uiMode != UI_SHOP) { // the sun glares at you
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uProj, &proj);
            sunGlareDraw(uView, uTint, px, pz, ground_y, lr, lg, lb, night);
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &view);
            C3D_FVUnifSet(GPU_VERTEX_SHADER, uTint, lr, lg, lb, 1.0f);
        }
        if (inBack && hideAt >= 0 && bactJump <= 0) { // inside the locker: black metal with slits to peep through
            static const float bar[7][4] = {{0, 2.2f, 14, 1.9f}, {0, -2.2f, 14, 1.9f}, {0, 0.62f, 14, 0.22f}, {0, -0.62f, 14, 0.22f}, {-4.3f, 0, 2.2f, 8}, {4.3f, 0, 2.2f, 8}, {0, 0, 14, 0.07f}}; // x, y, width, height
            C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
            C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA,
                           GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);
            C3D_FVUnifSet(GPU_VERTEX_SHADER, uTint, 0.02f, 0.025f, 0.02f, 1.0f);
            for (int i = 0; i < 7; i++) {
                Mtx_Identity(&m);
                Mtx_Translate(&m, bar[i][0], bar[i][1], 0.0f, true);
                Mtx_Scale(&m, bar[i][2] / 14.0f, bar[i][3] / 8.0f, 1.0f);
                C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &m);
                C3D_DrawArrays(GPU_TRIANGLES, bactWallStart, 6);
            }
        }
        if (inBack && bactJump > 0) { // JUMPSCARE: its head lunges into the screen, over everything else
            float gone = (float)(BACT_JUMP - bactJump), in = smooth01(gone / 10.0f), red = 0.22f + 0.38f * in;
            float shx = ((rand() % 101) - 50) * 0.0011f, shy = ((rand() % 101) - 50) * 0.0011f;
            C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
            C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA,
                           GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);
            Mtx_Identity(&m);
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &m);
            C3D_FVUnifSet(GPU_VERTEX_SHADER, uTint, red, red * 0.10f, 0.0f, 1.0f);
            C3D_DrawArrays(GPU_TRIANGLES, bactWallStart, 6);
            Mtx_Translate(&m, shx, shy, -(2.8f - 1.9f * in - 0.1f * clamp01(gone / BACT_JUMP)), true);
            Mtx_RotateZ(&m, shx * 2.5f, true);
            Mtx_Translate(&m, 0.0f, -3.25f, 0.0f, true); // its head in the middle of the screen
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &m);
            C3D_FVUnifSet(GPU_VERTEX_SHADER, uTint, 0.6f, 0.6f, 0.6f, 1.0f);
            C3D_DrawArrays(GPU_TRIANGLES, bactStart, BACT_NT * 3);
        }
        if (inBack) camcorderDraw(uView, uTint); // the camcorder look goes over everything, even the jumpscare
        if (uiMode == UI_GAMES) gamesTopDraw(uView, uTint);
        if (uiMode == UI_GEMS) gemsTopDraw(uView, uTint);
        if (raceState && uiMode == UI_PLAY) {
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uProj, &proj);
            raceTopDraw(uView, uTint, px, pz, camYaw);
        }
        C3D_FrameEnd(0);
    }

    if (uiMode == UI_EDIT) saveRoom();
    if (uiMode == UI_BUILD) saveHouse();
    if (uiMode == UI_SHOP) shopLeave();
    if (uiMode == UI_CHAR && chMann >= 0) mannEditFinish();
    else if (uiMode == UI_CHAR && chNpc >= 0) npcEditFinish(); // (puts your own character back first)
    else if (uiMode == UI_CHAR) saveChar();
    saveNpcs();
    mannSave();
    saveWallet();
    dailySave();
    netLeave();
    musicExit();
    npcFreeAll();
    linearFree(vbo);
    shaderProgramFree(&programTex);
    DVLB_Free(dvlbTex);
    shaderProgramFree(&program);
    DVLB_Free(dvlb);
    if (targetHD) C3D_RenderTargetDelete(targetHD);
    if (targetSD) C3D_RenderTargetDelete(targetSD);
    C3D_Fini();
    gfxExit();
    return 0;
}
