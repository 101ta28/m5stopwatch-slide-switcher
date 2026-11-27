# C152 への導入と復元

作業前に、USB データ通信に対応した Type-C ケーブル、Arduino CLI、uv、Python 3.10 以降を用意します。コマンドはプロジェクトのルートで実行します。以下の `COM3` は例です。macOS や Linux では、ポート一覧に表示されたデバイスパスに置き換えます。

## ビルドする

```sh
uv run scripts/board.py setup
uv run scripts/board.py build
```

`setup` はボードコアとライブラリを作業フォルダーの `.arduino/` に導入します。指定版がそろっていれば、そのインストールを使います。Arduino CLI は PATH 上の実行ファイルを使います。別の場所にある場合は環境変数 `ARDUINO_CLI` にフルパスを指定してください。

`build` は C152 向けにコンパイルして `build/firmware/` にバイナリを出力します。末尾の `Firmware check passed` を確認します。このビルド手順には、既存の NVS を保護するリンク設定が含まれます。

## 書き込み前にバックアップする

1. 本体を USB 接続し、赤い電源ボタンを長押しします。緑色 LED が点滅したら離してダウンロードモードに入ります。[M5Stack の本体操作手順](https://docs.m5stack.com/en/core/StopWatch)
2. `uv run scripts/board.py ports` を実行し、接続した本体のポートを確認します。シリアルモニターを開いている場合は閉じます。
3. 次の例で既存の Flash 全体を読み出します。同じ名前のバックアップがある場合は、新しい保存名を指定してください。

Windows PowerShell の例です。

```powershell
$tool = '.\.arduino\data\packages\m5stack\tools\esptool_py\5.1.0\esptool.exe'
& $tool --chip esp32s3 --port COM3 read-flash 0x0 0x1000000 c152-before-presenter.bin
(Get-Item c152-before-presenter.bin).Length
Get-FileHash c152-before-presenter.bin -Algorithm SHA256
```

読み出しが成功し、サイズが **16,777,216 バイト**になったことを確認します。端末を区別できる名前とハッシュを控え、ファイルを安全な場所に保管してください。バックアップには既存の設定や Bluetooth の登録情報も含まれます。macOS・Linux では同じツールディレクトリの `esptool` を使います。読み出し後に通常起動した場合は再度ダウンロードモードにします。[esptool の Flash 操作](https://docs.espressif.com/projects/esptool/en/latest/esp32s3/esptool/basic-commands.html)

## Presenter を書き込む

```sh
uv run scripts/board.py upload COM3
```

スクリプトが画像と配置を再検証し、ブートローダー・パーティション表・OTA データ・アプリの各領域を書き込みます。全 Flash 消去と時計同期は行いません。完了後、必要に応じて赤いボタンを短く押して本体を起動します。本体の「未登録」または「再接続待ち」を確認してください。

通常の更新にも同じコマンドを使います。参照元 Tour Pacer と同じパーティション配置とし、設定の名前空間を分けています。異なる配置のファームウェアからの移行では既存データに書き込みが重なることがあります。更新に `*.merged.bin` を使うと NVS を含む全域が置き換わります。

## 元のファームウェアに戻す

本体とバックアップの組み合わせ、サイズ、保管時の SHA-256 を確認してから行います。復元は Presenter 導入後の設定・ボンドを含む本体の全 Flash を、読み出した時点の内容に戻します。

1. 同じ C152 をダウンロードモードで接続し、ポートを確認します。
2. 上の PowerShell で指定した esptool と、保管していた画像を使います。

   ```powershell
   & $tool --chip esp32s3 --port COM3 write-flash 0x0 c152-before-presenter.bin
   ```

3. ダウンロードモードに入り直し、Flash と元画像の一致を確認します。

   ```powershell
   & $tool --chip esp32s3 --port COM3 verify-flash 0x0 c152-before-presenter.bin
   ```

4. 通常起動して元の画面・設定を確認します。PC に Presenter の古い登録が残っている場合は Bluetooth 設定で削除します。

バックアップがない場合は、元の製品またはプロジェクトが配布している C152 用ファームウェアと、その書き込み手順を使います。以前の利用者設定を復元するには、その端末のバックアップが必要です。
