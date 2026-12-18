// Donate Me: room 2 on the relay (no login). A grass field with 4 booths in a row.
// Stand in front of a free booth and press A to claim it and write its sign (you can pick the roof colour later).
// Press A at somebody else's booth to give them bubbles. It uses the same safe gift handshake as the Gift button
// (OFFER -> ACCEPT -> GRANT -> DONE), so bubbles are never lost or made twice.
// Everyone keeps their own bubbles. A booth only shows how many bubbles its owner was given while it was open.
// Included after friends.h in main.c. The relay needs no change: room 2 already works (it only blocks voice there).
#define DON_TEXT 18                          // letters on a booth sign (it has to fit on the little card over the booth)
#define DON_MAX_RAISED 100000000

typedef struct {
    NetHdr h;
    u8 slot, col, pad[2];                    // slot: 0 = I have no booth, 1..4 = my booth. col: roof colour
    s32 raised;                              // bubbles given to me at my booth
    char text[DON_TEXT + 2];                 // the sign
} NetBooth;

typedef struct {
    int owner;                               // the player's node, 0 = free
    char text[DON_TEXT + 2];
    int col, raised;
} DonBooth;

static DonBooth donB[DON_BOOTHS];
static int donMine = -1;                     // the booth that is yours (-1 = none)
static int donRepeat;                        // send my booth a few more times (a lost packet is fine: another follows)
static int donCool;                          // frames until A may open a booth keyboard again
static int donNearB = -1;                    // the booth whose front you stand at
static NetBooth donMy;                       // what I tell the others
static float donY[DON_BOOTHS];               // how high the ground is under each booth

// roof colours (the last one is for a booth nobody has)
static const float donCol[DON_COLS + 1][3] = {
    {1.00f, 0.45f, 0.75f}, {0.35f, 0.65f, 1.00f}, {0.45f, 0.90f, 0.45f}, {1.00f, 0.85f, 0.30f},
    {1.00f, 0.60f, 0.25f}, {0.70f, 0.50f, 1.00f}, {0.40f, 0.90f, 0.90f}, {0.92f, 0.92f, 0.92f}};
static const char *const donColName[DON_COLS] = {"Pink", "Blue", "Green", "Yellow", "Orange", "Purple", "Aqua"};

// ---- Safety: a word filter for signs, and a local "hide this sign" list ----
// Add more words to these lists any time. Letters only, lowercase. Whole words are matched as words (so "class" is fine),
// the "parts" are matched anywhere, even when spaced out or written with numbers ("f u c k", "sh1t").
static const char *const donBadWord[] = {"ass", "dick", "cock", "pussy", "sex", "porn", "rape", "nazi", "slut", "whore", NULL};
static const char *const donBadPart[] = {"fuck", "shit", "bitch", "cunt", "nigg", "fagg", "paypal", "cashapp", "venmo", "gcash", "realmoney", NULL};
#define DON_HIDE_MAX 16
static int donHid[DON_HIDE_MAX], donHidN;    // players whose sign I chose to hide (until I leave the room)

static int donBad(const char *t) // 1 = the text has a word that is not allowed
{
    char flat[64], word[64];
    int nf = 0, nw = 0;
    for (const char *q = t;; q++) {
        char c = *q;
        if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
        c = c == '0' ? 'o' : c == '1' ? 'i' : c == '3' ? 'e' : c == '4' ? 'a' : c == '5' ? 's' : c == '7' ? 't' : c == '@' ? 'a' : c == '$' ? 's' : c;
        if (c >= 'a' && c <= 'z') {
            if (nf < (int)sizeof(flat) - 1) flat[nf++] = c;
            if (nw < (int)sizeof(word) - 1) word[nw++] = c;
        }
        if (!(c >= 'a' && c <= 'z')) { // the end of a word
            word[nw] = 0;
            for (int i = 0; donBadWord[i]; i++) if (nw && !strcmp(word, donBadWord[i])) return 1;
            nw = 0;
        }
        if (!*q) break;
    }
    flat[nf] = 0;
    for (int i = 0; donBadPart[i]; i++) if (strstr(flat, donBadPart[i])) return 1;
    return 0;
}

static int donIsHidden(int node)
{
    for (int i = 0; i < donHidN; i++) if (donHid[i] == node) return 1;
    return 0;
}

// ---- Top donors board: the 3 booths that were given the most bubbles ----
static const char *donOwnerName(int i);
#define DON_TOP 3
static int donRanked(int *out) // the booths with gifts, best first (a tie: the lower booth wins). Returns how many (at most DON_TOP)
{
    int n = 0, used[DON_BOOTHS] = {0};
    for (; n < DON_TOP; n++) {
        int best = -1;
        for (int i = 0; i < DON_BOOTHS; i++)
            if (!used[i] && donB[i].owner && donB[i].raised > 0 && (best < 0 || donB[i].raised > donB[best].raised)) best = i;
        if (best < 0) break;
        used[best] = 1;
        out[n] = best;
    }
    return n;
}

static void donBoardLine(int k, char *out, size_t size) // card k of the board: 0 = the title, 1 to 3 = first to third place
{
    int rank[DON_TOP], n = donRanked(rank);
    if (k == 0) snprintf(out, size, "Top donors");
    else if (k == 1 && n == 0) snprintf(out, size, "No gifts yet");
    else if (k - 1 < n) snprintf(out, size, "%d. %s  %d", k, donOwnerName(rank[k - 1]), donB[rank[k - 1]].raised);
    else out[0] = 0; // (no card)
}

static void donReset(void) // joining or leaving Donate Me: all booths are free again
{
    donHidN = 0;
    memset(donB, 0, sizeof(donB));
    memset(&donMy, 0, sizeof(donMy));
    donMine = -1; donRepeat = 0; donNearB = -1;
    if (netDonate) for (int i = 0; i < DON_BOOTHS; i++) donY[i] = groundMeshY(donBX(i), DON_Z);
}

static const char *donOwnerName(int i) // the name to show for the owner of booth i
{
    static char b[NAME_MAX_LEN + 4];
    if (donB[i].owner == netMyNode) { snprintf(b, sizeof(b), "%s", profName); return b; }
    const Peer *p = netFindPeer(donB[i].owner);
    snprintf(b, sizeof(b), "%s", p && p->hasLook && p->name[0] ? p->name : "Friend");
    return b;
}

static void donCleanText(char *t) // never trust text from the air: plain letters only
{
    t[DON_TEXT] = 0;
    for (char *q = t; *q; q++) if ((unsigned char)*q < 32 || (unsigned char)*q > 126) *q = '?';
}

static void donPack(void) // what the others should know about my booth (and tell them a few times)
{
    memset(&donMy.slot, 0, sizeof(donMy) - sizeof(NetHdr));
    if (donMine >= 0) {
        donMy.slot = (u8)(donMine + 1);
        donMy.col = (u8)donB[donMine].col;
        donMy.raised = donB[donMine].raised;
        snprintf(donMy.text, sizeof(donMy.text), "%s", donB[donMine].text);
    }
    donRepeat = 4;
}

static void donTick(void) // once a frame while in a room
{
    if (!netDonate) return;
    for (int i = 0; i < DON_BOOTHS; i++) // the owner left: the booth is free again
        if (donB[i].owner && donB[i].owner != netMyNode && !netFindPeer(donB[i].owner)) memset(&donB[i], 0, sizeof(donB[i]));
    if (donRepeat > 0 && netTick % 6 == 4) { netSendRaw(&donMy, NPK_BOOTH, sizeof(donMy)); donRepeat--; }
    else if (donMine >= 0 && netTick % 120 == 64) netSendRaw(&donMy, NPK_BOOTH, sizeof(donMy)); // (newcomers learn about it within 2 seconds)
}

static void donHandle(const NetBooth *b, int src, const Peer *p) // a booth packet from another player
{
    if (!netDonate) return;
    for (int i = 0; i < DON_BOOTHS; i++) // a player has one booth only: let go of any other
        if (donB[i].owner == src && i != (int)b->slot - 1) memset(&donB[i], 0, sizeof(donB[i]));
    if (b->slot < 1 || b->slot > DON_BOOTHS) return;
    int i = b->slot - 1;
    DonBooth *d = &donB[i];
    if (d->owner && d->owner != src) { // two players took the same booth: the smaller player number keeps it
        if (src > d->owner) return;    // (they lose, and will hear about it from us)
        if (d->owner == netMyNode) {
            donMine = -1;
            donPack();
            uiToast("Somebody took that booth first");
        }
    }
    (void)p;
    d->owner = src;
    d->col = b->col < DON_COLS ? b->col : 0;
    d->raised = b->raised < 0 ? 0 : b->raised > DON_MAX_RAISED ? DON_MAX_RAISED : b->raised;
    memcpy(d->text, b->text, DON_TEXT + 1);
    donCleanText(d->text);
    if (donIsHidden(src)) snprintf(d->text, sizeof(d->text), "(hidden)");
    else if (donBad(d->text)) snprintf(d->text, sizeof(d->text), "(sign removed)"); // (even a changed game cannot get one through)
}

static void donGot(int amount, const char *who) // somebody gave me bubbles (called when a gift arrives)
{
    if (!netDonate || donMine < 0) return;
    DonBooth *d = &donB[donMine];
    d->raised = amount > DON_MAX_RAISED - d->raised ? DON_MAX_RAISED : d->raised + amount;
    donPack();
    char t[CHAT_MAX + 4];
    snprintf(t, sizeof(t), "Thank you %s!", who);
    netChatSendText(t); // (a speech bubble over your head)
}

static const char *donHintText(void)
{
    static char b[72];
    if (donNearB < 0 || donNearB >= DON_BOOTHS) return "";
    const DonBooth *d = &donB[donNearB];
    if (!d->owner) return donMine >= 0 ? "Free booth  -  you already have one" : "Press A: open a booth here";
    if (d->owner == netMyNode) { snprintf(b, sizeof(b), tr("Press A: your booth  (%d raised)"), d->raised); return b; }
    snprintf(b, sizeof(b), tr("Press A: give bubbles to %s"), donOwnerName(donNearB));
    return b;
}

static void donClaim(int i)
{
    char t[DON_TEXT + 4] = "Please donate!";
    if (donMine >= 0) { uiToast("You already have a booth"); return; }
    if (!uiAskText(t, DON_TEXT, "Your booth sign (what do you say?)", 1)) return;
    if (donB[i].owner) { uiToast("Somebody took that booth"); return; } // (while the keyboard was open)
    if (donBad(t)) { uiToast("Keep your sign friendly, please"); return; }
    DonBooth *d = &donB[i];
    memset(d, 0, sizeof(*d));
    d->owner = netMyNode;
    snprintf(d->text, sizeof(d->text), "%s", t);
    d->col = i % DON_COLS;
    donMine = i;
    donPack();
    uiToast("Your booth is open!");
}

static void donEdit(void) // my booth: change the sign, change the roof colour, or close it
{
    DonBooth *d = &donB[donMine];
    SwkbdState kb;
    char buf[160];
    memset(buf, 0, sizeof(buf));
    swkbdInit(&kb, SWKBD_TYPE_NORMAL, 3, DON_TEXT);
    swkbdSetInitialText(&kb, d->text);
    swkbdSetHintText(&kb, tr("Your booth sign"));
    swkbdSetValidation(&kb, SWKBD_ANYTHING, 0, 0);
    swkbdSetButton(&kb, SWKBD_BUTTON_LEFT, tr("Close booth"), false);
    swkbdSetButton(&kb, SWKBD_BUTTON_MIDDLE, tr("Colour"), true);
    swkbdSetButton(&kb, SWKBD_BUTTON_RIGHT, tr("Save"), true);
    SwkbdButton b = swkbdInputText(&kb, buf, sizeof(buf));
    if (b == SWKBD_BUTTON_LEFT) {
        char m[64];
        snprintf(m, sizeof(m), tr("Booth closed. You raised %d!"), d->raised);
        memset(d, 0, sizeof(*d));
        donMine = -1;
        donPack();
        uiToast(m);
        return;
    }
    if (b != SWKBD_BUTTON_MIDDLE && b != SWKBD_BUTTON_RIGHT) return;
    char t[DON_TEXT + 4];
    int n = 0;
    for (const unsigned char *q = (const unsigned char *)buf; *q && n < DON_TEXT; q++) if (*q >= 32 && *q < 127) t[n++] = (char)*q;
    t[n] = 0;
    if (donBad(t)) { uiToast("Keep your sign friendly, please"); return; }
    if (t[0]) snprintf(d->text, sizeof(d->text), "%s", t); // (an empty sign keeps the old one)
    if (b == SWKBD_BUTTON_MIDDLE) {
        d->col = (d->col + 1) % DON_COLS;
        char m[40];
        snprintf(m, sizeof(m), "%s roof", donColName[d->col]);
        uiToast(m);
    } else uiToast("Booth saved");
    donPack();
}

static void donGive(int i) // somebody else's booth: how many bubbles?
{
    int owner = donB[i].owner;
    char hint[64], buf[16];
    if (coins < 1) { uiToast("You have no bubbles to give"); return; }
    snprintf(hint, sizeof(hint), tr("Give %s how many bubbles? You have %d"), donOwnerName(i), coins);
    SwkbdState kb;
    memset(buf, 0, sizeof(buf));
    swkbdInit(&kb, SWKBD_TYPE_NUMPAD, 2, 3);   // (the number pad only has two buttons: a third one can hang the keyboard)
    swkbdSetHintText(&kb, tr(hint));
    swkbdSetValidation(&kb, SWKBD_NOTEMPTY_NOTBLANK, 0, 0);
    swkbdSetButton(&kb, SWKBD_BUTTON_LEFT, tr("Cancel"), false);
    swkbdSetButton(&kb, SWKBD_BUTTON_RIGHT, tr("Give"), true);
    SwkbdButton gb = swkbdInputText(&kb, buf, sizeof(buf));
    if (0) { // (hiding signs is now in Settings: hideSigns)
        if (donB[i].owner == owner && !donIsHidden(owner) && donHidN < DON_HIDE_MAX) donHid[donHidN++] = owner;
        if (donB[i].owner == owner) snprintf(donB[i].text, sizeof(donB[i].text), "(hidden)");
        uiToast("Sign hidden until you leave the room");
        return;
    }
    if (gb != SWKBD_BUTTON_RIGHT) return;
    int amt = atoi(buf);
    if (amt < 1) return;
    if (amt > GIFT_MAX_BUBBLES) amt = GIFT_MAX_BUBBLES;
    if (amt > coins) { uiToast("You do not have that many bubbles"); return; }
    if (donB[i].owner != owner || !netFindPeer(owner)) { uiToast("They closed their booth"); return; }
    giftStart(owner, GK_BUBBLES, 0, amt);
}

static void donPress(int i) // A in front of booth i
{
    if (netMyNode < 1 || i < 0 || i >= DON_BOOTHS) return;
    if (!donB[i].owner) donClaim(i);
    else if (donB[i].owner == netMyNode) { if (donMine == i) donEdit(); }
    else donGive(i);
}

static void donDraw(const C3D_Mtx *view, int uView, int uTint, float lr, float lg, float lb)
{
    for (int i = 0; i < DON_BOOTHS; i++) {
        if (!inView(donBX(i), DON_Z, 7.0f)) continue;
        C3D_Mtx m;
        Mtx_Copy(&m, view);
        Mtx_Translate(&m, donBX(i), donY[i], DON_Z, true);
        C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &m);
        const float *c = donCol[donB[i].owner ? donB[i].col % DON_COLS : DON_COLS];
        C3D_FVUnifSet(GPU_VERTEX_SHADER, uTint, lr, lg, lb, 1.0f);
        if (donCount > 0) C3D_DrawArrays(GPU_TRIANGLES, donStart, donCount);
        C3D_FVUnifSet(GPU_VERTEX_SHADER, uTint, lr * c[0], lg * c[1], lb * c[2], 1.0f); // the roof: its owner's colour
        if (donAwnCount > 0) C3D_DrawArrays(GPU_TRIANGLES, donAwnStart, donAwnCount);
    }
    C3D_FVUnifSet(GPU_VERTEX_SHADER, uTint, lr, lg, lb, 1.0f);
    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, view);
}
