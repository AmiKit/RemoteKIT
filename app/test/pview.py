"""pview: PC strana RemoteKITu (obraz z Amigy po TCP). Bez okna (okno je appka RemoteKIT.exe): zlozi obraz, vypise cisla, ulozi PNG.

    py -u pview.py 192.168.0.225 --seconds 10 --shot shot.png
    py pview.py selftest                          kontrola skriptu proti falosnej Amige

Protokol je popisany v hlavicke remotekit.c.
"""

from __future__ import annotations

import collections
import os
import socket
import struct
import threading
import time
import zlib

PORT = 6910
# x, y, w, h, pocet longov dat; w = 0: koniec prechodu (h = 0), odpoved na ping (1), lista okna (2), gadget
# velkosti (3), nova obrazovka (4), riadky (5), paleta (6)
MSG = ">HHBBH"
SCREEN = ">HHBBBBHBB32s"                                  # struct scrinfo z remotekit.c
Screen = collections.namedtuple("Screen", "w h kind depth fmt flags stride ax ay title")
NONE, CHUNKY, PLANAR = 0, 1, 2                            # Screen.kind: necitatelna, body za sebou (RTG), bitplany
# pixfmt CyberGraphX s 2 bajtmi na bod: poradie bajtov slova a (posun, pocet bitov) cervenej, zelenej a modrej
WORDS = {1: (">", (10, 5), (5, 5), (0, 5)), 2: (">", (0, 5), (5, 5), (10, 5)),
         3: ("<", (10, 5), (5, 5), (0, 5)), 4: ("<", (0, 5), (5, 5), (10, 5)),
         5: (">", (11, 5), (5, 6), (0, 5)), 6: (">", (0, 5), (5, 6), (11, 5)),
         7: ("<", (11, 5), (5, 6), (0, 5)), 8: ("<", (0, 5), (5, 6), (11, 5))}
BYTES = {9: (0, 1, 2), 10: (2, 1, 0), 11: (1, 2, 3)}     # s 3 a 4 bajtmi: kde v bode lezi cervena, zelena, modra
FOUND = ">4sII32s"                                        # odpoved na otazku po UDP: "PLK!", sirka, vyska, meno stroja


def recvall(s: socket.socket, n: int) -> bytearray:
    data = bytearray(n)
    view, got = memoryview(data), 0
    while got < n:
        r = s.recv_into(view[got:])
        if not r:
            raise ConnectionError("connection closed")
        got += r
    return data


def unpack(runs: bytes) -> bytes:
    """Behy po 4 bajty (3 bajty farby + dlzka - 1) -> body po 4 bajty. Stvrty bajt bodu ostane dlzka behu:
    je to nevyuzity bajt, PNG ani Windows DIB ho necitaju."""
    return b"".join([runs[i:i + 4] * (runs[i + 3] + 1) for i in range(0, len(runs), 4)])


def pack(tile: bytes) -> bytes:
    """Opak unpack, tak ako to robi RemoteKIT: body po 4 bajty -> behy, najviac 256 rovnakych bodov v jednom."""
    out, run, length = bytearray(), tile[:3], 0
    for i in range(0, len(tile), 4):
        if tile[i:i + 3] == run and length < 256:
            length += 1
        else:
            out += run + bytes((length - 1,))
            run, length = tile[i:i + 3], 1
    return bytes(out + run + bytes((length - 1,)))


def deflate(co, data: bytes) -> bytes:
    """Kus prudu tak, ako ho posiela RemoteKIT: zabalene data zarovnane tak, ze ich prijimac rozbali hned cele."""
    return co.compress(data) + co.flush(zlib.Z_SYNC_FLUSH)


def rowsize(scr: Screen) -> int:
    """Bajtov jedneho riadku v sprave o riadkoch."""
    return scr.stride * (scr.depth if scr.kind == PLANAR else 1)


def runs(scr: Screen) -> bool:
    """Obrazovka, ktora ide po dlazdiciach s behmi (stvrty bajt bodu je nevyuzity)."""
    return scr.kind == CHUNKY and scr.depth == 4 and scr.fmt in (12, 13)


def readable(scr: Screen) -> bool:
    """Vie tento skript z obrazovky zlozit obraz? Necitatelnu (kind 0, HAM, neznamy format) len ohlasi."""
    if scr.kind == PLANAR:
        return 1 <= scr.depth <= 8 and scr.stride * 8 >= scr.w
    fits = scr.kind == CHUNKY and scr.stride >= scr.w * scr.depth
    return runs(scr) or (fits and (scr.depth, scr.fmt) in ((1, 0), (3, 9), (3, 10), (4, 11))) or \
        (fits and scr.depth == 2 and scr.fmt in WORDS)


def decode(scr: Screen, rows: bytes, tables) -> tuple:
    """Riadky zo spravy o riadkoch -> (body po 4 bajtoch B, G, R, 0; cisla farieb tych bodov alebo None).
    tables = tri tabulky po 256 bajtov: modra, zelena a cervena zlozka kazdej farby palety."""
    w, size = scr.w, rowsize(scr)
    count = len(rows) // size
    out = bytearray(count * w * 4)
    if scr.kind == PLANAR or scr.depth == 1:
        index = bytearray()
        for r in range(count):
            row = rows[r * size:(r + 1) * size]
            if scr.kind == PLANAR:                        # bod x: bit 7 - x % 8 bajtu x // 8 kazdej roviny
                line = bytearray(w)
                for p in range(scr.depth):
                    plane = row[p * scr.stride:(p + 1) * scr.stride]
                    for x in range(w):
                        line[x] |= (plane[x >> 3] >> (7 - (x & 7)) & 1) << p
                index += line
            else:
                index += row[:w]
        for i in range(3):
            out[i::4] = index.translate(tables[i])
        return out, index
    for r in range(count):
        row, at = rows[r * size:r * size + w * scr.depth], r * w * 4
        if scr.depth == 2:
            order, *fields = WORDS[scr.fmt]
            words = struct.unpack(f"{order}{w}H", row)
            for i, (shift, bits) in enumerate(fields):    # cervena, zelena, modra; 5 alebo 6 bitov na 8 opakovanim
                vals = [v >> shift & (1 << bits) - 1 for v in words]
                out[at + 2 - i:at + w * 4:4] = bytes(v << 8 - bits | v >> 2 * bits - 8 for v in vals)
        else:
            for i, where in enumerate(BYTES[scr.fmt]):
                out[at + 2 - i:at + w * 4:4] = row[where::scr.depth]
    return out, None


def encode(scr: Screen, picture: bytes) -> bytes:
    """Opak decode(), ako to posiela RemoteKIT: cela obrazovka ako riadky zo spravy o riadkoch. picture su pri
    bitplanoch a 8 bitoch cisla farieb (bajt na bod), inak body po 4 bajtoch B, G, R, x."""
    out, size = bytearray(), rowsize(scr)
    for y in range(scr.h):
        row = bytearray(size)
        if scr.kind == PLANAR:
            for x, colour in enumerate(picture[y * scr.w:(y + 1) * scr.w]):
                for p in range(scr.depth):
                    if colour >> p & 1:
                        row[p * scr.stride + (x >> 3)] |= 0x80 >> (x & 7)
        elif scr.depth == 1:
            row[:scr.w] = picture[y * scr.w:(y + 1) * scr.w]
        else:
            px = picture[y * scr.w * 4:(y + 1) * scr.w * 4]
            if scr.depth == 2:
                order, *fields = WORDS[scr.fmt]
                words = [sum(px[x * 4 + 2 - i] >> 8 - bits << shift for i, (shift, bits) in enumerate(fields))
                         for x in range(scr.w)]
                row[:scr.w * 2] = struct.pack(f"{order}{scr.w}H", *words)
            else:
                for i, where in enumerate(BYTES[scr.fmt]):
                    row[where:scr.w * scr.depth:scr.depth] = px[2 - i::4]
        out += row
    return bytes(out)


def about(scr: Screen) -> bytes:
    """Sprava o novej obrazovke."""
    return struct.pack(MSG, 0, 0, 0, 4, struct.calcsize(SCREEN) // 4) + struct.pack(SCREEN, *scr)


def palette(colours) -> bytes:
    """Sprava s paletou; colours = farby ako 0x00RRGGBB."""
    return struct.pack(MSG, 0, 0, 0, 6, len(colours)) + struct.pack(f">{len(colours)}I", *colours)


def lines(scr: Screen, y: int, data: bytes) -> bytes:
    """Sprava o riadkoch od riadku y; data = cele riadky z encode()."""
    return struct.pack(MSG, len(data) // rowsize(scr), y, 0, 5, len(data) // 4) + data


def connect(host: str, port: int, log=lambda text: None):
    """Spoji sa s RemoteKITom a precita hlavicku. Vrati (soket, obrazovka). Starsi RemoteKIT (protokol v3) ma
    v hlavicke len velkost a pixfmt 32-bitovej obrazovky a ina uz po nej nepride."""
    s = socket.create_connection((host, port), timeout=30)
    try:
        s.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        magic = bytes(recvall(s, 4))
        if magic == b"PLK3":
            w, h, bpp, fmt, _ = struct.unpack(">5I", recvall(s, 20))
            if bpp != 4 or not 0 < w <= 65535 or not 0 < h <= 65535:
                raise ValueError(f"unexpected header: {w}x{h}, {bpp} bytes per pixel")
            scr = Screen(w, h, CHUNKY, 4, fmt, 0, w * 4, 1, 1, b"")
        elif magic == b"PLK4":
            scr = Screen(*struct.unpack(SCREEN, recvall(s, struct.calcsize(SCREEN))))
        else:
            raise ValueError(f"unexpected header: {magic!r}")
    except BaseException:
        s.close()
        raise
    log(f"obrazovka {scr.w}x{scr.h}, druh {scr.kind}, hlbka {scr.depth}, pixfmt {scr.fmt}")
    return s, scr


def stream(s: socket.socket, scr: Screen, frame, passes, seconds: float, log=lambda text: None,
           start: float | None = None, screen=None) -> tuple:
    """Prijima prechody do frame (zapisovatelny buffer scr.w * scr.h * 4 bajtov) aspon `seconds` sekund a skonci
    na konci prechodu (obraz je vtedy cely). Obraz su vzdy body po 4 bajtoch B, G, R, x (poradie Windows DIB; x je
    odpad), nech ma obrazovka Amigy akykolvek format. Do passes pridava prechody = (cas s od start, dlazdic alebo
    riadkov, bajtov zo siete, ms na Amige); prechody bez zmeny hlasi RemoteKIT len raz za sekundu. Bajty zo siete
    sa rataju pri prijme: co dorazilo v jednom kuse so zaciatkom dalsieho prechodu, pripocita sa k tomuto;
    hlavicka a to, co pride po poslednom prechode, sa nerata. Odpoved na ping a spravy o liste okna (tie su pre
    appku) preskoci.
    Ked sa na Amige dostane dopredu ina obrazovka, zavola screen(obrazovka) a ten vrati novy buffer na jej obraz;
    bez screen je to chyba (ValueError). Vrati (posledna obrazovka, jej obraz).
    Koniec spojenia po prvom prechode nie je chyba (funkcia sa vrati); zle data su (ValueError, zlib.error,
    pri sprave s inym poctom dat struct.error)."""
    start = start or time.perf_counter()
    size, unz, buf = 0, zlib.decompressobj(-15), bytearray()   # za hlavickou ide jeden prud deflate bez obalu
    index, tables = bytearray(scr.w * scr.h), [bytearray(256) for _ in range(3)]    # cisla farieb bodov a paleta

    def read(n: int) -> bytes:
        """n bajtov sprav z rozbaleneho prudu."""
        nonlocal size
        while len(buf) < n:
            data = s.recv(65536)
            if not data:
                raise ConnectionError("connection closed")
            size += len(data)
            buf.extend(unz.decompress(data))
            if unz.eof:                                   # prud konci az so spojenim; dalsie data by sa ticho zahodili
                raise ValueError("the data stream ended")
        part = bytes(buf[:n])
        del buf[:n]
        return part

    try:
        while True:
            x, y, tw, th, n = struct.unpack(MSG, read(8))
            w, h = scr.w, scr.h
            if not tw and th:
                data = read(n * 4)                        # odpoved na ping data nema; ostatne aj s datami preskoci
                if th == 4:
                    scr = Screen(*struct.unpack(SCREEN, data))
                    if not screen:
                        raise ValueError("the Amiga shows another screen now")
                    frame = screen(scr)
                    index = bytearray(scr.w * scr.h)
                    log(f"obrazovka {scr.w}x{scr.h}, druh {scr.kind}, hlbka {scr.depth}, pixfmt {scr.fmt}")
                elif th == 5:
                    if not readable(scr) or runs(scr) or not x or y + x > h or len(data) != x * rowsize(scr):
                        raise ValueError(f"bad message: {x} rows at {y}, {len(data)} bytes")
                    px, colours = decode(scr, data, tables)
                    frame[y * w * 4:(y + x) * w * 4] = px
                    if colours is not None:
                        index[y * w:(y + x) * w] = colours
                elif th == 6:
                    if x + n > 256:
                        raise ValueError(f"bad message: {n} colours from {x}")
                    for i in range(n):                    # farba 0x00RRGGBB: bajty x, R, G, B
                        for k in range(3):
                            tables[k][x + i] = data[i * 4 + 3 - k]
                    if readable(scr) and (scr.kind == PLANAR or scr.depth == 1):
                        for k in range(3):                # obraz znova z cisel farieb
                            frame[k::4] = index.translate(tables[k])
                continue
            if not tw:
                now = time.perf_counter() - start
                passes.append((now, x, size, y))
                if x:
                    log(f"{now:7.2f} s: {x} dlazdic alebo riadkov, {size / 1000:.1f} kB, Amiga {y} ms")
                if now >= seconds:
                    return scr, frame
                size = 0
                continue
            if not runs(scr) or not th or not 0 < n <= tw * th or x + tw > w or y + th > h:
                raise ValueError(f"bad message: {tw}x{th} at {x},{y}, {n} runs")
            data = read(n * 4)
            if sum(data[3::4]) + n != tw * th:          # pred rozbalenim: zla sprava nenafukne pamat
                raise ValueError(f"tile {tw}x{th} at {x},{y}: runs give {sum(data[3::4]) + n} pixels")
            data = unpack(data)
            if scr.fmt == 13:                             # RGBA: cervena a modra naopak nez vo Windows DIB
                data = bytearray(data)
                data[0::4], data[2::4] = data[2::4], data[0::4]
            for row in range(th):
                at = ((y + row) * w + x) * 4
                frame[at:at + tw * 4] = data[row * tw * 4:(row + 1) * tw * 4]
    except OSError:                                       # koniec spojenia aj 30 s ticha (Amiga spadla, vypadla Wi-Fi)
        if not passes:
            raise
        log("spojenie skoncilo skor; obraz moze mat rozrobeny posledny prechod")
    return scr, frame


def receive(host: str, port: int, seconds: float, log=lambda text: None):
    """Spojenie a prijem do noveho obrazu (connect + stream). Vrati (obrazovka, obraz, prechody); cas prechodov
    sa rata od zaciatku pripajania. Obrazovka a obraz su tie, ktore boli na Amige vpredu naposledy."""
    start, passes = time.perf_counter(), []
    s, scr = connect(host, port, log)
    with s:
        scr, frame = stream(s, scr, bytearray(scr.w * scr.h * 4), passes, seconds, log, start=start,
                            screen=lambda new: bytearray(new.w * new.h * 4))
    return scr, frame, passes


def png(path: str, w: int, h: int, frame: bytearray) -> None:
    """Ulozi obraz (body B, G, R, x) ako PNG (RGB, 8 bitov na zlozku)."""
    rgb = bytearray(w * h * 3)
    for i in range(3):
        rgb[i::3] = frame[2 - i::4]
    rows = b"".join(b"\0" + rgb[y * w * 3:(y + 1) * w * 3] for y in range(h))

    def chunk(tag: bytes, data: bytes) -> bytes:
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data))

    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))


def messages(new: bytearray, old: bytearray | None, w: int, h: int, tile: int) -> bytes:
    """Spravy jedneho prechodu tak, ako ich sklada RemoteKIT: bez old vsetky dlazdice cele, inak z kazdej dlazdice,
    v ktorej sa new lisi od old, pas od prveho po posledny zmeneny riadok."""
    out, count = bytearray(), 0
    for y in range(0, h, tile):
        for x in range(0, w, tile):
            tw, th = min(tile, w - x), min(tile, h - y)
            rows, was = ([f[((y + r) * w + x) * 4:((y + r) * w + x + tw) * 4] for r in range(th)] if f else None
                         for f in (new, old))
            diff = [r for r in range(th) if not was or rows[r] != was[r]]
            if not diff:
                continue
            top, end = (diff[0], diff[-1] + 1) if was else (0, th)
            runs = pack(b"".join(rows[top:end]))
            out += struct.pack(MSG, x, y + top, tw, end - top, len(runs) // 4) + runs
            count += 1
    return bytes(out + struct.pack(MSG, count, 7, 0, 0, 0))


def fake_amiga(port: int, ready: threading.Event, frames: list, w: int, h: int, tile: int) -> None:
    """To iste, co robi RemoteKIT: po rade posle obrazy z frames, potom prechody bez zmeny, kym klient neodide."""
    srv = socket.socket()
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    srv.bind(("127.0.0.1", port))
    srv.listen(1)
    ready.set()
    c, _ = srv.accept()
    with c, srv:
        try:
            c.sendall(b"PLK3" + struct.pack(">5I", w, h, 4, 12, tile))
            old, co = None, zlib.compressobj(1, zlib.DEFLATED, -15)
            for new in frames:
                c.sendall(deflate(co, messages(new, old, w, h, tile)))
                old = new
            while True:
                c.sendall(deflate(co, messages(old, old, w, h, tile)))
                time.sleep(0.02)
        except OSError:
            pass


def feed(data: bytes, cut: int = 0) -> int:
    """Server na jedno spojenie na volnom porte: posle data a zavrie. Vrati port. S cut posle najprv
    len prvych cut bajtov a zvysok o chvilu (prijimac musi vediet cakat na zvysok spravy)."""
    srv = socket.socket()
    srv.bind(("127.0.0.1", 0))
    srv.listen(1)

    def run() -> None:
        c, _ = srv.accept()
        with c, srv:
            c.sendall(data[:cut])
            time.sleep(0.05 if cut else 0)
            c.sendall(data[cut:])

    threading.Thread(target=run, daemon=True).start()
    return srv.getsockname()[1]


def selftest() -> None:
    import random
    import tempfile

    # poradie bajtov spravy pevne, nie cez MSG: falosna Amiga nizsie pouziva tu istu konstantu ako prijimac
    assert struct.pack(MSG, 64, 128, 2, 6, 300) == b"\x00\x40\x00\x80\x02\x06\x01\x2c"
    # behy: hranice dlzky 256 a stvrty bajt bodu, ktory sa neprenasa
    for body, runs in ((b"abc\x07", b"abc\x00"), (b"abc\x07" * 256, b"abc\xff"), (b"abc\x07" * 257, b"abc\xffabc\x00"),
                       (b"abc\x07abd\x09abd\x00", b"abc\x00abd\x01")):
        assert pack(body) == runs, (pack(body), runs)
        back = unpack(runs)
        assert len(back) == len(body) and all(back[i::4] == body[i::4] for i in range(3))
    w, h, tile, port = 130, 70, 64, 6998                  # 3 x 2 dlazdice, pravy stlpec siroky 2, spodny rad vysoky 6
    first = bytearray()
    for i in range(w * h):                                # lavy stlpec dlazdic jednej farby, zvysok vzor
        first += b"\x10\x20\x30\x00" if i % w < 64 else bytes((i % 251, i % 241, i % 239, 0))
    second = bytearray(first)
    at = (66 * w + 100) * 4                               # jeden bod v dlazdici (64, 64)
    second[at:at + 4] = b"\xaa\xbb\xcc\x00"
    ready = threading.Event()
    thread = threading.Thread(target=fake_amiga, args=(port, ready, [first, second], w, h, tile), daemon=True)
    thread.start()
    ready.wait(5)
    scr, frame, passes = receive("127.0.0.1", port, 0.2)
    thread.join(5)
    assert not thread.is_alive(), "falosna Amiga neskoncila po odchode klienta"
    assert scr == Screen(w, h, CHUNKY, 4, 12, 0, w * 4, 1, 1, b""), "ina hlavicka"
    assert all(frame[i::4] == second[i::4] for i in range(3)), "zlozeny obraz sa lisi"
    assert [(p[1], p[3]) for p in passes[:2]] == [(6, 7), (1, 7)] and passes[0][2], passes[:2]
    assert len(passes) > 2 and not any(p[1] for p in passes[2:]), "po zmene mali ist prazdne prechody"
    # velkost sprav pred zabalenim (po sieti idu zabalene, ich velkost nie je pevna)
    raw = (64 * 64 + 2 * 64 + 64 * 6 + 2 * 6) * 4         # styri dlazdice so vzorom: kazdy bod je vlastny beh
    solid = 16 * 4 + 2 * 4                                # 64x64 jednej farby = 16 behov, 64x6 = 2 behy (256 + 128)
    assert len(messages(first, None, w, h, tile)) == 6 * 8 + solid + raw + 8
    assert messages(second, first, w, h, tile)[:8] == struct.pack(MSG, 64, 66, 64, 1, 64)   # len zmeneny riadok
    assert len(messages(second, first, w, h, tile)) == 8 + 64 * 4 + 8
    # zle data a koniec spojenia: obraz 2x2, jedna dlazdica jednej farby
    head, tile = b"PLK3" + struct.pack(">5I", 2, 2, 4, 12, 64), struct.pack(MSG, 0, 0, 2, 2, 1) + b"abc\x03"
    one = lambda data: deflate(zlib.compressobj(1, zlib.DEFLATED, -15), data)                # noqa: E731
    for data, want in ((b"XLK2" + head[4:], ValueError),                                       # zla hlavicka
                       (head + one(struct.pack(MSG, 0, 0, 2, 2, 0)), ValueError),              # dlazdica bez behov
                       (head + one(tile[:-1] + b"\x02"), ValueError),                          # behy daju 3 body, nie 4
                       (head + one(struct.pack(MSG, 1, 0, 2, 2, 1) + b"abc\x03"), ValueError),  # dlazdica mimo obrazu
                       (head + b"\xff" * 8, zlib.error),                                       # poskodeny prud
                       (head + zlib.compress(tile + struct.pack(MSG, 1, 7, 0, 0, 0), 1, -15), ValueError),   # prud s koncom
                       (head + one(tile), ConnectionError)):                                   # koniec pred koncom prechodu
        try:
            receive("127.0.0.1", feed(data), 9)
        except want:
            continue
        raise AssertionError(f"zle data presli: {data!r}")
    co = zlib.compressobj(1, zlib.DEFLATED, -15)
    data = head + deflate(co, tile + struct.pack(MSG, 1, 7, 0, 0, 0)) + deflate(co, tile)[:5]
    *_, small, done = receive("127.0.0.1", feed(data, 27), 9)       # sprava pride na dvakrat (hlavicka + 3 bajty)
    assert small == b"abc\x03" * 4 and [(p[1], p[3]) for p in done] == [(1, 7)], "po konci spojenia ma ostat prvy obraz"
    # odpoved na ping, lista okna a gadget velkosti medzi spravami: preskocia sa aj s datami a nie su koniec prechodu
    done = []
    grab = struct.pack(MSG, 30, 15, 0, 2, 2) + struct.pack(">4h", -40, 10, 600, 300)
    grab += struct.pack(MSG, 650, 400, 0, 3, 4) + struct.pack(">4h4H", 60, 110, 600, 300, 200, 100, 65535, 900)
    s, scr = connect("127.0.0.1", feed(head + one(struct.pack(MSG, 300, 200, 0, 1, 0) + grab + tile
                                                  + struct.pack(MSG, 1, 7, 0, 0, 0))))
    with s:
        stream(s, scr, bytearray(16), done, 0)
    assert [(p[1], p[3]) for p in done] == [(1, 7)], done
    # ta ista nebalitelna dlazdica dvakrat: druha je kopia zo vzdialenosti 16 400 B, viac nez polovica okna deflate
    noise = bytearray(random.Random(1).randbytes(64 * 64 * 4))
    noise[3::4] = bytes(64 * 64)
    data = deflate(zlib.compressobj(1, zlib.DEFLATED, -15), messages(noise, None, 64, 64, 64) * 2)
    assert len(data) < 20000, "druha dlazdica sa mala zabalit ako kopia prvej"
    *_, far, done = receive("127.0.0.1", feed(b"PLK3" + struct.pack(">5I", 64, 64, 4, 12, 64) + data), 0)
    assert far == noise and len(done) == 1, "obraz po kopii zdaleka sa lisi"
    # protokol v4: obrazovka v hlavicke, riadky tak, ako lezia v pamati Amigy, paleta, zmena obrazovky
    rnd = random.Random(4)
    colours = [rnd.randrange(1 << 24) for _ in range(256)]
    shades = [bytes(c >> k & 255 for c in colours) for k in (0, 8, 16)]       # modra, zelena, cervena kazdej farby
    vw, vh = 21, 5

    def v4(scr, *parts, seconds=0):
        """Spojenie s obrazovkou scr v hlavicke a so spravami parts; vrati, co z neho zlozi receive(). Ten sa
        vracia po prvom prechode; so seconds az na konci spojenia."""
        data = b"PLK4" + struct.pack(SCREEN, *scr) + one(b"".join(parts) + struct.pack(MSG, 1, 7, 0, 0, 0))
        return receive("127.0.0.1", feed(data), seconds)

    def shaded(pic: bytes) -> bytearray:
        """Obraz z cisel farieb podla palety colours."""
        out = bytearray(len(pic) * 4)
        for k in range(3):
            out[k::4] = pic.translate(shades[k])
        return out

    # poradie bitov a bajtov pevne, nie cez decode(): encode() pouzivaju aj skusky appky
    assert encode(Screen(10, 1, PLANAR, 2, 0, 0, 4, 1, 1, b""), bytes((1, 0, 2, 3, 0, 0, 0, 0, 1, 2))) == \
        bytes((0b10010000, 0b10000000, 0, 0, 0b00110000, 0b01000000, 0, 0)), "roviny za sebou, bod 0 je bit 7"
    for fmt, depth, raw in ((1, 2, b"\x7c\x01"), (3, 2, b"\x01\x7c"), (5, 2, b"\xf8\x21"), (7, 2, b"\x21\xf8"),
                            (6, 2, b"\x08\x3f"), (9, 3, b"\xf8\x04\x08"), (10, 3, b"\x08\x04\xf8"),
                            (11, 4, b"\x00\xf8\x04\x08")):
        scr = Screen(1, 1, CHUNKY, depth, fmt, 0, 4, 1, 1, b"")
        assert encode(scr, b"\x08\x04\xf8\x00")[:depth] == raw, (fmt, encode(scr, b"\x08\x04\xf8\x00"))
    for kind, depth, fmt, stride in ((PLANAR, 5, 0, 4), (PLANAR, 8, 0, 4), (CHUNKY, 1, 0, 24), (CHUNKY, 2, 1, 44),
                                     (CHUNKY, 2, 4, 44), (CHUNKY, 2, 6, 44), (CHUNKY, 2, 7, 44), (CHUNKY, 3, 9, 64),
                                     (CHUNKY, 3, 10, 64), (CHUNKY, 4, 11, 84)):
        scr = Screen(vw, vh, kind, depth, fmt, 0, stride, 22, 44, b"Test")
        if kind == PLANAR or depth == 1:                  # obraz su cisla farieb
            n = 1 << (depth if kind == PLANAR else 8)
            pic = bytes(rnd.randrange(n) for _ in range(vw * vh))
            want = shaded(pic)
            got, shown, done = v4(scr, palette(colours[:n]), lines(scr, 0, encode(scr, pic)))
        else:                                             # obraz su body; farba ma len tolko bitov, kolko format
            bits = {1: (5, 5, 5), 4: (5, 5, 5), 6: (5, 6, 5), 7: (5, 6, 5)}.get(fmt, (8, 8, 8))     # R, G, B
            pic, want = bytearray(rnd.randbytes(vw * vh * 4)), bytearray(vw * vh * 4)
            for k in range(3):                            # v obraze B, G, R
                keep = bits[2 - k]
                want[k::4] = bytes((v >> 8 - keep) << 8 - keep | (v >> 8 - keep) >> 2 * keep - 8 for v in pic[k::4])
            data = encode(scr, pic)
            got, shown, done = v4(scr, lines(scr, 0, data[:2 * stride]), lines(scr, 2, data[2 * stride:]))
        assert got[:9] == scr[:9] and shown == want and len(done) == 1, (kind, depth, fmt)
    first, second = Screen(2, 2, CHUNKY, 4, 13, 0, 8, 1, 1, b"A"), Screen(9, 3, PLANAR, 2, 0, 0, 4, 44, 44, b"B")
    pic = bytes(i % 4 for i in range(27))
    got, shown, done = v4(first, tile)
    assert got[:9] == first[:9] and shown == b"cba\x03" * 4, "RGBA: cervena a modra sa maju vymenit"
    got, shown, done = v4(first, tile, struct.pack(MSG, 1, 7, 0, 0, 0), about(second), palette(colours[:4]),
                          lines(second, 0, encode(second, pic)), seconds=9)
    assert got[:9] == second[:9] and shown == shaded(pic) and len(done) == 2, "po zmene obrazovky ma ostat obraz novej"
    got, shown, done = v4(second, lines(second, 0, encode(second, pic)), palette(colours[:4]))
    assert shown == shaded(pic), "paleta po riadkoch ma obraz prefarbit"
    got, shown, done = v4(Screen(320, 200, NONE, 0, 0, 0, 0, 1, 1, b"HAM"))
    assert got.title.rstrip(b"\0") == b"HAM" and shown == bytes(320 * 200 * 4) and len(done) == 1
    for scr, bad in ((second, lines(second, 2, encode(second, pic)[:16])),            # riadky pod koncom obrazovky
                     (second, struct.pack(MSG, 1, 0, 0, 5, 3) + bytes(12)),          # ina dlzka nez cele riadky
                     (first, struct.pack(MSG, 1, 0, 0, 5, 2) + bytes(8)),            # riadky pri obrazovke s behmi
                     (second, tile),                                                 # dlazdica pri bitplanoch
                     (second, struct.pack(MSG, 250, 0, 0, 6, 7) + bytes(28)),        # paleta za farbou 255
                     (Screen(4, 4, CHUNKY, 2, 12, 0, 8, 1, 1, b""), struct.pack(MSG, 1, 0, 0, 5, 2) + bytes(8))):
        try:                                                                         # posledne: format, aky nepozna
            v4(scr, bad)
        except ValueError:
            continue
        raise AssertionError(f"zle data presli: {bad!r}")
    s, scr = connect("127.0.0.1", feed(b"PLK4" + struct.pack(SCREEN, *first) + one(about(second))))
    with s:
        try:
            stream(s, scr, bytearray(16), [], 0)
        except ValueError:
            pass
        else:
            raise AssertionError("zmena obrazovky bez toho, kto ju prevezme, ma byt chyba")
    path = os.path.join(tempfile.mkdtemp(), "selftest.png")
    png(path, w, h, frame)
    data = open(path, "rb").read()
    os.remove(path)
    os.rmdir(os.path.dirname(path))
    size = struct.unpack(">I", data[33:37])[0]            # za podpisom (8) a IHDR (25) je IDAT
    ihdr = b"IHDR" + struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)
    assert data[:33] == b"\x89PNG\r\n\x1a\n" + struct.pack(">I", 13) + ihdr + struct.pack(">I", zlib.crc32(ihdr))
    assert data[37:41] == b"IDAT" and len(data) == 41 + size + 4 + 12
    assert data[41 + size:45 + size] == struct.pack(">I", zlib.crc32(data[37:41 + size])), "zly CRC v IDAT"
    rows = zlib.decompress(data[41:41 + size])
    px = 66 * (1 + w * 3) + 1 + 100 * 3                   # riadok 66, bod 100; kazdy riadok zacina bajtom filtra
    assert len(rows) == h * (1 + w * 3) and rows[px:px + 3] == b"\xcc\xbb\xaa", "PNG ma ine farby"
    print("selftest OK")


def main() -> None:
    import argparse
    import statistics

    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("host", help="adresa Amigy, alebo slovo selftest")
    p.add_argument("--port", type=int, default=PORT)
    p.add_argument("--seconds", type=float, default=10, help="ako dlho prijimat")
    p.add_argument("--shot", help="na konci ulozit obraz do tohto PNG")
    a = p.parse_args()
    if a.host == "selftest":
        selftest()
        return
    scr, frame, passes = receive(a.host, a.port, a.seconds, lambda text: print(text, flush=True))
    idle = [p[3] for p in passes if not p[1]]
    total, secs = sum(p[2] for p in passes), passes[-1][0]
    print(f"prvy uplny obraz za {passes[0][0]:.2f} s ({passes[0][2] / 1000:.0f} kB)")
    # RemoteKIT hlasi kazdy prechod so zmenou, bez zmeny len raz za sekundu: pocet hlaseni nie je pocet prechodov
    print(f"spolu {len(passes)} hlaseni za {secs:.1f} s, {total / 1000:.0f} kB ({total / 1000 / secs:.0f} kB/s); "
          f"bez zmeny {len(idle)}" + (f", median prechodu {statistics.median(idle):.0f} ms na Amige" if idle else ""))
    if a.shot:
        png(a.shot, scr.w, scr.h, frame)
        print(f"snimka: {a.shot}")


if __name__ == "__main__":
    main()
