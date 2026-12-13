#pragma once

namespace mye {

// ゲーム内 UI のヘッドレス回帰テスト (M21)。D3D/ウィンドウ不要。
// アンカー解決 (9-grid → 画面基準点) の純関数を検証する。全 PASS で true。
bool RunUISelfTest();

// M75g: Scrollbar / ScrollRect / Dropdown (UIScrollSelfTest.cpp)。RunUISelfTest の末尾から呼ぶ
bool RunUIScrollSelfTest();

// M111c: RectToTransform と Rect Tool のドラッグ計算 (UIRectEditSelfTest.cpp)。RunUISelfTest の末尾から呼ぶ
bool RunUIRectEditSelfTest();

// M111g: UITextStyle・共通組版・導出送り幅・フォントの fingerprint (UITextSelfTest.cpp)。RunUISelfTest の末尾から呼ぶ
bool RunUITextSelfTest();

// M111k: InputField の編集規則・表示の配置・Create 構成 (UIInputFieldSelfTest.cpp)。RunUISelfTest の末尾から呼ぶ
bool RunUIInputFieldSelfTest();

// M111n: UIEvents の発火と GetInputText / SetInputText / UIEditingInput (UIEventsSelfTest.cpp)。RunUISelfTest の末尾から呼ぶ
bool RunUIEventsSelfTest();

} // namespace mye
