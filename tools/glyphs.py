import freetype,gzip,struct,functools
import os,tempfile
P=os.path.join(os.path.dirname(os.path.abspath(__file__)),'..','fonts','')
@functools.lru_cache(None)
def face(n):
    q=os.path.join(tempfile.gettempdir(),n+'.pcf'); open(q,'wb').write(gzip.open(P+n+'.pcf.gz').read()); f=freetype.Face(q)
    f.set_charmap(f.charmaps[0]); f.select_size(0); return f
def jis(ch):
    e=ch.encode('euc_jp'); assert len(e)==2,ch; return ((e[0]&0x7f)<<8)|(e[1]&0x7f)
def shn(n,ch,size):
    f=face(n); i=f.get_char_index(jis(ch))
    if not i: raise KeyError(ch)
    f.load_glyph(i,freetype.FT_LOAD_RENDER|freetype.FT_LOAD_TARGET_MONO); b=f.glyph.bitmap
    asc=f.size.ascender>>6
    g=[[0]*size for _ in range(size)]
    for y in range(b.rows):
        for x in range(b.width):
            if b.buffer[y*b.pitch+(x>>3)]>>(7-(x&7))&1:
                yy=y+asc-f.glyph.bitmap_top; xx=x+f.glyph.bitmap_left
                if 0<=yy<size and 0<=xx<size: g[yy][xx]=1
    return g
@functools.lru_cache(None)
def mis():
    f=freetype.Face(P+'misaki_gothic_2nd.ttf'); f.set_pixel_sizes(0,8); return f
def misaki(ch):
    f=mis(); assert f.get_char_index(ch),ch
    f.load_char(ch,freetype.FT_LOAD_RENDER|freetype.FT_LOAD_TARGET_MONO|freetype.FT_LOAD_NO_HINTING); b=f.glyph.bitmap
    g=[[0]*8 for _ in range(8)]; asc=7
    for y in range(b.rows):
        for x in range(b.width):
            if b.buffer[y*b.pitch+(x>>3)]>>(7-(x&7))&1:
                yy=y+asc-f.glyph.bitmap_top; xx=x+f.glyph.bitmap_left
                if 0<=yy<8 and 0<=xx<8:g[yy][xx]=1
    return g
def enc(rows,w,h):
    """rows: per pixel None | ('p',n) | ('c',n)"""
    im=b'';st=[]
    for r in rows:
        st.append(2*h+len(im)); x=0
        while x<w:
            v=r[x];n=1
            while x+n<w and r[x+n]==v and n<63:n+=1
            if v is None: im+=bytes([n])
            else: im+=bytes([(0x80 if v[0]=='p' else 0xc0)|n,v[1]])
            x+=n
    d=struct.pack('<%dH'%h,*st)+im
    return struct.pack('<hhhIHHHI',4,0,0,0,w,h,1,len(d))+d
def make(ch,kind):
    if kind==14:
        g=shn('shnmk14',ch,14); W,H,ox,oy,ol=15,15,0,0,'shadow'
    elif kind==11:
        g=shn('shnmk12',ch,12); W,H,ox,oy,ol=13,13,0,0,'shadow'
    else:
        g=misaki(ch); W,H,ox,oy,ol=9,9,1,1,'outline'
    R=[[None]*W for _ in range(H)]
    n=len(g)
    on=[(x+ox,y+oy) for y in range(n) for x in range(n) if g[y][x]]
    if ol=='outline': nb=[(a,b) for a in(-1,0,1) for b in(-1,0,1)]
    else: nb=[(1,1),(1,0),(0,1)]
    for x,y in on:
        for a,b in nb:
            if 0<=x+a<W and 0<=y+b<H: R[y+b][x+a]=('c',0xfc)
    for x,y in on:
        if 0<=x<W and 0<=y<H: R[y][x]=('p',0 if kind==9 or y<H*0.55 else 1)
    assert all(0<=x<W and 0<=y<H for x,y in on),ch
    return enc(R,W,H)
