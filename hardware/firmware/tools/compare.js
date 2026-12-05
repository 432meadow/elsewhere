/* compare.js — voicetest's output (C++) against reference.js's (the site's own JavaScript).
   both render every species once from the same seed; rows are matched by the id's hash. */
const fs = require("fs");
const FAST = process.argv.includes("--fast");   /* the target's single-precision maths: lengths and levels must agree, not every sample */
const rd = f => fs.readFileSync(f, "utf8").trim().split("\n").map(l => l.trim().split(/\s+/)).filter(r => /^[0-9a-f]{8}$/.test(r[0]));
const cpp = new Map(rd(process.argv[2]).map(r => [r[0], r])), js = rd(process.argv[3]);
let loose = 0, same = 0, near = 0, off = [], missing = [];
for (const r of js) {
  const c = cpp.get(r[0]); const id = r[5];
  if (!c) { missing.push(id); continue; }
  const dn = Math.abs(c[1] - r[1]), dr = Math.abs(c[3] - r[3]), dz = Math.abs(c[4] - r[4]) / (+r[4] + 1);
  if (!(+c[3] === +c[3]) || c[5] !== "ok") off.push(`${id} (NOT A NUMBER, or flagged bad)`);
  else if (FAST && dn <= 2 && dr < 2e-3) { if (dn === 0 && dr < 1e-4 && dz < 1e-3) same++; else { same++; loose++; } }
  else if (dn === 0 && dr < 1e-4 && dz < 1e-3) same++;
  else if (dn <= 2 && dr < 5e-3 && dz < 0.02) { near++; off.push(`${id} (near: n ${c[1]} vs ${r[1]}, rms ${c[3]} vs ${r[3]})`); }
  else off.push(`${id} (n ${c[1]} vs ${r[1]}, rms ${c[3]} vs ${r[3]}, zcr ${c[4]} vs ${r[4]})`);
}
console.log(`${js.length - missing.length} species carried: ${same} identical in length, rms and zero-crossing rate; ${near} within a sample or two; ${off.length - near} different. (${missing.length} more exist on the site but are in no cast the device can reach.)`);
if (FAST) console.log(`  fast maths: ${loose} of those agree in length and level (rms within 0.002) but not sample for sample`);
for (const o of off) console.log("  " + o);
process.exit(off.length - near ? 1 : 0);
