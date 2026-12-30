// SPDX-License-Identifier: Apache-2.0

#include "recording/record_writer.h"

#include <string.h>

// --- the medium ------------------------------------------------------------------

const char *recorder_state_name(recorder_state_t state)
{
    switch (state) {
        case RECORDER_WAITING:
            return "waiting";
        case RECORDER_ON:
            return "on";
        case RECORDER_NO_MEDIUM:
            return "no_medium";
        case RECORDER_FULL:
            return "full";
        case RECORDER_FAILED:
            return "failed";
        default:
            return "?";
    }
}

// The state a failed call puts the medium in.
static recorder_state_t state_for(hal_status_t status)
{
    switch (status) {
        case HAL_ERR_NOT_READY:
            return RECORDER_NO_MEDIUM;
        case HAL_ERR_NO_MEM:
            return RECORDER_FULL;
        default:
            return RECORDER_FAILED;
    }
}

void record_medium_renew(record_medium_t *m)
{
    m->state = RECORDER_WAITING;
    m->last_error = HAL_OK;
}

void record_medium_opened(record_medium_t *m)
{
    m->state = RECORDER_ON;
    m->last_error = HAL_OK;
}

bool record_medium_note(record_medium_t *m, hal_status_t status, uint64_t now_ms)
{
    if (status == HAL_OK) {
        return false;
    }
    const recorder_state_t before = m->state;
    m->state = state_for(status);
    m->last_error = status;
    if (m->state == RECORDER_FULL || m->state == RECORDER_FAILED) {
        m->retry_at_ms = now_ms + m->retry_ms;
    }
    return m->state != before;
}

bool record_medium_may_open(const record_medium_t *m, uint64_t now_ms)
{
    const bool left_alone = m->state == RECORDER_FULL || m->state == RECORDER_FAILED;
    return !left_alone || now_ms >= m->retry_at_ms;
}

hal_status_t record_medium_key(record_medium_t *m, uint64_t wall_ms, char key[RECORD_KEY_MAX])
{
    if (wall_ms != 0u) {
        const civil_time_t local = civil_time_local(wall_ms, m->zone);
        record_key_for_day(key, RECORD_KEY_MAX, &local);
        return HAL_OK;
    }
    if (m->undated_seq == 0u) {
        uint32_t seq = 0u;
        const hal_status_t status = record_next_undated_seq(m->files, m->dir, &seq);
        if (status != HAL_OK) {
            return status;
        }
        m->undated_seq = seq;
    }
    record_key_undated(key, RECORD_KEY_MAX, m->undated_seq);
    return HAL_OK;
}

void record_medium_start_flush_clock(record_medium_t *m, uint64_t now_ms)
{
    if (!m->flush_clock_started) {
        record_medium_flushed(m, now_ms);
    }
}

bool record_medium_flush_due(const record_medium_t *m, uint64_t now_ms)
{
    return m->flush_clock_started && now_ms >= m->last_flush_ms &&
           now_ms - m->last_flush_ms >= m->flush_interval_ms;
}

void record_medium_flushed(record_medium_t *m, uint64_t now_ms)
{
    m->last_flush_ms = now_ms;
    m->flush_clock_started = true;
}

// --- one file --------------------------------------------------------------------

void record_file_init(record_file_t *f, port_files_t *files, char *buf, size_t buf_size)
{
    memset(f, 0, sizeof(*f));
    f->files = files;
    f->buf = buf;
    f->buf_size = buf_size;
}

hal_status_t record_file_open(record_file_t *f, const char *path, const char *key, bool is_new)
{
    port_file_t *file = NULL;
    const hal_status_t status = f->files->open_append(f->files, path, &file);
    if (status != HAL_OK) {
        return status;
    }
    f->file = file;
    memcpy(f->path, path, strlen(path) + 1u);  // the port took it, so it fits
    memcpy(f->key, key, strlen(key) + 1u);
    f->is_new = is_new;
    f->file_appended = 0u;
    f->unflushed = false;
    return HAL_OK;
}

// A call on the open file failed: the buffer is lost and the handle released,
// which close() always does.
static void give_up(record_file_t *f)
{
    f->lines_dropped += f->buf_lines;
    f->buf_len = 0u;
    f->buf_lines = 0u;
    (void)f->files->close(f->files, f->file);
    f->file = NULL;
    f->unflushed = false;
    if (f->is_new && f->file_appended == 0u) {
        (void)f->files->remove(f->files, f->path);
    }
}

hal_status_t record_file_append(record_file_t *f)
{
    if (f->buf_len == 0u) {
        return HAL_OK;
    }
    const hal_status_t status = f->files->append(f->files, f->file, f->buf, f->buf_len);
    if (status != HAL_OK) {
        give_up(f);
        return status;
    }
    f->lines_written += f->buf_lines;
    f->bytes_written += f->buf_len;
    f->file_appended += f->buf_len;
    f->buf_len = 0u;
    f->buf_lines = 0u;
    f->unflushed = true;
    return HAL_OK;
}

hal_status_t record_file_flush(record_file_t *f)
{
    hal_status_t status = record_file_append(f);
    if (status != HAL_OK || !f->unflushed) {
        return status;
    }
    status = f->files->flush(f->files, f->file);
    if (status != HAL_OK) {
        give_up(f);
        return status;
    }
    f->unflushed = false;
    return HAL_OK;
}

hal_status_t record_file_close(record_file_t *f)
{
    if (f->file == NULL) {
        return HAL_OK;
    }
    hal_status_t status = record_file_append(f);
    if (status != HAL_OK) {
        return status;  // given up on, and so closed already
    }
    status = f->files->close(f->files, f->file);
    f->file = NULL;
    f->unflushed = false;
    return status;
}
