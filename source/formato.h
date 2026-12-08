// O conteudo do arquivo de projeto.
//
// v2: uma sequencia de blocos [tag de 4 letras][u32 tamanho][dados]. Quem le
// pula o bloco que nao conhece, entao mascaras, animacao e texto entram sem
// quebrar o que ja foi gravado.
//
//   "DOC " u16 largura, u16 altura, u8 camadas, u8 ativa      (o primeiro)
//   "LAYR" u8 tipo, u8 flags (1 bloqueada, 2 oculta, 4 alfa bloqueado,
//          8 recorte), u8 opacidade, u8 modo,
//          u8 tamanho do nome, nome                          (um por camada)
//   "PIXL" pixels da camada raster do ultimo LAYR
//   "MASK" a mascara dele, um byte por pixel (so se houver)
//   "PATH" u16 caminhos; cada um: u16 nos, u8 largura, u32 cor, u8 flags,
//          u8 espessura variavel, os nos e, se variavel, u16 por no
//   "BRSH" u8 pinceis; cada um: u16 tamanho e o texto chave=valor
//          (depois do DOC, so se algum caminho nao usa o simples)
//   "PBRS" u16 caminhos, um byte por caminho do ultimo PATH: 0 e o simples
//   "PFIL" u16 caminhos; cada um: u8 estilo, u16 espelho (so se houver)
//   "GUID" as guias do desenho (depois do DOC, so se houver alguma)
//
// v1 (so leitura): as camadas em sequencia, sem blocos, e no fim o que versoes
// antigas ignoravam (bloqueio, ocultas, espessura por no).

#pragma once
#include "doc.h"
#include "guias.h"

#define NODE_BYTES 13

static void putNodes(u8 **p, const Path *pa)
{
	for (int j = 0; j < pa->count; j++) {
		const Node *nd = &pa->n[j];
		p_u16(*p, (u16)nd->x);          p_u16(*p + 2,  (u16)nd->y);
		p_u16(*p + 4, (u16)nd->ix);     p_u16(*p + 6,  (u16)nd->iy);
		p_u16(*p + 8, (u16)nd->ox);     p_u16(*p + 10, (u16)nd->oy);
		(*p)[12] = nd->smooth;
		*p += NODE_BYTES;
	}
}

// Um caminho: os 8 bytes do cabecalho em `head` (nos, largura, cor, flags) e
// os nos em *p, iguais nas duas versoes.
static bool getPath(const u8 *head, const u8 **p, const u8 *end, Path *out)
{
	u16 nc = g_u16(head);
	u8  wd = head[2];
	if (nc < 2 || nc > NODE_MAX || (size_t)(end - *p) < (size_t)nc * NODE_BYTES) return false;
	Node *nd = (Node *)malloc(sizeof(Node) * nc);
	if (!nd) return false;
	for (int j = 0; j < nc; j++) {
		const u8 *s = *p;
		nd[j].x  = (s16)g_u16(s);      nd[j].y  = (s16)g_u16(s + 2);
		nd[j].ix = (s16)g_u16(s + 4);  nd[j].iy = (s16)g_u16(s + 6);
		nd[j].ox = (s16)g_u16(s + 8);  nd[j].oy = (s16)g_u16(s + 10);
		nd[j].smooth = s[12];
		nd[j].w = 0;
		*p += NODE_BYTES;
	}
	out->n = nd; out->count = nc;
	out->width = wd ? wd : 1;
	out->rgba = g_u32(head + 3);
	out->brush = out->style = 0;
	out->mirror = 0;
	pathSetFlags(out, head[7]);
	return true;
}

static bool getWidths(const u8 **p, const u8 *end, Path *pa)
{
	if (end - *p < pa->count * 2) return false;
	for (int j = 0; j < pa->count; j++, *p += 2) pa->n[j].w = g_u16(*p);
	return true;
}

static void putTag(u8 **p, const char *tag, size_t len)
{
	memcpy(*p, tag, 4);
	p_u32(*p + 4, (u32)len);
	*p += 8;
}

static size_t pathsBytes(const Layer *L)
{
	size_t len = 2;
	for (int k = 0; k < L->paths; k++) {
		const Path *pa = &L->path[k];
		len += 9 + (size_t)pa->count * NODE_BYTES + (pathVariable(pa) ? (size_t)pa->count * 2 : 0);
	}
	return len;
}

static bool layerBrushed(const Layer *L)
{
	for (int k = 0; k < L->paths; k++)
		if (pathBrush(&L->path[k]) != &BRUSH_PLAIN) return true;
	return false;
}

static bool layerStyled(const Layer *L)
{
	for (int k = 0; k < L->paths; k++)
		if (L->path[k].style || L->path[k].mirror) return true;
	return false;
}

#define GUID_BYTES (10 + 2 * (2 + 2 * PERSP_MAX))

static void putGuides(u8 *p, const Guides *g)
{
	const u8 head[10] = { 1, g->sym, g->sectors, g->live, g->grid, g->spacing,
	                      g->snap, g->persp, g->assist, g->laid };
	memcpy(p, head, sizeof head);
	p += sizeof head;
	p_u16(p, (u16)clamp16(g->cx * 4)); p_u16(p + 2, (u16)clamp16(g->cy * 4));
	for (int i = 0; i < PERSP_MAX; i++) {
		p_u16(p + 4 + i * 4, (u16)clamp16(g->vx[i] * 4));
		p_u16(p + 6 + i * 4, (u16)clamp16(g->vy[i] * 4));
	}
}

// O que vier fora de faixa fica no padrao: guia ruim nao impede abrir.
static void getGuides(const u8 *p, size_t len, Guides *g)
{
	if (len < GUID_BYTES || p[0] != 1) return;
	if (p[1] < SYM_N) g->sym = p[1];
	if (p[2] >= 2 && p[2] <= SYM_MAX) g->sectors = p[2];
	g->live = p[3] != 0;
	if (p[4] < GRID_N) g->grid = p[4];
	if (p[5] >= GRID_MIN && p[5] <= GRID_MAX) g->spacing = p[5];
	g->snap = p[6] != 0;
	if (p[7] <= PERSP_MAX) g->persp = p[7];
	g->assist = p[8] != 0;
	if (p[9] <= PERSP_MAX) g->laid = p[9];
	p += 10;
	g->cx = (s16)g_u16(p) / 4.0f; g->cy = (s16)g_u16(p + 2) / 4.0f;
	for (int i = 0; i < PERSP_MAX; i++) {
		g->vx[i] = (s16)g_u16(p + 4 + i * 4) / 4.0f;
		g->vy[i] = (s16)g_u16(p + 6 + i * 4) / 4.0f;
	}
}

// Bloco REFS: quantas e, de cada uma, nome, tamanho da imagem, centro, escala,
// giro e espelho.
static size_t refsBytes(const Layer *L)
{
	size_t n = 1;
	for (int i = 0; i < L->refs; i++) n += 1 + strlen(L->ref[i].pic->name) + 4 + 16 + 1;
	return n;
}

static void putFloat(u8 *p, float f)
{
	u32 u;
	memcpy(&u, &f, 4);
	p_u32(p, u);
}

static float getFloat(const u8 *p)
{
	u32 u = g_u32(p);
	float f;
	memcpy(&f, &u, 4);
	return f;
}

static void putRefs(u8 *p, const Layer *L)
{
	*p++ = L->refs;
	for (int i = 0; i < L->refs; i++) {
		const RefItem *it = &L->ref[i];
		size_t n = strlen(it->pic->name);
		*p++ = n;
		memcpy(p, it->pic->name, n);
		p += n;
		p_u16(p, it->pic->w); p_u16(p + 2, it->pic->h);
		putFloat(p + 4, it->x);
		putFloat(p + 8, it->y);
		putFloat(p + 12, it->scale);
		putFloat(p + 16, it->angle);
		p[20] = it->flip;
		p += 21;
	}
}

// O nome vira caminho no cartao: nada que saia da pasta do app.
static bool refNameOk(const char *s)
{
	return s[0] && s[0] != '/' && !strstr(s, "..") && !strchr(s, ':') && !strchr(s, '\\');
}

// Transforma a camada raster `nl[at]` na de referencia que o bloco descreve,
// abrindo as imagens. Uma ja aberta nas anteriores e dividida.
static bool getRefs(const u8 *p, const u8 *end, Layer *nl, int at)
{
	Layer *L = &nl[at];
	if (end - p < 1 || *p > REF_MAX || !layerSetKind(L, LK_REF)) return false;
	int count = *p++;
	for (int i = 0; i < count; i++) {
		if (end - p < 1) return false;
		size_t n = *p++;
		if (n > REF_NAME || (size_t)(end - p) < n + 21) return false;
		char name[REF_NAME + 1];
		memcpy(name, p, n);
		name[n] = 0;
		p += n;
		int w = g_u16(p), h = g_u16(p + 2);
		float x = getFloat(p + 4), y = getFloat(p + 8);
		float scale = getFloat(p + 12), angle = getFloat(p + 16);
		u8 flip = p[20] & 1;
		p += 21;
		if (!refNameOk(name) || !w || !h || w > 4096 || h > 4096 ||
		    !(x > -8000 && x < 8000 && y > -8000 && y < 8000) ||
		    !(scale > 0 && scale <= REF_SCALE_MAX * 8) || !(angle > -100 && angle < 100)) return false;

		RefPic *pic = NULL;
		for (int a = 0; a <= at && !pic; a++)
			for (int k = 0; k < nl[a].refs && !pic; k++)
				if (!strcmp(nl[a].ref[k].pic->name, name)) pic = nl[a].ref[k].pic;
		if (pic) pic->uses++;
		else     pic = refPicOpen(name, w, h);
		if (!pic) return false;
		RefItem *it = &L->ref[L->refs++];
		it->pic = pic;
		it->x = x; it->y = y; it->angle = angle; it->flip = flip;
		// o arquivo trocado por outro de tamanho diferente ocupa o mesmo lugar
		it->scale = pic->w == w ? scale : scale * w / pic->w;
	}
	return true;
}

// O documento aberto em v2 (malloc), com `act` como camada ativa.
static u8 *docSerialize(int act, size_t *lenOut)
{
	size_t pix = (size_t)CANVAS_W * CANVAS_H * 4;
	size_t len = 8 + 6;

	// so os pinceis em uso vao para o arquivo, renumerados
	u8  remap[DOC_BRUSHES + 1] = { 0 }, used[DOC_BRUSHES];
	int nUsed = 0;
	for (int i = 0; i < doc.n; i++)
		for (int k = 0; k < layer[i].paths; k++) {
			const Path *pa = &layer[i].path[k];
			if (pathBrush(pa) == &BRUSH_PLAIN || remap[pa->brush]) continue;
			used[nUsed] = pa->brush - 1;
			remap[pa->brush] = ++nUsed;
		}
	char text[BRUSH_TEXT];
	size_t brshLen = 1;
	for (int i = 0; i < nUsed; i++) brshLen += 2 + brushFormat(&docBrush[used[i]], text, sizeof text);
	if (nUsed) len += 8 + brshLen;
	if (guidesAny(&guides)) len += 8 + GUID_BYTES;

	for (int i = 0; i < doc.n; i++) {
		if (layer[i].kind == LK_VECTOR && layerBrushed(&layer[i])) len += 8 + 2 + layer[i].paths;
		if (layer[i].kind == LK_VECTOR && layerStyled(&layer[i])) len += 8 + 2 + 3 * layer[i].paths;
		len += 8 + 5 + strlen(layer[i].name);
		len += 8 + (layer[i].kind == LK_VECTOR ? pathsBytes(&layer[i]) : pix);
		if (layer[i].mask) len += 8 + pix / 4;
		if (layer[i].kind == LK_REF) len += 8 + refsBytes(&layer[i]);
	}

	u8 *raw = (u8 *)malloc(len);
	if (!raw) return NULL;
	u8 *p = raw;

	putTag(&p, "DOC ", 6);
	p_u16(p, CANVAS_W); p_u16(p + 2, CANVAS_H);
	p[4] = doc.n; p[5] = act;
	p += 6;

	if (guidesAny(&guides)) {
		putTag(&p, "GUID", GUID_BYTES);
		putGuides(p, &guides);
		p += GUID_BYTES;
	}

	if (nUsed) {
		putTag(&p, "BRSH", brshLen);
		*p++ = nUsed;
		for (int i = 0; i < nUsed; i++) {
			size_t n = brushFormat(&docBrush[used[i]], text, sizeof text);
			p_u16(p, n);
			memcpy(p + 2, text, n);
			p += 2 + n;
		}
	}

	for (int i = 0; i < doc.n; i++) {
		const Layer *L = &layer[i];
		size_t nl = strlen(L->name);
		putTag(&p, "LAYR", 5 + nl);
		// a de referencia vai como raster vazia mais o bloco REFS: um app antigo
		// abre o desenho, so sem as imagens
		*p++ = L->kind == LK_REF ? LK_RASTER : L->kind;
		*p++ = layerFlags(L);
		*p++ = L->opacity;
		*p++ = L->blend;
		*p++ = nl;
		memcpy(p, L->name, nl);
		p += nl;

		if (L->mask) {
			putTag(&p, "MASK", pix / 4);
			memcpy(p, L->mask, pix / 4);
			p += pix / 4;
		}
		if (L->kind != LK_VECTOR) {
			putTag(&p, "PIXL", pix);
			if (L->kind == LK_REF) memset(p, 0, pix);
			else                   memcpy(p, L->px, pix);
			p += pix;
			if (L->kind == LK_REF) {
				putTag(&p, "REFS", refsBytes(L));
				putRefs(p, L);
				p += refsBytes(L);
			}
			continue;
		}
		putTag(&p, "PATH", pathsBytes(L));
		p_u16(p, L->paths); p += 2;
		for (int k = 0; k < L->paths; k++) {
			const Path *pa = &L->path[k];
			bool var = pathVariable(pa);
			p_u16(p, pa->count);
			p[2] = pa->width;
			p_u32(p + 3, pa->rgba);
			p[7] = pathFlags(pa);
			p[8] = var;
			p += 9;
			putNodes(&p, pa);
			for (int j = 0; var && j < pa->count; j++, p += 2) p_u16(p, pa->n[j].w);
		}
		if (layerBrushed(L)) {
			putTag(&p, "PBRS", 2 + L->paths);
			p_u16(p, L->paths); p += 2;
			for (int k = 0; k < L->paths; k++)
				*p++ = pathBrush(&L->path[k]) == &BRUSH_PLAIN ? 0 : remap[L->path[k].brush];
		}
		if (layerStyled(L)) {
			putTag(&p, "PFIL", 2 + 3 * L->paths);
			p_u16(p, L->paths); p += 2;
			for (int k = 0; k < L->paths; k++, p += 3) {
				p[0] = L->path[k].style;
				p_u16(p + 1, L->path[k].mirror);
			}
		}
	}
	*lenOut = len;
	return raw;
}

// Um bloco PATH numa camada vetorial recem-alocada.
static bool getPathBlock(const u8 *p, const u8 *end, Layer *L)
{
	if (end - p < 2) return false;
	u16 np = g_u16(p); p += 2;
	if (np > PATHS_MAX) return false;
	for (int k = 0; k < np; k++) {
		if (end - p < 9) return false;
		const u8 *head = p;
		bool var = p[8];
		p += 9;
		if (!getPath(head, &p, end, &L->path[k])) return false;
		L->paths = L->pathsHi = k + 1;
		if (var && !getWidths(&p, end, &L->path[k])) return false;
	}
	return true;
}

// Um bloco BRSH em `table` (DOC_BRUSHES lugares).
static bool getBrushes(const u8 *p, const u8 *end, Brush *table, int *n)
{
	if (end - p < 1 || *p > DOC_BRUSHES) return false;
	int count = *p++;
	for (int i = 0; i < count; i++) {
		if (end - p < 2) return false;
		size_t len = g_u16(p); p += 2;
		if (len > (size_t)(end - p)) return false;
		brushParse((const char *)p, len, &table[i]);
		p += len;
	}
	*n = count;
	return true;
}

static bool parseV2(const u8 *p, const u8 *end, const ProjHdr *h, Layer *nl, int *act,
                    Brush *table, int *brushes, Guides *gd)
{
	size_t pix = (size_t)h->w * h->h * 4;
	int  n = 0;
	bool first = true, filled = true;     // a camada aberta ja tem conteudo?

	while (p < end) {
		if (end - p < 8) return false;
		const u8 *tag = p;
		u32 len = g_u32(p + 4);
		p += 8;
		if (len > (size_t)(end - p)) return false;
		const u8 *d = p;
		p += len;

		if (first) {
			if (memcmp(tag, "DOC ", 4) || len < 6 || g_u16(d) != h->w ||
			    g_u16(d + 2) != h->h || d[4] != h->n || d[5] >= h->n) return false;
			*act = d[5];
			first = false;
		} else if (!memcmp(tag, "LAYR", 4)) {
			if (!filled || n >= h->n || len < 5 || d[4] > LAYER_NAME || len < 5u + d[4]) return false;
			if (d[0] != LK_RASTER && d[0] != LK_VECTOR) return false;
			if (!layerAlloc(&nl[n], h->w, h->h, d[0])) return false;
			layerSetFlags(&nl[n], d[1]);
			nl[n].opacity = d[2];
			nl[n].blend   = d[3] < BL_N ? d[3] : BL_NORMAL;
			memcpy(nl[n].name, d + 5, d[4]);
			filled = false;
			n++;
		} else if (!memcmp(tag, "GUID", 4)) {
			getGuides(d, len, gd);
		} else if (!memcmp(tag, "PFIL", 4)) {
			if (!n || !filled || nl[n - 1].kind != LK_VECTOR || len < 2 ||
			    g_u16(d) != nl[n - 1].paths || len < 2u + 3u * nl[n - 1].paths) return false;
			for (int k = 0; k < nl[n - 1].paths; k++) {
				nl[n - 1].path[k].style  = d[2 + 3 * k] & (PS_NONZERO | PS_JOINED | PS_NOLINE);
				nl[n - 1].path[k].mirror = g_u16(d + 3 + 3 * k);
			}
		} else if (!memcmp(tag, "BRSH", 4)) {
			if (n || *brushes || !getBrushes(d, d + len, table, brushes)) return false;
		} else if (!memcmp(tag, "PBRS", 4)) {
			if (!n || !filled || nl[n - 1].kind != LK_VECTOR || len < 2 ||
			    g_u16(d) != nl[n - 1].paths || len < 2u + nl[n - 1].paths) return false;
			for (int k = 0; k < nl[n - 1].paths; k++) {
				if (d[2 + k] > *brushes) return false;
				nl[n - 1].path[k].brush = d[2 + k];
			}
		} else if (!memcmp(tag, "REFS", 4)) {
			if (!n || !filled || nl[n - 1].kind != LK_RASTER || !getRefs(d, d + len, nl, n - 1))
				return false;
		} else if (!memcmp(tag, "PIXL", 4)) {
			if (filled || nl[n - 1].kind != LK_RASTER || len != pix) return false;
			memcpy(nl[n - 1].px, d, pix);
			filled = true;
		} else if (!memcmp(tag, "MASK", 4)) {
			if (!n || nl[n - 1].mask || len != pix / 4) return false;
			nl[n - 1].mask = (u8 *)malloc(len);
			if (!nl[n - 1].mask) return false;
			memcpy(nl[n - 1].mask, d, len);
		} else if (!memcmp(tag, "PATH", 4)) {
			if (filled || nl[n - 1].kind != LK_VECTOR || !getPathBlock(d, d + len, &nl[n - 1])) return false;
			filled = true;
		}
		// tag desconhecida: ja pulada
	}
	return !first && filled && n == h->n;
}

static bool parseV1(const u8 *p, const u8 *end, const ProjHdr *h, Layer *nl)
{
	size_t pix = (size_t)h->w * h->h * 4;
	if (h->n > 8) return false;           // os flags eram um byte

	for (int i = 0; i < h->n; i++) {
		if (p >= end) return false;
		u8 kind = *p++;
		if (!layerAlloc(&nl[i], h->w, h->h, kind == LK_VECTOR ? LK_VECTOR : LK_RASTER)) return false;
		if (kind == LK_VECTOR) {
			if (end - p < 2) return false;
			u16 np = g_u16(p); p += 2;
			if (np > PATHS_MAX) return false;
			for (int k = 0; k < np; k++) {
				if (end - p < 8) return false;
				const u8 *head = p;
				p += 8;
				if (!getPath(head, &p, end, &nl[i].path[k])) return false;
				nl[i].paths = nl[i].pathsHi = k + 1;
			}
		} else {
			if ((size_t)(end - p) < pix) return false;
			memcpy(nl[i].px, p, pix);
			p += pix;
		}
	}

	// o que vem depois e opcional: arquivo antigo acaba antes
	u8 locks  = p < end ? *p++ : 0;
	u8 hidden = p < end ? *p++ : 0;
	for (int i = 0; i < h->n; i++) {
		nl[i].locked = locks & (1 << i);
		nl[i].hidden = hidden & (1 << i);
		for (int k = 0; k < nl[i].paths && p < end; k++) {
			if (!*p++) continue;
			if (!getWidths(&p, end, &nl[i].path[k])) { p = end; break; }
		}
	}
	return true;
}

// Le o payload de um projeto e passa a edita-lo. Nada do que esta aberto muda
// antes de o arquivo inteiro passar: arquivo ruim nao destroi o desenho.
static bool docParse(const u8 *raw, size_t len, const ProjHdr *h)
{
	Layer nl[LAYER_MAX];
	memset(nl, 0, sizeof nl);
	int  act = h->active;
	static Brush table[DOC_BRUSHES];
	int  brushes = 0;
	Guides gd;
	guidesReset(&gd, h->w, h->h);
	bool ok = h->ver == 1 ? parseV1(raw, raw + len, h, nl)
	                      : parseV2(raw, raw + len, h, nl, &act, table, &brushes, &gd);
	ok = ok && docInstall(nl, h->w, h->h, h->n, act);
	if (ok) {
		memcpy(docBrush, table, brushes * sizeof(Brush));
		docBrushN = brushes;
		guides = gd;
	}
	if (!ok) {
		for (int i = 0; i < LAYER_MAX; i++) layerFree(&nl[i]);
		return false;
	}
	for (int i = 0; i < doc.n; i++) {
		if (layer[i].kind == LK_VECTOR) bakeLayer(i);
		if (layer[i].kind == LK_REF)    refBake(i, true);
	}
	return true;
}
