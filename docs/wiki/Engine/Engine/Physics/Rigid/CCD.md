# Physics/Rigid — CCD（連続衝突判定）

| 項目 | 内容 |
|---|---|
| 対象ソース | [`PhysicsSystem.cpp`](../../../../../../src/Engine/Engine/Physics/Rigid/PhysicsSystem.cpp) の `CcdBoundingRadius`、`CcdSweepTarget`、`Update` 内の「CCD (M59j)」節 |
| 層 | Engine |
| 関連する仕様 | [engine_spec.md](../../../../../../engine_spec.md) §10.3（CCD の表） |
| 確認したコミット | `2863e97` |

高速な小物体が 1 サブステップで薄い壁を飛び越える「トンネリング」を防ぐ仕組み。`Rigidbody::ccd` が true のボディだけが対象。位置補正の後・位置積分の前に、外接球で進行方向を掃引し、最初に触れる位置で移動を打ち切って、その場で法線インパルスを 1 発与える。入口は [README.md](README.md)。

## 1. 流れ

```mermaid
flowchart TD
    S["CCD ボディ A (ccd, solid, 動的, 起きている)"] --> M{"mv = |v|·h が<br>kCcdMotionRatio · R を超える"}
    M -->|"いいえ"| N["何もしない (離散ソルバの担当)"]
    M -->|"はい"| W["掃引領域の AABB を作る"]
    W --> L["相手 B を bodies 順に走査<br>solid / CanCollide / jointNoCollide / AABB 交差"]
    L --> T["CcdSweepTarget で TOI を求める<br>(bestT 未満のみ採用)"]
    T --> Q{"ヒットあり、かつ<br>-vn·h が 0.5·R を超える"}
    Q -->|"いいえ"| N
    Q -->|"はい"| C["移動量を bestT - kCcdSkin に詰める (ccdDx..)"]
    C --> I["法線インパルス jn を 1 発 + SolidContact を出力"]
```

置き場は「位置補正の後・位置積分の前」。最終ポーズが確定し、まだ誰も前進していない地点だから、とコメントにある。位置積分ループの中で 1 体ずつ掃引すると、相手のポーズが積分済み／未積分で混ざり、走査順が結果に載るので、積分の前にまとめて行う。

## 2. 起動条件

- `A.rb->ccd && A.solid && A.invMass != 0 && !A.sleeping`。
- 外接球半径 R（`CcdBoundingRadius`）に対し、1 サブステップの移動量 `mv = |v|·h` が `kCcdMotionRatio * R` より大きいとき。`kCcdMotionRatio` は 0.5。

| 形状 | R |
|---|---|
| 球 | `radius` |
| 箱 | `sqrt(hx² + hy² + hz²)` |
| カプセル | `halfSeg + radius` |
| 凸包 | `boundRadius × スケール最大成分` |

箱・カプセルでは実形状より大きくなり、TOI が手前に出る（貫通しない側の誤差。手前で止まったぶんは離散ソルバが詰める、とコメントにある）。

低速でも掃引すると、壁際の CCD ボディが毎回「触れる手前」で止められて接触が作られず、離散ソルバへ引き継げないまま浮き続けるため、しきい値を設ける。

複合コライダー（M60e）の場合は、親自身の形状しか掃かない（v1 の制限）。親に形状が無ければ R = 0 で起動しない。

## 3. 掃引（`CcdSweepTarget`）

入力: 相手の形状ポーズ、掃引球の始点・方向・半径 R・最大距離。出力: 距離 `t`、法線、接触点。

- 既に触れている相手（`DistanceToShape − R <= kCcdTouchEps`）は掃引しない。TOI = 0 を拾うと、壁沿いに滑るボディがその場に凍りつくため。
- 球・カプセル: 相手の半径を R だけ膨らませ、その形状へのレイ（`shapes::Raycast`）を解析的に解く。接触点は「掃引球の中心位置 − 法線 × R」で元形状の表面へ復元する。
- 箱・メッシュ・地形: 保守的前進（conservative advancement）を固定 `kCcdAdvanceSteps`（32）回。

$$
t_0 = 0,\quad d_k = \mathrm{Dist}(\text{target},\ o + t_k\,\hat{v}) - R,\quad t_{k+1} = t_k + d_k\ \ (d_k \ge \text{kCcdTouchEps})
$$

`d_k < kCcdTouchEps`（1e-4 m）になった時点の `t_k` を TOI とする。ヒット後・`t > maxDist` 後もループ回数は消化する（`continue` で空回し）。回数を固定する理由は決定論（コメント）。32 回で届かなければヒットなし。法線は掃引球中心と最近点の差の向きで、長さ < 1e-6 の縮退（中心が形状内）はヒットなし。

`SphereCastWorld` は呼ばない。`WorldMatrix` 基準は 1 Tick 古く、ここでは `bodies[]` の現在姿勢で掃くため。ただし `kCcdTouchEps` は `SphereCastWorld` と同値で、判定方式も同じ「2 本立て」（[空間クエリ.md](空間クエリ.md)）。

## 4. 応答

最も近い TOI を採用する（`t >= bestT` なら棄却。厳密 `<` なので同距離は index の小さい相手が勝つ）。その後:

1. **進行の打ち切り**: 法線方向の接近 `vn`（接触点での A の速度の法線成分、法線は相手→A）が `vn < 0` かつ `-vn * h > kCcdMotionRatio * R` のときだけ止める。面に沿って高速で滑るボディが TOI ≈ 0 で凍るのを避けるため、起動ゲートと同じしきい値で、かすっただけの掃引は離散ソルバに任せる。
   移動量は `travel = max(bestT − kCcdSkin, 0)`。`kCcdSkin` は 0.001 m で、0 にすると次の掃引が「既に触れている」判定に落ちて無効化される（コメント）。`ccdClamped`、`ccdDx/Dy/Dz` に記録し、位置積分がこれを使う。
2. **法線インパルス 1 発**: 止めるだけにしない。速度が残ると毎サブステップ同じ TOI で止められ、壁の手前で永久に浮くため。

$$
j_n = -\frac{(1+e)\,v_n}{k_m},\qquad k_m = m_A^{-1} + n\cdot\big((I_A^{-1}(r\times n))\times r\big)
$$

   `e` は `min(eA, eB)`。`vn > -restitutionVelThreshold` なら 0（通常ソルバと同じ micro-bounce 除去）。相手は不動として扱う（掃引でも応答でも。相手側には何も適用しない）。
3. **接触の報告**: `SolidContact` を出す。法線の向きは「大 index 側 → 小 index 側」の規約に合わせて、`i < hitJ` かどうかで符号を決める。跳ね返った弾は貫通を作らないので、出さないと `OnCollisionEnter` が飛ばない、とコメントにある。形状単位インパルスも、A と B の本人エンティティへ `jn` を出す。

CCD ボディ同士の正面衝突では、同じペアが両側から報告されるので、key 昇順に並べて同じ key のインパルスを足して 1 本に畳む（`MergeSubstepContacts` と同規約）。サブステップの出力列へは `MergeSubstepContacts(ccdContacts, subContacts)` で合流する。

## 5. 前提と落とし穴

- 相手は不動扱いなので、CCD ボディ同士（または CCD と軽い動的ボディ）では運動量保存にならない。
- 判定は bodies の走査順だが、bestT の更新が厳密 `<` なので結果は走査順に依存しない（同距離は低 index）。
- 一方通行の床（`RejectOneWayContact`）が通す側は掃引でも止めない。
- `jointNoCollide` もブロードフェーズと同じ表を引いて除外する。
- 掃引は最大 `mv` までで、AABB 枝刈り（掃引した外接球の領域）は結果を変えない保守的なもの。

## 6. テスト

`PhysicsSelfTest.cpp` の M59j（a）〜（c-5）。一覧は [テスト.md](テスト.md)。

## 7. 関連

- [接触ソルバ.md](接触ソルバ.md)、[接触生成.md](接触生成.md)、[PhysicsSystem.md](PhysicsSystem.md)、[衝突イベント.md](衝突イベント.md)
