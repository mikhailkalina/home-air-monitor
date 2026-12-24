// SPDX-License-Identifier: Apache-2.0

#include "power_profile.h"

#include <stdio.h>
#include <string.h>

#define HEADER "t_offset_s,battery_percent,battery_mv,charging,status"
#define LINE_MAX_BYTES 256u
#define MS_PER_S 1000u
#define HIGHEST_MV 9999u

static bool is_blank_or_comment(const char *line)
{
    return line[0] == '#' || line[0] == '\0';
}

// One row of the file; NULL, or what is wrong with it.
static const char *take_row(power_profile_t *p, const char *line)
{
    unsigned long long t_s = 0u;
    unsigned percent = 0u;
    unsigned mv = 0u;
    unsigned charging = 0u;
    char status[16];
    char rest = '\0';
    if (sscanf(line, "%llu,%u,%u,%u,%15[a-z_]%c", &t_s, &percent, &mv, &charging, status, &rest) !=
            5 ||
        line[0] == '-' || mv == 0u || mv > HIGHEST_MV || charging > 1u) {
        return "not a row of " HEADER;
    }
    const uint64_t at_ms = (uint64_t)t_s * MS_PER_S;
    if (p->count > 0u && at_ms <= p->rows[p->count - 1u].at_ms) {
        return "a time that does not go forward";
    }
    if (p->count >= POWER_PROFILE_MAX_ROWS) {
        return "more rows than fit";
    }
    p->rows[p->count++] =
        (power_profile_row_t){.at_ms = at_ms, .mv = (uint16_t)mv, .usb = charging == 1u};
    return NULL;
}

static const char *take_lines(power_profile_t *p, FILE *f, unsigned *line_no)
{
    char line[LINE_MAX_BYTES];
    bool have_header = false;
    while (fgets(line, sizeof(line), f) != NULL) {
        ++*line_no;
        line[strcspn(line, "\r\n")] = '\0';
        if (is_blank_or_comment(line)) {
            continue;
        }
        if (!have_header) {
            if (strcmp(line, HEADER) != 0) {
                return "the header is not " HEADER;
            }
            have_header = true;
            continue;
        }
        const char *wrong = take_row(p, line);
        if (wrong != NULL) {
            return wrong;
        }
    }
    return (p->count == 0u) ? "no rows" : NULL;
}

bool power_profile_load(power_profile_t *p, const char *path, char *err, size_t err_cap)
{
    memset(p, 0, sizeof(*p));
    FILE *f = fopen(path, "r");
    if (f == NULL) {
        snprintf(err, err_cap, "cannot open %s", path);
        return false;
    }
    unsigned line_no = 0u;
    const char *wrong = take_lines(p, f, &line_no);
    fclose(f);
    if (wrong != NULL) {
        snprintf(err, err_cap, "%s, line %u: %s", path, line_no, wrong);
        return false;
    }
    return true;
}

// The row in force: the last one no later than `now_ms`, or the first.
static size_t row_at(const power_profile_t *p, uint64_t now_ms)
{
    size_t i = 0u;
    while (i + 1u < p->count && p->rows[i + 1u].at_ms <= now_ms) {
        ++i;
    }
    return i;
}

power_source_t power_profile_source(const power_profile_t *p, uint64_t now_ms)
{
    return p->rows[row_at(p, now_ms)].usb ? POWER_SOURCE_USB : POWER_SOURCE_BATTERY;
}

uint16_t power_profile_mv(const power_profile_t *p, uint64_t now_ms)
{
    const size_t i = row_at(p, now_ms);
    const power_profile_row_t *a = &p->rows[i];
    if (i + 1u >= p->count || now_ms <= a->at_ms) {
        return a->mv;
    }
    const power_profile_row_t *b = a + 1;
    const double share = (double)(now_ms - a->at_ms) / (double)(b->at_ms - a->at_ms);
    return (uint16_t)(a->mv + share * ((double)b->mv - (double)a->mv) + 0.5);
}

uint64_t power_profile_next_usb_ms(const power_profile_t *p, uint64_t now_ms)
{
    for (size_t i = 0u; i < p->count; ++i) {
        if (p->rows[i].usb && p->rows[i].at_ms > now_ms) {
            return p->rows[i].at_ms;
        }
    }
    return POWER_PROFILE_NEVER;
}
