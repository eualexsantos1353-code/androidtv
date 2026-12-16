#include "core/srcstat.h"
#include "core/store.h"
#include "core/json.h"
#include "cJSON.h"
#include <stdio.h>
#include <string.h>

#define MIN_TRIES 5
static cJSON *node(void) { cJSON *n = store_node("srcStats"); return n && cJSON_IsObject(n) ? n : NULL; }
static void put(const char *addon, int ok, double secs) {
  if (!addon || !*addon) return;
  cJSON *all = node() ? cJSON_Duplicate(node(), 1) : cJSON_CreateObject(); cJSON *o = cJSON_GetObjectItemCaseSensitive(all, addon);
  if (!o) { o = cJSON_CreateObject(); cJSON_AddItemToObject(all, addon, o); }
  double t = js_num(o, "t", 0) + 1, k = js_num(o, "ok", 0) + (ok ? 1 : 0), s = js_num(o, "s", 0) + (ok ? secs : 0);
  if (t > 40) { k = k * 30 / t; s = s * 30 / t; t = 30; } /* the recent plays weigh most: older ones fade */
  cJSON_DeleteItemFromObject(o, "t"); cJSON_DeleteItemFromObject(o, "ok"); cJSON_DeleteItemFromObject(o, "s");
  cJSON_AddNumberToObject(o, "t", t); cJSON_AddNumberToObject(o, "ok", k); cJSON_AddNumberToObject(o, "s", s);
  if (cJSON_GetArraySize(all) > 60) cJSON_DeleteItemFromArray(all, 0);
  store_set_node("srcStats", all);
  fprintf(stderr, "[sources] %s: %s (%.0f of %.0f played)\n", addon, ok ? "played" : "failed", k, t); }
void srcstat_ok(const char *addon, double secs) { put(addon, 1, secs < 0 ? 0 : secs > 120 ? 120 : secs); }
void srcstat_fail(const char *addon) { put(addon, 0, 0); }
int srcstat_get(const char *addon, int *tries, int *okPct, double *avgSec) {
  const cJSON *o = addon && *addon && node() ? cJSON_GetObjectItemCaseSensitive(node(), addon) : NULL; if (!o) return 0;
  double t = js_num(o, "t", 0), k = js_num(o, "ok", 0), s = js_num(o, "s", 0); if (t < MIN_TRIES) return 0;
  if (tries) *tries = (int)(t + 0.5); if (okPct) *okPct = (int)(k * 100 / t + 0.5); if (avgSec) *avgSec = k > 0 ? s / k : 0; return 1; }
