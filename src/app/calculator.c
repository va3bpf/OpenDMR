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
 * The numbers and the rules are calculator_core.c (IBM's decNumber, 34 digits); a false return from it is only the
 * error sound, the screen stays. Every visit starts from 0 (enter()). The big line shows what fits: 42 px for up to
 * nine plain digits (the font has no '-', the sign is a drawn bar), 32 px for one line, 22 px over up to three
 * lines (the entry box holds 76 px, the digits have no descenders, the lines sit 25 px apart).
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

#define BIG_WIDTH   208 // the most the right aligned big line may take: from x 12 to 220
#define BIG_WRAP_WIDTH (FB_WIDTH - 2 * WIDGET_MARGIN) // what a left aligned wrapped line may take: 216, 19 digits
#define BIG_Y       88  // the one-line big text, in the 66 .. 142 entry box
#define BIG_LINES_Y 65  // the first of the wrapped 22 px lines: the digits' ink starts at y + 5, 4 px under the
                        // box's top edge, and with the lines 25 px apart their ink keeps 9 px between itself
#define BIG_LINES_MAX 3 // the box holds three 22 px lines: every value the core gives fits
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

// The big line at 22 px over up to three lines, 25 px apart (the digits have no descenders, so the last one ends
// above the box's bottom edge): whole UTF-8 characters only, as many as fit a line (BIG_WRAP_WIDTH, 19 digits),
// the high digits on the first. draw_text() draws to the end of the string it is given, so every line is cut in
// the caller's buffer with a NUL for the draw and put back after. Every value the core gives fits 19 digits a
// line in three lines
static void draw_big_wrapped(const char *s, uint16_t colour)
{
    const char *cut[BIG_LINES_MAX]; // where each line ends
    int lines = 0;
    const char *start = s;

    while (lines < BIG_LINES_MAX && *start != '\0') { // lay the lines out first: their count decides the first y
        const char *best = start;

        for (const char *q = start; *q != '\0';) {
            const char *next = q + 1 + (((*q) & 0xE0) == 0xC0 ? 1 : 0);
            char keep = *next;

            *(char *)next = '\0';
            bool fits = font_text_width(&font_roboto22, start) <= BIG_WRAP_WIDTH;
            *(char *)next = keep;
            if (!fits) {
                break;
            }
            best = next;
            q = next;
        }
        cut[lines++] = best;
        start = best;
    }

    int y0 = (lines == 1) ? BIG_Y : BIG_LINES_Y; // the wrapped lines all start here, 25 px apart; the digits have
    // no descenders, so the last one's ink ends at BIG_LINES_Y + 25 x (lines - 1) + 21, inside the box (142)

    start = s;
    for (int line = 0; line < lines; line++) {
        char keep = *cut[line];

        *(char *)cut[line] = '\0';
        draw_text(WIDGET_MARGIN + 4, (line == 0) ? y0 : BIG_LINES_Y + 25 * line, start, &font_roboto22,
                  FONT_ALIGN_LEFT, colour); // the wrapped digits sit 4 px in from the margin, aligned with the
        *(char *)cut[line] = keep;          // big line's ink above
        start = cut[line];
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
    char buf[CALC_ROW_MAX + 2]; // calc_expression() gives up to CALC_ROW_MAX characters and its end
    status_bar_data_t bar = {0};

    bar.state = STATUS_BAR_IDLE;
    bar.item1 = "CALC";
    status_bar_draw(&bar); // ui.c has cleared the screen with the background colour already

    // the pending expression over the entry box: "12 +" while it waits, "12 + 3" once digits come, the * and /
    // of the core shown as the real × and ÷ (one byte goes two, and an expression holds one operator)
    const char *expr = calc_expression(&calc, buf, sizeof(buf));

    if (expr[0] != '\0') {
        char glyphs[2 * CALC_ROW_MAX + 2];
        char *o = glyphs;

        for (const char *p = expr; *p != '\0' && o < glyphs + (int)sizeof(glyphs) - 3; p++) {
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

        while (w > FB_WIDTH - 2 * WIDGET_MARGIN && glyphs[0] != '\0') { // too wide: whole characters go from the
            int skip = 1 + ((glyphs[0] & 0xE0) == 0xC0 ? 1 : 0);        // left (draw_text only cuts the right
                                                                         // side off); a 2 byte lead takes its
                                                                         // continuation along
            memmove(glyphs, glyphs + skip, strlen(glyphs) - skip + 1);
            w = font_text_width(&font_roboto17, glyphs);
        }
        if (glyphs[0] != '\0') {
            draw_text(FB_WIDTH - WIDGET_MARGIN, EXPR_Y, glyphs, &font_roboto17, FONT_ALIGN_RIGHT,
                      THEME_COLOUR_TEXT_LABEL);
        }
    }

    // the entry box: a line above and below
    draw_fill_rect(WIDGET_MARGIN, 66, FB_WIDTH - 2 * WIDGET_MARGIN, 1, THEME_COLOUR_LINE);
    draw_fill_rect(WIDGET_MARGIN, 142, FB_WIDTH - 2 * WIDGET_MARGIN, 1, THEME_COLOUR_LINE);

    // the big line, right aligned at 220: 42 px for plain numbers of up to nine digits (the 42 px font has no
    // '-': while it stays, the digits are measured and drawn alone and the sign is a drawn bar to their left),
    // 32 px for anything that fits one line, else 22 px over up to three lines — never draw_text_fitted(), it
    // would cut the high digits off. The error words come from calc_display() (they say what failed)
    bool error = calc_is_error(&calc);
    char disp[CALC_DISPLAY_MAX + 4]; // calc_display() gives up to CALC_DISPLAY_MAX characters and its end
    const char *s = calc_display(&calc, disp, sizeof(disp));

    if (error) {
        const font_t *f = &font_roboto32_bold;

        if (font_text_width(f, s) > BIG_WIDTH) {
            f = &font_roboto22;
        }
        draw_text(220, BIG_Y, s, f, FONT_ALIGN_RIGHT, THEME_COLOUR_WARNING);
    } else {
        bool sign_bar = s[0] == '-'; // the 42 px font has no '-': the digits are drawn alone, the sign is a bar
        const char *ink = sign_bar ? s + 1 : s;
        bool plain = true; // the 42 px font has the digits and the dot only: a scientific form (the 'e') goes
        for (const char *p = ink; *p != '\0'; p++) { // to the 32 px one
            if ((*p < '0' || *p > '9') && *p != '.') {
                plain = false;
                break;
            }
        }
        int32_t limit = sign_bar ? BIG_WIDTH - 22 : BIG_WIDTH; // the bar and its gap take room on the left

        if (plain && font_text_width(&font_roboto42_bold, ink) <= limit) {
            draw_text(220, BIG_Y, ink, &font_roboto42_bold, FONT_ALIGN_RIGHT, THEME_COLOUR_TEXT);
            if (sign_bar) {
                int32_t w = font_text_width(&font_roboto42_bold, ink);

                draw_fill_rect(220 - w - 20, BIG_Y + font_roboto42_bold.ascent - 15, 14, 3, THEME_COLOUR_TEXT);
            }
        } else if (font_text_width(&font_roboto32_bold, s) <= BIG_WIDTH) { // any signed, dotted or scientific
            draw_text(228, BIG_Y, s, &font_roboto32_bold, FONT_ALIGN_RIGHT, THEME_COLOUR_TEXT); // one-liner,
            // the digits 8 px further right than the 42 px ones, so their smaller ink does not look like it
            // floats in the middle of the box
        } else {
            draw_big_wrapped(s, THEME_COLOUR_TEXT); // 22 px over up to three lines
        }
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
