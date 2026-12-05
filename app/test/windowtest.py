"""Skuska okien appky (app/out/RemoteKIT, na Windows RemoteKIT.exe) bez toho, aby sa nieco ukazalo, proti
falosnym Amigam z fake.py; ocakavane bajty pre Amigu pocita trieda Input z remotekit.py.
Linux: appka bezi na vlastnom Xvfb s malym spravcom okien v tomto skripte, klavesy a mys idu cez xdotool alebo
XTest ako skutocny vstup, obraz okna berie import (ImageMagick). Pusta ju app/build.sh; treba xvfb, xdotool
a imagemagick. Windows: skryta plocha z windesk.py (spravy PostMessage, PrintWindow); pusta ju app/win.sh.
    python3 app/test/windowtest.py [pripad ...]      bez mien vsetky: small same big choose native late odd tiles"""
import ctypes
import os
import pathlib
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import threading
import time

from fake import amiga, amiga4, answers
import pview
import remotekit as rk

here = pathlib.Path(__file__).resolve().parent

WIN = sys.platform == "win32"
EXE = os.environ.get("REMOTEKIT_BIN") or str(here.parent / "out" / ("RemoteKIT.exe" if WIN else "RemoteKIT"))
MW, MH = 1600, 1200                     # obrazovka Xvfb; na Windows obrazovka PC zo start()
least = 0                               # najuzsie okno s pasikom: appka ho meria z textov, skuska ho zisti z okna
if not WIN:
    X = ctypes.CDLL("libX11.so.6")
    X.XOpenDisplay.restype = ctypes.c_void_p
    X.XOpenDisplay.argtypes = [ctypes.c_char_p]
    X.XDefaultRootWindow.restype = X.XInternAtom.restype = ctypes.c_ulong
    X.XDefaultRootWindow.argtypes = [ctypes.c_void_p]
    X.XInternAtom.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_int]
    X.XSelectInput.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_long]
    X.XNextEvent.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
    X.XMapWindow.argtypes = [ctypes.c_void_p, ctypes.c_ulong]
    X.XConfigureWindow.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_uint, ctypes.c_char_p]
    X.XMoveResizeWindow.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_int, ctypes.c_int, ctypes.c_uint, ctypes.c_uint]
    X.XGetGeometry.argtypes = [ctypes.c_void_p, ctypes.c_ulong] + [ctypes.c_void_p] * 7
    X.XFlush.argtypes = [ctypes.c_void_p]
    X.XQueryTree.argtypes = [ctypes.c_void_p, ctypes.c_ulong] + [ctypes.c_void_p] * 4
    X.XGetWindowAttributes.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_char_p]
    X.XGetWindowProperty.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_ulong, ctypes.c_long, ctypes.c_long,
                                     ctypes.c_int, ctypes.c_ulong] + [ctypes.c_void_p] * 5
    X.XFree.argtypes = [ctypes.c_void_p]
    X.XStringToKeysym.restype = ctypes.c_ulong
    X.XStringToKeysym.argtypes = [ctypes.c_char_p]
    X.XKeysymToKeycode.argtypes = [ctypes.c_void_p, ctypes.c_ulong]
    XT = ctypes.CDLL("libXtst.so.6")
    XT.XTestFakeKeyEvent.argtypes = [ctypes.c_void_p, ctypes.c_uint, ctypes.c_int, ctypes.c_ulong]
full = set()                           # okna, ktore spravca dal na celu obrazovku
root = []


@ctypes.CFUNCTYPE(ctypes.c_int, ctypes.c_void_p)
def gone(_) -> int:
    """Xvfb skoncil: Xlib by inak ukoncil cely proces skor, nez sa vypise chyba skusky."""
    while True:
        time.sleep(60)


@ctypes.CFUNCTYPE(ctypes.c_int, ctypes.c_void_p, ctypes.c_void_p)
def ignore(_, __) -> int:
    """Okno zmizlo medzi zoznamom okien a dotazom na neho: Xlib by inak ukoncil cely proces."""
    return 0


def server() -> tuple:
    """Xvfb na prvom volnom cisle od 77 a spojenie s nim: (proces, meno obrazovky, spojenie). Pod WSLg nejde
    -displayfd: /tmp/.X11-unix je len na citanie a server pocuva len na abstraktnom sokete. Zamok v /tmp
    obsadeneho cisla Xvfb hned ukonci: spojenie by inak islo na cudzi server."""
    X.XSetIOErrorHandler(gone)
    X.XSetErrorHandler(ignore)
    for n in range(77, 100):
        x = subprocess.Popen(["Xvfb", f":{n}", "-screen", "0", f"{MW}x{MH}x24", "-nolisten", "tcp"],
                             stderr=subprocess.DEVNULL)
        time.sleep(0.3)
        for _ in range(50):
            dpy = x.poll() is None and X.XOpenDisplay(f":{n}".encode())
            if dpy or x.poll() is not None:
                break
            time.sleep(0.1)
        if dpy:
            return x, f":{n}", dpy
        x.kill()
        x.wait()
    raise AssertionError("Xvfb sa nespustil")


def wm(dpy: int, ready: threading.Event) -> None:
    """Spravca okien: okno ukaze, polohu a velkost mu da, ako pyta, a celu obrazovku zapne a vypne, ked o nu
    SDL poziada spravou _NET_WM_STATE. Bez neho SDL celu obrazovku nespravi.
    shortcut: posunutia v strukturach XEvent su pre 64-bitovy Linux."""
    root.append(X.XDefaultRootWindow(dpy))
    state, fs = (X.XInternAtom(dpy, name, 0) for name in (b"_NET_WM_STATE", b"_NET_WM_STATE_FULLSCREEN"))
    X.XSelectInput(dpy, root[0], 0x180000)                       # SubstructureRedirectMask | SubstructureNotifyMask
    ready.set()
    home, e = {}, ctypes.create_string_buffer(192)
    while True:
        X.XNextEvent(dpy, e)
        kind, = struct.unpack_from("=i", e.raw)
        if kind == 20:                                            # MapRequest
            X.XMapWindow(dpy, struct.unpack_from("=Q", e.raw, 40)[0])
        elif kind == 23:                                          # ConfigureRequest: okno, poloha, velkost, ram, sused, poradie
            win, x, y, w, h, b, above, detail, mask = struct.unpack_from("=Q5i4xQi4xQ", e.raw, 40)
            X.XConfigureWindow(dpy, win, mask & 0x7F, struct.pack("=5i4xQi4x", x, y, w, h, b, above, detail))
        elif kind == 33:                                          # ClientMessage: okno, typ, format, data
            win, what, _, action, one, two = struct.unpack_from("=QQi4xqQQ", e.raw, 32)
            on = action == 1 or action == 2 and win not in full   # 0 vypni, 1 zapni, 2 prepni
            if what == state and fs in (one, two) and on != (win in full):
                if on:
                    g = [ctypes.c_ulong(), *(ctypes.c_int() for _ in range(2)), *(ctypes.c_uint() for _ in range(4))]
                    X.XGetGeometry(dpy, win, *map(ctypes.byref, g))
                    home[win] = [v.value for v in g[1:5]]
                    full.add(win)
                    X.XMoveResizeWindow(dpy, win, 0, 0, MW, MH)
                else:
                    full.discard(win)
                    X.XMoveResizeWindow(dpy, win, *home.pop(win))
        X.XFlush(dpy)


def xdo(*args) -> str:
    return subprocess.run(["xdotool", *map(str, args)], capture_output=True, text=True).stdout.strip()


def wait(test, what: str):
    for _ in range(100):
        got = test()
        if got:
            return got
        time.sleep(0.1)
    raise AssertionError(what)


def windows(pattern: str) -> list:
    """Viditelne okna, ktorych meno (_NET_WM_NAME) sedi so vzorom. xdotool search cita WM_NAME a okno s hlaskou
    SDL ho ma v kodovani, ktore Xlib neprecita."""
    title, utf8 = (X.XInternAtom(look, atom, 0) for atom in (b"_NET_WM_NAME", b"UTF8_STRING"))
    r, p, kids, n = ctypes.c_ulong(), ctypes.c_ulong(), ctypes.POINTER(ctypes.c_ulong)(), ctypes.c_uint()
    X.XQueryTree(look, X.XDefaultRootWindow(look), *map(ctypes.byref, (r, p, kids, n)))
    found = []
    for w in kids[:n.value]:
        a, t, f, items, after, data = (ctypes.create_string_buffer(256), ctypes.c_ulong(), ctypes.c_int(),
                                       ctypes.c_ulong(), ctypes.c_ulong(), ctypes.c_void_p())
        X.XGetWindowProperty(look, w, title, 0, 256, 0, utf8, *map(ctypes.byref, (t, f, items, after, data)))
        if not data.value:
            continue
        name = ctypes.string_at(data, items.value).decode()
        X.XFree(data)
        if X.XGetWindowAttributes(look, w, a) and struct.unpack_from("=i", a.raw, 92)[0] == 2 and re.search(pattern, name):
            found.append(str(w))                                  # 2 = IsViewable
    if kids:
        X.XFree(kids)
    return found


def launch(*args, env=None) -> tuple:
    """Appka a riadky, ktore pise na chybovy vystup (citaju sa vo vlakne, kym bezi)."""
    proc, err = subprocess.Popen([EXE, *args], stderr=subprocess.PIPE, text=True, env=env), []

    def read() -> None:
        for line in proc.stderr:
            err.append(line)

    threading.Thread(target=read, daemon=True).start()
    return proc, err


def state(win: str) -> tuple:
    """(na celej obrazovke, (x, y, sirka, vyska), titulok)"""
    g = dict(line.split("=") for line in xdo("getwindowgeometry", "--shell", win).split("\n") if "=" in line)
    return int(win) in full, (int(g["X"]), int(g["Y"]), int(g["WIDTH"]), int(g["HEIGHT"])), xdo("getwindowname", win)


def grab(win: str) -> tuple:
    """Vnutro okna, ako ho appka nakreslila: (sirka, vyska, body R, G, B)."""
    w, h = state(win)[1][2:]
    shot = subprocess.run(["import", "-window", win, "-depth", "8", "rgb:-"], capture_output=True).stdout
    assert len(shot) == w * h * 3, f"snimka okna: {len(shot)} bajtov pri {w}x{h}"
    return w, h, shot


def key(*keys) -> None:
    xdo("key", *keys)
    time.sleep(0.4)


def tap(sym: str) -> None:
    """Klaves cez XTest po jeho keycode: xdotool k Alt_R a Super_R stlaci aj lavy Alt a lavy Super."""
    code = X.XKeysymToKeycode(look, X.XStringToKeysym(sym.encode()))
    for down in (1, 0):
        XT.XTestFakeKeyEvent(look, code, down, 0)
        X.XFlush(look)
    time.sleep(0.4)


def mouse(win: str, x: int, y: int, *actions) -> None:
    """Kurzor na x, y vnutra okna (skutocny pohyb, okno ho dostane), potom akcie xdotool, napr. mousedown 1."""
    xdo("mousemove", "--window", win, "--sync", x, y)
    time.sleep(0.1)
    for a in actions:
        xdo(*a.split())
        time.sleep(0.4)                                           # odpoved Amigy na stlacenie stihne prist


def hold(name: str, down: bool) -> None:
    xdo("keydown" if down else "keyup", name)


def focus(win: str) -> None:
    xdo("windowfocus", "--sync", win)


def away() -> None:
    """Kurzor mimo okna; na celej obrazovke na pasik: Amige nic."""
    xdo("mousemove", "--sync", 0, MH - 1)


def typed(text: str) -> None:
    xdo("type", "--delay", 20, text)
    time.sleep(0.2)


def dismiss(box: str) -> None:
    """Okno s hlaskou zavriet: je v detskom procese SDL, kill ho nezavrie."""
    focus(box)
    key("Return")


if WIN:
    from windesk import away, dismiss, focus, grab, hold, key, mouse, start, state, tap, typed, windows  # noqa: E402,F811


def room(cw: int, ch: int) -> bool:
    """Zmesti sa okno s vnutrom cw x ch na obrazovku? Na Windows ho appka da do pracovnej plochy aj s ramom.
    shortcut: na Windows odhad 20 a 80 bodov za ram okna a listu uloh; staci, kym ziadny pripad nelezi pri hranici."""
    return cw + (20 if WIN else 0) <= MW and ch + (80 if WIN else 0) <= MH


def origin(cw: int, ch: int, sw: int, sh: int) -> tuple:
    """Kde v okne cw x ch lezi obraz sw x sh, ako ho tam da centre() vo view.c (vyrez este neposunuty)."""
    return rk.fit(0, cw, sw), rk.fit(0, ch, sh + rk.BAR if ch >= sh + rk.BAR else sh)


def wide(sw: int, cw: int) -> int:
    """Sirka okna s pasikom pri obraze sw: aspon najuzsie okno. To sa skuska nauci z prveho okna sirsieho nez obraz
    (cw), dalej ho uz len porovnava."""
    global least
    if not least and cw > sw:
        least = cw
    return max(sw, least)


def strip(cw: int, ch: int, sw: int, sh: int) -> tuple:
    """Pasik v okne cw x ch pri obraze sw x sh: (lavy okraj, horny okraj, sirka), ako strip() vo view.c."""
    width = min(max(sw, least), cw)
    return (cw - width) // 2, (ch - sh - rk.BAR) // 2 + sh if ch >= sh + rk.BAR else ch - rk.BAR, width


def runs(shot: bytes, cw: int, x0: int, top: int, width: int, gap: int) -> list:
    """Texty pasika ako [prvy, posledny stlpec, najjasnejsia zlozka]: stlpce s niecim nie ciernym, oddelene aspon gap
    prazdnymi stlpcami."""
    out, empty = [], gap
    for x in range(x0, x0 + width):
        peak = max(max(shot[((top + row) * cw + x) * 3:((top + row) * cw + x) * 3 + 3]) for row in range(rk.BAR))
        if peak > 0x30 and empty >= gap:
            out.append([x, x, peak])
        elif peak > 0x30:
            out[-1][1:] = [x, max(out[-1][2], peak)]
        empty = 0 if peak > 0x30 else empty + 1
    return out


def zones(shot: bytes, cw: int, x0: int, top: int, width: int, most: int, keys: bool) -> dict:
    """Miesta v pasiku, ako ich klada report() vo view.c, podla obrazu: rola -> [od, po]. Na pravom konci zvacsenia
    (1 az 3 = nasobky, ktore sa zmestia, 0 = MAX; texty bez medzier, medzi nimi aspon 4 body: tolko je medzi
    dvoma bielymi tlacidlami). Pred nimi, ked keys (rada v pasiku ich vypusti): seda ciara, CTRL+F12 QUIT (6),
    ciara, F12 HIDE BAR (5), ciara a F11 (4). Ciara je text bez jasneho bodu ako pomlcka nezmeranej hodnoty: tie
    su vlavo. Na klavesy sa klika 8 bodov pred ciarou za nimi (ich miesto siaha az po 6 bodov pred nu), na QUIT
    8 bodov za ciarou pred nim."""
    texts, roles = runs(shot, cw, x0, top, width, 3), [r for r in (1, 2, 3) if r <= most] + [0] if most > 1 else []
    out = {r: t[:2] for r, t in zip(roles, texts[len(texts) - len(roles):])}
    if keys:
        lines = [r for r in texts[:len(texts) - len(roles)] if r[2] <= 0x90][-3 if most > 1 else -2:]
        assert len(lines) == (3 if most > 1 else 2) and (not roles or lines[-1] == texts[-len(roles) - 1]), \
            f"ciary v pasiku: {texts}"
        out.update({4: [lines[0][0] - 8] * 2, 5: [lines[1][0] - 8] * 2, 6: [lines[1][1] + 8] * 2})
    return out


def white(shot: bytes, cw: int, y: int) -> list:
    """Biele useky riadku y: [prvy, posledny bod] kazdeho (svietiace tlacidla zvacsenia)."""
    runs = []
    for x in range(cw):
        if shot[(y * cw + x) * 3:(y * cw + x) * 3 + 3] == b"\xff\xff\xff":
            if runs and runs[-1][1] == x - 1:
                runs[-1][1] = x
            else:
                runs.append([x, x])
    return runs


def lit(z: dict, zoom: int, most: int) -> list:
    """Biele useky, ake maju svietit: tlacidlo platneho nasobku a MAX, ked je to ten najvacsi."""
    on = ([zoom] if zoom <= 3 else []) + ([0] if zoom == most else []) if most > 1 else []
    return sorted(z[r] for r in on)


def shown(win: str, w: int, h: int) -> bool:
    """Je pasik vidiet? Obraz falosnej Amigy je cierny, pasik ma texty."""
    cw, ch, shot = grab(win)
    top = strip(cw, ch, w, h)[1]
    return any(shot[top * cw * 3:(top + rk.BAR) * cw * 3])


def case(name: str, w: int, h: int, port: int) -> None:
    ready, stop, got, code = threading.Event(), threading.Event(), bytearray(), None
    threading.Thread(target=amiga, args=(port, w, h, ready, got, stop), daemon=True).start()
    ready.wait(5)
    away()
    proc, _ = launch(f"127.0.0.1:{port}")                         # adresa s portom ako v uvodnom okne
    fits, want = room(max(w, least), h + rk.BAR), []
    inp = rk.Input(lambda *event: want.append(struct.pack(rk.IN, *event)))
    try:
        win = wait(lambda: windows("^RemoteKIT by"), f"{name}: okno sa neotvorilo")[0]
        wait(lambda: state(win)[0] != fits, f"{name}: okno nie je na celej obrazovke")
        if not fits and not WIN:                                  # kurzor do stredu este bez fokusu: Amiga dostane len
            mouse(win, MW // 2, MH // 2)                          # tuto polohu, az ked ho okno ma (skryta plocha
            inp.pointer(MW // 2, MH // 2)                         # Windows fokus nedava)
        focus(win)
        time.sleep(2.5)                                           # prvy obraz, casovac, prvy pasik
        first = state(win)
        assert "Connected to 127.0.0.1 for 0:0" in first[2] and first[2].endswith(f"|   {w}x{h}"), first
        if fits:
            assert not first[0] and first[1][2:] == (wide(w, first[1][2]), h + rk.BAR), first
        else:                                                     # okno sa nezmesti: zacina na celej obrazovke
            assert first[0] and first[1] == (0, 0, MW, MH), first
        cw, ch, shot = grab(win)
        x0, top, width = strip(cw, ch, w, h)
        bar = shot[top * cw * 3:(top + rk.BAR) * cw * 3]
        assert any(bar), f"{name}: pasik nie je nakresleny"
        left = [bar[(row * cw + x) * 3:(row * cw + x) * 3 + 3] for row in range(rk.BAR) for x in range(x0, x0 + 250)]
        assert any(min(p) > 0x90 for p in left), f"{name}: meno hodnoty v pasiku nie je biele"
        assert any(p[1] > 0x90 and p[0] < 0x80 and p[2] < 0x80 for p in left), f"{name}: hodnota v pasiku nie je zelena"
        most = max(min(MW // w, MH // h), 1)
        z = zones(shot, cw, x0, top, width, most, True)
        assert white(shot, cw, top + 3) == lit(z, 1, most), f"{name}: tlacidla zvacsenia {white(shot, cw, top + 3)}"
        f12 = [shot[(y * cw + x) * 3:(y * cw + x) * 3 + 3]           # medzi prvou a druhou ciarou
               for y in range(top, top + rk.BAR) for x in range(z[4][0] + 12, z[5][0] + 8)]
        assert any(p[1] > 0x90 and p[0] < 0x80 and p[2] < 0x80 for p in f12) and any(min(p) > 0x90 for p in f12), \
            f"{name}: F12 v pasiku nie je zelene s bielym HIDE BAR"
        if fits:                                                  # v okne lezi obraz hore v strede: o ox od laveho okraja
            ox = origin(cw, ch, w, h)[0]
            key("a")
            inp.scancode(0x1E, 0, 0), inp.scancode(0x1E, 1, 0)
            for sym, sc in (("Alt_R", 0x138), ("Up", 0x148)):     # rozsirene scancody
                tap(sym)
                inp.scancode(sc, 0, 0), inp.scancode(sc, 1, 0)
            for sym, vk in (("Super_L", 0x5B), ("Super_R", 0x5C)):      # klavesy Amiga; na Windows ich berie len hak
                tap(sym)                                                # klavesnice, sprava oknu Amige nic neposle
                if not WIN:
                    inp.win(vk, False, False), inp.win(vk, True, False)
            if WIN:                                               # Alt+F4 pocas spojenia ide Amige, okno ostava
                key("alt+F4")
                inp.scancode(0x38, 0, 0), inp.scancode(0x3E, 0, 0), inp.scancode(0x3E, 1, 0), inp.scancode(0x38, 1, 0)
                assert windows("^RemoteKIT by") == [win], f"{name}: Alt+F4 pocas spojenia zavrel okno"
            else:                                                 # fokus skryta plocha Windows nedava
                hold("shift", True)                               # Shift dole a okno strati fokus: Amiga ho dostane pusteny
                time.sleep(0.3)
                focus(root[0])
                time.sleep(0.6)                                   # stratu fokusu ohlasi SDL po 200 ms
                hold("shift", False)
                focus(win)
                time.sleep(0.6)
                inp.scancode(0x2A, 0, 0), inp.release()
                for _ in range(2):                                # Caps Lock prepnuty v inom okne: Amiga ho dostane
                    focus(root[0])                                # po navrate okna, zapnuty a potom vypnuty
                    time.sleep(0.6)
                    xdo("key", "Caps_Lock")
                    focus(win)
                    time.sleep(0.6)
                    inp.key(0x62, True)
            mouse(win, ox + 100, 50, "mousedown 1", "mouseup 1")  # klik na listu okna bez pohybu: okno sa nemeni
            inp.button(0x68, 0x4000, True, 100, 50), inp.button(0x68, 0x4000, False, 100, 50)
            if not WIN:                                           # na skrytej ploche Windows SDL po pohybe kurzor strati
                mouse(win, ox + 300, 200, "mousedown 1")          # tahanie obrysom: kurzor Amigy stoji, na konci
                mouse(win, ox + 350, 230, "mouseup 1")            # ziadost o presun okna o cestu kurzora
                inp.button(0x68, 0x4000, True, 300, 200), inp.button(0x68, 0x4000, False, 300, 200)
                want.append(struct.pack(rk.IN, rk.CHANGE, 0, 280 + 50, 190 + 30, 0))
                inp.pointer(350, 230)                             # kurzor ostal, kde tlacidlo pustilo: Amiga za nim dojde
            mouse(win, ox + 10, 10, "mousedown 3", "mouseup 3")   # prave tlacidlo
            inp.button(0x69, 0x2000, True, 10, 10), inp.button(0x69, 0x2000, False, 10, 10)
            mouse(win, ox + 40, 30, "click 4")                    # koliesko o krok hore: kurzor Amigy najprv sem
            inp.pointer(40, 30), inp.key(0x7A, True), inp.key(0x7A, False)
            mouse(win, 5, h + 5)                                  # pohyb nad pasikom Amige nepatri
            if ox:                                                # ani klik vedla obrazu
                mouse(win, ox - 5, 50, "click 1")
        key("F11")                                                # F11 tam a spat, F12 dvakrat: Amiga nedostane nic
        there = state(win)
        key("F11")
        back = state(win)
        key("F12")                                                # v okne sa okno zmensi na obraz: cierny pas neostane
        assert not shown(win, w, h), f"{name}: F12 pasik neskryl"
        assert state(win)[1] == (back[1] if back[0] else back[1][:2] + (w, h)), f"{name}: okno bez pasika {state(win)}"
        key("F12")
        assert state(win)[:2] == back[:2], f"{name}: druhe F12 okno nevratilo: {state(win)} {back}"
        assert there[0] != first[0] and back[:2] == first[:2], f"{name}: F11 neprepina tam a spat: {first} {there} {back}"
        if there[0]:
            assert there[1] == (0, 0, MW, MH), there
        for r in (6, 5, 4):                                       # kliky na texty klavesov; 3 body pod hornym okrajom
            mouse(win, sum(z[r]) // 2, top + 3, "click 1")        # pasika, nech kurzor vyrez neposuva
            if r == 6:                                            # koniec na klik nie je: okno ostava, ako bolo
                assert state(win)[:2] == back[:2] and shown(win, w, h), f"{name}: klik na QUIT nieco spravil"
            elif r == 5:                                          # klik pasik skryje, F12 ho vrati
                assert not shown(win, w, h) and state(win)[1] == (back[1] if back[0] else back[1][:2] + (w, h)), \
                    f"{name}: klik na HIDE BAR pasik neskryl"
                key("F12")
        assert state(win)[:2] == there[:2], f"{name}: klik na prepinac neprepol"
        cx, cy, (tw, th) = sum(z[4]) // 2, top + 3, there[1][2:]     # SDL po prepnuti prenieslo kurzor na to
        (px, py), (sx, sy, sw) = origin(tw, th, w, h), strip(tw, th, w, h)   # iste miesto v okne: Amiga dostane bod
        if not WIN and 0 <= cx - px < w and 0 <= cy - py < h and not (sx <= cx < sx + sw and sy <= cy < sy + rk.BAR):
            inp.pointer(cx - px, cy - py)                         # pod nim (okno bez fokusu na Windows ho neposle)
        body = bytes(got)
        if w > MW and not WIN:                                    # obraz vacsi nez obrazovka: kurzor pri pravom okraji
            mouse(win, MW - 1, MH // 2)                           # posuva vyrez, az kym nie je vidiet pravy okraj obrazu
            time.sleep(1)
            mouse(win, MW - 1, MH // 2, "mousedown 1", "mouseup 1")
            tail = []
            rk.Input(lambda *event: tail.append(struct.pack(rk.IN, *event))).button(0x68, 0x4000, True, w - 1, MH // 2)
            tail.append(struct.pack(rk.IN, rk.MOUSE, 0xE8, 0, 0, 0x8000))
            after = bytes(got)[len(body):]
            assert after.endswith(b"".join(tail)) and all(c == rk.POINTER for c in after[:-16:8]), \
                f"{name}: posun vyrezu: Amiga dostala {after.hex(' ', 8)}"
        assert body == b"".join(want), f"{name}: Amiga dostala {body.hex(' ', 8)}, cakala {b''.join(want).hex(' ', 8)}"
        stop.set()                                                # Amiga konci: okno ostava a povie to
        time.sleep(1)
        assert state(win)[2].endswith("|   Disconnected from 127.0.0.1"), state(win)
        key("F11")                                                # F11 ide aj po konci spojenia
        assert state(win)[0] == first[0], f"{name}: F11 po konci spojenia"
        cw, ch, shot = grab(win)                                  # dlhe hlasenie o konci: v uzkom okne bez textov klavesov
        x0, top, width = strip(cw, ch, w, h)
        keys = any(r[2] <= 0x90 for r in runs(shot, cw, x0, top, width, 3))     # seda ciara je len medzi klavesmi
        assert keys == (cw > least), f"{name}: texty klavesov pri hlaseni o konci v okne {cw}: {keys}"
        key("ctrl+F12")                                           # okno sa zavrie
        code = proc.wait(10)
        assert code == 0, f"{name}: appka skoncila s kodom {code}"
    finally:
        stop.set()
        proc.kill()                                               # po uspechu uz nebezi; pri chybe nesmie ostat visiet
        proc.wait()
        print(name, "OK" if code == 0 else "ZLYHALO")


def late(port: int) -> None:
    """Dlhy prechod: obraz ide, ping caka na jeho koniec. Pasik nesmie zcerveniet (AMIGA IS NOT ANSWERING)."""
    ready, stop, slow = threading.Event(), threading.Event(), threading.Event()
    threading.Thread(target=amiga, args=(port, 640, 400, ready, bytearray(), stop, slow), daemon=True).start()
    ready.wait(5)
    proc, _ = launch(f"127.0.0.1:{port}")
    try:
        win = wait(lambda: windows("^RemoteKIT by"), "late: okno sa neotvorilo")[0]
        assert slow.wait(15), "late: dlhy prechod nezacal"
        time.sleep(2.2)                                           # ping caka uz vyse sekundy: casovac ho videl
        for n in range(20):                                       # do 2 s po konci prechodu: jeho cas nie je ping
            cw, ch, shot = grab(win)
            top = strip(cw, ch, 640, 400)[1]
            bar = shot[top * cw * 3:(top + rk.BAR) * cw * 3]
            red = any(bar[i] > 0xC0 and bar[i + 1] < 0x70 and bar[i + 2] < 0x70 for i in range(0, len(bar), 3))
            assert not red, f"late: {'pocas' if n < 8 else 'po'} dlhom prechode je pasik cerveny"
            time.sleep(0.2)
        print("late OK")
    finally:
        stop.set()
        proc.kill()
        proc.wait()


def odd() -> None:
    """Nezmyselne argumenty: hlaska RemoteKITu v okne aj v terminali."""
    for args in ["127.0.0.1:99999", "127.0.0.1 0", "127.0.0.1 abc", "127.0.0.1:6911 6912", "127.0.0.1 1 2"]:
        proc, err = launch(*args.split())
        try:
            wait(lambda: any("Bad address or port" in line for line in err), f"odd: {args}: hlaska v terminali")
            dismiss(wait(lambda: windows("^RemoteKIT$"), f"odd: {args}: okno s hlaskou sa neukazalo")[0])
            assert proc.wait(5) == 1, f"odd: {args}: kod {proc.returncode}"
        finally:
            proc.kill()
            proc.wait()
    print("odd OK")


def tiles(port: int) -> None:
    """Vela dlazdic v jednom kuse zo siete: okno ich nakresli naraz a ukaze vsetky, nie len poslednu. Potom koniec
    s drzanym Ctrl: Amiga ho dostane pusteny."""
    scr = pview.Screen(640, 384, pview.CHUNKY, 4, 12, 0, 640 * 4, 1, 1, b"Tiles")
    spots = [(x, y) for y in range(0, 384, 64) for x in range(0, 640, 64)]
    colours = [bytes(((i * 37) & 255, (i * 91) & 255, 200)) for i in range(len(spots))]          # R, G, B

    def tiled(rgb: list) -> bytes:                                # dlazdica 64 x 64 = 16 behov po 256 bodov BGRA
        return b"".join(struct.pack(pview.MSG, x, y, 64, 64, 16) + (c[::-1] + b"\xff") * 16 for (x, y), c in zip(spots, rgb))

    def right(win: str) -> bool:
        cw, ch, shot = grab(win)
        ox, oy = origin(cw, ch, 640, 384)
        at = [((oy + y + 32) * cw + ox + x + 32) * 3 for x, y in spots]          # stred kazdej dlazdice
        return all(shot[i:i + 3] == c for i, c in zip(at, colours))

    ready, stop, step, got, want = threading.Event(), threading.Event(), threading.Event(), bytearray(), []
    screens = [(scr, tiled([b"\0\0\0"] * len(spots))), (None, tiled(colours))]
    threading.Thread(target=amiga4, args=(port, screens, ready, got, stop, step), daemon=True).start()
    ready.wait(5)
    away()
    proc, _ = launch("127.0.0.1", str(port))
    inp = rk.Input(lambda *event: want.append(struct.pack(rk.IN, *event)))
    try:
        win = wait(lambda: windows("^RemoteKIT by"), "tiles: okno sa neotvorilo")[0]
        time.sleep(2)                                             # prvy obraz je nakresleny
        step.set()
        wait(lambda: right(win), "tiles: okno neukazalo vsetky dlazdice")
        focus(win)
        time.sleep(0.6)
        hold("ctrl", True)                                        # pustenie Ctrl uz okno neuvidi
        time.sleep(0.4)
        key("F12")
        code = proc.wait(10)
        hold("ctrl", False)
        inp.scancode(0x1D, 0, 0), inp.release()
        time.sleep(0.5)                                           # Amiga docita, co appka poslala pred koncom
        assert code == 0, f"tiles: appka skoncila s kodom {code}"
        assert bytes(got) == b"".join(want), f"tiles: Amiga dostala {bytes(got).hex(' ', 8)}, cakala {b''.join(want).hex(' ', 8)}"
        print("tiles OK")
    finally:
        stop.set()
        proc.kill()
        proc.wait()


def native(port: int) -> None:
    """Obrazovky cipov a zmena obrazovky: hires bez prekladania (bod dvakrat vyssi), potom 16-bitova RTG, potom
    obrazovka, ktoru appka citat nevie. Kontroluje velkost okna, body v nom, prepocet mysi a tlacidla zvacsenia.
    Okno nema fokus: kurzor, ktory pri zmene okna osta nad obrazom, Amiga nedostane, kliky ano (ako na Windows)."""
    a = pview.Screen(640, 256, pview.PLANAR, 2, 0, 0, 80, 22, 44, b"Hires")
    b = pview.Screen(320, 200, pview.CHUNKY, 2, 7, 0, 640, 1, 1, b"Game")
    c = pview.Screen(320, 256, pview.NONE, 0, 0, 0, 0, 1, 1, b"HAM")
    mark = {a: (100, 25), b: (10, 5)}                             # jeden bod inej farby nez okolie
    one = bytearray(b"\1" * (640 * 256))
    one[25 * 640 + 100] = 3
    two = bytearray(bytes((0, 0, 255, 0)) * (320 * 200))          # cervena, biely bod
    two[(5 * 320 + 10) * 4:(5 * 320 + 10) * 4 + 3] = b"\xff\xff\xff"
    colour = {a: (bytes((0x11, 0x22, 0x33)), bytes((0xFF, 0xEE, 0xDD))), b: (b"\xff\0\0", b"\xff\xff\xff")}     # R, G, B
    screens = [(a, pview.palette([0, 0x112233, 0x445566, 0xFFEEDD]) + pview.lines(a, 0, pview.encode(a, bytes(one)))),
               (b, pview.lines(b, 0, pview.encode(b, bytes(two)))), (c, b"")]
    screens.append(screens[1])                                    # po HAM znova citatelna
    ready, stop, step, got, code = threading.Event(), threading.Event(), threading.Event(), bytearray(), None
    threading.Thread(target=amiga4, args=(port, screens, ready, got, stop, step), daemon=True).start()
    ready.wait(5)
    away()
    proc, _ = launch("127.0.0.1", str(port))
    want = []
    inp = rk.Input(lambda *event: want.append(struct.pack(rk.IN, *event)))

    def check(scr, shape, pick, was) -> tuple:
        """Okno ukazuje obrazovku scr so zvacsenim podla volby pick (was = predtym bolo oknom): velkost, body
        okolo znacky, prepocet mysi, tlacidla zvacsenia. Vrati (ci je na celej obrazovke, y v pasiku, stredy
        miest v pasiku podla roly)."""
        most = max(min(MW // (scr.w * shape[0]), MH // (scr.h * shape[1])), 1)
        zoom = most if pick == 0 else min(pick, most)
        zx, zy = shape[0] * zoom, shape[1] * zoom
        sw, sh = scr.w * zx, scr.h * zy
        full_, (_, _, cw, ch), title = state(win)
        assert title.endswith(f"|   {scr.w}x{scr.h}"), title
        if full_:
            assert (cw, ch) == (MW, MH), (scr.title, cw, ch)
        else:
            assert (cw, ch) == (wide(sw, cw), sh + rk.BAR), (scr.title, zoom, cw, ch)
        assert not full_ or not was or not room(max(sw, least), sh + rk.BAR), f"{scr.title}: okno islo na celu obrazovku"
        (ox, oy), (x0, top, width) = origin(cw, ch, sw, sh), strip(cw, ch, sw, sh)
        shot = grab(win)[2]
        z = zones(shot, cw, x0, top, width, most, False)

        def at(x: int, y: int) -> bytes:
            return shot[(y * cw + x) * 3:(y * cw + x) * 3 + 3]

        on = white(shot, cw, top + 3)
        assert on == lit(z, zoom, most), f"{scr.title}: biele tlacidla {on}, maju byt {lit(z, zoom, most)}"
        if scr in mark:                                           # bod Amigy je v okne obdlznik zx x zy
            (mx, my), (base, dot) = mark[scr], colour[scr]
            x1, y1 = ox + mx * zx, oy + my * zy
            for x, y, want_px in [(x1 + i, y1 + j, dot) for i in range(zx) for j in range(zy)] + \
                    [(x1 - 1, y1, base), (x1 + zx, y1, base), (x1, y1 - 1, base), (x1, y1 + zy, base),
                     (ox, y1, base), (ox + sw - 1, y1, base), (x1, oy, base)]:        # aj okraje obrazu
                assert at(x, y) == want_px, f"{scr.title}: bod okna {x},{y} je {at(x, y).hex()}, ma byt {want_px.hex()}"
            assert at(ox - 1, y1) == b"\0\0\0" if ox else True, f"{scr.title}: vedla obrazu nie je cierna"
        else:
            assert at(ox + sw // 2, oy + sh // 3) == b"\0\0\0", f"{scr.title}: obraz nie je cierny"
        mouse(win, ox + 300 * zx + zx - 1, oy + 100 * zy + zy - 1, "mousedown 1", "mouseup 1")    # posledny bod okna toho bodu Amigy
        inp.button(0x68, 0x4000, True, 300, 100), inp.button(0x68, 0x4000, False, 300, 100)
        assert bytes(got) == b"".join(want), f"{scr.title}: Amiga dostala {bytes(got).hex(' ', 8)}, cakala {b''.join(want).hex(' ', 8)}"
        return full_, top + rk.BAR // 2, {r: sum(span) // 2 for r, span in z.items()}

    def press(x: int, y: int) -> None:
        mouse(win, x, y, "click 1")
        time.sleep(0.6)

    try:
        win = wait(lambda: windows("^RemoteKIT by"), "okno sa neotvorilo")[0]
        time.sleep(2.5)
        full_, y, spots = check(a, (1, 2), 1, True)
        if 2 in spots:
            press(spots[2], y)                                    # 2X
        full_, y, spots = check(a, (1, 2), 2, not full_)
        step.set()                                                # ina obrazovka: zvacsenie ostava zvolene
        time.sleep(1.5)
        full_, y, spots = check(b, (1, 1), 2, not full_)
        press(spots[0], y)                                        # MAX
        full_ = check(b, (1, 1), 0, not full_)[0]
        step.set()                                                # HAM: cierny obraz, mys ide dalej
        time.sleep(1.5)
        check(c, (1, 1), 0, not full_)
        title = state(win)[2]                                     # casovac prave obnovil pasik: dalsi raz o sekundu
        for _ in range(600):                                      # titulok nesie cas spojenia, meni sa kazdu sekundu
            if state(win)[2] != title:
                break
            time.sleep(0.005)
        title = state(win)[2]
        step.set()                                                # po HAM citatelna: v pasiku nesmie ostat hlasenie
        for _ in range(100):                                      # HAM, ani kym ho casovac neobnovi; obraz Game je cerveny
            cw, ch, shot = grab(win)
            i = (ch // 2 * cw + cw // 2) * 3
            if shot[i:i + 3] == b"\xff\0\0":
                break
            time.sleep(0.05)
        assert shot[i:i + 3] == b"\xff\0\0", "obrazovka po HAM neprisla"
        warn = any(m.start() % 3 == 0 for m in re.finditer(rb"[\xd1-\xff][\xb1-\xdf][\0-\x2f]", shot))    # WARN v layout.h
        assert not warn or state(win)[2] != title, "po HAM ostalo v pasiku jeho hlasenie"
        if state(win)[2] != title:
            print("native: pasik po HAM neovereny, casovac bol rychlejsi (PC pretazene)")
        stop.set()
        time.sleep(1)
        assert state(win)[2].endswith("|   Disconnected from 127.0.0.1"), state(win)
        focus(win)
        time.sleep(0.4)
        key("alt+F4" if WIN else "ctrl+F12")                      # Alt+F4 okno po konci spojenia zavrie
        code = proc.wait(10)
        assert code == 0, f"appka skoncila s kodom {code}"
    finally:
        stop.set()
        proc.kill()
        proc.wait()
        print("native", "OK" if code == 0 else "ZLYHALO")


def rows(win: str, tab: int) -> list:
    """Zoznam uvodneho okna ako sirky textov riadkov v bodoch: kde v riadku konci to, co ma inu farbu nez jeho
    podklad. Riadky list() a ROW_H z choose.c."""
    cw, _, shot = grab(win)
    out, lx, ly, lh = [], 16, 37, 183 if tab == 0 else 147
    for i in range((lh - 3) // 16):
        y0 = ly + 2 + i * 16
        ink = [x for y in range(y0, y0 + 16) for x in range(lx + 2, lx + 406)
               if shot[(y * cw + x) * 3:(y * cw + x) * 3 + 3] != shot[(y0 * cw + lx + 405) * 3:(y0 * cw + lx + 405) * 3 + 3]]
        if not ink:
            break
        out.append(max(ink) - (lx + 2 + 4) + 1)                   # text zacina 4 body od okraja riadku
    return out


def chooser(port: int) -> None:
    home = tempfile.mkdtemp(prefix="remotekit-test-\u010d-")    # diakritika v ceste ako v mene pouzivatela
    book = pathlib.Path(home, *(["AppData", "Roaming"] if WIN else []), "RemoteKIT", "internet.txt")
    book.parent.mkdir(parents=True)
    book.write_bytes(b"127.0.0.99:7001\n")                       # dlhsia nez "No Amiga found"
    env = dict(os.environ, **{"USERPROFILE" if WIN else "XDG_DATA_HOME": home})   # zoznam adries pouzivatela ostava
    ready, stop, code = threading.Event(), threading.Event(), None
    threading.Thread(target=answers, args=(port, stop), daemon=True).start()
    threading.Thread(target=amiga, args=(port, 640, 400, ready, bytearray(), stop), daemon=True).start()
    ready.wait(5)
    away()
    proc, err = launch("", str(port + 1), env=env)               # v miestnej sieti hlada na porte, kde nie je nikto

    def click(x: int, y: int) -> None:
        mouse(form, x, y, "click 1")

    try:
        form = wait(lambda: windows("^RemoteKIT$"), "uvodne okno sa neotvorilo")[0]
        focus(form)
        time.sleep(1.2)                                           # hladanie v miestnej sieti
        assert len(rows(form, 0)) == 1, rows(form, 0)               # No Amiga found
        click(392, 249)                                           # Connect: nie je co vybrat, okno ostava
        assert windows("^RemoteKIT$") == [form], "Connect bez vyberu zavrel okno"
        click(157, 19)                                            # zalozka Internet
        assert len(rows(form, 1)) == 1, rows(form, 1)
        click(391, 202)                                           # Remove
        assert rows(form, 1) == [] and book.read_bytes() == b"", rows(form, 1)
        click(266, 202)                                           # pole Port
        key(*["BackSpace"] * 5)
        typed(str(port))
        click(136, 202)                                           # pole Address; medzery prec
        typed(" 127.0.0.2 ")
        click(327, 202)                                           # Add
        typed("127.0.0.1")
        click(327, 202)
        typed("127.0.0.4:7002")                                   # adresa s vlastnym portom ho ma prednostne
        click(327, 202)
        click(266, 202)                                           # zakladny port sa do zoznamu nepise
        key(*["BackSpace"] * 5)
        typed("6910")
        click(136, 202)
        typed("127.0.0.3")
        click(327, 202)
        mine = [f"127.0.0.2:{port}", f"127.0.0.1:{port}", "127.0.0.4:7002", "127.0.0.3"]
        lines = "".join(e + ("\r\n" if WIN else "\n") for e in mine).encode()    # textovy subor systemu
        assert book.read_bytes() == lines, book.read_bytes()
        listed = rows(form, 1)                                    # posledna adresa je kratsia
        assert len(listed) == 4 and listed[3] < min(listed[:3]), listed
        click(306, 249)                                           # Search: odpovie len falosna Amiga na svojom porte
        time.sleep(2.4)                                           # tri porty, kazdy sa pyta zvlast
        more = [a - b for a, b in zip(rows(form, 1), listed)]    # "   no answer" za kazdou, okrem falosnej Amigy
        assert len(more) == 4 and max(more[0], more[2], more[3]) - min(more[0], more[2], more[3]) <= 2 and \
            more[1] > more[0] + 10 > 10, more                     # "   640x400   Fake" je dlhsie
        click(100, 39 + 2 * 16 + 8)                               # adresa, na ktorej nikto nie je
        click(392, 249)                                           # Connect
        wait(lambda: any("Cannot show the Amiga 127.0.0.4" in line for line in err), "hlaska o chybe spojenia neprisla")
        box = wait(lambda: windows("^RemoteKIT$"), "okno s hlaskou sa neukazalo")[0]
        dismiss(box)                                              # appka sa vrati do uvodneho okna
        form = wait(lambda: [w for w in windows("^RemoteKIT$") if w != box], "uvodne okno sa nevratilo")[0]
        focus(form)
        time.sleep(0.4)
        assert rows(form, 1) == listed, rows(form, 1)              # otvori sa na zalozke, kde sa zavrelo
        typed(f"127.0.0.1:{port}")                                # napisana adresa a Connect: netreba Add
        click(392, 249)
        win = wait(lambda: windows("^RemoteKIT by"), "okno s obrazom sa neotvorilo")[0]
        wait(lambda: "Connected to 127.0.0.1 for 0:0" in state(win)[2], "okno nie je spojene")
        assert book.read_bytes() == lines, "zoznam adries sa zmenil"
        focus(win)
        time.sleep(0.4)
        key("ctrl+F12")
        code = proc.wait(10)
        assert code == 0, f"appka skoncila s kodom {code}"
    finally:
        stop.set()
        proc.kill()
        proc.wait()
        shutil.rmtree(home, ignore_errors=True)
        print("choose", "OK" if code == 0 else "ZLYHALO")


if WIN:
    MW, MH = start()
    print("windowtest na Windows NEOVERI: Shift pri strate fokusu, Caps Lock z ineho okna, tahanie obrysom, posun"
          " vyrezu, AltGr (Ctrl od systemu), Win cez hak, kreslenie cez Direct3D")
else:
    xvfb, os.environ["DISPLAY"], conn = server()
    look = X.XOpenDisplay(os.environ["DISPLAY"].encode())         # pre hlavne vlakno, conn ma spravca okien
    os.environ["SDL_VIDEODRIVER"] = "x11"                         # pod WSLg by SDL islo na Wayland
    up = threading.Event()
    threading.Thread(target=wm, args=(conn, up), daemon=True).start()
try:
    assert WIN or up.wait(5), "spravca okien nezacal"
    cases = {"small": lambda: case("small", 640, 400, 6961), "same": lambda: case("same", MW, MH, 6962),
             "big": lambda: case("big", MW + 200, MH + 120, 6963), "choose": lambda: chooser(6964),
             "native": lambda: native(6967), "late": lambda: late(6968), "odd": odd, "tiles": lambda: tiles(6969)}
    for name in sys.argv[1:] or cases:
        cases[name]()
finally:
    if not WIN:
        xvfb.terminate()
print("windowtest OK")
