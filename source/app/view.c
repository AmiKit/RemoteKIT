/* RemoteKIT pre Linux, Mac a Windows: okno so zivym obrazom Amigy a s jej ovladanim, v SDL2. Vypocty su
   v layout.c a input.c.
   Siet bezi vo vlakne a pise body rovno do pamate obrazu (wire_run), okno z nej do textury prenesie len
   obdlznik, ktory sa zmenil. Kurzor PC v okne je kurzor Amigy: posiela sa jeho poloha a Amiga k nej dojde
   skutocnym pohybom mysi. Pod obrazom (alebo cez jeho spodok, ked pod nim nie je miesto) je pasik so zivymi
   hodnotami. Tahanie okna Amigy za listu alebo gadget velkosti: Amiga po stlaceni posle box okna, toto okno
   potom kresli len obrys a pri pusteni poziada Amigu o zmenu. Okno ukazuje obrazovku, ktora je na Amige
   prave vpredu; ked sa dopredu dostane ina, prejde na nu. Obraz sa nezmensuje: ked sa do okna nezmesti,
   okno ukazuje vyrez a posuva ho, kym je kurzor pri jeho okraji. Zvacsit sa da tlacidlami na pasiku, vzdy
   na cely nasobok. F11 (na Macu aj Ctrl+Cmd+F) prepina celu obrazovku a okno, F12 skryje a ukaze pasik,
   Ctrl+F12 okno zavrie. Klavesnicu okno zachyti, kym je vpredu: klavesy Win (na Macu Cmd) su lava a prava
   Amiga a system ich nedostane (na Windows mu ostava Alt+Tab, na Macu skratky ako Cmd+Tab a Cmd+medzernik).
   Pasik je kresleny v bodoch obrazovky pismom systemu, velky podla mierky monitora. F12 v okne zmensi okno
   o pasik (pri uzkom obraze aj na jeho sirku) a druhe ho vrati: cierny pas po pasiku neostane.
   obmedzenie: tvar kurzora Amigy sa neprenasa, v okne je sipka systemu. */
#include "view.h"

#include "net.h"
#include <SDL.h>
#include <math.h>
#include <stdlib.h>
#ifdef REMOTEKIT_ICON
#include "icon.h"         /* icon_bmp: z icon.png ho robi build.sh */
#endif
#ifdef _WIN32
#include <SDL_syswm.h>
#include <dwmapi.h>
#endif

#include "input.h"
#include "layout.h"
#include "text.h"
#include "wire.h"

#define MOVE_MS 10              /* tik: posun vyrezu, poloha mysi, doposielanie */
#define MOVE_GAP 0.015          /* s: polohy pri pohybe najviac takto husto, kazda stoji Amigu procesor */
#define PINGS 256
#define GAP "   |   "           /* medzi udajmi v liste okna */
#define NAME "RemoteKIT by J\xc3\xa1n Zahuran\xc4\x8d\xc3\xadk / AmiKit"   /* UTF-8, zdrojak ostava ASCII */
#ifdef __APPLE__
#define FULLKEY "CTRL+CMD+F"    /* F11 si berie macOS, na notebooku bez fn meni hlasitost */
#else
#define FULLKEY "F11"
#endif

enum { EV_DIRTY, EV_SCREEN, EV_END };   /* udalosti z vlakna siete */

struct view {
    int s, quit;
    const char *host;
    Uint32 event;                       /* typ udalosti z vlakna siete */
    Uint64 t0;
    SDL_Window *win;
#ifdef _WIN32
    HWND hwnd;
#endif
    SDL_Renderer *ren;
    SDL_Texture *tex, *bartex;
    SDL_mutex *lock;                    /* pings, armed, pressed, hit, dirty, lag, rtt: pise aj vlakno siete */
    SDL_sem *adopted;                   /* vlakno siete caka, kym okno prejde na novu obrazovku */
    struct display first, shown, next;  /* shown meni len vlakno okna */
    int adopt_ok;
    uint32_t *frame;
    int w, h;                           /* body obrazu */
    int zoom, zx, zy, sw, sh;           /* zvacsenie; kolkokrat sa bod Amigy kresli vodorovne a zvislo; velkost obrazu v okne */
    double scale;                       /* body renderera na bod okna (HiDPI) */
    double ui;                          /* mierka pasika a pisma: na Windows z DPI monitora, inde scale */
    int bh, least;                      /* vyska pasika; najuzsie okno, do ktoreho sa zmesti cely pasik */
    struct input in;
    unsigned char *queue;               /* spravy, ktore soket este nevzal (Amiga necita) */
    int qlen, qcap;
    double pings[PINGS];                /* casy pingov bez odpovede; TCP drzi ich poradie */
    int pingfed[PINGS], phead, pcount;  /* fed pri kazdom z nich */
    int off[2], view[2], spot[12];      /* kde v okne lezi obraz; vnutro okna; texty pasika, na ktore sa klika */
    uint32_t *barpix;
    int barwide, barhigh;
    int px, py, gx, gy;                 /* kurzor v bodoch Amigy; kde islo lave tlacidlo dole */
    int placed, full, bar, armed, late, redraw, homex, homey;
    SDL_BlendMode invert;               /* farby obrazu naopak (obrys tahaneho okna) */
    int mark[4], marked;                /* obrys tahaneho okna, ako je nakresleny */
    int hit[10], nhit;                  /* co Amiga poslala po stlaceni na liste alebo gadgete velkosti */
    SDL_atomic_t ended, bytes, passes, fed;
    char end[160];                      /* preco prijem skoncil */
    double rtt, lag, asked, pressed, moved;
    int fedseen, lagcount;
    double lags[4];
    int dirty, posted;                  /* zmeneny obdlznik obrazu; udalost o nom uz ide */
    SDL_Rect dr;
    struct part parts[6];
    int nparts;
};

static int pick = 1;                    /* zvacsenie, ake si pouzivatel vybral (0 = MAX); plati aj pre dalsie obrazovky */

/* scancode SDL -> scancode PC (bit 8 = rozsireny), ako ich berie input.c; 0 = Amiga ho nedostane */
static const short pc[SDL_NUM_SCANCODES] = {
    [SDL_SCANCODE_ESCAPE] = 0x01, [SDL_SCANCODE_1] = 0x02, [SDL_SCANCODE_2] = 0x03, [SDL_SCANCODE_3] = 0x04,
    [SDL_SCANCODE_4] = 0x05, [SDL_SCANCODE_5] = 0x06, [SDL_SCANCODE_6] = 0x07, [SDL_SCANCODE_7] = 0x08,
    [SDL_SCANCODE_8] = 0x09, [SDL_SCANCODE_9] = 0x0A, [SDL_SCANCODE_0] = 0x0B, [SDL_SCANCODE_MINUS] = 0x0C,
    [SDL_SCANCODE_EQUALS] = 0x0D, [SDL_SCANCODE_BACKSPACE] = 0x0E, [SDL_SCANCODE_TAB] = 0x0F,
    [SDL_SCANCODE_Q] = 0x10, [SDL_SCANCODE_W] = 0x11, [SDL_SCANCODE_E] = 0x12, [SDL_SCANCODE_R] = 0x13,
    [SDL_SCANCODE_T] = 0x14, [SDL_SCANCODE_Y] = 0x15, [SDL_SCANCODE_U] = 0x16, [SDL_SCANCODE_I] = 0x17,
    [SDL_SCANCODE_O] = 0x18, [SDL_SCANCODE_P] = 0x19, [SDL_SCANCODE_LEFTBRACKET] = 0x1A,
    [SDL_SCANCODE_RIGHTBRACKET] = 0x1B, [SDL_SCANCODE_RETURN] = 0x1C, [SDL_SCANCODE_LCTRL] = 0x1D,
    [SDL_SCANCODE_A] = 0x1E, [SDL_SCANCODE_S] = 0x1F, [SDL_SCANCODE_D] = 0x20, [SDL_SCANCODE_F] = 0x21,
    [SDL_SCANCODE_G] = 0x22, [SDL_SCANCODE_H] = 0x23, [SDL_SCANCODE_J] = 0x24, [SDL_SCANCODE_K] = 0x25,
    [SDL_SCANCODE_L] = 0x26, [SDL_SCANCODE_SEMICOLON] = 0x27, [SDL_SCANCODE_APOSTROPHE] = 0x28,
    [SDL_SCANCODE_GRAVE] = 0x29, [SDL_SCANCODE_LSHIFT] = 0x2A, [SDL_SCANCODE_BACKSLASH] = 0x2B,
    [SDL_SCANCODE_NONUSHASH] = 0x2B, [SDL_SCANCODE_Z] = 0x2C, [SDL_SCANCODE_X] = 0x2D, [SDL_SCANCODE_C] = 0x2E,
    [SDL_SCANCODE_V] = 0x2F, [SDL_SCANCODE_B] = 0x30, [SDL_SCANCODE_N] = 0x31, [SDL_SCANCODE_M] = 0x32,
    [SDL_SCANCODE_COMMA] = 0x33, [SDL_SCANCODE_PERIOD] = 0x34, [SDL_SCANCODE_SLASH] = 0x35,
    [SDL_SCANCODE_RSHIFT] = 0x36, [SDL_SCANCODE_KP_MULTIPLY] = 0x37, [SDL_SCANCODE_LALT] = 0x38,
    [SDL_SCANCODE_SPACE] = 0x39, [SDL_SCANCODE_CAPSLOCK] = 0x3A, [SDL_SCANCODE_F1] = 0x3B,
    [SDL_SCANCODE_F2] = 0x3C, [SDL_SCANCODE_F3] = 0x3D, [SDL_SCANCODE_F4] = 0x3E, [SDL_SCANCODE_F5] = 0x3F,
    [SDL_SCANCODE_F6] = 0x40, [SDL_SCANCODE_F7] = 0x41, [SDL_SCANCODE_F8] = 0x42, [SDL_SCANCODE_F9] = 0x43,
    [SDL_SCANCODE_F10] = 0x44, [SDL_SCANCODE_SCROLLLOCK] = 0x46, [SDL_SCANCODE_KP_7] = 0x47,
    [SDL_SCANCODE_KP_8] = 0x48, [SDL_SCANCODE_KP_9] = 0x49, [SDL_SCANCODE_KP_MINUS] = 0x4A,
    [SDL_SCANCODE_KP_4] = 0x4B, [SDL_SCANCODE_KP_5] = 0x4C, [SDL_SCANCODE_KP_6] = 0x4D,
    [SDL_SCANCODE_KP_PLUS] = 0x4E, [SDL_SCANCODE_KP_1] = 0x4F, [SDL_SCANCODE_KP_2] = 0x50,
    [SDL_SCANCODE_KP_3] = 0x51, [SDL_SCANCODE_KP_0] = 0x52, [SDL_SCANCODE_KP_PERIOD] = 0x53,
    [SDL_SCANCODE_NONUSBACKSLASH] = 0x56, [SDL_SCANCODE_KP_ENTER] = 0x11C, [SDL_SCANCODE_RCTRL] = 0x11D,
    [SDL_SCANCODE_KP_DIVIDE] = 0x135, [SDL_SCANCODE_RALT] = 0x138, [SDL_SCANCODE_HOME] = 0x147,
    [SDL_SCANCODE_UP] = 0x148, [SDL_SCANCODE_PAGEUP] = 0x149, [SDL_SCANCODE_LEFT] = 0x14B,
    [SDL_SCANCODE_RIGHT] = 0x14D, [SDL_SCANCODE_END] = 0x14F, [SDL_SCANCODE_DOWN] = 0x150,
    [SDL_SCANCODE_PAGEDOWN] = 0x151, [SDL_SCANCODE_INSERT] = 0x152, [SDL_SCANCODE_DELETE] = 0x153,
    [SDL_SCANCODE_APPLICATION] = 0x15D, [SDL_SCANCODE_F13] = 0x46,     /* F13 ako Scroll Lock: Mac ho nema */
};

static int imin(int a, int b) { return a < b ? a : b; }
static int imax(int a, int b) { return a > b ? a : b; }

static double now(struct view *v)
{
    return (double)(SDL_GetPerformanceCounter() - v->t0) / (double)SDL_GetPerformanceFrequency();
}

static void post(struct view *v, int code)
{
    SDL_Event e;
    SDL_zero(e);
    e.type = v->event;
    e.user.code = code;
    SDL_PushEvent(&e);
}

static int focused(struct view *v) { return (SDL_GetWindowFlags(v->win) & SDL_WINDOW_INPUT_FOCUS) != 0; }

/* Plny soket nesmie zastavit okno ani spravu zahodit: stratene pustenie tlacidla by ho na Amige nechalo dole.
   Rad doposiela aj tik. 0 = spojenie je prec (koniec ohlasi vlakno siete).
   obmedzenie: polohy v rade sa nezlucuju; rad rastie, len kym Amiga necita. */
static int drain(struct view *v)
{
    while (v->qlen > 0) {
        int n = sendnow(v->s, v->queue, imin(v->qlen, 1024)), e = n < 0 ? neterr() : 0;
        if (n < 0)
            return e == EAGAIN || e == EWOULDBLOCK || e == EINTR;
        memmove(v->queue, v->queue + n, v->qlen -= n);
    }
    return 1;
}

static int put(struct view *v, int cls, int code, int x, int y, int qual)
{
    if (v->qlen + 8 > v->qcap) {
        unsigned char *q = realloc(v->queue, v->qcap * 2 + 64);
        if (!q)
            return 0;
        v->queue = q;
        v->qcap = v->qcap * 2 + 64;
    }
    input_pack(v->queue + v->qlen, cls, code, x, y, qual);
    v->qlen += 8;
    return drain(v);
}

static void sendmsg_(void *ctx, int cls, int code, int x, int y, int qual) { put(ctx, cls, code, x, y, qual); }

/* Bez miesta v kruhu ping nejde: odpovede by sa priradili inym pingom. Zamok drzi aj pocas put(), ktory neceka:
   odpoved by inak mohla predbehnut zapis, zahodila by sa a ping by ostal navzdy bez nej. */
static void ping(struct view *v)
{
    SDL_LockMutex(v->lock);
    if (v->pcount < PINGS && put(v, 0, 0, 0, 0, 0)) {
        int at = (v->phead + v->pcount++) % PINGS;
        v->pings[at] = now(v);
        v->pingfed[at] = SDL_AtomicGet(&v->fed);
    }
    SDL_UnlockMutex(v->lock);
}

/* Od tohto stlacenia sa meria cas po zmenu obrazu. Ping za nim povie, kedy ho Amiga uz ma: zmena, ktora bola na
   ceste skor, sa tak nezarata. Cudziu zmenu po nom (hodiny) rozlisit nevie: preto ide do pasika najmensie
   z poslednych merani. */
static void press(struct view *v)
{
    SDL_LockMutex(v->lock);             /* vlakno siete prave moze merat predosle stlacenie */
    v->pressed = now(v);
    v->armed = 0;
    SDL_UnlockMutex(v->lock);
    ping(v);
}

/* Obrys na nove miesto (NULL = zmizne). */
static void show(struct view *v, const int *box)
{
    if (box ? v->marked && !memcmp(box, v->mark, sizeof v->mark) : !v->marked)
        return;
    v->marked = box != NULL;
    if (box)
        memcpy(v->mark, box, sizeof v->mark);
    v->redraw = 1;
}

/* Obrys tahaneho okna, inak kurzor Amigy za kurzorom okna. Pohyb ho posle hned, no najviac raz za MOVE_GAP; co
   sa nestihlo, dosle tik. */
static void follow(struct view *v, double t)
{
    int hit[10], n, box[8], out[4];
    SDL_LockMutex(v->lock);
    n = v->nhit;
    memcpy(hit, v->hit, sizeof hit);
    SDL_UnlockMutex(v->lock);
    n = layout_held(n ? hit : NULL, n, v->gx, v->gy, v->in.buttons, box);
    if (n)
        layout_outline(box, n, v->gx, v->gy, v->px, v->py, v->w, v->h, out);
    show(v, n ? out : NULL);
    if (!n && v->placed && (v->px != v->in.atx || v->py != v->in.aty) && t - v->moved >= MOVE_GAP &&
        (v->in.buttons || focused(v))) {        /* mys nad neaktivnym oknom Amigou nehybe */
        v->moved = t;
        input_point(&v->in, v->px, v->py);
    }
}

#ifdef __APPLE__
void mac_monitor(SDL_Window *win, int usable, SDL_Rect *r);     /* mac.m */
#endif

static SDL_Rect monitor(struct view *v, int usable)
{
    SDL_Rect r = { 0, 0, 1920, 1080 };
#ifdef __APPLE__
    mac_monitor(v->win, usable, &r);
#else
    int i = imax(SDL_GetWindowDisplayIndex(v->win), 0);
    if (usable)
        SDL_GetDisplayUsableBounds(i, &r);
    else
        SDL_GetDisplayBounds(i, &r);
#endif
    return r;
}

/* Kde v okne lezi pasik: pod obrazom, ked je tam miesto, inak cez spodok okna (obraz Amigy pod nim ukaze F12).
   Siroky je ako obraz, pri uzkom obraze aspon tolko, aby sa don zmestili tlacidla. */
static void strip(struct view *v, int *x, int *y, int *width)
{
    *width = imin(imax(v->sw, v->least), v->view[0]);
    *x = (v->view[0] - *width) / 2;
    *y = v->view[1] >= v->sh + v->bh ? v->off[1] + v->sh : v->view[1] - v->bh;
}

/* n bodov pri mierke 100 % v bodoch obrazovky */
static int px(struct view *v, double n) { return (int)(n * v->ui + 0.5); }

static void fill(struct view *v, int x, int y, int w, int h, uint32_t rgb)
{
    for (int r = imax(y, 0); r < imin(y + h, v->barhigh); r++)
        for (int c = imax(x, 0); c < imin(x + w, v->barwide); c++)
            v->barpix[r * v->barwide + c] = rgb;
}

/* Text do pasika na x, zvislo v strede; draw 0 = len zmeria. */
static int text(struct view *v, int x, const char *s, int colour, int bold, int draw)
{
    return text_draw(draw ? v->barpix : NULL, v->barwide, v->barhigh, x, (v->barhigh - text_height()) / 2, s, colour, bold);
}

/* Casti pasika od x za sebou, medzi nimi seda ciara: meno hodnoty biele, hodnota farbou casti a tucne; cast bez
   tabulatora (rada, hlasenie) cela farbou casti. Vrati, kde konci. */
static int values(struct view *v, const struct part *parts, int n, int x, int draw)
{
    for (int i = 0; i < n; i++) {
        char run[256], *seg = run, *tab;
        int one = !strchr(parts[i].text, '\t');
        snprintf(run, sizeof run, "%s", parts[i].text);
        if (i > 0)
            x += 2 * px(v, 14) + text(v, x + px(v, 14), "|", DIM, 0, draw);
        for (int j = 0;; j++) {
            int value = !one && j % 2 == 1;
            if ((tab = strchr(seg, '\t')))
                *tab = 0;
            x += text(v, x, seg, one || value ? parts[i].colour : PLAIN, value, draw);
            if (!tab)
                break;
            seg = tab + 1;
        }
    }
    return x;
}

/* i-ty text vpravo (poradie ako role v report()): meno klavesu zelene a tucne a za nim, co robi; ciara seda;
   tlacidlo zvacsenia, cierne na bielom, ked plati. Vrati sirku. */
static int right(struct view *v, int i, int x, int lit, int full, int draw)
{
    static const char *const name[10] = { FULLKEY, "|", "F12", "|", "CTRL+F12", "|", "1X", "2X", "3X", "MAX" };
    const char *does = i == 0 ? (full ? " WINDOW" : " FULL SCREEN") : i == 2 ? " HIDE BAR" : i == 4 ? " QUIT" : "";
    int line = i < 6 && i % 2, key = i < 6 && !line;
    int w = text(v, x, name[i], line ? DIM : key ? GOOD : lit ? 0 : PLAIN, key, draw);
    return w + text(v, x + w, does, PLAIN, 0, draw);
}

/* Najuzsi pasik, do ktoreho sa zmestia hodnoty bez rady, 1X az MAX a texty klavesov (dlhsi text celej
   obrazovky). Stream je bez rady az do 1199 kB/s, pri ostatnych hodnotach pride rada skor, nez maju styri cislice. */
static int least(struct view *v)
{
    struct part parts[6];
    layout_status(999, 1199, 999, 0, parts);    /* rady za cervenymi hodnotami vynecha prave n = 3 */
    int w = values(v, parts, 3, px(v, 6), 0) + px(v, 6);
    for (int i = 9; i >= 0; i--)
        w += px(v, 12) + right(v, i, 0, 0, 0, 0);
    return w;
}

/* Nakresli pasik: cierny podklad, vlavo hodnoty (values). Ked sa texty vlavo (rada, hlasenie o konci) s pravymi
   nezmestia, vpravo ostanu len zvacsenia: texty klavesov su len pomocka. Vpravo su klavesy okna a na samom konci
   tlacidla zvacsenia, aby sa nehybali, ked texty klavesov zmiznu (len tie, ktore sa na monitor zmestia; biele je
   to, ktore plati, a s nim MAX, ked je to to iste); klika sa na zvacsenia a na texty F11 a F12 (spot = kde lezia;
   koniec na klik nie je, omylom by okno zavrel). */
static void report(struct view *v)
{
    static const int role[10] = { 4, -1, 5, -1, 6, -1, 1, 2, 3, 0 };   /* klavesy okna 4 az 6, zvacsenie 1 az 3, 0 = MAX */
    /* okno moze byt uz na inom monitore; zvacsenie, ktore plati, v pasiku ostava, aj ked je na ten monitor privelke */
    SDL_Rect m = monitor(v, 0);
    int most = imax(v->zoom, layout_zoom(0, v->sw / v->zoom, v->sh / v->zoom, (int)(m.w * v->scale), (int)(m.h * v->scale)));
    int x0, y0, width, x, need = 0, from = most > 1 ? 9 : 4, to = 0, gap = px(v, 12), pad = px(v, 6);

    strip(v, &x0, &y0, &width);
    if (width <= 0)
        return;
    if (width > v->barwide || v->bh != v->barhigh) {
        int wide = imax(width, v->barwide);
        uint32_t *pix = malloc((size_t)wide * v->bh * 4);
        SDL_Texture *t = pix ? SDL_CreateTexture(v->ren, SDL_PIXELFORMAT_RGB888, SDL_TEXTUREACCESS_STREAMING, wide, v->bh) : NULL;
        if (!t) {
            free(pix);
            return;
        }
        free(v->barpix);
        SDL_DestroyTexture(v->bartex);
        v->barpix = pix;
        v->bartex = t;
        v->barwide = wide;
        v->barhigh = v->bh;
    }
    memset(v->barpix, 0, (size_t)v->barwide * v->barhigh * 4);
    x = values(v, v->parts, v->nparts, pad, 1);
    for (int i = from; i >= to; i--)
        if (role[i] <= most || role[i] > 3)     /* nasobok, ktory sa na monitor nezmesti, v pasiku nie je */
            need += gap + right(v, i, 0, 0, v->full, 0);
    if (x + pad > width - need)
        to = 6;                                 /* len zvacsenia (pri jedinom nasobku nic) */
    x = width;
    memset(v->spot, 0, sizeof v->spot);
    for (int i = from; i >= to; i--) {          /* od praveho konca; co sa nezmesti, konci pred nimi */
        int r = role[i];
        if (r > most && r < 4)
            continue;
        int lit = r >= 0 && r < 4 && (r == 0 ? v->zoom == most : r == v->zoom), wide = right(v, i, 0, 0, v->full, 0);
        x -= gap + wide;
        fill(v, x - pad, 0, wide + gap + pad, v->bh, 0);
        if (lit)
            fill(v, x + px(v, 2), px(v, 3), wide + px(v, 8), v->bh - 2 * px(v, 3), 0xFFFFFF);
        right(v, i, x + pad, lit, v->full, 1);
        if (r >= 0 && r <= 5) {                 /* klik: zvacsenie, cela obrazovka, skryt pasik */
            v->spot[r * 2] = x;
            v->spot[r * 2 + 1] = x + gap + wide;
        }
    }
    SDL_Rect all = { 0, 0, width, v->bh };
    SDL_UpdateTexture(v->bartex, &all, v->barpix, v->barwide * 4);
    v->redraw = 1;
}

/* Obraz v okne na miesto: mensi do stredu, vacsi ostava posunuty, kam ho pouzivatel dostal. */
static void centre(struct view *v)
{
    v->off[0] = layout_fit(v->off[0], v->view[0], v->sw);
    v->off[1] = layout_fit(v->off[1], v->view[1], v->view[1] >= v->sh + v->bh ? v->sh + v->bh : v->sh);
}

/* Velkost vnutra okna v bodoch renderera a pomer k bodom okna; pri inej mierke pismo, najuzsi pasik a nova velkost okna.
   obmedzenie: na Retine da SDL2 mys v celych bodoch okna a pri 1X trafi len kazdy druhy bod Amigy; SDL3 ma mys
   v desatinnych bodoch, ked to bude vadit. */
static void measure(struct view *v)
{
    int ww, wh;
    SDL_GetWindowSize(v->win, &ww, &wh);
    SDL_GetRendererOutputSize(v->ren, &v->view[0], &v->view[1]);
    v->scale = ww > 0 ? (double)v->view[0] / ww : 1;
    double ui = view_ui(v->win, v->scale);
    if (fabs(ui - v->ui) > 0.01) {              /* mensi rozdiel je len zaokruhlena velkost okna */
        v->ui = ui;
        v->bh = px(v, BAR);
        text_font(px(v, 12));
        v->least = least(v);
#ifdef __linux__    /* Wayland okno umiestni sam: zmensene by sa mohlo vratit na predosly monitor, tam narast a tak dookola */
        if (v->view[0] < v->sw || v->view[1] < v->sh + v->bh)
#endif
            v->late = 1;                        /* okno na velkost obrazu a pasika na tomto monitore */
    }
}

double view_ui(SDL_Window *win, double scale)
{
#ifdef _WIN32
    float dpi;
    if (SDL_GetDisplayDPI(SDL_GetWindowDisplayIndex(win), &dpi, NULL, NULL) == 0 && dpi > 0)
        return dpi / 96;
#else
    (void)win;
#endif
    return scale > 0 ? scale : 1;
}

void view_icon(SDL_Window *win)
{
#ifdef REMOTEKIT_ICON
    SDL_Surface *s = SDL_LoadBMP_RW(SDL_RWFromConstMem(icon_bmp, sizeof icon_bmp), 1);
    if (s) {
        SDL_SetWindowIcon(win, s);
        SDL_FreeSurface(s);
    }
#else
    (void)win;
#endif
}

/* Okno na velkost obrazu s pasikom (skryty pasik: len obrazu) a na miesto left, top; najviac pracovna plocha
   monitora a cele v nej. 0, ked sa do nej obraz nezmesti cely. */
static int restore(struct view *v, int left, int top)
{
    SDL_Rect a = monitor(v, 1);
    int t = 0, l = 0, b = 0, r = 0;
    /* X11: ram noveho okna aj okna po celej obrazovke ohlasi spravca okien az o chvilu; bez neho by okno preslo
       o listu cez spodok obrazovky. Kde SDL ram nepozna, vrati chybu a necaka sa; spravca bez ramov stoji 200 ms. */
    for (int i = 0; i < 20 && SDL_GetWindowBordersSize(v->win, &t, &l, &b, &r) == 0 && !t; i++) {
        SDL_Delay(10);
        SDL_PumpEvents();
    }
    int cw = (int)ceil((v->bar ? imax(v->sw, v->least) : v->sw) / v->scale);
    int ch = (int)ceil((v->sh + (v->bar ? v->bh : 0)) / v->scale);
    int aw = a.w - l - r, ah = a.h - t - b;
    SDL_SetWindowSize(v->win, imin(cw, aw), imin(ch, ah));
    SDL_SetWindowPosition(v->win, imax(imin(left, a.x + l + aw - imin(cw, aw)), a.x + l),
                          imax(imin(top, a.y + t + ah - imin(ch, ah)), a.y + t));
    return cw <= aw && ch <= ah;
}

/* Cela obrazovka a spat. Kde v okne lezi obraz, urci udalost o novej velkosti.
   obmedzenie: SDL pri prepnuti prenesie kurzor na to iste miesto v okne; vratit ho by Amige poslalo dve polohy,
   ked to bude vadit. */
static void screen(struct view *v)
{
    if (v->full) {
        SDL_SetWindowFullscreen(v->win, 0);
        restore(v, v->homex, v->homey);         /* velkost podla obrazu, aky je teraz */
    } else {
        SDL_GetWindowPosition(v->win, &v->homex, &v->homey);
        SDL_SetWindowFullscreen(v->win, SDL_WINDOW_FULLSCREEN_DESKTOP);
    }
    v->full = !v->full;
    measure(v);
    centre(v);
    report(v);
}

/* Po zmene obrazovky alebo zvacsenia: kolkokrat sa kresli bod Amigy, okno na velkost obrazu a obraz v nom na
   miesto. Obraz, ktory sa s listou a pasikom na monitor nezmesti, ide na celu obrazovku. */
static void arrange(struct view *v)
{
    SDL_Rect m = monitor(v, 0);
    int bx, by, mw = (int)(m.w * v->scale), mh = (int)(m.h * v->scale), x, y;
    layout_shape(v->shown.ax, v->shown.ay, &bx, &by);
    v->zoom = layout_zoom(pick, v->w * bx, v->h * by, mw, mh);
    v->zx = bx * v->zoom;
    v->zy = by * v->zoom;
    v->sw = v->w * v->zx;
    v->sh = v->h * v->zy;
    v->late = !v->full && (SDL_GetWindowFlags(v->win) & SDL_WINDOW_MINIMIZED);  /* velkost dostane, ked sa vrati */
    SDL_GetWindowPosition(v->win, &x, &y);
    if (!v->full && !v->late && !restore(v, x, y))
        screen(v);
    measure(v);
    centre(v);
    report(v);
}

/* Z tejto obrazovky vie appka zlozit obraz a karta PC ho vezme do jednej textury. */
static int seen(struct view *v)
{
    const struct display *d = &v->shown;
    SDL_RendererInfo card = { 0 };
    SDL_GetRendererInfo(v->ren, &card);         /* najvacsia textura, 0 = bez hranice */
    return display_readable(d) && d->w > 0 && d->h > 0 &&
           (!card.max_texture_width || (d->w <= card.max_texture_width && d->h <= card.max_texture_height));
}

/* Pasik pri obrazovke, z ktorej obraz zlozit nevie (HAM, neznamy format, ziadna obrazovka, privelka na kartu PC, Amiga na
   jej citanie nema pamat): aspon povie, co na Amige je. Mys a klavesnica idu dalej. */
static void blind(struct view *v)
{
    char title[33];
    int i;
    for (i = 0; v->shown.title[i]; i++) {       /* velke pismena v Latin-1 */
        unsigned char c = v->shown.title[i];
        title[i] = (char)((c >= 'a' && c <= 'z') || (c >= 0xE0 && c != 0xF7 && c != 0xFF) ? c - 32 : c);
    }
    title[i] = 0;
    snprintf(v->parts[0].text, sizeof v->parts[0].text, "%s%s%s%s", i ? "AMIGA SHOWS \"" : "", title, i ? "\": " : "",
             v->shown.flags & 1 ? "NOT ENOUGH FREE MEMORY ON THE AMIGA TO SHOW THIS SCREEN" : "THIS SCREEN TYPE IS NOT SUPPORTED");
    v->parts[0].colour = WARN;
    v->nparts = 1;
}

/* Obraz pre obrazovku d: nova pamat, cierna, kym nepridu jej body; texturu z nej spravi render(). Vlakno siete
   medzitym stoji v swap(). 0 = pamat nie je a okno ostava pri starej obrazovke. */
static int adopt(struct view *v, const struct display *d)
{
    int none = !d->w || !d->h, w = none ? 640 : d->w, h = none ? 400 : d->h;   /* ziadna obrazovka: prazdne miesto */
    uint32_t *f = calloc((size_t)w * h + 1, 4);
    if (!f)
        return 0;
    int was = v->frame && seen(v);              /* pasik ukazoval hodnoty, nie hlasenie blind() */
    free(v->frame);
    SDL_DestroyTexture(v->tex);
    v->frame = f;
    v->tex = NULL;
    v->shown = *d;
    v->w = w;
    v->h = h;
    v->px = imin(v->px, w - 1);
    v->py = imin(v->py, h - 1);
    v->marked = 0;                              /* tahane okno patrilo starej obrazovke */
    SDL_LockMutex(v->lock);
    v->nhit = 0;
    v->dirty = 0;                               /* obdlznik starej obrazovky */
    SDL_UnlockMutex(v->lock);
    if (!seen(v)) {
        v->bar = 1;                             /* bez pasika by bolo vidiet len cierne okno */
        blind(v);
    } else if (!was)
        v->nparts = 0;
    return 1;
}

/* Okno: obraz Amigy zvacseny na cele nasobky, obrys tahaneho okna (ram 2 body, farby obrazu pod nim naopak,
   ked to renderer vie, inak biely) a pasik. */
static void render(struct view *v)
{
    SDL_Rect r;
    int d;
    SDL_LockMutex(v->lock);
    d = v->dirty;
    r = v->dr;
    v->dirty = v->posted = 0;
    SDL_UnlockMutex(v->lock);
    if (!d && !v->redraw)
        return;
    /* textura novej obrazovky: ked ju Windows pri zamknutom PC nevytvori, skusi sa pri dalsom kresleni */
    if (!v->tex && (v->tex = SDL_CreateTexture(v->ren, SDL_PIXELFORMAT_RGB888, SDL_TEXTUREACCESS_STREAMING, v->w, v->h))) {
        d = 1;
        r = (SDL_Rect){ 0, 0, v->w, v->h };
    }
    if (d)
        SDL_UpdateTexture(v->tex, &r, v->frame + (long long)r.y * v->w + r.x, v->w * 4);
    SDL_SetRenderDrawColor(v->ren, 0, 0, 0, 255);
    SDL_RenderClear(v->ren);
    SDL_Rect dst = { v->off[0], v->off[1], v->sw, v->sh };
    SDL_RenderCopy(v->ren, v->tex, NULL, &dst);
    if (v->marked) {
        int left = v->mark[0] * v->zx + v->off[0], top = v->mark[1] * v->zy + v->off[1];
        int bw = v->mark[2] * v->zx, bh = v->mark[3] * v->zy;
        SDL_Rect e[4] = { { left, top, bw, 2 }, { left, top + bh - 2, bw, 2 }, { left, top + 2, 2, bh - 4 },
                          { left + bw - 2, top + 2, 2, bh - 4 } };
        SDL_SetRenderDrawColor(v->ren, 255, 255, 255, 255);
        if (SDL_SetRenderDrawBlendMode(v->ren, v->invert) != 0)
            SDL_SetRenderDrawBlendMode(v->ren, SDL_BLENDMODE_NONE);
        SDL_RenderFillRects(v->ren, e, 4);
        SDL_SetRenderDrawBlendMode(v->ren, SDL_BLENDMODE_NONE);
    }
    if (v->bar && v->bartex) {
        int x, y, width;
        strip(v, &x, &y, &width);
        SDL_Rect s = { 0, 0, width, v->bh }, t = { x, y, width, v->bh };
        SDL_RenderCopy(v->ren, v->bartex, &s, &t);
    }
    SDL_RenderPresent(v->ren);
    v->redraw = 0;
}

/* Pasik skryt alebo ukazat (F12, skryt aj klikom na jeho text). Okno sa zmensi o pasik alebo zvacsi: cierny pas
   by neostal ani pri uzkom obraze. Zmensene okno dostane velkost, az ked sa vrati (late). */
static void hide(struct view *v)
{
    int x, y;
    v->bar = !v->bar;
    if (!v->full && (SDL_GetWindowFlags(v->win) & SDL_WINDOW_MINIMIZED))
        v->late = 1;
    else if (!v->full) {
        SDL_GetWindowPosition(v->win, &x, &y);
        restore(v, x, y);
    }
    report(v);
}

static void tick(struct view *v)
{
    int mx, my;
    /* az po pusteni tlacidla: na Macu pouzivatel okno mozno este taha na iny monitor */
    if (v->late && !(SDL_GetWindowFlags(v->win) & SDL_WINDOW_MINIMIZED) && !SDL_GetGlobalMouseState(NULL, NULL))
        arrange(v);
    if ((v->view[0] < v->sw || v->view[1] < v->sh) && SDL_GetMouseFocus() == v->win && focused(v)) {
        SDL_GetMouseState(&mx, &my);            /* obraz sa nezmesti: kurzor pri okraji okna posuva vyrez */
        mx = (int)(mx * v->scale);
        my = (int)(my * v->scale);
        int ox = layout_slide(v->off[0], mx, v->view[0], v->sw), oy = layout_slide(v->off[1], my, v->view[1], v->sh);
        if (mx >= 0 && mx < v->view[0] && my >= 0 && my < v->view[1] && (ox != v->off[0] || oy != v->off[1])) {
            v->off[0] = ox;                     /* pod kurzorom je teraz iny bod Amigy */
            v->off[1] = oy;
            v->px = imin(imax((mx - ox) / v->zx, 0), v->w - 1);
            v->py = imin(imax((my - oy) / v->zy, 0), v->h - 1);
            v->placed = 1;
            v->redraw = 1;
        }
    }
    double t = now(v), took = t - v->asked;
    if (took >= 1) {
        v->asked = t;
        v->redraw = 1;                          /* aj po konci spojenia: co sa kreslilo pri zamknutom PC, Windows zahodil */
    }
    if (SDL_AtomicGet(&v->ended))
        return;
    if (v->qlen > 0)
        drain(v);
    follow(v, t);
    if (took >= 1) {
        double first = -1, late = 0, lag, rtt;
        int size = SDL_AtomicSet(&v->bytes, 0), got = SDL_AtomicGet(&v->fed), m = (int)t / 60, sec = (int)t % 60;
        char title[300], at[16];
        SDL_LockMutex(v->lock);
        if (v->pcount > 0)
            first = v->pings[v->phead];
        lag = v->lag;
        rtt = v->rtt;
        SDL_UnlockMutex(v->lock);
        if (first >= 0 && t - first > 1 && got == v->fedseen)   /* obraz este ide: Amiga ping precita az po prechode */
            late = (t - first) * 1000;
        if (first < 0 && SDL_AtomicGet(&v->passes) > 0)  /* dalsi ping az po odpovedi; nie pocas prveho obrazu */
            ping(v);
        if (seen(v))
            v->nparts = layout_status(lag, size / took / 1000, rtt, late, v->parts);
        else
            blind(v);
        report(v);
        v->fedseen = got;
        if (m >= 60)
            snprintf(at, sizeof at, "%d:%02d:%02d", m / 60, m % 60, sec);
        else
            snprintf(at, sizeof at, "%d:%02d", m, sec);
        snprintf(title, sizeof title, NAME GAP "Connected to %s for %s" GAP "%dx%d", v->host, at, v->shown.w, v->shown.h);
        SDL_SetWindowTitle(v->win, title);
    }
}

/* Mys: poloha cx, cy v bodoch renderera, button 0 lave, 1 prave, 2 stredne, -1 = len pohyb. */
static void mouse(struct view *v, int cx, int cy, int button, int down)
{
    int bx, by, bw, code = 0, bit = 0, box[8], n;
    strip(v, &bx, &by, &bw);
    int x = cx - v->off[0], y = cy - v->off[1];         /* v bodoch okna od rohu obrazu */
    if (button >= 0) {
        code = input_button[button][0];
        bit = input_button[button][1];
    }
    int onbar = v->bar && cx >= bx && cx - bx < bw && cy >= by && cy - by < v->bh;    /* na pasiku, nie na Amige */
    if (button == 0 && down && v->in.buttons == 0 && onbar) {
        int at = cx - bx;                       /* od laveho okraja pasika, ako spot */
        for (int i = 0; i < 6; i++)             /* klik na text v pasiku; jeho pustenie zahodi layout_stray() */
            if (at >= v->spot[i * 2] && at < v->spot[i * 2 + 1]) {
                if (i == 4)
                    screen(v);
                else if (i == 5)
                    hide(v);
                else {
                    pick = i;                   /* 0 = MAX */
                    arrange(v);
                }
                break;                          /* texty sa prave posunuli */
            }
        return;
    }
    if (layout_stray(!onbar && x >= 0 && x < v->sw && y >= 0 && y < v->sh, v->in.buttons, bit, code && !down))
        return;
    v->px = imin(imax(x / v->zx, 0), v->w - 1);
    v->py = imin(imax(y / v->zy, 0), v->h - 1);
    v->placed = 1;
    if (!code) {
        if (!SDL_AtomicGet(&v->ended))
            follow(v, now(v));
        return;
    }
    SDL_LockMutex(v->lock);                     /* tahanie obrysom: kurzor Amigy stoji, okno zmeni Amiga */
    n = layout_held(v->nhit ? v->hit : NULL, v->nhit, v->gx, v->gy, v->in.buttons, box);
    if (button == 0 && down) {
        v->gx = v->px;
        v->gy = v->py;
        v->nhit = 0;
    }
    SDL_UnlockMutex(v->lock);
    input_click(&v->in, code, bit, down, n ? v->in.atx : v->px, n ? v->in.aty : v->py);
    if (n && button == 0 && !down) {            /* lave tlacidlo pustilo listu alebo gadget velkosti: okno ako obrys */
        int i = n > 4 ? 2 : 0, to[4];           /* kod 0: lavy a horny okraj, kod 1: sirka a vyska */
        layout_outline(box, n, v->gx, v->gy, v->px, v->py, v->w, v->h, to);
        if (to[i] != box[i] || to[i + 1] != box[i + 1])
            put(v, IN_CHANGE, i / 2, to[i] & 0xFFFF, to[i + 1] & 0xFFFF, 0);
    }
    press(v);
    SDL_CaptureMouse(v->in.buttons ? SDL_TRUE : SDL_FALSE);     /* pustenie mimo okna musi prist sem */
}

/* Caps Lock na Amige podla systemu: prepnuty v inom okne; Mac hlasi stav klavesu, nie jeho stlacenie. */
static void caps(struct view *v)
{
    if (v->in.caps != (SDL_GetModState() & KMOD_CAPS ? 4 : 0))
        input_press(&v->in, 0x62, 1, 0, -1);
}

#ifdef _WIN32
static struct view *hooked;             /* okno, ktoremu hak posiela klavesy Win; jedno na proces */
static HHOOK hook;

/* Kym je okno vpredu, klavesy Win idu na Amigu ako klavesy Amiga a Windows ich nedostane. Lavy Ctrl, ktory
   Windows pridava k AltGr, zahodi uz SDL.
   obmedzenie: pri pusteni AltGr s drzanym lavym Ctrl SDL pusti aj Ctrl (falosne pustenie neodfiltruje) a Amiga ho
   ma potom pusteny; vlastne sledovanie v haku, ked to bude vadit. */
static LRESULT CALLBACK keyhook(int code, WPARAM wp, LPARAM lp)
{
    const KBDLLHOOKSTRUCT *k = (const KBDLLHOOKSTRUCT *)lp;
    struct view *v = hooked;
    /* stav klavesu Windows sa v haku este nezmenil: GetAsyncKeyState ukaze, ci Windows videl stlacenie */
    if (code >= 0 && (k->vkCode == VK_LWIN || k->vkCode == VK_RWIN) && v && GetForegroundWindow() == v->hwnd &&
        input_win(&v->in, (int)k->vkCode, (k->flags & LLKHF_UP) != 0, (GetAsyncKeyState((int)k->vkCode) & 0x8000) != 0))
        return 1;
    return CallNextHookEx(NULL, code, wp, lp);
}
#endif

/* Klavesy patria Amige: klavesy Win (na Macu Cmd) a skratky systemu idu na Amigu. Na Windows vlastny hak: SDL
   by zobralo aj Alt+Tab a z celej obrazovky by sa nedalo prepnut. Alt+F4 ide Amige, kym su klavesy jej. Na
   Macu oficialny SDL2.framework skratky systemu nezachyti: Cmd+Tab a Cmd+medzernik ostavaju macOS. */
static void grab(struct view *v, int on)
{
#ifdef _WIN32
    SDL_SetHint(SDL_HINT_WINDOWS_NO_CLOSE_ON_ALT_F4, on ? "1" : "0");
    if (on && !hook) {
        hooked = v;
        hook = SetWindowsHookExW(WH_KEYBOARD_LL, keyhook, GetModuleHandleW(NULL), 0);
    } else if (!on && hook) {
        UnhookWindowsHookEx(hook);
        hook = NULL;
        hooked = NULL;
    }
#else
    SDL_SetWindowKeyboardGrab(v->win, on ? SDL_TRUE : SDL_FALSE);
#endif
}

static void key(struct view *v, const SDL_KeyboardEvent *k)
{
    int up = k->type == SDL_KEYUP, sc = k->keysym.scancode;
#ifdef __APPLE__
    if (sc == SDL_SCANCODE_CAPSLOCK) {
        caps(v);
        return;
    }
    if (sc == SDL_SCANCODE_F && (k->keysym.mod & KMOD_CTRL) && (k->keysym.mod & KMOD_GUI)) {     /* ako F11 */
        if (!up && !k->repeat)
            screen(v);
        return;
    }
#endif
    if (sc == SDL_SCANCODE_F11 || sc == SDL_SCANCODE_F12) {     /* klavesy okna, Amiga ich nedostane */
        if (!up && !k->repeat) {
            if (sc == SDL_SCANCODE_F11)
                screen(v);
            else if (input_qualifiers(&v->in) & 8)
                v->quit = 1;
            else
                hide(v);
        }
    } else if (sc == SDL_SCANCODE_LGUI || sc == SDL_SCANCODE_RGUI) {
#ifndef _WIN32                                  /* na Windows ich vybavi hak; co pusti sem, patri systemu */
        input_win(&v->in, sc == SDL_SCANCODE_LGUI ? 0x5B : 0x5C, up, 0);
#endif
    } else if (sc > 0 && sc < SDL_NUM_SCANCODES && pc[sc] && input_scancode(&v->in, pc[sc], up, k->repeat))
        press(v);                               /* opakovanie meranie nespusta znova */
}

static void handle(struct view *v, const SDL_Event *e)
{
    if (e->type == SDL_QUIT)                    /* aj krizik okna */
        v->quit = 1;
    else if (e->type == SDL_WINDOWEVENT) {
        switch (e->window.event) {
        case SDL_WINDOWEVENT_DISPLAY_CHANGED:   /* iny monitor moze mat inu mierku pisma */
        case SDL_WINDOWEVENT_SIZE_CHANGED:      /* nova velkost vnutra okna urci, kde v nom lezi obraz */
            measure(v);
            centre(v);
            report(v);
            break;
        case SDL_WINDOWEVENT_RESTORED:
        case SDL_WINDOWEVENT_EXPOSED: v->redraw = 1; break;
        case SDL_WINDOWEVENT_FOCUS_LOST: input_release(&v->in); break;
        case SDL_WINDOWEVENT_FOCUS_GAINED: caps(v); break;
        }
    } else if (e->type == SDL_MOUSEMOTION)
        mouse(v, (int)(e->motion.x * v->scale), (int)(e->motion.y * v->scale), -1, 0);
    else if (e->type == SDL_MOUSEBUTTONDOWN || e->type == SDL_MOUSEBUTTONUP) {
        int b = e->button.button == SDL_BUTTON_LEFT ? 0 : e->button.button == SDL_BUTTON_RIGHT ? 1 :
                e->button.button == SDL_BUTTON_MIDDLE ? 2 : -1;
        if (b >= 0)
            mouse(v, (int)(e->button.x * v->scale), (int)(e->button.y * v->scale), b, e->type == SDL_MOUSEBUTTONDOWN);
    } else if (e->type == SDL_MOUSEWHEEL) {     /* konvencia NewMouse: koliesko ako klavesy 0x7A a 0x7B */
        int steps = e->wheel.y;                 /* ako ho dal system (natural scrolling uz obratene): ako ostatne appky */
        for (; steps != 0; steps -= steps > 0 ? 1 : -1) {
            int raw = steps > 0 ? 0x7A : 0x7B;
            if (v->placed && !v->in.buttons)    /* ako klik: tam, kde je kurzor, aj nad neaktivnym oknom */
                input_point(&v->in, v->px, v->py);
            input_press(&v->in, raw, 1, 0, -1);
            input_press(&v->in, raw, 0, 0, -1);
            press(v);
        }
    } else if (e->type == SDL_KEYDOWN || e->type == SDL_KEYUP)
        key(v, &e->key);
    else if (e->type == SDL_RENDER_TARGETS_RESET) {     /* Windows po odomknuti PC: textury su stare alebo cierne */
        SDL_DestroyTexture(v->tex);
        v->tex = NULL;                          /* znova z pamate ju spravi render(), pasik report() */
        report(v);
    } else if (e->type == v->event && e->user.code == EV_SCREEN) {
        v->adopt_ok = adopt(v, &v->next);
        if (v->adopt_ok)
            arrange(v);
        SDL_SemPost(v->adopted);
    } else if (e->type == v->event && e->user.code == EV_END) {     /* posledny obraz ostava, dovod do pasika */
        char title[300];
        show(v, NULL);                          /* tik uz nic nerobi: obrys rozrobeneho tahania by ostal */
        snprintf(v->parts[0].text, sizeof v->parts[0].text, "DISCONNECTED: %s. CLOSE THIS WINDOW AND START REMOTEKIT AGAIN", v->end);
        for (char *c = v->parts[0].text; *c; c++)
            *c = (char)(*c >= 'a' && *c <= 'z' ? *c - 32 : *c);
        v->parts[0].colour = BAD;
        v->nparts = 1;
        if (v->bar)
            report(v);
        else
            hide(v);                            /* dovod konca musi byt vidiet, aj ked bol pasik skryty */
        snprintf(title, sizeof title, NAME GAP "Disconnected from %s", v->host);
        SDL_SetWindowTitle(v->win, title);
        grab(v, 0);                             /* klavesy systemu (zavretie okna) idu zase systemu */
    }
}

#ifdef _WIN32
/* Kym pouzivatel drzi okno za listu alebo ma otvorenu jeho ponuku, Windows stoji vo vlastnej slucke a do slucky
   v open_() sa nevrati, SDL vtedy len hlasi EXPOSED: bez pingu by Amiga po 30 s spojenie ukoncila.
   obmedzenie: ina obrazovka Amigy a s nou aj ping pocka, kym pouzivatel okno pusti; prevziat ju tu, ked to bude
   vadit. */
static int SDLCALL alive(void *ctx, SDL_Event *e)
{
    if (e->type == SDL_WINDOWEVENT && e->window.event == SDL_WINDOWEVENT_EXPOSED) {
        tick(ctx);
        render(ctx);
    }
    return 0;
}
#endif

/* Vlakno siete: na Amige je vpredu ina obrazovka. Vrati pamat na jej obraz; vymeni ju vlakno okna. */
static uint32_t *swap(void *ctx, const struct display *d)
{
    struct view *v = ctx;
    v->next = *d;
    post(v, EV_SCREEN);
    SDL_SemWait(v->adopted);
    return v->adopt_ok ? v->frame : NULL;
}

static void rect(void *ctx, int x, int y, int w, int h)
{
    struct view *v = ctx;
    int wake;
    SDL_AtomicAdd(&v->fed, 1);
    /* zamok: nove stlacenie medzi citanim armed a pressed by dalo odozvu skoro 0 ms */
    SDL_LockMutex(v->lock);
    if (v->armed) {
        double took = now(v) - v->pressed;
        v->armed = 0;
        v->pressed = 0;
        if (took < 2) {                         /* neskorsia zmena uz nie je odpoved na stlacenie */
            v->lags[v->lagcount++ % 4] = took * 1000;
            v->lag = layout_lag(v->lags, v->lagcount);
        }
    }
    if (v->dirty) {                             /* obdlznik okolo starej aj novej zmeny */
        int x1 = imax(v->dr.x + v->dr.w, x + w), y1 = imax(v->dr.y + v->dr.h, y + h);
        v->dr.x = imin(v->dr.x, x);
        v->dr.y = imin(v->dr.y, y);
        v->dr.w = x1 - v->dr.x;
        v->dr.h = y1 - v->dr.y;
    } else
        v->dr = (SDL_Rect){ x, y, w, h };
    v->dirty = 1;
    wake = !v->posted;
    v->posted = 1;
    SDL_UnlockMutex(v->lock);
    if (wake)
        post(v, EV_DIRTY);
}

static void echo(void *ctx, int x, int y)
{
    struct view *v = ctx;
    (void)x, (void)y;
    SDL_LockMutex(v->lock);
    if (v->pcount > 0) {
        double sent = v->pings[v->phead];
        int fed = v->pingfed[v->phead];
        v->phead = (v->phead + 1) % PINGS;
        v->pcount--;
        if (fed == SDL_AtomicGet(&v->fed))      /* inak Amiga ping precitala az po prechode */
            v->rtt = (now(v) - sent) * 1000;
        if (sent >= v->pressed && v->pressed > 0)   /* ping isiel za stlacenim: co pride odteraz, je uz po nom */
            v->armed = 1;
    }
    SDL_UnlockMutex(v->lock);
}

static void bar(void *ctx, const int *hit, int n)
{
    struct view *v = ctx;
    SDL_LockMutex(v->lock);
    memcpy(v->hit, hit, n * sizeof *hit);
    v->nhit = n;
    SDL_UnlockMutex(v->lock);
}

static void pass(void *ctx, int tiles, int size)
{
    struct view *v = ctx;
    (void)tiles;
    SDL_AtomicAdd(&v->passes, 1);
    SDL_AtomicAdd(&v->bytes, size);
}

/* Skonci len koncom spojenia alebo chybou v datach; soket sa vtedy zavrie pre obe strany, inak by Amiga dalej
   posielala mrtvemu oknu a nove okno by sa nepripojilo. */
static int net(void *ctx)
{
    struct view *v = ctx;
    struct display d = v->first;
    struct wire_calls calls = { v, swap, rect, echo, bar, pass };
    char err[160];
    int r = wire_run(v->s, &d, v->frame, &calls, err, sizeof err);
    snprintf(v->end, sizeof v->end, "%s", r == WIRE_BAD ? err : "connection closed");
    shutdown(v->s, SHUT_RDWR);
    SDL_AtomicSet(&v->ended, 1);
    post(v, EV_END);
    return 0;
}

static int open_(struct view *v, char *err, int len)
{
    SDL_Thread *thread;
    v->win = SDL_CreateWindow(NAME, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 640, 400,
                              SDL_WINDOW_ALLOW_HIGHDPI | SDL_WINDOW_HIDDEN);
    if (v->win)
        view_icon(v->win);
    v->ren = v->win ? SDL_CreateRenderer(v->win, -1, 0) : NULL;   /* bez cakania na obnovu monitora: odozva */
    v->lock = SDL_CreateMutex();
    v->adopted = SDL_CreateSemaphore(0);
    v->event = SDL_RegisterEvents(1);
    v->invert = SDL_ComposeCustomBlendMode(SDL_BLENDFACTOR_ONE_MINUS_DST_COLOR, SDL_BLENDFACTOR_ZERO, SDL_BLENDOPERATION_ADD,
                                           SDL_BLENDFACTOR_ZERO, SDL_BLENDFACTOR_ONE, SDL_BLENDOPERATION_ADD);
    if (!v->ren || !v->lock || !v->adopted || v->event == (Uint32)-1) {
        snprintf(err, len, "cannot open the window: %s", SDL_GetError());
        return -1;
    }
#ifdef _WIN32
    SDL_SysWMinfo wm;
    SDL_VERSION(&wm.version);
    if (SDL_GetWindowWMInfo(v->win, &wm)) {
        /* Text listy cierny, aj ked je vpredu ine okno (Windows ho vtedy pise sivo); lista pod nim svetla, aj ked
           ma pouzivatel listy okien vo farbe zvyraznenia. Starsie Windows tieto atributy nepoznaju: lista ostane. */
        COLORREF light = 0xF3F3F3, black = 0;
        v->hwnd = wm.info.win.window;
        DwmSetWindowAttribute(v->hwnd, 35, &light, sizeof light);   /* DWMWA_CAPTION_COLOR */
        DwmSetWindowAttribute(v->hwnd, 36, &black, sizeof black);   /* DWMWA_TEXT_COLOR */
    }
#endif
    view_show(v->win);                          /* az teraz: pre OpenGL SDL okno zrusi a vytvori znova, bliklo by */
    v->in.caps = SDL_GetModState() & KMOD_CAPS ? 4 : 0;     /* Caps Lock uz svieti: Amiga ho dostane v kvalifikatoroch */
    v->bar = 1;
    v->rtt = v->lag = -1;
    measure(v);
    if (!adopt(v, &v->first)) {
        snprintf(err, len, "cannot create the picture in memory");
        return -1;
    }
    arrange(v);
    thread = SDL_CreateThread(net, "net", v);
    if (!thread) {
        snprintf(err, len, "cannot start: %s", SDL_GetError());
        return -1;
    }
    grab(v, 1);
#ifdef _WIN32
    SDL_AddEventWatch(alive, v);
#endif
    while (!v->quit) {
        SDL_Event e;
        int got = SDL_WaitEventTimeout(&e, MOVE_MS);
        for (; got; got = SDL_PollEvent(&e))
            handle(v, &e);
        tick(v);
        render(v);
    }
#ifdef _WIN32
    SDL_DelEventWatch(alive, v);
#endif
    grab(v, 0);
    input_release(&v->in);
    drain(v);
    shutdown(v->s, SHUT_RDWR);                  /* vlakno siete skonci; ak caka na novu obrazovku, dostane NULL */
#ifdef _WIN32
    CancelIoEx((HANDLE)(INT_PTR)v->s, NULL);    /* Winsock pri shutdown() necha recv() vo vlakne siete cakat dalej */
#endif
    v->adopt_ok = 0;
    SDL_SemPost(v->adopted);
    SDL_WaitThread(thread, NULL);
    return 0;
}

int view_run(int s, const struct display *first, const char *host, char *err, int len)
{
    struct view *v = calloc(1, sizeof *v);
    if (!v)
        return snprintf(err, len, "no memory"), -1;
    v->s = s;
    v->first = *first;
    v->host = host;
    v->t0 = SDL_GetPerformanceCounter();
    input_init(&v->in, sendmsg_, v);
    int r = open_(v, err, len);
    if (v->lock)
        SDL_DestroyMutex(v->lock);
    if (v->adopted)
        SDL_DestroySemaphore(v->adopted);
    if (v->ren)
        SDL_DestroyRenderer(v->ren);            /* aj jeho textury */
    if (v->win)
        SDL_DestroyWindow(v->win);
    free(v->frame);
    free(v->barpix);
    free(v->queue);
    free(v);
    return r;
}
