// A imagem devkitpro/devkitarm traz a libz do PC, mas nao o cabecalho. Estas
// sao as funcoes dela que o projeto usa.
#pragma once

typedef unsigned char Bytef;
typedef unsigned long uLong;
typedef unsigned long uLongf;

#define Z_OK 0

int   compress2(Bytef *dest, uLongf *destLen, const Bytef *source, uLong sourceLen, int level);
int   uncompress(Bytef *dest, uLongf *destLen, const Bytef *source, uLong sourceLen);
uLong compressBound(uLong sourceLen);
uLong crc32(uLong crc, const Bytef *buf, unsigned int len);
