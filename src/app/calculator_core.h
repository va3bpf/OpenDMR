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

#ifndef DM32_CALCULATOR_CORE_H
#define DM32_CALCULATOR_CORE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// A decimal fixed point number: value = mant x 10^exp, |mant| < 1000000000 (9 significant digits). Only int64_t
// ever holds a product of two of them, and that cannot overflow (9.99e17 < 9.22e18)
typedef struct {
    int32_t mant;
    int8_t  exp;
} dec_t;

typedef enum {
    CALC_ENTRY,  // a number is being typed (entry), or one is pending over acc behind an operator
    CALC_RESULT, // the display is the result of a '=' (acc), no operator pending
    CALC_ERROR   // the last operation failed; what went wrong is in err
} calc_state_t;

// What kind of failure put the state on CALC_ERROR: the display picks the word for it
typedef enum {
    CALC_ERR_NONE = 0,
    CALC_ERR_RANGE, // the value left the 1e-99 .. 1e99 window (a chain of operations too big or too small)
    CALC_ERR_ZERO   // a division by zero
} calc_error_t;

// What a short press of Back does right now (calc_back_kind()): the bottom bar's right label and the action of
// calc_back() come from the same judgement, so the bar never promises something Back does not do
typedef enum {
    CALC_BACK_DELETE, // an entry: its last character goes
    CALC_BACK_CANCEL, // a pending operator ("12 +"): taken back; a left operand the user typed goes back into
                      // the entry and the backspacing continues on it, a computed result stays shown
    CALC_BACK_AC,     // the error page, or a computed result (not 0) with nothing typed or pending: cleared
                      // to 0, the screen stays
    CALC_BACK_EXIT    // nothing left to undo (the display is 0): the screen pops
} calc_back_kind_t;

typedef struct {
    char         entry[12];  // what is being typed: digits and one '.', "" = nothing; the sign lives in negative
    bool         negative;   // the sign of the entry, or of the number being started
    dec_t        acc;        // the accumulated value: the left operand, and the result after '='
    bool         typed;      // acc is what the user typed (committed by an operator), not a computed result:
                             // Back unwinds it into the entry; a computed result only ACs
    char         op;         // the pending operator: 0 / '+' / '-' / '*' / '/'
    calc_state_t state;
    calc_error_t err;        // CALC_ERR_NONE, or what failed while state is CALC_ERROR
    bool         just_eq;    // the display is a fresh '=' result: the next digit starts a new expression
} calc_t;

void calc_reset(calc_t *c);

// The actions. true: taken (the screen draws again); false: not valid here (the screen plays the error sound and
// draws nothing) — the same call never both changes the state and plays the error sound
bool calc_digit(calc_t *c, int d);    // 0..9
bool calc_dot(calc_t *c);             // one per number, "0." when the entry is empty
bool calc_sign(calc_t *c);            // ±: the entry, or the result on its own, or the sign of the number to come
bool calc_eq(calc_t *c);              // settles a pending operator; without one it does nothing (no repeat)
bool calc_set_op(calc_t *c, char op); // '+', '-', '*', '/': settles a pending one first, else replaces / just sets
void calc_ac(calc_t *c);              // everything back to 0: long OK, or Back on the error page
bool calc_back(calc_t *c);            // one step back; false: nothing to undo, the screen pops (ui_pop())

calc_back_kind_t calc_back_kind(const calc_t *c);
bool             calc_is_error(const calc_t *c);
char             calc_pending_op(const calc_t *c);  // the operator waiting for its right operand, 0: none
const char      *calc_display(const calc_t *c, char *buf, size_t n);    // the big line; n >= 24
const char      *calc_expression(const calc_t *c, char *buf, size_t n); // the small line above: "12 +" / "12 + 3"; n >= 48

#endif /* DM32_CALCULATOR_CORE_H */
