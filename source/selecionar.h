// A ferramenta Selecao: a barra de baixo, os gestos de cada formato, a folha de
// acoes e o contorno tracejado, que aparece enquanto houver selecao, com
// qualquer ferramenta. A mascara e as operacoes estao em area.h.
//
// Incluido por main.c depois de menu.h.

#pragma once

enum { AT_RECT, AT_ELLIPSE, AT_LASSO, AT_POLY, AT_WAND };
enum { AB_RECT, AB_ELLIPSE, AB_LASSO, AB_POLY, AB_WAND, AB_MODE, AB_ACTIONS, AB_CLOSE, AB_N };

#define LASSO_MAX 512
#define ANT_MAX   4096

static int  areaTool = AT_RECT, areaComb = AC_NEW;
static int  wandTol = 12;                       // 0 a 100
static bool wandContig = true, wandAll = false;
static bool areaSheet;                          // a folha de acoes aberta
static int  areaStep = 4;                       // px de Suavizar e Expandir/Contrair

static int   areaPen;      // 0 fora, 1 primeira amostra descartada, 2 arrastando
static bool  areaDragging, wandSliding;
static float agx0, agy0, agx1, agy1;            // o arraste de retangulo e elipse
static float lassoX[LASSO_MAX], lassoY[LASSO_MAX];
static int   lassoN;                            // pontos do laco ou do poligono

static AntSeg antSeg[ANT_MAX];
static int    antN, antFrame;
static u32    antSeen = ~0u;

static void areaCancelGesture(void)
{
	areaDragging = wandSliding = false;
	areaPen = lassoN = 0;
}

static void areaEnter(void)
{
	buildLeave();
	closeWindows();
	leaveMove();
	bucketLeave();
	dropper = false;
	areaMode = true;
	areaSheet = false;
	areaCancelGesture();
}

static void areaLeave(void)
{
	areaMode = areaSheet = false;
	areaCancelGesture();
}

static void areaSay(const char *err)
{
	if (err) lockWarn(err);
}

// Aplica o formato recem-desenhado. A mascara dele e um buffer a parte:
// areaCombine ja usa o areaWork.
static void areaApplyShape(int shape)
{
	u8 *m = (u8 *)malloc((size_t)CANVAS_W * CANVAS_H);
	if (!m) { lockWarn(OP_MEMORY); return; }
	if (shape == AT_RECT)         shapeRect(m, agx0, agy0, agx1, agy1);
	else if (shape == AT_ELLIPSE) shapeEllipse(m, agx0, agy0, agx1, agy1);
	else                          shapePolygon(m, lassoX, lassoY, lassoN);
	areaSay(areaCombine(m, areaComb));
	free(m);
}

static void areaWand(int x, int y)
{
	if (x < 0 || y < 0 || x >= CANVAS_W || y >= CANVAS_H) return;
	size_t n = (size_t)CANVAS_W * CANVAS_H;
	u8  *m = (u8 *)malloc(n);
	u32 *stack = (u32 *)malloc(n * 4);
	u32 *img = wandAll ? (u32 *)malloc(n * 4) : NULL;
	if (!m || !stack || (wandAll && !img)) {
		lockWarn(OP_MEMORY);
	} else {
		if (img) composeRect(img, NULL, true, 0, doc.n, 0, 0, CANVAS_W, CANVAS_H);
		areaFlood(m, img ? img : layer[active].px, x, y, wandTol * 255 / 100, wandContig, stack);
		areaSay(areaCombine(m, areaComb));
	}
	free(m); free(stack); free(img);
}

static void polyClose(void)
{
	if (lassoN >= 3) areaApplyShape(AT_POLY);
	lassoN = 0;
}

// ------------------------------------------------------------------ folha

enum {
	AA_INVERT, AA_CLEAR, AA_FILL, AA_DROP,
	AA_COPY, AA_CUT, AA_FEATHER, AA_GROW,
	AA_SHRINK, AA_STEP, AA_ALL, AA_BACK,
	AA_XFORM, AA_DISTORT, AA_WARP, AA_LIQUIFY,
	AA_N
};

#define AS_Y 40          // a folha: 4 x 4 botoes
#define AS_W 78
#define AS_H 46

static void areaAction(int a)
{
	switch (a) {
	case AA_INVERT:  areaSay(areaInvert()); break;
	case AA_CLEAR:   areaSay(areaClearPixels()); break;
	case AA_FILL:    areaSay(areaFillPixels(brushRGB, opacity)); break;
	case AA_DROP:    areaSay(areaDrop()); break;
	case AA_COPY:
	case AA_CUT:     busyDraw(); areaSay(areaCopy(a == AA_CUT)); break;
	case AA_FEATHER: busyDraw(); areaSay(areaFeather(areaStep)); break;
	case AA_GROW:
	case AA_SHRINK:  busyDraw(); areaSay(areaGrow(a == AA_GROW ? areaStep : -areaStep)); break;
	case AA_STEP:    areaStep = areaStep >= 16 ? 1 : areaStep * 2; return;   // folha fica
	case AA_ALL: {
		u8 *m = (u8 *)malloc((size_t)CANVAS_W * CANVAS_H);
		if (!m) break;
		shapeRect(m, 0, 0, CANVAS_W, CANVAS_H);
		areaSay(areaCombine(m, AC_NEW));
		free(m);
		break;
	}
	case AA_XFORM:   xformEnter(XM_FREE); break;
	case AA_DISTORT: xformEnter(XM_DISTORT); break;
	case AA_WARP:    xformEnter(XM_WARP); break;
	case AA_LIQUIFY: liquifyEnter(); break;
	default: break;
	}
	areaSheet = false;
}

static void areaSheetInput(int x, int y)
{
	if (y < AS_Y) { areaSheet = false; return; }
	int col = (x - 2) / (AS_W + 1), row = (y - AS_Y) / (AS_H + 2);
	if (col < 0 || col > 3 || row > 3) return;
	areaAction(row * 4 + col);
}

static void areaSheetDraw(C2D_TextBuf buf)
{
	static const char *name[AA_N] = {
		"Inverter", "Apagar", "Preencher", "Desmarcar",
		"Copiar", "Recortar", "Suavizar", "Expandir",
		"Contrair", NULL, "Tudo", "Voltar",
		"Transformar", "Distorcer", "Deformar", "Liquify",
	};
	static const u8 icon[AA_N] = {
		IC_LOOP, IC_TRASH, IC_FILL, IC_UNGROUP,
		IC_COPY, IC_GRAB, IC_CURVE, IC_PLUS,
		IC_GROUP, IC_WIDTH, IC_RECT, IC_BACK,
		IC_ROTATE, IC_NODES, IC_SHAPES, IC_PAN,
	};
	C2D_DrawRectSolid(0, 0, 0.945f, SCR_W, SCR_H, UI_SCRIM);
	uiRound(0, AS_Y - 6, SCR_W, SCR_H - AS_Y + 6, 8, UI_SURF, 0.955f);
	char step[12];
	snprintf(step, sizeof step, "Passo %d px", areaStep);
	for (int i = 0; i < AA_N; i++) {
		bool needs = i == AA_INVERT || i == AA_DROP || i == AA_FEATHER ||
		             i == AA_GROW || i == AA_SHRINK;
		menuButton(buf, 2 + i % 4 * (AS_W + 1), AS_Y + i / 4 * (AS_H + 2), AS_W, AS_H,
		           icon[i], i == AA_STEP ? step : name[i], false, needs && !areaOn);
	}
}

// ------------------------------------------------------------------ barra

static void areaBarPress(int b)
{
	if (b <= AB_WAND) {
		areaTool = b;
		areaCancelGesture();
	} else if (b == AB_MODE) {
		areaComb = (areaComb + 1) % AC_N;
	} else if (b == AB_ACTIONS) {
		areaSheet = true;
		areaCancelGesture();
	} else {
		areaLeave();
	}
}

// A linha acima da barra, so na varinha e no poligono em andamento.
static bool areaRowShown(void)
{
	return areaTool == AT_WAND || (areaTool == AT_POLY && lassoN);
}

static void wandSlide(int x)
{
	int v = (x - 54) * 100 / 90;
	wandTol = v < 0 ? 0 : v > 100 ? 100 : v;
}

static void areaRowPress(int x)
{
	if (areaTool == AT_POLY) {
		if (x < 107)      polyClose();
		else if (x < 214) lassoN--;
		else              lassoN = 0;
		return;
	}
	if (x < 160)      { wandSliding = true; wandSlide(x); }
	else if (x < 240) wandContig = !wandContig;
	else              wandAll = !wandAll;
}

// A entrada de um quadro. A primeira amostra do toque e descartada nos gestos,
// como no pincel.
static void areaInput(u32 kDown, u32 kHeld)
{
	touchPosition t = { 0, 0 };
	if (kHeld & KEY_TOUCH) hidTouchRead(&t);

	if (!(kHeld & KEY_TOUCH)) {
		wandSliding = false;
		if (areaPen == 2 && areaDragging) {
			areaDragging = false;
			if (areaTool <= AT_ELLIPSE) {
				if (fabsf(agx1 - agx0) >= 2 && fabsf(agy1 - agy0) >= 2) areaApplyShape(areaTool);
				else if (areaComb == AC_NEW) areaSay(areaDrop());      // um toque desmarca
			} else if (areaTool == AT_LASSO) {
				if (lassoN >= 3) areaApplyShape(AT_LASSO);
				else if (areaComb == AC_NEW) areaSay(areaDrop());
				lassoN = 0;
			}
		}
		areaPen = 0;
		return;
	}
	if (kDown & KEY_TOUCH) {
		areaPen = 0;
		if (areaSheet) { areaSheetInput(t.px, t.py); swallow = true; return; }
		if (t.py >= SB_Y) { areaBarPress(t.px / (SCR_W / AB_N)); swallow = true; return; }
		if (t.py >= AR_ROW_Y && areaRowShown()) {
			areaRowPress(t.px);
			if (!wandSliding) swallow = true;
			return;
		}
		areaPen = 1;
		return;
	}
	if (wandSliding) { wandSlide(t.px); return; }
	if (!areaPen) return;

	float x = vx + t.px / vz, y = vy + t.py / vz;
	if (areaTool == AT_WAND) {
		areaWand((int)floorf(x), (int)floorf(y));
		swallow = true;
		areaPen = 0;
	} else if (areaTool == AT_POLY) {
		// perto do primeiro vertice, fecha
		float dx = (x - lassoX[0]) * vz, dy = (y - lassoY[0]) * vz;
		if (lassoN >= 3 && dx * dx + dy * dy < 100) polyClose();
		else if (lassoN < LASSO_MAX) { lassoX[lassoN] = x; lassoY[lassoN++] = y; }
		swallow = true;
		areaPen = 0;
	} else if (areaPen == 1) {
		areaPen = 2;
		areaDragging = true;
		agx0 = agx1 = x; agy0 = agy1 = y;
		lassoN = 0;
		if (areaTool == AT_LASSO) { lassoX[0] = x; lassoY[0] = y; lassoN = 1; }
	} else if (areaTool == AT_LASSO) {
		float dx = x - lassoX[lassoN - 1], dy = y - lassoY[lassoN - 1];
		if (dx * dx + dy * dy >= 4 && lassoN < LASSO_MAX) { lassoX[lassoN] = x; lassoY[lassoN++] = y; }
	} else {
		agx1 = x; agy1 = y;
		if (kHeld & KEY_R)
			shapeLock(areaTool == AT_RECT ? SH_RECT : SH_ELLIPSE, agx0, agy0, &agx1, &agy1);
	}
}

// ------------------------------------------------------------------ desenho

// Um segmento do contorno em tracos que andam: preto por baixo, branco por cima.
static void antLine(float x0, float y0, float x1, float y1, float phase, float z)
{
	float dx = x1 - x0, dy = y1 - y0;
	float len = sqrtf(dx * dx + dy * dy);
	if (len < 0.01f) return;
	C2D_DrawLine(x0, y0, UI_INK, x1, y1, UI_INK, 1.0f, z);
	for (float s = phase - 8; s < len; s += 8) {
		float a = s < 0 ? 0 : s, b = s + 4 > len ? len : s + 4;
		if (b <= a) continue;
		C2D_DrawLine(x0 + dx * a / len, y0 + dy * a / len, UI_WHITE,
		             x0 + dx * b / len, y0 + dy * b / len, UI_WHITE, 1.0f, z + 0.002f);
	}
}

// O contorno da selecao, na vista (ox, oy, s). `budget` limita os desenhos:
// uma selecao toda picotada nao pode estourar a fila da GPU.
static void antsDraw(float ox, float oy, float s, float w, float h, float z)
{
	if (!areaOn) return;
	if (antSeen != areaSerial) {
		antN = areaAnts(antSeg, ANT_MAX);
		antSeen = areaSerial;
	}
	float phase = (float)(antFrame % 32) / 4;
	int budget = 3000;
	for (int i = 0; i < antN && budget > 0; i++) {
		const AntSeg *g = &antSeg[i];
		float x0 = ox + g->x0 * s, y0 = oy + g->y0 * s;
		float x1 = ox + g->x1 * s, y1 = oy + g->y1 * s;
		if (x1 < 0 || y1 < 0 || x0 > w || y0 > h) continue;
		float len = (x1 - x0) + (y1 - y0);
		if (len < 6) {                     // curto: uma cor, escolhida pela posicao
			// xadrez de 4 px que anda: numa diagonal as cores tambem se alternam
			u32 c = (((int)(x0 + 4096 - phase) >> 2) + ((int)(y0 + 4096) >> 2)) & 1 ? UI_MUTED : UI_INK;     // cinza: aparece no papel
			// retangulo de 1 px: uma linha desse tamanho some na rasterizacao
			C2D_DrawRectSolid(x0 < w - 1 ? x0 : w - 1, y0 < h - 1 ? y0 : h - 1, z,
			                  x1 > x0 ? x1 - x0 : 1, y1 > y0 ? y1 - y0 : 1, c);
			budget--;
		} else {
			// so a parte visivel
			if (x0 < -8) x0 += floorf((-8 - x0) / 8) * 8;
			if (y0 < -8) y0 += floorf((-8 - y0) / 8) * 8;
			if (x1 > w + 8) x1 = w + 8;
			if (y1 > h + 8) y1 = h + 8;
			antLine(x0, y0, x1, y1, phase, z);
			budget -= 2 + (int)(len / 8);
		}
	}
}

static void areaBarDraw(C2D_TextBuf buf)
{
	static const char *name[AB_N] = { "Ret.", "Elipse", "La\xC3\xA7o", "Pontos", "Varinha",
	                                  NULL, "A\xC3\xA7\xC3\xB5" "es", "Fechar" };
	static const char *comb[AC_N] = { "Nova", "Somar", "Tirar", "Cruzar" };
	static const u8 icon[AB_N] = { IC_RECT, IC_ELLIPSE, IC_LOOP, IC_NODES, IC_DROPPER,
	                               IC_GROUP, IC_MENU, IC_BACK };
	float w = (float)SCR_W / AB_N;
	C2D_DrawRectSolid(0, SB_Y, 0.96f, SCR_W, SCR_H - SB_Y, UI_SURF);
	for (int i = 0; i < AB_N; i++) {
		bool on = i == areaTool;
		u32 fg = on ? UI_BG : UI_TEXT;
		if (on) uiRound(i * w + 1, SB_Y + 2, w - 2, SCR_H - SB_Y - 4, 5, UI_TEXT, 0.965f);
		C2D_Text t;
		float tw = uiTextW(buf, &t, i == AB_MODE ? comb[areaComb] : name[i], 0.38f);
		uiIcon(icon[i], i * w + w / 2 - 7, SB_Y + 4, fg, 0.97f);
		uiText(&t, i * w + (w - tw) / 2, SB_Y + 21, 0.97f, 0.38f, fg);
	}
	if (!areaRowShown()) return;
	C2D_DrawRectSolid(0, AR_ROW_Y, 0.96f, SCR_W, SB_Y - AR_ROW_Y, UI_SURF);
	float y = AR_ROW_Y + 3;
	if (areaTool == AT_POLY) {
		menuButton(buf, 4,   y, 102, 22, IC_CHECK, "Fechar", false, lassoN < 3);
		menuButton(buf, 109, y, 102, 22, IC_UNDO,  "Tirar ponto", false, false);
		menuButton(buf, 214, y, 102, 22, IC_TRASH, "Cancelar", false, false);
		return;
	}
	menuLabel(buf, "Limite", 6, y + 4, UI_MUTED);
	C2D_DrawRectSolid(54, y + 9, 0.965f, 90, 4, UI_TRACK);
	C2D_DrawRectSolid(54, y + 9, 0.966f, 90 * wandTol / 100.0f, 4, UI_MUTED);
	C2D_DrawCircleSolid(54 + 90 * wandTol / 100.0f, y + 11, 0.97f, 6, UI_TEXT);
	char s[8];
	snprintf(s, sizeof s, "%d%%", wandTol);
	menuLabel(buf, s, 150, y + 4, UI_TEXT);
	menuButton(buf, 184, y, 66, 22, IC_NONE, wandContig ? "Cont\xC3\xADguo" : "Global", false, false);
	menuButton(buf, 253, y, 64, 22, IC_NONE, wandAll ? "Tudo" : "Camada", false, false);
}

// Tudo o que vai sobre o canvas da tela de baixo por causa da selecao.
static void areaDraw(C2D_TextBuf buf)
{
	antsDraw(-vx * vz, -vy * vz, vz, SCR_W, SCR_H, 0.86f);
	if (!areaMode || menuOpen) return;

	if (areaDragging && areaTool == AT_RECT) {
		float x0 = (fminf(agx0, agx1) - vx) * vz, y0 = (fminf(agy0, agy1) - vy) * vz;
		float x1 = (fmaxf(agx0, agx1) - vx) * vz, y1 = (fmaxf(agy0, agy1) - vy) * vz;
		antLine(x0, y0, x1, y0, 0, 0.88f); antLine(x1, y0, x1, y1, 0, 0.88f);
		antLine(x0, y1, x1, y1, 0, 0.88f); antLine(x0, y0, x0, y1, 0, 0.88f);
	} else if (areaDragging && areaTool == AT_ELLIPSE) {
		float cx = ((agx0 + agx1) / 2 - vx) * vz, cy = ((agy0 + agy1) / 2 - vy) * vz;
		float rx = fabsf(agx1 - agx0) / 2 * vz, ry = fabsf(agy1 - agy0) / 2 * vz;
		float ax = cx + rx, ay = cy;
		for (int i = 1; i <= 48; i++) {
			float a = i * 6.2831853f / 48, bx = cx + rx * cosf(a), by = cy + ry * sinf(a);
			antLine(ax, ay, bx, by, 0, 0.88f);
			ax = bx; ay = by;
		}
	}
	for (int i = 0; i + 1 < lassoN; i++)
		antLine((lassoX[i] - vx) * vz, (lassoY[i] - vy) * vz,
		        (lassoX[i + 1] - vx) * vz, (lassoY[i + 1] - vy) * vz, 0, 0.88f);
	if (areaTool == AT_POLY && lassoN) {
		float x = (lassoX[0] - vx) * vz, y = (lassoY[0] - vy) * vz;
		C2D_DrawCircleSolid(x, y, 0.89f, 5, UI_ACCENT);
		C2D_DrawCircleSolid(x, y, 0.895f, 2.5f, UI_WHITE);
	}
	if (areaSheet) areaSheetDraw(buf);
	else if (!areaDragging) areaBarDraw(buf);   // arrastando, a barra sai da frente
}
