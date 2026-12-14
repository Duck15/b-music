#!/bin/sh
set -eu
binary=$(realpath "$1")
output=$(realpath -m "$2")
tool=$3
root=$(cd "$(dirname "$0")/../.." && pwd)
appdir=$(mktemp -d)/b-music.AppDir
mkdir -p "$appdir/usr/bin"
cp "$binary" "$appdir/usr/bin/b-music"
chmod 755 "$appdir/usr/bin/b-music"
cp "$root/assets/images/logo.svg" "$appdir/b-music.svg"
cp "$root/assets/b-music.desktop" "$appdir/b-music.desktop"
ln -s usr/bin/b-music "$appdir/AppRun"
ARCH=${ARCH:-x86_64} APPIMAGE_EXTRACT_AND_RUN=1 "$tool" --no-appstream "$appdir" "$output"
rm -rf "$(dirname "$appdir")"
