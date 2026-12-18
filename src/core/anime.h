/* etapa-119: the Anime tab: rows of Japanese animation from TMDB (series and films), each title by its IMDb id */
#ifndef SB_ANIME_H
#define SB_ANIME_H
#include "core/stremio.h"
#define ANIME_ROWS 5
int anime_items(int row, ItemList *out); /* a copy (0: none yet; the first call asks, the Anime page is rebuilt when it comes) */
const char *anime_title(int row);         /* the row's i18n key */
int anime_wide(int row);
#endif
