#!/bin/bash
# Makes Loopblade.app, the thing a Mac user double-clicks, out of a finished build: the program, what a Mac reads about
# it (tools/mac/Info.plist), its icon, and its own plug-ins and models in Contents/Resources, where the program looks
# for them when it runs from inside an application (os::shippedWith). Run from the top of the source, on a Mac.
#   tools/mac-app.sh <the folder Loopblade was built into> <the folder to put Loopblade.app in>
# The application is signed without a name, which lets it run on the Mac that made it and, after the user has allowed
# it once in System Settings, on others. To sign with a Developer ID for Apple to notarise, name it:
#   LB_SIGN_AS="Developer ID Application: ..." tools/mac-app.sh ...
# Says what it did, one line each; ends with an error when the application is not whole.
set -u
bin="$1"
app="$2/Loopblade.app"
as="${LB_SIGN_AS:--}"
if [ ! -x "$bin/Loopblade" ]; then
    echo "no program at $bin/Loopblade"
    exit 1
fi
rm -rf "$app"
mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources" || exit 1
cp "$bin/Loopblade" "$app/Contents/MacOS/Loopblade" || exit 1

# The version is the one CMakeLists.txt names; the oldest macOS it runs on is the one it was built for.
version=$(sed -n -E 's/^project\(Loopblade VERSION ([0-9.]+).*/\1/p' CMakeLists.txt)
oldest=$(vtool -show-build "$bin/Loopblade" 2> /dev/null | awk '$1 == "minos" { print $2; exit }')
[ -z "$oldest" ] && oldest=$(sw_vers -productVersion | cut -d . -f 1).0
sed -e "s/@VERSION@/${version:-1.0.0}/g" -e "s/@MINIMUM@/$oldest/g" tools/mac/Info.plist > "$app/Contents/Info.plist"
printf 'APPL????' > "$app/Contents/PkgInfo"
plutil -lint "$app/Contents/Info.plist" > /dev/null || { echo "Info.plist is not well formed"; exit 1; }
echo "version ${version:-1.0.0}, for macOS $oldest and later, $(lipo -archs "$bin/Loopblade" 2> /dev/null) only"

# The icon is the Windows one, redrawn at the sizes a Mac asks for. Without it the application still works: it shows
# the plain icon every program without one gets.
icons=$(mktemp -d)/Loopblade.iconset
mkdir -p "$icons"
if sips -s format png Source/App/Loopblade.ico --out "$icons/whole.png" > /dev/null 2>&1; then
    for size in 16 32 128 256 512; do
        sips -z $size $size "$icons/whole.png" --out "$icons/icon_${size}x${size}.png" > /dev/null 2>&1
        sips -z $((size * 2)) $((size * 2)) "$icons/whole.png" --out "$icons/icon_${size}x${size}@2x.png" > /dev/null 2>&1
    done
    wide=$(sips -g pixelWidth "$icons/whole.png" | awk '/pixelWidth/ { print $2 }')
    rm "$icons/whole.png"
    if iconutil -c icns "$icons" -o "$app/Contents/Resources/Loopblade.icns" 2> /dev/null; then
        echo "icon: from the Windows one, which is $wide dots wide"
    else
        echo "icon: none, the Mac could not make one from the Windows icon"
    fi
else
    echo "icon: none, the Mac could not read the Windows icon"
fi

# Loopblade's own plug-ins, and the stem models when this build has them
count=0
if [ -d "$bin/Homebrew" ]; then
    cp -R "$bin/Homebrew" "$app/Contents/Resources/Homebrew" || exit 1
    count=$(find "$app/Contents/Resources/Homebrew" -maxdepth 1 -name "*.vst3" | wc -l | tr -d ' ')
fi
echo "plug-ins inside: $count"
if [ -d "$bin/Models" ]; then
    cp -R "$bin/Models" "$app/Contents/Resources/Models" || exit 1
    echo "stem models inside"
else
    echo "stem models: none in this build"
fi

# A library that is not part of macOS would be missing on every Mac but this one
other=$(otool -L "$app/Contents/MacOS/Loopblade" | tail -n +2 | awk '{ print $1 }' | grep -v -E '^(/usr/lib/|/System/Library/)' | tr '\n' ' ')
if [ -n "$other" ]; then
    echo "NEEDS libraries that are not part of macOS: $other"
else
    echo "needs nothing that is not part of macOS"
fi

# Signed from the inside out: each plug-in, then the whole. A named signature also takes the hardened runtime and the
# leave Loopblade asks for (tools/mac/Loopblade.entitlements), which Apple wants before it notarises.
named=()
[ "$as" != "-" ] && named=(--options runtime --timestamp --entitlements tools/mac/Loopblade.entitlements)
for plugin in "$app/Contents/Resources/Homebrew"/*.vst3; do
    [ -d "$plugin" ] || continue
    codesign --force --deep --sign "$as" ${named[@]+"${named[@]}"} "$plugin" 2> /dev/null || { echo "could not sign $(basename "$plugin")"; exit 1; }
done
codesign --force --sign "$as" ${named[@]+"${named[@]}"} "$app" 2> sign.log || { echo "could not sign the application: $(head -n 2 sign.log | tr '\n' ' ')"; exit 1; }
if codesign --verify --deep --strict "$app" 2> sign.log; then
    if [ "$as" = "-" ]; then echo "signed without a name, and the signature holds"; else echo "signed as $as, and the signature holds"; fi
else
    echo "the signature does not hold: $(head -n 3 sign.log | tr '\n' ' ')"
    exit 1
fi
echo "size: $(du -sh "$app" | cut -f 1 | tr -d ' ')"
