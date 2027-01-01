# icon.py wifi|eeepc|camera out.ico: in the 16 colours of Windows (4 bits, as Windows 98 wants)
import struct, sys
from PIL import Image, ImageDraw
PAL = [(0,0,0),(128,0,0),(0,128,0),(128,128,0),(0,0,128),(128,0,128),(0,128,128),(128,128,128),(192,192,192),(255,0,0),(0,255,0),(255,255,0),(0,0,255),(255,0,255),(0,255,255),(255,255,255)]
CLEAR = 255
def draw(n):
    i = Image.new('L', (32, 32), CLEAR); d = ImageDraw.Draw(i)
    if sys.argv[1] == 'camera':
        d.rectangle((3, 9, 28, 26), fill=8, outline=0); d.line((4, 10, 27, 10), fill=15); d.line((4, 10, 4, 25), fill=15); d.rectangle((11, 5, 20, 9), fill=7, outline=0)
        d.ellipse((9, 11, 22, 24), fill=7, outline=0); d.ellipse((12, 14, 19, 21), fill=4, outline=0); d.point([(14, 16), (15, 16), (14, 17)], fill=15); d.rectangle((24, 12, 26, 14), fill=9)
        return i if n == 32 else i.resize((n, n), Image.NEAREST)
    if sys.argv[1] == 'eeepc':
        d.rectangle((5, 3, 26, 18), fill=8, outline=0); d.line((6, 4, 25, 4), fill=15); d.rectangle((8, 6, 23, 15), fill=6, outline=7)
        d.polygon([(4, 20), (27, 20), (31, 28), (0, 28)], fill=15, outline=0); d.rectangle((7, 22, 24, 24), fill=7); d.rectangle((13, 26, 18, 27), fill=8)
        d.line((11, 9, 15, 9), fill=15); d.line((11, 12, 20, 12), fill=11)
        return i if n == 32 else i.resize((n, n), Image.NEAREST)
    d.rectangle((2, 12, 20, 25), fill=8, outline=0); d.line((3, 13, 19, 13), fill=15); d.line((3, 13, 3, 24), fill=15)
    d.rectangle((5, 15, 17, 22), fill=6, outline=7)
    d.rectangle((0, 27, 22, 30), fill=8, outline=0); d.point((18, 28), fill=10)
    for r, c in ((5, 4), (9, 12), (13, 4)): d.arc((19 - r, 13 - r, 19 + r, 13 + r), 275, 355, fill=c, width=2)
    d.rectangle((18, 11, 20, 13), fill=9)
    return i if n == 32 else i.resize((n, n), Image.NEAREST)
def dib(n):
    p = draw(n).load(); xor = b''; mask = b''; w = (n + 31) // 32 * 4
    for y in reversed(range(n)):
        row = [p[x, y] for x in range(n)]
        xor += bytes((0 if a == CLEAR else a) << 4 | (0 if b == CLEAR else b) for a, b in zip(row[::2], row[1::2]))
        bits = sum(1 << (w * 8 - 1 - x) for x in range(n) if row[x] == CLEAR); mask += bits.to_bytes(w, 'big')
    head = struct.pack('<IiiHHIIiiII', 40, n, 2 * n, 1, 4, 0, len(xor) + len(mask), 0, 0, 0, 0)
    return head + b''.join(bytes((b, g, r, 0)) for r, g, b in PAL) + xor + mask
pictures = [(n, dib(n)) for n in (32, 16)]; at = 6 + 16 * len(pictures); out = struct.pack('<HHH', 0, 1, len(pictures)); body = b''
for n, data in pictures: out += struct.pack('<BBBBHHII', n, n, 16, 0, 1, 4, len(data), at + len(body)); body += data
open(sys.argv[2], 'wb').write(out + body)
