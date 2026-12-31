/*
 * Copyright (C) 2026 OpenDMR contributors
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

#include <stdio.h>
#include <string.h>
#include "scan_memories.h"
#include "custom_data.h"
#include "codeplug.h"
#include "codeplug_text.h"
#include "settings.h"
#include "vfo_screen.h"
#include "channel_details.h"
#include "freq_entry.h"
#include "text_entry.h"
#include "list_screen.h"
#include "ui.h"
#include "text.h"
#include "icons.h"
#include "sound.h"

#define SCAN_DWELL_STEPS 10

static scan_memory_t memories[SCAN_MEMORIES_MAX];
static int memory_count;
static bool loaded;
static int editing_index = -1;

static bool vfo_borrowed;
static int borrowed_vfo;
static codeplug_channel_t saved_vfo;

static void memories_load(void)
{
    if (loaded) {
        return;
    }
    loaded = true;
    memory_count = 0;
    memset(memories, 0xFF, sizeof(memories));
    if (!custom_data_read(CUSTOM_DATA_TYPE_SCAN_MEMORIES, (uint8_t *)memories, sizeof(memories))) {
        memset(memories, 0xFF, sizeof(memories));
        return;
    }
    for (int i = 0; i < SCAN_MEMORIES_MAX; i++) {
        if (memories[i].used == 1) {
            if (i != memory_count) {
                memories[memory_count] = memories[i];
            }
            memory_count++;
        }
    }
    for (int i = memory_count; i < SCAN_MEMORIES_MAX; i++) {
        memset(&memories[i], 0xFF, sizeof(memories[i]));
    }
}

static bool memories_save(void)
{
    for (int i = 0; i < memory_count; i++) {
        memories[i].used = 1;
    }
    for (int i = memory_count; i < SCAN_MEMORIES_MAX; i++) {
        memset(&memories[i], 0xFF, sizeof(memories[i]));
    }
    return custom_data_write(CUSTOM_DATA_TYPE_SCAN_MEMORIES, (const uint8_t *)memories, sizeof(memories));
}

static scan_memory_t *cur_mem(void)
{
    if ((editing_index < 0) || (editing_index >= memory_count)) {
        return NULL;
    }
    return &memories[editing_index];
}

static void mem_name_utf8(const scan_memory_t *m, char *buf, size_t size)
{
    codeplug_text_name(m->vfo.name, CODEPLUG_NAME_LENGTH, buf, size);
    if (buf[0] == '\0') {
        snprintf(buf, size, "Scan %d", (int)(m - memories) + 1);
    }
}

static void set_codeplug_name(char *dst, const char *src)
{
    memset(dst, 0xFF, CODEPLUG_NAME_LENGTH);
    size_t len = strlen(src);
    if (len > CODEPLUG_NAME_LENGTH) {
        len = CODEPLUG_NAME_LENGTH;
    }
    if (len > 0) {
        memcpy(dst, src, len);
    }
}

static char name_buf[CODEPLUG_NAME_LENGTH + 1];
static text_entry_t name_entry;
static bool name_ready;

static void name_edit_enter(void *arg)
{
    (void)arg;
    scan_memory_t *m = cur_mem();
    if (!m) {
        ui_pop();
        return;
    }
    mem_name_utf8(m, name_buf, sizeof(name_buf));
    text_entry_start(&name_entry, name_buf, CODEPLUG_NAME_LENGTH, false);
    name_ready = false;
    ui_timer_start(TEXT_ENTRY_TAP_MS);
}

static void name_edit_leave(void)
{
    ui_timer_stop();
    text_entry_commit(&name_entry);
    scan_memory_t *m = cur_mem();
    if (m) {
        set_codeplug_name(m->vfo.name, name_buf);
        if (!memories_save()) {
            ui_key_beep(SOUND_ERROR);
        }
    }
}

static bool name_edit_handle(const ui_event_t *ev)
{
    if ((ev->type == UI_EVENT_KEY_RELEASE) && (ev->key == UI_KEY_RED)) {
        if (!text_entry_back(&name_entry)) {
            ui_pop();
        } else {
            ui_redraw();
        }
        return true;
    }
    if (ev->type == UI_EVENT_KEY_PRESS) {
        name_ready = true;
    }
    if ((ev->type == UI_EVENT_KEY_RELEASE) && (ev->key == UI_KEY_GREEN)) {
        if (name_ready) {
            ui_pop();
        }
        name_ready = true;
        return true;
    }
    if (text_entry_handle(&name_entry, ev)) {
        ui_redraw();
        return true;
    }
    return false;
}

static void name_edit_draw(void)
{
    bars_draw_title(text(TEXT_NAME), NULL);
    list_view_row_t row = {
        .icon = ICONS_COUNT,
        .name = text(TEXT_NAME),
        .value = name_buf,
        .selected = true,
        .adjustable = false,
        .is_bool = false,
        .number = 0,
        .cursor = text_entry_cursor(&name_entry, 0),
    };
    list_view_draw_row(0, &row);
    bars_draw_keys(text(TEXT_UI_OK), text(TEXT_UI_DELETE));
}

static const ui_screen_t name_edit_screen = {
    .enter = name_edit_enter,
    .leave = name_edit_leave,
    .handle = name_edit_handle,
    .draw = name_edit_draw,
};

static void sync_borrowed_vfo(void)
{
    if (vfo_borrowed) {
        scan_memory_t *m = cur_mem();
        codeplug_channel_t *v = vfo_screen_vfo(borrowed_vfo);
        if (m) {
            char kept_name[CODEPLUG_NAME_LENGTH];
            memcpy(kept_name, m->vfo.name, CODEPLUG_NAME_LENGTH);
            m->vfo = *v;
            memcpy(m->vfo.name, kept_name, CODEPLUG_NAME_LENGTH);
            (void)memories_save();
        }
        *v = saved_vfo;
        vfo_borrowed = false;
    }
}

static void apply_memory_to_vfo(const scan_memory_t *m)
{
    int v = vfo_screen_current();
    codeplug_channel_t *dst = vfo_screen_vfo(v);
    uint8_t flag = dst->not_in_codeplug_flag;

    *dst = m->vfo;
    dst->not_in_codeplug_flag = flag;
    if ((dst->rx_freq < m->scan_low) || (dst->rx_freq > m->scan_high)) {
        dst->rx_freq = m->scan_low;
    }
    settings.vfo_scan_low[v] = m->scan_low;
    settings.vfo_scan_high[v] = m->scan_high;
    settings.scan_mode_pause = m->scan_mode_pause;
    settings.scan_delay = m->scan_delay;
    settings.scan_step_time = m->scan_step_time;
    vfo_screen_mark_changed(v);
}

static void item_start_select(void)
{
    sync_borrowed_vfo();
    scan_memory_t *m = cur_mem();
    if (!m) {
        return;
    }
    apply_memory_to_vfo(m);
    ui_home();
    vfo_screen_show();
    vfo_screen_start_scan();
}

static void item_name_format(char *buf, size_t size)
{
    scan_memory_t *m = cur_mem();
    if (m) {
        mem_name_utf8(m, buf, size);
    } else {
        buf[0] = '\0';
    }
}

static void item_name_select(void)
{
    ui_push(&name_edit_screen, NULL);
}

static void format_freq(uint32_t f, char *buf, size_t size)
{
    snprintf(buf, size, "%lu.%05lu", (unsigned long)(f / 100000), (unsigned long)(f % 100000));
}

static void change_limit(bool is_high, int direction, uint8_t modifiers)
{
    scan_memory_t *m = cur_mem();
    if (!m) {
        return;
    }
    uint32_t step = (modifiers & (UI_MODIFIER_SK1 | UI_MODIFIER_SK2)) ? vfo_screen_step_of(&m->vfo) : 100000U;
    uint32_t val = is_high ? m->scan_high : m->scan_low;

    if (direction > 0) {
        val += step;
    } else if (val > step) {
        val -= step;
    }
    uint32_t low = is_high ? m->scan_low : val;
    uint32_t high = is_high ? val : m->scan_high;
    if ((low < high) && codeplug_frequency_is_valid(low) && codeplug_frequency_is_valid(high)) {
        m->scan_low = low;
        m->scan_high = high;
        (void)memories_save();
    } else {
        ui_key_beep(SOUND_ERROR);
    }
}

static uint32_t get_low_now(void)
{
    scan_memory_t *m = cur_mem();
    return m ? m->scan_low : 14400000U;
}

static bool set_low_val(uint32_t f)
{
    scan_memory_t *m = cur_mem();
    if (!m || (f >= m->scan_high) || !codeplug_frequency_is_valid(f)) {
        ui_key_beep(SOUND_ERROR);
        return false;
    }
    m->scan_low = f;
    (void)memories_save();
    return true;
}

static uint32_t get_high_now(void)
{
    scan_memory_t *m = cur_mem();
    return m ? m->scan_high : 14600000U;
}

static bool set_high_val(uint32_t f)
{
    scan_memory_t *m = cur_mem();
    if (!m || (m->scan_low >= f) || !codeplug_frequency_is_valid(f)) {
        ui_key_beep(SOUND_ERROR);
        return false;
    }
    m->scan_high = f;
    (void)memories_save();
    return true;
}

static const freq_entry_t mem_low_entry = {TEXT_SCAN_FROM, get_low_now, set_low_val};
static const freq_entry_t mem_high_entry = {TEXT_SCAN_TO, get_high_now, set_high_val};

static void item_low_format(char *buf, size_t size)
{
    scan_memory_t *m = cur_mem();
    format_freq(m ? m->scan_low : 0, buf, size);
}

static void item_low_change(int dir, uint8_t mod)
{
    change_limit(false, dir, mod);
}

static void item_low_select(void)
{
    ui_push(&freq_entry_screen, (void *)&mem_low_entry);
}

static void item_high_format(char *buf, size_t size)
{
    scan_memory_t *m = cur_mem();
    format_freq(m ? m->scan_high : 0, buf, size);
}

static void item_high_change(int dir, uint8_t mod)
{
    change_limit(true, dir, mod);
}

static void item_high_select(void)
{
    ui_push(&freq_entry_screen, (void *)&mem_high_entry);
}

static void item_stop_mode_format(char *buf, size_t size)
{
    scan_memory_t *m = cur_mem();
    static const text_id_t modes[3] = {TEXT_HOLD, TEXT_PAUSE, TEXT_STOP};
    uint8_t mode = m ? (m->scan_mode_pause % 3) : 1;
    snprintf(buf, size, "%s", text(modes[mode]));
}

static void item_stop_mode_change(int dir, uint8_t mod)
{
    (void)mod;
    scan_memory_t *m = cur_mem();
    if (!m) {
        return;
    }
    int v = ((int)m->scan_mode_pause + dir + 3) % 3;
    m->scan_mode_pause = (uint8_t)v;
    (void)memories_save();
}

static void item_delay_format(char *buf, size_t size)
{
    scan_memory_t *m = cur_mem();
    snprintf(buf, size, "%u s", m ? (unsigned)m->scan_delay : 5U);
}

static void item_delay_change(int dir, uint8_t mod)
{
    (void)mod;
    scan_memory_t *m = cur_mem();
    if (!m) {
        return;
    }
    int v = (int)m->scan_delay + dir;
    v = (v < 1) ? 1 : ((v > 30) ? 30 : v);
    m->scan_delay = (uint8_t)v;
    (void)memories_save();
}

static void item_dwell_format(char *buf, size_t size)
{
    scan_memory_t *m = cur_mem();
    unsigned step = m ? (unsigned)m->scan_step_time : 0U;
    snprintf(buf, size, "%u ms", 20U + step * 10U);
}

static void item_dwell_change(int dir, uint8_t mod)
{
    (void)mod;
    scan_memory_t *m = cur_mem();
    if (!m) {
        return;
    }
    int v = (int)m->scan_step_time + dir;
    v = (v < 0) ? 0 : ((v >= SCAN_DWELL_STEPS) ? (SCAN_DWELL_STEPS - 1) : v);
    m->scan_step_time = (uint8_t)v;
    (void)memories_save();
}

static void item_vfo_params_format(char *buf, size_t size)
{
    sync_borrowed_vfo();
    scan_memory_t *m = cur_mem();
    if (m) {
        snprintf(buf, size, "%s", codeplug_mode_name(m->vfo.mode));
    } else {
        buf[0] = '\0';
    }
}

static void item_vfo_params_select(void)
{
    scan_memory_t *m = cur_mem();
    if (!m) {
        return;
    }
    borrowed_vfo = vfo_screen_current();
    codeplug_channel_t *v = vfo_screen_vfo(borrowed_vfo);
    saved_vfo = *v;
    *v = m->vfo;
    v->not_in_codeplug_flag = saved_vfo.not_in_codeplug_flag;
    vfo_borrowed = true;
    ui_push(&channel_details_screen, NULL);
}

static void item_delete_select(void)
{
    if ((editing_index < 0) || (editing_index >= memory_count)) {
        return;
    }
    for (int i = editing_index; i < (memory_count - 1); i++) {
        memories[i] = memories[i + 1];
    }
    memory_count--;
    editing_index = -1;
    if (!memories_save()) {
        ui_key_beep(SOUND_ERROR);
    } else {
        ui_key_beep(SOUND_ACK);
    }
    ui_pop();
}

static void mem_edit_leave(void)
{
    sync_borrowed_vfo();
}

static void item_empty_format(char *buf, size_t size)
{
    if (size) {
        buf[0] = 0;
    }
}
static void item_step_format(char *buf, size_t size)
{
    scan_memory_t *m = cur_mem();
    if (!m) {
        buf[0] = 0;
        return;
    }
    unsigned step = vfo_screen_step_of(&m->vfo);
    unsigned hundredths = step % 100;
    if (hundredths == 0) {
        snprintf(buf, size, "%u kHz", step / 100);
    } else if ((hundredths % 10) == 0) {
        snprintf(buf, size, "%u.%u kHz", step / 100, hundredths / 10);
    } else {
        snprintf(buf, size, "%u.%02u kHz", step / 100, hundredths);
    }
}

static void item_step_change(int dir, uint8_t mod)
{
    (void)mod;
    scan_memory_t *m = cur_mem();
    if (!m) {
        return;
    }
    int count = (int)vfo_screen_step_count(&m->vfo);
    int step = (int)((m->vfo.vfo_flag5 >> 4) % VFO_SCREEN_STEPS) + dir;
    step = (step < 0) ? 0 : ((step >= count) ? (count - 1) : step);
    m->vfo.vfo_flag5 = (uint8_t)((m->vfo.vfo_flag5 & 0x0F) | (step << 4));
    (void)memories_save();
}

static const ui_custom_t custom_start = {item_empty_format, NULL, item_start_select, false};
static const ui_custom_t custom_name = {item_name_format, NULL, item_name_select, false};
static const ui_custom_t custom_low = {item_low_format, item_low_change, item_low_select, false};
static const ui_custom_t custom_step = {item_step_format, item_step_change, NULL, false};
static const ui_custom_t custom_high = {item_high_format, item_high_change, item_high_select, false};
static const ui_custom_t custom_stop = {item_stop_mode_format, item_stop_mode_change, NULL, false};
static const ui_custom_t custom_delay = {item_delay_format, item_delay_change, NULL, false};
static const ui_custom_t custom_dwell = {item_dwell_format, item_dwell_change, NULL, false};
static const ui_custom_t custom_vfo = {item_vfo_params_format, NULL, item_vfo_params_select, false};
static const ui_custom_t custom_delete = {item_empty_format, NULL, item_delete_select, false};

static const ui_item_t mem_edit_items[] = {
    {TEXT_SCAN, ICONS_SCAN, UI_ITEM_CUSTOM, &custom_start, NULL},
    {TEXT_NAME, ICONS_COUNT, UI_ITEM_CUSTOM, &custom_name, NULL},
    {TEXT_SCAN_FROM, ICONS_COUNT, UI_ITEM_CUSTOM, &custom_low, NULL},
    {TEXT_SCAN_TO, ICONS_COUNT, UI_ITEM_CUSTOM, &custom_high, NULL},
    {TEXT_STEPFREQ, ICONS_COUNT, UI_ITEM_CUSTOM, &custom_step, NULL},
    {TEXT_SCAN_MODE, ICONS_COUNT, UI_ITEM_CUSTOM, &custom_stop, NULL},
    {TEXT_SCAN_DELAY, ICONS_COUNT, UI_ITEM_CUSTOM, &custom_delay, NULL},
    {TEXT_SCAN_DWELL_TIME, ICONS_COUNT, UI_ITEM_CUSTOM, &custom_dwell, NULL},
    {TEXT_CHANNEL_DETAILS, ICONS_COUNT, UI_ITEM_CUSTOM, &custom_vfo, NULL},
    {TEXT_UI_DELETE, ICONS_COUNT, UI_ITEM_CUSTOM, &custom_delete, NULL},
};

static const ui_list_t mem_edit_list = {
    .title = TEXT_SCAN_MEMORIES,
    .items = mem_edit_items,
    .count = (uint8_t)(sizeof(mem_edit_items) / sizeof(mem_edit_items[0])),
    .leave = mem_edit_leave,
};

static int list_count(void)
{
    memories_load();
    return (memory_count < SCAN_MEMORIES_MAX) ? (memory_count + 1) : memory_count;
}

static int list_current(void)
{
    memories_load();
    if (vfo_borrowed) {
        codeplug_channel_t *v = vfo_screen_vfo(borrowed_vfo);
        *v = saved_vfo;
        vfo_borrowed = false;
    }
    return 0;
}

static void list_name(int index, char *buf, size_t size)
{
    memories_load();
    if (index == 0 && memory_count < SCAN_MEMORIES_MAX) {
        snprintf(buf, size, "+ %s", text(TEXT_ADD));
        return;
    }
    int idx = (memory_count < SCAN_MEMORIES_MAX) ? (index - 1) : index;
    if ((idx >= 0) && (idx < memory_count)) {
        mem_name_utf8(&memories[idx], buf, size);
    }
}

static void list_value(int index, char *buf, size_t size)
{
    memories_load();
    buf[0] = '\0';
    if (index == 0 && memory_count < SCAN_MEMORIES_MAX) {
        return;
    }
    int idx = (memory_count < SCAN_MEMORIES_MAX) ? (index - 1) : index;
    if ((idx >= 0) && (idx < memory_count)) {
        snprintf(buf, size, "%lu-%lu", (unsigned long)(memories[idx].scan_low / 100000),
                 (unsigned long)(memories[idx].scan_high / 100000));
    }
}

static void create_new_memory(void)
{
    if (memory_count >= SCAN_MEMORIES_MAX) {
        ui_key_beep(SOUND_ERROR);
        return;
    }
    int v = vfo_screen_current();
    const codeplug_channel_t *src = vfo_screen_vfo(v);
    scan_memory_t *m = &memories[memory_count];

    memset(m, 0, sizeof(*m));
    m->used = 1;
    m->vfo = *src;
    char def_name[CODEPLUG_NAME_LENGTH + 1];
    snprintf(def_name, sizeof(def_name), "Scan %d", memory_count + 1);
    set_codeplug_name(m->vfo.name, def_name);

    uint32_t low = settings.vfo_scan_low[v];
    uint32_t high = settings.vfo_scan_high[v];
    if ((low >= high) || !codeplug_frequency_is_valid(low) || !codeplug_frequency_is_valid(high)) {
        low = src->rx_freq;
        high = src->rx_freq + 200000U;
        if (!codeplug_frequency_is_valid(high)) {
            high = src->rx_freq;
        }
    }
    m->scan_low = low;
    m->scan_high = high;
    m->scan_mode_pause = settings.scan_mode_pause;
    m->scan_delay = settings.scan_delay;
    m->scan_step_time = settings.scan_step_time;

    editing_index = memory_count;
    memory_count++;
    if (!memories_save()) {
        ui_key_beep(SOUND_ERROR);
    }
    ui_push(&list_screen, (void *)&mem_edit_list);
}

static void list_pick(int index)
{
    memories_load();
    if (index == 0 && memory_count < SCAN_MEMORIES_MAX) {
        create_new_memory();
        return;
    }
    int idx = (memory_count < SCAN_MEMORIES_MAX) ? (index - 1) : index;
    if ((idx >= 0) && (idx < memory_count)) {
        editing_index = idx;
        ui_push(&list_screen, (void *)&mem_edit_list);
    }
}

const ui_pick_list_t scan_memories_list = {
    .title = TEXT_SCAN_MEMORIES,
    .icon = ICONS_SCAN,
    .count = list_count,
    .current = list_current,
    .name = list_name,
    .value = list_value,
    .pick = list_pick,
    .action = TEXT_UI_SELECT,
};
