// Contas de cor, sem GPU: a paleta e o motor de pincel usam as mesmas.
#pragma once
#include <3ds.h>
#include <math.h>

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
