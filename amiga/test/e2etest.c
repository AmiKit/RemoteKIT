/* Skuska celej cesty obrazu pod vamos: skutocny koder remotekit.c (pass, bands, colours, deflate s
 * parametrami programu) zapise do e2e.bin, co by poslal; app/test/feedtest.py to da dekoderom na PC
 * (pview.py aj appke) a porovna obraz so stavom obrazovky. Zaznam: ULONG typ, ULONG dlzka, data. 1 = scrinfo
 * (novy prud), 2 = bajty zo send(), 3 = stav obrazovky (chunky: pamat; bitplany: cislo farby na bod),
 * 4 = paleta 32 x ULONG. Spusta ju amiga/build.sh. */
#define E2E
#include "inputtest.c"

static FILE *ef;

static void rec(ULONG type, const void *p, ULONG n)
{
    ULONG h[2];

    h[0] = type;
    h[1] = n;
    fwrite(h, 8, 1, ef);
    fwrite(p, n, 1, ef);
}

static ULONG seed = 12345;
static ULONG rnd(void) { seed = seed * 1103515245UL + 12345; return seed >> 8; }

static int e_planar, e_runs, e_pal;
static UBYTE pl[6][40 * 100];
static UBYTE idx[320 * 100];
static ULONG e_w, e_h;

static void snap(void)
{
    if (e_pal)
        rec(4, colour, sizeof(colour));
    if (e_planar) {
        ULONG x, y, p;

        for (y = 0; y < e_h; y++)
            for (x = 0; x < e_w; x++) {
                UBYTE v = 0;

                for (p = 0; p < wbbm.Depth; p++) {
                    PLANEPTR pp = wbbm.Planes[p];
                    UBYTE bit = !pp ? 0 : pp == (PLANEPTR)-1 ? 1 : (pp[y * wbbm.BytesPerRow + (x >> 3)] >> (7 - (x & 7))) & 1;

                    v |= bit << p;
                }
                idx[y * e_w + x] = v;
            }
        rec(3, idx, e_w * e_h);
    } else {
        rec(3, screen, rtg[2] * rtg[4]);
    }
}

static void one(int all)
{
    LONG r = 0, n;
    struct msg *m;

    if (e_pal)
        r = colours(1);
    n = e_runs ? pass(1, all) : bands(1, all);
    check(r >= 0 && n >= 0, "e2e: prechod");
    m = room(1, 0);
    m->x = n + r;
    m->y = 0;
    m->w = m->h = 0;
    m->n = 0;
    used += 8;
    check(flush(1), "e2e: flush");
}

static void settle(void)
{
    int i;

    for (i = 0; i < 8; i++)
        one(0);
    snap();
}

static void begin(void)
{
    scr = (struct Screen *)-1;
    check(describe(0) == 1 && si.kind != KIND_NONE, "e2e: popis");
    rec(1, &si, sizeof(si));
    check(deflateInit2(&z, 1, Z_DEFLATED, -15, 8, Z_DEFAULT_STRATEGY) == Z_OK, "e2e: deflate");
    used = 0;
    one(1);
    snap();
}

static void finish(void)
{
    deflateEnd(&z);
    forget();
}

static void noise(ULONG bpp, ULONG w, ULONG h, ULONG mod, int solid)
{
    ULONG x, y, b;

    for (y = 0; y < h; y++)
        for (x = 0; x < mod / bpp; x++)
            for (b = 0; b < bpp; b++) {
                UBYTE v = rnd();

                if (bpp == 1)
                    v &= 31;
                if (solid && x < w / 3)
                    v = 0x40 + b;           /* lava tretina jednej farby: dlhe behy */
                if (solid && x >= w / 3 && x < w / 2)
                    v = (x & 1) * 0x55 + b; /* striedanie: behy dlzky 1 */
                screen[y * mod + x * bpp + b] = v;
            }
}

static void chunky(ULONG bpp, ULONG fmt, ULONG w, ULONG h, ULONG mod)
{
    ULONG i;

    e_planar = 0;
    e_runs = bpp == 4 && (fmt == PIXFMT_BGRA32 || fmt == PIXFMT_RGBA32);
    e_pal = bpp == 1;
    e_w = w;
    e_h = h;
    rtg[0] = bpp;
    rtg[1] = fmt;
    rtg[2] = mod;
    rtg[3] = w;
    rtg[4] = h;
    wb.Width = w;
    wb.Height = h;
    memset(screen, 0, sizeof(screen));
    noise(bpp, w, h, mod, 1);
    begin();
    for (i = 0; i < 6; i++)                 /* jednotlive bajty vo viditelnej casti */
        screen[(rnd() % h) * mod + rnd() % (w * bpp)] ^= bpp == 1 ? 1 : 0x10;
    settle();
    screen[(h - 1) * mod + (w - 1) * bpp] ^= 1;     /* posledny bod */
    settle();
    screen[0] ^= 1;                                 /* prvy bod */
    settle();
    for (i = 0; i < 11 * mod; i++)                  /* blok riadkov cez hranicu pasu */
        screen[58 * mod + i] ^= bpp == 1 ? 3 : 0xA5;
    if (bpp == 1)
        colour[3] ^= 0x00FF00;
    settle();
    noise(bpp, w, h, mod, 0);                       /* vsetko nove: znova vela nebalitelnych dat */
    settle();
    noise(bpp, w, h, mod, 1);
    settle();
    finish();
}

static void planar(ULONG depth, ULONG w, ULONG h, ULONG bpr, ULONG mode, int special)
{
    ULONG p, i;

    e_planar = 1;
    e_runs = 0;
    e_pal = 1;
    e_w = w;
    e_h = h;
    rtg[0] = 0;
    modeid = mode;
    wbbm.BytesPerRow = bpr;
    wbbm.Rows = h;
    wbbm.Depth = depth;
    for (p = 0; p < depth; p++) {
        wbbm.Planes[p] = pl[p];
        for (i = 0; i < bpr * h; i++)
            pl[p][i] = rnd();
    }
    if (special) {
        wbbm.Planes[1] = (PLANEPTR)-1;
        wbbm.Planes[2] = NULL;
    }
    wb.Width = w;
    wb.Height = h;
    begin();
    pl[0][(h - 1) * bpr + ((w - 1) >> 3)] ^= 0x80 >> ((w - 1) & 7);    /* posledny bod */
    settle();
    pl[depth - 1][0] ^= 0x80;                                          /* prvy bod, posledna rovina */
    settle();
    for (i = 0; i < 9 * bpr; i++)
        pl[0][60 * bpr + i] ^= 0x5A;
    colour[5] ^= 0xFF0000;
    settle();
    for (p = 0; p < depth; p++)
        if (wbbm.Planes[p] == pl[p])
            for (i = 0; i < bpr * h; i++)
                pl[p][i] = rnd();
    settle();
    finish();
}

int main(void)
{
    static UBYTE zoutbuf[ZOUTSZ];
    ULONG i;

    ef = fopen("e2e.bin", "wb");
    if (!ef)
        return 20;
    out = outbuf;
    zout = zoutbuf;
    inio = &io;
    IntuitionBase = &ibase;
    CyberGfxBase = (struct Library *)1;
    ibase.FirstScreen = &wb;
    wb.RastPort.BitMap = &wbbm;
    wb.Title = (UBYTE *)"e2e";
    shell = (struct Task *)1;               /* bez vypisov */
    for (i = 0; i < 32; i++)
        colour[i] = 0x070503 * i + 0x0000F0;
    cmap.Count = 32;
    wb.ViewPort.ColorMap = &cmap;
    wbbm.BytesPerRow = 4;
    wbbm.Rows = 1;
    wbbm.Depth = 1;

    chunky(4, PIXFMT_BGRA32, 200, 150, 832);
    chunky(4, PIXFMT_RGBA32, 130, 70, 520);
    chunky(4, PIXFMT_ARGB32, 130, 70, 520);
    chunky(3, PIXFMT_RGB24, 50, 70, 152);
    chunky(3, PIXFMT_BGR24, 201, 130, 604);
    chunky(2, PIXFMT_RGB16PC, 201, 70, 404);
    chunky(2, PIXFMT_BGR15, 64, 64, 128);
    chunky(1, PIXFMT_LUT8, 317, 99, 320);
    planar(5, 37, 70, 6, HIRES_KEY, 0);
    planar(5, 320, 100, 40, 0, 1);
    planar(6, 320, 100, 40, EXTRAHALFBRITE_KEY, 0);
    planar(1, 17, 3, 4, HIRES_KEY | LACE, 0);
    fclose(ef);
    printf("e2e: %d errors\n", fails);
    return fails ? 20 : 0;
}
