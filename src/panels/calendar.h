#ifndef BRIM_CALENDAR_H
#define BRIM_CALENDAR_H

#include "panels/panel.h"

// Fills in a month (1 to 12). Weeks start on `first_day`: 0 is Monday.
void calendar_build(PanelView *view, int year, int month, const SYSTEMTIME *today, int first_day);

#endif
