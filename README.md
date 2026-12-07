# 3dsilu

App de ilustração para Nintendo 3DS (homebrew). Camadas raster e vetoriais,
com a tela de baixo inteira dedicada ao desenho e toda a interface na tela de
cima.

**Em construção.** O MVP raster e o vetorial estão funcionando no emulador;
falta testar no console. O que falta, com detalhe, está no [roadmap](MVP.md#roadmap).

## O que já funciona

- Canvas 320×240 1:1 na tela de baixo, três camadas compostas pela GPU
- Pincel redondo com máscara pré-calculada e interpolação de traço
- Borracha por alpha, paleta HSV com opacidade, 16 swatches e conta-gotas
- Desfazer/refazer em 16 passos (pixels, caminhos, nós e a lista inteira), com
  spinner quando reassar os caminhos demora
- Suavização de traço em quatro níveis e anel mostrando a espessura sob a caneta
- Lista de elementos com agrupamento, ordem e exclusão
- Bloqueio de camadas e de elementos, gravado com o desenho
- Atalhos configuráveis, gravados no cartão
- Camada vetorial: o traço vira caminho Bézier, com seleção e edição de nós
- Zoom contínuo até 8× pelo Circle Pad, com a tela de cima mostrando o canvas inteiro
- Tela inicial para criar, abrir, duplicar, renomear e apagar desenhos
- Time-lapse de cada desenho
- Imagem de referência carregada do cartão
- Retângulo, elipse e linha por arrasto, com alças para redimensionar
- Preenchimento de caminhos e exportação SVG (só as camadas vetoriais)
- Exportar PNG, salvar projeto com autosave e gravação atômica

## Requisitos

- **Console**: 3DS com firmware modificado (Luma3DS) e o Homebrew Launcher
- **Emulador**: [Azahar](https://azahar-emu.org/) abre o `.3dsx` direto
- **Build**: [devkitPro](https://devkitpro.org/) com `3ds-dev`, mais
  `3ds-libpng` (`pacman -S 3ds-libpng`)

## Compilar

```sh
make
```

No Windows, use o shell MSYS2 que o devkitPro instala — o Git Bash não tem o
`DEVKITPRO` no ambiente:

```sh
/c/devkitPro/msys2/usr/bin/bash.exe -lc 'cd /c/dev/3dsilu && make'
```

Sem o devkitPro instalado, o Docker compila com a imagem oficial. No
PowerShell, na pasta do projeto:

```powershell
docker run --rm -v "${PWD}:/3dsilu" -w /3dsilu devkitpro/devkitarm make
```

## Rodar

Os comandos abaixo são para o PowerShell, na pasta do projeto. Compile antes:

```powershell
C:\devkitPro\msys2\usr\bin\bash.exe -lc 'cd /c/dev/3dsilu && make'
```

### No emulador (Azahar)

```powershell
& 'C:\Program Files\Azahar\azahar.exe' "$PWD\3dsilu.3dsx"
```

Também dá para abrir pelo Azahar em Arquivo → Carregar arquivo. A caneta é o
mouse na tela de baixo (clique, segure e arraste).

Os botões dependem do perfil em Emulação → Configurar → Controles. Com um
perfil de teclado como este:

| 3DS | A | B | X | Y | L | R | Start | Select | D-pad |
|---|---|---|---|---|---|---|---|---|---|
| Tecla | A | S | Z | X | Q | W | M | N | setas |

Se uma tecla não responder, segure um instante em vez de só tocar. Esse perfil
não mapeia o Circle Pad: para o zoom contínuo, mapeie-o em Controles; sem isso,
use `Q` + setas cima/baixo.

O cartão SD do emulador fica em `%APPDATA%\Azahar\sdmc\3dsilu\`.

### No console

**Instalar no menu HOME:** copie `3dsilu.cia` para o cartão SD, abra o FBI no
console, vá em SD, escolha o arquivo e "Install and delete CIA". Para gerar o
`.cia`, baixe `makerom` (3DSGuy/Project_CTR) e `bannertool` e rode, depois do
`make`:

```powershell
powershell -ExecutionPolicy Bypass -File cia\build.ps1 -Tools C:\ferramentas-3ds
```

Troque `C:\ferramentas-3ds` pela pasta onde estão `makerom.exe` e
`bannertool.exe`.

**Sem instalar:**

Exige Luma3DS e Homebrew Launcher. Copie `3dsilu.3dsx` para a pasta `/3ds/`
do cartão, ou envie por wi-fi: aperte Y no Homebrew Launcher e rode

```powershell
C:\devkitPro\tools\bin\3dslink.exe 3dsilu.3dsx
```

Sem o devkitPro, use o `3dslink` da imagem Docker. Do container ele não acha o
console sozinho: troque o IP abaixo pelo que o Homebrew Launcher mostra
depois do Y.

```powershell
docker run --rm -v "${PWD}:/3dsilu" -w /3dsilu devkitpro/devkitarm /opt/devkitpro/tools/bin/3dslink -a 192.168.0.10 3dsilu.3dsx
```

O app ainda não foi testado em um console real.

## Controles

A mão direita segura a stylus, então tudo que se usa a todo momento fica à
esquerda. Os botões abaixo são os padrões; dá para trocar em [Atalhos](#atalhos).

### Atalhos

A tela abre pela engrenagem da tela inicial (ou `B` nela) e pelo item
**Atalhos** do menu do editor. As abas Geral, Desenho, Mover, Nós, Lista e
Início listam cada função com o botão dela. Toque numa função (ou `A`) e
aperte o botão novo; segure `L` junto para um `L` + botão. Toque na tela
cancela. As legendas e as abas da tela de cima passam a mostrar a sua escolha.

| Na tela de atalhos | Ação |
|---|---|
| L / R | troca de aba |
| D-pad | escolhe a função |
| X | deixa a função sem atalho |
| Y (duas vezes) | restaura os padrões |
| B / Start | volta |

- Se o botão já é de outra função do mesmo modo, as duas trocam. Quando a outra
  não pode ficar com o antigo, fica sem atalho, e a tela avisa. Se várias usam
  o botão e alguma ficaria sem nada, a troca é recusada: libere antes.
- **Menu** e **Voltar** sempre têm um botão.
- Fixos: Circle Pad (zoom), `L` + toque (mover a vista), o D-pad que empurra o
  selecionado e anda nas listas, e `A`/`B`/D-pad dentro de menus e janelas.
  `ZL`/`ZR` dão zoom enquanto nenhuma função os usa.
- A escolha fica em `sdmc:/3dsilu/atalhos.cfg`; apagar o arquivo volta ao
  padrão.

### Tela inicial

Lista os desenhos do cartão. Toque numa linha para ver a prévia na tela de
cima; toque de novo para abrir.

| Botão | Ação |
|---|---|
| A | abrir |
| Y | novo (pergunta se é raster ou vetor) |
| L | duplicar |
| Select | renomear |
| X | apagar (pede confirmação) |
| R | time-lapse (A pausa, B sai) |
| Start | fechar o app |
| B | atalhos (também na engrenagem) |

Desenho novo: toque em **Raster** (pixels) ou **Vetor** (curvas editáveis), ou
use D-pad ←/→ e `A`; `B` cancela. A escolha vale para as três camadas, e o menu
ainda troca o tipo de uma camada vazia.

### Zoom

Vale em todos os modos do editor: Circle Pad para cima aproxima, para baixo
afasta, de 1× a 8×. `L` + D-pad cima/baixo (ou `ZL`/`ZR` no New 3DS) pula em
passos de 2×. Para mover a vista, arraste na aba **Mover** ou, em qualquer
ferramenta, segure `L` e arraste. Ela passa da borda do papel até meia tela,
então anda mesmo sem zoom; afastar até o fim recentra.
Na seleção e nos nós, um toque curto em `L` continua sendo a ação própria dele.
A tela de cima mostra sempre o canvas inteiro, com um retângulo na área
ampliada, as abas de ferramenta e, acima delas, os botões do modo atual.

### Abas

A barra de baixo da tela de cima mostra a ferramenta atual. Como essa tela não
tem toque, cada aba traz o botão que leva até ela.

| Aba | Botão | O que faz |
|---|---|---|
| Mover | Y | arrastar anda pela vista; tocar seleciona caminhos |
| Pincel | X | desenha; `X` de novo liga o conta-gotas |
| Borracha | B | apaga; `B` de novo volta ao pincel |
| Formas | A | abre a janela de formas na tela de baixo |

Selecionar vale para caminhos vetoriais: se a camada atual é raster, o app vai
para a vetorial e volta para a sua quando você sai. Num desenho só raster, o
Mover apenas anda pela vista.

Desfazer e refazer pedem `L` + D-pad de propósito: tocar um botão sozinho não
mexe no histórico.

### Desenhando

| Botão | Ação |
|---|---|
| Touch | desenhar |
| D-pad ↑/↓ | tamanho do pincel |
| D-pad ←/→ | trocar de camada |
| L + D-pad ← / → | desfazer / refazer (em todos os modos do editor) |
| B | borracha (em camada vetorial, apaga o caminho tocado) |
| A | janela de formas |
| Select | painel: espessura, cor, opacidade e conta-gotas |
| Y | mover |
| X | pincel; já no pincel, conta-gotas: o próximo toque pega a cor |
| L + Y | lista de elementos |
| Start | menu: salvar, exportar PNG ou SVG, tipo e bloqueio da camada, suavização, atalhos, voltar ao início |

Enquanto a caneta aperta o canvas, um anel mostra a espessura do traço no
tamanho em que ele sai (acompanha o zoom).

**Suavização** (no menu): não, leve (padrão), média ou forte. `A`, toque ou
D-pad ←/→ trocam o nível sem fechar o menu. Quanto mais forte, mais o traço
atrasa atrás da caneta; ao soltar, a ponta vai até onde ela parou. A escolha
fica gravada no cartão.

### Formas

`A` abre a janela: toque em retângulo, elipse ou linha e escolha contorno ou
preenchido. Pelos botões: D-pad ←/→ escolhe, ↑/↓ alterna o preenchimento, `A`
confirma e `B` fecha.

Arraste de um canto ao outro. Segure `R` para travar: quadrado, círculo ou
linha em 45°. Em camada vetorial a forma fica selecionada, com uma caixa e 8
alças; puxe uma alça para redimensionar (`R` mantém a proporção). Em camada
raster ela vira pixels.

### Mover

| Botão | Ação |
|---|---|
| Arrastar | anda pela vista (fora do elemento selecionado) |
| Toque | seleciona; no vazio, tira a seleção |
| Arrastar o selecionado | move o elemento; puxar uma alça redimensiona |
| Tocar de novo no selecionado | edita o traço (modo nós) |
| L + Y | lista de elementos |
| Circle Pad | zoom |
| D-pad | empurra 1 px |
| L / R | espessura |
| Select | painel com os valores do caminho; as mudanças aparecem ao vivo |
| X | apaga |
| A | entra no modo nós |
| Start | liga/desliga transformação (retângulo laranja) |
| B / Y | volta a desenhar |

Com a transformação ligada: D-pad ←/→ gira 5°, ↑/↓ escala 10%, L/R manda
para trás/para a frente. `Select` preenche o caminho (e o fecha)
ou tira o preenchimento.

### Elementos e grupos

`L` + `Y` abre na tela de baixo a lista dos elementos da camada vetorial, o de
cima primeiro. A tela de cima contorna o que está em foco (laranja) e o que
está marcado (verde).

| Botão | Ação |
|---|---|
| Touch | na caixinha marca; na linha põe em foco; tocar de novo escolhe e fecha; o cadeado bloqueia |
| D-pad ↑/↓ | muda o foco |
| A | marca / desmarca |
| D-pad ←/→ | bloqueia / libera os marcados (sem marcados, o em foco) |
| Y | agrupa os marcados |
| Select | desagrupa |
| R / L | sobe / desce o elemento em foco |
| X | apaga os marcados (sem marcados, o em foco) |
| L + D-pad ← / → | desfazer / refazer |
| B | fecha, com o elemento em foco selecionado |

A barra de baixo tem as mesmas ações por toque. Um grupo se comporta como um
elemento só no modo mover: move, redimensiona, gira, muda de cor e espessura e
é apagado junto. Tocar de novo num grupo selecionado edita o traço tocado. A
borracha continua apagando um traço por vez, mesmo dentro de um grupo. Não há
grupo dentro de grupo: agrupar um grupo com outros junta tudo num só.

### Bloqueio

**Camada:** no menu (`Start`), "Bloquear camada N", ou no cadeado do alto da
lista de elementos. Nela não se desenha, apaga, move nem muda o tipo; o Mover
só anda pela vista. A miniatura na tela de cima ganha um cadeado.

**Elemento:** o cadeado da linha na lista, o botão "Bloquear" da barra ou D-pad
←/→. O toque no canvas passa por ele: não é selecionado, arrastado nem apagado,
e a lista não o agrupa, reordena ou apaga. Um grupo bloqueia inteiro.

O desfazer continua valendo: bloquear um elemento é um passo do histórico, e
desfazer também age numa camada bloqueada (o bloqueio dela não entra no
histórico).

### Modo nós

| Botão | Ação |
|---|---|
| **L / R** | **nó anterior / próximo ao longo do caminho** |
| Touch | toca o nó para escolher; arrastar move o nó ou a alça; arrastar fora deles anda pela vista |
| A | pega / solta o nó ou a alça sob o cursor |
| D-pad | empurra 1 px o que está pego |
| Y | canto ⇄ suave no nó atual |
| X | apaga o nó atual |
| Select | insere um nó (sobre um nó: no meio do segmento seguinte) |
| Start | abre / fecha o caminho |
| Circle Pad | zoom |
| B | cancela o arraste; sem arraste, volta à seleção |

O `L`/`R` andando pela sequência de nós existe para dispensar a mira: numa
tela resistiva de 320×240, sem hover e com um toque só, acertar um nó de 5 px
seria a pior parte do app.

## Arquivos

- `source/` — o app
- `MVP.md` — escopo, arquitetura, decisões com o porquê, e o roadmap
- `spike-upload/` — programa mínimo que validou o caminho CPU → textura

## Onde os desenhos ficam

No cartão SD, em `sdmc:/3dsilu/`:

- `<nome>.ilu` — um desenho: as camadas, com os caminhos vetoriais
- `<nome>.tl` — o time-lapse dele, um quadro por ação
- `desenhoNNN.png` e `desenhoNNN.svg` — exportações
- `referencia.png` — se existir, aparece na tela de cima
- `atalhos.cfg` e `suavizacao.cfg` — as suas escolhas
