/* RemoteKIT pre Linux, Mac a Windows: stav klavesnice a mysi (popis v input.h). */
#include "input.h"

#include <string.h>

#define CAPS 0x62

int input_raw[0x200];
const int input_button[3][2] = { { 0x68, 0x4000 }, { 0x69, 0x2000 }, { 0x6A, 0x1000 } };

static int qual(int raw)        /* klaves Amigy -> IEQUALIFIER_, 0 = ziadny */
{
    static const int q[8] = { 1, 2, 0, 8, 0x10, 0x20, 0x40, 0x80 };
    return raw >= 0x60 && raw <= 0x67 ? q[raw - 0x60] : 0;
}

static int numpad(int raw)
{
    static const unsigned char n[] = { 0x0F, 0x1D, 0x1E, 0x1F, 0x2D, 0x2E, 0x2F, 0x3D, 0x3E, 0x3F, 0x3C, 0x43, 0x4A,
                                       0x5C, 0x5D, 0x5E };
    return memchr(n, raw, sizeof n) != NULL;
}

/* Podla polohy na klavesnici: znak urci keymapa Amigy. */
static void table(void)
{
    static const int pairs[][2] = {
        { 0x01, 0x45 }, { 0x29, 0x00 }, { 0x0E, 0x41 }, { 0x0F, 0x42 }, { 0x1C, 0x44 }, { 0x2B, 0x0D },
        { 0x39, 0x40 }, { 0x3A, 0x62 }, { 0x56, 0x30 },
        { 0x46, 0x5F },                                                                 /* Scroll Lock = Help */
        { 0x1D, 0x63 }, { 0x11D, 0x63 }, { 0x2A, 0x60 }, { 0x36, 0x61 }, { 0x38, 0x64 }, { 0x138, 0x65 },
        { 0x15D, 0x67 },                                                                /* Ctrl, Shift, Alt, Menu */
        { 0x148, 0x4C }, { 0x150, 0x4D }, { 0x14D, 0x4E }, { 0x14B, 0x4F }, { 0x153, 0x46 }, { 0x152, 0x47 },
        { 0x149, 0x48 }, { 0x151, 0x49 }, { 0x147, 0x70 }, { 0x14F, 0x71 },             /* sipky az End */
        { 0x11C, 0x43 }, { 0x135, 0x5C }, { 0x37, 0x5D }, { 0x4A, 0x4A }, { 0x4E, 0x5E }, { 0x53, 0x3C },
        { 0x52, 0x0F },                                                                 /* numericka cast */
    };
    static const int rows[][3] = {      /* prvy scancode, prvy kod Amigy, pocet */
        { 0x4F, 0x1D, 3 }, { 0x4B, 0x2D, 3 }, { 0x47, 0x3D, 3 },                        /* numericke 1-3, 4-6, 7-9 */
        { 0x02, 0x01, 12 }, { 0x10, 0x10, 12 }, { 0x1E, 0x20, 11 }, { 0x2C, 0x31, 10 }, /* 1 az =, Q az ], A az ', Z az / */
        { 0x3B, 0x50, 10 },                                                             /* F1 az F10 */
    };
    for (int i = 0; i < 0x200; i++)
        input_raw[i] = -1;
    for (unsigned i = 0; i < sizeof pairs / sizeof pairs[0]; i++)
        input_raw[pairs[i][0]] = pairs[i][1];
    for (unsigned r = 0; r < sizeof rows / sizeof rows[0]; r++)
        for (int i = 0; i < rows[r][2]; i++)
            input_raw[rows[r][0] + i] = rows[r][1] + i;
}

void input_init(struct input *in, void (*send)(void *, int, int, int, int, int), void *ctx)
{
    memset(in, 0, sizeof *in);
    in->send = send;
    in->ctx = ctx;
    in->atx = -0x7FFFFFFF - 1;          /* ziadna poloha este nebola */
    table();
}

/* Sprava pre RemoteKIT: 8 bajtov, big endian (struct in). */
void input_pack(unsigned char *to, int cls, int code, int x, int y, int qual)
{
    to[0] = cls;
    to[1] = code;
    to[2] = x >> 8;
    to[3] = x;
    to[4] = y >> 8;
    to[5] = y;
    to[6] = qual >> 8;
    to[7] = qual;
}

int input_qualifiers(const struct input *in)
{
    int q = in->caps | in->buttons;
    for (int raw = 0x60; raw <= 0x67; raw++)
        if (in->down[raw])
            q |= qual(raw);
    return q;
}

/* from = klaves PC, -1 = ziadny. Dva klavesy PC na jeden klaves Amigy (lavy a pravy Ctrl, Menu a pravy Win):
   druhe stlacenie je pre Amigu opakovanie a pusti ho az posledny z nich. */
void input_press(struct input *in, int raw, int on, int repeat, int from)
{
    if (from >= 0) {
        int *held = in->held[raw], *n = &in->nheld[raw], at = -1;
        for (int i = 0; i < *n; i++)
            if (held[i] == from)
                at = i;
        if (on) {
            repeat = repeat || *n > 0;
            if (at < 0 && *n < IN_HOLD)
                held[(*n)++] = from;
        } else {
            if (at >= 0)
                held[at] = held[--*n];
            if (*n > 0)
                return;
        }
    }
    if (repeat && (qual(raw) || raw == CAPS))   /* Shift a podobne sa na Amige neopakuju */
        return;
    if (raw == CAPS) {                  /* Caps Lock: klaves Amigy ostava dole, kym svieti */
        if (!on)
            return;
        in->caps ^= 4;
        on = in->caps != 0;
    }
    in->down[raw] = on != 0;
    int q = input_qualifiers(in) | (repeat ? 0x200 : 0) | (numpad(raw) ? 0x100 : 0);
    /* input.device neopakuje klavesy z IND_WRITEEVENT: opakovanie ide ako IEQUALIFIER_REPEAT */
    in->send(in->ctx, IN_KEY, raw | (on ? 0 : 0x80), in->dead[0], in->dead[1], q);
    if (on && raw < 0x60) {
        in->dead[1] = in->dead[0];
        in->dead[0] = raw << 8 | (q & 0xFF);
    }
}

/* Klaves (scancode PC, pustenie, opakovanie). 1 = nove stlacenie, od neho sa meria odozva. */
int input_scancode(struct input *in, int sc, int up, int again)
{
    if (sc < 0 || sc >= 0x200 || input_raw[sc] < 0)
        return 0;
    input_press(in, input_raw[sc], !up, !up && again, sc);
    return !up && !again;
}

/* Klaves Win (vk 0x5B = lava Amiga, 0x5C = prava): 1 = ide na Amigu. seen = system ho uz ma dole (stlaceny pri
   inom okne): take stlacenie aj jeho pustenie patri systemu. */
int input_win(struct input *in, int vk, int up, int seen)
{
    int raw = vk == 0x5B ? 0x66 : 0x67, from = vk << 16, mine = 0;     /* from mimo scancodov */
    for (int i = 0; i < in->nheld[raw]; i++)
        mine |= in->held[raw][i] == from;
    if (up ? !mine : seen)
        return 0;
    input_press(in, raw, !up, 0, from);
    return 1;
}

void input_point(struct input *in, int x, int y)
{
    if (x != in->atx || y != in->aty) {
        in->atx = x;
        in->aty = y;
        in->send(in->ctx, IN_POINTER, 0, x, y, input_qualifiers(in));
    }
}

void input_click(struct input *in, int code, int bit, int on, int x, int y)
{
    input_point(in, x, y);              /* stlacenie plati tam, kde je kurzor prave teraz */
    in->buttons = on ? in->buttons | bit : in->buttons & ~bit;
    in->send(in->ctx, IN_MOUSE, code | (on ? 0 : 0x80), 0, 0, input_qualifiers(in) | 0x8000);  /* IEQUALIFIER_RELATIVEMOUSE */
}

/* Pusti vsetko, co je dole: okno straca fokus alebo sa zatvara a pustenie by uz nevidelo. Bez keys len tlacidla
   mysi (zachytenie mysi vzal niekto iny, klavesy okno vidi dalej). */
void input_release(struct input *in, int keys)
{
    if (keys) {
        memset(in->nheld, 0, sizeof in->nheld);
        for (int raw = 0; raw < 128; raw++)     /* Caps Lock ostava: jeho pustenie input_press() neposiela */
            if (in->down[raw])
                input_press(in, raw, 0, 0, -1);
    }
    for (int i = 0; i < 3; i++)
        if (in->buttons & input_button[i][1])
            input_click(in, input_button[i][0], input_button[i][1], 0, in->atx, in->aty);
}
