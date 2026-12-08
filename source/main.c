// 3dsilu - passos 3 a 6: pincel, desfazer, camadas, paleta e borracha.
//
// Canvas 320x240 1:1 na tela de baixo. Cada camada e um buffer RGBA8 na
// memoria comum (doc.h); vista.h junta e envia para a GPU. O caminho
// CPU->textura foi validado em spike-upload/: FLIP_VERT(0), bytes em A,B,G,R.

#include <3ds.h>
#include <citro2d.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "paleta.h"
#include "pngout.h"
#include "ref.h"
#include "doc.h"
#include "compor.h"
#include "desfazer.h"
#include "formato.h"
#include "limites.h"
#include "ops.h"
#include "area.h"
#include "deforma.h"
#include "preencher.h"
#include "tinta.h"
#include "construcao.h"
#include "forma.h"
#include "texto.h"
#include "imagem.h"
#include "ui.h"
#include <sys/stat.h>

#define SCR_W    320      // a tela de baixo; o canvas pode ter outro tamanho
#define SCR_H    240

#define TRANSFER_FLAGS                                      \
	(GX_TRANSFER_OUT_TILED(1) | GX_TRANSFER_RAW_COPY(0) |   \
	 GX_TRANSFER_FLIP_VERT(0) |                             \
	 GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8) |         \
	 GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGBA8) |        \
	 GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO))

static Limits limits;     // o que cabe neste aparelho

static void elemRebuild(int focus);
static void busyBegin(void), busyTick(void);

// Pincel e borracha escolhem cada um o seu; toolLib e de qual da biblioteca veio.
static Brush toolBrush[2];
static int   toolLib[2];
static bool  dropper;
static int  tool;                     // SH_BRUSH ou a forma ativa
static bool shapeFilled;
static bool fromShape;                // o mover abriu sozinho, pela forma criada
static bool shapeWin;                 // janela de formas aberta embaixo
static int  shapeSel;                 // cartao marcado nela
static int  moveFrom = -1;            // camada de volta ao sair do mover
static float sx0, sy0, sx1, sy1;      // cantos da forma sendo arrastada
static int  rz = -1;                  // alca sendo puxada, -1 = nenhuma
static bool rzMoved;
static float rzBox[4], rzStart[2];
// as 8 alcas, em fracao da caixa
static const float HX[8] = { 0, .5f, 1, 1, 1, .5f, 0, 0 }, HY[8] = { 0, 0, 0, .5f, 1, 1, 1, .5f };
static bool picker;
static RefImage ref;
static int  idleFrames;

// A selecao de pixels (selecionar.h) e a transformacao aberta (transformar.h)
enum { XM_OFF, XM_FREE, XM_DISTORT, XM_WARP, XM_LIQUIFY };
static bool areaMode;
static int  xfMode;
static void areaEnter(void), areaLeave(void), areaCancelGesture(void), xformFinish(void);
// A lista e o estudio de pincel (estudio.h) e o balde (balde.h)
enum { BRS_OFF, BRS_LIST, BRS_STUDIO };
static int  brushScreen;
static bool bucketMode;
static void brushOpen(void), brushClose(void);
static void bucketEnter(void), bucketLeave(void), bucketCancel(void);
// As ferramentas de construcao (construir.h): caneta, texto e ajuste das guias
enum { BM_NONE, BM_PEN, BM_TEXT, BM_GUIDES, BM_REF };
static int    buildMode;
static bool   quickShapes;            // segurar o traco vira forma, se ligado
static Mirror liveMir;                // o espelho ao vivo do caminho em edicao
static void buildLeave(void), buildDiscard(void);
static void refEnter(void), refLeave(void);   // referencias.h
static void rpClose(void);
static bool penHistory(int dir);
static void menuBuildTab(int x, int row);
static void menuDrawBuild(C2D_TextBuf buf);

// As imagens de ponta e de grao: qualquer PNG, lido em tons de cinza.
static u8 *grayLoad(const char *path, int *w, int *h)
{
	png_image pi;
	memset(&pi, 0, sizeof pi);
	pi.version = PNG_IMAGE_VERSION;
	if (!png_image_begin_read_from_file(&pi, path)) return NULL;
	if (pi.width > TEX_SIDE || pi.height > TEX_SIDE) { png_image_free(&pi); return NULL; }
	pi.format = PNG_FORMAT_GRAY;
	u8 *px = (u8 *)calloc(pi.width, pi.height);     // o transparente vira preto
	if (!px || !png_image_finish_read(&pi, NULL, px, 0, NULL)) {
		png_image_free(&pi);
		free(px);
		return NULL;
	}
	*w = pi.width; *h = pi.height;
	return px;
}

static bool selMode;
static int  selPath = -1;
static bool drag, armed, rot;         // rot: girando pela alca
static float rotC[2], rotA0;          // centro e angulo de onde o giro partiu
static int  retap = -1;      // toque no que ja estava selecionado: editar o traco
static bool elemOpen;        // lista de elementos aberta embaixo
// no mover, arrastar fora da selecao anda pela vista; um toque curto escolhe
static bool hand, handMoved;
static int  handHit, handX, handY;
// Painel aberto sobre uma selecao: mostra e edita o caminho (como no Figma).
// O pincel e guardado e volta ao fechar.
static int  pickSel = -1;
static bool pickPushed, pickColorSet, pickWidthSet;
static u32  pickRgba0;
static int  pickWidth0;
static struct { u32 rgb; float h, s, v; int op, r; } saved;
static float dragX, dragY;
static float curX = SCR_W / 2, curY = SCR_H / 2;
#define ZOOM_MIN 0.25f            // o papel a um quarto, com folga em volta
#define ZOOM_MAX 8.0f
static float vz = 1, vx, vy;      // vista da tela de baixo: zoom e canto
static float colH = 0.0f, colS = 0.0f, colV = 0.12f;

// camada que o toque nao altera
// Nao recebe tinta: travada, oculta ou so de imagens de referencia.
static bool layerShut(int i)
{
	return layer[i].locked || layer[i].hidden || layer[i].kind == LK_REF;
}

// O aviso para quem tentou.
static const char *shutText(int i)
{
	return layer[i].kind == LK_REF ? OP_REF : layer[i].hidden ? OP_HIDDEN : OP_LOCKED;
}

// As `max` camadas que a tela de cima mostra, com a ativa sempre entre elas.
static int layerWindow(int max, int *first)
{
	int shown = doc.n < max ? doc.n : max;
	int f = active - shown / 2;
	if (f > doc.n - shown) f = doc.n - shown;
	*first = f < 0 ? 0 : f;
	return shown;
}

// A vista passa da borda do papel ate meia tela: da para andar mesmo sem zoom,
// e sempre sobra desenho a vista.
static void viewClamp(void)
{
	float hx = SCR_W / vz / 2, hy = SCR_H / vz / 2;
	vx = fminf(fmaxf(vx, -hx), CANVAS_W - hx);
	vy = fminf(fmaxf(vy, -hy), CANVAS_H - hy);
}

// Anda a vista com a caneta em (x,y) da tela. O limiar separa o toque do
// arraste e, passado ele, a vista nao da solavanco.
static void handDrag(int x, int y)
{
	int mx = x - handX, my = y - handY;
	if (!handMoved && mx * mx + my * my < 16) return;
	if (handMoved) {
		vx -= mx / vz;
		vy -= my / vz;
		viewClamp();
	}
	handMoved = true;
	handX = x; handY = y;
}

// ---------------------------------------------------------------- grupos
//
// Um grupo age como um elemento so: selPath aponta um membro e a selecao e o
// grupo inteiro. Os membros sao sempre vizinhos na lista.

static bool inUnit(const Layer *L, int i, int sel)
{
	return i == sel || (L->path[sel].group && L->path[i].group == L->path[sel].group) ||
	       runHead(L->path, i) == runHead(L->path, sel);
}

static void unitRange(const Layer *L, int i, int *a, int *b)
{
	*a = i; *b = i + 1;
	u8 g = L->path[i].group;
	if (!g) {
		*a = runHead(L->path, i);
		*b = *a + runLen(L->path, L->paths, *a);
		return;
	}
	while (*a > 0 && L->path[*a - 1].group == g) (*a)--;
	while (*b < L->paths && L->path[*b].group == g) (*b)++;
}

static void unitBBox(const Layer *L, int sel, float b[4])
{
	int a, e;
	unitRange(L, sel, &a, &e);
	pathBBox(&L->path[a], &b[0], &b[1], &b[2], &b[3]);
	for (int i = a + 1; i < e; i++) {
		float x0, y0, x1, y1;
		pathBBox(&L->path[i], &x0, &y0, &x1, &y1);
		b[0] = fminf(b[0], x0); b[1] = fminf(b[1], y0);
		b[2] = fmaxf(b[2], x1); b[3] = fmaxf(b[3], y1);
	}
}

// Antes de mexer na selecao: um caminho solto custa so os nos dele.
static bool unitUndoPush(int sel)
{
	const Path *p = &layer[active].path[sel];
	// figura e espelho levam mais que os nos: guarda a lista
	return p->group || p->style || p->mirror ? undoPushList() : undoPushNodes(sel);
}

// Apaga os marcados. Grupo que sobrar com um so deixa de ser grupo.
static void pathsDelete(const bool *mark)
{
	if (!undoPushList()) return;
	Layer *L = &layer[active];
	int w = 0;
	for (int i = 0; i < L->paths; i++) {
		if (mark[i]) pathFree(&L->path[i]);
		else L->path[w++] = L->path[i];
	}
	L->paths = L->pathsHi = w;
	for (int i = 0; i < w; i++) {
		u8 g = L->path[i].group;
		if (g && (i == 0 || L->path[i - 1].group != g) && (i + 1 == w || L->path[i + 1].group != g))
			L->path[i].group = 0;
	}
	bakeLayer(active);
}

static void unitDelete(int sel)
{
	static bool mark[PATHS_MAX];
	for (int i = 0; i < layer[active].paths; i++) mark[i] = inUnit(&layer[active], i, sel);
	pathsDelete(mark);
}

// Leva a unidade de `sel` ao lugar da unidade de `other`, passando por cima de
// tudo o que houver no caminho. Devolve o novo indice de `sel`.
static int unitPlace(int sel, int other)
{
	Layer *L = &layer[active];
	int a, b, c, d;
	unitRange(L, sel, &a, &b);
	unitRange(L, other, &c, &d);
	if (a == c || !undoPushList()) return sel;
	bool up = c > a;
	int lo = up ? a : c, mid = up ? b : a, hi = up ? d : b;
	static Path tmp[PATHS_MAX];
	memcpy(tmp, &L->path[lo], (mid - lo) * sizeof(Path));
	memmove(&L->path[lo], &L->path[mid], (hi - mid) * sizeof(Path));
	memcpy(&L->path[lo + hi - mid], tmp, (mid - lo) * sizeof(Path));
	bakeLayer(active);
	return up ? sel + (d - b) : sel - (a - c);
}

// Sobe (dir > 0) ou desce a unidade, passando por cima da vizinha inteira.
static int unitMove(int sel, int dir)
{
	int a, b;
	unitRange(&layer[active], sel, &a, &b);
	if (dir > 0 ? b >= layer[active].paths : a <= 0) return sel;
	return unitPlace(sel, dir > 0 ? b : a - 1);
}

// Junta os marcados num grupo so, na altura do de cima. Devolve o indice do
// primeiro membro, ou -1 se nao havia o que juntar.
static int pathsGroup(const bool *mark)
{
	Layer *L = &layer[active];
	int n = 0, top = 0, first = -1;
	bool used[32] = { false }, differ = false;
	for (int i = 0; i < L->paths; i++) {
		if (!mark[i]) { used[L->path[i].group] = true; continue; }
		if (first < 0) first = i;
		else if (!L->path[i].group || L->path[i].group != L->path[first].group) differ = true;
		n++; top = i;
	}
	int id = 1;
	while (id < 32 && used[id]) id++;
	if (n < 2 || !differ || id == 32 || !undoPushList()) return -1;

	static Path tmp[PATHS_MAX];
	int w = 0, t = 0;
	for (int i = 0; i < L->paths; i++) {
		if (mark[i]) { tmp[t] = L->path[i]; tmp[t++].group = id; }
		else L->path[w++] = L->path[i];
	}
	int at = top + 1 - n;
	memmove(&L->path[at + t], &L->path[at], (w - at) * sizeof(Path));
	memcpy(&L->path[at], tmp, t * sizeof(Path));
	bakeLayer(active);
	return at;
}

static bool pathsUngroup(const bool *mark)
{
	Layer *L = &layer[active];
	bool any = false;
	for (int i = 0; i < L->paths; i++) any = any || (mark[i] && L->path[i].group);
	if (!any || !undoPushList()) return false;
	for (int i = 0; i < L->paths; i++)
		if (mark[i]) { L->path[i].group = 0; L->path[i].mirror = 0; }
	return true;
}

// Bloqueia os marcados; se todos ja estao bloqueados, libera. Entra no
// historico como as outras mudancas da lista.
static bool pathsLock(const bool *mark)
{
	Layer *L = &layer[active];
	bool lock = false, any = false;
	for (int i = 0; i < L->paths; i++)
		if (mark[i]) { any = true; lock = lock || !L->path[i].locked; }
	if (!any || !undoPushList()) return false;
	for (int i = 0; i < L->paths; i++)
		if (mark[i]) L->path[i].locked = lock;
	return true;
}

// ---------------------------------------------------------------- camadas

static void clearLayer(void)
{
	memset(canvas, 0, (size_t)CANVAS_W * CANVAS_H * 4);   // transparente
	layer[active].thumbDirty = true;
	docDirtyAll();
}

// "Limpar camada": um passo de desfazer. Na vetorial tem que guardar a lista,
// porque so a contagem nao protege os caminhos de um traco novo.
static bool layerWipe(void)
{
	Layer *L = &layer[active];
	if (layerShut(active)) return false;
	maskEdit = false;                      // limpa o desenho, nao a mascara
	if (L->kind == LK_VECTOR) {
		if (!L->paths || !undoPushList()) return false;
		for (int i = 0; i < L->paths; i++) pathFree(&L->path[i]);
		L->paths = L->pathsHi = 0;
		clearLayer();
	} else {
		undoPush();
		clearLayer();
		undoFlush();
	}
	return true;
}


// ---------------------------------------------------------- carregando
//
// Reassar muitos caminhos trava o laco. Passando de 1/8 de segundo, o proprio
// trabalho desenha um spinner por cima da tela de baixo, de tempos em tempos.

#define BUSY_AFTER (SYSCLOCK_ARM11 / 8)
#define BUSY_STEP  (SYSCLOCK_ARM11 / 16)

static C3D_RenderTarget *busyRT;     // NULL antes de a tela existir
static u64  busyT0, busyLast;
static int  busyPhase;
static bool busyShown;               // a tela de baixo precisa ser redesenhada

static void busyDraw(void)
{
	if (!busyRT) return;
	C3D_FrameBegin(0);
	C2D_SceneBegin(busyRT);
	uiSpinner(SCR_W / 2, SCR_H / 2, busyPhase++);
	C3D_FrameEnd(0);
	busyShown = true;
}

static void busyBegin(void)
{
	busyT0 = svcGetSystemTick();
	busyLast = 0;
}

static void busyTick(void)
{
	u64 now = svcGetSystemTick();
	if (now - busyT0 < BUSY_AFTER || now - busyLast < BUSY_STEP) return;
	busyLast = now;
	busyDraw();
}

static void bakeLayer(int li)
{
	busyBegin();
	memset(layer[li].px, 0, (size_t)CANVAS_W * CANVAS_H * 4);
	layer[li].thumbDirty = true;
	if (li == active) docDirtyAll();
	else              vistaInvalidate();
	for (int i = 0, len; i < layer[li].paths; i += len) {
		len = runLen(layer[li].path, layer[li].paths, i);
		bakeRun(li, &layer[li].path[i], len, NULL);
		busyTick();
	}
}


// -------------------------------------------------------- modo nos
//
// O risco nº 2 do projeto: acertar um no de 5 px numa tela resistiva sem
// hover. A resposta e o zoom, que aproxima. A caneta arrasta o no ou a alca
// tocada.

enum { GRAB_NONE, GRAB_NODE, GRAB_IN, GRAB_OUT };

static bool nodeMode;
static int  nodeIdx, grabbed, hover, hoverIdx;
static int  nodeCand;       // no ou alca sob a caneta, antes de ela arrastar
static bool editDirty;

// Assar a camada inteira por frame custaria ate ~150 ms numa camada cheia.
// Entao: base uma vez ao entrar, e por frame so o caminho em edicao.
// no modo nos so o caminho editado sai da base; arrastando, o grupo inteiro
static bool inEdit(const Layer *L, int i)
{
	if (selPath < 0 || selPath >= L->paths) return false;
	return nodeMode ? i == selPath || mirrorHas(&liveMir, i) : inUnit(L, i, selPath);
}

// A figura que comeca em i tem algum contorno em edicao?
static bool runInEdit(const Layer *L, int i, int len)
{
	for (int k = 0; k < len; k++)
		if (inEdit(L, i + k)) return true;
	return false;
}

static void editBaseBuild(void)
{
	Layer *L = &layer[active];
	busyBegin();
	memset(L->px, 0, (size_t)CANVAS_W * CANVAS_H * 4);
	for (int i = 0, len; i < L->paths; i += len) {
		len = runLen(L->path, L->paths, i);
		if (!runInEdit(L, i, len)) bakeRun(active, &L->path[i], len, NULL);
		busyTick();
	}
	memcpy(editBase, L->px, (size_t)CANVAS_W * CANVAS_H * 4);   // a camada sem o editado
	docDirtyAll();
	editDirty = true;
}

static void editLive(void)
{
	Layer *L = &layer[active];
	memcpy(L->px, editBase, (size_t)CANVAS_W * CANVAS_H * 4);
	for (int i = 0, len; i < L->paths; i += len) {
		len = runLen(L->path, L->paths, i);
		if (runInEdit(L, i, len)) bakeRun(active, &L->path[i], len, NULL);
	}
	docDirtyAll();
	L->thumbDirty = true;
	editDirty = false;
}

// O que esta sob o cursor. As alcas so contam no no corrente: numa tela
// pequena, mostrar as alcas de todos seria mais estorvo que ajuda.
static int nodePick(const Path *p, float cx, float cy, int cur, int *outIdx)
{
	float best = 100.0f / (vz * vz);         // 10 px de tela: so ha a caneta
	int   kind = GRAB_NONE, idx = -1;

	for (int i = 0; i < p->count; i++) {
		float dx = (float)p->n[i].x / SUB - cx, dy = (float)p->n[i].y / SUB - cy;
		float d  = dx * dx + dy * dy;
		if (d < best) { best = d; kind = GRAB_NODE; idx = i; }
	}
	if (cur >= 0 && cur < p->count) {
		const Node *n = &p->n[cur];
		float dx = (float)(n->x + n->ix) / SUB - cx, dy = (float)(n->y + n->iy) / SUB - cy;
		float d  = dx * dx + dy * dy;
		if (d < best) { best = d; kind = GRAB_IN; idx = cur; }
		dx = (float)(n->x + n->ox) / SUB - cx; dy = (float)(n->y + n->oy) / SUB - cy;
		d  = dx * dx + dy * dy;
		if (d < best) { best = d; kind = GRAB_OUT; idx = cur; }
	}
	*outIdx = idx;
	return kind;
}

static void nodeMoveTo(Path *p, int idx, int kind, float x, float y)
{
	Node *n = &p->n[idx];
	s16 nx = (s16)lrintf(x * SUB), ny = (s16)lrintf(y * SUB);
	if (kind == GRAB_NODE) {
		n->x = nx; n->y = ny;                 // alcas sao relativas: nao mexem
	} else if (kind == GRAB_IN) {
		n->ix = nx - n->x; n->iy = ny - n->y;
		if (n->smooth) { n->ox = -n->ix; n->oy = -n->iy; }
	} else if (kind == GRAB_OUT) {
		n->ox = nx - n->x; n->oy = ny - n->y;
		if (n->smooth) { n->ix = -n->ox; n->iy = -n->oy; }
	}
}

static void nodeCursorTo(const Path *p, int i)
{
	curX = (float)p->n[i].x / SUB;
	curY = (float)p->n[i].y / SUB;
}

// Um no mudou: as copias do espelho acompanham.
static void nodeEdited(void)
{
	mirrorSync(&layer[active], &liveMir, selPath);
	editDirty = true;
}

// Antes de mexer num no; com espelho, as copias entram no mesmo passo.
static bool nodeUndoPush(void)
{
	return liveMir.n ? undoPushList() : undoPushNodes(selPath);
}

// Entra na edicao do traco selecionado, com o cursor no no `at`.
static void nodeEnter(int at)
{
	if (!editBase) return;
	nodeMode = true; selMode = false; fromShape = false;
	nodeIdx = at; grabbed = GRAB_NONE; hover = GRAB_NONE;
	if (at >= 0) nodeCursorTo(&layer[active].path[selPath], at);
	mirrorFind(&layer[active], selPath, &liveMir);
	editBaseBuild();
}

static int nodeNearest(const Path *p, float x, float y)
{
	int   at = 0;
	float best = 1e9f;
	for (int i = 0; i < p->count; i++) {
		float dx = (float)p->n[i].x / SUB - x, dy = (float)p->n[i].y / SUB - y;
		if (dx * dx + dy * dy < best) { best = dx * dx + dy * dy; at = i; }
	}
	return at;
}

// Desenha caminho, nos, alcas do no corrente e o cursor. Serve para a tela de
// baixo (1:1) e para a lupa (ampliada), so mudando a transformacao.
// Camada vetorial na lupa: redesenha as curvas ja ampliadas, em vez de
// esticar os pixels assados. So os trechos que caem na janela.
static void drawRunVector(const Path *p, int len, float ox, float oy, float rx, float ry,
                          float rw, float rh, float sc, float z);

static void drawPathVector(const Path *p, float ox, float oy, float rx, float ry,
                           float rw, float rh, float sc, float z)
{
	drawRunVector(p, 1, ox, oy, rx, ry, rw, rh, sc, z);
}

// Um contorno: o traco, com a espessura de cada no.
static void drawPathLine(const Path *p, float ox, float oy, float rx, float ry,
                         float rw, float rh, float sc, float z)
{
	// 0.85: o pincel assado tem borda suave, o raio visivel e menor que r
	bool  taper = pathVariable(p);
	float r = pathMaxWidth(p) * 0.5f * 0.85f;
	float bx0, by0, bx1, by1;
	pathBBox(p, &bx0, &by0, &bx1, &by1);      // caminho fora da vista nem e achatado
	if (bx1 < rx - r || bx0 > rx + rw + r || by1 < ry - r || by0 > ry + rh + r) return;
	u32   c = c2d_of(p->rgba);
	for (int s = 0; s < pathSegs(p); s++) {
		const Node *na = &p->n[s], *nb = &p->n[(s + 1) % p->count];
		int   st = bezierSteps(na, nb);
		float wa = nodeWidth(p, s), wb = nodeWidth(p, (s + 1) % p->count);
		float ax, ay;
		bezierPoint(na, nb, 0.0f, &ax, &ay);
		for (int k = 1; k <= st; k++) {
			float bx, by;
			bezierPoint(na, nb, (float)k / st, &bx, &by);
			if (fmaxf(ax, bx) >= rx - r && fminf(ax, bx) <= rx + rw + r &&
			    fmaxf(ay, by) >= ry - r && fminf(ay, by) <= ry + rh + r) {
				float x0 = ox + (ax - rx) * sc, y0 = oy + (ay - ry) * sc;
				float x1 = ox + (bx - rx) * sc, y1 = oy + (by - ry) * sc;
				float r0 = (wa + (wb - wa) * (k - 1) / st) * 0.5f * 0.85f * sc;
				float r1 = (wa + (wb - wa) * k / st) * 0.5f * 0.85f * sc;
				float q[8];
				if (!taper) {
					C2D_DrawLine(x0, y0, c, x1, y1, c, 2.0f * r0, z);
				} else if (taperQuad(x0, y0, r0, x1, y1, r1, q)) {
					C2D_DrawTriangle(q[0], q[1], c, q[2], q[3], c, q[4], q[5], c, z);
					C2D_DrawTriangle(q[0], q[1], c, q[4], q[5], c, q[6], q[7], c, z);
				}
				if (k == 1) C2D_DrawCircleSolid(x0, y0, z, r0, c);   // juntas redondas
				C2D_DrawCircleSolid(x1, y1, z, r1, c);
			}
			ax = bx; ay = by;
		}
	}
}

// Uma figura inteira: o preenchimento dos contornos juntos e o traco de cada um.
static void drawRunVector(const Path *p, int len, float ox, float oy, float rx, float ry,
                          float rw, float rh, float sc, float z)
{
	if (p->closed && p->filled) {
		bool plain = len == 1 && !p->style;
		int  nc = plain ? pathFlatten(p) : runFlatten(p, len);
		float lo = 1e9f, hi = -1e9f;
		for (int i = 0; i < (plain ? nc : nc ? polyEnd[nc - 1] : 0); i++) {
			lo = fminf(lo, polyY[i]);
			hi = fmaxf(hi, polyY[i]);
		}
		int rows = (int)(rh * sc + 0.5f), from = (int)((lo - ry) * sc), to = (int)((hi - ry) * sc) + 1;
		u32 c = c2d_of(p->rgba);
		float xs[64];
		for (int row = from > 0 ? from : 0; row < rows && row < to; row++) {
			float y = ry + (row + 0.5f) / sc;
			int n = plain ? scanRow(nc, y, xs, 64) : runSpans(nc, y, xs, 64, p->style & PS_NONZERO);
			for (int i = 0; i + 1 < n; i += 2) {
				float a = fmaxf(xs[i], rx), b = fminf(xs[i + 1], rx + rw);
				if (b > a)
					C2D_DrawRectSolid(ox + (a - rx) * sc, oy + row, z, (b - a) * sc, 1.0f, c);
			}
		}
	}
	for (int i = 0; i < len && !(p->style & PS_NOLINE); i++)
		drawPathLine(&p[i], ox, oy, rx, ry, rw, rh, sc, z);
}

// Linhas e circulos sobrepostos se somariam: caminho translucido usa o bitmap.
static bool translucent(int li)
{
	for (int k = 0; k < layer[li].paths; k++)
		if (layer[li].path[k].rgba >> 24) return true;
	return false;
}

static float clipX0, clipY0, clipX1, clipY1;
static bool inClip(float x, float y)
{
	return x >= clipX0 && x <= clipX1 && y >= clipY0 && y <= clipY1;
}

static void drawPathOverlay(const Path *p, float ox, float oy,
                            float minx, float miny, float scx, float scy, bool deep)
{
#define WX(v) (ox + ((v) - minx) * scx)
#define WY(v) (oy + ((v) - miny) * scy)
	float z = deep ? 0.45f : 0.90f;
	u32 cy_ = C2D_Color32(0x20, 0xC0, 0xFF, 0xFF);
	u32 wh  = C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF);
	u32 hl  = C2D_Color32(0xFF, 0xC0, 0x20, 0xFF);

	float ax = 0, ay = 0; bool first = true;
	for (int s = 0; s < pathSegs(p); s++) {
		const Node *na = &p->n[s], *nb = &p->n[(s + 1) % p->count];
		int st = bezierSteps(na, nb);
		for (int k = 0; k <= st; k++) {
			float bx, by;
			bezierPoint(na, nb, (float)k / st, &bx, &by);
			if (!first && (inClip(ax, ay) || inClip(bx, by)))
				C2D_DrawLine(WX(ax), WY(ay), cy_, WX(bx), WY(by), cy_, 1.5f, z);
			ax = bx; ay = by; first = false;
		}
	}

	if (nodeIdx >= 0 && nodeIdx < p->count && inClip((float)p->n[nodeIdx].x / SUB, (float)p->n[nodeIdx].y / SUB)) {
		const Node *n = &p->n[nodeIdx];
		float nx = (float)n->x / SUB, ny = (float)n->y / SUB;
		float ix = (float)(n->x + n->ix) / SUB, iy = (float)(n->y + n->iy) / SUB;
		float gx = (float)(n->x + n->ox) / SUB, gy = (float)(n->y + n->oy) / SUB;
		u32 hc = C2D_Color32(0x80, 0x80, 0x80, 0xFF);
		C2D_DrawLine(WX(nx), WY(ny), hc, WX(ix), WY(iy), hc, 1.0f, z + 0.01f);
		C2D_DrawLine(WX(nx), WY(ny), hc, WX(gx), WY(gy), hc, 1.0f, z + 0.01f);
		C2D_DrawCircleSolid(WX(ix), WY(iy), z + 0.02f,
		                    hover == GRAB_IN ? 4.0f : 3.0f,
		                    hover == GRAB_IN ? hl : wh);
		C2D_DrawCircleSolid(WX(gx), WY(gy), z + 0.02f,
		                    hover == GRAB_OUT ? 4.0f : 3.0f,
		                    hover == GRAB_OUT ? hl : wh);
	}

	for (int i = 0; i < p->count; i++) {
		float nx = (float)p->n[i].x / SUB, ny = (float)p->n[i].y / SUB;
		if (!inClip(nx, ny)) continue;
		bool  on = (i == nodeIdx);
		bool  hv = (hover == GRAB_NODE && i == hoverIdx);
		float sz = on ? 6.0f : 5.0f;
		C2D_DrawRectSolid(WX(nx) - sz / 2, WY(ny) - sz / 2, z + 0.03f, sz, sz,
		                  hv ? hl : (on ? C2D_Color32(0x20, 0x20, 0x20, 0xFF) : wh));
		if (on)
			C2D_DrawRectSolid(WX(nx) - 2.0f, WY(ny) - 2.0f, z + 0.04f, 4.0f, 4.0f,
			                  p->n[i].smooth ? C2D_Color32(0x20, 0xC0, 0xFF, 0xFF)
			                                 : C2D_Color32(0xFF, 0x80, 0x20, 0xFF));
	}
#undef WX
#undef WY
}
static u32 layerHash(int li)
{
	u32 h = 2166136261u;
	for (int i = 0; i < CANVAS_W * CANVAS_H; i++) {
		h ^= layer[li].px[i];
		h *= 16777619u;
	}
	return h;
}

// ------------------------------------------------------------- autotestes
//
// Rodam na inicializacao. Falham pintando a camada 0 de vermelho e bloqueando
// o desenho: da para ver na tela, sem console nem debugger.

// Estampas nas bordas nao podem escrever fora do canvas nem aparecer do outro
// lado: faixas de guarda antes e depois, e nada muda longe dos centros.
static bool clipSelfTest(void)
{
	const u32 GUARD = RGBA8(1, 2, 3, 4);
	int w = CANVAS_W, h = CANVAS_H;
	const int cx[7] = { 0, w - 1, 0,     w - 1, -100, w + 100, w / 2 };
	const int cy[7] = { 0, 0,     h - 1, h - 1, -100, h + 100, -MAX_R };
	size_t n = (size_t)w * (h + 2 * MAX_R);
	u32 *buf = (u32 *)malloc(n * 4);
	if (!buf) return false;
	for (size_t i = 0; i < n; i++) buf[i] = GUARD;

	u32 *keep = canvas;
	canvas = buf + (size_t)MAX_R * w;
	int saveR = brushR;
	brushR = MAX_R;
	buildMask(brushR);
	for (int i = 0; i < 7; i++) stamp(cx[i], cy[i]);
	brushR = saveR;
	buildMask(brushR);
	canvas = keep;

	bool ok = true;
	for (size_t i = 0; i < n && ok; i++) {
		if (buf[i] == GUARD) continue;
		int  x = i % w, y = (int)(i / w) - MAX_R;
		bool near = false;
		for (int k = 0; k < 7; k++)
			near = near || (abs(x - cx[k]) <= MAX_R && abs(y - cy[k]) <= MAX_R);
		ok = near && y >= 0 && y < h;
	}
	free(buf);
	return ok;
}

static bool undoSelfTest(void)
{
	setActive(0); clearLayer();
	setActive(1); clearLayer();
	u32 h0 = layerHash(0), g0 = layerHash(1);

	setActive(1);
	undoPush();
	stamp(10, 10);
	stamp(CANVAS_W - 10, CANVAS_H - 10);
	u32 g1 = layerHash(1);
	if (g1 == g0) return false;             // o proprio teste precisa mudar algo

	// desfazer tem que agir na camada 1 mesmo com a 0 ativa
	setActive(0);
	undoDo();
	if (layerHash(1) != g0) return false;
	if (layerHash(0) != h0) return false;   // e nao pode encostar na 0
	undoRedo();
	if (layerHash(1) != g1) return false;
	undoDo();
	if (layerHash(1) != g0) return false;

	// um traco novo depois de desfazer tem que descartar o refazer
	setActive(1);
	undoPush();
	stamp(CANVAS_W / 2, CANVAS_H / 2);
	u32 g2 = layerHash(1);
	undoRedo(); if (layerHash(1) != g2) return false;   // nao ha refazer
	undoDo();   if (layerHash(1) != g0) return false;

	undoClear();
	setActive(1); clearLayer();
	setActive(0); clearLayer();
	return true;
}

// Cem tracos pequenos, todos desfeitos ate o estado inicial e refeitos.
static bool undoDeepSelfTest(void)
{
	int sr = brushR;
	setActive(0); clearLayer();
	brushR = 2; buildMask(brushR);
	u32 h0 = layerHash(0);
	for (int i = 0; i < 100; i++) {
		undoPush();
		stamp(10 + i % 20 * 15, 10 + i / 20 * 40);
		undoFlush();
	}
	u32 h1 = layerHash(0);
	bool ok = undoCount == 100 && h1 != h0;
	for (int i = 0; i < 100; i++) undoDo();
	ok = ok && layerHash(0) == h0;
	for (int i = 0; i < 100; i++) undoRedo();
	ok = ok && layerHash(0) == h1;

	brushR = sr; buildMask(brushR);
	undoClear();
	clearLayer();
	return ok;
}

// Na mascara o pincel esconde e a borracha mostra, sem tocar nos pixels.
static bool maskSelfTest(void)
{
	int  sr = brushR; u32 sc = brushRGB; bool se = eraser;
	setActive(0); clearLayer();
	eraser = false; brushRGB = 0x000000; brushR = 8; buildMask(brushR);
	stamp(50, 50);
	u32 h = layerHash(0);
	size_t at = 50 * CANVAS_W + 50;

	bool ok = !opMaskNew() && maskEdit;
	if (ok) {
		u8 *m = layer[0].mask;
		undoPush(); paintMask = m; stamp(50, 50); paintMask = NULL; undoFlush();
		ok = m[at] == 0 && layerHash(0) == h && pickColor(50, 50) == 0xFFFFFF;
		eraser = true;
		undoPush(); paintMask = m; stamp(50, 50); paintMask = NULL; undoFlush();
		ok = ok && m[at] == 255 && pickColor(50, 50) == 0x000000;
		undoDo();
		ok = ok && layer[0].mask[at] == 0;
		undoDo(); undoDo();                    // o traco e a criacao
		ok = ok && !layer[0].mask;
	}

	brushR = sr; brushRGB = sc; eraser = se; buildMask(brushR);
	undoClear();
	clearLayer();
	return ok;
}

// Com o alfa bloqueado a tinta so troca a cor do que ja existe.
static bool alphaLockSelfTest(void)
{
	int  sr = brushR, so = opacity; u32 sc = brushRGB; bool se = eraser;
	setActive(0); clearLayer();
	eraser = false; opacity = 255; brushRGB = 0x000000; brushR = 8; buildMask(brushR);
	stamp(50, 50);
	keepAlpha = true;
	brushRGB = 0xFF0000;
	stamp(50, 50); stamp(150, 50);
	bool ok = canvas[50 * CANVAS_W + 50] == RGBA8(255, 0, 0, 255) && !canvas[50 * CANVAS_W + 150];
	eraser = true;
	stamp(50, 50);
	ok = ok && canvas[50 * CANVAS_W + 50] == RGBA8(255, 0, 0, 255);
	keepAlpha = false;
	brushR = sr; opacity = so; brushRGB = sc; eraser = se; buildMask(brushR);
	clearLayer();
	return ok;
}

// Cinco camadas num tamanho que nao e o da tela: desenha, grava em v2 na
// memoria, abre de volta e compara.
static bool docSelfTest(void)
{
	int limit = doc.limit;
	doc.limit = 5;
	// a quinta entra depois; uma sexta passaria do limite
	bool grew = docFresh(200, 150, 4) && layerSetKind(&layer[3], LK_RASTER);
	if (grew) {
		setActive(3);
		grew = !opNew(LK_VECTOR) && opNew(LK_RASTER) != NULL && doc.n == 5;
	}
	doc.limit = limit;
	undoClear();
	if (!grew) return false;
	for (int i = 0; i < 4; i++) {
		setActive(i);
		stamp(30 + i * 40, 40 + i * 25);
	}
	setActive(4);
	bool ok = layer[4].kind == LK_VECTOR &&
	          shapeBuild(&layer[4].path[0], SH_ELLIPSE, 40, 40, 150, 110, 8, 0x3060C0);
	if (ok) {
		layer[4].paths = layer[4].pathsHi = 1;
		nodeSetWidth(&layer[4].path[0], 0, 20);
		bakeLayer(4);
	}
	layer[1].hidden = true;
	layer[2].locked = true;
	layer[3].opacity = 128;
	strcpy(layer[0].name, "fundo");
	u32 h[5];
	for (int i = 0; i < 5; i++) h[i] = layerHash(i);

	size_t len = 0;
	u8 *raw = docSerialize(2, &len);
	ProjHdr hd = { PROJ_VER, 200, 150, 5, 2 };
	ok = ok && raw && docFresh(DOC_W, DOC_H, DOC_LAYERS) && docParse(raw, len, &hd);
	free(raw);
	ok = ok && doc.n == 5 && doc.w == 200 && doc.h == 150 && active == 2 &&
	     layer[1].hidden && layer[2].locked && layer[3].opacity == 128 &&
	     !strcmp(layer[0].name, "fundo") && layer[4].paths == 1 && layer[4].path[0].n[0].w;
	for (int i = 0; ok && i < 5; i++) ok = layerHash(i) == h[i];
	return docFresh(DOC_W, DOC_H, DOC_LAYERS) && ok;
}

static bool opacitySelfTest(void)
{
	int  sr = brushR, so = opacity; u32 sc = brushRGB;
	setActive(0); clearLayer();
	brushR = 8; buildMask(brushR); brushRGB = 0xFF0000; opacity = 128;
	strokeBegin();
	stamp(50, 50); stamp(50, 50);
	stroking = false;
	u32 px = canvas[50 * CANVAS_W + 50];
	brushR = sr; brushRGB = sc; opacity = so; buildMask(brushR);
	clearLayer();
	return px == RGBA8(255, 0, 0, 128);
}

static bool colorSelfTest(void)
{
	return hsv2rgb(  0, 1, 1) == 0xFF0000 &&
	       hsv2rgb( 60, 1, 1) == 0xFFFF00 &&
	       hsv2rgb(120, 1, 1) == 0x00FF00 &&
	       hsv2rgb(240, 1, 1) == 0x0000FF &&
	       hsv2rgb(  0, 0, 1) == 0xFFFFFF &&
	       hsv2rgb(  0, 0, 0) == 0x000000;
}

// A borracha tem que zerar o alpha, nao so pintar de branco: num papel branco
// os dois parecem iguais, mas so um deixa a camada de baixo aparecer.
static bool eraserSelfTest(void)
{
	int  sr = brushR; u32 sc = brushRGB; bool se = eraser;
	setActive(0); clearLayer();

	eraser = false; brushRGB = 0x000000; brushR = 8; buildMask(brushR);
	stamp(50, 50);
	u32 painted = layer[0].px[50 * CANVAS_W + 50];

	eraser = true;
	stamp(50, 50);
	u32 erased = layer[0].px[50 * CANVAS_W + 50];

	brushR = sr; brushRGB = sc; eraser = se; buildMask(brushR);
	clearLayer();
	return (painted & 0xFF) == 0xFF && (erased & 0xFF) == 0x00;
}

// ------------------------------------------------------------- exportar
//
// Achata as tres camadas sobre o papel branco e grava um PNG em
// sdmc:/3dsilu/. O nome e o primeiro livre: nunca sobrescreve desenho.

static int  flashFrames;
static bool flashOk;
static const char *lockMsg;       // por que a acao nao aconteceu
static int  lockFrames;

static void lockWarn(const char *msg)
{
	lockMsg = msg;
	lockFrames = 60;
	flashOk = false;
	flashFrames = 60;
}


// ------------------------------------------------- captura vetorial

static float sampX[SAMP_MAX], sampY[SAMP_MAX], sampF[SAMP_MAX];   // F: fator de espessura
static int   sampN;

static void sampAdd(float x, float y, float f)
{
	if (sampN > 0) {
		float dx = x - sampX[sampN - 1], dy = y - sampY[sampN - 1];
		if (dx * dx + dy * dy < 2.25f / (vz * vz)) return;      // < 1,5 px: o RDP jogaria fora
	}
	if (sampN >= SAMP_MAX) {                        // cheio: fica com uma de cada duas
		for (int i = 0; i * 2 < sampN; i++) {
			sampX[i] = sampX[i * 2]; sampY[i] = sampY[i * 2]; sampF[i] = sampF[i * 2];
		}
		sampN /= 2;
	}
	sampX[sampN] = x; sampY[sampN] = y; sampF[sampN] = f; sampN++;
}

// Fecha o traco numa camada vetorial: ajusta a curva, guarda e reassa a
// camada inteira - e a reassada que troca o traco cru pela curva ajustada.
static void vectorCommit(void)
{
	Layer *L = &layer[active];
	u16 before = L->paths;
	if (sampN >= 2 && L->paths < PATHS_MAX) {
		Path np;
		if (pathFit(&np, sampX, sampY, sampN, RDP_TOL / vz, (u8)(brushR * 2), brushRGB | ((u32)(255 - opacity) << 24))) {
			np.brush = docBrushIndex(&toolBrush[0]);
			// a espessura que a velocidade deu fica nos nos
			for (int i = 0; toolBrush[0].speedSize && i < np.count; i++) {
				int   at = 0;
				float best = 1e30f;
				for (int j = 0; j < sampN; j++) {
					float dx = sampX[j] - (float)np.n[i].x / SUB, dy = sampY[j] - (float)np.n[i].y / SUB;
					if (dx * dx + dy * dy < best) { best = dx * dx + dy * dy; at = j; }
				}
				nodeSetWidth(&np, i, np.width * sampF[at]);
			}
			Aff sym[SYM_MAX];
			int n = symBuild(&guides, sym);
			if (addMirrored(L, &np, sym, n, guides.sym, guides.live) < n)
				lockWarn("Camada cheia: sem as c\xC3\xB3pias");
		}
	}
	// toque parado nao vira caminho: tira o passo de desfazer vazio
	if (L->paths == before) undoDrop();
	bakeLayer(active);
	sampN = 0;
}

static bool shapeCurrent(Path *p)
{
	// na mascara a cor nao conta: a previa sai em cinza
	if (!shapeBuild(p, tool, sx0, sy0, sx1, sy1, (u8)(brushR * 2),
	                (maskEdit ? 0x808080 : brushRGB) | ((u32)(255 - opacity) << 24))) return false;
	if (shapeFilled && p->closed) p->filled = true;
	return true;
}

// As formas usam o pincel escolhido, sem o que depende do gesto: borrar,
// velocidade e as pontas afinadas.
static Brush shapeBrush(void)
{
	Brush b = toolBrush[0];
	if (b.mix) return BRUSH_PLAIN;
	b.speedSize = b.speedOpacity = 0;
	b.taperIn = b.taperOut = 0;
	return b;
}

// Poe um caminho pronto no desenho, com as copias da simetria: caminho numa
// camada vetorial, pixels na raster e na mascara. Fica com p->n; quem chama ja
// empilhou o desfazer. Devolve quantos caminhos entraram.
static int placePath(Path *p, const Brush *sb)
{
	Layer *L = &layer[active];
	if (!(maskEdit && L->mask) && L->kind == LK_VECTOR) {
		Aff sym[SYM_MAX];
		int n = symBuild(&guides, sym);
		p->brush = docBrushIndex(sb);
		int made = addMirrored(L, p, sym, n, guides.sym, guides.live);
		if (made < n) lockWarn("Camada cheia: sem as c\xC3\xB3pias");
		bakeLayer(active);
		return made;
	}
	paintSymN = symBuild(&guides, paintSym);
	bakePathWith(active, p, maskEdit ? L->mask : NULL, sb);
	paintSymN = 1;
	pathFree(p);
	return 0;
}

// Em camada vetorial a forma vira um caminho e fica selecionada, como no
// Figma. Na raster ela vira pixels.
static void shapeCommit(void)
{
	Path p;
	if (fabsf(sx1 - sx0) < 3 && fabsf(sy1 - sy0) < 3) return;      // so um toque
	Layer *L = &layer[active];
	if (L->kind == LK_VECTOR && !maskEdit && L->paths >= PATHS_MAX) return;
	if (!shapeCurrent(&p)) return;
	undoPush();
	Brush sb = shapeBrush();
	int made = placePath(&p, &sb);
	if (made) {
		selMode = true; fromShape = true; nodeIdx = -1;
		selPath = L->paths - made;
		curX = sx1; curY = sy1;
	}
}

// Mover: arrastar anda pela vista e, como no Figma, tocar escolhe um caminho.
// Partindo de uma camada raster, vai para a vetorial mais alta e volta para a
// de origem ao sair; sem nenhuma vetorial, so a vista anda.
static void moveEnter(void)
{
	int li = active;
	if (layer[li].kind != LK_VECTOR) {
		li = doc.n - 1;
		while (li >= 0 && (layer[li].kind != LK_VECTOR || layerShut(li))) li--;
	}
	if (li < 0) li = active;
	if (li != active) { moveFrom = active; setActive(li); }
	selMode = true; fromShape = false; dropper = false;
	maskEdit = false;
	selPath = nodeIdx = -1;
	hand = false;
	// o cursor nasce no meio do que esta a vista, para ela nao pular
	curX = fminf(fmaxf(vx + SCR_W / vz / 2, 0), CANVAS_W - 1);
	curY = fminf(fmaxf(vy + SCR_H / vz / 2, 0), CANVAS_H - 1);
}

static void moveLeave(void)
{
	selMode = false; fromShape = false;
	selPath = -1;
	if (moveFrom >= 0) { setActive(moveFrom); moveFrom = -1; }
}

static void panelOpenSel(int pi)
{
	const Path *p = &layer[active].path[pi];
	saved.rgb = brushRGB; saved.h = colH; saved.s = colS; saved.v = colV;
	saved.op = opacity; saved.r = brushR;
	brushRGB = p->rgba & 0xFFFFFF;
	rgb2hsv(brushRGB, &colH, &colS, &colV);
	opacity = 255 - (p->rgba >> 24);
	brushR = p->width / 2 < 1 ? 1 : p->width / 2 > MAX_R ? MAX_R : p->width / 2;
	buildMask(brushR);
	pickSel = pi;
	pickPushed = pickColorSet = pickWidthSet = false;
	pickRgba0 = brushRGB | ((u32)(255 - opacity) << 24);
	pickWidth0 = brushR * 2;
}

static void panelApplySel(void)
{
	Layer *L = &layer[active];
	if (pickSel < 0 || pickSel >= L->paths) return;
	u32 rgba = brushRGB | ((u32)(255 - opacity) << 24);
	// so o que foi mexido vai para o grupo: mudar a cor nao iguala espessuras
	pickColorSet = pickColorSet || rgba != pickRgba0;
	pickWidthSet = pickWidthSet || brushR * 2 != pickWidth0;
	bool change = false;
	for (int i = 0; i < L->paths; i++)
		if (inUnit(L, i, pickSel))
			change = change || (pickColorSet && L->path[i].rgba != rgba) ||
			         (pickWidthSet && L->path[i].width != brushR * 2);
	if (!change) return;
	if (!pickPushed) {                              // um passo por abertura
		if (!unitUndoPush(pickSel)) return;
		pickPushed = true;
	}
	for (int i = 0; i < L->paths; i++) {
		if (!inUnit(L, i, pickSel)) continue;
		if (pickColorSet) L->path[i].rgba = rgba;
		if (pickWidthSet) {
			L->path[i].width = brushR * 2;
			L->path[i].style &= ~PS_NOLINE;      // quem escolhe espessura quer contorno
		}
	}
	bakeLayer(active);
	projDirty = tlPending = true;
}

static void panelCloseSel(void)
{
	brushRGB = saved.rgb; colH = saved.h; colS = saved.s; colV = saved.v;
	opacity = saved.op; brushR = saved.r;
	buildMask(brushR);
	pickSel = -1;
}

// Digitar o valor, como no campo do Figma.
static void panelTypeWidth(void)
{
	static SwkbdState kb;
	char s[4] = "", now[4];
	swkbdInit(&kb, SWKBD_TYPE_NUMPAD, 2, 2);
	snprintf(now, sizeof now, "%d", brushR * 2);
	swkbdSetInitialText(&kb, now);
	swkbdSetHintText(&kb, "espessura de 2 a 64");
	if (swkbdInputText(&kb, s, sizeof s) != SWKBD_BUTTON_CONFIRM) return;
	int w = atoi(s);
	if (w <= 0) return;
	brushR = (w + 1) / 2 > MAX_R ? MAX_R : (w + 1) / 2;
	buildMask(brushR);
}

// ------------------------------------------------------------- arquivos

// Primeiro nome livre desenhoNNN.<ext>: nunca sobrescreve.
static bool freeName(char *path, size_t len, const char *ext)
{
	mkdir("sdmc:/3dsilu", 0777);
	for (int n = 0; n < 1000; n++) {
		snprintf(path, len, "sdmc:/3dsilu/desenho%03d.%s", n, ext);
		FILE *t = fopen(path, "rb");
		if (!t) return true;
		fclose(t);
	}
	return false;
}

// SVG nao tem traco de largura variavel: o contorno vira forma preenchida, um
// trapezio por pedaco e um circulo por junta, todos girando no mesmo sentido
// para a regra "nonzero" somar em vez de furar.
static void svgDot(FILE *f, float x, float y, float r)
{
	fprintf(f, "M %.2f %.2f a %.2f %.2f 0 1 0 %.2f 0 a %.2f %.2f 0 1 0 %.2f 0 Z ",
	        x - r, y, r, r, 2 * r, r, r, -2 * r);
}

static void svgTaper(FILE *f, const Path *p)
{
	fprintf(f, "<path fill=\"#%06lx\" d=\"", (unsigned long)(p->rgba & 0xFFFFFF));
	for (int s = 0; s < pathSegs(p); s++) {
		const Node *a = &p->n[s], *b = &p->n[(s + 1) % p->count];
		float wa = nodeWidth(p, s), wb = nodeWidth(p, (s + 1) % p->count);
		int   st = bezierSteps(a, b);
		float ax, ay;
		bezierPoint(a, b, 0.0f, &ax, &ay);
		if (s == 0) svgDot(f, ax, ay, wa * 0.5f * 0.85f);
		for (int k = 1; k <= st; k++) {
			float bx, by;
			bezierPoint(a, b, (float)k / st, &bx, &by);
			float r0 = (wa + (wb - wa) * (k - 1) / st) * 0.5f * 0.85f;
			float r1 = (wa + (wb - wa) * k / st) * 0.5f * 0.85f;
			float q[8];
			if (taperQuad(ax, ay, r0, bx, by, r1, q))
				fprintf(f, "M %.2f %.2f L %.2f %.2f L %.2f %.2f L %.2f %.2f Z ",
				        q[0], q[1], q[2], q[3], q[4], q[5], q[6], q[7]);
			svgDot(f, bx, by, r1);
			ax = bx; ay = by;
		}
	}
	fprintf(f, "\"/>\n");
}

// A mascara (e o recorte) de uma camada como imagem dentro do SVG: o quanto
// aparece de cada pixel vira o brilho dele.
static bool svgMask(FILE *f, int li)
{
	size_t n = (size_t)CANVAS_W * CANVAS_H, len = 0;
	u32 *gray = (u32 *)malloc(n * 4);
	if (!gray) return false;
	int base = clipBase(li);
	for (size_t k = 0; k < n; k++) {
		u32 v = layer[li].mask ? layer[li].mask[k] : 255;
		if (base >= 0) v = v * ownAlpha(&layer[base], k) / 255;
		u8 *d = (u8 *)&gray[k];
		d[0] = d[1] = d[2] = v; d[3] = 255;
	}
	u8 *png = pngEncode((const u8 *)gray, CANVAS_W, CANVAS_H, &len);
	free(gray);
	if (!png) return false;
	fprintf(f, "<mask id=\"m%d\" maskUnits=\"userSpaceOnUse\" x=\"0\" y=\"0\" width=\"%d\" "
	           "height=\"%d\">\n<image width=\"%d\" height=\"%d\" "
	           "xmlns:xlink=\"http://www.w3.org/1999/xlink\" xlink:href=\"data:image/png;base64,",
	        li, CANVAS_W, CANVAS_H, CANVAS_W, CANVAS_H);
	base64Write(f, png, len);
	fprintf(f, "\"/>\n</mask>\n");
	free(png);
	return true;
}

// So as camadas vetoriais: a raster e rascunho e nao tem como virar curva. A
// camada com opacidade, modo, mascara ou recorte vai num grupo que os leva.
static bool exportSVG(void)
{
	static const char *css[BL_N] = {
		"normal", "multiply", "screen", "overlay", "darken", "lighten", "plus-lighter",
		"difference", "soft-light", "hard-light", "color-burn", "color-dodge", "hue",
		"saturation", "color", "luminosity",
	};
	char path[64];
	if (!freeName(path, sizeof path, "svg")) return false;
	FILE *f = fopen(path, "w");
	if (!f) return false;

	fprintf(f, "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"%d\" height=\"%d\" "
	           "viewBox=\"0 0 %d %d\">\n", CANVAS_W, CANVAS_H, CANVAS_W, CANVAS_H);
	bool whole = true;
	for (int i = 0; i < doc.n; i++) {
		if (layer[i].kind != LK_VECTOR || !layerSeen(i)) continue;
		bool masked = layer[i].mask || clipBase(i) >= 0;
		bool group = masked || layer[i].opacity != 255 || layer[i].blend;
		if (masked && !svgMask(f, i)) { whole = false; break; }
		if (group) {
			fprintf(f, "<g");
			if (masked) fprintf(f, " mask=\"url(#m%d)\"", i);
			if (layer[i].opacity != 255) fprintf(f, " opacity=\"%.2f\"", layer[i].opacity / 255.0);
			if (layer[i].blend) fprintf(f, " style=\"mix-blend-mode:%s\"", css[layer[i].blend]);
			fprintf(f, ">\n");
		}
		for (int k = 0, len; k < layer[i].paths; k += len) {
			const Path *p = &layer[i].path[k];
			len = runLen(layer[i].path, layer[i].paths, k);
			bool taper = len == 1 && !p->style && pathVariable(p), fill = p->closed && p->filled;
			double alpha = (255 - (p->rgba >> 24)) / 255.0;
			if (taper) {
				// preenchimento e contorno contam uma vez so na transparencia
				fprintf(f, "<g opacity=\"%.2f\">\n", alpha);
				if (!fill) { svgTaper(f, p); fprintf(f, "</g>\n"); continue; }
			}
			fprintf(f, "<path d=\"");
			for (int c = 0; c < len; c++) {
				const Path *q = &p[c];
				fprintf(f, "%sM %g %g", c ? " " : "", q->n[0].x / 8.0, q->n[0].y / 8.0);
				for (int s = 0; s < pathSegs(q); s++) {
					const Node *a = &q->n[s], *b = &q->n[(s + 1) % q->count];
					fprintf(f, " C %g %g %g %g %g %g",
					        (a->x + a->ox) / 8.0, (a->y + a->oy) / 8.0,
					        (b->x + b->ix) / 8.0, (b->y + b->iy) / 8.0,
					        b->x / 8.0, b->y / 8.0);
				}
				if (q->closed) fprintf(f, " Z");
			}
			if (taper) {
				fprintf(f, "\" fill-rule=\"evenodd\" fill=\"#%06lx\"/>\n",
				        (unsigned long)(p->rgba & 0xFFFFFF));
				svgTaper(f, p);
				fprintf(f, "</g>\n");
				continue;
			}
			const char *rule = p->style & PS_NONZERO ? "nonzero" : "evenodd";
			if (p->style & PS_NOLINE)
				fprintf(f, "\" fill-rule=\"%s\" fill=", rule);
			else
				fprintf(f, "\" stroke=\"#%06lx\" stroke-width=\"%g\" stroke-linecap=\"round\" "
				           "stroke-linejoin=\"round\" fill-rule=\"%s\" fill=",
				        (unsigned long)(p->rgba & 0xFFFFFF), p->width * 0.85, rule);
			if (fill) fprintf(f, "\"#%06lx\"", (unsigned long)(p->rgba & 0xFFFFFF));
			else      fprintf(f, "\"none\"");
			if (p->rgba >> 24) fprintf(f, " opacity=\"%.2f\"", alpha);
			fprintf(f, "/>\n");
		}
		if (group) fprintf(f, "</g>\n");
	}
	fprintf(f, "</svg>\n");
	bool ok = whole && !ferror(f);
	ok = (fclose(f) == 0) && ok;
	if (!ok) remove(path);
	for (int i = 0; ok && i < doc.n; i++)
		if (layer[i].kind == LK_VECTOR && layerSeen(i) && layerTextured(&layer[i])) {
			// o SVG so sabe o traco cheio
			lockWarn("SVG: pinc\xC3\xA9is viram tra\xC3\xA7o simples");
			lockFrames = 180;
			break;
		}
	return ok;
}

static bool exportPNG(void)
{
	char path[64];
	if (!freeName(path, sizeof path, "png")) return false;

	u8 *flat = (u8 *)malloc((size_t)CANVAS_W * CANVAS_H * 4);
	if (!flat) return false;

	flatten(flat);

	bool ok = pngWrite(path, flat, CANVAS_W, CANVAS_H);
	free(flat);
	return ok;
}

// ---------------------------------------------------------- suavizacao
//
// Quanto cada amostra puxa o traco: 1 segue a caneta, menos que isso atrasa e
// alisa o tremor. A escolha fica no cartao.

#define SMOOTH_N   4
#define SMOOTH_CFG "sdmc:/3dsilu/suavizacao.cfg"
static const float SMOOTH_K[SMOOTH_N] = { 1.0f, 0.6f, 0.35f, 0.18f };
static int smoothing = 1;

// O arquivo: o nivel, a corda e a media ("10801"); versoes antigas leem so o
// primeiro digito.
static void smoothLoad(void)
{
	FILE *f = fopen(SMOOTH_CFG, "rb");
	if (!f) return;
	char s[8] = "";
	size_t n = fread(s, 1, 6, f);
	fclose(f);
	if (n && s[0] >= '0' && s[0] < '0' + SMOOTH_N) smoothing = s[0] - '0';
	// '1' era o que se gravava quando vinha ligada sozinha: nao conta
	if (n >= 6) quickShapes = s[5] == '2';
	if (n < 5) return;
	int rope = (s[1] - '0') * 10 + s[2] - '0', avg = (s[3] - '0') * 10 + s[4] - '0';
	if (rope >= 0 && rope <= ROPE_MAX) ropeLen = rope;
	if (avg >= 1 && avg <= AVG_MAX) avgLen = avg;
}

static void smoothSave(void)
{
	mkdir("sdmc:/3dsilu", 0777);
	FILE *f = fopen(SMOOTH_CFG, "wb");
	if (!f) return;
	fprintf(f, "%d%02d%02d%d", smoothing, ropeLen, avgLen, quickShapes ? 2 : 0);
	fclose(f);
}

static void smoothSet(int n)
{
	smoothing = (n + SMOOTH_N) % SMOOTH_N;
	smoothSave();
}

// ------------------------------------------------------------- menu

static bool menuOpen;

#include "nitido.h"
#include "vista.h"
#include "home.h"
#include "elementos.h"
#include "menu.h"
#include "transformar.h"
#include "selecionar.h"
#include "estudio.h"
#include "balde.h"
#include "construir.h"
#include "referencias.h"

// Tela de cima: as quatro ferramentas e, acima delas, o botao do menu.
static void drawBar(C2D_TextBuf buf)
{
	static const char *const key[TAB_N] = { "<", "^", "_", ">" };     // as setas
	C2D_DrawRectSolid(0, UI_HINT_Y, 0.6f, 400, UI_HINT_H, UI_BG);
	float x = 4 + uiKey(buf, "L", 4, UI_HINT_Y + 3, 0.65f, UI_SURF2, UI_TEXT, true);
	C2D_Text t;
	uiTextW(buf, &t, "menu", 0.45f);
	uiText(&t, x + 5, UI_HINT_Y + 3, 0.7f, 0.45f, UI_MUTED);
	C2D_Text name;                      // o pincel em uso
	float nw = uiTextW(buf, &name, bucketMode ? "Balde" : toolBrush[eraser].name, 0.45f);
	uiText(&name, 394 - nw, UI_HINT_Y + 3, 0.7f, 0.45f, UI_TEXT);
	uiTabs(buf, shapeWin ? TAB_SHAPES : curTool(), key);
}

// ---------------------------------------------------------------- main

int main(void)
{
	gfxInitDefault();
	C3D_Init(C3D_DEFAULT_CMDBUF_SIZE * 4);
	C2D_Init(C2D_DEFAULT_MAX_OBJECTS * 4);   // vetor ampliado usa muitas primitivas
	C2D_Prepare();

	C3D_RenderTarget *top = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
	C3D_RenderTarget *bot = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);

	// quanto cabe neste aparelho
	bool isNew = false;
	APT_CheckNew3DS(&isNew);
	limits = limitsFor(isNew, envGetHeapSize(), DOC_W, DOC_H);
	doc.limit = limits.layers;
	undoLimit = limits.undoBytes;
	if (!docFresh(DOC_W, DOC_H, DOC_LAYERS) || !vistaSetup(DOC_W, DOC_H)) {
		gfxExit();                    // sem memoria nem para abrir
		return 1;
	}
	refLoad(&ref, "sdmc:/3dsilu/referencia.png");   // sem arquivo, sem referencia
	brushRGB = hsv2rgb(colH, colS, colV);
	romfsInit();
	libLoad("romfs:/pinceis", "sdmc:/3dsilu/pinceis");   // sem eles, fica o simples
	toolBrush[0] = toolBrush[1] = BRUSH_PLAIN;

	buildMask(brushR);
	bool healthy = clipSelfTest();
	if (healthy) healthy = colorSelfTest();
	if (healthy) healthy = eraserSelfTest();
	if (healthy) healthy = opacitySelfTest();
	if (healthy) healthy = vetorSelfTest();
	if (healthy) healthy = pickSelfTest();
	if (healthy) healthy = editSelfTest();
	if (healthy) healthy = xformSelfTest();
	if (healthy) healthy = fillSelfTest();
	if (healthy) healthy = shapeSelfTest();
	if (healthy) healthy = undoSelfTest();
	if (healthy) healthy = undoDeepSelfTest();
	if (healthy) healthy = maskSelfTest();
	if (healthy) healthy = alphaLockSelfTest();
	if (healthy) healthy = docSelfTest();
	projDirty = tlPending = false;   // os autotestes mexem no desfazer, nao no desenho
	busyRT = bot;             // daqui em diante o trabalho demorado mostra spinner
	meshInit();
	vistaFloat = meshDraw;
	smoothLoad();

	if (!healthy)
		for (int i = 0; i < CANVAS_W * CANVAS_H; i++)
			layer[0].px[i] = RGBA8(255, 0, 0, 255);

	// comeca na tela inicial (se um autoteste falhar, vai direto ao vermelho)
	bool atHome = healthy;
	int  still = 0;                       // quadros sem nada mudar embaixo
	float seen[5] = { 0, 0, 0, 0, 1 };
	if (atHome) filesRefresh(NULL);

	C2D_TextBuf textBuf = C2D_TextBufNew(1024);
	int   pen = 0;        // 0 fora, 1 primeira amostra descartada, 2 desenhando, 3 ignorar
	float px = 0, py = 0, lx = 0, ly = 0;
	float penK = 0;       // velocidade do traco, de 0 a 1
	int   rawX = 0, rawY = 0;
	u64   penTick = 0;
	bool  aiming = false;   // traco assistido pela perspectiva

	while (aptMainLoop()) {
		hidScanInput();
		u32 kDown = hidKeysDown(), kHeld = hidKeysHeld(), kUp = hidKeysUp();


		if (atHome) {
			bool open = false;
			if (!homeInput(kDown, &open)) break;
			if (open) { atHome = false; pen = 3; idleFrames = 0; swallow = true; }
			kDown = kHeld = kUp = 0;       // nada vaza para o editor
		}
		// o toque que uma janela ou botao consumiu nao chega ao canvas
		if (swallow) {
			if (!(hidKeysHeld() & KEY_TOUCH)) swallow = false;
			kDown &= ~KEY_TOUCH; kHeld &= ~KEY_TOUCH; kUp &= ~KEY_TOUCH;
		}
		int modal = menuOpen ? 1 : picker ? 2 : shapeWin ? 3 : elemOpen ? 4 : brushScreen ? 5 : 0;

		// L e as setas valem em todo o editor, menos no meio de um traco. So o
		// D-pad: KEY_UP e companhia incluem o Circle Pad, que e o zoom
		if (!atHome && healthy && pen != 1 && pen != 2 && pen != 4 && !drag && !grabbed) {
			if (kDown & KEY_L) {
				if (menuOpen) menuOpen = false;
				else          menuShow();
			} else if (buildMode && !menuOpen && (kDown & KEY_DDOWN)) {
				buildBack();
			} else if (kDown & KEY_DLEFT) setTool(TAB_MOVE);
			else if (kDown & KEY_DUP)     setTool(TAB_PEN);
			else if (kDown & KEY_DDOWN)   setTool(TAB_ERASE);
			else if (kDown & KEY_DRIGHT)  setTool(TAB_SHAPES);
		}

		// Circle Pad: cima/baixo e zoom; para os lados, a espessura do no
		circlePosition pad = { 0, 0 };
		if (!atHome) hidCircleRead(&pad);
		int padX = abs(pad.dx), padY = abs(pad.dy);
		if (nodeMode && !menuOpen && !picker && !grabbed && nodeIdx >= 0 &&
		    selPath >= 0 && selPath < layer[active].paths && padX > 40 && (padHeld || padX > padY))
			nodeWidthPad(pad.dx);
		else
			padHeld = 0;
		if (buildMode == BM_GUIDES && !menuOpen) {
			guidePad(pad.dy);
		} else if (!atHome && !elemOpen && !brushScreen) {
			static bool zoomHold;          // parou em 1x: so segue depois de soltar
			if (padY <= 30) zoomHold = false;
			float nz = vz;
			if (padY > 30 && !padHeld && !zoomHold) {
				// no curso todo, dobra em cerca de meio segundo
				nz = fminf(fmaxf(vz * powf(2.0f, pad.dy / 4500.0f), ZOOM_MIN), ZOOM_MAX);
				// 1x e uma parada, para quem chega por qualquer lado
				if ((pad.dy < 0 && vz > 1 && nz < 1.03f) || (pad.dy > 0 && vz < 1 && nz > 0.97f)) nz = 1;
			}
			if (nz != vz && pen != 2 && pen != 4 && !drag && !areaDragging && !xfGrab && !lqPen && !bkPen) {
				// o ponto de ancora fica parado na tela: o ultimo toque na selecao
				// e nos nos, quando visivel; senao o centro
				float ax = vx + SCR_W / vz / 2, ay = vy + SCR_H / vz / 2;
				if ((selMode || nodeMode) && curX >= vx && curX <= vx + SCR_W / vz &&
				    curY >= vy && curY <= vy + SCR_H / vz) { ax = curX; ay = curY; }
				vx = ax - (ax - vx) * vz / nz;
				vy = ay - (ay - vy) * vz / nz;
				vz = nz;
				if (nz == 1) { vx = vy = 0; zoomHold = true; }   // o papel inteiro, no lugar
			}
			// afastar ate o fim centra o papel
			if (vz <= ZOOM_MIN && pad.dy < -30 && !padHeld) {
				vx = (CANVAS_W - SCR_W / vz) / 2;
				vy = (CANVAS_H - SCR_H / vz) / 2;
			}
			viewClamp();
		}

		// quem esta usando botao, caneta ou pad nao esta parado
		if (hidKeysDown() || (hidKeysHeld() & KEY_TOUCH) || padY > 30 || padHeld) idleFrames = 0;
		else idleFrames++;
		if (healthy && !atHome && projDirty && pen != 2 && !xfMode && buildMode != BM_TEXT &&
		    idleFrames > 120) {
			// so avisa que esta gravando quando o ultimo salvamento demorou
			static u64 saveCost;
			if (saveCost > BUSY_AFTER) busyDraw();
			u64 t0 = svcGetSystemTick();
			flashOk = projDoSave();   // autosave na pausa, nunca no meio do traco
			saveCost = svcGetSystemTick() - t0;
			flashFrames = 60;
		}

		touchPosition tp = { 0, 0 };
		if (kDown & KEY_TOUCH) hidTouchRead(&tp);

		if (elemOpen) {
			elemInput(kDown, kHeld);
			pen = 3;                      // o toque na lista nao desenha
		} else if (menuOpen) {
			if (menuInput(kDown, kHeld)) { atHome = true; filesRefresh(curName); }
			pen = 3;                      // o toque que fechou o menu nao desenha
		} else if (brushScreen) {
			brushInput(kDown, kHeld);
			pen = 3;
		} else if (picker) {
			if (kHeld & KEY_TOUCH) {
				touchPosition t;
				hidTouchRead(&t);
				bool inside = t.px >= PK_X && t.px < PK_X + PK_W &&
				              t.py >= PK_Y && t.py < PK_Y + PK_H;
				if (!inside) {
					if (kDown & KEY_TOUCH) {          // tocar fora fecha
						picker = false;
						menuOpen = pickBack;          // e volta para o menu
					}
				} else {
					int r = brushR;
					int wants = pickerTouch(t.px, t.py, &colH, &colS, &colV, &opacity, &r);
					if (wants == PICK_DROPPER) {
						if (pickSel < 0) {
							picker = false;
							buildLeave();
							if (curTool() == TAB_MOVE) setTool(TAB_PEN);
							areaLeave();
							dropper = true;
						}
					} else if (wants == PICK_TYPE) {
						if (kDown & KEY_TOUCH) panelTypeWidth();
					} else {
						if (r != brushR) { brushR = r; buildMask(brushR); }
						u32 rgb = hsv2rgb(colH, colS, colV);
						if (t.py >= SV_Y && !(t.px >= OP_X && t.py < SW_Y)) {
							brushRGB = rgb;
							eraser = false;      // escolher cor e querer pintar
						}
					}
				}
			}
			if (pickSel >= 0) {
				panelApplySel();
				if (!picker) panelCloseSel();
			}
			pen = 3;
		} else if (shapeWin) {
			if (kDown & KEY_TOUCH) {
				int hit = shapeWinHit(tp.px, tp.py);
				if      (hit == SHW_OUTSIDE) shapeWin = false;
				else if (hit == SHW_OUTLINE) shapeFilled = false;
				else if (hit == SHW_FILLED)  shapeFilled = true;
				else if (hit != SHW_NONE)  { tool = hit; eraser = false; shapeWin = false; }
			}
			pen = 3;                      // o toque na janela nao desenha
		} else if (buildMode) {
			buildInput(kDown, kHeld);
			pen = 3;                      // nada disso e traco
		} else if ((kDown & KEY_TOUCH) && assistChip() && tp.px >= AC_X && tp.px < AC_X + AC_W &&
		           tp.py >= AC_Y && tp.py < AC_Y + AC_H) {
			guides.assist = !guides.assist;
			guidesTouched();
			swallow = true;
			pen = 3;
		} else if ((kDown & KEY_TOUCH) && tp.py >= SB_Y && barShown()) {
			barPress(tp.px);
			swallow = true;
		} else if (xfMode) {
			xformInput(kDown, kHeld);
			pen = 3;                      // nada disso pinta
		} else if (areaMode) {
			areaInput(kDown, kHeld);
			pen = 3;
		} else if (bucketMode && !dropper) {
			bucketInput(kDown, kHeld);
			pen = 3;
		} else if (nodeMode) {
			Layer *L = &layer[active];
			Path  *p = (selPath >= 0 && selPath < L->paths) ? &L->path[selPath] : NULL;
			if (!p) {
				nodeMode = false; selMode = true;
			} else {
				// caneta: tocar escolhe o no ou a alca; arrastar leva; soltar larga
				if (!(kHeld & KEY_TOUCH)) {
					grabbed = nodeCand = GRAB_NONE;
					hand = false;
				} else {
					touchPosition t;
					hidTouchRead(&t);
					float tx = vx + t.px / vz, ty = vy + t.py / vz;
					if (kDown & KEY_TOUCH) {
						curX = dragX = tx; curY = dragY = ty;
						int i;
						nodeCand = nodePick(p, tx, ty, nodeIdx, &i);
						if (nodeCand) nodeIdx = i;
						hand = !nodeCand;              // fora de no e alca
						handMoved = false;
						handX = t.px; handY = t.py;
					} else if (!grabbed && nodeCand) {
						float dx = tx - dragX, dy = ty - dragY;
						if (dx * dx + dy * dy >= 9.0f / (vz * vz) &&      // um toque nao desloca
						    nodeUndoPush()) {
							p = &L->path[selPath];
							grabbed = nodeCand;
						}
					}
					if (grabbed) {
						curX = fminf(fmaxf(tx, 0), CANVAS_W - 1);
						curY = fminf(fmaxf(ty, 0), CANVAS_H - 1);
						if (grabbed == GRAB_NODE) guideSnap(&guides, &curX, &curY);
						nodeMoveTo(p, nodeIdx, grabbed, curX, curY);
						nodeEdited();
					} else if (hand) {
						handDrag(t.px, t.py);
					}
				}
				hover = grabbed; hoverIdx = nodeIdx;
			}
		} else if (selMode) {
			Layer *L = &layer[active];
			touchPosition t = { 0, 0 };
			if (kHeld & KEY_TOUCH) hidTouchRead(&t);
			float tx = vx + t.px / vz, ty = vy + t.py / vz;
			if (kDown & KEY_TOUCH) { curX = tx; curY = ty; dragX = tx; dragY = ty; }
			curX = fminf(fmaxf(curX, 0), CANVAS_W - 1);
			curY = fminf(fmaxf(curY, 0), CANVAS_H - 1);
			if (selPath >= L->paths) selPath = -1;

			// alcas: a bolinha gira; as da caixa redimensionam pelo lado oposto
			if (kDown & KEY_TOUCH) {
				rz = -1; rot = rzMoved = false;
			}
			if ((kDown & KEY_TOUCH) && selPath >= 0) {
				float b[4], hx, hy;
				unitBBox(L, selPath, b);
				rotHandle(b, &hx, &hy);
				if ((t.px - hx) * (t.px - hx) + (t.py - hy) * (t.py - hy) <= 100) {
					rot = true;
					rotC[0] = (b[0] + b[2]) / 2; rotC[1] = (b[1] + b[3]) / 2;
					rotA0 = atan2f(ty - rotC[1], tx - rotC[0]);
					rzStart[0] = tx; rzStart[1] = ty;
				}
				float best = 81.0f / (vz * vz);             // 9 px de tela
				for (int i = 0; i < 8 && !rot; i++) {
					// num traco quase reto a alca do meio nao faria nada e
					// roubaria o arraste de quem pega pelo meio
					if ((HX[i] == .5f && b[3] - b[1] < 8) || (HY[i] == .5f && b[2] - b[0] < 8)) continue;
					float dx = tx - (b[0] + (b[2] - b[0]) * HX[i]), dy = ty - (b[1] + (b[3] - b[1]) * HY[i]);
					if (dx * dx + dy * dy < best) { best = dx * dx + dy * dy; rz = i; }
				}
				if (rz >= 0) {
					memcpy(rzBox, b, sizeof b);
					rzStart[0] = tx; rzStart[1] = ty;
				}
			}
			if (!(kHeld & KEY_TOUCH)) { rz = -1; rot = false; }
			if ((rz >= 0 || rot) && !(kDown & KEY_TOUCH) && selPath >= 0 && editBase) {
				float mx = tx - rzStart[0], my = ty - rzStart[1];
				if (!rzMoved && mx * mx + my * my >= 4.0f / (vz * vz) && unitUndoPush(selPath)) {
					editBaseBuild();
					rzMoved = drag = true;
				}
				if (rzMoved && rot) {
					float a = atan2f(ty - rotC[1], tx - rotC[0]) - rotA0;
					for (int i = 0; i < L->paths; i++) {
						if (!inUnit(L, i, selPath)) continue;
						memcpy(L->path[i].n, undoOrig(i), sizeof(Node) * L->path[i].count);
						pathTransformAbout(&L->path[i], rotC[0], rotC[1], a, 1.0f);
					}
					editDirty = true;
				} else if (rzMoved) {
					float w = rzBox[2] - rzBox[0], h = rzBox[3] - rzBox[1];
					float ax = rzBox[0] + w * (1 - HX[rz]), ay = rzBox[1] + h * (1 - HY[rz]);
					float kx = (HX[rz] != .5f && w >= 1) ? (rzBox[0] + w * HX[rz] + mx - ax) / (rzBox[0] + w * HX[rz] - ax) : 1;
					float ky = (HY[rz] != .5f && h >= 1) ? (rzBox[1] + h * HY[rz] + my - ay) / (rzBox[1] + h * HY[rz] - ay) : 1;
					if (kHeld & KEY_R) {                           // mantem a proporcao
						float k = HX[rz] == .5f ? ky : HY[rz] == .5f ? kx : fabsf(kx) > fabsf(ky) ? kx : ky;
						kx = ky = k;
					}
					if (fabsf(kx * w) < 2 && w >= 1) kx = 2 / w;   // nao colapsa
					if (fabsf(ky * h) < 2 && h >= 1) ky = 2 / h;
					for (int i = 0; i < L->paths; i++) {
						if (!inUnit(L, i, selPath)) continue;
						memcpy(L->path[i].n, undoOrig(i), sizeof(Node) * L->path[i].count);
						pathScaleAbout(&L->path[i], ax, ay, kx, ky);
					}
					editDirty = true;
				}
			}

			// Fora das alcas, o toque cai em dois casos. No que ja esta
			// selecionado: arrastar move, soltar sem arrastar edita o traco.
			// Em qualquer outro lugar: arrastar anda pela vista, soltar sem
			// arrastar escolhe o que estava embaixo (ou nada).
			if (kDown & KEY_TOUCH) {
				int  hit = pathPick(L->path, layerShut(active) ? 0 : L->paths, tx, ty, 4.0f / vz);
				bool onSel = hit >= 0 && selPath >= 0 && inUnit(L, hit, selPath);
				retap = onSel && !rot ? hit : -1;
				armed = rz < 0 && !rot && onSel;
				hand = rz < 0 && !rot && !onSel;
				handMoved = false;
				handHit = hit;
				handX = t.px; handY = t.py;
			}
			if (drag || rzMoved) retap = -1;

			if (hand && (kHeld & KEY_TOUCH)) {
				handDrag(t.px, t.py);
			} else if (hand) {
				if (!handMoved) {
					selPath = handHit < L->paths ? handHit : -1;
					fromShape = false;
				}
				hand = false;
			}

			// arrastar move o caminho; o limiar evita que um toque o desloque
			if (armed && (kHeld & KEY_TOUCH) && !(kUp & KEY_TOUCH) && selPath >= 0 && editBase) {
				float dx = tx - dragX, dy = ty - dragY;
				if (!drag && dx * dx + dy * dy >= 9.0f / (vz * vz) && unitUndoPush(selPath)) {
					editBaseBuild();
					drag = true;
				}
				if (drag && (dx || dy)) {
					for (int i = 0; i < L->paths; i++)
						if (inUnit(L, i, selPath)) pathTranslate(&L->path[i], dx, dy);
					curX = tx; curY = ty; dragX = tx; dragY = ty;
					editDirty = true;
				}
			}
			if (drag && !(kHeld & KEY_TOUCH)) { drag = false; editDirty = false; bakeLayer(active); }

			if (retap >= 0 && (kUp & KEY_TOUCH) && !drag && retap < L->paths) {
				selPath = retap;                       // num grupo, o membro tocado
				// numa figura de varios contornos, o mais perto do toque
				int head = runHead(L->path, retap), len = runLen(L->path, L->paths, head);
				for (int i = head; i < head + len; i++)
					if (pathDist2(&L->path[i], curX, curY) < pathDist2(&L->path[selPath], curX, curY))
						selPath = i;
				retap = selPath;
				nodeEnter(nodeNearest(&L->path[retap], curX, curY));
				retap = -1;
			}
		} else {
			// o toque ignorado so acaba quando a caneta sai
			if (pen == 3 && !(hidKeysHeld() & KEY_TOUCH)) pen = 0;

			if (kUp & KEY_TOUCH) {
				bool quick = pen == 2 && qsLive;
				// suavizacao forte, corda e media atrasam o traco: leva a ponta ate
				// onde a caneta parou
				if (pen == 2 && !quick && (smoothing >= 2 || ropeLen || avgLen > 1)) {
					float ex = lx, ey = ly;
					if (aiming) assistPush(&guides, 0, &ex, &ey);
					strokeMove(ex, ey, penK);
					sampAdd(ex, ey, speedSizeFactor(&toolBrush[0], penK));
				}
				if (pen == 2 && !quick) strokeClose();
				stroking = false;
				paintSymN = 1;
				if (pen == 4) shapeCommit();
				if (quick) { quickCommit(); sampN = 0; }
				else if (pen == 2 && layer[active].kind == LK_VECTOR && !maskEdit) vectorCommit();
				paintMask = NULL; keepAlpha = false; paintSel = NULL;
				pen = 0;                     // no release as coordenadas mentem
			} else if (healthy && pen != 3 && (kHeld & KEY_TOUCH)) {
				touchPosition t;
				hidTouchRead(&t);
				if (dropper) {
					// como no pincel, a primeira amostra do toque e descartada
					if (!(kDown & KEY_TOUCH)) {
						int x = (int)(vx + t.px / vz), y = (int)(vy + t.py / vz);
						if (x >= 0 && y >= 0 && x < CANVAS_W && y < CANVAS_H) {
							brushRGB = pickColor(x, y);
							rgb2hsv(brushRGB, &colH, &colS, &colV);
							eraser = false;
						}
						dropper = false;
						pen = 3;                 // o resto do toque nao pinta
					}
				} else if (layerShut(active)) {
					lockWarn(shutText(active));
					pen = 3;
				} else if (tool) {
					float x = vx + t.px / vz, y = vy + t.py / vz;
					if (pen == 0) {
						pen = 1;                         // primeira amostra descartada
					} else {
						if (pen == 1) { sx0 = x; sy0 = y; guideSnap(&guides, &sx0, &sy0); pen = 4; }
						sx1 = x; sy1 = y;
						guideSnap(&guides, &sx1, &sy1);
						if (kHeld & KEY_R) shapeLock(tool, sx0, sy0, &sx1, &sy1);
					}
				} else if (eraser && layer[active].kind == LK_VECTOR && !maskEdit) {
					// borracha em vetor apaga o caminho inteiro sob a caneta;
					// como no pincel, a primeira amostra e descartada
					if (!(kDown & KEY_TOUCH)) {
						int hit = pathPick(layer[active].path, layer[active].paths,
						                   vx + t.px / vz, vy + t.py / vz, brushR / vz + 2);
						if (hit >= 0) {
							static bool mark[PATHS_MAX];
							const Layer *L = &layer[active];
							for (int i = 0; i < L->paths; i++)
								mark[i] = runHead(L->path, i) == runHead(L->path, hit);
							pathsDelete(mark);
						}
					}
				} else if (!eraser && toolBrush[0].mix && !maskEdit && layer[active].kind == LK_VECTOR) {
					lockWarn("Borrar s\xC3\xB3 em camada raster");
					pen = 3;
				} else if (pen == 0) {              // primeira amostra: so posiciona
					px = vx + t.px / vz; py = vy + t.py / vz;
					pen = 1;
					stabStart(px, py);
					aiming = false;
					qsLive = false;
				} else if (pen == 2 && qsLive) {    // forma reconhecida: a caneta ajusta
					quickMove(t.px, t.py, kHeld & KEY_R);
				} else {
					lx = vx + t.px / vz; ly = vy + t.py / vz;
					// a primeira amostra e descartada: nao deixa a forte arrastar dela
					float k = pen == 1 ? fmaxf(SMOOTH_K[smoothing], 0.6f) : SMOOTH_K[smoothing];
					float nx, ny;
					stabPush(lx, ly, k, ropeLen / vz, &nx, &ny);
					u64 now = svcGetSystemTick();
					if (pen == 2)
						penK = speedPush(hypotf(t.px - rawX, t.py - rawY),
						                 (now - penTick) / (float)SYSCLOCK_ARM11);
					penTick = now;
					rawX = t.px; rawY = t.py;
					bool wait = false;
					if (pen == 1 && guides.persp && guides.assist) {
						if (!aiming) { assistStart(nx, ny); aiming = true; }
						wait = !assistPush(&guides, 8 / vz, &nx, &ny);   // escolhendo a reta
					}
					if (wait) {
						// ainda sem direcao
					} else if (pen == 1) {
						px = aiming ? assist.x0 : nx;
						py = aiming ? assist.y0 : ny;
						pen = 2;
						undoPush();          // so aqui: toque de 1 frame nao vira passo
						paintMask = maskEdit ? layer[active].mask : NULL;
						keepAlpha = !paintMask && layer[active].kind == LK_RASTER && layer[active].alphaLock;
						paintSel = selFor(active, paintMask != NULL);
						if (keepAlpha && eraser) lockWarn("Alfa bloqueado");
						paintSymN = symBuild(&guides, paintSym);
						brushUse(&toolBrush[eraser]);
						speedReset();
						penK = 0;
						strokeOpen(px, py, penK);
						sampN = 0; sampAdd(px, py, speedSizeFactor(&toolBrush[0], penK));
						if (aiming) {
							strokeMove(nx, ny, penK);
							sampAdd(nx, ny, speedSizeFactor(&toolBrush[0], penK));
							px = nx; py = ny;
						}
						quickStart(t.px, t.py);
					} else {
						if (aiming) assistPush(&guides, 0, &nx, &ny);
						strokeMove(nx, ny, penK);
						sampAdd(nx, ny, speedSizeFactor(&toolBrush[0], penK));
						px = nx; py = ny;
						quickWatch(t.px, t.py);
					}
				}
			}
		}
		// a janela mudou com a caneta na tela: a de baixo nao recebe o resto
		if ((menuOpen ? 1 : picker ? 2 : shapeWin ? 3 : elemOpen ? 4 : brushScreen ? 5 : 0) != modal &&
		    (hidKeysHeld() & KEY_TOUCH))
			swallow = true;

		if ((nodeMode || drag) && editDirty) editLive();
		textSync();
		// o traco raster vira passo do desfazer quando a caneta sai
		if (!(hidKeysHeld() & KEY_TOUCH)) undoFlush();
		if (!menuOpen) clCommit();
		// time-lapse: um quadro por acao, so quando ela terminou
		if (tlPending && !atHome && pen != 2 && !drag && !grabbed && !padHeld && !xfMode &&
		    !(kHeld & KEY_TOUCH)) {
			tlCapture();
			tlPending = false;
		}

		vistaSync(!atHome && vz > 1,
		          !atHome && !(hidKeysHeld() & KEY_TOUCH) && !drag && !grabbed && !padHeld);
		// o texto em ajuste esta nos pixels, ainda nao nas curvas
		if (!atHome && vistaSharp(!xfMode, !(hidKeysHeld() & KEY_TOUCH) && !menuOpen && !picker &&
		                                   !brushScreen && !elemOpen && buildMode != BM_TEXT))
			busyShown = true;
		if (!atHome) brushSync();

		C3D_FrameBegin(C3D_FRAME_SYNCDRAW);

		// ---- tela de cima: o canvas inteiro, sempre; nunca amplia
		C2D_TextBufClear(textBuf);
		C2D_TargetClear(top, UI_BG);
		C2D_SceneBegin(top);

		if (atHome) {
			homeDrawTop(textBuf);
			if (flashFrames > 0) C2D_DrawRectSolid(372, 4, 0.5f, 20, 8, UI_BAD);
		} else if (buildMode == BM_REF && rpOpen) {
			rpDrawTop(textBuf);
			if (lockFrames > 0) { lockFrames--; text(textBuf, lockMsg, 8, 214, 0.59f, UI_BAD); }
		} else if (buildMode == BM_GUIDES) {
			guideScene(top, 400, 200, 120, gdZ * 1.3f, 240);
		} else if (brushScreen == BRS_STUDIO) {
			studioDrawTop(textBuf);
			if (lockFrames > 0) { lockFrames--; text(textBuf, lockMsg, 260, 8, 0.59f, UI_BAD); }
		} else {
			// previa de ate 264x198, acima da legenda
			const float k = fminf(264.0f / CANVAS_W, 198.0f / CANVAS_H);
			C2D_DrawRectSolid(0, 0, 0.05f, CANVAS_W * k, CANVAS_H * k, UI_WHITE);
			vistaScene = top; vistaSceneW = 400;
			vistaDraw(0, 0, 0.1f, k);
			if (guidesAny(&guides)) guidesDraw(0, 0, k, 0, 0, CANVAS_W, CANVAS_H, 0.36f);
			if (buildMode == BM_PEN && penCount >= 2) {
				Path p = penPath(penTouch == 2 && penClosing);
				previewDraw(&p, 0, 0, CANVAS_W, CANVAS_H, 0, 0, k, 0.38f);
			}
			if (pen == 2 && qsLive) {
				Path p;
				if (quickCurrent(&p)) {
					previewDraw(&p, 0, 0, CANVAS_W, CANVAS_H, 0, 0, k, 0.38f);
					pathFree(&p);
				}
				C2D_Text qt;
				float qw = uiTextW(textBuf, &qt, quickName(&qsShape), 0.55f);
				uiRound(4, 4, qw + 16, 20, 6, UI_SURF, 0.55f);
				uiText(&qt, 12, 6, 0.58f, 0.55f, UI_TEXT);
			}
			// o retangulo da vista, quando ela nao pega o papel todo
			if (vx > 0 || vy > 0 || vx + SCR_W / vz < CANVAS_W || vy + SCR_H / vz < CANVAS_H) {
				float x0 = fmaxf(vx, 0) * k, x1 = fminf(vx + SCR_W / vz, CANVAS_W) * k;
				float y0 = fmaxf(vy, 0) * k, y1 = fminf(vy + SCR_H / vz, CANVAS_H) * k;
				box(x0, y0, x1 - x0, y1 - y0, UI_ACCENT, 0.4f);
			}
			if (elemOpen) elemDrawTop(k);

			// coluna: camadas, pincel, referencia. Ate tres, miniaturas grandes
			// com a referencia embaixo; acima disso, ate seis menores.
			bool many = doc.n > 3;
			int first, shown = layerWindow(many ? 6 : 3, &first);
			float tw_ = many ? 36 : 48, th_ = many ? 27 : 36, step = many ? 31 : 42;
			for (int s = 0; s < shown; s++) {
				int   i = first + s;
				float tx = 274 + (clipBase(i) >= 0 ? 8 : 0);       // recortada: recuada
				float ty = (many ? 4.0f : 6.0f) + (shown - 1 - s) * step;
				uiRound(tx - 2, ty - 2, tw_ + 4, th_ + 4, 4, i == active ? UI_ACCENT : UI_SURF2, 0.1f);
				C2D_DrawRectSolid(tx, ty, 0.2f, tw_, th_, UI_WHITE);
				thumbDraw(i, tx, ty, 0.3f, tw_ / THUMB_W);
				if (tx > 274) tri(272, ty + th_ - 2, 268, ty + th_ - 8, 276, ty + th_ - 8, UI_MUTED, 0.3f);
				float ix = tx + tw_ + 5;
				if (layer[i].mask) {
					box(ix, ty + 1, 11, 9, maskEdit && i == active ? UI_ACCENT : UI_MUTED, 0.3f);
					C2D_DrawCircleSolid(ix + 5.5f, ty + 5.5f, 0.31f, 2.5f,
					                    maskEdit && i == active ? UI_ACCENT : UI_MUTED);
				}
				if (layer[i].kind == LK_VECTOR) uiIcon(IC_NODES, ix, ty + th_ - 14, UI_MUTED, 0.3f);
				if (layer[i].kind == LK_REF)    uiIcon(IC_IMAGE, ix, ty + th_ - 14, UI_MUTED, 0.3f);
				if (layer[i].hidden) {
					C2D_DrawRectSolid(tx, ty, 0.32f, tw_, th_, UI_SCRIM);
					uiIcon(IC_EYE_OFF, tx + tw_ / 2 - 7, ty + th_ / 2 - 7, UI_TEXT, 0.4f);
				}
				if (layer[i].locked) {
					uiRound(tx + tw_ - 17, ty + th_ - 17, 16, 16, 4, UI_SURF, 0.35f);
					uiIcon(IC_LOCK, tx + tw_ - 16, ty + th_ - 16, UI_TEXT, 0.4f);
				}
			}
			// ha mais camadas acima ou abaixo da janela
			if (first + shown < doc.n) tri(262, 4, 258, 10, 266, 10, UI_INK, 0.45f);
			if (first > 0)             tri(262, 190, 258, 184, 266, 184, UI_INK, 0.45f);
			float br = brushR;
			if (selMode && selPath >= 0 && selPath < layer[active].paths) br = layer[active].path[selPath].width / 2.0f;
			if (br > 16) br = 16;
			// chip branco: o pincel aparece como no papel, mesmo preto
			uiRound(352, 4, 40, 40, 8, UI_WHITE, 0.2f);
			if (tool) uiIcon(IC_RECT + tool - 1, 365, 17, UI_INK, 0.3f);
			else if (eraser) uiIcon(IC_ERASER, 365, 17, UI_INK, 0.3f);
			else        C2D_DrawCircleSolid(372, 24, 0.3f, br, (c2d_of(brushRGB) & 0x00FFFFFF) | ((u32)opacity << 24));
			uiRound(352, 50, 40, 18, 4, dropper ? UI_TEXT : UI_SURF2, 0.2f);
			C2D_DrawRectSolid(354, 52, 0.3f, 36, 14, c2d_of(brushRGB));
			{
				// espessura do caminho selecionado, ou do pincel
				int w = brushR * 2;
				if (selMode && selPath >= 0 && selPath < layer[active].paths) w = layer[active].path[selPath].width;
				char num[4];
				C2D_Text t;
				snprintf(num, sizeof num, "%d", w);
				float tw = uiTextW(textBuf, &t, num, 0.5f);
				uiText(&t, 372 - tw / 2, 72, 0.3f, 0.5f, UI_TEXT);
			}
			if (ref.ok) {
				if (many) refDraw(&ref, 318.0f, 96.0f, 78.0f, 98.0f);
				else      refDraw(&ref, 272.0f, 132.0f, 120.0f, 62.0f);
			}
			if (maskEdit) {
				C2D_Text t;
				float tw = uiTextW(textBuf, &t, "M\xC3\xA1scara: pincel esconde, borracha mostra", 0.42f);
				uiRound(140 - tw / 2, 170, tw + 20, 18, 4, UI_SURF, 0.55f);
				uiText(&t, 150 - tw / 2, 172, 0.58f, 0.42f, UI_TEXT);
			}

			// desfazer: um traco por passo, na base da previa
			int from = undoPos - 18;                  // cabem 36: em volta de agora
			if (from > undoCount - 36) from = undoCount - 36;
			if (from < 0) from = 0;
			for (int i = from; i < undoCount && i < from + 36; i++)
				C2D_DrawRectSolid(4 + (i - from) * 7, 191, 0.5f, 5, 4, i < undoPos ? UI_INK : UI_LINE);
			if (flashFrames > 0)
				C2D_DrawRectSolid(240, 4, 0.5f, 20, 8, flashOk ? UI_OK : UI_BAD);
			// largura x altura enquanto cria ou redimensiona
			{
				float b[4];
				bool  show = pen == 4;
				if (show) { b[0] = sx0; b[1] = sy0; b[2] = sx1; b[3] = sy1; }
				else if (rz >= 0 && selMode && selPath >= 0 && selPath < layer[active].paths) {
					unitBBox(&layer[active], selPath, b);
					show = true;
				}
				if (show) {
					char s[24];
					snprintf(s, sizeof s, "%d x %d", (int)lrintf(fabsf(b[2] - b[0])), (int)lrintf(fabsf(b[3] - b[1])));
					uiRound(4, 4, 74, 18, 4, UI_SURF, 0.55f);
					text(textBuf, s, 10, 5, 0.58f, UI_TEXT);
				}
			}
			// fora de 1x: o fator
			if (vz != 1) {
				char s[12];
				snprintf(s, sizeof s, vz < 1 ? "%.2fx" : "%.1fx", vz);
				uiRound(4, 170, 44, 18, 4, UI_SURF, 0.55f);
				text(textBuf, s, 9, 171, 0.58f, UI_TEXT);
			}
			if (lockFrames > 0) {
				lockFrames--;
				C2D_Text lt;                     // a caixa do tamanho do aviso
				float lw = uiTextW(textBuf, &lt, lockMsg, 0.55f);
				uiRound(56, 6, lw + 20, 20, 6, UI_SURF, 0.56f);
				text(textBuf, lockMsg, 66, 8, 0.59f, UI_TEXT);
			}
			drawBar(textBuf);
		}
		if (flashFrames > 0) flashFrames--;
		if (ringFrames > 0) ringFrames--;

		// ---- tela de baixo: o canvas na vista ampliada
		// Redesenhar as curvas ampliadas custa caro. Sem entrada e sem a vista
		// ou o cursor andarem, o quadro anterior continua na tela.
		bool moved = vx != seen[0] || vy != seen[1] || curX != seen[2] || curY != seen[3] || vz != seen[4];
		seen[0] = vx; seen[1] = vy; seen[2] = curX; seen[3] = curY; seen[4] = vz;
		// o contorno da selecao anda e a transformacao muda: sempre redesenha
		antFrame++;
		if (atHome || vz <= 1 || moved || busyShown || ringFrames > 0 || areaOn || areaMode || xfMode || brushScreen || bucketMode ||
		    buildMode || (pen == 2 && qsLive) ||
		    (hidKeysHeld() | hidKeysUp())) still = 0;
		else if (still < 100) still++;
		busyShown = false;
		if (still < 4) {
		C2D_TargetClear(bot, UI_BG);
		C2D_SceneBegin(bot);
		if (atHome) {
			if (!playFile) homeDrawBottom(textBuf);
		} else if (elemOpen) {
			elemDraw(textBuf);
		} else if (brushScreen) {
			brushDraw(textBuf);
		} else if (buildMode == BM_GUIDES) {
			guideScene(bot, SCR_W, SCR_W / 2, GD_H / 2, gdZ, SCR_H);
			if (menuOpen) menuDraw(textBuf);
			else          guideBarDraw(textBuf);
		} else {
			C2D_DrawRectSolid(-vx * vz, -vy * vz, 0.05f, CANVAS_W * vz, CANVAS_H * vz, UI_WHITE);
			vistaScene = bot; vistaSceneW = SCR_W;
			vistaDrawCanvas(pen == 2);
			if (!picker && !shapeWin) {
				if (xfMode) xformDraw(textBuf);
				else        areaDraw(textBuf);
				if (bucketMode) bucketDraw(textBuf);
			}
			if (guidesAny(&guides))
				guidesDraw(-vx * vz, -vy * vz, vz, fmaxf(vx, 0), fmaxf(vy, 0),
				           fminf(vx + SCR_W / vz, CANVAS_W), fminf(vy + SCR_H / vz, CANVAS_H), 0.75f);
			if (pen == 4 || (pen == 2 && qsLive)) {
				Path p;
				if (pen == 4 ? shapeCurrent(&p) : quickCurrent(&p)) {
					previewDraw(&p, vx, vy, vx + SCR_W / vz, vy + SCR_H / vz, -vx * vz, -vy * vz, vz, 0.8f);
					pathFree(&p);
				}
			}
			if (buildMode == BM_PEN && !picker && !shapeWin) penDraw(textBuf);
			if (buildMode == BM_TEXT) textDraw(textBuf);
			if (buildMode == BM_REF && !menuOpen) refDrawUI(textBuf);
			if (assistChip()) assistChipDraw(textBuf);
			// anel de espessura: onde a caneta aperta o canvas
			if (!selMode && !nodeMode && !menuOpen && !picker && !shapeWin && !dropper && !bucketMode &&
			    !(pen == 2 && qsLive) && pen != 3 && (kHeld & KEY_TOUCH)) {
				touchPosition t;
				hidTouchRead(&t);
				uiRing(t.px, t.py, brushR * vz, 0.85f);
			}
			if ((selMode || nodeMode) && !picker && !menuOpen) {
				const Layer *L = &layer[active];
				clipX0 = vx; clipY0 = vy;
				clipX1 = vx + SCR_W / vz; clipY1 = vy + SCR_H / vz;
				if (nodeMode && selPath >= 0 && selPath < L->paths) {
					const Path *p = &L->path[selPath];
					drawPathOverlay(p, 0.0f, 0.0f, vx, vy, vz, vz, false);
					// enquanto a espessura muda: o anel dela em volta do no
					if (ringFrames > 0 && nodeIdx >= 0) {
						uiRing(((float)p->n[nodeIdx].x / SUB - vx) * vz,
						       ((float)p->n[nodeIdx].y / SUB - vy) * vz,
						       nodeWidth(p, nodeIdx) * 0.5f * vz, 0.945f);
					}
					if (nodeIdx >= 0) {
						char s[48];
						snprintf(s, sizeof s, "n\xC3\xB3 %d/%d  -  %d px", nodeIdx + 1, p->count,
						         (int)lrintf(nodeWidth(p, nodeIdx)));
						uiRound(4, SB_Y - 22, 132, 19, 6, UI_SURF, 0.955f);
						text(textBuf, s, 10, SB_Y - 21, 0.97f, UI_TEXT);
					}
				} else if (selMode && selPath >= 0 && selPath < L->paths) {
					float b[4];
					unitBBox(L, selPath, b);
					float x0 = (b[0] - vx) * vz, y0 = (b[1] - vy) * vz;
					float w = (b[2] - b[0]) * vz, h = (b[3] - b[1]) * vz;
					box(x0, y0, w, h, UI_ACCENT, 0.9f);
					for (int i = 0; i < 8; i++) {
						float hx = x0 + w * HX[i], hy = y0 + h * HY[i];
						C2D_DrawRectSolid(hx - 4, hy - 4, 0.91f, 8, 8, UI_ACCENT);
						C2D_DrawRectSolid(hx - 2.5f, hy - 2.5f, 0.92f, 5, 5, UI_WHITE);
					}
					float rx, ry;                     // a alca de girar
					rotHandle(b, &rx, &ry);
					C2D_DrawLine(rx, ry, UI_ACCENT, rx, ry < y0 ? y0 : ry > y0 + h ? y0 + h : y0,
					             UI_ACCENT, 1.0f, 0.9f);
					C2D_DrawCircleSolid(rx, ry, 0.91f, 6.0f, UI_ACCENT);
					C2D_DrawCircleSolid(rx, ry, 0.92f, 3.5f, UI_WHITE);
				}
				if (barShown()) barDraw(textBuf);
			}
			if (picker) {
				pickerDraw(colH, colS, colV, opacity, brushR);
				char w[4];
				snprintf(w, sizeof w, "%d", brushR * 2);
				text(textBuf, w, NUM_X + (brushR < 5 ? 20 : 14), WI_Y + 2, 0.7f, UI_TEXT);
			}
			if (shapeWin) shapeWinDraw(textBuf, shapeSel, shapeFilled);
			if (menuOpen) menuDraw(textBuf);
		}
		}

		C3D_FrameEnd(0);
	}

	playStop();
	if (!atHome) { buildLeave(); xformFinish(); }
	if (healthy && !atHome && projDirty) projDoSave();   // saida pelo menu HOME

	brushFini();
	vistaFini();
	meshFini();
	romfsExit();
	C2D_Fini();
	C3D_Fini();
	gfxExit();
	return 0;
}
