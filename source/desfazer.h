// Desfazer: uma pilha limitada por bytes, com quatro naturezas de entrada.
//
//  - pixels: o retangulo mudado, comprimido, com o estado de antes;
//  - contagem de caminhos: traco novo numa camada vetorial;
//  - copia dos nos: edicao de um caminho;
//  - copia da lista: apagar, reordenar, agrupar, mexer num grupo.
//
// Em todas, a entrada guarda o OUTRO estado, entao a mesma troca serve de ida
// e de volta.
//
// Nos pixels nada cresce durante o traco: copia-se a camada antes dele e, ao
// terminar, o retangulo sai da comparacao das duas.

#pragma once
#include <zlib.h>

#include "doc.h"

#define UNDO_MAX 256

enum { UK_PIXELS, UK_PATHS, UK_NODES, UK_LIST };

typedef struct {
	u8    kind, layer;
	u16   paths, hi;                  // contagem e lista
	s16   x, y, w, h;                 // pixels: o retangulo
	u8   *z;
	u32   zLen;
	Node *nodes;                      // nos de um caminho
	u16   nodeN;
	s16   nodeI;
	u8    flags, width;
	u32   rgba;
	Path *list;                       // PATHS_MAX entradas; vale ate hi
	u32   bytes;                      // quanto ela pesa no limite
} Undo;

static Undo   undoStack[UNDO_MAX];
static int    undoCount, undoPos;
static size_t undoBytes, undoLimit = 8u << 20;

static int  pixPending = -1;          // camada com traco ainda nao registrado
static u32 *pixBefore, *pixTmp;       // a camada antes dele, e rascunho
static u8  *pixZ;
static uLong pixZCap;

static bool undoResize(int w, int h)
{
	size_t n = (size_t)w * h;
	uLong  zc = compressBound(n * 4);
	u32 *a = (u32 *)malloc(n * 4), *b = (u32 *)malloc(n * 4);
	u8  *z = (u8 *)malloc(zc);
	if (!a || !b || !z) { free(a); free(b); free(z); return false; }
	free(pixBefore); free(pixTmp); free(pixZ);
	pixBefore = a; pixTmp = b; pixZ = z; pixZCap = zc;
	pixPending = -1;
	return true;
}

static void undoRelease(Undo *e)
{
	free(e->z);
	free(e->nodes);
	if (e->list) {
		for (int k = 0; k < e->hi; k++) pathFree(&e->list[k]);
		free(e->list);
	}
	undoBytes -= e->bytes;
	memset(e, 0, sizeof *e);
}

static void undoDropRedo(void)
{
	while (undoCount > undoPos) undoRelease(&undoStack[--undoCount]);
}

static void undoClear(void)
{
	while (undoCount) undoRelease(&undoStack[--undoCount]);
	undoPos = 0;
	pixPending = -1;
}

// Tira a entrada mais nova: o passo que acabou nao mudando nada.
static void undoDrop(void)
{
	if (undoPos == 0) return;
	undoPos--;
	undoDropRedo();
}

// Poe a entrada no topo, descartando o refazer e, se passar do limite, as mais
// antigas. A ultima acao sempre fica.
static void undoAdd(Undo e)
{
	undoDropRedo();
	while (undoCount && (undoCount == UNDO_MAX || undoBytes + e.bytes > undoLimit)) {
		undoRelease(&undoStack[0]);
		memmove(&undoStack[0], &undoStack[1], (size_t)(--undoCount) * sizeof(Undo));
	}
	undoStack[undoCount++] = e;
	undoBytes += e.bytes;
	undoPos = undoCount;
	projDirty = tlPending = true;
}

static void rectCopyOut(u32 *dst, const u32 *px, int x, int y, int w, int h)
{
	for (int r = 0; r < h; r++)
		memcpy(dst + (size_t)r * w, px + (size_t)(y + r) * CANVAS_W + x, (size_t)w * 4);
}

static void rectCopyIn(u32 *px, const u32 *src, int x, int y, int w, int h)
{
	for (int r = 0; r < h; r++)
		memcpy(px + (size_t)(y + r) * CANVAS_W + x, src + (size_t)r * w, (size_t)w * 4);
}

// Copia comprimida (malloc) de `len` bytes, ou NULL.
static u8 *pixPack(const u32 *src, size_t len, u32 *zLen)
{
	uLongf n = pixZCap;
	if (compress2(pixZ, &n, (const u8 *)src, len, 1) != Z_OK) return NULL;
	u8 *z = (u8 *)malloc(n);
	if (!z) return NULL;
	memcpy(z, pixZ, n);
	*zLen = n;
	return z;
}

// Registra o traco pendente. Chamado quando a caneta sai e antes de qualquer
// outra coisa mexer no historico.
static void undoFlush(void)
{
	int li = pixPending;
	if (li < 0) return;
	pixPending = -1;

	const u32 *now = layer[li].px;
	int x0 = CANVAS_W, x1 = -1, y0 = -1, y1 = -1;
	for (int y = 0; y < CANVAS_H; y++) {
		const u32 *a = pixBefore + (size_t)y * CANVAS_W, *b = now + (size_t)y * CANVAS_W;
		if (!memcmp(a, b, (size_t)CANVAS_W * 4)) continue;
		if (y0 < 0) y0 = y;
		y1 = y;
		for (int x = 0; x < x0; x++)
			if (a[x] != b[x]) { x0 = x; break; }
		for (int x = CANVAS_W - 1; x > x1; x--)
			if (a[x] != b[x]) { x1 = x; break; }
	}
	if (y0 < 0) return;                       // nada mudou: nao vira passo
	layer[li].thumbDirty = true;

	Undo e = { .kind = UK_PIXELS, .layer = li, .x = x0, .y = y0, .w = x1 - x0 + 1, .h = y1 - y0 + 1 };
	rectCopyOut(pixTmp, pixBefore, e.x, e.y, e.w, e.h);
	e.z = pixPack(pixTmp, (size_t)e.w * e.h * 4, &e.zLen);
	// sem memoria: solta as antigas ate caber
	while (!e.z && undoCount) {
		undoRelease(&undoStack[0]);
		memmove(&undoStack[0], &undoStack[1], (size_t)(--undoCount) * sizeof(Undo));
		if (undoPos > 0) undoPos--;
		e.z = pixPack(pixTmp, (size_t)e.w * e.h * 4, &e.zLen);
	}
	if (!e.z) return;
	e.bytes = e.zLen;
	undoAdd(e);
}

// Antes de um traco ou limpeza: na raster guarda a camada (o passo nasce no
// undoFlush), na vetorial guarda a contagem de caminhos.
static void undoPush(void)
{
	undoFlush();
	if (layer[active].kind == LK_VECTOR) {
		Undo e = { .kind = UK_PATHS, .layer = active, .paths = layer[active].paths };
		undoAdd(e);
		return;
	}
	undoDropRedo();
	memcpy(pixBefore, layer[active].px, (size_t)CANVAS_W * CANVAS_H * 4);
	pixPending = active;
	projDirty = tlPending = true;
}

// Edicao de um caminho: copia os nos antes de mexer. Trinta nos sao ~420
// bytes - em camada vetorial o desfazer e mais barato que na raster, e exato.
static bool undoPushNodes(int pi)
{
	const Path *p = &layer[active].path[pi];
	Node *cp = (Node *)malloc(sizeof(Node) * p->count);
	if (!cp) return false;
	memcpy(cp, p->n, sizeof(Node) * p->count);

	undoFlush();
	Undo e = { .kind = UK_NODES, .layer = active, .nodes = cp, .nodeN = p->count,
	           .nodeI = (s16)pi, .flags = pathFlags(p), .width = p->width,
	           .rgba = p->rgba, .bytes = sizeof(Node) * p->count };
	undoAdd(e);
	return true;
}

// Os caminhos acima de `paths` so servem ao refazer: quem vai mexer na lista
// ja o descartou, entao saem do caminho.
static void pathsTrim(void)
{
	Layer *L = &layer[active];
	for (int i = L->paths; i < L->pathsHi; i++) pathFree(&L->path[i]);
	L->pathsHi = L->paths;
}

// Copia a lista inteira antes de apagar, reordenar, agrupar ou mexer num grupo.
static bool undoPushList(void)
{
	Layer *L = &layer[active];
	Path *cp = (Path *)calloc(PATHS_MAX, sizeof(Path));
	if (!cp) return false;
	u32 bytes = PATHS_MAX * sizeof(Path);
	int k = 0;
	for (; k < L->paths; k++) {
		cp[k] = L->path[k];
		cp[k].n = (Node *)malloc(sizeof(Node) * cp[k].count);
		if (!cp[k].n) break;
		memcpy(cp[k].n, L->path[k].n, sizeof(Node) * cp[k].count);
		bytes += sizeof(Node) * cp[k].count;
	}
	if (k < L->paths) {
		while (k--) free(cp[k].n);
		free(cp);
		return false;
	}
	undoFlush();
	Undo e = { .kind = UK_LIST, .layer = active, .list = cp,
	           .paths = L->paths, .hi = L->paths, .bytes = bytes };
	undoAdd(e);
	pathsTrim();
	return true;
}

// Os nos de antes da acao em curso, para redimensionar sem acumular erro.
static const Node *undoOrig(int pi)
{
	const Undo *e = &undoStack[undoPos - 1];
	return e->kind == UK_LIST ? e->list[pi].n : e->nodes;
}

// Desfazer age na camada que a entrada registrou, nao na camada ativa: a
// camada ativa e de quem desenha agora, a entrada e de quem desenhou antes.
static void undoStep(int at)
{
	Undo  *e = &undoStack[at];
	int    li = e->layer;
	Layer *L = &layer[li];
	projDirty = tlPending = true;
	L->thumbDirty = true;

	switch (e->kind) {
	case UK_PATHS: {
		u16 cur = L->paths;
		L->paths = e->paths;
		e->paths = cur;
		bakeLayer(li);
		break;
	}
	case UK_LIST: {
		// troca as duas listas inteiras: nada e alocado e nada e perdido
		Path *t = L->path; L->path = e->list; e->list = t;
		u16 n = L->paths, hi = L->pathsHi;
		L->paths = e->paths; L->pathsHi = e->hi;
		e->paths = n;        e->hi = hi;
		bakeLayer(li);
		break;
	}
	case UK_NODES: {
		int pi = e->nodeI;
		if (pi < 0 || pi >= L->paths) break;
		Path *p = &L->path[pi];
		Node *cn = p->n;  u16 cc = p->count;
		p->n = e->nodes;  p->count = e->nodeN;
		e->nodes = cn;    e->nodeN = cc;
		u8 fl = pathFlags(p); pathSetFlags(p, e->flags); e->flags = fl;
		u8  w = p->width; p->width = e->width; e->width = w;
		u32 c = p->rgba;  p->rgba  = e->rgba;  e->rgba  = c;
		bakeLayer(li);
		break;
	}
	default: {
		size_t len = (size_t)e->w * e->h * 4;
		uLongf got = len;
		if (uncompress((u8 *)pixTmp, &got, e->z, e->zLen) != Z_OK || got != len) {
			undoClear();
			return;
		}
		rectCopyOut(pixBefore, L->px, e->x, e->y, e->w, e->h);    // o outro estado
		u32 zLen = 0;
		u8 *z = pixPack(pixBefore, len, &zLen);
		rectCopyIn(L->px, pixTmp, e->x, e->y, e->w, e->h);
		if (li != active) vistaInvalidate();
		if (!z) { undoClear(); return; }          // sem memoria para o caminho de volta
		free(e->z);
		undoBytes = undoBytes - e->bytes + zLen;
		e->z = z; e->zLen = e->bytes = zLen;
		break;
	}
	}
}

static void undoDo(void)
{
	undoFlush();
	if (undoPos == 0) return;
	undoStep(--undoPos);
}

static void undoRedo(void)
{
	undoFlush();
	if (undoPos >= undoCount) return;
	undoStep(undoPos++);
}

// As camadas `a` e `b` trocaram de lugar: o historico acompanha.
static void undoSwapLayers(int a, int b)
{
	for (int i = 0; i < undoCount; i++)
		if      (undoStack[i].layer == a) undoStack[i].layer = b;
		else if (undoStack[i].layer == b) undoStack[i].layer = a;
	if      (pixPending == a) pixPending = b;
	else if (pixPending == b) pixPending = a;
}
