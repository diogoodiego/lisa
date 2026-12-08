// O pincel de antes da fase 3, copiado de main.c (commit 8c06719) com os
// nomes trocados: e a referencia de que o Redondo nao mudou um pixel.
#pragma once

#define OLD_DIM (2 * MAX_R + 1)
static u8 oldMask[OLD_DIM * OLD_DIM];

static int oldStampR;      // meia largura da mascara montada

// Raio fracionario para o traco que afina e engrossa sem degraus.
static void oldBuildMaskF(float r)
{
	int   c     = (int)ceilf(r);
	int   dim   = 2 * c + 1;
	float inner = r * 0.65f;          // miolo cheio, borda suave nos 35% de fora
	oldStampR = c;
	for (int y = 0; y < dim; y++) {
		for (int x = 0; x < dim; x++) {
			float dx = (float)x - c, dy = (float)y - c;
			float d  = sqrtf(dx * dx + dy * dy);
			float a;
			if (d <= inner)   a = 1.0f;
			else if (d >= r)  a = 0.0f;
			else              a = 1.0f - (d - inner) / (r - inner);
			oldMask[y * OLD_DIM + x] = (u8)(a * 255.0f + 0.5f);
		}
	}
}

static void oldBuildMask(int r)
{
	oldBuildMaskF(r);
}

// Pinta (ou apaga) um pixel com alpha "reto": a cor nao escurece sobre
// transparente.
static inline u32 oldPaintPixel(u32 d, u32 a)
{
	u32 ia = 255 - a, da = d & 0xFF;
	if (keepAlpha) {
		if (eraser || !da) return d;
		return RGBA8((((brushRGB >> 16) & 0xFF) * a + (d >> 24) * ia) / 255,
		             (((brushRGB >>  8) & 0xFF) * a + ((d >> 16) & 0xFF) * ia) / 255,
		             ((brushRGB & 0xFF) * a + ((d >> 8) & 0xFF) * ia) / 255, da);
	}
	if (eraser) return (d & ~0xFFu) | (da * ia / 255);
	u32 keep = da * ia / 255, out = a + keep;
	if (!out) return d;
	u8 sr = brushRGB >> 16, sg = brushRGB >> 8, sb = brushRGB;
	return RGBA8((sr * a + (d >> 24) * keep) / out,
	             (sg * a + ((d >> 16) & 0xFF) * keep) / out,
	             (sb * a + ((d >> 8) & 0xFF) * keep) / out, out);
}

static inline void oldPlot(int x, int y, u32 a)
{
	size_t i = (size_t)y * CANVAS_W + x;
	if (stroking) {
		if (a <= strokeCov[i]) return;
		strokeCov[i] = a;
	}
	if (paintSel) {
		a = a * paintSel[i] / 255;
		if (!a) return;
	}
	if (paintMask) {                       // o pincel esconde, a borracha mostra
		u32 under = stroking ? ((const u8 *)strokeBase)[i] : paintMask[i];
		paintMask[i] = ((eraser ? 255 : 0) * a + under * (255 - a)) / 255;
		return;
	}
	canvas[i] = oldPaintPixel(stroking ? strokeBase[i] : canvas[i], a);
}

static void oldStrokeBegin(void)
{
	size_t n = (size_t)CANVAS_W * CANVAS_H;
	if (paintMask) memcpy(strokeBase, paintMask, n);
	else           memcpy(strokeBase, canvas, n * 4);
	memset(strokeCov, 0, n);
	stroking = true;
}

static void oldStamp(int cx, int cy)
{
	int r = oldStampR, dim = 2 * r + 1;
	int x0 = cx - r, y0 = cy - r;

	int sx = x0 < 0 ? -x0 : 0;
	int sy = y0 < 0 ? -y0 : 0;
	int ex = (x0 + dim > CANVAS_W) ? CANVAS_W - x0 : dim;
	int ey = (y0 + dim > CANVAS_H) ? CANVAS_H - y0 : dim;
	if (sx >= ex || sy >= ey) return;
	docDirty(x0 + sx, y0 + sy, x0 + ex, y0 + ey);

	for (int y = sy; y < ey; y++) {
		const u8 *mrow = oldMask + y * OLD_DIM;
		for (int x = sx; x < ex; x++) {
			u32 a = mrow[x] * opacity / 255;
			if (a) oldPlot(x0 + x, y0 + y, a);
		}
	}
}

static float oldResidual;   // sobra de espacamento, atravessa os segmentos

static void oldSegment(float x0, float y0, float x1, float y1)
{
	float dx = x1 - x0, dy = y1 - y0;
	float len = sqrtf(dx * dx + dy * dy);
	if (len < 0.0001f) return;

	float sp = brushR * 0.5f;        // = width/4, com width = 2r
	if (sp < 1.0f) sp = 1.0f;

	float t = oldResidual;
	while (t <= len) {
		oldStamp((int)(x0 + dx * (t / len) + 0.5f),
		      (int)(y0 + dy * (t / len) + 0.5f));
		t += sp;
	}
	oldResidual = t - len;              // sem isso o traco engrossa a cada amostra
}

// O mesmo que oldSegment(), com a espessura indo de wa ate wb.
static void oldSegmentTaper(float x0, float y0, float x1, float y1, float wa, float wb, float *curR)
{
	float dx = x1 - x0, dy = y1 - y0;
	float len = sqrtf(dx * dx + dy * dy);
	if (len < 0.0001f) return;

	float t = oldResidual;
	while (t <= len) {
		float r = taperRadius(wa + (wb - wa) * t / len);
		if (r != *curR) oldBuildMaskF(*curR = r);
		oldStamp((int)(x0 + dx * (t / len) + 0.5f), (int)(y0 + dy * (t / len) + 0.5f));
		t += r < 2.0f ? 1.0f : r * 0.5f;
	}
	oldResidual = t - len;
}

// `m` nulo assa nos pixels da camada; senao, esconde aquele trecho da mascara.
static void oldBakePath(int li, const Path *p, u8 *m)
{
	if (p->count < 2) return;

	int   sR = brushR; u32 sC = brushRGB; bool sE = eraser; u32 *sCv = canvas;
	int   sO = opacity; bool sS = stroking;
	float sRes = oldResidual;
	u8   *sM = paintMask; bool sK = keepAlpha;
	const u8 *sSel = paintSel;
	paintMask = m;
	paintSel  = selFor(li, m != NULL);
	keepAlpha = !m && layer[li].kind == LK_RASTER && layer[li].alphaLock;

	brushR = p->width / 2;
	if (brushR < 1)     brushR = 1;
	if (brushR > MAX_R) brushR = MAX_R;
	brushRGB = p->rgba & 0xFFFFFF;
	opacity  = 255 - (p->rgba >> 24);
	eraser   = false;
	canvas   = layer[li].px;
	oldBuildMask(brushR);
	oldResidual = 0.0f;

	stroking = false;
	// contorno e preenchimento contam uma vez; com selecao, a borda suave dela
	// tambem nao pode somar
	if (opacity < 255 || paintSel) oldStrokeBegin();
	if (p->closed && p->filled) {
		memset(bakeMark, 0, (size_t)CANVAS_W * CANVAS_H * 4);
		pathFillPixels(p, bakeMark, CANVAS_W, CANVAS_H, CANVAS_W, 1);
		for (int i = 0; i < CANVAS_W * CANVAS_H; i++)
			if (bakeMark[i]) oldPlot(i % CANVAS_W, i / CANVAS_W, opacity);
	}

	float ax, ay;
	bool  taper = pathVariable(p);
	float curR = 0;
	bezierPoint(&p->n[0], &p->n[1], 0.0f, &ax, &ay);
	if (taper) oldBuildMaskF(curR = taperRadius(nodeWidth(p, 0)));
	oldStamp((int)(ax + 0.5f), (int)(ay + 0.5f));
	for (int s = 0; s < pathSegs(p); s++) {
		const Node *na = &p->n[s], *nb = &p->n[(s + 1) % p->count];
		float wa = nodeWidth(p, s), wb = nodeWidth(p, (s + 1) % p->count);
		int st = bezierSteps(na, nb);
		for (int k = 1; k <= st; k++) {
			float bx, by;
			bezierPoint(na, nb, (float)k / st, &bx, &by);
			if (taper)
				oldSegmentTaper(ax, ay, bx, by, wa + (wb - wa) * (k - 1) / st,
				             wa + (wb - wa) * k / st, &curR);
			else
				oldSegment(ax, ay, bx, by);
			ax = bx; ay = by;
		}
	}

	brushR = sR; brushRGB = sC; eraser = sE; canvas = sCv; oldResidual = sRes;
	opacity = sO; stroking = sS;
	paintMask = sM; keepAlpha = sK; paintSel = sSel;
	oldBuildMask(brushR);
}
