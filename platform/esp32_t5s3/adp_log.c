// SPDX-License-Identifier: Apache-2.0

#include "adp_log.h"

#include <stdio.h>
#include <string.h>

#include "esp_log.h"

// Its terminator included. Long enough for every line the board has logged:
// none in the card's logs of 2026-10-16 to 12-22 reached 230 characters.
#define ADP_LOG_LINE_MAX 256u

// What a line that did not fit ends in.
#define CUT_MARK "..."

static void append_field(char *buf, size_t cap, size_t *len, const log_field_t *f)
{
    if (*len >= cap) {
        return;
    }

    const char *key = (f->key != NULL) ? f->key : "?";
    int n = 0;

    switch (f->kind) {
        case LOG_FIELD_I64:
            n = snprintf(buf + *len, cap - *len, " %s=%lld", key, (long long)f->v.i64);
            break;
        case LOG_FIELD_U64:
            n = snprintf(buf + *len, cap - *len, " %s=%llu", key, (unsigned long long)f->v.u64);
            break;
        case LOG_FIELD_F32:
            n = snprintf(buf + *len, cap - *len, " %s=%.3f", key, (double)f->v.f32);
            break;
        case LOG_FIELD_BOOL:
            n = snprintf(buf + *len, cap - *len, " %s=%s", key, f->v.b ? "true" : "false");
            break;
        case LOG_FIELD_STR:
            n = snprintf(buf + *len, cap - *len, " %s=%s", key,
                         (f->v.str != NULL) ? f->v.str : "(null)");
            break;
        default:
            n = snprintf(buf + *len, cap - *len, " %s=?", key);
            break;
    }

    if (n > 0) {
        // snprintf reports more than it wrote once the buffer is full; then
        // *len becomes cap, which says that the line was cut.
        const size_t written = (size_t)n;
        *len += (written < cap - *len) ? written : (cap - *len);
    }
}

static void log_write(const port_log_t *port, log_level_t level, const char *tag, const char *msg,
                      const log_field_t *fields, size_t field_count)
{
    (void)port;

    char line[ADP_LOG_LINE_MAX];
    size_t len = 0u;

    const int n = snprintf(line, sizeof(line), "%s", (msg != NULL) ? msg : "");
    if (n > 0) {
        const size_t written = (size_t)n;
        len = (written < sizeof(line)) ? written : sizeof(line);
    }

    if (fields != NULL) {
        for (size_t i = 0u; i < field_count; ++i) {
            append_field(line, sizeof(line), &len, &fields[i]);
        }
    }
    if (len == sizeof(line)) {
        memcpy(line + sizeof(line) - sizeof(CUT_MARK), CUT_MARK, sizeof(CUT_MARK));
    }

    const char *use_tag = (tag != NULL) ? tag : "?";

    switch (level) {
        case LOG_LEVEL_ERROR:
            ESP_LOGE(use_tag, "%s", line);
            break;
        case LOG_LEVEL_WARN:
            ESP_LOGW(use_tag, "%s", line);
            break;
        case LOG_LEVEL_INFO:
            ESP_LOGI(use_tag, "%s", line);
            break;
        case LOG_LEVEL_DEBUG:
        default:
            ESP_LOGD(use_tag, "%s", line);
            break;
    }
}

void adp_log_init(adp_log_t *l)
{
    l->port.write = log_write;
    l->port.impl = l;
}

const port_log_t *adp_log_port(const adp_log_t *l)
{
    return &l->port;
}
