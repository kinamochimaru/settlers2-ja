"""日本語化 DLL（winmm.dll）と配布用の zip を作る。原作のデータは入れず、差分だけを埋め込む。

使い方: python tools/make_dll.py <原作フォルダ> <版の名前 例 0.9.0> <出力フォルダ>
必要なもの: MinGW-w64 の i686-w64-mingw32-gcc と windres、gcc
"""
import hashlib, os, struct, subprocess, sys, tempfile, zipfile
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.join(HERE, '..'); DLL = os.path.join(ROOT, 'dll')
sys.path.insert(0, HERE)
import build, s2res, subs
CC = 'i686-w64-mingw32-'

def delta(old, new):
    """[('C', 原作の位置, 長さ) | ('L', 中身)] を返す。"""
    ops = []
    if len(old) == len(new):                                  # 同じ長さ: 同じ位置どうしで比べる
        i = 0
        while i < len(new):
            j = i; same = new[i] == old[i]
            if same:
                while j < len(new) and new[j] == old[j]: j += 1
                ops.append(('C', i, j-i))
            else:
                while j < len(new) and new[j] != old[j]: j += 1
                ops.append(('L', new[i:j]))
            i = j
    else:
        K = 4 if len(old) < 20000 else 16; where = {}
        for p in range(len(old)-K, -1, -1): where[old[p:p+K]] = p
        i = 0; lit = bytearray()
        while i < len(new):
            p = where.get(new[i:i+K]) if i+K <= len(new) else None
            if p is None: lit.append(new[i]); i += 1; continue
            L = K
            while i+L < len(new) and p+L < len(old) and new[i+L] == old[p+L]: L += 1
            if lit: ops.append(('L', bytes(lit))); lit = bytearray()
            ops.append(('C', p, L)); i += L
        if lit: ops.append(('L', bytes(lit)))
    return ops

def audit(name, old, ops):
    """差分に原作の文章がまとまって残っていないかを調べる。"""
    bad = []
    for o in ops:
        if o[0] != 'L': continue
        s = o[1]; run = b''
        for c in s + b'\0':
            if 32 <= c < 127: run += bytes([c]); continue
            if len(run) >= 12 and len(set(run)) > 4 and run in old: bad.append((name, run))
            run = b''
    return bad

def crlf(p): return open(p, encoding='utf-8').read().replace('\r\n', '\n').replace('\n', '\r\n')

def make_patch(src, speed):
    u = lambda *a: struct.pack('<%dI' % len(a), *a)
    with tempfile.TemporaryDirectory() as t:
        chars = build.build(src, t, speed)
        fonts = b''; files = []; data = bytearray(); bad = []
        for r, _, fs in sorted(os.walk(t)):
            for f in sorted(fs):
                rel = os.path.relpath(os.path.join(r, f), t).replace(os.sep, '/')
                new = open(os.path.join(r, f), 'rb').read(); old = open(os.path.join(src, rel), 'rb').read()
                if rel == 'DATA/RESOURCE.IDX':
                    fonts = [n.encode().ljust(16, b'\0') + u(o) for n, o, _ in s2res.entries(new) if n in s2res.FONTS]; continue
                ops = delta(old, new); bad += audit(rel, old, ops); q = b''
                for o in ops:
                    if o[0] == 'C': q += u(o[1], o[2])
                    else: q += u(len(data) | 1 << 31, len(o[1])); data += o[1]
                name = rel.replace('/', '\\').encode(); assert len(name) < 63
                sha = lambda b: hashlib.sha1(b).digest()
                body = name.ljust(64, b'\0') + sha(old) + sha(new) + u(len(new), len(ops)) + q
                files.append(u(len(body) + 4) + body)
    if bad: raise SystemExit('差分に原作の文章が残っています: %r' % bad[:10])
    head = b''.join(fonts) + b''.join(files); at = 20 + len(head)
    return b'S2JP' + u(len(files), len(fonts), at, at + len(data)) + head + bytes(data), len(files), chars

KINDS = [('日本語化のみ', False), ('早送り強化', True)]          # zip の中のフォルダの名前

def make_dll(src, ver, outdir, speed):
    pat, nf, chars = make_patch(src, speed)
    names = open(os.path.join(DLL, 'exports.txt')).read().split()
    v = (ver.split('.') + ['0'] * 4)[:4]
    os.makedirs(outdir, exist_ok=True); out = os.path.abspath(os.path.join(outdir, 'winmm.dll'))
    with tempfile.TemporaryDirectory() as t:
        P = lambda *a: os.path.join(t, *a)
        open(P('patch.bin'), 'wb').write(pat)
        # オープニング動画の字幕。できあがりの SHA1 も入れて、利用者の側で確かめる
        movie = os.path.join(src, 'VIDEO', 'INTRO.SMK'); sb = subs.make(); open(P('s'), 'wb').write(sb)
        subprocess.run(['gcc', '-O2', '-DSMKSUB_TEST', os.path.join(DLL, 'smksub.c'), '-o', P('smksub')], check=True)
        subprocess.run([P('smksub'), movie, P('s'), P('o')], check=True)
        dig = lambda p: hashlib.sha1(open(p, 'rb').read()).digest()
        open(P('subs.bin'), 'wb').write(dig(movie) + dig(P('o')) + sb)
        # winmm の全機能を中継する小さな飛び先
        s = ['.text']
        for i, n in enumerate(names): s += ['.globl _p_%s' % n, '_p_%s: jmp *(_pf_table+%d)' % (n, 4 * i)]
        s += ['.section .rdata', '.globl _pf_names', '.align 4', '_pf_names:'] + ['.long n%d' % i for i in range(len(names))] + ['.long 0']
        s += ['n%d: .asciz "%s"' % (i, n) for i, n in enumerate(names)] + ['.bss', '.globl _pf_table', '.align 4', '_pf_table: .space %d' % (4 * len(names))]
        open(P('proxy.s'), 'w').write('\n'.join(s) + '\n')
        open(P('winmm.def'), 'w').write('LIBRARY winmm.dll\nEXPORTS\n' + ''.join('  %s=p_%s\n' % (n, n) for n in names) + '  ord2=p_PlaySoundA @2 NONAME\n')
        rc = open(os.path.join(DLL, 's2jp.rc'), encoding='utf-8').read()
        open(P('s2jp.rc'), 'w', encoding='utf-8').write(rc.replace('{V4}', ','.join(v)).replace('{VER}', ver))
        run = lambda *a: subprocess.run(a, check=True, cwd=t)
        run(CC + 'windres', '-c', '65001', 's2jp.rc', '-O', 'coff', '-o', 'res.o')
        run(CC + 'gcc', '-O2', '-Wall', '-Wextra', '-std=gnu11', '-finput-charset=UTF-8', '-DS2JP_VERSION=L"%s"' % ver, '-c', os.path.abspath(os.path.join(DLL, 's2jp.c')), '-o', 's2jp.o')
        run(CC + 'gcc', '-O2', '-Wall', '-Wextra', '-c', os.path.abspath(os.path.join(DLL, 'smksub.c')), '-o', 'smksub.o')
        run(CC + 'gcc', '-c', 'proxy.s', '-o', 'proxy.o')
        run(CC + 'gcc', '-shared', '-s', '-static-libgcc', '-Wl,--no-insert-timestamp,--image-base,0x6E680000,--dynamicbase,--nxcompat,--enable-stdcall-fixup', '-o', out,
            's2jp.o', 'smksub.o', 'proxy.o', 'res.o', 'winmm.def')
    b = open(out, 'rb').read()
    print('%s  %d bytes  files=%d chars=%d patch=%d\nSHA256 %s' % (out, len(b), nf, chars, len(pat), hashlib.sha256(b).hexdigest()))
    return b

def main(src, ver, outdir):
    dlls = {k + '/winmm.dll': make_dll(src, ver, os.path.join(outdir, k), sp) for k, sp in KINDS}
    D = os.path.join(ROOT, 'dist_files', ''); z = os.path.join(outdir, 'Settlers2_JP_v%s.zip' % ver)
    items = {**dlls,
             '説明書.txt': b'\xef\xbb\xbf' + crlf(D+'説明書.txt').replace('{VERSION}', 'v' + ver).encode(),
             'ライセンス.txt': b'\xef\xbb\xbf' + crlf(D+'ライセンス.txt').encode()}
    with zipfile.ZipFile(z, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as f:
        for k in items:
            i = zipfile.ZipInfo('Settlers2_JP/' + k, (2026, 12, 31, 0, 0, 0)); i.compress_type = zipfile.ZIP_DEFLATED; i.external_attr = 0o644 << 16
            f.writestr(i, items[k])
    b = open(z, 'rb').read()
    print('%s  %d bytes\nSHA256 %s' % (z, len(b), hashlib.sha256(b).hexdigest()))

if __name__ == '__main__':
    if len(sys.argv) != 4: raise SystemExit(__doc__)
    main(*sys.argv[1:])
