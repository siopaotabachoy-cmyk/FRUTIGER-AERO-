// Step 1: just grass and sky
#include <3ds.h>
#include <citro3d.h>
#include <stdlib.h>
#include <math.h>

#define TRANSFER_FLAGS \
    (GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(0) | GX_TRANSFER_RAW_COPY(0) | \
     GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8) | GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGB8) | \
     GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO))

extern const u8 shader_shbin[];
extern const u32 shader_shbin_size;

typedef struct { float pos[3]; float color[3]; } Vertex;

#define GRID 64
#define SKYBANDS 24
#define BLADES 6000
#define MAXVERTS (SKYBANDS * 6 + GRID * GRID * 6 + BLADES * 3)

static Vertex *vbo;
static int count;

static float mix(float a, float b, float t) { return a + (b - a) * t; }
static float clamp01(float x) { return x < 0 ? 0 : x > 1 ? 1 : x; }
static float rnd(void) { return rand() / (float)RAND_MAX; }

static void add(float x, float y, float z, float r, float g, float b)
{
    Vertex v = {{x, y, z}, {clamp01(r), clamp01(g), clamp01(b)}};
    vbo[count++] = v;
}

// Soft rolling ground
static float height(float x, float z)
{
    float far = clamp01((-z - 4) / 20.0f);
    return far * (1.6f + 1.3f * sinf(x * 0.16f + 1.0f) + 0.5f * sinf(x * 0.07f - z * 0.2f));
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

static void buildScene(void)
{
    for (int i = 0; i < SKYBANDS; i++) {
        float a = i / (float)SKYBANDS, b = (i + 1) / (float)SKYBANDS;
        skyPoint(-50, a); skyPoint(50, a); skyPoint(50, b);
        skyPoint(-50, a); skyPoint(50, b); skyPoint(-50, b);
    }

    for (int i = 0; i < GRID; i++)
        for (int j = 0; j < GRID; j++) {
            float x0 = -35 + 70.0f * i / GRID, x1 = -35 + 70.0f * (i + 1) / GRID;
            float z0 = 8 - 38.0f * j / GRID, z1 = 8 - 38.0f * (j + 1) / GRID;
            ground(x0, z0); ground(x1, z0); ground(x1, z1);
            ground(x0, z0); ground(x1, z1); ground(x0, z1);
        }

    // Grass blades, thickest near the camera
    for (int i = 0; i < BLADES; i++) {
        float d = rnd();
        float z = 5.5f - d * d * 22.0f;
        float x = (rnd() - 0.5f) * (12.0f + (6 - z) * 1.5f);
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

int main(void)
{
    gfxInitDefault();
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
    buildScene();
    C3D_BufInfo *buf = C3D_GetBufInfo();
    BufInfo_Init(buf);
    BufInfo_Add(buf, vbo, sizeof(Vertex), 2, 0x10);

    C3D_TexEnv *env = C3D_GetTexEnv(0);
    C3D_TexEnvInit(env);
    C3D_TexEnvSrc(env, C3D_Both, GPU_PRIMARY_COLOR, 0, 0);
    C3D_TexEnvFunc(env, C3D_Both, GPU_REPLACE);
    C3D_CullFace(GPU_CULL_NONE);

    C3D_Mtx proj, view;
    Mtx_PerspTilt(&proj, C3D_AngleFromDegrees(55.0f), C3D_AspectRatioTop, 0.1f, 100.0f, false);
    Mtx_Identity(&view);
    Mtx_Translate(&view, 0, -2.4f, -7.0f, true);

    while (aptMainLoop()) {
        hidScanInput();
        if (hidKeysDown() & KEY_START) break;

        C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
        C3D_RenderTargetClear(target, C3D_CLEAR_ALL, 0x006BEDFF, 0);
        C3D_FrameDrawOn(target);
        C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uProj, &proj);
        C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &view);
        C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_ALL);
        C3D_DrawArrays(GPU_TRIANGLES, 0, count);
        C3D_FrameEnd(0);
    }

    linearFree(vbo);
    shaderProgramFree(&program);
    DVLB_Free(dvlb);
    C3D_Fini();
    gfxExit();
    return 0;
}
