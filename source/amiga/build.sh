#!/bin/sh
# Preklad programu RemoteKIT pre Amigu Bebbo GCC 6.5 vo WSL, skuska vstupnej casti (test/inputtest.c) a kodera obrazu
# (test/e2etest.c) pod vamos z amitools (~/amitools-venv):
#   wsl -e sh amiga/build.sh
set -e
cd "$(dirname "$0")"
export PATH=/opt/amiga/bin:$PATH

# -fno-common: libnix nema otvarat kniznice sam; -mno-bitfield: chyba GCC 6.5 pri -m68020.
# -fno-peephole2 je NUTNE: GCC 6.5.0b inak spoji `clr.w` + `clr.l` susednych poloziek struktury do
# jedneho `clr.l` (zlib trees.c: bi_buf = 0; bi_valid = 0) a deflate dava neplatny prud bez varovania.
OPT="-noixemul -m68020 -mno-bitfield -fno-common -fno-peephole2 -O2 -fomit-frame-pointer"

# zlib 1.3.1, len deflate (zlib/LICENSE); funkcie, ktore nikto nevola, vynecha linker (--gc-sections). Zmeneny je len
# slide_hash() v deflate.c (oznacene tam, vystup je rovnaky); varovania cudzieho kodu sa nesleduju
for f in deflate trees zutil adler32; do
    m68k-amigaos-gcc $OPT -DNO_GZIP -ffunction-sections -c zlib/$f.c -o zlib/$f.o
done
m68k-amigaos-gcc $OPT -Wall -Wextra -Izlib -o RemoteKIT remotekit.c zlib/deflate.o zlib/trees.o zlib/zutil.o zlib/adler32.o \
    -Wl,-Map,RemoteKIT.map,--gc-sections
m68k-amigaos-gcc $OPT -Wall -Wextra -Izlib -o inputtest test/inputtest.c zlib/deflate.o zlib/trees.o zlib/zutil.o zlib/adler32.o
# -Wno-unused: e2etest berie z test/inputtest.c aj to, co vola len jeho main()
m68k-amigaos-gcc $OPT -Wall -Wextra -Wno-unused -Izlib -o e2etest test/e2etest.c zlib/deflate.o zlib/trees.o zlib/zutil.o zlib/adler32.o
rm zlib/*.o
# -m: bez neho objdump rozlozi mulu.l/divu.l na .short a vymysleny btst (falosny poplach nizsie)
m68k-amigaos-objdump -m m68k:68020 -d RemoteKIT > RemoteKIT.dis

if grep -o 'libstubs.a([^)]*)' RemoteKIT.map | sort -u | grep -v 'dos.o'; then
    echo "FAIL: libnix by pred main() otvaral kniznice vyssie"; exit 1
fi
if grep -o '[a-z0-9]*\.a(__initstdio[^)]*)' RemoteKIT.map | sort -u | grep .; then
    echo "FAIL: stdio z libnix: odpojeny proces by ho zdedil od Shellu a pri konci mu zatvaral subory"; exit 1
fi
if grep -E 'b(tst|set|clr|chg) #-' RemoteKIT.dis; then
    echo "FAIL: test bitu so zapornym cislom (chyba GCC 6.5)"; exit 1
fi
V=$(mktemp -d)                  # vlastny RAM: pre vamos; dva vamos naraz by si ho inak vzali
trap 'rm -rf "$V"' EXIT
"$HOME/amitools-venv/bin/vamos" --vols-base-dir "$V" -C 68020 inputtest
"$HOME/amitools-venv/bin/vamos" --vols-base-dir "$V" -C 68020 -m 8192 -s 64 e2etest   # e2e.bin pre skusku appky (app/test/feedtest.py)
ls -l RemoteKIT
