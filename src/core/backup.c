#include "core/backup.h"
#include "core/store.h"
#include "core/httpd.h"
#include "core/app.h"
#include "core/i18n.h"
#include "cJSON.h"
#include <pthread.h>
#include <stdio.h>
#include <string.h>

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER; static cJSON *pending; static double quitAt; static int inited;
/* server thread: a backup is a JSON object holding at least one of the app's own keys */
static int from_phone(const char *json, size_t len) { cJSON *j = cJSON_ParseWithLength(json, len);
  if (!j || !cJSON_IsObject(j) || cJSON_GetArraySize(j) < 3) { cJSON_Delete(j); return 0; }
  pthread_mutex_lock(&mu); cJSON_Delete(pending); pending = j; pthread_mutex_unlock(&mu); return 1; }
void backup_tick(void) {
  if (!inited) { inited = 1; httpd_set_restore_handler(from_phone); }
  pthread_mutex_lock(&mu); cJSON *j = pending; pending = NULL; pthread_mutex_unlock(&mu);
  if (j) { fprintf(stderr, "[backup] restored from the phone (%d keys): the app closes to open with it\n", cJSON_GetArraySize(j)); store_replace_all(j);
    toast(!strncmp(i18n_lang(), "pt", 2) ? "Backup restaurado. O Lumen vai fechar: abra de novo" : "Backup restored. Lumen closes: open it again", 4000, NULL); quitAt = app_now() + 3.5; }
  if (quitAt > 0 && app_now() > quitAt) { quitAt = 0; app_quit(); } }
