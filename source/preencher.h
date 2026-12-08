// A conta do balde: o que parece com o pixel tocado, sem passar por frestas de
// ate `gap` px, esticado `grow` px para entrar embaixo da borda suave da linha.
// Sem tela, para ser testado no PC.

#pragma once
#include "area.h"

#define GAP_MAX  4
#define GROW_MAX 2

// Alarga o que e 255 em `m` por `r` px (quadrado). `tmp` e do mesmo tamanho.
static void dilate(u8 *m, u8 *tmp, int w, int h, int r)
{
	if (r <= 0) return;
	for (int y = 0; y < h; y++) {
		const u8 *s = m + (size_t)y * w;
		u8 *d = tmp + (size_t)y * w;
		for (int x = 0; x < w; x++) {
			int a = x - r < 0 ? 0 : x - r, b = x + r >= w ? w - 1 : x + r;
			u8 v = 0;
			while (a <= b) v |= s[a++];
			d[x] = v;
		}
	}
	for (int y = 0; y < h; y++) {
		int a = y - r < 0 ? 0 : y - r, b = y + r >= h ? h - 1 : y + r;
		for (int x = 0; x < w; x++) {
			u8 v = 0;
			for (int j = a; j <= b; j++) v |= tmp[(size_t)j * w + x];
			m[(size_t)y * w + x] = v;
		}
	}
}

// Marca em `out` (0 ou 255) a regiao a pintar a partir de (x, y) de `ref`.
// false se faltar memoria.
static bool fillRegion(u8 *out, const u32 *ref, int x, int y, int tol, int gap, int grow)
{
	int w = CANVAS_W, h = CANVAS_H;
	size_t n = (size_t)w * h;
	memset(out, 0, n);
	if (x < 0 || y < 0 || x >= w || y >= h) return true;

	u8  *wall = (u8 *)malloc(n), *tmp = (u8 *)malloc(n);
	u32 *map = (u32 *)calloc(n, 4), *stack = (u32 *)malloc(n * 4);
	bool ok = wall && tmp && map && stack;
	if (ok) {
		u32 seed = ref[(size_t)y * w + x];
		for (size_t i = 0; i < n; i++) wall[i] = colorDist(ref[i], seed) <= tol ? 0 : 255;
		memcpy(out, wall, n);
		dilate(out, tmp, w, h, gap);                 // as barreiras engordam
		if (out[(size_t)y * w + x]) {                // tocou na fresta: sem fechar
			memcpy(out, wall, n);
			gap = 0;
		}
		for (size_t i = 0; i < n; i++) map[i] = out[i] ? 0xFFFFFFFFu : 0;
		areaFlood(out, map, x, y, 0, true, stack);
		if (gap) {                                   // devolve o que a barreira tomou
			dilate(out, tmp, w, h, gap);
			for (size_t i = 0; i < n; i++)
				if (wall[i]) out[i] = 0;
		}
		dilate(out, tmp, w, h, grow);
	}
	free(wall); free(tmp); free(map); free(stack);
	return ok;
}

// Pinta a regiao sobre `before` (a camada antes), na selecao e respeitando o
// alfa bloqueado, e escreve na camada ativa.
static void fillPaint(const u32 *before, const u8 *region, u32 rgb, int op)
{
	size_t n = (size_t)CANVAS_W * CANVAS_H;
	bool lock = layer[active].alphaLock;
	for (size_t i = 0; i < n; i++) {
		u32 d = before[i], a = region[i] ? (u32)op * areaAt(i) / 255 : 0;
		if (!a)        canvas[i] = d;
		else if (!lock) canvas[i] = overStraight(d, (rgb << 8) | 0xFF, a);
		else if (d & 0xFF) canvas[i] = (overStraight(d | 0xFF, (rgb << 8) | 0xFF, a) & ~0xFFu) | (d & 0xFF);
		else           canvas[i] = d;
	}
	layer[active].thumbDirty = true;
	docDirtyAll();
}
