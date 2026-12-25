/* etapa-126: what the Anime tab knows beyond TMDB's rows. AniList: the week's episodes (day and hour), the seasons, how
   titles follow each other; arm (arm.haglund.dev): each AniList entry's IMDb id, so the addons and the library work as
   for any title (one with none is left out); Jikan (MyAnimeList): which episodes are fillers or recaps. "Followed" is the
   Library and what was started, no account needed. Main thread; nothing here waits. */
#ifndef SB_ANIX_H
#define SB_ANIX_H
#include "core/stremio.h"
typedef struct { Item it; int ep; double at; } AniAir;
void anix_tick(void);
unsigned anix_gen(void);                       /* moves when anything here changed */
int  anix_follow(const char *id);              /* in the Library, or started */
double anix_monday(void);                      /* this week's first moment, the TV's own time */
int  anix_week(const AniAir **out);            /* this week's episodes, soonest first; -1 on its way */
int  anix_today(ItemList *out);                /* today's, the followed first */
int  anix_behind(ItemList *out);               /* followed shows still airing with episodes not seen (tag: how many) */
int  anix_sequels(ItemList *out);              /* a next season, a film, an OVA of what was watched, not seen yet */
#define ANIX_GENRES 15
const char *anix_genre_name(int g);            /* 0: all */
int  anix_season(int year, int q, int genre, const ItemList **out); /* q 0 winter .. 3 autumn; -1 on its way, -2 no answer */
int  anix_is(const char *type, const char *id); /* an anime, by its details */
/* fillers: asked for once per show (kept a week on disk); 0 no or not known, 1 filler, 2 recap */
void anix_fill_want(const char *imdb, const cJSON *videos);
int  anix_fill(const char *imdb, int season, int ep);
int  anix_fill_count(const char *imdb);
int  anix_fill_skip(void);                     /* the setting: the next episode is never one of them */
void anix_fill_skip_set(int on);
/* the order to watch: everything of the story by its release; -1 on its way, else how many */
typedef struct { char name[160], cover[256], im[16], info[64]; int film, season, extra; } AniOrd;
int  anix_order(const char *imdb, const AniOrd **out);
#endif
