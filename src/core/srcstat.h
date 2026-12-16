/* etapa-104: how each addon's streams really did on this TV: plays tried, plays whose picture came, and how long it
   took. Only real plays count; nothing is said of an addon before 5 of them (no score without history). */
#ifndef SB_SRCSTAT_H
#define SB_SRCSTAT_H
void srcstat_ok(const char *addon, double secs);   /* the picture came, after secs */
void srcstat_fail(const char *addon);              /* it never did */
/* 1 with enough history: tries, % that played, mean seconds to the picture */
int  srcstat_get(const char *addon, int *tries, int *okPct, double *avgSec);
#endif
