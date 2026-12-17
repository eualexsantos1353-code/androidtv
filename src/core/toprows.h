/* etapa-111: two Home rows from TMDB: "Top 10 today" (trending, each with how far it moved since yesterday)
   and "Coming soon" (films out in Brazil in the next weeks, each with its day) */
#ifndef SB_TOPROWS_H
#define SB_TOPROWS_H
#include "core/stremio.h"
int top10_items(ItemList *out); /* a copy (0: none yet; the first call asks, the board is rebuilt when it comes) */
int soon_items(ItemList *out);
#endif
