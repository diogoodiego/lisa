// O que as ferramentas de construcao fazem no desenho: por caminhos com as
// copias da simetria (agrupadas) e manter o espelho ao vivo enquanto se editam
// os nos. Sem GPU, para testar no PC.

#pragma once
#include "doc.h"
#include "guias.h"

// Um numero de grupo que a camada ainda nao usa; 0 se acabaram.
static int groupFree(const Layer *L)
{
	bool used[32] = { false };
	for (int i = 0; i < L->paths; i++) used[L->path[i].group] = true;
	for (int id = 1; id < 32; id++)
		if (!used[id]) return id;
	return 0;
}

// Poe `p` no fim da camada vetorial, seguido das copias das `n` transformacoes,
// tudo num grupo. A camada fica dona dos nos. Se as copias nao couberem entra
// so o original. Devolve quantos caminhos entraram.
static int addMirrored(Layer *L, Path *p, const Aff *sym, int n, int mode, bool live)
{
	if (L->paths >= PATHS_MAX) { pathFree(p); return 0; }
	for (int i = L->paths; i < L->pathsHi; i++) pathFree(&L->path[i]);
	L->pathsHi = L->paths;                      // o refazer pendente morre aqui
	if (n < 1 || L->paths + n > PATHS_MAX) n = 1;
	int id = n > 1 ? groupFree(L) : 0;
	int at = L->paths;
	p->group = id;
	p->mirror = n > 1 && live && id ? MIRROR(mode, n, 0) : 0;
	L->path[at] = *p;
	int added = 1;
	for (int k = 1; k < n; k++, added++) {
		Path *q = &L->path[at + k];
		if (!pathMapped(q, &L->path[at], &sym[k])) break;
		if (q->mirror) q->mirror = MIRROR(mode, n, k);
	}
	if (added < n)                              // sem memoria: conjunto partido
		for (int k = 0; k < added; k++) L->path[at + k].mirror = 0;
	L->paths = L->pathsHi = at + added;
	return added;
}

// ---------------------------------------------------------- espelho ao vivo
//
// Um conjunto e vivo enquanto os membros continuam sendo copias exatas uns dos
// outros. O centro sai da propria geometria, entao mover, girar ou escalar o
// grupo inteiro nao o quebra sem motivo.

typedef struct {
	int head, n;              // n = 0: nada ao vivo
	Aff t[SYM_MAX];
} Mirror;

#define MIRROR_TOL 4          // 1/8 px de folga pelo arredondamento

static bool mirrorFind(const Layer *L, int i, Mirror *m)
{
	m->n = 0;
	if (i < 0 || i >= L->paths || !L->path[i].mirror) return false;
	int mode = MIRROR_MODE(L->path[i].mirror), n = MIRROR_N(L->path[i].mirror);
	int head = i - MIRROR_K(L->path[i].mirror);
	if (n < 2 || n > SYM_MAX || head < 0 || head + n > L->paths) return false;
	const Path *o = &L->path[head];
	for (int k = 0; k < n; k++) {
		const Path *q = &L->path[head + k];
		if (q->mirror != MIRROR(mode, n, k) || !q->group || q->group != o->group ||
		    q->count != o->count || !q->count) return false;
	}

	// o centro, pelo primeiro no de cada copia
	Guides g;
	memset(&g, 0, sizeof g);
	g.sym = mode;
	g.sectors = n;
	float x0 = (float)o->n[0].x / SUB, y0 = (float)o->n[0].y / SUB;
	float x1 = (float)L->path[head + 1].n[0].x / SUB, y1 = (float)L->path[head + 1].n[0].y / SUB;
	g.cx = (x0 + x1) / 2;
	g.cy = (y0 + y1) / 2;
	if (mode == SYM_QUAD) {
		if (n != 4) return false;
		g.cy = (y0 + (float)L->path[head + 2].n[0].y / SUB) / 2;
	} else if (mode == SYM_RADIAL) {
		g.cx = g.cy = 0;
		for (int k = 0; k < n; k++) {
			g.cx += (float)L->path[head + k].n[0].x / SUB / n;
			g.cy += (float)L->path[head + k].n[0].y / SUB / n;
		}
	}
	if (symBuild(&g, m->t) != n) return false;

	for (int k = 1; k < n; k++)
		for (int j = 0; j < o->count; j++) {
			Node want;
			nodesMap(&want, &o->n[j], 1, &m->t[k]);
			const Node *got = &L->path[head + k].n[j];
			if (abs(want.x - got->x) > MIRROR_TOL || abs(want.y - got->y) > MIRROR_TOL ||
			    abs(want.ix - got->ix) > MIRROR_TOL || abs(want.iy - got->iy) > MIRROR_TOL ||
			    abs(want.ox - got->ox) > MIRROR_TOL || abs(want.oy - got->oy) > MIRROR_TOL) return false;
		}
	m->head = head;
	m->n = n;
	return true;
}

static bool mirrorHas(const Mirror *m, int i)
{
	return m->n && i >= m->head && i < m->head + m->n;
}

// O membro `src` foi editado: refaz os outros a partir dele.
static void mirrorSync(Layer *L, const Mirror *m, int src)
{
	if (!mirrorHas(m, src)) return;
	const Path *s = &L->path[src];
	Aff back = affInv(m->t[src - m->head]);
	for (int k = 0; k < m->n; k++) {
		Path *q = &L->path[m->head + k];
		if (q == s) continue;
		if (q->count != s->count) {              // no inserido ou apagado
			Node *nn = (Node *)realloc(q->n, sizeof(Node) * s->count);
			if (!nn) continue;
			q->n = nn;
			q->count = s->count;
		}
		Aff to = affMul(m->t[k], back);
		nodesMap(q->n, s->n, s->count, &to);
		q->closed = s->closed;
		q->filled = s->filled;
	}
}
