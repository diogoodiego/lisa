// Gera os pinceis embutidos em romfs/pinceis: um texto por pincel e as imagens
// de ponta (ponta-*.png) e de grao (grao-*.png), em tons de cinza. O sorteio e
// fixo, entao rodar de novo da os mesmos arquivos.
//
//   node scripts/gerar-pinceis.js
const fs = require("fs");
const path = require("path");
const zlib = require("zlib");

const dir = path.join(__dirname, "..", "romfs", "pinceis");
fs.mkdirSync(dir, { recursive: true });

// ---------------------------------------------------------------- pinceis
const pinceis = [
  ["01-lapis-hb", { nome: "Lápis HB", dureza: 70, espacamento: 18, grao: "grao-papel.png", profundidade: 60, fluxo: 80, vel_opacidade: -30 }],
  ["02-lapis-6b", { nome: "Lápis 6B", dureza: 20, espacamento: 14, grao: "grao-papel.png", profundidade: 75, vel_opacidade: -20, vel_tamanho: 20 }],
  ["03-caneta", { nome: "Caneta técnica", dureza: 90, espacamento: 10 }],
  ["04-nanquim", { nome: "Nanquim", dureza: 85, espacamento: 8, vel_tamanho: -65, afinar_inicio: 12, afinar_fim: 18 }],
  ["05-marcador", { nome: "Marcador", forma: "quadrada", dureza: 85, espacamento: 6, fluxo: 60 }],
  ["06-aerografo-macio", { nome: "Aerógrafo macio", dureza: 0, espacamento: 12, fluxo: 7, acumula: 1 }],
  ["07-aerografo-duro", { nome: "Aerógrafo duro", dureza: 65, espacamento: 12, fluxo: 22, acumula: 1 }],
  ["08-carvao", { nome: "Carvão", forma: "ponta", ponta: "ponta-carvao.png", rotacao: "aleatoria", espacamento: 12, grao: "grao-papel.png", profundidade: 70, fluxo: 90 }],
  ["09-giz", { nome: "Giz", forma: "ponta", ponta: "ponta-giz.png", rotacao: "aleatoria", espacamento: 18, grao: "grao-tela.png", profundidade: 38 }],
  ["10-pastel", { nome: "Pastel seco", forma: "ponta", ponta: "ponta-pastel.png", rotacao: "traco", espacamento: 12, grao: "grao-tela.png", profundidade: 45, fluxo: 45, acumula: 1, var_valor: 6 }],
  ["11-chato", { nome: "Pincel chato", forma: "chata", angulo: 40, dureza: 80, espacamento: 6 }],
  ["12-pontilhado", { nome: "Pontilhado", forma: "ponta", ponta: "ponta-pontos.png", rotacao: "aleatoria", espacamento: 45, dispersao: 35 }],
  ["13-aquarela", { nome: "Aquarela", dureza: 75, espacamento: 12, fluxo: 10, acumula: 1, borda_molhada: 100, grao: "grao-papel.png", profundidade: 45, var_matiz: 2, var_valor: 5 }],
  ["14-misturar", { nome: "Misturar", dureza: 40, espacamento: 10, mistura: 60, tinta: 30, fluxo: 70 }],
  ["15-borrar", { nome: "Borrar", dureza: 30, espacamento: 8, mistura: 90, fluxo: 90 }],
];
for (const [file, b] of pinceis)
  fs.writeFileSync(path.join(dir, file + ".txt"),
    Object.entries(b).map(([k, v]) => `${k}=${v}`).join("\n") + "\n");

// ----------------------------------------------------------------- imagens
let seed = 0x2545f491;
const rnd = () => {
  seed ^= seed << 13; seed >>>= 0;
  seed ^= seed >>> 17;
  seed ^= seed << 5; seed >>>= 0;
  return seed / 4294967296;
};

// ruido de valor que se repete a cada `side` px, em celulas de `cell` px
function noise(side, cell) {
  const n = side / cell;
  const g = Array.from({ length: n * n }, rnd);
  const at = (i, j) => g[((j + n) % n) * n + ((i + n) % n)];
  const ease = (t) => t * t * (3 - 2 * t);
  return (x, y) => {
    const i = Math.floor(x / cell), j = Math.floor(y / cell);
    const u = ease(x / cell - i), v = ease(y / cell - j);
    return (at(i, j) * (1 - u) + at(i + 1, j) * u) * (1 - v) +
           (at(i, j + 1) * (1 - u) + at(i + 1, j + 1) * u) * v;
  };
}

const clamp = (v) => Math.max(0, Math.min(1, v));

function crc32(buf) {
  let c = ~0;
  for (const b of buf) {
    c ^= b;
    for (let k = 0; k < 8; k++) c = (c >>> 1) ^ (0xedb88320 & -(c & 1));
  }
  return ~c >>> 0;
}

function chunk(tag, data) {
  const out = Buffer.alloc(12 + data.length);
  out.writeUInt32BE(data.length, 0);
  out.write(tag, 4);
  data.copy(out, 8);
  out.writeUInt32BE(crc32(out.subarray(4, 8 + data.length)), 8 + data.length);
  return out;
}

// PNG de 8 bits em cinza, sem filtro (o leitor dos testes so sabe esse)
function png(file, side, value) {
  const raw = Buffer.alloc(side * (side + 1));
  for (let y = 0; y < side; y++)
    for (let x = 0; x < side; x++)
      raw[y * (side + 1) + 1 + x] = Math.round(clamp(value(x, y)) * 255);
  const head = Buffer.alloc(13);
  head.writeUInt32BE(side, 0);
  head.writeUInt32BE(side, 4);
  head[8] = 8;
  fs.writeFileSync(path.join(dir, file), Buffer.concat([
    Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]),
    chunk("IHDR", head), chunk("IDAT", zlib.deflateSync(raw, { level: 9 })), chunk("IEND", Buffer.alloc(0)),
  ]));
}

const SIDE = 64;
const radius = (x, y) => Math.hypot(x - 31.5, y - 31.5) / 31.5;

{ // carvao: disco roido, cheio de falhas
  const a = noise(SIDE, 4), b = noise(SIDE, 16);
  png("ponta-carvao.png", SIDE, (x, y) =>
    clamp((1.05 - radius(x, y) - 0.35 * b(x, y)) * 4) * clamp((a(x, y) * 0.7 + rnd() * 0.5 - 0.25) * 2.2));
}
{ // giz: quadrado de canto redondo, salpicado
  const a = noise(SIDE, 2);
  png("ponta-giz.png", SIDE, (x, y) => {
    const u = Math.abs(x - 31.5) / 31.5, v = Math.abs(y - 31.5) / 31.5;
    const d = Math.pow(u ** 4 + v ** 4, 0.25);
    return clamp((0.98 - d) * 8) * clamp((a(x, y) + rnd() * 0.4 - 0.35) * 3);
  });
}
{ // pastel: riscos no sentido do traco
  const across = Array.from({ length: SIDE }, rnd);
  const a = noise(SIDE, 8);
  png("ponta-pastel.png", SIDE, (x, y) =>
    clamp((1 - radius(x, y)) * 3) * clamp(across[y] * 1.1 + a(x, y) * 0.8 - 0.55 + rnd() * 0.15));
}
{ // pontilhado: bolinhas soltas
  const dots = [];
  for (let i = 0; dots.length < 16 && i < 400; i++) {
    const p = { x: 6 + rnd() * 52, y: 6 + rnd() * 52, r: 2 + rnd() * 2.5 };
    if (radius(p.x, p.y) < 0.85 && dots.every((q) => Math.hypot(p.x - q.x, p.y - q.y) > p.r + q.r + 2)) dots.push(p);
  }
  png("ponta-pontos.png", SIDE, (x, y) =>
    Math.max(0, ...dots.map((p) => clamp(p.r - Math.hypot(x - p.x, y - p.y) + 0.5))));
}
{ // papel: grao fino
  const a = noise(SIDE, 2), b = noise(SIDE, 8);
  png("grao-papel.png", SIDE, (x, y) => (a(x, y) * 0.7 + b(x, y) * 0.3 - 0.5) * 1.8 + 0.6);
}
{ // tela: a trama do tecido
  const a = noise(SIDE, 4);
  png("grao-tela.png", SIDE, (x, y) => {
    const weave = Math.sin((x * Math.PI) / 4) * Math.sin((y * Math.PI) / 4);
    return 0.6 + weave * 0.35 + (a(x, y) - 0.5) * 0.4 + (rnd() - 0.5) * 0.15;
  });
}
console.log("gerado em", dir);
