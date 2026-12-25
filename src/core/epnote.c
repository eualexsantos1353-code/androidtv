#include "core/epnote.h"
#include "core/notify.h"
#include "core/update.h"
#include "core/store.h"
#include "core/json.h"
#include "core/app.h"
#include "ui/text.h"
#include "screens/player.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
static Item it1; static int many;
static void open_it(void) { if (many > 1) { app_go(SCR_HOME, NULL, 1); return; } app_open_item(&it1); }
static int said(const char *v) { const cJSON *x; cJSON_ArrayForEach(x, store_node("epSaid")) if (cJSON_IsString(x) && !strcmp(x->valuestring, v)) return 1; return 0; }
void epnote_tick(void) {
  static double nextAt = 14; double now = app_now(); if (now < nextAt) return;
  if (!app_splash_done || SCR == SCR_LOGIN || app_overlay || player_open() || app_idle() < 1.5) { nextAt = now + 1; return; }
  nextAt = now + 60; ItemList l; if (notify_fresh(&l) <= 0) return; /* (its list may still be on its way) */
  double t = (double)time(NULL); int first = -1; many = 0; cJSON *n = cJSON_CreateArray(); const cJSON *x; int old = cJSON_GetArraySize(store_node("epSaid")), k = 0;
  cJSON_ArrayForEach(x, store_node("epSaid")) if (k++ >= old - 200 && cJSON_IsString(x)) cJSON_AddItemToArray(n, cJSON_CreateString(x->valuestring)); /* (the last two hundred) */
  for (int i = 0; i < l.n; i++) { const Item *a = &l.items[i]; char key[SB_ID + 24]; snprintf(key, sizeof key, "%s@%.0f", a->id, a->airAt); /* (the show and when its newest came: watched halfway, the same one is not said again) */
    if (a->airAt < t - 7 * 86400.0 || said(key)) continue; cJSON_AddItemToArray(n, cJSON_CreateString(key)); if (first < 0) first = i; many++; }
  if (first < 0) { cJSON_Delete(n); itemlist_clear(&l); return; }
  store_set_node("epSaid", n); it1 = l.items[first]; char lb[128]; int s = 0, e = 0; const char *c = strrchr(it1.videoId, ':'); if (c && c > it1.videoId) { const char *q = c - 1; while (q > it1.videoId && *q != ':') q--; if (*q == ':') { s = atoi(q + 1); e = atoi(c + 1); } }
  if (many == 1) { char nm[256]; snprintf(nm, sizeof nm, "%s", it1.name); size_t z = strlen(nm); int cut = 0; while (z > 4 && text_width(nm, 23, 600, 0.1f) > 215) { cut = 1; do nm[--z] = 0; while (z && ((unsigned char)it1.name[z] & 0xc0) == 0x80); } /* (the capsule's room, before the tabs) */
    snprintf(lb, sizeof lb, "Saiu: %.100s%s", nm, cut ? "\xe2\x80\xa6" : ""); if (e > 0) { char m[400]; snprintf(m, sizeof m, "Epis\xc3\xb3""dio novo de %s: T%d Ep %d", it1.name, s, e); toast(m, 4500, NULL); } }
  else { snprintf(lb, sizeof lb, "%d epis\xc3\xb3""dios novos", many); char m[700]; size_t o = (size_t)snprintf(m, sizeof m, "Epis\xc3\xb3""dio novo de "); int put = 0; for (int i = 0; i < l.n && put < 3; i++) if (l.items[i].airAt >= t - 7 * 86400.0) o += (size_t)snprintf(m + o, sizeof m - o, "%s%.120s", put++ ? ", " : "", l.items[i].name); if (many > 3) snprintf(m + o, sizeof m - o, " e mais %d", many - 3); toast(m, 5000, NULL); }
  fprintf(stderr, "[notice] new episodes: %d\n", many); update_notice(lb, "", open_it); itemlist_clear(&l);
}
