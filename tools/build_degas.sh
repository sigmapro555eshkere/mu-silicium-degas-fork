#!/usr/bin/env bash
set -eo pipefail

root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$root/mu"

export WORKSPACE="$PWD"
export EDK_TOOLS_PATH="$WORKSPACE/Mu_Basecore/BaseTools"
export PACKAGES_PATH="$WORKSPACE/Platforms/Xiaomi:$WORKSPACE/Common/Mu:$WORKSPACE/Common/Mu_OEM_Sample:$WORKSPACE/Mu_Basecore:$WORKSPACE/Silicon/MediaTek:$WORKSPACE/Silicon/Silicium:$WORKSPACE/Silicium-ACPI:$WORKSPACE/Silicium-ACPI/Platforms/Xiaomi:$WORKSPACE/Silicium-ACPI/Silicon/MediaTek"
export PYTHON_COMMAND=python3
export CLANG_BIN="${CLANG_BIN:-$(dirname -- "$(command -v clang)")/}"
export CLANG_HOST_BIN="${CLANG_HOST_BIN:-$CLANG_BIN}"
export RECONFIG=FALSE
jobs="${JOBS:-$(nproc)}"

make -C "$EDK_TOOLS_PATH/Source/C" -j "$jobs"
mkdir -p "$WORKSPACE/Conf"
source "$EDK_TOOLS_PATH/BuildEnv"

build -p Platforms/Xiaomi/degasPkg/degas.dsc -a AARCH64 -t CLANGPDB -b RELEASE -n "$jobs" \
    -D DEGAS_WIFI_INIT_TEST=0 \
    -D DEGAS_ANDROID_EFI_BOOT="${DEGAS_ANDROID_EFI_BOOT:-0}" \
    -D DEGAS_CPU_PARKING_EXPERIMENT=0 -D DEGAS_DIAGNOSTIC_EBS_WATCHDOG=0 \
    -D DEGAS_BOOT_CORE=0 -D DEGAS_CPU_TEST_LIMIT=8 \
    -D DEGAS_WINDOWS_IDENTITY_OBSERVER=0 -D DEGAS_WINDOWS_BUGCHECK_MONITOR=0 \
    -D DEGAS_NATIVE_CONTEXT_BRIDGE=0 -D DEGAS_CPU_TOPOLOGY=0 \
    -D FD_BASE=0x40200000 -D FD_SIZE=0x200000 -D FD_BLOCKS=0x200 \
    -D ENABLE_SECUREBOOT=0 -D DEVICE_MODEL=0 -D MEMORY_PROTECTION=TRUE -D SHIP_MODE=FALSE

sha256sum Build/degasPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd
