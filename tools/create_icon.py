from pathlib import Path

from PIL import Image


ROOT = Path(__file__).resolve().parent.parent
source = ROOT / "assets" / "app-icon.png"
target = ROOT / "assets" / "app-icon.ico"

image = Image.open(source).convert("RGBA")
image.save(
    target,
    format="ICO",
    sizes=[(16, 16), (24, 24), (32, 32), (48, 48),
           (64, 64), (128, 128), (256, 256)],
)

print(f"Wrote {target}")

