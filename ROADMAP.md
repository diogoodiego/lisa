# 3dsilu — roadmap de paridade com Procreate e Fresco

Este documento parte da comparação de funcionalidades com o Procreate (iPad) e
o Adobe Fresco (iPad, iPhone, Windows). Ele separa o que o 3DS não consegue
fazer do que consegue e põe todo o resto numa ordem de construção, com a
arquitetura de cada peça.

O [MVP.md](MVP.md) continua valendo para o que já foi feito e para o
bloqueador que não mudou: **o passo 9, o console real.** Várias decisões abaixo
dependem de números que só o hardware dá. Cada uma está marcada com
**[console]**.

## O hardware que decide

| | Old 3DS | New 3DS |
|---|---|---|
| CPU | ARM11 a 268 MHz | ARM11 a 804 MHz + cache L2 (o `app.rsf` já pede os dois) |
| Memória do app | 64 MB (`SystemMode`) | 124 MB (`SystemModeExt`) |
| VRAM | 6 MB | 6 MB |
| GPU | PICA200: sem shader de fragmento; mistura fixa e combinadores de textura | igual |
| Textura máxima | 1024×1024 | 1024×1024 |
| Toque | Resistivo, um ponto, sem pressão | igual |
| Telas | Baixo 320×240 com toque; cima 400×240 sem toque | igual |
| Câmeras | VGA (640×480), externa e interna | igual |
| Botões extras | — | ZL, ZR, C-stick |
| Rede | Wi-Fi b/g | igual |

Pelo `.3dsx` a memória é a que o Homebrew Launcher deixar, que pode ser menos
que 64 MB. **Todo orçamento deste documento parte do Old 3DS em 64 MB.** O New
3DS ganha limites maiores, nunca funcionalidades exclusivas, a não ser no
canvas grande (fase 9).

## O que fica de fora

Funcionalidades das duas referências que o 3DS não consegue fazer de jeito
nenhum:

| Funcionalidade | Onde existe | Por que não dá |
|---|---|---|
| Pressão da caneta | Procreate, Fresco | O painel resistivo só entrega x,y. Não há leitura de força. |
| Inclinação da caneta | Procreate, Fresco | Não existe o sensor, nem na caneta nem no painel. |
| Gestos multitoque (pinça para zoom, dois dedos para desfazer) | Procreate, Fresco | O painel lê um ponto só: dois dedos viram um ponto no meio do caminho entre eles. |
| Canvas de vários milhares de px com dezenas de camadas | Procreate, Fresco | Uma camada de 4096×4096 em RGBA ocupa 64 MB, a memória inteira do app no Old 3DS. A textura máxima é 1024. |
| Pincéis "live" com simulação de fluido (aquarela e óleo) | Fresco | Simular fluido a cada quadro exige GPU programável. A PICA200 não tem shader de fragmento, e a CPU a 268 MHz não dá conta de 76.800 células com várias iterações por quadro. |
| Sincronização iCloud e Creative Cloud | Procreate, Fresco | Não é limitação de hardware: são serviços fechados, sem API para 3DS. Entra na lista porque o original também é impossível; a fase 8 traz um substituto. |

## O que entra em forma reduzida

Funcionalidades das quais o 3DS não consegue fazer o original, mas consegue
fazer uma versão que resolve o mesmo problema:

| Original | Versão do 3dsilu | Fase |
|---|---|---|
| Pressão controlando tamanho e opacidade | Dinâmica por **velocidade** e afinamento no início e no fim do traço. Para line art, isso resolve a maior parte do que se usa a pressão. | 3 |
| Gestos (dois dedos desfazem, pinça dá zoom) | Botões livres: D-pad, Select, Start, ZL/ZR e C-stick. O zoom já é pelo Circle Pad. | 0 |
| Canvas de 4K | Até 640×480 no Old 3DS e 1024×768 no New 3DS | 9 |
| Pincéis live | Borrar e misturar, mais uma aquarela com borda molhada. Não é simulação: é efeito de traço. | 3 |
| Time-lapse em MP4 | GIF e AVI com MJPEG. Um encoder H.264 em software é grande e lento; GIF e JPEG cabem em algumas centenas de linhas, e qualquer player abre o resultado. | 8 |
| Nuvem | Servidor HTTP no próprio console pelo Wi-Fi: o computador abre o endereço no navegador e baixa ou envia arquivos | 8 |
| Bibliotecas da Creative Cloud | Importar paletas `.gpl`, `.ase` e `.swatches` do cartão | 6 |

## O que já existe

A comparação anterior subestimou algumas coisas, que já estão no código e
servem de base para este roadmap:

- **Espessura variável ao longo do caminho**: cada nó tem a sua (`Node.w`), e o
  SVG exporta o contorno afinado.
- **Estabilização**: suavização EMA em quatro níveis, no menu Ferramenta.
- **Desfazer nos modos Mover e nós**: pelo menu do `L`, que funciona em todos
  os modos.
- **Camadas** que se ocultam, se bloqueiam, se reordenam e se limpam.
  **Elementos** que se agrupam e se bloqueiam.

## Lista completa

Tamanho: **P** é uma noite; **M**, uma semana de noites; **G**, duas a quatro
semanas; **GG**, mais de um mês. Origem: **P** é Procreate, **F** é Fresco.

| ID | Funcionalidade | Origem | Tamanho |
|---|---|---|---|
| **0** | **Fundação** | | |
| 0.1 | Formato de projeto v2, em blocos | — | M |
| 0.2 | Dimensões e número de camadas como variáveis | — | M |
| 0.3 | Compositor com caches abaixo e acima da camada ativa | — | G |
| 0.4 | Desfazer por retângulo comprimido, com mais passos | P, F | M |
| 0.5 | Orçamento de memória por modelo | — | P |
| 0.6 | Mapa dos botões livres | P, F | P |
| **1** | **Camadas** | | |
| 1.1 | Camadas sem limite fixo: adicionar, duplicar, apagar, mesclar, renomear | P, F | M |
| 1.2 | Opacidade da camada | P, F | P |
| 1.3 | Modos de mesclagem | P, F | M |
| 1.4 | Bloquear alfa | P | P |
| 1.5 | Máscara de recorte | P, F | P |
| 1.6 | Máscara de camada | P, F | M |
| **2** | **Seleção e transformação raster** | | |
| 2.1 | Máscara de seleção e contorno animado | P, F | M |
| 2.2 | Seleção por retângulo e por elipse | P, F | P |
| 2.3 | Laço à mão livre e poligonal | P, F | M |
| 2.4 | Varinha mágica | P, F | M |
| 2.5 | Operações sobre a seleção | P, F | M |
| 2.6 | Transformação livre de pixels | P, F | M |
| 2.7 | Distorcer e deformar | P | G |
| 2.8 | Liquify | P, F | G |
| **3** | **Pincel e pintura** | | |
| 3.1 | Motor de pincel paramétrico | P, F | G |
| 3.2 | Biblioteca de pincéis embutidos | P, F | M |
| 3.3 | Estúdio de pincel | P | G |
| 3.4 | Dinâmica por velocidade (no lugar da pressão) | P | M |
| 3.5 | Estabilização por corda e por média móvel | P | M |
| 3.6 | Borrar e misturar | P, F | M |
| 3.7 | Aquarela simplificada | F | M |
| 3.8 | Balde de tinta raster com limiar | P, F | M |
| 3.9 | Importar pincéis do Procreate e do Photoshop | P, F | G |
| **4** | **Ajustes e filtros** | | |
| 4.1 | Matiz, saturação e brilho | P, F | P |
| 4.2 | Brilho e contraste, balanço de cor | P, F | P |
| 4.3 | Curvas | P | M |
| 4.4 | Mapa de gradiente | P | M |
| 4.5 | Desfoque gaussiano e de movimento | P, F | M |
| 4.6 | Nitidez e ruído | P | P |
| 4.7 | Ajuste aplicado com o pincel | P | M |
| **5** | **Construção** | | |
| 5.1 | QuickShape: segurar no fim do traço para virar forma | P | G |
| 5.2 | Simetria | P | M |
| 5.3 | Grade e grade isométrica | P | P |
| 5.4 | Guias de perspectiva com assistência | P, F | G |
| 5.5 | Pen tool (colocar nós) | — | M |
| 5.6 | Texto | P, F | G |
| **6** | **Cor e referência** | | |
| 6.1 | Harmonia de cores | P | M |
| 6.2 | Paletas nomeadas, cores recentes, paleta a partir da imagem | P, F | M |
| 6.3 | Importar e exportar paletas | P, F | M |
| 6.4 | Câmera como referência e conta-gotas na referência | P | M |
| **7** | **Animação** | | |
| 7.1 | Quadros (cada camada é um quadro) | P, F | G |
| 7.2 | Casca de cebola | P, F | M |
| 7.3 | Linha do tempo e reprodução na tela de cima | P, F | M |
| 7.4 | Velocidade, loop, ping-pong e quadros segurados | P | P |
| **8** | **Saída e troca de arquivos** | | |
| 8.1 | PSD em camadas | P, F | G |
| 8.2 | PDF vetorial | P, F | M |
| 8.3 | GIF animado (animação e time-lapse) | P | M |
| 8.4 | Time-lapse em AVI (MJPEG) | P, F | M |
| 8.5 | Servidor de arquivos pelo Wi-Fi | — (substitui a nuvem) | M |
| **9** | **Canvas maior** | | |
| 9.1 | Tamanho escolhido ao criar: 640×480 e 1024×768 | P, F | GG |

Somando os tamanhos, isto é **mais de um ano de noites**. A ordem abaixo põe
primeiro o que mais muda o uso diário, e cada fase deixa o app utilizável.

---

## Fase 0 — Fundação

**Feita em 8/12/2026.** Testada no PC (`make test`) e no emulador; falta o
console. O texto abaixo é o plano. O que ficou diferente dele:

- **0.1** — os arquivos v1 de exemplo estão em `testes/dados/`, e não no
  `romfs`, porque a `.cia` não tem RomFS. Quem os abre é o `make test`. Só
  abrem desenhos de 320×240.
- **0.3** — o campo do modo de mesclagem existe, mas o caminho lento dos modos
  não normais fica para a 1.3. A vista ampliada usa texturas além das três,
  para as camadas vetoriais continuarem nítidas. Não há spinner ao recompor:
  falta medir no console. As miniaturas se atualizam ao fim do traço.
- **0.4** — os tipos novos de entrada (`UK_LAYER_*`, `UK_MASK` etc.) entram
  junto com as funcionalidades que os usam. Um traço que não muda nada não
  cria passo. Não há atalho de botão (ver 0.6).
- **0.5** — a conta parte de `envGetHeapSize()`. Ainda não há interface para
  criar camadas (fase 1), então o limite só é conferido em `docAddLayer`. A
  lista de camadas mostra três, em volta da ativa.

Nada aqui aparece para quem desenha. Tudo aqui evita reescrever as fases
seguintes. Hoje o app assume em vários lugares que o canvas tem 320×240 e que
existem 3 camadas. As fases 1, 7 e 9 quebram essas duas premissas, e cada
funcionalidade nova escrita em cima delas viraria retrabalho.

### 0.1 Formato de projeto v2, em blocos

**Por quê.** `projRead` recusa um arquivo cujo número de camadas seja
diferente de `NLAYERS` ou cujo tamanho seja diferente de 320×240. O payload
crescer "pelo fim" (como foi feito com bloqueio, ocultar e espessura por nó)
funciona para um ou dois campos. Para máscaras, modos, quadros e texto, não.

**Como.**

- `PROJ_VER 2`. O cabeçalho continua o mesmo, mas `w`, `h` e `n` passam a ser
  lidos, não conferidos contra constantes.
- O payload vira uma sequência de blocos: `u32 tag`, `u32 tamanho`, dados. Um
  leitor que não conhece uma tag pula pelo tamanho. Tags iniciais:
  - `DOC ` — tamanho do canvas, número de camadas, camada ativa
  - `LAYR` — uma por camada: tipo, nome, opacidade, modo, flags (bloqueada,
    oculta, alfa bloqueado, recorte)
  - `PIXL` — pixels de uma camada raster
  - `PATH` — os caminhos de uma camada vetorial, com a espessura por nó dentro
    (deixa de ser apêndice)
  - `MASK` — máscara de camada (fase 1)
  - depois: `ANIM` (fase 7), `TEXT` (fase 5)
- Ler v1 continua funcionando: `layersDeserialize` atual vira
  `projReadV1` e monta o mesmo documento em memória. Gravar é sempre v2.
- A gravação atômica (`.tmp` + `rename`) não muda.

**Arquivos.** `proj.h` (cabeçalho, blocos), `main.c` (`layersSerialize`,
`layersDeserialize`).

**Pronto quando.** Um autoteste grava um projeto v2 com camadas raster e
vetoriais, lê de volta e compara o hash das camadas (`layerHash` já existe).
Um arquivo v1 gravado pela versão atual abre igual. Para isso, guardar um
arquivo v1 de cada tipo em `testes/dados/` e abri-los no `make test`.

### 0.2 Dimensões e número de camadas como variáveis

**Por quê.** `CANVAS_W`, `CANVAS_H` e `NLAYERS` são `#define` usados em todo
canto, inclusive em arrays estáticos (`strokeBase[320 * 240]`, `strokeCov`,
`TL_RAW`, as camadas em `Layer layer[NLAYERS]`).

**Como.**

- Um `Doc` global com `w`, `h`, `nlayers` e `Layer *layer`. Os `#define`
  passam a ser macros que leem dele, para o diff ficar pequeno, e somem aos
  poucos.
- Os buffers estáticos do traço viram alocação na abertura do documento, nunca
  durante o desenho (a regra do MVP continua valendo).
- `Layer.px` hoje tem stride `TEX_W` e vive em `linearAlloc`, porque o display
  transfer lê dali. Separar: `px` compacto (stride `w`) no heap normal e uma
  área de envio linear só para quem vai à GPU (ver 0.3).
- `Layer.path[PATHS_MAX]` é um array de 512 `Path` dentro de cada camada, que
  existe mesmo em camada raster. Passa a ser ponteiro, alocado só em camada
  vetorial.
- **O canvas continua 320×240 nesta fase.** O que muda é que nada mais assume
  isso.

**Pronto quando.** Todos os autotestes passam com `w`, `h` e `nlayers`
vindos do documento, e um autoteste cria um documento de 5 camadas.

### 0.3 Compositor com caches abaixo e acima

**Por quê.** Hoje cada camada tem uma textura 512×256 e a GPU compõe todas com
alfa normal. Isso trava duas coisas:

1. **Modos de mesclagem.** A mistura fixa da PICA200 faz multiplicar, tela e
   adição com fatores de blend. Sobrepor, luz suave, diferença, matiz e
   similares ela não faz.
2. **Número de camadas.** Cada camada a mais custa 512 KB de textura. Com 16
   camadas e um canvas maior, a memória linear acaba.

**Como.** Três texturas, qualquer que seja o número de camadas:

```
below  -> tudo abaixo da camada ativa, composto na CPU com os modos certos
active -> a camada ativa, enviada a cada quadro do traço como hoje
above  -> tudo acima dela, composto na CPU
```

- `below` e `above` são recompostos só quando muda a camada ativa, a ordem,
  a visibilidade, a opacidade ou o modo de alguma camada. **Não a cada
  traço.**
- Se a camada ativa usa modo normal, a GPU desenha `below`, `active` e
  `above` como hoje. Se usa outro modo, a CPU compõe `below` + `active` no
  retângulo sujo do traço e envia esse resultado. Custo: o laço de mistura
  sobre o retângulo do traço, que já é o que o pincel percorre.
- Com o modo da camada de cima diferente de normal, `above` também não pode
  ser só sobreposto. Nesse caso a CPU compõe tudo no retângulo sujo, numa
  textura única. É o caminho lento, e só existe quando há modo não-normal
  acima da ativa.
- As miniaturas da tela de cima saem de um cache de 80×60 por camada,
  atualizado ao fim de cada traço, e não da textura da camada.
- `flatten` (exportação de PNG, time-lapse) passa a usar a mesma função de
  composição da CPU, então tela e arquivo nunca divergem.

**Custo [console].** Compor 76.800 px com um modo simples é um laço de alguns
milissegundos a 268 MHz. Medir no Old 3DS: se recompor `below` ao trocar de
camada passar de ~50 ms, mostrar o spinner que já existe (`busyBegin`).

**Arquivos.** `main.c` (inicialização das texturas, laço de desenho,
`flatten`), um novo `compor.h`.

**Pronto quando.** Com tudo em modo normal, a tela e o PNG exportado são
iguais, byte a byte, ao que sai hoje (autoteste: compor na CPU e comparar com
o `flatten` atual).

### 0.4 Desfazer por retângulo comprimido

**Por quê.** Cada passo raster guarda a camada inteira: 300 KB, 16 passos,
4,8 MB. O próprio MVP marcou isto como atalho até o canvas crescer. Com mais
camadas, máscaras e seleção, há operações novas para desfazer, e 16 passos
ficam curtos (Procreate e Fresco guardam dezenas).

**Como.**

- Entrada de pixels guarda o **retângulo** afetado, recortado do estado
  anterior e comprimido com zlib nível 1. Um traço de line art comprime 10 a
  20 vezes. Isso volta à ideia original do MVP, mas sem crescer o retângulo
  durante o traço: o traço já desenha sobre `strokeBase`, que é a cópia do
  estado anterior. Ao soltar, calcula o retângulo sujo e comprime dali.
- Limite por **bytes**, não por número de passos: 8 MB no Old 3DS, 24 MB no
  New 3DS. Descarta os mais antigos. Na prática, 64 ou mais passos.
- Novos tipos de entrada, todos pelo mesmo `switch` de `undoStep`:
  `UK_LAYER_ADD`, `UK_LAYER_DEL`, `UK_LAYER_ATTR` (opacidade, modo, flags,
  nome), `UK_LAYER_ORDER`, `UK_MASK`, `UK_SEL` (seleção), `UK_FRAME` (fase
  7).
- Atalho direto (ver 0.6) além do menu.

**Pronto quando.** O autoteste de desfazer que já existe passa, mais um que
faz 100 traços pequenos e desfaz todos até o hash inicial.

### 0.5 Orçamento de memória por modelo

**Como.** `APT_CheckNew3DS` na inicialização escolhe uma tabela de limites:

| Limite | Old 3DS | New 3DS |
|---|---|---|
| Camadas por documento | 8 | 16 |
| Bytes de desfazer | 8 MB | 24 MB |
| Quadros de animação | 48 | 120 |
| Canvas máximo | 640×480 | 1024×768 |

Os números são o ponto de partida **[console]**. No início, mede
`osGetMemRegionFree(MEMREGION_APPLICATION)` e `linearSpaceFree()`. Se
sobrar menos que o previsto (por exemplo, `.3dsx` aberto por um launcher que
deixa pouca memória), reduz a tabela, e a tela inicial mostra o limite em
vigor quando ele for menor que o normal.

**Pronto quando.** Criar camadas, quadros ou passos além do limite dá um aviso
(`lockWarn` já existe), nunca uma falha de alocação.

### 0.6 Mapa dos botões livres

**Decidido em 8/12/2026: nenhum por enquanto.** Os botões livres continuam sem
função no editor, e desfazer e refazer ficam só no menu do `L`. A proposta
abaixo fica registrada para rever depois de usar no console.

No editor hoje: Y/X/B/A escolhem ferramentas, `L` abre o menu, `R` trava a
proporção, o Circle Pad faz o zoom. **Livres: D-pad, Select, Start, ZL, ZR e
C-stick.** O último commit tirou deles as funções de propósito, para
simplificar. A proposta para devolver alguns era:

| Botão | Proposta | Por quê |
|---|---|---|
| D-pad ← / → | Desfazer / refazer | É o gesto de dois dedos do Procreate. A mão esquerda já está no D-pad. |
| D-pad ↑ / ↓ | Camada acima / abaixo (na fase 7, quadro seguinte / anterior) | Trocar de camada é frequente com 8+ camadas. |
| Select (segurar) | Conta-gotas enquanto segura | No Procreate é tocar e segurar com o dedo, gesto que o painel de um ponto não distingue de desenhar. |
| ZL / ZR (New 3DS) | Diminuir / aumentar o pincel | Atalho; no Old 3DS continua pelo menu. |
| C-stick (New 3DS) | Andar pela vista | Hoje é arrastar no modo Mover. |
| Start | Livre | Reservado. |

Nenhuma funcionalidade pode **depender** de ZL, ZR ou C-stick, porque o Old
3DS não tem esses botões.

---

## Fase 1 — Camadas

Depende de 0.1 a 0.5.

**Feita em 8/12/2026.** Testada no PC (`make test`) e no emulador; falta o
console. O texto abaixo é o plano. O que ficou diferente dele:

- **1.1** — a aba Camadas virou um painel na tela de baixo inteira, com uma
  folha de opções. O limite é o da memória: 8 camadas no Old 3DS e 16 no New.
  Reordenar, ocultar e bloquear passaram a entrar no desfazer. Mesclar mantém
  as curvas só quando as duas são vetoriais sem opacidade, modo ou máscara; nos
  outros casos vira raster, e é aproximado se a de baixo tem modo não normal.
  Camada sem nome continua rotulada pela posição ("Camada 2").
- **1.2** — a barra de opacidade é uma só, da camada escolhida, e não uma por
  linha.
- **1.3** — os modos não normais compõem o desenho inteiro na CPU. A fluidez
  disso não foi medida no console.
- **1.4** — só em camada raster. Balde e ajustes ainda não existem.
- **1.6** — o pincel esconde e a borracha mostra, em vez de pintar com preto e
  branco. Aplicar a máscara numa vetorial a transforma em raster.

### 1.1 Camadas sem limite fixo

- Aba Camadas do menu: lista com rolagem (o padrão da lista de elementos,
  `elementos.h`, serve) e barra de ações: **nova raster**, **nova vetorial**,
  **duplicar**, **apagar**, **mesclar com a de baixo**, **renomear**.
- Renomear usa o teclado do sistema (`swkbd`), como a tela inicial já faz.
- Mesclar uma camada vetorial com uma raster assa os caminhos na raster:
  operação destrutiva, com um passo de desfazer.
- Mesclar duas vetoriais junta as listas de caminhos, sem assar.
- A tela de cima mostra as camadas na lista que cabe nela (até 6 visíveis,
  com a ativa sempre à vista).

### 1.2 Opacidade da camada

Um `u8` por camada, usado na composição (0.3). Barra na linha da camada.

### 1.3 Modos de mesclagem

Na composição da CPU, um `switch` por modo sobre os canais em ponto fixo:

- **Primeiro lote:** normal, multiplicar, tela, sobrepor, escurecer,
  clarear, adição, diferença.
- **Segundo lote:** luz suave, luz forte, subexposição de cor, superexposição
  de cor, matiz, saturação, cor, luminosidade.

Exportação: no PNG sai composto; no SVG, `style="mix-blend-mode:multiply"`
no grupo da camada (o CSS tem todos esses modos); no PSD (8.1), a chave de
4 letras correspondente.

**Autoteste:** um pixel conhecido por modo, com valores de referência
calculados à mão.

### 1.4 Bloquear alfa

Flag por camada. No `paintPixel`, quando ligada, o alfa do destino não muda: só
a cor. Funciona com pincel, balde e ajustes.

### 1.5 Máscara de recorte

Flag por camada: a camada usa o alfa da primeira camada sem recorte abaixo
dela como máscara. Na composição, é multiplicar o alfa pelo da base antes de
misturar. Marcação na lista: indentação e uma seta.

### 1.6 Máscara de camada

- Buffer `u8` de `w×h` por camada (76,8 KB em 320×240), criado sob demanda.
- Na lista, tocar a miniatura da máscara troca o alvo da pintura entre a
  camada e a máscara. Pintando na máscara, o pincel grava cinza (preto
  esconde, branco mostra) e a cor da paleta é ignorada.
- Composição: alfa da camada × máscara.
- Ações: aplicar (assa na camada e apaga a máscara), apagar, inverter.
- Em camada vetorial, a máscara se aplica ao resultado assado. Os caminhos
  não mudam, e o SVG exporta a máscara como `<mask>` com imagem embutida.

---

## Fase 2 — Seleção e transformação raster

Hoje só existe seleção de caminhos vetoriais. Esta fase traz seleção de
pixels. Depende da fase 1, porque "copiar a seleção para uma nova camada"
precisa de camadas sem limite.

**Feita em 8/12/2026.** Testada no PC (`make test`) e no emulador; falta o
console. O texto abaixo é o plano. O que ficou diferente dele:

- **2.1** — a ferramenta entra só pelo botão **Seleção** do menu, sem botão
  físico. A seleção não é gravada no arquivo. O pincel e a borracha respeitam a
  seleção em camada raster e na máscara; traço vetorial, a prévia do arrasto
  das formas e o **Limpar** da camada a ignoram. O contorno é extraído como
  trechos retos emendados, aparece só na tela de baixo e, em curvas, é um
  xadrez que anda.
- **2.5** — copiar e recortar criam a camada num passo só; não há área de
  transferência.
- **2.6** — a prévia não aplica a máscara nem o recorte da camada. A seleção
  acompanha o resultado, limitada à caixa do conteúdo.
- **2.7** — voltar para **Livre** parte da caixa em volta da forma atual. As
  bordas do deformar não são suavizadas.
- **2.8** — o arraste já reamostra em resolução cheia, sem prévia reduzida. O
  desempenho no console não foi medido.

### 2.1 Máscara de seleção e contorno animado

- `u8 sel[w×h]` global, 0 a 255 (borda suave possível). Vazia = tudo
  selecionado.
- **Toda ferramenta raster respeita a seleção**: `plot` multiplica a
  cobertura pela seleção. Uma multiplicação a mais por pixel.
- Contorno animado ("formigas"): na criação da seleção, extrai as bordas como
  segmentos (marching squares numa grade de 1 px) e desenha na GPU como
  linhas tracejadas que se deslocam. Recalcula só quando a seleção muda.
- Nova ferramenta no menu ou num quinto botão. **Decidir nesta fase**: Y/X/B/A
  estão tomados, e a seleção pode entrar como submodo do Mover numa camada
  raster.

### 2.2 Retângulo e elipse

Arrasto, como as formas que já existem (inclusive `R` para travar a
proporção). Modificadores pela barra de ações da seleção: substituir,
adicionar, subtrair, intersectar.

### 2.3 Laço

- **À mão livre**: os pontos do traço fecham um polígono; preenchimento
  scanline par/ímpar (o mesmo do vetor) gera a máscara.
- **Poligonal**: cada toque é um vértice, tocar perto do primeiro fecha. Na
  tela resistiva é o modo mais preciso, porque cada vértice é um toque, não
  um arrasto.

### 2.4 Varinha mágica

Flood fill por scanline com pilha explícita (sem recursão), com limiar de 0 a
100% na distância de cor. Opções: contíguo ou global; amostrar a camada ou a
imagem composta. O mesmo código serve ao balde (3.8).

### 2.5 Operações sobre a seleção

Inverter, limpar, preencher com a cor, copiar e colar (vira camada nova),
recortar e colar, **suavizar a borda** (desfoque da máscara: usa o desfoque da
4.5, então a 4.5 adianta o laço de desfoque para cá) e **expandir/contrair**
(dilatação e erosão de N px).

### 2.6 Transformação livre de pixels

- Ao entrar, recorta a seleção (ou a camada inteira) para um buffer flutuante.
- **Prévia na GPU**: o buffer vai para uma textura e é desenhado como um quad
  girado e escalado. Custa nada por quadro, e é a mesma técnica que o zoom já
  usa.
- Ao confirmar, a CPU reamostra com interpolação bilinear para a camada. Uma
  vez só.
- Controles: as 8 alças e a alça de giro que a seleção vetorial já tem.
  Reaproveitar o código delas.

### 2.7 Distorcer e deformar

- **Distorcer**: 4 cantos livres; homografia 3×3 resolvida a partir dos 4
  pares de pontos; mapeamento inverso por pixel com bilinear.
- **Deformar**: malha 4×4 de pontos de controle (um retalho Bézier bicúbico);
  prévia na GPU como malha de triângulos 16×16 com a textura.
- Prévia barata, confirmação na CPU, como na 2.6.

### 2.8 Liquify

- Campo de deslocamento em meia resolução (160×120 × 2 × `s16` = 76,8 KB),
  aplicado sobre uma cópia da camada original tirada ao entrar.
- Pincéis: empurrar, girar à direita e à esquerda, apertar, expandir,
  reconstruir (puxa o campo de volta a zero).
- A cada quadro, reamostra só o retângulo do pincel.
- **[console]**: com raio 32 são ~13 mil pixels reamostrados por quadro. No
  Old 3DS isso deve caber; se não couber, prévia em meia resolução durante o
  arraste.

---

## Fase 3 — Pincel e pintura

O pincel de hoje é uma máscara redonda pré-calculada (`buildMask`) com
dureza fixa. Esta fase transforma isso num motor de pincel. Pode começar logo
depois da fase 0: não depende de camadas nem de seleção.

**Feita em 8/12/2026, menos a 3.9.** Testada no PC (`make test`) e no
emulador; falta o console. O texto abaixo é o plano. O que ficou diferente dele:

- **3.1** — o pincel guarda o nome das imagens, não os ponteiros, e o caminho
  vetorial aponta para uma tabela de pincéis gravada no próprio desenho (até 32
  diferentes), não para a biblioteca. O motor saiu de `main.c` para
  `tinta.h`; o Redondo desenha pixel a pixel como antes.
- **3.2** — são 15 embutidos além do Redondo: os 12 do plano, mais aquarela,
  misturar e borrar. A borracha tem o próprio pincel.
- **3.3** — são cinco abas (a quinta é **Mistura**).
- **3.4** — a faixa de velocidade (60 a 600 px/s de tela) é um chute: falta
  calibrar no console. No vetor, a espessura por velocidade vira espessura por
  nó; a opacidade por velocidade se perde.
- **3.6** — só em camada raster.
- **3.8** — o balde entra pelo menu, como a seleção. Não preenche camada
  vetorial nem máscara.
- **3.9** — não feita.

### 3.1 Motor de pincel paramétrico

```c
typedef struct {
	char  name[24];
	u8    shape;        // redondo, quadrado, chato ou textura
	u8   *tip;          // ponta em escala de cinza, até 64×64; NULL = procedural
	u8    hardness;     // borda da ponta procedural
	u8    spacing;      // % do diâmetro (hoje fixo em 25%)
	u8    scatter;      // deslocamento aleatório perpendicular ao traço
	u8    rotMode;      // fixa, segue o traço ou aleatória
	s16   angle;
	u8   *grain;        // textura do papel, em coordenadas do canvas, até 128×128
	u8    grainDepth;
	u8    taperIn, taperOut;   // afinamento no início e no fim, em px
	s8    speedSize, speedOpacity;   // dinâmica por velocidade (3.4)
	u8    flow;         // quanto cada estampa deposita
	bool  buildUp;      // estampas se somam (aerógrafo) ou não (hoje)
} Brush;
```

- O laço continua o mesmo: `segment` → `stamp` → `plot`. Muda só a máscara
  de cada estampa (girada e escalada a partir de `tip`) e a multiplicação
  pela granulação.
- A semântica de opacidade de hoje (`strokeBase` + cobertura máxima) é o modo
  `buildUp = false`. O aerógrafo usa `buildUp = true`.
- **Custo [console]**: uma ponta de 64×64 girada custa uma amostragem
  bilinear por pixel. Pré-calcular 16 rotações da ponta ao escolher o pincel
  troca CPU por 64 KB.
- **Camada vetorial**: o caminho guarda o índice do pincel. Assar usa o mesmo
  motor. O SVG só sabe exportar o pincel redondo: os outros saem como
  contorno simples, e isso tem que ser avisado na exportação.

### 3.2 Biblioteca de pincéis

Uns 12 embutidos no `romfs`: lápis HB, lápis 6B, caneta técnica, nanquim,
marcador, aerógrafo macio, aerógrafo duro, carvão, giz, pastel seco, pincel
chato e pontilhado.

Formato: um arquivo de texto `chave=valor` por pincel, mais as pontas e
granulações em PNG, em `romfs:/pinceis/` (embutidos) e
`sdmc:/3dsilu/pinceis/` (do usuário). O menu Ferramenta ganha uma linha
"Pincel" que abre a lista, com uma amostra de traço de cada um desenhada na
primeira abertura e guardada em cache.

### 3.3 Estúdio de pincel

Tela cheia na de baixo:

- metade de baixo: os parâmetros da 3.1 em barras, separados em abas
  (Forma, Traço, Granulação, Dinâmica);
- metade de cima: área de rabisco para testar;
- a tela de cima mostra a ponta, a granulação e um traço de referência que
  se redesenha a cada mudança.

Salvar como novo pincel ou sobrescrever um do usuário. Os embutidos não se
sobrescrevem.

### 3.4 Dinâmica por velocidade

- Velocidade = distância entre amostras ÷ tempo (`svcGetSystemTick`),
  suavizada com EMA, normalizada por uma faixa calibrada.
- `speedSize` e `speedOpacity` de −100 a +100%: positivo engrossa com a
  velocidade; negativo afina (o efeito de nanquim).
- Afinamento no início e no fim: hoje o vetor tem `taperRadius`; o raster
  passa a usar a mesma regra.
- **[console]**: a faixa de velocidades da caneta no painel resistivo não
  existe no Azahar, onde o mouse anda bem mais rápido. Calibrar no console
  antes de fechar os valores padrão.

### 3.5 Estabilização

Hoje é EMA em quatro níveis. Somar dois modos, como o Procreate:

- **Corda** (StreamLine): o ponto desenhado só anda quando a caneta se afasta
  dele mais que o raio da corda (0 a 24 px), e então anda o excedente. O
  traço sai liso sem atrasar nas curvas.
- **Média móvel** em janela de N amostras, para tremor fino.
- Os dois entram antes de `sampAdd` e de `segment`, então valem para raster e
  vetor.
- **Ao soltar**, a corda "alcança" a caneta, senão o fim do traço fica curto.
- **[console]**: o tremor do painel resistivo é diferente do da mão no mouse.

### 3.6 Borrar e misturar

- Cada estampa amostra a cor sob a ponta (média ponderada pela máscara) e a
  mistura com a cor que o pincel carrega. A próxima estampa deposita essa
  mistura.
- "Borrar" é força 100% sem cor própria; "misturar" usa a cor da paleta como
  carga inicial.
- Amostrar a camada ativa ou a imagem composta (opção do pincel).

### 3.7 Aquarela simplificada

O que dá para fazer sem simular fluido:

- **Borda molhada**: ao fim do traço, escurece a faixa onde `strokeCov` cai
  de 1 para 0 (gradiente da cobertura). Esse é o efeito mais reconhecível da
  aquarela.
- **Granulação** forte do papel (3.1) e **opacidade baixa com acúmulo**
  (`buildUp`).
- Variação de cor por estampa (jitter de matiz e valor).

Não espalha nem escorre depois do traço. Essa parte é a do fluido, que fica de
fora.

### 3.8 Balde de tinta raster

- O flood fill da 2.4, com limiar.
- **Referência**: camada ativa ou imagem composta. É assim que se pinta por
  baixo da line art: o balde lê a line art da camada de cima e pinta na de
  baixo.
- **Fechar frestas**: dilata as barreiras N px (0 a 4) antes de preencher,
  para que uma linha com um pixel aberto não vaze.
- **Expandir** 1 ou 2 px depois do preenchimento, para entrar embaixo do
  antisserrilhado da linha.
- Arrastar depois de tocar ajusta o limiar ao vivo, como no Procreate.

### 3.9 Importar pincéis

Opcional e o último da fase.

- **`.brushset` / `.brush` do Procreate**: é um zip com `Shape.png`,
  `Grain.png` e um plist binário com os parâmetros. Ler as duas imagens é
  fácil (zip + o PNG que já existe). O plist binário tem dezenas de chaves sem
  documentação oficial: mapear só espaçamento, dispersão e tamanho, e avisar
  que o resto é aproximado.
- **`.abr` do Photoshop**: só pincéis por amostra (bitmap). Os procedurais
  ficam de fora.
- O leitor de zip é compartilhado com a 6.3: diretório central + inflate cru
  do zlib que já está no projeto.
- Os arquivos chegam ao cartão pelo servidor Wi-Fi (8.5) ou copiados à mão.

---

## Fase 4 — Ajustes e filtros

**Infraestrutura comum, que é metade do trabalho:**

- Os ajustes valem para a camada ativa e respeitam a seleção (2.1).
- Em camada vetorial, os de cor (4.1, 4.2, 4.4) mudam o `rgba` de cada
  caminho. Os de pixel (desfoque, nitidez) pedem para rasterizar a camada
  antes, com confirmação.
- **A tela de cima vira a prévia**: ela já mostra o canvas inteiro. A de
  baixo mostra os controles do ajuste num painel modal. É o mesmo arranjo da
  paleta hoje.
- Prévia em tempo real: aplica numa cópia em meia resolução enquanto a barra
  é arrastada e em resolução cheia quando ela solta.
- Cada aplicação é um passo de desfazer (`UK_PIXELS` ou `UK_NODES`).

### 4.1 Matiz, saturação e brilho

RGB → HSV → desloca → RGB por pixel, com tabela para a parte cara. A
conversão já existe em `paleta.h`.

### 4.2 Brilho e contraste, balanço de cor

Uma LUT de 256 entradas por canal, montada a partir das barras.

### 4.3 Curvas

- Curva composta e por canal (R, G, B), 2 a 8 pontos.
- Spline monotônica (Fritsch–Carlson), que nunca passa de 0..255 nem
  inverte, avaliada numa LUT de 256.
- Editor na tela de baixo: 256×160 com os pontos para arrastar.

### 4.4 Mapa de gradiente

- Luminância de cada pixel → posição num gradiente de 2 a 5 paradas → cor.
- Uns 8 presets, e editar as paradas com a paleta.
- O editor de gradiente serve depois para uma ferramenta de gradiente, se
  alguém pedir.

### 4.5 Desfoque gaussiano e de movimento

- **Gaussiano**: três passadas de box blur separável, que dão uma boa
  aproximação. O custo é O(1) por pixel, qualquer que seja o raio. Em alfa
  pré-multiplicado, senão a borda de um traço sobre transparente escurece.
- **Movimento**: média ao longo de uma direção, com o ângulo dado por um
  arrasto na tela de baixo.
- **[console]**: o gaussiano em 320×240 deve ficar em poucas dezenas de ms no
  Old 3DS. Em 1024×768 (fase 9), dez vezes mais.

### 4.6 Nitidez e ruído

- Nitidez: máscara de nitidez = original + k × (original − desfocado),
  reaproveitando a 4.5.
- Ruído: monocromático ou colorido, com semente fixa por aplicação.

### 4.7 Ajuste aplicado com o pincel

O ajuste é calculado na camada inteira, mas só aparece onde o pincel passa.
Usa a máscara de camada (1.6) internamente: a prévia é o ajuste com uma
máscara vazia, e pintar enche a máscara. Ao confirmar, aplica e descarta a
máscara.

---

## Fase 5 — Construção: formas, guias, pen tool e texto

**Feita em 8/12/2026.** Testada no PC (`make test`) e no emulador; falta o
console. O texto abaixo é o plano. O que ficou diferente dele:

- Caneta, texto e guias ficam numa aba nova do menu, **Criar**.
- **5.1** — há um botão **Auto** para desligar; `R` também força linha em 45° e
  triângulo equilátero. A elipse é ajustada por mínimos quadrados comum, não
  por Fitzgibbon. Os 0,4 s são um chute: falta calibrar no console.
- **5.2** — o espelho vivo vem ligado e acaba ao separar o grupo. Texto, balde
  e a borracha vetorial não são espelhados.
- **5.3** — o encaixe também vale para nó arrastado e para o centro de simetria,
  e não mexe em elipse nem em arco.
- **5.4** — liga e desliga por um botão na tela de baixo, no menu ou no ajuste
  das guias, não pelo Select.
- **5.5** — a caneta também funciona em camada raster. Não há lupa: o modo nós
  não tem uma.
- **5.6** — `pathFlags` não tinha bit livre: o preenchimento não-zero vai num
  bloco novo do arquivo (`PFIL`), que versões antigas ignoram. As fontes são as
  DejaVu (licença livre própria, não OFL). O texto sai sem contorno, tem até
  100 letras e não se edita depois; abrir o menu ou trocar de ferramenta o
  coloca.
- Com zoom, uma camada de texto com mais de 80 contornos é mostrada pelo bitmap,
  não redesenhada como curva.

### 5.1 QuickShape

- Parar a caneta parada por ~400 ms no fim do traço (sem soltar) dispara o
  reconhecimento **[console: o tempo]**.
- Candidatos, em ordem:
  1. **Linha**: ajuste por PCA. Aceita se o desvio máximo for menor que ~4% do
     comprimento.
  2. **Elipse ou círculo**: o traço quase fecha (ponta perto do início);
     ajuste algébrico de Fitzgibbon.
  3. **Polígono**: RDP com tolerância alta (o RDP já existe); 3 cantos dão
     triângulo, 4 dão quadrilátero.
  4. **Arco**: não fecha e o ajuste de círculo tem erro baixo.
  5. **Polilinha**, se nada acima servir.
- Reconhecida a forma, o traço é trocado por ela na hora. Continuar
  segurando e arrastar ajusta tamanho e giro. `R` segurado força o círculo e o
  quadrado (é o que `R` já faz nas formas).
- Numa camada vetorial, o resultado é um caminho comum, editável em nós como
  qualquer forma de hoje. Na raster, é assado com o pincel atual.

### 5.2 Simetria

- Tipos: vertical, horizontal, quadrante, radial (2 a 12 setores), com
  centro móvel.
- **Raster**: `stamp` chama a si mesmo em cada ponto espelhado. Custo
  multiplicado pelo número de cópias.
- **Vetor**: ao soltar, o caminho é duplicado, transformado e **agrupado**
  com as cópias (o agrupamento já existe). Opção de "espelhar ao vivo": as
  cópias seguem o original enquanto ele é editado em nós, até desagrupar.
- Eixo desenhado na GPU, por cima do canvas, numa cor discreta. Uma guia não é
  interface fixa, então não fere a regra de "a tela de baixo é só tela".

### 5.3 Grade e grade isométrica

- Grade quadrada (espaçamento 4 a 64 px) e isométrica (30°).
- **Encaixe** opcional: nós de formas, da pen tool e de QuickShape caem na
  interseção mais próxima a menos de 4 px.

### 5.4 Perspectiva com assistência

- 1, 2 ou 3 pontos de fuga, que podem ficar fora do canvas. Arrastá-los na
  tela de baixo com o zoom afastado. A tela de cima mostra as linhas
  inteiras.
- **Assistência**: nos primeiros 8 px do traço, escolhe a direção mais
  próxima entre as linhas de fuga que passam pelo ponto (mais horizontal e
  vertical). Daí em diante, projeta o traço nela.
- Ligar e desligar a assistência sem sair da guia (Select, se a 0.6 for
  aceita).

### 5.5 Pen tool

O MVP deixou de fora com um gatilho. Entra agora porque está nas duas
referências e porque o editor de nós já tem quase tudo:

- Toque = nó de canto. Toque e arrasto = nó suave, com o arrasto puxando a
  alça de saída (a de entrada espelha).
- Tocar perto do primeiro nó fecha. `B` termina aberto.
- Cada nó é um passo de desfazer até terminar. Depois disso, o caminho
  inteiro é um passo só.
- O cursor fino e a lupa do modo nós servem aqui também.

### 5.6 Texto

- Digitação pelo teclado do sistema (`swkbd`), que devolve UTF-8 com acentos.
- **Fonte**: a fonte do sistema do 3DS é bitmap e não tem contornos, então não
  vira vetor. Embutir 2 ou 3 fontes TTF de licença livre (OFL) no `romfs`,
  mais as do usuário em `sdmc:/3dsilu/fontes/`. Rasterizar e extrair
  contornos com `stb_truetype` (um arquivo `.h`, domínio público ou MIT).
- **Camada vetorial**: cada glifo vira caminhos fechados e preenchidos. As
  curvas quadráticas do TTF viram cúbicas sem perda de forma (c1 = p0 +
  ⅔(q − p0), c2 = p1 + ⅔(q − p1)). O texto inteiro é um **grupo**.
- **Regra de preenchimento**: o TTF usa não-zero; o preenchimento de hoje é
  par/ímpar. Para a maioria das fontes dá o mesmo resultado, mas falha em
  contornos que se sobrepõem. Somar o modo não-zero ao scanline (uma flag
  no `Path`, bit livre em `pathFlags`).
- **Camada raster**: assa o texto com antisserrilhado.
- **Versão 1**: depois de criado, o texto é só caminhos e não se edita como
  texto. **Versão 2** (se fizer falta): um bloco `TEXT` no arquivo guarda
  string, fonte, tamanho e posição, e o grupo é refeito ao editar.
- Tamanho, alinhamento, espaçamento entre letras e entre linhas num painel.

---

## Fase 6 — Cor e referência

### 6.1 Harmonia de cores

Modos complementar, complementar dividida, análoga, triádica e tetrádica.
O seletor da paleta mostra os pontos derivados no círculo e na barra; tocar
um deles escolhe aquela cor. Tudo em HSV, que é o espaço que a paleta já usa.

### 6.2 Paletas nomeadas

- Várias paletas, cada uma um arquivo em `sdmc:/3dsilu/paletas/`. A de 16
  cores de hoje vira a "Padrão".
- **Cores recentes**: as últimas 8 usadas, sempre visíveis no seletor.
- **Paleta a partir da imagem**: median cut sobre a imagem composta ou sobre
  a referência, com 8 a 30 cores.

### 6.3 Importar e exportar paletas

- `.gpl` (GIMP, Krita, Inkscape): texto, trivial.
- `.ase` (Adobe): binário com blocos, simples. Ignorar cores CMYK e LAB, ou
  convertê-las aproximadamente.
- `.swatches` (Procreate): zip com um JSON de cores em HSB. Usa o leitor de
  zip da 3.9 e um parser JSON mínimo (`jsmn`, um arquivo só).
- Exportar em `.gpl` e `.ase`.

### 6.4 Câmera e referência

**Feito antes da fase:** a camada de referência, com até 8 imagens PNG ou JPG
no canvas, fora do PNG e do time-lapse (ver o README). O conta-gotas já pega a
cor delas. Falta o que segue:

- **Fotografar a referência**: a câmera externa (serviço `cam:u`) em VGA,
  com prévia ao vivo na tela de cima. O botão `A` captura, e a foto vai para
  `sdmc:/3dsilu/referencias/` e para a camada de referência.
- **Zoom e deslocamento na referência da tela de cima** (`referencia.png`).
- **Conta-gotas na referência da tela de cima**: ela não tem toque. Abrir a
  referência temporariamente na tela de baixo, tocar para pegar a cor, e ela
  volta para cima.

---

## Fase 7 — Animação

Depende da fase 1 (camadas sem limite fixo), da 0.4 (desfazer por bytes) e da
8.3 (GIF) para exportar.

### 7.1 Quadros

**Modelo do Procreate**: com a animação ligada, cada camada é um quadro. É o
que menos inventa, porque reaproveita a lista de camadas, o desfazer, o
formato e a exportação. Camadas podem ser marcadas como **fundo** e **frente**
(aparecem em todos os quadros).

**Memória.** 48 quadros raster em 320×240 são 14 MB descomprimidos. A regra é:

- só o quadro atual e os vizinhos da casca de cebola ficam descomprimidos;
- os outros ficam comprimidos em RAM (zlib nível 1; line art comprime 10 a 20
  vezes);
- trocar de quadro descomprime ~300 KB **[console]: medir. Se passar de
  ~30 ms no Old 3DS, descomprimir o próximo em segundo plano no núcleo 1.**

Quadros vetoriais são baratos por natureza: são só listas de nós.

### 7.2 Casca de cebola

1 a 5 quadros antes e depois, cada um com opacidade decrescente, tingidos
(antes num tom, depois em outro) com `C2D_ImageTint`. Cada vizinho visível é
uma textura de 512 KB. Isso entra no orçamento da 0.5.

### 7.3 Linha do tempo e reprodução

- **Reprodução na tela de cima enquanto se desenha na de baixo.** Nenhum dos
  dois apps de referência tem duas telas, então isto é coisa própria do
  3dsilu: ver a animação rodando enquanto se corrige um quadro.
- A linha do tempo é uma faixa de miniaturas (as de 80×60 da 0.3) na tela de
  cima, com o quadro atual marcado.
- Trocar de quadro: D-pad ↑/↓ (se a 0.6 for aceita) ou tocando na faixa
  aberta na tela de baixo.

### 7.4 Velocidade e laço

1 a 30 quadros por segundo; laço, ping-pong ou uma vez; segurar um quadro por
N tempos (o "hold" do Procreate) sem duplicar a camada.

Exportar: GIF (8.3), AVI (8.4) e sequência de PNG.

---

## Fase 8 — Saída e troca de arquivos

A 8.5 pode vir antes, em qualquer ponto depois da fase 0: ela facilita tirar
arquivos do console para testar todo o resto.

### 8.1 PSD em camadas

- Cabeçalho, modo RGB 8 bits, seção de camadas, imagem composta.
- Por camada: nome (Pascal string), retângulo, opacidade, flag de recorte, a
  chave do modo (`norm`, `mul `, `scrn`, `over`, `dark`, `lite`, `lddg`,
  `diff`, `sLit`, `hLit`, `div `, `idiv`, `hue `, `sat `, `colr`, `lum `),
  máscara de camada e canais em RLE (PackBits).
- Camadas vetoriais vão assadas. O PSD não tem como receber os caminhos sem
  ir para camadas de forma, que é um formato à parte.
- ~400 linhas. Conferir abrindo em GIMP, Krita e Photopea (e no Procreate e
  no Fresco, que importam PSD).

### 8.2 PDF vetorial

- Uma página no tamanho do canvas (1 px = 0,75 pt).
- Caminhos com os operadores `m`, `c`, `h`, `S`, `f*`; pontas e junções
  redondas (`1 J 1 j`). A espessura variável sai como na exportação SVG de
  hoje (`svgTaper`): contorno preenchido.
- Camadas raster como imagem (`/FlateDecode`, o zlib já está no projeto) com
  `/SMask` para o alfa.
- Opacidade e modo da camada por `ExtGState` (`/CA`, `/ca`, `/BM`); os nomes
  dos modos do PDF coincidem com os do CSS.
- ~350 linhas. É o caminho para levar o vetor ao Illustrator e ao Fresco.

### 8.3 GIF animado

- Codificador LZW (~150 linhas).
- Paleta: se a imagem tiver até 256 cores (comum em line art), usa elas
  exatas; senão, median cut (o da 6.2) com pontilhado ordenado opcional.
- Transparência por índice, atraso por quadro, descarte "restaurar ao fundo".
- **Time-lapse em GIF**: o `.tl` guarda até 3000 quadros RGB565. Exportar
  amostrando para no máximo ~300 quadros, com a duração escolhida (5, 10 ou
  30 s), e reduzindo para 160×120 como opção para arquivos menores.

### 8.4 Time-lapse em AVI

- Codificador JPEG baseline (o `jo_jpeg`, domínio público, tem ~300 linhas;
  ou um próprio) + contêiner RIFF AVI com índice (~150 linhas).
- 30 quadros por segundo, então 3000 quadros dão 100 s de vídeo, por volta de
  15 KB por quadro: ~45 MB no cartão.
- **[console]**: codificar 3000 quadros no Old 3DS pode levar minutos. Barra
  de progresso com cancelamento, e o app não pode suspender no meio (o APT
  pode pedir: gravar o que já foi feito e retomar).
- Qualquer player toca, e o vídeo sobe em rede social depois de convertido no
  computador.

### 8.5 Servidor de arquivos pelo Wi-Fi

O substituto da nuvem, e o que resolve como os arquivos entram e saem do
console sem tirar o cartão.

- Tela própria no menu Arquivo: "Compartilhar pelo Wi-Fi". Só funciona com
  ela aberta. Nada fica escutando em segundo plano.
- `socInit` com um buffer alinhado de 1 MB; servidor HTTP/1.0 de uma conexão
  por vez na porta 8080. A tela de cima mostra `http://<ip>:8080`.
- `GET /` devolve uma página HTML com a lista de `sdmc:/3dsilu/` (desenhos,
  exportações, time-lapses) e miniaturas em PNG.
- `GET /arquivo` baixa. `POST /enviar` recebe referências, paletas, pincéis e
  fontes, e cada tipo vai para a pasta certa.
- **Segurança**: só a pasta `sdmc:/3dsilu/`; rejeitar `..`, caminhos
  absolutos e nomes com caracteres fora de uma lista; limite de tamanho no
  envio; só na rede local, sem nada exposto à internet.
- ~400 linhas.

---

## Fase 9 — Canvas maior

A última, porque multiplica o custo de tudo e porque as decisões dela
dependem de números do console. A fase 0.2 já deixou o código pronto para
isso: aqui é habilitar e medir.

- **Tamanhos** escolhidos ao criar o desenho, na tela inicial: 320×240 (o de
  hoje), 640×480 e, no New 3DS, 1024×768. O tamanho não muda depois de
  criado. Redimensionar o canvas pode vir depois, como reamostragem.
- **Texturas**: 640×480 cabe numa 1024×512 (2 MB); 1024×768, numa 1024×1024
  (4 MB). Com o compositor da 0.3, são três texturas para qualquer número de
  camadas: 6 MB e 12 MB.
- **Memória por camada raster**: 1,2 MB em 640×480; 3 MB em 1024×768. Com 16
  camadas no New 3DS, 48 MB, mais desfazer e texturas. Cabe nos 124 MB.
- **Vista**: zoom abaixo de 1 (ajustar à tela, que deixa de ser o padrão). A
  tela de cima continua mostrando o canvas inteiro, reduzido.
- **Coordenadas**: os nós guardam 1/8 px em `s16`, o que vai até 4095 px.
  Basta.
- **Time-lapse**: os quadros são reduzidos para 320×240 ao gravar, para que o
  `.tl` não cresça 10 vezes.
- **[console] Desempenho**: assar uma camada vetorial custa
  proporcionalmente à área coberta, e recompor os caches da 0.3 também.
  Medir no Old 3DS em 640×480 antes de deixar esse tamanho disponível nele.

---

## Ordem e dependências

```
0 Fundação ──┬─> 1 Camadas ──┬─> 2 Seleção ──> 4 Ajustes
             │               ├─> 7 Animação (precisa também de 8.3)
             │               └─> 8.1 PSD
             ├─> 3 Pincel (3.8 usa o flood fill da 2.4: fazer os dois juntos)
             ├─> 5 Construção
             ├─> 6 Cor e referência
             ├─> 8.5 Wi-Fi (pode vir logo depois da 0)
             └─> 9 Canvas maior (por último)
```

Ordem recomendada e o motivo de cada passo:

1. **Fase 0 inteira.** Sem ela, cada passo seguinte é retrabalho.
2. **8.5 Wi-Fi.** Pequena, e daí em diante cada teste no console fica mais
   rápido.
3. **Fase 1.** Camadas sem limite, modos e máscaras são o que mais falta para
   pintar de verdade.
4. **Fase 3**, de 3.1 a 3.5, mais 3.8. O motor de pincel, a estabilização e o
   balde. 3.6, 3.7 e 3.9 podem ficar para depois.
5. **Fase 2.** A seleção, que os ajustes usam.
6. **Fase 4.**
7. **Fase 5.** QuickShape e simetria primeiro; texto por último, porque é o
   maior.
8. **Fase 6.**
9. **8.1 a 8.4.** Exportar depois que existe tudo o que vai ser exportado
   (modos, máscaras, quadros).
10. **Fase 7.**
11. **Fase 9.**

## O que espera o console (passo 9)

Itens cujo projeto pode ser escrito agora, mas cujos números só se fecham no
hardware:

| Item | O que medir |
|---|---|
| 0.3 | Tempo de recompor os caches ao trocar de camada no Old 3DS |
| 0.5 | Memória livre de verdade pelo `.3dsx` e pela `.cia` |
| 3.1 | Custo da ponta de textura girada por estampa |
| 3.4 | Faixa de velocidades da caneta |
| 3.5 | Raio de corda confortável com o tremor do painel resistivo |
| 2.8 | Liquify em resolução cheia por quadro |
| 4.5 | Desfoque gaussiano no Old 3DS |
| 5.1 | Tempo de espera do QuickShape |
| 7.1 | Descomprimir um quadro ao trocar |
| 8.4 | Codificar o time-lapse inteiro |
| 9 | Tudo da fase |

## Riscos

- **A tela de baixo deixar de ser só tela.** O diferencial do app é não ter
  interface por cima do canvas, e cada funcionalidade desta lista pede um
  painel. A regra: **nada fixo sobre o canvas**. Painéis são modais na tela de
  baixo, fecham ao tocar fora (o padrão que já existe), e o estado
  permanente vai para a tela de cima. Guias (simetria, perspectiva, grade) e o
  contorno da seleção são exceção, porque fazem parte do desenho que se está
  fazendo.
- **Memória no Old 3DS.** Tudo passa pela tabela da 0.5, e nenhuma
  funcionalidade aloca sem consultar o orçamento.
- **Compatibilidade de arquivos.** Cada fase adiciona blocos ao formato v2,
  nunca muda um que já existe. Guardar em `testes/dados/` um projeto de
  exemplo de cada versão do app, e o `make test` abre todos.
- **Escopo.** Isto é mais de um ano de noites. Cada fase precisa terminar com
  o app usável e publicável, para que parar no meio não deixe nada quebrado.
- **Controles.** Com Y/X/B/A tomados e o D-pad livre por decisão recente,
  cada ferramenta nova disputa espaço no menu. A 0.6 ficou sem atalhos, a
  rever depois de usar no console.
