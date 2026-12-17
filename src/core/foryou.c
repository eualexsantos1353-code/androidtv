#include "core/foryou.h"
#include "core/tmdb.h"
#include "core/i18n.h"
#include "core/store.h"
#include "core/json.h"
#include "core/app.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#define NSEED 8
#define NCAND 160
#define NOUT 20
typedef struct { Item it; int tm, tv, hits; double sc; int done; } Cand;
static struct { Cand c[NCAND]; int nc, seedsLeft, wait; unsigned gen; double askedAt; char seedId[NSEED][24]; double seedW[NSEED]; int nseed;
  Cand *pick[NOUT]; int npick; ItemList ready; } F;
extern void board_invalidate(void);
#define G24 (F.gen & 0xffffff)

void foryou_seed(const char *type, const char *id, const char *name) {
  if (!id || strncmp(id, "tt", 2)) return;
  cJSON *n = cJSON_CreateArray(), *o = cJSON_CreateObject(); cJSON_AddStringToObject(o, "id", id); cJSON_AddStringToObject(o, "type", type ? type : "movie"); cJSON_AddStringToObject(o, "name", name ? name : "");
  cJSON_AddItemToArray(n, o); const cJSON *e; int c = 1;
  cJSON_ArrayForEach(e, store_node("tasteSeeds")) { if (c >= 12) break; if (!strcmp(js_str(e, "id", ""), id)) continue; cJSON_AddItemToArray(n, cJSON_Duplicate(e, 1)); c++; }
  store_set_node("tasteSeeds", n); F.askedAt = 0;
}
static int is_seed(const char *id) { for (int i = 0; i < F.nseed; i++) if (!strcmp(F.seedId[i], id)) return 1; return 0; }
static void assemble(void) {
  itemlist_clear(&F.ready); F.ready.items = calloc(NOUT, sizeof(Item)); if (!F.ready.items) return;
  for (int i = 0; i < F.npick; i++) { Cand *c = F.pick[i]; if (c->done == 1 && !lib_has(c->it.id) && !is_seed(c->it.id)) F.ready.items[F.ready.n++] = c->it; }
  fprintf(stderr, "[foryou] %d titles from %d seeds\n", F.ready.n, F.nseed); board_invalidate();
}
static void on_ext(int st, const unsigned char *b, size_t len, void *ud) {
  (void)len; unsigned g = (unsigned)((uintptr_t)ud >> 8); int i = (int)((uintptr_t)ud & 0xff); if (g != G24 || i >= F.npick) return;
  cJSON *j = st == 200 ? net_json(b) : NULL; const char *im = js_str(j, "imdb_id", "");
  if (im && !strncmp(im, "tt", 2)) { snprintf(F.pick[i]->it.id, sizeof F.pick[i]->it.id, "%s", im); F.pick[i]->done = 1; } else F.pick[i]->done = 2;
  net_json_free(j); if (--F.wait == 0) assemble();
}
static int by_score(const void *a, const void *b) { const Cand *x = *(Cand *const *)a, *y = *(Cand *const *)b; return x->sc < y->sc ? 1 : x->sc > y->sc ? -1 : 0; }
static void seeds_done(void) {
  Cand *all[NCAND]; int n = 0; for (int i = 0; i < F.nc; i++) all[n++] = &F.c[i];
  qsort(all, n, sizeof *all, by_score); F.npick = 0;
  for (int i = 0; i < n && F.npick < NOUT; i++) F.pick[F.npick++] = all[i];
  F.wait = F.npick; if (!F.npick) { assemble(); return; }
  for (int i = 0; i < F.npick; i++) { char p[64]; snprintf(p, sizeof p, "/%s/%d/external_ids", F.pick[i]->tv ? "tv" : "movie", F.pick[i]->tm);
    if (!tmdb_request(p, on_ext, (void *)(uintptr_t)((G24 << 8) | (unsigned)i))) { F.pick[i]->done = 2; if (--F.wait == 0) assemble(); } }
}
static void seed_over(void) { if (--F.seedsLeft == 0) seeds_done(); }
static void on_recs(int st, const unsigned char *b, size_t len, void *ud) {
  (void)len; unsigned g = (unsigned)((uintptr_t)ud >> 5); int s = (int)(((uintptr_t)ud >> 1) & 15), tv = (int)((uintptr_t)ud & 1); if (g != G24) return;
  cJSON *j = st == 200 ? net_json(b) : NULL; const cJSON *m; int rank = 0; double w = s < F.nseed ? F.seedW[s] : 1;
  cJSON_ArrayForEach(m, js_arr(j, "results")) { const char *pp = js_str(m, "poster_path", ""); int id = (int)js_num(m, "id", 0); rank++; if (!*pp || !id) continue;
    int isTv = !strcmp(js_str(m, "media_type", tv ? "tv" : "movie"), "tv"); double add = w * (1.0 - rank / 45.0) * (0.6 + js_num(m, "vote_average", 6) / 25.0);
    Cand *c = NULL; for (int i = 0; i < F.nc; i++) if (F.c[i].tm == id && F.c[i].tv == isTv) { c = &F.c[i]; break; }
    if (c) { c->hits++; c->sc += add * (1 + 0.5 * (c->hits - 1)); continue; } /* (the same title for several of your seeds: it is really your taste) */
    if (F.nc >= NCAND) continue; c = &F.c[F.nc++]; memset(c, 0, sizeof *c); c->tm = id; c->tv = isTv; c->hits = 1; c->sc = add;
    snprintf(c->it.type, sizeof c->it.type, "%s", isTv ? "series" : "movie"); snprintf(c->it.name, sizeof c->it.name, "%s", js_str(m, isTv ? "name" : "title", ""));
    snprintf(c->it.poster, sizeof c->it.poster, "https://image.tmdb.org/t/p/w342%s", pp);
    { const char *bp = js_str(m, "backdrop_path", ""); if (*bp) snprintf(c->it.background, sizeof c->it.background, "https://image.tmdb.org/t/p/w1280%s", bp); }
    snprintf(c->it.description, sizeof c->it.description, "%s", js_str(m, "overview", ""));
    { const char *d = js_str(m, isTv ? "first_air_date" : "release_date", ""); if (strlen(d) >= 4) snprintf(c->it.metaLine, sizeof c->it.metaLine, "%.4s", d); } }
  net_json_free(j); seed_over();
}
static void on_find(int st, const unsigned char *b, size_t len, void *ud) {
  (void)len; unsigned g = (unsigned)((uintptr_t)ud >> 4); int s = (int)((uintptr_t)ud & 15); if (g != G24) return;
  cJSON *j = st == 200 ? net_json(b) : NULL; int tv = 0; const cJSON *hit = cJSON_GetArrayItem(js_arr(j, "movie_results"), 0);
  if (!hit) { hit = cJSON_GetArrayItem(js_arr(j, "tv_results"), 0); tv = 1; }
  int id = hit ? (int)js_num(hit, "id", 0) : 0; net_json_free(j); if (!id) { seed_over(); return; }
  char p[160]; snprintf(p, sizeof p, "/%s/%d/recommendations?language=%s", tv ? "tv" : "movie", id, i18n_lang());
  if (!tmdb_request(p, on_recs, (void *)(uintptr_t)((G24 << 5) | ((unsigned)s << 1) | (unsigned)tv))) seed_over();
}
static void add_seed(const char *id, double w) { if (F.nseed >= NSEED || strncmp(id, "tt", 2)) return; for (int i = 0; i < F.nseed; i++) if (!strcmp(F.seedId[i], id)) { if (w > F.seedW[i]) F.seedW[i] = w; return; }
  snprintf(F.seedId[F.nseed], sizeof F.seedId[0], "%s", id); F.seedW[F.nseed++] = w; }
static void ask(void) {
  if (!tmdb_has_key()) return;
  F.askedAt = app_now(); F.gen++; F.nc = 0; F.nseed = 0; F.npick = 0;
  const cJSON *e; int k = 0;
  cJSON_ArrayForEach(e, store_node("diary")) { if (k++ >= 40) break; int st = (int)js_num(e, "stars", 0); if (st >= 4) add_seed(js_str(e, "id", ""), st == 5 ? 3 : 2); } /* (the stars you gave: good ones weigh most) */
  cJSON_ArrayForEach(e, store_node("tasteSeeds")) add_seed(js_str(e, "id", ""), 1);
  { const char *b = js_str(store_node("becauseOf"), "id", ""); if (*b) add_seed(b, 1); }
  if (F.nseed < 2) { F.nseed = 0; return; } /* (one title is "Because you watched": this row is for a taste) */
  F.seedsLeft = F.nseed;
  for (int i = 0; i < F.nseed; i++) { char p[96]; snprintf(p, sizeof p, "/find/%s?external_source=imdb_id", F.seedId[i]);
    if (!tmdb_request(p, on_find, (void *)(uintptr_t)((G24 << 4) | (unsigned)i))) seed_over(); }
}
int foryou_items(ItemList *out, char *title, size_t cap) {
  memset(out, 0, sizeof *out); if (title && cap) title[0] = 0;
  if (!strcmp(store_get("homeForYou", "true"), "false")) return 0;
  if (!F.askedAt || app_now() - F.askedAt > 12 * 3600) ask();
  if (!F.ready.n) return 0;
  out->items = calloc((size_t)F.ready.n, sizeof(Item)); if (!out->items) return 0;
  memcpy(out->items, F.ready.items, (size_t)F.ready.n * sizeof(Item)); out->n = F.ready.n;
  if (title && cap) snprintf(title, cap, "%s", T("For you"));
  return out->n;
}
