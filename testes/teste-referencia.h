// Camada de referencia: assar, o que fica fora do desenho, desfazer e arquivo.
// Incluido por teste.c.

#include "refs.h"

// Imagens de mentira: o nome diz o tamanho e o conteudo. "metade" tem a metade
// esquerda vermelha e a direita azul; "sumiu" nao abre.
static int decodes;

static bool refDecode(const char *name, u32 **px, int *w, int *h)
{
	if (strstr(name, "sumiu")) return false;
	int ww = strstr(name, "grande") ? 200 : 40, hh = strstr(name, "grande") ? 100 : 20;
	u32 *p = (u32 *)malloc((size_t)ww * hh * 4);
	if (!p) return false;
	for (int y = 0; y < hh; y++)
		for (int x = 0; x < ww; x++)
			p[y * ww + x] = x < ww / 2 ? 0xFF0000FFu : 0x0000FFFFu;
	*px = p; *w = ww; *h = hh;
	decodes++;
	return true;
}

static u32 refAt(int li, int x, int y)
{
	return layer[li].px[(size_t)y * doc.w + x];
}

// Documento de 100x60 com uma camada de referencia no fundo e tinta preta num
// pixel da de cima.
static void refDoc(void)
{
	CHECK(docFresh(100, 60, 2));
	CHECK(layerSetKind(&layer[1], LK_RASTER));
	setActive(1);
	layer[1].px[5 * 100 + 5] = 0x000000FFu;
	CHECK(!opNewRef());
	CHECK(doc.n == 3 && active == 0 && layer[0].kind == LK_REF);
}

static void refAddNamed(const char *name, float x, float y)
{
	RefPic *p = refPicOpen(name, 0, 0);
	CHECK(p != NULL);
	CHECK(!opRefAdd(0, p, x, y));
	refPicDrop(p);                      // a lista tem a dela
}

static void testRefBake(void)
{
	refDoc();
	refAddNamed("referencias/metade.png", 50, 30);
	RefItem *it = &layer[0].ref[0];
	CHECK(layer[0].refs == 1 && it->scale == 1.0f && it->pic->uses == 1);   // so a lista; o desfazer guardou a vazia

	// 40 x 20 centrada em (50, 30): vermelho a esquerda, azul a direita
	CHECK(refAt(0, 40, 30) == 0xFF0000FFu);
	CHECK(refAt(0, 60, 30) == 0x0000FFFFu);
	CHECK(refAt(0, 29, 30) == 0 && refAt(0, 70, 30) == 0 && refAt(0, 50, 19) == 0);

	CHECK(!opRefFlip(0, 0));
	CHECK(refAt(0, 40, 30) == 0x0000FFFFu && refAt(0, 60, 30) == 0xFF0000FFu);
	CHECK(!opRefFlip(0, 0));

	// um quarto de volta: o vermelho vai para cima
	it = &layer[0].ref[0];
	it->angle = 3.14159265f / 2;
	refBake(0, true);
	CHECK(refAt(0, 50, 15) == 0xFF0000FFu && refAt(0, 50, 45) == 0x0000FFFFu);
	CHECK(refAt(0, 35, 30) == 0);
	float u, v;
	CHECK(refToImage(it, 50, 15, &u, &v) && u < 20);
	CHECK(refHit(layer[0].ref, 1, 50, 30) == 0 && refHit(layer[0].ref, 1, 20, 30) == -1);
	float cx[4], cy[4];
	refCorners(it, cx, cy);
	CHECK(fabsf(cx[0] - 60) < 0.01f && fabsf(cy[0] - 10) < 0.01f);

	// reduzida e rascunho rapido continuam dentro do lugar
	it->angle = 0;
	it->scale = 0.25f;
	refBake(0, true);
	CHECK(refAt(0, 46, 30) == 0xFF0000FFu && refAt(0, 53, 30) == 0x0000FFFFu && refAt(0, 40, 30) == 0);
	refBake(0, false);
	CHECK(refAt(0, 46, 30) == 0xFF0000FFu);

	// maior que o canvas e para fora dele: nada fora dos limites (ASan confere)
	it->scale = 8;
	it->x = -30; it->y = 80;
	refBake(0, true);
	refBake(0, false);

	// imagem grande entra reduzida para caber
	refAddNamed("referencias/grande.png", 50, 30);
	CHECK(layer[0].refs == 2 && fabsf(layer[0].ref[1].scale - 0.3f) < 0.001f);
}

static void testRefOutside(void)
{
	refDoc();
	refAddNamed("referencias/metade.png", 50, 30);
	size_t at = 30 * 100 + 40;

	u8 *flat = (u8 *)malloc(100 * 60 * 4);
	flatten(flat);                       // o que vira PNG e time-lapse
	CHECK(flat[at * 4] == 255 && flat[at * 4 + 1] == 255 && flat[at * 4 + 2] == 255);
	CHECK(flat[(5 * 100 + 5) * 4] == 0);
	free(flat);

	u32 *art = (u32 *)malloc(100 * 60 * 4);
	composeArt(art);                     // o que o balde le
	CHECK(art[at] == 0xFFFFFFFFu);
	composeRect(art, NULL, true, 0, doc.n, 0, 0, 100, 60);   // a tela
	CHECK(art[at] == 0xFF0000FFu);
	free(art);

	CHECK(pickColor(40, 30) == 0xFF0000);   // o conta-gotas pega dela
	CHECK(composeClear(at) == 0);           // o borrar nao

	// o recorte passa por ela
	setActive(2);
	CHECK(!opToggle(2, LF_CLIP));
	CHECK(clipBase(2) == 1);
	CHECK(!opMove(-1));                     // recortada vai para baixo da de baixo
	CHECK(!opMove(1));
	CHECK(opToggle(0, LF_CLIP) == OP_REF && opToggle(0, LF_ALPHA) == OP_REF);
	setActive(1);
	CHECK(!opToggle(1, LF_CLIP));           // so a referencia abaixo: nao recorta
	CHECK(clipBase(1) == -1);
	CHECK(clipTop(0) == 1);

	setActive(0);
	CHECK(opToggleKind() == OP_REF && opMaskNew() == OP_REF);
	bool baked;
	CHECK(opMergeDown(&baked) != NULL);
	setActive(1);
	CHECK(opMergeDown(&baked) == OP_REF && doc.n == 3);
}

static void testRefUndo(void)
{
	refDoc();
	tlPending = false;
	refAddNamed("referencias/metade.png", 50, 30);
	refAddNamed("referencias/grande.png", 20, 20);
	CHECK(refTotal() == 2 && !tlPending);               // fora do time-lapse
	u32 two = hashBytes(2166136261u, layer[0].px, 100 * 60 * 4);

	CHECK(!opRefRaise(0, 0));
	CHECK(strstr(layer[0].ref[1].pic->name, "metade"));
	undoDo();
	CHECK(strstr(layer[0].ref[0].pic->name, "metade"));
	CHECK(hashBytes(2166136261u, layer[0].px, 100 * 60 * 4) == two && !tlPending);

	CHECK(!opRefRemove(0, 0));
	CHECK(layer[0].refs == 1);
	undoDo();
	CHECK(layer[0].refs == 2 && hashBytes(2166136261u, layer[0].px, 100 * 60 * 4) == two);
	undoRedo();
	CHECK(layer[0].refs == 1);
	undoDo();

	CHECK(!opRefClear(0));
	CHECK(layer[0].refs == 0 && refAt(0, 40, 30) == 0);
	undoDo();
	CHECK(layer[0].refs == 2);

	// duplicar divide as imagens; apagar e desfazer devolve a camada assada
	CHECK(!opDuplicate());
	CHECK(refTotal() == 4 && layer[active].ref[0].pic == layer[0].ref[0].pic);
	CHECK(!opDelete());
	undoDo();
	CHECK(layer[1].kind == LK_REF && layer[1].refs == 2 &&
	      hashBytes(2166136261u, layer[1].px, 100 * 60 * 4) == two);

	// limite do desenho
	while (refTotal() < REF_MAX) refAddNamed("referencias/metade.png", 50, 30);
	RefPic *p = refPicOpen("referencias/metade.png", 0, 0);
	CHECK(opRefAdd(0, p, 50, 30) != NULL);
	refPicDrop(p);
	CHECK(refTotal() == REF_MAX);

	layer[0].locked = true;
	CHECK(opRefClear(0) == OP_LOCKED && opRefRemove(0, 0) == OP_LOCKED);
	layer[0].locked = false;
	CHECK(refShut(2) != NULL);                          // a de tinta nao e referencia
	CHECK(docFresh(20, 20, 1));                          // solta tudo (ASan confere)
}

static void testRefFile(void)
{
	refDoc();
	refAddNamed("referencias/metade.png", 50, 30);
	refAddNamed("referencias/metade.png", 30, 20);
	RefItem *it = &layer[0].ref[1];
	it->angle = 0.5f; it->scale = 0.75f; it->flip = 1;
	refBake(0, true);
	layer[0].opacity = 128;
	u32 pic = hashBytes(2166136261u, layer[0].px, 100 * 60 * 4);

	size_t len;
	u8 *raw = docSerialize(1, &len);
	CHECK(raw != NULL);
	ProjHdr hd = { 2, 100, 60, 3, 1 };
	CHECK(docFresh(100, 60, 1));
	decodes = 0;
	CHECK(docParse(raw, len, &hd));
	CHECK(doc.n == 3 && layer[0].kind == LK_REF && layer[0].refs == 2 && layer[0].opacity == 128);
	CHECK(layer[0].ref[0].pic == layer[0].ref[1].pic && decodes == 1);
	it = &layer[0].ref[1];
	CHECK(it->x == 44 && it->y == 30 && it->angle == 0.5f && it->scale == 0.75f && it->flip == 1);
	CHECK(hashBytes(2166136261u, layer[0].px, 100 * 60 * 4) == pic);
	CHECK(layer[2].px[5 * 100 + 5] == 0x000000FFu);

	// os pixels da referencia nao vao para o arquivo
	size_t found = 0;
	for (size_t i = 0; i + 4 <= len; i++)
		if (!memcmp(raw + i, "REFS", 4)) found++;
	CHECK(found == 1);

	// arquivo sumido: a imagem guarda o lugar e volta a ser gravada
	char *at = NULL;
	for (size_t i = 0; i + 6 <= len && !at; i++)
		if (!memcmp(raw + i, "metade", 6)) at = (char *)raw + i;
	CHECK(at != NULL);
	memcpy(at, "sumiu_", 6);
	CHECK(docParse(raw, len, &hd));
	CHECK(layer[0].refs == 2 && layer[0].ref[0].pic->px == NULL && layer[0].ref[0].pic->w == 40);
	CHECK((refAt(0, 68, 30) & 0xFF) == 0xA0);
	size_t len2;
	u8 *again = docSerialize(1, &len2);
	CHECK(again && len2 == len && !memcmp(again, raw, len));
	free(again);

	// nome que sairia da pasta do app e recusado
	memcpy(at, "../x__", 6);
	CHECK(!docParse(raw, len, &hd));

	// arquivo cortado ou com lixo nao derruba
	memcpy(at, "metade", 6);
	for (size_t cut = len - 80; cut < len; cut++) {
		u8 *part = (u8 *)malloc(cut);
		memcpy(part, raw, cut);
		docParse(part, cut, &hd);
		free(part);
	}
	for (int k = 0; k < 400; k++) {
		u8 *bad = (u8 *)malloc(len);
		memcpy(bad, raw, len);
		bad[len - 1 - rnd() % 80] = rnd();
		docParse(bad, len, &hd);
		free(bad);
	}
	free(raw);
	CHECK(docFresh(20, 20, 1));
}

static void testReferencia(void)
{
	testRefBake();
	testRefOutside();
	testRefUndo();
	testRefFile();
}
