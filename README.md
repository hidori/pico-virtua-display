# Virtua Display powered by Raspberry Pi Pico

Raspberry Pi Pico を、電子工作でよく使われるディスプレイ（SSD1306 の OLED など）の代わりとして動かし、その画面を USB カメラ（UVC）の映像として PC に送る仮想ディスプレイです。

使い方は自由です。画面を見るだけでも、録画や配信に使ってもかまいません。

## 現在の状態

開発中です。今のファームウェアは、USB カメラとしてテスト映像を送ります。

- [ ] テスト映像を PC のブラウザに映す（実装済み、実機では未確認）
- [ ] SSD1306 として、I2C で受け取った画面を映す
- [ ] ディスプレイの種別や I2C アドレスなどを、ブラウザ（WebHID）から設定する

## 動作環境

- Web ページ
  - デスクトップ版の Chrome か Edge が使える PC
- ボード
  - Waveshare RP2040-Zero
  - Raspberry Pi Pico

## 使用方法

1. ファームウェアを書き込んだボードを PC につなぐ
2. Web ページを開き（開き方は「Web ページの動作確認」を参照）、「接続」を押す
3. カメラの使用を許可すると、画面が表示される

Windows の「カメラ」など、USB カメラを使えるアプリでも「Pico Virtua Display」という名前のカメラとして使えます。

## 開発環境

スケッチのフォルダ名と .ino の名前は同じである必要があるので、クローン先のフォルダ名は `pico-virtua-display` のままにしてください。

必要なツール（arduino-cli、make、gh）は [mise](https://mise.jdx.dev/) で入れます（mise 2026.1.4 以降）。コアは、リポジトリ内の設定（`arduino-cli.yaml`）に従って入ります。

```sh
mise install                       # ツールを入れる（make が入る前なので直接実行する）
make install                       # ツールとコアを入れる
make all                           # すべてのボード向けにビルドする（build/ に出力）
make build/waveshare-rp2040-zero   # ボードを指定してビルドする（rpipico も指定できる）
make upload/waveshare-rp2040-zero  # 書き込む（既定のポートは /dev/ttyACM0。UPLOAD_PORT=... で変更）
make clean                         # build/ と .arduino/ を消す
```

ボードの BOOT ボタンを押しながら USB をつなぎ、現れたドライブに `build/` の .uf2 ファイルをコピーしても書き込めます。

Arduino IDE でビルドするときは、「ツール → USB Stack」で「Adafruit TinyUSB」を選びます。

### Web ページの動作確認

Docker を使います。

```sh
make compose/up    # http://localhost:8080/ で Web ページを配信する
make compose/down  # 配信をやめる
```

カメラは HTTPS か localhost のページでしか使えないので、IP アドレスでは開かずに `http://localhost:8080/` を開いてください。

`make compose/up` は、コーディングエージェントがページを確認するための Playwright MCP サーバーも起動します（`.mcp.json`）。そのブラウザでは、実機の代わりにカメラのスタブ（`.devcontainer/mcp/playwright/camera-stub.js`）が動きます。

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
├── mise.toml                # mise の設定
├── pico-virtua-display.ino  # スケッチ本体
├── renovate.json            # Renovate の設定
└── src/                     # スケッチの各部（pattern: テスト映像、usb: USB カメラ）
```

## ライセンス

このプロジェクトのライセンスは [LICENSE](LICENSE) を参照してください。
