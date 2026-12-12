#!/usr/bin/env bash
set -euo pipefail

repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
build_dir="${BUILD_DIR:-$repo_root/build/release-macos}"
stage_dir="$build_dir/stage"
app_bundle="$stage_dir/hertzlocker.app"

cmake -S "$repo_root" -B "$build_dir" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF -DCMAKE_INSTALL_PREFIX=/
cmake --build "$build_dir" --parallel
DESTDIR="$stage_dir" cmake --install "$build_dir" --prefix /

if ! command -v macdeployqt >/dev/null 2>&1; then
    printf '%s\n' 'macdeployqt from the matching Qt installation is required to bundle Qt.' >&2
    exit 1
fi

macdeployqt "$app_bundle" -always-overwrite
ditto -c -k --sequesterRsrc --keepParent "$app_bundle" "$repo_root/hertzlocker-macos.zip"