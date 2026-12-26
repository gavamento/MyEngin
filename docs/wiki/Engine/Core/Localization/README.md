# Core/Localization — UI 文字列の翻訳表と `Tr()`

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/Core/Localization/`](../../../../../src/Engine/Core/Localization/) |
| 層 | Core |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §11.2（規則 10）、[AGENTS.md](../../../../../AGENTS.md) §4.3 |
| 確認したコミット | `2863e97` |

## 1. 役割

エディタ UI の文字列を英語と日本語で持ち、現在の言語の文字列を `Tr(StrId)` で返す（M47）。

次は受け持たない。

- 言語設定の保存と読み込み、起動引数による切り替え → Editor（`EditorMain.cpp`、`EditorApp.cpp`）
- 書式付き文字列の組み立て → `Format`（[Core/Util](../Util/README.md)）
- ゲーム内のテキストの翻訳。この表はエディタ UI 用である（`Localization.h` 冒頭のコメント）

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`LocalizationTable.inl`](../../../../../src/Engine/Core/Localization/LocalizationTable.inl) | 文字列の唯一の情報源。1 行 1 文字列で `MYE_STR(id, en, ja)` を並べる。確認時点で `MYE_STR` で始まる行は 3143 行 |
| [`Localization.h`](../../../../../src/Engine/Core/Localization/Localization.h) / [`.cpp`](../../../../../src/Engine/Core/Localization/Localization.cpp) | `Lang`、`StrId`、`Tr`、`TrIn`、`SetLanguage` など |
| [`LocalizationSelfTest.h`](../../../../../src/Engine/Core/Localization/LocalizationSelfTest.h) / [`.cpp`](../../../../../src/Engine/Core/Localization/LocalizationSelfTest.cpp) | 表の整合と言語切り替えの回帰テスト |

## 3. 全体図

同じ `.inl` を 3 回 `#include` し、そのたびに `MYE_STR` の定義を変えて、列挙子と 2 本の配列を作る（X マクロ）。

```mermaid
flowchart LR
    INL["LocalizationTable.inl<br>MYE_STR(id, en, ja)"]
    E["enum class StrId<br>(Localization.h)"]
    EN["kEn[]<br>(Localization.cpp)"]
    JA["kJa[]<br>(Localization.cpp)"]
    G["g_table<br>atomic"]
    TR["Tr(id)"]
    TRIN["TrIn(lang, id)"]
    SL["SetLanguage(lang)"]
    INL -->|"id,"| E
    INL -->|"en,"| EN
    INL -->|"ja,"| JA
    SL --> G
    EN --> G
    JA --> G
    G --> TR
    EN --> TRIN
    JA --> TRIN
```

## 4. 主要な型

| 型 | 値 | 意味 |
|---|---|---|
| `Lang`（`uint8_t`） | `Ja` = 0（既定）、`En` = 1 | UI の言語 |
| `StrId`（`uint16_t`） | `.inl` の行順に 0 から。末尾に `Count` | 文字列の ID |

`Localization.cpp` の匿名名前空間の状態は次のとおり。

| 名前 | 型 | 意味 |
|---|---|---|
| `kEn`, `kJa` | `constexpr const char*[]` | 2 言語の表 |
| `kCount` | `constexpr size_t` | `StrId::Count` |
| `g_table` | `std::atomic<const char* const*>` | 現在の表。既定 `kJa` |
| `g_lang` | `std::atomic<Lang>` | 現在の言語。既定 `Lang::Ja` |

`static_assert` で、両方の表の要素数が `StrId::Count` と一致することを確かめる。

### 表の書式

```cpp
MYE_STR(Win_Hierarchy,        "Hierarchy###Hierarchy",                 "ヒエラルキー###Hierarchy")
MYE_STR(Win_Inspector,        "Inspector###Inspector",                 "インスペクター###Inspector")
```

`ja` を書き忘れるとマクロの引数が足りずにコンパイルエラーになる。片方だけ書き足すことが構文的にできないので、訳抜けはコンパイル時に見つかる。

## 5. 主要な関数

| 関数 | 入力 → 処理 → 出力 | 呼び出し元 |
|---|---|---|
| `Tr(id)` | 範囲外なら `"?"`。他は `g_table` の `id` 番目 | Editor 全体 |
| `TrIn(lang, id)` | 現在の言語によらず指定言語の文字列。範囲外は `"?"` | 自動化モードなど言語に依存しない出力が要る箇所、`UpdateWindowSelfTest.cpp` |
| `SetLanguage(lang)` | `g_lang` と `g_table` を書き換える | `EditorMain.cpp`（起動時）、`EditorApp.cpp`（設定変更） |
| `CurrentLanguage()` | `g_lang` を読む | Editor |
| `LangToString(lang)` / `LangFromString(s)` | `"en"` / `"ja"`。未知の文字列は `Lang::Ja` | 設定ファイル |

ImGui は毎フレームすべての文字列を出し直すので、`SetLanguage` は次のフレームから反映される。

## 6. 処理の流れ

ウィンドウ名は `表示名###安定ID` の形にする。ImGui の `ImHashStr` は `###` でハッシュをシードに戻すので、表示名だけが変わって ID は変わらない。よって言語を切り替えても、ドッキング配置（`imgui.ini`）とパネルの開閉状態が保たれる。

```mermaid
sequenceDiagram
    participant U as "設定画面"
    participant L as "Localization"
    participant I as "ImGui"
    U->>L: SetLanguage(Lang::En)
    L->>L: g_table = kEn
    Note over I: 次のフレーム
    I->>L: Tr(StrId::Win_Hierarchy)
    L-->>I: "Hierarchy###Hierarchy"
    I->>I: ID は "###" 以降で決まる（変化なし）
```

## 7. アルゴリズム解説

### 検査の仕組み

表の規約は `.inl` 冒頭に書かれ、`tools/check_rules.ps1` の規則 10 と `LocalizationSelfTest.cpp` の両方が機械的に確かめる。

| 規約 | 理由（ソースのコメント） | `check_rules.ps1` | SelfTest |
|---|---|---|---|
| en と ja を空にしない | — | 10-b | ○ |
| `###` 以降が en と ja で完全一致 | `imgui.ini`、`DockBuilderDockWindow`、レイアウトの `panels.json` がこの文字列で参照する | 10-b | ○ |
| `###` 以降が表の中で一意 | ウィンドウ ID の衝突防止 | 10-b | ○ |
| 変換指定子の並びが en と ja で一致 | MSVC の printf は POSIX の位置指定（`%1$s`）に対応しないので、言語で語順を変えられない | 10-b | ○ |
| `Tr()` を printf 系の唯一の引数にしない | 訳文中の `%` が変換指定子として解釈される | 10-a（`ImGui::Text` 系、`SetTooltip`、`TextColored`、`MYE_LOG_*` を正規表現で検出） | — |

SelfTest の `FormatSpecs` は、`%` から始まり、フラグと幅（`-+ #0123456789.*`）、長さ修飾子（`h`、`l`、`z`、`j`、`t`、`L`、`I64` など）を読み、変換文字までを 1 つの指定子として取り出す。`%%` は飛ばす。en と ja の指定子の列を比べる。計算量は表の総文字数に比例する。

`check_rules.ps1` 10-a は、可変引数を伴う `Text(Tr(x), a, b)` を許す。訳文自体が書式という正当な使い方で、指定子の並びは 10-b が確かめているからである。

## 8. 前提と落とし穴

- **`Tr()` の戻り値を printf 系の書式引数に渡さない。** `TextUnformatted(Tr(X))` か `Text("%s", Tr(X))` を使う。ログも `MYE_LOG_X("%s", Tr(x))` とする（AGENTS.md §4.3）。
- **`###` の右辺を変えない。** ウィンドウ名の ID は既存の英語名と 1 バイトも違えてはならない。
- **`g_table` と `g_lang` は atomic。** `FileWatcher` のワーカースレッドから `MYE_LOG_*` を通して読まれうるためとコメントにある。ただし 2 つは別々に書くので、切り替えの瞬間に食い違って見えることはありうる（コードから読み取れる性質）。
- **`StrId` の値は `.inl` の行順で決まる。** 行を並べ替えると値が変わる。`StrId` の値をファイルに保存している箇所は確認していない（未確認）。
- **シミュレーションの判断に使わない。** 言語はエディタ UI の状態である。

## 9. テスト

[`LocalizationSelfTest.cpp`](../../../../../src/Engine/Core/Localization/LocalizationSelfTest.cpp) の `RunLocalizationSelfTest` が次を確かめる。

| 項目 | 固定している性質 |
|---|---|
| 非空 | 全項目が en と ja の両方で空でない |
| `###` の一致 | ID 部が en と ja で一致する |
| `###` の一意 | ID 部が表の中で重複しない |
| 変換指定子 | 指定子の並びが en と ja で一致する |
| 言語切り替え | `SetLanguage` で `Tr()` の結果が変わる。`CurrentLanguage` が追従する。`LangFromString(LangToString(x))` で往復する |
| UTF-8 の切り詰め | `utf8::CopyTruncated` がマルチバイト列を割らない。`nullptr` を渡すと 0 を返し空文字列にする |

テストの終わりに、テスト前の言語（`saved`）へ戻す。

## 10. 関連

- [Core/Util](../Util/README.md) — `Format`、`utf8::CopyTruncated`
- [Editor](../../../Editor/README.md) — UI 全般
- [`tools/check_rules.ps1`](../../../../../tools/check_rules.ps1) 規則 10
- [Core](../README.md)
