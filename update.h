// Updates: look on GitHub Releases for a newer Aero Life, and install it from inside the game.
// Included in main.c after loadFinish() (it uses online.h's Wi-Fi start-up and the certificates).
//
// How it knows what is newest: build.yml gives every build a number (the GitHub run number, -DAERO_BUILD=N) and names the
// release "vN.M". The game asks GitHub for the latest release, reads N, and offers the update when N is bigger than its own.
//   Installed as a CIA  -> the new AeroLife.cia is streamed straight into the 3DS installer (nothing big is kept in memory).
//   Started as a 3DSX   -> the new AeroLife.3dsx is saved as sdmc:/3ds/AeroLife.3dsx.
// Press B while it downloads to cancel. After a CIA install the game closes: start it again to play the new build.

// !!! Put your own GitHub name and repository name here (the same ones as in the address of your Releases page) !!!
#define UPD_REPO "siopaotabachoy-cmyk/FRUTIGER-AERO-"

#define UPD_API      "https://api.github.com/repos/" UPD_REPO "/releases/latest"
#define UPD_CIA_URL  "https://github.com/" UPD_REPO "/releases/latest/download/AeroLife.cia"
#define UPD_3DSX_URL "https://github.com/" UPD_REPO "/releases/latest/download/AeroLife.3dsx"
#define UPD_3DSX_OUT "sdmc:/3ds/AeroLife.3dsx"

static char updBuf[6144];            // the start of GitHub's answer (the version tag is near the top)
static size_t updBufLen;
static u64 updShownAt;
static int updCancelled;
static int updCurl, updHttp;         // why the last request failed (shown in the error message)

// ---- the touch screen while we work ----
static void updShow(int pct, const char *line1, const char *line2)
{
    memcpy(uiBuf, uiBg, sizeof(uiBuf));
    uiGlass(16, 12, 304, 228, 16);
    uiTextC(&fontB, 160, 22, "Update", NAVY, 255);
    uiDisc(160, 78, 30, RGB(210, 245, 255), RGB(60, 170, 245), 255, 255, 0);
    uiDisc(160, 78, 30, WHITE, WHITE, 235, 235, 2.5f);
    uiTextC(&fontB, 160, 124, line1, NAVY, 255);
    uiTextC(&fontS, 160, 146, line2, RGB(20, 80, 190), 255);
    if (pct >= 0) {
        uiBox(30, 170, 290, 188, 9, RGB(0, 60, 140), RGB(0, 90, 170), 210, 210, 0);
        int fw = 252 * pct / 100;
        if (fw > 14) {
            uiBox(34, 173, 34 + fw, 185, 6, RGB(160, 255, 130), RGB(40, 190, 60), 255, 255, 0);
            uiBox(36, 174, 32 + fw, 179, 3, WHITE, WHITE, 140, 20, 0);
        }
        uiBox(30, 170, 290, 188, 9, WHITE, WHITE, 210, 210, 1);
        char b[8];
        snprintf(b, sizeof(b), "%d%%", pct);
        uiTextShC(&fontS, 160, 173, b, WHITE);
        uiTextC(&fontS, 160, 200, "Press B to cancel", NAVY, 255);
    }
    uiPresent();
    gspWaitForVBlank();
}

// ---- talking to GitHub ----
static size_t updWriteText(char *p, size_t s, size_t n, void *u)
{
    size_t got = s * n, room = sizeof(updBuf) - 1 - updBufLen, c = got < room ? got : room;
    (void)u;
    memcpy(updBuf + updBufLen, p, c);
    updBufLen += c;
    updBuf[updBufLen] = 0;
    return got;
}

typedef struct { Handle cia; FILE *file; u64 off; u64 total; int pct; int failed; Result wr; } UpdDl;

static size_t updWriteFile(char *p, size_t s, size_t n, void *u)
{
    UpdDl *d = (UpdDl *)u;
    size_t got = s * n;
    if (d->cia) { // straight into the installer
        u32 w = 0;
        Result wr = FSFILE_Write(d->cia, &w, d->off, p, (u32)got, 0);
        if (R_FAILED(wr) || w != got) { d->wr = wr; d->failed = 1; return 0; }
    } else if (!d->file || fwrite(p, 1, got, d->file) != got) { d->failed = 1; return 0; }
    d->off += got;
    return got;
}

static int updProgress(void *u, curl_off_t dlTotal, curl_off_t dlNow, curl_off_t ulTotal, curl_off_t ulNow)
{
    UpdDl *d = (UpdDl *)u;
    (void)ulTotal; (void)ulNow;
    if (!aptMainLoop()) return 1;               // the game is closing
    hidScanInput();
    if (hidKeysDown() & KEY_B) { updCancelled = 1; return 1; }
    int pct = dlTotal > 0 ? (int)(dlNow * 100 / dlTotal) : 0;
    if (pct > 99) pct = 99;
    if (osGetTime() - updShownAt > 120 || pct != d->pct) {
        char kb[40];
        if (dlTotal > 0) snprintf(kb, sizeof(kb), "%d of %d KB", (int)(dlNow / 1024), (int)(dlTotal / 1024));
        else snprintf(kb, sizeof(kb), "%d KB", (int)(dlNow / 1024));
        d->pct = pct;
        updShownAt = osGetTime();
        updShow(pct, "Downloading...", kb);
    }
    return 0;
}

// One request. text = keep the start of the answer in updBuf, otherwise stream it into dl. 1 = OK
static int updGet(const char *url, UpdDl *dl)
{
    CURL *c;
    if (!onStart()) return 0;
    c = curl_easy_init();
    if (!c) return 0;
    struct curl_blob ca = { (void *)cacert_pem, cacert_pem_size, CURL_BLOB_NOCOPY };
    curl_easy_setopt(c, CURLOPT_URL, url);
    curl_easy_setopt(c, CURLOPT_CAINFO_BLOB, &ca);
    curl_easy_setopt(c, CURLOPT_USERAGENT, "AeroLife-updater");   // (GitHub refuses requests without one)
    curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(c, CURLOPT_MAXREDIRS, 6L);
    curl_easy_setopt(c, CURLOPT_FAILONERROR, 1L);                 // (a 404 page must never be written into the installer)
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 8L);
    if (dl) {
        curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, updWriteFile);
        curl_easy_setopt(c, CURLOPT_WRITEDATA, dl);
        curl_easy_setopt(c, CURLOPT_LOW_SPEED_LIMIT, 1L);         // (give up after 20 seconds with nothing coming in)
        curl_easy_setopt(c, CURLOPT_LOW_SPEED_TIME, 20L);
        curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
        curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, updProgress);
        curl_easy_setopt(c, CURLOPT_XFERINFODATA, dl);
    } else {
        updBufLen = 0; updBuf[0] = 0;
        curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, updWriteText);
        curl_easy_setopt(c, CURLOPT_TIMEOUT, 12L);
    }
    CURLcode r = curl_easy_perform(c);
    long hc = 0;
    curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &hc);
    updCurl = (int)r; updHttp = (int)hc;
    curl_easy_cleanup(c);
    return r == CURLE_OK;
}

// The build number in the newest release ("tag_name": "v12.1" gives 12). 0 = could not read it.
static int updLatestBuild(void)
{
    const char *p = strstr(updBuf, "\"tag_name\"");
    if (!p || !(p = strchr(p + 10, ':')) || !(p = strchr(p, '"'))) return 0;
    p++;
    if (*p == 'v' || *p == 'V') p++;
    return atoi(p);
}

// ---- a proper touch-screen dialog (instead of the keyboard) ----
// Two buttons (no / yes) or, when no == NULL, one OK button. Touch a button, or press A (yes) / B (no). 1 = yes
static int updDialog(const char *l1, const char *l2, const char *l3, const char *no, const char *yes)
{
    for (int t = 0; aptMainLoop(); t++) {
        hidScanInput();
        u32 k = hidKeysDown();
        if (k & KEY_A) return 1;
        if ((k & KEY_B) && no) return 0;
        if (k & KEY_B) return 1;
        if (k & KEY_TOUCH) {
            touchPosition tp;
            hidTouchRead(&tp);
            if (tp.py >= 168 && tp.py < 208) {
                if (no) {
                    if (tp.px >= 28 && tp.px < 150) return 0;
                    if (tp.px >= 170 && tp.px < 292) return 1;
                } else if (tp.px >= 100 && tp.px < 220) return 1;
            }
        }
        memcpy(uiBuf, uiBg, sizeof(uiBuf));
        uiGlass(16, 12, 304, 228, 16);
        uiTextC(&fontB, 160, 22, "Update", NAVY, 255);
        uiDisc(160, 72, 26, RGB(210, 245, 255), RGB(60, 170, 245), 255, 255, 0);
        uiDisc(160, 72, 26, WHITE, WHITE, 235, 235, 2.5f);
        uiTextC(&fontB, 160, 110, l1, NAVY, 255);
        if (l2 && l2[0]) uiTextC(&fontS, 160, 132, l2, RGB(20, 80, 190), 255);
        if (l3 && l3[0]) uiTextC(&fontS, 160, 148, l3, RGB(20, 80, 190), 255);
        if (no) {
            uiGloss(28, 168, 150, 208, 18, RGB(205, 228, 255), RGB(95, 150, 235));
            uiGloss(170, 168, 292, 208, 18, RGB(185, 248, 125), RGB(40, 170, 60));
            uiTextShC(&fontB, 89, 178, no, WHITE);
            uiTextShC(&fontB, 231, 178, yes, WHITE);
        } else {
            uiGloss(100, 168, 220, 208, 18, RGB(185, 248, 125), RGB(40, 170, 60));
            uiTextShC(&fontB, 160, 178, yes, WHITE);
        }
        uiPresent();
        gspWaitForVBlank();
    }
    return 0;
}

static void updLog(const char *s) // the last update problem is also saved on the SD card, so it can be sent to the developer
{
    FILE *f = fopen("sdmc:/3ds/AeroLife_update.log", "a");
    if (f) { fprintf(f, "build %d: %s\n", AERO_BUILD, s); fclose(f); }
}

static void updFail(const char *what, const char *detail) // tells you what went wrong and waits for OK
{
    char l[128];
    snprintf(l, sizeof(l), "%s | %s", what, detail);
    updLog(l);
    updDialog(what, detail, "Saved in 3ds/AeroLife_update.log", NULL, "OK");
}

static int updWifiOn(void) // 1 = the 3DS is connected to Wi-Fi right now
{
    u32 st = 0;
    if (R_FAILED(acInit())) return 0;
    if (R_FAILED(ACU_GetWifiStatus(&st))) st = 0;
    acExit();
    return st != 0;
}

static const char *updNetReason(void) // a plain reason for a failed download
{
    if (updHttp == 404) return "That file is not on GitHub (yet)";
    if (updCurl == 28) return "The connection timed out";
    if (updCurl == 6 || updCurl == 7) return "No internet connection";
    if (updCurl == 35 || updCurl == 51 || updCurl == 58 || updCurl == 60 || updCurl == 77) return "Secure connection failed";
    if (updCurl == 23 || updCurl == 26) return "Could not write the download";
    return "Download failed";
}

// Download and install build `build`. 1 = done
static int updInstall(int build)
{
    UpdDl dl;
    char msg[96], det[96];
    memset(&dl, 0, sizeof(dl));
    dl.pct = -1;
    updCancelled = 0;
    updShow(0, "Starting...", "");

    if (envIsHomebrew()) { // started from the Homebrew Launcher: save the .3dsx next to the others
        mkdir("sdmc:/3ds", 0777);
        dl.file = fopen(UPD_3DSX_OUT ".new", "wb");
        if (!dl.file) { updFail("Could not write to the SD card", "Is it full or locked?"); return 0; }
        int ok = updGet(UPD_3DSX_URL, &dl);
        if (dl.file) fclose(dl.file);
        if (!ok || dl.failed) {
            remove(UPD_3DSX_OUT ".new");
            if (updCancelled) return 0;
            snprintf(det, sizeof(det), "curl %d, http %d", updCurl, updHttp);
            updFail(updNetReason(), det);
            return 0;
        }
        remove(UPD_3DSX_OUT);
        if (rename(UPD_3DSX_OUT ".new", UPD_3DSX_OUT) != 0) { updFail("Could not save the new version", "3ds/AeroLife.3dsx"); return 0; }
        snprintf(msg, sizeof(msg), tr("Saved build %d to 3ds/AeroLife.3dsx"), build);
        updShow(100, "Updated!", msg);
        svcSleepThread(2500000000LL);
        return 1;
    }

    Result ra = amInit();
    if (R_FAILED(ra)) { snprintf(det, sizeof(det), "amInit %08lX", (unsigned long)ra); updFail("The installer is not available", det); return 0; }
    for (int attempt = 0; attempt < 2; attempt++) { // a second try if the connection dropped
        memset(&dl, 0, sizeof(dl));
        dl.pct = -1;
        updCancelled = 0;
        Result rs = AM_StartCiaInstall(MEDIATYPE_SD, &dl.cia);
        if (R_FAILED(rs)) { amExit(); snprintf(det, sizeof(det), "StartCiaInstall %08lX", (unsigned long)rs); updFail("Could not start the install", det); return 0; }
        int ok = updGet(UPD_CIA_URL, &dl);
        if (ok && !dl.failed) break;
        AM_CancelCIAInstall(dl.cia);
        if (updCancelled) { amExit(); return 0; }
        if (dl.failed || attempt == 1) {
            amExit();
            if (dl.failed) { snprintf(det, sizeof(det), "write %08lX (is the SD card full?)", (unsigned long)dl.wr); updFail("The installer refused the data", det); }
            else { snprintf(det, sizeof(det), "curl %d, http %d", updCurl, updHttp); updFail(updNetReason(), det); }
            return 0;
        }
        updShow(0, "Trying again...", "");
        svcSleepThread(1500000000LL);
    }
    Result r = AM_FinishCiaInstall(dl.cia);
    amExit();
    if (R_FAILED(r)) { snprintf(det, sizeof(det), "FinishCiaInstall %08lX", (unsigned long)r); updFail("The install did not finish", det); return 0; }
    updShow(100, "Updated!", "Start Aero Life again to play the new build");
    svcSleepThread(2500000000LL);
    return 1;
}

// Called from the Settings button. Always says what it found.
static void updCheck(void)
{
    char q[96], d[96];
    if (!updWifiOn()) { updFail("Wi-Fi is off", "Turn on Wi-Fi and try again"); return; }
    updShow(-1, "Checking for updates...", "");
    if (!updGet(UPD_API, NULL)) {
        snprintf(d, sizeof(d), "curl %d, http %d", updCurl, updHttp);
        updFail("Could not reach GitHub", d);
        return;
    }
    int latest = updLatestBuild();
    if (latest <= 0) { updFail("Could not read the newest version", "GitHub answered, but not as expected"); return; }
    if (latest <= AERO_BUILD) {
        snprintf(q, sizeof(q), tr("You have the newest version (build %d)"), AERO_BUILD);
        updDialog("You are up to date!", q, "", NULL, "OK");
        return;
    }
    snprintf(q, sizeof(q), tr("Build %d is ready. You have build %d."), latest, AERO_BUILD);
    if (!updDialog("Update available", q, "The game will close when it is done.", "Later", "Update")) return;
    if (updInstall(latest) && !envIsHomebrew()) updQuit = 1;   // (a new CIA is used from the next start)
}

static void updMenu(void) { updCheck(); uiBaseDirty = 1; uiDyn = 1; }
