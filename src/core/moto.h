/* etapa-131: episodes and films kept on the house's old phone (HomeDesk). The TV writes what it wants ("pedidos/", one small
   file each) in the app's shared folder; the phone takes them over adb, downloads, and tells what it has in moto.json (this
   app's own file, only its words are the phone's). What is ready plays from the phone, first among the sources. Main thread. */
#ifndef SB_MOTO_H
#define SB_MOTO_H
#include "core/stremio.h"
enum { MOTO_NONE, MOTO_ASKING, MOTO_QUEUED, MOTO_GETTING, MOTO_READY, MOTO_FAILED };
int  moto_on(void);                                        /* the phone was heard from in the last quarter of an hour */
int  moto_state(const char *vid, int *pct);
int  moto_stream(const char *vid, Stream *out);            /* 1 and the stream when it is ready there */
int  moto_can(const Stream *s);                            /* a direct link the phone can download */
void moto_label(const char *vid, char *out, size_t cap);   /* what its button says */
void moto_ask(const Item *it, const char *vid, const Stream *playing); /* playing: what to download as it is; NULL (or not downloadable): found among the sources */
int  moto_ask_from(const Item *it, const char *vid, int n); /* that episode and the ones after it, already out: how many asked */
void moto_seen(const char *id, const char *vid);           /* watched to the end */
int  moto_items(ItemList *out);                            /* Home's row: a card a title, its first one ready */
void moto_fly(const char *type, const char *id);           /* etapa-132: the Moto opened that title: its cover, thrown from the phone under the TV, comes in from below, stands and opens onto it */
void moto_fly_draw(void);                                  /* over everything, while it goes */
void moto_tick(void);
#endif
