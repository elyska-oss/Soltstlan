#!/usr/bin/env bash
# Initialize the pinned Windows build and test inputs, including nested ENet.
set -euo pipefail
cd "$(git rev-parse --show-toplevel)"
modules=(
  third-party/build-deps third-party/googletest third-party/libdisplaydevice
  third-party/moonlight-common-c third-party/nanors third-party/nv-codec-headers
  third-party/nvapi-open-source-sdk third-party/Simple-Web-Server
  third-party/tray
)
if [[ $# -eq 1 && $1 == --with-vigem ]]; then
  modules+=(third-party/ViGEmClient)
elif [[ $# -ne 0 ]]; then
  echo "Usage: bash scripts/windows-submodules.sh [--with-vigem]" >&2
  exit 2
fi
git submodule update --init --recursive --jobs 4 -- "${modules[@]}"
status=$(git submodule status --recursive -- "${modules[@]}")
printf '%s\n' "$status"
if grep -q '^[-+U]' <<< "$status"; then
  echo "A required submodule is missing or differs from its recorded commit." >&2
  exit 1
fi
# Verify the Windows x64 binary payload independently of the Git transport.
sha256sum --check --strict scripts/windows-libraries.sha256
