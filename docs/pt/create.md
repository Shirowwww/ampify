---
title: Criar
description: Faça um tema, um snippet ou uma extensão para o Ampify, veja ao vivo no Apple Music e compartilhe no catálogo.
---

# Criar para o Ampify

Um tema é uma pasta com alguns arquivos de texto. Uma extensão é um arquivo JavaScript ou TypeScript e um manifesto.
Você precisa do Ampify, do Apple Music e de um terminal. Não há nada para compilar nem conta para criar. A documentação
detalhada está em inglês.

1. **Comece com algo que funciona.**
   `ampify new theme meu-tema` (ou `extension`, `snippet`, `app`) cria um modelo na pasta atual. Ele já funciona.

2. **Veja ao vivo.**
   `ampify dev meu-tema` ativa o tema e o recarrega a cada vez que você salva, sem reiniciar o Apple Music.

3. **Descubra o que estilizar.**
   As áreas do Apple Music têm nomes estáveis, como `.sidebar`, `.playbar` ou `.track-row`
   ([lista completa](../themes/names.md)). Para o resto, rode `ampify devtools` e depois `ampify inspect`.

4. **Dê forma.**
   As cores vão em `colors.ini` e o resto em `user.css`. Um tema pode oferecer as próprias configurações. Veja
   [o formato dos temas](../themes/format.md).

5. **Ou adicione uma função.**
   As extensões usam a API `Ampify`: player, menus, painéis, armazenamento e mais. As permissões aparecem antes da
   instalação. Veja [o guia de extensões](../extensions/guide.md) e [a API](../extensions/api.md).

6. **Confira.**
   `ampify validate meu-tema` aplica as mesmas regras do catálogo.

7. **Compartilhe.**
   `ampify publish meu-tema` abre para você uma pull request no
   [catálogo público](https://github.com/Shirowwww/ampify-catalog). Depois de aceita, aparece no Marketplace e na
   [galeria](themes.html). Veja [os cinco passos](../extensions/catalog.md#propose-an-element-in-five-steps).
{: .steps}

## Um jeito só para cada coisa

Temas, snippets e extensões dividem as mesmas ferramentas.

| Para... | Use |
|---|---|
| Oferecer configurações | O campo [`settings`](../extensions/manifest.md#settings) do manifesto |
| Traduzir o nome, a descrição e as configurações | O campo `translations` do manifesto |
| Acompanhar a posição da barra de reprodução | `@setting bar-position` |
| Usar as cores da capa que está tocando | `--art-1` a `--art-3` no CSS, `Ampify.color.playing()` no JavaScript |
| Montar uma interface | Os [nós](../extensions/api-interface.md#nodes) de `Ampify.ui`, ou `Ampify.React` |

[O que um tema repassa](../themes/layouts.md#what-snippets-and-extensions-read) a snippets e extensões.

## Vindo do Spicetify

Um `color.ini` do Spicetify funciona como está. O `user.css` precisa dos nomes do Ampify no lugar das classes do
Spotify. [O que dá para aproveitar](../themes/spicetify.md).

## Licenças

O Ampify usa a licença PolyForm Noncommercial 1.0.0: livre para qualquer uso não comercial, com os créditos mantidos.

O que você cria com os formatos e a API documentados do Ampify é seu, sob a licença que quiser, comercial ou não. Os
modelos do `ampify new` e os exemplos estão sob a licença MIT.

## Para continuar

- [Um tema em cinco minutos](../themes/guide.md)
- [Formato dos temas](../themes/format.md), [propriedades](../themes/properties.md), [efeitos](../themes/effects.md) e
  [layouts](../themes/layouts.md)
- [Escrever uma extensão](../extensions/guide.md) e [o manifesto dela](../extensions/manifest.md)
- [A linha de comando](../cli.md)
