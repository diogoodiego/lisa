// Le do cartao as imagens das camadas de referencia, PNG ou JPEG. So no app: os
// testes do PC tem o refDecode deles.

#pragma once
#include <jpeglib.h>
#include <png.h>
#include <setjmp.h>
#include <stdio.h>
#include <strings.h>

#include "ref.h"
#include "refs.h"

#define IMG_ROOT     "sdmc:/3dsilu/"
#define IMG_PNG_MAXP (4u * 1024 * 1024)      // 16 MB abertos

// De bytes R,G,B,A em tamanho cheio (de malloc, e liberado aqui) para os pixels
// do app, com o lado maior ate REF_SIDE.
static bool imgFinish(u8 *raw, int sw, int sh, u32 **px, int *w, int *h)
{
	int f = 1;
	while (sw / f > REF_SIDE || sh / f > REF_SIDE) f++;
	int dw = sw / f > 0 ? sw / f : 1, dh = sh / f > 0 ? sh / f : 1;
	u32 *out = (u32 *)malloc((size_t)dw * dh * 4);
	u8  *small = f == 1 ? raw : (u8 *)malloc((size_t)dw * dh * 4);
	if (!out || !small) {
		if (small != raw) free(small);
		free(raw);
		free(out);
		return false;
	}
	if (f != 1) refShrink(raw, sw, sh, small, dw, dh, f);
	for (size_t i = 0; i < (size_t)dw * dh; i++) {
		const u8 *s = small + i * 4;
		out[i] = ((u32)s[0] << 24) | ((u32)s[1] << 16) | ((u32)s[2] << 8) | s[3];
	}
	if (small != raw) free(small);
	free(raw);
	*px = out; *w = dw; *h = dh;
	return true;
}

static bool imgPng(const char *path, u32 **px, int *w, int *h)
{
	png_image pi;
	memset(&pi, 0, sizeof pi);
	pi.version = PNG_IMAGE_VERSION;
	if (!png_image_begin_read_from_file(&pi, path)) return false;
	pi.format = PNG_FORMAT_RGBA;
	if ((u64)pi.width * pi.height > IMG_PNG_MAXP) { png_image_free(&pi); return false; }
	u8 *raw = (u8 *)malloc(PNG_IMAGE_SIZE(pi));
	if (!raw || !png_image_finish_read(&pi, NULL, raw, 0, NULL)) {
		png_image_free(&pi);
		free(raw);
		return false;
	}
	return imgFinish(raw, pi.width, pi.height, px, w, h);
}

typedef struct {
	struct jpeg_error_mgr base;
	jmp_buf jump;
} ImgError;

static void imgFail(j_common_ptr c) { longjmp(((ImgError *)c->err)->jump, 1); }
static void imgQuiet(j_common_ptr c) { (void)c; }

static bool imgJpeg(const char *path, u32 **px, int *w, int *h)
{
	FILE *f = fopen(path, "rb");
	if (!f) return false;
	struct jpeg_decompress_struct c;
	ImgError err;
	u8 *volatile raw = NULL;
	u8 *volatile row = NULL;
	memset(&c, 0, sizeof c);
	c.err = jpeg_std_error(&err.base);
	err.base.error_exit = imgFail;
	err.base.output_message = imgQuiet;
	if (setjmp(err.jump)) {
		jpeg_destroy_decompress(&c);
		fclose(f);
		free(raw);
		free(row);
		return false;
	}
	jpeg_create_decompress(&c);
	jpeg_stdio_src(&c, f);
	jpeg_read_header(&c, TRUE);
	if (c.image_width > 8192 || c.image_height > 8192) longjmp(err.jump, 1);
	c.out_color_space = JCS_RGB;
	// foto grande ja sai reduzida do decodificador, sem abrir inteira
	c.scale_num = c.scale_denom = 1;
	while (c.scale_denom < 8 && (c.image_width / c.scale_denom > REF_SIDE * 2 ||
	                             c.image_height / c.scale_denom > REF_SIDE * 2))
		c.scale_denom *= 2;
	jpeg_start_decompress(&c);
	int ow = c.output_width, oh = c.output_height;
	raw = (u8 *)malloc((size_t)ow * oh * 4);
	row = (u8 *)malloc((size_t)ow * 3);
	if (!raw || !row || c.output_components != 3) longjmp(err.jump, 1);
	while (c.output_scanline < c.output_height) {
		u8 *d = raw + (size_t)c.output_scanline * ow * 4;
		JSAMPROW line = row;
		jpeg_read_scanlines(&c, &line, 1);
		for (int x = 0; x < ow; x++, d += 4) {
			d[0] = row[x * 3]; d[1] = row[x * 3 + 1]; d[2] = row[x * 3 + 2]; d[3] = 255;
		}
	}
	jpeg_finish_decompress(&c);
	jpeg_destroy_decompress(&c);
	fclose(f);
	free(row);
	return imgFinish(raw, ow, oh, px, w, h);
}

static bool imgIsJpeg(const char *name)
{
	const char *dot = strrchr(name, '.');
	return dot && (!strcasecmp(dot, ".jpg") || !strcasecmp(dot, ".jpeg"));
}

static bool imgKnown(const char *name)
{
	const char *dot = strrchr(name, '.');
	return dot && (imgIsJpeg(name) || !strcasecmp(dot, ".png"));
}

static bool refDecode(const char *name, u32 **px, int *w, int *h)
{
	char path[sizeof IMG_ROOT + REF_NAME + 1];
	snprintf(path, sizeof path, IMG_ROOT "%s", name);
	return imgIsJpeg(name) ? imgJpeg(path, px, w, h) : imgPng(path, px, w, h);
}
