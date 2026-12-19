/* The Library, built for the couch: the focused title on top as on Home (its logo, its facts, two lines about it,
   over its own backdrop), the categories and the sort as one row of round buttons (the focused one opens into a
   pill with its name and count, the current category stays open on a quiet surface, the sort always shows its
   order), and a grid of large posters under them, the focused row on top. */
#include "screens/retro.h"
#include "screens/mural.h"
#include "screens/diary.h"
#include "screens/board.h"
#include "screens/btrailer.h"
#include "screens/lib.h"
#include "core/keys.h"
#include "core/i18n.h"
#include "core/json.h"
#include "core/store.h"
#include "ui/shared.h"
#include "ui/gfx.h"
#include "ui/text.h"
#include "ui/img.h"
#include "ui/icon.h"
#include "ui/widgets.h"
#include "ui/sound.h"
#include "core/hit.h"
#include "core/coll.h"
#include "core/notify.h"
#include "core/scrobble.h"
#include "core/organize.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <stddef.h>

#define NF 7
#define NB (NF + 4)          /* the categories, the Calendar, then the sort */
#define B_CAL NF
#define B_WALL (NF + 1) /* etapa-73: the Wall */
#define B_DIARY (NF + 2) /* etapa-79: the film diary */
#define COLS 5
#define MAXSHOW 200
#define LW 300.0f            /* the posters */
#define LH 450.0f
#define LSTEP 352.0f
#define LROWH 486.0f
#define GRID_X 62.0f
#define GRID_TOP (g_seeAll ? 190.0f : 490.0f)
#define ROW0_Y (GRID_TOP + 36)
#define RAIL_X 48.0f
static int g_rowsOn; /* etapa-84: the Library in rows: the filters up top, the banner, the rows */
static int g_seeAll, g_seeF, g_stats, g_yr; static void stats_refresh(void);
static int g_type, g_hi; /* etapa-122: the header's tabs (0 All, 1 Movies, 2 Series, 3 Anime; g_hi 4 the order) */
static const char *TY_LB[4] = { "All", "Movies", "Series", "Anime" };
#define HDR_Y 112.0f /* etapa-121: a shelf's "See all": its filter as a grid, under its name (no banner, no filters) */
static Tween g_railA; static int g_railT = -1; /* etapa-118: the filters out of sight in the rows until the focus goes up to them */
#define RAIL_OFF (g_rowsOn ? 100.0f * (1 - g_railA.v) : 0.0f) /* (what the page moves up while they are away) */
#define RAIL_Y (g_rowsOn ? 140.0f : 410.0f)
static const char *F_LB[NF] = { "All", "Movies", "Series", "Collections", "In progress", "Watched", "Not watched" }; /* (what it holds first, then how far it is watched) */
static const char *F_IC[NF] = { "lib_all", "lib_movie", "lib_series", "lib_coll", "lib_prog", "lib_seen", "lib_new" };
#define F_COLL 3 /* the collections the Library's films are in, one poster each */
static const char *S_KEY[4] = { "added", "watched", "az", "year" };
static const char *S_LB[4] = { "Recently added", "Recently watched", "A\xe2\x80\x93Z", "Newest" };

typedef struct { Item it; int year, cw, done; double added, seen; float pct, left; char poster[512]; char ckey[24]; int nIn, nAll, det; } LibIt; /* ckey: a collection's card (nIn: its films in the Library; det: its own pictures and words in) */ /* poster: the address the card draws */
/* the head's words: its facts (they can come a moment later than the title, then they crossfade in place); mp and
   lftW: the meta line and the time left, measured when the facts are made */
typedef struct { int left; float pct; char meta[200], gen[200], bits[120], lft[80], desc[1024]; int measured; float lftW; MetaParts mp; } Facts;
#define FACTS_WORDS offsetof(Facts, measured) /* what is compared: the words, not their measures */
typedef struct { Item it; int on; char logo[512]; Facts f; } Head;
static struct {
  Tween sortDot; /* the lit dot of the sort pill (glides to the order chosen) */
  int built; unsigned ver; LibIt *all; int nall, nreal, capall; unsigned collVer; int *items; int n; int counts[NF];
  int zone; /* 0 the rail, 1 the grid */ int tab, ri, idx;
  /* the rail: each button glides to its place, its label fades in as it opens; three pills (current, sort, focus) */
  float lw[NB]; char lbl[NB][96], cnt[NF][12]; Tween bx[NB], la[NB], bw[NB]; /* bw: each button's width, gliding as it opens into a pill with its name */ Pill pc, ps, pf; Timer1 press; Nudge nudge; int laid;
  /* the grid */
  Tween gridY, fsc, osc; int fcur, fold; Timer1 ringPop, gridIn; Tween ringA;   /* the focused poster lifts (1.05), the one left settles back */
  /* the head: what is shown, what it replaces (held until the crossfade is over), and what comes next */
  Head cur, prev; Facts fprev; Timer1 headIn, factsIn; char hLogo[512];
  char wantId[SB_ID], shownId[SB_ID]; int wantIdx, wantStage; double wantAt, logoDeadline, metaDeadline;
  LibIt remIt; int remIdx; double remAt; /* one just taken out: it fades and shrinks where it was while the ones after move back a place */
} L;

/* ---- the data ---- */
static double iso_ms(const cJSON *v) {
  if (cJSON_IsNumber(v)) return v->valuedouble;
  if (cJSON_IsString(v) && v->valuestring) { struct tm tm; memset(&tm, 0, sizeof tm); int ms = 0;
    if (sscanf(v->valuestring, "%d-%d-%dT%d:%d:%d.%d", &tm.tm_year, &tm.tm_mon, &tm.tm_mday, &tm.tm_hour, &tm.tm_min, &tm.tm_sec, &ms) >= 6) { tm.tm_year -= 1900; tm.tm_mon -= 1; return (double)timegm(&tm) * 1000 + ms; } }
  return 0;
}
static void load(void) {
  free(L.all); L.all = NULL; L.nall = L.nreal = L.capall = 0; L.collVer = 0; cJSON *lib = store_node("lib"); if (!cJSON_IsObject(lib)) return;
  int cap = cJSON_GetArraySize(lib); if (!cap) return; L.capall = cap * 2; L.all = calloc((size_t)L.capall, sizeof *L.all); /* (room for a collection card per film at most) */
  const cJSON *x; cJSON_ArrayForEach(x, lib) {
    if (js_bool(x, "removed", 0) || !js_str(x, "name", "")[0]) continue;
    LibIt *o = &L.all[L.nall++]; Item *it = &o->it; const cJSON *st = js_obj(x, "state");
    snprintf(it->id, sizeof it->id, "%s", js_str(x, "_id", "")); snprintf(it->type, sizeof it->type, "%s", !strcmp(js_str(x, "type", ""), "series") ? "series" : "movie");
    snprintf(it->name, sizeof it->name, "%s", js_str(x, "name", "")); snprintf(it->poster, sizeof it->poster, "%s", js_str(x, "poster", ""));
    snprintf(it->background, sizeof it->background, "%s", js_str(x, "background", "")); snprintf(it->logo, sizeof it->logo, "%s", js_str(x, "logo", ""));
    const char *vid = js_str(st, "video_id", ""); snprintf(it->videoId, sizeof it->videoId, "%s", *vid ? vid : it->id);
    o->year = atoi(js_str(x, "year", "")); if (!o->year) o->year = atoi(js_str(x, "releaseInfo", ""));
    o->added = iso_ms(cJSON_GetObjectItemCaseSensitive(x, "_ctime")); if (!o->added) o->added = iso_ms(cJSON_GetObjectItemCaseSensitive(x, "_mtime"));
    o->seen = iso_ms(cJSON_GetObjectItemCaseSensitive(st, "lastWatched"));
    CwInfo ci; o->cw = lib_cw_info(it, &ci); if (o->cw) { o->pct = ci.pct; o->left = ci.leftMin; it->progress = ci.pct; it->left = ci.leftMin; }
    o->done = lib_item_watched(it);
    sb_poster_of(it, o->poster, sizeof o->poster);
  }
  L.nreal = L.nall;
}
/* the collections the Library's films and shows are in: one card each, its titles kept in the Library counted. A card
   shows once its collection's details are in and it has two titles or more (never one that turns out to be none);
   made again whenever more is known */
static int coll_cards(void) {
  int before = L.nall - L.nreal; L.nall = L.nreal;
  static struct { char key[24]; int n; char name[160], poster[400], bd[400], ov[600]; } LD[256]; static int nld; int asks = 0;
  for (int j = 0; j < L.nreal; j++) { const LibIt *o = &L.all[j]; char key[24]; const char *nm; if (coll_of(o->it.type, o->it.id, key, sizeof key, &nm) != 1) continue;
    int li = -1; for (int i = 0; i < nld; i++) if (!strcmp(LD[i].key, key)) { li = i; break; }
    if (li < 0) { if (nld >= 256) continue; int kn = asks < 8 ? coll_known(key) : 0; /* (eight on their way at a time: the collections' own small store never drops one; those kept on disk come at once) */
      if (kn == 0) { asks++; continue; } const Coll *d = kn > 0 ? coll_get(key) : NULL;
      li = nld++; if (!d) { snprintf(LD[li].key, sizeof LD[li].key, "%s", key); LD[li].n = 0; continue; } /* (not a collection: remembered, no card) */ snprintf(LD[li].key, sizeof LD[li].key, "%s", key); LD[li].n = d->n; snprintf(LD[li].name, sizeof LD[li].name, "%s", d->name[0] ? d->name : nm); snprintf(LD[li].poster, sizeof LD[li].poster, "%s", d->poster); snprintf(LD[li].bd, sizeof LD[li].bd, "%s", d->backdrop); snprintf(LD[li].ov, sizeof LD[li].ov, "%s", d->overview); }
    if (LD[li].n < 2) continue;
    LibIt *c = NULL; for (int k = L.nreal; k < L.nall; k++) if (!strcmp(L.all[k].ckey, key)) { c = &L.all[k]; break; }
    if (!c) { if (L.nall >= L.capall) continue; c = &L.all[L.nall++]; memset(c, 0, sizeof *c); snprintf(c->ckey, sizeof c->ckey, "%s", key); c->det = 1; snprintf(c->it.type, sizeof c->it.type, "collection"); snprintf(c->it.id, sizeof c->it.id, "coll:%s", key);
      snprintf(c->it.name, sizeof c->it.name, "%s", LD[li].name); snprintf(c->poster, sizeof c->poster, "%s", LD[li].poster[0] ? LD[li].poster : o->poster); snprintf(c->it.poster, sizeof c->it.poster, "%s", c->poster);
      snprintf(c->it.background, sizeof c->it.background, "%s", LD[li].bd[0] ? LD[li].bd : o->it.background); snprintf(c->it.description, sizeof c->it.description, "%s", LD[li].ov); c->year = o->year; c->nAll = LD[li].n; }
    c->nIn++; if (o->year && (!c->year || o->year < c->year)) c->year = o->year; if (o->added > c->added) c->added = o->added; if (o->seen > c->seen) c->seen = o->seen; }
  return L.nall - L.nreal != before || asks;
}
static int type_ok(const LibIt *o) { /* etapa-122: the header's tab: anime is animation from Japan (by the details already known) */
  if (o->ckey[0] || !g_type) return 1; if (g_type == 1) return !strcmp(o->it.type, "movie");
  const cJSON *m = sb_meta_cached(o->it.type, o->it.id), *g; int an = 0; cJSON_ArrayForEach(g, js_arr(m, "genres")) if (cJSON_IsString(g) && (!strcasecmp(g->valuestring, "Animation") || !strcasecmp(g->valuestring, "Anime") || !strcasecmp(g->valuestring, "Animação"))) an = 1;
  int jp = an && (strstr(js_str(m, "country", ""), "Japan") || strstr(js_str(m, "country", ""), "JP") || strstr(js_str(m, "country", ""), "Jap"));
  if (g_type == 3) return jp; return !strcmp(o->it.type, "series") && !jp; }
static int pass(const LibIt *o, int f) {
  if (o->ckey[0] || f == F_COLL) return o->ckey[0] && f == F_COLL; /* (a collection's card: under Collections only) */
  switch (f) { case 0: return 1; case 1: return !strcmp(o->it.type, "movie"); case 2: return !strcmp(o->it.type, "series");
    case 4: return o->cw; case 5: return o->done; default: return !o->done && !o->cw; } /* (3: Collections, above) */
}
static int sort_key(void) { const char *s = store_get("libSort", "added"); for (int i = 0; i < 4; i++) if (!strcmp(s, S_KEY[i])) return i; return 0; }
static int g_sk;
static int cmp(const void *a, const void *b) {
  const LibIt *x = &L.all[*(const int *)a], *y = &L.all[*(const int *)b]; double d;
  if (g_sk == 2) return strcasecmp(x->it.name, y->it.name);
  if (g_sk == 3 && y->year != x->year) return y->year - x->year;
  if (g_sk == 1 && (d = y->seen - x->seen) != 0) return d > 0 ? 1 : -1;
  d = y->added - x->added; return d > 0 ? 1 : d < 0 ? -1 : 0;
}
static void head_want(void);
static void rows_build(void);
static void rows_off(void);
static void ys_calc(void); static void ys_tick(void); /* etapa-117 */
static void render(void) {
  free(L.items); L.items = NULL; L.n = 0; g_sk = sort_key();
  for (int t = 0; t < NF; t++) { L.counts[t] = 0; for (int j = 0; j < L.nall; j++) if (pass(&L.all[j], t)) L.counts[t]++; snprintf(L.cnt[t], sizeof L.cnt[t], "%d", L.counts[t]); }
  int *tmp = malloc((L.nall ? L.nall : 1) * sizeof *tmp), m = 0; for (int j = 0; j < L.nall; j++) if (pass(&L.all[j], L.tab) && (!g_seeAll || type_ok(&L.all[j]))) tmp[m++] = j;
  qsort(tmp, m, sizeof *tmp, cmp); L.n = m < MAXSHOW ? m : MAXSHOW; L.items = tmp;
  if (L.idx > L.n - 1) L.idx = L.n ? L.n - 1 : 0;
  rows_off(); if (!g_seeAll && strcmp(store_get("libRows", "true"), "false")) rows_build(); /* etapa-84 */ /* (etapa-121: a See all: its grid) */
  ys_calc(); /* etapa-117 */
  timer_start(&L.gridIn, 0.3f + 0.12f); /* (the pill row keeps its motion: a filter applied on the move must not snap it) */ /* a new filter or order: the cards rise into place one column after another */
}
static const LibIt *at(int i) { return i >= 0 && i < L.n ? &L.all[L.items[i]] : NULL; }

/* ---- etapa-84: the Library's own Home ("All"): rows as a streaming service has them (Continue watching, Recently
   added, My list in the order chosen, Not watched yet, Watched films, Watched series, the genres it holds most,
   Collections), the focused title in the banner above (the head: backdrop, logo, year, length, IMDb, genres, the
   story). The other filters keep their grid. The rows reuse the grid's list: L.items holds every row's titles one
   row after another, so the banner, the card menu and OK work as they did. ---- */
#define MAXR 12
#define RCW 204.0f   /* a row's posters */
#define RCH 306.0f
#define RSTEP 226.0f
#define RROWH 384.0f
#define RTOP 330.0f /* etapa-122: the shelves, under the header and the year's strip */
static int HB; /* the banner's button in focus (zone 2): Watch now, My list, More info */
static struct { int on, nr, cur, start[MAXR], len[MAXR], col[MAXR], filt[MAXR], tot[MAXR]; char title[MAXR][80]; Tween y, off[MAXR]; int built; } RW; /* filt: the shelf's filter (-1 none: no See all), tot: how many it holds */
static uint32_t lred(float a) { return acc_a(a); } /* etapa-117: the theme's accent (it was a red of its own) */
static double g_key(const LibIt *o, int how) { return how == 1 ? o->seen : how == 2 ? -(double)o->year : o->added; }
static int g_how;
static int cmp_how(const void *a, const void *b) { double x = g_key(&L.all[*(const int *)a], g_how), y = g_key(&L.all[*(const int *)b], g_how); return x < y ? 1 : x > y ? -1 : 0; }
static int rows_add(int *flat, int *nf, const char *title, int *ix, int n, int max) {
  if (n <= 0 || RW.nr >= MAXR) return 0; int r = RW.nr++; RW.filt[r] = -1; RW.tot[r] = n; if (n > max) n = max; snprintf(RW.title[r], sizeof RW.title[r], "%s", title); RW.start[r] = *nf; RW.len[r] = n;
  for (int i = 0; i < n; i++) flat[(*nf)++] = ix[i]; if (RW.col[r] >= n) RW.col[r] = n - 1; return 1; }
static void rows_build(void) {
  char keep[80] = ""; if (RW.on && RW.cur < RW.nr) snprintf(keep, sizeof keep, "%s", RW.title[RW.cur]);
  int cap = L.nall * 4 + 8, *flat = malloc((size_t)cap * sizeof *flat), *ix = malloc((size_t)(L.nall + 1) * sizeof *ix), nf = 0, n; if (!flat || !ix) { free(flat); free(ix); return; }
  int oldCol[MAXR]; char oldT[MAXR][80]; int on = RW.nr; for (int r = 0; r < on; r++) { oldCol[r] = RW.col[r]; snprintf(oldT[r], 80, "%s", RW.title[r]); }
  RW.nr = 0; memset(RW.col, 0, sizeof RW.col);
  #define PICK(cond) do { n = 0; for (int j = 0; j < L.nreal; j++) { const LibIt *o = &L.all[j]; if (type_ok(o) && (cond)) ix[n++] = j; } } while (0) /* etapa-121: (the shelves are every filter at once) */
  /* etapa-117: no Continue watching here: Home has it */
  { ItemList fr; memset(&fr, 0, sizeof fr); if (notify_fresh(&fr) > 0) { n = 0; /* etapa-87: your series with an episode out lately, not seen yet (Trakt's too) */
      for (int i = 0; i < fr.n; i++) for (int j = 0; j < L.nreal; j++) if (!strcmp(L.all[j].it.id, fr.items[i].id)) { int dup = 0; for (int q = 0; q < n; q++) dup |= ix[q] == j; if (!dup) ix[n++] = j; break; }
      rows_add(flat, &nf, T("New episodes"), ix, n, 30); } itemlist_clear(&fr); }
  /* etapa-121: the shelves: each filter its own row (20 at most, then See all) */
  #define SHELF(f, how, title) do { PICK(pass(o, f)); if (how < 0) { g_sk = sort_key(); qsort(ix, (size_t)n, sizeof *ix, cmp); } else { g_how = how; qsort(ix, (size_t)n, sizeof *ix, cmp_how); } if (rows_add(flat, &nf, title, ix, n, 20)) RW.filt[RW.nr - 1] = f; } while (0)
  SHELF(4, 1, T("In progress")); SHELF(6, -1, T("Not watched (shelf)")); SHELF(1, -1, T("Movies")); SHELF(2, -1, T("Series")); SHELF(5, 1, T("Watched (shelf)"));
  #undef SHELF
  { /* the genres it holds most (from the titles' details already known), four rows at most, three titles or more each */
    struct { char g[48]; int c; } G[48]; int ng = 0;
    for (int j = 0; j < L.nreal; j++) {  const cJSON *m = sb_meta_cached(L.all[j].it.type, L.all[j].it.id), *g; cJSON_ArrayForEach(g, js_arr(m, "genres")) if (cJSON_IsString(g)) { int k = 0; for (; k < ng; k++) if (!strcmp(G[k].g, g->valuestring)) break; if (k == ng && ng < 48) { snprintf(G[ng].g, sizeof G[ng].g, "%s", g->valuestring); G[ng++].c = 0; } if (k < 48) G[k].c++; } }
    for (int gp = 0; gp < 4; gp++) { int b = -1; for (int k = 0; k < ng; k++) if (G[k].c >= 3 && (b < 0 || G[k].c > G[b].c)) b = k; if (b < 0) break;
      n = 0; for (int j = 0; j < L.nreal; j++) {  const cJSON *m = sb_meta_cached(L.all[j].it.type, L.all[j].it.id), *g; cJSON_ArrayForEach(g, js_arr(m, "genres")) if (cJSON_IsString(g) && !strcmp(g->valuestring, G[b].g)) { ix[n++] = j; break; } }
      g_how = 0; qsort(ix, (size_t)n, sizeof *ix, cmp_how); rows_add(flat, &nf, T(G[b].g), ix, n, 40); G[b].c = 0; } }
  PICK(1); g_sk = sort_key(); qsort(ix, (size_t)n, sizeof *ix, cmp); if (rows_add(flat, &nf, T("My collection"), ix, n, 20)) RW.filt[RW.nr - 1] = 0; /* etapa-123: everything, in the order chosen */
  n = 0; for (int j = L.nreal; j < L.nall; j++) if (L.all[j].ckey[0]) ix[n++] = j; if (rows_add(flat, &nf, T("Collections"), ix, n, 20)) RW.filt[RW.nr - 1] = F_COLL;
  #undef PICK
  for (int r = 0; r < RW.nr; r++) for (int q = 0; q < on; q++) if (!strcmp(RW.title[r], oldT[q])) { RW.col[r] = oldCol[q] < RW.len[r] ? oldCol[q] : RW.len[r] - 1; break; } /* (each row keeps its place across a refresh) */
  RW.cur = 0; for (int r = 0; keep[0] && r < RW.nr; r++) if (!strcmp(RW.title[r], keep)) { RW.cur = r; break; }
  free(ix); free(L.items); L.items = flat; L.n = nf; RW.on = 1; if (!RW.built) { RW.built = 1; tween_set(&RW.y, 0); }
  L.idx = RW.nr ? RW.start[RW.cur] + RW.col[RW.cur] : 0; g_rowsOn = RW.nr > 0 || g_type; /* (a tab with nothing: the header stays) */
}
static void rows_off(void) { RW.on = 0; g_rowsOn = 0; }
static int rows_mode(void) { return RW.on && RW.nr > 0; }
static void rows_paint(void) { if (!rows_mode()) return; tween_to(&RW.y, (float)RW.cur, 0.34f, EASE_OUT);
  for (int r = 0; r < RW.nr; r++) { int c = RW.col[r]; float o = c > 1 ? (c - 1) * RSTEP : 0; tween_to(&RW.off[r], o, 0.3f, EASE_OUT); } }


/* ---- the rail ---- */
static void rail_labels(void) {
  for (int i = 0; i < NB; i++) {
    if (i < NF) { snprintf(L.lbl[i], sizeof L.lbl[i], "%s", T(F_LB[i])); L.lw[i] = text_width(L.lbl[i], 26, 600, 0) + 12 + text_width(L.cnt[i], 26, 600, 0) + 26; }
    else if (i == B_CAL) { snprintf(L.lbl[i], sizeof L.lbl[i], "%s", T("Your year")); L.lw[i] = text_width(L.lbl[i], 26, 600, 0) + 26; }
    else if (i == B_WALL) { snprintf(L.lbl[i], sizeof L.lbl[i], "%s", T("For today")); L.lw[i] = text_width(L.lbl[i], 26, 600, 0) + 26; }
    else if (i == B_DIARY) { snprintf(L.lbl[i], sizeof L.lbl[i], "%s", T("Diary")); L.lw[i] = text_width(L.lbl[i], 26, 600, 0) + 26; }
    else { snprintf(L.lbl[i], sizeof L.lbl[i], "%s", T(S_LB[sort_key()])); L.lw[i] = text_width(L.lbl[i], 26, 600, 0) + 16 + 3 * 13 + 22 + 26; } } /* (and its four dots, the current one a short pill) */
}
static int is_open(int i) { int fi = L.zone == 0 ? L.ri : -1; return i == fi || i == L.tab || i == NB - 1; }
static float btn_w(int i) { if (i == B_CAL || i == B_WALL || i == B_DIARY) return 76; return is_open(i) ? 76 + L.lw[i] : 76; } /* etapa-81: the three round ones never widen (they ran over the filters): their name shows under them */
static void rail_paint(int snap) {
  rail_labels(); float x = 0; int fi = L.zone == 0 ? L.ri : -1; /* the bar taking the focus leaves the pill where it was, as the page does */
  float px[NB], pw[NB];
  for (int i = 0; i < NB; i++) { float w = btn_w(i); if (i == B_CAL) x = SB_W - 2 * RAIL_X - btn_w(NB - 1) - 16 - btn_w(B_WALL) - 16 - btn_w(B_DIARY) - 16 - w; /* the Calendar and the order sit apart at the far end: they do not filter */ px[i] = x; pw[i] = w;
    if (snap || !L.laid) { tween_set(&L.bx[i], x); tween_set(&L.bw[i], w); } else { tween_to(&L.bx[i], x, GLIDE_DUR, GLIDE_EASE); tween_to(&L.bw[i], w, GLIDE_DUR, GLIDE_EASE); }
    tween_to(&L.la[i], is_open(i) ? 1 : 0, snap ? 0 : 0.18f, EASE_IN_OUT); if (snap || !L.laid) tween_set(&L.la[i], is_open(i) ? 1 : 0);
    x += w + 16; }
  L.laid = 1;
  if (fi != L.tab) pill_to(&L.pc, px[L.tab], RAIL_Y, pw[L.tab], 76); else pill_hide(&L.pc);
  if (fi != NB - 1) pill_to(&L.ps, px[NB - 1], RAIL_Y, pw[NB - 1], 76); else pill_hide(&L.ps);
  if (fi >= 0) pill_to(&L.pf, px[fi], RAIL_Y, pw[fi], 76); else pill_hide(&L.pf);
}

/* ---- the head: the focused title, shortly after the focus rests there ---- */
static void head_facts(const Item *h, const cJSON *m, Facts *F) {
  const LibIt *o = NULL; for (int j = 0; j < L.nall; j++) if (!strcmp(L.all[j].it.id, h->id)) { o = &L.all[j]; break; }
  memset(F, 0, sizeof *F);
  if (m) { const char *rel = js_str(m, "releaseInfo", js_str(m, "year", "")), *rt = js_str(m, "runtime", ""), *ir = js_str(m, "imdbRating", ""); char irb[16];
    { const cJSON *n = cJSON_GetObjectItemCaseSensitive(m, "imdbRating"); if (cJSON_IsNumber(n) && n->valuedouble > 0) { snprintf(irb, sizeof irb, "%.1f", n->valuedouble); ir = irb; } } /* a number too */
    snprintf(F->meta, sizeof F->meta, "%s %s %s%s", rel, rt, *ir ? "IMDb " : "", ir);
    const cJSON *gs = js_arr(m, "genres"); if (gs) { int n = 0; const cJSON *g; cJSON_ArrayForEach(g, gs) { if (n >= 3 || !cJSON_IsString(g)) break; size_t l = strlen(F->gen); snprintf(F->gen + l, sizeof F->gen - l, "%s%s", n ? T(", ") : "", T(g->valuestring)); n++; } }
    snprintf(F->desc, sizeof F->desc, "%s", js_str(m, "description", "")); }
  else if (o && o->ckey[0]) { char n[16], m[16]; snprintf(n, sizeof n, "%d", o->nIn); snprintf(m, sizeof m, "%d", o->nAll); snprintf(F->bits, sizeof F->bits, "%s  \xc2\xb7  %s  \xc2\xb7  %s", T("Collection"), T1("{n} titles", "n", m), T1("{n} in your Library", "n", n)); snprintf(F->desc, sizeof F->desc, "%s", o->it.description); }
  else if (o) { char y[16] = ""; if (o->year) snprintf(y, sizeof y, "%d", o->year); snprintf(F->bits, sizeof F->bits, "%s%s%s", T(!strcmp(o->it.type, "series") ? "Series" : "Movie"), y[0] ? "  \xc2\xb7  " : "", y); }
  if (o && o->cw) { if (o->left < 1) snprintf(F->lft, sizeof F->lft, "%s", T("Less than a minute left")); else { char r[32]; int mn = (int)(o->left + 0.5f); sb_fmt_runtime(mn < 1 ? 1 : mn, r, sizeof r); snprintf(F->lft, sizeof F->lft, "%s", T1("{t} left", "t", r)); } F->left = 1; F->pct = o->pct; }
  else if (o && o->done) snprintf(F->lft, sizeof F->lft, "%s", T("Watched"));
}
/* the facts came after the title showed: the old words stay and the new ones crossfade over them (0.35 s, the page's
   'ease'), never a redraw from empty */
static void on_head_meta(cJSON *m, void *ud) { (void)ud; if (!m || SCR != SCR_LIB || !L.cur.on || strcmp(js_str(m, "id", ""), L.cur.it.id)) return;
  Facts F; head_facts(&L.cur.it, m, &F); if (!memcmp(&F, &L.cur.f, FACTS_WORDS)) return;
  L.fprev = L.cur.f; L.cur.f = F; timer_start(&L.factsIn, 0.35f); }
/* a title's details asked once: its answer is on its way (the meta call itself does not merge requests) */
static void meta_once(const Item *it) {
  static char asked[16][SB_ID]; static double askedAt[16]; static int an; double now = app_now();
  if (!strcmp(it->type, "collection") || sb_meta_cached(it->type, it->id)) return; /* (a collection: its words are its own) */
  for (int i = 0; i < 16; i++) if (!strcmp(asked[i], it->id) && now - askedAt[i] < 15) return;
  snprintf(asked[an], sizeof asked[an], "%s", it->id); askedAt[an] = now; an = (an + 1) % 16;
  sb_meta(it->type, it->id, on_head_meta, NULL);
}
/* the titles around the focus, once it rests: their backdrops (at the size the backdrop draws them), logos and
   details are ready before the remote gets there, so the next one shows at once */
static void head_ahead(int idx) {
  for (int d = -2; d <= 2; d++) { const LibIt *o = at(idx + d); if (!o) continue; char bu[512];
    if (d) { const char *b = sb_bg_hi(&o->it, bu, sizeof bu); if (b && *b) img_prefetch(b, bg_w(), bg_h()); }
    if (sb_is_imdb(o->it.id)) { char lu[160]; snprintf(lu, sizeof lu, "https://images.metahub.space/logo/medium/%s/img", o->it.id); img_prefetch_pri(lu, 520, 140); } else if (o->it.logo[0]) img_prefetch_pri(o->it.logo, 520, 140);
    meta_once(&o->it); }
}
/* the text art of the posters around the focus, every way it can move next, asked for at once (at the size the
   head draws it), and again every half second while it rests (kept recently used, never evicted under it) */
static void logos_ahead(int idx) {
  for (int d = -COLS - 1; d <= COLS + 1; d++) { const LibIt *o = at(idx + d); if (!o) continue;
    if (sb_is_imdb(o->it.id)) { char lu[160]; snprintf(lu, sizeof lu, "https://images.metahub.space/logo/medium/%s/img", o->it.id); img_prefetch_pri(lu, 520, 140); } else if (o->it.logo[0]) img_prefetch_pri(o->it.logo, 520, 140); }
}
static void head_want(void) {
  logos_ahead(L.zone >= 1 ? L.idx : 0);
  const LibIt *o = at(L.zone >= 1 ? L.idx : 0);
  if (!o) { if (L.cur.on) { L.prev = L.cur; L.cur.on = 0; timer_start(&L.headIn, 0.35f); } L.shownId[0] = L.wantId[0] = 0; L.wantStage = 0; return; }
  if (!strcmp(L.shownId, o->it.id)) { L.wantStage = 0; L.wantId[0] = 0; return; } /* already there (or on its way) */
  if (L.wantStage && !strcmp(L.wantId, o->it.id)) return;
  snprintf(L.wantId, sizeof L.wantId, "%s", o->it.id); L.wantIdx = L.items[L.zone >= 1 ? L.idx : 0]; L.wantStage = 1; L.wantAt = app_now() + (L.shownId[0] ? 0.22 : 0);
}
static void head_tick(void) {
  double now = app_now();
  { static double lgAt; if (now - lgAt > 0.5) { lgAt = now; logos_ahead(L.zone >= 1 ? L.idx : 0); } }
  if (L.wantStage == 1 && now >= L.wantAt) { const LibIt *o = &L.all[L.wantIdx]; snprintf(L.shownId, sizeof L.shownId, "%s", o->it.id); L.wantStage = 2;
    if (sb_is_imdb(o->it.id)) snprintf(L.hLogo, sizeof L.hLogo, "https://images.metahub.space/logo/medium/%s/img", o->it.id); else snprintf(L.hLogo, sizeof L.hLogo, "%s", o->it.logo);
    if (L.hLogo[0]) img_prefetch_pri(L.hLogo, 520, 140); L.logoDeadline = now + 0.7; L.metaDeadline = now + 0.45;
    meta_once(&o->it);
    head_ahead(L.zone >= 1 ? L.idx : 0);
    char bu[512], pu[512]; bg_set(sb_bg_hi(&o->it, bu, sizeof bu), 0, sb_poster_of(&o->it, pu, sizeof pu)); } /* the backdrop keeps the old one up until the new one is decoded, then crossfades */
  if (L.wantStage == 2) { const LibIt *o = &L.all[L.wantIdx];
    cJSON *m = sb_meta_cached(o->it.type, o->it.id);
    int ready = (!L.hLogo[0] || img_loaded(L.hLogo) || img_failed(L.hLogo) || now >= L.logoDeadline) && (m || now >= L.metaDeadline); if (L.hLogo[0]) img_get(L.hLogo, 520, 140, NULL);
    if (ready) { L.wantStage = 0; L.wantId[0] = 0; if (L.hLogo[0] && !img_loaded(L.hLogo)) L.hLogo[0] = 0; /* too late: the name */
      /* the title shown so far stays and fades out while the new one fades in over it (0.35 s, the page's 'ease') */
      float k = L.headIn.on ? timer_x(&L.headIn) : 1; if (L.cur.on && k > 0.5f) L.prev = L.cur; /* (mid-crossfade: the one most seen stays) */
      L.cur.it = o->it; L.cur.on = 1; snprintf(L.cur.logo, sizeof L.cur.logo, "%s", L.hLogo); head_facts(&o->it, m, &L.cur.f); L.factsIn.on = 0;
      timer_start(&L.headIn, 0.35f); } }
}

/* ---- the screen ---- */
static void lift(int i) { if (i == L.fcur) return; L.fold = L.fcur; tween_set(&L.osc, L.fsc.v); tween_to(&L.osc, 1, 0.24f, EASE_OUT); L.fcur = i; tween_set(&L.fsc, 1); if (i >= 0) { tween_to(&L.fsc, 1.05f, 0.24f, EASE_OUT); static double last; if (focus_pops(&last)) timer_start(&L.ringPop, 0.2f); else L.ringPop.on = 0; } } /* held: no pop, the outline stays lit on the poster */
static void paint(void) { rail_paint(0); if (!g_rowsOn && !g_seeAll) head_want(); /* etapa-117: the rows have no banner */
  lift(L.zone == 1 ? L.idx : -1);
  tween_to(&L.ringA, L.zone == 1 ? 1 : 0, 0.16f, EASE_IN_OUT);
  int row = L.zone == 1 ? L.idx / COLS : 0; tween_to(&L.gridY, -row * LROWH, 0.32f, EASE_OUT); rows_paint(); }
static void enter(const void *p) {
  (void)p; int keep = L.built && L.ver == lib_version(); if (g_seeAll) { g_seeAll = 0; L.tab = 0; keep = 0; } /* etapa-121: back on the shelves each visit */ if (!L.built) L.zone = 1; /* the first visit opens on the grid */ L.built = 1;
  if (!keep) { L.ver = lib_version(); load(); coll_cards(); L.collVer = coll_version(); render(); }
  L.pc.dur = L.ps.dur = L.pf.dur = GLIDE_DUR; L.cur.on = L.cur.on && L.shownId[0]; L.prev.on = 0; L.headIn.on = L.factsIn.on = 0; rail_paint(1);
  if (!L.n) { L.zone = 0; L.ri = L.tab; }
  if (L.cur.on) { char bu[512], pu[512]; bg_set(sb_bg_mid(&L.cur.it, bu, sizeof bu), 0, sb_poster_of(&L.cur.it, pu, sizeof pu)); } /* the head kept from the last visit: its backdrop again (Home had set its own since; the head's picker does not set it for a title already shown) */
  L.fcur = L.fold = -1; paint(); tween_set(&L.gridY, L.gridY.to);
  timer_start(&L.gridIn, 0.3f + 0.12f); if (L.cur.on) timer_start(&L.headIn, 0.35f); /* every visit: the cards rise in and the head fades up again, not only the first */
}
/* before the first visit: the titles sorted, the first two rows of posters (as drawn) and the first title's
   backdrop, logo and details */
int lib_warm(void) {
  if (SCR == SCR_LIB) return 1;
  if (!L.built) { L.zone = 1; L.built = 1; L.ver = lib_version(); load(); coll_cards(); L.collVer = coll_version(); render(); return 0; }
  int ok = 1;
  if (img_budget_mb() < 80) { const LibIt *o = at(0); if (o) head_ahead(0); return !o || sb_meta_cached(o->it.type, o->it.id) != NULL; } /* a small picture budget: the data only (see board_warm) */
  for (int i = 0; i < COLS * 2 && i < L.n; i++) { const char *src = at(i)->poster; if (!src[0]) continue;
    img_get_shaped(src, (int)LW, (int)LH, CARD_R, 0); if (!img_shaped_loaded(src, (int)LW, (int)LH, CARD_R, 0) && !img_shaped_failed(src, (int)LW, (int)LH, CARD_R, 0)) ok = 0; }
  const LibIt *o = at(0); if (!o) return ok;
  char bu[512]; const char *b = sb_bg_hi(&o->it, bu, sizeof bu); if (b && *b) { img_get(b, bg_w(), bg_h(), NULL); if (!img_loaded(b) && !img_failed(b)) ok = 0; }
  head_ahead(0); return ok && sb_meta_cached(o->it.type, o->it.id) != NULL;
}
void lib_from_bar(void) { if (g_seeAll) { L.zone = 1; paint(); return; } if (rows_mode() && L.n) { L.zone = 1; L.idx = RW.start[RW.cur] + RW.col[RW.cur]; } else { L.zone = 0; L.ri = L.tab; } paint(); } /* etapa-118: in the rows, straight to the titles (the filters wait above) */
static int see_tile(void) { return rows_mode() && L.zone == 1 && RW.cur < RW.nr && RW.col[RW.cur] >= RW.len[RW.cur]; } /* etapa-121: the See all card has the focus */
static const Item *focused(void) { if (see_tile() || g_stats || L.zone == 3) return NULL; const LibIt *o = L.zone >= 1 ? at(L.idx) : NULL; return o ? &o->it : NULL; }
/* etapa-87: "For today": five of your titles, other ones each day: one under way, a film not seen, one of the genre you
   hold most, the one waiting longest, and one by chance */
static int today_picks(Item *out) {
  int n = 0, *use = calloc((size_t)(L.nreal + 1), sizeof(int)); if (!use) return 0; unsigned seed = (unsigned)(time(NULL) / 86400) * 2654435761u;
  #define TAKE(j) do { if ((j) >= 0 && !use[j] && n < 5) { use[j] = 1; out[n++] = L.all[j].it; } } while (0)
  #define RND(cond) do { int c = 0; for (int j = 0; j < L.nreal; j++) { const LibIt *o = &L.all[j]; if (!use[j] && (cond)) c++; } if (c) { int k = (int)((seed = seed * 1103515245u + 12345u) >> 8) % c; for (int j = 0; j < L.nreal; j++) { const LibIt *o = &L.all[j]; if (!use[j] && (cond) && !k--) { TAKE(j); break; } } } } while (0)
  RND(o->cw);
  RND(!o->done && !o->cw && !strcmp(o->it.type, "movie"));
  { char top[48] = ""; int best = 0; for (int r = 0; r < RW.nr; r++) if (RW.start[r] >= 0 && strcmp(RW.title[r], T("Continue Watching")) && strcmp(RW.title[r], T("New episodes")) && strcmp(RW.title[r], T("Recently added")) && strncmp(RW.title[r], T("My list"), strlen(T("My list"))) && strcmp(RW.title[r], T("Not watched yet")) && strcmp(RW.title[r], T("Watched films")) && strcmp(RW.title[r], T("Watched series")) && strcmp(RW.title[r], T("Collections")) && RW.len[r] > best) { best = RW.len[r]; snprintf(top, sizeof top, "%s", RW.title[r]); }
    if (top[0]) for (int r = 0; r < RW.nr; r++) if (!strcmp(RW.title[r], top)) { int c = 0; for (int q = 0; q < RW.len[r]; q++) { int j = L.items[RW.start[r] + q]; if (j < L.nreal && !use[j] && !L.all[j].done) c++; } if (c) { int k = (int)((seed = seed * 1103515245u + 12345u) >> 8) % c; for (int q = 0; q < RW.len[r]; q++) { int j = L.items[RW.start[r] + q]; if (j < L.nreal && !use[j] && !L.all[j].done && !k--) { TAKE(j); break; } } } break; } }
  { int old = -1; for (int j = 0; j < L.nreal; j++) if (!use[j] && !L.all[j].done && !L.all[j].cw && (old < 0 || L.all[j].added < L.all[old].added)) old = j; TAKE(old); }
  while (n < 5) { int before = n; RND(!o->done); if (n == before) break; }
  #undef TAKE
  #undef RND
  free(use); return n; }
static void lib_open(const Item *it);
static void see_all(int f) { g_seeAll = 1; g_seeF = f; L.tab = f; L.idx = 0; L.zone = 1; tween_set(&L.gridY, 0); render(); paint(); sound_play(SND_FILTER); }
static void see_back(void) { int f = g_seeF; g_seeAll = 0; L.tab = 0; L.zone = 1; render(); for (int r = 0; r < RW.nr; r++) if (RW.filt[r] == f) { RW.cur = r; break; } if (rows_mode()) L.idx = RW.start[RW.cur] + (RW.col[RW.cur] < RW.len[RW.cur] ? RW.col[RW.cur] : RW.len[RW.cur] - 1); paint(); }
static int key(int k) {
  if (g_stats) { if (k == K_LEFT || k == K_RIGHT) { int y = g_yr + (k == K_RIGHT ? 1 : -1); if (y >= 0 && y < 3) { g_yr = y; sound_play(SND_FILTER); stats_refresh(); } else nudge_start(&L.nudge, k); return 1; } /* etapa-124 */
    if (k == K_BACK || k == K_OK || k == K_UP) { g_stats = 0; L.zone = 3; sound_play(SND_FOCUS); paint(); } return 1; } /* etapa-123 */
  if (L.zone == 3) { /* etapa-123: the year's strip */
    if (k == K_OK) { g_stats = 1; sound_play(SND_FILTER); stats_refresh(); return 1; }
    if (k == K_UP) { L.zone = 0; g_hi = g_type; sound_play(SND_FOCUS); paint(); return 1; }
    if (k == K_DOWN) { if (rows_mode()) { L.zone = 1; L.idx = RW.start[RW.cur] + (RW.col[RW.cur] < RW.len[RW.cur] ? RW.col[RW.cur] : RW.len[RW.cur] - 1); sound_play(SND_FOCUS); paint(); } return 1; }
    if (k == K_BACK) { L.zone = 0; g_hi = g_type; paint(); return 1; }
    nudge_start(&L.nudge, k); return 1; }
  if (g_seeAll && k == K_BACK) { see_back(); return 1; } /* etapa-121: Back from See all: the shelves again, on that shelf */
  if (L.zone == 0 && (rows_mode() || g_rowsOn)) { /* etapa-122: the header: All / Movies / Series / Anime, then the order */
    if (k == K_RIGHT || k == K_LEFT) { int h = g_hi + (k == K_RIGHT ? 1 : -1); if (h < 0 || h > 4) { nudge_start(&L.nudge, k); return 1; } g_hi = h; sound_play(SND_FILTER);
      if (h < 4 && h != g_type) { g_type = h; render(); } paint(); return 1; }
    if (k == K_OK && g_hi == 4) { int si = (sort_key() + 1) % 4; store_set("libSort", S_KEY[si]); sound_play(SND_FILTER); render(); paint(); return 1; }
    if (k == K_DOWN || k == K_OK) { L.zone = 3; sound_play(SND_FOCUS); paint(); return 1; } /* etapa-123: down to the year's strip */
    if (k == K_UP) { topnav_focus(); return 1; }
    if (k == K_BACK) return 0;
    return 1; }
  if (L.zone == 0) {
    int r0 = L.ri;
    if (k == K_RIGHT) { if (L.ri < NB - 1) L.ri++; else nudge_start(&L.nudge, k); }
    else if (k == K_LEFT) { if (L.ri > 0) L.ri--; else nudge_start(&L.nudge, k); }
    if (L.ri != r0) sound_play(SND_FILTER); /* the filters' own tap */
    if ((k == K_RIGHT || k == K_LEFT) && L.ri < NF && L.ri != L.tab) { L.tab = L.ri; L.idx = 0; render(); } /* a filter applies as the focus lands on it */
    else if (k == K_UP) { topnav_focus(); rail_paint(0); return 1; }
    else if (k == K_OK && L.ri == B_DIARY) { timer_start(&L.press, 0.25f); static Item dv[300]; int n = diary_items(dv, 300); if (n) mural_open(dv, n, 0); else toast(T("Your diary is empty: finish a film and give it stars"), 3000, NULL); return 1; }
    else if (k == K_OK && L.ri == B_WALL) { timer_start(&L.press, 0.25f); Item v[5]; int n = today_picks(v); if (n) mural_open(v, n, 0); else toast(T("Add a few titles to your library first"), 3000, NULL); return 1; } /* etapa-87: For today: five of yours */
    else if (k == K_OK && L.ri == B_CAL) { timer_start(&L.press, 0.25f); retro_open(); return 1; } /* etapa-73: the Calendar is up by the clock now: here, your year */
    else if (k == K_OK && L.ri == NB - 1) { int si = (sort_key() + 1) % 4; store_set("libSort", S_KEY[si]); sound_play(SND_FILTER); L.idx = 0; timer_start(&L.press, 0.25f); render(); paint(); return 1; } /* OK on the sort: the next order */
    else if (k == K_DOWN || (k == K_OK && L.ri < NF)) { L.ri = L.tab; if (L.n) { L.zone = 1; if (rows_mode()) { L.idx = RW.start[RW.cur] + RW.col[RW.cur]; } /* etapa-117: straight to the rows (no banner) */ } else nudge_start(&L.nudge, k); } /* down (or OK) into the titles */
    else if (k == K_BACK) return 0;
    paint(); return 1; }
  if (rows_mode() && L.zone == 2) { /* etapa-84: the banner's buttons */
    if (k == K_RIGHT) { if (HB < 2) HB++; else nudge_start(&L.nudge, k); }
    else if (k == K_LEFT) { if (HB > 0) HB--; else nudge_start(&L.nudge, k); }
    else if (k == K_DOWN) { L.zone = 1; }
    else if (k == K_UP || k == K_BACK) { L.zone = 0; L.ri = L.tab; }
    else if (k == K_PLAY || k == K_PLAYPAUSE) { const LibIt *o = at(L.idx); if (o) lib_open(&o->it); return 1; }
    else return 1;
    sound_play(SND_FOCUS); paint(); return 1; }
  if (rows_mode()) { int r = RW.cur; /* etapa-84: the rows: across a row, down and up between them */
    int more = RW.filt[r] >= 0 && RW.tot[r] > RW.len[r]; /* etapa-121: a See all card after the last */
    if (k == K_OK && RW.col[r] >= RW.len[r]) { see_all(RW.filt[r]); return 1; }
    if (k == K_RIGHT) { if (RW.col[r] < RW.len[r] - 1 + more) RW.col[r]++; else nudge_start(&L.nudge, k); }
    else if (k == K_LEFT) { if (RW.col[r] > 0) RW.col[r]--; else nudge_start(&L.nudge, k); }
    else if (k == K_DOWN) { if (r < RW.nr - 1) RW.cur++; else nudge_start(&L.nudge, k); }
    else if (k == K_UP) { if (r > 0) RW.cur--; else { L.zone = 3; } } /* etapa-123: up to the year's strip */
    else if (k == K_PLAY || k == K_PLAYPAUSE) { const LibIt *o = at(L.idx); if (o) lib_open(&o->it); return 1; } /* play: straight on (resumes where it was) */
    else if (k == K_BACK) { if (RW.cur > 0) { RW.cur = 0; } else { L.zone = 0; L.ri = L.tab; } } /* back: to the top, then to the filters */
    else return 1;
    L.idx = RW.start[RW.cur] + (RW.col[RW.cur] < RW.len[RW.cur] ? RW.col[RW.cur] : RW.len[RW.cur] - 1); sound_play(SND_FOCUS); paint(); return 1; }
  int i0 = L.idx;
  if (k == K_RIGHT) { if (L.idx % COLS < COLS - 1 && L.idx < L.n - 1) L.idx++; else nudge_start(&L.nudge, k); }
  else if (k == K_LEFT) { if (L.idx % COLS > 0) L.idx--; else nudge_start(&L.nudge, k); }
  else if (k == K_DOWN) { if (L.idx + COLS < L.n) L.idx += COLS; else if (L.idx / COLS < (L.n - 1) / COLS) L.idx = L.n - 1; else nudge_start(&L.nudge, k); }
  else if (k == K_UP) { if (L.idx >= COLS) L.idx -= COLS; else if (g_seeAll) { topnav_focus(); return 1; } else { L.zone = 0; L.ri = L.tab; } }
  else if (k == K_BACK) return 0;
  (void)i0; paint(); return 1;
}
static void tick(float dt) {
  { static char last[SB_ID]; const LibIt *o = L.zone == 1 && !topNav.active ? at(L.idx) : NULL; /* etapa-123: the Lumen's colour follows the title focused (when the accent follows the titles) */
    if (o && strcmp(last, o->it.id)) { snprintf(last, sizeof last, "%s", o->it.id); char lu[512]; accent_scope(o->it.id, o->poster[0] ? o->poster : o->it.poster, sb_logo_of(&o->it, lu, sizeof lu)); } }
  if (L.built && L.ver != lib_version()) { L.ver = lib_version();
    int nw = L.n; LibIt *was = nw ? malloc(sizeof(LibIt) * (size_t)nw) : NULL; if (was) for (int i = 0; i < nw; i++) was[i] = *at(i); /* the grid as it was, to find one taken out */
    load(); coll_cards(); L.collVer = coll_version(); render();
    if (was && L.n == nw - 1) for (int i = 0; i < nw; i++) { int in = 0; for (int j = 0; j < L.n && !in; j++) in = !strcmp(at(j)->it.id, was[i].it.id); if (!in) { L.remIt = was[i]; L.remIdx = i; L.remAt = app_now(); break; } }
    free(was); if (!L.n) { L.zone = 0; L.ri = L.tab; } paint(); } /* the library changed (the card menu, a sync) */
  if (L.built && L.collVer != coll_version()) { L.collVer = coll_version(); int grew = coll_cards(); /* more known about the collections */
    if (L.tab == F_COLL && grew) { char fid[SB_ID] = ""; const LibIt *f = at(L.idx); if (f) snprintf(fid, sizeof fid, "%s", f->it.id); int had = L.n; render(); if (had) L.gridIn.on = 0; /* (the cards there stay put: only the new one comes) */
      for (int i = 0; fid[0] && i < L.n; i++) if (!strcmp(at(i)->it.id, fid)) { L.idx = i; break; } paint(); }
    else if (grew) { int c = 0; for (int j = 0; j < L.nall; j++) if (pass(&L.all[j], F_COLL)) c++; L.counts[F_COLL] = c; snprintf(L.cnt[F_COLL], sizeof L.cnt[F_COLL], "%d", c); rail_paint(0); } }
  for (int i = 0; i < NB; i++) { tween_tick(&L.bx[i], dt); tween_tick(&L.la[i], dt); tween_tick(&L.bw[i], dt); }
  pill_tick(&L.pc, dt); pill_tick(&L.ps, dt); pill_tick(&L.pf, dt); timer_tick(&L.press, dt); nudge_tick(&L.nudge, dt);
  tween_tick(&RW.y, dt); for (int r = 0; r < MAXR; r++) tween_tick(&RW.off[r], dt); /* etapa-84 (the rows had stood still) */
  { int t = !g_rowsOn || L.zone == 0; if (t != g_railT) { if (g_railT < 0) tween_set(&g_railA, (float)t); else tween_to(&g_railA, (float)t, 0.28f, EASE_OUT); g_railT = t; } tween_tick(&g_railA, dt); } /* etapa-118 */
  tween_tick(&L.gridY, dt); tween_tick(&L.sortDot, dt); tween_tick(&L.fsc, dt); tween_tick(&L.osc, dt); tween_tick(&L.ringA, dt); timer_tick(&L.ringPop, dt); timer_tick(&L.gridIn, dt); timer_tick(&L.headIn, dt); timer_tick(&L.factsIn, dt);
  head_tick(); ys_tick(); /* etapa-117 */
}
static float col_x(int c) { float x = GRID_X + c * LSTEP; return app_rtl() ? SB_W - x - LW : x; }
/* the pointer: on a category or the sort, on a poster */
static void rail_focus(int i, int b) { (void)b; int was = topNav.active; topNav.active = 0; if (was || L.zone != 0 || L.ri != i) { L.zone = 0; L.ri = i; paint(); } }
static void card_focus(int i, int b) { (void)b; if (rows_mode()) for (int r = 0; r < RW.nr; r++) if (i >= RW.start[r] && i < RW.start[r] + RW.len[r]) { RW.cur = r; RW.col[r] = i - RW.start[r]; break; } int was = topNav.active; topNav.active = 0; if (was || L.zone != 1 || L.idx != i) { L.zone = 1; L.idx = i; paint(); } }
static void draw_card(const LibIt *o, float x, float y, int load) {
  const char *src = o->poster; GLuint t = src[0] && (load || img_shaped_loaded(src, (int)LW, (int)LH, CARD_R, 0)) ? img_get_shaped(src, (int)LW, (int)LH, CARD_R, 0) : 0;
  int failed = !t && (!src[0] || img_shaped_failed(src, (int)LW, (int)LH, CARD_R, 0));
  if (!failed) ph_picture(t, x, y, LW, LH, CARD_R, WHITE_A(255)); /* the waiting look until the poster has faded in over it (corners are in the picture) */
  else card_standin(&o->it, x, y, LW, LH, CARD_R, 0, 0); /* the art failed: its stand-in, never an empty card */
  if (o->done) { float bx = app_rtl() ? x + 12 : x + LW - 12 - 46; gfx_shadow(bx, y + 14, 46, 46, 23, 10, BLACK_A(140)); gfx_circle(bx + 23, y + 12 + 23, 23, acc_a(0.96f)); icon_draw("check", bx + 9, y + 12 + 9, 28, WHITE_A(255)); }
  if (o->cw) { gfx_rrect(x + 12, y + LH - 12 - 5, LW - 24, 5, 2.5f, WHITE_A(64)); float pw = (LW - 24) * clampf(o->pct, 0, 1); if (pw > 1) gfx_rrect(app_rtl() ? x + LW - 12 - pw : x + 12, y + LH - 12 - 5, pw, 5, 2.5f, WHITE_A(255)); }
}
static void facts_draw(Facts *F, float hx, float y, int al, int rtl) {
  float mw;
  if (!F->measured || ((F->meta[0] || F->gen[0]) && meta_stale(&F->mp))) { F->measured = 1; /* on the first frame they show */
    if (F->meta[0] || F->gen[0]) meta_prep(&F->mp, F->meta, F->gen, NULL, 25); F->lftW = F->lft[0] ? text_width(F->lft, 25, 600, 0) : 0; }
  if (F->meta[0] || F->gen[0]) mw = meta_draw_p(&F->mp, hx, y, WHITE_A(255), al);
  else mw = text_draw(F->bits, hx, y, 25, 600, WHITE_A(255), 0, 0, al);
  if (F->lft[0]) { float lx = mw > 0 ? 22 : 0, tw = F->lftW; text_draw(F->lft, rtl ? hx - mw - lx : hx + mw + lx, y, 25, 600, WHITE_A(255), 0, 0, al);
    if (F->left) { float bx = rtl ? hx - mw - lx - tw - 18 - 200 : hx + mw + lx + tw + 18, by = y + text_line_height(25) / 2 - 3; gfx_rrect(bx, by, 200, 6, 3, WHITE_A(64)); float pw = 200 * clampf(F->pct, 0, 1); gfx_rrect(rtl ? bx + 200 - pw : bx, by, pw, 6, 3, WHITE_A(255)); } }
  y += text_line_height(25) + 12;
  if (F->desc[0]) text_draw_wrapped(F->desc, hx, y, 1150, 2, 27, 400, WHITE_A(209), 0, al, 40);
}
/* one title in the head at alpha a; old = the facts it had a moment ago, still fading out under the new ones (fk) */
static void head_draw(Head *h, Facts *old, float a, float fk) {
  if (a <= 0.001f) return; int rtl = app_rtl(), al = rtl ? ALIGN_RIGHT : ALIGN_LEFT; float hx = rtl ? SB_W - 48 : 48;
  gfx_opacity_push(a);
  float y = g_rowsOn ? 238 : 104, lmax = g_rowsOn ? 118 : 140; float asp; GLuint lt = h->logo[0] ? img_get(h->logo, 520, 140, &asp) : 0;
  if (lt) { float w = 520, hh = w / asp; if (hh > lmax) { hh = lmax; w = hh * asp; } { char sk[80]; snprintf(sk, sizeof sk, "logo:%s", h->it.id); sx_image(sk, lt, rtl ? hx - w : hx, y, w, hh, 0, WHITE_A(255), 0, 0, 1, 1); } y += hh; }
  else { char sk[80]; snprintf(sk, sizeof sk, "logo:%s", h->it.id); sx_text_wrapped(sk, h->it.name, hx, y, 1200, 1, 64, 800, WHITE_A(255), -1, al, 64 * 1.05f); y += 64 * 1.05f; }
  y += 18;
  if (old && fk < 1) { gfx_opacity_push(1 - fk); facts_draw(old, hx, y, al, rtl); gfx_opacity_pop(); gfx_opacity_push(fk); facts_draw(&h->f, hx, y, al, rtl); gfx_opacity_pop(); }
  else facts_draw(&h->f, hx, y, al, rtl);
  gfx_opacity_pop();
}
/* etapa-84: the rows drawn: each row's name, its posters sliding so the focused one stays in view; the focused poster
   grows a little with a red edge and glow; a progress line on what is under way; the page darker under the banner */
static void rcard(const LibIt *o, float x, float y, int load, int foc, float k) {
  const char *src = o->poster; GLuint t = src[0] && (load || img_shaped_loaded(src, (int)RCW, (int)RCH, CARD_R, 0)) ? img_get_shaped(src, (int)RCW, (int)RCH, CARD_R, 0) : 0;
  if (foc && k > 0.01f) { gfx_shadow(x, y + 10, RCW, RCH, CARD_R, 46, lred(0.55f * k)); }
  if (t || (src[0] && !img_shaped_failed(src, (int)RCW, (int)RCH, CARD_R, 0))) ph_picture(t, x, y, RCW, RCH, CARD_R, WHITE_A(255)); else card_standin(&o->it, x, y, RCW, RCH, CARD_R, 0, 0);
  if (o->done) { gfx_circle(x + RCW - 30, y + 30, 18, lred(0.95f)); icon_draw("check", x + RCW - 42, y + 18, 24, WHITE_A(255)); }
  if (o->cw) { gfx_rrect(x + 10, y + RCH - 14, RCW - 20, 5, 2.5f, WHITE_A(70)); float pw = (RCW - 20) * clampf(o->pct, 0, 1); if (pw > 1) gfx_rrect(x + 10, y + RCH - 14, pw, 5, 2.5f, lred(1)); }
  if (o->ckey[0]) { char c[16]; snprintf(c, sizeof c, "%d", o->nIn); gfx_rrect(x + 10, y + 10, text_width(c, 20, 800, 0) + 20, 32, 16, BLACK_A(170)); text_draw(c, x + 20, y + 26 - text_line_height(20) / 2, 20, 800, WHITE_A(240), 0, 0, ALIGN_LEFT); }
  if (foc && k > 0.01f) gfx_ring(x - 5, y - 5, RCW + 10, RCH + 10, CARD_R + 5, 4, lred(k));
}
/* ---- etapa-117: "Your year" at the top of the rows, in place of the big banner: films, titles and hours this year
   and the last 52 weeks, from Trakt's history when this TV is connected (else from the Library and the time watched) ---- */
static struct { int films, titles, hours, wk[52], wmax; } YS;
typedef struct { int on, pend, page, films, mins, wk[52], wmax, nseen, titles; double askedAt; char seen[300][16];
  int eps, mon[12], wd[7], hr[24], tmin[300], ngn, gn[24], binge, run, bulk; char tname[300][64], gname[24][32], runShow[16]; int runDay; } Hist; /* etapa-123: the statistics' parts */
/* etapa-124: [0] this year (also the strip and the 52 weeks), [1] last year, [2] all of it: the statistics' tabs */
static Hist HS[3];
#define TH HS[0]
#define SH HS[g_yr]
static double th_time(const char *iso) { struct tm tm; memset(&tm, 0, sizeof tm); if (sscanf(iso, "%d-%d-%dT%d:%d:%d", &tm.tm_year, &tm.tm_mon, &tm.tm_mday, &tm.tm_hour, &tm.tm_min, &tm.tm_sec) < 6) return 0; tm.tm_year -= 1900; tm.tm_mon -= 1; return (double)timegm(&tm) * 1000; }
static void th_ask_i(int hi);
static void th_ask(void) { th_ask_i(0); }
static void ys_calc(void);
static const char *ent_show(const cJSON *e) { int mv = !strcmp(js_str(e, "type", ""), "movie"); return js_str(js_obj(js_obj(e, mv ? "movie" : "show"), "ids"), "imdb", ""); }
static void th_got(int st, const unsigned char *b, size_t len, void *ud) { (void)len; int hi = (int)(uintptr_t)ud; Hist *H = &HS[hi]; H->pend = 0;
  cJSON *j = st == 200 ? cJSON_Parse((const char *)b) : NULL; if (!cJSON_IsArray(j)) { cJSON_Delete(j); return; }
  time_t now = time(NULL); struct tm tn; localtime_r(&now, &tn); int yr = hi == 0 ? tn.tm_year : hi == 1 ? tn.tm_year - 1 : -1; double nowMs = (double)now * 1000;
  int n = cJSON_GetArraySize(j); double *ats = calloc((size_t)(n ? n : 1), sizeof *ats); char *bulk = calloc((size_t)(n ? n : 1), 1);
  /* etapa-124: real hours only: what was marked all at once (the same title within a minute, or anything in the same second) counts for nothing */
  for (int k = 0; k < n && ats; k++) ats[k] = th_time(js_str(cJSON_GetArrayItem(j, k), "watched_at", ""));
  for (int k = 0; k < n && ats && bulk; k++) for (int d = -1; d <= 1; d += 2) { int q = k + d; if (q < 0 || q >= n) continue; double dt = ats[k] - ats[q]; if (dt < 0) dt = -dt;
      if (dt < 2000 || (dt < 60000 && !strcmp(ent_show(cJSON_GetArrayItem(j, k)), ent_show(cJSON_GetArrayItem(j, q))))) bulk[k] = 1; }
  for (int k = 0; k < n; k++) { const cJSON *e = cJSON_GetArrayItem(j, k); double at = ats ? ats[k] : 0; if (at <= 0) continue; if (bulk && bulk[k]) { H->bulk++; continue; }
    int mv = !strcmp(js_str(e, "type", ""), "movie");
    const cJSON *m = js_obj(e, mv ? "movie" : "episode"), *sh = js_obj(e, "show"); const char *imdb = js_str(js_obj(mv ? m : sh, "ids"), "imdb", "");
    int w = (int)((nowMs - at) / (7 * 86400000.0)); if (w >= 0 && w < 52) { H->wk[51 - w]++; if (H->wk[51 - w] > H->wmax) H->wmax = H->wk[51 - w]; }
    time_t s = (time_t)(at / 1000); struct tm ts; localtime_r(&s, &ts); if (yr >= 0 && ts.tm_year != yr) continue;
    int mn = (int)js_num(m, "runtime", mv ? 110 : 40); if (mv) H->films++; else H->eps++; H->mins += mn;
    H->mon[ts.tm_mon] += mn; H->wd[ts.tm_wday] += mn; H->hr[ts.tm_hour] += mn;
    { const cJSON *g; cJSON_ArrayForEach(g, js_arr(mv ? m : sh, "genres")) if (cJSON_IsString(g)) { int q = 0; for (; q < H->ngn; q++) if (!strcmp(H->gname[q], g->valuestring)) break; if (q == H->ngn && H->ngn < 24) snprintf(H->gname[H->ngn++], 32, "%s", g->valuestring); if (q < H->ngn) H->gn[q] += mn; } }
    if (!mv && *imdb) { int dy = ts.tm_yday + ts.tm_year * 400; if (H->runDay == dy && !strcmp(H->runShow, imdb)) H->run++; else { H->run = 1; H->runDay = dy; snprintf(H->runShow, sizeof H->runShow, "%s", imdb); } if (H->run > H->binge) H->binge = H->run; }
    if (*imdb) { int had = -1; for (int i2 = 0; i2 < H->nseen && had < 0; i2++) if (!strcmp(H->seen[i2], imdb)) had = i2;
      if (had < 0) { H->titles++; if (H->nseen < 300) { had = H->nseen; snprintf(H->seen[H->nseen++], 16, "%s", imdb); snprintf(H->tname[had], 64, "%s", js_str(mv ? m : sh, "title", "")); H->tmin[had] = 0; } }
      if (had >= 0) H->tmin[had] += mn; } }
  free(ats); free(bulk); cJSON_Delete(j);
  if (n >= 500 && H->page < (hi == 2 ? 20 : 8)) { H->page++; th_ask_i(hi); return; }
  H->on = 1; if (hi == 0) ys_calc(); }
static void th_ask_i(int hi) { Hist *H = &HS[hi]; char p[240], a[48] = "", z[48] = ""; time_t now = time(NULL); struct tm tn; localtime_r(&now, &tn);
  if (hi == 0) { time_t t = now - 364 * 86400; struct tm tm; gmtime_r(&t, &tm); strftime(a, sizeof a, "&start_at=%Y-%m-%dT00:00:00.000Z", &tm); } /* (a year back: the 52 weeks) */
  else if (hi == 1) { snprintf(a, sizeof a, "&start_at=%d-01-01T00:00:00.000Z", tn.tm_year + 1899); snprintf(z, sizeof z, "&end_at=%d-12-31T23:59:59.000Z", tn.tm_year + 1899); }
  if (H->page <= 1) { int g = H->on; memset(H, 0, sizeof *H); H->on = g; H->page = 1; }
  snprintf(p, sizeof p, "/sync/history?extended=full&limit=500&page=%d%s%s", H->page, a, z); H->pend = scrobble_get(p, th_got, (void *)(uintptr_t)hi) ? 1 : 0; H->askedAt = app_now(); }
static void stats_refresh(void) { if (scrobble_state() == TRAKT_LINKED && !SH.pend && (!SH.askedAt || app_now() - SH.askedAt > 1800)) th_ask_i(g_yr); }
static void ys_calc(void) {
  memset(&YS, 0, sizeof YS);
  if (TH.on) { YS.films = TH.films; YS.titles = TH.titles; YS.hours = (TH.mins + 30) / 60; memcpy(YS.wk, TH.wk, sizeof YS.wk); YS.wmax = TH.wmax; return; }
  time_t now = time(NULL); struct tm tn; localtime_r(&now, &tn); double nowMs = (double)now * 1000;
  for (int j = 0; j < L.nreal; j++) { const LibIt *o = &L.all[j]; if (o->seen <= 0 || strncmp(o->it.id, "tt", 2)) continue; /* (channels are not counted) */
    int w = (int)((nowMs - o->seen) / (7 * 86400000.0)); if (w >= 0 && w < 52) { YS.wk[51 - w]++; if (YS.wk[51 - w] > YS.wmax) YS.wmax = YS.wk[51 - w]; }
    time_t s = (time_t)(o->seen / 1000); struct tm ts; localtime_r(&s, &ts); if (ts.tm_year != tn.tm_year) continue;
    YS.titles++; if (o->done && !strcmp(o->it.type, "movie")) YS.films++; }
  char key[8]; snprintf(key, sizeof key, "p%d", prof_cur()); YS.hours = (int)(js_num(cJSON_GetObjectItem(store_node("watchStats"), key), "total", 0) / 3600 + 0.5);
}
static void ys_tick(void) { if (scrobble_state() == TRAKT_LINKED && !TH.pend && (!TH.askedAt || app_now() - TH.askedAt > 1800)) th_ask(); }
#define YS_Y 206.0f
#define YS_H 92.0f
/* ---- etapa-123: the statistics (OK on the year's strip): numbers, hours by month, genres, the favourite day, the
   titles watched longest, the longest run, the favourite hour; in the accent (it follows the title focused last) ---- */
static const char *GEN_PT(const char *g) { static const char *k[][2] = { { "drama", "Drama" }, { "thriller", "Suspense" }, { "action", "A\xc3\xa7\xc3\xa3o" }, { "anime", "Anime" }, { "comedy", "Com\xc3\xa9""dia" }, { "crime", "Crime" }, { "adventure", "Aventura" }, { "science-fiction", "Fic\xc3\xa7\xc3\xa3o cient\xc3\xad""fica" }, { "fantasy", "Fantasia" }, { "horror", "Terror" }, { "romance", "Romance" }, { "animation", "Anima\xc3\xa7\xc3\xa3o" }, { "mystery", "Mist\xc3\xa9rio" }, { "documentary", "Document\xc3\xa1rio" }, { "family", "Fam\xc3\xad""lia" }, { "superhero", "Super-her\xc3\xb3i" }, { "war", "Guerra" }, { "history", "Hist\xc3\xb3ria" } };
  for (size_t i = 0; i < sizeof k / sizeof *k; i++) if (!strcmp(g, k[i][0])) return k[i][1]; return g; }
static void st_card(float x, float y, float w, float h) { gfx_rrect(x, y, w, h, 30, WHITE_A(14)); gfx_ring(x, y, w, h, 30, 1.5f, WHITE_A(24)); }
static void stats_draw(void) {
  gfx_rect(0, 0, SB_W, SB_H, col_alpha(PAGE, 1)); time_t now = time(NULL); struct tm tn; localtime_r(&now, &tn); char t[96];
  gfx_rrect(62, HDR_Y + 10, 8, 58, 4, acc_a(1)); if (g_yr == 2) snprintf(t, sizeof t, "Tudo o que voc\xc3\xaa assistiu"); else snprintf(t, sizeof t, "%s %d", T("Your year in numbers"), tn.tm_year + 1900 - g_yr); text_draw(t, 88, HDR_Y, 54, 800, WHITE_A(255), -1, 0, ALIGN_LEFT);
  { char sub2[160]; if (SH.pend) snprintf(sub2, sizeof sub2, "Buscando no Trakt\xe2\x80\xa6"); else if (SH.on) snprintf(sub2, sizeof sub2, SH.bulk ? "Do seu hist\xc3\xb3rico do Trakt \xc2\xb7 %d marcados de uma vez ficaram de fora" : "Do seu hist\xc3\xb3rico do Trakt", SH.bulk); else snprintf(sub2, sizeof sub2, "Conecte o Trakt (Ajustes) para ver tudo; por enquanto, da sua Biblioteca");
    text_draw(sub2, 92, HDR_Y + 72, 24, 500, WHITE_A(150), 0, 0, ALIGN_LEFT); }
  { const char *yl[3] = { NULL, NULL, "Tudo" }; char y0[8], y1[8]; snprintf(y0, sizeof y0, "%d", tn.tm_year + 1900); snprintf(y1, sizeof y1, "%d", tn.tm_year + 1899); yl[0] = y0; yl[1] = y1; /* etapa-124: the years, Left / Right */
    float w3[3], tot = 0; for (int q = 0; q < 3; q++) { w3[q] = text_width(yl[q], 26, 600, 0) + 60; tot += w3[q]; } float gx = SB_W - 48 - tot - 12, gy = HDR_Y + 8; gfx_rrect(gx, gy, tot + 12, 72, 36, WHITE_A(16));
    float x = gx + 6; for (int q = 0; q < 3; q++) { int sel = q == g_yr; if (sel) gfx_rrect(x, gy + 6, w3[q], 60, 30, acc_a(1)); text_draw(yl[q], x + w3[q] / 2, gy + 19, 26, sel ? 700 : 500, WHITE_A(sel ? 255 : 190), 0, 0, ALIGN_CENTER); x += w3[q]; } }
  const char *ic[4] = { "lib_movie", "lib_series", "lib_prog", "lib_all" }, *lb[4] = { "filmes", "epis\xc3\xb3""dios", "assistidas", "t\xc3\xadtulos" }; char v[4][16];
  if (SH.on) { snprintf(v[0], 16, "%d", SH.films); snprintf(v[1], 16, "%d", SH.eps); snprintf(v[2], 16, "%dh", (SH.mins + 30) / 60); snprintf(v[3], 16, "%d", SH.titles); } else if (g_yr == 0) { snprintf(v[0], 16, "%d", YS.films); snprintf(v[1], 16, "\xe2\x80\x94"); snprintf(v[2], 16, "%dh", YS.hours); snprintf(v[3], 16, "%d", YS.titles); } else for (int q = 0; q < 4; q++) snprintf(v[q], 16, "\xe2\x80\xa6");
  for (int i = 0; i < 4; i++) { float x = 48 + i * 462, y = 240; st_card(x, y, 438, 150); icon_draw(ic[i], x + 32, y + 51, 48, acc_a(1)); text_draw(v[i], x + 102, y + 28, 52, 800, WHITE_A(255), -1, 0, ALIGN_LEFT); text_draw(lb[i], x + 102, y + 92, 24, 500, WHITE_A(150), 0, 0, ALIGN_LEFT); }
  /* hours by month */
  st_card(48, 420, 900, 320); text_draw("Horas por m\xc3\xaas", 80, 448, 30, 800, WHITE_A(255), 0, 0, ALIGN_LEFT);
  { int mx = 1; for (int i = 0; i < 12; i++) if (SH.mon[i] > mx) mx = SH.mon[i]; const char *ml = "JFMAMJJASOND";
    for (int i = 0; i < 12; i++) { float bx = 98 + i * 69.5f, h = SH.mon[i] ? 8 + 150.0f * SH.mon[i] / mx : 6; char c[2] = { ml[i], 0 }; gfx_rrect(bx, 690 - h, 34, h, 10, SH.mon[i] ? acc_a(1) : WHITE_A(34));
      if (SH.mon[i]) { char hh[16]; snprintf(hh, sizeof hh, "%dh", (SH.mon[i] + 30) / 60); text_draw(hh, bx + 17, 690 - h - 30, 18, 600, WHITE_A(180), 0, 0, ALIGN_CENTER); } text_draw(c, bx + 17, 704, 20, 500, WHITE_A(150), 0, 0, ALIGN_CENTER); } }
  /* genres */
  st_card(972, 420, 900, 320); text_draw("Seus g\xc3\xaaneros", 1004, 448, 30, 800, WHITE_A(255), 0, 0, ALIGN_LEFT);
  { int tot = 0; for (int k = 0; k < SH.ngn; k++) tot += SH.gn[k]; int used[24] = { 0 };
    for (int r = 0; r < 5 && tot > 0; r++) { int b = -1; for (int k = 0; k < SH.ngn; k++) if (!used[k] && (b < 0 || SH.gn[k] > SH.gn[b])) b = k; if (b < 0) break; used[b] = 1;
      float y = 510 + r * 47, pct = (float)SH.gn[b] / tot; char pc[16]; snprintf(pc, sizeof pc, "%d%%", (int)(pct * 100 + 0.5f));
      text_draw(GEN_PT(SH.gname[b]), 1004, y, 24, 500, WHITE_A(235), 0, 0, ALIGN_LEFT); gfx_rrect(1172, y + 6, 588, 22, 11, WHITE_A(20)); gfx_rrect(1172, y + 6, fmaxf(22, 588 * fminf(1, pct * 2.4f)), 22, 11, acc_a(1)); text_draw(pc, 1838, y, 22, 600, WHITE_A(180), 0, 0, ALIGN_RIGHT); }
    if (tot <= 0) text_draw("Sem dados ainda", 1004, 520, 24, 500, WHITE_A(140), 0, 0, ALIGN_LEFT); }
  /* favourite day */
  { static const char *dn[7] = { "domingo", "segunda", "ter\xc3\xa7""a", "quarta", "quinta", "sexta", "s\xc3\xa1""bado" }, *dl = "DSTQQSS"; int b = 0, mx = 1; for (int i = 0; i < 7; i++) { if (SH.wd[i] > SH.wd[b]) b = i; if (SH.wd[i] > mx) mx = SH.wd[i]; }
    st_card(48, 764, 560, 290); float tw = text_draw("Dia favorito: ", 80, 792, 30, 800, WHITE_A(255), 0, 0, ALIGN_LEFT); text_draw(SH.wd[b] ? dn[b] : "\xe2\x80\x94", 80 + tw, 792, 30, 800, acc_a(1), 0, 0, ALIGN_LEFT);
    for (int k = 0; k < 7; k++) { int i = (k + 1) % 7; float bx = 94 + k * 71, h = 10 + 110.0f * SH.wd[i] / mx; char c[2] = { dl[i], 0 }; gfx_rrect(bx, 970 - h, 44, h, 10, i == b && SH.wd[b] ? acc_a(1) : acc_a(0.4f)); text_draw(c, bx + 22, 984, 20, 500, WHITE_A(150), 0, 0, ALIGN_CENTER); } }
  /* watched longest, the longest run, the favourite hour */
  st_card(632, 764, 1240, 290); text_draw("Mais assistidos", 664, 792, 30, 800, WHITE_A(255), 0, 0, ALIGN_LEFT);
  { int used[300] = { 0 }; for (int r = 0; r < 5; r++) { int b = -1; for (int i = 0; i < SH.nseen; i++) if (!used[i] && SH.tmin[i] > 0 && (b < 0 || SH.tmin[i] > SH.tmin[b])) b = i; if (b < 0) break; used[b] = 1;
      float x = 664 + r * 172, y = 846; char url[200] = ""; for (int j = 0; j < L.nreal && !url[0]; j++) if (!strcmp(L.all[j].it.id, SH.seen[b]) && L.all[j].poster[0]) snprintf(url, sizeof url, "%s", L.all[j].poster);
      if (!url[0]) snprintf(url, sizeof url, "https://images.metahub.space/poster/small/%s/img", SH.seen[b]);
      GLuint tx = img_get_shaped(url, 150, 176, 18, 0); if (tx) ph_picture(tx, x, y, 150, 176, 18, WHITE_A(255)); else gfx_rrect(x, y, 150, 176, 18, WHITE_A(20));
      gfx_circle(x + 26, y + 26, 18, acc_a(1)); char n[4]; snprintf(n, sizeof n, "%d", r + 1); text_draw(n, x + 26, y + 14, 20, 800, WHITE_A(255), 0, 0, ALIGN_CENTER);
      char hh[16]; snprintf(hh, sizeof hh, "%dh", (SH.tmin[b] + 30) / 60); text_draw(hh, x, y + 184, 20, 600, WHITE_A(190), 0, 0, ALIGN_LEFT); } }
  { int bh = 0; for (int i = 0; i < 24; i++) if (SH.hr[i] > SH.hr[bh]) bh = i; char a[32], b2[32]; snprintf(a, sizeof a, "%d epis\xc3\xb3""dios", SH.binge); snprintf(b2, sizeof b2, "%dh \xe2\x80\x93 %dh", bh, (bh + 2) % 24);
    gfx_rect(1530, 830, 2, 200, WHITE_A(24)); text_draw("Maior maratona", 1556, 844, 22, 500, WHITE_A(150), 0, 0, ALIGN_LEFT); text_draw(SH.binge ? a : "\xe2\x80\x94", 1556, 876, 30, 800, WHITE_A(255), 0, 0, ALIGN_LEFT);
    text_draw("Hor\xc3\xa1rio favorito", 1556, 940, 22, 500, WHITE_A(150), 0, 0, ALIGN_LEFT); text_draw(SH.hr[bh] ? b2 : "\xe2\x80\x94", 1556, 972, 30, 800, WHITE_A(255), 0, 0, ALIGN_LEFT); }
}
static void hdr_draw(void) { /* etapa-122: the page's header: its name, the tabs, the order */
  int z0 = L.zone == 0 && !topNav.active;
  gfx_rrect(62, HDR_Y + 10, 8, 58, 4, acc_a(1)); text_draw(T("Library"), 88, HDR_Y, 54, 800, WHITE_A(255), -1, 0, ALIGN_LEFT);
  float tw[4], tot = 0; for (int i = 0; i < 4; i++) { tw[i] = text_width(T(TY_LB[i]), 28, 600, 0) + 64; tot += tw[i]; }
  float sx = SB_W - 48 - 72, gx = sx - 24 - tot - 12, gy = HDR_Y + 8; gfx_rrect(gx, gy, tot + 12, 72, 36, WHITE_A(16));
  float x = gx + 6; for (int i = 0; i < 4; i++) { int sel = i == g_type, f = z0 && g_hi == i; if (sel) gfx_rrect(x, gy + 6, tw[i], 60, 30, acc_a(1)); if (f) gfx_ring(x - 2, gy + 4, tw[i] + 4, 64, 32, 3, WHITE_A(255));
    text_draw(T(TY_LB[i]), x + tw[i] / 2, gy + 36 - 17, 28, sel || f ? 700 : 500, WHITE_A(sel || f ? 255 : 190), 0, 0, ALIGN_CENTER); x += tw[i]; }
  int fs = z0 && g_hi == 4; gfx_circle(sx + 36, gy + 36, 36, fs ? WHITE_A(255) : WHITE_A(16)); icon_draw("lib_sort", sx + 36 - 17, gy + 36 - 17, 34, fs ? RGB(0x15, 0x13, 0x1c) : WHITE_A(220));
  if (fs) text_draw(T(S_LB[sort_key()]), sx + 72, gy + 96, 22, 600, WHITE_A(200), 0, 0, ALIGN_RIGHT);
}
static void ys_draw(void) { /* etapa-122: the year's strip: icons, the numbers, the last weeks as bars */
  float x = 48, w = SB_W - 96, y = YS_Y, cy = y + YS_H / 2; int f = L.zone == 3 && !topNav.active; /* etapa-123: focused, OK opens the statistics */
  gfx_rrect(x, y, w, YS_H, 30, f ? WHITE_A(40) : WHITE_A(14)); gfx_ring(x, y, w, YS_H, 30, f ? 4 : 1.5f, f ? acc_a(1) : WHITE_A(22));
  char t[64]; time_t now = time(NULL); struct tm tn; localtime_r(&now, &tn); snprintf(t, sizeof t, "%s %d", T("Your year in numbers"), tn.tm_year + 1900);
  icon_draw("lib_cal", x + 40, cy - 20, 40, acc_a(1)); text_draw(t, x + 100, cy - 19, 32, 800, WHITE_A(255), -0.3f, 0, ALIGN_LEFT);
  const char *ic[3] = { "lib_movie", "lib_series", "lib_prog" }, *lb[3] = { T("films"), T("titles"), T("watched (hours)") }; char v[3][16];
  snprintf(v[0], 16, "%d", YS.films); snprintf(v[1], 16, "%d", YS.titles); snprintf(v[2], 16, "%dh", YS.hours);
  float seg = (w - 640 - 260) / 3.0f; for (int i = 0; i < 3; i++) { float bx = x + 560 + i * seg; gfx_rect(bx - 40, y + 18, 2, YS_H - 36, WHITE_A(26));
    icon_draw(ic[i], bx, cy - 20, 40, acc_a(1)); text_draw(v[i], bx + 62, cy - 32, 36, 800, WHITE_A(255), -0.5f, 0, ALIGN_LEFT); text_draw(lb[i], bx + 62, cy + 8, 22, 500, WHITE_A(150), 0, 0, ALIGN_LEFT); }
  int mx = 1; for (int i = 40; i < 52; i++) if (YS.wk[i] > mx) mx = YS.wk[i];
  for (int i = 0; i < 12; i++) { int k = YS.wk[40 + i]; float h = 8 + 40.0f * k / mx, bx = x + w - 40 - (12 - i) * 18; gfx_rrect(bx, cy + 24 - h, 10, h, 5, k ? acc_a(0.5f + 0.5f * k / mx) : WHITE_A(30)); }
}
static void hero_focus(int i, int b) { (void)b; topNav.active = 0; if (L.zone != 2 || HB != i) { L.zone = 2; HB = i; paint(); } }
static void rows_draw(float melt) {
  (void)melt; float scroll = RW.y.v; int foc0 = L.zone == 1;
  hdr_draw(); ys_draw(); /* etapa-122: the header, then your year */
  gfx_clip_push(0, RTOP - 14, SB_W, SB_H - RTOP + 14);
  float gx = L.zone == 1 ? nudge_x(&L.nudge) : 0, gyn = L.zone == 1 ? nudge_y(&L.nudge) : 0;
  for (int r = 0; r < RW.nr; r++) { float y = RTOP + (r - scroll) * RROWH; if (y > SB_H || y + RROWH < RTOP - 40) continue;
    int isR = r == RW.cur; float ra = r < scroll - 0.02f ? clampf(1 - (scroll - r) * 1.6f, 0, 1) : 1; if (ra <= 0.01f) continue; gfx_opacity_push(ra);
    { int fl = RW.filt[r]; float tx = 62; if (fl >= 0) { icon_draw(F_IC[fl], 62, y - 2, 38, acc_a(isR && foc0 ? 1 : 0.8f)); tx = 116; } /* etapa-122: the shelf's icon, a count pill, See all at the right */
      float tw = text_draw(RW.title[r], tx, y - 4, 34, 800, WHITE_A(isR && foc0 ? 255 : 215), -0.3f, 0, ALIGN_LEFT); char c[32]; snprintf(c, sizeof c, "%d %s", RW.tot[r], T("titles"));
      float cw = text_width(c, 22, 600, 0) + 28; gfx_rrect(tx + tw + 16, y, cw, 36, 18, acc_a(0.28f)); text_draw(c, tx + tw + 16 + 14, y + 6, 22, 600, WHITE_A(235), 0, 0, ALIGN_LEFT);
      if (fl >= 0 && RW.tot[r] > RW.len[r]) text_draw(T("See all \xe2\x86\x92"), SB_W - 62, y + 2, 26, 700, acc_a(1), 0, 0, ALIGN_RIGHT); }
    float cy = y + 50, off = RW.off[r].v; int c0 = (int)(off / RSTEP) - 1; if (c0 < 0) c0 = 0;
    int near = r >= RW.cur - 1 && r <= RW.cur + 2;
    for (int pass = 0; pass < 2; pass++) for (int c = c0; c < RW.len[r] && c < c0 + 11; c++) { float x = 62 + c * RSTEP - off; if (x > SB_W) break; if (x + RCW < 0) continue;
      int f = foc0 && isR && c == RW.col[r]; if (pass != f) continue; const LibIt *o = at(RW.start[r] + c); if (!o) continue;
      if (f) { float sc = 1.08f; gfx_offset_push(gx, gyn); gfx_scale_push(sc, sc, x + RCW / 2, cy + RCH / 2); gfx_ring(x - 7, cy - 7, RCW + 14, RCH + 14, 28, 4, acc_a(0.9f)); rcard(o, x, cy, 1, 1, 1);
        if (RW.filt[r] == 4) { float pw = RCW - 24; gfx_rrect(x + 12, cy + RCH - 58, pw, 44, 22, acc_a(1)); text_draw(T("Continue"), x + 12 + pw / 2, cy + RCH - 58 + 10, 22, 700, WHITE_A(255), 0, 0, ALIGN_CENTER); } /* etapa-122 */
        gfx_scale_pop(); gfx_offset_pop(); }
      else rcard(o, x, cy, near, 0, 0);
      if (pass == 0 || f) hit_add(x, cy, RCW, RCH, card_focus, NULL, RW.start[r] + c, 0); }
    if (RW.filt[r] >= 0 && RW.tot[r] > RW.len[r]) { float x = 62 + RW.len[r] * RSTEP - off; if (x < SB_W) { int f = foc0 && isR && RW.col[r] >= RW.len[r]; /* etapa-121: See all */
      if (f) { gfx_offset_push(gx, gyn); gfx_scale_push(1.08f, 1.08f, x + RCW / 2, cy + RCH / 2); }
      gfx_rrect(x, cy, RCW, RCH, 22, f ? WHITE_A(46) : WHITE_A(18)); gfx_ring(x, cy, RCW, RCH, 22, f ? 5 : 2, f ? WHITE_A(255) : WHITE_A(30));
      icon_draw("lib_all", x + RCW / 2 - 24, cy + RCH / 2 - 70, 48, WHITE_A(255)); text_draw(T("See all"), x + RCW / 2, cy + RCH / 2 - 4, 27, 700, WHITE_A(255), 0, 0, ALIGN_CENTER);
      char tt[32]; snprintf(tt, sizeof tt, "%d %s", RW.tot[r], T("titles")); text_draw(tt, x + RCW / 2, cy + RCH / 2 + 36, 22, 500, WHITE_A(140), 0, 0, ALIGN_CENTER);
      if (f) { gfx_scale_pop(); gfx_offset_pop(); } } }
    gfx_opacity_pop(); }
  gfx_clip_pop();
}
static int tipOn, tipI; static float tipX;
static void draw(void) {
  if (g_stats) { stats_draw(); return; } /* etapa-123 */
  tipOn = 0;
  int rtl = app_rtl(); int al = rtl ? ALIGN_RIGHT : ALIGN_LEFT; float hx = rtl ? SB_W - 48 : 48;
  /* a background trailer playing: the page melts back as Home's does (its shade gone, the rail and the posters to .19, the
     head to .6, the focused poster kept clear at .85) */
  float melt = btr_melt();
  /* the shade that keeps the grid readable over the backdrop */
  if (melt > 0) gfx_opacity_push(1 - melt);
  if (g_rowsOn || g_seeAll) { /* etapa-84: a cinema page: the art on the right, black creeping in from the left and from below */
    gfx_rect(0, 0, SB_W, SB_H, col_alpha(PAGE, 1)); } /* etapa-117: the theme's page, plain: no banner over a backdrop */
  else { gfx_rrect_v(0, 0, SB_W, 380, 0, RGBA(12, 11, 17, 0), RGBA(12, 11, 17, 89)); gfx_rrect_v(0, 380, SB_W, 220, 0, RGBA(12, 11, 17, 89), RGBA(12, 11, 17, 235)); gfx_rect(0, 600, SB_W, SB_H - 600, RGBA(12, 11, 17, 235)); }
  if (melt > 0) { gfx_opacity_pop(); gfx_opacity_push(1 - 0.4f * melt); }
  /* the head: the new title over the one it replaces, crossfading; facts that came late over the earlier ones */
  if (g_seeAll) { char c[32]; snprintf(c, sizeof c, "%d %s", L.counts[g_seeF], T("titles")); float tw = text_draw(T(F_LB[g_seeF]), hx, 112, 46, 800, WHITE_A(255), -0.5f, 0, al); text_draw(c, rtl ? hx - tw - 20 : hx + tw + 20, 126, 28, 500, WHITE_A(140), 0, 0, al); } /* etapa-121 */
  if (!g_rowsOn && !g_seeAll) { float k = L.headIn.on ? ease_apply(EASE_CSS_EASE, timer_x(&L.headIn)) : 1;
    if (L.prev.on && k < 1) head_draw(&L.prev, NULL, 1 - k, 0);
    if (L.cur.on) head_draw(&L.cur, L.factsIn.on ? &L.fprev : NULL, k, L.factsIn.on ? ease_apply(EASE_CSS_EASE, timer_x(&L.factsIn)) : 1); }
  if (melt > 0) { gfx_opacity_pop(); gfx_opacity_push(1 - 0.81f * melt); }
  /* the rail: pills under the buttons */
  if (g_rowsOn || g_seeAll) goto norail; /* etapa-121: no filters: the shelves are the filters */
  float railA = 1;
  float nx = L.zone == 0 ? nudge_x(&L.nudge) : 0, ny = L.zone == 0 ? nudge_y(&L.nudge) : 0;
  #define RX(px, w) (rtl ? SB_W - RAIL_X - (px) - (w) : RAIL_X + (px))
  { const Pill *ps[2] = { &L.pc, &L.ps }; for (int k = 0; k < 2; k++) { const Pill *p = ps[k]; if (p->a.v > 0.001f) { gfx_opacity_push(p->a.v); gfx_rrect(RX(p->x.v, p->w.v), RAIL_Y, p->w.v, 76, 38, WHITE_A(41)); gfx_opacity_pop(); } } }
  if (L.pf.a.v > 0.001f) { float pk = L.press.on ? (timer_x(&L.press) < 0.36f ? 1 - 0.04f * timer_x(&L.press) / 0.36f : 0.96f + 0.04f * (timer_x(&L.press) - 0.36f) / 0.64f) : 1; /* OK: the highlight gives under the press */
    float px = RX(L.pf.x.v, L.pf.w.v) + nx; gfx_opacity_push(L.pf.a.v); gfx_scale_push(pk, pk, px, RAIL_Y + 38); gfx_rrect(px, RAIL_Y + ny, L.pf.w.v, 76, 38, g_rowsOn ? lred(1) : WHITE_A(255)); gfx_scale_pop(); gfx_opacity_pop(); }
  for (int i = 0; i < NB; i++) { int f = L.zone == 0 && i == L.ri, open = is_open(i); float w = L.bw[i].v > 1 ? L.bw[i].v : btn_w(i), x = RX(L.bx[i].v, w), bxn = f ? nx : 0, byn = f ? ny : 0;
    if (railA > 0.5f) hit_add(x, RAIL_Y, w, 76, rail_focus, NULL, i, 0);
    if (!open && L.la[i].v < 0.999f) gfx_circle(rtl ? x + w - 38 : x + 38, RAIL_Y + 38, 38, WHITE_A((int)(41 * (1 - L.la[i].v)))); /* a closed button: its own quiet disc */
    uint32_t fg = f && !g_rowsOn ? RGB(0x15, 0x13, 0x1c) : WHITE_A(255);
    if (f && (i == B_CAL || i == B_WALL || i == B_DIARY)) { tipOn = 1; tipX = x + 38 + bxn; tipI = i; } /* (its name: a tag under it, drawn over the cards at the end) */
    icon_draw(i < NF ? F_IC[i] : i == B_CAL ? "lib_retro" : i == B_WALL ? "lib_wall" : i == B_DIARY ? "av_star" : "lib_sort", (rtl ? x + w - 21 - 34 : x + 21) + bxn, RAIL_Y + 21 + byn, 34, fg);
    float ok = L.lw[i] > 1 ? (w - 76) / L.lw[i] : 0; ok = ok < 0 ? 0 : ok > 1 ? 1 : ok; /* the name shows as far as the pill has opened: never ahead of it */
    float la = L.la[i].v < ok * ok ? L.la[i].v : ok * ok; if (la > 0.001f) { gfx_opacity_push(la); gfx_clip_push(x, RAIL_Y, w - 18, 76); /* the name shows as the pill widens */ float tx = (rtl ? x + w - 66 : x + 66) + bxn, ty = RAIL_Y + 38 - text_line_height(26) / 2.0f + byn;
      float tw = text_draw(L.lbl[i], tx, ty, 26, 600, fg, 0, 0, al);
      if (i < NF) text_draw(L.cnt[i], rtl ? tx - tw - 12 : tx + tw + 12, ty, 26, 600, col_alpha(fg, 0.6f), 0, 0, al);
      else if (i == B_CAL || i == B_WALL || i == B_DIARY) { }
      else { /* the sort's orders as dots, the current one lit; a press moves the light to the next */
        float d0 = rtl ? tx - tw - 16 - 5 : tx + tw + 16 + 5, cy = RAIL_Y + 38 + byn, dir = rtl ? -1 : 1; tween_to(&L.sortDot, (float)sort_key(), GLIDE_DUR, GLIDE_EASE);
        /* the current order a short pill, the others dots; the pill flows from one into the next as it changes */
        float xx = d0 - 3.5f * dir; for (int d = 0; d < 4; d++) { float k = 1 - fabsf(d - L.sortDot.v); k = k < 0 ? 0 : k; float w = 7 + 15 * k;
          gfx_rrect(rtl ? xx - w : xx, cy - 3.5f, w, 7, 3.5f, col_mix(col_alpha(fg, 0.32f), fg, k)); xx += dir * (w + 6); } }
      gfx_clip_pop(); gfx_opacity_pop(); } }
  #undef RX
  (void)railA;
  norail:
  /* the grid: the focused row on top, the rows around it */
  if (melt > 0) gfx_opacity_pop();
  if (g_rowsOn && !rows_mode()) { hdr_draw(); ys_draw(); text_draw(T("Nothing in this tab yet"), SB_W / 2, 600, 32, 600, WHITE_A(190), 0, 0, ALIGN_CENTER); goto tips; } /* etapa-122: a tab with nothing */
  if (rows_mode()) { if (melt > 0) gfx_opacity_push(1 - 0.81f * melt); rows_draw(melt); if (melt > 0) gfx_opacity_pop(); goto tips; } /* etapa-84: the Library's rows */
  gfx_clip_push(34, GRID_TOP, SB_W - 34, SB_H - GRID_TOP);
  if (!L.n) { float y = GRID_TOP + 14 + 30; int any = L.nall > 0;
    text_draw(any ? T("Nothing here yet") : T("Your library is empty."), hx, y, 30, 600, WHITE_A(217), 0, SB_W - 96, al);
    text_draw(any ? T("Try another filter") : T("Hold OK on any title (or use + Library) to add it here."), hx, y + text_line_height(30) + 10, 25, 400, WHITE_A(191), 0, SB_W - 96, al); }

  float gy = L.gridY.v; int r0 = (int)(-gy / LROWH + 0.5f), fr = L.idx / COLS, rows = (L.n + COLS - 1) / COLS;
  float gx = L.zone == 1 ? nudge_x(&L.nudge) : 0, gyn = L.zone == 1 ? nudge_y(&L.nudge) : 0, y0;
  float rk = L.remAt > 0 ? (float)((app_now() - L.remAt) / 0.4) : 1; int rem = rk < 1; if (rem) rk = 1 - powf(1 - rk, 3); else L.remAt = 0;
  if (rem) { int j = L.remIdx; float sx = col_x(j % COLS), sy = ROW0_Y + (j / COLS) * LROWH + gy, s = 0.86f + 0.14f * (1 - rk); /* the one taken out, fading and shrinking where it was */
    gfx_opacity_push(1 - rk); gfx_scale_push(s, s, sx + LW / 2, sy + LH / 2); draw_card(&L.remIt, sx, sy, 0); gfx_scale_pop(); gfx_opacity_pop(); }
  for (int pass = 0; pass < 2; pass++) /* the focused poster last, over its neighbours as it grows */
  for (int r = r0 - 1; r <= r0 + 2; r++) { if (r < 0 || r >= rows) continue; float y = ROW0_Y + r * LROWH + gy; if (y > SB_H || y + LH < GRID_TOP) continue;
    int near = r >= fr - 1 && r <= fr + 3;
    for (int c = 0; c < COLS; c++) { int i = r * COLS + c; if (i >= L.n) break; const LibIt *o = at(i); float x = col_x(c);
      if (rem && i >= L.remIdx) { int j = i + 1; float ox = col_x(j % COLS), oy = ROW0_Y + (j / COLS) * LROWH + gy; x = ox + (x - ox) * rk; y0 = oy + (y - oy) * rk; } else y0 = y; /* (one taken out before it: from its old place to its new one) */
      int isF = L.zone == 1 && i == L.idx; if (isF != pass) continue;
      hit_add(x, y0, LW, LH, card_focus, NULL, i, 0);
      float ia = 1, iy = 0; if (L.gridIn.on) { float t = L.gridIn.t - (c < 4 ? c * 0.03f : 0.12f); float k = clampf(t / 0.3f, 0, 1); k = 1 - powf(1 - k, 5); ia = k; iy = 26 * (1 - k); }
      ia *= 1 - (isF ? 0.15f : 0.81f) * melt; /* (melting with a trailer: the focused one stays clear) */
      if (ia < 1) gfx_opacity_push(ia);
      int coll = !strcmp(o->it.type, "collection"); float hold = isF && !coll ? app_hold_progress() : 0; unsigned long long lk = lift_key(&L, i); /* (a collection: no hold's trace, it has no menu) */
      gfx_offset_push(isF ? gx + app_card_shake_dx() : 0, (isF ? gyn : 0) + iy); lift_begin(lk, isF, hold, x, y0, LW, LH, CARD_R);
      draw_card(o, x, y0, isF || near); if (hold > 0) hold_trace_draw(x, y0, LW, LH, CARD_R, ease_apply(EASE_IN_OUT, hold));
      { static int mk = -1; if (isF && btr_playing() && melt > 0.9f) mk = i; if (melt > 0.01f && i == mk) board_playing_mark(x, y0, LH, melt); } /* its trailer playing: the mark, as on Home (it stays on that poster and goes with it) */
      lift_end(lk, x, y0, LW, LH, CARD_R); gfx_offset_pop();
      if (ia < 1) gfx_opacity_pop(); } }
  gfx_clip_pop();
  tips:
  if (tipOn) { float tw2 = text_width(L.lbl[tipI], 24, 700, 0) + 36; gfx_shadow(tipX - tw2 / 2, RAIL_Y + 94, tw2, 46, 23, 24, BLACK_A(120)); gfx_rrect(tipX - tw2 / 2, RAIL_Y + 90, tw2, 46, 23, WHITE_A(245)); text_draw(L.lbl[tipI], tipX, RAIL_Y + 113 - text_line_height(24) / 2, 24, 700, RGB(0x15, 0x13, 0x1c), 0, 0, ALIGN_CENTER); } /* etapa-83: over the cards, never under them */
}
static int origin(float *x, float *y) {
  if (rows_mode()) { if (L.zone != 1 || topNav.active) return 0; int r = RW.cur; *x = 62 + RW.col[r] * RSTEP - RW.off[r].v + RCW / 2; *y = RTOP + (r - RW.y.v) * RROWH + 52 + RCH / 2; return 1; }
  if (L.zone != 1 || !L.n || topNav.active) return 0; int c = L.idx % COLS, r = L.idx / COLS;
  *x = col_x(c) + LW / 2; *y = ROW0_Y + r * LROWH + L.gridY.v + LH / 2; return 1;
}
/* OK on a card: a collection opens its page, a title as anywhere */
static void lib_open(const Item *it) {
  if (rows_mode() && L.zone == 2 && strcmp(it->type, "collection")) { /* etapa-84: the banner's buttons */
    if (HB == 1) { int had = lib_has(it->id); lib_toggle(it); app_refresh_boards(); toast(had ? T("Removed from My list") : T("Added to My list"), 2500, NULL); return; }
    if (HB == 2) { DetailParams p; memset(&p, 0, sizeof p); p.it = *it; app_go(SCR_DETAIL, &p, 0); return; } }
  if (!strcmp(it->type, "collection")) { DetailParams p; memset(&p, 0, sizeof p); p.it = *it; app_go(SCR_SIM, &p, 0); return; } app_open_item(it); }
Screen libScreen = { enter, NULL, key, tick, draw, focused, lib_open, NULL, origin };
