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

#define EMA      0.6f   // suavizacao do toque; o resto do tremor e da mao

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
} Layer;

static Layer layer[NLAYERS];
static Tex3DS_SubTexture sub;
static int   active;
static u32  *canvas;      // sempre layer[active].px

static void bakeLayer(int li);   // definido junto do pincel, que ele reusa

static u8   mask[MASK_DIM * MASK_DIM];
static int  brushR = 6;
static u32  brushRGB;
static int  opacity = 255;
static bool dropper;
static int  tool;                     // SH_BRUSH ou a forma ativa
static bool shapeFilled, rUsed;
static float sx0, sy0, sx1, sy1;      // cantos da forma sendo arrastada
static int  rz = -1;                  // alca sendo puxada, -1 = nenhuma
static bool rzMoved;
static Node rzOrig[256];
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
static bool xform, drag, armed;
// Painel aberto sobre uma selecao: mostra e edita o caminho (como no Figma).
// O pincel e guardado e volta ao fechar.
static int  pickSel = -1;
static bool pickPushed;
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

// ---------------------------------------------------------------- pincel

static void buildMask(int r)
{
	int   dim   = 2 * r + 1;
	float inner = r * 0.65f;          // miolo cheio, borda suave nos 35% de fora
	for (int y = 0; y < dim; y++) {
		for (int x = 0; x < dim; x++) {
			float dx = (float)x - r, dy = (float)y - r;
			float d  = sqrtf(dx * dx + dy * dy);
			float a;
			if (d <= inner)   a = 1.0f;
			else if (d >= r)  a = 0.0f;
			else              a = 1.0f - (d - inner) / (r - inner);
			mask[y * MASK_DIM + x] = (u8)(a * 255.0f + 0.5f);
		}
	}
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
	int r = brushR, dim = 2 * r + 1;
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

// Uma pilha com entradas de tres naturezas: pixels (camada raster), contagem
// de caminhos (traco novo numa camada vetorial) e copia dos nos (edicao de
// um caminho). Uma tag e um switch, nao tres arquiteturas.
enum { UK_PIXELS, UK_PATHS, UK_NODES, UK_DEL, UK_SWAP };

static u8    undoKind[UNDO_MAX];
static Node *undoNodes[UNDO_MAX];
static u16   undoNodeN[UNDO_MAX];
static s16   undoNodeI[UNDO_MAX];
static u8    undoClosed[UNDO_MAX];
static u8    undoWidth[UNDO_MAX];
static u32   undoRgba[UNDO_MAX];

static u8 pathFlags(const Path *p) { return (p->closed ? 1 : 0) | (p->filled ? 2 : 0); }
static void pathSetFlags(Path *p, u8 f) { p->closed = f & 1; p->filled = f & 2; }

static void undoRelease(int i)
{
	free(undoNodes[i]);
	undoNodes[i] = NULL;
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
		undoBuf[undoSlots - 1] = oldestBuf;
		undoNodes[undoSlots - 1] = NULL;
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
static void undoPushNodes(int pi)
{
	const Path *p = &layer[active].path[pi];
	Node *cp = (Node *)malloc(sizeof(Node) * p->count);
	if (!cp) return;
	memcpy(cp, p->n, sizeof(Node) * p->count);

	int i = undoSlot();
	if (i < 0) { free(cp); return; }
	undoKind[i]  = UK_NODES;
	undoNodes[i] = cp;
	undoNodeN[i] = p->count;
	undoNodeI[i] = (s16)pi;
	undoClosed[i] = pathFlags(p);
	undoWidth[i] = p->width;
	undoRgba[i]  = p->rgba;
	undoPos = undoCount;
}

// Apagar e reordenar mexem na lista, nao nos nos. Os caminhos acima de
// `paths` so servem ao refazer, que ja foi descartado: saem do caminho.
static void pathsTrim(void)
{
	Layer *L = &layer[active];
	for (int i = L->paths; i < L->pathsHi; i++) pathFree(&L->path[i]);
	L->pathsHi = L->paths;
}

// Tira o caminho da lista para dentro da entrada, ou poe de volta. Quem tem
// os nos na mao diz o sentido, entao serve de desfazer e de refazer.
static void undoDelStep(int at)
{
	Layer *L = &layer[undoLayer[at]];
	int pi = undoNodeI[at];
	if (undoNodes[at]) {
		if (pi > L->paths || L->paths >= PATHS_MAX) return;
		if (L->pathsHi > L->paths) pathFree(&L->path[L->paths]);
		memmove(&L->path[pi + 1], &L->path[pi], (L->paths - pi) * sizeof(Path));
		L->path[pi] = (Path){ undoNodes[at], undoNodeN[at], undoWidth[at], undoRgba[at], false, false };
		pathSetFlags(&L->path[pi], undoClosed[at]);
		undoNodes[at] = NULL;
		L->pathsHi = ++L->paths;
	} else {
		if (pi >= L->paths) return;
		Path *p = &L->path[pi];
		undoNodes[at] = p->n;      undoNodeN[at] = p->count;
		undoWidth[at] = p->width;  undoRgba[at]  = p->rgba;
		undoClosed[at] = pathFlags(p);
		memmove(&L->path[pi], &L->path[pi + 1], (L->paths - pi - 1) * sizeof(Path));
		L->pathsHi = --L->paths;
	}
}

static void pathSwap(int li, int i)
{
	Path t = layer[li].path[i];
	layer[li].path[i] = layer[li].path[i + 1];
	layer[li].path[i + 1] = t;
}

static void pathDeleteUndoable(int pi)
{
	int i = undoSlot();
	if (i < 0) return;
	pathsTrim();
	undoKind[i] = UK_DEL; undoNodeI[i] = (s16)pi;
	undoPos = undoCount;
	undoDelStep(i);
	bakeLayer(active);
}

// troca o caminho i com o i+1 (o de cima)
static void pathSwapUndoable(int i)
{
	int k = undoSlot();
	if (k < 0) return;
	pathsTrim();
	undoKind[k] = UK_SWAP; undoNodeI[k] = (s16)i;
	undoPos = undoCount;
	pathSwap(active, i);
	bakeLayer(active);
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
	case UK_DEL:
		undoDelStep(at);
		bakeLayer(li);
		break;
	case UK_SWAP:
		pathSwap(li, undoNodeI[at]);
		bakeLayer(li);
		break;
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


// ------------------------------------------------------------- assar
//
// Assar um caminho e achatar as cubicas e rodar o MESMO laco de stamps do
// pincel raster. O codigo do pincel nao muda; muda so de onde vem os pontos.
// Em troca, mexe nos globais do pincel e precisa devolve-los como estavam.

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
	bezierPoint(&p->n[0], &p->n[1], 0.0f, &ax, &ay);
	stamp((int)(ax + 0.5f), (int)(ay + 0.5f));
	for (int s = 0; s < pathSegs(p); s++) {
		const Node *na = &p->n[s], *nb = &p->n[(s + 1) % p->count];
		int st = bezierSteps(na, nb);
		for (int k = 1; k <= st; k++) {
			float bx, by;
			bezierPoint(na, nb, (float)k / st, &bx, &by);
			segment(ax, ay, bx, by);
			ax = bx; ay = by;
		}
	}

	brushR = sR; brushRGB = sC; eraser = sE; canvas = sCv; residual = sRes;
	opacity = sO; stroking = sS;
	buildMask(brushR);
}

static void bakeLayer(int li)
{
	for (int y = 0; y < CANVAS_H; y++)
		memset(layer[li].px + y * TEX_W, 0, CANVAS_W * 4);
	for (int i = 0; i < layer[li].paths; i++)
		bakePath(li, &layer[li].path[i]);
}

static void pathsClear(int li)
{
	for (int i = 0; i < layer[li].pathsHi; i++) pathFree(&layer[li].path[i]);
	layer[li].paths = layer[li].pathsHi = 0;
}


// -------------------------------------------------------- modo nos
//
// O risco nº 2 do projeto: acertar um no de 5 px numa tela resistiva sem
// hover. A resposta e nao disputar a mira - L/R andam pela sequencia de nos,
// o D-pad empurra, o Circle Pad refina, a lupa mostra. O toque e so
// aproximacao grosseira.

enum { GRAB_NONE, GRAB_NODE, GRAB_IN, GRAB_OUT };

static bool nodeMode;
static int  nodeIdx, grabbed, hover, hoverIdx;
static u32 *editBase;       // camada assada SEM o caminho editado, 320x240 justo
static bool editDirty;

// Assar a camada inteira por frame custaria ate ~150 ms numa camada cheia.
// Entao: base uma vez ao entrar, e por frame so o caminho em edicao.
static void editBaseBuild(void)
{
	Layer *L = &layer[active];
	for (int y = 0; y < CANVAS_H; y++)
		memset(L->px + (size_t)y * TEX_W, 0, CANVAS_W * 4);
	for (int i = 0; i < L->paths; i++)
		if (i != selPath) bakePath(active, &L->path[i]);
	for (int y = 0; y < CANVAS_H; y++)
		memcpy(editBase + (size_t)y * CANVAS_W, L->px + (size_t)y * TEX_W, CANVAS_W * 4);
	editDirty = true;
}

static void editLive(void)
{
	Layer *L = &layer[active];
	for (int y = 0; y < CANVAS_H; y++)
		memcpy(L->px + (size_t)y * TEX_W, editBase + (size_t)y * CANVAS_W, CANVAS_W * 4);
	if (selPath >= 0 && selPath < L->paths) bakePath(active, &L->path[selPath]);
	editDirty = false;
}

// O que esta sob o cursor. As alcas so contam no no corrente: numa tela
// pequena, mostrar as alcas de todos seria mais estorvo que ajuda.
static int nodePick(const Path *p, float cx, float cy, int cur, int *outIdx)
{
	float best = 36.0f / (vz * vz);          // 6 px de tela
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

// Desenha caminho, nos, alcas do no corrente e o cursor. Serve para a tela de
// baixo (1:1) e para a lupa (ampliada), so mudando a transformacao.
// Camada vetorial na lupa: redesenha as curvas ja ampliadas, em vez de
// esticar os pixels assados. So os trechos que caem na janela.
static void drawPathVector(const Path *p, float ox, float oy, float rx, float ry,
                           float rw, float rh, float sc, float z)
{
	// 0.85: o pincel assado tem borda suave, o raio visivel e menor que r
	float r = p->width * 0.5f * 0.85f;
	float bx0, by0, bx1, by1;
	pathBBox(p, &bx0, &by0, &bx1, &by1);      // caminho fora da vista nem e achatado
	if (bx1 < rx - r || bx0 > rx + rw + r || by1 < ry - r || by0 > ry + rh + r) return;
	u32   c = c2d_of(p->rgba);
	if (p->closed && p->filled) {
		int   n_ = pathFlatten(p);
		float xs[64];
		for (int row = 0; row < (int)(rh * sc); row++) {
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
		float ax, ay;
		bezierPoint(na, nb, 0.0f, &ax, &ay);
		for (int k = 1; k <= st; k++) {
			float bx, by;
			bezierPoint(na, nb, (float)k / st, &bx, &by);
			if (fmaxf(ax, bx) >= rx - r && fminf(ax, bx) <= rx + rw + r &&
			    fmaxf(ay, by) >= ry - r && fminf(ay, by) <= ry + rh + r) {
				float x0 = ox + (ax - rx) * sc, y0 = oy + (ay - ry) * sc;
				float x1 = ox + (bx - rx) * sc, y1 = oy + (by - ry) * sc;
				C2D_DrawLine(x0, y0, c, x1, y1, c, 2.0f * r * sc, z);
				if (k == 1) C2D_DrawCircleSolid(x0, y0, z, r * sc, c);   // juntas redondas
				C2D_DrawCircleSolid(x1, y1, z, r * sc, c);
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
		selMode = true; xform = false; nodeIdx = -1;
		selPath = L->paths - 1;
		curX = sx1; curY = sy1;
	} else {
		bakePath(active, &p);
		pathFree(&p);
	}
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
	pickPushed = false;
}

static void panelApplySel(void)
{
	if (pickSel < 0 || pickSel >= layer[active].paths) return;
	Path *p = &layer[active].path[pickSel];
	u32 rgba = brushRGB | ((u32)(255 - opacity) << 24);
	if (rgba == p->rgba && brushR * 2 == p->width) return;
	if (!pickPushed) { undoPushNodes(pickSel); pickPushed = true; }   // um passo por abertura
	p->rgba = rgba;
	p->width = brushR * 2;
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
	size_t len = 0;
	for (int i = 0; i < NLAYERS; i++) {
		len += 1;
		if (layer[i].kind == LK_VECTOR) {
			len += 2;
			for (int k = 0; k < layer[i].paths; k++)
				len += 2 + 1 + 4 + 1 + (size_t)layer[i].path[k].count * NODE_BYTES;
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

	// daqui para baixo nao pode mais falhar
	for (int i = 0; i < NLAYERS; i++) {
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
		if (layer[i].kind != LK_VECTOR) continue;
		for (int k = 0; k < layer[i].paths; k++) {
			const Path *p = &layer[i].path[k];
			fprintf(f, "<path d=\"M %g %g", p->n[0].x / 8.0, p->n[0].y / 8.0);
			for (int s = 0; s < pathSegs(p); s++) {
				const Node *a = &p->n[s], *b = &p->n[(s + 1) % p->count];
				fprintf(f, " C %g %g %g %g %g %g",
				        (a->x + a->ox) / 8.0, (a->y + a->oy) / 8.0,
				        (b->x + b->ix) / 8.0, (b->y + b->iy) / 8.0,
				        b->x / 8.0, b->y / 8.0);
			}
			if (p->closed) fprintf(f, " Z");
			fprintf(f, "\" stroke=\"#%06lx\" stroke-width=\"%g\" stroke-linecap=\"round\" "
			           "stroke-linejoin=\"round\" fill-rule=\"evenodd\" fill=",
			        (unsigned long)(p->rgba & 0xFFFFFF), p->width * 0.85);
			if (p->closed && p->filled) fprintf(f, "\"#%06lx\"", (unsigned long)(p->rgba & 0xFFFFFF));
			else                        fprintf(f, "\"none\"");
			if (p->rgba >> 24) fprintf(f, " opacity=\"%.2f\"", (255 - (p->rgba >> 24)) / 255.0);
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
				if (!sa) continue;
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

// ------------------------------------------------------------- menu
enum { MI_SAVE, MI_PNG, MI_SVG, MI_KIND, MI_HOME, MI_N };
static bool menuOpen;
static int  menuSel;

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
	if (!layerEmpty(active)) return false;
	for (int i = 0; i < undoCount; i++) undoRelease(i);
	undoCount = undoPos = 0;
	pathsClear(active);
	layer[active].kind = layer[active].kind == LK_VECTOR ? LK_RASTER : LK_VECTOR;
	projDirty = true;
	return true;
}

static void menuDraw(C2D_TextBuf buf)
{
	const char *item[MI_N] = {
		"Salvar projeto", "Exportar PNG", "Exportar SVG",
		layer[active].kind == LK_VECTOR ? "Camada: vetor" : "Camada: raster",
		"Voltar ao inicio" };
	C2D_DrawRectSolid(0, 0, 0.95f, CANVAS_W, CANVAS_H, C2D_Color32(0, 0, 0, 0x90));
	for (int i = 0; i < MI_N; i++) {
		float y = 30.0f + i * 36.0f;
		C2D_Text t;
		C2D_TextParse(&t, buf, item[i]);
		C2D_DrawRectSolid(60, y, 0.96f, 200, 32, i == menuSel
		                  ? UI_ACCENT : UI_PAPER);
		C2D_DrawText(&t, C2D_WithColor, 72, y + 7, 0.97f, 0.6f, 0.6f,
		             C2D_Color32(0x20, 0x20, 0x20, 0xFF));
	}
}

#include "home.h"

// A legenda muda com o modo.
static void drawHints(C2D_TextBuf buf, bool menu, bool pick)
{
	static const Hint draw_[] = { { "L+<", IC_UNDO }, { "L+>", IC_REDO }, { "L+|", IC_ZOOM }, { "A", IC_RECT },
		{ "|", IC_SIZE }, { "=", IC_LAYERS }, { "B", IC_ERASER }, { "SEL", IC_PALETTE },
		{ "X", IC_DROPPER }, { "Y", IC_SELECT }, { "ST", IC_MENU } };
	static const Hint shape_[] = { { "L+<", IC_UNDO }, { "L+>", IC_REDO }, { "R", IC_LOCK }, { "A", IC_ELLIPSE }, { "B", IC_FILL },
		{ "|", IC_WIDTH }, { "=", IC_LAYERS }, { "SEL", IC_PALETTE }, { "Y", IC_SELECT }, { "ST", IC_MENU } };
	static const Hint sel_[] = { { "L+<", IC_UNDO }, { "L+>", IC_REDO }, { "O", IC_SELECT }, { "+", IC_PAN }, { "L R", IC_WIDTH }, { "SEL", IC_PALETTE },
		{ "X", IC_TRASH }, { "A", IC_NODES }, { "ST", IC_ROTATE }, { "B", IC_BACK } };
	static const Hint xf_[] = { { "=", IC_ROTATE }, { "|", IC_ZOOM }, { "L R", IC_ORDER },
		{ "SEL", IC_FILL }, { "ST", IC_CHECK }, { "B", IC_BACK } };
	static const Hint node_[] = { { "L+<", IC_UNDO }, { "L+>", IC_REDO }, { "L R", IC_PREVNEXT }, { "A", IC_GRAB }, { "+", IC_PAN }, { "Y", IC_CURVE },
		{ "X", IC_TRASH }, { "SEL", IC_PLUS }, { "ST", IC_LOOP }, { "B", IC_BACK } };
	static const Hint menu_[] = { { "|", IC_PAN }, { "A", IC_CHECK }, { "B", IC_BACK } };
	static const Hint pick_[] = { { "SEL", IC_CHECK } };
#define L_(a) uiLegend(buf, a, sizeof a / sizeof a[0], 216)
	if      (menu)     L_(menu_);
	else if (pick)     L_(pick_);
	else if (nodeMode) L_(node_);
	else if (selMode)  { if (xform) L_(xf_); else L_(sel_); }
	else if (tool)     L_(shape_);
	else               L_(draw_);
#undef L_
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

	if (!healthy)
		for (int y = 0; y < CANVAS_H; y++)
			for (int x = 0; x < CANVAS_W; x++)
				layer[0].px[y * TEX_W + x] = RGBA8(255, 0, 0, 255);

	// comeca na tela inicial (se um autoteste falhar, vai direto ao vermelho)
	bool atHome = healthy, zoomUsed = false;
	int  still = 0;                       // quadros sem nada mudar embaixo
	float seen[4] = { 0, 0, 0, 0 };
	bool  panning = false;                 // L + caneta arrastando a vista
	int   panX = 0, panY = 0;
	float lastCurX = -1, lastCurY = -1;
	if (atHome) filesRefresh(NULL);

	C2D_TextBuf textBuf = C2D_TextBufNew(1024);
	int   pen = 0;        // 0 fora, 1 primeira amostra descartada, 2 desenhando, 3 ignorar
	float px = 0, py = 0;

	while (aptMainLoop()) {
		hidScanInput();
		u32 kDown = hidKeysDown(), kHeld = hidKeysHeld(), kUp = hidKeysUp();


		if (atHome) {
			bool open = false;
			if (!homeInput(kDown, &open)) break;
			if (open) { atHome = false; pen = 3; idleFrames = 0; }
			kDown = kHeld = kUp = 0;       // nada vaza para o editor
		}

		// L tambem e modificador do zoom: a acao dele so dispara ao soltar
		if (!atHome && !menuOpen && !picker) {
			int step = ((kDown & KEY_ZR) ? 1 : 0) - ((kDown & KEY_ZL) ? 1 : 0);
			if (kDown & KEY_L) zoomUsed = false;
			int undoReq = 0;             // desfazer e refazer so em combinacao
			if (kHeld & KEY_L) {
				if (kDown & KEY_DUP)    step = 1;
				if (kDown & KEY_DDOWN)  step = -1;
				if (kDown & KEY_DLEFT)  undoReq = -1;
				if (kDown & KEY_DRIGHT) undoReq = 1;
				if (step || undoReq) zoomUsed = true;
				kDown &= ~(KEY_L | KEY_DUP | KEY_DDOWN | KEY_DLEFT | KEY_DRIGHT);
				} else if ((kUp & KEY_L) && !zoomUsed) {
				kDown |= KEY_L;
			}
			if (!panning && (kHeld & KEY_L) && (kDown & KEY_TOUCH) && pen != 2 && pen != 4 && !drag) {
				touchPosition t;
				hidTouchRead(&t);
				panning = true;
				panX = t.px; panY = t.py;
			}
			if (panning) {
				if (kHeld & KEY_TOUCH) {
					touchPosition t;
					hidTouchRead(&t);
					vx -= (t.px - panX) / vz;
					vy -= (t.py - panY) / vz;
					panX = t.px; panY = t.py;
				} else {
					panning = false;
				}
				kDown &= ~KEY_TOUCH; kHeld &= ~KEY_TOUCH; kUp &= ~KEY_TOUCH;
				zoomUsed = true;                // soltar o L nao desfaz
			}
			if ((tool && !selMode && !nodeMode) || (selMode && !xform)) {
				if (kDown & KEY_R) rUsed = false;
				if (kHeld & KEY_R) kDown &= ~KEY_R;
				else if ((kUp & KEY_R) && !rUsed) kDown |= KEY_R;
			}
			if (undoReq && healthy && pen != 2 && pen != 4 && !drag && !panning) {
				grabbed = GRAB_NONE;
				if (undoReq < 0) undoDo();
				else             undoRedo();
				// a edicao em curso tem que enxergar o resultado
				Layer *L = &layer[active];
				if (nodeMode && selPath >= 0 && selPath < L->paths) {
					if (nodeIdx >= L->path[selPath].count) nodeIdx = L->path[selPath].count - 1;
					editBaseBuild();
				} else if (nodeMode) {
					nodeMode = false; selMode = true; selPath = -1; nodeIdx = -1;
					bakeLayer(active);
				} else if (selMode && selPath >= L->paths) {
					selPath = -1;
				}
			}
			if (step && pen != 2 && pen != 4 && !drag) {
				float cx = vx + CANVAS_W / vz / 2, cy = vy + CANVAS_H / vz / 2;
				if (selMode || nodeMode) { cx = curX; cy = curY; }
				vz = step > 0 ? (vz < 8 ? vz * 2 : 8) : (vz > 1 ? vz / 2 : 1);
				vx = cx - CANVAS_W / vz / 2;
				vy = cy - CANVAS_H / vz / 2;
			}
			if (!selMode && !nodeMode && pen != 2) {          // Circle Pad move a vista
				circlePosition pad;
				hidCircleRead(&pad);
				if (pad.dx > 20 || pad.dx < -20) vx += pad.dx * 0.03f / vz;
				if (pad.dy > 20 || pad.dy < -20) vy -= pad.dy * 0.03f / vz;
			} else if ((selMode || nodeMode) && !(kHeld & KEY_TOUCH) && !panning &&
			           (step || curX != lastCurX || curY != lastCurY)) {          // a vista segue o cursor
				float mx = 24 / vz, my = 24 / vz;
				if (curX < vx + mx) vx = curX - mx;
				if (curY < vy + my) vy = curY - my;
				if (curX > vx + CANVAS_W / vz - mx) vx = curX - CANVAS_W / vz + mx;
				if (curY > vy + CANVAS_H / vz - my) vy = curY - CANVAS_H / vz + my;
			}
			lastCurX = curX; lastCurY = curY;
			if (vx > CANVAS_W - CANVAS_W / vz) vx = CANVAS_W - CANVAS_W / vz;
			if (vy > CANVAS_H - CANVAS_H / vz) vy = CANVAS_H - CANVAS_H / vz;
			if (vx < 0) vx = 0;
			if (vy < 0) vy = 0;
		}

		if (kDown || (kHeld & KEY_TOUCH)) idleFrames = 0; else idleFrames++;
		if (healthy && !atHome && projDirty && pen != 2 && idleFrames > 120) {
			flashOk = projDoSave();   // autosave na pausa, nunca no meio do traco
			flashFrames = 60;
		}

		if (menuOpen) {
			int pick = -1;
			if (kDown & KEY_DUP)   menuSel = (menuSel + MI_N - 1) % MI_N;
			if (kDown & KEY_DDOWN) menuSel = (menuSel + 1) % MI_N;
			if (kDown & KEY_A)     pick = menuSel;
			if (kDown & (KEY_B | KEY_START)) menuOpen = false;
			if (kDown & KEY_TOUCH) {
				touchPosition t;
				hidTouchRead(&t);
				if (t.px >= 60 && t.px < 260 && t.py >= 30 && t.py < 30 + MI_N * 36)
					pick = menuSel = (t.py - 30) / 36;
				else
					menuOpen = false;
			}
			if (pick == MI_HOME) {
				if (projDirty && !projDoSave()) { flashOk = false; flashFrames = 90; menuOpen = false; }
				else { atHome = true; menuOpen = false; filesRefresh(curName); }
			} else if (pick >= 0) {
				flashOk = pick == MI_SAVE ? projDoSave() : pick == MI_PNG ? exportPNG()
				        : pick == MI_SVG ? exportSVG() : layerToggleKind();
				flashFrames = 90;
				menuOpen = false;
			}
			pen = 3;                      // o toque que fechou o menu nao desenha
		} else if (picker) {
			if (kDown & KEY_SELECT) picker = false;
			if (kHeld & KEY_TOUCH) {
				touchPosition t;
				hidTouchRead(&t);
				bool inside = t.px >= PK_X && t.px < PK_X + PK_W &&
				              t.py >= PK_Y && t.py < PK_Y + PK_H;
				if (!inside) {
					if (kDown & KEY_TOUCH) picker = false;   // tocar fora fecha
				} else {
					int r = brushR;
					int wants = pickerTouch(t.px, t.py, &colH, &colS, &colV, &opacity, &r);
					if (wants == PICK_DROPPER) {
						if (!selMode) { picker = false; dropper = true; }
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
				panelApplySel();                 // ao vivo, enquanto arrasta
				if (!picker) panelCloseSel();
			}
		} else if (nodeMode) {
			Layer *L = &layer[active];
			Path  *p = (selPath >= 0 && selPath < L->paths) ? &L->path[selPath] : NULL;
			if (!p) {
				nodeMode = false; selMode = true;
			} else {
				if (kDown & KEY_B) {
					if (grabbed) grabbed = GRAB_NONE;
					else { nodeMode = false; selMode = true; nodeIdx = -1; bakeLayer(active); }
				}
				// L/R andam pela sequencia de nos: e o que dispensa mirar
				if ((kDown & KEY_L) && nodeIdx > 0)              { nodeIdx--; nodeCursorTo(p, nodeIdx); grabbed = GRAB_NONE; }
				if ((kDown & KEY_R) && nodeIdx < p->count - 1)   { nodeIdx++; nodeCursorTo(p, nodeIdx); grabbed = GRAB_NONE; }

				circlePosition cp;
				hidCircleRead(&cp);
				if (cp.dx > 20 || cp.dx < -20) curX += cp.dx * 0.015f / vz;
				if (cp.dy > 20 || cp.dy < -20) curY -= cp.dy * 0.015f / vz;
				if (kDown & KEY_DLEFT)  curX -= 1.0f / vz;
				if (kDown & KEY_DRIGHT) curX += 1.0f / vz;
				if (kDown & KEY_DUP)    curY -= 1.0f / vz;
				if (kDown & KEY_DDOWN)  curY += 1.0f / vz;
				if (kDown & KEY_TOUCH) {
					touchPosition t;
					hidTouchRead(&t);
					curX = vx + t.px / vz; curY = vy + t.py / vz;
				}
				if (curX < 0) curX = 0;
				if (curY < 0) curY = 0;
				if (curX > CANVAS_W - 1) curX = CANVAS_W - 1;
				if (curY > CANVAS_H - 1) curY = CANVAS_H - 1;

				// editar a forma: Y canto/suave, X apaga, Select insere, Start abre/fecha
				if (!grabbed && (kDown & (KEY_Y | KEY_X | KEY_SELECT | KEY_START))) {
					if (nodeIdx < 0) nodeIdx = 0;
					float t = 0.5f;
					int   s = pathNearest(p, curX, curY, &t);
					// parado sobre um no (o normal depois de L/R): insere no meio do segmento seguinte
					float ndx = curX - (float)p->n[nodeIdx].x / SUB, ndy = curY - (float)p->n[nodeIdx].y / SUB;
					if (ndx * ndx + ndy * ndy < 9.0f / (vz * vz)) {
						s = nodeIdx < pathSegs(p) ? nodeIdx : pathSegs(p) - 1;
						t = 0.5f;
					}
					bool can = (kDown & KEY_Y) ||
					           ((kDown & KEY_X) && p->count > 2) ||
					           ((kDown & KEY_SELECT) && s >= 0 && p->count < NODE_MAX) ||
					           ((kDown & KEY_START) && p->count > 2);
					if (can) {
						undoPushNodes(selPath);
						if (kDown & KEY_Y)      pathToggleSmooth(p, nodeIdx);
						else if (kDown & KEY_X) {
							pathDelete(p, nodeIdx);
							if (nodeIdx >= p->count) nodeIdx = p->count - 1;
							nodeCursorTo(p, nodeIdx);
						} else if (kDown & KEY_SELECT) {
							if (pathSplit(p, s, t)) { nodeIdx = s + 1; nodeCursorTo(p, nodeIdx); }
						} else p->closed = !p->closed;
						editDirty = true;
					}
				}

				hover = nodePick(p, curX, curY, nodeIdx, &hoverIdx);

				if (kDown & KEY_A) {
					if (grabbed) {
						grabbed = GRAB_NONE;
					} else if (hover) {
						undoPushNodes(selPath);   // copia antes de mexer
						grabbed = hover;
						nodeIdx = hoverIdx;
					}
				}
				if (grabbed) {
					nodeMoveTo(p, nodeIdx, grabbed, curX, curY);
					editDirty = true;
				}
			}
		} else if (selMode) {
			// Y/B sai. Start liga a transformacao (D-pad gira/escala, L/R
			// reordena); sem ela o D-pad empurra e L/R mudam a espessura.
			Layer *L = &layer[active];
			if (!drag && (kDown & (KEY_Y | KEY_B))) { selMode = false; selPath = -1; xform = false; }
			if (kDown & KEY_START) xform = !xform;

			float ox = curX, oy = curY;
			circlePosition cp;
			hidCircleRead(&cp);
			if (cp.dx > 20 || cp.dx < -20) curX += cp.dx * 0.025f / vz;
			if (cp.dy > 20 || cp.dy < -20) curY -= cp.dy * 0.025f / vz;
			touchPosition t = { 0, 0 };
			if (kHeld & KEY_TOUCH) hidTouchRead(&t);
			float tx = vx + t.px / vz, ty = vy + t.py / vz;
			if (kDown & KEY_TOUCH) { curX = tx; curY = ty; dragX = tx; dragY = ty; }
			if (curX < 0) curX = 0;
			if (curY < 0) curY = 0;
			if (curX > CANVAS_W - 1) curX = CANVAS_W - 1;
			if (curY > CANVAS_H - 1) curY = CANVAS_H - 1;

			// alcas da caixa: puxar redimensiona a partir do lado oposto
			if ((kDown & KEY_TOUCH) && selPath >= 0 && selPath < L->paths) {
				float b[4];
				pathBBox(&L->path[selPath], &b[0], &b[1], &b[2], &b[3]);
				float best = 81.0f / (vz * vz);             // 9 px de tela
				rz = -1; rzMoved = false;
				for (int i = 0; i < 8; i++) {
					float dx = tx - (b[0] + (b[2] - b[0]) * HX[i]), dy = ty - (b[1] + (b[3] - b[1]) * HY[i]);
					if (dx * dx + dy * dy < best) { best = dx * dx + dy * dy; rz = i; }
				}
				if (rz >= 0) {
					memcpy(rzBox, b, sizeof b);
					rzStart[0] = tx; rzStart[1] = ty;
				}
			}
			if (!(kHeld & KEY_TOUCH)) rz = -1;
			if (rz >= 0 && !(kDown & KEY_TOUCH) && selPath >= 0 && editBase) {
				Path *p = &L->path[selPath];
				float mx = tx - rzStart[0], my = ty - rzStart[1];
				if (!rzMoved && mx * mx + my * my >= 4.0f / (vz * vz)) {
					undoPushNodes(selPath);
					memcpy(rzOrig, p->n, sizeof(Node) * p->count);
					editBaseBuild();
					rzMoved = drag = true;
				}
				if (rzMoved) {
					float w = rzBox[2] - rzBox[0], h = rzBox[3] - rzBox[1];
					float ax = rzBox[0] + w * (1 - HX[rz]), ay = rzBox[1] + h * (1 - HY[rz]);
					float kx = (HX[rz] != .5f && w >= 1) ? (rzBox[0] + w * HX[rz] + mx - ax) / (rzBox[0] + w * HX[rz] - ax) : 1;
					float ky = (HY[rz] != .5f && h >= 1) ? (rzBox[1] + h * HY[rz] + my - ay) / (rzBox[1] + h * HY[rz] - ay) : 1;
					if (kHeld & KEY_R) {                        // mantem a proporcao
						float k = HX[rz] == .5f ? ky : HY[rz] == .5f ? kx : fabsf(kx) > fabsf(ky) ? kx : ky;
						kx = ky = k;
						rUsed = true;
					}
					if (fabsf(kx * w) < 2 && w >= 1) kx = 2 / w;   // nao colapsa
					if (fabsf(ky * h) < 2 && h >= 1) ky = 2 / h;
					memcpy(p->n, rzOrig, sizeof(Node) * p->count);
					pathScaleAbout(p, ax, ay, kx, ky);
					editDirty = true;
				}
			}

			// so escolhe de novo quando o cursor anda: um caminho girado ou
			// escalado continua selecionado
			if (!drag && rz < 0 && (curX != ox || curY != oy || (kDown & KEY_TOUCH) || selPath >= L->paths))
				selPath = pathPick(L->path, L->paths, curX, curY, 4.0f / vz);
			if (kDown & KEY_TOUCH) armed = selMode && selPath >= 0 && rz < 0;

			// arrastar move o caminho; o limiar evita que um toque o desloque
			if (armed && (kHeld & KEY_TOUCH) && !(kUp & KEY_TOUCH) && selPath >= 0 && editBase) {
				float dx = tx - dragX, dy = ty - dragY;
				if (!drag && dx * dx + dy * dy >= 9.0f / (vz * vz)) {
					undoPushNodes(selPath);
					editBaseBuild();
					drag = true;
				}
				if (drag && (dx || dy)) {
					pathTranslate(&L->path[selPath], dx, dy);
					curX = tx; curY = ty; dragX = tx; dragY = ty;
					editDirty = true;
				}
			}
			if (drag && !(kHeld & KEY_TOUCH)) { drag = false; editDirty = false; bakeLayer(active); }

			if (selMode && !drag && selPath >= 0 && selPath < L->paths) {
				Path *p = &L->path[selPath];
				int h = ((kDown & KEY_DRIGHT) ? 1 : 0) - ((kDown & KEY_DLEFT) ? 1 : 0);
				int v = ((kDown & KEY_DDOWN)  ? 1 : 0) - ((kDown & KEY_DUP)   ? 1 : 0);
				int s = ((kDown & KEY_R) ? 1 : 0) - ((kDown & KEY_L) ? 1 : 0);
				if (h || v) {
					undoPushNodes(selPath);
					if (xform) pathTransform(p, h * 0.0872665f, v < 0 ? 1.1f : v > 0 ? 1.0f / 1.1f : 1.0f);
					else     { pathTranslate(p, h, v); curX += h; curY += v; }
					bakeLayer(active);
				}
				if (s && !xform) {
					int w = p->width + s * 2;
					if (w >= 2 && w <= MAX_R * 2) { undoPushNodes(selPath); p->width = w; bakeLayer(active); }
				} else if (s > 0 && selPath + 1 < L->paths) {
					pathSwapUndoable(selPath); selPath++;
				} else if (s < 0 && selPath > 0) {
					pathSwapUndoable(selPath - 1); selPath--;
				}
				if ((kDown & KEY_SELECT) && xform && p->count > 2) {
					undoPushNodes(selPath);
					p->filled = !(p->closed && p->filled);
					if (p->filled) p->closed = true;
					bakeLayer(active);
				} else if ((kDown & KEY_SELECT) && !xform) {
					panelOpenSel(selPath);
					picker = true;
				}
				if (kDown & KEY_X) {
					pathDeleteUndoable(selPath);
					selPath = -1;
				} else if ((kDown & KEY_A) && editBase) {
					nodeMode = true; selMode = false; xform = false;
					nodeIdx = 0; grabbed = GRAB_NONE; hover = GRAB_NONE;
					nodeCursorTo(&L->path[selPath], 0);
					editBaseBuild();
				}
			}
		} else {
			if (kDown & KEY_DUP   && brushR < MAX_R) buildMask(++brushR);
			if (kDown & KEY_DDOWN && brushR > 1)     buildMask(--brushR);
			if (pen == 3 && !(kHeld & KEY_TOUCH)) pen = 0;
			if (healthy && pen == 0) {
				if (kDown & KEY_START)  { menuOpen = true; menuSel = 0; }
				if (kDown & KEY_SELECT) picker = true;
				if (kDown & KEY_B) { if (tool) shapeFilled = !shapeFilled; else eraser = !eraser; }
				if (kDown & KEY_DLEFT  && active > 0)           setActive(active - 1);
				if (kDown & KEY_DRIGHT && active < NLAYERS - 1) setActive(active + 1);
				if (kDown & KEY_X) dropper = !dropper;
				if (kDown & KEY_A) { tool = (tool + 1) % SH_N; eraser = dropper = false; }
				if ((kDown & KEY_Y) && layer[active].kind == LK_VECTOR) {
					selMode = true; selPath = -1; nodeIdx = -1;
					curX = CANVAS_W / 2; curY = CANVAS_H / 2;
				}
			}

			if (kUp & KEY_TOUCH) {
				stroking = false;
				if (pen == 4) shapeCommit();
				if (pen == 2 && layer[active].kind == LK_VECTOR) vectorCommit();
				pen = 0;                     // no release as coordenadas mentem
			} else if (healthy && !menuOpen && pen != 3 && (kHeld & KEY_TOUCH)) {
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
				} else if (tool) {
					float x = vx + t.px / vz, y = vy + t.py / vz;
					if (pen == 0) {
						pen = 1;                         // primeira amostra descartada
					} else {
						if (pen == 1) { sx0 = x; sy0 = y; pen = 4; }
						sx1 = x; sy1 = y;
						if (kHeld & KEY_R) { shapeLock(tool, sx0, sy0, &sx1, &sy1); rUsed = true; }
					}
				} else if (eraser && layer[active].kind == LK_VECTOR) {
					// borracha em vetor apaga o caminho inteiro sob a caneta;
					// como no pincel, a primeira amostra e descartada
					if (!(kDown & KEY_TOUCH)) {
						int hit = pathPick(layer[active].path, layer[active].paths,
						                   vx + t.px / vz, vy + t.py / vz, brushR / vz + 2);
						if (hit >= 0) pathDeleteUndoable(hit);
					}
				} else if (pen == 0) {              // primeira amostra: so posiciona
					px = vx + t.px / vz; py = vy + t.py / vz;
					pen = 1; residual = 0;
				} else {
					float nx = px + (vx + t.px / vz - px) * EMA;
					float ny = py + (vy + t.py / vz - py) * EMA;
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

		if ((nodeMode || drag) && editDirty) editLive();
		// time-lapse: um quadro por acao, so quando ela terminou
		if (tlPending && !atHome && pen != 2 && !drag && !grabbed && !(kHeld & KEY_TOUCH)) {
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
		C2D_TargetClear(top, UI_PAPER);
		C2D_SceneBegin(top);

		if (atHome) {
			homeDrawTop(textBuf);
			if (flashFrames > 0) C2D_DrawRectSolid(372, 4, 0.5f, 20, 8, UI_BAD);
		} else {
			C2D_DrawRectSolid(0, 0, 0.05f, 288, 216, UI_WHITE);
			for (int i = 0; i < NLAYERS; i++)
				C2D_DrawImageAt(layer[i].img, 0, 0, 0.1f + i * 0.05f, NULL, 0.9f, 0.9f);
			if (vz > 1) box(vx * 0.9f, vy * 0.9f, 288 / vz, 216 / vz, UI_ACCENT, 0.4f);
			if (selMode || nodeMode)
				C2D_DrawCircleSolid(curX * 0.9f, curY * 0.9f, 0.45f, 2.5f, UI_ACCENT);

			// coluna: camadas, pincel, referencia
			for (int i = 0; i < NLAYERS; i++) {
				float ty = 4.0f + (NLAYERS - 1 - i) * 40.0f;
				C2D_DrawRectSolid(310, ty - 2, 0.1f, 52, 40, i == active ? UI_ACCENT : UI_LINE);
				C2D_DrawRectSolid(312, ty, 0.2f, 48, 36, UI_WHITE);
				C2D_DrawImageAt(layer[i].img, 312, ty, 0.3f, NULL, 0.15f, 0.15f);
				if (layer[i].kind == LK_VECTOR) uiIcon(IC_NODES, 370, ty + 11, UI_INK, 0.3f);
			}
			float br = brushR;
			if (selMode && selPath >= 0 && selPath < layer[active].paths) br = layer[active].path[selPath].width / 2.0f;
			if (br > 16) br = 16;
			if (tool) uiIcon(IC_RECT + tool - 1, 321, 135, UI_INK, 0.3f);
			else if (eraser) uiIcon(IC_ERASER, 321, 135, UI_INK, 0.3f);
			else        C2D_DrawCircleSolid(328, 142, 0.3f, br, (c2d_of(brushRGB) & 0x00FFFFFF) | ((u32)opacity << 24));
			if (dropper) box(351, 130, 34, 24, UI_ACCENT, 0.35f);
			C2D_DrawRectSolid(356, 134, 0.3f, 24, 16, c2d_of(brushRGB));
			{
				// espessura do caminho selecionado, ou do pincel
				int w = brushR * 2;
				if (selMode && selPath >= 0 && selPath < layer[active].paths) w = layer[active].path[selPath].width;
				char s[4];
				snprintf(s, sizeof s, "%d", w);
				text(textBuf, s, 382, 133, 0.35f, UI_INK);
			}
			if (ref.ok) refDraw(&ref, 292.0f, 162.0f, 104.0f, 50.0f);

			// desfazer: um traco por passo, na base da previa
			for (int i = 0; i < undoCount; i++)
				C2D_DrawRectSolid(4 + i * 7, 209, 0.5f, 5, 4, i < undoPos ? UI_INK : UI_LINE);
			if (flashFrames > 0)
				C2D_DrawRectSolid(264, 4, 0.5f, 20, 8, flashOk ? UI_OK : UI_BAD);
			// largura x altura enquanto cria ou redimensiona
			{
				float b[4];
				bool  show = pen == 4;
				if (show) { b[0] = sx0; b[1] = sy0; b[2] = sx1; b[3] = sy1; }
				else if (rz >= 0 && selMode && selPath >= 0 && selPath < layer[active].paths) {
					pathBBox(&layer[active].path[selPath], &b[0], &b[1], &b[2], &b[3]);
					show = true;
				}
				if (show) {
					char s[24];
					snprintf(s, sizeof s, "%d x %d", (int)lrintf(fabsf(b[2] - b[0])), (int)lrintf(fabsf(b[3] - b[1])));
					C2D_DrawRectSolid(4, 4, 0.55f, 74, 18, UI_INK);
					text(textBuf, s, 10, 5, 0.58f, UI_PAPER);
				}
			}
			// ampliado: o fator e como mover a vista
			if (vz > 1 && !menuOpen && !picker) {
				char s[12];
				snprintf(s, sizeof s, "%dx  L +", (int)vz);
				C2D_DrawRectSolid(4, 192, 0.55f, 76, 18, UI_INK);
				text(textBuf, s, 9, 193, 0.58f, UI_PAPER);
				uiIcon(IC_PAN, 61, 194, UI_PAPER, 0.58f);
			}
			drawHints(textBuf, menuOpen, picker);
		}
		if (flashFrames > 0) flashFrames--;

		// ---- tela de baixo: o canvas na vista ampliada
		// Redesenhar as curvas ampliadas custa caro. Sem entrada e sem a vista
		// ou o cursor andarem, o quadro anterior continua na tela.
		bool moved = vx != seen[0] || vy != seen[1] || curX != seen[2] || curY != seen[3];
		seen[0] = vx; seen[1] = vy; seen[2] = curX; seen[3] = curY;
		if (atHome || vz <= 1 || moved || (hidKeysHeld() | hidKeysUp())) still = 0;
		else if (still < 100) still++;
		if (still < 4) {
		C2D_TargetClear(bot, atHome ? UI_PAPER : UI_WHITE);
		C2D_SceneBegin(bot);
		if (atHome) {
			if (!playFile) homeDrawBottom(textBuf);
		} else {
			for (int i = 0; i < NLAYERS; i++) {
				float z = 0.1f + i * 0.1f;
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
			if ((selMode || nodeMode) && !picker && !menuOpen) {
				const Layer *L = &layer[active];
				clipX0 = vx; clipY0 = vy;
				clipX1 = vx + CANVAS_W / vz; clipY1 = vy + CANVAS_H / vz;
				if (nodeMode && selPath >= 0 && selPath < L->paths)
					drawPathOverlay(&L->path[selPath], 0.0f, 0.0f, vx, vy, vz, vz, false);
				else if (selMode && selPath >= 0 && selPath < L->paths) {
					float b[4];
					pathBBox(&L->path[selPath], &b[0], &b[1], &b[2], &b[3]);
					float x0 = (b[0] - vx) * vz, y0 = (b[1] - vy) * vz;
					float w = (b[2] - b[0]) * vz, h = (b[3] - b[1]) * vz;
					box(x0, y0, w, h, UI_ACCENT, 0.9f);
					for (int i = 0; i < 8; i++) {
						float hx = x0 + w * HX[i], hy = y0 + h * HY[i];
						C2D_DrawRectSolid(hx - 4, hy - 4, 0.91f, 8, 8, UI_ACCENT);
						C2D_DrawRectSolid(hx - 2.5f, hy - 2.5f, 0.92f, 5, 5, UI_WHITE);
					}
				}
				float sx = (curX - vx) * vz, sy = (curY - vy) * vz;
				u32 cc = grabbed ? UI_ACCENT : UI_BAD;
				C2D_DrawLine(sx - 7, sy, cc, sx + 7, sy, cc, 1.0f, 0.95f);
				C2D_DrawLine(sx, sy - 7, cc, sx, sy + 7, cc, 1.0f, 0.95f);
			}
			if (picker) {
				pickerDraw(colH, colS, colV, opacity, brushR);
				char w[4];
				snprintf(w, sizeof w, "%d", brushR * 2);
				text(textBuf, w, NUM_X + (brushR < 5 ? 20 : 14), WI_Y + 2, 0.7f, UI_INK);
			}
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
