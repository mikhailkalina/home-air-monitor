// SPDX-License-Identifier: Apache-2.0
//
// What a phone shows that has joined the device to set its network up
// (docs/adr/0066-the-network-set-up-from-a-phone.md): one page with a form, in HTML, in the
// language of the device's screens, and the page after it. What comes back is
// application/x-www-form-urlencoded under the names below; whether it can be used, and what an
// empty password means, is its reader's.
//
// **A password that is kept is never written here**: the form only says that there is one.

#ifndef HAC_CORE_UI_SETUP_FORM_H
#define HAC_CORE_UI_SETUP_FORM_H

#include <stdbool.h>
#include <stddef.h>

#include "ui/language.h"

#ifdef __cplusplus
extern "C" {
#endif

// The fields, by the names that they come back under.
#define SETUP_FORM_SSID "ssid"
#define SETUP_FORM_PASSWORD "password"
#define SETUP_FORM_BROKER "broker"
#define SETUP_FORM_USER "user"
#define SETUP_FORM_BROKER_PASSWORD "broker_password"

// What was wrong with what came back the last time, said beside its field.
typedef enum {
    SETUP_FAULT_NONE = 0,
    SETUP_FAULT_NETWORK,   // no name, or too long
    SETUP_FAULT_PASSWORD,  // one that no Wi-Fi has
    SETUP_FAULT_BROKER,    // no address
    SETUP_FAULT_USER,      // a password without a user, or either too long
    SETUP_FAULT_NOT_KEPT,  // nothing: the device could not keep it
    SETUP_FAULT_COUNT,
} setup_fault_t;

typedef struct {
    const char *device;  // its name, as the phone sees it
    // As they are kept, or as they were typed the last time; "" for none.
    const char *ssid;
    const char *broker;  // "<host>[:<port>]"
    const char *user;
    // Whether an empty password leaves one in force, if the rest stays as it is.
    bool password_kept;
    bool broker_password_kept;
    setup_fault_t fault;
} setup_form_t;

// Enough for either page in any language, with the longest names.
#define SETUP_FORM_PAGE_MAX 8192u

// The form, and the page that says that what it brought is kept, into `dst`, terminated. Return
// the length, or `cap` for a page that does not fit.
size_t setup_form_render(char *dst, size_t cap, const setup_form_t *form,
                         const language_t *language);
size_t setup_form_render_kept(char *dst, size_t cap, const char *device,
                              const language_t *language);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_UI_SETUP_FORM_H
