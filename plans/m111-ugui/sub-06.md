# sub-06: GameView の解像度プリセット (固定解像度・縦持ち・ユーザー定義)

- 依存: なし
- 状態: 未着手
- 往復: 0

## やること
spec 4.1「A7. GameView の解像度プリセット」。

1. `kAspects` (`GameViewWindow.cpp:140-142`) を、種類 (Free / 比率 / 固定解像度) を持つプリセットの表に置き換える。組み込みの並びは spec 4.1 A7 のとおり。コンボの中は区切り線で「比率」「固定解像度」「ユーザー定義」を分ける。
2. 比率: 今と同じ (表示寸法に縦横比を合わせて黒帯、RT = 表示寸法)。固定解像度: RT = その寸法 (`desiredW_/H_`)、表示はパネルに縦横比を保って収める。拡大しない (パネルより小さければ等倍で中央)。縮小しているときだけタイトル行に「縮小 0.50x」(Tr、書式は `%.2fx`)。
3. マウス: `gameArea_` (InputRect) は**表示領域**のまま (`RebaseSurfaceToArea` で surf = 表示 px)。キャンバスは縦横比だけで決まるのでヒットは表示と一致する — それを確認する。
4. ユーザー定義: 「追加...」で小さなポップアップ (名前・種類・幅・高さ、幅高さは 1..8192)、選択中のユーザー定義に「削除」。
5. `EditorSettings` に選択 (組み込みは安定した ID 文字列、ユーザー定義は名前) とユーザー定義の一覧を保存・起動時に復元。`GameViewWindow::OnImGui` は今 settings を受け取らない (`EditorApp.cpp:1062`) ので渡す口を作る。
6. 選択が変わったら sub-01 の板の縦横比が追従する (RT 寸法の共有経由。sub-01 より先に実装した場合は何もしない)。

## やらないこと (このサブでは)
- 倍率スライダ (Unity の Scale)、Low Resolution Aspect Ratios、端末の安全領域。

## 触る場所 (planner の見立て)
- `src/Editor/Windows/Scene/GameViewWindow.h/.cpp` (cpp:140-171 の比率と黒帯、cpp:190 の InvisibleButton、cpp:232-258 の gameArea_)
- `src/Editor/EditorSettings.h/.cpp`、`src/Editor/EditorApp.cpp`
- `LocalizationTable.inl`

## 受け入れ条件 (このサブ)
spec 5. の 19〜20。
1. コンボの絵 (ja / en)、1920x1080 固定で縮小表示の絵と倍率表示、1080x1920 の縦長の絵、ユーザー定義の追加後の再起動で残る。
2. 固定解像度 (縮小表示) で `--ui-demo` の Toggle を押して当たる (実操作か、合成入力の一時プローブで `UIInteractionState.hovered` を表示位置と照合)。
3. `check_rules` / ビルド 0 警告。sim は触らない (replay は不要)。

## 検証コマンド
- ビルド Debug / Release、`check_rules`、一時プローブ + `--screenshot` (★エディタの窓付き起動はリポジトリ外の作業ディレクトリで)

## 実装メモ (coder が追記)

## フィードバック履歴
