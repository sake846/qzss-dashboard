# 第三者ソフトウェア・データのライセンス表示

調査日: 2027-01-01

この文書は、みちびき災危通報ダッシュボードのソースコード、ファームウェア、同梱データ、および生成ツールについて、確認できた第三者の出典と利用条件を記録します。第三者のライセンスやデータ利用条件は、このリポジトリの [GPL v3](LICENSE) によって置き換わりません。

## ソフトウェア

| 対象・リポジトリ内の場所 | 出典・確認した版 | ライセンス | 配布時の表示 |
| --- | --- | --- | --- |
| プロジェクトの独自コード | このリポジトリ | GNU GPL v3 | [LICENSE](LICENSE) |
| GNSS・災危通報処理の参照・移植部分 | [Meshtastic firmware](https://github.com/meshtastic/firmware)、参照時のコミット c88781fb138f9c806a528cb1ea41ad751354e413 | GPL v3 | 移植・派生部分はこのリポジトリの GPL v3 表示に含めています。上流のライセンスと著作権表示も確認してください。 |
| DCR/DCXコード表 | src/QzssDcrCodeTables.h、[nbtk/azarashi](https://github.com/nbtk/azarashi) 由来 | MIT | [src/QzssDcrCodeTables.LICENSE](src/QzssDcrCodeTables.LICENSE) |
| 水槽レンダラー、シミュレーション、背景画像データ | lib/Aquarium/、[Aquarium Espresso](https://github.com/mochimochi-man/Aquarium_Espresso) 由来 | MIT | [lib/Aquarium/LICENSE](lib/Aquarium/LICENSE)。上流 README は同梱画像を Grok と Gemini で生成したものと説明しています。 |
| USBHostSerial のラッパー | lib/UsbVcpHost/、[bertmelis/USBHostSerial](https://github.com/bertmelis/USBHostSerial) のコミット 3608e9a9e2680a2001f82b91421c8830399ebf43 を基にしたスナップショット | MIT | [lib/UsbVcpHost/LICENSE-USBHostSerial](lib/UsbVcpHost/LICENSE-USBHostSerial) |
| Espressif USB Host CDC/VCP、CH34x、CP210x、FTDI ドライバー | lib/UsbVcpHost/src/ | Apache License 2.0 | lib/UsbVcpHost/LICENSE-usb_host_* の各ライセンスファイル |
| M5Unified | PlatformIO 依存、0.3.1 | MIT | [上流ライセンス](https://github.com/m5stack/M5Unified/blob/0.3.1/LICENSE) |
| M5GFX | PlatformIO 依存、0.3.1 | MIT。内包するフォント等には個別ライセンスがあります。 | [上流 LICENSE](https://github.com/m5stack/M5GFX/blob/0.3.1/LICENSE)、[上流の内包物・ライセンス一覧](https://github.com/m5stack/M5GFX/blob/0.3.1/README.md) |
| Arduino-ESP32 | PlatformIO platform pioarduino 55.03.312 が選択する 3.3.12 | LGPL-2.1 | [該当版のライセンス](https://github.com/espressif/arduino-esp32/blob/3.3.12/LICENSE.md)。ESP32-P4用ビルドでリンクされるフレームワークです。 |
| ESP-IDF | 同 platform が選択する 5.5.5 | Apache License 2.0、およびコンポーネントごとのライセンス | [Espressif の著作権・ライセンス一覧](https://docs.espressif.com/projects/esp-idf/en/v5.5.5/esp32/COPYRIGHT.html) |

M5GFX は LovyanGFX、TJpgDec、Pngle、QRCode、result、および複数のフォントを含みます。上流 README には FreeBSD、MIT、BSD-2-Clause、BSD-3-Clause、IPA Font License などの表示があります。M5GFX を含むファームウェアを再配布する場合は、上流の該当版のソースに付属する個別表示も保持してください。

PlatformIO のバージョン固定は platformio.ini にあります。Arduino-ESP32 と ESP-IDF はビルド時に取得される依存物で、このリポジトリにはフレームワーク全体のソース・ライセンス一式を複製していません。ファームウェアバイナリを再配布する場合は、GPL v3 の対応ソース提供に加え、リンクされる LGPL-2.1 部分と ESP-IDF コンポーネントの各条件を、配布するビルド構成に合わせて満たしてください。

## 地図・行政界・河川データ

| 同梱データ・生成元 | 出典 | 確認した利用条件と帰属 |
| --- | --- | --- |
| 日本の背景地図 src/japan_s8.topojson、生成済み地図 src/JapanMapData.h | [winterwang/japan-map](https://github.com/winterwang/japan-map) | 上流リポジトリは地図データをパブリックドメインとして公開しています。 |
| 周辺陸地 src/SurroundingMapData.h | [Natural Earth 50m Land](https://www.naturalearthdata.com/downloads/50m-physical-vectors/50m-land/) | Natural Earth の地図データはパブリックドメインです。利用条件は[公式 Terms of Use](https://www.naturalearthdata.com/about/terms-of-use/)を参照してください。 |
| 予報区、津波沿岸、海域など src/JmaAreas.h | [気象庁 予報区等GISデータ](https://www.data.jma.go.jp/developer/gis.html) | 気象庁ホームページの[利用規約](https://www.jma.go.jp/jma/kishou/info/coment.html)に従います。原則として出典とURLを記し、加工した場合は加工した旨を記載します。 |
| 県境、海岸線、行政区・政令指定都市の区 src/JmaPrefectureBoundaries.h、src/AdministrativeWards.h | [国土数値情報 行政区域データ N03-2025](https://nlftp.mlit.go.jp/ksj/gml/datalist/KsjTmplt-N03-2025.html) | 国土交通省のページにある CC BY 4.0。表示例:「国土交通省 国土数値情報（行政区域データ N03-2025）を加工して作成」。 |
| 洪水表示用の河川中心線 src/FloodRiverData.h | [NII Geoshape 河川データセット](https://geoshape.ex.nii.ac.jp/river/index.html.ja) が提供する形状。元データは国土交通省 [国土数値情報 W05（平成18～21年度）](https://nlftp.mlit.go.jp/ksj/jpgis/datalist/KsjTmplt-W05.html) | 国土交通省の W05 データページに記載された使用許諾条件は **非商用** です。NII の配信形式に変換・簡略化した FloodRiverData.h にもこの条件が関係します。 |

気象庁データの表示・加工に関する帰属例は「気象庁『予報区等GISデータ』を加工して作成（URL: 上記ページ）」です。気象庁が作成・承認した公式アプリと誤認される表示はしません。

河川データはこのリポジトリのコード全体の GPL v3 表示とは別の利用条件を持ちます。特に、河川データを含む配布物を商用利用する場合、この W05 データをそのまま同梱したり再利用したりできるとは扱わないでください。

## DCR/DCX デモ用データ

src/DemoSentences.h に含むデモ電文は、内閣府・準天頂衛星システムサービスの公式試験配信資料から再構成しています。出典は [DCR 試験用データ配信](https://qzss.go.jp/technical/dod/dc-report/test-data-distribution.html)、[DCR 詳細資料](https://qzss.go.jp/technical/dod/dc-report/isos7j000000nm5h-att/details_202701.pdf)、[DCX 試験用データ配信](https://qzss.go.jp/technical/dod/dc-report/dcx-test-data-distribution.html)、[DCX 詳細資料](https://qzss.go.jp/technical/dod/dc-report/rnhmsi0000003kh5-att/dcx_test_data_details_202701.pdf)です。試験配信ページは製品開発時の試験利用を目的として案内しています。

参照した公開ページと資料には、デモ電文を含む全ての二次配布に適用する個別のオープンライセンス表示を確認できませんでした。そのため、この文書は試験データの再配布を包括的に許諾する表明ではありません。デモ内容は実災害情報ではなく、再構成した試験データです。元の PDF をこのリポジトリに複製していません。

## 生成ツール

以下は tools/ のデータ生成時だけに使う Python パッケージです。ファームウェアには組み込まれません。Python パッケージ自体の版はリポジトリで固定していません。

| パッケージ | 用途 | ライセンス |
| --- | --- | --- |
| pyshp | ESRI Shapefile の読み込み | MIT |
| NumPy | GIS座標処理 | BSD-3-Clause |
| Shapely | GIS形状の処理 | BSD-3-Clause。利用する配布物に同梱される GEOS は LGPL-2.1。 |
| pypdf | 公式試験資料の読み取り | BSD-3-Clause |

生成ツールの Python 外部パッケージは requirements.txt 等で固定していません。生成を再現する場合は各パッケージの配布物に付属するライセンスと、Shapely が利用する GEOS の条件も確認してください。Node.js 側の生成スクリプトは Node.js 標準モジュールのみを使います。

## 配布物に含める表示

ソースまたはファームウェアを再配布する場合は、少なくともこの文書、[LICENSE](LICENSE)、同梱している MIT/Apache のライセンスファイルを一緒に配布し、上記でリンクした依存パッケージの該当版のライセンス・著作権表示も保持してください。M5GFX のフォント等の個別ライセンスも対象です。[LICENSE](LICENSE) の GPL v3 表示は、第三者のデータ条件や個別ライセンスを上書きしません。
