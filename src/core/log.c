#include "log.h"

#include <stdarg.h>
#include <stdio.h>

static NgLogSink g_sink;
static NgLogLevel g_level = NG_LOG_INFO;

void ng_log_set_sink(NgLogSink sink) { g_sink = sink; }
void ng_log_set_level(NgLogLevel level) { g_level = level; }
int ng_log_enabled(NgLogLevel level) { return level <= g_level; }

void ng_log(NgLogLevel level, const char *fmt, ...)
{
    char buf[512];
    va_list ap;
    if (level > g_level) {
        return;
    }
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (g_sink) {
        g_sink(level, buf);
    } else {
        fprintf(stderr, "%s\n", buf);
    }
}
