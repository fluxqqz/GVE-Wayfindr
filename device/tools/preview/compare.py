# Puts each previewed screen (out/*.ppm) beside its design frame: out/compare.png (design left, device right).
import glob, sys
from PIL import Image, ImageDraw
design = Image.open(sys.argv[1]).convert("RGB")  # design/wayfindr-screens-320x240.png: 4 per row, 400 x 320 apart
shots = sorted(glob.glob("out/*.ppm"))
sheet = Image.new("RGB", (2 * 670 + 10, 5 * 250 + 10), (70, 70, 70))
for i, path in enumerate(shots):
    x, y = 10 + (i % 2) * 670, 10 + (i // 2) * 250
    sheet.paste(design.crop((400 * (i % 4), 320 * (i // 4), 400 * (i % 4) + 320, 320 * (i // 4) + 240)), (x, y))
    sheet.paste(Image.open(path).convert("RGB"), (x + 330, y))
sheet.save("out/compare.png")
print("out/compare.png")
