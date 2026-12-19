#include "core/scores.h"
#include "core/net.h"
#include "core/json.h"
#include "core/store.h"
#include "core/app.h"
#include "core/i18n.h"
#include "cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>

extern int player_open(void);
static const char *const LEAGUES[] = { "bra.1", "bra.2", "bra.copa_do_brazil", "conmebol.libertadores", "conmebol.sudamericana" };
#define NL ((int)(sizeof LEAGUES / sizeof *LEAGUES))
static struct { double nextAsk, teamsAt; int pending; unsigned gen; char team[16];
  /* the game of the team found this round, and the last one told */
  struct { int has, state; char home[16], away[16], clock[24], id[24]; int hs, as, mine; time_t at; } cur, round, told;
  double wAt, locAt; int wPending; double lat, lon; char city[64]; int temp, code, wHas; } Z;

static int pt(void) { return !strncmp(i18n_lang(), "pt", 2); }
static const char *team_sel(void) { return store_get("myTeam", ""); }
/* ---- the teams to choose from ---- */
static char teamsWhy[64]; static int teamsTries;
const char *scores_team_status(void) { return teamsWhy; } /* etapa-124: why the list is empty, shown in its place */
static void on_teams(int st, const unsigned char *b, size_t len, void *ud) { int lg = (int)(uintptr_t)ud;
  fprintf(stderr, "[scores] teams %s: HTTP %d, %zu bytes\n", lg ? "bra.2" : "bra.1", st, len);
  if (st != 200 && lg == 0) { teamsTries++; Z.teamsAt = app_now() + (teamsTries < 5 ? 60 : 600); snprintf(teamsWhy, sizeof teamsWhy, st ? "ESPN respondeu %d; tentando de novo" : "Sem resposta da ESPN; tentando de novo", st); return; } /* etapa-124: every failure tried again soon (it waited a week) */
  cJSON *j = st == 200 ? net_json(b) : NULL; const cJSON *sp = cJSON_GetArrayItem(js_arr(j, "sports"), 0), *le = cJSON_GetArrayItem(js_arr(sp, "leagues"), 0), *t;
  cJSON *all = store_node("espnTeams") && lg ? cJSON_Duplicate(store_node("espnTeams"), 1) : cJSON_CreateArray();
  cJSON_ArrayForEach(t, js_arr(le, "teams")) { const cJSON *tm = js_obj(t, "team"); const char *id = js_str(tm, "id", ""); if (!*id || cJSON_GetArraySize(all) >= 40) continue;
    int dup = 0; const cJSON *x; cJSON_ArrayForEach(x, all) if (!strcmp(js_str(x, "id", ""), id)) dup = 1; if (dup) continue;
    cJSON *o = cJSON_CreateObject(); cJSON_AddStringToObject(o, "id", id); cJSON_AddStringToObject(o, "name", js_str(tm, "shortDisplayName", js_str(tm, "displayName", id))); cJSON_AddItemToArray(all, o); }
  net_json_free(j); if (cJSON_GetArraySize(all)) { store_set_node("espnTeams", all); teamsWhy[0] = 0; teamsTries = 0; } else { cJSON_Delete(all); if (lg == 0) { teamsTries++; Z.teamsAt = app_now() + 90; snprintf(teamsWhy, sizeof teamsWhy, "Lista da ESPN veio vazia; tentando de novo"); return; } }
  if (lg == 0) net_get("https://site.api.espn.com/apis/site/v2/sports/soccer/bra.2/teams", on_teams, (void *)(uintptr_t)1); }
int scores_team_count(void) { const cJSON *a = store_node("espnTeams"); return a ? cJSON_GetArraySize(a) : 0; }
const char *scores_team_id(int i) { return js_str(cJSON_GetArrayItem(store_node("espnTeams"), i), "id", ""); }
const char *scores_team_name(int i) { return js_str(cJSON_GetArrayItem(store_node("espnTeams"), i), "name", ""); }

/* ---- the games ---- */
static time_t iso_time(const char *s) { struct tm tm; memset(&tm, 0, sizeof tm); if (sscanf(s, "%d-%d-%dT%d:%d", &tm.tm_year, &tm.tm_mon, &tm.tm_mday, &tm.tm_hour, &tm.tm_min) < 5) return 0;
  tm.tm_year -= 1900; tm.tm_mon -= 1; return timegm(&tm); }
static void tell(const char *msg) { int films = !strcmp(store_get("teamNotify", "out"), "always"); if (!strcmp(store_get("teamNotify", "out"), "off")) return;
  if (player_open() && !films) return; fprintf(stderr, "[scores] %s\n", msg); toast(msg, 7000, NULL); }
static void round_done(void) {
  Z.cur = Z.round; if (!Z.cur.has) { Z.told.has = 0; return; }
  char m[200]; int p = pt();
  if (Z.told.has && !strcmp(Z.told.id, Z.cur.id)) {
    if (Z.told.state == 1 && Z.cur.state == 2) { snprintf(m, sizeof m, p ? "Come\xc3\xa7ou: %s x %s" : "Kick-off: %s v %s", Z.cur.home, Z.cur.away); tell(m); }
    else if (Z.cur.state == 2 && (Z.cur.hs != Z.told.hs || Z.cur.as != Z.told.as) && Z.cur.hs + Z.cur.as > Z.told.hs + Z.told.as) {
      int mineScored = (Z.cur.mine == 0 && Z.cur.hs > Z.told.hs) || (Z.cur.mine == 1 && Z.cur.as > Z.told.as);
      snprintf(m, sizeof m, p ? "%s %s %d x %d %s \xc2\xb7 %s" : "%s %s %d - %d %s \xc2\xb7 %s", mineScored ? (p ? "\xe2\x9a\xbd GOL DO SEU TIME!" : "\xe2\x9a\xbd YOUR TEAM SCORED!") : (p ? "Gol do advers\xc3\xa1rio:" : "Opponent scored:"), Z.cur.home, Z.cur.hs, Z.cur.as, Z.cur.away, Z.cur.clock); tell(m); }
    else if (Z.told.state == 2 && Z.cur.state == 3) { snprintf(m, sizeof m, p ? "Fim de jogo: %s %d x %d %s" : "Full time: %s %d - %d %s", Z.cur.home, Z.cur.hs, Z.cur.as, Z.cur.away); tell(m); } }
  else if (Z.cur.state == 2) { snprintf(m, sizeof m, p ? "Seu time est\xc3\xa1 jogando: %s %d x %d %s \xc2\xb7 %s" : "Your team is playing: %s %d - %d %s \xc2\xb7 %s", Z.cur.home, Z.cur.hs, Z.cur.as, Z.cur.away, Z.cur.clock); tell(m); }
  Z.told = Z.cur; Z.told.has = 1; }
static void on_board(int st, const unsigned char *b, size_t len, void *ud) { (void)len; unsigned u = (unsigned)(uintptr_t)ud; if ((u >> 4) != (Z.gen & 0x0fffffff)) return;
  cJSON *j = st == 200 ? net_json(b) : NULL; const cJSON *ev; time_t now = time(NULL);
  cJSON_ArrayForEach(ev, js_arr(j, "events")) { const cJSON *co = cJSON_GetArrayItem(js_arr(ev, "competitions"), 0), *c; int mine = -1, k = 0; const char *ab[2] = { "", "" }; int sc[2] = { 0, 0 };
    cJSON_ArrayForEach(c, js_arr(co, "competitors")) { int home = !strcmp(js_str(c, "homeAway", ""), "home"); int i = home ? 0 : 1; const cJSON *tm = js_obj(c, "team");
      ab[i] = js_str(tm, "abbreviation", js_str(tm, "shortDisplayName", "")); sc[i] = atoi(js_str(c, "score", "0")); if (!strcmp(js_str(c, "id", js_str(tm, "id", "")), Z.team)) mine = i; k++; }
    if (mine < 0 || k != 2) continue;
    const cJSON *stt = js_obj(js_obj(ev, "status"), "type"); const char *state = js_str(stt, "state", "pre"); int s = !strcmp(state, "in") ? 2 : !strcmp(state, "post") ? 3 : 1;
    time_t at = iso_time(js_str(ev, "date", "")); if (s == 3 && now - at > 6 * 3600) continue; /* (an old result: not today's) */
    /* the one to keep: a game on now, else the next, else today's result */
    int better = !Z.round.has || (s == 2 && Z.round.state != 2) || (Z.round.state != 2 && s == 1 && (Z.round.state != 1 || at < Z.round.at)) || (Z.round.state == 3 && s == 3 && at > Z.round.at);
    if (!better) continue;
    Z.round.has = 1; Z.round.state = s; Z.round.at = at; Z.round.mine = mine; Z.round.hs = sc[0]; Z.round.as = sc[1];
    snprintf(Z.round.home, sizeof Z.round.home, "%s", ab[0]); snprintf(Z.round.away, sizeof Z.round.away, "%s", ab[1]); snprintf(Z.round.id, sizeof Z.round.id, "%s", js_str(ev, "id", ""));
    snprintf(Z.round.clock, sizeof Z.round.clock, "%s", js_str(js_obj(ev, "status"), "displayClock", js_str(stt, "shortDetail", ""))); }
  net_json_free(j); if (--Z.pending == 0) round_done(); }
static void ask_games(void) { Z.gen++; memset(&Z.round, 0, sizeof Z.round); Z.pending = NL;
  for (int i = 0; i < NL; i++) { char u[200]; snprintf(u, sizeof u, "https://site.api.espn.com/apis/site/v2/sports/soccer/%s/scoreboard", LEAGUES[i]);
    if (!net_get(u, on_board, (void *)(uintptr_t)((Z.gen & 0x0fffffff) << 4 | (unsigned)i))) Z.pending--; }
  if (!Z.pending) round_done(); }

/* ---- the weather ---- */
static const char *wmo(int c, int p) { if (c == 0) return p ? "C\xc3\xa9u limpo" : "Clear"; if (c <= 2) return p ? "Poucas nuvens" : "Partly cloudy"; if (c == 3) return p ? "Nublado" : "Cloudy";
  if (c <= 48) return p ? "Neblina" : "Fog"; if (c <= 57) return p ? "Garoa" : "Drizzle"; if (c <= 67) return p ? "Chuva" : "Rain"; if (c <= 77) return p ? "Neve" : "Snow";
  if (c <= 82) return p ? "Pancadas de chuva" : "Showers"; return p ? "Tempestade" : "Thunderstorm"; }
static void on_weather(int st, const unsigned char *b, size_t len, void *ud) { (void)len; (void)ud; Z.wPending = 0;
  cJSON *j = st == 200 ? net_json(b) : NULL; const cJSON *c = js_obj(j, "current"); if (c && cJSON_GetObjectItem(c, "temperature_2m")) { Z.temp = (int)(js_num(c, "temperature_2m", 0) + (js_num(c, "temperature_2m", 0) >= 0 ? 0.5 : -0.5)); Z.code = (int)js_num(c, "weather_code", 0); Z.wHas = 1; } net_json_free(j); }
static void ask_weather(void) { char u[300]; snprintf(u, sizeof u, "https://api.open-meteo.com/v1/forecast?latitude=%.3f&longitude=%.3f&current=temperature_2m,weather_code", Z.lat, Z.lon); Z.wPending = 1; if (!net_get(u, on_weather, NULL)) Z.wPending = 0; }
static void on_loc(int st, const unsigned char *b, size_t len, void *ud) { (void)len; (void)ud; cJSON *j = st == 200 ? net_json(b) : NULL;
  if (j && cJSON_GetObjectItem(j, "latitude")) { Z.lat = js_num(j, "latitude", 0); Z.lon = js_num(j, "longitude", 0); snprintf(Z.city, sizeof Z.city, "%s", js_str(j, "city", "")); ask_weather(); } else Z.wPending = 0; net_json_free(j); }

void scores_teams_now(void) { if (!scores_team_count() && Z.teamsAt > app_now() + 5) Z.teamsAt = 0; } /* etapa-124: the list opened with nothing: ask now */
void scores_tick(void) {
  static double last; double now = app_now(); if (now - last < 1) return; last = now;
  if (!scores_team_count() && now > Z.teamsAt) { Z.teamsAt = now + 300; if (!teamsWhy[0]) snprintf(teamsWhy, sizeof teamsWhy, "Buscando os times\xe2\x80\xa6");
    if (!net_get("https://site.api.espn.com/apis/site/v2/sports/soccer/bra.1/teams", on_teams, (void *)(uintptr_t)0)) { Z.teamsAt = now + 60; snprintf(teamsWhy, sizeof teamsWhy, "Sem internet; tentando de novo"); } } /* etapa-124: (an answer moves this on; none in 5 min: asked again) */
  const char *t = team_sel(); if (strcmp(t, Z.team)) { snprintf(Z.team, sizeof Z.team, "%s", t); Z.nextAsk = 0; memset(&Z.told, 0, sizeof Z.told); memset(&Z.cur, 0, sizeof Z.cur); }
  if (Z.team[0] && !Z.pending && now >= Z.nextAsk) { ask_games();
    /* a game on (or about to start): every 45 s; one today: every 5 min; none: every half hour */
    time_t w = time(NULL); int soon = Z.cur.has && Z.cur.state == 1 && Z.cur.at - w < 20 * 60 && Z.cur.at - w > -3 * 3600;
    Z.nextAsk = now + (Z.cur.has && Z.cur.state == 2 ? 45 : soon ? 60 : Z.cur.has && Z.cur.state == 1 && Z.cur.at - w < 12 * 3600 ? 300 : 1800); }
  if (strcmp(store_get("weatherOn", "true"), "false") && !Z.wPending) {
    if (!Z.locAt || now - Z.locAt > 86400) { Z.locAt = now; Z.wAt = now; Z.wPending = 1; if (!net_get("https://ipwho.is/?fields=latitude,longitude,city", on_loc, NULL)) Z.wPending = 0; }
    else if (now - Z.wAt > 1800 && (Z.lat || Z.lon)) { Z.wAt = now; ask_weather(); } } }
int scores_line(char *out, unsigned cap) { out[0] = 0; if (!Z.team[0] || !Z.cur.has) return 0; int p = pt();
  if (Z.cur.state == 2) snprintf(out, cap, "%s %d x %d %s \xc2\xb7 %s", Z.cur.home, Z.cur.hs, Z.cur.as, Z.cur.away, Z.cur.clock);
  else if (Z.cur.state == 3) snprintf(out, cap, p ? "Fim: %s %d x %d %s" : "FT: %s %d - %d %s", Z.cur.home, Z.cur.hs, Z.cur.as, Z.cur.away);
  else { struct tm tm; localtime_r(&Z.cur.at, &tm); static const char *DP[7] = { "dom", "seg", "ter", "qua", "qui", "sex", "s\xc3\xa1" "b" }, *DE[7] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
    snprintf(out, cap, p ? "Pr\xc3\xb3ximo: %s %02d:%02d \xc2\xb7 %s x %s" : "Next: %s %02d:%02d \xc2\xb7 %s v %s", p ? DP[tm.tm_wday] : DE[tm.tm_wday], tm.tm_hour, tm.tm_min, Z.cur.home, Z.cur.away); }
  return 1; }
int weather_line(char *out, unsigned cap) { out[0] = 0; if (!Z.wHas || !strcmp(store_get("weatherOn", "true"), "false")) return 0;
  snprintf(out, cap, "%d\xc2\xb0 \xc2\xb7 %s%s%s", Z.temp, wmo(Z.code, pt()), Z.city[0] ? " \xc2\xb7 " : "", Z.city); return 1; }
