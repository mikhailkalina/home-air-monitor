// SPDX-License-Identifier: Apache-2.0

#include "ui/diagnostics_view.h"

#include <math.h>
#include <string.h>

#include "text/text_append.h"
#include "ui/language.h"
#include "ui/view_model.h"

// --- text, without stdio ---------------------------------------------------------

// Appends `src` to `dst`, which holds `len` characters, never past `cap`;
// keeps it terminated. Returns the new length.
static size_t append(char *dst, size_t cap, size_t len, const char *src)
{
    if (cap == 0u) {
        return 0u;
    }
    while (*src != '\0' && len + 1u < cap) {
        dst[len++] = *src++;
    }
    dst[len] = '\0';
    return len;
}

// "0" to "999", then "999+".
static void count_text(char *dst, size_t cap, uint32_t n)
{
    const bool more = n > DIAG_COUNT_SHOWN_MAX;
    uint32_t v = more ? DIAG_COUNT_SHOWN_MAX : n;
    char digits[4];
    size_t d = 0u;
    do {
        digits[d++] = (char)('0' + (int)(v % 10u));
        v /= 10u;
    } while (v != 0u && d < sizeof(digits));
    size_t len = 0u;
    dst[0] = '\0';
    while (d > 0u && len + 1u < cap) {
        dst[len++] = digits[--d];
    }
    dst[len] = '\0';
    if (more) {
        (void)append(dst, cap, len, "+");
    }
}

// --- sources -------------------------------------------------------------------------

const char *diag_view_source_state(diag_source_state_t state)
{
    switch (state) {
        case DIAG_SOURCE_RUNNING:
            return "running";
        case DIAG_SOURCE_FAILING:
            return "failing";
        case DIAG_SOURCE_RESTARTING:
            return "restarting";
        case DIAG_SOURCE_STARTING:
            break;
    }
    return "starting";
}

static const char *name_or_unknown(const char *name)
{
    return (name != NULL) ? name : "?";
}

static void build_slot(diag_slot_view_t *out, const diag_source_t *source)
{
    (void)append(out->name, sizeof(out->name), 0u, name_or_unknown(source->name));
    out->state = diag_view_source_state(source->state);
    out->trouble = source->state == DIAG_SOURCE_FAILING || source->state == DIAG_SOURCE_RESTARTING;
    count_text(out->failures, sizeof(out->failures), source->failures);
    count_text(out->restarts, sizeof(out->restarts), source->restarts);
}

// The name of the source with this id, NULL when none of them has it.
static const char *name_of(const diag_facts_t *f, uint8_t id)
{
    for (size_t i = 0u; i < f->source_count && i < DIAG_MAX_SLOTS; ++i) {
        if (f->sources[i].id == id) {
            return name_or_unknown(f->sources[i].name);
        }
    }
    return NULL;
}

// The name of the source that produced `m`, "" when none of them did.
static const char *source_name(const diag_facts_t *f, const measurement_f32_t *m)
{
    const char *name = (m->status == VAL_UNAVAILABLE) ? NULL : name_of(f, m->source_id);
    return (name != NULL) ? name : "";
}

// --- readings ------------------------------------------------------------------------

// The home screen's words for a status (view_model.h): the number's own
// place shows the number there; here the word.
static const char *status_word(value_status_t status)
{
    switch (status) {
        case VAL_OK:
            return "ok";
        case VAL_WARMUP:
            return "warm";
        case VAL_STALE:
            return "stale";
        case VAL_ERROR:
            return "ERR";
        case VAL_UNAVAILABLE:
            break;
    }
    return "n/a";
}

// How the number goes on between two readings of its source.
static void follow_note(char *dst, size_t cap, const diag_facts_t *f,
                        const measurement_follow_t *follow)
{
    const char *words = "-";
    const char *other = name_or_unknown(name_of(f, follow->source_id));
    switch (follow->how) {
        case FOLLOW_WAITS:
            words = "waits for ";
            break;
        case FOLLOW_MOVED:
            words = "follows ";
            break;
        case FOLLOW_MEASURED:
            words = "as measured";
            other = "";
            break;
        case FOLLOW_NONE:
            other = "";
            break;
    }
    (void)append(dst, cap, append(dst, cap, 0u, words), other);
}

// In English in every language (docs/adr/0061-ten-languages.md); the VOC index has no line.
static const char *const k_labels[QUANTITY_COUNT] = {
    [QUANTITY_TEMPERATURE] = "Temperature",
    [QUANTITY_HUMIDITY] = "Humidity",
    [QUANTITY_PRESSURE] = "Pressure",
    [QUANTITY_CO2] = "CO2",
    [QUANTITY_IAQ] = "IAQ",
    [QUANTITY_GAS_RESISTANCE] = "Gas",
};

static void build_field(diag_view_t *v, vm_field_t field, const diag_facts_t *f)
{
    diag_field_view_t *out = &v->fields[field];
    const quantity_t quantity = view_model_quantity(field, &f->reading->air);
    const measurement_f32_t *m = &f->reading->air.by_quantity[quantity];
    out->label = k_labels[quantity];
    out->status = status_word(m->status);
    if (m->accuracy != ACC_NOT_REPORTED) {
        (void)append(out->note, sizeof(out->note), 0u, measurement_accuracy_name(m->accuracy));
    } else {
        follow_note(out->note, sizeof(out->note), f, &f->follows[quantity]);
    }
    (void)append(out->source, sizeof(out->source), 0u, source_name(f, m));
    out->trouble = m->status == VAL_ERROR || (m->status == VAL_OK && measurement_low_accuracy(m));
}

// --- the rest ----------------------------------------------------------------------

static const char *recorder_word(diag_recorder_state_t state)
{
    switch (state) {
        case DIAG_RECORDER_WAITING:
            return "waiting";
        case DIAG_RECORDER_ON:
            return "recording";
        case DIAG_RECORDER_NO_MEDIUM:
            return "no card";
        case DIAG_RECORDER_FULL:
            return "full";
        case DIAG_RECORDER_FAILED:
            return "failed";
        case DIAG_RECORDER_NONE:
            break;
    }
    return "off";
}

static const char *card_word(diag_card_state_t state, diag_recorder_state_t recorder)
{
    switch (state) {
        case DIAG_CARD_NO_FAT:
            return "no FAT";
        case DIAG_CARD_EJECTED:
            return "ejected";
        case DIAG_CARD_LENT:
            return "USB disk";
        case DIAG_CARD_AS_RECORDED:
            break;
    }
    return recorder_word(recorder);
}

#define MB_PER_GB 1024u
#define GB_IN_TENTHS_MAX_MB (100u * MB_PER_GB)

// "980 MB", "14.4 GB", "119 GB", as a PC counts them.
static size_t append_size(char *dst, size_t cap, size_t len, uint32_t mb)
{
    if (mb < MB_PER_GB) {
        len = text_append_u64(dst, cap, len, mb, 1u);
        return text_append_str(dst, cap, len, " MB");
    }
    if (mb < GB_IN_TENTHS_MAX_MB) {
        const uint64_t tenths = ((uint64_t)mb * 10u + MB_PER_GB / 2u) / MB_PER_GB;
        len = text_append_u64(dst, cap, len, tenths / 10u, 1u);
        len = text_append_char(dst, cap, len, '.');
        len = text_append_u64(dst, cap, len, tenths % 10u, 1u);
    } else {
        len = text_append_u64(dst, cap, len, ((uint64_t)mb + MB_PER_GB / 2u) / MB_PER_GB, 1u);
    }
    return text_append_str(dst, cap, len, " GB");
}

static void build_card(diag_view_t *v, diag_recorder_state_t recorder, const diag_card_t *card)
{
    v->card_state = card_word(card->state, recorder);
    v->card_trouble = card->state != DIAG_CARD_AS_RECORDED || recorder == DIAG_RECORDER_NO_MEDIUM ||
                      recorder == DIAG_RECORDER_FULL || recorder == DIAG_RECORDER_FAILED;
    if (card->type == NULL) {
        return;
    }
    size_t len = text_append_str(v->card_size, sizeof(v->card_size), 0u, card->type);
    len = text_append_char(v->card_size, sizeof(v->card_size), len, ' ');
    (void)append_size(v->card_size, sizeof(v->card_size), len, card->capacity_mb);
    if (card->free_known) {
        len = append_size(v->card_free, sizeof(v->card_free), 0u, card->free_mb);
        (void)text_append_str(v->card_free, sizeof(v->card_free), len, " free");
    }
}

// --- the devices beside the sensors --------------------------------------------------

const char *diag_view_device_state(diag_device_state_t state)
{
    switch (state) {
        case DIAG_DEVICE_STARTING:
            return "starting";
        case DIAG_DEVICE_RUNNING:
            return "running";
        case DIAG_DEVICE_ASLEEP:
            return "asleep";
        case DIAG_DEVICE_MISSING:
            return "missing";
        case DIAG_DEVICE_NO_TIME:
            return "no time";
        case DIAG_DEVICE_NONE:
            break;
    }
    return NULL;
}

// The next device's line, or NULL when there is no room: never past
// DIAG_DEVICE_COUNT.
static diag_device_view_t *add_device(diag_view_t *v, const char *name, diag_device_state_t state,
                                      uint32_t failures)
{
    const char *word = diag_view_device_state(state);
    if (word == NULL || v->device_count >= DIAG_DEVICE_COUNT) {
        return NULL;
    }
    diag_device_view_t *d = &v->devices[v->device_count++];
    d->name = name;
    d->state = word;
    d->trouble = state == DIAG_DEVICE_MISSING || state == DIAG_DEVICE_NO_TIME;
    count_text(d->failures, sizeof(d->failures), failures);
    return d;
}

// "at 0x5D".
static void address_detail(char *dst, size_t cap, uint8_t address)
{
    static const char hex[] = "0123456789ABCDEF";
    size_t len = text_append_str(dst, cap, 0u, "at 0x");
    len = text_append_char(dst, cap, len, hex[(address >> 4) & 0x0Fu]);
    (void)text_append_char(dst, cap, len, hex[address & 0x0Fu]);
}

// "drift -20.8 ppm", "drift 3.1 ppm", "drift -150 ppm", "drift -999 ppm";
// "drift -" before it is known (DIAG_DRIFT_TENTHS_MAX_PPM). No sign for a
// clock that gains: "+" would not fit the column beside 99.9.
static void drift_detail(char *dst, size_t cap, const diag_rtc_t *rtc)
{
    size_t len = text_append_str(dst, cap, 0u, "drift ");
    const float ppm = rtc->drift_ppm;
    if (!rtc->drift_known || !text_fixed_representable((double)ppm, 1u)) {
        (void)text_append_str(dst, cap, len, "-");
        return;
    }
    // Decided on the tenths it would show, so 99.96 reads "100", not "100.0".
    const bool tenths = fabsf(ppm) < DIAG_DRIFT_TENTHS_MAX_PPM + 0.05f;
    float shown = ppm;
    if (fabsf(shown) > DIAG_DRIFT_WHOLE_MAX_PPM) {
        shown = (shown < 0.0f) ? -DIAG_DRIFT_WHOLE_MAX_PPM : DIAG_DRIFT_WHOLE_MAX_PPM;
    }
    const unsigned decimals = tenths ? 1u : 0u;
    if (fabsf(shown) < (tenths ? 0.05f : 0.5f)) {
        shown = 0.0f;  // never "-0.0"
    }
    len = text_append_fixed(dst, cap, len, (double)shown, decimals);
    (void)text_append_str(dst, cap, len, " ppm");
}

static void build_devices(diag_view_t *v, const diag_facts_t *f)
{
    diag_device_view_t *touch = add_device(v, "touch", f->touch.state, f->touch.failures);
    if (touch != NULL && f->touch.address != 0u) {
        address_detail(touch->detail, sizeof(touch->detail), f->touch.address);
    }
    diag_device_view_t *rtc = add_device(v, "rtc", f->rtc.state, f->rtc.failures);
    if (rtc != NULL) {
        drift_detail(rtc->detail, sizeof(rtc->detail), &f->rtc);
    }
}

// --- the power -----------------------------------------------------------------------

// "74 %", "n/a", "ERR".
static void build_battery_percent(diag_view_t *v, const measurement_f32_t *pct)
{
    if (pct->status == VAL_OK && text_fixed_representable((double)pct->value, 0u)) {
        const size_t len =
            text_append_fixed(v->battery, sizeof(v->battery), 0u, (double)pct->value, 0u);
        (void)text_append_str(v->battery, sizeof(v->battery), len, " %");
    } else {
        (void)text_append_str(v->battery, sizeof(v->battery), 0u,
                              status_word((pct->status == VAL_OK) ? VAL_ERROR : pct->status));
    }
    v->battery_trouble = pct->status == VAL_ERROR;
}

static const char *power_word(power_source_t source)
{
    switch (source) {
        case POWER_SOURCE_USB:
            return "USB";
        case POWER_SOURCE_BATTERY:
            return "battery";
        case POWER_SOURCE_UNKNOWN:
            break;
    }
    return "-";
}

static void build_power(diag_view_t *v, const air_reading_t *r)
{
    v->power = power_word(r->power_source);
    // Not the percentage on USB: the node is the charger's float, no cell's charge
    // (docs/adr/0043). The millivolts still show it.
    if (r->power_source != POWER_SOURCE_USB) {
        build_battery_percent(v, &r->battery_percent);
    }

    const measurement_f32_t *mv = &r->battery_mv;
    if (mv->status == VAL_OK && text_fixed_representable((double)mv->value, 0u)) {
        const size_t len =
            text_append_fixed(v->battery_mv, sizeof(v->battery_mv), 0u, (double)mv->value, 0u);
        (void)text_append_str(v->battery_mv, sizeof(v->battery_mv), len, " mV");
    }
}

// --- the network --------------------------------------------------------------------

static const char *wifi_word(net_state_t state)
{
    switch (state) {
        case NET_UP:
            return "up";
        case NET_CONNECTING:
            return "joining";  // "connecting" does not fit the column
        case NET_FAILED:
            return "failed";
        case NET_DOWN:
            break;
    }
    return "off";
}

// The name as the port gives it, every octet outside printable ASCII -- which
// the fonts do not cover -- as '?'.
static void printable(char *dst, size_t cap, const char *src)
{
    size_t n = 0u;
    for (; src[n] != '\0' && n + 1u < cap; ++n) {
        const unsigned char c = (unsigned char)src[n];
        dst[n] = (c >= (unsigned char)' ' && c <= (unsigned char)'~') ? (char)c : '?';
    }
    dst[n] = '\0';
}

static void address_text(char *dst, size_t cap, const uint8_t ip[PORT_NET_IPV4_LEN])
{
    size_t len = 0u;
    for (size_t i = 0u; i < PORT_NET_IPV4_LEN; ++i) {
        if (i > 0u) {
            len = text_append_char(dst, cap, len, '.');
        }
        len = text_append_u64(dst, cap, len, ip[i], 1u);
    }
}

// "sent 412", "sent 12k", "sent 999k+" (DIAG_SENT_EXACT_MAX).
static void sent_text(char *dst, size_t cap, uint32_t n)
{
    size_t len = text_append_str(dst, cap, 0u, "sent ");
    if (n <= DIAG_SENT_EXACT_MAX) {
        (void)text_append_u64(dst, cap, len, n, 1u);
        return;
    }
    const uint32_t thousands = n / DIAG_SENT_PER_THOUSAND;
    len = text_append_u64(
        dst, cap, len, (thousands > DIAG_SENT_THOUSANDS_MAX) ? DIAG_SENT_THOUSANDS_MAX : thousands,
        1u);
    (void)text_append_str(dst, cap, len, (thousands > DIAG_SENT_THOUSANDS_MAX) ? "k+" : "k");
}

// When the last state message went, in local time.
static void last_text(char *dst, size_t cap, const diag_facts_t *f)
{
    const diag_network_t *n = &f->network;
    const size_t len = text_append_str(dst, cap, 0u, "last ");
    if (!n->published) {
        (void)text_append_str(dst, cap, len, "-");
        return;
    }
    const uint64_t wall = f->reading->wall_time_ms;
    const uint64_t age = f->now_ms - n->last_published_ms;
    if (wall == 0u || f->zone == NULL || f->now_ms < n->last_published_ms || age > wall) {
        (void)text_append_str(dst, cap, len, "--:--");  // no local time to give
        return;
    }
    char when[VM_UPDATED_TEXT_MAX];
    view_model_local_time_text(when, sizeof(when), wall - age, wall, f->zone,
                               &languages[LANGUAGE_ENGLISH]);
    (void)text_append_str(dst, cap, len, when);
}

static void build_network(diag_view_t *v, const diag_facts_t *f)
{
    const diag_network_t *n = &f->network;
    v->network_present = n->present;
    if (!v->network_present) {
        v->wifi_state = "off";
        v->broker_state = "off";
        return;
    }
    if (n->has_net) {
        v->wifi_state = wifi_word(n->net);
        v->wifi_trouble = n->net != NET_UP;
        printable(v->ssid, sizeof(v->ssid), n->net_info.ssid);
        if (n->net == NET_UP) {
            size_t len = text_append_i64(v->rssi, sizeof(v->rssi), 0u, n->rssi_dbm);
            (void)text_append_str(v->rssi, sizeof(v->rssi), len, " dBm");
            if (port_net_ipv4_set(n->net_info.ipv4)) {
                address_text(v->address, sizeof(v->address), n->net_info.ipv4);
            }
        }
    } else {
        v->wifi_state = "-";  // no network to watch: the reporter takes the link as up
    }
    v->broker_state = n->session ? "online" : "offline";
    v->broker_trouble = !n->session;
    sent_text(v->sent, sizeof(v->sent), n->state_messages);
    char count[DIAG_COUNT_TEXT_MAX];
    count_text(count, sizeof(count), n->refusals);
    const size_t len = text_append_str(v->refused, sizeof(v->refused), 0u, "refused ");
    (void)text_append_str(v->refused, sizeof(v->refused), len, count);
    v->refused_trouble = n->refusals > 0u;
    last_text(v->last, sizeof(v->last), f);
}

void diag_view_build(diag_view_t *v, const diag_facts_t *facts)
{
    memset(v, 0, sizeof(*v));
    const air_reading_t *r = facts->reading;

    for (size_t i = 0u; i < facts->source_count && i < DIAG_MAX_SLOTS; ++i) {
        build_slot(&v->slots[i], &facts->sources[i]);
        v->slot_count++;
    }
    build_devices(v, facts);

    for (unsigned i = 0u; i < (unsigned)VM_FIELD_COUNT; ++i) {
        build_field(v, (vm_field_t)i, facts);
    }

    v->clock_set = r->wall_time_ms != 0u;
    v->clock_source = v->clock_set ? facts->clock_source : NULL;

    build_card(v, facts->recorder, &facts->card);
    build_power(v, r);
    build_network(v, facts);
}

static bool same_text(const char *a, const char *b)
{
    if (a == NULL || b == NULL) {
        return a == b;
    }
    return strcmp(a, b) == 0;
}

bool diag_view_equal(const diag_view_t *a, const diag_view_t *b)
{
    if (a->slot_count != b->slot_count || a->clock_set != b->clock_set ||
        !same_text(a->clock_source, b->clock_source) || !same_text(a->card_state, b->card_state) ||
        a->card_trouble != b->card_trouble || !same_text(a->card_size, b->card_size) ||
        !same_text(a->card_free, b->card_free)) {
        return false;
    }
    if (a->network_present != b->network_present || !same_text(a->ssid, b->ssid) ||
        !same_text(a->wifi_state, b->wifi_state) || a->wifi_trouble != b->wifi_trouble ||
        !same_text(a->rssi, b->rssi) || !same_text(a->address, b->address) ||
        !same_text(a->broker_state, b->broker_state) || a->broker_trouble != b->broker_trouble ||
        !same_text(a->sent, b->sent) || !same_text(a->last, b->last) ||
        !same_text(a->refused, b->refused) || a->refused_trouble != b->refused_trouble) {
        return false;
    }
    if (!same_text(a->power, b->power) || !same_text(a->battery, b->battery) ||
        a->battery_trouble != b->battery_trouble || !same_text(a->battery_mv, b->battery_mv)) {
        return false;
    }
    if (a->device_count != b->device_count) {
        return false;
    }
    for (size_t i = 0u; i < a->device_count; ++i) {
        const diag_device_view_t *x = &a->devices[i];
        const diag_device_view_t *y = &b->devices[i];
        if (x->trouble != y->trouble || !same_text(x->name, y->name) ||
            !same_text(x->state, y->state) || !same_text(x->failures, y->failures) ||
            !same_text(x->detail, y->detail)) {
            return false;
        }
    }
    for (size_t i = 0u; i < a->slot_count; ++i) {
        const diag_slot_view_t *x = &a->slots[i];
        const diag_slot_view_t *y = &b->slots[i];
        if (x->trouble != y->trouble || !same_text(x->name, y->name) ||
            !same_text(x->state, y->state) || !same_text(x->failures, y->failures) ||
            !same_text(x->restarts, y->restarts)) {
            return false;
        }
    }
    for (size_t i = 0u; i < VM_FIELD_COUNT; ++i) {
        const diag_field_view_t *x = &a->fields[i];
        const diag_field_view_t *y = &b->fields[i];
        if (x->trouble != y->trouble || !same_text(x->label, y->label) ||
            !same_text(x->status, y->status) || !same_text(x->note, y->note) ||
            !same_text(x->source, y->source)) {
            return false;
        }
    }
    return true;
}
