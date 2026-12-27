# Tab5 Web Flasher

Tab5向けのビルド済み `.bin` を、ChromeまたはEdgeからUSB-C経由で書き込みます。ファームウェアはブラウザーで読み込み、選んだUSBシリアルポートへ直接送ります。ファームウェアをアップロードするサーバーは使いません。

## GitHub Pagesで公開

このリポジトリの`main`ブランチへ`webflasher/`またはワークフローを変更してpushすると、GitHub Actionsがページを公開します。初回はGitHubリポジトリの **Settings → Pages → Build and deployment → Source** で **GitHub Actions** を選びます。

公開URLはActionsの`github-pages`環境に表示されます。通常は`https://<owner>.github.io/<repository>/`です。

## ローカルプレビュー

リポジトリのルートでローカルHTTPサーバーを起動します。

```powershell
py -m http.server 8000
```

ブラウザーで <http://localhost:8000/webflasher/> を開きます。

## 書き込み

1. `firmware.bin` または `firmware.factory.bin` を選びます。
2. USBポートを選択し、検出結果がESP32-P4であることを確認します。
3. ファイル名からモードを自動選択します。必要なら手動で切り替えます。
4. 内容とFlashアドレスを確認し、書き込みを開始します。

| イメージ | Flashアドレス | 内容 |
| --- | ---: | --- |
| `firmware.bin` | `0x10000` | アプリのみ。既存のブートローダー、パーティション、設定を維持 |
| `firmware.factory.bin` | `0x0` | PlatformIOの結合イメージ。先頭の空白の後にブートローダー、パーティション、アプリを含み、保存済み設定を初期化 |

通常の更新では `firmware.bin` を使います。初回導入や復旧で工場イメージを使う場合は、画面の確認を読んでから進めてください。

## ネットワークと対応ブラウザー

GitHub PagesからHTTPSで配信します。フラッシュ処理にはEspressifの `esptool-js` を使い、必要なJavaScriptモジュールをunpkg.comから読み込みます。インターネット接続が必要です。ファームウェアは外部サーバーへ送信しません。

Web Serial APIに対応するChromeまたはEdgeを使ってください。HTTPSまたはlocalhostで開きます。書き込み中はUSBシリアルポートをPlatformIOやシリアルモニターで開かないでください。
