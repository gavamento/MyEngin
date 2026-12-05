#pragma once

namespace mye {

// 物理マテリアル資産 (.physmat.json、M59a1) のヘッドレス回帰テスト。
//
// このテストが守っている不変量:
//   - ClassifyPath が ".physmat.json" を PhysMat に分類し、Material に誤爆しない
//   - FromJson が種別キー ("physmat") の無い JSON を拒否する
//   - Sanitize が NaN / 負値 / 範囲外を止める (結合則に NaN が入るとワールドハッシュが割れる。唯一の防波堤)
//   - ToJson → FromJson がビット同一で往復する
//   - Enumerate が名前昇順 (規則 7)
//   - physmat::Resolve が未接続 / null ID で nullptr を返す
// 背景: docs/history/physics-replay.md「Physics/Rigid/PhysMatSelfTest.cpp — 前方互換読みと Sanitize の理由」
bool RunPhysMatSelfTest();

} // namespace mye
