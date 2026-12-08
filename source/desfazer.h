// Desfazer: uma pilha limitada por bytes. Naturezas de entrada:
//
//  - pixels: o retangulo mudado, comprimido, com o estado de antes;
//  - mascara: a mascara inteira (ou nenhuma), comprimida;
//  - contagem de caminhos: traco novo numa camada vetorial;
//  - copia dos nos: edicao de um caminho;
//  - copia da lista: apagar, reordenar, agrupar, mexer num grupo;
//  - camada: uma que entrou ou saiu do documento;
//  - selecao: a de antes (ou nenhuma), comprimida;
//  - atributos: opacidade, modo, estados, nome e tipo;
//  - ordem: duas camadas vizinhas que trocaram de lugar;
//  - referencia: a lista de imagens de uma camada.
//
// Em todas, a entrada guarda o OUTRO estado, entao a mesma troca serve de ida
// e de volta. Entradas ligadas (join) formam um passo so, como o mesclar.
//
// Como toda mudanca na lista de camadas passa por aqui, o numero de camada
// guardado numa entrada vale sempre na hora de aplica-la.
//
// Nos pixels nada cresce durante o traco: copia-se a camada antes dele e, ao
// terminar, o retangulo sai da comparacao das duas.

#pragma once
#include <zlib.h>

#include "doc.h"

#define UNDO_MAX 256

enum { UK_PIXELS, UK_PATHS, UK_NODES, UK_LIST, UK_MASK, UK_SEL, UK_REF, UK_SLOT, UK_ATTR, UK_ORDER };

typedef struct {
	u8    kind, layer;
	bool  join;                       // vai e volta junto com a anterior
	u16   paths, hi;                  // contagem e lista
	s16   x, y, w, h;                 // pixels: o retangulo
	u8   *z;                          // pixels, mascara ou camada, comprimidos
	u32   zLen;
	u8   *maskZ;                      // a mascara da camada guardada
	u32   maskLen;
	Layer *held;                      // camada fora do documento (sem os pixels)
	LayerAttr attr;
	Node *nodes;                      // nos de um caminho
	u16   nodeN;
	s16   nodeI;
	u8    flags, width;
	u32   rgba;
	Path *list;                       // PATHS_MAX entradas; vale ate hi
	RefItem *ref;                     // REF_MAX entradas; vale ate refN
	u8    refN;
	u32   bytes;                      // quanto ela pesa no limite
} Undo;

static Undo   undoStack[UNDO_MAX];
static int    undoCount, undoPos;
static size_t undoBytes, undoLimit = 8u << 20;

static int  pixPending = -1;          // camada com traco ainda nao registrado
static bool pixOfMask;                // ele e na mascara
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
	free(e->maskZ);
	free(e->nodes);
	if (e->list) {
		for (int k = 0; k < e->hi; k++) pathFree(&e->list[k]);
		free(e->list);
	}
	if (e->held) {
		layerFree(e->held);
		free(e->held);
	}
	if (e->ref) {
		refListDrop(e->ref, e->refN);
		free(e->ref);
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

// Esquece o passo mais antigo, inteiro.
static void undoShift(void)
{
	do {
		undoRelease(&undoStack[0]);
		memmove(&undoStack[0], &undoStack[1], (size_t)(--undoCount) * sizeof(Undo));
		if (undoPos > 0) undoPos--;
	} while (undoCount && undoStack[0].join);
}

// Poe a entrada no topo, descartando o refazer e, se passar do limite, as mais
// antigas. A ultima acao sempre fica, inteira.
static void undoAdd(Undo e)
{
	undoDropRedo();
	while (undoCount && (undoCount == UNDO_MAX || undoBytes + e.bytes > undoLimit)) {
		if (e.join) {
			int first = undoCount - 1;          // onde comeca o passo em montagem
			while (first > 0 && undoStack[first].join) first--;
			if (first == 0) break;
		}
		undoShift();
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
static u8 *pixPack(const void *src, size_t len, u32 *zLen)
{
	uLongf n = pixZCap;
	if (compress2(pixZ, &n, (const u8 *)src, len, 1) != Z_OK) return NULL;
	u8 *z = (u8 *)malloc(n);
	if (!z) return NULL;
	memcpy(z, pixZ, n);
	*zLen = n;
	return z;
}

static bool pixUnpack(void *dst, size_t len, const u8 *z, u32 zLen)
{
	uLongf got = len;
	return uncompress((u8 *)dst, &got, z, zLen) == Z_OK && got == len;
}

// Como pixPack, soltando os passos antigos se faltar memoria.
static u8 *packRoom(const void *src, size_t len, u32 *zLen)
{
	u8 *z = pixPack(src, len, zLen);
	while (!z && undoCount) {
		undoShift();
		z = pixPack(src, len, zLen);
	}
	return z;
}

// Registra o traco pendente. Chamado quando a caneta sai e antes de qualquer
// outra coisa mexer no historico.
static void undoFlush(void)
{
	int li = pixPending;
	if (li < 0) return;
	pixPending = -1;

	if (pixOfMask) {
		size_t n = (size_t)CANVAS_W * CANVAS_H;
		if (!layer[li].mask || !memcmp(pixBefore, layer[li].mask, n)) return;
		layer[li].thumbDirty = true;
		Undo e = { .kind = UK_MASK, .layer = li };
		e.z = packRoom(pixBefore, n, &e.zLen);
		if (!e.z) return;
		e.bytes = e.zLen;
		undoAdd(e);
		return;
	}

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
	e.z = packRoom(pixTmp, (size_t)e.w * e.h * 4, &e.zLen);
	if (!e.z) return;
	e.bytes = e.zLen;
	undoAdd(e);
}

// Antes de um traco ou limpeza: nos pixels e na mascara guarda uma copia (o
// passo nasce no undoFlush), na vetorial guarda a contagem de caminhos.
static void undoPush(void)
{
	undoFlush();
	Layer *L = &layer[active];
	pixOfMask = maskEdit && L->mask;
	if (!pixOfMask && L->kind == LK_VECTOR) {
		Undo e = { .kind = UK_PATHS, .layer = active, .paths = L->paths };
		undoAdd(e);
		return;
	}
	undoDropRedo();
	size_t n = (size_t)CANVAS_W * CANVAS_H;
	if (pixOfMask) memcpy(pixBefore, L->mask, n);
	else           memcpy(pixBefore, L->px, n * 4);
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

// ------------------------------------------------------------ referencia

// Guarda a lista de imagens de antes de mexer nela. `extra` e o peso das que vao
// sobrar so no historico. Nao conta para o time-lapse: referencia nao aparece
// nele.
static bool undoRefPush(int li, u32 extra)
{
	undoFlush();
	Layer *L = &layer[li];
	RefItem *copy = (RefItem *)malloc(sizeof(RefItem) * REF_MAX);
	if (!copy) return false;
	refListCopy(copy, L->ref, L->refs);
	bool tl = tlPending;
	Undo e = { .kind = UK_REF, .layer = li, .ref = copy, .refN = L->refs,
	           .bytes = sizeof(RefItem) * REF_MAX + extra };
	undoAdd(e);
	tlPending = tl;
	return true;
}

// ---------------------------------------------------------- camada inteira

// Tira a camada do documento e a guarda na entrada: pixels e mascara
// comprimidos, caminhos como estao. Se faltar memoria nada muda.
static bool slotOut(Undo *e)
{
	Layer *L = &layer[e->layer];
	size_t n = (size_t)CANVAS_W * CANVAS_H;
	Layer *h = (Layer *)malloc(sizeof *h);
	u8  *z = NULL, *mz = NULL;
	u32  zl = 0, ml = 0;
	if (h && L->kind == LK_RASTER) z = pixPack(L->px, n * 4, &zl);
	if (h && L->mask) mz = pixPack(L->mask, n, &ml);
	if (!h || (L->kind == LK_RASTER && !z) || (L->mask && !mz)) {
		free(h); free(z); free(mz);
		return false;
	}
	u32 bytes = zl + ml + sizeof(Layer);
	for (int k = 0; k < L->refs; k++) bytes += refPicBytes(L->ref[k].pic);
	if (L->path) {
		bytes += PATHS_MAX * sizeof(Path);
		for (int k = 0; k < L->pathsHi; k++) bytes += L->path[k].count * sizeof(Node);
	}
	layerTake(e->layer, h);
	free(h->px);   h->px = NULL;             // vetorial reassa na volta
	free(h->mask); h->mask = NULL;
	e->held = h;
	e->z = z;      e->zLen = zl;
	e->maskZ = mz; e->maskLen = ml;
	e->bytes = bytes;
	return true;
}

// O caminho de volta.
static bool slotIn(Undo *e)
{
	Layer *h = e->held;
	size_t n = (size_t)CANVAS_W * CANVAS_H;
	u32 *px = (u32 *)calloc(n, 4);
	u8  *m = e->maskZ ? (u8 *)malloc(n) : NULL;
	if (!px || (e->maskZ && !m) ||
	    (e->z && !pixUnpack(px, n * 4, e->z, e->zLen)) ||
	    (m && !pixUnpack(m, n, e->maskZ, e->maskLen))) {
		free(px); free(m);
		return false;
	}
	h->px = px;
	h->mask = m;
	layerInsert(e->layer, h);
	free(h);
	free(e->z); free(e->maskZ);
	e->held = NULL;
	e->z = e->maskZ = NULL;
	e->zLen = e->maskLen = e->bytes = 0;
	if (layer[e->layer].kind == LK_VECTOR) bakeLayer(e->layer);
	if (layer[e->layer].kind == LK_REF) refBake(e->layer, true);
	return true;
}

// Aplica a entrada `at`, que passa a guardar o estado que havia. Desfazer age
// na camada que a entrada registrou, nao na camada ativa: a camada ativa e de
// quem desenha agora, a entrada e de quem desenhou antes.
static bool undoStep(int at)
{
	Undo  *e = &undoStack[at];
	int    li = e->layer;
	Layer *L = &layer[li];
	size_t n = (size_t)CANVAS_W * CANVAS_H;
	if (e->kind == UK_SEL) {                       // nao muda o desenho
		u8 *z = NULL;
		u32 zl = 0;
		if (areaOn && !(z = pixPack(areaMask, n, &zl))) return false;
		if (e->z && !pixUnpack(areaMask, n, e->z, e->zLen)) { free(z); return false; }
		areaOn = e->z != NULL;
		areaSerial++;
		free(e->z);
		undoBytes = undoBytes - e->bytes + zl;
		e->z = z; e->zLen = e->bytes = zl;
		return true;
	}
	if (e->kind == UK_REF) {                       // fora do time-lapse
		RefItem *t = L->ref; L->ref = e->ref; e->ref = t;
		u8 nr = L->refs; L->refs = e->refN; e->refN = nr;
		refBake(li, true);
		projDirty = true;
		return true;
	}
	projDirty = tlPending = true;
	if (e->kind != UK_SLOT) L->thumbDirty = true;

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
		u16 np = L->paths, hi = L->pathsHi;
		L->paths = e->paths; L->pathsHi = e->hi;
		e->paths = np;       e->hi = hi;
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
	case UK_MASK: {
		u8 *z = NULL, *m = NULL;
		u32 zl = 0;
		if (L->mask && !(z = pixPack(L->mask, n, &zl))) return false;
		if (e->z) {
			m = L->mask ? L->mask : (u8 *)malloc(n);
			if (!m || !pixUnpack(m, n, e->z, e->zLen)) {
				if (m != L->mask) free(m);
				free(z);
				return false;
			}
		} else {
			free(L->mask);
		}
		L->mask = m;
		free(e->z);
		undoBytes = undoBytes - e->bytes + zl;
		e->z = z; e->zLen = e->bytes = zl;
		if (li == active && !m) maskEdit = false;
		vistaInvalidate();
		break;
	}
	case UK_SLOT: {
		u32 had = e->bytes;
		if (!(e->held ? slotIn(e) : slotOut(e))) return false;
		undoBytes = undoBytes - had + e->bytes;
		break;
	}
	case UK_ATTR: {
		LayerAttr now = layerAttr(L);
		if (!layerSetAttr(L, &e->attr)) return false;
		e->attr = now;
		vistaInvalidate();
		break;
	}
	case UK_ORDER:
		layerSwap(li);
		break;
	default: {
		size_t len = (size_t)e->w * e->h * 4;
		if (!pixUnpack(pixTmp, len, e->z, e->zLen)) {
			undoClear();
			return false;
		}
		rectCopyOut(pixBefore, L->px, e->x, e->y, e->w, e->h);    // o outro estado
		u32 zLen = 0;
		u8 *z = pixPack(pixBefore, len, &zLen);
		rectCopyIn(L->px, pixTmp, e->x, e->y, e->w, e->h);
		if (li == active) docDirtyAll();
		else              vistaInvalidate();
		if (!z) { undoClear(); return false; }      // sem memoria para o caminho de volta
		free(e->z);
		undoBytes = undoBytes - e->bytes + zLen;
		e->z = z; e->zLen = e->bytes = zLen;
		break;
	}
	}
	return true;
}

// A entrada mexe na lista de camadas ou no que ela mostra (nao no desenho)?
static bool undoLayerLevel(int at)
{
	return at >= 0 && at < undoCount && undoStack[at].kind >= UK_SLOT;
}

static void undoDo(void)
{
	undoFlush();
	while (undoPos > 0) {
		if (!undoStep(undoPos - 1)) break;
		if (!undoStack[--undoPos].join) break;
	}
}

static void undoRedo(void)
{
	undoFlush();
	while (undoPos < undoCount) {
		if (!undoStep(undoPos)) break;
		if (++undoPos == undoCount || !undoStack[undoPos].join) break;
	}
}
