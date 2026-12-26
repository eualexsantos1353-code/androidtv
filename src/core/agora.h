/* etapa-130: what is on the screen, for the HomeDesk panel of the house (the old phone by the bed reads it over adb): the title,
   the episode, its picture, where it is and what comes next, in agora.json of the app's shared folder; with nothing playing,
   the first of Continue Watching. Titles and public picture addresses only: never a stream's address, an addon or an account.
   Nothing is sent anywhere. Main thread. */
#ifndef SB_AGORA_H
#define SB_AGORA_H
typedef struct { const char *name, *type, *epTitle, *art, *nextSe, *nextTitle; int season, episode, hasNext; } AgoraItem;
void agora_player(const AgoraItem *it, int state, double pos, double dur); /* every frame the player is open: 0 loading, 1 playing, 2 paused */
void agora_end(void);                  /* the player closed */
void agora_tick(void);                 /* once a frame */
#endif
