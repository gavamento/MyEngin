# Online/Eos — Epic Online Services の実装

| 項目 | 内容 |
|---|---|
| 対象フォルダ | [`src/Engine/Engine/Online/Eos/`](../../../../../../src/Engine/Engine/Online/Eos/) |
| 層 | Engine |
| 関連する仕様 | [ADR-031](../../../../../adr/ADR-031-online-eos.md)、[engine_spec.md](../../../../../../engine_spec.md) §11 |
| 確認したコミット | `2863e97` |

## 1. 役割

[`IOnlineService`](../README.md) を Epic Online Services（EOS）で実装する。Device ID によるログイン、参加コードで探すロビー、P2P データグラム、ロビーの RTC ルームによるボイスを提供する。

実装全体が `MYE_HAS_EOS` で囲まれている。SDK を入れずにビルドすると、`CreateEosOnlineService()` は `nullptr`、`EosAvailableInThisBuild()` は `false` を返すだけになる。SDK の有無は `build\Common.props` の `MyeHasEos` が `external\eos-sdk` を見て決める（`OnlineFactory.cpp` のコメント）。

★SDK の型はヘッダから出さない。規則 13-d により、EOS の名前は `Online\Eos\` の .cpp に閉じる（`EosOnlineService.h`）。

ADR-031 には、EOS 実機での接続が未検証であることが記録されている。

## 2. 構成ファイル

| ファイル | 内容 |
|---|---|
| [`EosOnlineService.h`](../../../../../../src/Engine/Engine/Online/Eos/EosOnlineService.h) | `CreateEosOnlineService()` と `EosAvailableInThisBuild()` の宣言だけ |
| [`EosOnlineService.cpp`](../../../../../../src/Engine/Engine/Online/Eos/EosOnlineService.cpp) | 無名名前空間の `EosOnlineService` クラスと工場関数 |
| [`EosRedist.h`](../../../../../../src/Engine/Engine/Online/Eos/EosRedist.h) | 配布物に同梱する DLL の名前と一覧（`EosRedistFiles()`） |

## 3. 全体図

```mermaid
flowchart TB
    F["CreateEosOnlineService"] -->|"LoadLibraryW<br>EOSSDK-Win64-Shipping.dll"| S["EosOnlineService"]
    S --> I["Init<br>EOS_Initialize / Platform_Create"]
    I --> D["EOS_Connect_CreateDeviceId"]
    D --> L["EOS_Connect_Login"]
    L -->|"InvalidUser"| U["EOS_Connect_CreateUser"]
    L -->|"成功"| R["OnLoggedIn<br>Ready、通知を登録"]
    U --> R
    R --> LB["ロビー<br>作成 / 検索して参加"]
    R --> P["P2P ソケット mye"]
    LB --> V["RTC ルーム<br>ボイス"]
```

## 4. 主要な型と定数

| 名前 | 値 | 意味 |
|---|---|---|
| `kEosSdkDll` | `L"EOSSDK-Win64-Shipping.dll"` | SDK 本体。exe は遅延ロードで参照する |
| `kEosXAudioRedistDll` | `L"xaudio2_9redist.dll"` | RTC の再生に SDK が読む XAudio2.9 の再配布 DLL。無ければボイスだけが無効 |
| `kSocketName` | `"mye"` | P2P のソケット名 |
| `kAttrJoinCode` / `kAttrName` | `"JOINCODE"` / `"NAME"` | ロビーの属性とメンバー属性 |
| `kBucketId` | `"myengine"` | ロビーのバケット |

`EosRedistFiles()` は `MYE_HAS_EOS` のとき `{ SDK DLL（必須）, XAudio DLL（任意） }`、無ければ空を返す。★ここで SDK の関数を参照しない。Editor がこのヘッダだけを引いても SDK の import が入らないようにするためである。

`EosOnlineService` の主なメンバー: `platform_`、`connect_`、`lobby_`、`p2p_`、`rtcAudio_`、`search_`、`localId_`、通知 ID 5 つ（接続要求、メンバー状態、メンバー更新、認証期限、RTC 参加者）、`view_`（`OnlineLobbyView`）、`voiceUsable_`。

## 5. 主要な関数

| 関数 | 処理 |
|---|---|
| `CreateEosOnlineService()` | exe と同じフォルダの SDK DLL を `LoadLibraryW` で読み込んでから作る。遅延ロードのまま DLL が無い状態で SDK の関数を呼ぶと例外で落ちるためである。読めなければ WARN して `nullptr`。読み込んだモジュールは解放しない |
| `Init(settings)` | 表示名を決め（空なら環境変数 `USERNAME`、32 字まで）、EOS の 5 つの値が揃っているか確かめ、`EOS_Initialize`（`ProductName = "MyEngine"`、`ProductVersion = kEngineVersion`）、`EOS_Platform_Create`、Device ID の作成へ |
| `Tick()` | `EOS_Platform_Tick` |
| `Shutdown()` | ロビーを抜け、通知を外し、`EOS_Platform_Release`、`EOS_Shutdown`（1 プロセスで 1 回だけ。再初期化はできない） |
| `CreateLobby(code, max)` | `EOS_Lobby_CreateLobby`。作成後に属性 `JOINCODE` とメンバー属性 `NAME` を付けて公開する |
| `JoinLobbyByCode(code)` | ロビー検索を作り、`JOINCODE` 属性で `EOS_LobbySearch_Find`、見つかれば `EOS_Lobby_JoinLobby` |
| `SendPacket(peer, data, size)` | `InLobby` かつ `size <= kOnlineMaxPacket` のときだけ `EOS_P2P_SendPacket` |
| `ReceivePacket(...)` | `EOS_P2P_ReceivePacket` を回し、ソケット名が `mye` でロビーのメンバーからのものだけ返す |
| `SetVoiceSending` / `SetMemberMuted` | `EOS_RTCAudio_UpdateSending` / `EOS_RTCAudio_UpdateReceiving` |

## 6. 処理の流れ

### 6.1 ログイン

```mermaid
sequenceDiagram
    participant S as "EosOnlineService"
    participant E as "EOS SDK"
    S->>E: EOS_Initialize / EOS_Platform_Create
    S->>E: EOS_Connect_CreateDeviceId
    E-->>S: OnDeviceId（Tick の中）
    S->>E: EOS_Connect_Login（Device ID）
    alt InvalidUser
        E-->>S: OnLogin
        S->>E: EOS_Connect_CreateUser
        E-->>S: OnUserCreated
    else 成功
        E-->>S: OnLogin
    end
    S->>S: OnLoggedIn: Ready
    S->>E: 通知の登録<br>認証期限、P2P 接続要求、メンバー状態と更新
```

認証の期限が近づくと `OnAuthExpiring` から `Login()` をやり直す。再ログインでは通知の登録は済んでいるので登録し直さない。

### 6.2 ロビーと P2P

| 項目 | 設定 | 理由（コメント） |
|---|---|---|
| `PermissionLevel` | `EOS_LPL_PUBLICADVERTISED` | コードで検索して入れる |
| `bDisableHostMigration` | `EOS_TRUE` | ホストが抜けたらロビーごと閉じる。サーバはホストの PC にある |
| `bEnableRTCRoom` | `voiceUsable_` | ロビーの全員が入る無線のボイス |
| `bPresenceEnabled` / `bAllowInvites` | `EOS_FALSE` / `EOS_TRUE` | |
| P2P の `Reliability` | `EOS_PR_UnreliableUnordered` | 再送はゲームのプロトコルが持つ |
| P2P の `bAllowDelayedDelivery` | `EOS_TRUE` | 接続の確立前に送ったものも確立後に届け、`Hello` の取りこぼしを減らす |
| 接続要求 | ロビーのメンバーだけ `EOS_P2P_AcceptConnection` | local 実装と同じ線引き |

## 7. アルゴリズム解説

### 7.1 ボイスの可否

`settings.voiceEnabled` が真で、かつ exe の隣に `xaudio2_9redist.dll` があるときだけ `voiceUsable_` を立て、RTC オプションを `EOS_Platform_Create` に渡す。DLL が無ければ WARN を出し、RTC オプションは null（この実行では RTC を使わない）。

### 7.2 オーバーレイの無効化

`EOS_PF_DISABLE_OVERLAY | EOS_PF_DISABLE_SOCIAL_OVERLAY` を指定する。D3D11 の Present にフックを入れさせないためである。キャッシュは一時フォルダの `MyEngineEOS` に置く。

## 8. 前提と落とし穴

- ★EOS のコールバックは `EOS_Platform_Tick` を呼んだスレッド（メインスレッド）で来る。`IOnlineService` の契約（全部メインスレッド）のままなので、キューもロックも要らない。
- `EOS_Shutdown` の後に同じプロセスで再初期化はできない。
- Engine.lib をリンクする `Server.exe` に SDK の import を持ち込まないため、工場の呼び出しは Runtime の main に置かれている（[Online の入口](../README.md) 5 章）。
- EOS の 5 つの値が欠けていると `Init` は `online.eos in project_settings.json is incomplete` で失敗する。

## 9. テスト

このフォルダ専用の自己テストは無い。`OnlineSelfTest` の「同梱する実行時ファイル」の区分が `OnlineRedistFiles(Eos)` を確かめる（[Online の入口](../README.md) 9 章）。EOS の実接続は自動テストの対象外。

## 10. 関連

- [Online の入口](../README.md)
- [ADR-031](../../../../../adr/ADR-031-online-eos.md)
- [engine_spec.md](../../../../../../engine_spec.md) §11
