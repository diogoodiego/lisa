// Imagens de uma camada de referencia. A camada guarda uma lista de imagens
// postas no canvas, e os pixels dela sao assados dessa lista. A imagem em si
// fica no cartao: o desenho guarda o nome do arquivo e onde ela esta.
//
// Sem GPU nem arquivo, para ser testado no PC.

#pragma once
#include <3ds.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define REF_MAX   8         // imagens por desenho
#define REF_SIDE  512       // o lado maior guardado na memoria
#define REF_NAME  95        // caminho a partir de sdmc:/3dsilu/
#define REF_SCALE_MIN 0.03f
#define REF_SCALE_MAX 8.0f

typedef struct {
	int  uses;              // camadas e passos do desfazer que a seguram
	u16  w, h;
	u32 *px;                // RGBA8 de alfa reto (r no byte alto); NULL se o arquivo sumiu
	char name[REF_NAME + 1];
} RefPic;

typedef struct {
	RefPic *pic;
	float   x, y;           // o centro, no canvas
	float   scale;          // px do canvas por px da imagem
	float   angle;          // radianos
	u8      flip;           // espelhada na horizontal
} RefItem;

// Quem le a imagem do cartao (o app, com libpng e libjpeg; os testes, de
// mentira). Devolve pixels de malloc com o lado maior ate REF_SIDE.
static bool refDecode(const char *name, u32 **px, int *w, int *h);

// Abre a imagem `name`. Se o arquivo nao abrir, com w e h dados (um desenho que
// ja a usava) ela fica sem pixels, guardando o lugar; sem eles, devolve NULL.
static RefPic *refPicOpen(const char *name, int w, int h)
{
	RefPic *p = (RefPic *)calloc(1, sizeof *p);
	if (!p) return NULL;
	p->uses = 1;
	size_t n = strlen(name);
	memcpy(p->name, name, n > REF_NAME ? REF_NAME : n);
	int gw = 0, gh = 0;
	if (refDecode(name, &p->px, &gw, &gh)) {
		p->w = gw; p->h = gh;
	} else if (w > 0 && h > 0) {
		p->px = NULL;
		p->w = w; p->h = h;
	} else {
		free(p);
		return NULL;
	}
	return p;
}

static void refPicDrop(RefPic *p)
{
	if (!p || --p->uses > 0) return;
	free(p->px);
	free(p);
}

static u32 refPicBytes(const RefPic *p)
{
	return p->px ? (u32)p->w * p->h * 4 : 0;
}

// Copia a lista; as imagens passam a ter mais um dono.
static void refListCopy(RefItem *dst, const RefItem *src, int n)
{
	for (int i = 0; i < n; i++) {
		dst[i] = src[i];
		dst[i].pic->uses++;
	}
}

static void refListDrop(RefItem *list, int n)
{
	for (int i = 0; i < n; i++) refPicDrop(list[i].pic);
}

// Os quatro cantos no canvas, a partir do de cima a esquerda, no sentido do
// relogio.
static void refCorners(const RefItem *it, float x[4], float y[4])
{
	float c = cosf(it->angle), s = sinf(it->angle);
	float hw = it->pic->w * it->scale / 2, hh = it->pic->h * it->scale / 2;
	static const float cx[4] = { -1, 1, 1, -1 }, cy[4] = { -1, -1, 1, 1 };
	for (int i = 0; i < 4; i++) {
		x[i] = it->x + cx[i] * hw * c - cy[i] * hh * s;
		y[i] = it->y + cx[i] * hw * s + cy[i] * hh * c;
	}
}

// O ponto (x, y) do canvas nas coordenadas da imagem. Diz se cai dentro dela.
static bool refToImage(const RefItem *it, float x, float y, float *u, float *v)
{
	float c = cosf(it->angle), s = sinf(it->angle);
	float dx = x - it->x, dy = y - it->y;
	float a = (dx * c + dy * s) / it->scale, b = (dy * c - dx * s) / it->scale;
	if (it->flip) a = -a;
	*u = a + it->pic->w / 2.0f;
	*v = b + it->pic->h / 2.0f;
	return *u >= 0 && *v >= 0 && *u < it->pic->w && *v < it->pic->h;
}

// A imagem de cima sob o ponto, ou -1. A lista vai de baixo para cima.
static int refHit(const RefItem *list, int n, float x, float y)
{
	float u, v;
	for (int i = n - 1; i >= 0; i--)
		if (refToImage(&list[i], x, y, &u, &v)) return i;
	return -1;
}

// Onde entra uma imagem nova: cabendo em boa parte do canvas, cada uma um
// pouco deslocada da anterior. (cx, cy) e o meio da vista.
static void refPlace(RefItem *it, RefPic *pic, int cw, int ch, float cx, float cy, int others)
{
	float s = fminf(cw * 0.6f / pic->w, ch * 0.8f / pic->h);
	it->pic = pic;
	it->x = cx + 14.0f * others;
	it->y = cy + 10.0f * others;
	it->scale = fminf(fmaxf(s, REF_SCALE_MIN), 1.0f);
	it->angle = 0;
	it->flip = 0;
}

// Soma em acc (r*a, g*a, b*a, a) a imagem no ponto (u, v), peso 256.
static void refSample(const RefPic *p, float u, float v, bool smooth, u64 acc[4])
{
	if (u < 0 || v < 0 || u >= p->w || v >= p->h) return;
	if (!smooth) {
		u32 c = p->px[(size_t)(int)v * p->w + (int)u], a = c & 0xFF;
		acc[0] += (u64)(c >> 24) * a * 256;
		acc[1] += (u64)((c >> 16) & 0xFF) * a * 256;
		acc[2] += (u64)((c >> 8) & 0xFF) * a * 256;
		acc[3] += (u64)a * 256;
		return;
	}
	float fu = u - 0.5f, fv = v - 0.5f;
	int x0 = (int)floorf(fu), y0 = (int)floorf(fv);
	int wx = (int)((fu - x0) * 16), wy = (int)((fv - y0) * 16);
	for (int j = 0; j < 2; j++)
		for (int i = 0; i < 2; i++) {
			int x = x0 + i, y = y0 + j;
			x = x < 0 ? 0 : x >= p->w ? p->w - 1 : x;
			y = y < 0 ? 0 : y >= p->h ? p->h - 1 : y;
			u32 wt = (u32)((i ? wx : 16 - wx) * (j ? wy : 16 - wy));
			u32 c = p->px[(size_t)y * p->w + x], a = c & 0xFF;
			acc[0] += (u64)(c >> 24) * a * wt;
			acc[1] += (u64)((c >> 16) & 0xFF) * a * wt;
			acc[2] += (u64)((c >> 8) & 0xFF) * a * wt;
			acc[3] += (u64)a * wt;
		}
}

// `s` sobre `d`, os dois de alfa reto.
static u32 refOver(u32 d, u32 s)
{
	u32 sa = s & 0xFF, da = d & 0xFF;
	if (sa == 255 || !da) return s;
	if (!sa) return d;
	u32 keep = da * (255 - sa) / 255, out = sa + keep, c = out;
	for (int sh = 8; sh < 32; sh += 8)
		c |= ((((s >> sh) & 0xFF) * sa + ((d >> sh) & 0xFF) * keep) / out) << sh;
	return c;
}

// Desenha a lista em `dst` (cw x ch). `smooth` filtra e alisa as bordas; sem
// ele e o rascunho rapido de enquanto se arrasta.
static void refBakeInto(u32 *dst, int cw, int ch, const RefItem *list, int n, bool smooth)
{
	memset(dst, 0, (size_t)cw * ch * 4);
	for (int k = 0; k < n; k++) {
		const RefItem *it = &list[k];
		const RefPic *p = it->pic;
		float xs[4], ys[4];
		refCorners(it, xs, ys);
		float lx = xs[0], hx = xs[0], ly = ys[0], hy = ys[0];
		for (int i = 1; i < 4; i++) {
			lx = fminf(lx, xs[i]); hx = fmaxf(hx, xs[i]);
			ly = fminf(ly, ys[i]); hy = fmaxf(hy, ys[i]);
		}
		int x0 = lx > 0 ? (int)lx : 0, y0 = ly > 0 ? (int)ly : 0;
		int x1 = hx < cw ? (int)ceilf(hx) : cw, y1 = hy < ch ? (int)ceilf(hy) : ch;

		// reduzida, cada pixel do canvas junta varias amostras
		int sub = 1;
		if (smooth && it->scale < 0.99f) {
			sub = (int)ceilf(1.0f / it->scale);
			if (sub > 4) sub = 4;
		}
		float c = cosf(it->angle), s = sinf(it->angle);
		float ux = (it->flip ? -c : c) / it->scale, uy = (it->flip ? -s : s) / it->scale;
		float vx_ = -s / it->scale, vy_ = c / it->scale;
		float u0 = p->w / 2.0f, v0 = p->h / 2.0f;

		for (int y = y0; y < y1; y++)
			for (int x = x0; x < x1; x++) {
				u64 acc[4] = { 0 };
				u32 out;
				if (!p->px) {                       // arquivo sumido: um xadrez cinza
					float dx = x + 0.5f - it->x, dy = y + 0.5f - it->y;
					float u = dx * ux + dy * uy + u0, v = dx * vx_ + dy * vy_ + v0;
					if (u < 0 || v < 0 || u >= p->w || v >= p->h) continue;
					out = ((x / 8 + y / 8) & 1) ? 0xA0A0A0A0u : 0xC8C8C8A0u;
				} else {
					for (int j = 0; j < sub; j++)
						for (int i = 0; i < sub; i++) {
							float dx = x + (i + 0.5f) / sub - it->x;
							float dy = y + (j + 0.5f) / sub - it->y;
							refSample(p, dx * ux + dy * uy + u0, dx * vx_ + dy * vy_ + v0, smooth, acc);
						}
					if (!acc[3]) continue;
					u32 a = (u32)(acc[3] / (256u * sub * sub));
					if (!a) continue;
					out = ((u32)(acc[0] / acc[3]) << 24) | ((u32)(acc[1] / acc[3]) << 16) |
					      ((u32)(acc[2] / acc[3]) << 8) | a;
				}
				dst[(size_t)y * cw + x] = refOver(dst[(size_t)y * cw + x], out);
			}
	}
}
