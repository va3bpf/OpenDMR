/*
 * Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM
 *
 * Redistribution and use in source and binary forms, with or without modification, are permitted provided that the
 * following conditions are met:
 *
 * 1. Redistributions of source code must retain the above copyright notice, this list of conditions and the following
 *    disclaimer.
 *
 * 2. Redistributions in binary form must reproduce the above copyright notice, this list of conditions and the
 *    following disclaimer in the documentation and/or other materials provided with the distribution.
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
 * OpenDMR, the calculator's numbers and rules (docs/manual.md). The arithmetic is IBM's decNumber (src/decnumber,
 * kept as IBM published it): decimal, CALC_DIGITS significant digits rounded half to even as IEEE 754 has it, values
 * from 1e-999999 to 1e999999. So 0.1 + 0.2 is exactly 0.3, every digit typed is kept, and a square of a 34 digit
 * number is right to its last digit. A division by zero, a value out of that range and an operation with no value
 * are ERROR. Immediate execution: 2 + 3 x 4 is (2 + 3) x 4, and what is pending is always on the screen.
 *
 * This file is pure: no hardware, no draws, no sounds. The screen (calculator.c) turns false returns into the error
 * sound and the queries into pixels; every judgement the bottom bar shows, calc_back() acts on too.
 */

#include <string.h>

#include "calculator_core.h"
#include "text.h"

// decNumber's settings, the same for every operation: CALC_DIGITS of precision, half to even (IEEE 754's rounding),
// and the widest exponent range its ln, exp and power take (DEC_MAX_MATH), so the unary operations of 2ndF need no
// other context. No trap turns a failed operation into a NaN behind our back: the status flags are read here
static void context(decContext *set)
{
    decContextDefault(set, DEC_INIT_BASE);
    set->digits = CALC_DIGITS;
    set->round = DEC_ROUND_HALF_EVEN;
    set->emax = DEC_MAX_MATH;
    set->emin = -DEC_MAX_MATH;
    set->traps = 0;
}

// The kind of failure an operation's status flags mean, CALC_ERR_NONE when they mean none. The flags that only tell
// (inexact, rounded, clamped, subnormal, underflow: 1e-1000000 underflows to 0, as in every decimal arithmetic) are
// not failures. 0 / 0 is DEC_Division_undefined as well as DEC_Division_by_zero
static calc_error_t failure_kind(uint32_t status)
{
    if (status & (DEC_Division_by_zero | DEC_Division_undefined)) {
        return CALC_ERR_ZERO;
    }
    if (status & (DEC_Overflow | DEC_Insufficient_storage)) {
        return CALC_ERR_RANGE;
    }
    if (status & (DEC_Invalid_operation | DEC_Conversion_syntax | DEC_Invalid_context)) {
        return CALC_ERR_INVALID;
    }
    return CALC_ERR_NONE;
}

// A value taken apart for the screen: its digits and the power of ten of the first one, so both forms can be laid
// out and measured before anything is written
typedef struct {
    bool negative;
    char digits[CALC_DIGITS + 1]; // the coefficient: "25" for 2.5 and for 2500000, "0" for 0
    int  adj;                     // the value is 0.digits x 10^(adj + 1): 0 for 2.5, 6 for 2500000, -3 for 0.0025
} parts_t;

// The value as decNumber writes it ("2.5", "-0.0025", "1.5E+40", "0") taken apart
static void split(const decNumber *v, parts_t *p)
{
    char s[CALC_DIGITS + 16]; // the digits, the point, the sign, "E" and the 7 digits of an exponent

    decNumberToString(v, s);
    const char *r = s;

    p->negative = (*r == '-');
    if (*r == '-' || *r == '+') {
        r++;
    }

    char *o = p->digits;
    int before = 0;  // the digits in front of the point
    bool point = false;

    for (; *r != '\0' && *r != 'E'; r++) {
        if (*r == '.') {
            point = true;
            continue;
        }
        *o++ = *r;
        if (!point) {
            before++;
        }
    }
    *o = '\0';

    int exponent = 0;
    bool down = false;

    if (*r != '\0') {
        r++;
        if (*r == '-') {
            down = true;
            r++;
        } else if (*r == '+') {
            r++;
        }
        for (; *r >= '0' && *r <= '9'; r++) {
            exponent = exponent * 10 + (*r - '0');
        }
    }
    p->adj = before - 1 + (down ? -exponent : exponent);

    // The trailing zeros of a value that is not 0 are not shown: what the arithmetic keeps as 2.50, 2.000...0 (the
    // precision the operands had) reads as 2.5 and 2, the way a calculator shows it. Not for a 0 (0.0 stays 0)
    while (o > p->digits + 1 && o[-1] == '0' && p->digits[0] != '0') {
        o--;
    }
    *o = '\0';
}

// How many characters the plain form takes: the sign, the digits, their point, the zeros on either side
static int plain_length(const parts_t *p)
{
    int d = (int)strlen(p->digits);
    int n = p->negative ? 1 : 0;

    if (p->adj >= d - 1) {
        return n + p->adj + 1; // the digits, then zeros (2500000), or the one digit of 0
    }
    if (p->adj >= 0) {
        return n + d + 1; // the digits with the point inside (2.5)
    }
    return n + d - p->adj + 1; // "0." and the zeros before the digits (0.0025)
}

// The plain form into a place with room characters: false (and nothing written) when it would not fit. The length is
// known first (plain_length), so a value like 1e999999 never writes the million characters of its plain form
static bool write_plain(const parts_t *p, char *buf, size_t room)
{
    if ((size_t)plain_length(p) > room) {
        return false;
    }

    char *o = buf;
    int d = (int)strlen(p->digits);

    if (p->negative) {
        *o++ = '-';
    }
    if (p->adj >= d - 1) {
        memcpy(o, p->digits, (size_t)d);
        o += d;
        for (int i = d; i <= p->adj; i++) {
            *o++ = '0';
        }
    } else if (p->adj >= 0) {
        memcpy(o, p->digits, (size_t)(p->adj + 1));
        o += p->adj + 1;
        *o++ = '.';
        memcpy(o, p->digits + p->adj + 1, (size_t)(d - p->adj - 1));
        o += d - p->adj - 1;
    } else {
        *o++ = '0';
        *o++ = '.';
        for (int i = 0; i < -p->adj - 1; i++) {
            *o++ = '0';
        }
        memcpy(o, p->digits, (size_t)d);
        o += d;
    }
    *o = '\0';
    return true;
}

// How many characters the scientific form takes ("2.5e-7", "-1e40": the digits, their point, the 'e', both signs)
static int sci_length(const parts_t *p)
{
    int d = (int)strlen(p->digits);
    int n = d + (d > 1 ? 1 : 0) + 1; // the digits, their point, the 'e'
    int a = p->adj < 0 ? -p->adj : p->adj;

    if (p->negative) {
        n++;
    }
    if (p->adj < 0) {
        n++;
    }
    do {
        n++;
        a /= 10;
    } while (a > 0);
    return n;
}

static void write_sci(const parts_t *p, char *buf)
{
    char *o = buf;
    int d = (int)strlen(p->digits);
    int a = p->adj < 0 ? -p->adj : p->adj;
    char exponent[10]; // 999999 and its end
    int n = 0;

    if (p->negative) {
        *o++ = '-';
    }
    *o++ = p->digits[0];
    if (d > 1) {
        *o++ = '.';
        memcpy(o, p->digits + 1, (size_t)(d - 1));
        o += d - 1;
    }
    *o++ = 'e';
    if (p->adj < 0) {
        *o++ = '-';
    }
    do {
        exponent[n++] = (char)('0' + a % 10);
        a /= 10;
    } while (a > 0);
    while (n > 0) {
        *o++ = exponent[--n];
    }
    *o = '\0';
}

// The value as text for a place with room characters: the plain form when it fits, else the scientific one with as
// many of the digits as fit, the value rounded to them the way the arithmetic rounds (half to even). The shortest
// form there is, "1e-999999", takes 9 characters: a room of at least that never gets more than it asked for
static void dec_fit(const decNumber *v, char *buf, size_t room)
{
    if (decNumberIsZero(v)) { // also the -0 of 0 x -5: a calculator shows 0
        strcpy(buf, "0");
        return;
    }

    parts_t p;

    split(v, &p);
    if (write_plain(&p, buf, room)) {
        return;
    }

    for (;;) {
        int len = sci_length(&p);
        int d = (int)strlen(p.digits);

        if (len <= (int)room || d == 1) { // one digit and still too long: the exponent alone is longer than the room
            write_sci(&p, buf);
            return;
        }

        int keep = d - (len - room); // the digits that fit; the rounding may carry into the exponent (9.9e99 turns
        decContext set;              // into 1e100), so what comes out is measured again
        decNumber rounded;

        context(&set);
        set.digits = keep;
        decNumberPlus(&rounded, v, &set); // v rounded to keep digits
        split(&rounded, &p);
    }
}

// The entry as a number: its digits, the dot gives the fraction digits, negative the sign. False for a text that is
// no number, which the actions do not produce ("1e" and the like, while the exponent of a function's result is
// being deleted): the caller lands on the error page
static bool entry_value(const calc_t *c, decNumber *out)
{
    char s[CALC_ENTRY_MAX + 2]; // the sign and the entry
    decContext set;

    if (c->negative) {
        s[0] = '-';
        strcpy(s + 1, c->entry);
    } else {
        strcpy(s, c->entry);
    }
    context(&set);
    decNumberFromString(out, s, &set);
    return (set.status & DEC_Conversion_syntax) == 0;
}

// The digits of the entry that count, from the first one that is not a zero ("0.000" has none yet): what the
// CALC_DIGITS limit is about
static int entry_significant(const char *entry)
{
    int n = 0;
    bool started = false;

    for (; *entry != '\0'; entry++) {
        if (*entry == '.') {
            continue;
        }
        if (*entry != '0') {
            started = true;
        }
        if (started) {
            n++;
        }
    }
    return n;
}

// The operation left an error: everything goes, the error page comes (what kind is kept for its words)
static void fail(calc_t *c, calc_error_t err)
{
    c->entry[0] = '\0';
    c->negative = false;
    c->op = 0;
    c->state = CALC_ERROR;
    c->err = err;
}

void calc_reset(calc_t *c)
{
    c->entry[0] = '\0';
    c->negative = false;
    decNumberZero(&c->acc);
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
// and '=' share: on failure everything lands on the error page with the kind of the failure set. A division fails
// on a zero denominator only, everything else on leaving the range. The operations write into acc in place (the
// library allows res to be lhs and rhs)
static calc_error_t calc_settle(calc_t *c)
{
    decNumber x;
    decContext set;

    decNumberZero(&x);
    if (c->entry[0]) {
        if (!entry_value(c, &x)) {
            fail(c, CALC_ERR_INVALID);
            return CALC_ERR_INVALID;
        }
    }

    context(&set);
    if (c->op == '+') {
        decNumberAdd(&c->acc, &c->acc, &x, &set);
    } else if (c->op == '-') {
        decNumberSubtract(&c->acc, &c->acc, &x, &set);
    } else if (c->op == '*') {
        decNumberMultiply(&c->acc, &c->acc, &x, &set);
    } else {
        decNumberDivide(&c->acc, &c->acc, &x, &set);
    }

    calc_error_t err = failure_kind(set.status);

    if (err != CALC_ERR_NONE) {
        fail(c, err);
        return err;
    }
    c->entry[0] = '\0';
    c->negative = false;
    c->typed = false; // what the operations leave is computed, not typed
    return CALC_ERR_NONE;
}

bool calc_digit(calc_t *c, int d)
{
    if (d < 0 || d > 9) {
        return false;
    }
    if (c->state == CALC_ERROR || c->just_eq) {
        calc_reset(c); // after a result and on the error page a digit starts a new expression
    }

    int len = (int)strlen(c->entry);

    if (len == 1 && c->entry[0] == '0') {
        c->entry[0] = (char)('0' + d); // "0" + 5 is "5", not "05"
        return true;
    }
    // The entry ends at CALC_ENTRY_MAX characters (what the screen shows of it), at the exponent of a function's
    // result (a digit after "1e40" would go into the exponent, which nobody typing a number means), and at
    // CALC_DIGITS digits that count (the zeros before the first other digit do not; zeros after 34 digits are
    // allowed: they make the number ten times bigger each, which the arithmetic keeps exactly)
    if (len >= CALC_ENTRY_MAX || strchr(c->entry, 'e') != NULL ||
        (entry_significant(c->entry) >= CALC_DIGITS && d != 0)) {
        return false;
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
        calc_reset(c); // a dot after a result starts a new number: 15 = . 5 is 0.5
    }
    if (strchr(c->entry, '.') != NULL || strchr(c->entry, 'e') != NULL) {
        return false; // one dot per number, and not into an exponent
    }

    int len = (int)strlen(c->entry);

    if (len >= CALC_ENTRY_MAX) {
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
        decNumberCopyNegate(&c->acc, &c->acc); // nothing typed over a result: the result itself flips, and what is
        c->state = CALC_ENTRY;                 // typed next goes on as a negative number (plan 1.5)
        c->negative = decNumberIsNegative(&c->acc);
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
            decNumber x; // the number typed becomes the left operand: "12" then + shows "12 +" over a big 12

            if (!entry_value(c, &x)) {
                fail(c, CALC_ERR_INVALID);
                return false;
            }
            decNumberCopy(&c->acc, &x);
            strcpy(c->typed_entry, c->entry); // as it was typed, for Back to put back
            c->typed_negative = c->negative;
            c->entry[0] = '\0';
            c->negative = false;
            c->typed = true;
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
            strcpy(c->entry, c->typed_entry);
            c->negative = c->typed_negative;
            decNumberZero(&c->acc);
            c->typed = false;
        }
        return true;
    }
    if (!decNumberIsZero(&c->acc)) {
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
    if (!decNumberIsZero(&c->acc)) {
        return CALC_BACK_AC; // the accumulated value / the result: AC clears it, the screen stays
    }
    return CALC_BACK_EXIT;
}

// The square root, lg and 10 to the power of: on the entry when there is one (the result becomes the entry, so
// "9 + 16 √ =" goes on with the 4), else on the result. Never with an operator waiting and nothing typed: the
// operator keeps waiting for its operand (false, the error sound)
bool calc_unary(calc_t *c, calc_unary_t op)
{
    if (c->state == CALC_ERROR) {
        return false;
    }

    decNumber x;
    bool from_entry = c->entry[0] != '\0';

    if (from_entry) {
        if (!entry_value(c, &x)) {
            fail(c, CALC_ERR_INVALID);
            return false;
        }
    } else {
        if (c->op != 0) {
            return false;
        }
        x = c->acc;
    }
    // lg of 0 has no value (the library's -Infinity would leak past the error handling, it does not set a status
    // flag); the square root and 10^0 of 0 have: 0 and 1
    if (op == CALC_UNARY_LOG10 && decNumberIsZero(&x)) {
        fail(c, CALC_ERR_INVALID);
        return false;
    }
    if (!from_entry && decNumberIsZero(&x)) {
        decNumberZero(&c->acc);
        c->state = CALC_RESULT;
        c->just_eq = true;
        return true;
    }

    decContext set;

    context(&set);
    if (op == CALC_UNARY_SQRT) {
        decNumberSquareRoot(&c->acc, &x, &set);
    } else if (op == CALC_UNARY_LOG10) {
        decNumberLog10(&c->acc, &x, &set);
    } else {
        decNumber ten;

        decNumberFromString(&ten, "10", &set);
        decNumberPower(&c->acc, &ten, &x, &set);
    }

    calc_error_t err = failure_kind(set.status);

    if (err != CALC_ERR_NONE) {
        fail(c, err);
        return false;
    }
    dec_fit(&c->acc, c->entry, CALC_ENTRY_MAX); // the result becomes the entry, sign and all: what follows works
    c->negative = c->entry[0] == '-';           // on it, every digit is there, and Back deletes it like typing
    if (c->negative) {
        memmove(c->entry, c->entry + 1, strlen(c->entry));
    }
    c->op = 0;
    c->state = CALC_ENTRY;
    c->just_eq = true;
    return true;
}

const char *calc_display(const calc_t *c, char *buf, size_t n)
{
    if (n < CALC_DISPLAY_MAX + 1) {
        return ""; // the entry takes up to CALC_DISPLAY_MAX characters and its end; the screen gives 40
    }
    if (c->state == CALC_ERROR) {
        // the word for what failed: a division by zero, an operation with no value, or everything out of range
        // (the screen picks the size)
        return text(c->err == CALC_ERR_ZERO   ? TEXT_CALC_DIV_ZERO
                    : c->err == CALC_ERR_INVALID ? TEXT_CALC_INVALID
                                                 : TEXT_CALC_OVERFLOW);
    }
    if (c->state == CALC_ENTRY && c->entry[0]) {
        char *o = buf;

        if (c->negative) {
            *o++ = '-';
        }
        for (const char *p = c->entry; *p != '\0'; p++) {
            *o++ = *p;
        }
        *o = '\0';
        return buf;
    }
    dec_fit(&c->acc, buf, CALC_DISPLAY_MAX);
    return buf;
}

const char *calc_expression(const calc_t *c, char *buf, size_t n)
{
    if (c->op == 0 || n < CALC_ROW_MAX + 1) {
        return ""; // nothing pending, or no room: the row stays empty
    }

    char acc[CALC_DISPLAY_MAX + 1];

    dec_fit(&c->acc, acc, 12); // the row is one small line: the value and the entry give each half of it

    char entry[14];
    int len = (int)strlen(c->entry);
    const char *from = c->entry;

    if (c->negative || len > 12) {
        entry[0] = '-';
    }
    if (len > 12) { // what was typed last is what matters: the first characters go
        from = c->entry + len - 12;
        len = 12;
    }
    memcpy(entry + (c->negative ? 1 : 0), from, (size_t)len + 1);

    char *o = buf;

    for (const char *p = acc; *p != '\0'; p++) {
        *o++ = *p;
    }
    *o++ = ' ';
    *o++ = c->op;
    if (c->negative || c->entry[0]) { // "12 +" while it waits, "12 + 3" (or "12 + -3") once digits come
        *o++ = ' ';
        for (const char *p = entry; *p != '\0'; p++) {
            *o++ = *p;
        }
    }
    *o = '\0';
    return buf;
}
