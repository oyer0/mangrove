/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Deterministic framebuffer-pixel fixture for the production terminal source. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../shared/host_thread.h"
#include <spinlock.h>
#include <timer.h>
#include <terminal_kernel.h>

#ifndef TERMINAL_RENDER_SOURCE
#define TERMINAL_RENDER_SOURCE "../../kernel/src/terminal.c"
#endif
#include TERMINAL_RENDER_SOURCE
#include <mg/line_editor.h>
#include <mg/object.h>

static terminal_output_state_t test_output_state;
#define terminal_write_for_process(pid, buffer, length) \
    terminal_write_for_process_state((pid), &test_output_state, (buffer), \
                                     (length))

typedef struct {
    u64 glyphs;
    u64 copied_bytes;
    u32 flushes;
} render_measurement_t;

typedef struct {
    bool cursor_visible;
    u32 cursor_phys_row;
    u32 cursor_col;
    u32 drawn_codepoint;
    u32 drawn_x;
    u32 drawn_y;
    u32 drawn_foreground;
    u32 drawn_background;
    u32 cell_codepoint;
    u8 cell_foreground;
    u8 cell_background;
} presented_frame_t;

#define EDITOR_TEST_PID 7U
#define EDITOR_TEST_INPUT_CAPACITY 256U

static const char *editor_test_input;
static usize editor_test_input_length;
static usize editor_test_input_offset;
static mg_terminal_key_event_t editor_test_key_events[
    EDITOR_TEST_INPUT_CAPACITY];
static usize editor_test_key_event_count;
static usize editor_test_key_event_offset;
static render_measurement_t editor_test_reads[EDITOR_TEST_INPUT_CAPACITY + 1U];
static usize editor_test_read_count;
static u32 flush_calls;
static bool clear_screen_called;
static u32 clear_screen_row;
static u32 clear_screen_column;
static presented_frame_t presented_frames[TERMINAL_BUFFER_ROWS];
static kernel_thread_t mock_input_thread;
static bool mock_raw_input;
static bool mock_raw_input_includes_cooked;
static u32 preserving_release_count;
static terminal_key_event_t terminal_test_events[EDITOR_TEST_INPUT_CAPACITY];
static usize terminal_test_event_count;
static usize terminal_test_event_offset;
static u32 terminal_test_waits[EDITOR_TEST_INPUT_CAPACITY + 1U];
static usize terminal_test_wait_count;
static bool terminal_test_timeout_when_empty;

kernel_thread_t *thread_current(void)
{
    return &mock_input_thread;
}

kernel_thread_t *thread_create_with_priority(const char *name,
                                             thread_entry_t entry,
                                             void *argument,
                                             thread_priority_t priority)
{
    (void)name;
    (void)entry;
    (void)argument;
    (void)priority;
    return NULL;
}

bool scheduler_sleep(u64 milliseconds)
{
    (void)milliseconds;
    return false;
}

bool scheduler_yield(void)
{
    return false;
}

static render_measurement_t render_measurement(void)
{
    render_measurement_t result = {
        stats.glyph_render_count,
        stats.vram_bytes_copied,
        flush_calls,
    };
    return result;
}

mg_result_t object_read(mg_handle_t handle, void *buffer, usize length)
{
    usize count;
    if (handle != MG_STDIN_HANDLE || !buffer || length != 1U)
        return MG_ERR_BAD_ARGUMENT;
    if (editor_test_read_count < EDITOR_TEST_INPUT_CAPACITY + 1U)
        editor_test_reads[editor_test_read_count++] = render_measurement();
    if (editor_test_input_offset >= editor_test_input_length) return 0;
    count = editor_test_input_length - editor_test_input_offset;
    if (count > length) count = length;
    memcpy(buffer, editor_test_input + editor_test_input_offset, count);
    editor_test_input_offset += count;
    return (mg_result_t)count;
}

mg_result_t object_write_all(mg_handle_t handle, const void *buffer,
                             usize length)
{
    if (handle != MG_STDOUT_HANDLE) return MG_ERR_BAD_ARGUMENT;
    return (mg_result_t)terminal_write_for_process(
        EDITOR_TEST_PID, buffer, length);
}

mg_result_t console_write(const void *buffer, usize length)
{
    return (mg_result_t)terminal_write_for_process(
        EDITOR_TEST_PID, buffer, length);
}

mg_result_t console_write_literal(const void *buffer, usize length)
{
    return (mg_result_t)terminal_write_literal_for_process(
        EDITOR_TEST_PID, &test_output_state, (const char *)buffer, length);
}

int command_print_help(const char *argv0)
{
    (void)argv0;
    return 0;
}

void command_usage_error(const char *argv0, const char *usage,
                         const char *option)
{
    (void)argv0;
    (void)usage;
    (void)option;
}

int say_main(int argc, char **argv);

mg_result_t terminal_update_begin(void)
{
    return terminal_begin_batch_for_process(EDITOR_TEST_PID)
        ? MG_OK : MG_ERR_ACCESS_DENIED;
}

mg_result_t terminal_update_end(void)
{
    return terminal_end_batch_for_process(EDITOR_TEST_PID)
        ? MG_OK : MG_ERR_ACCESS_DENIED;
}

mg_result_t terminal_prepare_input_line(void)
{
    return terminal_prepare_input_line_for_process(EDITOR_TEST_PID)
        ? MG_OK : MG_ERR_ACCESS_DENIED;
}

mg_result_t terminal_input_cursor(u32 offset, u32 extent)
{
    return terminal_input_cursor_for_process(EDITOR_TEST_PID, offset, extent)
        ? MG_OK : MG_ERR_ACCESS_DENIED;
}

mg_result_t terminal_write_styled(const void *buffer, usize length,
                                  mg_terminal_color_t foreground,
                                  mg_terminal_color_t background)
{
    return (mg_result_t)terminal_write_styled_for_process(
        EDITOR_TEST_PID, buffer, length, foreground, background);
}

mg_result_t terminal_cursor_set_visible(bool visible)
{
    return terminal_set_cursor_visible(visible) ? MG_OK : MG_ERR_ACCESS_DENIED;
}

mg_result_t terminal_overlay_clear(void)
{
    return terminal_overlay_clear_for_process(EDITOR_TEST_PID)
        ? MG_OK : MG_ERR_ACCESS_DENIED;
}

mg_result_t terminal_clear_line(void)
{
    return terminal_clear_current_line() ? MG_OK : MG_ERR_ACCESS_DENIED;
}

mg_result_t terminal_clear_screen(void)
{
    static const char sequence[] = "\x1b[se\x1b[p";
    assert(terminal_write_for_process(EDITOR_TEST_PID, sequence,
        sizeof(sequence) - 1U) == (i64)(sizeof(sequence) - 1U));
    clear_screen_called = true;
    clear_screen_row = phys_to_screen_row(terminal.cursor_phys_row);
    clear_screen_column = terminal.cursor_col;
    return MG_OK;
}

mg_result_t terminal_input_raw(bool enabled)
{
    (void)enabled;
    return MG_OK;
}

mg_result_t terminal_read_key_event(u32 timeout_ms,
                                    mg_terminal_key_event_t *out_event)
{
    (void)timeout_ms;
    if (!out_event) return MG_ERR_BAD_ARGUMENT;
    if (editor_test_key_event_offset >= editor_test_key_event_count)
        return MG_ERR_END_OF_FILE;
    *out_event = editor_test_key_events[editor_test_key_event_offset++];
    return MG_OK;
}

static void set_editor_test_input(const char *input)
{
    editor_test_input = input;
    editor_test_input_length = strlen(input);
    editor_test_input_offset = 0;
    editor_test_read_count = 0;
}

static void set_editor_test_key_events(
    const mg_terminal_key_event_t *events, usize count)
{
    assert(count <= EDITOR_TEST_INPUT_CAPACITY);
    assert(events || count == 0U);
    if (count)
        memcpy(editor_test_key_events, events,
               count * sizeof(editor_test_key_events[0]));
    editor_test_key_event_count = count;
    editor_test_key_event_offset = 0U;
}

static mg_result_t replace_with_completion(mg_line_editor_t *editor,
                                            void *context)
{
    const char *replacement = context;
    usize length = strlen(replacement);
    if (length >= editor->capacity) return MG_ERR_BUFFER_TOO_SMALL;
    memcpy(editor->buffer, replacement, length + 1U);
    editor->length = length;
    editor->cursor = length;
    return MG_OK;
}

static mg_result_t replace_after_clearing_prompt(mg_line_editor_t *editor,
                                                 void *context)
{
    mg_result_t result = line_editor_clear_line(editor);
    if (result < 0) return result;
    return replace_with_completion(editor, context);
}

static u32 mock_width;
static u32 mock_height;
static u32 mock_font_width = 8U;
static u32 mock_font_height = 16U;
static u32 *pixel_backbuffer;
static u32 *pixel_display;
static u32 drawn_codepoint;
static u32 drawn_x;
static u32 drawn_y;
static u32 drawn_foreground;
static u32 drawn_background;
static u64 mock_time;
static u32 flushed_start[TERMINAL_BUFFER_ROWS];
static u32 flushed_height[TERMINAL_BUFFER_ROWS];

void spinlock_init(spinlock_t *lock)
{
    __atomic_store_n(&lock->value, 0U, __ATOMIC_RELAXED);
}
u64 spin_lock_irqsave(spinlock_t *lock)
{
    assert(lock);
    while (__atomic_exchange_n(&lock->value, 1U, __ATOMIC_ACQUIRE)) { }
    return 0;
}
void spin_unlock_irqrestore(spinlock_t *lock, u64 flags)
{
    (void)flags;
    assert(lock && __atomic_load_n(&lock->value, __ATOMIC_RELAXED));
    __atomic_store_n(&lock->value, 0U, __ATOMIC_RELEASE);
}

void mutex_init(mutex_t *mutex)
{
    spinlock_init(&mutex->state_lock);
    mutex->owner = NULL;
    mutex->wait_head = NULL;
    mutex->wait_tail = NULL;
}

bool mutex_lock(mutex_t *mutex)
{
    if (!mutex) return false;
    u64 flags = spin_lock_irqsave(&mutex->state_lock);
    if (mutex->owner) {
        spin_unlock_irqrestore(&mutex->state_lock, flags);
        return false;
    }
    mutex->owner = (struct kernel_thread *)(uintptr_t)1U;
    spin_unlock_irqrestore(&mutex->state_lock, flags);
    return true;
}

bool mutex_unlock(mutex_t *mutex)
{
    if (!mutex) return false;
    u64 flags = spin_lock_irqsave(&mutex->state_lock);
    if (mutex->owner != (struct kernel_thread *)(uintptr_t)1U) {
        spin_unlock_irqrestore(&mutex->state_lock, flags);
        return false;
    }
    mutex->owner = NULL;
    spin_unlock_irqrestore(&mutex->state_lock, flags);
    return true;
}

void *kmalloc(usize size) { return malloc(size); }
void kfree(void *pointer) { free(pointer); }

u64 timer_uptime_ms(void) { return ++mock_time; }
u32 font_width(void) { return mock_font_width; }
u32 font_height(void) { return mock_font_height; }
u32 framebuffer_pitch(void) { return mock_width; }
void framebuffer_put_pixel(u32 x, u32 y, u32 color)
{
    if (x < mock_width && y < mock_height)
        pixel_backbuffer[(usize)y * mock_width + x] = color;
}
void framebuffer_fill_rows(u32 start, u32 count, u32 color)
{
    if (start >= mock_height) return;
    if (count > mock_height - start) count = mock_height - start;
    for (usize pixel = (usize)start * mock_width;
         pixel < (usize)(start + count) * mock_width; pixel++)
        pixel_backbuffer[pixel] = color;
}
void framebuffer_copy_rows(u32 destination, u32 source, u32 count)
{
    assert(destination <= mock_height && source <= mock_height);
    assert(count <= mock_height - destination && count <= mock_height - source);
    memmove(pixel_backbuffer + (usize)destination * mock_width,
            pixel_backbuffer + (usize)source * mock_width,
            (usize)count * mock_width * sizeof(u32));
}
static void record_flush(u32 start, u32 count)
{
    if (flush_calls < TERMINAL_BUFFER_ROWS) {
        presented_frame_t *frame = &presented_frames[flush_calls];
        u32 column = terminal_cursor_display_column();
        terminal_cell_t *cell = terminal_cell_at(terminal.cursor_phys_row,
                                                  column);
        flushed_start[flush_calls] = start;
        flushed_height[flush_calls] = count;
        frame->cursor_visible = terminal.cursor_visible;
        frame->cursor_phys_row = terminal.cursor_phys_row;
        frame->cursor_col = terminal.cursor_col;
        frame->drawn_codepoint = drawn_codepoint;
        frame->drawn_x = drawn_x;
        frame->drawn_y = drawn_y;
        frame->drawn_foreground = drawn_foreground;
        frame->drawn_background = drawn_background;
        frame->cell_codepoint = cell ? cell->codepoint : 0;
        frame->cell_foreground = cell ? cell->fg_color : 0;
        frame->cell_background = cell ? cell->bg_color : 0;
    }
    flush_calls++;
}
void framebuffer_flush_rows(u32 start, u32 count)
{
    assert(start <= mock_height && count <= mock_height - start);
    memcpy(pixel_display + (usize)start * mock_width,
           pixel_backbuffer + (usize)start * mock_width,
           (usize)count * mock_width * sizeof(u32));
    record_flush(start, count);
}
void framebuffer_flush_rect(u32 x, u32 y, u32 width, u32 height)
{
    assert(x <= mock_width && y <= mock_height);
    assert(width <= mock_width - x && height <= mock_height - y);
    for (u32 row = 0; row < height; row++)
        memcpy(pixel_display + (usize)(y + row) * mock_width + x,
               pixel_backbuffer + (usize)(y + row) * mock_width + x,
               width * sizeof(u32));
    record_flush(y, height);
}
bool console_set_raw_input(bool enabled, struct kernel_thread *owner)
{
    (void)owner;
    mock_raw_input = enabled;
    if (enabled) mock_raw_input_includes_cooked = false;
    return true;
}

bool console_set_raw_input_with_cooked_bytes(bool enabled,
                                             struct kernel_thread *owner)
{
    (void)owner;
    mock_raw_input = enabled;
    mock_raw_input_includes_cooked = enabled;
    return true;
}

bool console_set_raw_input_preserving_text(bool enabled,
                                           struct kernel_thread *owner)
{
    (void)owner;
    mock_raw_input = enabled;
    if (!enabled) {
        mock_raw_input_includes_cooked = false;
        preserving_release_count++;
    }
    return true;
}

static unsigned cooked_discard_count;

void console_discard_cooked_input(void)
{
    assert(__atomic_load_n(&terminal_lock.value, __ATOMIC_RELAXED) != 0U);
    cooked_discard_count++;
}

i64 console_read_key_event(u32 timeout_ms, terminal_key_event_t *event)
{
    assert(__atomic_load_n(&terminal_lock.value, __ATOMIC_RELAXED) == 0U);
    if (!event) return MG_ERR_BAD_ARGUMENT;
    if (terminal_test_wait_count < EDITOR_TEST_INPUT_CAPACITY + 1U)
        terminal_test_waits[terminal_test_wait_count++] = timeout_ms;
    if (terminal_test_event_offset >= terminal_test_event_count) {
        if (terminal_test_timeout_when_empty && timeout_ms != 0U) {
            mock_time += timeout_ms;
            return MG_ERR_TIMEOUT;
        }
        return MG_ERR_WOULD_BLOCK;
    }
    *event = terminal_test_events[terminal_test_event_offset++];
    return MG_OK;
}

static void set_terminal_test_events(const terminal_key_event_t *events,
                                     usize count)
{
    assert(count <= EDITOR_TEST_INPUT_CAPACITY);
    assert(events || count == 0U);
    if (count)
        memcpy(terminal_test_events, events,
               count * sizeof(terminal_test_events[0]));
    terminal_test_event_count = count;
    terminal_test_event_offset = 0U;
    terminal_test_wait_count = 0U;
}
/* A deterministic cell glyph model makes foreground/background inversion and
 * stale overlay pixels observable. Font lookup itself is qualified elsewhere. */
static bool glyph_ink(u32 codepoint, u32 x, u32 y)
{
    return codepoint != ' ' && x > 0U && x < 7U && y > 1U && y < 14U &&
           (x == 1U || y == 2U || ((codepoint >> ((x + y) % 7U)) & 1U));
}

void draw_codepoint(u32 codepoint, u32 x, u32 y, u32 foreground,
                    u32 background)
{
    drawn_codepoint = codepoint;
    drawn_x = x;
    drawn_y = y;
    drawn_foreground = foreground;
    drawn_background = background;
    for (u32 dy = 0; dy < font_height() && y + dy < mock_height; dy++)
        for (u32 dx = 0; dx < font_width() && x + dx < mock_width; dx++)
            pixel_backbuffer[(usize)(y + dy) * mock_width + x + dx] =
                glyph_ink(codepoint, dx, dy) ? foreground : background;
}

static void initialize_with_font(u32 width, u32 height, u32 glyph_width,
                                 u32 glyph_height)
{
    BOOT_INFO boot = {0};

    free(pixel_backbuffer);
    free(pixel_display);
    pixel_backbuffer = calloc((usize)width * height, sizeof(u32));
    pixel_display = calloc((usize)width * height, sizeof(u32));
    assert(pixel_backbuffer && pixel_display);
    mock_width = width;
    mock_height = height;
    mock_font_width = glyph_width;
    mock_font_height = glyph_height;
    boot.FramebufferWidth = width;
    boot.FramebufferHeight = height;
    boot.PixelsPerScanLine = width;
    terminal_init(&boot);
    terminal_output_state_init(&test_output_state);
    terminal_reset_stats();
    flush_calls = 0;
    editor_test_key_event_count = 0U;
    editor_test_key_event_offset = 0U;
    terminal_test_event_count = 0U;
    terminal_test_event_offset = 0U;
    terminal_test_wait_count = 0U;
    terminal_test_timeout_when_empty = false;
    clear_screen_called = false;
    drawn_codepoint = 0;
    drawn_x = drawn_y = 0;
    drawn_foreground = drawn_background = 0;
}

static void initialize(u32 width, u32 height)
{
    initialize_with_font(width, height, 8U, 16U);
}

static void assert_pixels_match_cells(void);
static void assert_cursor_at(u32 row, u32 column);
static terminal_cell_t *screen_cell(u32 row, u32 column);

static void test_startup_cursor_hidden_until_input(void)
{
    initialize(640U, 240U);
    assert(!terminal.cursor_enabled);
    assert(!terminal.cursor_visible);

    assert(terminal_write_for_process(1U, "boot", 4U) == 4);
    assert(!terminal.cursor_enabled);
    assert(!terminal.cursor_visible);
    terminal_clear();
    assert(!terminal.cursor_enabled);
    assert(!terminal.cursor_visible);

    assert(terminal_set_cursor_visible(true));
    assert(terminal.cursor_enabled);
    assert(terminal.cursor_visible);
    assert(terminal_set_cursor_visible(false));
    assert(!terminal.cursor_enabled);
    assert(!terminal.cursor_visible);
}

static void test_kernel_diagnostics_use_owned_console_ring(void)
{
    static const char diagnostic[] = "37 [PASS] xHCI\n";
    u8 saved_foreground;
    u8 saved_background;
    u32 flushes_before;

    initialize(640U, 240U);
    saved_foreground = terminal.fg_color;
    saved_background = terminal.bg_color;
    flushes_before = flush_calls;
    assert(terminal_kernel_output_begin());
    assert(terminal_write_kernel_styled(diagnostic,
        sizeof(diagnostic) - 1U, TERMINAL_COLOR_GREEN,
        TERMINAL_COLOR_BLACK));
    assert(flush_calls == flushes_before);
    assert(screen_cell(0U, 0U)->codepoint == '3');
    assert(screen_cell(0U, 0U)->fg_color == TERMINAL_COLOR_GREEN);
    assert(screen_cell(0U, 0U)->bg_color == TERMINAL_COLOR_BLACK);
    assert(phys_to_screen_row(terminal.cursor_phys_row) == 1U);
    assert(terminal.cursor_col == 0U);
    assert(terminal.fg_color == saved_foreground);
    assert(terminal.bg_color == saved_background);
    terminal_kernel_output_end();
    assert(flush_calls > flushes_before);
    assert_pixels_match_cells();

    assert(terminal_alternate_enter_process(7U));
    assert(!terminal_kernel_output_begin());
    assert(!terminal_write_kernel_styled(diagnostic,
        sizeof(diagnostic) - 1U, TERMINAL_COLOR_GREEN,
        TERMINAL_COLOR_BLACK));
    assert(screen_cell(0U, 0U)->codepoint == ' ');
    assert(terminal_alternate_leave_process(7U));
    assert(screen_cell(0U, 0U)->codepoint == '3');
    assert_pixels_match_cells();
}

static void test_terminal_clear_erases_retained_session_rows(void)
{
    char output[1200];
    for (u32 index = 0; index < sizeof(output) / 2U; index++) {
        output[index * 2U] = 'X';
        output[index * 2U + 1U] = '\n';
    }
    for (u32 visible = 0; visible < 2U; visible++) {
        initialize(116U, 92U); /* Twelve columns by four visible rows. */
        assert(terminal_set_cursor_visible(visible != 0U));
        assert(terminal_write_for_process(7U, output, sizeof(output)) ==
               (i64)sizeof(output));
        assert(terminal.top_row_idx != 0U);
        bool retained_content = false;
        for (u32 row = 0; row < TERMINAL_BUFFER_ROWS; row++) {
            terminal_cell_t *cell = terminal_cell_at(row, 0U);
            if (cell && cell->codepoint != ' ') retained_content = true;
        }
        assert(retained_content);

        terminal_clear();
        assert(terminal.top_row_idx == 0U &&
               terminal.cursor_phys_row == 0U && terminal.cursor_col == 0U);
        for (u32 row = 0; row < TERMINAL_BUFFER_ROWS; row++) {
            for (u32 column = 0; column < terminal.visible_cols; column++) {
                terminal_cell_t *cell = terminal_cell_at(row, column);
                assert(cell && cell->codepoint == ' ' &&
                       cell->bg_color == terminal.bg_color);
            }
        }
        assert_pixels_match_cells();
    }
}

static terminal_key_event_t scroll_event(u32 keycode, u32 modifiers,
                                         u32 flags)
{
    terminal_key_event_t event = {0};
    event.keycode = keycode;
    event.modifiers = modifiers;
    event.flags = flags;
    return event;
}

static void write_scroll_rows(u32 count, char marker)
{
    char rows[4096];
    usize length = 0U;

    assert(count <= sizeof(rows) / 2U);
    for (u32 index = 0U; index < count; index++) {
        rows[length++] = marker;
        rows[length++] = '\n';
    }
    assert(terminal_write_for_process(7U, rows, length) == (i64)length);
}

static i64 read_scroll_event(const terminal_key_event_t *event,
                             terminal_key_event_t *returned)
{
    set_terminal_test_events(event, 1U);
    return terminal_read_key_event_legacy_for_process(7U, 0U, returned);
}

static void test_ctrl_c_key_event_compatibility(void)
{
    const u32 modifiers[] = {
        TERMINAL_KEY_MODIFIER_RIGHT_CTRL,
        TERMINAL_KEY_MODIFIER_LEFT_CTRL | TERMINAL_KEY_MODIFIER_RIGHT_CTRL,
    };

    initialize(116U, 92U);
    assert(terminal_set_raw_input_for_process(7U, true) == MG_OK);
    for (usize i = 0; i < sizeof(modifiers) / sizeof(modifiers[0]); i++) {
        terminal_key_event_t event = scroll_event(0x06U, modifiers[i], 0);
        terminal_key_event_t returned;

        event.codepoint = 'c';
        event.source = TERMINAL_KEY_SOURCE_PS2;
        set_terminal_test_events(&event, 1U);
        assert(terminal_read_key_event_for_process(7U, 0U, &returned) == MG_OK);
        assert(returned.keycode == 0x06U && returned.codepoint == 'c' &&
               returned.modifiers == modifiers[i] &&
               returned.source == TERMINAL_KEY_SOURCE_PS2 && returned.flags == 0);

        assert(read_scroll_event(&event, &returned) == MG_OK);
        assert(returned.keycode == 0x06U && returned.codepoint == 'c' &&
               returned.modifiers == TERMINAL_KEY_MODIFIER_LEFT_CTRL &&
               returned.flags == 0);
    }
    assert(terminal_set_raw_input_for_process(7U, false) == MG_OK);
}

static u32 terminal_rows_back(void)
{
    return (terminal.live_top_row_idx + TERMINAL_BUFFER_ROWS -
            terminal.top_row_idx) % TERMINAL_BUFFER_ROWS;
}

static void test_scrollback_navigation_and_input_order(void)
{
    terminal_key_event_t event;
    terminal_key_event_t returned = {0};
    u32 capacity;
    u32 live_top;

    initialize(116U, 92U); /* Twelve columns by four visible rows. */
    assert(terminal_set_cursor_visible(true));
    write_scroll_rows(12U, 'h');
    assert(terminal.history_rows >= terminal.visible_rows);
    capacity = terminal_history_capacity_locked();
    live_top = terminal.live_top_row_idx;
    assert(terminal_rows_back() == 0U && terminal.cursor_visible);
    assert(terminal_set_raw_input_for_process(7U, true) == MG_OK);

    event = scroll_event(TERMINAL_KEY_PAGE_UP, 0U, 0U);
    assert(read_scroll_event(&event, &returned) == MG_ERR_WOULD_BLOCK);
    assert(terminal_rows_back() == terminal.visible_rows);
    assert(!terminal.cursor_visible);
    assert_pixels_match_cells();

    event.flags = TERMINAL_KEY_EVENT_REPEAT;
    assert(read_scroll_event(&event, &returned) == MG_ERR_WOULD_BLOCK);
    assert(terminal_rows_back() == terminal.visible_rows * 2U);
    assert_pixels_match_cells();

    event = scroll_event(TERMINAL_KEY_PAGE_UP,
                         TERMINAL_KEY_MODIFIER_LEFT_ALT, 0U);
    assert(read_scroll_event(&event, &returned) == MG_ERR_WOULD_BLOCK);
    assert(terminal_rows_back() == terminal.history_rows);
    assert(terminal_rows_back() <= capacity);
    assert_pixels_match_cells();
    event = scroll_event(TERMINAL_KEY_PAGE_UP, 0U, 0U);
    assert(read_scroll_event(&event, &returned) == MG_ERR_WOULD_BLOCK);
    assert(terminal_rows_back() == terminal.history_rows);

    event = scroll_event(TERMINAL_KEY_PAGE_DOWN, 0U, 0U);
    assert(read_scroll_event(&event, &returned) == MG_ERR_WOULD_BLOCK);
    assert(terminal_rows_back() == terminal.history_rows -
                                   terminal.visible_rows);
    assert_pixels_match_cells();

    event = scroll_event(TERMINAL_KEY_PAGE_DOWN,
                         TERMINAL_KEY_MODIFIER_RIGHT_ALT, 0U);
    assert(read_scroll_event(&event, &returned) == MG_ERR_WOULD_BLOCK);
    assert(terminal_rows_back() == 0U);
    assert(terminal.cursor_visible);
    assert(terminal.live_top_row_idx == live_top);
    assert_pixels_match_cells();
    event = scroll_event(TERMINAL_KEY_PAGE_DOWN, 0U, 0U);
    assert(read_scroll_event(&event, &returned) == MG_ERR_WOULD_BLOCK);
    assert(terminal_rows_back() == 0U);

    /* Ctrl+PageUp remains an application event, and an ordinary editing key
     * returns to live before being delivered. Queue order is preserved. */
    {
        terminal_key_event_t events[] = {
            scroll_event(TERMINAL_KEY_PAGE_UP,
                         TERMINAL_KEY_MODIFIER_LEFT_CTRL, 0U),
            scroll_event('x', 0U, TERMINAL_KEY_EVENT_REPEAT),
        };
        set_terminal_test_events(events, 2U);
        assert(terminal_read_key_event_for_process(7U, 0U, &returned) ==
               MG_OK);
        assert(returned.keycode == TERMINAL_KEY_PAGE_UP &&
               returned.modifiers == TERMINAL_KEY_MODIFIER_LEFT_CTRL);
        assert(terminal_rows_back() == 0U);
        assert(terminal_read_key_event_for_process(7U, 0U, &returned) ==
               MG_OK);
        assert(returned.keycode == 'x' &&
               returned.flags == TERMINAL_KEY_EVENT_REPEAT);
        assert(terminal_rows_back() == 0U);
    }

    /* v2 exposes scrollback transitions without dispatching a release as
     * motion or returning the viewport live. */
    {
        terminal_key_event_t records[] = {
            scroll_event(TERMINAL_KEY_PAGE_UP, 0, 0),
            scroll_event(TERMINAL_KEY_PAGE_UP, 0, TERMINAL_KEY_EVENT_RELEASE),
        };
        set_terminal_test_events(records, 2U);
        assert(terminal_read_key_event_for_process(7U, 0U, &returned) == MG_OK);
        assert(returned.flags == TERMINAL_KEY_EVENT_PASSIVE);
        assert(terminal_rows_back() == terminal.visible_rows);
        assert(terminal_read_key_event_for_process(7U, 0U, &returned) == MG_OK);
        assert(returned.flags == TERMINAL_KEY_EVENT_RELEASE);
        assert(terminal_rows_back() == terminal.visible_rows);
        terminal_scrollback_live_locked();
    }

    /* Consuming a scrollback key must retain the caller's original timeout
     * deadline rather than restarting it for each terminal-owned event. */
    {
        terminal_key_event_t page_up = scroll_event(TERMINAL_KEY_PAGE_UP,
                                                     0U, 0U);
        set_terminal_test_events(&page_up, 1U);
        terminal_test_timeout_when_empty = true;
        assert(terminal_read_key_event_legacy_for_process(7U, 10U, &returned) ==
               MG_ERR_TIMEOUT);
        assert(terminal_test_wait_count == 2U);
        assert(terminal_test_waits[0] == 10U);
        assert(terminal_test_waits[1] > 0U &&
               terminal_test_waits[1] < terminal_test_waits[0]);
        assert(terminal_rows_back() == terminal.visible_rows);
        terminal_test_timeout_when_empty = false;
    }
    assert(terminal_set_raw_input_for_process(7U, false) == MG_OK);
}

static void test_scrollback_output_and_eviction(void)
{
    terminal_key_event_t event;
    terminal_key_event_t returned = {0};
    u32 capacity;
    u32 displayed_origin;
    u32 old_origin;

    initialize(116U, 92U);
    write_scroll_rows(20U, 'a');
    capacity = terminal_history_capacity_locked();
    assert(terminal.history_rows < capacity);
    event = scroll_event(TERMINAL_KEY_PAGE_UP, 0U, 0U);
    assert(terminal_set_raw_input_for_process(7U, true) == MG_OK);
    assert(read_scroll_event(&event, &returned) == MG_ERR_WOULD_BLOCK);
    displayed_origin = terminal.top_row_idx;
    write_scroll_rows(1U, 'b');
    assert(terminal.top_row_idx == displayed_origin);
    assert(terminal_rows_back() > 0U);
    assert_pixels_match_cells();

    /* Fill and wrap the 512-row store while pinned to its oldest row. The
     * viewport follows the oldest surviving row rather than snapping live. */
    write_scroll_rows(capacity + 20U, 'c');
    assert(terminal.history_rows == capacity);
    event = scroll_event(TERMINAL_KEY_PAGE_UP,
                         TERMINAL_KEY_MODIFIER_LEFT_ALT, 0U);
    assert(read_scroll_event(&event, &returned) == MG_ERR_WOULD_BLOCK);
    assert(terminal_rows_back() == capacity);
    old_origin = terminal.top_row_idx;
    write_scroll_rows(3U, 'd');
    assert(terminal.history_rows == capacity);
    assert(terminal.top_row_idx ==
           (old_origin + 3U) % TERMINAL_BUFFER_ROWS);
    assert(terminal_rows_back() == capacity);
    assert(terminal_rows_back() < TERMINAL_BUFFER_ROWS);
    assert_pixels_match_cells();

    event = scroll_event(TERMINAL_KEY_PAGE_DOWN,
                         TERMINAL_KEY_MODIFIER_LEFT_ALT, 0U);
    assert(read_scroll_event(&event, &returned) == MG_ERR_WOULD_BLOCK);
    assert(terminal_rows_back() == 0U && terminal.cursor_visible == false);
    assert_pixels_match_cells();
    assert(terminal_set_raw_input_for_process(7U, false) == MG_OK);
}

static void test_scrollback_clear_cursor_and_alternate_passthrough(void)
{
    terminal_key_event_t event;
    terminal_key_event_t returned = {0};
    terminal_cell_t *retained;
    u32 retained_codepoint;
    u32 displayed_origin;

    initialize(116U, 92U);
    assert(terminal_set_cursor_visible(true));
    write_scroll_rows(12U, 'z');
    event = scroll_event(TERMINAL_KEY_PAGE_UP, 0U, 0U);
    assert(terminal_set_raw_input_for_process(7U, true) == MG_OK);
    assert(read_scroll_event(&event, &returned) == MG_ERR_WOULD_BLOCK);
    retained = terminal_cell_at(screen_to_phys_row(0U), 0U);
    assert(retained && retained->codepoint == 'z');
    retained_codepoint = retained->codepoint;
    displayed_origin = terminal.top_row_idx;

    assert(terminal_write_for_process(7U, "\x1b[p", 3U) == 3);
    assert(terminal.top_row_idx == displayed_origin &&
           terminal.cursor_phys_row == terminal.live_top_row_idx &&
           terminal.cursor_col == 0U && !terminal.cursor_visible);
    assert_pixels_match_cells();

    assert(terminal_write_for_process(7U, "\x1b[se", 4U) == 4);
    assert(terminal.history_view_cleared && !terminal_view_is_live_locked());
    assert(retained->codepoint == retained_codepoint);
    assert(terminal.cursor_phys_row == terminal.live_top_row_idx &&
           terminal.cursor_col == 0U);
    assert_pixels_match_cells();
    assert(terminal_write_for_process(7U, "\x1b[p", 3U) == 3);
    assert(terminal.cursor_phys_row == terminal.live_top_row_idx &&
           terminal.cursor_col == 0U && !terminal.cursor_visible);

    /* An ordinary text event first returns to the live prompt, then reaches
     * the application unchanged. */
    event = scroll_event('q', 0U, 0U);
    assert(read_scroll_event(&event, &returned) == MG_OK);
    assert(returned.keycode == 'q' && terminal_view_is_live_locked());
    assert(!terminal.history_view_cleared && terminal.cursor_visible);

    /* The combined form remains two distinct operations while history is
     * displayed: clear the frame, then home the live logical cursor. */
    event = scroll_event(TERMINAL_KEY_PAGE_UP, 0U, 0U);
    assert(read_scroll_event(&event, &returned) == MG_ERR_WOULD_BLOCK);
    assert(terminal_write_for_process(7U,
        "\x1b[se\x1b[p", 7U) == 7);
    assert(terminal.cursor_phys_row == terminal.live_top_row_idx &&
           terminal.cursor_col == 0U && !terminal.cursor_visible &&
           terminal.history_view_cleared);
    assert_pixels_match_cells();
    event = scroll_event(TERMINAL_KEY_PAGE_DOWN,
                         TERMINAL_KEY_MODIFIER_LEFT_ALT, 0U);
    assert(read_scroll_event(&event, &returned) == MG_ERR_WOULD_BLOCK);
    assert(!terminal.history_view_cleared && terminal.cursor_visible);
    assert_pixels_match_cells();

    /* A clear while historical keeps the same ring page. Even a repeated
     * jump to that already-selected oldest page restores its retained cells. */
    event = scroll_event(TERMINAL_KEY_PAGE_UP, 0U, 0U);
    assert(read_scroll_event(&event, &returned) == MG_ERR_WOULD_BLOCK);
    event = scroll_event(TERMINAL_KEY_PAGE_UP,
                         TERMINAL_KEY_MODIFIER_LEFT_ALT, 0U);
    assert(read_scroll_event(&event, &returned) == MG_ERR_WOULD_BLOCK);
    bool saw_retained_z = false;
    for (u32 row = 0U; row < terminal.visible_rows; row++)
        for (u32 column = 0U; column < terminal.visible_cols; column++)
            if (terminal_cell_at(screen_to_phys_row(row), column)->codepoint ==
                'z')
                saw_retained_z = true;
    assert(saw_retained_z);
    u32 oldest_origin = terminal.top_row_idx;
    assert(terminal_write_for_process(7U, "\x1b[se", 4U) == 4);
    assert(terminal.history_view_cleared &&
           terminal.top_row_idx == oldest_origin);
    event = scroll_event(TERMINAL_KEY_PAGE_UP,
                         TERMINAL_KEY_MODIFIER_LEFT_ALT, 0U);
    assert(read_scroll_event(&event, &returned) == MG_ERR_WOULD_BLOCK);
    assert(!terminal.history_view_cleared &&
           terminal.top_row_idx == oldest_origin);
    saw_retained_z = false;
    for (u32 row = 0U; row < terminal.visible_rows; row++)
        for (u32 column = 0U; column < terminal.visible_cols; column++)
            if (terminal_cell_at(screen_to_phys_row(row), column)->codepoint ==
                'z')
                saw_retained_z = true;
    assert(saw_retained_z);
    assert_pixels_match_cells();
    event = scroll_event(TERMINAL_KEY_PAGE_DOWN,
                         TERMINAL_KEY_MODIFIER_RIGHT_ALT, 0U);
    assert(read_scroll_event(&event, &returned) == MG_ERR_WOULD_BLOCK);
    assert(terminal_view_is_live_locked());

    /* Alternate-screen owners receive Page keys; the terminal does not
     * consume them as normal-screen history navigation. */
    assert(terminal_set_raw_input_for_process(7U, false) == MG_OK);
    assert(terminal_alternate_enter_process(9U));
    assert(terminal_set_raw_input_for_process(9U, true) == MG_OK);
    event = scroll_event(TERMINAL_KEY_PAGE_UP, 0U, 0U);
    set_terminal_test_events(&event, 1U);
    assert(terminal_read_key_event_for_process(9U, 0U, &returned) == MG_OK);
    assert(returned.keycode == TERMINAL_KEY_PAGE_UP &&
           terminal.alternate_active && terminal_rows_back() == 0U);
    assert(terminal_set_raw_input_for_process(9U, false) == MG_OK);
    assert(terminal_alternate_leave_process(9U));
    assert_pixels_match_cells();
}

static void test_session_history_reset_state(void)
{
    initialize(116U, 92U);
    unsigned before = cooked_discard_count;
    write_scroll_rows(12U, 's');
    assert(terminal.history_rows != 0U);
    assert(terminal_reset_session_history_authorized());
    assert(terminal.top_row_idx == 0U && terminal.live_top_row_idx == 0U &&
           terminal.history_rows == 0U && terminal_rows_back() == 0U);
    for (usize index = 0U;
         index < (usize)TERMINAL_BUFFER_ROWS * terminal.visible_cols; index++) {
        terminal_cell_t *cell = &terminal.cells[index];
        assert(cell->codepoint == ' ');
    }
    for (usize index = (usize)TERMINAL_BUFFER_ROWS * terminal.visible_cols;
         index < sizeof(terminal.cells) / sizeof(terminal.cells[0]); index++)
        assert(terminal.cells[index].codepoint == 0U);
    for (usize index = 0U;
         index < sizeof(terminal.alternate_cells) /
                 sizeof(terminal.alternate_cells[0]); index++)
        assert(terminal.alternate_cells[index].codepoint == 0U);
    for (usize index = 0U;
         index < sizeof(terminal_overlay.cells) /
                 sizeof(terminal_overlay.cells[0]); index++)
        assert(terminal_overlay.cells[index].codepoint == 0U);

    assert(terminal_set_raw_input_for_process(7U, true) == MG_OK);
    assert(!terminal_reset_session_history_authorized());
    assert(terminal_set_raw_input_for_process(7U, false) == MG_OK);
    assert(terminal_alternate_enter_process(9U));
    assert(!terminal_reset_session_history_authorized());
    assert(terminal_alternate_leave_process(9U));
    assert(cooked_discard_count == before + 1U);
}

static terminal_cell_t *screen_cell(u32 row, u32 column)
{
    return terminal_cell_at(screen_to_phys_row(row), column);
}

static bool screen_contains_ascii(const char *text)
{
    usize length = text ? strlen(text) : 0U;
    if (!length) return false;
    for (u32 row = 0U; row < terminal.visible_rows; row++) {
        for (u32 first = 0U; first + length <= terminal.visible_cols; first++) {
            usize offset = 0U;
            while (offset < length &&
                   screen_cell(row, first + (u32)offset)->codepoint ==
                       (u8)text[offset])
                offset++;
            if (offset == length) return true;
        }
    }
    return false;
}

static void assert_pixels_match_cells(void)
{
    for (u32 row = 0; row < terminal.visible_rows; row++) {
        for (u32 column = 0; column < terminal.visible_cols; column++) {
            terminal_cell_t *cell = screen_cell(row, column);
            bool cleared_view = terminal.history_view_cleared &&
                                !terminal_view_is_live_locked();
            u32 codepoint = cleared_view ? ' ' :
                            (cell->codepoint ? cell->codepoint : ' ');
            u32 foreground = terminal_color_pixel(
                cleared_view ? terminal.fg_color : cell->fg_color);
            u32 background = terminal_color_pixel(
                cleared_view ? terminal.bg_color : cell->bg_color);
            if (terminal.cursor_visible &&
                row == phys_to_screen_row(terminal.cursor_phys_row) &&
                column == terminal_cursor_display_column()) {
                u32 swap = foreground;
                foreground = background;
                background = swap;
            }
            for (u32 dy = 0; dy < terminal_line_height(); dy++) {
                for (u32 dx = 0; dx < font_width(); dx++) {
                    u32 x = TERMINAL_MARGIN_X + column * font_width() + dx;
                    u32 y = TERMINAL_MARGIN_Y + row * terminal_line_height() + dy;
                    if (x >= mock_width || y >= mock_height) continue;
                    u32 expected = dy < font_height() &&
                                   glyph_ink(codepoint, dx, dy)
                        ? foreground : background;
                    usize pixel = (usize)y * mock_width + x;
                    if (pixel_backbuffer[pixel] != expected ||
                        pixel_display[pixel] != expected) {
                        fprintf(stderr, "cursor pixel mismatch at cell %u,%u pixel %u,%u: "
                                "RAM=%x display=%x expected=%x\n", row, column,
                                dx, dy, pixel_backbuffer[pixel],
                                pixel_display[pixel], expected);
                        abort();
                    }
                }
            }
        }
    }
}

static void test_scroll_cursor_pixels(void)
{
    for (u32 initial_phase = 0; initial_phase < 3U; initial_phase++) {
        initialize(116U, 92U); /* Twelve columns, four visible rows. */
        assert(terminal_set_cursor_visible(true));
        assert(terminal_write_styled_for_process(7U, "a\nb\nc\nD", 7U,
               TERMINAL_COLOR_GREEN, TERMINAL_COLOR_BLUE) == 7);
        assert(terminal_move_cursor(3U, 0U)); /* Cursor over a colored glyph. */
        assert_pixels_match_cells();
        if (initial_phase == 1U) {
            cursor_blink_deadline_ms = mock_time + 1U;
            terminal_cursor_blink_poll();
            assert(!terminal.cursor_visible && terminal.cursor_enabled);
        } else if (initial_phase == 2U) {
            assert(terminal_set_cursor_visible(false));
        }
        assert_pixels_match_cells();

        /* A real userspace write defers its scroll to the presentation worker.
         * Run a due blink between that write and the framebuffer row copy.
         * Before the fix this leaves white pixels at row 2, column 0 even
         * though the corresponding backing-cell background is blue. */
        presentation_worker_started = true;
        for (u32 scroll = 0; scroll < 8U; scroll++) {
            assert(terminal_write_for_process(7U, "\n", 1U) == 1);
            assert(presentation_pending && terminal.pending_scroll_rows == 1U);
            assert(!terminal.batch_active && !terminal.cursor_visible);
            cursor_blink_deadline_ms = mock_time + 1U;
            terminal_cursor_blink_poll();
            terminal_force_end_batch();
            assert_pixels_match_cells();
            if (scroll == 0U) {
                assert(screen_cell(2U, 0U)->codepoint == 'D');
                assert(screen_cell(2U, 0U)->fg_color == TERMINAL_COLOR_GREEN);
                assert(screen_cell(2U, 0U)->bg_color == TERMINAL_COLOR_BLUE);
            }
            assert(terminal_write_for_process(7U, "text", 4U) == 4);
            terminal_force_end_batch();
            assert(terminal_move_cursor(3U, 1U));
            assert_pixels_match_cells();
            assert(terminal_move_cursor(3U, 4U));
            assert_pixels_match_cells();
        }
        assert(stats.full_redraw_count == 0U);

        /* Cursor APIs within a transaction must not paint into rows whose
         * scroll transform is still pending, even after nested styled writes. */
        assert(terminal_begin_batch_for_process(7U));
        u32 flushes = flush_calls;
        assert(terminal_write_styled_for_process(7U, "\nred\nblue", 9U,
               TERMINAL_COLOR_RED, TERMINAL_COLOR_BLUE) == 9);
        assert(terminal_set_cursor_visible(true));
        assert(terminal_move_cursor(3U, 3U));
        cursor_blink_deadline_ms = mock_time + 1U;
        terminal_cursor_blink_poll();
        assert(flush_calls == flushes);
        assert(terminal_end_batch_for_process(7U));
        assert_pixels_match_cells();
        assert(stats.full_redraw_count == 0U);

        /* Pending scrolls also exclude an explicit show between writes and
         * presentation. A full-viewport scroll uses the existing full redraw. */
        assert(terminal_write_for_process(7U, "\n", 1U) == 1);
        assert(terminal_set_cursor_visible(true));
        terminal_force_end_batch();
        assert_pixels_match_cells();
        assert(terminal_write_for_process(7U, "\n\n\n\n\n", 5U) == 5);
        terminal_force_end_batch();
        assert_pixels_match_cells();
        assert(stats.full_redraw_count == 1U);

        /* The immediate kernel-output path, clear, fullscreen restoration,
         * and a login-style input transition preserve the same cell pixels. */
        for (u32 scroll = 0; scroll < 3U; scroll++) {
            terminal_put_codepoint('K');
            terminal_put_codepoint('\n');
            assert_pixels_match_cells();
        }
        assert(terminal_alternate_enter_process(42U));
        assert(terminal_write_for_process(42U, "alternate\n", 10U) == 10);
        terminal_force_end_batch();
        assert_pixels_match_cells();
        assert(terminal_alternate_leave_process(42U));
        assert_pixels_match_cells();
        terminal_clear();
        assert_pixels_match_cells();
        assert(terminal_set_cursor_visible(false));
        assert(terminal_write_for_process(7U, "Username: ", 10U) == 10);
        terminal_force_end_batch();
        assert(terminal_set_cursor_visible(true));
        assert_pixels_match_cells();
        assert(terminal_write_for_process(7U, "developer\n", 10U) == 10);
        terminal_force_end_batch();
        assert_pixels_match_cells();
    }

    /* An intermediate cursor request followed by a newline must also stay
     * transient when there is no scroll: moving logical coordinates cannot
     * leave a painted cursor at the earlier position. */
    initialize(116U, 92U);
    assert(terminal_set_cursor_visible(true));
    assert(terminal_write_styled_for_process(7U, "glyph", 5U,
           TERMINAL_COLOR_GREEN, TERMINAL_COLOR_BLUE) == 5);
    assert(terminal_begin_batch_for_process(7U));
    assert(terminal_move_cursor(0U, 1U));
    assert(terminal_write_for_process(7U, "\n", 1U) == 1);
    assert(terminal_end_batch_for_process(7U));
    assert_pixels_match_cells();
}

static void test_line_editor_scroll_pixels(void)
{
    static const char prompt[] = "developer ~: ";
    static const char diagnostic[] = "Unknown command: z\n";
    mg_line_editor_t editor;
    char buffer[64];

    initialize(340U, 128U); /* Forty columns, six visible rows. */
    assert(terminal_set_cursor_visible(true));
    assert(terminal_write_for_process(EDITOR_TEST_PID, "\n\n\n\n\n", 5U) == 5);
    line_editor_init(&editor, buffer, sizeof(buffer), prompt);
    line_editor_set_prompt_style(&editor, MG_TERMINAL_COLOR_GREEN,
                                 MG_TERMINAL_COLOR_BLACK);
    assert(line_editor_prepare_next_prompt(&editor) == MG_OK);
    assert_pixels_match_cells();
    presentation_worker_started = true;
    for (u32 command = 0; command < 8U; command++) {
        set_editor_test_input("z\n");
        assert(line_editor_read_line(&editor) == 1);
        assert(terminal_write_for_process(EDITOR_TEST_PID, diagnostic,
               sizeof(diagnostic) - 1U) == (i64)sizeof(diagnostic) - 1);
        assert(terminal.pending_scroll_rows == 2U);
        /* Real loam prompt preparation positions the cursor and requests
         * visibility inside its transaction before the pending row copy.
         * The old renderer copies two intermediate cursor blocks into the
         * previous prompt, despite the backing cells remaining correct. */
        assert(line_editor_prepare_next_prompt(&editor) == MG_OK);
        assert_pixels_match_cells();
        assert(screen_cell(3U, 0U)->codepoint == 'd');
        assert(screen_cell(3U, 0U)->fg_color == TERMINAL_COLOR_GREEN);
        assert(screen_cell(3U, (u32)strlen(prompt))->codepoint == 'z');
        assert(screen_cell(4U, 0U)->codepoint == 'U');
        assert(stats.full_redraw_count == 0U);
    }
}

static void test_unchanged_cells_and_narrow_flush(void)
{
    initialize(640U, 240U);
    assert(terminal_write_for_process(7U, "abc", 3U) == 3);
    terminal_reset_stats();
    assert(terminal_move_cursor(0U, 0U));
    assert(terminal_write_for_process(7U, "abc", 3U) == 3);
    assert(stats.glyph_render_count == 0U);
    assert(stats.vram_bytes_copied == 0U);
    assert_pixels_match_cells();

    assert(terminal_move_cursor(0U, 1U));
    assert(terminal_write_for_process(7U, "B", 1U) == 1);
    assert(stats.glyph_render_count == 1U);
    assert(stats.vram_bytes_copied ==
           (u64)font_width() * terminal_line_height() * sizeof(u32));
    assert_pixels_match_cells();

    terminal_reset_stats();
    assert(terminal_move_cursor(0U, 1U));
    assert(terminal_write_styled_for_process(7U, "B", 1U,
           TERMINAL_COLOR_RED, TERMINAL_COLOR_BLUE) == 1);
    assert(stats.glyph_render_count == 1U); /* Same glyph, different colors. */
    assert_pixels_match_cells();
    assert(terminal_set_cursor_visible(true));
    terminal_reset_stats();
    assert(terminal_move_cursor(0U, 5U));
    assert(stats.glyph_render_count == 2U);
    assert(stats.vram_bytes_copied ==
           4ULL * font_width() * terminal_line_height() * sizeof(u32));
    assert_pixels_match_cells();

    assert(terminal_set_cursor_visible(false));
    assert(terminal_move_cursor(1U, 0U));
    assert(terminal_write_for_process(7U, "\xe2\x82\xac", 3U) == 3);
    terminal_reset_stats();
    assert(terminal_move_cursor(1U, 0U));
    assert(terminal_write_for_process(7U, "\xe2\x82\xac", 3U) == 3);
    assert(stats.glyph_render_count == 0U && stats.vram_bytes_copied == 0U);
    assert_pixels_match_cells();
}

static void assert_frame_cursor_at(u32 frame_index, u32 offset)
{
    const presented_frame_t *frame;
    u32 row_offset = offset ? (offset - 1U) / terminal.visible_cols : 0U;
    u32 expected_phys = (terminal_input.physical_row + row_offset) %
        TERMINAL_BUFFER_ROWS;
    u32 expected_column = offset ?
        (offset - 1U) % terminal.visible_cols + 1U : 0U;
    u32 display_column = expected_column < terminal.visible_cols
        ? expected_column : terminal.visible_cols - 1U;
    u32 screen_row;

    assert(frame_index < TERMINAL_BUFFER_ROWS);
    frame = &presented_frames[frame_index];
    screen_row = phys_to_screen_row(expected_phys);
    assert(frame->cursor_visible);
    assert(frame->cursor_phys_row == expected_phys);
    assert(frame->cursor_col == expected_column);
    assert(frame->drawn_x == TERMINAL_MARGIN_X +
                             display_column * font_width());
    assert(frame->drawn_y == TERMINAL_MARGIN_Y +
                             screen_row * terminal_line_height());
    assert(frame->drawn_codepoint == frame->cell_codepoint);
    assert(frame->drawn_foreground ==
           terminal_color_pixel(frame->cell_background));
    assert(frame->drawn_background ==
           terminal_color_pixel(frame->cell_foreground));
}

static void prepare_test_editor(mg_line_editor_t *editor, char *buffer,
                                usize capacity, const char *prompt)
{
    line_editor_init(editor, buffer, capacity, prompt);
    line_editor_set_prompt_style(editor, MG_TERMINAL_COLOR_GREEN,
                                 MG_TERMINAL_COLOR_BLACK);
    assert(line_editor_prepare_next_prompt(editor) == MG_OK);
    assert(terminal.cursor_visible);
}

static void test_incremental_edit_keeps_cursor_visible(void)
{
    static const char prompt[] = "developer ~: ";
    static const char initial_input[] = "abc";
    static const char backspace_input[] = "\b";
    static const char retype_input[] = "d";
    char buffer[32];
    usize prompt_cells = strlen(prompt);

    /* Exercise both visible and hidden phases of the normal idle blink.
     * Every presentation during active editing must contain the inverse
     * cursor at the new logical position. */
    for (u32 phase = 0; phase < 2U; phase++) {
        mg_line_editor_t editor;

        initialize(640U, 240U);
        prepare_test_editor(&editor, buffer, sizeof(buffer), prompt);
        if (phase == 0U) {
            cursor_blink_deadline_ms = mock_time + 1U;
            terminal_cursor_blink_poll();
            assert(!terminal.cursor_visible);
        } else {
            assert(terminal.cursor_visible);
        }

        memset(presented_frames, 0, sizeof(presented_frames));
        flush_calls = 0;
        set_editor_test_input(initial_input);
        assert(line_editor_read_line(&editor) == MG_ERR_END_OF_FILE);
        assert(strcmp(buffer, "abc") == 0);
        assert(flush_calls == 3U);
        for (u32 character = 0; character < 3U; character++)
            assert_frame_cursor_at(character,
                                   (u32)(prompt_cells + character + 1U));
        assert(terminal.cursor_visible);

        /* Idle blinking still hides the cursor after input stops. */
        cursor_blink_deadline_ms = mock_time + 1U;
        cursor_blink_pending = false;
        terminal_cursor_blink_poll();
        assert(!terminal.cursor_visible);
        assert(!presented_frames[3].cursor_visible);
        cursor_blink_deadline_ms = mock_time + 1U;
        terminal_cursor_blink_poll();
        assert(terminal.cursor_visible);
        assert_frame_cursor_at(4U, (u32)(prompt_cells + 3U));
        cursor_blink_deadline_ms = mock_time + 1U;
        terminal_cursor_blink_poll();
        assert(!terminal.cursor_visible);

        memset(presented_frames, 0, sizeof(presented_frames));
        flush_calls = 0;
        set_editor_test_input(backspace_input);
        assert(line_editor_read_line(&editor) == MG_ERR_END_OF_FILE);
        assert(strcmp(buffer, "ab") == 0);
        assert(flush_calls == 1U);
        assert_frame_cursor_at(0U, (u32)(prompt_cells + 2U));

        memset(presented_frames, 0, sizeof(presented_frames));
        flush_calls = 0;
        set_editor_test_input(retype_input);
        assert(line_editor_read_line(&editor) == MG_ERR_END_OF_FILE);
        assert(strcmp(buffer, "abd") == 0);
        assert(flush_calls == 1U);
        assert_frame_cursor_at(0U, (u32)(prompt_cells + 3U));
    }

    /* The same cursor contract holds on both sides of a wrapped row and
     * after cursor-only movement at the boundary. */
    {
        static const char wrapped_input[] = "abcde";
        static const char move_left[] = "\x1b[D";
        mg_line_editor_t editor;

        initialize(160U, 96U);
        assert(terminal.visible_cols == 17U);
        prepare_test_editor(&editor, buffer, sizeof(buffer), prompt);
        memset(presented_frames, 0, sizeof(presented_frames));
        flush_calls = 0;
        set_editor_test_input(wrapped_input);
        assert(line_editor_read_line(&editor) == MG_ERR_END_OF_FILE);
        /* Crossing the wrap restores the old cell and paints the new one
         * with two narrow copies instead of one full-width two-row copy. */
        assert(flush_calls == sizeof(wrapped_input));
        assert_frame_cursor_at(flush_calls - 1U, 18U);
        assert_pixels_match_cells();

        memset(presented_frames, 0, sizeof(presented_frames));
        flush_calls = 0;
        set_editor_test_input(move_left);
        assert(line_editor_read_line(&editor) == MG_ERR_END_OF_FILE);
        assert(flush_calls == 2U);
        assert_frame_cursor_at(flush_calls - 1U, 17U);
        assert_pixels_match_cells();
    }
}

static void write_codepoint(u32 value)
{
    terminal_put_codepoint(value);
}

static void write_sequence(const u32 *values, usize count)
{
    for (usize index = 0; index < count; index++)
        terminal_put_codepoint(values[index]);
}

static void test_dimensions_fit_owned_ring(void)
{
    initialize(640U, 10000U);
    assert(terminal.visible_cols == 77U);
    assert(terminal.visible_rows == TERMINAL_BUFFER_ROWS);

    initialize(10U, 10U);
    assert(terminal.visible_cols == 1U);
    assert(terminal.visible_rows == 1U);
    assert(terminal.top_row_idx == 0U);

    initialize_with_font(1366U, 768U, 8U, 8U);
    assert(terminal.visible_cols == 168U);
    assert(terminal.visible_rows == 74U);
    char compact_line[170];
    memset(compact_line, 'a', 169U);
    compact_line[169] = '\0';
    terminal_write_bytes(compact_line, 169U);
    assert(screen_cell(0U, 167U)->codepoint == 'a');
    assert(screen_cell(1U, 0U)->codepoint == 'a');

    initialize_with_font(1920U, 1080U, 8U, 16U);
    assert(terminal.visible_cols == 237U);
    assert(terminal.visible_rows == 58U);
    char full_line[239];
    memset(full_line, 'b', 238U);
    full_line[238] = '\0';
    terminal_write_bytes(full_line, 238U);
    assert(screen_cell(0U, 236U)->codepoint == 'b');
    assert(screen_cell(1U, 0U)->codepoint == 'b');
}

static void test_ring_wrap_and_scrolling(void)
{
    initialize(60U, 56U);
    assert(terminal.visible_cols == 5U && terminal.visible_rows == 2U);

    for (u32 line = 0; line < TERMINAL_BUFFER_ROWS + 8U; line++) {
        write_codepoint((u32)'A' + line % 26U);
        write_codepoint('\n');
    }

    assert(terminal.top_row_idx == 7U);
    assert(phys_to_screen_row(terminal.cursor_phys_row) == 1U);
    assert(screen_cell(0U, 0U)->codepoint == 'Z');
    for (u32 column = 0; column < terminal.visible_cols; column++)
        assert(screen_cell(1U, column)->codepoint == ' ');
}

static void test_tab_stops_and_deferred_wrap(void)
{
    initialize(148U, 56U);
    assert(terminal.visible_cols == 16U && terminal.visible_rows == 2U);

    write_codepoint('a');
    write_codepoint('\t');
    assert(terminal.cursor_col == 8U);
    assert(screen_cell(0U, 0U)->codepoint == 'a');
    for (u32 column = 1U; column < 8U; column++)
        assert(screen_cell(0U, column)->codepoint == ' ');

    write_codepoint('\t');
    assert(terminal.cursor_col == 16U);
    write_codepoint('b');
    assert(terminal.cursor_col == 1U);
    assert(phys_to_screen_row(terminal.cursor_phys_row) == 1U);
    assert(screen_cell(1U, 0U)->codepoint == 'b');
}

static void test_wrap_cursor_stays_in_last_cell(void)
{
    initialize(60U, 56U);
    write_codepoint('A');
    write_codepoint('B');
    write_codepoint('C');
    write_codepoint('D');
    write_codepoint('E');

    assert(terminal.cursor_col == terminal.visible_cols);
    assert(drawn_codepoint == 'E');
    assert(drawn_x == TERMINAL_MARGIN_X +
                      (terminal.visible_cols - 1U) * font_width());
    assert(drawn_y == TERMINAL_MARGIN_Y);

    write_codepoint('F');
    assert(terminal.cursor_col == 1U);
    assert(phys_to_screen_row(terminal.cursor_phys_row) == 1U);
    assert(screen_cell(1U, 0U)->codepoint == 'F');
}

static void test_escape_sequences_are_literal(void)
{
    static const char clear_sequence[] = "\x1b[2J";
    static const char color_sequence[] = "\x1b[7m";

    initialize(120U, 56U);
    terminal.top_row_idx = 4U;
    terminal.cursor_phys_row = 5U;
    terminal.cursor_col = 3U;
    terminal_cell_at(4U, 0U)->codepoint = 'Q';
    assert(terminal_write_for_process(EDITOR_TEST_PID, clear_sequence,
                                      sizeof(clear_sequence) - 1U) ==
           (i64)(sizeof(clear_sequence) - 1U));
    assert(terminal.top_row_idx == 4U && terminal.cursor_phys_row == 5U);
    assert(screen_cell(1U, 3U)->codepoint == 0xfffdU);
    assert(screen_cell(1U, 4U)->codepoint == '[');
    assert(screen_cell(1U, 5U)->codepoint == '2');
    assert(screen_cell(1U, 6U)->codepoint == 'J');
    assert(terminal_cell_at(4U, 0U)->codepoint == 'Q');

    initialize(120U, 56U);
    assert(terminal_write_styled_for_process(EDITOR_TEST_PID, color_sequence,
        sizeof(color_sequence) - 1U, TERMINAL_COLOR_GREEN,
        TERMINAL_COLOR_BLACK) == (i64)(sizeof(color_sequence) - 1U));
    assert(screen_cell(0U, 0U)->codepoint == 0xfffdU);
    assert(screen_cell(0U, 1U)->codepoint == '[');
    assert(screen_cell(0U, 0U)->fg_color == TERMINAL_COLOR_GREEN);
    assert(screen_cell(0U, 1U)->fg_color == TERMINAL_COLOR_GREEN);
}

static void test_bell_requests_attention_without_cell_output(void)
{
    static const char bell_and_text[] = "\aA";

    initialize(120U, 92U);
    assert(terminal_write_for_process(EDITOR_TEST_PID, bell_and_text,
        sizeof(bell_and_text) - 1U) == (i64)(sizeof(bell_and_text) - 1U));
    assert(terminal.cursor_col == 1U);
    assert(screen_cell(0U, 0U)->codepoint == 'A');
    assert(screen_cell(0U, 1U)->codepoint == ' ');
}

static void test_native_escape_commands(void)
{
    static const char colors[] =
        "\x1b[2cmang\x1b[3crove\x1b[c";
    static const char attributes[] =
        "\x1b[;4c\x1b[15cX"
        "\x1b[11;0cY\x1b[cZ";

    initialize(116U, 92U);
    assert(terminal_write_for_process(EDITOR_TEST_PID, colors,
        sizeof(colors) - 1U) == (i64)(sizeof(colors) - 1U));
    for (u32 column = 0U; column < 4U; column++) {
        assert(screen_cell(0U, column)->codepoint == (u32)"mang"[column]);
        assert(screen_cell(0U, column)->fg_color == TERMINAL_COLOR_GREEN);
        assert(screen_cell(0U, column + 4U)->codepoint == (u32)"rove"[column]);
        assert(screen_cell(0U, column + 4U)->fg_color == TERMINAL_COLOR_YELLOW);
    }
    assert(test_output_state.foreground == TERMINAL_COLOR_LIGHT_GRAY);

    assert(terminal_write_for_process(EDITOR_TEST_PID, attributes,
        sizeof(attributes) - 1U) == (i64)(sizeof(attributes) - 1U));
    assert(screen_cell(0U, 8U)->codepoint == 'X');
    assert(screen_cell(0U, 8U)->fg_color == TERMINAL_COLOR_WHITE);
    assert(screen_cell(0U, 8U)->bg_color == TERMINAL_COLOR_BLUE);
    assert(screen_cell(0U, 9U)->codepoint == 'Y');
    assert(screen_cell(0U, 9U)->fg_color ==
           terminal_style_for_role(TERMINAL_STYLE_WARNING).foreground);
    assert(screen_cell(0U, 10U)->codepoint == 'Z');
    assert(screen_cell(0U, 10U)->fg_color == TERMINAL_COLOR_LIGHT_GRAY);

    static const char position[] = "\x1b[2;2pQ";
    assert(terminal_write_for_process(EDITOR_TEST_PID, position,
        sizeof(position) - 1U) == (i64)(sizeof(position) - 1U));
    assert(screen_cell(1U, 1U)->codepoint == 'Q');
    assert(terminal.cursor_phys_row == screen_to_phys_row(1U));
    assert(terminal.cursor_col == 2U);

    static const char clearing[] = "\x1b[4;2pAB\x1b[re";
    assert(terminal_write_for_process(EDITOR_TEST_PID, clearing,
        sizeof(clearing) - 1U) == (i64)(sizeof(clearing) - 1U));
    assert(screen_cell(1U, 3U)->codepoint == 'A');
    assert(screen_cell(1U, 4U)->codepoint == 'B');
    for (u32 column = 5U; column < terminal.visible_cols; column++)
        assert(screen_cell(1U, column)->codepoint == ' ');

    static const char visibility[] = "\x1b[hk";
    assert(terminal_write_for_process(EDITOR_TEST_PID, visibility,
        sizeof(visibility) - 1U) == (i64)(sizeof(visibility) - 1U));
    assert(!terminal.cursor_enabled);
    static const char show[] = "\x1b[sk";
    assert(terminal_write_for_process(EDITOR_TEST_PID, show,
        sizeof(show) - 1U) == (i64)(sizeof(show) - 1U));
    assert(terminal.cursor_enabled);

    static const char clear_line[] = "\x1b[pX\x1b[we";
    assert(terminal_write_for_process(EDITOR_TEST_PID, clear_line,
        sizeof(clear_line) - 1U) == (i64)(sizeof(clear_line) - 1U));
    for (u32 column = 0U; column < terminal.visible_cols; column++)
        assert(screen_cell(0U, column)->codepoint == ' ');

    static const char clear_screen[] = "\x1b[se";
    static const char position_before_clear[] = "\x1b[4;3p";
    assert(terminal_write_for_process(EDITOR_TEST_PID,
        position_before_clear, sizeof(position_before_clear) - 1U) ==
        (i64)(sizeof(position_before_clear) - 1U));
    assert(terminal_write_for_process(EDITOR_TEST_PID, clear_screen,
        sizeof(clear_screen) - 1U) == (i64)(sizeof(clear_screen) - 1U));
    assert_cursor_at(2U, 3U);
    for (u32 row = 0U; row < terminal.visible_rows; row++)
        for (u32 column = 0U; column < terminal.visible_cols; column++)
            assert(screen_cell(row, column)->codepoint == ' ');
}

static void test_csi_character_styling(void)
{
    initialize(160U, 96U);
    static const char combined[] = "\x1b[2;4;b;ucG";
    assert(terminal_write_for_process(EDITOR_TEST_PID, combined,
        sizeof(combined) - 1U) == (i64)(sizeof(combined) - 1U));
    assert(test_output_state.foreground == TERMINAL_COLOR_GREEN);
    assert(test_output_state.background == TERMINAL_COLOR_BLUE);
    assert(test_output_state.attributes ==
           (TERMINAL_TEXT_ATTR_BOLD | TERMINAL_TEXT_ATTR_UNDERLINE));
    assert(screen_cell(0U, 0U)->codepoint == 'G');
    assert(screen_cell(0U, 0U)->fg_color == TERMINAL_COLOR_GREEN);
    assert(screen_cell(0U, 0U)->bg_color == TERMINAL_COLOR_BLUE);

    static const char bright_and_attributes[] = "\x1b[10;b;icX";
    assert(terminal_write_for_process(EDITOR_TEST_PID,
        bright_and_attributes, sizeof(bright_and_attributes) - 1U) ==
        (i64)(sizeof(bright_and_attributes) - 1U));
    assert(test_output_state.foreground == TERMINAL_COLOR_BRIGHT_GREEN);
    assert(test_output_state.background == TERMINAL_COLOR_BLUE);
    assert(test_output_state.attributes ==
           (TERMINAL_TEXT_ATTR_BOLD | TERMINAL_TEXT_ATTR_UNDERLINE |
            TERMINAL_TEXT_ATTR_ITALIC));
    assert(screen_cell(0U, 1U)->fg_color == TERMINAL_COLOR_BRIGHT_GREEN);
    assert(screen_cell(0U, 1U)->bg_color == TERMINAL_COLOR_BLUE);

    static const char disable[] = "\x1b[-b;-uc";
    assert(terminal_write_for_process(EDITOR_TEST_PID, disable,
        sizeof(disable) - 1U) == (i64)(sizeof(disable) - 1U));
    assert(test_output_state.attributes == TERMINAL_TEXT_ATTR_ITALIC);

    static const char reset_foreground[] = "\x1b[-c";
    assert(terminal_write_for_process(EDITOR_TEST_PID, reset_foreground,
        sizeof(reset_foreground) - 1U) ==
        (i64)(sizeof(reset_foreground) - 1U));
    assert(test_output_state.foreground == TERMINAL_COLOR_LIGHT_GRAY);
    assert(test_output_state.background == TERMINAL_COLOR_BLUE);
    assert(test_output_state.attributes == TERMINAL_TEXT_ATTR_ITALIC);

    static const char reset_background[] = "\x1b[;-c";
    assert(terminal_write_for_process(EDITOR_TEST_PID, reset_background,
        sizeof(reset_background) - 1U) ==
        (i64)(sizeof(reset_background) - 1U));
    assert(test_output_state.background == TERMINAL_COLOR_BLACK);
    assert(test_output_state.attributes == TERMINAL_TEXT_ATTR_ITALIC);

    static const char reset_both[] = "\x1b[-;-c";
    assert(terminal_write_for_process(EDITOR_TEST_PID, reset_both,
        sizeof(reset_both) - 1U) == (i64)(sizeof(reset_both) - 1U));
    assert(test_output_state.foreground == TERMINAL_COLOR_LIGHT_GRAY);
    assert(test_output_state.background == TERMINAL_COLOR_BLACK);
    assert(test_output_state.attributes == TERMINAL_TEXT_ATTR_ITALIC);

    static const char reset_all[] = "\x1b[c";
    assert(terminal_write_for_process(EDITOR_TEST_PID, reset_all,
        sizeof(reset_all) - 1U) == (i64)(sizeof(reset_all) - 1U));
    assert(test_output_state.foreground == TERMINAL_COLOR_LIGHT_GRAY);
    assert(test_output_state.background == TERMINAL_COLOR_BLACK);
    assert(test_output_state.attributes == 0U);

    /* All five attributes are independent, idempotent bits and are stored
     * even though the framebuffer glyph renderer currently ignores them. */
    static const char all_attributes[] = "\x1b[bc\x1b[dc\x1b[uc\x1b[ic\x1b[rc";
    assert(terminal_write_for_process(EDITOR_TEST_PID, all_attributes,
        sizeof(all_attributes) - 1U) ==
        (i64)(sizeof(all_attributes) - 1U));
    assert(test_output_state.attributes == 0x1fU);
    static const char clear_attributes[] =
        "\x1b[-bc\x1b[-dc\x1b[-uc\x1b[-ic\x1b[-rc";
    assert(terminal_write_for_process(EDITOR_TEST_PID, clear_attributes,
        sizeof(clear_attributes) - 1U) ==
        (i64)(sizeof(clear_attributes) - 1U));
    assert(test_output_state.attributes == 0U);

    static const char split_sequence[] = "\x1b[2;4;b;uc";
    for (u32 split = 1U; split < sizeof(split_sequence) - 1U; split++) {
        initialize(160U, 96U);
        assert(terminal_write_for_process(EDITOR_TEST_PID, split_sequence,
                                          split) == (i64)split);
        assert(terminal_write_for_process(EDITOR_TEST_PID,
            split_sequence + split, sizeof(split_sequence) - 1U - split) ==
            (i64)(sizeof(split_sequence) - 1U - split));
        assert(test_output_state.foreground == TERMINAL_COLOR_GREEN);
        assert(test_output_state.background == TERMINAL_COLOR_BLUE);
        assert(test_output_state.attributes ==
               (TERMINAL_TEXT_ATTR_BOLD | TERMINAL_TEXT_ATTR_UNDERLINE));
    }
}

static void test_classic_palette_rgb(void)
{
    static const u32 expected[TERMINAL_COLOR_COUNT] = {
        0x000000U, 0x800000U, 0x008000U, 0x808000U,
        0x000080U, 0x800080U, 0x008080U, 0xC0C0C0U,
        0x808080U, 0xFF0000U, 0x00FF00U, 0xFFFF00U,
        0x0000FFU, 0xFF00FFU, 0x00FFFFU, 0xFFFFFFU,
    };

    assert(memcmp(terminal_palette_rgb, expected, sizeof(expected)) == 0);
}

static void test_terminal_cell_background_covers_row_spacing(void)
{
    static const char swatch_cells[] = "                ";
    u32 x = TERMINAL_MARGIN_X;
    u32 row0_y = TERMINAL_MARGIN_Y;
    u32 row1_y;
    u32 red = terminal_palette_rgb[TERMINAL_COLOR_RED];
    u32 blue = terminal_palette_rgb[TERMINAL_COLOR_BLUE];

    initialize(180U, 96U);
    row1_y = row0_y + terminal_line_height();
    assert(terminal_write_styled_for_process(EDITOR_TEST_PID, swatch_cells,
        sizeof(swatch_cells) - 1U, TERMINAL_COLOR_RED, TERMINAL_COLOR_RED) ==
        (i64)(sizeof(swatch_cells) - 1U));
    assert(terminal_write_for_process(EDITOR_TEST_PID, "\n", 1U) == 1);
    assert(terminal_write_styled_for_process(EDITOR_TEST_PID, swatch_cells,
        sizeof(swatch_cells) - 1U, TERMINAL_COLOR_BLUE, TERMINAL_COLOR_BLUE) ==
        (i64)(sizeof(swatch_cells) - 1U));

    /* The red row's two leading pixels meet the blue row with no default
     * background strip between the independently styled terminal rows. */
    for (u32 dx = 0U; dx < font_width() * 16U; dx++) {
        assert(pixel_display[(usize)(row0_y + font_height()) * mock_width +
                             x + dx] == red);
        assert(pixel_display[(usize)(row1_y - 1U) * mock_width + x + dx] ==
               red);
        assert(pixel_display[(usize)row1_y * mock_width + x + dx] == blue);
    }
    assert_pixels_match_cells();
}

static void test_csi_style_rejection_and_split_state(void)
{
    terminal_output_state_t other_state;
    initialize(240U, 128U);
    terminal_output_state_init(&other_state);

    static const char prefix[] = "\x1b[2;";
    static const char other[] = "4cR";
    static const char suffix[] = "4cG";
    assert(terminal_write_for_process_state(101U, &test_output_state,
        prefix, sizeof(prefix) - 1U) == (i64)(sizeof(prefix) - 1U));
    assert(terminal_write_for_process_state(102U, &other_state,
        other, sizeof(other) - 1U) == (i64)(sizeof(other) - 1U));
    assert(test_output_state.pending_length == sizeof(prefix) - 1U);
    assert(test_output_state.foreground == TERMINAL_COLOR_LIGHT_GRAY);
    assert(other_state.foreground == TERMINAL_COLOR_LIGHT_GRAY);
    assert(terminal_write_for_process_state(101U, &test_output_state,
        suffix, sizeof(suffix) - 1U) == (i64)(sizeof(suffix) - 1U));
    assert(test_output_state.foreground == TERMINAL_COLOR_GREEN);
    assert(test_output_state.background == TERMINAL_COLOR_BLUE);
    assert(other_state.foreground == TERMINAL_COLOR_LIGHT_GRAY);

    static const char malformed[] = "\x1b[7;8;9c"; /* third color field */
    assert(terminal_write_for_process_state(101U, &test_output_state,
        malformed, sizeof(malformed) - 1U) == (i64)(sizeof(malformed) - 1U));
    assert(test_output_state.foreground == TERMINAL_COLOR_GREEN);
    assert(test_output_state.background == TERMINAL_COLOR_BLUE);
    assert(test_output_state.attributes == 0U);

    static const char overflow[] = "\x1b[999999999999999999999c";
    assert(terminal_write_for_process_state(101U, &test_output_state,
        overflow, sizeof(overflow) - 1U) == (i64)(sizeof(overflow) - 1U));
    assert(test_output_state.foreground == TERMINAL_COLOR_GREEN);
    assert(test_output_state.background == TERMINAL_COLOR_BLUE);
    assert(test_output_state.attributes == 0U);

    static const char invalid_attribute[] = "\x1b[2;4;q c";
    assert(terminal_write_for_process_state(101U, &test_output_state,
        invalid_attribute, sizeof(invalid_attribute) - 1U) ==
        (i64)(sizeof(invalid_attribute) - 1U));
    assert(test_output_state.foreground == TERMINAL_COLOR_GREEN);
    assert(test_output_state.background == TERMINAL_COLOR_BLUE);

    static const char incomplete[] = "\x1b[10;b;";
    assert(terminal_write_for_process_state(101U, &test_output_state,
        incomplete, sizeof(incomplete) - 1U) == (i64)(sizeof(incomplete) - 1U));
    assert(test_output_state.foreground == TERMINAL_COLOR_GREEN);
    terminal_output_finish_for_process(101U, &test_output_state);
    assert(test_output_state.foreground == TERMINAL_COLOR_GREEN);
    assert(test_output_state.background == TERMINAL_COLOR_BLUE);
    assert(test_output_state.attributes == 0U);
}

static void test_csi_cursor_commands(void)
{
    initialize(640U, 480U);
    static const char position[] = "\x1b[30;12p";
    assert(terminal_write_for_process(EDITOR_TEST_PID, position,
        sizeof(position) - 1U) == (i64)(sizeof(position) - 1U));
    assert(terminal.cursor_col == 29U);
    assert(phys_to_live_screen_row(terminal.cursor_phys_row) == 11U);

    static const char column[] = "\x1b[5x";
    assert(terminal_write_for_process(EDITOR_TEST_PID, column,
        sizeof(column) - 1U) == (i64)(sizeof(column) - 1U));
    assert(terminal.cursor_col == 4U);
    assert(phys_to_live_screen_row(terminal.cursor_phys_row) == 11U);

    static const char row[] = "\x1b[7y";
    assert(terminal_write_for_process(EDITOR_TEST_PID, row,
        sizeof(row) - 1U) == (i64)(sizeof(row) - 1U));
    assert(terminal.cursor_col == 4U);
    assert(phys_to_live_screen_row(terminal.cursor_phys_row) == 6U);

    static const char home[] = "\x1b[p";
    assert(terminal_write_for_process(EDITOR_TEST_PID, home,
        sizeof(home) - 1U) == (i64)(sizeof(home) - 1U));
    assert(terminal.cursor_col == 0U);
    assert(phys_to_live_screen_row(terminal.cursor_phys_row) == 0U);

    static const char movement[] = "\x1b[3R\x1b[2D\x1b[4L\x1b[3U";
    assert(terminal_write_for_process(EDITOR_TEST_PID, movement,
        sizeof(movement) - 1U) == (i64)(sizeof(movement) - 1U));
    assert(terminal.cursor_col == 0U);
    assert(phys_to_live_screen_row(terminal.cursor_phys_row) == 0U);

    static const char one_cell_each[] =
        "\x1b[5;5p\x1b[U\x1b[D\x1b[L\x1b[R";
    assert(terminal_write_for_process(EDITOR_TEST_PID, one_cell_each,
        sizeof(one_cell_each) - 1U) ==
        (i64)(sizeof(one_cell_each) - 1U));
    assert(terminal.cursor_col == 4U);
    assert(phys_to_live_screen_row(terminal.cursor_phys_row) == 4U);

    initialize(160U, 96U);
    static const char far_position[] = "\x1b[999;999p";
    assert(terminal_write_for_process(EDITOR_TEST_PID, far_position,
        sizeof(far_position) - 1U) == (i64)(sizeof(far_position) - 1U));
    assert(terminal.cursor_col == terminal.visible_cols - 1U);
    assert(phys_to_live_screen_row(terminal.cursor_phys_row) ==
           terminal.visible_rows - 1U);

    static const char up_then_text[] = "\x1b[2UZ";
    assert(terminal_write_for_process(EDITOR_TEST_PID, up_then_text,
        sizeof(up_then_text) - 1U) == (i64)(sizeof(up_then_text) - 1U));
    assert(phys_to_live_screen_row(terminal.cursor_phys_row) ==
           terminal.visible_rows - 3U);
    assert(screen_cell(terminal.visible_rows - 3U, terminal.visible_cols - 1U)
               ->codepoint == 'Z');

    static const char clamp_top_left[] = "\x1b[999U\x1b[999L";
    assert(terminal_write_for_process(EDITOR_TEST_PID, clamp_top_left,
        sizeof(clamp_top_left) - 1U) == (i64)(sizeof(clamp_top_left) - 1U));
    assert(terminal.cursor_col == 0U);
    assert(phys_to_live_screen_row(terminal.cursor_phys_row) == 0U);

    static const char clamp_bottom_right[] = "\x1b[999D\x1b[999R";
    assert(terminal_write_for_process(EDITOR_TEST_PID, clamp_bottom_right,
        sizeof(clamp_bottom_right) - 1U) ==
        (i64)(sizeof(clamp_bottom_right) - 1U));
    assert(terminal.cursor_col == terminal.visible_cols - 1U);
    assert(phys_to_live_screen_row(terminal.cursor_phys_row) ==
           terminal.visible_rows - 1U);

    static const char standalone_down[] = "\x1b[p\x1b[3D";
    assert(terminal_write_for_process(EDITOR_TEST_PID, standalone_down,
        sizeof(standalone_down) - 1U) ==
        (i64)(sizeof(standalone_down) - 1U));
    assert(phys_to_live_screen_row(terminal.cursor_phys_row) == 3U);
}

static void test_csi_cursor_controls_and_saved_position(void)
{
    terminal_output_state_t other_state;
    initialize(160U, 96U);
    terminal_output_state_init(&other_state);

    static const char set_position[] = "\x1b[4;3p\x1b[+k";
    assert(terminal_write_for_process_state(101U, &test_output_state,
        set_position, sizeof(set_position) - 1U) ==
        (i64)(sizeof(set_position) - 1U));
    assert(test_output_state.saved_cursor_valid);
    assert(test_output_state.saved_cursor_column == 3U);
    assert(test_output_state.saved_cursor_row == 2U);

    static const char shape_hide[] = "\x1b[uk\x1b[hk";
    assert(terminal_write_for_process_state(101U, &test_output_state,
        shape_hide, sizeof(shape_hide) - 1U) ==
        (i64)(sizeof(shape_hide) - 1U));
    assert(terminal.cursor_shape == TERMINAL_CURSOR_SHAPE_UNDERLINE);
    assert(!terminal.cursor_enabled);

    static const char other_hide[] = "\x1b[hk";
    assert(terminal_write_for_process_state(102U, &other_state, other_hide,
        sizeof(other_hide) - 1U) == (i64)(sizeof(other_hide) - 1U));
    assert(!terminal.cursor_enabled);

    /* A second process has no saved position and cannot restore the first
     * process's saved cursor location. */
    static const char restore_other[] = "\x1b[-k";
    assert(terminal_write_for_process_state(102U, &other_state, restore_other,
        sizeof(restore_other) - 1U) ==
        (i64)(sizeof(restore_other) - 1U));
    assert(terminal.cursor_col == 3U);
    assert(phys_to_live_screen_row(terminal.cursor_phys_row) == 2U);

    static const char move_and_restore[] = "\x1b[p\x1b[-k";
    assert(terminal_write_for_process_state(101U, &test_output_state,
        move_and_restore, sizeof(move_and_restore) - 1U) ==
        (i64)(sizeof(move_and_restore) - 1U));
    assert(terminal.cursor_col == 3U);
    assert(phys_to_live_screen_row(terminal.cursor_phys_row) == 2U);
    assert(!terminal.cursor_enabled);
    assert(terminal.cursor_shape == TERMINAL_CURSOR_SHAPE_UNDERLINE);

    static const char switch_shapes[] = "\x1b[bk\x1b[vk\x1b[sk";
    assert(terminal_write_for_process_state(101U, &test_output_state,
        switch_shapes, sizeof(switch_shapes) - 1U) ==
        (i64)(sizeof(switch_shapes) - 1U));
    assert(terminal.cursor_shape == TERMINAL_CURSOR_SHAPE_BAR);
    assert(terminal.cursor_enabled);
    static const char block_shape[] = "\x1b[bk";
    assert(terminal_write_for_process_state(101U, &test_output_state,
        block_shape, sizeof(block_shape) - 1U) ==
        (i64)(sizeof(block_shape) - 1U));
    assert(terminal.cursor_shape == TERMINAL_CURSOR_SHAPE_BLOCK);
    static const char restore_bar[] = "\x1b[vk";
    assert(terminal_write_for_process_state(101U, &test_output_state,
        restore_bar, sizeof(restore_bar) - 1U) ==
        (i64)(sizeof(restore_bar) - 1U));
    assert(terminal.cursor_shape == TERMINAL_CURSOR_SHAPE_BAR);

    /* Cursor shape belongs to the active screen, while saved positions stay
     * in each process's output state. The main screen's shape is restored. */
    static const char underline_shape[] = "\x1b[uk";
    assert(terminal_write_for_process_state(101U, &test_output_state,
        underline_shape, sizeof(underline_shape) - 1U) ==
        (i64)(sizeof(underline_shape) - 1U));
    assert(terminal_alternate_enter_process(101U));
    assert(terminal.cursor_shape == TERMINAL_CURSOR_SHAPE_BLOCK);
    static const char bar_shape[] = "\x1b[vk";
    assert(terminal_write_for_process_state(101U, &test_output_state,
        bar_shape, sizeof(bar_shape) - 1U) ==
        (i64)(sizeof(bar_shape) - 1U));
    assert(terminal.cursor_shape == TERMINAL_CURSOR_SHAPE_BAR);
    assert(terminal_alternate_leave_process(101U));
    assert(terminal.cursor_shape == TERMINAL_CURSOR_SHAPE_UNDERLINE);

    /* Restore clamps the saved coordinates against current dimensions. */
    terminal.visible_rows = 2U;
    terminal.visible_cols = 3U;
    static const char shrink_restore[] = "\x1b[-k";
    assert(terminal_write_for_process_state(101U, &test_output_state,
        shrink_restore, sizeof(shrink_restore) - 1U) ==
        (i64)(sizeof(shrink_restore) - 1U));
    assert(terminal.cursor_col == 2U);
    assert(phys_to_live_screen_row(terminal.cursor_phys_row) == 1U);
}

typedef struct {
    u32 row;
    u32 column;
    u32 saved_row;
    u32 saved_column;
    u8 shape;
    bool enabled;
    bool visible;
    bool saved_valid;
} csi_cursor_snapshot_t;

static void prepare_csi_cursor_split_state(void)
{
    initialize(640U, 480U);
    assert(terminal_move_cursor(10U, 10U));
    assert(terminal_set_cursor_visible(true));
    terminal.cursor_shape = TERMINAL_CURSOR_SHAPE_BLOCK;
    test_output_state.saved_cursor_valid = true;
    test_output_state.saved_cursor_row = 7U;
    test_output_state.saved_cursor_column = 8U;
}

static csi_cursor_snapshot_t capture_csi_cursor_snapshot(void)
{
    csi_cursor_snapshot_t snapshot = {
        .row = phys_to_live_screen_row(terminal.cursor_phys_row),
        .column = terminal.cursor_col,
        .saved_row = test_output_state.saved_cursor_row,
        .saved_column = test_output_state.saved_cursor_column,
        .shape = terminal.cursor_shape,
        .enabled = terminal.cursor_enabled,
        .visible = terminal.cursor_visible,
        .saved_valid = test_output_state.saved_cursor_valid,
    };
    return snapshot;
}

static void assert_csi_cursor_snapshot_equal(csi_cursor_snapshot_t left,
                                              csi_cursor_snapshot_t right)
{
    assert(left.row == right.row);
    assert(left.column == right.column);
    assert(left.saved_row == right.saved_row);
    assert(left.saved_column == right.saved_column);
    assert(left.shape == right.shape);
    assert(left.enabled == right.enabled);
    assert(left.visible == right.visible);
    assert(left.saved_valid == right.saved_valid);
}

static void test_csi_cursor_commands_are_write_split_invariant(void)
{
    static const char *const commands[] = {
        "\x1b[3U", "\x1b[3D", "\x1b[3L", "\x1b[3R",
        "\x1b[U", "\x1b[D", "\x1b[L", "\x1b[R",
        "\x1b[30;12p", "\x1b[30x", "\x1b[12y", "\x1b[p",
        "\x1b[hk", "\x1b[sk", "\x1b[bk", "\x1b[uk", "\x1b[vk",
        "\x1b[+k", "\x1b[-k",
    };

    for (u32 command_index = 0U;
         command_index < sizeof(commands) / sizeof(commands[0]);
         command_index++) {
        const char *command = commands[command_index];
        u32 command_length = (u32)strlen(command);
        csi_cursor_snapshot_t expected;

        prepare_csi_cursor_split_state();
        assert(terminal_write_for_process(EDITOR_TEST_PID, command,
                                          command_length) ==
               (i64)command_length);
        expected = capture_csi_cursor_snapshot();

        for (u32 split = 1U; split < command_length; split++) {
            prepare_csi_cursor_split_state();
            assert(terminal_write_for_process(EDITOR_TEST_PID, command,
                                              split) == split);
            assert(terminal_write_for_process(EDITOR_TEST_PID, command + split,
                                              command_length - split) ==
                   (i64)(command_length - split));
            assert_csi_cursor_snapshot_equal(
                capture_csi_cursor_snapshot(), expected);
        }
    }
}

static void test_csi_cursor_invalid_and_process_isolation(void)
{
    terminal_output_state_t other_state;
    terminal_csi_cursor_t rejected;
    initialize(640U, 480U);
    terminal_output_state_init(&other_state);
    static const char invalid_position[] = "\x1b[1;2;3p";
    assert(!terminal_csi_cursor_parse((const u8 *)invalid_position,
        sizeof(invalid_position) - 1U, &rejected));

    static const char invalid_move[] = "\x1b[0U";
    assert(!terminal_csi_cursor_parse((const u8 *)invalid_move,
        sizeof(invalid_move) - 1U, &rejected));

    static const char zero_axis[] = "\x1b[0x";
    assert(!terminal_csi_cursor_parse((const u8 *)zero_axis,
        sizeof(zero_axis) - 1U, &rejected));

    static const char overflow[] = "\x1b[999999999999999999999y";
    assert(!terminal_csi_cursor_parse((const u8 *)overflow,
        sizeof(overflow) - 1U, &rejected));

    static const char malformed_feed[] = "\x1b[1;2;3p";
    assert(terminal_write_for_process_state(101U, &test_output_state,
        malformed_feed, sizeof(malformed_feed) - 1U) ==
        (i64)(sizeof(malformed_feed) - 1U));
    assert(test_output_state.pending_length == 0U);

    static const char start_at_row[] = "\x1b[1;5p";
    assert(terminal_write_for_process_state(101U, &test_output_state,
        start_at_row, sizeof(start_at_row) - 1U) ==
        (i64)(sizeof(start_at_row) - 1U));
    static const char prefix[] = "\x1b[3";
    static const char other_text[] = "UQ";
    static const char suffix[] = "U";
    assert(terminal_write_for_process_state(101U, &test_output_state,
        prefix, sizeof(prefix) - 1U) == (i64)(sizeof(prefix) - 1U));
    assert(test_output_state.pending_length == sizeof(prefix) - 1U);
    assert(terminal_write_for_process_state(102U, &other_state, other_text,
        sizeof(other_text) - 1U) == (i64)(sizeof(other_text) - 1U));
    assert(test_output_state.pending_length == sizeof(prefix) - 1U);
    assert(phys_to_live_screen_row(terminal.cursor_phys_row) == 4U);
    assert(terminal_write_for_process_state(101U, &test_output_state,
        suffix, sizeof(suffix) - 1U) == (i64)(sizeof(suffix) - 1U));
    assert(test_output_state.pending_length == 0U);
    assert(other_state.pending_length == 0U);
    assert(phys_to_live_screen_row(terminal.cursor_phys_row) == 1U);
}

typedef struct {
    u32 cells[12];
    u32 cursor_row;
    u32 cursor_column;
    u32 scroll_top;
    u32 scroll_bottom;
    bool alternate;
    bool auto_wrap;
} csi_edit_snapshot_t;

static void prepare_csi_edit_screen(void)
{
    initialize(52U, 76U);
    assert(terminal.visible_cols == 4U && terminal.visible_rows == 3U);
    for (u32 row = 0U; row < 3U; row++) {
        for (u32 column = 0U; column < 4U; column++) {
            terminal_cell_t *cell = terminal_csi_live_cell(row, column);
            assert(cell);
            cell->codepoint = 'A' + row * 4U + column;
            cell->fg_color = TERMINAL_COLOR_LIGHT_GRAY;
            cell->bg_color = TERMINAL_COLOR_BLACK;
        }
    }
    assert(terminal_move_cursor(1U, 1U));
}

static csi_edit_snapshot_t capture_csi_edit_snapshot(void)
{
    csi_edit_snapshot_t snapshot = {0};
    for (u32 row = 0U; row < 3U; row++)
        for (u32 column = 0U; column < 4U; column++)
            snapshot.cells[row * 4U + column] =
                screen_cell(row, column)->codepoint;
    snapshot.cursor_row = phys_to_live_screen_row(terminal.cursor_phys_row);
    snapshot.cursor_column = terminal.cursor_col;
    snapshot.scroll_top = terminal.scroll_top;
    snapshot.scroll_bottom = terminal.scroll_bottom;
    snapshot.alternate = terminal.alternate_active;
    snapshot.auto_wrap = terminal.auto_wrap;
    return snapshot;
}

static void assert_csi_edit_snapshots_equal(csi_edit_snapshot_t left,
                                             csi_edit_snapshot_t right)
{
    assert(memcmp(left.cells, right.cells, sizeof(left.cells)) == 0);
    assert(left.cursor_row == right.cursor_row);
    assert(left.cursor_column == right.cursor_column);
    assert(left.scroll_top == right.scroll_top);
    assert(left.scroll_bottom == right.scroll_bottom);
    assert(left.alternate == right.alternate);
    assert(left.auto_wrap == right.auto_wrap);
}

static void test_csi_erase_edit_split_invariance(void)
{
    static const char *const commands[] = {
        "\x1b[se", "\x1b[we", "\x1b[ue", "\x1b[de",
        "\x1b[le", "\x1b[re", "\x1b[5e", "\x1b[e",
        "\x1b[5ti", "\x1b[5td", "\x1b[3li", "\x1b[3ld",
        "\x1b[ti", "\x1b[td", "\x1b[li", "\x1b[ld",
    };

    for (u32 command_index = 0U;
         command_index < sizeof(commands) / sizeof(commands[0]);
         command_index++) {
        const char *command = commands[command_index];
        u32 length = (u32)strlen(command);
        csi_edit_snapshot_t expected;

        prepare_csi_edit_screen();
        assert(terminal_write_for_process(EDITOR_TEST_PID, command, length) ==
               (i64)length);
        expected = capture_csi_edit_snapshot();
        for (u32 split = 1U; split < length; split++) {
            prepare_csi_edit_screen();
            assert(terminal_write_for_process(EDITOR_TEST_PID, command,
                                              split) == (i64)split);
            assert(terminal_write_for_process(EDITOR_TEST_PID, command + split,
                    length - split) == (i64)(length - split));
            assert_csi_edit_snapshots_equal(capture_csi_edit_snapshot(),
                                            expected);
        }
    }
}

static void test_csi_erase_edit_semantics(void)
{
    static const char style[] = "\x1b[2;4c";
    static const char position[] = "\x1b[2;2p";
    static const char erase_above[] = "\x1b[ue";
    static const char erase_below[] = "\x1b[de";
    static const char erase_left[] = "\x1b[le";
    static const char erase_right[] = "\x1b[re";
    static const char erase_line[] = "\x1b[we";
    static const char erase_cells[] = "\x1b[99e";
    static const char insert_cells[] = "\x1b[2ti";
    static const char delete_cells[] = "\x1b[2td";
    static const char insert_lines[] = "\x1b[2li";
    static const char delete_lines[] = "\x1b[2ld";
    u32 history_rows;

    prepare_csi_edit_screen();
    history_rows = terminal.history_rows;
    assert(terminal_write_for_process(EDITOR_TEST_PID, style,
        sizeof(style) - 1U) == (i64)(sizeof(style) - 1U));
    assert(terminal_write_for_process(EDITOR_TEST_PID, position,
        sizeof(position) - 1U) == (i64)(sizeof(position) - 1U));
    assert(terminal_write_for_process(EDITOR_TEST_PID, erase_above,
        sizeof(erase_above) - 1U) == (i64)(sizeof(erase_above) - 1U));
    assert(terminal.cursor_col == 1U &&
           phys_to_live_screen_row(terminal.cursor_phys_row) == 1U);
    for (u32 index = 0U; index <= 5U; index++) {
        terminal_cell_t *cell = screen_cell(index / 4U, index % 4U);
        assert(cell->codepoint == ' ' &&
               cell->bg_color == TERMINAL_COLOR_BLUE);
    }
    assert(screen_cell(1U, 2U)->codepoint == 'G');
    assert(terminal.history_rows == history_rows);

    prepare_csi_edit_screen();
    assert(terminal_write_for_process(EDITOR_TEST_PID, position,
        sizeof(position) - 1U) == (i64)(sizeof(position) - 1U));
    assert(terminal_write_for_process(EDITOR_TEST_PID, erase_below,
        sizeof(erase_below) - 1U) == (i64)(sizeof(erase_below) - 1U));
    assert(screen_cell(1U, 0U)->codepoint == 'E');
    for (u32 index = 5U; index < 12U; index++)
        assert(screen_cell(index / 4U, index % 4U)->codepoint == ' ');

    prepare_csi_edit_screen();
    assert(terminal_write_for_process(EDITOR_TEST_PID, position,
        sizeof(position) - 1U) == (i64)(sizeof(position) - 1U));
    assert(terminal_write_for_process(EDITOR_TEST_PID, erase_right,
        sizeof(erase_right) - 1U) == (i64)(sizeof(erase_right) - 1U));
    assert(screen_cell(1U, 0U)->codepoint == 'E');
    for (u32 column = 1U; column < 4U; column++)
        assert(screen_cell(1U, column)->codepoint == ' ');

    prepare_csi_edit_screen();
    assert(terminal_write_for_process(EDITOR_TEST_PID, position,
        sizeof(position) - 1U) == (i64)(sizeof(position) - 1U));
    assert(terminal_write_for_process(EDITOR_TEST_PID, erase_line,
        sizeof(erase_line) - 1U) == (i64)(sizeof(erase_line) - 1U));
    for (u32 column = 0U; column < 4U; column++)
        assert(screen_cell(1U, column)->codepoint == ' ');
    assert(screen_cell(0U, 3U)->codepoint == 'D');
    assert(screen_cell(2U, 0U)->codepoint == 'I');
    prepare_csi_edit_screen();
    assert(terminal_write_for_process(EDITOR_TEST_PID, position,
        sizeof(position) - 1U) == (i64)(sizeof(position) - 1U));
    assert(terminal_write_for_process(EDITOR_TEST_PID, erase_left,
        sizeof(erase_left) - 1U) == (i64)(sizeof(erase_left) - 1U));
    assert(screen_cell(1U, 0U)->codepoint == ' ');
    assert(screen_cell(1U, 1U)->codepoint == ' ');
    assert(screen_cell(1U, 2U)->codepoint == 'G');
    assert(terminal.cursor_col == 1U &&
           phys_to_live_screen_row(terminal.cursor_phys_row) == 1U);

    prepare_csi_edit_screen();
    assert(terminal_move_cursor(0U, 0U));
    assert(terminal_write_for_process(EDITOR_TEST_PID, erase_cells,
        sizeof(erase_cells) - 1U) == (i64)(sizeof(erase_cells) - 1U));
    for (u32 row = 0U; row < 3U; row++)
        for (u32 column = 0U; column < 4U; column++)
            assert(screen_cell(row, column)->codepoint == ' ');
    assert(terminal.cursor_col == 0U &&
           phys_to_live_screen_row(terminal.cursor_phys_row) == 0U);

    prepare_csi_edit_screen();
    u32 history_phys = (terminal.live_top_row_idx + TERMINAL_BUFFER_ROWS - 1U) %
                       TERMINAL_BUFFER_ROWS;
    terminal_cell_at(history_phys, 0U)->codepoint = 'H';
    terminal.history_rows = 1U;
    terminal.top_row_idx = history_phys;
    assert(terminal_write_for_process(EDITOR_TEST_PID, "\x1b[se", 4U) == 4);
    assert(terminal_cell_at(history_phys, 0U)->codepoint == 'H');
    assert(terminal.history_rows == 1U);

    prepare_csi_edit_screen();
    assert(terminal_alternate_enter_process(EDITOR_TEST_PID));
    assert(terminal_write_for_process(EDITOR_TEST_PID, "alt", 3U) == 3);
    assert(terminal_write_for_process(EDITOR_TEST_PID, "\x1b[se", 4U) == 4);
    assert(screen_cell(0U, 0U)->codepoint == ' ');
    assert(terminal_alternate_leave_process(EDITOR_TEST_PID));
    assert(screen_cell(0U, 0U)->codepoint == 'A');

    prepare_csi_edit_screen();
    assert(terminal_write_for_process(EDITOR_TEST_PID, insert_cells,
        sizeof(insert_cells) - 1U) == (i64)(sizeof(insert_cells) - 1U));
    assert(screen_cell(1U, 0U)->codepoint == 'E');
    assert(screen_cell(1U, 1U)->codepoint == ' ');
    assert(screen_cell(1U, 2U)->codepoint == ' ');
    assert(screen_cell(1U, 3U)->codepoint == 'F');
    assert(terminal.cursor_col == 1U &&
           phys_to_live_screen_row(terminal.cursor_phys_row) == 1U);

    prepare_csi_edit_screen();
    assert(terminal_write_for_process(EDITOR_TEST_PID, delete_cells,
        sizeof(delete_cells) - 1U) == (i64)(sizeof(delete_cells) - 1U));
    assert(screen_cell(1U, 0U)->codepoint == 'E');
    assert(screen_cell(1U, 1U)->codepoint == 'H');
    assert(screen_cell(1U, 2U)->codepoint == ' ');
    assert(screen_cell(1U, 3U)->codepoint == ' ');

    prepare_csi_edit_screen();
    assert(terminal_write_for_process(EDITOR_TEST_PID, insert_lines,
        sizeof(insert_lines) - 1U) == (i64)(sizeof(insert_lines) - 1U));
    assert(screen_cell(0U, 0U)->codepoint == 'A');
    for (u32 column = 0U; column < 4U; column++) {
        assert(screen_cell(1U, column)->codepoint == ' ');
        assert(screen_cell(2U, column)->codepoint == ' ');
    }
    assert(terminal.cursor_col == 1U &&
           phys_to_live_screen_row(terminal.cursor_phys_row) == 1U);

    prepare_csi_edit_screen();
    assert(terminal_write_for_process(EDITOR_TEST_PID, delete_lines,
        sizeof(delete_lines) - 1U) == (i64)(sizeof(delete_lines) - 1U));
    assert(screen_cell(0U, 0U)->codepoint == 'A');
    for (u32 column = 0U; column < 4U; column++)
        assert(screen_cell(1U, column)->codepoint == ' ');
    assert(screen_cell(2U, 0U)->codepoint == ' ');
    assert(terminal.cursor_col == 1U &&
           phys_to_live_screen_row(terminal.cursor_phys_row) == 1U);
}

static void test_csi_erase_edit_rejection_and_isolation(void)
{
    terminal_output_state_t other_state;
    terminal_csi_extended_t rejected;
    static const char *const invalid[] = {
        "\x1b[0e", "\x1b[1;2e", "\x1b[999999999999999999999e",
        "\x1b[0ti", "\x1b[2xi", "\x1b[0ld", "\x1b[3;4td",
    };

    prepare_csi_edit_screen();
    terminal_output_state_init(&other_state);
    for (u32 index = 0U; index < sizeof(invalid) / sizeof(invalid[0]);
         index++) {
        usize length = strlen(invalid[index]);
        assert(!terminal_csi_extended_parse((const u8 *)invalid[index],
                                            (u16)length, &rejected));
    }

    static const char malformed_feed[] = "\x1b[0eX";
    assert(terminal_write_for_process_state(101U, &test_output_state,
        malformed_feed, sizeof(malformed_feed) - 1U) ==
        (i64)(sizeof(malformed_feed) - 1U));
    assert(screen_cell(0U, 0U)->codepoint == 'A');
    assert(screen_cell(2U, 3U)->codepoint == 'L');

    prepare_csi_edit_screen();
    terminal_output_state_init(&other_state);
    static const char prefix[] = "\x1b[2t";
    static const char other_suffix[] = "Q";
    static const char owner_suffix[] = "i";
    assert(terminal_write_for_process_state(101U, &test_output_state,
        prefix, sizeof(prefix) - 1U) == (i64)(sizeof(prefix) - 1U));
    assert(test_output_state.pending_length == sizeof(prefix) - 1U);
    assert(memcmp(test_output_state.pending, prefix,
                  sizeof(prefix) - 1U) == 0);
    assert(terminal_write_for_process_state(102U, &other_state,
        other_suffix, sizeof(other_suffix) - 1U) ==
        (i64)(sizeof(other_suffix) - 1U));
    assert(phys_to_live_screen_row(terminal.cursor_phys_row) == 1U &&
           terminal.cursor_col == 2U);
    assert(screen_cell(1U, 1U)->codepoint == 'Q');
    assert(test_output_state.pending_length == sizeof(prefix) - 1U);
    assert(memcmp(test_output_state.pending, prefix,
                  sizeof(prefix) - 1U) == 0);
    assert(other_state.pending_length == 0U);
    u8 complete_sequence[sizeof(prefix)];
    memcpy(complete_sequence, prefix, sizeof(prefix) - 1U);
    complete_sequence[sizeof(prefix) - 1U] = 'i';
    terminal_csi_extended_t parsed_command;
    assert(terminal_csi_extended_parse(complete_sequence,
        sizeof(complete_sequence), &parsed_command));
    assert(parsed_command.kind == TERMINAL_CSI_INSERT_CELLS &&
           parsed_command.count == 2U);
    assert(terminal_write_for_process_state(101U, &test_output_state,
        owner_suffix, sizeof(owner_suffix) - 1U) ==
        (i64)(sizeof(owner_suffix) - 1U));
    assert(screen_cell(1U, 0U)->codepoint == 'E');
    assert(screen_cell(1U, 1U)->codepoint == 'Q');
    assert(screen_cell(1U, 2U)->codepoint == ' ');
    assert(screen_cell(1U, 3U)->codepoint == ' ');
}

static void test_csi_scroll_screen_split_invariance(void)
{
    static const char *const commands[] = {
        "\x1b[us", "\x1b[ds", "\x1b[3us", "\x1b[3ds",
        "\x1b[2;3s", "\x1b[;s", "\x1b[av", "\x1b[mv",
        "\x1b[wv", "\x1b[-wv",
    };

    for (u32 command_index = 0U;
         command_index < sizeof(commands) / sizeof(commands[0]);
         command_index++) {
        const char *command = commands[command_index];
        u32 length = (u32)strlen(command);
        csi_edit_snapshot_t expected;

        prepare_csi_edit_screen();
        if (!strcmp(command, "\x1b[;s")) {
            terminal.scroll_top = 1U;
            terminal.scroll_bottom = 1U;
        }
        if (!strcmp(command, "\x1b[mv"))
            assert(terminal_alternate_enter_process(EDITOR_TEST_PID));
        assert(terminal_write_for_process(EDITOR_TEST_PID, command, length) ==
               (i64)length);
        expected = capture_csi_edit_snapshot();

        for (u32 split = 1U; split < length; split++) {
            prepare_csi_edit_screen();
            if (!strcmp(command, "\x1b[;s")) {
                terminal.scroll_top = 1U;
                terminal.scroll_bottom = 1U;
            }
            if (!strcmp(command, "\x1b[mv"))
                assert(terminal_alternate_enter_process(EDITOR_TEST_PID));
            assert(terminal_write_for_process(EDITOR_TEST_PID, command,
                                              split) == (i64)split);
            assert(terminal_write_for_process(EDITOR_TEST_PID, command + split,
                    length - split) == (i64)(length - split));
            assert_csi_edit_snapshots_equal(capture_csi_edit_snapshot(),
                                            expected);
        }
    }
}

static void test_csi_scroll_regions_and_screen_state(void)
{
    static const char region[] = "\x1b[2;3s";
    static const char scroll_up[] = "\x1b[us";
    static const char scroll_down[] = "\x1b[ds";
    static const char reset_region[] = "\x1b[;s";
    static const char enter_alternate[] = "\x1b[av";
    static const char return_main[] = "\x1b[mv";
    static const char disable_wrap[] = "\x1b[-wv";
    static const char enable_wrap[] = "\x1b[wv";

    prepare_csi_edit_screen();
    u32 history_rows = terminal.history_rows;
    assert(terminal_write_for_process(EDITOR_TEST_PID, region,
        sizeof(region) - 1U) == (i64)(sizeof(region) - 1U));
    assert(terminal.scroll_top == 1U && terminal.scroll_bottom == 2U);
    assert(terminal_write_for_process(EDITOR_TEST_PID, scroll_up,
        sizeof(scroll_up) - 1U) == (i64)(sizeof(scroll_up) - 1U));
    assert(screen_cell(0U, 0U)->codepoint == 'A');
    assert(screen_cell(1U, 0U)->codepoint == 'I');
    for (u32 column = 0U; column < 4U; column++)
        assert(screen_cell(2U, column)->codepoint == ' ');
    assert(terminal.history_rows == history_rows);
    assert(terminal.cursor_col == 1U &&
           phys_to_live_screen_row(terminal.cursor_phys_row) == 1U);
    assert(terminal_write_for_process(EDITOR_TEST_PID, scroll_down,
        sizeof(scroll_down) - 1U) == (i64)(sizeof(scroll_down) - 1U));
    for (u32 column = 0U; column < 4U; column++)
        assert(screen_cell(1U, column)->codepoint == ' ');
    assert(screen_cell(2U, 0U)->codepoint == 'I');

    assert(terminal_write_for_process(EDITOR_TEST_PID, reset_region,
        sizeof(reset_region) - 1U) == (i64)(sizeof(reset_region) - 1U));
    assert(terminal.scroll_top == 0U && terminal.scroll_bottom == 2U);

    initialize(52U, 400U);
    static const char long_region[] = "\x1b[5;20s";
    assert(terminal.visible_rows >= 20U);
    assert(terminal_write_for_process(EDITOR_TEST_PID, long_region,
        sizeof(long_region) - 1U) == (i64)(sizeof(long_region) - 1U));
    assert(terminal.scroll_top == 4U && terminal.scroll_bottom == 19U);

    static const char edit_region[] = "\x1b[1;2s";
    static const char insert_line[] = "\x1b[li";
    static const char delete_line[] = "\x1b[ld";
    prepare_csi_edit_screen();
    assert(terminal_write_for_process(EDITOR_TEST_PID, edit_region,
        sizeof(edit_region) - 1U) == (i64)(sizeof(edit_region) - 1U));
    assert(terminal_move_cursor(0U, 0U));
    assert(terminal_write_for_process(EDITOR_TEST_PID, insert_line,
        sizeof(insert_line) - 1U) == (i64)(sizeof(insert_line) - 1U));
    assert(screen_cell(0U, 0U)->codepoint == ' ');
    assert(screen_cell(1U, 0U)->codepoint == 'A');
    assert(screen_cell(2U, 0U)->codepoint == 'I');

    prepare_csi_edit_screen();
    assert(terminal_write_for_process(EDITOR_TEST_PID, edit_region,
        sizeof(edit_region) - 1U) == (i64)(sizeof(edit_region) - 1U));
    assert(terminal_move_cursor(0U, 0U));
    assert(terminal_write_for_process(EDITOR_TEST_PID, delete_line,
        sizeof(delete_line) - 1U) == (i64)(sizeof(delete_line) - 1U));
    assert(screen_cell(0U, 0U)->codepoint == 'E');
    assert(screen_cell(1U, 0U)->codepoint == ' ');
    assert(screen_cell(2U, 0U)->codepoint == 'I');

    prepare_csi_edit_screen();
    assert(terminal_write_for_process(EDITOR_TEST_PID, region,
        sizeof(region) - 1U) == (i64)(sizeof(region) - 1U));
    assert(terminal_write_for_process(EDITOR_TEST_PID, disable_wrap,
        sizeof(disable_wrap) - 1U) == (i64)(sizeof(disable_wrap) - 1U));
    terminal_clear_locked();
    assert(terminal_write_for_process(EDITOR_TEST_PID, "ABCD", 4U) == 4);
    assert(terminal.cursor_col == 3U);
    assert(terminal_write_for_process(EDITOR_TEST_PID, "X", 1U) == 1);
    assert(screen_cell(0U, 3U)->codepoint == 'X');
    assert(screen_cell(1U, 0U)->codepoint == ' ');
    assert(terminal_write_for_process(EDITOR_TEST_PID, enable_wrap,
        sizeof(enable_wrap) - 1U) == (i64)(sizeof(enable_wrap) - 1U));
    assert(terminal_write_for_process(EDITOR_TEST_PID, "YZ", 2U) == 2);
    assert(screen_cell(0U, 3U)->codepoint == 'Y');
    assert(screen_cell(1U, 0U)->codepoint == 'Z');

    prepare_csi_edit_screen();
    assert(terminal_write_for_process(EDITOR_TEST_PID, region,
        sizeof(region) - 1U) == (i64)(sizeof(region) - 1U));
    assert(terminal_write_for_process(EDITOR_TEST_PID, disable_wrap,
        sizeof(disable_wrap) - 1U) == (i64)(sizeof(disable_wrap) - 1U));
    assert(terminal_write_for_process(EDITOR_TEST_PID, enter_alternate,
        sizeof(enter_alternate) - 1U) == (i64)(sizeof(enter_alternate) - 1U));
    assert(terminal.alternate_active && terminal.auto_wrap);
    assert(terminal.scroll_top == 0U && terminal.scroll_bottom == 2U);
    terminal_output_state_t other_state;
    terminal_output_state_init(&other_state);
    static const char unauthorized_return[] = "\x1b[mv";
    assert(terminal_write_for_process_state(EDITOR_TEST_PID + 1U, &other_state,
        unauthorized_return, sizeof(unauthorized_return) - 1U) ==
        MG_ERR_ACCESS_DENIED);
    assert(terminal.alternate_active);
    assert(terminal_write_for_process(EDITOR_TEST_PID, return_main,
        sizeof(return_main) - 1U) == (i64)(sizeof(return_main) - 1U));
    assert(!terminal.alternate_active && !terminal.auto_wrap);
    assert(terminal.scroll_top == 1U && terminal.scroll_bottom == 2U);
    assert(screen_cell(0U, 0U)->codepoint == 'A');
}

static void test_csi_scroll_rejection(void)
{
    terminal_csi_extended_t rejected;
    static const char *const invalid[] = {
        "\x1b[0us", "\x1b[0ds", "\x1b[0;2s", "\x1b[3;2s",
        "\x1b[2;999s", "\x1b[1;2;3s", "\x1b[1;2us",
        "\x1b[999999999999999999999;2s", "\x1b[zwv",
    };

    prepare_csi_edit_screen();
    for (u32 index = 0U; index < sizeof(invalid) / sizeof(invalid[0]);
         index++) {
        usize length = strlen(invalid[index]);
        assert(!terminal_csi_extended_parse((const u8 *)invalid[index],
                                            (u16)length, &rejected));
    }
}

static void test_erase_screen_preserves_history_and_cursor(void)
{
    static const char position[] = "\x1b[4;3p";
    static const char clear[] = "\x1b[se";
    static const char clear_and_home[] = "\x1b[se\x1b[p";

    initialize(240U, 160U);
    for (u32 line = 0U; line < terminal.visible_rows + 2U; line++) {
        assert(terminal_write_for_process(EDITOR_TEST_PID, "H\n", 2U) == 2);
    }
    assert(terminal.top_row_idx > 0U);
    u32 old_top = terminal.live_top_row_idx;
    u32 old_history_rows = terminal.history_rows;
    u32 old_cursor_phys;
    u32 retained_row = (old_top + TERMINAL_BUFFER_ROWS - 1U) %
                       TERMINAL_BUFFER_ROWS;
    assert(terminal_cell_at(retained_row, 0U)->codepoint == 'H');
    assert(terminal_write_for_process(EDITOR_TEST_PID, position,
        sizeof(position) - 1U) == (i64)(sizeof(position) - 1U));
    u32 old_cursor_row = phys_to_live_screen_row(terminal.cursor_phys_row);
    u32 old_cursor_column = terminal.cursor_col;
    assert(terminal_set_cursor_visible(true));
    assert_cursor_at(2U, 3U);

    assert(terminal_write_for_process(EDITOR_TEST_PID, clear,
        sizeof(clear) - 1U) == (i64)(sizeof(clear) - 1U));
    assert(terminal.live_top_row_idx == old_top);
    assert(terminal.top_row_idx == old_top);
    assert(terminal.history_rows == old_history_rows);
    assert(phys_to_live_screen_row(terminal.cursor_phys_row) ==
           old_cursor_row);
    assert(terminal.cursor_col == old_cursor_column);
    assert(terminal.cursor_enabled && terminal.cursor_visible);
    assert_cursor_at(2U, 3U);
    assert(terminal_cell_at(retained_row, 0U)->codepoint == 'H');
    for (u32 row = 0U; row < terminal.visible_rows; row++)
        for (u32 column = 0U; column < terminal.visible_cols; column++)
            assert(screen_cell(row, column)->codepoint == ' ');
    assert_pixels_match_cells();

    /* Screen erasure leaves retained scrollback available. The erased live
     * page itself is not shifted into history. */
    assert(terminal_set_raw_input_for_process(EDITOR_TEST_PID, true) == MG_OK);
    terminal_key_event_t page_up = scroll_event(TERMINAL_KEY_PAGE_UP, 0U, 0U);
    terminal_key_event_t returned = {0};
    assert(read_scroll_event(&page_up, &returned) == MG_ERR_WOULD_BLOCK);
    assert(terminal.top_row_idx != terminal.live_top_row_idx);
    assert(terminal_cell_at(screen_to_phys_row(0U), 0U)->codepoint == 'H');
    assert_pixels_match_cells();
    terminal_key_event_t live = scroll_event(TERMINAL_KEY_PAGE_DOWN,
        TERMINAL_KEY_MODIFIER_LEFT_ALT, 0U);
    assert(read_scroll_event(&live, &returned) == MG_ERR_WOULD_BLOCK);
    assert(terminal_view_is_live_locked());
    assert(terminal_set_raw_input_for_process(EDITOR_TEST_PID, false) == MG_OK);

    /* Positioning moves the cursor but leaves existing visible cells alone. */
    initialize(240U, 160U);
    assert(terminal_write_for_process(EDITOR_TEST_PID, "keep", 4U) == 4);
    assert(terminal_write_for_process(EDITOR_TEST_PID, position,
        sizeof(position) - 1U) == (i64)(sizeof(position) - 1U));
    assert_cursor_at(2U, 3U);
    assert(screen_cell(0U, 0U)->codepoint == 'k');

    /* The compound operation has the explicit home effect. */
    assert(terminal_write_for_process(EDITOR_TEST_PID, clear_and_home,
        sizeof(clear_and_home) - 1U) ==
        (i64)(sizeof(clear_and_home) - 1U));
    assert_cursor_at(0U, 0U);
    for (u32 row = 0U; row < terminal.visible_rows; row++)
        for (u32 column = 0U; column < terminal.visible_cols; column++)
            assert(screen_cell(row, column)->codepoint == ' ');
    assert_pixels_match_cells();

    /* The same viewport semantics apply to the alternate ring; returning to
     * main restores its original cells and cursor. */
    initialize(240U, 160U);
    assert(terminal_write_for_process(EDITOR_TEST_PID, "main", 4U) == 4);
    assert(terminal_alternate_enter_process(EDITOR_TEST_PID));
    assert(terminal_write_for_process(EDITOR_TEST_PID, "alternate", 9U) == 9);
    assert(terminal_write_for_process(EDITOR_TEST_PID, position,
        sizeof(position) - 1U) == (i64)(sizeof(position) - 1U));
    old_cursor_phys = terminal.cursor_phys_row;
    old_cursor_column = terminal.cursor_col;
    old_top = terminal.top_row_idx;
    assert(terminal_write_for_process(EDITOR_TEST_PID, clear,
        sizeof(clear) - 1U) == (i64)(sizeof(clear) - 1U));
    assert(terminal.alternate_active && terminal.top_row_idx == old_top);
    assert(terminal.cursor_phys_row == old_cursor_phys);
    assert(terminal.cursor_col == old_cursor_column);
    assert_cursor_at(2U, 3U);
    assert(screen_cell(0U, 0U)->codepoint == ' ');
    assert(terminal_alternate_leave_process(EDITOR_TEST_PID));
    assert(screen_cell(0U, 0U)->codepoint == 'm');
    assert_cursor_at(0U, 4U);
    assert_pixels_match_cells();
}

static void test_erase_screen_preserves_older_history(void)
{
    static const char clear[] = "\x1b[se";
    static const char clear_and_home[] = "\x1b[se\x1b[p";
    terminal_key_event_t returned = {0};
    terminal_key_event_t event;
    u32 prior_live;
    u32 prior_history;

    initialize(196U, 92U); /* Twenty-one columns by four visible rows. */
    for (u32 index = 0U; index < 12U; index++)
        assert(terminal_write_for_process(EDITOR_TEST_PID, "older-row\n", 10U) ==
               10);
    for (u32 index = 0U; index < 4U; index++)
        assert(terminal_write_for_process(EDITOR_TEST_PID, "recent-row\n", 11U) ==
               11);
    assert(screen_contains_ascii("recent-row"));
    assert(terminal.history_rows > 0U);
    prior_live = terminal.live_top_row_idx;
    prior_history = terminal.history_rows;

    assert(terminal_write_for_process(EDITOR_TEST_PID, clear,
        sizeof(clear) - 1U) == (i64)(sizeof(clear) - 1U));
    assert(terminal.live_top_row_idx == prior_live);
    assert(terminal.top_row_idx == prior_live);
    assert(terminal.history_rows == prior_history);
    assert(!screen_contains_ascii("recent-row"));
    assert_pixels_match_cells();

    /* Page Up still navigates to rows that preceded the erased live screen. */
    assert(terminal_set_raw_input_for_process(EDITOR_TEST_PID, true) == MG_OK);
    event = scroll_event(TERMINAL_KEY_PAGE_UP, 0U, 0U);
    assert(read_scroll_event(&event, &returned) == MG_ERR_WOULD_BLOCK);
    assert(terminal.top_row_idx != prior_live);
    assert_pixels_match_cells();
    event = scroll_event(TERMINAL_KEY_PAGE_UP,
                         TERMINAL_KEY_MODIFIER_LEFT_ALT, 0U);
    assert(read_scroll_event(&event, &returned) == MG_ERR_WOULD_BLOCK);
    assert(screen_contains_ascii("older-row"));
    assert_pixels_match_cells();
    event = scroll_event(TERMINAL_KEY_PAGE_DOWN,
                         TERMINAL_KEY_MODIFIER_RIGHT_ALT, 0U);
    assert(read_scroll_event(&event, &returned) == MG_ERR_WOULD_BLOCK);
    assert(terminal_view_is_live_locked());

    /* Cursor positioning remains independent: screen erase keeps its row and
     * column, while home changes them. Output after the erase targets live cells. */
    static const char position[] = "\x1b[4;3p";
    assert(terminal_write_for_process(EDITOR_TEST_PID, position,
        sizeof(position) - 1U) == (i64)(sizeof(position) - 1U));
    assert(terminal_write_for_process(EDITOR_TEST_PID, clear,
        sizeof(clear) - 1U) == (i64)(sizeof(clear) - 1U));
    assert(phys_to_live_screen_row(terminal.cursor_phys_row) == 2U &&
           terminal.cursor_col == 3U);
    assert(terminal_write_for_process(EDITOR_TEST_PID, "Z", 1U) == 1);
    assert(screen_cell(2U, 3U)->codepoint == 'Z');

    /* Repeated visible-screen erases do not add rows to or consume
     * scrollback. */
    assert(terminal_write_for_process(EDITOR_TEST_PID, clear_and_home,
        sizeof(clear_and_home) - 1U) == (i64)(sizeof(clear_and_home) - 1U));
    u32 history_before_repeated_erases = terminal.history_rows;
    for (u32 index = 0U; index < 140U; index++)
        assert(terminal_write_for_process(EDITOR_TEST_PID, clear,
            sizeof(clear) - 1U) == (i64)(sizeof(clear) - 1U));
    assert(terminal.history_rows == history_before_repeated_erases);
    assert(terminal.history_rows + terminal.visible_rows <=
           TERMINAL_BUFFER_ROWS);
    assert(terminal.top_row_idx == terminal.live_top_row_idx);
    assert_pixels_match_cells();
    event = scroll_event(TERMINAL_KEY_PAGE_UP,
                         TERMINAL_KEY_MODIFIER_LEFT_ALT, 0U);
    assert(read_scroll_event(&event, &returned) == MG_ERR_WOULD_BLOCK);
    assert(terminal_rows_back() == terminal.history_rows);
    assert_pixels_match_cells();
    assert(terminal_set_raw_input_for_process(EDITOR_TEST_PID, false) == MG_OK);
}

static void test_say_no_newline_erase_and_home(void)
{
    char *say_clear_only[] = {"say", "-ne", "\\e[se"};
    char *say_position[] = {"say", "-ne", "\\e[p"};
    char *say_clear[] = {"say", "-ne", "\\e[se\\e[p"};
    char *say_clear_with_newline[] = {"say", "-e", "\\e[se\\e[p"};
    static const char clear_home[] = "\x1b[se\x1b[p";

    initialize(120U, 92U);
    assert(terminal_write_for_process(EDITOR_TEST_PID, "before", 6U) == 6);
    static const char nonzero_position[] = "\x1b[4;2pmarker";
    assert(terminal_write_for_process(EDITOR_TEST_PID, nonzero_position,
        sizeof(nonzero_position) - 1U) ==
        (i64)(sizeof(nonzero_position) - 1U));
    u32 prompt_row = phys_to_screen_row(terminal.cursor_phys_row);
    u32 prompt_column = terminal.cursor_col;
    assert(prompt_row == 1U && prompt_column == 9U);
    assert(say_main(3, say_clear_only) == 0);
    assert_cursor_at(prompt_row, prompt_column);
    for (u32 row = 0U; row < terminal.visible_rows; row++)
        for (u32 column = 0U; column < terminal.visible_cols; column++)
            assert(screen_cell(row, column)->codepoint == ' ');
    assert(terminal_write_for_process(EDITOR_TEST_PID, "prompt", 6U) == 6);
    assert(screen_cell(prompt_row, prompt_column)->codepoint == 'p');

    initialize(120U, 92U);
    assert(terminal_write_for_process(EDITOR_TEST_PID, "keep", 4U) == 4);
    assert(say_main(3, say_position) == 0);
    assert_cursor_at(0U, 0U);
    assert(screen_cell(0U, 0U)->codepoint == 'k');

    initialize(120U, 56U);
    assert(terminal_write_for_process(EDITOR_TEST_PID, "old", 3U) == 3);
    assert(say_main(3, say_clear) == 0);
    assert(terminal.cursor_phys_row == screen_to_phys_row(0U));
    assert(terminal.cursor_col == 0U);
    assert(terminal_write_for_process(EDITOR_TEST_PID, "P", 1U) == 1);
    assert(screen_cell(0U, 0U)->codepoint == 'P');

    initialize(120U, 56U);
    assert(terminal_write_for_process(EDITOR_TEST_PID, "old", 3U) == 3);
    assert(terminal_write_for_process(EDITOR_TEST_PID, clear_home,
                                      sizeof(clear_home) - 1U) ==
           (i64)(sizeof(clear_home) - 1U));
    assert(terminal.cursor_phys_row == screen_to_phys_row(0U));
    assert(terminal.cursor_col == 0U);

    initialize(120U, 56U);
    assert(say_main(3, say_clear_with_newline) == 0);
    assert(terminal.cursor_phys_row == screen_to_phys_row(1U));
    assert(terminal.cursor_col == 0U);
}

static void test_ctrl_l_clears_and_homes_before_prompt_redraw(void)
{
    static const char prompt[] = "shell> ";
    mg_terminal_key_event_t events[] = {
        {.version = 1U, .keycode = 0x0fU,
         .modifiers = MG_TERMINAL_MODIFIER_LEFT_CTRL, .codepoint = 'l'},
    };
    mg_line_editor_t editor;
    char buffer[16];

    initialize(240U, 160U);
    assert(terminal_write_for_process(EDITOR_TEST_PID,
        "previous output", sizeof("previous output") - 1U) ==
        (i64)(sizeof("previous output") - 1U));
    line_editor_init(&editor, buffer, sizeof(buffer), prompt);
    line_editor_set_key_event_input(&editor, true);
    assert(line_editor_prepare_next_prompt(&editor) == MG_OK);
    assert_cursor_at(1U, (u32)strlen(prompt));
    set_editor_test_key_events(events, sizeof(events) / sizeof(events[0]));

    assert(line_editor_read_line(&editor) == MG_ERR_END_OF_FILE);
    assert(clear_screen_called);
    assert(clear_screen_row == 0U && clear_screen_column == 0U);
    assert(screen_cell(0U, 0U)->codepoint == 's');
    assert_cursor_at(0U, (u32)strlen(prompt));
    assert_pixels_match_cells();

    /* Ctrl+L erases the visible cells in place; it does not move the erased
     * page into scrollback. */
    assert(terminal_set_raw_input_for_process(EDITOR_TEST_PID, true) == MG_OK);
    terminal_key_event_t page_up = scroll_event(TERMINAL_KEY_PAGE_UP, 0U, 0U);
    terminal_key_event_t returned = {0};
    assert(read_scroll_event(&page_up, &returned) == MG_ERR_WOULD_BLOCK);
    assert(!screen_contains_ascii("previous output"));
    assert(terminal.history_rows == 0U);
    assert_pixels_match_cells();
    assert(terminal_set_raw_input_for_process(EDITOR_TEST_PID, false) == MG_OK);
}

static void test_csi_palette_indices(void)
{
    for (u32 color = 0U; color < TERMINAL_COLOR_COUNT; color++) {
        char sequence[64];
        int length;
        initialize(116U, 92U);
        length = snprintf(sequence, sizeof(sequence),
            "\x1b[%ucF\x1b[;%ucB", color, color);
        assert(length > 0 && (usize)length < sizeof(sequence));
        assert(terminal_write_for_process(EDITOR_TEST_PID, sequence,
            (u64)length) == length);
        assert(screen_cell(0U, 0U)->codepoint == 'F');
        assert(screen_cell(0U, 0U)->fg_color == color);
        assert(screen_cell(0U, 0U)->bg_color == TERMINAL_COLOR_BLACK);
        assert(screen_cell(0U, 1U)->codepoint == 'B');
        assert(screen_cell(0U, 1U)->fg_color == color);
        assert(screen_cell(0U, 1U)->bg_color == color);
    }
}

static void assert_cursor_at(u32 row, u32 column)
{
    assert(phys_to_screen_row(terminal.cursor_phys_row) == row);
    assert(terminal.cursor_col == column);
}

static void test_canonical_cursor_motion(void)
{
    static const char start[] = "\x1b[5;3pX";
    static const char right[] = "\x1b[2R";
    static const char up[] = "\x1b[U";
    static const char left[] = "\x1b[3L";
    static const char down[] = "\x1b[2D";
    static const char right_edge[] = "\x1b[4294967295R";
    static const char down_edge[] = "\x1b[4294967295D";
    static const char up_edge[] = "\x1b[4294967295U";
    static const char left_edge[] = "\x1b[4294967295L";

    initialize(116U, 92U);
    assert(terminal_write_for_process(EDITOR_TEST_PID, start,
        sizeof(start) - 1U) == (i64)(sizeof(start) - 1U));
    assert(screen_cell(2U, 4U)->codepoint == 'X');
    assert_cursor_at(2U, 5U);
    assert(terminal_write_for_process(EDITOR_TEST_PID, right,
        sizeof(right) - 1U) == (i64)(sizeof(right) - 1U));
    assert_cursor_at(2U, 7U);
    assert(terminal_write_for_process(EDITOR_TEST_PID, up,
        sizeof(up) - 1U) == (i64)(sizeof(up) - 1U));
    assert_cursor_at(1U, 7U);
    assert(terminal_write_for_process(EDITOR_TEST_PID, left,
        sizeof(left) - 1U) == (i64)(sizeof(left) - 1U));
    assert_cursor_at(1U, 4U);
    assert(terminal_write_for_process(EDITOR_TEST_PID, down,
        sizeof(down) - 1U) == (i64)(sizeof(down) - 1U));
    assert_cursor_at(3U, 4U);

    assert(terminal_write_for_process(EDITOR_TEST_PID, right_edge,
        sizeof(right_edge) - 1U) == (i64)(sizeof(right_edge) - 1U));
    assert_cursor_at(3U, terminal.visible_cols - 1U);
    assert(terminal_write_for_process(EDITOR_TEST_PID, down_edge,
        sizeof(down_edge) - 1U) == (i64)(sizeof(down_edge) - 1U));
    assert_cursor_at(terminal.visible_rows - 1U, terminal.visible_cols - 1U);
    assert(terminal_write_for_process(EDITOR_TEST_PID, up_edge,
        sizeof(up_edge) - 1U) == (i64)(sizeof(up_edge) - 1U));
    assert_cursor_at(0U, terminal.visible_cols - 1U);
    assert(terminal_write_for_process(EDITOR_TEST_PID, left_edge,
        sizeof(left_edge) - 1U) == (i64)(sizeof(left_edge) - 1U));
    assert_cursor_at(0U, 0U);

    static const char zero_motion[] = "\x1b[0R";
    assert(terminal_write_for_process(EDITOR_TEST_PID, zero_motion,
        sizeof(zero_motion) - 1U) == (i64)(sizeof(zero_motion) - 1U));
    assert(screen_cell(0U, 0U)->codepoint == UTF8_REPLACEMENT_CODEPOINT);
    assert(screen_cell(0U, 1U)->codepoint == '[');
}

static void test_canonical_alternate_screen_commands(void)
{
    static const char enter_and_write[] = "\x1b[avA";
    static const char repeated_enter[] = "\x1b[av";
    static const char write_and_return[] = "\x1b[2;1pB\x1b[mvX";
    static const char repeated_return[] = "\x1b[mvY";

    initialize(240U, 160U);
    assert(terminal_write_for_process(EDITOR_TEST_PID, "normal", 6U) == 6);
    assert(terminal_write_for_process(EDITOR_TEST_PID, enter_and_write,
        sizeof(enter_and_write) - 1U) ==
        (i64)(sizeof(enter_and_write) - 1U));
    assert(terminal.alternate_active &&
           terminal.alternate_owner_pid == EDITOR_TEST_PID);
    assert(screen_cell(0U, 0U)->codepoint == 'A');
    assert_cursor_at(0U, 1U);

    terminal_output_state_t other_process_state;
    terminal_output_state_init(&other_process_state);
    static const char unauthorized_main[] = "\x1b[mv";
    assert(terminal_write_for_process_state(EDITOR_TEST_PID + 1U,
        &other_process_state, unauthorized_main,
        sizeof(unauthorized_main) - 1U) == MG_ERR_ACCESS_DENIED);
    assert(terminal.alternate_active && screen_cell(0U, 0U)->codepoint == 'A');

    assert(terminal_write_for_process(EDITOR_TEST_PID, repeated_enter,
        sizeof(repeated_enter) - 1U) == (i64)(sizeof(repeated_enter) - 1U));
    assert(terminal.alternate_active);
    assert(screen_cell(0U, 0U)->codepoint == 'A');
    assert_cursor_at(0U, 1U);

    assert(terminal_write_for_process(EDITOR_TEST_PID, write_and_return,
        sizeof(write_and_return) - 1U) ==
        (i64)(sizeof(write_and_return) - 1U));
    assert(!terminal.alternate_active);
    assert(screen_cell(0U, 0U)->codepoint == 'n');
    assert(screen_cell(0U, 6U)->codepoint == 'X');
    assert_cursor_at(0U, 7U);

    assert(terminal_write_for_process(EDITOR_TEST_PID, repeated_return,
        sizeof(repeated_return) - 1U) ==
        (i64)(sizeof(repeated_return) - 1U));
    assert(!terminal.alternate_active);
    assert(screen_cell(0U, 7U)->codepoint == 'Y');
}

static void test_escape_recovery_and_literal_output(void)
{
    initialize(116U, 92U);
    static const char first[] = "\x1b[2;";
    static const char second[] = "4cG";
    assert(terminal_write_for_process(EDITOR_TEST_PID, first,
        sizeof(first) - 1U) == (i64)(sizeof(first) - 1U));
    assert(terminal.cursor_col == 0U);
    assert(terminal_write_for_process(EDITOR_TEST_PID, second,
        sizeof(second) - 1U) == (i64)(sizeof(second) - 1U));
    assert(screen_cell(0U, 0U)->codepoint == 'G');
    assert(screen_cell(0U, 0U)->fg_color == TERMINAL_COLOR_GREEN);

    static const char unknown[] = "\x1b[qX";
    u32 before = terminal.cursor_col;
    assert(terminal_write_for_process(EDITOR_TEST_PID, unknown,
        sizeof(unknown) - 1U) == (i64)(sizeof(unknown) - 1U));
    assert(screen_cell(0U, before)->codepoint == UTF8_REPLACEMENT_CODEPOINT);
    assert(screen_cell(0U, before + 1U)->codepoint == '[');
    assert(screen_cell(0U, before + 2U)->codepoint == 'q');
    assert(screen_cell(0U, before + 3U)->codepoint == 'X');
    assert(test_output_state.foreground == TERMINAL_COLOR_GREEN);

    initialize(116U, 92U);
    static const char invalid_position[] = "\x1b[0;1p";
    assert(terminal_write_for_process(EDITOR_TEST_PID, invalid_position,
        sizeof(invalid_position) - 1U) ==
        (i64)(sizeof(invalid_position) - 1U));
    assert(terminal.cursor_col == sizeof(invalid_position) - 1U);

    /* An authorized literal-data write is a parser barrier and cannot clear
     * the screen or change the writer's format state. */
    static const char literal[] = "\x1b[seliteral";
    initialize(116U, 92U);
    assert(terminal_write_for_process(EDITOR_TEST_PID, "keep", 4U) == 4);
    before = terminal.cursor_col;
    u32 existing = screen_cell(0U, 0U)->codepoint;
    assert(terminal_write_literal_for_process(EDITOR_TEST_PID,
        &test_output_state, literal, sizeof(literal) - 1U) ==
        (i64)(sizeof(literal) - 1U));
    assert(screen_cell(0U, 0U)->codepoint == existing);
    assert(screen_cell(0U, before)->codepoint == UTF8_REPLACEMENT_CODEPOINT);

    initialize(1200U, 92U);
    static const char incomplete[] = "\x1b[2;";
    assert(terminal_write_for_process(EDITOR_TEST_PID, incomplete,
        sizeof(incomplete) - 1U) == (i64)(sizeof(incomplete) - 1U));
    assert(terminal.cursor_col == 0U);
    terminal_output_finish_for_process(EDITOR_TEST_PID, &test_output_state);
    assert(terminal.cursor_col == sizeof(incomplete) - 1U);
    assert(screen_cell(0U, 0U)->codepoint == UTF8_REPLACEMENT_CODEPOINT);

    initialize(1200U, 1200U);
    u8 oversized[TERMINAL_CONTROL_SEQUENCE_MAX + 4U];
    oversized[0] = 0x1bU;
    oversized[1] = '[';
    memset(oversized + 2U, '0', sizeof(oversized) - 2U);
    assert(terminal_write_for_process(EDITOR_TEST_PID, (const char *)oversized,
        sizeof(oversized)) == (i64)sizeof(oversized));
    assert(terminal.cursor_col == sizeof(oversized));
}

typedef struct {
    terminal_output_state_t state;
    u64 process_id;
    u8 color;
    char letter;
    i64 result;
} concurrent_style_writer_t;

static volatile u32 concurrent_writers_ready;
static volatile u32 concurrent_writers_go;

static void *concurrent_style_writer(void *argument)
{
    concurrent_style_writer_t *writer = (concurrent_style_writer_t *)argument;
    char sequence[32] = {0};
    usize offset = 0U;
    sequence[offset++] = 0x1b;
    sequence[offset++] = '[';
    sequence[offset++] = (char)('0' + writer->color);
    sequence[offset++] = 'c';
    memset(sequence + offset, writer->letter, 6U); offset += 6U;
    __atomic_add_fetch(&concurrent_writers_ready, 1U, __ATOMIC_RELEASE);
    while (!__atomic_load_n(&concurrent_writers_go, __ATOMIC_ACQUIRE)) { }
    writer->result = terminal_write_for_process_state(writer->process_id,
        &writer->state, sequence, offset);
    return NULL;
}

static void test_concurrent_process_style_state(void)
{
    concurrent_style_writer_t writers[2] = {
        {.process_id = 101U, .color = TERMINAL_COLOR_GREEN,
         .letter = 'G', .result = 0},
        {.process_id = 102U, .color = TERMINAL_COLOR_RED,
         .letter = 'R', .result = 0},
    };
    host_thread_t threads[2];

    initialize(116U, 92U);
    terminal_output_state_init(&writers[0].state);
    terminal_output_state_init(&writers[1].state);
    concurrent_writers_ready = 0U;
    concurrent_writers_go = 0U;
    assert(host_thread_create(&threads[0], concurrent_style_writer,
                              &writers[0]) == 0);
    assert(host_thread_create(&threads[1], concurrent_style_writer,
                              &writers[1]) == 0);
    while (__atomic_load_n(&concurrent_writers_ready, __ATOMIC_ACQUIRE) != 2U) { }
    __atomic_store_n(&concurrent_writers_go, 1U, __ATOMIC_RELEASE);
    assert(host_thread_join(&threads[0]) == 0);
    assert(host_thread_join(&threads[1]) == 0);
    assert(writers[0].result > 0 && writers[1].result > 0);

    u32 first = screen_cell(0U, 0U)->codepoint;
    assert(first == 'G' || first == 'R');
    for (u32 index = 0U; index < 12U; index++) {
        bool initial = index < 6U;
        u32 row = index / terminal.visible_cols;
        u32 column = index % terminal.visible_cols;
        terminal_cell_t *cell = screen_cell(row, column);
        char expected = initial ? (char)first : (first == 'G' ? 'R' : 'G');
        u8 color = expected == 'G' ? TERMINAL_COLOR_GREEN :
                   TERMINAL_COLOR_RED;
        assert(cell->codepoint == (u32)expected);
        assert(cell->fg_color == color);
    }
    assert(writers[0].state.foreground == TERMINAL_COLOR_GREEN);
    assert(writers[1].state.foreground == TERMINAL_COLOR_RED);

    /* An incomplete command from one process cannot be completed by another
     * process's output. */
    initialize(116U, 92U);
    static const char prefix[] = "\x1b[2;";
    static const char other[] = "\x1b[1cR";
    static const char suffix[] = "4cG";
    assert(terminal_write_for_process_state(101U, &writers[0].state,
        prefix, sizeof(prefix) - 1U) == (i64)(sizeof(prefix) - 1U));
    assert(terminal_write_for_process_state(102U, &writers[1].state,
        other, sizeof(other) - 1U) == (i64)(sizeof(other) - 1U));
    assert(screen_cell(0U, 0U)->codepoint == 'R');
    assert(screen_cell(0U, 0U)->fg_color == TERMINAL_COLOR_RED);
    assert(terminal_write_for_process_state(101U, &writers[0].state,
        suffix, sizeof(suffix) - 1U) == (i64)(sizeof(suffix) - 1U));
    assert(screen_cell(0U, 1U)->codepoint == 'G');
    assert(screen_cell(0U, 1U)->fg_color == TERMINAL_COLOR_GREEN);

    initialize(116U, 92U);
    assert(terminal_alternate_enter_process(9U));
    assert(terminal_write_for_process_state(9U, &writers[0].state,
        "owner", 5U) == 5);
    u32 cell = screen_cell(0U, 0U)->codepoint;
    static const char denied[] = "\x1b[se";
    assert(terminal_write_for_process_state(7U, &test_output_state,
        denied, sizeof(denied) - 1U) == MG_ERR_ACCESS_DENIED);
    assert(screen_cell(0U, 0U)->codepoint == cell);
    assert(terminal_alternate_leave_process(9U));
}

static void test_utf8_across_write_boundaries(void)
{
    static const char first[] = {(char)0xe2};
    static const char remainder[] = {(char)0x82, (char)0xac};
    static const char malformed[] = {(char)0xe2, 'A'};

    initialize(100U, 56U);
    terminal_write_bytes(first, sizeof(first));
    assert(terminal.cursor_col == 0U);
    terminal_write_bytes(remainder, sizeof(remainder));
    assert(terminal.cursor_col == 1U);
    assert(screen_cell(0U, 0U)->codepoint == 0x20acU);

    terminal_clear();
    terminal_write_bytes(malformed, sizeof(malformed));
    assert(screen_cell(0U, 0U)->codepoint == UTF8_REPLACEMENT_CODEPOINT);
    assert(screen_cell(0U, 1U)->codepoint == 'A');
}

static void test_alternate_screen_restores_normal_ring(void)
{
    initialize(60U, 56U);
    assert(terminal_write_for_process(1U, "normal", 6U) == 6);
    assert(terminal.cursor_col == 1U);
    assert(phys_to_screen_row(terminal.cursor_phys_row) == 1U);

    assert(terminal_alternate_enter_process(42U));
    assert(terminal.alternate_active && terminal.alternate_owner_pid == 42U);
    assert(terminal.cursor_col == 0U);
    assert(phys_to_screen_row(terminal.cursor_phys_row) == 0U);
    assert(screen_cell(0U, 0U)->codepoint == ' ');
    assert(terminal_write_for_process(1U, "blocked", 7U) ==
           MG_ERR_ACCESS_DENIED);
    assert(terminal_write_for_process(42U, "alternate", 9U) == 9);
    assert(screen_cell(0U, 0U)->codepoint == 'a');
    assert(!terminal_alternate_leave_process(1U));
    assert(terminal.alternate_active);

    assert(terminal_alternate_leave_process(42U));
    assert(!terminal.alternate_active && !terminal.saved_normal.valid);
    assert(terminal.cursor_col == 1U);
    assert(phys_to_screen_row(terminal.cursor_phys_row) == 1U);
    assert(screen_cell(0U, 0U)->codepoint == 'n');
    assert(screen_cell(0U, 1U)->codepoint == 'o');
    assert(screen_cell(0U, 4U)->codepoint == 'a');
    assert(screen_cell(1U, 0U)->codepoint == 'l');
}

static void test_normal_screen_key_event_ownership(void)
{
    terminal_key_event_t event;

    initialize(160U, 80U);
    mock_raw_input = false;
    mock_raw_input_includes_cooked = false;
    preserving_release_count = 0;
    assert(terminal_set_raw_input_for_process(42U, true) == MG_OK);
    assert(terminal.key_event_owner_pid == 42U && mock_raw_input);
    assert(mock_raw_input_includes_cooked);
    static const char denied_alternate[] = "\x1b[av";
    assert(terminal_write_for_process(43U, denied_alternate,
        sizeof(denied_alternate) - 1U) ==
        (i64)(sizeof(denied_alternate) - 1U));
    assert(!terminal.alternate_active && terminal.key_event_owner_pid == 42U);
    assert(terminal_read_key_event_for_process(43U, 0, &event) ==
           MG_ERR_ACCESS_DENIED);
    assert(terminal_set_raw_input_for_process(43U, true) == MG_ERR_BUSY);
    assert(terminal_set_raw_input_for_process(42U, false) == MG_OK);
    assert(terminal.key_event_owner_pid == 0U && !mock_raw_input);
    assert(preserving_release_count == 1U);

    assert(terminal_set_raw_input_for_process(42U, true) == MG_OK);
    assert(terminal_alternate_leave_process(42U));
    assert(terminal.key_event_owner_pid == 0U && !mock_raw_input);

    assert(terminal_alternate_enter_process(99U));
    assert(terminal_set_raw_input_for_process(42U, true) ==
           MG_ERR_ACCESS_DENIED);
    assert(terminal_set_raw_input_for_process(99U, true) == MG_OK);
    assert(mock_raw_input && !mock_raw_input_includes_cooked);
    assert(terminal_alternate_leave_process(99U));
    assert(!mock_raw_input);
}

static void test_disjoint_dirty_rows_do_not_copy_clean_rows(void)
{
    initialize(640U, 480U);
    terminal_reset_dirty();
    terminal_mark_dirty(1U);
    terminal_mark_dirty(terminal.visible_rows - 1U);
    terminal_flush_dirty_locked();
    assert(flush_calls == 2U);
    assert(flushed_start[0] == TERMINAL_MARGIN_Y + terminal_line_height());
    assert(flushed_height[0] == terminal_line_height());
    assert(flushed_start[1] == TERMINAL_MARGIN_Y +
           (terminal.visible_rows - 1U) * terminal_line_height());
    assert(flushed_height[1] == terminal_line_height());
    assert(stats.vram_bytes_copied ==
           2ULL * terminal_line_height() * mock_width * sizeof(u32));
    terminal_flush_dirty_locked();
    assert(flush_calls == 2U);

    flush_calls = 0;
    terminal_mark_dirty(2U);
    terminal_mark_dirty(4U);
    terminal_mark_dirty(3U);
    terminal_flush_dirty_locked();
    assert(flush_calls == 1U);
    assert(flushed_height[0] == 3U * terminal_line_height());

    flush_calls = 0;
    terminal_mark_all_dirty();
    terminal_flush_dirty_locked();
    assert(flush_calls == 1U);
    assert(flushed_height[0] == terminal.visible_rows * terminal_line_height());
}

static void test_input_redraw_is_presented_as_one_transaction(void)
{
    static const char prompt[] = "developer ~: ";
    static const char input[] = "x";
    const usize prompt_length = sizeof(prompt) - 1U;

    initialize(400U, 160U);
    assert(terminal_prepare_input_line_for_process(7U));
    assert(terminal_write_styled_for_process(
               7U, prompt, prompt_length, TERMINAL_COLOR_GREEN,
               TERMINAL_COLOR_BLACK) == (i64)prompt_length);
    assert(terminal_input_cursor_for_process(7U, (u32)prompt_length,
                                             (u32)prompt_length));

    flush_calls = 0;
    assert(terminal_begin_batch_for_process(7U));
    assert(terminal_input_cursor_for_process(7U, 0U,
                                             (u32)(prompt_length + 1U)));
    assert(flush_calls == 0U);
    assert(terminal_write_styled_for_process(
               7U, prompt, prompt_length, TERMINAL_COLOR_GREEN,
               TERMINAL_COLOR_BLACK) == (i64)prompt_length);
    assert(terminal_write_for_process(7U, input, sizeof(input) - 1U) ==
           (i64)(sizeof(input) - 1U));
    assert(terminal_input_cursor_for_process(
        7U, (u32)(prompt_length + 1U), (u32)(prompt_length + 1U)));
    assert(flush_calls == 0U);
    assert(terminal_end_batch_for_process(7U));

    assert(flush_calls == 1U);
    assert(terminal.cursor_col == prompt_length + 1U);
    assert(screen_cell(0U, 0U)->codepoint == 'd');
    assert(screen_cell(0U, 0U)->fg_color == TERMINAL_COLOR_GREEN);
    assert(screen_cell(0U, prompt_length)->codepoint == 'x');
}

static void test_production_line_editor_incremental_rendering(void)
{
    static const char prompt[] = "developer ~: ";
    static const char typed_input[] = "abcdef\n";
    char buffer[64];
    mg_line_editor_t editor;
    render_measurement_t before;
    render_measurement_t after;
    u64 append_glyphs;
    u32 append_flushes;

    initialize(640U, 240U);
    line_editor_init(&editor, buffer, sizeof(buffer), prompt);
    line_editor_set_prompt_style(&editor, MG_TERMINAL_COLOR_GREEN,
                                 MG_TERMINAL_COLOR_BLACK);
    set_editor_test_input(typed_input);
    assert(line_editor_prepare_next_prompt(&editor) == MG_OK);
    terminal_reset_stats();
    flush_calls = 0;
    before = render_measurement();
    assert(line_editor_read_line(&editor) == 6);
    /* The input fixture records the renderer state immediately before each
     * byte is consumed.  The seventh sample follows the sixth typed byte. */
    assert(editor_test_read_count == sizeof(typed_input) - 1U);
    after = editor_test_reads[editor_test_read_count - 1U];
    append_glyphs = after.glyphs - before.glyphs;
    append_flushes = after.flushes - before.flushes;
    /* The same production fixture measured 123 glyph renders before the
     * incremental redraw implementation. Only the final cursor is painted. */
    printf("line editor append: prior=123 current=%llu (%u%% fewer), "
           "flushes=%u bytes=%llu\n",
           (unsigned long long)append_glyphs,
           (unsigned)((123U - append_glyphs) * 100U / 123U),
           append_flushes,
           (unsigned long long)(after.copied_bytes - before.copied_bytes));
    assert(append_glyphs == 18U);
    assert(append_flushes == 6U);
    assert(strcmp(buffer, "abcdef") == 0);

    {
        static const char cursor_input[] = "abc\x1b[D\n";
        render_measurement_t before_move;
        render_measurement_t after_move;
        initialize(640U, 240U);
        line_editor_init(&editor, buffer, sizeof(buffer), prompt);
        line_editor_set_prompt_style(&editor, MG_TERMINAL_COLOR_GREEN,
                                     MG_TERMINAL_COLOR_BLACK);
        set_editor_test_input(cursor_input);
        assert(line_editor_prepare_next_prompt(&editor) == MG_OK);
        terminal_reset_stats();
        flush_calls = 0;
        assert(line_editor_read_line(&editor) == 3);
        assert(editor_test_read_count == sizeof(cursor_input) - 1U);
        before_move = editor_test_reads[5];
        after_move = editor_test_reads[6];
        printf("line editor cursor move: glyphs=%llu flushes=%u\n",
               (unsigned long long)(after_move.glyphs - before_move.glyphs),
               after_move.flushes - before_move.flushes);
        assert(after_move.glyphs - before_move.glyphs == 2U);
        assert(after_move.flushes - before_move.flushes == 1U);
        assert(strcmp(buffer, "abc") == 0);
    }

    {
        static const char middle_input[] = "ac\x1b[Db\n";
        render_measurement_t before_insert;
        render_measurement_t after_insert;
        initialize(640U, 240U);
        line_editor_init(&editor, buffer, sizeof(buffer), prompt);
        line_editor_set_prompt_style(&editor, MG_TERMINAL_COLOR_GREEN,
                                     MG_TERMINAL_COLOR_BLACK);
        set_editor_test_input(middle_input);
        assert(line_editor_prepare_next_prompt(&editor) == MG_OK);
        terminal_reset_stats();
        flush_calls = 0;
        assert(line_editor_read_line(&editor) == 3);
        assert(editor_test_read_count == sizeof(middle_input) - 1U);
        before_insert = editor_test_reads[5];
        after_insert = editor_test_reads[6];
        assert(after_insert.glyphs - before_insert.glyphs == 4U);
        assert(after_insert.flushes - before_insert.flushes == 1U);
        assert(strcmp(buffer, "abc") == 0);
        assert(screen_cell(0U, (u32)strlen(prompt))->codepoint == 'a');
        assert(screen_cell(0U, (u32)strlen(prompt) + 1U)->codepoint == 'b');
        assert(screen_cell(0U, (u32)strlen(prompt) + 2U)->codepoint == 'c');
    }

    {
        static const char backspace_input[] = "abc\b\n";
        render_measurement_t before_delete;
        render_measurement_t after_delete;
        initialize(640U, 240U);
        line_editor_init(&editor, buffer, sizeof(buffer), prompt);
        line_editor_set_prompt_style(&editor, MG_TERMINAL_COLOR_GREEN,
                                     MG_TERMINAL_COLOR_BLACK);
        set_editor_test_input(backspace_input);
        assert(line_editor_prepare_next_prompt(&editor) == MG_OK);
        terminal_reset_stats();
        flush_calls = 0;
        assert(line_editor_read_line(&editor) == 2);
        before_delete = editor_test_reads[3];
        after_delete = editor_test_reads[4];
        assert(after_delete.glyphs - before_delete.glyphs == 3U);
        assert(after_delete.flushes - before_delete.flushes == 1U);
        assert(strcmp(buffer, "ab") == 0);
        assert(screen_cell(0U, (u32)strlen(prompt) + 2U)->codepoint == ' ');
    }

    {
        static const char history_input[] = {
            'd', 'r', 'a', 'f', 't', EDITOR_ACTION_ESCAPE,
            EDITOR_ACTION_CSI, EDITOR_ACTION_MARKER,
            EDITOR_ACTION_ENCODE(EDITOR_ACTION_HISTORY_PREVIOUS),
            EDITOR_ACTION_ESCAPE, EDITOR_ACTION_CSI, EDITOR_ACTION_MARKER,
            EDITOR_ACTION_ENCODE(EDITOR_ACTION_HISTORY_NEXT), '\n'
        };
        static char history_storage[4U * 32U];
        char draft_storage[32];
        mg_line_history_t history;
        render_measurement_t before_history;
        render_measurement_t after_history;
        render_measurement_t before_draft;
        render_measurement_t after_draft;
        initialize(640U, 240U);
        line_editor_init(&editor, buffer, sizeof(buffer), prompt);
        line_editor_set_prompt_style(&editor, MG_TERMINAL_COLOR_GREEN,
                                     MG_TERMINAL_COLOR_BLACK);
        line_editor_history_init(&history, history_storage, 32U, 4U);
        assert(line_editor_history_add_text(&history, "historic-command"));
        line_editor_history_set_draft(&history, draft_storage,
                                      sizeof(draft_storage));
        line_editor_set_history(&editor, &history);
        editor_test_input = history_input;
        editor_test_input_length = sizeof(history_input);
        editor_test_input_offset = 0;
        editor_test_read_count = 0;
        assert(line_editor_prepare_next_prompt(&editor) == MG_OK);
        terminal_reset_stats();
        flush_calls = 0;
        assert(line_editor_read_line(&editor) == 5);
        assert(editor_test_read_count == sizeof(history_input));
        before_history = editor_test_reads[8];
        after_history = editor_test_reads[9];
        before_draft = editor_test_reads[12];
        after_draft = editor_test_reads[13];
        assert(after_history.glyphs - before_history.glyphs == 18U);
        assert(after_history.flushes - before_history.flushes == 1U);
        assert(after_draft.glyphs - before_draft.glyphs == 18U);
        assert(after_draft.flushes - before_draft.flushes == 1U);
        assert(strcmp(buffer, "draft") == 0);
        assert(screen_cell(0U, 0U)->fg_color == TERMINAL_COLOR_GREEN);
    }

    {
        static const char completion_input[] = "x\t\n";
        render_measurement_t before_completion;
        render_measurement_t after_completion;
        initialize(640U, 240U);
        line_editor_init(&editor, buffer, sizeof(buffer), prompt);
        line_editor_set_prompt_style(&editor, MG_TERMINAL_COLOR_GREEN,
                                     MG_TERMINAL_COLOR_BLACK);
        line_editor_set_completion(&editor, replace_with_completion,
                                   (void *)"completed-path");
        set_editor_test_input(completion_input);
        assert(line_editor_prepare_next_prompt(&editor) == MG_OK);
        terminal_reset_stats();
        flush_calls = 0;
        assert(line_editor_read_line(&editor) == 14);
        before_completion = editor_test_reads[1];
        after_completion = editor_test_reads[2];
        assert(after_completion.glyphs - before_completion.glyphs == 16U);
        assert(after_completion.flushes - before_completion.flushes == 1U);
        assert(strcmp(buffer, "completed-path") == 0);
        assert(screen_cell(0U, 0U)->fg_color == TERMINAL_COLOR_GREEN);
    }

    {
        static const char completion_input[] = "x\t\n";
        initialize(640U, 240U);
        line_editor_init(&editor, buffer, sizeof(buffer), prompt);
        line_editor_set_prompt_style(&editor, MG_TERMINAL_COLOR_GREEN,
                                     MG_TERMINAL_COLOR_BLACK);
        line_editor_set_completion(&editor, replace_after_clearing_prompt,
                                   (void *)"completed-path");
        set_editor_test_input(completion_input);
        assert(line_editor_prepare_next_prompt(&editor) == MG_OK);
        assert(line_editor_read_line(&editor) == 14);
        assert(strcmp(buffer, "completed-path") == 0);
        assert(screen_cell(0U, 0U)->codepoint == 'd');
        assert(screen_cell(0U, 0U)->fg_color == TERMINAL_COLOR_GREEN);
        assert(screen_cell(0U, (u32)strlen(prompt))->codepoint == 'c');
    }

    {
        char long_input[82];
        char long_buffer[128];
        initialize(640U, 240U);
        memset(long_input, 'x', 80U);
        long_input[80] = '\n';
        long_input[81] = '\0';
        line_editor_init(&editor, long_buffer, sizeof(long_buffer), prompt);
        line_editor_set_prompt_style(&editor, MG_TERMINAL_COLOR_GREEN,
                                     MG_TERMINAL_COLOR_BLACK);
        set_editor_test_input(long_input);
        assert(line_editor_prepare_next_prompt(&editor) == MG_OK);
        assert(line_editor_read_line(&editor) == 80);
        assert(editor.length == 80U);
        assert(screen_cell(1U, 0U)->codepoint == 'x');
        assert(screen_cell(1U, 15U)->codepoint == 'x');
    }
}

int main(int argument_count, char **arguments)
{
    bool run_all = argument_count == 1;

    if (run_all || !strcmp(arguments[1], "palette"))
        test_classic_palette_rgb();
    if (run_all || !strcmp(arguments[1], "cell-background-spacing"))
        test_terminal_cell_background_covers_row_spacing();
    if (run_all || !strcmp(arguments[1], "geometry"))
        test_dimensions_fit_owned_ring();
    if (run_all || !strcmp(arguments[1], "startup-cursor"))
        test_startup_cursor_hidden_until_input();
    if (run_all || !strcmp(arguments[1], "kernel-diagnostics"))
        test_kernel_diagnostics_use_owned_console_ring();
    if (run_all || !strcmp(arguments[1], "clear-history"))
        test_terminal_clear_erases_retained_session_rows();
    if (run_all || !strcmp(arguments[1], "ctrl-c-key-event-compatibility"))
        test_ctrl_c_key_event_compatibility();
    if (run_all || !strcmp(arguments[1], "scrollback-navigation"))
        test_scrollback_navigation_and_input_order();
    if (run_all || !strcmp(arguments[1], "scrollback-output"))
        test_scrollback_output_and_eviction();
    if (run_all || !strcmp(arguments[1], "scrollback-clear-alt"))
        test_scrollback_clear_cursor_and_alternate_passthrough();
    if (run_all || !strcmp(arguments[1], "session-history-reset"))
        test_session_history_reset_state();
    if (run_all || !strcmp(arguments[1], "ring"))
        test_ring_wrap_and_scrolling();
    if (run_all || !strcmp(arguments[1], "scroll-pixels"))
        test_scroll_cursor_pixels();
    if (run_all || !strcmp(arguments[1], "editor-scroll-pixels"))
        test_line_editor_scroll_pixels();
    if (run_all || !strcmp(arguments[1], "narrow-flush"))
        test_unchanged_cells_and_narrow_flush();
    if (run_all || !strcmp(arguments[1], "tab"))
        test_tab_stops_and_deferred_wrap();
    if (run_all || !strcmp(arguments[1], "cursor"))
        test_wrap_cursor_stays_in_last_cell();
    if (run_all || !strcmp(arguments[1], "literal-escape"))
        test_escape_sequences_are_literal();
    if (run_all || !strcmp(arguments[1], "bell"))
        test_bell_requests_attention_without_cell_output();
    if (run_all || !strcmp(arguments[1], "esc-controls"))
        test_native_escape_commands();
    if (run_all || !strcmp(arguments[1], "csi-style"))
        test_csi_character_styling();
    if (run_all || !strcmp(arguments[1], "csi-style-state"))
        test_csi_style_rejection_and_split_state();
    if (run_all || !strcmp(arguments[1], "csi-cursor"))
        test_csi_cursor_commands();
    if (run_all || !strcmp(arguments[1], "csi-cursor-state"))
        test_csi_cursor_controls_and_saved_position();
    if (run_all || !strcmp(arguments[1], "csi-cursor-splits"))
        test_csi_cursor_commands_are_write_split_invariant();
    if (run_all || !strcmp(arguments[1], "csi-cursor-invalid"))
        test_csi_cursor_invalid_and_process_isolation();
    if (run_all || !strcmp(arguments[1], "csi-erase-edit-splits"))
        test_csi_erase_edit_split_invariance();
    if (run_all || !strcmp(arguments[1], "csi-erase-edit"))
        test_csi_erase_edit_semantics();
    if (run_all || !strcmp(arguments[1], "csi-erase-edit-invalid"))
        test_csi_erase_edit_rejection_and_isolation();
    if (run_all || !strcmp(arguments[1], "csi-scroll-screen-splits"))
        test_csi_scroll_screen_split_invariance();
    if (run_all || !strcmp(arguments[1], "csi-scroll-screen"))
        test_csi_scroll_regions_and_screen_state();
    if (run_all || !strcmp(arguments[1], "csi-scroll-invalid"))
        test_csi_scroll_rejection();
    if (run_all || !strcmp(arguments[1], "csi-clear-position"))
        test_erase_screen_preserves_history_and_cursor();
    if (run_all || !strcmp(arguments[1], "csi-clear-history"))
        test_erase_screen_preserves_older_history();
    if (run_all || !strcmp(arguments[1], "say-clear"))
        test_say_no_newline_erase_and_home();
    if (run_all || !strcmp(arguments[1], "ctrl-l-clear-home"))
        test_ctrl_l_clears_and_homes_before_prompt_redraw();
    if (run_all || !strcmp(arguments[1], "csi-palette"))
        test_csi_palette_indices();
    if (run_all || !strcmp(arguments[1], "esc-motion"))
        test_canonical_cursor_motion();
    if (run_all || !strcmp(arguments[1], "esc-screens"))
        test_canonical_alternate_screen_commands();
    if (run_all || !strcmp(arguments[1], "esc-recovery"))
        test_escape_recovery_and_literal_output();
    if (run_all || !strcmp(arguments[1], "csi-concurrent"))
        test_concurrent_process_style_state();
    if (run_all || !strcmp(arguments[1], "utf8"))
        test_utf8_across_write_boundaries();
    if (run_all || !strcmp(arguments[1], "alternate"))
        test_alternate_screen_restores_normal_ring();
    if (run_all || !strcmp(arguments[1], "input-owner"))
        test_normal_screen_key_event_ownership();
    if (run_all || !strcmp(arguments[1], "dirty"))
        test_disjoint_dirty_rows_do_not_copy_clean_rows();
    if (run_all || !strcmp(arguments[1], "input-redraw"))
        test_input_redraw_is_presented_as_one_transaction();
    if (run_all || !strcmp(arguments[1], "editor-cursor"))
        test_incremental_edit_keeps_cursor_visible();
    if (run_all || !strcmp(arguments[1], "editor-incremental"))
        test_production_line_editor_incremental_rendering();
    free(pixel_backbuffer);
    free(pixel_display);
    puts("terminal renderer: pixel scrollback, session-history reset, startup cursor ownership, geometry, native CSI commands, screen ownership, literal data, UTF-8 and incremental editing passed");
    return 0;
}
