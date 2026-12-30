// SPDX-License-Identifier: Apache-2.0
//
// The simulated device's card (--record <dir>): a directory that the recorder writes to, and what
// the screens say of it (docs/adr/0064-the-card-on-the-screen.md), as the board's card's task has
// it. Its sizes are made up. Without --record there is no card.
//
//   --card-script "<t_s>:out;<t_s>:in;..."
//
// at t_s seconds (platform/host/host_script.h) the card is as the word says: `in`, there and with
// room; `low`, with little; `full`, and nothing more goes onto it; `unreadable`; `out`, taken out
// while it is in use; `lent`, a disk of a PC's until the next one. A card that somebody has ejected
// on its page is not looked at again until somebody asks for that.
//
// Nothing here takes the minute that the board needs to notice a card.

#ifndef HAC_APPS_SIMULATOR_SIM_CARD_H
#define HAC_APPS_SIMULATOR_SIM_CARD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "adp_files_dir.h"
#include "domain/card.h"
#include "domain/civil_time.h"
#include "domain/measurement.h"
#include "host_script.h"
#include "port_log.h"
#include "recording/recorder.h"
#include "sim_args.h"
#include "sim_sensors.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SIM_CARD_MAX_EVENTS 32u

typedef struct {
    bool fitted;  // --record was given
    const char *root;
    adp_files_dir_t dir;
    card_facts_t facts;
    size_t slot;       // what the script last put into it
    card_status_t is;  // the last one printed
    bool said;

    host_script_event_t events[SIM_CARD_MAX_EVENTS];
    size_t event_count;
    size_t next_event;
    uint64_t work_done_ms;  // what somebody asked for at the screen
    uint64_t next_count_ms;

    bool suspended;  // the recorder goes on from `kept`
    recorder_kept_t kept;
    uint32_t rows;  // before the last sleep
    uint32_t rows_dropped;
    uint64_t bytes;
} sim_card_t;

// Reads `args`; false, having said why, when it cannot.
bool sim_card_start(sim_card_t *c, const sim_args_t *args);

// The recorder over it, in the chip's RAM: at every boot. Each source under the tag the board
// records it by, so the files are named and laid out as on the board's card.
void sim_card_set_up(sim_card_t *c, recorder_t *r, const sim_sensors_rig_t *rig,
                     const port_log_t *log, const time_zone_t *zone);

// Before the chip is off.
void sim_card_suspend(sim_card_t *c, recorder_t *r, uint64_t now_ms);

// What the script, somebody at the screen and the passing minute bring by `now_ms`.
void sim_card_at(sim_card_t *c, recorder_t *r, uint64_t now_ms);

// When the next of the first two is due; UINT64_MAX for never.
uint64_t sim_card_next_ms(const sim_card_t *c);

// Somebody asks for `work` on the card's page.
void sim_card_ask(sim_card_t *c, card_work_t work, uint64_t now_ms);

// A [card] line when what the home screen's sign says is another than at the last call.
void sim_card_say(sim_card_t *c, const recorder_t *r, uint64_t now_ms);

// How much was recorded. `r` is NULL if the chip is off.
void sim_card_end(sim_card_t *c, recorder_t *r, uint64_t now_ms);

#ifdef __cplusplus
}
#endif

#endif  // HAC_APPS_SIMULATOR_SIM_CARD_H
