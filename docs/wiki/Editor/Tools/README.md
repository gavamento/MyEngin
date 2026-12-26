# Editor/Tools

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Editor/Tools/`](../../../../src/Editor/Tools/) の直下 (子フォルダは別ページ) |
| 層 | Editor |
| 関連する仕様 | [ADR-020](../../../adr/ADR-020-deep-modal.md)、[ADR-021](../../../adr/ADR-021-fracture-destruction.md)、[ADR-023](../../../adr/ADR-023-navmesh.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

エディタの窓から切り離した「道具」を置くフォルダである。中身は互いに独立していて、次の 4 種類に分けられる。

| 種類 | 内容 | 詳細ページ |
|---|---|---|
| 非同期ベイクと結果の確定 | 破片 (`.mfrac`) とナビメッシュ (`.mnav`) をワーカースレッドで焼き、メインスレッドで保存・登録・Undo 記録する | [非同期ベイク.md](非同期ベイク.md) |
| ヘッドレス CLI | `--modal-voxelize`、`--modal-bake`、`--dump-index`。ウィンドウも D3D も作らない | [ヘッドレスCLI.md](ヘッドレスCLI.md) |
| 外部 IDE の起動 | Visual Studio をソリューションごと開き、指定行へ移動する。`vswhere` の実行も持つ | [VisualStudioLauncher.md](VisualStudioLauncher.md) |
| 巡回ルート編集 | `PatrolRouteComponent` の点の編集関数 | このページの 5 節 |

焼きのアルゴリズム本体は Engine 層にある。このフォルダはスレッドの境界、ファイル保存、Undo の記録を受け持つ。
ボタンやギズモの UI は [Editor/Windows](../Windows/README.md) の `InspectorWindow` と `SceneViewWindow` が持つ。

### 子フォルダ

| フォルダ | 内容 |
|---|---|
| [Browser/](Browser/README.md) | エディタ内のブラウザ窓の下回り |
| [GameLift/](GameLift/README.md) | GameLift 向けのサーバ版の組み立てと AWS CLI 呼び出し |
| [Terminal/](Terminal/README.md) | 統合ターミナル (ConPTY と libvterm) |

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`EngineIndexDump.h`](../../../../src/Editor/Tools/EngineIndexDump.h) / [`.cpp`](../../../../src/Editor/Tools/EngineIndexDump.cpp) | 組み込み型と CLI 表を JSON にする (`--dump-index`) |
| [`EngineIndexDumpSelfTest.h`](../../../../src/Editor/Tools/EngineIndexDumpSelfTest.h) / [`.cpp`](../../../../src/Editor/Tools/EngineIndexDumpSelfTest.cpp) | 索引ダンプの回帰テスト |
| [`FractureBakeService.h`](../../../../src/Editor/Tools/FractureBakeService.h) / [`.cpp`](../../../../src/Editor/Tools/FractureBakeService.cpp) | 破片焼きの非同期ワーカー |
| [`FractureBakeCommit.h`](../../../../src/Editor/Tools/FractureBakeCommit.h) / [`.cpp`](../../../../src/Editor/Tools/FractureBakeCommit.cpp) | 焼き結果の保存・登録・Undo |
| [`FractureEditorSelfTest.h`](../../../../src/Editor/Tools/FractureEditorSelfTest.h) / [`.cpp`](../../../../src/Editor/Tools/FractureEditorSelfTest.cpp) | 破壊物のエディタ側の回帰テスト |
| [`ModalTools.h`](../../../../src/Editor/Tools/ModalTools.h) / [`.cpp`](../../../../src/Editor/Tools/ModalTools.cpp) | Deep-Modal のボクセル化と一括ベイクの CLI |
| [`NavBakeService.h`](../../../../src/Editor/Tools/NavBakeService.h) / [`.cpp`](../../../../src/Editor/Tools/NavBakeService.cpp) | ナビメッシュ・ベイクの非同期ワーカー |
| [`NavBakeCommit.h`](../../../../src/Editor/Tools/NavBakeCommit.h) / [`.cpp`](../../../../src/Editor/Tools/NavBakeCommit.cpp) | `.mnav` の保存と参照の設定・解除 |
| [`NavEditorSelfTest.h`](../../../../src/Editor/Tools/NavEditorSelfTest.h) / [`.cpp`](../../../../src/Editor/Tools/NavEditorSelfTest.cpp) | ナビのエディタ側の回帰テスト |
| [`PatrolRouteEdit.h`](../../../../src/Editor/Tools/PatrolRouteEdit.h) / [`.cpp`](../../../../src/Editor/Tools/PatrolRouteEdit.cpp) | 巡回ルートの点の編集 |
| [`PatrolRouteEditSelfTest.h`](../../../../src/Editor/Tools/PatrolRouteEditSelfTest.h) / [`.cpp`](../../../../src/Editor/Tools/PatrolRouteEditSelfTest.cpp) | 点の編集と Undo の回帰テスト |
| [`VisualStudioLauncher.h`](../../../../src/Editor/Tools/VisualStudioLauncher.h) / [`.cpp`](../../../../src/Editor/Tools/VisualStudioLauncher.cpp) | Visual Studio の起動と DTE 操作、`vswhere` |

## 3. 全体図

```mermaid
flowchart LR
    INS["InspectorWindow"] --> FBS["FractureBakeService"]
    INS --> NBS["NavBakeService"]
    INS --> FBC["CommitFractureBake"]
    INS --> NBC["CommitNavBake"]
    INS --> PRE["PatrolRouteEdit"]
    SV["SceneViewWindow"] --> PRE
    APP["EditorApp"] --> VSL["VisualStudioLauncher"]
    MAIN["EditorMain (CLI)"] --> MOD["modaltools"]
    MAIN --> IDX["EngineIndexDump"]
    TERM["Terminal/"] --> VSL
    FBS --> ENG["Engine 層の焼き関数"]
    NBS --> ENG
```

## 4. 前提と落とし穴 (フォルダ共通)

- ワーカースレッドは `World`、ImGui、資産ライブラリに触れない。入力はメインスレッドでコピーしてから渡す。
- 結果の確定はメインスレッドで行う。Undo の記録中 (`UndoStack::IsRecording()` が真) は確定を持ち越す。`BeginRecord` が進行中の記録を捨てるためである。
- `.mfrac` と `.mnav` は、`.meta` を確定させて GUID を得てから参照を書く。順序を逆にすると参照名が path-hash になり、ファイルを移動しただけで参照が壊れる。

## 5. 巡回ルートの編集 (`PatrolRouteEdit`)

Inspector のボタンとシーンビューのドラッグが同じ関数を通る。Undo の記録は呼び出し側が持つ。

| 関数 | 入力 → 処理 → 出力 | 呼び出し元 |
|---|---|---|
| `PatrolRouteAddPoint(route)` | 末尾に 1 点足す。最初の点は原点、次からは直前の点から +Z へ `kPatrolAddStep` (1.0 m) ずらす。`waitTicks` は直前の値を引き継ぐ。`kMaxPatrolPoints` で満杯なら `false` | `InspectorWindow` |
| `PatrolRouteRemovePoint(route, index)` | 後ろを詰め、空いた末尾の点と待ちを 0 に戻す (保存とハッシュに古い値を残さないため) | `InspectorWindow` |
| `PatrolRouteMovePoint(route, index, delta)` | `delta` が -1 か +1 のとき、点と待ちを一緒に隣と入れ替える。端と範囲外は `false` | `InspectorWindow` |
| `PatrolPointLocalToWorld(routeWorld, local)` | `XMVector3TransformCoord` でワールド座標へ変換する | `SceneViewWindow` |
| `PatrolPointWorldToLocal(routeWorld, world, out)` | 逆行列で戻す。行列式の絶対値が `kMinDeterminant` (1.0e-12) 以下なら `false` で `out` を触らない | `SceneViewWindow` |

操作と Undo の対応は、1 操作につき 1 エントリである。Inspector は `UndoStack::Record` を使う。
シーンビューはドラッグの開始で `BeginRecord` と `CaptureBefore`、終了で `CaptureAfter` と `EndRecord` を呼ぶ。そのため 1 ドラッグが 1 エントリになる。

```mermaid
sequenceDiagram
    participant S as "SceneViewWindow"
    participant U as "UndoStack"
    participant P as "PatrolRouteEdit"
    S->>U: BeginRecord + CaptureBefore (ドラッグ開始)
    loop ドラッグ中の Frame
        S->>P: PatrolPointWorldToLocal
        S->>S: points[patrolPoint_] を書く
    end
    S->>U: CaptureAfter + EndRecord (ドラッグ終了)
```

## 6. テスト

| テスト | 層 | 固定している性質 |
|---|---|---|
| `patrolrouteedit` (`RunPatrolRouteEditSelfTest`) | Fast | 追加・削除・入れ替え、満杯 (32 点) と範囲外、ワールドとローカルの往復、特異行列、ドラッグ 1 回と ボタン 1 回がそれぞれ Undo 1 エントリ |

他のテストは各詳細ページに書く。

## 7. 関連

- [非同期ベイク.md](非同期ベイク.md)、[ヘッドレスCLI.md](ヘッドレスCLI.md)、[VisualStudioLauncher.md](VisualStudioLauncher.md)
- [Terminal/](Terminal/README.md)
- [Editor/Windows](../Windows/README.md)
