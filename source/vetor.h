// Caminho vetorial: Bezier cubico desde o primeiro arquivo gravado.
//
// Guardar polyline e converter depois custaria o mesmo ajuste de curva mais
// uma migracao de formato - e migrar desenho que alguem ja salvou e a pior
// divida possivel num app de desenho.
//
// Este arquivo e so matematica: nao conhece pincel, camada nem GPU.

#pragma once
#include <3ds.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define SUB       8      // coordenadas em 1/8 de pixel
#define NODE_MAX  256
#define SAMP_MAX  1024
#define RDP_TOL   1.5f   // px; e o botao de "suavizar" do usuario
#define CORNER_C  0.5f   // cos 60 graus: virada mais fechada vira quina

typedef struct {
	s16 x, y;        // posicao, em 1/8 px
	s16 ix, iy;      // alca de entrada, relativa ao no
	s16 ox, oy;      // alca de saida, relativa
	u8  smooth;      // alcas espelhadas
	u16 w;           // espessura em 1/256 da do caminho; 0 = igual a ela
} Node;

typedef struct {
	Node *n;
	u16   count;
	u8    width;     // px de canvas; nao escala com o caminho
	u32   rgba;
	bool  closed;
	bool  filled;    // so vale com closed
	u8    group;     // 0 = solto; mesmo numero = mesmo grupo, sempre vizinhos
	bool  locked;    // bloqueado: o toque no canvas passa por ele
	u8    brush;     // 0 = o simples; senao, um da tabela do documento
	u8    style;     // PS_*: como preencher
	u16   mirror;    // espelho ao vivo: modo, copias e qual (MIRROR); 0 = nao
} Path;

#define PS_NONZERO 1     // preenche pela regra da volta nao nula (texto)
#define PS_JOINED  2     // contorno da mesma figura do caminho anterior
#define PS_NOLINE  4     // sem contorno, preenchimento de borda suave

#define MIRROR(mode, n, k) ((u16)((mode) | ((n) << 3) | ((k) << 7)))
#define MIRROR_MODE(m) ((m) & 7)
#define MIRROR_N(m)    (((m) >> 3) & 15)
#define MIRROR_K(m)    (((m) >> 7) & 15)

// Uma figura e um caminho mais os contornos presos a ele, sempre vizinhos.
static int runHead(const Path *list, int i)
{
	while (i > 0 && (list[i].style & PS_JOINED)) i--;
	return i;
}

static int runLen(const Path *list, int n, int i)
{
	int k = 1;
	while (i + k < n && (list[i + k].style & PS_JOINED)) k++;
	return k;
}

// ------------------------------------------------- espessura por no
//
// Cada no guarda quanto ele e mais grosso ou fino que o caminho, entao mudar a
// espessura do elemento mantem a proporcao entre os nos. Entre dois nos a
// espessura varia em linha reta.

#define W_ONE   256
#define W_MIN   1
#define W_MAX   64

static float nodeWidth(const Path *p, int i)
{
	float v = p->n[i].w ? p->width * (float)p->n[i].w / W_ONE : p->width;
	return v < W_MIN ? W_MIN : v > W_MAX ? W_MAX : v;
}

static void nodeSetWidth(Path *p, int i, float px)
{
	if (px < W_MIN) px = W_MIN;
	if (px > W_MAX) px = W_MAX;
	int k = (int)lrintf(px * W_ONE / (p->width ? p->width : 1));
	if (k < 1) k = 1;
	if (k > 65535) k = 65535;
	p->n[i].w = k == W_ONE ? 0 : (u16)k;
}

static bool pathVariable(const Path *p)
{
	for (int i = 0; i < p->count; i++)
		if (p->n[i].w) return true;
	return false;
}

static float pathMaxWidth(const Path *p)
{
	if (!pathVariable(p)) return p->width;
	float m = 0;
	for (int i = 0; i < p->count; i++) m = fmaxf(m, nodeWidth(p, i));
	return m;
}

// Os quatro cantos que ligam dois circulos pelas tangentes (x,y de cada um):
// com os circulos nas pontas, a borda sai lisa. false se um ja contem o outro.
static bool taperQuad(float x0, float y0, float r0, float x1, float y1, float r1, float q[8])
{
	float dx = x1 - x0, dy = y1 - y0, len = sqrtf(dx * dx + dy * dy);
	if (len <= fabsf(r0 - r1) + 0.01f) return false;
	dx /= len; dy /= len;
	float s = (r0 - r1) / len, c = sqrtf(1 - s * s);
	float ax = -dy * c + dx * s, ay = dx * c + dy * s;      // lado esquerdo
	float bx =  dy * c + dx * s, by = -dx * c + dy * s;     // lado direito
	q[0] = x0 + ax * r0; q[1] = y0 + ay * r0;
	q[2] = x1 + ax * r1; q[3] = y1 + ay * r1;
	q[4] = x1 + bx * r1; q[5] = y1 + by * r1;
	q[6] = x0 + bx * r0; q[7] = y0 + by * r0;
	return true;
}

// ------------------------------------------------------------ geometria

// Distancia ao quadrado de (px,py) ao segmento a-b. Serve para o RDP agora e
// para escolher caminho no toque depois.
static float segDist2(float px, float py, float ax, float ay, float bx, float by)
{
	float dx = bx - ax, dy = by - ay;
	float l2 = dx * dx + dy * dy;
	float ex, ey;
	if (l2 < 1e-6f) {
		ex = px - ax; ey = py - ay;
	} else {
		float t = ((px - ax) * dx + (py - ay) * dy) / l2;
		if (t < 0.0f) t = 0.0f; else if (t > 1.0f) t = 1.0f;
		ex = px - (ax + t * dx); ey = py - (ay + t * dy);
	}
	return ex * ex + ey * ey;
}

// Quantos pedacos para achatar o segmento entre dois nos. A corda e um
// palpite barato do tamanho: curva mais longa, mais pedacos.
static int bezierSteps(const Node *a, const Node *b)
{
	float dx = (float)(b->x - a->x) / SUB, dy = (float)(b->y - a->y) / SUB;
	int   s  = (int)(sqrtf(dx * dx + dy * dy) / 3.0f);
	if (s < 4)  s = 4;
	if (s > 24) s = 24;
	return s;
}

static void bezierPoint(const Node *a, const Node *b, float t, float *ox, float *oy)
{
	float p0x = (float)a->x / SUB,              p0y = (float)a->y / SUB;
	float p1x = (float)(a->x + a->ox) / SUB,    p1y = (float)(a->y + a->oy) / SUB;
	float p2x = (float)(b->x + b->ix) / SUB,    p2y = (float)(b->y + b->iy) / SUB;
	float p3x = (float)b->x / SUB,              p3y = (float)b->y / SUB;
	float u = 1.0f - t;
	float w0 = u * u * u, w1 = 3 * u * u * t, w2 = 3 * u * t * t, w3 = t * t * t;
	*ox = w0 * p0x + w1 * p1x + w2 * p2x + w3 * p3x;
	*oy = w0 * p0y + w1 * p1y + w2 * p2y + w3 * p3y;
}

// -------------------------------------------------------------- captura

// Ramer-Douglas-Peucker. Recursivo: a profundidade e limitada pelo numero de
// amostras, que e limitado por SAMP_MAX.
static void rdp(const float *x, const float *y, int i0, int i1, float tol2, u8 *keep)
{
	if (i1 <= i0 + 1) return;
	int   worst = -1;
	float wd    = 0.0f;
	for (int i = i0 + 1; i < i1; i++) {
		float d = segDist2(x[i], y[i], x[i0], y[i0], x[i1], y[i1]);
		if (d > wd) { wd = d; worst = i; }
	}
	if (worst < 0 || wd <= tol2) return;
	keep[worst] = 1;
	rdp(x, y, i0, worst, tol2, keep);
	rdp(x, y, worst, i1, tol2, keep);
}

// Amostras do toque -> caminho Bezier. Dois passos de livro: decimar com RDP,
// depois tirar as alcas por Catmull-Rom. O ajuste de Schneider daria menos
// nos pela mesma forma, e sao ~150 linhas; fica para um comando "simplificar"
// se a contagem de nos incomodar.
static bool pathFit(Path *p, const float *x, const float *y, int n,
                    float tol, u8 width, u32 rgba)
{
	if (n < 2) return false;

	u8 keep[SAMP_MAX];
	memset(keep, 0, (size_t)n);
	keep[0] = keep[n - 1] = 1;
	rdp(x, y, 0, n - 1, tol * tol, keep);

	float kx[NODE_MAX], ky[NODE_MAX];
	int   m = 0;
	for (int i = 0; i < n && m < NODE_MAX; i++)
		if (keep[i]) { kx[m] = x[i]; ky[m] = y[i]; m++; }
	if (m < 2) return false;

	Node *nodes = (Node *)calloc(m, sizeof(Node));
	if (!nodes) return false;

	for (int i = 0; i < m; i++) {
		int   a = i > 0 ? i - 1 : 0, b = i < m - 1 ? i + 1 : m - 1;
		float tx = (kx[b] - kx[a]) / 6.0f, ty = (ky[b] - ky[a]) / 6.0f;

		bool corner = false;
		if (i > 0 && i < m - 1) {
			float ux = kx[i] - kx[a], uy = ky[i] - ky[a];
			float vx = kx[b] - kx[i], vy = ky[b] - ky[i];
			float lu = sqrtf(ux * ux + uy * uy), lv = sqrtf(vx * vx + vy * vy);
			if (lu > 0.001f && lv > 0.001f)
				corner = ((ux * vx + uy * vy) / (lu * lv)) < CORNER_C;
		}

		nodes[i].x = (s16)lrintf(kx[i] * SUB);
		nodes[i].y = (s16)lrintf(ky[i] * SUB);
		if (corner) {                       // quina fica quina
			nodes[i].ix = nodes[i].iy = nodes[i].ox = nodes[i].oy = 0;
			nodes[i].smooth = 0;
		} else {
			nodes[i].ox = (s16)lrintf(tx * SUB);
			nodes[i].oy = (s16)lrintf(ty * SUB);
			nodes[i].ix = -nodes[i].ox;
			nodes[i].iy = -nodes[i].oy;
			nodes[i].smooth = 1;
		}
	}

	p->n = nodes; p->count = (u16)m;
	p->width = width; p->rgba = rgba; p->closed = false;
	p->filled = false;
	p->group = 0;
	p->locked = false;
	p->brush = 0;
	p->style = 0;
	p->mirror = 0;
	return true;
}

static void pathFree(Path *p)
{
	free(p->n);
	p->n = NULL; p->count = 0;
}

// ------------------------------------------------------------ autoteste

static bool vetorSelfTest(void)
{
	float x[SAMP_MAX], y[SAMP_MAX];
	u8    keep[SAMP_MAX];

	// 1. reta: o RDP tem que deixar so as duas pontas
	for (int i = 0; i < 20; i++) { x[i] = i * 5.0f; y[i] = i * 2.0f; }
	memset(keep, 0, 20);
	keep[0] = keep[19] = 1;
	rdp(x, y, 0, 19, RDP_TOL * RDP_TOL, keep);
	int kept = 0;
	for (int i = 0; i < 20; i++) kept += keep[i];
	if (kept != 2) return false;

	// 2. tolerancia maior nunca pode guardar mais nos que a menor
	for (int i = 0; i < 60; i++) {
		x[i] = i * 2.0f;
		y[i] = 40.0f * sinf(i * 0.12f);
	}
	int prev = 1 << 30;
	for (float tol = 0.5f; tol <= 8.0f; tol *= 2.0f) {
		memset(keep, 0, 60);
		keep[0] = keep[59] = 1;
		rdp(x, y, 0, 59, tol * tol, keep);
		int k = 0;
		for (int i = 0; i < 60; i++) k += keep[i];
		if (k > prev) return false;
		prev = k;
	}

	// 3. a curva ajustada tem que seguir o que foi desenhado: nenhuma
	//    amostra pode ficar longe da polyline achatada
	Path p;
	if (!pathFit(&p, x, y, 60, RDP_TOL, 6, 0x000000)) return false;
	if (p.count < 3 || p.count > 60) { pathFree(&p); return false; }

	float worst = 0.0f;
	for (int i = 0; i < 60; i++) {
		float best = 1e9f, ax = 0, ay = 0;
		bool  first = true;
		for (int s = 0; s + 1 < p.count; s++) {
			int st = bezierSteps(&p.n[s], &p.n[s + 1]);
			for (int k = 0; k <= st; k++) {
				float bx, by;
				bezierPoint(&p.n[s], &p.n[s + 1], (float)k / st, &bx, &by);
				if (!first) {
					float d = segDist2(x[i], y[i], ax, ay, bx, by);
					if (d < best) best = d;
				}
				ax = bx; ay = by; first = false;
			}
		}
		if (best > worst) worst = best;
	}
	pathFree(&p);
	return worst < 9.0f;     // 3 px ao quadrado
}

// ---------------------------------------------------------- preencher

#define POLY_MAX (NODE_MAX * 24 + 1)

// Achata o caminho num poligono. Buffers estaticos: so o laco principal usa.
static float polyX[POLY_MAX], polyY[POLY_MAX];
static int pathFlatten(const Path *p)
{
	int m = 0;
	if (p->count < 2) return 0;
	bezierPoint(&p->n[0], &p->n[1], 0.0f, &polyX[0], &polyY[0]);
	m = 1;
	for (int s = 0; s + 1 < p->count + (p->closed ? 1 : 0); s++) {
		const Node *a = &p->n[s], *b = &p->n[(s + 1) % p->count];
		int st = bezierSteps(a, b);
		for (int k = 1; k <= st && m < POLY_MAX; k++, m++)
			bezierPoint(a, b, (float)k / st, &polyX[m], &polyY[m]);
	}
	return m;
}

// Cruzamentos da linha y com o poligono, ordenados. Par/impar: entre o
// primeiro e o segundo e dentro, e assim por diante.
static int scanRow(int m, float y, float *xs, int max)
{
	int n = 0;
	for (int i = 0, j = m - 1; i < m; j = i++) {
		if ((polyY[i] <= y) == (polyY[j] <= y)) continue;
		float x = polyX[j] + (y - polyY[j]) * (polyX[i] - polyX[j]) / (polyY[i] - polyY[j]);
		if (n >= max) break;
		int k = n++;
		while (k > 0 && xs[k - 1] > x) { xs[k] = xs[k - 1]; k--; }
		xs[k] = x;
	}
	return n;
}

static void pathFillPixels(const Path *p, u32 *px, int w, int h, int stride, u32 color)
{
	int m = pathFlatten(p);
	float xs[64];
	for (int y = 0; y < h; y++) {
		int n = scanRow(m, y + 0.5f, xs, 64);
		for (int i = 0; i + 1 < n; i += 2) {
			int a = (int)ceilf(xs[i] - 0.5f), b = (int)ceilf(xs[i + 1] - 0.5f);
			if (a < 0) a = 0;
			if (b > w) b = w;
			for (int x = a; x < b; x++) px[y * stride + x] = color;
		}
	}
}

// ------------------------------------------- figura de varios contornos

#define RUN_MAX 64

static int polyEnd[RUN_MAX];     // onde cada contorno achatado acaba

// Achata os `len` contornos de uma figura, um atras do outro.
static int runFlatten(const Path *p, int len)
{
	int m = 0, nc = 0;
	for (int c = 0; c < len && nc < RUN_MAX; c++) {
		const Path *q = &p[c];
		if (q->count < 2) continue;
		for (int s = 0; s < q->count; s++) {          // preencher fecha sempre
			const Node *a = &q->n[s], *b = &q->n[(s + 1) % q->count];
			int st = bezierSteps(a, b);
			if (s + 1 == q->count && !q->closed) st = 1;
			for (int k = 0; k < st && m < POLY_MAX; k++, m++)
				bezierPoint(a, b, (float)k / st, &polyX[m], &polyY[m]);
		}
		polyEnd[nc++] = m;
	}
	return nc;
}

// Os trechos de dentro na linha y: xs[0]..xs[1], xs[2]..xs[3] e assim por
// diante. Devolve quantas bordas.
static int runSpans(int nc, float y, float *xs, int max, bool nonzero)
{
	float cx[128];
	s8    cd[128];
	int   n = 0, from = 0;
	for (int c = 0; c < nc; from = polyEnd[c++]) {
		for (int i = from, j = polyEnd[c] - 1; i < polyEnd[c]; j = i++) {
			if ((polyY[i] <= y) == (polyY[j] <= y)) continue;
			float x = polyX[j] + (y - polyY[j]) * (polyX[i] - polyX[j]) / (polyY[i] - polyY[j]);
			if (n >= 128) break;
			int k = n++;
			while (k > 0 && cx[k - 1] > x) { cx[k] = cx[k - 1]; cd[k] = cd[k - 1]; k--; }
			cx[k] = x;
			cd[k] = polyY[i] > y ? 1 : -1;
		}
	}
	int out = 0, wind = 0;
	for (int k = 0; k < n && out < max; k++) {
		bool was = nonzero ? wind != 0 : wind & 1;
		wind += nonzero ? cd[k] : 1;
		bool is = nonzero ? wind != 0 : wind & 1;
		if (was != is) xs[out++] = cx[k];
	}
	return out & ~1;
}

static bool runInside(const Path *p, int len, float x, float y)
{
	float xs[64];
	int n = runSpans(runFlatten(p, len), y, xs, 64, p->style & PS_NONZERO);
	for (int i = 0; i + 1 < n; i += 2)
		if (x >= xs[i] && x <= xs[i + 1]) return true;
	return false;
}

static bool pathInside(const Path *p, float x, float y)
{
	float xs[64];
	int n = scanRow(pathFlatten(p), y, xs, 64), left = 0;
	while (left < n && xs[left] < x) left++;
	return left & 1;
}

static bool fillSelfTest(void)
{
	// quadrado de 10x10 de quinas: tem que pintar exatamente 100 pixels
	Node n[4] = { { 2 * SUB, 2 * SUB, 0,0,0,0,0 }, { 12 * SUB, 2 * SUB, 0,0,0,0,0 },
	              { 12 * SUB, 12 * SUB, 0,0,0,0,0 }, { 2 * SUB, 12 * SUB, 0,0,0,0,0 } };
	Path p = { n, 4, 2, 0, true, true };
	static u32 px[16 * 16];
	memset(px, 0, sizeof px);
	pathFillPixels(&p, px, 16, 16, 16, 1);
	int c = 0;
	for (int i = 0; i < 256; i++) c += px[i];
	return c == 100 && pathInside(&p, 7, 7) && !pathInside(&p, 14, 7);
}

// ------------------------------------------------------- acerto no toque

// Caixa que contem a curva inteira. Uma Bezier nunca sai do casco convexo
// dos seus pontos de controle, entao incluir nos e alcas da uma caixa exata -
// e uma caixa exata e o que torna o pre-filtro seguro.
static void pathBBox(const Path *p, float *x0, float *y0, float *x1, float *y1)
{
	float ax = 1e9f, ay = 1e9f, bx = -1e9f, by = -1e9f;
	for (int i = 0; i < p->count; i++) {
		const Node *n = &p->n[i];
		float cx[3] = { (float)n->x / SUB,
		                (float)(n->x + n->ix) / SUB,
		                (float)(n->x + n->ox) / SUB };
		float cy[3] = { (float)n->y / SUB,
		                (float)(n->y + n->iy) / SUB,
		                (float)(n->y + n->oy) / SUB };
		for (int k = 0; k < 3; k++) {
			if (cx[k] < ax) ax = cx[k];
			if (cx[k] > bx) bx = cx[k];
			if (cy[k] < ay) ay = cy[k];
			if (cy[k] > by) by = cy[k];
		}
	}
	*x0 = ax; *y0 = ay; *x1 = bx; *y1 = by;
}

static int pathSegs(const Path *p);

// Distancia ao quadrado do ponto a polyline achatada do caminho.
static float pathDist2(const Path *p, float px, float py)
{
	if (p->count < 2) return 1e9f;
	float best = 1e9f, ax = 0, ay = 0;
	bool  first = true;
	for (int s = 0; s < pathSegs(p); s++) {
		const Node *a = &p->n[s], *b = &p->n[(s + 1) % p->count];
		int st = bezierSteps(a, b);
		for (int k = 0; k <= st; k++) {
			float bx, by;
			bezierPoint(a, b, (float)k / st, &bx, &by);
			if (!first) {
				float d = segDist2(px, py, ax, ay, bx, by);
				if (d < best) best = d;
			}
			ax = bx; ay = by; first = false;
		}
	}
	return best;
}

// Como o anterior, mas so conta o trecho cuja espessura alcanca o ponto: a
// ponta fina de um traco nao herda a folga da parte grossa.
static float pathHit2(const Path *p, float px, float py, float slack)
{
	float best = 1e9f, ax = 0, ay = 0;
	for (int s = 0; s < pathSegs(p); s++) {
		const Node *a = &p->n[s], *b = &p->n[(s + 1) % p->count];
		float wa = nodeWidth(p, s), wb = nodeWidth(p, (s + 1) % p->count);
		int st = bezierSteps(a, b);
		bezierPoint(a, b, 0.0f, &ax, &ay);
		for (int k = 1; k <= st; k++) {
			float bx, by;
			bezierPoint(a, b, (float)k / st, &bx, &by);
			float d = segDist2(px, py, ax, ay, bx, by);
			float tol = (wa + (wb - wa) * (k - 0.5f) / st) * 0.5f + slack;
			if (d <= tol * tol && d < best) best = d;
			ax = bx; ay = by;
		}
	}
	return best;
}

// Caminho mais proximo dentro da folga, ou -1. Forca bruta com pre-filtro de
// caixa: 500 caminhos x 25 segmentos sao ~12 mil testes, microssegundos.
// Nenhuma quadtree.
static int pathPick(const Path *list, int n, float px, float py, float slack)
{
	int   hit  = -1;
	float best = 1e9f;
	for (int i = 0; i < n; i++) {
		if (list[i].locked) continue;
		float tol = pathMaxWidth(&list[i]) * 0.5f + slack;
		float x0, y0, x1, y1;
		pathBBox(&list[i], &x0, &y0, &x1, &y1);
		// a primeira de uma figura responde por ela toda: a caixa e a de todos
		int len = list[i].style & PS_JOINED ? 1 : runLen(list, n, i);
		for (int c = 1; c < len; c++) {
			float a0, b0, a1, b1;
			pathBBox(&list[i + c], &a0, &b0, &a1, &b1);
			x0 = fminf(x0, a0); y0 = fminf(y0, b0);
			x1 = fmaxf(x1, a1); y1 = fmaxf(y1, b1);
		}
		if (px < x0 - tol || px > x1 + tol || py < y0 - tol || py > y1 + tol)
			continue;
		float d = pathVariable(&list[i]) ? pathHit2(&list[i], px, py, slack)
		                                 : pathDist2(&list[i], px, py);
		// dentro do preenchimento tambem acerta, perdendo para um contorno perto
		// um furo nao se acerta sozinho: quem responde e a figura inteira
		if (d > tol * tol && list[i].filled && list[i].closed && !(list[i].style & PS_JOINED)) {
			if (len > 1 || list[i].style ? runInside(&list[i], len, px, py) : pathInside(&list[i], px, py))
				d = tol * tol;
		}
		if (d <= tol * tol && d < best) { best = d; hit = i; }
	}
	return hit;      // empate fica com o mais recente, que esta mais acima
}

// Autoteste do acerto. Separado porque usa o que vem depois do pathFit.
static bool pickSelfTest(void)
{
	float x[64], y[64];
	for (int i = 0; i < 60; i++) {
		x[i] = 20.0f + i * 2.0f;
		y[i] = 120.0f + 40.0f * sinf(i * 0.12f);
	}

	Path p;
	if (!pathFit(&p, x, y, 60, RDP_TOL, 6, 0x000000)) return false;

	// 1. a caixa tem que conter a curva inteira - e o pre-filtro depende disso
	float x0, y0, x1, y1;
	pathBBox(&p, &x0, &y0, &x1, &y1);
	for (int s = 0; s + 1 < p.count; s++) {
		int st = bezierSteps(&p.n[s], &p.n[s + 1]);
		for (int k = 0; k <= st; k++) {
			float bx, by;
			bezierPoint(&p.n[s], &p.n[s + 1], (float)k / st, &bx, &by);
			if (bx < x0 - 0.5f || bx > x1 + 0.5f ||
			    by < y0 - 0.5f || by > y1 + 0.5f) { pathFree(&p); return false; }
		}
	}

	// 2. em cima de um no a distancia e zero; longe, nao
	float on = pathDist2(&p, (float)p.n[1].x / SUB, (float)p.n[1].y / SUB);
	float off = pathDist2(&p, 300.0f, 10.0f);
	if (on > 1.0f || off < 100.0f) { pathFree(&p); return false; }

	// 3. escolher acha perto e nao acha longe
	if (pathPick(&p, 1, (float)p.n[1].x / SUB, (float)p.n[1].y / SUB, 4.0f) != 0) {
		pathFree(&p); return false;
	}
	if (pathPick(&p, 1, 300.0f, 10.0f, 4.0f) != -1) { pathFree(&p); return false; }

	pathFree(&p);
	return true;
}

// -------------------------------------------------------- editar a forma

static int pathSegs(const Path *p)
{
	return p->count < 2 ? 0 : p->count - 1 + (p->closed ? 1 : 0);
}

static s16 mid(s16 a, s16 b, float t) { return (s16)lrintf(a + (b - a) * t); }

// Insere um no no segmento s em t, por de Casteljau: a forma nao muda.
static bool pathSplit(Path *p, int s, float t)
{
	if (s < 0 || s >= pathSegs(p) || p->count >= NODE_MAX) return false;
	Node *n = (Node *)malloc(sizeof(Node) * (p->count + 1));
	if (!n) return false;
	memcpy(n, p->n, sizeof(Node) * (s + 1));
	memcpy(n + s + 2, p->n + s + 1, sizeof(Node) * (p->count - s - 1));

	Node *a = &n[s], *m = &n[s + 1];
	Node *b = &n[(s + 2) % (p->count + 1)];

	s16 x0 = a->x, y0 = a->y, x1 = a->x + a->ox, y1 = a->y + a->oy;
	s16 x2 = b->x + b->ix, y2 = b->y + b->iy, x3 = b->x, y3 = b->y;
	s16 ax = mid(x0, x1, t), ay = mid(y0, y1, t), bx = mid(x1, x2, t), by = mid(y1, y2, t);
	s16 cx = mid(x2, x3, t), cy = mid(y2, y3, t);
	s16 dx = mid(ax, bx, t), dy = mid(ay, by, t), ex = mid(bx, cx, t), ey = mid(by, cy, t);

	m->x = mid(dx, ex, t); m->y = mid(dy, ey, t);
	m->ix = dx - m->x; m->iy = dy - m->y;
	m->ox = ex - m->x; m->oy = ey - m->y;
	m->smooth = 0;       // as alcas tem comprimentos diferentes: nao espelhar
	// a espessura no corte e a que o traco ja tinha ali
	int wa = a->w ? a->w : W_ONE, wb = b->w ? b->w : W_ONE;
	int wm = (int)lrintf(wa + (wb - wa) * t);
	m->w = wm == W_ONE ? 0 : (u16)wm;
	a->ox = ax - x0; a->oy = ay - y0; a->smooth = 0;
	b->ix = cx - x3; b->iy = cy - y3; b->smooth = 0;

	free(p->n);
	p->n = n; p->count++;
	return true;
}

static bool pathDelete(Path *p, int i)
{
	if (p->count <= 2 || i < 0 || i >= p->count) return false;
	memmove(p->n + i, p->n + i + 1, sizeof(Node) * (p->count - i - 1));
	p->count--;
	if (p->count < 3) p->closed = p->filled = false;
	return true;
}

// Canto <-> suave. Virar canto nao mexe na geometria.
static void pathToggleSmooth(Path *p, int i)
{
	Node *n = &p->n[i];
	if (n->smooth) { n->smooth = 0; return; }
	if (!n->ox && !n->oy) { n->ox = -n->ix; n->oy = -n->iy; }
	if (!n->ox && !n->oy) {                  // quina sem alcas: Catmull-Rom
		int c = p->count;
		int a = i > 0 ? i - 1 : (p->closed ? c - 1 : 0);
		int b = i < c - 1 ? i + 1 : (p->closed ? 0 : c - 1);
		n->ox = (p->n[b].x - p->n[a].x) / 6;
		n->oy = (p->n[b].y - p->n[a].y) / 6;
	}
	n->ix = -n->ox; n->iy = -n->oy;
	n->smooth = 1;
}

static bool editSelfTest(void)
{
	Path p = { (Node *)calloc(2, sizeof(Node)), 2, 6, 0, false };
	if (!p.n) return false;
	p.n[0].x = 10 * SUB; p.n[0].y = 100 * SUB; p.n[0].oy = -80 * SUB;
	p.n[1].x = 200 * SUB; p.n[1].y = 100 * SUB; p.n[1].iy = -80 * SUB;
	Node a = p.n[0], b = p.n[1];

	bool ok = pathSplit(&p, 0, 0.3f) && p.count == 3;
	// os dois pedacos tem que coincidir com o original
	for (int k = 0; ok && k <= 20; k++) {
		float t = k / 20.0f, x, y, qx, qy;
		bezierPoint(&a, &b, t, &x, &y);
		if (t <= 0.3f) bezierPoint(&p.n[0], &p.n[1], t / 0.3f, &qx, &qy);
		else           bezierPoint(&p.n[1], &p.n[2], (t - 0.3f) / 0.7f, &qx, &qy);
		if (fabsf(x - qx) > 0.5f || fabsf(y - qy) > 0.5f) ok = false;
	}
	ok = ok && pathDelete(&p, 1) && p.count == 2 && !pathDelete(&p, 0);
	p.closed = true;
	ok = ok && pathSegs(&p) == 2;
	pathFree(&p);
	return ok;
}

// ---------------------------------------------------------- transformar

static s16 clamp16(float v)
{
	return v > 32767 ? 32767 : v < -32768 ? -32768 : (s16)lrintf(v);
}

static void pathTranslate(Path *p, float dx, float dy)
{
	for (int i = 0; i < p->count; i++) {
		p->n[i].x = clamp16(p->n[i].x + dx * SUB);
		p->n[i].y = clamp16(p->n[i].y + dy * SUB);
	}
}

// Escala e gira em torno de um ponto (em px). A espessura nao escala.
// shortcut: o arredondamento em 1/8 px acumula a cada passo; se incomodar,
// guardar os nos originais e aplicar o angulo e a escala somados.
static void pathTransformAbout(Path *p, float px, float py, float ang, float sc)
{
	float cx = px * SUB, cy = py * SUB;
	float c = cosf(ang) * sc, s = sinf(ang) * sc;
	for (int i = 0; i < p->count; i++) {
		Node *n = &p->n[i];
		float x = n->x - cx, y = n->y - cy, ix = n->ix, iy = n->iy, ox = n->ox, oy = n->oy;
		n->x  = clamp16(cx + c * x - s * y);  n->y  = clamp16(cy + s * x + c * y);
		n->ix = clamp16(c * ix - s * iy);     n->iy = clamp16(s * ix + c * iy);
		n->ox = clamp16(c * ox - s * oy);     n->oy = clamp16(s * ox + c * oy);
	}
}

// Em torno do centro da propria caixa.
static void pathTransform(Path *p, float ang, float sc)
{
	float x0, y0, x1, y1;
	pathBBox(p, &x0, &y0, &x1, &y1);
	pathTransformAbout(p, (x0 + x1) * 0.5f, (y0 + y1) * 0.5f, ang, sc);
}

static bool xformSelfTest(void)
{
	Node n[2] = { { 10 * SUB, 10 * SUB, 0, 0, 80, 0, 0 }, { 50 * SUB, 30 * SUB, -80, 0, 0, 0, 0 } };
	Node a[2];
	memcpy(a, n, sizeof n);
	Path p = { n, 2, 6, 0, false };
	for (int k = 0; k < 4; k++) pathTransform(&p, 1.5707963f, 1.0f);
	for (int i = 0; i < 2; i++)
		if (abs(n[i].x - a[i].x) > 2 || abs(n[i].y - a[i].y) > 2 || abs(n[i].ox - a[i].ox) > 2)
			return false;
	pathTransform(&p, 0.0f, 2.0f);
	if (abs((n[1].x - n[0].x) - 2 * (a[1].x - a[0].x)) > 2) return false;
	pathTranslate(&p, 3.0f, 0.0f);
	return p.width == 6;
}

// ---------------------------------------------------------------- formas
//
// Formas sao caminhos comuns: depois de criadas, editam como qualquer traco.

enum { SH_BRUSH, SH_RECT, SH_ELLIPSE, SH_LINE, SH_N };

static void nodeSet(Node *n, float x, float y, float ix, float iy, float ox, float oy, u8 smooth)
{
	n->x = clamp16(x * SUB);   n->y = clamp16(y * SUB);
	n->ix = clamp16(ix * SUB); n->iy = clamp16(iy * SUB);
	n->ox = clamp16(ox * SUB); n->oy = clamp16(oy * SUB);
	n->smooth = smooth;
	n->w = 0;
}

// Forma entre dois cantos. false se faltar memoria.
static bool shapeBuild(Path *p, int kind, float x0, float y0, float x1, float y1, u8 width, u32 rgba)
{
	int count = kind == SH_LINE ? 2 : 4;
	Node *n = (Node *)malloc(sizeof(Node) * count);
	if (!n) return false;
	float l = fminf(x0, x1), r = fmaxf(x0, x1), t = fminf(y0, y1), b = fmaxf(y0, y1);
	if (kind == SH_LINE) {
		nodeSet(&n[0], x0, y0, 0, 0, 0, 0, 0);
		nodeSet(&n[1], x1, y1, 0, 0, 0, 0, 0);
	} else if (kind == SH_RECT) {
		nodeSet(&n[0], l, t, 0, 0, 0, 0, 0);
		nodeSet(&n[1], r, t, 0, 0, 0, 0, 0);
		nodeSet(&n[2], r, b, 0, 0, 0, 0, 0);
		nodeSet(&n[3], l, b, 0, 0, 0, 0, 0);
	} else {
		// elipse em quatro cubicas; 0.5523 e a constante classica do circulo
		float cx = (l + r) / 2, cy = (t + b) / 2;
		float kx = (r - l) / 2 * 0.5523f, ky = (b - t) / 2 * 0.5523f;
		nodeSet(&n[0], cx, t, -kx, 0, kx, 0, 1);
		nodeSet(&n[1], r, cy, 0, -ky, 0, ky, 1);
		nodeSet(&n[2], cx, b, kx, 0, -kx, 0, 1);
		nodeSet(&n[3], l, cy, 0, ky, 0, -ky, 1);
	}
	p->n = n; p->count = count; p->width = width; p->rgba = rgba;
	p->closed = kind != SH_LINE; p->filled = false;
	p->group = 0;
	p->locked = false;
	p->brush = 0;
	p->style = 0;
	p->mirror = 0;
	return true;
}

// Trava a proporcao: quadrado, circulo ou linha em multiplos de 45 graus.
static void shapeLock(int kind, float x0, float y0, float *x1, float *y1)
{
	float dx = *x1 - x0, dy = *y1 - y0;
	float s = fmaxf(fabsf(dx), fabsf(dy));
	if (kind == SH_LINE) {
		if      (fabsf(dx) > 2.414f * fabsf(dy)) *y1 = y0;
		else if (fabsf(dy) > 2.414f * fabsf(dx)) *x1 = x0;
		else { *x1 = x0 + (dx < 0 ? -s : s); *y1 = y0 + (dy < 0 ? -s : s); }
	} else {
		*x1 = x0 + (dx < 0 ? -s : s);
		*y1 = y0 + (dy < 0 ? -s : s);
	}
}

// ------------------------------------------------------------ afim
//
// x' = a x + b y + e,  y' = c x + d y + f

typedef struct { float a, b, c, d, e, f; } Aff;

static Aff affIdentity(void) { return (Aff){ 1, 0, 0, 1, 0, 0 }; }

// primeiro `first`, depois `then`
static Aff affMul(Aff then, Aff first)
{
	return (Aff){
		then.a * first.a + then.b * first.c, then.a * first.b + then.b * first.d,
		then.c * first.a + then.d * first.c, then.c * first.b + then.d * first.d,
		then.a * first.e + then.b * first.f + then.e, then.c * first.e + then.d * first.f + then.f,
	};
}

static Aff affInv(Aff m)
{
	float det = m.a * m.d - m.b * m.c;
	if (fabsf(det) < 1e-6f) return affIdentity();
	Aff r = { m.d / det, -m.b / det, -m.c / det, m.a / det, 0, 0 };
	r.e = -(r.a * m.e + r.b * m.f);
	r.f = -(r.c * m.e + r.d * m.f);
	return r;
}

static void affPoint(const Aff *m, float x, float y, float *ox, float *oy)
{
	*ox = m->a * x + m->b * y + m->e;
	*oy = m->c * x + m->d * y + m->f;
}

// `dst` recebe os nos de `src` levados por `m` (em px). dst->n deve ter
// src->count lugares; pode ser o proprio src.
static void nodesMap(Node *dst, const Node *src, int count, const Aff *m)
{
	for (int i = 0; i < count; i++) {
		Node s = src[i];
		float x, y;
		affPoint(m, (float)s.x / SUB, (float)s.y / SUB, &x, &y);
		dst[i] = s;
		dst[i].x  = clamp16(x * SUB);                      dst[i].y  = clamp16(y * SUB);
		dst[i].ix = clamp16(m->a * s.ix + m->b * s.iy);    dst[i].iy = clamp16(m->c * s.ix + m->d * s.iy);
		dst[i].ox = clamp16(m->a * s.ox + m->b * s.oy);    dst[i].oy = clamp16(m->c * s.ox + m->d * s.oy);
	}
}

// Uma copia de `src` levada por `m`, com nos proprios.
static bool pathMapped(Path *dst, const Path *src, const Aff *m)
{
	Node *n = (Node *)malloc(sizeof(Node) * src->count);
	if (!n) return false;
	nodesMap(n, src->n, src->count, m);
	*dst = *src;
	dst->n = n;
	return true;
}

// Escala os nos em torno da ancora (em px).
static void pathScaleAbout(Path *p, float ax, float ay, float sx, float sy)
{
	for (int i = 0; i < p->count; i++) {
		Node *n = &p->n[i];
		n->x = clamp16(ax * SUB + (n->x - ax * SUB) * sx);
		n->y = clamp16(ay * SUB + (n->y - ay * SUB) * sy);
		n->ix = clamp16(n->ix * sx); n->iy = clamp16(n->iy * sy);
		n->ox = clamp16(n->ox * sx); n->oy = clamp16(n->oy * sy);
	}
}

static bool shapeSelfTest(void)
{
	Path p;
	float x0, y0, x1, y1, x = 70, y = 40;
	shapeLock(SH_RECT, 10, 10, &x, &y);
	if (x != 70 || y != 70) return false;                 // quadrado
	if (!shapeBuild(&p, SH_ELLIPSE, 10, 20, 90, 60, 4, 0)) return false;
	pathBBox(&p, &x0, &y0, &x1, &y1);
	bool ok = x0 == 10 && y0 == 20 && x1 == 90 && y1 == 60;
	float px, py;                                         // meio do quarto: sobre a elipse
	bezierPoint(&p.n[0], &p.n[1], 0.5f, &px, &py);
	float u = (px - 50) / 40, w = (py - 40) / 20;
	ok = ok && fabsf(u * u + w * w - 1) < 0.02f;
	pathScaleAbout(&p, 10, 20, 2, 1);
	pathBBox(&p, &x0, &y0, &x1, &y1);
	ok = ok && x0 == 10 && x1 == 170;
	pathFree(&p);
	return ok;
}
