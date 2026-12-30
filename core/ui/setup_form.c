// SPDX-License-Identifier: Apache-2.0

#include "ui/setup_form.h"

#include "text/text_append.h"

// No script and nothing from elsewhere: the phone has no other network now.
#define HEAD                                                                                 \
    "<!DOCTYPE html><html><head><meta charset=\"utf-8\">"                                    \
    "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"                \
    "<title>Home Air Monitor</title><style>"                                                 \
    "body{font:17px/1.4 system-ui,sans-serif;max-width:26em;margin:0 auto;padding:1em;"      \
    "color:#111;background:#fff}h1{font-size:1.4em}h2{font-size:1.1em;margin:1.6em 0 0}"     \
    "label{display:block;margin-top:1em}label::first-letter{text-transform:uppercase}"       \
    "input,button{display:block;box-sizing:border-box;width:100%;font:inherit;padding:.6em;" \
    "margin-top:.3em;border:1px solid #777;border-radius:.4em;background:#fff;color:#111}"   \
    "button{margin-top:1.6em;background:#111;color:#fff}p{margin:.3em 0;color:#555}"         \
    ".fault{color:#b00020}</style></head><body><h1>"
#define TAIL "</body></html>"

// Nothing that is typed is to be corrected or remembered by the phone. The passwords are seen: a
// wrong letter is found only once the device has restarted.
#define INPUT_BEGINS                                                                         \
    "<input type=\"text\" autocomplete=\"off\" autocapitalize=\"none\" autocorrect=\"off\" " \
    "spellcheck=\"false\" name=\""

typedef struct {
    char *dst;
    size_t cap;
    size_t len;
    const language_t *language;
} page_t;

static void put(page_t *p, const char *html)
{
    p->len = text_append_str(p->dst, p->cap, p->len, html);
}

// What somebody else has written, as text and nothing else.
static void put_text(page_t *p, const char *text)
{
    for (; *text != '\0'; ++text) {
        switch (*text) {
            case '&':
                put(p, "&amp;");
                break;
            case '<':
                put(p, "&lt;");
                break;
            case '>':
                put(p, "&gt;");
                break;
            case '"':
                put(p, "&quot;");
                break;
            default:
                p->len = text_append_char(p->dst, p->cap, p->len, *text);
                break;
        }
    }
}

static void put_word(page_t *p, word_t word)
{
    put_text(p, p->language->words[word]);
}

static void put_paragraph(page_t *p, const char *begins, word_t word)
{
    put(p, begins);
    put_word(p, word);
    put(p, "</p>");
}

static void put_heading(page_t *p, const char *text)
{
    put(p, "<h2>");
    put_text(p, text);
    put(p, "</h2>");
}

typedef struct {
    word_t label;
    const char *name;
    const char *max_length;  // the longest that there is, in characters of one byte
    const char *value;
    word_t hint;  // WORD_COUNT for none
} field_t;

static void put_field(page_t *p, const field_t *f, bool wrong, word_t why)
{
    put(p, "<label>");
    put_word(p, f->label);
    put(p, INPUT_BEGINS);
    put(p, f->name);
    put(p, "\" maxlength=\"");
    put(p, f->max_length);
    put(p, "\" value=\"");
    put_text(p, f->value);
    put(p, "\"></label>");
    if (f->hint != WORD_COUNT) {
        put_paragraph(p, "<p>", f->hint);
    }
    if (wrong) {
        put_paragraph(p, "<p class=\"fault\">", why);
    }
}

static page_t page_of(char *dst, size_t cap, const char *device, const language_t *language)
{
    page_t p = {.dst = dst, .cap = cap, .language = language};
    put(&p, HEAD);
    put_text(&p, device);
    put(&p, "</h1>");
    return p;
}

size_t setup_form_render(char *dst, size_t cap, const setup_form_t *form,
                         const language_t *language)
{
    page_t p = page_of(dst, cap, form->device, language);
    const word_t kept = form->password_kept ? WORD_FORM_KEEPS_PASSWORD : WORD_COUNT;
    const word_t broker_kept = form->broker_password_kept ? WORD_FORM_KEEPS_PASSWORD : WORD_COUNT;
    if (form->fault == SETUP_FAULT_NOT_KEPT) {
        put_paragraph(&p, "<p class=\"fault\">", WORD_FAULT_NOT_KEPT);
    }
    put(&p, "<form method=\"post\" action=\"/\">");
    put_heading(&p, "Wi-Fi");
    put_field(&p, &(field_t){WORD_FORM_NETWORK, SETUP_FORM_SSID, "32", form->ssid, WORD_COUNT},
              form->fault == SETUP_FAULT_NETWORK, WORD_FAULT_NETWORK);
    put_field(&p, &(field_t){WORD_PASSWORD, SETUP_FORM_PASSWORD, "64", "", kept},
              form->fault == SETUP_FAULT_PASSWORD, WORD_FAULT_PASSWORD);
    put_heading(&p, language->words[WORD_FORM_BROKER]);
    put_field(
        &p,
        &(field_t){WORD_FORM_ADDRESS, SETUP_FORM_BROKER, "259", form->broker, WORD_FORM_NO_BROKER},
        form->fault == SETUP_FAULT_BROKER, WORD_FAULT_BROKER);
    put_field(&p, &(field_t){WORD_FORM_USER, SETUP_FORM_USER, "64", form->user, WORD_COUNT},
              form->fault == SETUP_FAULT_USER, WORD_FAULT_USER);
    put_field(&p, &(field_t){WORD_PASSWORD, SETUP_FORM_BROKER_PASSWORD, "64", "", broker_kept},
              false, WORD_COUNT);
    put(&p, "<button>");
    put_word(&p, WORD_FORM_SAVE);
    put(&p, "</button></form>" TAIL);
    return p.len;
}

size_t setup_form_render_kept(char *dst, size_t cap, const char *device, const language_t *language)
{
    page_t p = page_of(dst, cap, device, language);
    put_paragraph(&p, "<p>", WORD_FORM_KEPT);
    put_paragraph(&p, "<p>", WORD_FORM_WHAT_CAME);
    put(&p, TAIL);
    return p.len;
}
