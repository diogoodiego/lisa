// A camada de referencia na tela: escolher imagens do cartao e po-las no canvas.
// Arrastar move, os cantos redimensionam e a bolinha gira; a barra de baixo faz
// o resto. O modelo esta em refs.h e as operacoes em ops.h.
//
// Incluido por main.c depois de construir.h.

#pragma once
#include <sys/stat.h>

#define RF_REACH 11             // px de tela para pegar um canto ou a bolinha
#define RF_KNOB  18             // a bolinha acima da borda de cima

enum { RB_ADD, RB_REMOVE, RB_FLIP, RB_RAISE, RB_FADE, RB_DONE, RB_N };
enum { RG_NONE, RG_PRESS, RG_MOVE, RG_SCALE, RG_ROTATE, RG_PAN };

static int     refSel = -1, refGrab, refBack = -1;
static bool    refChanged;
static RefItem refStart;
static float   refFromX, refFromY;
static int     refDownX, refDownY, refLastX, refLastY;

// ------------------------------------------------------- escolher a imagem

#define RP_MAX  64
#define RP_ROWS 6
#define RP_TOP  30
#define RP_STEP 28

static bool     rpOpen;
static char     rpName[RP_MAX][REF_NAME + 1];
static int      rpN, rpTop, rpSel = -1;
static RefPic  *rpPic;          // a escolhida, ja lida
static RefImage rpShow;         // e na textura da previa

static int rpCompare(const void *a, const void *b) { return strcasecmp(a, b); }

static void rpScan(void)
{
	rpN = 0;
	struct stat st;
	if (!stat(IMG_ROOT "referencia.png", &st)) strcpy(rpName[rpN++], "referencia.png");
	mkdir(IMG_ROOT "referencias", 0777);       // para a pasta estar la quando procurarem
	DIR *d = opendir(IMG_ROOT "referencias");
	if (!d) return;
	for (struct dirent *e; rpN < RP_MAX && (e = readdir(d));) {
		size_t n = strlen(e->d_name);
		if (e->d_name[0] == '.' || n + 12 > REF_NAME || !imgKnown(e->d_name)) continue;
		memcpy(rpName[rpN], "referencias/", 12);
		memcpy(rpName[rpN] + 12, e->d_name, n + 1);
		rpN++;
	}
	closedir(d);
	qsort(rpName, rpN, sizeof rpName[0], rpCompare);
}

static void rpClose(void)
{
	rpOpen = false;
	refPicDrop(rpPic);
	rpPic = NULL;
	rpShow.ok = false;
	rpSel = -1;
}

static void rpList(void)
{
	rpClose();
	if (refTotal() >= REF_MAX) { lockWarn("Limite de 8 imagens"); return; }
	rpScan();
	rpTop = 0;
	rpOpen = true;
}

static void rpChoose(int i)
{
	refPicDrop(rpPic);
	rpSel = i;
	rpShow.ok = false;
	busyDraw();
	rpPic = refPicOpen(rpName[i], 0, 0);
	if (!rpPic) lockWarn("N\xC3\xA3o consegui abrir a imagem");
	else        refUpload(&rpShow, rpPic->px, rpPic->w, rpPic->h);
}

static void rpAdd(void)
{
	if (!rpPic) return;
	float x = fminf(fmaxf(vx + SCR_W / vz / 2, 0), CANVAS_W);
	float y = fminf(fmaxf(vy + SB_Y / vz / 2, 0), CANVAS_H);
	const char *err = opRefAdd(active, rpPic, x, y);
	if (err) { lockWarn(err); return; }
	refSel = layer[active].refs - 1;
	rpClose();
}

static void rpInput(u32 kDown, u32 kHeld)
{
	(void)kHeld;
	if (!(kDown & KEY_TOUCH)) return;
	touchPosition t;
	hidTouchRead(&t);
	swallow = true;
	if (t.py < RP_TOP) {
		if (t.px >= 250) buildBack();
		return;
	}
	if (t.py >= SB_Y) { rpAdd(); return; }
	if (t.px >= 292) {
		rpTop += t.py < RP_TOP + RP_ROWS * RP_STEP / 2 ? -RP_ROWS : RP_ROWS;
		if (rpTop > rpN - RP_ROWS) rpTop = rpN - RP_ROWS;
		if (rpTop < 0) rpTop = 0;
		return;
	}
	int i = rpTop + (t.py - RP_TOP) / RP_STEP;
	if (i >= rpN) return;
	if (i == rpSel && rpPic) rpAdd();       // tocar de novo poe no desenho
	else                     rpChoose(i);
}

static const char *rpLabel(int i)
{
	return strncmp(rpName[i], "referencias/", 12) ? rpName[i] : rpName[i] + 12;
}

static void rpDraw(C2D_TextBuf buf)
{
	C2D_DrawRectSolid(0, 0, 0.955f, SCR_W, SCR_H, UI_BG);
	menuLabel(buf, "Escolha a imagem", 10, 8, UI_TEXT);
	menuButton(buf, 252, 3, 66, 24, IC_BACK, "Voltar", false, false);
	if (!rpN) {
		menuLabel(buf, "Copie imagens PNG ou JPG para", 20, 90, UI_TEXT);
		menuLabel(buf, "sdmc:/3dsilu/referencias/", 20, 110, UI_MUTED);
	}
	for (int r = 0; r < RP_ROWS && rpTop + r < rpN; r++) {
		int   i = rpTop + r;
		float y = RP_TOP + r * RP_STEP;
		uiRound(2, y + 1, 288, RP_STEP - 2, 6, i == rpSel ? UI_SURF2 : UI_SURF, 0.958f);
		clText(buf, rpLabel(i), 10, y + 7, 0.45f, 272, i == rpSel ? UI_TEXT : UI_MUTED);
	}
	if (rpN > RP_ROWS) {
		menuButton(buf, 293, RP_TOP + 1, 25, 82, IC_UP, NULL, false, !rpTop);
		menuButton(buf, 293, RP_TOP + 85, 25, 82, IC_DOWN, NULL, false, rpTop >= rpN - RP_ROWS);
	}
	menuButton(buf, 2, SB_Y + 3, SCR_W - 4, SCR_H - SB_Y - 6, IC_PLUS, "Adicionar ao desenho",
	           rpPic != NULL, !rpPic);
}

// A tela de cima enquanto se escolhe.
static void rpDrawTop(C2D_TextBuf buf)
{
	if (rpShow.ok) refDraw(&rpShow, 4.0f, 4.0f, 392.0f, 192.0f);
	else           menuLabel(buf, "Toque num nome para ver a imagem", 80, 90, UI_MUTED);
}

// ------------------------------------------------------------ ajustar

static void refDragEnd(void)
{
	if (refChanged && layer[active].kind == LK_REF) refBake(active, true);
	refChanged = false;
}

// A camada de referencia do desenho, criada se nao houver, com a lista de
// imagens aberta quando ela esta vazia.
static void refEnter(void)
{
	buildBegin();
	int back = active, li = layer[active].kind == LK_REF ? active : -1;
	for (int i = doc.n - 1; li < 0 && i >= 0; i--)
		if (layer[i].kind == LK_REF) li = i;
	if (li < 0) {
		const char *err = opNewRef();
		if (err) { lockWarn(err); return; }
		li = 0;
		back++;                       // a nova entrou embaixo
	}
	if (layer[li].locked || layer[li].hidden) {
		lockWarn(layer[li].hidden ? OP_HIDDEN : OP_LOCKED);
		return;
	}
	setActive(li);
	refBack = back;
	buildMode = BM_REF;
	refSel = layer[li].refs - 1;
	refGrab = RG_NONE;
	refChanged = false;
	if (!layer[li].refs) rpList();
}

// Volta para a camada em que se desenhava.
static void refLeave(void)
{
	rpClose();
	refDragEnd();
	buildMode = BM_NONE;
	refGrab = RG_NONE;
	refSel = -1;
	int back = refBack;
	if (back < 0 || back >= doc.n || layer[back].kind == LK_REF)
		for (back = doc.n - 1; back >= 0 && layer[back].kind == LK_REF; back--) {}
	if (back >= 0) setActive(back);
}

// Onde ficam, na tela, os cantos e a bolinha de girar.
static void refScreen(const RefItem *it, float x[4], float y[4], float *kx, float *ky)
{
	refCorners(it, x, y);
	for (int i = 0; i < 4; i++) {
		x[i] = (x[i] - vx) * vz;
		y[i] = (y[i] - vy) * vz;
	}
	*kx = (x[0] + x[1]) / 2 + sinf(it->angle) * RF_KNOB;
	*ky = (y[0] + y[1]) / 2 - cosf(it->angle) * RF_KNOB;
}

static bool refNear(float x, float y, int px, int py)
{
	return (x - px) * (x - px) + (y - py) * (y - py) <= RF_REACH * RF_REACH;
}

static void refButton(int b)
{
	const char *err = NULL;
	switch (b) {
	case RB_ADD:    rpList(); return;
	case RB_REMOVE:
		err = opRefRemove(active, refSel);
		refSel = layer[active].refs - 1;
		break;
	case RB_FLIP:   err = opRefFlip(active, refSel); break;
	case RB_RAISE:
		if (refSel < 0) return;
		err = opRefRaise(active, refSel);
		if (!err) refSel = layer[active].refs - 1;
		break;
	case RB_FADE: {
		// 100, 75, 50 e 25%: para desenhar por cima
		LayerAttr a = layerAttr(&layer[active]);
		a.opacity = a.opacity > 191 ? 191 : a.opacity > 128 ? 128 : a.opacity > 64 ? 64 : 255;
		bool tl = tlPending;
		err = opAttr(active, &a);
		tlPending = tl;
		break;
	}
	default:        refLeave(); return;
	}
	if (err) lockWarn(err);
}

static void refInput(u32 kDown, u32 kHeld)
{
	if (rpOpen) { rpInput(kDown, kHeld); return; }
	if (layer[active].kind != LK_REF) { refLeave(); return; }
	Layer *L = &layer[active];
	if (refSel >= L->refs) refSel = L->refs - 1;
	if (!(kHeld & KEY_TOUCH)) {
		refDragEnd();
		refGrab = RG_NONE;
		return;
	}
	touchPosition t;
	hidTouchRead(&t);
	if (kDown & KEY_TOUCH) {
		refGrab = RG_NONE;
		if (t.py >= SB_Y) {
			refButton(t.px / (SCR_W / RB_N));
			swallow = true;
			return;
		}
		refGrab = RG_PRESS;       // como no pincel, a primeira amostra e descartada
		return;
	}
	float x = vx + t.px / vz, y = vy + t.py / vz;
	if (refGrab == RG_PRESS) {
		refFromX = x; refFromY = y;
		refDownX = refLastX = t.px;
		refDownY = refLastY = t.py;
		refGrab = RG_NONE;
		if (refSel >= 0) {
			float sx[4], sy[4], kx, ky;
			refScreen(&L->ref[refSel], sx, sy, &kx, &ky);
			if (refNear(kx, ky, t.px, t.py)) refGrab = RG_ROTATE;
			for (int i = 0; !refGrab && i < 4; i++)
				if (refNear(sx[i], sy[i], t.px, t.py)) refGrab = RG_SCALE;
		}
		if (!refGrab) {
			refSel = refHit(L->ref, L->refs, x, y);
			refGrab = refSel >= 0 ? RG_MOVE : RG_PAN;
		}
		if (refSel >= 0) refStart = L->ref[refSel];
		return;
	}
	if (refGrab == RG_PAN) {                  // fora das imagens: anda pela vista
		vx -= (t.px - refLastX) / vz;
		vy -= (t.py - refLastY) / vz;
		viewClamp();
		refLastX = t.px; refLastY = t.py;
		return;
	}
	if (refGrab < RG_MOVE || refSel < 0) return;
	if (!refChanged) {
		if (abs(t.px - refDownX) + abs(t.py - refDownY) < 4) return;     // so um toque
		if (!undoRefPush(active, 0)) { refGrab = RG_NONE; return; }
		refChanged = true;
	}
	RefItem *it = &L->ref[refSel], was = *it;
	if (refGrab == RG_MOVE) {
		it->x = fminf(fmaxf(refStart.x + x - refFromX, -2000), 2000);
		it->y = fminf(fmaxf(refStart.y + y - refFromY, -2000), 2000);
	} else if (refGrab == RG_SCALE) {
		float from = hypotf(refFromX - refStart.x, refFromY - refStart.y);
		float now = hypotf(x - refStart.x, y - refStart.y);
		if (from > 0.5f)
			it->scale = fminf(fmaxf(refStart.scale * now / from, REF_SCALE_MIN), REF_SCALE_MAX);
	} else {
		float a = refStart.angle + atan2f(y - refStart.y, x - refStart.x) -
		          atan2f(refFromY - refStart.y, refFromX - refStart.x);
		if (kHeld & KEY_R) {
			const float step = 3.14159265f / 12;
			a = roundf(a / step) * step;
		}
		it->angle = remainderf(a, 2 * 3.14159265f);
	}
	if (memcmp(&was, it, sizeof was)) {
		refBake(active, false);
		projDirty = true;
	}
}

// As caixas das imagens e a barra de baixo.
static void refDrawUI(C2D_TextBuf buf)
{
	if (rpOpen) { rpDraw(buf); return; }
	if (layer[active].kind != LK_REF) return;
	const Layer *L = &layer[active];
	for (int i = 0; i < L->refs; i++) {
		float x[4], y[4], kx, ky;
		refScreen(&L->ref[i], x, y, &kx, &ky);
		bool on = i == refSel;
		u32 c = on ? UI_ACCENT : UI_MUTED;
		for (int k = 0; k < 4; k++)
			C2D_DrawLine(x[k], y[k], c, x[(k + 1) % 4], y[(k + 1) % 4], c, on ? 1.5f : 1.0f, 0.9f);
		if (!on) continue;
		for (int k = 0; k < 4; k++) {
			C2D_DrawRectSolid(x[k] - 4, y[k] - 4, 0.91f, 8, 8, UI_ACCENT);
			C2D_DrawRectSolid(x[k] - 2.5f, y[k] - 2.5f, 0.92f, 5, 5, UI_WHITE);
		}
		C2D_DrawLine((x[0] + x[1]) / 2, (y[0] + y[1]) / 2, UI_ACCENT, kx, ky, UI_ACCENT, 1.0f, 0.9f);
		C2D_DrawCircleSolid(kx, ky, 0.91f, 6.0f, UI_ACCENT);
		C2D_DrawCircleSolid(kx, ky, 0.92f, 3.5f, UI_WHITE);
	}

	char fade[8];
	snprintf(fade, sizeof fade, "%d%%", (L->opacity * 100 + 127) / 255);
	const char *name[RB_N] = { "Adicionar", "Remover", "Espelhar", "P/ cima", fade, "Concluir" };
	static const u8 icon[RB_N] = { IC_PLUS, IC_TRASH, IC_PREVNEXT, IC_UP, IC_EYE, IC_CHECK };
	float w = (float)SCR_W / RB_N;
	C2D_DrawRectSolid(0, SB_Y, 0.96f, SCR_W, SCR_H - SB_Y, UI_SURF);
	for (int i = 0; i < RB_N; i++) {
		bool off = (i == RB_REMOVE || i == RB_FLIP || i == RB_RAISE) && refSel < 0;
		u32 fg = off ? UI_TRACK : UI_TEXT;
		C2D_Text t;
		float tw = uiTextW(buf, &t, name[i], 0.38f);
		uiIcon(icon[i], i * w + w / 2 - 7, SB_Y + 4, fg, 0.97f);
		uiText(&t, i * w + (w - tw) / 2, SB_Y + 21, 0.97f, 0.38f, fg);
	}
}
