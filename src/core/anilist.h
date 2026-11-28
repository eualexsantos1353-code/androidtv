/* etapa-93: AniList: an anime episode finished here moves your AniList list on (progress, and "completed" at the last one).
   Linked from the phone (Settings > Account > Keys > AniList): the Client ID of your own AniList app, its login, the token
   AniList shows, pasted back. Only the first profile, as Trakt and Simkl. */
#ifndef SB_ANILIST_H
#define SB_ANILIST_H
void anilist_init(void);
void anilist_tick(void);              /* every frame: a token pasted on the phone, checked */
int  anilist_state(void);             /* 0 not linked, 1 checking, 2 linked */
const char *anilist_user(void);       /* the account's name ("" when none) */
void anilist_unlink(void);
void anilist_finished(const char *type, const char *videoId, double pos, double dur); /* the player closed on this one */
#endif
