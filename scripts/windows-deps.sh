#!/usr/bin/env bash
# Run in an updated MSYS2 UCRT64 shell on the build machine.
set -euo pipefail
if [[ ${MSYSTEM:-} != UCRT64 ]]; then
  echo 'Open the MSYS2 UCRT64 shell first.' >&2
  exit 1
fi
packages=(
  git
  mingw-w64-ucrt-x86_64-{gcc,libatomic,cmake,ninja,pkgconf,cppwinrt}
  mingw-w64-ucrt-x86_64-{curl-winssl,MinHook,miniupnpc,libvpl}
  mingw-w64-ucrt-x86_64-{nlohmann-json,nsis,openssl,opus,zlib}
)
pacman -S --needed "$@" "${packages[@]}"
