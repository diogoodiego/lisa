// Lista de elementos da camada vetorial (menu, aba Camadas): marcar, agrupar, separar,
// reordenar, bloquear e apagar. Incluido por main.c depois de home.h, que traz text().
#pragma once

#define EL_ROWS 5
#define EL_TOP  30       // primeira linha
#define EL_STEP 34
#define EL_BAR  202      // barra de acoes
#define EL_BTN  53
#define EL_THUMB_MAX 12  // um grupo enorme nao estoura a fila da GPU

// Arrastar uma linha para outro lugar, nas listas de camadas e de elementos.
#define DRAG_SLOP 8      // menos que isso ainda e um toque
#define DRAG_WAIT 12     // quadros entre as rolagens na beirada

static int  rowFrom = -1, rowTo, rowY0, rowY, rowWait;
static bool rowMoved;

static void rowGrab(int row, int y)
{
	rowFrom = rowTo = row;
	rowY0 = rowY = y;
	rowWait = 0;
	rowMoved = false;
}

// A caneta andou: acha o destino e rola a lista na beirada.
static void rowDrag(int y, int top, int step, int rows, int n, int *scroll)
{
	rowY = y;
	if (abs(y - rowY0) > DRAG_SLOP) rowMoved = true;
	if (!rowMoved) return;
	int d = y < top + step / 2 ? -1 : y >= top + rows * step - step / 2 ? 1 : 0;
	if (!d) rowWait = 0;
	else if (++rowWait >= DRAG_WAIT && *scroll + d >= 0 && *scroll + d <= n - rows) {
		*scroll += d;
		rowWait = 0;
	}
	int r = y < top ? 0 : (y - top) / step;
	rowTo = *scroll + (r < rows ? r : rows - 1);
	if (rowTo >= n) rowTo = n - 1;
}

// Onde a linha vai cair.
static void rowMark(int top, int step, int rows, int scroll, float z)
{
	if (rowFrom < 0 || !rowMoved || rowTo == rowFrom) return;
	int r = rowTo - scroll + (rowTo > rowFrom);
	if (r >= 0 && r <= rows) C2D_DrawRectSolid(4, top + r * step - 1, z, 284, 3, UI_ACCENT);
}

// Uma linha por unidade (caminho solto ou grupo), de cima para baixo. O
// indice guardado e o do primeiro caminho dela.
static u16  elUnit[PATHS_MAX];
static int  elN, elSel, elScroll;
static bool elMark[PATHS_MAX];       // por caminho
static bool elAgain;                 // tocou na linha que ja tinha o foco

// Refaz as linhas, poe o foco na unidade do caminho `focus` e limpa as marcas.
static void elemRebuild(int focus)
{
	const Layer *L = &layer[active];
	elN = 0;
	memset(elMark, 0, sizeof elMark);
	for (int i = L->paths - 1; i >= 0; ) {
		int a, b;
		unitRange(L, i, &a, &b);
		if (focus >= a && focus < b) elSel = elN;
		elUnit[elN++] = a;
		i = a - 1;
	}
	if (elSel >= elN) elSel = elN - 1;
	if (elSel < 0) elSel = 0;
	if (elSel < elScroll) elScroll = elSel;
	if (elSel >= elScroll + EL_ROWS) elScroll = elSel - EL_ROWS + 1;
	if (elScroll > elN - EL_ROWS) elScroll = elN - EL_ROWS;
	if (elScroll < 0) elScroll = 0;
}

// Abre a partir de qualquer ferramenta; entra no mover, que e onde a selecao
// feita na lista continua valendo.
static void elemShow(void)
{
	if (nodeMode) { nodeMode = false; selMode = true; nodeIdx = -1; bakeLayer(active); }
	if (!selMode) moveEnter();
	fromShape = false;
	elemOpen = true;
	grabbed = GRAB_NONE;
	armed = hand = rot = false;
	retap = rz = -1;
	elSel = elScroll = 0;
	rowFrom = -1;
	elemRebuild(selPath);
}

static void elemClose(void)
{
	Layer *L = &layer[active];
	elemOpen = false;
	selPath = elN ? elUnit[elSel] : -1;
	if (selPath >= 0 && (layerShut(active) || L->path[selPath].locked)) selPath = -1;
	if (selPath >= 0) {                // a vista ampliada vai ate o escolhido
		float b[4];
		unitBBox(L, selPath, b);
		curX = fminf(fmaxf((b[0] + b[2]) / 2, 0), CANVAS_W - 1);
		curY = fminf(fmaxf((b[1] + b[3]) / 2, 0), CANVAS_H - 1);
		if (curX < vx || curX > vx + SCR_W / vz || curY < vy || curY > vy + SCR_H / vz) {
			vx = curX - SCR_W / vz / 2;
			vy = curY - SCR_H / vz / 2;
			viewClamp();
		}
	}
}

static bool elemMarked(int row)
{
	return elMark[elUnit[row]];
}

static void elemToggle(int row)
{
	const Layer *L = &layer[active];
	int a, b;
	unitRange(L, elUnit[row], &a, &b);
	bool on = !elMark[a];
	for (int i = a; i < b; i++) elMark[i] = on;
}

// As acoes valem para os marcados; sem nenhum, para a linha em foco.
static void elemTargets(bool *mark)
{
	const Layer *L = &layer[active];
	bool any = false;
	for (int i = 0; i < L->paths; i++) any = any || elMark[i];
	for (int i = 0; i < L->paths; i++)
		mark[i] = any ? elMark[i] : inUnit(L, i, elUnit[elSel]);
}

enum { EA_GROUP, EA_UNGROUP, EA_UP, EA_DOWN, EA_LOCK, EA_DELETE, EA_N };

static void elemAction(int act)
{
	static bool mark[PATHS_MAX];
	const Layer *L = &layer[active];
	if (!elN) return;
	if (layerShut(active)) { lockWarn(L->hidden ? "Camada oculta" : "Camada bloqueada"); return; }
	int  focus = elUnit[elSel];
	bool ok = true;

	if (act == EA_UP || act == EA_DOWN) {
		if (L->path[focus].locked) { lockWarn("Elemento bloqueado"); return; }
		focus = unitMove(focus, act == EA_UP ? 1 : -1);
	} else {
		elemTargets(mark);
		bool locked = false, loose = false;
		for (int i = 0; i < L->paths; i++)
			if (mark[i]) { locked = locked || L->path[i].locked; loose = loose || !L->path[i].locked; }

		if (act == EA_LOCK) {
			ok = pathsLock(mark);
		} else if (act == EA_DELETE && loose) {
			for (int i = 0; i < L->paths; i++)     // o bloqueado fica
				if (L->path[i].locked) mark[i] = false;
			pathsDelete(mark);
			focus = -1;                // o foco fica na mesma altura
		} else if (locked) {
			lockWarn("Elemento bloqueado");
			return;
		} else if (act == EA_GROUP) {
			int at = pathsGroup(mark);
			ok = at >= 0;
			if (ok) focus = at;
		} else {
			ok = pathsUngroup(mark);
		}
	}
	if (!ok) { flashOk = false; flashFrames = 60; return; }
	elemRebuild(focus);
}

// Anda uma pagina; o foco vai junto, para a acao nunca cair no que nao se ve.
static void elemScrollBy(int d)
{
	elScroll += d * (EL_ROWS - 1);
	if (elScroll > elN - EL_ROWS) elScroll = elN - EL_ROWS;
	if (elScroll < 0) elScroll = 0;
	if (elSel < elScroll) elSel = elScroll;
	if (elSel >= elScroll + EL_ROWS) elSel = elScroll + EL_ROWS - 1;
}

// Soltou a linha: ou muda de lugar, ou era so um toque.
static void elemDrop(void)
{
	const Layer *L = &layer[active];
	int from = rowFrom;
	rowFrom = -1;
	if (!rowMoved) {
		if (elAgain) elemClose();                  // tocar de novo escolhe
	} else if (rowTo != from) {
		int focus = elUnit[from];
		if (layerShut(active))          lockWarn(L->hidden ? "Camada oculta" : "Camada bloqueada");
		else if (L->path[focus].locked) lockWarn("Elemento bloqueado");
		else                            elemRebuild(unitPlace(focus, elUnit[rowTo]));
	}
}

static void elemInput(u32 kDown, u32 kHeld)
{
	touchPosition t;
	if (rowFrom >= 0) {
		if (!(kHeld & KEY_TOUCH)) { elemDrop(); return; }
		hidTouchRead(&t);
		rowDrag(t.py, EL_TOP, EL_STEP, EL_ROWS, elN, &elScroll);
		return;
	}
	if (elSel < elScroll) elScroll = elSel;
	if (elSel >= elScroll + EL_ROWS) elScroll = elSel - EL_ROWS + 1;
	if (!(kDown & KEY_TOUCH)) return;
	hidTouchRead(&t);
	if (t.py >= EL_BAR) {
		elemAction(t.px / EL_BTN < EA_N ? t.px / EL_BTN : EA_N - 1);
	} else if (t.py < EL_TOP) {
		if (t.px >= 282)      elemClose();
		else if (t.px >= 246) opToggle(active, LF_LOCKED);
		else if (t.px >= 210) elemScrollBy(1);
		else if (t.px >= 174) elemScrollBy(-1);
	} else {
		int row = elScroll + (t.py - EL_TOP) / EL_STEP;
		if (row >= elN || row >= elScroll + EL_ROWS) return;
		if (t.px < 40) {
			elemToggle(row);                          // a caixinha marca
		} else if (t.px >= 282) {                     // o cadeado da linha
			static bool mark[PATHS_MAX];
			const Layer *L = &layer[active];
			for (int i = 0; i < L->paths; i++) mark[i] = inUnit(L, i, elUnit[row]);
			if (layerShut(active)) lockWarn("Camada fechada");
			else                   pathsLock(mark);
		} else {
			elAgain = row == elSel;
			elSel = row;
			rowGrab(row, t.py);
		}
	}
}

// Miniatura da unidade num quadro branco de 34x28.
static void elemThumb(const Layer *L, int first, float x, float y)
{
	int a, e;
	unitRange(L, first, &a, &e);
	float b[4];
	unitBBox(L, first, b);
	float w = b[2] - b[0] + 4, h = b[3] - b[1] + 4;
	float sc = fminf(fminf(30.0f / w, 24.0f / h), 1.0f);
	float rw = 30 / sc, rh = 24 / sc;
	C2D_DrawRectSolid(x, y, 0.3f, 34, 28, UI_WHITE);
	for (int i = a, len; i < e && i < a + EL_THUMB_MAX; i += len) {
		len = runLen(L->path, L->paths, i);
		float rx = (b[0] + b[2]) / 2 - rw / 2, ry = (b[1] + b[3]) / 2 - rh / 2;
		if (len > 1 || L->path[i].style) {
			drawRunVector(&L->path[i], len, x + 2, y + 2, rx, ry, rw, rh, sc, 0.4f);
			continue;
		}
		Path p = L->path[i];                     // mesma forma, traco visivel
		float min = 1.8f / sc;
		if (p.width < min) p.width = min > 255 ? 255 : (u8)min;
		drawPathVector(&p, x + 2, y + 2, rx, ry, rw, rh, sc, 0.4f);
	}
}

static void elemDraw(C2D_TextBuf buf)
{
	const Layer *L = &layer[active];
	char s[32];
	C2D_DrawRectSolid(0, 0, 0.05f, SCR_W, SCR_H, UI_BG);
	snprintf(s, sizeof s, "Camada %d: elementos", active + 1);
	text(buf, s, 10, 7, 0.2f, UI_TEXT);
	if (elN > EL_ROWS) {
		uiRound(176, 4, 32, 22, 6, UI_SURF2, 0.1f);
		uiIcon(IC_UP, 185, 8, elScroll ? UI_TEXT : UI_TRACK, 0.2f);
		uiRound(212, 4, 32, 22, 6, UI_SURF2, 0.1f);
		uiIcon(IC_DOWN, 221, 8, elScroll < elN - EL_ROWS ? UI_TEXT : UI_TRACK, 0.2f);
	}
	uiRound(284, 4, 30, 22, 6, UI_SURF2, 0.1f);
	uiIcon(IC_BACK, 292, 8, UI_TEXT, 0.2f);
	// o cadeado da camada
	uiRound(250, 4, 30, 22, 6, L->locked ? UI_TEXT : UI_SURF2, 0.1f);
	uiIcon(L->locked ? IC_LOCK : IC_UNLOCK, 258, 8, L->locked ? UI_BG : UI_TEXT, 0.2f);

	if (!elN) text(buf, "Nenhum elemento", 98, 100, 0.2f, UI_MUTED);
	for (int r = 0; r < EL_ROWS && elScroll + r < elN; r++) {
		int   row = elScroll + r, a, e;
		float y = EL_TOP + r * EL_STEP;
		bool  on = row == elSel || (rowMoved && row == rowFrom);
		unitRange(L, elUnit[row], &a, &e);
		uiRound(4, y + 1, 312, EL_STEP - 2, 8, on ? UI_SURF2 : UI_SURF, 0.1f);
		uiRound(12, y + 9, 16, 16, 4, elemMarked(row) ? UI_TEXT : UI_TRACK, 0.2f);
		if (elemMarked(row)) uiIcon(IC_CHECK, 13, y + 10, UI_BG, 0.3f);
		elemThumb(L, a, 40, y + 3);
		if (L->path[a].group) snprintf(s, sizeof s, "Grupo de %d", e - a);
		else                  snprintf(s, sizeof s, "Elemento %d", a + 1);
		text(buf, s, 84, y + 8, 0.2f, on ? UI_TEXT : UI_MUTED);
		if (L->path[a].group) uiIcon(IC_GROUP, 262, y + 10, UI_MUTED, 0.3f);
		bool lk = L->path[a].locked;
		uiRound(286, y + 5, 26, 24, 6, lk ? UI_TEXT : UI_TRACK, 0.2f);
		uiIcon(lk ? IC_LOCK : IC_UNLOCK, 292, y + 10, lk ? UI_BG : UI_MUTED, 0.3f);
	}
	rowMark(EL_TOP, EL_STEP, EL_ROWS, elScroll, 0.5f);
	// onde a lista esta, quando nao cabe inteira
	if (elN > EL_ROWS) {
		float h = (float)EL_ROWS * EL_STEP;
		C2D_DrawRectSolid(317, EL_TOP + h * elScroll / elN, 0.3f, 3, h * EL_ROWS / elN, UI_MUTED);
	}

	// o botao do cadeado diz o que vai fazer com o alvo
	static bool mark[PATHS_MAX];
	bool unlock = elN > 0;
	if (elN) elemTargets(mark);
	for (int i = 0; elN && i < L->paths; i++)
		if (mark[i] && !L->path[i].locked) unlock = false;
	const char *name[EA_N] = { "Agrupar", "Separar", "Subir", "Descer",
	                           unlock ? "Liberar" : "Bloquear", "Apagar" };
	const u8    icon[EA_N] = { IC_GROUP, IC_UNGROUP, IC_ORDER, IC_LAYERS,
	                           unlock ? IC_UNLOCK : IC_LOCK, IC_TRASH };
	C2D_DrawRectSolid(0, EL_BAR, 0.1f, SCR_W, SCR_H - EL_BAR, UI_SURF);
	for (int i = 0; i < EA_N; i++) {
		C2D_Text t;
		float w = uiTextW(buf, &t, name[i], 0.4f);
		uiIcon(icon[i], i * EL_BTN + (EL_BTN - 14) / 2, EL_BAR + 5, UI_TEXT, 0.3f);
		uiText(&t, i * EL_BTN + (EL_BTN - w) / 2, EL_BAR + 22, 0.3f, 0.4f, UI_MUTED);
	}
	if (flashFrames > 0 && !flashOk) C2D_DrawRectSolid(222, 11, 0.5f, 18, 8, UI_BAD);
}

// Na tela de cima: caixa em volta do que esta em foco e do que esta marcado.
static void elemDrawTop(float k)
{
	const Layer *L = &layer[active];
	for (int row = 0; row < elN; row++) {
		if (row != elSel && !elemMarked(row)) continue;
		float b[4];
		unitBBox(L, elUnit[row], b);
		box(b[0] * k, b[1] * k, (b[2] - b[0]) * k, (b[3] - b[1]) * k,
		    row == elSel ? UI_ACCENT : UI_OK, 0.45f);
	}
}
