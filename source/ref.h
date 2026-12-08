// Imagem de referencia: um PNG em sdmc:/3dsilu/referencia.png, carregado uma
// vez na inicializacao e mostrado na tela de cima. E o diferencial do app -
// desenhar olhando para algo - e custa uma tela que ja existe.

#pragma once
#include <3ds.h>
#include <citro2d.h>
#include <png.h>
#include <stdlib.h>
#include <string.h>

#define REF_TEX  512     // textura POT; imagens maiores sao reduzidas na carga
#define REF_MAXP (8u * 1024 * 1024 / 4)   // teto de pixels que aceitamos decodificar

typedef struct {
	bool              ok;
	C3D_Tex           tex;
	Tex3DS_SubTexture sub;
	C2D_Image         img;
	int               w, h;
} RefImage;

// Reducao por media de blocos f x f. Inteiro, sem filtro bonito: o destino
// final tem ~160x120 na tela, nenhum reamostrador sofisticado se justifica.
static void refShrink(const u8 *src, int sw, int sh, u8 *dst, int dw, int dh, int f)
{
	for (int y = 0; y < dh; y++) {
		for (int x = 0; x < dw; x++) {
			u32 r = 0, g = 0, b = 0, a = 0, n = 0;
			for (int j = 0; j < f; j++) {
				int sy = y * f + j;
				if (sy >= sh) break;
				const u8 *p = src + ((size_t)sy * sw + (size_t)x * f) * 4;
				for (int i = 0; i < f && x * f + i < sw; i++, p += 4) {
					r += p[0]; g += p[1]; b += p[2]; a += p[3]; n++;
				}
			}
			u8 *d = dst + ((size_t)y * dw + x) * 4;
			if (!n) { d[0] = d[1] = d[2] = d[3] = 0; continue; }
			d[0] = r / n; d[1] = g / n; d[2] = b / n; d[3] = a / n;
		}
	}
}

// Poe na textura os pixels do app (RGBA, r no byte alto), ate REF_TEX de lado.
// A textura e criada uma vez e reaproveitada.
static bool refUpload(RefImage *ref, const u32 *px, int dw, int dh)
{
	ref->ok = false;
	if (dw > REF_TEX || dh > REF_TEX) return false;
	// A textura e POT; a imagem vai no canto superior esquerdo, como as camadas
	u32 *tile = (u32 *)linearAlloc((size_t)REF_TEX * REF_TEX * 4);
	if (!tile) return false;
	memset(tile, 0, (size_t)REF_TEX * REF_TEX * 4);
	for (int y = 0; y < dh; y++)
		memcpy(tile + (size_t)y * REF_TEX, px + (size_t)y * dw, (size_t)dw * 4);

	if (!ref->tex.data) {
		if (!C3D_TexInit(&ref->tex, REF_TEX, REF_TEX, GPU_RGBA8)) { linearFree(tile); return false; }
		C3D_TexSetFilter(&ref->tex, GPU_LINEAR, GPU_LINEAR);
	}
	GSPGPU_FlushDataCache(tile, (size_t)REF_TEX * REF_TEX * 4);
	C3D_SyncDisplayTransfer(
		tile,                 GX_BUFFER_DIM(REF_TEX, REF_TEX),
		(u32 *)ref->tex.data, GX_BUFFER_DIM(REF_TEX, REF_TEX),
		GX_TRANSFER_OUT_TILED(1) | GX_TRANSFER_RAW_COPY(0) | GX_TRANSFER_FLIP_VERT(0) |
		GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8) |
		GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGBA8) |
		GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO));
	linearFree(tile);

	ref->w = dw; ref->h = dh;
	ref->sub.width  = dw;
	ref->sub.height = dh;
	ref->sub.left   = 0.0f;
	ref->sub.top    = 1.0f;
	ref->sub.right  = (float)dw / REF_TEX;
	ref->sub.bottom = 1.0f - (float)dh / REF_TEX;
	ref->img.tex    = &ref->tex;
	ref->img.subtex = &ref->sub;
	ref->ok = true;
	return true;
}

static bool refLoad(RefImage *ref, const char *path)
{
	png_image pi;
	memset(&pi, 0, sizeof pi);
	pi.version = PNG_IMAGE_VERSION;
	if (!png_image_begin_read_from_file(&pi, path)) return false;

	pi.format = PNG_FORMAT_RGBA;
	if ((u32)pi.width * pi.height > REF_MAXP) { png_image_free(&pi); return false; }

	size_t n   = (size_t)PNG_IMAGE_SIZE(pi);
	u8    *raw = (u8 *)malloc(n);
	if (!raw) { png_image_free(&pi); return false; }
	if (!png_image_finish_read(&pi, NULL, raw, 0, NULL)) { free(raw); return false; }

	int sw = pi.width, sh = pi.height;
	int f  = 1;
	while (sw / f > REF_TEX || sh / f > REF_TEX) f++;
	int dw = sw / f, dh = sh / f;
	if (dw < 1) dw = 1;
	if (dh < 1) dh = 1;

	u8 *small = (f == 1) ? raw : (u8 *)malloc((size_t)dw * dh * 4);
	u32 *out = (u32 *)malloc((size_t)dw * dh * 4);
	if (!small || !out) {
		if (small != raw) free(small);
		free(raw);
		free(out);
		return false;
	}
	if (f != 1) refShrink(raw, sw, sh, small, dw, dh, f);

	// RGBA do png -> os pixels do app
	for (size_t i = 0; i < (size_t)dw * dh; i++) {
		const u8 *p = small + i * 4;
		out[i] = ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3];
	}
	if (small != raw) free(small);
	free(raw);
	bool ok = refUpload(ref, out, dw, dh);
	free(out);
	return ok;
}

// Desenha cabendo dentro da caixa, sem distorcer
static void refDraw(const RefImage *ref, float bx, float by, float bw, float bh)
{
	if (!ref->ok) return;
	float s = bw / ref->w;
	if (bh / ref->h < s) s = bh / ref->h;
	float w = ref->w * s, h = ref->h * s;
	C2D_DrawImageAt(ref->img, bx + (bw - w) / 2, by + (bh - h) / 2, 0.3f, NULL, s, s);
}
