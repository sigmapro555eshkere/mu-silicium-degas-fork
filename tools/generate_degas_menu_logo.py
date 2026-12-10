"""Собрать RLE-логотип для экрана меню degas из PNG.

Формат совпадает с тем, что разбирает `DrawMiLogo` (BootLook.h): поток троек
`count_lo, count_hi, value`, где count — число подряд идущих пикселей одного
значения, value — его яркость.

Отличие от `generate_degas_boot_logo.py`: тот рассчитан на строго серый PNG
360×360 с `assert r==g==b`. Здесь картинка цветная (зелёный рисунок на чёрном),
поэтому хранится один канал, а цвет восстанавливается в `DrawMiLogo` по
постоянным коэффициентам. Это даёт ~34 КБ вместо ~266 КБ полноценного RGB RLE
при свободных 3304 байтах в FVMAIN.

Проверка кругового хода обязательна: результат разбирается обратно в пиксели и
сравнивается с тем, что кодировали.

    python3 tools/generate_degas_menu_logo.py \
        --png assets/degas-uefi-newlogo/newlogo.png \
        --out mu/Platforms/Xiaomi/degasPkg/Drivers/CheckpointDxe/LogoImage.h
"""
from __future__ import annotations

import argparse
import hashlib
import itertools
import json
from pathlib import Path

from PIL import Image

# Размер вывода на экране 1220x2712. Логотип рисуется по (430,1000) и раньше
# занимал 360x360; сохраняем этот же размер, чтобы не двигать меню.
SIZE = 360
# Квантование яркости: 16 уровней достаточно для рисунка и режет RLE втрое.
LEVELS = 16
# Коэффициенты цвета. Медианы по ярким пикселям исходника:
# R/G 0.162, B/G 0.248. Берём целочисленные доли, чтобы UEFI-код оставался
# без плавающей точки.
COLOR_R_NUM, COLOR_R_DEN = 41, 255    # 0.162
COLOR_B_NUM, COLOR_B_DEN = 63, 255    # 0.248


def rle_encode(values: list[int]) -> bytearray:
    """count(2 байта LE) + value, серии длиннее 65535 рубятся на части."""
    out = bytearray()
    for value, items in itertools.groupby(values):
        count = sum(1 for _ in items)
        while count:
            chunk = min(count, 65535)
            out += bytes((chunk & 0xFF, chunk >> 8, value))
            count -= chunk
    return out


def rle_decode(encoded: bytes) -> list[int]:
    values: list[int] = []
    for i in range(0, len(encoded), 3):
        count = encoded[i] | (encoded[i + 1] << 8)
        assert count, "нулевая серия"
        values.extend([encoded[i + 2]] * count)
    return values


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--png", type=Path, required=True)
    ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--size", type=int, default=SIZE)
    ap.add_argument("--levels", type=int, default=LEVELS)
    ap.add_argument("--manifest", type=Path, default=None)
    args = ap.parse_args()

    src = Image.open(args.png).convert("RGB")
    # Квадрат: исходник 686x666, поэтому режем по центру, а не растягиваем —
    # иначе рисунок вытянется по вертикали.
    side = min(src.size)
    left = (src.width - side) // 2
    top = (src.height - side) // 2
    src = src.crop((left, top, left + side, top + side))
    im = src.resize((args.size, args.size), Image.LANCZOS)

    # Яркость зелёного канала: у этого логотипа цвет задаётся им.
    step = 256 // args.levels
    values = [((p[1] // step) * step) for p in im.getdata()]

    encoded = rle_encode(values)
    assert rle_decode(encoded) == values, "RLE не сошёлся"

    header = (
        f"// Сгенерировано tools/generate_degas_menu_logo.py из {args.png.name};\n"
        f"// хранится один канал, цвет восстанавливается в DrawMiLogo.\n"
        f"#define DEGAS_LOGO_WIDTH {args.size}U\n"
        f"#define DEGAS_LOGO_HEIGHT {args.size}U\n"
        f"#define DEGAS_LOGO_STEP {step}U\n"
        f"#define DEGAS_LOGO_R_NUM {COLOR_R_NUM}U\n"
        f"#define DEGAS_LOGO_R_DEN {COLOR_R_DEN}U\n"
        f"#define DEGAS_LOGO_B_NUM {COLOR_B_NUM}U\n"
        f"#define DEGAS_LOGO_B_DEN {COLOR_B_DEN}U\n"
        "STATIC CONST UINT8 mDegasMiLogoRle[]={\n"
    )
    lines = []
    for i in range(0, len(encoded), 24):
        lines.append(",".join(f"0x{x:02x}" for x in encoded[i:i + 24]) + ",")
    header += "\n".join(lines) + "\n};\n"
    args.out.write_text(header)

    if args.manifest:
        args.manifest.write_text(json.dumps(dict(
            png_sha256=hashlib.sha256(args.png.read_bytes()).hexdigest(),
            rle_sha256=hashlib.sha256(encoded).hexdigest(),
            rle_bytes=len(encoded), width=args.size, height=args.size,
            levels=args.levels, channel="green",
        ), indent=2))

    print(f"PASS: {args.size}x{args.size}, {args.levels} уровней, RLE {len(encoded)} байт")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
