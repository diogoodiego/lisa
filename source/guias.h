// Guias de desenho: simetria, grade (quadrada e isometrica) e perspectiva
// assistida. So contas, sem GPU nem entrada, para testar no PC.
//
// As guias sao do desenho: vao no arquivo (formato.h) quando ha alguma ligada.

#pragma once
#include <math.h>
#include <string.h>

#include "vetor.h"

#define SYM_MAX   12
#define PERSP_MAX 3
#define SNAP_PX   4.0f
#define GRID_MIN  4
#define GRID_MAX  64

enum { SYM_OFF, SYM_VERT, SYM_HORZ, SYM_QUAD, SYM_RADIAL, SYM_N };
enum { GRID_OFF, GRID_SQUARE, GRID_ISO, GRID_N };

typedef struct {
	u8    sym, sectors;       // setores: so na radial, 2 a 12
	u8    live;               // copias vetoriais seguem o original
	u8    grid, spacing;      // px
	u8    snap;               // nos encaixam nos cruzamentos
	u8    persp, assist;      // pontos de fuga (0 a 3) e traco assistido
	u8    laid;               // para quantos pontos eles foram arrumados
	float cx, cy;             // centro da simetria
	float vx[PERSP_MAX], vy[PERSP_MAX];
} Guides;

static Guides guides;

static void guidesReset(Guides *g, int w, int h)
{
	memset(g, 0, sizeof *g);
	g->sectors = 6;
	g->live = 1;
	g->spacing = 16;
	g->assist = 1;
	g->cx = w / 2.0f;
	g->cy = h / 2.0f;
}

// Ha o que gravar com o desenho?
static bool guidesAny(const Guides *g)
{
	return g->sym || g->grid || g->persp || g->laid;
}

// Muda o numero de pontos de fuga; um numero diferente do ultimo arrumado volta
// os pontos para o lugar de partida.
static void guidesSetPersp(Guides *g, int n, int w, int h)
{
	g->persp = n;
	if (!n || n == g->laid) return;
	g->laid = n;
	float hor = h * 0.4f;
	g->vx[0] = n == 1 ? w * 0.5f : -w * 0.4f;
	g->vy[0] = hor;
	g->vx[1] = w * 1.4f;
	g->vy[1] = hor;
	g->vx[2] = w * 0.5f;
	g->vy[2] = h * 2.2f;
}

// ---------------------------------------------------------------- simetria

// As transformacoes de cada copia; a primeira e sempre a identidade.
static int symBuild(const Guides *g, Aff *t)
{
	float cx = g->cx, cy = g->cy;
	Aff flipX = { -1, 0, 0, 1, 2 * cx, 0 }, flipY = { 1, 0, 0, -1, 0, 2 * cy };
	t[0] = affIdentity();
	switch (g->sym) {
	case SYM_VERT: t[1] = flipX; return 2;
	case SYM_HORZ: t[1] = flipY; return 2;
	case SYM_QUAD:
		t[1] = flipX;
		t[2] = flipY;
		t[3] = affMul(flipX, flipY);
		return 4;
	case SYM_RADIAL: {
		int n = g->sectors < 2 ? 2 : g->sectors > SYM_MAX ? SYM_MAX : g->sectors;
		for (int k = 1; k < n; k++) {
			float a = 6.2831853f * k / n, c = cosf(a), s = sinf(a);
			t[k] = (Aff){ c, -s, s, c, cx - c * cx + s * cy, cy - s * cx - c * cy };
		}
		return n;
	}
	}
	return 1;
}

// ------------------------------------------------------------------- grade

// O cruzamento mais perto de (x, y).
static void gridNearest(const Guides *g, float x, float y, float *ox, float *oy)
{
	float s = g->spacing < GRID_MIN ? GRID_MIN : g->spacing;
	if (g->grid != GRID_ISO) {
		*ox = floorf(x / s + 0.5f) * s;
		*oy = floorf(y / s + 0.5f) * s;
		return;
	}
	// rede triangular de lado s: verticais e as duas diagonais de 30 graus
	float step = s * 0.8660254f, best = 1e30f;
	int   at = (int)floorf(x / step);
	for (int i = at - 1; i <= at + 2; i++) {
		float px = i * step, shift = i * s * 0.5f;
		float py = floorf((y - shift) / s + 0.5f) * s + shift;
		float d = (px - x) * (px - x) + (py - y) * (py - y);
		if (d < best) { best = d; *ox = px; *oy = py; }
	}
}

// Com o encaixe ligado, leva (x, y) ao cruzamento se estiver a ate SNAP_PX.
static bool guideSnap(const Guides *g, float *x, float *y)
{
	if (!g->grid || !g->snap) return false;
	float px = *x, py = *y;
	gridNearest(g, *x, *y, &px, &py);
	if ((px - *x) * (px - *x) + (py - *y) * (py - *y) > SNAP_PX * SNAP_PX) return false;
	*x = px; *y = py;
	return true;
}

// Encaixa os nos (so a posicao; as alcas sao relativas).
static void guideSnapNodes(const Guides *g, Path *p)
{
	for (int i = 0; i < p->count; i++) {
		float x = (float)p->n[i].x / SUB, y = (float)p->n[i].y / SUB;
		if (guideSnap(g, &x, &y)) {
			p->n[i].x = clamp16(x * SUB);
			p->n[i].y = clamp16(y * SUB);
		}
	}
}

// ------------------------------------------------------------- perspectiva
//
// Nos primeiros px do traco escolhe, entre as retas que passam pelo ponto de
// partida (rumo a cada ponto de fuga, horizontal e vertical), a mais parecida
// com o gesto; dai em diante o traco e projetado nela.

static struct {
	bool  locked;
	float x0, y0, dx, dy;
} assist;

static void assistStart(float x, float y)
{
	assist.locked = false;
	assist.x0 = x; assist.y0 = y;
}

// false enquanto a caneta nao andou `reach`; depois (x, y) cai na reta.
static bool assistPush(const Guides *g, float reach, float *x, float *y)
{
	float mx = *x - assist.x0, my = *y - assist.y0;
	if (!assist.locked) {
		float len = sqrtf(mx * mx + my * my);
		if (len < reach) return false;
		float best = -1;
		for (int i = 0; i < g->persp + 2; i++) {
			float dx = i == g->persp ? 1 : 0, dy = i == g->persp + 1 ? 1 : 0;
			if (i < g->persp) {
				dx = g->vx[i] - assist.x0;
				dy = g->vy[i] - assist.y0;
				float l = sqrtf(dx * dx + dy * dy);
				if (l < 0.5f) continue;
				dx /= l; dy /= l;
			}
			float like = fabsf(dx * mx + dy * my) / len;
			if (like > best) { best = like; assist.dx = dx; assist.dy = dy; }
		}
		assist.locked = true;
	}
	float t = mx * assist.dx + my * assist.dy;
	*x = assist.x0 + assist.dx * t;
	*y = assist.y0 + assist.dy * t;
	return true;
}
