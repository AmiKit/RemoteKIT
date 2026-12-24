/* Skuska RemoteKITu pod vamos: remotekit.c cely, volania systemu, ktore potrebuje, su podvrhnute.
 * Vstup: tlacidla cez IND_ADDEVENT (V47, starsie input.device IND_WRITEEVENT), sprava o liste (h = 2)
 * a o gadgete velkosti (h = 3) z grab(), presun a velkost okna z drop(), nic pri otvorenej ponuke, bez
 * drzaneho okna a po zavreti obrazovky, pustenie drzaneho klavesu a tlacidla na konci spojenia. Obraz:
 * popis obrazovky vpredu, bitplany a paleta, riadky 16-bitovej obrazovky, zmena obrazovky uprostred
 * prechodu. Vrati 0, ked vsetko sedi. Spusta ju amiga/build.sh. S E2E (e2etest.c) bez main() a s
 * odoslanymi bajtmi do zaznamu. */
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <proto/layers.h>
#include <proto/bsdsocket.h>
#include <proto/timer.h>
#include <proto/cybergraphics.h>
#include <cybergraphx/cybergraphics.h>
#include <graphics/displayinfo.h>
#include <graphics/modeid.h>
#include <intuition/intuitionbase.h>
#include <stdio.h>
#include <string.h>

static UBYTE net[64];                   /* co klient poslal a recv() este nevydal */
static ULONG netlen;
static UWORD cmd[8], codes[8];          /* io_Command a trieda << 8 | kod udalosti kazdeho DoIO */
static struct InputEvent last;          /* posledna z nich cela */
static int ndoio;
static int shut;                        /* DoIO zavrie obrazovku vpredu (FirstScreen = NULL) */
static WORD cwb[4];                     /* argumenty posledneho ChangeWindowBox */
static int ncwb;
static struct Layer layer;

static LONG mock_recv(LONG s, APTR buf, LONG len, LONG flags)
{
    LONG n = (LONG)netlen < len ? (LONG)netlen : len;

    (void)s;
    (void)flags;
    memcpy(buf, net, n);
    memmove(net, net + n, netlen - n);
    netlen -= n;
    return n ? n : -1;
}

static BYTE mock_DoIO(struct IORequest *io)
{
    struct InputEvent *e = ((struct IOStdReq *)io)->io_Data;

    codes[ndoio & 7] = e->ie_Class << 8 | e->ie_Code;
    cmd[ndoio++ & 7] = io->io_Command;
    last = *e;
    if (shut)
        IntuitionBase->FirstScreen = NULL;
    return 0;
}

static void mock_ChangeWindowBox(struct Window *w, LONG l, LONG t, LONG wi, LONG h)
{
    (void)w;
    cwb[0] = l;
    cwb[1] = t;
    cwb[2] = wi;
    cwb[3] = h;
    ncwb++;
}

static struct Screen wb;
static UBYTE asked[4];                  /* otazka po UDP, ktoru recvfrom() vyda, a kolko z nej */
static LONG askedlen;
static ULONG told_pc[16];               /* co islo cez sendto() */
static LONG toldlen, ntold;

static LONG mock_recvfrom(LONG s, APTR buf, LONG len, LONG flags, struct sockaddr *from, socklen_t *fromlen)
{
    (void)s;
    (void)flags;
    (void)from;
    (void)fromlen;
    memcpy(buf, asked, askedlen < len ? askedlen : len);
    return askedlen < len ? askedlen : len;
}

static LONG mock_sendto(LONG s, APTR buf, LONG len, LONG flags, struct sockaddr *to, LONG tolen)
{
    (void)s;
    (void)flags;
    (void)to;
    (void)tolen;
    memcpy(told_pc, buf, len < (LONG)sizeof(told_pc) ? len : (LONG)sizeof(told_pc));
    toldlen = len;
    ntold++;
    return len;
}

static LONG mock_gethostname(STRPTR name, LONG len) { strncpy((char *)name, "PiStorm", len); return 0; }

/* Tempo prechodov: hodiny idu len cakanim vo WaitSelect (1 tik EClock = 1 us), ten zapise, kolko ms si
 * serve() pytal, a vrati dalsi krok scenara: 0 = cas vyprsal, 1 = klient poslal dalsiu spravu z pending,
 * -1 = koniec. */
static ULONG clk;
static LONG waits[16], nwaits;
static const BYTE *script;
static const UBYTE *pending;
static UBYTE screen[64 * 2048];
static struct Screen *swapto;           /* krok scenara 2: dopredu ide tato obrazovka a cas vyprsi */
static struct BitMap wbbm;              /* bitmapa obrazovky wb */
static ULONG rtg[5];                    /* co o nej povie karta: bajtov na bod, pixfmt, riadok, sirka, vyska; [0] = 0: nie je jej */
static ULONG modeid;
static ULONG colour[256];               /* paleta obrazovky, 0x00RRGGBB */
static struct ColorMap cmap;

static ULONG mock_GetCyberMapAttr(struct BitMap *b, ULONG attr)
{
    (void)b;
    return attr == CYBRMATTR_ISCYBERGFX ? rtg[0] != 0 : attr == CYBRMATTR_BPPIX ? rtg[0] :
           attr == CYBRMATTR_PIXFMT ? rtg[1] : attr == CYBRMATTR_XMOD ? rtg[2] :
           attr == CYBRMATTR_WIDTH ? rtg[3] : rtg[4];
}

static ULONG mock_GetBitMapAttr(const struct BitMap *b, ULONG attr) { (void)b; return attr == BMA_FLAGS ? BMF_STANDARD : 0; }
static LONG mock_GetVPModeID(const struct ViewPort *vp) { (void)vp; return modeid; }

static ULONG mock_GetDisplayInfoData(APTR handle, APTR buf, ULONG size, ULONG tag, ULONG id)
{
    struct DisplayInfo *di = buf;

    (void)handle; (void)tag; (void)id;
    di->Resolution.x = 22;              /* hires bez prekladania */
    di->Resolution.y = 44;
    return size;
}

static void mock_GetRGB32(const struct ColorMap *cm, ULONG first, ULONG n, ULONG *table)
{
    ULONG i;

    (void)cm;
    for (i = 0; i < n; i++) {           /* 8 bitov farby v hornom bajte, pod nim odpad */
        table[3 * i] = (colour[first + i] >> 16) << 24 | 0x123456;
        table[3 * i + 1] = (colour[first + i] >> 8) << 24 | 0x654321;
        table[3 * i + 2] = colour[first + i] << 24;
    }
}

static void mock_CopyMem(CONST_APTR from, APTR to, ULONG n) { memcpy(to, from, n); }

static ULONG mock_ReadEClock(struct EClockVal *ev) { ev->ev_hi = 0; ev->ev_lo = clk; return 1000000; }

static LONG mock_WaitSelect(LONG n, APTR r, APTR w, APTR e, struct timeval *tv, ULONG *sig)
{
    (void)n; (void)r; (void)w; (void)e; (void)sig;
    waits[nwaits++ & 15] = tv->tv_micro / 1000;
    clk += tv->tv_micro;
    if (*script == 2) {
        IntuitionBase->FirstScreen = swapto;
        script++;
        return 0;
    }
    if (*script == 1) {
        memcpy(net, pending, 8);
        pending += 8;
        netlen = 8;
    }
    return *script++;
}

static int peeks, early;                /* kolko bolo otazok pocas prechodu a kolko dalsich najde spravu (krok 1 scenara) */

static LONG mock_IoctlSocket(LONG s, ULONG request, char *arg)
{
    (void)s;
    (void)request;
    peeks++;
    *(LONG *)arg = early ? early-- : 0;
    return 0;
}

static int lockfail;                    /* kolkaty zamok bitmapy odteraz zlyha; 0 = ziadny */
static int moving;                      /* obraz sa stale meni: kazdy zamok ho najde v inej farbe */

static APTR mock_LockBitMapTagList(APTR bm, struct TagItem *tags)
{
    (void)bm;
    if (lockfail && !--lockfail)
        return NULL;
    if (moving)
        memset(screen, ++moving, sizeof(screen));
    *(ULONG *)tags[0].ti_Data = (ULONG)screen;      /* LBMI_BASEADDRESS, LBMI_BYTESPERROW: poradie ako vo fetch() */
    *(ULONG *)tags[1].ti_Data = rtg[2];
    return screen;
}

static int allocfail;                   /* tolko dalsich AllocVec zlyha (vamos pri nedostatku pamate skonci) */

static APTR mock_AllocVec(ULONG n, ULONG req)
{
    if (allocfail) {
        allocfail--;
        return NULL;
    }
    return AllocVec(n, req);
}

static void mock_UnLockBitMap(APTR lock) { (void)lock; }
static void mock_CopyMemQuick(APTR from, APTR to, ULONG n) { memcpy(to, from, n); }
static ULONG mock_SetSignal(ULONG set, ULONG mask) { (void)set; (void)mask; return 0; }
#ifdef E2E
static void rec(ULONG type, const void *p, ULONG n);
static LONG mock_send(LONG s, APTR buf, LONG len, LONG flags) { (void)s; (void)flags; rec(2, buf, len); return len; }
#else
static LONG mock_send(LONG s, APTR buf, LONG len, LONG flags) { (void)s; (void)buf; (void)flags; return len; }
#endif

static struct Layer *mock_WhichLayer(struct Layer_Info *li, LONG x, LONG y) { (void)li; (void)x; (void)y; return &layer; }
static ULONG mock_LockIBase(ULONG v) { return v; }
static void mock_UnlockIBase(ULONG v) { (void)v; }
static LONG mock_AttemptSemaphore(struct SignalSemaphore *s) { (void)s; return 1; }
static void mock_ReleaseSemaphore(struct SignalSemaphore *s) { (void)s; }
static void mock_Forbid(void) { }
static void mock_Permit(void) { }
static LONG delayed;
static void mock_Delay(LONG t) { delayed += t; }
static LONG sndbuf;                     /* SO_SNDBUF spojenia, ktore prijal client() */

#undef recv
#define recv mock_recv
#undef DoIO
#define DoIO mock_DoIO
#undef ChangeWindowBox
#define ChangeWindowBox mock_ChangeWindowBox
#undef WhichLayer
#define WhichLayer mock_WhichLayer
#undef LockIBase
#define LockIBase mock_LockIBase
#undef UnlockIBase
#define UnlockIBase mock_UnlockIBase
#undef AttemptSemaphore
#define AttemptSemaphore mock_AttemptSemaphore
#undef ReleaseSemaphore
#define ReleaseSemaphore mock_ReleaseSemaphore
#undef Forbid
#define Forbid mock_Forbid
#undef Permit
#define Permit mock_Permit
#undef Delay
#define Delay mock_Delay
#undef recvfrom
#define recvfrom mock_recvfrom
#undef sendto
#define sendto mock_sendto
#undef gethostname
#define gethostname mock_gethostname
#undef LockPubScreen                    /* answer() ho volat nema (zavrety Workbench by otvoril); keby predsa, dostane wb */
#define LockPubScreen(n) (&wb)
#undef UnlockPubScreen
#define UnlockPubScreen(n, s)
#undef ReadEClock
#define ReadEClock mock_ReadEClock
#undef WaitSelect
#define WaitSelect mock_WaitSelect
#undef IoctlSocket
#define IoctlSocket mock_IoctlSocket
#undef LockBitMapTagList
#define LockBitMapTagList mock_LockBitMapTagList
#undef UnLockBitMap
#define UnLockBitMap mock_UnLockBitMap
#undef CopyMemQuick
#define CopyMemQuick mock_CopyMemQuick
#undef SetSignal
#define SetSignal mock_SetSignal
#undef send
#define send mock_send
#undef GetCyberMapAttr
#define GetCyberMapAttr mock_GetCyberMapAttr
#undef GetBitMapAttr
#define GetBitMapAttr mock_GetBitMapAttr
#undef GetVPModeID
#define GetVPModeID mock_GetVPModeID
#undef GetDisplayInfoData
#define GetDisplayInfoData mock_GetDisplayInfoData
#undef GetRGB32
#define GetRGB32 mock_GetRGB32
#undef CopyMem
#define CopyMem mock_CopyMem
#undef AllocVec
#define AllocVec mock_AllocVec
#undef socket                           /* client(): soket 3 a na nom hned spojenie 5 z adresy 1 */
#define socket(a, b, c) 3
#undef bind
#define bind(s, a, l) 0
#undef listen
#define listen(s, n) 0
#undef accept
#define accept(s, a, l) (((struct sockaddr_in *)(a))->sin_addr.s_addr = 1, (void)(l), 5)
#undef getsockopt
#define getsockopt(s, l, n, v, size) ((l) == SOL_SOCKET && (n) == SO_SNDBUF ? (memcpy(v, &sndbuf, 4), (void)(size), 0) : -1)
#undef setsockopt
#define setsockopt(s, l, n, v, size) ((l) == SOL_SOCKET && (n) == SO_SNDBUF ? (void)memcpy(&sndbuf, v, 4) : (void)0)
#undef CloseSocket
#define CloseSocket(s) ((void)(s))
#undef gethostid
#define gethostid() 0

#define deflate mock_deflate
#define main remotekit_main
#include "../remotekit.c"
#undef main
#undef deflate
ZEXTERN int ZEXPORT deflate(z_streamp strm, int flush);    /* zlib.h ho vyssie deklaroval pod menom mock_deflate */

/* Spravy, ktore isli do deflate (nebalene), na kontrolu poradia; cap = 0: nic sa nezbiera. */
static UBYTE capbuf[256 * 1024];
static ULONG caplen;
static int cap;
static int packs;                       /* kolkokrat sa out zabalil a odoslal */

int mock_deflate(z_streamp s, int flush)
{
    packs++;
    if (cap && caplen + s->avail_in <= sizeof(capbuf)) {
        memcpy(capbuf + caplen, s->next_in, s->avail_in);
        caplen += s->avail_in;
    }
    return deflate(s, flush);
}

/* Zo zachytenych sprav zapise do hs ich h (pri obdlzniku 100) a do ns ich n; vrati pocet sprav, -1 pri zlom tvare. */
static int parse(UBYTE *hs, UWORD *xs, UWORD *ns, int max)
{
    ULONG at = 0;
    int k = 0;

    while (at + 8 <= caplen && k < max) {
        struct msg *e = (struct msg *)(capbuf + at);

        hs[k] = e->w ? 100 : e->h;
        xs[k] = e->x;
        ns[k] = e->n;
        k++;
        at += 8 + ((e->w || e->h > 1) ? e->n * 4UL : 0);
    }
    return at == caplen ? k : -1;
}

static struct Window win;
static struct Gadget bar, size;
static struct IntuitionBase ibase;
static struct Device dev;
static struct IOStdReq io;
static UBYTE outbuf[OUTSZ];
static int fails;

static void check(int ok, const char *what)
{
    if (!ok) {
        printf("FAIL %s\n", what);
        fails++;
    }
}

/* Cele spojenie podla scenara steps (mock_WaitSelect); v jeho krokoch 1 posle klient po jednej sprave z msgs. Cakania
 * ostanu vo waits, co islo do deflate, v capbuf. Vrati, co serve(). */
static int session(const BYTE *steps, const struct in *msgs)
{
    static UBYTE zoutbuf[ZOUTSZ];
    int ok;

    script = steps;
    pending = (const UBYTE *)msgs;
    netlen = nwaits = caplen = 0;
    zout = zoutbuf;
    shell = (struct Task *)1;               /* bez vypisu "done:" */
    scr = (struct Screen *)-1;
    describe(0);
    check(deflateInit2(&z, 1, Z_DEFLATED, -9, 1, Z_DEFAULT_STRATEGY) == Z_OK, "spojenie: deflate");
    cap = 1;
    ok = serve(1);
    cap = 0;
    deflateEnd(&z);
    forget();
    shell = NULL;
    return ok;
}

/* Klient posle jednu spravu a events() ju vykona. */
static void say(UBYTE cls, UBYTE code, WORD x, WORD y, UWORD qual)
{
    struct in m = { cls, code, x, y, qual };

    memcpy(net + netlen, &m, sizeof(m));
    netlen += sizeof(m);
    events(1);
}

#ifndef E2E
int main(void)
{
    struct msg *m = (struct msg *)outbuf;
    WORD *data = (WORD *)(m + 1);
    UWORD left = IEQUALIFIER_LEFTBUTTON | IEQUALIFIER_RELATIVEMOUSE;

    check(dotted((STRPTR)"192.168.0.10") && from == 0xC0A8000A, "FROM: adresa");
    from = 0;
    check(!dotted((STRPTR)"1.2.3"), "FROM: tri cisla");
    from = 0;
    check(!dotted((STRPTR)"1.2.3.4.5"), "FROM: pat cisel");
    from = 0;
    check(!dotted((STRPTR)"256.1.1.1"), "FROM: cislo nad 255");
    from = 0;
    check(!dotted((STRPTR)"a.b.c.d"), "FROM: pismena");
    from = 0;
    check(!dotted((STRPTR)"0.0.0.0"), "FROM: 0.0.0.0 by pustilo kazdeho");
    from = 0;
    out = outbuf;
    inio = &io;
    io.io_Device = &dev;
    dev.dd_Library.lib_Version = 47;
    IntuitionBase = &ibase;
    CyberGfxBase = (struct Library *)1;     /* len aby sa describe() karty pytal */
    ibase.FirstScreen = &wb;
    wb.RastPort.BitMap = &wbbm;
    wb.FirstWindow = &win;
    win.LeftEdge = 100;                 /* okno 100, 50 az 499, 349 */
    win.TopEdge = 50;
    win.Width = 400;
    win.Height = 300;
    win.MinWidth = 80;
    win.MinHeight = 40;
    win.MaxWidth = 0xFFFF;
    win.MaxHeight = 900;
    win.WLayer = &layer;
    layer.Window = &win;
    win.FirstGadget = &bar;
    bar.NextGadget = &size;
    bar.Width = 380;                    /* lista: 100, 50 az 479, 61 */
    bar.Height = 12;
    bar.GadgetType = GTYP_SYSGADGET | GTYP_WDRAGGING;
    size.LeftEdge = -17;                /* gadget velkosti v pravom dolnom rohu: 482, 340 az 499, 349 */
    size.TopEdge = -9;
    size.Width = 18;
    size.Height = 10;
    size.Flags = GFLG_RELRIGHT | GFLG_RELBOTTOM;
    size.GadgetType = GTYP_SYSGADGET | GTYP_SIZING;

    wb.MouseX = 200;
    wb.MouseY = 55;
    say(IECLASS_RAWMOUSE, IECODE_LBUTTON, 0, 0, left);
    check(used == 16 && m->x == 200 && m->y == 55 && !m->w && m->h == 2 && m->n == 2, "lista: sprava");
    check(!memcmp(data, &win.LeftEdge, 8), "lista: box okna");
    check(ndoio == 1 && cmd[0] == IND_ADDEVENT, "tlacidlo cez IND_ADDEVENT");
    say(IECLASS_CHANGEWINDOW, 0, 30, 40, 0);
    check(ncwb == 1 && cwb[0] == 30 && cwb[1] == 40 && cwb[2] == 400 && cwb[3] == 300, "presun okna");
    say(IECLASS_CHANGEWINDOW, 0, 1, 1, 0);
    check(ncwb == 1, "bez drzaneho okna nic");
    {   /* obrazovka sa zavrie, kym sa vykonava davka sprav (tu pri klavese): presun okna z tej istej davky sa
         * jej zoznamu okien uz nedotkne a ping jej kurzor necita */
        static const struct in batch[3] = { { IECLASS_RAWKEY, 0x20, 0, 0, 0 }, { IECLASS_CHANGEWINDOW, 0, 30, 40, 0 },
                                            { IECLASS_NULL, 0, 0, 0, 0 } };

        say(IECLASS_RAWMOUSE, IECODE_LBUTTON, 0, 0, left);     /* kurzor je stale na liste: okno sa drzi */
        memcpy(net, batch, sizeof(batch));
        netlen = sizeof(batch);
        used = 0;
        shut = 1;
        events(1);
        shut = 0;
        ibase.FirstScreen = &wb;
        check(ncwb == 1 && !held, "obrazovka zavreta pocas davky: okno sa nehyba");
        check(used == 8 && m->h == 1 && !m->x && !m->y, "obrazovka zavreta pocas davky: ping jej kurzor necita");
    }

    used = 0;
    wb.MouseX = 482;                    /* prvy bod gadgetu */
    wb.MouseY = 340;
    say(IECLASS_RAWMOUSE, IECODE_LBUTTON, 0, 0, left);
    check(used == 24 && m->h == 3 && m->n == 4, "gadget velkosti: sprava");
    check(!memcmp(data, &win.LeftEdge, 8) && !memcmp(data + 4, &win.MinWidth, 8), "gadget velkosti: box a medze");
    say(IECLASS_CHANGEWINDOW, 1, 250, 120, 0);
    check(ncwb == 2 && cwb[0] == 100 && cwb[1] == 50 && cwb[2] == 250 && cwb[3] == 120, "velkost okna");

    used = 0;
    win.Flags = WFLG_MENUSTATE;
    ibase.ActiveWindow = &win;
    say(IECLASS_RAWMOUSE, IECODE_LBUTTON, 0, 0, left);
    check(!used, "otvorena ponuka: lista sa nehlada");

    ndoio = 0;
    dev.dd_Library.lib_Version = 46;
    say(IECLASS_RAWMOUSE, IECODE_RBUTTON, 0, 0, IEQUALIFIER_RBUTTON | IEQUALIFIER_RELATIVEMOUSE);
    dev.dd_Library.lib_Version = 47;
    say(IECLASS_RAWKEY, 0x20, 0x3141, 0x5926, IEQUALIFIER_LSHIFT);
    check(last.ie_Qualifier == IEQUALIFIER_LSHIFT && last.ie_X == 0x3141 && last.ie_Y == 0x5926,
          "klaves: Shift a dve predosle stlacenia");
    say(IECLASS_RAWMOUSE, IECODE_RBUTTON | IECODE_UP_PREFIX, 0, 0, IEQUALIFIER_RELATIVEMOUSE);
    check(ndoio == 3 && cmd[0] == IND_WRITEEVENT && cmd[1] == IND_WRITEEVENT && cmd[2] == IND_ADDEVENT,
          "input.device 46 a klavesy cez IND_WRITEEVENT");
    check(!delayed, "klik bez tahania neceka");
    say(IECLASS_NEWPOINTERPOS, 0, wb.MouseX + NUDGE + 1, wb.MouseY, IEQUALIFIER_RBUTTON);
    say(IECLASS_RAWMOUSE, IECODE_RBUTTON | IECODE_UP_PREFIX, 0, 0, IEQUALIFIER_RELATIVEMOUSE);
    check(delayed == SETTLE, "pustenie po tahani pocka SETTLE");

    {   /* otazka okna po UDP: odpoved len na "PLK?" celu, s velkostou obrazovky vpredu (wb bez velkosti je tu
         * verejna obrazovka) */
        static struct Screen front;

        front.Width = 1920;
        front.Height = 1080;
        ibase.FirstScreen = &front;
        memcpy(asked, "PLK?", 4);
        askedlen = 4;
        answer(3);
        check(ntold == 1 && toldlen == 44 && !memcmp(told_pc, "PLK!", 4) && told_pc[1] == 1920 && told_pc[2] == 1080 &&
              !strcmp((char *)(told_pc + 3), "PiStorm"), "odpoved na otazku: obrazovka vpredu");
        askedlen = 3;
        answer(3);
        memcpy(asked, "PLK!", 4);
        askedlen = 4;
        answer(3);
        check(ntold == 1, "na kratku a na inu otazku ticho");
        ibase.FirstScreen = &wb;
    }

    {   /* Bitplany: hires 40x70, 3 roviny (tretia ma ukazovatel -1 = same jednotky), riadok roviny 6 bajtov,
         * v sprave zarovnany na 8. Dva pasy: 64 a 6 riadkov. */
        static UBYTE plane[2][6 * 70], other_title[] = "Other", name[] = "A screen with a title longer than the field";
        static struct Screen other;
        static struct BitMap otherbm;
        ULONG *pl = (ULONG *)(m + 1), i, hits = 0;
        UBYTE *row = (UBYTE *)(m + 1);
        LONG got[8];

        for (i = 0; i < sizeof(plane[0]); i++) {
            plane[0][i] = i * 7 + 1;
            plane[1][i] = i * 13 + 5;
        }
        for (i = 0; i < 32; i++)
            colour[i] = 0x070503 * i + 0x0000F0;
        cmap.Count = 32;
        wb.ViewPort.ColorMap = other.ViewPort.ColorMap = &cmap;
        rtg[0] = 0;
        modeid = HIRES_KEY;
        wbbm.BytesPerRow = 6;
        wbbm.Rows = 70;
        wbbm.Depth = 3;
        wbbm.Planes[0] = plane[0];
        wbbm.Planes[1] = plane[1];
        wbbm.Planes[2] = (PLANEPTR)-1;
        wb.Width = 40;
        wb.Height = 70;
        wb.Title = name;
        scr = (struct Screen *)-1;
        check(describe(0) && si.w == 40 && si.h == 70 && si.kind == KIND_PLANAR && si.depth == 3 && si.stride == 8 &&
              si.ax == 22 && si.ay == 44 && !si.fmt && !si.flags, "bitplany: popis obrazovky");
        check(sizeof(si) == 44 && !memcmp(si.title, name, 31) && !si.title[31], "bitplany: nazov sa skrati na 31 znakov");
        check(!describe(0), "ta ista obrazovka sa nepopisuje znova");
        used = 0;
        check(colours(1) == 1 && used == 8 + 32 && !m->w && m->h == 6 && m->n == 8 && !m->x, "paleta: sprava");
        check(pl[0] == colour[0] && pl[5] == colour[5] && pl[7] == colour[7], "paleta: farby ako 0x00RRGGBB");
        used = 0;
        check(colours(1) == 0 && !used, "paleta bez zmeny nejde");
        colour[3] ^= 0x010000;
        check(colours(1) == 1 && pl[3] == colour[3], "zmenena paleta ide znova");
        used = 0;
        check(bands(1, 1) == 70 && used == 2 * 8 + 70 * 24, "bitplany: prvy prechod posle vsetky riadky");
        check(!m->w && m->h == 5 && m->x == 64 && m->y == 0 && m->n == 64 * 6, "bitplany: sprava o prvom pase");
        row += 5 * 24;                  /* riadok 5: rovina 0, vypln, rovina 1, vypln, rovina 2 same jednotky */
        check(!memcmp(row, plane[0] + 30, 6) && !row[6] && !row[7] && !memcmp(row + 8, plane[1] + 30, 6) &&
              !row[14] && !row[15] && row[16] == 0xFF && row[21] == 0xFF && !row[22] && !row[23], "bitplany: riadok v sprave");
        m = (struct msg *)(outbuf + 8 + 64 * 24);
        check(m->h == 5 && m->x == 6 && m->y == 64 && m->n == 6 * 6, "bitplany: sprava o druhom pase");
        m = (struct msg *)outbuf;
        used = 0;
        for (i = 0; i < 8; i++)
            hits += bands(1, 0) != 0;
        check(!hits && !used, "bitplany bez zmeny: nic nejde");
        plane[1][37 * 6 + 2] ^= 0x10;   /* jeden bod v riadku 37: vzorka ho najde najneskor na osmy prechod */
        for (i = 0; i < 8; i++)
            got[i] = bands(1, 0);
        for (i = 0, hits = 0; i < 8; i++)
            hits += got[i] == 1;
        check(hits == 1 && used == 8 + 24 && m->x == 1 && m->y == 37 && m->n == 6, "bitplany: zmeneny riadok ide raz a sam");
        check(((UBYTE *)(m + 1))[8 + 2] == plane[1][37 * 6 + 2], "bitplany: zmeneny bajt v sprave");
        {   /* program s dvoma obrazmi vymenil bitmapu obrazovky: je to ta ista obrazovka a cita sa z novej bitmapy */
            static struct BitMap flip;
            static UBYTE back[6 * 70];

            flip = wbbm;
            memcpy(back, plane[0], sizeof(back));
            back[20 * 6 + 1] ^= 0x01;
            flip.Planes[0] = back;
            wb.RastPort.BitMap = &flip;
            check(!describe(0), "vymenena bitmapa nie je nova obrazovka");
            used = 0;
            for (i = 0, hits = 0; i < 8; i++)
                hits += bands(1, 0) == 1;
            check(hits == 1 && used == 8 + 24 && m->x == 1 && m->y == 20, "z vymenenej bitmapy sa cita");
            wb.RastPort.BitMap = &wbbm;
        }

        other.RastPort.BitMap = &otherbm;       /* vpredu je ina obrazovka: citanie sa prerusi a popis je novy */
        other.Width = 320;
        other.Height = 200;
        other.DefaultTitle = other_title;
        otherbm.BytesPerRow = 40;
        otherbm.Rows = 200;
        otherbm.Depth = 6;
        ibase.FirstScreen = &other;
        modeid = HAM_KEY;
        used = 0;
        check(bands(1, 1) == -3 && colours(1) == -3 && !used, "ina obrazovka vpredu: -3");
        clk = -3000UL;                          /* tu aj nizsie sa hodiny uprostred skusky pretocia, ako na Amige po 100 minutach */
        check(describe(5000) == -1 && si.w == 40 && shadow, "nova obrazovka vpredu: najprv pocka, nic nemeni");
        clk += 4999;
        check(describe(5000) == -1, "nova obrazovka: este nie");
        ibase.FirstScreen = &wb;
        check(!describe(5000), "povodna sa vratila: nic nove");
        ibase.FirstScreen = &other;
        clk += 4999;
        check(describe(5000) == -1, "po navrate povodnej sa caka odznova");
        clk += 5000;
        check(describe(5000) == 1 && si.kind == KIND_NONE && si.w == 320 && si.h == 200 && !strcmp((char *)si.title, "Other") &&
              !shadow, "HAM je necitatelna obrazovka s nazvom");
        modeid = EXTRAHALFBRITE_KEY;            /* Extra Half-Brite: 32 farieb a ich polovice */
        other.ViewPort.Modes = EXTRA_HALFBRITE;
        scr = (struct Screen *)-1;
        check(describe(0) && si.kind == KIND_PLANAR && si.depth == 6 && si.stride == 40, "EHB: popis");
        used = 0;
        check(colours(1) == 1 && m->n == 64 && pl[1] == colour[1] && pl[33] == ((colour[1] >> 1) & 0x7F7F7F), "EHB: paleta");
        /* prehliadac obrazkov zavrel obrazovku a hned otvoril rovnako velku na tej istej adrese, ale HAM */
        other.ViewPort.Modes = HAM;
        modeid = HAM_KEY;
        check(describe(0) == 1 && si.kind == KIND_NONE, "HAM na mieste EHB je nova obrazovka");
        other.ViewPort.Modes = 0;
        ibase.FirstScreen = NULL;               /* ziadna obrazovka */
        check(describe(0) && si.kind == KIND_NONE && !si.w && !describe(0), "bez obrazovky");
        ibase.FirstScreen = &wb;

        rtg[0] = 2;                             /* 16-bitova obrazovka karty 64x64: riadky tak, ako lezia v pamati */
        rtg[1] = PIXFMT_RGB16PC;
        rtg[2] = 256;
        rtg[3] = rtg[4] = 64;
        for (i = 0; i < sizeof(screen); i++)
            screen[i] = i * 3 + (i >> 8);
        check(describe(0) && si.kind == KIND_CHUNKY && si.depth == 2 && si.fmt == PIXFMT_RGB16PC && si.stride == 256 &&
              si.ax == 1 && si.ay == 1, "16 bitov: popis");
        used = 0;
        check(bands(1, 1) == 64 && used == 8 + 64 * 256 && m->h == 5 && m->x == 64 && !memcmp(m + 1, screen, 64 * 256),
              "16 bitov: riadky ako v pamati");
        screen[10 * 256 + 7] ^= 1;
        screen[12 * 256 + 100] ^= 1;
        for (i = 0, hits = 0, used = 0; i < 4 && !hits; i++)
            hits = bands(1, 0);
        check(hits == 3 && used == 8 + 3 * 256 && m->x == 3 && m->y == 10, "16 bitov: pas od prveho po posledny zmeneny riadok");
        rtg[0] = 5;                             /* hlbka, ktoru program nepozna */
        scr = (struct Screen *)-1;
        check(describe(0) && si.kind == KIND_NONE, "neznama hlbka je necitatelna");
        rtg[0] = 2;                             /* format bodov, ktory k hlbke nepatri: klient by z neho obraz nezlozil */
        rtg[1] = PIXFMT_BGRA32;
        scr = (struct Screen *)-1;
        check(describe(0) && si.kind == KIND_NONE && !si.flags, "format bodov, ktory k hlbke nepatri, je necitatelny");
        rtg[1] = PIXFMT_RGB16PC;
        rtg[2] = 150;                           /* riadok sa cita po 4 bajtoch */
        scr = (struct Screen *)-1;
        check(describe(0) && si.kind == KIND_NONE, "riadok nedelitelny 4 je necitatelny");
        rtg[0] = 0;                             /* bitmapa nizsia nez obrazovka: citalo by sa za nou */
        modeid = HIRES_KEY;
        wbbm.Rows = 69;
        scr = (struct Screen *)-1;
        check(describe(0) && si.kind == KIND_NONE, "bitmapa nizsia nez obrazovka je necitatelna");
        rtg[1] = PIXFMT_BGRA32;
        rtg[2] = 256;
        rtg[0] = 4;                             /* na tien obrazovky nie je pamat: necitatelna, flags to povie klientovi */
        allocfail = 1;
        scr = (struct Screen *)-1;
        check(describe(0) && si.kind == KIND_NONE && si.flags == 1 && !shadow && !stripmem && !allocfail,
              "bez pamate: bit 0 vo flags");
        forget();
        used = 0;
    }

    /* Tempo: po klavese a po pohybe s drzanym tlacidlom HOT prechodov po KEY_MS, inak IDLE_MS. Kroky:
     * prvy obraz (0), pokoj a v nom klaves (60, potom 10 do prechodu), styri rychle (10), pokoj a v nom
     * pohyb s lavym tlacidlom (60; pohyb cakanie neskracuje, dobehne zvysok 0), rychly (10) a koniec. */
    {
        static const BYTE steps[] = { 0, 1, 0, 0, 0, 0, 0, 1, 0, -1 };
        static const LONG want[] = { 0, 60, 10, 10, 10, 10, 10, 60, 0, 10 };
        static const struct in msgs[2] = { { IECLASS_RAWKEY, 0x20, 0, 0, 0 },
                                           { IECLASS_NEWPOINTERPOS, 0, 5, 5, IEQUALIFIER_LEFTBUTTON } };
        /* sprava uz pocas prveho prechodu: vykona sa bez cakania (0, 0); po klavese ma jeho program hned po prechode
         * KEY_MS, pohyb s drzanym tlacidlom obraz nezdrzi; po oboch styri rychle prechody a pokoj */
        static const BYTE during[] = { 1, 0, 0, 0, 0, 0, 0, -1 };
        static const LONG rush[2][8] = { { 0, 0, 10, 10, 10, 10, 10, 60 }, { 0, 0, 0, 10, 10, 10, 10, 60 } };
        static const struct in ping = { IECLASS_NULL, 0, 0, 0, 0 };

        rtg[0] = 4;                     /* 32-bitova obrazovka 64x64, 256 bajtov na riadok */
        rtg[1] = PIXFMT_BGRA32;
        rtg[2] = 256;
        rtg[3] = rtg[4] = 64;
        wb.Title = NULL;
        clk = -100000UL;
        session(steps, msgs);
        check(si.kind == KIND_CHUNKY && si.depth == 4 && si.stride == 256 && !si.title[0], "tempo: obrazovka");
        check(nwaits == 10 && !memcmp(waits, want, sizeof(want)), "tempo: cakania po klavese a po pohybe s tlacidlom");
        check(codes[(ndoio - 2) & 7] == (IECLASS_RAWKEY << 8 | 0x20 | IECODE_UP_PREFIX) &&
              codes[(ndoio - 1) & 7] == (IECLASS_RAWMOUSE << 8 | IECODE_LBUTTON | IECODE_UP_PREFIX) &&
              cmd[(ndoio - 1) & 7] == IND_ADDEVENT, "koniec spojenia pusti drzany klaves aj tlacidlo");
        early = 1;
        session(during, &msgs[0]);
        check(nwaits == 8 && !memcmp(waits, rush[0], sizeof(rush[0])), "klaves pocas prechodu");
        early = 1;
        session(during, &msgs[1]);
        check(nwaits == 8 && !memcmp(waits, rush[1], sizeof(rush[1])), "pohyb s tlacidlom pocas prechodu");
        {   /* dva pasy, sprava klienta pride az pri druhom: odpoved na ping ide hned aj s prvym pasom, nie az s koncom
             * prechodu; koniec spojenia prechod hned ukonci */
            static const BYTE asks[] = { 0, 1, 0, -1 }, quits[] = { 0, -1, -1 };
            UBYTE hs[8];
            UWORD xs[8], ns[8], i;

            rtg[4] = 128;
            early = 2;
            packs = 0;
            session(asks, &ping);
            check(packs == 2 && parse(hs, xs, ns, 8) == 4 && hs[0] == 100 && hs[1] == 1 && hs[2] == 100 && hs[3] == 0,
                  "ping pocas prechodu");
            for (i = 2; i <= 4; i += 2) {   /* riadky 16-bitovej obrazovky, potom dlazdice 32-bitovej */
                rtg[0] = i;
                rtg[1] = i == 2 ? PIXFMT_RGB16PC : PIXFMT_BGRA32;
                early = 2;
                session(quits, NULL);
                check(nwaits == 2 && !caplen && si.depth == i, "koniec spojenia pocas prechodu");
            }
            rtg[4] = 64;
        }
        {   /* strazca ticha: klient posle ping a zmlkne; hodiny idu len cakanim, scenar bez strazcu dobehne na koniec */
            static BYTE silent[400];
            ULONG from = clk = -15000000UL;

            silent[1] = 1;
            silent[399] = -1;
            packs = 0;
            session(silent, &ping);
            check(script < silent + 399 && (clk - from) / 1000000 >= QUIET_SECS, "strazca ticha: mlciaci klient je prec");
            check(packs > QUIET_SECS / 2 && packs < QUIET_SECS + 4, "v pokoji ide koniec prechodu asi raz za sekundu");
        }
        {   /* zamok bitmapy raz zlyha: prechod bez obrazu, spojenie ostava, obraz pride dalsim prechodom */
            static const BYTE once[] = { 0, 0, -1 };
            UBYTE hs[8];
            UWORD xs[8], ns[8];
            int ok, k;

            lockfail = 1;
            ok = session(once, NULL);
            k = parse(hs, xs, ns, 8);
            check(ok && !lockfail && k == 3 && hs[0] == 0 && !xs[0] && hs[1] == 100 && hs[2] == 0 && xs[2] == 1,
                  "zamok bitmapy zlyhal: spojenie ostava a dalsi prechod posle obraz");
            /* dva pasy a obraz, ktory sa stale meni; v druhom prechode zlyha zamok druheho pasu (piaty): prvy pas uz
             * je v tieni a musi odist hned, nie az s dalsou zmenou */
            rtg[4] = 128;
            moving = 1;
            lockfail = 5;
            session(once + 1, NULL);
            check(!lockfail && parse(hs, xs, ns, 8) == 5 && hs[3] == 100 && hs[4] == 0, "zamok zlyhal v polovici prechodu");
            moving = 0;
            rtg[4] = 64;
        }
    }

    {   /* serve(): zmena obrazovky -> h 4, paleta, riadky, koniec prechodu; a sprava o riadkoch delena podla OUTSZ */
        static UBYTE pa[2 * 4], pb[2 * 4];
        static struct Screen b;
        static struct BitMap bbm;
        static const BYTE steps[] = { 2, 0, 0, -1 };
        UBYTE hs[32];
        UWORD xs[32], ns[32];
        int k, i, at4 = -1;

        memset(pa, 0x5A, sizeof(pa));
        memset(pb, 0xA5, sizeof(pb));
        rtg[0] = 0;
        modeid = HIRES_KEY;
        cmap.Count = 32;
        wbbm.BytesPerRow = 2;           /* A: 16x4, 1 rovina */
        wbbm.Rows = 4;
        wbbm.Depth = 1;
        wbbm.Planes[0] = pa;
        wb.Width = 16;
        wb.Height = 4;
        b.RastPort.BitMap = &bbm;       /* B: 16x4, 2 roviny */
        b.ViewPort.ColorMap = &cmap;
        b.Width = 16;
        b.Height = 4;
        bbm.BytesPerRow = 2;
        bbm.Rows = 4;
        bbm.Depth = 2;
        bbm.Planes[0] = pb;
        bbm.Planes[1] = pb;
        ibase.FirstScreen = &wb;
        swapto = &b;
        peeks = 0;
        session(steps, NULL);
        check(peeks == 2, "zmena: bitplany sa pred kazdym zmenenym pasom pytaju na spravy klienta");
        k = parse(hs, xs, ns, 32);
        for (i = 0; i < k; i++)
            if (hs[i] == 4 && at4 < 0)
                at4 = i;
        check(k >= 7 && hs[0] == 6 && ns[0] == 2 && hs[1] == 5 && hs[2] == 0, "zmena: prvy prechod A (paleta, riadky, koniec)");
        check(at4 > 0 && at4 + 3 < k && ns[at4] == 11 && hs[at4 + 1] == 6 && ns[at4 + 1] == 4 && hs[at4 + 2] == 5 &&
              xs[at4 + 2] == 4 && hs[at4 + 3] == 0 && si.depth == 2, "zmena: h 4 zo serve(), za nim paleta B, riadky B, koniec");
        ibase.FirstScreen = &wb;

        rtg[0] = 1;                     /* 8-bitova obrazovka karty 2000x40, riadok 2048 bajtov: 31 riadkov na spravu */
        rtg[1] = PIXFMT_LUT8;
        rtg[2] = 2048;
        rtg[3] = 2000;
        rtg[4] = 40;
        scr = (struct Screen *)-1;
        check(describe(0) && si.kind == KIND_CHUNKY && si.stride == 2048, "delenie: popis");
        used = 0;
        check(colours(1) == 1 && m->n == 32, "paleta: najviac Count farieb");
        check(deflateInit2(&z, 1, Z_DEFLATED, -9, 1, Z_DEFAULT_STRATEGY) == Z_OK, "delenie: deflate");
        caplen = 0;
        cap = 1;
        used = 0;
        check(bands(1, 1) == 40 && flush(1), "delenie: prvy prechod");
        cap = 0;
        deflateEnd(&z);
        k = parse(hs, xs, ns, 32);
        check(k == 2 && hs[0] == 5 && xs[0] == 31 && ns[0] == 31 * 512 && hs[1] == 5 && xs[1] == 9 && ns[1] == 9 * 512 &&
              ((struct msg *)(capbuf + 8 + 31 * 2048))->y == 31, "delenie: 31 + 9 riadkov");
        forget();
    }

    {   /* prijate spojenie: velky zasobnik TCP sa zmensi na QUEUE, maly ostane; s FROM cudzia adresa neprejde */
        static const BYTE call[] = { 1, 1, 1, -1 };

        from = told = 1;                /* s FROM bez otazok po UDP; hlaska o starte uz bola */
        pending = capbuf;
        script = call;
        sndbuf = 200000;
        check(client(6910, 0) == 5 && sndbuf == QUEUE, "velky zasobnik TCP");
        sndbuf = QUEUE / 2;
        check(client(6910, 0) == 5 && sndbuf == QUEUE / 2, "maly zasobnik TCP");
        from = 2;                       /* spojenie ma adresu 1: zavriet ho a cakat dalej */
        shell = (struct Task *)1;       /* bez vypisu "no connection" */
        check(client(6910, 0) == -1, "FROM: cudzia adresa");
        shell = NULL;
        from = 0;
    }

    printf("inputtest: %d errors\n", fails);
    return fails ? 20 : 0;
}
#endif
