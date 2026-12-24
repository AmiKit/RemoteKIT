/* Skuska vypoctov okna bez okna (layouttest.py ju porovnava s funkciami remotekit.py): zo standardneho vstupu
   cita volania, na vystup pise vysledky.
     f o v n | s o c v n | h tlacidla gx gy [hit...] | o gx gy px py w h box... | y vnutri tlacidla bit pustenie
     t lag kbs rtt late | p ax ay | z volba w h mw mh | l pocet meranie meranie meranie meranie */
#include "../layout.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(void)
{
    static char line[4096];

    while (fgets(line, sizeof line, stdin)) {
        double d[40] = { 0 };
        int v[40] = { 0 }, n = 1, box[16], out[4];
        char *p = line + 1, *end;
        while (n < 40 && (d[n] = strtod(p, &end), end != p)) {
            v[n] = (int)d[n];
            n++;
            p = end;
        }
        int skip = line[0] == 'h' ? 4 : 7, rest = n > skip ? n - skip : 0;
        switch (line[0]) {
        case 'f': printf("%d", layout_fit(v[1], v[2], v[3])); break;
        case 's': printf("%d", layout_slide(v[1], v[2], v[3], v[4])); break;
        case 'h': {
            int k = layout_held(rest ? v + skip : NULL, rest, v[2], v[3], v[1], box);
            if (!k)
                printf("none");
            for (int i = 0; i < k; i++)
                printf(i ? " %d" : "%d", box[i]);
            break;
        }
        case 'o':
            layout_outline(v + skip, rest, v[1], v[2], v[3], v[4], v[5], v[6], out);
            printf("%d %d %d %d", out[0], out[1], out[2], out[3]);
            break;
        case 'y': printf("%s", layout_stray(v[1], v[2], v[3], v[4]) ? "True" : "False"); break;
        case 'p': {
            int bx, by;
            layout_shape(v[1], v[2], &bx, &by);
            printf("%d %d", bx, by);
            break;
        }
        case 'z': printf("%d", layout_zoom(v[1], v[2], v[3], v[4], v[5])); break;
        case 'l': printf("%.15g", layout_lag(d + 2, v[1])); break;
        case 't': {
            struct part parts[6];
            int k = layout_status(d[1], d[2], d[3], d[4], parts);
            for (int i = 0; i < k; i++)
                printf("%s/%d;", parts[i].text, parts[i].colour);
            break;
        }
        }
        printf("\n");
    }
    return 0;
}
