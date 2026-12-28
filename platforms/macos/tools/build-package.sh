#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail

project=$(cd "$(dirname "$0")/.." && pwd)
sdk=$1
scheme=$2
output=$3
version=$(tr -d '\r\n' < "$project/../../version.txt")
app="$output/payload/Wanxiang.app"
bin="$app/Contents/MacOS"
frameworks="$app/Contents/Frameworks"
resources="$app/Contents/Resources"
macos_sdk=$(xcrun --sdk macosx --show-sdk-path)
minimum=$(/usr/libexec/PlistBuddy -c 'Print LSMinimumSystemVersion' "$project/resources/Info.plist")

python3 "$project/tools/stage-resources.py" "$project" "$sdk" "$scheme" "$app" "$version"
mkdir -p "$bin" "$frameworks/rime-plugins" "$output/dist" "$output/Wanxiang.iconset" "$output/scripts"
install -m 755 "$sdk/dist/lib/librime.1.dylib" "$frameworks/librime.1.dylib"
for plugin in lua octagram predict; do
  copy="$frameworks/rime-plugins/librime-$plugin.dylib"
  install -m 755 "$sdk/dist/lib/rime-plugins/librime-$plugin.dylib" "$copy"
  codesign --force --sign - "$copy"
done
codesign --force --sign - "$frameworks/librime.1.dylib"

brand="$project/../../shared/brand/wanxiang.svg"
for size in 16 32 128 256 512; do
  rsvg-convert -w "$size" -h "$size" "$brand" > "$output/Wanxiang.iconset/icon_${size}x${size}.png"
  rsvg-convert -w "$((size * 2))" -h "$((size * 2))" "$brand" > "$output/Wanxiang.iconset/icon_${size}x${size}@2x.png"
done
iconutil -c icns "$output/Wanxiang.iconset" -o "$resources/Wanxiang.icns"
rsvg-convert -w 64 -h 64 "$brand" > "$resources/SettingsBrand.png"
for icon in palette sliders keyboard layers folder info chevron-down chevron-right; do
  rsvg-convert -w 32 -h 32 "$project/../windows/resource/settings-icons/$icon.svg" > "$resources/Settings-$icon.png"
done
rsvg-convert -f pdf -w 16 -h 16 "$brand" > "$resources/wanxiang.pdf"

for arch in arm64 x86_64; do
  native=()
  for source in "$project"/../../shared/desktop/{resources,schedule,webdav,model_download}.cpp "$project"/sources/Credentials.mm; do
    object="$output/$(basename "$source")-$arch.o"
    flags=(-DYAML_CPP_STATIC_DEFINE)
    [[ "$source" != *.mm ]] || flags+=(-fobjc-arc)
    xcrun --sdk macosx clang++ -std=c++17 -O2 -isysroot "$macos_sdk" -target "$arch-apple-macos$minimum" \
      -I"$project/../../shared/desktop" -I"$project/../windows/include" -I"$macos_sdk/usr/include/libxml2" \
      -I"$sdk/include" "${flags[@]}" -c "$source" -o "$object"
    native+=("$object")
  done
  xcrun --sdk macosx swiftc -swift-version 5 -parse-as-library -enable-bare-slash-regex \
    -O -whole-module-optimization -module-name Wanxiang -sdk "$macos_sdk" -target "$arch-apple-macos$minimum" \
    -import-objc-header "$project/sources/WanxiangRime.h" -I "$sdk/dist/include" -I "$sdk/include" \
    -F "$macos_sdk/System/Library/Frameworks" -L "$frameworks" -lrime.1 \
    -framework AppKit -framework InputMethodKit -framework Carbon -framework SwiftUI -framework UserNotifications \
    -Xlinker -rpath -Xlinker @executable_path/../Frameworks \
    "${native[@]}" "$sdk/lib/libyaml-cpp.a" -lc++ -lcurl -lxml2 -framework Security \
    "$project"/sources/*.swift -o "$output/Wanxiang-$arch"
done
lipo -create "$output/Wanxiang-arm64" "$output/Wanxiang-x86_64" -output "$bin/Wanxiang"
codesign --force --sign - "$app"
codesign --verify --deep --strict "$app"

install -m 755 "$project/package/postinstall" "$output/scripts/postinstall"
pkgbuild --root "$output/payload" \
  --component-plist "$project/package/component.plist" \
  --identifier org.wanxiang.inputmethod.Wanxiang \
  --version "$version" --install-location '/Library/Input Methods' \
  --scripts "$output/scripts" "$output/Wanxiang-component.pkg"
sed -e "s/@VERSION@/$version/g" -e "s/@MINIMUM@/$minimum/g" "$project/package/Distribution" > "$output/Distribution.xml"
pkg="wanxiang-ime-macos-$version-universal.pkg"
productbuild --distribution "$output/Distribution.xml" --package-path "$output" "$output/dist/$pkg"
cp "$resources/evo-receipt.json" "$resources/wanxiang-scheme-manifest.json" "$output/dist/"
(cd "$output/dist" && shasum -a 256 "$pkg" > SHA256SUMS.txt)
