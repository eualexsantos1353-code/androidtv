// etapa-95: what a Nuvio plugin expects around it (a browser's / React Native's globals), written over the three natives
// the Lumen gives each run: __log(text), __now() (ms), __fetch(method, url, headerLines, body) -> {status,url,headers,text,bytes} | null.
// Kept as a source here; src/core/ext_env.h holds it as a C string (tools/js2c.py).
(function (g) {
  'use strict';
  g.global = g; g.self = g; g.window = g;
  const show = a => a.map(x => typeof x === 'string' ? x : (() => { try { return JSON.stringify(x); } catch (e) { return String(x); } })()).join(' ');
  g.console = { log: (...a) => __log(show(a)), info: (...a) => __log(show(a)), debug: (...a) => __log(show(a)), warn: (...a) => __log('warn: ' + show(a)), error: (...a) => __log('error: ' + show(a)), trace: () => {} };

  // timers: kept in a list; the Lumen's loop runs the earliest when no job is waiting
  let tid = 1; const T = [];
  g.setTimeout = (f, ms, ...a) => { const id = tid++; T.push({ id, at: __now() + (+ms || 0), f, a }); return id; };
  g.setInterval = (f, ms, ...a) => { const id = tid++; const every = Math.max(+ms || 0, 10); const run = () => { f(...a); T.push({ id, at: __now() + every, f: run, a: [] }); }; T.push({ id, at: __now() + every, f: run, a: [] }); return id; };
  g.clearTimeout = g.clearInterval = id => { for (let i = T.length - 1; i >= 0; i--) if (T[i].id === id) T.splice(i, 1); };
  g.setImmediate = (f, ...a) => g.setTimeout(f, 0, ...a);
  g.queueMicrotask = f => Promise.resolve().then(f);
  g.__nextTimer = () => { if (!T.length) return -1; T.sort((x, y) => x.at - y.at); return T[0].at; };
  g.__runTimer = () => { const t = T.shift(); if (t && typeof t.f === 'function') t.f(...t.a); };
  g.performance = { now: () => __now() };

  // base64
  const B64 = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/';
  g.btoa = s => { s = String(s); let o = ''; for (let i = 0; i < s.length; i += 3) { const a = s.charCodeAt(i), b = s.charCodeAt(i + 1), c = s.charCodeAt(i + 2); if (a > 255 || b > 255 || c > 255) throw new Error('btoa: not Latin-1');
    o += B64[a >> 2] + B64[((a & 3) << 4) | (b >> 4 || 0)] + (i + 1 < s.length ? B64[((b & 15) << 2) | (c >> 6 || 0)] : '=') + (i + 2 < s.length ? B64[c & 63] : '='); } return o; };
  g.atob = s => { s = String(s).replace(/[\s=]/g, '').replace(/-/g, '+').replace(/_/g, '/'); let o = '', bits = 0, n = 0; for (const ch of s) { const v = B64.indexOf(ch); if (v < 0) continue; bits = (bits << 6) | v; n += 6; if (n >= 8) { n -= 8; o += String.fromCharCode((bits >> n) & 255); } } return o; };

  // UTF-8
  class TextEncoder { get encoding() { return 'utf-8'; } encode(s = '') { s = String(s); const out = []; for (let i = 0; i < s.length; i++) { let c = s.codePointAt(i); if (c > 0xffff) i++;
      if (c < 0x80) out.push(c); else if (c < 0x800) out.push(0xc0 | (c >> 6), 0x80 | (c & 63)); else if (c < 0x10000) out.push(0xe0 | (c >> 12), 0x80 | ((c >> 6) & 63), 0x80 | (c & 63));
      else out.push(0xf0 | (c >> 18), 0x80 | ((c >> 12) & 63), 0x80 | ((c >> 6) & 63), 0x80 | (c & 63)); } return new Uint8Array(out); } }
  class TextDecoder { constructor(label = 'utf-8') { this.encoding = String(label).toLowerCase(); } decode(b) { if (b == null) return ''; const u = b instanceof Uint8Array ? b : new Uint8Array(b.buffer ? b.buffer : b);
      if (this.encoding === 'latin1' || this.encoding === 'iso-8859-1') { let s = ''; for (const x of u) s += String.fromCharCode(x); return s; }
      let s = ''; for (let i = 0; i < u.length;) { const c = u[i++]; let cp;
        if (c < 0x80) cp = c; else if (c < 0xe0) cp = ((c & 31) << 6) | (u[i++] & 63); else if (c < 0xf0) { cp = ((c & 15) << 12) | ((u[i++] & 63) << 6) | (u[i++] & 63); } else { cp = ((c & 7) << 18) | ((u[i++] & 63) << 12) | ((u[i++] & 63) << 6) | (u[i++] & 63); }
        s += String.fromCodePoint(cp > 0x10ffff ? 0xfffd : cp); } return s; } }
  if (!g.TextEncoder) g.TextEncoder = TextEncoder; if (!g.TextDecoder) g.TextDecoder = TextDecoder;

  g.crypto = g.crypto || {};
  if (!g.crypto.getRandomValues) g.crypto.getRandomValues = a => { const max = Math.pow(2, 8 * (a.BYTES_PER_ELEMENT || 1)); for (let i = 0; i < a.length; i++) a[i] = Math.floor(Math.random() * max); return a; };
  if (!g.crypto.randomUUID) g.crypto.randomUUID = () => 'xxxxxxxx-xxxx-4xxx-yxxx-xxxxxxxxxxxx'.replace(/[xy]/g, c => { const r = Math.random() * 16 | 0; return (c === 'x' ? r : (r & 3 | 8)).toString(16); });

  // URLSearchParams / URL (what plugins use: parse, resolve a relative path, read and set the query)
  class URLSearchParams { constructor(init) { this._l = []; if (!init) return; if (typeof init === 'string') { init.replace(/^\?/, '').split('&').forEach(p => { if (!p) return; const i = p.indexOf('='); const d = x => { try { return decodeURIComponent(x.replace(/\+/g, ' ')); } catch (e) { return x; } }; this._l.push(i < 0 ? [d(p), ''] : [d(p.slice(0, i)), d(p.slice(i + 1))]); }); }
      else if (Array.isArray(init)) init.forEach(([k, v]) => this.append(k, v)); else if (typeof init === 'object') Object.keys(init).forEach(k => this.append(k, init[k])); }
    append(k, v) { this._l.push([String(k), String(v)]); } set(k, v) { this.delete(k); this.append(k, v); } get(k) { const e = this._l.find(x => x[0] === String(k)); return e ? e[1] : null; }
    getAll(k) { return this._l.filter(x => x[0] === String(k)).map(x => x[1]); } has(k) { return this._l.some(x => x[0] === String(k)); } delete(k) { this._l = this._l.filter(x => x[0] !== String(k)); }
    forEach(f) { this._l.forEach(([k, v]) => f(v, k, this)); } entries() { return this._l.map(x => [x[0], x[1]])[Symbol.iterator](); } keys() { return this._l.map(x => x[0])[Symbol.iterator](); } values() { return this._l.map(x => x[1])[Symbol.iterator](); }
    [Symbol.iterator]() { return this.entries(); } get size() { return this._l.length; }
    toString() { const e = s => encodeURIComponent(s).replace(/%20/g, '+'); return this._l.map(([k, v]) => e(k) + '=' + e(v)).join('&'); } }
  class URL { constructor(u, base) { u = String(u); let m = /^([a-zA-Z][a-zA-Z0-9+.-]*:)\/\/([^\/?#]*)([^?#]*)(\?[^#]*)?(#.*)?$/.exec(u);
      if (!m) { if (base === undefined) throw new TypeError('Invalid URL: ' + u); const b = new URL(String(base)); let path;
        if (u.startsWith('//')) return new URL(b.protocol + u); if (u.startsWith('?')) path = b.pathname + u; else if (u.startsWith('#')) path = b.pathname + b.search + u; else if (u.startsWith('/')) path = u; else path = b.pathname.replace(/[^\/]*$/, '') + u;
        const parts = []; const pq = /^([^?#]*)(.*)$/.exec(path); pq[1].split('/').forEach((p, i, a) => { if (p === '..') { if (parts.length > 1) parts.pop(); } else if (p !== '.' || i === a.length - 1) parts.push(p === '.' ? '' : p); });
        m = /^([a-zA-Z][a-zA-Z0-9+.-]*:)\/\/([^\/?#]*)([^?#]*)(\?[^#]*)?(#.*)?$/.exec(b.protocol + '//' + b.host + parts.join('/') + pq[2]); }
      this.protocol = m[1].toLowerCase(); const hp = m[2].replace(/^.*@/, ''); this.username = ''; this.password = ''; const hm = /^(\[[^\]]+\]|[^:]*)(?::(\d+))?$/.exec(hp) || [hp, hp, ''];
      this.hostname = hm[1].toLowerCase(); this.port = hm[2] || ''; this.pathname = m[3] || '/'; this._q = new URLSearchParams(m[4] || ''); this.hash = m[5] || ''; }
    get host() { return this.hostname + (this.port ? ':' + this.port : ''); } set host(h) { const p = h.split(':'); this.hostname = p[0]; this.port = p[1] || ''; }
    get origin() { return this.protocol + '//' + this.host; } get searchParams() { return this._q; } get search() { const s = this._q.toString(); return s ? '?' + s : ''; } set search(s) { this._q = new URLSearchParams(String(s)); }
    get href() { return this.origin + this.pathname + this.search + this.hash; } set href(h) { const n = new URL(h); Object.assign(this, n); this._q = n._q; } toString() { return this.href; } toJSON() { return this.href; } }
  g.URL = URL; g.URLSearchParams = URLSearchParams;

  class Headers { constructor(h) { this._m = {}; if (!h) return; if (h instanceof Headers) h.forEach((v, k) => this.append(k, v)); else if (Array.isArray(h)) h.forEach(([k, v]) => this.append(k, v)); else Object.keys(h).forEach(k => this.append(k, h[k])); }
    append(k, v) { k = String(k).toLowerCase(); this._m[k] = this._m[k] !== undefined ? this._m[k] + ', ' + v : String(v); } set(k, v) { this._m[String(k).toLowerCase()] = String(v); }
    get(k) { const v = this._m[String(k).toLowerCase()]; return v === undefined ? null : v; } has(k) { return String(k).toLowerCase() in this._m; } delete(k) { delete this._m[String(k).toLowerCase()]; }
    forEach(f) { for (const k in this._m) f(this._m[k], k, this); } entries() { return Object.entries(this._m)[Symbol.iterator](); } keys() { return Object.keys(this._m)[Symbol.iterator](); } values() { return Object.values(this._m)[Symbol.iterator](); } [Symbol.iterator]() { return this.entries(); } }
  class Response { constructor(r) { r = r || {}; this.status = r.status | 0; this.ok = this.status >= 200 && this.status < 300; this.statusText = ''; this.url = r.url || ''; this.redirected = false; this.type = 'basic'; this.headers = new Headers(); this.bodyUsed = false;
      String(r.headers || '').split(/\r?\n/).forEach(l => { const i = l.indexOf(':'); if (i > 0 && !/^HTTP\//.test(l)) this.headers.append(l.slice(0, i).trim(), l.slice(i + 1).trim()); }); this._t = r.text || ''; this._b = r.bytes; }
    text() { this.bodyUsed = true; return Promise.resolve(this._t); } json() { this.bodyUsed = true; return new Promise((ok, no) => { try { ok(JSON.parse(this._t)); } catch (e) { no(e); } }); }
    arrayBuffer() { this.bodyUsed = true; return Promise.resolve(this._b || new ArrayBuffer(0)); } blob() { return this.arrayBuffer(); } clone() { const c = new Response({ status: this.status, url: this.url, text: this._t, bytes: this._b }); c.headers = new Headers(this.headers); return c; } }
  class AbortController { constructor() { this.signal = { aborted: false, reason: undefined, onabort: null, addEventListener() {}, removeEventListener() {}, throwIfAborted() {} }; } abort(r) { this.signal.aborted = true; this.signal.reason = r; } }
  g.Headers = Headers; g.Response = Response; g.AbortController = AbortController; g.AbortSignal = { timeout: () => new AbortController().signal };
  g.fetch = (input, init) => new Promise((ok, no) => { try { init = init || {};
      const url = typeof input === 'string' ? input : input && input.url ? input.url : String(input); const h = new Headers(init.headers || (input && input.headers) || {});
      let body = init.body; if (body != null && typeof body !== 'string') { if (body instanceof URLSearchParams) { body = body.toString(); if (!h.has('content-type')) h.set('content-type', 'application/x-www-form-urlencoded;charset=UTF-8'); }
        else if (body instanceof ArrayBuffer || ArrayBuffer.isView(body)) { const u = new Uint8Array(body.buffer ? body.buffer : body); let s = ''; for (const x of u) s += String.fromCharCode(x); body = s; } else body = JSON.stringify(body); }
      let hs = ''; h.forEach((v, k) => { hs += k + ': ' + v + '\n'; });
      const r = __fetch(String(init.method || 'GET').toUpperCase(), url, hs, body == null ? null : String(body));
      if (!r) { no(new TypeError('Network request failed')); return; } ok(new Response(r)); } catch (e) { no(e); } });

  // CommonJS around each plugin
  g.module = { exports: {} }; g.exports = g.module.exports;
  g.require = n => { throw new Error('module not available in Lumen: ' + n); };

  // a plugin's answer as Stremio streams (what the rest of the app reads): only http(s), at most 60
  g.__toStremio = (arr, prov) => { const out = []; (Array.isArray(arr) ? arr : []).forEach(s => { if (!s || typeof s.url !== 'string' || !/^https?:\/\//i.test(s.url) || out.length >= 60) return;
      const q = typeof s.quality === 'number' ? s.quality + 'p' : (s.quality ? String(s.quality) : ''); const o = { name: prov + (q ? '\n' + q : ''), title: [s.title || s.name || '', s.size ? String(s.size) : ''].filter(Boolean).join('\n'), url: s.url };
      if (s.headers && typeof s.headers === 'object') { const rq = {}; Object.keys(s.headers).forEach(k => { if (typeof s.headers[k] === 'string' || typeof s.headers[k] === 'number') rq[k] = String(s.headers[k]); }); o.behaviorHints = { notWebReady: true, proxyHeaders: { request: rq } }; }
      out.push(o); }); return JSON.stringify({ streams: out }); };
})(globalThis);
