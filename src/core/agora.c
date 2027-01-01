#include "core/agora.h"
#include "core/app.h"
#include "core/notify.h"
#include "core/json.h"
#include "core/stremio.h"
#include "platform/plat.h"
#include "cJSON.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define EVERY 12.0    /* a steady playback: written again this often (HomeDesk takes a line older than 45 s as over) */
static struct { int on, state; double pos, at, wrote; char key[700]; } G;
static double cwAt; static char cwLast[2400], *shLast;
#define SHELF 15

static double boot(void) { struct timespec t; clock_gettime(CLOCK_BOOTTIME, &t); return (double)t.tv_sec + t.tv_nsec / 1e9; } /* (as /proc/uptime counts) */
static void put_as(cJSON *o, const char *name) { /* whole or not at all: beside it first, then in its place */
  const char *d = plat_shared_dir(); char *s = d && d[0] ? cJSON_PrintUnformatted(o) : NULL; cJSON_Delete(o); if (!s) return;
  char p[1100], t[1100]; snprintf(p, sizeof p, "%s/%s.json", d, name); snprintf(t, sizeof t, "%s/%s.tmp", d, name);
  FILE *f = fopen(t, "w"); if (f) { int ok = fputs(s, f) >= 0; if (fclose(f)) ok = 0; if (!ok || rename(t, p)) unlink(t); } free(s);
}
static void put(cJSON *o) { put_as(o, "agora"); }
static const char *web(const char *u) { return u && !strncmp(u, "https://", 8) && !strchr(u, '?') ? u : ""; } /* (a picture with a key in its address stays here) */
void agora_player(const AgoraItem *it, int state, double pos, double dur) {
  double n = boot(); char k[700]; snprintf(k, sizeof k, "%s|%d|%d|%s|%s|%s|%d|%.0f", it->name, it->season, it->episode, it->epTitle ? it->epTitle : "", it->art ? it->art : "", it->nextTitle ? it->nextTitle : "", it->hasNext, dur);
  double want = G.pos + (G.state == 1 ? n - G.at : 0); int same = G.on && state == G.state && !strcmp(k, G.key) && fabs(pos - want) < 2.5;
  if (same && n - G.wrote < EVERY) return; if (G.on && n - G.wrote < 1.0) return; /* (at most once a second) */
  G.on = 1; G.state = state; G.pos = pos; G.at = G.wrote = n; snprintf(G.key, sizeof G.key, "%s", k);
  cJSON *o = cJSON_CreateObject(), *a = cJSON_AddObjectToObject(o, "toca"); cJSON_AddNumberToObject(o, "v", 1); cJSON_AddNumberToObject(o, "em", floor(n * 1000));
  cJSON_AddStringToObject(a, "nome", it->name ? it->name : ""); cJSON_AddStringToObject(a, "tipo", it->type ? it->type : ""); cJSON_AddNumberToObject(a, "t", it->season); cJSON_AddNumberToObject(a, "e", it->episode);
  cJSON_AddStringToObject(a, "ep", it->epTitle ? it->epTitle : ""); cJSON_AddStringToObject(a, "arte", web(it->art)); cJSON_AddNumberToObject(a, "estado", state);
  cJSON_AddNumberToObject(a, "pos", pos > 0 ? floor(pos * 1000) : 0); cJSON_AddNumberToObject(a, "dur", dur > 0 ? floor(dur * 1000) : 0);
  if (it->hasNext) { cJSON *x = cJSON_AddObjectToObject(a, "prox"); cJSON_AddStringToObject(x, "se", it->nextSe ? it->nextSe : ""); cJSON_AddStringToObject(x, "ep", it->nextTitle ? it->nextTitle : ""); }
  put(o);
}
void agora_end(void) { if (!G.on) return; G.on = 0; G.key[0] = 0; cwAt = 0; cwLast[0] = 0; }
static void ep_of(const Item *it, const char *vid, int *s, int *e) { /* what follows the title's own id: "tt1" ":2:5" is season 2, episode 5; "kitsu:244" ":41" is episode 41, no season; -1 when it does not say */
  *s = *e = -1; size_t n = strlen(it->id); if (strcmp(it->type, "series") || !n || strncmp(vid, it->id, n) || vid[n] != ':') return;
  const char *a = vid + n + 1, *c = strchr(a, ':'); if (c) { *s = atoi(a); *e = atoi(c + 1); } else if (*a) *e = atoi(a); }
static cJSON *title(const Item *it, const char *vid) {
  int s, e; ep_of(it, vid, &s, &e); cJSON *o = cJSON_CreateObject(); cJSON_AddStringToObject(o, "id", it->id); cJSON_AddStringToObject(o, "tipo", it->type); cJSON_AddStringToObject(o, "nome", it->name);
  cJSON_AddStringToObject(o, "vid", vid); cJSON_AddNumberToObject(o, "t", s); cJSON_AddNumberToObject(o, "e", e);
  char p[600], bg[600] = ""; cJSON_AddStringToObject(o, "capa", web(sb_poster_of(it, p, sizeof p))); Item b = *it; sb_bg_mid(&b, bg, sizeof bg); cJSON_AddStringToObject(o, "arte", web(bg)); return o; }
/* etapa-132: what there is to watch (estante.json), for the Moto to answer "what do I watch today?" and to open it by the
   home screen's own card link: Continue Watching, newest first; the new episodes out and the ones of the next two weeks, and the films saved and
   not seen yet, for it to tell when one comes out */
static void shelf(void) {
  cJSON *o = cJSON_CreateObject(), *a = cJSON_AddArrayToObject(o, "vendo"), *b = cJSON_AddArrayToObject(o, "vem"), *c = cJSON_AddArrayToObject(o, "novos"), *d = cJSON_AddArrayToObject(o, "quero"); ItemList l; memset(&l, 0, sizeof l); lib_cw_items(&l);
  for (int i = 0; i < l.n && i < SHELF; i++) { const Item *it = &l.items[i]; CwInfo ci; memset(&ci, 0, sizeof ci); lib_cw_info(it, &ci); cJSON *x = title(it, it->videoId[0] ? it->videoId : it->id);
    cJSON_AddNumberToObject(x, "novos", it->newEp); cJSON_AddNumberToObject(x, "feito", floor(it->progress * 100)); cJSON_AddNumberToObject(x, "resta", it->progress > 0 ? floor(ci.leftMin) : 0); cJSON_AddItemToArray(a, x); }
  itemlist_clear(&l); memset(&l, 0, sizeof l); notify_fresh(&l);
  for (int i = 0; i < l.n && i < 12; i++) { const Item *it = &l.items[i]; cJSON *x = title(it, it->videoId); cJSON_AddNumberToObject(x, "sai", it->airAt); cJSON_AddItemToArray(c, x); }
  itemlist_clear(&l); memset(&l, 0, sizeof l); notify_upcoming(&l);
  for (int i = 0; i < l.n && i < 20; i++) { const Item *it = &l.items[i]; cJSON *x = title(it, it->videoId); cJSON_AddNumberToObject(x, "sai", it->airAt); cJSON_AddItemToArray(b, x); }
  itemlist_clear(&l); int n = 0; const cJSON *f;
  cJSON_ArrayForEach(f, lib_all()) { if (n >= 40) break; if (strcmp(js_str(f, "type", ""), "movie") || js_bool(f, "removed", 0) || js_bool(f, "temp", 0) || lib_movie_watched(f)) continue;
    Item it; memset(&it, 0, sizeof it); snprintf(it.id, sizeof it.id, "%s", js_str(f, "_id", "")); snprintf(it.type, sizeof it.type, "movie"); snprintf(it.name, sizeof it.name, "%s", js_str(f, "name", "")); snprintf(it.poster, sizeof it.poster, "%s", js_str(f, "poster", "")); snprintf(it.background, sizeof it.background, "%s", js_str(f, "background", ""));
    cJSON_AddItemToArray(d, title(&it, it.id)); n++; }
  char *s = cJSON_PrintUnformatted(o); if (!s || (shLast && !strcmp(s, shLast))) { free(s); cJSON_Delete(o); return; }
  free(shLast); shLast = s; cJSON_AddNumberToObject(o, "v", 1); put_as(o, "estante");
}
void agora_tick(void) { /* nothing playing: what waits to be continued, looked at every half a minute and written when it changed */
  if (G.on || !app_splash_done) return; double n = boot(); if (cwAt && n - cwAt < 30) return; cwAt = n; shelf();
  ItemList l; memset(&l, 0, sizeof l); lib_cw_items(&l); cJSON *a = NULL;
  if (l.n > 0 && l.items) { const Item *it = &l.items[0]; int s, e; ep_of(it, it->videoId, &s, &e);
    char bg[512] = ""; Item b = *it; sb_bg_mid(&b, bg, sizeof bg); a = cJSON_CreateObject(); cJSON_AddStringToObject(a, "nome", it->name); cJSON_AddStringToObject(a, "tipo", it->type); cJSON_AddNumberToObject(a, "t", s); cJSON_AddNumberToObject(a, "e", e);
    cJSON_AddNumberToObject(a, "novos", it->newEp); cJSON_AddNumberToObject(a, "feito", it->progress); cJSON_AddStringToObject(a, "arte", web(bg[0] ? bg : it->poster)); }
  free(l.items); char *s = a ? cJSON_PrintUnformatted(a) : NULL; const char *now = s ? s : "-"; if (!strncmp(now, cwLast, sizeof cwLast - 1)) { free(s); cJSON_Delete(a); return; }
  snprintf(cwLast, sizeof cwLast, "%s", now); free(s); cJSON *o = cJSON_CreateObject(); cJSON_AddNumberToObject(o, "v", 1); cJSON_AddNumberToObject(o, "em", floor(n * 1000)); if (a) cJSON_AddItemToObject(o, "continua", a); put(o);
}
