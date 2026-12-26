# Platform/Net — UDP ソケット

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/Platform/Net/`](../../../../../src/Engine/Platform/Net/) |
| 層 | Platform |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §3.1 |
| 確認したコミット | `2863e97` |

## 1. 役割

Winsock の UDP ソケットを包む薄いラッパ（M52h）。IPv4 だけを扱い、常に非ブロッキングで開く。公開ヘッダは Winsock のヘッダを含まない。`winsock2.h` は `windows.h` より先に取り込まないと再定義が大量に出るので、`SOCKET` を `uintptr_t` で持つ不透明な器にしてある（`Win32Window.h` と同じ流儀）。

ネット対戦の入力交換と、ローカルの中継・サーバで使う。sim からは 1 バイトも見えない。決定台帳 5 の「いつ Tick が回るかは非決定でよいが、Tick が何を消費するかは確定入力だけで決まる」に従い、受信の順序やタイミングはハッシュに影響しない（ヘッダのコメント）。

受け持たないこと: プロトコル、ハンドシェイク、入力の冗長送信、セッション → `src/Engine/Engine/Net/`（`NetSession`、`NetProtocol`）、`src/Engine/Engine/Online/`、`src/Server/`。

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`UdpSocket.h`](../../../../../src/Engine/Platform/Net/UdpSocket.h) | `NetAddress`、`NetAddressToString`、`ResolveEndpoint`、`UdpSocket` |
| [`UdpSocket.cpp`](../../../../../src/Engine/Platform/Net/UdpSocket.cpp) | Winsock の初期化の参照カウント、名前解決、送受信 |

## 3. 全体図

```mermaid
flowchart LR
    NS["Engine/Net: NetSession"] --> US["UdpSocket"]
    ON["Engine/Online:<br>LocalOnlineService など"] --> US
    SV["Server: ServerLoop"] --> US
    US --> WSA["WsaAcquire / WsaRelease<br>(g_wsaRefs)"]
    US --> WS["Winsock<br>socket / sendto / recvfrom"]
    RE["ResolveEndpoint"] --> WSA
    RE --> GA["getaddrinfo (AF_INET)"]
```

## 4. 主要な型

### `NetAddress`

IPv4 の宛先。両フィールドともネットワークバイト順のまま持つ。`sockaddr_in` へそのまま詰めるためで、人に見せるときだけ `NetAddressToString` を通す。

| メンバー | 型 | 意味 |
|---|---|---|
| `ipv4` | `uint32_t` | `in_addr.S_un.S_addr` そのもの |
| `port` | `uint16_t` | `sockaddr_in.sin_port` そのもの |

`Valid()` は `port != 0`。`==` / `!=` は 2 フィールドの比較である。

### `UdpSocket`

| メンバー | 型 | 意味 |
|---|---|---|
| `sock_` | `uintptr_t` | `SOCKET`。閉じていれば `kInvalid`（全ビット 1） |
| `localPort_` | `uint16_t` | 実際に bind されたポート（ホストバイト順） |

コピー禁止。デストラクタで `Close` する。

## 5. 主要な関数

### `UdpSocket::Open`

`bool Open(uint16_t localPort, bool loopbackOnly = false)`

1. 開いていれば閉じ、`WsaAcquire` で Winsock を初期化する。
2. `socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP)`。
3. `WSAIoctl(SIO_UDP_CONNRESET, FALSE)` で、ICMP「ポート到達不能」を `WSAECONNRESET` として返す既定動作を切る。失敗しても WARN だけで続ける。
4. `ioctlsocket(FIONBIO)` で非ブロッキングにする。
5. `loopbackOnly` なら `INADDR_LOOPBACK`、そうでなければ `INADDR_ANY` に bind する。
6. `getsockname` で実際のポートを `localPort_` に入れる（`localPort` = 0 の任意ポートのため）。

`loopbackOnly` は M93 で足された。ホストの PC 内で閉じる中継とローカルサーバに使い、外から届かないので Windows ファイアウォールの許可ダイアログも出ない。

### `UdpSocket::Send` / `Recv`

| 関数 | 戻り値 | 処理 |
|---|---|---|
| `Send(to, data, size)` | `bool` | `sendto`。`WSAEWOULDBLOCK`（送信バッファが一杯）は WARN を出さずに false |
| `Recv(buf, cap, from)` | `int` | `recvfrom`。>0 = 受信バイト数、0 = 今は何も無い（`WSAEWOULDBLOCK`）、<0 = エラー。`WSAEMSGSIZE` は WARN を出さずに -1 |

送信失敗を再送しないのは、再送機構を持たない設計で、入力は直近 8 Tick 分を毎回冗長に送っているからである（`Send` のコメント）。`WSAEMSGSIZE` は想定より大きいパケット、つまり別プロトコルの流入とみなして捨てる。

### `ResolveEndpoint` / `NetAddressToString`

`ResolveEndpoint(hostPort, out)` は最後の `:` で host と port に分け、`getaddrinfo`（`AF_INET`、`SOCK_DGRAM`）で解決する。`"127.0.0.1:7777"` や `"localhost:7777"` を受け、`"::1"` は受けない。名前解決は接続時の 1 回だけなので同期で行う（sim の外）。`getaddrinfo` も Winsock の初期化を要るので、前後で `WsaAcquire` / `WsaRelease` する。

`NetAddressToString` は `inet_ntop` と `ntohs` で `"a.b.c.d:port"` を作る。

## 6. 処理の流れ

```mermaid
sequenceDiagram
    participant C as "呼び出し側"
    participant U as "UdpSocket"
    participant W as "Winsock"
    C->>U: Open(port)
    U->>W: WSAStartup (初回のみ)
    U->>W: socket / WSAIoctl / ioctlsocket / bind
    loop 毎フレーム
        C->>U: Send(to, data)
        C->>U: Recv(buf) を 0 が返るまで
    end
    C->>U: Close
    U->>W: closesocket / WSACleanup (参照 0 で)
```

## 7. 前提と落とし穴

- ★`SIO_UDP_CONNRESET` を切らないと、参加側が先に起動してホストへ JOIN を送ったとき（正常な流れ）、ICMP が次の `recvfrom` で `WSAECONNRESET` になり受信が落ちる。ハンドシェイクが確率的に失敗する形で現れる。SDK によっては `mstcpip.h` から定数が見えないので、未定義のときだけ `_WSAIOW(IOC_VENDOR, 12)` を自前で定義している。
- `g_wsaRefs` は素の `int`。エンジンは単一スレッドからしかソケットを触らない前提で、スレッド安全にすると使っていない同時実行を保証しているように読めてしまう、というのが理由である（コメント）。別スレッドからソケットを開く場合はこの前提が崩れる。
- IPv4 だけ。2 人 P2P に限定した範囲という説明がヘッダにある。
- ソケットは sim の外。受信したデータを sim に入れるのは上位層（`NetSession`）が確定入力にした後である。

## 8. テスト

このフォルダ専用の SelfTest はない。上位の `src/Engine/Engine/Net/NetSelfTest.cpp` と `ServerNetSelfTest.cpp` がソケットを使う経路を検査しているかは、本ページでは未確認。

## 9. 関連

- [Platform の README](../README.md)
- [Engine/Net](../../Engine/Net/README.md) — プロトコルとセッション
- [Engine/Online](../../Engine/Online/README.md)
- [engine_spec.md](../../../../../engine_spec.md) §3.1
