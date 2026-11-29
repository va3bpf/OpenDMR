/*
 * Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM
 *
 * Redistribution and use in source and binary forms, with or without modification, are permitted provided that the
 * following conditions are met:
 *
 * 1. Redistributions of source code must retain the above copyright notice, this list of conditions and the following
 *    disclaimer.
 *
 * 2. Redistributions in binary form must reproduce the above copyright notice, this list of conditions and the following
 *    disclaimer in the documentation and/or other materials provided with the distribution.
 *
 * 3. Neither the name of the copyright holder nor the names of its contributors may be used to endorse or promote
 *    products derived from this software without specific prior written permission.
 *
 * 4. Use of this source code or binary releases for commercial purposes is strictly forbidden without the written
 *    permission of the copyright holder. This includes, without limitation, incorporation in a commercial product or
 *    incorporation into a product or project which allows commercial use.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDER AND CONTRIBUTORS "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES,
 * INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
 * SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY,
 * WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

/*
 * OpenDMR, screen: the four-function calculator (docs/manual.md). The keypad types, * is the point and # the sign,
 * the arrows are + - x /, OK is =, Back takes one step back and says on the bottom bar what it does now (the same
 * judgement the action uses), long OK is AC and long Back leaves at once. Side keys and the knob do nothing here.
 *
 * The numbers and the rules are calculator_core.c (decimal fixed point); a false return from it is only the error
 * sound, the screen stays. Every visit starts from 0 (enter()).
 */

#include <string.h>

#include "ui.h"
#include "widgets.h"
#include "draw.h"
#include "fonts.h"
#include "sound.h"
#include "text.h"
#include "calculator.h"
#include "calculator_core.h"

#define BIG_WIDTH   208 // the most the big line may take: from x 12 to 220
#define BIG_Y       88  // its top, in the 66 .. 142 entry box
#define EXPR_Y      36  // the small line over it, above the entry box

static calc_t calc;

static void enter(void *arg)
{
    (void)arg;
    calc_reset(&calc); // every visit starts from 0, nothing kept from the last one
}

static bool handle(const ui_event_t *ev)
{
    // the knob and the events from the services bring nothing new to draw
    if (ev->type != UI_EVENT_KEY_PRESS && ev->type != UI_EVENT_KEY_LONG && ev->type != UI_EVENT_KEY_REPEAT &&
        ev->type != UI_EVENT_KEY_RELEASE) {
        return false;
    }
    // a press only says the key went down (a long one sends one first, input.c), a repeat is the key held:
    // the action happens on the release
    if (ev->type == UI_EVENT_KEY_PRESS || ev->type == UI_EVENT_KEY_REPEAT) {
        return false;
    }
    // the release that ends a long press: its action already happened at the UI_EVENT_KEY_LONG, so "12 3 long:OK"
    // does not also count as '=', and "long:Back" does not pop twice
    if (ev->type == UI_EVENT_KEY_RELEASE && ev->long_press) {
        return false;
    }
    // not with a side key held (the sk1+ combinations of the radio), and the PTT stays the radio's
    if (ev->modifiers || ev->key == UI_KEY_PTT) {
        return false;
    }

    if (ev->type == UI_EVENT_KEY_LONG) {
        if (ev->key == UI_KEY_GREEN) {
            calc_ac(&calc); // everything back to 0, the screen stays
            return true;
        }
        if (ev->key == UI_KEY_RED) {
            ui_pop(); // out at once, from any state
        }
        return false; // a long digit or arrow is nothing
    }

    bool ok = true;
    int d = ui_key_digit(ev->key); // the digit key codes are not one range (ui.h), this maps them

    if (d >= 0) {
        ok = calc_digit(&calc, d);
    } else if (ev->key == UI_KEY_STAR) {
        ok = calc_dot(&calc);
    } else if (ev->key == UI_KEY_HASH) {
        ok = calc_sign(&calc);
    } else if (ev->key == UI_KEY_GREEN) {
        ok = calc_eq(&calc);
    } else if (ev->key == UI_KEY_UP) {
        ok = calc_set_op(&calc, '+');
    } else if (ev->key == UI_KEY_DOWN) {
        ok = calc_set_op(&calc, '-');
    } else if (ev->key == UI_KEY_LEFT) {
        ok = calc_set_op(&calc, '*');
    } else if (ev->key == UI_KEY_RIGHT) {
        ok = calc_set_op(&calc, '/');
    } else if (ev->key == UI_KEY_RED) {
        if (!calc_back(&calc)) {
            ui_pop(); // nothing to undo any more: out to the menu
            return false;
        }
    } else {
        return false; // SK1, SK2: not ours (a lone SK1 still toggles the backlight in input.c, no way around it)
    }

    if (!ok) {
        ui_key_beep(SOUND_ERROR);       // not valid here: the error sound only
        return calc_is_error(&calc);    // a failed settle has turned the state into ERROR: that page has to show
    }
    return true;
}

// The bottom bar's right label: the same judgement calc_back() acts on, so the label never promises something
// Back does not do (the plan's 1.2). "AC" and "=" are literals: en.json has no words for them
static const char *back_label(void)
{
    switch (calc_back_kind(&calc)) {
        case CALC_BACK_AC:     return "AC";
        case CALC_BACK_DELETE: return text(TEXT_UI_DELETE);
        case CALC_BACK_CANCEL: return text(TEXT_UI_CANCEL);
        default:               return text(TEXT_UI_BACK);
    }
}

// The operator cross under the entry box; the pending one is accent coloured and underlined, read from the state
// (not kept separately: an error clears the operator and the highlight goes with it). The real multiplication and
// division signs show, the fonts have them (Latin-1); only the minus is the ASCII hyphen (U+2212 is not)
static void draw_legend(void)
{
    static const struct {
        char        op;    // what calc_pending_op() returns
        const char *glyph; // what shows
        int32_t     x, y;
    } legend[4] = {{'+', "+", 120, 167}, {'*', "×", 56, 209}, {'/', "÷", 184, 209}, {'-', "-", 120, 251}};
    char current = calc_pending_op(&calc);

    for (int i = 0; i < 4; i++) {
        bool pending = legend[i].op == current;

        draw_text(legend[i].x, legend[i].y - 16, legend[i].glyph, &font_roboto32_bold, FONT_ALIGN_CENTER,
                  pending ? THEME_COLOUR_ACCENT : THEME_COLOUR_TEXT_LABEL);
        if (pending) {
            draw_fill_rect(legend[i].x - 12, legend[i].y + 16, 24, 2, THEME_COLOUR_ACCENT); // colour and shape
        }
    }
    // no mark in the middle: this radio has no key there, and "=" is the menu key, already on the bottom bar
}

static void draw(void)
{
    char buf[48]; // calc_expression() needs 48: the accumulated value up to 18 characters, then " + " and the entry
    status_bar_data_t bar = {0};

    bar.state = STATUS_BAR_IDLE;
    bar.item1 = "CALC";
    status_bar_draw(&bar); // ui.c has cleared the screen with the background colour already

    // the pending expression over the entry box: "12 +" while it waits, "12 + 3" once digits come, the * and /
    // of the core shown as the real × and ÷ (one byte goes two, and an expression holds one operator)
    const char *expr = calc_expression(&calc, buf, sizeof(buf));

    if (expr[0]) {
        char glyphs[56];
        char *o = glyphs;

        for (const char *p = expr; *p && o < glyphs + (int)sizeof(glyphs) - 3; p++) {
            if (*p == '*') {
                *o++ = 0xC3;
                *o++ = 0x97; // ×
            } else if (*p == '/') {
                *o++ = 0xC3;
                *o++ = 0xB7; // ÷
            } else {
                *o++ = *p;
            }
        }
        *o = '\0';

        int32_t w = font_text_width(&font_roboto17, glyphs);

        while (w > FB_WIDTH - 2 * WIDGET_MARGIN && glyphs[0]) { // too wide: whole characters go from the left
            int skip = 1 + ((glyphs[0] & 0xE0) == 0xC0 ? 1 : 0); // (draw_text only cuts the right side off); a
                                                                 // 2 byte lead takes its continuation along
            memmove(glyphs, glyphs + skip, strlen(glyphs) - skip + 1);
            w = font_text_width(&font_roboto17, glyphs);
        }
        if (glyphs[0]) {
            draw_text(FB_WIDTH - WIDGET_MARGIN, EXPR_Y, glyphs, &font_roboto17, FONT_ALIGN_RIGHT,
                      THEME_COLOUR_TEXT_LABEL);
        }
    }

    // the entry box: a line above and below
    draw_fill_rect(WIDGET_MARGIN, 66, FB_WIDTH - 2 * WIDGET_MARGIN, 1, THEME_COLOUR_LINE);
    draw_fill_rect(WIDGET_MARGIN, 142, FB_WIDTH - 2 * WIDGET_MARGIN, 1, THEME_COLOUR_LINE);

    // the big line, right aligned at 220: 42 px, then 32 px, then 22 px until it fits (the plan's 1.3), never
    // draw_text_fitted() (it would cut the high digits off). The 42 px font has no '-': while it stays, the
    // digits are measured and drawn alone and the sign is a drawn bar to their left. The error words come from
    // calc_display() (they say what failed) and only ever need 32 px or, for the long ones, 22 px
    bool error = calc_is_error(&calc);
    char disp[24];
    const char *s = calc_display(&calc, disp, sizeof(disp));
    const font_t *f;
    const char *ink = s;
    bool sign_bar = false;

    if (error) {
        f = &font_roboto32_bold;
        if (font_text_width(f, ink) > BIG_WIDTH) {
            f = &font_roboto22;
        }
    } else {
        f = &font_roboto42_bold;
        if (s[0] == '-') {
            ink = s + 1;
            sign_bar = true;
        }
        bool numeric = true; // the 42 px font has the digits and the dot only: a scientific form (the 'e', the
        for (const char *p = ink; *p; p++) { // '-') or anything else with letters goes to the 32 px one
            if ((*p < '0' || *p > '9') && *p != '.') {
                numeric = false;
                break;
            }
        }
        int32_t limit = sign_bar ? (BIG_WIDTH - 22) : BIG_WIDTH; // room for the bar and its gap on the left
        if (!numeric || font_text_width(f, ink) > limit) {
            f = &font_roboto32_bold;
            ink = s;
            sign_bar = false;
        }
        if (font_text_width(f, ink) > BIG_WIDTH) {
            f = &font_roboto22;
        }
        // the core keeps every result at 18 characters, so 22 px always fits
    }

    draw_text(220, BIG_Y, ink, f, FONT_ALIGN_RIGHT, error ? THEME_COLOUR_WARNING : THEME_COLOUR_TEXT);
    if (sign_bar) {
        int32_t w = font_text_width(&font_roboto42_bold, ink);

        draw_fill_rect(220 - w - 20, BIG_Y + font_roboto42_bold.ascent - 15, 14, 3, THEME_COLOUR_TEXT);
    }

    draw_legend();

    // the left soft key is always = (empty on the error page, where OK does nothing); the right one is back_label()
    bottom_bar_draw_soft_keys(error ? NULL : "=", back_label());
}

const ui_screen_t calculator_screen = {
    .enter  = enter,
    .handle = handle,
    .draw   = draw,
    // no leave, no channel: ui.c clears the screen before every draw and the radio stays on its channel
};
