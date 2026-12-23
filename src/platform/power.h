#ifndef BRIM_POWER_H
#define BRIM_POWER_H

typedef enum { POWER_LOCK, POWER_SLEEP, POWER_SIGN_OUT, POWER_RESTART, POWER_SHUT_DOWN } PowerAction;

// Happens at once and does not wait. Programs with unsaved work can still object, as with the Start menu.
void power_run(PowerAction action);

#endif
