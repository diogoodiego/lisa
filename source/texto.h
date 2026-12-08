// Texto vira caminhos: os contornos das letras saem do TTF (stb_truetype) como
// figuras preenchidas pela regra da volta nao nula. Sem GPU, para testar no PC.
//
// A stb_truetype nao confere os limites do arquivo: so se abre fonte que o
// proprio dono do console pos no cartao, ou as que vao junto do app.

#pragma once
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "vetor.h"

#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"

#define FONT_FILE_MAX (3u << 20)
#define TEXT_MAX      300          // bytes de UTF-8
#define TEXT_SIZE_MIN 8
#define TEXT_SIZE_MAX 200

typedef struct {
	u8            *data;
	stbtt_fontinfo info;
} Font;

enum { TA_LEFT, TA_CENTER, TA_RIGHT, TA_N };

typedef struct {
	char  s[TEXT_MAX + 1];
	int   size;              // altura da fonte, px
	int   align;
	int   tracking;          // px entre letras
	int   leading;           // % do passo de linha da fonte
	float x, y;              // a linha de base da primeira linha
} TextSpec;

static void fontFree(Font *f)
{
	free(f->data);
	f->data = NULL;
}

static bool fontLoad(Font *f, const char *path)
{
	fontFree(f);
	FILE *in = fopen(path, "rb");
	if (!in) return false;
	long len = fseek(in, 0, SEEK_END) ? 0 : ftell(in);
	if (len >= 256 && len <= (long)FONT_FILE_MAX && !fseek(in, 0, SEEK_SET)) {
		f->data = (u8 *)malloc(len);
		if (f->data && fread(f->data, 1, len, in) != (size_t)len) fontFree(f);
	}
	fclose(in);
	if (!f->data) return false;
	// so TrueType e OpenType; a colecao (ttc) usa a primeira
	const u8 *d = f->data;
	bool known = !memcmp(d, "\0\1\0\0", 4) || !memcmp(d, "OTTO", 4) ||
	             !memcmp(d, "true", 4) || !memcmp(d, "ttcf", 4);
	int at = known ? stbtt_GetFontOffsetForIndex(f->data, 0) : -1;
	if (at < 0 || !stbtt_InitFont(&f->info, f->data, at)) { fontFree(f); return false; }
	return true;
}

// O proximo ponto de codigo; bytes soltos valem por si.
static int utf8Next(const char **s)
{
	const u8 *p = (const u8 *)*s;
	int c = *p, more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
	if (more) c &= 0x3F >> more;
	int used = 1;
	for (int i = 0; i < more && (p[used] & 0xC0) == 0x80; i++) c = (c << 6) | (p[used++] & 0x3F);
	*s += used;
	return c;
}

static void textNode(Node *n, float x, float y)
{
	memset(n, 0, sizeof *n);
	n->x = clamp16(x * SUB);
	n->y = clamp16(y * SUB);
}

// Alca de `n` apontando para (x, y).
static void textHandle(const Node *n, s16 *hx, s16 *hy, float x, float y)
{
	*hx = clamp16(x * SUB - n->x);
	*hy = clamp16(y * SUB - n->y);
}

// Fecha o contorno juntado em `tmp` como um caminho de `out`. 0 se for so um
// ponto (nada a desenhar), -1 se faltar lugar ou memoria.
static int textContour(Node *tmp, int n, bool joined, u32 rgba, Path *out)
{
	// a fonte repete o primeiro ponto no fim: a alca de entrada dele vem dali
	if (n > 1 && tmp[n - 1].x == tmp[0].x && tmp[n - 1].y == tmp[0].y) {
		tmp[0].ix = tmp[n - 1].ix;
		tmp[0].iy = tmp[n - 1].iy;
		n--;
	}
	if (n < 2) return 0;
	if (!out) return -1;
	Node *cp = (Node *)malloc(sizeof(Node) * n);
	if (!cp) return -1;
	memcpy(cp, tmp, sizeof(Node) * n);
	memset(out, 0, sizeof *out);
	out->n = cp;
	out->count = n;
	out->width = 2;
	out->rgba = rgba;
	out->closed = out->filled = true;
	out->style = PS_NONZERO | PS_NOLINE | (joined ? PS_JOINED : 0);
	return 1;
}

// Um glifo, com a origem em (ox, base). Devolve quantos caminhos pos em `out`,
// ou -1 se nao couber ou faltar memoria.
static int textGlyph(const Font *f, int glyph, float ox, float base, float sc,
                     u32 rgba, Path *out, int max)
{
	stbtt_vertex *v = NULL;
	int count = stbtt_GetGlyphShape(&f->info, glyph, &v);
	static Node tmp[NODE_MAX + 1];
	int n = 0, made = 0;
	bool ok = true;
	for (int i = 0; i <= count && ok; i++) {
		bool end = i == count || v[i].type == STBTT_vmove;
		if (end && n > 1) {
			int one = textContour(tmp, n, made > 0, rgba, made < max ? &out[made] : NULL);
			if (one < 0) { ok = false; break; }
			made += one;
		}
		if (end) n = 0;
		if (i == count) break;

		float x = ox + v[i].x * sc, y = base - v[i].y * sc;
		if (v[i].type == STBTT_vmove) {
			textNode(&tmp[n++], x, y);
			continue;
		}
		if (!n || n > NODE_MAX) continue;       // contorno enorme: o resto some
		Node *a = &tmp[n - 1], *b = &tmp[n];
		textNode(b, x, y);
		float ax = (float)a->x / SUB, ay = (float)a->y / SUB;
		float cx = ox + v[i].cx * sc, cy = base - v[i].cy * sc;
		if (v[i].type == STBTT_vcurve) {        // quadratica -> cubica
			textHandle(a, &a->ox, &a->oy, ax + (cx - ax) * 2 / 3, ay + (cy - ay) * 2 / 3);
			textHandle(b, &b->ix, &b->iy, x + (cx - x) * 2 / 3, y + (cy - y) * 2 / 3);
		} else if (v[i].type == STBTT_vcubic) {
			textHandle(a, &a->ox, &a->oy, cx, cy);
			textHandle(b, &b->ix, &b->iy, ox + v[i].cx1 * sc, base - v[i].cy1 * sc);
		}
		if (n < NODE_MAX) n++;
	}
	stbtt_FreeShape(&f->info, v);
	if (!ok) {
		while (made) pathFree(&out[--made]);
		return -1;
	}
	return made;
}

// A largura de uma linha (ate '\n' ou o fim), em px.
static float textLineWidth(const Font *f, const char *s, float sc, int tracking)
{
	float w = 0;
	int   prev = 0, letters = 0;
	while (*s && *s != '\n') {
		int g = stbtt_FindGlyphIndex(&f->info, utf8Next(&s)), adv, lsb;
		stbtt_GetGlyphHMetrics(&f->info, g, &adv, &lsb);
		if (prev) w += stbtt_GetGlyphKernAdvance(&f->info, prev, g) * sc;
		w += adv * sc;
		prev = g;
		letters++;
	}
	return letters > 1 ? w + tracking * (letters - 1) : w;
}

// Os contornos do texto em `out`. Devolve quantos, ou -1 se passar de `max` ou
// faltar memoria.
static int textBuild(const Font *f, const TextSpec *t, u32 rgba, Path *out, int max)
{
	if (!f->data) return 0;
	float sc = stbtt_ScaleForPixelHeight(&f->info, t->size);
	int asc, desc, gap;
	stbtt_GetFontVMetrics(&f->info, &asc, &desc, &gap);
	float step = (asc - desc + gap) * sc * t->leading / 100.0f;
	float base = t->y;
	const char *s = t->s;
	int total = 0;

	while (*s) {
		float w = textLineWidth(f, s, sc, t->tracking);
		float x = t->x - (t->align == TA_CENTER ? w / 2 : t->align == TA_RIGHT ? w : 0);
		int prev = 0;
		while (*s && *s != '\n') {
			int g = stbtt_FindGlyphIndex(&f->info, utf8Next(&s)), adv, lsb;
			stbtt_GetGlyphHMetrics(&f->info, g, &adv, &lsb);
			if (prev) x += stbtt_GetGlyphKernAdvance(&f->info, prev, g) * sc;
			int n = textGlyph(f, g, x, base, sc, rgba, out + total, max - total);
			if (n < 0) {
				while (total) pathFree(&out[--total]);
				return -1;
			}
			total += n;
			x += adv * sc + t->tracking;
			prev = g;
		}
		if (*s == '\n') s++;
		base += step;
	}
	return total;
}
