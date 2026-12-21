---
title: 作る
description: Ampify 用のテーマ、スニペット、拡張機能を作り、Apple Music でそのまま確かめ、カタログで共有します。
---

# Ampify のものを作る

テーマは、いくつかのテキストファイルが入ったフォルダーです。拡張機能は、JavaScript または TypeScript のファイルと
マニフェストです。必要なのは Ampify、Apple Music、ターミナルだけ。コンパイルもアカウント作成もいりません。詳しい
ドキュメントは英語です。

1. **動くものから始める。**
   `ampify new theme my-theme` (`extension`、`snippet`、`app` も可) で、ひな形が今のフォルダーに作られます。
   最初から動きます。

2. **その場で確かめる。**
   `ampify dev my-theme` はオンにして、保存のたびに読み込み直します。Apple Music の再起動はいりません。

3. **変える場所を見つける。**
   Apple Music の各領域には `.sidebar`、`.playbar`、`.track-row` のような固定の名前があります
   ([全一覧](../themes/names.md))。それ以外は `ampify devtools` のあとに `ampify inspect` を実行します。

4. **形にする。**
   色は `colors.ini`、そのほかは `user.css` に書きます。テーマ独自の設定も持たせられます。
   [テーマの形式](../themes/format.md)を参照してください。

5. **機能を足す。**
   拡張機能は `Ampify` API を使います。プレーヤー、メニュー、パネル、保存などです。権限はインストール前に
   表示されます。[拡張機能ガイド](../extensions/guide.md)と [API](../extensions/api.md) を参照してください。

6. **確認する。**
   `ampify validate my-theme` は、カタログと同じルールでチェックします。

7. **共有する。**
   `ampify publish my-theme` が、[公開カタログ](https://github.com/Shirowwww/ampify-catalog)への pull request を
   代わりに開きます。取り込まれると、Marketplace と[ギャラリー](themes.html)に表示されます。
   [5 つの手順](../extensions/catalog.md#propose-an-element-in-five-steps)を参照してください。
{: .steps}

## やり方はひとつ

テーマ、スニペット、拡張機能は、同じ道具を使います。

| やりたいこと | 使うもの |
|---|---|
| 設定を用意する | マニフェストの [`settings`](../extensions/manifest.md#settings) |
| 名前、説明、設定を翻訳する | マニフェストの `translations` |
| 再生バーの位置に合わせる | `@setting bar-position` |
| 再生中のアートワークの色を使う | CSS は `--art-1` から `--art-3`、JavaScript は `Ampify.color.playing()` |
| 画面を組み立てる | `Ampify.ui` の[ノード](../extensions/api-interface.md#nodes)、または `Ampify.React` |

[テーマがほかに渡すもの](../themes/layouts.md#what-snippets-and-extensions-read)もあります。

## Spicetify から来た方へ

Spicetify の `color.ini` はそのまま使えます。`user.css` は、Spotify のクラスを Ampify の名前に書き換えます。
[引き継げるもの](../themes/spicetify.md)を参照してください。

## ライセンス

Ampify は PolyForm Noncommercial License 1.0.0 です。商用以外なら自由に使え、作者の表示は残します。

Ampify の公開されている形式と API で作ったものはあなたのもので、商用かどうかを問わず、好きなライセンスを選べます。
`ampify new` のひな形とサンプルは MIT ライセンスです。

## さらに進むには

- [5 分でテーマを作る](../themes/guide.md)
- [テーマの形式](../themes/format.md)、[プロパティ](../themes/properties.md)、[効果](../themes/effects.md)、
  [レイアウト](../themes/layouts.md)
- [拡張機能を書く](../extensions/guide.md)と[そのマニフェスト](../extensions/manifest.md)
- [コマンドライン](../cli.md)
