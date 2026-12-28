#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail

cd "$1"
version=$(tr -d '\r\n' < "$GITHUB_WORKSPACE/version.txt")
pkg="wanxiang-ime-macos-$version-universal.pkg"
shasum -a 256 -c SHA256SUMS.txt
expanded=$(mktemp -d "$RUNNER_TEMP/macos-payload.XXXXXX")
pkgutil --expand-full "$pkg" "$expanded/expanded"
app="$expanded/expanded/Wanxiang-component.pkg/Payload/Wanxiang.app"
test -x "$app/Contents/MacOS/Wanxiang"
test ! -d "$expanded/expanded/Wanxiang-component.pkg/Payload/Squirrel.app"
grep -q 'install-location="/Library/Input Methods"' "$expanded/expanded/Wanxiang-component.pkg/PackageInfo"
codesign --verify --deep --strict "$app"
info="$app/Contents/Info.plist"
test "$(/usr/libexec/PlistBuddy -c 'Print CFBundleIdentifier' "$info")" = org.wanxiang.inputmethod.Wanxiang
test "$(/usr/libexec/PlistBuddy -c 'Print CFBundleShortVersionString' "$info")" = "$version"
test "$(/usr/libexec/PlistBuddy -c 'Print TISInputSourceID' "$info")" = org.wanxiang.inputmethod.Wanxiang
test "$(/usr/libexec/PlistBuddy -c 'Print InputMethodConnectionName' "$info")" = Wanxiang_Connection
for file in "$app/Contents/MacOS/Wanxiang" "$app"/Contents/Frameworks/*.dylib "$app"/Contents/Frameworks/rime-plugins/*.dylib; do
  lipo "$file" -verify_arch arm64 x86_64
  otool -L "$file" | awk '/^[[:space:]]/ { print $1 }' | while IFS= read -r dependency; do
    case "$dependency" in
      /usr/lib/*|/System/Library/*|@rpath/librime.1.dylib|@rpath/librime-*.dylib|@rpath/libswift*.dylib) ;;
      *) echo "Unbundled dependency $dependency in $file" >&2; exit 1 ;;
    esac
  done
done

# Run Installer only on the hosted runner. The smoke command uses a fresh temporary data folder.
sudo -n installer -pkg "$pkg" -target /
pkgutil --pkg-info org.wanxiang.inputmethod.Wanxiang
installed='/Library/Input Methods/Wanxiang.app'
codesign --verify --deep --strict "$installed"
"$installed/Contents/MacOS/Wanxiang" --verify-install
