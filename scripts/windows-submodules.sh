#!/usr/bin/env bash
# Initialize the pinned Windows build and test inputs, including nested ENet
# and the pinned prebuilt FFmpeg 8.1 encoder-only archive.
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

# Fetch, integrity-check, and extract the pinned Windows x64 FFmpeg 8.1 payload.
ffmpeg_tag="v2026.1207.15500"
ffmpeg_asset="Windows-AMD64-ffmpeg-encode.tar.gz"
ffmpeg_url="https://github.com/LizardByte/build-deps/releases/download/${ffmpeg_tag}/${ffmpeg_asset}"
ffmpeg_sha256="7f567ae3a8c380d0af0bb9a9d3c5ad2ec207452b8cd12a25c002e2d0bc9524d5"
ffmpeg_root="third-party/ffmpeg-prebuilt"
ffmpeg_dir="${ffmpeg_root}/Windows-AMD64"
ffmpeg_archive="${ffmpeg_root}/${ffmpeg_tag}-${ffmpeg_asset}"
ffmpeg_stamp="${ffmpeg_dir}/.source-sha256"

need_extract=1
if [[ -f "$ffmpeg_stamp" && "$(cat "$ffmpeg_stamp")" == "$ffmpeg_sha256" ]] && \
   [[ -f "${ffmpeg_dir}/include/libavcodec/avcodec.h" ]] && \
   sha256sum --check --strict --status scripts/windows-libraries.sha256; then
  need_extract=0
fi

if [[ $need_extract -eq 1 ]]; then
  mkdir -p "$ffmpeg_root"
  if [[ ! -f "$ffmpeg_archive" ]] || ! printf '%s  %s\n' "$ffmpeg_sha256" "$ffmpeg_archive" | sha256sum --check --strict --status -; then
    tmp_archive="${ffmpeg_archive}.tmp.$$"
    rm -f "$tmp_archive"
    echo "Downloading ${ffmpeg_asset} (${ffmpeg_tag})..."
    if ! curl -fSL --retry 3 --retry-delay 2 --connect-timeout 30 -o "$tmp_archive" "$ffmpeg_url"; then
      rm -f "$tmp_archive"
      echo "Failed to download ${ffmpeg_url}" >&2
      exit 1
    fi
    if ! printf '%s  %s\n' "$ffmpeg_sha256" "$tmp_archive" | sha256sum --check --strict -; then
      rm -f "$tmp_archive"
      echo "SHA-256 verification failed for ${ffmpeg_asset}" >&2
      exit 1
    fi
    mv -f "$tmp_archive" "$ffmpeg_archive"
  fi

  # Verify the cached archive before extraction.
  printf '%s  %s\n' "$ffmpeg_sha256" "$ffmpeg_archive" | sha256sum --check --strict -

  tmp_dir="${ffmpeg_root}/.Windows-AMD64.tmp.$$"
  rm -rf "$tmp_dir"
  mkdir -p "$tmp_dir"
  if ! tar -xzf "$ffmpeg_archive" --strip-components=1 -C "$tmp_dir"; then
    rm -rf "$tmp_dir"
    echo "Failed to extract ${ffmpeg_archive}" >&2
    exit 1
  fi
  printf '%s\n' "$ffmpeg_sha256" > "${tmp_dir}/.source-sha256"
  rm -rf "$ffmpeg_dir"
  mv "$tmp_dir" "$ffmpeg_dir"
fi

# Verify every extracted Windows x64 static library independently of Git and archive extraction.
sha256sum --check --strict scripts/windows-libraries.sha256
