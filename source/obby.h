// Butter Tower (Game 4): a squishy ASMR obby on the touch screen. Include in main.c just above gmPick().
#define OB_N 41                 // floors (0 = the ground, 40 = the top)
#define OB_GAP 40               // height between floors
#define OB_PRIZE 100
enum { OB_BUTTER, OB_JELLY, OB_MINT, OB_SAFE };
static void uiPresent(void);
static int abShare(const char *text); // AeroBook (in aerobook.h)
static short *obPcm[4];
static const int obLen[4] = {5500, 6600, 4400, 13000}; // squish, boing, crinkle, chime

static void obSounds(void)      // made in code, only once
{
    if (obPcm[0]) return;
    u32 seed = 12345;
    for (int k = 0; k < 4; k++) {
        if (!(obPcm[k] = sfxAlloc(obLen[k]))) continue;
        float ph = 0, soft = 0, grain = 0;
        for (int i = 0; i < obLen[k]; i++) {
            float t = (float)i / MUS_SR, u = (float)i / obLen[k], v;
            seed = seed * 1664525u + 1013904223u;
            float noise = (seed >> 16) / 32768.0f - 1.0f;
            soft += (noise - soft) * 0.09f;
            if (k == 0) {          // soft wet squish
                ph += (190.0f - 120.0f * u) / MUS_SR;
                v = (soft * (1.3f + 0.7f * sinf(t * 190.0f)) + 0.3f * sinf(6.2832f * ph)) * sinf(3.1416f * u);
            } else if (k == 1) {   // jelly boing
                ph += (170.0f + 330.0f * u + 40.0f * sinf(t * 110.0f)) / MUS_SR;
                v = 0.55f * sinf(6.2832f * ph) * (1.0f - u);
            } else if (k == 2) {   // tiny crinkles
                if ((seed & 255) < 3) grain = noise;
                grain *= 0.93f;
                v = 0.8f * grain * (1.0f - u);
            } else {               // chime
                v = 0.3f * (sinf(6568.0f * t) + sinf(8275.0f * t) * (t > 0.12f) + sinf(9840.0f * t) * (t > 0.24f)) * expf(-t * 6.0f);
            }
            obPcm[k][i] = sfxOut(v * 0.7f, i, obLen[k]);
        }
        DSP_FlushDataCache(obPcm[k], obLen[k] * sizeof(short));
    }
}
static void obSfx(int k) { sfxPlay(obPcm[k], obLen[k]); }

static void obbyRun(void)
{
    float fx[OB_N], sq[OB_N] = {0};
    int type[OB_N], fw[OB_N];
    u32 r = (u32)osGetTime();
    float x = 160;
    for (int i = 0; i < OB_N; i++) { // a new tower every time
        r = r * 1664525u + 1013904223u;
        int step = (int)((r >> 16) % 161) - 80;
        x += (x + step < 50 || x + step > 270) ? -step : step;
        type[i] = i % 10 == 0 ? OB_SAFE : (r >> 8) % 7 == 0 ? OB_JELLY : (r >> 8) % 7 == 1 ? OB_MINT : OB_BUTTER;
        fx[i] = type[i] == OB_SAFE ? 160 : x;
        fw[i] = type[i] == OB_SAFE ? 300 : 66 - i / 3 * 2; // narrower higher up
    }
    obSounds();
    float px = 160, py = 0, vx = 0, vy = 0, cam = 0;
    int on = 0, best = 0, frames = 0, won = 0, shared = 0;
    static const u32 top[4] = {RGB(255, 246, 170), RGB(255, 190, 225), RGB(200, 255, 235), RGB(255, 255, 255)};
    static const u32 bot[4] = {RGB(250, 200, 70), RGB(240, 90, 170), RGB(80, 205, 180), RGB(150, 200, 250)};

    while (aptMainLoop()) {
        hidScanInput();
        u32 down = hidKeysDown(), held = hidKeysHeld();
        if ((down & KEY_B) || (won && (down & KEY_A))) break;
        if (won && shared <= 0 && (down & KEY_X)) {
            char post[64];
            snprintf(post, sizeof(post), "I beat Butter Tower in %d:%02d!", frames / 3600, frames / 60 % 60);
            shared = abShare(post) ? 1 : -1;
        }
        if (!won) {
            frames++;
            float want = (held & KEY_LEFT) ? -2.6f : (held & KEY_RIGHT) ? 2.6f : 0;
            vx += (want - vx) * (on >= 0 && type[on] == OB_MINT ? 0.05f : 0.4f); // mint is slippery
            px += vx;
            if (px < 12) px = 12;
            if (px > 308) px = 308;
            if (on >= 0 && fabsf(px - fx[on]) > fw[on] / 2 + 6) on = -1; // walked off
            if (on >= 0 && (down & KEY_A)) { vy = 6.2f; on = -1; obSfx(2); }
            if (on < 0) {
                float old = py;
                vy -= 0.3f;
                if (vy < -7) vy = -7;
                py += vy;
                for (int i = OB_N - 1; i >= 0 && vy < 0; i--) {
                    float h = i * OB_GAP;
                    if (old < h || py > h || fabsf(px - fx[i]) > fw[i] / 2 + 6) continue;
                    py = h; sq[i] = 1;
                    if (type[i] == OB_JELLY) { vy = 8; obSfx(1); }
                    else { vy = 0; on = i; obSfx(0); }
                    if (i > best) best = i;
                    if (i == OB_N - 1) {
                        won = 1; obSfx(3);
                        coins = coins > COINS_MAX - OB_PRIZE ? COINS_MAX : coins + OB_PRIZE;
                        walletDirty = 1; saveWallet();
                    }
                    break;
                }
            }
        }
        cam += (py - 70 - cam) * 0.1f;
        if (cam < 0) cam = 0;

        memcpy(uiBuf, uiBg, sizeof(uiBuf));
        for (int i = 0; i < OB_N; i++) {
            sq[i] *= 0.92f;
            int y = 200 - (int)(i * OB_GAP - cam), press = (int)(sq[i] * 7), half = fw[i] / 2 + (type[i] == OB_SAFE ? 0 : press);
            if (y < -20 || y > 250) continue;
            int cx = (int)fx[i], t = type[i];
            uiBox(cx - half, y + press, cx + half, y + 16, 7, top[t], bot[t], 255, 255, 0);
            uiBox(cx - half + 6, y + press + 2, cx + half - 6, y + press + 5, 2, WHITE, WHITE, 190, 90, 0); // shine
        }
        int sy = 200 - (int)(py - cam) + (on >= 0 ? (int)(sq[on] * 7) : 0);
        uiDisc(px, sy - 10, 10, RGB(220, 250, 255), RGB(40, 140, 240), 255, 255, 0); // you: a bubble
        uiDisc(px - 4, sy - 12, 2, NAVY, NAVY, 255, 255, 0);
        uiDisc(px + 4, sy - 12, 2, NAVY, NAVY, 255, 255, 0);
        char s[64];
        snprintf(s, sizeof(s), "Floor %d of %d    %d:%02d", best, OB_N - 1, frames / 3600, frames / 60 % 60);
        uiTextShC(&fontS, 160, 4, s, WHITE);
        if (won) {
            uiGlass(50, 80, 270, 160, 16);
            uiTextC(&fontB, 160, 96, "You reached the top!", NAVY, 255);
            uiTextC(&fontS, 160, 122, "+100 bubbles  -  A: done", NAVY, 255);
            uiTextC(&fontS, 160, 140, shared > 0 ? "Shared to AeroBook!" : shared < 0 ? "Could not share. X: retry" : "X: share to AeroBook", NAVY, 255);
        } else if (best == 0) uiTextC(&fontS, 160, 222, "Circle Pad: move   A: jump   B: quit", NAVY, 255);
        uiPresent();
        gspWaitForVBlank();
    }
    while (aptMainLoop()) { hidScanInput(); if (!(hidKeysHeld() & (KEY_A | KEY_B))) break; gspWaitForVBlank(); }
}
