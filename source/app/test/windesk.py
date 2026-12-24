"""Skryta plocha Windows pre windowtest.py: appka bezi na vlastnej ploche, klavesy a mys dostava spravami
PostMessage a obraz okna sa berie cez PrintWindow. Na plochu pouzivatela nepride nic, ani fokus.
Okno na skrytej ploche nikdy nie je vpredu (GetForegroundWindow tam vrati NULL): SDL mu neda fokus ani
zachytenie mysi, pohyb bez tlacidla Amige nejde a co sa fokusu tyka, skuska na Windows neoveri."""
import ctypes
import os
import re
import subprocess
import sys
import time
from ctypes import wintypes

import remotekit as rk

u, k, g = ctypes.windll.user32, ctypes.windll.kernel32, ctypes.windll.gdi32
u.CreateDesktopW.restype = ctypes.c_void_p
u.CreateDesktopW.argtypes = [wintypes.LPCWSTR, ctypes.c_void_p, ctypes.c_void_p, wintypes.DWORD, wintypes.DWORD, ctypes.c_void_p]
u.PostMessageW.argtypes = [ctypes.c_void_p, ctypes.c_uint, ctypes.c_size_t, ctypes.c_ssize_t]
u.GetWindowTextW.argtypes = [ctypes.c_void_p, wintypes.LPWSTR, ctypes.c_int]
u.IsWindowVisible.argtypes = [ctypes.c_void_p]
u.GetClientRect.argtypes = [ctypes.c_void_p, ctypes.POINTER(wintypes.RECT)]
u.ClientToScreen.argtypes = [ctypes.c_void_p, ctypes.POINTER(wintypes.POINT)]
u.GetWindowLongPtrW.restype = ctypes.c_ssize_t
u.GetWindowLongPtrW.argtypes = [ctypes.c_void_p, ctypes.c_int]
u.PrintWindow.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_uint]
u.GetWindowThreadProcessId.argtypes = [ctypes.c_void_p, ctypes.c_void_p]
u.GetWindowDpiAwarenessContext.restype = ctypes.c_void_p
u.GetWindowDpiAwarenessContext.argtypes = [ctypes.c_void_p]
u.AreDpiAwarenessContextsEqual.argtypes = [ctypes.c_void_p, ctypes.c_void_p]
g.GetCurrentObject.restype = ctypes.c_void_p
g.GetCurrentObject.argtypes = [ctypes.c_void_p, ctypes.c_uint]
g.DeleteDC.argtypes = g.DeleteObject.argtypes = [ctypes.c_void_p]
k.GetStdHandle.restype = k.OpenThread.restype = ctypes.c_void_p
k.SetHandleInformation.argtypes = [ctypes.c_void_p, wintypes.DWORD, wintypes.DWORD]
k.SuspendThread.argtypes = k.ResumeThread.argtypes = k.CloseHandle.argtypes = [ctypes.c_void_p]
EACH = ctypes.WINFUNCTYPE(wintypes.BOOL, ctypes.c_void_p, ctypes.c_void_p)
DESK = "remotekit-test"
# klavesy podla mien xdotool: (vk, scancode; 0x100 = rozsireny)
KEYS = {"alt": (0x12, 0x38), "ctrl": (0x11, 0x1D), "F4": (0x73, 0x3E), "F11": (0x7A, 0x57), "F12": (0x7B, 0x58),
        "BackSpace": (0x08, 0x0E), "Tab": (0x09, 0x0F), "Return": (0x0D, 0x1C), "Up": (0x26, 0x148), "Down": (0x28, 0x150)}
target, held = None, 0                  # okno, ktoremu idu klavesy; drzane tlacidla mysi (MK_*)


class STARTUPINFO(ctypes.Structure):
    _fields_ = [("cb", wintypes.DWORD), ("reserved", wintypes.LPWSTR), ("desktop", wintypes.LPWSTR),
                ("title", wintypes.LPWSTR), ("place", wintypes.DWORD * 7), ("flags", wintypes.DWORD),
                ("show", wintypes.WORD), ("cb2", wintypes.WORD), ("reserved2", ctypes.c_void_p),
                ("stdin", ctypes.c_void_p), ("stdout", ctypes.c_void_p), ("stderr", ctypes.c_void_p)]


class PROCESS(ctypes.Structure):
    _fields_ = [("process", ctypes.c_void_p), ("thread", ctypes.c_void_p), ("pid", wintypes.DWORD), ("tid", wintypes.DWORD)]


class GUITHREADINFO(ctypes.Structure):
    _fields_ = [("cb", wintypes.DWORD), ("flags", wintypes.DWORD), ("wins", ctypes.c_void_p * 6), ("caret", wintypes.RECT)]


k.CreateProcessW.argtypes = [wintypes.LPCWSTR, wintypes.LPWSTR, ctypes.c_void_p, ctypes.c_void_p, wintypes.BOOL,
                             wintypes.DWORD, ctypes.c_void_p, wintypes.LPCWSTR, ctypes.POINTER(STARTUPINFO), ctypes.POINTER(PROCESS)]
k.WaitForSingleObject.argtypes = [ctypes.c_void_p, wintypes.DWORD]
k.GetExitCodeProcess.argtypes = [ctypes.c_void_p, ctypes.POINTER(wintypes.DWORD)]


def start() -> tuple:
    """Skuska bezi znova na skrytej ploche a appky, ktore pusti, ju zdedia; tento proces len pocka na jej kod.
    Vrati (sirka, vyska) obrazovky az v procese na skrytej ploche.
    obmedzenie: rata s mierkou 100 % (bod okna = bod obrazovky), inu odmietne."""
    if not os.environ.get("REMOTEKIT_DESK"):
        assert u.CreateDesktopW(DESK, None, None, 0, 0x10000000, None), "skryta plocha sa neda vytvorit"   # GENERIC_ALL
        s, p, code = STARTUPINFO(), PROCESS(), wintypes.DWORD()
        s.cb, s.desktop, s.flags = ctypes.sizeof(s), DESK, 0x100          # STARTF_USESTDHANDLES: vypis ide sem
        s.stdin, s.stdout, s.stderr = (k.GetStdHandle(n) for n in (-10, -11, -12))
        for h in (s.stdin, s.stdout, s.stderr):
            k.SetHandleInformation(h, 1, 1)                                # HANDLE_FLAG_INHERIT
        os.environ["REMOTEKIT_DESK"] = "1"
        line = ctypes.create_unicode_buffer(subprocess.list2cmdline([sys.executable, *sys.orig_argv[1:]]))
        assert k.CreateProcessW(None, line, None, None, True, 0x08000000, None, None, ctypes.byref(s), ctypes.byref(p))
        k.WaitForSingleObject(p.process, 0xFFFFFFFF)                       # CREATE_NO_WINDOW vyssie: bez konzoly
        k.GetExitCodeProcess(p.process, ctypes.byref(code))
        sys.exit(code.value)
    os.environ["SDL_RENDER_DRIVER"] = "software"                           # PrintWindow z Direct3D obraz neda
    u.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
    assert u.GetDpiForSystem() == 96, "skuska okna na Windows rata s mierkou 100 %"
    return u.GetSystemMetrics(0), u.GetSystemMetrics(1)


def windows(pattern: str) -> list:
    """Viditelne okna skrytej plochy, ktorych titulok sedi so vzorom."""
    found = []

    @EACH
    def each(hwnd, _) -> bool:
        title = ctypes.create_unicode_buffer(300)
        u.GetWindowTextW(hwnd, title, 300)
        if u.IsWindowVisible(hwnd) and re.search(pattern, title.value):
            found.append(hwnd)
        return True

    u.EnumWindows(each, None)
    return found


def state(win) -> tuple:
    """(na celej obrazovke, (x, y, sirka, vyska) vnutra okna, titulok)"""
    inner, at, title = wintypes.RECT(), wintypes.POINT(), ctypes.create_unicode_buffer(300)
    u.GetClientRect(win, ctypes.byref(inner))
    u.ClientToScreen(win, ctypes.byref(at))
    u.GetWindowTextW(win, title, 300)
    return bool(u.GetWindowLongPtrW(win, -16) & 0x80000000), (at.x, at.y, inner.right, inner.bottom), title.value   # WS_POPUP


def drops(win) -> bool:
    """Hovori okno systemu, ze berie subory, ktore nan niekto pretiahne?"""
    return bool(u.GetWindowLongPtrW(win, -20) & 0x10)                      # GWL_EXSTYLE, WS_EX_ACCEPTFILES


def sharp(win) -> bool:
    """Kresli appka v bodoch monitora? Inak by ju Windows pri mierke nad 100 % len roztiahol a rozmazal."""
    return bool(u.AreDpiAwarenessContextsEqual(u.GetWindowDpiAwarenessContext(win), -4))     # PER_MONITOR_AWARE_V2


def grab(win) -> tuple:
    """Vnutro okna, ako ho appka nakreslila: (sirka, vyska, body R, G, B). PW_RENDERFULLCONTENT: SDL kresli az
    po WM_PAINT, obraz da obsah okna, ktory drzi system."""
    w, h = state(win)[1][2:]
    dc, px = rk.dib(w, h)
    try:
        assert u.PrintWindow(win, dc, 3), "okno sa neda nakreslit do pamate"     # PW_CLIENTONLY | PW_RENDERFULLCONTENT
        g.GdiFlush()
        bgr, rgb = bytes(px), bytearray(w * h * 3)
    finally:
        g.DeleteObject(g.GetCurrentObject(dc, 7))                          # OBJ_BITMAP: obraz cez celu obrazovku ma 20 MB
        g.DeleteDC(dc)
    rgb[0::3], rgb[1::3], rgb[2::3] = bgr[2::4], bgr[1::4], bgr[0::4]
    return w, h, bytes(rgb)


def post(vk: int, sc: int, down: bool) -> None:
    u.PostMessageW(target, 0x100 if down else 0x101, vk, 1 | (sc & 0xFF) << 16 | (sc >> 8) << 24 | (0 if down else 3 << 30))


def hold(name: str, down: bool) -> None:
    post(*KEYS[name], down)


def tap(*codes) -> None:
    """Klavesy po sebe, podla scancodu PC (0x100 = rozsireny); vk k nim da rozlozenie klavesnice Windows."""
    for sc in codes:
        for down in (True, False):
            post(u.MapVirtualKeyW(sc & 0xFF | (0xE000 if sc > 0xFF else 0), 1), sc, down)      # MAPVK_VSC_TO_VK


def key(*keys) -> None:
    """Klavesy ako xdotool key: kazdy, aj "alt+F4" (dole po poradi, hore naopak)."""
    for combo in keys:
        names = combo.split("+")
        for name in names:
            hold(name, True)
        for name in reversed(names):
            hold(name, False)
    time.sleep(0.4)


def typed(text: str) -> None:
    for c in text:
        u.PostMessageW(target, 0x102, ord(c), 1)                           # WM_CHAR
    time.sleep(0.2)


def focus(win) -> None:
    """Fokus na skrytej ploche nie je: okno len dostava dalsie klavesy."""
    global target
    target = win


def away() -> None:
    """Kurzor mimo okna: na skrytej ploche okno kurzor nevidi."""


def dismiss(box) -> None:
    u.PostMessageW(box, 0x10, 0, 0)                                        # WM_CLOSE


def iconic(win, on: bool) -> None:
    u.PostMessageW(win, 0x112, 0xF020 if on else 0xF120, 0)                # WM_SYSCOMMAND, SC_MINIMIZE alebo SC_RESTORE


def drag(win) -> None:
    """Zmena velkosti okna z jeho ponuky: system stoji vo vlastnej slucke ako pri drzani listy mysou."""
    u.PostMessageW(win, 0x112, 0xF000, 0)                                  # WM_SYSCOMMAND, SC_SIZE


def dragged(win) -> bool:
    info = GUITHREADINFO(ctypes.sizeof(GUITHREADINFO))
    u.GetGUIThreadInfo(u.GetWindowThreadProcessId(win, None), ctypes.byref(info))
    return bool(info.flags & 2)                                            # GUI_INMOVESIZE


def mouse(win, x: int, y: int, *actions) -> None:
    """Kurzor na x, y vnutra okna a akcie ako v xdotool (mousedown 1, mouseup 3, click 1, click 4 = koliesko hore;
    navyse double 1 = dvojklik).
    Ide jednou davkou, kym vlakno okna stoji: SDL na pohyb zapne sledovanie odchodu kurzora, system hned
    ohlasi WM_MOUSELEAVE (kurzor skrytej plochy nad oknom nie je) a SDL po nej presunie kurzor na nahodne miesto
    (GetCursorPos tam zlyha). Tak pride az po davke, ked tlacidlo uz nie je dole a okno bez fokusu nic neposle."""
    global held
    msgs, spot = [(0x200, held)], y << 16 | x                              # WM_MOUSEMOVE s drzanymi tlacidlami
    for a in actions:
        kind, n = a.split()
        n = int(n)
        if n > 3:                                                          # koliesko: WHEEL_DELTA hore, dole
            msgs.append((0x20A, (120 if n == 4 else -120) << 16 & 0xFFFFFFFF))
            continue
        bit, msg = (0x1, 0x10, 0x2)[n - 1], (0x201, 0x207, 0x204)[n - 1]     # lave, stredne, prave: MK_* a WM_*DOWN
        for down in {"mousedown": (True,), "mouseup": (False,), "click": (True, False), "double": (True, False) * 2}[kind]:
            held = held | bit if down else held & ~bit
            msgs.append((msg if down else msg + 1, held))
    tid = u.GetWindowThreadProcessId(win, None)
    thread = k.OpenThread(0x0002, False, tid)                              # THREAD_SUSPEND_RESUME
    assert thread and k.SuspendThread(thread) != 0xFFFFFFFF, "vlakno okna sa neda zastavit"
    try:
        for msg, wp in msgs:
            u.PostMessageW(win, msg, wp, spot)
    finally:
        k.ResumeThread(thread)
        k.CloseHandle(thread)
    time.sleep(0.4)                                                        # odpoved Amigy na stlacenie stihne prist
