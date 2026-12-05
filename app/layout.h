/* RemoteKIT pre Linux, Mac a Windows: vypocty okna bez okna samotneho, aby sa dali skusat: kde lezi obraz, jeho
   zvacsenie a tvar bodov, posun vyrezu, obrys tahaneho okna Amigy, komu patri udalost mysi a co je v pasiku.
   Skuska: test/layouttest.py. */
#ifndef LAYOUT_H
#define LAYOUT_H

#define BAR 22          /* vyska pasika s hodnotami pri mierke 100 % */
#define PAN 16          /* body: tak blizko okraja okna sa vyrez posuva, o tolko za tik */
/* farby 0x00BBGGRR ako v remotekit.py: skusky ich porovnavaju */
enum { GOOD = 0x60D060, WARN = 0x00C8F0, BAD = 0x5050FF, DIM = 0x808080, PLAIN = 0xE0E0E0 };

struct part {
    char text[256];      /* tabulator prepina medzi menom hodnoty (biele) a hodnotou (farbou casti) */
    int colour;
};

int layout_fit(int o, int v, int n);
int layout_slide(int o, int c, int v, int n);
void layout_shape(int ax, int ay, int *bx, int *by);
int layout_zoom(int pick, int w, int h, int mw, int mh);
int layout_held(const int *hit, int n, int gx, int gy, int buttons, int *box);
void layout_outline(const int *box, int n, int gx, int gy, int px, int py, int w, int h, int *out);
int layout_stray(int inside, int buttons, int bit, int up);
double layout_lag(const double *last, int count);
int layout_status(double lag, double kbs, double rtt, double late, struct part *parts);

#endif
