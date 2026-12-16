#include "screens/pinpad.h"
#include "core/app.h"
#include "core/keys.h"
#include "core/store.h"
#include "core/i18n.h"
#include "ui/gfx.h"
#include "ui/text.h"
#include "ui/sound.h"
#include <stdio.h>
#include <string.h>

static struct { int open, pos; char d[4]; char title[96], sub[160]; PinCb cb; void *ud; Screen *under; } Q;
static Screen pad;
static unsigned hash4(const char *p) { unsigned h = 2166136261u; for (const char *s = "lumen-pin:"; *s; s++) h = (h ^ (unsigned char)*s) * 16777619u; for (; *p; p++) h = (h ^ (unsigned char)*p) * 16777619u; return h; }
int kids_pin_set(void) { return store_get("kidsPin", "")[0] != 0; }
int kids_pin_ok(const char *pin) { char h[16]; snprintf(h, sizeof h, "%08x", hash4(pin)); return !strcmp(store_get("kidsPin", ""), h); }
int pinpad_on(void) { return Q.open; }
static void finish(int ok) { char pin[5]; for (int i = 0; i < 4; i++) pin[i] = (char)('0' + Q.d[i]); pin[4] = 0; Q.open = 0; if (app_overlay == &pad) app_overlay = Q.under; if (Q.cb) Q.cb(ok ? pin : "", Q.ud); }
static int key(int k) {
  if (!Q.open) return 0;
  if (k == K_UP) { Q.d[Q.pos] = (char)((Q.d[Q.pos] + 1) % 10); sound_play(SND_FOCUS); }
  else if (k == K_DOWN) { Q.d[Q.pos] = (char)((Q.d[Q.pos] + 9) % 10); sound_play(SND_FOCUS); }
  else if (k == K_LEFT) { if (Q.pos > 0) Q.pos--; }
  else if (k == K_RIGHT) { if (Q.pos < 3) Q.pos++; }
  else if (k == K_OK) { if (Q.pos < 3) Q.pos++; else { sound_play(SND_TOGGLE); finish(1); } }
  else if (k == K_BACK) { finish(0); }
  return 1; }
static void text(const char *u) { if (!Q.open || !u || u[0] < '0' || u[0] > '9') return; Q.d[Q.pos] = (char)(u[0] - '0'); if (Q.pos < 3) Q.pos++; else finish(1); }
static void draw(void) {
  if (!Q.open) return; float W = 760, H = 420, x = SB_W / 2 - W / 2, y = SB_H / 2 - H / 2;
  gfx_rrect(0, 0, SB_W, SB_H, 0, BLACK_A(170)); gfx_rrect(x, y, W, H, 28, RGB(26, 24, 34));
  text_draw(Q.title, SB_W / 2, y + 44, 40, 700, WHITE_A(240), 0, W - 60, ALIGN_CENTER);
  if (Q.sub[0]) text_draw(Q.sub, SB_W / 2, y + 100, 24, 500, WHITE_A(170), 0, W - 80, ALIGN_CENTER);
  float bw = 110, gap = 26, bx = SB_W / 2 - (4 * bw + 3 * gap) / 2, by = y + 160;
  for (int i = 0; i < 4; i++) { int f = i == Q.pos; float cx = bx + i * (bw + gap); gfx_rrect(cx, by, bw, 130, 20, f ? WHITE_A(255) : WHITE_A(24));
    char t[2] = { (char)('0' + Q.d[i]), 0 }; text_draw(i < Q.pos ? "\xe2\x80\xa2" : t, cx + bw / 2, by + 30, 60, 700, f ? RGB(17, 17, 17) : WHITE_A(230), 0, 0, ALIGN_CENTER);
    if (f) { text_draw("\xe2\x96\xb2", cx + bw / 2, by - 34, 22, 600, WHITE_A(150), 0, 0, ALIGN_CENTER); text_draw("\xe2\x96\xbc", cx + bw / 2, by + 136, 22, 600, WHITE_A(150), 0, 0, ALIGN_CENTER); } }
  text_draw(!strncmp(i18n_lang(), "pt", 2) ? "\xe2\x96\xb2\xe2\x96\xbc muda o n\xc3\xbamero \xc2\xb7 \xe2\x97\x80\xe2\x96\xb6 anda \xc2\xb7 OK confirma \xc2\xb7 Voltar cancela" : "Up/Down change \xc2\xb7 Left/Right move \xc2\xb7 OK confirms \xc2\xb7 Back cancels", SB_W / 2, y + H - 60, 22, 500, WHITE_A(150), 0, W - 60, ALIGN_CENTER); }
static void tick(float dt) { (void)dt; }
void pinpad_open(const char *title, const char *sub, PinCb cb, void *ud) {
  memset(Q.d, 0, sizeof Q.d); Q.pos = 0; Q.cb = cb; Q.ud = ud; snprintf(Q.title, sizeof Q.title, "%s", title); snprintf(Q.sub, sizeof Q.sub, "%s", sub ? sub : "");
  if (app_overlay != &pad) Q.under = app_overlay; Q.open = 1; app_overlay = &pad; }
/* setting it: asked twice */
static char first[5];
static void set2(const char *pin, void *ud) { (void)ud; int pt = !strncmp(i18n_lang(), "pt", 2); if (!pin[0]) return;
  if (strcmp(pin, first)) { toast(pt ? "Os PINs n\xc3\xa3o batem: tente de novo" : "The PINs don't match: try again", 2500, NULL); return; }
  char h[16]; snprintf(h, sizeof h, "%08x", hash4(pin)); store_set("kidsPin", h); toast(pt ? "PIN salvo: ele vai ser pedido para sair do perfil infantil" : "PIN saved: asked to leave the Kids profile", 3000, NULL); }
static void set1(const char *pin, void *ud) { (void)ud; if (!pin[0]) return; snprintf(first, sizeof first, "%s", pin); int pt = !strncmp(i18n_lang(), "pt", 2); pinpad_open(pt ? "Repita o PIN" : "Repeat the PIN", NULL, set2, NULL); }
void kids_pin_setup(void) { int pt = !strncmp(i18n_lang(), "pt", 2);
  if (kids_pin_set()) { store_set("kidsPin", ""); toast(pt ? "PIN removido" : "PIN removed", 2000, NULL); return; }
  pinpad_open(pt ? "Novo PIN do perfil infantil" : "New Kids profile PIN", pt ? "Ser\xc3\xa1 pedido para sair do perfil infantil" : "Asked to leave the Kids profile", set1, NULL); }
static Screen pad = { NULL, NULL, key, tick, draw, NULL, NULL, text, NULL, NULL };
