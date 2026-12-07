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

static bool chunk(FILE *f, const char *tag, const u8 *data, u32 n)
{
	u8 hdr[8], crcb[4];
	be32(hdr, n);
	memcpy(hdr + 4, tag, 4);
	u32 c = crc32(0, (const Bytef *)tag, 4);
	if (n) c = crc32(c, (const Bytef *)data, n);
	be32(crcb, c);
	return fwrite(hdr, 1, 8, f) == 8 &&
	       (n == 0 || fwrite(data, 1, n, f) == n) &&
	       fwrite(crcb, 1, 4, f) == 4;
}

// rgba: w*h*4, justo, sem padding
static bool pngWrite(const char *path, const u8 *rgba, int w, int h)
{
	const size_t rawLen = (size_t)h * (1 + (size_t)w * 4);   // 1 byte de filtro por linha
	u8 *raw = (u8 *)malloc(rawLen);
	if (!raw) return false;

	for (int y = 0; y < h; y++) {
		u8 *dst = raw + (size_t)y * (1 + (size_t)w * 4);
		*dst++ = 0;                                           // filtro "none"
		memcpy(dst, rgba + (size_t)y * w * 4, (size_t)w * 4);
	}

	uLongf zLen = compressBound(rawLen);
	u8    *z    = (u8 *)malloc(zLen);
	if (!z) { free(raw); return false; }
	int zr = compress2(z, &zLen, raw, rawLen, 6);
	free(raw);
	if (zr != Z_OK) { free(z); return false; }

	FILE *f = fopen(path, "wb");
	if (!f) { free(z); return false; }

	static const u8 sig[8] = { 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A };
	u8 ihdr[13];
	be32(ihdr,     (u32)w);
	be32(ihdr + 4, (u32)h);
	ihdr[8] = 8; ihdr[9] = 6; ihdr[10] = 0; ihdr[11] = 0; ihdr[12] = 0;  // RGBA8

	bool ok = fwrite(sig, 1, 8, f) == 8 &&
	          chunk(f, "IHDR", ihdr, 13) &&
	          chunk(f, "IDAT", z, (u32)zLen) &&
	          chunk(f, "IEND", NULL, 0);

	fclose(f);
	free(z);
	if (!ok) remove(path);        // meio arquivo e pior que nenhum
	return ok;
}
