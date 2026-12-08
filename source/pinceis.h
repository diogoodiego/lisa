// A biblioteca: os pinceis embutidos (romfs), os do usuario (cartao) e as
// imagens de ponta e de grao que eles usam. Um arquivo de texto por pincel.
// Sem GPU, para ser testada no PC.

#pragma once
#include <dirent.h>
#include <sys/stat.h>

#include "pincel.h"

#define LIB_MAX  27          // as amostras cabem num atlas de 3 x 9
#define LIB_FILE 40
#define TEX_MAX  24
#define TEX_SIDE 128

typedef struct {
	Brush b;
	char  file[LIB_FILE];    // vazio no simples, que e do programa
	bool  user;
} LibBrush;

static LibBrush lib[LIB_MAX];
static int      libN;
static char     libRom[64], libUser[64];

// Imagem em tons de cinza (malloc) ou NULL; quem inclui define (libpng no
// console, um leitor minimo nos testes).
static u8 *grayLoad(const char *path, int *w, int *h);

// ----------------------------------------------------------------- imagens

typedef struct {
	char name[TEX_NAME];
	u8  *px;                 // NULL: nao existe (para nao procurar de novo)
	int  w, h;
} BrushTex;

static BrushTex texCache[TEX_MAX];
static int      texN;

// A imagem `name`: primeiro a do usuario, depois a embutida. NULL se nao ha.
static const BrushTex *brushTex(const char *name)
{
	if (!name[0]) return NULL;
	for (int i = 0; i < texN; i++)
		if (!strcmp(texCache[i].name, name)) return texCache[i].px ? &texCache[i] : NULL;
	if (texN >= TEX_MAX || strchr(name, '/')) return NULL;

	BrushTex *t = &texCache[texN++];
	snprintf(t->name, sizeof t->name, "%s", name);
	for (int k = 0; k < 2 && !t->px; k++) {
		const char *dir = k ? libRom : libUser;
		if (!dir[0]) continue;
		char path[96];
		snprintf(path, sizeof path, "%s/%s", dir, name);
		t->px = grayLoad(path, &t->w, &t->h);
	}
	return t->px ? t : NULL;
}

static void texFree(void)
{
	for (int i = 0; i < texN; i++) free(texCache[i].px);
	memset(texCache, 0, sizeof texCache);
	texN = 0;
}

// ----------------------------------------------------------------- pinceis

static int libCmp(const void *a, const void *b)
{
	return strcmp(((const LibBrush *)a)->file, ((const LibBrush *)b)->file);
}

static void libScan(const char *dir, bool user)
{
	DIR *d = opendir(dir);
	if (!d) return;
	int first = libN;
	struct dirent *e;
	while (libN < LIB_MAX && (e = readdir(d))) {
		size_t l = strlen(e->d_name);
		if (l < 5 || l >= LIB_FILE || strcmp(e->d_name + l - 4, ".txt")) continue;
		char path[112], text[BRUSH_TEXT];
		snprintf(path, sizeof path, "%s/%.*s", dir, (int)l, e->d_name);
		FILE *f = fopen(path, "rb");
		if (!f) continue;
		size_t n = fread(text, 1, sizeof text, f);
		fclose(f);
		LibBrush *L = &lib[libN];
		brushParse(text, n, &L->b);
		memcpy(L->file, e->d_name, l + 1);
		L->user = user;
		libN++;
	}
	closedir(d);
	qsort(lib + first, libN - first, sizeof lib[0], libCmp);   // a ordem dos nomes
}

// O simples, os embutidos e os do usuario, nessa ordem.
static void libLoad(const char *rom, const char *user)
{
	snprintf(libRom, sizeof libRom, "%s", rom);
	snprintf(libUser, sizeof libUser, "%s", user);
	memset(lib, 0, sizeof lib);
	lib[0].b = BRUSH_PLAIN;
	libN = 1;
	libScan(libRom, false);
	libScan(libUser, true);
}

static bool libWrite(const char *file, const Brush *b)
{
	char path[112], text[BRUSH_TEXT];
	size_t n = brushFormat(b, text, sizeof text);
	mkdir(libUser, 0777);
	snprintf(path, sizeof path, "%s/%s", libUser, file);
	FILE *f = fopen(path, "wb");
	if (!f) return false;
	bool ok = fwrite(text, 1, n, f) == n;
	return fclose(f) == 0 && ok;
}

// Grava por cima de um pincel do usuario.
static bool libOverwrite(int i, const Brush *b)
{
	if (i < 0 || i >= libN || !lib[i].user || !libWrite(lib[i].file, b)) return false;
	lib[i].b = *b;
	return true;
}

// Grava como pincel novo e devolve o indice, ou -1.
static int libAdd(const Brush *b)
{
	if (libN >= LIB_MAX || !libUser[0]) return -1;
	char file[LIB_FILE];
	for (int n = 1; n < 1000; n++) {
		snprintf(file, sizeof file, "pincel%03d.txt", n);
		bool used = false;
		for (int i = 0; i < libN; i++) used = used || (lib[i].user && !strcmp(lib[i].file, file));
		if (used) continue;
		if (!libWrite(file, b)) return -1;
		lib[libN].b = *b;
		memcpy(lib[libN].file, file, sizeof file);
		lib[libN].user = true;
		return libN++;
	}
	return -1;
}

static bool libDelete(int i)
{
	if (i < 0 || i >= libN || !lib[i].user) return false;
	char path[112];
	snprintf(path, sizeof path, "%s/%s", libUser, lib[i].file);
	if (remove(path)) return false;
	memmove(&lib[i], &lib[i + 1], (size_t)(--libN - i) * sizeof lib[0]);
	return true;
}

// Os nomes das imagens que comecam por `prefix`, das duas pastas, em ordem.
static int texList(const char *prefix, char (*out)[TEX_NAME], int max)
{
	int n = 0;
	size_t pl = strlen(prefix);
	for (int k = 0; k < 2; k++) {
		DIR *d = opendir(k ? libUser : libRom);
		if (!d) continue;
		struct dirent *e;
		while (n < max && (e = readdir(d))) {
			size_t l = strlen(e->d_name);
			if (l < 5 || l >= TEX_NAME || strncmp(e->d_name, prefix, pl) || strcmp(e->d_name + l - 4, ".png"))
				continue;
			bool seen = false;
			for (int i = 0; i < n; i++) seen = seen || !strcmp(out[i], e->d_name);
			if (seen) continue;
			memset(out[n], 0, TEX_NAME);          // o Brush compara por bytes
			memcpy(out[n++], e->d_name, l);
		}
		closedir(d);
	}
	qsort(out, n, TEX_NAME, (int (*)(const void *, const void *))strcmp);
	return n;
}
