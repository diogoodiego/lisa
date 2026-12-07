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
- Desfazer/refazer em 16 passos, com três naturezas (pixels, caminhos, nós)
- Camada vetorial: o traço vira caminho Bézier, com seleção e edição de nós
- Zoom até 8× na tela de baixo, com a de cima mostrando o canvas inteiro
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
não mapeia o Circle Pad; para mover a vista, segure `Q` e arraste o mouse.

O cartão SD do emulador fica em `%APPDATA%\Azahar\sdmc\3dsilu\`.

### No console

**Instalar no menu HOME:** copie `3dsilu.cia` para o cartão SD, abra o FBI no
console, vá em SD, escolha o arquivo e "Install and delete CIA". Para gerar o
`.cia`, baixe `makerom` (3DSGuy/Project_CTR) e `bannertool` e rode, depois do
`make`:

```powershell
powershell -ExecutionPolicy Bypass -File ciauild.ps1 -Tools <pasta das ferramentas>
```

**Sem instalar:**

Exige Luma3DS e Homebrew Launcher. Copie `3dsilu.3dsx` para a pasta `/3ds/`
do cartão, ou envie por wi-fi: aperte Y no Homebrew Launcher e rode

```powershell
C:\devkitPro\tools\bin\3dslink.exe 3dsilu.3dsx
```

O app ainda não foi testado em um console real.

## Controles

A mão direita segura a stylus, então tudo que se usa a todo momento fica à
esquerda.

### Tela inicial

Lista os desenhos do cartão. Toque numa linha para ver a prévia na tela de
cima; toque de novo para abrir.

| Botão | Ação |
|---|---|
| A | abrir |
| Y | novo |
| L | duplicar |
| Select | renomear |
| X | apagar (pede confirmação) |
| R | time-lapse (A pausa, B sai) |
| Start | fechar o app |

### Zoom

Vale em todos os modos do editor: segure `L` e use o D-pad cima/baixo (ou
`ZL`/`ZR` no New 3DS), até 8×. Para mover a vista, segure `L` e arraste na
tela; ao desenhar, o Circle Pad também move. Na seleção e nos nós, a vista
segue o cursor, e um toque curto em `L` continua sendo a ação própria dele.
A tela de cima mostra sempre o canvas inteiro, com um retângulo na área
ampliada, e uma barra com os botões do modo atual.

Desfazer e refazer pedem `L` + D-pad de propósito: tocar um botão sozinho não
mexe no histórico.

### Desenhando

| Botão | Ação |
|---|---|
| Touch | desenhar |
| D-pad ↑/↓ | tamanho do pincel |
| D-pad ←/→ | trocar de camada |
| L + D-pad ← / → | desfazer / refazer (em todos os modos do editor) |
| B | borracha (em camada vetorial, apaga o caminho tocado); com forma ativa, preenchida ou só contorno |
| A | ferramenta: pincel, retângulo, elipse, linha |
| Select | painel: espessura, cor, opacidade e conta-gotas |
| Y | modo seleção (só em camada vetorial) |
| X | conta-gotas: o próximo toque pega a cor |
| Start | menu: salvar, exportar PNG ou SVG, tipo da camada, voltar ao início |

### Formas

Arraste de um canto ao outro. Segure `R` para travar: quadrado, círculo ou
linha em 45°. Em camada vetorial a forma fica selecionada, com uma caixa e 8
alças; puxe uma alça para redimensionar (`R` mantém a proporção). Em camada
raster ela vira pixels.

### Modo seleção

| Botão | Ação |
|---|---|
| Touch | seleciona; arrastar move o caminho |
| Circle Pad | cursor fino |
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

### Modo nós

| Botão | Ação |
|---|---|
| **L / R** | **nó anterior / próximo ao longo do caminho** |
| A | pega / solta o nó ou a alça sob o cursor |
| D-pad | empurra 1 px o que está pego |
| Y | canto ⇄ suave no nó atual |
| X | apaga o nó atual |
| Select | insere um nó (sobre um nó: no meio do segmento seguinte) |
| Start | abre / fecha o caminho |
| Circle Pad | cursor fino |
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
