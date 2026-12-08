// O documento: tamanho do canvas, camadas e os buffers de trabalho que
// acompanham o tamanho. Nao conhece GPU nem entrada, para o formato, o
// desfazer e a composicao serem testados no PC (testes/).

#pragma once
#include <3ds.h>
#include <stdlib.h>
#include <string.h>

#include "proj.h"
#include "vetor.h"

#define DOC_W      320       // os desenhos novos
#define DOC_H      240
#define DOC_LAYERS 3
#define LAYER_MAX  16        // o formato e as miniaturas contam com isso
#define PATHS_MAX  512
#define LAYER_NAME 24

typedef struct {
	u32  *px;              // w x h, sem folga entre as linhas
	Path *path;            // PATHS_MAX entradas, so na vetorial
	u16   paths;           // validos agora
	u16   pathsHi;         // alocados (os acima de paths esperam refazer)
	u8    kind;
	u8    opacity;         // 255 = inteira
	u8    blend;           // 0 = normal; os outros modos vem na fase 1
	bool  locked;          // nada nela muda (menos pelo desfazer)
	bool  hidden;          // nao aparece, nao exporta e nao recebe traco
	bool  thumbDirty;      // a miniatura ficou velha
	char  name[LAYER_NAME + 1];
} Layer;

static struct { int w, h, n, limit; } doc = { 0, 0, 0, LAYER_MAX };
#define CANVAS_W doc.w
#define CANVAS_H doc.h

static Layer layer[LAYER_MAX];
static int   active;
static u32  *canvas;       // sempre layer[active].px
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

static void setActive(int i)
{
	active = i;
	canvas = layer[i].px;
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

static void layerFree(Layer *L)
{
	for (int i = 0; i < L->pathsHi; i++) pathFree(&L->path[i]);
	free(L->path);
	free(L->px);
	memset(L, 0, sizeof *L);
}

// A lista de caminhos so existe na vetorial. So chame com a camada vazia.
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

static void pathsClear(int li)
{
	for (int i = 0; i < layer[li].pathsHi; i++) pathFree(&layer[li].path[i]);
	layer[li].paths = layer[li].pathsHi = 0;
}

// Buffers do tamanho do canvas. Ou troca todos, ou nenhum.
static bool docResize(int w, int h)
{
	size_t n = (size_t)w * h, zc = n * 2 + 1024;
	u32 *base = (u32 *)malloc(n * 4), *edit = (u32 *)malloc(n * 4), *mark = (u32 *)malloc(n * 4);
	u8  *cov = (u8 *)malloc(n), *raw = (u8 *)malloc(n * 2), *z = (u8 *)malloc(zc);
	if (!base || !edit || !mark || !cov || !raw || !z || !undoResize(w, h)) {
		free(base); free(edit); free(mark); free(cov); free(raw); free(z);
		return false;
	}
	free(strokeBase); free(editBase); free(bakeMark); free(strokeCov); free(tlRaw); free(tlZ);
	strokeBase = base; editBase = edit; bakeMark = mark; strokeCov = cov;
	tlRaw = raw; tlZ = z; tlZCap = zc;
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

// Mais uma camada, em cima de todas. false quando o limite do aparelho ou a
// memoria nao deixam.
static bool docAddLayer(u8 kind)
{
	if (doc.n >= doc.limit || doc.n >= LAYER_MAX) return false;
	if (!layerAlloc(&layer[doc.n], doc.w, doc.h, kind)) return false;
	doc.n++;
	vistaInvalidate();
	projDirty = true;
	return true;
}
