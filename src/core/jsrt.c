#include "core/jsrt.h"
#include "core/net.h"
#include "quickjs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "core/ext_env.h"

/* limits of one run: its memory, its stack, its requests */
#define JS_MEM (48u << 20)
#define JS_STACK (1u << 20)
#define MAX_FETCH 80

typedef struct { double deadline; int fetches; char plugin[96]; } Run;
static double now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000.0 + t.tv_nsec / 1e6; }
static int interrupt(JSContext *cx, void *ud) { (void)cx; Run *r = ud; return now_ms() > r->deadline; } /* past its time: the engine stops it */

static JSValue n_log(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  (void)this_val; Run *r = JS_GetContextOpaque(ctx); if (argc < 1) return JS_UNDEFINED;
  const char *s = JS_ToCString(ctx, argv[0]); if (s) { fprintf(stderr, "[ext:%s] %.300s\n", r ? r->plugin : "?", s); JS_FreeCString(ctx, s); } return JS_UNDEFINED; }
static JSValue n_now(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  (void)this_val; (void)argc; (void)argv; struct timespec t; clock_gettime(CLOCK_REALTIME, &t); return JS_NewFloat64(ctx, t.tv_sec * 1000.0 + t.tv_nsec / 1e6); }
/* __fetch(method, url, headerLines, body|null) -> {status, url, headers, text, bytes} | null */
static JSValue n_fetch(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  (void)this_val; Run *r = JS_GetContextOpaque(ctx); if (argc < 2 || !r) return JS_NULL;
  if (++r->fetches > MAX_FETCH) { fprintf(stderr, "[ext:%s] too many requests\n", r->plugin); return JS_NULL; }
  double left = r->deadline - now_ms(); if (left < 500) return JS_NULL;
  const char *m = JS_ToCString(ctx, argv[0]), *u = JS_ToCString(ctx, argv[1]), *h = argc > 2 && JS_IsString(argv[2]) ? JS_ToCString(ctx, argv[2]) : NULL;
  size_t bl = 0; const char *b = argc > 3 && JS_IsString(argv[3]) ? JS_ToCStringLen(ctx, &bl, argv[3]) : NULL;
  JSValue res = JS_NULL;
  if (m && u) { int st = 0; size_t len = 0; char *rh = NULL, fin[4096]; int tmo = left > 15000 ? 15000 : (int)left;
    unsigned char *body = net_fetch_ex(m, u, h, b, bl, 5u << 20, tmo, &st, &len, &rh, fin, sizeof fin);
    if (st > 0) { res = JS_NewObject(ctx); JS_SetPropertyStr(ctx, res, "status", JS_NewInt32(ctx, st)); JS_SetPropertyStr(ctx, res, "url", JS_NewString(ctx, fin));
      JS_SetPropertyStr(ctx, res, "headers", JS_NewString(ctx, rh ? rh : "")); JS_SetPropertyStr(ctx, res, "text", JS_NewStringLen(ctx, body ? (const char *)body : "", body ? len : 0));
      JS_SetPropertyStr(ctx, res, "bytes", JS_NewArrayBufferCopy(ctx, body ? body : (const unsigned char *)"", body ? len : 0)); }
    free(body); free(rh); }
  if (m) JS_FreeCString(ctx, m); if (u) JS_FreeCString(ctx, u); if (h) JS_FreeCString(ctx, h); if (b) JS_FreeCString(ctx, b);
  return res; }

static void err_of(JSContext *ctx, char *err, size_t cap) {
  JSValue e = JS_GetException(ctx); const char *s = JS_ToCString(ctx, e); snprintf(err, cap, "%s", s ? s : "exception");
  if (s) JS_FreeCString(ctx, s); JS_FreeValue(ctx, e); }

int jsrt_get_streams(const char *code, size_t len, const char *plugin, const char *tmdbId, const char *mediaType, int season, int episode,
                     int timeoutMs, char **outJson, char *err, size_t errCap) {
  *outJson = NULL; if (err && errCap) err[0] = 0;
  JSRuntime *rt = JS_NewRuntime(); if (!rt) { snprintf(err, errCap, "no engine"); return 0; }
  Run R; memset(&R, 0, sizeof R); R.deadline = now_ms() + timeoutMs; snprintf(R.plugin, sizeof R.plugin, "%s", plugin ? plugin : "?");
  JS_SetMemoryLimit(rt, JS_MEM); JS_SetMaxStackSize(rt, JS_STACK); JS_SetInterruptHandler(rt, interrupt, &R);
  JSContext *ctx = JS_NewContext(rt); if (!ctx) { JS_FreeRuntime(rt); snprintf(err, errCap, "no context"); return 0; }
  JS_SetContextOpaque(ctx, &R);
  JSValue g = JS_GetGlobalObject(ctx);
  JS_SetPropertyStr(ctx, g, "__log", JS_NewCFunction(ctx, n_log, "__log", 1));
  JS_SetPropertyStr(ctx, g, "__now", JS_NewCFunction(ctx, n_now, "__now", 0));
  JS_SetPropertyStr(ctx, g, "__fetch", JS_NewCFunction(ctx, n_fetch, "__fetch", 4));
  int ok = 0;
  JSValue v = JS_Eval(ctx, EXT_ENV_JS, strlen(EXT_ENV_JS), "<lumen-env>", JS_EVAL_TYPE_GLOBAL);
  if (JS_IsException(v)) { err_of(ctx, err, errCap); goto out; } JS_FreeValue(ctx, v);
  /* the plugin, as a script (CommonJS: module.exports; some also set globalThis.getStreams) */
  v = JS_Eval(ctx, code, len, plugin ? plugin : "plugin.js", JS_EVAL_TYPE_GLOBAL);
  if (JS_IsException(v)) { err_of(ctx, err, errCap); goto out; } JS_FreeValue(ctx, v);
  { char call[600]; char se[16] = "null", ep[16] = "null"; if (season > 0) snprintf(se, sizeof se, "%d", season); if (episode > 0) snprintf(ep, sizeof ep, "%d", episode);
    char id[64]; size_t k = 0; for (const char *p = tmdbId; *p && k + 1 < sizeof id; p++) if ((*p >= '0' && *p <= '9') || (*p >= 'a' && *p <= 'z')) id[k++] = *p; id[k] = 0;
    snprintf(call, sizeof call,
      "globalThis.__done=false;globalThis.__out=null;globalThis.__err=null;"
      "(function(){var f=(module&&module.exports&&module.exports.getStreams)||globalThis.getStreams||(typeof getStreams==='function'?getStreams:null);"
      "if(typeof f!=='function'){__err='no getStreams';__done=true;return;}"
      "Promise.resolve().then(function(){return f('%s','%s',%s,%s);}).then(function(r){__out=r;__done=true;},function(e){__err=String(e&&e.stack||e);__done=true;});})();",
      id, !strcmp(mediaType, "movie") ? "movie" : "tv", se, ep);
    v = JS_Eval(ctx, call, strlen(call), "<lumen-call>", JS_EVAL_TYPE_GLOBAL); if (JS_IsException(v)) { err_of(ctx, err, errCap); goto out; } JS_FreeValue(ctx, v); }
  /* the loop: the promise's jobs, then the timers, until it answers or its time is up */
  for (;;) {
    JSContext *c2; int pj; while ((pj = JS_ExecutePendingJob(rt, &c2)) > 0) {}
    if (pj < 0) { err_of(c2 ? c2 : ctx, err, errCap); goto out; }
    JSValue d = JS_GetPropertyStr(ctx, g, "__done"); int done = JS_ToBool(ctx, d); JS_FreeValue(ctx, d); if (done) break;
    if (now_ms() > R.deadline) { snprintf(err, errCap, "took longer than %d s", timeoutMs / 1000); goto out; }
    JSValue nt = JS_Eval(ctx, "__nextTimer()", 13, "<t>", JS_EVAL_TYPE_GLOBAL); double at = -1; JS_ToFloat64(ctx, &at, nt); JS_FreeValue(ctx, nt);
    if (at < 0) { snprintf(err, errCap, "never answered"); goto out; }
    { struct timespec t; clock_gettime(CLOCK_REALTIME, &t); double wall = t.tv_sec * 1000.0 + t.tv_nsec / 1e6, wait = at - wall, left = R.deadline - now_ms();
      if (wait > left) wait = left; if (wait > 0) usleep((useconds_t)(wait > 2000 ? 2000000 : wait * 1000)); if (at - wall > 2000) continue; }
    JSValue rv = JS_Eval(ctx, "__runTimer()", 12, "<t>", JS_EVAL_TYPE_GLOBAL); if (JS_IsException(rv)) { err_of(ctx, err, errCap); goto out; } JS_FreeValue(ctx, rv);
  }
  { JSValue e = JS_GetPropertyStr(ctx, g, "__err"); if (!JS_IsNull(e) && !JS_IsUndefined(e)) { const char *s = JS_ToCString(ctx, e); snprintf(err, errCap, "%s", s ? s : "error"); if (s) JS_FreeCString(ctx, s); JS_FreeValue(ctx, e); goto out; } JS_FreeValue(ctx, e); }
  { char conv[200]; char pn[96]; size_t k = 0; for (const char *p = R.plugin; *p && k + 1 < sizeof pn; p++) if (*p != '\'' && *p != '\\' && *p != '\n') pn[k++] = *p; pn[k] = 0;
    snprintf(conv, sizeof conv, "__toStremio(__out,'%s')", pn);
    JSValue s = JS_Eval(ctx, conv, strlen(conv), "<lumen-out>", JS_EVAL_TYPE_GLOBAL); if (JS_IsException(s)) { err_of(ctx, err, errCap); goto out; }
    const char *t = JS_ToCString(ctx, s); if (t) { *outJson = strdup(t); JS_FreeCString(ctx, t); ok = *outJson != NULL; } JS_FreeValue(ctx, s); }
out:
  JS_FreeValue(ctx, g); JS_FreeContext(ctx); JS_FreeRuntime(rt);
  return ok; }
