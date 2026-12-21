---
title: Crea
description: Creare un tema, uno snippet o un'estensione per Ampify, vederlo dal vivo in Apple Music e condividerlo nel catalogo.
---

# Creare per Ampify

Un tema è una cartella con pochi file di testo. Un'estensione è un file JavaScript o TypeScript con un manifesto. Ti
servono Ampify, Apple Music e un terminale. Non c'è niente da compilare né account da creare. La documentazione
dettagliata è in inglese.

1. **Parti da qualcosa che funziona.**
   `ampify new theme my-theme` (o `extension`, `snippet`, `app`) crea un modello nella cartella corrente. Funziona già.

2. **Guardalo dal vivo.**
   `ampify dev my-theme` lo attiva e lo ricarica a ogni salvataggio, senza riavviare Apple Music.

3. **Trova cosa modificare.**
   Le aree di Apple Music hanno nomi stabili, come `.sidebar`, `.playbar` o `.track-row`
   ([elenco completo](../themes/names.md)). Per il resto esegui `ampify devtools`, poi `ampify inspect`.

4. **Dagli forma.**
   I colori vanno in `colors.ini`, tutto il resto in `user.css`. Un tema può offrire le proprie impostazioni. Vedi
   [il formato dei temi](../themes/format.md).

5. **Oppure aggiungi una funzione.**
   Le estensioni usano l'API `Ampify`: lettore, menu, pannelli, archiviazione e altro. I permessi sono mostrati prima
   dell'installazione. Vedi [la guida alle estensioni](../extensions/guide.md) e [l'API](../extensions/api.md).

6. **Controlla.**
   `ampify validate my-theme` applica le stesse regole del catalogo.

7. **Condividi.**
   `ampify publish my-theme` apre per te una pull request nel
   [catalogo pubblico](https://github.com/Shirowwww/ampify-catalog). Una volta accettata, compare nel Marketplace e
   nella [galleria](themes.html). Vedi [i cinque passi](../extensions/catalog.md#propose-an-element-in-five-steps).
{: .steps}

## Un solo modo per ogni cosa

Temi, snippet ed estensioni usano gli stessi strumenti.

| Per... | Usa |
|---|---|
| Offrire impostazioni | Il campo [`settings`](../extensions/manifest.md#settings) del manifesto |
| Tradurre nome, descrizione e impostazioni | Il campo `translations` del manifesto |
| Seguire la posizione della barra di riproduzione | `@setting bar-position` |
| Usare i colori della copertina in ascolto | Da `--art-1` a `--art-3` in CSS, `Ampify.color.playing()` in JavaScript |
| Costruire un'interfaccia | I [nodi](../extensions/api-interface.md#nodes) di `Ampify.ui`, o `Ampify.React` |

[Che cosa un tema trasmette](../themes/layouts.md#what-snippets-and-extensions-read) a snippet ed estensioni.

## Se vieni da Spicetify

Un `color.ini` di Spicetify funziona così com'è. Lo `user.css` richiede i nomi di Ampify al posto delle classi di
Spotify. [Che cosa si può riusare](../themes/spicetify.md).

## Licenze

Ampify è distribuito con la licenza PolyForm Noncommercial 1.0.0: libero per ogni uso non commerciale, citando l'autore.

Quello che crei con i formati e l'API documentati di Ampify è tuo, con la licenza che preferisci, commerciale o no. I
modelli di `ampify new` e gli esempi hanno licenza MIT.

## Per continuare

- [Un tema in cinque minuti](../themes/guide.md)
- [Formato dei temi](../themes/format.md), [proprietà](../themes/properties.md), [effetti](../themes/effects.md) e
  [disposizioni](../themes/layouts.md)
- [Scrivere un'estensione](../extensions/guide.md) e [il suo manifesto](../extensions/manifest.md)
- [La riga di comando](../cli.md)
