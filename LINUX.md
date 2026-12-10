# Mu Silicium for Xiaomi 14T

UEFI source for the Xiaomi 14T (`degas`, MediaTek MT6897). The `degas-linux`
branch contains the local firmware changes for the Linux boot menu,
EFI-stub handoff, device tree setup and RAM diagnostics. The matching
[Linux kernel](https://github.com/sigmapro555eshkere/linux-degas) lives in
its own repository.

This branch builds on [the Xiaomi 14T UEFI port](https://github.com/soundrust5/Port-woa-uefi-Xiaomi-14T) at commit
`888cc275616fe60ce9f9a62608563a63b340d4e3`. Git submodules
pin the upstream dependencies. Local Mu Basecore changes are in
[`source-patches/Mu_Basecore/`](source-patches/Mu_Basecore).

## Build the firmware on Linux

Use Python, Clang/LLVM with LLD, GNU Make, a host C/C++ toolchain, NASM,
and the build dependencies described in [Mu's build guide](mu/Building.md).
With the repository checked out, initialize its submodules and prepare
the Python environment.

```sh
git submodule update --init --recursive
python3 -m venv .venv
. .venv/bin/activate
python3 -m pip install -r mu/pip-requirements.txt
```

Apply the local Mu Basecore changes once per fresh checkout of that
submodule.

```sh
git -C mu/Mu_Basecore apply --ignore-whitespace --whitespace=nowarn \
  ../../source-patches/Mu_Basecore/degas.patch
cp -a source-patches/Mu_Basecore/new-files/. mu/Mu_Basecore/
```

To enable the LINUX entry, generate the header for the exact ARM64 kernel
`Image` that will be packaged alongside the firmware.
Set the root partition and filesystem for your installation in the kernel
command line in [MainlineBoot.h](mu/Platforms/Xiaomi/degasPkg/Drivers/CheckpointDxe/MainlineBoot.h).

```sh
checkpoint=mu/Platforms/Xiaomi/degasPkg/Drivers/CheckpointDxe
python3 tools/extract_kernel.py --image /path/to/Image \
  --out build/kernel-mainline.bin --header "$checkpoint/MainlineImageConfig.h"
bash tools/build_degas.sh
```

The build produces `mu/Build/degasPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd`.
`tools/pack_bootimg.py --help` describes how to pack the FD and the
matching kernel using a stock Android boot image. If packing the direct
Android EFI route, generate `AndroidImageConfig.h` from the stock boot
image with `tools/extract_kernel.py --boot` and build with
`DEGAS_ANDROID_EFI_BOOT=1`.

The local menu logo PNG and generator are also included. To use it,
install Pillow, apply `source-patches/degas-menu-logo.patch` in the
repository root and run `tools/generate_degas_menu_logo.py` with
`--png assets/degas-uefi-newlogo/newlogo.png --out "$checkpoint/LogoImage.h"`.

See [Mu's license](mu/LICENSE) and the original source and dependency
notices.
