// Profile pictures: 64x64 RGB565 files on the SD card
static u16 phPix[64 * 64];
static void phPath(const char *name, char *out, size_t n)
{
    char hex[52]; int i = 0;
    for (; name[i] && i < 24; i++) sprintf(hex + i * 2, "%02x", tolower((unsigned char)name[i]));
    hex[i * 2] = 0;
    snprintf(out, n, "sdmc:/3ds/BubbleHunt/pfp_%s.bin", hex);
}
static int phLoad(const char *name)
{
    char p[128]; phPath(name, p, sizeof(p));
    FILE *f = fopen(p, "rb");
    if (!f) return 0;
    int ok = fread(phPix, 2, 64 * 64, f) == 64 * 64;
    fclose(f);
    return ok;
}
static void phSave(const char *name)
{
    char p[128]; phPath(name, p, sizeof(p));
    mkdir("sdmc:/3ds", 0777); mkdir("sdmc:/3ds/BubbleHunt", 0777);
    FILE *f = fopen(p, "wb");
    if (f) { fwrite(phPix, 2, 64 * 64, f); fclose(f); }
}
static void phDraw(int cx, int cy, int r) // round picture
{
    for (int y = -r; y < r; y++)
        for (int x = -r; x < r; x++) {
            if (x * x + y * y > r * r) continue;
            u16 c = phPix[(y + r) * 64 / (2 * r) * 64 + (x + r) * 64 / (2 * r)];
            uiBlend(cx + x, cy + y, RGB((c >> 11) << 3, ((c >> 5) & 63) << 2, (c & 31) << 3), 255);
        }
}
