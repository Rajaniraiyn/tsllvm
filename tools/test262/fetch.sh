#!/usr/bin/env bash
# Download test262 at the pinned revision into third_party/test262 (idempotent).
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
rev=$(cat "$root/tools/test262/REVISION")
dest="$root/third_party/test262"
if [[ -f "$dest/.revision" && "$(cat "$dest/.revision")" == "$rev" ]]; then
  exit 0
fi
rm -rf "$dest" && mkdir -p "$dest"
curl -fsSL "https://codeload.github.com/tc39/test262/tar.gz/$rev" \
  | tar -xz -C "$dest" --strip-components=1 --wildcards '*/test/*' '*/harness/*'
echo "$rev" > "$dest/.revision"
