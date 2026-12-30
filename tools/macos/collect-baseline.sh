#!/usr/bin/env bash
# collect-baseline.sh - macOS RUN-000 read-only baseline collector
# Usage: bash collect-baseline.sh [RUN_ID] [OUT_ROOT] [PATH_TO_METAL_PROBE]
# Safe defaults: never loads kexts, never changes nvram/EFI, never writes VBIOS.
set -u

RUN_ID="${1:-RUN-000-MACOS}"
OUT_ROOT="${2:-./evidence}"
PROBE="${3:-./build/metal_probe}"
OUT="$OUT_ROOT/$RUN_ID"
mkdir -p "$OUT"

echo "run_id=$RUN_ID" | tee "$OUT/README.txt"
echo "started=$(date -u +%Y-%m-%dT%H:%M:%SZ)" | tee -a "$OUT/README.txt"
echo "host_local_time=$(date)" | tee -a "$OUT/README.txt"

run_cmd() {
  local name="$1"; shift
  echo "=== $name ===" >> "$OUT/commands.log"
  echo "cmd: $*" >> "$OUT/commands.log"
  "$@" > "$OUT/$name.txt" 2>&1
  local rc=$?
  echo "exit_code=$rc" >> "$OUT/$name.txt"
  echo "rc=$rc for $name" >> "$OUT/commands.log"
}

run_cmd sw_vers sw_vers
run_cmd uname uname -a
run_cmd sysctl_os sysctl kern.osrelease kern.version kern.osproductversion kern.osrevision
run_cmd system_profiler system_profiler SPHardwareDataType SPDisplaysDataType SPPCIDataType
run_cmd ioreg_pci ioreg -lw0 -p IODeviceTree -r -c IOPCIDevice
run_cmd ioreg_full ioreg -lw0
run_cmd display_plist ioreg -lw0 -r -c AppleDisplay
run_cmd graphics_class ioreg -lw0 -c IOGraphicsDevice
run_cmd accelerator ioreg -lw0 -c IOAccelerator
run_cmd iopci_amd bash -c 'ioreg -lw0 | grep -iE "0x1002|device-id|vendor-id|subsystem-id|subsystem-vendor-id|revision-id|model|ATY,|AMD" | head -n 400'

# Loaded kexts (kmutil preferred on modern macOS, fallback to kextstat)
if command -v kmutil >/dev/null 2>&1; then
  run_cmd loaded_kexts kmutil showloaded
else
  run_cmd loaded_kexts kextstat
fi
run_cmd kextstat kextstat

# Boot args / nvram (may be restricted by SIP; failure is logged, not fatal)
run_cmd nvram_boot_args nvram boot-args
run_cmd csrutil csrutil status

# Metal enumeration + PCI identity mapping (no fallback to another GPU)
if [ -x "$PROBE" ]; then
  run_cmd metal_probe_list "$PROBE" --list-only --out "$OUT"
  run_cmd metal_probe_json cat "$OUT/metal_devices.json"
else
  echo "metal_probe not executable at $PROBE (build first on macOS)" | tee "$OUT/metal_probe_missing.txt"
fi

# Recent GPU/driver kernel logs (last 5 minutes, bounded)
run_cmd log_recent_gpu log show --last 5m --style compact --predicate 'eventMessage CONTAINS[c] "AMD" OR eventMessage CONTAINS[c] "IOAccelerator" OR eventMessage CONTAINS[c] "AMDF" OR eventMessage CONTAINS[c] "GPU" OR eventMessage CONTAINS[c] "panic"'

# Redact nothing automatically here; operator must review before external sharing (serial/UUID/MAC).
( cd "$OUT" && shasum -a 256 ./*.txt ./*.json 2>/dev/null ) > "$OUT/SHA256SUMS.txt"
echo "finished=$(date -u +%Y-%m-%dT%H:%M:%SZ)" | tee -a "$OUT/README.txt"
echo "Baseline saved to $OUT"
