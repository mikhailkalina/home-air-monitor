// SPDX-License-Identifier: Apache-2.0

#include "recording/log_file.h"

#include <string.h>

#include "recording/record_format.h"
#include "recording/record_limits.h"
#include "text/text_append.h"

// "YYYY-MM-DDTHH:MM:SS.mmmZ " before a line with a wall time.
#define PREFIX_MAX (RECORD_UTC_MS_LEN + 2u)

// A note this module writes itself: a prefix and a sentence.
#define NOTE_MAX 160u

void log_file_init(log_file_t *lf, port_files_t *files, const time_zone_t *zone)
{
    memset(lf, 0, sizeof(*lf));
    lf->medium.files = files;
    lf->medium.zone = zone;
    lf->medium.dir = RECORD_LOG_DIR;
    lf->medium.flush_interval_ms = RECORD_LOG_FLUSH_INTERVAL_MS;
    lf->medium.retry_ms = RECORD_RETRY_MS;
    lf->dir_cap_bytes = RECORD_LOG_DIR_CAP_BYTES;
    record_file_init(&lf->out, files, lf->buf, sizeof(lf->buf));
}

void log_file_set_undated_seq(log_file_t *lf, uint32_t seq)
{
    lf->medium.undated_seq = seq;
}

void log_file_new_medium(log_file_t *lf)
{
    record_medium_renew(&lf->medium);
}

// The state alone: a line about it written into the log would be a loop
// (log_file.h).
static void note_status(log_file_t *lf, hal_status_t status, uint64_t now_ms)
{
    (void)record_medium_note(&lf->medium, status, now_ms);
}

static size_t prefix(char *dst, size_t cap, uint64_t wall_ms)
{
    if (wall_ms == 0u) {
        dst[0] = '\0';
        return 0u;
    }
    size_t len = record_format_utc(dst, cap, 0u, wall_ms, true);
    len = text_append_char(dst, cap, len, ' ');
    return text_overflowed(len, cap) ? 0u : len;
}

// Into the buffer, appending it first if the line does not fit.
static bool buffer_line(log_file_t *lf, uint64_t now_ms, const char *head, size_t head_len,
                        const char *text, size_t len)
{
    record_file_t *out = &lf->out;
    if (head_len + len > out->buf_size) {
        return false;  // longer than any line the log makes
    }
    if (out->buf_len + head_len + len > out->buf_size) {
        const hal_status_t status = record_file_append(out);
        if (status != HAL_OK) {
            note_status(lf, status, now_ms);
            return false;
        }
    }
    memcpy(out->buf + out->buf_len, head, head_len);
    memcpy(out->buf + out->buf_len + head_len, text, len);
    out->buf_len += head_len + len;
    out->buf_lines++;
    return true;
}

// "<prefix>log: <n> lines lost <why>\n"
static size_t note(char *dst, size_t cap, uint64_t wall_ms, uint32_t lines, const char *why)
{
    size_t len = prefix(dst, cap, wall_ms);
    len = text_append_str(dst, cap, len, "log: ");
    len = text_append_u64(dst, cap, len, lines, 1u);
    len = text_append_str(dst, cap, len, (lines == 1u) ? " line lost " : " lines lost ");
    len = text_append_str(dst, cap, len, why);
    len = text_append_char(dst, cap, len, '\n');
    return text_overflowed(len, cap) ? 0u : len;
}

// Unlike a recording, a day's file is appended to again after a reboot.
static hal_status_t open_day(log_file_t *lf, const char *key)
{
    const char *protected_keys[] = {key};
    record_retention_t retention;
    const hal_status_t kept = record_enforce_cap(lf->medium.files, RECORD_LOG_DIR,
                                                 lf->dir_cap_bytes, protected_keys, 1u, &retention);
    if (kept == HAL_ERR_NOT_READY) {
        return kept;
    }
    lf->files_removed += retention.files_removed;

    char path[PORT_FILES_PATH_MAX];
    if (!record_name_build(path, sizeof(path), RECORD_LOG_DIR, key, NULL, 1u, RECORD_LOG_EXT)) {
        return HAL_ERR_INVALID_ARG;
    }
    return record_file_open(&lf->out, path, key, false);
}

static bool open_file(log_file_t *lf, const char *key, uint64_t now_ms, uint64_t wall_ms)
{
    if (!record_medium_may_open(&lf->medium, now_ms)) {
        return false;
    }
    const hal_status_t status = open_day(lf, key);
    if (status != HAL_OK) {
        note_status(lf, status, now_ms);
        return false;
    }
    record_medium_opened(&lf->medium);

    const uint32_t lost = lf->out.lines_dropped - lf->drops_noted;
    if (lost > 0u) {
        char text[NOTE_MAX];
        const size_t n =
            note(text, sizeof(text), wall_ms, lost, "while the card could not be written");
        if (n > 0u && buffer_line(lf, now_ms, "", 0u, text, n)) {
            lf->drops_noted += lost;
        }
    }
    return true;
}

void log_file_write(log_file_t *lf, uint64_t now_ms, uint64_t line_wall_ms, const char *text,
                    size_t len)
{
    record_file_t *out = &lf->out;
    record_medium_start_flush_clock(&lf->medium, now_ms);
    char key[RECORD_KEY_MAX];
    const hal_status_t status = record_medium_key(&lf->medium, line_wall_ms, key);
    if (status != HAL_OK) {
        note_status(lf, status, now_ms);
        out->lines_dropped++;
        return;
    }
    if (out->file != NULL && strcmp(key, out->key) != 0) {
        note_status(lf, record_file_close(out), now_ms);
    }
    if (out->file == NULL && !open_file(lf, key, now_ms, line_wall_ms)) {
        out->lines_dropped++;
        return;
    }
    char head[PREFIX_MAX];
    const size_t head_len = prefix(head, sizeof(head), line_wall_ms);
    if (!buffer_line(lf, now_ms, head, head_len, text, len)) {
        out->lines_dropped++;
    }
}

void log_file_note_lost(log_file_t *lf, uint64_t now_ms, uint64_t wall_ms, uint32_t lines,
                        const char *why)
{
    if (lines == 0u) {
        return;
    }
    lf->out.lines_dropped += lines;
    lf->drops_noted += lines;
    char text[NOTE_MAX];
    char reason[NOTE_MAX];
    size_t len = text_append_str(reason, sizeof(reason), 0u, "before this one: ");
    len = text_append_str(reason, sizeof(reason), len, why);
    if (text_overflowed(len, sizeof(reason))) {
        return;
    }
    const size_t n = note(text, sizeof(text), 0u, lines, reason);
    if (n > 0u) {
        log_file_write(lf, now_ms, wall_ms, text, n);
    }
}

void log_file_flush(log_file_t *lf, uint64_t now_ms)
{
    note_status(lf, record_file_flush(&lf->out), now_ms);
    record_medium_flushed(&lf->medium, now_ms);
}

void log_file_tick(log_file_t *lf, uint64_t now_ms)
{
    if (record_medium_flush_due(&lf->medium, now_ms)) {
        log_file_flush(lf, now_ms);
    }
}

hal_status_t log_file_close(log_file_t *lf, uint64_t now_ms)
{
    const hal_status_t status = record_file_close(&lf->out);
    note_status(lf, status, now_ms);
    lf->medium.undated_seq = 0u;
    return status;
}
