#include "core/agora.h"
#include "core/app.h"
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
static double cwAt; static char cwLast[2400];

static double boot(void) { struct timespec t; clock_gettime(CLOCK_BOOTTIME, &t); return (double)t.tv_sec + t.tv_nsec / 1e9; } /* (as /proc/uptime counts) */
static void put(cJSON *o) { /* whole or not at all: beside it first, then in its place */
  const char *d = plat_shared_dir(); char *s = d && d[0] ? cJSON_PrintUnformatted(o) : NULL; cJSON_Delete(o); if (!s) return;
  char p[1100], t[1100]; snprintf(p, sizeof p, "%s/agora.json", d); snprintf(t, sizeof t, "%s/agora.tmp", d);
  FILE *f = fopen(t, "w"); if (f) { int ok = fputs(s, f) >= 0; if (fclose(f)) ok = 0; if (!ok || rename(t, p)) unlink(t); } free(s);
}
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
void agora_tick(void) { /* nothing playing: what waits to be continued, looked at every half a minute and written when it changed */
  if (G.on || !app_splash_done) return; double n = boot(); if (cwAt && n - cwAt < 30) return; cwAt = n;
  ItemList l; memset(&l, 0, sizeof l); lib_cw_items(&l); cJSON *a = NULL;
  if (l.n > 0 && l.items) { const Item *it = &l.items[0]; int s = -1, e = -1; const char *c = strrchr(it->videoId, ':'); if (!strcmp(it->type, "series") && c && c > it->videoId) { const char *q = c - 1; while (q > it->videoId && *q != ':') q--; if (*q == ':') { s = atoi(q + 1); e = atoi(c + 1); } }
    char bg[512] = ""; Item b = *it; sb_bg_mid(&b, bg, sizeof bg); a = cJSON_CreateObject(); cJSON_AddStringToObject(a, "nome", it->name); cJSON_AddStringToObject(a, "tipo", it->type); cJSON_AddNumberToObject(a, "t", s); cJSON_AddNumberToObject(a, "e", e);
    cJSON_AddNumberToObject(a, "novos", it->newEp); cJSON_AddNumberToObject(a, "feito", it->progress); cJSON_AddStringToObject(a, "arte", web(bg[0] ? bg : it->poster)); }
  free(l.items); char *s = a ? cJSON_PrintUnformatted(a) : NULL; const char *now = s ? s : "-"; if (!strncmp(now, cwLast, sizeof cwLast - 1)) { free(s); cJSON_Delete(a); return; }
  snprintf(cwLast, sizeof cwLast, "%s", now); free(s); cJSON *o = cJSON_CreateObject(); cJSON_AddNumberToObject(o, "v", 1); cJSON_AddNumberToObject(o, "em", floor(n * 1000)); if (a) cJSON_AddItemToObject(o, "continua", a); put(o);
}
