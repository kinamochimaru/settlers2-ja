"""Settlers II の RESOURCE.IDX / RESOURCE.DAT を読むための小さな関数。"""
import struct
FONTS = ('font09', 'font11', 'font14')

def entries(idx):
    n = struct.unpack_from('<I', idx)[0]
    return [(idx[4+28*i:20+28*i].split(b'\0')[0].decode(), struct.unpack_from('<I', idx, 20+28*i)[0], i) for i in range(n)]

def font_end(dat, o):
    """フォント（型2バイト＋大きさ2バイト＋224字）の終わりの位置を返す。"""
    q = o + 4
    for _ in range(224):
        b, = struct.unpack_from('<h', dat, q); q += 2
        if b:
            q += 18 + struct.unpack_from('<I', dat, q+14)[0]
    return q
