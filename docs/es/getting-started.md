---
title: Primeros pasos
description: Instalar Ampify, elegir un tema, volver al Apple Music original y qué hacer cuando Ampify se apaga tras una actualización de Apple Music.
---

# Primeros pasos con Ampify

Instala Ampify, abre Apple Music como siempre y elige un tema en el Marketplace. La documentación detallada está en
inglés.

Necesitas Windows 10 u 11 (x64) y Apple Music de Microsoft Store, con la sesión iniciada. Ampify nunca te pide tu ID de
Apple ni modifica los archivos de Apple Music.

## Instalar

Cierra primero Apple Music, también en el área de notificación junto al reloj. Después elige una de las dos formas.

**Con PowerShell.** Ábrelo desde el menú Inicio, pega esta línea y pulsa Intro:

```powershell
irm https://raw.githubusercontent.com/Shirowwww/ampify/main/scripts/install.ps1 | iex
```

Descarga la última versión, la comprueba y abre el instalador.

**Con el zip.**

1. Descarga `ampify-<version>-windows-x64.zip` de la
   [última versión](https://github.com/Shirowwww/ampify/releases/latest).
2. Clic derecho sobre el archivo, **Extraer todo**. El instalador no funciona desde dentro del zip.
3. Haz doble clic en `ampify_setup.exe` en la carpeta nueva.

Si Windows muestra «Windows protegió tu PC», pulsa **Más información** y luego **Ejecutar de todos modos**: Ampify aún
no está firmado. ¿Sale otro mensaje? Mira [solución de problemas](../troubleshooting.md#windows-or-an-antivirus-blocks-ampify).

## Abrir Apple Music

Usa su icono de siempre: Ampify se carga con él. Encontrarás:

- **Ampify** al final de la barra lateral: el Marketplace;
- **Ampify** en la configuración de Apple Music, en Avanzado: los ajustes de Ampify;
- un botón **Reproduciendo** a la derecha de la barra de reproducción: el reproductor a pantalla completa (Esc lo
  cierra).

## Elegir un tema

Recién instalado, Apple Music se ve igual que antes. Para cambiarlo:

1. Pulsa **Ampify** en la barra lateral.
2. En **Temas**, pulsa **Instalar** en el que te guste. Se aplica al momento.
3. Si trae varias combinaciones de colores, como Dark y Light, elige una en su menú.

![El Marketplace en Apple Music](../assets/home/market.webp)

| Palabra | Qué es |
|---|---|
| Tema | Cambia el aspecto de Apple Music. Solo uno a la vez |
| Snippet | Un pequeño cambio visual, encima de cualquier tema |
| Extensión | Añade una función |
| App | Añade una página a la barra lateral |

**Desactivar**, en el tema en uso, devuelve el aspecto de Apple.

## Añadir extensiones

Instálalas desde el Marketplace. Si una extensión pide un permiso, lo verás antes de aceptar.

El **Guardián de reproducción**, que reinicia una canción atascada, viene con Ampify y ya está activado. La opción
**Igualar el volumen de las canciones Dolby Atmos**, desactivada al principio, sube las canciones Atmos que suenan más
bajo que las demás.

## Cambiar los ajustes

Abre la **configuración de Apple Music > Ampify**. Cada cambio se aplica al momento y el buscador mira en todas las
pestañas.

| Pestaña | Qué hay |
|---|---|
| Aspecto | El tema y sus ajustes, color de acento, barra de reproducción, barra lateral, snippets |
| Comportamiento | Qué hace Apple Music al cerrarlo, al pulsar un álbum o al llegar una notificación |
| Pantalla completa | El reproductor a pantalla completa y sus letras |
| Sonido y extensiones | Un interruptor por extensión, con sus ajustes |
| Avanzado | Red, fiabilidad, actualizaciones y ayuda |

La barra de reproducción puede ir arriba o abajo con cualquier tema: **Aspecto > Barra de reproducción**.

En **Aspecto**, una pequeña ventana muestra lo que hace cada opción al pasar el puntero por encima. Haz clic para
quedártela; **Deshacer** vuelve a la anterior.

![La pestaña Aspecto, con los temas y la pequeña ventana de muestra](../assets/home/look.webp)

## Elegir el idioma

Ampify sigue el idioma de Windows. Habla español, inglés, francés, alemán, portugués, ruso, japonés, chino
simplificado, italiano y coreano. Para fijar uno, ejecuta esto en una terminal y reinicia Apple Music:

```
ampify config language es
```

Los códigos son `en`, `fr`, `de`, `es`, `pt`, `ru`, `ja`, `zh`, `it` y `ko`. `ampify config language ""` vuelve a
seguir a Windows.

## Volver a Apple Music

- **Solo el tema:** **Desactivar** en el tema en uso, o **Usar el aspecto de Apple Music** al final de la lista.
- **Apagar Ampify un tiempo:** `ampify restore` en una terminal, y `ampify apply` para volver a encenderlo.
- **Desinstalar:** en la Configuración de Windows, **Aplicaciones > Aplicaciones instaladas**, «Ampify for Apple
  Music», **Desinstalar**.

Los detalles, y las actualizaciones, están en [esta página en inglés](../updates.md).

## Ampify está apagado

Apple Music se abre con su aspecto de siempre y una notificación te avisa. Hay dos causas.

| Notificación | Por qué | Qué hacer |
|---|---|---|
| «Ampify se saltó este inicio» | Apple Music se cerró solo al arrancar dos veces seguidas | Cierra Apple Music y vuelve a abrirlo |
| «Ampify no puede cargarse aquí» | Apple Music se actualizó y su reproductor cambió | Nada. La próxima actualización de Ampify lo recupera |

¿No hay notificación? Ejecuta `ampify apply` y reinicia Apple Music. Para lo demás, mira
[solución de problemas](../troubleshooting.md).
