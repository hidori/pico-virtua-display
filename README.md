# Virtua Display powered by Raspberry Pi Pico

Raspberry Pi Pico を、電子工作でよく使われるディスプレイ（SSD1306 の OLED など）の代わりとして動かし、その画面を USB カメラ（UVC）の映像として PC に送る仮想ディスプレイです。

使い方は自由です。画面を見るだけでも、録画や配信に使ってもかまいません。

## 現在の状態

開発中です。今のファームウェアは、SSD1306（I2C）として動き、その画面を USB カメラの映像として送ります。何も受け取っていない間は、テスト映像を送ります。

- [x] テスト映像を PC のブラウザに映す
- [x] SSD1306 として、I2C で受け取った画面を映す
- [ ] 表示サイズや I2C アドレスを、ブラウザ（WebHID）から設定する（実装済み、実機では未確認）
- [ ] 映像サイズを、映像を使うアプリで選ぶ（実装済み、実機では未確認）

## 動作環境

- Web ページ
  - デスクトップ版の Chrome か Edge が使える PC
- ボード
  - Waveshare RP2040-Zero
  - Raspberry Pi Pico

## 使用方法

1. ディスプレイの代わりに、ファームウェアを書き込んだボードを I2C でつなぐ（「配線」を参照。つながなくても、テスト映像は確認できる）
2. ボードを USB で PC につなぐ
3. Web ページを開き（開き方は「Web ページの動作確認」を参照）、「接続」を押す
4. 「Pico Virtua Display」を選んで許可し（最初の 1 回だけ。設定と、つなぎ直したときの復帰に使う）、カメラの使用も許可すると、画面が表示される
5. 「設定」で、表示サイズ（128x64、128x32、96x16、72x40、64x48、64x32）と I2C アドレス（0x3C、0x3D）を、送る側に合わせて保存する（既定は 128x64 と 0x3C。電源を切っても残る）

Windows の「カメラ」など、USB カメラを使えるアプリでも「Pico Virtua Display」という名前のカメラとして使えます。映像サイズは、表示サイズの 2 倍、4 倍、8 倍と、VGA、SVGA、XGA、HD、フル HD から、アプリの側で選びます。

### 配線

| 送る側のボード | 仮想ディスプレイ | 比較用の SSD1306（使うときだけ） |
| --- | --- | --- |
| SDA（RP2040-Zero と Pico では GP4） | GP4 | SDA |
| SCL（RP2040-Zero と Pico では GP5） | GP5 | SCL |
| GND | GND | GND |
| 3V3 | つながない | VCC |

- 信号は 3.3V です。5V の信号をつながないでください。
- SDA と SCL には、3.3V へのプルアップ抵抗（4.7 kΩ 程度）が必要です。SSD1306 のモジュールには、多くの場合、付いています。
- 1 本の USB で両方のボードを動かすときは、5V ピン（Pico では VBUS）どうしもつなぎ、USB は仮想ディスプレイだけに挿します。5V ピンをつないだまま、両方の USB を挿さないでください。

## 開発環境

スケッチのフォルダ名と .ino の名前は同じである必要があるので、クローン先のフォルダ名は `pico-virtua-display` のままにしてください。

必要なツール（arduino-cli、make、gh）は [mise](https://mise.jdx.dev/) で入れます（mise 2026.1.4 以降）。コアは、リポジトリ内の設定（`arduino-cli.yaml`）に従って入ります。

```sh
mise install                       # ツールを入れる（make が入る前なので直接実行する）
make install                       # ツールとコアを入れる
make all                           # すべてのボード向けにビルドする（build/ に出力）
make build/waveshare-rp2040-zero   # ボードを指定してビルドする（rpipico も指定できる）
make upload/waveshare-rp2040-zero  # 書き込む（既定のポートは /dev/ttyACM0。UPLOAD_PORT=... で変更）
make test                          # SSD1306 の動作と映像の圧縮を PC 上でテストする（g++ を使う）
make clean                         # ビルドの出力と .arduino/ を消す
```

ボードの BOOT ボタンを押しながら USB をつなぎ、現れたドライブに `build/` の .uf2 ファイルをコピーしても書き込めます。

Arduino IDE でビルドするときは、「ツール → USB Stack」で「Adafruit TinyUSB」を選びます。

### 画面を送るスケッチ

`examples/ssd1306-sender/` は、SSD1306（128x64、0x3C）の機能を順に使うテスト画面を送るスケッチです。別のボードに書き込んで、仮想ディスプレイの確認に使います。

```sh
make sender/build/waveshare-rp2040-zero   # ビルドする（examples/ssd1306-sender/build/ に出力）
make sender/upload/waveshare-rp2040-zero  # 書き込む
```

### Web ページの動作確認

Docker を使います。

```sh
make compose/up    # http://localhost:8080/ で Web ページを配信する
make compose/down  # 配信をやめる
```

カメラは HTTPS か localhost のページでしか使えないので、IP アドレスでは開かずに `http://localhost:8080/` を開いてください。

`make compose/up` は、コーディングエージェントがページを確認するための Playwright MCP サーバーも起動します（`.mcp.json`）。そのブラウザでは、実機の代わりにカメラと設定用の HID のスタブ（`.devcontainer/mcp/playwright/device-stub.js`）が動きます。

## ディレクトリ構成

```text
.
├── .claude/                 # Claude Code の設定
├── .devcontainer/           # 開発用コンテナの設定
├── .github/                 # GitHub の設定（CI）
├── .gitignore               # git の除外設定
├── .mcp.json                # MCP サーバーの設定
├── AGENTS.md                # コーディングエージェント指示書
├── CLAUDE.md                # Claude Code 指示書
├── LICENSE                  # ライセンス（Apache License 2.0）の条文
├── Makefile                 # 開発作業用のタスク定義
├── README.md                # プロジェクトの主旨と概要（このファイル）
├── SPEC.md                  # プロジェクトターゲットの仕様書
├── TODO.md                  # プロジェクトの課題管理
├── arduino-cli.yaml         # arduino-cli の設定
├── compose.yaml             # Docker Compose の設定
├── docs/                    # Web ページ
├── examples/                # 画面を送るスケッチ
├── mise.toml                # mise の設定
├── pico-virtua-display.ino  # スケッチ本体
├── renovate.json            # Renovate の設定
├── src/                     # スケッチの各部（i2c: I2C の受信、jpeg: 映像の圧縮、pattern: テスト映像、settings: 設定、ssd1306: SSD1306、usb: USB）
├── test/                    # PC 上のテスト
└── tools/                   # 映像の圧縮に使う表（src/jpeg/tables.h）を作るスクリプト
```

## ライセンス

このプロジェクトのライセンスは [LICENSE](LICENSE) を参照してください。
