"""Generate LibertyLink's original amber/charcoal desktop icon assets.
Requires Pillow; no fonts, external assets or third-party marks."""
from pathlib import Path
from PIL import Image, ImageDraw

OUT = Path(__file__).resolve().parent
N = 1024
mask = Image.new("L", (N, N))
ImageDraw.Draw(mask).rounded_rectangle((48, 48, 975, 975), radius=215, fill=255)

# Subtle diagonal metallic charcoal gradient, inside the plate.
image = Image.new("RGBA", (N, N))
pixels = image.load()
for y in range(N):
    for x in range(N):
        t = (x + y) / (2 * N)
        highlight = max(0.0, 1.0 - (((x - 250) / 760) ** 2 + ((y - 175) / 780) ** 2))
        pixels[x, y] = (round(17 + 20 * (1 - t) + 10 * highlight),
                        round(19 + 17 * (1 - t) + 6 * highlight),
                        round(22 + 15 * (1 - t) + 2 * highlight), mask.getpixel((x, y)))
d = ImageDraw.Draw(image)
d.rounded_rectangle((53, 53, 970, 970), radius=210, outline=(171, 126, 48, 255), width=9)
d.rounded_rectangle((76, 76, 947, 947), radius=190, outline=(71, 61, 43, 255), width=3)

# Two original angular L forms. Thick strokes and a real gap stay legible
# at tray/Explorer sizes. Colors match the app's charcoal/amber identity.
d.polygon([(222, 271), (341, 271), (341, 640), (487, 640), (487, 760), (222, 760)],
          fill=(255, 217, 134, 255))
d.polygon([(522, 271), (641, 271), (641, 640), (802, 640), (802, 760), (522, 760)],
          fill=(230, 173, 64, 255))
d.rounded_rectangle((727, 277, 802, 352), radius=16, fill=(247, 204, 112, 255))

def scaled(size):
    return image.resize((size, size), Image.Resampling.LANCZOS)

for name, size in (("32x32.png", 32), ("128x128.png", 128), ("128x128@2x.png", 256), ("icon.png", 512)):
    scaled(size).save(OUT / name, optimize=True)

# ICO has exact standard Windows resource resolutions in RGBA PNG frames.
ico_sizes = [(16,16), (24,24), (32,32), (48,48), (64,64), (128,128), (256,256)]
scaled(256).save(OUT / "icon.ico", sizes=ico_sizes)
# The PNG-based ICO frames otherwise use the permissible value zero for
# color planes; write the conventional Windows-resource value 1 explicitly.
ico = bytearray((OUT / "icon.ico").read_bytes())
for entry in range(len(ico_sizes)):
    offset = 6 + entry * 16 + 4
    ico[offset:offset+2] = b"\x01\x00"
(OUT / "icon.ico").write_bytes(ico)
# A 1024px master generates the standard Retina icon family.
image.save(OUT / "icon.icns")
