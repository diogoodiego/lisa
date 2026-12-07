// Paleta e cor. Separado do main so para o main continuar legivel.
#pragma once
#include <3ds.h>
#include <citro2d.h>
#include <math.h>

// Layout do modal, em pixels de canvas (320x240)
#define PK_X   20
#define PK_Y   20
#define PK_W   280
#define PK_H   205
#define WI_X   52       // espessura: barra e campo numerico
#define WI_Y   28
#define WI_W   180
#define WI_H   20
#define NUM_X  242
#define NUM_W  50
#define WI_MAXR 32
#define SV_X   30
#define SV_Y   56
#define SV_SZ  100
#define HU_X   140
#define HU_Y   56
#define HU_W   20
#define HU_H   100
#define PV_X   175
#define PV_Y   56
#define PV_SZ  40
#define OP_X   175      // opacidade
#define OP_Y   112
#define OP_W   115
#define OP_H   18
#define DR_X   228      // conta-gotas
#define DR_Y   56
#define DR_W   40
#define DR_H   40
#define SW_X   30
#define SW_Y   165
#define SW_W   30
#define SW_H   26

// Swatches em HSV: assim escolher um deles mantem a roda coerente, sem
// precisar do caminho inverso RGB->HSV.
static const float swatch[16][3] = {
	{   0, 0.00f, 0.00f }, {   0, 0.00f, 0.25f }, {   0, 0.00f, 0.50f }, {   0, 0.00f, 0.75f },
	{   0, 0.00f, 1.00f }, {  25, 0.55f, 0.55f }, {  28, 0.35f, 0.85f }, {  18, 0.70f, 0.95f },
	{   0, 0.85f, 0.90f }, {  32, 0.90f, 0.95f }, {  50, 0.85f, 0.95f }, { 100, 0.75f, 0.70f },
	{ 160, 0.70f, 0.70f }, { 205, 0.80f, 0.85f }, { 250, 0.65f, 0.65f }, { 300, 0.60f, 0.75f },
};

static u32 hsv2rgb(float h, float s, float v)
{
	h = fmodf(h, 360.0f); if (h < 0) h += 360.0f;
	float c = v * s;
	float x = c * (1.0f - fabsf(fmodf(h / 60.0f, 2.0f) - 1.0f));
	float m = v - c, r, g, b;
	if      (h <  60) { r = c; g = x; b = 0; }
	else if (h < 120) { r = x; g = c; b = 0; }
	else if (h < 180) { r = 0; g = c; b = x; }
	else if (h < 240) { r = 0; g = x; b = c; }
	else if (h < 300) { r = x; g = 0; b = c; }
	else              { r = c; g = 0; b = x; }
	return ((u32)((r + m) * 255.0f + 0.5f) << 16) |
	       ((u32)((g + m) * 255.0f + 0.5f) <<  8) |
	        (u32)((b + m) * 255.0f + 0.5f);
}

// Caminho inverso, para o conta-gotas deixar os marcadores coerentes.
static void rgb2hsv(u32 rgb, float *h, float *s, float *v)
{
	float r = ((rgb >> 16) & 0xFF) / 255.0f, g = ((rgb >> 8) & 0xFF) / 255.0f, b = (rgb & 0xFF) / 255.0f;
	float hi = fmaxf(r, fmaxf(g, b)), lo = fminf(r, fminf(g, b)), d = hi - lo;
	*v = hi;
	*s = hi > 0 ? d / hi : 0;
	if (d <= 0) return;                   // cinza: mantem o matiz anterior
	float x = hi == r ? (g - b) / d : hi == g ? (b - r) / d + 2 : (r - g) / d + 4;
	*h = x < 0 ? x * 60 + 360 : x * 60;
}

static inline u32 c2d_of(u32 rgb)
{
	return C2D_Color32((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF, 0xFF);
}

enum { PICK_NONE, PICK_DROPPER, PICK_TYPE };    // o que o toque pediu

static int pickerTouch(int x, int y, float *h, float *s, float *v, int *opacity, int *radius)
{
	if (x >= DR_X && x < DR_X + DR_W && y >= DR_Y && y < DR_Y + DR_H) return PICK_DROPPER;
	if (x >= NUM_X && x < NUM_X + NUM_W && y >= WI_Y && y < WI_Y + WI_H) return PICK_TYPE;
	if (x >= WI_X - 6 && x < WI_X + WI_W + 6 && y >= WI_Y - 3 && y < WI_Y + WI_H + 3) {
		int r = 1 + ((x - WI_X) * (WI_MAXR - 1) + (WI_W - 1) / 2) / (WI_W - 1);
		*radius = r < 1 ? 1 : r > WI_MAXR ? WI_MAXR : r;
		return PICK_NONE;
	}
	if (x >= OP_X - 4 && x < OP_X + OP_W + 4 && y >= OP_Y - 4 && y < OP_Y + OP_H + 4) {
		int o = (x - OP_X) * 255 / (OP_W - 1);
		*opacity = o < 12 ? 12 : o > 255 ? 255 : o;     // nunca invisivel
		return PICK_NONE;
	}
	if (x >= SV_X && x < SV_X + SV_SZ && y >= SV_Y && y < SV_Y + SV_SZ) {
		*s = (float)(x - SV_X) / (SV_SZ - 1);
		*v = 1.0f - (float)(y - SV_Y) / (SV_SZ - 1);
		return PICK_NONE;
	}
	if (x >= HU_X && x < HU_X + HU_W && y >= HU_Y && y < HU_Y + HU_H) {
		*h = 360.0f * (float)(y - HU_Y) / (HU_H - 1);
		return PICK_NONE;
	}
	for (int i = 0; i < 16; i++) {
		int sx = SW_X + (i % 8) * SW_W, sy = SW_Y + (i / 8) * (SW_H + 2);
		if (x >= sx && x < sx + SW_W - 2 && y >= sy && y < sy + SW_H - 2) {
			*h = swatch[i][0]; *s = swatch[i][1]; *v = swatch[i][2];
			return PICK_NONE;
		}
	}
	return PICK_NONE;
}

static void pickerDraw(float h, float s, float v, int opacity, int radius)
{
	C2D_DrawRectSolid(0, 0, 0.5f, 320, 240, C2D_Color32(0, 0, 0, 0x90));
	C2D_DrawRectSolid(PK_X, PK_Y, 0.55f, PK_W, PK_H, C2D_Color32(0x28, 0x26, 0x24, 0xFF));

	// Quadrado saturacao x valor: um quad com cor por canto resolve inteiro
	u32 pure  = c2d_of(hsv2rgb(h, 1.0f, 1.0f));
	u32 white = C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF);
	u32 black = C2D_Color32(0, 0, 0, 0xFF);
	C2D_DrawRectangle(SV_X, SV_Y, 0.6f, SV_SZ, SV_SZ, white, pure, black, black);

	// Faixa de matiz: seis quads
	for (int i = 0; i < 6; i++) {
		u32 a = c2d_of(hsv2rgb(i * 60.0f,       1.0f, 1.0f));
		u32 b = c2d_of(hsv2rgb((i + 1) * 60.0f, 1.0f, 1.0f));
		C2D_DrawRectangle(HU_X, HU_Y + i * (HU_H / 6.0f), 0.6f,
		                  HU_W, HU_H / 6.0f, a, a, b, b);
	}

	// Marcadores
	float mx = SV_X + s * (SV_SZ - 1), my = SV_Y + (1.0f - v) * (SV_SZ - 1);
	C2D_DrawCircleSolid(mx, my, 0.65f, 5.0f, C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF));
	C2D_DrawCircleSolid(mx, my, 0.7f,  3.0f, c2d_of(hsv2rgb(h, s, v)));
	float hy = HU_Y + (h / 360.0f) * (HU_H - 1);
	C2D_DrawRectSolid(HU_X - 3, hy - 2, 0.65f, HU_W + 6, 4, C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF));

	C2D_DrawRectSolid(PV_X - 2, PV_Y - 2, 0.6f, PV_SZ + 4, PV_SZ + 4,
	                  C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF));
	C2D_DrawRectSolid(PV_X, PV_Y, 0.65f, PV_SZ, PV_SZ, c2d_of(hsv2rgb(h, s, v)));

	// espessura: a cunha mostra o traco engrossando; o campo abre o teclado
	u32 paper = C2D_Color32(0xE8, 0xE4, 0xDC, 0xFF), dim = C2D_Color32(0x6A, 0x66, 0x60, 0xFF);
	C2D_DrawLine(30, WI_Y + 5, paper, 44, WI_Y + 5, paper, 1.0f, 0.6f);
	C2D_DrawLine(30, WI_Y + 14, paper, 44, WI_Y + 14, paper, 5.0f, 0.6f);
	C2D_DrawTriangle(WI_X, WI_Y + 10, dim, WI_X + WI_W, WI_Y + 2, dim, WI_X + WI_W, WI_Y + 18, dim, 0.6f);
	float kx = WI_X + (radius - 1) * (float)(WI_W - 1) / (WI_MAXR - 1);
	C2D_DrawRectSolid(kx - 3, WI_Y, 0.65f, 6, WI_H, C2D_Color32(0xD2, 0x62, 0x2E, 0xFF));
	C2D_DrawRectSolid(NUM_X, WI_Y, 0.6f, NUM_W, WI_H, paper);

	// opacidade: do transparente ao cheio, sobre branco
	u32 full = c2d_of(hsv2rgb(h, s, v));
	u32 none = full & 0x00FFFFFF;
	C2D_DrawRectSolid(OP_X, OP_Y, 0.6f, OP_W, OP_H, C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF));
	C2D_DrawRectangle(OP_X, OP_Y, 0.62f, OP_W, OP_H, none, full, none, full);
	C2D_DrawRectSolid(OP_X + opacity * (OP_W - 1) / 255 - 2, OP_Y - 3, 0.65f, 4, OP_H + 6,
	                  C2D_Color32(0x80, 0x80, 0x80, 0xFF));

	// conta-gotas
	u32 ink = C2D_Color32(0x26, 0x24, 0x22, 0xFF);
	C2D_DrawRectSolid(DR_X, DR_Y, 0.6f, DR_W, DR_H, C2D_Color32(0xE8, 0xE4, 0xDC, 0xFF));
	C2D_DrawLine(DR_X + 11, DR_Y + 29, ink, DR_X + 25, DR_Y + 15, ink, 4.0f, 0.65f);
	C2D_DrawCircleSolid(DR_X + 27, DR_Y + 13, 0.65f, 5.0f, ink);

	for (int i = 0; i < 16; i++) {
		int sx = SW_X + (i % 8) * SW_W, sy = SW_Y + (i / 8) * (SW_H + 2);
		C2D_DrawRectSolid(sx, sy, 0.6f, SW_W - 2, SW_H - 2,
		                  c2d_of(hsv2rgb(swatch[i][0], swatch[i][1], swatch[i][2])));
	}
}
