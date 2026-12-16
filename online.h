// Online friends through a Firebase Realtime Database (include after My Friends in main.c)
#include <curl/curl.h>
#define ON_DB "https://aero-ecb3a-default-rtdb.asia-southeast1.firebasedatabase.app/al/"
extern const u8 cacert_pem[];
extern const u32 cacert_pem_size;
static char onBuf[4096];
static size_t onLen;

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
    CURL *c = onStart() ? curl_easy_init() : NULL;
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
    curl_easy_cleanup(c);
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
    if (!onPut(path, profName)) { uiToast("No internet connection"); return 0; }
    return 1;
}
static void onSync(void) // get new friends, then ask about waiting requests
{
    char me[52], path[128], list[4096], key[52], name[NAME_MAX_LEN + 4], msg[96];
    const char *p;
    if (!onRegister(me)) return;
    snprintf(path, sizeof(path), "fr/%s", me);
    if (onHttp("GET", path, NULL))
        for (p = onBuf; (p = onString(p, key, sizeof(key))) && (p = onString(p, name, sizeof(name)));) frAdd(name);
    snprintf(path, sizeof(path), "req/%s", me);
    if (!onHttp("GET", path, NULL)) return;
    memcpy(list, onBuf, sizeof(list));
    for (p = list; (p = onString(p, key, sizeof(key))) && (p = onString(p, name, sizeof(name)));) {
        SwkbdState kb; char dummy[4] = "";
        swkbdInit(&kb, SWKBD_TYPE_NORMAL, 2, 1);
        snprintf(msg, sizeof(msg), "%s wants to be friends!", name);
        swkbdSetHintText(&kb, msg);
        swkbdSetButton(&kb, SWKBD_BUTTON_LEFT, "No", false);
        swkbdSetButton(&kb, SWKBD_BUTTON_RIGHT, "Accept", true);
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
static void onAdd(const char *who)
{
    char me[52], them[52], path[128];
    if (!onRegister(me)) return;
    onKey(who, them);
    if (!strcmp(me, them)) { uiToast("That is your own name!"); return; }
    if (frFind(who) >= 0) { uiToast("Already in your friends"); return; }
    snprintf(path, sizeof(path), "users/%s", them);
    if (!onHttp("GET", path, NULL)) { uiToast("No internet connection"); return; }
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
