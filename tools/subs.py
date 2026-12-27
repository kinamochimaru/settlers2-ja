"""オープニング動画の字幕データを作る（形は dll/smksub.c の説明を参照）。"""
import struct
import glyphs
from subs_ja import SUBS
FPS = 100000 / 6600                                     # INTRO.SMK の速さ
W, H, TOP = 80, 7, 43                                   # 帯: 80x7 升、上から 43 升目（172 ドット目）から

def make(size=12, pitch=14):
    out = b'SUBS' + struct.pack('<4H', W, H, TOP, len(SUBS)); last = 0
    for a, b, s in SUBS:
        a, b = round(a*FPS), round(b*FPS); assert last <= a < b; last = b
        px = [[0]*(W*4) for _ in range(H*4)]; lines = s.split('\n'); assert len(lines) <= 2, s
        y0 = (H*4 - pitch*len(lines)) // 2
        for k, l in enumerate(lines):
            assert len(l)*size <= W*4, l
            x0 = (W*4 - len(l)*size) // 2
            for i, ch in enumerate(l):
                for y, r in enumerate(glyphs.shn('shnmk%d' % size, ch, size)):
                    for x, v in enumerate(r):
                        if v: px[y0+k*pitch+y][x0+i*size+x] = 1
        out += struct.pack('<2H', a, b) + b''.join(bytes(sum(r[x+i] << (7-i) for i in range(8)) for x in range(0, W*4, 8)) for r in px)
    return out
