#include "core/myrows.h"
#include "core/tmdb.h"
#include "core/i18n.h"
#include "core/store.h"
#include "core/json.h"
#include "core/app.h"
#include "core/httpd.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <ctype.h>

#define MAXMR 8
#define PER 20
typedef struct { char name[64], t[8], g[16], p[16], l[8], a[8], b[8], r[8], s[24]; } Def;
typedef struct { Item it; int tm; } Pend;
static struct { Def d[MAXMR]; int n, serial, inited; struct { Pend p[PER]; int np, wait; unsigned gen; double askedAt; ItemList ready; } R[MAXMR]; } M;
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER; static char phoneQ[1200]; static int phoneSeq, phoneSeen;
extern void board_invalidate(void);

static void save(void) { cJSON *a = cJSON_CreateArray();
  for (int i = 0; i < M.n; i++) { Def *d = &M.d[i]; cJSON *o = cJSON_CreateObject(); cJSON_AddStringToObject(o, "n", d->name); cJSON_AddStringToObject(o, "t", d->t); cJSON_AddStringToObject(o, "g", d->g);
    cJSON_AddStringToObject(o, "p", d->p); cJSON_AddStringToObject(o, "l", d->l); cJSON_AddStringToObject(o, "a", d->a); cJSON_AddStringToObject(o, "b", d->b); cJSON_AddStringToObject(o, "r", d->r); cJSON_AddStringToObject(o, "s", d->s); cJSON_AddItemToArray(a, o); }
  store_set_node("myRows", a); M.serial++; }
static int clean(const char *in, char *out, size_t cap, const char *allow) { size_t k = 0; for (const char *p = in; *p && k + 1 < cap; p++) if (isalnum((unsigned char)*p) || (allow && strchr(allow, *p))) out[k++] = *p; out[k] = 0; return (int)k; }
static void qget(const char *q, const char *name, char *out, size_t cap) { /* a query's value, %-decoded */
  out[0] = 0; size_t nl = strlen(name); const char *p = q;
  while (p && *p) { if (!strncmp(p, name, nl) && p[nl] == '=') { p += nl + 1; size_t k = 0;
      while (*p && *p != '&' && k + 1 < cap) { if (*p == '+') { out[k++] = ' '; p++; } else if (*p == '%' && isxdigit((unsigned char)p[1]) && isxdigit((unsigned char)p[2])) { char h[3] = { p[1], p[2], 0 }; out[k++] = (char)strtol(h, NULL, 16); p += 3; } else out[k++] = *p++; }
      out[k] = 0; return; }
    p = strchr(p, '&'); if (p) p++; } }
static int from_phone(const char *q) { if (!q || strlen(q) >= sizeof phoneQ) return 0; char n[80]; qget(q, "n", n, sizeof n); if (!n[0]) return 0;
  pthread_mutex_lock(&mu); snprintf(phoneQ, sizeof phoneQ, "%s", q); phoneSeq++; pthread_mutex_unlock(&mu); return 1; }
static void add_from(const char *q) {
  if (M.n >= MAXMR) return; Def d; memset(&d, 0, sizeof d); char raw[96];
  qget(q, "n", raw, sizeof raw); { size_t k = 0; for (const char *p = raw; *p && k + 1 < sizeof d.name; p++) if ((unsigned char)*p >= 32 && *p != '<' && *p != '>') d.name[k++] = *p; d.name[k] = 0; } if (!d.name[0]) return;
  qget(q, "t", raw, sizeof raw); snprintf(d.t, sizeof d.t, "%s", !strcmp(raw, "tv") ? "tv" : "movie");
  qget(q, "g", raw, sizeof raw); clean(raw, d.g, sizeof d.g, "|,"); qget(q, "p", raw, sizeof raw); clean(raw, d.p, sizeof d.p, "|");
  qget(q, "l", raw, sizeof raw); clean(raw, d.l, sizeof d.l, NULL); qget(q, "a", raw, sizeof raw); clean(raw, d.a, sizeof d.a, NULL); qget(q, "b", raw, sizeof raw); clean(raw, d.b, sizeof d.b, NULL);
  qget(q, "r", raw, sizeof raw); clean(raw, d.r, sizeof d.r, "."); qget(q, "s", raw, sizeof raw); clean(raw, d.s, sizeof d.s, "._");
  M.d[M.n] = d; memset(&M.R[M.n], 0, sizeof M.R[M.n]); M.n++; save(); board_invalidate();
  fprintf(stderr, "[myrows] a row added from the phone (%d now)\n", M.n); toast(!strncmp(i18n_lang(), "pt", 2) ? "Fileira criada: veja no In\xc3\xad" "cio" : "Row made: see Home", 2500, NULL); }
int myrows_add_query(const char *q) { myrows_init(); if (M.n >= MAXMR) return 0; int n0 = M.n; add_from(q); return M.n > n0; } /* etapa-107 (the Retrospective's rows) */
void myrows_init(void) { if (M.inited) return; M.inited = 1; const cJSON *a = store_node("myRows"), *o;
  if (a) cJSON_ArrayForEach(o, a) { if (M.n >= MAXMR) break; Def *d = &M.d[M.n++]; memset(d, 0, sizeof *d);
    snprintf(d->name, sizeof d->name, "%s", js_str(o, "n", "")); snprintf(d->t, sizeof d->t, "%s", js_str(o, "t", "movie")); snprintf(d->g, sizeof d->g, "%s", js_str(o, "g", "")); snprintf(d->p, sizeof d->p, "%s", js_str(o, "p", ""));
    snprintf(d->l, sizeof d->l, "%s", js_str(o, "l", "")); snprintf(d->a, sizeof d->a, "%s", js_str(o, "a", "")); snprintf(d->b, sizeof d->b, "%s", js_str(o, "b", "")); snprintf(d->r, sizeof d->r, "%s", js_str(o, "r", "")); snprintf(d->s, sizeof d->s, "%s", js_str(o, "s", "")); }
  httpd_set_rows_handler(from_phone); }
void myrows_tick(void) { if (!M.inited) return; pthread_mutex_lock(&mu); int sq = phoneSeq; char q[1200]; snprintf(q, sizeof q, "%s", phoneQ); pthread_mutex_unlock(&mu); if (sq != phoneSeen) { phoneSeen = sq; add_from(q); } }
int myrows_count(void) { myrows_init(); return M.n; }
const char *myrows_name(int i) { return i >= 0 && i < M.n ? M.d[i].name : ""; }
int myrows_serial(void) { return M.serial; }
void myrows_remove(int i) { if (i < 0 || i >= M.n) return; itemlist_clear(&M.R[i].ready); memmove(&M.d[i], &M.d[i + 1], sizeof(Def) * (size_t)(M.n - i - 1)); memmove(&M.R[i], &M.R[i + 1], sizeof M.R[0] * (size_t)(M.n - i - 1)); M.n--; memset(&M.R[M.n], 0, sizeof M.R[0]); save(); board_invalidate(); }

static void assemble(int i) { itemlist_clear(&M.R[i].ready); M.R[i].ready.items = calloc(PER, sizeof(Item)); if (!M.R[i].ready.items) return;
  for (int k = 0; k < M.R[i].np; k++) if (!strncmp(M.R[i].p[k].it.id, "tt", 2)) M.R[i].ready.items[M.R[i].ready.n++] = M.R[i].p[k].it;
  M.R[i].ready.total = M.R[i].ready.n; fprintf(stderr, "[myrows] row %d: %d titles\n", i + 1, M.R[i].ready.n); board_invalidate(); }
#define UD(i, k) ((void *)(uintptr_t)(((M.R[i].gen & 0xffffu) << 12) | ((unsigned)(i) << 6) | (unsigned)(k)))
static int ud_ok(void *ud, int *i, int *k) { unsigned u = (unsigned)(uintptr_t)ud; *i = (int)((u >> 6) & 63); *k = (int)(u & 63); return *i < M.n && ((u >> 12) & 0xffffu) == (M.R[*i].gen & 0xffffu) && *k < PER; }
static void on_ext(int st, const unsigned char *b, size_t len, void *ud) { (void)len; int i, k; if (!ud_ok(ud, &i, &k)) return;
  cJSON *j = st == 200 ? net_json(b) : NULL; const char *im = js_str(j, "imdb_id", ""); if (im && !strncmp(im, "tt", 2)) snprintf(M.R[i].p[k].it.id, sizeof M.R[i].p[k].it.id, "%s", im); net_json_free(j);
  if (--M.R[i].wait == 0) assemble(i); }
static void on_list(int st, const unsigned char *b, size_t len, void *ud) { (void)len; int i, k; if (!ud_ok(ud, &i, &k)) return; int tv = !strcmp(M.d[i].t, "tv");
  cJSON *j = st == 200 ? net_json(b) : NULL; const cJSON *m; M.R[i].np = 0;
  cJSON_ArrayForEach(m, js_arr(j, "results")) { if (M.R[i].np >= PER) break; const char *pp = js_str(m, "poster_path", ""); int id = (int)js_num(m, "id", 0); if (!*pp || !id) continue;
    Pend *p = &M.R[i].p[M.R[i].np++]; memset(p, 0, sizeof *p); p->tm = id; snprintf(p->it.type, sizeof p->it.type, "%s", tv ? "series" : "movie");
    snprintf(p->it.name, sizeof p->it.name, "%s", js_str(m, tv ? "name" : "title", "")); snprintf(p->it.poster, sizeof p->it.poster, "https://image.tmdb.org/t/p/w342%s", pp);
    { const char *bp = js_str(m, "backdrop_path", ""); if (*bp) snprintf(p->it.background, sizeof p->it.background, "https://image.tmdb.org/t/p/w1280%s", bp); }
    snprintf(p->it.description, sizeof p->it.description, "%s", js_str(m, "overview", ""));
    { const char *d = js_str(m, tv ? "first_air_date" : "release_date", ""); if (strlen(d) >= 4) snprintf(p->it.metaLine, sizeof p->it.metaLine, "%.4s", d); } }
  net_json_free(j); M.R[i].wait = M.R[i].np; if (!M.R[i].np) { assemble(i); return; }
  for (int q = 0; q < M.R[i].np; q++) { char pth[64]; snprintf(pth, sizeof pth, "/%s/%d/external_ids", tv ? "tv" : "movie", M.R[i].p[q].tm); if (!tmdb_request(pth, on_ext, UD(i, q)) && --M.R[i].wait == 0) assemble(i); } }
static void ask(int i) { if (!tmdb_has_key()) return; Def *d = &M.d[i]; int tv = !strcmp(d->t, "tv"); M.R[i].askedAt = app_now(); M.R[i].gen++;
  char p[700]; int o = snprintf(p, sizeof p, "/discover/%s?language=%s&watch_region=BR&include_adult=false&sort_by=%s&vote_count.gte=%d", tv ? "tv" : "movie", i18n_lang(), d->s[0] ? d->s : "popularity.desc", !strcmp(d->s, "vote_average.desc") ? 200 : 20);
  if (d->g[0]) o += snprintf(p + o, sizeof p - o, "&with_genres=%s", d->g);
  if (d->p[0]) o += snprintf(p + o, sizeof p - o, "&with_watch_providers=%s&with_watch_monetization_types=flatrate", d->p);
  if (d->l[0]) o += snprintf(p + o, sizeof p - o, "&with_original_language=%s", d->l);
  if (d->a[0]) o += snprintf(p + o, sizeof p - o, tv ? "&first_air_date.gte=%s-01-01" : "&primary_release_date.gte=%s-01-01", d->a);
  if (d->b[0]) o += snprintf(p + o, sizeof p - o, tv ? "&first_air_date.lte=%s-12-31" : "&primary_release_date.lte=%s-12-31", d->b);
  if (d->r[0]) o += snprintf(p + o, sizeof p - o, "&vote_average.gte=%s", d->r);
  tmdb_request(p, on_list, UD(i, 0)); }
int myrows_items(int i, ItemList *out) { memset(out, 0, sizeof *out); myrows_init(); if (i < 0 || i >= M.n) return 0;
  if (!M.R[i].askedAt || app_now() - M.R[i].askedAt > 6 * 3600) ask(i);
  if (!M.R[i].ready.n) return 0; out->items = calloc((size_t)M.R[i].ready.n, sizeof(Item)); if (!out->items) return 0;
  memcpy(out->items, M.R[i].ready.items, (size_t)M.R[i].ready.n * sizeof(Item)); out->n = out->total = M.R[i].ready.n; return out->n; }
