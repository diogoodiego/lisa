// Selecao de pixels: as formas viram uma mascara de 0 a 255, que se combina com
// a que havia; a tinta e as operacoes respeitam o resultado. Nada aqui conhece
// tela ou entrada, para ser testado no PC.
//
// Sem selecao (areaOn falso) vale o canvas inteiro; por isso uma selecao que
// ficaria vazia ou cheia vira "sem selecao".

#pragma once
#include <math.h>

#include "doc.h"
#include "compor.h"
#include "desfazer.h"
#include "ops.h"

enum { AC_NEW, AC_ADD, AC_SUB, AC_AND, AC_N };   // como a forma entra

static inline u32 areaAt(size_t i) { return areaOn ? areaMask[i] : 255; }

// ------------------------------------------------------------------ formas
//
// Todas escrevem numa mascara w x h inteira.

static void shapeRect(u8 *out, float x0, float y0, float x1, float y1)
{
	if (x0 > x1) { float t = x0; x0 = x1; x1 = t; }
	if (y0 > y1) { float t = y0; y0 = y1; y1 = t; }
	int a = (int)lrintf(x0), b = (int)lrintf(y0), c = (int)lrintf(x1), d = (int)lrintf(y1);
	a = a < 0 ? 0 : a; b = b < 0 ? 0 : b;
	c = c > CANVAS_W ? CANVAS_W : c; d = d > CANVAS_H ? CANVAS_H : d;
	memset(out, 0, (size_t)CANVAS_W * CANVAS_H);
	for (int y = b; y < d && a < c; y++) memset(out + (size_t)y * CANVAS_W + a, 255, c - a);
}

#define AA_ROWS 4        // linhas de amostra por pixel; na horizontal a conta e exata

// Soma em `row` (em quartos de 64) a parte de cada pixel entre a e b.
static void spanAdd(u16 *row, float a, float b)
{
	if (a < 0) a = 0;
	if (b > CANVAS_W) b = CANVAS_W;
	if (b <= a) return;
	int x0 = (int)a, x1 = (int)b;
	if (x0 == x1) { row[x0] += (u16)((b - a) * 64); return; }
	row[x0] += (u16)((x0 + 1 - a) * 64);
	for (int x = x0 + 1; x < x1; x++) row[x] += 64;
	if (x1 < CANVAS_W) row[x1] += (u16)((b - x1) * 64);
}

static void rowStore(u8 *out, const u16 *row)
{
	for (int x = 0; x < CANVAS_W; x++) {
		u32 v = row[x] * 255u / (64 * AA_ROWS);
		out[x] = v > 255 ? 255 : v;
	}
}

#define AREA_W_MAX 1024          // a maior largura de canvas (limites.h)

static void shapeEllipse(u8 *out, float x0, float y0, float x1, float y1)
{
	float cx = (x0 + x1) / 2, cy = (y0 + y1) / 2;
	float rx = fabsf(x1 - x0) / 2, ry = fabsf(y1 - y0) / 2;
	static u16 row[AREA_W_MAX];
	for (int y = 0; y < CANVAS_H; y++) {
		memset(row, 0, sizeof(u16) * CANVAS_W);
		for (int k = 0; k < AA_ROWS && rx > 0 && ry > 0; k++) {
			float t = (y + (k + 0.5f) / AA_ROWS - cy) / ry;
			if (t <= -1 || t >= 1) continue;
			float h = rx * sqrtf(1 - t * t);
			spanAdd(row, cx - h, cx + h);
		}
		rowStore(out + (size_t)y * CANVAS_W, row);
	}
}

#define CROSS_MAX 128

// Laco: preenchimento par/impar do poligono fechado.
static void shapePolygon(u8 *out, const float *px, const float *py, int n)
{
	static u16 row[AREA_W_MAX];
	for (int y = 0; y < CANVAS_H; y++) {
		memset(row, 0, sizeof(u16) * CANVAS_W);
		for (int k = 0; k < AA_ROWS; k++) {
			float sy = y + (k + 0.5f) / AA_ROWS, xs[CROSS_MAX];
			int m = 0;
			for (int i = 0, j = n - 1; i < n && m < CROSS_MAX; j = i++) {
				if ((py[i] > sy) == (py[j] > sy)) continue;
				float x = px[j] + (sy - py[j]) * (px[i] - px[j]) / (py[i] - py[j]);
				int at = m++;                       // insercao: sao poucos
				while (at && xs[at - 1] > x) { xs[at] = xs[at - 1]; at--; }
				xs[at] = x;
			}
			for (int i = 0; i + 1 < m; i += 2) spanAdd(row, xs[i], xs[i + 1]);
		}
		rowStore(out + (size_t)y * CANVAS_W, row);
	}
}

// ------------------------------------------------------------------ varinha

// Pior diferenca entre os canais, com a cor pesada pelo alfa: dois pixels
// transparentes sao iguais, seja qual for a cor que ficou neles.
static int colorDist(u32 a, u32 b)
{
	int aa = a & 0xFF, ba = b & 0xFF, worst = abs(aa - ba);
	for (int s = 8; s < 32; s += 8) {
		int d = abs((int)(((a >> s) & 0xFF) * aa / 255) - (int)(((b >> s) & 0xFF) * ba / 255));
		if (d > worst) worst = d;
	}
	return worst;
}

// Marca os pixels de `src` parecidos com o de (x, y): so os ligados a ele, ou
// todos. `stack` tem w x h posicoes. Serve tambem ao balde.
static void areaFlood(u8 *out, const u32 *src, int x, int y, int tol, bool contiguous, u32 *stack)
{
	int w = CANVAS_W, h = CANVAS_H;
	size_t n = (size_t)w * h;
	memset(out, 0, n);
	if (x < 0 || y < 0 || x >= w || y >= h) return;
	u32 seed = src[(size_t)y * w + x];
	if (!contiguous) {
		for (size_t i = 0; i < n; i++)
			if (colorDist(src[i], seed) <= tol) out[i] = 255;
		return;
	}
	#define FITS(i) (!out[i] && colorDist(src[i], seed) <= tol)
	size_t top = 0;
	stack[top++] = (u32)(y * w + x);
	while (top) {
		u32 at = stack[--top];
		if (out[at]) continue;
		int row = at / w, l = at % w, r = l;
		u32 base = (u32)row * w;
		while (l > 0 && FITS(base + l - 1)) l--;
		while (r < w - 1 && FITS(base + r + 1)) r++;
		memset(out + base + l, 255, r - l + 1);
		// uma semente por trecho nas linhas de cima e de baixo
		for (int d = -1; d <= 1; d += 2) {
			if (row + d < 0 || row + d >= h) continue;
			u32 next = (u32)(row + d) * w;
			bool in = false;
			for (int i = l; i <= r; i++) {
				bool fits = FITS(next + i);
				if (fits && !in && top < n) stack[top++] = next + i;
				in = fits;
			}
		}
	}
	#undef FITS
}

// ----------------------------------------------------------------- selecao

// Passa a valer `next` (NULL: nenhuma) e guarda a anterior no desfazer. Nada
// do desenho muda, entao nao marca o projeto nem o time-lapse.
static const char *areaCommit(const u8 *next, bool join)
{
	undoFlush();
	size_t n = (size_t)CANVAS_W * CANVAS_H;
	if (next) {
		size_t i = 0;
		u8 lo = 255, hi = 0;
		for (; i < n; i++) {
			if (next[i] < lo) lo = next[i];
			if (next[i] > hi) hi = next[i];
		}
		if (!hi || lo == 255) next = NULL;         // vazia ou cheia: nao ha selecao
	}
	if (!next && !areaOn) return NULL;
	if (next && areaOn && !memcmp(next, areaMask, n)) return NULL;

	Undo e = { .kind = UK_SEL, .join = join };
	if (areaOn) {
		e.z = packRoom(areaMask, n, &e.zLen);
		if (!e.z) return OP_MEMORY;
		e.bytes = e.zLen;
	}
	bool dirty = projDirty, tl = tlPending;
	undoAdd(e);
	projDirty = dirty; tlPending = tl;
	if (next && next != areaMask) memcpy(areaMask, next, n);
	areaOn = next != NULL;
	areaSerial++;
	return NULL;
}

// Combina `shape` com a selecao de agora, no modo AC_*.
static const char *areaCombine(const u8 *shape, int mode)
{
	size_t n = (size_t)CANVAS_W * CANVAS_H;
	if (!areaOn && mode == AC_ADD) mode = AC_NEW;       // ja era tudo: comeca dela
	for (size_t i = 0; i < n; i++) {
		u32 o = areaAt(i), s = shape[i];
		areaWork[i] = mode == AC_ADD ? (o > s ? o : s)
		            : mode == AC_SUB ? o * (255 - s) / 255
		            : mode == AC_AND ? (o < s ? o : s) : s;
	}
	return areaCommit(areaWork, false);
}

static const char *areaDrop(void) { return areaCommit(NULL, false); }

static const char *areaInvert(void)
{
	if (!areaOn) return "Sem sele\xC3\xA7\xC3\xA3o";
	for (int i = 0; i < CANVAS_W * CANVAS_H; i++) areaWork[i] = 255 - areaMask[i];
	return areaCommit(areaWork, false);
}

// Desfoque de caixa de raio r numa direcao: a soma anda junto com a janela.
static void blurLine(u8 *dst, const u8 *src, int n, int step, int r)
{
	int sum = 0;
	for (int i = -r; i <= r; i++) sum += src[(i < 0 ? 0 : i >= n ? n - 1 : i) * step];
	for (int i = 0; i < n; i++) {
		dst[i * step] = (sum + r) / (2 * r + 1);
		int in = i + r + 1, out = i - r;
		sum += src[(in >= n ? n - 1 : in) * step] - src[(out < 0 ? 0 : out) * step];
	}
}

// Duas passagens de caixa em cada direcao: perto de um gaussiano. `tmp` e do
// tamanho da imagem. O desfoque dos ajustes (4.5) parte daqui.
static void blurPlane(u8 *m, u8 *tmp, int w, int h, int r)
{
	for (int pass = 0; pass < 2; pass++) {
		for (int y = 0; y < h; y++) blurLine(tmp + (size_t)y * w, m + (size_t)y * w, w, 1, r);
		for (int x = 0; x < w; x++) blurLine(m + x, tmp + x, h, w, r);
	}
}

static const char *areaFeather(int r)
{
	if (!areaOn) return "Sem sele\xC3\xA7\xC3\xA3o";
	size_t n = (size_t)CANVAS_W * CANVAS_H;
	u8 *tmp = (u8 *)malloc(n);
	if (!tmp) return OP_MEMORY;
	memcpy(areaWork, areaMask, n);
	blurPlane(areaWork, tmp, CANVAS_W, CANVAS_H, r < 2 ? 1 : r / 2);
	free(tmp);
	return areaCommit(areaWork, false);
}

// Dilata (n > 0) ou contrai (n < 0). Passos de 1 px alternando a vizinhanca em
// cruz e em quadrado: o canto sai arredondado.
static const char *areaGrow(int n)
{
	if (!areaOn) return "Sem sele\xC3\xA7\xC3\xA3o";
	int w = CANVAS_W, h = CANVAS_H;
	size_t len = (size_t)w * h;
	u8 *a = (u8 *)malloc(len);
	if (!a) return OP_MEMORY;
	memcpy(areaWork, areaMask, len);
	for (int step = 0; step < abs(n); step++) {
		memcpy(a, areaWork, len);
		int reach = step & 1 ? 2 : 1;              // |dx| + |dy| permitido
		for (int y = 0; y < h; y++)
			for (int x = 0; x < w; x++) {
				u8 v = a[y * w + x];
				for (int dy = -1; dy <= 1; dy++)
					for (int dx = -1; dx <= 1; dx++) {
						int nx = x + dx, ny = y + dy;
						if (abs(dx) + abs(dy) > reach || nx < 0 || ny < 0 || nx >= w || ny >= h) continue;
						u8 o = a[ny * w + nx];
						if (n > 0 ? o > v : o < v) v = o;
					}
				areaWork[y * w + x] = v;
			}
	}
	free(a);
	return areaCommit(areaWork, false);
}

// ------------------------------------------------------ pixels da selecao

// A camada ativa aceita mudar pixels?
static const char *areaTarget(bool alpha)
{
	const Layer *L = &layer[active];
	if (L->locked) return OP_LOCKED;
	if (L->hidden) return OP_HIDDEN;
	if (L->kind != LK_RASTER) return "S\xC3\xB3 em camada raster";
	if (alpha && L->alphaLock) return "Alfa bloqueado";
	return NULL;
}

// Um passo do desfazer em volta de uma mudanca nos pixels da ativa.
static void pixelsBegin(void)
{
	maskEdit = false;
	undoPush();
}

static void pixelsEnd(void)
{
	undoFlush();
	layer[active].thumbDirty = true;
	docDirtyAll();
}

static const char *areaClearPixels(void)
{
	const char *err = areaTarget(true);
	if (err) return err;
	pixelsBegin();
	u32 *px = layer[active].px;
	for (int i = 0; i < CANVAS_W * CANVAS_H; i++) {
		u32 a = (px[i] & 0xFF) * (255 - areaAt(i)) / 255;
		px[i] = a ? (px[i] & ~0xFFu) | a : 0;
	}
	pixelsEnd();
	return NULL;
}

static const char *areaFillPixels(u32 rgb, int opacity)
{
	const char *err = areaTarget(false);
	if (err) return err;
	bool keep = layer[active].alphaLock;
	pixelsBegin();
	u32 *px = layer[active].px;
	for (int i = 0; i < CANVAS_W * CANVAS_H; i++) {
		u32 a = areaAt(i) * opacity / 255;
		if (!a || (keep && !(px[i] & 0xFF))) continue;
		if (keep) {                          // so a cor muda
			u32 out = px[i] & 0xFF;
			for (int s = 8; s < 32; s += 8) {
				u32 c = (rgb >> (s - 8)) & 0xFF, d = (px[i] >> s) & 0xFF;
				out |= ((c * a + d * (255 - a)) / 255) << s;
			}
			px[i] = out;
		} else {
			px[i] = overStraight(px[i], (rgb << 8) | 0xFF, a);
		}
	}
	pixelsEnd();
	return NULL;
}

// Copia o que a selecao pega (como a camada mostra) para uma camada raster
// nova, logo acima. `cut` tira da de origem, no mesmo passo.
static const char *areaCopy(bool cut)
{
	undoFlush();
	const Layer *L = &layer[active];
	if (cut) {
		const char *err = areaTarget(true);
		if (err) return err;
	}
	if (opFull()) return "Limite de camadas";
	Layer nl;
	if (!layerAlloc(&nl, doc.w, doc.h, LK_RASTER)) return OP_MEMORY;
	bool any = false;
	for (int i = 0; i < CANVAS_W * CANVAS_H; i++) {
		u32 a = (L->px[i] & 0xFF) * areaAt(i) / 255;
		if (L->mask) a = a * L->mask[i] / 255;
		if (!a) continue;
		nl.px[i] = (L->px[i] & ~0xFFu) | a;
		any = true;
	}
	if (!any) { layerFree(&nl); return "Nada na sele\xC3\xA7\xC3\xA3o"; }
	if (cut) areaClearPixels();
	opInsert(active + 1, &nl, cut);
	return NULL;
}

// ---------------------------------------------------------------- contorno

typedef struct { u16 x0, y0, x1, y1; } AntSeg;   // na grade entre os pixels

// As bordas entre dentro (>= 128) e fora, ja emendadas em trechos retos.
// Devolve quantos couberam em `out`.
static int areaAnts(AntSeg *out, int max)
{
	if (!areaOn) return 0;
	int w = CANVAS_W, h = CANVAS_H, n = 0;
	#define IN(x, y) ((x) >= 0 && (y) >= 0 && (x) < w && (y) < h && areaMask[(y) * w + (x)] >= 128)
	for (int y = 0; y <= h; y++)                      // horizontais
		for (int x = 0, from = -1; x <= w; x++) {
			bool edge = x < w && IN(x, y - 1) != IN(x, y);
			if (edge && from < 0) from = x;
			if (!edge && from >= 0) {
				if (n < max) out[n++] = (AntSeg){ from, y, x, y };
				from = -1;
			}
		}
	for (int x = 0; x <= w; x++)                      // verticais
		for (int y = 0, from = -1; y <= h; y++) {
			bool edge = y < h && IN(x - 1, y) != IN(x, y);
			if (edge && from < 0) from = y;
			if (!edge && from >= 0) {
				if (n < max) out[n++] = (AntSeg){ x, from, x, y };
				from = -1;
			}
		}
	#undef IN
	return n;
}
