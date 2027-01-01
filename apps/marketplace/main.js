// The Marketplace: a page of Apple Music to install, remove and choose themes, schemes, extensions and apps. It does
// nothing itself: every action goes through ampify (Ampify.kit.run), with the same checks as in the console (SHA-256,
// verified archive, backup before a removal). Specification: docs/extensions/catalog.md.
const { h, useState, useEffect } = Ampify.React;
const { Card, Button, ButtonPrimary, ButtonTertiary, Dropdown, Slider, Text, TextField, Toggle } = Ampify.components;

// Texts in English, French, German, Spanish, Portuguese, Russian, Japanese, Chinese, Italian and Korean; Ampify.i18n picks the Windows
// display language. Apple Music's own words where it has one (Activé, Désactivé, Retour, Einstellungen).
Ampify.i18n.define({
  en: {
    "tab.discover": "Discover", "intro.installed": "What you have installed: the switch turns it on or off, the gear opens its settings.", "intro.discover": "Everything is free, and turns off as easily as it turns on. Click a picture to see more.",
    "action.try": "Try it", "action.keep": "Keep it", "action.undo": "Undo", "trial.on": "You are trying {name}.", "done.undone": "Back to what you had",
    "search.all": "A theme, an extension…",
    "tab.theme": "Themes", "tab.extension": "Extensions", "tab.app": "Apps", "tab.snippet": "Snippets", "tab.developer": "Developers", "tab.installed": "Installed",
    "empty.theme": "No theme in the catalog yet.",
    "empty.extension": "No extension in the catalog yet.",
    "empty.app": "No app in the catalog yet.",
    "empty.snippet": "No snippet in the catalog yet.",
    "empty.developer": "No example for developers in the catalog yet.",
    "empty.installed": "Nothing installed yet. Pick a theme or an extension in the other tabs.",
    "intro.theme": "A theme changes how Apple Music looks: colours, shapes and fonts. One is used at a time.",
    "intro.extension": "An extension adds a feature to Apple Music. It lists what it is allowed to do before you turn it on.",
    "intro.app": "An app is a page of its own inside Apple Music, with an entry in the sidebar.",
    "intro.snippet": "A snippet is a small tweak to the look, turned on besides a theme. A few need code: they list what they may do before you turn them on.",
    "shelf.player": "Full screen and mini player", "shelf.playbar": "Playback bar", "shelf.artwork": "Artwork and colors", "shelf.lyrics": "Lyrics", "shelf.window": "Pages and sidebar",
    "shelf.sound": "Sound and playback", "shelf.queue": "What plays next", "shelf.sharing": "Library and sharing", "shelf.developer": "Developers", "shelf.other": "Other",
    "intro.developer": "Examples for people who make extensions: small pieces of code to read and start from. They add little or nothing to Apple Music.",
    "broken.title": "Why it cannot load",
    "broken.hint": "Uninstall it and install it again. If the problem comes back, tell its author.",
    "kind.theme": "Theme", "kind.palette": "Colours", "kind.extension": "Extension", "kind.app": "App", "kind.snippet": "Snippet",
    "by": "by {author}", "version": "version {version}",
    "state.broken": "Cannot load: open Details to see why", "state.installed": "Installed", "state.inUse": "In use",
    "state.on": "On", "state.off": "Off", "state.update": "Update to {version}",
    "action.install": "Install", "action.update": "Update", "action.use": "Use", "action.turnOff": "Turn off",
    "action.turnOn": "Turn on", "action.details": "Details", "action.uninstall": "Uninstall",
    "action.confirmUninstall": "Confirm uninstall", "action.refresh": "Refresh", "action.clearSearch": "Clear the search",
    "action.appleLook": "Use Apple Music's look", "action.previous": "Previous", "action.next": "Next",
    "uninstall.themeFirst": "Turn the theme off first",
    "perm.none": "Asks for no permission.",
    "perm.new": "new in version {version}",
    "badge.new": "New",
    "action.updateAll": "Update all", "badge.updated": "Updated", "downloads.one": "1 download", "downloads.many": "{count} downloads",
    "updates.daily": "Ampify updates everything from the catalog by itself, once a day.", "updates.waiting": "Waiting for you, because the new version asks for a new permission: {list}",
    "updates.today": "Updated automatically today: {list}", "updates.yesterday": "Updated automatically yesterday: {list}", "updates.on": "Updated automatically on {date}: {list}", "day.yesterday": "yesterday",
    "status.updating": "Updating {name} ({index} of {count})…", "done.updatedAll": "Updated: {list}", "status.notUpdated": "Not updated: {list}", "detail.downloads": "Downloads", "detail.updated": "Last update",
    "scheme": "Scheme",
    "theme.none": "No theme: Apple Music's own look.", "theme.inUse": "Theme in use: {name}",
    "search.none": "Nothing matches \"{search}\"",
    "search.where": "Search looks in names, authors, descriptions and tags.",
    "catalog.unreadable": "The catalog cannot be read",
    "catalog.unreadableText": "Check the connection, then refresh. What is installed keeps working and stays under Installed.",
    "catalog.offline": "The catalog cannot be read right now: these are the installed copies.",
    "empty.title": "Nothing here yet", "page": "Page {page} of {pages}",
    "status.reading": "Reading the catalog…", "status.working": "Working…",
    "status.unreadable": "Cannot read the state of Ampify: {error}", "status.unreadableReply": "unreadable reply",
    "status.failed": "Failed: {error}", "status.failedCode": "Failed (code {code})",
    "done.installedInUse": "{name} installed and in use", "done.installedOn": "{name} installed and on",
    "done.updated": "{name} updated to {version}", "done.inUse": "{name} in use",
    "done.inUseScheme": "{name} in use, {scheme} scheme", "done.appleLook": "Apple Music's own look is back",
    "done.on": "{name} turned on", "done.off": "{name} turned off", "done.removed": "{name} uninstalled",
    "preview": "Preview of {name}",
    "detail.settings": "Settings", "detail.reset": "Reset", "detail.taken": "Already used: {name}", "detail.settingsNote": "Changes apply at once. You also find them in Apple Music's Settings, under Ampify.", "done.setting": "{name}: {setting} changed", "action.settingsOf": "Settings of {name}",
    "detail.readmeLoading": "Reading its description…",
    "action.settings": "Settings", "action.openSettings": "Open Ampify's settings", "detail.can": "What it can do", "detail.about": "About", "detail.kind": "Type", "detail.author": "Made by", "detail.version": "Version", "detail.tags": "Tags", "detail.gone": "This element is no longer in the catalog, nor installed.", "detail.noDescription": "No description yet.",
  },
  fr: {
    "tab.discover": "Découvrir", "intro.installed": "Ce que vous avez installé : l'interrupteur l'active ou le désactive, la roue ouvre ses réglages.", "intro.discover": "Tout est gratuit et se désactive en un clic. Cliquez sur une image pour en savoir plus.",
    "action.try": "Essayer", "action.keep": "Garder", "action.undo": "Annuler", "trial.on": "Vous essayez {name}.", "done.undone": "Retour à ce que vous aviez",
    "search.all": "Un thème, une extension…",
    "tab.theme": "Thèmes", "tab.extension": "Extensions", "tab.app": "Apps", "tab.snippet": "Snippets", "tab.developer": "Développeurs", "tab.installed": "Installés",
    "empty.theme": "Aucun thème dans le catalogue pour l'instant.",
    "empty.extension": "Aucune extension dans le catalogue pour l'instant.",
    "empty.app": "Aucune app dans le catalogue pour l'instant.",
    "empty.snippet": "Aucun snippet dans le catalogue pour l'instant.",
    "empty.developer": "Aucun exemple pour développeurs dans le catalogue pour l'instant.",
    "empty.installed": "Rien d'installé pour l'instant. Choisissez un thème ou une extension dans les autres onglets.",
    "intro.theme": "Un thème change l'apparence d'Apple Music : couleurs, formes et polices. On en utilise un à la fois.",
    "intro.extension": "Une extension ajoute une fonction à Apple Music. Elle liste ce qu'elle a le droit de faire avant que vous l'activiez.",
    "intro.app": "Une app est une page à part dans Apple Music, avec son entrée dans la barre latérale.",
    "intro.snippet": "Un snippet est une petite retouche d'apparence, à activer en plus d'un thème. Quelques-uns ont besoin de code : ils listent d'abord ce qu'ils ont le droit de faire.",
    "shelf.player": "Plein écran et mini-lecteur", "shelf.playbar": "Barre de lecture", "shelf.artwork": "Pochettes et couleurs", "shelf.lyrics": "Paroles", "shelf.window": "Pages et barre latérale",
    "shelf.sound": "Son et lecture", "shelf.queue": "Ce qui passe ensuite", "shelf.sharing": "Bibliothèque et partage", "shelf.developer": "Développeurs", "shelf.other": "Autres",
    "intro.developer": "Des exemples pour qui crée des extensions : de petits morceaux de code à lire pour démarrer. Ils n'ajoutent presque rien à Apple Music.",
    "broken.title": "Pourquoi il ne se charge pas",
    "broken.hint": "Désinstallez-le puis réinstallez-le. Si le problème revient, prévenez son auteur.",
    "kind.theme": "Thème", "kind.palette": "Couleurs", "kind.extension": "Extension", "kind.app": "App", "kind.snippet": "Snippet",
    "by": "par {author}", "version": "version {version}",
    "state.broken": "Ne se charge pas : ouvrez Détails pour voir pourquoi", "state.installed": "Installé", "state.inUse": "Utilisé",
    "state.on": "Activé", "state.off": "Désactivé", "state.update": "Mise à jour {version}",
    "action.install": "Installer", "action.update": "Mettre à jour", "action.use": "Utiliser", "action.turnOff": "Désactiver",
    "action.turnOn": "Activer", "action.details": "Détails", "action.uninstall": "Désinstaller",
    "action.confirmUninstall": "Confirmer la désinstallation", "action.refresh": "Actualiser",
    "action.clearSearch": "Effacer la recherche", "action.appleLook": "Revenir au look d'Apple Music",
    "action.previous": "Précédente", "action.next": "Suivante",
    "uninstall.themeFirst": "Désactivez d'abord le thème",
    "perm.none": "Ne demande aucune permission.",
    "perm.new": "nouveau dans la version {version}",
    "badge.new": "Nouveau",
    "action.updateAll": "Tout mettre à jour", "badge.updated": "Mis à jour", "downloads.one": "1 téléchargement", "downloads.many": "{count} téléchargements",
    "updates.daily": "Ampify met à jour tout seul, une fois par jour, ce qui vient du catalogue.", "updates.waiting": "En attente de votre accord, car la nouvelle version demande une permission de plus : {list}",
    "updates.today": "Mis à jour automatiquement aujourd'hui : {list}", "updates.yesterday": "Mis à jour automatiquement hier : {list}", "updates.on": "Mis à jour automatiquement le {date} : {list}", "day.yesterday": "hier",
    "status.updating": "Mise à jour de {name} ({index} sur {count})…", "done.updatedAll": "Mis à jour : {list}", "status.notUpdated": "Pas mis à jour : {list}", "detail.downloads": "Téléchargements", "detail.updated": "Dernière mise à jour",
    "scheme": "Variante",
    "theme.none": "Aucun thème : le look d'Apple Music.", "theme.inUse": "Thème utilisé : {name}",
    "search.none": "Rien ne correspond à « {search} »",
    "search.where": "La recherche porte sur les noms, auteurs, descriptions et mots-clés.",
    "catalog.unreadable": "Le catalogue est illisible",
    "catalog.unreadableText": "Vérifiez la connexion, puis actualisez. Ce qui est installé continue de marcher et reste dans Installés.",
    "catalog.offline": "Le catalogue est illisible pour l'instant : voici les copies installées.",
    "empty.title": "Rien ici pour l'instant", "page": "Page {page} sur {pages}",
    "status.reading": "Lecture du catalogue…", "status.working": "En cours…",
    "status.unreadable": "Impossible de lire l'état d'Ampify : {error}", "status.unreadableReply": "réponse illisible",
    "status.failed": "Échec : {error}", "status.failedCode": "Échec (code {code})",
    "done.installedInUse": "Installé et utilisé : {name}", "done.installedOn": "Installé et activé : {name}",
    "done.updated": "Mis à jour en {version} : {name}", "done.inUse": "Utilisé : {name}",
    "done.inUseScheme": "Utilisé : {name}, variante {scheme}", "done.appleLook": "Le look d'Apple Music est revenu",
    "done.on": "Activé : {name}", "done.off": "Désactivé : {name}", "done.removed": "Désinstallé : {name}",
    "preview": "Aperçu de {name}",
    "detail.settings": "Réglages", "detail.reset": "Remettre", "detail.taken": "Déjà pris : {name}", "detail.settingsNote": "Les changements s'appliquent tout de suite. Ils sont aussi dans les Réglages d'Apple Music, sous Ampify.", "done.setting": "{name} : réglage « {setting} » modifié", "action.settingsOf": "Réglages de {name}",
    "detail.readmeLoading": "Lecture de sa présentation…",
    "action.settings": "Réglages", "action.openSettings": "Ouvrir les réglages d'Ampify", "detail.can": "Ce qu'il peut faire", "detail.about": "À propos", "detail.kind": "Type", "detail.author": "Créé par", "detail.version": "Version", "detail.tags": "Mots-clés", "detail.gone": "Cet élément n'est plus dans le catalogue ni installé.", "detail.noDescription": "Pas encore de description.",
  },
  de: {
    "tab.discover": "Entdecken", "intro.installed": "Was Sie installiert haben: Der Schalter schaltet es ein oder aus, das Zahnrad öffnet die Einstellungen.", "intro.discover": "Alles ist kostenlos und lässt sich mit einem Klick wieder ausschalten. Ein Klick auf ein Bild zeigt mehr.",
    "action.try": "Ausprobieren", "action.keep": "Behalten", "action.undo": "Rückgängig", "trial.on": "Sie probieren {name} aus.", "done.undone": "Alles ist wieder wie vorher",
    "search.all": "Ein Design, eine Erweiterung …",
    "tab.theme": "Designs", "tab.extension": "Erweiterungen", "tab.app": "Apps", "tab.snippet": "Snippets", "tab.developer": "Entwickler", "tab.installed": "Installiert",
    "empty.theme": "Noch kein Design im Katalog.",
    "empty.extension": "Noch keine Erweiterung im Katalog.",
    "empty.app": "Noch keine App im Katalog.",
    "empty.snippet": "Noch kein Snippet im Katalog.",
    "empty.developer": "Noch kein Beispiel für Entwickler im Katalog.",
    "empty.installed": "Noch nichts installiert. Wählen Sie in den anderen Tabs ein Design oder eine Erweiterung aus.",
    "intro.theme": "Ein Design ändert das Aussehen von Apple Music: Farben, Formen und Schriften. Es ist immer nur eines aktiv.",
    "intro.extension": "Eine Erweiterung fügt Apple Music eine Funktion hinzu. Sie listet auf, was sie darf, bevor Sie sie aktivieren.",
    "intro.app": "Eine App ist eine eigene Seite in Apple Music mit einem Eintrag in der Seitenleiste.",
    "intro.snippet": "Ein Snippet ist eine kleine Anpassung des Aussehens, zusätzlich zu einem Design. Einige brauchen dafür Code: Sie zeigen zuerst, was sie dürfen.",
    "shelf.player": "Vollbild und Mini-Player", "shelf.playbar": "Wiedergabeleiste", "shelf.artwork": "Cover und Farben", "shelf.lyrics": "Liedtexte", "shelf.window": "Seiten und Seitenleiste",
    "shelf.sound": "Ton und Wiedergabe", "shelf.queue": "Was als Nächstes läuft", "shelf.sharing": "Mediathek und Teilen", "shelf.developer": "Entwickler", "shelf.other": "Weitere",
    "intro.developer": "Beispiele für alle, die Erweiterungen entwickeln: kleine Codestücke zum Lesen und als Ausgangspunkt. Sie fügen Apple Music kaum etwas hinzu.",
    "broken.title": "Warum es sich nicht laden lässt",
    "broken.hint": "Deinstallieren Sie es und installieren Sie es erneut. Kehrt das Problem zurück, melden Sie es dem Autor.",
    "kind.theme": "Design", "kind.palette": "Farben", "kind.extension": "Erweiterung", "kind.app": "App", "kind.snippet": "Snippet",
    "by": "von {author}", "version": "Version {version}",
    "state.broken": "Lässt sich nicht laden: Unter Details steht der Grund", "state.installed": "Installiert", "state.inUse": "In Benutzung",
    "state.on": "Aktiviert", "state.off": "Deaktiviert", "state.update": "Update auf {version}",
    "action.install": "Installieren", "action.update": "Aktualisieren", "action.use": "Verwenden", "action.turnOff": "Deaktivieren",
    "action.turnOn": "Aktivieren", "action.details": "Details", "action.uninstall": "Deinstallieren",
    "action.confirmUninstall": "Deinstallation bestätigen", "action.refresh": "Aktualisieren",
    "action.clearSearch": "Suche löschen", "action.appleLook": "Look von Apple Music verwenden",
    "action.previous": "Zurück", "action.next": "Weiter",
    "uninstall.themeFirst": "Deaktivieren Sie zuerst das Design",
    "perm.none": "Benötigt keine Berechtigung.",
    "perm.new": "neu in Version {version}",
    "badge.new": "Neu",
    "action.updateAll": "Alle aktualisieren", "badge.updated": "Aktualisiert", "downloads.one": "1 Download", "downloads.many": "{count} Downloads",
    "updates.daily": "Ampify aktualisiert alles aus dem Katalog einmal am Tag von selbst.", "updates.waiting": "Wartet auf Sie, weil die neue Version eine neue Berechtigung verlangt: {list}",
    "updates.today": "Heute automatisch aktualisiert: {list}", "updates.yesterday": "Gestern automatisch aktualisiert: {list}", "updates.on": "Am {date} automatisch aktualisiert: {list}", "day.yesterday": "gestern",
    "status.updating": "{name} wird aktualisiert ({index} von {count}) …", "done.updatedAll": "Aktualisiert: {list}", "status.notUpdated": "Nicht aktualisiert: {list}", "detail.downloads": "Downloads", "detail.updated": "Letzte Aktualisierung",
    "scheme": "Variante",
    "theme.none": "Kein Design: der eigene Look von Apple Music.", "theme.inUse": "Aktives Design: {name}",
    "search.none": "Nichts passt zu „{search}“",
    "search.where": "Die Suche berücksichtigt Namen, Autoren, Beschreibungen und Stichwörter.",
    "catalog.unreadable": "Der Katalog kann nicht gelesen werden",
    "catalog.unreadableText": "Prüfen Sie die Verbindung und aktualisieren Sie dann. Was installiert ist, funktioniert weiter und bleibt unter Installiert.",
    "catalog.offline": "Der Katalog kann gerade nicht gelesen werden: Das sind die installierten Kopien.",
    "empty.title": "Hier ist noch nichts", "page": "Seite {page} von {pages}",
    "status.reading": "Katalog wird gelesen …", "status.working": "Wird ausgeführt …",
    "status.unreadable": "Der Zustand von Ampify kann nicht gelesen werden: {error}", "status.unreadableReply": "unlesbare Antwort",
    "status.failed": "Fehlgeschlagen: {error}", "status.failedCode": "Fehlgeschlagen (Code {code})",
    "done.installedInUse": "{name} installiert und in Benutzung", "done.installedOn": "{name} installiert und aktiviert",
    "done.updated": "{name} auf {version} aktualisiert", "done.inUse": "{name} in Benutzung",
    "done.inUseScheme": "{name} in Benutzung, Variante {scheme}", "done.appleLook": "Der eigene Look von Apple Music ist zurück",
    "done.on": "{name} aktiviert", "done.off": "{name} deaktiviert", "done.removed": "{name} deinstalliert",
    "preview": "Vorschau von {name}",
    "detail.settings": "Einstellungen", "detail.reset": "Zurücksetzen", "detail.taken": "Bereits belegt: {name}", "detail.settingsNote": "Änderungen gelten sofort. Sie finden sie auch in den Einstellungen von Apple Music unter Ampify.", "done.setting": "{name}: {setting} geändert", "action.settingsOf": "Einstellungen von {name}",
    "detail.readmeLoading": "Beschreibung wird gelesen…",
    "action.settings": "Einstellungen", "action.openSettings": "Ampify-Einstellungen öffnen", "detail.can": "Was es kann", "detail.about": "Info", "detail.kind": "Typ", "detail.author": "Erstellt von", "detail.version": "Version", "detail.tags": "Stichwörter", "detail.gone": "Dieses Element ist weder im Katalog noch installiert.", "detail.noDescription": "Noch keine Beschreibung.",
  },
  es: {
    "tab.discover": "Descubrir", "intro.installed": "Lo que tienes instalado: el interruptor lo activa o desactiva, el engranaje abre sus ajustes.", "intro.discover": "Todo es gratis y se desactiva con un clic. Haz clic en una imagen para saber más.",
    "action.try": "Probar", "action.keep": "Conservar", "action.undo": "Deshacer", "trial.on": "Estás probando {name}.", "done.undone": "Todo vuelve a estar como antes",
    "search.all": "Un tema, una extensión…",
    "tab.theme": "Temas", "tab.extension": "Extensiones", "tab.app": "Apps", "tab.snippet": "Snippets", "tab.developer": "Desarrolladores", "tab.installed": "Instalados",
    "empty.theme": "Todavía no hay ningún tema en el catálogo.",
    "empty.extension": "Todavía no hay ninguna extensión en el catálogo.",
    "empty.app": "Todavía no hay ninguna app en el catálogo.",
    "empty.snippet": "Todavía no hay ningún snippet en el catálogo.",
    "empty.developer": "Todavía no hay ningún ejemplo para desarrolladores en el catálogo.",
    "empty.installed": "Todavía no hay nada instalado. Elige un tema o una extensión en las otras pestañas.",
    "intro.theme": "Un tema cambia el aspecto de Apple Music: colores, formas y fuentes. Se usa uno a la vez.",
    "intro.extension": "Una extensión añade una función a Apple Music. Muestra lo que puede hacer antes de que la actives.",
    "intro.app": "Una app es una página propia dentro de Apple Music, con su entrada en la barra lateral.",
    "intro.snippet": "Un snippet es un pequeño retoque de aspecto que activas además de un tema. Algunos necesitan código: antes indican lo que pueden hacer.",
    "shelf.player": "Pantalla completa y minirreproductor", "shelf.playbar": "Barra de reproducción", "shelf.artwork": "Portadas y colores", "shelf.lyrics": "Letras", "shelf.window": "Páginas y barra lateral",
    "shelf.sound": "Sonido y reproducción", "shelf.queue": "Qué suena después", "shelf.sharing": "Biblioteca y compartir", "shelf.developer": "Desarrolladores", "shelf.other": "Otros",
    "intro.developer": "Ejemplos para quien crea extensiones: pequeños fragmentos de código para leer y empezar. Apenas añaden nada a Apple Music.",
    "broken.title": "Por qué no se puede cargar",
    "broken.hint": "Desinstálalo y vuelve a instalarlo. Si el problema vuelve, avisa a su autor.",
    "kind.theme": "Tema", "kind.palette": "Colores", "kind.extension": "Extensión", "kind.app": "App", "kind.snippet": "Snippet",
    "by": "de {author}", "version": "versión {version}",
    "state.broken": "No se puede cargar: abre Detalles para ver por qué", "state.installed": "Instalado", "state.inUse": "En uso",
    "state.on": "Activado", "state.off": "Desactivado", "state.update": "Actualizar a {version}",
    "action.install": "Instalar", "action.update": "Actualizar", "action.use": "Usar", "action.turnOff": "Desactivar",
    "action.turnOn": "Activar", "action.details": "Detalles", "action.uninstall": "Desinstalar",
    "action.confirmUninstall": "Confirmar la desinstalación", "action.refresh": "Actualizar",
    "action.clearSearch": "Borrar la búsqueda", "action.appleLook": "Usar el aspecto de Apple Music",
    "action.previous": "Anterior", "action.next": "Siguiente",
    "uninstall.themeFirst": "Desactiva primero el tema",
    "perm.none": "No pide ningún permiso.",
    "perm.new": "nuevo en la versión {version}",
    "badge.new": "Nuevo",
    "action.updateAll": "Actualizar todo", "badge.updated": "Actualizado", "downloads.one": "1 descarga", "downloads.many": "{count} descargas",
    "updates.daily": "Ampify actualiza por sí solo todo lo del catálogo, una vez al día.", "updates.waiting": "A la espera de tu decisión, porque la nueva versión pide un permiso nuevo: {list}",
    "updates.today": "Actualizado automáticamente hoy: {list}", "updates.yesterday": "Actualizado automáticamente ayer: {list}", "updates.on": "Actualizado automáticamente el {date}: {list}", "day.yesterday": "ayer",
    "status.updating": "Actualizando {name} ({index} de {count})…", "done.updatedAll": "Actualizado: {list}", "status.notUpdated": "Sin actualizar: {list}", "detail.downloads": "Descargas", "detail.updated": "Última actualización",
    "scheme": "Variante",
    "theme.none": "Ningún tema: el aspecto propio de Apple Music.", "theme.inUse": "Tema en uso: {name}",
    "search.none": "Nada coincide con «{search}»",
    "search.where": "La búsqueda mira los nombres, autores, descripciones y etiquetas.",
    "catalog.unreadable": "No se puede leer el catálogo",
    "catalog.unreadableText": "Comprueba la conexión y actualiza. Lo que ya está instalado sigue funcionando y queda en Instalados.",
    "catalog.offline": "Ahora mismo no se puede leer el catálogo: estas son las copias instaladas.",
    "empty.title": "Aquí todavía no hay nada", "page": "Página {page} de {pages}",
    "status.reading": "Leyendo el catálogo…", "status.working": "Trabajando…",
    "status.unreadable": "No se puede leer el estado de Ampify: {error}", "status.unreadableReply": "respuesta ilegible",
    "status.failed": "Error: {error}", "status.failedCode": "Error (código {code})",
    "done.installedInUse": "Instalado y en uso: {name}", "done.installedOn": "Instalado y activado: {name}",
    "done.updated": "Actualizado a {version}: {name}", "done.inUse": "{name} en uso",
    "done.inUseScheme": "{name} en uso, variante {scheme}", "done.appleLook": "Ha vuelto el aspecto propio de Apple Music",
    "done.on": "Activado: {name}", "done.off": "Desactivado: {name}", "done.removed": "Desinstalado: {name}",
    "preview": "Vista previa de {name}",
    "detail.settings": "Ajustes", "detail.reset": "Restablecer", "detail.taken": "Ya en uso: {name}", "detail.settingsNote": "Los cambios se aplican al instante. También están en los Ajustes de Apple Music, en Ampify.", "done.setting": "{name}: ajuste «{setting}» cambiado", "action.settingsOf": "Ajustes de {name}",
    "detail.readmeLoading": "Leyendo su presentación…",
    "action.settings": "Ajustes", "action.openSettings": "Abrir los ajustes de Ampify", "detail.can": "Lo que puede hacer", "detail.about": "Información", "detail.kind": "Tipo", "detail.author": "Creado por", "detail.version": "Versión", "detail.tags": "Etiquetas", "detail.gone": "Este elemento ya no está en el catálogo ni instalado.", "detail.noDescription": "Todavía no hay descripción.",
  },
  pt: {
    "tab.discover": "Descobrir", "intro.installed": "O que você instalou: a chave ativa ou desativa, a engrenagem abre as configurações.", "intro.discover": "Tudo é grátis e se desativa com um clique. Clique em uma imagem para saber mais.",
    "action.try": "Experimentar", "action.keep": "Manter", "action.undo": "Desfazer", "trial.on": "Você está experimentando {name}.", "done.undone": "Tudo voltou a ser como antes",
    "search.all": "Um tema, uma extensão…",
    "tab.theme": "Temas", "tab.extension": "Extensões", "tab.app": "Apps", "tab.snippet": "Snippets", "tab.developer": "Desenvolvedores", "tab.installed": "Instalados",
    "empty.theme": "Ainda não há nenhum tema no catálogo.",
    "empty.extension": "Ainda não há nenhuma extensão no catálogo.",
    "empty.app": "Ainda não há nenhum app no catálogo.",
    "empty.snippet": "Ainda não há nenhum snippet no catálogo.",
    "empty.developer": "Ainda não há nenhum exemplo para desenvolvedores no catálogo.",
    "empty.installed": "Ainda não há nada instalado. Escolha um tema ou uma extensão nas outras abas.",
    "intro.theme": "Um tema muda a aparência do Apple Music: cores, formas e fontes. Usa-se um de cada vez.",
    "intro.extension": "Uma extensão adiciona uma função ao Apple Music. Ela lista o que pode fazer antes de você ativá-la.",
    "intro.app": "Um app é uma página própria dentro do Apple Music, com uma entrada na barra lateral.",
    "intro.snippet": "Um snippet é um pequeno ajuste de aparência que você ativa além de um tema. Alguns precisam de código: antes, eles listam o que podem fazer.",
    "shelf.player": "Tela cheia e miniplayer", "shelf.playbar": "Barra de reprodução", "shelf.artwork": "Capas e cores", "shelf.lyrics": "Letras", "shelf.window": "Páginas e barra lateral",
    "shelf.sound": "Som e reprodução", "shelf.queue": "O que toca depois", "shelf.sharing": "Biblioteca e compartilhamento", "shelf.developer": "Desenvolvedores", "shelf.other": "Outros",
    "intro.developer": "Exemplos para quem cria extensões: pequenos trechos de código para ler e começar. Quase não acrescentam nada ao Apple Music.",
    "broken.title": "Por que não carrega",
    "broken.hint": "Desinstale e instale de novo. Se o problema voltar, avise o autor.",
    "kind.theme": "Tema", "kind.palette": "Cores", "kind.extension": "Extensão", "kind.app": "App", "kind.snippet": "Snippet",
    "by": "por {author}", "version": "versão {version}",
    "state.broken": "Não carrega: abra Detalhes para ver o motivo", "state.installed": "Instalado", "state.inUse": "Em uso",
    "state.on": "Ativado", "state.off": "Desativado", "state.update": "Atualizar para {version}",
    "action.install": "Instalar", "action.update": "Atualizar", "action.use": "Usar", "action.turnOff": "Desativar",
    "action.turnOn": "Ativar", "action.details": "Detalhes", "action.uninstall": "Desinstalar",
    "action.confirmUninstall": "Confirmar a desinstalação", "action.refresh": "Atualizar",
    "action.clearSearch": "Limpar a busca", "action.appleLook": "Usar o visual do Apple Music",
    "action.previous": "Anterior", "action.next": "Próxima",
    "uninstall.themeFirst": "Desative o tema primeiro",
    "perm.none": "Não pede nenhuma permissão.",
    "perm.new": "novo na versão {version}",
    "badge.new": "Novo",
    "action.updateAll": "Atualizar tudo", "badge.updated": "Atualizado", "downloads.one": "1 download", "downloads.many": "{count} downloads",
    "updates.daily": "O Ampify atualiza sozinho tudo o que vem do catálogo, uma vez por dia.", "updates.waiting": "Aguardando você, porque a nova versão pede uma nova permissão: {list}",
    "updates.today": "Atualizado automaticamente hoje: {list}", "updates.yesterday": "Atualizado automaticamente ontem: {list}", "updates.on": "Atualizado automaticamente em {date}: {list}", "day.yesterday": "ontem",
    "status.updating": "Atualizando {name} ({index} de {count})…", "done.updatedAll": "Atualizado: {list}", "status.notUpdated": "Não atualizado: {list}", "detail.downloads": "Downloads", "detail.updated": "Última atualização",
    "scheme": "Variante",
    "theme.none": "Nenhum tema: o visual próprio do Apple Music.", "theme.inUse": "Tema em uso: {name}",
    "search.none": "Nada corresponde a “{search}”",
    "search.where": "A busca olha nomes, autores, descrições e etiquetas.",
    "catalog.unreadable": "Não foi possível ler o catálogo",
    "catalog.unreadableText": "Verifique a conexão e atualize. O que já está instalado continua funcionando e fica em Instalados.",
    "catalog.offline": "Não foi possível ler o catálogo agora: estas são as cópias instaladas.",
    "empty.title": "Ainda não há nada aqui", "page": "Página {page} de {pages}",
    "status.reading": "Lendo o catálogo…", "status.working": "Trabalhando…",
    "status.unreadable": "Não foi possível ler o estado do Ampify: {error}", "status.unreadableReply": "resposta ilegível",
    "status.failed": "Falhou: {error}", "status.failedCode": "Falhou (código {code})",
    "done.installedInUse": "Instalado e em uso: {name}", "done.installedOn": "Instalado e ativado: {name}",
    "done.updated": "Atualizado para {version}: {name}", "done.inUse": "{name} em uso",
    "done.inUseScheme": "{name} em uso, variante {scheme}", "done.appleLook": "O visual próprio do Apple Music voltou",
    "done.on": "Ativado: {name}", "done.off": "Desativado: {name}", "done.removed": "Desinstalado: {name}",
    "preview": "Prévia de {name}",
    "detail.settings": "Ajustes", "detail.reset": "Repor", "detail.taken": "Já em uso: {name}", "detail.settingsNote": "As mudanças valem na hora. Também estão nos Ajustes do Apple Music, em Ampify.", "done.setting": "{name}: ajuste “{setting}” alterado", "action.settingsOf": "Ajustes de {name}",
    "detail.readmeLoading": "Lendo a apresentação…",
    "action.settings": "Ajustes", "action.openSettings": "Abrir os ajustes do Ampify", "detail.can": "O que ele pode fazer", "detail.about": "Sobre", "detail.kind": "Tipo", "detail.author": "Criado por", "detail.version": "Versão", "detail.tags": "Etiquetas", "detail.gone": "Este elemento não está mais no catálogo nem instalado.", "detail.noDescription": "Ainda não há descrição.",
  },
  ru: {
    "tab.discover": "Обзор", "intro.installed": "Что установлено: переключатель включает и отключает, шестерёнка открывает настройки.", "intro.discover": "Всё бесплатно и отключается одним щелчком. Щёлкните картинку, чтобы узнать больше.",
    "action.try": "Попробовать", "action.keep": "Оставить", "action.undo": "Отменить", "trial.on": "Вы пробуете {name}.", "done.undone": "Всё снова как было",
    "search.all": "Тема, расширение…",
    "tab.theme": "Темы", "tab.extension": "Расширения", "tab.app": "Приложения", "tab.snippet": "Сниппеты", "tab.developer": "Разработчикам", "tab.installed": "Установлено",
    "empty.theme": "В каталоге пока нет тем.",
    "empty.extension": "В каталоге пока нет расширений.",
    "empty.app": "В каталоге пока нет приложений.",
    "empty.snippet": "В каталоге пока нет сниппетов.",
    "empty.developer": "В каталоге пока нет примеров для разработчиков.",
    "empty.installed": "Пока ничего не установлено. Выберите тему или расширение на других вкладках.",
    "intro.theme": "Тема меняет внешний вид Apple Music: цвета, формы и шрифты. Одновременно используется одна.",
    "intro.extension": "Расширение добавляет Apple Music новую функцию. Перед включением оно показывает, что ему разрешено делать.",
    "intro.app": "Приложение — это отдельная страница внутри Apple Music со своим пунктом в боковой панели.",
    "intro.snippet": "Сниппет — небольшая правка оформления, которая включается вместе с темой. Некоторым нужен код: они сначала показывают, что им разрешено.",
    "shelf.player": "Полный экран и мини-плеер", "shelf.playbar": "Панель воспроизведения", "shelf.artwork": "Обложки и цвета", "shelf.lyrics": "Тексты песен", "shelf.window": "Страницы и боковая панель",
    "shelf.sound": "Звук и воспроизведение", "shelf.queue": "Что играет дальше", "shelf.sharing": "Медиатека и обмен", "shelf.developer": "Разработчикам", "shelf.other": "Другое",
    "intro.developer": "Примеры для тех, кто пишет расширения: небольшие фрагменты кода, чтобы прочитать их и начать с них. Почти ничего не добавляют в Apple Music.",
    "broken.title": "Почему не загружается",
    "broken.hint": "Удалите и установите заново. Если проблема повторится, сообщите автору.",
    "kind.theme": "Тема", "kind.palette": "Цвета", "kind.extension": "Расширение", "kind.app": "Приложение", "kind.snippet": "Сниппет",
    "by": "автор: {author}", "version": "версия {version}",
    "state.broken": "Не загружается: причину смотрите в «Подробности»", "state.installed": "Установлено", "state.inUse": "Используется",
    "state.on": "Включено", "state.off": "Выключено", "state.update": "Обновить до {version}",
    "action.install": "Установить", "action.update": "Обновить", "action.use": "Использовать", "action.turnOff": "Выключить",
    "action.turnOn": "Включить", "action.details": "Подробности", "action.uninstall": "Удалить",
    "action.confirmUninstall": "Подтвердить удаление", "action.refresh": "Обновить",
    "action.clearSearch": "Очистить поиск", "action.appleLook": "Вернуть вид Apple Music",
    "action.previous": "Назад", "action.next": "Вперёд",
    "uninstall.themeFirst": "Сначала выключите тему",
    "perm.none": "Не запрашивает разрешений.",
    "perm.new": "новое в версии {version}",
    "badge.new": "Новое",
    "action.updateAll": "Обновить все", "badge.updated": "Обновлено", "downloads.one": "Загрузок: 1", "downloads.many": "Загрузок: {count}",
    "updates.daily": "Ampify сам обновляет всё из каталога раз в день.", "updates.waiting": "Ждёт вашего решения, так как новая версия просит новое разрешение: {list}",
    "updates.today": "Обновлено автоматически сегодня: {list}", "updates.yesterday": "Обновлено автоматически вчера: {list}", "updates.on": "Обновлено автоматически {date}: {list}", "day.yesterday": "вчера",
    "status.updating": "Обновление {name} ({index} из {count})…", "done.updatedAll": "Обновлено: {list}", "status.notUpdated": "Не обновлено: {list}", "detail.downloads": "Загрузки", "detail.updated": "Последнее обновление",
    "scheme": "Вариант",
    "theme.none": "Без темы: собственный вид Apple Music.", "theme.inUse": "Используемая тема: {name}",
    "search.none": "Ничего не найдено по запросу «{search}»",
    "search.where": "Поиск идёт по названиям, авторам, описаниям и тегам.",
    "catalog.unreadable": "Не удаётся прочитать каталог",
    "catalog.unreadableText": "Проверьте подключение и обновите страницу. Установленное продолжает работать и остаётся во вкладке «Установлено».",
    "catalog.offline": "Сейчас не удаётся прочитать каталог: показаны установленные копии.",
    "empty.title": "Здесь пока ничего нет", "page": "Страница {page} из {pages}",
    "status.reading": "Чтение каталога…", "status.working": "Выполняется…",
    "status.unreadable": "Не удаётся прочитать состояние Ampify: {error}", "status.unreadableReply": "нечитаемый ответ",
    "status.failed": "Ошибка: {error}", "status.failedCode": "Ошибка (код {code})",
    "done.installedInUse": "{name} установлено и используется", "done.installedOn": "{name} установлено и включено",
    "done.updated": "{name} обновлено до {version}", "done.inUse": "{name} используется",
    "done.inUseScheme": "{name} используется, вариант {scheme}", "done.appleLook": "Вернулся собственный вид Apple Music",
    "done.on": "{name} включено", "done.off": "{name} выключено", "done.removed": "{name} удалено",
    "preview": "Предпросмотр: {name}",
    "detail.settings": "Настройки", "detail.reset": "Сбросить", "detail.taken": "Уже занято: {name}", "detail.settingsNote": "Изменения применяются сразу. Они есть и в настройках Apple Music, в разделе Ampify.", "done.setting": "{name}: «{setting}» изменено", "action.settingsOf": "Настройки {name}",
    "detail.readmeLoading": "Чтение описания…",
    "action.settings": "Настройки", "action.openSettings": "Открыть настройки Ampify", "detail.can": "Что оно умеет", "detail.about": "Сведения", "detail.kind": "Тип", "detail.author": "Автор", "detail.version": "Версия", "detail.tags": "Теги", "detail.gone": "Этого элемента больше нет ни в каталоге, ни среди установленных.", "detail.noDescription": "Описания пока нет.",
  },
  ja: {
    "tab.discover": "見つける", "intro.installed": "インストール済みの項目です。スイッチでオン・オフ、歯車で設定を開きます。", "intro.discover": "すべて無料で、ワンクリックでオフにできます。画像をクリックすると詳しく見られます。",
    "action.try": "試す", "action.keep": "このまま使う", "action.undo": "元に戻す", "trial.on": "{name} を試しています。", "done.undone": "元の状態に戻しました",
    "search.all": "テーマ、拡張機能…",
    "tab.theme": "テーマ", "tab.extension": "拡張機能", "tab.app": "アプリ", "tab.snippet": "スニペット", "tab.developer": "開発者向け", "tab.installed": "インストール済み",
    "empty.theme": "カタログにはまだテーマがありません。",
    "empty.extension": "カタログにはまだ拡張機能がありません。",
    "empty.app": "カタログにはまだアプリがありません。",
    "empty.snippet": "カタログにはまだスニペットがありません。",
    "empty.developer": "カタログにはまだ開発者向けのサンプルがありません。",
    "empty.installed": "まだ何もインストールされていません。ほかのタブからテーマや拡張機能を選んでください。",
    "intro.theme": "テーマは Apple Music の見た目 (色、形、フォント) を変えます。一度に使えるのは 1 つです。",
    "intro.extension": "拡張機能は Apple Music に機能を追加します。オンにする前に、許可される操作が一覧で表示されます。",
    "intro.app": "アプリは Apple Music の中にある専用ページで、サイドバーに項目が追加されます。",
    "intro.snippet": "スニペットは見た目の小さな調整で、テーマに加えてオンにできます。一部はコードを使うため、できることを先に表示します。",
    "shelf.player": "フルスクリーンとミニプレーヤー", "shelf.playbar": "再生バー", "shelf.artwork": "アートワークと色", "shelf.lyrics": "歌詞", "shelf.window": "ページとサイドバー",
    "shelf.sound": "サウンドと再生", "shelf.queue": "次に再生する曲", "shelf.sharing": "ライブラリと共有", "shelf.developer": "開発者向け", "shelf.other": "その他",
    "intro.developer": "拡張機能を作る人のためのサンプルです。読んで出発点にできる、小さなコードです。Apple Music にはほとんど何も加えません。",
    "broken.title": "読み込めない理由",
    "broken.hint": "いったんアンインストールして、もう一度インストールしてください。再発する場合は作者にお知らせください。",
    "kind.theme": "テーマ", "kind.palette": "カラー", "kind.extension": "拡張機能", "kind.app": "アプリ", "kind.snippet": "スニペット",
    "by": "作者： {author}", "version": "バージョン {version}",
    "state.broken": "読み込めません。理由は「詳細」で確認できます", "state.installed": "インストール済み", "state.inUse": "使用中",
    "state.on": "オン", "state.off": "オフ", "state.update": "{version} に更新",
    "action.install": "インストール", "action.update": "更新", "action.use": "使う", "action.turnOff": "オフにする",
    "action.turnOn": "オンにする", "action.details": "詳細", "action.uninstall": "アンインストール",
    "action.confirmUninstall": "アンインストールを確認", "action.refresh": "再読み込み",
    "action.clearSearch": "検索をクリア", "action.appleLook": "Apple Music の見た目に戻す",
    "action.previous": "前へ", "action.next": "次へ",
    "uninstall.themeFirst": "先にテーマをオフにしてください",
    "perm.none": "権限は必要ありません。",
    "perm.new": "バージョン {version} で追加",
    "badge.new": "新着",
    "action.updateAll": "すべて更新", "badge.updated": "更新", "downloads.one": "1 ダウンロード", "downloads.many": "{count} ダウンロード",
    "updates.daily": "カタログから入れたものは、Ampify が 1 日 1 回自動で更新します。", "updates.waiting": "新しいバージョンが新しい権限を求めているため、確認待ちです：{list}",
    "updates.today": "今日自動で更新：{list}", "updates.yesterday": "昨日自動で更新：{list}", "updates.on": "{date} に自動で更新：{list}", "day.yesterday": "昨日",
    "status.updating": "{name} を更新中（{index}/{count}）…", "done.updatedAll": "更新しました：{list}", "status.notUpdated": "更新できませんでした：{list}", "detail.downloads": "ダウンロード数", "detail.updated": "最終更新",
    "scheme": "バリエーション",
    "theme.none": "テーマなし： Apple Music 本来の見た目です。", "theme.inUse": "使用中のテーマ： {name}",
    "search.none": "「{search}」に一致するものはありません",
    "search.where": "検索の対象は、名前、作者、説明、タグです。",
    "catalog.unreadable": "カタログを読み込めません",
    "catalog.unreadableText": "接続を確認して、再読み込みしてください。インストール済みのものはそのまま使え、「インストール済み」に残ります。",
    "catalog.offline": "いまはカタログを読み込めません。インストール済みのコピーを表示しています。",
    "empty.title": "まだ何もありません", "page": "{page} / {pages} ページ",
    "status.reading": "カタログを読み込み中…", "status.working": "処理中…",
    "status.unreadable": "Ampify の状態を読み取れません： {error}", "status.unreadableReply": "読み取れない応答",
    "status.failed": "失敗しました： {error}", "status.failedCode": "失敗しました（コード {code}）",
    "done.installedInUse": "{name} をインストールして使用中です", "done.installedOn": "{name} をインストールしてオンにしました",
    "done.updated": "{name} を {version} に更新しました", "done.inUse": "{name} を使用中です",
    "done.inUseScheme": "{name} を使用中（バリエーション： {scheme}）", "done.appleLook": "Apple Music 本来の見た目に戻しました",
    "done.on": "{name} をオンにしました", "done.off": "{name} をオフにしました", "done.removed": "{name} をアンインストールしました",
    "preview": "{name} のプレビュー",
    "detail.settings": "設定", "detail.reset": "初期値に戻す", "detail.taken": "使用中: {name}", "detail.settingsNote": "変更はすぐに反映されます。Apple Music の設定の「Ampify」にもあります。", "done.setting": "{name}：{setting} を変更しました", "action.settingsOf": "{name} の設定",
    "detail.readmeLoading": "説明を読み込んでいます…",
    "action.settings": "設定", "action.openSettings": "Ampify の設定を開く", "detail.can": "できること", "detail.about": "情報", "detail.kind": "種類", "detail.author": "作者", "detail.version": "バージョン", "detail.tags": "タグ", "detail.gone": "この要素はカタログにもインストール済みにもありません。", "detail.noDescription": "説明はまだありません。",
  },
  zh: {
    "tab.discover": "发现", "intro.installed": "你已安装的内容：开关用于开启或关闭，齿轮打开设置。", "intro.discover": "全部免费，点一下即可关闭。点击图片查看详情。",
    "action.try": "试用", "action.keep": "保留", "action.undo": "撤销", "trial.on": "正在试用 {name}。", "done.undone": "已恢复原来的样子",
    "search.all": "主题、扩展…",
    "tab.theme": "主题", "tab.extension": "扩展", "tab.app": "应用", "tab.snippet": "代码片段", "tab.developer": "开发者", "tab.installed": "已安装",
    "empty.theme": "目录中暂时没有主题。",
    "empty.extension": "目录中暂时没有扩展。",
    "empty.app": "目录中暂时没有应用。",
    "empty.snippet": "目录中暂时没有代码片段。",
    "empty.developer": "目录中暂时没有面向开发者的示例。",
    "empty.installed": "还没有安装任何内容。请在其他标签页中选择主题或扩展。",
    "intro.theme": "主题会改变 Apple Music 的外观：颜色、形状和字体。同一时间只使用一个。",
    "intro.extension": "扩展会为 Apple Music 增加功能。开启前，它会列出自己被允许做的事。",
    "intro.app": "应用是 Apple Music 里的独立页面，在侧边栏中有自己的入口。",
    "intro.snippet": "代码片段是对外观的小调整，可在主题之外额外开启。少数需要运行代码，会先列出它们可以做什么。",
    "shelf.player": "全屏和迷你播放器", "shelf.playbar": "播放栏", "shelf.artwork": "封面和颜色", "shelf.lyrics": "歌词", "shelf.window": "页面和边栏",
    "shelf.sound": "声音和播放", "shelf.queue": "接下来播放", "shelf.sharing": "资料库和分享", "shelf.developer": "开发者", "shelf.other": "其他",
    "intro.developer": "为制作扩展的人准备的示例：可以阅读并以此起步的小段代码。它们几乎不会给 Apple Music 增加任何功能。",
    "broken.title": "无法加载的原因",
    "broken.hint": "请卸载后重新安装。如果问题再次出现，请告知其作者。",
    "kind.theme": "主题", "kind.palette": "配色", "kind.extension": "扩展", "kind.app": "应用", "kind.snippet": "代码片段",
    "by": "作者：{author}", "version": "版本 {version}",
    "state.broken": "无法加载：打开“详情”查看原因", "state.installed": "已安装", "state.inUse": "使用中",
    "state.on": "已开启", "state.off": "已关闭", "state.update": "更新到 {version}",
    "action.install": "安装", "action.update": "更新", "action.use": "使用", "action.turnOff": "关闭",
    "action.turnOn": "开启", "action.details": "详情", "action.uninstall": "卸载",
    "action.confirmUninstall": "确认卸载", "action.refresh": "刷新",
    "action.clearSearch": "清除搜索", "action.appleLook": "恢复 Apple Music 原本的外观",
    "action.previous": "上一页", "action.next": "下一页",
    "uninstall.themeFirst": "请先关闭该主题",
    "perm.none": "不需要任何权限。",
    "perm.new": "版本 {version} 新增",
    "badge.new": "新",
    "action.updateAll": "全部更新", "badge.updated": "已更新", "downloads.one": "1 次下载", "downloads.many": "{count} 次下载",
    "updates.daily": "Ampify 每天自动更新一次来自目录的所有内容。", "updates.waiting": "新版本需要新的权限，等待您确认：{list}",
    "updates.today": "今天自动更新：{list}", "updates.yesterday": "昨天自动更新：{list}", "updates.on": "{date} 自动更新：{list}", "day.yesterday": "昨天",
    "status.updating": "正在更新 {name}（{index}/{count}）…", "done.updatedAll": "已更新：{list}", "status.notUpdated": "未更新：{list}", "detail.downloads": "下载次数", "detail.updated": "最近更新",
    "scheme": "配色方案",
    "theme.none": "没有主题：Apple Music 原本的外观。", "theme.inUse": "正在使用的主题：{name}",
    "search.none": "没有与“{search}”匹配的内容",
    "search.where": "搜索范围包括名称、作者、描述和标签。",
    "catalog.unreadable": "无法读取目录",
    "catalog.unreadableText": "请检查网络连接，然后刷新。已安装的内容仍可使用，并保留在“已安装”中。",
    "catalog.offline": "暂时无法读取目录：这里显示的是已安装的副本。",
    "empty.title": "这里还没有内容", "page": "第 {page} 页，共 {pages} 页",
    "status.reading": "正在读取目录…", "status.working": "正在处理…",
    "status.unreadable": "无法读取 Ampify 的状态：{error}", "status.unreadableReply": "无法识别的响应",
    "status.failed": "失败：{error}", "status.failedCode": "失败（代码 {code}）",
    "done.installedInUse": "{name} 已安装并正在使用", "done.installedOn": "{name} 已安装并开启",
    "done.updated": "{name} 已更新到 {version}", "done.inUse": "正在使用 {name}",
    "done.inUseScheme": "正在使用 {name}，配色方案：{scheme}", "done.appleLook": "已恢复 Apple Music 原本的外观",
    "done.on": "{name} 已开启", "done.off": "{name} 已关闭", "done.removed": "{name} 已卸载",
    "preview": "{name} 的预览",
    "detail.settings": "设置", "detail.reset": "恢复默认", "detail.taken": "已被占用：{name}", "detail.settingsNote": "更改会立即生效。也可以在 Apple Music 的“设置”中的 Ampify 下找到。", "done.setting": "{name}：已更改 {setting}", "action.settingsOf": "{name} 的设置",
    "detail.readmeLoading": "正在读取介绍…",
    "action.settings": "设置", "action.openSettings": "打开 Ampify 设置", "detail.can": "它可以做什么", "detail.about": "关于", "detail.kind": "类型", "detail.author": "作者", "detail.version": "版本", "detail.tags": "标签", "detail.gone": "该内容已不在目录中，也未安装。", "detail.noDescription": "暂无描述。",
  },
  it: {
    "tab.discover": "Scopri", "intro.installed": "Ciò che hai installato: l'interruttore lo attiva o disattiva, l'ingranaggio apre le impostazioni.", "intro.discover": "È tutto gratis e si disattiva con un clic. Fai clic su un'immagine per saperne di più.",
    "action.try": "Prova", "action.keep": "Mantieni", "action.undo": "Annulla", "trial.on": "Stai provando {name}.", "done.undone": "È tutto come prima",
    "search.all": "Un tema, un'estensione…",
    "tab.theme": "Temi", "tab.extension": "Estensioni", "tab.app": "App", "tab.snippet": "Snippet", "tab.developer": "Sviluppatori", "tab.installed": "Installati",
    "empty.theme": "Ancora nessun tema nel catalogo.",
    "empty.extension": "Ancora nessuna estensione nel catalogo.",
    "empty.app": "Ancora nessuna app nel catalogo.",
    "empty.snippet": "Ancora nessuno snippet nel catalogo.",
    "empty.developer": "Ancora nessun esempio per sviluppatori nel catalogo.",
    "empty.installed": "Ancora nulla di installato. Scegli un tema o un'estensione nelle altre schede.",
    "intro.theme": "Un tema cambia l'aspetto di Apple Music: colori, forme e caratteri. Se ne usa uno alla volta.",
    "intro.extension": "Un'estensione aggiunge una funzione ad Apple Music. Elenca ciò che può fare prima che tu la attivi.",
    "intro.app": "Un'app è una pagina a sé dentro Apple Music, con una voce nella barra laterale.",
    "intro.snippet": "Uno snippet è un piccolo ritocco all'aspetto, da attivare oltre a un tema. Alcuni hanno bisogno di codice: prima elencano cosa possono fare.",
    "shelf.player": "Schermo intero e mini player", "shelf.playbar": "Barra di riproduzione", "shelf.artwork": "Copertine e colori", "shelf.lyrics": "Testi", "shelf.window": "Pagine e barra laterale",
    "shelf.sound": "Suono e riproduzione", "shelf.queue": "Cosa suona dopo", "shelf.sharing": "Libreria e condivisione", "shelf.developer": "Sviluppatori", "shelf.other": "Altro",
    "intro.developer": "Esempi per chi crea estensioni: piccoli pezzi di codice da leggere e da cui partire. Aggiungono poco o nulla ad Apple Music.",
    "broken.title": "Perché non si carica",
    "broken.hint": "Disinstallalo e installalo di nuovo. Se il problema si ripresenta, avvisa l'autore.",
    "kind.theme": "Tema", "kind.palette": "Colori", "kind.extension": "Estensione", "kind.app": "App", "kind.snippet": "Snippet",
    "by": "di {author}", "version": "versione {version}",
    "state.broken": "Non si carica: apri Dettagli per vedere perché", "state.installed": "Installato", "state.inUse": "In uso",
    "state.on": "Attivo", "state.off": "Disattivo", "state.update": "Aggiorna alla {version}",
    "action.install": "Installa", "action.update": "Aggiorna", "action.use": "Usa", "action.turnOff": "Disattiva",
    "action.turnOn": "Attiva", "action.details": "Dettagli", "action.uninstall": "Disinstalla",
    "action.confirmUninstall": "Conferma la disinstallazione", "action.refresh": "Aggiorna elenco",
    "action.clearSearch": "Cancella la ricerca", "action.appleLook": "Usa l'aspetto di Apple Music",
    "action.previous": "Precedente", "action.next": "Successiva",
    "uninstall.themeFirst": "Disattiva prima il tema",
    "perm.none": "Non richiede alcun permesso.",
    "perm.new": "novità della versione {version}",
    "badge.new": "Nuovo",
    "action.updateAll": "Aggiorna tutto", "badge.updated": "Aggiornato", "downloads.one": "1 download", "downloads.many": "{count} download",
    "updates.daily": "Ampify aggiorna da solo tutto ciò che viene dal catalogo, una volta al giorno.", "updates.waiting": "In attesa di te, perché la nuova versione chiede un nuovo permesso: {list}",
    "updates.today": "Aggiornato automaticamente oggi: {list}", "updates.yesterday": "Aggiornato automaticamente ieri: {list}", "updates.on": "Aggiornato automaticamente il {date}: {list}", "day.yesterday": "ieri",
    "status.updating": "Aggiornamento di {name} ({index} di {count})…", "done.updatedAll": "Aggiornato: {list}", "status.notUpdated": "Non aggiornato: {list}", "detail.downloads": "Download", "detail.updated": "Ultimo aggiornamento",
    "scheme": "Variante",
    "theme.none": "Nessun tema: l'aspetto di Apple Music.", "theme.inUse": "Tema in uso: {name}",
    "search.none": "Nessun risultato per «{search}»",
    "search.where": "La ricerca guarda nomi, autori, descrizioni e tag.",
    "catalog.unreadable": "Impossibile leggere il catalogo",
    "catalog.unreadableText": "Controlla la connessione, poi aggiorna. Ciò che è installato continua a funzionare e resta in Installati.",
    "catalog.offline": "Impossibile leggere il catalogo in questo momento: queste sono le copie installate.",
    "empty.title": "Ancora nulla qui", "page": "Pagina {page} di {pages}",
    "status.reading": "Lettura del catalogo…", "status.working": "In corso…",
    "status.unreadable": "Impossibile leggere lo stato di Ampify: {error}", "status.unreadableReply": "risposta illeggibile",
    "status.failed": "Non riuscito: {error}", "status.failedCode": "Non riuscito (codice {code})",
    "done.installedInUse": "{name} installato e in uso", "done.installedOn": "{name} installato e attivo",
    "done.updated": "{name} aggiornato alla {version}", "done.inUse": "{name} in uso",
    "done.inUseScheme": "{name} in uso, variante {scheme}", "done.appleLook": "È tornato l'aspetto di Apple Music",
    "done.on": "{name} attivato", "done.off": "{name} disattivato", "done.removed": "{name} disinstallato",
    "preview": "Anteprima di {name}",
    "detail.settings": "Impostazioni", "detail.reset": "Ripristina", "detail.taken": "Già in uso: {name}", "detail.settingsNote": "Le modifiche si applicano subito. Le trovi anche nelle Impostazioni di Apple Music, sotto Ampify.", "done.setting": "{name}: {setting} modificato", "action.settingsOf": "Impostazioni di {name}",
    "detail.readmeLoading": "Lettura della descrizione…",
    "action.settings": "Impostazioni", "action.openSettings": "Apri le impostazioni di Ampify", "detail.can": "Cosa può fare", "detail.about": "Informazioni", "detail.kind": "Tipo", "detail.author": "Creato da", "detail.version": "Versione", "detail.tags": "Tag", "detail.gone": "Questo elemento non è più nel catalogo né installato.", "detail.noDescription": "Ancora nessuna descrizione.",
  },
  ko: {
    "tab.discover": "둘러보기", "intro.installed": "설치한 항목입니다. 스위치로 켜고 끄며, 톱니바퀴로 설정을 엽니다.", "intro.discover": "모두 무료이고 클릭 한 번으로 끌 수 있습니다. 그림을 클릭하면 더 볼 수 있습니다.",
    "action.try": "사용해 보기", "action.keep": "유지", "action.undo": "실행 취소", "trial.on": "{name} 사용해 보는 중입니다.", "done.undone": "이전 상태로 돌아갔습니다",
    "search.all": "테마, 확장 기능…",
    "tab.theme": "테마", "tab.extension": "확장 기능", "tab.app": "앱", "tab.snippet": "스니펫", "tab.developer": "개발자용", "tab.installed": "설치됨",
    "empty.theme": "카탈로그에 아직 테마가 없습니다.",
    "empty.extension": "카탈로그에 아직 확장 기능이 없습니다.",
    "empty.app": "카탈로그에 아직 앱이 없습니다.",
    "empty.snippet": "카탈로그에 아직 스니펫이 없습니다.",
    "empty.developer": "카탈로그에 아직 개발자용 예제가 없습니다.",
    "empty.installed": "아직 설치된 것이 없습니다. 다른 탭에서 테마나 확장 기능을 골라 보세요.",
    "intro.theme": "테마는 Apple Music의 모양(색, 형태, 글꼴)을 바꿉니다. 한 번에 하나만 사용합니다.",
    "intro.extension": "확장 기능은 Apple Music에 기능을 더합니다. 켜기 전에 허용된 작업 목록을 보여 줍니다.",
    "intro.app": "앱은 Apple Music 안의 별도 페이지이며, 사이드바에 항목이 생깁니다.",
    "intro.snippet": "스니펫은 모양을 살짝 바꾸는 기능으로, 테마와 함께 켤 수 있습니다. 일부는 코드가 필요하며, 할 수 있는 일을 먼저 알려 줍니다.",
    "shelf.player": "전체 화면 및 미니 플레이어", "shelf.playbar": "재생 막대", "shelf.artwork": "앨범 아트 및 색상", "shelf.lyrics": "가사", "shelf.window": "페이지 및 사이드바",
    "shelf.sound": "사운드 및 재생", "shelf.queue": "다음에 재생할 곡", "shelf.sharing": "보관함 및 공유", "shelf.developer": "개발자용", "shelf.other": "기타",
    "intro.developer": "확장 기능을 만드는 분을 위한 예제입니다. 읽고 시작점으로 삼을 수 있는 작은 코드이며, Apple Music에는 거의 아무것도 더하지 않습니다.",
    "broken.title": "로드되지 않는 이유",
    "broken.hint": "제거한 뒤 다시 설치하세요. 문제가 계속되면 제작자에게 알려 주세요.",
    "kind.theme": "테마", "kind.palette": "색상", "kind.extension": "확장 기능", "kind.app": "앱", "kind.snippet": "스니펫",
    "by": "{author} 제작", "version": "버전 {version}",
    "state.broken": "로드할 수 없음: 자세히를 열어 이유 확인", "state.installed": "설치됨", "state.inUse": "사용 중",
    "state.on": "켜짐", "state.off": "꺼짐", "state.update": "{version}(으)로 업데이트",
    "action.install": "설치", "action.update": "업데이트", "action.use": "사용", "action.turnOff": "끄기",
    "action.turnOn": "켜기", "action.details": "자세히", "action.uninstall": "제거",
    "action.confirmUninstall": "제거 확인", "action.refresh": "새로 고침",
    "action.clearSearch": "검색 지우기", "action.appleLook": "Apple Music 기본 모양 사용",
    "action.previous": "이전", "action.next": "다음",
    "uninstall.themeFirst": "먼저 테마를 끄세요",
    "perm.none": "권한이 필요하지 않습니다.",
    "perm.new": "버전 {version}에서 추가됨",
    "badge.new": "신규",
    "action.updateAll": "모두 업데이트", "badge.updated": "업데이트됨", "downloads.one": "다운로드 1회", "downloads.many": "다운로드 {count}회",
    "updates.daily": "Ampify가 카탈로그의 모든 항목을 하루에 한 번 자동으로 업데이트합니다.", "updates.waiting": "새 버전이 새 권한을 요청하여 확인을 기다리는 중: {list}",
    "updates.today": "오늘 자동으로 업데이트됨: {list}", "updates.yesterday": "어제 자동으로 업데이트됨: {list}", "updates.on": "{date}에 자동으로 업데이트됨: {list}", "day.yesterday": "어제",
    "status.updating": "{name} 업데이트 중({index}/{count})…", "done.updatedAll": "업데이트함: {list}", "status.notUpdated": "업데이트하지 못함: {list}", "detail.downloads": "다운로드", "detail.updated": "마지막 업데이트",
    "scheme": "변형",
    "theme.none": "테마 없음: Apple Music 기본 모양.", "theme.inUse": "사용 중인 테마: {name}",
    "search.none": "“{search}”와(과) 일치하는 항목이 없습니다",
    "search.where": "이름, 제작자, 설명, 태그에서 검색합니다.",
    "catalog.unreadable": "카탈로그를 읽을 수 없습니다",
    "catalog.unreadableText": "연결을 확인한 뒤 새로 고치세요. 설치된 항목은 계속 작동하며 설치됨에 남아 있습니다.",
    "catalog.offline": "지금은 카탈로그를 읽을 수 없습니다. 설치된 사본을 보여 줍니다.",
    "empty.title": "아직 아무것도 없습니다", "page": "{page} / {pages} 페이지",
    "status.reading": "카탈로그 읽는 중…", "status.working": "처리 중…",
    "status.unreadable": "Ampify의 상태를 읽을 수 없습니다: {error}", "status.unreadableReply": "읽을 수 없는 응답",
    "status.failed": "실패: {error}", "status.failedCode": "실패 (코드 {code})",
    "done.installedInUse": "{name}을(를) 설치하고 사용 중", "done.installedOn": "{name}을(를) 설치하고 켬",
    "done.updated": "{name}을(를) {version}(으)로 업데이트했습니다", "done.inUse": "{name} 사용 중",
    "done.inUseScheme": "{name} 사용 중, {scheme} 변형", "done.appleLook": "Apple Music 기본 모양으로 돌아왔습니다",
    "done.on": "{name}을(를) 켰습니다", "done.off": "{name}을(를) 껐습니다", "done.removed": "{name}을(를) 제거했습니다",
    "preview": "{name} 미리보기",
    "detail.settings": "설정", "detail.reset": "초기화", "detail.taken": "이미 사용 중: {name}", "detail.settingsNote": "변경은 바로 적용됩니다. Apple Music 설정의 Ampify에서도 볼 수 있습니다.", "done.setting": "{name}: {setting} 변경됨", "action.settingsOf": "{name} 설정",
    "detail.readmeLoading": "설명 읽는 중…",
    "action.settings": "설정", "action.openSettings": "Ampify 설정 열기", "detail.can": "할 수 있는 일", "detail.about": "정보", "detail.kind": "종류", "detail.author": "제작자", "detail.version": "버전", "detail.tags": "태그", "detail.gone": "이 항목은 카탈로그에도 없고 설치되어 있지도 않습니다.", "detail.noDescription": "아직 설명이 없습니다.",
  },
});
// French elides "de" before a vowel: "Réglages d'Égaliseur animé", not "de Égaliseur". A name that starts with an h
// keeps "de" (aspirated or not, it cannot be told from the letters).
const ELIDES = /^[AEIOUYÀÂÄÉÈÊËÎÏÔÖŒÙÛÜaeiouyàâäéèêëîïôöœùûü]/;
const t = (key, values) => {
  const text = Ampify.i18n.t(key, values);
  const name = values && typeof values.name === "string" ? values.name : "";
  if (Ampify.i18n.language !== "fr" || !ELIDES.test(name)) return text;
  return text.replace("de " + name, "d'" + name);
};

// One sentence per permission, shown before the installation and before turning it on.
const PERMISSIONS = {
  en: {
    "player.read": "see the track that is playing",
    "player.control": "play, pause and change track",
    "audio.analyze": "analyze the sound (tempo, volume)",
    "audio.gain": "make the sound louder or quieter",
    "audio.eq": "set an equalizer",
    "audio.mix": "mix each song into the next",
    "audio.sing": "take the voices out of the music",
    storage: "keep its settings",
    notifications: "show notifications",
    "ipc.discord": "talk to Discord (status)",
    "midi.input": "read a MIDI controller",
    "airplay.control": "control a HomePod or Apple TV on your network",
    "library.read": "read the library",
    "library.write": "create playlists and change its own",
    "spotify.control": "control the Spotify app on this PC, and mute it",
    "services.read": "read the state of Ampify's services",
    "ui.keyboard": "add keyboard shortcuts",
    "ui.topbar": "add a button at the top",
    "ui.playbar": "add a button in the playback bar",
    "ui.sidebar": "add an entry to the sidebar",
    "ui.menu": "add menu entries",
    "ui.popup": "open pop-up windows",
    "ui.panel": "show a panel on the right",
    "ui.page": "add a page",
    "ui.window": "open a window",
    "ui.tray": "add an icon near the clock",
    "ui.fullscreen": "cover the window with a full-screen view",
    "fs.output": "write text files in its Ampify folder",
    "fs.open": "read a file you choose",
    "kit.manage": "install and remove elements through ampify",
    "clipboard.read": "read what you copied",
    "clipboard.write": "copy text to the clipboard",
    network: "send requests to {host}",
  },
  fr: {
    "player.read": "voir le morceau en cours",
    "player.control": "lancer, mettre en pause et changer de morceau",
    "audio.analyze": "analyser le son (tempo, volume)",
    "audio.gain": "rendre le son plus fort ou plus faible",
    "audio.eq": "régler un égaliseur",
    "audio.mix": "enchaîner les morceaux en les mixant",
    "audio.sing": "retirer les voix de la musique",
    storage: "garder ses réglages",
    notifications: "afficher des notifications",
    "ipc.discord": "parler à Discord (statut)",
    "midi.input": "lire un contrôleur MIDI",
    "airplay.control": "contrôler un HomePod ou une Apple TV de votre réseau",
    "library.read": "lire la bibliothèque",
    "library.write": "créer des playlists et modifier les siennes",
    "spotify.control": "piloter l'application Spotify de ce PC et couper son son",
    "services.read": "lire l'état des services d'Ampify",
    "ui.keyboard": "ajouter des raccourcis clavier",
    "ui.topbar": "ajouter un bouton en haut",
    "ui.playbar": "ajouter un bouton dans la barre de lecture",
    "ui.sidebar": "ajouter une entrée dans la barre latérale",
    "ui.menu": "ajouter des entrées de menu",
    "ui.popup": "ouvrir des fenêtres surgissantes",
    "ui.panel": "afficher un panneau à droite",
    "ui.page": "ajouter une page",
    "ui.window": "ouvrir une fenêtre",
    "ui.tray": "ajouter une icône près de l'horloge",
    "ui.fullscreen": "couvrir la fenêtre d'une vue plein écran",
    "fs.output": "écrire des fichiers texte dans son dossier Ampify",
    "fs.open": "lire un fichier que vous choisissez",
    "kit.manage": "installer et retirer des éléments avec ampify",
    "clipboard.read": "lire ce que vous avez copié",
    "clipboard.write": "copier du texte dans le presse-papiers",
    network: "envoyer des requêtes à {host}",
  },
  de: {
    "player.read": "den aktuell laufenden Titel sehen",
    "player.control": "wiedergeben, pausieren und den Titel wechseln",
    "audio.analyze": "den Klang analysieren (Tempo, Lautstärke)",
    "audio.gain": "den Klang lauter oder leiser machen",
    "audio.eq": "einen Equalizer einstellen",
    "audio.mix": "Titel ineinander mischen",
    "audio.sing": "die Stimmen aus der Musik entfernen",
    storage: "seine Einstellungen speichern",
    notifications: "Benachrichtigungen anzeigen",
    "ipc.discord": "mit Discord sprechen (Status)",
    "midi.input": "einen MIDI-Controller auslesen",
    "airplay.control": "einen HomePod oder ein Apple TV im Netzwerk steuern",
    "library.read": "die Mediathek lesen",
    "library.write": "Playlists erstellen und die eigenen ändern",
    "spotify.control": "die Spotify-App auf diesem PC steuern und stummschalten",
    "services.read": "den Zustand der Ampify-Dienste lesen",
    "ui.keyboard": "Tastenkürzel hinzufügen",
    "ui.topbar": "oben eine Schaltfläche hinzufügen",
    "ui.playbar": "eine Schaltfläche in der Wiedergabeleiste hinzufügen",
    "ui.sidebar": "einen Eintrag in der Seitenleiste hinzufügen",
    "ui.menu": "Menüeinträge hinzufügen",
    "ui.popup": "Popup-Fenster öffnen",
    "ui.panel": "rechts ein Panel anzeigen",
    "ui.page": "eine Seite hinzufügen",
    "ui.window": "ein Fenster öffnen",
    "ui.tray": "ein Symbol neben der Uhr hinzufügen",
    "ui.fullscreen": "das Fenster mit einer Vollbildansicht überdecken",
    "fs.output": "Textdateien in seinen Ampify-Ordner schreiben",
    "fs.open": "eine von dir gewählte Datei lesen",
    "kit.manage": "Elemente über ampify installieren und entfernen",
    "clipboard.read": "lesen, was Sie kopiert haben",
    "clipboard.write": "Text in die Zwischenablage kopieren",
    network: "Anfragen an {host} senden",
  },
  es: {
    "player.read": "ver la canción que suena",
    "player.control": "reproducir, pausar y cambiar de canción",
    "audio.analyze": "analizar el sonido (tempo, volumen)",
    "audio.gain": "subir o bajar el volumen del sonido",
    "audio.eq": "ajustar un ecualizador",
    "audio.mix": "mezclar cada canción con la siguiente",
    "audio.sing": "quitar las voces de la música",
    storage: "guardar sus ajustes",
    notifications: "mostrar notificaciones",
    "ipc.discord": "hablar con Discord (estado)",
    "midi.input": "leer un controlador MIDI",
    "airplay.control": "controlar un HomePod o un Apple TV de tu red",
    "library.read": "leer la biblioteca",
    "library.write": "crear playlists y modificar las suyas",
    "spotify.control": "controlar la app de Spotify de este PC y silenciarla",
    "services.read": "leer el estado de los servicios de Ampify",
    "ui.keyboard": "añadir atajos de teclado",
    "ui.topbar": "añadir un botón arriba",
    "ui.playbar": "añadir un botón en la barra de reproducción",
    "ui.sidebar": "añadir una entrada en la barra lateral",
    "ui.menu": "añadir entradas de menú",
    "ui.popup": "abrir ventanas emergentes",
    "ui.panel": "mostrar un panel a la derecha",
    "ui.page": "añadir una página",
    "ui.window": "abrir una ventana",
    "ui.tray": "añadir un icono junto al reloj",
    "ui.fullscreen": "cubrir la ventana con una vista a pantalla completa",
    "fs.output": "escribir archivos de texto en su carpeta de Ampify",
    "fs.open": "leer un archivo que elijas",
    "kit.manage": "instalar y quitar elementos con ampify",
    "clipboard.read": "leer lo que ha copiado",
    "clipboard.write": "copiar texto al portapapeles",
    network: "enviar solicitudes a {host}",
  },
  pt: {
    "player.read": "ver a faixa que está tocando",
    "player.control": "reproduzir, pausar e trocar de faixa",
    "audio.analyze": "analisar o som (tempo, volume)",
    "audio.gain": "deixar o som mais alto ou mais baixo",
    "audio.eq": "ajustar um equalizador",
    "audio.mix": "mixar cada música com a seguinte",
    "audio.sing": "tirar as vozes da música",
    storage: "guardar suas configurações",
    notifications: "mostrar notificações",
    "ipc.discord": "conversar com o Discord (status)",
    "midi.input": "ler um controlador MIDI",
    "airplay.control": "controlar um HomePod ou uma Apple TV da sua rede",
    "library.read": "ler a biblioteca",
    "library.write": "criar playlists e alterar as próprias",
    "spotify.control": "controlar o app do Spotify neste PC e silenciá-lo",
    "services.read": "ler o estado dos serviços do Ampify",
    "ui.keyboard": "adicionar atalhos de teclado",
    "ui.topbar": "adicionar um botão no alto",
    "ui.playbar": "adicionar um botão na barra de reprodução",
    "ui.sidebar": "adicionar uma entrada na barra lateral",
    "ui.menu": "adicionar itens de menu",
    "ui.popup": "abrir janelas pop-up",
    "ui.panel": "mostrar um painel à direita",
    "ui.page": "adicionar uma página",
    "ui.window": "abrir uma janela",
    "ui.tray": "adicionar um ícone perto do relógio",
    "ui.fullscreen": "cobrir a janela com uma visualização em tela cheia",
    "fs.output": "gravar arquivos de texto em sua pasta do Ampify",
    "fs.open": "ler um arquivo que você escolher",
    "kit.manage": "instalar e remover elementos pelo ampify",
    "clipboard.read": "ler o que você copiou",
    "clipboard.write": "copiar texto para a área de transferência",
    network: "enviar solicitações para {host}",
  },
  ru: {
    "player.read": "видеть, какой трек сейчас играет",
    "player.control": "запускать, ставить на паузу и переключать треки",
    "audio.analyze": "анализировать звук (темп, громкость)",
    "audio.gain": "делать звук громче или тише",
    "audio.eq": "настраивать эквалайзер",
    "audio.mix": "сводить песни одну с другой",
    "audio.sing": "убирать голоса из музыки",
    storage: "сохранять свои настройки",
    notifications: "показывать уведомления",
    "ipc.discord": "общаться с Discord (статус)",
    "midi.input": "считывать MIDI-контроллер",
    "airplay.control": "управлять HomePod или Apple TV в вашей сети",
    "library.read": "читать медиатеку",
    "library.write": "создавать плейлисты и изменять свои",
    "spotify.control": "управлять приложением Spotify на этом ПК и отключать его звук",
    "services.read": "читать состояние служб Ampify",
    "ui.keyboard": "добавлять сочетания клавиш",
    "ui.topbar": "добавлять кнопку вверху",
    "ui.playbar": "добавлять кнопку на панель воспроизведения",
    "ui.sidebar": "добавлять пункт в боковую панель",
    "ui.menu": "добавлять пункты меню",
    "ui.popup": "открывать всплывающие окна",
    "ui.panel": "показывать панель справа",
    "ui.page": "добавлять страницу",
    "ui.window": "открывать окно",
    "ui.tray": "добавлять значок рядом с часами",
    "ui.fullscreen": "закрывать окно полноэкранным представлением",
    "fs.output": "записывать текстовые файлы в свою папку Ampify",
    "fs.open": "читать выбранный вами файл",
    "kit.manage": "устанавливать и удалять элементы через ampify",
    "clipboard.read": "читать то, что вы скопировали",
    "clipboard.write": "копировать текст в буфер обмена",
    network: "отправлять запросы на {host}",
  },
  ja: {
    "player.read": "再生中の曲を見る",
    "player.control": "再生、一時停止、曲の切り替えをする",
    "audio.analyze": "音を解析する（テンポ、音量）",
    "audio.gain": "音を大きくしたり小さくしたりする",
    "audio.eq": "イコライザーを設定する",
    "audio.mix": "曲と曲をミックスしてつなぐ",
    "audio.sing": "音楽からボーカルを消す",
    storage: "自分の設定を保存する",
    notifications: "通知を表示する",
    "ipc.discord": "Discord と連携する（ステータス）",
    "midi.input": "MIDI コントローラーを読み取る",
    "airplay.control": "ネットワーク上の HomePod や Apple TV を操作する",
    "library.read": "ライブラリを読む",
    "library.write": "プレイリストを作成し、自分が作ったものを変更する",
    "spotify.control": "この PC の Spotify アプリを操作し、消音する",
    "services.read": "Ampify のサービスの状態を読む",
    "ui.keyboard": "キーボードショートカットを追加する",
    "ui.topbar": "上部にボタンを追加する",
    "ui.playbar": "再生バーにボタンを追加する",
    "ui.sidebar": "サイドバーに項目を追加する",
    "ui.menu": "メニュー項目を追加する",
    "ui.popup": "ポップアップウィンドウを開く",
    "ui.panel": "右側にパネルを表示する",
    "ui.page": "ページを追加する",
    "ui.window": "ウィンドウを開く",
    "ui.tray": "時計の近くにアイコンを追加する",
    "ui.fullscreen": "ウィンドウ全体をフルスクリーン表示でおおう",
    "fs.output": "自分の Ampify フォルダにテキストファイルを書き込む",
    "fs.open": "選んだファイルを読み込む",
    "kit.manage": "ampify を通じて要素をインストール・削除する",
    "clipboard.read": "コピーした内容を読み取る",
    "clipboard.write": "テキストをクリップボードにコピーする",
    network: "{host} にリクエストを送る",
  },
  zh: {
    "player.read": "查看正在播放的歌曲",
    "player.control": "播放、暂停和切换歌曲",
    "audio.analyze": "分析声音（节奏、音量）",
    "audio.gain": "调高或调低声音",
    "audio.eq": "设置均衡器",
    "audio.mix": "将歌曲混音衔接",
    "audio.sing": "去除音乐中的人声",
    storage: "保存自己的设置",
    notifications: "显示通知",
    "ipc.discord": "与 Discord 通信（状态）",
    "midi.input": "读取 MIDI 控制器",
    "airplay.control": "控制网络中的 HomePod 或 Apple TV",
    "library.read": "读取资料库",
    "library.write": "创建播放列表并修改自己创建的列表",
    "spotify.control": "控制这台电脑上的 Spotify 并将其静音",
    "services.read": "读取 Ampify 各项服务的状态",
    "ui.keyboard": "添加键盘快捷键",
    "ui.topbar": "在顶部添加按钮",
    "ui.playbar": "在播放栏中添加按钮",
    "ui.sidebar": "在侧边栏中添加条目",
    "ui.menu": "添加菜单项",
    "ui.popup": "打开弹出窗口",
    "ui.panel": "在右侧显示面板",
    "ui.page": "添加页面",
    "ui.window": "打开窗口",
    "ui.tray": "在时钟旁添加图标",
    "ui.fullscreen": "用全屏视图覆盖窗口",
    "fs.output": "在自己的 Ampify 文件夹中写入文本文件",
    "fs.open": "读取你选择的文件",
    "kit.manage": "通过 ampify 安装和移除内容",
    "clipboard.read": "读取你复制的内容",
    "clipboard.write": "将文本复制到剪贴板",
    network: "向 {host} 发送请求",
  },
  it: {
    "player.read": "vedere il brano in riproduzione",
    "player.control": "riprodurre, mettere in pausa e cambiare brano",
    "audio.analyze": "analizzare il suono (tempo, volume)",
    "audio.gain": "alzare o abbassare il volume del suono",
    "audio.eq": "impostare un equalizzatore",
    "audio.mix": "mixare ogni brano con il successivo",
    "audio.sing": "togliere le voci dalla musica",
    storage: "conservare le proprie impostazioni",
    notifications: "mostrare notifiche",
    "ipc.discord": "parlare con Discord (stato)",
    "midi.input": "leggere un controller MIDI",
    "airplay.control": "controllare un HomePod o una Apple TV della tua rete",
    "library.read": "leggere la libreria",
    "library.write": "creare playlist e modificare le proprie",
    "spotify.control": "controllare l'app Spotify di questo PC e silenziarla",
    "services.read": "leggere lo stato dei servizi di Ampify",
    "ui.keyboard": "aggiungere scorciatoie da tastiera",
    "ui.topbar": "aggiungere un pulsante in alto",
    "ui.playbar": "aggiungere un pulsante nella barra di riproduzione",
    "ui.sidebar": "aggiungere una voce nella barra laterale",
    "ui.menu": "aggiungere voci di menu",
    "ui.popup": "aprire finestre popup",
    "ui.panel": "mostrare un pannello a destra",
    "ui.page": "aggiungere una pagina",
    "ui.window": "aprire una finestra",
    "ui.tray": "aggiungere un'icona vicino all'orologio",
    "ui.fullscreen": "coprire la finestra con una vista a schermo intero",
    "fs.output": "scrivere file di testo nella propria cartella Ampify",
    "fs.open": "leggere un file scelto da te",
    "kit.manage": "installare e rimuovere elementi tramite ampify",
    "clipboard.read": "leggere ciò che hai copiato",
    "clipboard.write": "copiare testo negli appunti",
    network: "inviare richieste a {host}",
  },
  ko: {
    "player.read": "재생 중인 곡 보기",
    "player.control": "재생, 일시 정지, 곡 전환하기",
    "audio.analyze": "소리 분석하기 (템포, 음량)",
    "audio.gain": "소리를 크게 또는 작게 하기",
    "audio.eq": "이퀄라이저 설정하기",
    "audio.mix": "노래를 다음 노래와 믹스하기",
    "audio.sing": "음악에서 보컬 제거하기",
    storage: "자체 설정 저장하기",
    notifications: "알림 표시하기",
    "ipc.discord": "Discord와 통신하기 (상태)",
    "midi.input": "MIDI 컨트롤러 읽기",
    "airplay.control": "네트워크의 HomePod나 Apple TV 제어",
    "library.read": "라이브러리 읽기",
    "library.write": "플레이리스트를 만들고 자신이 만든 것 수정하기",
    "spotify.control": "이 PC의 Spotify 앱을 제어하고 음소거하기",
    "services.read": "Ampify 서비스의 상태 읽기",
    "ui.keyboard": "키보드 단축키 추가하기",
    "ui.topbar": "위쪽에 버튼 추가하기",
    "ui.playbar": "재생 막대에 버튼 추가하기",
    "ui.sidebar": "사이드바에 항목 추가하기",
    "ui.menu": "메뉴 항목 추가하기",
    "ui.popup": "팝업 창 열기",
    "ui.panel": "오른쪽에 패널 표시하기",
    "ui.page": "페이지 추가하기",
    "ui.window": "창 열기",
    "ui.tray": "시계 옆에 아이콘 추가하기",
    "ui.fullscreen": "창을 전체 화면 보기로 덮기",
    "fs.output": "자체 Ampify 폴더에 텍스트 파일 쓰기",
    "fs.open": "선택한 파일 읽기",
    "kit.manage": "ampify로 항목 설치 및 제거하기",
    "clipboard.read": "복사한 내용 읽기",
    "clipboard.write": "클립보드에 텍스트 복사하기",
    network: "{host}에 요청 보내기",
  },
};
const permissionTexts = PERMISSIONS[Ampify.i18n.language] || PERMISSIONS.en;
const fill = (pattern, values) => pattern.replace(/\{(\w+)\}/g, (all, name) => (name in values ? values[name] : all));

const describePermission = (permission) =>
  permission.startsWith("network:")
    ? fill(permissionTexts.network, { host: permission.slice(8) })
    : permissionTexts[permission] || PERMISSIONS.en[permission] || permission;

const TABS = ["discover", "theme", "snippet", "extension", "app", "installed", "developer"];
const KIND_ORDER = ["theme", "snippet", "extension", "app"];
// The kit's icon of each kind (Ampify.icons), for an element without a preview picture.
const KIND_ICONS = { theme: "drop", extension: "puzzle", app: "apps", snippet: "code" };
const PAGE_SIZE = 24;         // the kernel draws 400 elements at most on a page, and a card is fifteen at most
const PICTURE_RATIO = 16 / 9;  // as the previews of the catalog
const SHOWCASE_RATIO = 2.4;   // the picture at the top of a detail page: the actions under it stay in sight
const TILE_SIZE = 160;        // the icon tile of a detail page without a picture
const DETAIL_WIDTH = 1000;    // as wide as Apple's settings rows: a wider page leaves the eye far from the buttons
const FAINT = "#14808080";    // a grey that reads on a light page and on a dark one
const CLEAR = "#00000000";
const SETTINGS_GLYPH = "\uE713";  // Settings, in Segoe Fluent Icons
const REFRESH_GLYPH = "\uE72C";   // Refresh
const DOWNLOAD_ICON = Ampify.icons.get("download");
const STATUS_HEIGHT = 34;     // two caption lines

// The last useful line of ampify's output, for the status line.
const lastLine = (text) => String(text || "").trim().split(/\r?\n/).filter(Boolean).pop() || "";

// True when version a is above version b: "0.10.0" is above "0.9.1".
function newer(a, b) {
  const left = String(a).split(".").map(Number);
  const right = String(b).split(".").map(Number);
  for (let i = 0; i < Math.max(left.length, right.length); i++) {
    if ((left[i] || 0) !== (right[i] || 0)) return (left[i] || 0) > (right[i] || 0);
  }
  return false;
}

// The catalog entry and the installed copy of one element, as one card. The installed picture comes first: it is local.
function merge(entry, installed) {
  const source = entry || installed;
  // A copy that cannot load has no version to compare: its card says why, not that an update waits.
  const update = Boolean(entry && installed && installed.valid && newer(entry.version, installed.version));
  // The translation for Windows' language, from the catalog or else the installed copy (a catalog published before the
  // element was translated has none), else the English name and description.
  const translationOf = (copy) => (copy && copy.translations && copy.translations[Ampify.i18n.language]) || null;
  const translated = translationOf(entry) || translationOf(installed) || {};
  return {
    key: source.kind + ":" + source.id,
    id: source.id,
    kind: source.kind,
    name: translated.name || source.name || source.id,
    // The catalog's own name: an install that brings a translation does not move the card.
    sortName: source.name || source.id,
    author: source.author || "",
    version: (installed || entry).version || "",
    description: translated.description || source.description || "",
    tags: source.tags || [],
    // The permissions of the copy a click acts on: the installed one, or the catalog's for an install or an update.
    permissions: (installed && !update ? installed : entry).permissions || [],
    preview: (installed && installed.preview) || (entry && entry.preview) || "",
    // stats.json of the catalog; nothing when it has none.
    downloads: (entry && entry.downloads) || 0,
    added: (entry && entry.added) || "",
    updated: (entry && entry.updated) || "",
    entry,
    installed,
    update,
  };
}

// The groups of the Snippets and Extensions tabs, in order: where an element shows, or what it is for. One that is not
// written here goes by the first of its tags that names a group. LOOKS, or the "look" tag: the extensions that only
// change what is shown, listed with the snippets. The site has the same two lists (docs/assets/site.js).
const SHELVES = {
  player: ["fullscreen-background", "mini-player", "minimal-fullscreen", "minimal-mini-player", "now-playing"],
  playbar: ["display-equalizer", "hi-res-badge", "hover-time", "progress-line", "volume-percentage"],
  artwork: ["album-colors", "animated-cover", "artwork-beat", "artwork-filters", "large-album-artwork", "spinning-artwork"],
  lyrics: ["lyrics-style", "sing", "song-panel"],
  window: ["artist-backdrop", "declutter", "round-corners", "sidebar-style"],
  sound: ["ab-loop", "airplay-remote", "automix", "keyboard-skip", "playback-guard", "playback-speed", "sleep-timer"],
  queue: ["explicit-filter", "queue-flow", "skip-list"],
  sharing: ["bookmarks", "copy-link", "discord-presence", "scrobbler", "spotify-follow"],
  developer: [],
  other: [],
};
const LOOKS = ["animated-cover", "hi-res-badge", "hover-time", "volume-percentage"];
const SHELF_NAMES = Object.keys(SHELVES);
const shelfOf = (item) => SHELF_NAMES.find((name) => SHELVES[name].includes(item.id))
  || item.tags.find((tag) => SHELF_NAMES.includes(tag)) || "other";

// The elements that come first in Discover while few downloads are counted. The three first ones that are not on yet
// make the pictures at its top.
const FIRST = ["fullscreen-background", "artist-backdrop", "automix", "song-panel", "sing", "playlist-import", "animated-cover",
               "mini-player", "album-colors", "artwork-filters", "queue-flow", "discord-presence", "artwork-beat", "minimal-fullscreen",
               "glass", "cinema", "cosy", "greenroom", "palettes", "sleep-timer", "copy-link", "scrobbler"];
const TOP_PICTURES = 3;
const rankOf = (item) => (FIRST.includes(item.id) ? FIRST.indexOf(item.id) : FIRST.length);
const byRank = (items) => items.slice().sort((a, b) => rankOf(a) - rankOf(b));

// "2026-12-29" as a time, at the start of that day on this PC.
const dayOf = (text) => {
  const [year, month, day] = text.split("-").map(Number);
  return new Date(year, month - 1, day).getTime();
};
const DAY_MS = 24 * 60 * 60 * 1000;
// 1 for today, down to 0 once `days` have passed or without a date.
const freshness = (day, days) => (day ? Math.min(1, Math.max(0, 1 - (Date.now() - dayOf(day)) / (days * DAY_MS))) : 0);
const NEW_DAYS = 30;
const UPDATED_DAYS = 7;
const lastChange = (item) => (item.updated > item.added ? item.updated : "");

// The tab an element belongs to, by what it does. Its card and Ampify's commands keep saying its kind.
const tabOf = (item) =>
  (item.kind === "extension" && (LOOKS.includes(item.id) || item.tags.includes("look")) ? "snippet" : item.kind);

// A theme that only brings colours, by its "colors" tag: the card says so, as Spicetify's colour schemes.
const kindLabel = (item) =>
  t(item.kind === "theme" && item.tags.includes("colors") ? "kind.palette" : "kind." + item.kind);

// Every element once: the catalog, then what is installed without being in it (a local or development copy).
function itemsOf(state) {
  const installed = state.installed.filter((item) => !(item.kind === "app" && item.id === "marketplace"));
  const keyOf = (item) => item.kind + ":" + item.id;
  const copies = new Map(installed.map((item) => [keyOf(item), item]));
  // The catalog's elements that came since an earlier reading and were not opened yet (ampify market --json). What is
  // installed is known already.
  const fresh = new Set(state.new || []);
  const items = state.catalog.map((entry) => {
    const copy = copies.get(keyOf(entry));
    const item = merge(entry, copy);
    return { ...item, fresh: !copy && fresh.has(entry.id), renewed: !copy && freshness(lastChange(item), UPDATED_DAYS) > 0 };
  });
  const listed = new Set(state.catalog.map(keyOf));
  installed.filter((item) => !listed.has(keyOf(item))).forEach((item) => items.push(merge(null, item)));
  return items.sort((a, b) => a.sortName.localeCompare(b.sortName));
}

// The examples for people who make extensions, by their "developer" tag: they have a tab of their own.
const forDevelopers = (item) => item.tags.includes("developer");

// What a tab lists: everything installed, the examples, or the elements of one kind that are not examples.
function itemsInTab(items, tab) {
  if (tab === "installed") {
    return items.filter((item) => item.installed)
      .sort((a, b) => KIND_ORDER.indexOf(tabOf(a)) - KIND_ORDER.indexOf(tabOf(b)) || a.name.localeCompare(b.name));
  }
  if (tab === "developer") return items.filter(forDevelopers);
  return items.filter((item) => tabOf(item) === tab && !forDevelopers(item));
}

// The items of a tab under their titles: what is installed by kind, snippets and extensions by shelf, the rest as one.
function groupsOf(items, tab) {
  const [names, nameOf, prefix] = tab === "installed" ? [KIND_ORDER, tabOf, "tab."]
    : tab === "snippet" || tab === "extension" ? [SHELF_NAMES, shelfOf, "shelf."] : [[""], () => "", ""];
  return names.map((name) => ({ name, title: name && t(prefix + name), items: items.filter((item) => nameOf(item) === name) }))
    .filter((group) => group.items.length);
}

// The groups page by page. One starts on the next page rather than being cut, unless no page can hold it.
function pagesOf(groups) {
  const pages = [];
  let room = 0;
  groups.forEach((group) => {
    for (let rest = group.items; rest.length;) {
      if (!room || (rest.length > room && group.items.length <= PAGE_SIZE)) {
        pages.push([]);
        room = PAGE_SIZE;
      }
      const items = rest.slice(0, room);
      pages[pages.length - 1].push({ ...group, items });
      room -= items.length;
      rest = rest.slice(items.length);
    }
  });
  return pages;
}

// How high an element comes in Discover: how popular it is, from 0 to 1, plus up to 0.45 when it is new and 0.25 when it
// was updated lately. Popular is the FIRST list (1 down to 0.5, and 0 off it) while nothing is counted; downloads, on a
// log scale, take over as the catalog's total grows (half each at TRUSTED_TOTAL). So without stats.json: FIRST, new, updated.
const TRUSTED_TOTAL = 500;
function scoresOf(items) {
  const total = items.reduce((sum, item) => sum + item.downloads, 0);
  const most = Math.max(1, ...items.map((item) => item.downloads));
  const trust = total / (total + TRUSTED_TOTAL);
  return new Map(items.map((item) => {
    const listed = FIRST.includes(item.id) ? 1 - rankOf(item) / (2 * FIRST.length) : 0;
    const popular = trust * (Math.log1p(item.downloads) / Math.log1p(most)) + (1 - trust) * listed;
    const recent = Math.max(0.45 * (item.fresh ? 1 : freshness(item.added, NEW_DAYS)),
                            0.25 * (item.update ? 1 : freshness(lastChange(item), UPDATED_DAYS)));
    return [item.key, popular + recent];
  }));
}

// Worked out once for each start of Apple Music, again when the catalog has other elements: a card must not move
// because its page was opened or its update installed.
let discoverScores = new Map();
const THEME_EVERY = 3;  // one theme for two other elements, as long as there are both: no page is all of one sort
function discoverItems(items) {
  const shown = items.filter((item) => !forDevelopers(item));
  if (shown.some((item) => !discoverScores.has(item.key))) discoverScores = scoresOf(shown);
  const byScore = shown.slice().sort((a, b) => discoverScores.get(b.key) - discoverScores.get(a.key));
  const themes = byScore.filter((item) => item.kind === "theme");
  const others = byScore.filter((item) => item.kind !== "theme");
  return byScore.map((_, index) => ((index % THEME_EVERY === THEME_EVERY - 1 && themes.length) || !others.length ? themes : others).shift());
}

// Chosen once for each start of Apple Music: a picture must not leave when its element is turned on. Chosen again while
// some are missing, the catalog not being read yet.
let topKeys = [];
function topOf(items) {
  if (topKeys.length < TOP_PICTURES) {
    const pictured = byRank(items.filter((item) => item.preview && item.kind !== "theme" && FIRST.includes(item.id)));
    const isOn = (item) => Boolean(item.installed && item.installed.enabled);
    topKeys = [...pictured.filter((item) => !isOn(item)), ...pictured.filter(isOn)].slice(0, TOP_PICTURES).map((item) => item.key);
  }
  return topKeys.map((key) => items.find((item) => item.key === key)).filter(Boolean);
}

// Without accents nor case: "theme" finds "Thème". The catalog's English name and description are searched too.
const plain = (text) => String(text || "").normalize("NFD").replace(/\p{M}/gu, "").toLowerCase();
const matches = (item, search) => {
  const wanted = plain(search).trim();
  const source = item.entry || item.installed;
  return !wanted || [item.name, item.sortName, item.id, item.description, source.description, item.author, item.tags.join(" ")]
    .some((field) => plain(field).includes(wanted));
};

// What a card says under the name: the start of the description, up to where it reads as a whole.
const LINE_LENGTH = 78;
const LINE_LEAST = 22;
function lineOf(description) {
  const sentence = description.split(/(?<=[.!?])\s|(?<=[。！？])/)[0].replace(/[.。]$/, "");
  if (sentence.length <= LINE_LENGTH) return sentence;
  const cuts = (pattern) => [...sentence.matchAll(pattern)].map((match) => match.index)
    .filter((index) => index >= LINE_LEAST && index <= LINE_LENGTH);
  const strong = cuts(/\s?[:;：；]/g);
  const weak = cuts(/,\s|，|、/g);
  const end = strong.length ? strong[0] : weak[weak.length - 1];
  return end ? sentence.slice(0, end) : textPieces(sentence)[0];
}

// What a detail page says about the element. Empty when it is not installed.
function stateOf(item, activeTheme) {
  if (!item.installed) return "";
  if (!item.installed.valid) return t("state.broken");
  const update = item.update ? t("state.update", { version: item.entry.version }) : "";
  if (item.kind === "theme" && item.id !== activeTheme) return update || t("state.installed");
  const now = t(item.kind === "theme" ? "state.inUse" : item.installed.enabled ? "state.on" : "state.off");
  return update ? now + " · " + update : now;
}

// The permissions the catalog's version adds to the installed copy.
function addedPermissions(item) {
  if (!item.update) return [];
  const had = new Set(item.installed.permissions || []);
  return item.permissions.filter((permission) => !had.has(permission));
}

// The permissions the main action of an installed element grants: all of them when it turns the element on, the
// added ones when it updates an element that is on.
function permissionsToGrant(item, activeTheme) {
  const on = item.kind === "theme" ? item.id === activeTheme : item.installed.enabled;
  if (item.update) return on ? addedPermissions(item) : [];
  return on || granted.has(grantOf(item)) ? [] : item.permissions;
}

// What has been on since Apple Music started, with its version: turning it back on grants nothing new.
const granted = new Set();
const grantOf = (item) => item.kind + ":" + item.id + "@" + item.version;


// The scheme a menu shows: the one on screen, which ampify works out as the kernel does ("auto" follows Windows,
// theme.schedule the clock), else the stored one when the theme has it, else its default.
function shownScheme(theme, scheme) {
  const schemes = theme.installed.schemes || [];
  if (schemes.includes(scheme)) return scheme;
  return schemes.includes(theme.installed.defaultScheme) ? theme.installed.defaultScheme : schemes[0];
}

// The element's picture, or without one a tile with the icon of its kind. Either opens its page.
function Picture({ item, onClick }) {
  const label = t("preview", { name: item.name });
  if (item.preview) return h("image", { src: item.preview, label, fit: "cover", ratio: PICTURE_RATIO, cornerRadius: 8, onClick });
  return h(Card, { ratio: PICTURE_RATIO, cornerRadius: 8, padding: 0, background: FAINT, tooltip: item.name, onClick },
    h("icon", { icon: Ampify.icons.get(KIND_ICONS[item.kind]), size: 40, align: "center", valign: "center" }));
}

// The main action of an element, from its state: install (which also puts it on), update, use a theme, or turn it on
// and off. On a card (`open`), an action that grants permissions opens the detail view instead, where they are all
// written; its label ends with an ellipsis, as a Windows button that asks more before acting. A card shows what is on
// as a switch, and keeps the colour of the accent for an update.
function MainAction({ item, activeTheme, busy, act, open }) {
  const toGrant = item.installed ? permissionsToGrant(item, activeTheme) : item.permissions;
  const ask = Boolean(open) && toGrant.length > 0;
  const action = (label, onClick, strong = !open) =>
    h(strong ? ButtonPrimary : Button, { label: ask ? label + "…" : label, disabled: busy, onClick: ask ? open : onClick });
  if (!item.installed) return action(t("action.install"), () => act.install(item));
  if (item.update) return action(t("action.update"), () => act.update(item), true);
  if (!item.installed.valid) return open ? h(Button, { label: t("action.details"), onClick: open }) : null;
  if (item.kind === "theme") {
    if (item.id !== activeTheme) return action(t("action.use"), () => act.use(item));
    return open ? h(Text, { weight: 600, color: "accent", wrap: false }, t("state.inUse"))
      : h(Button, { label: t("action.turnOff"), disabled: busy, onClick: act.clearTheme });
  }
  const on = item.installed.enabled;
  if (open && !ask) {
    return h(Toggle, { tooltip: item.name, checked: on, disabled: busy, onChange: (next) => act.toggle(item, next) });
  }
  return on ? h(Button, { label: t("action.turnOff"), disabled: busy, onClick: () => act.toggle(item, false) })
    : action(t("action.turnOn"), () => act.toggle(item, true));
}

// A mark on the picture of an element that is not installed: new in the catalog until its page is opened, or updated.
function Mark({ text }) {
  return h("stack", { inert: true, align: "start", valign: "start", padding: 8 },
    h("stack", { background: "#C7000000", cornerRadius: 5, padding: "2,7,3,7" },
      h(Text, { size: 11, weight: 600, color: "#FFFFFF" }, text)));
}

// 1234 as "1.2K", "1,2 k" or "1234", cut rather than rounded: never more than what was counted.
const COUNT_UNITS = {
  en: [[1e6, "M"], [1e3, "K"]], fr: [[1e6, "\u00A0M"], [1e3, "\u00A0k"]], de: [[1e6, "\u00A0Mio."], [1e3, "\u00A0Tsd."]],
  es: [[1e6, "\u00A0M"], [1e3, "\u00A0mil"]], pt: [[1e6, "\u00A0mi"], [1e3, "\u00A0mil"]],
  ru: [[1e6, "\u00A0млн"], [1e3, "\u00A0тыс."]], it: [[1e6, "\u00A0Mln"], [1e3, "\u00A0mila"]],
  ja: [[1e4, "万"]], zh: [[1e4, "万"]], ko: [[1e4, "만"], [1e3, "천"]],
};
function shortCount(count) {
  const [size, unit] = (COUNT_UNITS[Ampify.i18n.language] || COUNT_UNITS.en).find(([least]) => count >= least) || [1, ""];
  const value = count / size;
  return Ampify.i18n.number(value < 10 ? Math.floor(value * 10) / 10 : Math.floor(value)) + unit;
}
// An arrow and the count: the words are for a screen reader.
function Downloads({ item, color, size = 12 }) {
  const count = shortCount(item.downloads);
  const label = item.downloads === 1 ? t("downloads.one") : t("downloads.many", { count });
  return h("row", { gap: 4, align: "start", valign: "end" },
    h("icon", { icon: DOWNLOAD_ICON, size: size + 1, color, opacity: color ? 1 : 0.7, label, valign: "center" }),
    h(Text, { variant: "caption", size, color, wrap: false, valign: "center" }, count));
}

// A card: picture, name with how often it was downloaded, one thing it does, and its action. The rest is on its page, a
// click away. What is installed also has the gear of its settings on the Installed tab (`gear`).
function ItemCard({ item, activeTheme, busy, act, open, gear }) {
  const line = item.installed && !item.installed.valid ? t("state.broken") : lineOf(item.description);
  const mark = item.fresh ? t("badge.new") : item.renewed ? t("badge.updated") : "";
  const name = h(Text, { weight: 600, maxLines: 1, grow: true, valign: "center", onClick: open }, item.name);
  return h("stack", { gap: 6, valign: "start" },
    mark ? h("layer", null, h(Picture, { item, onClick: open }), h(Mark, { text: mark })) : h(Picture, { item, onClick: open }),
    h("row", { gap: 8, height: 38 },
      item.downloads ? h("stack", { gap: 0, grow: true, valign: "center" }, name, h(Downloads, { item })) : name,
      gear && (item.installed.settings || []).length
        ? h(ButtonTertiary, { icon: SETTINGS_GLYPH, tooltip: t("action.settingsOf", { name: item.name }), onClick: () => openItem(item, "", true) })
        : null,
      h(MainAction, { item, activeTheme, busy, act, open })),
    h(Text, { variant: "caption", maxLines: 2 }, line));
}

// One of the pictures at the top of Discover, its name written on it.
function TopPicture({ item, large, open }) {
  return h("layer", { span: large ? 2 : 1, background: FAINT, cornerRadius: 10 },
    h("image", { src: item.preview, label: t("preview", { name: item.name }), fit: "cover", cornerRadius: 10,
                 ratio: large ? undefined : PICTURE_RATIO, onClick: open }),
    h("stack", { inert: true, valign: "end", gap: 0, cornerRadius: 10, padding: large ? "140,22,18,22" : "80,16,13,16",
                 background: "linear-gradient(#00000000, #EB000000)" },
      h(Text, { size: large ? 28 : 17, weight: 700, color: "#FFFFFF", maxLines: 1 }, item.name),
      h("row", { gap: 16 },
        h(Text, { size: large ? 14 : 12, color: "#D9FFFFFF", maxLines: large ? 2 : 1, grow: true }, lineOf(item.description)),
        item.downloads ? h(Downloads, { item, color: "#D9FFFFFF", size: large ? 14 : 12 }) : null)));
}

// The status line keeps its height, written or not, and never grows past two lines: a line that came and went would
// move what is under the pointer, and a second click at the same place would miss. While something is being tried, it
// says so, with what ends it. Only the first piece of a long text (many updates, their errors) is drawn: the kernel
// refuses the whole page over one text too long, and two lines show no more.
function StatusLine({ text, trial, busy, act }) {
  const line = text || (trial ? t("trial.on", { name: triedNames(trial) }) : " ");
  return h("row", { height: STATUS_HEIGHT, gap: 8 },
    h(Text, { variant: "caption", maxLines: 2, grow: true }, textPieces(line)[0]),
    trial ? h(TrialActions, { busy, act }) : null);
}

const TrialActions = ({ busy, act }) => h("row", { gap: 8 },
  h(Button, { label: t("action.undo"), disabled: busy, onClick: act.undo }),
  h(ButtonPrimary, { label: t("action.keep"), disabled: busy, onClick: act.keep }));

// Titles and grids of cards in one stack: a stack for each group would pass the kernel's 8 levels.
function Shelves({ groups, renderCard }) {
  const lines = groups.flatMap(({ name, title, items }, index) => {
    const wide = items.every((item) => item.kind === "theme");
    return [
      title ? h("row", { key: "title-" + name, gap: 12, padding: index ? "18,0,0,0" : 0 },
        h(Text, { variant: "subtitle", grow: true }, title)) : null,
      h("grid", { key: "grid-" + name, columns: wide ? 3 : 4, minColumn: wide ? 280 : 220, gap: 16 }, items.map(renderCard)),
    ];
  });
  return h("stack", { gap: 12 }, lines.filter(Boolean));
}

// The element's picture at full width, or without one a square tile with the icon of its kind.
function Showcase({ item }) {
  if (item.preview) {
    return h("image", { src: item.preview, label: t("preview", { name: item.name }), fit: "cover", ratio: SHOWCASE_RATIO,
                        cornerRadius: 10 });
  }
  return h("stack", { width: TILE_SIZE, height: TILE_SIZE, cornerRadius: 12, background: FAINT, valign: "start" },
    h("icon", { icon: Ampify.icons.get(KIND_ICONS[item.kind]), size: 64, label: kindLabel(item), align: "center",
                valign: "center", grow: true }));
}

// One line of the "About" card: what it is on the left, its value on the right.
const Fact = ({ label, value }) =>
  h("row", { gap: 12 },
    h(Text, { variant: "caption", wrap: false, valign: "center" }, label),
    h(Text, { grow: true, align: "right", valign: "center" }, value));

// The kernel takes 500 bytes of UTF-8 at most in one text: a longer one is drawn as several, cut at a space when the
// piece has one.
const TEXT_MAX_BYTES = 500;
const utf8Length = (char) => {
  const code = char.codePointAt(0);
  return code < 0x80 ? 1 : code < 0x800 ? 2 : code < 0x10000 ? 3 : 4;
};

function textPieces(text) {
  const pieces = [];
  let piece = "";
  let size = 0;
  for (const char of text) {
    const bytes = utf8Length(char);
    // A cut at a space may leave a rest still too long for this character: cut again, at worst where it stands.
    while (size + bytes > TEXT_MAX_BYTES) {
      const space = piece.lastIndexOf(" ");
      pieces.push(space > 0 ? piece.slice(0, space) : piece);
      piece = space > 0 ? piece.slice(space + 1) : "";
      size = Array.from(piece).reduce((total, rest) => total + utf8Length(rest), 0);
    }
    piece += char;
    size += bytes;
  }
  pieces.push(piece);
  return pieces;
}

// One text, or a column of them when it is too long for one.
function LongText({ props, text }) {
  const pieces = textPieces(text);
  if (pieces.length === 1) return h(Text, props, text);
  return h("stack", null, pieces.map((piece, index) => h(Text, { ...props, key: "p" + index }, piece)));
}

// The README of an element, as `ampify market readme` gives it: read once per version ("" when it has none), the
// reading itself kept while it runs so two pages opened in a row share it. A failed reading is not kept: the next
// page tries again.
const readmes = new Map();

function readReadme(item, key) {
  if (!readmes.has(key)) {
    const reading = Ampify.kit.run(["market", "readme", item.id])
      .then((result) => (result.code === 0 ? result.out : null), () => null)
      .then((text) => {
        if (text === null) readmes.delete(key);
        else readmes.set(key, text);
        return text || "";
      });
    readmes.set(key, reading);
  }
  return Promise.resolve(readmes.get(key));
}

// The README to show: null while it is read.
function useReadme(item) {
  // ampify reads the installed copy's, or the catalog's when an update waits: both versions name the one shown.
  const key = [item.key, item.entry && item.entry.version, item.installed && item.installed.version].join("@");
  const known = readmes.get(key);
  const [text, setText] = useState(typeof known === "string" ? known : null);
  useEffect(() => {
    if (text === null) readReadme(item, key).then(setText);
  }, []);
  return text;
}

// The kernel draws 400 elements at most on a page: a README stops at this many, leaving room for the page around it.
const README_MAX_NODES = 150;
const RULE_LINE = /^\s*([-*_])(\s*\1){2,}\s*$/;  // ---, *** or ___: a horizontal rule

// Markdown to blocks the kit can draw: headings, paragraphs, list items, code. Pictures and HTML are left out (the
// preview is the picture); a table row reads as its cells side by side.
function readmeBlocks(markdown) {
  const blocks = [];
  let paragraph = [];
  let code = null;
  const flush = () => {
    if (paragraph.length) blocks.push({ kind: "paragraph", text: paragraph.join(" ") });
    paragraph = [];
  };
  for (const line of markdown.split("\n")) {
    const fence = /^\s*(```|~~~)/.test(line);
    if (code) {
      if (fence) blocks.push({ kind: "code", text: code.join("\n") });
      code = fence ? null : code.concat(line);
      continue;
    }
    const heading = /^(#{1,6})\s+(.*?)[\s#]*$/.exec(line);
    const item = /^\s*([-*+]|\d+[.)])\s+(.*)$/.exec(line);
    const last = blocks[blocks.length - 1];
    if (fence || heading || item || !line.trim() || RULE_LINE.test(line)) flush();
    if (fence) code = [];
    else if (heading) blocks.push({ kind: "heading", level: heading[1].length, text: heading[2] });
    else if (item) blocks.push({ kind: "item", mark: /\d/.test(item[1]) ? item[1].replace(")", ".") : "•", text: item[2] });
    else if (/^\s{2,}\S/.test(line) && !paragraph.length && last && last.kind === "item") last.text += " " + line.trim();
    else if (/^\s*\|.*\|\s*$/.test(line)) {
      flush();
      if (!/^[\s|:-]+$/.test(line)) blocks.push({ kind: "paragraph", text: line.trim().slice(1, -1).split("|").map((cell) => cell.trim()).join("  ·  ") });
    } else if (line.trim() && !RULE_LINE.test(line)) paragraph.push(line.replace(/^\s*>\s?/, "").trim());
  }
  if (code) blocks.push({ kind: "code", text: code.join("\n") });
  flush();
  return blocks;
}

// The words of a line without its marks: a link keeps its text, bold and code their words, a picture or a tag goes.
const plainInline = (text) => text
  .replace(/!\[[^\]]*\]\([^)]*\)/g, "")
  .replace(/\[([^\]]*)\]\([^)]*\)/g, "$1")
  .replace(/<[^>]+>/g, "")
  .replace(/(\*\*|__)(.+?)\1/g, "$2")
  .replace(/\*(\S(?:[^*]*\S)?)\*/g, "$1")
  .replace(/`([^`]+)`/g, "$1")
  .trim();

// The words a block shows: code as written, the rest without its marks, a list item after its bullet or number.
function shownText(block) {
  if (block.kind === "code") return block.text;
  const text = plainInline(block.text);
  return block.kind === "item" && text ? block.mark + " " + text : text;
}

// The elements a block costs the kernel: one per piece of text, one more for the column of a long one and for the
// background of code.
function nodesOf(block) {
  const text = shownText(block);
  if (!text && block.kind !== "code") return 0;
  const pieces = textPieces(text).length;
  return pieces + (pieces > 1 ? 1 : 0) + (block.kind === "code" ? 1 : 0);
}

function ReadmeBlock({ block }) {
  const text = shownText(block);
  if (block.kind === "code") {
    return h("stack", { background: FAINT, cornerRadius: 6, padding: 12 }, h(LongText, { text }));
  }
  if (!text) return null;
  if (block.kind === "heading") {
    return h(LongText, { props: { variant: block.level <= 2 ? "subtitle" : undefined, weight: 600 }, text });
  }
  if (block.kind === "item") return h(LongText, { text });
  return h(LongText, { props: { weight: /^\s*(\*\*|__).*\1\s*$/.test(block.text) ? 600 : undefined }, text });
}

// The README below the facts, as Spicetify's Marketplace shows it; nothing at all for an element without one. It
// stops where the kernel's 400 elements would be reached with the page around it.
function Readme({ item }) {
  const text = useReadme(item);
  if (text === null) return h(Text, { variant: "caption" }, t("detail.readmeLoading"));
  const blocks = readmeBlocks(text);
  if (!blocks.length) return null;
  const shown = [];
  let budget = README_MAX_NODES;
  for (const block of blocks) {
    budget -= nodesOf(block);
    if (budget < 0) break;
    shown.push(block);
  }
  return h(Card, { padding: 24 }, h("stack", { gap: 12 },
    shown.map((block, index) => h(ReadmeBlock, { key: "b" + index, block })),
    shown.length < blocks.length ? h(Text, { key: "more", variant: "caption" }, "…") : null));
}

// A setting's label and option texts in Windows' language, from the element's translations, else the manifest's.
function settingTexts(item) {
  const copy = item.installed || {};
  const translated = (copy.translations && copy.translations[Ampify.i18n.language]) || {};
  return {
    label: (setting) => (translated.settings && translated.settings[setting.key]) || setting.label,
    option: (value) => (translated.options && translated.options[value]) || value,
    description: (setting) => (translated.settingDescriptions && translated.settingDescriptions[setting.key])
      || setting.description || "",
    group: (name) => (translated.groups && translated.groups[name]) || name,
  };
}

// The settings under their headings, as Ampify's settings page shows them: those without a group first, then each
// group in the order its first setting is declared (settings_panel::GroupSettings).
function settingGroups(settings) {
  const groups = [{ name: "", settings: [] }];
  for (const setting of settings) {
    const name = setting.group || "";
    let group = groups.find((each) => each.name === name);
    if (!group) groups.push(group = { name, settings: [] });
    group.settings.push(setting);
  }
  return groups.filter((group) => group.settings.length);
}

const SETTING_DELAY_MS = 600;  // a slider or a field is written once the hand stops, not at every step
const pendingSettings = new Map();
const settingKey = (item, setting) => item.key + ":" + setting.key;

function changeLater(key, change) {
  clearTimeout(pendingSettings.get(key));
  pendingSettings.set(key, setTimeout(() => {
    pendingSettings.delete(key);
    change();
  }, SETTING_DELAY_MS));
}

// The other setting of the element that already has the keys typed in this one: two shortcuts cannot share them.
function sameKeys(item, setting, value) {
  const keys = setting.type === "shortcut" && value.trim() ? Ampify.keyboard.normalize(value) : null;
  if (keys === null) return undefined;
  return item.installed.settings.find((other) => other.type === "shortcut" && other.key !== setting.key && String(other.value) === keys);
}

// One declared setting as the control of its type: a switch, a menu, a slider when a number has both bounds, else a
// field. The control shows the new value at once; ampify writes it, then the state is read again.
function controlOf({ item, setting, label, texts, value, setValue, act }) {
  const later = (next) => {
    setValue(String(next));
    changeLater(settingKey(item, setting), () => act.setting(item, setting, label, String(next)));
  };
  if (setting.type === "toggle") {
    return h(Toggle, { label, checked: value === "true",
                       onChange: (on) => { setValue(String(on)); act.setting(item, setting, label, String(on)); } });
  }
  if (setting.type === "choice") {
    return h(Dropdown, { label, value, options: setting.options.map((option) => ({ value: option, label: texts.option(option) })),
                         onChange: (next) => { setValue(next); act.setting(item, setting, label, next); } });
  }
  if (setting.type === "number" && setting.min !== undefined && setting.max !== undefined) {
    const step = Number.isInteger(setting.min) && Number.isInteger(setting.max) && setting.max - setting.min > 4 ? 1 : 0.05;
    // The slider's own header carries the label and its value, in the same text as the menus' and switches' labels.
    return h(Slider, { label, min: setting.min, max: setting.max, step, value: Number(value), onChange: later });
  }
  if (setting.type === "shortcut") {
    // Written once it reads as free keys, or is emptied: until then the field only keeps what is typed.
    return h(TextField, { label, value, placeholder: "Ctrl+Alt+Right", onChange: (typed) => {
      const keys = typed.trim() ? Ampify.keyboard.normalize(typed) : "";
      setValue(typed);
      if (keys === null || sameKeys(item, setting, typed)) clearTimeout(pendingSettings.get(settingKey(item, setting)));
      else changeLater(settingKey(item, setting), () => act.setting(item, setting, label, keys));
    } });
  }
  return h(TextField, { label, value, onChange: later });
}

// One declared setting as the control of its type (a switch, a menu, a slider when a number has both bounds, else a
// field), its description under it, and Reset while it is not at its default, as on Ampify's settings page. The
// control shows the new value at once; ampify writes it to settings.txt, the file both places read.
function SettingControl({ item, setting, texts, act }) {
  const [value, setValue] = useState(String(setting.value));
  const [before, setBefore] = useState(null);  // what Reset took, until the control is moved again
  const label = texts.label(setting);
  const twin = sameKeys(item, setting, value);
  const description = twin ? t("detail.taken", { name: texts.label(twin) }) : texts.description(setting);
  const fallback = setting.default === undefined ? null : String(setting.default);
  const changed = fallback !== null && value !== fallback;
  const undoable = !changed && before !== null;
  const move = (next) => {
    setValue(next);
    setBefore(null);
  };
  const put = (next, kept) => {
    // A slider or a field moved just before has not been written yet: it must not be written after this.
    clearTimeout(pendingSettings.get(settingKey(item, setting)));
    setValue(next);
    setBefore(kept);
    act.setting(item, setting, label, next);
  };
  const [name, press] = undoable ? [t("action.undo"), () => put(before, null)] : [t("detail.reset"), () => put(fallback, value)];
  return h("row", { gap: 12 },
    h("stack", { gap: 4, grow: true },
      controlOf({ item, setting, label, texts, value, setValue: move, act }),
      description ? h(Text, { key: "help", variant: "caption" }, description) : null),
    // Kept in place and faded, so the row does not move when the value comes back to its default.
    h("stack", { valign: "end", opacity: changed || undoable ? 1 : 0, inert: !changed && !undoable, transition: "opacity 150ms" },
      h(ButtonTertiary, { label: name, tooltip: name + " " + label, onClick: press })));
}

// The element's settings on its own page, changed in place: the same ones, grouped the same way, as on Ampify's
// settings page in Apple Music. The card fades in, so opening it from a card's gear does not flash.
function SettingsPanel({ item, act, named }) {
  const [shown, setShown] = useState(false);
  useEffect(() => { setShown(true); }, []);
  const settings = (item.installed && item.installed.settings) || [];
  if (!settings.length) return null;
  const texts = settingTexts(item);
  // Flat, the card itself fading and the groups' headings among the controls: the interface takes 8 levels at most,
  // and a setting's row with its description nested one more (the equalizer's card stayed empty).
  return h(Card, { title: named ? t("action.settingsOf", { name: item.name }) : t("detail.settings"), padding: 16,
                   opacity: shown ? 1 : 0, transition: "opacity 200ms" },
    h("stack", { gap: 16 },
      h(Text, { key: "note", variant: "caption" }, t("detail.settingsNote")),
      settingGroups(settings).flatMap((group) => [
        group.name ? h(Text, { key: "heading:" + group.name, weight: 600 }, texts.group(group.name)) : null,
        ...group.settings.map((setting) => h(SettingControl, { key: setting.key, item, setting, texts, act })),
      ])));
}

// The detail page of an element: its name, what it does and its actions first, then what it may do and where it
// comes from, so a page without a picture or a long description still reads as one, then its README.
function Details({ item, activeTheme, scheme, busy, act, message, trial }) {
  const [confirm, setConfirm] = useState(false);
  const schemes = (item.installed && item.installed.schemes) || [];
  const active = item.kind === "theme" && item.id === activeTheme;
  const removable = item.installed && !active;
  const state = stateOf(item, activeTheme);
  const added = new Set(addedPermissions(item));

  const trying = Boolean(trial) && trial.some((step) => step.key === item.key);
  // Trying is for what can be taken back whole: something not installed yet, or a theme in place of the one in use.
  const canTry = item.installed ? item.installed.valid && item.kind === "theme" && !active && !item.update : true;
  // An update takes the main button: what is on can still be turned off without it.
  const canTurnOff = Boolean(item.update) && (item.kind === "theme" ? active : item.installed.enabled);
  const actions = trying ? h(TrialActions, { busy, act }) : h("row", { gap: 8 },
    !item.installed ? null
      : confirm
        ? h(Button, { label: t("action.confirmUninstall"), disabled: busy,
                      onClick: () => act.remove(item) })
        : h(ButtonTertiary, { label: t("action.uninstall"), disabled: busy || !removable,
                              tooltip: removable ? "" : t("uninstall.themeFirst"), onClick: () => setConfirm(true) }),
    canTry ? h(Button, { label: t("action.try"), disabled: busy, onClick: () => act.try(item) }) : null,
    canTurnOff ? h(Button, { label: t("action.turnOff"), disabled: busy,
                             onClick: item.kind === "theme" ? act.clearTheme : () => act.toggle(item, false) }) : null,
    h(MainAction, { item, activeTheme, busy, act }));
  const heading = h("stack", { gap: 6, grow: true, valign: "center" },
    h(Text, { variant: "title" }, item.name),
    h(Text, { variant: "caption" },
      [kindLabel(item), item.author && t("by", { author: item.author }), item.version && t("version", { version: item.version }), state]
        .filter(Boolean).join(" · ")),
    h(LongText, { text: item.description || t("detail.noDescription") }));
  const under = h("stack", { gap: 8 },
    item.installed && schemes.length > 1
      ? h("row", null, h(Dropdown, { label: t("scheme"), value: shownScheme(item, active ? scheme : ""), options: schemes, disabled: busy,
                                     onChange: (value) => act.use(item, value) }), h("stack", { grow: true }))
      : null,
    h(StatusLine, { text: message || (trying ? t("trial.on", { name: triedNames(trial) }) : "") }));

  const reasons = (item.installed && !item.installed.valid && item.installed.errors) || [];
  const broken = reasons.length
    ? h(Card, { key: "broken", title: t("broken.title"), padding: 16 },
        reasons.map((reason) => h(Text, { key: reason }, "• " + reason)),
        h(Text, { key: "hint", variant: "caption" }, t("broken.hint")))
    : null;
  const abilities = h(Card, { key: "can", title: t("detail.can"), grow: true, valign: "stretch", padding: 16 },
    item.permissions.length
      ? item.permissions.map((permission) => h(Text, { key: permission },
          "• " + describePermission(permission) + (added.has(permission) ? " (" + t("perm.new", { version: item.entry.version }) + ")" : "")))
      : h(Text, null, t("perm.none")));
  const about = h(Card, { key: "about", title: t("detail.about"), grow: true, valign: "stretch", padding: 16 },
    h(Fact, { label: t("detail.kind"), value: kindLabel(item) }),
    item.author ? h(Fact, { label: t("detail.author"), value: item.author }) : null,
    item.version ? h(Fact, { label: t("detail.version"), value: item.version }) : null,
    item.downloads > 0 ? h(Fact, { label: t("detail.downloads"), value: Ampify.i18n.number(item.downloads) }) : null,
    item.updated ? h(Fact, { label: t("detail.updated"), value: Ampify.i18n.date(dayOf(item.updated)) }) : null,
    // Written in English by their authors.
    item.tags.length && Ampify.i18n.language === "en" ? h(Fact, { label: t("detail.tags"), value: item.tags.join(", ") }) : null,
    item.installed
      ? h("row", { gap: 8 }, h(Button, { label: t("action.openSettings"), onClick: openSettings }), h("stack", { grow: true }))
      : null);

  // Keyed, as on the list: the settings panel moving above the picture leaves the rest in place.
  return h("stack", { gap: 20, maxWidth: DETAIL_WIDTH },
    view.settingsFirst ? h(SettingsPanel, { key: "settings", item, act, named: true }) : null,
    item.preview
      ? h("stack", { key: "hero", gap: 20 }, h(Showcase, { item }),
          h("row", { gap: 24 }, heading, h("stack", { valign: "start" }, actions)))
      : h(Card, { key: "hero", padding: 24 }, h("row", { gap: 24 }, h(Showcase, { item }), heading, h("stack", { valign: "start" }, actions))),
    under,
    broken,
    view.settingsFirst ? null : h(SettingsPanel, { key: "settings", item, act }),
    h("row", { key: "facts", gap: 16 }, abilities, about),
    h(Readme, { key: "readme", item }));
}

function ThemeBar({ items, activeTheme, scheme, busy, act }) {
  if (!activeTheme) return h(Text, { variant: "caption" }, t("theme.none"));
  const theme = items.find((item) => item.kind === "theme" && item.id === activeTheme && item.installed);
  const schemes = (theme && theme.installed.schemes) || [];
  return h("row", { gap: 12 },
    h(Text, { wrap: false, valign: "center" }, t("theme.inUse", { name: theme ? theme.name : activeTheme })),
    theme && schemes.length > 1
      ? h(Dropdown, { value: shownScheme(theme, scheme), options: schemes, disabled: busy,
                      onChange: (value) => act.use(theme, value) })
      : null,
    h("stack", { grow: true }),
    h(ButtonTertiary, { label: t("action.appleLook"), disabled: busy, onClick: act.clearTheme }));
}

// "Sing 1.2.3, Cupertino 1.3.4": elements with their version in the catalog.
const namesWithVersions = (items) => items.map((item) => item.name + " " + item.entry.version).join(", ");

// What Ampify updated by itself in the last days, one day after the other, the newest first. Empty for nothing.
function ownUpdatesText(items, updates) {
  const today = new Date().setHours(0, 0, 0, 0);
  const yesterday = new Date(today - 1).setHours(0, 0, 0, 0);
  const days = new Map();
  for (const update of updates) {
    const item = items.find((each) => each.installed && each.id === update.id);
    const day = new Date(update.at).setHours(0, 0, 0, 0);
    if (item) days.set(day, (days.get(day) || []).concat(item.name + " " + update.version));
  }
  return [...days].sort(([a], [b]) => b - a).map(([day, names], index) => {
    const list = names.join(", ");
    const date = Ampify.i18n.date(day);
    if (index) return (day === yesterday ? t("day.yesterday") : date) + ": " + list;
    return day === today ? t("updates.today", { list }) : day === yesterday ? t("updates.yesterday", { list }) : t("updates.on", { date, list });
  }).join(" · ");
}

// The updates of what is installed: all of them in one click, but those that ask for a new permission, which their own
// page shows first; and what Ampify did by itself.
function Updates({ items, ownUpdates, busy, act }) {
  const waiting = items.filter((item) => item.update);
  const ready = waiting.filter((item) => !addedPermissions(item).length);
  const asking = waiting.filter((item) => addedPermissions(item).length);
  const done = ownUpdatesText(items, ownUpdates);
  return h("stack", { gap: 4 },
    h("row", { key: "daily", gap: 12 },
      h(Text, { variant: "caption", grow: true, valign: "center" }, t("updates.daily")),
      ready.length ? h(ButtonPrimary, { label: t("action.updateAll"), disabled: busy, onClick: () => act.updateAll(ready) }) : null),
    asking.length ? h(LongText, { key: "asking", props: { variant: "caption" }, text: t("updates.waiting", { list: namesWithVersions(asking) }) }) : null,
    done ? h(LongText, { key: "done", props: { variant: "caption" }, text: done }) : null);
}

function Empty({ title, text, action }) {
  return h("stack", { gap: 8, padding: "48,0,48,0", align: "center" },
    h(Text, { variant: "subtitle", align: "center" }, title),
    h(Text, { variant: "caption", align: "center" }, text),
    action || null);
}

function Pager({ page, pages, setPage }) {
  if (pages <= 1) return null;
  return h("row", { gap: 8 },
    h(ButtonTertiary, { label: t("action.previous"), disabled: page === 0, onClick: () => setPage(page - 1) }),
    h(Text, { variant: "caption", valign: "center" }, t("page", { page: page + 1, pages })),
    h(ButtonTertiary, { label: t("action.next"), disabled: page >= pages - 1, onClick: () => setPage(page + 1) }));
}

// The list and the detail page are two pages of the app, so the arrow of the page header goes from one back to the
// other, as Apple Music's own arrow does. A page mounts anew each time it opens: what it shows first comes from here.
const LIST_PAGE = "/marketplace";
const ITEM_PAGE = "/marketplace/item";
const SETTINGS_PAGE = "/ampify/settings";  // Ampify's own settings page, drawn by the kernel
let lastState = null;
// Where the person was, the element shown in detail, and what an action said before it opened another page.
const view = { tab: "discover", search: "", page: 0, item: "", note: "", settingsFirst: false };
const readers = new Set();  // each mounted page hears a new reading: the list is up to date when the arrow comes back

const tell = (change) => readers.forEach((read) => read(change));

// What is being tried, in order: each one's key, kind and name, and the ampify commands that take it back (`undo`).
// Null for nothing. Stored: what is tried stays on when Apple Music closes, and can still be taken back afterwards.
let trial = Ampify.storage.get("trial", null);
function setTrial(next) {
  trial = next && next.length ? next : null;
  if (trial) Ampify.storage.set("trial", trial);
  else Ampify.storage.remove("trial");
  tell({ trial });
}
const triedNames = (steps) => steps.filter((step, index) => step.kind !== "theme" || !steps.slice(index + 1).some((later) => later.kind === "theme"))
  .map((step) => step.name).join(", ");

function publish(state) {
  lastState = state;
  state.installed.filter((item) => item.enabled || (item.kind === "theme" && item.id === state.theme))
    .forEach((item) => granted.add(grantOf(item)));
  tell({ state });
}

// What `market --json` printed, null when it is not the whole state.
function stateOfReply(text) {
  try {
    const state = JSON.parse(text);
    return state && Array.isArray(state.catalog) && Array.isArray(state.installed) ? state : null;
  } catch {
    return null;
  }
}

// The reading under way, shared by the pages that ask for one: both mount when Apple Music starts. One asked for after
// an action (anew) takes its place, and what the earlier one says is dropped.
let reading = null;
function readMarket(anew) {
  if (reading && !anew) return reading;
  const mine = Ampify.kit.run(["market", "--json"]).then((result) => {
    if (reading !== mine) return { overtaken: true };
    const state = stateOfReply(result.out);
    if (state) publish(state);
    const said = lastLine(result.err);
    return { said, error: state ? "" : said || t("status.unreadableReply") };
  }, (error) => ({ said: "", error: String(error) })).finally(() => {
    if (reading === mine) reading = null;
  });
  reading = mine;
  return mine;
}

// Each ampify command is a process of its own, and two at once would write the same files: the actions of every page
// wait for one another. What reads the state again once the last has run (`after`) holds none of them up: it asks the
// catalog, which can take a minute to answer, and a setting not written by then is lost if Apple Music closes.
let actions = Promise.resolve();
let running = 0;  // actions whose commands are not over
let waiting = 0;  // actions not over, what follows them included
function inTurn(action, after) {
  running += 1;
  waiting += 1;
  tell({ busy: true });
  const ran = actions.then(action).finally(() => {
    running -= 1;
  });
  actions = ran.catch(() => {});
  return ran.then((result) => (running > 0 ? result : after().then(() => result))).finally(() => {
    waiting -= 1;
    if (waiting === 0) tell({ busy: false });
  });
}

function goTo(path, note = "") {
  view.note = note;
  Ampify.ui.navigate(path);
}

// The gear of a card opens the page with the settings first, above the picture, where they are seen at once.
function openItem(item, note, settingsFirst = false) {
  if (item.fresh) {
    publish({ ...lastState, new: (lastState.new || []).filter((id) => id !== item.id) });
    // A failure leaves the mark in state.txt: the next reading shows it again, and the next opening clears it.
    Ampify.kit.run(["market", "seen", item.id]).catch(() => {});
  }
  view.item = item.key;
  view.settingsFirst = settingsFirst;
  goTo(ITEM_PAGE, note);
}

function takeNote() {
  const note = view.note;
  view.note = "";
  return note;
}

const openSettings = () => goTo(SETTINGS_PAGE);

// Runs one ampify command. Resolves to its error, or "" when it succeeded.
const failureOf = (command) => Ampify.kit.run(command).then((result) =>
  (result.code === 0 ? "" : lastLine(result.err) || lastLine(result.out) || t("status.failedCode", { code: result.code })));

// Updates the elements one after the other, the status line naming the one at work. One that fails does not hold up the
// next ones. Resolves to what the status line says at the end.
async function updateEach(items) {
  const updated = [];
  const failed = [];
  for (const [index, item] of items.entries()) {
    tell({ message: t("status.updating", { name: item.name, index: index + 1, count: items.length }) });
    const failure = await failureOf(["update", item.id, "--yes"]).catch(String);
    if (failure) failed.push(item.name + " (" + failure + ")");
    else updated.push(item);
  }
  return [failed.length ? t("status.notUpdated", { list: failed.join(", ") }) : "",
          updated.length ? t("done.updatedAll", { list: namesWithVersions(updated) }) : ""].filter(Boolean).join(" · ");
}

const THEME_EVERY_MS = 2000;
// settings.txt may say "none" for no theme, as the kernel reads it.
const themeOf = (state) => (state && state.theme && state.theme !== "none" ? state.theme : "");

// The state of the kit and the actions on it, for one page: what it shows, its status line and whether it waits on
// ampify. The list reads the state when it mounts; the detail page (onItemPage) shows the list's reading.
function useMarket(onItemPage) {
  const [note] = useState(takeNote);  // what the action that opened this page said, kept over the first reading
  const [shown, setShown] = useState(() => ({
    state: lastState, busy: waiting > 0, trial,
    message: note || (waiting > 0 ? t("status.working") : lastState ? "" : t("status.reading")),
  }));
  const { state, message, busy } = shown;

  useEffect(() => {
    const read = (change) => setShown((before) => ({ ...before, ...change }));
    readers.add(read);
    return () => readers.delete(read);
  }, []);
  const setMessage = (text) => setShown((before) => ({ ...before, message: text }));

  // Reads the state again. A reading the user asked for puts the catalog's warning on the status line, or clears it;
  // after an action, the line keeps what the action said.
  const refresh = (asked) => readMarket(!asked).then(({ overtaken, said, error }) => {
    if (overtaken || (asked && waiting > 0)) return;
    if (error) setMessage(t("status.unreadable", { error }));
    else if (asked) setMessage(said);
  });
  const reread = () => {
    setMessage(t("status.reading"));
    return refresh(true);
  };

  // One action is one or more ampify commands, stopped at the first failure, then the state read again. The status
  // line of every page says what happened, or ampify's error as it is. Resolves to true when every command succeeded;
  // `done` runs as soon as they have, before the state is read again.
  const run = (commands, success, done) => {
    tell({ message: t("status.working") });
    const step = (index) => index === commands.length
      ? Promise.resolve("")
      : failureOf(commands[index]).then((failure) => failure || step(index + 1));
    return inTurn(() => step(0)
      .catch((error) => t("status.failed", { error: String(error) }))
      .then((failure) => {
        tell({ message: failure || success });
        if (!failure && done) done();
        return !failure;
      }), () => refresh(false));
  };
  // A button's action, dropped while ampify works: a second click can come before the buttons grey.
  const runOnce = (commands, success, done) => (waiting > 0 ? Promise.resolve(false) : run(commands, success, done));

  // As a button's action, on an element: one being tried is no longer once something else is decided about it, or
  // about the theme in use.
  const decide = (item, commands, success, done) => runOnce(commands, success, () => {
    if (trial) setTrial(trial.filter((step) => step.key !== item.key && (step.kind !== "theme" || item.kind !== "theme")));
    if (done) done();
  });
  // Shows the change while ampify writes it: a switch that goes back until the state is read again looks broken. A
  // failure shows at that reading.
  const ahead = (change) => {
    if (waiting === 0) publish({ ...lastState, ...change });
  };
  const installing = (item) => [["install", item.id, "--yes"],
                                item.kind === "theme" ? ["theme", "set", item.id] : [item.kind, "enable", item.id]];

  // Installing puts the element on: a theme in use, anything else turned on. One with permissions is installed from
  // its detail page, which lists what it may do (the card's button opens it).
  const act = {
    install: (item) => decide(item, installing(item),
                              t(item.kind === "theme" ? "done.installedInUse" : "done.installedOn", { name: item.name })),
    // Puts it on, and keeps how to take it back with what was tried before it. Another theme tried after a first one
    // goes back to what was there before both.
    try: (item) => {
      const { theme, scheme } = lastState;
      const before = theme && theme !== "none"
        ? ["theme", "set", theme].concat(scheme ? ["--scheme", scheme] : []) : ["theme", "clear"];
      const steps = trial || [];
      const back = item.kind !== "theme" ? (item.installed ? [[item.kind, "disable", item.id]] : [])
        : steps.some((step) => step.kind === "theme") ? [] : [before];
      const undo = [...back, ...(item.installed ? [] : [["remove", item.id, "--yes"]])];
      return runOnce(item.installed ? installing(item).slice(1) : installing(item), "",
                     () => setTrial([...steps, { key: item.key, kind: item.kind, name: item.name, undo }]));
    },
    keep: () => {
      setTrial(null);
      setMessage("");
    },
    undo: () => trial && runOnce(trial.flatMap((step) => step.undo), t("done.undone"), () => setTrial(null)),
    update: (item) => runOnce([["update", item.id, "--yes"]], t("done.updated", { name: item.name, version: item.entry.version })),
    updateAll: (items) => (waiting > 0 ? Promise.resolve()
      : inTurn(() => updateEach(items).then((message) => tell({ message })), () => refresh(false))),
    use: (item, scheme) => {
      ahead({ theme: item.id, scheme: scheme || "", schemeInUse: scheme || "" });
      return decide(item, [["theme", "set", item.id].concat(scheme ? ["--scheme", scheme] : [])],
                    scheme ? t("done.inUseScheme", { name: item.name, scheme }) : t("done.inUse", { name: item.name }));
    },
    clearTheme: () => decide({ kind: "theme" }, [["theme", "clear"]], t("done.appleLook")),
    toggle: (item, on) => {
      ahead({ installed: lastState.installed.map((copy) => (copy.kind === item.kind && copy.id === item.id ? { ...copy, enabled: on } : copy)) });
      return decide(item, [[item.kind, on ? "enable" : "disable", item.id]], t(on ? "done.on" : "done.off", { name: item.name }));
    },
    setting: (item, setting, label, value) => run([["settings", item.kind, item.id, setting.key, value]],
                                                  t("done.setting", { name: item.name, setting: label })),
    // Removed, the element has no detail page left: the list says so.
    remove: (item) => {
      const note = t("done.removed", { name: item.name });
      // Back as soon as ampify has removed it: the reading that follows asks the catalog, which can take long enough
      // for the person to open another page, and going back then would pull them out of it.
      return decide(item, [["remove", item.id, "--yes"]], note, () => {
        const installed = lastState.installed.filter((copy) => copy.kind !== item.kind || copy.id !== item.id);
        publish({ ...lastState, installed });
        goTo(LIST_PAGE, note);
      });
    },
  };

  useEffect(() => {
    // While an action runs, its own reading follows: one more would only run beside it.
    if (!lastState || (!onItemPage && waiting === 0)) refresh(!note);
  }, []);

  // The theme can change under the page: from the settings, a schedule or the command line.
  useEffect(() => {
    let seen = Ampify.activeTheme();
    const timer = setInterval(() => {
      const now = Ampify.activeTheme();
      if (now === seen || waiting > 0) return;  // looked at again once the action is over
      seen = now;
      if (lastState && (now || "") !== themeOf(lastState)) refresh(false);
    }, THEME_EVERY_MS);
    return () => clearInterval(timer);
  }, []);

  const activeTheme = themeOf(state);
  return { state, message, busy, act, reread, activeTheme, trial: shown.trial, clearMessage: () => setMessage("") };
}

function MarketItem() {
  const { state, message, busy, act, activeTheme, trial: tried } = useMarket(true);
  if (!state) return h(LongText, { text: message });
  const item = itemsOf(state).find((candidate) => candidate.key === view.item);
  if (!item) return h(Empty, { title: t("empty.title"), text: t("detail.gone") });
  return h(Details, { item, activeTheme, scheme: state.schemeInUse || state.scheme, busy, act, message, trial: tried });
}

function Marketplace() {
  const { state, message, busy, act, reread, activeTheme, trial: tried, clearMessage } = useMarket(false);
  const [place, setPlace] = useState(() => ({ tab: view.tab, search: view.search, page: view.page }));

  // Another tab shows its own introduction on the status line, not what was done on the last one.
  const go = (next) => {
    if (next.tab && next.tab !== place.tab) clearMessage();
    Object.assign(view, { page: 0 }, next);
    setPlace({ tab: view.tab, search: view.search, page: view.page });
  };

  // Asked for again, the page is drawn from its top: the buttons are under the cards.
  const turnTo = (page) => {
    go({ page });
    Ampify.ui.navigate(LIST_PAGE);
  };

  // Still being read, or the first reading failed: Refresh asks again.
  if (!state) {
    return h("stack", { gap: 12 }, h(LongText, { text: message }),
      h("row", null, h(Button, { label: t("action.refresh"), disabled: busy || message === t("status.reading"),
                                 onClick: reread }), h("stack", { grow: true })));
  }

  const items = itemsOf(state);
  const search = place.search.trim();
  const current = TABS.includes(place.tab) ? place.tab : TABS[0];
  const discover = current === "discover" && !search;
  const top = discover ? topOf(items) : [];
  const pictured = top.length === TOP_PICTURES ? top : [];
  // A search looks everywhere, whatever the tab: what it finds is listed by kind.
  const groups = search ? groupsOf(items.filter((item) => matches(item, search)), "installed")
    : discover ? [{ name: "discover", title: "", items: discoverItems(items).filter((item) => !pictured.includes(item)) }]
      : groupsOf(itemsInTab(items, current), current);
  const paged = pagesOf(groups);
  const pages = Math.max(1, paged.length);
  const shownPage = Math.min(place.page, pages - 1);
  const visible = paged[shownPage] || [];
  const catalogTab = current !== "installed";
  const offline = catalogTab && !state.catalogOk && visible.length > 0;
  const intro = offline ? t("catalog.offline") : search ? "" : t("intro." + current);

  const empty = search
    ? h(Empty, { key: "empty", title: t("search.none", { search }), text: t("search.where"),
                 action: h(Button, { label: t("action.clearSearch"), align: "center", onClick: () => go({ search: "" }) }) })
    : catalogTab && !state.catalogOk
      ? h(Empty, { key: "empty", title: t("catalog.unreadable"), text: t("catalog.unreadableText"),
                   action: h(Button, { label: t("action.refresh"), align: "center", disabled: busy, onClick: reread }) })
      : h(Empty, { key: "empty", title: t("empty.title"), text: current === "discover" ? "" : t("empty." + current) });

  // Keyed sections: the status line changing does not make the kernel rebuild the cards under it.
  return h("stack", { gap: 16 },
    h("row", { key: "bar", gap: 8 },
      TABS.map((kind) => h(Button, { key: kind, label: t("tab." + kind), variant: kind === current && !search ? "secondary" : "tertiary",
                                     onClick: () => go({ tab: kind, search: "" }) })),
      h("textfield", { key: "search", placeholder: t("search.all"), value: place.search, grow: true,
                       onChange: (event) => go({ search: event.value }) }),
      h(ButtonTertiary, { key: "refresh", icon: REFRESH_GLYPH, tooltip: t("action.refresh"), disabled: busy, onClick: reread }),
      h(ButtonTertiary, { key: "settings", icon: SETTINGS_GLYPH, tooltip: t("action.openSettings"), onClick: openSettings })),
    // What an action said, or the catalog's warning, stands in for the tab's introduction on the same reserved lines:
    // a line of its own above the grid moved every card when it came, under the pointer that had just clicked.
    h(StatusLine, { key: "status", text: message || (tried ? "" : intro), trial: tried, busy, act }),
    (current === "theme" || current === "installed") && !search
      ? h(ThemeBar, { key: "theme", items, activeTheme, scheme: state.schemeInUse || state.scheme, busy, act })
      : null,
    current === "installed" && !search && visible.length
      ? h(Updates, { key: "updates", items, ownUpdates: state.ownUpdates || [], busy, act })
      : null,
    pictured.length && shownPage === 0
      ? h("grid", { key: "top", columns: 3, minColumn: 220, gap: 12 },
          pictured.map((item, index) => h(TopPicture, { key: item.key, item, large: index === 0, open: () => openItem(item) })))
      : null,
    visible.length
      ? h(Shelves, { key: "grid", groups: visible,
                     renderCard: (item) => h(ItemCard, { key: item.key, item, activeTheme, busy, act, gear: current === "installed" && !search,
                                                         open: () => openItem(item) }) })
      : empty,
    h(Pager, { key: "pager", page: shownPage, pages, setPage: turnTo }));
}

// The app's "/marketplace" page (Ampify.ready renders it), its detail page, and the "Ampify" entry of the sidebar that
// opens the list.
function render() {
  return h(Marketplace);
}
globalThis.render = render;
Ampify.ReactDOM.render(h(MarketItem), { page: ITEM_PAGE });

// Ampify's logo as a silhouette: the puzzle piece, drawn in the text color like Apple Music's own sidebar icons.
const AMPIFY_ICON =
  '<svg viewBox="0 0 64 64"><path d="M12.3 13L19 13C21.5 13 22.25 11.25 20.75 9.25C17.75 5 20.5 .75 26 .75' +
  "C31.5 .75 34.25 5 31.25 9.25C29.75 11.25 30.5 13 33 13L39.7 13A11.3 11.3 0 0 1 51 24.3L51 31C51 33.5 52.75 34.25" +
  " 54.75 32.75C59 29.75 63.25 32.5 63.25 38C63.25 43.5 59 46.25 54.75 43.25C52.75 41.75 51 42.5 51 45L51 51.7" +
  'A11.3 11.3 0 0 1 39.7 63L12.3 63A11.3 11.3 0 0 1 1 51.7L1 24.3A11.3 11.3 0 0 1 12.3 13Z"/></svg>';

Ampify.ui.title.set("Marketplace");
Ampify.ui.sidebar.addItem({ label: "Ampify", icon: AMPIFY_ICON, onClick: () => Ampify.ui.navigate(LIST_PAGE) });
