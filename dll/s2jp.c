/*
 * The Settlers II Gold Edition 日本語化 DLL（winmm.dll の代理）
 *
 * DOSBOX フォルダに置くと、DOSBox.exe が Windows の winmm.dll の代わりに読み込む。
 *  - winmm の機能は、すべて本物の winmm.dll へ渡す（proxy.S）。
 *  - DOSBox が fopen で S2.EXE を開いたら、対象の版かどうかを SHA1 で確かめ、
 *    %LOCALAPPDATA%\S2JP に日本語版のファイルを組み立てる。
 *  - 以後、対象のファイルを開くときだけ、組み立てたほうを渡す。書き込みもそちらへ向ける。
 *  - 1 つでも対象と違えば何もしない（英語のまま動く）。
 *  - マップエディタ（S2EDIT.EXE）と初期設定（SETUP.EXE）では差し替えない。
 *  - 起動時に流れる動画（VIDEO\INTRO.SMK）は、字幕を書き込んだ動画を同じ所に作って渡す（smksub.c）。
 * 元のゲームのファイルには書き込まない。
 */
#define WIN32_LEAN_AND_MEAN
#define UNICODE
#include <windows.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "smksub.h"

typedef uint8_t u8;
typedef uint32_t u32;
#define PATHLEN 1024
#define IDX_REL "DATA\\RESOURCE.IDX"
#define SMK_REL "VIDEO\\INTRO.SMK"

extern void *pf_table[];
extern const char *const pf_names[];

typedef FILE *(__cdecl *fopen_t)(const char *, const char *);
static fopen_t real_fopen;
static CRITICAL_SECTION g_cs;
static HMODULE g_self;
static wchar_t g_cache[PATHLEN], g_root[PATHLEN];
static int g_ready;                 /* 0: まだ  1: 使える  -1: 使えない */
static int g_on;                    /* いま動いているのがゲーム本体か */
static const u8 *g_pat;             /* 埋め込んだ差分 */
static const u8 *g_sub; static u32 g_sublen;   /* 埋め込んだ字幕。先頭に、元と字幕入りの SHA1 が付く */

/* ---------------------------------------------------------------- 記録 */
static void logline(const wchar_t *fmt, ...)
{
    static int first = 1;
    wchar_t p[PATHLEN + 16], w[PATHLEN * 2]; char b[PATHLEN * 6];
    va_list ap; HANDLE h; DWORD n; int c;
    _snwprintf(p, PATHLEN + 15, L"%ls\\log.txt", g_cache); p[PATHLEN + 15] = 0;
    va_start(ap, fmt); _vsnwprintf(w, PATHLEN * 2 - 3, fmt, ap); va_end(ap);
    w[PATHLEN * 2 - 4] = 0; wcscat(w, L"\r\n");
    h = CreateFileW(p, GENERIC_WRITE, FILE_SHARE_READ, NULL, first ? CREATE_ALWAYS : OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return;
    SetFilePointer(h, 0, NULL, FILE_END);
    if (first) WriteFile(h, "\xEF\xBB\xBF", 3, &n, NULL);
    first = 0;
    c = WideCharToMultiByte(CP_UTF8, 0, w, -1, b, sizeof b, NULL, NULL);
    if (c > 1) WriteFile(h, b, c - 1, &n, NULL);
    CloseHandle(h);
}

/* ---------------------------------------------------------------- SHA1 */
#define ROL(x, n) (((x) << (n)) | ((x) >> (32 - (n))))
static void sha1_block(u32 *h, const u8 *p)
{
    u32 w[80], a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f, k, t; int i;
    for (i = 0; i < 16; i++) w[i] = (u32)p[i*4] << 24 | (u32)p[i*4+1] << 16 | (u32)p[i*4+2] << 8 | p[i*4+3];
    for (; i < 80; i++) w[i] = ROL(w[i-3] ^ w[i-8] ^ w[i-14] ^ w[i-16], 1);
    for (i = 0; i < 80; i++) {
        if (i < 20) { f = (b & c) | (~b & d); k = 0x5A827999; }
        else if (i < 40) { f = b ^ c ^ d; k = 0x6ED9EBA1; }
        else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDC; }
        else { f = b ^ c ^ d; k = 0xCA62C1D6; }
        t = ROL(a, 5) + f + e + k + w[i]; e = d; d = c; c = ROL(b, 30); b = a; a = t;
    }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
}
static int sha1_is(const u8 *p, u32 n, const u8 *want)
{
    u32 h[5] = {0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0}, i, r, m; u8 t[128];
    for (i = 0; i + 64 <= n; i += 64) sha1_block(h, p + i);
    r = n - i; memset(t, 0, sizeof t); memcpy(t, p + i, r); t[r] = 0x80;
    m = r < 56 ? 64 : 128;
    t[m-5] = (u8)(n >> 29); t[m-4] = (u8)(n >> 21); t[m-3] = (u8)(n >> 13); t[m-2] = (u8)(n >> 5); t[m-1] = (u8)(n << 3);
    sha1_block(h, t); if (m == 128) sha1_block(h, t + 64);
    for (i = 0; i < 20; i++) if (want[i] != (u8)(h[i/4] >> (24 - 8 * (i % 4)))) return 0;
    return 1;
}

/* ---------------------------------------------------------- ファイル */
static u8 *read_all(const wchar_t *path, u32 *len)
{
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    DWORD n, g; u8 *b;
    if (h == INVALID_HANDLE_VALUE) return NULL;
    n = GetFileSize(h, NULL);
    b = n < 0x4000000 ? malloc(n + 1) : NULL;
    if (b && (!ReadFile(h, b, n, &g, NULL) || g != n)) { free(b); b = NULL; }
    CloseHandle(h); *len = n; return b;
}
static void make_dirs(const wchar_t *path)
{
    wchar_t t[PATHLEN]; wchar_t *q;
    wcscpy(t, path);
    for (q = t + wcslen(g_cache) + 1; (q = wcschr(q, L'\\')); q++) { *q = 0; CreateDirectoryW(t, NULL); *q = L'\\'; }
}
/* 途中で止まっても壊れたファイルが残らないよう、別名で書いてから置き換える */
static int write_all(const wchar_t *path, const u8 *b, u32 n)
{
    wchar_t t[PATHLEN + 8]; HANDLE h; DWORD g; int ok;
    make_dirs(path);
    _snwprintf(t, PATHLEN + 7, L"%ls.tmp", path); t[PATHLEN + 7] = 0;
    h = CreateFileW(t, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    ok = WriteFile(h, b, n, &g, NULL) && g == n;
    CloseHandle(h);
    if (ok) ok = MoveFileExW(t, path, MOVEFILE_REPLACE_EXISTING);
    if (!ok) DeleteFileW(t);
    return ok;
}
static int join(wchar_t *out, const wchar_t *dir, const char *rel)
{
    size_t a = wcslen(dir), b = strlen(rel), i;
    if (a + b + 2 > PATHLEN) return 0;
    wcscpy(out, dir); out[a] = L'\\';
    for (i = 0; i <= b; i++) out[a + 1 + i] = (wchar_t)(u8)rel[i];
    return 1;
}

/* ------------------------------------------------------------ 組み立て
 * 差分の形式（tools/make_dll.py が作る。数はすべて u32 リトルエンディアン）
 *   "S2JP" 、ファイル数、フォント数、中身の始まり、全体の長さ
 *   フォント: 名前 16 バイト、位置
 *   ファイル: 次のファイルまでの長さ、名前 64 バイト、元の SHA1、新しい SHA1、新しい長さ、命令の数、命令[位置, 長さ]
 *             位置の最上位ビットが 1 なら中身から、0 なら元のファイルから写す
 */
static u32 rd(const u8 *p) { return p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24; }
#define FILES(p, i) for (i = rd(g_pat + 4), p = g_pat + 20 + 20 * rd(g_pat + 8); i; i--, p += rd(p))

static u8 *apply(const u8 *f, const u8 *old, u32 olen)
{
    const u8 *data = g_pat + rd(g_pat + 12), *op = f + 116; u32 n = rd(f + 108), c = rd(f + 112), pos = 0, a, l;
    u32 dlen = rd(g_pat + 16) - rd(g_pat + 12); u8 *b = malloc(n + 1);
    if (!b) return NULL;
    for (; c; c--, op += 8, pos += l) {
        a = rd(op); l = rd(op + 4);
        if (l > n - pos) goto bad;
        if (a >> 31) { a &= 0x7fffffff; if (a > dlen || l > dlen - a) goto bad; memcpy(b + pos, data + a, l); }
        else { if (a > olen || l > olen - a) goto bad; memcpy(b + pos, old + a, l); }
    }
    if (pos == n && sha1_is(b, n, f + 88)) return b;
bad:
    free(b); return NULL;
}

/* RESOURCE.IDX はゲームが終了時に書き換えるので、ハッシュでは確かめず、フォントの位置だけを直す */
static int make_idx(void)
{
    wchar_t p[PATHLEN]; u32 n, i, j, done = 0, nf = rd(g_pat + 8); u8 *b; int ok;
    if (!join(p, g_root, IDX_REL) || !(b = read_all(p, &n))) return 0;
    if (n != 1600 || rd(b) != 57) { free(b); return 0; }
    for (i = 0; i < 57; i++) for (j = 0; j < nf; j++)
        if (!strncmp((char *)b + 4 + 28 * i, (const char *)g_pat + 20 + 20 * j, 16)) { memcpy(b + 20 + 28 * i, g_pat + 36 + 20 * j, 4); done++; }
    ok = done == nf && join(p, g_cache, IDX_REL) && write_all(p, b, n);
    free(b); return ok;
}

static int prepare(void)
{
    const u8 *f; u32 i, n, m, made = 0, total = 0; wchar_t p[PATHLEN], q[PATHLEN]; u8 *old, *b; int ok;
    CreateDirectoryW(g_cache, NULL);
    logline(L"The Settlers II Gold Edition 日本語化パッチ " S2JP_VERSION L"（非公式）");
    logline(L"ゲームのフォルダ: %ls", g_root);
    /* 先に全部を確かめ、違うものがあれば何も差し替えない */
    FILES(f, i) {
        const char *rel = (const char *)f + 4;
        if (!join(p, g_root, rel) || !join(q, g_cache, rel)) { logline(L"英語のまま動かします: フォルダの名前が長すぎます。"); return 0; }
        old = read_all(p, &n);
        if (!old) { logline(L"英語のまま動かします: ファイルが読めません: %hs", rel); return 0; }
        if (!sha1_is(old, n, f + 68)) {
            ok = sha1_is(old, n, f + 88); free(old);
            logline(ok ? L"差し替えません: このフォルダのファイルは、すでに日本語版です: %hs"
                       : L"英語のまま動かします: 対象の版（GOG 版 1.5.1 英語）と違うファイルがあります: %hs", rel);
            return 0;
        }
        b = read_all(q, &m);
        ok = b && m == rd(f + 108) && sha1_is(b, m, f + 88); free(b);
        if (!ok) {
            b = apply(f, old, n); ok = b && write_all(q, b, rd(f + 108)); free(b); made++;
        }
        free(old); total++;
        if (!ok) { logline(L"英語のまま動かします: 日本語のファイルを作れませんでした: %hs", rel); return 0; }
    }
    if (!make_idx()) { logline(L"英語のまま動かします: 日本語のファイルを作れませんでした: " L"DATA\\RESOURCE.IDX"); return 0; }
    logline(L"日本語で動かします（%u ファイル、うち今回作ったもの %u）。", total + 1, made + 1);
    return 1;
}

/* オープニング動画。字幕入りの動画の場所を q に入れて返す */
static int prepare_movie(const wchar_t *full, wchar_t *q)
{
    static int done; static wchar_t src[PATHLEN]; u32 n, m = 0; u8 *a, *b; int ok;
    if (!g_sub || !join(q, g_cache, SMK_REL)) return 0;
    if (done) return done > 0 && !_wcsicmp(src, full);
    done = -1; wcscpy(src, full);
    CreateDirectoryW(g_cache, NULL);
    b = read_all(q, &m); ok = b && sha1_is(b, m, g_sub + 20); free(b);
    a = read_all(full, &n);
    if (!a || !sha1_is(a, n, g_sub)) { free(a); logline(L"オープニング動画は差し替えません: 対象の版（GOG 版 1.5.1 英語）と違います。"); return 0; }
    if (!ok) {
        b = smk_subtitle(a, n, g_sub + 40, g_sublen - 40, &m);
        ok = b && sha1_is(b, m, g_sub + 20) && write_all(q, b, m); free(b);
    }
    free(a);
    logline(ok ? L"オープニング動画に字幕を付けました。" : L"オープニング動画は差し替えません: 字幕入りの動画を作れませんでした。");
    if (ok) done = 1;
    return ok;
}

/* ------------------------------------------------------------- 差し替え */
static FILE *redirect(const char *name, const char *mode)
{
    wchar_t w[PATHLEN], full[PATHLEN], q[PATHLEN], mw[8], *bn, *rel; const u8 *f; u32 i, n; size_t r; char a[64];
    if (!MultiByteToWideChar(CP_ACP, 0, name, -1, w, PATHLEN)) return NULL;
    n = GetFullPathNameW(w, PATHLEN, full, &bn);
    if (!n || n >= PATHLEN || !bn) return NULL;
    if (!_wcsicmp(bn, L"S2EDIT.EXE") || !_wcsicmp(bn, L"SETUP.EXE")) { g_on = 0; return NULL; }
    if (!_wcsicmp(bn, L"INTRO.SMK")) return mode[0] == 'r' && prepare_movie(full, q) ? _wfopen(q, L"rb") : NULL;
    if (!_wcsicmp(bn, L"S2.EXE")) {
        if (!g_ready) {
            wcscpy(g_root, full); g_root[bn - full - 1] = 0;
            g_ready = prepare() ? 1 : -1;
        }
        g_on = 1;
    }
    if (g_ready != 1 || !g_on) return NULL;
    r = wcslen(g_root);
    if (_wcsnicmp(full, g_root, r) || full[r] != L'\\') return NULL;
    rel = full + r + 1;
    for (i = 0; rel[i]; i++) { if (i > 62 || rel[i] > 126) return NULL; a[i] = (char)rel[i]; }
    a[i] = 0;
    for (i = 0; mode[i] && i < 7; i++) mw[i] = (wchar_t)mode[i];
    mw[i] = 0;
    if (!_stricmp(a, IDX_REL)) return join(q, g_cache, IDX_REL) ? _wfopen(q, mw) : NULL;
    FILES(f, i) if (!_stricmp(a, (const char *)f + 4)) return join(q, g_cache, (const char *)f + 4) ? _wfopen(q, mw) : NULL;
    return NULL;
}

static FILE *__cdecl hook_fopen(const char *name, const char *mode)
{
    FILE *f = NULL;
    if (name && mode) { EnterCriticalSection(&g_cs); f = redirect(name, mode); LeaveCriticalSection(&g_cs); }
    return f ? f : real_fopen(name, mode);
}

/* DOSBox.exe が msvcrt.dll から取り込んでいる fopen を差し替える */
static int hook_iat(void)
{
    u8 *base = (u8 *)GetModuleHandleW(NULL);
    IMAGE_NT_HEADERS *nh = (IMAGE_NT_HEADERS *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    DWORD va = nh->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress, old; int done = 0;
    IMAGE_IMPORT_DESCRIPTOR *d = (IMAGE_IMPORT_DESCRIPTOR *)(base + va);
    if (!va) return 0;
    for (; d->Name; d++) {
        IMAGE_THUNK_DATA *o, *t = (IMAGE_THUNK_DATA *)(base + d->FirstThunk);
        if (_stricmp((char *)base + d->Name, "msvcrt.dll") || !d->OriginalFirstThunk) continue;
        for (o = (IMAGE_THUNK_DATA *)(base + d->OriginalFirstThunk); o->u1.AddressOfData; o++, t++) {
            if (o->u1.Ordinal & IMAGE_ORDINAL_FLAG) continue;
            if (strcmp((char *)((IMAGE_IMPORT_BY_NAME *)(base + o->u1.AddressOfData))->Name, "fopen")) continue;
            if (!VirtualProtect(&t->u1.Function, sizeof(void *), PAGE_READWRITE, &old)) continue;
            real_fopen = (fopen_t)(uintptr_t)t->u1.Function;
            t->u1.Function = (uintptr_t)hook_fopen;
            VirtualProtect(&t->u1.Function, sizeof(void *), old, &old);
            done = 1;
        }
    }
    return done;
}

static void init(void)
{
    wchar_t p[PATHLEN]; UINT n; HMODULE m; HRSRC r; int i; const wchar_t *bn; DWORD len;
    /* 本物の winmm.dll を読み込み、全部の機能の行き先を覚える */
    n = GetSystemDirectoryW(p, PATHLEN - 16);
    if (n && n < PATHLEN - 16) {
        wcscpy(p + n, L"\\winmm.dll");
        if ((m = LoadLibraryW(p))) for (i = 0; pf_names[i]; i++) pf_table[i] = (void *)GetProcAddress(m, pf_names[i]);
    }
    /* DOSBox.exe 以外（設定ツールなど）が読み込んだときは、中継だけを行う */
    n = GetModuleFileNameW(NULL, p, PATHLEN);
    if (!n || n >= PATHLEN) return;
    bn = wcsrchr(p, L'\\'); if (_wcsicmp(bn ? bn + 1 : p, L"DOSBox.exe")) return;
    len = GetEnvironmentVariableW(L"LOCALAPPDATA", g_cache, PATHLEN - 128);
    if (!len || len >= PATHLEN - 128) return;
    wcscat(g_cache, L"\\S2JP");
    r = FindResourceW(g_self, MAKEINTRESOURCEW(1), RT_RCDATA);
    if (!r) return;
    g_pat = LockResource(LoadResource(g_self, r));
    if (!g_pat || SizeofResource(g_self, r) < 20 || memcmp(g_pat, "S2JP", 4) || rd(g_pat + 16) != SizeofResource(g_self, r)) return;
    r = FindResourceW(g_self, MAKEINTRESOURCEW(2), RT_RCDATA);
    if (r && (g_sublen = SizeofResource(g_self, r)) > 52) g_sub = LockResource(LoadResource(g_self, r));
    InitializeCriticalSection(&g_cs);
    hook_iat();
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD why, LPVOID x)
{
    (void)x;
    if (why == DLL_PROCESS_ATTACH) { g_self = h; DisableThreadLibraryCalls(h); init(); }
    return TRUE;
}
