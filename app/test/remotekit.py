"""RemoteKIT: vzor pre skusky appky (app/test). Ten isty vstup musi tu aj v appke dat tie iste spravy
pre Amigu (trieda Input) a tie iste vypocty okna (held, outline, stray, fit, slide, status); dib je obraz v pamati
ako Windows DIB pre skusku okna. Len stdlib.

    py remotekit.py selftest               kontrola vzoru samotneho
"""

from __future__ import annotations

import ctypes
import struct
import sys

P, I, U = ctypes.c_void_p, ctypes.c_int, ctypes.c_uint
SRCCOPY = 0xCC0020
BAR = 22                                                  # vyska pasika s hodnotami pod obrazom
PAN = 16                                                  # body: tak blizko okraja okna sa vyrez posuva, o tolko za tik
GOOD, WARN, BAD, DIM = 0x60D060, 0x00C8F0, 0x5050FF, 0x808080      # farby pasika, COLORREF 0x00BBGGRR

IN = ">BBHHH"                                             # sprava pre RemoteKIT: trieda udalosti, kod, x, y, kvalifikatory
KEY, MOUSE, POINTER = 1, 2, 0x13                          # IECLASS_RAWKEY, _RAWMOUSE, _NEWPOINTERPOS; trieda 0 je ping
CHANGE = 0x15                                             # IECLASS_CHANGEWINDOW: okno, ktoreho listu drzi lave tlacidlo, na x, y
QUAL = {0x60: 1, 0x61: 2, 0x63: 8, 0x64: 0x10, 0x65: 0x20, 0x66: 0x40, 0x67: 0x80}    # klaves Amigy -> IEQUALIFIER_
NUMPAD = {0x0F, 0x1D, 0x1E, 0x1F, 0x2D, 0x2E, 0x2F, 0x3D, 0x3E, 0x3F, 0x3C, 0x43, 0x4A, 0x5C, 0x5D, 0x5E}
BUTTON = {0x201: (0x68, 0x4000), 0x204: (0x69, 0x2000), 0x207: (0x6A, 0x1000)}  # WM_?BUTTONDOWN (UP je o 1 viac) -> IECODE_, IEQUALIFIER_
# Scancode PC (bit 8 = rozsireny klaves) -> kod klavesu Amigy. Podla polohy na klavesnici: znak urci keymapa Amigy.
RAW = {0x01: 0x45, 0x29: 0x00, 0x0E: 0x41, 0x0F: 0x42, 0x1C: 0x44, 0x2B: 0x0D, 0x39: 0x40, 0x3A: 0x62, 0x56: 0x30,
       0x46: 0x5F,                                                                                    # Scroll Lock = Help
       0x1D: 0x63, 0x11D: 0x63, 0x2A: 0x60, 0x36: 0x61, 0x38: 0x64, 0x138: 0x65, 0x15D: 0x67,          # Ctrl, Shift, Alt, Menu
       0x148: 0x4C, 0x150: 0x4D, 0x14D: 0x4E, 0x14B: 0x4F, 0x153: 0x46, 0x152: 0x47, 0x149: 0x48,     # sipky, Del, Ins, PgUp
       0x151: 0x49, 0x147: 0x70, 0x14F: 0x71,                                                         # PgDn, Home, End
       0x11C: 0x43, 0x135: 0x5C, 0x37: 0x5D, 0x4A: 0x4A, 0x4E: 0x5E, 0x53: 0x3C, 0x52: 0x0F,          # numericka cast
       **{0x4F + i: 0x1D + i for i in range(3)}, **{0x4B + i: 0x2D + i for i in range(3)},            # numericke 1-3, 4-6
       **{0x47 + i: 0x3D + i for i in range(3)},                                                      # numericke 7-9
       **{0x02 + i: 0x01 + i for i in range(12)}, **{0x10 + i: 0x10 + i for i in range(12)},          # 1 az =, Q az ]
       **{0x1E + i: 0x20 + i for i in range(11)}, **{0x2C + i: 0x31 + i for i in range(10)},          # A az ', Z az /
       **{0x3B + i: 0x50 + i for i in range(10)}}                                                     # F1 az F10
WIN = {0x5B: 0x66, 0x5C: 0x67}                            # VK_LWIN, VK_RWIN -> lava, prava Amiga


def api(dll: str, name: str, res, *args):
    """Funkcia Windows s typmi: bez nich ctypes na 64 bitoch oreze handle a ukazovatele na 32 bitov. Mimo Windows
    None: Input a vypocty okna su vzorom pre skusky appky aj tam."""
    if not hasattr(ctypes, "windll"):
        return None
    f = getattr(getattr(ctypes.windll, dll), name)
    f.restype, f.argtypes = res, args
    return f


CreateDIBSection = api("gdi32", "CreateDIBSection", P, P, ctypes.c_char_p, U, ctypes.POINTER(P), P, U)
CreateCompatibleDC = api("gdi32", "CreateCompatibleDC", P, P)
SelectObject = api("gdi32", "SelectObject", P, P, P)
BitBlt = api("gdi32", "BitBlt", I, P, I, I, I, I, P, I, I, U)
GetPixel = api("gdi32", "GetPixel", U, P, I, I)


class Input:
    """Stav klavesnice a mysi. Z udalosti okna robi spravy pre RemoteKIT: send(trieda, kod, x, y, kvalifikatory)."""

    def __init__(self, send):
        self.send, self.down, self.caps, self.buttons, self.dead, self.at = send, set(), 0, 0, [0, 0], None
        self.src: dict = {}                               # kod Amigy -> klavesy PC, ktore ho drzia

    def qual(self) -> int:
        return sum(q for raw, q in QUAL.items() if raw in self.down) | self.caps | self.buttons

    def key(self, raw: int, down: bool, repeat: bool = False, src: int | None = None) -> None:
        """src = klaves PC. Dva klavesy PC na jeden klaves Amigy (lavy a pravy Ctrl, Menu a pravy Win): druhe
        stlacenie je pre Amigu opakovanie a pusti ho az posledny z nich."""
        if src is not None:
            held = self.src.setdefault(raw, set())
            if down:
                repeat = repeat or bool(held)
                held.add(src)
            else:
                held.discard(src)
                if held:
                    return
        if repeat and (raw in QUAL or raw == 0x62):       # Shift a podobne sa na Amige neopakuju
            return
        if raw == 0x62:                                   # Caps Lock: klaves Amigy ostava dole, kym svieti
            if not down:
                return
            self.caps ^= 4
            down = bool(self.caps)
        (self.down.add if down else self.down.discard)(raw)
        q = self.qual() | (0x200 if repeat else 0) | (0x100 if raw in NUMPAD else 0)
        # input.device neopakuje klavesy z IND_WRITEEVENT: opakovanie Windows ide ako IEQUALIFIER_REPEAT
        self.send(KEY, raw | (0 if down else 0x80), *self.dead, q)
        if down and raw < 0x60:                           # mrtve klavesy: keymapa chce dve predosle stlacenia
            self.dead = [raw << 8 | q & 0xFF, self.dead[0]]

    def scancode(self, sc: int, up: int, again: int) -> bool:
        """Klaves z WM_KEYS (scancode PC, pustenie, opakovanie). True = nove stlacenie, od neho sa meria odozva."""
        raw = RAW.get(sc)
        if raw is None:
            return False
        self.key(raw, not up, bool(not up and again), sc)
        return not up and not again

    def win(self, vk: int, up: bool, seen: bool) -> bool:
        """Klaves Win z haku: True = ide na Amigu a Windows ho nedostane. seen = Windows ho uz ma dole (stlaceny pri
        inom okne, napr. Win+1 z panela uloh): take stlacenie aj jeho pustenie patri Windows, inak mu Win ostane dole."""
        raw, src = WIN[vk], vk << 16                      # src mimo scancodov
        if src not in self.src.get(raw, ()) if up else seen:
            return False
        self.key(raw, not up, False, src)
        return True

    def pointer(self, x: int, y: int) -> None:
        if (x, y) != self.at:
            self.at = (x, y)
            self.send(POINTER, 0, x, y, self.qual())

    def button(self, code: int, bit: int, down: bool, x: int, y: int) -> None:
        self.pointer(x, y)                                # stlacenie plati tam, kde je kurzor Windows prave teraz
        self.buttons = self.buttons | bit if down else self.buttons & ~bit
        self.send(MOUSE, code | (0 if down else 0x80), 0, 0, self.qual() | 0x8000)     # IEQUALIFIER_RELATIVEMOUSE

    def release(self, keys: bool = True) -> None:
        """Pusti vsetko, co je dole: okno straca fokus alebo sa zatvara a pustenie by uz nevidelo.
        Bez keys len tlacidla mysi (zachytenie mysi vzal niekto iny, klavesy okno vidi dalej)."""
        if keys:
            self.src.clear()
        for raw in sorted(self.down - {0x62}) if keys else ():
            self.key(raw, False)
        for code, bit in BUTTON.values():
            if self.buttons & bit:
                self.button(code, bit, False, *self.at)


def held(hit, grab, buttons: int):
    """Box okna Amigy, ktore lave tlacidlo prave drzi za listu alebo gadget velkosti, inak None. hit = co Amiga
    poslala po stlaceni (jej kurzor x, y, box okna a pri gadgete velkosti jeho medze), grab = kde islo tlacidlo
    dole. Odpoved patri tomuto stlaceniu, ked jej kurzor lezi pri mieste stlacenia (kurzor Amigy dojde na 2 body;
    stara odpoved ma ine miesto)."""
    if buttons & 0x4000 and hit and abs(hit[0] - grab[0]) <= 2 and abs(hit[1] - grab[1]) <= 2:
        return hit[2:]
    return None


def outline(box, grab, pos, w: int, h: int) -> tuple:
    """Obrys tahaneho okna (lavy, horny okraj, sirka, vyska). box = to iste pri stlaceni; ma za sebou medze okna
    (MinWidth, MinHeight, MaxWidth, MaxHeight), ked tlacidlo drzi gadget velkosti. Lista: box posunuty o cestu
    kurzora z grab do pos, na obrazovke w x h ako okno na Amige. Gadget velkosti: lavy horny roh stoji, sirka a
    vyska narastu o tu cestu, v medziach okna a obrazovky (Intuition ich strazi rovnako). Okno, ktore uz na
    zaciatku trci z obrazovky alebo z medzi, smie ostat, ake je."""
    (left, top, bw, bh, *lim), dx, dy = box, pos[0] - grab[0], pos[1] - grab[1]
    if lim:
        return (left, top, min(max(bw + dx, min(bw, lim[0])), max(bw, min(lim[2], w - left))),
                min(max(bh + dy, min(bh, lim[1])), max(bh, min(lim[3], h - top))))
    return (min(max(left + dx, min(left, 0)), max(left, w - bw)),
            min(max(top + dy, min(top, 0)), max(top, h - bh)), bw, bh)


def status(lag: float, kbs: float, rtt: float, late: float) -> list:
    """Pasik pod obrazom ako casti (text, farba): tri hodnoty zafarbene podla hranic a za nimi rada ku kazdej
    cervenej. late = kolko ms caka posledny ping bez odpovede (0 = odpoved prisla). Pri cervenom pingu rada
    k Input lagu nejde: pricinou je vtedy siet, nie program na Amige. Appka ma texty vlastne, skuska z tohto
    berie farby a to, ktore rady pridu."""
    def level(value: float, warn: float, bad: float) -> int:
        return BAD if value > bad else WARN if value >= warn else GOOD

    parts = [(f"Input lag {lag:.0f} ms", level(lag, 150, 400)),
             (f"Video stream {kbs:.0f} kB/s", level(kbs, 600, 1200)),
             (f"Network ping {f'over {late:.0f}' if late else round(rtt)} ms", BAD if late else level(rtt, 150, 500))]
    red = [colour == BAD for _, colour in parts]
    red[0] = red[0] and not red[2]
    hints = ("AMIGA IS BUSY: CLOSE PROGRAMS YOU DON'T NEED",
             "TOO MUCH IS MOVING ON SCREEN: STOP ANIMATIONS OR SHRINK THAT WINDOW",
             "WEAK WI-FI: CHECK THE ANTENNA, MOVE CLOSER TO THE ROUTER, PAUSE FILE TRANSFERS")
    return parts + [(hint, BAD) for hint, on in zip(hints, red) if on]


def stray(inside: bool, buttons: int, bit: int, up: bool) -> bool:
    """Udalost mysi, ktora Amige nepatri: mimo obrazu Amigy (pasik, cierne okolie na celej obrazovke) bez drzaneho
    tlacidla (s drzanym pokracuje tahanie zacate v obraze), alebo pustenie tlacidla bit, ktore Amiga nedostala
    dole (stlacene mimo obrazu alebo v inom okne)."""
    return not inside and not buttons or up and not buttons & bit


def fit(o: int, v: int, n: int) -> int:
    """Kde v okne dlhom v zacina obraz dlhy n (jedna os): mensi obraz je v strede, vacsi ostava posunuty o `o`,
    pokial tym okno neukaze miesto mimo obrazu."""
    return (v - n) // 2 if v >= n else min(max(o, v - n), 0)


def slide(o: int, c: int, v: int, n: int) -> int:
    """Posun vyrezu (jedna os): kurzor c pri okraji okna posunie obraz, ktory sa do okna nezmesti, o krok za
    tento okraj. Obraz sa nezmensuje, takto sa da dostat ku kazdemu jeho bodu."""
    return o if v >= n else fit(o + (PAN if c < PAN else -PAN if c >= v - PAN else 0), v, n)


def dib(w: int, h: int):
    """Obraz w x h, 32 bitov, riadky zhora nadol ako v pamati Amigy, vybrany v pamatovom DC.
    Vrati (DC, pamat bodov ako zapisovatelny memoryview)."""
    bits = P()
    head = struct.pack("<IiiHHIIiiII", 40, w, -h, 1, 32, 0, 0, 0, 0, 0, 0)     # BITMAPINFOHEADER, BI_RGB
    bitmap = CreateDIBSection(None, head, 0, ctypes.byref(bits), None, 0)
    dc = CreateCompatibleDC(None)
    if not bitmap or not dc or not SelectObject(dc, bitmap):
        raise OSError("cannot create the picture in memory")
    return dc, memoryview((ctypes.c_ubyte * (w * h * 4)).from_address(bits.value)).cast("B")


def selftest() -> None:
    dc, px = dib(3, 2)
    px[0:4] = b"\x01\x02\x03\x00"                         # bod vlavo hore: B, G, R, x
    px[20:24] = b"\x04\x05\x06\x00"                       # bod vpravo dole
    to, out = dib(3, 2)
    assert BitBlt(to, 0, 0, 3, 2, dc, 0, 0, SRCCOPY), "BitBlt zlyhal"
    assert bytes(out) == bytes(px), "kopia obrazu sa lisi"
    # GetPixel vracia 0x00BBGGRR: overi poradie farieb a ze riadok 0 je hore
    assert (GetPixel(to, 0, 0), GetPixel(to, 2, 1), GetPixel(to, 1, 0)) == (0x010203, 0x040506, 0), "ine farby"
    # vstup: sprava ma poradie bajtov struct in z remotekit.c (trieda, kod, x, y, kvalifikatory)
    assert struct.pack(IN, POINTER, 0, 300, 200, 0x4000) == bytes.fromhex("1300012c00c84000")
    assert (RAW[0x1E], RAW[0x2C], RAW[0x0D], RAW[0x28], RAW[0x35], RAW[0x44]) == (0x20, 0x31, 0x0C, 0x2A, 0x3A, 0x59)
    assert (RAW[0x148], RAW[0x51], RAW[0x49], RAW[0x11C], RAW[0x1C]) == (0x4C, 0x1F, 0x3F, 0x43, 0x44) and len(RAW) == 98
    assert (RAW[0x152], RAW[0x147], RAW[0x14F], RAW[0x135], RAW[0x37]) == (0x47, 0x70, 0x71, 0x5C, 0x5D)
    assert 0x57 not in RAW and 0x58 not in RAW            # F11 a F12 patria oknu
    assert (RAW[0x38], RAW[0x138], RAW[0x15D], RAW[0x2B], RAW[0x46]) == (0x64, 0x65, 0x67, 0x0D, 0x5F) and 0x43 in NUMPAD
    assert [QUAL[RAW[k]] for k in (0x2A, 0x36, 0x1D, 0x38, 0x138, 0x15D)] == [1, 2, 8, 0x10, 0x20, 0x80]
    sent = []
    inp = Input(lambda *event: sent.append(event))
    for event in ((0x60, True), (0x20, True), (0x20, True, True), (0x60, True, True), (0x20, False), (0x60, False)):
        inp.key(*event)                                   # Shift, A, opakovanie A, opakovanie Shiftu (nejde), pustenia
    assert sent == [(KEY, 0x60, 0, 0, 1), (KEY, 0x20, 0, 0, 1), (KEY, 0x20, 0x2001, 0, 0x201),
                    (KEY, 0xA0, 0x2001, 0x2001, 1), (KEY, 0xE0, 0x2001, 0x2001, 0)], sent
    del sent[:]
    inp.key(0x70, True, True)                             # Home sa opakuje, hoci ma kod nad 0x60
    inp.key(0x70, False)
    assert [e[1::3] for e in sent] == [(0x70, 0x200), (0xF0, 0)], sent
    del sent[:]
    for event in ((0x62, True), (0x62, False), (0x1D, True), (0x62, True), (0x62, False)):
        inp.key(*event)                                   # Caps Lock zapnut, numericka 1 s nim, Caps Lock vypnut
    assert [e[1::3] for e in sent] == [(0x62, 4), (0x1D, 0x104), (0xE2, 0)] and inp.down == {0x1D}, sent
    del sent[:]
    for down, src in ((True, 0x1D), (True, 0x11D), (False, 0x1D), (False, 0x11D)):
        inp.key(0x63, down, False, src)                   # lavy Ctrl, pravy Ctrl, pusti lavy, pusti pravy
    assert [e[1::3] for e in sent] == [(0x63, 8), (0xE3, 0)], sent
    del sent[:]
    inp.button(0x68, 0x4000, True, 5, 6)                  # stlacenie najprv posle polohu
    inp.pointer(5, 6)                                     # ta ista poloha znova nejde
    inp.pointer(7, 6)
    inp.release(False)                                    # len tlacidlo, numericka 1 ostava dole
    inp.button(0x68, 0x4000, True, 7, 6)
    inp.release()                                         # pusti numericku 1 aj tlacidlo
    assert sent == [(POINTER, 0, 5, 6, 0), (MOUSE, 0x68, 0, 0, 0xC000), (POINTER, 0, 7, 6, 0x4000),
                    (MOUSE, 0xE8, 0, 0, 0x8000), (MOUSE, 0x68, 0, 0, 0xC000),
                    (KEY, 0x9D, 0x1D04, 0x2001, 0x4100), (MOUSE, 0xE8, 0, 0, 0x8000)], sent
    assert not inp.down and not inp.buttons
    del sent[:]
    inp.key(0x63, True, False, 0x1D)                      # lavy Ctrl, okno strati fokus, Ctrl znova: musi odist
    inp.release()
    inp.key(0x63, True, False, 0x1D)
    inp.release()
    assert [e[1] for e in sent] == [0x63, 0xE3, 0x63, 0xE3], sent
    del sent[:]
    # Win: stlacenie, ktore Windows videl (aj jeho opakovanie), a jeho pustenie patria Windows; vlastne ide na Amigu
    assert not inp.win(0x5B, False, True) and not inp.win(0x5B, True, False) and not sent
    assert inp.win(0x5C, False, False) and inp.win(0x5C, False, False) and inp.win(0x5C, True, False), sent
    assert [e[1::3] for e in sent] == [(0x67, 0x80), (0xE7, 0)] and not inp.down, sent
    # pasik: farba podla hranic, rada len k cervenej hodnote a velkymi pismenami, pri zlej sieti bez rady k Input lagu
    assert status(85, 145, 12, 0) == [("Input lag 85 ms", GOOD), ("Video stream 145 kB/s", GOOD),
                                   ("Network ping 12 ms", GOOD)]
    assert [c for _, c in status(149, 599, 149, 0)] == [GOOD] * 3
    assert [c for _, c in status(150, 600, 150, 0)] == [WARN] * 3 == [c for _, c in status(400, 1200, 500, 0)]
    busy, wifi = status(401, 1201, 12, 0), status(900, 10, 501, 0)
    assert [c for _, c in busy] == [BAD, BAD, GOOD, BAD, BAD] and [c for _, c in wifi] == [BAD, GOOD, BAD, BAD]
    assert [t[:5] for t, _ in busy[3:] + wifi[3:]] == ["AMIGA", "TOO M", "WEAK "]
    assert all(t == t.upper() for t, _ in busy[3:] + wifi[3:])
    assert status(0, 0, 12, 1500)[2:] == [("Network ping over 1500 ms", BAD), wifi[3]]
    # mys mimo obrazu Amige nepatri; tahanie zacate v obraze ano; pustenie len tlacidla, ktore Amiga drzi
    assert stray(False, 0, 0x4000, False) and not stray(True, 0, 0x4000, False)
    assert not stray(False, 0x4000, 0, False) and not stray(True, 0x4000, 0x4000, True)
    assert stray(True, 0, 0x4000, True) and stray(True, 0x2000, 0x4000, True)
    # obraz v okne: mensi v strede, vacsi ako vyrez, ktory kurzor pri okraji posuva len po koniec obrazu
    assert fit(7, 1920, 1280) == 320 and fit(0, 1280, 1920) == 0 and fit(5, 1280, 1920) == 0
    assert fit(-900, 1280, 1920) == -640 and fit(-100, 1280, 1920) == -100
    assert slide(-100, PAN - 1, 1280, 1920) == -100 + PAN and slide(-100, 1280 - PAN, 1280, 1920) == -100 - PAN
    assert slide(-100, PAN, 1280, 1920) == -100 == slide(-100, 1279 - PAN, 1280, 1920)
    assert slide(-630, 1279, 1280, 1920) == -640 and slide(-5, 0, 1280, 1920) == 0 == slide(0, 0, 1280, 1920)
    assert slide(0, 0, 1920, 1920) == 0 == slide(0, 1919, 1920, 1920)
    assert slide(7, 0, 1920, 1280) == 7                   # obraz, ktory sa zmesti, ostava, kde ho polozil WM_SIZE
    # obrys tahaneho okna: posun o cestu kurzora, medze obrazovky, okno trciace uz na zaciatku neskoci dnu
    box = (100, 50, 500, 300)
    assert outline(box, (300, 60), (500, 160), 1920, 1080) == (300, 150, 500, 300)
    assert outline(box, (300, 60), (0, 0), 1920, 1080) == (0, 0, 500, 300)
    assert outline(box, (300, 60), (1919, 1079), 1920, 1080) == (1420, 780, 500, 300)
    assert outline((-40, 50, 500, 300), (0, 60), (0, 70), 1920, 1080) == (-40, 60, 500, 300)
    assert outline((-40, 50, 500, 300), (0, 60), (90, 60), 1920, 1080)[0] == 50
    assert outline((1500, 900, 500, 300), (1600, 910), (1610, 900), 1920, 1080) == (1500, 890, 500, 300)
    assert outline((100, -20, 500, 300), (300, 5), (300, 0), 1920, 1080)[1] == -20
    # gadget velkosti: lavy horny roh stoji, sirka a vyska v medziach okna (MaxWidth 65535 = len obrazovka) a obrazovky
    size = (100, 50, 500, 300, 200, 100, 65535, 65535)
    assert outline(size, (599, 349), (679, 389), 1920, 1080) == (100, 50, 580, 340)
    assert outline(size, (599, 349), (0, 0), 1920, 1080) == (100, 50, 200, 100)
    assert outline(size, (590, 340), (1919, 1079), 1920, 1080) == (100, 50, 1820, 1030)
    assert outline(size[:6] + (600, 350), (599, 349), (799, 549), 1920, 1080) == (100, 50, 600, 350)
    assert outline(size[:6] + (400, 250), (599, 349), (609, 359), 1920, 1080) == (100, 50, 500, 300)   # nad medzou ostava
    assert outline(size[:6] + (400, 250), (599, 349), (589, 339), 1920, 1080) == (100, 50, 490, 290)
    assert held((600, 350) + size, [599, 349], 0x4000) == size
    assert struct.pack(IN, CHANGE, 1, 580, 340, 0) == bytes.fromhex("1501024401540000")
    # komu patri odpoved Amigy: len drzanemu lavemu tlacidlu a len stlaceniu na tom istom mieste (do 2 bodov)
    hit = (300, 61) + box
    assert held(hit, [300, 60], 0x4000) == box and held(hit, [302, 59], 0x5000) == box
    assert held(hit, [300, 60], 0x2000) is None and held(hit, [303, 60], 0x4000) is None
    assert held(hit, [300, 64], 0x4000) is None and held(None, [300, 60], 0x4000) is None
    assert struct.pack(IN, CHANGE, 0, -40 & 0xFFFF, 5, 0) == bytes.fromhex("1500ffd800050000")
    print("selftest OK")


if __name__ == "__main__":
    if sys.argv[1:] == ["selftest"]:
        selftest()
    else:
        raise SystemExit(__doc__)
