/* RemoteKIT pre Linux, Mac a Windows: vypocty okna (popis v layout.h). */
#include "layout.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int imin(int a, int b) { return a < b ? a : b; }
static int imax(int a, int b) { return a > b ? a : b; }

/* Kde v okne dlhom v zacina obraz dlhy n (jedna os): mensi obraz je v strede, vacsi ostava posunuty o `o`,
   pokial tym okno neukaze miesto mimo obrazu. */
int layout_fit(int o, int v, int n)
{
    return v >= n ? (v - n) / 2 : imin(imax(o, v - n), 0);
}

/* Posun vyrezu (jedna os): kurzor c pri okraji okna posunie obraz, ktory sa do okna nezmesti, o krok za tento
   okraj. Obraz sa nezmensuje, takto sa da dostat ku kazdemu jeho bodu. */
int layout_slide(int o, int c, int v, int n)
{
    return v >= n ? o : layout_fit(o + (c < PAN ? PAN : c >= v - PAN ? -PAN : 0), v, n);
}

/* Kolkokrat kreslit bod obrazovky vodorovne (bx) a zvislo (by), aby obraz nebol splosteny: ax, ay = sirka a vyska
   bodu v tikoch (DisplayInfo.Resolution). Cele nasobky, pomer zaokruhleny. Tvar, ktory nedava zmysel, sa
   neopravuje. */
void layout_shape(int ax, int ay, int *bx, int *by)
{
    *bx = ax > ay && ay > 0 ? (2 * ax + ay) / (2 * ay) : 1;
    *by = ay > ax && ax > 0 ? (2 * ay + ax) / (2 * ax) : 1;
    if (*bx > 4 || *by > 4)
        *bx = *by = 1;
}

/* Zvacsenie obrazu w x h (uz s opravenym tvarom bodov) na monitore mw x mh: pick 1 az 3 je volba pouzivatela,
   0 je MAX = najvacsi cely nasobok, ktory sa na monitor zmesti. Obraz vacsi nez monitor ostava 1:1. */
int layout_zoom(int pick, int w, int h, int mw, int mh)
{
    int most = imax(imin(mw / w, mh / h), 1);
    return pick == 0 ? most : imin(pick, most);
}

/* Box okna Amigy, ktore lave tlacidlo prave drzi za listu alebo gadget velkosti (do box, vrati jeho dlzku),
   inak 0. hit = co Amiga poslala po stlaceni (n cisel: jej kurzor x, y, box okna a pri gadgete velkosti jeho
   medze), gx, gy = kde islo tlacidlo dole. Odpoved patri tomuto stlaceniu, ked jej kurzor lezi pri mieste
   stlacenia (kurzor Amigy dojde na 2 body; stara odpoved ma ine miesto). */
int layout_held(const int *hit, int n, int gx, int gy, int buttons, int *box)
{
    if ((buttons & 0x4000) == 0 || !hit || n < 2 || abs(hit[0] - gx) > 2 || abs(hit[1] - gy) > 2)
        return 0;
    memcpy(box, hit + 2, (n - 2) * sizeof *box);
    return n - 2;
}

/* Obrys tahaneho okna (lavy, horny okraj, sirka, vyska) do out. box = to iste pri stlaceni (n = 4), za nim medze
   okna, ked tlacidlo drzi gadget velkosti (n = 8). Lista: box posunuty o cestu kurzora z miesta stlacenia, na
   obrazovke w x h ako okno na Amige. Gadget velkosti: lavy horny roh stoji, sirka a vyska narastu o tu cestu,
   v medziach okna a obrazovky. Okno, ktore uz na zaciatku trci, smie ostat, ake je. */
void layout_outline(const int *box, int n, int gx, int gy, int px, int py, int w, int h, int *out)
{
    int left = box[0], top = box[1], bw = box[2], bh = box[3], dx = px - gx, dy = py - gy;
    if (n > 4) {
        out[0] = left;
        out[1] = top;
        out[2] = imin(imax(bw + dx, imin(bw, box[4])), imax(bw, imin(box[6], w - left)));
        out[3] = imin(imax(bh + dy, imin(bh, box[5])), imax(bh, imin(box[7], h - top)));
        return;
    }
    out[0] = imin(imax(left + dx, imin(left, 0)), imax(left, w - bw));
    out[1] = imin(imax(top + dy, imin(top, 0)), imax(top, h - bh));
    out[2] = bw;
    out[3] = bh;
}

/* Udalost mysi, ktora Amige nepatri: mimo obrazu Amigy bez drzaneho tlacidla (s drzanym pokracuje tahanie
   zacate v obraze), alebo pustenie tlacidla bit, ktore Amiga nedostala dole. */
int layout_stray(int inside, int buttons, int bit, int up)
{
    return (!inside && buttons == 0) || (up && (buttons & bit) == 0);
}

/* Odozva do pasika: najmensia z poslednych 4 merani (last je kruh, count = kolko merani uz bolo). Meranie, ktore
   namiesto odpovede zachytilo cudziu zmenu obrazu, je vzdy velke a pasik by nim klamal. */
double layout_lag(const double *last, int count)
{
    double least = last[0];
    for (int i = 1; i < imin(count, 4); i++)
        least = fmin(least, last[i]);
    return least;
}

static int level(double value, double warn, double bad)    /* zaporna = este nezmerana */
{
    return value < 0 ? DIM : value > bad ? BAD : value >= warn ? WARN : GOOD;
}

/* cele cislo, polovica k parnemu ako round() v remotekit.py (printf pri presnej polovici zaokruhluje k parnemu) */
static void ms(char *to, int len, double v)
{
    if (v < 0)
        snprintf(to, len, "-");
    else
        snprintf(to, len, "%.0f ms", v);
}

/* Pasik ako casti (text, farba) do parts, vrati ich pocet: tri hodnoty zafarbene podla hranic a za nimi rada ku
   kazdej cervenej. lag a rtt -1 = este nezmerane: pomlcka, sedou. late = kolko ms caka posledny ping bez odpovede
   (0 = odpoved prisla). Pri cervenom pingu rada k Input lagu nejde, odozvu vtedy brzdi to, co povie rada k pingu:
   pomala odpoved je slaba Wi-Fi, ziadna moze byt aj Amiga, na ktorej stoji AmigaOS. */
int layout_status(double lag, double kbs, double rtt, double late, struct part *parts)
{
    const char *hints[3] = { "AMIGA IS BUSY: CLOSE PROGRAMS", "TOO MUCH MOVING: STOP ANIMATIONS",
                             late != 0 ? "AMIGA IS NOT ANSWERING" : "WEAK WI-FI: MOVE CLOSER" };
    char t[32];
    int n = 3;

    ms(t, sizeof t, lag);
    snprintf(parts[0].text, sizeof parts[0].text, "Input lag: \t%s", t);
    parts[0].colour = level(lag, 150, 400);
    snprintf(parts[1].text, sizeof parts[1].text, "Stream: \t%.0f kB/s", kbs);
    parts[1].colour = level(kbs, 600, 1200);
    ms(t, sizeof t, late != 0 ? late : rtt);
    snprintf(parts[2].text, sizeof parts[2].text, "Network ping: \t%s%s", late != 0 ? "over " : "", t);
    parts[2].colour = late != 0 ? BAD : level(rtt, 150, 500);
    int red[3] = { parts[0].colour == BAD && parts[2].colour != BAD, parts[1].colour == BAD, parts[2].colour == BAD };
    for (int i = 0; i < 3; i++)
        if (red[i]) {
            snprintf(parts[n].text, sizeof parts[n].text, "%s", hints[i]);
            parts[n++].colour = BAD;
        }
    return n;
}
