/* RemoteKIT pre Linux, Mac a Windows: okno so zivym obrazom Amigy a s jej ovladanim (view.c). */
#ifndef VIEW_H
#define VIEW_H

#include <SDL.h>

/* Mierka pisma a ovladacich prvkov (1 = 100 %): scale (body renderera na bod okna), na Windows DPI monitora / 96,
   lebo tam su okno aj renderer v bodoch obrazovky. Aj pre uvodne okno. */
double view_ui(SDL_Window *win, double scale);

/* Ikona okna na Linuxe (Windows a Mac ju beru zo suboru programu). Aj pre uvodne okno. */
void view_icon(SDL_Window *win);

/* Spoji sa s Amigou, otvori okno a vrati sa, ked ho pouzivatel zavrie: 0, alebo -1 s dovodom v err, ked sa
   spojit alebo okno otvorit nedalo. SDL_Init(SDL_INIT_VIDEO) uz musi byt za sebou. */
int view_run(const char *host, int port, char *err, int len);

#endif
