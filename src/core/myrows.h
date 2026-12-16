/* etapa-104: Home rows of your own, made on the phone: a name, films or series, a genre, a streaming service in Brazil,
   an original language, years, a minimum rating and an order (TMDB's Discover). Each asked once every 6 hours. */
#ifndef SB_MYROWS_H
#define SB_MYROWS_H
#include "core/stremio.h"
void myrows_init(void);
void myrows_tick(void);                         /* what the phone sent */
int  myrows_count(void);
const char *myrows_name(int i);
int  myrows_items(int i, ItemList *out);        /* a copy of row i (0: none yet; asked, the board rebuilt when it comes) */
void myrows_remove(int i);
int  myrows_add_query(const char *q);           /* etapa-107: a row from the phone page's words (n=…&t=…&g=…); 1 added */
int  myrows_serial(void);                       /* moves when a row is added or removed */
#endif
