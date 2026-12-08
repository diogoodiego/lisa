// Projeto: cabecalho versionado + payload comprimido. Este arquivo nao sabe
// o que ha dentro do payload - isso e com formato.h. Grava sempre a versao
// atual e abre tambem as anteriores.
//
// O cabecalho e escrito campo a campo, nao como struct: struct no disco
// depende de alinhamento e de ordem de bytes do compilador, e um arquivo de
// desenho tem que sobreviver a trocar de toolchain.

#pragma once
#include <3ds.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#define PROJ_MAGIC  "3DSILU"
#define PROJ_VER    2
#define PROJ_HDR    22
#define PROJ_RAWMAX (64u * 1024 * 1024)
#define PROJ_ZMAX   (64u * 1024 * 1024)
#define PROJ_SIDE   1024      // maior lado de canvas aceito
#define PROJ_LAYERS 16

#define LK_RASTER  0
#define LK_VECTOR  1
#define LK_REF     2      // imagens de referencia; no arquivo vai como raster

static void p_u16(u8 *d, u16 v) { d[0] = v; d[1] = v >> 8; }
static void p_u32(u8 *d, u32 v) { d[0] = v; d[1] = v >> 8; d[2] = v >> 16; d[3] = v >> 24; }
static u16  g_u16(const u8 *d)  { return d[0] | (d[1] << 8); }
static u32  g_u32(const u8 *d)  { return (u32)d[0] | ((u32)d[1] << 8) | ((u32)d[2] << 16) | ((u32)d[3] << 24); }

typedef struct { int ver, w, h, n, active; } ProjHdr;

static bool projWrite(const char *path, const u8 *raw, size_t rawLen,
                      int w, int h, int n, int active)
{
	uLongf zLen = compressBound(rawLen);
	u8    *z    = (u8 *)malloc(zLen);
	if (!z) return false;
	// nivel 1: autosave acontece durante o uso, velocidade vale mais que byte
	if (compress2(z, &zLen, raw, rawLen, 1) != Z_OK) { free(z); return false; }

	char tmp[80];
	snprintf(tmp, sizeof tmp, "%s.tmp", path);
	FILE *f = fopen(tmp, "wb");
	if (!f) { free(z); return false; }

	u8 hdr[PROJ_HDR];
	memcpy(hdr, PROJ_MAGIC, 6);
	p_u16(hdr + 6,  PROJ_VER);
	p_u16(hdr + 8,  (u16)w);
	p_u16(hdr + 10, (u16)h);
	hdr[12] = (u8)n;
	hdr[13] = (u8)active;
	p_u32(hdr + 14, (u32)rawLen);
	p_u32(hdr + 18, (u32)zLen);

	bool ok = fwrite(hdr, 1, PROJ_HDR, f) == PROJ_HDR &&
	          fwrite(z, 1, zLen, f) == zLen;
	fclose(f);
	free(z);

	// so troca o arquivo bom pelo novo depois que o novo esta inteiro no
	// cartao: queda de energia no meio nao leva junto o desenho anterior
	if (!ok) { remove(tmp); return false; }
	remove(path);
	return rename(tmp, path) == 0;
}

// Devolve o payload cru (malloc) ou NULL. Tudo que vem do cartao e
// desconfiavel: cada campo do cabecalho e conferido antes de alocar nada.
static u8 *projRead(const char *path, size_t *rawLenOut, ProjHdr *out)
{
	FILE *f = fopen(path, "rb");
	if (!f) return NULL;

	u8 hdr[PROJ_HDR];
	if (fread(hdr, 1, PROJ_HDR, f) != PROJ_HDR) { fclose(f); return NULL; }

	ProjHdr h = { g_u16(hdr + 6), g_u16(hdr + 8), g_u16(hdr + 10), hdr[12], hdr[13] };
	u32 rawLen = g_u32(hdr + 14), zLen = g_u32(hdr + 18);
	if (memcmp(hdr, PROJ_MAGIC, 6) != 0 ||
	    h.ver < 1 || h.ver > PROJ_VER ||
	    h.w < 1 || h.w > PROJ_SIDE || h.h < 1 || h.h > PROJ_SIDE ||
	    h.n < 1 || h.n > PROJ_LAYERS || h.active >= h.n ||
	    rawLen == 0 || rawLen > PROJ_RAWMAX ||
	    zLen   == 0 || zLen   > PROJ_ZMAX) { fclose(f); return NULL; }

	u8 *z = (u8 *)malloc(zLen);
	if (!z) { fclose(f); return NULL; }
	size_t got = fread(z, 1, zLen, f);
	fclose(f);
	if (got != zLen) { free(z); return NULL; }

	u8 *raw = (u8 *)malloc(rawLen);
	if (!raw) { free(z); return NULL; }
	uLongf len = rawLen;
	int ur = uncompress(raw, &len, z, zLen);
	free(z);
	if (ur != Z_OK || len != rawLen) { free(raw); return NULL; }

	*rawLenOut = rawLen;
	*out = h;
	return raw;
}
