#include "vey_fw.h"
#include <stdio.h>
#include <stdlib.h>

static fw_atomic_int g_log_level = 1; /* FW_LOG_WARN default */

void fw_log_set_level(fw_log_level lvl) {
    fw_atomic_store_int(&g_log_level, (int)lvl);
}

void fw_log(fw_log_level lvl, const char *tag, const char *fmt, ...) {
    if ((int)lvl > fw_atomic_load_int(&g_log_level)) return;
    static const char *names[] = { "ERR", "WRN", "INF", "DBG" };
    const char *n = (lvl >= 0 && lvl <= 3) ? names[lvl] : "LOG";
    fprintf(stderr, "[%s:%s] ", n, tag ? tag : "vey");
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
}
