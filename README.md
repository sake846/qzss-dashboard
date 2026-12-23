# Tab5 みちびき DCR 受信ダッシュボード

M5Stack Tab5（ESP32-P4）と AT6668 搭載 GPS ユニットで QZSS L1S の MT43 を受信し、日本語で表示します。日本地図にはGPS現在地を表示し、本文に震源座標を含む通報では震源も重ねます。地図は端末に内蔵され、通信回線は不要です。受信履歴は直近32件を RAM に保持し、再起動で消去します。MT44 の本文は対象外です。

## 接続

電源を切り、GPS ユニットと Tab5 の **PORT.A** を Grove ケーブルで直結します。ここでは PORT.A を UART に使います。I2C 機器は併用できません。

|色|Tab5|GPS ユニット|
|---|---|---|
|白|G54 RX|TX|
|黄|G53 TX|RX|
|赤|5V|5V|
|黒|GND|GND|

115200 bps、8N1、QZQSM 出力対応の AT6668 を想定しています。参考機種は [Unit GPS SMA](https://docs.m5stack.com/en/unit/Unit_GPS_SMA) です。[Tab5 のピン表](https://docs.m5stack.com/en/core/Tab5) と手元のユニットの仕様を確認してください。L1S 対応版の目安は URANUS6 V6.3.8.0 です。[M5Stack の更新手順](https://docs.m5stack.com/en/guide/common/at6668_internal_fw_upgrade) は対象機種を確認して利用してください。本アプリは GNSS ファームウェアを更新しません。

## ビルドと書き込み

PlatformIO と PowerShell を使う場合は、このディレクトリで次を実行します。

```powershell
$env:PLATFORMIO_CACHE_DIR = "$HOME\.platformio\c"
pio run -e tab5
pio device list
```

環境は m5stack-tab5-p4（ES pre rev.300）、16MB フラッシュ用です。実機のリビジョンを確認してください。Tab5 を抜き差ししてポートを特定し、次の COMxx を置き換えます。書き込みで既存のアプリとパーティションテーブルが更新されます。

```powershell
pio run -e tab5 -t upload --upload-port COMxx
pio device monitor --port COMxx --baud 115200
```

ビルド後の .pio/build/tab5/firmware.factory.bin はブートローダーと区画表を含む結合イメージです。firmware.bin はアプリ単体です。

## 受信確認

空の開けた場所にアンテナを置きます。画面上部の順に確認します。

1. **UART** は直近3.5秒以内のバイト受信を示します。通信中でも有効な電文が届いているとは限りません。
2. **QZQSM** は NMEA チェックサムを通った出力数です。空の応答も含みます。起動時に PCAS04,FF と CAS CFG-MSG（06/01、4E/19、周期1）を送り、出力が15秒途絶えると再設定します。
3. **L1S** は直近5秒以内に衛星番号、プリアンブル、CRC-24Q を確認したフレームの衛星と MT を示します。MT63 なども含むため、MT43 がゼロでも受信状態を確認できます。
4. **MT43** は重複を含む受信数です。**破棄** は NMEA 形式・チェックサム、衛星番号、プリアンブル、CRC のエラー数です。分割された南海トラフ情報は全ページがそろってから表示します。

新着時に最新の本文を開きます。左側のボタンで履歴、右側で長文のページを切り替えます。同一電文は受信回数を更新します。画面に残る通報は過去の履歴を含みます。発表日時や訓練・試験の区分を確認してください。RMC の有効な測位時刻から年を推定し、日本時間で表示します。未同期時には発表時刻に UTC を付けます。USB シリアルにも新着本文を出力します。

画面上部右端または下段の「表示設定」から表示する災害種別を選べます。12種類を個別に切り替えられ、「すべて」「すべて解除」も使えます。設定はTab5のNVSに保存され、再起動後も維持されます。無効にした種別は本文と履歴への追加を止めますが、MT43受信数には含めます。設定を変更すると、履歴内の無効な種別も表示対象から外れます。再度有効にしても、無効中に受信した通報は履歴に戻りません。

地図は日本全域の簡略化した都道府県境界を描きます。緑はGPS現在地、赤は座標を持つ震源または台風中心、琥珀色の境界は地域コードで選ばれた対象県です。緊急地震速報、震度情報、津波、火山・降灰、気象、洪水、海洋の地域コードを処理します。市町村、沿岸区分など県より細かいコードは該当する県全体の境界を強調します。日本地図外の対象は本文に表示し、地図上部に件数を出します。RMCの有効な測位がない場合や位置が日本地図の範囲外の場合は、GPS座標と状態を地図下に表示します。地図データは [winterwang/japan-map](https://github.com/winterwang/japan-map) の `japan_s8.topojson` を使っています。同リポジトリのREADMEでは、この地図データをパブリックドメインとしています。C++配列の再生成には `node tools/generate_japan_map.js` を実行します。

本機は試作の受信モニターです。受信漏れや未対応コードがあり得るため、災害時には公的な情報も確認してください。

## PC テスト

Visual Studio の x64 Native Tools コマンドプロンプトで `tests\run.cmd` を実行します。隣の qzss-dcr-dcx-generator で生成した訓練用12種の固定入力を使い、受信、訓練表示、重複、長文、チェックサム異常、CRC異常、空応答を確認します。実機に模擬電文を送る処理はありません。

## 由来とライセンス

隣の at6668test の初期設定、および meshtastic-firmware（参照時 HEAD c88781fb138f9c806a528cb1ea41ad751354e413）の src/gps にある GPSReceiverConfig、GPS、QzqsmParser、QzssDcr、QzssFrameBits、QzssReportId、日本語整形とコード表、src/meshUtils.cpp の UTF-8 処理を参照・移植しました。メッシュ送信とチャット分割を除き、時刻処理と履歴表示を Tab5 向けに変更しています。GPLv3 本文は LICENSE、nbtk/azarashi 由来のコード表の MIT 表記は src/QzssDcrCodeTables.LICENSE にあります。
