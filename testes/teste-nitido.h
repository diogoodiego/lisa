// A vista ampliada em alta definicao: borda nitida, opacidade sem emendas,
// qualquer pincel, e pixels compostos como na tela. Incluido por teste.c.

#include "nitido.h"

#define NW 320
#define NH 240

static u32 nOut[NW * NH], nTmp[NW * NH], nBase[NW * NH];

static void sharpRender(float x, float y, float s)
{
	Sharp h = { .out = nOut, .tmp = nTmp, .base = nBase };
	sharpStart(&h, x, y, s);
	int steps = 0;
	while (!sharpStep(&h) && steps < 10000) steps++;
	CHECK(steps < 10000);
}

static u32 sharpPx(int x, int y) { return nOut[y * NW + x]; }

static void sharpDoc(void)
{
	CHECK(docFresh(NW, NH, 2));
	CHECK(layerSetKind(&layer[1], LK_VECTOR));
	setActive(1);
	paintDefaults();
}

static void sharpShape(int kind, float x0, float y0, float x1, float y1, int width, u32 rgba,
                       const Brush *b, bool filled)
{
	Layer *L = &layer[1];
	Path p;
	CHECK(shapeBuild(&p, kind, x0, y0, x1, y1, width, rgba));
	p.brush = b ? docBrushIndex(b) : 0;
	p.filled = filled;
	L->path[L->paths] = p;
	L->paths++;
	L->pathsHi = L->paths;
	bakeRun(1, &L->path[L->paths - 1], 1, NULL);
}

// Quantos pixels da coluna nao sao nem papel nem a cor cheia: a largura das
// duas bordas juntas.
static int sharpSoft(int x, int y0, int y1, u32 full)
{
	int n = 0;
	for (int y = y0; y < y1; y++) n += sharpPx(x, y) != full && sharpPx(x, y) != 0xFFFFFFFFu;
	return n;
}

static int sharpInk(int x, u32 full)
{
	int n = 0;
	for (int y = 0; y < NH; y++) n += sharpPx(x, y) == full;
	return n;
}

static void testSharpEdges(void)
{
	sharpDoc();
	CHECK(!sharpWanted());
	sharpShape(SH_LINE, 10, 30, 70, 30, 12, 0x000000, NULL, false);
	CHECK(sharpWanted());

	// a 8x a linha de 12 px tem uns 82 px de tela, com um px de borda de cada lado;
	// o bitmap ampliado teria degraus de 8
	sharpRender(20, 20, 8);
	CHECK(sharpPx(160, 80) == 0x000000FFu && sharpPx(160, 20) == 0xFFFFFFFFu);
	CHECK(sharpInk(160, 0x000000FFu) >= 78 && sharpInk(160, 0x000000FFu) <= 84);
	CHECK(sharpSoft(160, 0, NH, 0x000000FFu) <= 2);
	CHECK(sharpSoft(163, 0, NH, 0x000000FFu) <= 2);        // e igual ao longo dela

	// o bitmap da camada nao muda, nem fica algo marcado para redesenhar
	u32 before = docHash();
	docClean();
	sharpRender(20, 20, 8);
	CHECK(docHash() == before && dirtyX1 <= dirtyX0 && !zoomOn && canvas == layer[active].px);
	CHECK(brushR == 8 && opacity == 255 && !stroking);

	// fora da janela nao ha o que desenhar
	sharpRender(200, 150, 8);
	CHECK(sharpPx(0, 0) == 0xFFFFFFFFu && sharpPx(160, 120) == 0xFFFFFFFFu);

	layer[1].hidden = true;
	CHECK(!sharpWanted());
}

static void testSharpAlpha(void)
{
	sharpDoc();
	// meia opacidade: as emendas e o canto nao escurecem
	sharpShape(SH_RECT, 20, 20, 60, 50, 8, 0x7F000000u, NULL, false);
	sharpRender(0, 0, 4);
	u32 side = sharpPx(160, 80);
	CHECK(side != 0xFFFFFFFFu && side >> 24 > 0x70 && side >> 24 < 0x90);
	CHECK(sharpPx(80, 80) == side && sharpPx(240, 200) == side);
	int other = 0;
	for (int x = 70; x < 250; x++) other += sharpPx(x, 80) != side;
	CHECK(other == 0);
	CHECK(sharpPx(160, 140) == 0xFFFFFFFFu);

	// preenchida
	sharpDoc();
	sharpShape(SH_RECT, 10, 10, 50, 50, 2, 0x2040C0, NULL, true);
	sharpRender(0, 0, 4);
	CHECK(sharpPx(120, 120) == 0x2040C0FFu && sharpPx(220, 120) == 0xFFFFFFFFu);
}

static void testSharpBrushes(void)
{
	// nanquim: afina nas pontas e continua nitido
	sharpDoc();
	Brush ink = libBrushNamed("04-nanquim.txt");
	sharpShape(SH_LINE, 10, 30, 90, 30, 12, 0x000000, &ink, false);
	CHECK(layerTextured(&layer[1]));
	sharpRender(30, 20, 8);
	CHECK(sharpSoft(160, 0, NH, 0x000000FFu) <= 2 && sharpInk(160, 0x000000FFu) > 70);
	int middle = sharpInk(160, 0x000000FFu);
	sharpRender(0, 20, 8);
	CHECK(sharpInk(100, 0x000000FFu) < middle - 10);      // a 2,5 px do comeco

	// todos os pinceis da biblioteca desenham algo, e sempre igual
	static u32 first[NW * NH];
	for (int i = 1; i < libN; i++) {
		sharpDoc();
		Brush b = lib[i].b;
		sharpShape(SH_LINE, 10, 30, 70, 40, 12, 0x000000, &b, false);
		sharpRender(20, 20, 8);
		memcpy(first, nOut, sizeof first);
		int dark = 0;
		for (int k = 0; k < NW * NH; k++) dark += nOut[k] != 0xFFFFFFFFu;
		CHECK(dark > 2000);
		sharpRender(20, 20, 8);
		CHECK(!memcmp(first, nOut, sizeof first));
	}
}

// So com pixels, a janela sem zoom e a composicao da tela, ponto por ponto.
static void testSharpCompose(void)
{
	CHECK(docFresh(NW, NH, 4));
	for (int i = 0; i < 4; i++) {
		CHECK(layerSetKind(&layer[i], LK_RASTER));
		for (int k = 0; k < NW * NH; k++) layer[i].px[k] = rnd() | (rnd() % 3 ? 0 : 0xFF);
	}
	layer[1].opacity = 150;
	layer[2].blend = BL_MULTIPLY;
	layer[3].clip = true;
	layer[2].mask = (u8 *)malloc(NW * NH);
	for (int k = 0; k < NW * NH; k++) layer[2].mask[k] = rnd();

	static u32 want[NW * NH];
	composeRect(want, NULL, true, 0, doc.n, 0, 0, NW, NH);
	sharpRender(0, 0, 1);
	CHECK(!memcmp(want, nOut, sizeof want));

	// com zoom, cada pixel e o do canvas que cai ali
	sharpRender(40, 30, 4);
	int other = 0;
	for (int y = 0; y < NH; y++)
		for (int x = 0; x < NW; x++) other += sharpPx(x, y) != want[(30 + y / 4) * NW + 40 + x / 4];
	CHECK(other == 0);
}

static void testNitido(void)
{
	testSharpEdges();
	testSharpAlpha();
	testSharpBrushes();
	testSharpCompose();
}
