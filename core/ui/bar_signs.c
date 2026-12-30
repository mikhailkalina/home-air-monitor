// SPDX-License-Identifier: Apache-2.0

#include "ui/bar_signs.h"

#include <stdint.h>

#include "ui/fonts/font_roboto.h"
#include "ui/gfx.h"
#include "ui/home_icons.h"
#include "ui/ink.h"

// In the battery's icon, whose contact at the right end has no room for digits.
#define BATTERY_SHELL_W 69

#define BARS_WITHIN_THE_BOLT 2u  // home_icons.charge_with_bolt's

static void draw_icon(framebuffer_t *fb, int32_t x, const icon_t *icon, uint8_t gray)
{
    icon_draw(fb, x, BAR_SIGNS_MIDDLE, icon, gray);
}

// The percentage, or what stands in its place.
static void draw_charge(framebuffer_t *fb, const vm_battery_t *battery)
{
    const int32_t x = BAR_SIGNS_BATTERY_X;
    if (battery->on_usb) {
        draw_icon(fb, x, &home_icons.bolt, INK_PRIMARY);
        return;
    }
    if (battery->percent[0] == '\0') {
        draw_icon(fb, x, &home_icons.no_charge, INK_PRIMARY);
        return;
    }
    const font_t *font = &font_roboto_percent_28;
    const int32_t room = BATTERY_SHELL_W - gfx_measure_text(font, battery->percent);
    const int32_t baseline = BAR_SIGNS_MIDDLE + (int32_t)font->cap_height / 2;
    (void)gfx_draw_text(fb, x + (room + 1) / 2, baseline, font, battery->percent,
                        ink_in(fb, INK_PRIMARY));
}

// What is said over the bars is black where the battery is empty and white where it is full; the
// bolt is black alone where they end within it.
static void draw_battery(framebuffer_t *fb, const vm_battery_t *battery)
{
    const int32_t x = BAR_SIGNS_BATTERY_X;
    const icon_t *full = &home_icons.charge[battery->bars];
    draw_icon(fb, x, &home_icons.battery, INK_PRIMARY);
    if (battery->on_usb && battery->bars == BARS_WITHIN_THE_BOLT) {
        draw_icon(fb, x, &home_icons.charge_with_bolt, INK_PRIMARY);
        return;
    }
    draw_charge(fb, battery);
    gfx_swap_1bpp(fb, x, BAR_SIGNS_MIDDLE - (int32_t)full->height / 2, full->bits, full->width,
                  full->height, ink_in(fb, INK_PRIMARY), ink_in(fb, INK_BACKGROUND));
}

// All of an icon as if it were off, and over it what of it there is, or a line that crosses it out.
static void draw_sign(framebuffer_t *fb, int32_t x, const icon_t *whole, const icon_t *now)
{
    draw_icon(fb, x, whole, INK_HOME_FAINT);
    draw_icon(fb, x, now, INK_PRIMARY);
}

void bar_signs_draw_card(framebuffer_t *fb, int32_t x, int32_t middle, card_status_t card)
{
    icon_draw(fb, x, middle, &home_icons.card, INK_HOME_FAINT);
    icon_draw(fb, x, middle, &home_icons.card_now[card], INK_PRIMARY);
}

void bar_signs_draw(framebuffer_t *fb, const vm_signs_t *signs)
{
    const home_icons_t *icon = &home_icons;
    draw_icon(fb, BAR_SIGNS_USB_X, &icon->usb[signs->usb], INK_PRIMARY);
    bar_signs_draw_card(fb, BAR_SIGNS_CARD_X, BAR_SIGNS_MIDDLE, signs->card);
    draw_sign(fb, BAR_SIGNS_TOUCH_X, &icon->touch[TOUCH_WORKS], &icon->touch[signs->touch]);
    draw_sign(fb, BAR_SIGNS_BROKER_X, &icon->cloud, &icon->broker[signs->broker]);
    draw_sign(fb, BAR_SIGNS_WIFI_X, &icon->wifi[VM_WIFI_STRONG], &icon->wifi[signs->wifi]);
    draw_battery(fb, &signs->battery);
}
