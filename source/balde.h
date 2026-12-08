// A ferramenta Balde: tocar preenche, arrastar para os lados ajusta o limite ao
// vivo, e a barra de baixo escolhe a referencia, o fechar de frestas e o quanto
// expandir. A conta esta em preencher.h.
//
// Incluido por main.c depois de menu.h.

#pragma once

enum { KB_REF, KB_GAP, KB_GROW, KB_TOL, KB_CLOSE, KB_N };

static int  bkTol = 12, bkGap, bkGrow = 1;    // limite de 0 a 100; px
static bool bkAll;                            // le a imagem inteira

static int  bkPen;          // 0 fora, 1 primeira amostra descartada, 2 preenchendo
static int  bkX, bkY, bkFrom, bkTol0;
static bool bkSlid;         // ja virou arraste
static u32 *bkRef;          // a imagem inteira de antes, se for a referencia
static u8  *bkRegion;

static void bucketCancel(void)
{
	free(bkRef); free(bkRegion);
	bkRef = NULL; bkRegion = NULL;
	bkPen = 0;
}

static void bucketLeave(void)
{
	bucketCancel();
	bucketMode = false;
}

static void bucketEnter(void)
{
	buildLeave();
	closeWindows();
	leaveMove();
	areaLeave();
	dropper = false;
	eraser = false;
	bucketMode = true;
}

// strokeBase guarda a camada de antes: cada ajuste do limite parte dela.
static void bucketApply(void)
{
	if (fillRegion(bkRegion, bkRef ? bkRef : strokeBase, bkX, bkY, bkTol * 255 / 100, bkGap, bkGrow))
		fillPaint(strokeBase, bkRegion, brushRGB, opacity);
	else
		lockWarn(OP_MEMORY);
}

static void bucketStart(int x, int y)
{
	if (x < 0 || y < 0 || x >= CANVAS_W || y >= CANVAS_H) return;
	const char *err = maskEdit ? "O balde n\xC3\xA3o pinta na m\xC3\xA1scara" : areaTarget(false);
	if (err) { lockWarn(err); return; }
	size_t n = (size_t)CANVAS_W * CANVAS_H;
	bkRegion = (u8 *)malloc(n);
	bkRef = bkAll ? (u32 *)malloc(n * 4) : NULL;
	if (!bkRegion || (bkAll && !bkRef)) { bucketCancel(); lockWarn(OP_MEMORY); return; }
	undoPush();
	memcpy(strokeBase, canvas, n * 4);
	if (bkRef) composeRect(bkRef, NULL, true, 0, doc.n, 0, 0, CANVAS_W, CANVAS_H);
	bkX = x; bkY = y;
	busyBegin();
	bucketApply();
	bkPen = 2;
	bkSlid = false;
}

static void bucketBar(int b)
{
	switch (b) {
	case KB_REF:   bkAll = !bkAll; break;
	case KB_GAP:   bkGap = (bkGap + 1) % (GAP_MAX + 1); break;
	case KB_GROW:  bkGrow = (bkGrow + 1) % (GROW_MAX + 1); break;
	case KB_TOL:   bkTol = bkTol >= 100 ? 0 : (bkTol / 10 + 1) * 10; break;
	case KB_CLOSE: bucketLeave(); break;
	}
}

static void bucketInput(u32 kDown, u32 kHeld)
{
	if (!(kHeld & KEY_TOUCH)) { bucketCancel(); return; }
	touchPosition t;
	hidTouchRead(&t);
	if (kDown & KEY_TOUCH) {
		bucketCancel();
		if (t.py >= SB_Y) { bucketBar(t.px / (SCR_W / KB_N)); swallow = true; return; }
		bkPen = 1;
		return;
	}
	if (bkPen == 1) {
		bkFrom = t.px;
		bkTol0 = bkTol;
		bucketStart((int)floorf(vx + t.px / vz), (int)floorf(vy + t.py / vz));
		if (bkPen != 2) { bucketCancel(); swallow = true; }
		return;
	}
	if (bkPen != 2) return;
	int dx = t.px - bkFrom;
	if (!bkSlid && abs(dx) < 8) return;           // um toque nao mexe no limite
	bkSlid = true;
	int v = bkTol0 + dx / 2;
	v = v < 0 ? 0 : v > 100 ? 100 : v;
	if (v == bkTol) return;
	bkTol = v;
	bucketApply();
}

static void bucketDraw(C2D_TextBuf buf)
{
	if (menuOpen) return;
	char s[24];
	if (bkPen == 2) {                              // arrastando: so o limite
		snprintf(s, sizeof s, "limite %d%%", bkTol);
		uiRound(112, 6, 96, 20, 6, UI_SURF, 0.955f);
		menuLabel(buf, s, 124, 9, UI_TEXT);
		return;
	}
	static const u8 icon[KB_N] = { IC_LAYERS, IC_UNGROUP, IC_PLUS, IC_WIDTH, IC_BACK };
	float w = (float)SCR_W / KB_N;
	C2D_DrawRectSolid(0, SB_Y, 0.96f, SCR_W, SCR_H - SB_Y, UI_SURF);
	for (int i = 0; i < KB_N; i++) {
		if (i == KB_REF)       snprintf(s, sizeof s, "%s", bkAll ? "L\xC3\xAA tudo" : "L\xC3\xAA camada");
		else if (i == KB_GAP)  snprintf(s, sizeof s, "Frestas %d", bkGap);
		else if (i == KB_GROW) snprintf(s, sizeof s, "Expandir %d", bkGrow);
		else if (i == KB_TOL)  snprintf(s, sizeof s, "Limite %d%%", bkTol);
		else                   snprintf(s, sizeof s, "Fechar");
		C2D_Text t;
		float tw = uiTextW(buf, &t, s, 0.38f);
		uiIcon(icon[i], i * w + w / 2 - 7, SB_Y + 4, UI_TEXT, 0.97f);
		uiText(&t, i * w + (w - tw) / 2, SB_Y + 21, 0.97f, 0.38f, UI_TEXT);
	}
}
