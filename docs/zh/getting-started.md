---
title: 快速开始
description: 安装 Ampify、选择主题、回到原版 Apple Music，以及 Apple Music 更新后 Ampify 关闭时该怎么办。
---

# Ampify 快速开始

安装 Ampify，像平时一样打开 Apple Music，然后在 Marketplace 里选一个主题。详细文档为英文。

你需要 Windows 10 或 11（x64），以及从 Microsoft Store 安装并已登录的 Apple Music。Ampify 从不索要你的 Apple ID，
也从不修改 Apple Music 的文件。

## 安装

先关闭 Apple Music，时钟旁通知区域里的也要退出。然后任选一种方式。

**用 PowerShell。** 从“开始”菜单打开它，粘贴这一行，按 Enter：

```powershell
irm https://raw.githubusercontent.com/Shirowwww/ampify/main/scripts/install.ps1 | iex
```

它会下载最新版本、校验，然后启动安装程序。

**用 zip 压缩包。**

1. 从[最新版本](https://github.com/Shirowwww/ampify/releases/latest)下载 `ampify-<version>-windows-x64.zip`。
2. 右键单击它，选**全部解压缩**。直接在压缩包里运行安装程序是不行的。
3. 在新文件夹里双击 `ampify_setup.exe`。

如果 Windows 显示“Windows 已保护你的电脑”，点**更多信息**，再点**仍要运行**：Ampify 还没有代码签名。
看到别的提示？请查看[故障排除](../troubleshooting.md#windows-or-an-antivirus-blocks-ampify)。

## 打开 Apple Music

用平时的图标打开，Ampify 会一起加载。你会看到：

- 侧边栏底部的 **Ampify**：这是 Marketplace；
- Apple Music 设置“高级”下的 **Ampify**：Ampify 的设置；
- 播放栏右侧的**正在播放**按钮：全屏播放器（按 Esc 关闭）。

## 选择主题

刚装好时，Apple Music 看起来和原来一样。要改变它：

1. 点侧边栏里的 **Ampify**。
2. 在**主题**下，点你喜欢的主题上的**安装**。立即生效。
3. 如果主题有多种配色，比如 Dark 和 Light，在它的菜单里选一种。

![Apple Music 里的 Marketplace](../assets/home/market.webp)

| 名词 | 含义 |
|---|---|
| 主题 | 改变 Apple Music 的外观。一次只能用一个 |
| 代码片段 | 叠加在任何主题之上的一处小改动 |
| 扩展 | 增加一项功能 |
| 应用 | 在侧边栏增加一个页面 |

在正在使用的主题上点**关闭**，即可恢复 Apple 的外观。

## 添加扩展

从 Marketplace 安装。需要权限的扩展，会在你同意之前列出来。

**播放守护**会重新启动卡住的歌曲，它随 Ampify 自带，默认开启。**平衡杜比全景声歌曲的音量**默认关闭，
打开后会把偏小声的全景声歌曲调到和其他歌曲一样响。

## 修改设置

打开 Apple Music 的**设置 > Ampify**。改动立即生效，搜索框会查找所有标签页。

| 标签页 | 内容 |
|---|---|
| 外观 | 主题及其设置、强调色、播放栏、侧边栏、代码片段 |
| 行为 | 关闭 Apple Music、点击专辑、收到通知时的动作 |
| 全屏 | 全屏播放器和歌词 |
| 声音和扩展 | 每个扩展的开关及其设置 |
| 高级 | 网络、稳定性、更新和帮助 |

任何主题下，播放栏都可以放在顶部或底部：**外观 > 播放栏**。

在**外观**里，指向某个选项时，小窗口会显示它的效果。点击即可保留，**撤销**会恢复上一个。

![“外观”标签页：主题图片和预览每个选项的小窗口](../assets/home/look.webp)

## 选择语言

Ampify 跟随 Windows 的语言，支持简体中文、英语、法语、德语、西班牙语、葡萄牙语、俄语、日语、意大利语和韩语。
要固定某种语言，在终端里运行下面的命令，然后重启 Apple Music：

```
ampify config language zh
```

可用 `en`、`fr`、`de`、`es`、`pt`、`ru`、`ja`、`zh`、`it`、`ko`。`ampify config language ""` 重新跟随 Windows。

## 回到原版 Apple Music

- **只去掉主题：**在正在使用的主题上点**关闭**，或点列表末尾的**恢复 Apple Music 原本的外观**。
- **暂时关掉 Ampify：**在终端运行 `ampify restore`，用 `ampify apply` 重新打开。
- **卸载：**在 Windows 设置的**应用 > 已安装的应用**里找到“Ampify for Apple Music”，点**卸载**。

更多细节和更新说明见[英文页面](../updates.md)。

## Ampify 关闭了

Apple Music 以原本的外观打开，并弹出通知。原因有两种。

| 通知 | 原因 | 怎么办 |
|---|---|---|
| “Ampify 跳过了这次启动” | Apple Music 连续两次在启动时自行关闭 | 关闭 Apple Music 再打开 |
| “Ampify 暂时无法加载” | Apple Music 更新了，播放器有变化 | 不用做什么。下一次 Ampify 更新会让它回来 |

没有看到通知？运行 `ampify apply`，然后重启 Apple Music。其他问题见[故障排除](../troubleshooting.md)。
