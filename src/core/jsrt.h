/* etapa-95: one Nuvio plugin run, alone in its own QuickJS-ng engine (worker threads only: it blocks).
   The plugin gets the title asked for and the environment of src/core/ext_env.js, nothing else of the app: no file,
   no key, no account; its requests go through net_fetch_ex (public addresses only, 5 MB at most each). */
#ifndef SB_JSRT_H
#define SB_JSRT_H
#include <stddef.h>
/* runs code's getStreams(tmdbId, mediaType, season, episode); mediaType "movie" or "tv" (season/episode 0 for a film).
   1: *outJson = {"streams":[…]} in Stremio's form (the caller frees it); 0: failed, err says why. */
int jsrt_get_streams(const char *code, size_t len, const char *plugin, const char *tmdbId, const char *mediaType, int season, int episode,
                     int timeoutMs, char **outJson, char *err, size_t errCap);
#endif
