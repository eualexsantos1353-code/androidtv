/* etapa-106: a 4-digit PIN asked with the remote (Up/Down change the digit, Left/Right move, OK goes on; the number keys
   of a keyboard too): to leave the Kids profile when a PIN is set, and to set it (Settings > Profiles). */
#ifndef SB_PINPAD_H
#define SB_PINPAD_H
typedef void (*PinCb)(const char *pin, void *ud);   /* the 4 digits ("" when Back closed it) */
void pinpad_open(const char *title, const char *sub, PinCb cb, void *ud);
int  pinpad_on(void);
int  kids_pin_set(void);                             /* a PIN guards leaving the Kids profile */
int  kids_pin_ok(const char *pin);
void kids_pin_setup(void);                           /* set it (asked twice), or remove it when set */
#endif
