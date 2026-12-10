#!/usr/bin/env python3
"""Достать ядро из стокового boot.img в том виде, в каком его ждёт UEFI.

`boot_a.img` хранит ядро сжатым (на degas — LZ4 legacy, магия `0x184c2102`).
Прошивке нужно несжатое ARM64 Image: `AndroidEfiBoot()` вызывает
`CalculateCrc32()` и `LoadImage()` по сырым байтам, поэтому сжатый поток не
подойдёт — CRC не совпадёт, и `LoadImage` не найдёт `MZ`/`ARM\\x64`.

Печатает размер и CRC32 — ровно те два числа, которые надо передать в сборку
через `DEGAS_ANDROID_IMAGE_SIZE` / `DEGAS_ANDROID_IMAGE_CRC`.

    python3 tools/extract_kernel.py --boot backup/boot_a.img --out build/kernel.bin
"""
from __future__ import annotations

import argparse
import gzip
import hashlib
import lzma
import struct
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path

PAGE = 4096
ANDROID_BASE = 0x42200000   # AndroidEfiBoot.h: ANDROID_IMAGE_BASE
ANDROID_END = 0x44480000    # DEGAS_GCE_ARENA_BASE


def decompress(payload: bytes, workdir: Path) -> bytes:
    """Определить формат по магии и распаковать. Форматы взяты из того, что
    реально встречается в boot.img: LZ4 (legacy и frame), gzip, XZ, несжатое."""
    magic = payload[:4]

    if magic == b"MZ\x00\x00" or payload[56:60] == b"ARM\x64":
        return payload                       # уже несжатый Image
    if magic == b"\x1f\x8b":
        return gzip.decompress(payload)
    if payload[:6] == b"\xfd7zXZ\x00":
        return lzma.decompress(payload)
    if magic == b"\x02\x21\x4c\x18" or magic == b"\x04\x22\x4d\x18":
        src = workdir / "kernel.compressed"
        dst = workdir / "kernel.raw"
        src.write_bytes(payload)
        # lz4 сам различает legacy и frame по магии.
        subprocess.run(["lz4", "-d", "-f", "-q", str(src), str(dst)],
                       check=True, capture_output=True)
        return dst.read_bytes()

    raise SystemExit(f"неизвестный формат ядра, магия {magic.hex()}")


def write_header(path: Path, image: bytes, source: str,
                 prefix: str = "ANDROID") -> None:
    """Заголовок с размером и CRC конкретного ядра.

    Размер и CRC принадлежат конкретному ядру, поэтому они не зашиты в
    AndroidEfiBoot.h, а приходят из этого файла: смена ядра — это смена
    одного сгенерированного артефакта, а не правка кода.

    prefix разделяет стоковое ядро и mainline: оба лежат на одном адресе, но
    у каждого свой CRC, и общий префикс дал бы «macro redefined».
    """
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(
        "// Сгенерировано tools/extract_kernel.py — не править вручную.\n"
        f"// Источник: {source}\n"
        f"#define {prefix}_IMAGE_SIZE 0x{len(image):x}U\n"
        f"#define {prefix}_IMAGE_CRC  0x{zlib.crc32(image) & 0xFFFFFFFF:08x}U\n"
    )
    print(f"заголовок       {path}")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--boot", type=Path, default=None,
                    help="стоковый boot.img (взаимоисключимо с --image)")
    ap.add_argument("--image", type=Path, default=None,
                    help="готовый ARM64 Image без обёртки boot.img")
    ap.add_argument("--out", type=Path, required=True, help="куда положить Image")
    ap.add_argument("--header", type=Path, default=None,
                    help="сгенерировать заголовок с размером и CRC")
    ap.add_argument("--prefix", default="ANDROID",
                    help="префикс макросов в заголовке (MAINLINE для mainline)")
    args = ap.parse_args()

    if bool(args.boot) == bool(args.image):
        print("нужен ровно один из --boot и --image", file=sys.stderr)
        return 2

    # Готовый Image: он уже с EFI-стабом, распаковывать нечего — только
    # скопировать и посчитать размер с CRC для AndroidImageConfig.h.
    if args.image:
        image = args.image.read_bytes()
        if image[:2] != b"MZ" or image[56:60] != b"ARM\x64":
            print("это не ARM64 Image с EFI-стабом (нет MZ / ARM\\x64)",
                  file=sys.stderr)
            return 1
        end = ANDROID_BASE + len(image)
        if end > ANDROID_END:
            print(f"конец {end:#x} выходит за {ANDROID_END:#x}", file=sys.stderr)
            return 1
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_bytes(image)
        print(f"OK      MZ")
        print(f"OK      ARM\\x64")
        print(f"OK      конец {end:#x} <= {ANDROID_END:#x}")
        if args.header:
            write_header(args.header, image, args.image.name, "MAINLINE")
        print()
        print(f"записано        {args.out}")
        print(f"sha256          {hashlib.sha256(image).hexdigest()}")
        print(f"размер          {len(image)} ({len(image):#x})")
        print(f"CRC32           {zlib.crc32(image) & 0xFFFFFFFF:#010x}")
        return 0

    data = args.boot.read_bytes()
    if data[:8] != b"ANDROID!":
        print("это не Android boot image (нет ANDROID! в начале)", file=sys.stderr)
        return 1

    version = struct.unpack_from("<I", data, 40)[0]
    kernel_size = struct.unpack_from("<I", data, 8)[0]
    ramdisk_size = struct.unpack_from("<I", data, 12)[0]
    print(f"boot img        v{version}, kernel {kernel_size} байт, "
          f"ramdisk {ramdisk_size} байт")

    payload = data[PAGE:PAGE + kernel_size]
    if len(payload) != kernel_size:
        print(f"обрезано: взято {len(payload)} из {kernel_size}", file=sys.stderr)
        return 1

    with tempfile.TemporaryDirectory(prefix="degas-kernel-") as tmp:
        image = decompress(payload, Path(tmp))
    print(f"распаковано     {len(image)} байт ({len(image):#x})")

    checks = []
    checks.append(("MZ", image[:2] == b"MZ"))
    checks.append(("ARM\\x64", image[56:60] == b"ARM\x64"))
    pe = struct.unpack_from("<I", image, 0x3C)[0]
    checks.append((f"PE @ {pe:#x}", image[pe:pe + 4] == b"PE\x00\x00"))
    if image[pe:pe + 4] == b"PE\x00\x00":
        machine = struct.unpack_from("<H", image, pe + 4)[0]
        subsys = struct.unpack_from("<H", image, pe + 0x5C)[0]
        checks.append((f"machine {machine:#06x} (ARM64 = 0xaa64)", machine == 0xAA64))
        checks.append((f"subsystem {subsys} (EFI_APPLICATION = 10)", subsys == 10))

    end = ANDROID_BASE + len(image)
    checks.append((f"конец {end:#x} <= {ANDROID_END:#x}", end <= ANDROID_END))

    crc = zlib.crc32(image) & 0xFFFFFFFF
    for name, ok in checks:
        print(("OK      " if ok else "ПРОВАЛ  ") + name)

    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_bytes(image)

    if args.header:
        write_header(args.header, image, args.boot.name, args.prefix)

    print()
    print(f"записано        {args.out}")
    print(f"sha256          {hashlib.sha256(image).hexdigest()}")
    print(f"размер          {len(image)} ({len(image):#x})")
    print(f"CRC32           {crc:#010x}")
    print()
    print("для сборки: export DEGAS_ANDROID_IMAGE_SIZE="
          f"0x{len(image):x} DEGAS_ANDROID_IMAGE_CRC=0x{crc:08x}")

    return 0 if all(ok for _, ok in checks) else 1


if __name__ == "__main__":
    raise SystemExit(main())
