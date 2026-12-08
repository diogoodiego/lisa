// Icones, abas, legenda e janela de formas. Tudo em primitivas: sem fonte de
// icones nem textura.
#pragma once
#include <3ds.h>
#include <citro2d.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "tema.h"

#define UI_HINT_Y 198    // legenda da aba atual
#define UI_HINT_H 20
#define UI_TAB_Y  218    // abas
#define UI_TAB_H  22

enum {
	IC_NONE, IC_UNDO, IC_REDO, IC_SIZE, IC_LAYERS, IC_ERASER, IC_PALETTE, IC_SELECT,
	IC_MENU, IC_ZOOM, IC_PAN, IC_NODES, IC_TRASH, IC_ROTATE, IC_FILL, IC_PLUS,
	IC_CURVE, IC_LOOP, IC_GRAB, IC_WIDTH, IC_ORDER, IC_BACK, IC_CHECK,
	IC_OPEN, IC_COPY, IC_PENCIL, IC_PLAY, IC_PAUSE, IC_POWER, IC_PREVNEXT, IC_DROPPER,
	IC_RECT, IC_ELLIPSE, IC_LINE, IC_LOCK,     // as tres formas ficam juntas
	IC_SHAPES, IC_LIST, IC_GROUP, IC_UNGROUP, IC_UNLOCK, IC_EYE, IC_EYE_OFF,
	IC_UP, IC_DOWN, IC_IMAGE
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
	case IC_SHAPES: box(x+1,y+1,8,8,c,z); C2D_DrawCircleSolid(x+9.5f,y+9.5f,z,4.2f,c); break;
	case IC_LIST: for (int i = 0; i < 3; i++) { C2D_DrawRectSolid(x+1,y+2+i*4,z,2,2,c); ln(x+5,y+3+i*4,x+13,y+3+i*4,c,z); } break;
	case IC_GROUP: box(x+1,y+1,12,12,c,z); C2D_DrawRectSolid(x+3,y+3,z,5,5,c); C2D_DrawRectSolid(x+7,y+7,z,4,4,c); break;
	case IC_UNGROUP: box(x+1,y+1,6,6,c,z); box(x+8,y+8,5,5,c,z); break;
	case IC_UNLOCK: box(x+1,y+6,9,7,c,z); ln(x+7,y+6,x+7,y+1,c,z); ln(x+7,y+1,x+13,y+1,c,z); ln(x+13,y+1,x+13,y+5,c,z); break;
	case IC_EYE: case IC_EYE_OFF:
		ln(x,y+7,x+4,y+3,c,z); ln(x+4,y+3,x+10,y+3,c,z); ln(x+10,y+3,x+14,y+7,c,z);
		ln(x+14,y+7,x+10,y+11,c,z); ln(x+10,y+11,x+4,y+11,c,z); ln(x+4,y+11,x,y+7,c,z);
		C2D_DrawCircleSolid(x+7,y+7,z,2.2f,c);
		if (id == IC_EYE_OFF) ln(x+2,y+13,x+12,y+1,c,z);
		break;
	case IC_UP: tri(x+7,y+1,x+1,y+8,x+13,y+8,c,z); C2D_DrawRectSolid(x+5,y+8,z,4,5,c); break;
	case IC_DOWN: tri(x+7,y+13,x+1,y+6,x+13,y+6,c,z); C2D_DrawRectSolid(x+5,y+1,z,4,5,c); break;
	case IC_IMAGE: box(x+1,y+2,12,10,c,z); tri(x+2,y+11,x+6,y+6,x+10,y+11,c,z);
		C2D_DrawCircleSolid(x+10,y+5,z,1.5f,c); break;
	default: break;
	}
}

// Anel do tamanho do traco onde a caneta aperta. Claro por fora e escuro por
// dentro: aparece sobre qualquer cor.
static void uiRing(float x, float y, float r, float z)
{
	int n = 16 + (int)(r / 4);
	if (n > 48) n = 48;
	for (int pass = 0; pass < 2; pass++) {
		float ax = x + r, ay = y;
		for (int i = 1; i <= n; i++) {
			float a = i * 6.2831853f / n, bx = x + r * cosf(a), by = y + r * sinf(a);
			C2D_DrawLine(ax, ay, pass ? UI_INK : UI_WHITE, bx, by, pass ? UI_INK : UI_WHITE,
			             pass ? 1.0f : 3.0f, z + pass * 0.005f);
			ax = bx; ay = by;
		}
	}
}

// Oito pontos em roda; o mais claro anda a cada passo de `phase`.
static void uiSpinner(float cx, float cy, int phase)
{
	uiRound(cx - 26, cy - 26, 52, 52, 12, UI_SURF, 0.98f);
	for (int i = 0; i < 8; i++) {
		float a = i * 0.7853982f;
		int   age = (phase - i) & 7;             // 0 = a cabeca
		C2D_DrawCircleSolid(cx + 15 * cosf(a), cy + 15 * sinf(a), 0.99f, age == 0 ? 4.0f : 3.0f,
		                    age == 0 ? UI_TEXT : age < 3 ? UI_MUTED : UI_SURF2);
	}
}

static float uiTextW(C2D_TextBuf buf, C2D_Text *t, const char *s, float sc)
{
	float w = 0, h = 0;
	C2D_TextParse(t, buf, s);
	C2D_TextGetDimensions(t, sc, sc, &w, &h);
	return w;
}

static void uiText(const C2D_Text *t, float x, float y, float z, float sc, u32 c)
{
	C2D_DrawText(t, C2D_WithColor, x, y, z, sc, sc, c);
}

// Nome de um botao numa pastilha de 14 de altura. A fonte nao tem setas: o
// ultimo caractere pede o desenho ('|' cima/baixo, '=' lados, '<' '>' '^' '_').
// Devolve a largura; com draw falso so mede. bg 0 nao pinta o fundo.
static float uiKey(C2D_TextBuf buf, const char *key, float x, float y, float z, u32 bg, u32 fg, bool draw)
{
	char     label[16];
	size_t   l = strlen(key);
	char     dir = l && strchr("|=<>^_", key[l - 1]) ? key[l - 1] : 0;
	C2D_Text t;
	snprintf(label, sizeof label, "%.*s", (int)(dir ? l - 1 : l), key);
	float w  = uiTextW(buf, &t, label, 0.4f);
	float aw = !dir ? 0 : (dir == '|' || dir == '=') ? 12 : 8;
	float kw = w + aw + 4 < 14 ? 14 : w + aw + 4;
	if (!draw) return kw;

	float tx = x + (kw - w - aw) / 2, ax = tx + w + 6, ay = y + 7;
	if (bg) uiRound(x, y, kw, 14, 4, bg, z);
	uiText(&t, tx, y + 1, z + 0.05f, 0.4f, fg);
	z += 0.05f;
	if (dir == '|') {
		tri(ax, ay - 6, ax - 4, ay - 1, ax + 4, ay - 1, fg, z);
		tri(ax, ay + 6, ax - 4, ay + 1, ax + 4, ay + 1, fg, z);
	} else if (dir == '=') {
		tri(ax - 6, ay, ax - 1, ay - 4, ax - 1, ay + 4, fg, z);
		tri(ax + 6, ay, ax + 1, ay - 4, ax + 1, ay + 4, fg, z);
	} else if (dir == '<') {
		tri(ax - 5, ay, ax, ay - 4, ax, ay + 4, fg, z);
	} else if (dir == '>') {
		tri(ax, ay, ax - 5, ay - 4, ax - 5, ay + 4, fg, z);
	} else if (dir == '^') {
		tri(ax - 2, ay - 4, ax - 6, ay + 2, ax + 2, ay + 2, fg, z);
	} else if (dir == '_') {
		tri(ax - 2, ay + 4, ax - 6, ay - 2, ax + 2, ay - 2, fg, z);
	}
	return kw;
}

// ------------------------------------------------------------------- abas
//
// A tela de cima nao tem toque: cada aba mostra o botao que leva ate ela.

enum { TAB_MOVE, TAB_PEN, TAB_ERASE, TAB_SHAPES, TAB_N };

// key[i] == NULL quando, no modo atual, nenhum botao leva aquela aba.
static void uiTabs(C2D_TextBuf buf, int active, const char *const key[TAB_N])
{
	static const char *label[TAB_N] = { "Mover", "Pincel", "Borracha", "Formas" };
	static const u8    icon[TAB_N]  = { IC_SELECT, IC_PENCIL, IC_ERASER, IC_SHAPES };
	const float tw = 400.0f / TAB_N, y = UI_TAB_Y;

	C2D_DrawRectSolid(0, y, 0.6f, 400, UI_TAB_H, UI_SURF);
	for (int i = 0; i < TAB_N; i++) {
		float x  = i * tw;
		bool  on = i == active;
		u32   fg = on ? UI_TEXT : UI_MUTED;
		if (on) uiRound(x + 3, y + 2, tw - 6, UI_TAB_H - 4, 6, UI_SURF2, 0.62f);

		C2D_Text t;
		float w  = uiTextW(buf, &t, label[i], 0.45f);
		float kw = key[i] ? uiKey(buf, key[i], 0, 0, 0, 0, 0, false) : 0;
		float cx = x + (tw - (19 + w + (key[i] ? 6 + kw : 0))) / 2;
		uiIcon(icon[i], cx, y + 4, fg, 0.7f);
		uiText(&t, cx + 19, y + 4, 0.7f, 0.45f, fg);
		if (key[i]) uiKey(buf, key[i], cx + 19 + w + 6, y + 4, 0.65f, 0, UI_MUTED, true);
	}
}

// ---------------------------------------------------------------- legenda

typedef struct { const char *key; u8 icon; } Hint;

// Faixa de [botao][icone] repetido. O nome do botao e a unica letra.
static void uiLegend(C2D_TextBuf buf, const Hint *h, int n, float y, float height)
{
	C2D_DrawRectSolid(0, y, 0.6f, 400, height, UI_BG);
	float kw[12], total = 0;
	float top = y + (height - 14) / 2;
	if (n > 12) n = 12;
	// mede tudo antes: a sobra vira espaco igual entre os itens
	for (int i = 0; i < n; i++) {
		kw[i] = uiKey(buf, h[i].key, 0, 0, 0, 0, 0, false);
		total += kw[i] + 16;
	}
	float gap = (400 - total) / n, x = gap / 2;
	for (int i = 0; i < n; i++) {
		uiKey(buf, h[i].key, x, top, 0.65f, UI_SURF2, UI_TEXT, true);
		uiIcon(h[i].icon, x + kw[i] + 2, top, UI_MUTED, 0.7f);
		x += kw[i] + 16 + gap;
	}
}

// ------------------------------------------------- janela de formas (baixo)

#define SHW_X      20
#define SHW_Y      40
#define SHW_W      280
#define SHW_H      160
#define SHW_CARD_X 32        // tres cartoes, na ordem de SH_RECT..SH_LINE
#define SHW_CARD_Y 70
#define SHW_CARD_W 80
#define SHW_CARD_H 76
#define SHW_STEP   88
#define SHW_SEG_Y  158       // contorno | preenchido
#define SHW_SEG_W  128
#define SHW_SEG_H  30

enum { SHW_OUTSIDE = -1, SHW_NONE, SHW_OUTLINE = SH_N, SHW_FILLED };

// Devolve a forma tocada (SH_RECT..SH_LINE) ou um SHW_*.
static int shapeWinHit(int x, int y)
{
	if (x < SHW_X || x >= SHW_X + SHW_W || y < SHW_Y || y >= SHW_Y + SHW_H)
		return SHW_OUTSIDE;
	if (y >= SHW_CARD_Y && y < SHW_CARD_Y + SHW_CARD_H)
		for (int i = 0; i < SH_N - 1; i++)
			if (x >= SHW_CARD_X + i * SHW_STEP && x < SHW_CARD_X + i * SHW_STEP + SHW_CARD_W)
				return SH_RECT + i;
	if (y >= SHW_SEG_Y && y < SHW_SEG_Y + SHW_SEG_H && x >= SHW_CARD_X && x < SHW_CARD_X + 2 * SHW_SEG_W)
		return x < SHW_CARD_X + SHW_SEG_W ? SHW_OUTLINE : SHW_FILLED;
	return SHW_NONE;
}

static void shapeWinDraw(C2D_TextBuf buf, int sel, bool filled)
{
	static const char *name[SH_N - 1] = { "Ret\xC3\xA2ngulo", "Elipse", "Linha" };
	C2D_Text t;

	C2D_DrawRectSolid(0, 0, 0.92f, 320, 240, UI_SCRIM);
	uiRound(SHW_X, SHW_Y, SHW_W, SHW_H, 12, UI_SURF, 0.93f);
	uiTextW(buf, &t, "Formas", 0.5f);
	uiText(&t, SHW_CARD_X, SHW_Y + 8, 0.96f, 0.5f, UI_TEXT);

	for (int i = 0; i < SH_N - 1; i++) {
		float x = SHW_CARD_X + i * SHW_STEP, y = SHW_CARD_Y, cx = x + SHW_CARD_W / 2, cy = y + 30;
		bool  on = sel == SH_RECT + i;
		u32   bg = on ? UI_TEXT : UI_SURF2, fg = on ? UI_BG : UI_TEXT;
		uiRound(x, y, SHW_CARD_W, SHW_CARD_H, 8, bg, 0.94f);
		if (i == 0) {
			C2D_DrawRectSolid(cx - 18, cy - 14, 0.95f, 36, 28, fg);
			if (!filled) C2D_DrawRectSolid(cx - 16, cy - 12, 0.955f, 32, 24, bg);
		} else if (i == 1) {
			C2D_DrawEllipseSolid(cx - 18, cy - 16, 0.95f, 36, 32, fg);
			if (!filled) C2D_DrawEllipseSolid(cx - 16, cy - 14, 0.955f, 32, 28, bg);
		} else {
			C2D_DrawLine(cx - 15, cy + 14, fg, cx + 15, cy - 14, fg, 2.0f, 0.95f);
		}
		float w = uiTextW(buf, &t, name[i], 0.45f);
		uiText(&t, cx - w / 2, y + 55, 0.96f, 0.45f, fg);
	}

	uiRound(SHW_CARD_X, SHW_SEG_Y, 2 * SHW_SEG_W, SHW_SEG_H, 8, UI_BG, 0.94f);
	uiRound(SHW_CARD_X + (filled ? SHW_SEG_W : 0) + 3, SHW_SEG_Y + 3, SHW_SEG_W - 6, SHW_SEG_H - 6, 6,
	        UI_SURF2, 0.95f);
	for (int i = 0; i < 2; i++) {
		float w = uiTextW(buf, &t, i ? "Preenchido" : "Contorno", 0.45f);
		uiText(&t, SHW_CARD_X + i * SHW_SEG_W + (SHW_SEG_W - w) / 2, SHW_SEG_Y + 8, 0.96f, 0.45f,
		       (i == 1) == filled ? UI_TEXT : UI_MUTED);
	}
}
