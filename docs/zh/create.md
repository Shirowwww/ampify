---
title: 创作
description: 为 Ampify 制作主题、代码片段或扩展，在 Apple Music 中实时查看，并分享到目录。
---

# 为 Ampify 创作

主题是一个装着几个文本文件的文件夹。扩展是一个 JavaScript 或 TypeScript 文件加一份清单。你只需要 Ampify、
Apple Music 和一个终端，不用编译，也不用注册账号。详细文档为英文。

1. **从能运行的东西开始。**
   `ampify new theme my-theme`（也可以是 `extension`、`snippet`、`app`）会在当前文件夹生成一份模板，本来就能运行。

2. **实时查看。**
   `ampify dev my-theme` 启用它，并在每次保存时重新加载，不用重启 Apple Music。

3. **找到要改的地方。**
   Apple Music 的各个区域有固定名称，例如 `.sidebar`、`.playbar`、`.track-row`（[完整列表](../themes/names.md)）。
   其他地方，先运行 `ampify devtools`，再运行 `ampify inspect`。

4. **塑造它。**
   颜色写在 `colors.ini` 里，其余写在 `user.css` 里。主题可以有自己的设置。参见[主题格式](../themes/format.md)。

5. **或者增加功能。**
   扩展使用 `Ampify` API：播放器、菜单、面板、存储等。安装前会列出权限。参见
   [扩展指南](../extensions/guide.md)和 [API](../extensions/api.md)。

6. **检查。**
   `ampify validate my-theme` 使用和目录相同的规则。

7. **分享。**
   `ampify publish my-theme` 会替你向[公共目录](https://github.com/Shirowwww/ampify-catalog)提交 pull request。
   合并后，它会出现在 Marketplace 和[展示页](themes.html)中。参见
   [五个步骤](../extensions/catalog.md#propose-an-element-in-five-steps)。
{: .steps}

## 一件事，一种做法

主题、代码片段和扩展使用同一套工具。

| 想要…… | 使用 |
|---|---|
| 提供设置 | 清单里的 [`settings`](../extensions/manifest.md#settings) |
| 翻译名称、描述和设置 | 清单里的 `translations` |
| 跟随播放栏的位置 | `@setting bar-position` |
| 使用正在播放的封面颜色 | CSS 中用 `--art-1` 到 `--art-3`，JavaScript 中用 `Ampify.color.playing()` |
| 搭建界面 | `Ampify.ui` 的[节点](../extensions/api-interface.md#nodes)，或 `Ampify.React` |

[主题会传给代码片段和扩展的内容](../themes/layouts.md#what-snippets-and-extensions-read)。

## 从 Spicetify 过来

Spicetify 的 `color.ini` 可以直接使用。`user.css` 要把 Spotify 的类名换成 Ampify 的名称。
[哪些能沿用](../themes/spicetify.md)。

## 许可证

Ampify 采用 PolyForm Noncommercial License 1.0.0：除商业用途外可自由使用，并需保留署名。

用 Ampify 公开的格式和 API 做出来的东西归你所有，可以选任何许可证，商用与否都行。`ampify new` 的模板和示例采用
MIT 许可证。

## 继续深入

- [五分钟做一个主题](../themes/guide.md)
- [主题格式](../themes/format.md)、[属性](../themes/properties.md)、[效果](../themes/effects.md)和
  [布局](../themes/layouts.md)
- [编写扩展](../extensions/guide.md)和[它的清单](../extensions/manifest.md)
- [命令行](../cli.md)
