# 3dsilu

App de ilustração para Nintendo 3DS (homebrew). Camadas raster e vetoriais,
com a tela de baixo inteira dedicada ao desenho e toda a interface na tela de
cima.

**Em construção.** O MVP raster e o vetorial estão funcionando no emulador;
falta testar no console. O que falta do MVP está no [roadmap do MVP](MVP.md#roadmap);
as funcionalidades para chegar perto do Procreate e do Fresco estão no
[ROADMAP.md](ROADMAP.md).

## O que já funciona

- Canvas 320×240 1:1 na tela de baixo. Desenho novo vem com três camadas; cabem
  até 8 no Old 3DS e 16 no New
- Pincéis: o redondo de sempre e mais 15 (lápis, canetas, marcador, aerógrafos,
  carvão, giz, pastel, aquarela, misturar e borrar), com um estúdio para criar
  os seus. Ponta, grão, giro, dispersão, afinamento e resposta à velocidade
- Balde de tinta com limite ajustável, fechamento de frestas e referência na
  imagem inteira
- Borracha por alpha, paleta HSV com opacidade, 16 swatches e conta-gotas
- Desfazer/refazer de pixels, caminhos, nós, máscaras e das operações de camada.
  O histórico guarda até 256 passos, limitado por memória (8 MB no Old 3DS,
  24 MB no New), com spinner quando reassar os caminhos demora
- Suavização de traço em quatro níveis, mais corda e média móvel, e anel
  mostrando a espessura sob a caneta
- Lista de elementos com agrupamento, ordem e exclusão
- Camadas: criar, duplicar, apagar, mesclar, renomear, reordenar, ocultar e
  limpar, com opacidade e 16 modos de mesclagem
- Bloquear alfa, máscara de recorte e máscara de camada
- Bloqueio de camadas e de elementos, gravado com o desenho
- Camada vetorial: o traço vira caminho Bézier, com seleção, giro, edição de nós
  e espessura diferente em cada nó
- Seleção de pixels: retângulo, elipse, laço, pontos e varinha, com somar,
  tirar, cruzar, borda suave, expandir e contrair
- Transformação de pixels: mover, escalar, girar, espelhar, distorcer, deformar
  e liquify
- Zoom contínuo de 0,25× a 8× pelo Circle Pad, com a tela de cima mostrando o canvas inteiro;
  os traços vetoriais continuam nítidos com qualquer pincel
- Tela inicial para criar, abrir, duplicar, renomear e apagar desenhos
- Time-lapse de cada desenho
- Camada de referência: até 8 imagens (PNG ou JPG) no canvas, que se movem,
  redimensionam, giram e espelham, e ficam fora do PNG e do time-lapse
- Retângulo, elipse e linha por arrasto, com alças para redimensionar
- Forma automática (opcional): segurar a caneta no fim do traço o transforma em linha,
  elipse, polígono ou arco
- Simetria (vertical, horizontal, quadrantes e radial), grade quadrada ou
  isométrica e perspectiva de até três pontos de fuga com traço assistido
- Caneta de nós (Bézier) e texto com fontes TrueType
- Preenchimento de caminhos e exportação SVG (só as camadas vetoriais)
- Exportar PNG, salvar projeto com autosave e gravação atômica

## Requisitos

- **Console**: 3DS com firmware modificado (Luma3DS) e o Homebrew Launcher
- **Emulador**: [Azahar](https://azahar-emu.org/) abre o `.3dsx` direto
- **Build**: [Docker Desktop](https://www.docker.com/products/docker-desktop/),
  ou [devkitPro](https://devkitpro.org/) com `3ds-dev`, `3ds-libpng` e
  `3ds-libjpeg-turbo` (`pacman -S 3ds-libpng 3ds-libjpeg-turbo`)

## Preparar

No Windows, uma vez só, na pasta do projeto e com o Docker aberto:

```powershell
powershell -ExecutionPolicy Bypass -File setup.ps1
```

Baixa o `makerom` e o `bannertool` para `ferramentas\` (fora do git), conferindo
o SHA-256 de cada um, e a imagem `devkitpro/devkitarm`. O `bannertool` vem do
fork `Epicpkmn11/bannertool`, porque o repositório original saiu do ar.

## Compilar

Com o Docker:

```powershell
docker run --rm -v "${PWD}:/3dsilu" -w /3dsilu devkitpro/devkitarm make
```

Com o devkitPro:

```sh
make
```

No Windows, use o shell MSYS2 que o devkitPro instala — o Git Bash não tem o
`DEVKITPRO` no ambiente:

```sh
/c/devkitPro/msys2/usr/bin/bash.exe -lc 'cd /c/dev/3dsilu && make'
```

## Testar

Os módulos sem tela (documento, formato de arquivo, desfazer, operações de
camada, composição, seleção, transformação, motor de pincel, balde, guias,
forma automática, texto e limites de memória) têm testes que rodam no PC, com
AddressSanitizer:

```powershell
docker run --rm -v "${PWD}:/3dsilu" -w /3dsilu devkitpro/devkitarm make test
```

O app também roda autotestes ao iniciar.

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
não mapeia o Circle Pad, que é o único jeito de dar zoom e de mudar a espessura
de um nó: mapeie-o em Controles.

O cartão SD do emulador fica em `%APPDATA%\Azahar\sdmc\3dsilu\`.

### No console

**Instalar no menu HOME:** copie `3dsilu.cia` para o cartão SD, abra o FBI no
console, vá em SD, escolha o arquivo e "Install and delete CIA". Para gerar o
`.cia`, depois de [preparar](#preparar) e [compilar](#compilar):

```powershell
powershell -ExecutionPolicy Bypass -File cia\build.ps1
```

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

A caneta faz o trabalho; os botões só trocam de ferramenta e abrem o menu.

| Botão | Ação |
|---|---|
| ← | Mover |
| ↑ | Pincel |
| ↓ | Borracha |
| → | Formas |
| L | abre e fecha o menu na tela de baixo |
| R (segurar) | trava a proporção: quadrado, círculo, linha em 45°, ou a proporção ao redimensionar |
| Circle Pad ↑/↓ | zoom, de 0,25× a 8× |
| Circle Pad ←/→ | espessura do nó escolhido (só na edição de nós) |

As setas são as do D-pad, na mão que não segura a caneta. Na **Caneta**, no
**Texto** e no ajuste das guias, `↓` não troca para a Borracha: conclui o
caminho, cancela o texto ou fecha o ajuste.

A, B, X e Y só agem numa transformação (ver [Seleção](#seleção)); Select, ZL, ZR
e Start não fazem nada no editor. Apertar o botão da ferramenta que já está
ativa não muda nada.

A tela de cima mostra sempre o canvas inteiro, com um retângulo na área
ampliada, e as quatro ferramentas com seus botões.

### Menu (L)

Fica aberto até `L` de novo ou um toque fora dele. As setas fecham e
trocam de ferramenta. **Desfazer** e **Refazer** ficam no alto das quatro abas e
não fecham o menu; é o único lugar onde eles estão.

| Aba | O que tem |
|---|---|
| Ferramenta | **Pincel** e **Balde**, tamanho (toque no número para digitar), opacidade, cor (o quadro abre o painel completo), conta-gotas, seis cores prontas, suavização, tipo de forma, contorno/preenchida e **Seleção** |
| Camadas | a lista de camadas, na tela de baixo inteira (ver [Camadas](#camadas)) |
| Criar | **Caneta**, **Texto**, forma automática (**Forma auto**), simetria, grade, perspectiva e ajuste das guias |
| Arquivo | salvar projeto, exportar PNG, exportar SVG, voltar ao início |

**Suavização:** não, leve (padrão), média ou forte. Quanto mais forte, mais o
traço atrasa atrás da caneta; ao soltar, a ponta vai até onde ela parou.
**Mais** abre dois ajustes que se somam a ela: **Corda** (0 a 24 px: a ponta só
anda quando a caneta se afasta mais que isso) e **Média** (das últimas 1 a 12
amostras, para tremor fino).

### Desenhando

Enquanto a caneta aperta o canvas, um anel mostra a espessura do traço no
tamanho em que ele sai (acompanha o zoom). Na camada vetorial, a Borracha apaga
o caminho tocado.

### Zoom

O Circle Pad vai de 0,25× a 8×. Em 1× o zoom para e o papel volta ao lugar:
solte e empurre de novo para seguir. Abaixo de 1× o papel fica menor que a tela,
com folga em volta para chegar às bordas.

Com zoom, o que está em camada vetorial é redesenhado das curvas na resolução da
tela, com o pincel, a opacidade, a máscara e o modo de cada camada. A imagem
nítida sai assim que a vista para. Enquanto ela anda, aparece uma versão rápida,
em que traços com textura ou transparência ficam em pixels. Enquanto a caneta
desenha, só o traço novo aparece em pixels.

Continuam na resolução do canvas as camadas raster, as imagens de referência, o
grão dos pincéis (a borda fica nítida e a textura cresce junto) e o PNG
exportado.

### Pincéis

Menu (`L`), aba **Ferramenta**, o botão com o nome do pincel. A lista mostra um
traço de cada um; tocar escolhe, e tocar de novo no escolhido (ou **Editar**)
abre o estúdio. A **Borracha** tem o próprio pincel: abra a lista com ela ativa.

No estúdio, a metade de cima da tela de baixo é para rabiscar, e a de baixo tem
as abas **Forma**, **Traço**, **Grão**, **Dinâmica** e **Mistura**. A tela de
cima mostra a ponta, o grão e um traço de referência. A mudança já vale no
desenho, até você escolher outro pincel. **Novo** grava como pincel seu,
**Salvar** regrava um seu e **Apagar**, na lista, o remove. Os embutidos não se
alteram. Cabem 27 na lista.

- **Velocidade:** muda a espessura ou a força conforme a pressa da caneta
  (o Nanquim afina quando corre). A faixa ainda precisa ser calibrada no console.
- **Misturar** e **Borrar** arrastam a tinta que está embaixo. Só em camada
  raster.
- **Aquarela:** acumula devagar, tem grão e escurece a borda quando a caneta
  sai.
- As **Formas** usam o pincel escolhido, sem o que depende do gesto
  (velocidade, afinamento e borrar).
- Em **camada vetorial** o caminho guarda o pincel e é redesenhado com ele. No
  SVG sai um traço simples, e o app avisa.

Para fazer um à mão, ponha em `sdmc:/3dsilu/pinceis/` um `.txt` de linhas
`chave=valor` (os embutidos, em `romfs/pinceis/`, servem de modelo). Pontas
(`ponta-*.png`) e grãos (`grao-*.png`) são PNGs em cinza de até 128×128.

### Balde

Menu (`L`), aba **Ferramenta**, **Balde**. Um toque preenche com a cor e a
opacidade do pincel; arrastar para os lados antes de soltar muda o limite e
refaz o preenchimento na hora. Respeita a seleção e o alfa bloqueado, e só
pinta em camada raster.

| Botão | Ação |
|---|---|
| **Lê camada** / **Lê tudo** | onde procurar as bordas. Com **tudo**, dá para pintar numa camada abaixo da linha |
| **Frestas** | não vaza por aberturas de até esse tamanho (0 a 4) |
| **Expandir** | entra 1 ou 2 px por baixo da borda suave da linha |
| **Limite** | o quanto uma cor pode diferir da tocada |

### Camadas

A aba ocupa a tela de baixo; a seta no alto fecha. A de cima de todas é a
primeira da lista, e a barra de rolagem aparece a partir da quinta.

| Toque | Ação |
|---|---|
| Miniatura ou nome | escolhe a camada |
| Nome da camada já escolhida | abre as opções |
| Miniatura da máscara | passa a pintar na máscara |
| Olho, cadeado | oculta, bloqueia |
| Arrastar a linha, **Subir**, **Descer** | muda a ordem |
| Barra | opacidade da camada escolhida |
| **Raster**, **Vetor** | camada nova acima da escolhida |
| **Refer.** | as imagens de referência (ver [Camada de referência](#camada-de-referência)) |
| **Duplicar**, **Apagar** | a escolhida |
| **Mesclar** | junta a escolhida com a de baixo |
| **Opções** | modo de mesclagem, bloquear alfa, recorte, máscara, renomear, limpar, trocar raster/vetor (só vazia) e lista de elementos |

Criar, apagar, mesclar, reordenar e mudar qualquer ajuste de uma camada são
passos do desfazer. A tela de cima mostra até seis camadas, com a escolhida
sempre à vista.

Camada oculta não aparece, não sai no PNG, no SVG nem no time-lapse, e não
recebe traço.

**Mesclar:** duas vetoriais sem opacidade, modo ou máscara continuam vetoriais,
com as curvas juntas. Nos outros casos o resultado é raster, e o app avisa
quando curvas viraram pixels. Se a camada de baixo tem um modo diferente de
normal, a aparência pode mudar um pouco.

**Modos de mesclagem:** normal, multiplicar, tela, sobrepor, escurecer,
clarear, adição, diferença, luz suave, luz forte, superexposição e subexposição
de cor, matiz, saturação, cor e luminosidade. Com algum modo diferente de
normal, o desenho inteiro é composto na CPU.

**Bloquear alfa:** o pincel só troca a cor do que já está pintado. Só em camada
raster.

**Recorte:** a camada só aparece onde a primeira camada sem recorte abaixo dela
tem tinta. Na lista ela fica recuada, com uma seta.

**Máscara:** esconde partes da camada sem apagá-las. Criada nas opções, já fica
como alvo da pintura: o **Pincel** esconde, a **Borracha** mostra, a cor é
ignorada e a opacidade do pincel dá os meios-tons. As **Formas** também pintam
nela. Para voltar a pintar a camada, toque a miniatura dela. Nas opções,
**Aplicar** assa a máscara na camada (uma vetorial vira raster), **Inverter**
troca o que aparece e **Tirar** apaga só a máscara.

No SVG, a camada vetorial leva a opacidade, o modo (`mix-blend-mode`) e a
máscara e o recorte como `<mask>` com imagem embutida.

### Camada de referência

Uma camada só para as imagens que você usa de modelo ou para decalcar. Copie
arquivos PNG ou JPG para `sdmc:/3dsilu/referencias/`, abra a aba **Camadas** e
toque **Refer.**: a primeira vez cria a camada, embaixo de todas, e abre a lista
de imagens. Toque num nome para ver na tela de cima; toque de novo, ou em
**Adicionar ao desenho**, para colocar. Cabem 8 imagens por desenho.

| Gesto | Ação |
|---|---|
| Tocar numa imagem | escolhe |
| Arrastar a imagem | move |
| Puxar um quadrado da caixa | redimensiona, sem distorcer |
| Puxar a bolinha acima da caixa | gira (`R` trava de 15 em 15 graus) |
| Arrastar fora das imagens | anda pela vista, com zoom |

A barra de baixo tem **Adicionar**, **Remover**, **Espelhar**, **P/ cima** (na
frente das outras imagens), a opacidade da camada (100, 75, 50 e 25%) e
**Concluir**. `↓` também conclui, e o app volta para a camada em que você
desenhava. Para ajustar de novo, toque **Refer.**, ou escolha a camada e aperte
`←`.

As imagens aparecem na tela e nas miniaturas, e o conta-gotas pega a cor delas.
Elas **não entram no time-lapse nem no PNG exportado**, e o balde, o borrar e a
varinha em **Tudo** não as enxergam. Não se pinta na camada: ela só guarda imagens. Mover,
redimensionar, adicionar e remover são passos do desfazer, e a camada se
reordena, oculta e bloqueia como as outras.

O desenho guarda o nome do arquivo e onde a imagem está, não os pixels. Se o
arquivo sair do cartão, aparece um quadriculado no lugar, e a imagem volta
quando o arquivo voltar. Imagens grandes são reduzidas para até 512 px de lado.
PNG acima de 4 megapixels não abre, e a rotação gravada pela câmera (EXIF) não é
aplicada.

### Seleção

Menu (`L`), aba **Ferramenta**, **Seleção**. A barra de baixo escolhe o
formato; as setas ou **Fechar** saem da ferramenta e a seleção continua
valendo.

| Botão | Gesto |
|---|---|
| **Ret.**, **Elipse** | arraste de um canto ao outro (`R` trava a proporção) |
| **Laço** | contorne à mão livre |
| **Pontos** | toque cada vértice; tocar perto do primeiro, ou **Fechar**, termina |
| **Varinha** | toque numa cor. A linha de cima tem o limite, **Contíguo**/**Global** e **Camada**/**Tudo** (a imagem inteira) |
| **Nova**, **Somar**, **Tirar**, **Cruzar** | o que o próximo desenho faz com a seleção atual |

Em **Nova**, um toque com retângulo, elipse ou laço desmarca. O contorno
tracejado aparece enquanto houver seleção, e o **Pincel**, a **Borracha** e a
pintura na máscara só pegam dentro dela. Traços vetoriais não são recortados.
Selecionar, e cada mudança na seleção, são passos do desfazer.

**Ações** abre: **Inverter**, **Apagar**, **Preencher** (cor e opacidade do
pincel), **Desmarcar**, **Copiar** e **Recortar** (viram uma camada nova),
**Suavizar**, **Expandir**, **Contrair** (do tamanho em **Passo**, de 1 a
16 px), **Tudo**, e as transformações abaixo. Sem seleção, apagar, preencher,
copiar, recortar e transformar valem para a camada inteira.

**Transformar**, **Distorcer** e **Deformar** levantam os pixels selecionados:

| Modo | O que se arrasta |
|---|---|
| **Livre** | as oito alças e a bolinha de girar (`R` mantém a proporção, ou gira de 15 em 15°) |
| **Distor.** | os quatro cantos |
| **Deform.** | os dezesseis pontos de uma malha |

Arrastar dentro move, fora anda pela vista, e X, B, Y e A movem 1 px (cima, baixo,
esquerda e direita). A barra tem
também **Esp. H**, **Esp. V**, **90°**, **Cancelar** e **Aplicar**. Trocar de
ferramenta ou abrir o menu aplica.

**Liquify** empurra os pixels com a caneta: **Puxar**, **Girar D**, **Girar E**,
**Apertar**, **Inflar** e **Repor** (devolve ao original), com o tamanho na
linha de cima.

Apagar, preencher, recortar, transformar e liquify pedem camada raster, visível,
destravada e sem alfa bloqueado (**Preencher** aceita o alfa bloqueado).

### Formas

`→` abre a janela: toque em retângulo, elipse ou linha e escolha contorno ou
preenchido. Arraste de um canto ao outro; segure `R` para travar a proporção.

Em camada vetorial a forma fica selecionada, no Mover; `→` volta direto a
desenhar a mesma forma. Para trocar de forma, use a aba **Ferramenta** do menu.
Em camada raster ela vira pixels.

### Forma automática

Vem desligada; ligue em **Forma auto**, na aba **Criar**. Com o **Pincel**, pare a caneta no fim do traço sem tirá-la da tela: depois de
0,4 s o rabisco vira linha, círculo ou elipse, triângulo, quadrilátero, arco ou
polilinha, e o nome aparece na tela de cima. Ainda segurando, arraste para mudar
o tamanho e girar; `R` força círculo, quadrado, triângulo equilátero ou linha em
45°. Em camada vetorial sai um caminho comum, editável; na raster, a forma é
pintada com o pincel escolhido. Não vale para a Borracha, **Misturar** e
**Borrar**.

### Simetria

Aba **Criar**: **Vert**, **Horiz**, **Quad** ou **Radial** (de 2 a 12 setores).
Pincel, Borracha na camada raster, Formas, forma automática e Caneta repetem o
que você faz. Texto, balde e a Borracha vetorial não. O centro se move em
**Ajustar**.

Em camada vetorial as cópias entram junto, num grupo. Com **Espelho vivo**
(ligado de início), editar os nós de uma delas mexe em todas; **Separar** acaba
com isso.

### Grade e perspectiva

**Grade** quadrada (**Quad**) ou isométrica (**Isom**), de 4 a 64 px. Com
**Encaixar**, os pontos das Formas, da Caneta, da forma automática, dos nós
arrastados e do centro de simetria vão para o cruzamento a até 4 px.

**Perspec.** liga 1, 2 ou 3 pontos de fuga. Com **Assistir**, os primeiros 8 px
do traço escolhem a direção (um ponto de fuga, horizontal ou vertical) e o
resto segue reto nela. Um botão **Assistir** no canto da tela de baixo liga e
desliga sem abrir o menu.

**Ajustar** afasta o desenho: arraste os pontos de fuga (podem ficar fora do
canvas) e o centro de simetria; arraste no vazio para andar e use o Circle Pad
para o zoom. A barra tem **Centralizar**, **Assistir** e **Concluir**. As guias
são gravadas com o desenho e não saem no PNG nem no SVG.

### Caneta

Aba **Criar**, **Caneta**. Um toque põe um nó de quina; tocar e arrastar põe um
nó liso e puxa as alças. Tocar no primeiro nó fecha o caminho. **Fechar**,
**Concluir** ou `↓` terminam, **Apagar nó** tira o último e **Sair** conclui e
deixa a ferramenta. Enquanto o caminho está aberto, cada nó é um passo do
desfazer; terminado, o caminho inteiro é um passo só. Em camada raster ele vira
pixels.

### Texto

Aba **Criar**, **Texto**: o teclado abre (até 100 letras, várias linhas) e o
texto aparece no meio da vista. Arraste para posicionar; a barra de baixo tem
**Fonte**, **A -**/**A +**, o alinhamento, **Editar**, **Cor**, o espaço entre
letras e entre linhas, **Cancelar** e **Colocar**. `↓` cancela; trocar de
ferramenta ou abrir o menu coloca.

Em camada vetorial cada letra vira um caminho preenchido, e o texto é um grupo
que se move, escala e gira junto; escolher uma espessura em **Cor** dá contorno
a ele. Na raster ele vira pixels de borda suave. Depois de colocado não dá para
reescrever.

Vêm três fontes (sem serifa, serifada e monoespaçada, da família DejaVu). Para
usar outras, copie arquivos `.ttf` de até 3 MB para `sdmc:/3dsilu/fontes/`. Use
só fontes de origem confiável: o leitor de fontes não se protege de arquivo
malformado de propósito.

### Mover

| Gesto | Ação |
|---|---|
| Arrastar | anda pela vista (fora do elemento selecionado) |
| Toque | seleciona; no vazio, tira a seleção |
| Arrastar o selecionado | move o elemento |
| Puxar um quadrado da caixa | redimensiona (`R` mantém a proporção) |
| Puxar a bolinha acima da caixa | gira |
| Tocar de novo no selecionado | edita o traço |

Com algo selecionado aparece a barra: **Nós**, **Cor** (painel com cor,
espessura e opacidade do elemento), **Encher**, **Descer**, **Subir**,
**Separar** (desfaz o grupo), **Travar** e **Apagar**.

A vista só anda no Mover. Selecionar vale para caminhos vetoriais: se a camada
atual é raster, o app vai para a vetorial e volta para a sua quando você sai.
Num desenho só raster, o Mover apenas anda pela vista. Com a camada de
referência escolhida, o Mover ajusta as imagens dela.

### Edição de nós

Toque num nó para escolher; arraste o nó ou uma das alças dele. Arrastar fora
deles anda pela vista. A barra tem **Canto/curva**, **Inserir** (no meio do
trecho seguinte ao nó), **Apagar**, **Abrir/fechar** e **Voltar**.

**Espessura por nó:** com um nó escolhido, empurre o Circle Pad para a direita
para engrossar e para a esquerda para afinar, de 1 a 64 px. Um toque muda 1 px;
segurando, corre. Entre dois nós a espessura varia aos poucos. Mudar a espessura
do elemento inteiro (botão **Cor**) mantém a proporção entre os nós. No SVG, o
traço de espessura variável sai como forma preenchida.

### Elementos e grupos

Menu, aba **Camadas**, **Opções**, **Elementos**: a lista da camada vetorial,
o de cima primeiro. A tela de cima contorna o que está em foco (laranja) e o que está
marcado (verde).

A caixinha marca; tocar na linha põe em foco, e tocar de novo escolhe e fecha.
Arrastar a linha muda a ordem; na beirada, a lista rola.
O cadeado da linha bloqueia o elemento. A barra de baixo agrupa, separa, sobe,
desce, bloqueia e apaga os marcados (sem marcados, o em foco). As setas do alto
rolam a lista.

Um grupo se comporta como um elemento só no Mover: move, redimensiona, gira,
muda de cor e espessura e é apagado junto. Tocar de novo num grupo selecionado
edita o traço tocado. A Borracha continua apagando um traço por vez, mesmo
dentro de um grupo. Não há grupo dentro de grupo: agrupar um grupo com outros
junta tudo num só.

### Bloqueio

**Camada:** o cadeado na aba **Camadas** do menu ou no alto da lista de
elementos. Nela não se desenha, apaga, move, mescla, mexe na máscara nem muda o
tipo; o Mover só anda pela vista. A miniatura na tela de cima ganha um cadeado.

**Elemento:** **Travar** na barra da seleção, ou o cadeado e o botão da lista. O
toque no canvas passa por ele: não é selecionado, arrastado nem apagado, e a
lista não o agrupa, reordena ou apaga. Um grupo bloqueia inteiro. Para liberar,
use a lista.

O desfazer continua valendo: bloquear um elemento é um passo do histórico, e
desfazer também age numa camada bloqueada.

### Tela inicial

Lista os desenhos do cartão. Toque numa linha para ver a prévia na tela de
cima; toque de novo, ou aperte `→`, para abrir. A barra de baixo cria, abre,
duplica, renomeia, apaga, passa o time-lapse (`→` pausa, `↓` sai) e rola a
lista. `↓` cancela as janelas e `Start` fecha o app.

Desenho novo: toque em **Raster** (pixels) ou **Vetor** (curvas editáveis). A
escolha vale para as três camadas iniciais; a aba **Camadas** cria de qualquer
tipo e troca o de uma camada vazia.

## Arquivos

- `source/` — o app
- `romfs/` — os pincéis embutidos, gerados por `node scripts/gerar-pinceis.js`,
  e as fontes DejaVu, com a licença delas
- `testes/` — testes do PC e desenhos de exemplo no formato antigo
- `ROADMAP.md` — funcionalidades a caminho, por fase
- `MVP.md` — escopo, arquitetura, decisões com o porquê, e o roadmap
- `spike-upload/` — programa mínimo que validou o caminho CPU → textura

## Onde os desenhos ficam

No cartão SD, em `sdmc:/3dsilu/`:

- `<nome>.ilu` — um desenho: as camadas, com caminhos vetoriais e
  máscaras, e as guias. O formato atual é o 2; desenhos do formato 1 abrem normalmente e passam para o 2 ao
  salvar, e aí versões antigas do app não os abrem mais. A seleção não é
  gravada. Uma versão do app anterior à aba **Criar** ignora as guias e
  desenha o texto vetorial com um contorno fino e sem os furos das letras. Uma
  versão sem a camada de referência abre o desenho sem as imagens, e as perde
  ao salvar
- `<nome>.tl` — o time-lapse dele, um quadro por ação
- `desenhoNNN.png` e `desenhoNNN.svg` — exportações
- `referencia.png` — se existir, aparece na tela de cima e entra na lista da
  camada de referência
- `referencias/` — as imagens da camada de referência. Renomear ou apagar uma
  deixa o quadriculado nos desenhos que a usam
- `suavizacao.cfg` — a suavização, a corda, a média e a **Forma auto** escolhidos
- `fontes/` — as suas fontes `.ttf`
- `pinceis/` — os seus pincéis e as imagens deles
