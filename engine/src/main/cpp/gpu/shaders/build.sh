#!/bin/sh
# Regenerates gpu/pointwise_spv.inc (SPIR-V as a C initializer) from pointwise.comp with the NDK's glslc.
# Usage: gpu/shaders/build.sh [path-to-glslc]
set -e
here="$(cd "$(dirname "$0")" && pwd)"
glslc="${1:-$(ls "$ANDROID_NDK_HOME"/shader-tools/*/glslc 2>/dev/null | head -1)}"
[ -x "$glslc" ] || glslc="$(ls "$HOME"/Library/Android/sdk/ndk/*/shader-tools/*/glslc 2>/dev/null | tail -1)"
"$glslc" -O --target-env=vulkan1.0 -mfmt=c "$here/pointwise.comp" -o "$here/../pointwise_spv.inc"
echo "wrote $here/../pointwise_spv.inc"
