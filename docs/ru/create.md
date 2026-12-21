---
title: Создать
description: Сделайте тему, сниппет или расширение для Ampify, посмотрите их вживую в Apple Music и поделитесь ими в каталоге.
---

# Создавайте для Ampify

Тема — это папка с несколькими текстовыми файлами. Расширение — это файл JavaScript или TypeScript и манифест. Нужны
Ampify, Apple Music и терминал. Ничего компилировать не надо, аккаунт не нужен. Подробная документация написана
по-английски.

1. **Начните с того, что уже работает.**
   `ampify new theme my-theme` (или `extension`, `snippet`, `app`) создаёт заготовку в текущей папке. Она уже работает.

2. **Смотрите вживую.**
   `ampify dev my-theme` включает её и перезагружает при каждом сохранении, не перезапуская Apple Music.

3. **Найдите, что оформлять.**
   У зон Apple Music постоянные имена, например `.sidebar`, `.playbar` или `.track-row`
   ([весь список](../themes/names.md)). Для остального выполните `ampify devtools`, затем `ampify inspect`.

4. **Придайте форму.**
   Цвета задаются в `colors.ini`, всё остальное в `user.css`. Тема может иметь свои настройки. См.
   [формат темы](../themes/format.md).

5. **Или добавьте функцию.**
   Расширения используют API `Ampify`: плеер, меню, панели, хранилище и другое. Разрешения показываются до установки.
   См. [руководство по расширениям](../extensions/guide.md) и [API](../extensions/api.md).

6. **Проверьте.**
   `ampify validate my-theme` применяет те же правила, что и каталог.

7. **Поделитесь.**
   `ampify publish my-theme` открывает за вас pull request в
   [общедоступном каталоге](https://github.com/Shirowwww/ampify-catalog). После принятия работа появится в Marketplace
   и в [галерее](themes.html). См. [пять шагов](../extensions/catalog.md#propose-an-element-in-five-steps).
{: .steps}

## Один способ для каждой задачи

У тем, сниппетов и расширений общие инструменты.

| Чтобы... | Используйте |
|---|---|
| Дать настройки | Поле [`settings`](../extensions/manifest.md#settings) в манифесте |
| Перевести название, описание и настройки | Поле `translations` в манифесте |
| Учесть положение панели воспроизведения | `@setting bar-position` |
| Взять цвета обложки играющего трека | `--art-1` … `--art-3` в CSS, `Ampify.color.playing()` в JavaScript |
| Собрать интерфейс | [Узлы](../extensions/api-interface.md#nodes) `Ampify.ui` или `Ampify.React` |

[Что тема передаёт](../themes/layouts.md#what-snippets-and-extensions-read) сниппетам и расширениям.

## Если вы пришли из Spicetify

`color.ini` из Spicetify работает как есть. В `user.css` вместо классов Spotify нужны имена Ampify.
[Что переносится](../themes/spicetify.md).

## Лицензии

Ampify распространяется по лицензии PolyForm Noncommercial 1.0.0: свободно для любого некоммерческого использования с
указанием авторства.

То, что вы создаёте с помощью документированных форматов и API Ampify, принадлежит вам под любой лицензией на ваш
выбор, коммерческой или нет. Заготовки `ampify new` и примеры распространяются по лицензии MIT.

## Что почитать дальше

- [Тема за пять минут](../themes/guide.md)
- [Формат темы](../themes/format.md), [свойства](../themes/properties.md), [эффекты](../themes/effects.md) и
  [раскладки](../themes/layouts.md)
- [Как написать расширение](../extensions/guide.md) и [его манифест](../extensions/manifest.md)
- [Командная строка](../cli.md)
