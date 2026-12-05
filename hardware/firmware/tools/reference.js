#!/usr/bin/env node
/* reference.js — the same measurement as host/voicetest.cpp, made on the
 * site's own javascript: every species rendered once with a fixed env and a
 * per-species seed. prints: id-hash length peak rms zero-crossing-rate name */
"use strict";
const fs = require("fs"), path = require("path"), vm = require("vm");
const html = fs.readFileSync(path.resolve(__dirname, "../../../index.html"), "utf8");
const script = html.slice(html.indexOf("<script>") + 8, html.lastIndexOf("</script>"));
const pure = script.slice(0, script.search(/\/\* =+ dub =+ \*\//));
const M = Object.create(Math);
const ctx = vm.createContext({ console, Math: M, Date, URLSearchParams, Float32Array, Uint8Array, Uint16Array, JSON, parseInt, parseFloat, String, Number, Array, Object, Map, Set });
vm.runInContext(`"use strict"; const location = { search: "?day=2026-06-21" };
const weather = { wind: 0.35, rain: 0, drip: 0, snow: 0, fog: 0, thunder: false };
const RIDE = { on: false }; const announce = () => {};
` + pure + `
;globalThis.__run = (id, E) => { SR = 48000; envNow = () => E;
  site = { lat: 44, lon: -72.5, biome: "efor", base: "efor", realm: "nearctic", key: "44.0,-72.5", coastDeg: 2, kg: null,
           water: { stream: true, lake: true, marsh: true }, world: false };
  return SP[id].gen.call(SP[id], E); };
globalThis.__ids = () => Object.keys(SP);`, ctx);
const hash = s => { let h = 2166136261; for (const c of s) { h ^= c.charCodeAt(0); h = Math.imul(h, 16777619); } return (h >>> 0) || 1; };
const E = { hour: 5.5, el: 2, rising: true, tF: 68, doy: 160, rdoy: 160, dawn: 0.9, dusk: 0, day: 0.2, night: 0, twilight: 0.9, cyc: 0, gust: 0.3 };
const want = process.argv[2] ? new Set(fs.readFileSync(process.argv[2], "utf8").split("\n").map(l => l.split(" ")[0])) : null;
for (const id of ctx.__ids()) {
  const h = hash(id), hx = h.toString(16).padStart(8, "0");
  if (want && !want.has(hx)) continue;
  let a = h | 0;
  M.random = () => { a |= 0; a = (a + 0x6D2B79F5) | 0; let t = Math.imul(a ^ (a >>> 15), 1 | a);
    t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t; return ((t ^ (t >>> 14)) >>> 0) / 4294967296; };
  let x; try { x = ctx.__run(id, E); } catch (err) { console.log(hx, 0, 0, 0, 0, id, "ERR", err.message); continue; }
  let pk = 0, ss = 0, zc = 0;
  for (let k = 0; k < x.length; k++) { const v = x[k]; if (Math.abs(v) > pk) pk = Math.abs(v); ss += v * v; if (k && (v >= 0) !== (x[k - 1] >= 0)) zc++; }
  console.log(hx, x.length, pk.toFixed(5), (x.length ? Math.sqrt(ss / x.length) : 0).toFixed(5), (x.length ? zc * 48000 / (2 * x.length) : 0).toFixed(1), id);
}
