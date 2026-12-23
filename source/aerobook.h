// AeroBook (Game 5): post a short status, see your friends' posts, like them. Include after donate.h in main.c.
// Database: al/book/<key of name>/t = the post, al/book/<key>/l/<key of liker> = a like. A new post starts with no likes.
#define AB_TEXT 80
typedef struct { char name[NAME_MAX_LEN + 4], text[AB_TEXT + 1]; int likes, liked, pic; } AbPost;
static AbPost abP[FR_MAX + 1];
static int abN;

static void abScreen(int at, const char *status)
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
        uiTextC(&fontB, 180, 56, p->name, NAVY, 255);
        const char *s = p->text;
        for (int line = 0; line < 3 && *s; line++) { // wrap the post
            char b[31];
            int n = (int)strlen(s);
            if (n > 30) { n = 30; while (n > 10 && s[n] != ' ') n--; if (n == 10) n = 30; }
            memcpy(b, s, n); b[n] = 0;
            uiTextC(&fontB, 160, 100 + line * 20, b, NAVY, 255);
            s += n;
            while (*s == ' ') s++;
        }
        char f[64];
        snprintf(f, sizeof(f), "%d like%s%s     %d / %d", p->likes, p->likes == 1 ? "" : "s", p->liked ? " (you too)" : "", at + 1, abN);
        uiTextC(&fontS, 160, 176, f, RGB(20, 80, 190), 255);
    }
    uiTextC(&fontS, 160, 198, "Left/Right: browse     A: like", NAVY, 255);
    uiTextC(&fontS, 160, 214, "X: new post     Y: refresh     B: quit", NAVY, 255);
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
        const char *t = strstr(onBuf, "\"t\":\"");
        if (!t) continue;
        AbPost *p = &abP[abN];
        memset(p, 0, sizeof(*p));
        snprintf(p->name, sizeof(p->name), "%s", name);
        if (!onString(t + 4, p->text, sizeof(p->text))) continue;
        for (char *q = p->text; *q; q++) if (*q < 32 || *q > 126) *q = '?';
        if (donBad(p->text)) continue;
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
    int at = 0, load = 1;
    const char *status = NULL;
    if (!profName[0]) { uiToast("Log in first"); return; }
    abScreen(0, "Connecting...");
    if (!onRegister(me)) return;
    while (aptMainLoop()) {
        if (load) { abScreen(0, "Loading..."); status = abLoad(me) ? NULL : onErr; load = 0; at = 0; }
        hidScanInput();
        u32 k = hidKeysDown();
        if (k & KEY_B) break;
        if (k & KEY_Y) load = 1;
        if ((k & KEY_RIGHT) && abN) at = (at + 1) % abN;
        if ((k & KEY_LEFT) && abN) at = (at + abN - 1) % abN;
        if ((k & KEY_A) && abN && !abP[at].liked && !status) {
            onKey(abP[at].name, key);
            snprintf(path, sizeof(path), "book/%s/l/%s", key, me);
            if (onHttp("PUT", path, "1")) { abP[at].liked = 1; abP[at].likes++; }
            else status = onErr;
        }
        if ((k & KEY_X) && uiAskText(t, AB_TEXT, "What's on your mind?", 1)) {
            if (donBad(t)) status = "Keep it friendly, please";
            else {
                char j[AB_TEXT * 2 + 16];
                int n = sprintf(j, "{\"t\":\"");
                for (const char *q = t; *q; q++) { if (*q == '"' || *q == '\\') j[n++] = '\\'; j[n++] = *q; }
                strcpy(j + n, "\"}");
                snprintf(path, sizeof(path), "book/%s", me);
                if (onHttp("PUT", path, j)) { t[0] = 0; load = 1; }
                else status = onErr;
            }
        }
        abScreen(at, status);
    }
    while (aptMainLoop()) { hidScanInput(); if (!(hidKeysHeld() & KEY_B)) break; gspWaitForVBlank(); }
}
