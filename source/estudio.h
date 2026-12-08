// A lista de pinceis e o estudio, na tela de baixo; no estudio a de cima mostra
// a ponta, o grao e um traco de referencia. O motor esta em tinta.h e os
// arquivos em pinceis.h.
//
// Incluido por main.c depois de menu.h.

#pragma once

#define UT_W     512         // a textura das previas: amostras OU o estudio
#define UT_H     256
#define CELL_W   160         // uma amostra da lista
#define CELL_H   28
#define PAD_W    320         // a area de teste do estudio
#define PAD_H    120
#define REF_W    384         // o traco de referencia
#define REF_H    64
#define LIST_ROWS 6
#define ROW_Y     32
#define ROW_H     34

enum { UH_NONE, UH_SAMPLES, UH_STUDIO };

static C3D_Tex uiTex;
static u32    *uiPx;                 // linear: de onde a textura e enviada
static int     uiHolds;              // o que a textura tem agora
static bool    uiDirty;              // uiPx mudou e precisa subir

static int  listTop;
static bool listAsk;                 // esperando confirmar o apagar

static u32 *padPx, *padBase;
static u8  *padCov;
static Brush padBrush;               // copia sem amostrar o desenho
static int  padPen;                  // 0 fora, 1 primeira amostra, 2 desenhando
static int  stTab, stSlide = -1;
static bool refStale;

static char tipNames[10][TEX_NAME], grainNames[10][TEX_NAME];
static int  tipCount, grainCount;

static bool uiTexGet(void)
{
	if (uiPx) return true;
	u32 *px = (u32 *)linearAlloc(UT_W * UT_H * 4);
	if (!px) return false;
	if (!C3D_TexInit(&uiTex, UT_W, UT_H, GPU_RGBA8)) { linearFree(px); return false; }
	C3D_TexSetFilter(&uiTex, GPU_LINEAR, GPU_LINEAR);
	memset(px, 0, UT_W * UT_H * 4);
	uiPx = px;
	return true;
}

static void uiPut(const u32 *src, int x, int y, int w, int h)
{
	for (int j = 0; j < h; j++) memcpy(uiPx + (size_t)(y + j) * UT_W + x, src + (size_t)j * w, (size_t)w * 4);
	uiDirty = true;
}

// Um pedaco da textura na tela.
static void uiBlit(int x, int y, int w, int h, float sx, float sy, float s, float z)
{
	static Tex3DS_SubTexture sub[48];          // vive ate o fim do quadro
	static int next;
	next = (next + 1) % 48;
	sub[next] = (Tex3DS_SubTexture){ w, h, (float)x / UT_W, 1.0f - (float)y / UT_H,
	                                 (float)(x + w) / UT_W, 1.0f - (float)(y + h) / UT_H };
	C2D_Image img = { &uiTex, &sub[next] };
	C2D_DrawImageAt(img, sx, sy, z, NULL, s, s);
}

// Todas as amostras, uma vez: ficam na textura ate o estudio precisar dela.
static void samplesBuild(void)
{
	size_t n = CELL_W * CELL_H;
	u32 *px = (u32 *)malloc(n * 4), *base = (u32 *)malloc(n * 4);
	u8  *cov = (u8 *)malloc(n);
	if (px && base && cov) {
		for (int i = 0; i < libN; i++) {
			brushSample(&lib[i].b, px, base, cov, CELL_W, CELL_H, 6, 0x222222, false);
			uiPut(px, i % 3 * CELL_W, i / 3 * CELL_H, CELL_W, CELL_H);
		}
		uiHolds = UH_SAMPLES;
	}
	free(px); free(base); free(cov);
}

// A ponta em preto sobre branco, num quadrado de 64.
static void tipShow(const Brush *b)
{
	static u32 px[64 * 64], base[64 * 64];
	static u8  cov[64 * 64];
	PaintSave save;
	paintSwap(&save, px, base, cov, 64, 64);
	Brush c = *b;
	c.grain[0] = 0; c.scatter = 0; c.hueJitter = c.valJitter = 0; c.mix = 0; c.rot = BR_FIXED;
	brushUse(&c);
	for (int i = 0; i < 64 * 64; i++) px[i] = 0xFFFFFFFFu;
	brushRGB = 0; opacity = 255; eraser = false; stroking = false;
	maskSelect(22, c.angle);
	stamp(32, 32);
	paintRestore(&save);
	uiPut(px, 384, 0, 64, 64);

	const BrushTex *g = brushTex(b->grain);
	for (int y = 0; y < 64; y++)
		for (int x = 0; x < 64; x++) {
			u32 v = g ? 255 - b->grainDepth * (255 - g->px[(y % g->h) * g->w + x % g->w]) / 100 : 255;
			px[y * 64 + x] = (v << 24) | (v << 16) | (v << 8) | 0xFF;
		}
	uiPut(px, 448, 0, 64, 64);
}

static void refShow(const Brush *b)
{
	size_t n = REF_W * REF_H;
	u32 *px = (u32 *)malloc(n * 4), *base = (u32 *)malloc(n * 4);
	u8  *cov = (u8 *)malloc(n);
	if (px && base && cov) {
		brushSample(b, px, base, cov, REF_W, REF_H, brushR > 18 ? 18 : brushR,
		            brushRGB, eraser);
		uiPut(px, 0, 128, REF_W, REF_H);
	}
	free(px); free(base); free(cov);
}

static void padClear(void)
{
	sampleBack(&toolBrush[eraser], padPx, PAD_W, PAD_H, eraser);
	uiPut(padPx, 0, 0, PAD_W, PAD_H);
}

// ------------------------------------------------------------ abrir e fechar

// Larga o traco da area de teste, se houver.
static void padDrop(void)
{
	padPen = 0;
	stSlide = -1;
	stroking = smudging = false;
}

static void studioFree(void)
{
	free(padPx); free(padBase); free(padCov);
	padPx = padBase = NULL;
	padCov = NULL;
}

static void brushClose(void)
{
	if (brushScreen == BRS_STUDIO) padDrop();
	studioFree();
	brushScreen = BRS_OFF;
	listAsk = false;
}

static void listShow(void)
{
	if (!uiTexGet()) { lockWarn(OP_MEMORY); return; }
	if (brushScreen == BRS_STUDIO) padDrop();
	studioFree();
	brushScreen = BRS_LIST;
	listAsk = false;
	int at = toolLib[eraser];
	if (at >= 0 && at < listTop) listTop = at;     // -1: o escolhido foi apagado
	if (at >= listTop + LIST_ROWS) listTop = at - LIST_ROWS + 1;
	if (listTop > libN - LIST_ROWS) listTop = libN - LIST_ROWS;
	if (listTop < 0) listTop = 0;
	if (uiHolds != UH_SAMPLES) samplesBuild();
}

static void brushOpen(void)
{
	closeWindows();
	listShow();
}

static void studioShow(void)
{
	size_t n = PAD_W * PAD_H;
	padPx = (u32 *)malloc(n * 4);
	padBase = (u32 *)malloc(n * 4);
	padCov = (u8 *)malloc(n);
	if (!padPx || !padBase || !padCov) { studioFree(); lockWarn(OP_MEMORY); return; }
	tipCount = texList("ponta-", tipNames, 10);
	grainCount = texList("grao-", grainNames, 10);
	brushScreen = BRS_STUDIO;
	uiHolds = UH_STUDIO;
	padDrop();
	padClear();
	refStale = true;
}

// -------------------------------------------------------------------- lista

static void listForget(int i)
{
	for (int t = 0; t < 2; t++) {
		if (toolLib[t] == i)     toolLib[t] = -1;      // continua em uso, sem arquivo
		else if (toolLib[t] > i) toolLib[t]--;
	}
}

static void listInput(u32 kDown)
{
	if (!(kDown & KEY_TOUCH)) return;
	touchPosition t;
	hidTouchRead(&t);
	int at = toolLib[eraser];
	if (t.py < ROW_Y) {
		bool asked = listAsk;
		listAsk = false;
		if (t.px >= 252) {
			brushClose();
		} else if (t.px >= 186) {
			if (at < 0 || !lib[at].user) return;
			if (!asked) { listAsk = true; return; }
			if (libDelete(at)) { listForget(at); uiHolds = UH_NONE; listShow(); }
		} else if (t.px >= 120) {
			studioShow();
		}
		return;
	}
	listAsk = false;
	if (t.px >= 294) {
		listTop += t.py < 136 ? -(LIST_ROWS - 1) : LIST_ROWS - 1;
		if (listTop > libN - LIST_ROWS) listTop = libN - LIST_ROWS;
		if (listTop < 0) listTop = 0;
		return;
	}
	int i = listTop + (t.py - ROW_Y) / ROW_H;
	if (i >= libN) return;
	if (i == at) { studioShow(); return; }       // de novo no escolhido: edita
	toolLib[eraser] = i;
	toolBrush[eraser] = lib[i].b;
}

static void listDraw(C2D_TextBuf buf)
{
	int at = toolLib[eraser];
	menuLabel(buf, eraser ? "Borracha" : "Pinc\xC3\xA9is", 8, 8, UI_TEXT);
	menuButton(buf, 120, 4, 62, 24, IC_PENCIL, "Editar", false, false);
	menuButton(buf, 186, 4, 62, 24, IC_NONE, listAsk ? "Confirma?" : "Apagar", listAsk,
	           at < 0 || !lib[at].user);
	menuButton(buf, 252, 4, 64, 24, IC_BACK, "Fechar", false, false);

	for (int k = 0; k < LIST_ROWS && listTop + k < libN; k++) {
		int i = listTop + k;
		float y = ROW_Y + k * ROW_H;
		uiRound(4, y + 1, 286, ROW_H - 2, 6, i == at ? UI_TRACK : UI_SURF, 0.9f);
		menuLabel(buf, lib[i].b.name, 10, y + 10, UI_TEXT);
		C2D_DrawRectSolid(124, y + 3, 0.96f, CELL_W + 4, CELL_H, UI_WHITE);
		if (uiHolds == UH_SAMPLES)
			uiBlit(i % 3 * CELL_W, i / 3 * CELL_H, CELL_W, CELL_H, 126, y + 3, 1, 0.97f);
		if (lib[i].user) C2D_DrawCircleSolid(116, y + ROW_H / 2, 0.97f, 3, UI_ACCENT);
	}
	menuButton(buf, 294, ROW_Y, 22, 100, IC_UP, NULL, false, listTop == 0);
	menuButton(buf, 294, ROW_Y + 104, 22, 100, IC_DOWN, NULL, false, listTop + LIST_ROWS >= libN);
}

// ------------------------------------------------------------------ estudio

enum {
	P_SHAPE, P_HARD, P_ANGLE, P_ROT,
	P_SPACING, P_SCATTER, P_FLOW, P_BUILD,
	P_GRAIN, P_DEPTH, P_HUE, P_VAL,
	P_SPSIZE, P_SPOP, P_TAPIN, P_TAPOUT,
	P_MIX, P_INK, P_SAMPLE, P_WET,
	P_N
};

#define ST_TABS  5
#define ST_TAB_Y 121
#define ST_ROW_Y 141
#define ST_ROW_H 19
#define ST_BAR_Y 219
#define ST_SL_X  112
#define ST_SL_W  150

static const struct { const char *name; s16 lo, hi; } stParam[P_N] = {
	{ "Ponta", 0, 0 }, { "Dureza", 0, 100 }, { "\xC3\x82ngulo", 0, 179 }, { "Giro", 0, 0 },
	{ "Espa\xC3\xA7" "amento", 1, 100 }, { "Dispers\xC3\xA3o", 0, 100 }, { "Fluxo", 1, 100 }, { "Ac\xC3\xBAmulo", 0, 0 },
	{ "Gr\xC3\xA3o", 0, 0 }, { "Profundidade", 0, 100 }, { "Varia matiz", 0, 40 }, { "Varia brilho", 0, 40 },
	{ "Vel. tamanho", -100, 100 }, { "Vel. opacidade", -100, 100 }, { "Afinar in\xC3\xAD" "cio", 0, 80 }, { "Afinar fim", 0, 80 },
	{ "Borrar", 0, 100 }, { "Tinta nova", 0, 100 }, { "Ler de", 0, 0 }, { "Borda molhada", 0, 100 },
};

// O campo de um parametro numerico; NULL nos de escolha.
static void *stField(Brush *b, int p)
{
	switch (p) {
	case P_HARD:    return &b->hardness;
	case P_ANGLE:   return &b->angle;
	case P_SPACING: return &b->spacing;
	case P_SCATTER: return &b->scatter;
	case P_FLOW:    return &b->flow;
	case P_DEPTH:   return &b->grainDepth;
	case P_HUE:     return &b->hueJitter;
	case P_VAL:     return &b->valJitter;
	case P_SPSIZE:  return &b->speedSize;
	case P_SPOP:    return &b->speedOpacity;
	case P_TAPIN:   return &b->taperIn;
	case P_TAPOUT:  return &b->taperOut;
	case P_MIX:     return &b->mix;
	case P_INK:     return &b->ink;
	case P_WET:     return &b->wetEdge;
	default:        return NULL;
	}
}

static int stValue(Brush *b, int p)
{
	void *f = stField(b, p);
	return stParam[p].lo < 0 ? *(s8 *)f : *(u8 *)f;
}

static int texIndex(char (*list)[TEX_NAME], int n, const char *name)
{
	for (int i = 0; i < n; i++)
		if (!strcmp(list[i], name)) return i;
	return -1;
}

// Passa ao proximo valor de um parametro de escolha.
static void stCycle(Brush *b, int p)
{
	if (p == P_SHAPE) {           // redonda, quadrada, chata e uma por imagem
		int at = b->shape == BS_TIP ? BS_TIP + texIndex(tipNames, tipCount, b->tip) : b->shape;
		at = (at + 1) % (BS_TIP + tipCount);
		b->shape = at < BS_TIP ? at : BS_TIP;
		memset(b->tip, 0, sizeof b->tip);
		if (at >= BS_TIP) memcpy(b->tip, tipNames[at - BS_TIP], TEX_NAME);
	} else if (p == P_ROT) {
		b->rot = (b->rot + 1) % 3;
	} else if (p == P_BUILD) {
		b->buildUp = !b->buildUp;
	} else if (p == P_SAMPLE) {
		b->sampleAll = !b->sampleAll;
	} else if (p == P_GRAIN) {
		int at = texIndex(grainNames, grainCount, b->grain) + 1;
		at = (at + 1) % (grainCount + 1);
		memset(b->grain, 0, sizeof b->grain);
		if (at) memcpy(b->grain, grainNames[at - 1], TEX_NAME);
		if (at && !b->grainDepth) b->grainDepth = 50;
	}
}

// "ponta-giz.png" vira "giz".
static void texLabel(const char *file, char *out, size_t n)
{
	const char *s = strchr(file, '-');
	s = s ? s + 1 : file;
	const char *e = strrchr(s, '.');
	snprintf(out, n, "%.*s", (int)(e ? (size_t)(e - s) : strlen(s)), s);
}

static void stText(const Brush *b, int p, char *out, size_t n)
{
	static const char *shape[3] = { "Redonda", "Quadrada", "Chata" };
	static const char *rot[3] = { "Fixo", "Segue o tra\xC3\xA7o", "Sorteado" };
	if (p == P_SHAPE) {
		if (b->shape == BS_TIP) texLabel(b->tip, out, n);
		else snprintf(out, n, "%s", shape[b->shape % 3]);
	} else if (p == P_ROT) {
		snprintf(out, n, "%s", rot[b->rot % 3]);
	} else if (p == P_BUILD) {
		snprintf(out, n, "%s", b->buildUp ? "Soma as estampas" : "N\xC3\xA3o");
	} else if (p == P_SAMPLE) {
		snprintf(out, n, "%s", b->sampleAll ? "Todas as camadas" : "S\xC3\xB3 a camada");
	} else if (p == P_GRAIN) {
		if (b->grain[0]) texLabel(b->grain, out, n);
		else snprintf(out, n, "Nenhum");
	}
}

static void stSliderSet(int p, int x)
{
	Brush *b = &toolBrush[eraser];
	int at = x - ST_SL_X < 0 ? 0 : x - ST_SL_X > ST_SL_W ? ST_SL_W : x - ST_SL_X;
	int v = stParam[p].lo + (at * (stParam[p].hi - stParam[p].lo) + ST_SL_W / 2) / ST_SL_W;
	if (v == stValue(b, p)) return;
	if (stParam[p].lo < 0) *(s8 *)stField(b, p) = v;
	else                   *(u8 *)stField(b, p) = v;
	refStale = true;
}

static void studioSaveNew(void)
{
	static SwkbdState kb;
	char s[96] = "";
	swkbdInit(&kb, SWKBD_TYPE_WESTERN, 2, BRUSH_NAME - 1);
	swkbdSetInitialText(&kb, toolBrush[eraser].name);
	swkbdSetHintText(&kb, "nome do pincel");
	if (swkbdInputText(&kb, s, sizeof s) != SWKBD_BUTTON_CONFIRM || !s[0]) return;
	Brush b = toolBrush[eraser];
	brushSetKey(&b, &brushKey[0], s, strlen(s));      // corta sem partir acento
	int i = libAdd(&b);
	if (i < 0) { lockWarn("N\xC3\xA3o gravou o pincel"); return; }
	toolBrush[eraser] = b;
	toolLib[eraser] = i;
}

// A caneta na area de teste, como no canvas: a primeira amostra so posiciona.
static void padInput(int x, int y)
{
	if (padPen == 0) { padPen = 1; return; }
	padBrush = toolBrush[eraser];
	padBrush.sampleAll = 0;
	PaintSave save;
	paintSwap(&save, padPx, padBase, padCov, PAD_W, PAD_H);
	brushUse(&padBrush);
	if (padPen == 1) { strokeOpen(x, y, 0); padPen = 2; }
	else strokeMove(x, y, speedPush(hypotf(x - lastX, y - lastY), 1.0f / 60));
	paintRestore(&save);
	uiPut(padPx, 0, 0, PAD_W, PAD_H);
}

static void padRelease(void)
{
	if (padPen == 2) {
		PaintSave save;
		paintSwap(&save, padPx, padBase, padCov, PAD_W, PAD_H);
		brushUse(&padBrush);
		strokeClose();
		paintRestore(&save);
		uiPut(padPx, 0, 0, PAD_W, PAD_H);
	}
	padPen = 0;
	speedReset();
}

static void studioInput(u32 kDown, u32 kHeld)
{
	if (!(kHeld & KEY_TOUCH)) { stSlide = -1; padRelease(); return; }
	touchPosition t;
	hidTouchRead(&t);
	Brush *b = &toolBrush[eraser];
	if (!(kDown & KEY_TOUCH)) {
		if (stSlide >= 0) stSliderSet(stSlide, t.px);
		else if (padPen) padInput(t.px, t.py < PAD_H ? t.py : PAD_H - 1);
		return;
	}
	stSlide = -1;
	padPen = 0;
	if (t.py < PAD_H) {
		padInput(t.px, t.py);
		return;
	}
	if (t.py < ST_ROW_Y) {
		stTab = t.px / (SCR_W / ST_TABS);
	} else if (t.py < ST_BAR_Y) {
		int p = stTab * 4 + (t.py - ST_ROW_Y) / ST_ROW_H;
		if (p >= stTab * 4 + 4) return;
		if (stField(b, p)) { stSlide = p; stSliderSet(p, t.px); }
		else { stCycle(b, p); refStale = true; swallow = true; }
	} else {
		int k = t.px / 80;
		swallow = true;
		if (k == 0) {
			padClear();
		} else if (k == 1) {
			if (toolLib[eraser] >= 0 && lib[toolLib[eraser]].user && !libOverwrite(toolLib[eraser], b))
				lockWarn("N\xC3\xA3o gravou o pincel");
		} else if (k == 2) {
			studioSaveNew();
		} else {
			listShow();
		}
	}
}

static void studioDraw(C2D_TextBuf buf)
{
	static const char *tab[ST_TABS] = { "Forma", "Tra\xC3\xA7o", "Gr\xC3\xA3o", "Din\xC3\xA2mica", "Mistura" };
	Brush *b = &toolBrush[eraser];
	C2D_DrawRectSolid(0, 0, 0.9f, PAD_W, PAD_H, UI_WHITE);
	uiBlit(0, 0, PAD_W, PAD_H, 0, 0, 1, 0.91f);

	for (int i = 0; i < ST_TABS; i++)
		menuButton(buf, i * 64 + 1, ST_TAB_Y, 62, 18, IC_NONE, tab[i], i == stTab, false);
	for (int k = 0; k < 4; k++) {
		int p = stTab * 4 + k;
		float y = ST_ROW_Y + k * ST_ROW_H;
		menuLabel(buf, stParam[p].name, 6, y + 3, UI_MUTED);
		char s[32] = "";
		if (stField(b, p)) {
			int v = stValue(b, p);
			float f = (float)(v - stParam[p].lo) / (stParam[p].hi - stParam[p].lo);
			f = f < 0 ? 0 : f > 1 ? 1 : f;
			C2D_DrawRectSolid(ST_SL_X, y + 8, 0.96f, ST_SL_W, 3, UI_TRACK);
			C2D_DrawCircleSolid(ST_SL_X + ST_SL_W * f, y + 9.5f, 0.97f, 6, UI_TEXT);
			snprintf(s, sizeof s, "%d", v);
			menuLabel(buf, s, ST_SL_X + ST_SL_W + 14, y + 3, UI_TEXT);
		} else {
			stText(b, p, s, sizeof s);
			menuButton(buf, ST_SL_X - 4, y + 1, 160, ST_ROW_H - 2, IC_NONE, s, false, false);
		}
	}
	bool mine = toolLib[eraser] >= 0 && lib[toolLib[eraser]].user;
	menuButton(buf, 2,   ST_BAR_Y, 76, 20, IC_TRASH, "Limpar", false, false);
	menuButton(buf, 82,  ST_BAR_Y, 76, 20, IC_CHECK, "Salvar", false, !mine);
	menuButton(buf, 162, ST_BAR_Y, 76, 20, IC_PLUS, "Novo", false, false);
	menuButton(buf, 242, ST_BAR_Y, 76, 20, IC_BACK, "Voltar", false, false);
}

// A tela de cima durante o estudio.
static void studioDrawTop(C2D_TextBuf buf)
{
	const Brush *b = &toolBrush[eraser];
	menuLabel(buf, b->name, 8, 8, UI_TEXT);
	menuLabel(buf, toolLib[eraser] < 0 ? "sem arquivo" : lib[toolLib[eraser]].user ? "seu" : "embutido",
	          200, 8, UI_MUTED);
	menuLabel(buf, "Ponta", 8, 30, UI_MUTED);
	menuLabel(buf, "Gr\xC3\xA3o", 152, 30, UI_MUTED);
	C2D_DrawRectSolid(8, 48, 0.9f, 128, 128, UI_WHITE);
	C2D_DrawRectSolid(152, 48, 0.9f, 128, 128, UI_WHITE);
	uiBlit(384, 0, 64, 64, 8, 48, 2, 0.91f);
	uiBlit(448, 0, 64, 64, 152, 48, 2, 0.91f);
	C2D_DrawRectSolid(8, 182, 0.9f, REF_W, 54, UI_WHITE);
	uiBlit(0, 128 + 5, REF_W, 54, 8, 182, 1, 0.91f);
}

// ----------------------------------------------------------------- o quadro

static void brushInput(u32 kDown, u32 kHeld)
{
	if (brushScreen == BRS_STUDIO) studioInput(kDown, kHeld);
	else                           listInput(kDown);
}

// Fora do C3D_FrameBegin: refaz o que ficou velho e envia a textura.
static void brushSync(void)
{
	if (!brushScreen) return;
	if (brushScreen == BRS_STUDIO && refStale && !padPen) {
		tipShow(&toolBrush[eraser]);
		refShow(&toolBrush[eraser]);
		refStale = false;
	}
	if (!uiDirty) return;
	GSPGPU_FlushDataCache(uiPx, UT_W * UT_H * 4);
	C3D_SyncDisplayTransfer(uiPx, GX_BUFFER_DIM(UT_W, UT_H),
	                        (u32 *)uiTex.data, GX_BUFFER_DIM(UT_W, UT_H), TRANSFER_FLAGS);
	uiDirty = false;
}

static void brushDraw(C2D_TextBuf buf)
{
	if (brushScreen == BRS_STUDIO) studioDraw(buf);
	else                           listDraw(buf);
}

static void brushFini(void)
{
	studioFree();
	if (uiPx) { C3D_TexDelete(&uiTex); linearFree(uiPx); uiPx = NULL; }
	free(trail); trail = NULL;
	texFree();
}
