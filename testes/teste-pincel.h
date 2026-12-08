// Testes da fase 3: o motor de pincel, a biblioteca, os pinceis no arquivo, a
// estabilizacao e o balde. Incluido por teste.c.
#pragma once

#include "preencher.h"
#include "tinta.h"
#include "antigo.h"

// ------------------------------------------------- as imagens, sem a libpng

static u32 be32(const u8 *p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }

// So o que o gerador escreve: cinza de 8 bits, um IDAT, sem filtro.
static u8 *grayLoad(const char *path, int *w, int *h)
{
	FILE *f = fopen(path, "rb");
	if (!f) return NULL;
	static u8 file[1 << 16];
	size_t n = fread(file, 1, sizeof file, f);
	fclose(f);

	const u8 *idat = NULL;
	u32 idatLen = 0;
	int W = 0, H = 0;
	for (size_t at = 8; at + 12 <= n; ) {
		u32 len = be32(file + at);
		if (len > n - at - 12) return NULL;
		if (!memcmp(file + at + 4, "IHDR", 4) && !file[at + 17]) {
			W = be32(file + at + 8);
			H = be32(file + at + 12);
		} else if (!memcmp(file + at + 4, "IDAT", 4)) {
			idat = file + at + 8;
			idatLen = len;
		}
		at += 12 + len;
	}
	if (W <= 0 || H <= 0 || W > TEX_SIDE || H > TEX_SIDE || !idat) return NULL;

	uLongf rawLen = (uLongf)(W + 1) * H;
	u8 *raw = malloc(rawLen), *px = malloc((size_t)W * H);
	bool ok = uncompress(raw, &rawLen, idat, idatLen) == Z_OK && rawLen == (uLongf)(W + 1) * H;
	for (int y = 0; ok && y < H; y++) {
		ok = !raw[y * (W + 1)];
		memcpy(px + y * W, raw + y * (W + 1) + 1, W);
	}
	free(raw);
	if (!ok) { free(px); return NULL; }
	*w = W; *h = H;
	return px;
}

// ----------------------------------------------------------------- apoio

#define PW 160
#define PH 120

static float frand(float lo, float hi) { return lo + (hi - lo) * (rnd() % 10001) / 10000.0f; }

static Brush libBrushNamed(const char *file)
{
	for (int i = 0; i < libN; i++)
		if (!strcmp(lib[i].file, file)) return lib[i].b;
	CHECK(!"pincel embutido nao achado");
	return BRUSH_PLAIN;
}

static void fillLayer(int li, u32 c)
{
	for (int i = 0; i < CANVAS_W * CANVAS_H; i++) layer[li].px[i] = c;
}

// Um traco reto pelo motor, na camada ativa.
static void line(const Brush *b, float x0, float y0, float x1, float y1)
{
	brushUse(b);
	strokeOpen(x0, y0, 0);
	for (int i = 1; i <= 8; i++) strokeMove(x0 + (x1 - x0) * i / 8, y0 + (y1 - y0) * i / 8, 0);
	strokeClose();
}

static void paintDefaults(void)
{
	brushR = 8; brushRGB = 0; opacity = 255; eraser = false;
	stroking = false; paintMask = NULL; keepAlpha = false; paintSel = NULL;
}

// Um caminho suave, com pegas curtas, dentro do canvas.
static Path softPath(int nodes, bool variable, bool closed)
{
	Path p = { 0 };
	p.n = calloc(nodes, sizeof(Node));
	p.count = nodes;
	p.width = 2 + rnd() % 30;
	p.rgba = rnd() & 0xFFFFFF;
	p.closed = closed;
	for (int j = 0; j < nodes; j++) {
		Node *n = &p.n[j];
		n->x = (int)frand(-10, CANVAS_W + 10) * SUB;
		n->y = (int)frand(-10, CANVAS_H + 10) * SUB;
		n->ix = (int)frand(-20, 20) * SUB; n->iy = (int)frand(-20, 20) * SUB;
		n->ox = -n->ix; n->oy = -n->iy;
		n->smooth = 1;
		n->w = variable ? (int)(frand(1, 30) * 16) : 0;
	}
	return p;
}

// ----------------------------------------------- o Redondo desenha como antes

static void testPlainLive(void)
{
	CHECK(docFresh(PW, PH, 1));
	static u32 base[PW * PH], want[PW * PH];
	static u8 mbase[PW * PH], mwant[PW * PH], m[PW * PH], sel[PW * PH];
	int different = 0;
	for (int i = 0; i < PW * PH; i++) { sel[i] = rnd(); mbase[i] = rnd(); }

	for (int turn = 0; turn < 300; turn++) {
		paintDefaults();
		for (int i = 0; i < PW * PH; i++) base[i] = rnd() % 3 ? rnd() : 0;
		brushR = 1 + rnd() % MAX_R;
		brushRGB = rnd() & 0xFFFFFF;
		opacity = rnd() % 2 ? 255 : 1 + rnd() % 255;
		eraser = rnd() % 4 == 0;
		bool onMask = rnd() % 5 == 0;
		keepAlpha = !onMask && rnd() % 4 == 0;
		paintSel = rnd() % 4 == 0 ? sel : NULL;

		float x[6], y[6];
		for (int i = 0; i < 6; i++) { x[i] = frand(-20, PW + 20); y[i] = frand(-20, PH + 20); }

		memcpy(canvas, base, sizeof base);
		memcpy(m, mbase, sizeof m);
		paintMask = onMask ? m : NULL;
		oldBuildMask(brushR);
		oldResidual = 0;
		stroking = false;
		if (opacity < 255 || paintSel) oldStrokeBegin();
		oldStamp((int)x[0], (int)y[0]);
		for (int i = 1; i < 6; i++) oldSegment(x[i - 1], y[i - 1], x[i], y[i]);
		stroking = false;
		memcpy(want, canvas, sizeof want);
		memcpy(mwant, m, sizeof mwant);

		memcpy(canvas, base, sizeof base);
		memcpy(m, mbase, sizeof m);
		brushUse(&BRUSH_PLAIN);
		strokeOpen(x[0], y[0], 0);
		for (int i = 1; i < 6; i++) strokeMove(x[i], y[i], frand(0, 1));
		strokeClose();
		different += memcmp(canvas, want, sizeof want) != 0 || memcmp(m, mwant, sizeof m) != 0;
	}
	CHECK(different == 0);
	paintDefaults();
}

static void testPlainBake(void)
{
	CHECK(docFresh(PW, PH, 2));
	CHECK(layerSetKind(&layer[1], LK_VECTOR));
	static u32 want[PW * PH];
	static u8 m[PW * PH], mwant[PW * PH];
	int different = 0;
	paintDefaults();
	buildMask(brushR);

	for (int turn = 0; turn < 200; turn++) {
		Path p = softPath(2 + rnd() % 5, rnd() & 1, rnd() & 1);
		p.filled = p.closed && rnd() % 2;
		p.rgba |= (u32)(rnd() % 2 ? 0 : rnd() % 250) << 24;
		bool onMask = rnd() % 5 == 0;
		u8 *mk = onMask ? m : NULL;

		memset(layer[1].px, 0, sizeof want);
		memset(m, 255, sizeof m);
		oldBakePath(1, &p, mk);
		memcpy(want, layer[1].px, sizeof want);
		memcpy(mwant, m, sizeof m);

		memset(layer[1].px, 0, sizeof want);
		memset(m, 255, sizeof m);
		bakePath(1, &p, mk);
		different += memcmp(layer[1].px, want, sizeof want) != 0 || memcmp(m, mwant, sizeof m) != 0;
		free(p.n);
	}
	CHECK(different == 0);
}

// ------------------------------------------------------------ o que ha de novo

static void testBrushText(void)
{
	char text[BRUSH_TEXT];
	for (int i = 0; i < libN; i++) {
		Brush back;
		brushParse(text, brushFormat(&lib[i].b, text, sizeof text), &back);
		CHECK(!memcmp(&back, &lib[i].b, sizeof back));
	}
	for (int turn = 0; turn < 500; turn++) {
		Brush b = BRUSH_PLAIN, back;
		for (int k = 0; k < BRUSH_KEYS; k++) {
			const BrushKey *key = &brushKey[k];
			u8 *at = (u8 *)&b + key->at;
			if (key->type == BK_TEXT) continue;
			int v = key->lo + (int)(rnd() % (key->hi - key->lo + 1));
			*at = (u8)v;
		}
		strcpy(b.name, "Meu pincel");
		strcpy(b.grain, "grao-papel.png");
		brushParse(text, brushFormat(&b, text, sizeof text), &back);
		CHECK(!memcmp(&back, &b, sizeof back));
	}
	const char *odd = "# nota\r\nnome=Um nome grande demais para caber aqui\r\nforma=estrela\n"
	                  "dureza=999\nvel_tamanho=-300\nsem_igual\ninventado=3\n";
	Brush b;
	brushParse(odd, strlen(odd), &b);
	CHECK(strlen(b.name) == BRUSH_NAME - 1 && b.shape == BS_ROUND);
	CHECK(b.hardness == 100 && b.speedSize == -100 && b.spacing == 25);
}

static void testLibrary(void)
{
	const char *user = "/tmp/pinceis-teste";
	char path[128];
	for (int n = 1; n < 4; n++) {
		snprintf(path, sizeof path, "%s/pincel%03d.txt", user, n);
		remove(path);
	}
	libLoad("romfs/pinceis", user);
	CHECK(libN == 16);
	CHECK(brushIsPlain(&lib[0].b) && !strcmp(lib[1].file, "01-lapis-hb.txt"));
	for (int i = 1; i < libN; i++) {
		const Brush *b = &lib[i].b;
		CHECK(!lib[i].user && !brushIsPlain(b) && strcmp(b->name, "Redondo"));
		CHECK(b->shape != BS_TIP || brushTex(b->tip));
		CHECK(!b->grain[0] || brushTex(b->grain));
	}
	char names[8][TEX_NAME];
	CHECK(texList("ponta-", names, 8) == 4 && texList("grao-", names, 8) == 2);
	CHECK(!brushTex("nao-existe.png") && !brushTex("../teste.c"));

	Brush b = lib[3].b;
	brushSetKey(&b, &brushKey[0], "Meu", 3);
	CHECK(!libOverwrite(3, &b) && !libDelete(3) && !libDelete(0));   // os de fabrica ficam
	int at = libAdd(&b);
	CHECK(at == 16 && lib[at].user);
	b.flow = 42;
	CHECK(libOverwrite(at, &b));
	libLoad("romfs/pinceis", user);
	CHECK(libN == 17 && lib[16].user && !memcmp(&lib[16].b, &b, sizeof b));
	CHECK(libDelete(16) && libN == 16);
	libLoad("romfs/pinceis", user);
	CHECK(libN == 16);

	while (libN < LIB_MAX) libAdd(&b);                       // enche e recusa
	CHECK(libAdd(&b) == -1);
	while (libN > 16) CHECK(libDelete(libN - 1));
}

static void testDynamics(void)
{
	CHECK(docFresh(PW, PH, 1));
	paintDefaults();

	// aerografo: as estampas se somam, mas nao passam da opacidade do traco
	Brush air = libBrushNamed("06-aerografo-macio.txt");
	fillLayer(0, 0xFFFFFFFF);
	opacity = 100; brushR = 16;
	line(&air, 30, 60, 130, 60);
	u32 darkest = 255, once = canvas[60 * PW + 80] >> 24;
	for (int i = 0; i < PW * PH; i++)
		if (canvas[i] >> 24 < darkest) darkest = canvas[i] >> 24;
	CHECK(darkest >= 255 - 100 && once < 250);
	// um segundo traco soma por cima do primeiro
	line(&air, 30, 60, 130, 60);
	CHECK(canvas[60 * PW + 80] >> 24 < once);

	// grao: o miolo do traco fica salpicado
	Brush hb = libBrushNamed("01-lapis-hb.txt");
	fillLayer(0, 0);
	paintDefaults();
	hb.speedOpacity = 0; hb.flow = 100; hb.grainDepth = 100;
	line(&hb, 30, 60, 130, 60);
	u32 lo = 255, hi = 0;
	for (int x = 40; x < 120; x++) {
		u32 a = canvas[60 * PW + x] & 0xFF;
		if (a < lo) lo = a;
		if (a > hi) hi = a;
	}
	CHECK(lo < 120 && hi > 200);

	// afinar: as pontas ficam mais finas que o meio
	Brush ink = libBrushNamed("04-nanquim.txt");
	ink.speedSize = 0; ink.taperIn = 40; ink.taperOut = 40;
	fillLayer(0, 0);
	brushR = 12;
	line(&ink, 20, 60, 140, 60);
	int tall[3] = { 0 }, at[3] = { 24, 80, 136 };
	for (int k = 0; k < 3; k++)
		for (int y = 0; y < PH; y++) tall[k] += (canvas[y * PW + at[k]] & 0xFF) > 128;
	CHECK(tall[1] > 18 && tall[0] < tall[1] / 2 && tall[2] < tall[1] / 2);
	// a borracha e a mascara tambem refazem o fim afinado
	fillLayer(0, 0x000000FF);
	eraser = true;
	line(&ink, 20, 60, 140, 60);
	CHECK((canvas[60 * PW + 80] & 0xFF) == 0 && (canvas[70 * PW + 136] & 0xFF) == 0xFF);

	// velocidade: rapido afina o nanquim e clareia o lapis
	CHECK(speedSizeFactor(&ink, 1) == 1);
	ink = libBrushNamed("04-nanquim.txt");
	CHECK(speedSizeFactor(&ink, 1) < 0.5f && speedSizeFactor(&ink, 0) == 1);
	Brush hb2 = libBrushNamed("01-lapis-hb.txt");
	CHECK(speedOpacityFactor(&hb2, 1) < 0.75f && speedOpacityFactor(&hb2, 0) == 1);

	speedReset();
	CHECK(speedPush(1, 1.0f / 60) == 0);
	float k = 0;
	for (int i = 0; i < 20; i++) k = speedPush(30, 1.0f / 60);
	CHECK(k == 1);
	paintDefaults();
}

static void testSmudge(void)
{
	CHECK(docFresh(PW, PH, 2));
	paintDefaults();
	Brush smear = libBrushNamed("15-borrar.txt");

	// vermelho a esquerda: o arraste leva ele para dentro do branco
	for (int y = 0; y < PH; y++)
		for (int x = 0; x < PW; x++) canvas[y * PW + x] = x < 60 ? 0xFF0000FF : 0xFFFFFFFF;
	line(&smear, 30, 60, 130, 60);
	u32 c = canvas[60 * PW + 70];
	CHECK(((c >> 16) & 0xFF) < 220 && c >> 24 > 240 && (c & 0xFF) == 0xFF);
	CHECK(canvas[20 * PW + 70] == 0xFFFFFFFF);

	// transparente continua transparente; com alfa bloqueado, o alfa nao muda
	fillLayer(0, 0);
	line(&smear, 30, 60, 130, 60);
	int touched = 0;
	for (int i = 0; i < PW * PH; i++) touched += (canvas[i] & 0xFF) != 0;
	CHECK(touched == 0);
	for (int y = 0; y < PH; y++)
		for (int x = 0; x < PW; x++) canvas[y * PW + x] = x < 60 ? 0xFF0000FF : x < 90 ? 0x0000FFFF : 0;
	keepAlpha = true;
	line(&smear, 30, 60, 130, 60);
	touched = 0;
	for (int y = 0; y < PH; y++)
		for (int x = 90; x < PW; x++) touched += (canvas[y * PW + x] & 0xFF) != 0;
	CHECK(touched == 0 && canvas[60 * PW + 65] >> 24 > 20);
	keepAlpha = false;

	// misturar poe cor nova e carrega a que acha
	Brush mix = libBrushNamed("14-misturar.txt");
	fillLayer(0, 0);
	brushRGB = 0x0000FF;
	line(&mix, 30, 60, 130, 60);
	c = canvas[60 * PW + 40];
	CHECK(((c >> 8) & 0xFF) > 200 && (c & 0xFF) > 40);

	// lendo a imagem inteira, a camada de baixo entra na carga
	fillLayer(0, 0xFF0000FF);
	active = 1; canvas = layer[1].px;
	smear.sampleAll = 1;
	line(&smear, 30, 60, 130, 60);
	CHECK(canvas[60 * PW + 100] >> 24 > 200 && (canvas[60 * PW + 100] & 0xFF) > 100);
	CHECK(layer[0].px[60 * PW + 100] == 0xFF0000FF);
	paintDefaults();
}

static void testWet(void)
{
	CHECK(docFresh(PW, PH, 1));
	paintDefaults();
	Brush w = libBrushNamed("13-aquarela.txt");
	w.grain[0] = 0; w.hueJitter = w.valJitter = 0;
	static u32 plain[PW * PH];
	brushR = 16; opacity = 128;

	w.wetEdge = 0;
	fillLayer(0, 0xFFFFFFFF);
	line(&w, 40, 60, 120, 60);
	memcpy(plain, canvas, sizeof plain);
	w.wetEdge = 80;
	fillLayer(0, 0xFFFFFFFF);
	line(&w, 40, 60, 120, 60);

	CHECK(canvas[60 * PW + 80] == plain[60 * PW + 80]);     // o miolo nao muda
	int darker = 0, lighter = 0;
	for (int y = 40; y < 52; y++) {
		darker  += canvas[y * PW + 80] >> 24 < plain[y * PW + 80] >> 24;
		lighter += canvas[y * PW + 80] >> 24 > plain[y * PW + 80] >> 24;
	}
	CHECK(darker > 2 && lighter == 0);
	paintDefaults();
}

// O mesmo caminho assa sempre igual, mesmo com sorteio; e as amostras da
// lista nao mexem no documento.
static void testBakeBrushed(void)
{
	CHECK(docFresh(PW, PH, 2));
	CHECK(layerSetKind(&layer[1], LK_VECTOR));
	paintDefaults();
	static u32 first[PW * PH];
	Path p = softPath(5, true, false);
	for (int j = 0; j < p.count; j++) {
		p.n[j].x = (20 + j * 30) * SUB;
		p.n[j].y = (40 + (j & 1) * 40) * SUB;
	}
	for (int i = 1; i < libN; i++) {
		Brush b = lib[i].b;
		b.scatter = 30; b.hueJitter = 5;
		p.brush = docBrushIndex(&b);
		memset(layer[1].px, 0, sizeof first);
		bakePath(1, &p, NULL);
		memcpy(first, layer[1].px, sizeof first);
		memset(layer[1].px, 0, sizeof first);
		bakePath(1, &p, NULL);
		CHECK(!memcmp(first, layer[1].px, sizeof first));
		int ink = 0;
		for (int k = 0; k < PW * PH; k++) ink += (first[k] & 0xFF) != 0;
		CHECK(ink > 50);
	}
	CHECK(brushR == 8 && opacity == 255 && !stroking && canvas == layer[active].px);
	free(p.n);

	static u32 px[96 * 32], base[96 * 32];
	static u8 cov[96 * 32];
	u32 before = docHash();
	u32 *cv = canvas, *sb = strokeBase;
	for (int i = 0; i < libN; i++) {
		brushSample(&lib[i].b, px, base, cov, 96, 32, 6, 0, false);
		int dark = 0;
		for (int k = 0; k < 96 * 32; k++) dark += px[k] != px[0];
		CHECK(dark > 20);
		brushSample(&lib[i].b, px, base, cov, 96, 32, 20, 0, true);
	}
	CHECK(docHash() == before && canvas == cv && strokeBase == sb);
	CHECK(doc.w == PW && doc.h == PH && brushR == 8 && opacity == 255 && !eraser);
}

// Os pinceis dos caminhos vao para o arquivo e voltam.
static void testBrushFile(void)
{
	CHECK(docFresh(PW, PH, 2));
	CHECK(layerSetKind(&layer[1], LK_VECTOR));
	paintDefaults();
	for (int j = 0; j < 4; j++) {
		layer[1].path[j] = softPath(3, false, false);
		layer[1].paths = layer[1].pathsHi = j + 1;
	}
	size_t plainLen;
	u8 *plain = docSerialize(0, &plainLen);
	for (size_t i = 0; i + 4 <= plainLen; i++)          // so o simples: como antes
		CHECK(memcmp(plain + i, "BRSH", 4) && memcmp(plain + i, "PBRS", 4));
	free(plain);

	Brush chalk = libBrushNamed("09-giz.txt"), flat = libBrushNamed("11-chato.txt");
	Brush unused = libBrushNamed("05-marcador.txt");
	docBrushIndex(&unused);                             // nenhum caminho usa
	layer[1].path[0].brush = docBrushIndex(&flat);
	layer[1].path[2].brush = docBrushIndex(&chalk);
	layer[1].path[3].brush = docBrushIndex(&flat);
	CHECK(layer[1].path[0].brush == layer[1].path[3].brush && docBrushN == 3);
	CHECK(docBrushIndex(&BRUSH_PLAIN) == 0 && layerTextured(&layer[1]));

	size_t len;
	u8 *raw = docSerialize(0, &len);
	ProjHdr hd = { 2, PW, PH, 2, 0 };
	CHECK(raw && docFresh(320, 240, 3) && docBrushN == 0);
	CHECK(docParse(raw, len, &hd));
	CHECK(docBrushN == 2);                              // so os usados
	CHECK(!strcmp(pathBrush(&layer[1].path[0])->name, "Pincel chato"));
	CHECK(pathBrush(&layer[1].path[1]) == &BRUSH_PLAIN);
	CHECK(!strcmp(pathBrush(&layer[1].path[2])->name, "Giz"));
	CHECK(layer[1].path[3].brush == layer[1].path[0].brush);
	Brush want = chalk;
	want.speedSize = want.speedOpacity = 0;
	CHECK(!memcmp(pathBrush(&layer[1].path[2]), &want, sizeof want));

	size_t again;
	u8 *raw2 = docSerialize(0, &again);
	CHECK(again == len && !memcmp(raw, raw2, len));
	free(raw2);

	int accepted = 0;
	u32 keep = docHash();
	for (size_t cut = 0; cut < len; cut++) {
		if (cut == len - 8 - 2 - 4) continue;       // sem o PBRS inteiro ainda abre
		u8 *part = malloc(cut ? cut : 1);
		memcpy(part, raw, cut);
		accepted += docParse(part, cut, &hd);
		free(part);
	}
	CHECK(accepted == 0 && docHash() == keep);
	u8 *bad = malloc(len);
	for (int i = 0; i < 3000; i++) {                    // so nao pode estourar
		memcpy(bad, raw, len);
		for (int k = 0; k < 3; k++) bad[rnd() % (len < 400 ? len : 400)] = rnd();
		docParse(bad, len, &hd);
	}
	free(bad);
	free(raw);
}

static void testStab(void)
{
	float x, y;
	// desligada, e a suavizacao de antes, ponto por ponto
	ropeLen = 0; avgLen = 1;
	stabStart(10, 10);
	float px = 10, py = 10;
	for (int i = 0; i < 100; i++) {
		float tx = frand(0, 300), ty = frand(0, 200), k = frand(0.2f, 1);
		px += (tx - px) * k;
		py += (ty - py) * k;
		stabPush(tx, ty, k, 0, &x, &y);
		CHECK(x == px && y == py);
	}
	// a corda so arrasta a ponta quando estica
	stabStart(0, 0);
	stabPush(10, 0, 1, 16, &x, &y);
	CHECK(x == 0 && y == 0);
	stabPush(40, 0, 1, 16, &x, &y);
	CHECK(fabsf(x - 24) < 0.001f && y == 0);
	// a media tira o tremor
	avgLen = 8;
	stabStart(0, 0);
	float worst = 0;
	for (int i = 1; i < 40; i++) {
		stabPush(i * 4, (i & 1) ? 6 : -6, 1, 0, &x, &y);
		if (i > 10 && fabsf(y) > worst) worst = fabsf(y);
	}
	CHECK(worst < 1.6f);
	avgLen = 1;
}

// Um quadrado de lado a lado (x0..x1), com `gap` px abertos no topo.
static void box(u32 *img, int gap)
{
	memset(img, 0, PW * PH * 4);
	for (int x = 40; x <= 100; x++) {
		if (x < 70 || x >= 70 + gap) img[30 * PW + x] = 0x000000FF;
		img[90 * PW + x] = 0x000000FF;
	}
	for (int y = 30; y <= 90; y++) img[y * PW + 40] = img[y * PW + 100] = 0x000000FF;
}

static void testFill(void)
{
	CHECK(docFresh(PW, PH, 1));
	paintDefaults();
	static u32 img[PW * PH], before[PW * PH];
	static u8 m[PW * PH];
	const double inside = 59 * 59;

	box(img, 0);
	CHECK(fillRegion(m, img, 60, 60, 20, 0, 0) && areaSum(m) == inside);
	CHECK(fillRegion(m, img, 60, 60, 20, 0, 1) && areaSum(m) > inside);
	CHECK(m[30 * PW + 60] == 255 && !m[29 * PW + 60]);       // entrou embaixo da linha
	box(img, 3);
	CHECK(fillRegion(m, img, 60, 60, 20, 0, 0) && areaSum(m) > inside * 2);   // vazou
	CHECK(fillRegion(m, img, 60, 60, 20, 1, 0) && areaSum(m) > inside * 2);   // fresta maior
	CHECK(fillRegion(m, img, 60, 60, 20, 2, 0) && areaSum(m) <= inside && areaSum(m) > inside - 40);
	CHECK(m[31 * PW + 41] == 255 && !m[20 * PW + 71]);
	// tocar colado na linha nao fecha frestas, mas pinta
	CHECK(fillRegion(m, img, 41, 31, 20, 2, 0) && m[31 * PW + 41] == 255);
	CHECK(fillRegion(m, img, -1, 3, 20, 0, 1) && areaSum(m) == 0);

	box(img, 0);
	memcpy(canvas, img, sizeof img);
	memcpy(before, img, sizeof img);
	fillRegion(m, before, 60, 60, 20, 0, 0);
	fillPaint(before, m, 0xFF0000, 255);
	CHECK(canvas[60 * PW + 60] == 0xFF0000FF && canvas[10 * PW + 10] == 0);
	fillPaint(before, m, 0xFF0000, 128);                     // parte sempre de antes
	CHECK((canvas[60 * PW + 60] & 0xFF) == 128);

	layer[0].alphaLock = true;                               // so recolore o que ha
	fillRegion(m, before, 40, 60, 20, 0, 0);
	fillPaint(before, m, 0x00FF00, 255);
	CHECK(canvas[60 * PW + 40] == 0x00FF00FF && canvas[60 * PW + 60] == 0);
	layer[0].alphaLock = false;
}

static void testPincel(void)
{
	libLoad("romfs/pinceis", "/tmp/pinceis-teste");
	testPlainLive();
	testPlainBake();
	testBrushText();
	testLibrary();
	testDynamics();
	testSmudge();
	testWet();
	testBakeBrushed();
	testBrushFile();
	testStab();
	testFill();
	texFree();
	free(trail);
	trail = NULL;
}
