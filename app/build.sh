#!/bin/sh
# RemoteKIT pre Linux (Mac: mac.sh): okno v SDL2, protokol, vstup a vypocty okna v C. Na Linuxe alebo vo WSL:
#   sh app/build.sh
# Treba gcc, SDL2, zlib, FreeType a fontconfig (Debian a Ubuntu: libsdl2-dev zlib1g-dev libfreetype-dev
# libfontconfig-dev), na ikonu xxd, na ikonu aj skusky imagemagick, na skusky python3, xvfb a xdotool. Vystup ide
# do app/out/; po preklade bezia skusky protokolu, vstupu a vypoctov okna proti Pythonu (app/test/*.py) a skuska
# okna pod Xvfb.
set -e
cd "$(dirname "$0")"
mkdir -p out
cc="${CC:-gcc} -std=c99 -D_DEFAULT_SOURCE -O2 -Wall -Wextra"     # bez -Werror: iny gcc nesmie zastavit preklad
# Linux nema ikonu v subore programu: okno si ju nastavi z tychto dat (view_icon)
convert icon.png -resize 64x64 -define bmp:format=bmp4 out/icon.bmp
(cd out && xxd -i icon.bmp >icon.h)
$cc $(sdl2-config --cflags) $(pkg-config --cflags freetype2 fontconfig) -DREMOTEKIT_ICON -Iout -o out/RemoteKIT \
    main.c choose.c view.c wire.c input.c layout.c text.c \
    $(sdl2-config --libs) $(pkg-config --libs freetype2 fontconfig) -lz -lm
$cc -o out/feedtest test/feedtest.c wire.c -lz
$cc -o out/inputtest test/inputtest.c input.c
$cc -o out/layouttest test/layouttest.c layout.c -lm
# e2e.bin zo stareho kodera by prehral stary zaznam
for f in ../amiga/remotekit.c ../amiga/test/inputtest.c ../amiga/test/e2etest.c; do
    [ ../amiga/e2e.bin -nt $f ] || { echo "FAIL: e2e.bin je starsi nez $f: najprv amiga/build.sh"; exit 1; }
done
python3 test/feedtest.py
python3 test/inputtest.py
python3 test/layouttest.py
python3 test/windowtest.py
