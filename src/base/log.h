#ifndef BRIM_LOG_H
#define BRIM_LOG_H

#include "base/text.h"

// The latest messages of scripts and about mistakes, for `brimc log`. Only for the main thread.

void   log_add(String text); // Shortened to fit; the time is put before it
size_t log_count(void);
String log_line(size_t index); // 0 is the oldest one that is left

void log_listen(void (*listener)(String line)); // Called for every new line. nullptr ends that

#endif
