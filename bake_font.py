from PIL import Image, ImageFont, ImageDraw

font = ImageFont.truetype("/home/dan/mutiso-os/assets/ModernDOS8x16.ttf", 16)

print('#include "font.h"')
print('#include "framebuffer.h"\n')
print("const uint8_t font[FONT_SIZE][FONT_HEIGHT] = {")

for ch in range(256):
    img = Image.new("1", (8, 16), 0)
    draw = ImageDraw.Draw(img)
    if 32 <= ch <= 126:
        draw.text((0, 0), chr(ch), font=font, fill=1)

    rows = []
    for y in range(16):
        byte = 0
        for x in range(8):
            if img.getpixel((x, y)):
                byte |= (1 << (7 - x))
        rows.append(f"0x{byte:02X}")

    label = chr(ch) if (32 <= ch <= 126 and ch != 92) else "ctrl"
    print(f"    {{{', '.join(rows)}}}, // {ch} ({label})")

print("};\n")
