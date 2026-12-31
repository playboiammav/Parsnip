#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Ammar Ashraf (playboiammav)
# Reproducible build script for Universal r3 PanVK Mali-Kbase (v6/v7/v9 + Disk Shader Cache + built-in BC1-BC7)
set -euo pipefail

MESA_DIR="${1:-./mesa}"
BUILD_DIR="${2:-./build_panvk_android}"
ANDROID_HEADERS="${3:-./android_headers}"
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
ROOT_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"

echo "=== 1. Apply Universal r3 Mesa 27 patch (if not already applied) ==="
if [ ! -f "${MESA_DIR}/src/panfrost/lib/kmod/kbase_kmod.c" ]; then
    git -C "${MESA_DIR}" apply "${SCRIPT_DIR}/mesa_panvk_kbase_universal_r3.patch"
fi

echo "=== 2. Configure Mesa 27 Universal PanVK Android HAL (v6/v7/v9 + Disk Shader Cache) ==="
meson setup "${BUILD_DIR}" "${MESA_DIR}" \
    -Dvulkan-drivers=panfrost \
    -Dgallium-drivers= \
    -Dplatforms=android \
    -Dandroid-stub=true \
    -Dplatform-sdk-version=34 \
    -Dpanfrost-rust=false \
    -Dglx=disabled -Degl=disabled -Dgles1=disabled -Dgles2=disabled \
    -Dllvm=enabled -Dshared-llvm=enabled \
    -Dshader-cache=enabled -Dzstd=disabled \
    -Dbuildtype=release \
    -Dc_args="-target aarch64-linux-android34 -I${ANDROID_HEADERS}" \
    -Dcpp_args="-target aarch64-linux-android34 -I${ANDROID_HEADERS}"

echo "=== 3. Build libpanvk_v6.a, libpanvk_v7.a, libpanvk_v9.a, and libvulkan_panfrost.so ==="
ninja -C "${BUILD_DIR}" -j"$(nproc)" \
    src/panfrost/vulkan/libpanvk_v6.a \
    src/panfrost/vulkan/libpanvk_v7.a \
    src/panfrost/vulkan/libpanvk_v9.a \
    src/panfrost/vulkan/libvulkan_panfrost.so

echo "=== 4. Compile standalone shims + built-in BC1-BC7 engine & relink without Termux deps/RPATH ==="
clang -target aarch64-linux-android34 -std=c11 -O2 -fPIC -fvisibility=hidden \
    -I"${PREFIX:-/usr}/include" -I"${PREFIX:-/usr}/include/libdrm" \
    -c "${SCRIPT_DIR}/kbase_standalone_shims.c" -o "${BUILD_DIR}/kbase_standalone_shims.o"

clang -target aarch64-linux-android34 -std=c11 -O2 -fPIC -fvisibility=hidden \
    -I"${MESA_DIR}/include/android_stub" -I"${ANDROID_HEADERS}" \
    -I"${PREFIX:-/usr}/include" -I"${ROOT_DIR}/layer" \
    -c "${SCRIPT_DIR}/panvk_bcn_builtin.c" -o "${BUILD_DIR}/panvk_bcn_builtin.o"

python3 - "${BUILD_DIR}" "${BUILD_DIR}/kbase_standalone_shims.o" "${BUILD_DIR}/panvk_bcn_builtin.o" "${BUILD_DIR}/vulkan.panvk_kbase.so" <<'PY'
import os, re, shlex, subprocess, sys
build_dir, shim_o, bcn_o, out_so = sys.argv[1:5]
text = open(os.path.join(build_dir, "build.ninja")).read()
m = re.search(r"^build src/panfrost/vulkan/libvulkan_panfrost\.so: cpp_LINKER (.*?) \| .*?\n(.*?)(?:\n\n|\Z)", text, re.M | re.S)
objs = shlex.split(m.group(1))
raw_args = shlex.split(re.search(r"^ LINK_ARGS = (.*)$", m.group(2), re.M).group(1).replace("$ ", " ").replace("$$", "$"))
filtered = []
for a in raw_args:
    if any(x in a for x in ("libdrm.so", "libSPIRV-Tools", "libzstd.so")) or a.startswith("-Wl,-rpath"):
        continue
    if "libz.so" in a:
        filtered.append("/system/lib64/libz.so")
        continue
    if a.startswith("-Wl,-soname,"):
        filtered.append("-Wl,-soname,vulkan.panvk_kbase.so")
        continue
    filtered.append(a)
idx = filtered.index("-Wl,--end-group")
filtered.insert(idx, bcn_o)
filtered.insert(idx, shim_o)
res = subprocess.run(["clang", "-target", "aarch64-linux-android34", "-o", out_so] + objs + filtered + ["-###"],
                     cwd=build_dir, capture_output=True, text=True)
ld_argv = shlex.split([l for l in res.stderr.splitlines() if "ld.lld" in l][0])
clean_ld, i = [], 0
while i < len(ld_argv):
    if ld_argv[i].startswith("-rpath"):
        i += 2 if ld_argv[i] == "-rpath" else 1
        continue
    clean_ld.append(ld_argv[i]); i += 1
subprocess.check_call(clean_ld, cwd=build_dir)
PY

llvm-strip --strip-unneeded "${BUILD_DIR}/vulkan.panvk_kbase.so"
readelf -d "${BUILD_DIR}/vulkan.panvk_kbase.so" | grep -E "NEEDED|SONAME|RUNPATH|RPATH"
echo "Done: ${BUILD_DIR}/vulkan.panvk_kbase.so"
