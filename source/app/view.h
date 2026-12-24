/* RemoteKIT pre Linux, Mac a Windows: okno so zivym obrazom Amigy a s jej ovladanim (view.c). */
#ifndef VIEW_H
#define VIEW_H

#include <SDL.h>

#include "wire.h"

/* Mierka pisma a ovladacich prvkov (1 = 100 %): scale (body renderera na bod okna), na Windows DPI monitora / 96,
   lebo tam su okno aj renderer v bodoch obrazovky. Aj pre uvodne okno. */
double view_ui(SDL_Window *win, double scale);

/* Ikona okna na Linuxe (Windows a Mac ju beru zo suboru programu). Aj pre uvodne okno. */
void view_icon(SDL_Window *win);

/* Okno ukaze. Od macOS 14 by ostalo za oknom programu, ktory appku spustil (napr. Terminal), a bez klavesnice.
   Aj pre uvodne okno. */
#ifdef __APPLE__
#define view_show(win) (SDL_ShowWindow(win), SDL_RaiseWindow(win))
#else
#define view_show(win) SDL_ShowWindow(win)
#endif

/* Otvori okno so spojenim s z wire_connect() (first = obrazovka z jeho hlavicky) a vrati sa, ked ho pouzivatel
   zavrie: 0, alebo -1 s dovodom v err, ked sa okno otvorit nedalo. SDL_Init(SDL_INIT_VIDEO) uz musi byt za sebou. */
int view_run(int s, const struct display *first, const char *host, char *err, int len);

#endif
