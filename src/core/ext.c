/* etapa-95: Nuvio plugins (see ext.h). Repositories and plugins are remembered in the store ("extRepos", "extPlugins");
   each plugin's code sits in data_dir/ext/<key>.js. Reading a repository and running a plugin never happen on the
   drawing thread: a refresh has its own thread, the runs three workers. */
#include "core/ext.h"
#include "core/jsrt.h"
#include "core/json.h"
#include "core/store.h"
#include "core/tmdb.h"
#include "core/httpd.h"
#include "cJSON.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define MAXP 64
#define MAXR 12
#define RUN_MS 25000
typedef struct { char url[700], name[96]; int n, ok; } Repo;
static ExtPlugin P[MAXP]; static int np;
static Repo R[MAXR]; static int nr;
static int inited;
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static char lastErr[MAXP][160];               /* by plugin index, written by the workers */
static char phoneAdd[700]; static int phoneSeq, phoneSeen; /* /ext/set, from the server thread */
static int refreshing; static cJSON *refreshOut; /* the refresh thread's answer, taken by ext_tick */

static void cpy(char *d, size_t c, const char *s) { snprintf(d, c, "%s", s ? s : ""); }
static unsigned fnv(const char *s) { unsigned h = 2166136261u; for (; *s; s++) h = (h ^ (unsigned char)*s) * 16777619u; return h; }
static void ext_dir(char *out, size_t cap) { snprintf(out, cap, "%s/ext", store_data_dir()); mkdir(out, 0700); }
static void code_path(const char *key, char *out, size_t cap) { char d[600]; ext_dir(d, sizeof d); snprintf(out, cap, "%s/%s.js", d, key); }
static int exists(const char *p) { struct stat s; return !stat(p, &s) && s.st_size > 0; }

static int serial;
int ext_serial(void) { return serial; }
static void save(void) {
  serial++;
  cJSON *a = cJSON_CreateArray();
  for (int i = 0; i < nr; i++) { cJSON *o = cJSON_CreateObject(); cJSON_AddStringToObject(o, "url", R[i].url); cJSON_AddStringToObject(o, "name", R[i].name); cJSON_AddNumberToObject(o, "n", R[i].n); cJSON_AddNumberToObject(o, "ok", R[i].ok); cJSON_AddItemToArray(a, o); }
  store_set_node("extRepos", a);
  cJSON *b = cJSON_CreateArray();
  for (int i = 0; i < np; i++) { const ExtPlugin *p = &P[i]; cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "key", p->key); cJSON_AddStringToObject(o, "id", p->id); cJSON_AddStringToObject(o, "name", p->name); cJSON_AddStringToObject(o, "repo", p->repo);
    cJSON_AddStringToObject(o, "ver", p->ver); cJSON_AddStringToObject(o, "langs", p->langs); cJSON_AddStringToObject(o, "file", p->file);
    cJSON_AddNumberToObject(o, "types", p->types); cJSON_AddNumberToObject(o, "defOn", p->defOn); cJSON_AddItemToArray(b, o); }
  store_set_node("extPlugins", b);
}
static void load(void) {
  const cJSON *a = store_node("extRepos"), *o; nr = 0; np = 0;
  if (a) cJSON_ArrayForEach(o, a) { if (nr >= MAXR) break; Repo *r = &R[nr++]; cpy(r->url, sizeof r->url, js_str(o, "url", "")); cpy(r->name, sizeof r->name, js_str(o, "name", "")); r->n = (int)js_num(o, "n", 0); r->ok = (int)js_num(o, "ok", 0); }
  const cJSON *b = store_node("extPlugins");
  if (b) cJSON_ArrayForEach(o, b) { if (np >= MAXP) break; ExtPlugin *p = &P[np++]; memset(p, 0, sizeof *p);
    cpy(p->key, sizeof p->key, js_str(o, "key", "")); cpy(p->id, sizeof p->id, js_str(o, "id", "")); cpy(p->name, sizeof p->name, js_str(o, "name", "")); cpy(p->repo, sizeof p->repo, js_str(o, "repo", ""));
    cpy(p->ver, sizeof p->ver, js_str(o, "ver", "")); cpy(p->langs, sizeof p->langs, js_str(o, "langs", "")); cpy(p->file, sizeof p->file, js_str(o, "file", ""));
    p->types = (int)js_num(o, "types", 3); p->defOn = (int)js_num(o, "defOn", 1); char cp[700]; code_path(p->key, cp, sizeof cp); p->ready = exists(cp); }
}

/* ---- the phone page: a repository's address, handed to the drawing thread ---- */
static int from_phone(const char *url) {
  if (!url || strncmp(url, "http", 4) || strlen(url) >= sizeof phoneAdd || !net_url_public(url)) return 0;
  pthread_mutex_lock(&mu); cpy(phoneAdd, sizeof phoneAdd, url); phoneSeq++; pthread_mutex_unlock(&mu); return 1; }

/* ---- reading the repositories (own thread) ---- */
static unsigned char *get(const char *url, size_t max, size_t *len) {
  int st = 0; char fin[2048]; unsigned char *b = net_fetch_ex("GET", url, "Accept: */*\n", NULL, 0, max, 20000, &st, len, NULL, fin, sizeof fin);
  if (st != 200) { free(b); return NULL; } return b; }
static void resolve(const char *base, const char *rel, char *out, size_t cap) {
  if (!strncmp(rel, "http://", 7) || !strncmp(rel, "https://", 8)) { cpy(out, cap, rel); return; }
  char b[700]; cpy(b, sizeof b, base); char *q = strpbrk(b, "?#"); if (q) *q = 0;
  if (rel[0] == '/') { char *s = strstr(b, "://"); char *p = s ? strchr(s + 3, '/') : NULL; if (p) *p = 0; snprintf(out, cap, "%s%s", b, rel); return; }
  char *sl = strrchr(b, '/'); if (sl) sl[1] = 0; while (!strncmp(rel, "./", 2)) rel += 2; snprintf(out, cap, "%s%s", b, rel); }
typedef struct { char urls[MAXR][700]; int n; } RefJob;
static void *refresh_thread(void *arg) {
  RefJob *job = arg; cJSON *res = cJSON_CreateObject(), *repos = cJSON_AddArrayToObject(res, "repos"), *plugs = cJSON_AddArrayToObject(res, "plugins");
  for (int ri = 0; ri < job->n; ri++) { const char *ru = job->urls[ri]; cJSON *ro = cJSON_CreateObject(); cJSON_AddStringToObject(ro, "url", ru); cJSON_AddItemToArray(repos, ro);
    size_t len = 0; unsigned char *b = get(ru, 2u << 20, &len); cJSON *m = b ? cJSON_ParseWithLength((const char *)b, len) : NULL; free(b);
    if (!m) { cJSON_AddNumberToObject(ro, "ok", 0); fprintf(stderr, "[ext] repository %s: unreadable\n", ru); continue; }
    cJSON_AddStringToObject(ro, "name", js_str(m, "name", "")); cJSON_AddNumberToObject(ro, "ok", 1);
    const cJSON *list = js_arr(m, "scrapers"); if (!list) list = js_arr(m, "providers"); if (!list) list = js_arr(m, "plugins"); if (!list && cJSON_IsArray(m)) list = m;
    int n = 0; const cJSON *s; char rk[12]; snprintf(rk, sizeof rk, "%08x", fnv(ru));
    if (list) cJSON_ArrayForEach(s, list) { const char *id = js_str(s, "id", ""), *fn = js_str(s, "filename", js_str(s, "file", "")); if (!*id || !*fn) continue;
      int types = 0; const cJSON *t; cJSON_ArrayForEach(t, js_arr(s, "supportedTypes")) { if (!cJSON_IsString(t)) continue; if (!strcmp(t->valuestring, "movie")) types |= 1; if (!strcmp(t->valuestring, "tv") || !strcmp(t->valuestring, "series")) types |= 2; }
      if (!js_arr(s, "supportedTypes")) types = 3; if (!types) continue;
      int skip = 0; cJSON_ArrayForEach(t, js_arr(s, "disabledPlatforms")) if (cJSON_IsString(t) && (!strcmp(t->valuestring, "android") || !strcmp(t->valuestring, "tv") || !strcmp(t->valuestring, "androidtv"))) skip = 1; if (skip) continue;
      char key[48], sid[32]; size_t k = 0; for (const char *p = id; *p && k + 1 < sizeof sid; p++) sid[k++] = (*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') ? *p : '-'; sid[k] = 0;
      snprintf(key, sizeof key, "%s_%s", rk, sid);
      char furl[700]; resolve(ru, fn, furl, sizeof furl);
      size_t cl = 0; unsigned char *code = get(furl, 3u << 20, &cl); char cp[700]; code_path(key, cp, sizeof cp);
      if (code && cl) { char tmp[720]; snprintf(tmp, sizeof tmp, "%s.new", cp); FILE *f = fopen(tmp, "wb"); if (f) { fwrite(code, 1, cl, f); fclose(f); rename(tmp, cp); } }
      else fprintf(stderr, "[ext] %s: code not downloaded (%s)\n", id, furl);
      free(code);
      char langs[48] = ""; cJSON_ArrayForEach(t, js_arr(s, "contentLanguage")) if (cJSON_IsString(t) && strlen(langs) + strlen(t->valuestring) + 2 < sizeof langs) { if (langs[0]) strcat(langs, ","); strcat(langs, t->valuestring); }
      if (!langs[0]) cpy(langs, sizeof langs, js_str(s, "contentLanguage", ""));
      cJSON *o = cJSON_CreateObject(); cJSON_AddStringToObject(o, "key", key); cJSON_AddStringToObject(o, "id", id); cJSON_AddStringToObject(o, "name", js_str(s, "name", id));
      cJSON_AddStringToObject(o, "repo", js_str(m, "name", "")); cJSON_AddStringToObject(o, "ver", js_str(s, "version", "")); cJSON_AddStringToObject(o, "langs", langs); cJSON_AddStringToObject(o, "file", furl);
      cJSON_AddNumberToObject(o, "types", types); const cJSON *en = cJSON_GetObjectItemCaseSensitive(s, "enabled"); cJSON_AddNumberToObject(o, "defOn", en && cJSON_IsFalse(en) ? 0 : 1);
      cJSON_AddItemToArray(plugs, o); n++; }
    cJSON_AddNumberToObject(ro, "n", n); cJSON_Delete(m); }
  pthread_mutex_lock(&mu); refreshOut = res; pthread_mutex_unlock(&mu);
  free(job); return NULL; }
void ext_refresh(void) {
  ext_init(); if (refreshing) return;
  RefJob *j = calloc(1, sizeof *j); for (int i = 0; i < nr; i++) cpy(j->urls[j->n++], 700, R[i].url);
  refreshing = 1; pthread_t t; pthread_attr_t at; pthread_attr_init(&at); pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
  if (pthread_create(&t, &at, refresh_thread, j)) { refreshing = 0; free(j); } pthread_attr_destroy(&at);
  char ts[24]; snprintf(ts, sizeof ts, "%ld", (long)time(NULL)); store_set("extLast", ts); }
static void take_refresh(cJSON *res) {
  const cJSON *o; int n = 0; Repo nrs[MAXR];
  cJSON_ArrayForEach(o, js_arr(res, "repos")) { if (n >= MAXR) break; Repo *r = &nrs[n++]; memset(r, 0, sizeof *r); cpy(r->url, sizeof r->url, js_str(o, "url", "")); r->ok = (int)js_num(o, "ok", 0); r->n = (int)js_num(o, "n", 0);
    cpy(r->name, sizeof r->name, js_str(o, "name", "")); if (!r->ok) for (int i = 0; i < nr; i++) if (!strcmp(R[i].url, r->url)) { cpy(r->name, sizeof r->name, R[i].name); r->n = R[i].n; } }
  /* a repository that answered replaces its plugins; one that didn't keeps the ones it had */
  ExtPlugin keep[MAXP]; int nk = 0;
  for (int i = 0; i < np; i++) { int repoOk = 0; for (int k = 0; k < n; k++) { char rk[12]; snprintf(rk, sizeof rk, "%08x", fnv(nrs[k].url)); if (nrs[k].ok && !strncmp(P[i].key, rk, 8)) repoOk = 1; }
    int still = 0; for (int k = 0; k < n; k++) { char rk[12]; snprintf(rk, sizeof rk, "%08x", fnv(nrs[k].url)); if (!strncmp(P[i].key, rk, 8)) still = 1; }
    if (still && !repoOk && nk < MAXP) keep[nk++] = P[i]; }
  pthread_mutex_lock(&mu); memcpy(R, nrs, sizeof(Repo) * n); nr = n; memcpy(P, keep, sizeof(ExtPlugin) * nk); np = nk;
  cJSON_ArrayForEach(o, js_arr(res, "plugins")) { if (np >= MAXP) break; ExtPlugin *p = &P[np++]; memset(p, 0, sizeof *p);
    cpy(p->key, sizeof p->key, js_str(o, "key", "")); cpy(p->id, sizeof p->id, js_str(o, "id", "")); cpy(p->name, sizeof p->name, js_str(o, "name", "")); cpy(p->repo, sizeof p->repo, js_str(o, "repo", ""));
    cpy(p->ver, sizeof p->ver, js_str(o, "ver", "")); cpy(p->langs, sizeof p->langs, js_str(o, "langs", "")); cpy(p->file, sizeof p->file, js_str(o, "file", ""));
    p->types = (int)js_num(o, "types", 3); p->defOn = (int)js_num(o, "defOn", 1); char cp[700]; code_path(p->key, cp, sizeof cp); p->ready = exists(cp); }
  for (int i = 0; i < MAXP; i++) lastErr[i][0] = 0;
  pthread_mutex_unlock(&mu);
  save(); }

/* ---- runs: three workers ---- */
typedef struct Job { struct Job *next; char key[48], name[96], tt[24], mt[8]; int season, episode, idx; NetCb cb; void *ud; } Job;
static Job *jq, *jqTail; static pthread_cond_t jcv = PTHREAD_COND_INITIALIZER; static int workers;
static struct { char tt[24]; char tmdb[16]; } tcache[48]; static int tcAt;
static int tmdb_of(const char *tt, const char *mt, char *out, size_t cap) {
  pthread_mutex_lock(&mu); for (int i = 0; i < 48; i++) if (!strcmp(tcache[i].tt, tt) && tcache[i].tmdb[0]) { cpy(out, cap, tcache[i].tmdb); pthread_mutex_unlock(&mu); return 1; } pthread_mutex_unlock(&mu);
  char path[96], url[1024], hdr[600]; snprintf(path, sizeof path, "/find/%s?external_source=imdb_id", tt);
  if (!tmdb_call_any(path, url, sizeof url, hdr, sizeof hdr)) return 0;
  size_t l = 0; int st = 0; unsigned char *b = net_fetch_sync_hdr(url, hdr[0] ? hdr : NULL, &l, &st, 10000); cJSON *j = b && st == 200 ? cJSON_ParseWithLength((const char *)b, l) : NULL; free(b);
  const cJSON *a = js_arr(j, !strcmp(mt, "movie") ? "movie_results" : "tv_results"); const cJSON *f = a ? cJSON_GetArrayItem(a, 0) : NULL;
  int ok = f && js_num(f, "id", 0) > 0; if (ok) snprintf(out, cap, "%.0f", js_num(f, "id", 0)); cJSON_Delete(j);
  if (ok) { pthread_mutex_lock(&mu); cpy(tcache[tcAt].tt, 24, tt); cpy(tcache[tcAt].tmdb, 16, out); tcAt = (tcAt + 1) % 48; pthread_mutex_unlock(&mu); }
  return ok; }
static void *run_thread(void *arg) { (void)arg; static int outN;
  for (;;) {
    pthread_mutex_lock(&mu); while (!jq) pthread_cond_wait(&jcv, &mu); Job *j = jq; jq = j->next; if (!jq) jqTail = NULL; int n = outN++ % 64; pthread_mutex_unlock(&mu);
    char err[300] = "", tm[16], cp[700], out[700], d[600]; char *json = NULL; code_path(j->key, cp, sizeof cp); ext_dir(d, sizeof d); snprintf(out, sizeof out, "%s/out-%d.json", d, n);
    if (!tmdb_of(j->tt, j->mt, tm, sizeof tm)) cpy(err, sizeof err, "TMDB doesn't know this title (or no TMDB key)");
    else { FILE *f = fopen(cp, "rb"); char *code = NULL; long cl = 0;
      if (f) { fseek(f, 0, SEEK_END); cl = ftell(f); fseek(f, 0, SEEK_SET); if (cl > 0 && cl < (4l << 20) && (code = malloc((size_t)cl + 1)) && fread(code, 1, (size_t)cl, f) == (size_t)cl) code[cl] = 0; else { free(code); code = NULL; } fclose(f); }
      if (!code) cpy(err, sizeof err, "code missing: refresh the repository");
      else { if (!jsrt_get_streams(code, (size_t)cl, j->name, tm, j->mt, j->season, j->episode, RUN_MS, &json, err, sizeof err) && !err[0]) cpy(err, sizeof err, "failed"); }
      free(code); }
    FILE *o = fopen(out, "wb"); if (o) { fputs(json ? json : "{\"streams\":[]}", o); fclose(o); }
    if (err[0]) fprintf(stderr, "[ext] %s: %s\n", j->name, err);
    pthread_mutex_lock(&mu); if (j->idx >= 0 && j->idx < MAXP) cpy(lastErr[j->idx], sizeof lastErr[0], err); pthread_mutex_unlock(&mu);
    free(json); net_file(out, j->cb, j->ud); free(j); }
  return NULL; }
void ext_run(int i, const char *type, const char *vid, NetCb cb, void *ud) {
  ext_init(); Job *j = calloc(1, sizeof *j); j->idx = i; j->cb = cb; j->ud = ud;
  if (i >= 0 && i < np) { cpy(j->key, sizeof j->key, P[i].key); cpy(j->name, sizeof j->name, P[i].name); }
  cpy(j->mt, sizeof j->mt, !strcmp(type, "movie") ? "movie" : "tv");
  size_t k = 0; for (const char *p = vid; *p && *p != ':' && k + 1 < sizeof j->tt; p++) j->tt[k++] = *p; j->tt[k] = 0;
  const char *c = strchr(vid, ':'); if (c) { j->season = atoi(c + 1); c = strchr(c + 1, ':'); if (c) j->episode = atoi(c + 1); }
  pthread_mutex_lock(&mu);
  while (workers < 3) { pthread_t t; pthread_attr_t at; pthread_attr_init(&at); pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED); pthread_attr_setstacksize(&at, 4u << 20);
    int bad = pthread_create(&t, &at, run_thread, NULL); pthread_attr_destroy(&at); if (bad) break; workers++; }
  if (jqTail) jqTail->next = j; else jq = j; jqTail = j; pthread_cond_signal(&jcv); pthread_mutex_unlock(&mu); }

/* ---- the rest of the app's side ---- */
void ext_init(void) { if (inited) return; inited = 1; load(); httpd_set_ext_handler(from_phone); }
void ext_tick(void) {
  if (!inited) return;
  pthread_mutex_lock(&mu); cJSON *res = refreshOut; refreshOut = NULL; int seq = phoneSeq; char add[700]; cpy(add, sizeof add, phoneAdd); pthread_mutex_unlock(&mu);
  if (res) { refreshing = 0; take_refresh(res); cJSON_Delete(res); }
  if (seq != phoneSeen) { phoneSeen = seq; ext_repo_add(add); }
  long last = atol(store_get("extLast", "0")); if (nr && !refreshing && time(NULL) - last > 12 * 3600) ext_refresh(); }
int ext_count(void) { ext_init(); return np; }
const ExtPlugin *ext_at(int i) { return i >= 0 && i < np ? &P[i] : NULL; }
int ext_on(const ExtPlugin *p) { char k[80]; snprintf(k, sizeof k, "extOn_%s", p->key); const char *v = store_get(k, ""); return *v ? (*v == '1' || *v == 't') : p->defOn; }
int ext_repo_count(void) { ext_init(); return nr; }
const char *ext_repo_url(int i) { return i >= 0 && i < nr ? R[i].url : ""; }
const char *ext_repo_name(int i) { return i >= 0 && i < nr ? (R[i].name[0] ? R[i].name : R[i].url) : ""; }
int ext_repo_n(int i) { return i >= 0 && i < nr ? R[i].n : 0; }
int ext_repo_ok(int i) { return i >= 0 && i < nr ? R[i].ok : 0; }
void ext_repo_add(const char *url) {
  ext_init(); if (!url || !*url) return; for (int i = 0; i < nr; i++) if (!strcmp(R[i].url, url)) { ext_refresh(); return; }
  if (nr >= MAXR) return; memset(&R[nr], 0, sizeof R[nr]); cpy(R[nr].url, sizeof R[nr].url, url); nr++; save(); ext_refresh(); }
void ext_repo_remove(int i) {
  ext_init(); if (i < 0 || i >= nr) return; char rk[12]; snprintf(rk, sizeof rk, "%08x", fnv(R[i].url));
  pthread_mutex_lock(&mu); int k = 0; for (int j = 0; j < np; j++) { if (!strncmp(P[j].key, rk, 8)) { char cp[700]; code_path(P[j].key, cp, sizeof cp); remove(cp); continue; } P[k++] = P[j]; } np = k;
  memmove(&R[i], &R[i + 1], sizeof(Repo) * (size_t)(nr - i - 1)); nr--; for (int j = 0; j < MAXP; j++) lastErr[j][0] = 0; pthread_mutex_unlock(&mu); save(); }
int ext_for(const char *type, const char *vid, int *idx, int max) {
  ext_init(); if (!type || !vid || strncmp(vid, "tt", 2)) return 0; int want = !strcmp(type, "movie") ? 1 : !strcmp(type, "series") ? 2 : 0; if (!want) return 0;
  if (want == 2 && !strchr(vid, ':')) return 0; /* (a series asks per episode) */
  int n = 0; for (int i = 0; i < np && n < max; i++) if ((P[i].types & want) && P[i].ready && ext_on(&P[i])) idx[n++] = i; return n; }
const char *ext_last_error(int i) { static char e[160]; pthread_mutex_lock(&mu); cpy(e, sizeof e, i >= 0 && i < MAXP ? lastErr[i] : ""); pthread_mutex_unlock(&mu); return e; }
