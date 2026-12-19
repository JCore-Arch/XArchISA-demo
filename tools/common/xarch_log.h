/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * xarch_log.h — 轻量日志（header-only）
 *
 * 每个工具通过 --log FILE 或环境变量 XARCH_LOG 指定日志文件。
 * 日志以追加方式写入，带时间戳与 log start/end 标记。
 */
#ifndef XARCH_LOG_H
#define XARCH_LOG_H

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

static FILE *g_xlog;

static inline void xlog_open(const char *path)
{
    time_t now;
    struct tm *tm;

    if (path == NULL || path[0] == '\0')
        path = getenv("XARCH_LOG");
    if (path == NULL || path[0] == '\0')
        return;
    g_xlog = fopen(path, "a");
    if (g_xlog == NULL)
        return;
    now = time(NULL);
    tm = localtime(&now);
    if (tm != NULL) {
        fprintf(g_xlog, "\n[%04d-%02d-%02d %02d:%02d:%02d] log start\n",
                tm->tm_year + 1900, tm->tm_mon + 1, tm->tm_mday,
                tm->tm_hour, tm->tm_min, tm->tm_sec);
    } else {
        fprintf(g_xlog, "\n[log start]\n");
    }
    fflush(g_xlog);
}

static inline void xlog_close(void)
{
    if (g_xlog != NULL) {
        fprintf(g_xlog, "[log end]\n");
        fclose(g_xlog);
        g_xlog = NULL;
    }
}

static inline void xlog(const char *fmt, ...)
{
    va_list ap;
    if (g_xlog == NULL)
        return;
    va_start(ap, fmt);
    vfprintf(g_xlog, fmt, ap);
    va_end(ap);
    fputc('\n', g_xlog);
    fflush(g_xlog);
}

#define XLOG(...) xlog(__VA_ARGS__)

#endif
