// A vista ampliada em alta definicao: o que e curva e redesenhado na resolucao da
// tela, com o mesmo motor de pincel; o que e pixel continua pixel. Opacidade,
// mascara, recorte e modos valem como na composicao comum. Sai aos poucos, um
// caminho por passo, para nao travar o app. Sem GPU, para ser testado no PC.

#pragma once
#include <math.h>
#include <string.h>

#include "doc.h"
#include "compor.h"
#include "tinta.h"

typedef struct {
	float x, y, s;            // a janela: o canto, no canvas, e o zoom
	int   layer, path;        // onde parou
	bool  open;               // a camada da vez ja foi comecada
	u32  *out, *tmp, *base;   // do tamanho do canvas; base: quem e recortada
} Sharp;

// Ha curva a vista para redesenhar?
static bool sharpWanted(void)
{
	for (int i = 0; i < doc.n; i++)
		if (layer[i].kind == LK_VECTOR && layer[i].paths && layerSeen(i)) return true;
	return false;
}

static void sharpStart(Sharp *h, float x, float y, float s)
{
	h->x = x; h->y = y; h->s = s;
	h->layer = h->path = 0;
	h->open = false;
	for (size_t k = 0; k < (size_t)CANVAS_W * CANVAS_H; k++) h->out[k] = 0xFFFFFFFFu;
}

// Onde o pixel `i` da janela cai no canvas, como a GPU amplia: sem interpolar.
static inline int sharpAt(float from, float s, int i, int limit)
{
	int v = (int)(from + (i + 0.5f) / s);
	return v < 0 ? 0 : v >= limit ? limit - 1 : v;
}

// A figura aparece na janela?
static bool sharpHits(const Sharp *h, const Path *p, int len)
{
	const Brush *b = pathBrush(p);
	float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f, wide = p->width;
	for (int i = 0; i < len; i++) {
		float a, c, d, e;
		if (p[i].count < 2) continue;
		pathBBox(&p[i], &a, &c, &d, &e);
		x0 = fminf(x0, a); y0 = fminf(y0, c);
		x1 = fmaxf(x1, d); y1 = fmaxf(y1, e);
		wide = fmaxf(wide, pathMaxWidth(&p[i]));
	}
	float m = wide * (0.75f + 2 * b->scatter / 100.0f) + 2;      // o que passa da curva
	return x1 + m >= h->x && x0 - m <= h->x + CANVAS_W / h->s &&
	       y1 + m >= h->y && y0 - m <= h->y + CANVAS_H / h->s;
}

// Junta a camada, ja na resolucao da janela em `tmp`, ao que esta embaixo.
static void sharpJoin(Sharp *h, int i)
{
	const Layer *L = &layer[i];
	int clip = clipBase(i);
	bool cuts = clipTop(i) > i + 1;
	for (int y = 0; y < CANVAS_H; y++) {
		int sy = sharpAt(h->y, h->s, y, CANVAS_H);
		for (int x = 0; x < CANVAS_W; x++) {
			size_t k = (size_t)y * CANVAS_W + x;
			u32 c = h->tmp[k], a = c & 0xFF;
			if (a && L->mask)
				a = a * L->mask[(size_t)sy * CANVAS_W + sharpAt(h->x, h->s, x, CANVAS_W)] / 255;
			if (a && L->opacity != 255) a = a * L->opacity / 255;
			if (cuts) h->base[k] = a;
			if (a && clip >= 0) a = a * h->base[k] / 255;
			if (a) h->out[k] = blendOver(h->out[k], c, a, L->blend);
		}
	}
}

// Um pouco do trabalho. true quando `out` esta pronto.
static bool sharpStep(Sharp *h)
{
	while (h->layer < doc.n && !layerSeen(h->layer)) h->layer++;
	if (h->layer >= doc.n) return true;
	int i = h->layer;
	const Layer *L = &layer[i];
	if (!h->open) {
		h->open = true;
		h->path = 0;
		if (L->kind == LK_VECTOR) {
			memset(h->tmp, 0, (size_t)CANVAS_W * CANVAS_H * 4);
		} else {
			for (int y = 0; y < CANVAS_H; y++) {
				const u32 *from = L->px + (size_t)sharpAt(h->y, h->s, y, CANVAS_H) * CANVAS_W;
				u32 *to = h->tmp + (size_t)y * CANVAS_W;
				for (int x = 0; x < CANVAS_W; x++) to[x] = from[sharpAt(h->x, h->s, x, CANVAS_W)];
			}
		}
	}
	while (L->kind == LK_VECTOR && h->path < L->paths) {
		int at = h->path, len = runLen(L->path, L->paths, at);
		h->path += len;
		if (!sharpHits(h, &L->path[at], len)) continue;
		bakeRunZoomed(i, &L->path[at], len, h->tmp, h->x, h->y, h->s);
		return false;
	}
	sharpJoin(h, i);
	h->layer++;
	h->open = false;
	return h->layer >= doc.n;
}
