# Renderer/ImGui — Dear ImGui のバックエンドとエディタのテーマ

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/Renderer/ImGui/`](../../../../../src/Engine/Renderer/ImGui/) |
| 層 | Renderer |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §6（Renderer Specification、§6.3 描画境界） |
| 確認したコミット | `2863e97` |

## 1. 役割

Dear ImGui の Win32 / DX11 バックエンド（`imgui_impl_win32`、`imgui_impl_dx11`）を包み、生の D3D 型を触るコードを Renderer 層に閉じ込める壁。次を受け持つ。

- ImGui のコンテキスト作成、設定（ドッキング、ini の置き場、DPI 倍率）、フレームの開始と終了（`ImGuiRenderer`）
- デバイス消失からの復旧で、ImGui のバックエンドだけを畳んで新しいデバイスへ繋ぎ直すこと
- ゲームの InputField が IME を受け持つ間、ImGui が IME に触らないようにすること（M111m）
- 描画リストの画像を最近傍サンプリングに切り替える命令（`ImGuiDrawListSetPointSampling`）
- エディタの配色トークン、テーマ、フォント（`ImGuiTheme`）

次は受け持たない。

- エディタの各ウィンドウ → `src/Editor/`（[Editor](../../../Editor/README.md)）
- ゲーム内 UI の描画 → [Engine/UI](../../Engine/UI/README.md)

Editor 層は `imgui.h`（描画 API に依存しない）だけを使う（`ImGuiRenderer.h` のコメント）。

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`ImGuiRenderer.h`](../../../../../src/Engine/Renderer/ImGui/ImGuiRenderer.h) / [`.cpp`](../../../../../src/Engine/Renderer/ImGui/ImGuiRenderer.cpp) | バックエンドのラッパー、IME の切り替え、サンプラ切り替え |
| [`ImGuiTheme.h`](../../../../../src/Engine/Renderer/ImGui/ImGuiTheme.h) / [`.cpp`](../../../../../src/Engine/Renderer/ImGui/ImGuiTheme.cpp) | 配色トークン `themeColor::*`、`ApplyEditorTheme`、`SetupEditorFonts`、見出し・等幅フォント |

## 3. 全体図

```mermaid
flowchart LR
    ed["Editor 層<br>imgui.h だけ"] --> rr["ImGuiRenderer<br>BeginFrame / EndFrame"]
    ed --> th["ImGuiTheme<br>themeColor / フォント"]
    ed -->|"ImDrawList"| pt["ImGuiDrawListSetPointSampling"]
    rr --> w32["imgui_impl_win32"]
    rr --> dx["imgui_impl_dx11"]
    dx --> gd["GraphicsDevice<br>Device / Context"]
    loop["EngineLoop"] -->|"毎フレーム"| ime["ImGuiSetGameOwnsIme"]
    ime -.->|"gGameOwnsIme"| w32
```

## 4. 主要な型

### 4.1 `ImGuiInitOptions`

| メンバー | 型 | 意味 |
|---|---|---|
| `iniPath` | `std::wstring` | 空なら ImGui 既定（作業ディレクトリ相対の `imgui.ini`）。非空なら絶対パスに固定（プロジェクト起動時は `<project>\.mye\imgui.ini`） |
| `disableIni` | `bool` | `true` でレイアウトを保存しない（プロジェクトマネージャ画面用） |
| `dpiScale` | `float` | モニタの DPI 倍率。1 を超えるとフォントとスタイル寸法を拡大する |

### 4.2 `ImGuiRenderer`

| メンバー | 型 | 意味 |
|---|---|---|
| `initialized_` | `bool` | ImGui のコンテキストがあるか |
| `hwnd_` | `void*` | `RecreateDevice` が Win32 バックエンドを繋ぎ直すためのウィンドウハンドル |
| `deviceBound_` | `bool` | DX11 バックエンドが生きているか（`ReleaseDevice` 中は偽） |
| `win32Bound_` | `bool` | Win32 バックエンドが生きているか（`Shutdown` の二重実行を防ぐ） |
| `iniPathUtf8_` | `std::string` | `io.IniFilename` は文字列を写さずポインタだけを持つので、寿命をここで保証する |

`hwnd_` を `void*` にしているので、ヘッダは `windows.h` も D3D のヘッダも含まない。

### 4.3 配色トークン `themeColor::*`

| 名前 | RGBA | 用途 |
|---|---|---|
| `Accent` | (0.34, 0.52, 0.80, 1) | 選択・フォーカス・トグル ON |
| `AccentSoft` | (0.20, 0.30, 0.47, 1) | トグル ON のボタン面 |
| `PlayAccent` | (0.78, 0.50, 0.24, 1) | Play 中、別モード系ツール ON |
| `Success` / `Warning` / `Error` | (0.45, 0.72, 0.52) / (0.83, 0.69, 0.38) / (0.82, 0.44, 0.40) | 状態の意味色 |
| `Prefab` | (0.52, 0.68, 0.90, 1) | プレハブ由来の印 |
| `BgApp` / `BgPanel` | (0.055, 0.058, 0.068) / (0.105, 0.110, 0.125) | 最奥 / パネル面 |
| `Text` / `TextDim` | (0.90, 0.91, 0.93) / (0.50, 0.52, 0.56) | 主文字 / 副文字 |
| `Border` | (1, 1, 1, 0.07) | 罫線（白 7%） |

配色ルール（ヘッダのコメント）: 有彩色は彩度 0.35〜0.60・明度 0.65〜0.85 の帯から取る。`ImVec4` のリテラルで着色せず、必ずこの表を経由する。`Accent` は選択・フォーカス・トグル ON 専用で、状態の意味色と混用しない。3D ビューポート内の描画（ギズモの軸、選択アウトライン、物理デバッグ線）は対象外。

## 5. 主要な関数

### 5.1 `bool ImGuiRenderer::Init(Win32Window& window, GraphicsDevice& device, const ImGuiInitOptions& opts)`

1. `ImGui::CreateContext`。キーボード操作とドッキングを有効にする。マルチビューポートは DX11 との組み合わせで工数が膨らむので封印している。
2. ini の置き場を設定する。
3. `StyleColorsDark` → `ApplyEditorTheme`。`SetupEditorFonts` が `false`（日本語グリフが無い）で UI 言語が日本語なら、英語へ落とす（M47a）。
4. `dpiScale > 1` なら `ScaleAllSizes(dpiScale)` と `FontScaleDpi = dpiScale`。テーマ適用より後に呼ぶ必要がある。PerMonitorV2 なので OS は拡大しない。フォントは ImGui 1.92 の動的アトラスが実寸で焼き直すので、にじまない（コメント）。
5. `ImGui_ImplWin32_Init` → `ImGui_ImplDX11_Init(device.Device(), device.Context())`。
6. `Platform_SetImeDataFn` を `SetImeDataUnlessGameOwns` に差し替える（元の関数は `gDefaultSetImeData` に控える）。
7. ウィンドウにメッセージハンドラを足す。`gGameOwnsIme` が真の間は `WM_IME_COMPOSITION` を ImGui へ渡さない。

### 5.2 `void ReleaseDevice()` / `bool RecreateDevice(GraphicsDevice& device)`

デバイス消失からの復旧（M88）で使う。`ReleaseDevice` はコンテキスト（ウィンドウ配置、スタイル、ini）を残し、`ImGui_ImplDX11_Shutdown` と `ImGui_ImplWin32_Shutdown` だけを呼ぶ。
Win32 側も畳むのは、DX11 の Shutdown が `DestroyPlatformWindows` でメインビューポートの Win32 側データも破棄するため（ヘッダのコメント）。
`RecreateDevice` は Win32 → DX11 の順に Init し直す。フォントアトラスは次の `NewFrame` で新しいデバイスへ作り直される。
呼び出し元は `EngineLoop.cpp` の `RecoverDevice`（[Device](../Device/README.md) の §6 を参照）。

### 5.3 `BeginFrame` / `EndFrame`

`BeginFrame` は `ImGui_ImplDX11_NewFrame` → `ImGui_ImplWin32_NewFrame` → `ImGui::NewFrame`。
`EndFrame` は `ImGui::Render` → `ImGui_ImplDX11_RenderDrawData`。呼ぶ前に描画先の RTV をバインドしておくこと。

### 5.4 `void ImGuiSetGameOwnsIme(bool owns)`

ファイル内の `gGameOwnsIme` を書き換える。真の間、ImGui は変換位置の設定もメッセージの処理もしない。ゲームが候補窓の位置と変換中の文字を持つので、ImGui が古い位置で上書きしたり確定文字を横取りしたりしないため。
`EngineLoop` が毎フレーム頭に呼ぶ（`EngineLoop.cpp` で確認）。メインスレッド専用。

### 5.5 `void ImGuiDrawListSetPointSampling(ImDrawList* drawList, bool point)`

描画リストに `DrawCallback_SetSamplerNearest` か `DrawCallback_SetSamplerLinear` のコールバックを積む。ドット絵の拡大表示用。
Point にしたら描き終えたところで Linear に戻すこと。戻さないと同じ描画リストの後続の画像も Point のまま描かれる。

### 5.6 フォント

| 関数 | 内容 |
|---|---|
| `SetupEditorFonts(sizePx = 16)` | ベース Segoe UI、日本語（`YuGothM.ttc` → `meiryo.ttc` → `msgothic.ttc`）をマージ、Font Awesome 6 Solid をマージ。戻り値は日本語グリフが描けるか（アイコンの成否は含めない） |
| `EditorHeadingFont()` | Segoe UI Semibold（ファイル名は `seguisb.ttf`）+ 日本語 Bold。無ければ `nullptr` |
| `EditorMonospaceFont()` | Cascadia Mono → Consolas（システムの Fonts、無ければ `%LOCALAPPDATA%\Microsoft\Windows\Fonts`）+ 日本語。無ければ `nullptr` |

見出し・等幅フォントへ渡すサイズは DPI スケール適用前の値にする。`GetFontSize()` は適用後の値なので二重にスケールされる（コメント）。

## 6. 処理の流れ

デバイス消失からの復旧での状態遷移。

```mermaid
stateDiagram-v2
    [*] --> Bound: Init 成功
    Bound --> Unbound: ReleaseDevice<br>DX11 と Win32 を Shutdown
    Unbound --> Bound: RecreateDevice<br>Win32 Init, DX11 Init
    Unbound --> Unbound: RecreateDevice 失敗
    Bound --> [*]: Shutdown<br>生きている側だけ畳む
    Unbound --> [*]: Shutdown<br>DestroyContext だけ
```

## 7. アルゴリズム解説

特筆するアルゴリズムは無い。

## 8. 前提と落とし穴

- **決定的スクリーンショットでは `dpiScale` を 1 に固定する。** 撮影サイズは論理ピクセルで決まっているので、撮った機械の DPI で絵が変わると決定的にならない（`ImGuiInitOptions` のコメント）。
- **`ScaleAllSizes` はテーマ適用の後。** 前に呼ぶとテーマが寸法を上書きする。
- `Shutdown` は、復旧の途中で止まって片方のバックエンドだけが畳まれている状態でも安全に動くよう、`deviceBound_` / `win32Bound_` を見て生きている側だけを畳む。
- ImGui のテクスチャ ID は SRV そのもの（`imgui_impl_dx11` の契約）。このため Editor 層の一部（サムネイル、プレビュー）は `tools/check_rules.ps1` 規則 16 の許可リストに入っている（[Device](../Device/README.md) の §8 を参照）。
- `SetupEditorFonts` は `ImGui::CreateContext` の後、最初の `BeginFrame` の前に 1 回だけ呼ぶ。

## 9. テスト

このフォルダに SelfTest は無い。復旧時の繋ぎ直しは、デバイス消失の疑似発生（`--simulate-device-lost-frames` など）で `RecoverDevice` 全体として確かめる（[Device](../Device/README.md) の §9）。

## 10. 関連

- [Renderer/Device](../Device/README.md) — `GraphicsDevice`、デバイス消失からの復旧
- [Engine/UI](../../Engine/UI/README.md) — ゲーム内 UI と InputField の IME
- [Editor](../../../Editor/README.md)
- [engine_spec.md](../../../../../engine_spec.md) §6.3
