/* RemoteKIT: obraz obrazovky Amigy, ktora je prave vpredu (RTG aj obrazovky cipov), po TCP pre okno na PC
 * a ovladanie mysou a klavesnicou z toho okna (AmigaOS 3.x, 68020+).
 *
 *   RemoteKIT [PORT n]     caka na jedno spojenie (predvoleny port 6910), po jeho konci skonci
 *   RemoteKIT LOOP         po kazdom spojeni caka na dalsie; tak sa spusta z S:User-Startup
 *                          (C:RemoteKIT >NIL: LOOP)
 *   RemoteKIT FROM a.b.c.d pripojit sa smie len z tejto adresy; na otazku po UDP neodpoveda
 *   RemoteKIT              ked uz bezi: ukonci beziacu kopiu (tak isto kazde spustenie, aj s PORT alebo LOOP);
 *                          kopiu s FROM ukonci len spustenie s FROM a naopak
 * Zo Shellu sa odpoji sam (Run netreba): Shell ide dalej, ked program pocuva, a vypise adresu a port,
 * ktore sa zadavaju v okne na PC.
 * Kym caka na spojenie (bez FROM), odpoveda na tom istom porte aj na otazku po UDP: na 4 bajty "PLK?" posle
 * "PLK!", sirku a vysku obrazovky vpredu (2x ULONG) a 32 bajtov mena stroja (struct found). Okno na PC tak
 * najde Amigy v sieti bez toho, aby sa na ne pripajalo.
 *
 * Protokol v4, big endian. Hlavicka (nebalena): "PLK4" a popis obrazovky, ktora je vpredu (struct
 * scrinfo). Za nou jeden prud deflate bez obalu (zlib, uroven 1) na cele spojenie; po kazdom
 * odoslanom kuse je Z_SYNC_FLUSH, PC teda hned rozbali vsetko, co prislo. V prude su spravy struct msg:
 *   obdlznik (w > 0), len pri 32-bitovej obrazovke BGRA alebo RGBA: x, y, w, h; za spravou n behov
 *     po 4 bajty, body v poradi riadkov. Beh = prve tri bajty bodu tak, ako lezia v pamati
 *     obrazovky, a stvrty bajt = dlzka - 1 (1 az 256 rovnakych bodov). Nevyuzity stvrty bajt bodu
 *     sa neprenasa.
 *   riadky (w = 0, h = 5), pri vsetkych ostatnych obrazovkach: x riadkov od riadku y tak, ako lezia
 *     v pamati. RTG: stride bajtov na riadok. Bitplany: za kazdy riadok vsetky roviny za sebou, kazda
 *     stride bajtov; body z nich sklada PC.
 *   paleta (w = 0, h = 6), pri bitplanoch a 8-bitovom RTG: n farieb od farby x, kazda ako 0x00RRGGBB
 *   nova obrazovka (w = 0, h = 4): za spravou struct scrinfo; co pride po nej, patri uz jej, a prvy
 *     prechod ju posle celu. Obrazovka, ktoru program citat nevie (HAM, ina hlbka), ma kind 0: klient
 *     ukaze jej nazov a ovladat ju moze dalej. Ked na jej citanie chyba pamat, ma navyse vo flags bit 0.
 *   koniec prechodu (w = 0, h = 0): x = pocet poslanych dlazdic alebo riadkov, y = ms prechodu, bez dat
 *   odpoved na ping (w = 0, h = 1): x, y = poloha kurzora na obrazovke, bez dat
 *   lista okna (w = 0, h = 2): lave tlacidlo islo dole na liste, za ktoru sa taha okno; x, y =
 *     poloha kurzora, n = 2 a za spravou 4 slova: lavy a horny okraj, sirka a vyska toho okna
 *   gadget velkosti (w = 0, h = 3): to iste pre gadget, ktorym sa meni velkost okna; n = 4 a za
 *     spravou 8 slov: k tym styrom este MinWidth, MinHeight, MaxWidth, MaxHeight okna
 * Od klienta idu nebalene spravy struct in: trieda udalosti input.device (IECLASS_RAWKEY,
 * IECLASS_RAWMOUSE, IECLASS_NEWPOINTERPOS), kod, x, y a kvalifikatory tak, ako ich ma dostat
 * Intuition; trieda 0 je ping, na ktory ide hned odpoved (okno z nej meria odozvu). Stav
 * klaves a tlacidiel drzi klient, tu sa udalost len odovzda input.device (post()); tlacidla
 * a klavesy, ktore klient drzal, ked spojenie skoncilo, sa pustia (letgo()).
 * IECLASS_NEWPOINTERPOS znamena kurzor na bod x, y a vykona sa skutocnym pohybom mysi (moveto()).
 * IECLASS_CHANGEWINDOW s kodom 0 znamena okno, ktoreho listu klient prave pustil, na miesto x, y, s kodom 1
 * okno, ktoreho gadget velkosti pustil, na sirku x a vysku y (drop()): okno na PC pocas tahania kresli len
 * obrys a okno Amigy sa zmeni raz, az na konci.
 * Prvy prechod posle vsetky dlazdice cele, dalsie zo zmenenej dlazdice len pas od prveho
 * po posledny zmeneny riadok. Koniec prechodu ide po kazdom prechode so zmenou a bez zmeny raz
 * za sekundu: PC podla neho vie, ze Amiga zije, a Amiga zisti, ze PC odisiel.
 * Na obrazovku ani na disk nic nezapisuje; do systemu posiela len udalosti klienta a na jeho
 * ziadost presunie okno, ktore klient drzal, alebo zmeni jeho velkost.
 *
 * Behy su lacne a obraz zmensia niekolkonasobne; deflate nad nimi zmensi hlavne text. Procesor
 * deflate neusetri (co uberie ovladacu Wi-Fi, to vezme balenie), zisk je menej dat na linke.
 * obmedzenie: TCP, strateny paket stoji dlhu pauzu; vlastne UDP, ked pauzy budu vadit pri
 *   ovladani.
 * Obrazovka sa cita pod LockIBase: program, ktory ju chce zavriet, dovtedy pocka. Ktora je vpredu, sa
 * pozera pri kazdom prechode (describe()); nova ide klientovi, az ked je vpredu FRONT_MS.
 * obmedzenie: obrazovky HAM a dual playfield nie (HAM sa ohlasi ako necitatelna, dual playfield ma zle
 *   farby); obraz programov, ktore ho stavaju mimo Intuition, sa odtialto neda zistit.
 * obmedzenie: riadky idu cele a nebalene (zmensi ich len deflate); pre 16-bitove RTG behy ako pri
 *   32 bitoch, ked bude pomale.
 * obmedzenie: jeden klient a bez obrazu kurzora (je to sprite mimo pamate obrazovky): okno na
 *   PC ukazuje na tom mieste vlastny kurzor; tvar kurzora Amigy posielat, ked bude chybat.
 * obmedzenie: klienta bez FROM nikto neoveruje: kto sa v sieti pripoji prvy, vidi obrazovku a ovlada
 *   mys a klavesnicu; heslo, ked program pobezi inde nez v domacej sieti.
 * Spravy klienta sa citaju medzi prechodmi a pred kazdym zmenenym pasom: klaves, tlacidlo ani ping necaka
 *   na koniec dlheho prechodu.
 * Klient, ktory zmizne bez ukoncenia spojenia (PC zaspal, zmenil siet, vypadla Wi-Fi): spojenie skonci,
 *   ked send() SEND_SECS nepohne (SO_SNDTIMEO, len pri zmenach obrazovky), alebo ked klient, ktory uz
 *   poslal ping, QUIET_SECS mlci (okno posiela ping kazdu sekundu).
 * obmedzenie: pview.py ping neposiela, strazca ticha sa ho netyka: pri nehybnej obrazovke ho pusti az TCP Amigy.
 * obmedzenie: pasy jedneho prechodu su z roznych okamihov, pri pohybe (rolovanie) je obraz
 *   na PC chvilu poskladany z dvoch stavov a zrovna sa dalsim prechodom; riesit, ked
 *   to bude v okne na PC vadit.
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <exec/io.h>
#include <devices/timer.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <dos/dos.h>
#include <dos/rdargs.h>
#include <intuition/intuition.h>
#include <intuition/intuitionbase.h>
#include <intuition/screens.h>
#include <graphics/gfx.h>
#include <graphics/clip.h>
#include <graphics/layers.h>
#include <graphics/view.h>
#include <graphics/modeid.h>
#include <graphics/displayinfo.h>
#include <utility/tagitem.h>
#include <cybergraphx/cybergraphics.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <proto/layers.h>
#include <proto/timer.h>
#include <proto/cybergraphics.h>
#include <proto/bsdsocket.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <stdlib.h>
#include <string.h>
#include "zlib.h"

static const char ver[] __attribute__((used)) = "$VER: RemoteKIT 1.1 (23.12.2026)";

/* Vlastne bazy s hodnotou: libnix ich potom neotvara sam (jeho stub pre
 * cybergraphics ma zle meno kniznice). */
struct IntuitionBase *IntuitionBase = NULL;
struct GfxBase *GfxBase = NULL;
struct Library *LayersBase = NULL;
struct Library *CyberGfxBase = NULL;
struct Library *SocketBase = NULL;
struct Device *TimerBase = NULL;

/* libnix inak pri Ctrl-C ukonci program bez upratania; prerusenie tu ukonci
 * blokujuce volanie bsdsocket a program skonci beznou cestou. */
void __chkabort(void) { }

/* WaitSelect chce aspon 4000 bajtov zasobnika (autodoc Roadshow) a Shell dava 4096: odpojeny proces
 * dostane STACK (detach()), beh v popredi ho musi mat od Shellu. Prepinanie zasobnika z libnix
 * (__stkinit) tu byt nesmie: rodic odchadza do Shellu mimo ukoncovacieho zoznamu libnix a vratil by
 * sa s cudzim zasobnikom. */
#define STACK 16384
#define PORTNAME "RemoteKIT"    /* verejny port beziacej kopie: podla neho ju druhe spustenie najde */
extern void *__SaveSP;          /* libnix: zasobnik, s akym nas Shell zavolal */

#define TILE 64           /* strana dlazdice a riadkov na jeden zamok bitmapy; najviac 127: dlazdica, v ktorej je
                           * kazdy bod vlastny beh, sa musi zmestit do OUTSZ */
#define OUTSZ 65536       /* vystupny buffer: spravy sa zbieraju a idu jednym deflate a send() */
#define ZOUTSZ (OUTSZ + 1024)   /* zabaleny OUTSZ: nebalitelne data narastu len o par bajtov na blok */
/* Tempo v pokoji: pauza IDLE_MS po prechode bez zmeny, po SLOW_AFTER takych prechodoch za
 * sebou SLOW_MS; sprava od klienta vrati rychle tempo. Po klavese alebo tlacidle ide dalsi
 * prechod o KEY_MS: program, ktoremu patria, ma nizsiu prioritu a kresli, len ked RemoteKIT caka.
 * obmedzenie: KEY_MS je odhad: asi jeden krok casovaca WaitSelect; ladit podla casu
 *   od stlacenia po zmenu obrazu, ktory ukazuje okno na PC. */
#define IDLE_MS 60
#define SLOW_AFTER 16
#define SLOW_MS 200
#define KEY_MS 10
#define HOT 4             /* tolko prechodov po klavese, tlacidle alebo pohybe s drzanym tlacidlom caka len KEY_MS */
/* Obrazovka, ktora pride dopredu, sa zacne posielat az po FRONT_MS: pri prepnuti medzi dvoma inymi je chvilu
 * vpredu Workbench a jeho cely obraz by inak siel zbytocne a odpovede klientovi by cakali za nim. */
#define FRONT_MS 150
#define WAIT_SECS 120     /* ako dlho caka na spojenie (bez LOOP) */
/* Najviac tolko bajtov caka v TCP, kym ich klient potvrdi: odpoved na ping aj novy obraz idu az za nimi. TCP moze mat
 * zasobnik niekolkokrat vacsi a na pomalej Wi-Fi by v nom dlho cakal stary obraz. */
#define QUEUE 32768
#define SEND_SECS 20      /* send(), ktory tak dlho nepohne, ukonci spojenie: klient necita */
#define QUIET_SECS 30     /* klient, ktory uz poslal ping a tak dlho mlci, je prec; okno na PC caka rovnako dlho */
/* Pustenie tlacidla po tahani ide az o SETTLE tikov Delay() (1/50 s) neskor: plne tahanie okna (MCP)
 * bezi oneskorene a pustenie hned za poslednym pohybom zvysok zahodi.
 * Plati len po pohybe o viac nez NUDGE bodov od miesta stlacenia: klik s chvenim mysi sa neoneskori.
 * obmedzenie: caka sa vzdy cela pauza, aj ked kurzor pred pustenim stal; merat odstup, ked to bude vadit. */
#define SETTLE 8
#define NUDGE 2           /* rovnaky prah ako layout_held() v appke */

#define HOLD 16           /* riadkov bitplanov, ktore sa precitaju na jedno drzanie LockIBase (fetch()) */
#define RUNMAX 256        /* najdlhsi beh: dlzka - 1 sa musi zmestit do bajtu */
#define RGBMASK 0xFFFFFF00UL    /* tri bajty farby; stvrty (nevyuzity) nesie v behu dlzku */

struct msg { UWORD x, y; UBYTE w, h; UWORD n; };
struct in { UBYTE cls, code; WORD x, y; UWORD qual; };    /* sprava klienta */
#define KIND_NONE 0             /* obrazovka, ktoru program citat nevie */
#define KIND_CHUNKY 1           /* body v pamati za sebou (RTG) */
#define KIND_PLANAR 2           /* bitplany */
struct scrinfo {                /* popis obrazovky: v hlavicke spojenia a v sprave o novej obrazovke */
    UWORD w, h;                 /* body */
    UBYTE kind;
    UBYTE depth;                /* KIND_CHUNKY: bajtov na bod; KIND_PLANAR: pocet rovin */
    UBYTE fmt;                  /* KIND_CHUNKY: pixfmt CyberGraphX */
    UBYTE flags;                /* bit 0: obrazovku citat vie, ale nema na to pamat (kind je KIND_NONE) */
    UWORD stride;               /* bajtov riadku v sprave o riadkoch: KIND_CHUNKY cely riadok, KIND_PLANAR jedna rovina */
    UBYTE ax, ay;               /* tvar bodu: jeho sirka a vyska v tikoch DisplayInfo; RTG 1 a 1 */
    UBYTE title[32];            /* nazov obrazovky, doplneny nulami */
};
struct found { UBYTE magic[4]; ULONG w, h; UBYTE name[32]; };   /* odpoved na otazku po UDP */

static struct Task *shell;      /* Shell, ktory caka na odpojeny proces (detach()); NULL = beh v popredi */
static struct SignalSemaphore leaving;  /* drzi ho ten Shell, kym neodide z nasho kodu */
static LONG port;               /* argumenty cita rodic: odpojeny proces ich uz nema odkial */
static int loop;
static ULONG from;              /* FROM: jedina adresa, ktora sa smie pripojit; 0 = ktokolvek */
/* S FROM ina kopia nez samostatna: iny program ju smie spustit a zastavit popri pripadnej RemoteKIT LOOP */
static const char *name = PORTNAME;
static UBYTE told;              /* vysledok startu uz bol ohlaseny (greet()) */
static const char *why;         /* preco sa start nepodaril; NULL = pocuva */
static ULONG host;              /* adresa tohto stroja do hlasky o starte */

/* Hlasky priebehu len pri behu v popredi: odpojeny proces zdiela vystup Shellu, ktory ho spustil a ktoreho
 * okno sa medzitym mohlo zavriet. Cez dos Printf (konverzie s l, argumenty po 32 bitoch), nie cez stdio
 * z libnix: to by si odpojeny proces zdedil od rodica a pri konci by mu zatvaralo jeho subory. */
#define note(fmt, ...) do { if (!shell) Printf((CONST_STRPTR)(fmt), ##__VA_ARGS__); } while (0)

static struct timerequest treq;
static struct IOStdReq *inio;   /* input.device */
static struct Window *held;     /* okno, ktoreho listu alebo gadget velkosti drzi lave tlacidlo klienta (grab(), drop()) */
static LONG got;                /* co od zaciatku prechodu prislo: 1 = poloha kurzora, 2 = klaves alebo tlacidlo (await()) */
static UWORD down;              /* tlacidla mysi, ktore klient drzi (kvalifikatory jeho poslednej udalosti) */
static UBYTE keys[128];         /* klavesy, ktore klient drzi: 1 na mieste kodu */
static UBYTE dragged;           /* od stlacenia tlacidla sa kurzor s nim pohol o viac nez NUDGE: pustenie pocka SETTLE */
static WORD at[2];              /* kurzor pri poslednom stlaceni tlacidla */
static struct in inbuf[64];     /* spravy klienta; inhave bajtov z nich este nie je cela sprava */
static ULONG inhave;
static ULONG heard;             /* ticks(), ked klient naposledy nieco poslal */
static UBYTE spoke;             /* klient uz poslal ping: je to okno a ozyva sa kazdu sekundu (pview.py nie) */
static LONG ka[2], kb[2];       /* moveto(): body * 256 = ka * jednotky - kb; ka[0] = 0 = este nezmerane */
static struct Screen *measured; /* obrazovka, na ktorej to moveto() zmeralo: ina ma ine body */
static struct scrinfo si;       /* obrazovka, ktoru klient prave ma (describe()) */
static struct Screen *scr;      /* ta ista v systeme; citat z nej len pod LockIBase a po stays() */
static struct BitMap *bm;
/* ako vyzerala, ked ju describe() popisal; modes = bity HAM a EHB z ViewPort.Modes */
static struct { WORD w, h; UWORD bpr, rows, modes; UBYTE depth; } seen;
static ULONG modulo;            /* bajtov medzi riadkami v jej pamati */
static ULONG rowsize;           /* bajtov riadku v tieni, v pase a v sprave o riadkoch */
static UBYTE ehb;               /* Extra Half-Brite: farby 32 az 63 su polovicne farby 0 az 31 */
static UBYTE *shadow;           /* co z obrazovky klient uz ma: si.h riadkov po rowsize */
static UBYTE *strip, *stripmem; /* pas TILE riadkov na adrese delitelnej 4096 a blok, v ktorom lezi */
static ULONG pal[256], npal;    /* paleta, ktoru klient uz ma */
static UBYTE *out;        /* OUTSZ bajtov */
static ULONG used;        /* kolko z out caka na odoslanie; vzdy nasobok 4 */
static UBYTE *zout;       /* ZOUTSZ bajtov: zabaleny out */
static z_stream z;        /* prud deflate tohto spojenia */
static int zbad;          /* deflate zlyhal: chyba programu, nie odchod klienta */

static ULONG ticks(void)
{
    struct EClockVal ev;
    ReadEClock(&ev);
    return ev.ev_lo;      /* rozdiel dvoch hodnot plati do ~100 minut */
}

static ULONG efreq(void)
{
    struct EClockVal ev;
    return ReadEClock(&ev);
}

static int sendall(LONG s, const UBYTE *p, ULONG n)
{
    while (n) {
        LONG r = send(s, (APTR)p, n, 0);
        if (r <= 0)
            return 0;
        p += r;
        n -= r;
    }
    return 1;
}

/* Zabali out do zout a posle. 0, ked sa nepodarilo odoslat alebo zabalit. */
static int flush(LONG c)
{
    z.next_in = out;
    z.avail_in = used;
    z.next_out = zout;
    z.avail_out = ZOUTSZ;
    used = 0;
    /* volne miesto vo vystupe znamena, ze vstup je zabaleny cely aj so zarovnanim prudu */
    if (deflate(&z, Z_SYNC_FLUSH) != Z_OK || !z.avail_out) {
        note("deflate failed\n");
        zbad = 1;
        return 0;
    }
    return sendall(c, zout, ZOUTSZ - z.avail_out);
}

/* Miesto v out na spravu s n bajtmi dat. NULL, ked sa plny buffer nepodarilo odoslat. */
static struct msg *room(LONG c, ULONG n)
{
    if (used + sizeof(struct msg) + n > OUTSZ && !flush(c))
        return NULL;
    return (struct msg *)(out + used);
}

/* Hlavicka spravy bez obdlznika (w = 0) druhu h do out a miesto na size bajtov jej dat, ktore doplni volajuci.
 * NULL, ked sa plny buffer nepodarilo odoslat. */
static struct msg *put(LONG c, UWORD x, UWORD y, UBYTE h, ULONG size)
{
    struct msg *m = room(c, size);

    if (m) {
        m->x = x;
        m->y = y;
        m->w = 0;
        m->h = h;
        m->n = size / 4;
        used += sizeof(*m) + size;
    }
    return m;
}

/* Udalost do input.device. Vrati sa, az ked presla cez Intuition: poloha kurzora potom plati.
 * Tlacidla mysi idu cez IND_ADDEVENT (V47): len z nej si input.device vedie stav tlacidiel, ktory vracia
 * PeekQualifier(). MagicMenu ho dava do IDCMP_MENUVERIFY a DOpus podla neho spozna prave tlacidlo; bez
 * neho sa nad listerom a ikonami ukaze MagicMenu.
 * obmedzenie: klavesy ostavaju na IND_WRITEEVENT (pri IND_ADDEVENT by ich input.device opakoval sam popri
 *   opakovani klienta), PeekQualifier() teda nevidi Shift ani Ctrl klienta; prejst, ked to bude chybat. */
static void post(struct InputEvent *ev)
{
    inio->io_Command = ev->ie_Class == IECLASS_RAWMOUSE && ev->ie_Code != IECODE_NOBUTTON &&
                       inio->io_Device->dd_Library.lib_Version >= 47 ? IND_ADDEVENT : IND_WRITEEVENT;
    inio->io_Data = ev;
    inio->io_Length = sizeof(*ev);
    DoIO((struct IORequest *)inio);
}

/* Udalost triedy cls do input.device (post()). */
static void event(UBYTE cls, UWORD code, UWORD qual, WORD x, WORD y)
{
    struct InputEvent ev;

    memset(&ev, 0, sizeof(ev));
    ev.ie_Class = cls;
    ev.ie_Code = code;
    ev.ie_Qualifier = qual;
    ev.ie_X = x;
    ev.ie_Y = y;
    post(&ev);
}

/* Skutocny pohyb mysi o dx, dy jednotiek (nie bodov: Intuition ich prepocita a zrychli). */
static void nudge(WORD dx, WORD dy, UWORD qual)
{
    event(IECLASS_RAWMOUSE, IECODE_NOBUTTON, qual | IEQUALIFIER_RELATIVEMOUSE, dx, dy);
}

/* Kurzor skokom presne na bod obrazovky. Programy, ktore sleduju pohyb mysi, skok nevidia. */
static void jump(struct Screen *scr, WORD x, WORD y, UWORD qual)
{
    struct IEPointerPixel pp;
    struct InputEvent ev;

    pp.iepp_Screen = scr;
    pp.iepp_Position.X = x;
    pp.iepp_Position.Y = y;
    memset(&ev, 0, sizeof(ev));
    ev.ie_Class = IECLASS_NEWPOINTERPOS;
    ev.ie_SubClass = IESUBCLASS_PIXEL;
    ev.ie_Qualifier = qual;
    ev.ie_EventAddress = &pp;
    post(&ev);
}

#define BUTTONS (IEQUALIFIER_LEFTBUTTON | IEQUALIFIER_RBUTTON | IEQUALIFIER_MIDBUTTON)

/* Kurzor na bod x, y obrazovky skutocnym pohybom mysi. Samotny skok ho polozi presne, ale
 * tahanie okien, MagicMenu, tlacidla AmiStartu a ponuky DOpusu reaguju len na pohyb mysi
 * (okno ide o tolko, o kolko pohol kurzorom pohyb; skoky sa nerataju). Intuition pohyb
 * prepocitava a zrychluje podla nastavenia Input, preto sa to pri prvom pohybe zmeria dvoma
 * pohybmi zo stredu obrazovky (body * 256 = ka * jednotky - kb) a dalej ide tolko jednotiek,
 * kolko da ziadany rozdiel. Trafi na 1 az 2 body. Bez drzaneho tlacidla sa kurzor dotiahne
 * skokom; s drzanym nie (skok by tahane okno odtrhol od kurzora), zvysok dozenie dalsi pohyb.
 * obmedzenie: kalibracia je jedna na obrazovku a spojenie; zmena nastavenia Input pocas neho sa
 *   prejavi nepresnym tahanim, kym sa klient nepripoji znova. */
static void moveto(struct Screen *scr, WORD x, WORD y, UWORD qual)
{
    LONG d[2], n, i;

    if (!ka[0] || measured != scr) {
        WORD cx = scr->Width / 2, cy = scr->Height / 2, p[2];

        measured = scr;
        jump(scr, cx, cy, 0);
        nudge(16, 16, 0);
        p[0] = scr->MouseX - cx;
        p[1] = scr->MouseY - cy;
        jump(scr, cx, cy, 0);
        nudge(48, 48, 0);
        d[0] = scr->MouseX - cx;
        d[1] = scr->MouseY - cy;
        for (i = 0; i < 2; i++) {
            ka[i] = (d[i] - p[i]) * 8;      /* * 256 / (48 - 16) */
            kb[i] = ka[i] * 16 - p[i] * 256;
            if (ka[i] <= 0) {               /* kurzor sa nepohol: 1 jednotka = 1 bod */
                ka[i] = 256;
                kb[i] = 0;
            }
        }
    }
    d[0] = x - scr->MouseX;
    d[1] = y - scr->MouseY;
    for (i = 0; i < 2; i++)
        if (d[i]) {
            n = ((d[i] < 0 ? -d[i] : d[i]) * 256 + kb[i] + ka[i] / 2) / ka[i];
            n = n < 1 ? 1 : n > 32767 ? 32767 : n;
            d[i] = d[i] < 0 ? -n : n;
        }
    if (d[0] || d[1])
        nudge(d[0], d[1], qual);
    if (!(qual & BUTTONS) && (scr->MouseX != x || scr->MouseY != y))
        jump(scr, x, y, qual);
}

/* win, ked je oknom obrazovky, inak NULL. Vola sa pod LockIBase: zoznam okien sa vtedy nemeni. */
static struct Window *known(struct Screen *scr, struct Window *win)
{
    struct Window *w;

    for (w = scr->FirstWindow; w && w != win; w = w->NextWindow)
        ;
    return w;
}

/* Lave tlacidlo klienta ide dole: ked je kurzor na liste, za ktoru sa taha okno, alebo na gadgete
 * velkosti, zapamata si to okno (held) a posle klientovi jeho polohu a velkost (pri gadgete velkosti
 * aj jeho medze). Klient potom namiesto pohybov kurzora kresli na PC obrys a pri pusteni ziada presun
 * alebo novu velkost okna (drop()). Hlada sa ako v MCP: vrstva pod kurzorom, jej okno a prvy gadget
 * v zozname, ktory bod obsahuje; ten musi byt lista alebo gadget velkosti (gadgety zatvarania, hlbky
 * a zoomu, ktore listu prekryvaju, lezia v zozname pred nou).
 * Zamky: IBase a potom zamok vrstiev obrazovky, ten len na pokus. Autodoc LockIBase zakazuje
 * cakat na vrstvy pod IBase aj naopak (uviaznutie); pokus neuviazne, a ked vrstvy prave niekto
 * drzi, lista sa nehlada a okno sa taha po starom. Pod IBase sa nema volat ziadna kniznica:
 * WhichLayer v layers 47 len prejde zoznam vrstiev a LockLayerInfo je len ObtainSemaphore, inak
 * sa pod zamkom nevola nic. Vrati 0, ked sa nepodarilo odoslat.
 * Lista sa nehlada, ked kurzor lezi na inej obrazovke (prva v poradi, pod ktorej horny okraj
 * siaha, ako to berie MCP) alebo ked je otvorena ponuka (stlacenie patri jej; MagicMenu aj
 * Intuition vtedy drzia na aktivnom okne WFLG_MENUSTATE).
 * obmedzenie: len standardna lista a gadget velkosti (GTYP_WDRAGGING, GTYP_SIZING); okna tahane inak ostavaju po starom. */
static int grab(LONG c, struct Screen *scr)
{
    struct Layer_Info *li = &scr->LayerInfo;
    WORD x = scr->MouseX, y = scr->MouseY, box[8];
    UWORD type = 0;
    struct Screen *s;
    struct Window *win;
    struct Gadget *g;
    struct Layer *l;
    struct msg *m;
    ULONG lock = LockIBase(0), size;

    held = NULL;
    for (s = IntuitionBase->FirstScreen; s && s->MouseY < 0; s = s->NextScreen)
        ;
    win = IntuitionBase->ActiveWindow;
    if (s == scr && !(win && (win->Flags & WFLG_MENUSTATE)) && AttemptSemaphore(&li->Lock)) {
        l = WhichLayer(li, x, y);
        win = l ? known(scr, l->Window) : NULL; /* vrstva nemusi patrit oknu (lista obrazovky, cudzia vrstva) */
        /* okno GimmeZeroZero ma listu vo vrstve okraja, jeho vnutorna vrstva listou byt nemoze */
        if (win && l != ((win->Flags & WFLG_GIMMEZEROZERO) ? win->BorderRPort->Layer : win->WLayer))
            win = NULL;
        for (g = win ? win->FirstGadget : NULL; g; g = g->NextGadget) {
            WORD gx = win->LeftEdge + g->LeftEdge + ((g->Flags & GFLG_RELRIGHT) ? win->Width - 1 : 0);
            WORD gy = win->TopEdge + g->TopEdge + ((g->Flags & GFLG_RELBOTTOM) ? win->Height - 1 : 0);
            WORD gw = g->Width + ((g->Flags & GFLG_RELWIDTH) ? win->Width : 0);
            WORD gh = g->Height + ((g->Flags & GFLG_RELHEIGHT) ? win->Height : 0);

            if (x >= gx && x < gx + gw && y >= gy && y < gy + gh)
                break;
        }
        if (g && ((type = g->GadgetType & GTYP_SYSTYPEMASK) == GTYP_WDRAGGING || type == GTYP_SIZING)) {
            held = win;
            memcpy(box, &win->LeftEdge, 8);         /* LeftEdge, TopEdge, Width, Height */
            memcpy(box + 4, &win->MinWidth, 8);     /* MinWidth, MinHeight, MaxWidth, MaxHeight */
        }
        ReleaseSemaphore(&li->Lock);
    }
    UnlockIBase(lock);
    if (!held)
        return 1;
    size = type == GTYP_SIZING ? 16 : 8;            /* lista len box, gadget velkosti aj medze */
    if (!(m = put(c, x, y, type == GTYP_SIZING ? 3 : 2, size)))
        return 0;
    memcpy(m + 1, box, size);
    return 1;
}

/* Okno z grab() na miesto x, y obrazovky (code 0, velkost ostava), alebo na sirku x a vysku y (code 1,
 * lavy horny roh ostava). Kurzorom to nejde: posun a zmena velkosti pri tahani bezia oneskorene (MCP)
 * a pustenie tlacidla zvysok pohybu zahodi. Okno sa medzitym mohlo zavriet, preto sa najprv hlada
 * medzi oknami obrazovky vpredu, precitanej az pod zamkom (ta z events() sa mohla medzitym zavriet a jej
 * zoznam okien by lezal v uvolnenej pamati). ChangeWindowBox je len ziadost: Intuition ju vykona pri dalsej
 * vstupnej udalosti a medze polohy aj velkosti (MinWidth az MaxHeight, obrazovka) strazi sama. */
static void drop(WORD x, WORD y, UBYTE code)
{
    ULONG lock = LockIBase(0);
    struct Screen *s = IntuitionBase->FirstScreen;
    struct Window *win = s ? known(s, held) : NULL;
    WORD box[4] = { 0, 0, 0, 0 };

    if (win) {
        memcpy(box, &win->LeftEdge, sizeof(box));   /* LeftEdge, TopEdge, Width, Height */
        box[code ? 2 : 0] = x;
        box[code ? 3 : 1] = y;
    }
    Forbid();                               /* od overenia po ziadost nesmie okno nikto zavriet */
    UnlockIBase(lock);
    held = NULL;
    if (win)
        ChangeWindowBox(win, box[0], box[1], box[2], box[3]);
    Permit();
}

/* Precita, co klient poslal, a cele spravy vykona: ping dostane odpoved do out, poloha
 * kurzora ide cez moveto(), klavesa a tlacidlo do input.device tak, ako prisli (pred lavym
 * tlacidlom dole sa pozrie, ci je pod kurzorom lista okna alebo gadget velkosti: grab()), presun
 * alebo velkost okna cez drop(). Vola sa, len ked ma soket data. Vrati -1 pri konci spojenia, inak
 * bity: 1 = prisla poloha kurzora alebo zmena okna, 2 = klavesa alebo tlacidlo (ping nic).
 * Kurzor a okna patria obrazovke, ktora je vpredu v tejto chvili, nie tej z posledneho prechodu: tu
 * medzitym mohol jej program zavriet. Bez obrazovky idu do systemu len klavesy a tlacidla.
 * obmedzenie: aj tato sa moze zavriet, kym sa sprava vykona (zamok tu drzat nejde, DoIO caka na
 *   Intuition); stalo by to jeden pohyb kurzora podla uz neplatnej obrazovky. */
static LONG events(LONG c)
{
    struct in *m = inbuf;
    LONG r = recv(c, (UBYTE *)inbuf + inhave, sizeof(inbuf) - inhave, 0), hit = 0;

    if (r <= 0)
        return -1;
    heard = ticks();
    for (inhave += r; inhave >= sizeof(*m); inhave -= sizeof(*m), m++) {
        struct Screen *scr = IntuitionBase->FirstScreen;    /* zakazdym znova: predosla sprava mohla trvat (Delay) */

        if (m->cls == IECLASS_NULL) {       /* ping */
            if (!put(c, scr ? scr->MouseX : 0, scr ? scr->MouseY : 0, 1, 0))
                return -1;
            spoke = 1;
            continue;
        }
        if (m->cls == IECLASS_NEWPOINTERPOS || m->cls == IECLASS_RAWKEY || m->cls == IECLASS_RAWMOUSE)
            down = m->qual & BUTTONS;
        if (m->cls == IECLASS_NEWPOINTERPOS) {
            if (scr)
                moveto(scr, m->x, m->y, m->qual);
            dragged |= (m->qual & BUTTONS) && (abs(m->x - at[0]) > NUDGE || abs(m->y - at[1]) > NUDGE);
            hit |= 1;
        } else if (m->cls == IECLASS_CHANGEWINDOW) {
            drop(m->x, m->y, m->code);
            hit |= 1;
        } else if (m->cls == IECLASS_RAWKEY || m->cls == IECLASS_RAWMOUSE) {
            if (scr && m->cls == IECLASS_RAWMOUSE && m->code >= IECODE_LBUTTON && m->code <= IECODE_MBUTTON) {
                at[0] = scr->MouseX;        /* klient pred stlacenim posiela polohu: kurzor uz stoji tam */
                at[1] = scr->MouseY;
            }
            if (scr && m->cls == IECLASS_RAWMOUSE && m->code == IECODE_LBUTTON && !grab(c, scr))
                return -1;
            if (m->cls == IECLASS_RAWMOUSE && dragged && m->code >= (IECODE_LBUTTON | IECODE_UP_PREFIX) &&
                m->code <= (IECODE_MBUTTON | IECODE_UP_PREFIX)) {
                Delay(SETTLE);
                dragged = 0;
            }
            if (m->cls == IECLASS_RAWKEY)
                keys[m->code & 0x7F] = !(m->code & IECODE_UP_PREFIX);
            event(m->cls, m->code, m->qual, m->x, m->y);    /* x, y klavesu: dve predosle stlacenia (mrtve klavesy) */
            hit |= 2;
        }                                   /* ina trieda sa do systemu nedostane */
    }
    memmove(inbuf, m, inhave);
    return hit;
}

/* Klient odisiel s drzanym tlacidlom alebo klavesom (vypadok siete, pad okna): jeho pustenie uz nepride.
 * Intuition by tlacidlo drzala dole aj v dalsom spojeni (tahane okno by islo s kurzorom az po prvy klik)
 * a program, ktory sleduje klavesy (hra), by mal klaves stlaceny dalej. */
static void letgo(void)
{
    static const UWORD bit[3] = { IEQUALIFIER_LEFTBUTTON, IEQUALIFIER_RBUTTON, IEQUALIFIER_MIDBUTTON };
    int i;

    for (i = 0; i < 128; i++)
        if (keys[i]) {
            keys[i] = 0;
            event(IECLASS_RAWKEY, i | IECODE_UP_PREFIX, down, 0, 0);
        }
    for (i = 0; i < 3; i++)
        if (down & bit[i]) {
            down &= ~bit[i];
            event(IECLASS_RAWMOUSE, (IECODE_LBUTTON + i) | IECODE_UP_PREFIX, down | IEQUALIFIER_RELATIVEMOUSE, 0, 0);
        }
}

/* Caka najviac ms milisekund na spravy klienta a vykona ich; ms = 0 sa len pozrie. Po
 * klavese alebo tlacidle skonci o KEY_MS od prvej z nich (dalsie koniec neposuvaju: rad
 * stlaceni, napr. koliesko, nesmie prechod odkladat). f = tikov EClock na ms; 0 pocas prechodu:
 * vtedy necaka vobec a KEY_MS po klavese dobehne za prechodom. Vrati got: nenulove, ked prisla
 * udalost (ping sa nerata: okno sa pyta aj v pokoji a tempo nema menit), alebo -1 pri konci
 * spojenia a Ctrl-C. */
static LONG await(LONG c, ULONG ms, ULONG f)
{
    ULONG end = ticks() + (got == 2 ? KEY_MS : ms) * f, had;
    LONG left = 0, r;
    struct timeval tv;
    fd_set rd;

    /* pocas prechodu len lacna otazka, ci nieco prislo: WaitSelect() pri kazdom zmenenom pase by ho predlzoval */
    if (!f && (IoctlSocket(c, FIONREAD, (char *)&left) || !left))
        return 0;
    for (;;) {
        left = end - ticks();
        FD_ZERO(&rd);
        FD_SET(c, &rd);
        tv.tv_secs = 0;
        tv.tv_micro = f && left > 0 ? left / f * 1000 : 0;
        r = WaitSelect(c + 1, &rd, NULL, NULL, &tv, NULL);
        if (r <= 0)
            return r < 0 ? -1 : got;
        had = used;                         /* pocas prechodu su v out dlazdice: posle sa, az ked pribudne odpoved */
        if ((r = events(c)) < 0 || (used != had && !flush(c)))
            return -1;
        if ((r & 2) && got < 2) {
            end = ticks() + KEY_MS * f;
            got = 2;
        } else if (r && !got) {
            got = 1;
        }
    }
}

/* Nenulove, ked sa n longov na a a b lisi. Rozvinute po 16: na Emu68 stoji obratka slucky
 * viac nez praca v nej. */
#define X(i) (a[i] ^ b[i])
static ULONG differs(const ULONG *a, const ULONG *b, ULONG n)
{
    ULONG d = 0, i;

    for (i = n >> 4; i; i--, a += 16, b += 16)
        d |= X(0) | X(1) | X(2) | X(3) | X(4) | X(5) | X(6) | X(7) |
             X(8) | X(9) | X(10) | X(11) | X(12) | X(13) | X(14) | X(15);
    for (i = n & 15; i; i--)
        d |= *a++ ^ *b++;
    return d;
}
#undef X

/* Kolko riadkov od s sa zhoduje s tienom (d), kym pride prvy rozdielny; rows = ziadny rozdiel.
 * Riadok ma w longov (vypln za sirkou obrazu sa neporovnava), dalsi je o step longov dalej;
 * zaporny step ide od posledneho riadku hore. */
static ULONG same(const ULONG *s, const ULONG *d, ULONG w, ULONG rows, LONG step)
{
    ULONG n;

    for (n = 0; n < rows && !differs(s, d, w); n++, s += step, d += step)
        ;
    return n;
}

/* Vola sa pod LockIBase: je vpredu stale obrazovka, ktoru klient ma, s bitmapou toho isteho tvaru? Bitmapu
 * berie zakazdym znova: program s dvoma obrazmi (ChangeScreenBuffer) ju strieda pri kazdom snimku, cita sa
 * ta, ktoru prave ukazuje, a staru medzitym mohol uvolnit. HAM a EHB: obrazovka zavreta a hned otvorena na
 * tej istej adrese v tej istej velkosti (prehliadac obrazkov) ma inak rovnaky tvar a ine farby. */
static int stays(void)
{
    struct Screen *s = IntuitionBase->FirstScreen;

    if (s != scr || !s)
        return s == scr;
    bm = s->RastPort.BitMap;
    return s->Width == seen.w && s->Height == seen.h && bm->BytesPerRow == seen.bpr && bm->Rows == seen.rows &&
           bm->Depth == seen.depth && (s->ViewPort.Modes & (HAM | EXTRA_HALFBRITE)) == seen.modes;
}

/* Pamat obrazovky, ktoru klient mal. */
static void forget(void)
{
    FreeVec(shadow);                        /* FreeVec(NULL) je v poriadku */
    FreeVec(stripmem);
    shadow = stripmem = NULL;
    npal = 0;
}

/* Popise do si obrazovku, ktora je prave vpredu, a pripravi na nu pamat. Vrati 0, ked je to stale ta,
 * ktoru klient ma, -1, ked je ina vpredu kratsie nez settle tikov EClock (nic nemeni), inak 1.
 * Co program citat nevie, ma si.kind KIND_NONE: klient potom ukaze len jej nazov.
 * Pod LockIBase sa pyta len grafickych kniznic na bitmapu a rezim; pamat a databaza rezimov az po nom.
 * Tien aj pas su vynulovane: bajty za sirkou riadku sa do nich nikdy nezapisu a porovnavaju sa. Pas lezi
 * na adrese delitelnej 4096: CopyMemQuick z pamate RTG obrazovky do adresy z AllocVec (posunutej o 4) je
 * niekolkonasobne pomalsi. */
static int describe(ULONG settle)
{
    static struct Screen *cand;             /* ina obrazovka vpredu a odkedy */
    static ULONG since;
    ULONG now = ticks(), lock = LockIBase(0), mode = INVALID_ID, cgx = 0, std = 0, bpp = 0, fmt = 0, w = 0, h = 0, wb,
          known;
    struct Screen *s = IntuitionBase->FirstScreen;
    struct DisplayInfo di;

    if (stays()) {
        cand = NULL;
        UnlockIBase(lock);
        return 0;
    }
    if (s != cand) {
        cand = s;
        since = now;
    }
    if (now - since < settle) {
        UnlockIBase(lock);
        return -1;
    }
    memset(&si, 0, sizeof(si));
    si.ax = si.ay = 1;
    scr = s;
    bm = NULL;
    if (s) {
        const char *t = (const char *)(s->Title ? s->Title : s->DefaultTitle);

        bm = s->RastPort.BitMap;
        seen.w = w = s->Width;
        seen.h = h = s->Height;
        seen.bpr = modulo = bm->BytesPerRow;
        seen.rows = bm->Rows;
        seen.depth = bm->Depth;
        seen.modes = s->ViewPort.Modes & (HAM | EXTRA_HALFBRITE);
        if (t)
            strncpy((char *)si.title, t, sizeof(si.title) - 1);
        mode = GetVPModeID(&s->ViewPort);
        if (CyberGfxBase && (cgx = GetCyberMapAttr(bm, CYBRMATTR_ISCYBERGFX))) {
            bpp = GetCyberMapAttr(bm, CYBRMATTR_BPPIX);
            fmt = GetCyberMapAttr(bm, CYBRMATTR_PIXFMT);
            modulo = GetCyberMapAttr(bm, CYBRMATTR_XMOD);
            w = GetCyberMapAttr(bm, CYBRMATTR_WIDTH);
            h = GetCyberMapAttr(bm, CYBRMATTR_HEIGHT);
        } else {
            std = GetBitMapAttr(bm, BMA_FLAGS) & BMF_STANDARD;
        }
    }
    UnlockIBase(lock);
    forget();
    rowsize = 0;
    ehb = 0;
    if (w > 65535 || h > 65535)
        w = h = 0;
    si.w = w;
    si.h = h;
    wb = ((w + 15) >> 4) << 1;              /* bajtov jednej roviny na riadok */
    /* len formaty bodov, z ktorych klient vie zlozit obraz: riadky v inom by mu ukoncili spojenie */
    known = bpp == 1 ? fmt == PIXFMT_LUT8 : bpp == 2 ? fmt >= PIXFMT_RGB15 && fmt <= PIXFMT_BGR16PC :
            bpp == 3 ? fmt == PIXFMT_RGB24 || fmt == PIXFMT_BGR24 : bpp == 4 && fmt >= PIXFMT_ARGB32 && fmt <= PIXFMT_RGBA32;
    if (cgx && known && w && h && !(modulo & 3) && modulo >= w * bpp && modulo <= 65535) {
        si.kind = KIND_CHUNKY;
        si.depth = bpp;
        si.fmt = fmt;
        si.stride = rowsize = modulo;
    } else if (!cgx && std && w && h && seen.depth >= 1 && seen.depth <= 8 && seen.rows >= h && modulo >= wb &&
               !(mode != (ULONG)INVALID_ID && (mode & HAM_KEY))) {
        si.kind = KIND_PLANAR;
        si.depth = seen.depth;
        si.stride = (wb + 3) & ~3UL;
        rowsize = si.stride * si.depth;
        ehb = mode != (ULONG)INVALID_ID && (mode & EXTRAHALFBRITE_KEY) && si.depth == 6;
        /* tvar bodu: hires bez prekladania ma body dvakrat vyssie nez sirsie */
        if (mode != (ULONG)INVALID_ID && GetDisplayInfoData(NULL, (UBYTE *)&di, sizeof(di), DTAG_DISP, mode) >= 26 &&
            di.Resolution.x > 0 && di.Resolution.x < 256 && di.Resolution.y > 0 && di.Resolution.y < 256) {
            si.ax = di.Resolution.x;
            si.ay = di.Resolution.y;
        }
    }
    if (si.kind) {
        shadow = AllocVec(rowsize * si.h, MEMF_ANY | MEMF_CLEAR);
        stripmem = AllocVec(TILE * rowsize + 4096, MEMF_ANY | MEMF_CLEAR);
        strip = (UBYTE *)(((ULONG)stripmem + 4095) & ~4095UL);
        if (!shadow || !stripmem || rowsize + sizeof(struct msg) > OUTSZ) {
            note("no memory for the screen or its rows are too long\n");
            si.flags = !shadow || !stripmem;
            forget();
            si.kind = KIND_NONE;
        }
    }
    note("screen %lux%lu, kind %lu, depth %lu, pixfmt %lu\n", (unsigned long)si.w, (unsigned long)si.h,
         (unsigned long)si.kind, (unsigned long)si.depth, (unsigned long)si.fmt);
    return 1;
}

/* Z pasu obrazovky od riadku y (th riadkov) skopiruje do strip riadky first, first + every, ... na ich
 * miesto; every = 1 je cely pas. Vrati 0, -2 pri chybe zamku bitmapy, -3, ked je vpredu uz ina obrazovka.
 * Cita pod LockIBase: obrazovku pocas citania nik nezavrie. Pod nim sa nevola nic okrem exec (kopia) a zamku
 * bitmapy grafickej karty. Rovina s ukazovatelom NULL je cela 0, s -1 cela 1 (graphics V39).
 * obmedzenie: na zamok bitmapy sa pod LockIBase caka. Program, ktory by pod svojim zamkom bitmapy volal Intuition
 *   (autodoc CyberGraphX to zakazuje), by sa s nami zasekol aj so vstupom celej Amigy; zamok na pokus karta
 *   nema. Riesit, ked sa taky program najde. */
static LONG fetch(ULONG y, ULONG th, ULONG first, ULONG every)
{
    ULONG lock, base = 0, mod = 0, r = first, p, n;
    LONG rc = 0;

    if (si.kind == KIND_PLANAR) {
        ULONG wb = ((si.w + 15) >> 4) << 1;

        /* Po HOLD riadkoch na jedno drzanie zamku: pod LockIBase stoji vstup celej Amigy, aj jej kurzor, a
         * cely pas z chip RAM by ho drzal pridlho. */
        while (r < th && !rc) {
            lock = LockIBase(0);
            if (!stays())
                rc = -3;
            else
                for (n = HOLD; r < th && n; r += every, n--)
                    for (p = 0; p < si.depth; p++) {
                        UBYTE *to = strip + r * rowsize + p * si.stride;
                        PLANEPTR from = bm->Planes[p];

                        if (!from || from == (PLANEPTR)-1)
                            memset(to, from ? 0xFF : 0, wb);
                        else
                            CopyMem(from + (y + r) * modulo, to, wb);
                    }
            UnlockIBase(lock);
        }
        return rc;
    }
    lock = LockIBase(0);
    if (!stays()) {
        UnlockIBase(lock);
        return -3;
    }
    {
        struct TagItem tags[] = {
            { LBMI_BASEADDRESS, (ULONG)&base },
            { LBMI_BYTESPERROW, (ULONG)&mod },
            { TAG_DONE, 0 }
        };
        APTR held = LockBitMapTagList(bm, tags);

        if (held && mod == modulo) {
            if (every == 1)
                CopyMemQuick((APTR)(base + y * mod), strip, th * mod);
            else
                for (r = first; r < th; r += every)
                    CopyMemQuick((APTR)(base + (y + r) * mod), strip + r * mod, mod);
        } else {
            rc = -2;
        }
        if (held)
            UnLockBitMap(held);
    }
    UnlockIBase(lock);
    if (rc)
        note("screen lock failed or row size changed\n");
    return rc;
}

/* Jeden prechod 32-bitovou obrazovkou po pasoch TILE riadkov: pas skopiruje do beznej RAM (citanie pamate
 * obrazovky vlastnou sluckou je mnohonasobne pomalsie nez CopyMemQuick) a dlazdice v nom porovna
 * s tienom. Zamok obcas chvilu caka, kym ho pusti program, ktory prave kresli.
 * Okrem prveho prechodu najprv len vzorka: z kazdeho pasu kazdy SAMPLE-ty riadok, v kazdom
 * prechode iny (phase), takze SAMPLE prechodov za sebou precita celu obrazovku. Cely pas sa
 * kopiruje, len ked sa vo vzorke nieco zmenilo. Zo zmenenej dlazdice zapise do tiena aj do out
 * pas zmenenych riadkov.
 * all = poslat vsetky dlazdice cele. Vrati pocet poslanych dlazdic, -1, ked klient odisiel alebo
 * prislo Ctrl-C, -2 pri chybe citania obrazovky, -3, ked je vpredu uz ina obrazovka.
 * obmedzenie: zmena len medzi vzorkovanymi riadkami (ciara 1 az 3 body) pride az o 1 az 3
 *   prechody neskor; text a okna zasiahnu vzorku hned.
 * obmedzenie: zamok bitmapy drzi uloha s prioritou 1 (main); uloha nad nou, ktora procesor
 *   nepusti, zdrzi aj kreslenie ostatnych. Vyssia priorita len na cas zamku, ked sa to ukaze. */
#define SAMPLE 4
static LONG pass(LONG c, int all)
{
    static ULONG phase;
    ULONG w = si.w, h = si.h, xmod = modulo, x, y, tiles = 0;
    LONG step = xmod >> 2, rc;              /* longov na riadok obrazovky */

    phase = (phase + 1) % SAMPLE;
    for (y = 0; y < h; y += TILE) {
        ULONG th = h - y < TILE ? h - y : TILE, r = th > phase ? phase : 0;

        if (!all) {                             /* vzorka; pas nizsi nez phase zacne riadkom 0 */
            if ((rc = fetch(y, th, r, SAMPLE)))
                return rc;
            while (r < th && !differs((ULONG *)(strip + r * xmod), (ULONG *)(shadow + (y + r) * xmod), w))
                r += SAMPLE;
            if (r >= th)
                continue;
        }
        if (await(c, 0, 0) < 0)
            return -1;
        if ((rc = fetch(y, th, 0, 1)))
            return rc;
        for (x = 0; x < w; x += TILE) {
            ULONG tw = w - x < TILE ? w - x : TILE, skip = step - tw, top = 0, rows = th, row, i, px, len = 0;
            ULONG *s = (ULONG *)strip + x, *d = (ULONG *)(shadow + y * xmod) + x, *o;
            struct msg *m;

            if (!all) {                         /* pas od prveho (top) po posledny zmeneny riadok */
                if ((top = same(s, d, tw, th, step)) == th)
                    continue;
                rows = th - top - same(s + (th - 1) * step, d + (th - 1) * step, tw, th - top - 1, -step);
                s += top * step;
                d += top * step;
            }
            if (!(m = room(c, tw * rows * 4)))  /* najhorsi pripad: kazdy bod je vlastny beh */
                return -1;
            o = (ULONG *)(m + 1);
            px = *s & RGBMASK;                  /* farba rozrobeneho behu, len = jeho dlzka */
            for (row = rows; row; row--, s += skip, d += skip)
                for (i = tw; i; i--) {
                    ULONG v = *s++;
                    *d++ = v;
                    v &= RGBMASK;
                    if (v == px && len < RUNMAX) {
                        len++;
                    } else {
                        *o++ = px | (len - 1);
                        px = v;
                        len = 1;
                    }
                }
            *o++ = px | (len - 1);
            m->x = x;
            m->y = y + top;
            m->w = tw;
            m->h = rows;
            m->n = o - (ULONG *)(m + 1);
            used += sizeof(*m) + m->n * 4;
            tiles++;
        }
    }
    return tiles;
}

/* To iste pre ostatne obrazovky (bitplany, RTG s inou hlbkou): z pasu posle cele riadky od prveho po
 * posledny zmeneny tak, ako lezia v pamati; body z nich sklada PC. Vzorka je pri bitplanoch redsia: chip
 * RAM sa na Emu68 cita pomaly a kazdy precitany bajt berie cas aj programu, ktory do nej kresli.
 * Vrati pocet poslanych riadkov, zaporne ako pass(). */
static LONG bands(LONG c, int all)
{
    static ULONG phase;
    ULONG every = si.kind == KIND_PLANAR ? 2 * SAMPLE : SAMPLE, longs = rowsize >> 2, h = si.h, y, sent = 0;
    ULONG most = (OUTSZ - sizeof(struct msg)) / rowsize;    /* riadkov na jednu spravu */
    LONG rc;

    phase = (phase + 1) % every;
    for (y = 0; y < h; y += TILE) {
        ULONG th = h - y < TILE ? h - y : TILE, r = th > phase ? phase : 0, top = 0, end = th, k;
        UBYTE *was = shadow + y * rowsize;
        struct msg *m;

        if (!all) {
            if ((rc = fetch(y, th, r, every)))
                return rc;
            while (r < th && !differs((ULONG *)(strip + r * rowsize), (ULONG *)(was + r * rowsize), longs))
                r += every;
            if (r >= th)
                continue;
        }
        if (await(c, 0, 0) < 0)
            return -1;
        if ((rc = fetch(y, th, 0, 1)))
            return rc;
        if (!all) {
            top = same((ULONG *)strip, (ULONG *)was, longs, th, longs);
            if (top == th)
                continue;
            end = th - same((ULONG *)(strip + (th - 1) * rowsize), (ULONG *)(was + (th - 1) * rowsize), longs,
                            th - top - 1, -(LONG)longs);
        }
        CopyMemQuick(strip + top * rowsize, was + top * rowsize, (end - top) * rowsize);
        for (r = top; r < end; r += k) {
            k = end - r < most ? end - r : most;
            if (!(m = put(c, k, y + r, 5, k * rowsize)))
                return -1;
            CopyMemQuick(strip + r * rowsize, m + 1, k * rowsize);
        }
        sent += end - top;
    }
    return sent;
}

/* Posle paletu obrazovky, ked ju klient este nema alebo sa zmenila. Vrati 1, ked isla, 0, ked nie, -1,
 * ked sa nepodarilo odoslat, -3, ked je vpredu uz ina obrazovka. */
static LONG colours(LONG c)
{
    static ULONG rgb[3 * 256], now[256];
    ULONG lock = LockIBase(0), n = 0, i;
    struct ColorMap *cm;
    struct msg *m;

    if (!stays()) {
        UnlockIBase(lock);
        return -3;
    }
    if ((cm = scr->ViewPort.ColorMap)) {
        n = ehb ? 32 : si.kind == KIND_PLANAR ? 1UL << si.depth : 256;
        if (n > cm->Count)
            n = cm->Count;
        GetRGB32(cm, 0, n, rgb);
    }
    UnlockIBase(lock);
    memset(now, 0, sizeof(now));
    for (i = 0; i < n; i++)
        now[i] = (rgb[3 * i] >> 24) << 16 | (rgb[3 * i + 1] >> 24) << 8 | rgb[3 * i + 2] >> 24;
    if (ehb) {
        for (i = 0; i < 32; i++)
            now[32 + i] = (now[i] >> 1) & 0x7F7F7F;
        n = 64;
    }
    if (!n || (n == npal && !memcmp(now, pal, n * 4)))
        return 0;
    if (!(m = put(c, 0, 0, 6, n * 4)))
        return -1;
    memcpy(m + 1, now, n * 4);
    memcpy(pal, now, n * 4);
    npal = n;
    return 1;
}

/* Posiela, kym klient neodide alebo nepride Ctrl-C. Prvu obrazovku uz klient ma z hlavicky (run()).
 * Vrati 0 len pri chybe balenia. */
static int serve(LONG c)
{
    ULONG passes = 0, total = 0, idle = 0, idleticks = 0, quiet = 0, hot = 0, f = efreq() / 1000, t, ms, last = 0;
    int all = 1, next = 0, fresh, early = 0;
    struct msg *m;
    LONG n, r;

    held = NULL;                            /* nic z predosleho spojenia (RemoteKIT LOOP) */
    down = 0;
    dragged = 0;
    inhave = 0;
    spoke = 0;
    used = 0;
    zbad = 0;
    ka[0] = 0;                              /* kalibracia mysi znova: nastavenie Input sa mohlo zmenit */
    for (;;) {
        got = 0;
        if ((fresh = next)) {               /* vpredu je ina obrazovka: jej popis a potom ona cela */
            if (!(m = put(c, 0, 0, 4, sizeof(si))))
                break;
            memcpy(m + 1, &si, sizeof(si));
            all = 1;
        }
        t = ticks();
        n = r = 0;
        if (si.kind == KIND_PLANAR || (si.kind == KIND_CHUNKY && si.depth == 1))
            r = colours(c);
        if (r >= 0 && si.kind)
            n = si.depth == 4 && (si.fmt == PIXFMT_BGRA32 || si.fmt == PIXFMT_RGBA32) ? pass(c, all) : bands(c, all);
        if (r < 0)
            n = r;
        else if (n >= 0)
            n += r;                         /* aj samotna zmena palety je zmena */
        /* obrazovka zmizla uprostred prechodu (nova pride hned) alebo sa jej bitmapa nedala zamknut (skusi to
         * dalsi prechod): spojenie ostava, mys a klavesnica idu dalej */
        if (n == -3 || n == -2)
            n = 0;
        else
            all = 0;
        if (n < 0)
            break;
        t = ticks() - t;
        next = describe(FRONT_MS * f);
        if ((early = next < 0))            /* ina obrazovka vpredu, este nie FRONT_MS */
            next = 0;
        /* Koniec prechodu bez zmeny ide len raz za sekundu: kazdy paket drzi ovladac Wi-Fi
         * v rychlom rezime a ten berie procesor. Popis novej obrazovky
         * a zaciatok preruseneho prechodu (used) idu hned. */
        if (n || used || ticks() - last >= 1000 * f) {
            ms = t / f;                     /* bez posledneho flush(); prechod bez zmeny = cista cena citania */
            if (!put(c, n > 65535 ? 65535 : n, ms > 65535 ? 65535 : ms, 0, 0) || !flush(c))
                break;
            last = ticks();
        }
        passes++;
        total += n;
        if (SetSignal(0, 0) & SIGBREAKF_CTRL_C) /* len pozriet: Ctrl-C ma ukoncit aj RemoteKIT LOOP */
            break;
        if (n || fresh || next) {
            quiet = 0;
        } else {
            idle++;
            idleticks += t;
            quiet++;
        }
        /* po prechode so zmenou ide dalsi hned, spravy klienta sa len vyberu; po vstupe sa HOT prechodov
         * caka len KEY_MS: program, ktory nan odpovie neskor nez o KEY_MS, by inak cakal cele IDLE_MS */
        r = await(c, n || fresh || next ? 0 : early ? FRONT_MS : hot ? KEY_MS :
                  quiet > SLOW_AFTER ? SLOW_MS : IDLE_MS, f);
        if (r < 0)
            break;
        if (spoke && ticks() - heard > QUIET_SECS * 1000 * f) {
            note("client is silent\n");
            break;
        }
        if (r)
            quiet = 0;
        hot = r == 2 || (r && down) ? HOT : hot ? hot - 1 : 0;
    }
    letgo();
    /* obmedzenie: sucet tikov pretecie po mnohych hodinach v pokoji, priemer potom neplati; staci na meranie. */
    note("done: %lu passes, %lu tiles or rows; %lu passes without change, %lu ms each\n",
           (unsigned long)passes, (unsigned long)total, (unsigned long)idle,
           (unsigned long)(idle ? idleticks / f / idle : 0));
    return !zbad;
}

/* Hlaska o starte: co zadat v okne na PC, alebo preco program nepocuva. Pise rodic do svojho Shellu. */
static void report(void)
{
    if (why)
        Printf((CONST_STRPTR)"RemoteKIT %s\n", (ULONG)why);
    else
        Printf((CONST_STRPTR)"RemoteKIT is waiting on %ld.%ld.%ld.%ld, port %ld. Run it again to stop it.\n",
               host >> 24, host >> 16 & 255, host >> 8 & 255, host & 255, port);
    Flush(Output());
}

/* Vysledok startu, raz: err = preco program nepocuva, NULL = pocuva. Odpojeny proces nim pusti Shell,
 * ktory nanho caka v detach() a hlasku vypise sam; v popredi ju vypise hned. Musi prist na kazdej ceste
 * a skoro: dovtedy stoji aj Startup-Sequence. */
static void greet(const char *err)
{
    if (told)
        return;
    told = 1;
    why = err;
    if (shell)
        Signal(shell, SIGF_SINGLE);
    else
        report();
}

/* Odpoved na otazku okna na PC, ci tu RemoteKIT caka: znacka, velkost obrazovky vpredu a meno stroja.
 * Obrazovka sa len precita pod LockIBase: LockPubScreen(NULL) by Workbench, ktory zavrel program (hra),
 * otvoril pred nim znova (autodoc). */
static void answer(LONG u)
{
    struct sockaddr_in from;
    socklen_t len = sizeof(from);
    struct found a;
    struct Screen *s;
    UBYTE ask[4];
    ULONG lock;

    if (recvfrom(u, ask, sizeof(ask), 0, (struct sockaddr *)&from, &len) != sizeof(ask) || memcmp(ask, "PLK?", 4))
        return;
    memset(&a, 0, sizeof(a));
    memcpy(a.magic, "PLK!", 4);
    lock = LockIBase(0);
    if ((s = IntuitionBase->FirstScreen)) {
        a.w = s->Width;
        a.h = s->Height;
    }
    UnlockIBase(lock);
    gethostname(a.name, sizeof(a.name) - 1);
    sendto(u, &a, sizeof(a), 0, (struct sockaddr *)&from, len);
}

#define AGAIN ". It tries again every 5 seconds; run it again to stop it."  /* LOOP: run() ide znova po Delay(250) */

/* Caka na jedno spojenie (s loop bez casoveho limitu) a popri tom odpoveda na otazky po UDP. Vrati
 * soket spojenia, -1 pri chybe, pri Ctrl-C alebo ked do WAIT_SECS nikto nepride. */
static LONG client(LONG port, int loop)
{
    struct sockaddr_in addr;
    struct timeval tv;
    fd_set rd;
    /* s FROM sa na otazky neodpoveda: adresu Amigy pozna ten, kto RemoteKIT spustil */
    LONG s = socket(AF_INET, SOCK_STREAM, 0), u = from ? -1 : socket(AF_INET, SOCK_DGRAM, 0), c = -1, one = 1, queue;
    socklen_t len = sizeof(addr);

    if (s < 0) {
        note("socket failed\n");
        greet(loop ? "is not listening yet: no socket from the network stack" AGAIN
                   : "cannot start: no socket from the network stack");
        if (u >= 0)
            CloseSocket(u);
        return -1;
    }
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    memset(&addr, 0, sizeof(addr));
    addr.sin_len = sizeof(addr);
    addr.sin_family = AF_INET;
    addr.sin_port = htons((UWORD)port);
    if (bind(s, (struct sockaddr *)&addr, sizeof(addr)) < 0 || listen(s, 1) < 0) {
        note("bind or listen failed, errno %ld\n", (long)Errno());
        greet(loop ? "is not listening yet: the port is in use" AGAIN : "cannot start: the port is in use");
    } else {
        /* bez soketu na otazky sa program len neda najst, pripojit sa da dalej */
        if (u >= 0 && bind(u, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
            CloseSocket(u);
            u = -1;
        }
        host = gethostid();
        greet(NULL);
        for (;;) {
            FD_ZERO(&rd);
            FD_SET(s, &rd);
            if (u >= 0)
                FD_SET(u, &rd);
            tv.tv_secs = WAIT_SECS;         /* znova pred kazdym cakanim: po navrate neplati (autodoc) */
            tv.tv_micro = 0;
            if (WaitSelect((u > s ? u : s) + 1, &rd, NULL, NULL, loop ? NULL : &tv, NULL) <= 0) {
                note("no connection (timeout or break)\n");
                break;
            }
            if (u >= 0 && FD_ISSET(u, &rd)) {
                answer(u);
                continue;
            }
            if ((c = accept(s, (struct sockaddr *)&addr, &len)) < 0)
                note("accept failed\n");
            else if (from && addr.sin_addr.s_addr != from) {
                CloseSocket(c);             /* cudzia adresa: zavriet a cakat dalej */
                c = -1;
                continue;
            } else {
                tv.tv_secs = SEND_SECS;     /* autodoc Roadshow: send() potom vrati cast alebo EWOULDBLOCK */
                tv.tv_micro = 0;
                setsockopt(c, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
                setsockopt(c, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
                len = sizeof(queue);
                if (!getsockopt(c, SOL_SOCKET, SO_SNDBUF, &queue, &len) && queue > QUEUE) {
                    queue = QUEUE;          /* len zmensit: maly zasobnik ineho TCP nechat, aky je */
                    setsockopt(c, SOL_SOCKET, SO_SNDBUF, &queue, sizeof(queue));
                }
            }
            break;
        }
    }
    if (u >= 0)
        CloseSocket(u);
    CloseSocket(s);
    return c;
}

static int run(LONG port, int loop)
{
    struct { UBYTE magic[4]; struct scrinfo si; } head;
    LONG c = client(port, loop);
    int rc = RETURN_FAIL;
    UBYTE *buf;

    if (c < 0)
        return RETURN_FAIL;
    /* Pamat az teraz, nie pocas cakania: oba vystupne buffre, k tomu asi 256 KB, ktore si berie deflate
     * (okno 32 KB, memLevel 8: s mensim bali obraz pomalsie), a tien a pas obrazovky
     * (describe()). */
    buf = AllocVec(OUTSZ + ZOUTSZ, MEMF_ANY);
    if (buf && deflateInit2(&z, 1, Z_DEFLATED, -15, 8, Z_DEFAULT_STRATEGY) == Z_OK) {
        out = buf;
        zout = buf + OUTSZ;
        if (!CyberGfxBase)                  /* nemusi byt; ovladac karty sa mohol zaviest az po nasom starte */
            CyberGfxBase = OpenLibrary((STRPTR)"cybergraphics.library", 41);
        scr = (struct Screen *)-1;          /* klient este nema ziadnu: describe() popise tu, ktora je vpredu */
        describe(0);
        memcpy(head.magic, "PLK4", 4);
        head.si = si;
        /* klient, ktory odisiel, nie je chyba; chyba je len zlyhanie balenia */
        if (!sendall(c, (UBYTE *)&head, sizeof(head)) || serve(c))
            rc = RETURN_OK;
        deflateEnd(&z);
        forget();
    } else {
        note("no memory for %lu bytes and deflate\n", (unsigned long)(OUTSZ + ZOUTSZ));
    }
    FreeVec(buf);                           /* FreeVec(NULL) je v poriadku */
    CloseSocket(c);
    return rc;
}

/* Verejny port beziacej kopie; ked je, posle jej Ctrl-C. */
static struct MsgPort *running(void)
{
    struct MsgPort *p;

    Forbid();
    if ((p = FindPort((CONST_STRPTR)name)))
        Signal(p->mp_SigTask, SIGBREAKF_CTRL_C);
    Permit();
    return p;
}

/* Druhe spustenie: beziacu kopiu ukonci a pocka, kym naozaj skonci (dalsie spustenie potrebuje volny
 * port). Vrati 0, ked ziadna nebezi. Cakanie pokryva aj send() klientovi, ktory necita (SEND_SECS).
 * Ctrl-C ide pri kazdej kontrole znova: emulacia bsdsocket v Amiberry ho vo WaitSelect zje, Roadshow nie. */
static int stop(void)
{
    int i;

    if (!running())
        return 0;
    for (i = 0; i < 150 && running(); i++)
        Delay(10);
    Printf((CONST_STRPTR)(i < 150 ? "RemoteKIT terminated.\n" : "RemoteKIT is still running: it does not answer.\n"));
    return 1;
}

/* Zo Shellu pokracuje program vo vlastnom procese a Shell ide dalej, az ked ten proces ohlasi vysledok
 * startu (greet()): Startup-Sequence nepotrebuje Run a hlasku o starte dostane do svojho okna. Novy
 * proces zacina znova na _start; libnix uz ma svoj zoznam inicializacie za sebou, takze pride rovno do
 * main(), tentoraz so shell nastavenym. Segmenty odteraz patria jemu a DOS ich uvolni, ked skonci:
 * Shell preto musi z nich odist skor. Odchadza cez ReleaseSemaphore() (ako detach.c v libnix) a novy
 * proces si pred koncom ten semafor vezme. Rezidentny prikaz priecinok programu nema a ostava v popredi;
 * tam sa vrati aj vtedy, ked proces nevznikol.
 * obmedzenie: predpoklada, ze nas nahral Shell; prikaz, ktory nas nahra sam a vola RunCommand(), by
 *   prisiel o vlastne segmenty. */
static void detach(void)
{
    struct CommandLineInterface *cli = Cli();
    void *stack = __SaveSP;                 /* novy proces ho prepise */

    if (!cli || !cli->cli_Module || !GetProgramDir())
        return;
    InitSemaphore(&leaving);
    ObtainSemaphore(&leaving);
    SetSignal(0, SIGF_SINGLE);
    shell = FindTask(NULL);
    /* NP_FreeSeglist je v dos 40 aj 47 predvolene FALSE, nech hlavicky NDK 3.9 tvrdia cokolvek */
    if (CreateNewProcTags(NP_Seglist, (ULONG)cli->cli_Module, NP_FreeSeglist, TRUE, NP_Cli, TRUE,
                          NP_StackSize, STACK, NP_WindowPtr, 0, NP_Name, (ULONG)name, TAG_END)) {
        cli->cli_Module = 0;                /* inak by segmenty uvolnil Shell */
        Wait(SIGF_SINGLE);
        report();
        {                                   /* az tu: tieto dva registre dalsie volanie neprezije */
            register struct SignalSemaphore *r_s __asm("a0") = &leaving;
            register struct Library *r_base __asm("a6") = (struct Library *)SysBase;

            __asm volatile ("move.l %0,%%sp\n\tmoveq #0,%%d0\n\tjmp -570(%%a6)"
                            : : "r"(stack), "r"(r_s), "r"(r_base) : "memory");
        }
    }
    shell = NULL;
    ReleaseSemaphore(&leaving);
}

/* Adresu a.b.c.d z FROM da do from. 0 pri zlom zapise aj pri 0.0.0.0 (to by pustilo kazdeho). */
static int dotted(STRPTR s)
{
    LONG n, k, i;

    for (i = 0; i < 4; i++, s += k + 1) {
        if ((k = StrToLong(s, &n)) <= 0 || n < 0 || n > 255 || s[k] != (i < 3 ? '.' : 0))
            return 0;
        from = from << 8 | n;
    }
    return from != 0;
}

int main(void)
{
    struct Task *me = FindTask(NULL);
    struct MsgPort *reply, *pub;
    int rc = RETURN_FAIL, input, timer;

    if (!shell) {                           /* odpojeny proces sem pride znova, so shell nastavenym */
        LONG args[3] = { 0, 0, 0 };
        struct RDArgs *rda = ReadArgs((STRPTR)"PORT/K/N,LOOP/S,FROM/K", args, NULL);
        int bad = 0;

        if (rda) {
            port = args[0] ? *(LONG *)args[0] : 6910;
            loop = args[1] != 0;
            bad = args[2] && !dotted((STRPTR)args[2]);
            FreeArgs(rda);
        }
        if (port < 1 || port > 65535 || bad) {
            note("usage: RemoteKIT [PORT n] [LOOP] [FROM a.b.c.d]   (n from 1 to 65535); run it again to stop it\n");
            return RETURN_WARN;
        }
        if (from)
            name = "RemoteKIT FROM";
        if (stop())                         /* pred odpojenim: potom uz nie je kam pisat */
            return RETURN_OK;
        detach();                           /* vrati sa, len ked sa odpojit neda */
        if ((ULONG)me->tc_SPUpper - (ULONG)me->tc_SPLower < STACK) {
            note("RemoteKIT needs %ld bytes of stack here: Stack %ld\n", (long)STACK, (long)STACK);
            return RETURN_WARN;
        }
    }
    if ((pub = CreateMsgPort())) {
        pub->mp_Node.ln_Name = (char *)name;
        AddPort(pub);
    }
    if ((timer = !OpenDevice((STRPTR)TIMERNAME, UNIT_MICROHZ, (struct IORequest *)&treq, 0)))
        TimerBase = treq.tr_node.io_Device;
    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 39);
    GfxBase = (struct GfxBase *)OpenLibrary((STRPTR)"graphics.library", 39);
    LayersBase = OpenLibrary((STRPTR)"layers.library", 39);
    SocketBase = OpenLibrary((STRPTR)"bsdsocket.library", 4);
    reply = CreateMsgPort();
    inio = reply ? (struct IOStdReq *)CreateIORequest(reply, sizeof(*inio)) : NULL;
    input = inio && !OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)inio, 0);
    if (timer && IntuitionBase && GfxBase && LayersBase && SocketBase && input) {
        /* Priorita 1 na cas behu skrati prechod so zmenou. Na konci ju vrati, lebo v popredi bezi
         * prikaz v procese Shellu. */
        BYTE pri = SetTaskPri(me, 1);

        do {
            rc = run(port, loop);
            if (loop && rc != RETURN_OK && !(SetSignal(0, 0) & SIGBREAKF_CTRL_C))
                Delay(250);                 /* chyba (port obsadeny, malo pamate): nie hned znova */
        } while (loop && !(SetSignal(0, 0) & SIGBREAKF_CTRL_C));
        SetTaskPri(me, pri);
    }
    greet("cannot start: it needs timer.device, input.device, intuition.library 39, graphics.library 39, "
          "layers.library 39 and bsdsocket.library 4");            /* ak start este nikto neohlasil */
    if (pub) {                              /* prvy: dalsie spustenie uz smie zacat */
        RemPort(pub);
        DeleteMsgPort(pub);
    }
    if (input)
        CloseDevice((struct IORequest *)inio);
    DeleteIORequest((struct IORequest *)inio);  /* NULL tu ani v dalsich riadkoch nevadi (autodoc exec, V36) */
    DeleteMsgPort(reply);
    CloseLibrary(SocketBase);
    CloseLibrary(CyberGfxBase);
    CloseLibrary(LayersBase);
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary((struct Library *)IntuitionBase);
    if (timer)
        CloseDevice((struct IORequest *)&treq);
    if (shell) {                            /* az ked Shell odisiel z nasho kodu, smie ho DOS uvolnit */
        ObtainSemaphore(&leaving);
        ReleaseSemaphore(&leaving);
    }
    return rc;
}
