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
 * OpenDMR: P25 multisite diagnostic screen (pick list of neighbour sites).
 *
 * Pushed from the channel grid's "P25 Sites >" action when Multisite is on.  The list is filled by the receiver
 * as it decodes ADJ_STS_BCAST on the current control channel (p25_radio.c).  The left key tunes to the selected
 * site and closes the screen; the radio stays there and follows its grants normally.
 */

#include <stdio.h>
#include "codeplug.h"
#include "list_screen.h"
#include "text.h"
#include "ui.h"
#include "p25_radio.h"
#include "sound.h"

static int count(void)
{
    return p25_radio_sites_count();
}

static void name(int index, char *buffer, size_t size)
{
    p25_site_view_t s;

    if (p25_radio_site_get(index, &s)) {
        snprintf(buffer, size, "RFSS:%02X Site:%02X", s.rfss, s.site);
    } else {
        buffer[0] = '\0';
    }
}

static void value(int index, char *buffer, size_t size)
{
    p25_site_view_t s;

    if (!p25_radio_site_get(index, &s)) {
        buffer[0] = '\0';
        return;
    }
    if (s.rx_frequency == 0) {
        snprintf(buffer, size, "No plan");
    } else {
        snprintf(buffer, size, "%lu.%05lu",
                 (unsigned long)(s.rx_frequency / 100000),
                 (unsigned long)(s.rx_frequency % 100000));
    }
}

static void pick(int index)
{
    if (p25_radio_site_select(index)) {
        ui_pop(); // back to the channel screen, which shows the new CC
    } else {
        ui_key_beep(SOUND_ERROR);
    }
}

const ui_pick_list_t p25_sites_list = {
    .title = TEXT_P25_SITES,
    .icon = ICONS_COUNT,
    .count = count,
    .name = name,
    .value = value,
    .pick = pick,
    .action = TEXT_P25_SITES_SELECT,
};
