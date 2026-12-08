// O que descreve um pincel, e o texto "chave=valor" que serve aos arquivos de
// pincel e ao projeto (os tracos vetoriais levam o pincel junto). Quem pinta
// esta em tinta.h.

#pragma once
#include <3ds.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BRUSH_NAME 24        // com o zero
#define TEX_NAME   24

enum { BS_ROUND, BS_SQUARE, BS_FLAT, BS_TIP };      // formato da ponta
enum { BR_FIXED, BR_FOLLOW, BR_RANDOM };            // giro de cada estampa

// So bytes, entao dois pinceis iguais sao iguais no memcmp (os preenchidos
// partem de uma copia de BRUSH_PLAIN ou de memoria zerada).
typedef struct {
	char name[BRUSH_NAME];
	char tip[TEX_NAME];      // imagem da ponta, no BS_TIP
	char grain[TEX_NAME];    // textura do papel, ou vazio
	u8   shape, rot;
	u8   hardness;           // % do raio que e cheio
	u8   spacing;            // % do diametro entre estampas
	u8   scatter;            // % do diametro, para os lados
	u8   angle;              // graus, de 0 a 179
	u8   grainDepth;         // %
	u8   taperIn, taperOut;  // px
	s8   speedSize, speedOpacity;    // % por velocidade: + aumenta, - diminui
	u8   flow;               // % que cada estampa deposita
	u8   buildUp;            // as estampas se somam (aerografo)
	u8   mix;                // 0 pinta; acima disso borra, e e a forca
	u8   ink;                // borrando, quanto de cor nova entra
	u8   sampleAll;          // borrando, le a imagem inteira
	u8   wetEdge;            // % de borda escurecida no fim do traco
	u8   hueJitter, valJitter;       // % de variacao por estampa
} Brush;

// O pincel de sempre: desenha pixel a pixel como antes de haver outros.
#define BRUSH_PLAIN_INIT { .name = "Redondo", .hardness = 65, .spacing = 25, .flow = 100 }
static const Brush BRUSH_PLAIN = BRUSH_PLAIN_INIT;

// Desenha como o simples? Nome e dinamica por velocidade nao contam.
static bool brushIsPlain(const Brush *b)
{
	return b->shape == BS_ROUND && b->hardness == 65 && b->spacing == 25 && !b->scatter &&
	       !b->grain[0] && !b->taperIn && !b->taperOut && b->flow == 100 && !b->buildUp &&
	       !b->mix && !b->wetEdge && !b->hueJitter && !b->valJitter;
}

// Um traco dele e uma linha cheia? Entao as curvas da GPU e do SVG o
// representam bem.
static bool brushIsSolid(const Brush *b)
{
	return b->shape == BS_ROUND && !b->scatter && !b->grain[0] && !b->taperIn && !b->taperOut &&
	       b->flow == 100 && !b->buildUp && !b->wetEdge && !b->hueJitter && !b->valJitter &&
	       b->hardness >= 40 && b->spacing <= 40;
}

// ------------------------------------------------------------------ texto

enum { BK_U8, BK_S8, BK_ENUM, BK_TEXT };

typedef struct {
	const char *key;
	u8 type;
	u8 at;                   // deslocamento na struct
	s16 lo, hi;              // limites; no texto, o tamanho
	const char *names;       // valores de um BK_ENUM, separados por espaco
} BrushKey;

#define BK(f) (u8)offsetof(Brush, f)
static const BrushKey brushKey[] = {
	{ "nome",          BK_TEXT, BK(name),  0, BRUSH_NAME, NULL },
	{ "forma",         BK_ENUM, BK(shape), 0, 3, "redonda quadrada chata ponta" },
	{ "ponta",         BK_TEXT, BK(tip),   0, TEX_NAME, NULL },
	{ "dureza",        BK_U8,   BK(hardness),   0, 100, NULL },
	{ "espacamento",   BK_U8,   BK(spacing),    1, 200, NULL },
	{ "dispersao",     BK_U8,   BK(scatter),    0, 200, NULL },
	{ "rotacao",       BK_ENUM, BK(rot),        0, 2, "fixa traco aleatoria" },
	{ "angulo",        BK_U8,   BK(angle),      0, 179, NULL },
	{ "grao",          BK_TEXT, BK(grain), 0, TEX_NAME, NULL },
	{ "profundidade",  BK_U8,   BK(grainDepth), 0, 100, NULL },
	{ "afinar_inicio", BK_U8,   BK(taperIn),    0, 200, NULL },
	{ "afinar_fim",    BK_U8,   BK(taperOut),   0, 200, NULL },
	{ "vel_tamanho",   BK_S8,   BK(speedSize),    -100, 100, NULL },
	{ "vel_opacidade", BK_S8,   BK(speedOpacity), -100, 100, NULL },
	{ "fluxo",         BK_U8,   BK(flow),       1, 100, NULL },
	{ "acumula",       BK_U8,   BK(buildUp),    0, 1, NULL },
	{ "mistura",       BK_U8,   BK(mix),        0, 100, NULL },
	{ "tinta",         BK_U8,   BK(ink),        0, 100, NULL },
	{ "amostra_tudo",  BK_U8,   BK(sampleAll),  0, 1, NULL },
	{ "borda_molhada", BK_U8,   BK(wetEdge),    0, 100, NULL },
	{ "var_matiz",     BK_U8,   BK(hueJitter),  0, 100, NULL },
	{ "var_valor",     BK_U8,   BK(valJitter),  0, 100, NULL },
};
#undef BK
#define BRUSH_KEYS ((int)(sizeof brushKey / sizeof brushKey[0]))

#define BRUSH_TEXT 640       // um pincel inteiro cabe com folga

static void brushSetKey(Brush *b, const BrushKey *k, const char *v, size_t len)
{
	u8 *at = (u8 *)b + k->at;
	if (k->type == BK_TEXT) {
		size_t n = len < (size_t)k->hi - 1 ? len : (size_t)k->hi - 1;
		while (n < len && n && (v[n] & 0xC0) == 0x80) n--;   // nao corta um UTF-8
		memset(at, 0, k->hi);
		memcpy(at, v, n);
		return;
	}
	if (k->type == BK_ENUM) {
		const char *s = k->names;
		for (int i = 0; *s; i++) {
			const char *e = strchr(s, ' ');
			size_t n = e ? (size_t)(e - s) : strlen(s);
			if (n == len && !memcmp(s, v, n)) { *at = i; return; }
			s += n + (e ? 1 : 0);
		}
		return;
	}
	char num[8] = "";
	memcpy(num, v, len < sizeof num - 1 ? len : sizeof num - 1);
	int x = atoi(num);
	x = x < k->lo ? k->lo : x > k->hi ? k->hi : x;
	if (k->type == BK_S8) *(s8 *)at = x;
	else                  *at = x;
}

// Le um pincel. Chave desconhecida ou linha torta nao atrapalha o resto; o
// que faltar fica como no pincel simples.
static void brushParse(const char *text, size_t len, Brush *b)
{
	*b = BRUSH_PLAIN;
	const char *p = text, *end = text + len;
	while (p < end) {
		const char *eol = (const char *)memchr(p, '\n', end - p);
		const char *stop = eol ? eol : end;
		if (stop > p && stop[-1] == '\r') stop--;
		const char *eq = (const char *)memchr(p, '=', stop - p);
		if (eq && *p != '#') {
			for (int i = 0; i < BRUSH_KEYS; i++)
				if (strlen(brushKey[i].key) == (size_t)(eq - p) && !memcmp(brushKey[i].key, p, eq - p))
					brushSetKey(b, &brushKey[i], eq + 1, stop - eq - 1);
		}
		p = eol ? eol + 1 : end;
	}
}

// Escreve so o que difere do simples (e o nome). Devolve o tamanho.
static size_t brushFormat(const Brush *b, char *out, size_t cap)
{
	size_t n = 0;
	for (int i = 0; i < BRUSH_KEYS; i++) {
		const BrushKey *k = &brushKey[i];
		const u8 *at = (const u8 *)b + k->at;
		const u8 *std = (const u8 *)&BRUSH_PLAIN + k->at;
		bool same = k->type == BK_TEXT ? !strcmp((const char *)at, (const char *)std) : *at == *std;
		if (same && i) continue;
		char val[BRUSH_NAME + 8];
		if (k->type == BK_TEXT) {
			snprintf(val, sizeof val, "%.*s", k->hi - 1, (const char *)at);
		} else if (k->type == BK_ENUM) {
			const char *s = k->names;
			for (int j = 0; j < *at && strchr(s, ' '); j++) s = strchr(s, ' ') + 1;
			const char *e = strchr(s, ' ');
			snprintf(val, sizeof val, "%.*s", (int)(e ? (size_t)(e - s) : strlen(s)), s);
		} else {
			snprintf(val, sizeof val, "%d", k->type == BK_S8 ? *(const s8 *)at : *at);
		}
		int w = snprintf(out + n, cap - n, "%s=%s\n", k->key, val);
		if (w < 0 || (size_t)w >= cap - n) break;
		n += w;
	}
	return n;
}
