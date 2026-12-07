// Tela de atalhos: uma aba por parte do app; tocar numa funcao e apertar o
// novo botao. Incluido por main.c depois de home.h, que traz text().
#pragma once

#define CF_TAB_H 26
#define CF_TOP   30       // primeira linha de funcoes
#define CF_STEP  34
#define CF_BAR   204

static int  cfgTab, cfgSel;          // aba e funcao dentro dela
static bool cfgCapture;              // esperando o botao novo
static bool cfgLUsed;                // L apertado ja virou combinacao
static int  cfgReset;                // quadros para confirmar o "padrao"
static char cfgMsg[64];
static bool cfgBad;

static void configShow(void)
{
	configOpen = true;
	cfgTab = cfgSel = cfgReset = 0;
	cfgCapture = false;
	cfgMsg[0] = '\0';
}

static void configAssign(int a, Chord c)
{
	cfgBad = !bindSet(a, c, cfgMsg, sizeof cfgMsg);
	if (!cfgBad && !bindSave()) {
		cfgBad = true;
		snprintf(cfgMsg, sizeof cfgMsg, "N\xC3\xA3o gravou no cart\xC3\xA3o");
	}
}

static void configTab(int t)
{
	cfgTab = (t + GRP_N) % GRP_N;
	cfgSel = 0;
	cfgMsg[0] = '\0';
}

static void configStart(void)
{
	cfgCapture = true;
	cfgLUsed = true;             // um L que ja estava seguro nao vale ao soltar
	cfgReset = 0;
	cfgMsg[0] = '\0';
}

static void configRestore(void)
{
	if (!cfgReset) {             // pede de novo: apaga tudo que foi escolhido
		cfgReset = 180;
		cfgBad = false;
		snprintf(cfgMsg, sizeof cfgMsg, "De novo para restaurar tudo");
		return;
	}
	cfgReset = 0;
	bindDefaults();
	cfgBad = !bindSave();
	snprintf(cfgMsg, sizeof cfgMsg, "%s", cfgBad ? "N\xC3\xA3o gravou no cart\xC3\xA3o" : "Atalhos padr\xC3\xA3o");
}

// Navegacao com botoes fixos: a tela precisa funcionar com qualquer ajuste
static void configInput(u32 kDown, u32 kHeld, u32 kUp)
{
	int a = GRP[cfgTab] + cfgSel, n = GRP[cfgTab + 1] - GRP[cfgTab];
	if (cfgReset && !--cfgReset) cfgMsg[0] = '\0';

	if (cfgCapture) {
		if (kDown & KEY_TOUCH) { cfgCapture = false; return; }
		if (kDown & KEY_L) cfgLUsed = false;
		u32 k = kDown & BINDABLE & ~KEY_L;
		Chord c = { 0, 0 };
		if (k) {
			c.keys = k & -k;                     // um botao so
			c.l = (kHeld & KEY_L) != 0;
			cfgLUsed = true;
		} else if ((kUp & KEY_L) && !cfgLUsed) {
			c.keys = KEY_L;                      // o L sozinho vale ao soltar
		} else {
			return;
		}
		cfgCapture = false;
		configAssign(a, c);
		return;
	}

	if (kDown & (KEY_B | KEY_START)) { configOpen = false; return; }
	if (kDown & KEY_L) configTab(cfgTab - 1);
	if (kDown & KEY_R) configTab(cfgTab + 1);
	if (kDown & KEY_DUP)    cfgSel = (cfgSel + n - 2 >= n) ? cfgSel - 2 : cfgSel;
	if (kDown & KEY_DDOWN)  cfgSel = (cfgSel + 2 < n) ? cfgSel + 2 : cfgSel;
	if (kDown & KEY_DLEFT)  cfgSel = cfgSel > 0 ? cfgSel - 1 : cfgSel;
	if (kDown & KEY_DRIGHT) cfgSel = cfgSel < n - 1 ? cfgSel + 1 : cfgSel;
	if (cfgSel < 0) cfgSel = 0;
	if (kDown & KEY_A) { configStart(); return; }
	if (kDown & KEY_X) { cfgReset = 0; configAssign(GRP[cfgTab] + cfgSel, (Chord){ 0, 0 }); }
	if (kDown & KEY_Y) configRestore();

	if (!(kDown & KEY_TOUCH)) return;
	touchPosition t;
	hidTouchRead(&t);
	if (t.py < CF_TAB_H) {
		configTab(t.px * GRP_N / 320);
	} else if (t.py >= CF_BAR) {
		int b = t.px * 3 / 320;
		if      (b == 0) { cfgReset = 0; configAssign(GRP[cfgTab] + cfgSel, (Chord){ 0, 0 }); }
		else if (b == 1) configRestore();
		else             configOpen = false;
	} else if (t.py >= CF_TOP) {
		int i = (t.py - CF_TOP) / CF_STEP * 2 + (t.px >= 160);
		if (i < GRP[cfgTab + 1] - GRP[cfgTab]) { cfgSel = i; configStart(); }
	}
}

static void cfgText(C2D_TextBuf buf, const char *s, float x, float y, float z, float sc, u32 c)
{
	C2D_Text t;
	C2D_TextParse(&t, buf, s);
	uiText(&t, x, y, z, sc, c);
}

static void configDraw(C2D_TextBuf buf)
{
	C2D_Text t;
	for (int i = 0; i < GRP_N; i++) {
		float w = 320.0f / GRP_N, x = i * w;
		if (i == cfgTab) uiRound(x + 2, 3, w - 4, CF_TAB_H - 5, 6, UI_SURF2, 0.1f);
		float tw = uiTextW(buf, &t, GRP_NAME[i], 0.42f);
		uiText(&t, x + (w - tw) / 2, 7, 0.2f, 0.42f, i == cfgTab ? UI_TEXT : UI_MUTED);
	}

	for (int i = 0; i < GRP[cfgTab + 1] - GRP[cfgTab]; i++) {
		int   a = GRP[cfgTab] + i;
		float x = 3 + (i % 2) * 159, y = CF_TOP + (i / 2) * CF_STEP;
		bool  on = i == cfgSel;
		uiRound(x, y, 155, CF_STEP - 3, 8, on ? UI_SURF2 : UI_SURF, 0.1f);
		cfgText(buf, ACT[a].name, x + 7, y + 9, 0.2f, 0.42f, on ? UI_TEXT : UI_MUTED);
		char label[12];
		bindLabel(a, label, sizeof label);
		const char *s = label[0] ? label : "-";
		float w = uiKey(buf, s, 0, 0, 0, 0, 0, false);
		uiKey(buf, s, x + 150 - w, y + 9, 0.3f, label[0] ? UI_BG : UI_BAD, UI_TEXT, true);
	}

	static const char *btn[3] = { "X  Sem atalho", "Y  Padr\xC3\xA3o", "B  Voltar" };
	C2D_DrawRectSolid(0, CF_BAR, 0.1f, 320, 240 - CF_BAR, UI_SURF);
	for (int i = 0; i < 3; i++) {
		uiRound(i * 320 / 3 + 4, CF_BAR + 5, 320 / 3 - 8, 26, 8, UI_SURF2, 0.2f);
		float w = uiTextW(buf, &t, btn[i], 0.45f);
		uiText(&t, i * 320 / 3 + (320 / 3 - w) / 2, CF_BAR + 11, 0.3f, 0.45f, UI_TEXT);
	}

	if (cfgCapture) {
		C2D_DrawRectSolid(0, 0, 0.5f, 320, 240, UI_SCRIM);
		uiRound(24, 56, 272, 128, 16, UI_SURF, 0.6f);
		text(buf, "Aperte o novo bot\xC3\xA3o", 44, 70, 0.7f, UI_TEXT);
		text(buf, ACT[GRP[cfgTab] + cfgSel].name, 44, 98, 0.7f, UI_ACCENT);
		cfgText(buf, "Segure L junto para L + bot\xC3\xA3o", 44, 130, 0.7f, 0.45f, UI_MUTED);
		cfgText(buf, "Toque na tela para cancelar", 44, 150, 0.7f, 0.45f, UI_MUTED);
	}
}

static void configDrawTop(C2D_TextBuf buf)
{
	text(buf, "Atalhos", 20, 16, 0.3f, UI_TEXT);
	static const char *help[] = {
		"Toque numa fun\xC3\xA7\xC3\xA3o (ou A) e aperte o bot\xC3\xA3o.",
		"L / R trocam de aba; direcional escolhe.",
		"Um bot\xC3\xA3o j\xC3\xA1 usado \xC3\xA9 trocado entre as duas.",
		"",
		"Fixos: Circle Pad (zoom), L + toque (vista),",
		"direcional para empurrar e andar em listas,",
		"A e B nas janelas e confirma\xC3\xA7\xC3\xB5" "es." };
	for (int i = 0; i < 7; i++) cfgText(buf, help[i], 20, 48 + i * 18, 0.3f, 0.48f, UI_MUTED);
	if (cfgMsg[0]) {
		uiRound(16, 186, 368, 26, 8, UI_SURF, 0.2f);
		C2D_DrawRectSolid(26, 195, 0.3f, 8, 8, cfgBad ? UI_BAD : UI_OK);
		cfgText(buf, cfgMsg, 42, 191, 0.3f, 0.5f, UI_TEXT);
	}
}
