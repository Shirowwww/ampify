---
title: Personnaliser Apple Music sur Windows
description: Thèmes, statut Discord, scrobbling Last.fm, style des paroles et statistiques d'écoute pour l'app Apple Music sur Windows, et Ampify face à Spicetify et Cider.
alternates: [en, fr]
---

# Personnaliser Apple Music sur Windows

Ampify ajoute des thèmes, des extensions et un Marketplace à l'app Apple Music du Microsoft Store. Il tourne sous
Windows 10 et 11, s'installe sans droits d'administrateur et reste gratuit pour un usage non commercial. Le code est
sur [GitHub](https://github.com/Shirowwww/ampify). La documentation détaillée est en anglais.

## Peut-on mettre un thème sur Apple Music pour Windows ?

Oui. [Installez Ampify](getting-started.html), ouvrez Apple Music, cliquez sur **Ampify** en bas de la barre latérale
et choisissez un thème. Il s'applique tout de suite.

[Glass](../market/glass.html) place la pochette du morceau derrière des panneaux transparents,
[Fluent](../market/fluent.html) reprend l'allure de Windows 11 et [Cupertino](../market/cupertino.html) celle de macOS.
[Palettes](../market/palettes.html) ajoute des jeux de couleurs comme Catppuccin, Nord ou Gruvbox. Ils sont tous sur
la page [Thèmes](themes.html).

Les snippets ajoutent un seul changement par-dessus n'importe quel thème : [les coins](../market/round-corners.html),
des [filtres de pochette](../market/artwork-filters.html) ou un
[style de barre latérale](../market/sidebar-style.html).

## Spicetify marche-t-il avec Apple Music ?

Non, Spicetify ne marche qu'avec Spotify. Ampify reprend la même idée pour Apple Music : des thèmes en CSS, des
extensions en JavaScript et un Marketplace. Vos palettes `color.ini` de Spicetify marchent telles quelles dans Ampify.

## Comment afficher Apple Music sur Discord ?

Ouvrez Discord et activez [Présence Discord](../market/discord-presence.html). Votre statut indique « Écoute Apple
Music », avec la pochette, le titre, l'artiste et une barre de progression. Vous choisissez les boutons visibles sur
votre profil.

## Comment scrobbler Apple Music vers Last.fm sous Windows ?

Activez [Scrobbler Last.fm](../market/scrobbler.html) et autorisez Ampify sur la page Last.fm qui s'ouvre. Les écoutes
qui n'ont pas pu partir sont envoyées plus tard.

## Peut-on changer l'allure des paroles ?

Oui. [Style des paroles](../market/lyrics-style.html) règle le nombre de lignes affichées, leur alignement, le flou et
le fond. Le réglage vaut pour le panneau des paroles comme pour le lecteur plein écran d'Apple.

## Peut-on voir ses statistiques d'écoute ?

[Statistiques d'écoute](../market/listening-stats.html) compte vos heures, vos écoutes et vos artistes, morceaux et
albums préférés. [Historique d'écoute](../market/play-history.html) liste ce que vous avez écouté, et
[Nouvelles sorties](../market/new-releases.html) montre les dernières sorties de vos artistes.

![La page Statistiques d'écoute dans Apple Music](../assets/home/stats.webp)

## Le plein écran peut-il bouger avec la musique ?

Oui. [Fond du plein écran](../market/fullscreen-background.html) fait onduler le fond aux couleurs de l'album, ou le
garde uni. [Pochettes en rythme](../market/artwork-beat.html) fait battre la pochette, et
[Pochette animée](../market/animated-cover.html) lit les pochettes animées de certains albums.

## Qu'est-ce qu'Ampify peut ajouter d'autre ?

- [AutoMix](../market/automix.html) : les morceaux s'enchaînent comme avec l'AutoMix d'Apple sur Mac.
- [Chanter](../market/sing.html) : un mode karaoké qui baisse la voix du chanteur.
- [Panneau du morceau](../market/song-panel.html) : paroles, tempo, tonalité et crédits à côté de la page ouverte.
- [Signets](../market/bookmarks.html) : marque un instant d'un morceau et le rejoue à partir de là.
- [Mini-lecteur](../market/mini-player.html) : le mini-lecteur d'Apple derrière un raccourci.
- [Minuterie de veille](../market/sleep-timer.html), [boucle A-B](../market/ab-loop.html),
  [vitesse de lecture](../market/playback-speed.html) et [raccourcis clavier](../market/keyboard-skip.html).
- [Badge Lossless haute qualité](../market/hi-res-badge.html) : distingue les morceaux Hi-Res des simples Lossless.

Le reste est dans le [Marketplace](marketplace.html), et vous pouvez [créer vos propres éléments](create.html).

## Ampify, Spicetify et Cider

| | Ampify | Spicetify | Cider |
|---|---|---|---|
| Ce que c'est | Des ajouts pour l'app d'Apple Music | Des ajouts pour l'app de Spotify | Un autre lecteur pour Apple Music |
| Systèmes | Windows 10 et 11 | Windows, macOS, Linux | Windows, macOS, Linux |
| Prix | Gratuit pour un usage non commercial | Gratuit | Payant |
| Code source | PolyForm Noncommercial | LGPL-2.1 | Fermé depuis Cider 2 |

Avec Ampify, vous gardez le lecteur d'Apple : le son sans perte, le Dolby Atmos, les paroles, votre bibliothèque
synchronisée et les mises à jour d'Apple. Cider, lui, lit Apple Music avec son propre moteur. Vérifié en décembre 2026.

## Ampify est-il sûr ?

Ampify ne modifie jamais les programmes d'Apple Music et ne touche jamais à sa protection contre la copie. Chaque élément
du Marketplace a son code sur GitHub, est relu et affiche les permissions qu'il demande.

Les programmes ne sont pas encore signés, Windows peut donc vous avertir : Ampify charge une bibliothèque dans Apple
Music, comme le font certains logiciels malveillants. Le SHA-256 de chaque
version est sur la [page de la version](https://github.com/Shirowwww/ampify/releases/latest).
[Que faire si Windows le bloque](../troubleshooting.html#windows-or-an-antivirus-blocks-ampify).

## Que se passe-t-il quand Apple met à jour Apple Music ?

Si la nouvelle version a toujours ce qu'il faut à Ampify, rien ne change. Sinon, Apple Music s'ouvre avec son apparence
d'origine jusqu'à la prochaine mise à jour d'Ampify. [En savoir plus](getting-started.html#ampify-est-coupé).

## Comment revenir à l'Apple Music d'origine ?

Pour retirer le thème, choisissez **Revenir au look d'Apple Music** dans le Marketplace. `ampify restore` éteint
Ampify, et le désinstaller le retire. [Toutes les façons de revenir](getting-started.html#revenir-à-apple-music).

## Y a-t-il une version pour Mac, ou pour iTunes ?

Non. Ampify ne marche qu'avec l'app Apple Music pour Windows du Microsoft Store.
