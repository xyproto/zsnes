#ifndef ZLOG_H
#define ZLOG_H

#include <stdio.h>

#ifdef __MINGW32__
#define ZLOG_FORMAT __attribute__((format(__MINGW_PRINTF_FORMAT, 1, 2)))
#else
#define ZLOG_FORMAT __attribute__((format(printf, 1, 2)))
#endif

void zlog_open(void);
void zlog(char const* format, ...) ZLOG_FORMAT;
void zlog_error(char const* format, ...) ZLOG_FORMAT;

#endif
