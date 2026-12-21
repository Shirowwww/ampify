---
title: Crear
description: Haz un tema, un snippet o una extensión para Ampify, velo en directo en Apple Music y compártelo en el catálogo.
---

# Crear para Ampify

Un tema es una carpeta con unos pocos archivos de texto. Una extensión es un archivo JavaScript o TypeScript y un
manifiesto. Necesitas Ampify, Apple Music y una terminal. No hay que compilar nada ni crear una cuenta. La
documentación detallada está en inglés.

1. **Empieza con algo que funcione.**
   `ampify new theme mi-tema` (o `extension`, `snippet`, `app`) crea una plantilla en la carpeta actual. Ya funciona.

2. **Velo en directo.**
   `ampify dev mi-tema` lo activa y lo recarga cada vez que guardas, sin reiniciar Apple Music.

3. **Busca qué estilizar.**
   Las zonas de Apple Music tienen nombres estables, como `.sidebar`, `.playbar` o `.track-row`
   ([lista completa](../themes/names.md)). Para lo demás, ejecuta `ampify devtools` y luego `ampify inspect`.

4. **Dale forma.**
   Los colores van en `colors.ini` y todo lo demás en `user.css`. Un tema puede ofrecer sus propios ajustes. Mira
   [el formato de los temas](../themes/format.md).

5. **O añade una función.**
   Las extensiones usan la API `Ampify`: reproductor, menús, paneles, almacenamiento y más. Los permisos se muestran
   antes de instalar. Mira [la guía de extensiones](../extensions/guide.md) y [la API](../extensions/api.md).

6. **Compruébalo.**
   `ampify validate mi-tema` aplica las mismas reglas que el catálogo.

7. **Compártelo.**
   `ampify publish mi-tema` abre por ti una pull request en el
   [catálogo público](https://github.com/Shirowwww/ampify-catalog). Cuando se acepta, aparece en el Marketplace y en
   [la galería](themes.html). Mira [los cinco pasos](../extensions/catalog.md#propose-an-element-in-five-steps).
{: .steps}

## Una sola forma para cada cosa

Temas, snippets y extensiones comparten sus herramientas.

| Para... | Usa |
|---|---|
| Ofrecer ajustes | El campo [`settings`](../extensions/manifest.md#settings) del manifiesto |
| Traducir el nombre, la descripción y los ajustes | El campo `translations` del manifiesto |
| Seguir la posición de la barra de reproducción | `@setting bar-position` |
| Usar los colores de la carátula que suena | `--art-1` a `--art-3` en CSS, `Ampify.color.playing()` en JavaScript |
| Construir una interfaz | Los [nodos](../extensions/api-interface.md#nodes) de `Ampify.ui`, o `Ampify.React` |

[Lo que un tema transmite](../themes/layouts.md#what-snippets-and-extensions-read) a snippets y extensiones.

## Si vienes de Spicetify

Un `color.ini` de Spicetify funciona tal cual. El `user.css` necesita los nombres de Ampify en lugar de las clases de
Spotify. [Qué se puede aprovechar](../themes/spicetify.md).

## Licencias

Ampify está bajo la licencia PolyForm Noncommercial 1.0.0: libre para cualquier uso no comercial, citando al autor.

Lo que creas con los formatos y la API documentados de Ampify es tuyo, con la licencia que elijas, comercial o no. Las
plantillas de `ampify new` y los ejemplos tienen licencia MIT.

## Para seguir

- [Un tema en cinco minutos](../themes/guide.md)
- [Formato de los temas](../themes/format.md), [propiedades](../themes/properties.md), [efectos](../themes/effects.md) y
  [disposiciones](../themes/layouts.md)
- [Escribir una extensión](../extensions/guide.md) y [su manifiesto](../extensions/manifest.md)
- [La línea de comandos](../cli.md)
