// Friends Camp: room 1 on the relay. Log in with the shared invite code, then open-mic voice chat (like a call).
// Included after online.h. The relay (server.py) checks every login and never passes voice on outside this room.
#include <mbedtls/md.h>

#define FC_FILE SAVE_DIR "/friends.txt"
#define VC_RATE 8180
#define VC_DATA 800                    // bytes of sound in one packet (2 samples a byte)
#define VC_SPP (VC_DATA * 2)           // samples in one packet (1600 = about 0.2 seconds)
#define VC_MICBUF 0x8000
#define VC_CH 4                        // first sound channel for voices (0 - 3 are the game's); one channel per other player
#define VC_RING 6                      // packets kept per speaker
#define VC_MAXQ 4                      // more than this waiting = too far behind: drop (keeps the delay short)
#define VC_GATE 200                    // how loud (average) counts as talking. Raise it if the room noise is sent, lower it if people can't hear you
#define VC_GATE_BUSY 700               // the same, while you hear somebody else (so the speaker's echo is not sent, but you can talk over them)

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

// ---- Voice chat: the mic stays open, talking is squeezed to 4 bits a sample and sent in small pieces ----
typedef struct { NetHdr h; u16 clip, seq, total, pad; u32 samples; s16 pred; u8 index, pad2; u8 data[VC_DATA]; } NetVoice;
typedef struct { NetHdr h; u16 clip, to, n, pad; u16 seq[32]; } NetVoiceNeed; // (not used any more, kept so old packets are still the right size)
typedef struct {
    int node, state, have, head;       // state: 0 = quiet, 1 = filling up, 2 = playing
    u16 clip, lastSeq;
    u64 primedAt;
    s16 *pcm;                          // VC_RING pieces
    ndspWaveBuf wb[VC_RING];
} VcRx;

static VcRx *vcRx[MAX_PEERS];          // one per other player
static s16 *vcCap;
static u8 *vcMicMem;
static u32 vcMicPos, vcMicSize;
static int vcCapN, vcHang, vcTalking, vcMicMuted, vcMicFail, vcJoined, vcNoDspSaid, vcEncPred, vcEncIdx;
static u16 vcStream, vcSeq;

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

static int vcCampOn(void) { return netMode == NET_CLIENT && netWifi && netRoomNo == 1; } // Friends Camp: everybody hears everybody
static int vcOn(void) { return vcCampOn() || callState == CALL_ON; }                       // ... or you are in a call (see the end of this file)

static int vcQueued(const VcRx *r)
{
    int n = 0;
    for (int i = 0; i < VC_RING; i++) if (r->wb[i].status == NDSP_WBUF_QUEUED || r->wb[i].status == NDSP_WBUF_PLAYING) n++;
    return n;
}

static int vcPlayingAny(void)
{
    for (int i = 0; i < MAX_PEERS; i++) if (vcRx[i] && vcRx[i]->state) return 1;
    return 0;
}

static void vcMicStop(void)
{
    vcTalking = 0; vcHang = 0; vcCapN = 0;
    if (!vcMicMem) return;
    MICU_StopSampling();
    micExit();
    free(vcMicMem);
    vcMicMem = NULL;
}

static void vcMicStart(void)
{
    if (vcMicMem || vcMicFail) return;
    if (!vcCap) vcCap = (s16 *)malloc(VC_SPP * sizeof(s16));
    vcMicMem = (u8 *)memalign(0x1000, VC_MICBUF);
    if (!vcCap || !vcMicMem || R_FAILED(micInit(vcMicMem, VC_MICBUF))) {
        free(vcMicMem); vcMicMem = NULL; vcMicFail = 1;
        uiToast("Microphone not available");
        return;
    }
    vcMicSize = micGetSampleDataSize();
    MICU_SetGain(60);
    if (R_FAILED(MICU_StartSampling(MICU_ENCODING_PCM16_SIGNED, MICU_SAMPLE_RATE_8180, 0, vcMicSize, true))) {
        micExit(); free(vcMicMem); vcMicMem = NULL; vcMicFail = 1;
        uiToast("Microphone not available");
        return;
    }
    vcMicPos = micGetLastSampleOffset();
    vcCapN = 0;
    vcStream = (u16)(osGetTime() & 0xFFFF);
}

static void vcReset(void) // leaving the room, or joining one
{
    vcMicStop();
    for (int i = 0; i < MAX_PEERS; i++) {
        if (!vcRx[i]) continue;
        if (musDsp) ndspChnWaveBufClear(VC_CH + i);
        if (vcRx[i]->pcm) linearFree(vcRx[i]->pcm);
        free(vcRx[i]);
        vcRx[i] = NULL;
    }
    free(vcCap); vcCap = NULL;
    vcMicMuted = vcMicFail = vcJoined = vcNoDspSaid = 0;
    vcDuck = 0;
    callState = CALL_NONE; callNode = 0; // (leaving the room ends a call)
}

static void vcToggleMute(void) // the Mute button: your own mic
{
    vcMicMuted ^= 1;
    if (vcMicMuted) vcMicStop();
    uiToast(vcMicMuted ? "Mic muted: nobody hears you" : "Mic on: everyone can hear you");
    uiBaseDirty = 1;
}

static void vcSendChunk(void) // one piece of what you said (about 0.2 seconds)
{
    static NetVoice v;
    long sum = 0;
    for (int i = 0; i < VC_SPP; i++) sum += vcCap[i] < 0 ? -vcCap[i] : vcCap[i];
    int loud = (sum / VC_SPP) > (vcPlayingAny() ? VC_GATE_BUSY : VC_GATE); // (louder needed while you hear others, so the speaker's echo is not sent)
    if (loud) vcHang = 3; // keep sending a little after you stop, so word ends are not cut
    int send = loud || vcHang > 0;
    if (!loud && vcHang > 0) vcHang--;
    if (!send) { vcTalking = 0; return; }
    if (!vcTalking) { vcTalking = 1; vcEncPred = 0; vcEncIdx = 0; }
    memset(&v, 0, sizeof(v));
    v.clip = vcStream; v.seq = vcSeq++; v.total = 1; v.samples = VC_SPP;
    v.pad = vcCampOn() ? 0 : (u16)callNode; // in a call: who it is for (the relay only passes it on to them)
    v.pred = (s16)vcEncPred; v.index = (u8)vcEncIdx; // (so every piece can be decoded on its own)
    for (int i = 0; i < VC_SPP; i++)
        v.data[i / 2] |= (u8)(vcCode(vcCap[i], &vcEncPred, &vcEncIdx) << ((i & 1) * 4));
    netSendRaw(&v, vcCampOn() ? NPK_VOICE : NPK_CVOICE, sizeof(v)); // (a call uses its own type: the relay only blocks NPK_VOICE outside Friends Camp)
}

static void vcGot(int slot, int node, const char *name, const NetVoice *v) // a piece of somebody's voice
{
    (void)name;
    if (!vcOn() || slot < 0 || slot >= MAX_PEERS || v->samples != VC_SPP) return; // (never trust the network)
    if (!vcCampOn()) { // in a call, only the other person's voice, and only when it is meant for me
        if (node != callNode || v->pad != (u16)netMyNode) return;
        callAge = 600;
    }
    if (!musDsp) {
        if (!vcNoDspSaid) { vcNoDspSaid = 1; uiToast("Can't hear voices: needs sdmc:/3ds/dspfirm.cdc"); }
        return;
    }
    if (!vcRx[slot]) vcRx[slot] = (VcRx *)calloc(1, sizeof(VcRx));
    VcRx *r = vcRx[slot];
    if (!r) return;
    if (!r->pcm) r->pcm = (s16 *)linearAlloc(VC_RING * VC_SPP * sizeof(s16));
    if (!r->pcm) return;
    int ch = VC_CH + slot;
    if (r->node != node || r->clip != v->clip) { r->node = node; r->clip = v->clip; r->have = 0; } // a new stream
    if (r->have && (s16)(v->seq - r->lastSeq) <= 0) return;  // old or repeated
    if (r->state == 0) { // somebody starts talking: get the channel ready, wait for a second piece before playing
        memset(r->wb, 0, sizeof(r->wb));
        r->head = 0;
        ndspChnReset(ch);
        ndspChnSetInterp(ch, NDSP_INTERP_LINEAR);
        ndspChnSetRate(ch, VC_RATE);
        ndspChnSetFormat(ch, NDSP_FORMAT_MONO_PCM16);
        float mix[12] = {0};
        mix[0] = mix[1] = 1.0f;
        ndspChnSetMix(ch, mix);
        ndspChnSetPaused(ch, true);
        r->state = 1;
        r->primedAt = osGetTime();
    }
    int queued = vcQueued(r), i = r->head % VC_RING;
    if (queued >= VC_MAXQ || r->wb[i].status == NDSP_WBUF_QUEUED || r->wb[i].status == NDSP_WBUF_PLAYING) return; // too far behind
    s16 *out = r->pcm + i * VC_SPP;
    int pred = v->pred, idx = v->index > 88 ? 88 : v->index;
    for (int k = 0; k < VC_SPP; k++) {
        vcApply((v->data[k / 2] >> ((k & 1) * 4)) & 15, &pred, &idx);
        out[k] = (s16)pred;
    }
    DSP_FlushDataCache(out, VC_SPP * sizeof(s16));
    memset(&r->wb[i], 0, sizeof(r->wb[i]));
    r->wb[i].data_vaddr = out;
    r->wb[i].nsamples = VC_SPP;
    ndspChnWaveBufAdd(ch, &r->wb[i]);
    r->head++;
    r->lastSeq = v->seq; r->have = 1;
    if (r->state == 1 && queued + 1 >= 2) { ndspChnSetPaused(ch, false); r->state = 2; }
}

static void vcNeed(const NetVoiceNeed *q) { (void)q; } // (no more asking for lost pieces: a gap in a live voice is fine)

static void vcUpdate(void) // once a frame while in a room
{
    if (!vcOn()) { vcMicStop(); vcDuck = 0; return; }
    if (!vcJoined) { vcJoined = 1; uiToast(vcCampOn() ? "Voice chat is on: open Chat to mute" : "Call connected: open Chat to mute"); }
    if (vcMicMuted) vcMicStop(); else vcMicStart();
    if (vcMicMem) {
        u32 end = micGetLastSampleOffset();
        int backlog = (int)((end + vcMicSize - vcMicPos) % vcMicSize) / 2;
        if (backlog > VC_SPP * 3) { vcMicPos = end; vcCapN = 0; } // the game was paused (keyboard...): skip the old sound
        while (vcMicPos != end) {
            vcCap[vcCapN++] = *(s16 *)(vcMicMem + vcMicPos);
            vcMicPos = (vcMicPos + 2) % vcMicSize;
            if (vcCapN == VC_SPP) { vcSendChunk(); vcCapN = 0; }
        }
    }
    for (int i = 0; i < MAX_PEERS; i++) {
        VcRx *r = vcRx[i];
        if (!r || !r->state) continue;
        if (r->state == 1 && osGetTime() - r->primedAt > 500) { ndspChnSetPaused(VC_CH + i, false); r->state = 2; } // only one piece came: play it
        else if (r->state == 2 && vcQueued(r) == 0) r->state = 0; // finished: ready for the next talk
    }
    vcDuck = vcTalking || vcPlayingAny(); // music off while talking or listening
    int sig = vcTalking | vcMicMuted << 1;
    for (int i = 0; i < MAX_PEERS; i++) sig |= ((vcRx[i] && vcRx[i]->state) << (2 + i)) | ((peers[i].used && peers[i].hasLook) << (5 + i));
    static int vcSig;
    if (sig != vcSig) { vcSig = sig; if (chatOpen) uiDyn = 1; } // the "who is online" bar changed
}

static void vcChip(int x, const char *name, int talking, u32 dot) // one name in the "who is online" bar
{
    char b[NAME_MAX_LEN + 4];
    snprintf(b, sizeof(b), "%s", name);
    for (int n = (int)strlen(b); n > 1 && uiTextW(&fontS, b) > 60; ) b[--n] = 0; // (long names are cut to fit)
    uiBox(x, 12, x + 9, 21, 4.5f, dot, dot, 255, 255, 0);
    uiText(&fontS, x + 13, 8, b, NAVY, 255);
    (void)talking;
}

static void vcRoster(void) // the top bar of the chat in Friends Camp: you and everyone online, with a green dot while they talk
{
    int x = 12, n = 0;
    vcChip(x, "You", vcTalking, vcMicMuted ? RGB(230, 70, 70) : vcTalking ? RGB(60, 220, 90) : RGB(150, 170, 195));
    for (int k = 0; k < MAX_PEERS; k++) {
        if (!peers[k].used || !peers[k].hasLook) continue;
        x += 76; n++;
        int talk = vcRx[k] && vcRx[k]->state;
        vcChip(x, peers[k].name[0] ? peers[k].name : "Friend", talk, talk ? RGB(60, 220, 90) : RGB(150, 170, 195));
    }
    if (!n) uiText(&fontS, x + 62, 8, "Waiting for friends...", RGB(40, 110, 190), 255);
}

static void vcUiBase(void) // under the chat
{
    uiTextC(&fontS, 68, 217, vcMicMuted ? "Your mic is off" : vcCampOn() ? "Voice chat: mic is on" : "In a call: mic is on", NAVY, 255);
    if (vcMicMuted) uiButton(B_VC_MUTE, 136, 208, 314, 238, 12, RGB(215, 230, 245), RGB(150, 170, 195));
    else uiButton(B_VC_MUTE, 136, 208, 314, 238, 12, RGB(255, 170, 215), RGB(225, 60, 150));
    uiTextShC(&fontB, 225, 215, vcMicMuted ? "Unmute" : "Mute", WHITE);
}

// ---- Voice calls: a "Call" button on the Friend Card in the Aero PC Messenger ----
// Two players in the same room. The caller rings (CL_RING, again every 1.5 s), the other taps Answer or Decline (CL_YES / CL_NO).
// While the call is on, both send CL_YES every 2 seconds as a keep-alive, and hang up with CL_END (sent a few times: the wire is lossy).
// The voice itself is the same 4-bit voice as Friends Camp, but every piece carries the other player's node in NetVoice.pad.
// It is sent as NPK_CVOICE (the relay only blocks NPK_VOICE, so server.py needs no change). The game drops any voice that is not from the person you are in a call with.
// In Friends Camp everybody can already hear everybody, so calls are not needed there.
enum { CL_RING = 1, CL_YES, CL_NO, CL_END };
typedef struct { NetHdr h; u16 txn, to; u8 op, pad[3]; } NetCall;
static u16 callTxn;
static char callName[NAME_MAX_LEN + 4];

static void callSend(int op, int node, u16 txn)
{
    NetCall c;
    memset(&c, 0, sizeof(c));
    c.txn = txn; c.to = (u16)node; c.op = (u8)op;
    netSendRaw(&c, NPK_CALL, sizeof(c));
}

static void callEnd(int tell, const char *msg) // hang up (tell = also tell the other player)
{
    if (tell && callState != CALL_NONE) for (int i = 0; i < 3; i++) callSend(CL_END, callNode, callTxn);
    callState = CALL_NONE; callNode = 0; callAge = 0;
    vcMicStop(); vcDuck = 0;
    if (msg && msg[0]) uiToast(msg);
    uiBaseDirty = uiDyn = 1;
}

static void callConnect(void)
{
    char m[96];
    callState = CALL_ON; callAge = 600;
    vcMicMuted = 0; vcJoined = 1;
    snprintf(m, sizeof(m), tr("In a call with %s"), callName);
    uiToast(m);
    uiBaseDirty = uiDyn = 1;
}

static void callStart(int k) // the Call button (peers[k] is in your room)
{
    static u16 seq = 1;
    char m[96];
    if (netMode == NET_OFF || k < 0 || k >= MAX_PEERS || !peers[k].used || !peers[k].hasLook || !peers[k].name[0]) { uiToast("They are not in your room"); return; }
    if (vcCampOn()) { uiToast("Friends Camp already has open voice"); return; }
    if (callState != CALL_NONE) {
        if (callNode == peers[k].node) callEnd(1, callState == CALL_ON ? "Call ended" : "Call cancelled");
        else uiToast("You are already in a call");
        return;
    }
    seq = seq >= 65000 ? 2 : seq + 1;
    callTxn = (u16)(seq ^ (netMyNode << 10));
    if (!callTxn) callTxn = 1;
    callState = CALL_OUT; callNode = peers[k].node; callAge = 1800; // (about 30 seconds of ringing)
    snprintf(callName, sizeof(callName), "%s", peers[k].name);
    callSend(CL_RING, callNode, callTxn);
    snprintf(m, sizeof(m), tr("Calling %s..."), callName);
    uiToast(m);
    uiBaseDirty = uiDyn = 1;
}

static void callHandle(const NetCall *c, int k) // a call packet from peers[k] (called from netHandle)
{
    char m[96];
    if (k < 0 || k >= MAX_PEERS || c->to != (u16)netMyNode || !peers[k].hasLook || !peers[k].name[0]) return;
    int node = peers[k].node;
    if (c->op == CL_RING) {
        if (vcCampOn()) { callSend(CL_NO, node, c->txn); return; }
        if (callState == CALL_NONE) {
            callState = CALL_IN; callNode = node; callTxn = c->txn; callAge = 900;
            snprintf(callName, sizeof(callName), "%s", peers[k].name);
            snprintf(m, sizeof(m), tr("%s is calling you!"), callName);
            uiToast(m); toastT = 360;
            uiBaseDirty = 1;
        } else if (callNode != node) callSend(CL_NO, node, c->txn);        // busy with somebody else
        else if (callState == CALL_IN) { callTxn = c->txn; callAge = 900; } // (they keep ringing while they wait)
        else if (callState == CALL_OUT) { callTxn = c->txn; callConnect(); callSend(CL_YES, node, c->txn); } // you called each other: connected
        else callSend(CL_YES, node, c->txn);                                // (our yes was lost: say it again)
        return;
    }
    if (callState == CALL_NONE || callNode != node) {
        if (c->op == CL_YES) callSend(CL_END, node, c->txn); // (they think we are talking: tell them we are not)
        return;
    }
    if (c->op == CL_YES) {
        if (callState == CALL_OUT && c->txn == callTxn) callConnect();
        else if (callState == CALL_ON) callAge = 600;
    } else if (c->op == CL_NO) {
        if (callState == CALL_OUT) { snprintf(m, sizeof(m), tr("%s cannot talk right now"), callName); callEnd(0, m); }
    } else if (c->op == CL_END) {
        callEnd(0, callState == CALL_IN ? "Missed call" : "Call ended");
    }
}

static void callAnswer(void) // somebody is ringing: a small question with two buttons
{
    SwkbdState kb;
    char dummy[4] = "", msg[96];
    snprintf(msg, sizeof(msg), tr("%s is calling you!"), callName);
    swkbdInit(&kb, SWKBD_TYPE_NORMAL, 2, 1);
    swkbdSetHintText(&kb, msg);
    swkbdSetButton(&kb, SWKBD_BUTTON_LEFT, tr("Decline"), false);
    swkbdSetButton(&kb, SWKBD_BUTTON_RIGHT, tr("Answer"), true);
    SwkbdButton b = swkbdInputText(&kb, dummy, sizeof(dummy));
    if (callState != CALL_IN) return;                // (hung up or left while the keyboard was open)
    if (b == SWKBD_BUTTON_RIGHT) {
        callConnect();
        callSend(CL_YES, callNode, callTxn);
    } else {
        callSend(CL_NO, callNode, callTxn);
        callEnd(0, NULL);
        uiToast("Call declined");
    }
    uiBaseDirty = uiDyn = 1;
}

static void callTick(void) // every frame in a room
{
    if (callState == CALL_NONE) return;
    int found = 0;
    for (int i = 0; i < MAX_PEERS; i++) if (peers[i].used && peers[i].node == callNode) found = 1;
    if (netMode == NET_OFF || !found) { callEnd(0, "Call ended"); return; } // (they left the room)
    if (--callAge <= 0) {
        char m[96];
        if (callState == CALL_OUT) { snprintf(m, sizeof(m), tr("No answer from %s"), callName); callEnd(1, m); }
        else if (callState == CALL_IN) callEnd(0, "Missed call");
        else callEnd(1, "Call lost");
        return;
    }
    if (callState == CALL_OUT && netTick % 90 == 23) callSend(CL_RING, callNode, callTxn);
    else if (callState == CALL_ON && netTick % 120 == 47) callSend(CL_YES, callNode, callTxn);
    else if (callState == CALL_IN) callAnswer();
}
