"""Skuska protokolu appky (app/out/feedtest) proti falosnej Amige z pview.py: dve nezavisle implementacie
protokolu sa musia zhodnut; na konci aj zaznam skutocneho kodera Amigy (e2e.bin z amiga/build.sh).
Pusta ju app/build.sh, app/win.sh a app/mac.sh.
    python3 app/test/feedtest.py"""
import os
import pathlib
import random
import socket
import struct
import subprocess
import sys
import threading
import zlib

import pview

here = pathlib.Path(__file__).resolve().parent


def crc(b) -> str:
    """Odtlacok obrazu, ako ho vypise feedtest."""
    return f"crc {zlib.crc32(b):08x}"


EXE = os.environ.get("FEEDTEST") or str(here.parent / "out" / ("feedtest.exe" if sys.platform == "win32" else "feedtest"))


def run(*args: str):
    done = subprocess.run([EXE, *args], capture_output=True, text=True, timeout=60)
    return done.returncode, done.stdout.split("\n"), done.stderr


def once(payload: bytes, *args: str, hold: float = 0):
    """Appka proti serveru, ktory posle payload, hold sekund mlci a zavrie."""
    return run("127.0.0.1", str(pview.feed(payload, hold=hold)), *args)


def packed(*messages: bytes) -> bytes:
    co = zlib.compressobj(1, zlib.DEFLATED, -15)
    return b"".join(pview.deflate(co, m) for m in messages)


# obraz: dva prechody, druhy zmeni cast; sirka a vyska nie su nasobkom dlazdice
w, h = 130, 70
one = bytearray(i % 251 for i in range(w * h * 4))
two = bytearray(one)
two[4 * (w * 30 + 5):4 * (w * 30 + 60)] = bytes(220)
ready = threading.Event()
threading.Thread(target=pview.fake_amiga, args=(6971, ready, [one, two], w, h, 64), daemon=True).start()
ready.wait(5)
rc, out, err = run("127.0.0.1", "6971", "0.3")
want = bytearray(two)
want[3::4] = bytes(w * h)                                 # stvrty bajt bodu je odpad, appka ho nuluje
assert rc == 0 and not err, (rc, err)
# oba prechody mozu prist v jednom kuse zo siete: jeho bajty sa vtedy rataju k prvemu
assert out[0] == "pass 6 tiles with bytes" and out[1].startswith("pass 1 tiles with"), out
assert out[2] == f"screen {w}x{h} fmt 12 rects 7 passes yes {crc(want)} kind 1 depth 4 " \
    f"stride {w * 4} aspect 1:1 []", out

# odpoved na ping, lista okna (zaporny lavy okraj), gadget velkosti (medze nad 32767), neznama sprava s datami
rc, out, err = once(pview.hello(64, 64) + packed(
    struct.pack(pview.MSG, 300, 200, 0, 1, 0),
    struct.pack(pview.MSG, 10, 20, 0, 2, 2) + struct.pack(">4h", -40, 5, 500, 300),
    struct.pack(pview.MSG, 11, 21, 0, 3, 4) + struct.pack(">4h4H", 1, 2, 3, 4, 100, 50, 65535, 65535),
    struct.pack(pview.MSG, 0, 0, 0, 9, 1) + b"skip",
    struct.pack(pview.MSG, 0, 7, 0, 0, 0)), "5")
assert rc == 0 and out[:3] == ["echo 300 200", "bar 10 20 -40 5 500 300",
                               "bar 11 21 1 2 3 4 100 50 65535 65535"], (rc, out, err)
assert out[3].startswith("screen 64x64 fmt 12 rects 0 passes yes"), out

# zle data: viac behov nez bodov, behy s inym poctom bodov, dlazdica mimo obrazu, box okna s inou dlzkou
for bad, text in ((struct.pack(pview.MSG, 0, 0, 2, 2, 5), "bad message"),
                  (struct.pack(pview.MSG, 0, 0, 2, 2, 1) + b"abc\x02", "bad tile"),
                  (struct.pack(pview.MSG, 63, 0, 2, 2, 1) + b"abc\x03", "bad message"),
                  (struct.pack(pview.MSG, 0, 0, 0, 2, 3) + bytes(12), "window box")):
    rc, out, err = once(pview.hello(64, 64) + packed(bad), "5")
    assert rc == 2 and "InvalidDataException" in err and text in err, (bad, rc, err)
rc, out, err = once(pview.hello(64, 64) + b"\xff\xff\xff\xff", "5")             # nie je prud deflate
assert rc == 2 and "InvalidDataException" in err, (rc, err)
for bad in (b"PLK3" + pview.hello(64, 64)[4:], b"PLK4"):      # ina znacka; hlavicka, ktora nedosla cela
    rc, out, err = once(bad, "5")
    assert rc == 2 and ("unexpected header" in err or "connection closed" in err), (bad, rc, err)
# spojenie prijme program, ktory mlci (iny na porte RemoteKITu): appka to vzda po 5 s, nie az po 30
rc, out, err = once(b"", "5", hold=8)
assert rc == 2 and "IOException: the Amiga is not answering" in err, (rc, err)
# odmietnute spojenie: dovod od systemu, nie "connection closed"
rc, out, err = run("127.0.0.1", "6978", "1")
assert rc == 2 and "IOException: Connection refused" in err, (rc, err)
# preklep v adrese; a stroj, ktory na spojenie neodpovie vobec: tak sa sprava Linux, ked je rad spojeni plny
rc, out, err = run("x" * 300, "6978", "1")
assert rc == 2 and "IOException: address not found" in err, (rc, err)
if sys.platform == "linux":
    with socket.create_server(("127.0.0.1", 0), backlog=0) as srv, socket.create_connection(srv.getsockname()):
        rc, out, err = run("127.0.0.1", str(srv.getsockname()[1]), "1")
    assert rc == 2 and "IOException: the Amiga is not answering" in err, (rc, err)
# Amiga, ktora necita (Wi-Fi stoji): vstup z okna nesmie cakat, kym soket zase berie. Cakalo by sa sekundy;
# mensie zdrzanie je na zatazenom PC aj pri spravnom volani
rc, out, err = run("full", "127.0.0.1", str(pview.feed(pview.hello(64, 64), hold=10)))
assert rc == 0 and out[0].startswith("full after") and int(out[0].split()[-2]) < 2000, (rc, out, err)

# koniec spojenia kdekolvek v neznamej sprave alebo v dlazdici nie je chyba: obraz ostava, aky je
noise = random.Random(1).randbytes(32)
rest = packed(struct.pack(pview.MSG, 0, 0, 0, 9, 8) + noise,
              struct.pack(pview.MSG, 0, 0, 8, 1, 8) + b"".join(noise[i:i + 3] + b"\0" for i in range(8)))
for n in range(0, len(rest), 3):
    rc, out, err = once(pview.hello(64, 64) + rest[:n], "5")
    assert rc == 0 and out[0].startswith("screen 64x64 fmt 12 rects") and " passes no " in out[0], (n, rc, out, err)


# protokol v4: ten isty prud sprav zlozi appka aj pview.py a obrazy sa musia zhodnut
def both(scr: pview.Screen, *parts: bytes):
    """Prud s obrazovkou scr v hlavicke a so spravami parts: (kod appky, jej riadky, chyby, obraz podla pview.py)."""
    payload = b"PLK4" + struct.pack(pview.SCREEN, *scr) + packed(*parts, struct.pack(pview.MSG, 1, 7, 0, 0, 0))
    last, shown, _ = pview.receive("127.0.0.1", pview.feed(payload), 9)
    shown = bytearray(shown)
    if pview.runs(last):
        shown[3::4] = bytes(last.w * last.h)              # stvrty bajt bodu z behov je odpad, appka ho nuluje
    return once(payload, "5") + (last, shown)


rnd = random.Random(6)
colours = [rnd.randrange(1 << 24) for _ in range(256)]
vw, vh = 37, 9
for kind, depth, fmt, stride in ((pview.PLANAR, 1, 0, 8), (pview.PLANAR, 5, 0, 8), (pview.PLANAR, 8, 0, 8),
                                 (pview.CHUNKY, 1, 0, 40)) + tuple((pview.CHUNKY, 2, f, 76) for f in range(1, 9)) + \
        ((pview.CHUNKY, 3, 9, 112), (pview.CHUNKY, 3, 10, 112), (pview.CHUNKY, 4, 11, 148)):
    scr = pview.Screen(vw, vh, kind, depth, fmt, 0, stride, 22, 44, b"Test screen")
    if kind == pview.PLANAR or depth == 1:
        n = 1 << (depth if kind == pview.PLANAR else 8)
        data = pview.encode(scr, bytes(rnd.randrange(n) for _ in range(vw * vh)))
        parts = (pview.palette(colours[:n]), pview.lines(scr, 0, data))
    else:
        data = pview.encode(scr, rnd.randbytes(vw * vh * 4))
        parts = (pview.lines(scr, 0, data[:4 * stride]), pview.lines(scr, 4, data[4 * stride:]))
    rc, out, err, last, shown = both(scr, *parts)
    assert rc == 0 and out[-2] == f"screen {vw}x{vh} fmt {fmt} rects 2 passes yes {crc(shown)} " \
        f"kind {kind} depth {depth} stride {stride} aspect 22:44 [Test screen]", \
        (kind, depth, fmt, rc, out, err)
# zmena obrazovky: 32 bitov RGBA s behmi, potom bitplany s paletou az po riadkoch, potom necitatelna
first = pview.Screen(2, 2, pview.CHUNKY, 4, 13, 0, 8, 1, 1, b"A")
second = pview.Screen(9, 3, pview.PLANAR, 2, 0, 0, 4, 44, 44, b"B")
tile = struct.pack(pview.MSG, 0, 0, 2, 2, 1) + b"abc\x03"
rows = pview.lines(second, 0, pview.encode(second, bytes(i % 4 for i in range(27))))
rc, out, err, last, shown = both(first, tile)
assert rc == 0 and f"{crc(shown)} kind 1 depth 4" in out[-2] and shown[:3] == b"cba", (rc, out, err)
rc, out, err, last, shown = both(first, tile, struct.pack(pview.MSG, 1, 7, 0, 0, 0), pview.about(second), rows,
                                 pview.palette(colours[:4]))
assert rc == 0 and "display 9x3 kind 2 flags 0 [B]" in out and out[-2].startswith(
    f"screen 9x3 fmt 0 rects 3 passes yes {crc(shown)} kind 2 depth 2"), (rc, out, err)
# necitatelna, lebo Amiga nema na jej citanie pamat (flags bit 0)
rc, out, err, last, shown = both(second, rows, pview.about(pview.Screen(320, 200, pview.NONE, 0, 0, 1, 0, 1, 1, b"Big")))
assert rc == 0 and "display 320x200 kind 0 flags 1 [Big]" in out and f"{crc(bytes(256000))} kind 0" in out[-2]
for scr, bad, text in ((second, pview.lines(second, 2, pview.encode(second, bytes(27))[:16]), "2 rows at 2"),
                       (second, struct.pack(pview.MSG, 1, 0, 0, 5, 3) + bytes(12), "1 rows at 0, 12 bytes"),
                       (first, struct.pack(pview.MSG, 1, 0, 0, 5, 2) + bytes(8), "1 rows at 0"),
                       (second, tile, "bad message: 2x2 at 0,0"),
                       (second, struct.pack(pview.MSG, 250, 0, 0, 6, 7) + bytes(28), "7 colours from 250"),
                       (second, struct.pack(pview.MSG, 0, 0, 0, 4, 10) + bytes(40), "screen with 40 bytes"),
                       # riadok kratsi nez obraz (bitplany aj body) a pocet riadkov, ktoreho sucin s dlzkou pretecie
                       (pview.Screen(37, 9, pview.PLANAR, 1, 0, 0, 4, 1, 1, b""),
                        struct.pack(pview.MSG, 1, 0, 0, 5, 1) + bytes(4), "1 rows at 0"),
                       (pview.Screen(37, 9, pview.CHUNKY, 2, 5, 0, 72, 1, 1, b""),
                        struct.pack(pview.MSG, 1, 0, 0, 5, 18) + bytes(72), "1 rows at 0"),
                       (pview.Screen(1, 16384, pview.PLANAR, 8, 0, 0, 32768, 1, 1, b""),
                        struct.pack(pview.MSG, 16384, 0, 0, 5, 0), "16384 rows at 0"),
                       (pview.Screen(4, 4, pview.CHUNKY, 2, 12, 0, 8, 1, 1, b""),
                        struct.pack(pview.MSG, 1, 0, 0, 5, 2) + bytes(8), "1 rows at 0")):
    rc, out, err = once(b"PLK4" + struct.pack(pview.SCREEN, *scr) + packed(bad), "5")
    assert rc == 2 and "InvalidDataException" in err and text in err, (bad, rc, err)

# hladanie: odpovie len adresa s RemoteKITom; preklep v adrese a adresa bez odpovede nevadia
with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as u:
    u.bind(("127.0.0.1", 6975))

    def answer(name: bytes) -> None:
        data, peer = u.recvfrom(64)
        if data == b"PLK?":
            u.sendto(struct.pack(pview.FOUND, b"PLK!", 1920, 1080, name), peer)
            u.sendto(b"PLK!" + bytes(10), peer)           # kratka odpoved sa nerata
            if sys.platform != "darwin":                  # Mac ma v sebe len adresu 127.0.0.1
                with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as other:
                    other.bind(("127.0.0.3", 0))          # odpoved z adresy, ktorej sa nikto nepytal, tiez nie
                    other.sendto(struct.pack(pview.FOUND, b"PLK!", 640, 512, b"stranger"), peer)

    for name, shown in (b"PiStorm", "PiStorm"), (b"localhost", ""):       # localhost = Amiga nema meno
        threading.Thread(target=answer, args=(name,), daemon=True).start()
        rc, out, err = run("find", "6975", "192.168.0..225", "x" * 300, "127.0.0.2", "127.0.0.1")
        assert rc == 0 and out[:2] == [f"found 127.0.0.1 1920x1080 [{shown}]", ""], (rc, out, err)

# cela cesta obrazu: e2e.bin zapise amiga/build.sh (skutocny koder remotekit.c pod vamos, e2etest.c); pview.py aj
# appka musia z jeho bajtov zlozit presne obrazovku, ktoru koder videl
data, at, streams = (here.parent.parent / "amiga" / "e2e.bin").read_bytes(), 0, []      # chyba: najprv amiga/build.sh
while at < len(data):
    kind, n = struct.unpack(">II", data[at:at + 8])
    body = data[at + 8:at + 8 + n]
    at += 8 + n
    if kind == 1:
        streams.append({"scr": body, "wire": b"", "points": [], "pal": None})
    elif kind == 2:
        streams[-1]["wire"] += body
    elif kind == 4:
        streams[-1]["pal"] = struct.unpack(">256I", body)
    else:
        assert kind == 3, kind
        streams[-1]["points"].append((len(streams[-1]["wire"]), body, streams[-1]["pal"]))
assert at == len(data) and len(streams) == 13, (at, len(data), len(streams))


def expected(scr, snap: bytes, pal) -> bytearray:
    """Obraz BGRA tak, ako ho ma ukazat PC: snap je pamat obrazovky (chunky) alebo cislo farby na bod (bitplany)."""
    w, h = scr.w, scr.h
    out = bytearray(w * h * 4)
    if scr.kind == pview.PLANAR or scr.depth == 1:
        cols = list(pal)
        if scr.kind == pview.PLANAR and scr.depth == 6:      # EHB: 32 az 63 su polovicne
            cols[32:64] = [(c >> 1) & 0x7F7F7F for c in pal[:32]]
        index = snap if scr.kind == pview.PLANAR else b"".join(snap[y * scr.stride:y * scr.stride + w] for y in range(h))
        for i, v in enumerate(index):
            c = cols[v]
            out[i * 4:i * 4 + 3] = bytes((c & 255, c >> 8 & 255, c >> 16 & 255))
        return out
    if pview.runs(scr):
        for y in range(h):
            row = snap[y * scr.stride:y * scr.stride + w * 4]
            for k in range(3):
                out[y * w * 4 + k:(y + 1) * w * 4:4] = row[(k if scr.fmt == 12 else 2 - k)::4]
        return out
    return pview.decode(scr, snap, None)[0]


for k, s in enumerate(streams):
    scr = pview.Screen(*struct.unpack(pview.SCREEN, s["scr"]))
    for j, (upto, snap, pal) in enumerate(s["points"]):           # pview.py v kazdom zaznamenanom bode
        want = expected(scr, snap, pal)
        got = pview.receive("127.0.0.1", pview.feed(b"PLK4" + s["scr"] + s["wire"][:upto]), 99)[1]
        assert all(got[i::4] == want[i::4] for i in range(3)), f"e2e pview: prud {k} {scr[:9]} bod {j}"
    want = expected(scr, *s["points"][-1][1:])                   # appka cely prud
    want[3::4] = bytes(scr.w * scr.h)
    rc, out, err = once(b"PLK4" + s["scr"] + s["wire"], "99")
    line = [x for x in out if x.startswith("screen ")]
    assert rc == 0 and line and f"{crc(want)} " in line[0], f"e2e appka: prud {k} {scr[:9]}: {rc} {line} {err[:300]}"
print("feedtest OK")
