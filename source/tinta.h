// Quem pinta: a mascara de cada estampa, o traco (espacamento, giro, grao,
// dinamica, afinamento, borrar, borda molhada), a estabilizacao da caneta e o
// assar de um caminho, que usa o mesmo laco. Sem GPU nem entrada, para ser
// testado no PC.
//
// O pincel simples desenha pixel a pixel como antes de haver outros: os
// desenhos vetoriais antigos sao reassados e nao podem mudar.

#pragma once
#include <math.h>

#include "doc.h"
#include "compor.h"
#include "cor.h"
#include "pinceis.h"
#include "guias.h"

#ifndef RGBA8
#define RGBA8(r, g, b, a) \
	(((u32)(r) << 24) | ((u32)(g) << 16) | ((u32)(b) << 8) | (u32)(a))
#endif

#define MAX_R    32                  // maior raio do pincel
#define TIP_R    46                  // meia largura de uma estampa girada
#define MASK_DIM (2 * TIP_R + 1)
#define ROT_N    16                  // giros guardados prontos

static int  brushR = 6;
static u32  brushRGB;
static int  opacity = 255;
static bool eraser;
static bool stroking;                // compondo sobre strokeBase
static u8  *paintMask;               // o traco vai para esta mascara
static bool keepAlpha;               // alfa bloqueado: so a cor muda
static const u8 *paintSel;           // a selecao que pesa a tinta, ou nula

// O motor guarda uma copia: quem escolhe pode passar um pincel temporario.
static Brush           brushNow = BRUSH_PLAIN_INIT;
static const Brush    *const paintBrush = &brushNow;
static const BrushTex *curTip, *curGrain;

static u8    maskBuf[ROT_N][MASK_DIM * MASK_DIM];
static float maskRad[ROT_N];         // raio montado em cada um; 0 = nenhum
static u8    maskHalf[ROT_N];
static float maskDeg[ROT_N];
static int   maskSlot, stampR;       // a mascara da vez e a meia largura dela

static u32 stampRGB;                 // cor e forca da estampa da vez
static int stampA;

// Assar uma janela ampliada do canvas (a vista com zoom): o traco e calculado em
// pixels do canvas, como sempre, e so o que cai na tela sai na resolucao dela.
// O pixel (x, y) da janela e o ponto (zoomX + x / zoomS, zoomY + y / zoomS).
static bool  zoomOn;
static float zoomX, zoomY, zoomS = 1;
static u32  *zoomOut;                // onde pintar, no lugar da camada

// A simetria do que se esta pintando: cada estampa sai tambem em paintSym[k].
// Assar a camada vetorial acontece com ela desligada (as copias sao caminhos).
static Aff paintSym[SYM_MAX];
static int paintSymN = 1;
static int symCopy;                  // a copia da vez

static float carrySym[SYM_MAX][4];   // o que cada copia de borrar leva
static bool  carrySymOn[SYM_MAX];

static float residual;               // sobra de espacamento entre segmentos
static float strokeDist, strokeTotal = -1;   // percorrido; total, se sabido
static float dirX = 1, dirY;
static u32   strokeRng = 1;
static float carry[4];               // o que o pincel de borrar leva (premult.)
static bool  carryOn, smudging;
static int   boxX0, boxY0, boxX1, boxY1;     // onde o traco passou

// ----------------------------------------------------------------- mascara

static inline u8 maskLevel(float d, float inner)
{
	float a = d <= inner ? 1.0f : d >= 1.0f ? 0.0f : 1.0f - (d - inner) / (1.0f - inner);
	return (u8)(a * 255.0f + 0.5f);
}

static u8 tipSample(const BrushTex *t, float u, float v)
{
	float x = (u + 1) * 0.5f * (t->w - 1), y = (v + 1) * 0.5f * (t->h - 1);
	int   x0 = (int)x, y0 = (int)y, x1 = x0 + 1 < t->w ? x0 + 1 : x0, y1 = y0 + 1 < t->h ? y0 + 1 : y0;
	float fx = x - x0, fy = y - y0;
	float top = t->px[y0 * t->w + x0] * (1 - fx) + t->px[y0 * t->w + x1] * fx;
	float bot = t->px[y1 * t->w + x0] * (1 - fx) + t->px[y1 * t->w + x1] * fx;
	return (u8)(top * (1 - fy) + bot * fy + 0.5f);
}

static int maskShape(void)
{
	return paintBrush->shape == BS_TIP && !curTip ? BS_ROUND : paintBrush->shape;
}

static void maskBuild(u8 *mask, int c, float r, float ang)
{
	int   dim = 2 * c + 1, shape = maskShape();
	float hard = paintBrush->hardness / 100.0f;

	if (shape == BS_ROUND) {
		float inner = r * hard;       // miolo cheio, borda suave no resto
		if (paintBrush->hardness > 65 && inner > r - 0.8f) inner = fmaxf(r * 0.65f, r - 0.8f);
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
		return;
	}

	float co = cosf(ang), si = sinf(ang);
	float inner = fminf(hard, fmaxf(0, 1 - 0.8f / r));
	for (int y = 0; y < dim; y++) {
		for (int x = 0; x < dim; x++) {
			float dx = (float)x - c, dy = (float)y - c;
			float u = (dx * co + dy * si) / r, v = (dy * co - dx * si) / r;
			u8 a;
			if (shape == BS_SQUARE)    a = maskLevel(fmaxf(fabsf(u), fabsf(v)), inner);
			else if (shape == BS_FLAT) a = maskLevel(sqrtf(u * u + v * v / 0.09f), inner);
			else a = fabsf(u) > 1 || fabsf(v) > 1 ? 0 : tipSample(curTip, u, v);
			mask[y * MASK_DIM + x] = a;
		}
	}
}

// Deixa pronta a mascara de raio `r` no angulo pedido (em graus).
static void maskSelect(float r, float deg)
{
	int slot = 0;
	bool round = maskShape() == BS_ROUND;
	if (!round && paintBrush->rot != BR_FIXED) {
		slot = (int)lrintf(deg * ROT_N / 360.0f) % ROT_N;
		if (slot < 0) slot += ROT_N;
		deg = slot * 360.0f / ROT_N;
	} else if (!round && symCopy) {
		slot = symCopy % ROT_N;          // a ponta fixa, espelhada ou girada
	} else {
		deg = paintBrush->angle;
	}
	if (maskRad[slot] != r || maskDeg[slot] != deg) {
		maskDeg[slot] = deg;
		int c = (int)ceilf(round ? r : r * 1.4143f);
		if (c > TIP_R) c = TIP_R;
		maskBuild(maskBuf[slot], c, r, deg * 0.01745329f);
		maskRad[slot] = r;
		maskHalf[slot] = c;
	}
	maskSlot = slot;
	stampR = maskHalf[slot];
}

// Raio fracionario para o traco que afina e engrossa sem degraus.
static void buildMaskF(float r) { maskSelect(r, paintBrush->angle); }
static void buildMask(int r)    { buildMaskF(r); }

// Passa a pintar com `b`. Chamar tambem quando os campos dele mudarem.
static void brushUse(const Brush *b)
{
	if (b != paintBrush) brushNow = *b;
	curTip   = b->shape == BS_TIP ? brushTex(b->tip) : NULL;
	curGrain = brushTex(b->grain);
	memset(maskRad, 0, sizeof maskRad);
}

// ------------------------------------------------------------------- pixel

// Pinta (ou apaga) um pixel com alpha "reto": a cor nao escurece sobre
// transparente.
static inline u32 paintPixel(u32 d, u32 a)
{
	u32 ia = 255 - a, da = d & 0xFF;
	if (keepAlpha) {
		if (eraser || !da) return d;
		return RGBA8((((stampRGB >> 16) & 0xFF) * a + (d >> 24) * ia) / 255,
		             (((stampRGB >>  8) & 0xFF) * a + ((d >> 16) & 0xFF) * ia) / 255,
		             ((stampRGB & 0xFF) * a + ((d >> 8) & 0xFF) * ia) / 255, da);
	}
	if (eraser) return (d & ~0xFFu) | (da * ia / 255);
	if (a == 255) return (stampRGB << 8) | 0xFF;      // sem as divisoes de baixo
	u32 keep = da * ia / 255, out = a + keep;
	if (!out) return d;
	u8 sr = stampRGB >> 16, sg = stampRGB >> 8, sb = stampRGB;
	return RGBA8((sr * a + (d >> 24) * keep) / out,
	             (sg * a + ((d >> 16) & 0xFF) * keep) / out,
	             (sb * a + ((d >> 8) & 0xFF) * keep) / out, out);
}

// A selecao que pesa a tinta; nula no que e vetor, que nao se recorta.
static const u8 *selFor(int li, bool onMask)
{
	return areaOn && (onMask || layer[li].kind == LK_RASTER) ? areaMask : NULL;
}

// O quanto o grao do papel deixa passar em (x, y).
static u32 grainZoomed(int x, int y)
{
	int   w = curGrain->w, h = curGrain->h;
	float u = zoomX + (x + 0.5f) / zoomS - 0.5f + w, v = zoomY + (y + 0.5f) / zoomS - 0.5f + h;
	int   u0 = (int)u, v0 = (int)v;
	float fu = u - u0, fv = v - v0;
	const u8 *top = curGrain->px + (v0 % h) * w, *bot = curGrain->px + ((v0 + 1) % h) * w;
	float a = top[u0 % w] * (1 - fu) + top[(u0 + 1) % w] * fu;
	float b = bot[u0 % w] * (1 - fu) + bot[(u0 + 1) % w] * fu;
	return (u32)(a * (1 - fv) + b * fv + 0.5f);
}

static inline u32 grainAt(int x, int y)
{
	u32 g = zoomOn ? grainZoomed(x, y)
	               : curGrain->px[(y % curGrain->h) * curGrain->w + x % curGrain->w];
	return 255 - paintBrush->grainDepth * (255 - g) / 100;
}

static inline void plot(int x, int y, u32 a)
{
	size_t i = (size_t)y * CANVAS_W + x;
	if (stroking) {
		if (paintBrush->buildUp) {          // soma, ate a opacidade do traco
			u32 c = strokeCov[i];
			if (c >= (u32)opacity) return;
			c += (a * (255 - c) + 254) / 255;
			a = c > (u32)opacity ? (u32)opacity : c;
		} else if (a <= strokeCov[i]) {
			return;
		}
		strokeCov[i] = a;
	}
	if (curGrain) a = a * grainAt(x, y) / 255;
	if (paintSel) a = a * paintSel[i] / 255;
	if (!a) return;
	if (paintMask) {                       // o pincel esconde, a borracha mostra
		u32 under = stroking ? ((const u8 *)strokeBase)[i] : paintMask[i];
		paintMask[i] = ((eraser ? 255 : 0) * a + under * (255 - a)) / 255;
		return;
	}
	canvas[i] = paintPixel(stroking ? strokeBase[i] : canvas[i], a);
}

static void strokeBegin(void)
{
	size_t n = (size_t)CANVAS_W * CANVAS_H;
	if (paintMask) memcpy(strokeBase, paintMask, n);
	else           memcpy(strokeBase, canvas, n * 4);
	memset(strokeCov, 0, n);
	stroking = true;
}

// ----------------------------------------------------------------- estampa

// A parte da mascara da vez que cai no canvas, centrada em (cx, cy). Marca o
// que vai mudar. false se cair fora.
static bool stampClip(int cx, int cy, int *x0, int *y0, int *sx, int *sy, int *ex, int *ey)
{
	int r = stampR, dim = 2 * r + 1;
	*x0 = cx - r; *y0 = cy - r;
	*sx = *x0 < 0 ? -*x0 : 0;
	*sy = *y0 < 0 ? -*y0 : 0;
	*ex = (*x0 + dim > CANVAS_W) ? CANVAS_W - *x0 : dim;
	*ey = (*y0 + dim > CANVAS_H) ? CANVAS_H - *y0 : dim;
	if (*sx >= *ex || *sy >= *ey) return false;
	int a = *x0 + *sx, b = *y0 + *sy, c = *x0 + *ex, d = *y0 + *ey;
	docDirty(a, b, c, d);
	if (boxX1 <= boxX0) { boxX0 = a; boxY0 = b; boxX1 = c; boxY1 = d; }
	if (a < boxX0) boxX0 = a;
	if (b < boxY0) boxY0 = b;
	if (c > boxX1) boxX1 = c;
	if (d > boxY1) boxY1 = d;
	return true;
}

static void stampBlit(int cx, int cy)
{
	int x0, y0, sx, sy, ex, ey;
	if (!stampClip(cx, cy, &x0, &y0, &sx, &sy, &ex, &ey)) return;
	const u8 *mask = maskBuf[maskSlot];
	for (int y = sy; y < ey; y++) {
		const u8 *mrow = mask + y * MASK_DIM;
		for (int x = sx; x < ex; x++) {
			u32 a = mrow[x] * stampA / 255;
			if (a) plot(x0 + x, y0 + y, a);
		}
	}
}

// Uma estampa com a mascara montada, na cor e na opacidade de agora.
static void stamp(int cx, int cy)
{
	stampRGB = brushRGB;
	stampA = opacity;
	stampBlit(cx, cy);
}

// Borrar: a estampa deposita o que o pincel vinha carregando e, em seguida,
// mistura na carga o que havia ali antes.
static void smudgeStamp(int cx, int cy)
{
	int x0, y0, sx, sy, ex, ey;
	if (!stampClip(cx, cy, &x0, &y0, &sx, &sy, &ex, &ey)) return;
	const u8 *mask = maskBuf[maskSlot];
	const Brush *b = paintBrush;

	float sum = 0, s[4] = { 0, 0, 0, 0 };
	int   step = 1 + stampR / 8;                  // algumas centenas de amostras
	for (int y = sy; y < ey; y += step)
		for (int x = sx; x < ex; x += step) {
			float w = mask[y * MASK_DIM + x];
			if (!w) continue;
			size_t i = (size_t)(y0 + y) * CANVAS_W + x0 + x;
			u32 px = b->sampleAll ? composeClear(i) : canvas[i];
			float a = px & 0xFF, k = w * a / 255;
			sum += w;
			s[0] += k * (px >> 24);
			s[1] += k * ((px >> 16) & 0xFF);
			s[2] += k * ((px >> 8) & 0xFF);
			s[3] += w * a;
		}
	if (!sum) return;
	for (int c = 0; c < 4; c++) s[c] /= sum;

	float paint[4] = { (brushRGB >> 16) & 0xFF, (brushRGB >> 8) & 0xFF, brushRGB & 0xFF, 255 };
	if (!carryOn) {
		carryOn = true;
		memcpy(carry, b->ink ? paint : s, sizeof carry);
		if (!b->ink) return;                     // so pegou a cor
	}

	for (int y = sy; y < ey; y++) {
		for (int x = sx; x < ex; x++) {
			u32 w = mask[y * MASK_DIM + x] * stampA / 255;
			if (!w) continue;
			int px = x0 + x, py = y0 + y;
			size_t i = (size_t)py * CANVAS_W + px;
			if (curGrain) w = w * grainAt(px, py) / 255;
			if (paintSel) w = w * paintSel[i] / 255;
			if (!w) continue;
			float t = w / 255.0f;
			u32 d = canvas[i];
			float da = d & 0xFF, c[3] = { d >> 24, (d >> 16) & 0xFF, (d >> 8) & 0xFF };
			if (keepAlpha) {
				if (!da || carry[3] < 1) continue;
				t *= carry[3] / 255;
				for (int k = 0; k < 3; k++) c[k] += (carry[k] * 255 / carry[3] - c[k]) * t;
			} else {
				float oa = da + (carry[3] - da) * t;
				for (int k = 0; k < 3; k++) {
					float dp = c[k] * da / 255;
					float op = dp + (carry[k] - dp) * t;
					c[k] = oa > 0.5f ? fminf(op * 255 / oa, 255) : 0;
				}
				da = oa;
			}
			canvas[i] = RGBA8((u32)(c[0] + 0.5f), (u32)(c[1] + 0.5f), (u32)(c[2] + 0.5f), (u32)(da + 0.5f));
		}
	}

	// com cor propria, o vazio nao apaga a carga; sem ela, o vazio se arrasta
	float pick = (1 - b->mix * 0.0095f) * (b->ink ? s[3] / 255 : 1);
	for (int c = 0; c < 4; c++) carry[c] += (s[c] - carry[c]) * pick;
	if (b->ink)
		for (int c = 0; c < 4; c++) carry[c] += (paint[c] - carry[c]) * b->ink * 0.0025f;
}

// --------------------------------------------------------------- dinamica

static float rnd01(void)
{
	strokeRng ^= strokeRng << 13; strokeRng ^= strokeRng >> 17; strokeRng ^= strokeRng << 5;
	return (strokeRng >> 8) / 16777216.0f;
}

// Quanto a velocidade (0 a 1) muda o raio e a forca.
static float speedSizeFactor(const Brush *b, float k)
{
	float f = 1 + b->speedSize / 100.0f * k;
	return f < 0.2f ? 0.2f : f;
}

static float speedOpacityFactor(const Brush *b, float k)
{
	float s = b->speedOpacity / 100.0f;
	float f = s > 0 ? 1 - s * (1 - k) : 1 + s * k;
	return f < 0.1f ? 0.1f : f;
}

// raio em quartos de pixel: suave o bastante, sem remontar a mascara a toa
static float taperRadius(float width)
{
	float r = lrintf(width * 2) / 4.0f;
	return r < 0.75f ? 0.75f : r > MAX_R ? MAX_R : r;
}

// O raio de uma estampa a `d` px do inicio; speed < 0 = sem dinamica.
static float strokeRadius(float r, float d, float speed)
{
	const Brush *b = paintBrush;
	float k = 1;
	if (speed >= 0 && b->speedSize) k *= speedSizeFactor(b, speed);
	if (b->taperIn && d < b->taperIn) k *= 0.15f + 0.85f * d / b->taperIn;
	if (b->taperOut && strokeTotal >= 0 && strokeTotal - d < b->taperOut)
		k *= 0.15f + 0.85f * fmaxf(strokeTotal - d, 0) / b->taperOut;
	return k == 1 ? r : taperRadius(r * 2 * k);
}

static u32 jitterColor(u32 rgb)
{
	float h = 0, s, v;
	rgb2hsv(rgb, &h, &s, &v);
	h += (rnd01() * 2 - 1) * paintBrush->hueJitter * 1.8f;
	v *= 1 + (rnd01() * 2 - 1) * paintBrush->valJitter / 100.0f;
	return hsv2rgb(h, s, fminf(fmaxf(v, 0), 1));
}

// ------------------------------------------------------------- ampliado
//
// A borda de um pincel duro e uma linha no meio do degrade dele, com um pixel de
// tela de suavizacao: nitida em qualquer zoom. Um pincel macio continua macio.

static bool zoomCrisp(void) { return paintBrush->hardness >= 40; }

// O raio que se ve de um pincel duro de raio r (o mesmo 0.85 das curvas e do SVG).
static float zoomEdge(float r)
{
	return paintBrush->hardness > 65 ? fmaxf(r - 0.4f, r * 0.85f) : r * 0.85f;
}

// A cobertura (0 a 1) de uma ponta redonda de raio r (canvas) a d px de tela.
static inline float zoomRound(float d, float r, bool crisp)
{
	if (crisp) {
		float a = zoomEdge(r) * zoomS - d + 0.5f;
		return a <= 0 ? 0 : a >= 1 ? 1 : a;
	}
	float out = r * zoomS, in = out * paintBrush->hardness / 100.0f;
	return d <= in ? 1 : d >= out ? 0 : 1 - (d - in) / (out - in);
}

// Nada do que o traco ainda ponha aumenta este pixel: da para pular a conta. As
// estampas se sobrepoem quase inteiras, entao isso e a maior parte do trabalho.
static inline bool zoomFull(size_t i, bool adds)
{
	return !adds && strokeCov[i] >= stampA;
}

static bool zoomBox(float cx, float cy, float half, int *x0, int *y0, int *x1, int *y1)
{
	*x0 = cx - half > 0 ? (int)(cx - half) : 0;
	*y0 = cy - half > 0 ? (int)(cy - half) : 0;
	*x1 = cx + half < CANVAS_W ? (int)ceilf(cx + half) : CANVAS_W;
	*y1 = cy + half < CANVAS_H ? (int)ceilf(cy + half) : CANVAS_H;
	return *x0 < *x1 && *y0 < *y1;
}

// Uma estampa centrada em (cx, cy) da janela, com raio r do canvas.
static void zoomStamp(float cx, float cy, float r, float deg)
{
	int   shape = maskShape();
	float R = r * zoomS, half = (shape == BS_ROUND ? R : R * 1.4143f) + 1;
	int   x0, y0, x1, y1;
	if (!zoomBox(cx, cy, half, &x0, &y0, &x1, &y1)) return;
	if (boxX1 <= boxX0) { boxX0 = x0; boxY0 = y0; boxX1 = x1; boxY1 = y1; }
	if (x0 < boxX0) boxX0 = x0;
	if (y0 < boxY0) boxY0 = y0;
	if (x1 > boxX1) boxX1 = x1;
	if (y1 > boxY1) boxY1 = y1;

	if (shape != BS_ROUND && paintBrush->rot != BR_FIXED)
		deg = lrintf(deg * ROT_N / 360.0f) * (360.0f / ROT_N);
	else
		deg = paintBrush->angle;
	float co = cosf(deg * 0.01745329f), si = sinf(deg * 0.01745329f);
	float inner = fminf(paintBrush->hardness / 100.0f, fmaxf(0, 1 - 0.8f / R));
	bool  crisp = zoomCrisp(), adds = !stroking || paintBrush->buildUp;
	for (int y = y0; y < y1; y++) {
		float dy = y + 0.5f - cy;
		for (int x = x0; x < x1; x++) {
			if (zoomFull((size_t)y * CANVAS_W + x, adds)) continue;
			float dx = x + 0.5f - cx;
			u32 m;
			if (shape == BS_ROUND) {
				m = (u32)(zoomRound(sqrtf(dx * dx + dy * dy), r, crisp) * 255 + 0.5f);
			} else {
				float u = (dx * co + dy * si) / R, v = (dy * co - dx * si) / R;
				if (shape == BS_SQUARE)    m = maskLevel(fmaxf(fabsf(u), fabsf(v)), inner);
				else if (shape == BS_FLAT) m = maskLevel(sqrtf(u * u + v * v / 0.09f), inner);
				else m = fabsf(u) > 1 || fabsf(v) > 1 ? 0 : tipSample(curTip, u, v);
			}
			u32 a = m * stampA / 255;
			if (a) plot(x, y, a);
		}
	}
}

// Um trecho de traco liso, em coordenadas da janela, com o raio (do canvas) indo
// de r0 a r1. Sem estampas: a borda sai sem os dentes do espacamento.
static void zoomCapsule(float ax, float ay, float r0, float bx, float by, float r1)
{
	float dx = bx - ax, dy = by - ay, len2 = dx * dx + dy * dy;
	float big = r0 > r1 ? r0 : r1;
	bool  crisp = zoomCrisp(), adds = !stroking || paintBrush->buildUp;
	// ate onde a ponta pinta, e o retangulo do trecho
	float reach = crisp ? zoomEdge(big) * zoomS + 0.5f : big * zoomS;
	float left = fminf(ax, bx), right = fmaxf(ax, bx), top = fminf(ay, by), low = fmaxf(ay, by);
	if (right + reach <= 0 || left - reach >= CANVAS_W) return;
	int y0 = top - reach > 0 ? (int)(top - reach) : 0;
	int y1 = low + reach < CANVAS_H ? (int)ceilf(low + reach) : CANVAS_H;
	float most = reach * reach;
	// mais perto que isto a cobertura e cheia, sem precisar da raiz
	float core = crisp ? zoomEdge(fminf(r0, r1)) * zoomS - 0.5f : 0;
	float core2 = core > 0 ? core * core : -1;
	for (int y = y0; y < y1; y++) {
		float row = y + 0.5f, off = row < top ? top - row : row > low ? row - low : 0;
		if (off >= reach) continue;
		float half = sqrtf(most - off * off);        // o quanto alcanca nesta linha
		int x0 = left - half > 0 ? (int)(left - half) : 0;
		int x1 = right + half < CANVAS_W ? (int)ceilf(right + half) : CANVAS_W;
		for (int x = x0; x < x1; x++) {
			if (zoomFull((size_t)y * CANVAS_W + x, adds)) continue;
			float px = x + 0.5f - ax, py = y + 0.5f - ay;
			float t = len2 > 0 ? (px * dx + py * dy) / len2 : 0;
			t = t < 0 ? 0 : t > 1 ? 1 : t;
			float ex = px - dx * t, ey = py - dy * t, d2 = ex * ex + ey * ey;
			if (d2 >= most) continue;
			u32 a = d2 <= core2 ? stampA
			      : (u32)(zoomRound(sqrtf(d2), r0 + (r1 - r0) * t, crisp) * stampA + 0.5f);
			if (a) plot(x, y, a);
		}
	}
}

// Redondo, sem nada que mude de uma estampa para outra: vale desenhar liso.
static bool zoomSmooth(const Brush *b)
{
	return b->shape == BS_ROUND && !b->scatter && !b->hueJitter && !b->valJitter &&
	       !b->buildUp && !b->wetEdge && b->spacing <= 40;
}

// O raio a `d` px do inicio, com as pontas afinadas. Sem arredondar em quartos
// de pixel, que ampliados viram degraus.
static float zoomRadius(float r, float d)
{
	const Brush *b = paintBrush;
	if (b->taperIn && d < b->taperIn) r *= 0.15f + 0.85f * d / b->taperIn;
	if (b->taperOut && strokeTotal >= 0 && strokeTotal - d < b->taperOut)
		r *= 0.15f + 0.85f * fmaxf(strokeTotal - d, 0) / b->taperOut;
	return r < 0.75f ? 0.75f : r > MAX_R ? MAX_R : r;
}

#define ZOOM_FINE 3          // trechos a mais por curva, para nao facetar
#define ZOOM_STEP 6.0f       // px de tela; mais curto que isso nao muda o que se ve

static void zoomContour(const Path *q)
{
	bool  taper = pathVariable(q);
	float ax, ay, d = 0;
	bezierPoint(&q->n[0], &q->n[1], 0.0f, &ax, &ay);
	stampRGB = brushRGB;
	stampA = opacity * paintBrush->flow / 100;
	float r0 = zoomRadius(taper ? nodeWidth(q, 0) * 0.5f : brushR, 0);
	float least = ZOOM_STEP / zoomS, px = ax, py = ay;
	for (int s = 0; s < pathSegs(q); s++) {
		const Node *na = &q->n[s], *nb = &q->n[(s + 1) % q->count];
		float wa = nodeWidth(q, s), wb = nodeWidth(q, (s + 1) % q->count);
		int st = bezierSteps(na, nb) * ZOOM_FINE;
		for (int k = 1; k <= st; k++) {
			float bx, by;
			bezierPoint(na, nb, (float)k / st, &bx, &by);
			d += sqrtf((bx - px) * (bx - px) + (by - py) * (by - py));
			px = bx; py = by;
			if (k < st && (bx - ax) * (bx - ax) + (by - ay) * (by - ay) < least * least) continue;
			float r1 = zoomRadius(taper ? (wa + (wb - wa) * k / st) * 0.5f : brushR, d);
			zoomCapsule((ax - zoomX) * zoomS, (ay - zoomY) * zoomS, r0,
			            (bx - zoomX) * zoomS, (by - zoomY) * zoomS, r1);
			ax = bx; ay = by; r0 = r1;
		}
	}
}

// Uma estampa do traco, com tudo o que o pincel faz variar.
static void strokeStamp(float x, float y, float r, float speed, bool floorPos)
{
	const Brush *b = paintBrush;
	if (b->scatter) {                       // para os lados do traco
		float off = (rnd01() * 2 - 1) * b->scatter / 100.0f * r * 2;
		x -= dirY * off;
		y += dirX * off;
	}
	float deg = b->angle;
	if (b->rot == BR_FOLLOW)      deg += atan2f(dirY, dirX) * 57.29578f;
	else if (b->rot == BR_RANDOM) deg += rnd01() * 360;

	stampRGB = b->hueJitter || b->valJitter ? jitterColor(brushRGB) : brushRGB;
	int a = (b->buildUp ? 255 : opacity) * b->flow / 100;
	if (speed >= 0 && b->speedOpacity) a = (int)(a * speedOpacityFactor(b, speed) + 0.5f);
	stampA = a;

	for (int k = 0; k < paintSymN; k++) {
		float px = x, py = y, d = deg;
		if (k) {
			// o espelho e entre centros de pixel, para as metades baterem
			const Aff *m = &paintSym[k];
			affPoint(m, x + 0.5f, y + 0.5f, &px, &py);
			px -= 0.5f; py -= 0.5f;
			float c = cosf(deg * 0.01745329f), s = sinf(deg * 0.01745329f);
			d = atan2f(m->c * c + m->d * s, m->a * c + m->b * s) * 57.29578f;
		}
		symCopy = k;
		if (zoomOn) {
			zoomStamp((px - zoomX) * zoomS, (py - zoomY) * zoomS, r, d);
			continue;
		}
		maskSelect(r, d);
		// a primeira arredonda como sempre (para zero), para nada antigo mudar
		int cx = k ? (int)floorf(px + 0.5f) : floorPos ? (int)px : (int)(px + 0.5f);
		int cy = k ? (int)floorf(py + 0.5f) : floorPos ? (int)py : (int)(py + 0.5f);
		if (!smudging) {
			stampBlit(cx, cy);
		} else if (paintSymN < 2) {
			smudgeStamp(cx, cy);
		} else {
			memcpy(carry, carrySym[k], sizeof carry);
			carryOn = carrySymOn[k];
			smudgeStamp(cx, cy);
			memcpy(carrySym[k], carry, sizeof carry);
			carrySymOn[k] = carryOn;
		}
	}
	symCopy = 0;
}

// Estampas ao longo de um segmento. Com `variable`, a espessura vai de wa a wb
// (caminho com espessura por no); a velocidade vai de k0 a k1.
static void segmentRun(float x0, float y0, float x1, float y1,
                       bool variable, float wa, float wb, float k0, float k1)
{
	float dx = x1 - x0, dy = y1 - y0;
	float len = sqrtf(dx * dx + dy * dy);
	if (len < 0.0001f) return;
	dirX = dx / len; dirY = dy / len;

	float t = residual;
	while (t <= len) {
		float f = t / len;
		float base = variable ? taperRadius(wa + (wb - wa) * t / len) : (float)brushR;
		float speed = k0 < 0 ? -1 : k0 + (k1 - k0) * f;
		float r = strokeRadius(base, strokeDist + t, speed);
		strokeStamp(x0 + dx * f, y0 + dy * f, r, speed, false);
		float sp = r * 2 * paintBrush->spacing / 100.0f;
		t += sp < 1.0f ? 1.0f : sp;
	}
	residual = t - len;              // sem isso o traco engrossa a cada amostra
	strokeDist += len;
}

static void segment(float x0, float y0, float x1, float y1)
{
	segmentRun(x0, y0, x1, y1, false, 0, 0, -1, -1);
}

// O mesmo que segment(), com a espessura indo de wa ate wb.
static void segmentTaper(float x0, float y0, float x1, float y1, float wa, float wb)
{
	segmentRun(x0, y0, x1, y1, true, wa, wb, -1, -1);
}

// ------------------------------------------------------------- borda molhada

// Escurece a faixa onde a cobertura do traco cai: a borda da aquarela.
static void wetEdge(void)
{
	int w = CANVAS_W, e = zoomOn ? (int)(2 * zoomS + 0.5f) : 2;
	stampRGB = brushRGB;
	for (int y = boxY0; y < boxY1; y++) {
		for (int x = boxX0; x < boxX1; x++) {
			size_t i = (size_t)y * w + x;
			int c = strokeCov[i];
			if (!c) continue;
			int low = c, v;
			if (x >= e           && (v = strokeCov[i - e]) < low)     low = v;
			if (x + e < w        && (v = strokeCov[i + e]) < low)     low = v;
			if (y >= e           && (v = strokeCov[i - e * w]) < low) low = v;
			if (y + e < CANVAS_H && (v = strokeCov[i + e * w]) < low) low = v;
			// a ondulacao entre uma estampa e outra nao e borda
			int drop = c - low - c / 8;
			if (drop <= 0) continue;
			u32 a = drop * paintBrush->wetEdge / 100;
			if (curGrain) a = a * grainAt(x, y) / 255;
			if (paintSel) a = a * paintSel[i] / 255;
			if (a) canvas[i] = paintPixel(canvas[i], a);
		}
	}
	docDirty(boxX0, boxY0, boxX1, boxY1);
}

// ------------------------------------------------------------------ o traco
//
// strokeOpen, strokeMove..., strokeClose. Quem chama ja ajustou paintMask,
// keepAlpha e paintSel e escolheu o pincel com brushUse().

typedef struct { float x, y, k; } TrailPt;
#define TRAIL_MAX 8192

static TrailPt *trail;          // os pontos, para refazer o fim afinado
static int      trailN;
static bool     trailLost;

static void strokeReset(float x, float y)
{
	residual = 0;
	strokeDist = 0;
	strokeTotal = -1;
	dirX = 1; dirY = 0;
	// a mesma partida da o mesmo sorteio: o caminho reassa sempre igual
	strokeRng = ((u32)(s32)(x * 8) * 73856093u ^ (u32)(s32)(y * 8) * 19349663u) | 1;
	carryOn = false;
	memset(carrySymOn, 0, sizeof carrySymOn);
	boxX0 = boxY0 = boxX1 = boxY1 = 0;
}

static void trailAdd(float x, float y, float k)
{
	if (!paintBrush->taperOut || trailLost) return;
	if (!trail) trail = (TrailPt *)malloc(sizeof(TrailPt) * TRAIL_MAX);
	if (!trail || trailN >= TRAIL_MAX) { trailLost = true; return; }
	trail[trailN++] = (TrailPt){ x, y, k };
}

static float lastX, lastY, lastK;

static void strokeFirst(float x, float y, float k)
{
	strokeStamp(x, y, strokeRadius(brushR, 0, k), k, true);
}

static void strokeOpen(float x, float y, float k)
{
	const Brush *b = paintBrush;
	smudging = b->mix && !eraser && !paintMask;
	strokeReset(x, y);
	stroking = false;
	if (!smudging && (opacity < 255 || paintSel || !brushIsPlain(b) || b->speedOpacity || paintSymN > 1))
		strokeBegin();
	trailN = 0;
	trailLost = false;
	trailAdd(x, y, k);
	lastX = x; lastY = y; lastK = k;
	strokeFirst(x, y, k);
}

static void strokeMove(float x, float y, float k)
{
	segmentRun(lastX, lastY, x, y, false, 0, 0, lastK < 0 ? -1 : lastK, k);
	trailAdd(x, y, k);
	lastX = x; lastY = y; lastK = k;
}

// O fim afinado so se sabe agora: repinta o traco sabendo o comprimento.
static void strokeReplay(void)
{
	float total = strokeDist;
	size_t w = CANVAS_W, row = (size_t)(boxX1 - boxX0);
	for (int y = boxY0; y < boxY1; y++) {
		size_t at = (size_t)y * w + boxX0;
		if (paintMask) memcpy(paintMask + at, (const u8 *)strokeBase + at, row);
		else           memcpy(canvas + at, strokeBase + at, row * 4);
		memset(strokeCov + at, 0, row);
	}
	docDirty(boxX0, boxY0, boxX1, boxY1);
	strokeReset(trail[0].x, trail[0].y);
	strokeTotal = total;
	strokeFirst(trail[0].x, trail[0].y, trail[0].k);
	for (int i = 1; i < trailN; i++)
		segmentRun(trail[i - 1].x, trail[i - 1].y, trail[i].x, trail[i].y, false, 0, 0,
		           trail[i - 1].k, trail[i].k);
}

static void strokeClose(void)
{
	if (stroking && paintBrush->taperOut && !trailLost && trailN) strokeReplay();
	if (stroking && paintBrush->wetEdge && !paintMask && !eraser) wetEdge();
	stroking = false;
	smudging = false;
}

// ------------------------------------------------------------------- assar
//
// Assar um caminho e achatar as cubicas e rodar o MESMO laco de stamps do
// pincel raster. Mexe nos globais do pincel e precisa devolve-los como estavam.

static float pathLength(const Path *p)
{
	float len = 0, ax, ay;
	bezierPoint(&p->n[0], &p->n[1], 0.0f, &ax, &ay);
	for (int s = 0; s < pathSegs(p); s++) {
		const Node *na = &p->n[s], *nb = &p->n[(s + 1) % p->count];
		int st = bezierSteps(na, nb);
		for (int k = 1; k <= st; k++) {
			float bx, by;
			bezierPoint(na, nb, (float)k / st, &bx, &by);
			len += sqrtf((bx - ax) * (bx - ax) + (by - ay) * (by - ay));
			ax = bx; ay = by;
		}
	}
	return len;
}

// A cobertura de uma figura de varios contornos em `mark`: com `soft`, de 0 a
// 255 com a borda suave; senao, 255 nos pixels de dentro.
#define COVER_W 1024
static void runCover(const Path *p, int len, u32 *mark, bool soft)
{
	int nc = runFlatten(p, len), w = CANVAS_W < COVER_W ? CANVAS_W : COVER_W;
	if (!nc) return;
	for (int i = 0; zoomOn && i < polyEnd[nc - 1]; i++) {
		polyX[i] = (polyX[i] - zoomX) * zoomS;
		polyY[i] = (polyY[i] - zoomY) * zoomS;
	}
	float lo = polyY[0], hi = polyY[0];
	for (int i = 1; i < polyEnd[nc - 1]; i++) { lo = fminf(lo, polyY[i]); hi = fmaxf(hi, polyY[i]); }
	int y0 = lo > 0 ? (int)lo : 0, y1 = hi < CANVAS_H - 1 ? (int)hi + 1 : CANVAS_H;
	static u16 row[COVER_W];
	int subs = soft ? 4 : 1;
	for (int y = y0; y < y1; y++) {
		memset(row, 0, sizeof(u16) * w);
		for (int s = 0; s < subs; s++) {
			float xs[64];
			int n = runSpans(nc, y + (s + 0.5f) / subs, xs, 64, p->style & PS_NONZERO);
			for (int i = 0; i + 1 < n; i += 2) {
				float a = fmaxf(xs[i], 0), b = fminf(xs[i + 1], w);
				if (!soft) {
					for (int x = (int)ceilf(a - 0.5f); x < (int)ceilf(b - 0.5f); x++) row[x] = 255;
					continue;
				}
				for (int x = (int)a; x < b; x++)
					row[x] += (u16)((fminf(b, x + 1) - fmaxf(a, x)) * 64 + 0.5f);
			}
		}
		u32 *out = mark + (size_t)y * CANVAS_W;
		for (int x = 0; x < w; x++) {
			u32 c = row[x] > 255 ? 255 : row[x];
			if (c > out[x]) out[x] = c;
		}
	}
}

// O preenchimento de uma figura (com as copias da simetria) em bakeMark.
static void bakeFill(const Path *p, int len)
{
	memset(bakeMark, 0, (size_t)CANVAS_W * CANVAS_H * 4);
	static Path copy[RUN_MAX];
	if (len > RUN_MAX) len = RUN_MAX;
	for (int k = 0; k < paintSymN; k++) {
		const Path *q = p;
		int made = 0;
		if (k) {
			while (made < len && pathMapped(&copy[made], &p[made], &paintSym[k])) made++;
			q = copy;
		}
		int n = k ? made : len;
		if (n && zoomOn)                   runCover(q, n, bakeMark, true);
		else if (n && (p->style & PS_NOLINE)) runCover(q, n, bakeMark, true);
		else if (n > 1 || (n && p->style)) runCover(q, n, bakeMark, false);
		else if (n)                        pathFillPixels(q, bakeMark, CANVAS_W, CANVAS_H, CANVAS_W, 1);
		while (made) pathFree(&copy[--made]);
	}
}

// `m` nulo assa nos pixels da camada; senao, esconde aquele trecho da mascara.
// `p` e o primeiro de `len` contornos de uma figura.
static void bakeRunWith(int li, const Path *p, int len, u8 *m, const Brush *b)
{
	if (p->count < 2) return;

	int   sR = brushR; u32 sC = brushRGB; bool sE = eraser; u32 *sCv = canvas;
	int   sO = opacity; bool sS = stroking;
	float sRes = residual;
	u8   *sM = paintMask; bool sK = keepAlpha;
	const u8 *sSel = paintSel;
	Brush sB = brushNow;
	brushUse(b);
	paintMask = m;
	paintSel  = selFor(li, m != NULL);
	keepAlpha = !m && layer[li].kind == LK_RASTER && layer[li].alphaLock;

	brushR = p->width / 2;
	if (brushR < 1)     brushR = 1;
	if (brushR > MAX_R) brushR = MAX_R;
	brushRGB = p->rgba & 0xFFFFFF;
	opacity  = 255 - (p->rgba >> 24);
	eraser   = false;
	canvas   = zoomOn ? zoomOut : layer[li].px;
	smudging = false;
	buildMask(brushR);

	float ax, ay;
	bezierPoint(&p->n[0], &p->n[1], 0.0f, &ax, &ay);
	strokeReset(ax, ay);
	if (b->taperOut) strokeTotal = pathLength(p);

	stroking = false;
	// contorno e preenchimento contam uma vez; com selecao, a borda suave dela
	// tambem nao pode somar
	if (opacity < 255 || paintSel || !brushIsPlain(b) || paintSymN > 1 || zoomOn) strokeBegin();
	if (p->closed && p->filled) {
		stampRGB = brushRGB;
		bakeFill(p, len);
		bool soft = (p->style & PS_NOLINE) || zoomOn;
		for (int i = 0; i < CANVAS_W * CANVAS_H; i++)
			if (bakeMark[i])
				plot(i % CANVAS_W, i / CANVAS_W, soft ? opacity * bakeMark[i] / 255 : opacity);
	}

	for (int c = 0; c < len && !(p->style & PS_NOLINE); c++) {
		const Path *q = &p[c];
		if (q->count < 2) continue;
		if (c) {
			bezierPoint(&q->n[0], &q->n[1], 0.0f, &ax, &ay);
			strokeReset(ax, ay);
		}
		if (zoomOn && zoomSmooth(b)) {
			zoomContour(q);
			continue;
		}
		bool  taper = pathVariable(q);
		float r0 = taper ? taperRadius(nodeWidth(q, 0)) : (float)brushR;
		strokeStamp(ax, ay, strokeRadius(r0, 0, -1), -1, false);
		for (int s = 0; s < pathSegs(q); s++) {
			const Node *na = &q->n[s], *nb = &q->n[(s + 1) % q->count];
			float wa = nodeWidth(q, s), wb = nodeWidth(q, (s + 1) % q->count);
			int st = bezierSteps(na, nb);
			for (int k = 1; k <= st; k++) {
				float bx, by;
				bezierPoint(na, nb, (float)k / st, &bx, &by);
				if (taper)
					segmentTaper(ax, ay, bx, by, wa + (wb - wa) * (k - 1) / st,
					             wa + (wb - wa) * k / st);
				else
					segment(ax, ay, bx, by);
				ax = bx; ay = by;
			}
		}
	}
	if (stroking && b->wetEdge && !m) wetEdge();

	brushR = sR; brushRGB = sC; eraser = sE; canvas = sCv; residual = sRes;
	opacity = sO; stroking = sS;
	paintMask = sM; keepAlpha = sK; paintSel = sSel;
	strokeTotal = -1;
	brushUse(&sB);
	buildMask(brushR);
}

static void bakePathWith(int li, const Path *p, u8 *m, const Brush *b)
{
	bakeRunWith(li, p, 1, m, b);
}

static inline void bakePath(int li, const Path *p, u8 *m)
{
	bakePathWith(li, p, m, pathBrush(p));
}

static void bakeRun(int li, const Path *p, int len, u8 *m)
{
	bakeRunWith(li, p, len, m, pathBrush(p));
}

// A figura vista pela janela (x, y) com escala s, sobre `out`, do tamanho do
// canvas. Nao mexe na camada nem marca nada como mudado. Fora de um traco.
static void bakeRunZoomed(int li, const Path *p, int len, u32 *out, float x, float y, float s)
{
	int d0 = dirtyX0, d1 = dirtyY0, d2 = dirtyX1, d3 = dirtyY1, sym = paintSymN;
	zoomOn = true;
	zoomOut = out;
	zoomX = x; zoomY = y; zoomS = s;
	paintSymN = 1;
	bakeRun(li, p, len, NULL);
	paintSymN = sym;
	zoomOn = false;
	zoomS = 1;
	dirtyX0 = d0; dirtyY0 = d1; dirtyX1 = d2; dirtyY1 = d3;
}

// --------------------------------------------------- pintar fora do canvas
//
// As amostras da lista e a area de teste do estudio usam o mesmo motor num
// buffer proprio: o alvo da pintura e trocado e depois devolvido.

typedef struct {
	int w, h, dx0, dy0, dx1, dy1, r, op;
	u32 *canvas, *base, rgb;
	u8  *cov, *mask;
	const u8 *sel;
	bool keep, erase;
	Brush brush;
} PaintSave;

static void paintSwap(PaintSave *s, u32 *px, u32 *base, u8 *cov, int w, int h)
{
	*s = (PaintSave){ doc.w, doc.h, dirtyX0, dirtyY0, dirtyX1, dirtyY1, brushR, opacity,
	                  canvas, strokeBase, brushRGB, strokeCov, paintMask, paintSel,
	                  keepAlpha, eraser, brushNow };
	doc.w = w; doc.h = h;
	canvas = px; strokeBase = base; strokeCov = cov;
	paintMask = NULL; paintSel = NULL; keepAlpha = false;
}

static void paintRestore(const PaintSave *s)
{
	doc.w = s->w; doc.h = s->h;
	dirtyX0 = s->dx0; dirtyY0 = s->dy0; dirtyX1 = s->dx1; dirtyY1 = s->dy1;
	brushR = s->r; opacity = s->op; brushRGB = s->rgb;
	canvas = s->canvas; strokeBase = s->base; strokeCov = s->cov;
	paintMask = s->mask; paintSel = s->sel;
	keepAlpha = s->keep; eraser = s->erase;
	brushUse(&s->brush);
}

// Fundo de uma area de teste: papel, escuro para a borracha aparecer, e duas
// faixas de cor para o pincel de borrar ter o que arrastar.
static void sampleBack(const Brush *b, u32 *px, int w, int h, bool erase)
{
	for (int y = 0; y < h; y++)
		for (int x = 0; x < w; x++) {
			u32 c = erase ? 0x404040FFu : 0xFFFFFFFFu;
			if (b->mix && !erase) {
				int t = x * 5 / w;
				if (t == 1) c = 0x2F7FC8FFu;
				if (t == 3) c = 0xE0702AFFu;
			}
			px[(size_t)y * w + x] = c;
		}
}

// Um traco em S com o pincel `b`, para mostrar como ele e. `base` e `cov` sao
// rascunhos do mesmo tamanho. Atrapalha um traco em andamento.
static void brushSample(const Brush *b, u32 *px, u32 *base, u8 *cov, int w, int h,
                        int radius, u32 rgb, bool erase)
{
	Brush copy = *b;
	copy.sampleAll = 0;                    // aqui nao ha camadas
	PaintSave save;
	paintSwap(&save, px, base, cov, w, h);
	sampleBack(&copy, px, w, h, erase);
	brushUse(&copy);
	brushR = radius; opacity = 255; brushRGB = rgb; eraser = erase;

	float m = radius + 3, mid = h / 2.0f, amp = fmaxf(h / 2.0f - m, 0);
	for (int i = 0; i <= 32; i++) {
		float t = i / 32.0f;
		float x = m + (w - 2 * m) * t, y = mid + sinf(t * 6.2831853f) * amp;
		float k = 0.5f - 0.5f * cosf(t * 6.2831853f);      // lento, rapido, lento
		if (!i) strokeOpen(x, y, k);
		else    strokeMove(x, y, k);
	}
	strokeClose();
	paintRestore(&save);
}

// ------------------------------------------------------------- estabilizacao
//
// Antes de a posicao virar traco: media das ultimas amostras (tremor fino),
// a suavizacao de sempre (`k`: quanto cada amostra puxa) e a corda, que so
// arrasta a ponta quando a caneta se afasta mais que o comprimento dela.

#define AVG_MAX  12
#define ROPE_MAX 24

static int ropeLen, avgLen = 1;      // px de tela; amostras

static struct {
	float qx[AVG_MAX], qy[AVG_MAX];
	int   n, at;
	float ex, ey, ox, oy;
} stab;

static void stabQueue(float x, float y)
{
	stab.qx[stab.at] = x; stab.qy[stab.at] = y;
	stab.at = (stab.at + 1) % AVG_MAX;
	if (stab.n < AVG_MAX) stab.n++;
}

static void stabStart(float x, float y)
{
	stab.n = stab.at = 0;
	stabQueue(x, y);
	stab.ex = stab.ox = x;
	stab.ey = stab.oy = y;
}

// `rope` em pixels de canvas.
static void stabPush(float x, float y, float k, float rope, float *ox, float *oy)
{
	stabQueue(x, y);
	int take = stab.n < avgLen ? stab.n : avgLen;
	float ax = 0, ay = 0;
	for (int i = 1; i <= take; i++) {
		int j = (stab.at - i + AVG_MAX) % AVG_MAX;
		ax += stab.qx[j]; ay += stab.qy[j];
	}
	ax /= take; ay /= take;
	stab.ex += (ax - stab.ex) * k;
	stab.ey += (ay - stab.ey) * k;

	float dx = stab.ex - stab.ox, dy = stab.ey - stab.oy;
	float d = sqrtf(dx * dx + dy * dy);
	if (rope <= 0) {
		stab.ox = stab.ex; stab.oy = stab.ey;
	} else if (d > rope) {
		stab.ox += dx * (d - rope) / d;
		stab.oy += dy * (d - rope) / d;
	}
	*ox = stab.ox; *oy = stab.oy;
}

// Velocidade da caneta, de 0 (devagar) a 1 (rapido), em pixels de tela por
// segundo. A faixa ainda precisa ser calibrada no console.
#define SPEED_LO 60.0f
#define SPEED_HI 600.0f

static float speedEma = -1;

static void speedReset(void) { speedEma = -1; }

static float speedPush(float dist, float dt)
{
	if (dt <= 0) return 0;
	float v = dist / dt;
	speedEma = speedEma < 0 ? v : speedEma * 0.7f + v * 0.3f;
	float k = (speedEma - SPEED_LO) / (SPEED_HI - SPEED_LO);
	return k < 0 ? 0 : k > 1 ? 1 : k;
}
