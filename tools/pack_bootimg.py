#!/usr/bin/env python3
"""Упаковка boot.img для degas: стаб + FD (+ Android-ядро для возврата).

Раскладка задана картой памяти прошивки и `vendor_boot_a.img`:

  kernel_addr из vendor_boot = 0x40000000  — сюда LK кладёт образ
  Wrapper   0x40000000 + 0x200000          — наш стаб
  UEFI FD   0x40200000 + 0x200000          — FD, там его ждёт MemoryMapLib
  Image     0x42200000 + 0x21caa00         — Android-ядро, адрес из AndroidEfiBoot.h

Поэтому FD кладётся на смещение 0x200000, то есть ровно на свой физический
адрес, и стаб просто передаёт управление на 0x40200000 — копировать нечего.

С `--android-kernel` образ получает третью часть — стоковое Android-ядро.
Оно нужно пункту ANDROID: `AndroidEfiBoot()` берёт ядро прямо из памяти по
0x42200000 и стартует его через EFI stub, без перезагрузки и без LK. Именно
так возвращается в систему релизный образ; сброс для этого не годится, потому
что `boot_a` — это мы же, и получился бы цикл меню.

Ничего не пишет на устройство.
"""
from __future__ import annotations

import argparse
import gzip
import hashlib
import struct
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path

PAGE = 4096
IMAGE_BASE = 0x40000000   # kernel_addr из backup/vendor_boot_a.img
FD_BASE = 0x40200000      # MemoryMapLib: "UEFI FD"
FD_SIZE = 0x200000
ANDROID_BASE = 0x42200000 # AndroidEfiBoot.h: ANDROID_IMAGE_BASE
ANDROID_END = 0x44480000  # DEGAS_GCE_ARENA_BASE — за ним чужие карауты
# mainline Image лежит отдельно от Android-ядра: оба пути загрузки не должны
# делить один адрес, иначе boot.img с mainline ломает возврат в Android
# (проверено на железе 2026-11-21: ANDROID дал S 0 E 800000000000001B).
# Окно 0x44480000..0x48090000 свободно по MemoryMapLib.c: выше "UFS DMA"
# кончается на 0x44480000, ниже "Ramoops" начинается с 0x480af000.
MAINLINE_BASE = 0x44600000
# MainlineBoot.h: MAINLINE_FDT_LIMIT — FDT остаётся на 0x47c80000 (LK), его
# не трогаем; здесь только предел, за который ядру заходить нельзя.
RAMOOPS_BASE = 0x48090000
ENTRY_OFFSET = 0x10000    # первый бранч ведёт ровно сюда (проверяет прошивка)
PARTITION_SIZE = 67_108_864
STUB_SRC = Path(__file__).resolve().parent / "degas_boot_stub.S"


def sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def align(value: int, alignment: int = PAGE) -> int:
    return (value + alignment - 1) & ~(alignment - 1)


def build_stub(image_size: int, workdir: Path) -> bytes:
    elf = workdir / "stub.elf"
    binary = workdir / "stub.bin"
    subprocess.run(
        ["clang", "--target=aarch64-none-elf", "-march=armv8-a", "-c",
         str(STUB_SRC), "-o", str(elf),
         f"-DIMAGE_SIZE={image_size}", f"-DENTRY_OFFSET={ENTRY_OFFSET}"],
        check=True, capture_output=True,
    )
    subprocess.run(["llvm-objcopy", "-O", "binary", str(elf), str(binary)],
                   check=True, capture_output=True)
    return binary.read_bytes()


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--fd", type=Path, required=True, help="SILICIUM_UEFI.fd")
    ap.add_argument("--out", type=Path, required=True, help="итоговый boot.img")
    ap.add_argument("--stock", type=Path, required=True,
                    help="свой бэкап boot_a.img: из него берётся страница заголовка")
    ap.add_argument("--android-kernel", type=Path, default=None,
                    help="стоковое Android Image для пункта ANDROID (0x42200000)")
    ap.add_argument("--mainline-kernel", type=Path, default=None,
                    help=f"mainline Image для пункта LINUX ({MAINLINE_BASE:#x})")
    args = ap.parse_args()

    fd = args.fd.read_bytes()
    if len(fd) != FD_SIZE:
        print(f"FD размером {len(fd)}, ожидалось {FD_SIZE} (0x200000)", file=sys.stderr)
        return 1

    # Первое слово FD — ветка на вход SEC; иначе стаб прыгнет в мусор.
    if struct.unpack_from("<I", fd, 0)[0] >> 26 != 0b000101:
        print("первое слово FD не является веткой (b) — SEC не там", file=sys.stderr)
        return 1
    if fd[0x28:0x2C] != b"_FVH":
        print("нет сигнатуры _FVH по смещению 0x28 — это не FV", file=sys.stderr)
        return 1

    kernel = None
    if args.android_kernel:
        kernel = args.android_kernel.read_bytes()
        if kernel[:2] != b"MZ" or kernel[56:60] != b"ARM\x64":
            print("Android-ядро не похоже на ARM64 Image (нет MZ / ARM\\x64)",
                  file=sys.stderr)
            return 1
        if ANDROID_BASE + len(kernel) > ANDROID_END:
            print(f"ядро {len(kernel):#x} выходит за {ANDROID_END:#x}", file=sys.stderr)
            return 1
        crc = zlib.crc32(kernel) & 0xFFFFFFFF
        print(f"ядро            {len(kernel)} байт, CRC32 {crc:#010x}")

    mainline = None
    if args.mainline_kernel:
        mainline = args.mainline_kernel.read_bytes()
        if mainline[:2] != b"MZ" or mainline[56:60] != b"ARM\x64":
            print("mainline-ядро не похоже на ARM64 Image (нет MZ / ARM\\x64)",
                  file=sys.stderr)
            return 1
        if MAINLINE_BASE + len(mainline) > RAMOOPS_BASE:
            print(f"mainline {len(mainline):#x} не влезает в "
                  f"{MAINLINE_BASE:#x}..{RAMOOPS_BASE:#x}", file=sys.stderr)
            return 1
        crc = zlib.crc32(mainline) & 0xFFFFFFFF
        print(f"mainline        {len(mainline)} байт, CRC32 {crc:#010x} "
              f"@ {MAINLINE_BASE:#x}")

    if kernel and mainline and ANDROID_BASE + len(kernel) > MAINLINE_BASE:
        print(f"Android-ядро заходит за {MAINLINE_BASE:#x} — образы пересекутся",
              file=sys.stderr)
        return 1

    if mainline:
        image_size = MAINLINE_BASE - IMAGE_BASE + len(mainline)
    elif kernel:
        image_size = ANDROID_END - IMAGE_BASE
    else:
        image_size = FD_BASE - IMAGE_BASE + FD_SIZE

    with tempfile.TemporaryDirectory(prefix="degas-pack-") as tmp:
        workdir = Path(tmp)
        stub = build_stub(image_size, workdir)
        print(f"стаб            {len(stub)} байт (вход +0x{ENTRY_OFFSET:x})")

        if struct.unpack_from("<I", stub, 0)[0] != 0x14004000:
            print(f"первое слово стаба {struct.unpack_from('<I', stub, 0)[0]:#010x}, "
                  f"ожидалось 0x14004000", file=sys.stderr)
            return 1
        if len(stub) > FD_BASE - IMAGE_BASE:
            print(f"стаб {len(stub)} не влезает в {FD_BASE - IMAGE_BASE}", file=sys.stderr)
            return 1

        image = bytearray(image_size)
        image[:len(stub)] = stub
        # Только точный диапазон: `image[off:] = fd` заменил бы весь хвост и
        # обрезал образ до off+len(fd) — тогда Android-ядро уехало бы не туда.
        fd_off = FD_BASE - IMAGE_BASE
        image[fd_off:fd_off + len(fd)] = fd
        print(f"FD @ +0x{fd_off:x}      {len(fd)} байт "
              f"(физически {FD_BASE:#010x})")
        if kernel:
            off = ANDROID_BASE - IMAGE_BASE
            image[off:off + len(kernel)] = kernel
            print(f"ядро @ +0x{off:x}     {len(kernel)} байт "
                  f"(физически {ANDROID_BASE:#010x})")
        if mainline:
            off = MAINLINE_BASE - IMAGE_BASE
            image[off:off + len(mainline)] = mainline
            print(f"mainline @ +0x{off:x}  {len(mainline)} байт "
                  f"(физически {MAINLINE_BASE:#010x})")

        packed = gzip.compress(bytes(image), compresslevel=9, mtime=0)
        print(f"gzip            {len(image)} → {len(packed)} байт")

        args.out.parent.mkdir(parents=True, exist_ok=True)
        body = workdir / "kernel"
        body.write_bytes(packed)
        empty = workdir / "empty-ramdisk"
        empty.touch()
        mkbootimg = (Path(__file__).resolve().parent.parent
                     / "mu/Resources/Scripts/mkbootimg.py")
        raw = workdir / "raw.img"
        subprocess.run(
            [sys.executable, str(mkbootimg), "--header_version", "4",
             "--kernel", str(body), "--ramdisk", str(empty), "--output", str(raw)],
            check=True, capture_output=True,
        )
        generated = raw.read_bytes()

    # mkbootimg этой ревизии добавляет 4096 нулевых байт «legacy GKI signature».
    # В stock boot_a signature_size = 0, поэтому хвост отбрасываем, предварительно
    # убедившись, что он действительно нулевой.
    expected = PAGE + align(len(packed))
    if len(generated) == expected + PAGE and not any(generated[expected:]):
        generated = generated[:expected]
    elif len(generated) != expected:
        print(f"неожиданный размер от mkbootimg: {len(generated)}, ожидалось {expected}",
              file=sys.stderr)
        return 1

    # Страница заголовка — из своего бэкапа; меняется только kernel_size.
    stock_page = args.stock.read_bytes()[:PAGE]
    if stock_page[:8] != b"ANDROID!":
        print("бэкап не Android boot image", file=sys.stderr)
        return 1
    if struct.unpack_from("<I", stock_page, 40)[0] != 4:
        print("бэкап не header v4", file=sys.stderr)
        return 1
    page = bytearray(stock_page)
    struct.pack_into("<I", page, 8, len(packed))
    generated = bytes(page) + generated[PAGE:]

    if len(generated) > PARTITION_SIZE:
        print(f"образ {len(generated)} больше раздела {PARTITION_SIZE}", file=sys.stderr)
        return 1

    args.out.write_bytes(generated)
    print()
    print(f"записано        {args.out} ({len(generated)} байт)")
    print(f"kernel_size     {len(packed)}")
    print(f"image_size      {image_size:#x}")
    print(f"sha256          {sha256(generated)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
