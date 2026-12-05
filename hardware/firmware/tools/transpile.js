/* transpile.js — a small JS -> C++ translator for elsewhere's voice code.
 *
 * the site's species are not data: each is a `gen()` function that renders a
 * phrase into a Float32Array, in free-form javascript. this turns that restricted
 * dialect (numbers, typed arrays, small arrays, option objects, closures) into
 * C++17 against the runtime in core/rt.h. all JS numbers become `num` (double),
 * strings become 32-bit hashes (Str), option objects become one generated struct
 * (Obj) whose unset fields read as NaN/undefined, and everything else leans on
 * `auto`, generic lambdas and templates. only three things are inferred here:
 * the element type of an empty `[]`, the type of an uninitialised `let`, and
 * whether a function returns a buffer.
 */
"use strict";

const CPP_KEYWORDS = new Set(("alignas alignof and and_eq asm auto bitand bitor bool break case catch char " +
  "class compl const constexpr continue decltype default delete do double else enum explicit export extern " +
  "false float for friend goto if inline int long mutable namespace new noexcept not not_eq nullptr operator " +
  "or or_eq private protected public register return short signed sizeof static struct switch template this " +
  "throw true try typedef typeid typename union unsigned using virtual void volatile while xor xor_eq " +
  "near far small min max abs div exp log sin cos tan pow floor ceil round time clock rand random y0 y1 yn j0 j1 jn " +
  "gamma index signal remove rename free malloc exit abort I NAN INFINITY M_PI EOF NULL").split(" "));
const cname = n => CPP_KEYWORDS.has(n) ? n + "_" : n.replace(/\$/g, "_S_");

/* natives: written by hand in rt.h. name -> return kind */
const NATIVES = {
  lpA: "buf", hpA: "buf", bpA: "buf", noiseA: "buf", normA: "buf", scaleA: "buf", addTo: "buf", env3: "buf",
  gapN: "buf", cat: "buf", tone: "buf", rasp: "buf", pulses: "buf",
  ru: "num", ri: "num", pick: null, inDoy: "bool", gauss: "num", smooth: "num", A: "fn",
  fnv: "num", ru2: "num", ri2: "num", parseInt: "num", envNow: "env", mulberry32: "fn", announce: null,
};
const MATH = { sin: "fsin", cos: "fcos", pow: "fpow", exp: "fexp", max: "max_", min: "min_", abs: "abs_",
  floor: "floor_", ceil: "ceil_", round: "round_", sqrt: "sqrt_", random: "rnd", hypot: "hypot_", sign: "sign_",
  asin: "asin_", acos: "acos_", atan2: "atan2_", atan: "atan_", tan: "tan_", log: "log_", log2: "log2_",
  log10: "log10_", tanh: "tanh_", trunc: "trunc_", cbrt: "cbrt_" };
/* state the voices may read; provided by the engine (core/rt.h: struct JsSite etc.) */
const GLOBAL_OBJS = new Set(["site", "weather", "P", "MOTH", "MIGR", "TIDE", "BROOD", "RADIO", "UNDER", "LOST",
  "PAST", "ECL", "SR", "MOONF", "FULLMOON", "MOONAGE", "dayStr"]);

class Unsupported extends Error {}
const fail = (n, why) => { throw new Unsupported(why + (n && n.loc ? " @" + n.loc.start.line : "")); };

class Transpiler {
  /* top: Map name -> {kind:"fn"|"const", node, value?}; vmGet(name) -> live value for inlining constants */
  constructor(top, vmGet, objKeys) {
    this.top = top; this.vmGet = vmGet;
    /* option keys -> kind. the keys the natives read are known; the rest are learnt from the
       object literals actually translated, with the whole page's literals as a fallback */
    this.objKeysAll = objKeys;
    this.objKeys = new Map(Object.entries({ harm: "lnum", vib: "lnum", doy: "lnum", noise: "num", nfc: "num", nq: "num",
      atk: "num", rel: "num", decay: "num", am: "num", amd: "num", win: "num", accel: "num", jit: "num",
      tMin: "num", tMax: "num", sunMax: "num", dawn: "num", day: "num", dusk: "num", night: "num" }));
    this.helpers = new Map();     /* name -> {code, deps:Set} */
    this.pending = [];
    this.globalsUsed = new Set();
    this.tmp = 0;
    this.fnRet = new Map();       /* memo: top fn name -> return kind */
  }

  /* ---------------------------------------------------------- kinds ---- */
  kindOf(n, sc) {
    if (!n) return null;
    switch (n.type) {
      case "Literal": return typeof n.value === "number" ? "num" : typeof n.value === "string" ? "str"
        : typeof n.value === "boolean" ? "bool" : null;
      case "TemplateLiteral": return "str";
      case "ArrayExpression": {
        if (!n.elements.length) return "l?";
        const k = this.kindOf(n.elements[0].type === "SpreadElement" ? null : n.elements[0], sc);
        return k ? "l" + k : "l?"; }
      case "ObjectExpression": return "obj";
      case "NewExpression": return n.callee.name === "Float32Array" ? "buf" : null;
      case "ArrowFunctionExpression": case "FunctionExpression": return "fn";
      case "UnaryExpression": return n.operator === "!" ? "bool" : "num";
      case "UpdateExpression": return "num";
      case "BinaryExpression":
        return ["==", "===", "!=", "!==", "<", ">", "<=", ">=", "in", "instanceof"].includes(n.operator) ? "bool" : "num";
      case "AssignmentExpression": return this.kindOf(n.right, sc);
      case "LogicalExpression": return this.kindOf(n.right, sc) || this.kindOf(n.left, sc);
      case "ConditionalExpression": return this.kindOf(n.consequent, sc) || this.kindOf(n.alternate, sc);
      case "SequenceExpression": return this.kindOf(n.expressions[n.expressions.length - 1], sc);
      case "Identifier": {
        const v = sc && sc.get(n.name);
        if (v) return v.kind;
        return null; }
      case "MemberExpression": {
        if (!n.computed && n.property.name === "length") return "num";
        if (n.object.type === "Identifier" && n.object.name === "Math") return "num";
        const ok = this.kindOf(n.object, sc);
        if (n.computed) { if (ok === "buf") return "num"; if (ok && ok[0] === "l") return ok.slice(1) === "?" ? null : ok.slice(1); return null; }
        if (ok === "obj" || ok === "env" || ok === null) { const fk = this.objKeys.get(n.property.name) || this.objKeysAll.get(n.property.name);
          if (ok === "env") return "num"; return fk || null; }
        return null; }
      case "CallExpression": {
        const c = n.callee;
        if (c.type === "MemberExpression" && !c.computed) {
          if (c.object.type === "Identifier" && c.object.name === "Math") return "num";
          const m = c.property.name;
          if (m === "gen") return "buf";
          if (m === "subarray" || m === "slice") return this.kindOf(c.object, sc);
          if (m === "includes") return "bool";
          if (m === "push" || m === "indexOf") return "num";
          return null;
        }
        if (c.type === "Identifier") {
          const v = sc && sc.get(c.name);
          if (v) return v.ret || null;
          if (c.name === "pick") { const k = this.kindOf(n.arguments[0], sc); return k && k[0] === "l" && k !== "l?" ? k.slice(1) : null; }
          if (c.name in NATIVES) return NATIVES[c.name];
          const t = this.top.get(c.name);
          if (t && t.kind === "fn") return this.retKind(c.name);
        }
        if (c.type === "ArrowFunctionExpression" || c.type === "FunctionExpression") return this.fnRetKind(c, sc);
        return null; }
    }
    return null;
  }
  /* the kind a function returns: the first return statement whose kind is known */
  fnRetKind(fn, sc) {
    if (fn.body.type !== "BlockStatement") return this.kindOf(fn.body, this.scanScope(fn, sc));
    const inner = this.scanScope(fn, sc);
    let found = null;
    const walk = n => { if (!n || found || typeof n.type !== "string") return;
      if (n.type === "FunctionExpression" || n.type === "ArrowFunctionExpression" || n.type === "FunctionDeclaration") return;
      if (n.type === "ReturnStatement" && n.argument) { const k = this.kindOf(n.argument, inner); if (k) found = k; return; }
      for (const k in n) { const v = n[k]; if (Array.isArray(v)) v.forEach(walk); else if (v && typeof v.type === "string") walk(v); } };
    walk(fn.body);
    return found;
  }
  /* a rough scope for inference only: every declared variable in the function with its initialiser's kind */
  scanScope(fn, parent) {
    const sc = new Scope(parent);
    for (const p of fn.params) { const id = p.type === "AssignmentPattern" ? p.left : p;
      if (id.type === "Identifier") sc.set(id.name, { kind: p.type === "AssignmentPattern" ? this.kindOf(p.right, parent) : null }); }
    const walk = n => { if (!n || typeof n.type !== "string") return;
      if (n !== fn && (n.type === "FunctionExpression" || n.type === "ArrowFunctionExpression")) return;
      if (n.type === "VariableDeclarator" && n.id.type === "Identifier") {
        let k = this.kindOf(n.init, sc);
        if (k === "l?") k = this.pushKind(n.id.name, fn.body, sc);
        const ret = n.init && (n.init.type === "ArrowFunctionExpression" || n.init.type === "FunctionExpression") ? this.fnRetKind(n.init, sc) : null;
        if (!sc.vars.has(n.id.name)) sc.set(n.id.name, { kind: k, ret });
      }
      for (const k in n) { const v = n[k]; if (Array.isArray(v)) v.forEach(walk); else if (v && typeof v.type === "string") walk(v); } };
    walk(fn.body);
    return sc;
  }
  retKind(name) {
    if (this.fnRet.has(name)) return this.fnRet.get(name);
    this.fnRet.set(name, null);   /* recursion guard */
    const t = this.top.get(name);
    const k = this.fnRetKind(t.node, null);
    this.fnRet.set(name, k);
    return k;
  }
  /* element kind of `name = []`, from the first push/assignment to it in `body` */
  pushKind(name, body, sc) {
    let found = null;
    const walk = n => { if (!n || found || typeof n.type !== "string") return;
      if (n.type === "CallExpression" && n.callee.type === "MemberExpression" && n.callee.object.type === "Identifier"
          && n.callee.object.name === name && n.callee.property.name === "push" && n.arguments.length) {
        const a = n.arguments[0];
        const k = a.type === "SpreadElement" ? this.kindOf(a.argument, sc) : this.kindOf(a, sc);
        if (k) found = a.type === "SpreadElement" ? k : "l" + k; }
      for (const k in n) { const v = n[k]; if (Array.isArray(v)) v.forEach(walk); else if (v && typeof v.type === "string") walk(v); } };
    walk(body);
    return found || "lbuf";
  }
  ctype(kind) {
    switch (kind) {
      case "num": case "bool": return "num";
      case "buf": return "Buf"; case "str": return "Str"; case "obj": return "Obj";
      case null: case undefined: return null;
    }
    if (kind[0] === "l") { const e = this.ctype(kind.slice(1) === "?" ? "num" : kind.slice(1)); return e ? `List<${e}>` : null; }
    return null;
  }

  /* ---------------------------------------------------- expressions ---- */
  isBoolish(n) {
    return (n.type === "BinaryExpression" && ["==", "===", "!=", "!==", "<", ">", "<=", ">="].includes(n.operator))
      || n.type === "LogicalExpression" && n.operator !== "??" && this.isBoolish(n.left) && this.isBoolish(n.right)
      || (n.type === "UnaryExpression" && n.operator === "!")
      || (n.type === "Literal" && typeof n.value === "boolean")
      || (n.type === "CallExpression" && n.callee.type === "Identifier" && n.callee.name === "inDoy")
      || (n.type === "CallExpression" && n.callee.type === "MemberExpression" && n.callee.property.name === "includes");
  }
  cond(n, sc) {   /* an expression in boolean position */
    if (n.type === "LogicalExpression" && n.operator !== "??")
      return `(${this.cond(n.left, sc)} ${n.operator} ${this.cond(n.right, sc)})`;
    if (n.type === "UnaryExpression" && n.operator === "!") return `!${this.cond(n.argument, sc)}`;
    if (this.isBoolish(n)) return this.expr(n, sc);
    return `tru_(${this.expr(n, sc)})`;
  }
  num(v) {
    if (!Number.isFinite(v)) return v > 0 ? "INF_" : v < 0 ? "(-INF_)" : "NAN_";
    let s = String(v);
    if (/^-?\d+$/.test(s)) s += ".0";
    return v < 0 ? `(${s})` : s;
  }
  value(v) {   /* a live JS value, inlined as a C++ expression */
    if (typeof v === "number") return this.num(v);
    if (typeof v === "boolean") return v ? "true" : "false";
    if (typeof v === "string") return `str_(${JSON.stringify(v)})`;
    if (v == null) return "NUL_";
    if (Array.isArray(v)) return v.length ? `mk_(${v.map(x => this.value(x)).join(", ")})` : "List<num>::empty()";
    if (typeof v === "object") return "Obj()" + Object.entries(v).map(([k, x]) => { this.needKey(k, x); return `.k_${cname(k)}(${this.value(x)})`; }).join("");
    fail(null, "cannot inline a " + typeof v);
  }
  needKey(k, v) {
    if (this.objKeys.has(k)) return;
    this.objKeys.set(k, typeof v === "number" || typeof v === "boolean" ? "num" : typeof v === "string" ? "str"
      : Array.isArray(v) ? (Array.isArray(v[0]) ? "llnum" : "lnum") : null);
  }
  ident(n, sc) {
    const name = n.name;
    if (name === "undefined") return "NUL_";
    if (name === "Infinity") return "INF_";
    if (name === "NaN") return "NAN_";
    if (sc.get(name)) return cname(name);
    if (name in NATIVES) return name;
    if (GLOBAL_OBJS.has(name)) { this.globalsUsed.add(name); return name; }
    const t = this.top.get(name);
    if (t && t.kind === "fn") { this.need(name); sc.dep(name); return cname(name); }
    if (t && t.kind === "const") {
      const v = this.vmGet(name);
      if (typeof v === "function") fail(n, "function-valued constant " + name);
      return this.value(v);
    }
    fail(n, "unresolved identifier " + name);
  }
  args(list, sc) {
    return list.map(a => a.type === "SpreadElement" ? this.expr(a.argument, sc) : this.expr(a, sc)).join(", ");
  }
  expr(n, sc) {
    switch (n.type) {
      case "Literal":
        if (typeof n.value === "number") return this.num(n.value);
        if (typeof n.value === "string") return `str_(${JSON.stringify(n.value)})`;
        if (typeof n.value === "boolean") return n.value ? "true" : "false";
        if (n.value === null && !n.regex) return "NUL_";
        fail(n, "literal " + n.raw);
      case "Identifier": return this.ident(n, sc);
      case "ThisExpression": return "self";
      case "ParenthesizedExpression": return `(${this.expr(n.expression, sc)})`;
      case "ArrayExpression": {
        if (!n.elements.length) return "List<num>::empty()";
        if (n.elements.some(e => e.type === "SpreadElement"))
          return `concat_(${n.elements.map(e => e.type === "SpreadElement" ? this.expr(e.argument, sc) : `mk_(${this.expr(e, sc)})`).join(", ")})`;
        return `mk_(${n.elements.map(e => this.expr(e, sc)).join(", ")})`; }
      case "ObjectExpression": {
        let s = "Obj()";
        for (const p of n.properties) {
          if (p.type === "SpreadElement") { if (s !== "Obj()") fail(n, "spread after keys"); s = `Obj(${this.expr(p.argument, sc)})`; continue; }
          if (p.computed) fail(n, "computed key");
          const key = p.key.name ?? p.key.value;
          let k = this.kindOf(p.value, sc); k = k === "bool" ? "num" : k === "l?" ? "lnum" : k;
          if (k === "fn" || k === "obj" || k === "env") fail(n, "object/function-valued key " + key);
          if (!this.objKeys.has(key)) this.objKeys.set(key, k || this.objKeysAll.get(key) || "num");
          const fk = this.objKeys.get(key);
          if (k && fk !== k) fail(n, `key ${key} is ${fk} elsewhere and ${k} here`);
          s += `.k_${cname(key)}(${this.expr(p.value, sc)})`;
        }
        return s; }
      case "NewExpression":
        if (n.callee.name === "Float32Array") return `f32_(${this.args(n.arguments, sc)})`;
        fail(n, "new " + (n.callee.name || "?"));
      case "UnaryExpression":
        if (n.operator === "!") return `!${this.cond(n.argument, sc)}`;
        if (n.operator === "-" || n.operator === "+") return `(${n.operator}${this.expr(n.argument, sc)})`;
        if (n.operator === "~") return `bnot_(${this.expr(n.argument, sc)})`;
        fail(n, "unary " + n.operator);
      case "UpdateExpression": return n.prefix ? `${n.operator}${this.expr(n.argument, sc)}` : `${this.expr(n.argument, sc)}${n.operator}`;
      case "BinaryExpression": {
        const op = n.operator, R = n.right, Lf = n.left;
        const isNull = x => (x.type === "Literal" && x.value === null) || (x.type === "Identifier" && x.name === "undefined");
        if (["==", "===", "!=", "!=="].includes(op) && (isNull(R) || isNull(Lf))) {
          const other = this.expr(isNull(R) ? Lf : R, sc);
          return (op[0] === "!" ? "" : "!") + `def_(${other})`; }
        const a = this.expr(Lf, sc), b = this.expr(R, sc);
        if (op === "===" || op === "==") return `(${a} == ${b})`;
        if (op === "!==" || op === "!=") return `(${a} != ${b})`;
        if (op === "%") return `mod_(${a}, ${b})`;
        if (op === "**") return `fpow(${a}, ${b})`;
        if (op === "|" && R.type === "Literal" && R.value === 0) return `trunc_(${a})`;
        if (["|", "&", "^", "<<", ">>", ">>>"].includes(op))
          return `bit_(${a}, ${JSON.stringify(op)}[0], ${b})`;
        if (["+", "-", "*", "/", "<", ">", "<=", ">="].includes(op)) {
          /* a string built by + is only ever a seed here: Str + Str folds the two hashes together */
          return `(${a} ${op} ${b})`; }
        fail(n, "binary " + op); }
      case "LogicalExpression": {
        if (n.operator === "??") return `nn_(${this.expr(n.left, sc)}, [&]{ return ${this.expr(n.right, sc)}; })`;
        if (this.isBoolish(n.left) && this.isBoolish(n.right)) return `(${this.expr(n.left, sc)} ${n.operator} ${this.expr(n.right, sc)})`;
        if (n.operator === "||") return `or_(${this.expr(n.left, sc)}, [&]{ return ${this.expr(n.right, sc)}; })`;
        return `and_(${this.cond(n.left, sc)}, [&]{ return ${this.expr(n.right, sc)}; })`; }
      case "ConditionalExpression": {
        const isNull = x => (x.type === "Literal" && x.value === null) || (x.type === "Identifier" && x.name === "undefined");
        let a = this.expr(n.consequent, sc), b = this.expr(n.alternate, sc);
        const ka = this.ctype(this.kindOf(n.consequent, sc)), kb = this.ctype(this.kindOf(n.alternate, sc));
        if (isNull(n.alternate) && ka) b = `${ka}(NUL_)`;
        if (isNull(n.consequent) && kb) a = `${kb}(NUL_)`;
        return `(${this.cond(n.test, sc)} ? ${a} : ${b})`; }
      case "AssignmentExpression": {
        const l = this.expr(n.left, sc), r = this.expr(n.right, sc);
        if (n.operator === "%=") return `(${l} = mod_(${l}, ${r}))`;
        if (n.operator === "**=") return `(${l} = fpow(${l}, ${r}))`;
        if (n.operator === "||=" || n.operator === "??=" || n.operator === "&&=") fail(n, n.operator);
        if (["|=", "&=", "^=", "<<=", ">>=", ">>>="].includes(n.operator)) return `(${l} = bit_(${l}, ${JSON.stringify(n.operator)}[0], ${r}))`;
        return `(${l} ${n.operator} ${r})`; }
      case "SequenceExpression": return `(${n.expressions.map(e => this.expr(e, sc)).join(", ")})`;
      case "MemberExpression": return this.member(n, sc);
      case "CallExpression": return this.call(n, sc);
      case "ArrowFunctionExpression": case "FunctionExpression": return this.lambda(n, sc);
      case "SpreadElement": return this.expr(n.argument, sc);
    }
    fail(n, "expression " + n.type);
  }
  member(n, sc) {
    const o = n.object;
    if (o.type === "Identifier" && o.name === "Math" && !sc.get("Math")) {
      const c = { PI: "PI_", E: "M_E", SQRT2: "M_SQRT2", LN2: "M_LN2" }[n.property.name];
      if (c) return c; fail(n, "Math." + n.property.name); }
    if (o.type === "Identifier" && o.name === "SP" && !sc.get("SP")) {
      const id = n.computed ? this.expr(n.property, sc) : `str_(${JSON.stringify(n.property.name)})`;
      return `SP_(${id})`; }
    if (o.type === "Identifier" && o.name === "Number") fail(n, "Number.*");
    const obj = this.expr(o, sc);
    if (n.computed) return `${obj}[${this.expr(n.property, sc)}]`;
    if (n.property.name === "length") return `len_(${obj})`;
    return `${obj}.${cname(n.property.name)}`;
  }
  call(n, sc) {
    const c = n.callee;
    if (c.type === "MemberExpression" && !c.computed) {
      const m = c.property.name;
      if (c.object.type === "Identifier" && c.object.name === "Math" && !sc.get("Math")) {
        if (!MATH[m]) fail(n, "Math." + m);
        return `${MATH[m]}(${this.args(n.arguments, sc)})`; }
      if (c.object.type === "Identifier" && c.object.name === "Number" && m === "isFinite") return `isfin_(${this.args(n.arguments, sc)})`;
      /* SP.x.gen(e): one voice borrowing another's phrase */
      if ((m === "gen" || m === "act") && c.object.type === "MemberExpression" && c.object.object.type === "Identifier"
          && c.object.object.name === "SP" && !c.object.computed) {
        const id = c.object.property.name;
        if (m === "gen") { this.needGen(id); return `gen_${id}(${this.args(n.arguments, sc) || "Env()"}, SP_(str_(${JSON.stringify(id)})))`; }
        return `act_of_(str_(${JSON.stringify(id)}), ${this.args(n.arguments, sc)})`; }
      if (m === "gen" && c.object.type === "ThisExpression") fail(n, "this.gen");
      const ok = ["gen", "push", "includes", "slice", "subarray", "set", "fill", "map", "forEach", "indexOf", "concat", "reverse",
        "some", "every", "filter", "sort", "pop", "shift"];
      if (!ok.includes(m)) fail(n, "method ." + m);
      return `${this.expr(c.object, sc)}.${m}(${this.args(n.arguments, sc)})`;
    }
    return `${this.expr(c, sc)}(${this.args(n.arguments, sc)})`;
  }
  params(fn, sc, inner, forLambda) {
    /* returns {decl: [...], prologue: [...]} and registers the names in `inner` */
    const decl = [], pro = [], tparams = [], lam = [];
    fn.params.forEach((p, i) => {
      if (p.type === "RestElement") fail(p, "rest parameter");
      const id = p.type === "AssignmentPattern" ? p.left : p;
      if (id.type !== "Identifier") fail(p, "pattern parameter");
      const dk = p.type === "AssignmentPattern" ? this.kindOf(p.right, sc) : null;
      const dt = this.ctype(dk === "l?" ? "lnum" : dk) || "num";
      inner.set(id.name, { kind: dk && dk !== "l?" ? dk : null });
      const nm = cname(id.name);
      if (forLambda) {
        /* a closure may be called with fewer or more arguments than it names */
        if (p.type === "AssignmentPattern") lam.push([nm, i, p.right]);
        else lam.push([nm, i, null]);
      } else {
        tparams.push(`class T${i} = ${dt}`);
        decl.push(`T${i} ${nm} = undef_<T${i}>()`);
      }
      if (p.type === "AssignmentPattern" && !forLambda) pro.push([nm, p.right]);
    });
    return { decl, pro, tparams, lam };
  }
  lambda(fn, sc) {
    const inner = new Scope(sc);
    const { lam } = this.params(fn, sc, inner, true);
    const decl = [lam.length ? "auto... a_" : "auto..."];
    const rk = this.ctype(this.fnRetKind(fn, sc));
    inner.retType = rk; inner.fnBody = fn.body;
    const ret = rk === "Buf" ? " -> Buf" : "";
    let body;
    const proS = lam.map(([nm, i, d]) => d ? `auto ${nm} = argd_<${i}>([&]{ return ${this.expr(d, inner)}; }, a_...);`
      : `auto ${nm} = arg_<${i}>(a_...);`).join(" ");
    if (fn.body.type === "BlockStatement") body = `{ ${proS} ${this.block(fn.body, inner, true)} }`;
    else body = `{ ${proS} return ${this.expr(fn.body, inner)}; }`;
    return `[&](${decl.join(", ")})${ret} ${body}`;
  }

  /* ----------------------------------------------------- statements ---- */
  block(n, sc, bare) {
    const inner = bare ? sc : new Scope(sc);
    const s = n.body.map(st => this.stmt(st, inner)).join("\n");
    return bare ? s : `{\n${s}\n}`;
  }
  declare(d, sc, fnBody) {
    if (d.id.type === "ArrayPattern") {
      const t = `t${this.tmp++}_`;
      let s = `auto ${t} = ${this.expr(d.init, sc)};`;
      const ek = this.kindOf(d.init, sc);
      d.id.elements.forEach((el, i) => { if (!el) return;
        if (el.type !== "Identifier") fail(d, "nested pattern");
        s += ` auto ${cname(el.name)} = ${t}[${i}.0];`;
        sc.set(el.name, { kind: ek && ek[0] === "l" && ek !== "l?" ? ek.slice(1) : null }); });
      return s;
    }
    if (d.id.type === "ObjectPattern") {
      const t = `t${this.tmp++}_`;
      let s = `auto ${t} = ${this.expr(d.init, sc)};`;
      for (const p of d.id.properties) { if (p.type !== "Property" || p.value.type !== "Identifier") fail(d, "object pattern");
        s += ` auto ${cname(p.value.name)} = ${t}.${cname(p.key.name)};`; sc.set(p.value.name, { kind: this.objKeys.get(p.key.name) || null }); }
      return s;
    }
    const name = d.id.name, nm = cname(name);
    const isNull = x => !x || (x.type === "Literal" && x.value === null) || (x.type === "Identifier" && x.name === "undefined");
    let k = this.kindOf(d.init, sc);
    if (isNull(d.init)) {
      /* uninitialised: the first assignment says what it is */
      let found = null;
      const walk = x => { if (!x || found || typeof x.type !== "string") return;
        if (x.type === "AssignmentExpression" && x.left.type === "Identifier" && x.left.name === name) { found = this.kindOf(x.right, sc); }
        for (const kk in x) { const v = x[kk]; if (Array.isArray(v)) v.forEach(walk); else if (v && typeof v.type === "string") walk(v); } };
      walk(fnBody);
      const ct = this.ctype(found) || "num";
      sc.set(name, { kind: found || "num" });
      return `${ct} ${nm} = undef_<${ct}>();`;
    }
    if (k === "l?") {
      k = this.pushKind(name, fnBody, sc);
      sc.set(name, { kind: k });
      return `${this.ctype(k)} ${nm} = ${this.ctype(k)}::empty();`;
    }
    const isFn = d.init.type === "ArrowFunctionExpression" || d.init.type === "FunctionExpression";
    const ret = isFn ? this.fnRetKind(d.init, sc) : null;
    /* a closure may call itself: declare the name first only if it does not (C++ lambdas cannot recurse by auto) */
    const init = this.expr(d.init, sc);
    sc.set(name, { kind: k, ret });
    return `auto ${nm} = ${init};`;
  }
  stmt(n, sc) {
    switch (n.type) {
      case "VariableDeclaration": return n.declarations.map(d => this.declare(d, sc, sc.fnBody)).join(" ");
      case "ExpressionStatement": return this.expr(n.expression, sc) + ";";
      case "ReturnStatement": {
        if (!n.argument) return "return;";
        const want = sc.retType;
        let e = this.expr(n.argument, sc);
        if (want === "Buf" && this.kindOf(n.argument, sc) !== "buf") e = `Buf(${e})`;
        return `return ${e};`; }
      case "IfStatement":
        return `if (${this.cond(n.test, sc)}) ${this.sub(n.consequent, sc)}` + (n.alternate ? ` else ${this.sub(n.alternate, sc)}` : "");
      case "ForStatement": {
        const inner = new Scope(sc);
        const init = n.init ? (n.init.type === "VariableDeclaration" ? this.stmt(n.init, inner) : this.expr(n.init, inner) + ";") : "";
        const test = n.test ? this.cond(n.test, inner) : "";
        const upd = n.update ? this.expr(n.update, inner) : "";
        return `{ ${init} for (; ${test}; ${upd}) ${this.sub(n.body, inner)} }`; }
      case "ForOfStatement": {
        const inner = new Scope(sc);
        const d = n.left.declarations[0].id, t = `t${this.tmp++}_`;
        const ek = this.kindOf(n.right, sc), el = ek && ek[0] === "l" && ek !== "l?" ? ek.slice(1) : null;
        let head = "";
        if (d.type === "Identifier") { inner.set(d.name, { kind: el }); head = `auto ${cname(d.name)} = ${t};`; }
        else if (d.type === "ArrayPattern") d.elements.forEach((e2, i) => { inner.set(e2.name, { kind: el && el[0] === "l" ? el.slice(1) : null });
          head += `auto ${cname(e2.name)} = ${t}[${i}.0]; `; });
        else fail(n, "for-of pattern");
        return `for (auto ${t} : ${this.expr(n.right, sc)}) { ${head} ${this.sub(n.body, inner)} }`; }
      case "WhileStatement": return `while (${this.cond(n.test, sc)}) ${this.sub(n.body, sc)}`;
      case "DoWhileStatement": return `do ${this.sub(n.body, sc)} while (${this.cond(n.test, sc)});`;
      case "BlockStatement": return this.block(n, sc);
      case "ContinueStatement": if (n.label) fail(n, "label"); return "continue;";
      case "BreakStatement": if (n.label) fail(n, "label"); return "break;";
      case "EmptyStatement": return ";";
      case "TryStatement": return this.block(n.block, sc);
      case "SwitchStatement": {
        /* no fall-through in this dialect: every case returns or breaks, so it is an if-chain */
        const t = `t${this.tmp++}_`; let s = `{ auto ${t} = ${this.expr(n.discriminant, sc)}; `, tests = [], first = true, dflt = null;
        for (const c of n.cases) {
          if (c.test) tests.push(`${t} == ${this.expr(c.test, sc)}`);
          if (!c.consequent.length) continue;
          const last = c.consequent[c.consequent.length - 1];
          if (last.type !== "ReturnStatement" && last.type !== "BreakStatement") fail(c, "switch fall-through");
          const inner = new Scope(sc);
          const body = c.consequent.filter(x => x.type !== "BreakStatement").map(x => this.stmt(x, inner)).join("\n");
          if (!c.test) { dflt = body; tests = []; continue; }
          s += `${first ? "" : "else "}if (${tests.join(" || ")}) { ${body} } `; first = false; tests = [];
        }
        if (dflt != null) s += first ? `{ ${dflt} }` : `else { ${dflt} }`;
        return s + " }"; }
      case "FunctionDeclaration": {
        const ret = this.fnRetKind(n, sc);
        const code = this.lambda(n, sc);
        sc.set(n.id.name, { kind: "fn", ret });
        return `auto ${cname(n.id.name)} = ${code};`; }
    }
    fail(n, "statement " + n.type);
  }
  sub(n, sc) { return n.type === "BlockStatement" ? this.block(n, sc) : `{ ${this.stmt(n, new Scope(sc))} }`; }

  /* ------------------------------------------------------ functions ---- */
  need(name) { if (!this.helpers.has(name) && !this.pending.includes(name)) this.pending.push(name); }
  needGen() {}   /* overridden by the driver: a voice that borrows another voice */
  /* a top-level helper -> a C++ function template */
  helper(name) {
    const fn = this.top.get(name).node;
    const root = new Scope(null); root.deps = new Set(); root.fnBody = fn.body;
    const { decl, pro, tparams } = this.params(fn, root, root, false);
    const rk = this.ctype(this.retKind(name));
    root.retType = rk;
    const proS = pro.map(([nm, d]) => `if (!def_(${nm})) ${nm} = ${this.expr(d, root)};`).join(" ");
    const body = fn.body.type === "BlockStatement" ? this.block(fn.body, root, true) : `return ${this.expr(fn.body, root)};`;
    const tp = tparams.length ? `template<${tparams.join(", ")}> ` : "";
    const code = `${tp}static ${rk || "auto"} ${cname(name)}(${decl.join(", ")}) {\n${proS}\n${body}\n}\n`;
    return { code, deps: root.deps };
  }
  /* a species gen(e) or act(e) -> a plain function */
  method(fn, cppName, retType) {
    const root = new Scope(null); root.deps = new Set(); root.fnBody = fn.body; root.retType = retType;
    const p = fn.params[0];
    let en = "e_";
    if (p) { if (p.type !== "Identifier") fail(p, "gen parameter"); en = cname(p.name); root.set(p.name, { kind: "env" }); }
    const body = fn.body.type === "BlockStatement" ? this.block(fn.body, root, true) : `return ${this.expr(fn.body, root)};`;
    const self = retType === "Buf" ? ", Sp& self" : "";
    return { code: `static ${retType} ${cppName}(const Env& ${en}${self}) {\n${body}\n}\n`, deps: root.deps };
  }
  /* transpile every helper that has been asked for; failures are returned, not thrown */
  drain() {
    const failed = [];
    while (this.pending.length) {
      const name = this.pending.shift();
      if (this.helpers.has(name)) continue;
      this.helpers.set(name, { code: null, deps: new Set() });   /* cycle guard */
      try { this.helpers.set(name, this.helper(name)); }
      catch (err) { if (!(err instanceof Unsupported)) throw err; this.helpers.set(name, { code: null, deps: new Set(), err: err.message }); failed.push(name); }
    }
    return failed;
  }
  /* helpers in dependency order */
  ordered(names) {
    const out = [], seen = new Set();
    const visit = nm => { if (seen.has(nm)) return; seen.add(nm);
      const h = this.helpers.get(nm); if (!h) return;
      for (const d of h.deps) visit(d);
      out.push(nm); };
    for (const nm of names) visit(nm);
    return out;
  }
}
class Scope {
  constructor(parent) { this.parent = parent; this.vars = new Map();
    if (parent) { this.fnBody = parent.fnBody; this.retType = parent.retType; } }
  get(n) { for (let s = this; s; s = s.parent) if (s.vars.has(n)) return s.vars.get(n); return null; }
  set(n, v) { this.vars.set(n, v); }
  dep(n) { let s = this; while (s.parent) s = s.parent; if (s.deps) s.deps.add(n); }
}
module.exports = { Transpiler, Unsupported, cname, NATIVES };
