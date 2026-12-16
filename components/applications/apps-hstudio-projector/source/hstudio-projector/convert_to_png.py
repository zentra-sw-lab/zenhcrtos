import sys
from pathlib import Path

from PIL import Image


def is_image_file(path: Path) -> bool:
    """Return True if file suffix looks like an image."""
    return path.suffix.lower() in {".png", ".jpg", ".jpeg", ".bmp", ".gif", ".webp"}


def convert_directory_to_png(root: Path) -> None:
    """Convert fake PNGs and JPEGs under root directory to real PNG."""
    if not root.exists():
        print(f"[ERROR] 目录不存在: {root}")
        return

    print(f"[INFO] 处理目录: {root.resolve()}")

    for p in root.rglob("*"):
        if not p.is_file() or not is_image_file(p):
            continue

        ext = p.suffix.lower()
        try:
            with Image.open(p) as img:
                fmt = (img.format or "").upper()
                mode = img.mode
        except Exception as e:
            print(f"[WARN] 无法打开文件，已跳过: {p} ({e})")
            continue

        # 1) 假 PNG：扩展名是 .png 但实际不是 PNG
        if ext == ".png" and fmt != "PNG":
            print(f"[FIX] 假 PNG -> 真 PNG: {p} (实际格式: {fmt}, 模式: {mode})")
            try:
                with Image.open(p) as img2:
                    if img2.mode in ("P", "L"):
                        img2 = img2.convert("RGBA")
                    img2.save(p, "PNG")
            except Exception as e:
                print(f"[ERROR] 转换 PNG 失败: {p} ({e})")
            continue

        # 2) JPG / JPEG -> PNG
        if ext in (".jpg", ".jpeg"):
            png_path = p.with_suffix(".png")
            print(f"[CONVERT] JPG -> PNG: {p} -> {png_path} (原格式: {fmt}, 模式: {mode})")
            try:
                with Image.open(p) as img2:
                    if img2.mode in ("P", "L", "CMYK"):
                        img2 = img2.convert("RGB")
                    img2.save(png_path, "PNG")
                p.unlink()
                print(f"[DELETE] 已删除原 JPG: {p}")
            except Exception as e:
                print(f"[ERROR] JPG 转 PNG 失败: {p} ({e})")
            continue


def main() -> None:
    """
    用法:
      python convert_to_png.py              # 默认处理 ./assets/images
      python convert_to_png.py some/dir    # 处理指定目录
    """
    if len(sys.argv) > 1:
        root = Path(sys.argv[1])
    else:
        root = Path("assets") / "images"

    convert_directory_to_png(root)


if __name__ == "__main__":
    main()

