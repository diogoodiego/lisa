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
#define SV_X   30
#define SV_Y   35
#define SV_SZ  120
#define HU_X   160
#define HU_Y   35
#define HU_W   20
#define HU_H   120
#define PV_X   195
#define PV_Y   35
#define PV_SZ  40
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

static inline u32 c2d_of(u32 rgb)
{
	return C2D_Color32((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF, 0xFF);
}

// Devolve true se o toque foi consumido pela paleta.
static bool pickerTouch(int x, int y, float *h, float *s, float *v)
{
	if (x >= SV_X && x < SV_X + SV_SZ && y >= SV_Y && y < SV_Y + SV_SZ) {
		*s = (float)(x - SV_X) / (SV_SZ - 1);
		*v = 1.0f - (float)(y - SV_Y) / (SV_SZ - 1);
		return true;
	}
	if (x >= HU_X && x < HU_X + HU_W && y >= HU_Y && y < HU_Y + HU_H) {
		*h = 360.0f * (float)(y - HU_Y) / (HU_H - 1);
		return true;
	}
	for (int i = 0; i < 16; i++) {
		int sx = SW_X + (i % 8) * SW_W, sy = SW_Y + (i / 8) * (SW_H + 2);
		if (x >= sx && x < sx + SW_W - 2 && y >= sy && y < sy + SW_H - 2) {
			*h = swatch[i][0]; *s = swatch[i][1]; *v = swatch[i][2];
			return true;
		}
	}
	return true;   // dentro do modal: engole o toque de qualquer jeito
}

static void pickerDraw(float h, float s, float v)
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

	for (int i = 0; i < 16; i++) {
		int sx = SW_X + (i % 8) * SW_W, sy = SW_Y + (i / 8) * (SW_H + 2);
		C2D_DrawRectSolid(sx, sy, 0.6f, SW_W - 2, SW_H - 2,
		                  c2d_of(hsv2rgb(swatch[i][0], swatch[i][1], swatch[i][2])));
	}
}
