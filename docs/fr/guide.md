---
title: Personnaliser Apple Music sur Windows
description: Thèmes, statut Discord, scrobbling Last.fm, style des paroles et statistiques d'écoute pour l'app Apple Music sur Windows, et Ampify face à Spicetify et Cider.
alternates: [en, fr]
---

# Personnaliser Apple Music sur Windows

Apple Music pour Windows laisse peu de choses à changer, que ce soit son apparence ou ce qu'il sait faire. Ampify
ajoute des thèmes, des extensions et un Marketplace à cette app, l'officielle, celle du Microsoft Store. Il tourne
sous Windows 10 et 11, s'installe sans droits d'administrateur et reste gratuit pour tout usage non commercial. Son
code est sur [GitHub](https://github.com/Shirowwww/ampify).

## Peut-on mettre un thème sur Apple Music pour Windows ?

Oui, avec Ampify. [Installez-le](getting-started.html), ouvrez Apple Music comme d'habitude, cliquez sur **Ampify**
en bas de la barre latérale et choisissez un thème dans le Marketplace. Il s'applique tout de suite, sans redémarrer.

Les thèmes vont de [Glass](../market/glass.html), avec la pochette du morceau derrière des panneaux transparents, à
[Fluent](../market/fluent.html), l'allure de Windows 11, ou [Cupertino](../market/cupertino.html), qui rappelle
macOS. [Palettes](../market/palettes.html) recolore Apple Music avec des schémas comme Catppuccin, Nord, Dracula,
Gruvbox, Tokyo Night et Rosé Pine. Les snippets ajoutent un seul changement par-dessus n'importe quel thème :
[les coins](../market/round-corners.html), un [style de paroles](../market/lyrics-style.html), des
[filtres de pochette](../market/artwork-filters.html) ou un [style de barre latérale](../market/sidebar-style.html).
La page [Thèmes](themes.html) les montre tous.

## Spicetify marche-t-il avec Apple Music ?

Non. Spicetify ne marche qu'avec l'app de bureau de Spotify. Ampify reprend la même idée pour Apple Music : des
thèmes en CSS, des extensions en JavaScript, un Marketplace dans l'app et une ligne de commande, `ampify`. Les
palettes `color.ini` de Spicetify marchent telles quelles dans Ampify : un schéma de couleurs Spicetify que vous
aimez peut vous suivre.

## Comment afficher Apple Music sur Discord ?

Activez l'extension [Discord presence](../market/discord-presence.html), Discord ouvert. Votre statut indique alors
« Écoute Apple Music », avec la pochette, le titre, l'artiste et une barre de progression. Vous choisissez ce qui
s'affiche dans la liste des membres et les boutons que les autres voient sur votre profil (Apple Music, song.link,
YouTube Music, Spotify ou un lien à vous).

## Comment scrobbler Apple Music vers Last.fm sous Windows ?

Activez le [scrobbler Last.fm](../market/scrobbler.html), autorisez Ampify sur la page Last.fm qui s'ouvre, et chaque
morceau écouté part sur votre profil Last.fm. Les écoutes qui n'ont pas pu partir attendent et sont envoyées plus
tard.

## Peut-on changer l'allure des paroles ?

Oui. [Lyrics style](../market/lyrics-style.html) règle le nombre de lignes autour de celle chantée, centrées ou à
gauche, les autres floues ou nettes, sur un fond sombre ou la pochette. Le panneau des paroles et le lecteur plein
écran d'Apple suivent tous les deux.

## Peut-on voir ses statistiques d'écoute ?

La page [Listening stats](../market/listening-stats.html), dans la barre latérale, compte vos heures, vos écoutes,
vos artistes, morceaux et albums les plus écoutés, depuis toujours ou sur une période. [Play
history](../market/play-history.html) liste ce que vous avez écouté, et [New releases](../market/new-releases.html)
montre les nouveautés des artistes que vous écoutez.

## Qu'est-ce qu'Ampify peut ajouter d'autre ?

- [AutoMix](../market/automix.html) (bêta) : chaque morceau s'enchaîne au suivant comme dans un set de DJ.
- [Sing](../market/sing.html) : un mode karaoké qui baisse la voix du chanteur pendant que la musique continue.
- [Mini player](../market/mini-player.html) : le mini lecteur d'Apple derrière un raccourci, transparent si vous
  voulez.
- [Minuteur de veille](../market/sleep-timer.html), [boucle A-B](../market/ab-loop.html),
  [vitesse de lecture](../market/playback-speed.html) et [raccourcis globaux](../market/keyboard-skip.html).
- [Badge Hi-Res Lossless](../market/hi-res-badge.html) : Apple Music pour Windows marque chaque morceau sans perte
  « Lossless », même en 24 bits 192 kHz ; ce badge remet « Hi-Res Lossless » au-dessus de 48 kHz.
- [Volume en pourcentage](../market/volume-percentage.html), [Copier le lien](../market/copy-link.html),
  [Signets](../market/bookmarks.html) et le reste du [Marketplace](marketplace.html).

Vous pouvez aussi [créer les vôtres](create.html) : un thème tient en quelques lignes de CSS, une extension en un
fichier JavaScript.

## Ampify, Spicetify et Cider

| | Ampify | Spicetify | Cider |
|---|---|---|---|
| Ce que c'est | Thèmes et extensions pour l'app d'Apple Music | Thèmes et extensions pour l'app de Spotify | Un autre lecteur pour Apple Music |
| Service | Apple Music | Spotify | Apple Music |
| Systèmes | Windows 10 et 11 | Windows, macOS, Linux | Windows, macOS, Linux |
| Prix | Gratuit pour un usage non commercial | Gratuit | Payant |
| Code source | Sur GitHub, licence PolyForm Noncommercial | Open source, LGPL-2.1 | Fermé depuis Cider 2 |

Ampify garde le lecteur d'Apple : tout ce que l'app d'Apple joue se joue pareil, le sans perte, le Dolby Atmos, les
paroles, votre bibliothèque et sa synchronisation, et ce qu'Apple ajoute à chaque mise à jour. Cider est une autre
app, qui lit Apple Music avec son propre moteur. Vérifié en décembre 2026.

## Ampify est-il sûr ?

Ampify n'écrit jamais dans le paquet d'Apple Music et ne touche jamais à sa protection contre la copie ; le
désinstaller rend l'app d'origine. Chaque élément du Marketplace a son code sur GitHub et il est relu avant d'être
listé, et une extension affiche les permissions qu'elle demande avant que vous l'activiez.

Les programmes ne sont pas encore signés : Windows Defender ou SmartScreen peuvent avertir à propos d'un fichier,
parce que le lanceur charge la DLL d'Ampify dans Apple Music, comme le font aussi certains logiciels malveillants.
Chaque version passe à l'analyse de Microsoft Defender avant sa publication, et son SHA-256 est sur la
[page de la version](https://github.com/Shirowwww/ampify/releases/latest).

## Que se passe-t-il quand Apple met à jour Apple Music ?

Ampify ne se charge dans une nouvelle version d'Apple Music que si le lecteur d'Apple a toujours ce qu'il lui faut ;
sinon il reste éteint et Apple Music s'ouvre comme d'habitude, sans votre thème, jusqu'à ce qu'une mise à jour
d'Ampify le remette. Si Apple Music plante ou se fige au démarrage deux fois de suite, Ampify saute le démarrage
suivant. Le détail est dans [Débuter](getting-started.html#quand-apple-music-se-met-à-jour).

## Comment revenir à l'Apple Music d'origine ?

**Revenir au look d'Apple Music**, en bas des thèmes du Marketplace, remet l'allure d'Apple. `ampify restore`
éteint Ampify, et le désinstaller le retire. Chaque façon de revenir est dans
[Débuter](getting-started.html#revenir-à-apple-music).

## Y a-t-il une version pour Mac, ou pour iTunes ?

Non. Ampify ne marche qu'avec l'app Apple Music pour Windows du Microsoft Store.
