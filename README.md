# Tab5 みちびき DCR・DCX 受信ダッシュボード

M5Stack Tab5で、みちびきのL1S信号から災害・危機管理通報（DCR / MT43）と拡張災危通報（DCX / MT44）を受信し、日本語の本文と地図を表示します。地図は端末に内蔵しているため、受信・表示にインターネット接続は不要です。

- GPS現在地、通報の対象地域、震源やDCXの対象範囲を地図に表示
- 表示する通報種別の選択、自動切替、直近128電文の受信履歴
- 更新音と、現在地が対象となる緊急通報の警報音
- GNSSユニットなしで試せる、公式試験データを使ったデモ
- 表示対象の通報がない間に動く水槽画面（カメラ機能なし）

> 本プロジェクトは試作の受信モニターです。受信できない通報や復号・表示に未対応の項目があります。災害時は、気象庁や自治体などの公式情報を確認してください。

## 動作画面

海上強風警報の表示例です。左側に通報本文と対象海域、右側に地図上の塗り分けを表示します。

![Tab5での海上強風警報表示](images/tab5-dashboard-operation.jpg)

## 1. 機材を準備・接続する

必要なものは **M5Stack Tab5（ESP32-P4、16MBフラッシュ）**、PCとの通信用USB-Cケーブル、GNSSユニットです。先にデモを試す場合はGNSSユニットを省けます。ビルド環境は [platformio.ini](platformio.ini) の `tab5` です。

| 接続先 | 用途 |
| --- | --- |
| Tab5のUSB-C | PCと接続して書き込み、シリアルログを確認 |
| Tab5のPORT.A | Grove UARTのGNSSユニットを接続 |
| Tab5のUSB-A | USBシリアル接続のGNSSユニットを接続 |

PORT.Aに個別配線する場合は、GNSSユニットの電源電圧とピン配置を確認し、TXとRXを交差させます。[M5Stack Tab5のピン表](https://docs.m5stack.com/en/core/Tab5#hy2-0-4p)

| PORT.Aの線 | Tab5側 | GNSS側 |
| --- | --- | --- |
| 白 | G54 / RX | TX |
| 黄 | G53 / TX | RX |
| 赤 | 5 V電源 | 5 V入力対応のユニットの電源 |
| 黒 | GND | GND |

### 対応するGNSS出力

| GNSSモジュール | 災危通報の入力 |
| --- | --- |
| AT6668 | QZQSM（MT43のみ） |
| u-blox M10 | UBX-RXM-SFRBX |
| Airoha AG3335 | AirohaのL1Sバイナリ出力 |
| その他の標準NMEA出力機器 | 測位と時刻同期 |

**AT6668の制約:** AT6668で受信できる災危通報はDCR（MT43）のみです。拡張災危通報DCX（MT44）は受信できません。

災危通報を受信するには、機種に応じた **QZSS L1Sの受信と電文出力** が必要です。機種名が同じでも、GNSS側のファームウェアや出力設定によっては測位だけが使える場合があります。AT6668の参考機種と更新方法は、M5Stackの資料を参照してください。[Unit GPS SMA](https://docs.m5stack.com/en/unit/Unit_GPS_SMA) · [AT6668のファームウェア更新](https://docs.m5stack.com/en/guide/common/at6668_internal_fw_upgrade)

初期設定ではPORT.AとUSB-Aを自動で探します。NMEAの探索速度は38400、115200、9600、4800、57600 bpsです。USB-A側はCDC-ACM、CP210x、CH34x、FTDI、対応するPL2303 Gシリーズを扱います。実機で認識した機種と接続先は **受信詳細** で確認できます。

## 2. ファームウェアを書き込む

### ビルド

GitHubでこのリポジトリをクローンするか、**Code → Download ZIP** で取得・展開します。[PlatformIO Core](https://docs.platformio.org/en/latest/core/installation/index.html) を用意し、`platformio.ini` があるフォルダーで次を実行します。VS CodeのPlatformIO拡張機能を使う場合は、PlatformIOのターミナルを開きます。

```text
pio run -e tab5
```

初回はビルド環境とライブラリのダウンロードにインターネット接続が必要です。地図とデモの再生成は不要です。

### USB-Cから書き込む

1. データ通信対応のUSB-CケーブルでTab5をPCにつなぎます。
2. `pio device list` を実行します。候補が複数ある場合は、Tab5を抜き差しして増減するポートを確認します。
3. Windows PowerShellでは、次の例の `COM10` を実機のポート名に置き換えて実行します。

   ```powershell
   $env:PYTHONIOENCODING = "utf-8"
   $env:PYTHONUTF8 = "1"
   pio run -e tab5 -t upload --upload-port COM10
   ```

PlatformIOの通常の書き込みは、本体のアプリとパーティションテーブルを更新します。

書き込みに接続できない場合は、シリアルモニターを閉じて再試行します。必要に応じて、USB-Cをつないだ状態で電源ボタンを長押しし、緑のLEDが点滅したら離してダウンロードモードに入れます。ポート番号が変わった場合は再確認してください。[M5Stackのダウンロードモード手順](https://docs.m5stack.com/en/core/Tab5#download-mode)

ビルド結果は `.pio/build/tab5/` に出力されます。`firmware.bin` はアプリ単体、`firmware.factory.bin` はブートローダーとパーティションテーブルを含む結合イメージです。通常は上記のPlatformIOの書き込みコマンドを使います。

### Web Flasher

書き込み先は既存の [Meshtastic Web Flasher](https://sake846.github.io/meshtastic/) に一本化しています。**PC版Google Chromeでアクセスしてください。** EdgeではMicrosoft Defender SmartScreenに危険なページとしてブロックされるため、警告画面で続行しないでください。

Tab5向けファームウェアも書けるESP32用の汎用ページで、単体アプリの `firmware.bin` は `0x10000`、結合イメージの `firmware.factory.bin` は `0x0` に自動設定されます。画面に表示されるファイル名と書き込み先を確認してください。

通常更新は `firmware.bin` を選び、`Erase All` をオフにします。既存のブートローダー、パーティション、設定を保持します。初回導入や復旧で `firmware.factory.bin` を使うと、ブートローダーとパーティションも更新し、保存済み設定は初期化されます。

## 3. デモを試す・実受信を確認する

**デモで試す:** 起動後に **設定 → デモ開始** をタップします。2027年1月版の公式試験資料から再構成したDCRとDCXを確認できます。上部の **デモ終了** で通常画面に戻ります。デモの試験電文は実受信履歴に入らず、通知音も鳴りません。デモ中も実受信は続き、表示対象の実通報を受け取ると通常画面に戻ります。[DCRの試験用データ配信](https://qzss.go.jp/technical/dod/dc-report/test-data-distribution.html) · [DCXの試験用データ配信](https://qzss.go.jp/technical/dod/dc-report/dcx-test-data-distribution.html)

**実受信を確認する:** アンテナを空の開けた場所に置きます。上部にGPSの測位状態、L1Sの受信状態、時刻、バッテリー接続時は残量が表示されます。右上の **受信詳細** で機種と接続先、最終GNSSデータ、L1S有効フレーム数、MT43・MT44の受信件数を確認できます。

| 表示 | 確認すること |
| --- | --- |
| GPS探索中、最終GNSSデータが「受信なし」 | 配線、USB-Aへの接続、設定の「GNSS接続先」を確認 |
| GPS測位中、L1S待機 | 測位はできています。GNSSユニットのL1S対応と電文出力設定を確認 |
| L1S受信、通報の表示なし | 受信詳細のMT43・MT44件数、表示種別の設定、受信履歴を確認 |

ログを見るには、書き込み後に次を実行します。ポート名は実機に合わせて置き換えてください。

```text
pio device monitor --port COM10 --baud 115200
```

## 4. 画面を操作する

| 操作 | 動作 |
| --- | --- |
| 本文をタップ | 次ページ。最終ページなら次の通報グループへ |
| 本文を左／右にスワイプ | 次／前のページ |
| 地図をタップ | タップ位置を中心に拡大。もう一度タップすると自動縮尺へ戻る |
| 受信履歴／現在へ | 直近128電文の履歴と現在表示を切り替え |
| 設定 | 表示種別、自動切替、音、明るさ、省電力、GNSS接続先を設定 |

本文下部のページ番号は、その画面で表示できる全グループを通した番号です。自動切替の初期値は15秒です。受信履歴では自動でページを切り替えません。履歴はRAMに保持し、再起動すると消えます。表示種別などの設定は再起動後も残ります。

海上・気象・洪水の現在表示は、種別と訓練区分ごとに最新の発表時刻にそろえます。同時刻に分割配信された項目はまとめ、過去の発表は履歴で確認できます。再受信した同一電文は、履歴の受信回数に加算します。

### 地図と警報表示

- 自動縮尺は通報の座標・対象区域と、測位できている現在地を収めます。離島を含める設定は縮尺に作用し、対象区域の塗り分けは維持します。
- 拡大時は県境・市町村境界・対応する政令指定都市の区境・日本の海岸線を1ピクセルで表示します。
- 通報の色は主に警報が赤、注意・警戒が山吹色、一般情報が水色、解除が淡い緑です。実受信した訓練・試験は控えめな色で表示します。
- 国内津波は対象沿岸、洪水は対象河川の中心線を表示します。河川線は浸水範囲を示しません。対応するDCXでは行政区域や楕円を塗り、代表位置にマーカーを表示します。DCXの一部の地域指定形式や楕円の補正には未対応です。

### 音・明るさ・省電力

- **更新音** はオフ・現在地のみ・表示対象すべてを選べます。**警報音** は対応する緊急通報の対象に有効なGPS現在地が含まれる場合に鳴ります。国内の津波警報は、対象沿岸から約10 kmを判定の目安にします。どちらも音量調整と試聴ができます。訓練・試験や震度情報では鳴りません。
- **明るさ** は手動5段階と、GPSで同期した日本時間に合わせる時刻調光を選べます。一度同期した時計は、GPSの測位が途切れても本体で進み続けます。
- **省電力** の初期設定は減光です。バッテリー放電中に30秒操作がなければ輝度を20%以下にします。消灯モードでは2分で画面更新とバックライトを止め、受信を続けます。タップまたは現在地に関わる緊急通報で復帰します。
- **GNSS接続先** を「PORT.Aのみ」にするとUSB-A給電を止めます。「USB-Aのみ」にするとPORT.A、M5-Bus、拡張端子が共有する5V給電を止めます。両側を使う場合は「自動」を選びます。[M5Stackの給電制御資料](https://docs.m5stack.com/en/arduino/m5tab5/power)

## 開発者向け

WindowsではVisual Studioの **x64 Native Tools コマンドプロンプト** から `tests\run.cmd` を実行できます。PCテストでは固定ペイロードを使い、受信・復号、分割電文、重複、チェックサム・CRC異常などを確認します。

デモはDCR 45フレームとDCX 209フレームを、実受信と同じ復号処理に通します。同一内容の再送と配信時の待ち時間は省いています。正常に検証できるとフッターに `MT43:45 MT44:209 CRC OK` と表示されます。デモで確認できるのは電文処理と画面表示です。アンテナや実際の衛星受信は **受信詳細** で確認します。[DCRの試験配信詳細](https://qzss.go.jp/technical/dod/dc-report/isos7j000000nm5h-att/details_202701.pdf) · [DCXの試験配信詳細](https://qzss.go.jp/technical/dod/dc-report/rnhmsi0000003kh5-att/dcx_test_data_details_202701.pdf)

地図やデモの生成スクリプトは [tools/](tools/) にあります。GISの処理用に `pyshp`、`numpy`、`shapely`、デモ資料の読み取りに `pypdf` を使います。通常のビルドは同梱済みのデータを使います。

## ライセンス・データ出典

ソースコードのライセンスは [GNU GPL v3](LICENSE) を参照してください。参照・移植元は [Meshtastic firmware](https://github.com/meshtastic/firmware)（参照時 `c88781fb138f9c806a528cb1ea41ad751354e413`）のGNSS受信・災危通報処理と、AT6668の受信設定例です。通報待機中の水槽描画は [Aquarium Espresso](https://github.com/mochimochi-man/Aquarium_Espresso) の魚・水槽レンダラーを移植しており、同梱部分のMITライセンスは [lib/Aquarium/LICENSE](lib/Aquarium/LICENSE) を参照してください。カメラ、SDカード、魚の写真取り込み機能は含めていません。コード表のMITライセンス表記は [QzssDcrCodeTables.LICENSE](src/QzssDcrCodeTables.LICENSE)、USBシリアルライブラリの由来とライセンスは [UsbVcpHost](lib/UsbVcpHost/README.md) を参照してください。

同梱する地図・データには出典ごとの利用条件があります。

| 内容 | 出典 |
| --- | --- |
| 日本の背景地図 | [winterwang/japan-map](https://github.com/winterwang/japan-map) の `japan_s8.topojson` |
| 周辺の陸地 | [Natural Earth](https://www.naturalearthdata.com/) の50m Land |
| 予報区・津波沿岸・海域など | [気象庁 予報区等GISデータ](https://www.data.jma.go.jp/developer/gis.html)を加工 |
| 県境・海岸線・行政区 | [国土交通省 国土数値情報・行政区域データ（2025年版）](https://nlftp.mlit.go.jp/ksj/gml/datalist/KsjTmplt-N03-2025.html)を加工 |
| 河川中心線 | [国土数値情報河川データセット](https://geoshape.ex.nii.ac.jp/river/index.html.ja)（NII作成）「国土数値情報」（国土交通省）を加工。使用した[河川データ（W05、平成18～21年度）](https://nlftp.mlit.go.jp/ksj/jpgis/datalist/KsjTmplt-W05.html)の使用許諾条件は非商用 |
