# 開発と検証

## 再現環境

| 項目 | 今回使った構成 |
| --- | --- |
| 対象 | M5Stack StopWatch C152、`m5stack:esp32:m5stack_stopwatch` |
| Windows のボードビルド | Arduino IDE 同梱の Arduino CLI 1.2.0 |
| ボードコア | m5stack:esp32 3.3.7、ESP-IDF 5.5.2、内蔵 NimBLE |
| 本体用ライブラリ | M5Unified 0.2.28、M5GFX 0.3.0 |
| ホストテスト | Windows から WSL Ubuntu、GCC 13.3.0、C++17、ASan・UBSan |
| スクリプト | uv、Python 3.10 以降。ボード操作とホストテストの Python 依存は標準ライブラリのみ |

PRD で初期選定された Arduino CLI は 1.6.0 です。このワークスペースでは利用可能な 1.2.0 を採用しました。参照元のローカルチェックアウトが指定コミットと一致することを確認し、そこに導入済みの固定版 SDK とライブラリを、この作業場所の `.arduino/` にコピーして使用しました。参照元への書き込みは不要です。[参照コミット](https://github.com/101ta28/m5stopwatch-tour-pacer/tree/24fb1f3573f56ab38d06a35d53c6c0b7b33b9855)

```sh
uv run scripts/board.py setup
uv run scripts/test.py
uv run scripts/board.py build --clean
uv run scripts/board.py ports
```

Windows のホストテストは PATH 上の MinGW-w64 `g++` を使います。見つからない場合は既定の WSL ディストリビューションにある `python3` と `c++` を使います。macOS・Linux では `c++` を、明示的に選ぶ場合は環境変数 `CXX` を使います。`--pages-only` は UT-01〜20 を実行し、引数なしで UT-01〜30 を実行します。

`build` はインストール版を照合し、コンパイル・Flash 画像検証を実行します。成果物は `build/firmware/`、コンパイラ出力は `build/board-build.log`、実際の版は `build/versions.txt` に残ります。`--clean` はビルドキャッシュを使わずにコンパイルします。

## 本体と PC で共有する実装

| ファイル（StopWatchPresenter/src 内） | 役割 |
| --- | --- |
| Input | A/B のデバウンス、短押し、重複押下の抑止、遷移後の安定解放 |
| Link、BondStore | 接続の世代、送信可否、ボンド削除後の照合、40 ms の Press → Release |
| Timing、RtcClock | 暦・時刻編集の検証、単調時計による計時、最終操作・振動 |
| PresenterApp | ロック・消灯・設定・時計・計時の画面遷移と入力受付 |
| PresenterUi、Render | 466×466 の表示データ、タッチ領域、RGB565 の描画 |
| Device | C152 の表示復帰、電源、RTC、モーター、設定保存、ループ処理 |
| BleHidTransport、ProtectNvs | SDK の GAP/GATT イベントとボンド永続化、既存 NVS の保護 |

計時・振動・ボタンの時刻には `esp_timer_get_time()/1000` の64ビット値を使います。RTC は約1秒ごとに読み、「終了予定時刻」の開始時には改めて読みます。開始後の残り時間に RTC は使いません。「最終操作から」の起点は同じ世代で Press と Release がローカル受付された操作の Press 時刻です。

メインループは BLE イベントの反映と解放期限を先に処理します。送信中は描画と定期 RTC 読み出しを避け、振動は時刻に応じてオン・オフします。高優先度の振動に重なった低優先度の通知は破棄します。CO5300 の起動時の待機は参照実装の電源・リセット手順に従っています。

## BLE 実装を選んだ理由

配布コアで `CONFIG_BT_NIMBLE_ENABLED`、Secure Connections、ボンドの NVS 保存が有効でした。まず Arduino の `BLEDevice` と `BLEHIDDevice::inputReport(1)` を使った最小スケッチを C152 向けにコンパイルしました。配布版の `BLEServer.cpp` は `BLE_GAP_EVENT_REPEAT_PAIRING` で既存のボンドを削除して再ペアリングを許可します。製品には同じコアの NimBLE C API を使い、登録解除の判断を本体側で行います。追加の BLE ライブラリは不要です。

- HID Service は `0x1812`、Keyboard Appearance は `0x03C1`、名前は `StopWatch Presenter` です。Report ID 1 の入力は8バイトで、Report Reference の種別は Input です。Report Map はキーボードの LED 出力も定義します。Boot Mode の入力購読は Report Mode とは別に管理し、選択中の経路だけに送信します。識別用の企業 VID/PID は設定していません。
- 初回は広告を停止して待機します。利用者が受付を開くと120秒間だけ登録できます。登録後はスタックのボンドから得たアイデンティティで接続許可リストを設定し、認証時に解決済みの `peer_id_addr` を照合します。
- `ble_gap_conn_find` の暗号化・ボンド状態、保存済みボンド、選択中の characteristic の購読を確認し、全キー解放を送ってから READY にします。送信には接続・属性ハンドルを明示した `ble_gatts_notify_custom` を使います。エラー、購読解除、リンク切断で以前の操作を無効にします。PC アプリの受信や画面遷移の確認応答はありません。
- SDK のイベント処理とメインループは mutex で同期します。接続の試行を識別する番号と、キー送信経路の世代を分けています。入力を溜めるイベントキューは持たず、切断や購読変更が繰り返されても世代の変化を検出します。
- 認証は NoInputNoOutput、ボンディング、Secure Connections 対応で構成します。数値確認やパスキー入力を必要とする認証要求は中止します。そのようなセキュリティポリシーのホストは未対応です。Windows 11 の実際のペアリング方式と、OS の HID キャッシュ・購読復元は AT で確認します。

## NVS と Flash

プロファイルは `presenter/settings-v1` に版と値を保存します。同じ名前空間の `enrolled` は登録の確定を表す1バイトです。ボンド鍵は固定版 SDK の保存処理に任せ、リンク時に `nimble_bond` への NVS open を Presenter 専用の `presenter-bond` に振り分けます。登録途中で電源を切っても、未確定のボンドが再接続権を得ないようにしています。NVS が満杯・非互換の場合にコアが要求するパーティション全体の消去もリンク時に抑止します。コアの更新時はこの2点を再検証してください。

参照元の配置を引き継ぎ、OTA データを `0xe000`、アプリを `0x10000`、84 KiB の NVS を `0xc10000` に置きます。アプリのパーティションは6 MiB、CLI が適用する上限は3 MiB です。検証スクリプトはパーティション表と MD5、ビルドの対象・OPI PSRAM オプション、アップロードの4領域、SDK の OTA 初期画像、16 MiB 結合画像内のバイト列を確認します。PSRAM の物理容量・実行時の消費は実機で測ります。

## 画面をプレビューする

ボード用ライブラリの導入後、Linux または WSL で `python3 scripts/preview.py` を実行します。Windows や macOS でネイティブ実行する場合は C/C++ コンパイラと SDL2 が必要です。必要に応じて `SDL2_ROOT` を指定します。Windows のパッケージに含まれる M5GFX のソースを WSL から読むこともできます。

製品の `makeScene` と `drawScene` を使って通常時・計時中・超過・設定などを描画し、画素の重なりと円周からのはみ出しを検査します。一覧画像は `build/ui-preview.png` です。プレビュー上の時刻・電池・接続状態はテストデータです。

文字は Noto Sans JP の8ビットの濃淡を各行の背景色と合成し、RGB565 で表示します。通常のビルドは同梱の字形を使います。画面に新しい文字を追加したときは、次のコマンドで字形を再生成してからプレビューを確認してください。[元のフォント（Sans 2.004）](https://raw.githubusercontent.com/notofonts/noto-cjk/523d033d6cb47f4a80c58a35753646f5c3608a78/Sans/Variable/TTF/Subset/NotoSansJP-VF.ttf)

```sh
uv run scripts/make-ui-fonts.py /path/to/NotoSansJP-VF.ttf
```

## 診断する

```sh
uv run scripts/monitor-board.py COM3
```

115200 bps で起動、パネル、RTC、NVS、BLE、描画所要時間の最大値、空きメモリを確認できます。終了は Ctrl+C です。BLE の `state` は順に 0 起動、1 未登録、2 受付、3 再接続待ち、4 認証、5 HID 準備、6 READY、7 エラーです。`error` は 0 なし、1 認証、2 受付期限、3 購読、4 保存、5 無線初期化、6 送信を表します。通常は操作ごとのキーやアドレス・認証情報をログに出しません。
