/* RemoteKIT pre Linux, Mac a Windows: stav klavesnice a mysi. Z udalosti okna robi spravy pre RemoteKIT na Amige:
   trieda udalosti input.device, kod, x, y a kvalifikatory tak, ako ich ma dostat Intuition (struct in v
   remotekit.c). Klavesy su scancody PC (bit 8 = rozsireny klaves), okno ich prevedie zo svojich. Skuska:
   test/inputtest.py proti triede Input z remotekit.py. */
#ifndef INPUT_H
#define INPUT_H

enum { IN_KEY = 1, IN_MOUSE = 2, IN_POINTER = 0x13 };  /* IECLASS_RAWKEY, _RAWMOUSE, _NEWPOINTERPOS; 0 je ping */
#define IN_CHANGE 0x15          /* IECLASS_CHANGEWINDOW: drzane okno na x, y (kod 0) alebo na sirku x, vysku y (kod 1) */
#define IN_HOLD 8               /* najviac klavesov PC na jeden klaves Amigy (skutocne su najviac dva) */

struct input {
    void (*send)(void *ctx, int cls, int code, int x, int y, int qual);
    void *ctx;
    int caps, buttons, atx, aty;
    unsigned char down[128];
    int held[128][IN_HOLD], nheld[128];     /* kod Amigy -> klavesy PC, ktore ho drzia */
    int dead[2];                /* mrtve klavesy: keymapa chce dve predosle stlacenia */
};

extern int input_raw[0x200];    /* scancode PC -> kod klavesu Amigy, -1 = ziadny; F11 a F12 patria oknu */
extern const int input_button[3][2];    /* lave, prave, stredne tlacidlo: IECODE_, IEQUALIFIER_ */

void input_init(struct input *in, void (*send)(void *, int, int, int, int, int), void *ctx);
void input_pack(unsigned char *to, int cls, int code, int x, int y, int qual);
int input_qualifiers(const struct input *in);
void input_press(struct input *in, int raw, int on, int repeat, int from);
int input_scancode(struct input *in, int sc, int up, int again);
int input_win(struct input *in, int vk, int up, int seen);
void input_point(struct input *in, int x, int y);
void input_click(struct input *in, int code, int bit, int on, int x, int y);
void input_release(struct input *in);

#endif
