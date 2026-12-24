/* RemoteKIT pre Linux, Mac a Windows: uvodne okno. Na zalozke Local network su Amigy, ktore
   v miestnej sieti cakaju na spojenie (hlada hned po otvoreni), na zalozke Internet zapamatane adresy (Search
   overi, ktore odpovedaju). Adresa moze mat vlastny port ("adresa:port"): dve Amigy za jednou verejnou adresou
   rozlisi len on. Okno sa kresli do obrazu v pamati v bodoch obrazovky, tym istym pismom ako pasik.
   obmedzenie: mierku berie pri otvoreni; presun na monitor s inou mierkou okno nezmeni.
   obmedzenie: pocas hladania a spajania okno chvilu nereaguje; vlastne vlakno, ked to bude vadit.
   obmedzenie: zoznam neroluje, vidno v nom 11 Amig a 9 adries; rolovanie, ked ich bude viac. */
#include "choose.h"

#include "net.h"
#include <SDL.h>
#include <stdlib.h>

#include "text.h"
#include "view.h"
#include "wire.h"

#define W 440
#define H 270
#define WAIT 600                /* ms na odpovede Amig */
#define ROWS 512
#define ROW_H 16

enum { F_ADDRESS, F_PORT };     /* pole, kde pise klavesnica; po calloc() adresa */

struct row {
    char entry[280], label[340];
};

struct chooser {
    int port, tab, focus, picked;
    struct row rows[2][ROWS];   /* zalozka 0 = miestna siet, 1 = Internet */
    int n[2], sel[2];
    char address[256], number[6];
    char *pick;
    double ui;                  /* mierka: okno sa kresli v bodoch obrazovky, rozmery nizsie su pri 100 % */
    int pw, ph;
    uint32_t *pix;              /* pw x ph */
};

static int last;                /* zalozka, na ktorej sa okno zavrelo: po chybe spojenia sa otvori na nej */
static SDL_Window *win;

static const SDL_Rect tabs[2] = { { 8, 8, 110, 22 }, { 117, 8, 80, 22 } };
static const SDL_Rect page = { 8, 29, 424, 199 }, address = { 72, 192, 128, 20 }, number = { 238, 192, 56, 20 };
static const SDL_Rect add = { 302, 192, 50, 20 }, del = { 358, 192, 66, 20 };
static const SDL_Rect search_rect = { 266, 236, 80, 26 }, connect_rect = { 352, 236, 80, 26 };

static SDL_Rect list(int tab) { SDL_Rect r = { 16, 37, 408, tab == 0 ? 183 : 147 }; return r; }

static int visible(int tab) { return (list(tab).h - 3) / ROW_H; }  /* riadkov, ktore sa zmestia do ramu zoznamu */

static int in(const SDL_Rect *r, int x, int y) { return x >= r->x && x < r->x + r->w && y >= r->y && y < r->y + r->h; }

void choose_parse(const char *entry, char *host, int len, int *port)
{
    const char *at = strrchr(entry, ':');
    size_t digits = at ? strspn(at + 1, "0123456789") : 0;
    long n = digits ? strtol(at + 1, NULL, 10) : 0;
    snprintf(host, len, "%s", entry);
    *port = WIRE_PORT;
    if (at && digits && !at[1 + digits] && n > 0 && n < 65536) {
        snprintf(host, len, "%.*s", (int)(at - entry), entry);
        *port = (int)n;
    }
}

static void entry(char *to, int len, const char *host, int port)
{
    if (port == WIRE_PORT)
        snprintf(to, len, "%s", host);
    else
        snprintf(to, len, "%s:%d", host, port);
}

/* Zapamatane adresy zalozky Internet, jedna na riadok, v priecinku, ktory SDL pre kazdy system urci a zalozi
   (na Windows %APPDATA%\RemoteKIT). */
static void book(char *path, int len)
{
    char *dir = SDL_GetPrefPath("", "RemoteKIT");
    snprintf(path, len, "%s%s", dir ? dir : "", dir ? "internet.txt" : "");
    SDL_free(dir);
}

static void saved(struct chooser *c)
{
    char path[1024], word[280];
    FILE *f;
    book(path, sizeof path);
    if (!(f = fopen(path, "r")))        /* subor este nie je */
        return;
    while (c->n[1] < ROWS && fscanf(f, "%279s", word) == 1)
        snprintf(c->rows[1][c->n[1]++].entry, sizeof word, "%s", word);
    fclose(f);
}

static void save(struct chooser *c)
{
    char path[1024];
    FILE *f;
    book(path, sizeof path);
    if (!(f = fopen(path, "w")))
        return;
    for (int i = 0; i < c->n[1]; i++)
        fprintf(f, "%s\n", c->rows[1][i].entry);
    fclose(f);
}

/* Riadok zoznamu: adresa a k nej velkost obrazovky a meno stroja, ktory na otazku odpovedal. asked = hladalo sa. */
static void label(struct row *r, int asked, int answered, const struct found *f)
{
    if (!asked)
        snprintf(r->label, sizeof r->label, "%s", r->entry);
    else if (!answered)
        snprintf(r->label, sizeof r->label, "%s   no answer", r->entry);
    else
        snprintf(r->label, sizeof r->label, "%s   %dx%d%s%s", r->entry, f->w, f->h, f->name[0] ? "   " : "", f->name);
}

static int byip(const void *a, const void *b)   /* styri cisla s bodkami: poradie po cislach */
{
    struct in_addr x = { 0 }, y = { 0 };
    inet_pton(AF_INET, ((const struct row *)a)->entry, &x);
    inet_pton(AF_INET, ((const struct row *)b)->entry, &y);
    return ntohl(x.s_addr) < ntohl(y.s_addr) ? -1 : ntohl(x.s_addr) > ntohl(y.s_addr);
}

static void find(struct chooser *c, int tab)
{
    static char hosts[4096][16];
    static const char *names[4096];
    static int answered[4096];
    static struct found found[4096];
    SDL_Cursor *wait = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_WAIT), *arrow = SDL_GetCursor();

    SDL_SetCursor(wait);
    if (tab == 0) {
        int n = wire_neighbours(hosts, 4096);
        for (int i = 0; i < n; i++)
            names[i] = hosts[i];
        wire_find(names, n, c->port, WAIT, answered, found);
        c->n[0] = 0;
        for (int i = 0; i < n && c->n[0] < ROWS; i++)
            if (answered[i]) {
                struct row *r = &c->rows[0][c->n[0]++];
                snprintf(r->entry, sizeof r->entry, "%.15s", hosts[i]);
                label(r, 1, 1, &found[i]);
            }
        qsort(c->rows[0], c->n[0], sizeof c->rows[0][0], byip);
    } else {
        static char full[ROWS][280];    /* adresa bez portu */
        static int ports[ROWS], at[ROWS];
        for (int i = 0; i < c->n[1]; i++)       /* otazka ide na port adresy */
            choose_parse(c->rows[1][i].entry, full[i], sizeof full[i], &ports[i]);
        for (int i = 0; i < c->n[1]; i++) {     /* po skupinach s rovnakym portom */
            int g = 0, done = 0;
            for (int j = 0; j < i; j++)
                done |= ports[j] == ports[i];
            if (done)
                continue;
            for (int j = i; j < c->n[1]; j++)
                if (ports[j] == ports[i]) {
                    names[g] = full[j];
                    at[g++] = j;
                }
            wire_find(names, g, ports[i], WAIT, answered, found);
            for (int j = 0; j < g; j++)
                label(&c->rows[1][at[j]], 1, answered[j], &found[j]);
        }
    }
    c->sel[tab] = c->n[tab] > 0 ? 0 : -1;
    SDL_SetCursor(arrow);
    SDL_FreeCursor(wait);
}

/* Obdlznik pri 100 % v bodoch obrazovky; susedne obdlzniky ostanu susedne. */
static SDL_Rect scaled(const struct chooser *c, const SDL_Rect *r)
{
    int x = (int)(r->x * c->ui + 0.5), y = (int)(r->y * c->ui + 0.5);
    SDL_Rect s = { x, y, (int)((r->x + r->w) * c->ui + 0.5) - x, (int)((r->y + r->h) * c->ui + 0.5) - y };
    return s;
}

static void fill(struct chooser *c, const SDL_Rect *r, uint32_t rgb)
{
    SDL_Rect s = scaled(c, r);
    for (int y = SDL_max(s.y, 0); y < SDL_min(s.y + s.h, c->ph); y++)
        for (int x = SDL_max(s.x, 0); x < SDL_min(s.x + s.w, c->pw); x++)
            c->pix[y * c->pw + x] = rgb;
}

static void frame(struct chooser *c, const SDL_Rect *r, uint32_t edge, uint32_t inside)
{
    SDL_Rect i = { r->x + 1, r->y + 1, r->w - 2, r->h - 2 };
    fill(c, r, edge);
    fill(c, &i, inside);
}

/* Text v obdlzniku r, v strede alebo 4 body od laveho okraja. Dlhy text nepresahuje svoj ram: odreze sa koniec,
   pri tail zaciatok (pole, kde pise klavesnica, ukazuje koniec). */
static void caption(struct chooser *c, const SDL_Rect *r, const char *s, uint32_t rgb, int centre, int tail)
{
    char cut[sizeof c->rows[0][0].label];
    SDL_Rect b = scaled(c, r);
    int in = (int)(4 * c->ui + 0.5), n = (int)strlen(s), from = 0, w;
    snprintf(cut, sizeof cut, "%s", s);
    while ((w = text_draw(NULL, 0, 0, 0, 0, cut + from, 0, 0)) > b.w - in && n > from) {
        if (tail)
            from++;
        else
            cut[--n] = 0;
    }
    text_draw(c->pix, c->pw, c->ph, centre ? b.x + (b.w - w) / 2 : b.x + in, b.y + (b.h - text_height()) / 2,
              cut + from, rgb, 0);
}

static void button(struct chooser *c, const SDL_Rect *r, const char *s)
{
    frame(c, r, 0xADADAD, 0xE1E1E1);
    caption(c, r, s, 0, 1, 0);
}

static void field(struct chooser *c, const SDL_Rect *r, const char *s, int focus)
{
    char shown[sizeof c->address + 2];
    frame(c, r, focus ? 0x0078D7 : 0x7A7A7A, 0xFFFFFF);
    snprintf(shown, sizeof shown, "%s%s", s, focus ? "_" : "");     /* koniec textu, kde pise klavesnica */
    caption(c, r, shown, 0, 0, 1);
}

/* Kde v okne lezi obraz uvodneho okna, v bodoch renderera: v strede (vacsie okno od spravcu okien). Na Macu cez cele
   okno: to ma na monitore s inou mierkou iny pocet bodov a z obrazu z Retiny by ukazalo len prazdny stred. */
static SDL_Rect place(struct chooser *c, SDL_Renderer *ren)
{
    int ow, oh;
    SDL_GetRendererOutputSize(ren, &ow, &oh);
    SDL_Rect r = { (ow - c->pw) / 2, (oh - c->ph) / 2, c->pw, c->ph };
#ifdef __APPLE__
    r = (SDL_Rect){ 0, 0, ow, oh };
#endif
    return r;
}

static void draw(struct chooser *c, SDL_Renderer *ren, SDL_Texture *tex)
{
    const char *titles[2] = { "Local network", "Internet" };
    SDL_Rect l = list(c->tab);
    fill(c, &(SDL_Rect){ 0, 0, W, H }, 0xF0F0F0);
    frame(c, &page, 0xD9D9D9, 0xFFFFFF);
    for (int i = 0; i < 2; i++) {
        SDL_Rect t = tabs[i];
        if (i != c->tab)
            t.y += 2, t.h -= 2;
        frame(c, &t, 0xD9D9D9, i == c->tab ? 0xFFFFFF : 0xF0F0F0);
        caption(c, &t, titles[i], 0, 1, 0);
    }
    fill(c, &(SDL_Rect){ tabs[c->tab].x + 1, page.y, tabs[c->tab].w - 2, 1 }, 0xFFFFFF);
    frame(c, &l, 0x828790, 0xFFFFFF);
    for (int i = 0; i < visible(c->tab); i++) {
        SDL_Rect r = { l.x + 2, l.y + 2 + i * ROW_H, l.w - 4, ROW_H };
        if (i < c->n[c->tab] && i == c->sel[c->tab])
            fill(c, &r, 0x0078D7);
        if (i < c->n[c->tab])
            caption(c, &r, c->rows[c->tab][i].label, i == c->sel[c->tab] ? 0xFFFFFF : 0, 0, 0);
        else if (i == 0 && c->tab == 0)
            caption(c, &r, "No Amiga found", 0, 0, 0);
    }
    if (c->tab == 1) {
        caption(c, &(SDL_Rect){ 16, address.y, 56, address.h }, "Address", 0, 0, 0);
        field(c, &address, c->address, c->focus == F_ADDRESS);
        caption(c, &(SDL_Rect){ 202, number.y, 36, number.h }, "Port", 0, 0, 0);
        field(c, &number, c->number, c->focus == F_PORT);
        button(c, &add, "Add");
        button(c, &del, "Remove");
    }
    button(c, &search_rect, "Search");
    button(c, &connect_rect, "Connect");
    SDL_UpdateTexture(tex, NULL, c->pix, c->pw * 4);
    SDL_Rect to = place(c, ren);
    SDL_SetRenderDrawColor(ren, 0xF0, 0xF0, 0xF0, 0xFF);   /* okraj okolo obrazu farbou jeho pozadia */
    SDL_RenderClear(ren);
    SDL_RenderCopy(ren, tex, NULL, &to);
    SDL_RenderPresent(ren);
}

static void plus(struct chooser *c)
{
    char typed[256], host[280], e[280];
    int own, i = 0, n = atoi(c->number);
    snprintf(typed, sizeof typed, "%s", c->address);
    c->address[0] = 0;
    if (!typed[0])
        return;
    choose_parse(typed, host, sizeof host, &own);
    entry(e, sizeof e, typed, n > 0 && n < 65536 ? n : c->port);
    if (strcmp(host, typed) != 0)       /* adresa napisana aj s portom plati tak */
        snprintf(e, sizeof e, "%s", typed);
    while (i < c->n[1] && strcmp(c->rows[1][i].entry, e) != 0)
        i++;
    if (i == c->n[1] && i < ROWS) {
        snprintf(c->rows[1][c->n[1]++].entry, sizeof e, "%s", e);
        save(c);
    }
    for (int j = 0; j < c->n[1]; j++)
        label(&c->rows[1][j], 0, 0, NULL);
    c->sel[1] = i < c->n[1] ? i : -1;
}

static void minus(struct chooser *c)
{
    int at = c->sel[1];
    if (at < 0 || at >= c->n[1])
        return;
    memmove(&c->rows[1][at], &c->rows[1][at + 1], (c->n[1] - at - 1) * sizeof c->rows[1][0]);
    c->n[1]--;
    save(c);
    for (int j = 0; j < c->n[1]; j++)
        label(&c->rows[1][j], 0, 0, NULL);
    c->sel[1] = c->n[1] > 0 ? 0 : -1;
}

static void go(struct chooser *c)
{
    if (c->tab == 1 && c->address[0])
        plus(c);                        /* napisanu adresu netreba najprv pridavat */
    int at = c->sel[c->tab];
    if (at >= 0 && at < c->n[c->tab]) {
        if (c->tab == 0)
            entry(c->pick, 280, c->rows[0][at].entry, c->port);
        else
            snprintf(c->pick, 280, "%s", c->rows[1][at].entry);
        c->picked = 1;
    }
}

static void type(struct chooser *c, const char *s)
{
    char *to = c->focus == F_PORT ? c->number : c->address;
    size_t room = c->focus == F_PORT ? sizeof c->number : sizeof c->address;
    for (size_t n = strlen(to); *s; s++)    /* medzera v adrese by ju v subore rozdelila na dve */
        if ((c->focus == F_PORT ? *s >= '0' && *s <= '9' : *s > ' ' && *s < 127) && n + 1 < room) {
            to[n++] = *s;
            to[n] = 0;
        }
}

int choose_ask(int port, char *host, int len, int *to)
{
    struct chooser *c = calloc(1, sizeof *c);
    char pick[280] = "";
    win = c ? SDL_CreateWindow("RemoteKIT", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, W, H,
                               SDL_WINDOW_ALLOW_HIGHDPI | SDL_WINDOW_HIDDEN) : NULL;
    SDL_Renderer *ren = win ? SDL_CreateRenderer(win, -1, 0) : NULL;
    SDL_Texture *tex = NULL;
    int open = 0, searched = 0;

    if (win)
        view_icon(win);

    if (ren) {                          /* okno v bodoch obrazovky podla mierky monitora, az potom ho ukaze */
        int ow, oh, ww, wh;
        SDL_GetRendererOutputSize(ren, &ow, &oh);
        SDL_GetWindowSize(win, &ww, &wh);
        c->ui = view_ui(win, ww > 0 ? (double)ow / ww : 1);
        c->pw = (int)(W * c->ui + 0.5);
        c->ph = (int)(H * c->ui + 0.5);
        text_font((int)(12 * c->ui + 0.5));
        c->pix = malloc((size_t)c->pw * c->ph * 4);
        tex = c->pix ? SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGB888, SDL_TEXTUREACCESS_STREAMING, c->pw, c->ph) : NULL;
        open = tex != NULL;
        SDL_SetWindowSize(win, (c->pw * ww + ow - 1) / ow, (c->ph * wh + oh - 1) / oh);
        SDL_SetWindowPosition(win, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
        if (open)
            view_show(win);
    }
    if (c) {
        c->port = port;
        c->tab = last;
        c->pick = pick;
        c->sel[0] = c->sel[1] = -1;
        snprintf(c->number, sizeof c->number, "%d", port);
        saved(c);
        for (int j = 0; j < c->n[1]; j++)
            label(&c->rows[1][j], 0, 0, NULL);
        c->sel[1] = c->n[1] > 0 ? 0 : -1;
    }
    SDL_StartTextInput();
    while (open && !c->picked) {
        SDL_Event e;
        draw(c, ren, tex);
        if (!searched) {                /* miestna siet hned, ako sa okno ukaze */
            searched = 1;
            find(c, 0);
            continue;
        }
        if (!SDL_WaitEvent(&e))
            break;
        if (e.type == SDL_QUIT)         /* aj krizik: SDL ho posle, ked sa zatvara posledne okno */
            open = 0;
        else if (e.type == SDL_TEXTINPUT && c->tab == 1)
            type(c, e.text.text);
        else if (e.type == SDL_KEYUP && (e.key.keysym.sym == SDLK_RETURN || e.key.keysym.sym == SDLK_KP_ENTER))
            go(c);                      /* aj z pola adresy; az pustenie: drzany Enter by sa v okne s obrazom opakoval Amige */
        else if (e.type == SDL_KEYDOWN) {
            SDL_Keycode k = e.key.keysym.sym;
            char *f = c->focus == F_PORT ? c->number : c->address;
            if (k == SDLK_BACKSPACE && c->tab == 1 && f[0])
                f[strlen(f) - 1] = 0;
            else if (k == SDLK_TAB && c->tab == 1)
                c->focus = c->focus == F_ADDRESS ? F_PORT : F_ADDRESS;
            else if ((k == SDLK_DOWN || k == SDLK_UP) && c->n[c->tab] > 0)
                c->sel[c->tab] = SDL_clamp(c->sel[c->tab] + (k == SDLK_DOWN ? 1 : -1), 0,
                                           SDL_min(c->n[c->tab], visible(c->tab)) - 1);
        } else if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT) {
            /* az pustenie: so stlacenym by X11 drzalo mys celej plochy, kym sa appka spaja, a pustenie by sa stratilo */
            int x = e.button.x, y = e.button.y, ww, wh, ow, oh;
            SDL_Rect l = list(c->tab), to = place(c, ren);
            SDL_GetWindowSize(win, &ww, &wh);   /* body okna na body renderera, potom na body obrazu */
            SDL_GetRendererOutputSize(ren, &ow, &oh);
            x = (x * ow / (ww ? ww : ow) - to.x) * W / to.w;
            y = (y * oh / (wh ? wh : oh) - to.y) * H / to.h;
            for (int i = 0; i < 2; i++)
                if (in(&tabs[i], x, y))
                    c->tab = i;
            if (in(&l, x, y)) {
                int at = (y - l.y - 2) / ROW_H;
                if (at < c->n[c->tab] && at < visible(c->tab)) {
                    c->sel[c->tab] = at;
                    if (e.button.clicks == 2)
                        go(c);
                }
            } else if (in(&search_rect, x, y))
                find(c, c->tab);
            else if (in(&connect_rect, x, y))
                go(c);
            else if (c->tab == 1 && in(&add, x, y))
                plus(c);
            else if (c->tab == 1 && in(&del, x, y))
                minus(c);
            else if (c->tab == 1 && in(&address, x, y))
                c->focus = F_ADDRESS;
            else if (c->tab == 1 && in(&number, x, y))
                c->focus = F_PORT;
        }
    }
    SDL_StopTextInput();
    int picked = tex ? c->picked : -1;
    if (c)
        last = c->tab;
    if (picked > 0)
        SDL_SetCursor(SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_WAIT));
    if (c)
        free(c->pix);
    free(c);
    choose_parse(pick, host, len, to);
    return picked;
}

void choose_close(void)
{
    /* Co prislo pocas spajania, patri este tomuto oknu: Windows by klik dal oknu, ktore je pod kurzorom az pri vybere.
     * Drzane tlacidlo pocka na pustenie, najviac 1 s: bez neho by na X11 neplatil prvy klik v okne s obrazom. */
    for (int i = 0; i < 100 && (SDL_PumpEvents(), SDL_GetMouseState(NULL, NULL)); i++)
        SDL_Delay(10);
    SDL_FreeCursor(SDL_GetCursor());            /* hodiny; sipku systemu SDL neuvolni */
    SDL_DestroyRenderer(SDL_GetRenderer(win));  /* aj jeho textury */
    SDL_DestroyWindow(win);
    win = NULL;
    SDL_FlushEvents(SDL_KEYDOWN, SDL_MOUSEWHEEL);   /* okno s obrazom by ich poslalo Amige; zavretie okna ostane */
}
