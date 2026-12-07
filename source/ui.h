// Icones e legenda dos botoes. Tudo em primitivas: sem fonte de icones nem
// textura. Uma tinta, um neutro e um destaque em todo o app.
#pragma once
#include <3ds.h>
#include <citro2d.h>
#include <stdio.h>
#include <string.h>

#define UI_INK    C2D_Color32(0x26, 0x24, 0x22, 0xFF)
#define UI_PAPER  C2D_Color32(0xE8, 0xE4, 0xDC, 0xFF)
#define UI_LINE   C2D_Color32(0xC4, 0xC0, 0xB8, 0xFF)
#define UI_WHITE  C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF)
#define UI_ACCENT C2D_Color32(0xD2, 0x62, 0x2E, 0xFF)
#define UI_OK     C2D_Color32(0x4C, 0x8A, 0x4E, 0xFF)
#define UI_BAD    C2D_Color32(0xB0, 0x3A, 0x34, 0xFF)

enum {
	IC_NONE, IC_UNDO, IC_REDO, IC_SIZE, IC_LAYERS, IC_ERASER, IC_PALETTE, IC_SELECT,
	IC_MENU, IC_ZOOM, IC_PAN, IC_NODES, IC_TRASH, IC_ROTATE, IC_FILL, IC_PLUS,
	IC_CURVE, IC_LOOP, IC_GRAB, IC_WIDTH, IC_ORDER, IC_BACK, IC_CHECK,
	IC_OPEN, IC_COPY, IC_PENCIL, IC_PLAY, IC_PAUSE, IC_POWER, IC_PREVNEXT, IC_DROPPER,
	IC_RECT, IC_ELLIPSE, IC_LINE, IC_LOCK      // as tres formas ficam juntas
};

static void ln(float x0, float y0, float x1, float y1, u32 c, float z)
{
	C2D_DrawLine(x0, y0, c, x1, y1, c, 1.6f, z);
}
static void box(float x, float y, float w, float h, u32 c, float z)
{
	ln(x, y, x + w, y, c, z); ln(x + w, y, x + w, y + h, c, z);
	ln(x + w, y + h, x, y + h, c, z); ln(x, y + h, x, y, c, z);
}
static void tri(float x0, float y0, float x1, float y1, float x2, float y2, u32 c, float z)
{
	C2D_DrawTriangle(x0, y0, c, x1, y1, c, x2, y2, c, z);
}

// Icone numa caixa de 14x14 com canto em (x,y)
static void uiIcon(int id, float x, float y, u32 c, float z)
{
	switch (id) {
	case IC_UNDO: ln(x+3,y+5,x+11,y+5,c,z); ln(x+11,y+5,x+11,y+11,c,z); ln(x+11,y+11,x+5,y+11,c,z);
		tri(x,y+5,x+5,y+1,x+5,y+9,c,z); break;
	case IC_REDO: ln(x+11,y+5,x+3,y+5,c,z); ln(x+3,y+5,x+3,y+11,c,z); ln(x+3,y+11,x+9,y+11,c,z);
		tri(x+14,y+5,x+9,y+1,x+9,y+9,c,z); break;
	case IC_SIZE: C2D_DrawCircleSolid(x+3,y+10,z,2,c); C2D_DrawCircleSolid(x+10,y+6,z,4.5f,c); break;
	case IC_LAYERS: box(x+1,y+5,8,8,c,z); ln(x+5,y+5,x+5,y+1,c,z); ln(x+5,y+1,x+13,y+1,c,z);
		ln(x+13,y+1,x+13,y+9,c,z); ln(x+13,y+9,x+9,y+9,c,z); break;
	case IC_ERASER: ln(x+1,y+9,x+8,y+2,c,z); ln(x+8,y+2,x+13,y+7,c,z); ln(x+13,y+7,x+7,y+13,c,z);
		ln(x+7,y+13,x+5,y+13,c,z); ln(x+5,y+13,x+1,y+9,c,z); ln(x+4,y+6,x+10,y+11,c,z); break;
	case IC_PALETTE: C2D_DrawRectSolid(x+1,y+1,z,5,5,c); box(x+8,y+1,5,5,c,z); box(x+1,y+8,5,5,c,z);
		C2D_DrawRectSolid(x+8,y+8,z,5,5,c); break;
	case IC_SELECT: tri(x+2,y+1,x+12,y+8,x+4,y+11,c,z); ln(x+6,y+8,x+10,y+13,c,z); break;
	case IC_MENU: ln(x+1,y+3,x+13,y+3,c,z); ln(x+1,y+7,x+13,y+7,c,z); ln(x+1,y+11,x+13,y+11,c,z); break;
	case IC_ZOOM: box(x+1,y+1,8,8,c,z); ln(x+9,y+9,x+13,y+13,c,z); ln(x+3,y+5,x+7,y+5,c,z);
		ln(x+5,y+3,x+5,y+7,c,z); break;
	case IC_PAN: ln(x+7,y+2,x+7,y+12,c,z); ln(x+2,y+7,x+12,y+7,c,z);
		tri(x+7,y,x+5,y+3,x+9,y+3,c,z); tri(x+7,y+14,x+5,y+11,x+9,y+11,c,z);
		tri(x,y+7,x+3,y+5,x+3,y+9,c,z); tri(x+14,y+7,x+11,y+5,x+11,y+9,c,z); break;
	case IC_NODES: ln(x+2,y+11,x+7,y+3,c,z); ln(x+7,y+3,x+12,y+11,c,z);
		C2D_DrawRectSolid(x,y+9,z,4,4,c); C2D_DrawRectSolid(x+5,y+1,z,4,4,c);
		C2D_DrawRectSolid(x+10,y+9,z,4,4,c); break;
	case IC_TRASH: ln(x+1,y+3,x+13,y+3,c,z); ln(x+5,y+1,x+9,y+1,c,z); ln(x+3,y+4,x+4,y+13,c,z);
		ln(x+4,y+13,x+10,y+13,c,z); ln(x+10,y+13,x+11,y+4,c,z); break;
	case IC_ROTATE: ln(x+11,y+4,x+7,y+2,c,z); ln(x+7,y+2,x+2,y+5,c,z); ln(x+2,y+5,x+3,y+11,c,z);
		ln(x+3,y+11,x+8,y+12,c,z); ln(x+8,y+12,x+12,y+9,c,z); tri(x+13,y+1,x+13,y+7,x+8,y+6,c,z); break;
	case IC_FILL: C2D_DrawRectSolid(x+2,y+2,z,10,10,c); break;
	case IC_PLUS: ln(x+7,y+2,x+7,y+12,c,z); ln(x+2,y+7,x+12,y+7,c,z); break;
	case IC_CURVE: ln(x+1,y+12,x+3,y+6,c,z); ln(x+3,y+6,x+7,y+3,c,z); ln(x+7,y+3,x+11,y+6,c,z);
		ln(x+11,y+6,x+13,y+12,c,z); break;
	case IC_LOOP: box(x+2,y+2,10,10,c,z); C2D_DrawRectSolid(x,y,z,4,4,c); break;
	case IC_GRAB: box(x+1,y+1,12,12,c,z); C2D_DrawRectSolid(x+5,y+5,z,4,4,c); break;
	case IC_WIDTH: ln(x+1,y+3,x+13,y+3,c,z); C2D_DrawRectSolid(x+1,y+8,z,12,4,c); break;
	case IC_ORDER: box(x+5,y+5,8,8,c,z); C2D_DrawRectSolid(x+1,y+1,z,8,8,c); break;
	case IC_BACK: tri(x+1,y+7,x+7,y+2,x+7,y+12,c,z); ln(x+6,y+7,x+13,y+7,c,z); break;
	case IC_CHECK: ln(x+2,y+7,x+6,y+11,c,z); ln(x+6,y+11,x+12,y+3,c,z); break;
	case IC_OPEN: ln(x+1,y+12,x+1,y+2,c,z); ln(x+1,y+2,x+6,y+2,c,z); ln(x+6,y+2,x+8,y+4,c,z);
		ln(x+8,y+4,x+13,y+4,c,z); ln(x+13,y+4,x+13,y+12,c,z); ln(x+13,y+12,x+1,y+12,c,z); break;
	case IC_COPY: box(x+1,y+1,8,9,c,z); box(x+5,y+4,8,9,c,z); break;
	case IC_PENCIL: ln(x+3,y+11,x+11,y+3,c,z); ln(x+5,y+13,x+13,y+5,c,z); tri(x+1,y+13,x+2,y+9,x+5,y+12,c,z); break;
	case IC_PLAY: tri(x+3,y+1,x+13,y+7,x+3,y+13,c,z); break;
	case IC_PAUSE: C2D_DrawRectSolid(x+3,y+2,z,3,10,c); C2D_DrawRectSolid(x+8,y+2,z,3,10,c); break;
	case IC_POWER: box(x+2,y+4,10,9,c,z); ln(x+7,y,x+7,y+8,c,z); break;
	case IC_PREVNEXT: tri(x,y+7,x+5,y+3,x+5,y+11,c,z); tri(x+14,y+7,x+9,y+3,x+9,y+11,c,z); break;
	case IC_DROPPER: ln(x+2,y+12,x+9,y+5,c,z); C2D_DrawCircleSolid(x+10.5f,y+3.5f,z,3.2f,c);
		C2D_DrawRectSolid(x,y+12,z,2,2,c); break;
	case IC_RECT: box(x+1,y+3,12,8,c,z); break;
	case IC_ELLIPSE: ln(x+4,y+2,x+10,y+2,c,z); ln(x+10,y+2,x+13,y+7,c,z); ln(x+13,y+7,x+10,y+12,c,z);
		ln(x+10,y+12,x+4,y+12,c,z); ln(x+4,y+12,x+1,y+7,c,z); ln(x+1,y+7,x+4,y+2,c,z); break;
	case IC_LINE: ln(x+2,y+12,x+12,y+2,c,z); C2D_DrawRectSolid(x,y+10,z,3,3,c); C2D_DrawRectSolid(x+11,y,z,3,3,c); break;
	case IC_LOCK: box(x+2,y+6,10,7,c,z); ln(x+4,y+6,x+4,y+2,c,z); ln(x+4,y+2,x+10,y+2,c,z); ln(x+10,y+2,x+10,y+6,c,z); break;
	default: break;
	}
}

typedef struct { const char *key; u8 icon; } Hint;

// Barra de 24 px: [botao][icone] repetido. O nome do botao e a unica letra.
static void uiLegend(C2D_TextBuf buf, const Hint *h, int n, float y)
{
	C2D_DrawRectSolid(0, y, 0.6f, 400, 24, UI_INK);
	C2D_Text t[12];
	float    w[12], aw[12], kw[12], total = 0;
	char     dir[12];
	if (n > 12) n = 12;
	// mede tudo antes: a sobra vira espaco igual entre os itens
	for (int i = 0; i < n; i++) {
		// '|' no fim = D-pad cima/baixo, '=' = esquerda/direita (a fonte nao tem setas)
		char   label[8];
		size_t l = strlen(h[i].key);
		dir[i] = strchr("|=<>", h[i].key[l - 1]) ? h[i].key[l - 1] : 0;
		snprintf(label, sizeof label, "%.*s", (int)(dir[i] ? l - 1 : l), h[i].key);
		C2D_TextParse(&t[i], buf, label);
		float th = 0;
		w[i] = 0;
		C2D_TextGetDimensions(&t[i], 0.4f, 0.4f, &w[i], &th);
		aw[i] = !dir[i] ? 0 : (dir[i] == '<' || dir[i] == '>') ? 7 : 12;
		kw[i] = w[i] + aw[i] + 4 < 13 ? 13 : w[i] + aw[i] + 4;
		total += kw[i] + 15;
	}
	float gap = (400 - total) / n, x = gap / 2;
	for (int i = 0; i < n; i++) {
		float sx = x, tx = sx + (kw[i] - w[i] - aw[i]) / 2, ax = tx + w[i] + 6, ay = y + 12;
		C2D_DrawRectSolid(sx, y + 5, 0.65f, kw[i], 14, UI_PAPER);
		C2D_DrawText(&t[i], C2D_WithColor, tx, y + 6, 0.7f, 0.4f, 0.4f, UI_INK);
		if (dir[i] == '|') {
			tri(ax, ay - 6, ax - 4, ay - 1, ax + 4, ay - 1, UI_INK, 0.7f);
			tri(ax, ay + 6, ax - 4, ay + 1, ax + 4, ay + 1, UI_INK, 0.7f);
		} else if (dir[i] == '=') {
			tri(ax - 6, ay, ax - 1, ay - 4, ax - 1, ay + 4, UI_INK, 0.7f);
			tri(ax + 6, ay, ax + 1, ay - 4, ax + 1, ay + 4, UI_INK, 0.7f);
		} else if (dir[i] == '<') {
			tri(ax - 5, ay, ax, ay - 4, ax, ay + 4, UI_INK, 0.7f);
		} else if (dir[i] == '>') {
			tri(ax, ay, ax - 5, ay - 4, ax - 5, ay + 4, UI_INK, 0.7f);
		}
		uiIcon(h[i].icon, sx + kw[i] + 1, y + 5, UI_PAPER, 0.7f);
		x += kw[i] + 15 + gap;
	}
}
