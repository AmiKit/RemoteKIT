#!/bin/sh
# RemoteKIT pre Windows (64 bitov, Windows 10 a 11), preklad vo WSL prekladacom MinGW:
#   wsl -e sh app/win.sh
# Treba gcc-mingw-w64-x86-64 (Debian a Ubuntu), SDL2 pre MinGW (SDL2-devel-2.x-mingw.tar.gz z
# https://github.com/libsdl-org/SDL/releases, priecinok x86_64-w64-mingw32 v SDL2) a staticku zlib
# (libz-mingw-w64-dev, priecinok usr/x86_64-w64-mingw32 v ZLIB), na ikonu imagemagick. Vystup: out/RemoteKIT.exe,
# jeden subor so SDL2 vnutri. Potom bezia skusky protokolu, vstupu, vypoctov okna a okna na skrytej ploche ako
# v build.sh, v Pythone pre Windows (py.exe).
set -e
cd "$(dirname "$0")"
sdl=${SDL2:-$HOME/remotekit-win/SDL2-2.32.10/x86_64-w64-mingw32}
z=${ZLIB:-$HOME/remotekit-win/zlib/usr/x86_64-w64-mingw32}
mkdir -p out
# UTF-8 ako kodova stranka procesu: fopen s cestou s diakritikou (meno pouzivatela); Common Controls 6: okno
# s chybou ma tlacidla dnesnych Windows
cat >out/RemoteKIT.manifest <<EOF
<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<assembly xmlns="urn:schemas-microsoft-com:asm.v1" manifestVersion="1.0">
  <assemblyIdentity type="win32" name="RemoteKIT" version="1.0.0.0"/>
  <application xmlns="urn:schemas-microsoft-com:asm.v3">
    <windowsSettings>
      <activeCodePage xmlns="http://schemas.microsoft.com/SMI/2019/WindowsSettings">UTF-8</activeCodePage>
    </windowsSettings>
  </application>
  <dependency>
    <dependentAssembly>
      <assemblyIdentity type="win32" name="Microsoft.Windows.Common-Controls" version="6.0.0.0"
                        processorArchitecture="*" publicKeyToken="6595b64144ccf1df" language="*"/>
    </dependentAssembly>
  </dependency>
</assembly>
EOF
convert icon.png -define icon:auto-resize=256,64,48,32,24,16 out/RemoteKIT.ico
cat >out/win.rc <<EOF
1 24 "RemoteKIT.manifest"
1 ICON "RemoteKIT.ico"
1 VERSIONINFO
FILEVERSION 1,0,0,0
PRODUCTVERSION 1,0,0,0
BEGIN
  BLOCK "StringFileInfo"
  BEGIN
    BLOCK "040904b0"
    BEGIN
      VALUE "FileDescription", "RemoteKIT"
      VALUE "FileVersion", "1.0.0.0"
      VALUE "ProductName", "RemoteKIT"
      VALUE "ProductVersion", "1.0"
    END
  END
  BLOCK "VarFileInfo"
  BEGIN
    VALUE "Translation", 0x409, 1200
  END
END
EOF
x86_64-w64-mingw32-windres out/win.rc -O coff -o out/win.o
cc="x86_64-w64-mingw32-gcc -std=c99 -O2 -Wall -Wextra -D_WIN32_WINNT=0x0A00 -I$z/include -static -s"
$cc $($sdl/bin/sdl2-config --prefix=$sdl --cflags) -o out/RemoteKIT.exe main.c choose.c view.c wire.c input.c \
    layout.c text.c out/win.o $($sdl/bin/sdl2-config --prefix=$sdl --static-libs) -L$z/lib -lz -lws2_32 -ldwmapi \
    -lgdi32
$cc -o out/feedtest.exe test/feedtest.c wire.c -L$z/lib -lz -lws2_32
$cc -o out/inputtest.exe test/inputtest.c input.c
$cc -o out/layouttest.exe test/layouttest.c layout.c
# e2e.bin zo stareho kodera by prehral stary zaznam
for f in ../amiga/remotekit.c ../amiga/test/inputtest.c ../amiga/test/e2etest.c; do
    [ ../amiga/e2e.bin -nt $f ] || { echo "FAIL: e2e.bin je starsi nez $f: najprv amiga/build.sh"; exit 1; }
done
py.exe test/remotekit.py selftest
py.exe test/feedtest.py
py.exe test/inputtest.py
py.exe test/layouttest.py
py.exe test/windowtest.py
