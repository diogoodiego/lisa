// Transformar pixels: livre e distorcer (homografia), deformar (retalho de
// Bezier 4x4) e liquify (campo de deslocamento em meia resolucao). A conta toda
// e na CPU e sem tela, para ser testada no PC; a previa na GPU e os gestos
// estao em transformar.h.
//
// Uma "sessao" separa o que a selecao pega num buffer flutuante. Ate aplicar, o
// desfazer nao ve nada: cancelar e so devolver a copia.

#pragma once
#include <math.h>

#include "doc.h"
#include "compor.h"
#include "desfazer.h"
#include "area.h"

typedef struct { float x, y; } Pt;

// Amostra bilinear com alfa reto: a cor e pesada pelo alfa, senao a borda
// escurece. Fora da imagem e transparente. (x, y) em coordenadas continuas:
// o centro do pixel 0 esta em 0,5.
static u32 sampleBi(const u32 *src, int w, int h, float x, float y)
{
	x -= 0.5f; y -= 0.5f;
	if (!(x > -1 && y > -1 && x < w && y < h)) return 0;
	int fx = (int)((x + 1) * 256 + 0.5f) - 256, fy = (int)((y + 1) * 256 + 0.5f) - 256;
	int x0 = fx >> 8, y0 = fy >> 8;
	u32 tx = fx & 255, ty = fy & 255;
	u32 a = 0, r = 0, g = 0, b = 0;
	for (int k = 0; k < 4; k++) {
		int px = x0 + (k & 1), py = y0 + (k >> 1);
		u32 wt = ((k & 1) ? tx : 256 - tx) * ((k >> 1) ? ty : 256 - ty);
		if (!wt || px < 0 || py < 0 || px >= w || py >= h) continue;
		u32 c = src[(size_t)py * w + px], wa = wt * (c & 0xFF);
		a += wa;
		r += wa * (c >> 24);
		g += wa * ((c >> 16) & 0xFF);
		b += wa * ((c >> 8) & 0xFF);
	}
	u32 alpha = (a + 0x8000) >> 16;
	if (!alpha) return 0;
	return ((r + a / 2) / a) << 24 | ((g + a / 2) / a) << 16 | ((b + a / 2) / a) << 8 | alpha;
}

// ------------------------------------------------------------- homografia

// Resolve o sistema 8x8 que leva from[i] em to[i]:
// X = (h0 x + h1 y + h2) / (h6 x + h7 y + 1), e o mesmo para Y.
static bool homography(const Pt from[4], const Pt to[4], double h[8])
{
	double m[8][9];
	for (int i = 0; i < 4; i++) {
		double x = from[i].x, y = from[i].y, X = to[i].x, Y = to[i].y;
		double a[9] = { x, y, 1, 0, 0, 0, -x * X, -y * X, X };
		double b[9] = { 0, 0, 0, x, y, 1, -x * Y, -y * Y, Y };
		memcpy(m[2 * i], a, sizeof a);
		memcpy(m[2 * i + 1], b, sizeof b);
	}
	for (int c = 0; c < 8; c++) {
		int p = c;
		for (int r = c + 1; r < 8; r++)
			if (fabs(m[r][c]) > fabs(m[p][c])) p = r;
		if (fabs(m[p][c]) < 1e-9) return false;
		for (int k = 0; k < 9; k++) { double t = m[c][k]; m[c][k] = m[p][k]; m[p][k] = t; }
		for (int r = 0; r < 8; r++) {
			if (r == c) continue;
			double f = m[r][c] / m[c][c];
			for (int k = c; k < 9; k++) m[r][k] -= f * m[c][k];
		}
	}
	for (int i = 0; i < 8; i++) h[i] = m[i][8] / m[i][i];
	return true;
}

static Pt homMap(const double h[8], float x, float y)
{
	double w = h[6] * x + h[7] * y + 1;
	return (Pt){ (float)((h[0] * x + h[1] * y + h[2]) / w), (float)((h[3] * x + h[4] * y + h[5]) / w) };
}

// Os quatro cantos formam um quadrilatero convexo (em qualquer sentido)?
static bool quadConvex(const Pt q[4])
{
	int pos = 0, neg = 0;
	for (int i = 0; i < 4; i++) {
		Pt a = q[i], b = q[(i + 1) & 3], c = q[(i + 2) & 3];
		float z = (b.x - a.x) * (c.y - b.y) - (b.y - a.y) * (c.x - b.x);
		if (z > 0.5f) pos++;
		else if (z < -0.5f) neg++;
	}
	return pos == 4 || neg == 4;
}

static void boxCorners(const int box[4], Pt q[4])    // TL, TR, BR, BL
{
	q[0] = (Pt){ box[0], box[1] }; q[1] = (Pt){ box[2], box[1] };
	q[2] = (Pt){ box[2], box[3] }; q[3] = (Pt){ box[0], box[3] };
}

// O retangulo `box` de src levado ao quadrilatero q. Escreve (sem misturar) em
// out, que vem zerado.
static void warpQuad(u32 *out, const u32 *src, const int box[4], const Pt q[4])
{
	Pt r[4];
	double h[8];
	boxCorners(box, r);
	if (!homography(q, r, h)) return;                // do destino para a fonte
	float x0 = q[0].x, y0 = q[0].y, x1 = x0, y1 = y0, sign = 0;
	for (int i = 0; i < 4; i++) {
		x0 = fminf(x0, q[i].x); y0 = fminf(y0, q[i].y);
		x1 = fmaxf(x1, q[i].x); y1 = fmaxf(y1, q[i].y);
		sign += (float)(h[6] * q[i].x + h[7] * q[i].y + 1);
	}
	int a = x0 - 1 < 0 ? 0 : (int)x0 - 1, b = y0 - 1 < 0 ? 0 : (int)y0 - 1;
	int c = x1 + 2 > CANVAS_W ? CANVAS_W : (int)x1 + 2, d = y1 + 2 > CANVAS_H ? CANVAS_H : (int)y1 + 2;
	for (int y = b; y < d; y++)
		for (int x = a; x < c; x++) {
			double px = x + 0.5, py = y + 0.5, w = h[6] * px + h[7] * py + 1;
			if (w * sign <= 0) continue;              // alem do ponto de fuga
			float sx = (float)((h[0] * px + h[1] * py + h[2]) / w);
			float sy = (float)((h[3] * px + h[4] * py + h[5]) / w);
			if (sx < box[0] - 0.5f || sy < box[1] - 0.5f || sx > box[2] + 0.5f || sy > box[3] + 0.5f)
				continue;
			out[(size_t)y * CANVAS_W + x] = sampleBi(src, CANVAS_W, CANVAS_H, sx, sy);
		}
}

// ----------------------------------------------------------------- retalho

// Pontos de controle em linhas: c[linha * 4 + coluna].
static void patchFrom(Pt c[16], const Pt q[4])
{
	for (int j = 0; j < 4; j++)
		for (int i = 0; i < 4; i++) {
			float u = i / 3.0f, v = j / 3.0f;
			float tx = q[0].x + (q[1].x - q[0].x) * u, ty = q[0].y + (q[1].y - q[0].y) * u;
			float bx = q[3].x + (q[2].x - q[3].x) * u, by = q[3].y + (q[2].y - q[3].y) * u;
			c[j * 4 + i] = (Pt){ tx + (bx - tx) * v, ty + (by - ty) * v };
		}
}

static void bezWeights(float t, float w[4])
{
	float s = 1 - t;
	w[0] = s * s * s; w[1] = 3 * s * s * t; w[2] = 3 * s * t * t; w[3] = t * t * t;
}

static Pt patchAt(const Pt c[16], float u, float v)
{
	float wu[4], wv[4];
	bezWeights(u, wu);
	bezWeights(v, wv);
	Pt p = { 0, 0 };
	for (int j = 0; j < 4; j++)
		for (int i = 0; i < 4; i++) {
			p.x += c[j * 4 + i].x * wu[i] * wv[j];
			p.y += c[j * 4 + i].y * wu[i] * wv[j];
		}
	return p;
}

// Um triangulo da malha: para cada centro de pixel dentro, o ponto da fonte
// pelas coordenadas baricentricas.
static void warpTri(u32 *out, const u32 *src, const Pt d[3], const Pt s[3])
{
	float area = (d[1].x - d[0].x) * (d[2].y - d[0].y) - (d[2].x - d[0].x) * (d[1].y - d[0].y);
	if (fabsf(area) < 1e-4f) return;
	float x0 = fminf(d[0].x, fminf(d[1].x, d[2].x)), x1 = fmaxf(d[0].x, fmaxf(d[1].x, d[2].x));
	float y0 = fminf(d[0].y, fminf(d[1].y, d[2].y)), y1 = fmaxf(d[0].y, fmaxf(d[1].y, d[2].y));
	int a = x0 < 0 ? 0 : (int)x0, b = y0 < 0 ? 0 : (int)y0;
	int c = x1 + 1 > CANVAS_W ? CANVAS_W : (int)x1 + 1, e = y1 + 1 > CANVAS_H ? CANVAS_H : (int)y1 + 1;
	for (int y = b; y < e; y++)
		for (int x = a; x < c; x++) {
			float px = x + 0.5f, py = y + 0.5f;
			float k1 = ((px - d[0].x) * (d[2].y - d[0].y) - (d[2].x - d[0].x) * (py - d[0].y)) / area;
			float k2 = ((d[1].x - d[0].x) * (py - d[0].y) - (px - d[0].x) * (d[1].y - d[0].y)) / area;
			if (k1 < -1e-4f || k2 < -1e-4f || k1 + k2 > 1 + 1e-4f) continue;
			float sx = s[0].x + (s[1].x - s[0].x) * k1 + (s[2].x - s[0].x) * k2;
			float sy = s[0].y + (s[1].y - s[0].y) * k1 + (s[2].y - s[0].y) * k2;
			out[(size_t)y * CANVAS_W + x] = sampleBi(src, CANVAS_W, CANVAS_H, sx, sy);
		}
}

#define PATCH_N 32       // divisoes ao aplicar

static void warpPatch(u32 *out, const u32 *src, const int box[4], const Pt c[16])
{
	static Pt p[PATCH_N + 1][PATCH_N + 1];
	for (int j = 0; j <= PATCH_N; j++)
		for (int i = 0; i <= PATCH_N; i++)
			p[j][i] = patchAt(c, (float)i / PATCH_N, (float)j / PATCH_N);
	float w = (float)(box[2] - box[0]) / PATCH_N, h = (float)(box[3] - box[1]) / PATCH_N;
	for (int j = 0; j < PATCH_N; j++)
		for (int i = 0; i < PATCH_N; i++) {
			float x = box[0] + i * w, y = box[1] + j * h;
			Pt d1[3] = { p[j][i], p[j][i + 1], p[j + 1][i] };
			Pt s1[3] = { { x, y }, { x + w, y }, { x, y + h } };
			Pt d2[3] = { p[j + 1][i + 1], p[j + 1][i], p[j][i + 1] };
			Pt s2[3] = { { x + w, y + h }, { x, y + h }, { x + w, y } };
			warpTri(out, src, d1, s1);
			warpTri(out, src, d2, s2);
		}
}

// ----------------------------------------------------------------- sessao

static u32 *flOrig;          // a camada como estava
static u32 *flSrc;           // so o que a selecao pega
static int  flBox[4];        // o retangulo disso
static bool flOpen;

static void floatFree(void)
{
	free(flOrig); free(flSrc);
	flOrig = flSrc = NULL;
	flOpen = false;
}

// Abre a sessao na camada ativa. `cut` tira dela o que flutua (transformar);
// o liquify nao tira.
static const char *floatBegin(bool cut)
{
	const char *err = areaTarget(true);
	if (err) return err;
	undoFlush();
	size_t n = (size_t)CANVAS_W * CANVAS_H;
	flOrig = (u32 *)malloc(n * 4);
	flSrc = (u32 *)malloc(n * 4);
	if (!flOrig || !flSrc) { floatFree(); return OP_MEMORY; }
	u32 *px = layer[active].px;
	memcpy(flOrig, px, n * 4);
	flBox[0] = CANVAS_W; flBox[1] = CANVAS_H; flBox[2] = flBox[3] = 0;
	for (int y = 0; y < CANVAS_H; y++)
		for (int x = 0; x < CANVAS_W; x++) {
			size_t i = (size_t)y * CANVAS_W + x;
			u32 a = (px[i] & 0xFF) * areaAt(i) / 255;
			flSrc[i] = a ? (px[i] & ~0xFFu) | a : 0;
			if (!a) continue;
			if (x < flBox[0]) flBox[0] = x;
			if (y < flBox[1]) flBox[1] = y;
			if (x >= flBox[2]) flBox[2] = x + 1;
			if (y >= flBox[3]) flBox[3] = y + 1;
		}
	if (!flBox[2]) { floatFree(); return "Nada na sele\xC3\xA7\xC3\xA3o"; }
	if (cut)
		for (size_t i = 0; i < n; i++) {
			u32 a = (px[i] & 0xFF) * (255 - areaAt(i)) / 255;
			px[i] = a ? (px[i] & ~0xFFu) | a : 0;
		}
	maskEdit = false;
	flOpen = true;
	docDirtyAll();
	return NULL;
}

static void floatCancel(void)
{
	if (!flOpen) return;
	memcpy(layer[active].px, flOrig, (size_t)CANVAS_W * CANVAS_H * 4);
	layer[active].thumbDirty = true;
	docDirtyAll();
	floatFree();
}

// Troca os pixels da ativa por `now`, num passo do desfazer. Devolve se algo
// mudou de fato.
static bool floatStore(const u32 *now)
{
	size_t n = (size_t)CANVAS_W * CANVAS_H;
	memcpy(layer[active].px, flOrig, n * 4);
	int at = undoPos;
	undoPush();
	memcpy(layer[active].px, now, n * 4);
	docDirtyAll();
	undoFlush();
	layer[active].thumbDirty = true;
	return undoPos != at;
}

// Aplica a transformacao: `patch` (16 pontos) ou, sem ele, o quadrilatero q.
// A selecao vai junto, no que dela cai dentro da caixa do desenho.
static const char *floatCommit(const Pt *q, const Pt *patch)
{
	if (!flOpen) return NULL;
	size_t n = (size_t)CANVAS_W * CANVAS_H;
	u32 *out = (u32 *)calloc(n, 4);
	if (!out) return OP_MEMORY;
	if (patch) warpPatch(out, flSrc, flBox, patch);
	else       warpQuad(out, flSrc, flBox, q);
	const u32 *hole = layer[active].px;
	for (size_t i = 0; i < n; i++) out[i] = overStraight(hole[i], out[i], 255);
	bool changed = floatStore(out);

	if (areaOn) {
		u32 *sel = flSrc;                        // o flutuante ja nao serve
		for (size_t i = 0; i < n; i++) sel[i] = 0xFFFFFF00u | areaMask[i];
		memset(out, 0, n * 4);
		if (patch) warpPatch(out, sel, flBox, patch);
		else       warpQuad(out, sel, flBox, q);
		for (size_t i = 0; i < n; i++) areaWork[i] = out[i] & 0xFF;
		areaCommit(areaWork, changed);
	}
	free(out);
	floatFree();
	return NULL;
}

// ---------------------------------------------------------------- liquify

enum { LQ_PUSH, LQ_CW, LQ_CCW, LQ_PINCH, LQ_BLOAT, LQ_RESTORE, LQ_N };

// Deslocamento em 1/32 de pixel, um ponto a cada 2 x 2: o pixel (x, y) mostra o
// original de (x + dx, y + dy).
typedef struct { s16 x, y; } Disp;

static Disp *lqField, *lqNext;
static int   lqW, lqH;

static void liquifyFree(void)
{
	free(lqField); free(lqNext);
	lqField = lqNext = NULL;
}

static const char *liquifyBegin(void)
{
	const char *err = floatBegin(false);
	if (err) return err;
	lqW = CANVAS_W / 2 + 1; lqH = CANVAS_H / 2 + 1;
	lqField = (Disp *)calloc((size_t)lqW * lqH, sizeof(Disp));
	lqNext = (Disp *)malloc((size_t)lqW * lqH * sizeof(Disp));
	if (!lqField || !lqNext) { liquifyFree(); floatCancel(); return OP_MEMORY; }
	return NULL;
}

// O deslocamento, em pixels, no ponto (x, y) do canvas.
static Pt dispAt(float x, float y)
{
	float gx = x / 2, gy = y / 2;
	gx = gx < 0 ? 0 : gx > lqW - 1 ? lqW - 1 : gx;
	gy = gy < 0 ? 0 : gy > lqH - 1 ? lqH - 1 : gy;
	int x0 = (int)gx, y0 = (int)gy;
	int x1 = x0 + 1 < lqW ? x0 + 1 : x0, y1 = y0 + 1 < lqH ? y0 + 1 : y0;
	float tx = gx - x0, ty = gy - y0;
	const Disp *a = &lqField[y0 * lqW + x0], *b = &lqField[y0 * lqW + x1];
	const Disp *c = &lqField[y1 * lqW + x0], *d = &lqField[y1 * lqW + x1];
	float ux = a->x + (b->x - a->x) * tx, uy = a->y + (b->y - a->y) * tx;
	float vx_ = c->x + (d->x - c->x) * tx, vy_ = c->y + (d->y - c->y) * tx;
	return (Pt){ (ux + (vx_ - ux) * ty) / 32, (uy + (vy_ - uy) * ty) / 32 };
}

// Redesenha o retangulo da camada a partir do original e do campo.
static void liquifyRender(int x0, int y0, int x1, int y1)
{
	if (x0 < 0) x0 = 0;
	if (y0 < 0) y0 = 0;
	if (x1 > CANVAS_W) x1 = CANVAS_W;
	if (y1 > CANVAS_H) y1 = CANVAS_H;
	if (x0 >= x1 || y0 >= y1) return;
	u32 *px = layer[active].px;
	for (int y = y0; y < y1; y++)
		for (int x = x0; x < x1; x++) {
			size_t i = (size_t)y * CANVAS_W + x;
			u32 s = areaAt(i), o = flOrig[i], w = o;
			Pt d = dispAt(x + 0.5f, y + 0.5f);
			if (s && (d.x || d.y))
				w = sampleBi(flOrig, CANVAS_W, CANVAS_H, x + 0.5f + d.x, y + 0.5f + d.y);
			if (s < 255 && w != o) {             // borda da selecao: meio a meio
				u32 mix = 0;
				u32 oa = (o & 0xFF) * (255 - s), wa = (w & 0xFF) * s, sum = oa + wa;
				if (sum >= 255) {
					for (int k = 8; k < 32; k += 8)
						mix |= ((((o >> k) & 0xFF) * oa + ((w >> k) & 0xFF) * wa) / sum) << k;
					mix |= sum / 255;
				}
				w = mix;
			}
			px[i] = w;
		}
	docDirty(x0, y0, x1, y1);
	layer[active].thumbDirty = true;
}

// Uma pincelada em (cx, cy) com raio r; (mx, my) e quanto a caneta andou desde
// a anterior (so o empurrar usa).
static void liquifyDab(int mode, float cx, float cy, float r, float mx, float my)
{
	if (!lqField || r < 1) return;
	int a = (int)((cx - r) / 2), b = (int)((cy - r) / 2);
	int c = (int)((cx + r) / 2) + 2, d = (int)((cy + r) / 2) + 2;
	a = a < 0 ? 0 : a; b = b < 0 ? 0 : b;
	c = c > lqW ? lqW : c; d = d > lqH ? lqH : d;
	if (a >= c || b >= d) return;

	for (int j = b; j < d; j++)
		for (int i = a; i < c; i++) {
			float x = i * 2.0f, y = j * 2.0f, dx = x - cx, dy = y - cy;
			float q = 1 - (dx * dx + dy * dy) / (r * r);
			Disp now = lqField[j * lqW + i];
			if (q > 0) {
				float f = q * q;
				if (mode == LQ_RESTORE) {
					now.x = (s16)(now.x * (1 - 0.25f * f));
					now.y = (s16)(now.y * (1 - 0.25f * f));
				} else {
					// o passo: de onde, em relacao a agora, este ponto passa a ler
					float sx = 0, sy = 0;
					if (mode == LQ_PUSH) {
						sx = -mx * f; sy = -my * f;
					} else if (mode == LQ_CW || mode == LQ_CCW) {
						float t = (mode == LQ_CW ? -0.06f : 0.06f) * f;
						float co = cosf(t), si = sinf(t);
						sx = dx * co - dy * si - dx; sy = dx * si + dy * co - dy;
					} else {
						float k = (mode == LQ_PINCH ? 0.04f : -0.04f) * f;
						sx = dx * k; sy = dy * k;
					}
					Pt was = dispAt(x + sx, y + sy);
					float nx = (was.x + sx) * 32, ny = (was.y + sy) * 32;
					now.x = (s16)lrintf(nx < -32000 ? -32000 : nx > 32000 ? 32000 : nx);
					now.y = (s16)lrintf(ny < -32000 ? -32000 : ny > 32000 ? 32000 : ny);
				}
			}
			lqNext[j * lqW + i] = now;
		}
	for (int j = b; j < d; j++)
		memcpy(&lqField[j * lqW + a], &lqNext[j * lqW + a], (size_t)(c - a) * sizeof(Disp));
	liquifyRender(a * 2 - 2, b * 2 - 2, c * 2 + 2, d * 2 + 2);
}

static const char *liquifyCommit(void)
{
	if (!flOpen) return NULL;
	size_t n = (size_t)CANVAS_W * CANVAS_H;
	u32 *out = (u32 *)malloc(n * 4);
	if (!out) return OP_MEMORY;
	memcpy(out, layer[active].px, n * 4);
	floatStore(out);
	free(out);
	liquifyFree();
	floatFree();
	return NULL;
}

static void liquifyCancel(void)
{
	liquifyFree();
	floatCancel();
}
