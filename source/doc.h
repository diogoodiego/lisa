// O documento: tamanho do canvas, camadas e os buffers de trabalho que
// acompanham o tamanho. Nao conhece GPU nem entrada, para o formato, o
// desfazer e a composicao serem testados no PC (testes/).

#pragma once
#include <3ds.h>
#include <stdlib.h>
#include <string.h>

#include "proj.h"
#include "vetor.h"
#include "pincel.h"
#include "refs.h"

#define DOC_W      320       // os desenhos novos
#define DOC_H      240
#define DOC_LAYERS 3
#define LAYER_MAX  16        // o formato e as miniaturas contam com isso
#define PATHS_MAX  512
#define LAYER_NAME 24
#define DOC_BRUSHES 32       // pinceis diferentes nos caminhos de um desenho

// Modos de mesclagem, na ordem em que o arquivo os numera.
enum { BL_NORMAL, BL_MULTIPLY, BL_SCREEN, BL_OVERLAY, BL_DARKEN, BL_LIGHTEN, BL_ADD, BL_DIFF,
       BL_SOFT, BL_HARD, BL_BURN, BL_DODGE, BL_HUE, BL_SAT, BL_COLOR, BL_LUM, BL_N };

// Os estados ligados de uma camada, num byte (o mesmo do arquivo).
#define LF_LOCKED 1
#define LF_HIDDEN 2
#define LF_ALPHA  4
#define LF_CLIP   8

typedef struct {
	u32  *px;              // w x h, sem folga entre as linhas
	u8   *mask;            // w x h, 255 mostra e 0 esconde; NULL sem mascara
	Path *path;            // PATHS_MAX entradas, so na vetorial
	u16   paths;           // validos agora
	u16   pathsHi;         // alocados (os acima de paths esperam refazer)
	RefItem *ref;          // REF_MAX entradas, so na de referencia
	u8    refs;            // imagens nela
	u8    kind;
	u8    opacity;         // 255 = inteira
	u8    blend;           // BL_*
	bool  locked;          // nada nela muda (menos pelo desfazer)
	bool  hidden;          // nao aparece, nao exporta e nao recebe traco
	bool  alphaLock;       // a tinta so muda a cor do que ja existe
	bool  clip;            // recortada pela primeira sem recorte abaixo
	bool  thumbDirty;      // a miniatura ficou velha
	char  name[LAYER_NAME + 1];
} Layer;

// O que se muda numa camada sem tocar no que ha nela.
typedef struct {
	u8   kind, opacity, blend, flags;
	char name[LAYER_NAME + 1];
} LayerAttr;

static struct { int w, h, n, limit; } doc = { 0, 0, 0, LAYER_MAX };
#define CANVAS_W doc.w
#define CANVAS_H doc.h

static Layer layer[LAYER_MAX];
static int   active;
static u32  *canvas;       // sempre layer[active].px
static bool  maskEdit;     // a tinta vai para a mascara da ativa
// A selecao de pixels (area.h): w x h, 255 dentro. Desligada, vale o canvas todo.
static u8   *areaMask, *areaWork;
static bool  areaOn;
static u32   areaSerial;   // muda quando a selecao muda
// Os pinceis dos caminhos. So cresce enquanto o documento esta aberto (o
// desfazer guarda os indices); o arquivo leva os que estao em uso.
static Brush docBrush[DOC_BRUSHES];
static int   docBrushN;
static int   dirtyX0, dirtyY0, dirtyX1, dirtyY1;   // o que mudou na ativa desde o envio
static bool  projDirty;
static bool  tlPending;    // ha acao nova para o time-lapse

// Alocados quando o tamanho muda, nunca durante o desenho.
static u32 *strokeBase;    // a camada antes do traco translucido
static u8  *strokeCov;     // maior cobertura que o traco ja deu em cada pixel
static u32 *editBase;      // camada assada sem o caminho em edicao
static u32 *bakeMark;      // marca do preenchimento
static u8  *tlRaw, *tlZ;   // quadro do time-lapse, cru e comprimido
static size_t tlZCap;

// definidos por quem desenha (nos testes do PC, por stubs)
static void bakeLayer(int li);
static void vistaInvalidate(void);
static bool undoResize(int w, int h);
static void undoClear(void);

static const Brush *pathBrush(const Path *p)
{
	return p->brush && p->brush <= docBrushN ? &docBrush[p->brush - 1] : &BRUSH_PLAIN;
}

// O numero de `b` num caminho. O que so vale na hora (velocidade, borrar) sai.
static u8 docBrushIndex(const Brush *b)
{
	Brush c = *b;
	c.speedSize = c.speedOpacity = 0;
	c.mix = c.ink = c.sampleAll = 0;
	if (brushIsPlain(&c)) return 0;
	for (int i = 0; i < docBrushN; i++)
		if (!memcmp(&docBrush[i], &c, sizeof c)) return i + 1;
	if (docBrushN >= DOC_BRUSHES) return 0;
	docBrush[docBrushN] = c;
	return ++docBrushN;
}

// Ha caminho que as curvas desenhadas pela GPU nao representam?
static bool layerTextured(const Layer *L)
{
	for (int k = 0; k < L->paths; k++)
		if (!brushIsSolid(pathBrush(&L->path[k]))) return true;
	return false;
}

static void docDirty(int x0, int y0, int x1, int y1)
{
	if (dirtyX1 <= dirtyX0) {
		dirtyX0 = x0; dirtyY0 = y0; dirtyX1 = x1; dirtyY1 = y1;
		return;
	}
	if (x0 < dirtyX0) dirtyX0 = x0;
	if (y0 < dirtyY0) dirtyY0 = y0;
	if (x1 > dirtyX1) dirtyX1 = x1;
	if (y1 > dirtyY1) dirtyY1 = y1;
}

static void docDirtyAll(void) { docDirty(0, 0, doc.w, doc.h); }
static void docClean(void)    { dirtyX0 = dirtyY0 = dirtyX1 = dirtyY1 = 0; }

static void setActive(int i)
{
	active = i;
	canvas = layer[i].px;
	maskEdit = false;
	vistaInvalidate();
}

// grupo e bloqueio vao nos bits livres do byte: arquivo antigo abre igual
static u8 pathFlags(const Path *p)
{
	return (p->closed ? 1 : 0) | (p->filled ? 2 : 0) | (p->group << 2) | (p->locked ? 0x80 : 0);
}

static void pathSetFlags(Path *p, u8 f)
{
	p->closed = f & 1; p->filled = f & 2; p->group = (f >> 2) & 31; p->locked = f & 0x80;
}

static u8 layerFlags(const Layer *L)
{
	return (L->locked ? LF_LOCKED : 0) | (L->hidden ? LF_HIDDEN : 0) |
	       (L->alphaLock ? LF_ALPHA : 0) | (L->clip ? LF_CLIP : 0);
}

static void layerSetFlags(Layer *L, u8 f)
{
	L->locked    = f & LF_LOCKED;
	L->hidden    = f & LF_HIDDEN;
	L->alphaLock = f & LF_ALPHA;
	L->clip      = f & LF_CLIP;
}

static void layerFree(Layer *L)
{
	for (int i = 0; i < L->pathsHi; i++) pathFree(&L->path[i]);
	free(L->path);
	refListDrop(L->ref, L->refs);
	free(L->ref);
	free(L->px);
	free(L->mask);
	memset(L, 0, sizeof *L);
}

// A lista de caminhos so existe na vetorial e a de imagens so na de
// referencia. So chame com a camada vazia.
static bool layerSetKind(Layer *L, u8 kind)
{
	if (kind == LK_VECTOR && !L->path) {
		L->path = (Path *)calloc(PATHS_MAX, sizeof(Path));
		if (!L->path) return false;
	} else if (kind != LK_VECTOR) {
		for (int i = 0; i < L->pathsHi; i++) pathFree(&L->path[i]);
		free(L->path);
		L->path = NULL;
		L->paths = L->pathsHi = 0;
	}
	if (kind == LK_REF && !L->ref) {
		L->ref = (RefItem *)calloc(REF_MAX, sizeof(RefItem));
		if (!L->ref) return false;
	} else if (kind != LK_REF) {
		refListDrop(L->ref, L->refs);
		free(L->ref);
		L->ref = NULL;
		L->refs = 0;
	}
	L->kind = kind;
	return true;
}

// Camada nova, vazia, em memoria zerada.
static bool layerAlloc(Layer *L, int w, int h, u8 kind)
{
	memset(L, 0, sizeof *L);
	L->opacity = 255;
	L->thumbDirty = true;
	L->px = (u32 *)calloc((size_t)w * h, 4);
	if (L->px && layerSetKind(L, kind)) return true;
	layerFree(L);
	return false;
}

static LayerAttr layerAttr(const Layer *L)
{
	LayerAttr a;
	memset(&a, 0, sizeof a);          // quem compara usa memcmp
	a.kind = L->kind; a.opacity = L->opacity; a.blend = L->blend; a.flags = layerFlags(L);
	memcpy(a.name, L->name, sizeof a.name);     // o resto e sempre zero
	return a;
}

// Trocar o tipo so vale para camada vazia; quem pede confere.
static bool layerSetAttr(Layer *L, const LayerAttr *a)
{
	if (a->kind != L->kind) {
		if (!layerSetKind(L, a->kind)) return false;
		memset(L->px, 0, (size_t)doc.w * doc.h * 4);
		L->thumbDirty = true;
	}
	L->opacity = a->opacity;
	L->blend = a->blend;
	layerSetFlags(L, a->flags);
	memcpy(L->name, a->name, sizeof L->name);
	return true;
}

// Copia caminhos de `src` para o fim de `dst` (vetorial, com espaco).
static bool pathsAppend(Layer *dst, const Layer *src)
{
	for (int k = 0; k < src->paths; k++) {
		Path p = src->path[k];
		p.n = (Node *)malloc(sizeof(Node) * p.count);
		if (!p.n) return false;
		memcpy(p.n, src->path[k].n, sizeof(Node) * p.count);
		dst->path[dst->paths++] = p;
		dst->pathsHi = dst->paths;
	}
	return true;
}

// Copia inteira de uma camada, com memoria propria.
static bool layerCopy(Layer *dst, const Layer *src)
{
	size_t n = (size_t)doc.w * doc.h;
	if (!layerAlloc(dst, doc.w, doc.h, src->kind)) return false;
	LayerAttr a = layerAttr(src);
	layerSetAttr(dst, &a);
	memcpy(dst->px, src->px, n * 4);
	if (src->mask) {
		dst->mask = (u8 *)malloc(n);
		if (!dst->mask) { layerFree(dst); return false; }
		memcpy(dst->mask, src->mask, n);
	}
	if (src->kind == LK_VECTOR && !pathsAppend(dst, src)) { layerFree(dst); return false; }
	if (src->kind == LK_REF) {
		refListCopy(dst->ref, src->ref, src->refs);
		dst->refs = src->refs;
	}
	return true;
}

// Reassa os pixels de uma camada de referencia. `smooth` falso e o rascunho de
// enquanto se arrasta.
static void refBake(int li, bool smooth)
{
	Layer *L = &layer[li];
	refBakeInto(L->px, doc.w, doc.h, L->ref, L->refs, smooth);
	L->thumbDirty = true;
	if (li == active) docDirtyAll();
	else              vistaInvalidate();
}

// Imagens de referencia no desenho inteiro.
static int refTotal(void)
{
	int n = 0;
	for (int i = 0; i < doc.n; i++) n += layer[i].refs;
	return n;
}

static void thumbsDirtyAll(void)
{
	for (int i = 0; i < doc.n; i++) layer[i].thumbDirty = true;
}

// Poe `L` na posicao `at` (o documento passa a ser o dono) e a seleciona.
static void layerInsert(int at, const Layer *L)
{
	memmove(&layer[at + 1], &layer[at], (size_t)(doc.n - at) * sizeof(Layer));
	layer[at] = *L;
	doc.n++;
	thumbsDirtyAll();
	setActive(at);
}

// Tira a camada `at` para `out`. A selecao fica na mesma, ou na de baixo se
// era ela.
static void layerTake(int at, Layer *out)
{
	int a = active > at || (active == at && at > 0) ? active - 1 : active;
	*out = layer[at];
	memmove(&layer[at], &layer[at + 1], (size_t)(doc.n - at - 1) * sizeof(Layer));
	memset(&layer[--doc.n], 0, sizeof(Layer));
	thumbsDirtyAll();
	setActive(a);
}

// Troca de lugar as camadas `a` e `a + 1`; a selecao acompanha a dela.
static void layerSwap(int a)
{
	Layer t = layer[a]; layer[a] = layer[a + 1]; layer[a + 1] = t;
	layer[a].thumbDirty = layer[a + 1].thumbDirty = true;
	setActive(active == a ? a + 1 : active == a + 1 ? a : active);
}

// Buffers do tamanho do canvas. Ou troca todos, ou nenhum.
static bool docResize(int w, int h)
{
	size_t n = (size_t)w * h, zc = n * 2 + 1024;
	u32 *base = (u32 *)malloc(n * 4), *edit = (u32 *)malloc(n * 4), *mark = (u32 *)malloc(n * 4);
	u8  *cov = (u8 *)malloc(n), *raw = (u8 *)malloc(n * 2), *z = (u8 *)malloc(zc);
	u8  *am = (u8 *)calloc(n, 1), *aw = (u8 *)malloc(n);
	if (!base || !edit || !mark || !cov || !raw || !z || !am || !aw || !undoResize(w, h)) {
		free(base); free(edit); free(mark); free(cov); free(raw); free(z); free(am); free(aw);
		return false;
	}
	free(strokeBase); free(editBase); free(bakeMark); free(strokeCov); free(tlRaw); free(tlZ);
	strokeBase = base; editBase = edit; bakeMark = mark; strokeCov = cov;
	tlRaw = raw; tlZ = z; tlZCap = zc;
	free(areaMask); free(areaWork);
	areaMask = am; areaWork = aw;
	doc.w = w; doc.h = h;
	return true;
}

// Passa a valer um documento ja montado em `nl` (w x h, n camadas). Se falhar,
// o que estava aberto continua e `nl` segue de quem chamou.
static bool docInstall(Layer *nl, int w, int h, int n, int act)
{
	if ((w != doc.w || h != doc.h) && !docResize(w, h)) return false;
	undoClear();
	for (int i = 0; i < LAYER_MAX; i++) layerFree(&layer[i]);
	memcpy(layer, nl, (size_t)n * sizeof(Layer));
	doc.n = n;
	docBrushN = 0;
	areaOn = false;
	areaSerial++;
	setActive(act);
	return true;
}

// Documento novo: n camadas vazias, a de cima vetorial.
static bool docFresh(int w, int h, int n)
{
	Layer nl[LAYER_MAX];
	int k = 0;
	for (; k < n; k++)
		if (!layerAlloc(&nl[k], w, h, k == n - 1 && n > 1 ? LK_VECTOR : LK_RASTER)) break;
	if (k == n && docInstall(nl, w, h, n, 0)) return true;
	while (k--) layerFree(&nl[k]);
	return false;
}
