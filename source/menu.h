// Controles do editor: as quatro ferramentas (nas setas), o menu do L, a barra
// de acoes da selecao e a espessura do no no Circle Pad. Incluido por main.c
// depois de elementos.h.
#pragma once

static bool swallow;     // o toque ja consumido nao chega ao canvas

// ------------------------------------------------------------ ferramentas

static int curTool(void)
{
	if (areaMode || bucketMode || buildMode) return -1; // nao sao abas
	if (selMode || nodeMode) return TAB_MOVE;
	return tool ? TAB_SHAPES : eraser ? TAB_ERASE : TAB_PEN;
}

// Fecha menu e janelas, aplica a transformacao aberta e larga qualquer gesto
// pela metade.
static void closeWindows(void)
{
	xformFinish();
	areaCancelGesture();
	bucketCancel();
	brushClose();
	menuOpen = shapeWin = false;
	if (picker) {
		picker = false;
		if (pickSel >= 0) panelCloseSel();
	}
	if (elemOpen) elemClose();
	armed = hand = rot = false;
	rz = retap = -1;
	grabbed = nodeCand = GRAB_NONE;
}

static void leaveNodes(void)
{
	if (!nodeMode) return;
	nodeMode = false; selMode = true; nodeIdx = -1;
	grabbed = GRAB_NONE;
	bakeLayer(active);
}

static void leaveMove(void)
{
	leaveNodes();
	if (selMode) moveLeave();
}

// Antes de mexer nas camadas: a selecao aponta para a camada de agora.
static void selDrop(void)
{
	leaveNodes();
	selPath = -1;
	fromShape = false;
}

static void setTool(int t)
{
	buildLeave();
	bool back = fromShape && selMode && tool;
	closeWindows();
	areaLeave();                             // a selecao em si continua
	bucketLeave();
	if (t == TAB_MOVE) maskEdit = false;      // o mover trata dos caminhos
	if (t == TAB_SHAPES) {
		if (curTool() == TAB_SHAPES) return;
		leaveMove();
		if (back) return;          // a forma recem-criada: volta a desenhar
		shapeWin = true;
		shapeSel = tool ? tool : SH_RECT;
		dropper = false;
		return;
	}
	// na camada de referencia o mover mexe nas imagens
	if (t == TAB_MOVE && layer[active].kind == LK_REF) { refEnter(); return; }
	if (t == curTool()) return;
	dropper = false;
	if (t == TAB_MOVE) {
		moveEnter();
	} else {
		leaveMove();
		tool = SH_BRUSH;
		eraser = t == TAB_ERASE;
	}
}

// Desfazer (dir < 0) ou refazer; a selecao em curso tem que ver o resultado.
static void history(int dir)
{
	grabbed = GRAB_NONE;
	if (penHistory(dir)) return;
	undoFlush();
	// uma mudanca nas camadas: a selecao nao sobrevive a elas
	if (undoLayerLevel(dir < 0 ? undoPos - 1 : undoPos)) {
		selDrop();
		moveFrom = -1;
	}
	if (dir < 0) undoDo();
	else         undoRedo();
	Layer *L = &layer[active];
	bool lost = selPath >= L->paths ||
	            (selPath >= 0 && (layerShut(active) || L->path[selPath].locked));
	if (nodeMode && selPath >= 0 && !lost) {
		if (nodeIdx >= L->path[selPath].count) nodeIdx = L->path[selPath].count - 1;
		mirrorFind(L, selPath, &liveMir);
		editBaseBuild();
	} else if (nodeMode) {
		nodeMode = false; selMode = true; selPath = -1; nodeIdx = -1;
		bakeLayer(active);
	} else if (selMode && lost) {
		selPath = -1;
	}
}

// ----------------------------------------------------------------- menu

enum { MT_TOOL, MT_LAYERS, MT_BUILD, MT_FILE, MT_N };

#define MN_X      8
#define MN_Y      18        // acima disso e "fora": toque fecha
#define MN_W      304
#define MN_H      220
#define MN_UNDO_Y 24
#define MN_TAB_Y  56
#define MN_BODY_Y 86
#define MN_ROW    25        // seis linhas
#define SL_X      96        // barras de tamanho e opacidade
#define SL_W      164

static int  menuTab, menuSlide;    // barra arrastada: 1 tamanho, 2 opacidade, 3 corda, 4 media
static bool menuStab;              // a folha da estabilizacao no lugar da aba
static bool pickBack;              // o painel de cor veio do menu e volta a ele

static const u8 quickSwatch[6] = { 0, 4, 8, 10, 11, 13 };

// Botao do menu. Alto: icone em cima do nome; baixo: lado a lado.
static void menuButton(C2D_TextBuf buf, float x, float y, float w, float h,
                       int icon, const char *label, bool on, bool dim)
{
	u32 fg = on ? UI_BG : dim ? UI_TRACK : UI_TEXT;
	uiRound(x, y, w, h, 6, on ? UI_TEXT : UI_SURF2, 0.96f);
	C2D_Text t;
	float tw = label ? uiTextW(buf, &t, label, 0.42f) : 0;
	if (h >= 40) {
		if (!label) { uiIcon(icon, x + w / 2 - 7, y + h / 2 - 7, fg, 0.97f); return; }
		uiIcon(icon, x + w / 2 - 7, y + h / 2 - 16, fg, 0.97f);
		uiText(&t, x + (w - tw) / 2, y + h / 2 + 3, 0.97f, 0.42f, fg);
		return;
	}
	float iw = icon ? (label ? 19 : 14) : 0, cx = x + (w - iw - tw) / 2;
	if (icon)  uiIcon(icon, cx, y + h / 2 - 7, fg, 0.97f);
	if (label) uiText(&t, cx + iw, y + h / 2 - 7, 0.97f, 0.42f, fg);
}

static void menuLabel(C2D_TextBuf buf, const char *s, float x, float y, u32 c)
{
	C2D_Text t;
	uiTextW(buf, &t, s, 0.45f);
	uiText(&t, x, y, 0.97f, 0.45f, c);
}

#include "camadas.h"

static void menuShow(void)
{
	// o texto em ajuste esta nos pixels; camadas e arquivo pedem o caminho pronto
	if (buildMode == BM_TEXT || buildMode == BM_REF || menuTab == MT_LAYERS || menuTab == MT_FILE)
		buildLeave();
	closeWindows();
	menuOpen = true;
	menuSlide = 0;
	menuStab = false;
	clShow();
}

static void menuSliderSet(int x)
{
	int at = x - SL_X < 0 ? 0 : x - SL_X > SL_W ? SL_W : x - SL_X;
	if (menuSlide == 1) {
		brushR = 1 + (at * (MAX_R - 1) + SL_W / 2) / SL_W;
		buildMask(brushR);
	} else if (menuSlide == 2) {
		int o = at * 255 / SL_W;
		opacity = o < 12 ? 12 : o;            // nunca invisivel
	} else if (menuSlide == 3) {
		ropeLen = (at * ROPE_MAX + SL_W / 2) / SL_W;
	} else if (menuSlide == 4) {
		avgLen = 1 + (at * (AVG_MAX - 1) + SL_W / 2) / SL_W;
	}
}

static void menuStabTab(int x, int row)
{
	if (row == 0)      { menuSlide = 3; menuSliderSet(x); }
	else if (row == 1) { menuSlide = 4; menuSliderSet(x); }
	else if (row == 5) menuStab = false;
}

static void menuToolTab(int x, int row)
{
	switch (row) {
	case 0:
		if (x >= 224)       bucketEnter();
		else if (x >= SL_X) brushOpen();
		break;
	case 1:
		if (x >= SL_X + SL_W + 6) { panelTypeWidth(); break; }
		menuSlide = 1; menuSliderSet(x);
		break;
	case 2:
		menuSlide = 2; menuSliderSet(x);
		break;
	case 3:
		if (x >= 174) {
			int i = (x - 174) / 22;
			if (i > 5) break;
			const float *s = swatch[quickSwatch[i]];
			colH = s[0]; colS = s[1]; colV = s[2];
			brushRGB = hsv2rgb(colH, colS, colV);
			eraser = false;                       // escolher cor e querer pintar
		} else if (x >= 140) {                    // conta-gotas
			buildLeave();
			if (curTool() == TAB_MOVE) setTool(TAB_PEN);
			areaLeave();
			menuOpen = false;
			dropper = true;
		} else if (x >= SL_X) {                   // o painel completo
			menuOpen = false;
			picker = pickBack = true;
		}
		break;
	case 4:
		if (x >= 262)       menuStab = true;
		else if (x >= SL_X) smoothSet((x - SL_X) / 41 > 3 ? 3 : (x - SL_X) / 41);
		break;
	case 5:
		if (x >= 242) {                           // a selecao de pixels
			areaEnter();
		} else if (x >= 200) {
			shapeFilled = !shapeFilled;
		} else if (x >= SL_X) {
			buildLeave();
			leaveMove();
			areaLeave();
			bucketLeave();
			tool = SH_RECT + ((x - SL_X) / 34 > 2 ? 2 : (x - SL_X) / 34);
			eraser = dropper = false;
		}
		break;
	}
}

// true para voltar a tela inicial
static bool menuFileTab(int x, int y)
{
	int b = (y >= 160 ? 2 : 0) + (x >= 160 ? 1 : 0);
	menuOpen = false;
	if (b == 3) {
		if (projDirty && !projDoSave()) { flashOk = false; flashFrames = 90; return false; }
		return true;
	}
	busyDraw();                                    // gravar no cartao demora
	flashOk = b == 0 ? projDoSave() : b == 1 ? exportPNG() : exportSVG();
	flashFrames = 90;
	return false;
}

// true para voltar a tela inicial
static bool menuInput(u32 kDown, u32 kHeld)
{
	touchPosition t;
	if (menuTab == MT_LAYERS) {                    // a aba tem a tela inteira
		layersInput(kDown, kHeld);
		return false;
	}
	if (!((kDown | kHeld) & KEY_TOUCH)) {
		if (menuSlide >= 3) smoothSave();      // grava ao soltar a barra
		menuSlide = 0;
		return false;
	}
	hidTouchRead(&t);
	int x = t.px, y = t.py;
	if (!(kDown & KEY_TOUCH)) {
		if (menuSlide) menuSliderSet(x);
		return false;
	}
	if (x < MN_X || x >= MN_X + MN_W || y < MN_Y || y >= MN_Y + MN_H) {
		menuOpen = false;
	} else if (y < MN_TAB_Y) {
		if (y >= MN_UNDO_Y) history(x < 160 ? -1 : 1);
	} else if (y < MN_BODY_Y) {
		int i = (x - 14) / 73;
		menuTab = i < 0 ? 0 : i >= MT_N ? MT_N - 1 : i;
		if (menuTab == MT_LAYERS || menuTab == MT_FILE) buildLeave();
		if (menuTab == MT_LAYERS) clShow();
	} else if (menuTab == MT_TOOL) {
		int row = (y - MN_BODY_Y) / MN_ROW;
		if (menuStab) menuStabTab(x, row);
		else          menuToolTab(x, row);
	} else if (menuTab == MT_BUILD) {
		menuBuildTab(x, (y - MN_BODY_Y) / MN_ROW);
	} else {
		return menuFileTab(x, y);
	}
	return false;
}

// Trilho com marcador em `k` (0 a 1) e o valor ao lado.
static void menuTrack(C2D_TextBuf buf, int row, float k, const char *value)
{
	float y = MN_BODY_Y + row * MN_ROW + 12;
	C2D_DrawRectSolid(SL_X, y - 2, 0.96f, SL_W, 4, UI_TRACK);
	C2D_DrawRectSolid(SL_X, y - 2, 0.965f, SL_W * k, 4, UI_MUTED);
	C2D_DrawCircleSolid(SL_X + SL_W * k, y, 0.97f, 7, UI_TEXT);
	menuLabel(buf, value, SL_X + SL_W + 12, y - 7, UI_TEXT);
}

static void menuDrawStab(C2D_TextBuf buf)
{
	char s[16];
	menuLabel(buf, "Corda", 18, MN_BODY_Y + 5, UI_MUTED);
	snprintf(s, sizeof s, ropeLen ? "%d px" : "n\xC3\xA3o", ropeLen);
	menuTrack(buf, 0, (float)ropeLen / ROPE_MAX, s);
	menuLabel(buf, "M\xC3\xA9" "dia", 18, MN_BODY_Y + MN_ROW + 5, UI_MUTED);
	snprintf(s, sizeof s, avgLen > 1 ? "%d" : "n\xC3\xA3o", avgLen);
	menuTrack(buf, 1, (float)(avgLen - 1) / (AVG_MAX - 1), s);
	menuLabel(buf, "A corda alisa sem arrastar nas curvas;", 18, MN_BODY_Y + 2 * MN_ROW + 8, UI_MUTED);
	menuLabel(buf, "a m\xC3\xA9" "dia tira o tremor fino.", 18, MN_BODY_Y + 3 * MN_ROW + 4, UI_MUTED);
	menuButton(buf, 96, MN_BODY_Y + 5 * MN_ROW + 1, 128, 22, IC_BACK, "Voltar", false, false);
}

static void menuDrawTool(C2D_TextBuf buf)
{
	static const char *row[6] = { "Pincel", "Tamanho", "Opacidade", "Cor", "Suavizar", "Forma" };
	static const char *smooth[SMOOTH_N] = { "N\xC3\xA3o", "Leve", "M\xC3\xA9" "dia", "Forte" };
	char s[16];
	if (menuStab) { menuDrawStab(buf); return; }
	for (int i = 0; i < 6; i++) menuLabel(buf, row[i], 18, MN_BODY_Y + i * MN_ROW + 5, UI_MUTED);

	float y = MN_BODY_Y + 1;
	menuButton(buf, SL_X, y, 124, 22, IC_PENCIL, toolBrush[eraser].name, false, false);
	menuButton(buf, 224, y, 82, 22, IC_FILL, "Balde", bucketMode, false);

	snprintf(s, sizeof s, "%d", brushR * 2);
	menuTrack(buf, 1, (brushR - 1) / (float)(MAX_R - 1), s);
	snprintf(s, sizeof s, "%d%%", opacity * 100 / 255);
	menuTrack(buf, 2, opacity / 255.0f, s);

	y = MN_BODY_Y + 3 * MN_ROW + 1;
	uiRound(SL_X, y, 38, 22, 6, UI_WHITE, 0.96f);
	C2D_DrawRectSolid(SL_X + 3, y + 3, 0.97f, 32, 16, c2d_of(brushRGB));
	menuButton(buf, 140, y, 28, 22, IC_DROPPER, NULL, dropper, false);
	for (int i = 0; i < 6; i++) {
		const float *w = swatch[quickSwatch[i]];
		C2D_DrawRectSolid(175 + i * 22, y + 1, 0.96f, 20, 20, UI_TRACK);
		C2D_DrawRectSolid(176 + i * 22, y + 2, 0.97f, 18, 18, c2d_of(hsv2rgb(w[0], w[1], w[2])));
	}

	y = MN_BODY_Y + 4 * MN_ROW + 1;
	for (int i = 0; i < SMOOTH_N; i++)
		menuButton(buf, SL_X + i * 41, y, 39, 22, IC_NONE, smooth[i], i == smoothing, false);
	menuButton(buf, 262, y, 44, 22, IC_NONE, "Mais", ropeLen || avgLen > 1, false);

	y = MN_BODY_Y + 5 * MN_ROW + 1;
	for (int i = 0; i < 3; i++)
		menuButton(buf, SL_X + i * 34, y, 32, 22, IC_RECT + i, NULL,
		           !areaMode && !bucketMode && tool == SH_RECT + i, false);
	// cheio ou so o contorno
	menuButton(buf, 200, y, 38, 22, shapeFilled ? IC_FILL : IC_RECT, NULL, false, false);
	menuButton(buf, 242, y, 64, 22, IC_NONE, "Sele\xC3\xA7\xC3\xA3o", areaMode, false);
}

static void menuDraw(C2D_TextBuf buf)
{
	static const char *tab[MT_N] = { "Ferramenta", "Camadas", "Criar", "Arquivo" };
	if (menuTab == MT_LAYERS) { layersDraw(buf); return; }
	C2D_DrawRectSolid(0, 0, 0.945f, SCR_W, SCR_H, UI_SCRIM);
	uiRound(MN_X, MN_Y, MN_W, MN_H, 12, UI_SURF, 0.955f);
	menuButton(buf, 14, MN_UNDO_Y, 144, 28, IC_UNDO, "Desfazer", false, undoPos == 0);
	menuButton(buf, 162, MN_UNDO_Y, 144, 28, IC_REDO, "Refazer", false, undoPos >= undoCount);
	for (int i = 0; i < MT_N; i++)
		menuButton(buf, 14 + i * 73, MN_TAB_Y, 71, 24, IC_NONE, tab[i], i == menuTab, false);

	if (menuTab == MT_TOOL) {
		menuDrawTool(buf);
	} else if (menuTab == MT_BUILD) {
		menuDrawBuild(buf);
	} else {
		menuButton(buf, 14, 90, 144, 68, IC_CHECK, "Salvar projeto", false, false);
		menuButton(buf, 162, 90, 144, 68, IC_COPY, "Exportar PNG", false, false);
		menuButton(buf, 14, 162, 144, 68, IC_NODES, "Exportar SVG", false, false);
		menuButton(buf, 162, 162, 144, 68, IC_BACK, "Voltar ao in\xC3\xAD" "cio", false, false);
	}
}

// ------------------------------------------------- barra da selecao

#define SB_Y 204

enum { SB_NODES, SB_STYLE, SB_FILL, SB_BELOW, SB_ABOVE, SB_UNGROUP, SB_LOCK, SB_DEL, SB_N };
enum { NB_SMOOTH, NB_INSERT, NB_DELETE, NB_CLOSE, NB_BACK, NB_N };

// A bolinha de girar, em pixels de tela: acima da caixa; sem espaco, abaixo ou
// dentro dela.
static void rotHandle(const float b[4], float *hx, float *hy)
{
	float top = (b[1] - vy) * vz, bottom = (b[3] - vy) * vz;
	*hx = ((b[0] + b[2]) / 2 - vx) * vz;
	*hy = top - 20 >= 8 ? top - 20 : bottom + 20 <= SB_Y - 8 ? bottom + 20 : top + 20;
}

static bool barShown(void)
{
	if (menuOpen || picker || shapeWin || elemOpen || drag || grabbed) return false;
	if (selPath < 0 || selPath >= layer[active].paths) return false;
	return selMode || nodeMode;
}

static bool barEnabled(int b)
{
	const Layer *L = &layer[active];
	const Path  *p = &L->path[selPath];
	if (nodeMode) {
		if (b == NB_BACK)   return true;
		if (b == NB_CLOSE)  return p->count > 2;
		if (nodeIdx < 0)    return false;
		if (b == NB_DELETE) return p->count > 2;
		if (b == NB_INSERT) return p->count < NODE_MAX;
		return true;
	}
	if (b == SB_UNGROUP) return p->group != 0;
	if (b == SB_FILL) {
		for (int i = 0; i < L->paths; i++)
			if (inUnit(L, i, selPath) && L->path[i].count > 2) return true;
		return false;
	}
	return true;
}

static void nodeBarPress(int b)
{
	Path *p = &layer[active].path[selPath];
	if (b == NB_BACK) { leaveNodes(); return; }
	if (!nodeUndoPush()) return;
	p = &layer[active].path[selPath];
	if (b == NB_SMOOTH) {
		pathToggleSmooth(p, nodeIdx);
	} else if (b == NB_INSERT) {               // no meio do trecho seguinte
		int s = nodeIdx < pathSegs(p) ? nodeIdx : pathSegs(p) - 1;
		if (pathSplit(p, s, 0.5f)) nodeIdx = s + 1;
	} else if (b == NB_DELETE) {
		pathDelete(p, nodeIdx);
		if (nodeIdx >= p->count) nodeIdx = p->count - 1;
	} else {
		p->closed = !p->closed;
	}
	if (nodeIdx >= 0) nodeCursorTo(p, nodeIdx);
	nodeEdited();
}

static void barPress(int x)
{
	Layer *L = &layer[active];
	int b = x / (SCR_W / (nodeMode ? NB_N : SB_N));
	if (!barEnabled(b)) return;
	if (nodeMode) { nodeBarPress(b); return; }

	static bool mark[PATHS_MAX];
	for (int i = 0; i < L->paths; i++) mark[i] = inUnit(L, i, selPath);
	fromShape = false;
	switch (b) {
	case SB_NODES: nodeEnter(-1); break;
	case SB_STYLE: panelOpenSel(selPath); picker = true; pickBack = false; break;
	case SB_FILL:
		if (unitUndoPush(selPath)) {
			bool fill = !(L->path[selPath].closed && L->path[selPath].filled);
			for (int i = 0; i < L->paths; i++) {
				if (!mark[i] || L->path[i].count <= 2) continue;
				L->path[i].filled = fill;
				if (fill) L->path[i].closed = true;
				else L->path[i].style &= ~PS_NOLINE;      // sem os dois, sumiria
			}
			bakeLayer(active);
		}
		break;
	case SB_BELOW:   selPath = unitMove(selPath, -1); break;
	case SB_ABOVE:   selPath = unitMove(selPath, 1); break;
	case SB_UNGROUP: pathsUngroup(mark); break;
	case SB_LOCK:    if (pathsLock(mark)) selPath = -1; break;    // some da selecao
	case SB_DEL:     unitDelete(selPath); selPath = -1; break;
	}
}

static void barDraw(C2D_TextBuf buf)
{
	static const char *sel[SB_N] = { "N\xC3\xB3s", "Cor", "Encher", "Descer", "Subir",
	                                 "Separar", "Travar", "Apagar" };
	static const u8 selIcon[SB_N] = { IC_NODES, IC_PALETTE, IC_FILL, IC_DOWN, IC_UP,
	                                  IC_UNGROUP, IC_LOCK, IC_TRASH };
	static const char *node[NB_N] = { "Canto/curva", "Inserir", "Apagar", "Abrir/fechar", "Voltar" };
	static const u8 nodeIcon[NB_N] = { IC_CURVE, IC_PLUS, IC_TRASH, IC_LOOP, IC_BACK };

	int n = nodeMode ? NB_N : SB_N;
	float w = (float)SCR_W / n;
	C2D_DrawRectSolid(0, SB_Y, 0.96f, SCR_W, SCR_H - SB_Y, UI_SURF);
	for (int i = 0; i < n; i++) {
		u32 fg = barEnabled(i) ? UI_TEXT : UI_TRACK;
		const char *name = nodeMode ? node[i] : sel[i];
		C2D_Text t;
		float tw = uiTextW(buf, &t, name, 0.38f);
		uiIcon(nodeMode ? nodeIcon[i] : selIcon[i], i * w + w / 2 - 7, SB_Y + 4, fg, 0.97f);
		uiText(&t, i * w + (w - tw) / 2, SB_Y + 21, 0.97f, 0.38f, fg);
	}
}

// -------------------------------------------- espessura do no (Circle Pad)

static int   padHeld, ringFrames;    // quadros com o pad de lado; anel visivel
static float padAcc;
static bool  padPushed;

// Um toque no pad muda 1 px; segurando, corre na proporcao do quanto empurra.
static void nodeWidthPad(int dx)
{
	Path *p = &layer[active].path[selPath];
	ringFrames = 45;
	if (padHeld++ == 0) { padAcc = dx > 0 ? 1 : -1; padPushed = false; }
	else if (padHeld > 15) padAcc += dx / 400.0f;
	int step = (int)padAcc;
	if (!step) return;
	padAcc -= step;
	float now = nodeWidth(p, nodeIdx), next = lrintf(now) + step;
	next = next < W_MIN ? W_MIN : next > W_MAX ? W_MAX : next;
	if (next == now) return;
	if (!padPushed) {                              // um passo por empurrao
		if (!nodeUndoPush()) return;
		p = &layer[active].path[selPath];
		padPushed = true;
	}
	nodeSetWidth(p, nodeIdx, next);
	nodeEdited();
}
