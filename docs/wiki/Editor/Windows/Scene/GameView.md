# Game View とパーティクル設定

| 項目 | 内容 |
|---|---|
| 対象ソース | `src/Editor/Windows/Scene/GameViewWindow.{h,cpp}`、`ParticleSettingsWindow.{h,cpp}` |
| 層 | Editor |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) 9 章、[ADR-043](../../../../adr/ADR-043-look-window.md) |
| 確認したコミット | `2863e97` |

入口は [README](README.md)。

## 1. 役割

`GameViewWindow` はシーン内の Camera の視点を RT に描き、ゲーム内 UI を重ねる。解像度プリセット、ルックの左右比較、ゲームへ渡すマウス範囲を持つ。

## 2. 主要な型と関数

| 名前 | 内容 |
|---|---|
| `GameViewPreset` / `GameViewPresetKind` | `Free` / `Ratio` / `Fixed` と寸法 |
| `ComputeGameViewLayout` | プリセットと窓の余白 → 表示寸法と RT 寸法、縮小率 |
| `ComputeCompareLayout` / `CompareSplitFromMouse` | 分割線の位置（整数 px）と uv |
| `GameMouseAreaFor` | ゲームが受け付けるマウス矩形 |
| `GameArea` | `IEngineApp::GameMouseArea` の中身。見えていなければ w=h=0 |
| `LastRenderSize` / `LastUiWorldContext` | Scene View の UI 板が使う |
| `ReleaseGpu` | `rt_` と `rtLeft_` を手放す |

## 3. 解像度

| 種類 | 表示 | RT |
|---|---|---|
| Free | 余白いっぱい | 表示と同じ（最小 16 px） |
| Ratio | 比率を保って中央（余白あり） | 表示と同じ |
| Fixed | 等倍。大きければ縮小。拡大はしない | 指定の解像度 |

組み込みは 16:9、16:10、4:3、1:1、21:9、9:16 と、1280×720 から 3840×2160、縦持ちの 1080×1920、1170×2532 など。ユーザー定義は `editor_settings.json` に保存し、名前は重複不可、幅と高さは 1〜`kGameViewMaxDimension`（8192）。

## 4. 描画（`OnRenderViews`）

```mermaid
flowchart TB
    A{"前フレームで見えた"} -->|"いいえ"| X["描かない"]
    A -->|"はい"| R["rt_ をリサイズ"]
    R --> C{"比較かつ使える"}
    C -->|"はい"| L["左: 適用中 viewKey 1"]
    L --> Rr["右: 試し viewKey 3"]
    C -->|"いいえ"| Rr
    Rr --> U["ゲーム内 UI を重ねる"]
```

- 通常の描画は `viewKey` 3。比較の左は `viewKey` 1 を使う。`viewKey` ごとに TAA などの履歴を持つので、左右は混ざらない。開始時に `ResetViewHistory(1)`。
- 左は `clockViewKey` = 3 にする。時刻とジッタを右に揃えるためで、揃え先の通番は右の描画後に進むので左を先に描く。
- バックバッファへ描く構成（`renderSceneToBackbuffer`）では `viewKey` 1 が使用中なので、比較を無効にして WARN を 1 回出す。
- UI は `uiRenderer->Render` で重ねる。編集中は Tick が進まないので対話状態は既定（ハイライト無し）。
- ワールド追従 UI の射影 `uiWc_` を描画直後に控え、アウトラインと Scene View が使う。

## 5. 表示と入力（`OnImGui`）

- 画像の上には見えないボタンを置く。`ImGui::Image` は操作を受けないため、そのままだと本体クリックが窓のドラッグ移動になる。カーソルロックと組み合わさると窓が画面外へ飛んだ（コメント）。
- ゲームは Win32 の生入力を `gameArea_` で絞って読む。
- **画像の外で押したボタンを押している間は矩形を 0 にする。** タブを押した同じフレームでロックが掛かり、窓がドックから外れる問題があった（コメント）。
- 分割線のつかみ代は 12 px。前フレームのホバーか押下中は矩形を 0 にする。
- 左上に「試し中」の札、統計（FPS、エンティティ数、Tick）。カメラが無いと「No CameraComponent in scene」。
- 選択中の UI ノード（`UIElement` か `RectTransform`）の解決済み矩形を枠で描く。`uilayout::ResolveRect` を同じキャンバスで解くので描画とずれない。primary は太線。

## 6. パーティクル設定（`ParticleSettingsWindow`）

| 項目 | 保存先 |
|---|---|
| バックエンド CPU / GPU | 保存しない（このセッションだけ） |
| 比較モード | `editor_settings.json` |
| SIMD | `editor_settings.json` |

バックエンドを保存しないのは、共有の `project_settings.json` に触ると、1 度切り替えただけでチーム全員の差分になるためである（★M66h）。プロジェクト既定は Project Settings 窓で設定する。
下段に CPU / GPU の生存数と更新時間を出す。

## 9. テスト

[`LookSelfTest.cpp`](../../../../../src/Editor/Windows/Look/LookSelfTest.cpp) が固定する: 分割線の位置（0.05〜0.95 に丸め、整数 px）、`CompareAllowed`、比較は既定 OFF、プリセットの復元と追加条件、`GameMouseAreaFor` の各場合。
パーティクル設定窓のテストは確認できなかった。

## 10. 関連

- [README](README.md) / [SceneView](SceneView.md)
