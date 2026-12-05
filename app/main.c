/* RemoteKIT pre Linux, Mac a Windows:
     remotekit                          uvodne okno: vyber Amigy z miestnej siete alebo zo zapamatanych adries
     remotekit <adresa>[:port]          rovno okno s obrazom Amigy; jeho zavretie ukonci spojenie
     remotekit <adresa> <port>          to iste */
#include "net.h"
#include <SDL.h>

#include "choose.h"
#include "view.h"
#include "wire.h"

#ifdef __APPLE__
void mac_menu(void);                    /* mac.m */
#endif

static void fail(const char *amiga, const char *why)    /* okno aj terminal: appka sa spusta aj z ponuky */
{
    char text[600];
    snprintf(text, sizeof text, "Cannot show the Amiga %s\n\n%s", amiga, why);
    fprintf(stderr, "RemoteKIT: %s\n", text);
    fflush(stderr);                     /* Windows ho v rure drzi, kym appka neskonci: prislo by az po zavreti okna */
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "RemoteKIT", text, NULL);
}

int main(int argc, char **argv)
{
    char amiga[256] = "", entry[300], err[256];
    int port = WIRE_PORT, ask;

    net_init();
    /* Windows: okno aj mys v bodoch obrazovky, mys tak trafi kazdy bod Amigy aj pri mierke nad 100 % */
    SDL_SetHint(SDL_HINT_WINDOWS_DPI_AWARENESS, "permonitorv2");
    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        fprintf(stderr, "RemoteKIT: %s\n", SDL_GetError());
        return 1;
    }
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");    /* zvacsenie bez rozmazania: obraz aj okna na HiDPI */
#ifdef __APPLE__
    mac_menu();
#endif
    if (argc > 1) {                     /* aj "adresa:port", ako v uvodnom okne */
        snprintf(entry, sizeof entry, "%s%s%s", argv[1], argc > 2 ? ":" : "", argc > 2 ? argv[2] : "");
        choose_parse(entry, amiga, sizeof amiga, &port);
        if (argc > 3 || strchr(amiga, ':')) {   /* zly port choose_parse() necha v adrese */
            fail(amiga, "Bad address or port");
            SDL_Quit();
            return 1;
        }
    }
    ask = !amiga[0];                    /* bez adresy uvodne okno, aj s portom */
    for (;;) {
        int to = port;
        if (ask && !choose_ask(port, amiga, sizeof amiga, &to))
            break;
        if (view_run(amiga, to, err, sizeof err) == 0)
            break;
        fail(amiga, err);
        if (!ask) {
            SDL_Quit();
            return 1;
        }
    }
    SDL_Quit();
    return 0;
}
