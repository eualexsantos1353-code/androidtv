/* etapa-106: the app's whole state saved to the phone and brought back (Settings > Updates and help > Backup: the page
   at /backup). Restoring replaces everything and closes the app, to open fresh with it. */
#ifndef SB_BACKUP_H
#define SB_BACKUP_H
void backup_tick(void);   /* every frame: a backup sent from the phone, applied on this thread */
#endif
