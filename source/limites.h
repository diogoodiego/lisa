// Orcamento de memoria por modelo. A tabela vale com a memoria cheia; um
// launcher que entrega pouca (o .3dsx em modo applet) encolhe o que der.

#pragma once
#include <3ds.h>
#include <stddef.h>

typedef struct {
	int    layers;            // por documento
	size_t undoBytes;
	int    frames;            // animacao (fase 7)
	int    maxW, maxH;        // canvas (fase 9)
	bool   reduced;           // menos que a tabela do modelo
} Limits;

// `heap` e o heap comum que o app recebeu; w x h, o canvas dos desenhos novos.
static Limits limitsFor(bool isNew, size_t heap, int w, int h)
{
	Limits l = isNew ? (Limits){ 16, 24u << 20, 120, 1024, 768, false }
	                 : (Limits){  8,  8u << 20,  48,  640, 480, false };
	if (heap / 3 < l.undoBytes) {
		l.undoBytes = heap / 3;
		l.reduced = true;
	}
	// 12 MB para o resto; cada camada pode ter pixels em dobro (abrir um
	// desenho monta o novo antes de soltar o velho) e a folga dos caminhos
	size_t each = (size_t)w * h * 4 * 3;
	size_t fit = heap > (12u << 20) ? (heap - (12u << 20)) / each : 0;
	if (fit < 3) fit = 3;
	if (fit < (size_t)l.layers) {
		l.layers = fit;
		l.reduced = true;
	}
	return l;
}
