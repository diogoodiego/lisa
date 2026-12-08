// Operacoes sobre as camadas. Cada uma e um passo do desfazer e devolve NULL
// quando deu certo, ou o aviso a mostrar. Nao conhecem tela nem entrada, para
// serem testadas no PC.

#pragma once
#include "doc.h"
#include "compor.h"
#include "desfazer.h"

static const char *const OP_MEMORY = "Sem mem\xC3\xB3ria";
static const char *const OP_LOCKED = "Camada bloqueada";
static const char *const OP_HIDDEN = "Camada oculta";
static const char *const OP_REF    = "Camada de refer\xC3\xAAncia";

// Poe no documento uma camada ja montada e registra a entrada.
static void opInsert(int at, const Layer *nl, bool join)
{
	layerInsert(at, nl);
	if (nl->kind == LK_VECTOR) bakeLayer(at);
	Undo e = { .kind = UK_SLOT, .layer = at, .join = join };
	undoAdd(e);
}

static bool opRemove(int at, bool join)
{
	Undo e = { .kind = UK_SLOT, .layer = at, .join = join };
	if (!slotOut(&e)) return false;
	undoAdd(e);
	return true;
}

static bool opFull(void)
{
	return doc.n >= doc.limit || doc.n >= LAYER_MAX;
}

// Camada vazia logo acima da ativa.
static const char *opNew(u8 kind)
{
	undoFlush();
	if (opFull()) return "Limite de camadas";
	Layer nl;
	if (!layerAlloc(&nl, doc.w, doc.h, kind)) return OP_MEMORY;
	opInsert(active + 1, &nl, false);
	return NULL;
}

static const char *opDuplicate(void)
{
	undoFlush();
	if (opFull()) return "Limite de camadas";
	Layer nl;
	if (!layerCopy(&nl, &layer[active])) return OP_MEMORY;
	opInsert(active + 1, &nl, false);
	return NULL;
}

static const char *opDelete(void)
{
	undoFlush();
	if (doc.n == 1) return "\xC3\x9Anica camada";
	if (layer[active].locked) return OP_LOCKED;
	return opRemove(active, false) ? NULL : OP_MEMORY;
}

// Sobe (dir > 0) ou desce a camada ativa.
static const char *opMove(int dir)
{
	undoFlush();
	int a = dir > 0 ? active : active - 1;           // o par e (a, a + 1)
	if (a < 0 || a + 1 >= doc.n) return NULL;
	layerSwap(a);
	Undo e = { .kind = UK_ORDER, .layer = a };
	undoAdd(e);
	return NULL;
}

// Leva a ativa ate a posicao `to`, num passo so do desfazer.
static void opMoveTo(int to)
{
	undoFlush();
	bool join = false;
	while (active != to && to >= 0 && to < doc.n) {
		int a = to > active ? active : active - 1;
		layerSwap(a);
		Undo e = { .kind = UK_ORDER, .layer = a, .join = join };
		undoAdd(e);
		join = true;
	}
}

// Camada de referencia vazia no fundo, onde nao cobre o que se desenha.
static const char *opNewRef(void)
{
	undoFlush();
	if (opFull()) return "Limite de camadas";
	Layer nl;
	if (!layerAlloc(&nl, doc.w, doc.h, LK_REF)) return OP_MEMORY;
	opInsert(0, &nl, false);
	return NULL;
}

// Registra uma mudanca de atributos ja feita; `before` e como estava.
static void opAttrDone(int li, const LayerAttr *before)
{
	LayerAttr now = layerAttr(&layer[li]);
	if (!memcmp(&now, before, sizeof now)) return;
	Undo e = { .kind = UK_ATTR, .layer = li, .attr = *before };
	undoAdd(e);
	vistaInvalidate();
}

static const char *opAttr(int li, const LayerAttr *a)
{
	undoFlush();
	LayerAttr before = layerAttr(&layer[li]);
	if (!layerSetAttr(&layer[li], a)) return OP_MEMORY;
	opAttrDone(li, &before);
	return NULL;
}

static const char *opToggle(int li, u8 flag)
{
	if (layer[li].kind == LK_REF && (flag & (LF_ALPHA | LF_CLIP))) return OP_REF;
	LayerAttr a = layerAttr(&layer[li]);
	a.flags ^= flag;
	return opAttr(li, &a);
}

static bool layerEmpty(int li)
{
	if (layer[li].kind == LK_VECTOR) return layer[li].paths == 0;
	if (layer[li].kind == LK_REF) return layer[li].refs == 0;
	for (int i = 0; i < CANVAS_W * CANVAS_H; i++)
		if (layer[li].px[i] & 0xFF) return false;
	return true;
}

// So camada vazia muda de tipo, para nada se perder.
static const char *opToggleKind(void)
{
	undoFlush();
	if (layer[active].locked) return OP_LOCKED;
	if (layer[active].hidden) return OP_HIDDEN;
	if (layer[active].kind == LK_REF) return OP_REF;
	if (!layerEmpty(active)) return "Camada com desenho";
	LayerAttr a = layerAttr(&layer[active]);
	a.kind = a.kind == LK_VECTOR ? LK_RASTER : LK_VECTOR;
	return opAttr(active, &a);
}

// Copia um nome sem partir uma letra acentuada no meio.
static void nameCopy(char out[LAYER_NAME + 1], const char *s)
{
	size_t n = strlen(s);
	if (n > LAYER_NAME) {
		n = LAYER_NAME;
		while (n && ((u8)s[n] & 0xC0) == 0x80) n--;
	}
	memcpy(out, s, n);
	memset(out + n, 0, LAYER_NAME + 1 - n);
}

// ---------------------------------------------------------------- mesclar

// Vetorial sem nada que mude a aparencia: pode juntar as curvas.
static bool plainVector(const Layer *L)
{
	return L->kind == LK_VECTOR && L->opacity == 255 && !L->blend && !L->mask;
}

// Os grupos da camada de cima nao podem se confundir com os de baixo.
static void groupsRenumber(Layer *L, int from)
{
	bool used[32] = { false };
	u8   to[32] = { 0 };
	for (int i = 0; i < from; i++) used[L->path[i].group] = true;
	int next = 1;
	for (int i = from; i < L->paths; i++) {
		int g = L->path[i].group;
		if (!g) continue;
		if (!to[g]) {
			while (next < 32 && used[next]) next++;
			to[g] = next < 32 ? next++ : 0;
		}
		L->path[i].group = to[g];
	}
}

// Junta a ativa na de baixo. `*baked` diz se curvas viraram pixels.
static const char *opMergeDown(bool *baked)
{
	undoFlush();
	*baked = false;
	if (!active) return "N\xC3\xA3o h\xC3\xA1 camada abaixo";
	int    at = active - 1;
	Layer *B = &layer[at], *T = &layer[active];
	if (B->kind == LK_REF || T->kind == LK_REF) return OP_REF;
	if (B->locked || T->locked) return OP_LOCKED;
	if (B->hidden || T->hidden) return OP_HIDDEN;

	Layer nl;
	bool curves = plainVector(B) && plainVector(T) && B->clip == T->clip &&
	              B->paths + T->paths <= PATHS_MAX;
	if (curves) {
		if (!layerCopy(&nl, B)) return OP_MEMORY;
		int from = nl.paths;
		if (!pathsAppend(&nl, T)) { layerFree(&nl); return OP_MEMORY; }
		groupsRenumber(&nl, from);
	} else {
		if (!layerAlloc(&nl, doc.w, doc.h, LK_RASTER)) return OP_MEMORY;
		memcpy(nl.name, B->name, sizeof nl.name);
		nl.blend = B->blend;
		nl.alphaLock = B->alphaLock;
		nl.clip = B->clip && T->clip;
		// o recorte da de baixo, quando a de cima nao o compartilha, e assado
		int  own = B->clip && !T->clip ? clipBase(at) : -1;
		bool inside = T->clip && !B->clip;         // a de cima recortada por ela
		size_t n = (size_t)CANVAS_W * CANVAS_H;
		for (size_t k = 0; k < n; k++) {
			u32 ab = layerAlpha(at, own, k);
			u32 at_ = ownAlpha(T, k);
			if (inside) at_ = at_ * ab / 255;
			u32 d = ab ? (B->px[k] & ~0xFFu) | ab : 0;
			nl.px[k] = blendOver(d, T->px[k], at_, T->blend);
		}
		*baked = B->kind == LK_VECTOR || T->kind == LK_VECTOR;
	}

	int top = active;
	if (!opRemove(top, false)) { layerFree(&nl); return OP_MEMORY; }
	if (!opRemove(at, true)) {
		layerFree(&nl);
		undoDo();
		undoDropRedo();
		return OP_MEMORY;
	}
	opInsert(at, &nl, true);
	return NULL;
}

// ---------------------------------------------------------------- mascara

static const char *opMaskNew(void)
{
	undoFlush();
	Layer *L = &layer[active];
	if (L->locked) return OP_LOCKED;
	if (L->kind == LK_REF) return OP_REF;
	if (!L->mask) {
		size_t n = (size_t)CANVAS_W * CANVAS_H;
		L->mask = (u8 *)malloc(n);
		if (!L->mask) return OP_MEMORY;
		memset(L->mask, 255, n);
		L->thumbDirty = true;
		Undo e = { .kind = UK_MASK, .layer = active };     // z nulo: nao havia
		undoAdd(e);
		vistaInvalidate();
	}
	maskEdit = true;
	return NULL;
}

// Guarda a mascara de agora antes de mudar ou apagar.
static const char *maskKeep(void)
{
	undoFlush();
	Layer *L = &layer[active];
	if (L->locked) return OP_LOCKED;
	if (!L->mask) return "Sem m\xC3\xA1scara";
	Undo e = { .kind = UK_MASK, .layer = active };
	e.z = packRoom(L->mask, (size_t)CANVAS_W * CANVAS_H, &e.zLen);
	if (!e.z) return OP_MEMORY;
	e.bytes = e.zLen;
	undoAdd(e);
	L->thumbDirty = true;
	vistaInvalidate();
	return NULL;
}

static const char *opMaskDelete(void)
{
	const char *err = maskKeep();
	if (err) return err;
	free(layer[active].mask);
	layer[active].mask = NULL;
	maskEdit = false;
	return NULL;
}

static const char *opMaskInvert(void)
{
	const char *err = maskKeep();
	if (err) return err;
	u8 *m = layer[active].mask;
	for (int i = 0; i < CANVAS_W * CANVAS_H; i++) m[i] = 255 - m[i];
	return NULL;
}

// Assa a mascara na camada, que passa a ser raster.
static const char *opMaskApply(void)
{
	undoFlush();
	Layer *L = &layer[active];
	if (L->locked) return OP_LOCKED;
	if (!L->mask) return "Sem m\xC3\xA1scara";
	Layer nl;
	if (!layerCopy(&nl, L)) return OP_MEMORY;
	for (int i = 0; i < CANVAS_W * CANVAS_H; i++)
		nl.px[i] = (nl.px[i] & ~0xFFu) | ((nl.px[i] & 0xFF) * nl.mask[i] / 255);
	free(nl.mask);
	nl.mask = NULL;
	layerSetKind(&nl, LK_RASTER);              // os caminhos nao teriam a mascara
	int at = active;
	if (!opRemove(at, false)) { layerFree(&nl); return OP_MEMORY; }
	opInsert(at, &nl, true);
	return NULL;
}

// ------------------------------------------------------------- referencia

// A camada de referencia em \`li\` aceita mexer nas imagens?
static const char *refShut(int li)
{
	if (layer[li].locked) return OP_LOCKED;
	if (layer[li].hidden) return OP_HIDDEN;
	return layer[li].kind == LK_REF ? NULL : "N\xC3\xA3o \xC3\xA9 refer\xC3\xAAncia";
}

// Poe a imagem por cima das outras, no meio de (cx, cy). A lista passa a ser
// mais uma dona de \`pic\`.
static const char *opRefAdd(int li, RefPic *pic, float cx, float cy)
{
	const char *err = refShut(li);
	if (err) return err;
	if (refTotal() >= REF_MAX) return "Limite de 8 imagens";
	if (!undoRefPush(li, 0)) return OP_MEMORY;
	Layer *L = &layer[li];
	refPlace(&L->ref[L->refs], pic, CANVAS_W, CANVAS_H, cx, cy, L->refs);
	pic->uses++;
	L->refs++;
	refBake(li, true);
	return NULL;
}

static const char *opRefRemove(int li, int at)
{
	const char *err = refShut(li);
	if (err) return err;
	Layer *L = &layer[li];
	if (at < 0 || at >= L->refs) return NULL;
	if (!undoRefPush(li, refPicBytes(L->ref[at].pic))) return OP_MEMORY;
	refPicDrop(L->ref[at].pic);
	memmove(&L->ref[at], &L->ref[at + 1], (size_t)(L->refs - at - 1) * sizeof(RefItem));
	L->refs--;
	refBake(li, true);
	return NULL;
}

static const char *opRefClear(int li)
{
	const char *err = refShut(li);
	if (err) return err;
	Layer *L = &layer[li];
	if (!L->refs) return NULL;
	u32 bytes = 0;
	for (int i = 0; i < L->refs; i++) bytes += refPicBytes(L->ref[i].pic);
	if (!undoRefPush(li, bytes)) return OP_MEMORY;
	refListDrop(L->ref, L->refs);
	L->refs = 0;
	refBake(li, true);
	return NULL;
}

// Leva a imagem \`at\` para cima de todas; ela passa a ser a ultima.
static const char *opRefRaise(int li, int at)
{
	const char *err = refShut(li);
	if (err) return err;
	Layer *L = &layer[li];
	if (at < 0 || at >= L->refs - 1) return NULL;
	if (!undoRefPush(li, 0)) return OP_MEMORY;
	RefItem it = L->ref[at];
	memmove(&L->ref[at], &L->ref[at + 1], (size_t)(L->refs - at - 1) * sizeof(RefItem));
	L->ref[L->refs - 1] = it;
	refBake(li, true);
	return NULL;
}

static const char *opRefFlip(int li, int at)
{
	const char *err = refShut(li);
	if (err) return err;
	Layer *L = &layer[li];
	if (at < 0 || at >= L->refs) return NULL;
	if (!undoRefPush(li, 0)) return OP_MEMORY;
	L->ref[at].flip ^= 1;
	refBake(li, true);
	return NULL;
}
