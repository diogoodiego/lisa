// O que a GPU mostra. Qualquer que seja o numero de camadas, sao tres
// texturas: o que esta abaixo da ativa (junto na CPU), a parte viva (enviada a
// cada quadro) e o que esta acima. A parte viva e a camada ativa; com mascara
// ou recorte ela e composta na CPU, junto das que a ativa recorta. Havendo um
// modo fora do normal, a GPU nao faz a conta: a parte viva passa a ser o
// desenho inteiro sobre o papel, recomposto no retangulo que mudou.
//
// Com zoom, as camadas vetoriais continuam desenhadas das curvas e os trechos
// raster entre elas ganham textura propria.
//
// As miniaturas da tela de cima vem de um atlas: uma celula por camada e
// outra por mascara.
//
// Incluido por main.c depois de drawPathVector() e translucent().

#pragma once

#define VT_MAX     13
#define VT_FLOAT   12        // o que flutua numa transformacao
#define VT_ACTIVE  0
#define VT_BELOW   1
#define VT_ABOVE   2
#define THUMB_W    64
#define THUMB_H    48
#define ATLAS_W    512
#define ATLAS_H    256
#define ATLAS_COLS (ATLAS_W / THUMB_W)

enum { VI_TEX, VI_LIVE, VI_CURVES };
typedef struct { u8 kind, at; } ViewItem;      // at: textura ou camada

static C3D_Tex   vtTex[VT_MAX];
static C2D_Image vtImg[VT_MAX];
static bool      vtReady[VT_MAX];
static Tex3DS_SubTexture sub;                  // o canvas dentro da textura
static int  texW, texH, vtW, vtH;
static u32 *stage;                             // area linear de onde o envio le
static u32 *compBuf;                           // composicao na CPU
static u32 *liveBuf;                           // a parte viva, quando composta
static bool slow, composed;                    // modo nao normal; viva composta
static int  liveTop;                           // uma depois da ultima camada viva

static ViewItem view[3], zoomView[2 * LAYER_MAX + 1];
static int  viewN, zoomN;
static bool viewDirty = true, zoomDirty = true;

static u32      *thumbPx;
static C3D_Tex   thumbTex;
static Tex3DS_SubTexture thumbSub[2 * LAYER_MAX];   // camadas, depois mascaras

static void vistaInvalidate(void) { viewDirty = true; }

// A tela que esta sendo desenhada, e o que vai logo acima da parte viva (a
// previa de uma transformacao).
static C3D_RenderTarget *vistaScene;
static float vistaSceneW;
static void (*vistaFloat)(float x, float y, float s, float z);

static int potOf(int v)
{
	int p = 64;
	while (p < v) p *= 2;
	return p;
}

static void vistaFini(void)
{
	for (int i = 0; i < VT_MAX; i++)
		if (vtReady[i]) { C3D_TexDelete(&vtTex[i]); vtReady[i] = false; }
	if (stage) linearFree(stage);
	free(compBuf);
	free(liveBuf);
	stage = NULL; compBuf = liveBuf = NULL;
	vtW = vtH = 0;
}

// Prepara os buffers para um canvas w x h. So refaz quando o tamanho muda.
static bool vistaSetup(int w, int h)
{
	if (!thumbPx) {
		thumbPx = (u32 *)linearAlloc(ATLAS_W * ATLAS_H * 4);
		if (!thumbPx || !C3D_TexInit(&thumbTex, ATLAS_W, ATLAS_H, GPU_RGBA8)) return false;
		memset(thumbPx, 0, ATLAS_W * ATLAS_H * 4);
		C3D_TexSetFilter(&thumbTex, GPU_LINEAR, GPU_LINEAR);
	}
	if (w == vtW && h == vtH) return true;

	vistaFini();
	texW = potOf(w); texH = potOf(h);
	stage = (u32 *)linearAlloc((size_t)texW * texH * 4);
	compBuf = (u32 *)malloc((size_t)w * h * 4);
	liveBuf = (u32 *)malloc((size_t)w * h * 4);
	if (!stage || !compBuf || !liveBuf) { vistaFini(); return false; }
	memset(stage, 0, (size_t)texW * texH * 4);
	GSPGPU_FlushDataCache(stage, (size_t)texW * texH * 4);
	sub.width  = w;
	sub.height = h;
	sub.left   = 0.0f;
	sub.top    = 1.0f;
	sub.right  = (float)w / texW;
	sub.bottom = 1.0f - (float)h / texH;
	vtW = w; vtH = h;
	viewDirty = true;
	return true;
}

// Pixels do canvas (sem folga entre linhas) para uma textura. O transfer e
// sincrono, entao a mesma area serve a todas.
static void vistaUpload(C3D_Tex *tex, const u32 *src)
{
	for (int y = 0; y < vtH; y++)
		memcpy(stage + (size_t)y * texW, src + (size_t)y * vtW, (size_t)vtW * 4);
	GSPGPU_FlushDataCache(stage, (size_t)texW * vtH * 4);
	C3D_SyncDisplayTransfer(stage, GX_BUFFER_DIM(texW, texH),
	                        (u32 *)tex->data, GX_BUFFER_DIM(texW, texH), TRANSFER_FLAGS);
}

static bool vtGet(int t)
{
	if (vtReady[t]) return true;
	if (!C3D_TexInit(&vtTex[t], texW, texH, GPU_RGBA8)) return false;
	C3D_TexSetFilter(&vtTex[t], GPU_NEAREST, GPU_LINEAR);    // a previa reduz
	vtImg[t].tex    = &vtTex[t];
	vtImg[t].subtex = &sub;
	return vtReady[t] = true;
}

// As camadas [from, to) juntas na textura t.
static bool vtRun(int t, int from, int to)
{
	if (!vtGet(t)) return false;
	int seen = 0, last = from;
	for (int i = from; i < to; i++)
		if (layerSeen(i)) { seen++; last = i; }
	if (seen == 1 && layer[last].opacity == 255 && !layer[last].mask && clipBase(last) < 0) {
		vistaUpload(&vtTex[t], layer[last].px);      // nada a juntar
	} else {
		composeRun(compBuf, from, to);
		vistaUpload(&vtTex[t], compBuf);
	}
	return true;
}

static void viewBuild(void)
{
	viewN = 0;
	slow = anyBlend();
	if (slow) {
		// o que esta embaixo da ativa fica pronto, ja sobre o papel
		composeRect(compBuf, NULL, true, 0, active, 0, 0, CANVAS_W, CANVAS_H);
		composed = true;
		liveTop = doc.n;
		view[viewN++] = (ViewItem){ VI_LIVE, VT_ACTIVE };
	} else {
		liveTop = clipTop(active);
		composed = layer[active].mask || clipBase(active) >= 0 || liveTop > active + 1;
		if (runSeen(0, active) && vtRun(VT_BELOW, 0, active))
			view[viewN++] = (ViewItem){ VI_TEX, VT_BELOW };
		view[viewN++] = (ViewItem){ VI_LIVE, VT_ACTIVE };
		if (runSeen(liveTop, doc.n) && vtRun(VT_ABOVE, liveTop, doc.n))
			view[viewN++] = (ViewItem){ VI_TEX, VT_ABOVE };
	}
	docDirtyAll();
}

// Camada que, ampliada, pode ser redesenhada das curvas.
static bool curvesLayer(int i)
{
	return layer[i].kind == LK_VECTOR && layerSeen(i) && layer[i].opacity == 255 &&
	       !layer[i].mask && !layer[i].blend && clipBase(i) < 0 && !translucent(i) &&
	       !layerTextured(&layer[i]) &&
	       !(layer[i].paths > 80 && layerStyled(&layer[i]));      // muito texto: o bitmap
}

// A vista ampliada. Fica vazia quando a comum ja serve (nenhuma camada de
// curvas alem da ativa) ou quando faltam texturas.
static void zoomBuild(void)
{
	zoomN = 0;
	if (slow) return;
	bool any = false;
	for (int i = 0; i < doc.n; i++) any = any || (i != active && curvesLayer(i));
	if (!any) return;

	int next = VT_ABOVE + 1, start = 0;
	for (int i = 0; i <= doc.n; i++) {
		if (i > active && i < liveTop) { start = i + 1; continue; }   // ja na parte viva
		bool curves = i < doc.n && i != active && curvesLayer(i);
		if (i < doc.n && i != active && !curves) continue;
		if (runSeen(start, i)) {
			if (next >= VT_FLOAT || !vtRun(next, start, i)) { zoomN = 0; return; }
			zoomView[zoomN++] = (ViewItem){ VI_TEX, next++ };
		}
		start = i + 1;
		if (i == active)  zoomView[zoomN++] = (ViewItem){ VI_LIVE, VT_ACTIVE };
		else if (curves)  zoomView[zoomN++] = (ViewItem){ VI_CURVES, i };
	}
}

// A celula `at` do atlas, zerada, e o tamanho da miniatura dentro dela.
static u32 *thumbCell(int at, int *tw, int *th)
{
	int cx = at % ATLAS_COLS * THUMB_W, cy = at / ATLAS_COLS * THUMB_H;
	*tw = THUMB_W;
	*th = CANVAS_H * THUMB_W / CANVAS_W;
	if (*th > THUMB_H) { *th = THUMB_H; *tw = CANVAS_W * THUMB_H / CANVAS_H; }
	u32 *cell = thumbPx + (size_t)cy * ATLAS_W + cx;
	for (int y = 0; y < THUMB_H; y++) memset(cell + (size_t)y * ATLAS_W, 0, THUMB_W * 4);
	thumbSub[at] = (Tex3DS_SubTexture){ THUMB_W, THUMB_H,
		(float)cx / ATLAS_W, 1.0f - (float)cy / ATLAS_H,
		(float)(cx + THUMB_W) / ATLAS_W, 1.0f - (float)(cy + THUMB_H) / ATLAS_H };
	return cell;
}

static void thumbRefresh(void)
{
	bool any = false;
	for (int i = 0; i < doc.n; i++) {
		if (!layer[i].thumbDirty) continue;
		int tw, th;
		u32 *cell = thumbCell(i, &tw, &th);
		thumbMake(cell, ATLAS_W, tw, th, layer[i].px, CANVAS_W, CANVAS_H);
		if (layer[i].mask) {
			cell = thumbCell(LAYER_MAX + i, &tw, &th);
			thumbMask(cell, ATLAS_W, tw, th, layer[i].mask, CANVAS_W, CANVAS_H);
		}
		layer[i].thumbDirty = false;
		any = true;
	}
	if (!any) return;
	GSPGPU_FlushDataCache(thumbPx, ATLAS_W * ATLAS_H * 4);
	C3D_SyncDisplayTransfer(thumbPx, GX_BUFFER_DIM(ATLAS_W, ATLAS_H),
	                        (u32 *)thumbTex.data, GX_BUFFER_DIM(ATLAS_W, ATLAS_H), TRANSFER_FLAGS);
}

// Antes de cada quadro, fora do C3D_FrameBegin.
static void vistaSync(bool zoomed, bool thumbs)
{
	if (!vistaSetup(CANVAS_W, CANVAS_H)) return;
	if (viewDirty) { viewBuild(); viewDirty = false; zoomDirty = true; }
	if (zoomed && zoomDirty) { zoomBuild(); zoomDirty = false; }
	if (vtGet(VT_ACTIVE)) {
		if (!composed) {
			if (layerSeen(active)) vistaUpload(&vtTex[VT_ACTIVE], layer[active].px);
		} else if (dirtyX1 > dirtyX0) {
			composeRect(liveBuf, slow ? compBuf : NULL, false, active, liveTop,
			            dirtyX0, dirtyY0, dirtyX1, dirtyY1);
			vistaUpload(&vtTex[VT_ACTIVE], liveBuf);
		}
	}
	docClean();
	if (thumbs) thumbRefresh();
}

static void vistaImage(const ViewItem *it, float x, float y, float z, float s)
{
	if (!vtReady[it->at]) return;
	bool plain = it->kind == VI_LIVE && !composed;     // a camada crua
	if (plain && !layerSeen(active)) return;
	C2D_ImageTint tint;
	bool faded = plain && layer[active].opacity != 255;
	if (faded) C2D_AlphaImageTint(&tint, layer[active].opacity / 255.0f);
	C2D_DrawImageAt(vtImg[it->at], x, y, z, faded ? &tint : NULL, s, s);
}

// O desenho inteiro em bitmap: previas da tela de cima.
static void vistaDraw(float x, float y, float z, float s)
{
	for (int k = 0; k < viewN; k++) {
		vistaImage(&view[k], x, y, z + k * 0.01f, s);
		if (view[k].kind == VI_LIVE && vistaFloat) vistaFloat(x, y, s, z + k * 0.01f + 0.005f);
	}
}

// A tela de baixo, na vista (vx, vy, vz). Durante o traco a ativa e sempre o
// bitmap, que e onde o traco cru esta.
static void vistaDrawCanvas(bool stroke)
{
	bool zoomed = vz > 1;
	const ViewItem *it = zoomed && zoomN ? zoomView : view;
	int n = zoomed && zoomN ? zoomN : viewN;
	for (int k = 0; k < n; k++) {
		float z = 0.1f + k * 0.01f;
		bool curves = it[k].kind == VI_CURVES ||
		              (it[k].kind == VI_LIVE && zoomed && !stroke && !composed && curvesLayer(active));
		if (!curves) {
			vistaImage(&it[k], -vx * vz, -vy * vz, z, vz);
			if (it[k].kind == VI_LIVE && vistaFloat) vistaFloat(-vx * vz, -vy * vz, vz, z + 0.005f);
			continue;
		}
		const Layer *L = &layer[it[k].kind == VI_CURVES ? it[k].at : active];
		for (int i = 0, len; i < L->paths; i += len) {
			len = runLen(L->path, L->paths, i);
			drawRunVector(&L->path[i], len, 0, 0, vx, vy, SCR_W / vz, SCR_H / vz, vz, z);
		}
	}
}

// Miniatura da camada `at` (ou da mascara, LAYER_MAX + camada), THUMB_W x
// THUMB_H vezes s.
static void thumbDraw(int at, float x, float y, float z, float s)
{
	if (!thumbSub[at].width) return;
	C2D_Image img = { &thumbTex, &thumbSub[at] };
	C2D_DrawImageAt(img, x, y, z, NULL, s, s);
}
