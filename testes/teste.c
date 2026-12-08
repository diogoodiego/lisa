// Testes no PC do que nao depende do console: documento, formato (v1 e v2),
// desfazer, operacoes de camada, composicao e limites. Rodam com ASan e UBSan:
//
//   make test
//
// O pincel e a GPU ficam em main.c e vista.h, cobertos pelos autotestes do app.

#include <stdio.h>

#include "doc.h"
#include "compor.h"
#include "desfazer.h"
#include "formato.h"
#include "limites.h"
#include "ops.h"
#include "area.h"
#include "deforma.h"

static int bakes;

// Assar de mentira: um pixel por no, o bastante para ver que foi chamado.
static void bakeLayer(int li)
{
	Layer *L = &layer[li];
	bakes++;
	memset(L->px, 0, (size_t)doc.w * doc.h * 4);
	for (int i = 0; i < L->paths; i++)
		for (int j = 0; j < L->path[i].count; j++) {
			int x = L->path[i].n[j].x / SUB, y = L->path[i].n[j].y / SUB;
			if (x >= 0 && y >= 0 && x < doc.w && y < doc.h)
				L->px[(size_t)y * doc.w + x] = (L->path[i].rgba << 8) | 0xFF;
		}
}

static void vistaInvalidate(void) {}

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FALHOU %s:%d  %s\n", __func__, __LINE__, #c); } } while (0)

static u32 rnd(void)
{
	static u32 s = 2463534242u;
	s ^= s << 13; s ^= s >> 17; s ^= s << 5;
	return s;
}

static u32 hashBytes(u32 h, const void *p, size_t n)
{
	const u8 *b = p;
	while (n--) { h ^= *b++; h *= 16777619u; }
	return h;
}

// Tudo o que o arquivo guarda, num numero so.
static u32 docHash(void)
{
	u32 h = 2166136261u;
	h = hashBytes(h, &doc.w, sizeof doc.w);
	h = hashBytes(h, &doc.h, sizeof doc.h);
	h = hashBytes(h, &doc.n, sizeof doc.n);
	for (int i = 0; i < doc.n; i++) {
		const Layer *L = &layer[i];
		u8 a[5] = { L->kind, L->opacity, L->blend, layerFlags(L), L->mask != NULL };
		h = hashBytes(h, a, sizeof a);
		if (L->mask) h = hashBytes(h, L->mask, (size_t)doc.w * doc.h);
		h = hashBytes(h, L->name, strlen(L->name) + 1);
		if (L->kind == LK_RASTER) {
			h = hashBytes(h, L->px, (size_t)doc.w * doc.h * 4);
			continue;
		}
		h = hashBytes(h, &L->paths, sizeof L->paths);
		for (int k = 0; k < L->paths; k++) {
			const Path *p = &L->path[k];
			u8 f[2] = { pathFlags(p), p->width };
			h = hashBytes(h, f, 2);
			h = hashBytes(h, &p->rgba, 4);
			h = hashBytes(h, &p->count, 2);
			h = hashBytes(h, &p->style, 1);
			h = hashBytes(h, &p->mirror, 2);
			for (int j = 0; j < p->count; j++) {
				const Node *n = &p->n[j];
				s16 v[6] = { n->x, n->y, n->ix, n->iy, n->ox, n->oy };
				h = hashBytes(h, v, sizeof v);
				h = hashBytes(h, &n->smooth, 1);
				h = hashBytes(h, &n->w, 2);
			}
		}
	}
	return h;
}

static Path makePath(int nodes, bool variable)
{
	Path p = { 0 };
	p.n = calloc(nodes, sizeof(Node));
	p.count = nodes;
	p.width = 1 + rnd() % 40;
	p.rgba = rnd();
	p.closed = rnd() & 1;
	p.filled = rnd() & 1;
	p.group = rnd() % 4;
	p.locked = rnd() & 1;
	for (int j = 0; j < nodes; j++) {
		Node *n = &p.n[j];
		n->x = rnd() % (doc.w * SUB); n->y = rnd() % (doc.h * SUB);
		n->ix = (s16)rnd(); n->iy = (s16)rnd(); n->ox = (s16)rnd(); n->oy = (s16)rnd();
		n->smooth = rnd() & 1;
		n->w = variable && (j & 1) ? 1 + rnd() % 1000 : 0;
	}
	return p;
}

static void addPath(int li, int nodes, bool variable)
{
	Layer *L = &layer[li];
	L->path[L->paths++] = makePath(nodes, variable);
	L->pathsHi = L->paths;
}

static void noise(int li)
{
	for (int i = 0; i < doc.w * doc.h; i++)
		layer[li].px[i] = rnd() % 4 ? 0 : rnd();
}

// Cinco camadas com de tudo.
static void sample(int w, int h)
{
	CHECK(docFresh(w, h, 5));
	for (int i = 0; i < 4; i++) noise(i);
	addPath(4, 7, true);
	addPath(4, 3, false);
	CHECK(layerSetKind(&layer[2], LK_VECTOR));
	memset(layer[2].px, 0, (size_t)w * h * 4);
	addPath(2, NODE_MAX, true);
	layer[1].hidden = true;
	layer[3].locked = true;
	layer[3].opacity = 99;
	layer[0].blend = 3;
	strcpy(layer[0].name, "fundo");
	strcpy(layer[1].name, "123456789012345678901234");
	layer[0].alphaLock = true;
	layer[4].clip = true;
	for (int i = 1; i <= 2; i++) {
		layer[i].mask = malloc((size_t)w * h);
		for (int k = 0; k < w * h; k++) layer[i].mask[k] = rnd();
	}
	for (int i = 0; i < doc.n; i++)
		if (layer[i].kind == LK_VECTOR) bakeLayer(i);
}

static void testDoc(void)
{
	CHECK(docFresh(320, 240, 3));
	CHECK(doc.n == 3 && layer[0].kind == LK_RASTER && layer[2].kind == LK_VECTOR);
	CHECK(layer[0].path == NULL && layer[2].path != NULL);   // so a vetorial paga a lista
	CHECK(canvas == layer[active].px);
	doc.limit = 5;
	CHECK(!opNew(LK_RASTER) && !opNew(LK_VECTOR) && doc.n == 5);
	CHECK(opNew(LK_RASTER) && opDuplicate() && doc.n == 5);  // limite: recusa, nao quebra
	doc.limit = LAYER_MAX;
	while (!opNew(LK_RASTER)) {}
	CHECK(doc.n == LAYER_MAX);
	undoClear();
	CHECK(docFresh(48, 32, 1) && doc.w == 48 && doc.n == 1 && layer[0].kind == LK_RASTER);
}

static void testRoundTrip(int w, int h)
{
	sample(w, h);
	u32 before = docHash(), flat = hashBytes(1, layer[4].px, (size_t)w * h * 4);
	size_t len;
	u8 *raw = docSerialize(3, &len);
	CHECK(raw != NULL);

	const char *path = "/tmp/rt.ilu";
	CHECK(projWrite(path, raw, len, w, h, doc.n, 3));
	free(raw);
	CHECK(docFresh(320, 240, 3));

	ProjHdr hd;
	size_t got;
	u8 *back = projRead(path, &got, &hd);
	CHECK(back && got == len && hd.ver == 2 && hd.w == w && hd.h == h && hd.n == 5 && hd.active == 3);
	bakes = 0;
	CHECK(back && docParse(back, got, &hd));
	CHECK(docHash() == before && active == 3 && bakes == 2);
	CHECK(hashBytes(1, layer[4].px, (size_t)w * h * 4) == flat);
	free(back);
	remove(path);
}

// Um bloco que este leitor nao conhece e pulado.
static void testUnknownBlock(void)
{
	sample(20, 10);
	u32 before = docHash();
	size_t len;
	u8 *raw = docSerialize(0, &len);
	size_t cut = 8 + 6;                          // depois do DOC
	u8 *more = malloc(len + 11);
	memcpy(more, raw, cut);
	memcpy(more + cut, "XTRA", 4);
	p_u32(more + cut + 4, 3);
	memcpy(more + cut + 8, "abc", 3);
	memcpy(more + cut + 11, raw + cut, len - cut);
	ProjHdr hd = { 2, 20, 10, 5, 0 };
	CHECK(docFresh(320, 240, 3));
	CHECK(docParse(more, len + 11, &hd) && docHash() == before);
	free(raw);
	free(more);
}

// Arquivo cortado ou estragado: recusa e nao mexe no que esta aberto.
static void testBroken(void)
{
	sample(12, 8);
	size_t len;
	u8 *raw = docSerialize(0, &len);
	ProjHdr hd = { 2, 12, 8, 5, 0 };
	CHECK(docFresh(320, 240, 3));
	u32 keep = docHash();
	int accepted = 0;
	for (size_t cut = 0; cut < len; cut++) {
		u8 *part = malloc(cut ? cut : 1);        // copia justa: o ASan ve o excesso
		memcpy(part, raw, cut);
		accepted += docParse(part, cut, &hd);
		free(part);
	}
	CHECK(accepted == 0 && docHash() == keep);

	ProjHdr wrong = { 2, 12, 8, 4, 0 };
	CHECK(!docParse(raw, len, &wrong));          // o DOC nao bate com o cabecalho

	u8 *bad = malloc(len);
	for (int i = 0; i < 4000; i++) {             // so nao pode estourar
		memcpy(bad, raw, len);
		for (int k = 0; k < 3; k++) bad[rnd() % len] = rnd();
		docParse(bad, len, &hd);
		hd.ver = 1;
		docParse(bad, len, &hd);
		hd.ver = 2;
	}
	free(bad);
	free(raw);

	const char *path = "/tmp/bad.ilu";
	FILE *f = fopen(path, "wb");
	u8 head[PROJ_HDR] = "3DSILU";
	p_u16(head + 6, 3);                          // versao que nao existe
	p_u16(head + 8, 320); p_u16(head + 10, 240);
	head[12] = 3;
	p_u32(head + 14, 10); p_u32(head + 18, 10);
	fwrite(head, 1, sizeof head, f);
	fclose(f);
	size_t n;
	ProjHdr out;
	CHECK(projRead(path, &n, &out) == NULL);
	remove(path);
}

// Os desenhos gravados pela versao anterior (v1) continuam abrindo.
static u8 *readV1(const char *path, size_t *len, ProjHdr *hd)
{
	u8 *raw = projRead(path, len, hd);
	CHECK(raw && hd->ver == 1 && hd->w == 320 && hd->h == 240 && hd->n == 3);
	return raw;
}

static void testV1(void)
{
	static const char *file[3] = { "testes/dados/v1-misto.ilu", "testes/dados/v1-vetor.ilu",
	                               "testes/dados/v1-raster.ilu" };
	for (int f = 0; f < 3; f++) {
		size_t len;
		ProjHdr hd;
		u8 *raw = readV1(file[f], &len, &hd);
		if (!raw) continue;
		CHECK(docParse(raw, len, &hd));
		free(raw);
		CHECK(doc.n == 3 && active == hd.active);
		if (f == 0) {   // raster travada, raster oculta, vetorial com espessura por no
			CHECK(layer[0].kind == LK_RASTER && layer[0].locked && !layer[0].hidden);
			CHECK(layer[1].kind == LK_RASTER && layer[1].hidden && !layer[1].locked);
			CHECK(layer[2].kind == LK_VECTOR && layer[2].paths == 2);
			CHECK(pathVariable(&layer[2].path[0]) || pathVariable(&layer[2].path[1]));
			int painted = 0;
			for (int i = 0; i < 320 * 240; i++) painted += (layer[0].px[i] & 0xFF) != 0;
			CHECK(painted > 100);
		}
		if (f == 1) {
			CHECK(layer[0].kind == LK_VECTOR && layer[1].kind == LK_VECTOR && layer[2].kind == LK_VECTOR);
			CHECK(layer[0].paths + layer[1].paths + layer[2].paths == 2);
		}
		for (int i = 0; i < doc.n; i++) CHECK(layer[i].opacity == 255 && !layer[i].name[0]);

		// regravado em v2, e o mesmo desenho
		u32 before = docHash();
		size_t n2;
		u8 *v2 = docSerialize(active, &n2);
		ProjHdr h2 = { 2, 320, 240, 3, active };
		CHECK(docFresh(320, 240, 3));
		CHECK(v2 && docParse(v2, n2, &h2) && docHash() == before);
		free(v2);
	}
}

// Rabisco: um retangulo pequeno de pixels novos, como um traco.
static void scribble(void)
{
	int x = rnd() % (doc.w - 8), y = rnd() % (doc.h - 8);
	for (int r = 0; r < 6; r++)
		for (int c = 0; c < 6; c++)
			canvas[(size_t)(y + r) * doc.w + x + c] = rnd() | 1;
}

static void testUndoPixels(void)
{
	CHECK(docFresh(320, 240, 3));
	setActive(0);
	noise(0);
	u32 h[101];
	h[0] = docHash();
	for (int i = 0; i < 100; i++) {
		undoPush();
		scribble();
		undoFlush();
		h[i + 1] = docHash();
	}
	CHECK(undoCount == 100 && undoBytes < undoLimit);
	for (int i = 99; i >= 0; i--) { undoDo(); CHECK(docHash() == h[i]); }
	for (int i = 1; i <= 100; i++) { undoRedo(); CHECK(docHash() == h[i]); }

	// nada mudou: nao vira passo
	int n = undoCount;
	undoPush();
	undoFlush();
	CHECK(undoCount == n);

	// desfazer antes do flush ja ve o traco
	undoPush();
	scribble();
	undoDo();
	CHECK(docHash() == h[100]);

	// traco novo descarta o refazer
	undoDo(); undoDo();
	CHECK(undoPos == undoCount - 3);
	undoPush(); scribble(); undoFlush();
	CHECK(undoPos == undoCount);

	// os cantos do canvas
	u32 base = docHash();
	undoPush();
	canvas[0] ^= 0xFFFFFF00u;
	canvas[(size_t)doc.w * doc.h - 1] ^= 0xFFFFFF00u;
	undoFlush();
	CHECK(undoStack[undoPos - 1].w == 320 && undoStack[undoPos - 1].h == 240);
	undoDo();
	CHECK(docHash() == base);
	undoClear();
	CHECK(undoBytes == 0);
}

static void testUndoLimit(void)
{
	CHECK(docFresh(320, 240, 3));
	setActive(0);
	size_t keep = undoLimit;
	undoLimit = 4096;
	for (int i = 0; i < 400; i++) {
		undoPush();
		scribble();
		undoFlush();
		CHECK(undoBytes <= undoLimit || undoCount == 1);
	}
	CHECK(undoCount > 1 && undoCount < 400);
	undoLimit = keep;
	for (int i = 0; i < 400; i++) { undoPush(); scribble(); undoFlush(); }
	CHECK(undoCount == UNDO_MAX);                 // o teto de passos
	undoClear();
}

static void testUndoVector(void)
{
	CHECK(docFresh(100, 80, 3));
	setActive(2);
	u32 h0 = docHash();

	undoPush();                                   // traco novo
	addPath(2, 5, false);
	u32 h1 = docHash();

	CHECK(undoPushNodes(0));                      // edicao de nos
	layer[2].path[0].n[1].x += 40;
	layer[2].path[0].width += 3;
	u32 h2 = docHash();

	CHECK(undoPushList());                        // apagar da lista
	pathFree(&layer[2].path[0]);
	layer[2].paths = layer[2].pathsHi = 0;
	u32 h3 = docHash();

	CHECK(undoOrig(0) != NULL);
	setActive(0);                                 // desfaz na camada certa
	undoDo(); CHECK(docHash() == h2);
	undoDo(); CHECK(docHash() == h1);
	undoDo(); CHECK(docHash() == h0);
	undoRedo(); CHECK(docHash() == h1);
	undoRedo(); CHECK(docHash() == h2);
	undoRedo(); CHECK(docHash() == h3);

	setActive(2);                                 // passo que nao mudou nada
	undoPush();
	int n = undoCount;
	undoDrop();
	CHECK(undoCount == n - 1 && undoPos == undoCount);
	undoClear();
}

static void paint(void)
{
	undoPush(); scribble(); undoFlush();
}

// A pior diferenca de canal entre o desenho achatado e `before`.
static int flatDiff(const u8 *before)
{
	size_t n = (size_t)doc.w * doc.h * 4;
	u8 *now = malloc(n);
	flatten(now);
	int worst = 0;
	for (size_t i = 0; i < n; i++)
		if (abs(now[i] - before[i]) > worst) worst = abs(now[i] - before[i]);
	free(now);
	return worst;
}

static u32 seen[40];
static int steps;

// Um passo do desfazer deu certo: guarda o estado.
static void step(void)
{
	seen[++steps] = docHash();
}

static void testOps(void)
{
	CHECK(docFresh(32, 24, 3));
	doc.limit = 8;
	noise(0); noise(1);
	addPath(2, 4, true);
	addPath(2, 3, false);
	bakeLayer(2);
	undoClear();
	steps = 0;
	seen[0] = docHash();

	setActive(1);
	CHECK(!opNew(LK_RASTER) && doc.n == 4 && active == 2); step();
	paint(); step();
	CHECK(!opDuplicate() && doc.n == 5 && active == 3); step();
	CHECK(!opToggle(active, LF_CLIP) && layer[active].clip); step();
	LayerAttr a = layerAttr(&layer[active]);
	a.opacity = 100; a.blend = BL_MULTIPLY; nameCopy(a.name, "sombra");
	CHECK(!opAttr(active, &a)); step();
	CHECK(!opAttr(active, &a) && undoCount == steps);          // nada mudou: nao vira passo
	CHECK(!opMove(-1) && active == 2); step();
	opMoveTo(0); CHECK(active == 0); step();       // varias casas, um passo so
	opMoveTo(2); CHECK(active == 2); step();
	CHECK(!opMaskNew() && layer[active].mask && maskEdit); step();
	undoPush(); memset(layer[active].mask, 7, 40); undoFlush(); step();
	CHECK(!opMaskInvert() && layer[active].mask[0] == 248); step();
	CHECK(!opMaskDelete() && !layer[active].mask && !maskEdit); step();
	CHECK(!opMaskNew()); step();
	maskEdit = false;
	CHECK(!opMaskApply() && !layer[active].mask); step();
	bool baked = true;
	CHECK(!opMergeDown(&baked) && doc.n == 4 && !baked); step();
	CHECK(!opDelete() && doc.n == 3); step();
	CHECK(!opNew(LK_RASTER)); step();
	CHECK(!opToggleKind() && layer[active].kind == LK_VECTOR && layer[active].path); step();
	CHECK(undoCount >= steps);

	for (int i = steps; i > 0; i--) {
		undoDo();
		if (docHash() != seen[i - 1]) printf("  desfazer do passo %d\n", i);
		CHECK(docHash() == seen[i - 1]);
	}
	CHECK(undoPos == 0);
	for (int i = 1; i <= steps; i++) {
		undoRedo();
		if (docHash() != seen[i]) printf("  refazer do passo %d\n", i);
		CHECK(docHash() == seen[i]);
	}
	CHECK(undoPos == undoCount);
	undoClear();
	doc.limit = LAYER_MAX;
}

static void testMerge(void)
{
	size_t n = 40 * 30;
	u8 *before = malloc(n * 4);
	bool baked;

	// raster sobre raster, com opacidade, mascara e recorte
	for (int clip = 0; clip < 2; clip++) {
		CHECK(docFresh(40, 30, 3));
		noise(0); noise(1);
		layer[1].opacity = 180;
		layer[1].clip = clip;
		layer[0].mask = malloc(n);
		for (size_t i = 0; i < n; i++) layer[0].mask[i] = rnd();
		flatten(before);
		setActive(1);
		CHECK(!opMergeDown(&baked) && doc.n == 2 && active == 0 && !baked);
		CHECK(!layer[0].mask && layer[0].opacity == 255 && !layer[0].clip);
		CHECK(flatDiff(before) <= 3);
		undoClear();
	}

	// duas vetoriais sem ajustes: juntam as curvas, sem misturar os grupos
	CHECK(docFresh(40, 30, 2) && layerSetKind(&layer[0], LK_VECTOR));
	addPath(0, 3, false); addPath(0, 3, false);
	layer[0].path[0].group = layer[0].path[1].group = 1;
	addPath(1, 4, false); addPath(1, 5, true);
	layer[1].path[0].group = layer[1].path[1].group = 1;
	setActive(1);
	CHECK(!opMergeDown(&baked) && !baked && doc.n == 1 && layer[0].kind == LK_VECTOR);
	CHECK(layer[0].paths == 4 && layer[0].path[2].count == 4 && layer[0].path[3].count == 5);
	CHECK(layer[0].path[0].group == 1 && layer[0].path[2].group == 2 && layer[0].path[3].group == 2);
	undoDo();
	CHECK(doc.n == 2 && active == 1 && layer[1].paths == 2 && layer[1].path[0].group == 1);
	undoClear();

	// com opacidade, a vetorial vira pixels
	layer[1].opacity = 128;
	CHECK(!opMergeDown(&baked) && baked && layer[0].kind == LK_RASTER);

	CHECK(opMergeDown(&baked) != NULL);                       // nada abaixo
	CHECK(opDelete() != NULL);                                // a unica
	CHECK(!opNew(LK_RASTER));
	layer[0].locked = true;
	CHECK(opMergeDown(&baked) != NULL && doc.n == 2);
	setActive(0);
	CHECK(opDelete() != NULL && opMaskNew() != NULL);
	undoClear();
	free(before);
}

// Com o limite apertado, um passo de varias entradas fica inteiro.
static void testUndoGroups(void)
{
	size_t keep = undoLimit;
	CHECK(docFresh(64, 48, 2) && layerSetKind(&layer[1], LK_RASTER));
	noise(0); noise(1);
	undoClear();
	setActive(0); paint(); paint();
	setActive(1);
	u32 before = docHash();
	undoLimit = 100;
	bool baked;
	CHECK(!opMergeDown(&baked) && undoCount == 3 && undoBytes > undoLimit);
	u32 after = docHash();
	undoDo();
	CHECK(docHash() == before && undoPos == 0);
	undoRedo();
	CHECK(docHash() == after && undoPos == undoCount);
	paint();                                                  // o passo grande sai inteiro
	CHECK(undoCount == 1 && !undoStack[0].join);
	undoLimit = keep;
	undoClear();
	CHECK(undoBytes == 0);
}

static void testBlend(void)
{
	// (200,100,50) embaixo; (100,150,250) ou (120,100,80) em cima. Contas a mao.
	static const struct { u8 mode; u32 top, out; } t[] = {
		{ BL_NORMAL,   0x6496FA, 0x6496FA }, { BL_MULTIPLY, 0x6496FA, 0x4E3A31 },
		{ BL_SCREEN,   0x6496FA, 0xDEC0FB }, { BL_OVERLAY,  0x6496FA, 0xBD7562 },
		{ BL_DARKEN,   0x6496FA, 0x646432 }, { BL_LIGHTEN,  0x6496FA, 0xC896FA },
		{ BL_ADD,      0x6496FA, 0xFFFAFF }, { BL_DIFF,     0x6496FA, 0x6432C8 },
		{ BL_SOFT,     0x6496FA, 0xBF6E6E }, { BL_HARD,     0x6496FA, 0x9C80F7 },
		{ BL_BURN,     0x6496FA, 0x73002E }, { BL_DODGE,    0x6496FA, 0xFFF2FF },
		{ BL_COLOR,    0x6496FA, 0x4E80E4 }, { BL_LUM,      0x6496FA, 0xDE7A48 },
		{ BL_HUE,      0x786450, 0xB96E23 }, { BL_SAT,      0x786450, 0x917669 },
	};
	CHECK(docFresh(1, 1, 2) && layerSetKind(&layer[1], LK_RASTER));
	layer[0].px[0] = 0xC86432FF;
	for (size_t i = 0; i < sizeof t / sizeof t[0]; i++) {
		layer[1].blend = t[i].mode;
		layer[1].px[0] = (t[i].top << 8) | 0xFF;
		u32 got = pickColor(0, 0);
		if (got != t[i].out) printf("  modo %d: %06X\n", t[i].mode, (unsigned)got);
		CHECK(got == t[i].out);
	}
	CHECK(sizeof t / sizeof t[0] == BL_N);
	// o brilho de fora da faixa volta para ela
	CHECK(blendRGB(BL_COLOR, 0xFFFFFF00u, 0xFF000000u) == 0xFFFFFF00u);
	// sobre transparente nao ha o que mesclar
	CHECK(blendOver(0, 0x6496FA00u, 255, BL_MULTIPLY) == 0x6496FAFFu);
	layer[1].blend = BL_MULTIPLY;
	CHECK(anyBlend());
	layer[1].hidden = true;
	CHECK(!anyBlend());
}

static void testClipMask(void)
{
	CHECK(docFresh(2, 1, 4) && layerSetKind(&layer[3], LK_RASTER));
	layer[0].px[0] = 0xFF0000FF;                       // base: so o primeiro pixel
	layer[1].px[0] = layer[1].px[1] = 0x0000FFFF;
	layer[1].clip = layer[2].clip = true;
	CHECK(clipBase(1) == 0 && clipBase(2) == 0 && clipBase(3) == -1 && clipBase(0) == -1);
	CHECK(clipTop(0) == 3 && clipTop(1) == 2 && clipTop(3) == 4);
	CHECK(pickColor(0, 0) == 0x0000FF && pickColor(1, 0) == 0xFFFFFF);
	layer[0].hidden = true;
	CHECK(!layerSeen(1) && pickColor(0, 0) == 0xFFFFFF);
	layer[0].hidden = false;
	layer[0].opacity = 128;                            // a recortada esmaece junto
	CHECK(layerAlpha(1, 0, 0) == 128);
	layer[0].opacity = 255;
	layer[0].mask = calloc(2, 1);
	CHECK(pickColor(0, 0) == 0xFFFFFF);
	layer[0].mask[0] = 255;
	layer[1].mask = calloc(2, 1);
	CHECK(pickColor(0, 0) == 0xFF0000);

	// composto por retangulo, da o mesmo que inteiro
	CHECK(docFresh(16, 12, 3));
	noise(0); noise(1);
	layer[1].blend = BL_SCREEN;
	u32 whole[16 * 12], under[16 * 12], part[16 * 12];
	composeRect(whole, NULL, true, 0, 3, 0, 0, 16, 12);
	composeRect(under, NULL, true, 0, 1, 0, 0, 16, 12);
	composeRect(part, under, false, 1, 3, 0, 0, 16, 12);
	CHECK(!memcmp(whole, part, sizeof whole));
	memset(part, 0, sizeof part);
	composeRect(part, under, false, 1, 3, 3, 2, 9, 7);
	for (int y = 0; y < 12; y++)
		for (int x = 0; x < 16; x++)
			CHECK(part[y * 16 + x] == (x >= 3 && x < 9 && y >= 2 && y < 7 ? whole[y * 16 + x] : 0));
}

static void testName(void)
{
	char out[LAYER_NAME + 1];
	nameCopy(out, "abc");
	CHECK(!strcmp(out, "abc") && !out[LAYER_NAME]);
	nameCopy(out, "a\xC3\xA7\xC3\xA7\xC3\xA7\xC3\xA7\xC3\xA7\xC3\xA7\xC3\xA7\xC3\xA7\xC3\xA7\xC3\xA7\xC3\xA7\xC3\xA7");
	CHECK(strlen(out) == 23);                          // nao parte a ultima letra
}

// O flatten de antes da fase 0, para comparar byte a byte.
static void flattenOld(u8 *flat)
{
	for (int i = 0; i < doc.w * doc.h; i++) {
		u32 r = 255, g = 255, b = 255;
		for (int l = 0; l < doc.n; l++) {
			u32 s = layer[l].px[i], sa = s & 0xFF;
			if (!sa || layer[l].hidden) continue;
			u32 ia = 255 - sa;
			r = (((s >> 24) & 0xFF) * sa + r * ia) / 255;
			g = (((s >> 16) & 0xFF) * sa + g * ia) / 255;
			b = (((s >>  8) & 0xFF) * sa + b * ia) / 255;
		}
		u8 *d = flat + (size_t)i * 4;
		d[0] = r; d[1] = g; d[2] = b; d[3] = 255;
	}
}

static void testCompose(void)
{
	CHECK(docFresh(320, 240, 3));
	for (int i = 0; i < 3; i++) noise(i);
	size_t n = 320 * 240;
	u8 *a = malloc(n * 4), *b = malloc(n * 4);
	for (int hide = -1; hide < 3; hide++) {
		for (int i = 0; i < 3; i++) layer[i].hidden = i == hide;
		flatten(a);
		flattenOld(b);
		CHECK(!memcmp(a, b, n * 4));
	}
	layer[2].hidden = false;
	flatten(a);
	CHECK(pickColor(7, 5) == ((u32)a[(5 * 320 + 7) * 4] << 16 | (u32)a[(5 * 320 + 7) * 4 + 1] << 8 | a[(5 * 320 + 7) * 4 + 2]));

	// o grupo de camadas da tela (composto antes, sobre transparente) da quase
	// o mesmo que compor direto no papel: so o arredondamento difere
	for (int i = 0; i < 3; i++) layer[i].hidden = false;
	flatten(a);
	u32 *run = malloc(n * 4);
	composeRun(run, 0, 3);
	int worst = 0;
	for (size_t i = 0; i < n; i++) {
		u32 r = 255, g = 255, bl = 255;
		u32 c = blendOver(0xFFFFFFFFu, run[i], run[i] & 0xFF, BL_NORMAL);
		r = c >> 24; g = (c >> 16) & 0xFF; bl = (c >> 8) & 0xFF;
		int d = abs((int)r - a[i * 4]), e = abs((int)g - a[i * 4 + 1]), f = abs((int)bl - a[i * 4 + 2]);
		if (d > worst) worst = d;
		if (e > worst) worst = e;
		if (f > worst) worst = f;
	}
	CHECK(worst <= 3);

	// opacidade da camada
	CHECK(docFresh(2, 1, 2) && layerSetKind(&layer[1], LK_RASTER));
	layer[1].px[0] = 0x000000FF;
	layer[1].opacity = 128;
	CHECK(pickColor(0, 0) == 0x7F7F7F);
	layer[1].opacity = 0;
	CHECK(pickColor(0, 0) == 0xFFFFFF && !layerSeen(1));
	free(run); free(a); free(b);
}

static void testThumb(void)
{
	u32 src[16 * 12], dst[4 * 3];
	for (int i = 0; i < 16 * 12; i++) src[i] = 0x10203000u | 0xFF;
	thumbMake(dst, 4, 4, 3, src, 16, 12);
	for (int i = 0; i < 12; i++) CHECK(dst[i] == 0x102030FF);

	// metade transparente com outra cor: o alfa cai, a cor nao suja
	for (int i = 0; i < 16 * 12; i++) src[i] = i & 1 ? 0xFFFFFF00u : 0xFF0000FFu;
	thumbMake(dst, 4, 4, 3, src, 16, 12);
	for (int i = 0; i < 12; i++) CHECK(dst[i] == 0xFF00007F);
}

static void testLimits(void)
{
	Limits o = limitsFor(false, 28u << 20, 320, 240);       // Old 3DS
	CHECK(o.layers == 8 && o.undoBytes == 8u << 20 && !o.reduced);
	Limits n = limitsFor(true, 90u << 20, 320, 240);        // New 3DS
	CHECK(n.layers == 16 && n.undoBytes == 24u << 20 && !n.reduced);
	Limits s = limitsFor(true, 28u << 20, 320, 240);        // New com pouca memoria
	CHECK(s.reduced && s.undoBytes < 24u << 20);
	Limits t = limitsFor(false, 8u << 20, 320, 240);
	CHECK(t.reduced && t.layers == 3 && t.undoBytes < 8u << 20);
}

// soma da mascara em "pixels inteiros"
static double areaSum(const u8 *m)
{
	double t = 0;
	for (int i = 0; i < doc.w * doc.h; i++) t += m[i];
	return t / 255;
}

static void testShapes(void)
{
	CHECK(docFresh(64, 48, 1));
	static u8 m[64 * 48];

	shapeRect(m, 10, 8, 30, 20);
	CHECK(areaSum(m) == 20 * 12 && m[8 * 64 + 10] == 255 && !m[8 * 64 + 9] && !m[20 * 64 + 10]);
	shapeRect(m, 30, 20, 10, 8);                  // arrastado ao contrario
	CHECK(areaSum(m) == 20 * 12);
	shapeRect(m, -50, -50, 500, 500);
	CHECK(areaSum(m) == 64 * 48);

	shapeEllipse(m, 4, 4, 44, 44);
	CHECK(fabs(areaSum(m) - 3.14159265 * 20 * 20) < 12);
	CHECK(m[24 * 64 + 24] == 255 && !m[5 * 64 + 5]);
	shapeEllipse(m, -20, -20, 100, 100);          // maior que o canvas
	CHECK(areaSum(m) == 64 * 48);
	shapeEllipse(m, 5, 5, 5, 30);                 // sem largura
	CHECK(areaSum(m) == 0);

	// triangulo retangulo: metade do retangulo
	float tx[3] = { 8, 40, 8 }, ty[3] = { 8, 8, 40 };
	shapePolygon(m, tx, ty, 3);
	CHECK(fabs(areaSum(m) - 32 * 32 / 2) < 4);
	// estrela de um traco so: no par/impar o miolo fica de fora
	float sx[5], sy[5];
	for (int i = 0; i < 5; i++) {
		sx[i] = 32 + 20 * sinf(i * 4 * 3.14159265f / 5);
		sy[i] = 24 - 20 * cosf(i * 4 * 3.14159265f / 5);
	}
	shapePolygon(m, sx, sy, 5);
	CHECK(!m[24 * 64 + 32] && m[8 * 64 + 32]);
	// fora do canvas dos dois lados
	float ox[4] = { -30, 90, 90, -30 }, oy[4] = { -30, -30, 90, 90 };
	shapePolygon(m, ox, oy, 4);
	CHECK(areaSum(m) == 64 * 48);
}

static void testFlood(void)
{
	CHECK(docFresh(64, 48, 1));
	static u8 m[64 * 48];
	static u32 img[64 * 48], stack[64 * 48];
	u32 red = 0xFF0000FF, near = 0xF00000FF;

	// dois quadrados vermelhos separados num fundo transparente
	memset(img, 0, sizeof img);
	for (int y = 4; y < 14; y++)
		for (int x = 4; x < 14; x++) { img[y * 64 + x] = red; img[y * 64 + x + 30] = near; }
	areaFlood(m, img, 5, 5, 0, true, stack);
	CHECK(areaSum(m) == 100);
	areaFlood(m, img, 5, 5, 0, false, stack);
	CHECK(areaSum(m) == 100);                      // o outro e quase, nao igual
	areaFlood(m, img, 5, 5, 20, false, stack);
	CHECK(areaSum(m) == 200);
	areaFlood(m, img, 0, 0, 0, true, stack);       // o fundo, em volta dos dois
	CHECK(areaSum(m) == 64 * 48 - 200);
	areaFlood(m, img, 5, 5, 255, true, stack);
	CHECK(areaSum(m) == 64 * 48);
	areaFlood(m, img, -1, 5, 0, true, stack);
	CHECK(areaSum(m) == 0);
	// transparentes de cores diferentes contam como iguais
	img[40 * 64 + 40] = 0x12345600;
	areaFlood(m, img, 0, 0, 0, true, stack);
	CHECK(m[40 * 64 + 40] == 255);

	// labirinto em pente: muitos trechos para a pilha
	for (int y = 0; y < 48; y++)
		for (int x = 0; x < 64; x++)
			img[y * 64 + x] = (x & 1) && y != ((x / 2) & 1 ? 0 : 47) ? red : 0;
	areaFlood(m, img, 0, 0, 0, true, stack);
	int open = 0;
	for (int i = 0; i < 64 * 48; i++) open += !img[i];
	CHECK(areaSum(m) == open);
}

static void testArea(void)
{
	CHECK(docFresh(64, 48, 2) && layerSetKind(&layer[1], LK_RASTER) && layerSetKind(&layer[0], LK_RASTER));
	undoClear();
	setActive(0);
	static u8 m[64 * 48], first[64 * 48];
	CHECK(!areaOn && areaAt(0) == 255);
	CHECK(areaInvert() && areaFeather(4) && areaGrow(2));      // sem selecao

	// cheia ou vazia nao e selecao
	shapeRect(m, 0, 0, 64, 48);
	CHECK(!areaCombine(m, AC_NEW) && !areaOn);
	memset(m, 0, sizeof m);
	CHECK(!areaCombine(m, AC_NEW) && !areaOn && !undoCount);

	projDirty = tlPending = false;
	shapeRect(m, 10, 10, 30, 30);
	CHECK(!areaCombine(m, AC_ADD) && areaOn && areaSum(areaMask) == 400);
	CHECK(!projDirty && !tlPending);               // selecionar nao muda o desenho
	memcpy(first, areaMask, sizeof first);
	shapeRect(m, 20, 20, 40, 40);
	CHECK(!areaCombine(m, AC_ADD) && areaSum(areaMask) == 700);
	CHECK(!areaCombine(m, AC_SUB) && areaSum(areaMask) == 300);
	CHECK(!areaCombine(m, AC_ADD) && !areaCombine(m, AC_AND) && areaSum(areaMask) == 400);
	u32 serial = areaSerial;
	CHECK(!areaCombine(m, AC_AND) && areaSerial == serial);    // nada mudou: sem passo

	CHECK(!areaInvert() && areaSum(areaMask) == 64 * 48 - 400);
	CHECK(!areaInvert() && areaSum(areaMask) == 400);
	CHECK(!areaDrop() && !areaOn);

	// desfazer volta ate antes da primeira, e refazer vai ate o fim
	while (undoPos) undoDo();
	CHECK(!areaOn);
	undoRedo();
	CHECK(areaOn && !memcmp(areaMask, first, sizeof first));
	while (undoPos < undoCount) undoRedo();
	CHECK(!areaOn);

	// expandir e contrair
	shapeRect(m, 20, 12, 40, 32);
	CHECK(!areaCombine(m, AC_NEW) && !areaGrow(3));
	CHECK(areaMask[12 * 64 + 17] == 255 && !areaMask[12 * 64 + 16] && areaMask[9 * 64 + 20] == 255);
	CHECK(!areaMask[9 * 64 + 17]);                 // o canto arredonda
	CHECK(!areaGrow(-3) && areaSum(areaMask) == 400);
	CHECK(!areaGrow(-20) && !areaOn);              // sumiu

	// suavizar a borda
	CHECK(!areaCombine(m, AC_NEW) && !areaFeather(6));
	CHECK(areaMask[22 * 64 + 30] == 255 && !areaMask[22 * 64 + 8]);
	CHECK(areaMask[22 * 64 + 20] > 60 && areaMask[22 * 64 + 20] < 200);
	CHECK(fabs(areaSum(areaMask) - 400) < 8);

	// pixels
	areaDrop();
	CHECK(!areaFillPixels(0x00FF00, 255));         // sem selecao: tudo
	CHECK(layer[0].px[0] == 0x00FF00FF && layer[0].px[64 * 48 - 1] == 0x00FF00FF);
	CHECK(!areaCombine(m, AC_NEW) && !areaClearPixels());
	CHECK(!layer[0].px[22 * 64 + 30] && layer[0].px[0] == 0x00FF00FF);
	CHECK(!areaFillPixels(0xFF0000, 255) && layer[0].px[22 * 64 + 30] == 0xFF0000FF);
	CHECK(layer[0].px[0] == 0x00FF00FF);
	undoDo();
	CHECK(!layer[0].px[22 * 64 + 30]);
	undoDo();
	CHECK(layer[0].px[22 * 64 + 30] == 0x00FF00FF);

	layer[0].alphaLock = true;
	CHECK(areaClearPixels() && areaCopy(true));    // alfa bloqueado
	layer[0].px[22 * 64 + 30] = 0x00FF0080;
	layer[0].px[22 * 64 + 31] = 0;
	CHECK(!areaFillPixels(0x0000FF, 255));
	CHECK(layer[0].px[22 * 64 + 30] == 0x0000FF80 && !layer[0].px[22 * 64 + 31]);
	layer[0].alphaLock = false;
	layer[0].locked = true;
	CHECK(areaFillPixels(1, 255) == OP_LOCKED && areaClearPixels() == OP_LOCKED);
	layer[0].locked = false;

	// copiar vira camada nova; recortar tira da de origem num passo so
	u32 h = docHash();
	int n = doc.n;
	CHECK(!areaCopy(false) && doc.n == n + 1 && active == 1);
	CHECK(layer[1].px[22 * 64 + 20] == layer[0].px[22 * 64 + 20] && !layer[1].px[0]);
	CHECK(layer[0].px[22 * 64 + 22]);
	undoDo();
	CHECK(doc.n == n && docHash() == h);
	setActive(0);
	CHECK(!areaCopy(true) && doc.n == n + 1);
	CHECK(!layer[0].px[22 * 64 + 22] && layer[1].px[22 * 64 + 22] && layer[0].px[0]);
	undoDo();
	CHECK(doc.n == n && docHash() == h);
	setActive(0);
	memset(layer[0].px, 0, 64 * 48 * 4);
	CHECK(areaCopy(false) && doc.n == n);          // nada para copiar

	// contorno: um retangulo sao quatro trechos
	AntSeg seg[16];
	CHECK(areaAnts(seg, 16) == 4);
	CHECK(seg[0].x0 == 20 && seg[0].y0 == 12 && seg[0].x1 == 40 && seg[0].y1 == 12);
	CHECK(seg[2].x0 == 20 && seg[2].y1 == 32);
	CHECK(areaAnts(seg, 2) == 2);
	shapeRect(m, 0, 0, 64, 10);                    // encostada na borda
	CHECK(!areaCombine(m, AC_NEW) && areaAnts(seg, 16) == 4);
	areaDrop();
	CHECK(!areaAnts(seg, 16));

	// documento novo nao herda a selecao
	shapeRect(m, 1, 1, 5, 5);
	CHECK(!areaCombine(m, AC_NEW) && areaOn && docFresh(64, 48, 1) && !areaOn);
}

// pontos coloridos e semitransparentes num retangulo
static void speckle(u32 *px, int x0, int y0, int x1, int y1)
{
	for (int y = y0; y < y1; y++)
		for (int x = x0; x < x1; x++)
			px[y * doc.w + x] = (rnd() & ~0xFFu) | (1 + rnd() % 255);
}

static int differ(const u32 *a, const u32 *b)
{
	int n = 0;
	for (int i = 0; i < doc.w * doc.h; i++) n += a[i] != b[i];
	return n;
}

static void testWarp(void)
{
	CHECK(docFresh(64, 48, 1) && layerSetKind(&layer[0], LK_RASTER));
	static u32 src[64 * 48], out[64 * 48];
	memset(src, 0, sizeof src);
	speckle(src, 10, 8, 30, 20);
	int box[4] = { 10, 8, 30, 20 };
	Pt q[4], c[16];

	// identidade: igual pixel a pixel, na homografia e no retalho
	boxCorners(box, q);
	memset(out, 0, sizeof out);
	warpQuad(out, src, box, q);
	CHECK(!differ(out, src));
	patchFrom(c, q);
	memset(out, 0, sizeof out);
	warpPatch(out, src, box, c);
	CHECK(!differ(out, src));

	// andar um numero inteiro de pixels
	for (int i = 0; i < 4; i++) { q[i].x += 7; q[i].y += 5; }
	memset(out, 0, sizeof out);
	warpQuad(out, src, box, q);
	CHECK(out[13 * 64 + 17] == src[8 * 64 + 10] && out[24 * 64 + 36] == src[19 * 64 + 29]);
	CHECK(!out[8 * 64 + 10]);

	// espelhar: cantos trocados de lado
	Pt flip[4] = { { 30, 8 }, { 10, 8 }, { 10, 20 }, { 30, 20 } };
	CHECK(quadConvex(flip));
	memset(out, 0, sizeof out);
	warpQuad(out, src, box, flip);
	CHECK(out[8 * 64 + 29] == src[8 * 64 + 10] && out[10 * 64 + 10] == src[10 * 64 + 29]);

	// a homografia leva os quatro cantos aonde se pediu
	Pt from[4], to[4] = { { 3, 2 }, { 50, 9 }, { 44, 40 }, { 8, 30 } };
	double h[8];
	boxCorners(box, from);
	CHECK(homography(from, to, h));
	for (int i = 0; i < 4; i++) {
		Pt p = homMap(h, from[i].x, from[i].y);
		CHECK(fabsf(p.x - to[i].x) < 0.01f && fabsf(p.y - to[i].y) < 0.01f);
	}
	CHECK(quadConvex(to));
	Pt bent[4] = { { 0, 0 }, { 20, 0 }, { 5, 5 }, { 0, 20 } };
	CHECK(!quadConvex(bent));
	Pt flat[4] = { { 0, 0 }, { 5, 0 }, { 10, 0 }, { 15, 0 } };
	CHECK(!quadConvex(flat) && !homography(flat, from, h));

	// quadrilatero e retalho maiores que o canvas nao saem dele (ASan)
	Pt big[4] = { { -500, -300 }, { 900, -200 }, { 700, 600 }, { -400, 500 } };
	warpQuad(out, src, box, big);
	patchFrom(c, big);
	warpPatch(out, src, box, c);
	warpQuad(out, src, box, flat);

	// amostra no meio de um pixel opaco e um vazio: metade do alfa, mesma cor
	u32 two[2] = { 0x80402FFF, 0 };
	u32 m = sampleBi(two, 2, 1, 1.0f, 0.5f);
	CHECK((m >> 8) == 0x80402F && abs((int)(m & 0xFF) - 128) <= 1);
	CHECK(!sampleBi(two, 2, 1, 5, 0.5f) && !sampleBi(two, 2, 1, -3, 0.5f));
}

static void testFloat(void)
{
	CHECK(docFresh(64, 48, 1) && layerSetKind(&layer[0], LK_RASTER));
	undoClear();
	static u8 mm[64 * 48];
	static u32 before[64 * 48];
	Pt q[4], c[16];
	u32 *px = layer[0].px;

	CHECK(floatBegin(true));                       // camada vazia
	speckle(px, 10, 8, 30, 20);
	memcpy(before, px, sizeof before);

	// cancelar devolve tudo e nao gera passo
	CHECK(!floatBegin(true) && flBox[0] == 10 && flBox[1] == 8 && flBox[2] == 30 && flBox[3] == 20);
	CHECK(!px[10 * 64 + 15]);
	floatCancel();
	CHECK(!differ(px, before) && !undoCount && !flOpen);

	// aplicar andando 20 px: um passo so, e desfazer volta
	CHECK(!floatBegin(true));
	boxCorners(flBox, q);
	for (int i = 0; i < 4; i++) q[i].x += 20;
	CHECK(!floatCommit(q, NULL) && undoCount == 1);
	CHECK(!px[10 * 64 + 15] && px[10 * 64 + 35] == before[10 * 64 + 15]);
	undoDo();
	CHECK(!differ(px, before));
	undoRedo();
	CHECK(px[10 * 64 + 35] == before[10 * 64 + 15]);
	undoDo();

	// com selecao, so ela vai, e a selecao vai junto
	undoClear();
	shapeRect(mm, 10, 8, 20, 20);
	CHECK(!areaCombine(mm, AC_NEW) && !floatBegin(true) && flBox[2] == 20);
	CHECK(px[10 * 64 + 25] == before[10 * 64 + 25] && !px[10 * 64 + 15]);
	boxCorners(flBox, q);
	for (int i = 0; i < 4; i++) q[i].y += 24;
	CHECK(!floatCommit(q, NULL));
	CHECK(px[34 * 64 + 15] == before[10 * 64 + 15] && !px[10 * 64 + 15]);
	CHECK(areaOn && areaMask[34 * 64 + 15] == 255 && !areaMask[10 * 64 + 15]);
	undoDo();                                      // desenho e selecao de uma vez
	CHECK(!differ(px, before) && areaOn && areaMask[10 * 64 + 15] == 255);
	areaDrop();

	// retalho: puxar um ponto do meio muda o miolo
	CHECK(!floatBegin(true));
	boxCorners(flBox, q);
	patchFrom(c, q);
	c[5].x += 6; c[5].y += 4;
	CHECK(!floatCommit(NULL, c) && differ(px, before) > 20);
	undoDo();
	CHECK(!differ(px, before));

	layer[0].locked = true;
	CHECK(floatBegin(true) == OP_LOCKED && liquifyBegin() == OP_LOCKED);
	layer[0].locked = false;
}

static void testLiquify(void)
{
	CHECK(docFresh(64, 48, 1) && layerSetKind(&layer[0], LK_RASTER));
	undoClear();
	static u32 before[64 * 48];
	static u8 mm[64 * 48];
	u32 *px = layer[0].px;
	for (int y = 0; y < 48; y++)
		for (int x = 0; x < 64; x++) px[y * 64 + x] = x < 32 ? 0xFF0000FF : 0x0000FFFF;
	memcpy(before, px, sizeof before);

	CHECK(!liquifyBegin() && !differ(px, before));
	liquifyDab(LQ_PUSH, 32, 24, 14, 6, 0);         // a borda anda para a direita
	CHECK(px[24 * 64 + 34] == 0xFF0000FF && px[2 * 64 + 34] == before[2 * 64 + 34]);
	for (int k = 0; k < 60; k++) liquifyDab(LQ_RESTORE, 32, 24, 30, 0, 0);
	CHECK(differ(px, before) < 8);
	liquifyCancel();
	CHECK(!differ(px, before) && !undoCount);

	// cada pincel mexe so perto de onde passa
	for (int mode = 0; mode < LQ_RESTORE; mode++) {
		CHECK(!liquifyBegin());
		for (int k = 0; k < 10; k++) liquifyDab(mode, 32, 24, 10, 3, 2);
		bool far = false;
		for (int y = 0; y < 48; y++)
			for (int x = 0; x < 64; x++)
				if (abs(x - 32) > 14 || abs(y - 24) > 14) far = far || px[y * 64 + x] != before[y * 64 + x];
		CHECK(!far);
		CHECK(mode == LQ_PINCH || mode == LQ_BLOAT || differ(px, before) > 4);
		liquifyCancel();
	}

	// pincel enorme na borda do canvas, muitas vezes (ASan)
	CHECK(!liquifyBegin());
	for (int k = 0; k < 400; k++) liquifyDab(k % LQ_N, k % 70 - 3, k % 50 - 1, 100, 40, -40);
	liquifyCommit();
	CHECK(!flOpen && !lqField);
	if (undoCount) undoDo();
	CHECK(!differ(px, before));

	// a selecao segura o que esta fora dela
	shapeRect(mm, 0, 0, 64, 24);
	CHECK(!areaCombine(mm, AC_NEW) && !liquifyBegin());
	liquifyDab(LQ_PUSH, 32, 24, 14, 8, 0);
	CHECK(px[20 * 64 + 34] == 0xFF0000FF && px[28 * 64 + 34] == 0x0000FFFF);
	liquifyCommit();
	areaDrop();
}

#include "teste-pincel.h"
#include "teste-construcao.h"
#include "teste-referencia.h"
#include "teste-nitido.h"

int main(void)
{
	CHECK(docFresh(320, 240, 3));     // antes de tudo: aloca os buffers
	testDoc();
	testRoundTrip(37, 23);
	testRoundTrip(320, 240);
	testUnknownBlock();
	testBroken();
	testV1();
	testUndoPixels();
	testUndoLimit();
	testUndoVector();
	testOps();
	testMerge();
	testUndoGroups();
	testBlend();
	testClipMask();
	testName();
	testCompose();
	testThumb();
	testShapes();
	testFlood();
	testArea();
	testWarp();
	testFloat();
	testLiquify();
	testPincel();
	testConstrucao();
	testReferencia();
	testNitido();
	testLimits();

	// solta tudo, para o LeakSanitizer valer
	undoClear();
	for (int i = 0; i < LAYER_MAX; i++) layerFree(&layer[i]);
	free(strokeBase); free(strokeCov); free(editBase); free(bakeMark); free(tlRaw); free(tlZ);
	free(pixBefore); free(pixTmp); free(pixZ);
	free(areaMask); free(areaWork);

	printf("%d verificacoes, %d falhas\n", checks, fails);
	return fails != 0;
}
