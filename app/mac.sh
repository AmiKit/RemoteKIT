#!/bin/sh
# RemoteKIT pre Mac, na Macu s nastrojmi Xcode (xcode-select --install):
#   sh app/mac.sh        out/RemoteKIT.app (arm64 aj Intel, od macOS 10.13, SDL2.framework vnutri, podpis ad hoc)
#                        a out/RemoteKIT-macOS.zip; potom skusky protokolu, vstupu a vypoctov okna ako v build.sh
#   sh app/mac.sh sign   tu istu appku podpise Developer ID, da notarizovat a zbali znova; v Terminali Macu
#                        s klucom (cez ssh je kluc zamknuty), profil notarizacie "AmiKit" (xcrun notarytool
#                        store-credentials)
# Treba SDL2.framework z vydania SDL (SDL2-2.x.dmg, https://github.com/libsdl-org/SDL/releases) v
# ~/Library/Frameworks, na skusky python3.
set -e
cd "$(dirname "$0")"
app=out/RemoteKIT.app
fw=$HOME/Library/Frameworks
if [ "$1" = sign ]; then
    id=4B41E784FDECCBA9FA37B5D747585C45C250F16A    # Developer ID Application: Jan Zahurancik (S764K9G7TP)
    codesign --force --options runtime --timestamp --sign $id $app/Contents/Frameworks/SDL2.framework
    codesign --force --options runtime --timestamp --sign $id $app
    codesign --verify --deep --strict --verbose=2 $app
    rm -f out/notarize.zip out/RemoteKIT-macOS.zip
    ditto -c -k --keepParent $app out/notarize.zip     # zip sa staplovat neda: notarizuje sa zip, ticket ide do appky
    xcrun notarytool submit out/notarize.zip --keychain-profile AmiKit --wait
    xcrun stapler staple $app
    spctl -a -vv -t exec $app
    rm out/notarize.zip
    ditto -c -k --norsrc --noextattr --noqtn --keepParent $app out/RemoteKIT-macOS.zip
    echo "signed, notarized and stapled: $PWD/out/RemoteKIT-macOS.zip"
    exit 0
fi
mkdir -p out
rm -rf $app
mkdir -p $app/Contents/MacOS $app/Contents/Frameworks $app/Contents/Resources
rm -rf out/icon.iconset
mkdir out/icon.iconset
for n in 16 32 128 256; do
    sips -z $n $n icon.png --out out/icon.iconset/icon_${n}x${n}.png >/dev/null
    sips -z $((n * 2)) $((n * 2)) icon.png --out out/icon.iconset/icon_${n}x${n}@2x.png >/dev/null
done
cp icon.png out/icon.iconset/icon_512x512.png
iconutil -c icns out/icon.iconset -o $app/Contents/Resources/RemoteKIT.icns
cat >$app/Contents/Info.plist <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
	<key>CFBundleDevelopmentRegion</key>
	<string>en</string>
	<key>CFBundleExecutable</key>
	<string>RemoteKIT</string>
	<key>CFBundleIconFile</key>
	<string>RemoteKIT</string>
	<key>CFBundleIdentifier</key>
	<string>sk.amiga.remotekit</string>
	<key>CFBundleInfoDictionaryVersion</key>
	<string>6.0</string>
	<key>CFBundleName</key>
	<string>RemoteKIT</string>
	<key>CFBundlePackageType</key>
	<string>APPL</string>
	<key>CFBundleShortVersionString</key>
	<string>1.0</string>
	<key>CFBundleVersion</key>
	<string>1.0</string>
	<key>LSApplicationCategoryType</key>
	<string>public.app-category.utilities</string>
	<key>LSMinimumSystemVersion</key>
	<string>10.13</string>
	<key>NSHighResolutionCapable</key>
	<true/>
	<key>NSHumanReadableCopyright</key>
	<string>(C) Jan Zahurancik / AmiKit</string>
	<key>NSLocalNetworkUsageDescription</key>
	<string>RemoteKIT finds Amigas on your local network.</string>
	<key>NSPrincipalClass</key>
	<string>NSApplication</string>
</dict>
</plist>
EOF
ditto $fw/SDL2.framework $app/Contents/Frameworks/SDL2.framework
# hlavicky appka nepotrebuje
rm -r $app/Contents/Frameworks/SDL2.framework/Headers $app/Contents/Frameworks/SDL2.framework/Versions/A/Headers
mac="-arch arm64 -arch x86_64 -mmacosx-version-min=10.13"
clang $mac -O2 -Wall -Wextra -fobjc-arc -c mac.m -o out/mac.o
clang $mac -std=c99 -O2 -Wall -Wextra -F$fw -I$fw/SDL2.framework/Headers -o $app/Contents/MacOS/RemoteKIT \
    main.c choose.c view.c wire.c input.c layout.c text.c out/mac.o \
    -framework SDL2 -framework Cocoa -framework CoreText -framework CoreGraphics -lz \
    -Wl,-rpath,@executable_path/../Frameworks
codesign --force --deep --sign - $app
rm -f out/RemoteKIT-macOS.zip
ditto -c -k --norsrc --noextattr --noqtn --keepParent $app out/RemoteKIT-macOS.zip
echo "built $app ($(lipo -archs $app/Contents/MacOS/RemoteKIT))"

# skusky pre procesor tohto Macu
cc="clang -std=c99 -O2 -Wall -Wextra"
$cc -o out/feedtest test/feedtest.c wire.c -lz
$cc -o out/inputtest test/inputtest.c input.c
$cc -o out/layouttest test/layouttest.c layout.c
python3 test/feedtest.py
python3 test/inputtest.py
python3 test/layouttest.py
