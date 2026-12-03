//====================================================================================
//                          FeelMonitorWindow.h
//  MyEngin/ 秋田蓮音                                                       11/04/2026
//                                          手触りモニタ (M94i、ADR-035): 再生中の手触り・時間効果・先行入力の観測と、留めた欄の調整
//====================================================================================
#pragma once
#include <cstdint>
#include <string>
#include <utility>

#include "Editor/Asset/ScriptSourceLocator.h" // ScriptFieldSourceRequest (留めた欄の Shift+クリック)

namespace mye {

struct EngineContext;
struct EditorSettings;
struct FieldDesc;
struct Selection;
class UndoStack;

// Inspector の「手触りモニタに追加」が出す依頼 (どのエンティティの、どのコンポーネントの、どの欄か)
struct FeelPinRequest {
    uint64_t fileId = 0;
    std::string component;
    std::string field;
};

// 調整欄へ留められる欄か: 編集できて表示される数値・真偽・色。参照・文字列・回転は Inspector 固有の編集 UI を持つので対象外
bool IsFeelPinnable(const FieldDesc& field);

// 留めた欄を個人設定へ足して保存する。同じシーンの同じ欄が既にあれば何もせず false
bool AddFeelPin(EditorSettings& settings, const std::string& sceneKey, const FeelPinRequest& request);

// 何が・いつ鳴って・いま何を出しているかを 1 枚で見る (AGENTS 3.2 の観測可能性)。
//   - 時間効果: ヒットストップの残り、スローの速さと残り、この tick の実効の速さ
//   - 再生中の手触り: スロットごとの名前 (プリセット名 / コード)・強さ・経過 / 持続・チャネル
//   - いまの出力: カメラのずらし・回転・FOV、振動、画面効果 (最新 tick の値)
//   - 先行入力: bufferTicks を持つアクションの窓 (レーン 0)
//   - 調整: Inspector から留めた欄 (EditorSettings::feelPins) を、エンティティを選び直さずにここで編集する
// 観測の節は読むだけで sim の状態は書かない。書くのは 2 つ:
//   - 調整の節。Inspector の欄と同じくコンポーネントを直接書き、ドラッグ 1 回を 1 つの Undo にまとめる
//     (Play 中の編集が Stop で巻き戻るのも Inspector と同じ)
//   - 「エディタでは揺れを切る」(EditorSettings の個人設定。描画だけに効き、EditorApp が毎フレーム
//     EngineContext::feelMuteCamera へ写す)
class FeelMonitorWindow {
public:
    bool open = false;
    // sceneKey: いま開いている文書 (シーンか編集中のアクター) のパス。留めた欄のうちこの文書のものだけを出す
    void OnImGui(EngineContext& ctx, EditorSettings& settings, Selection& selection, UndoStack& undo,
                 const std::string& sceneKey);

    // 留めた C++ スクリプトの欄の名前が Shift+クリックされていれば、その依頼を out へ移して true。
    // EditorApp が宣言位置を探して外部エディタで開く (InspectorWindow::TakePendingOpenFieldSource と同じ受け渡し)
    bool TakePendingOpenFieldSource(ScriptFieldSourceRequest& out)
    {
        if (pendingFieldSource_.component.empty()) {
            return false;
        }
        out = std::move(pendingFieldSource_);
        pendingFieldSource_ = ScriptFieldSourceRequest{};
        return true;
    }

private:
    void DrawTuning(EngineContext& ctx, EditorSettings& settings, Selection& selection, UndoStack& undo,
                    const std::string& sceneKey);

    ScriptFieldSourceRequest pendingFieldSource_; // component が空 = なし
};

} // namespace mye
