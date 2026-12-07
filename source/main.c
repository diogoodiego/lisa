// 3dsilu - passos 3 a 6: pincel, desfazer, camadas, paleta e borracha.
//
// Canvas 320x240 1:1 na tela de baixo. Cada camada e um buffer RGBA8 linear
// no canto superior esquerdo de uma textura 512x256; a GPU compoe as tres.
// O caminho CPU->textura foi validado em spike-upload/: FLIP_VERT(0), bytes
// em A,B,G,R.

#include <3ds.h>
#include <citro2d.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "paleta.h"
#include "pngout.h"
#include "ref.h"
#include "proj.h"
#include "vetor.h"
#include "ui.h"
#include <sys/stat.h>

#define CANVAS_W 320
#define CANVAS_H 240
#define TEX_W    512
#define TEX_H    256

#define NLAYERS  3
#define MAX_R    32
#define MASK_DIM (2 * MAX_R + 1)
#define UNDO_MAX 16
#define PATHS_MAX 512

#define RGBA8(r, g, b, a) \
	(((u32)(r) << 24) | ((u32)(g) << 16) | ((u32)(b) << 8) | (u32)(a))

#define TRANSFER_FLAGS                                      \
	(GX_TRANSFER_OUT_TILED(1) | GX_TRANSFER_RAW_COPY(0) |   \
	 GX_TRANSFER_FLIP_VERT(0) |                             \
	 GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8) |         \
	 GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGBA8) |        \
	 GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO))

typedef struct {
	u32      *px;          // stride TEX_W, so 320x240 em uso
	C3D_Tex   tex;
	C2D_Image img;
	u8        kind;
	Path      path[PATHS_MAX];
	u16       paths;      // validos agora
	u16       pathsHi;    // alocados (os acima de paths esperam refazer)
	bool      locked;     // nada nela muda (menos pelo desfazer)
	bool      hidden;     // nao aparece, nao exporta e nao recebe traco
} Layer;

static Layer layer[NLAYERS];
static Tex3DS_SubTexture sub;
static int   active;
static u32  *canvas;      // sempre layer[active].px

static void bakeLayer(int li);   // definido junto do pincel, que ele reusa
static void elemRebuild(int focus);
static void busyBegin(void), busyTick(void);

static u8   mask[MASK_DIM * MASK_DIM];
static int  brushR = 6;
static u32  brushRGB;
static int  opacity = 255;
static bool dropper;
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
// Traco translucido: cada pixel compoe UMA vez sobre o estado anterior ao
// traco, com a maior cobertura vista. Senao as estampas se somam e escurecem.
static bool stroking;
static u32  strokeBase[320 * 240];
static u8   strokeCov[320 * 240];
static bool eraser, picker;
static RefImage ref;
static bool projDirty;
static int  idleFrames;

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
static float curX = CANVAS_W / 2, curY = CANVAS_H / 2;
static float vz = 1, vx, vy;      // vista da tela de baixo: zoom e canto
static bool  tlPending;            // ha acao nova para o time-lapse
static float colH = 0.0f, colS = 0.0f, colV = 0.12f;

static void setActive(int i)
{
	active = i;
	canvas = layer[i].px;
}

// camada que o toque nao altera
static bool layerShut(int i)
{
	return layer[i].locked || layer[i].hidden;
}

// A vista passa da borda do papel ate meia tela: da para andar mesmo sem zoom,
// e sempre sobra desenho a vista.
static void viewClamp(void)
{
	float hx = CANVAS_W / vz / 2, hy = CANVAS_H / vz / 2;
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

// ---------------------------------------------------------------- pincel

static int stampR;      // meia largura da mascara montada

// Raio fracionario para o traco que afina e engrossa sem degraus.
static void buildMaskF(float r)
{
	int   c     = (int)ceilf(r);
	int   dim   = 2 * c + 1;
	float inner = r * 0.65f;          // miolo cheio, borda suave nos 35% de fora
	stampR = c;
	for (int y = 0; y < dim; y++) {
		for (int x = 0; x < dim; x++) {
			float dx = (float)x - c, dy = (float)y - c;
			float d  = sqrtf(dx * dx + dy * dy);
			float a;
			if (d <= inner)   a = 1.0f;
			else if (d >= r)  a = 0.0f;
			else              a = 1.0f - (d - inner) / (r - inner);
			mask[y * MASK_DIM + x] = (u8)(a * 255.0f + 0.5f);
		}
	}
}

static void buildMask(int r)
{
	buildMaskF(r);
}

// Pinta (ou apaga) um pixel com alpha "reto": a cor nao escurece sobre
// transparente.
static inline u32 paintPixel(u32 d, u32 a)
{
	u32 ia = 255 - a, da = d & 0xFF;
	if (eraser) return (d & ~0xFFu) | (da * ia / 255);
	u32 keep = da * ia / 255, out = a + keep;
	if (!out) return d;
	u8 sr = brushRGB >> 16, sg = brushRGB >> 8, sb = brushRGB;
	return RGBA8((sr * a + (d >> 24) * keep) / out,
	             (sg * a + ((d >> 16) & 0xFF) * keep) / out,
	             (sb * a + ((d >> 8) & 0xFF) * keep) / out, out);
}

static inline void plot(int x, int y, u32 a)
{
	if (!stroking) {
		canvas[y * TEX_W + x] = paintPixel(canvas[y * TEX_W + x], a);
		return;
	}
	int i = y * CANVAS_W + x;
	if (a <= strokeCov[i]) return;
	strokeCov[i] = a;
	canvas[y * TEX_W + x] = paintPixel(strokeBase[i], a);
}

static void strokeBegin(void)
{
	for (int y = 0; y < CANVAS_H; y++)
		memcpy(strokeBase + y * CANVAS_W, canvas + y * TEX_W, CANVAS_W * 4);
	memset(strokeCov, 0, sizeof strokeCov);
	stroking = true;
}

static void stamp(int cx, int cy)
{
	int r = stampR, dim = 2 * r + 1;
	int x0 = cx - r, y0 = cy - r;

	int sx = x0 < 0 ? -x0 : 0;
	int sy = y0 < 0 ? -y0 : 0;
	int ex = (x0 + dim > CANVAS_W) ? CANVAS_W - x0 : dim;
	int ey = (y0 + dim > CANVAS_H) ? CANVAS_H - y0 : dim;
	if (sx >= ex || sy >= ey) return;

	for (int y = sy; y < ey; y++) {
		const u8 *mrow = mask + y * MASK_DIM;
		for (int x = sx; x < ex; x++) {
			u32 a = mrow[x] * opacity / 255;
			if (a) plot(x0 + x, y0 + y, a);
		}
	}
}

static float residual;   // sobra de espacamento, atravessa os segmentos

static void segment(float x0, float y0, float x1, float y1)
{
	float dx = x1 - x0, dy = y1 - y0;
	float len = sqrtf(dx * dx + dy * dy);
	if (len < 0.0001f) return;

	float sp = brushR * 0.5f;        // = width/4, com width = 2r
	if (sp < 1.0f) sp = 1.0f;

	float t = residual;
	while (t <= len) {
		stamp((int)(x0 + dx * (t / len) + 0.5f),
		      (int)(y0 + dy * (t / len) + 0.5f));
		t += sp;
	}
	residual = t - len;              // sem isso o traco engrossa a cada amostra
}

// ---------------------------------------------------------------- desfazer
//
// shortcut: snapshot do canvas inteiro por traco, 300 KB cada. O bbox do
// traco gastaria bem menos, mas crescer um bbox copiando faixas em L e o
// codigo mais arriscado do app, e um erro ali corrompe o desenho em silencio.
// Trocar por bbox quando o canvas passar de 320x240.

static u32 *undoBuf[UNDO_MAX];
static u8   undoLayer[UNDO_MAX];
static u16  undoPaths[UNDO_MAX];
static int  undoSlots, undoCount, undoPos;

static void undoAlloc(void)
{
	for (undoSlots = 0; undoSlots < UNDO_MAX; undoSlots++) {
		undoBuf[undoSlots] = (u32 *)malloc(CANVAS_W * CANVAS_H * 4);
		if (!undoBuf[undoSlots]) break;   // o que couber vira a profundidade
	}
}

static void layerSave(int li, u32 *dst)
{
	for (int y = 0; y < CANVAS_H; y++)
		memcpy(dst + y * CANVAS_W, layer[li].px + y * TEX_W, CANVAS_W * 4);
}

// Troca camada <-> buf. O mesmo buffer serve de ida e de volta: depois de
// desfazer ele guarda o estado de onde viemos, que e exatamente o refazer.
static void layerSwap(int li, u32 *buf)
{
	u32 tmp[CANVAS_W];
	for (int y = 0; y < CANVAS_H; y++) {
		u32 *c = layer[li].px + y * TEX_W, *b = buf + y * CANVAS_W;
		memcpy(tmp, c,   CANVAS_W * 4);
		memcpy(c,   b,   CANVAS_W * 4);
		memcpy(b,   tmp, CANVAS_W * 4);
	}
}

// Uma pilha com entradas de quatro naturezas: pixels (camada raster), contagem
// de caminhos (traco novo numa camada vetorial), copia dos nos (edicao de um
// caminho) e copia da lista toda (apagar, reordenar, agrupar, mexer em grupo).
enum { UK_PIXELS, UK_PATHS, UK_NODES, UK_LIST };

static u8    undoKind[UNDO_MAX];
static Node *undoNodes[UNDO_MAX];
static u16   undoNodeN[UNDO_MAX];
static s16   undoNodeI[UNDO_MAX];
static u8    undoClosed[UNDO_MAX];
static u8    undoWidth[UNDO_MAX];
static u32   undoRgba[UNDO_MAX];
static Path *undoList[UNDO_MAX];      // PATHS_MAX entradas; vale ate undoListHi
static u16   undoListHi[UNDO_MAX];

// grupo e bloqueio vao nos bits livres do byte: arquivo antigo abre igual
static u8 pathFlags(const Path *p)
{
	return (p->closed ? 1 : 0) | (p->filled ? 2 : 0) | (p->group << 2) | (p->locked ? 0x80 : 0);
}
static void pathSetFlags(Path *p, u8 f)
{
	p->closed = f & 1; p->filled = f & 2; p->group = (f >> 2) & 31; p->locked = f & 0x80;
}

static void undoRelease(int i)
{
	free(undoNodes[i]);
	undoNodes[i] = NULL;
	if (undoList[i]) {
		for (int k = 0; k < undoListHi[i]; k++) pathFree(&undoList[i][k]);
		free(undoList[i]);
		undoList[i] = NULL;
	}
}

// Abre espaco para uma entrada nova e devolve o indice.
static int undoSlot(void)
{
	if (undoSlots == 0) return -1;
	while (undoCount > undoPos) undoRelease(--undoCount);   // descarta o refazer
	if (undoCount == undoSlots) {                           // cheio: cai a mais antiga
		undoRelease(0);
		u32  *oldestBuf = undoBuf[0];
		memmove(&undoBuf[0],   &undoBuf[1],   (undoSlots - 1) * sizeof(u32 *));
		memmove(&undoLayer[0], &undoLayer[1], (undoSlots - 1) * sizeof(u8));
		memmove(&undoPaths[0], &undoPaths[1], (undoSlots - 1) * sizeof(u16));
		memmove(&undoKind[0],  &undoKind[1],  (undoSlots - 1) * sizeof(u8));
		memmove(&undoNodes[0], &undoNodes[1], (undoSlots - 1) * sizeof(Node *));
		memmove(&undoNodeN[0], &undoNodeN[1], (undoSlots - 1) * sizeof(u16));
		memmove(&undoNodeI[0], &undoNodeI[1], (undoSlots - 1) * sizeof(s16));
		memmove(&undoClosed[0], &undoClosed[1], (undoSlots - 1) * sizeof(u8));
		memmove(&undoWidth[0], &undoWidth[1], (undoSlots - 1) * sizeof(u8));
		memmove(&undoRgba[0],  &undoRgba[1],  (undoSlots - 1) * sizeof(u32));
		memmove(&undoList[0],  &undoList[1],  (undoSlots - 1) * sizeof(Path *));
		memmove(&undoListHi[0], &undoListHi[1], (undoSlots - 1) * sizeof(u16));
		undoBuf[undoSlots - 1] = oldestBuf;
		undoNodes[undoSlots - 1] = NULL;
		undoList[undoSlots - 1] = NULL;
		undoCount--;
	}
	undoLayer[undoCount] = active;
	projDirty = tlPending = true;
	return undoCount++;
}

// Traco novo ou limpeza: pixels na raster, contagem de caminhos na vetorial.
static void undoPush(void)
{
	int i = undoSlot();
	if (i < 0) return;
	if (layer[active].kind == LK_VECTOR) {
		undoKind[i]  = UK_PATHS;
		undoPaths[i] = layer[active].paths;
	} else {
		undoKind[i] = UK_PIXELS;
		layerSave(active, undoBuf[i]);
	}
	undoPos = undoCount;
}

// Edicao de um caminho: copia os nos antes de mexer. Trinta nos sao ~420
// bytes - em camada vetorial o desfazer e mais barato que na raster, e exato.
static bool undoPushNodes(int pi)
{
	const Path *p = &layer[active].path[pi];
	Node *cp = (Node *)malloc(sizeof(Node) * p->count);
	if (!cp) return false;
	memcpy(cp, p->n, sizeof(Node) * p->count);

	int i = undoSlot();
	if (i < 0) { free(cp); return false; }
	undoKind[i]  = UK_NODES;
	undoNodes[i] = cp;
	undoNodeN[i] = p->count;
	undoNodeI[i] = (s16)pi;
	undoClosed[i] = pathFlags(p);
	undoWidth[i] = p->width;
	undoRgba[i]  = p->rgba;
	undoPos = undoCount;
	return true;
}

// Os caminhos acima de `paths` so servem ao refazer: quem vai mexer na lista
// ja o descartou, entao saem do caminho.
static void pathsTrim(void)
{
	Layer *L = &layer[active];
	for (int i = L->paths; i < L->pathsHi; i++) pathFree(&L->path[i]);
	L->pathsHi = L->paths;
}

// Copia a lista inteira antes de apagar, reordenar, agrupar ou mexer num grupo.
static bool undoPushList(void)
{
	Layer *L = &layer[active];
	Path *cp = (Path *)calloc(PATHS_MAX, sizeof(Path));
	if (!cp) return false;
	int k = 0;
	for (; k < L->paths; k++) {
		cp[k] = L->path[k];
		cp[k].n = (Node *)malloc(sizeof(Node) * cp[k].count);
		if (!cp[k].n) break;
		memcpy(cp[k].n, L->path[k].n, sizeof(Node) * cp[k].count);
	}
	int i = k == L->paths ? undoSlot() : -1;
	if (i < 0) {
		while (k--) free(cp[k].n);
		free(cp);
		return false;
	}
	pathsTrim();
	undoKind[i] = UK_LIST;
	undoList[i] = cp;
	undoPaths[i] = undoListHi[i] = L->paths;
	undoPos = undoCount;
	return true;
}

// Os nos de antes da acao em curso, para redimensionar sem acumular erro.
static const Node *undoOrig(int pi)
{
	int at = undoPos - 1;
	return undoKind[at] == UK_LIST ? undoList[at][pi].n : undoNodes[at];
}

// ---------------------------------------------------------------- grupos
//
// Um grupo age como um elemento so: selPath aponta um membro e a selecao e o
// grupo inteiro. Os membros sao sempre vizinhos na lista.

static bool inUnit(const Layer *L, int i, int sel)
{
	return i == sel || (L->path[sel].group && L->path[i].group == L->path[sel].group);
}

static void unitRange(const Layer *L, int i, int *a, int *b)
{
	*a = i; *b = i + 1;
	u8 g = L->path[i].group;
	if (!g) return;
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
	return layer[active].path[sel].group ? undoPushList() : undoPushNodes(sel);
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

// Sobe (dir > 0) ou desce a unidade, passando por cima da vizinha inteira.
// Devolve o novo indice de `sel`.
static int unitMove(int sel, int dir)
{
	Layer *L = &layer[active];
	int a, b, c, d;
	unitRange(L, sel, &a, &b);
	if (dir > 0 ? b >= L->paths : a <= 0) return sel;
	unitRange(L, dir > 0 ? b : a - 1, &c, &d);
	if (!undoPushList()) return sel;
	int lo = dir > 0 ? a : c, mid = dir > 0 ? b : a, hi = dir > 0 ? d : b;
	static Path tmp[PATHS_MAX];
	memcpy(tmp, &L->path[lo], (mid - lo) * sizeof(Path));
	memmove(&L->path[lo], &L->path[mid], (hi - mid) * sizeof(Path));
	memcpy(&L->path[lo + hi - mid], tmp, (mid - lo) * sizeof(Path));
	bakeLayer(active);
	return dir > 0 ? sel + (d - c) : sel - (d - c);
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
		if (mark[i]) L->path[i].group = 0;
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

// Desfazer age na camada que a entrada registrou, nao na camada ativa: a
// camada ativa e de quem desenha agora, a entrada e de quem desenhou antes.
// Em todas as naturezas a entrada guarda o OUTRO estado, entao a mesma troca
// serve de ida e de volta.
static void undoStep(int at)
{
	int li = undoLayer[at];
	switch (undoKind[at]) {
	case UK_PATHS: {
		u16 cur = layer[li].paths;
		layer[li].paths = undoPaths[at];
		undoPaths[at] = cur;
		bakeLayer(li);
		break;
	}
	case UK_LIST: {
		Layer *L = &layer[li];
		// troca as duas listas inteiras: nada e alocado e nada e perdido
		for (int k = 0; k < PATHS_MAX; k++) {
			Path t = L->path[k];
			L->path[k] = undoList[at][k];
			undoList[at][k] = t;
		}
		u16 n = L->paths, hi = L->pathsHi;
		L->paths = undoPaths[at]; L->pathsHi = undoListHi[at];
		undoPaths[at] = n;        undoListHi[at] = hi;
		bakeLayer(li);
		break;
	}
	case UK_NODES: {
		int pi = undoNodeI[at];
		if (pi >= 0 && pi < layer[li].paths) {
			Path *p = &layer[li].path[pi];
			Node *cn = p->n;  u16 cc = p->count;
			p->n = undoNodes[at];  p->count = undoNodeN[at];
			undoNodes[at] = cn;    undoNodeN[at] = cc;
			u8 fl = pathFlags(p); pathSetFlags(p, undoClosed[at]); undoClosed[at] = fl;
			u8  w = p->width; p->width = undoWidth[at]; undoWidth[at] = w;
			u32 c = p->rgba;  p->rgba  = undoRgba[at];  undoRgba[at]  = c;
			bakeLayer(li);
		}
		break;
	}
	default:
		layerSwap(li, undoBuf[at]);
		break;
	}
	projDirty = tlPending = true;
}

static void undoDo(void)
{
	if (undoPos == 0) return;
	undoStep(--undoPos);
}

static void undoRedo(void)
{
	if (undoPos >= undoCount) return;
	undoStep(undoPos++);
}

// ---------------------------------------------------------------- camadas

static void clearLayer(void)
{
	for (int y = 0; y < CANVAS_H; y++)
		memset(canvas + y * TEX_W, 0, CANVAS_W * 4);   // transparente
}

// "Limpar camada": um passo de desfazer. Na vetorial tem que guardar a lista,
// porque so a contagem nao protege os caminhos de um traco novo.
static bool layerWipe(void)
{
	Layer *L = &layer[active];
	if (layerShut(active)) return false;
	if (L->kind == LK_VECTOR) {
		if (!L->paths || !undoPushList()) return false;
		for (int i = 0; i < L->paths; i++) pathFree(&L->path[i]);
		L->paths = L->pathsHi = 0;
		clearLayer();
	} else {
		undoPush();
		clearLayer();
	}
	return true;
}

// Troca a camada ativa com a vizinha de cima (dir > 0) ou de baixo. Tudo que
// aponta camada pelo numero acompanha, inclusive o historico.
static bool layerShift(int dir)
{
	int a = active, b = active + (dir > 0 ? 1 : -1);
	if (b < 0 || b >= NLAYERS) return false;
	static Layer t;
	t = layer[a]; layer[a] = layer[b]; layer[b] = t;
	layer[a].img.tex = &layer[a].tex;
	layer[b].img.tex = &layer[b].tex;
	for (int i = 0; i < undoCount; i++)
		if      (undoLayer[i] == a) undoLayer[i] = b;
		else if (undoLayer[i] == b) undoLayer[i] = a;
	if      (moveFrom == a) moveFrom = b;
	else if (moveFrom == b) moveFrom = a;
	setActive(b);
	projDirty = tlPending = true;
	return true;
}


// ------------------------------------------------------------- assar
//
// Assar um caminho e achatar as cubicas e rodar o MESMO laco de stamps do
// pincel raster. O codigo do pincel nao muda; muda so de onde vem os pontos.
// Em troca, mexe nos globais do pincel e precisa devolve-los como estavam.

// raio em quartos de pixel: suave o bastante, sem remontar a mascara a toa
static float taperRadius(float width)
{
	float r = lrintf(width * 2) / 4.0f;
	return r < 0.75f ? 0.75f : r > MAX_R ? MAX_R : r;
}

// O mesmo que segment(), com a espessura indo de wa ate wb.
static void segmentTaper(float x0, float y0, float x1, float y1, float wa, float wb, float *curR)
{
	float dx = x1 - x0, dy = y1 - y0;
	float len = sqrtf(dx * dx + dy * dy);
	if (len < 0.0001f) return;

	float t = residual;
	while (t <= len) {
		float r = taperRadius(wa + (wb - wa) * t / len);
		if (r != *curR) buildMaskF(*curR = r);
		stamp((int)(x0 + dx * (t / len) + 0.5f), (int)(y0 + dy * (t / len) + 0.5f));
		t += r < 2.0f ? 1.0f : r * 0.5f;
	}
	residual = t - len;
}

static void bakePath(int li, const Path *p)
{
	if (p->count < 2) return;

	int   sR = brushR; u32 sC = brushRGB; bool sE = eraser; u32 *sCv = canvas;
	int   sO = opacity; bool sS = stroking;
	float sRes = residual;

	brushR = p->width / 2;
	if (brushR < 1)     brushR = 1;
	if (brushR > MAX_R) brushR = MAX_R;
	brushRGB = p->rgba & 0xFFFFFF;
	opacity  = 255 - (p->rgba >> 24);
	eraser   = false;
	canvas   = layer[li].px;
	buildMask(brushR);
	residual = 0.0f;

	stroking = false;
	if (opacity < 255) strokeBegin();   // contorno e preenchimento contam uma vez
	if (p->closed && p->filled) {
		static u32 mark[320 * 240];
		memset(mark, 0, sizeof mark);
		pathFillPixels(p, mark, CANVAS_W, CANVAS_H, CANVAS_W, 1);
		for (int i = 0; i < CANVAS_W * CANVAS_H; i++)
			if (mark[i]) plot(i % CANVAS_W, i / CANVAS_W, opacity);
	}

	float ax, ay;
	bool  taper = pathVariable(p);
	float curR = 0;
	bezierPoint(&p->n[0], &p->n[1], 0.0f, &ax, &ay);
	if (taper) buildMaskF(curR = taperRadius(nodeWidth(p, 0)));
	stamp((int)(ax + 0.5f), (int)(ay + 0.5f));
	for (int s = 0; s < pathSegs(p); s++) {
		const Node *na = &p->n[s], *nb = &p->n[(s + 1) % p->count];
		float wa = nodeWidth(p, s), wb = nodeWidth(p, (s + 1) % p->count);
		int st = bezierSteps(na, nb);
		for (int k = 1; k <= st; k++) {
			float bx, by;
			bezierPoint(na, nb, (float)k / st, &bx, &by);
			if (taper)
				segmentTaper(ax, ay, bx, by, wa + (wb - wa) * (k - 1) / st,
				             wa + (wb - wa) * k / st, &curR);
			else
				segment(ax, ay, bx, by);
			ax = bx; ay = by;
		}
	}

	brushR = sR; brushRGB = sC; eraser = sE; canvas = sCv; residual = sRes;
	opacity = sO; stroking = sS;
	buildMask(brushR);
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
	uiSpinner(CANVAS_W / 2, CANVAS_H / 2, busyPhase++);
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
	for (int y = 0; y < CANVAS_H; y++)
		memset(layer[li].px + y * TEX_W, 0, CANVAS_W * 4);
	for (int i = 0; i < layer[li].paths; i++) {
		bakePath(li, &layer[li].path[i]);
		busyTick();
	}
}

static void pathsClear(int li)
{
	for (int i = 0; i < layer[li].pathsHi; i++) pathFree(&layer[li].path[i]);
	layer[li].paths = layer[li].pathsHi = 0;
}


// -------------------------------------------------------- modo nos
//
// O risco nº 2 do projeto: acertar um no de 5 px numa tela resistiva sem
// hover. A resposta e nao depender da mira - L/R andam pela sequencia de nos,
// o D-pad empurra e o zoom aproxima. A caneta arrasta o no ou a alca tocada.

enum { GRAB_NONE, GRAB_NODE, GRAB_IN, GRAB_OUT };

static bool nodeMode;
static int  nodeIdx, grabbed, hover, hoverIdx;
static int  nodeCand;       // no ou alca sob a caneta, antes de ela arrastar
static u32 *editBase;       // camada assada SEM o caminho editado, 320x240 justo
static bool editDirty;

// Assar a camada inteira por frame custaria ate ~150 ms numa camada cheia.
// Entao: base uma vez ao entrar, e por frame so o caminho em edicao.
// no modo nos so o caminho editado sai da base; arrastando, o grupo inteiro
static bool inEdit(const Layer *L, int i)
{
	if (selPath < 0 || selPath >= L->paths) return false;
	return nodeMode ? i == selPath : inUnit(L, i, selPath);
}

static void editBaseBuild(void)
{
	Layer *L = &layer[active];
	busyBegin();
	for (int y = 0; y < CANVAS_H; y++)
		memset(L->px + (size_t)y * TEX_W, 0, CANVAS_W * 4);
	for (int i = 0; i < L->paths; i++) {
		if (!inEdit(L, i)) bakePath(active, &L->path[i]);
		busyTick();
	}
	for (int y = 0; y < CANVAS_H; y++)
		memcpy(editBase + (size_t)y * CANVAS_W, L->px + (size_t)y * TEX_W, CANVAS_W * 4);
	editDirty = true;
}

static void editLive(void)
{
	Layer *L = &layer[active];
	for (int y = 0; y < CANVAS_H; y++)
		memcpy(L->px + (size_t)y * TEX_W, editBase + (size_t)y * CANVAS_W, CANVAS_W * 4);
	for (int i = 0; i < L->paths; i++)
		if (inEdit(L, i)) bakePath(active, &L->path[i]);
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

// Entra na edicao do traco selecionado, com o cursor no no `at`.
static void nodeEnter(int at)
{
	if (!editBase) return;
	nodeMode = true; selMode = false; fromShape = false;
	nodeIdx = at; grabbed = GRAB_NONE; hover = GRAB_NONE;
	if (at >= 0) nodeCursorTo(&layer[active].path[selPath], at);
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
static void drawPathVector(const Path *p, float ox, float oy, float rx, float ry,
                           float rw, float rh, float sc, float z)
{
	// 0.85: o pincel assado tem borda suave, o raio visivel e menor que r
	bool  taper = pathVariable(p);
	float r = pathMaxWidth(p) * 0.5f * 0.85f;
	float bx0, by0, bx1, by1;
	pathBBox(p, &bx0, &by0, &bx1, &by1);      // caminho fora da vista nem e achatado
	if (bx1 < rx - r || bx0 > rx + rw + r || by1 < ry - r || by0 > ry + rh + r) return;
	u32   c = c2d_of(p->rgba);
	if (p->closed && p->filled) {
		int   n_ = pathFlatten(p);
		float xs[64];
		for (int row = 0; row < (int)(rh * sc + 0.5f); row++) {
			int n = scanRow(n_, ry + (row + 0.5f) / sc, xs, 64);
			for (int i = 0; i + 1 < n; i += 2) {
				float a = fmaxf(xs[i], rx), b = fminf(xs[i + 1], rx + rw);
				if (b > a)
					C2D_DrawRectSolid(ox + (a - rx) * sc, oy + row, z, (b - a) * sc, 1.0f, c);
			}
		}
	}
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
	for (int y = 0; y < CANVAS_H; y++)
		for (int x = 0; x < CANVAS_W; x++) {
			h ^= layer[li].px[y * TEX_W + x];
			h *= 16777619u;
		}
	return h;
}

// ------------------------------------------------------------- autotestes
//
// Rodam na inicializacao. Falham pintando a camada 0 de vermelho e bloqueando
// o desenho: da para ver na tela, sem console nem debugger.

// A margem da textura que o canvas nao usa ja e memoria de guarda de graca.
static bool clipSelfTest(void)
{
	const u32 GUARD = RGBA8(1, 2, 3, 4);
	for (int i = 0; i < TEX_W * TEX_H; i++) canvas[i] = GUARD;

	int saveR = brushR;
	brushR = MAX_R;
	buildMask(brushR);
	stamp(0, 0);
	stamp(CANVAS_W - 1, 0);
	stamp(0, CANVAS_H - 1);
	stamp(CANVAS_W - 1, CANVAS_H - 1);
	stamp(-100, -100);
	stamp(CANVAS_W + 100, CANVAS_H + 100);
	stamp(CANVAS_W / 2, -MAX_R);
	brushR = saveR;
	buildMask(brushR);

	for (int y = 0; y < TEX_H; y++)
		for (int x = 0; x < TEX_W; x++)
			if ((x >= CANVAS_W || y >= CANVAS_H) && canvas[y * TEX_W + x] != GUARD)
				return false;
	return true;
}

static bool undoSelfTest(void)
{
	if (undoSlots < 2) return false;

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

	undoCount = undoPos = 0;
	setActive(1); clearLayer();
	setActive(0); clearLayer();
	return true;
}

static bool opacitySelfTest(void)
{
	int  sr = brushR, so = opacity; u32 sc = brushRGB;
	setActive(0); clearLayer();
	brushR = 8; buildMask(brushR); brushRGB = 0xFF0000; opacity = 128;
	strokeBegin();
	stamp(50, 50); stamp(50, 50);
	stroking = false;
	u32 px = canvas[50 * TEX_W + 50];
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
	u32 painted = layer[0].px[50 * TEX_W + 50];

	eraser = true;
	stamp(50, 50);
	u32 erased = layer[0].px[50 * TEX_W + 50];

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

static float sampX[SAMP_MAX], sampY[SAMP_MAX];
static int   sampN;

static void sampAdd(float x, float y)
{
	if (sampN > 0) {
		float dx = x - sampX[sampN - 1], dy = y - sampY[sampN - 1];
		if (dx * dx + dy * dy < 2.25f / (vz * vz)) return;      // < 1,5 px: o RDP jogaria fora
	}
	if (sampN >= SAMP_MAX) {                        // cheio: fica com uma de cada duas
		for (int i = 0; i * 2 < sampN; i++) { sampX[i] = sampX[i * 2]; sampY[i] = sampY[i * 2]; }
		sampN /= 2;
	}
	sampX[sampN] = x; sampY[sampN] = y; sampN++;
}

// Fecha o traco numa camada vetorial: ajusta a curva, guarda e reassa a
// camada inteira - e a reassada que troca o traco cru pela curva ajustada.
static void vectorCommit(void)
{
	Layer *L = &layer[active];
	u16 before = L->paths;
	if (sampN >= 2 && L->paths < PATHS_MAX) {
		for (int i = L->paths; i < L->pathsHi; i++) pathFree(&L->path[i]);
		L->pathsHi = L->paths;                      // o refazer pendente morre aqui
		Path np;
		if (pathFit(&np, sampX, sampY, sampN, RDP_TOL / vz, (u8)(brushR * 2), brushRGB | ((u32)(255 - opacity) << 24))) {
			L->path[L->paths++] = np;
			L->pathsHi = L->paths;
		}
	}
	// toque parado nao vira caminho: tira o passo de desfazer vazio
	if (L->paths == before && undoPos > 0) undoPos = --undoCount;
	bakeLayer(active);
	sampN = 0;
}

static bool shapeCurrent(Path *p)
{
	if (!shapeBuild(p, tool, sx0, sy0, sx1, sy1, (u8)(brushR * 2),
	                brushRGB | ((u32)(255 - opacity) << 24))) return false;
	if (shapeFilled && p->closed) p->filled = true;
	return true;
}

// Em camada vetorial a forma vira um caminho e fica selecionada, como no
// Figma. Na raster ela vira pixels.
static void shapeCommit(void)
{
	Path p;
	if (fabsf(sx1 - sx0) < 3 && fabsf(sy1 - sy0) < 3) return;      // so um toque
	Layer *L = &layer[active];
	if (L->kind == LK_VECTOR && L->paths >= PATHS_MAX) return;
	if (!shapeCurrent(&p)) return;
	undoPush();
	if (L->kind == LK_VECTOR) {
		pathsTrim();
		L->path[L->paths++] = p;
		L->pathsHi = L->paths;
		bakeLayer(active);
		selMode = true; fromShape = true; nodeIdx = -1;
		selPath = L->paths - 1;
		curX = sx1; curY = sy1;
	} else {
		bakePath(active, &p);
		pathFree(&p);
	}
}

// Mover: arrastar anda pela vista e, como no Figma, tocar escolhe um caminho.
// Partindo de uma camada raster, vai para a vetorial mais alta e volta para a
// de origem ao sair; sem nenhuma vetorial, so a vista anda.
static void moveEnter(void)
{
	int li = active;
	if (layer[li].kind != LK_VECTOR) {
		li = NLAYERS - 1;
		while (li >= 0 && (layer[li].kind != LK_VECTOR || layerShut(li))) li--;
	}
	if (li < 0) li = active;
	if (li != active) { moveFrom = active; setActive(li); }
	selMode = true; fromShape = false; dropper = false;
	selPath = nodeIdx = -1;
	hand = false;
	// o cursor nasce no meio do que esta a vista, para ela nao pular
	curX = fminf(fmaxf(vx + CANVAS_W / vz / 2, 0), CANVAS_W - 1);
	curY = fminf(fmaxf(vy + CANVAS_H / vz / 2, 0), CANVAS_H - 1);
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
		if (pickWidthSet) L->path[i].width = brushR * 2;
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

// ------------------------------------------------- projeto: conteudo

#define NODE_BYTES 13

static u8 *layersSerialize(size_t *lenOut)
{
	// no fim, o que versoes antigas ignoram: camadas bloqueadas, camadas
	// ocultas e a espessura por no
	size_t len = 2;
	for (int i = 0; i < NLAYERS; i++) {
		len += 1;
		if (layer[i].kind == LK_VECTOR) {
			len += 2;
			for (int k = 0; k < layer[i].paths; k++) {
				const Path *pa = &layer[i].path[k];
				len += 2 + 1 + 4 + 1 + (size_t)pa->count * NODE_BYTES;
				len += 1 + (pathVariable(pa) ? (size_t)pa->count * 2 : 0);
			}
		} else {
			len += (size_t)CANVAS_W * CANVAS_H * 4;
		}
	}

	u8 *raw = (u8 *)malloc(len);
	if (!raw) return NULL;
	u8 *p = raw;

	for (int i = 0; i < NLAYERS; i++) {
		*p++ = layer[i].kind;
		if (layer[i].kind == LK_VECTOR) {
			p_u16(p, layer[i].paths); p += 2;
			for (int k = 0; k < layer[i].paths; k++) {
				const Path *pa = &layer[i].path[k];
				p_u16(p, pa->count); p += 2;
				*p++ = pa->width;
				p_u32(p, pa->rgba); p += 4;
				*p++ = pathFlags(pa);
				for (int j = 0; j < pa->count; j++) {
					const Node *nd = &pa->n[j];
					p_u16(p, (u16)nd->x);  p_u16(p + 2,  (u16)nd->y);
					p_u16(p + 4, (u16)nd->ix); p_u16(p + 6,  (u16)nd->iy);
					p_u16(p + 8, (u16)nd->ox); p_u16(p + 10, (u16)nd->oy);
					p[12] = nd->smooth;
					p += NODE_BYTES;
				}
			}
		} else {
			for (int y = 0; y < CANVAS_H; y++) {
				memcpy(p, layer[i].px + (size_t)y * TEX_W, (size_t)CANVAS_W * 4);
				p += (size_t)CANVAS_W * 4;
			}
		}
	}
	u8 locks = 0, hidden = 0;
	for (int i = 0; i < NLAYERS; i++) {
		locks |= layer[i].locked << i;
		hidden |= layer[i].hidden << i;
	}
	*p++ = locks;
	*p++ = hidden;
	for (int i = 0; i < NLAYERS; i++) {
		if (layer[i].kind != LK_VECTOR) continue;
		for (int k = 0; k < layer[i].paths; k++) {
			const Path *pa = &layer[i].path[k];
			bool var = pathVariable(pa);
			*p++ = var;
			for (int j = 0; var && j < pa->count; j++) { p_u16(p, pa->n[j].w); p += 2; }
		}
	}
	*lenOut = len;
	return raw;
}

// Le o payload com limite a cada passo. Nada e escrito nas camadas antes de
// o arquivo inteiro passar: arquivo ruim nao destroi o que esta na tela.
static bool layersDeserialize(const u8 *raw, size_t len)
{
	const u8 *p = raw, *end = raw + len;

	u8    kinds[NLAYERS];
	u16   counts[NLAYERS];
	Path *lists[NLAYERS];
	memset(lists, 0, sizeof lists);
	const u8 *pixAt[NLAYERS];

	for (int i = 0; i < NLAYERS; i++) {
		if (p >= end) goto fail;
		kinds[i] = *p++;
		counts[i] = 0; pixAt[i] = NULL;

		if (kinds[i] == LK_VECTOR) {
			if (end - p < 2) goto fail;
			u16 np = g_u16(p); p += 2;
			if (np > PATHS_MAX) goto fail;
			if (np) {
				lists[i] = (Path *)calloc(np, sizeof(Path));
				if (!lists[i]) goto fail;
			}
			for (int k = 0; k < np; k++) {
				if (end - p < 8) goto fail;
				u16 nc = g_u16(p); p += 2;
				u8  wd = *p++;
				u32 cl = g_u32(p); p += 4;
				u8  cs = *p++;
				if (nc < 2 || nc > NODE_MAX) goto fail;
				if ((size_t)(end - p) < (size_t)nc * NODE_BYTES) goto fail;
				Node *nd = (Node *)malloc(sizeof(Node) * nc);
				if (!nd) goto fail;
				for (int j = 0; j < nc; j++) {
					nd[j].x  = (s16)g_u16(p);      nd[j].y  = (s16)g_u16(p + 2);
					nd[j].ix = (s16)g_u16(p + 4);  nd[j].iy = (s16)g_u16(p + 6);
					nd[j].ox = (s16)g_u16(p + 8);  nd[j].oy = (s16)g_u16(p + 10);
					nd[j].smooth = p[12];
					nd[j].w = 0;
					p += NODE_BYTES;
				}
				lists[i][k].n = nd; lists[i][k].count = nc;
				lists[i][k].width = wd ? wd : 1;
				lists[i][k].rgba = cl; pathSetFlags(&lists[i][k], cs);
				counts[i]++;
			}
		} else {
			size_t need = (size_t)CANVAS_W * CANVAS_H * 4;
			if ((size_t)(end - p) < need) goto fail;
			pixAt[i] = p;
			p += need;
		}
	}

	// o que vem depois e opcional: arquivo antigo acaba antes
	u8 locks  = p < end ? *p++ : 0;
	u8 hidden = p < end ? *p++ : 0;
	for (int i = 0; i < NLAYERS; i++) {
		for (int k = 0; kinds[i] == LK_VECTOR && k < counts[i] && p < end; k++) {
			if (!*p++) continue;
			Path *pa = &lists[i][k];
			if (end - p < pa->count * 2) { p = end; break; }
			for (int j = 0; j < pa->count; j++) { pa->n[j].w = g_u16(p); p += 2; }
		}
	}

	// daqui para baixo nao pode mais falhar
	for (int i = 0; i < NLAYERS; i++) {
		layer[i].locked = locks & (1 << i);
		layer[i].hidden = hidden & (1 << i);
		pathsClear(i);
		layer[i].kind = kinds[i];     // o arquivo manda no tipo da camada
		if (kinds[i] == LK_VECTOR) {
			for (int k = 0; k < counts[i]; k++) layer[i].path[k] = lists[i][k];
			layer[i].paths = layer[i].pathsHi = counts[i];
			free(lists[i]);
			bakeLayer(i);
		} else {
			for (int y = 0; y < CANVAS_H; y++)
				memcpy(layer[i].px + (size_t)y * TEX_W,
				       pixAt[i] + (size_t)y * CANVAS_W * 4, (size_t)CANVAS_W * 4);
		}
	}
	return true;

fail:
	for (int i = 0; i < NLAYERS; i++) {
		if (!lists[i]) continue;
		for (int k = 0; k < counts[i]; k++) pathFree(&lists[i][k]);
		free(lists[i]);
	}
	return false;
}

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

// So as camadas vetoriais: a raster e rascunho e nao tem como virar curva.
static bool exportSVG(void)
{
	char path[64];
	if (!freeName(path, sizeof path, "svg")) return false;
	FILE *f = fopen(path, "w");
	if (!f) return false;

	fprintf(f, "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"%d\" height=\"%d\" "
	           "viewBox=\"0 0 %d %d\">\n", CANVAS_W, CANVAS_H, CANVAS_W, CANVAS_H);
	for (int i = 0; i < NLAYERS; i++) {
		if (layer[i].kind != LK_VECTOR || layer[i].hidden) continue;
		for (int k = 0; k < layer[i].paths; k++) {
			const Path *p = &layer[i].path[k];
			bool taper = pathVariable(p), fill = p->closed && p->filled;
			double alpha = (255 - (p->rgba >> 24)) / 255.0;
			if (taper) {
				// preenchimento e contorno contam uma vez so na transparencia
				fprintf(f, "<g opacity=\"%.2f\">\n", alpha);
				if (!fill) { svgTaper(f, p); fprintf(f, "</g>\n"); continue; }
			}
			fprintf(f, "<path d=\"M %g %g", p->n[0].x / 8.0, p->n[0].y / 8.0);
			for (int s = 0; s < pathSegs(p); s++) {
				const Node *a = &p->n[s], *b = &p->n[(s + 1) % p->count];
				fprintf(f, " C %g %g %g %g %g %g",
				        (a->x + a->ox) / 8.0, (a->y + a->oy) / 8.0,
				        (b->x + b->ix) / 8.0, (b->y + b->iy) / 8.0,
				        b->x / 8.0, b->y / 8.0);
			}
			if (p->closed) fprintf(f, " Z");
			if (taper) {
				fprintf(f, "\" fill-rule=\"evenodd\" fill=\"#%06lx\"/>\n",
				        (unsigned long)(p->rgba & 0xFFFFFF));
				svgTaper(f, p);
				fprintf(f, "</g>\n");
				continue;
			}
			fprintf(f, "\" stroke=\"#%06lx\" stroke-width=\"%g\" stroke-linecap=\"round\" "
			           "stroke-linejoin=\"round\" fill-rule=\"evenodd\" fill=",
			        (unsigned long)(p->rgba & 0xFFFFFF), p->width * 0.85);
			if (fill) fprintf(f, "\"#%06lx\"", (unsigned long)(p->rgba & 0xFFFFFF));
			else      fprintf(f, "\"none\"");
			if (p->rgba >> 24) fprintf(f, " opacity=\"%.2f\"", alpha);
			fprintf(f, "/>\n");
		}
	}
	fprintf(f, "</svg>\n");
	bool ok = !ferror(f);
	ok = (fclose(f) == 0) && ok;
	if (!ok) remove(path);
	return ok;
}

static u32 pickColor(int x, int y)
{
	u32 r = 255, g = 255, b = 255;
	for (int i = 0; i < NLAYERS; i++) {
		if (layer[i].hidden) continue;
		u32 s = layer[i].px[y * TEX_W + x], a = s & 0xFF, ia = 255 - a;
		r = ((s >> 24) * a + r * ia) / 255;
		g = (((s >> 16) & 0xFF) * a + g * ia) / 255;
		b = (((s >> 8) & 0xFF) * a + b * ia) / 255;
	}
	return (r << 16) | (g << 8) | b;
}

static void flatten(u8 *flat)
{
	for (int y = 0; y < CANVAS_H; y++) {
		for (int x = 0; x < CANVAS_W; x++) {
			u32 r = 255, g = 255, b = 255;            // o papel
			for (int i = 0; i < NLAYERS; i++) {
				u32 s  = layer[i].px[y * TEX_W + x];
				u32 sa = s & 0xFF;
				if (!sa || layer[i].hidden) continue;
				u32 ia = 255 - sa;
				r = (((s >> 24) & 0xFF) * sa + r * ia) / 255;
				g = (((s >> 16) & 0xFF) * sa + g * ia) / 255;
				b = (((s >>  8) & 0xFF) * sa + b * ia) / 255;
			}
			u8 *d = flat + ((size_t)y * CANVAS_W + x) * 4;
			d[0] = r; d[1] = g; d[2] = b; d[3] = 255;
		}
	}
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

static void smoothLoad(void)
{
	FILE *f = fopen(SMOOTH_CFG, "rb");
	if (!f) return;
	int c = fgetc(f);
	if (c >= '0' && c < '0' + SMOOTH_N) smoothing = c - '0';
	fclose(f);
}

static void smoothSet(int n)
{
	smoothing = (n + SMOOTH_N) % SMOOTH_N;
	mkdir("sdmc:/3dsilu", 0777);
	FILE *f = fopen(SMOOTH_CFG, "wb");
	if (!f) return;
	fputc('0' + smoothing, f);
	fclose(f);
}

// ------------------------------------------------------------- menu

static bool menuOpen;

static bool layerEmpty(int li)
{
	if (layer[li].kind == LK_VECTOR) return layer[li].paths == 0;
	for (int y = 0; y < CANVAS_H; y++)
		for (int x = 0; x < CANVAS_W; x++)
			if (layer[li].px[y * TEX_W + x] & 0xFF) return false;
	return true;
}

// So camada vazia muda de tipo, para nada se perder. O historico vai junto:
// uma entrada de um tipo aplicada na camada de outro apagaria o desenho.
static bool layerToggleKind(void)
{
	if (layerShut(active) || !layerEmpty(active)) return false;
	for (int i = 0; i < undoCount; i++) undoRelease(i);
	undoCount = undoPos = 0;
	pathsClear(active);
	layer[active].kind = layer[active].kind == LK_VECTOR ? LK_RASTER : LK_VECTOR;
	projDirty = true;
	return true;
}

static void layerToggleLock(void)
{
	layer[active].locked = !layer[active].locked;
	projDirty = true;
}

#include "home.h"
#include "elementos.h"
#include "menu.h"

// Tela de cima: as quatro ferramentas e, acima delas, o botao do menu.
static void drawBar(C2D_TextBuf buf)
{
	static const char *const key[TAB_N] = { "Y", "X", "B", "A" };
	C2D_DrawRectSolid(0, UI_HINT_Y, 0.6f, 400, UI_HINT_H, UI_BG);
	float x = 4 + uiKey(buf, "L", 4, UI_HINT_Y + 3, 0.65f, UI_SURF2, UI_TEXT, true);
	C2D_Text t;
	uiTextW(buf, &t, "menu", 0.45f);
	uiText(&t, x + 5, UI_HINT_Y + 3, 0.7f, 0.45f, UI_MUTED);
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

	sub.width  = CANVAS_W;
	sub.height = CANVAS_H;
	sub.left   = 0.0f;
	sub.top    = 1.0f;
	sub.right  = (float)CANVAS_W / TEX_W;          // 0.625
	sub.bottom = 1.0f - (float)CANVAS_H / TEX_H;   // 0.0625

	for (int i = 0; i < NLAYERS; i++) {
		layer[i].px = (u32 *)linearAlloc(TEX_W * TEX_H * 4);
		memset(layer[i].px, 0, TEX_W * TEX_H * 4);
		C3D_TexInit(&layer[i].tex, TEX_W, TEX_H, GPU_RGBA8);
		C3D_TexSetFilter(&layer[i].tex, GPU_NEAREST, GPU_LINEAR);   // a previa reduz
		layer[i].img.tex    = &layer[i].tex;
		layer[i].img.subtex = &sub;
		// andaime: sem UI para criar camada, a de cima nasce vetorial
		layer[i].kind = (i == NLAYERS - 1) ? LK_VECTOR : LK_RASTER;
	}
	undoAlloc();
	editBase = (u32 *)malloc((size_t)CANVAS_W * CANVAS_H * 4);
	refLoad(&ref, "sdmc:/3dsilu/referencia.png");   // sem arquivo, sem referencia
	setActive(0);
	brushRGB = hsv2rgb(colH, colS, colV);

	buildMask(brushR);
	bool healthy = clipSelfTest();
	memset(layer[0].px, 0, TEX_W * TEX_H * 4);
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
	projDirty = false;        // os autotestes mexem no desfazer, nao no desenho
	busyRT = bot;             // daqui em diante o trabalho demorado mostra spinner
	smoothLoad();

	if (!healthy)
		for (int y = 0; y < CANVAS_H; y++)
			for (int x = 0; x < CANVAS_W; x++)
				layer[0].px[y * TEX_W + x] = RGBA8(255, 0, 0, 255);

	// comeca na tela inicial (se um autoteste falhar, vai direto ao vermelho)
	bool atHome = healthy;
	int  still = 0;                       // quadros sem nada mudar embaixo
	float seen[5] = { 0, 0, 0, 0, 1 };
	if (atHome) filesRefresh(NULL);

	C2D_TextBuf textBuf = C2D_TextBufNew(1024);
	int   pen = 0;        // 0 fora, 1 primeira amostra descartada, 2 desenhando, 3 ignorar
	float px = 0, py = 0, lx = 0, ly = 0;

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
		int modal = menuOpen ? 1 : picker ? 2 : shapeWin ? 3 : elemOpen ? 4 : 0;

		// L e Y/X/B/A valem em todo o editor, menos no meio de um traco
		if (!atHome && healthy && pen != 1 && pen != 2 && pen != 4 && !drag && !grabbed) {
			if (kDown & KEY_L) {
				if (menuOpen) menuOpen = false;
				else          menuShow();
			} else if (kDown & KEY_Y) setTool(TAB_MOVE);
			else if (kDown & KEY_X)   setTool(TAB_PEN);
			else if (kDown & KEY_B)   setTool(TAB_ERASE);
			else if (kDown & KEY_A)   setTool(TAB_SHAPES);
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
		if (!atHome && !elemOpen) {
			float nz = vz;
			if (padY > 30 && !padHeld) {
				// no curso todo, dobra em cerca de meio segundo
				nz = fminf(fmaxf(vz * powf(2.0f, pad.dy / 4500.0f), 1), 8);
				if (pad.dy < 0 && nz < 1.03f) nz = 1;
			}
			if (nz != vz && pen != 2 && pen != 4 && !drag) {
				// o ponto de ancora fica parado na tela: o ultimo toque na selecao
				// e nos nos, quando visivel; senao o centro
				float ax = vx + CANVAS_W / vz / 2, ay = vy + CANVAS_H / vz / 2;
				if ((selMode || nodeMode) && curX >= vx && curX <= vx + CANVAS_W / vz &&
				    curY >= vy && curY <= vy + CANVAS_H / vz) { ax = curX; ay = curY; }
				vx = ax - (ax - vx) * vz / nz;
				vy = ay - (ay - vy) * vz / nz;
				vz = nz;
			}
			// afastar ate o fim devolve o papel inteiro, no lugar
			if (nz <= 1 && pad.dy < -30 && !padHeld) vx = vy = 0;
			viewClamp();
		}

		// quem esta usando botao, caneta ou pad nao esta parado
		if (hidKeysDown() || (hidKeysHeld() & KEY_TOUCH) || padY > 30 || padHeld) idleFrames = 0;
		else idleFrames++;
		if (healthy && !atHome && projDirty && pen != 2 && idleFrames > 120) {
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
			elemInput(kDown);
			pen = 3;                      // o toque na lista nao desenha
		} else if (menuOpen) {
			if (menuInput(kDown, kHeld)) { atHome = true; filesRefresh(curName); }
			pen = 3;                      // o toque que fechou o menu nao desenha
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
							if (curTool() == TAB_MOVE) setTool(TAB_PEN);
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
		} else if ((kDown & KEY_TOUCH) && tp.py >= SB_Y && barShown()) {
			barPress(tp.px);
			swallow = true;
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
						    undoPushNodes(selPath))
							grabbed = nodeCand;
					}
					if (grabbed) {
						curX = fminf(fmaxf(tx, 0), CANVAS_W - 1);
						curY = fminf(fmaxf(ty, 0), CANVAS_H - 1);
						nodeMoveTo(p, nodeIdx, grabbed, curX, curY);
						editDirty = true;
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
				nodeEnter(nodeNearest(&L->path[retap], curX, curY));
				retap = -1;
			}
		} else {
			// o toque ignorado so acaba quando a caneta sai
			if (pen == 3 && !(hidKeysHeld() & KEY_TOUCH)) pen = 0;

			if (kUp & KEY_TOUCH) {
				// suavizacao forte atrasa o traco: leva a ponta ate onde a caneta parou
				if (pen == 2 && smoothing >= 2) {
					segment(px, py, lx, ly);
					sampAdd(lx, ly);
				}
				stroking = false;
				if (pen == 4) shapeCommit();
				if (pen == 2 && layer[active].kind == LK_VECTOR) vectorCommit();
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
					lockWarn(layer[active].hidden ? "Camada oculta" : "Camada bloqueada");
					pen = 3;
				} else if (tool) {
					float x = vx + t.px / vz, y = vy + t.py / vz;
					if (pen == 0) {
						pen = 1;                         // primeira amostra descartada
					} else {
						if (pen == 1) { sx0 = x; sy0 = y; pen = 4; }
						sx1 = x; sy1 = y;
						if (kHeld & KEY_R) shapeLock(tool, sx0, sy0, &sx1, &sy1);
					}
				} else if (eraser && layer[active].kind == LK_VECTOR) {
					// borracha em vetor apaga o caminho inteiro sob a caneta;
					// como no pincel, a primeira amostra e descartada
					if (!(kDown & KEY_TOUCH)) {
						int hit = pathPick(layer[active].path, layer[active].paths,
						                   vx + t.px / vz, vy + t.py / vz, brushR / vz + 2);
						if (hit >= 0) {
							static bool mark[PATHS_MAX];
							memset(mark, 0, sizeof mark);
							mark[hit] = true;
							pathsDelete(mark);
						}
					}
				} else if (pen == 0) {              // primeira amostra: so posiciona
					px = vx + t.px / vz; py = vy + t.py / vz;
					pen = 1; residual = 0;
				} else {
					lx = vx + t.px / vz; ly = vy + t.py / vz;
					// a primeira amostra e descartada: nao deixa a forte arrastar dela
					float k = pen == 1 ? fmaxf(SMOOTH_K[smoothing], 0.6f) : SMOOTH_K[smoothing];
					float nx = px + (lx - px) * k;
					float ny = py + (ly - py) * k;
					if (pen == 1) {
						px = nx; py = ny; pen = 2;
						undoPush();          // so aqui: toque de 1 frame nao vira passo
						if (opacity < 255) strokeBegin();
						stamp((int)px, (int)py);
						sampN = 0; sampAdd(px, py);
					} else {
						segment(px, py, nx, ny);
						sampAdd(nx, ny);
						px = nx; py = ny;
					}
				}
			}
		}
		// a janela mudou com a caneta na tela: a de baixo nao recebe o resto
		if ((menuOpen ? 1 : picker ? 2 : shapeWin ? 3 : elemOpen ? 4 : 0) != modal &&
		    (hidKeysHeld() & KEY_TOUCH))
			swallow = true;

		if ((nodeMode || drag) && editDirty) editLive();
		// time-lapse: um quadro por acao, so quando ela terminou
		if (tlPending && !atHome && pen != 2 && !drag && !grabbed && !padHeld && !(kHeld & KEY_TOUCH)) {
			tlCapture();
			tlPending = false;
		}

		// shortcut: sobe as tres camadas todo frame. Uma so bastaria, mas o
		// transfer custa 183 us e um flag de sujo que erra deixa pixel velho
		// na tela. Rever se o numero de camadas crescer.
		for (int i = 0; i < NLAYERS; i++) {
			GSPGPU_FlushDataCache(layer[i].px, TEX_W * TEX_H * 4);
			C3D_SyncDisplayTransfer((u32 *)layer[i].px, GX_BUFFER_DIM(TEX_W, TEX_H),
			                        (u32 *)layer[i].tex.data, GX_BUFFER_DIM(TEX_W, TEX_H),
			                        TRANSFER_FLAGS);
		}

		C3D_FrameBegin(C3D_FRAME_SYNCDRAW);

		// ---- tela de cima: o canvas inteiro, sempre; nunca amplia
		C2D_TextBufClear(textBuf);
		C2D_TargetClear(top, UI_BG);
		C2D_SceneBegin(top);

		if (atHome) {
			homeDrawTop(textBuf);
			if (flashFrames > 0) C2D_DrawRectSolid(372, 4, 0.5f, 20, 8, UI_BAD);
		} else {
			const float k = 0.825f;           // previa 264x198, acima da legenda
			C2D_DrawRectSolid(0, 0, 0.05f, 264, 198, UI_WHITE);
			for (int i = 0; i < NLAYERS; i++)
				if (!layer[i].hidden)
					C2D_DrawImageAt(layer[i].img, 0, 0, 0.1f + i * 0.05f, NULL, k, k);
			if (vz > 1 || vx != 0 || vy != 0) {
				float x0 = fmaxf(vx, 0) * k, x1 = fminf(vx + CANVAS_W / vz, CANVAS_W) * k;
				float y0 = fmaxf(vy, 0) * k, y1 = fminf(vy + CANVAS_H / vz, CANVAS_H) * k;
				box(x0, y0, x1 - x0, y1 - y0, UI_ACCENT, 0.4f);
			}
			if (elemOpen) elemDrawTop(k);

			// coluna: camadas, pincel, referencia
			for (int i = 0; i < NLAYERS; i++) {
				float ty = 6.0f + (NLAYERS - 1 - i) * 42.0f;
				uiRound(272, ty - 2, 52, 40, 4, i == active ? UI_ACCENT : UI_SURF2, 0.1f);
				C2D_DrawRectSolid(274, ty, 0.2f, 48, 36, UI_WHITE);
				C2D_DrawImageAt(layer[i].img, 274, ty, 0.3f, NULL, 0.15f, 0.15f);
				if (layer[i].kind == LK_VECTOR) uiIcon(IC_NODES, 331, ty + 11, UI_MUTED, 0.3f);
				if (layer[i].hidden) {
					C2D_DrawRectSolid(274, ty, 0.32f, 48, 36, UI_SCRIM);
					uiIcon(IC_EYE_OFF, 291, ty + 11, UI_TEXT, 0.4f);
				}
				if (layer[i].locked) {
					uiRound(304, ty + 18, 16, 16, 4, UI_SURF, 0.35f);
					uiIcon(IC_LOCK, 305, ty + 19, UI_TEXT, 0.4f);
				}
			}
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
			if (ref.ok) refDraw(&ref, 272.0f, 132.0f, 120.0f, 62.0f);

			// desfazer: um traco por passo, na base da previa
			for (int i = 0; i < undoCount; i++)
				C2D_DrawRectSolid(4 + i * 7, 191, 0.5f, 5, 4, i < undoPos ? UI_INK : UI_LINE);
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
			// ampliado: o fator e como mover a vista
			if (vz > 1) {
				char s[12];
				snprintf(s, sizeof s, "%.1fx", vz);
				uiRound(4, 170, 44, 18, 4, UI_SURF, 0.55f);
				text(textBuf, s, 9, 171, 0.58f, UI_TEXT);
			}
			if (lockFrames > 0) {
				lockFrames--;
				uiRound(56, 6, 152, 20, 6, UI_SURF, 0.56f);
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
		if (atHome || vz <= 1 || moved || busyShown || ringFrames > 0 || (hidKeysHeld() | hidKeysUp())) still = 0;
		else if (still < 100) still++;
		busyShown = false;
		if (still < 4) {
		C2D_TargetClear(bot, UI_BG);
		C2D_SceneBegin(bot);
		if (atHome) {
			if (!playFile) homeDrawBottom(textBuf);
		} else if (elemOpen) {
			elemDraw(textBuf);
		} else {
			C2D_DrawRectSolid(-vx * vz, -vy * vz, 0.05f, CANVAS_W * vz, CANVAS_H * vz, UI_WHITE);
			for (int i = 0; i < NLAYERS; i++) {
				float z = 0.1f + i * 0.1f;
				if (layer[i].hidden) continue;
				// ampliado, o vetor e redesenhado das curvas; durante o
				// traco vale o bitmap, que e onde o traco cru esta
				if (vz > 1 && layer[i].kind == LK_VECTOR && !(i == active && pen == 2) && !translucent(i))
					for (int k = 0; k < layer[i].paths; k++)
						drawPathVector(&layer[i].path[k], 0, 0, vx, vy, CANVAS_W / vz, CANVAS_H / vz, vz, z);
				else
					C2D_DrawImageAt(layer[i].img, -vx * vz, -vy * vz, z, NULL, vz, vz);
			}
			if (pen == 4) {
				Path p;
				if (shapeCurrent(&p)) {
					drawPathVector(&p, 0, 0, vx, vy, CANVAS_W / vz, CANVAS_H / vz, vz, 0.8f);
					pathFree(&p);
				}
			}
			// anel de espessura: onde a caneta aperta o canvas
			if (!selMode && !nodeMode && !menuOpen && !picker && !shapeWin && !dropper &&
			    pen != 3 && (kHeld & KEY_TOUCH)) {
				touchPosition t;
				hidTouchRead(&t);
				uiRing(t.px, t.py, brushR * vz, 0.85f);
			}
			if ((selMode || nodeMode) && !picker && !menuOpen) {
				const Layer *L = &layer[active];
				clipX0 = vx; clipY0 = vy;
				clipX1 = vx + CANVAS_W / vz; clipY1 = vy + CANVAS_H / vz;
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
	if (healthy && !atHome && projDirty) projDoSave();   // saida pelo menu HOME

	for (int i = 0; i < NLAYERS; i++) {
		C3D_TexDelete(&layer[i].tex);
		linearFree(layer[i].px);
	}
	C2D_Fini();
	C3D_Fini();
	gfxExit();
	return 0;
}
