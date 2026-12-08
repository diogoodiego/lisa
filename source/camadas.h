// Aba Camadas do menu: ocupa a tela de baixo inteira. A lista rola; a camada
// ativa tem ordem e opacidade logo abaixo e, na barra, o que cria, copia,
// apaga e junta. O resto (modo, alfa, recorte, mascara, nome) fica na folha de
// opcoes. Incluido por menu.h, de quem usa os botoes e a troca de ferramenta.
#pragma once

#define CL_ROWS 4
#define CL_TOP  30
#define CL_STEP 36
#define CL_MID  178
#define CL_BAR  204
#define CL_BTNS 7          // botoes da barra de baixo
#define CL_SL_X 108       // barra de opacidade
#define CL_SL_W 160

static const char *const clMode[BL_N] = {
	"Normal", "Multiplicar", "Tela", "Sobrepor",
	"Escurecer", "Clarear", "Adi\xC3\xA7\xC3\xA3o", "Diferen\xC3\xA7" "a",
	"Luz suave", "Luz forte", "Superexpos.", "Subexposi\xC3\xA7\xC3\xA3o",
	"Matiz", "Satura\xC3\xA7\xC3\xA3o", "Cor", "Luminosidade",
};

static int       clScroll;      // quantas camadas, do topo, ficaram para cima
static bool      clSheet;       // a folha de opcoes
static bool      clDrag;        // a barra de opacidade esta sendo arrastada
static int       clDragged;     // a camada dela
static LayerAttr clBefore;
static bool      clAgain;       // tocou no nome da ja escolhida

static void clLabel(int li, char *out, size_t n)
{
	if (layer[li].name[0]) snprintf(out, n, "%s", layer[li].name);
	else                   snprintf(out, n, "Camada %d", li + 1);
}

// Poe a ativa dentro da janela da lista.
static void clFollow(void)
{
	int pos = doc.n - 1 - active;
	if (pos < clScroll) clScroll = pos;
	if (pos >= clScroll + CL_ROWS) clScroll = pos - CL_ROWS + 1;
	if (clScroll > doc.n - CL_ROWS) clScroll = doc.n - CL_ROWS;
	if (clScroll < 0) clScroll = 0;
}

static void clShow(void)
{
	clSheet = false;
	rowFrom = -1;
	clScroll = 0;
	clFollow();
}

// Fecha o arraste da opacidade num passo so do desfazer.
static void clCommit(void)
{
	if (!clDrag) return;
	clDrag = false;
	if (clDragged < doc.n) opAttrDone(clDragged, &clBefore);
}

// Antes de mexer nas camadas: a selecao aponta para a de agora, e a que o
// mover pegou emprestada passa a ser a escolhida.
static void clChange(void)
{
	selDrop();
	moveFrom = -1;
}

static void clDid(const char *err)
{
	if (err) lockWarn(err);
	clFollow();
}

// A tinta nao tem o que fazer no mover: volta ao pincel.
static void clPaintTool(void)
{
	if (maskEdit && curTool() == TAB_MOVE) {
		bool m = maskEdit;
		leaveMove();
		tool = SH_BRUSH;
		maskEdit = m;
	}
}

static void clSelect(int li, bool mask)
{
	clChange();
	if (li != active) setActive(li);
	maskEdit = mask && layer[li].mask;
	vistaInvalidate();
	clPaintTool();
}

static void clRename(void)
{
	static SwkbdState kb;
	char s[LAYER_NAME * 4 + 1] = "";
	swkbdInit(&kb, SWKBD_TYPE_WESTERN, 2, LAYER_NAME);
	swkbdSetInitialText(&kb, layer[active].name);
	swkbdSetHintText(&kb, "nome da camada");
	if (swkbdInputText(&kb, s, sizeof s) != SWKBD_BUTTON_CONFIRM) return;
	LayerAttr a = layerAttr(&layer[active]);
	nameCopy(a.name, s);
	clDid(opAttr(active, &a));
}

// ----------------------------------------------------------------- entrada

static void clSlide(int x)
{
	int at = x - CL_SL_X < 0 ? 0 : x - CL_SL_X > CL_SL_W ? CL_SL_W : x - CL_SL_X;
	u8 o = at * 255 / CL_SL_W;
	if (o == layer[active].opacity) return;
	layer[active].opacity = o;
	vistaInvalidate();
}

static void clListInput(int x, int y)
{
	if (x >= 292) {                                  // rolagem
		clScroll += y < CL_TOP + CL_ROWS * CL_STEP / 2 ? -1 : 1;
		if (clScroll > doc.n - CL_ROWS) clScroll = doc.n - CL_ROWS;
		if (clScroll < 0) clScroll = 0;
		return;
	}
	int pos = clScroll + (y - CL_TOP) / CL_STEP;
	if (pos >= doc.n) return;
	int li = doc.n - 1 - pos;
	if (x >= 222) {                                  // olho e cadeado
		clChange();
		clDid(opToggle(li, x >= 256 ? LF_LOCKED : LF_HIDDEN));
		return;
	}
	int in = clipBase(li) >= 0 ? 12 : 0;
	clAgain = false;
	if (layer[li].mask && x >= 52 + in && x < 96 + in) clSelect(li, true);
	else if (x < 52 + in || li != active)              clSelect(li, false);
	else                                               clAgain = true;   // de novo: opcoes
	rowGrab(pos, y);
}

// Soltou a linha: ou muda de lugar, ou era so um toque.
static void clDrop(void)
{
	if (rowFrom < 0) return;
	if (rowMoved && rowTo != rowFrom) {
		clChange();
		setActive(doc.n - 1 - rowFrom);
		opMoveTo(doc.n - 1 - rowTo);
		clFollow();
	} else if (!rowMoved && clAgain) {
		clSheet = true;
	}
	rowFrom = -1;
}

static void clBarInput(int b)
{
	clChange();
	bool baked = false;
	switch (b) {
	case 0: clDid(opNew(LK_RASTER)); break;
	case 1: clDid(opNew(LK_VECTOR)); break;
	case 2: menuOpen = false; refEnter(); break;
	case 3: clDid(opDuplicate()); break;
	case 4: clDid(opDelete()); break;
	case 5:
		busyDraw();
		clDid(opMergeDown(&baked));
		if (baked) lockWarn("Virou raster");
		break;
	default: clSheet = true; break;
	}
}

static void clSheetInput(int x, int y)
{
	Layer *L = &layer[active];
	if (y >= 32 && y < 128) {                       // os modos
		LayerAttr a = layerAttr(L);
		int mode = (y - 32) / 24 * 4 + x / 80;
		a.blend = mode < BL_N ? mode : BL_N - 1;
		clChange();
		clDid(opAttr(active, &a));
	} else if (y >= 132 && y < 156) {
		clChange();
		if (x >= 160) {
			if (!active) lockWarn("Sem camada abaixo");
			else         clDid(opToggle(active, LF_CLIP));
		} else if (layer[active].kind != LK_RASTER) {
			lockWarn("S\xC3\xB3 em raster");
		} else {
			clDid(opToggle(active, LF_ALPHA));
		}
	} else if (y >= 160 && y < 184) {                // a mascara
		clChange();
		L = &layer[active];
		if (!L->mask)      { clDid(opMaskNew()); clPaintTool(); }
		else if (x < 107)    clDid(opMaskApply());
		else if (x < 214)    clDid(opMaskInvert());
		else                 clDid(opMaskDelete());
	} else if (y >= 190) {
		int b = x / 80;
		if (b == 0) {
			clRename();
		} else if (b == 1) {
			clChange();
			if (layer[active].kind == LK_REF) clDid(opRefClear(active));
			else if (layerShut(active))       lockWarn(shutText(active));
			else                              layerWipe();
		} else if (b == 2) {
			clChange();
			if (layer[active].kind == LK_REF) {
				clSheet = false;
				menuOpen = false;
				refEnter();
			} else {
				clDid(opToggleKind());
			}
		} else {
			maskEdit = false;
			clSheet = false;
			menuOpen = false;
			elemShow();
		}
	}
}

static void layersInput(u32 kDown, u32 kHeld)
{
	if (!((kDown | kHeld) & KEY_TOUCH)) { clCommit(); clDrop(); return; }
	touchPosition t;
	hidTouchRead(&t);
	int x = t.px, y = t.py;
	if (!(kDown & KEY_TOUCH)) {
		if (clDrag) clSlide(x);
		else if (rowFrom >= 0) rowDrag(y, CL_TOP, CL_STEP, CL_ROWS, doc.n, &clScroll);
		return;
	}
	if (y < CL_TOP) {
		if (x < 38)       { history(-1); clFollow(); }
		else if (x < 76)  { history(1);  clFollow(); }
		else if (clSheet) { if (x >= 284) clSheet = false; }
		else if (x >= 284)  menuOpen = false;
		else if (x >= 238)  menuTab = MT_FILE;
		else if (x >= 200)  menuTab = MT_BUILD;
		else if (x < 144)   menuTab = MT_TOOL;
	} else if (clSheet) {
		clSheetInput(x, y);
	} else if (y < CL_TOP + CL_ROWS * CL_STEP) {
		clListInput(x, y);
	} else if (y >= CL_BAR) {
		clBarInput(x * CL_BTNS / SCR_W);
	} else if (y >= CL_MID) {
		if (x < 52)       { clChange(); clDid(opMove(1)); }
		else if (x < 100) { clChange(); clDid(opMove(-1)); }
		else {
			clChange();
			clBefore = layerAttr(&layer[active]);
			clDragged = active;
			clDrag = true;
			clSlide(x);
		}
	}
}

// ----------------------------------------------------------------- desenho

// Texto cortado com reticencias para caber em `max` pixels.
static void clText(C2D_TextBuf buf, const char *s, float x, float y, float sc, float max, u32 c)
{
	char cut[64];
	C2D_Text t;
	size_t n = strlen(s);
	snprintf(cut, sizeof cut, "%s", s);
	while (n && uiTextW(buf, &t, cut, sc) > max) {
		n--;
		while (n && ((u8)s[n] & 0xC0) == 0x80) n--;      // letra acentuada inteira
		snprintf(cut, sizeof cut, "%.*s...", (int)n, s);
	}
	uiTextW(buf, &t, cut, sc);
	uiText(&t, x, y, 0.975f, sc, c);
}

static void clThumb(int at, float x, float y, bool on)
{
	if (on) C2D_DrawRectSolid(x - 2, y - 2, 0.962f, 44, 34, UI_ACCENT);
	C2D_DrawRectSolid(x, y, 0.965f, 40, 30, UI_WHITE);
	thumbDraw(at, x, y, 0.97f, 40.0f / THUMB_W);
}

static void clHeader(C2D_TextBuf buf)
{
	menuButton(buf, 2, 3, 34, 24, IC_UNDO, NULL, false, undoPos == 0);
	menuButton(buf, 40, 3, 34, 24, IC_REDO, NULL, false, undoPos >= undoCount);
	menuButton(buf, 286, 3, 32, 24, IC_BACK, NULL, false, false);
}

static void clDrawList(C2D_TextBuf buf)
{
	static const char *tab[4] = { "Ferramenta", "Camadas", "Criar", "Arquivo" };
	static const float tx[5] = { 78, 144, 200, 238, 284 };
	clHeader(buf);
	for (int i = 0; i < 4; i++)
		menuButton(buf, tx[i], 3, tx[i + 1] - tx[i] - 2, 24, IC_NONE, tab[i], i == 1, false);

	for (int r = 0; r < CL_ROWS && clScroll + r < doc.n; r++) {
		int   li = doc.n - 1 - clScroll - r;
		const Layer *L = &layer[li];
		float y = CL_TOP + r * CL_STEP;
		bool  on = li == active || (rowMoved && rowFrom == clScroll + r);
		int   in = clipBase(li) >= 0 ? 12 : 0;
		uiRound(2, y + 1, 288, CL_STEP - 2, 6, on ? UI_SURF2 : UI_SURF, 0.958f);
		if (in) {                                         // a seta do recorte
			ln(7, y + 10, 7, y + 20, UI_MUTED, 0.97f);
			ln(7, y + 20, 11, y + 20, UI_MUTED, 0.97f);
			tri(15, y + 20, 10, y + 16, 10, y + 24, UI_MUTED, 0.97f);
		}
		clThumb(li, 8 + in, y + 3, on && !maskEdit);
		float nx = 54 + in;
		if (L->mask) {
			clThumb(LAYER_MAX + li, 54 + in, y + 3, on && maskEdit);
			nx += 46;
		}
		char s[64];
		clLabel(li, s, sizeof s);
		clText(buf, s, nx, y + 4, 0.45f, 218 - nx, L->hidden ? UI_MUTED : UI_TEXT);
		size_t n = L->kind == LK_REF
			? snprintf(s, sizeof s, "refer\xC3\xAAncia  %d", L->refs)
			: snprintf(s, sizeof s, "%s", L->kind == LK_VECTOR ? "vetor" : "raster");
		if (L->opacity != 255) n += snprintf(s + n, sizeof s - n, "  %d%%", L->opacity * 100 / 255);
		if (L->blend)          n += snprintf(s + n, sizeof s - n, "  %s", clMode[L->blend]);
		if (L->alphaLock)      snprintf(s + n, sizeof s - n, "  alfa");
		clText(buf, s, nx, y + 20, 0.36f, 218 - nx, UI_MUTED);
		menuButton(buf, 222, y + 3, 32, 30, L->hidden ? IC_EYE_OFF : IC_EYE, NULL, L->hidden, false);
		menuButton(buf, 256, y + 3, 32, 30, L->locked ? IC_LOCK : IC_UNLOCK, NULL, L->locked, false);
	}
	rowMark(CL_TOP, CL_STEP, CL_ROWS, clScroll, 0.98f);
	if (doc.n > CL_ROWS) {
		menuButton(buf, 293, CL_TOP + 1, 25, 70, IC_UP, NULL, false, !clScroll);
		menuButton(buf, 293, CL_TOP + 73, 25, 70, IC_DOWN, NULL, false, clScroll >= doc.n - CL_ROWS);
	}

	// ordem e opacidade da ativa
	menuButton(buf, 2, CL_MID, 48, 22, IC_NONE, "Subir", false, active == doc.n - 1);
	menuButton(buf, 52, CL_MID, 48, 22, IC_NONE, "Descer", false, active == 0);
	float y = CL_MID + 11, k = layer[active].opacity / 255.0f;
	C2D_DrawRectSolid(CL_SL_X, y - 2, 0.96f, CL_SL_W, 4, UI_TRACK);
	C2D_DrawRectSolid(CL_SL_X, y - 2, 0.965f, CL_SL_W * k, 4, UI_MUTED);
	C2D_DrawCircleSolid(CL_SL_X + CL_SL_W * k, y, 0.97f, 7, UI_TEXT);
	char s[8];
	snprintf(s, sizeof s, "%d%%", layer[active].opacity * 100 / 255);
	menuLabel(buf, s, CL_SL_X + CL_SL_W + 14, y - 7, UI_TEXT);

	static const char *name[CL_BTNS] = { "Raster", "Vetor", "Refer.", "Duplicar", "Apagar",
	                                     "Mesclar", "Op\xC3\xA7\xC3\xB5" "es" };
	static const u8 icon[CL_BTNS] = { IC_PLUS, IC_PLUS, IC_IMAGE, IC_COPY, IC_TRASH, IC_LAYERS, IC_MENU };
	bool full = opFull();
	const bool dim[CL_BTNS] = { full, full, false, full, doc.n == 1 || layer[active].locked,
	                            !active || layer[active].kind == LK_REF, false };
	C2D_DrawRectSolid(0, CL_BAR, 0.958f, SCR_W, SCR_H - CL_BAR, UI_SURF);
	const float step = (float)SCR_W / CL_BTNS;
	for (int i = 0; i < CL_BTNS; i++) {
		u32 fg = dim[i] ? UI_TRACK : UI_TEXT;
		C2D_Text t;
		float w = uiTextW(buf, &t, name[i], 0.36f);
		uiIcon(icon[i], i * step + (step - 14) / 2, CL_BAR + 5, fg, 0.97f);
		uiText(&t, i * step + (step - w) / 2, CL_BAR + 21, 0.97f, 0.36f, fg);
	}
}

static void clDrawSheet(C2D_TextBuf buf)
{
	const Layer *L = &layer[active];
	char s[64];
	clHeader(buf);
	clLabel(active, s, sizeof s);
	clText(buf, s, 86, 7, 0.5f, 190, UI_TEXT);

	for (int i = 0; i < BL_N; i++)
		menuButton(buf, 2 + i % 4 * 79, 32 + i / 4 * 24, 77, 22, IC_NONE, clMode[i], i == L->blend, false);

	bool pics = L->kind == LK_REF;
	menuButton(buf, 2, 132, 156, 24, IC_LOCK, "Bloquear alfa", L->alphaLock, L->kind != LK_RASTER);
	menuButton(buf, 162, 132, 156, 24, IC_DOWN, "Recorte", L->clip, !active || pics);
	if (!L->mask) {
		menuButton(buf, 2, 160, 316, 24, IC_PLUS, "Criar m\xC3\xA1scara", false, L->locked || pics);
	} else {
		menuButton(buf, 2, 160, 103, 24, IC_CHECK, "Aplicar", false, L->locked);
		menuButton(buf, 108, 160, 103, 24, IC_LOOP, "Inverter", false, L->locked);
		menuButton(buf, 214, 160, 104, 24, IC_TRASH, "Tirar m\xC3\xA1sc.", false, L->locked);
	}

	bool shut = layerShut(active), vec = L->kind == LK_VECTOR;
	menuButton(buf, 2, 190, 77, 48, IC_PENCIL, "Renomear", false, false);
	menuButton(buf, 81, 190, 77, 48, IC_TRASH, "Limpar", false, L->locked || L->hidden);
	if (pics)
		menuButton(buf, 160, 190, 77, 48, IC_IMAGE, "Imagens", false, L->locked || L->hidden);
	else
		menuButton(buf, 160, 190, 77, 48, vec ? IC_NODES : IC_PENCIL, vec ? "Vetor" : "Raster",
		           false, shut);
	menuButton(buf, 239, 190, 79, 48, IC_LIST, "Elementos", false, !vec);
}

static void layersDraw(C2D_TextBuf buf)
{
	C2D_DrawRectSolid(0, 0, 0.95f, SCR_W, SCR_H, UI_BG);
	if (clSheet) clDrawSheet(buf);
	else         clDrawList(buf);
}
