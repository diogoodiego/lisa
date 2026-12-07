// Atalhos configuraveis. Cada funcao tem um botao (ou L + botao). A entrada
// fisica e traduzida para o botao padrao da funcao, que e o que o resto do
// codigo le; as legendas saem desta mesma tabela.
#pragma once
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include "ui.h"

// onde a funcao vale: duas so disputam um botao se os lugares se cruzam
#define CX_DRAW  1
#define CX_MOVE  2
#define CX_XFORM 4
#define CX_NODE  8
#define CX_LIST  16
#define CX_HOME  32
#define CX_ED    (CX_DRAW | CX_MOVE | CX_XFORM | CX_NODE | CX_LIST)
#define CX_SEL   (CX_MOVE | CX_XFORM | CX_NODE | CX_LIST)

#define DPAD     (KEY_DUP | KEY_DDOWN | KEY_DLEFT | KEY_DRIGHT)
#define BINDABLE (KEY_A | KEY_B | KEY_X | KEY_Y | KEY_L | KEY_R | KEY_SELECT | \
                  KEY_START | KEY_ZL | KEY_ZR | DPAD)

typedef struct { u16 keys; u8 l; } Chord;     // keys == 0: sem atalho

// A ordem e a das abas da tela de atalhos. De ATL_UNDO a ATL_HOLD o main trata
// direto; dali em diante a funcao vira o botao padrao dela.
enum {
	ATL_UNDO, ATL_REDO, ATL_ZIN, ATL_ZOUT, ATL_ELEMS, ATL_HOLD, ATL_BACK, ATL_DEL,
	ATL_MOVE, ATL_PEN, ATL_ERASE, ATL_SHAPES, ATL_PANEL, ATL_MENU, ATL_BIG, ATL_SMALL, ATL_LPREV, ATL_LNEXT,
	ATL_XFORM, ATL_NODES, ATL_THIN, ATL_THICK, ATL_BELOW, ATL_ABOVE, ATL_FILL,
	ATL_NPREV, ATL_NNEXT, ATL_GRAB, ATL_CURVE, ATL_INSERT, ATL_CLOSE,
	ATL_MARK, ATL_GROUP, ATL_UNGROUP, ATL_LOCK,
	ATL_OPEN, ATL_NEW, ATL_COPY, ATL_RENAME, ATL_ERASEDOC, ATL_PLAY, ATL_CONFIG, ATL_QUIT,
	ATL_N
};

#define GRP_N 6
static const u8 GRP[GRP_N + 1] = { ATL_UNDO, ATL_MOVE, ATL_XFORM, ATL_NPREV, ATL_MARK, ATL_OPEN, ATL_N };
static const char *const GRP_NAME[GRP_N] = {
	"Geral", "Desenho", "Mover", "N\xC3\xB3s", "Lista", "In\xC3\xAD" "cio" };

typedef struct { const char *name; u8 ctx; Chord def; } Action;

static const Action ACT[ATL_N] = {
	[ATL_UNDO]     = { "Desfazer",         CX_ED,   { KEY_DLEFT, 1 } },
	[ATL_REDO]     = { "Refazer",          CX_ED,   { KEY_DRIGHT, 1 } },
	[ATL_ZIN]      = { "Aproximar",        CX_ED,   { KEY_DUP, 1 } },
	[ATL_ZOUT]     = { "Afastar",          CX_ED,   { KEY_DDOWN, 1 } },
	[ATL_ELEMS]    = { "Elementos",        CX_ED,   { KEY_Y, 1 } },
	[ATL_HOLD]     = { "Travar (segurar)", 0,       { KEY_R, 0 } },   // convive com toques
	[ATL_BACK]     = { "Voltar",           CX_SEL,  { KEY_B, 0 } },
	[ATL_DEL]      = { "Apagar",           CX_SEL,  { KEY_X, 0 } },

	[ATL_MOVE]     = { "Mover",            CX_DRAW | CX_MOVE | CX_XFORM, { KEY_Y, 0 } },
	[ATL_PEN]      = { "Pincel / gotas",   CX_DRAW, { KEY_X, 0 } },
	[ATL_ERASE]    = { "Borracha",         CX_DRAW, { KEY_B, 0 } },
	[ATL_SHAPES]   = { "Formas",           CX_DRAW, { KEY_A, 0 } },
	[ATL_PANEL]    = { "Painel de cor",    CX_DRAW | CX_MOVE, { KEY_SELECT, 0 } },
	[ATL_MENU]     = { "Menu",             CX_DRAW, { KEY_START, 0 } },
	[ATL_BIG]      = { "Pincel maior",     CX_DRAW, { KEY_DUP, 0 } },
	[ATL_SMALL]    = { "Pincel menor",     CX_DRAW, { KEY_DDOWN, 0 } },
	[ATL_LPREV]    = { "Camada abaixo",    CX_DRAW, { KEY_DLEFT, 0 } },
	[ATL_LNEXT]    = { "Camada acima",     CX_DRAW, { KEY_DRIGHT, 0 } },

	[ATL_XFORM]    = { "Transformar",      CX_MOVE | CX_XFORM, { KEY_START, 0 } },
	[ATL_NODES]    = { "Editar n\xC3\xB3s",    CX_MOVE | CX_XFORM, { KEY_A, 0 } },
	[ATL_THIN]     = { "Mais fino",        CX_MOVE, { KEY_L, 0 } },
	[ATL_THICK]    = { "Mais grosso",      CX_MOVE, { KEY_R, 0 } },
	[ATL_BELOW]    = { "Para tr\xC3\xA1s",     CX_XFORM | CX_LIST, { KEY_L, 0 } },
	[ATL_ABOVE]    = { "Para a frente",    CX_XFORM | CX_LIST, { KEY_R, 0 } },
	[ATL_FILL]     = { "Preencher",        CX_XFORM, { KEY_SELECT, 0 } },

	[ATL_NPREV]    = { "N\xC3\xB3 anterior",   CX_NODE, { KEY_L, 0 } },
	[ATL_NNEXT]    = { "Pr\xC3\xB3ximo n\xC3\xB3", CX_NODE, { KEY_R, 0 } },
	[ATL_GRAB]     = { "Pegar / soltar",   CX_NODE, { KEY_A, 0 } },
	[ATL_CURVE]    = { "Canto / suave",    CX_NODE, { KEY_Y, 0 } },
	[ATL_INSERT]   = { "Inserir n\xC3\xB3",    CX_NODE, { KEY_SELECT, 0 } },
	[ATL_CLOSE]    = { "Abrir / fechar",   CX_NODE, { KEY_START, 0 } },

	[ATL_MARK]     = { "Marcar",           CX_LIST, { KEY_A, 0 } },
	[ATL_GROUP]    = { "Agrupar",          CX_LIST, { KEY_Y, 0 } },
	[ATL_UNGROUP]  = { "Desagrupar",       CX_LIST, { KEY_SELECT, 0 } },
	[ATL_LOCK]     = { "Bloquear",         CX_LIST, { KEY_DLEFT | KEY_DRIGHT, 0 } },

	[ATL_OPEN]     = { "Abrir",            CX_HOME, { KEY_A, 0 } },
	[ATL_NEW]      = { "Novo",             CX_HOME, { KEY_Y, 0 } },
	[ATL_COPY]     = { "Duplicar",         CX_HOME, { KEY_L, 0 } },
	[ATL_RENAME]   = { "Renomear",         CX_HOME, { KEY_SELECT, 0 } },
	[ATL_ERASEDOC] = { "Apagar desenho",   CX_HOME, { KEY_X, 0 } },
	[ATL_PLAY]     = { "Time-lapse",       CX_HOME, { KEY_R, 0 } },
	[ATL_CONFIG]   = { "Atalhos",          CX_HOME, { KEY_B, 0 } },
	[ATL_QUIT]     = { "Fechar o app",     CX_HOME, { KEY_START, 0 } },
};

static Chord atalho[ATL_N];
static bool  configOpen;       // a tela de atalhos esta aberta

static void bindDefaults(void)
{
	for (int a = 0; a < ATL_N; a++) atalho[a] = ACT[a].def;
}

// Sem estas o usuario ficaria preso num modo
static bool bindNeeded(int a) { return a == ATL_BACK || a == ATL_MENU; }

// Direcional que empurra o selecionado ou anda numa lista: nao se troca
static u32 bindReserved(int ctx)
{
	if (ctx & (CX_MOVE | CX_XFORM | CX_NODE)) return DPAD;
	if (ctx & (CX_LIST | CX_HOME)) return KEY_DUP | KEY_DDOWN;
	return 0;
}

// Por que o atalho nao serve para a funcao; NULL se serve
static const char *bindRefuse(int a, Chord c)
{
	if (!c.keys) return bindNeeded(a) ? "Esta fun\xC3\xA7\xC3\xA3o precisa de um bot\xC3\xA3o" : NULL;
	if ((c.keys & ~BINDABLE) || (c.l && (c.keys & KEY_L))) return "Esse bot\xC3\xA3o n\xC3\xA3o serve";
	if (a == ATL_HOLD && (c.l || (c.keys & (KEY_L | DPAD)))) return "Para segurar: A, B, X, Y, R, Start...";
	if (ACT[a].ctx == CX_HOME && c.l) return "Na tela inicial n\xC3\xA3o h\xC3\xA1 L + bot\xC3\xA3o";
	if (!c.l && (c.keys & bindReserved(ACT[a].ctx))) return "Direcional reservado: use L + ele";
	return NULL;
}

static bool bindClash(int a, int b)
{
	return a != b && (ACT[a].ctx & ACT[b].ctx) && atalho[a].l == atalho[b].l && (atalho[a].keys & atalho[b].keys);
}

// Poe o atalho na funcao. Quem o usava fica com o antigo dela, se couber, ou
// sem atalho; msg conta o que aconteceu. Recusa quando varias funcoes usam o
// botao e alguma ficaria sem nada: apagar um monte sem avisar seria pior.
// false: nada mudou.
static bool bindSet(int a, Chord c, char *msg, size_t len)
{
	const char *why = bindRefuse(a, c);
	msg[0] = '\0';
	if (why) { snprintf(msg, len, "%s", why); return false; }
	Chord before[ATL_N], old = atalho[a];
	memcpy(before, atalho, sizeof atalho);
	atalho[a] = c;
	int hit = 0, lost = 0, first = a;
	for (int b = 0; b < ATL_N; b++) {
		if (!bindClash(a, b)) continue;
		if (!hit++) first = b;
		atalho[b] = old;
		bool fits = old.keys && !bindRefuse(b, old);
		for (int k = 0; fits && k < ATL_N; k++) fits = !bindClash(b, k);
		if (fits) {
			snprintf(msg, len, "Trocado com %s", ACT[b].name);
		} else if (bindNeeded(b)) {
			memcpy(atalho, before, sizeof atalho);
			snprintf(msg, len, "%s ficaria sem bot\xC3\xA3o", ACT[b].name);
			return false;
		} else {
			atalho[b] = (Chord){ 0, 0 };
			lost++;
			snprintf(msg, len, "%s ficou sem atalho", ACT[b].name);
		}
	}
	if (hit > 1 && lost) {
		memcpy(atalho, before, sizeof atalho);
		snprintf(msg, len, "Em uso por %s e outras: libere antes", ACT[first].name);
		return false;
	}
	if (hit > 1 && !lost) snprintf(msg, len, "Trocado com %s e mais %d", ACT[first].name, hit - 1);
	return true;
}

#define BIND_FILE "sdmc:/3dsilu/atalhos.cfg"

static bool bindSave(void)
{
	mkdir("sdmc:/3dsilu", 0777);
	FILE *f = fopen(BIND_FILE, "wb");
	if (!f) return false;
	u8 buf[5 + ATL_N * 3] = { 'A', 'T', 'L', '1', ATL_N };
	for (int a = 0; a < ATL_N; a++) {
		buf[5 + a * 3] = atalho[a].keys & 0xFF;
		buf[6 + a * 3] = atalho[a].keys >> 8;
		buf[7 + a * 3] = atalho[a].l;
	}
	bool ok = fwrite(buf, 1, sizeof buf, f) == sizeof buf;
	return fclose(f) == 0 && ok;
}

// Arquivo ausente, de outra versao ou incoerente: vale o padrao
static void bindLoad(void)
{
	bindDefaults();
	FILE *f = fopen(BIND_FILE, "rb");
	if (!f) return;
	u8 buf[5 + ATL_N * 3];
	bool ok = fread(buf, 1, sizeof buf, f) == sizeof buf && !memcmp(buf, "ATL1", 4) && buf[4] == ATL_N;
	fclose(f);
	if (!ok) return;
	for (int a = 0; a < ATL_N; a++)
		atalho[a] = (Chord){ buf[5 + a * 3] | (buf[6 + a * 3] << 8), buf[7 + a * 3] != 0 };
	for (int a = 0; a < ATL_N; a++) {
		bool bad = bindRefuse(a, atalho[a]) != NULL;
		for (int b = 0; b < ATL_N; b++) bad = bad || bindClash(a, b);
		if (bad) { bindDefaults(); return; }
	}
}

// down: botoes apertados sem o L; chord: apertados com o L seguro
static bool bindFired(int a, u32 down, u32 chord)
{
	return ((atalho[a].l ? chord : down) & atalho[a].keys) != 0;
}

// Fora do editor principal, onde os botoes chegam crus
static bool bindNow(int a, u32 down, u32 held)
{
	if (atalho[a].l != ((held & KEY_L) != 0)) return false;
	return (down & atalho[a].keys) != 0;
}

// Algum atalho usa o botao? (ZL e ZR dao zoom enquanto ninguem os pega)
static bool bindUses(u32 key)
{
	for (int a = 0; a < ATL_N; a++)
		if (atalho[a].keys & key) return true;
	return false;
}

// Troca os botoes fisicos pelos que o codigo do contexto espera
static u32 bindMap(int ctx, u32 down, u32 chord)
{
	u32 out = down & (~BINDABLE | bindReserved(ctx));    // toque e direcional fixo
	for (int a = ATL_BACK; a < ATL_N; a++) {
		if (!(ACT[a].ctx & ctx) || !bindFired(a, down, chord)) continue;
		u32 k = ACT[a].def.keys;
		out |= (k == (KEY_DLEFT | KEY_DRIGHT)) ? KEY_DRIGHT : k;
	}
	return out;
}

// ----------------------------------------------------------------- legendas

// Nome curto do botao, no formato do uiKey (setas pelo ultimo caractere)
static void chordLabel(Chord c, char *out, size_t len)
{
	static const struct { u32 key; const char *name; } K[] = {
		{ KEY_A, "A" }, { KEY_B, "B" }, { KEY_X, "X" }, { KEY_Y, "Y" }, { KEY_L, "L" }, { KEY_R, "R" },
		{ KEY_SELECT, "SEL" }, { KEY_START, "ST" }, { KEY_ZL, "ZL" }, { KEY_ZR, "ZR" },
		{ KEY_DUP | KEY_DDOWN, "|" }, { KEY_DLEFT | KEY_DRIGHT, "=" },
		{ KEY_DUP, "^" }, { KEY_DDOWN, "_" }, { KEY_DLEFT, "<" }, { KEY_DRIGHT, ">" } };
	out[0] = '\0';
	for (unsigned i = 0; i < sizeof K / sizeof K[0]; i++)
		if (c.keys == K[i].key) {
			snprintf(out, len, "%s%s", c.l ? "L+" : "", K[i].name);
			return;
		}
}

static void bindLabel(int a, char *out, size_t len) { chordLabel(atalho[a], out, len); }

// Duas funcoes num item so: "L R", ou a seta dupla quando sao opostas
static void bindPair(int a, int b, char *out, size_t len)
{
	Chord both = { atalho[a].keys | atalho[b].keys, atalho[a].l };
	if (atalho[a].l == atalho[b].l && (both.keys == (KEY_DUP | KEY_DDOWN) || both.keys == (KEY_DLEFT | KEY_DRIGHT))) {
		chordLabel(both, out, len);
		return;
	}
	char x[8], y[8];
	bindLabel(a, x, sizeof x);
	bindLabel(b, y, sizeof y);
	snprintf(out, len, "%s%s%s", x, x[0] && y[0] ? " " : "", y);
}

// Item de legenda: botoes fixos (fix) ou os das funcoes a e b
typedef struct { const char *fix; s8 a, b; u8 icon; } HintDef;
#define H1(a, icon)    { NULL, a, -1, icon }
#define H2(a, b, icon) { NULL, a, b, icon }
#define HF(s, icon)    { s, -1, -1, icon }

static void bindLegend(C2D_TextBuf buf, const HintDef *d, int n, float y, float height)
{
	Hint h[12];
	char label[12][16];
	int  m = 0;
	for (int i = 0; i < n && m < 12; i++) {
		if      (d[i].fix)   snprintf(label[m], sizeof label[m], "%s", d[i].fix);
		else if (d[i].b < 0) bindLabel(d[i].a, label[m], sizeof label[m]);
		else                 bindPair(d[i].a, d[i].b, label[m], sizeof label[m]);
		if (!label[m][0]) continue;                  // sem atalho, sem item
		h[m] = (Hint){ label[m], d[i].icon };
		m++;
	}
	if (m) uiLegend(buf, h, m, y, height);
}
