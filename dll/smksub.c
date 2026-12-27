/*
 * Smacker 動画（SMK2）の下の黒い帯に、字幕を書き込む。
 *
 * 動画を展開して圧縮し直すのではなく、記号の並びはそのままに、字幕の分だけを差し替える。
 *  1. 4 本の大きな木（MMap / MClr / Full / Type）を読む。
 *  2. 字幕が変わるコマだけ、帯の 4x4 ドットの升目を字幕の絵に替える。
 *  3. 足りない記号を木に足し、符号が変わるコマだけを書き直す。
 *  4. 色の表の 255 番（この動画では使われていない）を白にする。
 * 音声はそのまま写す。
 *
 * 字幕のデータ（tools/make_dll.py が作る。u16 リトルエンディアン）
 *   "SUBS"、幅、高さ（升目）、帯の始まり（升目の行）、枚数、続けて 1 枚ごとに 始まりのコマ、終わりのコマ、1 ドット 1 ビットの絵
 */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "smksub.h"

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
static u32 r32(const u8 *p) { return p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24; }
static u32 r16(const u8 *p) { return p[0] | p[1] << 8; }
static void w32(u8 *p, u32 v) { p[0] = (u8)v; p[1] = (u8)(v >> 8); p[2] = (u8)(v >> 16); p[3] = (u8)(v >> 24); }

/* ---- ビット列（下の桁から） */
typedef struct { const u8 *p; u32 pos, end; int bad; } BR;
static u32 gb(BR *b, int n)
{
    u32 v = 0; int i;
    for (i = 0; i < n; i++, b->pos++) {
        if (b->pos >= b->end) { if (b->pos > b->end + 65536) { b->bad = 1; return 0; } continue; }     /* 終わりの 0 は省かれていることがある */
        v |= (u32)(b->p[b->pos >> 3] >> (b->pos & 7) & 1) << i;
    }
    return v;
}
typedef struct { u8 *p; u32 n, cap; int bad; } BW;      /* n はビット数 */
static void pbytes(BW *b, const u8 *s, u32 len)         /* バイトの区切りから、まとめて写す */
{
    u32 at = b->n >> 3;
    if (at + len > b->cap) {
        u32 c = at + len + 4096; u8 *q = realloc(b->p, c);
        if (!q) { b->bad = 1; return; }
        memset(q + b->cap, 0, c - b->cap); b->p = q; b->cap = c;
    }
    memcpy(b->p + at, s, len); b->n += len * 8;
}
static void pb(BW *b, u32 v, int n)
{
    for (; n > 0; n--, v >>= 1, b->n++) {
        if ((b->n >> 3) >= b->cap) {
            u32 c = b->cap * 2 + 4096; u8 *q = realloc(b->p, c);
            if (!q) { b->bad = 1; return; }
            memset(q + b->cap, 0, c - b->cap); b->p = q; b->cap = c;
        }
        b->p[b->n >> 3] |= (u8)((v & 1) << (b->n & 7));
    }
}

/* ---- 木 */
#define MAXN 200000
typedef struct { int l, r; u32 val; int esc; } Node;    /* l < 0 なら葉。esc は 1〜3 なら「さっきの値」 */
typedef struct { u32 lo, hi; int len; } Code;           /* 64 ビットまでの符号 */
typedef struct {
    Node *n; int cnt, root; u32 esc[3];
    int *lit;                                           /* 値 -> 葉（なければ -1） */
    int e[3];                                           /* 「さっきの値」の葉 */
    Code *c; u32 last[3], nlast[3];                     /* 元の並びの記憶、新しい並びの記憶 */
    u8 *need;
    int hit;                                            /* gw の葉を読んだか */
    int gw; Node gold;                                  /* 記号を足した葉と、足す前の中身（元の動画を読むとき用） */
} Tree;

static int node(Tree *t) { if (t->cnt >= MAXN) return -1; t->n[t->cnt].l = -1; t->n[t->cnt].esc = 0; return t->cnt++; }

static int small(BR *b, int16_t (*k)[2], int *cnt, int depth)    /* 8 ビットの木。負の値は葉 */
{
    int i, a;
    if (depth > 40 || b->bad) { b->bad = 1; return -1; }
    if (!gb(b, 1)) return -1 - (int)gb(b, 8);
    if (*cnt >= 511) { b->bad = 1; return -1; }
    i = (*cnt)++;
    a = small(b, k, cnt, depth + 1); k[i][0] = (int16_t)a;
    a = small(b, k, cnt, depth + 1); k[i][1] = (int16_t)a;
    return i;
}
static u32 small_get(BR *b, int16_t (*k)[2], int root)
{
    while (root >= 0 && !b->bad) root = k[root][gb(b, 1)];
    return (u32)(-1 - root) & 255;
}
typedef struct { int16_t k[2][512][2]; int root[2], has[2]; } Bytes;

static int big(BR *b, Tree *t, Bytes *y, int depth)
{
    int i = node(t), a;
    if (i < 0 || depth > 500 || b->bad) { b->bad = 1; return 0; }
    if (!gb(b, 1)) {
        u32 v = y->has[0] ? small_get(b, y->k[0], y->root[0]) : 0;       /* 下の桁が先 */
        if (y->has[1]) v |= small_get(b, y->k[1], y->root[1]) << 8;
        for (a = 0; a < 3; a++) if (v == t->esc[a]) { t->n[i].esc = a + 1; t->e[a] = i; return i; }
        t->n[i].val = v; if (t->lit[v] < 0) t->lit[v] = i;
        return i;
    }
    a = big(b, t, y, depth + 1); t->n[i].l = a;
    a = big(b, t, y, depth + 1); t->n[i].r = a;
    return i;
}
static int tree_init(Tree *t)
{
    int i;
    memset(t, 0, sizeof *t);
    t->n = malloc(MAXN * sizeof(Node)); t->lit = malloc(65536 * sizeof(int)); t->need = calloc(65536, 1); t->c = calloc(MAXN, sizeof(Code));
    if (!t->n || !t->lit || !t->need || !t->c) return 0;
    for (i = 0; i < 65536; i++) t->lit[i] = -1;
    t->e[0] = t->e[1] = t->e[2] = t->gw = -1;
    return 1;
}
static void tree_read(BR *b, Tree *t)
{
    static Bytes y; int i, c;
    if (!gb(b, 1)) { b->bad = 1; return; }              /* この動画では 4 本とも使われている */
    for (i = 0; i < 2; i++) { c = 0; y.has[i] = (int)gb(b, 1); if (y.has[i]) { y.root[i] = small(b, y.k[i], &c, 0); gb(b, 1); } }
    for (i = 0; i < 3; i++) t->esc[i] = gb(b, 16);
    t->root = big(b, t, &y, 0); gb(b, 1);
}
static void reset(Tree *t) { int i; for (i = 0; i < 3; i++) t->last[i] = t->nlast[i] = 0; }
static void push(u32 *l, u32 v) { if (v != l[0]) { l[2] = l[1]; l[1] = l[0]; l[0] = v; } }
static u32 get(BR *b, Tree *t)
{
    int i = t->root; u32 v; const Node *q;
    while (i != t->gw && t->n[i].l >= 0 && !b->bad) {
        u32 at = b->pos >> 3, w; int k;
        if (at + 4 <= b->end >> 3) {                    /* 25 ビットまで、まとめて取り出す */
            w = r32(b->p + at) >> (b->pos & 7);
            for (k = 0; k < 25 && i != t->gw && t->n[i].l >= 0; k++, w >>= 1) i = w & 1 ? t->n[i].r : t->n[i].l;
            b->pos += (u32)k;
        } else i = gb(b, 1) ? t->n[i].r : t->n[i].l;
    }
    q = &t->n[i]; if (i == t->gw) { q = &t->gold; t->hit = 1; }
    v = q->esc ? t->last[q->esc - 1] : q->val;
    push(t->last, v); return v;
}
/* out が NULL なら、足りない記号を調べるだけ */
static void put(BW *out, Tree *t, u32 v)
{
    int k, i = -1;
    for (k = 0; k < 3; k++) if (t->nlast[k] == v && t->e[k] >= 0) { i = t->e[k]; break; }
    if (i < 0) { i = t->lit[v]; if (i < 0) t->need[v] = 1; }
    push(t->nlast, v);
    if (out && i >= 0) { Code c = t->c[i]; if (c.len > 32) { pb(out, c.lo, 32); pb(out, c.hi, c.len - 32); } else pb(out, c.lo, c.len); }
    else if (out) out->bad = 1;
}
static int balanced(Tree *t, const u32 *v, int n)
{
    int i = node(t), a;
    if (i < 0) return -1;
    if (n == 1) { t->n[i].val = v[0]; t->lit[v[0]] = i; return i; }
    a = balanced(t, v, n / 2); if (a < 0) return -1; t->n[i].l = a;
    a = balanced(t, v + n / 2, n - n / 2); if (a < 0) return -1; t->n[i].r = a;
    return i;
}
static int codes(Tree *t, int i, u32 lo, u32 hi, int len, int *deep, int *deepn)
{
    if (len > 60) return 0;
    if (t->n[i].l < 0) { t->c[i].lo = lo; t->c[i].hi = hi; t->c[i].len = len; if (len > *deep) { *deep = len; *deepn = i; } return 1; }
    if (!codes(t, t->n[i].l, lo, hi, len + 1, deep, deepn)) return 0;
    if (len < 32) lo |= 1u << len; else hi |= 1u << (len - 32);
    return codes(t, t->n[i].r, lo, hi, len + 1, deep, deepn);
}
/* 足りない記号を、いちばん長い符号の葉の所へまとめて足す */
static int graft(Tree *t)
{
    u32 *v = malloc(65536 * sizeof(u32)); int i, n = 0, d = -1, w = t->gw, a, b, ok = 1;
    if (!v) return 0;
    for (i = 0; i < 65536; i++) if (t->need[i] && t->lit[i] < 0) v[n++] = (u32)i;
    if (n) {
        ok = (a = node(t)) >= 0;
        if (ok) {
            t->n[a] = t->gold;
            if (t->n[a].esc) t->e[t->n[a].esc - 1] = a; else if (t->lit[t->n[a].val] == w) t->lit[t->n[a].val] = a;
            b = balanced(t, v, n); ok = b >= 0; t->n[w].l = a; t->n[w].r = b; t->n[w].esc = 0;
        }
    }
    /* 「さっきの値」の印に、どの葉とも重ならない値を選び直す */
    for (i = 0, a = 65535; i < 3; i++, a--) { while (a > 0 && t->lit[a] >= 0) a--; t->esc[i] = (u32)a; }
    d = -1; free(v);
    return ok && codes(t, t->root, 0, 0, 0, &d, &w);
}
static void small_write(BW *o, const u8 *v, int n, u8 *code, u8 *len, u32 c, int l)
{
    if (n == 1) { pb(o, 0, 1); pb(o, v[0], 8); code[v[0]] = (u8)c; len[v[0]] = (u8)l; return; }
    pb(o, 1, 1); small_write(o, v, n / 2, code, len, c, l + 1); small_write(o, v + n / 2, n - n / 2, code, len, c | 1u << l, l + 1);
}
static void big_write(BW *o, Tree *t, int i, u8 code[2][256], u8 len[2][256])
{
    int k; u32 v;
    if (t->n[i].l >= 0) { pb(o, 1, 1); big_write(o, t, t->n[i].l, code, len); big_write(o, t, t->n[i].r, code, len); return; }
    v = t->n[i].esc ? t->esc[t->n[i].esc - 1] : t->n[i].val;
    pb(o, 0, 1);
    for (k = 0; k < 2; k++) { u32 x = k ? v >> 8 : v & 255; pb(o, code[k][x], len[k][x]); }
}
static void tree_write(BW *o, Tree *t)
{
    u8 use[2][256], v[256], code[2][256], len[2][256]; int i, k, n;
    memset(use, 0, sizeof use);
    for (i = 0; i < t->cnt; i++) if (t->n[i].l < 0) { u32 x = t->n[i].esc ? t->esc[t->n[i].esc - 1] : t->n[i].val; use[0][x & 255] = use[1][x >> 8] = 1; }
    for (i = 0; i < 3; i++) use[0][t->esc[i] & 255] = use[1][t->esc[i] >> 8] = 1;
    pb(o, 1, 1);
    for (k = 0; k < 2; k++) {
        for (i = n = 0; i < 256; i++) if (use[k][i]) v[n++] = (u8)i;
        pb(o, 1, 1); small_write(o, v, n, code[k], len[k], 0, 0); pb(o, 0, 1);
    }
    for (i = 0; i < 3; i++) pb(o, t->esc[i], 16);
    big_write(o, t, t->root, code, len); pb(o, 0, 1);
}

/* ---- コマ */
enum { MONO, FULL, SKIP, FILL };
typedef struct { u8 op; u8 col; u16 clr, map, full[8]; } Blk;
static int runlen(u32 t) { static const u16 r[5] = {128, 256, 512, 1024, 2048}; u32 k = t >> 2 & 63; return k < 59 ? (int)k + 1 : r[k - 59]; }
enum { MM, MC, FU, TY };

/* 記号の並びをそのまま写す。blk があれば升目ごとの内容も書き出す */
static void parse(BR *b, Tree *t, int nb, Blk *blk, BW *out)
{
    int i = 0, k; u32 y, a;
    #define G(tr, var) do { var = get(b, &t[tr]); if (!blk) put(out, &t[tr], var); } while (0)
    for (k = 0; k < 4; k++) reset(&t[k]);
    while (i < nb && !b->bad) {
        int run; G(TY, y); run = runlen(y);
        for (; run && i < nb && !b->bad; run--, i++) {
            Blk *q = blk ? &blk[i] : NULL;
            if (q) { q->op = y & 3; q->col = (u8)(y >> 8); }
            if ((y & 3) == MONO) { G(MC, a); if (q) q->clr = (u16)a; G(MM, a); if (q) q->map = (u16)a; }
            else if ((y & 3) == FULL) for (k = 0; k < 8; k++) { G(FU, a); if (q) q->full[k] = (u16)a; }
        }
    }
    #undef G
}
static void emit(Tree *t, int nb, const Blk *blk, BW *out)
{
    int i, j, k, m;
    for (k = 0; k < 4; k++) reset(&t[k]);
    for (i = 0; i < nb; i += m) {
        for (j = i + 1; j < nb && blk[j].op == blk[i].op && (blk[i].op != FILL || blk[j].col == blk[i].col); j++) ;
        m = j - i; k = m >= 2048 ? 63 : m >= 1024 ? 62 : m >= 512 ? 61 : m >= 256 ? 60 : m >= 128 ? 59 : m > 59 ? 58 : m - 1;
        m = runlen((u32)k << 2);
        put(out, &t[TY], (u32)(blk[i].op | k << 2 | (blk[i].op == FILL ? blk[i].col << 8 : 0)));
        for (j = i; j < i + m; j++) {
            if (blk[j].op == MONO) { put(out, &t[MC], blk[j].clr); put(out, &t[MM], blk[j].map); }
            else if (blk[j].op == FULL) { int z; for (z = 0; z < 8; z++) put(out, &t[FU], blk[j].full[z]); }
        }
    }
}

#define TEXTCOL 255
/* 帯の升目を、字幕（なければ地の色）に替える */
static void band(Blk *b, const u8 *bmp, int w, int h, u8 bg)
{
    int x, y, r, c;
    for (y = 0; y < h; y++) for (x = 0; x < w; x++) {
        Blk *q = &b[y * w + x]; u32 m = 0;
        if (bmp) for (r = 0; r < 4; r++) for (c = 0; c < 4; c++) if (bmp[(y * 4 + r) * (w / 2) + (x * 4 + c) / 8] >> (7 - (x * 4 + c) % 8) & 1) m |= 1u << (r * 4 + c);
        if (m) { q->op = MONO; q->clr = (u16)(TEXTCOL << 8 | bg); q->map = (u16)m; } else { q->op = FILL; q->col = bg; }
    }
}
static u32 palette(const u8 *s, u32 n, u8 *pal, u8 *out)    /* 差分の色の表を、全部の色を書いた表に直す */
{
    u8 old[768]; u32 i = 0, o = 0, k;
    memcpy(old, pal, 768);
    while (i < 768 && o < n) {
        u8 c = s[o++];
        if (c & 0x80) i += 3 * ((c & 127) + 1);
        else if (c & 0x40) { if (o >= n) return 0; k = 3 * s[o++]; for (c = (u8)((c & 63) + 1); c && i < 768 && k + 2 < 768; c--, i += 3, k += 3) memcpy(pal + i, old + k, 3); }
        else { if (o + 1 >= n) return 0; pal[i] = c; pal[i+1] = s[o] & 63; pal[i+2] = s[o+1] & 63; o += 2; i += 3; }
    }
    memset(pal + 3 * TEXTCOL, 63, 3);
    out[0] = 193; memcpy(out + 1, pal, 768); memset(out + 769, 0, 3);
    return 772;                                             /* 193 * 4 */
}

uint8_t *smk_subtitle(const uint8_t *in, uint32_t len, const uint8_t *sub, uint32_t slen, uint32_t *outlen)
{
    Tree t[4]; Blk *blk = NULL; BR b; BW hd, *fr = NULL; u8 *out = NULL, *st = NULL, pal[768], bg; const u8 *p, *q;
    u32 n, w, h, ts, i, nb, bw, bh, by, nc, csz, pos, total; int pass, k, ok = 0;
    memset(t, 0, sizeof t); memset(&hd, 0, sizeof hd);
    if (len < 104 || slen < 12 || memcmp(in, "SMK2", 4) || memcmp(sub, "SUBS", 4)) return NULL;
    w = r32(in + 4); h = r32(in + 8); n = r32(in + 12); ts = r32(in + 52); nb = w / 4 * (h / 4);
    bw = r16(sub + 4); bh = r16(sub + 6); by = r16(sub + 8); nc = r16(sub + 10); csz = 4 + bw / 2 * bh * 4;
    if (r32(in + 20) || bw != w / 4 || by + bh != h / 4 || n > 20000 || 104 + 5 * n + ts > len || slen < 12 + nc * csz) return NULL;
    for (k = 0; k < 4; k++) if (!tree_init(&t[k])) goto end;
    blk = malloc(nb * sizeof(Blk)); fr = calloc(n, sizeof(BW)); st = calloc(n, 2);
    if (!blk || !fr || !st) goto end;
    b.p = in + 104 + 5 * n; b.pos = 0; b.end = ts * 8; b.bad = 0;
    for (k = 0; k < 4; k++) tree_read(&b, &t[k]);
    if (b.bad) goto end;
    for (k = 0; k < 4; k++) {                               /* 記号を足す葉を、先に決めておく */
        int d = -1, g = 0;
        if (!codes(&t[k], t[k].root, 0, 0, 0, &d, &g)) goto end;
        t[k].gw = g; t[k].gold = t[k].n[g];
    }

    for (pass = 0; pass < 2; pass++) {                      /* 1 回目: 足りない記号を調べる  2 回目: 書く */
        const u8 *cur = NULL; memset(pal, 0, 768); bg = 0; p = in + 104 + 5 * n + ts;
        for (i = 0; i < n; i++, p = q) {
            u32 sz = r32(in + 104 + 4 * i) & ~3u, ty = in[104 + 4 * n + i], a; const u8 *s = p, *now = NULL; u8 pc[772]; int dirty; BW *o = &fr[i];
            q = p + sz; if (q > in + len) goto end;
            if (ty & 1) {
                a = s[0] * 4; if (!a || s + a > q || !palette(s + 1, a - 1, pal, pc)) goto end;
                s += a; if (pass) pbytes(o, pc, 772);
            } else if (!i) goto end;
            for (k = 0; k < 7; k++) if (ty >> (k + 1) & 1) {
                if (s + 4 > q) goto end;
                a = r32(s); if (a < 4 || a > (u32)(q - s)) goto end;
                if (pass) pbytes(o, s, a);
                s += a;
            }
            for (a = 0; a < nc; a++) { const u8 *c = sub + 12 + a * csz; if (i >= r16(c) && i < r16(c + 2)) now = c + 4; }
            b.p = s; b.pos = 0; b.end = (u32)(q - s) * 8; b.bad = 0;
            if (pass && !st[i]) { bg = st[n + i]; pbytes(o, s, (u32)(q - s)); if (o->bad) goto end; cur = now; continue; }     /* 変わらないコマ */
            for (k = 0; k < 4; k++) t[k].hit = 0;
            parse(&b, t, (int)nb, blk, NULL); if (b.bad) goto end;
            dirty = now != cur;
            for (a = by * bw; a < nb; a++) if (blk[a].op != SKIP) {     /* 帯は 1 色のはず */
                const Blk *z = &blk[a]; u32 x = z->clr & 255, y = z->clr >> 8;
                if (z->op == FILL) bg = z->col;
                else if (z->op == MONO && (x == y || !z->map)) bg = (u8)x;
                else if (z->op == MONO && z->map == 0xffff) bg = (u8)y;
                else goto end;
                if (now) dirty = 1;
            }
            if (dirty) { band(blk + by * bw, now, (int)bw, (int)bh, bg); emit(t, (int)nb, blk, pass ? o : NULL); }
            else if (pass) { b.pos = 0; parse(&b, t, (int)nb, NULL, o); }
            st[i] = (u8)(dirty || t[0].hit || t[1].hit || t[2].hit || t[3].hit);    /* 書き直しが要るコマ */
            st[n + i] = bg;                                 /* 帯の色 */
            cur = now;
            if (o->bad) goto end;
        }
        if (!pass) for (k = 0; k < 4; k++) if (!graft(&t[k])) goto end;
    }
    for (k = 0; k < 4; k++) tree_write(&hd, &t[k]);
    if (hd.bad) goto end;
    ts = ((hd.n + 7) / 8 + 3) & ~3u; total = 104 + 5 * n + ts;
    for (i = 0; i < n; i++) total += ((fr[i].n + 7) / 8 + 3) & ~3u;
    out = calloc(total, 1); if (!out) goto end;
    memcpy(out, in, 104 + 5 * n); w32(out + 52, ts);
    for (k = 0; k < 4; k++) w32(out + 56 + 4 * k, (u32)(t[k].cnt + 3) * 4);                   /* 木の入れ物の大きさ */
    memcpy(out + 104 + 5 * n, hd.p, (hd.n + 7) / 8); pos = 104 + 5 * n + ts;
    for (i = 0; i < n; i++) {
        u32 s = ((fr[i].n + 7) / 8 + 3) & ~3u;
        w32(out + 104 + 4 * i, s | (r32(in + 104 + 4 * i) & 3)); memcpy(out + pos, fr[i].p, (fr[i].n + 7) / 8); pos += s;
    }
    *outlen = total; ok = 1;
end:
    for (k = 0; k < 4; k++) { free(t[k].n); free(t[k].lit); free(t[k].need); free(t[k].c); }
    if (fr) for (i = 0; i < n; i++) free(fr[i].p);
    free(fr); free(blk); free(st); free(hd.p);
    if (!ok) { free(out); out = NULL; }
    return out;
}

#ifdef SMKSUB_TEST
#include <stdio.h>
static u8 *rf(const char *p, u32 *n) { FILE *f = fopen(p, "rb"); u8 *b; fseek(f, 0, SEEK_END); *n = (u32)ftell(f); rewind(f); b = malloc(*n); if (fread(b, 1, *n, f) != *n) exit(9); fclose(f); return b; }
int main(int c, char **v)
{
    u32 a, b, n; u8 *x = rf(v[1], &a), *y = rf(v[2], &b), *z = smk_subtitle(x, a, y, b, &n); FILE *f; (void)c;
    if (!z) { puts("NG"); return 1; }
    f = fopen(v[3], "wb"); fwrite(z, 1, n, f); fclose(f); printf("OK %u -> %u\n", a, n); return 0;
}
#endif
