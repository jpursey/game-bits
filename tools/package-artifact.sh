#!/usr/bin/env bash
# Copyright (c) 2026 John Pursey
#
# Use of this source code is governed by an MIT-style License that can be found
# in the LICENSE file or at https://opensource.org/licenses/MIT.

# Gathers a Game Bits page (a windowed program in a web build) into a folder a
# session publishes as a Claude artifact with the Artifact tool, and checks that
# it fits what an artifact allows.
#
# Usage:
#   tools/package-artifact.sh <dir>/<name>.html <out-dir>
#
# Copies <name>.html, <name>.js, <name>.wasm, and <name>.data (if the page
# packs assets, which its .js says) into <out-dir>, replacing any copies there,
# and prints how to publish them: the page as the artifact's file, and the
# others beside it, each with its media type. It fails, naming the file, if:
# - The page or its .js is over 16 MB, or its .wasm or .data over 15 MB, the
#   most the Artifact tool takes for a text and a binary file.
# - The page was built with threads (GB_WEB_THREADS), which an artifact can't
#   run, as it isn't cross-origin isolated.
#
# The Artifact tool publishes the page as index.html, inside a document
# skeleton of its own, with the other files beside it at their own names, so
# the page's relative addresses find them. Nothing is published here: whether
# an artifact is made, and shared, is its owner's call each time. <out-dir>
# must be in the session's working directory or scratchpad, where the Artifact
# tool reads files from.

set -euo pipefail

# The Artifact tool's limits, in bytes, taking its "16 MB" and "15 MB" as
# millions, the smaller reading. gb_pack_assets (in
# CMake/GameBitsTargetCommands.cmake) warns at the same 15 MB for a .data.
kMaxTextBytes=16000000
kMaxBinaryBytes=15000000

fail() {
  echo "$*" >&2
  exit 1
}

if [[ $# -ne 2 ]]; then
  fail "Usage: tools/package-artifact.sh <dir>/<name>.html <out-dir>"
fi
page="$1"
out_dir="$2"
if [[ "$page" != *.html || ! -f "$page" ]]; then
  fail "$page is not a built page (<name>.html)."
fi
dir="$(dirname "$page")"
name="$(basename "$page" .html)"
for ext in js wasm; do
  if [[ ! -f "$dir/$name.$ext" ]]; then
    fail "$dir/$name.$ext is missing: a page is built with its .js and .wasm."
  fi
done

# A build with threads starts its threads as workers, which a build without
# them never makes: Emscripten's .js says "new Worker" only then, in Debug and
# in Release.
if grep -q "new Worker" "$dir/$name.js"; then
  fail "$dir/$name.js is built with threads (GB_WEB_THREADS), which an" \
       "artifact can't run. Package a build without threads."
fi

# The media type each file is published with. The Artifact tool serves only
# the types it lists (by extension), and refuses application/octet-stream, so
# .data, which the page fetches as bytes whatever its type, is published as
# application/wasm, the one binary type it serves for a page's scripts.
media_type() {
  case "$1" in
    *.html) echo "text/html" ;;
    *.js) echo "text/javascript" ;;
    *) echo "application/wasm" ;;
  esac
}

files=("$name.html" "$name.js" "$name.wasm")

# A page that packs assets (gb_pack_assets) loads <name>.data, which its .js
# names in quotes ('' in Debug, "" in Release). A .data beside a page that
# doesn't is left from an older build.
if grep -qF -e "'$name.data'" -e "\"$name.data\"" "$dir/$name.js"; then
  if [[ ! -f "$dir/$name.data" ]]; then
    fail "$dir/$name.data is missing: $name.js loads it."
  fi
  files+=("$name.data")
fi

sizes=()
for file in "${files[@]}"; do
  bytes="$(stat -c %s "$dir/$file")"
  limit=$kMaxBinaryBytes
  if [[ "$file" == *.html || "$file" == *.js ]]; then
    limit=$kMaxTextBytes
  fi
  if (( bytes > limit )); then
    fail "$dir/$file is $bytes bytes, more than the $limit an artifact takes" \
         "for a file of its kind (16 MB for text, 15 MB for binary)."
  fi
  sizes+=("$bytes")
done

mkdir -p "$out_dir" || fail "Could not make $out_dir."
out_dir="$(realpath "$out_dir")"
if [[ "$out_dir" == "$(realpath "$dir")" ]]; then
  fail "$out_dir is the page's own folder: package it into another."
fi

# A .data from an older package of a page that no longer packs assets.
rm -f "$out_dir/$name.data"
for file in "${files[@]}"; do
  cp "$dir/$file" "$out_dir/$file" || fail "Could not copy $dir/$file."
done

echo "Packaged $name in $out_dir:"
for i in "${!files[@]}"; do
  printf '  %-28s %10s bytes  %s\n' "${files[$i]}" "${sizes[$i]}" \
         "$(media_type "${files[$i]}")"
done
echo
echo "To publish it, call the Artifact tool with file_path"
echo "\"$out_dir/$name.html\" and these files beside it:"
# Escapes a string for JSON's double quotes.
json_string() {
  local text="${1//\\/\\\\}"
  echo "${text//\"/\\\"}"
}

separator="{"
for file in "${files[@]:1}"; do
  printf '%s\n  "%s": {"from": "%s", "contentType": "%s"}' "$separator" \
         "$(json_string "$file")" "$(json_string "$out_dir/$file")" \
         "$(media_type "$file")"
  separator=","
done
printf '\n}\n'
