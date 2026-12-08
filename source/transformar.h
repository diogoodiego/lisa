// A tela das transformacoes: as alcas, a barra de baixo e a previa na GPU (o
// que flutua vira textura numa malha de 16 x 16). A conta esta em deforma.h; a
// CPU so reamostra uma vez, ao aplicar.
//
// Incluido por main.c depois de menu.h.

#pragma once
#include "malha_shbin.h"

#define MESH_N    16
#define AR_ROW_Y  (SB_Y - 28)      // linha de opcoes acima da barra

enum { XB_FREE, XB_DISTORT, XB_WARP, XB_FLIPH, XB_FLIPV, XB_TURN, XB_CANCEL, XB_APPLY, XB_N };
enum { LB_CANCEL = LQ_N, LB_APPLY, LB_N };
enum { GR_NONE, GR_ROT, GR_MOVE, GR_PAN, GR_HANDLE, GR_POINT = GR_HANDLE + 8 };

static float xfCx, xfCy, xfHw, xfHh, xfAng;      // livre: centro, meias medidas, giro
static Pt    xfPt[16];                           // distorcer (4) e deformar (16)
static int   xfGrab;

static int   lqMode = LQ_PUSH, lqRadius = 28;
static int   lqPen;                              // 0 fora, 1 primeira amostra, 2 arrastando
static bool  lqSliding;
static float lqLastX, lqLastY;

static DVLB_s         *meshDvlb;
static shaderProgram_s meshProg;
static int             meshProj;

static void meshInit(void)
{
	meshDvlb = DVLB_ParseFile((u32 *)malha_shbin, malha_shbin_size);
	shaderProgramInit(&meshProg);
	shaderProgramSetVsh(&meshProg, &meshDvlb->DVLE[0]);
	meshProj = shaderInstanceGetUniformLocation(meshProg.vertexShader, "projection");
}

static void meshFini(void)
{
	shaderProgramFree(&meshProg);
	DVLB_Free(meshDvlb);
}

// ------------------------------------------------------------- geometria

// O quadrilatero de agora: TL, TR, BR, BL.
static void xfQuad(Pt q[4])
{
	if (xfMode == XM_DISTORT) { memcpy(q, xfPt, 4 * sizeof(Pt)); return; }
	if (xfMode == XM_WARP) {
		q[0] = xfPt[0]; q[1] = xfPt[3]; q[2] = xfPt[15]; q[3] = xfPt[12];
		return;
	}
	float co = cosf(xfAng), si = sinf(xfAng);
	for (int i = 0; i < 4; i++) {
		float lx = (i == 1 || i == 2) ? xfHw : -xfHw, ly = i >= 2 ? xfHh : -xfHh;
		q[i] = (Pt){ xfCx + lx * co - ly * si, xfCy + lx * si + ly * co };
	}
}

// A alca i (as de HX/HY) da caixa girada.
static Pt xfHandle(int i)
{
	float lx = (HX[i] * 2 - 1) * xfHw, ly = (HY[i] * 2 - 1) * xfHh;
	float co = cosf(xfAng), si = sinf(xfAng);
	return (Pt){ xfCx + lx * co - ly * si, xfCy + lx * si + ly * co };
}

static Pt toScreen(Pt p) { return (Pt){ (p.x - vx) * vz, (p.y - vy) * vz }; }

// A bolinha de girar: alem do meio do lado de cima, em pixels de tela.
static Pt xfRotHandle(void)
{
	Pt top = toScreen(xfHandle(1));
	float out = xfHh < 0 ? -18 : 18;
	return (Pt){ top.x + sinf(xfAng) * out, top.y - cosf(xfAng) * out };
}

static void xfFromBox(float x0, float y0, float x1, float y1)
{
	xfCx = (x0 + x1) / 2; xfCy = (y0 + y1) / 2;
	xfHw = (x1 - x0) / 2; xfHh = (y1 - y0) / 2;
	xfAng = 0;
}

static void xfSetMode(int m)
{
	if (m == xfMode) return;
	Pt q[4];
	xfQuad(q);
	if (m == XM_WARP)         patchFrom(xfPt, q);
	else if (m == XM_DISTORT) memcpy(xfPt, q, 4 * sizeof(Pt));
	else xfFromBox(fminf(q[0].x, fminf(q[1].x, fminf(q[2].x, q[3].x))),
	               fminf(q[0].y, fminf(q[1].y, fminf(q[2].y, q[3].y))),
	               fmaxf(q[0].x, fmaxf(q[1].x, fmaxf(q[2].x, q[3].x))),
	               fmaxf(q[0].y, fmaxf(q[1].y, fmaxf(q[2].y, q[3].y))));
	xfMode = m;
}

// Nada saiu do lugar?
static bool xfStill(void)
{
	Pt r[4], c[16], q[4];
	boxCorners(flBox, r);
	if (xfMode == XM_WARP) {
		patchFrom(c, r);
		for (int i = 0; i < 16; i++)
			if (fabsf(c[i].x - xfPt[i].x) > 0.01f || fabsf(c[i].y - xfPt[i].y) > 0.01f) return false;
		return true;
	}
	xfQuad(q);
	for (int i = 0; i < 4; i++)
		if (fabsf(r[i].x - q[i].x) > 0.01f || fabsf(r[i].y - q[i].y) > 0.01f) return false;
	return true;
}

// ----------------------------------------------------------------- sessao

static void xformEnter(int mode)
{
	const char *err = floatBegin(true);
	if (err) { lockWarn(err); return; }
	if (!vtGet(VT_FLOAT)) { floatCancel(); lockWarn(OP_MEMORY); return; }
	vistaUpload(&vtTex[VT_FLOAT], flSrc);
	xfFromBox(flBox[0], flBox[1], flBox[2], flBox[3]);
	xfMode = XM_FREE;
	xfSetMode(mode);
	xfGrab = GR_NONE;
}

static void liquifyEnter(void)
{
	const char *err = liquifyBegin();
	if (err) { lockWarn(err); return; }
	xfMode = XM_LIQUIFY;
	lqPen = 0;
	lqSliding = false;
}

static void xformCancel(void)
{
	if (xfMode == XM_LIQUIFY) liquifyCancel();
	else if (xfMode)          floatCancel();
	xfMode = XM_OFF;
	xfGrab = GR_NONE;
}

// Aplica o que estiver aberto. Trocar de ferramenta ou abrir o menu aplica.
static void xformFinish(void)
{
	if (!xfMode) return;
	if (xfMode != XM_LIQUIFY && xfStill()) { xformCancel(); return; }
	busyDraw();
	const char *err;
	if (xfMode == XM_LIQUIFY) {
		err = liquifyCommit();
	} else {
		Pt q[4];
		xfQuad(q);
		err = floatCommit(q, xfMode == XM_WARP ? xfPt : NULL);
	}
	if (err) { lockWarn(err); xformCancel(); return; }
	xfMode = XM_OFF;
	xfGrab = GR_NONE;
}

// ----------------------------------------------------------------- gestos

static void xfShift(float dx, float dy)
{
	if (xfMode == XM_FREE) { xfCx += dx; xfCy += dy; return; }
	for (int i = 0; i < 16; i++) { xfPt[i].x += dx; xfPt[i].y += dy; }
}

// Espelhar (axis 0: troca os lados; 1: de ponta-cabeca) ou girar 90 (2), em
// volta do centro.
static void xfFlip(int axis)
{
	if (xfMode == XM_FREE) {
		if (axis == 2) { xfAng += 1.5707963f; return; }
		xfAng = -xfAng;
		if (axis == 0) xfHw = -xfHw;
		else           xfHh = -xfHh;
		return;
	}
	Pt q[4];
	xfQuad(q);
	float cx = (q[0].x + q[1].x + q[2].x + q[3].x) / 4, cy = (q[0].y + q[1].y + q[2].y + q[3].y) / 4;
	for (int i = 0; i < (xfMode == XM_WARP ? 16 : 4); i++) {
		float x = xfPt[i].x - cx, y = xfPt[i].y - cy;
		xfPt[i] = axis == 0 ? (Pt){ cx - x, cy + y } : axis == 1 ? (Pt){ cx + x, cy - y }
		                                             : (Pt){ cx - y, cy + x };
	}
}

static bool xfInside(float x, float y)
{
	static const u8 rim[12] = { 0, 1, 2, 3, 7, 11, 15, 14, 13, 12, 8, 4 };
	Pt q[12];
	int n = 4;
	if (xfMode == XM_WARP) { n = 12; for (int i = 0; i < n; i++) q[i] = xfPt[rim[i]]; }
	else xfQuad(q);
	bool in = false;
	for (int i = 0, j = n - 1; i < n; j = i++)
		if ((q[i].y > y) != (q[j].y > y) &&
		    x < q[i].x + (y - q[i].y) * (q[j].x - q[i].x) / (q[j].y - q[i].y))
			in = !in;
	return in;
}

// O que a caneta pegou, em pixels de tela.
static int xfPick(float sx, float sy)
{
	float best = 12 * 12;
	int hit = GR_NONE;
	#define TRY(p, code) do { Pt s_ = (p); float d_ = (s_.x - sx) * (s_.x - sx) + (s_.y - sy) * (s_.y - sy); \
		if (d_ < best) { best = d_; hit = (code); } } while (0)
	if (xfMode == XM_FREE) {
		TRY(xfRotHandle(), GR_ROT);
		for (int i = 0; i < 8; i++) TRY(toScreen(xfHandle(i)), GR_HANDLE + i);
	} else {
		for (int i = 0; i < (xfMode == XM_WARP ? 16 : 4); i++) TRY(toScreen(xfPt[i]), GR_POINT + i);
	}
	#undef TRY
	if (hit) return hit;
	return xfInside(vx + sx / vz, vy + sy / vz) ? GR_MOVE : GR_PAN;
}

static void xfBarPress(int b)
{
	switch (b) {
	case XB_FREE: case XB_DISTORT: case XB_WARP: xfSetMode(XM_FREE + b); break;
	case XB_FLIPH:  xfFlip(0); break;
	case XB_FLIPV:  xfFlip(1); break;
	case XB_TURN:   xfFlip(2); break;
	case XB_CANCEL: xformCancel(); break;
	case XB_APPLY:  xformFinish(); break;
	}
}

static void liquifyInput(u32 kDown, u32 kHeld)
{
	touchPosition t = { 0, 0 };
	if (!(kHeld & KEY_TOUCH)) { lqPen = 0; lqSliding = false; return; }
	hidTouchRead(&t);
	#define SIZE_AT(x) do { int v_ = 8 + ((x) - 70) * 56 / 190; \
		lqRadius = v_ < 8 ? 8 : v_ > 64 ? 64 : v_; } while (0)
	if (kDown & KEY_TOUCH) {
		lqPen = 0;
		if (t.py >= SB_Y) {
			int b = t.px / (SCR_W / LB_N);
			if (b < LQ_N)            lqMode = b;
			else if (b == LB_CANCEL) xformCancel();
			else                     xformFinish();
			swallow = true;
		} else if (t.py >= AR_ROW_Y) {
			lqSliding = true;
			SIZE_AT(t.px);
		} else {
			lqPen = 1;
		}
		return;
	}
	if (lqSliding) { SIZE_AT(t.px); return; }
	#undef SIZE_AT
	if (!lqPen) return;
	float x = vx + t.px / vz, y = vy + t.py / vz;
	float r = lqRadius;
	if (lqPen == 2) {
		float mx = x - lqLastX, my = y - lqLastY;
		if (lqMode == LQ_PUSH) {
			// um salto grande vira varios passos, senao o empurrao rasga
			float len = sqrtf(mx * mx + my * my);
			int steps = (int)(len / (r / 4)) + 1;
			if (steps > 6) steps = 6;
			for (int i = 1; i <= steps && len > 0.01f; i++)
				liquifyDab(LQ_PUSH, lqLastX + mx * i / steps, lqLastY + my * i / steps, r,
				           mx / steps, my / steps);
		} else {
			liquifyDab(lqMode, x, y, r, 0, 0);     // parada, a caneta continua agindo
		}
	}
	lqPen = 2;
	lqLastX = x; lqLastY = y;
}

static void xformInput(u32 kDown, u32 kHeld)
{
	static float sx, sy, c0x, c0y, hw0, hh0, a0;
	static Pt start[16];

	if (xfMode == XM_LIQUIFY) { liquifyInput(kDown, kHeld); return; }

	// o D-pad anda um pixel, para o que a caneta nao acerta
	if (kDown & KEY_DLEFT)  xfShift(-1, 0);
	if (kDown & KEY_DRIGHT) xfShift(1, 0);
	if (kDown & KEY_DUP)    xfShift(0, -1);
	if (kDown & KEY_DDOWN)  xfShift(0, 1);

	if (!(kHeld & KEY_TOUCH)) { xfGrab = GR_NONE; hand = false; return; }
	touchPosition t;
	hidTouchRead(&t);
	float x = vx + t.px / vz, y = vy + t.py / vz;
	if (kDown & KEY_TOUCH) {
		xfGrab = GR_NONE;
		if (t.py >= SB_Y) { xfBarPress(t.px / (SCR_W / XB_N)); swallow = true; return; }
		xfGrab = xfPick(t.px, t.py);
		sx = x; sy = y;
		c0x = xfCx; c0y = xfCy; hw0 = xfHw; hh0 = xfHh; a0 = xfAng;
		memcpy(start, xfPt, sizeof start);
		hand = xfGrab == GR_PAN;
		handMoved = false;
		handX = t.px; handY = t.py;
		return;
	}
	float dx = x - sx, dy = y - sy;
	if (xfGrab == GR_PAN) {
		handDrag(t.px, t.py);
	} else if (xfGrab == GR_MOVE) {
		if (xfMode == XM_FREE) { xfCx = c0x + dx; xfCy = c0y + dy; }
		else for (int i = 0; i < 16; i++) xfPt[i] = (Pt){ start[i].x + dx, start[i].y + dy };
	} else if (xfGrab == GR_ROT) {
		float a = a0 + atan2f(y - c0y, x - c0x) - atan2f(sy - c0y, sx - c0x);
		if (kHeld & KEY_R) a = lrintf(a / 0.2617994f) * 0.2617994f;     // de 15 em 15
		xfAng = a;
	} else if (xfGrab >= GR_POINT) {
		int i = xfGrab - GR_POINT;
		Pt next = { start[i].x + dx, start[i].y + dy };
		if (xfMode == XM_DISTORT) {
			Pt q[4];
			memcpy(q, xfPt, sizeof q);
			q[i] = next;
			if (!quadConvex(q)) return;       // dobrado, a conta nao fecha
		}
		xfPt[i] = next;
	} else if (xfGrab >= GR_HANDLE) {
		// o ponto oposto fica parado; a conta e nos eixos da caixa
		int i = xfGrab - GR_HANDLE;
		float kx = HX[i] * 2 - 1, ky = HY[i] * 2 - 1;      // -1, 0 ou 1
		float co = cosf(a0), si = sinf(a0);
		float ox = c0x - kx * hw0 * co + ky * hh0 * si, oy = c0y - kx * hw0 * si - ky * hh0 * co;
		float hx = c0x + kx * hw0 * co - ky * hh0 * si, hy = c0y + kx * hw0 * si + ky * hh0 * co;
		float px = hx + dx - ox, py = hy + dy - oy;
		float w = kx ? (px * co + py * si) * kx / 2 : hw0;
		float h = ky ? (py * co - px * si) * ky / 2 : hh0;
		if ((kHeld & KEY_R) && hw0 && hh0) {                  // mantem a proporcao
			float a = w / hw0, b = h / hh0;
			float k = !kx ? b : !ky ? a : fabsf(a) > fabsf(b) ? a : b;
			w = hw0 * k; h = hh0 * k;
		}
		if (fabsf(w) < 0.5f) w = w < 0 ? -0.5f : 0.5f;
		if (fabsf(h) < 0.5f) h = h < 0 ? -0.5f : 0.5f;
		xfHw = w; xfHh = h;
		xfCx = ox + kx * w * co - ky * h * si;
		xfCy = oy + kx * w * si + ky * h * co;
	}
}

// ----------------------------------------------------------------- desenho

// O que flutua, como textura numa malha; (ox, oy, s) leva do canvas a tela de
// `width` x 240 que esta sendo desenhada.
static void meshDraw(float ox, float oy, float s, float z)
{
	static Pt p[MESH_N + 1][MESH_N + 1];
	if (xfMode == XM_OFF || xfMode == XM_LIQUIFY || !vtReady[VT_FLOAT]) return;
	if (xfMode == XM_WARP) {
		for (int j = 0; j <= MESH_N; j++)
			for (int i = 0; i <= MESH_N; i++)
				p[j][i] = patchAt(xfPt, (float)i / MESH_N, (float)j / MESH_N);
	} else {
		Pt r[4], q[4];
		double h[8];
		boxCorners(flBox, r);
		xfQuad(q);
		if (!homography(r, q, h)) return;
		for (int j = 0; j <= MESH_N; j++)
			for (int i = 0; i <= MESH_N; i++)
				p[j][i] = homMap(h, flBox[0] + (flBox[2] - flBox[0]) * (float)i / MESH_N,
				                    flBox[1] + (flBox[3] - flBox[1]) * (float)j / MESH_N);
	}

	C2D_Flush();
	C3D_BindProgram(&meshProg);
	C3D_AttrInfo *attr = C3D_GetAttrInfo();
	AttrInfo_Init(attr);
	AttrInfo_AddLoader(attr, 0, GPU_FLOAT, 3);
	AttrInfo_AddLoader(attr, 1, GPU_FLOAT, 2);
	C3D_Mtx proj;
	Mtx_OrthoTilt(&proj, 0.0f, vistaSceneW, 240.0f, 0.0f, 1.0f, -1.0f, true);
	C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, meshProj, &proj);
	C3D_TexBind(0, &vtTex[VT_FLOAT]);
	for (int i = 0; i < 6; i++) C3D_TexEnvInit(C3D_GetTexEnv(i));
	C3D_TexEnv *env = C3D_GetTexEnv(0);
	C3D_TexEnvSrc(env, C3D_RGB, GPU_TEXTURE0, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
	C3D_TexEnvFunc(env, C3D_RGB, GPU_REPLACE);
	C3D_TexEnvSrc(env, C3D_Alpha, GPU_TEXTURE0, GPU_CONSTANT, GPU_CONSTANT);
	C3D_TexEnvFunc(env, C3D_Alpha, GPU_MODULATE);
	C3D_TexEnvColor(env, 0x00FFFFFFu | ((u32)layer[active].opacity << 24));

	float tw = 1.0f / texW, th = 1.0f / texH;
	C3D_ImmDrawBegin(GPU_TRIANGLES);
	for (int j = 0; j < MESH_N; j++)
		for (int i = 0; i < MESH_N; i++) {
			static const u8 corner[6][2] = { { 0, 0 }, { 1, 0 }, { 0, 1 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
			for (int k = 0; k < 6; k++) {
				int a = i + corner[k][0], b = j + corner[k][1];
				float u = flBox[0] + (flBox[2] - flBox[0]) * (float)a / MESH_N;
				float v = flBox[1] + (flBox[3] - flBox[1]) * (float)b / MESH_N;
				C3D_ImmSendAttrib(ox + p[b][a].x * s, oy + p[b][a].y * s, z, 0.0f);
				C3D_ImmSendAttrib(u * tw, 1.0f - v * th, 0.0f, 0.0f);
			}
		}
	C3D_ImmDrawEnd();
	C2D_Prepare();                     // devolve o estado da citro2d
	C2D_SceneBegin(vistaScene);
}

static void xfDot(Pt p, float r, float z)
{
	C2D_DrawCircleSolid(p.x, p.y, z, r, UI_ACCENT);
	C2D_DrawCircleSolid(p.x, p.y, z + 0.005f, r - 2, UI_WHITE);
}

static void xfEdge(Pt a, Pt b)
{
	C2D_DrawLine(a.x, a.y, UI_ACCENT, b.x, b.y, UI_ACCENT, 1.2f, 0.9f);
}

static void xfBarDraw(C2D_TextBuf buf)
{
	static const char *xf[XB_N] = { "Livre", "Distor.", "Deform.", "Esp. H", "Esp. V", "90\xC2\xB0",
	                                "Cancelar", "Aplicar" };
	static const u8 xfIcon[XB_N] = { IC_GRAB, IC_NODES, IC_CURVE, IC_PREVNEXT, IC_ORDER, IC_ROTATE,
	                                 IC_BACK, IC_CHECK };
	static const char *lq[LB_N] = { "Puxar", "Girar D", "Girar E", "Apertar", "Inflar", "Repor",
	                                "Cancelar", "Aplicar" };
	static const u8 lqIcon[LB_N] = { IC_PAN, IC_ROTATE, IC_LOOP, IC_GROUP, IC_SHAPES, IC_UNDO,
	                                 IC_BACK, IC_CHECK };
	bool liq = xfMode == XM_LIQUIFY;
	float w = (float)SCR_W / XB_N;
	C2D_DrawRectSolid(0, SB_Y, 0.96f, SCR_W, SCR_H - SB_Y, UI_SURF);
	for (int i = 0; i < XB_N; i++) {
		bool on = liq ? i == lqMode : i == xfMode - XM_FREE;
		u32 fg = on ? UI_BG : UI_TEXT;
		if (on) uiRound(i * w + 1, SB_Y + 2, w - 2, SCR_H - SB_Y - 4, 5, UI_TEXT, 0.965f);
		C2D_Text t;
		float tw = uiTextW(buf, &t, liq ? lq[i] : xf[i], 0.38f);
		uiIcon(liq ? lqIcon[i] : xfIcon[i], i * w + w / 2 - 7, SB_Y + 4, fg, 0.97f);
		uiText(&t, i * w + (w - tw) / 2, SB_Y + 21, 0.97f, 0.38f, fg);
	}
	if (!liq) return;
	C2D_DrawRectSolid(0, AR_ROW_Y, 0.96f, SCR_W, SB_Y - AR_ROW_Y, UI_SURF);
	float k = (lqRadius - 8) / 56.0f;
	menuLabel(buf, "Tamanho", 8, AR_ROW_Y + 7, UI_MUTED);
	C2D_DrawRectSolid(70, AR_ROW_Y + 12, 0.965f, 190, 4, UI_TRACK);
	C2D_DrawRectSolid(70, AR_ROW_Y + 12, 0.966f, 190 * k, 4, UI_MUTED);
	C2D_DrawCircleSolid(70 + 190 * k, AR_ROW_Y + 14, 0.97f, 7, UI_TEXT);
	char s[12];
	snprintf(s, sizeof s, "%d", lqRadius * 2);
	menuLabel(buf, s, 272, AR_ROW_Y + 7, UI_TEXT);
}

// Alcas e barra, sobre o canvas da tela de baixo.
static void xformDraw(C2D_TextBuf buf)
{
	if (xfMode == XM_LIQUIFY) {
		if (lqPen) {
			touchPosition t;
			hidTouchRead(&t);
			uiRing(t.px, t.py, lqRadius * vz, 0.9f);
		} else {
			if (lqSliding) uiRing(SCR_W / 2, SCR_H / 2, lqRadius * vz, 0.9f);
			xfBarDraw(buf);
		}
		return;
	}
	if (xfMode == XM_WARP) {
		for (int line = 0; line < 4; line++)
			for (int dir = 0; dir < 2; dir++) {
				Pt a = toScreen(xfPt[dir ? line : line * 4]);
				for (int i = 1; i <= 12; i++) {
					float u = i / 12.0f, v = line / 3.0f;
					Pt b = toScreen(dir ? patchAt(xfPt, v, u) : patchAt(xfPt, u, v));
					xfEdge(a, b);
					a = b;
				}
			}
		for (int i = 0; i < 16; i++) xfDot(toScreen(xfPt[i]), 4.5f, 0.91f);
	} else {
		Pt q[4];
		xfQuad(q);
		for (int i = 0; i < 4; i++) xfEdge(toScreen(q[i]), toScreen(q[(i + 1) & 3]));
		if (xfMode == XM_DISTORT) {
			for (int i = 0; i < 4; i++) xfDot(toScreen(q[i]), 6, 0.91f);
		} else {
			for (int i = 0; i < 8; i++) {
				Pt p = toScreen(xfHandle(i));
				C2D_DrawRectSolid(p.x - 4, p.y - 4, 0.91f, 8, 8, UI_ACCENT);
				C2D_DrawRectSolid(p.x - 2.5f, p.y - 2.5f, 0.915f, 5, 5, UI_WHITE);
			}
			Pt r = xfRotHandle();
			xfEdge(toScreen(xfHandle(1)), r);
			xfDot(r, 6, 0.92f);
		}
	}
	if (!xfGrab) xfBarDraw(buf);
}
