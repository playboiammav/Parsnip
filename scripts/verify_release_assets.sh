#!/usr/bin/env bash
# Automated Release Asset Verifier for Parsnip
# Copyright (c) 2027 Ammar Ashraf — MIT License
set -euo pipefail

VER="${1:-v0.1.0-alpha.4}"
REPO_ROOT="$(cd "$(dirname "$0")/.." && pwd)"
REL="$REPO_ROOT/release"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

fail() { echo "[FAIL] $*" >&2; exit 1; }
pass() { echo "[PASS] $*"; }

echo "=== Parsnip Release Asset Verifier ($VER) ==="

# 1. All 6 assets exist & SHA256SUMS.txt passes
EXPECTED_FILES=(
  "Parsnip_Universal_${VER}.zip"
  "Parsnip_Universal_${VER}_ARMSX2.zip"
  "Parsnip_Termux_${VER}.tar.gz"
  "Parsnip_Magisk_SystemWide_${VER}.zip"
  "libVkLayer_mali_compat.so"
  "SHA256SUMS.txt"
)
for f in "${EXPECTED_FILES[@]}"; do
  [ -f "$REL/$f" ] || fail "Missing release asset: $REL/$f"
done
(cd "$REL" && sha256sum -c SHA256SUMS.txt) || fail "SHA256SUMS.txt verification failed"
pass "All 6 assets present and SHA256SUMS.txt verified"

# Helper to verify ELF binary hygiene
verify_so() {
  local so="$1"
  local kind="$2" # driver | layer
  local hdr
  hdr="$(readelf -h "$so")"
  echo "$hdr" | grep -q "AArch64" || fail "$so is not AArch64"

  # PT_LOAD 16 KiB alignment
  while read -r line; do
    local align
    align="$(echo "$line" | awk '{print $NF}')"
    [ "$align" = "0x4000" ] || fail "$so PT_LOAD align=$align (expected 0x4000)"
  done < <(readelf -lW "$so" | grep "LOAD")

  # 0 @LIBC_R symbols
  local libcr
  libcr="$(readelf -Ws "$so" | grep -c '@LIBC_R' || true)"
  [ "$libcr" -eq 0 ] || fail "$so has $libcr @LIBC_R symbols"

  # Empty RUNPATH
  local rp
  rp="$(readelf -d "$so" | grep -E 'RUNPATH|RPATH' || true)"
  if [ -n "$rp" ]; then
    echo "$rp" | grep -q '\[\]' || fail "$so has non-empty RUNPATH: $rp"
  fi

  # Provenance note (use grep -aFq to avoid SIGPIPE under pipefail)
  grep -aFq "${VER} | Copyright (c) 2027 Ammar Ashraf" "$so" \
    || fail "$so missing .note.parsnip provenance for $VER"

  if [ "$kind" = "driver" ]; then
    local syms
    syms="$(nm -D "$so")"
    echo "$syms" | grep -q "vk_icdGetInstanceProcAddr" || fail "$so missing vk_icdGetInstanceProcAddr"
    echo "$syms" | grep -q " HMI$" || fail "$so missing Android HAL HMI symbol"
  fi
  pass "ELF verified ($kind): $(basename "$so") [AArch64, 16KiB, 0 LIBC_R, empty RUNPATH, $VER provenance]"
}

# 2. Verify standalone layer
verify_so "$REL/libVkLayer_mali_compat.so" layer

# 3. Verify Adrenotools zips (Universal + ARMSX2)
for zname in "Parsnip_Universal_${VER}.zip" "Parsnip_Universal_${VER}_ARMSX2.zip"; do
  zdir="$TMP/$zname"
  mkdir -p "$zdir"
  python3 -c "import zipfile,sys; zipfile.ZipFile(sys.argv[1]).extractall(sys.argv[2])" "$REL/$zname" "$zdir"
  [ -f "$zdir/meta.json" ] || fail "$zname missing meta.json"
  [ -f "$zdir/vulkan.panvk_kbase.so" ] || fail "$zname missing vulkan.panvk_kbase.so"
  python3 - "$zdir/meta.json" "$VER" <<'PY'
import json, sys
m = json.load(open(sys.argv[1]))
ver = sys.argv[2]
assert "/" not in m.get("name", ""), f"meta.json name contains slash: {m.get('name')}"
assert ver in m.get("name", "") and ver in m.get("driverVersion", ""), f"meta.json version mismatch: {m}"
assert m.get("libraryName") == "vulkan.panvk_kbase.so", f"bad libraryName: {m}"
assert m.get("author") == "Ammar Ashraf", f"bad author: {m}"
PY
  verify_so "$zdir/vulkan.panvk_kbase.so" driver
  pass "Adrenotools package verified: $zname"
done

# 4. Verify Termux tarball
tdir="$TMP/termux"
mkdir -p "$tdir"
tar -xzf "$REL/Parsnip_Termux_${VER}.tar.gz" -C "$tdir"
[ -f "$tdir/vulkan.panvk_kbase.so" ] || fail "Termux tarball missing vulkan.panvk_kbase.so"
[ -f "$tdir/parsnip_icd.json" ] || fail "Termux tarball missing parsnip_icd.json"
[ -f "$tdir/parsnip-probe" ] || fail "Termux tarball missing parsnip-probe"
verify_so "$tdir/vulkan.panvk_kbase.so" driver
grep -aFq "${VER} | Copyright (c) 2027 Ammar Ashraf" "$tdir/parsnip-probe" \
  || fail "parsnip-probe missing $VER provenance"
pass "Termux package verified: Parsnip_Termux_${VER}.tar.gz"

# 5. Verify Magisk / KernelSU module zip
mdir="$TMP/magisk"
mkdir -p "$mdir"
python3 -c "import zipfile,sys; zipfile.ZipFile(sys.argv[1]).extractall(sys.argv[2])" "$REL/Parsnip_Magisk_SystemWide_${VER}.zip" "$mdir"
MAGISK_REQUIRED=(
  "module.prop"
  "META-INF/com/google/android/update-binary"
  "META-INF/com/google/android/updater-script"
  "customize.sh"
  "post-fs-data.sh"
  "service.sh"
  "uninstall.sh"
  "vulkan.panvk_kbase.so"
)
for mf in "${MAGISK_REQUIRED[@]}"; do
  [ -f "$mdir/$mf" ] || fail "Magisk zip missing required file: $mf"
done
grep -q "^version=${VER}$" "$mdir/module.prop" || fail "Magisk module.prop version does not match $VER"
grep -q "^#MAGISK$" "$mdir/META-INF/com/google/android/updater-script" || fail "Magisk updater-script missing #MAGISK"
for shf in "META-INF/com/google/android/update-binary" "customize.sh" "post-fs-data.sh" "service.sh" "uninstall.sh"; do
  sh -n "$mdir/$shf" || fail "Shell syntax error in Magisk script: $shf"
done
verify_so "$mdir/vulkan.panvk_kbase.so" driver
pass "Magisk / KernelSU module verified: Parsnip_Magisk_SystemWide_${VER}.zip"

# 6. Verify README.md has 0 stale alpha.1/alpha.2/alpha.3 asset filenames
if grep -qE "Parsnip_[A-Za-z0-9_]+_v0\.1\.0-alpha\.[123]\.(zip|tar\.gz)" "$REPO_ROOT/README.md"; then
  fail "README.md still contains stale alpha.1/alpha.2/alpha.3 asset filenames!"
fi
grep -q "Parsnip_Universal_${VER}.zip" "$REPO_ROOT/README.md" || fail "README.md missing Parsnip_Universal_${VER}.zip"
grep -q "Parsnip_Magisk_SystemWide_${VER}.zip" "$REPO_ROOT/README.md" || fail "README.md missing Parsnip_Magisk_SystemWide_${VER}.zip"
pass "README.md synchronized to $VER (0 stale asset filenames)"

echo "=== ALL RELEASE ASSET CHECKS PASSED (100%) ==="
