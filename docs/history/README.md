# 経緯 (コードのコメントから移したもの)

コードのコメントには「今の事実」と「今も踏みうる罠」だけを短く残し、理由の詳説と変更の経緯はここに置く。
移したのは、後から理由を知りたくなるもの — 実測した事故、採らなかった案とその理由、版を上げた理由、再発しうるバグ — に限る。
「移した」「切り出した」「1 ビットも変えていない」のような作業の報告は、コミットメッセージにあるので移していない。

## コードに残すコメントの基準 (第 2 巡、2026-09-19)

第 1 巡 (2026-09-15) は経緯だけを移したが、コメント行は 2% しか減らなかった。長さの大半は「今の事実と罠」を詳しく書きすぎていることだったので、次の基準に改めた。

コードに書くのは 3 種だけ。

1. 節見出し (`---- M65e: 残光ボリューム ----`) と 1〜2 行の要旨。
2. フィールド / 引数の単位・範囲・特殊値 (`0 = 既定` など)。行末 1 行。名前を言い換えるだけのコメントは書かない。
3. 破っても機械 (selftest / replay_verify / check_rules) が検出しない罠。★ と結論だけを 1〜2 行。決定論・ハッシュに関わる罠に限り 3〜4 行まで。

次のものはコードに書かず、ここ (設計判断なら ADR) に置く。

- 罠の理由の詳説 (「〜すると…になり、さらに…」の因果)、実測値と計測条件、既定値の由来
- 採らなかった案、レビュー指摘の番号 (`reviewer round N` / `sub-NN`)、日付
- 外部プロジェクト (三校など) の企画書の節番号、要望の出どころ

そのほかの決まり。

- 別のファイルに正本がある説明は再掲しない。「正本: `acoustic_common.hlsli`」の 1 行にする。
- 構造体ごとに繰り返す定型句は、節の頭に 1 回だけ書く。
- コメントの中で `**太字**` を使わない。
- ここへの案内は節の頭に 1 行だけ置く (`背景と実測: docs/history/<区分>.md「節の名前」`)。フィールドごとには付けない。

| ファイル | 範囲 |
|---|---|
| [physics-replay.md](physics-replay.md) | `src/Engine/Engine/` の Physics / Replay / Net / HotReload |
| [audio-acoustic-ui-script.md](audio-acoustic-ui-script.md) | `src/Engine/Engine/` の Audio / Acoustic / Modal / UI / Script |
| [engine-core.md](engine-core.md) | `src/Engine/Engine/` 直下 (selftest を除く) |
| [particles-assets-selftests.md](particles-assets-selftests.md) | `src/Engine/Engine/` の Particles / Asset / RayTracing / Vfx と直下の selftest |
| [renderer.md](renderer.md) | `src/Engine/Renderer/` |
| [shaders-core-platform.md](shaders-core-platform.md) | `assets/shaders/`、`src/Engine/Core/`、`src/Engine/Platform/` |
| [editor.md](editor.md) | `src/Editor/` (SourceControl を除く) |
| [api-scripting-tools.md](api-scripting-tools.md) | `src/Editor/SourceControl/`、`src/Shared/`、`src/Scripting/`、`src/Runtime/`、`src/GameLogic/Scripts/`、`tools/` |

各ファイルは元のソースファイルごとの節に分けてある。コードを読んでいて「なぜこうなっているのか」の背景が欲しくなったら、そのファイル名で検索する。
設計判断そのものの記録は ADR にあり、ここはその補足にあたる。
