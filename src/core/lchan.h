/* etapa-107: Lumen channels, TV as it was: your library's series, its films, Watch later and each row of your own,
   each a channel that is always on. Its schedule follows the clock (the same for everyone at the same minute: every
   series slot airs its next episode each round), so tuning in drops you mid-programme; the source is the best one,
   chosen as Play does. A row on Home holds them; in the player Channel +/- zaps. */
#ifndef SB_LCHAN_H
#define SB_LCHAN_H
#include "core/stremio.h"
#define LCHAN_PREFIX "__lch:"
int  lchan_items(ItemList *out);        /* the Home row's cards (0: no channel with two titles yet) */
void lchan_tune(const char *cardId);    /* "__lch:N" */
int  lchan_zap(int d);                  /* in the player: 1 when it was a channel's (the next or previous one tuned) */
#endif
