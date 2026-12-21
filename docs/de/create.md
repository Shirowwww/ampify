---
title: Erstellen
description: Ein Design, ein Snippet oder eine Erweiterung für Ampify bauen, live in Apple Music sehen und im Katalog teilen.
---

# Für Ampify erstellen

Ein Design ist ein Ordner mit ein paar Textdateien. Eine Erweiterung besteht aus einer JavaScript- oder
TypeScript-Datei und einem Manifest. Sie brauchen Ampify, Apple Music und ein Terminal. Nichts zu kompilieren, kein
Konto anzulegen. Die ausführliche Dokumentation ist auf Englisch.

1. **Mit etwas Funktionierendem beginnen.**
   `ampify new theme mein-design` (oder `extension`, `snippet`, `app`) legt eine Vorlage im aktuellen Ordner an. Sie
   läuft bereits.

2. **Live ansehen.**
   `ampify dev mein-design` schaltet es ein und lädt es bei jedem Speichern neu, ohne Apple Music neu zu starten.

3. **Herausfinden, was Sie gestalten.**
   Die Bereiche von Apple Music haben feste Namen, etwa `.sidebar`, `.playbar` oder `.track-row`
   ([ganze Liste](../themes/names.md)). Für alles andere: `ampify devtools`, dann `ampify inspect`.

4. **Formen.**
   Farben kommen in `colors.ini`, alles andere in `user.css`. Ein Design kann eigene Einstellungen anbieten. Siehe
   [das Design-Format](../themes/format.md).

5. **Oder eine Funktion hinzufügen.**
   Erweiterungen nutzen die API `Ampify`: Player, Menüs, Panels, Speicher und mehr. Berechtigungen werden vor der
   Installation angezeigt. Siehe [den Leitfaden](../extensions/guide.md) und [die API](../extensions/api.md).

6. **Prüfen.**
   `ampify validate mein-design` wendet dieselben Regeln an wie der Katalog.

7. **Teilen.**
   `ampify publish mein-design` öffnet für Sie einen Pull Request im
   [öffentlichen Katalog](https://github.com/Shirowwww/ampify-catalog). Nach der Annahme erscheint es im Marketplace
   und in [der Galerie](themes.html). Siehe
   [die fünf Schritte](../extensions/catalog.md#propose-an-element-in-five-steps).
{: .steps}

## Ein Weg für jede Sache

Designs, Snippets und Erweiterungen teilen sich ihre Werkzeuge.

| Um ... | Nutzen Sie |
|---|---|
| Einstellungen anzubieten | Das Feld [`settings`](../extensions/manifest.md#settings) im Manifest |
| Name, Beschreibung und Einstellungen zu übersetzen | Das Feld `translations` im Manifest |
| der Position der Wiedergabeleiste zu folgen | `@setting bar-position` |
| die Farben des laufenden Covers zu verwenden | `--art-1` bis `--art-3` in CSS, `Ampify.color.playing()` in JavaScript |
| eine Oberfläche zu bauen | Die [Knoten](../extensions/api-interface.md#nodes) von `Ampify.ui` oder `Ampify.React` |

[Was ein Design weitergibt](../themes/layouts.md#what-snippets-and-extensions-read) an Snippets und Erweiterungen.

## Von Spicetify kommen

Eine `color.ini` von Spicetify funktioniert unverändert. Die `user.css` braucht die Namen von Ampify statt der Klassen
von Spotify. [Was sich übernehmen lässt](../themes/spicetify.md).

## Lizenzen

Ampify steht unter der PolyForm Noncommercial License 1.0.0: frei für jede nicht kommerzielle Nutzung, mit
Namensnennung.

Was Sie mit den dokumentierten Formaten und der API von Ampify bauen, gehört Ihnen, unter der Lizenz Ihrer Wahl,
kommerziell oder nicht. Die Vorlagen von `ampify new` und die Beispiele stehen unter der MIT-Lizenz.

## Weiterlesen

- [Ein Design in fünf Minuten](../themes/guide.md)
- [Design-Format](../themes/format.md), [Eigenschaften](../themes/properties.md), [Effekte](../themes/effects.md) und
  [Layouts](../themes/layouts.md)
- [Eine Erweiterung schreiben](../extensions/guide.md) und [ihr Manifest](../extensions/manifest.md)
- [Die Befehlszeile](../cli.md)
