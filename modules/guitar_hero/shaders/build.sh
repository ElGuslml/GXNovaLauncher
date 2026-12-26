#!/bin/sh
# Compiles the previews' shaders to preview_shaders.inc (SPIR-V, which the launcher's POSIX build includes, so that it
# needs no shader compiler). Run it after a change to them; it needs glslc and spirv-opt.
set -e
cd "$(dirname "$0")"
out=preview_shaders.inc
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
echo "// Made by build.sh from the shaders in this folder." > "$out"
add() {  # name, source, options
  name=$1; source=$2; shift 2
  glslc --target-env=vulkan1.0 -O "$@" "$source" -mfmt=num -o "$work/words"
  { echo "constexpr uint32_t $name[] = {"; cat "$work/words"; echo "};"; } >> "$out"
}
add kCharacterVertex character.vert
add kCharacterFragment character.frag
add kHighwayVertex highway.vert
for shade in 0 1 2 3 4 5; do add "kHighwayFragment$shade" highway.frag "-DSHADE=$shade"; done
