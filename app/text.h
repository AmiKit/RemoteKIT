/* RemoteKIT pre Linux, Mac a Windows: pismo systemu do obrazu v pamati, body 0x00RRGGBB. Windows Segoe UI
   s ClearType, Mac pismo systemu (CoreText), Linux pismo "sans" z fontconfig (FreeType). Texty su Latin-1:
   titulok obrazovky Amigy. */
#ifndef TEXT_H
#define TEXT_H

#include <stdint.h>

/* Pismo vysoke px bodov obrazu (12 = 9 bodov pri 96 DPI), obycajne aj tucne; znova pri zmene mierky.
   0 = pismo systemu nejde.
   shortcut: bez pisma sa texty nekreslia (okno ide dalej); vlastne pismo v appke, ked to niekde nastane. */
int text_font(int px);

/* Vyska riadku pisma v bodoch. */
int text_height(void);

/* Text s do obrazu pix (sirka w, vyska h bodov), riadok pisma od x, y; tucne, ked bold. Vrati sirku textu (pix
   NULL = len zmeria); co je mimo obrazu, sa odreze. */
int text_draw(uint32_t *pix, int w, int h, int x, int y, const char *s, uint32_t rgb, int bold);

/* Farba 0x00BBGGRR (farby pasika z layout.h) na 0x00RRGGBB. */
uint32_t text_rgb(int bgr);

#endif
