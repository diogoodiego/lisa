// As ferramentas de construcao na tela: forma automatica (segurar o traco),
// caneta de nos, texto, o desenho das guias, a tela de ajusta-las e a aba
// "Criar" do menu. As contas estao em guias.h, forma.h, texto.h e construcao.h.
//
// Incluido por main.c depois de balde.h.

#pragma once
#include <dirent.h>
#include <strings.h>

static void buildBegin(void), buildBack(void);
static void refInput(u32 kDown, u32 kHeld);
static bool rpOpen;

// Poe o desenho como mudado para as guias irem para o arquivo.
static void guidesTouched(void) { projDirty = true; }

// ------------------------------------------------------- forma automatica
//
// Segurar a caneta parada no fim do traco: o que foi desenhado some e entra a
// forma reconhecida, que gira e cresce com a caneta ate ela sair.

#define QS_HOLD  ((u64)SYSCLOCK_ARM11 * 2 / 5)      // 0,4 s
#define QS_STILL 4                                  // px de tela de tremor

static Quick qsShape;
static bool  qsLive, qsRegular;
static float qsPX, qsPY, qsNX, qsNY;       // a caneta ao reconhecer e agora
static int   qsX, qsY;                     // onde ela parou
static u64   qsSince;                      // desde quando; 0 = ja tentou

static void quickStart(int x, int y)
{
	qsLive = false;
	qsX = x; qsY = y;
	qsSince = svcGetSystemTick();
}

static bool quickCurrent(Path *p)
{
	if (!quickPath(&qsShape, qsRegular, qsPX, qsPY, qsNX, qsNY, (u8)(brushR * 2),
	               (maskEdit ? 0x808080 : brushRGB) | ((u32)(255 - opacity) << 24), p)) return false;
	// as formas de quinas encaixam na grade
	if (qsShape.kind != QS_ELLIPSE && qsShape.kind != QS_ARC) guideSnapNodes(&guides, p);
	p->filled = shapeFilled && p->closed;
	return true;
}

// Chamar a cada quadro do traco, com a caneta em (x, y) da tela.
static void quickWatch(int x, int y)
{
	if (abs(x - qsX) > QS_STILL || abs(y - qsY) > QS_STILL) {
		quickStart(x, y);
		return;
	}
	if (!quickShapes || !qsSince || eraser || toolBrush[0].mix ||
	    svcGetSystemTick() - qsSince < QS_HOLD) return;
	qsSince = 0;
	if (!quickFind(sampX, sampY, sampN, &qsShape)) return;

	// desfaz o traco cru; o passo do desfazer continua o mesmo
	Layer *L = &layer[active];
	size_t n = (size_t)CANVAS_W * CANVAS_H;
	stroking = false;
	paintSymN = 1;
	if (maskEdit && L->mask)         memcpy(L->mask, pixBefore, n);
	else if (L->kind == LK_RASTER)   memcpy(L->px, pixBefore, n * 4);
	else                             bakeLayer(active);
	docDirtyAll();
	qsPX = qsNX = vx + x / vz;
	qsPY = qsNY = vy + y / vz;
	qsLive = true;
	qsRegular = false;
}

static void quickMove(int x, int y, bool regular)
{
	qsNX = vx + x / vz;
	qsNY = vy + y / vz;
	qsRegular = regular;
}

static void quickCommit(void)
{
	Path p;
	qsLive = false;
	if (!quickCurrent(&p)) return;
	Brush sb = shapeBrush();
	placePath(&p, &sb);
}

// ------------------------------------------------------- previa na tela

// Um caminho ainda fora do desenho, com as copias da simetria. (ox, oy) e onde
// cai o canvas (0,0) e `sc` a escala; so o retangulo (x0,y0)-(x1,y1) aparece.
static void previewDraw(const Path *p, float x0, float y0, float x1, float y1,
                        float ox, float oy, float sc, float z)
{
	Aff sym[SYM_MAX];
	int n = symBuild(&guides, sym);
	for (int k = 0; k < n; k++) {
		Path q;
		if (!pathMapped(&q, p, &sym[k])) continue;
		drawPathVector(&q, ox + x0 * sc, oy + y0 * sc, x0, y0, x1 - x0, y1 - y0, sc, z);
		pathFree(&q);
	}
}

// ---------------------------------------------------------------- guias

// Recorta o segmento ao retangulo (Liang-Barsky).
static bool clipSeg(float *ax, float *ay, float *bx, float *by,
                    float x0, float y0, float x1, float y1)
{
	float dx = *bx - *ax, dy = *by - *ay, t0 = 0, t1 = 1;
	const float p[4] = { -dx, dx, -dy, dy };
	const float q[4] = { *ax - x0, x1 - *ax, *ay - y0, y1 - *ay };
	for (int i = 0; i < 4; i++) {
		if (p[i] == 0) {
			if (q[i] < 0) return false;
			continue;
		}
		float t = q[i] / p[i];
		if (p[i] < 0) { if (t > t0) t0 = t; }
		else          { if (t < t1) t1 = t; }
	}
	if (t0 > t1) return false;
	*bx = *ax + dx * t1; *by = *ay + dy * t1;
	*ax += dx * t0;      *ay += dy * t0;
	return true;
}

typedef struct { float ox, oy, sc, x0, y0, x1, y1, z; } GuideView;

static void guideLine(const GuideView *v, float ax, float ay, float bx, float by, u32 c)
{
	if (!clipSeg(&ax, &ay, &bx, &by, v->x0, v->y0, v->x1, v->y1)) return;
	C2D_DrawLine(v->ox + ax * v->sc, v->oy + ay * v->sc, c,
	             v->ox + bx * v->sc, v->oy + by * v->sc, c, 1.0f, v->z);
}

// As guias ligadas, no retangulo (x0,y0)-(x1,y1) do canvas.
static void guidesDraw(float ox, float oy, float sc, float x0, float y0, float x1, float y1, float z)
{
	GuideView v = { ox, oy, sc, x0, y0, x1, y1, z };
	if (guides.grid) {
		u32 c = C2D_Color32(0x30, 0x80, 0xC0, 0x48);
		float s = guides.spacing < GRID_MIN ? GRID_MIN : guides.spacing;
		float step = s;
		while (step * sc < 5) step *= 2;            // apertada demais vira borrao
		if (guides.grid == GRID_SQUARE) {
			for (float x = ceilf(x0 / step) * step; x <= x1; x += step) guideLine(&v, x, y0, x, y1, c);
			for (float y = ceilf(y0 / step) * step; y <= y1; y += step) guideLine(&v, x0, y, x1, y, c);
		} else {
			float col = step * 0.8660254f, m = 0.5773503f;
			for (float x = ceilf(x0 / col) * col; x <= x1; x += col) guideLine(&v, x, y0, x, y1, c);
			for (int k = 0; k < 2; k++, m = -m) {
				float lo = y0 - fmaxf(m * x0, m * x1), hi = y1 - fminf(m * x0, m * x1);
				for (float b = ceilf(lo / step) * step; b <= hi; b += step)
					guideLine(&v, x0, m * x0 + b, x1, m * x1 + b, c);
			}
		}
		v.z += 0.001f;
	}
	if (guides.persp) {
		u32 c = C2D_Color32(0x10, 0x90, 0x60, 0x58), hard = C2D_Color32(0x10, 0x90, 0x60, 0xB0);
		float hx = guides.persp > 1 ? guides.vx[1] - guides.vx[0] : 1;
		float hy = guides.persp > 1 ? guides.vy[1] - guides.vy[0] : 0;
		float l = hypotf(hx, hy);
		if (l > 0.1f) { hx *= 9000 / l; hy *= 9000 / l; }
		guideLine(&v, guides.vx[0] - hx, guides.vy[0] - hy, guides.vx[0] + hx, guides.vy[0] + hy, hard);
		for (int i = 0; i < guides.persp; i++)
			for (int k = 0; k < 12; k++) {
				float a = k * 0.2617994f + 0.13f, dx = cosf(a) * 9000, dy = sinf(a) * 9000;
				guideLine(&v, guides.vx[i] - dx, guides.vy[i] - dy, guides.vx[i] + dx, guides.vy[i] + dy, c);
			}
		v.z += 0.001f;
	}
	if (guides.sym) {
		u32 c = C2D_Color32(0xD0, 0x30, 0x90, 0x90);
		float cx = guides.cx, cy = guides.cy;
		if (guides.sym == SYM_VERT || guides.sym == SYM_QUAD) guideLine(&v, cx, y0, cx, y1, c);
		if (guides.sym == SYM_HORZ || guides.sym == SYM_QUAD) guideLine(&v, x0, cy, x1, cy, c);
		if (guides.sym == SYM_RADIAL)
			for (int k = 0; k < guides.sectors; k++) {
				float a = 6.2831853f * k / guides.sectors - 1.5707963f;
				guideLine(&v, cx, cy, cx + cosf(a) * 9000, cy + sinf(a) * 9000, c);
			}
	}
}

// ------------------------------------------------------- tela de ajuste
//
// A vista afasta para os pontos de fuga fora do papel caberem; a caneta arrasta
// os pontos e o centro da simetria, ou a propria vista.

#define GD_H SB_Y
enum { GB_CENTER, GB_ASSIST, GB_DONE, GB_N };

static float gdZ, gdX, gdY;       // tela = (canvas - gd) * gdZ
static int   gdGrab = -1;         // 0..2 ponto de fuga, 3 centro, 4 a vista
static bool  gdFirst;
static int   gdLastX, gdLastY;

static void guideEnter(void)
{
	buildBegin();
	buildMode = BM_GUIDES;
	gdZ = 0.4f;
	gdX = CANVAS_W / 2.0f - SCR_W / 2 / gdZ;
	gdY = CANVAS_H / 2.0f - GD_H / 2 / gdZ;
	gdGrab = -1;
}

static void guidePad(int dy)
{
	if (abs(dy) <= 30) return;
	float cx = gdX + SCR_W / 2 / gdZ, cy = gdY + GD_H / 2 / gdZ;
	gdZ = fminf(fmaxf(gdZ * powf(2.0f, dy / 4500.0f), 0.1f), 1.5f);
	gdX = cx - SCR_W / 2 / gdZ;
	gdY = cy - GD_H / 2 / gdZ;
}

static void guideInput(u32 kDown, u32 kHeld)
{
	if (!(kHeld & KEY_TOUCH)) { gdGrab = -1; gdFirst = false; return; }
	touchPosition t;
	hidTouchRead(&t);
	if (kDown & KEY_TOUCH) {
		gdGrab = -1;
		if (t.py >= SB_Y) {
			int b = t.px / (SCR_W / GB_N);
			if (b == GB_CENTER) {
				guides.cx = CANVAS_W / 2.0f;
				guides.cy = CANVAS_H / 2.0f;
				guides.laid = 0;
				guidesSetPersp(&guides, guides.persp, CANVAS_W, CANVAS_H);
				guidesTouched();
			} else if (b == GB_ASSIST) {
				guides.assist = !guides.assist;
				guidesTouched();
			} else {
				buildLeave();
			}
			swallow = true;
			return;
		}
		gdFirst = true;       // como no pincel, a primeira amostra e descartada
		return;
	}
	if (gdFirst) {
		gdFirst = false;
		float best = 16 * 16;
		gdGrab = 4;
		for (int i = 0; i < 4; i++) {
			if (i < 3 ? i >= guides.persp : !guides.sym) continue;
			float x = ((i < 3 ? guides.vx[i] : guides.cx) - gdX) * gdZ;
			float y = ((i < 3 ? guides.vy[i] : guides.cy) - gdY) * gdZ;
			float d = (x - t.px) * (x - t.px) + (y - t.py) * (y - t.py);
			if (d < best) { best = d; gdGrab = i; }
		}
		gdLastX = t.px; gdLastY = t.py;
		return;
	}
	float x = gdX + t.px / gdZ, y = gdY + t.py / gdZ;
	if (gdGrab >= 0 && gdGrab < 3) {
		guides.vx[gdGrab] = fminf(fmaxf(x, -4000), 4000);
		guides.vy[gdGrab] = fminf(fmaxf(y, -4000), 4000);
		guidesTouched();
	} else if (gdGrab == 3) {
		guideSnap(&guides, &x, &y);
		guides.cx = fminf(fmaxf(x, 0), CANVAS_W);
		guides.cy = fminf(fmaxf(y, 0), CANVAS_H);
		guidesTouched();
	} else if (gdGrab == 4) {
		gdX -= (t.px - gdLastX) / gdZ;
		gdY -= (t.py - gdLastY) / gdZ;
	}
	gdLastX = t.px; gdLastY = t.py;
}

// O desenho afastado com as linhas inteiras, centrado em (sx, sy) da tela.
static void guideScene(C3D_RenderTarget *target, int width, float sx, float sy, float sc, float high)
{
	float cx = gdX + SCR_W / 2 / gdZ, cy = gdY + GD_H / 2 / gdZ;
	float ox = sx - cx * sc, oy = sy - cy * sc;
	C2D_DrawRectSolid(ox, oy, 0.05f, CANVAS_W * sc, CANVAS_H * sc, UI_WHITE);
	vistaScene = target; vistaSceneW = width;
	vistaDraw(ox, oy, 0.1f, sc);
	box(ox, oy, CANVAS_W * sc, CANVAS_H * sc, UI_MUTED, 0.4f);
	guidesDraw(ox, oy, sc, -ox / sc, -oy / sc, (width - ox) / sc, (high - oy) / sc, 0.45f);
	for (int i = 0; i < 4; i++) {
		if (i < 3 ? i >= guides.persp : !guides.sym) continue;
		float x = ox + (i < 3 ? guides.vx[i] : guides.cx) * sc;
		float y = oy + (i < 3 ? guides.vy[i] : guides.cy) * sc;
		C2D_DrawCircleSolid(x, y, 0.5f, 7, i < 3 ? C2D_Color32(0x10, 0x90, 0x60, 0xFF)
		                                       : C2D_Color32(0xD0, 0x30, 0x90, 0xFF));
		C2D_DrawCircleSolid(x, y, 0.51f, 3, UI_WHITE);
	}
}

static void guideBarDraw(C2D_TextBuf buf)
{
	static const char *name[GB_N] = { "Centralizar", "Assistir", "Concluir" };
	static const u8 icon[GB_N] = { IC_GRAB, IC_LINE, IC_CHECK };
	float w = (float)SCR_W / GB_N;
	C2D_DrawRectSolid(0, SB_Y, 0.96f, SCR_W, SCR_H - SB_Y, UI_SURF);
	for (int i = 0; i < GB_N; i++) {
		u32 fg = i == GB_ASSIST && !guides.assist ? UI_MUTED : UI_TEXT;
		const char *s = i == GB_ASSIST ? (guides.assist ? "Assistir: sim" : "Assistir: n\xC3\xA3o") : name[i];
		C2D_Text t;
		float tw = uiTextW(buf, &t, s, 0.4f);
		uiIcon(icon[i], i * w + w / 2 - 7, SB_Y + 4, fg, 0.97f);
		uiText(&t, i * w + (w - tw) / 2, SB_Y + 21, 0.97f, 0.4f, fg);
	}
}

// Com a perspectiva ligada e o pincel na mao: um botao para ligar e desligar o
// traco assistido sem abrir o menu.
#define AC_X 250
#define AC_Y 4
#define AC_W 66
#define AC_H 20

static bool assistChip(void)
{
	return guides.persp && !buildMode && !menuOpen && !picker && !shapeWin && !elemOpen &&
	       !brushScreen && !selMode && !nodeMode && !areaMode && !bucketMode && !xfMode && !tool && !dropper;
}

static void assistChipDraw(C2D_TextBuf buf)
{
	menuButton(buf, AC_X, AC_Y, AC_W, AC_H, IC_NONE, "Assistir", guides.assist, false);
}

// ----------------------------------------------------------------- caneta

enum { PB_CLOSE, PB_DONE, PB_DELETE, PB_EXIT, PB_N };

static Node  penNode[NODE_MAX];
static int   penCount, penHi;          // acima de penCount: o refazer
static int   penTouch;                 // 0 fora, 1 primeira amostra, 2 arrastando
static bool  penClosing;
static int   penDownX, penDownY;

static void penEnter(void)
{
	buildBegin();
	buildMode = BM_PEN;
	penCount = penHi = penTouch = 0;
}

static Path penPath(bool closed)
{
	Path p;
	memset(&p, 0, sizeof p);
	p.n = penNode;
	p.count = penCount;
	p.width = brushR * 2;
	p.rgba = (maskEdit ? 0x808080 : brushRGB) | ((u32)(255 - opacity) << 24);
	p.closed = closed;
	p.filled = closed && shapeFilled && penCount > 2;
	return p;
}

// O caminho em construcao entra no desenho, num passo so do desfazer.
static void penFinish(bool closed)
{
	if (penCount >= 2) {
		Layer *L = &layer[active];
		Path p = penPath(closed);
		Node *cp = (Node *)malloc(sizeof(Node) * penCount);
		if (layerShut(active)) {
			lockWarn(shutText(active));
		} else if (!cp || (L->kind == LK_VECTOR && !maskEdit && L->paths >= PATHS_MAX)) {
			lockWarn("N\xC3\xA3o cabe nesta camada");
		} else {
			memcpy(cp, penNode, sizeof(Node) * penCount);
			p.n = cp;
			cp = NULL;
			Brush sb = shapeBrush();
			undoPush();
			placePath(&p, &sb);
			undoFlush();
		}
		free(cp);
	}
	penCount = penHi = penTouch = 0;
}

// Desfazer e refazer andam pelos nos enquanto o caminho esta aberto.
static bool penHistory(int dir)
{
	if (buildMode != BM_PEN) return false;
	if (dir < 0 && penCount > 0) { penCount--; return true; }
	if (dir > 0 && penCount < penHi) { penCount++; return true; }
	return false;
}

static void penBar(int b)
{
	if (b == PB_CLOSE)       { if (penCount >= 2) penFinish(true); }
	else if (b == PB_DONE)   penFinish(false);
	else if (b == PB_DELETE) penHistory(-1);
	else                     buildLeave();
}

static void penInput(u32 kDown, u32 kHeld)
{
	if (!(kHeld & KEY_TOUCH)) {
		if (penTouch == 2 && penClosing) penFinish(true);
		penTouch = 0;
		return;
	}
	touchPosition t;
	hidTouchRead(&t);
	if (kDown & KEY_TOUCH) {
		penTouch = 0;
		if (t.py >= SB_Y) { penBar(t.px / (SCR_W / PB_N)); swallow = true; return; }
		penTouch = 1;
		return;
	}
	float x = vx + t.px / vz, y = vy + t.py / vz;
	if (penTouch == 1) {
		if (layerShut(active)) { lockWarn(shutText(active)); penTouch = 0; swallow = true; return; }
		float fx = (float)penNode[0].x / SUB - x, fy = (float)penNode[0].y / SUB - y;
		penClosing = penCount >= 2 && fx * fx + fy * fy <= 81.0f / (vz * vz);     // 9 px
		if (!penClosing) {
			if (penCount >= NODE_MAX) { penTouch = 0; return; }
			guideSnap(&guides, &x, &y);
			x = fminf(fmaxf(x, -2000), 2000);
			y = fminf(fmaxf(y, -2000), 2000);
			nodeSet(&penNode[penCount++], x, y, 0, 0, 0, 0, 0);     // quina
			penHi = penCount;
		}
		penDownX = t.px; penDownY = t.py;
		penTouch = 2;
		return;
	}
	if (penTouch != 2) return;
	Node *n = &penNode[penClosing ? 0 : penCount - 1];
	int dx = t.px - penDownX, dy = t.py - penDownY;
	if (!n->smooth && dx * dx + dy * dy < 25) return;     // um toque nao puxa alca
	// arrastar: no liso, com a caneta na alca de saida
	n->smooth = 1;
	n->ox = clamp16(x * SUB - n->x);
	n->oy = clamp16(y * SUB - n->y);
	n->ix = -n->ox;
	n->iy = -n->oy;
}

static void penDraw(C2D_TextBuf buf)
{
	if (penCount >= 2) {
		Path p = penPath(penTouch == 2 && penClosing);
		previewDraw(&p, vx, vy, vx + SCR_W / vz, vy + SCR_H / vz, -vx * vz, -vy * vz, vz, 0.8f);
	}
	if (penCount >= 1) {
		Path p = penPath(false);
		int was = nodeIdx;
		nodeIdx = penCount - 1;
		hover = GRAB_NONE;
		clipX0 = vx; clipY0 = vy;
		clipX1 = vx + SCR_W / vz; clipY1 = vy + SCR_H / vz;
		if (penCount >= 2) {
			drawPathOverlay(&p, 0, 0, vx, vy, vz, vz, false);
			// o primeiro no: tocar nele fecha
			uiRing(((float)penNode[0].x / SUB - vx) * vz, ((float)penNode[0].y / SUB - vy) * vz, 9, 0.95f);
		} else {
			C2D_DrawRectSolid(((float)penNode[0].x / SUB - vx) * vz - 3,
			                  ((float)penNode[0].y / SUB - vy) * vz - 3, 0.93f, 6, 6, UI_ACCENT);
		}
		nodeIdx = was;
	}
	if (menuOpen) return;
	static const char *name[PB_N] = { "Fechar", "Concluir", "Apagar n\xC3\xB3", "Sair" };
	static const u8 icon[PB_N] = { IC_LOOP, IC_CHECK, IC_TRASH, IC_BACK };
	float w = (float)SCR_W / PB_N;
	C2D_DrawRectSolid(0, SB_Y, 0.96f, SCR_W, SCR_H - SB_Y, UI_SURF);
	for (int i = 0; i < PB_N; i++) {
		bool off = (i == PB_CLOSE || i == PB_DONE) ? penCount < 2 : i == PB_DELETE ? !penCount : false;
		u32 fg = off ? UI_TRACK : UI_TEXT;
		C2D_Text t;
		float tw = uiTextW(buf, &t, name[i], 0.4f);
		uiIcon(icon[i], i * w + w / 2 - 7, SB_Y + 4, fg, 0.97f);
		uiText(&t, i * w + (w - tw) / 2, SB_Y + 21, 0.97f, 0.4f, fg);
	}
}

// ------------------------------------------------------------------ texto
//
// Enquanto se ajusta, o texto fica assado na propria camada, por cima de uma
// copia do que havia: o que se ve e o que fica.

#define FONTS_MAX  16
#define TEXT_CHARS 100
#define TX_ROW     36
#define TX_Y       (SCR_H - 2 * TX_ROW)
#define TX_COLS    6

enum { TB_FONT, TB_SMALLER, TB_BIGGER, TB_ALIGN, TB_EDIT, TB_COLOR,
       TB_TRACK_LESS, TB_TRACK_MORE, TB_LEAD_LESS, TB_LEAD_MORE, TB_CANCEL, TB_OK };

static char     fontPath[FONTS_MAX][96];
static int      fontN, fontSel;
static Font     font;
static TextSpec spec = { .size = 40, .align = TA_CENTER, .leading = 100 };
static Path     textPath[PATHS_MAX];
static int      textN;
static void    *textBack;               // a camada (ou mascara) de antes
static bool     textOnMask;
static u32      textRgba;
static int      textTouch, textLastX, textLastY;

static const char *fontName(void)
{
	static char name[32];
	if (!fontN) return "";
	const char *s = strrchr(fontPath[fontSel], '/');
	snprintf(name, sizeof name, "%s", s ? s + 1 : fontPath[fontSel]);
	char *dot = strrchr(name, '.');
	if (dot) *dot = 0;
	return name;
}

static int fontCmp(const void *a, const void *b) { return strcmp((const char *)a, (const char *)b); }

static void fontsScan(const char *dir)
{
	DIR *d = opendir(dir);
	if (!d) return;
	int from = fontN;
	struct dirent *e;
	while (fontN < FONTS_MAX && (e = readdir(d))) {
		size_t n = strlen(e->d_name);
		if (n < 5 || (strcasecmp(e->d_name + n - 4, ".ttf") && strcasecmp(e->d_name + n - 4, ".otf"))) continue;
		if ((size_t)snprintf(fontPath[fontN], sizeof fontPath[0], "%s/%s", dir, e->d_name) < sizeof fontPath[0])
			fontN++;
	}
	closedir(d);
	qsort(fontPath[from], fontN - from, sizeof fontPath[0], fontCmp);
}

// Abre a fonte escolhida; se nao abrir, passa para a seguinte.
static bool fontOpen(void)
{
	for (int i = 0; i < fontN; i++, fontSel = (fontSel + 1) % fontN)
		if (fontLoad(&font, fontPath[fontSel])) return true;
	return false;
}

static bool textAsk(void)
{
	static SwkbdState kb;
	char s[TEXT_MAX + 1] = "";
	swkbdInit(&kb, SWKBD_TYPE_WESTERN, 2, TEXT_CHARS);
	swkbdSetFeatures(&kb, SWKBD_MULTILINE);
	swkbdSetInitialText(&kb, spec.s);
	swkbdSetHintText(&kb, "o texto");
	swkbdSetValidation(&kb, SWKBD_NOTEMPTY_NOTBLANK, 0, 0);
	if (swkbdInputText(&kb, s, sizeof s) != SWKBD_BUTTON_CONFIRM) return false;
	snprintf(spec.s, sizeof spec.s, "%s", s);
	return true;
}

static void textFree(void)
{
	while (textN) pathFree(&textPath[--textN]);
}

static u32 textColor(void)
{
	return (textOnMask ? 0x808080 : brushRGB) | ((u32)(255 - opacity) << 24);
}

static void textRestore(void)
{
	Layer *L = &layer[active];
	size_t n = (size_t)CANVAS_W * CANVAS_H;
	if (textOnMask) memcpy(L->mask, textBack, n);
	else            memcpy(L->px, textBack, n * 4);
	L->thumbDirty = true;
	docDirtyAll();
}

static void textRender(void)
{
	textRestore();
	textRgba = textColor();
	for (int i = 0; i < textN; ) {
		int len = runLen(textPath, textN, i);
		textPath[i].rgba = textRgba;
		bakeRunWith(active, &textPath[i], len, textOnMask ? layer[active].mask : NULL, &BRUSH_PLAIN);
		i += len;
	}
}

static void textRebuild(void)
{
	textFree();
	int n = textBuild(&font, &spec, textColor(), textPath, PATHS_MAX);
	if (n < 0) lockWarn("Texto grande demais");
	textN = n < 0 ? 0 : n;
	textRender();
}

static void textEnter(void)
{
	buildBegin();          // o mover devolve a camada de quem desenha antes de tudo
	if (layerShut(active)) { lockWarn(shutText(active)); return; }
	fontN = 0;
	fontsScan("romfs:/fontes");
	fontsScan("sdmc:/3dsilu/fontes");
	if (fontSel >= fontN) fontSel = 0;
	if (!fontN || !fontOpen()) { lockWarn("Sem fontes"); return; }
	spec.s[0] = 0;
	if (!textAsk()) { fontFree(&font); return; }

	textOnMask = maskEdit && layer[active].mask;
	size_t n = (size_t)CANVAS_W * CANVAS_H * (textOnMask ? 1 : 4);
	textBack = malloc(n);
	if (!textBack) { fontFree(&font); lockWarn(OP_MEMORY); return; }
	memcpy(textBack, textOnMask ? (void *)layer[active].mask : (void *)layer[active].px, n);
	buildMode = BM_TEXT;
	textTouch = 0;
	// no meio do que esta a vista, acima do painel
	spec.x = fminf(fmaxf(vx + SCR_W / vz / 2, 0), CANVAS_W);
	spec.y = fminf(fmaxf(vy + TX_Y / vz / 2, 0), CANVAS_H);
	textRebuild();
}

static void textDone(void)
{
	textFree();
	free(textBack);
	textBack = NULL;
	fontFree(&font);
	buildMode = BM_NONE;
}

static void textCancel(void)
{
	if (!textBack) return;
	textRestore();
	textDone();
}

// Poe o texto de vez. Com `pick`, o grupo vetorial fica selecionado.
static void textCommit(bool pick)
{
	if (!textBack) return;
	Layer *L = &layer[active];
	textRestore();
	int at = -1;
	if (!textN) {
		// nada a por
	} else if (!textOnMask && L->kind == LK_VECTOR) {
		if (L->paths + textN > PATHS_MAX) {
			lockWarn("Texto n\xC3\xA3o cabe nesta camada");
		} else {
			undoPush();
			pathsTrim();
			int id = textN > 1 ? groupFree(L) : 0;
			at = L->paths;
			for (int i = 0; i < textN; i++) {
				textPath[i].rgba = textColor();
				textPath[i].group = id;
				L->path[L->paths++] = textPath[i];      // a camada fica com os nos
			}
			L->pathsHi = L->paths;
			textN = 0;
			bakeLayer(active);
		}
	} else {
		undoPush();
		textRender();
		undoFlush();
	}
	textDone();
	if (pick && at >= 0) {
		selMode = true; fromShape = false; nodeIdx = -1;
		selPath = at;
	}
}

static void textButton(int b)
{
	switch (b) {
	case TB_FONT:
		fontSel = (fontSel + 1) % fontN;
		if (!fontOpen()) { textCancel(); return; }
		break;
	case TB_SMALLER: spec.size -= spec.size > 40 ? 8 : 4; break;
	case TB_BIGGER:  spec.size += spec.size >= 40 ? 8 : 4; break;
	case TB_ALIGN:   spec.align = (spec.align + 1) % TA_N; break;
	case TB_EDIT:    if (!textAsk()) return; break;
	case TB_COLOR:   picker = true; pickBack = false; return;
	case TB_TRACK_LESS: spec.tracking -= spec.tracking > -10; break;
	case TB_TRACK_MORE: spec.tracking += spec.tracking < 40; break;
	case TB_LEAD_LESS:  if (spec.leading > 50)  spec.leading -= 10; break;
	case TB_LEAD_MORE:  if (spec.leading < 300) spec.leading += 10; break;
	case TB_CANCEL:     textCancel(); return;
	case TB_OK:         textCommit(true); return;
	}
	if (spec.size < TEXT_SIZE_MIN) spec.size = TEXT_SIZE_MIN;
	if (spec.size > TEXT_SIZE_MAX) spec.size = TEXT_SIZE_MAX;
	textRebuild();
}

static void textInput(u32 kDown, u32 kHeld)
{
	if (!(kHeld & KEY_TOUCH)) { textTouch = 0; return; }
	touchPosition t;
	hidTouchRead(&t);
	if (kDown & KEY_TOUCH) {
		textTouch = 0;
		if (t.py >= TX_Y) {
			int b = (t.py - TX_Y) / TX_ROW * TX_COLS + t.px * TX_COLS / SCR_W;
			textButton(b > TB_OK ? TB_OK : b);
			swallow = true;
			return;
		}
		textTouch = 1;
		return;
	}
	if (textTouch == 2) {
		float dx = (t.px - textLastX) / vz, dy = (t.py - textLastY) / vz;
		if (dx != 0 || dy != 0) {
			spec.x += dx;
			spec.y += dy;
			for (int i = 0; i < textN; i++) pathTranslate(&textPath[i], dx, dy);
			textRender();
		}
	}
	if (textTouch) {
		textTouch = 2;
		textLastX = t.px; textLastY = t.py;
	}
}

// A cor mudou no painel: o texto acompanha.
static void textSync(void)
{
	if (buildMode == BM_TEXT && textColor() != textRgba) textRender();
}

static void textDraw(C2D_TextBuf buf)
{
	static const char *name[2 * TX_COLS] = {
		"Fonte", "A -", "A +", NULL, "Editar", "Cor",
		"Letras -", "Letras +", "Linhas -", "Linhas +", "Cancelar", "Colocar",
	};
	static const char *align[TA_N] = { "Esquerda", "Centro", "Direita" };
	if (menuOpen || picker) return;
	char s[64];
	snprintf(s, sizeof s, "%s  %d px  letras %d  linhas %d%%", fontName(), spec.size,
	         spec.tracking, spec.leading);
	uiRound(4, TX_Y - 20, 232, 18, 4, UI_SURF, 0.955f);
	menuLabel(buf, s, 10, TX_Y - 18, UI_TEXT);
	C2D_DrawRectSolid(0, TX_Y, 0.955f, SCR_W, SCR_H - TX_Y, UI_SURF);
	for (int i = 0; i < 2 * TX_COLS; i++) {
		float w = (float)SCR_W / TX_COLS;
		menuButton(buf, i % TX_COLS * w + 1, TX_Y + i / TX_COLS * TX_ROW + 2, w - 2, TX_ROW - 4, IC_NONE,
		           name[i] ? name[i] : align[spec.align], i == TB_OK, false);
	}
}

// ----------------------------------------------------- entrar e sair

// Fecha o que estiver aberto antes de uma ferramenta de construcao.
static void buildBegin(void)
{
	buildLeave();
	closeWindows();
	leaveMove();
	areaLeave();
	bucketLeave();
	dropper = false;
	eraser = false;
	tool = SH_BRUSH;
}

// Sai do modo, pondo no desenho o que estava em construcao.
static void buildLeave(void)
{
	if (buildMode == BM_PEN) penFinish(false);
	else if (buildMode == BM_TEXT) textCommit(false);
	else if (buildMode == BM_REF)  refLeave();
	buildMode = BM_NONE;
}

// O desenho vai ser trocado: nada do que estava aberto vale.
static void buildDiscard(void)
{
	if (buildMode == BM_TEXT) textDone();
	rpClose();
	buildMode = BM_NONE;
	penCount = penHi = 0;
	qsLive = false;
	paintSymN = 1;
}

static void buildInput(u32 kDown, u32 kHeld)
{
	if (buildMode == BM_PEN)       penInput(kDown, kHeld);
	else if (buildMode == BM_TEXT) textInput(kDown, kHeld);
	else if (buildMode == BM_REF)  refInput(kDown, kHeld);
	else                           guideInput(kDown, kHeld);
}

// A seta para baixo conclui a caneta e a referencia, desiste do texto e fecha o ajuste das
// guias. Na lista de imagens, volta.
static void buildBack(void)
{
	if (buildMode == BM_PEN)       penFinish(false);
	else if (buildMode == BM_TEXT) textCancel();
	else if (buildMode == BM_REF) {
		if (rpOpen && layer[active].refs) rpClose();
		else                              refLeave();
	}
	else                           buildMode = BM_NONE;
}

// ------------------------------------------------------- aba "Criar"

static void menuBuildTab(int x, int row)
{
	switch (row) {
	case 0:
		if (x >= 216) {
			quickShapes = !quickShapes;
			smoothSave();
		} else if (x >= 164) {
			menuOpen = false;
			textEnter();
		} else if (x >= SL_X) {
			penEnter();
		}
		return;                                    // nada das guias mudou
	case 1:
		if (x < SL_X) return;
		guides.sym = (x - SL_X) / 42 >= SYM_N ? SYM_RADIAL : (x - SL_X) / 42;
		break;
	case 2:
		if (x >= 200)       guides.live = !guides.live;
		else if (x >= 160)  { if (guides.sectors < SYM_MAX) guides.sectors++; }
		else if (x >= SL_X && x < 128) { if (guides.sectors > 2) guides.sectors--; }
		else return;
		break;
	case 3:
		if (x >= 282)       { if (guides.spacing < GRID_MAX) guides.spacing += 4; }
		else if (x >= 238)  return;
		else if (x >= 212)  { if (guides.spacing > GRID_MIN) guides.spacing -= 4; }
		else if (x >= SL_X) guides.grid = (x - SL_X) / 38 >= GRID_N ? GRID_ISO : (x - SL_X) / 38;
		else return;
		break;
	case 4:
		if (x >= 214)       guides.snap = !guides.snap;
		else if (x >= SL_X) guidesSetPersp(&guides, (x - SL_X) / 29 > 3 ? 3 : (x - SL_X) / 29, CANVAS_W, CANVAS_H);
		else return;
		break;
	case 5:
		if (x >= 200) {
			menuOpen = false;
			guideEnter();
			return;
		}
		if (x < SL_X) return;
		guides.assist = !guides.assist;
		break;
	default:
		return;
	}
	guidesTouched();
}

static void menuDrawBuild(C2D_TextBuf buf)
{
	static const char *row[6] = { "Criar", "Simetria", "Setores", "Grade", "Perspec.", "Guias" };
	static const char *sym[SYM_N] = { "N\xC3\xA3o", "Vert", "Horiz", "Quad", "Radial" };
	static const char *grid[GRID_N] = { "N\xC3\xA3o", "Quad", "Isom" };
	static const char *pts[4] = { "0", "1", "2", "3" };
	char s[8];
	for (int i = 0; i < 6; i++) menuLabel(buf, row[i], 18, MN_BODY_Y + i * MN_ROW + 5, UI_MUTED);

	float y = MN_BODY_Y + 1;
	menuButton(buf, SL_X, y, 66, 22, IC_NODES, "Caneta", buildMode == BM_PEN, false);
	menuButton(buf, 164, y, 50, 22, IC_NONE, "Texto", false, false);
	menuButton(buf, 216, y, 90, 22, IC_NONE, "Forma auto", quickShapes, false);

	y += MN_ROW;
	for (int i = 0; i < SYM_N; i++)
		menuButton(buf, SL_X + i * 42, y, 40, 22, IC_NONE, sym[i], i == guides.sym, false);

	y += MN_ROW;
	bool radial = guides.sym == SYM_RADIAL;
	snprintf(s, sizeof s, "%d", guides.sectors);
	menuButton(buf, SL_X, y, 30, 22, IC_NONE, "-", false, !radial);
	menuLabel(buf, s, 136, y + 4, radial ? UI_TEXT : UI_TRACK);
	menuButton(buf, 160, y, 30, 22, IC_PLUS, NULL, false, !radial);
	menuButton(buf, 200, y, 106, 22, IC_NONE, "Espelho vivo", guides.live, !guides.sym);

	y += MN_ROW;
	for (int i = 0; i < GRID_N; i++)
		menuButton(buf, SL_X + i * 38, y, 36, 22, IC_NONE, grid[i], i == guides.grid, false);
	snprintf(s, sizeof s, "%d px", guides.spacing);
	menuButton(buf, 212, y, 24, 22, IC_NONE, "-", false, !guides.grid);
	menuLabel(buf, s, 242, y + 4, guides.grid ? UI_TEXT : UI_TRACK);
	menuButton(buf, 282, y, 24, 22, IC_PLUS, NULL, false, !guides.grid);

	y += MN_ROW;
	for (int i = 0; i < 4; i++)
		menuButton(buf, SL_X + i * 29, y, 27, 22, IC_NONE, pts[i], i == guides.persp, false);
	menuButton(buf, 214, y, 92, 22, IC_NONE, "Encaixar", guides.snap, !guides.grid);

	y += MN_ROW;
	menuButton(buf, SL_X, y, 100, 22, IC_NONE, "Assistir", guides.assist, !guides.persp);
	menuButton(buf, 200, y, 106, 22, IC_GRAB, "Ajustar", false, false);
}
