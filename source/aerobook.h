// AeroBook (Game 5): post a short status, see your friends' posts, like them. Include after donate.h in main.c.
// Database: al/book/<key>/t = newest post, o1 and o2 = older ones, l = likes, c = comments ("Name|text").
// A new post starts with no likes and no comments.
#define AB_TEXT 80
#define AB_COM 3                 // newest comments shown
typedef struct {
    char name[NAME_MAX_LEN + 4], text[3][AB_TEXT + 1], com[AB_COM][64]; // text: newest, older, oldest
    int likes, liked, pic, nText, nCom;
} AbPost;
static AbPost abP[FR_MAX + 1];
static int abN;

static int abField(const char *json, const char *name, char *out) // one post out of the answer
{
    char find[12];
    snprintf(find, sizeof(find), "\"%s\":\"", name);
    const char *t = strstr(json, find);
    out[0] = 0;
    if (!t || !onString(t + strlen(find) - 1, out, AB_TEXT + 1)) return 0;
    for (char *q = out; *q; q++) if (*q < 32 || *q > 126) *q = '?';
    if (donBad(out)) out[0] = 0;
    return out[0] != 0;
}
static void abQuote(char *out, const char *t) // text -> JSON string
{
    int n = 0;
    out[n++] = '"';
    for (; *t; t++) { if (*t == '"' || *t == '\\') out[n++] = '\\'; out[n++] = *t; }
    out[n++] = '"'; out[n] = 0;
}
static int abShare(const char *text) // new post: the old ones move down. 1 = posted
{
    char me[52], path[128], old[2][AB_TEXT + 1], q[3][AB_TEXT * 2 + 3], j[600];
    if (!profName[0] || !onRegister(me)) return 0;
    snprintf(path, sizeof(path), "book/%s", me);
    if (!onHttp("GET", path, NULL)) return 0;
    abField(onBuf, "t", old[0]);
    abField(onBuf, "o1", old[1]);
    abQuote(q[0], text); abQuote(q[1], old[0]); abQuote(q[2], old[1]);
    snprintf(j, sizeof(j), "{\"t\":%s,\"o1\":%s,\"o2\":%s}", q[0], q[1], q[2]);
    return onHttp("PUT", path, j);
}

static void abScreen(int at, int old, const char *status)
{
    memcpy(uiBuf, uiBg, sizeof(uiBuf));
    uiGlass(10, 6, 310, 234, 16);
    uiTextC(&fontB, 160, 14, "AeroBook", NAVY, 255);
    if (status) uiTextC(&fontB, 160, 110, status, NAVY, 255);
    else if (!abN) uiTextC(&fontB, 160, 110, "No posts yet. Press X!", NAVY, 255);
    else {
        const AbPost *p = &abP[at];
        if (p->pic && phLoad(p->name)) phDraw(46, 64, 22);
        else uiDisc(46, 64, 22, RGB(210, 245, 255), RGB(60, 170, 245), 255, 255, 0);
        uiTextC(&fontB, 180, 50, p->name, NAVY, 255);
        if (old) uiTextC(&fontS, 180, 70, old == 1 ? "older post" : "oldest post", RGB(20, 80, 190), 255);
        const char *s = p->text[old];
        for (int line = 0; line < 3 && *s; line++) { // wrap the post
            char b[31];
            int n = (int)strlen(s);
            if (n > 30) { n = 30; while (n > 10 && s[n] != ' ') n--; if (n == 10) n = 30; }
            memcpy(b, s, n); b[n] = 0;
            uiTextC(&fontB, 160, 88 + line * 18, b, NAVY, 255);
            s += n;
            while (*s == ' ') s++;
        }
        char f[64];
        snprintf(f, sizeof(f), "%d like%s%s     %d / %d", p->likes, p->likes == 1 ? "" : "s", p->liked ? " (you too)" : "", at + 1, abN);
        uiTextC(&fontS, 160, 142, f, RGB(20, 80, 190), 255);
        for (int i = 0; !old && i < p->nCom; i++) uiTextC(&fontS, 160, 156 + i * 13, p->com[i], NAVY, 255);
    }
    uiTextC(&fontS, 160, 198, "Left/Right: friends  Up/Down: older  A: like", NAVY, 255);
    uiTextC(&fontS, 160, 214, "R: comment   X: post   Y: refresh   B: quit", NAVY, 255);
    uiPresent();
    gspWaitForVBlank();
}

static int abLoad(const char *me) // my post first, then my friends'. 0 = could not reach the database
{
    char path[128], key[52], mine[60];
    abN = 0;
    frLoad();
    snprintf(mine, sizeof(mine), "\"%s\":", me);
    for (int i = -1; i < frN; i++) {
        const char *name = i < 0 ? profName : frName[i];
        onKey(name, key);
        snprintf(path, sizeof(path), "book/%s", key);
        if (!onHttp("GET", path, NULL)) return 0;
        AbPost *p = &abP[abN];
        memset(p, 0, sizeof(*p));
        snprintf(p->name, sizeof(p->name), "%s", name);
        static const char *const field[3] = {"t", "o1", "o2"};
        for (int f = 0; f < 3; f++) if (abField(onBuf, field[f], p->text[p->nText])) p->nText++;
        if (!p->nText) continue;
        const char *c = strstr(onBuf, "\"c\":{");
        for (c = c ? c + 5 : NULL; c && (*c == '"' || *c == ',');) {
            char id[40], v[100];
            if (!(c = onString(c, id, sizeof(id))) || !(c = onString(c, v, sizeof(v)))) break;
            char *bar = strchr(v, '|');
            if (!bar || donBad(bar + 1)) continue;
            *bar = 0;
            if (p->nCom == AB_COM) { memmove(p->com[0], p->com[1], sizeof(p->com[0]) * (AB_COM - 1)); p->nCom--; }
            snprintf(p->com[p->nCom], sizeof(p->com[0]), "%.12s: %.36s", v, bar + 1);
            for (char *q = p->com[p->nCom]; *q; q++) if (*q < 32 || *q > 126) *q = '?';
            p->nCom++;
        }
        const char *l = strstr(onBuf, "\"l\":{");
        if (l) {
            const char *end = strchr(l + 5, '}'), *m = strstr(l + 5, mine);
            for (const char *q = l + 5; end && q < end; q++) if (*q == ':') p->likes++;
            p->liked = m && end && m < end;
        }
        p->pic = phLoad(name);
        if (!p->pic) { phFetch(name); p->pic = phLoad(name); } // (uses onBuf, so it comes last)
        abN++;
    }
    return 1;
}

static void abRun(void)
{
    char me[52], key[52], path[160], t[AB_TEXT + 1] = "";
    int at = 0, old = 0, load = 1;
    const char *status = NULL;
    if (!profName[0]) { uiToast("Log in first"); return; }
    abScreen(0, 0, "Connecting...");
    if (!onRegister(me)) return;
    while (aptMainLoop()) {
        if (load) { abScreen(0, 0, "Loading..."); status = abLoad(me) ? NULL : onErr; load = 0; at = old = 0; }
        hidScanInput();
        u32 k = hidKeysDown();
        if (k & KEY_B) break;
        if (k & KEY_Y) load = 1;
        if ((k & KEY_RIGHT) && abN) { at = (at + 1) % abN; old = 0; }
        if ((k & KEY_LEFT) && abN) { at = (at + abN - 1) % abN; old = 0; }
        if ((k & KEY_DOWN) && abN && old + 1 < abP[at].nText) old++;
        if ((k & KEY_UP) && old) old--;
        if ((k & KEY_R) && abN && !old && !status) {
            char com[37] = "", raw[64], q[136];
            if (uiAskText(com, 36, "Your comment", 1)) {
                if (donBad(com)) status = "Keep it friendly, please";
                else {
                    snprintf(raw, sizeof(raw), "%s|%s", profName, com);
                    abQuote(q, raw);
                    onKey(abP[at].name, key);
                    snprintf(path, sizeof(path), "book/%s/c", key);
                    if (onHttp("POST", path, q)) load = 1;
                    else status = onErr;
                }
            }
        }
        if ((k & KEY_A) && abN && !old && !abP[at].liked && !status) {
            onKey(abP[at].name, key);
            snprintf(path, sizeof(path), "book/%s/l/%s", key, me);
            if (onHttp("PUT", path, "1")) { abP[at].liked = 1; abP[at].likes++; }
            else status = onErr;
        }
        if ((k & KEY_X) && uiAskText(t, AB_TEXT, "What's on your mind?", 1)) {
            if (donBad(t)) status = "Keep it friendly, please";
            else if (abShare(t)) { t[0] = 0; load = 1; }
            else status = onErr;
        }
        abScreen(at, old, status);
    }
    while (aptMainLoop()) { hidScanInput(); if (!(hidKeysHeld() & KEY_B)) break; gspWaitForVBlank(); }
}
