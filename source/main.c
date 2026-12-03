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
#define WATER_Y -0.3f
#define LAKE_X -24.0f
#define LAKE_Z -30.0f

#define GX 80
#define GZ 64
#define SKYBANDS 24
#define CELL 8.0f
#define CELLS_X 12
#define CELLS_Z 10
#define BPC 360
#define BLADES (CELLS_X * CELLS_Z * BPC)
#define TREES 36
#define TREEV 324
#define WATERV 700
#define LMV 4200
#define BUBBLES 10
#define LMN 6
#define MAPW 32
#define MAPH 16
#define MAXVERTS (SKYBANDS * 6 + GX * GZ * 6 + BLADES * 3 + TREES * TREEV + WATERV + LMV + \
                  MODEL_TRIS * 3 + 16 * 24 * 6 + 64)

static Vertex *vbo;
static int count, heroStart, bubbleStart, bubbleCount, propsStart;
static int cellStart[CELLS_X * CELLS_Z];
static int treeStart[TREES], treeN;
static float treeX[TREES], treeZ[TREES];

// Places to discover
static const float lmx[LMN] = {16, -24, 28, -34, 4, 38};
static const float lmz[LMN] = {-20, -30, -46, -58, -64, -10};
static const float lmRad[LMN] = {3.5f, 8.0f, 4.0f, 3.5f, 4.5f, 4.0f};
static const char *lmName[LMN] = {"Crystal Spire", "Aero Lake", "Sun Gate",
                                  "Glass Orb", "Great Aero Tree", "Sky Shards"};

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

// Soft rolling hills with a lake basin
static float height(float x, float z)
{
    float far = clamp01((-z - 4) / 20.0f);
    float h = far * (2.2f + 1.3f * sinf(x * 0.16f + 1.0f) + 0.5f * sinf(x * 0.07f - z * 0.2f)
                     + 0.45f * sinf(z * 0.11f + x * 0.05f));
    float dx = x - LAKE_X, dz = z - LAKE_Z;
    float w = 1 - smooth01((sqrtf(dx * dx + dz * dz) - 6) / 6);
    return mix(h, -1.2f, w);
}

// Walkable surface (you float on the lake)
static float surf(float x, float z)
{
    float h = height(x, z);
    return h < WATER_Y ? WATER_Y : h;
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

// Glossy light-from-the-top-left look used by every shape in the world
static void glossy(float nx, float ny, float nz, float r, float g, float b, float *out)
{
    float l = sqrtf(nx * nx + ny * ny + nz * nz);
    if (l > 0) { nx /= l; ny /= l; nz /= l; }
    float d = clamp01(-0.45f * nx + 0.7f * ny + 0.55f * nz);
    float h = clamp01(-0.3f * nx + 0.52f * ny + 0.8f * nz);
    float h2 = h * h, h4 = h2 * h2, h8 = h4 * h4;
    float shine = h8 * h8 * h4;
    float edge = 1 - clamp01(nz);
    float rim = edge * edge * 0.25f;
    float k = 0.62f + 0.45f * d;
    out[0] = clamp01(r * k + shine + rim * 0.5f);
    out[1] = clamp01(g * k + shine + rim * 0.8f);
    out[2] = clamp01(b * k + shine + rim);
}

// ---- Shape builders -------------------------------------------------

static float scx, scy, scz; // centre of the shape being built (keeps flat faces pointing outwards)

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
    add(a[0], a[1], a[2], col[0], col[1], col[2]);
    add(b[0], b[1], b[2], col[0], col[1], col[2]);
    add(c[0], c[1], c[2], col[0], col[1], col[2]);
}

// A six-sided glass crystal; its bottom tip is at (x, y, z)
static void crystal(float x, float y, float z, float rad, float hgt, float r, float g, float b)
{
    scx = x; scy = y + hgt * 0.4f; scz = z;
    float top[3] = {x, y + hgt, z}, bot[3] = {x, y, z};
    float ring[6][3];
    for (int i = 0; i < 6; i++) {
        float a = i * (float)M_PI / 3;
        ring[i][0] = x + cosf(a) * rad;
        ring[i][1] = y + hgt * 0.35f;
        ring[i][2] = z + sinf(a) * rad;
    }
    for (int i = 0; i < 6; i++) {
        int j = (i + 1) % 6;
        facet(ring[i], ring[j], top, r, g, b);
        facet(ring[j], ring[i], bot, r, g, b);
    }
}

static void ballPoint(float cx, float cy, float cz, float rad, int i, int j, int rows, int cols,
                      float r, float g, float b)
{
    float a = (float)M_PI * i / rows, t = 2 * (float)M_PI * j / cols;
    float nx = sinf(a) * cosf(t), ny = cosf(a), nz = sinf(a) * sinf(t);
    float col[3];
    glossy(nx, ny, nz, r, g, b, col);
    add(cx + nx * rad, cy + ny * rad, cz + nz * rad, col[0], col[1], col[2]);
}

// A smooth glossy ball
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

// A tapered pillar (tree trunk, pedestal)
static void tube(float x, float y0, float y1, float z, float r0, float r1, int sides,
                 float r, float g, float b)
{
    for (int i = 0; i < sides; i++) {
        float a0 = 2 * (float)M_PI * i / sides, a1 = 2 * (float)M_PI * (i + 1) / sides;
        float am = (a0 + a1) * 0.5f;
        float col[3];
        glossy(cosf(am), 0.25f, sinf(am), r, g, b, col);
        float x0 = cosf(a0), z0 = sinf(a0), x1 = cosf(a1), z1 = sinf(a1);
        add(x + x0 * r0, y0, z + z0 * r0, col[0], col[1], col[2]);
        add(x + x1 * r0, y0, z + z1 * r0, col[0], col[1], col[2]);
        add(x + x1 * r1, y1, z + z1 * r1, col[0], col[1], col[2]);
        add(x + x0 * r0, y0, z + z0 * r0, col[0], col[1], col[2]);
        add(x + x1 * r1, y1, z + z1 * r1, col[0], col[1], col[2]);
        add(x + x0 * r1, y1, z + z0 * r1, col[0], col[1], col[2]);
    }
}

static void ringPoint(float cx, float cy, float cz, float R, float rr, int i, int j,
                      float r, float g, float b)
{
    float u = 2 * (float)M_PI * i / 24, v = 2 * (float)M_PI * j / 10;
    float nx = cosf(v) * cosf(u), ny = cosf(v) * sinf(u), nz = sinf(v);
    float rad = R + rr * cosf(v);
    float col[3];
    glossy(nx, ny, nz, r, g, b, col);
    add(cx + rad * cosf(u), cy + rad * sinf(u), cz + rr * sinf(v), col[0], col[1], col[2]);
}

// A big upright glossy ring you can walk through
static void gate(float cx, float cy, float cz, float R, float rr, float r, float g, float b)
{
#define RP(i, j) ringPoint(cx, cy, cz, R, rr, i, j, r, g, b)
    for (int i = 0; i < 24; i++)
        for (int j = 0; j < 10; j++) {
            RP(i, j); RP(i + 1, j); RP(i + 1, j + 1);
            RP(i, j); RP(i + 1, j + 1); RP(i, j + 1);
        }
#undef RP
}

static void tree(float x, float z, float s)
{
    float y = height(x, z);
    tube(x, y - 0.1f, y + 1.1f * s, z, 0.14f * s, 0.09f * s, 6, 0.55f, 0.40f, 0.25f);
    ball(x, y + 1.8f * s, z, 0.95f * s, 6, 8, 0.25f, 0.85f, 0.35f);
}

// Flat lake surface with soft ripples
static void waterPoint(float cx, float cz, float rad, float rr, float a)
{
    float t = clamp01(rr / rad);
    float ripple = 0.05f * sinf(rr * 2.2f + a * 4.0f);
    float k = t * t;
    add(cx + cosf(a) * rr, WATER_Y, cz + sinf(a) * rr,
        mix(0.05f, 0.45f, k) + ripple, mix(0.45f, 0.92f, k) + ripple, mix(0.85f, 0.98f, k) + ripple);
}

static void water(float cx, float cz, float rad)
{
    for (int k = 0; k < 4; k++) {
        float r0 = rad * k / 4, r1 = rad * (k + 1) / 4;
        for (int j = 0; j < 28; j++) {
            float a0 = 2 * (float)M_PI * j / 28, a1 = 2 * (float)M_PI * (j + 1) / 28;
            waterPoint(cx, cz, rad, r0, a0); waterPoint(cx, cz, rad, r1, a0); waterPoint(cx, cz, rad, r1, a1);
            waterPoint(cx, cz, rad, r0, a0); waterPoint(cx, cz, rad, r1, a1); waterPoint(cx, cz, rad, r0, a1);
        }
    }
}

static void buildLandmarks(void)
{
    // 0: Crystal Spire
    float x = lmx[0], z = lmz[0];
    crystal(x, height(x, z) - 0.2f, z, 1.0f, 5.5f, 0.35f, 0.85f, 1.0f);
    crystal(x + 1.8f, height(x + 1.8f, z + 0.6f) - 0.2f, z + 0.6f, 0.55f, 3.0f, 0.5f, 0.95f, 0.9f);
    crystal(x - 1.5f, height(x - 1.5f, z + 1.0f) - 0.2f, z + 1.0f, 0.6f, 3.6f, 0.45f, 0.7f, 1.0f);

    // 2: Sun Gate
    x = lmx[2]; z = lmz[2];
    gate(x, height(x, z) + 3.0f - 0.1f, z, 3.0f, 0.3f, 1.0f, 0.78f, 0.3f);

    // 3: Glass Orb on a pedestal
    x = lmx[3]; z = lmz[3];
    float y = height(x, z);
    tube(x, y - 0.1f, y + 1.0f, z, 0.9f, 0.6f, 10, 0.85f, 0.95f, 1.0f);
    ball(x, y + 2.4f, z, 1.4f, 12, 16, 0.55f, 0.9f, 1.0f);

    // 4: Great Aero Tree
    tree(lmx[4], lmz[4], 2.6f);

    // 5: Sky Shards, hovering crystals
    x = lmx[5]; z = lmz[5];
    y = height(x, z);
    crystal(x, y + 3.2f, z, 0.6f, 2.6f, 0.9f, 0.6f, 1.0f);
    crystal(x + 1.6f, y + 4.0f, z - 0.8f, 0.45f, 2.0f, 1.0f, 0.65f, 0.9f);
    crystal(x - 1.5f, y + 3.6f, z + 0.9f, 0.5f, 2.3f, 0.7f, 0.7f, 1.0f);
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
                float c[3];
                grassColor(x, z, c);
                add(x - w, y, z, c[0] * 0.85f, c[1] * 0.85f, c[2]);
                add(x + w, y, z, c[0] * 0.85f, c[1] * 0.85f, c[2]);
                add(x + lean, y + h, z, c[0] + 0.15f + light, c[1] + 0.08f + light, c[2] + 0.05f);
            }
        }

    // Trees scattered around, away from the start, the lake and the landmarks
    treeN = 0;
    for (int tries = 0; tries < 3000 && treeN < TREES; tries++) {
        float x = (rnd() * 2 - 1) * WORLD_X;
        float z = 4 - rnd() * 72;
        if (x * x + (z - 2) * (z - 2) < 49) continue;
        float dx = x - LAKE_X, dz = z - LAKE_Z;
        if (dx * dx + dz * dz < 225) continue;
        int near = 0;
        for (int k = 0; k < LMN; k++) {
            float ex = x - lmx[k], ez = z - lmz[k];
            if (ex * ex + ez * ez < 49) near = 1;
        }
        if (near) continue;
        treeX[treeN] = x;
        treeZ[treeN] = z;
        treeStart[treeN] = count;
        tree(x, z, 0.8f + rnd() * 0.7f);
        treeN++;
    }

    propsStart = count;
    water(LAKE_X, LAKE_Z, 10.5f);
    buildLandmarks();

    heroStart = count;
    hero();
}

// ---- Bottom screen map ------------------------------------------------
static int mapCol(float x) { int c = (int)((x + 48) / 3.0f); return c < 0 ? 0 : c > MAPW - 1 ? MAPW - 1 : c; }
static int mapRow(float z) { int r = (int)((8 - z) / 5.0f); return r < 0 ? 0 : r > MAPH - 1 ? MAPH - 1 : r; }

static void drawMap(float px, float pz, const int *found)
{
    char grid[MAPH][MAPW + 1];
    for (int r = 0; r < MAPH; r++) { memset(grid[r], '.', MAPW); grid[r][MAPW] = 0; }
    for (int i = 0; i < LMN; i++)
        grid[mapRow(lmz[i])][mapCol(lmx[i])] = found[i] ? '*' : '?';
    grid[mapRow(pz)][mapCol(px)] = '@';
    for (int r = 0; r < MAPH; r++) printf("\x1b[%d;3H|%s|", 6 + r, grid[r]);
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
    int score = 0, wet = 0;
    int found[LMN] = {0}, foundCount = 0, msgTimer = 0, msgIdx = 0, lastKey = -1;
    static const char *dirs[8] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
    for (int i = 0; i < BUBBLES; i++) spawn(i, px, pz);

    // Static parts of the bottom screen
    char border[MAPW + 3];
    border[0] = '+';
    memset(border + 1, '-', MAPW);
    border[MAPW + 1] = '+';
    border[MAPW + 2] = 0;
    printf("\x1b[1;7HFRUTIGER AERO WORLD");
    printf("\x1b[5;3H%s", border);
    printf("\x1b[22;3H%s", border);
    printf("\x1b[23;3H@ you   ? unexplored   * found");
    printf("\x1b[28;2HPad: walk  B: run  A: jump");
    printf("\x1b[29;2HSTART: quit");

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
        if (mx != 0 || mz != 0) {
            float run = (held & KEY_B) ? 0.13f : 0.07f;
            if (wet) run *= 0.6f; // wading is slower
            px += mx * run;
            pz += mz * run;
            px = px < -WORLD_X ? -WORLD_X : px > WORLD_X ? WORLD_X : px;
            pz = pz < WORLD_ZMIN ? WORLD_ZMIN : pz > WORLD_ZMAX ? WORLD_ZMAX : pz;
            angle = atan2f(mx, mz);
            step += (held & KEY_B) ? 0.35f : 0.25f;
            bob = fabsf(sinf(step)) * 0.12f;
        }
        float gh = height(px, pz);
        wet = gh < WATER_Y;
        float ground_y = wet ? WATER_Y : gh;

        // Press A to jump
        if ((hidKeysDown() & KEY_A) && jump <= 0) speed = 0.2f;
        jump += speed;
        speed -= 0.01f;
        if (jump <= 0) { jump = 0; speed = 0; }
        if (jump > 0) bob = 0;

        // Discover places
        for (int i = 0; i < LMN; i++) {
            if (found[i]) continue;
            float dx = lmx[i] - px, dz = lmz[i] - pz;
            if (dx * dx + dz * dz < lmRad[i] * lmRad[i]) {
                found[i] = 1;
                foundCount++;
                msgTimer = 180;
                msgIdx = i;
            }
        }

        // Pop the bubbles you touch; bubbles follow you around the world
        t += 0.05f;
        for (int i = 0; i < BUBBLES; i++) {
            float dx = bx[i] - px, dz = bz[i] - pz;
            if (dx * dx + dz * dz > 400) { spawn(i, px, pz); continue; }
            float rise = surf(bx[i], bz[i]) + bh[i] - ground_y - jump;
            if (dx * dx + dz * dz < 0.9f && rise > -0.3f && rise < 3.2f) {
                score++;
                spawn(i, px, pz);
            }
        }

        // Bottom screen: map, nearest place, messages
        int key = mapCol(px) + mapRow(pz) * 100 + foundCount * 10000;
        if (key != lastKey) { drawMap(px, pz, found); lastKey = key; }
        printf("\x1b[3;3HExplored: %d / %d   Bubbles: %d   ", foundCount, LMN, score);
        int best = -1;
        float bd = 1e9f;
        for (int i = 0; i < LMN; i++) {
            if (found[i]) continue;
            float dx = lmx[i] - px, dz = lmz[i] - pz;
            if (dx * dx + dz * dz < bd) { bd = dx * dx + dz * dz; best = i; }
        }
        if (best >= 0) {
            float a = atan2f(lmx[best] - px, -(lmz[best] - pz));
            int k = (int)floorf(a / (float)(M_PI / 4) + 0.5f);
            k = ((k % 8) + 8) % 8;
            printf("\x1b[24;3HNearest unexplored: %-2s %3dm   ", dirs[k], (int)sqrtf(bd));
        } else {
            printf("\x1b[24;3HYou explored the whole world!   ");
        }
        if (msgTimer > 0) {
            printf("\x1b[26;3HDiscovered: %-22s", lmName[msgIdx]);
            if (--msgTimer == 0) printf("\x1b[26;3H%36s", "");
        }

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
        C3D_DrawArrays(GPU_TRIANGLES, SKYBANDS * 6, GX * GZ * 6);

        // Only draw the grass and trees that are near you and in front of the camera
        for (int c = 0; c < CELLS_X * CELLS_Z; c++) {
            float ex = -48 + ((c % CELLS_X) + 0.5f) * CELL - px;
            float ez = 8 - ((c / CELLS_X) + 0.5f) * CELL - pz;
            if (ex * ex + ez * ez < 24 * 24 && ez < 9)
                C3D_DrawArrays(GPU_TRIANGLES, cellStart[c], BPC * 3);
        }
        for (int i = 0; i < treeN; i++) {
            float ex = treeX[i] - px, ez = treeZ[i] - pz;
            if (ex * ex + ez * ez < 45 * 45 && ez < 10)
                C3D_DrawArrays(GPU_TRIANGLES, treeStart[i], TREEV);
        }

        // Lake and landmarks
        C3D_DrawArrays(GPU_TRIANGLES, propsStart, heroStart - propsStart);

        Mtx_Copy(&m, &view);
        Mtx_Translate(&m, px, ground_y + bob + jump, pz, true);
        Mtx_RotateY(&m, angle, true);
        C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &m);
        C3D_DrawArrays(GPU_TRIANGLES, heroStart, heroCount);

        // Bubbles are see-through, so they are drawn last
        C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_COLOR);
        C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ONE_MINUS_SRC_COLOR,
                       GPU_ONE, GPU_ZERO);
        for (int i = 0; i < BUBBLES; i++) {
            Mtx_Copy(&m, &view);
            Mtx_Translate(&m, bx[i], surf(bx[i], bz[i]) + bh[i] + sinf(t + i) * 0.15f, bz[i], true);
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
