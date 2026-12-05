/* bands.js — a WAV's long-term spectrum in six bands (dBFS, mono sum), to see that scenes differ.
   node bands.js a.wav b.wav ... */
const fs = require("fs");
const N = 8192, EDGES = [0, 80, 300, 1200, 3000, 7000, 24000];
function fft(re, im) { const n = re.length;
  for (let i = 1, j = 0; i < n; i++) { let b = n >> 1; for (; j & b; b >>= 1) j ^= b; j ^= b; if (i < j) { [re[i], re[j]] = [re[j], re[i]]; [im[i], im[j]] = [im[j], im[i]]; } }
  for (let len = 2; len <= n; len <<= 1) { const a = -2 * Math.PI / len;
    for (let i = 0; i < n; i += len) for (let k = 0; k < len / 2; k++) { const c = Math.cos(a * k), s = Math.sin(a * k), p = i + k, q = p + len / 2;
      const tr = re[q] * c - im[q] * s, ti = re[q] * s + im[q] * c; re[q] = re[p] - tr; im[q] = im[p] - ti; re[p] += tr; im[p] += ti; } } }
console.log("file".padEnd(34) + EDGES.slice(1).map((e, i) => (`${EDGES[i]}-${e}`).padStart(11)).join(""));
for (const f of process.argv.slice(2)) {
  const b = fs.readFileSync(f), sr = b.readUInt32LE(24), d = new Int16Array(b.buffer, b.byteOffset + 44, (b.length - 44) >> 1);
  const frames = d.length >> 1, e = new Float64Array(EDGES.length - 1); let cnt = 0;
  for (let at = 0; at + N <= frames; at += N / 2, cnt++) { const re = new Float64Array(N), im = new Float64Array(N);
    for (let i = 0; i < N; i++) re[i] = (d[2 * (at + i)] + d[2 * (at + i) + 1]) / 65536 * (0.5 - 0.5 * Math.cos(2 * Math.PI * i / N));
    fft(re, im);
    for (let k = 1; k < N / 2; k++) { const hz = k * sr / N; let bi = 0; while (hz >= EDGES[bi + 1]) bi++; e[bi] += (re[k] * re[k] + im[k] * im[k]) * 8 / (N * N) * 2 / 1.5; } }
  console.log(f.split("/").pop().padEnd(34) + [...e].map(x => (10 * Math.log10(x / cnt + 1e-15)).toFixed(1).padStart(11)).join(""));
}
