# kakupad

コード・日本語の文章・Markdown を書くための、デスクトップ用のテキストエディタです（Windows / macOS / Linux）。

- **コード**は言語ごとに色を付けます（C/C++・Python・Rust・JavaScript など約 30 言語）
- **文章**はルビ・傍点・青空文庫の注記などの記法で書き、縦書き・横書きのプレビューで組み上がりを見ながら書けます。
  記法は [jtypeset のテキストの記法](https://wamsoft.github.io/jtypeset/text-notation/) と同じです。文字コードは自動で判定し
  （UTF-8・UTF-16・Shift_JIS）、Shift_JIS のテキストもそのまま開いて保存できます
- **Markdown** は、表・数式・脚注・図（mermaid）まで組んだプレビューを見ながら書けます
- 文章と Markdown は、判型・縦書き・段組・柱・ノンブルを決めて **PDF** に書き出せます

組版は [jtypeset](https://github.com/wamsoft/jtypeset)（約物の詰め・禁則・両端揃えなど JLReq 水準の日本語組版）、
編集の核は [editorcore](https://github.com/wamsoft/editorcore)（複数カーソル・取り消し・検索・IME）です。

![コード](docs/images/code.png)

![文章（縦書きのプレビュー）](docs/images/prose.png)

![Markdown のプレビュー](docs/images/markdown.png)

## 入手とインストール

GitHub の Releases から、OS に合った配布物を取ってください。どの OS にも、展開して置くだけの**配置版**と**インストーラ版**があります。

| OS | 配置版（展開して置くだけ） | インストーラ版 |
|---|---|---|
| Windows（x64） | `kakupad-<版>-windows-x64.zip` | `kakupad-<版>-windows-x64-setup.exe` |
| macOS（arm64 / x64） | `kakupad-<版>-macos-<arch>.zip`（kakupad.app） | `kakupad-<版>-macos-<arch>.dmg` |
| Linux（x64） | `kakupad-<版>-linux-x64.tar.gz` | `kakupad_<版>_amd64.deb` |

- **Windows**: 配置版は zip を展開して `kakupad.exe` を起動します。インストーラ版は、ユーザーごと（管理者なら全員にも）に入ります。
  .txt・.md の「プログラムから開く」にも加えられます（既定のアプリは変えません）。0.2.0 より後の版には
  `WAMSOFT LTD. PARTNERSHIP` の署名が付きます（0.2.0 までは署名がありません）。署名があっても、出たばかりの版では
  SmartScreen が確認を出すことがあります。そのときは発行元を確かめて「詳細情報」→「実行」で起動してください
- **macOS**: `kakupad.app` を「アプリケーション」に置きます（.dmg なら開いて落とします）。公証はまだしていないので、
  初回は右クリック →「開く」で起動してください
- **Linux**: 配置版は tar.gz を展開して `kakupad` を起動します。.deb は `sudo apt install ./kakupad_<版>_amd64.deb` で入ります
  （`/opt/kakupad` に置き、`/usr/bin/kakupad` とメニューの項目ができます）

設定は、インストーラ版と macOS では OS の決まった場所（Windows は `%APPDATA%\wamsoft\kakupad`）に、
配置版（Windows / Linux）では実行ファイルと同じフォルダの `settings/` に置きます。

## 使い方

起動して「開く」（Ctrl+O）でファイルを選ぶか、ファイルを窓に落とします。モードは拡張子で決まり（`.txt` は文章、
`.md` は Markdown、ほかはコード）、状態バーのモード名で切り替えられます。プレビューは Ctrl+Shift+V、PDF の画面は
上の帯の「PDF」です（左の欄で判型・段組・余白・柱・ノンブルを選びながらページで見て、書き出します）。設定は Ctrl+, です。

機能・キー操作・設定のすべては、アプリの中のマニュアル（**F1**）にあります。同じものが
[data/manual.ja.md](data/manual.ja.md)（英語版 [data/manual.en.md](data/manual.en.md)）です。

コマンドラインからも開けます。

```bash
kakupad notes.txt                       # ファイルを開く
kakupad --settings my.json notes.txt    # 別の設定ファイルを使う
kakupad --version
```

### フォントの置き場所

同梱のフォント（Noto）は `data/` から読みます。ほかのアプリと 1 組を共用したいときは、実行ファイルの隣に
`kakupad.json`（実行ファイル名の拡張子を `.json` に替えた名前）を置いて、フォントのフォルダを書きます。

```jsonc
{
  // フォントを探すフォルダ。相対パスはこのファイルのあるフォルダから
  "fonts": ["../fonts"]
}
```

- 探す順は 環境変数 `JTYPESET_FONT_PATH`（Windows は `;` 区切り）→ `kakupad.json` の `"fonts"` → `data/`。足りない字は OS のフォントで補います
- `"fonts"` は文字列 1 つか文字列の配列。`//` と `/* */` のコメント、末尾のカンマを書けます。書式が違うときは使わずに標準エラーへ警告を出します
- macOS の .app では `kakupad.app/Contents/MacOS/kakupad.json` です
- 書式は jtypeset の決まりで、jtypeset を使うほかのツールも同じ書き方で読みます

## 使っているライブラリ

| ライブラリ | 用途 | ライセンス |
|---|---|---|
| [editorcore](https://github.com/wamsoft/editorcore) | 編集の核（文書・選択・編集・取り消し・検索・IME） | MIT |
| [miu](https://github.com/kenjinote/miu) | piece table（editorcore の中。来歴は editorcore の NOTICE.md） | MIT |
| [jtypeset](https://github.com/wamsoft/jtypeset) | 組版（行・ページ・PDF、Markdown の変換、コードの色付け） | MIT |
| [glyphware](https://github.com/wamsoft/glyphware) | フォント層（FreeType + HarfBuzz の包み、SheenBidi） | MIT |
| [kzpocket](https://github.com/wamsoft/kzpocket) | UI の実行環境（PocketJS の .pkb を動かす） | MIT |
| [PocketJS](https://github.com/wamsoft/pocketjs)（fork、`krkrz-text-provider`） | UI の記述とコンパイラ | MIT |
| [QuickJS-ng](https://github.com/quickjs-ng/quickjs) | UI の JavaScript エンジン（kzpocket に同梱） | MIT |
| [SDL3](https://libsdl.org/) | 窓・入力・描画 | zlib |
| [FreeType](https://freetype.org/) / [HarfBuzz](https://harfbuzz.github.io/) | フォントの読み込み・シェイピング | FTL / MIT |
| [SheenBidi](https://github.com/Tehreer/SheenBidi) | 双方向テキスト | Apache-2.0 |
| [libunibreak](https://github.com/adah1972/libunibreak) | 行分割の機会 | zlib |
| [md4c](https://github.com/mity/md4c) | Markdown の解析 | MIT |
| [Lexilla](https://github.com/ScintillaOrg/lexilla) | コードの色付け | Lexilla / Scintilla |
| [MicroTeX](https://github.com/NanoMichael/MicroTeX) / [tinyxml2](https://github.com/leethomason/tinyxml2) | LaTeX 数式 | MIT / zlib |
| [libpng](http://www.libpng.org/pub/png/libpng.html) / [zlib](https://zlib.net/) / [stb_image](https://github.com/nothings/stb) | 画像・圧縮 | libpng / zlib / MIT |
| [nlohmann/json](https://github.com/nlohmann/json) | アプリと UI のやりとり・設定 | MIT |
| [Noto](https://fonts.google.com/noto) Sans / Serif JP、Sans / Serif、Arabic、Hebrew、Color Emoji | 同梱のフォント | SIL OFL 1.1 |

`src/ui_layer.*` と `src/sdl_mesh2d.*` は [mdyomu](https://github.com/wamsoft/mdyomu)（MIT、`src/LICENSE-mdyomu.txt`）から写したものです。
配布物には各ライブラリとフォントの使用許諾を `licenses/` に同梱しています（一覧は `licenses/THIRD-PARTY.txt`）。

---

ここから下は開発者向けです。

## ビルド

`VCPKG_ROOT` を設定しておきます。依存（editorcore・jtypeset・glyphware・kzpocket・PocketJS）は、隣（`../editorcore`・
`../typeset` など）か `local.mk` で指定した checkout があればそれを、無ければ GitHub から取ります。PocketJS の C SDK を
作るのに bun と Rust（cargo）が要ります。

GitHub から取るときの依存の版は、コミットに固定しています（`cmake/pins.cmake`）。依存を進めて kakupad で確かめたら、
その checkout を push してから `make pin` を実行し、書き換わった `cmake/pins.cmake` をコミットします。タグで作るリリースは、
固定されていないと止まります（`release` の `pins`）。

```bash
make fontdata      # Noto フォント → data/
make prebuild      # cmake --preset（local.mk の *_DIR を渡す）
make build
make run ARGS=path/to/file.txt
make ui            # ui/ を直したら data/kakupad.pkb を作り直す（PocketJS の checkout は POCKETJS_DIR）
make package       # 配布物を dist/ に
```

`local.mk` の例（手元の checkout の場所）:

```make
TYPESET_DIR=../typeset
GLYPHWARE_DIR=../glyphware
KZPOCKET_DIR=../kzpocket
POCKETJS_DIR=../pocketjs
EDITORCORE_DIR=../editorcore
POCKET_SDK_DIR=          # 作ってある PocketJS の C SDK があれば（無ければ CMake が作る）
```

## テスト

```bash
build/x64-windows/Release/kakupad --selftest out/selftest     # 操作を流して results.txt とスクリーンショットを out/selftest に
cmake --build build/x64-windows --config Release --target modetest && build/x64-windows/Release/modetest   # 文章の記法と行の対応
build/x64-windows/Release/kakupad --snapshot shot.png --view 1000x700 --preview tests/snapshot_sample.md  # 窓を出さずに 1 画面
```

`--selftest` は `tests/` の見本を開くので、リポジトリの中のビルドで走らせます。設定は既定から始め、出力先のフォルダに置きます。
`--snapshot` は窓を作らずにソフトウェア描画で 1 画面を PNG にします（CI の確認と README の画像に使う。設定は既定、
`--settings` を渡せばそれを読む）。CI（`ci`）は 3 OS でビルドし、`modetest` と 2 枚のスナップショットを撮ります。
開発中は CI に頼らず、区切りで各 OS の実機で確かめます。

## 配布物の作り方

`make package`（`tools/package.py`）で、OS ごとに配置版とインストーラ版を作ります（Windows のインストーラは Inno Setup、
macOS は .dmg、Linux は .deb）。

- 中身は実行ファイルと `data/`（UI・マニュアル・Noto フォント・MicroTeX の数式フォント）・`licenses/`・`README.txt`。
  `data/` は実行ファイルの場所（とその親）から探すので、どこに置いても、どこから起動してもかまいません
- 配置版（Windows / Linux）は `portable.txt` を同梱し、設定を同じフォルダの `settings/` に置きます
- リリースは GitHub Actions の `release`（タグ `v*` を push すると Release の下書きに付く）
- Linux の配布物は Debian 11 / glibc 2.31 のコンテナで作ります（`make deb-image` → `make deb`。`packaging/linux/`）
- Windows 版は、リリースの処理の中で Azure Artifact Signing の署名を付けます（承認が要ります。手元の `make package` では
  付きません）。準備と運用は mdyomu の [docs/release-signing.md](https://github.com/wamsoft/mdyomu/blob/main/docs/release-signing.md)
- macOS 版は ad-hoc 署名だけで公証していません
- アイコンは `packaging/icon/kakupad.svg`。直したら `python tools/make_icons.py`（Inkscape と Pillow が要る）で ico / icns / png を作り直してコミットします
- README の画像（`docs/images/`）は `kakupad --snapshot` で撮っています

## 構造

```
src/main.cpp          起動・引数・data/ の場所探し・配置版の設定の場所
src/app.*             窓とメインループ。編集画面・プレビュー・PDF の画面・ヘルプの切り替え、UI とのやりとり、キー操作
src/editor_view.*     編集画面（editorcore の文書を jtypeset で 1 行ずつ組んで描く。コードの色付け）
src/preview_view.*    文章のプレビュー（モードが作ったブロックを組む。縦書き・横書き）
src/md_preview_view.* Markdown のプレビュー（jtypeset の Markdown 変換で文書全体を組む。ヘルプの表示にも使う）
src/page_view.*       PDF の画面（ページに組んで並べ、PDF に書き出す）
src/modes/            モード（コード・文章・Markdown）: 行の色付け、文章の記法の解析、編集位置とプレビューの対応
src/settings.*        設定（JSON）
src/selftest.cpp      自動の操作テスト（--selftest）
src/ui_layer.*        まわりの UI: PocketJS の .pkb を kzpocket で動かす（mdyomu から）
src/sdl_mesh2d.*      kzpocket が UI を描く 2D メッシュを SDL_Renderer で実装（mdyomu から）
ui/main.tsx           UI（上下の帯・検索欄・設定・言語の一覧・PDF の設定欄）。make ui で data/kakupad.pkb に
host/                 UI とアプリの約束（pocket.host.json）
data/                 kakupad.pkb・マニュアル（フォントは make fontdata で取る）
tests/                自動テストの見本と modetest
tools/                package.py（配布物）、pin_deps.py（依存の固定）、make_icons.py（アイコン）、build_ui.sh（UI）
packaging/            各 OS の配布物の材料
```

## 使用許諾

MIT License（[LICENSE](LICENSE)）。配布物に同梱するライブラリとフォントの使用許諾は `licenses/`（一覧は `licenses/THIRD-PARTY.txt`）。
