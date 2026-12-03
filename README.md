# M5StopwatchEarth

[M5Stack StopWatch](https://docs.m5stack.com/en/core/StopWatch)（ESP32-S3、1.75 インチ丸型 AMOLED）に、現在時刻の昼夜を反映した地球を表示するファームウェアです。

- 太陽の位置を現在時刻から計算し、昼の地域は昼の画像、夜の地域は夜景（都市の灯り）で描きます。境目の薄明もなめらかに表示します。
- 指でなぞって地球を回せます。拡大縮小もできます。
- 国をタップすると、国名（日本語・英語）と国境の輪郭、その地点の現地日時（サマータイム込み）を表示します。
- 時刻は Wi-Fi 経由の NTP で合わせ、内蔵 RTC に保存します。Wi-Fi の設定はスマートフォンから行えます。
- 地球のほか、月と水星〜海王星にも切り替えられます。各天体でも、現在の太陽の当たり方（昼夜）を計算して表示します。

## 操作

| 操作 | 動作 |
| --- | --- |
| ドラッグ | 地球を回す（動き始めの方向で東西または南北に固定。離すと慣性で減速） |
| タップ | その地点の国を選択（国名・輪郭・現地日時を表示）。選択中はタップで解除 |
| BtnB（青）を押しながら上下ドラッグ | 拡大（上）・縮小（下）。1〜8 倍 |
| BtnA（黄） | 自動回転。押すたびに オフ → 等倍 → 2 倍 → 4 倍 → 8 倍 → オフ と切り替わる |
| BtnA と BtnB を同時に押す | 初期表示（赤道上・東京の経度、等倍）に戻す |
| 電源ボタン（左下） | 電源を切る |
| 画面を 1 秒長押し | メニュー（Wi-Fi 設定、夜表示のあり・なし、天体の切り替え。電池残量も表示） |

国の選択と現地日時の表示は地球だけです。

### 天体の切り替え

メニューの「天体」から、地球・月・水星・金星・火星・木星・土星・天王星・海王星を選べます。選んだ天体は保存され、次回の起動時も同じ天体を表示します。土星の環は描きません。

天体上で太陽が真上に来る地点は、惑星の位置（JPL の近似軌道要素）と自転（IAU の回転モデル）から計算しています。JPL Horizons の値との差は、経度で 1° 以内です（`test/test_planets`）。

### Wi-Fi の設定

1. 画面を 1 秒長押ししてメニューを開き、「Wi-Fi 設定」をタップします。
2. 画面に QR コードが表示されます。スマートフォンで読み取ると、デバイスのアクセスポイント（`EarthGlobe-XXXX`）に接続し、設定ページが開きます。
3. ネットワーク名（SSID）とパスワードを入力して保存すると、デバイスが接続して時刻を合わせます。

接続情報はデバイス内（NVS）に保存され、以降は起動時に自動で時刻を合わせます。アクセスポイントのパスワードは設定のたびにランダムに生成されます。

## 必要なもの

- M5Stack StopWatch（SKU: C152）
- [PlatformIO](https://platformio.org/)
- Python 3 と [Pillow](https://pypi.org/project/pillow/)（地球データの生成に使います）
- tzdata（タイムゾーンのルールを取り出します。macOS と多くの Linux には標準で入っています）

## ビルドと書き込み

地球の画像・国境・タイムゾーンのデータは容量とライセンスの都合でリポジトリに含めていません。初回はデータを生成して書き込みます。

```sh
# 1. ファームウェアを書き込む（パーティション表も書き込まれます）
pio run -t upload

# 2. 地球・天体のデータをダウンロード・変換して書き込む（約 11MB）
python3 tools/make_earth_data.py --flash
```

`make_earth_data.py` は次のデータをダウンロードして `.cache/` に保存し、`data/earth.bin` を生成して flash の `earth` パーティションに書き込みます。シリアルポートは自動で検出されます。明示する場合は `--port /dev/cu.usbmodemXXXX` を付けてください。

ファームウェアとデータの形式は組になっています。形式を変更したときは両方を書き込み直してください。古いデータのままでは画面に「No texture data」と表示されます。

### テスト

ハードウェアに依存しない部分（太陽位置、投影、タイムゾーン計算、UI の判定など）は PC 上でテストできます。

```sh
pio test -e native
```

## 構成

```
src/
  main.cpp          描画、タッチ操作、メニュー、時刻同期
  wifi_setup.*      Wi-Fi 接続情報の保存と設定用キャプティブポータル
lib/
  EarthCore/        太陽直下点の計算（地球・月・惑星）、正射図法、昼夜の合成、データ形式
  UiCore/           POSIX TZ の解釈、日時の書式、長押し・ドラッグ・タップの判定
test/               上記ライブラリのテスト（native 環境）
tools/
  make_earth_data.py  地球・天体データの生成と書き込み
  horizons_truth.py   test_planets の正解データを JPL Horizons から取得
partitions.csv      flash のパーティション表（地球データ用に 12MB）
```

描画は、画面の各ピクセルに対応する緯度経度をあらかじめ表にしておき、横方向の回転は表の値に中心経度を足すだけで済ませています。ESP32-S3 の 2 コアで行を分担して描画します。

## 制限事項

- この個体のタッチコントローラ（CST820）は 1 点しか検出できないため、2 本指の操作には対応していません。
- 国境の解像度は約 0.18°（約 20km）です。ごく小さな国は選択しにくいことがあります。
- 8 倍に拡大すると、画像の粗さが目立ちます。
- 各国のサマータイム制度が変わった場合は、tzdata を更新したうえでデータを生成し直してください。

## データの出典とライセンス

このリポジトリのソースコードは [MIT License](LICENSE) です。`tools/make_earth_data.py` がダウンロードする次のデータは、それぞれの条件に従います。生成した `data/earth.bin` を配布する場合は、各データの出典表示などの条件を守ってください。

- 昼の画像: [Blue Marble: Next Generation](https://science.nasa.gov/earth/earth-observatory/blue-marble-next-generation/)（NASA Earth Observatory）
- 夜の画像: [Black Marble 2016](https://science.nasa.gov/earth/earth-observatory/earth-at-night/)（NASA Earth Observatory）
- 国境と国名: [Natural Earth](https://www.naturalearthdata.com/) 1:50m Admin 0 Countries（パブリックドメイン）
- 月・惑星の画像: [Solar System Scope](https://www.solarsystemscope.com/textures/)（[CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)）。Wikimedia Commons に転載されたものを取得します
- タイムゾーンの境界: [timezone-boundary-builder](https://github.com/evansiroky/timezone-boundary-builder)（[ODbL](https://opendatacommons.org/licenses/odbl/)）
- タイムゾーンのルール: [tz database](https://www.iana.org/time-zones)（パブリックドメイン）

画像クレジット: NASA Earth Observatory

ファームウェアは [M5Unified](https://github.com/m5stack/M5Unified) と [M5GFX](https://github.com/m5stack/M5GFX)（いずれも MIT License）を使用しています。画面の日本語表示には M5GFX に含まれる IPA フォント由来のフォントを使用しています。
