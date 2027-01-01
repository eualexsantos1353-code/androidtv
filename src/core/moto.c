#include "core/moto.h"
#include "core/app.h"
#include "core/best.h"
#include "core/i18n.h"
#include "core/json.h"
#include "core/store.h"
#include "platform/plat.h"
#include "screens/board.h"
#include "screens/player.h"
#include "ui/gfx.h"
#include "ui/img.h"
#include "cJSON.h"
#include <SDL2/SDL.h>
#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

int player_waiting(void);
#define FRESH 900      /* s: the phone writes at least every four minutes while the TV is on */
#define NQ 24
static cJSON *J; static time_t jAt; static long jSize; static double lookAt; static char *sigLast;
typedef struct { Item it; char vid[SB_VID], ep[256]; int s, e, again; double at; } Want;
static Want Q[NQ]; static int nq; static struct { int on, n, cap; unsigned tok; double t0; Stream *all; } F;
static struct { char vid[SB_VID]; double at; } asked[32]; static int nasked; /* written, not yet in the phone's list */
static struct { char vid[SB_VID]; int n; } redo[32]; static int nredo;

static const char *dir(void) { const char *d = plat_shared_dir(); return d && d[0] ? d : NULL; }
static const cJSON *list(void) { return js_arr(J, "itens"); }
static const cJSON *of(const char *vid) { const cJSON *e; if (vid && *vid) cJSON_ArrayForEach(e, list()) if (!strcmp(js_str(e, "vid", ""), vid)) return e; return NULL; }
int moto_on(void) { return J && jAt && time(NULL) - jAt < FRESH; }
static int waiting(const char *vid) { for (int i = 0; i < nq; i++) if (!strcmp(Q[i].vid, vid)) return 1; for (int i = 0; i < 32; i++) if (asked[i].at && !strcmp(asked[i].vid, vid)) return 1; return 0; }
int moto_state(const char *vid, int *pct) {
  if (pct) *pct = 0; if (!vid || !*vid) return MOTO_NONE; const cJSON *e = of(vid); if (!e) return waiting(vid) ? MOTO_ASKING : MOTO_NONE;
  const char *s = js_str(e, "st", ""); if (pct) *pct = (int)js_num(e, "p", 0); return !strcmp(s, "pronto") ? MOTO_READY : !strcmp(s, "baixando") ? MOTO_GETTING : !strcmp(s, "erro") ? MOTO_FAILED : waiting(vid) ? MOTO_ASKING : MOTO_QUEUED; }
int moto_stream(const char *vid, Stream *o) {
  const cJSON *e = moto_on() ? of(vid) : NULL; if (!e || strcmp(js_str(e, "st", ""), "pronto") || !js_str(e, "url", "")[0]) return 0;
  memset(o, 0, sizeof *o); snprintf(o->addon, sizeof o->addon, "Moto"); snprintf(o->name, sizeof o->name, "%s", T("On the Moto")); snprintf(o->title, sizeof o->title, "%s", js_str(e, "tit", ""));
  snprintf(o->url, sizeof o->url, "%s", js_str(e, "url", "")); snprintf(o->filename, sizeof o->filename, "%s", js_str(e, "arq", "")); snprintf(o->hash, sizeof o->hash, "%s", js_str(e, "hash", "")); o->size = js_num(e, "tam", 0); return 1; }
int moto_can(const Stream *s) {
  if (!s || s->p2p || (strncmp(s->url, "http://", 7) && strncmp(s->url, "https://", 8)) || !strcmp(s->addon, "Moto")) return 0;
  const char *h = strstr(s->url, "://") + 3; if (!strncmp(h, "127.", 4) || !strncmp(h, "localhost", 9)) return 0; /* (this TV's own servers) */
  char p[SB_URL_MAX]; snprintf(p, sizeof p, "%s", s->url); p[strcspn(p, "?#")] = 0; size_t l = strlen(p); for (char *c = p; *c; c++) if (*c >= 'A' && *c <= 'Z') *c += 32;
  return !(l > 5 && (!strcmp(p + l - 5, ".m3u8") || !strcmp(p + l - 4, ".mpd"))); } /* (a live-cut stream is not a file) */
void moto_label(const char *vid, char *out, size_t cap) {
  int p, s = moto_state(vid, &p); if (s == MOTO_GETTING) snprintf(out, cap, "%d%%", p); else snprintf(out, cap, "%s", T(s == MOTO_READY ? "On the Moto" : s == MOTO_QUEUED || s == MOTO_ASKING ? "In the Moto's queue" : "Keep on the Moto")); }

/* ---- what the TV asks ---- */
static void send_(cJSON *o) {
  static int n; const char *d = dir(); char p[1200], t[1200]; char *s = d ? cJSON_PrintUnformatted(o) : NULL; cJSON_Delete(o); if (!s) return;
  snprintf(p, sizeof p, "%s/pedidos", d); mkdir(p, 0770); snprintf(t, sizeof t, "%s/pedidos/.novo", d); snprintf(p, sizeof p, "%s/pedidos/%lld-%d.json", d, (long long)time(NULL), ++n);
  FILE *f = fopen(t, "w"); if (f) { int ok = fputs(s, f) >= 0; if (fclose(f)) ok = 0; if (!ok || rename(t, p)) { unlink(t); fprintf(stderr, "[moto] the request could not be written\n"); } } free(s); }
static void send_stream(const Want *w, const Stream *s) {
  cJSON *o = cJSON_CreateObject(); cJSON_AddStringToObject(o, "a", "baixa"); cJSON_AddStringToObject(o, "id", w->it.id); cJSON_AddStringToObject(o, "vid", w->vid); cJSON_AddStringToObject(o, "tipo", w->it.type); cJSON_AddStringToObject(o, "nome", w->it.name);
  cJSON_AddNumberToObject(o, "t", w->s); cJSON_AddNumberToObject(o, "e", w->e); cJSON_AddStringToObject(o, "ep", w->ep); cJSON_AddStringToObject(o, "poster", w->it.poster); char bg[512] = ""; Item b = w->it; sb_bg_mid(&b, bg, sizeof bg); cJSON_AddStringToObject(o, "arte", bg);
  cJSON_AddStringToObject(o, "url", s->url); cJSON_AddStringToObject(o, "hdrs", s->hdrs); cJSON_AddStringToObject(o, "arq", s->filename); cJSON_AddStringToObject(o, "tit", s->title[0] ? s->title : s->name); cJSON_AddStringToObject(o, "hash", s->hash); cJSON_AddNumberToObject(o, "tam", s->size); send_(o);
  int k = nasked++ % 32; snprintf(asked[k].vid, sizeof asked[k].vid, "%s", w->vid); asked[k].at = app_now(); fprintf(stderr, "[moto] asked: %s\n", w->vid); }
static int make(Want *w, const Item *it, const char *vid) { /* the episode's numbers and name from the show's list */
  memset(w, 0, sizeof *w); w->it = *it; snprintf(w->vid, sizeof w->vid, "%s", vid && *vid ? vid : it->id); w->s = w->e = -1; const cJSON *m = sb_meta_cached(it->type, it->id), *v;
  if (m) { if (!w->it.name[0] || it->ep) snprintf(w->it.name, sizeof w->it.name, "%s", js_str(m, "name", it->name)); if (!w->it.poster[0]) snprintf(w->it.poster, sizeof w->it.poster, "%s", js_str(m, "poster", ""));
    cJSON_ArrayForEach(v, js_arr(m, "videos")) if (!strcmp(js_str(v, "id", ""), w->vid)) { w->s = (int)js_num(v, "season", -1); w->e = (int)js_num(v, "episode", js_num(v, "number", -1)); snprintf(w->ep, sizeof w->ep, "%s", js_str(v, "name", js_str(v, "title", ""))); break; } }
  return w->vid[0] != 0; }
void moto_ask(const Item *it, const char *vid, const Stream *playing) {
  Want w; if (!make(&w, it, vid)) return; int s = moto_state(w.vid, NULL); if (s != MOTO_NONE && s != MOTO_FAILED) return;
  if (playing && moto_can(playing)) { send_stream(&w, playing); return; } if (nq < NQ) Q[nq++] = w; }
static int by_place(const void *a, const void *b) { const cJSON *x = *(const cJSON *const *)a, *y = *(const cJSON *const *)b; double d = js_num(x, "season", 0) * 1e5 + js_num(x, "episode", js_num(x, "number", 0)) - js_num(y, "season", 0) * 1e5 - js_num(y, "episode", js_num(y, "number", 0)); return d < 0 ? -1 : d > 0; }
static int out_already(const cJSON *v) { struct tm t; memset(&t, 0, sizeof t); const char *r = js_str(v, "released", ""); if (sscanf(r, "%d-%d-%d", &t.tm_year, &t.tm_mon, &t.tm_mday) != 3) return 1; t.tm_year -= 1900; t.tm_mon--; return timegm(&t) <= time(NULL); }
static int ask_after(const Item *it, const char *vid, int n, int self) { /* n of them in order from vid (or after it), the ones there or on their way counted but not asked again */
  const cJSON *l = js_arr(sb_meta_cached(it->type, it->id), "videos"), *v; int m = l ? cJSON_GetArraySize(l) : 0, k = 0, asks = 0, on = 0, seen = 0; if (!m) return 0; const cJSON **a = malloc((size_t)m * sizeof *a); if (!a) return 0;
  cJSON_ArrayForEach(v, l) if (js_num(v, "season", 1) > 0) a[k++] = v; qsort(a, (size_t)k, sizeof *a, by_place);
  for (int i = 0; i < k && seen < n; i++) { const char *id = js_str(a[i], "id", ""); if (!on) { if (strcmp(id, vid)) continue; on = 1; if (!self) continue; } if (!out_already(a[i])) break; seen++; int s = moto_state(id, NULL); if ((s == MOTO_NONE || s == MOTO_FAILED) && nq < NQ) { moto_ask(it, id, NULL); asks++; } }
  free(a); return asks; }
int moto_ask_from(const Item *it, const char *vid, int n) { return ask_after(it, vid, n, 1); }
void moto_seen(const char *id, const char *vid) {
  const cJSON *e = of(vid); if (!e) return; if (!js_bool(e, "visto", 0)) { cJSON *o = cJSON_CreateObject(); cJSON_AddStringToObject(o, "a", "visto"); cJSON_AddStringToObject(o, "vid", vid); send_(o); }
  int keep = (int)js_num(js_obj(J, "segue"), id, 0); if (keep > 0) { Item it; memset(&it, 0, sizeof it); snprintf(it.id, sizeof it.id, "%s", id); snprintf(it.type, sizeof it.type, "%s", js_str(e, "tipo", "series")); snprintf(it.name, sizeof it.name, "%s", js_str(e, "nome", "")); snprintf(it.poster, sizeof it.poster, "%s", js_str(e, "poster", ""));
    int k = ask_after(&it, vid, keep, 0); if (k) fprintf(stderr, "[moto] %d more asked, the show is followed\n", k); } }

/* ---- a source for the ones asked without one: every addon's answer, then the best file within the phone's size ---- */
static void on_part(StreamGroup *g, int gi, void *ud) { (void)gi; if (F.on && (unsigned)(uintptr_t)ud == F.tok) for (int i = 0; i < g->n; i++) { if (!moto_can(&g->items[i]) || best_dead(&g->items[i])) continue;
    if (F.n == F.cap) { int nc = F.cap ? F.cap * 2 : 32; if (nc > 256) break; Stream *t = realloc(F.all, (size_t)nc * sizeof *t); if (!t) break; F.all = t; F.cap = nc; } F.all[F.n++] = g->items[i]; } free(g->items); }
static void settle(void) {
  if (!F.on || !nq) return; F.on = 0; Want w = Q[0]; memmove(Q, Q + 1, (size_t)--nq * sizeof *Q); double max = js_num(J, !strcmp(w.it.type, "movie") ? "maxf" : "max", 6) * 1024; /* MB */
  const Stream **l = F.n ? malloc((size_t)F.n * sizeof *l) : NULL; int m = 0; best_set_langs(store_get("defaultAudioTrack", ""), store_get("subsLang", ""));
  if (l) for (int i = 0; i < F.n; i++) { double mb = best_size_of(&F.all[i]); if (mb <= 0 || mb <= max) l[m++] = &F.all[i]; }
  BestRate r; const Stream *b = m ? best_pick(l, m, !strcmp(w.it.type, "movie") ? 110 : 45, NULL, 900, &r) : NULL; if (!b && m) b = l[0];
  if (b) send_stream(&w, b); else { char t[300]; snprintf(t, sizeof t, "%s: %s", w.it.name, T(F.n ? "every source is above the Moto's size limit" : "no direct link for the Moto to download")); toast(t, 4000, NULL); fprintf(stderr, "[moto] nothing to download for %s (%d direct)\n", w.vid, F.n); }
  free(l); free(F.all); F.all = NULL; F.n = F.cap = 0; }
static void on_done(int total, void *ud) { (void)total; if (F.on && (unsigned)(uintptr_t)ud == F.tok) settle(); }

/* ---- what the phone says ---- */
static void look(void) {
  const char *d = dir(); if (!d) return; char p[1200]; snprintf(p, sizeof p, "%s/moto.json", d); struct stat st;
  if (stat(p, &st)) { FILE *f = fopen(p, "a"); if (f) fclose(f); return; } /* (made here, so it is this app's to read whoever fills it) */
  if (!st.st_size || (st.st_mtime == jAt && st.st_size == jSize) || st.st_size > 400000) return; FILE *f = fopen(p, "r"); if (!f) return; char *b = malloc((size_t)st.st_size + 1); size_t n = b ? fread(b, 1, (size_t)st.st_size, f) : 0; fclose(f); if (!b) return; b[n] = 0;
  cJSON *j = cJSON_Parse(b); free(b); if (!j || !js_arr(j, "itens")) { cJSON_Delete(j); return; } /* (being written: read again next time) */
  int was = moto_on(); cJSON_Delete(J); J = j; jAt = st.st_mtime; jSize = (long)st.st_size;
  for (int i = 0; i < 32; i++) if (asked[i].at && (of(asked[i].vid) || app_now() - asked[i].at > 180)) asked[i].at = 0;
  const cJSON *e; size_t c = 1; cJSON_ArrayForEach(e, list()) c += strlen(js_str(e, "vid", "")) + 12; char *sig = malloc(c); if (!sig) return; sig[0] = 0; size_t k = 0;
  cJSON_ArrayForEach(e, list()) { if (!strcmp(js_str(e, "st", ""), "pronto")) k += (size_t)snprintf(sig + k, c - k, "%s%d,", js_str(e, "vid", ""), js_bool(e, "visto", 0));
    if (!strcmp(js_str(e, "st", ""), "link") && !waiting(js_str(e, "vid", "")) && nq < NQ) { const char *v = js_str(e, "vid", ""); int x = 0; while (x < nredo && x < 32 && strcmp(redo[x].vid, v)) x++; if (x == 32) continue; if (x == nredo) { snprintf(redo[x].vid, sizeof redo[x].vid, "%s", v); redo[x].n = 0; nredo++; }
      if (redo[x].n++ < 3) { Want w; memset(&w, 0, sizeof w); snprintf(w.it.id, sizeof w.it.id, "%s", js_str(e, "id", "")); snprintf(w.it.type, sizeof w.it.type, "%s", js_str(e, "tipo", "")); snprintf(w.it.name, sizeof w.it.name, "%s", js_str(e, "nome", "")); snprintf(w.it.poster, sizeof w.it.poster, "%s", js_str(e, "poster", "")); snprintf(w.vid, sizeof w.vid, "%s", v); snprintf(w.ep, sizeof w.ep, "%s", js_str(e, "ep", "")); w.s = (int)js_num(e, "t", -1); w.e = (int)js_num(e, "e", -1); w.again = 1; Q[nq++] = w; fprintf(stderr, "[moto] the link of %s expired: another is looked for\n", v); } } }
  if (!sigLast || strcmp(sig, sigLast) || !was) { free(sigLast); sigLast = sig; board_invalidate(); app_refresh_boards(); } else free(sig);
}
void moto_tick(void) {
  if (!app_splash_done) return; double n = app_now(); if (n - lookAt > 2) { lookAt = n; look(); static int fresh; int o = moto_on(); if (fresh != o) { fresh = o; board_invalidate(); app_refresh_boards(); } }
  if (F.on && n - F.t0 > 40) settle(); if (!F.on && nq && moto_on() && !player_waiting()) { F.on = 1; F.n = 0; F.t0 = n; F.tok++; sb_streams(Q[0].it.type, Q[0].vid, on_part, on_done, (void *)(uintptr_t)F.tok); } }
int moto_items(ItemList *out) {
  memset(out, 0, sizeof *out); int m = moto_on() ? cJSON_GetArraySize(list()) : 0; if (m <= 0) return 0; out->items = calloc((size_t)m, sizeof(Item)); if (!out->items) return 0; const cJSON *e;
  for (int pass = 0; pass < 2; pass++) cJSON_ArrayForEach(e, list()) { if (strcmp(js_str(e, "st", ""), "pronto") || js_bool(e, "visto", 0) != pass) continue; const char *id = js_str(e, "id", ""); int k = 0; while (k < out->n && strcmp(out->items[k].id, id)) k++; /* the ones to watch first; a title once */
    if (k < out->n) { out->items[k].ep++; continue; } Item *it = &out->items[out->n++]; snprintf(it->id, sizeof it->id, "%s", id); snprintf(it->type, sizeof it->type, "%s", js_str(e, "tipo", "movie")); snprintf(it->name, sizeof it->name, "%s", js_str(e, "nome", "")); snprintf(it->poster, sizeof it->poster, "%s", js_str(e, "poster", "")); snprintf(it->background, sizeof it->background, "%s", js_str(e, "arte", "")); snprintf(it->videoId, sizeof it->videoId, "%s", js_str(e, "vid", "")); it->cw = 1; it->ep = 1;
    CwInfo ci; if (lib_cw_info(it, &ci) && !strcmp(ci.vid, it->videoId)) it->progress = ci.pct; }
  for (int i = 0; i < out->n; i++) { Item *it = &out->items[i]; if (it->ep > 1) { char b[8]; snprintf(b, sizeof b, "%d", it->ep); snprintf(it->tag, sizeof it->tag, "%s", T1("{n} episodes", "n", b)); } it->ep = 0; } out->total = out->n; return out->n; }

/* ---- the cover thrown from the phone ---- */
static struct { int on; double asked, t0, open; Item it; } FL;
void moto_fly(const char *type, const char *id) {
  memset(&FL, 0, sizeof FL); const cJSON *l = lib_get(id); snprintf(FL.it.type, sizeof FL.it.type, "%s", type); snprintf(FL.it.id, sizeof FL.it.id, "%s", id); snprintf(FL.it.poster, sizeof FL.it.poster, "%s", js_str(l, "poster", ""));
  FL.on = 1; FL.asked = app_now(); }
void moto_fly_draw(void) {
  if (!FL.on) return;
  const float H = SB_H * .84f, W = H * 2 / 3, X = (SB_W - W) / 2, Y = SB_H * .08f; double now = app_now(); char u[600];
  GLuint t = img_get_shaped(sb_poster_of(&FL.it, u, sizeof u), (int)W, (int)H, 26, 1);
  if (!t || !u[0]) { if (!u[0] || now - (FL.t0 > 0 ? FL.t0 : FL.asked) > 2.5) FL.on = 0; return; } /* (no cover in time: the title opens as always) */
  if (FL.t0 <= 0) FL.t0 = now;
  float s = (float)(now - FL.t0), up = ease_bezier(.3f, .1f, .2f, 1, fminf(1, s / .9f)), turn = s < .9f ? 5 - 9 * (s / .9f) : -4 * (1 - ease_apply(EASE_CSS_EASEOUT, (s - .9f) / .35f)), dark = fminf(1, s / .3f) * .88f;
  if (FL.open <= 0 && ((s > 1.6f && player_open()) || s > 4)) FL.open = now;
  float o = FL.open > 0 ? (float)(now - FL.open) / .52f : 0; if (o >= 1) { FL.on = 0; return; }
  float e = ease_apply(EASE_CSS_EASEIN, o), k = (.33f + .67f * up) * (1 + .9f * e), w = W * k, h = H * k, x0 = SB_W * .36f - W * .165f, x = x0 + (X - x0) * up, y = SB_H + 24 + (Y - SB_H - 24) * up;
  if (o > 0) { x = (SB_W - w) / 2; y = Y + (H - h) / 2; }
  gfx_rect(0, 0, SB_W, SB_H, BLACK_A((int)(255 * dark * (1 - e))));
  gfx_opacity_push(1 - e); if (o <= 0) gfx_shadow(x + 10, y + 26, w - 20, h - 20, 26, 60, BLACK_A(170)); gfx_image_rot(t, x, y, w, h, turn, 0xffffffffu); gfx_opacity_pop(); }
