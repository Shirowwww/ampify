---
title: Loslegen
description: Ampify installieren, ein Design wählen, zum ursprünglichen Apple Music zurückkehren und was zu tun ist, wenn Ampify sich nach einem Update von Apple Music ausschaltet.
---

# Loslegen mit Ampify

Installieren Sie Ampify, öffnen Sie Apple Music wie gewohnt und wählen Sie im Marketplace ein Design. Die ausführliche
Dokumentation ist auf Englisch.

Sie brauchen Windows 10 oder 11 (x64) und Apple Music aus dem Microsoft Store, angemeldet. Ampify fragt nie nach Ihrer
Apple-ID und ändert nie die Dateien von Apple Music.

## Installieren

Beenden Sie zuerst Apple Music, auch im Infobereich neben der Uhr. Wählen Sie dann einen der beiden Wege.

**Mit PowerShell.** Öffnen Sie es über das Startmenü, fügen Sie diese Zeile ein und drücken Sie die Eingabetaste:

```powershell
irm https://raw.githubusercontent.com/Shirowwww/ampify/main/scripts/install.ps1 | iex
```

Sie lädt die neueste Version herunter, prüft sie und startet das Installationsprogramm.

**Mit der Zip-Datei.**

1. Laden Sie `ampify-<version>-windows-x64.zip` von der
   [neuesten Version](https://github.com/Shirowwww/ampify/releases/latest) herunter.
2. Rechtsklick, **Alle extrahieren**. Aus der Zip-Datei heraus funktioniert die Installation nicht.
3. Doppelklicken Sie im neuen Ordner auf `ampify_setup.exe`.

Zeigt Windows „Der Computer wurde durch Windows geschützt“, klicken Sie auf **Weitere Informationen** und dann auf
**Trotzdem ausführen**: Ampify ist noch nicht signiert. Eine andere Meldung? Siehe
[Fehlerbehebung](../troubleshooting.md#windows-or-an-antivirus-blocks-ampify).

## Apple Music öffnen

Nehmen Sie das gewohnte Symbol: Ampify wird mitgeladen. Sie finden:

- **Ampify** unten in der Seitenleiste: den Marketplace;
- **Ampify** in den Einstellungen von Apple Music, unter „Erweitert“: die Einstellungen von Ampify;
- einen Knopf **Jetzt läuft** rechts in der Wiedergabeleiste: den Vollbild-Player (Esc schließt ihn).

## Ein Design wählen

Direkt nach der Installation sieht Apple Music aus wie vorher. So ändern Sie das:

1. Klicken Sie in der Seitenleiste auf **Ampify**.
2. Klicken Sie unter **Designs** beim gewünschten Design auf **Installieren**. Es gilt sofort.
3. Hat es mehrere Farbschemata, etwa Dark und Light, wählen Sie eines in seinem Menü.

![Der Marketplace in Apple Music](../assets/home/market.webp)

| Wort | Bedeutung |
|---|---|
| Design | Ändert das Aussehen von Apple Music. Immer nur eines |
| Snippet | Eine kleine optische Änderung, zusätzlich zu jedem Design |
| Erweiterung | Fügt eine Funktion hinzu |
| App | Fügt der Seitenleiste eine Seite hinzu |

**Deaktivieren** beim aktiven Design bringt das Apple-Aussehen zurück.

## Erweiterungen hinzufügen

Installieren Sie sie im Marketplace. Braucht eine Erweiterung eine Berechtigung, sehen Sie sie vor dem Bestätigen.

Der **Wiedergabe-Wächter**, der einen hängenden Titel neu startet, ist bei Ampify dabei und schon an.
**Lautstärke von Dolby-Atmos-Titeln angleichen** ist anfangs aus und hebt leise Atmos-Titel auf die Lautstärke der
anderen an.

## Einstellungen ändern

Öffnen Sie in Apple Music **Einstellungen > Ampify**. Änderungen gelten sofort, und die Suche durchsucht alle Tabs.

| Tab | Was Sie dort finden |
|---|---|
| Darstellung | Design und seine Einstellungen, Akzentfarbe, Wiedergabeleiste, Seitenleiste, Snippets |
| Verhalten | Was Apple Music beim Schließen, beim Klick auf ein Album oder bei Mitteilungen tut |
| Vollbild | Der Vollbild-Player und seine Songtexte |
| Ton und Erweiterungen | Ein Schalter pro Erweiterung, mit ihren Einstellungen |
| Erweitert | Netzwerk, Zuverlässigkeit, Updates und Hilfe |

Die Wiedergabeleiste kann bei jedem Design oben oder unten stehen: **Darstellung > Wiedergabeleiste**.

In **Darstellung** zeigt ein kleines Fenster, was eine Auswahl bewirkt, sobald der Zeiger darüber steht. Ein Klick
übernimmt sie, **Rückgängig** nimmt sie zurück.

![Der Reiter Darstellung mit den Designs und dem kleinen Vorschaufenster](../assets/home/look.webp)

## Die Sprache wählen

Ampify folgt der Sprache von Windows. Es spricht Deutsch, Englisch, Französisch, Spanisch, Portugiesisch, Russisch,
Japanisch, vereinfachtes Chinesisch, Italienisch und Koreanisch. Um eine Sprache festzulegen, geben Sie im Terminal
Folgendes ein und starten Apple Music neu:

```
ampify config language de
```

Möglich sind `en`, `fr`, `de`, `es`, `pt`, `ru`, `ja`, `zh`, `it` und `ko`. `ampify config language ""` folgt wieder
Windows.

## Zurück zu Apple Music

- **Nur das Design:** **Deaktivieren** beim aktiven Design oder **Look von Apple Music verwenden** am Ende der Liste.
- **Ampify eine Weile ausschalten:** `ampify restore` im Terminal, `ampify apply` schaltet es wieder ein.
- **Deinstallieren:** in den Windows-Einstellungen unter **Apps > Installierte Apps** bei „Ampify for Apple Music“ auf
  **Deinstallieren** klicken.

Mehr dazu und zu Updates steht auf [dieser englischen Seite](../updates.md).

## Ampify ist aus

Apple Music öffnet sich mit seinem eigenen Aussehen und eine Mitteilung sagt Bescheid. Dafür gibt es zwei Ursachen.

| Mitteilung | Warum | Was tun |
|---|---|---|
| „Ampify hat diesen Start übersprungen“ | Apple Music hat sich beim Start zweimal hintereinander selbst geschlossen | Apple Music schließen und neu öffnen |
| „Ampify kann hier nicht starten“ | Apple Music hat sich aktualisiert und sein Player hat sich geändert | Nichts. Das nächste Ampify-Update bringt es zurück |

Keine Mitteilung? Führen Sie `ampify apply` aus und starten Sie Apple Music neu. Alles Weitere unter
[Fehlerbehebung](../troubleshooting.md).
