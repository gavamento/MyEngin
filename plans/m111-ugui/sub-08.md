# sub-08: 文字の太字・字間・行間・縁取り・影

- 依存: sub-07
- 状態: 未着手
- 往復: 0

## やること
spec 4.1 B の「太字」「字間・行間」「縁取り・影」。

0. (sub-07 round 1 からの持ち越し。spec 7. R3 と 8. の変更履歴を参照) シーンを読み込んだときの先焼き。
   - World が入れ替わった (シーンを読み込んだ) ときに、その World にある UITextStyle 付きの要素の文字を、1 フレームの上限 (24) を無視してその場で全部 SDF アトラスへ焼く。
   - 以後に新しく現れた文字だけを、今どおり 1 フレーム 24 の上限で焼く。
   - 確認:
     - `--ui-text-demo` の 1 フレーム目から、文字が欠けずに出ていること (frame 1 と frame 10 の絵が同じ)。
     - 先焼きにかかった時間 (Release / Debug) を SELF_EVAL に書く。
     - golden の撮影フレームを他のシーンと同じ 3 に戻してよい (戻したら ui_text を撮り直す)。

1. 組版関数に太字 (送り幅 + 行高の 5/100、仮置き)・字間 (`characterSpacing/100 × 行高` を各文字に、行幅の計測では行末の 1 回分を引く)・行間 (`lineSpacing/100 × 行高`、行送りは 0 未満にしない) を入れる。sim の Measure も同じ関数なので自動的に一致する。
2. SDF シェーダ: 太字 = しきい値を下げる (仮置き 0.15 spread 相当)、縁取り = 色・幅 (キャンバス単位 → SDF の距離へ換算、spread × 倍率で上限)、影 (underlay) = 色・オフセット・ぼかし。1 回の描画で 影 → 縁取り → 本体 を合成。グリフの四角形を縁取り幅・影のずれ・ぼかしの分だけ広げる。頂点に書式の値を載せる (新経路専用の頂点形式、旧経路の UIVertex は変えない)。
3. 内蔵 8x8 (ビットマップ): 縁取り = 8 方向 (±w) の複写を本体の下、影 = 1 枚の複写、太字 = 横 1 グリフ px (× 倍率) ずらしの重ね描き + 送り幅 +1 グリフ px。ぼかしは無視。
4. Inspector: 縁取り幅の上限をツールチップで (SDF のとき)。`bool` の項目が off のときは関連フィールドを無効表示。
5. `--ui-text-demo` に見本を積み増し (大見出しに縁取り + 影、太字と通常の対比、字間・行間の違い)。`ui_text` golden を更新。

## やらないこと (このサブでは)
- 画像 (panel) への縁取り・影。斜体。

## 触る場所 (planner の見立て)
- sub-07 の組版関数、`assets/shaders/ui_sdf.hlsl`、UIRenderer の新経路、`InspectorWindow.cpp`、`LocalizationTable.inl`、ショーケース、`tests/golden/ui_text.png`

## 受け入れ条件 (このサブ)
spec 5. の 21, 24, 27。
1. gold0 / `ui_widgets` maxDiff 0。
2. 組版の一致 selftest に太字・字間・行間 (負値を含む) を追加。
3. SDF と内蔵 8x8 の両方で、縁取り・影・太字・字間・行間が効いた絵 (内蔵は `--font-embedded` の既定フォント要素で)。
4. `ui_text` golden 更新、`replay_verify` PASS、`check_rules`、ビルド 0 警告。

## 検証コマンド
- ビルド Debug / Release、`--selftest` (UI 系)、`check_rules`、`tools\shot_verify.bat`、`tools\replay_verify.bat`

## 実装メモ (coder が追記)

## フィードバック履歴
