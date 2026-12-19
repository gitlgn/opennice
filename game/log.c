/* SPDX-License-Identifier: GPL-3.0-or-later
 * opeNice2 - the program's log, see log.h. */
#define _CRT_SECURE_NO_WARNINGS
#define WIN32_LEAN_AND_MEAN
#include "version.h"
#include "log.h"
#include <windows.h>
#include <stdarg.h>
#include <stdio.h>

static FILE *g_log;
static ULONGLONG g_start;

void log_line(const char *format, ...)
{
    va_list a;
    if (!g_log)
        return;
    fprintf(g_log, "%9.2f  ", (GetTickCount64() - g_start) / 1000.0);
    va_start(a, format);
    vfprintf(g_log, format, a);
    va_end(a);
    fputc('\n', g_log);
    fflush(g_log);                                       /* a crash must not swallow the last lines */
}

void log_crash(const char *what, void *exception_pointers)
{
    const EXCEPTION_RECORD *e = ((EXCEPTION_POINTERS *)exception_pointers)->ExceptionRecord;
    const char *base = (const char *)GetModuleHandleA(NULL);
    void *at[24];
    int i, n = CaptureStackBackTrace(0, 24, at, NULL);
    log_line("%s: code %08lx at +%llx", what, e->ExceptionCode, (unsigned long long)((const char *)e->ExceptionAddress - base));
    if (e->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && e->NumberParameters > 1)
        log_line("  %s address %llx", e->ExceptionInformation[0] ? "wrote to" : "read from", (unsigned long long)e->ExceptionInformation[1]);
    for (i = 0; i < n; i++)
        log_line("  +%llx", (unsigned long long)((const char *)at[i] - base));
}

static LONG WINAPI last_words(EXCEPTION_POINTERS *e)
{
    log_crash("CRASH", e);
    return EXCEPTION_CONTINUE_SEARCH;
}

void log_open(const char *file)
{
    char old[320];
    SYSTEMTIME t;
    snprintf(old, sizeof old, "%s.old", file);
    MoveFileExA(file, old, MOVEFILE_REPLACE_EXISTING);
    g_start = GetTickCount64();
    if ((g_log = fopen(file, "w")) == NULL)
        return;
    GetLocalTime(&t);
    log_line(N2_NAME ", built " __DATE__ " " __TIME__ ", started %04d-%02d-%02d %02d:%02d", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute);
    SetUnhandledExceptionFilter(last_words);
}
