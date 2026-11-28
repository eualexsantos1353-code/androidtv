#include "core/anilist.h"
#include "core/net.h"
#include "core/store.h"
#include "core/httpd.h"
#include "core/json.h"
#include "core/app.h"
#include "core/i18n.h"
#include "core/stremio.h"
#include "core/organize.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdint.h>

#define GQL "https://graphql.anilist.co"
static char token[1400], user[80], path[1200], pend[1400]; static int inited, st; static unsigned gen, phoneGen, seenGen;
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;

static void save(void) { FILE *f = fopen(path, "wb"); if (f) { fprintf(f, "%s\n%s", token, user); fclose(f); } }
static int from_phone(const char *raw) { /* the server thread: the token AniList showed, pasted on the phone */
  char k[1400]; size_t o = 0; for (; *raw && o + 1 < sizeof k; raw++) if (!isspace((unsigned char)*raw)) k[o++] = *raw; k[o] = 0;
  if (o < 40) return 0; for (size_t i = 0; i < o; i++) if (!isalnum((unsigned char)k[i]) && !strchr("._-", k[i])) return 0;
  pthread_mutex_lock(&mu); snprintf(pend, sizeof pend, "%s", k); phoneGen++; pthread_mutex_unlock(&mu); return 1; }
void anilist_init(void) {
  if (inited) return; inited = 1; snprintf(path, sizeof path, "%s/anilist.auth", store_data_dir());
  FILE *f = fopen(path, "rb"); if (f) { char t[1600]; size_t n = fread(t, 1, sizeof t - 1, f); t[n] = 0; fclose(f); char *nl = strchr(t, '\n'); if (nl) { *nl = 0; snprintf(user, sizeof user, "%s", nl + 1); } snprintf(token, sizeof token, "%s", t); }
  st = token[0] ? 2 : 0; httpd_set_anilist_handler(from_phone); }
int anilist_state(void) { anilist_init(); return st; }
const char *anilist_user(void) { return st == 2 ? user : ""; }
void anilist_unlink(void) { anilist_init(); token[0] = 0; user[0] = 0; st = 0; remove(path); }

/* one GraphQL call: the query and its variables (a JSON object, taken) */
static void gql(const char *q, cJSON *vars, const char *tok, NetCb cb, void *ud) {
  cJSON *o = cJSON_CreateObject(); cJSON_AddStringToObject(o, "query", q); cJSON_AddItemToObject(o, "variables", vars ? vars : cJSON_CreateObject());
  char *body = cJSON_PrintUnformatted(o); cJSON_Delete(o); if (!body) return;
  char h[1600]; if (tok && *tok) snprintf(h, sizeof h, "Accept: application/json\nAuthorization: Bearer %s", tok); else snprintf(h, sizeof h, "Accept: application/json");
  net_post_hdr_t(GQL, body, "application/json", h, 15000, cb, ud); free(body); }

static char tryTok[1400];
static void on_viewer(int status, const unsigned char *b, size_t len, void *ud) {
  (void)len; if ((unsigned)(uintptr_t)ud != gen) return; cJSON *j = status == 200 ? net_json(b) : NULL; const char *nm = js_str(js_obj(js_obj(j, "data"), "Viewer"), "name", "");
  if (*nm) { snprintf(token, sizeof token, "%s", tryTok); snprintf(user, sizeof user, "%s", nm); st = 2; save(); toast(T1("AniList connected: {name}", "name", nm), 3000, NULL); fprintf(stderr, "[anilist] linked as %s\n", nm); }
  else { st = token[0] ? 2 : 0; toast(T("AniList didn't accept this token"), 3000, NULL); fprintf(stderr, "[anilist] token refused (%d)\n", status); }
  net_json_free(j); }
void anilist_tick(void) {
  anilist_init();
  pthread_mutex_lock(&mu); int g = phoneGen != seenGen; if (g) { seenGen = phoneGen; snprintf(tryTok, sizeof tryTok, "%s", pend); } pthread_mutex_unlock(&mu);
  if (g) { st = 1; gen++; gql("query{Viewer{id name}}", NULL, tryTok, on_viewer, (void *)(uintptr_t)gen); }
}

/* ---- an episode finished: which AniList title, then its progress ---- */
typedef struct { int ep, season, mal, kitsu; char name[200]; } Job;
static void on_saved(int status, const unsigned char *b, size_t len, void *ud) {
  (void)len; Job *J = ud; cJSON *j = status == 200 ? net_json(b) : NULL; const cJSON *e = js_obj(js_obj(j, "data"), "SaveMediaListEntry");
  if (e) { char m[260], n[16]; snprintf(n, sizeof n, "%d", (int)js_num(e, "progress", J->ep));
    snprintf(m, sizeof m, "%s", T1("AniList: episode {n} marked", "n", n)); toast(m, 2500, NULL); fprintf(stderr, "[anilist] %s -> %s\n", J->name, n); }
  else fprintf(stderr, "[anilist] save answered %d\n", status);
  net_json_free(j); free(J); }
static void on_media(int status, const unsigned char *b, size_t len, void *ud) { /* the title found: move it on (never back) */
  (void)len; Job *J = ud; cJSON *j = status == 200 ? net_json(b) : NULL; const cJSON *m = js_obj(js_obj(j, "data"), "Media");
  int id = m ? (int)js_num(m, "id", 0) : 0, eps = m ? (int)js_num(m, "episodes", 0) : 0; const cJSON *le = js_obj(m, "mediaListEntry"); int have = le ? (int)js_num(le, "progress", 0) : 0;
  const char *was = js_str(le, "status", "");
  net_json_free(j);
  if (!id || J->ep <= have || st != 2) { if (!id) fprintf(stderr, "[anilist] not found: %s\n", J->name); free(J); return; }
  int ep = eps > 0 && J->ep > eps ? eps : J->ep; const char *stt = eps > 0 && ep >= eps ? "COMPLETED" : !strcmp(was, "COMPLETED") ? "REPEATING" : "CURRENT";
  cJSON *v = cJSON_CreateObject(); cJSON_AddNumberToObject(v, "m", id); cJSON_AddNumberToObject(v, "p", ep); cJSON_AddStringToObject(v, "s", stt);
  gql("mutation($m:Int,$p:Int,$s:MediaListStatus){SaveMediaListEntry(mediaId:$m,progress:$p,status:$s){id progress status}}", v, token, on_saved, J); }
#define MEDIA_FIELDS "{id episodes mediaListEntry{progress status}}"
static void ask_media(Job *J) {
  cJSON *v = cJSON_CreateObject();
  if (J->mal > 0) { cJSON_AddNumberToObject(v, "x", J->mal); gql("query($x:Int){Media(idMal:$x,type:ANIME)" MEDIA_FIELDS "}", v, token, on_media, J); return; }
  char s[260]; if (J->season > 1) snprintf(s, sizeof s, "%s Season %d", J->name, J->season); else snprintf(s, sizeof s, "%s", J->name);
  cJSON_AddStringToObject(v, "s", s); gql("query($s:String){Media(search:$s,type:ANIME)" MEDIA_FIELDS "}", v, token, on_media, J); }
static void on_kitsu(int status, const unsigned char *b, size_t len, void *ud) { /* kitsu -> MyAnimeList (ani.zip's map), else the name */
  (void)len; Job *J = ud; cJSON *j = status == 200 ? net_json(b) : NULL; const cJSON *mp = js_obj(j, "mappings");
  int mal = (int)js_num(mp, "mal_id", 0); if (mal > 0) J->mal = mal; net_json_free(j); ask_media(J); }
void anilist_finished(const char *type, const char *videoId, double pos, double dur) {
  anilist_init(); if (st != 2 || !type || !videoId || !*videoId || dur < 300 || pos / dur < 0.85) return;
  if (!sfilter_is_anime(type, videoId)) return;
  Job *J = calloc(1, sizeof *J); if (!J) return;
  char base[96]; snprintf(base, sizeof base, "%s", videoId); { int colons = 0; for (char *p = base; *p; p++) if (*p == ':' && (++colons == (strncmp(base, "tt", 2) ? 2 : 1))) { *p = 0; break; } }
  const char *l = strrchr(videoId, ':'); int parts = 0; for (const char *p = videoId; *p; p++) parts += *p == ':';
  if (!strncmp(videoId, "tt", 2)) { if (parts >= 2 && l) { const char *p = l - 1; while (p > videoId && *p != ':') p--; J->season = atoi(p + 1); J->ep = atoi(l + 1); } else J->ep = 1; }
  else { J->ep = parts >= 2 && l ? atoi(l + 1) : 1; if (!strncmp(videoId, "mal:", 4)) J->mal = atoi(videoId + 4); if (!strncmp(videoId, "kitsu:", 6)) J->kitsu = atoi(videoId + 6); }
  const cJSON *m = sb_meta_cached(type, base); snprintf(J->name, sizeof J->name, "%s", js_str(m, "name", ""));
  if (J->ep <= 0) J->ep = 1;
  if (J->kitsu > 0 && !J->mal) { char u[120]; snprintf(u, sizeof u, "https://api.ani.zip/mappings?kitsu_id=%d", J->kitsu); net_get(u, on_kitsu, J); return; }
  if (!J->mal && !J->name[0]) { free(J); return; }
  ask_media(J); }
