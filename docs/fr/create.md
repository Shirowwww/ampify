---
title: Créer
description: Faire un thème, un snippet ou une extension pour Ampify, le voir en direct dans Apple Music et le partager dans le catalogue.
---

# Créer pour Ampify

Un thème est un dossier avec quelques fichiers texte. Une extension est un fichier JavaScript ou TypeScript accompagné
d'un manifeste. Il vous faut Ampify, Apple Music et un terminal. Rien à compiler, aucun compte à créer. La
documentation détaillée est en anglais.

1. **Partez d'un élément qui marche.**
   `ampify new theme mon-theme` (ou `extension`, `snippet`, `app`) écrit un modèle dans le dossier courant. Il
   fonctionne déjà.

2. **Regardez-le en direct.**
   `ampify dev mon-theme` l'active et le recharge à chaque enregistrement, sans redémarrer Apple Music.

3. **Trouvez quoi habiller.**
   Les zones d'Apple Music ont des noms stables, comme `.sidebar`, `.playbar` ou `.track-row`
   ([liste complète](../themes/names.md)). Pour le reste, lancez `ampify devtools`, puis `ampify inspect`.

4. **Donnez-lui forme.**
   Les couleurs vont dans `colors.ini`, tout le reste dans `user.css`. Un thème peut proposer ses propres réglages. Voir
   [le format des thèmes](../themes/format.md).

5. **Ou ajoutez une fonction.**
   Les extensions utilisent l'API `Ampify` : lecteur, menus, panneaux, stockage, etc. Les permissions sont affichées
   avant l'installation. Voir [le guide des extensions](../extensions/guide.md) et [l'API](../extensions/api.md).

6. **Vérifiez.**
   `ampify validate mon-theme` applique les mêmes règles que le catalogue.

7. **Partagez.**
   `ampify publish mon-theme` ouvre pour vous une pull request sur le
   [catalogue public](https://github.com/Shirowwww/ampify-catalog). Une fois acceptée, elle apparaît dans le
   Marketplace et dans [la galerie](themes.html). Voir
   [les cinq étapes](../extensions/catalog.md#propose-an-element-in-five-steps).
{: .steps}

## Une seule façon pour chaque chose

Thèmes, snippets et extensions partagent leurs outils.

| Pour... | Utiliser |
|---|---|
| Proposer des réglages | Le champ [`settings`](../extensions/manifest.md#settings) du manifeste |
| Traduire le nom, la description et les réglages | Le champ `translations` du manifeste |
| Suivre la position de la barre de lecture | `@setting bar-position` |
| Reprendre les couleurs de la pochette en cours | `--art-1` à `--art-3` en CSS, `Ampify.color.playing()` en JavaScript |
| Construire une interface | Les [nœuds](../extensions/api-interface.md#nodes) d'`Ampify.ui`, ou `Ampify.React` |

[Ce qu'un thème transmet](../themes/layouts.md#what-snippets-and-extensions-read) aux snippets et aux extensions.

## Vous venez de Spicetify

Un `color.ini` de Spicetify marche tel quel. Le `user.css` doit utiliser les noms d'Ampify à la place des classes de
Spotify. [Ce qui se reprend](../themes/spicetify.md).

## Licences

Ampify est sous licence PolyForm Noncommercial 1.0.0 : libre pour tout usage non commercial, en citant l'auteur.

Ce que vous créez avec les formats et l'API documentés d'Ampify est à vous, sous la licence de votre choix, commerciale
ou non. Les modèles de `ampify new` et les exemples sont sous licence MIT.

## Aller plus loin

- [Un thème en cinq minutes](../themes/guide.md)
- [Format des thèmes](../themes/format.md), [propriétés](../themes/properties.md), [effets](../themes/effects.md) et
  [mises en page](../themes/layouts.md)
- [Écrire une extension](../extensions/guide.md) et [son manifeste](../extensions/manifest.md)
- [La ligne de commande](../cli.md)
