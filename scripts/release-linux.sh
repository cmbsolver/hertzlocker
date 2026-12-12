#!/usr/bin/env bash
set -euo pipefail

repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
build_dir="${BUILD_DIR:-$repo_root/build/release-linux}"
app_dir="$build_dir/AppDir"

cmake -S "$repo_root" -B "$build_dir" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF -DCMAKE_INSTALL_PREFIX=/usr
cmake --build "$build_dir" --parallel
DESTDIR="$app_dir" cmake --install "$build_dir" --prefix /usr

if ! command -v linuxdeployqt >/dev/null 2>&1; then
    printf '%s\n' 'linuxdeployqt is required to bundle Qt and create the Linux AppImage.' >&2
    exit 1
fi

cd "$build_dir"
linuxdeployqt "$app_dir/usr/bin/hertzlocker" -appimage