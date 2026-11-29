# Makes the NZEUS Deck power-on picture (cubegm/xgame-logo.bmp on the SD card).
#
# The console shows this file at power-on. To be sure it accepts ours, we copy
# the stock file's exact format:
#   - the same 54-byte BMP header, byte for byte (640x480, 32-bit, top row first);
#     it is taken from the xgame-logo.bmp already here (its header is the stock
#     one), or from stock/xgame-logo.bmp when that backup is present
#   - pixels stored as blue, green, red, alpha, with alpha always 255
#   - the same total size (1,228,854 bytes)
#
# The NZEUS LAB logo at the bottom is the approved bolt and wordmark, only made
# smaller (nzeus-lab-symbol.png, nzeus-lab-wordmark.png: rendered from the SVGs).
#
# Run in this folder:  python make_bootlogo.py   (Windows: needs Pillow and the Consolas font)
import os
from PIL import Image, ImageDraw, ImageFont

STOCK = "stock/xgame-logo.bmp" if os.path.exists("stock/xgame-logo.bmp") else "xgame-logo.bmp"
OUT = "xgame-logo.bmp"             # ours, same name as on the card
W, H = 640, 480
SIZE = 54 + W * H * 4
CYAN = (0, 215, 234)               # NZEUS LAB cyan (#00d7ea), the Deck's accent

header = open(STOCK, "rb").read(54)          # read before OUT may be written over
assert len(header) == 54 and header[:2] == b"BM", "no stock BMP header"

# --- draw the picture (the same look as the Deck: a window, NZEUS, Deck) ---
img = Image.new("RGB", (W, H), (14, 16, 22))
d = ImageDraw.Draw(img)


def font(size, bold=True):
    return ImageFont.truetype("C:/Windows/Fonts/consolab.ttf" if bold else "C:/Windows/Fonts/consola.ttf", size)


def center(text, y, f, fill):
    d.text(((W - d.textlength(text, font=f)) / 2, y), text, font=f, fill=fill)


d.rounded_rectangle((32, 32, W - 32, H - 32), radius=18, outline=CYAN, width=3)
for i, c in enumerate([(230, 80, 80), (230, 190, 70), (70, 200, 110)]):
    d.ellipse((56 + i * 30, 52, 74 + i * 30, 70), fill=c)
center("NZEUS", 96, font(128), (235, 240, 245))
center("Deck", 236, font(80), CYAN)
center("starting...", 338, font(26, False), (150, 160, 170))

# the NZEUS LAB logo, small: bolt + wordmark side by side, centred
bolt = Image.open("nzeus-lab-symbol.png").convert("RGBA")
bolt = bolt.resize((round(bolt.width * 34 / bolt.height), 34), Image.LANCZOS)
word = Image.open("nzeus-lab-wordmark.png").convert("RGBA")
word = word.resize((round(word.width * 13 / word.height), 13), Image.LANCZOS)
gap = 10
x0 = (W - (bolt.width + gap + word.width)) // 2
y_mid = 404
img.paste(bolt, (x0, y_mid - bolt.height // 2), bolt)
img.paste(word, (x0 + bolt.width + gap, y_mid - word.height // 2), word)

# --- write it in the stock file's exact format ---
pixels = bytearray()
for r, g, b in img.getdata():                # top row first, like the stock file
    pixels += bytes((b, g, r, 255))
data = header + pixels
assert len(data) == SIZE, "size differs from the stock file"
open(OUT, "wb").write(data)
img.save("xgame-logo_preview.png")
print(f"saved {OUT}: {len(data)} bytes, header identical to the stock file")
