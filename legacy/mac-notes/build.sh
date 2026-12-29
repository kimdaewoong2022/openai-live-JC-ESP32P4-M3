#!/bin/sh
set -eu
cd "$(dirname "$0")"
dir="$PWD/.build"
app="$PWD/../대화 수신기.app"
mkdir -p "$dir/LiveNotes.iconset" "$dir/modules"
export TMPDIR="$dir"
xcrun swiftc -O -swift-version 5 -target arm64-apple-macosx14.0 -module-cache-path "$dir/modules" \
    App.swift Receiver.swift NotesView.swift -o "$dir/LiveNotes"
xcrun swiftc -swift-version 5 -module-cache-path "$dir/modules" Icon.swift -o "$dir/MakeIcon"
"$dir/MakeIcon" "$dir/LiveNotes.iconset"
iconutil -c icns -o "$dir/LiveNotes.icns" "$dir/LiveNotes.iconset"
plutil -lint Info.plist
mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources"
cp Info.plist "$app/Contents/Info.plist"
cp "$dir/LiveNotes.icns" "$app/Contents/Resources/LiveNotes.icns"
mv -f "$dir/LiveNotes" "$app/Contents/MacOS/LiveNotes"
codesign --force --sign - --timestamp=none "$app"
codesign --verify --strict "$app"
"$app/Contents/MacOS/LiveNotes" --self-test
printf 'Built and verified %s\n' "$app"
