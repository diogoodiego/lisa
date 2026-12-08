// Composicao na CPU: a mesma conta serve a tela, o PNG, o time-lapse e o
// conta-gotas, para o arquivo nunca divergir do que se ve.
//
// Os pixels sao RGBA8 com alfa reto (r no byte alto). So existe o modo normal;
// os outros modos entram aqui na fase 1.

#pragma once
#include "doc.h"

// Uma camada sobre um fundo opaco. Com opacidade 255 e a conta de sempre.
static inline void overOpaque(u32 s, u32 op, u32 *r, u32 *g, u32 *b)
{
	u32 sa = s & 0xFF;
	if (op != 255) sa = sa * op / 255;
	if (!sa) return;
	u32 ia = 255 - sa;
	*r = (((s >> 24) & 0xFF) * sa + *r * ia) / 255;
	*g = (((s >> 16) & 0xFF) * sa + *g * ia) / 255;
	*b = (((s >>  8) & 0xFF) * sa + *b * ia) / 255;
}

// A cor que se ve no pixel `at`: as camadas visiveis sobre o papel branco.
static u32 composePaper(size_t at)
{
	u32 r = 255, g = 255, b = 255;
	for (int i = 0; i < doc.n; i++)
		if (!layer[i].hidden) overOpaque(layer[i].px[at], layer[i].opacity, &r, &g, &b);
	return (r << 16) | (g << 8) | b;
}

static u32 pickColor(int x, int y)
{
	return composePaper((size_t)y * CANVAS_W + x);
}

// O desenho achatado, em bytes R,G,B,A, como o PNG quer.
static void flatten(u8 *flat)
{
	size_t n = (size_t)CANVAS_W * CANVAS_H;
	for (size_t i = 0; i < n; i++) {
		u32 c = composePaper(i);
		u8 *d = flat + i * 4;
		d[0] = c >> 16; d[1] = c >> 8; d[2] = c; d[3] = 255;
	}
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

static bool layerSeen(int i)
{
	return !layer[i].hidden && layer[i].opacity;
}

static bool runSeen(int from, int to)
{
	for (int i = from; i < to; i++)
		if (layerSeen(i)) return true;
	return false;
}

// Junta as camadas [from, to) sobre transparente.
static void composeRun(u32 *dst, int from, int to)
{
	size_t n = (size_t)CANVAS_W * CANVAS_H;
	memset(dst, 0, n * 4);
	for (int i = from; i < to; i++) {
		if (!layerSeen(i)) continue;
		const u32 *s = layer[i].px;
		u32 op = layer[i].opacity;
		for (size_t k = 0; k < n; k++)
			if (s[k] & 0xFF) dst[k] = overStraight(dst[k], s[k], op);
	}
}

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
