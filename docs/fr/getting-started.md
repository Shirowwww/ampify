---
title: Débuter
description: Installer Ampify, choisir un thème, revenir à l'Apple Music d'origine, et que faire quand Ampify s'éteint après une mise à jour d'Apple Music.
---

# Débuter avec Ampify

Installez Ampify, ouvrez Apple Music comme d'habitude et choisissez un thème dans le Marketplace. La documentation
détaillée est en anglais.

Il vous faut Windows 10 ou 11 (x64) et Apple Music installé depuis le Microsoft Store, connecté à votre compte. Ampify
ne demande jamais votre identifiant Apple et ne modifie jamais les programmes d'Apple Music.

## Installer

Fermez d'abord Apple Music, y compris dans la zone de notification à côté de l'horloge. Choisissez ensuite l'une des
deux méthodes.

**Avec PowerShell.** Ouvrez-le depuis le menu Démarrer, collez cette ligne et appuyez sur Entrée :

```powershell
irm https://raw.githubusercontent.com/Shirowwww/ampify/main/scripts/install.ps1 | iex
```

Elle télécharge la dernière version, la vérifie et lance l'installateur.

**Avec le zip.**

1. Téléchargez `ampify-<version>-windows-x64.zip` sur la page de la
   [dernière version](https://github.com/Shirowwww/ampify/releases/latest).
2. Clic droit sur le fichier, **Extraire tout**. L'installateur ne marche pas depuis l'intérieur du zip.
3. Double-cliquez sur `ampify_setup.exe` dans le nouveau dossier.

Si Windows affiche « Windows a protégé votre ordinateur », cliquez sur **Informations complémentaires**, puis
**Exécuter quand même** : Ampify n'est pas encore signé. Un autre message ? Voyez le
[dépannage](../troubleshooting.md#windows-or-an-antivirus-blocks-ampify).

## Ouvrir Apple Music

Utilisez son icône habituelle : Ampify se charge avec. Vous trouverez :

- **Ampify** en bas de la barre latérale : le Marketplace ;
- **Ampify** dans les paramètres d'Apple Music, sous Avancé : les réglages d'Ampify ;
- un bouton **À l'écoute** à droite de la barre de lecture : le lecteur plein écran (Échap pour le fermer).

## Choisir un thème

À la première ouverture d'Apple Music, Ampify montre son look et cinq thèmes : prenez-en un, ou gardez celui d'Apple. Pour
changer plus tard :

1. Cliquez sur **Ampify** dans la barre latérale.
2. Sous **Thèmes**, cliquez sur **Installer** pour celui qui vous plaît. Il s'applique tout de suite.
3. S'il propose plusieurs jeux de couleurs, par exemple Dark et Light, choisissez-en un dans son menu.

![Le Marketplace dans Apple Music](../assets/home/market.webp)

| Mot | Ce que c'est |
|---|---|
| Thème | Change l'apparence d'Apple Music. Un seul à la fois |
| Snippet | Un petit changement visuel, par-dessus n'importe quel thème |
| Extension | Ajoute une fonction |
| App | Ajoute une page dans la barre latérale |

**Désactiver**, sur le thème utilisé, rend l'apparence d'origine.

## Ajouter des extensions

Installez-les depuis le Marketplace. Une extension qui demande une permission l'affiche avant que vous acceptiez.

La **Garde de lecture**, qui relance un morceau resté bloqué, est fournie avec Ampify et déjà activée. L'option
**Égaliser le volume des titres Dolby Atmos**, désactivée au départ, remonte les morceaux Atmos trop faibles au niveau
des autres.

Sous **Dolby Atmos selon la sortie audio**, choisissez la stéréo pour les sorties où le Dolby Atmos ne vous convient pas,
vos enceintes par exemple, et gardez-le au casque.

## Changer les réglages

Ouvrez les **Paramètres** d'Apple Music, puis **Ampify**. Chaque changement s'applique tout de suite, et la recherche
porte sur tous les onglets.

| Onglet | Ce qu'on y trouve |
|---|---|
| Apparence | Le thème et ses réglages, la couleur d'accent, la barre de lecture, la barre latérale, les snippets |
| Comportement | Ce que fait Apple Music quand vous le fermez ou cliquez sur un album |
| Plein écran | Le lecteur plein écran et ses paroles |
| Son et extensions | Un interrupteur par extension, avec ses réglages |
| Avancé | Réseau, fiabilité, mises à jour et aide |

La barre de lecture peut se placer en haut ou en bas quel que soit le thème : **Apparence > Barre de lecture**.

Dans **Apparence**, une petite fenêtre montre ce que fait chaque choix quand le pointeur passe dessus. Cliquez pour le
garder ; **Annuler** revient au précédent.

![L'onglet Apparence : les thèmes en images, et la petite fenêtre qui montre chaque choix](../assets/home/look.webp)

## Choisir la langue

Ampify suit la langue de Windows. Il parle français, anglais, allemand, espagnol, portugais, russe, japonais, chinois
simplifié, italien et coréen. Pour en imposer une, lancez ceci dans un terminal, puis redémarrez Apple Music :

```
ampify config language fr
```

Les codes sont `en`, `fr`, `de`, `es`, `pt`, `ru`, `ja`, `zh`, `it` et `ko`. `ampify config language ""` revient à la
langue de Windows.

## Revenir à Apple Music

- **Seulement le thème :** **Désactiver** sur le thème utilisé, ou **Revenir au look d'Apple Music** en bas de la liste.
- **Éteindre Ampify un moment :** `ampify restore` dans un terminal, puis `ampify apply` pour le rallumer.
- **Désinstaller :** dans les Paramètres de Windows, **Applications > Applications installées**, « Ampify for Apple
  Music », **Désinstaller**.

Le détail, et les mises à jour, sont sur [cette page en anglais](../updates.md).

## Ampify est coupé

Apple Music s'ouvre avec son apparence d'origine et une notification vous prévient. Il y a deux causes.

| Notification | Pourquoi | Que faire |
|---|---|---|
| « Ampify a sauté ce démarrage » | Apple Music s'est fermé tout seul au démarrage deux fois de suite | Fermez Apple Music et rouvrez-le |
| « Ampify ne se charge pas ici » | Apple Music s'est mis à jour et son lecteur a changé | Rien. La prochaine mise à jour d'Ampify le ramène |

Pas de notification ? Lancez `ampify apply`, puis redémarrez Apple Music. Pour le reste, voyez le
[dépannage](../troubleshooting.md).
