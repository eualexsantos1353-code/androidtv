#include "core/anix.h"
#include "core/net.h"
#include "core/json.h"
#include "core/store.h"
#include "core/tmdb.h"
#include "core/app.h"
#include "core/organize.h"
#include "screens/player.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#include <sys/stat.h>

#define GQL "https://graphql.anilist.co"
#define ARM "https://arm.haglund.dev/api/v2/"
#define MF "id format status popularity isAdult title{romaji english}coverImage{extraLarge}bannerImage startDate{year month day}"
extern void board_anime_ready(void);
static unsigned gen = 1; static int seen; /* seen: the tab was opened (nothing is asked before) */
unsigned anix_gen(void) { return gen; }
static void changed(int rows) { gen++; if (rows) board_anime_ready(); }
static void gql(const char *q, NetCb cb, void *ud) { cJSON *o = cJSON_CreateObject(); cJSON_AddStringToObject(o, "query", q); char *b = cJSON_PrintUnformatted(o); cJSON_Delete(o); net_post_json(GQL, b, cb, ud); free(b); }
static const char *title_of(const cJSON *m) { const cJSON *t = js_obj(m, "title"); const char *e = js_str(t, "english", ""); return *e ? e : js_str(t, "romaji", ""); }
static int is_film(const cJSON *m) { return !strcmp(js_str(m, "format", ""), "MOVIE"); }
static void item_of(Item *it, const cJSON *m) { memset(it, 0, sizeof *it); snprintf(it->type, sizeof it->type, "%s", is_film(m) ? "movie" : "series"); snprintf(it->name, sizeof it->name, "%s", title_of(m));
  snprintf(it->poster, sizeof it->poster, "%s", js_str(js_obj(m, "coverImage"), "extraLarge", "")); snprintf(it->background, sizeof it->background, "%s", js_str(m, "bannerImage", ""));
  int y = (int)js_num(js_obj(m, "startDate"), "year", 0); if (y) snprintf(it->metaLine, sizeof it->metaLine, "%d", y); }
static int list_copy(const ItemList *a, ItemList *out) { memset(out, 0, sizeof *out); if (!a->n) return 0; out->items = calloc((size_t)a->n, sizeof(Item)); if (!out->items) return 0; memcpy(out->items, a->items, (size_t)a->n * sizeof(Item)); return out->n = out->total = a->n; }
static void list_add(ItemList *l, const Item *it) { Item *g = realloc(l->items, (size_t)(l->n + 1) * sizeof(Item)); if (!g) return; l->items = g; l->items[l->n++] = *it; l->total = l->n; }

/* ---- AniList id -> IMDb id, a hundred at a time ---- */
#define NMAP 4096
typedef struct { int al, season; char im[16]; } Map; static Map map[NMAP]; static int nmap; /* im "": it has none */
static Map *map_get(int al) { for (unsigned h = (unsigned)al * 2654435761u >> 20, i = 0; i < NMAP; i++) { Map *m = &map[(h + i) & (NMAP - 1)]; if (m->al == al) return m; if (!m->al) return NULL; } return NULL; }
static Map *map_put(int al) { Map *m = map_get(al); if (m) return m; if (nmap > NMAP * 3 / 4) { memset(map, 0, sizeof map); nmap = 0; } for (unsigned h = (unsigned)al * 2654435761u >> 20, i = 0; i < NMAP; i++) { m = &map[(h + i) & (NMAP - 1)]; if (!m->al) { m->al = al; m->im[0] = 0; m->season = 0; nmap++; return m; } } return NULL; }
typedef struct { int wait; void (*done)(void *); void *ud; } MapJob;
typedef struct { MapJob *j; int n, ids[100]; } MapReq;
typedef struct { MapJob *j; int al; } MapExt;
static void job_less(MapJob *j) { if (--j->wait > 0) return; void (*d)(void *) = j->done; void *u = j->ud; free(j); d(u); }
static void on_mext(int st, const unsigned char *b, size_t len, void *ud) { (void)len; MapExt *e = ud; cJSON *j = st == 200 ? net_json(b) : NULL; const char *im = js_str(j, "imdb_id", "");
  Map *m = map_put(e->al); if (m && !strncmp(im, "tt", 2)) snprintf(m->im, sizeof m->im, "%s", im); net_json_free(j); MapJob *q = e->j; free(e); job_less(q); }
static void on_map(int st, const unsigned char *b, size_t len, void *ud) {
  (void)len; MapReq *r = ud; cJSON *j = st == 200 ? net_json(b) : NULL; const cJSON *x;
  if (cJSON_IsArray(j)) { for (int i = 0; i < r->n; i++) map_put(r->ids[i]);
    cJSON_ArrayForEach(x, j) { int al = (int)js_num(x, "anilist", 0); Map *m = al ? map_get(al) : NULL; if (!m) continue; const char *im = js_str(x, "imdb", ""); m->season = (int)js_num(x, "thetvdb-season", 0);
      int tm = (int)js_num(x, "themoviedb", 0);
      if (!strncmp(im, "tt", 2)) snprintf(m->im, sizeof m->im, "%.15s", im);
      else if (tm > 0) { MapExt *e = malloc(sizeof *e); char p[80]; snprintf(p, sizeof p, "/%s/%d/external_ids", !strcmp(js_str(x, "media", ""), "MOVIE") ? "movie" : "tv", tm); if (e) { e->j = r->j; e->al = al; r->j->wait++; if (!tmdb_request(p, on_mext, e)) { r->j->wait--; free(e); } } } } }
  else fprintf(stderr, "[anix] ids: no answer (%d)\n", st);
  net_json_free(j); MapJob *q = r->j; free(r); job_less(q);
}
static void map_ask(const int *ids, int n, void (*done)(void *), void *ud) {
  MapJob *j = calloc(1, sizeof *j); if (!j) return; j->wait = 1; j->done = done; j->ud = ud; MapReq *r = NULL;
  for (int i = 0; i <= n; i++) { if (i < n) { if (map_get(ids[i])) continue; int dup = 0; if (r) for (int k = 0; k < r->n; k++) dup |= r->ids[k] == ids[i]; if (dup) continue; if (!r) { r = calloc(1, sizeof *r); if (!r) break; r->j = j; } r->ids[r->n++] = ids[i]; }
    if (r && (r->n == 100 || i == n)) { char body[3200]; size_t o = (size_t)snprintf(body, sizeof body, "["); for (int k = 0; k < r->n; k++) o += (size_t)snprintf(body + o, sizeof body - o, "%s{\"anilist\":%d}", k ? "," : "", r->ids[k]); snprintf(body + o, sizeof body - o, "]"); j->wait++; net_post_json(ARM "ids", body, on_map, r); r = NULL; } }
  job_less(j);
}

/* ---- the library: what is followed, and where each anime stands ---- */
int anix_follow(const char *id) { if (!id || !*id) return 0; if (lib_has(id)) return 1; const cJSON *l = lib_get(id); return l && js_bool(l, "temp", 0); }
int anix_is(const char *type, const char *id) { return sfilter_is_anime(type, id); }
static double iso(const char *r) { struct tm t; memset(&t, 0, sizeof t); int n = sscanf(r, "%d-%d-%dT%d:%d", &t.tm_year, &t.tm_mon, &t.tm_mday, &t.tm_hour, &t.tm_min); if (n < 3) return 0; t.tm_year -= 1900; t.tm_mon--; return (double)timegm(&t); }
#define NREC 60
typedef struct { char id[24]; int asked, anime, behind, news, seenN; double newest; Item it; unsigned lv; } Rec; static Rec *rec; static int nrec; static unsigned scanLv; static double scanAt; static int recDirty;
typedef struct { int s, e, k, w; double at; } Ep;
static int ep_cmp(const void *a, const void *b) { const Ep *x = a, *y = b; return x->s != y->s ? x->s - y->s : x->e - y->e; }
static void rec_fill(Rec *r, const cJSON *m) {
  r->lv = lib_version(); r->anime = anix_is("series", r->id); r->behind = r->news = r->seenN = 0; if (!r->anime) return;
  const cJSON *vs = js_arr(m, "videos"), *v, *lit = lib_get(r->id); int n = vs ? cJSON_GetArraySize(vs) : 0; if (!n || !lit) return;
  int *fl = calloc((size_t)n + 1, sizeof(int)); Ep *ep = calloc((size_t)n + 1, sizeof(Ep)); if (!fl || !ep) { free(fl); free(ep); return; }
  if (n <= WATCH_MAX) lib_ep_watched_map(lit, vs, fl);
  const cJSON *st = js_obj(lit, "state"); const char *cur = js_num(st, "timeOffset", 0) > 0 ? js_str(st, "video_id", "") : ""; int k = 0, ne = 0, curK = -1; double now = (double)time(NULL);
  cJSON_ArrayForEach(v, vs) { int s = (int)js_num(v, "season", 0); double at = iso(js_str(v, "released", js_str(v, "firstAired", ""))); if (*cur && !strcmp(js_str(v, "id", ""), cur)) curK = k;
    if (s >= 1 && at > 0 && at <= now) { ep[ne].s = s; ep[ne].e = (int)js_num(v, "episode", js_num(v, "number", 0)); ep[ne].k = k; ep[ne].w = fl[k]; ep[ne].at = at; ne++; } k++; }
  qsort(ep, (size_t)ne, sizeof *ep, ep_cmp); int L = -1; for (int i = 0; i < ne; i++) { if (ep[i].w) { L = i; r->seenN++; } if (ep[i].k == curK && i - 1 > L) L = i - 1; }
  r->newest = ne ? ep[ne - 1].at : 0; int started = r->seenN > 0 || curK >= 0, f = L + 1; while (f < ne && ep[f].w) f++;
  if (started) for (int i = f; i < ne; i++) r->behind += !ep[i].w;
  if (r->behind && f < ne) { const cJSON *x = cJSON_GetArrayItem(vs, ep[f].k); memset(&r->it, 0, sizeof r->it); sb_fill_item(&r->it, m, "series"); snprintf(r->it.id, sizeof r->it.id, "%s", r->id); snprintf(r->it.type, sizeof r->it.type, "series"); snprintf(r->it.videoId, sizeof r->it.videoId, "%s", js_str(x, "id", ""));
    r->it.progress = 0; r->it.left = 0; r->it.cw = 0; r->news = L >= 0 && ep[f].s > ep[L].s && r->seenN >= L ? ep[f].s : 0; } /* news: all seen up to the end of a season, the next one is out */
  free(fl); free(ep);
}
static void on_rec(cJSON *m, void *ud) { const char *id = ud; for (int i = 0; m && i < nrec; i++) if (!strcmp(rec[i].id, id)) { rec_fill(&rec[i], m); recDirty = 1; } }
typedef struct { const cJSON *l; const char *t; } LT; static int lt_cmp(const void *a, const void *b) { return strcmp(((const LT *)b)->t, ((const LT *)a)->t); }
static void scan(void) {
  scanLv = lib_version(); scanAt = app_now(); const cJSON *all = lib_all(), *l; int n = all ? cJSON_GetArraySize(all) : 0; if (!n) return; LT *q = calloc((size_t)n, sizeof *q); if (!q) return; int k = 0;
  cJSON_ArrayForEach(l, all) { const char *id = js_str(l, "_id", l->string ? l->string : ""); if (strcmp(js_str(l, "type", ""), "series") || strncmp(id, "tt", 2) || !anix_follow(id)) continue; const char *t = js_str(js_obj(l, "state"), "lastWatched", ""); if (!*t || !strncmp(t, "1970", 4)) continue; q[k].l = l; q[k++].t = t; }
  qsort(q, (size_t)k, sizeof *q, lt_cmp); if (k > NREC) k = NREC; Rec *nr = calloc(NREC, sizeof *nr); if (!nr) { free(q); return; }
  for (int i = 0; i < k; i++) { snprintf(nr[i].id, sizeof nr[i].id, "%.23s", js_str(q[i].l, "_id", q[i].l->string ? q[i].l->string : "")); for (int j = 0; j < nrec; j++) if (!strcmp(rec[j].id, nr[i].id)) { nr[i] = rec[j]; break; } }
  free(rec); rec = nr; nrec = k; free(q); recDirty = 1;
  for (int i = 0; i < nrec; i++) { cJSON *m = sb_meta_cached("series", rec[i].id); if (m) { rec_fill(&rec[i], m); rec[i].asked = 1; } else if (!rec[i].asked) { char *id = strdup(rec[i].id); rec[i].asked = 1; if (id) sb_meta("series", rec[i].id, on_rec, id); } } /* (a few bytes each, once a show: the answer may come twice) */
}
int anix_behind(ItemList *out) {
  seen = 1; memset(out, 0, sizeof *out); double now = (double)time(NULL); int ix[NREC], n = 0;
  for (int i = 0; i < nrec; i++) if (rec[i].anime && rec[i].behind && !rec[i].news && now - rec[i].newest < 60 * 86400.0) ix[n++] = i;
  for (int i = 1; i < n; i++) for (int j = i; j > 0 && rec[ix[j]].newest > rec[ix[j - 1]].newest; j--) { int t = ix[j]; ix[j] = ix[j - 1]; ix[j - 1] = t; }
  for (int i = 0; i < n && i < 20; i++) { Item it = rec[ix[i]].it; snprintf(it.tag, sizeof it.tag, rec[ix[i]].behind == 1 ? "%d epis\xc3\xb3""dio" : "%d epis\xc3\xb3""dios", rec[ix[i]].behind); list_add(out, &it); }
  return out->n;
}

/* ---- the week ---- */
typedef struct { int al, ep, pop; double at; Item it; } Raw; static Raw *raw; static int nraw, wkSt, wkPage; static double wkAsked, wkMon; static AniAir *wk; static int nwk;
double anix_monday(void) { time_t t = time(NULL); struct tm m; localtime_r(&t, &m); m.tm_mday -= (m.tm_wday + 6) % 7; m.tm_hour = m.tm_min = m.tm_sec = 0; m.tm_isdst = -1; return (double)mktime(&m); }
static int air_cmp(const void *a, const void *b) { double x = ((const AniAir *)a)->at, y = ((const AniAir *)b)->at; return x < y ? -1 : x > y; }
static void week_built(void *ud) { (void)ud; free(wk); wk = calloc((size_t)nraw + 1, sizeof *wk); nwk = 0; if (!wk) return;
  for (int i = 0; i < nraw; i++) { const Map *m = map_get(raw[i].al); if (!m || !m->im[0]) continue; if (raw[i].pop < 3000 && !anix_follow(m->im)) continue; /* (the little known ones only when followed) */ AniAir *a = &wk[nwk++]; a->it = raw[i].it; a->ep = raw[i].ep; a->at = raw[i].at; snprintf(a->it.id, sizeof a->it.id, "%s", m->im); }
  qsort(wk, (size_t)nwk, sizeof *wk, air_cmp); fprintf(stderr, "[anix] week: %d of %d episodes\n", nwk, nraw); free(raw); raw = NULL; nraw = 0; wkSt = 2; changed(1); }
static void week_page(void);
static void on_week(int st, const unsigned char *b, size_t len, void *ud) {
  (void)len; (void)ud; cJSON *j = st == 200 ? net_json(b) : NULL; const cJSON *pg = js_obj(js_obj(j, "data"), "Page"), *x;
  if (!pg) { fprintf(stderr, "[anix] week: no answer (%d)\n", st); net_json_free(j); free(raw); raw = NULL; nraw = 0; wkSt = nwk ? 2 : 3; wkAsked = app_now() - 3 * 3600 + 90; gen++; return; } /* (again in a minute and a half) */
  cJSON_ArrayForEach(x, js_arr(pg, "airingSchedules")) { const cJSON *m = js_obj(x, "media"); const char *f = js_str(m, "format", ""); if (!m || js_bool(m, "isAdult", 0) || strcmp(js_str(m, "countryOfOrigin", ""), "JP") || (strcmp(f, "TV") && strcmp(f, "ONA"))) continue;
    Raw *g = realloc(raw, (size_t)(nraw + 1) * sizeof *g); if (!g) break; raw = g; Raw *r = &raw[nraw++]; memset(r, 0, sizeof *r); r->al = (int)js_num(m, "id", 0); r->ep = (int)js_num(x, "episode", 0); r->at = js_num(x, "airingAt", 0); r->pop = (int)js_num(m, "popularity", 0); item_of(&r->it, m); }
  int more = js_bool(js_obj(pg, "pageInfo"), "hasNextPage", 0); net_json_free(j); if (more && wkPage < 8) { wkPage++; week_page(); return; }
  int *ids = calloc((size_t)nraw + 1, sizeof(int)); if (!ids) return; for (int i = 0; i < nraw; i++) ids[i] = raw[i].al; map_ask(ids, nraw, week_built, NULL); free(ids);
}
static void week_page(void) { char q[700]; snprintf(q, sizeof q, "{Page(page:%d,perPage:50){pageInfo{hasNextPage}airingSchedules(airingAt_greater:%.0f,airingAt_lesser:%.0f,sort:TIME){episode airingAt media{countryOfOrigin " MF "}}}}", wkPage, wkMon - 1, wkMon + 7 * 86400.0); gql(q, on_week, NULL); }
static void week_want(void) { double mon = anix_monday(); if (wkSt == 1) return; if (wkSt && mon == wkMon && app_now() - wkAsked < 3 * 3600) return; if (mon != wkMon) { nwk = 0; wkSt = 0; } wkMon = mon; wkAsked = app_now(); if (wkSt != 2) wkSt = 1; else { wkSt = 1; } wkPage = 1; free(raw); raw = NULL; nraw = 0; week_page(); }
int anix_week(const AniAir **out) { seen = 1; week_want(); *out = wk; return nwk ? nwk : wkSt == 1 ? -1 : 0; }
int anix_today(ItemList *out) {
  memset(out, 0, sizeof *out); const AniAir *a; int n = anix_week(&a); time_t now = time(NULL); struct tm t; localtime_r(&now, &t); int d = t.tm_yday;
  for (int pass = 0; pass < 2; pass++) for (int i = 0; i < n; i++) { time_t at = (time_t)a[i].at; struct tm w; localtime_r(&at, &w); if (w.tm_yday != d || anix_follow(a[i].it.id) == pass) continue; Item it = a[i].it; char hm[16]; app_fmt_hm(w.tm_hour, w.tm_min, hm, sizeof hm);
    if (at <= now) snprintf(it.tag, sizeof it.tag, "J\xc3\xa1 saiu \xc2\xb7 Ep %d", a[i].ep); else snprintf(it.tag, sizeof it.tag, "%s \xc2\xb7 Ep %d", hm, a[i].ep); if (out->n < 24) list_add(out, &it); }
  return out->n;
}

/* ---- the seasons ---- */
static const struct { const char *pt, *en; } GN[ANIX_GENRES] = { { "Todos", "" }, { "A\xc3\xa7\xc3\xa3o", "Action" }, { "Aventura", "Adventure" }, { "Com\xc3\xa9""dia", "Comedy" }, { "Drama", "Drama" }, { "Fantasia", "Fantasy" }, { "Romance", "Romance" }, { "Sobrenatural", "Supernatural" }, { "Mist\xc3\xa9rio", "Mystery" }, { "Suspense", "Thriller" }, { "Terror", "Horror" }, { "Fic\xc3\xa7\xc3\xa3o cient\xc3\xad""fica", "Sci-Fi" }, { "Rob\xc3\xb4s", "Mecha" }, { "Esporte", "Sports" }, { "Dia a dia", "Slice of Life" } };
const char *anix_genre_name(int g) { return g >= 0 && g < ANIX_GENRES ? GN[g].pt : ""; }
typedef struct { int y, q, g, st, n; double at; int al[50]; ItemList raw, l; unsigned tok; } Sea; static Sea sea[12]; static unsigned seaTok;
static Sea *sea_tok(void *ud) { for (int i = 0; i < 12; i++) if (sea[i].tok && sea[i].tok == (unsigned)(uintptr_t)ud) return &sea[i]; return NULL; }
static void sea_built(void *ud) { Sea *s = sea_tok(ud); if (!s) return; itemlist_clear(&s->l); for (int i = 0; i < s->raw.n; i++) { const Map *m = map_get(s->al[i]); if (!m || !m->im[0]) continue; int dup = 0; for (int k = 0; k < s->l.n; k++) dup |= !strcmp(s->l.items[k].id, m->im); if (dup) continue; Item it = s->raw.items[i]; snprintf(it.id, sizeof it.id, "%s", m->im); list_add(&s->l, &it); }
  itemlist_clear(&s->raw); s->st = 2; gen++; }
static void on_sea(int st, const unsigned char *b, size_t len, void *ud) { (void)len; Sea *s = sea_tok(ud); if (!s) return; cJSON *j = st == 200 ? net_json(b) : NULL; const cJSON *pg = js_obj(js_obj(j, "data"), "Page"), *m;
  if (!pg) { net_json_free(j); s->st = 3; s->at = app_now(); gen++; return; } itemlist_clear(&s->raw);
  cJSON_ArrayForEach(m, js_arr(pg, "media")) { if (s->raw.n >= 50) break; Item it; item_of(&it, m); s->al[s->raw.n] = (int)js_num(m, "id", 0); int n0 = s->raw.n; list_add(&s->raw, &it); if (s->raw.n == n0) break; }
  net_json_free(j); map_ask(s->al, s->raw.n, sea_built, ud); }
int anix_season(int y, int q, int g, const ItemList **out) {
  static const char *SN[4] = { "WINTER", "SPRING", "SUMMER", "FALL" }; Sea *s = NULL, *old = &sea[0]; *out = NULL; if (q < 0 || q > 3 || g < 0 || g >= ANIX_GENRES) return 0;
  for (int i = 0; i < 12; i++) { if (sea[i].st && sea[i].y == y && sea[i].q == q && sea[i].g == g) s = &sea[i]; if (sea[i].at < old->at) old = &sea[i]; }
  if (s && s->st == 3 && app_now() - s->at > 20) { old = s; s = NULL; }
  if (s && s->st == 2 && app_now() - s->at > 6 * 3600) { old = s; s = NULL; }
  if (!s) { s = old; itemlist_clear(&s->raw); itemlist_clear(&s->l); s->y = y; s->q = q; s->g = g; s->st = 1; s->at = app_now(); s->tok = ++seaTok; char gs[48] = "", qq[700]; if (g) snprintf(gs, sizeof gs, "genre:\"%s\",", GN[g].en);
    snprintf(qq, sizeof qq, "{Page(page:1,perPage:50){media(type:ANIME,season:%s,seasonYear:%d,%scountryOfOrigin:\"JP\",isAdult:false,format_in:[TV,ONA,MOVIE],sort:POPULARITY_DESC){" MF "}}}", SN[q], y, gs); gql(qq, on_sea, (void *)(uintptr_t)s->tok); }
  if (s->st == 1) return -1; if (s->st == 3) return -2; *out = &s->l; return s->l.n;
}

/* ---- one show's AniList / MyAnimeList entries ---- */
#define NFE 20
typedef struct { char im[16]; int st, n, al[NFE], mal[NFE], se[NFE], tv[NFE]; double at; } Fr; static Fr fr[48]; /* st 1 asked, 2 in, 3 failed */
static void on_fr(int st, const unsigned char *b, size_t len, void *ud) { (void)len; char *im = ud; Fr *f = NULL; for (int i = 0; i < 48; i++) if (!strcmp(fr[i].im, im)) f = &fr[i]; free(im); if (!f) return;
  cJSON *j = st == 200 ? net_json(b) : NULL; const cJSON *x; f->n = 0; if (cJSON_IsArray(j)) { cJSON_ArrayForEach(x, j) { if (f->n >= NFE) break; int al = (int)js_num(x, "anilist", 0), mal = (int)js_num(x, "myanimelist", 0); if (!al && !mal) continue; f->al[f->n] = al; f->mal[f->n] = mal; f->se[f->n] = (int)js_num(x, "thetvdb-season", 0); const char *md = js_str(x, "media", "TV"); f->tv[f->n] = !strcmp(md, "TV") || !strcmp(md, "ONA");
      Map *m = al ? map_put(al) : NULL; if (m) { snprintf(m->im, sizeof m->im, "%s", f->im); m->season = f->se[f->n]; } f->n++; } f->st = 2; } else f->st = st == 200 || st == 404 ? 2 : 3;
  net_json_free(j); }
static Fr *fr_want(const char *im) { Fr *f = NULL, *old = &fr[0]; if (strncmp(im, "tt", 2) || strlen(im) > 15) return NULL; for (int i = 0; i < 48; i++) { if (!strcmp(fr[i].im, im)) f = &fr[i]; if (fr[i].at < old->at) old = &fr[i]; }
  if (f && (f->st != 3 || app_now() - f->at < 60)) return f; if (!f) f = old; memset(f, 0, sizeof *f); snprintf(f->im, sizeof f->im, "%s", im); f->st = 1; f->at = app_now(); char u[120]; snprintf(u, sizeof u, ARM "imdb?id=%s", im); net_get(u, on_fr, strdup(im)); return f; }

/* ---- the continuations not seen: what follows the last twelve anime watched ---- */
static struct { int st; unsigned sig; double at; int n, src[64], nsrc, askN; char im[12][16]; int nim; ItemList raw, l; int al[60]; } SQ;
static unsigned sq_sig(void) { unsigned h = 2166136261u; int k = 0; for (int i = 0; i < nrec && k < 12; i++) if (rec[i].anime && rec[i].seenN) { k++; for (const char *c = rec[i].id; *c; c++) h = (h ^ (unsigned char)*c) * 16777619u; } return k ? h : 0; }
static void rel_query(const int *ids, int n, NetCb cb, void *ud) { char q[1400]; size_t o = (size_t)snprintf(q, sizeof q, "{Page(perPage:25){media(type:ANIME,id_in:["); for (int i = 0; i < n && i < 25; i++) o += (size_t)snprintf(q + o, sizeof q - o, "%s%d", i ? "," : "", ids[i]); snprintf(q + o, sizeof q - o, "]){" MF " relations{edges{relationType(version:2) node{type " MF "}}}}}}"); gql(q, cb, ud); }
static void sq_built(void *ud) { (void)ud; itemlist_clear(&SQ.l);
  for (int i = 0; i < SQ.raw.n && SQ.l.n < 20; i++) { const Map *m = map_get(SQ.al[i]); if (!m || !m->im[0]) continue; int skip = 0; for (int k = 0; k < SQ.nim; k++) skip |= !strcmp(SQ.im[k], m->im); for (int k = 0; k < SQ.l.n; k++) skip |= !strcmp(SQ.l.items[k].id, m->im); if (skip) continue; Item it = SQ.raw.items[i]; snprintf(it.id, sizeof it.id, "%s", m->im);
    const cJSON *lit = lib_get(it.id); if (lit && (js_str(js_obj(lit, "state"), "watched", "")[0] || js_num(js_obj(lit, "state"), "timesWatched", 0) > 0 || js_num(js_obj(lit, "state"), "timeOffset", 0) > 0)) continue; if (lib_item_watched(&it)) continue; list_add(&SQ.l, &it); }
  itemlist_clear(&SQ.raw); SQ.st = 4; SQ.at = app_now(); fprintf(stderr, "[anix] continuations: %d\n", SQ.l.n); changed(1); }
static void sq_next(void);
static void on_sq(int st, const unsigned char *b, size_t len, void *ud) { (void)len; (void)ud; cJSON *j = st == 200 ? net_json(b) : NULL; const cJSON *pg = js_obj(js_obj(j, "data"), "Page"), *m, *e; if (!pg) { net_json_free(j); SQ.st = 5; SQ.at = app_now(); return; }
  cJSON_ArrayForEach(m, js_arr(pg, "media")) cJSON_ArrayForEach(e, js_arr(js_obj(m, "relations"), "edges")) { const char *rt = js_str(e, "relationType", ""); const cJSON *nd = js_obj(e, "node"); if (strcmp(rt, "SEQUEL") && strcmp(rt, "SIDE_STORY")) continue; if (strcmp(js_str(nd, "type", ""), "ANIME") || js_bool(nd, "isAdult", 0)) continue;
      const char *ss = js_str(nd, "status", ""), *f = js_str(nd, "format", ""); if (strcmp(ss, "FINISHED") && strcmp(ss, "RELEASING")) continue; if (!strcmp(f, "MUSIC") || js_num(nd, "popularity", 0) < 5000) continue; int al = (int)js_num(nd, "id", 0), dup = 0; for (int i = 0; i < SQ.nsrc; i++) dup |= SQ.src[i] == al; for (int i = 0; i < SQ.raw.n; i++) dup |= SQ.al[i] == al; if (dup || SQ.raw.n >= 60) continue;
      Item it; item_of(&it, nd); snprintf(it.tag, sizeof it.tag, "%s", !strcmp(f, "MOVIE") ? "Filme" : !strcmp(f, "OVA") || !strcmp(f, "SPECIAL") ? "Especial" : "Continua\xc3\xa7\xc3\xa3o"); SQ.al[SQ.raw.n] = al; list_add(&SQ.raw, &it); }
  net_json_free(j); SQ.askN += 25; sq_next(); }
static void sq_next(void) { if (SQ.askN < SQ.nsrc) { rel_query(SQ.src + SQ.askN, SQ.nsrc - SQ.askN, on_sq, NULL); return; } map_ask(SQ.al, SQ.raw.n, sq_built, NULL); }
static void sq_tick(void) {
  if (SQ.st == 0 || SQ.st == 4 || SQ.st == 5) { static double chk; if (app_now() - chk < 2) return; chk = app_now(); unsigned s = sq_sig(); if (!s) return; if (SQ.st == 4 && s == SQ.sig && app_now() - SQ.at < 12 * 3600) return; if (SQ.st == 5 && app_now() - SQ.at < 120) return;
    SQ.sig = s; SQ.nim = 0; for (int i = 0; i < nrec && SQ.nim < 12; i++) if (rec[i].anime && rec[i].seenN) snprintf(SQ.im[SQ.nim++], 16, "%.15s", rec[i].id); for (int i = 0; i < SQ.nim; i++) fr_want(SQ.im[i]); SQ.st = 1; SQ.at = app_now(); return; }
  if (SQ.st == 1) { int w = 0; for (int i = 0; i < SQ.nim; i++) { Fr *f = fr_want(SQ.im[i]); if (f && f->st == 1) w = 1; } if (w && app_now() - SQ.at < 25) return;
    SQ.nsrc = 0; SQ.askN = 0; itemlist_clear(&SQ.raw); for (int i = 0; i < SQ.nim; i++) { Fr *f = fr_want(SQ.im[i]); if (f && f->st == 2) for (int k = 0; k < f->n && SQ.nsrc < 64; k++) if (f->al[k]) SQ.src[SQ.nsrc++] = f->al[k]; } SQ.st = 2; sq_next(); }
}
int anix_sequels(ItemList *out) { memset(out, 0, sizeof *out); for (int i = 0; i < nrec; i++) if (rec[i].anime && rec[i].news && rec[i].behind) { Item it = rec[i].it; snprintf(it.tag, sizeof it.tag, "Temporada %d", rec[i].news); list_add(out, &it); }
  for (int i = 0; i < SQ.l.n && out->n < 24; i++) list_add(out, &SQ.l.items[i]); return out->n; }

/* ---- fillers and recaps ---- */
typedef struct { short s, e; signed char f; } FE; typedef struct { char im[16]; int st, n; FE *v; double at; } Fil; static Fil fil[8]; /* st 1 on its way, 2 in, 3 failed */
static struct { Fil *f; Ep *ep; int nep, ie, page, tries, busy; double next; Fr *fr; signed char *fl[NFE]; int cnt[NFE]; } FJ;
static Fil *fil_get(const char *im) { for (int i = 0; i < 8; i++) if (im && *im && !strcmp(fil[i].im, im)) return &fil[i]; return NULL; }
static void fil_path(const char *im, char *o, size_t n) { snprintf(o, n, "%s/anifill", store_data_dir()); mkdir(o, 0700); snprintf(o, n, "%s/anifill/%s.txt", store_data_dir(), im); }
int anix_fill_skip(void) { return strcmp(store_get("animeSkipFiller", "true"), "false") != 0; }
void anix_fill_skip_set(int on) { store_set("animeSkipFiller", on ? "true" : "false"); gen++; }
int anix_fill(const char *im, int s, int e) { const Fil *f = fil_get(im); if (f && f->st == 2) for (int i = 0; i < f->n; i++) if (f->v[i].s == s && f->v[i].e == e) return f->v[i].f; return 0; }
int anix_fill_count(const char *im) { const Fil *f = fil_get(im); return f && f->st == 2 ? f->n : 0; }
static void fil_add(Fil *f, int s, int e, int k) { FE *g = realloc(f->v, (size_t)(f->n + 1) * sizeof *g); if (!g) return; f->v = g; g[f->n].s = (short)s; g[f->n].e = (short)e; g[f->n++].f = (signed char)k; }
static void fj_free(void) { free(FJ.ep); for (int i = 0; i < NFE; i++) free(FJ.fl[i]); memset(&FJ, 0, sizeof FJ); }
static void fj_end(int ok) { Fil *f = FJ.f; f->st = ok ? 2 : 3; f->at = app_now(); if (ok) { char p[600]; fil_path(f->im, p, sizeof p); FILE *o = fopen(p, "wb"); if (o) { fprintf(o, "%lld\n", (long long)time(NULL)); for (int i = 0; i < f->n; i++) fprintf(o, "%d %d %d\n", f->v[i].s, f->v[i].e, f->v[i].f); fclose(o); } }
  fprintf(stderr, "[anix] fillers of %s: %s, %d marked\n", f->im, ok ? "in" : "no answer", f->n); fj_free(); gen++; }
/* the numbers must agree (the same count, one or two apart for a show on air), else nothing is marked: never a guess */
static void fj_match(void) { Fil *f = FJ.f; int tv = 0, only = -1; for (int i = 0; i < FJ.fr->n && i < NFE; i++) if (FJ.fr->tv[i] && FJ.cnt[i]) { tv++; only = i; }
  if (tv == 1 && abs(FJ.cnt[only] - FJ.nep) <= 2) { for (int i = 0; i < FJ.nep && i < FJ.cnt[only]; i++) if (FJ.fl[only][i]) fil_add(f, FJ.ep[i].s, FJ.ep[i].e, FJ.fl[only][i]); return; } /* one entry for the whole show: by the running number */
  for (int a = 0; a < FJ.nep;) { int s = FJ.ep[a].s, z = a; while (z < FJ.nep && FJ.ep[z].s == s) z++; int ord[NFE], n = 0, sum = 0; for (int i = 0; i < FJ.fr->n && i < NFE; i++) if (FJ.fr->tv[i] && FJ.fr->se[i] == s && FJ.cnt[i]) { int k = n++; while (k > 0 && FJ.fr->mal[ord[k - 1]] > FJ.fr->mal[i]) { ord[k] = ord[k - 1]; k--; } ord[k] = i; sum += FJ.cnt[i]; } /* (a season in two halves: one after the other) */
    if (n && abs(sum - (z - a)) <= 1) { int at = a; for (int q = 0; q < n; q++) for (int i = 0; i < FJ.cnt[ord[q]] && at < z; i++, at++) if (FJ.fl[ord[q]][i]) fil_add(f, s, FJ.ep[at].e, FJ.fl[ord[q]][i]); } a = z; } }
static void on_fj(int st, const unsigned char *b, size_t len, void *ud) { (void)len; if (!FJ.f || (uintptr_t)ud != (uintptr_t)FJ.f) return; FJ.busy = 0;
  if (st != 200) { if (st == 404) { FJ.ie++; FJ.page = 1; FJ.next = app_now() + 0.5; return; } if (++FJ.tries > 5) { fj_end(0); return; } FJ.next = app_now() + 2.5; return; } /* (asked too fast: a little later) */
  cJSON *j = net_json(b); const cJSON *x; int i = FJ.ie; if (!FJ.fl[i]) FJ.fl[i] = calloc(2600, 1); if (FJ.fl[i]) cJSON_ArrayForEach(x, js_arr(j, "data")) { int n = (int)js_num(x, "mal_id", 0); if (n < 1 || n > 2600) continue; if (n > FJ.cnt[i]) FJ.cnt[i] = n; FJ.fl[i][n - 1] = js_bool(x, "filler", 0) ? 1 : js_bool(x, "recap", 0) ? 2 : 0; }
  int more = js_bool(js_obj(j, "pagination"), "has_next_page", 0); net_json_free(j); FJ.tries = 0; if (more && FJ.page < 26) FJ.page++; else { FJ.ie++; FJ.page = 1; } FJ.next = app_now() + 0.5; }
static void fj_tick(void) { if (!FJ.f || FJ.busy || app_now() < FJ.next) return; if (FJ.fr->st == 1) return; if (FJ.fr->st != 2 || strcmp(FJ.fr->im, FJ.f->im)) { fj_end(0); return; }
  while (FJ.ie < FJ.fr->n && FJ.ie < NFE && (!FJ.fr->tv[FJ.ie] || !FJ.fr->mal[FJ.ie])) FJ.ie++;
  if (FJ.ie >= FJ.fr->n || FJ.ie >= NFE) { fj_match(); fj_end(1); return; }
  char u[120]; snprintf(u, sizeof u, "https://api.jikan.moe/v4/anime/%d/episodes?page=%d", FJ.fr->mal[FJ.ie], FJ.page); FJ.busy = 1; net_get(u, on_fj, FJ.f); }
void anix_fill_want(const char *im, const cJSON *vs) {
  if (!im || strncmp(im, "tt", 2) || strlen(im) > 15 || !vs) return; Fil *f = fil_get(im); if (f && (f->st != 3 || app_now() - f->at < 300)) return; if (FJ.f) return; /* (one show at a time: asked again next frame) */
  if (!f) { f = &fil[0]; for (int i = 1; i < 8; i++) if (fil[i].at < f->at) f = &fil[i]; free(f->v); memset(f, 0, sizeof *f); snprintf(f->im, sizeof f->im, "%s", im); } f->at = app_now(); f->n = 0;
  { char p[600]; fil_path(im, p, sizeof p); FILE *o = fopen(p, "rb"); if (o) { long long t = 0; int s, e, k; if (fscanf(o, "%lld", &t) == 1 && time(NULL) - t < 7 * 86400) { while (fscanf(o, "%d %d %d", &s, &e, &k) == 3) fil_add(f, s, e, k); fclose(o); f->st = 2; gen++; return; } fclose(o); } }
  int n = cJSON_GetArraySize(vs); Ep *ep = calloc((size_t)n + 1, sizeof *ep); if (!ep) return; int ne = 0; const cJSON *v; double now = (double)time(NULL);
  cJSON_ArrayForEach(v, vs) { int s = (int)js_num(v, "season", 0); double at = iso(js_str(v, "released", js_str(v, "firstAired", ""))); if (s >= 1 && at > 0 && at <= now) { ep[ne].s = s; ep[ne++].e = (int)js_num(v, "episode", js_num(v, "number", 0)); } }
  Fr *q = ne ? fr_want(im) : NULL; if (!q) { free(ep); f->st = 2; return; } qsort(ep, (size_t)ne, sizeof *ep, ep_cmp); f->st = 1; memset(&FJ, 0, sizeof FJ); FJ.f = f; FJ.ep = ep; FJ.nep = ne; FJ.page = 1; FJ.fr = q; }

/* ---- the order to watch ---- */
#define NON 28
typedef struct { int al, date, ext, off; AniOrd o; } ON; static struct { char im[16]; int st, n, round, ask[NON], nask; ON v[NON]; AniOrd out[NON]; int nout; Fr *fr; double at; } OD;
static int on_cmp(const void *a, const void *b) { return ((const ON *)a)->date - ((const ON *)b)->date; }
static void od_built(void *ud) { if ((unsigned)(uintptr_t)ud != (unsigned)atoi(OD.im + 2)) return; qsort(OD.v, (size_t)OD.n, sizeof(ON), on_cmp); OD.nout = 0;
  for (int i = 0; i < OD.n; i++) { if (OD.v[i].off) continue; AniOrd *o = &OD.out[OD.nout++]; *o = OD.v[i].o; const Map *m = map_get(OD.v[i].al); if (m) { snprintf(o->im, sizeof o->im, "%s", m->im); o->season = m->season; } }
  OD.st = 3; gen++; }
static ON *od_node(const cJSON *m, int side) { int al = (int)js_num(m, "id", 0); for (int i = 0; i < OD.n; i++) if (OD.v[i].al == al) return NULL; if (!al || OD.n >= NON) return NULL; ON *o = &OD.v[OD.n++]; memset(o, 0, sizeof *o); o->al = al; const cJSON *d = js_obj(m, "startDate"); int y = (int)js_num(d, "year", 0); o->date = y * 10000 + (int)js_num(d, "month", 0) * 100 + (int)js_num(d, "day", 0);
  const char *f = js_str(m, "format", ""), *s = js_str(m, "status", ""); o->off = !strcmp(f, "MUSIC") || js_bool(m, "isAdult", 0) || (strcmp(s, "FINISHED") && strcmp(s, "RELEASING")) || !y; o->o.film = !strcmp(f, "MOVIE"); o->o.extra = !strcmp(f, "OVA") || !strcmp(f, "SPECIAL") || (side && !o->o.film);
  snprintf(o->o.name, sizeof o->o.name, "%s", title_of(m)); snprintf(o->o.cover, sizeof o->o.cover, "%s", js_str(js_obj(m, "coverImage"), "extraLarge", "")); snprintf(o->o.info, sizeof o->o.info, "%s \xc2\xb7 %d%s", o->o.film ? "Filme" : !strcmp(f, "OVA") ? "OVA" : !strcmp(f, "SPECIAL") ? "Especial" : "S\xc3\xa9rie", y, !strcmp(s, "RELEASING") ? " \xc2\xb7 No ar" : o->o.extra ? " \xc2\xb7 Pode pular" : ""); return o; }
static void on_od(int st, const unsigned char *b, size_t len, void *ud) { (void)len; if ((unsigned)(uintptr_t)ud != (unsigned)atoi(OD.im + 2) || OD.st != 2) return; cJSON *j = st == 200 ? net_json(b) : NULL; const cJSON *pg = js_obj(js_obj(j, "data"), "Page"), *m, *e; if (!pg) { net_json_free(j); OD.st = 4; OD.at = app_now(); gen++; return; }
  OD.nask = 0; cJSON_ArrayForEach(m, js_arr(pg, "media")) od_node(m, 0);
  cJSON_ArrayForEach(m, js_arr(pg, "media")) cJSON_ArrayForEach(e, js_arr(js_obj(m, "relations"), "edges")) { const char *rt = js_str(e, "relationType", ""); const cJSON *nd = js_obj(e, "node"); int side = !strcmp(rt, "SIDE_STORY"); if (strcmp(js_str(nd, "type", ""), "ANIME") || (!side && strcmp(rt, "SEQUEL") && strcmp(rt, "PREQUEL") && strcmp(rt, "PARENT"))) continue; ON *o = od_node(nd, side); if (o && !side && OD.nask < 25) OD.ask[OD.nask++] = o->al; }
  net_json_free(j); if (OD.nask && ++OD.round < 5) { rel_query(OD.ask, OD.nask, on_od, ud); return; }
  int ids[NON]; for (int i = 0; i < OD.n; i++) ids[i] = OD.v[i].al; map_ask(ids, OD.n, od_built, ud); }
int anix_order(const char *im, const AniOrd **out) { *out = NULL; if (!im || strncmp(im, "tt", 2) || strlen(im) > 15) return 0;
  if (strcmp(OD.im, im) || (OD.st == 4 && app_now() - OD.at > 60)) { memset(&OD, 0, sizeof OD); snprintf(OD.im, sizeof OD.im, "%s", im); OD.fr = fr_want(im); OD.st = 1; }
  if (OD.st == 1) { Fr *f = fr_want(im); if (!f || f->st == 3) { OD.st = 4; OD.at = app_now(); return 0; } if (f->st == 1) return -1; OD.nask = 0; for (int i = 0; i < f->n && OD.nask < 25; i++) if (f->al[i]) OD.ask[OD.nask++] = f->al[i]; if (!OD.nask) { OD.st = 3; return 0; } OD.st = 2; rel_query(OD.ask, OD.nask, on_od, (void *)(uintptr_t)(unsigned)atoi(im + 2)); }
  if (OD.st == 2) return -1; if (OD.st == 4) return 0; *out = OD.out; return OD.nout; }

void anix_tick(void) {
  fj_tick(); if (!seen || player_open()) return;
  if (lib_version() != scanLv || !scanAt || app_now() - scanAt > 1800) { if (!scanAt || app_now() - scanAt > 2) scan(); }
  if (recDirty) { static double at; if (app_now() - at > 1.2) { at = app_now(); recDirty = 0; changed(1); } } /* (the answers of a moment together: the rows are built once) */
  sq_tick();
}
