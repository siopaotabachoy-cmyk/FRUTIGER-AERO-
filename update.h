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
static char updErr[64];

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

static int updAsk(const char *question, const char *no, const char *yes) // a two button question on the keyboard screen. 1 = yes
{
    SwkbdState kb;
    char dummy[4] = "";
    swkbdInit(&kb, SWKBD_TYPE_NORMAL, 2, 1);
    swkbdSetHintText(&kb, question);
    swkbdSetButton(&kb, SWKBD_BUTTON_LEFT, no, false);
    swkbdSetButton(&kb, SWKBD_BUTTON_RIGHT, yes, true);
    return swkbdInputText(&kb, dummy, sizeof(dummy)) == SWKBD_BUTTON_RIGHT;
}

static int updWifiOn(void) // 1 = the 3DS is connected to Wi-Fi right now (so the start-up check never waits for nothing)
{
    u32 st = 0;
    if (R_FAILED(acInit())) return 0;
    if (R_FAILED(ACU_GetWifiStatus(&st))) st = 0;
    acExit();
    return st != 0;
}

// Download and install build `build`. 1 = done
static int updInstall(int build)
{
    UpdDl dl;
    char msg[64];
    memset(&dl, 0, sizeof(dl));
    dl.pct = -1;
    updCancelled = 0;
    updShow(0, "Starting...", "");

    if (envIsHomebrew()) { // started from the Homebrew Launcher: save the .3dsx next to the others
        mkdir("sdmc:/3ds", 0777);
        dl.file = fopen(UPD_3DSX_OUT ".new", "wb");
        if (!dl.file) { uiToast("Could not write to the SD card"); return 0; }
        int ok = updGet(UPD_3DSX_URL, &dl);
        if (dl.file) fclose(dl.file);
        if (!ok || dl.failed) {
            remove(UPD_3DSX_OUT ".new");
            snprintf(updErr, sizeof(updErr), "Download failed (curl %d, http %d)", updCurl, updHttp);
            uiToast(updCancelled ? "Update cancelled" : updErr);
            return 0;
        }
        remove(UPD_3DSX_OUT);
        if (rename(UPD_3DSX_OUT ".new", UPD_3DSX_OUT) != 0) { uiToast("Could not save the new version"); return 0; }
        snprintf(msg, sizeof(msg), "Saved build %d to 3ds/AeroLife.3dsx", build);
        updShow(100, "Updated!", msg);
        svcSleepThread(2500000000LL);
        return 1;
    }

    Result ra = amInit();
    if (R_FAILED(ra)) { snprintf(updErr, sizeof(updErr), "Installer not available (%08lX)", (unsigned long)ra); uiToast(updErr); return 0; }
    Result rs = AM_StartCiaInstall(MEDIATYPE_SD, &dl.cia);
    if (R_FAILED(rs)) { amExit(); snprintf(updErr, sizeof(updErr), "Could not start install (%08lX)", (unsigned long)rs); uiToast(updErr); return 0; }
    int ok = updGet(UPD_CIA_URL, &dl);
    if (!ok || dl.failed) {
        AM_CancelCIAInstall(dl.cia);
        amExit();
        if (dl.failed) snprintf(updErr, sizeof(updErr), "Write failed (%08lX)", (unsigned long)dl.wr);
        else snprintf(updErr, sizeof(updErr), "Download failed (curl %d, http %d)", updCurl, updHttp);
        uiToast(updCancelled ? "Update cancelled" : updErr);
        return 0;
    }
    Result r = AM_FinishCiaInstall(dl.cia);
    amExit();
    if (R_FAILED(r)) { snprintf(updErr, sizeof(updErr), "Install did not finish (%08lX)", (unsigned long)r); uiToast(updErr); return 0; }
    updShow(100, "Updated!", "Start Aero Life again to play the new build");
    svcSleepThread(2500000000LL);
    return 1;
}

// manual = 1 from the Settings button (always says what it found), 0 = the quiet check when the game starts
static void updCheck(int manual)
{
    char q[96];
    if (!manual && (AERO_BUILD <= 0 || !updWifiOn())) return;   // (a build made by hand has no number: nothing to compare)
    updShow(-1, "Checking for updates...", "");
    if (!updGet(UPD_API, NULL)) { if (manual) uiToast("Could not reach GitHub. Is Wi-Fi on?"); return; }
    int latest = updLatestBuild();
    if (latest <= 0) { if (manual) uiToast("Could not read the newest version"); return; }
    if (latest <= AERO_BUILD) {
        if (manual) { snprintf(q, sizeof(q), "You have the newest version (build %d)", AERO_BUILD); uiToast(q); }
        return;
    }
    snprintf(q, sizeof(q), "Update to build %d? You have build %d.", latest, AERO_BUILD);
    if (!updAsk(q, "Later", "Update")) return;
    if (updInstall(latest) && !envIsHomebrew()) updQuit = 1;   // (a new CIA is used from the next start)
}

static void updMenu(void) { updCheck(1); uiBaseDirty = 1; uiDyn = 1; }
