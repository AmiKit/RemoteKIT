/* RemoteKIT pre Linux, Mac a Windows:
     remotekit                          uvodne okno: vyber Amigy z miestnej siete alebo zo zapamatanych adries
     remotekit <adresa>[:port]          rovno okno s obrazom Amigy; jeho zavretie ukonci spojenie
     remotekit <adresa> <port>          to iste
   Skonci s 0; s 1 po hlaske o chybe; s 2, ked sa nedalo ukazat ani okno, ani hlaska: povie to ten, kto ju spustil. */
#include "net.h"
#include <SDL.h>

#include "choose.h"
#include "view.h"
#include "wire.h"

#ifdef __APPLE__
void mac_menu(void);                    /* mac.m */
#endif

static int fail(const char *amiga, const char *why)     /* okno aj terminal: appka sa spusta aj z ponuky */
{
    char text[600];
    snprintf(text, sizeof text, "Cannot show the Amiga %s\n\n%s", amiga, why);
    fprintf(stderr, "RemoteKIT: %s\n", text);
    fflush(stderr);                     /* Windows ho v rure drzi, kym appka neskonci: prislo by az po zavreti okna */
    return SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "RemoteKIT", text, NULL) == 0 ? 1 : 2;
}

int main(int argc, char **argv)
{
    char amiga[256] = "", entry[300], err[256];
    int port = WIRE_PORT, ask;

    net_init();
    /* Windows: okno aj mys v bodoch obrazovky, mys tak trafi kazdy bod Amigy aj pri mierke nad 100 % */
    SDL_SetHint(SDL_HINT_WINDOWS_DPI_AWARENESS, "permonitorv2");
    /* Linux, X11 aj Wayland: meno okna pre panel; SDL ho inak berie zo suboru, a appka spustena z pamate ziadny nema */
    SDL_setenv("SDL_VIDEO_X11_WMCLASS", "RemoteKIT", 0);
    /* Linux, X11: SDL rata s hrou a pyta vypnut efekty plochy; KDE by ich vyplo vsetkym oknam, kym je nase otvorene */
    SDL_SetHint(SDL_HINT_VIDEO_X11_NET_WM_BYPASS_COMPOSITOR, "0");
    /* Linux: kto a preco brani zhasnutiu obrazovky, ako to ukaze sprava napajania; inak "My SDL application" a
       "Playing a game" */
    SDL_SetHint(SDL_HINT_APP_NAME, "RemoteKIT");
    SDL_SetHint(SDL_HINT_SCREENSAVER_INHIBIT_ACTIVITY_NAME, "Showing the Amiga screen");
    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        fprintf(stderr, "RemoteKIT: %s\n", SDL_GetError());
        return 2;
    }
    SDL_StopTextInput();                /* SDL ho zapne samo: vstupna metoda systemu (IBus, IME) by si brala klavesy Amigy */
    /* SDL zapne samo aj tieto dve: okno by systemu tvrdilo, ze pretiahnute subory berie. Prestane, az ked su vypnute obe */
    SDL_EventState(SDL_DROPFILE, SDL_DISABLE);
    SDL_EventState(SDL_DROPTEXT, SDL_DISABLE);
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");    /* zvacsenie bez rozmazania: obraz aj okna na HiDPI */
#ifdef __APPLE__
    mac_menu();
#endif
    if (argc > 1) {                     /* aj "adresa:port", ako v uvodnom okne */
        snprintf(entry, sizeof entry, "%s%s%s", argv[1], argc > 2 ? ":" : "", argc > 2 ? argv[2] : "");
        choose_parse(entry, amiga, sizeof amiga, &port);
        if (argc > 3 || strchr(amiga, ':'))     /* zly port choose_parse() necha v adrese */
            return fail(amiga, "Bad address or port");
    }
    ask = !amiga[0];                    /* bez adresy uvodne okno, aj s portom */
    for (;;) {
        struct display first;
        int to = port, r = -1, picked = ask ? choose_ask(port, amiga, sizeof amiga, &to) : 1;
        int s = picked > 0 ? wire_connect(amiga, to, &first, err, sizeof err) : -1;
        choose_close();                 /* az teraz: na Amigu, ktora neodpoveda, sa caka cele sekundy */
        if (SDL_HasEvent(SDL_QUIT))     /* okno zavrete pocas spajania alebo SIGTERM: bez hlasky a bez dalsieho okna */
            break;
        if (s >= 0) {
            r = view_run(s, &first, amiga, err, sizeof err);
            closesocket(s);             /* aj po chybe: s otvorenym soketom by Amiga neprijala dalsie spojenie */
        }
        if (!picked || !r)
            break;
        int code = fail(amiga, picked > 0 ? err : "cannot open the window");
        if (!ask || picked < 0)
            return code;
    }
    /* Bez SDL_Quit(): na X11 by obcas nasla chybu, ze budicek od SDL prisiel uz zavretemu oknu, a Xlib by appku
       ukoncil s kodom 1. Ostatne po appke uprace system. */
    return 0;
}
