/* etapa-106: your team's games (ESPN's public scoreboards: Brasileirão A and B, Copa do Brasil, Libertadores,
   Sul-Americana) and the weather where you are (Open-Meteo; the place found by the connection's address, once a day).
   A game starting, every goal and the end come as a notice (over films only if asked); the screensaver shows the
   score or the next game, and the weather, under its clock. Nothing is asked without a team chosen / with it off. */
#ifndef SB_SCORES_H
#define SB_SCORES_H
void scores_tick(void);                       /* every frame (asks rarely) */
int  scores_line(char *out, unsigned cap);    /* 1: "FLA 1 x 0 PAL · 67'" or "Próximo: sáb 16:00 · FLA x PAL" */
int  weather_line(char *out, unsigned cap);   /* 1: "27° · Nublado" */
int  scores_team_count(void);
const char *scores_team_status(void); /* etapa-124 */
void scores_teams_now(void);                 /* the teams to choose from (cached; asked once a week) */
const char *scores_team_id(int i); const char *scores_team_name(int i);
#endif
