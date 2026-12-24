"""Falosne Amigy pre skusku okna appky (windowtest.py): robia to, co RemoteKIT na Amige, kolko to skuska
potrebuje."""
import os
import socket
import struct
import threading
import time
import zlib

import pview
import remotekit as rk


def first_pass(w: int, h: int) -> bytes:
    """Prvy prechod s ciernou obrazovkou: kazda dlazdica ako behy nul (pview.messages by ju pocital po bodoch)."""
    out, count = bytearray(), 0
    for y in range(0, h, 64):
        for x in range(0, w, 64):
            tw, th = min(64, w - x), min(64, h - y)
            full, rest = divmod(tw * th, 256)
            runs = bytes((0, 0, 0, 255)) * full + (bytes((0, 0, 0, rest - 1)) if rest else b"")
            out += struct.pack(pview.MSG, x, y, tw, th, len(runs) // 4) + runs
            count += 1
    return bytes(out + struct.pack(pview.MSG, count, 7, 0, 0, 0))


def amiga(port: int, w: int, h: int, ready: threading.Event, got: bytearray, stop: threading.Event,
          slow: threading.Event = None, hello: threading.Event = None, host: str = "127.0.0.1") -> None:
    """Falosna Amiga: obraz, potom prechody bez zmeny. Na ping odpovie, ostatne spravy okna zbiera do got. Po
    stlaceni laveho tlacidla posle box okna 200 x 100, ktoreho lista (od y 300 gadget velkosti) je pod kurzorom. So slow
    na zaciatku 1,5 MB naraz (Stream v pasiku smie byt cerveny len tu sekundu) a po 3 s jeden prechod dlhy 4 s: dlazdice
    tecu, spravy okna sa necitaju (RemoteKIT ich cita az po prechode). S hello posle hlavicku, az ked ju skuska povoli."""
    with socket.socket() as srv:
        srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        srv.bind((host, port))
        srv.listen(1)
        ready.set()
        c, _ = srv.accept()
        with c:
            co, pending, at = zlib.compressobj(1, zlib.DEFLATED, -15), bytearray(), (0, 0)
            if hello:
                hello.wait()
            c.sendall(pview.hello(w, h) + pview.deflate(co, first_pass(w, h)))
            for i in range(120 if slow else 0):
                runs = bytearray(os.urandom(4096 * 4))            # kazdy beh inej farby a na jeden bod: nestlaci sa
                runs[3::4] = bytes(4096)
                c.sendall(pview.deflate(co, struct.pack(pview.MSG, i % (w // 64) * 64, 0, 64, 64, 4096) + runs))
            c.settimeout(0.02)
            t0 = time.time()
            while not stop.is_set():
                if slow and not slow.is_set() and time.time() - t0 >= 3:
                    slow.set()
                    for i in range(80):
                        c.sendall(pview.deflate(co, struct.pack(pview.MSG, i % (w // 64) * 64, 0, 64, 64, 16) +
                                                bytes((i & 255, 0x80, 0x20, 255)) * 16))
                        time.sleep(0.05)
                out = b""
                try:
                    data = c.recv(4096)
                    if not data:
                        return
                    pending += data
                except socket.timeout:
                    pass
                except OSError:
                    return
                while len(pending) >= 8:
                    message = bytes(pending[:8])
                    del pending[:8]
                    cls, code, x, y, _ = struct.unpack(rk.IN, message)
                    if cls == 0:
                        out += struct.pack(pview.MSG, at[0], at[1], 0, 1, 0)
                        continue
                    got += message
                    if cls == rk.POINTER:
                        at = (x, y)
                    if cls == rk.MOUSE and code == 0x68 and at[1] < 300:
                        out += struct.pack(pview.MSG, *at, 0, 2, 2) + struct.pack(">4h", at[0] - 20, at[1] - 10, 200, 100)
                    elif cls == rk.MOUSE and code == 0x68:        # za boxom este medze okna
                        out += struct.pack(pview.MSG, *at, 0, 3, 4) + \
                            struct.pack(">8h", at[0] - 190, at[1] - 90, 200, 100, 50, 30, 600, 390)
                c.sendall(pview.deflate(co, out + struct.pack(pview.MSG, 0, 1, 0, 0, 0)))


def amiga4(port: int, screens: list, ready: threading.Event, got: bytearray, stop: threading.Event,
           step: threading.Event) -> None:
    """Falosna Amiga s protokolom v4. screens = [(obrazovka, spravy jej prveho prechodu)]: prvu ma okno hned, na
    dalsiu prejde vzdy, ked skuska nastavi step; obrazovka None = dalsi prechod tej istej. Na ping odpovie,
    ostatne spravy okna zbiera do got."""
    with socket.socket() as srv:
        srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        srv.bind(("127.0.0.1", port))
        srv.listen(1)
        ready.set()
        c, _ = srv.accept()
        with c:
            co, pending, n = zlib.compressobj(1, zlib.DEFLATED, -15), bytearray(), 0
            done = struct.pack(pview.MSG, 1, 7, 0, 0, 0)
            c.sendall(b"PLK4" + struct.pack(pview.SCREEN, *screens[0][0]) + pview.deflate(co, screens[0][1] + done))
            c.settimeout(0.02)
            while not stop.is_set():
                out = b""
                try:
                    data = c.recv(4096)
                    if not data:
                        return
                    pending += data
                except socket.timeout:
                    pass
                except OSError:
                    return
                while len(pending) >= 8:
                    if pending[0]:
                        got += pending[:8]
                    else:
                        out += struct.pack(pview.MSG, 0, 0, 0, 1, 0)
                    del pending[:8]
                if step.is_set():
                    step.clear()
                    n += 1
                    out += (pview.about(screens[n][0]) if screens[n][0] else b"") + screens[n][1] + done
                c.sendall(pview.deflate(co, out + struct.pack(pview.MSG, 0, 1, 0, 0, 0)))


def answers(port: int, stop: threading.Event, host: str = "127.0.0.1", asked: threading.Event = None) -> None:
    """Falosna Amiga pre hladanie: na otazku po UDP odpovie obrazovkou 640x400 a menom Fake."""
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
        s.bind((host, port))
        s.settimeout(0.2)
        while not stop.is_set():
            try:
                data, who = s.recvfrom(64)
            except OSError:                                       # ticho, alebo Windows hlasi nedorucenu odpoved
                continue
            if data == b"PLK?":
                if asked:
                    asked.set()
                s.sendto(struct.pack(pview.FOUND, b"PLK!", 640, 400, b"Fake"), who)
