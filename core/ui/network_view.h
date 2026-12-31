// SPDX-License-Identifier: Apache-2.0
//
// What the network's page (ui/screen_network.h) and its tile in the menu say, as text and nothing
// that still needs a decision (docs/adr/0066-the-network-set-up-from-a-phone.md). Two things, each
// by the name that somebody gave it and how it goes with it now:
//
//   the network   the reason why it is not joined, where the device knows one; and the signal
//                 while it is
//   the broker    on USB whether there is a session; on a battery, which has none between two
//                 reports, what came of the last one
//
// or that it is not set up. The menu's tile is about the network alone: what the broker lacks, the
// home screen's bar says. It has the network's name while there is nothing wrong with it, and else
// what is.

#ifndef HAC_CORE_UI_NETWORK_VIEW_H
#define HAC_CORE_UI_NETWORK_VIEW_H

#include <stddef.h>

#include "domain/measurement.h"
#include "domain/network.h"
#include "ui/language.h"

#ifdef __cplusplus
extern "C" {
#endif

// As much of a name as a line of the page can show: an SSID all of it, a host's 253 characters not.
#define NETWORK_VIEW_NAME_MAX 64
#define NETWORK_VIEW_LINE_MAX 96

typedef struct {
    char name[NETWORK_VIEW_NAME_MAX];   // or WORD_NOT_SET_UP
    char state[NETWORK_VIEW_LINE_MAX];  // "Connected · -70 dBm"; "" for one that is not set up
} network_view_part_t;

typedef struct {
    network_view_part_t wifi;
    network_view_part_t broker;
    char in_short[NETWORK_VIEW_LINE_MAX];  // the menu's: the name, or the state's word
} network_view_t;

// `link`: as the reporter has it now (reporter_link()).
void network_view_build(network_view_t *v, const network_facts_t *facts, link_status_t link,
                        const language_t *language);

// What a phone's camera joins the device's own network by, "WIFI:T:WPA;S:<name>;P:<password>;;",
// into `dst`; cut short if `cap` is too small. For names without a character that would have to be
// marked in it: the device gives it letters, digits and a hyphen.
void network_view_join_text(char *dst, size_t cap, const network_setup_t *setup);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_UI_NETWORK_VIEW_H
