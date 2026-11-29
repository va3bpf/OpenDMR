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
 * OpenDMR, the calculator's numbers and rules (docs/manual.md). Decimal fixed point, 9 significant digits, no
 * floating point anywhere: value = mant x 10^exp with |mant| < 1e9, so 0.1 + 0.2 is exactly 0.3 and 1 / 3 x 3 is
 * 0.999999999. |value| >= 1e12, a division by zero and a text that would not fit the screen even at the smallest
 * font are ERROR. Immediate execution: 2 + 3 x 4 is (2 + 3) x 4, and what is pending is always on the screen.
 *
 * This file is pure: no hardware, no draws, no sounds. The screen (calculator.c) turns false returns into the
 * error sound and the queries into pixels; every judgement the bottom bar shows, calc_back() acts on too.
 */

#include <string.h>

#include "calculator_core.h"
#include "text.h"

#define DEC_MANT_MAX 999999999LL       // 9 significant digits
#define DEC_EXP_MAX  99                // |value| stays under 1e99: the int8_t exponent's window, what a chain of
#define DEC_EXP_MIN  (-99)             // multiplications or divisions can reach is an ERROR beyond it
#define ENTRY_MAX    11                // characters in the entry: "0.123456789"
#define DEC_FIXED_MAX 18               // the fixed form is used until this many characters, then scientific

// The digits of s, s > 0, counted without writing them anywhere
static int dec_count_digits(int64_t s)
{
    int d = 1;

    for (; s >= 10; s /= 10) {
        d++;
    }
    return d;
}

// s > 0 only: the decimal text, no exponent ever
static int dec_digits(int64_t s, char *out)
{
    char tmp[20];
    int d = 0;

    do {
        tmp[d++] = (char)('0' + s % 10);
        s /= 10;
    } while (s);
    for (int i = 0; i < d; i++) {
        out[i] = tmp[d - 1 - i];
    }
    return d;
}

// Fold s x 10^e into a dec_t: 9 significant digits kept (the rest cut off), trailing zeros removed, false when the
// value would leave the 1e-99 .. 1e99 window. Every result of the four operations and every entry comes through here
static bool dec_from_i64(dec_t *r, int64_t s, int e)
{
    if (s == 0) {
        r->mant = 0;
        r->exp = 0;
        return true;
    }

    while (s > DEC_MANT_MAX || s < -DEC_MANT_MAX) { // |s| starts under 1e19, so ten times at most
        s /= 10;
        e++;
    }
    while (s % 10 == 0) { // the mantissa stays tight: 120000000 is 12 x 10^7
        s /= 10;
        e++;
    }

    // value = s x 10^e with s of d digits: it is 1e99 or more exactly when e + d > DEC_EXP_MAX. No scaling loop:
    // with the window at 1e99 an int64_t could not hold the scaled value to compare it
    int d = dec_count_digits((s > 0) ? s : -s);
    if (e + d > DEC_EXP_MAX || e < DEC_EXP_MIN) {
        return false;
    }

    r->mant = (int32_t)s;
    r->exp = (int8_t)e; // the window keeps e in -99 .. 90, int8_t holds it
    return true;
}

static const int64_t POW10[10] = {1LL,       10LL,       100LL,      1000LL,     10000LL,
                                  100000LL,  1000000LL,  10000000LL, 100000000LL, 1000000000LL};

// The exponent difference bigger than 9 means the smaller number is below the 9th digit of the bigger one: it has
// nothing to give and goes. d <= 9 keeps (1e9 x 1e9) = 1e18 under the int64_t limit
static bool dec_add(const dec_t *a, const dec_t *b, dec_t *r)
{
    int d = a->exp - b->exp;

    if (d < 0) {
        const dec_t *t = a;
        a = b;
        b = t;
        d = -d;
    }
    if (d > 9) {
        *r = *a;
        return true;
    }
    return dec_from_i64(r, (int64_t)a->mant * POW10[d] + (int64_t)b->mant, b->exp);
}

static bool dec_sub(const dec_t *a, const dec_t *b, dec_t *r)
{
    dec_t n;

    n.mant = -b->mant;
    n.exp = b->exp;
    return dec_add(a, &n, r);
}

static bool dec_mul(const dec_t *a, const dec_t *b, dec_t *r)
{
    return dec_from_i64(r, (int64_t)a->mant * (int64_t)b->mant, (int)a->exp + (int)b->exp);
}

// q = |ma| x 1e9 / |mb|, rounded to the nearest (|ma| x 1e9 < 1e18): the 9 digits the display can hold, the best
// there are. 1 / 3 is 0.333333333 and 1 / 3 x 3 is 0.999999999, the same way a four-function calculator rounds
static bool dec_div(const dec_t *a, const dec_t *b, dec_t *r)
{
    if (b->mant == 0) {
        return false;
    }
    int64_t ma = a->mant, mb = b->mant;
    bool neg = (ma < 0) != (mb < 0);

    if (ma < 0) {
        ma = -ma;
    }
    if (mb < 0) {
        mb = -mb;
    }
    int64_t q = (ma * 1000000000LL + mb / 2) / mb;

    if (neg) {
        q = -q;
    }
    return dec_from_i64(r, q, (int)a->exp - (int)b->exp - 9);
}

// The plain decimal text of v: "-0.000000001", "120000000", "12.345". buf needs 24 bytes
static void dec_format(const dec_t *v, char *buf)
{
    char digits[20];
    bool neg = v->mant < 0;
    int d = dec_digits(neg ? -(int64_t)v->mant : (int64_t)v->mant, digits);
    int p = d + v->exp; // where the point sits from the left end of the digits
    char *o = buf;

    if (neg) {
        *o++ = '-';
    }
    if (p <= 0) { // 0.000000001
        *o++ = '0';
        *o++ = '.';
        for (int i = p; i < 0; i++) {
            *o++ = '0';
        }
        for (int i = 0; i < d; i++) {
            *o++ = digits[i];
        }
    } else if (p >= d) { // 120000000
        for (int i = 0; i < d; i++) {
            *o++ = digits[i];
        }
        for (int i = d; i < p; i++) {
            *o++ = '0';
        }
    } else { // 12.345
        for (int i = 0; i < p; i++) {
            *o++ = digits[i];
        }
        *o++ = '.';
        for (int i = p; i < d; i++) {
            *o++ = digits[i];
        }
    }
    *o = '\0';
}

// Scientific: D.DDDDDDDDeXX with the digits there are (the trailing zeros are gone already), "-9.99999999e-99" at
// the most, 15 characters. buf needs 24 bytes
static void dec_format_sci(const dec_t *v, char *buf)
{
    char digits[20];
    bool neg = v->mant < 0;
    int d = dec_digits(neg ? -(int64_t)v->mant : (int64_t)v->mant, digits);
    int e10 = d + v->exp - 1; // the exponent of the leading digit
    char *o = buf;

    if (neg) {
        *o++ = '-';
    }
    *o++ = digits[0];
    if (d > 1) {
        *o++ = '.';
        for (int i = 1; i < d; i++) {
            *o++ = digits[i];
        }
    }
    *o++ = 'e';
    if (e10 < 0) {
        *o++ = '-';
    }
    int m = (e10 < 0) ? -e10 : e10;
    char eb[4];
    int n = 0;

    do {
        eb[n++] = (char)('0' + m % 10);
        m /= 10;
    } while (m);
    while (n) {
        *o++ = eb[--n];
    }
    *o = '\0';
}

// The display form: fixed while it stays at DEC_FIXED_MAX characters, else scientific. The fixed length is known
// before anything is written (digits, point, sign, the leading zeros), so neither form writes more than 18
// characters and the caller's 24 bytes always hold it — the value's exponent goes to 90, its fixed form would
// not fit any buffer
static void dec_format_auto(const dec_t *v, char *buf)
{
    bool neg = v->mant < 0;
    int d = dec_count_digits(neg ? -(int64_t)v->mant : (int64_t)v->mant);
    int p = d + v->exp; // where the point sits in the fixed form
    int len = neg ? 1 : 0;

    if (p <= 0) {
        len += 2 - p + d; // "0." and the zeros before the digits
    } else if (p >= d) {
        len += p;         // the digits and the zeros after them
    } else {
        len += d + 1;     // the digits and the point between them
    }

    if (len <= DEC_FIXED_MAX) {
        dec_format(v, buf);
    } else {
        dec_format_sci(v, buf);
    }
}

// The entry as a dec_t: its digits, the dot gives the fraction digits, negative the sign. An entry is at most
// 11 characters, so the value is under 1e12 and this never fails on a well kept state
static void entry_to_dec(const calc_t *c, dec_t *d)
{
    int64_t v = 0;
    int frac = 0;
    bool after_dot = false;

    for (const char *p = c->entry; *p; p++) {
        if (*p == '.') {
            after_dot = true;
            continue;
        }
        v = v * 10 + (*p - '0');
        if (after_dot) {
            frac++;
        }
    }
    if (c->negative) {
        v = -v;
    }
    dec_from_i64(d, v, -frac);
}

void calc_reset(calc_t *c)
{
    c->entry[0] = '\0';
    c->negative = false;
    c->acc.mant = 0;
    c->acc.exp = 0;
    c->typed = false;
    c->op = 0;
    c->state = CALC_ENTRY;
    c->err = CALC_ERR_NONE;
    c->just_eq = false;
}

bool calc_is_error(const calc_t *c)
{
    return c->state == CALC_ERROR;
}

char calc_pending_op(const calc_t *c)
{
    return c->op;
}

// acc = acc op x, x the entry as typed or 0 when there is none ("12 + =" is 12). The one settlement the operators
// and '=' share: on failure everything lands on the error page with the kind of the failure set (plan 4.4). A
// division fails only on a zero denominator, everything else is out of range
static calc_error_t calc_settle(calc_t *c)
{
    dec_t x = {0, 0};

    if (c->entry[0]) {
        entry_to_dec(c, &x);
    }

    dec_t r;
    bool ok;
    calc_error_t err;

    if (c->op == '+') {
        ok = dec_add(&c->acc, &x, &r);
        err = CALC_ERR_RANGE;
    } else if (c->op == '-') {
        ok = dec_sub(&c->acc, &x, &r);
        err = CALC_ERR_RANGE;
    } else if (c->op == '*') {
        ok = dec_mul(&c->acc, &x, &r);
        err = CALC_ERR_RANGE;
    } else {
        ok = dec_div(&c->acc, &x, &r);
        err = CALC_ERR_ZERO;
    }

    c->entry[0] = '\0';
    c->negative = false;
    if (!ok) { // out of the 1e-99 .. 1e99 window, or the division by zero
        c->op = 0;
        c->state = CALC_ERROR;
        c->err = err;
        return err;
    }
    c->acc = r;
    c->typed = false; // what the operations leave is computed, not typed
    return CALC_ERR_NONE;
}

bool calc_digit(calc_t *c, int d)
{
    if (d < 0 || d > 9) {
        return false;
    }
    if (c->state == CALC_ERROR || c->just_eq) {
        calc_reset(c); // after '=' and on the error page a digit starts a new expression
    }

    int len = (int)strlen(c->entry);

    if (len >= ENTRY_MAX) {
        return false; // the entry holds 11 characters
    }
    if (len == 1 && c->entry[0] == '0') {
        c->entry[0] = (char)('0' + d); // "0" + 5 is "5", not "05"
        return true;
    }
    c->entry[len] = (char)('0' + d);
    c->entry[len + 1] = '\0';
    c->state = CALC_ENTRY;
    return true;
}

bool calc_dot(calc_t *c)
{
    if (c->state == CALC_ERROR) {
        return false;
    }
    if (c->just_eq && !c->entry[0]) {
        calc_reset(c); // a dot after '=' starts a new number: 15 = . 5 is 0.5
    }
    if (strchr(c->entry, '.')) {
        return false; // one dot per number
    }

    int len = (int)strlen(c->entry);

    if (len >= ENTRY_MAX) {
        return false;
    }
    if (len == 0) {
        c->entry[0] = '0'; // the leading "0." gets its 0
        c->entry[1] = '.';
        c->entry[2] = '\0';
    } else {
        c->entry[len] = '.';
        c->entry[len + 1] = '\0';
    }
    c->state = CALC_ENTRY;
    return true;
}

bool calc_sign(calc_t *c)
{
    if (c->state == CALC_ERROR) {
        return false;
    }
    if (c->entry[0]) {
        c->negative = !c->negative; // the number being typed flips
    } else if (c->op == 0 && c->state == CALC_RESULT) {
        c->acc.mant = -c->acc.mant; // nothing typed over a result: the result itself flips, and what is typed
        c->state = CALC_ENTRY;      // next goes on as a negative number (plan 1.5)
        c->negative = c->acc.mant < 0;
        c->just_eq = false;
    } else {
        c->negative = !c->negative; // the sign of the number to come
    }
    return true;
}

bool calc_set_op(calc_t *c, char op)
{
    if (c->state == CALC_ERROR) {
        return false;
    }
    if (c->entry[0]) {
        if (c->op != 0) {
            if (calc_settle(c) != CALC_ERR_NONE) { // 12 + 3 * is 15 *: the pending one closes first
                return false;
            }
        } else {
            dec_t x; // the number typed becomes the left operand: "12" then + shows "12 +" over a big 12

            entry_to_dec(c, &x);
            c->acc = x;
            c->entry[0] = '\0';
            c->negative = false;
            c->typed = true; // Back unwinds it into the entry, digit by digit
        }
    }
    c->op = op;
    c->just_eq = false; // continuing from a result keeps it as the left operand
    return true;
}

bool calc_eq(calc_t *c)
{
    if (c->state == CALC_ERROR) {
        return false;
    }
    if (c->op == 0) {
        return true; // nothing to settle: the display stays, '=' does not repeat the last operation
    }
    if (calc_settle(c) != CALC_ERR_NONE) {
        return false;
    }
    c->op = 0;
    c->state = CALC_RESULT;
    c->just_eq = true;
    return true;
}

void calc_ac(calc_t *c)
{
    calc_reset(c); // everything back to 0, the screen stays
}

bool calc_back(calc_t *c)
{
    if (c->state == CALC_ERROR) {
        calc_reset(c); // the error page: Back clears it and stays
        return true;
    }

    int len = (int)strlen(c->entry);

    if (len > 0) {
        c->entry[len - 1] = '\0'; // the entry loses its last character; when it empties, the accumulated
        if (len == 1) {           // value shows again
            c->negative = false;
        }
        return true;
    }
    if (c->op != 0) {
        c->op = 0; // "12 +" goes back to 12
        c->negative = false;
        if (c->typed) {
            // the accumulated value is what the user typed: back into the entry, and the backspace ladder
            // continues on it. A computed result stays as it is and ACs instead
            char tmp[24];

            dec_format(&c->acc, tmp);
            if (strlen(tmp) <= 11) { // a committed entry formats back to at most its 11 characters
                c->negative = (tmp[0] == '-');
                strcpy(c->entry, c->negative ? tmp + 1 : tmp);
                c->acc.mant = 0;
                c->acc.exp = 0;
                c->typed = false;
            } else {
                calc_reset(c); // cannot happen while typed means "was an entry"; stay safe if that changes
            }
        }
        return true;
    }
    if (c->acc.mant != 0) {
        calc_reset(c);  // nothing typed or pending and what shows is a computed result: AC clears it and
        return true;    // stays; only 0 backs out of the screen
    }
    return false; // nothing to undo: the screen pops
}

calc_back_kind_t calc_back_kind(const calc_t *c)
{
    if (c->state == CALC_ERROR) {
        return CALC_BACK_AC;
    }
    if (c->entry[0]) {
        return CALC_BACK_DELETE;
    }
    if (c->op != 0) {
        return CALC_BACK_CANCEL;
    }
    if (c->acc.mant != 0) {
        return CALC_BACK_AC; // the accumulated value / the result: AC clears it, the screen stays
    }
    return CALC_BACK_EXIT;
}

const char *calc_display(const calc_t *c, char *buf, size_t n)
{
    if (n < 24) {
        return ""; // dec_format() writes up to 21 characters plus the end; the screen gives 24
    }
    if (c->state == CALC_ERROR) {
        // the word for what failed: a division by zero, or everything out of range (the screen picks the size)
        return text(c->err == CALC_ERR_ZERO ? TEXT_CALC_DIV_ZERO : TEXT_CALC_OVERFLOW);
    }
    if (c->state == CALC_ENTRY && c->entry[0]) {
        char *o = buf;

        if (c->negative) {
            *o++ = '-';
        }
        for (const char *p = c->entry; *p; p++) {
            *o++ = *p;
        }
        *o = '\0';
        return buf;
    }
    dec_format_auto(&c->acc, buf);
    return buf;
}

const char *calc_expression(const calc_t *c, char *buf, size_t n)
{
    if (c->op == 0) {
        return ""; // nothing pending: the row stays empty
    }

    char acc[24];

    dec_format_auto(&c->acc, acc);

    size_t need = strlen(acc) + 3 + (c->negative ? 1 : 0) + strlen(c->entry) + 1;

    if (need > n) {
        return ""; // never with the 48 the screen gives
    }

    char *o = buf;

    for (const char *p = acc; *p; p++) {
        *o++ = *p;
    }
    *o++ = ' ';
    *o++ = c->op;
    if (c->negative || c->entry[0]) { // "12 +" while it waits, "12 + 3" (or "12 + -3") once digits come
        *o++ = ' ';
        if (c->negative) {
            *o++ = '-';
        }
        for (const char *p = c->entry; *p; p++) {
            *o++ = *p;
        }
    }
    *o = '\0';
    return buf;
}
