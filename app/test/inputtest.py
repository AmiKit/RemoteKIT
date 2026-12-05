"""Skuska vstupu appky (app/out/inputtest) proti triede Input z remotekit.py: ten isty rad krokov musi dat
v oboch tie iste spravy pre Amigu, bajt po bajte. Pevne scenare zo selftestu remotekit.py a k nim nahodne rady
krokov. Pusta ju app/build.sh, app/win.sh a app/mac.sh.
    python3 app/test/inputtest.py"""
import os
import pathlib
import random
import struct
import subprocess
import sys

import remotekit

here = pathlib.Path(__file__).resolve().parent

EXE = os.environ.get("INPUTTEST") or str(here.parent / "out" / ("inputtest.exe" if sys.platform == "win32" else "inputtest"))


def python(steps: list) -> str:
    """To iste, co robi inputtest.exe, s triedou Input z remotekit.py."""
    out = []
    inp = remotekit.Input(lambda *event: out.append(struct.pack(remotekit.IN, *event).hex()))
    for op, *v in steps:
        if op == "k":
            inp.key(v[0], bool(v[1]), bool(v[2]), None if v[3] < 0 else v[3])
        elif op == "s":
            out.append(f"={inp.scancode(v[0], v[1], v[2])}")
        elif op == "w":
            out.append(f"={inp.win(v[0], bool(v[1]), bool(v[2]))}")
        elif op == "p":
            inp.pointer(v[0], v[1])
        elif op == "b":
            inp.button(v[0], v[1], bool(v[2]), v[3], v[4])
        elif op == "r":
            inp.release(bool(v[0]))
        elif op == "t":
            out += [f"{sc}:{raw}" for sc, raw in sorted(remotekit.RAW.items())]
    out.append(f"caps {inp.caps} buttons {inp.buttons} qual {inp.qual()}")
    return "\n".join(out) + "\n"


def both(steps: list, name: str) -> str:
    text = "".join(" ".join(map(str, step)) + "\n" for step in steps)
    done = subprocess.run([EXE], input=text, capture_output=True, text=True, timeout=60)
    want = python(steps)
    assert done.returncode == 0 and not done.stderr, (name, done.returncode, done.stderr)
    if done.stdout != want:
        got, exp = done.stdout.split("\n"), want.split("\n")
        at = next(i for i in range(max(len(got), len(exp))) if got[i:i + 1] != exp[i:i + 1])
        raise AssertionError(f"{name}: riadok {at}: appka {got[at:at + 1]}, Python {exp[at:at + 1]}")
    return want


# pevne scenare: tabulka klavesov; Shift, A a opakovanie; Caps Lock a numericka; dva Ctrl; tlacidla a poloha;
# strata fokusu; Win videny a nevideny Windows
fixed = [("t",), ("p", 1919, 1079), ("p", 5, 6),
         ("k", 0x60, 1, 0, -1), ("k", 0x20, 1, 0, -1), ("k", 0x20, 1, 1, -1), ("k", 0x60, 1, 1, -1),
         ("k", 0x20, 0, 0, -1), ("k", 0x60, 0, 0, -1), ("k", 0x70, 1, 1, -1), ("k", 0x70, 0, 0, -1),
         ("k", 0x62, 1, 0, -1), ("k", 0x62, 0, 0, -1), ("k", 0x1D, 1, 0, -1), ("k", 0x62, 1, 0, -1),
         ("k", 0x62, 0, 0, -1),
         ("k", 0x63, 1, 0, 0x1D), ("k", 0x63, 1, 0, 0x11D), ("k", 0x63, 0, 0, 0x1D), ("k", 0x63, 0, 0, 0x11D),
         ("b", 0x68, 0x4000, 1, 5, 6), ("p", 5, 6), ("p", 7, 6), ("r", 0), ("b", 0x68, 0x4000, 1, 7, 6), ("r", 1),
         ("k", 0x63, 1, 0, 0x1D), ("r", 1), ("k", 0x63, 1, 0, 0x1D), ("r", 1),
         ("w", 0x5B, 0, 1), ("w", 0x5B, 1, 0), ("w", 0x5C, 0, 0), ("w", 0x5C, 0, 0), ("w", 0x5C, 1, 0),
         ("s", 0x57, 0, 0), ("s", 0x58, 0, 0), ("s", 0x138, 0, 0), ("s", 0x138, 0, 1), ("s", 0x138, 1, 0)]
text = both(fixed, "pevne scenare")
assert text.count(":") == 98 and "87:" not in text and "88:" not in text, "F11 a F12 nemaju byt v tabulke"

# nahodne rady: male mnoziny hodnot, aby sa stretli opakovania, dva klavesy PC na jeden klaves Amigy, Caps Lock,
# mrtve klavesy, tlacidla a pustenie vsetkeho
rnd = random.Random(1)
raws = [0x60, 0x61, 0x62, 0x63, 0x64, 0x65, 0x66, 0x67, 0x00, 0x20, 0x31, 0x45, 0x1D, 0x5E, 0x70, 0x7A]
scans = [0x1D, 0x11D, 0x2A, 0x36, 0x38, 0x138, 0x15D, 0x3A, 0x1E, 0x2C, 0x4F, 0x148, 0x57, 0x58, 0x99]
buttons = [(0x68, 0x4000), (0x69, 0x2000), (0x6A, 0x1000)]
for case in range(40):
    steps = [("p", 0, 0)]                                 # prva poloha: pustenie tlacidla ju potrebuje
    for _ in range(500):
        pick = rnd.random()
        if pick < 0.30:
            steps.append(("k", rnd.choice(raws), rnd.randrange(2), rnd.randrange(2), rnd.choice([-1, 1, 2])))
        elif pick < 0.60:
            steps.append(("s", rnd.choice(scans), rnd.randrange(2), rnd.randrange(2)))
        elif pick < 0.70:
            steps.append(("w", rnd.choice([0x5B, 0x5C]), rnd.randrange(2), rnd.randrange(2)))
        elif pick < 0.80:
            steps.append(("p", rnd.randrange(4), rnd.randrange(4)))
        elif pick < 0.92:
            steps.append(("b", *rnd.choice(buttons), rnd.randrange(2), rnd.randrange(4), rnd.randrange(4)))
        else:
            steps.append(("r", rnd.randrange(2)))
    both(steps, f"nahodny rad {case}")
print("inputtest OK")
