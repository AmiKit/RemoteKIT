/* RemoteKIT pre Linux, Mac a Windows: pismo systemu do obrazu v pamati (popis v text.h). Windows aj Mac kreslia
   rovno na podklad obrazu, farby s nim zmiesa system (ClearType na Windows); FreeType da len pokrytie bodov
   a miesa ho text_draw. */
#include "text.h"

#include <string.h>

uint32_t text_rgb(int bgr)
{
    return (uint32_t)((bgr & 0xFF) << 16 | (bgr & 0xFF00) | (bgr >> 16 & 0xFF));
}

static int height;

int text_height(void)
{
    return height;
}

#ifdef _WIN32
#include <windows.h>

static HDC dc;
static HFONT fonts[2];

int text_font(int px)
{
    TEXTMETRICW m;
    if (!dc && !(dc = CreateCompatibleDC(NULL)))
        return 0;
    for (int b = 0; b < 2; b++) {
        if (fonts[b])
            DeleteObject(fonts[b]);
        fonts[b] = CreateFontW(-px, 0, 0, 0, b ? FW_BOLD : FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                               CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    }
    if (!fonts[0] || !fonts[1])
        return 0;
    SelectObject(dc, fonts[0]);
    GetTextMetricsW(dc, &m);
    height = m.tmHeight;
    return 1;
}

/* Kus obrazu pod textom do DIB, tam GDI nakresli text a kus ide spat. */
int text_draw(uint32_t *pix, int w, int h, int x, int y, const char *s, uint32_t rgb, int bold)
{
    WCHAR u[512];
    SIZE z = { 0, 0 };
    int n = 0;
    while (n < 512 && s[n]) {               /* Latin-1 su prve znaky Unicode */
        u[n] = (unsigned char)s[n];
        n++;
    }
    if (!fonts[0] || !SelectObject(dc, fonts[bold != 0]) || !GetTextExtentPoint32W(dc, u, n, &z) || !pix)
        return z.cx;
    int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y, x1 = x + z.cx < w ? x + z.cx : w, y1 = y + height < h ? y + height : h;
    if (x1 <= x0 || y1 <= y0)
        return z.cx;
    BITMAPINFO bi = { { sizeof bi.bmiHeader, x1 - x0, -(y1 - y0), 1, 32, BI_RGB, 0, 0, 0, 0, 0 }, { { 0, 0, 0, 0 } } };
    void *bits;
    HBITMAP bm = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (!bm)
        return z.cx;
    uint32_t *d = bits;                     /* body DIB su tiez 0x00RRGGBB */
    for (int r = y0; r < y1; r++)
        memcpy(d + (r - y0) * (x1 - x0), pix + r * w + x0, (size_t)(x1 - x0) * 4);
    HGDIOBJ was = SelectObject(dc, bm);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(rgb >> 16 & 0xFF, rgb >> 8 & 0xFF, rgb & 0xFF));
    TextOutW(dc, x - x0, y - y0, u, n);
    GdiFlush();
    for (int r = y0; r < y1; r++)
        memcpy(pix + r * w + x0, d + (r - y0) * (x1 - x0), (size_t)(x1 - x0) * 4);
    SelectObject(dc, was);
    DeleteObject(bm);
    return z.cx;
}

#elif defined(__APPLE__)
#include <CoreText/CoreText.h>
#include <math.h>

static CTFontRef fonts[2];
static CGFloat ascent;

int text_font(int px)
{
    for (int b = 0; b < 2; b++)
        if (fonts[b]) {
            CFRelease(fonts[b]);
            fonts[b] = NULL;
        }
    fonts[0] = CTFontCreateUIFontForLanguage(kCTFontUIFontSystem, px, NULL);
    fonts[1] = fonts[0] ? CTFontCreateCopyWithSymbolicTraits(fonts[0], px, NULL, kCTFontBoldTrait, kCTFontBoldTrait) : NULL;
    if (!fonts[0] || !fonts[1])
        return 0;
    ascent = CTFontGetAscent(fonts[0]);
    height = (int)ceil(ascent + CTFontGetDescent(fonts[0]));
    return 1;
}

int text_draw(uint32_t *pix, int w, int h, int x, int y, const char *s, uint32_t rgb, int bold)
{
    if (!fonts[0] || !fonts[1])
        return 0;
    CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
    CGFloat part[4] = { (rgb >> 16 & 0xFF) / 255.0, (rgb >> 8 & 0xFF) / 255.0, (rgb & 0xFF) / 255.0, 1 };
    CGColorRef colour = CGColorCreate(cs, part);
    CFStringRef str = CFStringCreateWithBytes(NULL, (const UInt8 *)s, (CFIndex)strlen(s), kCFStringEncodingISOLatin1, false);
    const void *keys[2] = { kCTFontAttributeName, kCTForegroundColorAttributeName }, *values[2] = { fonts[bold != 0], colour };
    CFDictionaryRef attr = CFDictionaryCreate(NULL, keys, values, 2, &kCFTypeDictionaryKeyCallBacks,
                                              &kCFTypeDictionaryValueCallBacks);
    CFAttributedStringRef text = CFAttributedStringCreate(NULL, str, attr);
    CTLineRef line = CTLineCreateWithAttributedString(text);
    int wide = (int)ceil(CTLineGetTypographicBounds(line, NULL, NULL, NULL));
    /* bitmapa nad pamatou obrazu: 0x00RRGGBB je v pamati B, G, R, nic */
    CGContextRef g = pix ? CGBitmapContextCreate(pix, w, h, 8, (size_t)w * 4, cs,
                                                 kCGImageAlphaNoneSkipFirst | kCGBitmapByteOrder32Little) : NULL;
    if (g) {
        CGContextSetTextPosition(g, x, h - y - ascent);     /* CoreGraphics ma y zdola */
        CTLineDraw(line, g);
        CGContextRelease(g);
    }
    CFRelease(line);
    CFRelease(text);
    CFRelease(attr);
    CFRelease(str);
    CGColorRelease(colour);
    CGColorSpaceRelease(cs);
    return wide;
}

#else
#include <fontconfig/fontconfig.h>
#include <ft2build.h>
#include FT_FREETYPE_H

static FT_Library lib;
static FT_Face faces[2];
static int ascent;

/* Subor pisma, ktory fontconfig da na otazku, ako by ho dal ktorejkolvek appke. */
static FT_Face face(const char *name, int px)
{
    FcPattern *p = FcNameParse((const FcChar8 *)name), *m = NULL;
    FcResult r;
    FcChar8 *file;
    int index = 0;
    FT_Face f = NULL;
    if (!p)
        return NULL;
    FcConfigSubstitute(NULL, p, FcMatchPattern);
    FcDefaultSubstitute(p);
    m = FcFontMatch(NULL, p, &r);
    if (m && FcPatternGetString(m, FC_FILE, 0, &file) == FcResultMatch) {
        FcPatternGetInteger(m, FC_INDEX, 0, &index);
        if (FT_New_Face(lib, (const char *)file, index, &f) == 0 && FT_Set_Pixel_Sizes(f, 0, px) != 0) {
            FT_Done_Face(f);
            f = NULL;
        }
    }
    if (m)
        FcPatternDestroy(m);
    FcPatternDestroy(p);
    return f;
}

int text_font(int px)
{
    if (!lib && (!FcInit() || FT_Init_FreeType(&lib) != 0))
        return 0;
    for (int b = 0; b < 2; b++) {
        if (faces[b])
            FT_Done_Face(faces[b]);
        faces[b] = face(b ? "sans:bold" : "sans", px);
    }
    if (!faces[0] || !faces[1])
        return 0;
    ascent = (int)((faces[0]->size->metrics.ascender + 63) >> 6);
    height = ascent + (int)((-faces[0]->size->metrics.descender + 63) >> 6);
    return 1;
}

static uint32_t mix(uint32_t back, uint32_t rgb, unsigned a)
{
    uint32_t out = 0;
    for (int shift = 0; shift < 24; shift += 8)
        out |= ((back >> shift & 0xFF) * (255 - a) + (rgb >> shift & 0xFF) * a + 127) / 255 << shift;
    return out;
}

/* shortcut: bez kerningu, dvojice ako "AV" stoja o bod dalej od seba nez inde; FT_Get_Kerning, ked to bude vadit */
int text_draw(uint32_t *pix, int w, int h, int x, int y, const char *s, uint32_t rgb, int bold)
{
    FT_Face f = faces[bold != 0];
    int pen = x;
    if (!f)
        return 0;
    for (const unsigned char *c = (const unsigned char *)s; *c; c++) {     /* Latin-1 = prve znaky Unicode */
        if (FT_Load_Char(f, *c, FT_LOAD_RENDER) != 0)
            continue;
        FT_GlyphSlot g = f->glyph;
        for (unsigned r = 0; pix && r < g->bitmap.rows; r++) {
            int py = y + ascent - g->bitmap_top + (int)r;
            for (unsigned b = 0; py >= 0 && py < h && b < g->bitmap.width; b++) {
                int px = pen + g->bitmap_left + (int)b;
                unsigned a = g->bitmap.buffer[r * g->bitmap.pitch + b];
                if (a && px >= 0 && px < w)
                    pix[py * w + px] = mix(pix[py * w + px], rgb, a);
            }
        }
        pen += (int)((g->advance.x + 32) >> 6);
    }
    return pen - x;
}
#endif
