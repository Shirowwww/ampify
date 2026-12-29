---
title: はじめに
description: Ampify のインストール、テーマの選び方、元の Apple Music に戻す方法、そして Apple Music の更新後に Ampify がオフになったときの対処。
---

# Ampify をはじめる

Ampify をインストールして、いつもどおり Apple Music を開き、Marketplace でテーマを選びます。詳しいドキュメントは
英語です。

必要なのは、Windows 10 または 11 (x64) と、サインイン済みの Microsoft Store 版 Apple Music です。Ampify が
Apple ID を尋ねることも、Apple Music のファイルを書き換えることもありません。

## インストール

先に Apple Music を閉じます。時計の横の通知領域からも終了してください。次の 2 つの方法のどちらかを使います。

**PowerShell で。** スタートメニューから開き、次の行を貼り付けて Enter キーを押します。

```powershell
irm https://raw.githubusercontent.com/Shirowwww/ampify/main/scripts/install.ps1 | iex
```

最新版をダウンロードし、確認してから、インストーラーを起動します。

**zip で。**

1. [最新のリリース](https://github.com/Shirowwww/ampify/releases/latest)から
   `ampify-<version>-windows-x64.zip` をダウンロードします。
2. 右クリックして**すべて展開**を選びます。zip の中から実行しても動きません。
3. できたフォルダーの `ampify_setup.exe` をダブルクリックします。

「WindowsによってPCが保護されました」と表示されたら、**詳細情報**、続いて**実行**をクリックします。Ampify には
まだコード署名がありません。ほかのメッセージが出る場合は
[トラブルシューティング](../troubleshooting.md#windows-or-an-antivirus-blocks-ampify)を見てください。

## Apple Music を開く

いつものアイコンから開けば、Ampify も読み込まれます。次のものが増えています。

- サイドバーの一番下の **Ampify**: Marketplace です。
- Apple Music の設定の「詳細」にある **Ampify**: Ampify の設定です。
- 再生バーの右側の**再生中**ボタン: フルスクリーンプレーヤーです (Esc で閉じます)。

## テーマを選ぶ

インストール直後の Apple Music は、見た目が変わりません。変えるには次のようにします。

1. サイドバーの **Ampify** をクリックします。
2. **テーマ**で、好きなものの**インストール**をクリックします。すぐに適用されます。
3. Dark と Light のようにカラースキームがいくつかある場合は、テーマのメニューから選びます。

![Apple Music の中の Marketplace](../assets/home/market.webp)

| 言葉 | 意味 |
|---|---|
| テーマ | Apple Music の見た目を変えます。一度に 1 つだけです |
| スニペット | どのテーマにも足せる、小さな見た目の変更です |
| 拡張機能 | 機能を追加します |
| アプリ | サイドバーにページを追加します |

使用中のテーマの**オフにする**を押すと、Apple の見た目に戻ります。

## 拡張機能を追加する

Marketplace からインストールします。権限が必要な拡張機能は、同意する前に内容が表示されます。

止まってしまった曲を再始動する**再生ガード**は Ampify に含まれていて、最初からオンです。
**Dolby Atmos の曲の音量をそろえる**は最初はオフで、音が小さい Atmos の曲をほかの曲と同じ音量にします。

## 設定を変える

Apple Music の**設定 > Ampify** を開きます。変更はすぐに反映され、検索はすべてのタブが対象です。

| タブ | 内容 |
|---|---|
| 外観 | テーマとその設定、アクセントカラー、再生バー、サイドバー、スニペット |
| 動作 | Apple Music を閉じたとき、アルバムをクリックしたとき、通知が来たときの動き |
| 全画面 | フルスクリーンプレーヤーと歌詞 |
| サウンドと拡張機能 | 拡張機能ごとのスイッチと設定 |
| 詳細 | ネットワーク、安定性、アップデート、ヘルプ |

再生バーは、どのテーマでも上か下に置けます。**外観 > 再生バー**で選びます。

**外観**では、ポインタを合わせた選択肢の効果を小さなウインドウが見せてくれます。クリックで決定、**元に戻す**で前の状態に戻ります。

![「外観」タブ：テーマの画像と、選択を試着する小さなウインドウ](../assets/home/look.webp)

## 言語を選ぶ

Ampify は Windows の言語に従います。対応しているのは、日本語、英語、フランス語、ドイツ語、スペイン語、
ポルトガル語、ロシア語、簡体字中国語、イタリア語、韓国語です。言語を固定するには、ターミナルで次を実行して、
Apple Music を再起動します。

```
ampify config language ja
```

指定できるのは `en`、`fr`、`de`、`es`、`pt`、`ru`、`ja`、`zh`、`it`、`ko` です。`ampify config language ""` で
Windows の言語に戻ります。

## 元の Apple Music に戻す

- **テーマだけ外す:** 使用中のテーマの**オフにする**、または一覧の最後の **Apple Music の見た目に戻す**を押します。
- **Ampify をしばらくオフにする:** ターミナルで `ampify restore` を実行します。`ampify apply` で戻せます。
- **アンインストール:** Windows の設定の **アプリ > インストールされているアプリ**で「Ampify for Apple Music」を
  **アンインストール**します。

詳しい手順とアップデートについては、[英語のページ](../updates.md)を見てください。

## Ampify がオフになった

Apple Music が元の見た目で開き、通知が表示されます。原因は 2 つあります。

| 通知 | 理由 | 対処 |
|---|---|---|
| 「Ampify は今回の起動をスキップしました」 | Apple Music が起動時に 2 回続けて勝手に終了した | Apple Music を閉じて、もう一度開きます |
| 「Ampify を読み込めません」 | Apple Music が更新され、プレーヤーが変わった | 何もしなくて大丈夫です。次の Ampify の更新で戻ります |

通知がなかった場合は、`ampify apply` を実行して Apple Music を再起動します。そのほかは
[トラブルシューティング](../troubleshooting.md)を見てください。
