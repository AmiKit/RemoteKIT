/* RemoteKIT pre Linux, Mac a Windows: protokol, spojenie a hladanie Amig (popis vo wire.h). */
#include "wire.h"

#include "net.h"
#include <stdlib.h>
#include <zlib.h>

#define QUIET 30000     /* ms ticha, po ktorych je Amiga prec; rovnako dlho caka ona na okno */
#define DIAL 5000       /* ms na spojenie a hlavicku: adresu, ktora neodpoveda, by system skusal dlhsie */

/* pixfmt CyberGraphX s 2 bajtmi na bod: 1 = slovo s nizsim bajtom prvym, potom posun a pocet bitov cervenej,
   zelenej a modrej */
static const int words[9][7] = {
    { 0 }, { 0, 10, 5, 5, 5, 0, 5 }, { 0, 0, 5, 5, 5, 10, 5 }, { 1, 10, 5, 5, 5, 0, 5 }, { 1, 0, 5, 5, 5, 10, 5 },
    { 0, 11, 5, 5, 6, 0, 5 }, { 0, 0, 5, 5, 6, 11, 5 }, { 1, 11, 5, 5, 6, 0, 5 }, { 1, 0, 5, 5, 6, 11, 5 },
};

static int be16(const unsigned char *b) { return b[0] << 8 | b[1]; }

static int fail(char *err, int len, int code, const char *why)
{
    snprintf(err, len, "%s", why);
    return code;
}

/* bajtov jedneho riadku v sprave o riadkoch */
static long long rowsize(const struct display *d) { return (long long)d->stride * (d->kind == KIND_PLANAR ? d->depth : 1); }

/* ide po dlazdiciach s behmi: stvrty bajt bodu je nevyuzity */
int display_runs(const struct display *d)
{
    return d->kind == KIND_CHUNKY && d->depth == 4 && (d->fmt == 12 || d->fmt == 13);
}

/* body su cisla farieb z palety */
int display_indexed(const struct display *d)
{
    return d->kind == KIND_PLANAR || (d->kind == KIND_CHUNKY && d->depth == 1);
}

/* Vie appka z tejto obrazovky zlozit obraz? Necitatelnu (HAM, neznamy format) len ohlasi jej nazvom. */
int display_readable(const struct display *d)
{
    if (d->kind == KIND_PLANAR)
        return d->depth >= 1 && d->depth <= 8 && d->stride * 8 >= d->w;
    int fits = d->kind == KIND_CHUNKY && d->stride >= d->w * d->depth;
    return display_runs(d) || (fits && ((d->depth == 1 && d->fmt == 0) || (d->depth == 2 && d->fmt >= 1 && d->fmt <= 8) ||
                                        (d->depth == 3 && (d->fmt == 9 || d->fmt == 10)) || (d->depth == 4 && d->fmt == 11)));
}

static void parse(struct display *d, const unsigned char *b)
{
    d->w = be16(b);
    d->h = be16(b + 2);
    d->kind = b[4];
    d->depth = b[5];
    d->fmt = b[6];
    d->flags = b[7];
    d->stride = be16(b + 8);
    d->ax = b[10];
    d->ay = b[11];
    memcpy(d->title, b + 12, 32);
    d->title[32] = 0;
}

/* n bajtov zo soketu: 1, WIRE_IO pri konci spojenia alebo tichu s dovodom v err */
static int receive(int s, unsigned char *b, int n, char *err, int len)
{
    int got = 0;
    while (got < n) {
        int r = (int)recv(s, (void *)(b + got), n - got, 0), e = r < 0 ? neterr() : 0;
        if (r > 0)
            got += r;
        else if (e == EINTR)
            continue;
        else if (e == EAGAIN || e == EWOULDBLOCK)           /* spojenie prijal niekto, kto mlci */
            return fail(err, len, WIRE_IO, "the Amiga is not answering");
        else
            return fail(err, len, WIRE_IO, "connection closed");
    }
    return 1;
}

/* Starsi RemoteKIT (protokol v3) ma v hlavicke len velkost a pixfmt 32-bitovej obrazovky a ina uz po nej nepride. */
int wire_connect(const char *host, int port, struct display *d, char *err, int len)
{
    struct addrinfo hints, *res;
    char service[8];
    unsigned char head[DISPLAY_SIZE];
    int s, e = 0, one = 1;
    socklen_t elen = sizeof e;

    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    snprintf(service, sizeof service, "%d", port);
    if (getaddrinfo(host, service, &hints, &res) != 0)
        return fail(err, len, WIRE_IO, "address not found");
    s = (int)socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) {
        freeaddrinfo(res);
        net_why(neterr(), err, len);
        return WIRE_IO;
    }
    nonblock(s, 1);
    if (connect(s, res->ai_addr, (int)res->ai_addrlen) < 0 && (e = neterr()) == EWOULDBLOCK)
        e = EINPROGRESS;                /* Winsock tak hlasi spojenie, ktore sa nadvazuje */
    if (e == EINPROGRESS)
        e = 0;
    freeaddrinfo(res);
    if (!e) {
        struct pollfd p = { s, POLLOUT, 0 };
        if (poll(&p, 1, DIAL) <= 0) {
            closesocket(s);
            return fail(err, len, WIRE_IO, "the Amiga is not answering");
        }
        getsockopt(s, SOL_SOCKET, SO_ERROR, (void *)&e, &elen);
    }
    if (e) {
        closesocket(s);
        net_why(e, err, len);
        return WIRE_IO;
    }
    nonblock(s, 0);
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (void *)&one, sizeof one);
    recvtimeout(s, DIAL);               /* hlavicku posiela Amiga hned po spojeni */
    int r = receive(s, head, 4, err, len);
    if (r == 1 && memcmp(head, "PLK3", 4) == 0) {
        r = receive(s, head, 20, err, len);
        memset(d, 0, sizeof *d);
        d->w = be16(head + 2);
        d->h = be16(head + 6);
        d->kind = KIND_CHUNKY;
        d->depth = 4;
        d->fmt = head[15];
        d->stride = d->w * 4;
        d->ax = d->ay = 1;
        if (r == 1 && (be16(head) || be16(head + 4) || be16(head + 8) || be16(head + 10) != 4 || !d->w || !d->h))
            r = fail(err, len, WIRE_BAD, "unexpected header, this is not RemoteKIT");
    } else if (r == 1 && memcmp(head, "PLK4", 4) == 0) {
        r = receive(s, head, DISPLAY_SIZE, err, len);
        parse(d, head);
    } else if (r == 1)
        r = fail(err, len, WIRE_BAD, "unexpected header, this is not RemoteKIT");
    if (r != 1) {
        closesocket(s);
        return r;
    }
    recvtimeout(s, QUIET);
    return s;
}

/* Riadky zo spravy o riadkoch do obrazu: count riadkov od riadku y. Bitplany a 8 bitov cez paletu pal (cisla
   farieb si pamata index, aby sa obraz dal prefarbit), ostatne podla formatu bodov. */
static void rows(const struct display *d, const unsigned char *data, int y, int count, uint32_t *frame,
                 unsigned char *index, const uint32_t *pal)
{
    int w = d->w, size = (int)rowsize(d);
    const int *f = d->kind == KIND_CHUNKY && d->depth == 2 ? words[d->fmt] : NULL;
    int r0 = d->fmt == 9 ? 0 : d->fmt == 10 ? 2 : 1;    /* 3 a 4 bajty na bod: kde lezi cervena; modra je na druhom konci */
    int g = d->fmt == 11 ? 2 : 1, b = d->fmt == 9 ? 2 : d->fmt == 10 ? 0 : 3;

    for (int r = 0; r < count; r++) {
        const unsigned char *at = data + (long long)r * size;
        uint32_t *to = frame + (long long)(y + r) * w;
        unsigned char *ix = index + (long long)(y + r) * w;
        for (int x = 0; x < w; x++)
            if (d->kind == KIND_PLANAR) {       /* bod x: bit 7 - x % 8 bajtu x / 8 kazdej roviny */
                int v = 0;
                for (int p = 0; p < d->depth; p++)
                    v |= (at[p * d->stride + (x >> 3)] >> (7 - (x & 7)) & 1) << p;
                ix[x] = v;
                to[x] = pal[v];
            } else if (d->depth == 1) {
                ix[x] = at[x];
                to[x] = pal[at[x]];
            } else if (d->depth == 2) {         /* 5 alebo 6 bitov farby na 8 opakovanim hornych bitov */
                int v = f[0] == 0 ? at[x * 2] << 8 | at[x * 2 + 1] : at[x * 2 + 1] << 8 | at[x * 2];
                uint32_t px = 0;
                for (int i = 0; i < 3; i++) {
                    int bits = f[2 + i * 2], c = v >> f[1 + i * 2] & ((1 << bits) - 1);
                    px = px << 8 | (uint32_t)(c << (8 - bits) | c >> (2 * bits - 8));
                }
                to[x] = px;
            } else {
                const unsigned char *o = at + x * d->depth;
                to[x] = (uint32_t)(o[r0] << 16 | o[g] << 8 | o[b]);
            }
    }
}

/* Rozbalovanie prudu zo siete: jeden prud deflate bez obalu na cele spojenie. count = bajty zo siete. */
struct zin {
    int s, count;
    z_stream z;
    unsigned char in[65536];
};

/* n rozbalenych bajtov: 1, 0 pri konci spojenia (aj tichom a zavretim soketu), WIRE_BAD pri zlych datach */
static int zread(struct zin *r, unsigned char *b, int n)
{
    r->z.next_out = b;
    r->z.avail_out = n;
    while (r->z.avail_out > 0) {
        if (r->z.avail_in == 0) {
            int got = (int)recv(r->s, (void *)r->in, sizeof r->in, 0);
            if (got < 0 && neterr() == EINTR)
                continue;
            if (got <= 0)
                return 0;
            r->count += got;
            r->z.next_in = r->in;
            r->z.avail_in = got;
        }
        int e = inflate(&r->z, Z_NO_FLUSH);
        if (e == Z_STREAM_END)
            return r->z.avail_out == 0;
        if (e != Z_OK && e != Z_BUF_ERROR)
            return WIRE_BAD;
    }
    return 1;
}

static int run(struct zin *z, struct display *d, uint32_t *frame, const struct wire_calls *c, char *err, int len,
               unsigned char *data, unsigned char **index, uint32_t *pal)
{
    unsigned char m[8];
    int r;

    for (;;) {
        if ((r = zread(z, m, 8)) != 1)
            return r;
        int x = be16(m), y = be16(m + 2), tw = m[4], th = m[5], n = be16(m + 6), w = d->w, h = d->h;
        if (tw == 0 && th != 0) {
            if ((r = zread(z, data, n * 4)) != 1)   /* neznamu spravu aj s datami preskoci */
                return r;
            if (th == 1 && c->echo)
                c->echo(c->ctx, x, y);
            else if ((th == 2 || th == 3) && c->bar) {
                int hit[10];
                if (n != (th == 2 ? 2 : 4)) {
                    snprintf(err, len, "bad message: window box with %d bytes", n * 4);
                    return WIRE_BAD;
                }
                hit[0] = x;
                hit[1] = y;
                for (int i = 0; i < n * 2; i++)     /* box so znamienkom, medze okna bez */
                    hit[2 + i] = i < 4 ? (int16_t)be16(data + i * 2) : be16(data + i * 2);
                c->bar(c->ctx, hit, 2 + n * 2);
            } else if (th == 4) {
                if (n * 4 != DISPLAY_SIZE) {
                    snprintf(err, len, "bad message: screen with %d bytes", n * 4);
                    return WIRE_BAD;
                }
                if (!c->screen)
                    return fail(err, len, WIRE_BAD, "the Amiga shows another screen now");
                parse(d, data);
                free(*index);
                *index = calloc((size_t)d->w * d->h + 1, 1);
                if (!*index || !(frame = c->screen(c->ctx, d)))
                    return fail(err, len, WIRE_BAD, "bad screen: no memory for its picture");
            } else if (th == 5) {
                if (!display_readable(d) || display_runs(d) || x == 0 || y + x > h || (long long)n * 4 != (long long)x * rowsize(d)) {
                    snprintf(err, len, "bad message: %d rows at %d, %d bytes", x, y, n * 4);
                    return WIRE_BAD;
                }
                rows(d, data, y, x, frame, *index, pal);
                if (c->rect)
                    c->rect(c->ctx, 0, y, w, x);
            } else if (th == 6) {
                if (x + n > 256) {
                    snprintf(err, len, "bad message: %d colours from %d", n, x);
                    return WIRE_BAD;
                }
                for (int i = 0; i < n; i++)     /* farba 0x00RRGGBB je aj bod obrazu */
                    pal[x + i] = (uint32_t)(data[i * 4 + 1] << 16 | data[i * 4 + 2] << 8 | data[i * 4 + 3]);
                if (display_readable(d) && display_indexed(d)) {    /* obraz znova z cisel farieb */
                    for (long long i = 0; i < (long long)w * h; i++)
                        frame[i] = pal[(*index)[i]];
                    if (c->rect)
                        c->rect(c->ctx, 0, 0, w, h);
                }
            }
            continue;
        }
        if (tw == 0) {
            if (c->pass)
                c->pass(c->ctx, x, z->count, y);
            z->count = 0;
            continue;
        }
        if (!display_runs(d) || th == 0 || n == 0 || n > tw * th || x + tw > w || y + th > h) {
            snprintf(err, len, "bad message: %dx%d at %d,%d, %d runs", tw, th, x, y, n);
            return WIRE_BAD;
        }
        if ((r = zread(z, data, n * 4)) != 1)
            return r;
        int total = n, red = d->fmt == 13 ? 0 : 2;     /* RGBA: cervena a modra naopak nez v BGRA */
        for (int i = 0; i < n; i++)
            total += data[i * 4 + 3];
        if (total != tw * th) {                 /* pred zapisom: zla sprava nesmie pisat mimo dlazdice */
            snprintf(err, len, "bad tile %dx%d at %d,%d: runs give %d pixels", tw, th, x, y, total);
            return WIRE_BAD;
        }
        uint32_t *row = frame + (long long)y * w + x;
        int col = 0;
        for (int i = 0; i < n; i++) {           /* beh = tri bajty farby a dlzka - 1 */
            uint32_t px = (uint32_t)(data[i * 4 + 2 - red] | data[i * 4 + 1] << 8 | data[i * 4 + red] << 16);
            int left = data[i * 4 + 3] + 1;
            while (left > 0) {
                int k = left < tw - col ? left : tw - col;
                for (int j = 0; j < k; j++)
                    row[col + j] = px;
                col += k;
                left -= k;
                if (col == tw) {
                    col = 0;
                    row += w;
                }
            }
        }
        if (c->rect)
            c->rect(c->ctx, x, y, tw, th);
    }
}

int wire_run(int s, struct display *d, uint32_t *frame, const struct wire_calls *c, char *err, int len)
{
    struct zin *z = calloc(1, sizeof *z);
    unsigned char *data = malloc(4 * 65535), *index = calloc((size_t)d->w * d->h + 1, 1);
    uint32_t pal[256] = { 0 };
    int r = WIRE_BAD;

    snprintf(err, len, "no memory");
    if (z && data && index && inflateInit2(&z->z, -15) == Z_OK) {
        z->s = s;
        r = run(z, d, frame, c, err, len, data, &index, pal);
        if (r == WIRE_BAD && strncmp(err, "bad ", 4) != 0 && strncmp(err, "the ", 4) != 0)
            snprintf(err, len, "bad data from the Amiga");
        inflateEnd(&z->z);
    }
    free(index);
    free(data);
    free(z);
    return r == WIRE_BAD ? r : 0;
}

static int compare(const void *a, const void *b) { return strcmp(a, b); }

/* Siet adresy PC (bez posledneho cisla) do nets, kazdu raz; bez slucky a adries 169.254. */
static void add(char (*nets)[16], int *count, const struct in_addr *in)
{
    char t[16];
    inet_ntop(AF_INET, in, t, sizeof t);
    if (strncmp(t, "127.", 4) == 0 || strncmp(t, "169.254.", 8) == 0)
        return;
    *strrchr(t, '.') = 0;
    for (int i = 0; i < *count; i++)
        if (strcmp(nets[i], t) == 0)
            return;
    strcpy(nets[(*count)++], t);
}

/* shortcut: rata s maskou /24; v sirsej sieti prejde len 254 adries okolo PC. */
int wire_neighbours(char (*hosts)[16], int max)
{
    char nets[64][16];
    int count = 0, n = 0;
#ifdef _WIN32
    /* adresy mena PC, ako ich vrati system (vsetky sietovky) */
    char name[256];
    struct addrinfo hints, *all, *a;
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    if (gethostname(name, sizeof name) != 0 || getaddrinfo(name, NULL, &hints, &all) != 0)
        return 0;
    for (a = all; a && count < 64; a = a->ai_next)
        add(nets, &count, &((struct sockaddr_in *)a->ai_addr)->sin_addr);
    freeaddrinfo(all);
#else
    struct ifaddrs *all, *a;
    if (getifaddrs(&all) != 0)
        return 0;
    for (a = all; a && count < 64; a = a->ifa_next)
        if (a->ifa_addr && a->ifa_addr->sa_family == AF_INET)
            add(nets, &count, &((struct sockaddr_in *)a->ifa_addr)->sin_addr);
    freeifaddrs(all);
#endif
    qsort(nets, count, sizeof nets[0], compare);
    for (int i = 0; i < count; i++)
        for (int j = 1; j < 255 && n < max; j++)
            snprintf(hosts[n++], 16, "%.11s.%d", nets[i], j);   /* najdlhsia siet je 255.255.255 */
    return n;
}

/* Amiga, na ktoru je prave niekto pripojeny, neodpoveda. Kazdej adrese zvlast, nie vsetkym naraz: PC s dvoma
   sietovkami v jednej sieti by spolocnu otazku poslalo len jednou z nich. Otazky na adresy, kde nikto nie je,
   drzi system v rade ARP, kym to po par sekundach nevzda, a soket medzitym nove neberie: preto vacsi buffer
   (system ho zreze na svoj strop a zdvojnasobi, aj tak zoberie celu siet /24 naraz), posiela sa, kym otazky
   berie, a medzitym sa zbieraju odpovede; po DIAL ms sa zvysok adries nepyta. */
int wire_find(const char *const *hosts, int n, int port, int wait, int *answered, struct found *found)
{
    uint32_t *ip = calloc(n + 1, sizeof *ip);   /* adresa, na ktoru otazka isla; 0 = neisla */
    int u = (int)socket(AF_INET, SOCK_DGRAM, 0), count = 0, next = 0, have = 0, big = 1 << 22;
    long long start = net_ms(), end = -1;
    struct sockaddr_in to;

    memset(answered, 0, n * sizeof *answered);
    if (u < 0 || !ip) {
        if (u >= 0)
            closesocket(u);
        free(ip);
        return 0;
    }
    nonblock(u, 1);
    setsockopt(u, SOL_SOCKET, SO_SNDBUF, (void *)&big, sizeof big);
    for (;;) {
        unsigned char b[64];
        struct sockaddr_in from;
        socklen_t flen = sizeof from;
        int full = 0;                           /* Mac: rad rozhrania je plny, POLLOUT by soket hlasil hned */
        for (; next < n; next++, have = 0) {
            if (!have) {
                struct addrinfo hints, *res;
                memset(&hints, 0, sizeof hints);
                hints.ai_family = AF_INET;
                hints.ai_socktype = SOCK_DGRAM;
                if (getaddrinfo(hosts[next], NULL, &hints, &res) != 0)     /* meno bez adresy, preklep v adrese */
                    continue;
                to = *(struct sockaddr_in *)res->ai_addr;
                freeaddrinfo(res);
                to.sin_port = htons(port);
                have = 1;
            }
            int e = sendto(u, "PLK?", 4, 0, (struct sockaddr *)&to, sizeof to) == 4 ? 0 : neterr();
            if (!e)
                ip[next] = to.sin_addr.s_addr;
            else if (e == EAGAIN || e == EWOULDBLOCK || e == ENOBUFS) {
                full = e == ENOBUFS;
                break;                          /* tato adresa este raz, ked soket zase berie */
            }
        }
        long long now = net_ms();
        if (next < n && now - start >= DIAL)
            next = n;
        if (next == n && end < 0)
            end = now + wait;
        long long left = next < n ? start + DIAL - now : end - now;
        struct pollfd p = { u, POLLIN | (next < n && !full ? POLLOUT : 0), 0 };
        if (left <= 0)                          /* vsetky otazky von a cas na odpovede minul */
            break;
        /* aj chybu: Winsock hlasi nedorucitelnu otazku chybou soketu, kym ju recvfrom nevyberie */
        if (poll(&p, 1, full ? 1 : (int)left) <= 0 || !(p.revents & (POLLIN | POLLERR | POLLHUP)))
            continue;
        int got = (int)recvfrom(u, (void *)b, sizeof b, 0, (struct sockaddr *)&from, &flen);
        if (got != 44 || memcmp(b, "PLK!", 4) != 0)
            continue;
        for (int i = 0; i < n; i++)
            if (ip[i] && ip[i] == from.sin_addr.s_addr) {
                found[i].w = be16(b + 4) << 16 | be16(b + 6);
                found[i].h = be16(b + 8) << 16 | be16(b + 10);
                memcpy(found[i].name, b + 12, 32);
                found[i].name[32] = 0;
                if (strcmp(found[i].name, "localhost") == 0)    /* stroj bez mena v nastaveni siete */
                    found[i].name[0] = 0;
                count += !answered[i];
                answered[i] = 1;
            }
    }
    closesocket(u);
    free(ip);
    return count;
}
