// Testes da fase 5: guias, simetria, forma automatica, figuras de varios
// contornos, texto e os blocos novos do arquivo. Incluido por teste.c depois
// de teste-pincel.h.
#pragma once

#include "construcao.h"
#include "forma.h"
#include "texto.h"

#define FONTE "romfs/fontes/1-sans.ttf"

static void testGuides(void)
{
	Guides g;
	guidesReset(&g, 320, 240);
	CHECK(!guidesAny(&g));
	Aff t[SYM_MAX];
	CHECK(symBuild(&g, t) == 1);

	float x, y;
	g.sym = SYM_VERT;
	CHECK(symBuild(&g, t) == 2);
	affPoint(&t[1], 10, 20, &x, &y);
	CHECK(x == 310 && y == 20);
	g.sym = SYM_QUAD;
	CHECK(symBuild(&g, t) == 4);
	affPoint(&t[3], 10, 20, &x, &y);
	CHECK(x == 310 && y == 220);
	g.sym = SYM_RADIAL;
	for (int n = 2; n <= 12; n++) {
		g.sectors = n;
		CHECK(symBuild(&g, t) == n);
		for (int k = 0; k < n; k++) {
			affPoint(&t[k], g.cx, g.cy, &x, &y);
			CHECK(hypotf(x - g.cx, y - g.cy) < 0.01f);         // o centro fica
			affPoint(&t[k], g.cx + 50, g.cy, &x, &y);
			CHECK(fabsf(hypotf(x - g.cx, y - g.cy) - 50) < 0.01f);
			float bx, by;
			Aff back = affInv(t[k]);
			affPoint(&back, x, y, &bx, &by);
			CHECK(hypotf(bx - g.cx - 50, by - g.cy) < 0.01f);
		}
	}

	// grade: o cruzamento devolvido e o mais perto dentre os vizinhos
	for (int kind = GRID_SQUARE; kind <= GRID_ISO; kind++) {
		g.grid = kind;
		for (int i = 0; i < 300; i++) {
			g.spacing = 4 + rnd() % 61;
			float px = frand(-50, 400), py = frand(-50, 300), nx, ny, ax, ay;
			gridNearest(&g, px, py, &nx, &ny);
			float d = hypotf(nx - px, ny - py);
			CHECK(d <= g.spacing * (kind == GRID_ISO ? 0.578f : 0.708f) + 0.01f);
			gridNearest(&g, nx, ny, &ax, &ay);              // ele e um cruzamento
			CHECK(hypotf(ax - nx, ay - ny) < 0.01f);
		}
	}
	g.grid = GRID_SQUARE; g.spacing = 32; g.snap = 1;
	x = 66; y = 62;
	CHECK(guideSnap(&g, &x, &y) && x == 64 && y == 64);
	x = 72; y = 64;
	CHECK(!guideSnap(&g, &x, &y) && x == 72);
	g.snap = 0;
	x = 65;
	CHECK(!guideSnap(&g, &x, &y) && x == 65);

	// perspectiva: um traco na direcao do ponto de fuga cai na reta dele
	guidesSetPersp(&g, 2, 320, 240);
	CHECK(g.persp == 2 && g.vx[0] < 0 && g.vx[1] > 320);
	assistStart(160, 200);
	float dx = g.vx[0] - 160, dy = g.vy[0] - 200, l = hypotf(dx, dy);
	x = 160 + dx / l * 3; y = 200 + dy / l * 3;
	CHECK(!assistPush(&g, 8, &x, &y));                    // ainda perto
	x = 160 + dx / l * 20 + 1; y = 200 + dy / l * 20 - 1;
	CHECK(assistPush(&g, 8, &x, &y));
	CHECK(fabsf((x - 160) * dy - (y - 200) * dx) / l < 0.01f);
	x = 300; y = 90;                                      // continua na mesma reta
	CHECK(assistPush(&g, 8, &x, &y));
	CHECK(fabsf((x - 160) * dy - (y - 200) * dx) / l < 0.01f);
	assistStart(100, 100);
	x = 101; y = 130;
	CHECK(assistPush(&g, 8, &x, &y) && x == 100 && fabsf(y - 130) < 0.01f);   // vertical
}

// ----------------------------------------------------------- forma automatica

static float qx_[400], qy_[400];
static int   qn_;

static void qLine(float x0, float y0, float x1, float y1, float noise)
{
	for (int i = 0; i < 30 && qn_ < 400; i++) {
		float t = i / 29.0f;
		qx_[qn_] = x0 + (x1 - x0) * t + frand(-noise, noise);
		qy_[qn_] = y0 + (y1 - y0) * t + frand(-noise, noise);
		qn_++;
	}
}

static void qArc(float cx, float cy, float rx, float ry, float ang, float a0, float sweep, float noise)
{
	qn_ = 0;
	for (int i = 0; i < 120; i++) {
		float a = a0 + sweep * i / 119, u = rx * cosf(a), v = ry * sinf(a);
		qx_[qn_] = cx + u * cosf(ang) - v * sinf(ang) + frand(-noise, noise);
		qy_[qn_] = cy + u * sinf(ang) + v * cosf(ang) + frand(-noise, noise);
		qn_++;
	}
}

static void qPoly(const float *v, int n, float noise, float skip)
{
	qn_ = 0;
	for (int i = 0; i < n; i++) {
		int j = (i + 1) % n;
		float x0 = v[i * 2], y0 = v[i * 2 + 1], x1 = v[j * 2], y1 = v[j * 2 + 1];
		if (i == 0) { x0 += (x1 - x0) * skip; y0 += (y1 - y0) * skip; }
		qLine(x0, y0, x1, y1, noise);
		if (i == n - 1 && skip > 0)
			qLine(v[0], v[1], v[0] + (v[2] - v[0]) * skip, v[1] + (v[3] - v[1]) * skip, noise);
	}
}

static void testQuick(void)
{
	Quick q;
	int bad[8] = { 0 };
	for (int i = 0; i < 40; i++) {
		float noise = 0.8f;
		float cx = frand(80, 240), cy = frand(70, 170), r = frand(25, 70);

		qn_ = 0;
		float a = frand(0, 6.28f);
		qLine(cx - cosf(a) * r, cy - sinf(a) * r, cx + cosf(a) * r, cy + sinf(a) * r, noise);
		bad[0] += !(quickFind(qx_, qy_, qn_, &q) && q.kind == QS_LINE);

		qArc(cx, cy, r, r, 0, frand(0, 6.28f), 6.28f * frand(0.96f, 1.05f), noise);
		bad[1] += !(quickFind(qx_, qy_, qn_, &q) && q.kind == QS_ELLIPSE && q.rx == q.ry &&
		            fabsf(q.rx - r) < 2 && hypotf(q.cx - cx, q.cy - cy) < 2);

		float ang = frand(0.3f, 1.2f);
		qArc(cx, cy, r, r * 0.5f, ang, frand(0, 6.28f), 6.28f, noise);
		bool oval = quickFind(qx_, qy_, qn_, &q) && q.kind == QS_ELLIPSE;
		float big = fmaxf(q.rx, q.ry), small = fminf(q.rx, q.ry);
		bad[2] += !(oval && fabsf(big - r) < 3 && fabsf(small - r * 0.5f) < 3);

		float h = frand(22, 60), w = frand(22, 70);
		float rect[8] = { cx - w, cy - h, cx + w, cy - h, cx + w, cy + h, cx - w, cy + h };
		qPoly(rect, 4, noise, i % 2 ? 0.4f : 0);
		bad[3] += !(quickFind(qx_, qy_, qn_, &q) && q.kind == QS_QUAD &&
		            fabsf(q.x[0] - q.x[3]) < 0.01f && fabsf(q.y[0] - q.y[1]) < 0.01f);

		float tri[6] = { cx, cy - r, cx + r, cy + r * 0.7f, cx - r, cy + r * 0.7f };
		qPoly(tri, 3, noise, i % 2 ? 0.4f : 0);
		bad[4] += !(quickFind(qx_, qy_, qn_, &q) && q.kind == QS_TRI);

		qArc(cx, cy, r, r, 0, frand(0, 6.28f), frand(1.6f, 4.2f) * (i % 2 ? 1 : -1), noise);
		bad[5] += !(quickFind(qx_, qy_, qn_, &q) && q.kind == QS_ARC && fabsf(q.rx - r) < 6);

		qn_ = 0;
		qLine(cx - 60, cy - 30, cx - 20, cy + 30, noise);
		qLine(cx - 20, cy + 30, cx + 20, cy - 30, noise);
		qLine(cx + 20, cy - 30, cx + 60, cy + 30, noise);
		bad[6] += !(quickFind(qx_, qy_, qn_, &q) && q.kind == QS_POLY && !q.closed && q.n == 4);
	}
	for (int i = 0; i < 7; i++) {
		if (bad[i]) printf("forma %d errou %d de 40\n", i, bad[i]);
		CHECK(bad[i] == 0);
	}
	qx_[0] = qy_[0] = 10; qx_[1] = qy_[1] = 13;
	CHECK(!quickFind(qx_, qy_, 2, &q));
	CHECK(!quickFind(qx_, qy_, 1, &q));

	// ajuste: o fim da reta segue a caneta; R forca o circulo
	Path p;
	qn_ = 0;
	qLine(20, 20, 120, 20, 0);
	CHECK(quickFind(qx_, qy_, qn_, &q));
	CHECK(quickPath(&q, false, 120, 20, 20, 140, 6, 0, &p) && p.count == 2 && !p.closed);
	CHECK(abs(p.n[0].x - 20 * SUB) <= 1 && abs(p.n[1].x - 20 * SUB) <= 2 && abs(p.n[1].y - 140 * SUB) <= 2);
	pathFree(&p);
	qArc(100, 100, 60, 30, 0, 0, 6.2831853f, 0);
	CHECK(quickFind(qx_, qy_, qn_, &q) && q.kind == QS_ELLIPSE);
	CHECK(quickPath(&q, true, 160, 100, 160, 100, 6, 0, &p) && p.count == 4 && p.closed);
	float x0, y0, x1, y1;
	pathBBox(&p, &x0, &y0, &x1, &y1);
	CHECK(fabsf((x1 - x0) - (y1 - y0)) < 1 && fabsf((x1 - x0) - 90) < 3);
	pathFree(&p);
	CHECK(quickPath(&q, false, 160, 100, 220, 100, 6, 0, &p));     // o dobro
	pathBBox(&p, &x0, &y0, &x1, &y1);
	CHECK(fabsf((x1 - x0) - 240) < 3 && fabsf((y1 - y0) - 120) < 3);
	pathFree(&p);
}

// ------------------------------------------------ pintar com simetria e texto

static bool mirrored(const u32 *px, bool vert)
{
	for (int y = 0; y < doc.h; y++)
		for (int x = 0; x < doc.w; x++) {
			int mx = vert ? doc.w - 1 - x : x, my = vert ? y : doc.h - 1 - y;
			if (px[y * doc.w + x] != px[my * doc.w + mx]) return false;
		}
	return true;
}

static void testSymPaint(void)
{
	CHECK(docFresh(PW, PH, 1));
	guidesReset(&guides, PW, PH);
	for (int sym = SYM_VERT; sym <= SYM_HORZ; sym++) {
		memset(canvas, 0, (size_t)PW * PH * 4);
		guides.sym = sym;
		paintSymN = symBuild(&guides, paintSym);
		brushUse(&BRUSH_PLAIN);
		brushR = 5; opacity = 255; brushRGB = 0x3060C0; eraser = false;
		buildMask(brushR);
		strokeOpen(20, 15, 0);
		strokeMove(70, 40, 0);
		strokeMove(95, 80, 0);              // cruza o eixo
		strokeClose();
		CHECK(mirrored(canvas, sym == SYM_VERT));
		int painted = 0;
		for (int i = 0; i < PW * PH; i++) painted += (canvas[i] & 0xFF) != 0;
		CHECK(painted > 600);
	}
	// borrar com copias nao mistura a carga de um lado no outro
	Brush smudge = BRUSH_PLAIN;
	smudge.mix = 80;
	guides.sym = SYM_VERT;
	paintSymN = symBuild(&guides, paintSym);
	for (int y = 0; y < PH; y++)
		for (int x = 0; x < PW; x++)
			canvas[y * PW + x] = y < PH / 2 ? 0xFF0000FFu : 0x0000FFFFu;
	brushUse(&smudge);
	strokeOpen(20, 20, 0);
	strokeMove(20, 100, 0);
	strokeClose();
	CHECK(mirrored(canvas, true));

	// forma preenchida em raster com simetria radial
	memset(canvas, 0, (size_t)PW * PH * 4);
	guides.sym = SYM_RADIAL; guides.sectors = 4;
	paintSymN = symBuild(&guides, paintSym);
	Path p;
	CHECK(shapeBuild(&p, SH_RECT, 100, 20, 120, 40, 2, 0x112233));
	p.filled = true;
	bakePathWith(0, &p, NULL, &BRUSH_PLAIN);
	paintSymN = 1;
	Aff t[SYM_MAX];
	CHECK(symBuild(&guides, t) == 4);
	for (int k = 0; k < 4; k++) {
		float x, y;
		affPoint(&t[k], 110, 30, &x, &y);
		CHECK((canvas[(int)y * PW + (int)x] & 0xFF) == 255);
	}
	pathFree(&p);
	guidesReset(&guides, PW, PH);
}

static void testText(void)
{
	CHECK(docFresh(320, 240, 1));
	Font f = { 0 };
	CHECK(!fontLoad(&f, "romfs/fontes/LICENCA-DejaVu.txt"));
	CHECK(!fontLoad(&f, "romfs/fontes/nao-existe.ttf"));
	CHECK(fontLoad(&f, FONTE));
	static Path out[PATHS_MAX];
	TextSpec t = { .s = "o", .size = 100, .align = TA_CENTER, .leading = 100, .x = 160, .y = 160 };
	int n = textBuild(&f, &t, 0x102030, out, PATHS_MAX);
	CHECK(n == 2);                                  // o contorno e o furo
	CHECK(!(out[0].style & PS_JOINED) && (out[1].style & PS_JOINED));
	CHECK(runLen(out, n, 0) == 2 && runHead(out, 1) == 0);

	float x0, y0, x1, y1;
	pathBBox(&out[1], &x0, &y0, &x1, &y1);          // o de fora (a fonte poe o furo antes)
	CHECK(fabsf((x0 + x1) / 2 - 160) < 4 && y1 > 150 && y1 < 166);
	float mx = (x0 + x1) / 2, my = (y0 + y1) / 2;
	CHECK(!runInside(out, n, mx, my));              // o meio e furo
	CHECK(runInside(out, n, x0 + 4, my));
	CHECK(pathPick(out, n, x0 + 4, my, 2) == 0);

	bakeRunWith(0, out, n, NULL, &BRUSH_PLAIN);
	CHECK((canvas[(int)my * 320 + (int)mx] & 0xFF) == 0);
	CHECK((canvas[(int)my * 320 + (int)(x0 + 4)] & 0xFF) == 255);
	int soft = 0, full = 0, outside = 0;
	for (int y = 0; y < 240; y++)
		for (int x = 0; x < 320; x++) {
			int a = canvas[y * 320 + x] & 0xFF;
			if (!a) continue;
			if (a == 255) full++; else soft++;
			if (x < x0 - 1 || x > x1 + 1 || y < y0 - 1 || y > y1 + 1) outside++;
		}
	CHECK(soft > 50 && full > 500 && !outside);     // sem contorno a engordar
	while (n) pathFree(&out[--n]);

	// duas linhas, acentos (compostos), alinhamento e o limite de caminhos
	snprintf(t.s, sizeof t.s, "\xC3\x81" "gua\nboa");
	t.size = 40; t.align = TA_LEFT; t.x = 10; t.y = 60;
	n = textBuild(&f, &t, 0, out, PATHS_MAX);
	CHECK(n > 8);
	float top = 1e9f, bottom = -1e9f, left = 1e9f;
	for (int i = 0; i < n; i++) {
		pathBBox(&out[i], &x0, &y0, &x1, &y1);
		top = fminf(top, y0); bottom = fmaxf(bottom, y1); left = fminf(left, x0);
		CHECK(out[i].count >= 2 && out[i].count <= NODE_MAX);
	}
	CHECK(left >= 9 && left < 14 && top < 40 && bottom > 90);
	while (n) pathFree(&out[--n]);
	CHECK(textBuild(&f, &t, 0, out, 3) == -1);
	snprintf(t.s, sizeof t.s, "   ");
	CHECK(textBuild(&f, &t, 0, out, PATHS_MAX) == 0);

	const char *s = "a\xC3\xA7\xE2\x82\xAC";
	CHECK(utf8Next(&s) == 'a' && utf8Next(&s) == 0xE7 && utf8Next(&s) == 0x20AC && !*s);
	fontFree(&f);
}

// ------------------------------------------------- caminhos com copias

static void testMirrorSet(void)
{
	CHECK(docFresh(320, 240, 1));
	Layer *L = &layer[0];
	CHECK(layerSetKind(L, LK_VECTOR));
	guidesReset(&guides, 320, 240);
	for (int sym = SYM_VERT; sym <= SYM_RADIAL; sym++) {
		guides.sym = sym; guides.sectors = 5;
		Aff t[SYM_MAX];
		int n = symBuild(&guides, t), at = L->paths;
		float xs[5] = { 40, 60, 90, 100, 70 }, ys[5] = { 30, 60, 55, 90, 100 };
		Path p;
		CHECK(pathFit(&p, xs, ys, 5, 1.0f, 4, 0));
		CHECK(addMirrored(L, &p, t, n, sym, true) == n && L->paths == at + n);
		CHECK(L->path[at].group && L->path[at + n - 1].group == L->path[at].group);

		Mirror m;
		CHECK(mirrorFind(L, at + n - 1, &m) && m.head == at && m.n == n);
		// mexe num no de uma copia: os outros acompanham
		int src = at + 1;
		L->path[src].n[2].x += 7 * SUB;
		L->path[src].n[2].oy -= 3 * SUB;
		mirrorSync(L, &m, src);
		Mirror again;
		CHECK(mirrorFind(L, at, &again));
		// no apagado numa copia: todas perdem
		CHECK(pathDelete(&L->path[at], 1));
		mirrorSync(L, &again, at);
		CHECK(L->path[at + n - 1].count == L->path[at].count && mirrorFind(L, at, &m));
		// o grupo inteiro andando continua ao vivo
		for (int k = 0; k < n; k++) pathTranslate(&L->path[at + k], 13, -5);
		CHECK(mirrorFind(L, at, &m));
		// girado, o espelho de eixo deixa de ser; o radial nao
		for (int k = 0; k < n; k++) pathTransformAbout(&L->path[at + k], 100, 100, 0.5f, 1.0f);
		CHECK(mirrorFind(L, at, &m) == (sym == SYM_RADIAL));
	}
	CHECK(groupFree(L) == 5);

	// sem ao vivo, e copias que nao cabem
	Aff t[SYM_MAX];
	guides.sym = SYM_VERT;
	symBuild(&guides, t);
	Path p;
	CHECK(shapeBuild(&p, SH_RECT, 10, 10, 30, 30, 2, 0));
	CHECK(addMirrored(L, &p, t, 2, SYM_VERT, false) == 2 && !L->path[L->paths - 1].mirror);
	while (L->paths < PATHS_MAX - 1) {
		CHECK(shapeBuild(&p, SH_LINE, 1, 1, 9, 9, 2, 0));
		addMirrored(L, &p, t, 1, SYM_OFF, false);
	}
	CHECK(shapeBuild(&p, SH_RECT, 10, 10, 30, 30, 2, 0));
	CHECK(addMirrored(L, &p, t, 2, SYM_VERT, true) == 1 && L->paths == PATHS_MAX);
	CHECK(shapeBuild(&p, SH_RECT, 10, 10, 30, 30, 2, 0));
	CHECK(addMirrored(L, &p, t, 1, SYM_OFF, false) == 0);
	guidesReset(&guides, 320, 240);
}

static void testBuildFile(void)
{
	CHECK(docFresh(320, 240, 2));
	Layer *L = &layer[0];
	CHECK(layerSetKind(L, LK_VECTOR));
	guidesReset(&guides, 320, 240);

	// sem nada novo, nenhum bloco a mais
	Path p;
	CHECK(shapeBuild(&p, SH_RECT, 10, 10, 30, 30, 2, 0));
	addMirrored(L, &p, NULL, 1, SYM_OFF, false);
	size_t plain;
	u8 *raw = docSerialize(0, &plain);
	free(raw);

	guides.sym = SYM_QUAD;
	Aff t[SYM_MAX];
	CHECK(symBuild(&guides, t) == 4);
	CHECK(shapeBuild(&p, SH_ELLIPSE, 40, 40, 70, 90, 3, 0x445566));
	CHECK(addMirrored(L, &p, t, 4, SYM_QUAD, true) == 4);
	L->path[1].style = PS_NONZERO | PS_NOLINE;
	L->path[2].style = PS_JOINED | PS_NONZERO | PS_NOLINE;
	guides.grid = GRID_ISO; guides.spacing = 24; guides.snap = 1;
	guidesSetPersp(&guides, 3, 320, 240);
	guides.cx = 100.25f;
	Guides was = guides;
	u32 before = docHash();

	size_t len;
	raw = docSerialize(0, &len);
	CHECK(raw && len > plain);
	ProjHdr hd = { 2, 320, 240, 2, 0 };
	CHECK(docFresh(320, 240, 3));
	guidesReset(&guides, 320, 240);
	CHECK(docParse(raw, len, &hd) && docHash() == before);
	CHECK(!memcmp(&guides, &was, sizeof guides));
	free(raw);

	// guia fora de faixa nao impede abrir
	raw = docSerialize(0, &len);
	u8 *guid = raw + 8 + 6;
	CHECK(!memcmp(guid, "GUID", 4));
	memset(guid + 8 + 1, 0xFF, 9);
	CHECK(docParse(raw, len, &hd) && guides.sym == SYM_OFF && guides.spacing == 16 && guides.persp == 0);
	free(raw);
	guidesReset(&guides, 320, 240);
}

static void testConstrucao(void)
{
	testGuides();
	testQuick();
	testSymPaint();
	testText();
	testMirrorSet();
	testBuildFile();
}
