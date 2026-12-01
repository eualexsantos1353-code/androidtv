/* etapa-95: Nuvio plugins: repositories added from the phone (their manifest.json: name, version, "scrapers"), each
   plugin's code kept on the TV, switched on and off in Settings, run beside the addons when streams are asked.
   Every run is alone in its own engine (src/core/jsrt.c), on one of three worker threads. */
#ifndef SB_EXT_H
#define SB_EXT_H
#include "core/net.h"
#include <stddef.h>
typedef struct { char key[48], id[64], name[96], repo[96], ver[24], langs[48], file[700]; int types; /* 1 films, 2 series */ int defOn, ready; } ExtPlugin;
void ext_init(void);
void ext_tick(void);                       /* every frame: what the phone asked, the twice-a-day refresh */
int  ext_count(void);
const ExtPlugin *ext_at(int i);
int  ext_on(const ExtPlugin *p);           /* switched on (Settings), its default from the manifest */
int  ext_repo_count(void);
const char *ext_repo_url(int i); const char *ext_repo_name(int i); int ext_repo_n(int i); int ext_repo_ok(int i);
void ext_repo_add(const char *url);        /* main thread */
void ext_repo_remove(int i);
void ext_refresh(void);                    /* every repository read again, new code fetched */
/* the plugins that answer this title (on, code ready, the right kind; only IMDb ids, as TMDB is asked from them) */
int  ext_for(const char *type, const char *vid, int *idx, int max);
/* runs plugin i for (type, vid) on a worker; cb(200, {"streams":[…]}, …, ud) comes on the main thread like a net answer */
void ext_run(int i, const char *type, const char *vid, NetCb cb, void *ud);
int  ext_serial(void);                    /* moves when the repositories or plugins change */
const char *ext_last_error(int i);         /* "" when its last run went well */
#endif
