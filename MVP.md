# 3dsilu — escopo do MVP e arquitetura

## Decisão que encolhe tudo

A tela de baixo tem 320×240. **O canvas também: 320×240, 1:1, sem zoom e sem
pan.** Isso elimina de uma vez tiles, viewport, mapeamento de coordenadas e
undo por tile.

Com esse tamanho, os limites de hardware da análise inicial deixam de ser
problema:

| Item | Custo |
|---|---|
| Camada em RGBA8 linear (320×240) | 300 KB |
| Textura na GPU (512×256 POT, sobra ignorada) | 512 KB |
| 3 camadas (RAM + VRAM) | ~2,5 MB (VRAM do 3DS: 6 MB) |
| Undo: 16 entradas | < 1 MB típico, teto de 4 MB |
| 500 caminhos × 20 nós × 14 B | ~140 KB |
| Cache base da camada vetorial em edição | 300 KB |

Os 4 MB por camada que assustavam só aparecem num canvas de 1024×1024. Esse é
o próximo app, não este.

## Vetores com nós: o que isso muda

Com edição de nós no escopo, **a representação é Bézier cúbico desde o
primeiro arquivo gravado, não polyline.** Guardar polyline e converter depois
custaria o mesmo ajuste de curva mais uma migração de formato — e migrar
desenhos que alguém já salvou é a pior dívida possível num app de desenho.

Isso reposiciona o produto: deixa de ser um caderno de esboço com vetores e
passa a ser **um app de line art vetorial com uma camada raster de rascunho por
baixo**. A camada raster continua ganhando o lugar dela (o esboço sujo embaixo
do traço limpo), e ela já está pronta no plano. Se o tempo apertar, o corte
natural é raster virar **uma** camada de rascunho travada em vez de duas
editáveis.

O que não entra nem assim:

- **Pen tool** (colocar nós por cliques). Desenhar à mão com a stylus e depois
  limpar os nós cobre o caso de uso, e numa tela de toque talvez seja melhor
  que um pen tool. Gatilho para construir: se na prática limpar o traço à mão
  der mais trabalho que colocar nó por nó.
- Operações booleanas, espessura variável ao longo do caminho, remoção de nó
  que preserva a forma (ver "Editar nós").

**Custo honesto:** o MVP raster era algumas semanas de noites. Com vetor
editável e editor de nós, isto é um projeto de meses. O editor de nós é o maior
pedaço único do app — maior que o pincel, as camadas e o undo somados.

## Diferencial: a tela de baixo é só tela

Zero UI sobre o canvas. **Toda a interface vive na tela de cima**, que é fixa e
sempre visível:

- swatch da cor atual + valores HSV
- círculo do pincel no tamanho real (sem adivinhação)
- pilha de camadas com thumbnail e qual está ativa
- profundidade do undo
- **slot de referência**: carrega um PNG do SD e mostra ao lado. É o que
  diferencia de verdade de um app de desenho genérico, e custa quase nada
  (o decoder de PNG já entra para exportar).
- **em modo seleção e em modo nós, vira lupa**: a região em volta do cursor a
  4×, com o nó ou a alça sob ele realçada, e o tipo do nó (canto ou suave).
  É o que resolve a tela resistiva não ter hover — você vê o que vai agarrar
  antes de agarrar — e o renderizador já está pronto: é a mesma textura
  desenhada com outro quad e outras texcoords.

## Mapa de botões (a mão direita segura a stylus)

Tudo que se usa a todo momento fica à **esquerda**:

| Controle | Ação |
|---|---|
| Touch | desenhar |
| D-pad ↑/↓ | tamanho do pincel |
| D-pad ←/→ | trocar camada |
| L | desfazer |
| R | refazer |
| Select | paleta (modal cobre a tela de baixo) |
| Start | menu: salvar / exportar PNG+SVG / sair |
| Y | alterna desenhar ⇄ selecionar |
| Circle Pad | livre (reservado para pan quando houver zoom) |

A paleta precisa ser modal na tela de baixo porque a tela de cima não é
sensível ao toque.

O `Y` é desconfortável com a stylus na mão — e é exatamente por isso que serve:
trocar de modo é raro. A regra é frequência, não conforto.

### Modo seleção

Aqui a stylus não está desenhando, então os botões da direita ficam livres:

| Controle | Ação |
|---|---|
| Touch | seleciona o caminho mais próximo (ou arrasta o já selecionado) |
| Circle Pad | cursor fino, com a lupa na tela de cima |
| D-pad | empurra a seleção 1 px |
| A | entra em modo nós no caminho selecionado |
| B | desseleciona / volta a desenhar |
| X | apaga o caminho selecionado |
| L / R | espessura do caminho selecionado |
| Select | cor do caminho selecionado |

### Modo nós

| Controle | Ação |
|---|---|
| **L / R** | **nó anterior / próximo ao longo do caminho** |
| Circle Pad | move o cursor fino (acumula sub-pixel) |
| Touch | joga o cursor para perto do toque (aproximação grosseira) |
| A | pega / solta o nó ou a alça sob o cursor |
| D-pad | empurra o que está pego, 1 px (segurar repete) |
| X | apaga o nó sob o cursor |
| Y | alterna canto ⇄ suave no nó sob o cursor |
| B | cancela o arraste; sem arraste, volta ao modo seleção |
| Start | menu: adicionar nó no cursor, fechar/abrir caminho, quebrar alça |

**O `L`/`R` é a ideia que faz o modo nós funcionar numa tela de 320×240.**
Andar de nó em nó pela sequência do caminho elimina a mira: para a maioria das
edições você nunca tenta acertar um alvo de 5 px, só anda até ele e empurra com
o D-pad. A stylus serve para aproximação grosseira, o Circle Pad para precisão,
a lupa para ver. O toque direto nunca é o caminho principal.

## Escopo

Canvas 320×240, 3 camadas, blend só `normal`. Cada camada é **raster ou
vetorial**, escolhido na criação.

Comum às duas:

1. Pincel redondo, dureza fixa, tamanho 1–32 px.
2. Paleta: 16 swatches fixos + sliders HSV.
3. Desfazer/refazer, 16 passos.
4. Salvar/carregar projeto em `sdmc:/3dsilu/`.
5. Exportar PNG achatado.
6. Autosave ao sair e no HOME (o APT pode suspender o app a qualquer momento).

Camada raster:

7. Borracha = o mesmo pincel subtraindo alpha.

Camada vetorial:

8. Cada traço desenhado entra como caminho Bézier (decimação + ajuste), com
   espessura e cor próprias.
9. Selecionar por toque, mover, escalar, rotacionar, apagar, reordenar
   (frente/trás), trocar cor e espessura.
10. **Editar nós**: mover nó, mover alça, canto ⇄ suave, quebrar alça,
    adicionar nó sobre um segmento, apagar nó, abrir/fechar caminho.
11. Caminho fechado com preenchimento (scanline even-odd).
12. Exportar SVG.

Escalar um caminho **não** escala a espessura: ela é largura de traço em px de
canvas, que é o que se quer em line art.

**Fora:** pen tool, operações booleanas, espessura variável, remoção de nó que
preserva a forma, zoom, pan, canvas grande, tiles, modos de mesclagem,
espessura por velocidade, estabilização de traço, 3D estereoscópico, animação,
mais de 3 camadas, pincéis personalizados.

## Arquitetura

### Camadas: CPU é a fonte da verdade

```
layer[i].kind    -> RASTER | VECTOR
layer[i].px      -> buffer linear RGBA8 em linearAlloc (320×240)
layer[i].tex     -> C3D_Tex 512×256, só para exibir
layer[i].paths   -> só em VECTOR: a verdade da camada; px passa a ser cache
```

Numa camada raster, `px` é a verdade. Numa camada vetorial, a verdade são os
`paths` e `px` é o resultado assado deles. **Essa é a laziness central da parte
vetorial: ela se assa no mesmo buffer RGBA8 que a raster.** A composição na
GPU, o display transfer, os thumbnails e a exportação de PNG não mudam nem uma
linha — nada acima da camada sabe que vetor existe.

Loop por frame:

1. ler o touch, acumular stamps no buffer **da CPU** da camada ativa
2. `GSPGPU_FlushDataCache` + display transfer linear→tiled da camada ativa
   para a textura dela, inteira (183 us: não compensa rastrear rect sujo)
3. desenhar as 3 texturas como quads com alpha blend (a GPU compõe de graça),
   na tela de baixo e nos thumbnails de cima

Por que a CPU e não um pincel na GPU: pintar na GPU exige render-to-texture,
blend func customizada para a borracha e destiling na exportação. Pintando na
CPU, a exportação é um `memcpy` e o undo é um `memcpy`. O custo é um laço de
pixels — e a conta fecha: um stamp de raio 16 são ~800 px; mesmo 50 stamps por
frame dão 40 k blends, ~2 ms a 268 MHz com ponto fixo. Medir com
`svcGetSystemTick` e só então pensar em GPU.

### Caminho: Bézier cúbico em 1/8 de pixel

```c
typedef struct {
  i16 x, y;        // posição, em 1/8 px
  i16 ix, iy;      // alça de entrada, relativa ao nó
  i16 ox, oy;      // alça de saída, relativa
  u8  smooth;      // alças espelhadas
} Node;            // 13 B, 14 com padding

typedef struct {
  Node *n;
  u16   count;
  u8    width;     // px de canvas, não escala com o caminho
  u32   rgba;
  bool  closed;
} Path;
```

Duas decisões dentro disso:

**Alças relativas ao nó.** Mover um nó fica O(1) e não mexe nas alças — que é o
comportamento certo e sai de graça.

**Coordenadas em 1/8 px.** É um `<<3` na captura e um `>>3` no desenho, custo
zero, e paga duas coisas: o nudge do D-pad e do Circle Pad pode ser mais fino
que um pixel, e quando o zoom chegar as curvas não ficam serradas. É a única
"preparação para o futuro" do documento, e entra porque o que ela evita é uma
migração de formato — não código.

### Captura: decimar, depois ajustar

O traço da stylus chega como ~60 pontos por segundo. Virar caminho editável em
dois passos, ambos de livro:

1. **Ramer–Douglas–Peucker**, tolerância ~1,5 px: joga fora os pontos que não
   mudam o traço e deixa nós onde a direção muda. ~25 linhas. A tolerância é o
   botão de "suavizar" que o usuário vai querer ajustar.
2. **Catmull-Rom → Bézier** para as alças: no nó `i`, saída `= (p[i+1] -
   p[i-1]) / 6` e entrada `= -saída`. ~10 linhas, curva suave passando pelos
   pontos que sobraram. Onde o ângulo de virada passa de um limite, marca o nó
   como canto e zera as alças — é o que mantém quina quadrada em quina.

O ajuste de Schneider (Graphics Gems) daria menos nós pela mesma forma, e são
~150 linhas. Não entra agora: fica como comando "simplificar" se a contagem de
nós incomodar na prática.

> shortcut: RDP + Catmull-Rom gera mais nós que um ajuste de verdade. Trocar
> por Schneider quando um traço normal passar de ~30 nós.

### Assar: achatar e stampar

Assar um caminho é achatar cada segmento cúbico em linhas (de Casteljau, passos
`clamp(corda/3, 4, 24)`) e rodar **o mesmo laço de stamps do pincel raster**
pela polyline resultante, com o mesmo espaçamento `max(1, width/4)`. O código
do pincel não muda; muda só de onde vêm os pontos.

**O custo de reassar é o único problema de desempenho real.** Pior caso — 500
caminhos, espessura 32 — são ~10 M blends, ~150 ms a 268 MHz. Em line art de
verdade (espessura 4–8) fica em ~20–30 ms. Aceitável como engasgo pontual,
inviável por frame enquanto se arrasta.

Solução: durante seleção ou edição de nós, manter **dois** buffers:

```
base  -> a camada assada SEM o caminho em edição  (recalculado 1× ao entrar)
px    -> base + o caminho em edição, assado ao vivo
```

Por frame de arraste: `memcpy` do bbox do caminho de `base` para `px` e assar o
caminho na posição nova. Custa um caminho, não quinhentos — para um caminho de
30 nós e espessura 8, ~10 k blends, bem menos de 1 ms. Ao sair, reassar a
camada inteira uma vez e descartar `base`.

> shortcut: `base` custa 300 KB e um engasgo de até ~150 ms ao entrar em
> edição. Quando a camada passar de ~500 ms para assar, congelar os caminhos
> antigos numa base raster e manter vivos só os recentes.

**Hit testing é força bruta e está tudo bem.** Para escolher caminho:
distância ponto-segmento contra a polyline achatada de todos, com pré-filtro de
bbox — 500 caminhos × 25 segmentos são ~12 k testes por toque, microssegundos.
Para escolher nó ou alça: só no caminho em edição, algumas dezenas de testes.
Nenhuma quadtree, nenhum índice espacial.

### Editar nós

O cursor é a abstração central: uma posição em 1/8 px que o Circle Pad move
(acumulando resto para ficar fino), que o toque joga para perto, e que `L`/`R`
teleportam para o nó anterior ou próximo. O que está "sob o cursor" é o nó ou a
alça mais próxima dentro de 6 px, realçado na lupa antes de `A` pegar.

- **Canto ⇄ suave**: um `bool` por nó. Suave mantém as alças espelhadas (mexer
  numa espelha a outra); canto deixa as duas independentes. "Quebrar alça" é
  só marcar como canto sem mexer na geometria.
- **Adicionar nó**: projeta o cursor no segmento mais próximo e **divide o
  cúbico em `t` por de Casteljau** — ~10 linhas, e preserva a forma
  exatamente. Não é uma aproximação.
- **Apagar nó**: remove e deixa as alças dos vizinhos como estão, então a forma
  muda. O certo seria reajustar o segmento resultante.

> shortcut: apagar nó não preserva a forma. Reajustar o segmento quando
> alguém reclamar — na prática se apaga nó justamente para mudar a forma.

### Undo: duas naturezas, uma pilha

Uma pilha só, com entradas de dois tipos — uma tag e um `switch`, não duas
arquiteturas:

```c
typedef struct {
  enum { U_PIXELS, U_PATH_ADD, U_PATH_DEL, U_PATH_EDIT } kind;
  u8 layer;
  union { struct PixelUndo px; struct PathUndo path; } u;
} UndoEntry;
```

Em camada vetorial o undo é **mais barato**, não mais caro: `U_PATH_EDIT`
guarda uma cópia do `Path` inteiro antes da mudança — 30 nós são ~420 bytes,
mais leve que um bbox de pixels e exato. Mover nó, mover alça, trocar tipo,
transformar, cor e espessura: tudo pelo mesmo caminho, sem um tipo de entrada
por operação. Desfazer invalida o cache da camada e reassa.

Um arraste contínuo é **uma** entrada: cópia ao pegar, grava ao soltar — a
mesma regra do traço raster.

#### Em camada raster: snapshot, não bbox

**Mudou na implementação.** O plano era guardar só o bbox do traço, crescendo
o retângulo e copiando as faixas novas conforme o traço anda. A medição do
passo 2 mudou o cálculo: num canvas de 320×240 um snapshot inteiro são 300 KB,
e 16 deles 4,8 MB de heap — que o 3DS tem de sobra, já que o escasso é a
memória linear, reservada aos buffers que a GPU enxerga.

Trocar ~60 linhas pelas ~25 de um snapshot não seria motivo suficiente
sozinho. O motivo é o risco: crescer um bbox copiando faixas em L é o código
mais arriscado do app, e um erro ali corrompe o desenho do usuário em silêncio,
sem travar e sem avisar. É exatamente onde a laziness compra segurança.

```c
struct PixelUndo { u32 *px; };   // 320*240*4, stride compacto
```

**Ida e volta no mesmo buffer.** A entrada guarda o estado anterior; desfazer
troca o conteúdo do canvas com o da entrada, e aquilo que era o anterior passa
a ser o posterior. O mesmo buffer serve de desfazer e de refazer, sem segunda
cópia e sem entrada separada.

Pilha de 16 com descarte do mais antigo, e **nenhuma alocação durante o
desenho**: os 16 buffers nascem na inicialização, e o que couber vira a
profundidade real. Alocar no meio de um traço é pedir um engasgo no pior
momento.

O snapshot é tirado na **primeira estampa** do traço, não no toque: assim um
toque de um frame, que a tela resistiva produz sozinha, não vira um passo de
desfazer vazio.

> shortcut: snapshot inteiro assume canvas pequeno. Voltar ao bbox quando o
> canvas passar de 320×240 — aí 300 KB por passo deixa de ser troco.

### Formato de arquivo e exportação

O projeto não é dump cru: header (versão, tamanho, nº de camadas) e, por
camada, o `kind` e então os pixels crus (raster) ou os nós (vetorial). Camada
vetorial **não** salva o cache — reassa ao abrir. Versionar o header desde o
primeiro arquivo gravado, senão o primeiro desenho que alguém fizer vira lixo
na segunda versão do app.

SVG é `fprintf`: um `<path d="M … C …">` por caminho, com `stroke-width`,
`stroke` e `fill` quando fechado. Os nós viram comandos `C` direto, sem
conversão. É o que faz o desenho sair do console para um computador sem perder
resolução — mais valioso que o PNG.

### Toque resistivo — o que não se pode cortar

A tela é resistiva, um toque, sem pressão. Na prática:

- **descartar a primeira amostra** de cada toque e **não estampar no frame do
  release**: o painel dá picos de coordenada ao pressionar e soltar, que viram
  um ponto solto no canto do traço. Num caminho vetorial isso é pior que no
  raster: o pico entra como nó.
- **interpolar entre amostras**: a 60 Hz um traço rápido pula 20–30 px.
  Estampar a cada `max(1, width/4)` px ao longo do segmento, senão o traço sai
  pontilhado.
- suavização leve (EMA) nas coordenadas; o resto do tremor é da mão, e o RDP
  come boa parte dele.

Calibrar **no console real**. O Azahar emula o toque com o mouse e não
reproduz nem o jitter nem os picos de press/release.

## Risco técnico nº 1: RESOLVIDO

O caminho linear→tiled funciona, e `spike-upload/` é a prova. As respostas,
medidas e não deduzidas:

**`GX_TRANSFER_FLIP_VERT(0)`.** Com `FLIP_VERT(1)` — que é o que quase todo
carregador de textura de 3DS usa — a imagem sai espelhada na vertical **e
alinhada embaixo**: como o canvas tem 240 linhas numa textura de 256, ele vai
parar nas linhas 16..255 e as 16 de sobra aparecem no topo. Com `(0)` o canvas
fica em 0..239, no canto superior esquerdo, na orientação certa. O flip só é
inócuo quando a imagem preenche a textura inteira, que é o caso dos exemplos e
não é o nosso.

**Ordem de canais confirmada**: a GPU quer os bytes A,B,G,R, ou seja

```c
#define RGBA8(r,g,b,a) (((u32)(r)<<24)|((u32)(g)<<16)|((u32)(b)<<8)|(u32)(a))
```

**Flags que funcionam**, com `GX_BUFFER_DIM(512,256)` nos dois lados:

```c
GX_TRANSFER_OUT_TILED(1) | GX_TRANSFER_RAW_COPY(0) | GX_TRANSFER_FLIP_VERT(0) |
GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8) |
GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGBA8) |
GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO)
```

com `GSPGPU_FlushDataCache(buf, bytes)` antes, senão a GPU lê cache velho.

**Sub-rect do canvas** na textura 512×256, decorrente da orientação acima:
`left=0, right=320/512=0.625, top=1.0, bottom=1-240/256=0.0625`.

### O que as medições mudaram no projeto

| | Azahar |
|---|---|
| preencher o canvas inteiro na CPU (320×240, 2 passadas) | 7132 us |
| display transfer da textura inteira (512×256) | 183 us |
| frame | 15959 us (60 fps, preso no vblank) |

**O `dirty` rect não é mais necessário para o upload.** Transferir a textura
inteira custa 183 us, ~1% do frame. O passo 2 do loop vira "transferir a
camada ativa, ponto" — some uma fonte de bug (rect sujo errado = pixels
velhos na tela) em troca de nada que se perceba. O bbox continua existindo
para o undo, que é outra coisa.

Os 7132 us do preenchimento confirmam a conta do pincel: ~12 ciclos por pixel
a 268 MHz, contra os ~10 que o documento supunha. E confirmam pelo avesso a
arquitetura: repintar o canvas todo por frame custaria 43% do frame, então o
app só pode estampar o pincel, nunca redesenhar tudo.

> Ressalva: são números do modelo de ciclos do Azahar, idênticos a cada frame
> porque são determinísticos, não medições de hardware. O do `transfer` é o
> menos confiável dos três — o emulador provavelmente não modela o custo real
> da GPU. Repetir no console no passo 9.

## Risco nº 2: acertar o nó

Não é técnico, é de uso, e é o maior risco do projeto agora: numa tela
resistiva de 320×240, sem hover e com um toque só, acertar um nó de 5 px entre
vizinhos é desconfortável. A resposta do documento é **não disputar a mira**:
`L`/`R` andam pela sequência de nós, o D-pad empurra, o Circle Pad refina, a
lupa mostra, e o toque direto é só aproximação grosseira.

É uma aposta até alguém editar de verdade por meia hora **no console**. Por
isso o modo nós é o passo 12 e a ordem manda parar e usar ali, antes de
investir em transformação, preenchimento e exportação. Se a aposta falhar, é
melhor descobrir com 12 passos feitos do que com 16.

## Ordem de construção

**Feito: 1 a 8, 10, 11 e 12.** O 9 (calibrar o toque) espera o console real. O app vive na raiz (`Makefile` + `source/`); `spike-*/` são
descartáveis.

1. hello world citro2d no Azahar (valida devkitPro + fluxo)
2. buffer da CPU → textura → tela de baixo (o risco nº 1)
3. touch → stamp redondo numa camada, com interpolação
4. undo por bbox
5. 3 camadas + composição + painel na tela de cima
6. paleta + tamanho do pincel + borracha
7. lodepng: exportar PNG e carregar a referência
8. salvar/carregar projeto + autosave (header já versionado)
9. calibrar o toque no console real via 3dslink

Vetor só depois do raster funcionando, porque reaproveita o laço de stamps, o
cache e o caminho de exibição dele:

10. `Path` Bézier + captura (RDP + Catmull-Rom) + assar
11. seleção por toque com a lupa
12. **modo nós**: cursor, `L`/`R`, `A` para pegar, mover nó e alça —
    **parar aqui e usar no console antes de seguir** (o risco nº 2)
13. canto ⇄ suave, adicionar nó, apagar nó, abrir/fechar
14. transformar, apagar, reordenar, cor, espessura
15. preenchimento even-odd
16. SVG + seção vetorial no formato de projeto

## Testes

O app é interativo e roda noutra máquina, então o que dá para testar de
verdade é a parte sem tela — e é justamente onde está a matemática que quebra
calado. Um alvo `make test` que compila para o host (sem libctru) e roda
asserts sobre:

- RDP: linha reta vira 2 nós; tolerância maior nunca dá mais nós que menor
- Catmull-Rom: caminho ajustado passa pelos pontos que sobraram, ±1/8 px
- divisão de cúbico em `t`: amostrar os dois pedaços e o original e comparar
  — tem que casar dentro do erro de arredondamento
- ponto-segmento: casos conhecidos, incluindo cursor na perpendicular fora do
  segmento
- round trip do formato: gravar e ler um projeto com as duas camadas e
  comparar byte a byte

## Como compilar (Windows)

O Git Bash não serve: `DEVKITPRO` não existe nele. O build roda no MSYS2 que o
devkitPro instala, onde `DEVKITPRO=/opt/devkitpro` já vem pronto:

```
/c/devkitPro/msys2/usr/bin/bash.exe -lc 'cd /c/dev/3dsilu/<dir> && make'
```

Rodar no emulador:

```
"C:\Program Files\Azahar\azahar.exe" <dir>\<target>.3dsx
```

No log do Azahar, com `.3dsx` estes três são normais e não são problema:
`Could not read program id when registering with SelfNCCH`,
`Failed to find title id for ROM` e `unimplemented function
'ConfigureNew3DSCPU'` — o último é a libctru checando se é um New 3DS.

`spike-citro2d/` é o exemplo `2d_shapes` do devkitPro copiado como está, só
para validar o fluxo. Não é código do app.

## O que o passo 3 fixou

**Máscara pré-calculada por tamanho.** O pincel é uma tabela de alpha
`(2r+1)²` refeita só quando o tamanho muda. Estampar vira uma leitura de
tabela mais o blend — nenhuma raiz quadrada, nenhuma divisão por pixel no laço
quente. Era a parte do pincel com risco de ficar cara, e saiu de graça.

**O espaçamento tem que atravessar os segmentos.** A sobra do passo anterior
(`residual`) entra no próximo segmento. Sem isso cada amostra do toque
recomeça o espaçamento do zero, as estampas se acumulam em cima das amostras e
o traço engrossa de 60 em 60 por segundo — o defeito aparece justamente quando
se desenha devagar, que é quando se está desenhando com cuidado.

**Estado da caneta em três posições**, que é o que a tela resistiva exige:

```
0  fora
1  primeira amostra, descartada: só posiciona, não estampa
2  desenhando: interpola de amostra a amostra
```

Um toque de um frame só não desenha nada. É de propósito: num painel
resistivo, um frame só de contato é quase sempre ruído, não intenção.

**Autoteste de recorte sem console.** A margem da textura que o canvas não usa
(as colunas 320..511 e as linhas 240..255) já é memória de guarda de graça.
Na inicialização, preenche tudo com um valor sentinela, estampa nas quatro
quinas e fora da tela nos quatro sentidos, e confere que nenhum byte da
margem mudou. Se mudou, o app pinta o canvas de vermelho e não deixa
desenhar — dá para ver na tela, sem depender de console nem de debugger. É o
padrão a repetir para o resto da matemática que escreve em buffer.

Confirmado na tela: salto de ~163 px num frame só vira linha contínua de
largura constante, sem falhas nem contas.

## Azahar: perfil de teclado

O perfil `Default` desta máquina é de **controle**, não de teclado: A é
"Botão 0", o direcional é "Hat 0", L e R são "Botão 6" e "Botão 7". Por isso
nenhuma tecla chegava ao app — não era bug do app nem do emulador.

Foi criado um segundo perfil, `Teclado`, editando
`%APPDATA%\Azahar\config\qt-config.ini` direto (a UI de configuração estava
inacessível). O `Default` ficou intacto e o backup está em
`qt-config.ini.bak`, na raiz do projeto. Para voltar: trocar o perfil no
Azahar em Emulação → Configurar → Controles, ou restaurar o backup com o
emulador fechado.

| 3DS | Tecla | No app |
|---|---|---|
| L | `Q` | desfazer |
| R | `W` | refazer |
| X | `Z` | limpar (andaime) |
| D-pad ↑/↓ | setas | tamanho do pincel |
| Start | `M` | sair |
| A / B / Y | `A` / `S` / `X` | — |
| Select | `N` | — |

O INI usa CRLF e os valores são `"code:<Qt::Key>,engine:keyboard"`; a chave
`profile=` é o índice 0-based, então `profile=1` seleciona `profiles\2`.

Mesmo com o teclado mapeado, o autoteste na inicialização continua sendo a
verificação que vale: ele exercita desfazer, refazer e o descarte do refazer
sem depender de botão nenhum.

**Pegadinha ao dirigir o emulador por fora:** o foco da janela escapa para o
`ShellHost.exe` do Windows entre uma ação e outra, e a tecla vai para o vazio
sem erro nenhum. Clicar na metade de cima da janela (que não é toque) antes de
cada tecla resolve. Não afeta quem usa o emulador na mão.

## O que o passo 5 fixou

**O papel não é uma camada.** O branco é o `C2D_TargetClear` da tela de baixo,
e as três camadas nascem transparentes e iguais entre si. A alternativa —
camada 0 branca — faria dela um caso especial em tudo: no apagar, no exportar
com fundo transparente, no reordenar. Uma linha de decisão que evita três de
exceção.

**A CPU nunca compõe.** Cada camada tem textura própria e a tela de baixo é
três `C2D_DrawImageAt` em cima do branco. A GPU faz o alpha blend de graça, e
é por isso que o pincel pode ficar na CPU sem o custo explodir: o laço de
pixels da CPU toca uma camada, nunca três.

**Desfazer age na camada que a entrada registrou**, não na camada ativa. A
camada ativa é de quem desenha agora; a entrada é de quem desenhou antes. O
autoteste cobre exatamente isso: desenha na camada 1, ativa a 0, desfaz, e
confere que a 1 voltou **e que a 0 não foi tocada**.

> shortcut: as três camadas sobem para a GPU todo frame, 550 us no total. Uma
> só bastaria, mas um flag de sujo que erra deixa pixel velho na tela — e esse
> bug aparece tarde, em desenho complexo. Rever se o número de camadas crescer.

Painel da tela de cima: círculo do pincel em tamanho real, as três miniaturas
empilhadas com a ativa emoldurada, e as barrinhas de profundidade do desfazer.
Nenhuma UI sobre o canvas, que era o ponto.

## O que o passo 6 fixou

**A paleta inteira são sete chamadas de desenho.** O citro2d tem
`C2D_DrawRectangle` com cor por canto, e o quadrado de saturação × valor é
exatamente isso: branco no canto superior esquerdo, a matiz pura no superior
direito, preto nos dois de baixo. Uma chamada. A faixa de matiz são seis quads
em degradê. O que parecia o pedaço caro da UI custou nada, e não precisou de
bitmap gerado nem de laço de pixels.

**Os 16 swatches são definidos em HSV, não em RGB.** Escolher um deles passa a
ser atribuir `h, s, v` direto, e os marcadores da roda acompanham sozinhos.
Guardá-los em RGB obrigaria a escrever o caminho inverso RGB→HSV só para o
cursor não ficar mentindo. Vinte linhas que não existem.

**A borracha é alpha reto: só o alpha cai, o RGB fica.** E tem autoteste
próprio por um motivo específico: sobre papel branco, apagar e pintar de
branco produzem *exatamente a mesma imagem*. A diferença só aparece quando há
uma camada embaixo — ou seja, o bug ficaria invisível justamente enquanto o
app está simples, e apareceria depois, parecendo outra coisa. O teste afirma o
que o olho não vê: alpha 255 antes, 0 depois.

`hsv2rgb` também tem autoteste, com os seis valores que todo mundo sabe de
cabeça (vermelho, amarelo, verde, azul, branco, preto).

A paleta vive em `source/paleta.h`, separada só para o `main.c` continuar
legível. O modal engole o toque enquanto está aberto, e escolher uma cor
desliga a borracha — quem escolhe cor quer pintar.

## O que o passo 7 fixou

Instalados `3ds-libpng` 1.6.53 e `3ds-zlib` 1.3.1 (`pacman -S 3ds-libpng`),
com `-lpng -lz` e `$(PORTLIBS)` no Makefile.

**O codificador artesanal encolheu em vez de sumir.** Antes da libpng eu
tinha escrito um gravador de PNG com blocos *stored* do deflate — PNG válido
sem compressor nenhum. Com o zlib em casa, as ~35 linhas que montavam blocos
na mão viraram uma chamada a `compress2`. O arquivo caiu de **307.528 para
2.726 bytes**, 113 vezes menor, e o resto do código (assinatura, IHDR, chunks,
CRC) continuou valendo. A lição é a ordem: escrever o mínimo primeiro deixou
claro qual parte era mesmo necessária.

**Ler usa a API simplificada da libpng**, não a clássica de callbacks:
`png_image_begin_read_from_file` + `png_image_finish_read` com
`PNG_FORMAT_RGBA` são ~15 linhas e entregam RGBA pronto. A API antiga, com
`png_set_*` e tratamento de erro por `setjmp`, seriam umas 60 para o mesmo
resultado.

**A referência é reduzida na carga, não rejeitada.** Um PNG de 1200×900 não
cabe numa textura de 512, e exigir que o usuário redimensione antes seria
jogar o trabalho para ele justamente na funcionalidade que é o diferencial do
app. A redução é média de blocos `f × f` com `f` inteiro — nada sofisticado,
porque o destino tem ~165×125 na tela. Há um teto de 8 MB de pixels para
recusar imagem absurda antes de tentar decodificar.

Carrega de `sdmc:/3dsilu/referencia.png` na inicialização, sem botão e sem
navegador de arquivos: põe o arquivo no cartão antes de abrir. Sem arquivo,
sem referência.

**Verificado de três lados**, que é o que dá confiança num formato:

1. o PNG gerado no emulador abriu no GDI+ do Windows, 320×240 RGBA;
2. o app leu de volta o próprio arquivo que gravou, pela libpng — duas
   implementações diferentes concordando;
3. um PNG de 1200×900 gerado pelo .NET apareceu reduzido com os quadrantes
   nos lugares certos, diagonal e círculo nítidos e proporção preservada.

> Meu gravador chama-se `source/pngout.h`, não `png.h`: ter dois arquivos com
> o nome da libpng no mesmo projeto é armadilha para quem ler depois.


## O que o passo 8 fixou

**Gravação atômica.** Escreve em `projeto.ilu.tmp`, fecha, e só então renomeia
por cima do antigo. Queda de energia ou fechar o console no meio da gravação
perde o salvamento novo, nunca o desenho anterior. São três linhas, e é a
diferença entre perder cinco minutos e perder tudo.

**Cabeçalho campo a campo, não `struct`.** Gravar uma struct direto no disco
amarra o formato ao alinhamento e à ordem de bytes do compilador do dia. Um
arquivo de desenho tem que sobreviver a trocar de toolchain.

```
"3DSILU" | versão u16 | w u16 | h u16 | nº camadas u8 | ativa u8
         | tamanho cru u32 | tamanho comprimido u32 | payload zlib
```

**O byte de tipo por camada já está no payload**, valendo `0 = raster`. É o
único "para depois" do formato, e entra porque quando a camada vetorial
chegar ela não vai forçar versão nova nem migração de arquivo salvo.

**Tudo que vem do cartão é desconfiável.** Na leitura, cada campo do
cabeçalho é conferido — magia, versão, dimensões, número de camadas, camada
ativa dentro da faixa, tamanho cru igual ao esperado, tamanho comprimido com
teto — *antes* de alocar qualquer coisa. E as camadas só são tocadas depois
que a descompressão inteira deu certo: arquivo corrompido não destrói o que
está na tela.

**Autosave na pausa, nunca no meio do traço.** Dispara quando há mudança
pendente, a caneta está levantada e passaram dois segundos sem nenhuma
entrada. Comprime em nível 1 — durante o uso, velocidade vale mais que byte, e
mesmo assim 900 KB viram ~6 KB. Também salva ao sair pelo `Start`.

O histórico de desfazer **não** é salvo, de propósito: ele custaria 4,8 MB no
cartão para reconstruir um estado que ninguém pede ao reabrir um desenho.

Verificado fechando e reabrindo: os dois traços voltaram nas suas camadas e a
camada ativa foi restaurada junto.

| Tecla | 3DS | Ação |
|---|---|---|
| `A` | A | salvar projeto |
| `X` | Y | exportar PNG |
| `Z` | X | limpar camada |
| `S` | B | borracha |

## O que o passo 10 fixou

**Assar reusa o laço de stamps do pincel, como planejado.** `bakePath` troca
os globais do pincel (raio, cor, borracha, camada, sobra de espaçamento),
achata as cúbicas e chama o mesmo `segment()` do raster — e devolve tudo como
estava. Mexer em global e restaurar é feio, mas o alternativo era duplicar o
laço de pixels mais caro do app só para mudar de onde vêm os pontos.

**A curva aparece quando o traço termina.** Durante o traço, estampa cru igual
ao raster, para a resposta ser imediata. Ao soltar, ajusta e **reassa a camada
inteira** — é a reassada que troca o traço cru pela curva. O "ajuste" visível
na hora de soltar é comportamento normal de app vetorial, não defeito.

**Desfazer vetorial é a contagem de caminhos, não pixels.** A entrada guarda
quantos caminhos havia antes; desfazer troca a contagem com a da entrada e
reassa — o mesmo truque de ida e volta do buffer de pixels, de graça. Os
caminhos acima da contagem continuam alocados esperando um refazer, e só são
liberados quando um traço novo chega e descarta o refazer pendente
(`pathsHi`).

**O `proj.h` virou invólucro.** Ele agora cuida de cabeçalho, compressão,
gravação atômica e validação, e **não sabe o que há no payload**. Quem monta e
lê o conteúdo é quem conhece as camadas. Isso evitou uma função com dez
parâmetros e, mais importante, significa que o formato não muda quando o
conteúdo mudar.

**O arquivo manda no tipo da camada.** Ao carregar, `layer[i].kind` vem do
arquivo. Com isso os projetos salvos antes do vetor continuam abrindo — neles
a camada de cima volta a ser raster — e não existe migração.

Uma camada vetorial com um zigue-zague de seis nós ocupa **89 bytes** contra
os 300 KB de uma raster.

> Andaime: sem UI para criar camada, a de cima nasce vetorial e as outras
> duas raster. Sai quando o painel de camadas souber criar.

> `PATH_MAX` colide com o `limits.h` do devkitARM. Virou `PATHS_MAX`.

**Autoteste do vetor**: reta de 20 pontos tem que sobrar com dois nós;
tolerância maior nunca guarda mais nós que a menor; e — a que importa — a
curva ajustada passa a menos de 3 px de **toda** amostra do traço original.
Essa última é a propriedade que o usuário percebe: a curva seguir o que ele
desenhou.

## O que o passo 11 fixou

**Os botões voltaram ao que o documento dizia.** O `Y` estava ocupado por
exportar PNG e o documento o reservava para alternar desenhar ⇄ selecionar.
Exportar foi para o `X`, e o "limpar camada" que estava lá **saiu** — era
andaime, e desfazer mais borracha cobrem o caso. Código apagado em vez de
realocado.

**A caixa do caminho é exata, e é isso que torna o pré-filtro seguro.** Uma
Bézier nunca sai do casco convexo dos seus pontos de controle, então uma
caixa sobre nós *e alças* contém a curva inteira. Se eu usasse só os nós, uma
curva que faz barriga para fora ficaria impossível de selecionar pela borda —
e seria um bug intermitente, do tipo que se culpa a tela resistiva. O
autoteste afirma exatamente isso: todo ponto achatado cai dentro da caixa.

**Escolher é força bruta e está certo assim.** Pré-filtro de caixa e depois
distância ponto-segmento contra a polyline achatada. Quinhentos caminhos de
25 segmentos são ~12 mil testes por toque, microssegundos. Nenhuma quadtree,
nenhum índice espacial.

**O realce segue o cursor, sem passo de confirmar.** O que está sob o cursor é
o que está selecionado. Some uma interação inteira ("mover e depois
confirmar") e, numa tela de 320×240, uma interação a menos vale mais que
qualquer refinamento.

**A lupa é a mesma textura com outras texcoords.** Um `Tex3DS_SubTexture`
sobre a região de 40×30 em volta do cursor, desenhado a 4×: o sub-retângulo já
recorta, então não precisou de scissor, nem de render target, nem de cópia. A
previsão do documento se confirmou — "é a mesma textura desenhada com outro
quad".

Verificado na tela: tocar sobre o traço realça o caminho em ciano com os seis
nós marcados, tocar no vazio solta, e a lupa acompanha o cursor nas duas
situações.

> Ao dirigir o emulador por fora: um `left_click` curto demais não vira toque.
> Precisa pressionar, esperar e soltar.

## O que o passo 12 fixou

**O desfazer virou a união com tag que o documento desenhou**, agora de
verdade: `UK_PIXELS` (camada raster), `UK_PATHS` (traço novo numa vetorial) e
`UK_NODES` (edição de um caminho). As três naturezas usam **a mesma troca**:
a entrada guarda o outro estado, então desfazer e refazer são a mesma
operação. Em `UK_NODES` são dois ponteiros e duas contagens trocados — O(1), e
mais barato que o `memcpy` de 300 KB da camada raster.

**`L`/`R` andam pela sequência de nós, e é isso que faz o modo funcionar.**
Para a maioria das edições não se mira em nada: anda até o nó e empurra com o
D-pad, 1 px por toque. O Circle Pad refina, o toque só aproxima grosseiro. A
mira direta nunca é o caminho principal — numa tela resistiva sem hover ela
seria a pior parte do app.

**As alças aparecem só no nó corrente.** Mostrar as de todos numa tela de
320×240 seria mais estorvo que ajuda, e multiplicaria por três os alvos
disputando o mesmo toque.

**Base + ao vivo, como projetado.** Ao entrar no modo, assa a camada **sem** o
caminho em edição e guarda em `editBase` (300 KB). Por frame, copia a base e
assa só o caminho editado. O frame foi de 0,32 ms para 0,84 ms enquanto
arrasta — contra os até 150 ms que uma reassada completa custaria numa camada
cheia.

**A lupa reusa o mesmo desenho de overlay com outra transformação.** Uma
função, dois destinos: a tela de baixo em 1:1 e a lupa ampliada. O recorte é
em coordenadas de canvas, para a curva não rabiscar o painel ao sair da
janelinha.

As alças relativas ao nó pagaram aqui: mover um nó não mexe nelas, é uma
atribuição.

> **O risco nº 2 continua em aberto.** O modo funciona, mas se ele é
> *confortável* não se decide no emulador: mouse não é caneta, e o Azahar não
> reproduz nem o tremor nem os picos do painel resistivo. Esse é o passo 9, e
> é a próxima coisa que vale fazer.

## Roadmap

Detalha a ordem de construção acima. O que já está feito não aparece aqui.

### Bloqueador: passo 9 — o console real

Não é mais um passo entre outros: **é o que destrava decisões dos passos 13 a
15.** Precisa de um 3DS com Luma3DS, o Homebrew Launcher e `3dslink` por
wi-fi. O que se mede lá e não se mede aqui:

- **Os picos de press/release existem mesmo, e de que tamanho?** O código
  descarta a primeira amostra e ignora o frame do release por projeto. No
  console se vê se é suficiente, insuficiente ou exagero.
- **O fator da suavização (EMA 0,6)** e a **tolerância do RDP (1,5 px)** são
  chutes calibrados no mouse. No painel resistivo, o tremor da mão e o ruído
  do painel têm outra assinatura.
- **O espaçamento do stamp (`width/4`)** com traço rápido de verdade.
- **O risco nº 2**: `L`/`R` + D-pad + lupa tornam o modo nós confortável, ou
  continua ruim? Mouse não é caneta; essa pergunta não tem resposta no Azahar.
- **Os tempos reais.** `fill` 7132 µs, `transfer` 183 µs e o frame de 0,84 ms
  arrastando nó são o modelo de ciclos do emulador, não hardware. O número do
  `transfer` é o menos confiável dos três.

Se o modo nós reprovar no console, os passos 13 a 15 mudam de forma — ou de
existência. Construí-los antes é apostar.

### Passo 13 — editar a forma dos nós

- **Canto ⇄ suave** (`Y`): é um `bool`. Suave espelha as alças; canto deixa as
  duas livres. "Quebrar alça" é marcar como canto **sem** mexer na geometria.
- **Adicionar nó**: projeta o cursor no segmento mais próximo e **divide a
  cúbica em `t` por de Casteljau** — ~10 linhas e preserva a forma
  exatamente, não é aproximação. É a única matemática nova do passo, e pede
  autoteste: amostrar os dois pedaços e o original e comparar.
- **Apagar nó** (`X`): remove e deixa as alças dos vizinhos como estão, então
  a forma muda. O atalho já está documentado: na prática se apaga nó
  justamente para mudar a forma.
- **Abrir/fechar caminho**: a flag `closed` já existe no `Path` e no formato
  de arquivo; falta o segmento extra do último nó ao primeiro, no assar e no
  achatar.
- **Desfazer**: já coberto. `UK_NODES` guarda cópia do array inteiro, então
  adicionar e apagar nó entram de graça.

Passo pequeno. O grosso da infraestrutura saiu no 12.

### Passo 14 — transformar e atributos

- **Mover o caminho inteiro**: arrastar com o toque sobre o selecionado.
- **Escalar e rotacionar**: é o problema de interação do passo. Sem pinça, as
  opções são `L`/`R` para escala e Circle Pad para ângulo, ou alças numa caixa
  de seleção. Decidir **depois** do passo 9 — é exatamente o tipo de gesto que
  o console reprova ou aprova.
- **Apagar caminho** (`X` em modo seleção), **reordenar** frente/trás.
- **Cor** (`Select` abre a paleta) e **espessura** (`L`/`R`) do selecionado.
- Escalar **não** escala a espessura: é largura de traço em px de canvas, que
  é o que se quer em line art. Decisão já no escopo.
- **Desfazer**: transformar cabe em `UK_NODES`. Apagar e reordenar mexem na
  *lista*, não nos nós — precisam de uma natureza nova, ou de um snapshot da
  lista de caminhos.
- **Risco**: aqui o espaço de botões estoura. É provavelmente neste passo que
  o menu do `Start` tem que nascer.

### Passo 15 — preenchimento

- Scanline **even-odd** no mesmo buffer da camada, antes do contorno.
- Só em caminho fechado.
- Autointersecção com regra nonzero fica para quando alguém reclamar.
- Autoteste: preencher um quadrado de lado conhecido e contar os pixels.

### Passo 16 — exportar SVG

- `fprintf`: um `<path d="M … C …">` por caminho, com `stroke`,
  `stroke-width` e `fill` quando fechado. Os nós viram comandos `C` direto,
  sem conversão.
- **A seção vetorial do formato de projeto já ficou pronta no passo 10**, então
  o 16 é só o SVG.
- Verificar **fora do app**, abrindo no navegador ou no Inkscape — do mesmo
  jeito que o PNG foi conferido no GDI+. Formato que só o próprio código lê
  não prova nada.

### Dívida de andaime

Remendos conscientes, não funcionalidades. Cada um tem gatilho:

1. **A camada de cima nasce vetorial.** Sai quando houver criação de camada
   com escolha de tipo.
2. **Não há menu do `Start`.** Hoje `A` salva e `X` exporta, fora do mapa que o
   documento desenhou. Nasce no passo 14, quando os botões acabarem.
3. **Desfazer só existe no modo desenho.** Nos modos seleção e nós, `L`/`R`
   estão ocupados andando pelos nós. Precisa de rota — menu do `Start`, ou
   `L`+`R` juntos.
4. **A borracha é ignorada em camada vetorial.** O traço com borracha ligada
   vira um caminho normal, da cor do pincel. Ou desabilitar a borracha lá, ou
   dar outro sentido a ela: remover o caminho sob o cursor.
5. **`spike-*/` e `exemplo-exportado.png`** são material de verificação, não do
   app.

### Lacunas conhecidas

Código escrito e não exercitado. Nenhuma é suspeita de estar errada; nenhuma
foi provada certa:

- arquivo de projeto corrompido ou truncado (a validação existe, nunca foi
  provocada); cartão cheio na gravação
- as 16 entradas de desfazer cheias — o pico de memória, ~4,8 MB
- traço com mais de 1024 amostras (o corte pela metade)
- camada com mais de 512 caminhos
- PNG indexado, com transparência ou corrompido como imagem de referência
- trocar de camada no meio de um traço
- desfazer de **edição de nó**: verificado por leitura, não na tela
- **mover alça** (na tela só foi movido o nó) e nó de quina no modo nós

### Depois do MVP

Fase 2 e os cortes conscientes estão na seção **Fora** do escopo, cada um com
seu gatilho (Schneider quando um traço passar de ~30 nós; bbox no desfazer
quando o canvas passar de 320×240; base raster congelada quando a camada
passar de ~500 ms para assar).

Distribuição, que é o que fecha o projeto como portfólio:

- `3dsx` pelo Homebrew Launcher — não vale empacotar `.cia`.
- README com o que é, um GIF rodando e o aviso claro de que exige firmware
  modificado.
- **Universal-Updater** precisa de um `unistore` em JSON apontando para a
  release do GitHub.
- Tópico de release no GBAtemp.
- Licença.
