// SPDX-License-Identifier: Apache-2.0

#include "recording/recorder.h"

#include <string.h>

#include "recording/record_format.h"
#include "recording/record_limits.h"

#define LOG_TAG "recorder"

// --- the watch -------------------------------------------------------------------

void recorder_watch_init(recorder_watch_t *w)
{
    memset(w, 0, sizeof(*w));
}

size_t recorder_watch(recorder_watch_t *w, const sensor_manager_t *m, uint64_t now_ms,
                      uint64_t wall_ms, recorder_event_t *out, size_t cap)
{
    size_t n = 0u;
    for (size_t i = 0u; i < RECORDER_MAX_SOURCES && n < cap; ++i) {
        const sensor_manager_slot_t *slot = sensor_manager_slot(m, i);
        if (slot == NULL) {
            break;
        }
        const bool read = slot->reads != w->reads[i];
        const bool failed = slot->failures != w->failures[i];
        if (!read && !failed) {
            continue;
        }
        w->reads[i] = slot->reads;
        w->failures[i] = slot->failures;

        recorder_event_t *ev = &out[n++];
        ev->source_id = slot->source->id;
        ev->caps = slot->source->caps;
        // A read and a failure in one poll cannot both have happened (the
        // manager makes at most one measurement per slot per poll), and if
        // they did the sample holds the failure, which happened last.
        ev->failed = failed;
        ev->sample = slot->sample;
        ev->now_ms = now_ms;
        ev->wall_ms = wall_ms;
    }
    return n;
}

// --- the recorder ----------------------------------------------------------------

recorder_config_t recorder_config_default(void)
{
    const recorder_config_t cfg = {
        .flush_interval_ms = RECORD_FLUSH_INTERVAL_MS,
        .dir_cap_bytes = RECORD_DATA_DIR_CAP_BYTES,
        .retry_ms = RECORD_RETRY_MS,
    };
    return cfg;
}

void recorder_init(recorder_t *r, port_files_t *files, const port_log_t *log,
                   const time_zone_t *zone, const recorder_config_t *cfg)
{
    memset(r, 0, sizeof(*r));
    r->medium.files = files;
    r->medium.zone = zone;
    r->medium.dir = RECORD_DATA_DIR;
    r->medium.flush_interval_ms = cfg->flush_interval_ms;
    r->medium.retry_ms = cfg->retry_ms;
    r->log = log;
    r->dir_cap_bytes = cfg->dir_cap_bytes;
}

static recorder_source_t *source_by_id(recorder_t *r, uint8_t id)
{
    for (size_t i = 0u; i < r->count; ++i) {
        if (r->sources[i].id == id) {
            return &r->sources[i];
        }
    }
    return NULL;
}

hal_status_t recorder_add_source(recorder_t *r, uint8_t id, const char *tag,
                                 sensor_caps_t accuracy_caps)
{
    if (id == 0u || !record_tag_ok(tag) || source_by_id(r, id) != NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    if (r->count >= RECORDER_MAX_SOURCES) {
        return HAL_ERR_NO_MEM;
    }
    recorder_source_t *src = &r->sources[r->count++];
    memset(src, 0, sizeof(*src));
    src->id = id;
    memcpy(src->tag, tag, strlen(tag) + 1u);
    src->accuracy_caps = accuracy_caps;
    record_file_init(&src->out, r->medium.files, src->buf, sizeof(src->buf));
    return HAL_OK;
}

void recorder_set_undated_seq(recorder_t *r, uint32_t seq)
{
    r->medium.undated_seq = seq;
}

// A change of state is logged once; staying in one says nothing more.
static void note_status(recorder_t *r, hal_status_t status, uint64_t now_ms)
{
    if (!record_medium_note(&r->medium, status, now_ms)) {
        return;
    }
    const recorder_state_t state = r->medium.state;
    const log_field_t fields[] = {
        log_str("state", recorder_state_name(state)),
        log_str("status", hal_status_name(status)),
        log_u64("rows_dropped", recorder_rows_dropped(r)),
    };
    port_log_write(r->log, (state == RECORDER_NO_MEDIUM) ? LOG_LEVEL_INFO : LOG_LEVEL_WARN, LOG_TAG,
                   "recording stopped", fields, sizeof(fields) / sizeof(fields[0]));
}

// Keeps data/ within its bound before a new file of `key` starts, never
// touching the day of a file open now.
static hal_status_t enforce_cap(recorder_t *r, const char *key)
{
    const char *protected_keys[RECORDER_MAX_SOURCES + 1u];
    size_t n = 0u;
    protected_keys[n++] = key;
    for (size_t i = 0u; i < r->count; ++i) {
        if (r->sources[i].out.file != NULL) {
            protected_keys[n++] = r->sources[i].out.key;
        }
    }
    record_retention_t result;
    const hal_status_t status = record_enforce_cap(r->medium.files, RECORD_DATA_DIR,
                                                   r->dir_cap_bytes, protected_keys, n, &result);
    if (status == HAL_OK && result.files_removed > 0u) {
        r->files_removed += result.files_removed;
        r->bytes_removed += result.bytes_removed;
        const log_field_t fields[] = {
            log_str("dir", RECORD_DATA_DIR),
            log_u64("files_removed", result.files_removed),
            log_u64("bytes_removed", result.bytes_removed),
            log_u64("total_bytes", result.total_bytes),
            log_bool("still_over", result.over_cap),
        };
        port_log_write(r->log, LOG_LEVEL_INFO, LOG_TAG, "oldest days removed", fields,
                       sizeof(fields) / sizeof(fields[0]));
    }
    return status;
}

// The path of the source's next file of `key`, whose number no file there has.
static hal_status_t next_path(const recorder_t *r, const recorder_source_t *src, const char *key,
                              char path[PORT_FILES_PATH_MAX])
{
    uint32_t index = 0u;
    const hal_status_t status =
        record_next_index(r->medium.files, RECORD_DATA_DIR, key, src->tag, RECORD_DATA_EXT, &index);
    if (status != HAL_OK) {
        return status;
    }
    return record_name_build(path, PORT_FILES_PATH_MAX, RECORD_DATA_DIR, key, src->tag, index,
                             RECORD_DATA_EXT)
               ? HAL_OK
               : HAL_ERR_INVALID_ARG;
}

// Always a new file: one is a single monotonic clock, and never reopened.
static hal_status_t open_next(recorder_t *r, recorder_source_t *src, const char *key)
{
    // A bound that cannot be kept stops nothing, unless there is no medium.
    if (enforce_cap(r, key) == HAL_ERR_NOT_READY) {
        return HAL_ERR_NOT_READY;
    }
    char path[PORT_FILES_PATH_MAX];
    const hal_status_t status = next_path(r, src, key, path);
    return (status == HAL_OK) ? record_file_open(&src->out, path, key, true) : status;
}

static bool open_file(recorder_t *r, recorder_source_t *src, const char *key, sensor_caps_t caps,
                      uint64_t row_ms, uint64_t now_ms)
{
    if (!record_medium_may_open(&r->medium, now_ms)) {
        return false;
    }
    const hal_status_t status = open_next(r, src, key);
    if (status != HAL_OK) {
        note_status(r, status, now_ms);
        return false;
    }
    record_medium_opened(&r->medium);
    src->file_caps = caps;
    src->first_row_ms = row_ms;
    src->files_opened++;

    // The preamble and the header lead the buffer, which is empty here: the
    // previous file's rows were appended when it was closed.
    record_file_t *out = &src->out;
    out->buf_len = record_preamble(out->buf, out->buf_size, src->tag, src->id);
    out->buf_len += record_header(out->buf + out->buf_len, out->buf_size - out->buf_len, caps,
                                  src->accuracy_caps);

    const log_field_t fields[] = {
        log_str("path", out->path),
        log_u64("source_id", src->id),
        log_u64("files_opened", src->files_opened),
    };
    port_log_write(r->log, LOG_LEVEL_INFO, LOG_TAG, "recording", fields,
                   sizeof(fields) / sizeof(fields[0]));
    return true;
}

// One row at the buffer's end. False when it does not fit.
static bool put_row(recorder_source_t *src, const recorder_event_t *ev, uint64_t t_offset_ms,
                    uint64_t row_wall_ms)
{
    record_file_t *out = &src->out;
    const size_t n = record_row(out->buf + out->buf_len, out->buf_size - out->buf_len, &ev->sample,
                                ev->caps, src->accuracy_caps, t_offset_ms, row_wall_ms);
    if (n == 0u) {
        return false;
    }
    out->buf_len += n;
    out->buf_lines++;
    return true;
}

void recorder_record(recorder_t *r, const recorder_event_t *ev)
{
    recorder_source_t *src = source_by_id(r, ev->source_id);
    if (src == NULL) {
        return;
    }
    record_file_t *out = &src->out;
    const uint64_t now_ms = ev->now_ms;
    record_medium_start_flush_clock(&r->medium, now_ms);

    // The row's own time: when its values were taken, which a slow poll
    // puts a little before the event's.
    uint64_t row_ms = record_sample_time_ms(&ev->sample, ev->caps);
    if (row_ms == 0u || row_ms > now_ms) {
        row_ms = now_ms;
    }
    const uint64_t age_ms = now_ms - row_ms;
    const uint64_t row_wall_ms = (ev->wall_ms > age_ms) ? ev->wall_ms - age_ms : 0u;

    char key[RECORD_KEY_MAX];
    const hal_status_t status = record_medium_key(&r->medium, row_wall_ms, key);
    if (status != HAL_OK) {
        note_status(r, status, now_ms);
        out->lines_dropped++;
        return;
    }

    // A new day, the clock set, or a source claiming other fields: the next
    // file, and the old one's rows on the medium first.
    if (out->file != NULL && (strcmp(key, out->key) != 0 || ev->caps != src->file_caps)) {
        note_status(r, record_file_close(out), now_ms);
    }
    if (out->file == NULL && !open_file(r, src, key, ev->caps, row_ms, now_ms)) {
        out->lines_dropped++;
        return;
    }

    const uint64_t t_offset_ms = (row_ms >= src->first_row_ms) ? row_ms - src->first_row_ms : 0u;
    if (put_row(src, ev, t_offset_ms, row_wall_ms)) {
        return;
    }
    // The buffer is full: on to the file, without the flush, and again.
    const hal_status_t appended = record_file_append(out);
    note_status(r, appended, now_ms);
    if (appended != HAL_OK || !put_row(src, ev, t_offset_ms, row_wall_ms)) {
        out->lines_dropped++;
    }
}

void recorder_flush(recorder_t *r, uint64_t now_ms)
{
    for (size_t i = 0u; i < r->count; ++i) {
        note_status(r, record_file_flush(&r->sources[i].out), now_ms);
    }
    record_medium_flushed(&r->medium, now_ms);
}

void recorder_tick(recorder_t *r, uint64_t now_ms)
{
    if (record_medium_flush_due(&r->medium, now_ms)) {
        recorder_flush(r, now_ms);
    }
}

void recorder_close(recorder_t *r, uint64_t now_ms)
{
    for (size_t i = 0u; i < r->count; ++i) {
        note_status(r, record_file_close(&r->sources[i].out), now_ms);
    }
    // Another medium may come next, and its undated files are its own.
    r->medium.undated_seq = 0u;
}

uint32_t recorder_rows_written(const recorder_t *r)
{
    uint32_t n = 0u;
    for (size_t i = 0u; i < r->count; ++i) {
        n += r->sources[i].out.lines_written;
    }
    return n;
}

uint32_t recorder_rows_dropped(const recorder_t *r)
{
    uint32_t n = 0u;
    for (size_t i = 0u; i < r->count; ++i) {
        n += r->sources[i].out.lines_dropped;
    }
    return n;
}

uint64_t recorder_bytes_written(const recorder_t *r)
{
    uint64_t n = 0u;
    for (size_t i = 0u; i < r->count; ++i) {
        n += r->sources[i].out.bytes_written;
    }
    return n;
}
