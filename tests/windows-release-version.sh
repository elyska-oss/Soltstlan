#!/usr/bin/env bash
set -euo pipefail
for tag in v0.1.0 v0.1.0-alpha.1 v1.0.2-beta.20 v1.0.2-rc.3 v65535.2.0; do
  [[ "$(bash scripts/windows-release-version.sh "$tag")" == "${tag#v}" ]]
done
for tag in '' 1.2.3 v1.2 v01.2.3 v0.1.0-dev v1.0.0-rc.01 v1.0.0+build \
  v1.0.0-vda-test v1.65536.0 v1.0.65536 v999999.0.0 'v1.0.0/other' $'v1.0.0\nX=1'; do
  if bash scripts/windows-release-version.sh "$tag" 2>/dev/null; then
    echo "Accepted invalid tag: $tag" >&2
    exit 1
  fi
done
