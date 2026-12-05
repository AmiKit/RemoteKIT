/* Skuska protokolu bez okna (feedtest.py ju pusta proti falosnej Amige z pview.py):
     feedtest <adresa> <port> <sekund>      prijme obraz a vypise spravy a odtlacok obrazu
     feedtest find <port> <adresa>...       vypise, ktore adresy odpovedali na otazku po UDP
     feedtest full <adresa> <port>          posiela vstup Amige, ktora necita, kym ho soket berie (najviac 4 MB:
                                            macOS ho do jadra berie aj desiatky MB) */
#include "../wire.h"

#include "../net.h"
#include <stdlib.h>
#include <zlib.h>

struct state {
    int s, passes, rects;
    long long ms, start;
    uint32_t *frame;
};

/* Cierny obraz obrazovky d; aj obrazovka bez bodov ma kam ukazovat. */
static uint32_t *screen(void *ctx, const struct display *d)
{
    struct state *st = ctx;
    printf("display %dx%d kind %d flags %d [%s]\n", d->w, d->h, d->kind, d->flags, d->title);
    free(st->frame);
    return st->frame = calloc((size_t)d->w * d->h + 1, 4);
}

static void rect(void *ctx, int x, int y, int w, int h)
{
    (void)x, (void)y, (void)w, (void)h;
    ((struct state *)ctx)->rects++;
}

static void echo(void *ctx, int x, int y)
{
    (void)ctx;
    printf("echo %d %d\n", x, y);
}

static void bar(void *ctx, const int *hit, int n)
{
    (void)ctx;
    printf("bar");
    for (int i = 0; i < n; i++)
        printf(" %d", hit[i]);
    printf("\n");
}

static void pass(void *ctx, int tiles, int bytes, int ms)
{
    struct state *st = ctx;
    (void)ms;
    st->passes++;
    if (tiles > 0)
        printf("pass %d tiles %s bytes\n", tiles, bytes > 0 ? "with" : "without");
    if (net_ms() - st->start >= st->ms)
        shutdown(st->s, SHUT_RDWR);     /* koniec skusky: wire_run sa vrati ako pri konci spojenia */
}

int main(int argc, char **argv)
{
    char err[200];
    struct display d;
    struct state st = { 0 };
    struct wire_calls calls = { &st, screen, rect, echo, bar, pass };

    net_init();
    if (argc > 2 && strcmp(argv[1], "find") == 0) {
        int n = argc - 3, *answered = calloc(n + 1, sizeof *answered);
        struct found *found = calloc(n + 1, sizeof *found);
        wire_find((const char *const *)argv + 3, n, atoi(argv[2]), 600, answered, found);
        for (int i = 0; i < n; i++)
            if (answered[i])
                printf("found %s %dx%d [%s]\n", argv[3 + i], found[i].w, found[i].h, found[i].name);
        return 0;
    }
    if (argc == 4 && strcmp(argv[1], "full") == 0) {    /* sendnow z okna nesmie cakat, kym Amiga zase cita */
        static const char in[8];
        long long total = 0, worst = 0;
        int s = wire_connect(argv[2], atoi(argv[3]), &d, err, sizeof err), r = 0, e = 0;
        if (s < 0)
            fprintf(stderr, "%s\n", err);
        while (s >= 0 && total < 4 << 20) {
            long long t = net_ms();
            r = sendnow(s, in, sizeof in);
            e = r < 0 ? neterr() : 0;
            t = net_ms() - t;
            worst = t > worst ? t : worst;
            if (r < 0)
                break;
            total += r;
        }
        printf("full after %lld B worst %lld ms\n", total, worst);
        return total >= 4 << 20 || (r < 0 && (e == EWOULDBLOCK || e == EAGAIN || e == ENOBUFS)) ? 0 : 3;
    }
    if (argc != 4)
        return 1;
    st.ms = (long long)(atof(argv[3]) * 1000);
    st.start = net_ms();
    st.s = wire_connect(argv[1], atoi(argv[2]), &d, err, sizeof err);
    if (st.s < 0) {
        fprintf(stderr, "%s: %s\n", st.s == WIRE_BAD ? "InvalidDataException" : "IOException", err);
        return 2;
    }
    st.frame = calloc((size_t)d.w * d.h + 1, 4);
    if (wire_run(st.s, &d, st.frame, &calls, err, sizeof err) == WIRE_BAD) {
        fprintf(stderr, "InvalidDataException: %s\n", err);
        return 2;
    }
    printf("screen %dx%d fmt %d rects %d passes %s crc %08lx kind %d depth %d stride %d aspect %d:%d [%s]\n", d.w, d.h,
           d.fmt, st.rects, st.passes > 0 ? "yes" : "no", crc32_z(0, (const Bytef *)st.frame, (size_t)d.w * d.h * 4),
           d.kind, d.depth, d.stride, d.ax, d.ay, d.title);
    return 0;
}
