#include "screens/retro.h"
#include "core/app.h"
#include "core/keys.h"
#include "core/i18n.h"
#include "core/json.h"
#include "core/stremio.h"
#include "core/store.h"
#include "ui/gfx.h"
#include "ui/text.h"
#include "ui/img.h"
#include "ui/orbs.h"
#include "ui/sound.h"
#include "ui/widgets.h"
#include "ui/season.h"
#include "screens/splash.h"
#include "screens/diary.h"
#include "core/traktsync.h"
#include "core/anix.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "core/myrows.h"
#include "core/i18n.h"
#include <math.h>
#include <time.h>
#include <stdint.h>

#define NS 11 /* etapa-129: your anime */ /* (etapa-107: the decade, the top five, the persona) */
#define SLIDE_S 7.0
typedef struct { char name[160], poster[512], bg[512], id[64]; double h; } Top;
static struct { int open, closing, idx, year, movies, series, eps, mRated, mPlays, mDiary; double hours, month[12]; Top tm, ts; char genre[64], actor[96]; int gn, an;
  Top top5[5]; int ntop; double dec[10]; int decade; char persona[96], personaWhy[160]; int added;
  int aN, aEps, aSkip; double aH; Top aTop; char aGen[64];
  double at, slideAt; Tween a, k; Orbs orbs; } R;
static const char *MON[12] = { "January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December" };

typedef struct { char s[96]; int n; } Cnt;
static void cnt_add(Cnt *c, int *nc, int cap, const char *s, int w) { if (!s || !*s) return; for (int i = 0; i < *nc; i++) if (!strcmp(c[i].s, s)) { c[i].n += w; return; } if (*nc < cap) { snprintf(c[*nc].s, sizeof c[*nc].s, "%s", s); c[(*nc)++].n = w; } }
static void compute(void) {
  time_t t = time(NULL); struct tm tm; localtime_r(&t, &tm); R.year = tm.tm_year + 1900 - (tm.tm_mon == 0 ? 1 : 0);
  R.movies = R.series = R.eps = 0; R.mRated = R.mPlays = R.mDiary = 0; R.hours = 0; memset(R.month, 0, sizeof R.month); memset(&R.tm, 0, sizeof R.tm); memset(&R.ts, 0, sizeof R.ts); R.genre[0] = R.actor[0] = 0; R.ntop = 0; memset(R.top5, 0, sizeof R.top5); memset(R.dec, 0, sizeof R.dec); R.decade = 0; R.persona[0] = R.personaWhy[0] = 0;
  char yp[8]; snprintf(yp, sizeof yp, "%d-", R.year);
  static Cnt gen[64], act[256], agen[32]; int ng = 0, na = 0, nag = 0; R.aN = R.aEps = 0; R.aH = 0; memset(&R.aTop, 0, sizeof R.aTop); R.aGen[0] = 0; { char sk[24]; snprintf(sk, sizeof sk, "aniSkip%d", R.year); R.aSkip = atoi(store_get(sk, "0")); }
  const cJSON *it; cJSON_ArrayForEach(it, lib_all()) {
    const char *ty = js_str(it, "type", ""); if (strcmp(ty, "movie") && strcmp(ty, "series")) continue;
    const cJSON *st = js_obj(it, "state"); const char *lw = js_str(st, "lastWatched", ""); if (strncmp(lw, yp, 5)) continue;
    double ms = js_num(st, "overallTimeWatched", 0); if (ms <= 0) ms = js_num(st, "timeWatched", 0); double h = ms / 3.6e6; if (h <= 0.05) continue;
    int mo = atoi(lw + 5) - 1; if (mo >= 0 && mo < 12) R.month[mo] += h; R.hours += h;
    int sr = !strcmp(ty, "series"); if (sr) R.series++; else R.movies++;
    Top *tp = sr ? &R.ts : &R.tm; if (h > tp->h) { tp->h = h; snprintf(tp->name, sizeof tp->name, "%s", js_str(it, "name", "")); snprintf(tp->poster, sizeof tp->poster, "%s", js_str(it, "poster", "")); snprintf(tp->id, sizeof tp->id, "%s", js_str(it, "_id", ""));
      Item x; memset(&x, 0, sizeof x); snprintf(x.id, sizeof x.id, "%s", tp->id); snprintf(x.type, sizeof x.type, "%s", ty); snprintf(x.background, sizeof x.background, "%s", js_str(it, "background", "")); snprintf(x.poster, sizeof x.poster, "%s", tp->poster); sb_bg_mid(&x, tp->bg, sizeof tp->bg); }
    const cJSON *m = sb_meta_cached(ty, js_str(it, "_id", "")); int w = (int)(h + 1); const cJSON *g;
    if (m && anix_is(ty, js_str(it, "_id", ""))) { R.aN++; R.aH += h; if (h > R.aTop.h) { R.aTop.h = h; snprintf(R.aTop.name, sizeof R.aTop.name, "%s", js_str(it, "name", "")); snprintf(R.aTop.poster, sizeof R.aTop.poster, "%s", js_str(it, "poster", "")); }
      cJSON_ArrayForEach(g, js_arr(m, "genres")) if (cJSON_IsString(g) && strcasecmp(g->valuestring, "Animation") && strcasecmp(g->valuestring, "Anime")) cnt_add(agen, &nag, 32, g->valuestring, w);
      const cJSON *vs = js_arr(m, "videos"); int nv = vs ? cJSON_GetArraySize(vs) : 0; if (nv > 0 && nv <= WATCH_MAX) { int *fl = calloc((size_t)nv, sizeof *fl); if (fl) { lib_ep_watched_map(it, vs, fl); for (int q = 0; q < nv; q++) R.aEps += fl[q] != 0; free(fl); } } }
    { /* etapa-107: the five most watched, and the decades they come from */
      int at = R.ntop < 5 ? R.ntop : -1; if (at < 0) { int lo = 0; for (int q = 1; q < 5; q++) if (R.top5[q].h < R.top5[lo].h) lo = q; if (R.top5[lo].h < h) at = lo; } else R.ntop++;
      if (at >= 0) { Top *tp5 = &R.top5[at]; memset(tp5, 0, sizeof *tp5); tp5->h = h; snprintf(tp5->name, sizeof tp5->name, "%s", js_str(it, "name", "")); snprintf(tp5->poster, sizeof tp5->poster, "%s", js_str(it, "poster", "")); snprintf(tp5->id, sizeof tp5->id, "%s", js_str(it, "_id", "")); }
      const char *ri = m ? js_str(m, "releaseInfo", js_str(m, "year", "")) : js_str(it, "year", ""); int yr = atoi(ri); if (yr >= 1930 && yr < 2030) { int di = (yr - 1930) / 10; if (di >= 0 && di < 10) R.dec[di] += h; } }
    cJSON_ArrayForEach(g, js_arr(m, "genres")) if (cJSON_IsString(g)) cnt_add(gen, &ng, 64, g->valuestring, w);
    { const cJSON *l; cJSON_ArrayForEach(l, js_arr(m, "links")) { const char *c = js_str(l, "category", ""); if (!strcmp(c, "Genres")) cnt_add(gen, &ng, 64, js_str(l, "name", ""), w); else if (!strcmp(c, "Cast")) cnt_add(act, &na, 256, js_str(l, "name", ""), 1); } }
    cJSON_ArrayForEach(g, js_arr(m, "cast")) if (cJSON_IsString(g)) cnt_add(act, &na, 256, g->valuestring, 1);
  }
  { const cJSON *lg = store_node("watchLog"); for (int i = 0; i < 12; i++) { char mk[12]; snprintf(mk, sizeof mk, "%d-%02d", R.year, i + 1); double sec = js_num(lg, mk, 0); if (sec > 600) R.month[i] = sec / 3600.0; } } /* etapa-74: the months as they were watched (from now on) */
  int bg = -1, ba = -1; for (int i = 0; i < ng; i++) if (bg < 0 || gen[i].n > gen[bg].n) bg = i; for (int i = 0; i < na; i++) if (ba < 0 || act[i].n > act[ba].n) ba = i;
  { int ag = -1; for (int i = 0; i < nag; i++) if (ag < 0 || agen[i].n > agen[ag].n) ag = i; if (ag >= 0) snprintf(R.aGen, sizeof R.aGen, "%s", agen[ag].s); }
  if (bg >= 0) snprintf(R.genre, sizeof R.genre, "%s", gen[bg].s); if (ba >= 0 && act[ba].n >= 2) { snprintf(R.actor, sizeof R.actor, "%s", act[ba].s); R.an = act[ba].n; }
  { const TsyncYear *y = tsync_year(); if (y && y->ok && y->year == R.year) { /* etapa-80: Trakt's history knows the whole year, every day: it leads */
      R.hours = y->hours; R.movies = y->movies; R.series = y->series; for (int i = 0; i < 12; i++) if (y->month[i] > R.month[i]) R.month[i] = y->month[i];
      if (y->showName[0]) { snprintf(R.ts.name, sizeof R.ts.name, "%s", y->showName); snprintf(R.ts.id, sizeof R.ts.id, "%s", y->showId); R.ts.h = y->showH; snprintf(R.ts.poster, sizeof R.ts.poster, "https://images.metahub.space/poster/medium/%s/img", y->showId); snprintf(R.ts.bg, sizeof R.ts.bg, "https://images.metahub.space/background/medium/%s/img", y->showId); }
      R.mRated = y->movieRated; R.mPlays = y->moviePlays;
      if (y->movieName[0]) { snprintf(R.tm.name, sizeof R.tm.name, "%s", y->movieName); snprintf(R.tm.id, sizeof R.tm.id, "%s", y->movieId); R.tm.h = y->movieH; snprintf(R.tm.poster, sizeof R.tm.poster, "https://images.metahub.space/poster/medium/%s/img", y->movieId); snprintf(R.tm.bg, sizeof R.tm.bg, "https://images.metahub.space/background/medium/%s/img", y->movieId); }
      if (y->genre[0]) snprintf(R.genre, sizeof R.genre, "%s", y->genre); } }
  if (!R.mRated) { const cJSON *e, *best = NULL; char yp[8]; snprintf(yp, sizeof yp, "%d-", R.year); /* (no Trakt rating: the diary's best of the year) */
    cJSON_ArrayForEach(e, store_node("diary")) if (!strncmp(js_str(e, "day", ""), yp, 5) && !strcmp(js_str(e, "type", "movie"), "movie") && (!best || js_num(e, "stars", 0) > js_num(best, "stars", 0))) best = e;
    if (best && js_num(best, "stars", 0) >= 4) { snprintf(R.tm.name, sizeof R.tm.name, "%s", js_str(best, "name", "")); snprintf(R.tm.id, sizeof R.tm.id, "%s", js_str(best, "id", "")); snprintf(R.tm.poster, sizeof R.tm.poster, "%s", js_str(best, "poster", ""));
      snprintf(R.tm.bg, sizeof R.tm.bg, "https://images.metahub.space/background/medium/%s/img", R.tm.id); R.mDiary = (int)js_num(best, "stars", 0); } }
  { for (int i = 0; i < R.ntop; i++) for (int j = i + 1; j < R.ntop; j++) if (R.top5[j].h > R.top5[i].h) { Top x = R.top5[i]; R.top5[i] = R.top5[j]; R.top5[j] = x; }
    int bd = -1; for (int i = 0; i < 10; i++) if (R.dec[i] > 0 && (bd < 0 || R.dec[i] > R.dec[bd])) bd = i; R.decade = bd >= 0 ? 1930 + bd * 10 : 0;
    /* a persona from what was watched the most (a playful name, never a judgement) */
    static const struct { const char *g, *pt, *en, *whyPt, *whyEn; } PS[] = {
      { "Action", "O Ca\xc3\xa7" "ador de Adrenalina", "The Adrenaline Hunter", "Explos\xc3\xb5" "es e persegui\xc3\xa7\xc3\xb5" "es foram o seu ano", "Chases and explosions made your year" },
      { "Comedy", "O Rei da Risada", "The Laugh Collector", "Voc\xc3\xaa escolheu rir", "You chose to laugh" },
      { "Drama", "O Cora\xc3\xa7\xc3\xa3o Mole", "The Soft Heart", "Hist\xc3\xb3rias que mexem com a gente", "Stories that hit home" },
      { "Horror", "O Destemido da Madrugada", "The Midnight Daredevil", "Sustos n\xc3\xa3o te assustam", "Scares don't scare you" },
      { "Science Fiction", "O Viajante do Futuro", "The Time Traveller", "Sempre um p\xc3\xa9 no amanh\xc3\xa3", "Always a foot in tomorrow" },
      { "Sci-Fi", "O Viajante do Futuro", "The Time Traveller", "Sempre um p\xc3\xa9 no amanh\xc3\xa3", "Always a foot in tomorrow" },
      { "Crime", "O Detetive do Sof\xc3\xa1", "The Couch Detective", "Nenhum mist\xc3\xa9rio fica sem solu\xc3\xa7\xc3\xa3o", "No mystery left unsolved" },
      { "Thriller", "O Ca\xc3\xa7" "ador de Suspense", "The Edge-of-Seat Fan", "Sempre na pontinha do sof\xc3\xa1", "Always on the edge of the couch" },
      { "Animation", "O Eterno Crian\xc3\xa7" "a", "The Forever Kid", "Desenho bom n\xc3\xa3o tem idade", "Good cartoons have no age" },
      { "Romance", "O Rom\xc3\xa2ntico Incur\xc3\xa1vel", "The Hopeless Romantic", "Final feliz \xc3\xa9 com voc\xc3\xaa", "Happy endings are your thing" },
      { "Documentary", "O Curioso de Plant\xc3\xa3o", "The Curious Mind", "Sempre aprendendo algo novo", "Always learning something" },
      { "Fantasy", "O Explorador de Mundos", "The World Explorer", "Drag\xc3\xb5" "es e magia no roteiro", "Dragons and magic all year" } };
    int pt = !strncmp(i18n_lang(), "pt", 2); R.persona[0] = 0;
    for (size_t i = 0; i < sizeof PS / sizeof *PS; i++) if (R.genre[0] && !strcasecmp(R.genre, PS[i].g)) { snprintf(R.persona, sizeof R.persona, "%s", pt ? PS[i].pt : PS[i].en); snprintf(R.personaWhy, sizeof R.personaWhy, "%s", pt ? PS[i].whyPt : PS[i].whyEn); break; }
    if (!R.persona[0] && R.hours > 0) { snprintf(R.persona, sizeof R.persona, "%s", R.series > R.movies ? (pt ? "O Maratonista de S\xc3\xa9ries" : "The Series Marathoner") : (pt ? "O Cin\xc3\xa9" "filo de Carteirinha" : "The True Cinephile")); snprintf(R.personaWhy, sizeof R.personaWhy, "%s", pt ? "Do seu jeito, o ano inteiro" : "Your way, all year long"); } }
  fprintf(stderr, "[retro] %d: %.0f h, %d films, %d series\n", R.year, R.hours, R.movies, R.series);
}
/* etapa-74: genres and faces need each title's page: the ones not seen yet are asked, the slides follow as they come */
static int pend; static unsigned mgen;
static void on_meta(cJSON *m, void *ud) { (void)m; if ((unsigned)(uintptr_t)ud != mgen) return; if (--pend <= 0 && R.open) compute(); }
static void ask_metas(void) {
  typedef struct { const char *ty, *id; double h; } T_; static T_ t[400]; int n = 0; const cJSON *it; char yp[8]; snprintf(yp, sizeof yp, "%d-", R.year);
  cJSON_ArrayForEach(it, lib_all()) { const char *ty = js_str(it, "type", ""); if (strcmp(ty, "movie") && strcmp(ty, "series")) continue; const cJSON *st = js_obj(it, "state");
    if (strncmp(js_str(st, "lastWatched", ""), yp, 5) || n >= 400) continue; double ms = js_num(st, "overallTimeWatched", 0); if (ms <= 0) continue; t[n].ty = ty; t[n].id = js_str(it, "_id", ""); t[n].h = ms; n++; }
  for (int i = 0; i < n; i++) for (int j = i + 1; j < n; j++) if (t[j].h > t[i].h) { T_ x = t[i]; t[i] = t[j]; t[j] = x; }
  mgen++; pend = 0; for (int i = 0; i < n && i < 30; i++) if (!sb_meta_cached(t[i].ty, t[i].id)) { pend++; sb_meta(t[i].ty, t[i].id, on_meta, (void *)(uintptr_t)mgen); }
}
static Screen scr;
static void close_(void) { if (!R.open) return; R.closing = 1; tween_to(&R.a, 0, 0.4f, EASE_IN_OUT); if (app_overlay == &scr) app_overlay = NULL; }
static void go(int d) { int n = R.idx + d; if (n == 8 && !R.aN) n += d; /* (no anime this year: not a slide) */ if (n < 0) n = 0; if (n >= NS) { close_(); return; } R.idx = n; R.slideAt = app_now(); tween_set(&R.k, 0); tween_to(&R.k, 1, 0.7f, EASE_OUT); sound_play(SND_TAB); }
/* etapa-107: the year as two rows of your own on Home: more of your genre, the best of your decade (removable in Organize Home) */
static int genre_id(const char *g, int tv) { static const struct { const char *n; int m, t; } G[] = { { "Action", 28, 10759 }, { "Adventure", 12, 10759 }, { "Animation", 16, 16 }, { "Comedy", 35, 35 }, { "Crime", 80, 80 }, { "Documentary", 99, 99 }, { "Drama", 18, 18 }, { "Family", 10751, 10751 }, { "Fantasy", 14, 10765 }, { "Horror", 27, 9648 }, { "Mystery", 9648, 9648 }, { "Romance", 10749, 18 }, { "Science Fiction", 878, 10765 }, { "Sci-Fi", 878, 10765 }, { "Thriller", 53, 80 }, { "War", 10752, 10768 }, { "Western", 37, 37 } };
  for (size_t i = 0; i < sizeof G / sizeof *G; i++) if (!strcasecmp(g, G[i].n)) return tv ? G[i].t : G[i].m; return 0; }
static void add_rows(void) { int pt = !strncmp(i18n_lang(), "pt", 2), n = 0; char q[400], nm[120], enc[240];
  #define ENC(src) do { size_t o_ = 0; for (const char *c_ = (src); *c_ && o_ + 4 < sizeof enc; c_++) { unsigned char u_ = (unsigned char)*c_; if ((u_ >= 'a' && u_ <= 'z') || (u_ >= 'A' && u_ <= 'Z') || (u_ >= '0' && u_ <= '9')) enc[o_++] = (char)u_; else { snprintf(enc + o_, 4, "%%%02X", u_); o_ += 3; } } enc[o_] = 0; } while (0)
  int gid = R.genre[0] ? genre_id(R.genre, 0) : 0;
  if (gid) { snprintf(nm, sizeof nm, pt ? "Mais %s pra voc\xc3\xaa" : "More %s for you", T(R.genre)); ENC(nm); snprintf(q, sizeof q, "n=%s&t=movie&g=%d&r=7&s=popularity.desc", enc, gid); n += myrows_add_query(q); }
  if (R.decade) { snprintf(nm, sizeof nm, pt ? "O melhor dos anos %d" : "The best of the %ds", R.decade); ENC(nm); snprintf(q, sizeof q, "n=%s&t=movie&a=%d&b=%d&s=vote_average.desc", enc, R.decade, R.decade + 9); n += myrows_add_query(q); }
  #undef ENC
  R.added = 1; toast(n ? (pt ? "Pronto: as fileiras do seu ano est\xc3\xa3o no In\xc3\xad" "cio" : "Done: your year's rows are on Home") : (pt ? "N\xc3\xa3o deu (m\xc3\xa1ximo de 8 fileiras suas)" : "Couldn't (8 rows of your own at most)"), 3000, NULL); }
static int key(int k) { if (!R.open || R.closing) return 0; if (k == K_BACK) { close_(); return 1; }
  if (k == K_OK && R.idx == NS - 1 && !R.added && (R.genre[0] || R.decade)) { sound_play(SND_TOGGLE); add_rows(); return 1; } if (k == K_RIGHT || k == K_OK || k == K_DOWN) go(1); else if (k == K_LEFT || k == K_UP) go(-1); return 1; }
static void tick(float dt) { { static double seen; double at = js_num(store_node("traktYear"), "at", 0); if (at != seen) { seen = at; if (R.open && at) compute(); } } tween_tick(&R.a, dt); tween_tick(&R.k, dt); if (R.closing && R.a.v < 0.01f) { R.open = 0; R.closing = 0; }
  if (R.open && !R.closing && app_now() - R.slideAt > SLIDE_S) go(1); orbs_step(&R.orbs, dt, 0, 1, 1); }
static void big(const char *s, float y, int px, uint32_t c) { text_draw(s, SB_W / 2, y, px, 800, c, -2, SB_W - 200, ALIGN_CENTER); }
static void poster(const char *url, float cx, float y, float h, float k) { if (!url[0]) return; float asp = 0; GLuint t = img_get(url, (int)(h * 2 / 3), (int)h, &asp); if (!t) return; float w = h * 2 / 3, s = 0.9f + 0.1f * k;
  gfx_scale_push(s, s, cx, y + h / 2); gfx_shadow(cx - w / 2, y + 30, w, h, 26, 90, BLACK_A(170)); gfx_image(t, cx - w / 2, y, w, h, 22, WHITE_A(255), 0, 0, 1, 1); gfx_scale_pop(); }
static void draw(void) {
  if (!R.open) return; float a = R.a.v, k = R.k.v; if (a <= 0.001f) return; gfx_opacity_push(a);
  gfx_rect(0, 0, SB_W, SB_H, PAGE); orbs_draw(&R.orbs, 0.9f);
  const Top *bgT = R.idx == 2 ? &R.ts : R.idx == 3 ? &R.tm : NULL;
  if (bgT && bgT->bg[0]) { float asp = 0; GLuint t = img_get(bgT->bg, 960, 540, &asp); if (t) { gfx_opacity_push(0.35f * k); gfx_image(t, 0, 0, SB_W, SB_H, 0, WHITE_A(255), 0, 0, 1, 1); gfx_opacity_pop(); gfx_rect(0, 0, SB_W, SB_H, col_alpha(PAGE | 0xff000000u, 0.55f)); } }
  /* the progress bars on top, as stories */
  { float W = SB_W - 240, g = 10, bw = (W - g * (NS - 1)) / NS, p = (float)((app_now() - R.slideAt) / SLIDE_S); if (p > 1) p = 1;
    for (int i = 0; i < NS; i++) { float x = 120 + i * (bw + g); gfx_rrect(x, 60, bw, 6, 3, WHITE_A(60)); float f = i < R.idx ? 1 : i == R.idx ? p : 0; if (f > 0) gfx_rrect(x, 60, bw * f, 6, 3, WHITE_A(230)); } }
  float up = 40 * (1 - k); gfx_opacity_push(k); gfx_offset_push(0, up);
  char b[200], n[32]; uint32_t acc = ACC2 | 0xff000000u;
  switch (R.idx) {
    case 0: lumen_mark_draw(SB_W / 2, 360, 120, (float)(app_now() - R.slideAt), 0); snprintf(b, sizeof b, "%s %d", T("Your year"), R.year); big(b, 560, 96, WHITE_A(255)); text_draw(T("Your year in the Lumen, in a few slides"), SB_W / 2, 700, 34, 500, WHITE_A(200), 0, 0, ALIGN_CENTER); break;
    case 1: { double sh = R.hours * fmin(1, (app_now() - R.slideAt) / 2.0); snprintf(n, sizeof n, "%.0f", sh); text_draw(T("You watched"), SB_W / 2, 250, 40, 600, WHITE_A(210), 0, 0, ALIGN_CENTER); big(n, 330, 220, acc);
      text_draw(T("hours of films and series"), SB_W / 2, 600, 44, 700, WHITE_A(240), 0, 0, ALIGN_CENTER);
      char m[16], s2[16]; snprintf(m, sizeof m, "%d", R.movies); snprintf(s2, sizeof s2, "%d", R.series); snprintf(b, sizeof b, "%s  \xc2\xb7  %s", T1("{n} films", "n", m), T1("{n} series", "n", s2)); text_draw(b, SB_W / 2, 690, 34, 500, WHITE_A(200), 0, 0, ALIGN_CENTER);
      { int dn; double da; if (diary_stats(R.year, &dn, &da) > 0) { char d1[16], d2[16]; snprintf(d1, sizeof d1, "%d", dn); snprintf(d2, sizeof d2, "%.1f", da); text_draw(T2("{n} films in your diary, {a} stars on average", "n", d1, "a", d2), SB_W / 2, 820, 28, 600, RGB(0xf5, 0xb0, 0x3b), 0, 0, ALIGN_CENTER); } } /* etapa-79 */
      { double days = R.hours / 24; if (days >= 1) { char d[16]; snprintf(d, sizeof d, "%.1f", days); text_draw(T1("That is {n} days in a row in front of the TV", "n", d), SB_W / 2, 760, 28, 500, WHITE_A(160), 0, 0, ALIGN_CENTER); } } break; }
    case 2: case 3: { const Top *tp = R.idx == 2 ? &R.ts : &R.tm; text_draw(T(R.idx == 2 ? "Your series of the year" : R.mRated || R.mDiary || !R.mPlays ? "Your film of the year" : "The film you saw the most"), SB_W / 2, 140, 40, 700, acc, 1, 0, ALIGN_CENTER);
      if (!tp->name[0]) { big(T("None this year"), 460, 64, WHITE_A(220)); break; } poster(tp->poster, SB_W / 2, 220, 560, k); big(tp->name, 810, 56, WHITE_A(255));
      if (R.idx == 3 && R.mRated) { snprintf(n, sizeof n, "%d", R.mRated); text_draw(T1("{n}/10 on Trakt", "n", n), SB_W / 2, 890, 32, 600, RGB(0xf5, 0xb0, 0x3b), 0, 0, ALIGN_CENTER); }
      else if (R.idx == 3 && R.mDiary) { char st[32] = ""; for (int q = 0; q < 5; q++) strcat(st, q < R.mDiary ? "\xe2\x98\x85" : "\xe2\x98\x86"); text_draw(st, SB_W / 2, 890, 36, 600, RGB(0xf5, 0xb0, 0x3b), 2, 0, ALIGN_CENTER); }
      else if (R.idx == 3 && R.mPlays > 1) { snprintf(n, sizeof n, "%d", R.mPlays); text_draw(T1("Seen {n} times", "n", n), SB_W / 2, 890, 32, 500, WHITE_A(200), 0, 0, ALIGN_CENTER); }
      else { snprintf(n, sizeof n, "%.0f", tp->h < 1 ? 1 : tp->h); text_draw(T1("{n} hours together", "n", n), SB_W / 2, 890, 32, 500, WHITE_A(200), 0, 0, ALIGN_CENTER); }
      if (R.idx == 3 && !R.mRated && !R.mDiary) text_draw(T("Give your films stars (Diary or Trakt) to choose your film of the year"), SB_W / 2, 950, 24, 500, WHITE_A(150), 0, 0, ALIGN_CENTER);
      break; }
    case 4: text_draw(T("Your genre"), SB_W / 2, 230, 40, 600, WHITE_A(200), 0, 0, ALIGN_CENTER); if (R.genre[0]) big(T(R.genre), 300, 130, acc); else text_draw(T(pend > 0 ? "Finding out\xe2\x80\xa6" : "Not enough yet"), SB_W / 2, 330, 48, 700, WHITE_A(200), 0, 0, ALIGN_CENTER);
      if (R.actor[0]) { text_draw(T("The face you saw the most"), SB_W / 2, 560, 36, 600, WHITE_A(200), 0, 0, ALIGN_CENTER); big(R.actor, 620, 80, WHITE_A(255)); char c[16]; snprintf(c, sizeof c, "%d", R.an); text_draw(T1("in {n} of your titles", "n", c), SB_W / 2, 730, 30, 500, WHITE_A(170), 0, 0, ALIGN_CENTER); } break;
    case 5: { int bm = 0; double mx = 0; for (int i = 0; i < 12; i++) if (R.month[i] > mx) { mx = R.month[i]; bm = i; }
      text_draw(T("Your marathon month"), SB_W / 2, 150, 40, 600, WHITE_A(200), 0, 0, ALIGN_CENTER); if (mx > 0) big(T(MON[bm]), 220, 110, acc); else text_draw(T("Not enough yet"), SB_W / 2, 250, 48, 700, WHITE_A(200), 0, 0, ALIGN_CENTER);
      float bx = 260, bwid = (SB_W - 520) / 12.f, base = 900, hmax = 420;
      for (int i = 0; i < 12; i++) { float f = mx > 0 ? (float)(R.month[i] / mx) : 0, hh = hmax * f * k; gfx_rrect(bx + i * bwid + 10, base - hh, bwid - 20, hh < 8 ? 8 : hh, 10, i == bm ? acc : WHITE_A(70));
        if (R.month[i] >= 1 && k > 0.9f) { char hv[16]; snprintf(hv, sizeof hv, "%.0fh", R.month[i]); text_draw(hv, bx + i * bwid + bwid / 2, base - hh - 34, 22, 700, WHITE_A(200), 0, 0, ALIGN_CENTER); }
        char ml[8]; snprintf(ml, sizeof ml, "%.3s", T(MON[i])); text_draw(ml, bx + i * bwid + bwid / 2, base + 16, 22, 600, WHITE_A(170), 0, 0, ALIGN_CENTER); } break; }
    case 6: { text_draw(!strncmp(i18n_lang(), "pt", 2) ? "Sua d\xc3\xa9" "cada" : "Your era", SB_W / 2, 200, 40, 600, WHITE_A(200), 0, 0, ALIGN_CENTER); /* etapa-107 */
      if (R.decade) { snprintf(b, sizeof b, !strncmp(i18n_lang(), "pt", 2) ? "Voc\xc3\xaa viveu nos anos %d" : "You lived in the %ds", R.decade); big(b, 300, 96, acc);
        text_draw(!strncmp(i18n_lang(), "pt", 2) ? "a d\xc3\xa9" "cada dos t\xc3\xadtulos que mais te prenderam" : "the decade of the titles that held you most", SB_W / 2, 460, 32, 500, WHITE_A(190), 0, 0, ALIGN_CENTER); }
      else big(T("Not enough yet"), 360, 64, WHITE_A(200)); break; }
    case 7: { text_draw(!strncmp(i18n_lang(), "pt", 2) ? "Seu top 5" : "Your top five", SB_W / 2, 140, 48, 800, acc, 0, 0, ALIGN_CENTER);
      for (int i = 0; i < R.ntop; i++) { float y = 260 + i * 140, x = SB_W / 2 - 520, ki = k * 5 - i; if (ki < 0) continue; if (ki > 1) ki = 1; gfx_opacity_push(ki);
        gfx_rrect(x, y, 1040, 120, 24, WHITE_A(i ? 20 : 34)); char nn[8]; snprintf(nn, sizeof nn, "%02d", i + 1); text_draw(nn, x + 40, y + 30, 54, 800, i ? WHITE_A(150) : acc, 0, 0, ALIGN_LEFT);
        { float asp = 0; GLuint t = R.top5[i].poster[0] ? img_get(R.top5[i].poster, 70, 105, &asp) : 0; if (t) gfx_image(t, x + 150, y + 8, 70, 104, 10, WHITE_A(255), 0, 0, 1, 1); }
        text_draw(R.top5[i].name, x + 250, y + 22, 34, 700, WHITE_A(240), 0, 700, ALIGN_LEFT); snprintf(b, sizeof b, !strncmp(i18n_lang(), "pt", 2) ? "%.0f horas" : "%.0f hours", R.top5[i].h < 1 ? 1 : R.top5[i].h); text_draw(b, x + 250, y + 70, 24, 500, WHITE_A(160), 0, 0, ALIGN_LEFT); gfx_opacity_pop(); }
      if (!R.ntop) big(T("Not enough yet"), 420, 64, WHITE_A(200)); break; }
    case 8: { text_draw("Seus animes do ano", SB_W / 2, 130, 44, 800, acc, 0, 0, ALIGN_CENTER); poster(R.aTop.poster, SB_W / 2 - 440, 260, 560, k); /* etapa-129 */
      float x = SB_W / 2 - 150, y = 290; snprintf(b, sizeof b, "%d %s", R.aN, R.aN == 1 ? "anime" : "animes"); text_draw(b, x, y, 84, 800, WHITE_A(255), -1.5f, 900, ALIGN_LEFT); y += 116;
      if (R.aEps) snprintf(b, sizeof b, "%d epis\xc3\xb3""dios vistos deles \xc2\xb7 %.0f horas", R.aEps, R.aH < 1 ? 1 : R.aH); else snprintf(b, sizeof b, "%.0f horas", R.aH < 1 ? 1 : R.aH); text_draw(b, x, y, 34, 600, WHITE_A(215), 0, 900, ALIGN_LEFT); y += 84;
      text_draw("O que mais te prendeu", x, y, 26, 600, WHITE_A(150), 0, 0, ALIGN_LEFT); y += 38; text_draw(R.aTop.name, x, y, 46, 750, WHITE_A(255), 0, 900, ALIGN_LEFT); y += 92;
      if (R.aGen[0]) { text_draw("G\xc3\xaanero preferido", x, y, 26, 600, WHITE_A(150), 0, 0, ALIGN_LEFT); y += 38; text_draw(T(R.aGen), x, y, 46, 750, acc, 0, 900, ALIGN_LEFT); y += 92; }
      if (R.aSkip) { snprintf(b, sizeof b, R.aSkip == 1 ? "%d filler ou resumo pulado" : "%d fillers e resumos pulados", R.aSkip); text_draw(b, x, y, 32, 600, WHITE_A(215), 0, 900, ALIGN_LEFT); } break; }
    case 9: { text_draw(!strncmp(i18n_lang(), "pt", 2) ? "No Lumen, voc\xc3\xaa \xc3\xa9" : "On the Lumen, you are", SB_W / 2, 240, 40, 600, WHITE_A(200), 0, 0, ALIGN_CENTER);
      if (R.persona[0]) { big(R.persona, 340, 92, acc); text_draw(R.personaWhy, SB_W / 2, 500, 34, 500, WHITE_A(200), 0, 0, ALIGN_CENTER); } else big(T("Not enough yet"), 360, 64, WHITE_A(200)); break; }
    default: lumen_mark_draw(SB_W / 2, 380, 110, 3, 1);
      if (R.genre[0] || R.decade) { const char *t2 = R.added ? (!strncmp(i18n_lang(), "pt", 2) ? "\xe2\x9c\x93 Fileiras do seu ano no In\xc3\xad" "cio" : "\xe2\x9c\x93 Your year's rows are on Home") : (!strncmp(i18n_lang(), "pt", 2) ? "OK: levar o seu ano para o In\xc3\xad" "cio (2 fileiras)" : "OK: take your year to Home (2 rows)");
        text_draw(t2, SB_W / 2, 790, 30, 700, R.added ? WHITE_A(200) : acc, 0, 0, ALIGN_CENTER); } big(T("Thanks for watching with the Lumen"), 600, 64, WHITE_A(255)); snprintf(b, sizeof b, "%s %d", T("See you in"), R.year + 1); text_draw(b, SB_W / 2, 700, 36, 500, acc, 0, 0, ALIGN_CENTER); break;
  }
  gfx_offset_pop(); gfx_opacity_pop();
  key_hint(SB_W / 2 - 160, SB_H - 80, K_OK, T("Next"), WHITE_A(200), 0); key_hint(SB_W / 2 + 40, SB_H - 80, K_BACK, T("Close"), WHITE_A(200), 0);
  gfx_opacity_pop();
}
static Screen scr = { NULL, NULL, key, tick, draw, NULL, NULL, NULL, NULL, NULL };
void retro_open(void) {
  R.added = 0; compute(); ask_metas(); tsync_retro_refresh(R.year); R.open = 1; R.closing = 0; R.idx = 0; R.slideAt = app_now(); tween_set(&R.a, 0); tween_to(&R.a, 1, 0.5f, EASE_OUT); tween_set(&R.k, 0); tween_to(&R.k, 1, 0.8f, EASE_OUT);
  orbs_place(&R.orbs, 0, 1.6f); app_overlay_keep(&scr); app_overlay = &scr; sound_play(SND_TAB);
}
