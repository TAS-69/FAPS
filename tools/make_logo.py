"""Writes the logo as a zlib-compressed RGBA image with a small header: make_logo.py <image> <logo.bin> [width]"""
import struct
import sys
import zlib

from PIL import Image

source = Image.open(sys.argv[1]).convert("RGBA")
# Cropped to what can be seen: faint haze at the edges does not count.
solid = source.getchannel("A").point(lambda a: 255 if a > 24 else 0)
source = source.crop(solid.getbbox())
width = int(sys.argv[3]) if len(sys.argv) > 3 else 1000
image = source.convert("RGBa").resize((width, round(source.height * width / source.width)), Image.LANCZOS).convert("RGBA")
packed = zlib.compress(image.tobytes(), 9)
with open(sys.argv[2], "wb") as out:
    out.write(struct.pack("<III", *image.size, len(packed)) + packed)
print(image.size, len(packed))
