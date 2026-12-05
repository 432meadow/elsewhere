/* envcheck.js — what the site's own makeSite / tempF / sunElevation answer for a place and hour,
   to hold against the first line build/elsewhere prints.  node envcheck.js lat lon doy hour */
const fs = require("fs"), path = require("path"), vm = require("vm");
const html = fs.readFileSync(path.resolve(__dirname, "../../../index.html"), "utf8");
const script = html.slice(html.indexOf("<script>") + 8, html.lastIndexOf("</script>"));
const pure = script.slice(0, script.search(/\/\* =+ dub =+ \*\//));
const stubs = `"use strict"; const location = { search: "?day=2026-06-21" };
const weather = { wind: 0.35, rain: 0, drip: 0, snow: 0, fog: 0, thunder: false }; const RIDE = { on: false }; const announce = () => {};\n`;
const ctx = vm.createContext({ console, Math, Date, URLSearchParams, Float32Array, Uint8Array, Uint16Array, JSON, parseInt, parseFloat, String, Number, Array, Object, Map, Set });
vm.runInContext(stubs + pure + "\n;globalThis.__get = n => eval(n);", ctx);
const g = n => ctx.__get(n);
const [lat, lon, doy, hour] = process.argv.slice(2).map(Number);
const s = g("makeSite")(lon, lat);
if (!s) { console.log("no land here (the device takes the nearest shore, or the open sea)"); process.exit(0); }
const sdoy = lat < 0 ? ((doy + 182 - 1) % 365) + 1 : doy;
console.log(`biome ${s.biome} realm ${s.realm} kg ${s.kg} elev ${Math.round(s.elev || 0)} coastDeg ${(+s.coastDeg).toFixed(2)}  sun ${g("sunElevation")(s.lat, doy, hour).toFixed(1)} deg  ${g("tempF")(s, sdoy, hour).toFixed(0)} F`);
