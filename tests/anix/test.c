/* etapa-126: core/anix.c against made-up answers: the week, a season, the behind row, fillers (one entry, two halves, numbers that disagree), the continuations, the order */
#include "core/anix.h"
#include "core/net.h"
#include "core/json.h"
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <ctype.h>
static double NOWT = 100; static int fails, rebuilt; static cJSON *LIB, *META[4]; static unsigned LV = 1; static int WATCHED = 3; static char ST[64] = "true";
#define CK(c) do { if (!(c)) { printf("FALHOU linha %d: %s\n", __LINE__, #c); fails++; } } while (0)
double app_now(void) { return NOWT; } int player_open(void) { return 0; } void board_anime_ready(void) { rebuilt++; }
void app_fmt_hm(int h, int m, char *o, size_t c) { snprintf(o, c, "%02d:%02d", h, m); } const char *store_data_dir(void) { return "/tmp/anixt"; } const char *store_get(const char *k, const char *d) { (void)k; (void)d; return ST; } void store_set(const char *k, const char *v) { (void)k; snprintf(ST, sizeof ST, "%s", v); }
unsigned lib_version(void) { return LV; } cJSON *lib_all(void) { return LIB; } cJSON *lib_get(const char *id) { return cJSON_GetObjectItemCaseSensitive(LIB, id); } int lib_has(const char *id) { cJSON *i = lib_get(id); return i && !js_bool(i, "removed", 1); }
int lib_item_watched(const Item *i) { (void)i; return 0; } void lib_ep_watched_map(const cJSON *l, const cJSON *v, int *f) { (void)l; int n = cJSON_GetArraySize(v); for (int i = 0; i < n; i++) f[i] = i < WATCHED; }
cJSON *sb_meta_cached(const char *t, const char *id) { (void)t; for (int i = 0; i < 4; i++) if (META[i] && !strcmp(js_str(META[i], "id", ""), id)) return META[i]; return NULL; } void sb_meta(const char *t, const char *id, void (*cb)(cJSON *, void *), void *ud) { cb(sb_meta_cached(t, id), ud); }
void sb_fill_item(Item *it, const cJSON *m, const char *t) { memset(it, 0, sizeof *it); snprintf(it->name, sizeof it->name, "%s", js_str(m, "name", "")); snprintf(it->type, sizeof it->type, "%s", t); }
int sfilter_is_anime(const char *t, const char *id) { (void)t; return sb_meta_cached("series", id) != NULL; } void itemlist_clear(ItemList *l) { free(l->items); memset(l, 0, sizeof *l); }
struct cJSON *net_json(const unsigned char *b) { return cJSON_Parse((const char *)b); } void net_json_free(struct cJSON *j) { cJSON_Delete(j); }
static struct { NetCb cb; void *ud; char *b; int st; } Q[256]; static int nq; static void push(NetCb cb, void *ud, int st, char *b) { Q[nq].cb = cb; Q[nq].ud = ud; Q[nq].st = st; Q[nq++].b = b; }
unsigned tmdb_request(const char *p, NetCb cb, void *ud) { push(cb, ud, 200, strdup(strstr(p, "/777/") ? "{\"imdb_id\":\"tt0777\"}" : "{}")); return 1; }
static char *med(int id, const char *n, const char *f, int y, const char *extra) { char *o = malloc(900); snprintf(o, 900, "{\"id\":%d,\"format\":\"%s\",\"status\":\"FINISHED\",\"popularity\":90000,\"isAdult\":false,\"countryOfOrigin\":\"JP\",\"title\":{\"romaji\":\"%s\",\"english\":null},\"coverImage\":{\"extraLarge\":\"c\"},\"bannerImage\":null,\"startDate\":{\"year\":%d,\"month\":1,\"day\":1}%s}", id, f, n, y, extra); return o; }
unsigned net_post_json(const char *u, const char *b, NetCb cb, void *ud) { char *o = malloc(9000); o[0] = 0;
  if (strstr(u, "graphql")) { cJSON *j = cJSON_Parse(b); const char *q = js_str(j, "query", ""); 
    if (strstr(q, "airingSchedules")) { double m = anix_monday(), t = (double)time(NULL); snprintf(o, 9000, "{\"data\":{\"Page\":{\"pageInfo\":{\"hasNextPage\":false},\"airingSchedules\":[{\"episode\":12,\"airingAt\":%.0f,\"media\":%s},{\"episode\":5,\"airingAt\":%.0f,\"media\":%s},{\"episode\":1,\"airingAt\":%.0f,\"media\":%s},{\"episode\":2,\"airingAt\":%.0f,\"media\":%s}]}}}", t - 60, med(1, "Um", "TV", 2026, ""), m + 3600, med(2, "Dois", "TV", 2026, ""), m + 7200, med(3, "SemId", "TV", 2026, ""), m + 9000, med(4, "PeloTmdb", "TV", 2026, "")); }
    else if (strstr(q, "seasonYear")) snprintf(o, 9000, "{\"data\":{\"Page\":{\"media\":[%s,%s,%s]}}}", med(1, "Um", "TV", 2026, ""), med(2, "Dois", "TV", 2026, ""), med(3, "SemId", "TV", 2026, ""));
    else { char r[3000]; snprintf(r, sizeof r, ",\"relations\":{\"edges\":[{\"relationType\":\"SEQUEL\",\"node\":%s},{\"relationType\":\"SIDE_STORY\",\"node\":%s},{\"relationType\":\"CHARACTER\",\"node\":%s}]}", med(20, "Filme", "MOVIE", 2020, ",\"type\":\"ANIME\""), med(21, "Ova", "OVA", 2019, ",\"type\":\"ANIME\""), med(22, "Nada", "TV", 2018, ",\"type\":\"ANIME\"")); char *z = malloc(4000); snprintf(z, 4000, "{\"id\":10,\"format\":\"TV\",\"status\":\"FINISHED\",\"title\":{\"romaji\":\"Base\"},\"startDate\":{\"year\":2017}%s}", strstr(q, "[10") ? r : ""); snprintf(o, 9000, "{\"data\":{\"Page\":{\"media\":[%s]}}}", z); }
    cJSON_Delete(j); }
  else { cJSON *j = cJSON_Parse(b), *x; strcat(o, "["); int k = 0; cJSON_ArrayForEach(x, j) { int a = (int)js_num(x, "anilist", 0); char e[160]; if (a == 3) snprintf(e, sizeof e, "null"); else if (a == 4) snprintf(e, sizeof e, "{\"anilist\":4,\"imdb\":null,\"themoviedb\":777,\"media\":\"TV\"}"); else snprintf(e, sizeof e, "{\"anilist\":%d,\"imdb\":\"tt%04d\",\"media\":\"TV\",\"thetvdb-season\":1}", a, a); if (k++) strcat(o, ","); strcat(o, e); } strcat(o, "]"); cJSON_Delete(j); }
  push(cb, ud, 200, o); return 1; }
unsigned net_get(const char *u, NetCb cb, void *ud) { char *o = malloc(60000); o[0] = 0; int st = 200;
  if (strstr(u, "id=tt9001")) strcpy(o, "[{\"anilist\":10,\"myanimelist\":100,\"media\":\"TV\",\"thetvdb-season\":1}]");
  else if (strstr(u, "id=tt9002")) strcpy(o, "[{\"anilist\":11,\"myanimelist\":202,\"media\":\"TV\",\"thetvdb-season\":2},{\"anilist\":12,\"myanimelist\":201,\"media\":\"TV\",\"thetvdb-season\":2},{\"anilist\":13,\"myanimelist\":200,\"media\":\"TV\",\"thetvdb-season\":1}]");
  else if (strstr(u, "jikan")) { static int hit; if (!hit++) st = 429; int id = atoi(strstr(u, "/anime/") + 7), n = id == 100 ? 6 : id == 200 ? 9 : 3; strcat(o, "{\"pagination\":{\"has_next_page\":false},\"data\":["); for (int i = 1; i <= n; i++) { char e[90]; snprintf(e, sizeof e, "%s{\"mal_id\":%d,\"filler\":%s,\"recap\":%s}", i > 1 ? "," : "", i, i == 2 ? "true" : "false", i == 3 ? "true" : "false"); strcat(o, e); } strcat(o, "]}"); }
  else strcpy(o, "[]"); push(cb, ud, st, o); return 1; }
static void pump(void) { for (int r = 0; r < 200; r++) { NOWT += 0.7; anix_tick(); int n = nq; for (int i = 0; i < n; i++) { __typeof__(Q[0]) q = Q[i]; q.cb(q.st, (unsigned char *)q.b, strlen(q.b), q.ud); } memmove(Q, Q + n, sizeof Q[0] * (size_t)(nq - n)); nq -= n; } }
static cJSON *show(const char *id, int s1, int s2) { cJSON *m = cJSON_CreateObject(); cJSON_AddStringToObject(m, "id", id); cJSON_AddStringToObject(m, "name", id); cJSON *v = cJSON_AddArrayToObject(m, "videos"); time_t t = time(NULL) - 86400; struct tm g; gmtime_r(&t, &g); char d[40]; strftime(d, sizeof d, "%Y-%m-%dT10:00:00.000Z", &g);
  for (int s = 1; s <= 2; s++) for (int e = 1; e <= (s == 1 ? s1 : s2); e++) { cJSON *x = cJSON_CreateObject(); char i[40]; snprintf(i, sizeof i, "%s:%d:%d", id, s, e); cJSON_AddStringToObject(x, "id", i); cJSON_AddNumberToObject(x, "season", s); cJSON_AddNumberToObject(x, "episode", e); cJSON_AddStringToObject(x, "released", d); cJSON_AddItemToArray(v, x); } return m; }
static void lib_put(const char *id) { cJSON *l = cJSON_CreateObject(); cJSON_AddStringToObject(l, "_id", id); cJSON_AddStringToObject(l, "type", "series"); cJSON_AddBoolToObject(l, "removed", 0); cJSON *s = cJSON_AddObjectToObject(l, "state"); cJSON_AddStringToObject(s, "lastWatched", "2026-12-20T00:00:00Z"); cJSON_AddItemToObject(LIB, id, l); }
int main(void) {
  if (system("rm -rf /tmp/anixt; mkdir -p /tmp/anixt")) return 1; LIB = cJSON_CreateObject(); META[0] = show("tt9001", 6, 0); META[1] = show("tt9002", 5, 6); META[2] = show("tt9003", 3, 2); lib_put("tt9001"); lib_put("tt9003");
  const AniAir *w; CK(anix_week(&w) == -1); pump(); int n = anix_week(&w); CK(n == 3); int tm = 0; for (int i = 0; i < n; i++) { tm |= !strcmp(w[i].it.id, "tt0777"); if (i) CK(w[i].at >= w[i - 1].at); } CK(tm);
  ItemList l; CK(anix_today(&l) >= 1); CK(strstr(l.items[0].tag, "Ep") != NULL);
  CK(anix_behind(&l) == 1); CK(!strcmp(l.items[0].id, "tt9001")); CK(!strcmp(l.items[0].tag, "3 epis\xc3\xb3""dios")); CK(!strcmp(l.items[0].videoId, "tt9001:1:4"));
  n = anix_sequels(&l); CK(n == 3); CK(!strcmp(l.items[0].id, "tt9003") && !strcmp(l.items[0].tag, "Temporada 2")); CK(!strcmp(l.items[1].tag, "Filme") && !strcmp(l.items[2].tag, "Especial"));
  const ItemList *s; CK(anix_season(2027, 0, 0, &s) == -1); pump(); CK(anix_season(2027, 0, 0, &s) == 2);
  anix_fill_want("tt9001", js_arr(META[0], "videos")); pump(); CK(anix_fill_count("tt9001") == 2); CK(anix_fill("tt9001", 1, 2) == 1 && anix_fill("tt9001", 1, 3) == 2 && !anix_fill("tt9001", 1, 4));
  anix_fill_want("tt9002", js_arr(META[1], "videos")); pump(); CK(!anix_fill("tt9002", 1, 2)); CK(anix_fill("tt9002", 2, 2) == 1 && anix_fill("tt9002", 2, 5) == 1 && anix_fill("tt9002", 2, 6) == 2); /* season 1: 9 against 5, nothing; season 2: two halves of 3 */
  const AniOrd *o; CK(anix_order("tt9001", &o) == -1); pump(); n = anix_order("tt9001", &o); CK(n == 3); if (n == 3) { CK(!strcmp(o[0].name, "Base") && o[1].extra && o[2].film); }
  anix_fill_skip_set(0); CK(!anix_fill_skip()); printf(fails ? "%d falha(s)\n" : "tudo certo (%d)\n", fails); return fails != 0; }
