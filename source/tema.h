// Cores e a primitiva comum a toda a interface.
#pragma once
#include <citro2d.h>

// Tema escuro, flat (Zinc Dark): elevacao so por cor, sem sombra nem borda.
#define UI_BG     C2D_Color32(0x0F, 0x10, 0x11, 0xFF)   // fundo
#define UI_SURF   C2D_Color32(0x19, 0x1A, 0x1B, 0xFF)   // barra, linha, janela
#define UI_SURF2  C2D_Color32(0x2D, 0x2D, 0x2E, 0xFF)   // item ativo, botao, campo
#define UI_TRACK  C2D_Color32(0x48, 0x48, 0x4C, 0xFF)   // trilho de controle
#define UI_TEXT   C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF)
#define UI_MUTED  C2D_Color32(0x9C, 0x9C, 0xA0, 0xFF)
#define UI_SCRIM  C2D_Color32(0x07, 0x07, 0x08, 0xB3)   // atras de janela

// Sobre o papel branco do desenho, e os avisos
#define UI_INK    C2D_Color32(0x26, 0x24, 0x22, 0xFF)
#define UI_LINE   C2D_Color32(0xC4, 0xC0, 0xB8, 0xFF)
#define UI_WHITE  C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF)
#define UI_ACCENT C2D_Color32(0xD2, 0x62, 0x2E, 0xFF)
#define UI_OK     C2D_Color32(0x4C, 0x8A, 0x4E, 0xFF)
#define UI_BAD    C2D_Color32(0xB0, 0x3A, 0x34, 0xFF)

// Retangulo de cantos arredondados. So com cor opaca: as pecas se sobrepoem.
static void uiRound(float x, float y, float w, float h, float r, u32 c, float z)
{
	C2D_DrawRectSolid(x + r, y, z, w - 2 * r, h, c);
	C2D_DrawRectSolid(x, y + r, z, r, h - 2 * r, c);
	C2D_DrawRectSolid(x + w - r, y + r, z, r, h - 2 * r, c);
	C2D_DrawCircleSolid(x + r,     y + r,     z, r, c);
	C2D_DrawCircleSolid(x + w - r, y + r,     z, r, c);
	C2D_DrawCircleSolid(x + r,     y + h - r, z, r, c);
	C2D_DrawCircleSolid(x + w - r, y + h - r, z, r, c);
}
