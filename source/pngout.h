// Gravar PNG. O zlib veio junto com a libpng, entao o deflate e dele e o
// arquivo sai comprimido de verdade.

#pragma once
#include <3ds.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

static void be32(u8 *d, u32 v)
{
	d[0] = v >> 24; d[1] = v >> 16; d[2] = v >> 8; d[3] = v;
}

static u8 *chunkMem(u8 *p, const char *tag, const u8 *data, u32 n)
{
	be32(p, n);
	memcpy(p + 4, tag, 4);
	if (n) memcpy(p + 8, data, n);
	be32(p + 8 + n, crc32(0, (const Bytef *)(p + 4), n + 4));
	return p + 12 + n;
}

// O PNG inteiro na memoria (malloc). rgba: w*h*4, justo, sem padding.
static u8 *pngEncode(const u8 *rgba, int w, int h, size_t *len)
{
	const size_t rawLen = (size_t)h * (1 + (size_t)w * 4);   // 1 byte de filtro por linha
	u8 *raw = (u8 *)malloc(rawLen);
	if (!raw) return NULL;

	for (int y = 0; y < h; y++) {
		u8 *dst = raw + (size_t)y * (1 + (size_t)w * 4);
		*dst++ = 0;                                           // filtro "none"
		memcpy(dst, rgba + (size_t)y * w * 4, (size_t)w * 4);
	}

	uLongf zLen = compressBound(rawLen);
	u8    *z    = (u8 *)malloc(zLen);
	if (!z) { free(raw); return NULL; }
	int zr = compress2(z, &zLen, raw, rawLen, 6);
	free(raw);
	if (zr != Z_OK) { free(z); return NULL; }

	static const u8 sig[8] = { 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A };
	u8 ihdr[13];
	be32(ihdr,     (u32)w);
	be32(ihdr + 4, (u32)h);
	ihdr[8] = 8; ihdr[9] = 6; ihdr[10] = 0; ihdr[11] = 0; ihdr[12] = 0;  // RGBA8

	u8 *png = (u8 *)malloc(8 + 25 + 12 + zLen + 12);
	if (png) {
		u8 *p = png;
		memcpy(p, sig, 8);
		p = chunkMem(p + 8, "IHDR", ihdr, 13);
		p = chunkMem(p, "IDAT", z, (u32)zLen);
		p = chunkMem(p, "IEND", NULL, 0);
		*len = p - png;
	}
	free(z);
	return png;
}

static void base64Write(FILE *f, const u8 *d, size_t n)
{
	static const char A[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	for (size_t i = 0; i < n; i += 3) {
		u32 v = (u32)d[i] << 16 | (i + 1 < n ? (u32)d[i + 1] << 8 : 0) | (i + 2 < n ? d[i + 2] : 0);
		fputc(A[v >> 18], f);
		fputc(A[(v >> 12) & 63], f);
		fputc(i + 1 < n ? A[(v >> 6) & 63] : '=', f);
		fputc(i + 2 < n ? A[v & 63] : '=', f);
	}
}

static bool pngWrite(const char *path, const u8 *rgba, int w, int h)
{
	size_t len = 0;
	u8 *png = pngEncode(rgba, w, h, &len);
	if (!png) return false;
	FILE *f = fopen(path, "wb");
	if (!f) { free(png); return false; }
	bool ok = fwrite(png, 1, len, f) == len;
	ok = (fclose(f) == 0) && ok;
	free(png);
	if (!ok) remove(path);        // meio arquivo e pior que nenhum
	return ok;
}
