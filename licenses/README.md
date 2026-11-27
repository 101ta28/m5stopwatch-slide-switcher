# 出典とライセンス

- C152 のパネル復帰、電源ボタン、RTC 保持・VLF 処理、ピン互換ヘッダー、パーティション、画像検証・プレビュー手順には Imai Tatsuya 氏の MIT ライセンスの実装を使用しています。[参照元の固定コミット](https://github.com/101ta28/m5stopwatch-tour-pacer/tree/24fb1f3573f56ab38d06a35d53c6c0b7b33b9855) · [MIT ライセンス](../LICENSE)
- M5Unified 0.2.28 と M5GFX 0.3.0 はボード用ライブラリとして導入します。[M5Unified のライセンス](M5Unified-MIT.txt) · [M5GFX のライセンス](M5GFX.txt)
- 画面の文字と数字には Noto Sans JP の字形を使用します。`PresenterGlyphs.h` に収録した字形にも SIL Open Font License 1.1 が適用されます。[元のフォント](https://github.com/notofonts/noto-cjk/tree/523d033d6cb47f4a80c58a35753646f5c3608a78/Sans/Variable/TTF/Subset) · [著作権表示とライセンス](NotoSansJP-OFL.txt)
- フォント用メモリを確保できない場合は M5GFX 同梱の IPA フォント派生ビットマップで表示します。Copyright (c) Information-technology Promotion Agency, Japan (IPA), 2003–2019。[IPA フォント](https://moji.or.jp/ipafont/) · [変換手順](https://github.com/m5stack/M5GFX/tree/0.3.0/src/lgfx/Fonts/IPA) · [IPA Font License](IPA_Font_License_Agreement_v1.0.txt)
- ESP-IDF と Apache Mynewt NimBLE は固定版のボードコアに含まれます。ソースを参照・再ビルドする際は、各コンポーネントの著作権表示とライセンスを参照してください。[ESP-IDF v5.5.2](https://github.com/espressif/esp-idf/tree/v5.5.2) · [Arduino-ESP32 3.3.7](https://github.com/espressif/arduino-esp32/tree/3.3.7) · [Apache License 2.0](Apache-2.0.txt)
- M5GFX 同梱の GFXFF・GNU FreeFont と、Arduino コアで使用される LGPL のライセンス文書も収録しています。[GFXFF](GFXFF.txt) · [FreeFont の表示・例外](FreeFont.txt) · [GPL v3](GPL-3) · [LGPL v2.1](LGPL-2.1)
