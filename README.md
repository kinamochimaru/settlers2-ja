# The Settlers II Gold Edition 日本語化パッチ

DOS 版『The Settlers II: Gold Edition』（GOG 版）を日本語で遊べるようにする、非公式のファンメイドのパッチです。原作の画面と雰囲気をそのままに、文字を日本語にします。早送りを強化した版も選べます。

> 開発元・販売元（Blue Byte、Ubisoft、GOG）とは関係ありません。

## 使い方

1. [Releases](../../releases) から `Settlers2_JP_v*.zip` をダウンロードして展開します。
2. 下の表から好きな版を選び、そのフォルダの `winmm.dll` を、ゲームのフォルダの中の `DOSBOX` フォルダ（`DOSBox.exe` がある所）に置きます。
3. いつもどおりゲームを起動し、黒い画面で `1` を押します。

| フォルダ | 内容 |
|---|---|
| `日本語化のみ` | 文字を日本語にするだけです。遊び方は原作のままです |
| `早送り強化` | 日本語化に加えて、V キーの早送りを 2 倍・3 倍・4 倍から選べます（原作は 2 倍だけ） |

セーブデータは共通なので、途中で入れ替えられます。

外すときは、`DOSBOX` フォルダの `winmm.dll` を消すだけです。元のゲームのファイルは書き換えません。詳しくは、zip の中の `説明書.txt` を見てください。

## 対応している版

| 版 | 対応 |
|---|---|
| GOG 版『The Settlers 2: Gold Edition』1.5.1（英語・Windows、付属の DOSBox） | ○ |
| GOG 版を別の DOSBox で動かす場合 | × |
| History Edition、10th Anniversary、CD 版、ほかの言語 | × |

2026 年 12 月に GOG.com のオフラインインストーラー（292MB）で入れたもので作っています。中身が違うときは、日本語にせず英語のまま動きます。

## 確かめていないこと

- 各章を最後まで通して遊ぶテスト
- 2 人で遊ぶモード

不具合や不自然な訳は、[Issues](../../issues) で教えてください。画面の画像があると助かります。

## 原作のデータについて

**このリポジトリと配布物に、原作のプログラムやデータ、英語の文章は入っていません。** 日本語版のファイルは、利用者の手元にある正規のゲームから、起動したときに作ります。作ったファイル（`%LOCALAPPDATA%\S2JP`）には原作のデータが含まれるので、人に渡したり公開したりしないでください。

ゲームに付属する Ubisoft の使用許諾は、ゲームの改変を認めていません。原作の説明書（`README.TXT`）は、許可のない翻訳を禁じています。使うかどうかは、内容を読んだうえで各自で判断してください。

## 権利について

- これは非公式のファン翻訳で、**権利者の許諾は受けていません**。
- 訳文は、原作の文章をもとにした二次的な著作物です。原作の権利は、権利者（Ubisoft など）にあります。
- 訳文の利用は、正規のゲームを持っている人が自分で遊ぶ範囲にとどめてください。転載や再配布、販売はしないでください。
- 無償で公開しています。
- **権利者から注意や削除の求めを受けたときは、公開を停止します。**

## 連絡先

| 内容 | 連絡先 |
|---|---|
| 権利者の方 | note の「クリエイターへのお問い合わせ」: https://note.com/kinamochimaru |
| 不具合、不自然な訳 | [Issues](../../issues) |

**For rights holders:** This is an unofficial, non-commercial fan translation made without authorization. It contains no original program files or game data. If you have any concerns, please contact me through the note page above or [Issues](../../issues), and I will take it down.

## 中身

| 場所 | 中身 |
|---|---|
| `dll/` | ファイルを差し替える DLL と、動画に字幕を書き込む処理 |
| `src/hook.asm` | ゲームの中で日本語を表示する処理 |
| `tools/` | 日本語版のファイルと DLL の組み立て |
| `translation/codes.json` | 日本語の文字コード表。**末尾に足すだけ**（並びを変えるとセーブの中の文字が化けます） |
| `docs/技術メモ.md` | 仕組みの説明 |

訳文（`translation/` の `text.py`、`readme_ja.py`、`subs_ja.py`）は、このリポジトリには入れていません。

組み立てに必要なもの: Python 3.10 以上、[NASM](https://www.nasm.us/)、MinGW-w64（32 ビット）、`pip install freetype-py`

```
python tools/make_dll.py "C:\GOG Games\The Settlers 2 GOLD" 0.9.2 release
```

## ライセンスとクレジット

- プログラムは MIT License です（[LICENSE](LICENSE)）。訳文は対象外です（「権利について」を見てください）。
- フォントは、東雲フォント（12・14 ドット）と美咲フォント（8 ドット）です。`fonts/LICENSE-FONTS.txt` を見てください。
- 手順は [jp-localization-skill](https://github.com/higesho/jp-localization-skill)（higesho 氏、CC0）を参考にしました。
- DLL の作り方は、[ヒーローズ・オブ・マイト・アンド・マジックの日本語化パッチ](https://github.com/higesho/homm-ja)（higesho 氏、MIT）を参考にしました。
- 翻訳とプログラムの作成には、AI（Anthropic の Claude）を使いました。
- The Settlers II の権利は、各権利者にあります。
