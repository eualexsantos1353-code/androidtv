/* etapa-110: Home's "Pra você" row: TMDB's recommendations for several titles you finished or gave good stars,
   weighed together (what comes back for more of them ranks higher); those in the library left out; kept 12 hours */
#ifndef SB_FORYOU_H
#define SB_FORYOU_H
#include "core/stremio.h"
int  foryou_items(ItemList *out, char *title, size_t cap); /* a copy of the row and its name (0: none yet) */
void foryou_seed(const char *type, const char *id, const char *name); /* a title finished: it joins the taste */
#endif
