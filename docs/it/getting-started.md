---
title: Per iniziare
description: Installare Ampify, scegliere un tema, tornare all'Apple Music originale, e cosa fare quando Ampify si spegne dopo un aggiornamento di Apple Music.
---

# Iniziare con Ampify

Installa Ampify, apri Apple Music come sempre e scegli un tema nel Marketplace. La documentazione dettagliata è in
inglese.

Ti servono Windows 10 o 11 (x64) e Apple Music dal Microsoft Store, con l'accesso eseguito. Ampify non ti chiede mai
l'ID Apple e non modifica mai i file di Apple Music.

## Installare

Chiudi prima Apple Music, anche dall'area di notifica vicino all'orologio. Poi scegli uno dei due modi.

**Con PowerShell.** Aprilo dal menu Start, incolla questa riga e premi Invio:

```powershell
irm https://raw.githubusercontent.com/Shirowwww/ampify/main/scripts/install.ps1 | iex
```

Scarica l'ultima versione, la controlla e avvia l'installazione.

**Con lo zip.**

1. Scarica `ampify-<version>-windows-x64.zip` dall'[ultima versione](https://github.com/Shirowwww/ampify/releases/latest).
2. Clic destro sul file, **Estrai tutto**. L'installazione non funziona dall'interno dello zip.
3. Fai doppio clic su `ampify_setup.exe` nella nuova cartella.

Se Windows mostra «Windows ha protetto il PC», fai clic su **Ulteriori informazioni**, poi su **Esegui comunque**:
Ampify non è ancora firmato. Un altro messaggio? Vedi la
[risoluzione dei problemi](../troubleshooting.md#windows-or-an-antivirus-blocks-ampify).

## Aprire Apple Music

Usa la solita icona: Ampify si carica insieme. Troverai:

- **Ampify** in fondo alla barra laterale: il Marketplace;
- **Ampify** nelle impostazioni di Apple Music, sotto Avanzate: le impostazioni di Ampify;
- un pulsante **In riproduzione** a destra della barra di riproduzione: il lettore a schermo intero (Esc lo chiude).

## Scegliere un tema

Subito dopo l'installazione Apple Music è uguale a prima. Per cambiarlo:

1. Fai clic su **Ampify** nella barra laterale.
2. Sotto **Temi**, fai clic su **Installa** su quello che ti piace. Si applica subito.
3. Se ha più schemi di colori, per esempio Dark e Light, scegline uno dal suo menu.

![Il Marketplace in Apple Music](../assets/home/market.webp)

| Parola | Che cos'è |
|---|---|
| Tema | Cambia l'aspetto di Apple Music. Uno alla volta |
| Snippet | Una piccola modifica grafica, sopra qualsiasi tema |
| Estensione | Aggiunge una funzione |
| App | Aggiunge una pagina alla barra laterale |

**Disattiva**, sul tema in uso, riporta l'aspetto di Apple.

## Aggiungere estensioni

Si installano dal Marketplace. Se un'estensione chiede un permesso, lo vedi prima di accettare.

La **Guardia di riproduzione**, che riavvia un brano bloccato, è inclusa in Ampify ed è già attiva. L'opzione
**Uniforma il volume dei brani Dolby Atmos**, spenta all'inizio, alza i brani Atmos che suonano più bassi degli altri.

## Cambiare le impostazioni

Apri le **impostazioni di Apple Music > Ampify**. Ogni modifica vale subito e la ricerca guarda in tutte le schede.

| Scheda | Che cosa c'è |
|---|---|
| Aspetto | Il tema e le sue opzioni, colore di risalto, barra di riproduzione, barra laterale, snippet |
| Comportamento | Cosa fa Apple Music quando lo chiudi, clicchi un album o arriva una notifica |
| Schermo intero | Il lettore a schermo intero e i testi |
| Audio ed estensioni | Un interruttore per estensione, con le sue opzioni |
| Avanzate | Rete, affidabilità, aggiornamenti e aiuto |

La barra di riproduzione può stare in alto o in basso con qualsiasi tema: **Aspetto > Barra di riproduzione**.

In **Aspetto**, una piccola finestra mostra l'effetto di ogni scelta quando ci passi sopra con il puntatore. Clicca per
tenerla; **Annulla** torna alla precedente.

![La scheda Aspetto, con i temi e la piccola finestra di anteprima](../assets/home/look.webp)

## Scegliere la lingua

Ampify segue la lingua di Windows. Parla italiano, inglese, francese, tedesco, spagnolo, portoghese, russo, giapponese,
cinese semplificato e coreano. Per imporne una, esegui questo in un terminale e riavvia Apple Music:

```
ampify config language it
```

I codici sono `en`, `fr`, `de`, `es`, `pt`, `ru`, `ja`, `zh`, `it` e `ko`. `ampify config language ""` torna a seguire
Windows.

## Tornare ad Apple Music

- **Solo il tema:** **Disattiva** sul tema in uso, o **Usa l'aspetto di Apple Music** in fondo all'elenco.
- **Spegnere Ampify per un po':** `ampify restore` in un terminale, poi `ampify apply` per riaccenderlo.
- **Disinstallare:** nelle Impostazioni di Windows, **App > App installate**, «Ampify for Apple Music»,
  **Disinstalla**.

I dettagli, e gli aggiornamenti, sono in [questa pagina in inglese](../updates.md).

## Ampify è spento

Apple Music si apre con il suo aspetto e una notifica ti avvisa. Le cause sono due.

| Notifica | Perché | Cosa fare |
|---|---|---|
| «Ampify ha saltato questo avvio» | Apple Music si è chiuso da solo all'avvio due volte di fila | Chiudi Apple Music e riaprilo |
| «Ampify non si carica qui» | Apple Music si è aggiornato e il suo lettore è cambiato | Niente. Il prossimo aggiornamento di Ampify lo riporta |

Nessuna notifica? Esegui `ampify apply` e riavvia Apple Music. Per il resto vedi la
[risoluzione dei problemi](../troubleshooting.md).
