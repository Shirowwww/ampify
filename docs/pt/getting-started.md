---
title: Primeiros passos
description: Instalar o Ampify, escolher um tema, voltar ao Apple Music original e o que fazer quando o Ampify se desliga depois de uma atualização do Apple Music.
---

# Primeiros passos com o Ampify

Instale o Ampify, abra o Apple Music como sempre e escolha um tema no Marketplace. A documentação detalhada está em
inglês.

Você precisa do Windows 10 ou 11 (x64) e do Apple Music da Microsoft Store, com a conta conectada. O Ampify nunca pede
o seu ID Apple nem altera os arquivos do Apple Music.

## Instalar

Feche o Apple Music antes, inclusive na área de notificação ao lado do relógio. Depois escolha um dos dois jeitos.

**Com o PowerShell.** Abra pelo menu Iniciar, cole esta linha e aperte Enter:

```powershell
irm https://raw.githubusercontent.com/Shirowwww/ampify/main/scripts/install.ps1 | iex
```

Ela baixa a versão mais recente, confere o arquivo e abre o instalador.

**Com o zip.**

1. Baixe `ampify-<version>-windows-x64.zip` na
   [versão mais recente](https://github.com/Shirowwww/ampify/releases/latest).
2. Clique com o botão direito e escolha **Extrair tudo**. O instalador não funciona de dentro do zip.
3. Dê um duplo clique em `ampify_setup.exe` na pasta nova.

Se o Windows mostrar "O Windows protegeu seu computador", clique em **Mais informações** e depois em **Executar assim
mesmo**: o Ampify ainda não é assinado. Apareceu outra mensagem? Veja a
[solução de problemas](../troubleshooting.md#windows-or-an-antivirus-blocks-ampify).

## Abrir o Apple Music

Use o ícone de sempre: o Ampify carrega junto. Você vai encontrar:

- **Ampify** no fim da barra lateral: o Marketplace;
- **Ampify** nas configurações do Apple Music, em Avançado: as configurações do Ampify;
- um botão **Tocando agora** à direita da barra de reprodução: o player em tela cheia (Esc fecha).

## Escolher um tema

Logo depois de instalar, o Apple Music continua igual. Para mudar:

1. Clique em **Ampify** na barra lateral.
2. Em **Temas**, clique em **Instalar** no que você quiser. Ele vale na hora.
3. Se o tema tiver vários esquemas de cores, como Dark e Light, escolha um no menu dele.

![O Marketplace no Apple Music](../assets/home/market.webp)

| Palavra | O que é |
|---|---|
| Tema | Muda a aparência do Apple Music. Um de cada vez |
| Snippet | Uma pequena mudança visual, por cima de qualquer tema |
| Extensão | Acrescenta uma função |
| App | Acrescenta uma página à barra lateral |

**Desativar**, no tema em uso, traz de volta o visual da Apple.

## Adicionar extensões

Instale pelo Marketplace. Se uma extensão pedir uma permissão, você vê antes de aceitar.

O **Guardião da reprodução**, que reinicia uma música travada, já vem com o Ampify e ligado. A opção **Igualar o volume
das músicas Dolby Atmos**, desligada no começo, aumenta as músicas Atmos que tocam mais baixo que as outras.

## Mudar as configurações

Abra as **configurações do Apple Music > Ampify**. Cada mudança vale na hora, e a busca olha em todas as abas.

| Aba | O que tem nela |
|---|---|
| Aparência | O tema e suas opções, cor de destaque, barra de reprodução, barra lateral, snippets |
| Comportamento | O que o Apple Music faz ao ser fechado, ao clicar num álbum ou ao receber uma notificação |
| Tela cheia | O player em tela cheia e as letras |
| Som e extensões | Um botão por extensão, com as opções dela |
| Avançado | Rede, fiabilidade, atualizações e ajuda |

A barra de reprodução pode ficar no topo ou embaixo com qualquer tema: **Aparência > Barra de reprodução**.

Em **Aparência**, uma pequena janela mostra o que cada opção faz quando o ponteiro passa por cima. Clique para ficar
com ela; **Desfazer** volta à anterior.

![A aba Aparência, com os temas e a pequena janela de amostra](../assets/home/look.webp)

## Escolher o idioma

O Ampify segue o idioma do Windows. Ele fala português, inglês, francês, alemão, espanhol, russo, japonês, chinês
simplificado, italiano e coreano. Para forçar um, rode isto num terminal e reinicie o Apple Music:

```
ampify config language pt
```

Os códigos são `en`, `fr`, `de`, `es`, `pt`, `ru`, `ja`, `zh`, `it` e `ko`. `ampify config language ""` volta a seguir
o Windows.

## Voltar ao Apple Music

- **Só o tema:** **Desativar** no tema em uso, ou **Usar o visual do Apple Music** no fim da lista.
- **Desligar o Ampify por um tempo:** `ampify restore` num terminal, e `ampify apply` para ligar de novo.
- **Desinstalar:** nas Configurações do Windows, **Aplicativos > Aplicativos instalados**, "Ampify for Apple Music",
  **Desinstalar**.

Os detalhes, e as atualizações, estão [nesta página em inglês](../updates.md).

## O Ampify está desligado

O Apple Music abre com o visual original e uma notificação avisa. Há duas causas.

| Notificação | Por quê | O que fazer |
|---|---|---|
| "O Ampify pulou esta abertura" | O Apple Music fechou sozinho ao abrir duas vezes seguidas | Feche o Apple Music e abra de novo |
| "O Ampify não consegue carregar" | O Apple Music se atualizou e o player mudou | Nada. A próxima atualização do Ampify traz de volta |

Sem notificação? Rode `ampify apply` e reinicie o Apple Music. Para o resto, veja a
[solução de problemas](../troubleshooting.md).
