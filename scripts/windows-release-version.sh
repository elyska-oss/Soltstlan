#!/usr/bin/env bash
# Accept a new stable, alpha, beta or release candidate tag for Windows.
set -euo pipefail
number='(0|[1-9][0-9]{0,4})'
pattern="^v$number[.]$number[.]$number(-(alpha|beta|rc)[.]([1-9][0-9]{0,4}))?$"
if [[ $# -ne 1 || ! $1 =~ $pattern ]]; then
  echo 'Expected a tag such as v0.1.0 or v0.1.0-rc.1' >&2
  exit 1
fi
# Each numeric FILEVERSION component must fit an unsigned Windows WORD.
if (( BASH_REMATCH[1] > 65535 || BASH_REMATCH[2] > 65535 || BASH_REMATCH[3] > 65535 )); then
  echo 'Windows version components cannot exceed 65535' >&2
  exit 1
fi
printf '%s\n' "${1#v}"
