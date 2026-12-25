/* etapa-126: the Anime tab's own pages: its three pills (Start, Calendar, Seasons), the week's calendar, the seasons'
   grid; and the order to watch, over a title page */
#ifndef SB_ANIVIEW_H
#define SB_ANIVIEW_H
#include "core/app.h"
int  aniview_page(void);        /* 0 the rows, 1 the calendar, 2 the seasons */
int  aniview_pills(void);       /* the pills have the focus */
void aniview_to_pills(void);
int  aniview_key(int k);        /* while a page or the pills have the focus */
void aniview_tick(float dt);
void aniview_draw(float a);     /* the pills over the rows (a: how much), or the whole page */
const Item *aniview_focused(void);
void aniview_order_open(const char *imdb, const char *name);
#endif
