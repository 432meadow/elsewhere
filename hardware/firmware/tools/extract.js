#!/usr/bin/env node
/* extract.js — reads ../../../index.html and regenerates everything the firmware
 * takes from the site:
 *
 *   core/gen/voices.inc   every reachable species' gen()/act(), translated to C++
 *   core/gen/tables.inc   species table, casts, per-biome tables, dub states, geothermal
 *   core/gen/grid.inc     the world as a raster of site records (--grid; slow, cached)
 *   core/gen/report.txt   what was carried, what was left behind and why
 *
 * nothing is copied by hand: the site's own script is evaluated here (the same
 * slice of the page the site hands to its synth workers) and asked for its data;
 * the voices' code is parsed and translated by transpile.js.
 *
 *   node extract.js [--grid] [--deg 0.5] [--all]
 */
"use strict";
const fs = require("fs"), path = require("path"), vm = require("vm");
const acorn = require("acorn");
const { Transpiler, Unsupported, cname } = require("./transpile.js");

const ROOT = path.resolve(__dirname, "../../..");
const OUT = path.resolve(__dirname, "../core/gen");
const argv = process.argv.slice(2);
const WANT_GRID = argv.includes("--grid"), ALL = argv.includes("--all");
const DEG = argv.includes("--deg") ? parseFloat(argv[argv.indexOf("--deg") + 1]) : 0.5;
fs.mkdirSync(OUT, { recursive: true });

/* ------------------------------------------------------------ load ---- */
const html = fs.readFileSync(path.join(ROOT, "index.html"), "utf8");
const s0 = html.indexOf("<script>") + 8, s1 = html.lastIndexOf("</script>");
const script = html.slice(s0, s1);
const dubAt = script.search(/\/\* =+ dub =+ \*\//);
if (dubAt < 0) throw new Error("the dub marker is gone: the page's layout has changed");
let pure = script.slice(0, dubAt);
/* keep each A({...})'s options so the activity curves come out as data */
const A_SRC = "const A = o => e => {";
if (!pure.includes(A_SRC)) throw new Error("A() has changed shape");
pure = pure.replace(A_SRC, "const A = o => { const f = A0(o); f.__o = o; return f; };\nconst A0 = o => e => {");
const stubs = `"use strict";
const location = { search: "?day=2026-06-21" };
const weather = { wind: 0.35, rain: 0, drip: 0, snow: 0, fog: 0, thunder: false };
const RIDE = { on: false }; const announce = () => {};
`;
const ctx = vm.createContext({ console, Math, Date, URLSearchParams, Float32Array, Uint8Array, Uint16Array, JSON, parseInt, parseFloat, String, Number, Array, Object, Map, Set });
vm.runInContext(stubs + pure + "\n;globalThis.__get = n => eval(n);", ctx, { filename: "index.html#script" });
const get = n => ctx.__get(n);
const SP = get("SP");

/* ------------------------------------------------------------- ast ---- */
const ast = acorn.parse(script, { ecmaVersion: 2022, locations: true });
const top = new Map();
const defs = new Map();   /* id -> {gen, act} nodes */
for (const n of ast.body) {
  if (n.type === "FunctionDeclaration") top.set(n.id.name, { kind: "fn", node: n, late: n.start >= dubAt });
  else if (n.start >= dubAt && n.type !== "VariableDeclaration") continue;
  else if (n.type === "VariableDeclaration") for (const d of n.declarations) {
    if (d.id.type !== "Identifier") continue;
    const isFn = d.init && (d.init.type === "ArrowFunctionExpression" || d.init.type === "FunctionExpression");
    top.set(d.id.name, { kind: isFn ? "fn" : "const", node: isFn ? d.init : d, late: n.start >= dubAt });
  }
  else if (n.type === "ExpressionStatement" && n.expression.type === "CallExpression" && n.expression.callee.name === "def") {
    const [idN, o] = n.expression.arguments;
    const rec = {};
    if (o.type === "ObjectExpression") for (const p of o.properties) {
      if (p.type !== "Property") continue;
      if (p.key.name === "gen") rec.gen = p.value;
      if (p.key.name === "act") rec.act = p.value;
    }
    defs.set(idN.value, rec);
  }
}
/* constants that live after the dub marker (the scheduler's own tables) are evaluated one by one */
const lateConst = name => {
  const t = top.get(name); if (!t) throw new Error("missing constant " + name);
  return vm.runInContext("(" + script.slice(t.node.init.start, t.node.init.end) + ")", ctx);
};
/* pure object literals inside a function body, in source order: `{...}[key]` and `const x = {...}` */
function localObjs(fnName) {
  const t = top.get(fnName); if (!t) throw new Error("missing function " + fnName);
  const out = [];
  const pureLit = n => { let ok = true;
    const w = x => { if (!x || typeof x.type !== "string" || !ok) return;
      if (!["ObjectExpression", "Property", "ArrayExpression", "Literal", "UnaryExpression", "Identifier"].includes(x.type)) ok = false;
      if (x.type === "Identifier" && x !== n) { /* keys are identifiers; values must not be */ }
      for (const k in x) { const v = x[k]; if (k === "key") continue; if (Array.isArray(v)) v.forEach(w); else if (v && typeof v.type === "string") w(v); } };
    w(n); return ok; };
  const walk = n => { if (!n || typeof n.type !== "string") return;
    if (n.type === "ObjectExpression" && n.properties.length > 1 && pureLit(n)) {
      try { out.push(vm.runInContext("(" + script.slice(n.start, n.end) + ")", ctx)); } catch {}
      return; }
    for (const k in n) { const v = n[k]; if (Array.isArray(v)) v.forEach(walk); else if (v && typeof v.type === "string") walk(v); } };
  walk(t.node.body);
  return out;
}

/* pre-pass: what kind of value each option key carries */
const objKeys = new Map();
(function scanKeys(n) {
  if (!n || typeof n.type !== "string") return;
  if (n.type === "Property" && !n.computed && n.key.type === "Identifier") {
    const v = n.value; let k = null;
    if (v.type === "Literal") k = typeof v.value === "string" ? "str" : "num";
    else if (v.type === "UnaryExpression" || v.type === "BinaryExpression") k = "num";
    else if (v.type === "ArrayExpression") k = v.elements.length && v.elements[0] && v.elements[0].type === "ArrayExpression" ? "llnum" : "lnum";
    else if (v.type === "ObjectExpression") k = "obj";
    else if (v.type === "ArrowFunctionExpression" || v.type === "FunctionExpression") k = "fn";
    const was = objKeys.get(n.key.name);
    if (k && (!was || (was === "num" && k !== "num" && k !== "fn" && k !== "obj"))) objKeys.set(n.key.name, k);
  }
  for (const k in n) { const v = n[k]; if (Array.isArray(v)) v.forEach(scanKeys); else if (v && typeof v.type === "string") scanKeys(v); }
})(ast);
for (const [k, v] of [...objKeys]) if (v === "fn" || v === "obj") objKeys.delete(k);

/* ------------------------------------------------- which species ---- */
const CASTS = get("CASTS"), WBASE = get("WBASE"), WREALM = get("WREALM"), ANTARCTIC = get("ANTARCTIC"), MIGRANTS = get("MIGRANTS");
const MONTANE = lateConst("MONTANE");
const castTables = [];   /* [table, key, [ids]] */
for (const [k, v] of Object.entries(CASTS)) castTables.push(["CASTS", k, v]);
for (const [k, v] of Object.entries(WBASE)) castTables.push(["WBASE", k, v]);
for (const [k, v] of Object.entries(ANTARCTIC)) castTables.push(["ANTARCTIC", k, v]);
for (const [k, v] of Object.entries(MIGRANTS)) castTables.push(["MIGRANTS", k, v]);
for (const [k, v] of Object.entries(MONTANE)) castTables.push(["MONTANE", k, v]);
for (const [r, o] of Object.entries(WREALM)) for (const [k, v] of Object.entries(o)) castTables.push(["WREALM." + r, k, v]);
castTables.push(["ISLAND", "all", ["tropicbird", "booby", "shearwater"]]);
castTables.push(["NEARCTIC_EXTRA", "tundra", ["snowbunting", "diver", "raven", "wolf", "coyote", "redpolls"]]);
castTables.push(["NEARCTIC_EXTRA", "trf", ["parrots", "gecko"]]);
const wanted = new Set();
for (const [, , ids] of castTables) for (const id of ids) if (SP[id]) wanted.add(id);
if (ALL) for (const id of Object.keys(SP)) wanted.add(id);

/* ------------------------------------------------------ transpile ---- */
const tp = new Transpiler(top, get, objKeys);
const gens = new Map();      /* id -> {code, deps} | {err} */
const acts = new Map();
const genOwner = new Map();  /* gen function -> the id that defined it */
for (const id of Object.keys(SP)) { const rec = defs.get(id); if (rec && rec.gen && !genOwner.has(SP[id].gen)) genOwner.set(SP[id].gen, id); }
const queue = [...wanted];
tp.needGen = id => { if (!wanted.has(id) && SP[id]) { wanted.add(id); queue.push(id); } };
const ownerOf = id => genOwner.get(SP[id].gen);
while (queue.length) {
  const id = queue.shift(), sp = SP[id];
  const owner = ownerOf(id);
  if (!owner) { gens.set(id, { err: "no gen() found in the source" }); continue; }
  if (owner !== id) { tp.needGen(owner); gens.set(id, { alias: owner }); }
  else {
    try { gens.set(id, tp.method(defs.get(id).gen, "gen_" + id, "Buf")); }
    catch (err) { if (!(err instanceof Unsupported)) throw err; gens.set(id, { err: err.message }); }
  }
  if (!sp.act.__o) {
    /* a hand-written activity curve; an aliased species may carry its own */
    const node = defs.get(id) && defs.get(id).act;
    try { if (!node) throw new Unsupported("no act() in the source");
      acts.set(id, tp.method(node, "act_" + id, "num")); }
    catch (err) { if (!(err instanceof Unsupported)) throw err; acts.set(id, { err: err.message }); }
  }
}
/* the water, the weather and the ground: event buffers the scheduler renders by name */
const EVENTS = { waveBuf: 1, swellBuf: 0, lapBuf: 0, bubbleBuf: 0, dripBuf: 0, thunderBuf: 1, geyserBuf: 1, mudBuf: 0, boilBuf: 0 };
for (const nm of Object.keys(EVENTS)) { if (!top.has(nm)) throw new Error("missing event buffer " + nm); tp.need(nm); }
const failedHelpers = tp.drain();
/* a voice is carried only if everything under it was */
const helperOk = new Map();
const okHelper = (nm, seen = new Set()) => {
  if (helperOk.has(nm)) return helperOk.get(nm);
  if (seen.has(nm)) return true; seen.add(nm);
  const h = tp.helpers.get(nm);
  const ok = !!(h && h.code) && [...h.deps].every(d => okHelper(d, seen));
  helperOk.set(nm, ok); return ok;
};
const usable = new Map();
const whyNot = new Map();
const isUsable = (id, seen = new Set()) => {
  if (usable.has(id)) return usable.get(id);
  if (seen.has(id)) return true; seen.add(id);
  const g = gens.get(id); let ok = true, why = "";
  if (!g) { ok = false; why = "not transpiled"; }
  else if (g.err) { ok = false; why = g.err; }
  else if (g.alias) { ok = isUsable(g.alias, seen); why = "its source voice " + g.alias + " was not carried"; }
  else { const bad = [...g.deps].find(d => !okHelper(d)); if (bad) { ok = false; why = "helper " + bad + ": " + (tp.helpers.get(bad).err || "a helper under it failed"); } }
  const a = acts.get(id);
  if (ok && a) { if (a.err) { ok = false; why = "act(): " + a.err; }
    else { const bad = [...a.deps].find(d => !okHelper(d)); if (bad) { ok = false; why = "act() helper " + bad; } } }
  usable.set(id, ok); if (!ok) whyNot.set(id, why); return ok;
};
const carried = [...wanted].filter(id => isUsable(id));

/* ---------------------------------------------------- voices.inc ---- */
const usedHelpers = new Set();
for (const id of carried) { const g = gens.get(id), a = acts.get(id);
  if (g.deps) for (const d of g.deps) usedHelpers.add(d);
  if (a && a.deps) for (const d of a.deps) usedHelpers.add(d); }
for (const nm of Object.keys(EVENTS)) usedHelpers.add(nm);
const order = tp.ordered([...usedHelpers]);
const KT = { num: "num", str: "Str", lnum: "List<num>", llnum: "List<List<num>>", buf: "Buf", lbuf: "List<Buf>", bool: "num" };
let v = "/* generated by tools/extract.js from index.html — do not edit */\n";
v += "struct Obj {\n";
for (const [k, kind] of objKeys) if (!tp.objKeys.has(k)) tp.objKeys.set(k, kind);
const keys = [...tp.objKeys].filter(([, k]) => KT[k]);
for (const [k, kind] of keys) v += `  ${KT[kind]} ${cname(k)} = undef_<${KT[kind]}>();\n`;
for (const [k, kind] of keys) v += `  Obj& k_${cname(k)}(${KT[kind]} v_) { ${cname(k)} = v_; return *this; }\n`;
v += "};\ninline bool tru_(const Obj&) { return true; }\ninline bool def_(const Obj&) { return true; }\n";
v += "template<> inline Obj undef_<Obj>() { return Obj(); }\n#include \"../natives.inc\"\n\n";
for (const id of carried) if (!gens.get(id).alias) v += `static Buf gen_${id}(const Env&, Sp&);\n`;
v += "\n";
for (const nm of order) v += `/* ${nm} */\n` + tp.helpers.get(nm).code + "\n";
for (const id of carried) {
  const g = gens.get(id), a = acts.get(id);
  if (a) v += a.code + "\n";
  if (!g.alias) v += `/* ${SP[id].name} */\n` + g.code + "\n";
}
for (const [nm, argc] of Object.entries(EVENTS)) {
  if (!tp.helpers.get(nm).code) throw new Error("event buffer " + nm + " did not translate: " + tp.helpers.get(nm).err);
  v += `Buf ev_${nm}(num a) { (void)a; return ${nm}(${argc ? "a" : ""}); }\n`;
}
fs.writeFileSync(path.join(OUT, "voices.inc"), v);

/* ---------------------------------------------------- tables.inc ---- */
const f = x => { if (x == null || Number.isNaN(x)) return "NAN"; const s = String(+x); return /[.e]/.test(s) ? s + "f" : s + ".f"; };
const H = s => `str_(${JSON.stringify(s)}).h`;
const G = { bird: 0, bug: 1, frog: 2, beast: 3, air: 4, human: 5 };
let t = "/* generated by tools/extract.js from index.html — do not edit */\n";
const CS = lateConst("CS"), CS_NAMES = Object.keys(CS);
const csOf = {};
{ /* CS_OF is built by a loop over a literal: evaluate that statement's literal */
  const n = ast.body.find(x => x.type === "ForOfStatement" && script.slice(x.start, x.end).includes("CS_OF[id] = fam"));
  const lit = vm.runInContext("(" + script.slice(n.right.arguments[0].start, n.right.arguments[0].end) + ")", ctx);
  for (const [fam, ids] of Object.entries(lit)) for (const id of ids.split(" ")) csOf[id] = fam; }
t += `static const CsFam CS_FAMS[] = {\n` + CS_NAMES.map(k => { const c = CS[k];
  return `  { ${f(c.p)}, ${f(c.lat[0])}, ${f(c.lat[1])}, ${f(c.same)}, ${f(c.decay)}, ${f(c.refr[0])}, ${f(c.refr[1])} },   /* ${k} */`; }).join("\n") + "\n};\n";
const idx = new Map(); carried.forEach((id, i) => idx.set(id, i));
t += `static const SpDef SPECIES[] = {\n`;
const otherProps = new Set();
for (const id of carried) {
  const sp = SP[id], o = sp.act.__o, g = gens.get(id);
  for (const k of Object.keys(sp)) if (!["id", "name", "g", "act", "gap", "dist", "n", "gen", "rev", "echo", "omni", "sky", "lost"].includes(k)) otherProps.add(k);
  const flags = (sp.echo ? 1 : 0) | (sp.omni ? 2 : 0) | (sp.sky ? 4 : 0);
  const gap = sp.gap || [5, 10], dist = sp.dist || [0.3, 0.6], n = sp.n || [1, 1];
  const A = o ? `{ ${o.doy ? o.doy[0] : -1}, ${o.doy ? o.doy[1] : -1}, ${f(o.tMin)}, ${f(o.tMax)}, ${f(o.sunMax)}, ${f(o.dawn || 0)}, ${f(o.day || 0)}, ${f(o.dusk || 0)}, ${f(o.night || 0)} }`
    : "{ -2, -2, NAN, NAN, NAN, 0.f, 0.f, 0.f, 0.f }";
  t += `  { ${H(id)}, ${JSON.stringify(sp.name)}, ${G[sp.g] ?? 4}, ${f(gap[0])}, ${f(gap[1])}, ${f(dist[0])}, ${f(dist[1])}, ${n[0]}, ${n[1]}, `
     + `${f(sp.rev ?? 0.15)}, ${flags}, ${csOf[id] ? CS_NAMES.indexOf(csOf[id]) : -1}, ${A}, ${o ? "nullptr" : "act_" + id}, gen_${g.alias || id} },\n`;
}
t += `};\nstatic const int N_SPECIES = ${carried.length};\n\n`;
castTables.forEach(([, , ids], i) => {
  const ok = ids.filter(id => idx.has(id));
  t += `static const uint32_t CAST_${i}[] = { ${ok.map(H).join(", ")}${ok.length ? ", " : ""}0 };\n`; });
t += `static const CastRow CAST_ROWS[] = {\n` + castTables.map(([tb, k], i) => `  { ${H(tb)}, ${H(k)}, CAST_${i} },`).join("\n") + "\n};\n\n";
const strset = (name, ids) => `static const uint32_t ${name}[] = { ${ids.map(H).join(", ")}, 0 };\n`;
t += strset("WINTER_HARDY", get("WINTER_HARDY")) + strset("WADERS", get("WADERS"));
const CL = lateConst("CHORUS_LOCK");
t += `static const KV CHORUS_LOCK[] = { ${Object.entries(CL).map(([k, m]) => `{ ${H(k)}, { ${f(m === "alternate" ? 0.5 : 0)} } }`).join(", ")}, { 0, {} } };\n`;
const kv = (name, obj, cols) => `static const KV ${name}[] = {\n` + Object.entries(obj).map(([k, val]) =>
  `  { ${H(k)}, { ${(cols ? cols.map(c => val[c]) : [].concat(val)).map(x => f(typeof x === "boolean" ? +x : x)).join(", ")} } },`).join("\n") + "\n  { 0, {} }\n};\n";
const BI = get("BIOME_INFO"), FAM = ["forest", "open", "canyon", "beach", "snow"];
t += kv("BIOME_FAMILY", Object.fromEntries(Object.entries(BI).map(([k, b]) => [k, FAM.indexOf(b.family)])));
const [swing, alt] = localObjs("tempF");
t += kv("TEMP_SWING", swing) + kv("TEMP_ALT", alt);
t += kv("BED_VEG", localObjs("buildBed")[0]);
t += kv("IR_SPEC", localObjs("makeIR")[0]);
const dd = localObjs("dubDrift");
t += kv("DUB_STATE", dd[0], ["fb", "lpf", "throw", "chordProb", "chordEvery", "soft", "sub", "dens"]);
t += kv("DUB_EAT", dd[1], ["bird", "bug", "frog", "fauna", "air", "people"]);
t += kv("DUB_LONG", dd[2]);
t += `static const float DUB_VOICINGS[][6] = { ${lateConst("DUB_VOICINGS").map(a => `{ ${a.length}, ${a.join(", ")} }`).join(", ")} };\n`;
{ /* the US biomes' chance of rain: a literal with seasons in it, evaluated for each season */
  const fn = top.get("planWeather").node; let lit = null;
  (function w(n) { if (!n || typeof n.type !== "string" || lit) return;
    if (n.type === "ObjectExpression" && n.properties.length > 8) { lit = n; return; }
    for (const k in n) { const x = n[k]; if (Array.isArray(x)) x.forEach(w); else if (x && typeof x.type === "string") w(x); } })(fn.body);
  const src = script.slice(lit.start, lit.end);
  const at = (su, wi) => vm.runInContext(`((summer, winter) => (${src}))(${su}, ${wi})`, ctx);
  const a = at(false, false), b = at(true, false), c = at(false, true);
  if (!("pnw" in a)) throw new Error("planWeather's rain table has moved");
  t += kv("RAIN_US", Object.fromEntries(Object.keys(a).map(k => [k, [a[k], b[k], c[k]]])));
}
const pw = localObjs("planWeather");
if (!("toce" in pw[pw.length - 2]) || !("pnw" in pw[pw.length - 1])) throw new Error("planWeather's tables have moved");
t += kv("KG_RAIN", pw[pw.length - 2]) + kv("FOG_P", pw[pw.length - 1]);
const GEO = get("GEOTHERMAL");
t += `static const GeoField GEOTHERMAL[] = {\n` + GEO.map(g => { const gy = g.geysers.slice(0, 2);
  const gs = [0, 1].map(i => gy[i] ? `{ ${f(gy[i].per[0])}, ${f(gy[i].per[1])}, ${f(gy[i].dur[0])}, ${f(gy[i].dur[1])} }` : "{ 0.f, 0.f, 0.f, 0.f }");
  return `  { ${f(g.fum)}, ${f(g.mud)}, ${f(g.boil)}, ${gy.length}, { ${gs.join(", ")} } },   /* ${g.name} */`; }).join("\n") + "\n};\n";
const KGC = get("KG_CLASSES");
t += `static const uint32_t KG_NAMES[] = { 0, ${KGC.map(H).join(", ")} };\n`;
t += `static const char* const KG_STR[] = { "", ${KGC.map(k => JSON.stringify(k)).join(", ")} };\n`;
const BIOMES = Object.keys(BI), REALMS = ["nearctic", "neotropic", "wpale", "epale", "indo", "afro", "austral", "nz", "mad", "ant", "sea"];
t += `static const uint32_t BIOME_NAMES[] = { ${BIOMES.map(H).join(", ")} };\n`;
t += `static const uint32_t REALM_NAMES[] = { ${REALMS.map(H).join(", ")} };\n`;
fs.writeFileSync(path.join(OUT, "tables.inc"), t);

/* ------------------------------------------------------ grid.inc ---- */
if (WANT_GRID || !fs.existsSync(path.join(OUT, "grid.inc"))) {
  /* the same choice the site's setSite() makes for a tap: the land, a lost isle, the nearest shore, the open sea */
  vm.runInContext(`globalThis.__siteAt = (lon, lat) => {
    let s = makeSite(lon, lat) || makeIsleSite(lon, lat);
    if (!s) { const c = coastNear(lon, lat);
      if (c.deg < 4) { let best = null, bd = 1e9; const ky = Math.cos(lat * Math.PI / 180);
        for (const t of ["p", "a", "g", "l", "o"]) for (const [cx, cy] of COAST[t]) {
          const d = Math.hypot((cx - lon) * ky, cy - lat); if (d < bd) { bd = d; best = [cx, cy]; } }
        if (best) { s = makeSite(best[0], best[1]);
          outer: for (const d of [0.06, 0.14, 0.28, 0.5]) { if (s) break;
            for (let a = 0; a < 8; a++) { s = makeSite(best[0] + Math.cos(a * 0.785) * d, best[1] + Math.sin(a * 0.785) * d); if (s) break outer; } } } }
      if (!s) s = makeOceanSite(lon, lat); }
    return s; };
  globalThis.__enclosed = (lon, lat) => (lon > -6 && lon < 37 && lat > 30 && lat < 46) || (lon > 9 && lon < 31 && lat > 53 && lat < 66)
    || (lon > 127 && lon < 142 && lat > 34 && lat < 52) || (lon > -89 && lon < -60 && lat > 9 && lat < 23);
  globalThis.__call = inCallLands;`, ctx);
  const CT = ["p", "a", "g", "l", "o"];
  const pal = new Map(), palRows = [];
  const recOf = (lon, lat) => {
    const s = ctx.__siteAt(lon, lat), w = s.water;
    const fl = (w.stream ? 1 : 0) | (w.lake ? 2 : 0) | (w.marsh ? 4 : 0) | (w.surf ? 8 : 0) | (w.lakeSurf ? 16 : 0) | (w.gulf ? 32 : 0)
      | (w.swell ? 64 : 0) | (s.rocky ? 128 : 0) | (s.farm ? 256 : 0) | (s.town ? 512 : 0) | (s.island ? 1024 : 0) | (s.isle ? 2048 : 0)
      | (s.world ? 4096 : 0) | (s.state === "Iceland" ? 8192 : 0) | (ctx.__call(s.lon, s.lat) ? 16384 : 0) | (ctx.__enclosed(s.lon, s.lat) ? 32768 : 0);
    const cd = s.coastDeg, cq = cd < 1 ? Math.round(cd * 10) : Math.min(40, 10 + Math.round(cd - 1));   /* tenths to 1°, then whole degrees */
    const row = [BIOMES.indexOf(s.biome), REALMS.indexOf(s.realm), s.kg ? KGC.indexOf(s.kg) + 1 : 0, Math.max(0, CT.indexOf(s.coastType)),
      cq, s.geo ? GEO.indexOf(s.geo) : 255, s.elev || 0, fl];
    const key = row.join(",");
    if (!pal.has(key)) { pal.set(key, palRows.length); palRows.push(row); }
    return pal.get(key);
  };
  const NX = Math.round(360 / DEG), NY = Math.round(180 / DEG);
  const cells = new Uint16Array(NX * NY);
  const t0 = Date.now();
  for (let j = 0; j < NY; j++) for (let i = 0; i < NX; i++)
    cells[j * NX + i] = recOf(-180 + (i + 0.5) * DEG, -90 + (j + 0.5) * DEG);
  /* the small places a coarse raster would miss are stamped into their own cell */
  const stamp = (lon, lat) => { const i = Math.min(NX - 1, Math.floor((lon + 180) / DEG)), j = Math.min(NY - 1, Math.floor((lat + 90) / DEG));
    cells[j * NX + i] = recOf(lon, lat); };
  for (const g of GEO) stamp(g.lon, g.lat);
  for (const [x, y] of get("LOST_ISLES")) stamp(x, y);
  let g = `/* generated by tools/extract.js --grid --deg ${DEG} from index.html — do not edit\n   every cell is what the site's own makeSite() answers at the cell's centre */\n`;
  g += `static const int GRID_NX = ${NX}, GRID_NY = ${NY};\nstatic const float GRID_DEG = ${DEG}f;\n`;
  g += `static const SiteRec GRID_PAL[] = {\n` + palRows.map(r => `  { ${r.join(", ")} },`).join("\n") + "\n};\n";
  const rle = [], rowAt = [];
  for (let j = 0; j < NY; j++) { rowAt.push(rle.length / 2);
    for (let i = 0; i < NX;) { let k = i; while (k < NX && cells[j * NX + k] === cells[j * NX + i]) k++; rle.push(cells[j * NX + i], k - i); i = k; } }
  g += `static const uint16_t GRID_RLE[] = {\n` + rle.join(",").replace(/((?:[^,]+,){40})/g, "$1\n") + "\n};\n";
  g += `static const uint32_t GRID_ROW[] = { ${rowAt.join(",")} };\n`;
  fs.writeFileSync(path.join(OUT, "grid.inc"), g);
  console.log(`grid: ${NX}x${NY} cells, ${palRows.length} distinct sites, ${rle.length / 2} runs, ${((Date.now() - t0) / 1000).toFixed(0)} s`);
}

/* ----------------------------------------------------- report.txt ---- */
const all = Object.keys(SP), lost = all.filter(id => SP[id].lost);
let r = `elsewhere -> firmware extraction report\n`;
r += `species defined on the site: ${all.length} (${lost.length} of them the lost voices)\n`;
r += `reachable from the ordinary world's cast tables${ALL ? " (--all: every species attempted)" : ""}: ${wanted.size}\n`;
r += `carried into C++: ${carried.length}\n`;
r += `helpers translated: ${order.length}; helpers that could not be: ${failedHelpers.length}\n`;
r += `site state the voices read: ${[...tp.globalsUsed].join(", ")}\n`;
r += `other species properties seen (not carried): ${[...otherProps].join(", ") || "none"}\n\nnot carried:\n`;
for (const id of wanted) if (!usable.get(id)) r += `  ${id} (${SP[id].name}): ${whyNot.get(id)}\n`;
r += `\nhelpers that failed:\n` + failedHelpers.map(h => `  ${h}: ${tp.helpers.get(h).err}`).join("\n") + "\n";
fs.writeFileSync(path.join(OUT, "report.txt"), r);
console.log(r.split("\n").slice(0, 7).join("\n"));
console.log("not carried:", [...wanted].filter(id => !usable.get(id)).length);
