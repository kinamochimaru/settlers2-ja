"""手元の GOG 版から日本語版のファイルを作る。

使い方: python tools/build.py <原作フォルダ> <出力フォルダ>
原作フォルダは読むだけで、書き換えない。必要なもの: Python 3.10+, nasm, pip install freetype-py
訳文（translation/ の text.py、readme_ja.py、subs_ja.py）は、公開リポジトリには入れていない。
"""
import hashlib, json, os, re, struct, subprocess, sys, tempfile
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.join(HERE, '..')
sys.path[:0] = [HERE, os.path.join(ROOT, 'translation')]
import glyphs, s2res, text as M
from readme_ja import README

EXE_SHA1 = '23039e9d266d00d427c3f057ccf943da1ca91e0a'   # GOG 版 V1.51 (英語)
NOHEAD = '、。，．・：；？！ー」』）】…―ぁぃぅぇぉっゃゅょァィゥェォッャュョヶヵ'   # 行頭に置かない字
NOTAIL = '「『（【'                                                        # 行末に置かない字
ONEBYTE = '°ÄÖÜäöüß'                                                     # 原作のフォントにある字
LINE = 18                                                                # 長文の行の高さ（原作は 14 と 11）

def wrap(s, cols=38):
    """段落を 38 桁（日本語 19 字）で折り返す。行頭・行末に置かない字と、英単語の途中では切らない。"""
    out = []
    for para in s.split('\n'):
        toks = re.findall(r'[!-~]+ ?| +|.', para); line = ''; w = 0
        width = lambda x: sum(1 if ord(c) < 127 else 2 for c in x)
        if width(para) <= cols: out.append(para); continue
        for t in toks:
            if line and w + width(t.rstrip()) > cols:
                # 次の行に送る字を決める
                keep = [line[-1]] if t[0] in NOHEAD or line[-1] in NOTAIL else []
                k = len(line) - len(keep)
                while keep and k > 1 and (line[k] in NOHEAD or line[k-1] in NOTAIL or (ord(line[k]) < 127 and ord(line[k-1]) < 127 and line[k-1] != ' ')): k -= 1
                out.append(line[:k].rstrip()); line = line[k:]; w = width(line)
                if not line: t = t.lstrip()
            line += t; w += width(t)
        out.append(line.rstrip())
    return '\n'.join(out)

SPEED_KEYS = ('早送りのオン/オフ', '早送り（2倍・3倍・4倍・通常）\nSHIFT-V:....早送りをやめる')

def build(src, out, speed=False):
    """speed=True なら、V キーの早送りを 2・3・4 倍にする（早送り強化版）。"""
    rd = lambda p: open(os.path.join(src, p), 'rb').read()
    def wr(p, b):
        q = os.path.join(out, p); os.makedirs(os.path.dirname(q), exist_ok=True); open(q, 'wb').write(b)
    exe = bytearray(rd('S2.EXE'))
    if hashlib.sha1(exe).hexdigest() != EXE_SHA1:
        raise SystemExit('S2.EXE が対象の版ではありません（GOG 版 V1.51 英語のみ対応）')

    # ---- 文章
    plain = {'DATA/ONLINE/HELP%04d.ENG' % k: s + '\r\n' for k, s in M.HELP.items()}
    keys = M.KEYS; T = {f: dict(d) for f, d in M.T.items()}
    if speed:                                         # 早送り強化版: キーの説明と、メニュー左下の版の名前
        assert keys.count(SPEED_KEYS[0]) == 1; keys = keys.replace(*SPEED_KEYS)
        hit = [(f, i) for f, d in T.items() for i, s in d.items() if '非公式日本語版 v' in s]
        assert len(hit) == 1; f, i = hit[0]; T[f][i] = T[f][i].replace('日本語版 v', '日本語 v') + '+'   # 欄の幅に収める
    plain['DATA/TXT2/KEYS.ENG'] = keys.replace('\n', '\r\n')
    plain['README.TXT'] = wrap(README).replace('\n', '\r\n')
    for k in range(22):
        p = 'DATA/TXT2/CREDIT%02d.ENG' % k
        s0 = s = rd(p).decode('cp437')
        for x, y in M.CREDREP:
            s = re.sub(r'(?m)(?<![^\r\n ])' + re.escape(x) + r'(?![^\r\n ])', y, s)
        if s != s0: plain[p] = s
    # 文字コード表は末尾に足すだけ（並びが変わると、セーブの中の文字が化ける）
    cpath = os.path.join(ROOT, 'translation', 'codes.json'); codes = json.load(open(cpath, encoding='utf-8'))
    assert codes[:len(NOHEAD+NOTAIL)] == list(NOHEAD+NOTAIL)
    old = len(codes)
    for s in [s for f in T.values() for s in f.values()] + list(plain.values()) + list(M.MAPN.values()):
        for ch in s:
            if ord(ch) > 126 and ch not in ONEBYTE and ch not in codes: codes.append(ch)
    if len(codes) != old: json.dump(codes, open(cpath, 'w', encoding='utf-8'), ensure_ascii=False, indent=0)
    n = len(codes); assert n <= 31*94
    ix = {c: i for i, c in enumerate(codes)}
    def enc(s):
        o = b''
        for ch in s:
            if ch in ONEBYTE: o += ch.encode('cp437')
            elif ord(ch) < 127: o += ch.encode()
            else: o += bytes([0x81 + ix[ch]//94, 0xA1 + ix[ch] % 94])
        return o
    fmt = lambda x: re.findall(r'%[-0-9.]*l?[a-zA-Z]', x)
    for f, tr in T.items():
        b = rd('DATA/' + f); cnt, unk, _ = struct.unpack_from('<HHI', b, 2)
        off = struct.unpack_from('<%dI' % cnt, b, 10)
        ss = {i: b[10+o:b.find(b'\0', 10+o)] for i, o in enumerate(off) if o}
        for i, s in tr.items():
            if fmt(ss[i].decode('cp437')) != fmt(s): raise SystemExit('書式が原作と違います: %s %d %s' % (f, i, s))
            ss[i] = enc(s)
        body = b''; no = [0]*cnt
        for i in sorted(ss, key=lambda i: off[i]): no[i] = 4*cnt + len(body); body += ss[i] + b'\0'
        wr('DATA/' + f, b'\xe7\xfd' + struct.pack('<HHI', cnt, unk, 4*cnt+len(body)) + struct.pack('<%dI' % cnt, *no) + body)
    for p, s in plain.items(): wr(p, enc(s))
    for k, s in M.MAPN.items():                       # 地図の名前は 20 バイト（日本語 9 字まで）
        w = bytearray(rd('DATA/%s.WLD' % k)); e = enc(s)
        if len(e) > 19: raise SystemExit('地図の名前が長すぎます: ' + s)
        w[10:30] = e.ljust(20, b'\0'); wr('DATA/%s.WLD' % k, w)

    # ---- フォント: 原作の 224 字の後ろに日本語を足し、DAT の末尾に置く
    idx = bytearray(rd('DATA/RESOURCE.IDX')); dat = bytearray(rd('DATA/RESOURCE.DAT'))
    for nm, o, i in s2res.entries(bytes(idx)):
        if nm not in s2res.FONTS: continue
        new = bytearray(dat[o:s2res.font_end(dat, o)]); new[2] |= 0x80      # 0x80 = 日本語つきの印（hook.asm が見る）
        for ch in codes: new += glyphs.make(ch, int(nm[4:]))
        struct.pack_into('<I', idx, 20+28*i, len(dat)); dat += new
    wr('DATA/RESOURCE.IDX', idx); wr('DATA/RESOURCE.DAT', dat)

    # ---- 実行ファイル
    with tempfile.TemporaryDirectory() as t:
        subprocess.check_call(['nasm', '-f', 'bin', '-DTOTAL=%d' % n, '-DNHEAD=%d' % len(NOHEAD), '-DNTAIL=%d' % len(NOTAIL),
                               '-l', t+'/h.lst', os.path.join(ROOT, 'src', 'hook.asm'), '-o', t+'/h.bin'])
        hook = open(t+'/h.bin', 'rb').read(); lst = open(t+'/h.lst').read().split('\n')
    lab = {}
    for i, l in enumerate(lst):
        m = re.match(r'\s*\d+\s+(\w+):\s*$', l)
        if m:
            lab[m[1]] = next((int(a[1], 16) for a in (re.match(r'\s*\d+ ([0-9A-F]{8}) ', x) for x in lst[i+1:]) if a), None)
    base = 0xB0D50                                    # コード領域の末尾の空き
    assert len(hook) <= 0x1000 - 0xD50
    def put(a, new): exe[0x93400+a-0x10000:0x93400+a-0x10000+len(new)] = new
    def jump(op, at, name, size=5): put(at, op + struct.pack('<i', base+lab[name]-(at+5)) + b'\x90'*(size-5))
    CALL, JMP = b'\xe8', b'\xe9'
    put(base, hook)
    jump(CALL, 0x944b5, 'putchar_hook')               # 1 字を描く
    jump(JMP, 0x946b4, 'width_hook')                  # 文字列の幅
    jump(JMP, 0x8a79f, 'load_hook', 8)                # フォントを読む繰り返し
    jump(JMP, 0x59a25, 'wrap_hook')                   # 長文の折り返し
    jump(CALL, 0x50cd8, 'pitch_hook'); jump(CALL, 0x507f7, 'pitch_hook')   # 見出しの行間
    jump(CALL, 0x59bd9, 'top_hook', 7)                # 長文の 1 行目の位置
    if speed:                                         # 早送り（V）: 2倍→3倍→4倍→通常。0x44315 からの 4 バイトは再配置されるので触らない
        assert exe[0x93400+0x4430d-0x10000:0x93400+0x44315-0x10000] == bytes.fromhex('83f801745666c705')
        jump(CALL, 0x4430d, 'speed_hook', 6); put(0x44313, b'\x66\xa3')
        put(0x44319, JMP + struct.pack('<i', 0x44003-0x4431e) + b'\x90\x90')
        assert exe[0x93400+0x488f3-0x10000:0x93400+0x488f8-0x10000] == bytes.fromhex('83f8017e28')
        jump(JMP, 0x488f3, 'icon_hook'); jump(JMP, 0x4891b, 'icon_next')   # 早送りの印を倍率の分だけ並べる
    size = struct.pack('<I', 0x387 + 4*n)             # フォントの入れ物の大きさ
    put(0x8a16c, size); put(0x23742, size)
    put(0x59d42, struct.pack('<I', LINE)); put(0x59d48, struct.pack('<I', LINE))
    put(0x59bf5, b'\x90\x90'); put(0x59bfb, struct.pack('<H', LINE-11))
    struct.pack_into('<I', exe, 0x2c80+0xc4, 0xa1000)  # コード領域の大きさ
    wr('S2.EXE', exe)
    return n

if __name__ == '__main__':
    if len(sys.argv) != 3: raise SystemExit(__doc__)
    print('文字数', build(sys.argv[1], sys.argv[2]))
