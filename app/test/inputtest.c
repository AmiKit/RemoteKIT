/* Skuska vstupu bez okna (inputtest.py ju porovnava s triedou Input z remotekit.py): zo standardneho vstupu cita
   kroky, na vystup pise kazdu spravu pre Amigu ako 16 sestnastkovych cislic a navratove hodnoty.
     k raw dole opakovanie zdroj | s scancode pustenie opakovanie | w vk pustenie videny | p x y
     b kod bit dole x y | r klavesy | t (tabulka klavesov) */
#include "../input.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void send(void *ctx, int cls, int code, int x, int y, int qual)
{
    unsigned char m[8];
    (void)ctx;
    input_pack(m, cls, code, x, y, qual);
    for (int i = 0; i < 8; i++)
        printf("%02x", m[i]);
    printf("\n");
}

int main(void)
{
    struct input in;
    char line[256];

    input_init(&in, send, NULL);
    while (fgets(line, sizeof line, stdin)) {
        int v[6] = { 0 };
        char op = line[0];
        sscanf(line + 1, "%d %d %d %d %d", &v[1], &v[2], &v[3], &v[4], &v[5]);
        switch (op) {
        case 'k': input_press(&in, v[1], v[2], v[3], v[4]); break;
        case 's': printf("=%s\n", input_scancode(&in, v[1], v[2], v[3]) ? "True" : "False"); break;
        case 'w': printf("=%s\n", input_win(&in, v[1], v[2], v[3]) ? "True" : "False"); break;
        case 'p': input_point(&in, v[1], v[2]); break;
        case 'b': input_click(&in, v[1], v[2], v[3], v[4], v[5]); break;
        case 'r': input_release(&in, v[1]); break;
        case 't':
            for (int sc = 0; sc < 0x200; sc++)
                if (input_raw[sc] >= 0)
                    printf("%d:%d\n", sc, input_raw[sc]);
            break;
        }
    }
    printf("caps %d buttons %d qual %d\n", in.caps, in.buttons, input_qualifiers(&in));
    return 0;
}
