// Tela inicial (arquivos) e time-lapse. Incluido por main.c depois das
// camadas e da serializacao, que ele usa.
#pragma once
#include <dirent.h>
#include <ctype.h>

#define DIR_      "sdmc:/3dsilu"
#define FILES_MAX 64
#define NAME_LEN  24
#define ROWS      5
#define TL_MAX    3000
#define TL_RAW    (CANVAS_W * CANVAS_H * 2)

static char files[FILES_MAX][NAME_LEN + 1];
static int  nFiles, fileSel, fileTop;
static char curName[NAME_LEN + 1];
static bool previewOk, askDelete;

static void filePath(char *out, size_t n, const char *name, const char *ext)
{
	snprintf(out, n, DIR_ "/%s.%s", name, ext);
}

static bool fileExists(const char *path)
{
	FILE *f = fopen(path, "rb");
	if (f) fclose(f);
	return f != NULL;
}

static int cmpName(const void *a, const void *b) { return strcasecmp(a, b); }

static void filesScan(void)
{
	nFiles = 0;
	mkdir(DIR_, 0777);
	DIR *d = opendir(DIR_);
	if (!d) return;
	struct dirent *e;
	while (nFiles < FILES_MAX && (e = readdir(d))) {
		size_t l = strlen(e->d_name);
		if (l < 5 || l - 4 > NAME_LEN || strcasecmp(e->d_name + l - 4, ".ilu")) continue;
		memcpy(files[nFiles], e->d_name, l - 4);
		files[nFiles++][l - 4] = 0;
	}
	closedir(d);
	qsort(files, nFiles, sizeof files[0], cmpName);
}

// Zera o editor: camadas, historico, modos e vista.
static void docReset(void)
{
	for (int i = 0; i < undoCount; i++) undoRelease(i);
	undoCount = undoPos = 0;
	for (int i = 0; i < NLAYERS; i++) {
		pathsClear(i);
		layer[i].kind = (i == NLAYERS - 1) ? LK_VECTOR : LK_RASTER;
		for (int y = 0; y < CANVAS_H; y++) memset(layer[i].px + y * TEX_W, 0, CANVAS_W * 4);
	}
	setActive(0);
	selMode = nodeMode = xform = drag = picker = eraser = dropper = stroking = false;
	selPath = nodeIdx = rz = pickSel = -1;
	tool = SH_BRUSH;
	grabbed = hover = 0;
	vz = 1; vx = vy = 0;
	projDirty = tlPending = false;
	curName[0] = 0;
}

static bool docLoad(const char *name)
{
	char path[96];
	size_t len;
	int a = 0;
	docReset();
	filePath(path, sizeof path, name, "ilu");
	u8 *raw = projRead(path, &len, CANVAS_W, CANVAS_H, NLAYERS, &a);
	bool ok = raw && layersDeserialize(raw, len);
	free(raw);
	if (ok) { setActive(a); snprintf(curName, sizeof curName, "%s", name); }
	return ok;
}

static bool projDoSave(void)
{
	if (!curName[0]) return false;
	size_t len;
	u8 *raw = layersSerialize(&len);
	if (!raw) return false;
	char path[96];
	filePath(path, sizeof path, curName, "ilu");
	bool ok = projWrite(path, raw, len, CANVAS_W, CANVAS_H, NLAYERS, active);
	free(raw);
	if (ok) projDirty = false;
	return ok;
}

static void filesSelect(int i)
{
	if (nFiles == 0) { fileSel = fileTop = 0; docReset(); previewOk = false; return; }
	fileSel = i < 0 ? 0 : i >= nFiles ? nFiles - 1 : i;
	if (fileSel < fileTop) fileTop = fileSel;
	if (fileSel >= fileTop + ROWS) fileTop = fileSel - ROWS + 1;
	previewOk = docLoad(files[fileSel]);
}

static void filesRefresh(const char *focus)
{
	char want[NAME_LEN + 1] = "";
	if (focus) snprintf(want, sizeof want, "%s", focus);   // focus pode ser curName
	filesScan();
	int at = fileSel;
	for (int i = 0; i < nFiles; i++)
		if (!strcmp(files[i], want)) at = i;
	filesSelect(at);
}

static bool freeProjName(char *out, size_t n)
{
	for (int i = 1; i < 1000; i++) {
		char path[96];
		snprintf(out, n, "desenho%03d", i);
		filePath(path, sizeof path, out, "ilu");
		if (!fileExists(path)) return true;
	}
	return false;
}

static bool docNew(void)
{
	char name[NAME_LEN + 1], tl[96];
	if (nFiles >= FILES_MAX || !freeProjName(name, sizeof name)) return false;
	docReset();
	snprintf(curName, sizeof curName, "%s", name);
	filePath(tl, sizeof tl, name, "tl");
	remove(tl);                       // sobra de um desenho apagado
	return projDoSave();
}

static bool copyFile(const char *from, const char *to)
{
	FILE *a = fopen(from, "rb");
	if (!a) return false;
	FILE *b = fopen(to, "wb");
	if (!b) { fclose(a); return false; }
	static u8 buf[4096];
	size_t n;
	bool ok = true;
	while (ok && (n = fread(buf, 1, sizeof buf, a)) > 0) ok = fwrite(buf, 1, n, b) == n;
	ok = ok && !ferror(a);
	fclose(a);
	ok = (fclose(b) == 0) && ok;
	if (!ok) remove(to);
	return ok;
}

static bool fileDuplicate(void)
{
	char name[NAME_LEN + 1], a[96], b[96];
	if (!nFiles || nFiles >= FILES_MAX || !freeProjName(name, sizeof name)) return false;
	filePath(a, sizeof a, files[fileSel], "ilu"); filePath(b, sizeof b, name, "ilu");
	if (!copyFile(a, b)) return false;
	filePath(a, sizeof a, files[fileSel], "tl"); filePath(b, sizeof b, name, "tl");
	copyFile(a, b);                   // sem time-lapse nao e erro
	filesRefresh(name);
	return true;
}

static bool nameOk(const char *s)
{
	size_t l = strlen(s);
	if (!l || l > NAME_LEN || s[0] == ' ' || s[l - 1] == ' ') return false;
	for (size_t i = 0; i < l; i++)
		if (!isalnum((unsigned char)s[i]) && !strchr(" _-", s[i])) return false;
	return true;
}

// false so quando falhou; cancelar nao e falha.
static bool fileRename(void)
{
	if (!nFiles) return false;
	static SwkbdState kb;
	char name[NAME_LEN + 1] = "", a[96], b[96];
	swkbdInit(&kb, SWKBD_TYPE_WESTERN, 2, NAME_LEN);
	swkbdSetInitialText(&kb, files[fileSel]);
	swkbdSetHintText(&kb, "letras, numeros, espaco, - e _");
	if (swkbdInputText(&kb, name, sizeof name) != SWKBD_BUTTON_CONFIRM) return true;
	if (!strcmp(name, files[fileSel])) return true;
	if (!nameOk(name)) return false;
	filePath(b, sizeof b, name, "ilu");
	if (fileExists(b)) return false;  // nunca passa por cima
	filePath(a, sizeof a, files[fileSel], "ilu");
	if (rename(a, b)) return false;
	filePath(a, sizeof a, files[fileSel], "tl"); filePath(b, sizeof b, name, "tl");
	rename(a, b);
	filesRefresh(name);
	return true;
}

static void fileDelete(void)
{
	char p[96];
	if (!nFiles) return;
	filePath(p, sizeof p, files[fileSel], "ilu"); remove(p);
	filePath(p, sizeof p, files[fileSel], "tl");  remove(p);
	filesRefresh(NULL);
}

// ------------------------------------------------------------ time-lapse
//
// Um quadro por acao, anexado a <nome>.tl: u32 tamanho + RGB565 em zlib.

static int  tlCount;
static char tlOf[NAME_LEN + 1];

static FILE *tlOpen(const char *name, const char *mode)
{
	char p[96];
	filePath(p, sizeof p, name, "tl");
	return fopen(p, mode);
}

static u8 tlZ[TL_RAW + 1024], tlRaw[TL_RAW];

// Le o proximo quadro para tlRaw. false no fim ou se estragado.
static bool tlRead(FILE *f)
{
	u8 h[4];
	if (fread(h, 1, 4, f) != 4) return false;
	u32 n = g_u32(h);
	if (!n || n > sizeof tlZ || fread(tlZ, 1, n, f) != n) return false;
	uLongf got = TL_RAW;
	return uncompress(tlRaw, &got, tlZ, n) == Z_OK && got == TL_RAW;
}

static void tlCapture(void)
{
	if (!curName[0]) return;
	if (strcmp(tlOf, curName)) {      // conta uma vez por desenho
		tlCount = 0;
		FILE *f = tlOpen(curName, "rb");
		u8 h[4];
		while (f && fread(h, 1, 4, f) == 4 && !fseek(f, g_u32(h), SEEK_CUR)) tlCount++;
		if (f) fclose(f);
		snprintf(tlOf, sizeof tlOf, "%s", curName);
	}
	if (tlCount >= TL_MAX) return;

	u8 *flat = (u8 *)malloc((size_t)CANVAS_W * CANVAS_H * 4);
	if (!flat) return;
	flatten(flat);
	for (int i = 0; i < CANVAS_W * CANVAS_H; i++) {
		const u8 *s = flat + i * 4;
		u16 c = ((s[0] >> 3) << 11) | ((s[1] >> 2) << 5) | (s[2] >> 3);
		tlRaw[i * 2] = c; tlRaw[i * 2 + 1] = c >> 8;
	}
	free(flat);
	uLongf n = sizeof tlZ;
	if (compress2(tlZ, &n, tlRaw, TL_RAW, 1) != Z_OK) return;
	FILE *f = tlOpen(curName, "ab");
	if (!f) return;
	u8 h[4];
	p_u32(h, n);
	if (fwrite(h, 1, 4, f) == 4 && fwrite(tlZ, 1, n, f) == n) tlCount++;
	fclose(f);
}

static u32      *playPx;
static C3D_Tex   playTex;
static C2D_Image playImg;
static FILE     *playFile;
static bool      playPaused;
static int       playTick;

static bool playStep(void)
{
	if (!playFile || !tlRead(playFile)) return false;
	for (int y = 0; y < CANVAS_H; y++)
		for (int x = 0; x < CANVAS_W; x++) {
			int i = (y * CANVAS_W + x) * 2;
			u16 c = tlRaw[i] | (tlRaw[i + 1] << 8);
			u32 r = c >> 11, g = (c >> 5) & 63, b = c & 31;
			playPx[y * TEX_W + x] = RGBA8((r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2), 255);
		}
	GSPGPU_FlushDataCache(playPx, TEX_W * TEX_H * 4);
	C3D_SyncDisplayTransfer(playPx, GX_BUFFER_DIM(TEX_W, TEX_H),
	                        (u32 *)playTex.data, GX_BUFFER_DIM(TEX_W, TEX_H), TRANSFER_FLAGS);
	return true;
}

static void playStop(void)
{
	if (playFile) fclose(playFile);
	playFile = NULL;
}

static bool playStart(void)
{
	if (!nFiles) return false;
	if (!playPx) {
		playPx = (u32 *)linearAlloc(TEX_W * TEX_H * 4);
		if (!playPx || !C3D_TexInit(&playTex, TEX_W, TEX_H, GPU_RGBA8)) return false;
		memset(playPx, 0, TEX_W * TEX_H * 4);
		playImg.tex = &playTex;
		playImg.subtex = &sub;
	}
	playFile = tlOpen(files[fileSel], "rb");
	playPaused = false;
	playTick = 0;
	if (!playStep()) { playStop(); return false; }
	return true;
}

// ---------------------------------------------------------- tela inicial

enum { HA_NEW, HA_OPEN, HA_COPY, HA_RENAME, HA_DELETE, HA_PLAY, HA_N };

// false quando o app deve fechar. *open vira true ao entrar no editor.
static bool homeInput(u32 kDown, bool *open)
{
	if (playFile) {
		if (kDown & (KEY_B | KEY_START | KEY_TOUCH)) playStop();
		if (kDown & KEY_A) playPaused = !playPaused;
		if (playFile && !playPaused && ++playTick >= 6) {   // 10 quadros por segundo
			playTick = 0;
			if (!playStep()) playPaused = true;             // fica no ultimo
		}
		return true;
	}
	touchPosition t = { 0, 0 };
	if (kDown & KEY_TOUCH) hidTouchRead(&t);
	if (askDelete) {
		bool yes = (kDown & KEY_A) ||
		           ((kDown & KEY_TOUCH) && t.py >= 130 && t.py < 170 && t.px >= 60 && t.px < 150);
		bool no  = !yes && (kDown & (KEY_B | KEY_TOUCH));
		if (yes) fileDelete();
		if (yes || no) askDelete = false;
		return true;
	}
	if (kDown & KEY_START) return false;
	if (kDown & KEY_DUP)   filesSelect(fileSel - 1);
	if (kDown & KEY_DDOWN) filesSelect(fileSel + 1);

	int act = -1;
	if (kDown & KEY_TOUCH) {
		if (t.py >= 200) act = t.px * HA_N / 320;
		else {
			int row = fileTop + t.py / 40;
			if (row < nFiles) {
				if (row == fileSel) act = HA_OPEN;
				else filesSelect(row);
			}
		}
	}
	if (kDown & KEY_A)      act = nFiles ? HA_OPEN : HA_NEW;
	if (kDown & KEY_Y)      act = HA_NEW;
	if (kDown & KEY_L)      act = HA_COPY;
	if (kDown & KEY_SELECT) act = HA_RENAME;
	if (kDown & KEY_X)      act = HA_DELETE;
	if (kDown & KEY_R)      act = HA_PLAY;

	bool ok = true;
	switch (act) {
	case HA_NEW:    ok = docNew(); *open = ok; break;
	case HA_OPEN:   ok = previewOk; *open = ok; break;
	case HA_COPY:   ok = fileDuplicate(); break;
	case HA_RENAME: ok = fileRename(); break;
	case HA_DELETE: askDelete = nFiles > 0; break;
	case HA_PLAY:   ok = playStart(); break;
	default: return true;
	}
	if (!ok) { flashOk = false; flashFrames = 90; }
	return true;
}

static void text(C2D_TextBuf buf, const char *s, float x, float y, float z, u32 c)
{
	C2D_Text t;
	C2D_TextParse(&t, buf, s);
	C2D_DrawText(&t, C2D_WithColor, x, y, z, 0.55f, 0.55f, c);
}

static void homeDrawTop(C2D_TextBuf buf)
{
	C2D_DrawRectSolid(56, 0, 0.1f, 288, 216, UI_WHITE);
	if (playFile) {
		C2D_DrawImageAt(playImg, 56, 0, 0.2f, NULL, 0.9f, 0.9f);
		const Hint h[] = { { "A", playPaused ? IC_PLAY : IC_PAUSE }, { "B", IC_BACK } };
		uiLegend(buf, h, 2, 216);
		return;
	}
	if (previewOk)
		for (int i = 0; i < NLAYERS; i++)
			C2D_DrawImageAt(layer[i].img, 56, 0, 0.2f + i * 0.05f, NULL, 0.9f, 0.9f);
	else
		text(buf, nFiles ? "Arquivo ilegivel" : "Nenhum desenho ainda", 130, 98, 0.3f, UI_INK);
	static const Hint h[] = { { "A", IC_OPEN }, { "Y", IC_PLUS }, { "L", IC_COPY }, { "SEL", IC_PENCIL },
	                          { "X", IC_TRASH }, { "R", IC_PLAY }, { "ST", IC_POWER } };
	uiLegend(buf, h, 7, 216);
}

static void homeDrawBottom(C2D_TextBuf buf)
{
	for (int r = 0; r < ROWS && fileTop + r < nFiles; r++) {
		int  i  = fileTop + r;
		bool on = i == fileSel;
		C2D_DrawRectSolid(0, r * 40, 0.1f, 320, 39, on ? UI_ACCENT : UI_WHITE);
		text(buf, files[i], 14, r * 40 + 11, 0.2f, on ? UI_WHITE : UI_INK);
		if (on) uiIcon(IC_OPEN, 292, r * 40 + 13, UI_WHITE, 0.3f);
	}
	if (!nFiles) uiIcon(IC_PLUS, 153, 90, UI_INK, 0.2f);
	static const u8 icon[HA_N] = { IC_PLUS, IC_OPEN, IC_COPY, IC_PENCIL, IC_TRASH, IC_PLAY };
	C2D_DrawRectSolid(0, 200, 0.4f, 320, 40, UI_INK);
	for (int i = 0; i < HA_N; i++)
		uiIcon(icon[i], i * (320 / HA_N) + 20, 213, UI_PAPER, 0.5f);
	if (askDelete) {
		C2D_DrawRectSolid(30, 60, 0.7f, 260, 125, UI_INK);
		text(buf, "Apagar este desenho?", 60, 72, 0.75f, UI_PAPER);
		text(buf, files[fileSel], 60, 98, 0.75f, UI_WHITE);
		C2D_DrawRectSolid(60, 130, 0.75f, 90, 40, UI_BAD);
		uiIcon(IC_TRASH, 98, 143, UI_WHITE, 0.8f);
		C2D_DrawRectSolid(170, 130, 0.75f, 90, 40, UI_PAPER);
		uiIcon(IC_BACK, 208, 143, UI_INK, 0.8f);
	}
}
