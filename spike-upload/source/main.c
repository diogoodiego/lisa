// Spike do risco nº 1: levar pixels de um buffer da CPU para uma textura da
// GPU e mostrar na tela de baixo. Não valida o app, valida o caminho.
//
// O padrão de teste é desenhado para FALHAR DE FORMA VISÍVEL:
//   - borda azul de 8 px   -> sai vermelha se os canais estiverem trocados
//   - quadrado branco só no canto superior esquerdo -> diz a orientação
//   - gradiente animado    -> prova que o upload acontece todo frame
// A textura inteira (512x256) é desenhada, não um sub-rect, para que a
// posição do quadrado branco responda sozinha a questão do FLIP_VERT.

#include <3ds.h>
#include <citro2d.h>
#include <stdio.h>
#include <string.h>

#define CANVAS_W 320
#define CANVAS_H 240
#define TEX_W    512
#define TEX_H    256

// A GPU quer os bytes na ordem A,B,G,R
#define RGBA8(r, g, b, a) \
	(((u32)(r) << 24) | ((u32)(g) << 16) | ((u32)(b) << 8) | (u32)(a))

#define BASE_TRANSFER_FLAGS                                      \
	(GX_TRANSFER_OUT_TILED(1) | GX_TRANSFER_RAW_COPY(0) |        \
	 GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8) |              \
	 GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGBA8) |             \
	 GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO))

static u32 *canvas;
static C3D_Tex tex;

static void fill(int phase)
{
	for (int y = 0; y < CANVAS_H; y++) {
		u32 *row = canvas + y * TEX_W;
		for (int x = 0; x < CANVAS_W; x++) {
			u8 r = (u8)((x * 255) / (CANVAS_W - 1));
			u8 g = (u8)((y * 255) / (CANVAS_H - 1));
			row[x] = RGBA8(r, g, (u8)phase, 255);
		}
	}
	for (int y = 0; y < CANVAS_H; y++) {
		u32 *row = canvas + y * TEX_W;
		int edgeY = (y < 8 || y >= CANVAS_H - 8);
		for (int x = 0; x < CANVAS_W; x++)
			if (edgeY || x < 8 || x >= CANVAS_W - 8)
				row[x] = RGBA8(0, 0, 255, 255);
	}
	for (int y = 8; y < 24; y++)
		for (int x = 8; x < 24; x++)
			canvas[y * TEX_W + x] = RGBA8(255, 255, 255, 255);
}

int main(void)
{
	gfxInitDefault();
	C3D_Init(C3D_DEFAULT_CMDBUF_SIZE);
	C2D_Init(C2D_DEFAULT_MAX_OBJECTS);
	C2D_Prepare();
	consoleInit(GFX_BOTTOM, NULL);

	C3D_RenderTarget *screen = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);

	canvas = (u32 *)linearAlloc(TEX_W * TEX_H * 4);
	if (!canvas) { printf("linearAlloc falhou\n"); goto wait; }
	memset(canvas, 0, TEX_W * TEX_H * 4);

	if (!C3D_TexInit(&tex, TEX_W, TEX_H, GPU_RGBA8)) {
		printf("C3D_TexInit falhou\n");
		goto wait;
	}
	C3D_TexSetFilter(&tex, GPU_NEAREST, GPU_NEAREST);

	Tex3DS_SubTexture subtex = { TEX_W, TEX_H, 0.0f, 1.0f, 1.0f, 0.0f };
	C2D_Image img = { &tex, &subtex };

	int flip = 0, phase = 0;   // 0 = sem espelhar
	TickCounter tcFill, tcXfer, tcFrame;
	double msFill = 0, msXfer = 0, msFrame = 0;

	printf("\x1b[1;1Hspike upload CPU->textura\n");
	printf("A: alterna FLIP_VERT   START: sai\n");

	while (aptMainLoop()) {
		osTickCounterStart(&tcFrame);
		hidScanInput();
		u32 kDown = hidKeysDown();
		if (kDown & KEY_START) break;
		if (kDown & KEY_A) flip = !flip;

		osTickCounterStart(&tcFill);
		fill(phase++);
		osTickCounterUpdate(&tcFill);
		msFill = osTickCounterRead(&tcFill);

		osTickCounterStart(&tcXfer);
		GSPGPU_FlushDataCache(canvas, TEX_W * TEX_H * 4);
		C3D_SyncDisplayTransfer((u32 *)canvas, GX_BUFFER_DIM(TEX_W, TEX_H),
		                        (u32 *)tex.data, GX_BUFFER_DIM(TEX_W, TEX_H),
		                        BASE_TRANSFER_FLAGS | GX_TRANSFER_FLIP_VERT(flip));
		osTickCounterUpdate(&tcXfer);
		msXfer = osTickCounterRead(&tcXfer);

		C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
		C2D_TargetClear(screen, C2D_Color32(40, 40, 40, 255));
		C2D_SceneBegin(screen);
		C2D_DrawImageAt(img, 0.0f, 0.0f, 0.5f, NULL, 1.0f, 1.0f);
		C3D_FrameEnd(0);

		osTickCounterUpdate(&tcFrame);
		msFrame = osTickCounterRead(&tcFrame);

		// us inteiros: evita a dependencia de printf com float
		printf("\x1b[4;1HFLIP_VERT: %d    \n", flip);
		printf("\x1b[6;1Hfill:      %6d us\n", (int)(msFill * 1000));
		printf("\x1b[7;1Htransfer:  %6d us\n", (int)(msXfer * 1000));
		printf("\x1b[8;1Hframe:     %6d us\n", (int)(msFrame * 1000));
	}

wait:
	while (aptMainLoop()) {
		hidScanInput();
		if (hidKeysDown() & KEY_START) break;
		gspWaitForVBlank();
	}
	C3D_TexDelete(&tex);
	if (canvas) linearFree(canvas);
	C2D_Fini();
	C3D_Fini();
	gfxExit();
	return 0;
}
