#!/usr/bin/env bash
# The Mac disk image (owner, 2026-10-07): one KaiwaLens.app for Apple Silicon
# and Intel, macOS 15 and later, in a .dmg with the usual Applications link.
#
#   tools/macos_dmg.sh            build (preset macos-release), check, package
#
# Writes build-macos-release/KaiwaLens-<version>-macos.dmg and its .sha256.
# Until there is a Developer ID the app is signed ad hoc and not notarized:
# a download from the site opens only through System Settings > Privacy &
# Security > Open Anyway. That is for testing, not for learners.
#
# The checks fail the run rather than ship a bundle that works only here:
# every Mach-O file in it has both architectures, asks for no macOS newer
# than 15.0, and names nothing under Homebrew's prefixes.
set -euo pipefail

cd "$(dirname "$0")/.."
if [[ -x /opt/homebrew/bin/brew ]]; then
    eval "$(/opt/homebrew/bin/brew shellenv)"
elif [[ -x /usr/local/bin/brew ]]; then
    eval "$(/usr/local/bin/brew shellenv)"
fi

build=build-macos-release
minimum=15.0
archs=(arm64 x86_64)

echo "=== build (preset macos-release)"
caffeinate -dims cmake --preset macos-release
caffeinate -dims cmake --build --preset macos-release

app="$build/bin/KaiwaLens.app"
plist="$app/Contents/Info.plist"
[[ -d "$app" ]] || { echo "no $app"; exit 1; }
version=$(/usr/libexec/PlistBuddy -c 'Print CFBundleShortVersionString' "$plist")

echo "=== check $app ($version)"
problems=0
# a <= b, as macOS versions
not_newer() { [[ "$(printf '%s\n%s\n' "$1" "$2" | sort -t. -k1,1n -k2,2n -k3,3n | head -1)" == "$1" ]]; }
machos=0
while IFS= read -r -d '' file; do
    file -b "$file" | grep -q 'Mach-O' || continue
    machos=$((machos + 1))
    have=" $(lipo -archs "$file") "
    for arch in "${archs[@]}"; do
        if [[ "$have" != *" $arch "* ]]; then
            echo "  missing $arch: $file (has:$have)"
            problems=$((problems + 1))
            continue
        fi
        minos=$(vtool -arch "$arch" -show-build "$file" 2>/dev/null | awk '/minos/ {print $2; exit}')
        if [[ -z "$minos" ]]; then
            # Older binaries say it in LC_VERSION_MIN_MACOSX instead.
            minos=$(otool -arch "$arch" -l "$file" | awk '/LC_VERSION_MIN_MACOSX/ {f=1} f && /version/ {print $2; exit}')
        fi
        if [[ -n "$minos" ]] && ! not_newer "$minos" "$minimum"; then
            echo "  needs macOS $minos ($arch): $file"
            problems=$((problems + 1))
        fi
    done
    if otool -L "$file" | tail -n +2 | grep -qE '/opt/homebrew|/usr/local'; then
        echo "  names Homebrew: $file"
        otool -L "$file" | grep -E '/opt/homebrew|/usr/local' | sed 's/^/    /'
        problems=$((problems + 1))
    fi
done < <(find "$app" -type f -print0)
echo "  $machos Mach-O files"
codesign --verify --deep --strict "$app" || problems=$((problems + 1))
if [[ -z "$(ls -A "$app/Contents/Resources/models/ppocr" 2>/dev/null)" ]]; then
    echo "  WARNING: no OCR models in the bundle: OCR will be off (see docs/BUILDING.md)"
fi
if ((problems > 0)); then
    echo "=== $problems problem(s): no disk image"
    exit 1
fi

echo "=== disk image"
stage="$build/dmg-stage"
dmg="$build/KaiwaLens-$version-macos.dmg"
rm -rf "$stage" "$dmg" "$dmg.sha256"
mkdir -p "$stage"
# ditto keeps the bundle exactly as signed (symlinks, attributes).
ditto "$app" "$stage/KaiwaLens.app"
ln -s /Applications "$stage/Applications"
# ULFO: LZFSE-compressed, read-only; every macOS this targets opens it.
hdiutil create -volname "KaiwaLens $version" -srcfolder "$stage" -format ULFO -ov "$dmg" >/dev/null
hdiutil verify "$dmg" >/dev/null
rm -rf "$stage"
(cd "$build" && shasum -a 256 "$(basename "$dmg")" >"$(basename "$dmg").sha256")
echo "  $dmg ($(du -h "$dmg" | cut -f1))"
cat "$dmg.sha256"
