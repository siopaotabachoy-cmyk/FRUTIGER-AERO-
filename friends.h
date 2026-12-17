// Friends Camp: room 1 on the relay. Log in with the shared invite code, then hold-to-talk voice messages (10 seconds).
// Included after online.h. The relay (server.py) checks every login and never passes voice on outside this room.
#include <mbedtls/md.h>

#define FC_FILE SAVE_DIR "/friends.txt"
#define VC_RATE 8180
#define VC_MAX (VC_RATE * 10)          // samples in 10 seconds
#define VC_DATA 800                    // bytes of sound in one packet (2 samples a byte)
#define VC_PARTS ((VC_MAX / 2 + VC_DATA - 1) / VC_DATA)
#define VC_MICBUF 0x8000
#define VC_CH 4                        // sound channel (0 - 3 are the game's)

// ---- Logging in ----
static char fcName[20], fcCode[40];
static u8 fcKey[32], fcNonce[16];
static int fcSignup;
static u64 fcSentAt;

static void fcHmac(const u8 *key, size_t klen, const u8 *msg, size_t mlen, u8 *out)
{
    mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), key, klen, msg, mlen, out);
}

static void fcSendAuth(int signup, int node)
{
    u8 p[2 + 16 + 64], msg[16 + 16];
    size_t n = strlen(fcName);
    p[0] = (u8)signup; p[1] = (u8)n;
    memcpy(p + 2, fcName, n);
    if (signup) memcpy(p + 2 + n, fcKey, 32);
    else fcHmac(fcKey, 32, fcNonce, 16, p + 2 + n);
    memcpy(msg, fcNonce, 16);
    memcpy(msg + 16, fcName, n);
    fcHmac((const u8 *)fcCode, strlen(fcCode), msg, 16 + n, p + 34 + n);
    netWifiSendTo(netHostAddr, netHostPort, NW_AUTH, node, p, 2 + n + 64);
    fcSignup = signup;
    fcSentAt = osGetTime();
}

// A packet from the relay that is not game data. 1 = handled, -1 = not let in (fcMsg says why)
static int fcPacket(int kind, const u8 *pk, size_t len, int node)
{
    if (netRoomNo != 1) return 0;
    if (kind == NW_CHALLENGE && len >= 16) {
        if (memcmp(fcNonce, pk, 16) != 0 || osGetTime() - fcSentAt > 1500) { // (once, not for every knock)
            memcpy(fcNonce, pk, 16);
            fcSendAuth(0, node);
        }
        return 1;
    }
    if (kind != NW_DENIED || len < 1) return 0;
    int why = pk[0];
    if (why == 2 && !fcSignup) { fcSendAuth(1, node); return 1; } // no such login: ask for a new account
    if (why == 6) return 1; // your old connection is still there: keep knocking
    const char *m = why == 1 ? "Wrong invite code."
                  : why == 2 ? "Name: 3-16 letters, numbers, space or _"
                  : why == 3 ? "Waiting for approval. Tell the owner your username."
                  : why == 4 ? "This account was removed."
                  : why == 5 ? "Wrong password, or that name is taken."
                  : why == 7 ? "Too many tries. Wait a minute."
                  : "Friends Camp is closed.";
    snprintf(fcMsg, sizeof(fcMsg), "%s", m);
    if (why == 1 || why == 2 || why == 5) remove(FC_FILE); // ask again next time
    return -1;
}

static int fcAskPassword(char *out, int max)
{
    SwkbdState kb;
    swkbdInit(&kb, SWKBD_TYPE_NORMAL, 2, max - 1);
    swkbdSetPasswordMode(&kb, SWKBD_PASSWORD_HIDE_DELAY);
    swkbdSetHintText(&kb, "Password (a new one, not used anywhere else)");
    swkbdSetValidation(&kb, SWKBD_NOTEMPTY_NOTBLANK, 0, 0);
    return swkbdInputText(&kb, out, max) == SWKBD_BUTTON_CONFIRM;
}

// The saved login, or three questions. 1 = ready to join
static int fcLogin(void)
{
    char hex[80] = "", line[80], pass[40] = "";
    FILE *f = fopen(FC_FILE, "rb");
    fcName[0] = fcCode[0] = 0;
    memset(fcNonce, 0, sizeof(fcNonce)); fcSentAt = 0;
    if (f) {
        if (fgets(line, sizeof(line), f)) { line[strcspn(line, "\r\n")] = 0; snprintf(fcName, sizeof(fcName), "%.16s", line); }
        if (fgets(hex, sizeof(hex), f)) hex[strcspn(hex, "\r\n")] = 0;
        if (fgets(line, sizeof(line), f)) { line[strcspn(line, "\r\n")] = 0; snprintf(fcCode, sizeof(fcCode), "%.39s", line); }
        fclose(f);
        if (fcName[0] && fcCode[0] && strlen(hex) == 64) {
            for (int i = 0; i < 32; i++) { char h[3] = {hex[i * 2], hex[i * 2 + 1], 0}; fcKey[i] = (u8)strtoul(h, NULL, 16); }
            return 1;
        }
        fcName[0] = fcCode[0] = 0;
    }
    if (!uiAskText(fcName, 16, "Username (3-16 letters or numbers)", 1) || strlen(fcName) < 3) return 0;
    for (char *q = fcName; *q; q++) *q = (char)tolower((unsigned char)*q);
    if (!fcAskPassword(pass, sizeof(pass))) return 0;
    if (!uiAskText(fcCode, 39, "Invite code", 1)) return 0;
    char both[64];
    snprintf(both, sizeof(both), "%s:%s", fcName, pass);
    mbedtls_md(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), (const u8 *)both, strlen(both), fcKey);
    mkdir("sdmc:/3ds", 0777); mkdir(SAVE_DIR, 0777);
    f = fopen(FC_FILE, "wb");
    if (f) {
        fprintf(f, "%s\n", fcName);
        for (int i = 0; i < 32; i++) fprintf(f, "%02x", fcKey[i]);
        fprintf(f, "\n%s\n", fcCode);
        fclose(f);
    }
    return 1;
}

// ---- Voice messages: record, squeeze to 4 bits a sample, send in pieces, ask again for lost ones ----
typedef struct { NetHdr h; u16 clip, seq, total, pad; u32 samples; s16 pred; u8 index, pad2; u8 data[VC_DATA]; } NetVoice;
typedef struct { NetHdr h; u16 clip, to, n, pad; u16 seq[32]; } NetVoiceNeed;
typedef struct {
    int node, clip, total, have, done, tries;
    u32 samples;
    u64 heard;
    char name[NAME_MAX_LEN + 4];
    u8 got[VC_PARTS];
    NetVoice part[VC_PARTS];
} VcClip;

static VcClip *vcIn[MAX_PEERS];        // the newest message from each player
static VcClip *vcOut;                  // your own (kept, to send lost pieces again)
static s16 *vcRec, *vcPlayPcm;
static u8 *vcMicMem;
static u32 vcMicPos, vcMicSize;
static int vcRecording, vcRecN, vcSendAt, vcLast = -1, vcClipNo, vcWasDown;
static char vcMuted[8][NAME_MAX_LEN + 4];
static ndspWaveBuf vcWave;

static const s16 vcStep[89] = {7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,50,55,60,66,73,80,88,97,107,118,130,143,157,173,190,209,230,253,279,307,337,371,408,449,494,544,598,658,724,796,876,963,1060,1166,1282,1411,1552,1707,1878,2066,2272,2499,2749,3024,3327,3660,4026,4428,4871,5358,5894,6484,7132,7845,8630,9493,10442,11487,12635,13899,15289,16818,18500,20350,22385,24623,27086,29794,32767};
static const s8 vcShift[8] = {-1,-1,-1,-1,2,4,6,8};

static void vcApply(int code, int *pred, int *idx) // one 4-bit step
{
    int st = vcStep[*idx], d = st >> 3;
    if (code & 4) d += st;
    if (code & 2) d += st >> 1;
    if (code & 1) d += st >> 2;
    *pred += (code & 8) ? -d : d;
    if (*pred > 32767) *pred = 32767;
    if (*pred < -32768) *pred = -32768;
    *idx += vcShift[code & 7];
    if (*idx < 0) *idx = 0;
    if (*idx > 88) *idx = 88;
}

static int vcCode(int sample, int *pred, int *idx)
{
    int st = vcStep[*idx], diff = sample - *pred, code = 0;
    if (diff < 0) { code = 8; diff = -diff; }
    if (diff >= st) { code |= 4; diff -= st; }
    if (diff >= st >> 1) { code |= 2; diff -= st >> 1; }
    if (diff >= st >> 2) code |= 1;
    vcApply(code, pred, idx);
    return code;
}

static void vcEncode(VcClip *c, const s16 *pcm, int n)
{
    int pred = 0, idx = 0;
    c->samples = (u32)n;
    c->total = (n / 2 + VC_DATA - 1) / VC_DATA;
    for (int s = 0; s < c->total; s++) {
        NetVoice *v = &c->part[s];
        memset(v, 0, sizeof(*v));
        v->clip = (u16)c->clip; v->seq = (u16)s; v->total = (u16)c->total; v->samples = (u32)n;
        v->pred = (s16)pred; v->index = (u8)idx; // (so every piece can be decoded on its own)
        for (int i = 0; i < VC_DATA * 2; i++) {
            int k = s * VC_DATA * 2 + i;
            if (k >= n) break;
            v->data[i / 2] |= (u8)(vcCode(pcm[k], &pred, &idx) << ((i & 1) * 4));
        }
    }
}

static void vcDecode(const VcClip *c, s16 *pcm) // a lost piece is silence
{
    memset(pcm, 0, c->samples * sizeof(s16));
    for (int s = 0; s < c->total; s++) {
        if (!c->got[s]) continue;
        const NetVoice *v = &c->part[s];
        int pred = v->pred, idx = v->index > 88 ? 88 : v->index;
        for (int i = 0; i < VC_DATA * 2; i++) {
            u32 k = (u32)(s * VC_DATA * 2 + i);
            if (k >= c->samples) break;
            vcApply((v->data[i / 2] >> ((i & 1) * 4)) & 15, &pred, &idx);
            pcm[k] = (s16)pred;
        }
    }
}

static int vcOn(void) { return netMode == NET_CLIENT && netWifi && netRoomNo == 1; } // Friends Camp only

static int vcMutedAt(const char *name)
{
    for (int i = 0; i < 8; i++) if (vcMuted[i][0] && strcmp(vcMuted[i], name) == 0) return i;
    return -1;
}

static void vcMicStop(void)
{
    if (!vcMicMem) return;
    MICU_StopSampling();
    micExit();
    free(vcMicMem);
    vcMicMem = NULL;
    vcRecording = 0;
}

static void vcReset(void) // leaving the room, or joining one
{
    vcMicStop();
    if (musDsp) ndspChnWaveBufClear(VC_CH);
    for (int i = 0; i < MAX_PEERS; i++) { free(vcIn[i]); vcIn[i] = NULL; }
    free(vcOut); vcOut = NULL;
    free(vcRec); vcRec = NULL;
    vcLast = -1; vcSendAt = 0; vcDuck = 0;
}

static void vcStartRec(void)
{
    if (!vcRec) vcRec = (s16 *)malloc(VC_MAX * sizeof(s16));
    if (!vcOut) vcOut = (VcClip *)calloc(1, sizeof(VcClip));
    vcMicMem = (u8 *)memalign(0x1000, VC_MICBUF);
    if (!vcRec || !vcOut || !vcMicMem || R_FAILED(micInit(vcMicMem, VC_MICBUF))) {
        free(vcMicMem); vcMicMem = NULL;
        uiToast("Microphone not available");
        return;
    }
    vcMicSize = micGetSampleDataSize();
    MICU_SetGain(60);
    if (R_FAILED(MICU_StartSampling(MICU_ENCODING_PCM16_SIGNED, MICU_SAMPLE_RATE_8180, 0, vcMicSize, true))) {
        micExit(); free(vcMicMem); vcMicMem = NULL;
        uiToast("Microphone not available");
        return;
    }
    if (musDsp) ndspChnWaveBufClear(VC_CH);
    vcMicPos = 0; vcRecN = 0; vcSendAt = 0; vcRecording = 1;
    uiToast("Recording... let go to send");
}

static void vcStopRec(void)
{
    vcMicStop();
    if (vcRecN < VC_RATE / 2) { uiToast("Too short: hold the button while you talk"); return; }
    vcOut->clip = ++vcClipNo + (int)(osGetTime() & 0x7000);
    vcEncode(vcOut, vcRec, vcRecN);
    vcSendAt = 0;
    uiToast("Voice message sent");
}

static void vcPlay(void)
{
    if (vcLast < 0 || !vcIn[vcLast]) { uiToast("No voice message yet"); return; }
    VcClip *c = vcIn[vcLast];
    if (vcMutedAt(c->name) >= 0) { uiToast("You muted them"); return; }
    if (!musDsp) { uiToast("No sound: needs sdmc:/3ds/dspfirm.cdc"); return; }
    if (!vcPlayPcm) vcPlayPcm = (s16 *)linearAlloc(VC_MAX * sizeof(s16));
    if (!vcPlayPcm) { uiToast("Not enough memory to play it"); return; }
    ndspChnWaveBufClear(VC_CH);
    vcDecode(c, vcPlayPcm);
    DSP_FlushDataCache(vcPlayPcm, c->samples * sizeof(s16));
    ndspChnReset(VC_CH);
    ndspChnSetInterp(VC_CH, NDSP_INTERP_LINEAR);
    ndspChnSetRate(VC_CH, VC_RATE);
    ndspChnSetFormat(VC_CH, NDSP_FORMAT_MONO_PCM16);
    float mix[12] = {0};
    mix[0] = mix[1] = 1.0f;
    ndspChnSetMix(VC_CH, mix);
    memset(&vcWave, 0, sizeof(vcWave));
    vcWave.data_vaddr = vcPlayPcm;
    vcWave.nsamples = c->samples;
    ndspChnWaveBufAdd(VC_CH, &vcWave);
}

static void vcToggleMute(void)
{
    if (vcLast < 0 || !vcIn[vcLast]) { uiToast("No one to mute yet"); return; }
    const char *name = vcIn[vcLast]->name;
    int i = vcMutedAt(name);
    if (i >= 0) { vcMuted[i][0] = 0; uiToast("Unmuted"); return; }
    for (i = 0; i < 8 && vcMuted[i][0]; i++) {}
    if (i == 8) i = 0;
    snprintf(vcMuted[i], sizeof(vcMuted[0]), "%s", name);
    if (musDsp) ndspChnWaveBufClear(VC_CH);
    uiToast("Muted");
}

static void vcGot(int slot, int node, const char *name, const NetVoice *v) // a piece of somebody's message
{
    if (!vcOn() || slot < 0 || slot >= MAX_PEERS) return;
    if (v->samples < 1 || v->samples > VC_MAX || v->total != (v->samples / 2 + VC_DATA - 1) / VC_DATA || v->seq >= v->total) return; // (never trust the network)
    if (!vcIn[slot]) vcIn[slot] = (VcClip *)calloc(1, sizeof(VcClip));
    VcClip *c = vcIn[slot];
    if (!c) return;
    if (c->node != node || c->clip != v->clip) {
        memset(c, 0, sizeof(*c));
        c->node = node; c->clip = v->clip; c->total = v->total; c->samples = v->samples;
    }
    if (c->done || v->total != c->total || v->samples != c->samples) return;
    snprintf(c->name, sizeof(c->name), "%s", name);
    c->heard = osGetTime();
    if (c->got[v->seq]) return;
    c->part[v->seq] = *v;
    c->got[v->seq] = 1;
    if (++c->have == c->total) {
        c->done = 1; vcLast = slot;
        if (vcMutedAt(c->name) < 0) {
            char b[64];
            snprintf(b, sizeof(b), "Voice message from %s (open Chat)", c->name);
            uiToast(b);
        }
        uiDyn = 1;
    }
}

static void vcNeed(const NetVoiceNeed *q) // somebody missed pieces of your message
{
    if (!vcOn() || !vcOut || q->to != (u16)netMyNode || q->clip != (u16)vcOut->clip) return;
    for (int i = 0; i < q->n && i < 32; i++)
        if (q->seq[i] < vcOut->total) netSendRaw(&vcOut->part[q->seq[i]], NPK_VOICE, sizeof(NetVoice));
}

static void vcUpdate(void) // once a frame while in a room
{
    int down = 0;
    if (vcOn() && chatOpen && uiMode == UI_PLAY && (hidKeysHeld() & KEY_TOUCH)) { // hold the "Talk" button
        touchPosition t;
        hidTouchRead(&t);
        down = t.px >= 6 && t.px < 130 && t.py >= 208 && t.py < 238;
    }
    if (down && !vcWasDown) vcStartRec();
    vcWasDown = down;
    if (vcRecording) {
        u32 end = micGetLastSampleOffset();
        while (vcMicPos != end && vcRecN < VC_MAX) {
            vcRec[vcRecN++] = *(s16 *)(vcMicMem + vcMicPos);
            vcMicPos = (vcMicPos + 2) % vcMicSize;
        }
        if (!down || vcRecN >= VC_MAX) vcStopRec();
    }
    vcDuck = vcRecording || (musDsp && ndspChnIsPlaying(VC_CH)); // music off while talking or listening
    if (!vcOn()) return;
    if (vcOut && vcSendAt < vcOut->total && !vcRecording && netTick % 3 == 0) // one piece at a time, not all at once
        netSendRaw(&vcOut->part[vcSendAt++], NPK_VOICE, sizeof(NetVoice));
    if (netTick % 60 != 30) return;
    for (int i = 0; i < MAX_PEERS; i++) { // ask again for what got lost
        VcClip *c = vcIn[i];
        if (!c || c->done || !c->total || osGetTime() - c->heard < 1500) continue;
        if (c->tries++ >= 5) { c->done = 1; vcLast = i; uiToast("A voice message arrived with gaps"); continue; }
        NetVoiceNeed q;
        memset(&q, 0, sizeof(q));
        q.clip = (u16)c->clip; q.to = (u16)c->node;
        for (int s = 0; s < c->total && q.n < 32; s++) if (!c->got[s]) q.seq[q.n++] = (u16)s;
        netSendRaw(&q, NPK_VNEED, sizeof(q));
    }
}

static void vcUiBase(void) // the buttons under the chat
{
    uiButton(B_VC_TALK, 6, 208, 130, 238, 12, RGB(255, 170, 215), RGB(225, 60, 150));
    uiTextShC(&fontB, 68, 215, "Hold: talk", WHITE);
    uiButton(B_VC_PLAY, 136, 208, 224, 238, 12, RGB(150, 225, 255), RGB(30, 130, 230));
    uiTextShC(&fontB, 180, 215, "Play", WHITE);
    uiButton(B_VC_MUTE, 230, 208, 314, 238, 12, RGB(215, 230, 245), RGB(150, 170, 195));
    uiTextShC(&fontB, 272, 215, "Mute", WHITE);
}
