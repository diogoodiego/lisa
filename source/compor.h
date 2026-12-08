// Composicao na CPU: a mesma conta serve a tela, o PNG, o time-lapse e o
// conta-gotas, para o arquivo nunca divergir do que se ve.
//
// Os pixels sao RGBA8 com alfa reto (r no byte alto). O alfa com que um pixel
// entra e o dele vezes a mascara, a opacidade e, numa camada recortada, o da
// base do recorte. Os modos de mesclagem seguem a definicao do CSS.

#pragma once
#include <math.h>

#include "doc.h"

// ------------------------------------------------------------------ modos

// Luz suave precisa de uma raiz por canal: sai de uma tabela.
static int softD(int b)
{
	static u8   t[256];
	static bool ready;
	if (!ready) {
		for (int i = 0; i < 256; i++) {
			float c = i / 255.0f;
			float d = c <= 0.25f ? ((16 * c - 12) * c + 4) * c : sqrtf(c);
			t[i] = (u8)(d * 255 + 0.5f);
		}
		ready = true;
	}
	return t[b];
}

// Um canal: `b` e o fundo, `s` a tinta.
static inline int blendChannel(int mode, int b, int s)
{
	switch (mode) {
	case BL_MULTIPLY: return b * s / 255;
	case BL_SCREEN:   return b + s - b * s / 255;
	case BL_OVERLAY:  return b < 128 ? 2 * b * s / 255 : 255 - 2 * (255 - b) * (255 - s) / 255;
	case BL_DARKEN:   return b < s ? b : s;
	case BL_LIGHTEN:  return b > s ? b : s;
	case BL_ADD:      return b + s > 255 ? 255 : b + s;
	case BL_DIFF:     return b > s ? b - s : s - b;
	case BL_SOFT:
		return s < 128 ? b - (255 - 2 * s) * b * (255 - b) / 65025
		               : b + (2 * s - 255) * (softD(b) - b) / 255;
	case BL_HARD:     return s < 128 ? 2 * b * s / 255 : 255 - 2 * (255 - b) * (255 - s) / 255;
	case BL_BURN:
		if (b == 255) return 255;
		if (!s) return 0;
		return (255 - b) * 255 / s > 255 ? 0 : 255 - (255 - b) * 255 / s;
	case BL_DODGE:
		if (!b) return 0;
		if (s == 255) return 255;
		return b * 255 / (255 - s) > 255 ? 255 : b * 255 / (255 - s);
	default:          return s;
	}
}

static int lumOf(const int c[3]) { return (30 * c[0] + 59 * c[1] + 11 * c[2]) / 100; }

static int min3(const int c[3]) { int m = c[0] < c[1] ? c[0] : c[1]; return m < c[2] ? m : c[2]; }
static int max3(const int c[3]) { int m = c[0] > c[1] ? c[0] : c[1]; return m > c[2] ? m : c[2]; }

// Da a `c` o brilho `l`, puxando para o cinza o que sair da faixa.
static void setLum(int c[3], int l)
{
	int d = l - lumOf(c);
	for (int i = 0; i < 3; i++) c[i] += d;
	int n = min3(c), x = max3(c);
	for (int i = 0; i < 3; i++) {
		if (n < 0 && l > n)   c[i] = l + (c[i] - l) * l / (l - n);
		if (x > 255 && x > l) c[i] = l + (c[i] - l) * (255 - l) / (x - l);
		c[i] = c[i] < 0 ? 0 : c[i] > 255 ? 255 : c[i];
	}
}

// Da a `c` a saturacao `s`, sem mudar a ordem dos canais.
static void setSat(int c[3], int s)
{
	int hi = 0, lo = 0;
	for (int i = 1; i < 3; i++) {
		if (c[i] > c[hi]) hi = i;
		if (c[i] < c[lo]) lo = i;
	}
	if (c[hi] == c[lo]) { c[0] = c[1] = c[2] = 0; return; }
	int mid = 3 - hi - lo;
	c[mid] = (c[mid] - c[lo]) * s / (c[hi] - c[lo]);
	c[hi] = s;
	c[lo] = 0;
}

// A cor (0xRRGGBB00) da tinta `s` sobre o fundo `d`, no modo dado.
static u32 blendRGB(int mode, u32 d, u32 s)
{
	int b[3] = { d >> 24, (d >> 16) & 0xFF, (d >> 8) & 0xFF };
	int c[3] = { s >> 24, (s >> 16) & 0xFF, (s >> 8) & 0xFF };
	int o[3];
	if (mode < BL_HUE) {
		for (int i = 0; i < 3; i++) o[i] = blendChannel(mode, b[i], c[i]);
	} else if (mode == BL_HUE || mode == BL_SAT) {
		const int *from = mode == BL_HUE ? c : b, *sat = mode == BL_HUE ? b : c;
		for (int i = 0; i < 3; i++) o[i] = from[i];
		setSat(o, max3(sat) - min3(sat));
		setLum(o, lumOf(b));
	} else {
		for (int i = 0; i < 3; i++) o[i] = mode == BL_COLOR ? c[i] : b[i];
		setLum(o, lumOf(mode == BL_COLOR ? b : c));
	}
	return ((u32)o[0] << 24) | ((u32)o[1] << 16) | ((u32)o[2] << 8);
}

// `s` sobre `d`, os dois com alfa reto.
static inline u32 overStraight(u32 d, u32 s, u32 op)
{
	u32 sa = s & 0xFF;
	if (op != 255) sa = sa * op / 255;
	if (!sa) return d;
	u32 da = d & 0xFF;
	if (sa == 255 || !da) return (s & ~0xFFu) | sa;
	u32 keep = da * (255 - sa) / 255, out = sa + keep;
	u32 r = (((s >> 24) & 0xFF) * sa + ((d >> 24) & 0xFF) * keep) / out;
	u32 g = (((s >> 16) & 0xFF) * sa + ((d >> 16) & 0xFF) * keep) / out;
	u32 b = (((s >>  8) & 0xFF) * sa + ((d >>  8) & 0xFF) * keep) / out;
	return (r << 24) | (g << 16) | (b << 8) | out;
}

// A tinta `s`, entrando com o alfa `a`, sobre `d`. Onde o fundo e
// transparente o modo nao tem o que mesclar e a tinta passa como e.
static inline u32 blendOver(u32 d, u32 s, u32 a, int mode)
{
	if (!a) return d;
	s = (s & ~0xFFu) | a;
	u32 da = d & 0xFF;
	if (mode && da) {
		u32 m = blendRGB(mode, d, s), out = a;
		for (int sh = 8; sh < 32; sh += 8)
			out |= ((((s >> sh) & 0xFF) * (255 - da) + ((m >> sh) & 0xFF) * da) / 255) << sh;
		s = out;
	}
	return overStraight(d, s, 255);
}

// ---------------------------------------------------------------- recorte

// A camada que recorta `i`: a primeira sem recorte abaixo. -1 se nenhuma. As de
// referencia nao sao do desenho: o recorte passa por elas.
static int clipBase(int i)
{
	if (i == 0 || !layer[i].clip || layer[i].kind == LK_REF) return -1;
	int j = i - 1;
	while (j > 0 && (layer[j].clip || layer[j].kind == LK_REF)) j--;
	return layer[j].kind == LK_REF ? -1 : j;
}

// Uma depois da ultima recortada por `i` (i + 1 se nao recorta nenhuma).
static int clipTop(int i)
{
	int j = i + 1, end = i + 1;
	if (clipBase(i) < 0 && layer[i].kind != LK_REF)
		for (; j < doc.n && (layer[j].clip || layer[j].kind == LK_REF); j++)
			if (layer[j].clip) end = j + 1;
	return end;
}

// Aparece? Recortada some junto com a base.
static bool layerSeen(int i)
{
	if (layer[i].hidden || !layer[i].opacity) return false;
	int b = clipBase(i);
	return b < 0 || (!layer[b].hidden && layer[b].opacity);
}

static bool runSeen(int from, int to)
{
	for (int i = from; i < to; i++)
		if (layerSeen(i)) return true;
	return false;
}

// Algum modo fora do normal a vista?
static bool anyBlend(void)
{
	for (int i = 0; i < doc.n; i++)
		if (layer[i].blend && layerSeen(i)) return true;
	return false;
}

// O alfa do pixel `k` pela propria camada: pixel, mascara e opacidade.
static inline u32 ownAlpha(const Layer *L, size_t k)
{
	u32 a = L->px[k] & 0xFF;
	if (a && L->mask) a = a * L->mask[k] / 255;
	if (a && L->opacity != 255) a = a * L->opacity / 255;
	return a;
}

// O alfa com que ele entra na composicao, com o recorte de `base`.
static inline u32 layerAlpha(int i, int base, size_t k)
{
	u32 a = ownAlpha(&layer[i], k);
	if (a && base >= 0) a = a * ownAlpha(&layer[base], k) / 255;
	return a;
}

// ------------------------------------------------------------- composicao

// Compoe as camadas [from, to) no retangulo dado de `dst`, partindo de `under`
// ou, sem ele, do papel branco ou do transparente. Com `art`, so o desenho: as
// camadas de referencia ficam de fora.
static void composeLayers(u32 *dst, const u32 *under, bool paper, int from, int to,
                          int x0, int y0, int x1, int y1, bool art)
{
	size_t w = CANVAS_W;
	for (int y = y0; y < y1; y++) {
		u32 *d = dst + y * w;
		if (under) memcpy(d + x0, under + y * w + x0, (size_t)(x1 - x0) * 4);
		else for (int x = x0; x < x1; x++) d[x] = paper ? 0xFFFFFFFFu : 0;
	}
	for (int i = from; i < to; i++) {
		if (!layerSeen(i) || (art && layer[i].kind == LK_REF)) continue;
		const u32 *s = layer[i].px;
		int base = clipBase(i), mode = layer[i].blend;
		for (int y = y0; y < y1; y++) {
			for (size_t k = y * w + x0, end = y * w + x1; k < end; k++)
				if (s[k] & 0xFF) dst[k] = blendOver(dst[k], s[k], layerAlpha(i, base, k), mode);
		}
	}
}

// O que se ve na tela, com as referencias.
static void composeRect(u32 *dst, const u32 *under, bool paper, int from, int to,
                        int x0, int y0, int x1, int y1)
{
	composeLayers(dst, under, paper, from, to, x0, y0, x1, y1, false);
}

// O desenho inteiro sobre o papel, sem as referencias: o que o balde e a
// varinha leem.
static void composeArt(u32 *dst)
{
	composeLayers(dst, NULL, true, 0, doc.n, 0, 0, CANVAS_W, CANVAS_H, true);
}

// Junta as camadas [from, to) sobre transparente.
static void composeRun(u32 *dst, int from, int to)
{
	composeRect(dst, NULL, false, from, to, 0, 0, CANVAS_W, CANVAS_H);
}

// A cor que se ve no pixel `at`: as camadas visiveis sobre o papel branco.
static u32 composePaper(size_t at)
{
	u32 c = 0xFFFFFFFFu;
	for (int i = 0; i < doc.n; i++)
		if (layerSeen(i))
			c = blendOver(c, layer[i].px[at], layerAlpha(i, clipBase(i), at), layer[i].blend);
	return c >> 8;
}

// As camadas visiveis no pixel `at`, sem o papel: o que o borrar le. A
// referencia nao e tinta.
static u32 composeClear(size_t at)
{
	u32 c = 0;
	for (int i = 0; i < doc.n; i++)
		if (layerSeen(i) && layer[i].kind != LK_REF)
			c = blendOver(c, layer[i].px[at], layerAlpha(i, clipBase(i), at), layer[i].blend);
	return c;
}

static u32 pickColor(int x, int y)
{
	return composePaper((size_t)y * CANVAS_W + x);
}

// O desenho achatado, em bytes R,G,B,A, como o PNG quer. Sem as referencias:
// elas nao saem no PNG nem no time-lapse.
static void flatten(u8 *flat)
{
	u32 *p = (u32 *)flat;
	composeArt(p);
	size_t n = (size_t)CANVAS_W * CANVAS_H;
	for (size_t i = 0; i < n; i++) {
		u32 c = p[i];
		u8 *d = flat + i * 4;
		d[0] = c >> 24; d[1] = c >> 16; d[2] = c >> 8; d[3] = 255;
	}
}

// ------------------------------------------------------------- miniaturas

// Miniatura tw x th: media de cada bloco, pesada pelo alfa para a cor de um
// pixel transparente nao sujar a vizinha.
static void thumbMake(u32 *dst, int stride, int tw, int th, const u32 *src, int w, int h)
{
	for (int y = 0; y < th; y++) {
		int y0 = y * h / th, y1 = (y + 1) * h / th;
		if (y1 <= y0) y1 = y0 + 1;
		for (int x = 0; x < tw; x++) {
			int x0 = x * w / tw, x1 = (x + 1) * w / tw;
			if (x1 <= x0) x1 = x0 + 1;
			u32 r = 0, g = 0, b = 0, a = 0;
			for (int sy = y0; sy < y1; sy++)
				for (int sx = x0; sx < x1; sx++) {
					u32 s = src[(size_t)sy * w + sx], sa = s & 0xFF;
					r += ((s >> 24) & 0xFF) * sa;
					g += ((s >> 16) & 0xFF) * sa;
					b += ((s >>  8) & 0xFF) * sa;
					a += sa;
				}
			u32 n = (u32)(x1 - x0) * (y1 - y0);
			dst[(size_t)y * stride + x] =
				a ? ((r / a) << 24) | ((g / a) << 16) | ((b / a) << 8) | (a / n) : 0;
		}
	}
}

// A miniatura da mascara, em cinza.
static void thumbMask(u32 *dst, int stride, int tw, int th, const u8 *src, int w, int h)
{
	for (int y = 0; y < th; y++) {
		int y0 = y * h / th, y1 = (y + 1) * h / th;
		if (y1 <= y0) y1 = y0 + 1;
		for (int x = 0; x < tw; x++) {
			int x0 = x * w / tw, x1 = (x + 1) * w / tw;
			if (x1 <= x0) x1 = x0 + 1;
			u32 sum = 0;
			for (int sy = y0; sy < y1; sy++)
				for (int sx = x0; sx < x1; sx++) sum += src[(size_t)sy * w + sx];
			u32 v = sum / ((u32)(x1 - x0) * (y1 - y0));
			dst[(size_t)y * stride + x] = v * 0x01010100u | 0xFF;
		}
	}
}
