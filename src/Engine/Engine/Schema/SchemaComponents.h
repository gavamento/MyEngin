#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace mye {

// スキーマ由来の動的コンポーネント登録 (M48j)。
// 背景: docs/history/engine-core.md「SchemaComponents.h / SchemaCodegen.h — スキーマ型の契約の補足」
//
// `assets\schemas\*.component.schema.json` を読んで `ComponentRegistry` に型を足す
// (C++ の struct を書かずにゲーム固有データを定義する入口。Inspector / シーン JSON / ワールドハッシュ /
// AddComponentByName は FieldDesc ジェネリックなのでそのまま効く)。
//
// ★決定論の契約 (崩れるとリプレイが壊れる):
//   - 登録順は assets ルートからの相対パス昇順 (ディレクトリ走査順は OS 依存なので明示ソートする)
//   - 呼ぶ位置は組込みコンポーネント登録後・ScriptHost の DLL ロード前の 1 箇所だけ
//     (スキーマ型が「組込み群」と「スクリプト群」の間の連続ブロックになり、エンティティ内の相対順が変わらない)
//   - 既に同名の型があるなら登録しない (ComponentRegistry::Register は nameHash 一致で既存 TypeId を
//     黙って返すので、素通しするとサイズの違う別物に化ける)
//
// 制限: ホットリロードなし (起動時 1 回)。スクリプトからは汎用フィールド ABI (MyeSetComponentField 系) で
// 読み書きでき、型付きアクセサは SchemaCodegen (M50d) が生成する
namespace schema {

// 1 プロセスで登録できるスキーマ型の上限 (construct 関数ポインタのサムネイル数)
inline constexpr size_t kMaxSchemaComponents = 64;

// assetsRoot\schemas\**\*.component.schema.json を登録する。戻り値 = 登録できた型数。
// 冪等: 既に登録済みの名前は読み飛ばすので、二重呼び出しで型が増えることはない
size_t RegisterSchemaComponents(const std::wstring& assetsRoot);

// 上と同じだが走査対象ディレクトリを直接指定する (selftest 用)
size_t RegisterSchemaComponentsFrom(const std::wstring& schemaDir);

// このプロセスでスキーマから登録された型の TypeId (登録順 = 相対パス昇順)。
// codegen (SchemaCodegen) が「レジストリのどれがスキーマ型か」を知る唯一の入口
const std::vector<uint32_t>& RegisteredSchemaTypeIds();

} // namespace schema
} // namespace mye
