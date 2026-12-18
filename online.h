// Online friends through a Firebase Realtime Database (include after My Friends in main.c)
#include <curl/curl.h>
#define ON_DB "https://aero-ecb3a-default-rtdb.asia-southeast1.firebasedatabase.app/al/"
extern const u8 cacert_pem[];
extern const u32 cacert_pem_size;
static char onBuf[20000];
static size_t onLen;
static char onErr[96] = "Wi-Fi could not start";

static size_t onWrite(char *p, size_t s, size_t n, void *u)
{
    size_t got = s * n, room = sizeof(onBuf) - 1 - onLen, c = got < room ? got : room;
    (void)u; memcpy(onBuf + onLen, p, c); onLen += c; onBuf[onLen] = 0;
    return got;
}
static int onStart(void)
{
    static int ready;
    if (!netSocOn) {
        if (!netSocBuf) netSocBuf = memalign(0x1000, NET_SOC_SIZE);
        if (!netSocBuf || R_FAILED(socInit(netSocBuf, NET_SOC_SIZE))) return 0;
        netSocOn = 1;
    }
    if (!ready) { sslcInit(0); ready = !curl_global_init(CURL_GLOBAL_DEFAULT); }
    return ready;
}
static int onHttp(const char *method, const char *path, const char *body) // 1 = OK
{
    char url[320]; long code = 0;
    static CURL *c; // kept, so later requests reuse the connection
    if (onStart()) { if (!c) c = curl_easy_init(); else curl_easy_reset(c); }
    onLen = 0; onBuf[0] = 0;
    if (!c) return 0;
    struct curl_blob ca = { (void *)cacert_pem, cacert_pem_size, CURL_BLOB_NOCOPY };
    snprintf(url, sizeof(url), ON_DB "%s.json", path);
    curl_easy_setopt(c, CURLOPT_URL, url);
    curl_easy_setopt(c, CURLOPT_CAINFO_BLOB, &ca);
    curl_easy_setopt(c, CURLOPT_CUSTOMREQUEST, method);
    if (body) curl_easy_setopt(c, CURLOPT_POSTFIELDS, body);
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, onWrite);
    curl_easy_setopt(c, CURLOPT_TIMEOUT, 10L);
    CURLcode r = curl_easy_perform(c);
    curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &code);
    if (r != CURLE_OK) snprintf(onErr, sizeof(onErr), "Error %d: %s", (int)r, curl_easy_strerror(r));
    else if (code == 401) snprintf(onErr, sizeof(onErr), "Database locked: publish the Rules");
    else snprintf(onErr, sizeof(onErr), "Server error %ld", code);
    return r == CURLE_OK && code == 200;
}
static void onKey(const char *name, char *out) // name -> safe database key (ignores capital letters)
{
    int i = 0;
    for (; name[i] && i < 24; i++) sprintf(out + i * 2, "%02x", tolower((unsigned char)name[i]));
    out[i * 2] = 0;
}
static int onPut(const char *path, const char *name)
{
    char j[64]; int n = 0;
    j[n++] = '"';
    for (int i = 0; name[i] && i < 24; i++) { if (name[i] == '"' || name[i] == '\\') j[n++] = '\\'; j[n++] = name[i]; }
    j[n++] = '"'; j[n] = 0;
    return onHttp("PUT", path, j);
}
static const char *onString(const char *p, char *out, int max) // reads the next "text"
{
    int n = 0;
    if (!(p = strchr(p, '"'))) return NULL;
    for (p++; *p && *p != '"'; p++) { if (*p == '\\' && p[1]) p++; if (n < max - 1) out[n++] = *p; }
    out[n] = 0;
    return *p ? p + 1 : NULL;
}
static int onRegister(char *me)
{
    char path[128];
    if (!profName[0]) { uiToast("Log in first"); return 0; }
    onKey(profName, me);
    snprintf(path, sizeof(path), "users/%s", me);
    if (!onPut(path, profName)) { uiToast(onErr); return 0; }
    return 1;
}
static void onInbox(void);
static void onHouseUp(void);
static void onSync(void) // get new friends, then ask about waiting requests
{
    char me[52], path[128], list[4096], key[52], name[NAME_MAX_LEN + 4], msg[96];
    const char *p;
    if (!onRegister(me)) return;
    if (onHouseDirty) onHouseUp();
    onInbox();
    snprintf(path, sizeof(path), "fr/%s", me);
    if (onHttp("GET", path, NULL))
        for (p = onBuf; (p = onString(p, key, sizeof(key))) && (p = onString(p, name, sizeof(name)));) frAdd(name);
    snprintf(path, sizeof(path), "req/%s", me);
    if (!onHttp("GET", path, NULL)) return;
    memcpy(list, onBuf, sizeof(list)); list[sizeof(list) - 1] = 0;
    for (p = list; (p = onString(p, key, sizeof(key))) && (p = onString(p, name, sizeof(name)));) {
        SwkbdState kb; char dummy[4] = "";
        swkbdInit(&kb, SWKBD_TYPE_NORMAL, 2, 1);
        snprintf(msg, sizeof(msg), "%s wants to be friends!", name);
        swkbdSetHintText(&kb, tr(msg));
        swkbdSetButton(&kb, SWKBD_BUTTON_LEFT, tr("No"), false);
        swkbdSetButton(&kb, SWKBD_BUTTON_RIGHT, tr("Accept"), true);
        SwkbdButton b = swkbdInputText(&kb, dummy, sizeof(dummy));
        if (b != SWKBD_BUTTON_LEFT && b != SWKBD_BUTTON_RIGHT) continue; // closed: ask again later
        if (b == SWKBD_BUTTON_RIGHT) {
            if (frAdd(name) == -1) { uiToast("Your friends list is full"); return; }
            snprintf(path, sizeof(path), "fr/%s/%s", me, key);
            if (!onPut(path, name)) continue;
            snprintf(path, sizeof(path), "fr/%s/%s", key, me);
            if (!onPut(path, profName)) continue;
        }
        snprintf(path, sizeof(path), "req/%s/%s", me, key);
        onHttp("DELETE", path, NULL);
    }
}
static void onInbox(void);
static void onAdd(const char *who)
{
    char me[52], them[52], path[128];
    if (!onRegister(me)) return;
    onKey(who, them);
    if (!strcmp(me, them)) { uiToast("That is your own name!"); return; }
    if (frFind(who) >= 0) { uiToast("Already in your friends"); return; }
    snprintf(path, sizeof(path), "users/%s", them);
    if (!onHttp("GET", path, NULL)) { uiToast(onErr); return; }
    if (!strcmp(onBuf, "null")) { uiToast("No player with that name yet"); return; }
    snprintf(path, sizeof(path), "req/%s/%s", them, me);
    uiToast(onPut(path, profName) ? "Friend request sent!" : "Could not send");
}
static void onRemove(const char *who)
{
    char me[52], them[52], path[128];
    if (!onRegister(me)) return;
    onKey(who, them);
    snprintf(path, sizeof(path), "fr/%s/%s", me, them); onHttp("DELETE", path, NULL);
    snprintf(path, sizeof(path), "fr/%s/%s", them, me); onHttp("DELETE", path, NULL);
}

// ---- Messages to friends who are far away ----
static int onNode(const char *name) // a made-up player number, so their chat has its own history
{
    u32 h = 2166136261u;
    for (; *name; name++) h = (h ^ (u8)tolower((unsigned char)*name)) * 16777619u;
    return (int)(0x10000 + (h & 0xFFFFFF));
}
static int onSend(const char *to, const char *text)
{
    char them[52], path[128], j[200]; int n = 0;
    char raw[96];
    if (!onStart()) { uiToast(onErr); return 0; }
    onKey(to, them);
    snprintf(raw, sizeof(raw), "%s|%s", profName, text);
    j[n++] = '"';
    for (int i = 0; raw[i] && n < 196; i++) { if (raw[i] == '"' || raw[i] == '\\') j[n++] = '\\'; j[n++] = raw[i]; }
    j[n++] = '"'; j[n] = 0;
    snprintf(path, sizeof(path), "msg/%s", them);
    if (!onHttp("POST", path, j)) { uiToast(onErr); return 0; }
    return 1;
}
static void onInbox(void) // fetch my messages, show them, then remove them from the server
{
    static char list[4096];
    char me[52], path[128], id[40], v[120], note[64];
    const char *p;
    if (!profName[0] || !onStart()) return;
    onKey(profName, me);
    snprintf(path, sizeof(path), "msg/%s", me);
    if (!onHttp("GET", path, NULL)) { uiToast(onErr); return; }
    memcpy(list, onBuf, sizeof(list)); list[sizeof(list) - 1] = 0;
    for (p = list; (p = onString(p, id, sizeof(id))) && (p = onString(p, v, sizeof(v)));) {
        char *text = strchr(v, '|');
        if (!text) continue;
        *text++ = 0;
        if (frFind(v) >= 0) { // only friends can message you
            chatAddEx(v, text, 0, 1, onNode(v));
            snprintf(note, sizeof(note), "New message from %s", v);
            uiToast(note);
        }
        snprintf(path, sizeof(path), "msg/%s/%s", me, id);
        onHttp("DELETE", path, NULL);
    }
}

// ---- Profile picture: take or load it, share it, fetch a friend's ----
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#include "stb_image.h"

static int phFromSD(void)
{
    const char *p = "sdmc:/3ds/BubbleHunt/photo.jpg";
    int w, h, n;
    if (!stbi_info(p, &w, &h, &n)) p = "sdmc:/3ds/BubbleHunt/photo.png";
    if (!stbi_info(p, &w, &h, &n)) { uiToast("Put photo.jpg in 3ds/BubbleHunt"); return 0; }
    if ((long long)w * h > 6000000) { uiToast("Photo too big: make it smaller"); return 0; }
    u8 *img = stbi_load(p, &w, &h, &n, 3);
    if (!img) { uiToast("Could not open that photo"); return 0; }
    int s = w < h ? w : h; // middle square
    for (int y = 0; y < 64; y++)
        for (int x = 0; x < 64; x++) {
            u8 *c = img + (((h - s) / 2 + y * s / 64) * w + (w - s) / 2 + x * s / 64) * 3;
            phPix[y * 64 + x] = (u16)((c[0] >> 3) << 11 | (c[1] >> 2) << 5 | c[2] >> 3);
        }
    stbi_image_free(img);
    return 1;
}
static int phFromCamera(void)
{
    u32 bytes = 0; int ok = 0;
    u16 *buf = malloc(160 * 120 * 2);
    if (!buf || R_FAILED(camInit())) { free(buf); uiToast("Camera not available"); return 0; }
    CAMU_SetSize(SELECT_IN1, SIZE_QQVGA, CONTEXT_A);
    CAMU_SetOutputFormat(SELECT_IN1, OUTPUT_RGB_565, CONTEXT_A);
    CAMU_GetMaxBytes(&bytes, 160, 120);
    CAMU_SetTransferBytes(PORT_CAM1, bytes, 160, 120);
    CAMU_Activate(SELECT_IN1);
    CAMU_ClearBuffer(PORT_CAM1);
    CAMU_StartCapture(PORT_CAM1);
    for (int i = 0; i < 20; i++) { // the first frames are dark
        Handle ev = 0;
        if (R_FAILED(CAMU_SetReceiving(&ev, buf, PORT_CAM1, 160 * 120 * 2, (s16)bytes))) { ok = 0; break; }
        ok = !R_FAILED(svcWaitSynchronization(ev, 1000000000LL));
        svcCloseHandle(ev);
        if (!ok) break;
    }
    CAMU_StopCapture(PORT_CAM1);
    CAMU_Activate(SELECT_NONE);
    camExit();
    if (ok)
        for (int y = 0; y < 64; y++)
            for (int x = 0; x < 64; x++) phPix[y * 64 + x] = buf[y * 120 / 64 * 160 + 20 + x * 120 / 64];
    else uiToast("Camera did not answer");
    free(buf);
    return ok;
}
static void phUpload(void)
{
    static char j[64 * 64 * 4 + 3];
    char me[52], path[128];
    if (!onRegister(me)) return;
    j[0] = '"';
    for (int i = 0; i < 64 * 64; i++) sprintf(j + 1 + i * 4, "%04x", phPix[i]);
    strcpy(j + 1 + 64 * 64 * 4, "\"");
    snprintf(path, sizeof(path), "pfp/%s", me);
    uiToast(onHttp("PUT", path, j) ? "Profile picture saved!" : onErr);
}
static void phFetch(const char *name)
{
    char them[52], path[128];
    if (!onStart()) return;
    onKey(name, them);
    snprintf(path, sizeof(path), "pfp/%s", them);
    if (!onHttp("GET", path, NULL) || onLen != 64 * 64 * 4 + 2) return;
    for (int i = 0; i < 64 * 64; i++) {
        char h[5]; memcpy(h, onBuf + 1 + i * 4, 4); h[4] = 0;
        phPix[i] = (u16)strtoul(h, NULL, 16);
    }
    phSave(name);
}
static void phMenu(void)
{
    SwkbdState kb; char dummy[4] = "";
    swkbdInit(&kb, SWKBD_TYPE_NORMAL, 3, 1);
    swkbdSetHintText(&kb, "New profile picture? Camera takes it right away");
    swkbdSetButton(&kb, SWKBD_BUTTON_LEFT, tr("No"), false);
    swkbdSetButton(&kb, SWKBD_BUTTON_MIDDLE, "SD card", true);
    swkbdSetButton(&kb, SWKBD_BUTTON_RIGHT, "Camera", true);
    SwkbdButton b = swkbdInputText(&kb, dummy, sizeof(dummy));
    int ok = b == SWKBD_BUTTON_MIDDLE ? phFromSD() : b == SWKBD_BUTTON_RIGHT ? phFromCamera() : 0;
    if (ok) { phSave(profName); phUpload(); }
}

// ---- Houses: share yours online so friends can visit while you are away, and fetch a friend's ----
static Peer onVisitPeer; // the far-away friend being visited
static void onHouseUp(void)
{
    static char j[sizeof(NetHouse) * 2 + 3];
    NetHouse nh; char me[52], path[128];
    if (!profName[0] || netVisit || !onStart()) return;
    netPackHouse(&nh);
    j[0] = '"';
    for (size_t i = 0; i < sizeof(nh); i++) sprintf(j + 1 + i * 2, "%02x", ((u8 *)&nh)[i]);
    strcpy(j + 1 + sizeof(nh) * 2, "\"");
    onKey(profName, me);
    snprintf(path, sizeof(path), "house/%s", me);
    if (onHttp("PUT", path, j)) onHouseDirty = 0;
}
static int onHouseGet(const char *name, Peer *out) // 1 = loaded into out, ready for netBeginVisit
{
    char them[52], path[128]; NetHouse nh;
    if (!onStart()) { uiToast(onErr); return 0; }
    onKey(name, them);
    snprintf(path, sizeof(path), "house/%s", them);
    if (!onHttp("GET", path, NULL)) { uiToast(onErr); return 0; }
    if (onLen != sizeof(NetHouse) * 2 + 2) { uiToast("They have not shared their house yet"); return 0; }
    for (size_t i = 0; i < sizeof(nh); i++) {
        char h[3] = { onBuf[1 + i * 2], onBuf[2 + i * 2], 0 };
        ((u8 *)&nh)[i] = (u8)strtoul(h, NULL, 16);
    }
    memset(out, 0, sizeof(*out));
    out->used = out->hasHouse = 1;
    out->node = onNode(name);
    snprintf(out->name, sizeof(out->name), "%s", name);
    out->house = nh;
    return 1;
}
