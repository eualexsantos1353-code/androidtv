/* etapa-119: the Anime tab (in the TV tab's place): TMDB discover, Animation from Japan: popular, airing this
   week, new seasons, best rated, films. Each title is found by its IMDb id (external_ids), as Top 10's are, so
   the addons' streams and the library work as for any other title; the ones with none are left out */
#include "core/anime.h"
#include "core/tmdb.h"
#include "core/i18n.h"
#include "core/json.h"
#include "core/app.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>

#define MAXA 20
typedef struct { Item it; int tm, done; } AR;
typedef struct { AR r[MAXA]; int n, wait; unsigned gen; double askedAt; ItemList ready; } ARow;
static ARow R[ANIME_ROWS];
static const char *TITLES[ANIME_ROWS] = { "Popular anime", "New episodes this week", "New anime", "Best rated anime", "Anime films" };
const char *anime_title(int row) { return row >= 0 && row < ANIME_ROWS ? TITLES[row] : ""; }
int anime_wide(int row) { return row == 1; }
extern void board_anime_ready(void);

static void day(char *o, size_t n, int fwd) { time_t t = time(NULL) + (time_t)fwd * 86400; struct tm tm; localtime_r(&t, &tm); strftime(o, n, "%Y-%m-%d", &tm); }
static void assemble(int k) {
  ARow *A = &R[k]; itemlist_clear(&A->ready); A->ready.items = calloc(MAXA, sizeof(Item)); if (!A->ready.items) return;
  for (int i = 0; i < A->n; i++) if (A->r[i].done == 1) A->ready.items[A->ready.n++] = A->r[i].it;
  A->ready.total = A->ready.n; fprintf(stderr, "[anime] %s: %d titles\n", TITLES[k], A->ready.n); board_anime_ready();
}
static void on_ext(int st, const unsigned char *b, size_t len, void *ud) {
  (void)len; uintptr_t u = (uintptr_t)ud; int k = (int)(u & 7), i = (int)((u >> 3) & 0xff); unsigned g = (unsigned)(u >> 11); ARow *A = &R[k];
  if (g != (A->gen & 0xfffff) || i >= A->n) return;
  cJSON *j = st == 200 ? net_json(b) : NULL; const char *im = js_str(j, "imdb_id", ""); if (!*im) im = js_str(js_obj(j, "external_ids"), "imdb_id", "");
  if (k == 1) { const cJSON *ne = js_obj(j, "next_episode_to_air"); const char *ad = js_str(ne, "air_date", ""); int y, mo, d; /* etapa-125 (as Hiemal's schedule): the day and the episode coming */
    if (sscanf(ad, "%d-%d-%d", &y, &mo, &d) == 3) { struct tm tm; memset(&tm, 0, sizeof tm); tm.tm_year = y - 1900; tm.tm_mon = mo - 1; tm.tm_mday = d; tm.tm_hour = 12; mktime(&tm);
      static const char *wd[7] = { "Dom", "Seg", "Ter", "Qua", "Qui", "Sex", "S\xc3\xa1""b" }; time_t now = time(NULL); struct tm tn; localtime_r(&now, &tn);
      int today = tm.tm_year == tn.tm_year && tm.tm_yday == tn.tm_yday; snprintf(A->r[i].it.tag, sizeof A->r[i].it.tag, "%s \xc2\xb7 Ep %d", today ? "Hoje" : wd[tm.tm_wday], (int)js_num(ne, "episode_number", 0)); } }
  if (im && !strncmp(im, "tt", 2)) { snprintf(A->r[i].it.id, sizeof A->r[i].it.id, "%s", im); A->r[i].done = 1; } else A->r[i].done = 2;
  net_json_free(j); if (--A->wait == 0) assemble(k);
}
static void on_list(int st, const unsigned char *b, size_t len, void *ud) {
  (void)len; uintptr_t u = (uintptr_t)ud; int k = (int)(u & 7); unsigned g = (unsigned)(u >> 3); ARow *A = &R[k]; if (g != (A->gen & 0xfffff)) return;
  int film = k == 4; cJSON *j = st == 200 ? net_json(b) : NULL; const cJSON *m;
  cJSON_ArrayForEach(m, js_arr(j, "results")) { if (A->n >= MAXA) break; const char *pp = js_str(m, "poster_path", ""); if (!*pp) continue;
    AR *r = &A->r[A->n]; memset(r, 0, sizeof *r); r->tm = (int)js_num(m, "id", 0); if (!r->tm) continue;
    snprintf(r->it.type, sizeof r->it.type, "%s", film ? "movie" : "series"); snprintf(r->it.name, sizeof r->it.name, "%s", js_str(m, film ? "title" : "name", ""));
    snprintf(r->it.poster, sizeof r->it.poster, "https://image.tmdb.org/t/p/w342%s", pp);
    { const char *bp = js_str(m, "backdrop_path", ""); if (*bp) snprintf(r->it.background, sizeof r->it.background, "https://image.tmdb.org/t/p/w1280%s", bp); }
    snprintf(r->it.description, sizeof r->it.description, "%s", js_str(m, "overview", ""));
    const char *rd = js_str(m, film ? "release_date" : "first_air_date", ""); if (strlen(rd) >= 4) snprintf(r->it.metaLine, sizeof r->it.metaLine, "%.4s", rd);
    A->n++; }
  net_json_free(j);
  A->wait = A->n; if (!A->n) return;
  for (int i = 0; i < A->n; i++) { char p[96]; if (k == 1) snprintf(p, sizeof p, "/tv/%d?append_to_response=external_ids", A->r[i].tm); else snprintf(p, sizeof p, "/%s/%d/external_ids", film ? "movie" : "tv", A->r[i].tm);
    if (!tmdb_request(p, on_ext, (void *)(uintptr_t)(((A->gen & 0xfffff) << 11) | ((unsigned)i << 3) | (unsigned)k))) { A->r[i].done = 2; if (--A->wait == 0) assemble(k); } }
}
static void ask(int k) {
  if (!tmdb_has_key()) return; ARow *A = &R[k];
  A->askedAt = app_now(); A->gen++; A->n = 0; char p[400], a[16], z[16];
  /* etapa-120: only anime, no cartoons: TMDB's "anime" keyword (210024), made in Japan, and for series not the Kids genre (10762) */
  const char *base = k == 4 ? "with_genres=16&with_keywords=210024&with_original_language=ja&include_adult=false"
                            : "with_genres=16&with_keywords=210024&with_original_language=ja&with_origin_country=JP&without_genres=10762&include_adult=false";
  if (k == 0) snprintf(p, sizeof p, "/discover/tv?language=%s&%s&sort_by=popularity.desc", i18n_lang(), base);
  else if (k == 1) { day(a, sizeof a, -6); day(z, sizeof z, 1); snprintf(p, sizeof p, "/discover/tv?language=%s&%s&sort_by=popularity.desc&air_date.gte=%s&air_date.lte=%s", i18n_lang(), base, a, z); }
  else if (k == 2) { day(a, sizeof a, -150); snprintf(p, sizeof p, "/discover/tv?language=%s&%s&sort_by=popularity.desc&first_air_date.gte=%s", i18n_lang(), base, a); }
  else if (k == 3) snprintf(p, sizeof p, "/discover/tv?language=%s&%s&sort_by=vote_average.desc&vote_count.gte=400", i18n_lang(), base);
  else snprintf(p, sizeof p, "/discover/movie?language=%s&%s&sort_by=popularity.desc", i18n_lang(), base);
  tmdb_request(p, on_list, (void *)(uintptr_t)(((A->gen & 0xfffff) << 3) | (unsigned)k));
}
int anime_items(int k, ItemList *out) {
  memset(out, 0, sizeof *out); if (k < 0 || k >= ANIME_ROWS) return 0; ARow *A = &R[k];
  if (!A->askedAt || app_now() - A->askedAt > 6 * 3600) ask(k); /* (asked again with the app open: a new version starts empty) */
  if (!A->ready.n) return 0;
  out->items = calloc((size_t)A->ready.n, sizeof(Item)); if (!out->items) return 0;
  memcpy(out->items, A->ready.items, (size_t)A->ready.n * sizeof(Item)); out->n = out->total = A->ready.n; return out->n;
}
