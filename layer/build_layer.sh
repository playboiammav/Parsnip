#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Ammar Ashraf (playboiammav)
# Reproducible build script for libVkLayer_mali_compat.so (BC1-BC7 GPU decode + VK_EXT_multi_draw)
# Produces a pure-C11 Android ARM64 Vulkan layer with ONLY liblog.so, libdl.so, libc.so NEEDED.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
cd "${SCRIPT_DIR}"

echo "=== 1. Compile & optimize BC1-BC7 GLSL 450 compute shaders ==="
cd bcn_shaders
for name in bc1 bc2 bc3 bc4 bc5 bc6h bc7; do
    glslangValidator -V --target-env vulkan1.1 "${name}_decode.comp" -o "${name}_decode.raw.spv"
    spirv-opt -Os "${name}_decode.raw.spv" -o "${name}_decode.spv"
done

python3 - <<'PY'
import struct
for name in ("bc1", "bc2", "bc3", "bc4", "bc5", "bc6h", "bc7"):
    data = open(f"{name}_decode.spv", "rb").read()
    words = struct.unpack(f"<{len(data)//4}I", data)
    with open(f"{name}_decode_spv.h", "w") as out:
        out.write("#pragma once\n#include <stdint.h>\n")
        out.write(f"static const uint32_t g_{name}_decode_spv[{len(words)}] = {{\n")
        for i in range(0, len(words), 8):
            out.write("    " + ", ".join(f"0x{w:08x}U" for w in words[i:i+8]) + ",\n")
        out.write("};\n")
PY
rm -f *.raw.spv *.spv
cd "${SCRIPT_DIR}"

echo "=== 2. Compile & link libVkLayer_mali_compat.so (zero Termux deps / zero RPATH) ==="
clang -target aarch64-linux-android34 -std=c11 -O2 -fPIC \
    -Wall -Wextra -Wno-unused-parameter -DVK_USE_PLATFORM_ANDROID_KHR \
    -I"${PREFIX:-/usr}/include" \
    -c mali_compat_layer.c -o mali_compat_layer.o

python3 - <<'PY'
import shlex, subprocess
res = subprocess.run([
    "clang", "-target", "aarch64-linux-android34", "-shared",
    "-Wl,-soname,libVkLayer_mali_compat.so",
    "mali_compat_layer.o", "-o", "libVkLayer_mali_compat.so",
    "-llog", "-ldl", "-###"
], capture_output=True, text=True)
ld_argv = shlex.split([l for l in res.stderr.splitlines() if "ld.lld" in l][0])
clean_ld, i = [], 0
while i < len(ld_argv):
    if ld_argv[i].startswith("-rpath"):
        i += 2 if ld_argv[i] == "-rpath" else 1
        continue
    clean_ld.append(ld_argv[i]); i += 1
subprocess.check_call(clean_ld)
PY

rm -f mali_compat_layer.o
llvm-strip --strip-unneeded libVkLayer_mali_compat.so
readelf -d libVkLayer_mali_compat.so | grep -E "NEEDED|SONAME|RUNPATH|RPATH"
echo "Done: ${SCRIPT_DIR}/libVkLayer_mali_compat.so"
