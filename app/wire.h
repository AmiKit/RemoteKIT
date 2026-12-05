/* RemoteKIT pre Linux, Mac a Windows: protokoly PLK3 a PLK4 (popis je v hlavicke remotekit.c). Spojenie
   s programom RemoteKIT na Amige, prijem obrazu rovno do pamate, z ktorej kresli okno, a hladanie Amig v sieti.
   Skuska: test/feedtest.py proti dekoderu v pview.py. */
#ifndef WIRE_H
#define WIRE_H

#include <stdint.h>

#define WIRE_PORT 6910
#define DISPLAY_SIZE 44                 /* bajtov popisu obrazovky v hlavicke a v sprave */
enum { KIND_NONE, KIND_CHUNKY, KIND_PLANAR };   /* necitatelna, body za sebou (RTG), bitplany */
enum { WIRE_IO = -1, WIRE_BAD = -2 };           /* koniec spojenia alebo ticho; zle data */

/* Obrazovka Amigy, ako ju popisuje RemoteKIT (struct scrinfo v remotekit.c). depth: bajtov na bod, pri
   bitplanoch pocet rovin; flags bit 0: obrazovku by citat vedela, ale nema na to pamat (kind je KIND_NONE). */
struct display {
    int w, h, kind, depth, fmt, flags, stride, ax, ay;
    char title[33];                     /* Latin-1 */
};

struct found {
    int w, h;
    char name[33];                      /* meno stroja, Latin-1 */
};

/* Volania z wire_run(), hocktore moze byt NULL; ctx dostanu bez zmeny.
     screen   na Amige je vpredu ina obrazovka; vrati pamat na jej obraz (NULL = nie je)
     rect     obdlznik obrazu sa zmenil
     echo     odpoved na ping: kde je kurzor Amigy
     bar      lave tlacidlo islo dole na liste okna (kurzor x, y a box okna) alebo na gadgete velkosti (k tomu
              este medze okna); n = pocet cisel
     pass     koniec prechodu: pocet poslanych dlazdic alebo riadkov, bajty zo siete od predosleho, ms */
struct wire_calls {
    void *ctx;
    uint32_t *(*screen)(void *ctx, const struct display *d);
    void (*rect)(void *ctx, int x, int y, int w, int h);
    void (*echo)(void *ctx, int x, int y);
    void (*bar)(void *ctx, const int *hit, int n);
    void (*pass)(void *ctx, int tiles, int bytes, int ms);
};

int display_readable(const struct display *d);
int display_runs(const struct display *d);
int display_indexed(const struct display *d);

/* Spoji sa s RemoteKITom a precita hlavicku: obrazovku, ktora je na Amige vpredu. Vrati soket, alebo WIRE_IO
   ci WIRE_BAD s dovodom v err. */
int wire_connect(const char *host, int port, struct display *d, char *err, int errlen);

/* Prijima spravy az do konca spojenia a body pise do frame: d->w * d->h bodov 0x00RRGGBB. Vrati 0 pri konci
   spojenia (aj tichom alebo shutdown() soketu z okna), WIRE_BAD pri zlych datach s dovodom v err. */
int wire_run(int s, struct display *d, uint32_t *frame, const struct wire_calls *c, char *err, int errlen);

/* Adresy vsetkych sieti, v ktorych ma toto PC adresu, po jednej v riadku hosts[i] (najviac max). */
int wire_neighbours(char (*hosts)[16], int max);

/* Na ktorych z adries hosts caka RemoteKIT na spojenie: kazdej posle po UDP otazku "PLK?" a wait ms zbiera
   odpovede. answered[i] = 1 a found[i] pre adresu, ktora odpovedala; vrati ich pocet. */
int wire_find(const char *const *hosts, int n, int port, int wait, int *answered, struct found *found);

#endif
