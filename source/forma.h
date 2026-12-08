// Forma automatica: o que o traco a mao livre quis dizer. Tenta, nesta ordem,
// reta, elipse ou circulo, poligono (triangulo, quadrilatero), arco e, se nada
// servir, uma linha de segmentos retos. So contas, para testar no PC.

#pragma once
#include <math.h>
#include <string.h>

#include "vetor.h"

#define QS_PTS     64        // o traco reamostrado em passos iguais
#define QS_VERTS   32
#define QS_MIN_LEN 16.0f     // px: menos que isso nao e forma

enum { QS_NONE, QS_LINE, QS_ELLIPSE, QS_TRI, QS_QUAD, QS_ARC, QS_POLY };

typedef struct {
	int   kind;
	bool  closed;
	int   n;                          // vertices (reta e poligonos)
	float x[QS_VERTS], y[QS_VERTS];
	float cx, cy, rx, ry, ang;        // elipse e arco
	float a0, sweep;                  // arco
} Quick;

static const char *quickName(const Quick *q)
{
	static const char *name[] = { "", "Reta", "Elipse", "Tri\xC3\xA2ngulo", "Quadril\xC3\xA1tero",
	                              "Arco", "Segmentos" };
	if (q->kind == QS_ELLIPSE && fabsf(q->rx - q->ry) < 0.01f) return "C\xC3\xADrculo";
	return name[q->kind];
}

static float quickResample(const float *x, const float *y, int n, float *rx, float *ry)
{
	float len = 0;
	for (int i = 1; i < n; i++) len += hypotf(x[i] - x[i - 1], y[i] - y[i - 1]);
	if (len <= 0) return 0;
	float step = len / (QS_PTS - 1), walked = 0;
	int   at = 1;
	rx[0] = x[0]; ry[0] = y[0];
	for (int k = 1; k < QS_PTS - 1; k++) {
		float want = step * k, seg;
		for (;;) {
			seg = hypotf(x[at] - x[at - 1], y[at] - y[at - 1]);
			if (walked + seg >= want || at == n - 1) break;
			walked += seg;
			at++;
		}
		float f = seg > 0 ? (want - walked) / seg : 0;
		rx[k] = x[at - 1] + (x[at] - x[at - 1]) * f;
		ry[k] = y[at - 1] + (y[at] - y[at - 1]) * f;
	}
	rx[QS_PTS - 1] = x[n - 1]; ry[QS_PTS - 1] = y[n - 1];
	return len;
}

// Resolve o sistema m x = v (n ate 5) por eliminacao com pivo.
static bool quickSolve(double m[5][6], int n, double *out)
{
	for (int c = 0; c < n; c++) {
		int p = c;
		for (int r = c + 1; r < n; r++)
			if (fabs(m[r][c]) > fabs(m[p][c])) p = r;
		if (fabs(m[p][c]) < 1e-10) return false;
		for (int k = 0; k <= n; k++) { double t = m[c][k]; m[c][k] = m[p][k]; m[p][k] = t; }
		for (int r = 0; r < n; r++) {
			if (r == c) continue;
			double f = m[r][c] / m[c][c];
			for (int k = c; k <= n; k++) m[r][k] -= f * m[c][k];
		}
	}
	for (int c = 0; c < n; c++) out[c] = m[c][n] / m[c][c];
	return true;
}

// Elipse por minimos quadrados: A x2 + B xy + C y2 + D x + E y = 1, com a
// origem no centro de massa. `err`: distancia media ao contorno, em px.
static bool quickEllipse(const float *x, const float *y, float size, Quick *q, float *err)
{
	float mx = 0, my = 0;
	for (int i = 0; i < QS_PTS; i++) { mx += x[i] / QS_PTS; my += y[i] / QS_PTS; }
	double m[5][6];
	memset(m, 0, sizeof m);
	for (int i = 0; i < QS_PTS; i++) {
		double u = (x[i] - mx) / size, v = (y[i] - my) / size;
		double row[5] = { u * u, u * v, v * v, u, v };
		for (int r = 0; r < 5; r++) {
			for (int c = 0; c < 5; c++) m[r][c] += row[r] * row[c];
			m[r][5] += row[r];
		}
	}
	double k[5];
	if (!quickSolve(m, 5, k)) return false;
	double A = k[0], B = k[1], C = k[2], D = k[3], E = k[4];
	double det = 4 * A * C - B * B;
	if (det <= 0 || A <= 0) return false;
	double u0 = (B * E - 2 * C * D) / det, v0 = (B * D - 2 * A * E) / det;
	double F = 1 + A * u0 * u0 + B * u0 * v0 + C * v0 * v0;
	if (F <= 0) return false;
	double ang = 0.5 * atan2(B, A - C);
	double co = cos(ang), si = sin(ang);
	double l1 = A * co * co + B * co * si + C * si * si;
	double l2 = A * si * si - B * co * si + C * co * co;
	if (l1 <= 0 || l2 <= 0) return false;
	q->kind = QS_ELLIPSE;
	q->closed = true;
	q->cx = mx + (float)u0 * size;
	q->cy = my + (float)v0 * size;
	q->rx = (float)sqrt(F / l1) * size;
	q->ry = (float)sqrt(F / l2) * size;
	q->ang = (float)ang;
	if (q->rx > size * 2 || q->ry > size * 2) return false;

	float sum = 0, c = cosf(q->ang), s = sinf(q->ang);
	for (int i = 0; i < QS_PTS; i++) {
		float dx = x[i] - q->cx, dy = y[i] - q->cy;
		float u = dx * c + dy * s, v = dy * c - dx * s;
		float r = hypotf(u / q->rx, v / q->ry);
		float d = hypotf(u, v);
		sum += r > 0.01f ? fabsf(d - d / r) : d;      // ao longo do raio
	}
	*err = sum / QS_PTS;
	return true;
}

// Distancia media dos pontos a linha de vertices.
static float quickPolyErr(const float *x, const float *y, const Quick *q)
{
	float sum = 0;
	for (int i = 0; i < QS_PTS; i++) {
		float best = 1e30f;
		for (int s = 0; s + (q->closed ? 0 : 1) < q->n; s++) {
			int t = (s + 1) % q->n;
			best = fminf(best, segDist2(x[i], y[i], q->x[s], q->y[s], q->x[t], q->y[t]));
		}
		sum += sqrtf(best);
	}
	return sum / QS_PTS;
}

// Vertices pelo RDP. Num traco fechado a conta comeca no ponto mais longe do
// meio (um canto) e as quinas quase retas saem.
static void quickCorners(const float *x, const float *y, bool closed, float tol, Quick *q)
{
	float lx[QS_PTS + 1], ly[QS_PTS + 1];
	u8    keep[QS_PTS + 1] = { 0 };
	int   n = QS_PTS, start = 0, far = 0;
	if (closed) {
		float mx = 0, my = 0, best = -1;
		for (int i = 0; i < QS_PTS; i++) { mx += x[i] / QS_PTS; my += y[i] / QS_PTS; }
		for (int i = 0; i < QS_PTS; i++) {
			float d = hypotf(x[i] - mx, y[i] - my);
			if (d > best) { best = d; start = i; }
		}
		n = QS_PTS + 1;
	}
	for (int i = 0; i < n; i++) {
		int j = (start + i) % QS_PTS;
		lx[i] = x[j]; ly[i] = y[j];
	}
	keep[0] = keep[n - 1] = 1;
	if (closed) {
		float best = -1;
		for (int i = 1; i < n - 1; i++) {
			float d = hypotf(lx[i] - lx[0], ly[i] - ly[0]);
			if (d > best) { best = d; far = i; }
		}
		keep[far] = 1;
		rdp(lx, ly, 0, far, tol * tol, keep);
		rdp(lx, ly, far, n - 1, tol * tol, keep);
	} else {
		rdp(lx, ly, 0, n - 1, tol * tol, keep);
	}

	q->closed = closed;
	q->n = 0;
	for (int i = 0; i < n - (closed ? 1 : 0) && q->n < QS_VERTS; i++)
		if (keep[i]) { q->x[q->n] = lx[i]; q->y[q->n] = ly[i]; q->n++; }

	// tira os vertices onde a direcao quase nao muda (e os colados)
	while (closed && q->n > 3) {
		int   worst = -1;
		float least = 0.52f;                       // 30 graus
		for (int i = 0; i < q->n; i++) {
			int a = (i + q->n - 1) % q->n, b = (i + 1) % q->n;
			float ux = q->x[i] - q->x[a], uy = q->y[i] - q->y[a];
			float vx = q->x[b] - q->x[i], vy = q->y[b] - q->y[i];
			float turn = fabsf(atan2f(ux * vy - uy * vx, ux * vx + uy * vy));
			if (hypotf(ux, uy) < tol) turn = 0;
			if (turn < least) { least = turn; worst = i; }
		}
		if (worst < 0) break;
		q->n--;
		memmove(&q->x[worst], &q->x[worst + 1], (q->n - worst) * sizeof(float));
		memmove(&q->y[worst], &q->y[worst + 1], (q->n - worst) * sizeof(float));
	}
}

// Um quadrilatero com os quatro cantos perto de 90 graus vira retangulo.
static void quickRectify(Quick *q)
{
	float sx = 0, sy = 0, mx = 0, my = 0;
	for (int i = 0; i < 4; i++) {
		int a = (i + 3) % 4, b = (i + 1) % 4;
		float ux = q->x[a] - q->x[i], uy = q->y[a] - q->y[i];
		float vx = q->x[b] - q->x[i], vy = q->y[b] - q->y[i];
		float l = hypotf(ux, uy) * hypotf(vx, vy);
		if (l <= 0 || fabsf((ux * vx + uy * vy) / l) > 0.31f) return;     // 18 graus
		float e = atan2f(vy, vx);
		sx += cosf(4 * e); sy += sinf(4 * e);            // media das arestas, mod 90
		mx += q->x[i] / 4; my += q->y[i] / 4;
	}
	float ang = atan2f(sy, sx) / 4;
	if (fabsf(ang) < 0.14f) ang = 0;                          // quase em pe: em pe
	float c = cosf(ang), s = sinf(ang), hw = 0, hh = 0;
	for (int i = 0; i < 4; i++) {
		float dx = q->x[i] - mx, dy = q->y[i] - my;
		hw += fabsf(dx * c + dy * s) / 4;
		hh += fabsf(dy * c - dx * s) / 4;
	}
	for (int i = 0; i < 4; i++) {
		float u = i == 0 || i == 3 ? -hw : hw, v = i < 2 ? -hh : hh;
		q->x[i] = mx + u * c - v * s;
		q->y[i] = my + u * s + v * c;
	}
}

static bool quickArc(const float *x, const float *y, float size, Quick *q)
{
	float mx = 0, my = 0;
	for (int i = 0; i < QS_PTS; i++) { mx += x[i] / QS_PTS; my += y[i] / QS_PTS; }
	double m[5][6];
	memset(m, 0, sizeof m);
	for (int i = 0; i < QS_PTS; i++) {
		double u = (x[i] - mx) / size, v = (y[i] - my) / size;
		double row[3] = { u, v, 1 }, z = -(u * u + v * v);
		for (int r = 0; r < 3; r++) {
			for (int c = 0; c < 3; c++) m[r][c] += row[r] * row[c];
			m[r][3] += row[r] * z;
		}
	}
	double k[3];
	if (!quickSolve(m, 3, k)) return false;
	double u0 = -k[0] / 2, v0 = -k[1] / 2, r2 = u0 * u0 + v0 * v0 - k[2];
	if (r2 <= 0) return false;
	float cx = mx + (float)u0 * size, cy = my + (float)v0 * size, R = (float)sqrt(r2) * size;
	if (R > size * 3) return false;

	float sum = 0, worst = 0, sweep = 0;
	float a0 = atan2f(y[0] - cy, x[0] - cx), prev = a0;
	for (int i = 0; i < QS_PTS; i++) {
		float e = fabsf(hypotf(x[i] - cx, y[i] - cy) - R);
		sum += e;
		worst = fmaxf(worst, e);
		float a = atan2f(y[i] - cy, x[i] - cx), d = a - prev;
		while (d > 3.14159265f)  d -= 6.2831853f;
		while (d < -3.14159265f) d += 6.2831853f;
		sweep += d;
		prev = a;
	}
	if (sum / QS_PTS > 0.04f * R || worst > 0.12f * R) return false;
	if (fabsf(sweep) < 0.7f || fabsf(sweep) > 6.3f) return false;
	q->kind = QS_ARC;
	q->closed = false;
	q->cx = cx; q->cy = cy;
	q->rx = q->ry = R;
	q->a0 = a0;
	q->sweep = sweep;
	return true;
}

// Reconhece o traco. false se for curto demais.
static bool quickFind(const float *px, const float *py, int n, Quick *q)
{
	float x[QS_PTS], y[QS_PTS];
	memset(q, 0, sizeof *q);
	if (n < 2) return false;
	float len = quickResample(px, py, n, x, y);
	if (len < QS_MIN_LEN) return false;

	float x0 = x[0], y0 = y[0], x1 = x[0], y1 = y[0], mx = 0, my = 0;
	for (int i = 0; i < QS_PTS; i++) {
		x0 = fminf(x0, x[i]); x1 = fmaxf(x1, x[i]);
		y0 = fminf(y0, y[i]); y1 = fmaxf(y1, y[i]);
		mx += x[i] / QS_PTS; my += y[i] / QS_PTS;
	}
	float size = hypotf(x1 - x0, y1 - y0);
	if (size < QS_MIN_LEN / 2) return false;

	// reta: o eixo principal e o maior desvio dele
	float xx = 0, xy = 0, yy = 0;
	for (int i = 0; i < QS_PTS; i++) {
		xx += (x[i] - mx) * (x[i] - mx);
		xy += (x[i] - mx) * (y[i] - my);
		yy += (y[i] - my) * (y[i] - my);
	}
	float axis = 0.5f * atan2f(2 * xy, xx - yy), ux = cosf(axis), uy = sinf(axis);
	float lo = 0, hi = 0, dev = 0;
	for (int i = 0; i < QS_PTS; i++) {
		float t = (x[i] - mx) * ux + (y[i] - my) * uy;
		lo = fminf(lo, t); hi = fmaxf(hi, t);
		dev = fmaxf(dev, fabsf((y[i] - my) * ux - (x[i] - mx) * uy));
	}
	if (dev < 0.04f * (hi - lo) + 0.75f && len < 1.2f * (hi - lo)) {
		q->kind = QS_LINE;
		q->n = 2;
		for (int k = 0; k < 2; k++) {
			int i = k ? QS_PTS - 1 : 0;
			float t = (x[i] - mx) * ux + (y[i] - my) * uy;
			q->x[k] = mx + ux * t;
			q->y[k] = my + uy * t;
		}
		return true;
	}

	// quase fechado: o fim (ou perto dele) volta ao comeco
	float gap = 1e30f;
	for (int i = QS_PTS * 4 / 5; i < QS_PTS; i++) gap = fminf(gap, hypotf(x[i] - x[0], y[i] - y[0]));
	if (gap < 0.12f * len) {
		Quick e = { 0 }, p = { 0 };
		float eErr = 1e30f;
		bool  oval = quickEllipse(x, y, size, &e, &eErr);
		quickCorners(x, y, true, 0.07f * size, &p);
		float pErr = quickPolyErr(x, y, &p);
		bool  few = p.n == 3 || p.n == 4;
		bool  poly = few && (!oval || pErr < eErr * 0.9f);
		if (!poly && oval && eErr < 0.035f * size) {
			*q = e;
			if (fminf(q->rx, q->ry) > 0.85f * fmaxf(q->rx, q->ry)) {
				q->rx = q->ry = (q->rx + q->ry) / 2;
				q->ang = 0;
			} else {
				float quarter = floorf(q->ang / 1.5707963f + 0.5f) * 1.5707963f;
				if (fabsf(q->ang - quarter) < 0.14f) q->ang = quarter;
			}
			return true;
		}
		*q = p;
		q->kind = p.n == 3 ? QS_TRI : p.n == 4 ? QS_QUAD : QS_POLY;
		if (q->kind == QS_QUAD) quickRectify(q);
		return p.n >= 3;
	}

	if (quickArc(x, y, size, q)) return true;

	quickCorners(x, y, false, fmaxf(3, 0.05f * size), q);
	q->kind = q->n == 2 ? QS_LINE : QS_POLY;
	return q->n >= 2;
}

// ------------------------------------------------------------- o caminho

// `R`: circulo, quadrado, triangulo equilatero ou reta a 45 graus.
static void quickRegular(Quick *q)
{
	if (q->kind == QS_ELLIPSE) {
		q->rx = q->ry = (q->rx + q->ry) / 2;
		q->ang = 0;
	} else if (q->kind == QS_LINE) {
		float dx = q->x[1] - q->x[0], dy = q->y[1] - q->y[0];
		float a = floorf(atan2f(dy, dx) / 0.7853982f + 0.5f) * 0.7853982f, l = hypotf(dx, dy);
		q->x[1] = q->x[0] + l * cosf(a);
		q->y[1] = q->y[0] + l * sinf(a);
	} else if (q->kind == QS_QUAD || q->kind == QS_TRI) {
		int   n = q->n;
		float mx = 0, my = 0, r = 0, turn = 0;
		for (int i = 0; i < n; i++) { mx += q->x[i] / n; my += q->y[i] / n; }
		for (int i = 0; i < n; i++) r += hypotf(q->x[i] - mx, q->y[i] - my) / n;
		float a0 = atan2f(q->y[0] - my, q->x[0] - mx);
		for (int i = 0; i < n; i++) {
			int j = (i + 1) % n;
			float d = atan2f(q->y[j] - my, q->x[j] - mx) - atan2f(q->y[i] - my, q->x[i] - mx);
			while (d > 3.14159265f)  d -= 6.2831853f;
			while (d < -3.14159265f) d += 6.2831853f;
			turn += d;
		}
		for (int i = 0; i < n; i++) {
			float a = a0 + (turn < 0 ? -6.2831853f : 6.2831853f) * i / n;
			q->x[i] = mx + r * cosf(a);
			q->y[i] = my + r * sinf(a);
		}
	}
}

// O caminho da forma. A caneta segurada em (px, py) quando ela foi reconhecida
// agora esta em (nx, ny): a forma gira e cresce junto, em torno do meio (se
// fechada) ou do comeco (se aberta).
static bool quickPath(const Quick *src, bool regular, float px, float py, float nx, float ny,
                      u8 width, u32 rgba, Path *out)
{
	Quick q = *src;
	if (regular) quickRegular(&q);

	float ax = q.cx, ay = q.cy;
	if (q.kind == QS_ARC) {
		ax = q.cx + q.rx * cosf(q.a0);
		ay = q.cy + q.rx * sinf(q.a0);
	} else if (q.kind != QS_ELLIPSE) {
		ax = q.x[0]; ay = q.y[0];
		if (q.closed) {
			ax = ay = 0;
			for (int i = 0; i < q.n; i++) { ax += q.x[i] / q.n; ay += q.y[i] / q.n; }
		}
	}

	int count = q.n, parts = 0;
	if (q.kind == QS_ELLIPSE) count = 4;
	if (q.kind == QS_ARC) {
		parts = (int)ceilf(fabsf(q.sweep) / 1.5707964f);
		if (parts < 1) parts = 1;
		count = parts + 1;
	}
	if (count < 2) return false;
	Node *n = (Node *)malloc(sizeof(Node) * count);
	if (!n) return false;

	if (q.kind == QS_ELLIPSE) {
		float c = cosf(q.ang), s = sinf(q.ang), k = 0.5523f;
		static const float U[4] = { 0, 1, 0, -1 }, V[4] = { -1, 0, 1, 0 };
		for (int i = 0; i < 4; i++) {
			float u = U[i] * q.rx, v = V[i] * q.ry;
			float tu = -V[i] * q.rx * k, tv = U[i] * q.ry * k;
			float hx = tu * c - tv * s, hy = tu * s + tv * c;
			nodeSet(&n[i], q.cx + u * c - v * s, q.cy + u * s + v * c, -hx, -hy, hx, hy, 1);
		}
	} else if (q.kind == QS_ARC) {
		float step = q.sweep / parts, k = 4.0f / 3.0f * tanf(step / 4) * q.rx;
		for (int i = 0; i < count; i++) {
			float a = q.a0 + step * i, tx = -sinf(a) * k, ty = cosf(a) * k;
			bool  first = i == 0, last = i == count - 1;
			nodeSet(&n[i], q.cx + q.rx * cosf(a), q.cy + q.rx * sinf(a),
			        first ? 0 : -tx, first ? 0 : -ty, last ? 0 : tx, last ? 0 : ty, !first && !last);
		}
	} else {
		for (int i = 0; i < count; i++) nodeSet(&n[i], q.x[i], q.y[i], 0, 0, 0, 0, 0);
	}

	memset(out, 0, sizeof *out);
	out->n = n;
	out->count = count;
	out->width = width;
	out->rgba = rgba;
	out->closed = q.closed;

	// semelhanca em torno da ancora levando (px,py) a (nx,ny)
	float ux = px - ax, uy = py - ay, l2 = ux * ux + uy * uy;
	if (l2 >= 16) {
		float vx = nx - ax, vy = ny - ay;
		float a = (ux * vx + uy * vy) / l2, b = (ux * vy - uy * vx) / l2;
		if (hypotf(a, b) < 0.05f) { a = 0.05f; b = 0; }
		Aff m = { a, -b, b, a, ax - a * ax + b * ay, ay - b * ax - a * ay };
		nodesMap(n, n, count, &m);
	}
	return true;
}
