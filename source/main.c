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

#define GX 80
#define GZ 64
#define SKYBANDS 24
#define CELL 8.0f
#define CELLS_X 12
#define CELLS_Z 10
#define BPC 360
#define BLADES (CELLS_X * CELLS_Z * BPC)
#define BUBBLES 10
#define MAXVERTS (SKYBANDS * 6 + GX * GZ * 6 + BLADES * 3 + MODEL_TRIS * 3 + 16 * 24 * 6 + 64)

static Vertex *vbo;
static int count, heroStart, bubbleStart, bubbleCount;
static int cellStart[CELLS_X * CELLS_Z];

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
static float height(float x, float z)
{
    float far = clamp01((-z - 4) / 20.0f);
    return far * (2.2f + 1.3f * sinf(x * 0.16f + 1.0f) + 0.5f * sinf(x * 0.07f - z * 0.2f)
                  + 0.45f * sinf(z * 0.11f + x * 0.05f));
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

    heroStart = count;
    hero();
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
    int score = 0;
    for (int i = 0; i < BUBBLES; i++) spawn(i, px, pz);

    printf("\x1b[6;7HFRUTIGER AERO WORLD");
    printf("\x1b[20;6HCircle Pad / D-pad: walk");
    printf("\x1b[22;6HB: run   A: jump   START: quit");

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
            px += mx * run;
            pz += mz * run;
            px = px < -WORLD_X ? -WORLD_X : px > WORLD_X ? WORLD_X : px;
            pz = pz < WORLD_ZMIN ? WORLD_ZMIN : pz > WORLD_ZMAX ? WORLD_ZMAX : pz;
            angle = atan2f(mx, mz);
            step += (held & KEY_B) ? 0.35f : 0.25f;
            bob = fabsf(sinf(step)) * 0.12f;
        }
        float gh = height(px, pz);
        float ground_y = gh;

        // Press A to jump
        if ((hidKeysDown() & KEY_A) && jump <= 0) speed = 0.2f;
        jump += speed;
        speed -= 0.01f;
        if (jump <= 0) { jump = 0; speed = 0; }
        if (jump > 0) bob = 0;

        // Pop the bubbles you touch; bubbles follow you around the world
        t += 0.05f;
        for (int i = 0; i < BUBBLES; i++) {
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
        C3D_DrawArrays(GPU_TRIANGLES, SKYBANDS * 6, GX * GZ * 6);

        // Only draw the grass that is near you and in front of the camera
        for (int c = 0; c < CELLS_X * CELLS_Z; c++) {
            float ex = -48 + ((c % CELLS_X) + 0.5f) * CELL - px;
            float ez = 8 - ((c / CELLS_X) + 0.5f) * CELL - pz;
            if (ex * ex + ez * ez < 24 * 24 && ez < 9)
                C3D_DrawArrays(GPU_TRIANGLES, cellStart[c], BPC * 3);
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
        for (int i = 0; i < BUBBLES; i++) {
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
