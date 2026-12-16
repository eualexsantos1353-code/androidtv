/* The phone pages: a tiny HTTP server on the TV's network address, port 8099, only while a screen has
   asked for it (15 min after the last ask it goes away). It serves only a few pages behind a random token:
   the search page (what is typed reaches the app), the TMDB key page and the Trakt id page. It runs on its own thread; everything here is for the main
   thread. */
#ifndef SB_HTTPD_H
#define SB_HTTPD_H
#include <stddef.h>

#define HTTPD_PORT 8099

/* on (or kept on) for 15 more minutes; the pages take the app's current language. 0 = the port is taken */
int  httpd_start(void);
/* the address to put in a QR: "http://<LAN IP>:8099/t/<token><suffix>" (suffix "", "/tmdb", "/trakt");
   0 (and "") when the TV has no network address. Starts the server. */
int  httpd_url(const char *suffix, char *out, size_t cap);
/* the address as shown under a code, the token hidden ("/t/••••") */
void httpd_url_shown(const char *url, char *out, size_t cap);
/* text typed on the phone: the latest sequence number; when it is past `since`, the text (at most 80
   characters) is copied out */
int  httpd_typed(int since, char *out, size_t cap);
int  httpd_play_take(int since, char *type, char *id, char *name, char *poster); /* etapa-87: the phone's "Watch on TV": its sequence; past since, the title (type 16, id 64, name 200, poster 512) */
/* how many times a code has been opened on a phone (the pages, not what they send): a
   screen keeps the count from when it showed its code, a higher one = scanned */
unsigned httpd_hits(void);
/* the key page's "Save": called on the server thread with the key as typed; 1 = TMDB accepted it and it is
   kept. Set by the TMDB module. */
void httpd_set_key_handler(int (*fn)(const char *key));
/* the same for the Trakt page's Save (the Trakt module): 1 = Trakt accepted the client id */
void httpd_set_trakt_handler(int (*fn)(const char *key));
/* the MDBList page's Save (the MDBList module): 1 = MDBList accepted the key */
void httpd_set_mdb_handler(int (*fn)(const char *key));
void httpd_set_deb_handler(int (*fn)(const char *svc, const char *key)); /* /deb: a debrid service and its key */
/* the IPTV page's Save (the IPTV module): the list link and the guide link as typed; 1 = kept */
void httpd_set_iptv_handler(int (*fn)(const char *m3u, const char *epg));
void httpd_set_simkl_handler(int (*fn)(const char *key));
void httpd_set_restore_handler(int (*fn)(const char *json, size_t len)); /* etapa-106: a backup sent back (server thread) */
void httpd_set_rows_handler(int (*fn)(const char *query)); /* etapa-104: a Home row made on the phone (server thread) */
void httpd_set_ext_handler(int (*fn)(const char *url)); /* etapa-95: a Nuvio repository's address (server thread) */
void httpd_set_anilist_handler(int (*fn)(const char *key)); /* etapa-93: AniList's token pasted on the phone (server thread) */ /* Simkl's Client ID pasted on the phone (server thread) */
/* etapa-83: the Duo session: /duo, /duo/state, /duo/vote (server thread): a malloc'd body and its content type, NULL = 204 */
void httpd_set_duo_handler(char *(*fn)(const char *path, const char *query, const char **ctype));
int  httpd_qparam(const char *q, const char *name, char *out, size_t cap);
#endif
