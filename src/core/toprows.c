#include "core/toprows.h"
#include "core/tmdb.h"
#include "core/i18n.h"
#include "core/store.h"
#include "core/json.h"
#include "core/app.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>

#define MAXT 20
typedef struct { Item it; int tm, tv, done; } TR;
typedef struct { TR r[MAXT]; int n, wait; unsigned gen; double askedAt; ItemList ready; int kind; } TRow; /* kind 0 Top 10, 1 coming soon */
static TRow TOP = { .kind = 0 }, SOON = { .kind = 1 };
extern void board_invalidate(void);

static void today(char *o, size_t n, int fwd) { time_t t = time(NULL) + (time_t)fwd * 86400; struct tm tm; localtime_r(&t, &tm); strftime(o, n, "%Y-%m-%d", &tm); }
/* Top 10: yesterday's places kept ("top10Prev": the day before's list, "top10Cur": today's), so each title shows its move */
static void top_moves(TRow *R) {
  char d[16]; today(d, sizeof d, 0);
  const cJSON *cur = store_node("top10Cur");
  if (strcmp(js_str(cur, "day", ""), d)) { if (cur && *js_str(cur, "day", "")) store_set_node("top10Prev", cJSON_Duplicate(cur, 1)); } /* a new day: what was today is now yesterday */
  const cJSON *prev = store_node("top10Prev"); const cJSON *ids = js_arr(prev, "ids");
  cJSON *now = cJSON_CreateObject(); cJSON_AddStringToObject(now, "day", d); cJSON *arr = cJSON_AddArrayToObject(now, "ids");
  for (int i = 0; i < R->ready.n; i++) { Item *it = &R->ready.items[i]; cJSON_AddItemToArray(arr, cJSON_CreateString(it->id));
    int was = -1, k = 0; const cJSON *e; cJSON_ArrayForEach(e, ids) { if (cJSON_IsString(e) && !strcmp(e->valuestring, it->id)) { was = k; break; } k++; }
    char nm[256]; snprintf(nm, sizeof nm, "%d. %s", i + 1, it->name); snprintf(it->name, sizeof it->name, "%s", nm);
    if (!cJSON_GetArraySize(ids)) it->tag[0] = 0; /* (no yesterday yet: just the places) */
    else if (was < 0) snprintf(it->tag, sizeof it->tag, "%s", T("New in the Top 10"));
    else if (was > i) snprintf(it->tag, sizeof it->tag, "\xe2\x96\xb2 %d", was - i);
    else if (was < i) snprintf(it->tag, sizeof it->tag, "\xe2\x96\xbc %d", i - was);
    else snprintf(it->tag, sizeof it->tag, "%s", T("Same place")); }
  store_set_node("top10Cur", now);
}
static int cmp_day(const void *a, const void *b) { const TR *x = a, *y = b; return strcmp(x->it.metaLine, y->it.metaLine); }
static void assemble(TRow *R) {
  if (R->kind == 1) qsort(R->r, (size_t)R->n, sizeof *R->r, cmp_day);
  itemlist_clear(&R->ready); R->ready.items = calloc(MAXT, sizeof(Item)); if (!R->ready.items) return;
  for (int i = 0; i < R->n && R->ready.n < (R->kind ? 16 : 10); i++) if (R->r[i].done == 1) R->ready.items[R->ready.n++] = R->r[i].it;
  if (R->kind == 0) top_moves(R);
  else for (int i = 0; i < R->ready.n; i++) { Item *it = &R->ready.items[i]; struct tm tm; memset(&tm, 0, sizeof tm); /* the day it opens, as an Upcoming card's badge */
    if (sscanf(it->metaLine, "%d-%d-%d", &tm.tm_year, &tm.tm_mon, &tm.tm_mday) == 3) { tm.tm_year -= 1900; tm.tm_mon -= 1; tm.tm_hour = 12; it->airAt = (double)mktime(&tm); }
    char y[8]; snprintf(y, sizeof y, "%.4s", it->metaLine); snprintf(it->metaLine, sizeof it->metaLine, "%s", y); }
  fprintf(stderr, "[toprows] %s: %d titles\n", R->kind ? "soon" : "top10", R->ready.n); board_invalidate();
}
static TRow *row_of(uintptr_t ud) { return (ud & 1) ? &SOON : &TOP; }
static void on_ext(int st, const unsigned char *b, size_t len, void *ud) {
  (void)len; uintptr_t u = (uintptr_t)ud; TRow *R = row_of(u); unsigned g = (unsigned)(u >> 9); int i = (int)((u >> 1) & 0xff); if (g != (R->gen & 0x7fffff) || i >= R->n) return;
  cJSON *j = st == 200 ? net_json(b) : NULL; const char *im = js_str(j, "imdb_id", "");
  if (im && !strncmp(im, "tt", 2)) { snprintf(R->r[i].it.id, sizeof R->r[i].it.id, "%s", im); R->r[i].done = 1; } else R->r[i].done = 2;
  net_json_free(j); if (--R->wait == 0) assemble(R);
}
static void on_list(int st, const unsigned char *b, size_t len, void *ud) {
  (void)len; uintptr_t u = (uintptr_t)ud; TRow *R = row_of(u); unsigned g = (unsigned)(u >> 1); if (g != (R->gen & 0x7fffff)) return;
  cJSON *j = st == 200 ? net_json(b) : NULL; const cJSON *m; char d0[16]; today(d0, sizeof d0, 1);
  cJSON_ArrayForEach(m, js_arr(j, "results")) { if (R->n >= MAXT) break; const char *pp = js_str(m, "poster_path", ""); if (!*pp) continue;
    const char *mt = js_str(m, "media_type", "movie"); if (R->kind == 0 && strcmp(mt, "movie") && strcmp(mt, "tv")) continue;
    int tv = R->kind == 0 && !strcmp(mt, "tv"); const char *rd = js_str(m, tv ? "first_air_date" : "release_date", "");
    if (R->kind == 1 && strcmp(rd, d0) < 0) continue; /* (coming soon: from tomorrow on) */
    TR *r = &R->r[R->n]; memset(r, 0, sizeof *r); r->tm = (int)js_num(m, "id", 0); r->tv = tv; if (!r->tm) continue;
    snprintf(r->it.type, sizeof r->it.type, "%s", tv ? "series" : "movie"); snprintf(r->it.name, sizeof r->it.name, "%s", js_str(m, tv ? "name" : "title", ""));
    snprintf(r->it.poster, sizeof r->it.poster, "https://image.tmdb.org/t/p/w342%s", pp);
    { const char *bp = js_str(m, "backdrop_path", ""); if (*bp) snprintf(r->it.background, sizeof r->it.background, "https://image.tmdb.org/t/p/w1280%s", bp); }
    snprintf(r->it.description, sizeof r->it.description, "%s", js_str(m, "overview", ""));
    snprintf(r->it.metaLine, sizeof r->it.metaLine, "%s", R->kind ? rd : (strlen(rd) >= 4 ? (char[8]){ rd[0], rd[1], rd[2], rd[3], 0 } : ""));
    R->n++; }
  net_json_free(j);
  R->wait = R->n; if (!R->n) return;
  for (int i = 0; i < R->n; i++) { char p[64]; snprintf(p, sizeof p, "/%s/%d/external_ids", R->r[i].tv ? "tv" : "movie", R->r[i].tm);
    if (!tmdb_request(p, on_ext, (void *)(uintptr_t)(((R->gen & 0x7fffff) << 9) | ((unsigned)i << 1) | (unsigned)R->kind))) { R->r[i].done = 2; if (--R->wait == 0) assemble(R); } }
}
static void ask(TRow *R) {
  if (!tmdb_has_key()) return;
  R->askedAt = app_now(); R->gen++; R->n = 0; char p[400], a[16], z[16];
  if (R->kind == 0) snprintf(p, sizeof p, "/trending/all/day?language=%s", i18n_lang());
  else { today(a, sizeof a, 1); today(z, sizeof z, 60); snprintf(p, sizeof p, "/discover/movie?language=%s&region=BR&sort_by=popularity.desc&with_release_type=2|3&release_date.gte=%s&release_date.lte=%s", i18n_lang(), a, z); }
  tmdb_request(p, on_list, (void *)(uintptr_t)(((R->gen & 0x7fffff) << 1) | (unsigned)R->kind));
}
static int give(TRow *R, ItemList *out, const char *key, double every) {
  memset(out, 0, sizeof *out);
  if (!strcmp(store_get(key, "true"), "false")) return 0;
  if (!R->askedAt || app_now() - R->askedAt > every) ask(R);
  if (!R->ready.n) return 0;
  out->items = calloc((size_t)R->ready.n, sizeof(Item)); if (!out->items) return 0;
  memcpy(out->items, R->ready.items, (size_t)R->ready.n * sizeof(Item)); out->n = R->ready.n; return out->n;
}
int top10_items(ItemList *out) { return give(&TOP, out, "homeTop10", 3 * 3600); }
int soon_items(ItemList *out) { return give(&SOON, out, "homeSoon", 12 * 3600); }
