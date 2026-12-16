# Schema — JSON スキーマからのコンポーネント登録とコード生成

| 項目 | 内容 |
|---|---|
| 対象フォルダ | [`src/Engine/Engine/Schema/`](../../../../../src/Engine/Engine/Schema/) |
| 層 | Engine |
| 行数 | 約 1,500 行 |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §5 |
| 確認したコミット | `2863e97` |

## 1. 役割

C++ の struct を書かずにゲーム固有のデータ型を定義する入口（M48j）。`assets\schemas\**\*.component.schema.json` を読み、`ComponentRegistry` に動的コンポーネントとして登録する。Inspector、シーン JSON、ワールドハッシュ、`AddComponentByName` は `FieldDesc` で汎用に動くので、そのまま効く。スクリプトからは汎用フィールド ABI（`MyeSetComponentField` 系）で読み書きでき、型付きのアクセサは `SchemaCodegen`（M50d）が生成する。

## 2. 構成ファイル

| ファイル | 内容 |
|---|---|
| [`SchemaComponents.h`](../../../../../src/Engine/Engine/Schema/SchemaComponents.h) / [`SchemaComponents.cpp`](../../../../../src/Engine/Engine/Schema/SchemaComponents.cpp) | `RegisterSchemaComponents`、型表、レイアウト計算、既定値 |
| [`SchemaCodegen.h`](../../../../../src/Engine/Engine/Schema/SchemaCodegen.h) / [`SchemaCodegen.cpp`](../../../../../src/Engine/Engine/Schema/SchemaCodegen.cpp) | C++ ヘッダと C# ソースの生成 |
| [`SchemaSelfTest.h`](../../../../../src/Engine/Engine/Schema/SchemaSelfTest.h) / [`SchemaSelfTest.cpp`](../../../../../src/Engine/Engine/Schema/SchemaSelfTest.cpp) | 回帰テスト（Fast 層 `schema`） |

## 3. 全体図

```mermaid
flowchart LR
    J["assets\\schemas\\**\\*.component.schema.json"] --> R["RegisterSchemaComponents<br>パス昇順"]
    R --> CR["ComponentRegistry<br>FieldDesc"]
    CR --> M["BuildCodegenModel"]
    M --> H["EmitCppHeader<br>SchemaComponents.gen.h"]
    M --> CS["EmitCSharpSource<br>Schema.gen.cs"]
    H --> WI["WriteIfChanged"]
    CS --> WI
```

## 4. 登録（SchemaComponents）

### 4.1 決定論の契約

`SchemaComponents.h` の★:

- 登録順は assets ルートからの相対パスの昇順（ディレクトリ走査順は OS 依存なので明示的にソートする）。
- 呼ぶ位置は、組込みコンポーネントの登録後・`ScriptHost` の DLL ロード前の 1 か所だけ（`SimInit` の `LoadGameLogic`）。スキーマ型が組込み群とスクリプト群の間の連続ブロックになり、TypeId が安定する。
- 同名の型が既にあれば登録しない。`ComponentRegistry::Register` は nameHash が一致すると既存の TypeId を黙って返すので、素通しするとサイズの違う別物に化ける。

制限: ホットリロードなし（起動時 1 回）。登録上限は `kMaxSchemaComponents = 64`（construct 関数ポインタのサムネイル `SchemaCtor<I>` の数）。

### 4.2 フィールド型

| JSON の型名 | `FieldType` | アラインメント |
|---|---|---|
| `Float` / `Int32` / `UInt32` | 同名 | 4 |
| `UInt64` / `AssetRef` | 同名 | 8 |
| `Bool` | Bool | 1 |
| `Float2` / `Float3` / `Float4` | 同名 | 4 |
| `Quat` | Quat | 4（既定 w = 1） |
| `Color` | Color | 4（既定 1） |
| `EntityRef` | EntityRef | 8（既定 null） |
| `String64` / `String256` | 同名 | 1（末尾ゼロ埋め） |
| `Float4x4` | Float4x4 | 4（既定 単位行列） |

フィールドは宣言順に自然アラインメントで並べる。construct は既定値のブロブを `memcpy` する。登録に必要な項目は `componentSchema: 1`、`id != 0`、`name`。

### 4.3 関数

| 関数 | 説明 |
|---|---|
| `RegisterSchemaComponents(assetsRoot)` | 戻り値 = 登録できた型数。冪等 |
| `RegisterSchemaComponentsFrom(schemaDir)` | ディレクトリを直接指定（selftest 用） |
| `RegisteredSchemaTypeIds()` | スキーマ由来の TypeId の列（登録順）。codegen の唯一の入口 |

## 5. コード生成（SchemaCodegen）

入力は実行時のレジストリで、JSON は再パースしない（offset / size はランタイムが実際に使う値。ずれの検査は生成物内の `static_assert`）。

生成物の契約（`SchemaCodegen.h`）:

- nameHash（FNV-1a、`HashStr` と同じ定数）は焼いてよい。TypeId は絶対に焼かない（登録順に依存し、スキーマの増減で全部ずれる）。
- 生成物はエンジンのヘッダを include しない（`Shared/ScriptAPI.h` だけ）。
- 生成するだけでは挙動は変わらない。

| 関数 | 入力 → 処理 → 出力 |
|---|---|
| `BuildCodegenModel()` | レジストリ → 識別子として不正な名前、フィールドの nameHash やアクセサ名の衝突がある型を警告して丸ごと落とす → `CodegenComponent` の列 |
| `EmitCppHeader(model)` | レイアウトのミラー struct、nameHash 定数、型付きアクセサ、`static_assert` → `<project>\cache\Generated\SchemaComponents.gen.h` の中身 |
| `EmitCSharpSource(model)` | 静的クラス、定数、型付きアクセサ → `Schema.gen.cs` の中身。`MyeScript` 非派生なので型登録に影響しない |
| `WriteIfChanged(path, content)` | 内容が同じなら書かない（FileWatcher と .meta 生成の空騒ぎを防ぐ） |
| `WriteCSharpBindings(assetsRoot)` | `assets\scripts\Generated\Schema.gen.cs` へ。スキーマ 0 件で既存ファイルも無ければ何も作らない |

`WriteCSharpBindings` の呼び出し元は `EngineLoop.cpp`、Editor の `AssetOps.cpp`、`BuildSettingsWindow.cpp`。

## 6. 前提と落とし穴

- **スキーマの追加・削除は TypeId をずらす。** 生成物に TypeId を書かないのはこのため。.rep は同じスキーマ集合でしか再生できない。
- **半端な生成をしない。** 衝突のある型は丸ごと落とす（静かに別フィールドを読むより安全）。
- **スキーマのホットリロードは無い。** 変更はエンジンの再起動で反映される。

## 7. テスト

`SchemaSelfTest.cpp` の項目: 正しいスキーマ 2 件の登録、拒否されるスキーマ、レイアウト、既定値の ECS 往復、ハッシュの被覆と保存の往復、冪等性、汎用フィールド ABI v11、String64 の末尾ゼロ埋め、非所持と NoHash の遮断、codegen のミラー、M70d のメタデータ（`FieldDescFromScriptField`）、角度ヘルパ。

## 8. 未確認・仕様との差

- `SchemaCodegen.h` のコメントは根拠として「ADR-011」を挙げるが、`docs/adr/` の ADR-011 のファイル名は `ADR-011-compose-assets.md` である。中身の対応は確認していない。

## 9. 関連

- [Script](../Script/README.md)、[HotReload](../HotReload/README.md)、[Loop の HeadlessSimとSimInit.md](../Loop/HeadlessSimとSimInit.md)
