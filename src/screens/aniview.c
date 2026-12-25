#include "screens/aniview.h"
#include "core/anix.h"
#include "core/keys.h"
#include "core/hit.h"
#include "core/tmdb.h"
#include "core/json.h"
#include "core/anim.h"
#include "ui/gfx.h"
#include "ui/icon.h"
#include "ui/img.h"
#include "ui/text.h"
#include "ui/widgets.h"
#include "ui/shared.h"
#include "ui/sound.h"
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <math.h>

static const char *PILL[3] = { "In\xc3\xad""cio dos animes", "Calend\xc3\xa1rio", "Temporadas" };
static struct { int page, pills, pi; int col, idx[7], calSet; Tween coff[7]; int zone, si, gi, g; Tween goff; Nudge nudge; Item foc; } A = { 0 }; /* zone: the seasons' page: 0 season, 1 genre, 2 the grid */
int aniview_page(void) { return A.page; }
int aniview_pills(void) { return A.pills; }
void aniview_to_pills(void) { A.pills = 1; A.pi = A.page; }
static int lit(void) { return !topNav.active; }
static const char *name_of(const Item *it) { const TmdbLoc *L = tmdb_wanted(it->id) ? tmdb_loc(it->type, it->id, 1) : NULL; return L && L->name && *L->name ? L->name : it->name; }
static float pill_w(const char *t) { return text_width(t, 26, 650, 0) + 56; }
static float pill(float x, float y, const char *t, int cur, int f) { float w = pill_w(t), h = 60;
  if (f) { gfx_rrect(x, y, w, h, h / 2, ACC | 0xff000000u); gfx_ring(x - 4, y - 4, w + 8, h + 8, h / 2 + 4, 3.5f, WHITE_A(240)); } else { gfx_rrect(x, y, w, h, h / 2, cur ? col_alpha(ACC | 0xff000000u, 0.42f) : RGBA(20, 18, 28, 190)); gfx_ring(x, y, w, h, h / 2, 1.5f, cur ? col_alpha(ACC2 | 0xff000000u, 0.8f) : WHITE_A(40)); }
  text_draw(t, x + w / 2, y + h / 2 - text_line_height(26) / 2.0f, 26, 650, f ? ACC_FG : WHITE_A(cur ? 255 : 210), 0, 0, ALIGN_CENTER); return w; }

/* ---- the days and the seasons ---- */
static int day_list(int d, const AniAir **out, int max) { const AniAir *w; int n = anix_week(&w), k = 0; double m = anix_monday(); for (int i = 0; i < n && k < max; i++) { time_t at = (time_t)w[i].at; struct tm t; localtime_r(&at, &t); int wd = (t.tm_wday + 6) % 7; if (w[i].at >= m && wd == d) out[k++] = &w[i]; } return k; }
static int today(void) { time_t t = time(NULL); struct tm m; localtime_r(&t, &m); return (m.tm_wday + 6) % 7; }
static void season_at(int i, int *y, int *q) { time_t t = time(NULL); struct tm m; localtime_r(&t, &m); int a = (m.tm_year + 1900) * 4 + m.tm_mon / 3 + 1 - i; *y = a / 4; *q = a % 4; } /* 0 the next one, 1 the one on air, then back */
#define NSEA 6
static void season_name(int i, char *o, size_t n) { static const char *S[4] = { "Inverno", "Primavera", "Ver\xc3\xa3o", "Outono" }; int y, q; season_at(i, &y, &q); snprintf(o, n, "%s %d", S[q], y); }
static int grid_items(const ItemList **l) { int y, q; season_at(A.si, &y, &q); return anix_season(y, q, A.gi, l); }
#define GCOL 7
#define GW 232.0f
#define GH 348.0f
#define GSX ((SB_W - 96 - GW) / (GCOL - 1))
#define GSY 436.0f
static void grid_slide(int snap) { float y = (A.g / GCOL) * GSY; if (snap) tween_set(&A.goff, y); else tween_to(&A.goff, y, 0.22f, EASE_ROW); }
static void cal_start(void) { const AniAir *l[64]; A.col = today(); for (int d = 0; d < 7; d++) { A.idx[d] = 0; tween_set(&A.coff[d], 0); } int n = day_list(A.col, l, 64); for (int i = 0; i < n; i++) if (l[i]->at > (double)time(NULL)) { A.idx[A.col] = i; break; } A.calSet = n > 0 || anix_week(&(const AniAir *){ 0 }) >= 0; }

const Item *aniview_focused(void) {
  if (A.pills || topNav.active) return NULL;
  if (A.page == 1) { const AniAir *l[64]; int n = day_list(A.col, l, 64); if (A.idx[A.col] >= n) return NULL; A.foc = l[A.idx[A.col]]->it; return &A.foc; }
  if (A.page == 2 && A.zone == 2) { const ItemList *l; int n = grid_items(&l); if (n <= 0 || A.g >= n) return NULL; A.foc = l->items[A.g]; return &A.foc; }
  return NULL;
}
static void set_page(int p) { A.page = p; if (p == 1) { A.calSet = 0; cal_start(); } if (p == 2) { A.zone = 0; if (!A.gi && !A.g) A.si = 1; A.g = 0; grid_slide(1); } }
static void open_foc(void) { const Item *it = aniview_focused(); if (it) { Item c = *it; app_open_item(&c); } }
static int key_in(int k) {
  if (A.pills) {
    if (k == K_LEFT || k == K_RIGHT) { int n = A.pi + (k == K_RIGHT ? 1 : -1); if (n < 0 || n > 2) nudge_start(&A.nudge, k); else A.pi = n; return 1; }
    if (k == K_UP) { topnav_focus(); return 1; }
    if (k == K_OK) { if (A.pi != A.page) set_page(A.pi); if (!A.page) A.pills = 0; return 1; }
    if (k == K_DOWN) { A.pills = 0; if (A.page == 2) A.zone = 0; return 1; }
    if (k == K_BACK) { if (A.page) { set_page(0); A.pi = 0; return 1; } A.pills = 0; return 1; }
    return 1; }
  if (k == K_BACK) { aniview_to_pills(); return 1; }
  if (A.page == 1) { const AniAir *l[64]; int n = day_list(A.col, l, 64);
    if (k == K_LEFT || k == K_RIGHT) { int c = A.col + (k == K_RIGHT ? 1 : -1); if (c < 0 || c > 6) { nudge_start(&A.nudge, k); return 1; } int row = A.idx[A.col] - (int)(A.coff[A.col].to / 270.0f + 0.5f); A.col = c; n = day_list(c, l, 64); int i = (int)(A.coff[c].to / 270.0f + 0.5f) + row; A.idx[c] = i >= n ? (n ? n - 1 : 0) : i < 0 ? 0 : i; }
    else if (k == K_UP) { if (A.idx[A.col] > 0) A.idx[A.col]--; else aniview_to_pills(); }
    else if (k == K_DOWN) { if (A.idx[A.col] + 1 < n) A.idx[A.col]++; else nudge_start(&A.nudge, k); }
    else if (k == K_OK) open_foc();
    return 1; }
  const ItemList *l; int n = grid_items(&l); if (n < 0) n = 0;
  if (A.zone == 0) { if (k == K_LEFT || k == K_RIGHT) { int s = A.si + (k == K_RIGHT ? 1 : -1); if (s < 0 || s >= NSEA) nudge_start(&A.nudge, k); else { A.si = s; A.g = 0; grid_slide(1); } } else if (k == K_UP) aniview_to_pills(); else if (k == K_DOWN || k == K_OK) A.zone = 1; }
  else if (A.zone == 1) { if (k == K_LEFT || k == K_RIGHT) { int g = A.gi + (k == K_RIGHT ? 1 : -1); if (g < 0 || g >= ANIX_GENRES) nudge_start(&A.nudge, k); else { A.gi = g; A.g = 0; grid_slide(1); } } else if (k == K_UP) A.zone = 0; else if (k == K_DOWN || k == K_OK) { if (n) A.zone = 2; else nudge_start(&A.nudge, K_DOWN); } }
  else { if (A.g >= n) A.g = n ? n - 1 : 0;
    if (k == K_LEFT) { if (A.g % GCOL) A.g--; else nudge_start(&A.nudge, k); } else if (k == K_RIGHT) { if (A.g % GCOL < GCOL - 1 && A.g + 1 < n) A.g++; else nudge_start(&A.nudge, k); }
    else if (k == K_UP) { if (A.g >= GCOL) A.g -= GCOL; else A.zone = 1; } else if (k == K_DOWN) { if (A.g / GCOL < (n - 1) / GCOL) { A.g += GCOL; if (A.g >= n) A.g = n - 1; } else nudge_start(&A.nudge, k); }
    else if (k == K_OK) open_foc(); grid_slide(0); }
  return 1;
}
int aniview_key(int k) { int s = A.pills * 100000 + A.pi * 10000 + A.page * 1000 + A.zone * 100, c = A.col * 100 + A.idx[A.col], g = A.si * 10000 + A.gi * 500 + A.g; int r = key_in(k); if (s != A.pills * 100000 + A.pi * 10000 + A.page * 1000 + A.zone * 100 || c != A.col * 100 + A.idx[A.col] || g != A.si * 10000 + A.gi * 500 + A.g) sound_focus(); return r; }
void aniview_tick(float dt) { nudge_tick(&A.nudge, dt); tween_tick(&A.goff, dt); if (A.page == 1 && !A.calSet) cal_start(); for (int d = 0; d < 7; d++) tween_tick(&A.coff[d], dt); }

/* ---- the pointer ---- */
static void p_pill(int i, int b) { (void)b; topNav.active = 0; A.pills = 1; A.pi = i; }
static void p_pillact(int i, int b) { p_pill(i, b); key_in(K_OK); }
static void p_cal(int c, int i) { topNav.active = 0; A.pills = 0; A.col = c; A.idx[c] = i; }
static void p_sea(int i, int b) { (void)b; topNav.active = 0; A.pills = 0; A.zone = 0; if (A.si != i) { A.si = i; A.g = 0; grid_slide(1); } }
static void p_gen(int i, int b) { (void)b; topNav.active = 0; A.pills = 0; A.zone = 1; if (A.gi != i) { A.gi = i; A.g = 0; grid_slide(1); } }
static void p_grid(int i, int b) { (void)b; topNav.active = 0; A.pills = 0; A.zone = 2; A.g = i; }

static void pills_draw(float y) { float x = 48; for (int i = 0; i < 3; i++) { int f = A.pills && lit() && A.pi == i; float nx = f ? nudge_x(&A.nudge) : 0; hit_add(x, y, pill_w(PILL[i]), 60, p_pill, p_pillact, i, 0); x += pill(x + nx, y, PILL[i], A.page == i, f) + 14; } }
static void picture(const char *u, const char *fallback, float x, float y, float w, float h, float r) { const char *s = u && *u ? u : fallback; GLuint t = s && *s ? img_get_shaped(s, (int)w, (int)h, r, 1) : 0; if (!t && s && *s && img_shaped_failed(s, (int)w, (int)h, r, 1)) ph_surface(x, y, w, h, r); else ph_picture(t, x, y, w, h, r, WHITE_A(255)); }
static void cal_draw(void) {
  static const char *D[7] = { "Segunda", "Ter\xc3\xa7""a", "Quarta", "Quinta", "Sexta", "S\xc3\xa1""bado", "Domingo" }; const AniAir *w; int st = anix_week(&w); double now = (double)time(NULL), mon = anix_monday(); int td = today(); float gap = 14, cw = (SB_W - 96 - 6 * gap) / 7, top = 190, bot = SB_H - 24;
  if (st <= 0) { text_draw(st < 0 ? "Buscando os epis\xc3\xb3""dios da semana\xe2\x80\xa6" : "O calend\xc3\xa1rio n\xc3\xa3o respondeu agora. Tentando de novo em instantes.", SB_W / 2, SB_H / 2 - 20, 32, 600, WHITE_A(200), 0, 0, ALIGN_CENTER); return; }
  for (int d = 0; d < 7; d++) { float x = 48 + d * (cw + gap); const AniAir *l[64]; int n = day_list(d, l, 64), foc = lit() && !A.pills && A.col == d; time_t dt = (time_t)(mon + d * 86400.0 + 43200); struct tm t; localtime_r(&dt, &t);
    gfx_rrect(x, top, cw, bot - top, 18, d == td ? col_alpha(ACC | 0xff000000u, 0.18f) : WHITE_A(11)); if (d == td) gfx_ring(x, top, cw, bot - top, 18, 2, col_alpha(ACC | 0xff000000u, 0.9f));
    text_draw(d == td ? "Hoje" : D[d], x + 16, top + 12, 26, 750, WHITE_A(250), 0, 0, ALIGN_LEFT); char ds[40]; snprintf(ds, sizeof ds, "%02d/%02d \xc2\xb7 %d", t.tm_mday, t.tm_mon + 1, n); text_draw(ds, x + 16, top + 46, 21, 550, WHITE_A(150), 0, 0, ALIGN_LEFT);
    if (A.idx[d] >= n) A.idx[d] = n ? n - 1 : 0; float step = 270, ct = top + 88, vis = bot - ct - 6; int fit = (int)((vis + 14) / step); float want = A.coff[d].to; if (A.idx[d] * step < want) want = A.idx[d] * step; if ((A.idx[d] - fit + 1) * step > want) want = (A.idx[d] - fit + 1) * step; if (want < 0) want = 0; tween_to(&A.coff[d], want, 0.2f, EASE_ROW);
    gfx_clip_push(x, ct - 6, cw, vis + 6);
    for (int i = 0; i < n; i++) { float y = ct + i * step - A.coff[d].v, h = step - 14, ix = x + 10, iw = cw - 20; if (y > bot || y + h < ct) continue; const AniAir *a = l[i]; int fol = anix_follow(a->it.id), f = foc && A.idx[d] == i, old = a->at <= now; hit_add(ix, y, iw, h, p_cal, NULL, d, i);
      if (old && !fol && !f) gfx_opacity_push(0.5f);
      gfx_rrect(ix, y, iw, h, 12, RGB(28, 25, 39)); picture(a->it.background, a->it.poster, ix, y, iw, 112, 12);
      time_t at = (time_t)a->at; struct tm m; localtime_r(&at, &m); char hm[16], ln[80]; app_fmt_hm(m.tm_hour, m.tm_min, hm, sizeof hm); text_draw(hm, ix + 12, y + 118, 25, 800, ACC2 | 0xff000000u, 0, 0, ALIGN_LEFT);
      int tl = text_draw_wrapped(name_of(&a->it), ix + 12, y + 150, iw - 22, 2, 21, 650, WHITE_A(245), 0, ALIGN_LEFT, 26); (void)tl;
      int left = (int)((a->at - now) / 60) + 1; if (old) snprintf(ln, sizeof ln, "Ep %d \xc2\xb7 j\xc3\xa1 saiu", a->ep); else if (d == td && left >= 60) snprintf(ln, sizeof ln, "Ep %d \xc2\xb7 falta %dh%02d", a->ep, left / 60, left % 60); else if (d == td) snprintf(ln, sizeof ln, "Ep %d \xc2\xb7 falta %d min", a->ep, left); else snprintf(ln, sizeof ln, "Ep %d", a->ep);
      text_draw(ln, ix + 12, y + h - 36, 19, 500, WHITE_A(170), 0, iw - 20, ALIGN_LEFT);
      if (fol) gfx_ring(ix + 1.5f, y + 1.5f, iw - 3, h - 3, 11, 3, ACC2 | 0xff000000u); if (f) { gfx_ring(ix + 1, y + 1, iw - 2, h - 2, 12, 5, WHITE_A(255)); }
      if (old && !fol && !f) gfx_opacity_pop(); }
    gfx_clip_pop(); }
}
static void sea_draw(void) {
  float x = 48; for (int i = 0; i < NSEA; i++) { char nm[40]; season_name(i, nm, sizeof nm); int f = lit() && !A.pills && A.zone == 0 && A.si == i; hit_add(x, 190, pill_w(nm), 60, p_sea, NULL, i, 0); x += pill(x + (f ? nudge_x(&A.nudge) : 0), 190, nm, A.si == i, f) + 14; }
  { float tw = 0, fx = 0, fw = 0; for (int i = 0; i < ANIX_GENRES; i++) { float w = pill_w(anix_genre_name(i)); if (i == A.gi) { fx = tw; fw = w; } tw += w + 12; } float off = fx + fw / 2 - (SB_W - 96) / 2; if (off > tw - 12 - (SB_W - 96)) off = tw - 12 - (SB_W - 96); if (off < 0) off = 0; static float so; so += (off - so) * fminf(1, app_dt() * 10); x = 48 - so;
    for (int i = 0; i < ANIX_GENRES; i++) { int f = lit() && !A.pills && A.zone == 1 && A.gi == i; hit_add(x, 266, pill_w(anix_genre_name(i)), 60, p_gen, NULL, i, 0); x += pill(x + (f ? nudge_x(&A.nudge) : 0), 266, anix_genre_name(i), A.gi == i, f) + 12; } }
  const ItemList *l; int n = grid_items(&l); float top = 352;
  if (n <= 0) { if (n == -1) for (int i = 0; i < GCOL; i++) ph_box(48 + i * GSX, top + 14, GW, GH, 14); else text_draw(n == -2 ? "O AniList n\xc3\xa3o respondeu agora. Tentando de novo em instantes." : "Nenhum anime desse g\xc3\xaanero nessa temporada.", SB_W / 2, 640, 30, 600, WHITE_A(190), 0, 0, ALIGN_CENTER); return; }
  if (A.g >= n) A.g = n - 1; gfx_clip_push(0, top - 8, SB_W, SB_H - top + 8);
  for (int pass = 0; pass < 2; pass++) for (int i = 0; i < n; i++) { int f = lit() && !A.pills && A.zone == 2 && A.g == i; if (f != pass) continue; float cx = 48 + (i % GCOL) * GSX, cy = top + 14 + (i / GCOL) * GSY - A.goff.v; if (cy > SB_H || cy + GSY < top) continue; const Item *it = &l->items[i]; hit_add(cx, cy, GW, GH, p_grid, NULL, i, 0);
    unsigned long long lk = lift_key(l, i); if (f) cx += nudge_x(&A.nudge); lift_begin(lk, f, f ? app_hold_progress() : 0, cx, cy, GW, GH, 14); picture(it->poster, "", cx, cy, GW, GH, 14); lift_end(lk, cx, cy, GW, GH, 14); if (f && app_hold_progress() > 0) hold_trace_draw(cx, cy, GW, GH, 14, app_hold_progress());
    text_draw(name_of(it), cx, cy + GH + 14 + (f ? 10 : 0), 22, 650, WHITE_A(f ? 255 : 215), 0, GW, ALIGN_LEFT); }
  gfx_clip_pop();
}
void aniview_draw(float a) {
  if (a < 0.01f) return; if (a < 1) gfx_opacity_push(a);
  if (!A.page) pills_draw(410); else { gfx_rect(0, 0, SB_W, SB_H, RGBA(12, 11, 17, 238)); pills_draw(114); if (A.page == 1) cal_draw(); else sea_draw(); }
  if (a < 1) gfx_opacity_pop();
}

/* ---- the order to watch, over the title page ---- */
static struct { int open, f; char im[16], name[256]; Tween off, in; Nudge nudge; } O; static Screen orderScreen;
void aniview_order_open(const char *im, const char *name) { memset(&O, 0, sizeof O); O.open = 1; snprintf(O.im, sizeof O.im, "%.15s", im); snprintf(O.name, sizeof O.name, "%s", name); tween_set(&O.in, 0); tween_to(&O.in, 1, 0.25f, EASE_OUT); app_overlay = &orderScreen; }
static void o_close(void) { O.open = 0; if (app_overlay == &orderScreen) app_overlay = NULL; }
static int o_seen(const AniOrd *a) { if (!a->im[0]) return 0; const cJSON *l = lib_get(a->im); if (!l) return 0; if (a->film) return lib_movie_watched(l); const cJSON *m = sb_meta_cached("series", a->im), *vs = js_arr(m, "videos"), *v; if (!vs) return 0; static int fl[WATCH_MAX]; memset(fl, 0, sizeof fl); lib_ep_watched_map(l, vs, fl); int k = 0, n = 0, s = 0; cJSON_ArrayForEach(v, vs) { int se = (int)js_num(v, "season", 0); if (k < WATCH_MAX && se >= 1 && (!a->season || se == a->season)) { n++; s += fl[k] != 0; } k++; } return n && s >= n; }
#define OW 236.0f
#define OH 354.0f
#define OS 268.0f
static int o_key(int k) { const AniOrd *l; int n = anix_order(O.im, &l); if (n < 0) n = 0; if (k == K_BACK) { o_close(); return 1; }
  if (k == K_LEFT || k == K_RIGHT) { int f = O.f + (k == K_RIGHT ? 1 : -1); if (f < 0 || f >= n) nudge_start(&O.nudge, k); else { O.f = f; sound_focus(); float w = (f - 4) * OS; tween_to(&O.off, w > 0 ? w : 0, 0.2f, EASE_ROW); } return 1; }
  if (k == K_OK && O.f < n) { const AniOrd *a = &l[O.f]; if (!a->im[0]) { toast("Esse ainda n\xc3\xa3o tem p\xc3\xa1gina no Lumen", 2400, NULL); return 1; } DetailParams p; memset(&p, 0, sizeof p); snprintf(p.it.id, sizeof p.it.id, "%s", a->im); snprintf(p.it.type, sizeof p.it.type, "%s", a->film ? "movie" : "series"); snprintf(p.it.name, sizeof p.it.name, "%s", a->name); snprintf(p.it.poster, sizeof p.it.poster, "%s", a->cover);
    if (!a->film && a->season > 0) snprintf(p.it.videoId, sizeof p.it.videoId, "%s:%d:1", a->im, a->season); o_close(); app_go(SCR_DETAIL, &p, 0); }
  return 1; }
static void o_tick(float dt) { nudge_tick(&O.nudge, dt); tween_tick(&O.off, dt); tween_tick(&O.in, dt); }
static void o_draw(void) { if (!O.open) return; const AniOrd *l; int n = anix_order(O.im, &l); gfx_opacity_push(O.in.v); hit_shield(0, 0, SB_W, SB_H); gfx_rect(0, 0, SB_W, SB_H, RGBA(10, 9, 14, 236));
  text_draw("Ordem para assistir", 64, 150, 60, 800, WHITE_A(255), -1.2f, 0, ALIGN_LEFT); text_draw(O.name, 64, 228, 30, 600, WHITE_A(190), 0, 1500, ALIGN_LEFT); text_draw("Por ordem de lan\xc3\xa7""amento. OK abre, Voltar fecha.", 64, 272, 24, 500, WHITE_A(140), 0, 0, ALIGN_LEFT);
  if (n <= 0) text_draw(n < 0 ? "Montando a ordem\xe2\x80\xa6" : "N\xc3\xa3o achei a ordem desse anime agora.", SB_W / 2, 600, 32, 600, WHITE_A(200), 0, 0, ALIGN_CENTER);
  static int seenF[32]; static double seenAt; if (n > 0 && app_now() - seenAt > 1.5) { seenAt = app_now(); for (int i = 0; i < n && i < 32; i++) seenF[i] = o_seen(&l[i]); } /* (not for every frame) */
  for (int pass = 0; pass < 2; pass++) for (int i = 0; i < n; i++) { int f = O.f == i; if (f != pass) continue; float x = 64 + i * OS - O.off.v + (f ? nudge_x(&O.nudge) : 0), y = 350; if (x > SB_W || x + OW < 0) continue; const AniOrd *a = &l[i]; unsigned long long lk = lift_key(&O, i);
    if (!a->im[0]) gfx_opacity_push(0.5f); lift_begin(lk, f, 0, x, y, OW, OH, 14); picture(a->cover, "", x, y, OW, OH, 14); int sn = i < 32 && seenF[i]; gfx_circle(x + 36, y + 36, 24, sn ? RGB(0x36, 0xc2, 0x75) : WHITE_A(245)); if (sn) icon_draw("check", x + 22, y + 22, 28, RGB(4, 21, 11)); else { char b[8]; snprintf(b, sizeof b, "%d", i + 1); text_draw(b, x + 36, y + 36 - text_line_height(25) / 2.0f, 25, 800, RGB(20, 17, 29), 0, 0, ALIGN_CENTER); } lift_end(lk, x, y, OW, OH, 14); if (!a->im[0]) gfx_opacity_pop();
    int tl = text_draw_wrapped(a->name, x, y + OH + 24, OW, 3, 25, 650, WHITE_A(f ? 255 : 220), 0, ALIGN_LEFT, 31); text_draw(sn ? "Visto" : a->info, x, y + OH + 30 + tl * 31, 21, 500, WHITE_A(160), 0, OW, ALIGN_LEFT); }
  gfx_opacity_pop(); }
static Screen orderScreen = { NULL, NULL, o_key, o_tick, o_draw, NULL, NULL, NULL, NULL, NULL };
