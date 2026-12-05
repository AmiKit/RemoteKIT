"""Skuska vypoctov okna appky (app/out/layouttest) proti funkciam remotekit.py: poloha obrazu, posun vyrezu,
obrys tahaneho okna, komu patri udalost mysi a farby pasika musia vyjst rovnako (texty pasika ma appka vlastne).
Tvar bodu, zvacsenie, odozva z poslednych merani a pasik pred prvym meranim (remotekit.py ich nema) proti
hodnotam vypisanym tu. Pusta ju app/build.sh, app/win.sh a app/mac.sh.
    python3 app/test/layouttest.py"""
import os
import pathlib
import random
import subprocess
import sys

import remotekit as rk

here = pathlib.Path(__file__).resolve().parent

EXE = os.environ.get("LAYOUTTEST") or str(here.parent / "out" / ("layouttest.exe" if sys.platform == "win32" else "layouttest"))
rnd = random.Random(2)
calls, want = [], []
# rady appky k cervenej hodnote, podla zaciatku rady v remotekit.py
SHORT = {"AMIGA IS BUSY": "AMIGA IS BUSY: CLOSE PROGRAMS", "TOO MUCH IS MOVING ON SCREEN": "TOO MUCH MOVING: STOP ANIMATIONS",
         "WEAK WI-FI": "WEAK WI-FI: MOVE CLOSER"}


def add(line: list, result) -> None:
    calls.append(" ".join(map(str, line)))
    want.append(result)


def size() -> int:
    return rnd.choice([0, 1, 320, 640, 1280, 1920, 1920 + rk.BAR, 3440, rnd.randrange(4000)])


for _ in range(4000):
    o, c, v, n = rnd.randrange(-4000, 400), rnd.randrange(-5, 4000), size(), size()
    add(["f", o, v, n], str(rk.fit(o, v, n)))
    c = rnd.choice([c, 0, rk.PAN - 1, rk.PAN, v - rk.PAN - 1, v - rk.PAN, v - 1])
    add(["s", o, c, v, n], str(rk.slide(o, c, v, n)))
    gx, gy, w, h = rnd.randrange(2000), rnd.randrange(1200), rnd.choice([640, 1920]), rnd.choice([480, 1080])
    box = [rnd.randrange(-100, 2000), rnd.randrange(-50, 1100), rnd.randrange(1, 2100), rnd.randrange(1, 1200)]
    if rnd.random() < 0.5:                                # gadget velkosti: k boxu medze okna
        box += [rnd.randrange(1, 600), rnd.randrange(1, 400), rnd.choice([65535, rnd.randrange(1, 2500)]),
                rnd.choice([65535, rnd.randrange(1, 1500)])]
    hit = [] if rnd.random() < 0.1 else [gx + rnd.randrange(-4, 5), gy + rnd.randrange(-4, 5)] + box
    buttons = rnd.choice([0, 0x4000, 0x2000, 0x5000, 0x6000])
    held = rk.held(tuple(hit) or None, [gx, gy], buttons)
    add(["h", buttons, gx, gy] + hit, "none" if held is None else " ".join(map(str, held)))
    px, py = rnd.randrange(-50, 2000), rnd.randrange(-50, 1200)
    add(["o", gx, gy, px, py, w, h] + box, " ".join(map(str, rk.outline(tuple(box), (gx, gy), (px, py), w, h))))
    inside, bit, up = rnd.randrange(2), rnd.choice([0, 0x4000, 0x2000, 0x1000]), rnd.randrange(2)
    add(["y", inside, buttons, bit, up], str(rk.stray(bool(inside), buttons, bit, bool(up))))
    # hodnoty pasika okolo hranic a na poloviciach: zaokruhlenie aj farba musia sediet. Farby a to, ktore rady
    # pridu, su z remotekit.py; texty ma appka vlastne (tabulator pred hodnotou: pasik ju pise farbou)
    lag, kbs, rtt = [rnd.choice([0, 0.5, 1.5, 2.5, 149, 149.5, 150, 399.9, 400, 400.5, 599.5, 600, 1200, 1200.5, 500,
                                 500.5, rnd.random() * 2000]) for _ in range(3)]
    late = rnd.choice([0, 0, 1000.5, 1500, rnd.random() * 5000])
    old = rk.status(lag, kbs, rtt, late)
    texts = [f"Input lag: \t{lag:.0f} ms", f"Stream: \t{kbs:.0f} kB/s",
             f"Network ping: \t{f'over {late:.0f}' if late else round(rtt)} ms"]
    # ping bez odpovede ma v appke vlastnu radu, remotekit.py radi aj vtedy Wi-Fi
    texts += ["AMIGA IS NOT ANSWERING" if late and text.startswith("WEAK") else SHORT[text.split(":")[0]]
              for text, _ in old[3:]]
    add(["t"] + [repr(float(x)) for x in (lag, kbs, rtt, late)],
        "".join(f"{text}/{colour};" for text, (_, colour) in zip(texts, old)))

# tvar bodu podla rezimu Amigy (tiky z DisplayInfo): kolkokrat sa bod kresli vodorovne a zvislo
for (ax, ay), shape in {(1, 1): "1 1", (44, 44): "1 1", (22, 44): "1 2", (44, 22): "2 1", (22, 22): "1 1",
                        (11, 44): "1 4", (11, 22): "1 2", (22, 52): "1 2", (44, 52): "1 1", (44, 26): "2 1",
                        (22, 26): "1 1", (0, 0): "1 1", (0, 44): "1 1", (44, 0): "1 1", (1, 200): "1 1",
                        (200, 1): "1 1", (10, 44): "1 4", (10, 45): "1 1"}.items():
    add(["p", ax, ay], shape)
# zvacsenie: volba 1 az 3 najviac po to, co sa zmesti na monitor; 0 = MAX; obraz vacsi nez monitor ostava 1:1
for call, zoom in (((1, 640, 512, 1920, 1080), 1), ((2, 640, 512, 1920, 1080), 2), ((3, 640, 512, 1920, 1080), 2),
                   ((0, 640, 512, 1920, 1080), 2), ((0, 320, 256, 1920, 1080), 4), ((3, 320, 256, 1920, 1080), 3),
                   ((0, 320, 256, 3840, 2160), 8), ((0, 1920, 1080, 1920, 1080), 1), ((3, 1920, 1080, 1920, 1080), 1),
                   ((0, 2120, 1200, 1920, 1080), 1), ((2, 2120, 1200, 1920, 1080), 1), ((0, 640, 541, 1920, 1080), 1),
                   ((0, 640, 540, 1920, 1080), 2), ((0, 961, 100, 1920, 1080), 1)):
    add(["z", *call], str(zoom))
# odozva v pasiku: najmensie z poslednych styroch merani; kruh sa prepisuje od zaciatku, nemerane miesta sa nerataju
for call, lag in (((0, 0, 0, 0, 0), 0), ((1, 623, 0, 0, 0), 623), ((2, 623, 50, 0, 0), 50), ((3, 700, 800, 600, 0), 600),
                  ((4, 700, 800, 900, 650), 650), ((5, 30, 800, 900, 650), 30), ((6, 900, 800, 700, 650.5), 650.5)):
    add(["l", *call], str(lag))
# este nezmerane (-1): pomlcka sedou; ping bez odpovede ma prednost
for rtt, late, ping in ((-1, 0, f"-/{rk.DIM}"), (-1, 1500, f"over 1500 ms/{rk.BAD};AMIGA IS NOT ANSWERING/{rk.BAD}")):
    add(["t", -1.0, 0.0, float(rtt), float(late)], f"Input lag: \t-/{rk.DIM};Stream: \t0 kB/s/{rk.GOOD};Network ping: \t{ping};")

done = subprocess.run([EXE], input="\n".join(calls) + "\n", capture_output=True, text=True, timeout=120)
assert done.returncode == 0 and not done.stderr, (done.returncode, done.stderr)
got = done.stdout.split("\n")[:-1]
assert len(got) == len(want), (len(got), len(want))
for line, a, b in zip(calls, got, want):
    assert a == b, f"{line}: appka {a!r}, Python {b!r}"
print("layouttest OK")
