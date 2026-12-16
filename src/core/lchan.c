#include "core/lchan.h"
#include "core/later.h"
#include "core/myrows.h"
#include "core/json.h"
#include "core/i18n.h"
#include "core/app.h"
#include "screens/player.h"
#include "cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#define MAXCH 11
#define MAXIT 60
#define BASE 1767225600L   /* 2026-01-01 00:00 UTC: where every schedule starts */
typedef struct { char id[64], type[16], name[160], poster[512]; } CI;
typedef struct { char name[96]; CI it[MAXIT]; int n; } Ch;
static Ch C[MAXCH]; static int nc; static double builtAt; static int curCh = -1; static char tunedId[64];
extern const char *player_title_id(void);

static int slot_min(const CI *c) { return !strcmp(c->type, "series") ? 50 : 110; }
static int cmp_ci(const void *a, const void *b) { return strcasecmp(((const CI *)a)->name, ((const CI *)b)->name); }
static void add_item(Ch *ch, const char *id, const char *type, const char *name, const char *poster) {
  if (ch->n >= MAXIT || strncmp(id, "tt", 2) || (strcmp(type, "movie") && strcmp(type, "series"))) return; for (int i = 0; i < ch->n; i++) if (!strcmp(ch->it[i].id, id)) return;
  CI *c = &ch->it[ch->n++]; snprintf(c->id, sizeof c->id, "%s", id); snprintf(c->type, sizeof c->type, "%s", type); snprintf(c->name, sizeof c->name, "%s", name); snprintf(c->poster, sizeof c->poster, "%s", poster ? poster : ""); }
static Ch tmpS, tmpF;
static void push(Ch *ch) { if (ch->n >= 2 && nc < MAXCH) C[nc++] = *ch; }
static void build(void) {
  if (builtAt && app_now() - builtAt < 120) return; builtAt = app_now(); nc = 0; int pt = !strncmp(i18n_lang(), "pt", 2);
  memset(&tmpS, 0, sizeof tmpS); memset(&tmpF, 0, sizeof tmpF); snprintf(tmpS.name, sizeof tmpS.name, "%s", pt ? "S\xc3\xa9ries da biblioteca" : "Library series"); snprintf(tmpF.name, sizeof tmpF.name, "%s", pt ? "Filmes da biblioteca" : "Library films");
  const cJSON *it; cJSON_ArrayForEach(it, lib_all()) { if (cJSON_IsTrue(cJSON_GetObjectItem(it, "removed"))) continue; const char *ty = js_str(it, "type", "");
    add_item(!strcmp(ty, "series") ? &tmpS : &tmpF, js_str(it, "_id", ""), ty, js_str(it, "name", ""), js_str(it, "poster", "")); }
  qsort(tmpS.it, (size_t)tmpS.n, sizeof(CI), cmp_ci); qsort(tmpF.it, (size_t)tmpF.n, sizeof(CI), cmp_ci); push(&tmpS); push(&tmpF);
  { ItemList l; memset(&tmpS, 0, sizeof tmpS); snprintf(tmpS.name, sizeof tmpS.name, "%s", pt ? "Assistir depois" : "Watch later");
    if (later_items(&l) > 0) { for (int i = 0; i < l.n; i++) add_item(&tmpS, l.items[i].id, l.items[i].type, l.items[i].name, l.items[i].poster); itemlist_clear(&l); } push(&tmpS); }
  for (int r = 0; r < myrows_count() && nc < MAXCH; r++) { ItemList l; if (myrows_items(r, &l) <= 0) continue; memset(&tmpS, 0, sizeof tmpS); snprintf(tmpS.name, sizeof tmpS.name, "%s", myrows_name(r));
    for (int i = 0; i < l.n; i++) add_item(&tmpS, l.items[i].id, l.items[i].type, l.items[i].name, l.items[i].poster); itemlist_clear(&l); push(&tmpS); } }
/* what is on channel c now: its title, its round, how far in (s), when it ends */
static const CI *now_on(int c, long *round, long *into, time_t *ends) {
  const Ch *ch = &C[c]; long cyc = 0; for (int i = 0; i < ch->n; i++) cyc += slot_min(&ch->it[i]) * 60L; if (cyc <= 0) return NULL;
  long t = (long)time(NULL) - BASE; if (t < 0) t = 0; *round = t / cyc; long p = t % cyc;
  for (int i = 0; i < ch->n; i++) { long d = slot_min(&ch->it[i]) * 60L; if (p < d) { *into = p; *ends = time(NULL) + (d - p); return &ch->it[i]; } p -= d; } return NULL; }
int lchan_items(ItemList *out) { memset(out, 0, sizeof *out); build(); if (!nc) return 0; out->items = calloc((size_t)nc, sizeof(Item)); if (!out->items) return 0; int pt = !strncmp(i18n_lang(), "pt", 2);
  for (int c = 0; c < nc; c++) { long r, in; time_t e; const CI *ci = now_on(c, &r, &in, &e); if (!ci) continue; Item *x = &out->items[out->n++];
    snprintf(x->id, sizeof x->id, "%s%d", LCHAN_PREFIX, c); snprintf(x->type, sizeof x->type, "%s", ci->type); snprintf(x->poster, sizeof x->poster, "%s", ci->poster);
    snprintf(x->name, sizeof x->name, "%s", C[c].name); struct tm tm; localtime_r(&e, &tm);
    snprintf(x->description, sizeof x->description, pt ? "Agora: %s \xc2\xb7 at\xc3\xa9 %02d:%02d" : "Now: %s \xc2\xb7 until %02d:%02d", ci->name, tm.tm_hour, tm.tm_min);
    snprintf(x->metaLine, sizeof x->metaLine, "%s", pt ? "Canal do Lumen" : "Lumen channel"); }
  out->total = out->n; return out->n; }
typedef struct { int c; long round, into; char id[64], type[16]; } Tune;
static void on_meta(cJSON *m, void *ud) { Tune *t = ud; char vid[SB_VID]; snprintf(vid, sizeof vid, "%s", t->id); long into = t->into;
  if (!strcmp(t->type, "series")) { const cJSON *v; int n = 0; static char vids[400][SB_VID];
    cJSON_ArrayForEach(v, js_arr(m, "videos")) { if (n >= 400) break; int se = (int)js_num(v, "season", 0); if (se <= 0) continue; const char *id = js_str(v, "id", ""); if (!*id) continue; snprintf(vids[n++], SB_VID, "%s", id); }
    if (n) snprintf(vid, sizeof vid, "%s", vids[t->round % n]); else { free(t); toast(!strncmp(i18n_lang(), "pt", 2) ? "Esse canal est\xc3\xa1 fora do ar agora" : "That channel is off the air", 2500, NULL); return; }
    int rt = atoi(js_str(m, "runtime", "")); long cap = (rt > 0 ? rt : 22) * 60L - 120; if (into > cap) into = cap > 0 ? cap : 0; }
  else { int rt = atoi(js_str(m, "runtime", "")); long cap = (rt > 0 ? rt : 100) * 60L - 300; if (into > cap) into = cap > 0 ? cap : 0; }
  snprintf(tunedId, sizeof tunedId, "%s", t->id); curCh = t->c;
  fprintf(stderr, "[lchan] channel %d: %s %s from %ld s\n", t->c, t->id, vid, into); player_cast_best(t->type, t->id, vid, (double)into); free(t); }
static void tune(int c) { build(); if (c < 0 || c >= nc) return; long r, in; time_t e; const CI *ci = now_on(c, &r, &in, &e); if (!ci) return;
  char m[200]; snprintf(m, sizeof m, "%s \xc2\xb7 %s", C[c].name, ci->name); toast(m, 3000, NULL);
  Tune *t = calloc(1, sizeof *t); if (!t) return; t->c = c; t->round = r; t->into = in; snprintf(t->id, sizeof t->id, "%s", ci->id); snprintf(t->type, sizeof t->type, "%s", ci->type); sb_meta(ci->type, ci->id, on_meta, t); }
void lchan_tune(const char *cardId) { if (strncmp(cardId, LCHAN_PREFIX, strlen(LCHAN_PREFIX))) return; tune(atoi(cardId + strlen(LCHAN_PREFIX))); }
int lchan_zap(int d) { if (curCh < 0 || !tunedId[0] || strcmp(player_title_id(), tunedId)) return 0; build(); if (!nc) return 0; int c = ((curCh + d) % nc + nc) % nc; tune(c); return 1; }
