/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

/* Exercise Reed's production keymap, motion, selection, and search helpers. */
#include "../../userspace/reed/editor.c"
#include "../shared/clipboard_fixture.h"

static long fail_malloc_after = -1;

#if !defined(__APPLE__)
void *__real_malloc(size_t size);
#endif

void *__wrap_malloc(size_t size)
{
    if (fail_malloc_after == 0) {
        fail_malloc_after = -1;
        return NULL;
    }
    if (fail_malloc_after > 0) fail_malloc_after--;
    return __real_malloc(size);
}

static mg_terminal_key_event_t key(u32 keycode, u32 modifiers)
{
    mg_terminal_key_event_t event = {0};
    event.keycode = keycode;
    event.modifiers = modifiers;
    return event;
}

static void editor_with_text(reed_editor_t *editor, const char *text)
{
    usize length = strlen(text);

    memset(editor, 0, sizeof(*editor));
    assert(reed_buffer_init(&editor->buffer));
    assert(reed_buffer_replace(&editor->buffer, text, length));
    reed_config_defaults(&editor->config);
    editor->screen_rows = 24U;
    editor->screen_columns = 80U;
}

static void expect_text(const reed_buffer_t *buffer, const char *expected)
{
    char actual[256];

    assert(reed_buffer_copy(buffer, actual, sizeof(actual), NULL));
    assert(strcmp(actual, expected) == 0);
}

static usize line_visual_rows_for_test(const reed_editor_t *editor,
                                       usize line)
{
    usize start;
    usize end;
    assert(reed_buffer_line_bounds(&editor->buffer, line, &start, &end));
    (void)start;
    return layout_rows_for_width(editor,
        line_display_column(editor, line, end));
}

static void test_complete_keymap(void)
{
    mg_terminal_key_event_t event;

#define EXPECT(keycode_, modifiers_, action_) do { \
    event = key((keycode_), (modifiers_)); \
    assert(normal_action(&event) == (action_)); \
} while (0)
#define EXPECT_NONE(keycode_, modifiers_) \
    EXPECT((keycode_), (modifiers_), REED_ACTION_NONE)

    EXPECT(HID_KEY_H, 0, REED_ACTION_MOVE_LEFT);
    EXPECT(HID_KEY_J, 0, REED_ACTION_MOVE_DOWN);
    EXPECT(HID_KEY_K, 0, REED_ACTION_MOVE_UP);
    EXPECT(HID_KEY_L, 0, REED_ACTION_MOVE_RIGHT);
    EXPECT(HID_KEY_LEFT, 0, REED_ACTION_MOVE_LEFT);
    EXPECT(HID_KEY_DOWN, 0, REED_ACTION_MOVE_DOWN);
    EXPECT(HID_KEY_UP, 0, REED_ACTION_MOVE_UP);
    EXPECT(HID_KEY_RIGHT, 0, REED_ACTION_MOVE_RIGHT);
    EXPECT(HID_KEY_B, 0, REED_ACTION_WORD_PREVIOUS_END);
    EXPECT(HID_KEY_B, MG_TERMINAL_MODIFIER_RIGHT_SHIFT,
           REED_ACTION_WORD_CURRENT_PREVIOUS_START);
    EXPECT(HID_KEY_N, 0, REED_ACTION_WORD_CURRENT_NEXT_END);
    EXPECT(HID_KEY_N, MG_TERMINAL_MODIFIER_LEFT_SHIFT,
           REED_ACTION_WORD_NEXT_START);
    EXPECT(HID_KEY_A, 0, REED_ACTION_LINE_START);
    EXPECT(HID_KEY_E, 0, REED_ACTION_LINE_END);
    EXPECT(HID_KEY_A, MG_TERMINAL_MODIFIER_LEFT_SHIFT,
           REED_ACTION_LINE_START_INSERT);
    EXPECT(HID_KEY_E, MG_TERMINAL_MODIFIER_RIGHT_SHIFT,
           REED_ACTION_LINE_END_INSERT);
    EXPECT(HID_KEY_HOME, 0, REED_ACTION_LINE_START);
    EXPECT(HID_KEY_END, 0, REED_ACTION_LINE_END);
    EXPECT(HID_KEY_HOME, MG_TERMINAL_MODIFIER_LEFT_CTRL,
           REED_ACTION_DOCUMENT_START);
    EXPECT(HID_KEY_END, MG_TERMINAL_MODIFIER_RIGHT_CTRL,
           REED_ACTION_DOCUMENT_END);
    EXPECT(HID_KEY_G, 0, REED_ACTION_DOCUMENT_START);
    EXPECT(HID_KEY_G, MG_TERMINAL_MODIFIER_LEFT_SHIFT,
           REED_ACTION_DOCUMENT_END);
    EXPECT(HID_KEY_LEFT_BRACKET, 0, REED_ACTION_PARAGRAPH_PREVIOUS);
    EXPECT(HID_KEY_RIGHT_BRACKET, 0, REED_ACTION_PARAGRAPH_NEXT);
    EXPECT(HID_KEY_PAGE_UP, 0, REED_ACTION_PAGE_UP);
    EXPECT(HID_KEY_PAGE_DOWN, 0, REED_ACTION_PAGE_DOWN);
    EXPECT(HID_KEY_O, 0, REED_ACTION_OPEN_BELOW);
    EXPECT(HID_KEY_O, MG_TERMINAL_MODIFIER_LEFT_SHIFT,
           REED_ACTION_OPEN_ABOVE);
    EXPECT(HID_KEY_S, 0, REED_ACTION_SELECT_CHARACTER);
    EXPECT(HID_KEY_S, MG_TERMINAL_MODIFIER_LEFT_SHIFT,
           REED_ACTION_SELECT_LINE);
    EXPECT(HID_KEY_S, MG_TERMINAL_MODIFIER_RIGHT_ALT,
           REED_ACTION_SELECT_ALL);
    EXPECT(HID_KEY_D, 0, REED_ACTION_DELETE_CHAR);
    EXPECT(HID_KEY_BACKSPACE, 0, REED_ACTION_DELETE_LEFT);
    EXPECT(HID_KEY_DELETE, 0, REED_ACTION_DELETE_RIGHT);
    EXPECT(HID_KEY_U, 0, REED_ACTION_UNDO);
    EXPECT(HID_KEY_U, MG_TERMINAL_MODIFIER_LEFT_SHIFT, REED_ACTION_REDO);
    EXPECT(HID_KEY_SLASH, 0, REED_ACTION_COMMAND);
    EXPECT(HID_KEY_SLASH, MG_TERMINAL_MODIFIER_LEFT_SHIFT,
           REED_ACTION_SEARCH_PROMPT);

    /* Clipboard operations and replaced legacy aliases remain unbound. */
    EXPECT(HID_KEY_C, 0, REED_ACTION_COPY);
    EXPECT(HID_KEY_X, 0, REED_ACTION_CUT);
    EXPECT(HID_KEY_V, 0, REED_ACTION_PASTE);
    EXPECT_NONE(0x1aU, 0); /* w */
    EXPECT_NONE(0x1aU, MG_TERMINAL_MODIFIER_LEFT_ALT);
    EXPECT_NONE(HID_KEY_O, MG_TERMINAL_MODIFIER_LEFT_ALT);
    EXPECT_NONE(HID_KEY_O, MG_TERMINAL_MODIFIER_LEFT_ALT |
                           MG_TERMINAL_MODIFIER_LEFT_SHIFT);
    EXPECT_NONE(0x33U, 0); /* ; */
    EXPECT_NONE(0x33U, MG_TERMINAL_MODIFIER_LEFT_SHIFT);
    EXPECT_NONE(HID_KEY_B, MG_TERMINAL_MODIFIER_LEFT_ALT);
    EXPECT_NONE(HID_KEY_A, MG_TERMINAL_MODIFIER_LEFT_ALT);
    EXPECT_NONE(HID_KEY_E, MG_TERMINAL_MODIFIER_LEFT_ALT);
    EXPECT_NONE(HID_KEY_S, MG_TERMINAL_MODIFIER_LEFT_ALT |
                          MG_TERMINAL_MODIFIER_LEFT_SHIFT);
    EXPECT_NONE(0x14U, MG_TERMINAL_MODIFIER_LEFT_ALT); /* Alt+Q */
    EXPECT_NONE(HID_KEY_LEFT, MG_TERMINAL_MODIFIER_LEFT_SHIFT);
    EXPECT_NONE(HID_KEY_S, MG_TERMINAL_MODIFIER_LEFT_CTRL);
    EXPECT_NONE(HID_KEY_G, MG_TERMINAL_MODIFIER_LEFT_GUI);

#undef EXPECT_NONE
#undef EXPECT
}

static void force_zero_gap(reed_buffer_t *buffer)
{
    usize length = reed_buffer_length(buffer);

    buffer->capacity = length;
    buffer->gap_start = length;
    buffer->gap_end = length;
}

static void test_open_lines(void)
{
    reed_editor_t editor;
    char *saved;
    usize saved_length;

    editor_with_text(&editor, "first\nlast");
    assert(reed_buffer_cursor_set(&editor.buffer, 2U));
    dispatch_normal(&editor, &(mg_terminal_key_event_t){
        .keycode = HID_KEY_O
    });
    expect_text(&editor.buffer, "first\n\nlast");
    assert(editor.mode == REED_MODE_INSERT && editor.insert_recorded);
    assert(reed_buffer_cursor(&editor.buffer) == 6U);
    assert(insert_codepoint(&editor, 'x'));
    finish_insert(&editor);
    expect_text(&editor.buffer, "first\nx\nlast");
    assert(reed_buffer_undo(&editor.buffer));
    expect_text(&editor.buffer, "first\nlast");
    assert(reed_buffer_redo(&editor.buffer));
    expect_text(&editor.buffer, "first\nx\nlast");
    reed_buffer_destroy(&editor.buffer);

    /* Shift+O opens before the current line, including at the first line. */
    editor_with_text(&editor, "first\nlast");
    assert(reed_buffer_cursor_set(&editor.buffer, 0U));
    dispatch_normal(&editor, &(mg_terminal_key_event_t){
        .keycode = HID_KEY_O,
        .modifiers = MG_TERMINAL_MODIFIER_LEFT_SHIFT
    });
    expect_text(&editor.buffer, "\nfirst\nlast");
    assert(reed_buffer_cursor(&editor.buffer) == 0U);
    assert(editor.mode == REED_MODE_INSERT);
    assert(insert_codepoint(&editor, 'x'));
    finish_insert(&editor);
    expect_text(&editor.buffer, "x\nfirst\nlast");
    assert(reed_buffer_undo(&editor.buffer));
    expect_text(&editor.buffer, "first\nlast");
    assert(reed_buffer_redo(&editor.buffer));
    expect_text(&editor.buffer, "x\nfirst\nlast");
    reed_buffer_destroy(&editor.buffer);

    /* Opening below an unterminated final line preserves its file format. */
    editor_with_text(&editor, "first\nlast");
    assert(reed_buffer_set_final_newline(&editor.buffer, false));
    assert(!reed_buffer_has_final_newline(&editor.buffer));
    assert(reed_buffer_cursor_set(&editor.buffer,
                                 reed_buffer_length(&editor.buffer)));
    dispatch_normal(&editor, &(mg_terminal_key_event_t){
        .keycode = HID_KEY_O
    });
    expect_text(&editor.buffer, "first\nlast\n");
    assert(reed_buffer_line_count(&editor.buffer) == 3U);
    assert(reed_buffer_cursor(&editor.buffer) == reed_buffer_length(
        &editor.buffer));
    assert(reed_buffer_has_final_newline(&editor.buffer));
    assert(reed_buffer_copy_file_allocated(&editor.buffer, &saved,
                                           &saved_length));
    assert(saved_length == 12U &&
           memcmp(saved, "first\nlast\n\n", 12U) == 0);
    free(saved);
    assert(reed_buffer_undo(&editor.buffer));
    expect_text(&editor.buffer, "first\nlast");
    assert(!reed_buffer_has_final_newline(&editor.buffer));
    assert(reed_buffer_redo(&editor.buffer));
    expect_text(&editor.buffer, "first\nlast\n");
    assert(reed_buffer_has_final_newline(&editor.buffer));
    reed_buffer_destroy(&editor.buffer);

    /* Existing final-newline state remains a file terminator, not a line. */
    editor_with_text(&editor, "last");
    assert(reed_buffer_set_final_newline(&editor.buffer, true));
    dispatch_normal(&editor, &(mg_terminal_key_event_t){
        .keycode = HID_KEY_O,
        .modifiers = MG_TERMINAL_MODIFIER_LEFT_SHIFT
    });
    expect_text(&editor.buffer, "\nlast");
    assert(reed_buffer_has_final_newline(&editor.buffer));
    assert(reed_buffer_copy_file_allocated(&editor.buffer, &saved,
                                           &saved_length));
    assert(saved_length == 6U && memcmp(saved, "\nlast\n", 6U) == 0);
    free(saved);
    reed_buffer_destroy(&editor.buffer);

    editor_with_text(&editor, "");
    assert(reed_buffer_set_final_newline(&editor.buffer, false));
    dispatch_normal(&editor, &(mg_terminal_key_event_t){
        .keycode = HID_KEY_O
    });
    expect_text(&editor.buffer, "\n");
    assert(reed_buffer_line_count(&editor.buffer) == 2U);
    assert(reed_buffer_cursor(&editor.buffer) == 1U);
    assert(editor.mode == REED_MODE_INSERT);
    assert(reed_buffer_has_final_newline(&editor.buffer));
    reed_buffer_destroy(&editor.buffer);

    editor_with_text(&editor, "");
    assert(reed_buffer_set_final_newline(&editor.buffer, false));
    dispatch_normal(&editor, &(mg_terminal_key_event_t){
        .keycode = HID_KEY_O,
        .modifiers = MG_TERMINAL_MODIFIER_LEFT_SHIFT
    });
    expect_text(&editor.buffer, "\n");
    assert(reed_buffer_cursor(&editor.buffer) == 0U);
    assert(editor.mode == REED_MODE_INSERT);
    assert(reed_buffer_has_final_newline(&editor.buffer));
    reed_buffer_destroy(&editor.buffer);
}

static void test_open_line_allocation_failure(void)
{
    reed_editor_t editor;
    usize undo_count;

    editor_with_text(&editor, "abc");
    assert(reed_buffer_cursor_set(&editor.buffer, 1U));
    force_zero_gap(&editor.buffer);
    undo_count = editor.buffer.undo.count;
    fail_malloc_after = 0;
    dispatch_normal(&editor, &(mg_terminal_key_event_t){
        .keycode = HID_KEY_O
    });
    assert(fail_malloc_after == -1);
    expect_text(&editor.buffer, "abc");
    assert(editor.mode == REED_MODE_NORMAL);
    assert(reed_buffer_cursor(&editor.buffer) == 1U);
    assert(editor.buffer.undo.count == undo_count);

    /* Gap growth succeeds, but failure to allocate the undo snapshot must
     * still leave the text and history unchanged. */
    force_zero_gap(&editor.buffer);
    fail_malloc_after = 1;
    dispatch_normal(&editor, &(mg_terminal_key_event_t){
        .keycode = HID_KEY_O
    });
    assert(fail_malloc_after == -1);
    expect_text(&editor.buffer, "abc");
    assert(editor.mode == REED_MODE_NORMAL);
    assert(editor.buffer.undo.count == undo_count);
    reed_buffer_destroy(&editor.buffer);
}

static void test_word_boundaries(void)
{
    reed_editor_t editor;
    const char *text = "word next";

    editor_with_text(&editor, text);
    assert(word_current_next_end(&editor.buffer, 2U) == 3U);
    assert(word_next_start(&editor.buffer, 2U) == 5U);
    assert(word_current_next_end(&editor.buffer, 3U) == 8U);
    assert(word_current_next_end(&editor.buffer, 4U) == 8U);
    assert(word_current_next_end(&editor.buffer, 8U) == 8U);
    assert(word_next_start(&editor.buffer, 4U) == 5U);
    assert(word_current_previous_start(&editor.buffer, 2U) == 0U);
    assert(word_current_previous_start(&editor.buffer, 5U) == 0U);
    assert(word_current_previous_start(&editor.buffer, 0U) == 0U);
    assert(word_previous_end(&editor.buffer, 2U) == 2U);
    reed_buffer_destroy(&editor.buffer);

    editor_with_text(&editor, "word word");
    assert(word_current_previous_start(&editor.buffer, 7U) == 5U);
    assert(word_current_previous_start(&editor.buffer, 5U) == 0U);
    reed_buffer_destroy(&editor.buffer);

    editor_with_text(&editor, "hello world");
    assert(word_previous_end(&editor.buffer, 8U) == 4U);
    reed_buffer_destroy(&editor.buffer);

    editor_with_text(&editor, "one two three");
    assert(word_previous_end(&editor.buffer, 9U) == 6U);
    assert(word_previous_end(&editor.buffer, 6U) == 2U);
    assert(word_previous_end(&editor.buffer, 2U) == 2U);
    assert(word_previous_end(&editor.buffer, 7U) == 2U);
    assert(word_current_previous_start(&editor.buffer, 9U) == 8U);
    assert(word_current_previous_start(&editor.buffer, 8U) == 4U);
    assert(word_current_previous_start(&editor.buffer, 4U) == 0U);
    assert(word_current_previous_start(&editor.buffer, 0U) == 0U);
    assert(word_next_start(&editor.buffer, 1U) == 4U);
    assert(word_next_start(&editor.buffer, 4U) == 8U);
    assert(word_next_start(&editor.buffer, 8U) == 8U);
    assert(word_current_next_end(&editor.buffer, 1U) == 2U);
    assert(word_current_next_end(&editor.buffer, 2U) == 6U);
    assert(word_current_next_end(&editor.buffer, 6U) == 12U);
    assert(word_current_next_end(&editor.buffer, 12U) == 12U);
    reed_buffer_destroy(&editor.buffer);

    editor_with_text(&editor, "one,two 3_three\n\xc3\xa9!");
    assert(word_current_next_end(&editor.buffer, 1U) == 2U);
    assert(word_current_next_end(&editor.buffer, 2U) == 6U);
    assert(word_current_next_end(&editor.buffer, 3U) == 6U);
    assert(word_next_start(&editor.buffer, 1U) == 4U);
    assert(word_next_start(&editor.buffer, 4U) == 8U);
    assert(word_previous_end(&editor.buffer, 12U) == 6U);
    assert(word_current_previous_start(&editor.buffer, 16U) == 8U);
    assert(word_current_next_end(&editor.buffer, 16U) == 16U);
    assert(reed_buffer_previous_boundary(&editor.buffer, 18U) == 16U);
    reed_buffer_destroy(&editor.buffer);
}

static void test_word_motion_dispatch_and_selection(void)
{
    reed_editor_t editor;
    usize start;
    usize end;

    editor_with_text(&editor, "one two three");
    assert(reed_buffer_cursor_set(&editor.buffer, 9U));
    dispatch_normal(&editor, &(mg_terminal_key_event_t){
        .keycode = HID_KEY_B, .modifiers = MG_TERMINAL_MODIFIER_LEFT_SHIFT
    });
    assert(reed_buffer_cursor(&editor.buffer) == 8U);
    dispatch_normal(&editor, &(mg_terminal_key_event_t){
        .keycode = HID_KEY_B, .modifiers = MG_TERMINAL_MODIFIER_LEFT_SHIFT
    });
    assert(reed_buffer_cursor(&editor.buffer) == 4U);
    dispatch_normal(&editor, &(mg_terminal_key_event_t){
        .keycode = HID_KEY_B, .modifiers = MG_TERMINAL_MODIFIER_LEFT_SHIFT
    });
    assert(reed_buffer_cursor(&editor.buffer) == 0U);
    dispatch_normal(&editor, &(mg_terminal_key_event_t){
        .keycode = HID_KEY_B, .modifiers = MG_TERMINAL_MODIFIER_LEFT_SHIFT
    });
    assert(reed_buffer_cursor(&editor.buffer) == 0U);

    assert(reed_buffer_cursor_set(&editor.buffer, 8U));
    dispatch_normal(&editor, &(mg_terminal_key_event_t){
        .keycode = HID_KEY_B, .modifiers = MG_TERMINAL_MODIFIER_LEFT_SHIFT
    });
    assert(reed_buffer_cursor(&editor.buffer) == 4U);
    assert(reed_buffer_cursor_set(&editor.buffer, 0U));
    dispatch_normal(&editor, &(mg_terminal_key_event_t){
        .keycode = HID_KEY_N, .modifiers = MG_TERMINAL_MODIFIER_LEFT_SHIFT
    });
    assert(reed_buffer_cursor(&editor.buffer) == 4U);
    dispatch_normal(&editor, &(mg_terminal_key_event_t){
        .keycode = HID_KEY_N, .modifiers = MG_TERMINAL_MODIFIER_LEFT_SHIFT
    });
    assert(reed_buffer_cursor(&editor.buffer) == 8U);
    dispatch_normal(&editor, &(mg_terminal_key_event_t){
        .keycode = HID_KEY_N, .modifiers = MG_TERMINAL_MODIFIER_LEFT_SHIFT
    });
    assert(reed_buffer_cursor(&editor.buffer) == 8U);
    reed_buffer_destroy(&editor.buffer);

    editor_with_text(&editor, "one two");
    assert(reed_buffer_cursor_set(&editor.buffer, 0U));
    dispatch_normal(&editor, &(mg_terminal_key_event_t){.keycode = HID_KEY_S});
    dispatch_selection(&editor, &(mg_terminal_key_event_t){
        .keycode = HID_KEY_N
    });
    assert(reed_buffer_cursor(&editor.buffer) == 2U);
    assert(selection_bounds(&editor, &start, &end));
    assert(start == 0U && end == 3U); /* Include n's final-character target. */
    dispatch_selection(&editor, &(mg_terminal_key_event_t){
        .keycode = HID_KEY_N
    });
    assert(reed_buffer_cursor(&editor.buffer) == 6U);
    assert(selection_bounds(&editor, &start, &end));
    assert(start == 0U && end == 7U);
    dispatch_selection(&editor, &(mg_terminal_key_event_t){.keycode = HID_KEY_D});
    expect_text(&editor.buffer, "");
    reed_buffer_destroy(&editor.buffer);

    editor_with_text(&editor, "one two\nnext");
    assert(reed_buffer_cursor_set(&editor.buffer, 0U));
    dispatch_normal(&editor, &(mg_terminal_key_event_t){.keycode = HID_KEY_S});
    dispatch_selection(&editor, &(mg_terminal_key_event_t){.keycode = HID_KEY_N});
    assert(editor.selection_endpoint_inclusive);
    dispatch_selection(&editor, &(mg_terminal_key_event_t){
        .keycode = HID_KEY_E, .modifiers = MG_TERMINAL_MODIFIER_LEFT_SHIFT
    });
    assert(reed_buffer_cursor(&editor.buffer) == 7U);
    assert(selection_bounds(&editor, &start, &end));
    assert(start == 0U && end == 7U);
    reed_buffer_destroy(&editor.buffer);

    editor_with_text(&editor, "one two three");
    assert(reed_buffer_cursor_set(&editor.buffer, 9U));
    dispatch_normal(&editor, &(mg_terminal_key_event_t){.keycode = HID_KEY_S});
    dispatch_selection(&editor, &(mg_terminal_key_event_t){
        .keycode = HID_KEY_B
    });
    assert(reed_buffer_cursor(&editor.buffer) == 6U);
    assert(selection_bounds(&editor, &start, &end));
    assert(start == 6U && end == 9U);
    reed_buffer_destroy(&editor.buffer);
}

static void test_navigation_dispatch(void)
{
    reed_editor_t editor;

    editor_with_text(&editor, "ab\ncdef\nxy");
    assert(reed_buffer_cursor_set(&editor.buffer, 1U));
    dispatch_normal(&editor, &(mg_terminal_key_event_t){.keycode = HID_KEY_H});
    assert(reed_buffer_cursor(&editor.buffer) == 0U);
    dispatch_normal(&editor, &(mg_terminal_key_event_t){.keycode = HID_KEY_L});
    assert(reed_buffer_cursor(&editor.buffer) == 1U);
    dispatch_normal(&editor, &(mg_terminal_key_event_t){.keycode = HID_KEY_J});
    assert(reed_buffer_cursor(&editor.buffer) == 4U);
    dispatch_normal(&editor, &(mg_terminal_key_event_t){.keycode = HID_KEY_K});
    assert(reed_buffer_cursor(&editor.buffer) == 1U);

    dispatch_normal(&editor, &(mg_terminal_key_event_t){.keycode = HID_KEY_A});
    assert(reed_buffer_cursor(&editor.buffer) == 0U);
    dispatch_normal(&editor, &(mg_terminal_key_event_t){.keycode = HID_KEY_E});
    assert(reed_buffer_cursor(&editor.buffer) == 2U);
    dispatch_normal(&editor, &(mg_terminal_key_event_t){.keycode = HID_KEY_G});
    assert(reed_buffer_cursor(&editor.buffer) == 0U);
    dispatch_normal(&editor, &(mg_terminal_key_event_t){
        .keycode = HID_KEY_G,
        .modifiers = MG_TERMINAL_MODIFIER_LEFT_SHIFT
    });
    assert(reed_buffer_cursor(&editor.buffer) == 10U);

    editor.screen_rows = 4U; /* Two text rows per viewport movement. */
    assert(reed_buffer_cursor_set(&editor.buffer, 1U));
    editor.desired_column = 1U;
    dispatch_normal(&editor, &(mg_terminal_key_event_t){
        .keycode = HID_KEY_PAGE_DOWN
    });
    assert(reed_buffer_cursor(&editor.buffer) == 9U);
    dispatch_normal(&editor, &(mg_terminal_key_event_t){
        .keycode = HID_KEY_PAGE_UP
    });
    assert(reed_buffer_cursor(&editor.buffer) == 1U);
    reed_buffer_destroy(&editor.buffer);
}

static void test_paragraph_navigation(void)
{
    reed_editor_t editor;
    mg_terminal_key_event_t event;

    editor_with_text(&editor, "one\ncontinued\n\n \nnext\nline\n\nlast");
    assert(reed_buffer_cursor_set(&editor.buffer, 9U));
    event = key(HID_KEY_LEFT_BRACKET, 0);
    dispatch_normal(&editor, &event);
    assert(reed_buffer_cursor(&editor.buffer) == 0U);

    event = key(HID_KEY_RIGHT_BRACKET, 0);
    dispatch_normal(&editor, &event);
    assert(reed_buffer_cursor(&editor.buffer) == 17U);
    assert(reed_buffer_cursor_set(&editor.buffer, 18U));
    dispatch_normal(&editor, &(mg_terminal_key_event_t){
        .keycode = HID_KEY_LEFT_BRACKET
    });
    assert(reed_buffer_cursor(&editor.buffer) == 17U);

    assert(reed_buffer_cursor_set(&editor.buffer, 14U)); /* blank line */
    dispatch_normal(&editor, &(mg_terminal_key_event_t){
        .keycode = HID_KEY_RIGHT_BRACKET
    });
    assert(reed_buffer_cursor(&editor.buffer) == 17U);
    assert(reed_buffer_cursor_set(&editor.buffer, 0U));
    dispatch_normal(&editor, &(mg_terminal_key_event_t){
        .keycode = HID_KEY_LEFT_BRACKET
    });
    assert(reed_buffer_cursor(&editor.buffer) == 0U);
    reed_buffer_destroy(&editor.buffer);
}

static void test_selection_and_undo(void)
{
    reed_editor_t editor;
    mg_terminal_key_event_t event;
    usize start;
    usize end;

    editor_with_text(&editor, "alpha\nbeta\ngamma");
    assert(reed_buffer_cursor_set(&editor.buffer, 1U));
    event = key(HID_KEY_S, 0);
    dispatch_normal(&editor, &event);
    assert(editor.mode == REED_MODE_SELECTION);
    assert(editor.selection == REED_SELECTION_CHARACTER);
    assert(editor.selection_anchor == 1U);
    event = key(HID_KEY_RIGHT, 0);
    dispatch_selection(&editor, &event);
    assert(selection_bounds(&editor, &start, &end));
    assert(start == 1U && end == 2U);
    event = key(HID_KEY_I, 0);
    dispatch_selection(&editor, &event);
    assert(editor.mode == REED_MODE_SELECTION);
    event = key(HID_KEY_RIGHT, MG_TERMINAL_MODIFIER_LEFT_SHIFT);
    dispatch_selection(&editor, &event);
    assert(reed_buffer_cursor(&editor.buffer) == 2U);

    event = key(HID_KEY_S, MG_TERMINAL_MODIFIER_LEFT_SHIFT);
    dispatch_selection(&editor, &event);
    assert(editor.selection == REED_SELECTION_LINE);
    assert(editor.selection_anchor == 1U);
    assert(reed_buffer_cursor(&editor.buffer) == 2U);
    event = key(HID_KEY_J, 0);
    dispatch_selection(&editor, &event);
    assert(selection_bounds(&editor, &start, &end));
    assert(start == 0U && end == 11U);
    event = key(HID_KEY_S, 0);
    dispatch_selection(&editor, &event);
    assert(editor.selection == REED_SELECTION_CHARACTER);
    assert(editor.selection_anchor == 1U);
    event = key(HID_KEY_ESCAPE, 0);
    dispatch_selection(&editor, &event);
    assert(editor.mode == REED_MODE_NORMAL);
    assert(editor.selection == REED_SELECTION_NONE);
    assert(reed_buffer_cursor(&editor.buffer) == 8U);

    assert(reed_buffer_cursor_set(&editor.buffer, 1U));
    dispatch_normal(&editor, &(mg_terminal_key_event_t){.keycode = HID_KEY_S});
    dispatch_selection(&editor, &(mg_terminal_key_event_t){.keycode = HID_KEY_RIGHT});
    dispatch_selection(&editor, &(mg_terminal_key_event_t){.keycode = HID_KEY_RIGHT});
    dispatch_selection(&editor, &(mg_terminal_key_event_t){.keycode = HID_KEY_D});
    expect_text(&editor.buffer, "aha\nbeta\ngamma");
    assert(editor.mode == REED_MODE_NORMAL);
    assert(reed_buffer_cursor(&editor.buffer) == 1U);
    assert(reed_buffer_undo(&editor.buffer));
    expect_text(&editor.buffer, "alpha\nbeta\ngamma");
    assert(reed_buffer_redo(&editor.buffer));
    expect_text(&editor.buffer, "aha\nbeta\ngamma");

    /* Select all is a character selection and can be deleted as one edit. */
    editor.mode = REED_MODE_NORMAL;
    dispatch_normal(&editor, &(mg_terminal_key_event_t){
        .keycode = HID_KEY_S,
        .modifiers = MG_TERMINAL_MODIFIER_RIGHT_ALT
    });
    assert(editor.selection == REED_SELECTION_CHARACTER);
    assert(selection_bounds(&editor, &start, &end));
    assert(start == 0U && end == reed_buffer_length(&editor.buffer));
    dispatch_selection(&editor, &(mg_terminal_key_event_t){.keycode = HID_KEY_D});
    expect_text(&editor.buffer, "");
    assert(reed_buffer_undo(&editor.buffer));
    expect_text(&editor.buffer, "aha\nbeta\ngamma");

    /* A line selection deletes its complete newline boundary in one edit. */
    editor.mode = REED_MODE_NORMAL;
    assert(reed_buffer_cursor_set(&editor.buffer, 7U));
    dispatch_normal(&editor, &(mg_terminal_key_event_t){
        .keycode = HID_KEY_S,
        .modifiers = MG_TERMINAL_MODIFIER_LEFT_SHIFT
    });
    dispatch_selection(&editor, &(mg_terminal_key_event_t){
        .keycode = HID_KEY_J
    });
    dispatch_selection(&editor, &(mg_terminal_key_event_t){
        .keycode = HID_KEY_D
    });
    expect_text(&editor.buffer, "aha");
    assert(editor.mode == REED_MODE_NORMAL);
    assert(reed_buffer_undo(&editor.buffer));
    expect_text(&editor.buffer, "aha\nbeta\ngamma");

    reed_buffer_destroy(&editor.buffer);
}

static void test_normal_deletion_and_insert_edges(void)
{
    reed_editor_t editor;

    editor_with_text(&editor, "abc\ndef");
    assert(reed_buffer_cursor_set(&editor.buffer, 1U));
    dispatch_normal(&editor, &(mg_terminal_key_event_t){.keycode = HID_KEY_D});
    expect_text(&editor.buffer, "ac\ndef");
    assert(reed_buffer_undo(&editor.buffer));
    expect_text(&editor.buffer, "abc\ndef");

    assert(reed_buffer_cursor_set(&editor.buffer, 1U));
    dispatch_normal(&editor, &(mg_terminal_key_event_t){
        .keycode = HID_KEY_BACKSPACE
    });
    expect_text(&editor.buffer, "bc\ndef");
    assert(reed_buffer_undo(&editor.buffer));
    expect_text(&editor.buffer, "abc\ndef");

    assert(reed_buffer_cursor_set(&editor.buffer, 0U));
    dispatch_normal(&editor, &(mg_terminal_key_event_t){.keycode = HID_KEY_DELETE});
    expect_text(&editor.buffer, "bc\ndef");
    assert(reed_buffer_undo(&editor.buffer));

    assert(reed_buffer_cursor_set(&editor.buffer, 5U));
    dispatch_normal(&editor, &(mg_terminal_key_event_t){
        .keycode = HID_KEY_A,
        .modifiers = MG_TERMINAL_MODIFIER_LEFT_SHIFT
    });
    assert(editor.mode == REED_MODE_INSERT);
    assert(reed_buffer_cursor(&editor.buffer) == 4U);
    finish_insert(&editor);
    dispatch_normal(&editor, &(mg_terminal_key_event_t){
        .keycode = HID_KEY_E,
        .modifiers = MG_TERMINAL_MODIFIER_LEFT_SHIFT
    });
    assert(editor.mode == REED_MODE_INSERT);
    assert(reed_buffer_cursor(&editor.buffer) == 7U);
    reed_buffer_destroy(&editor.buffer);
}

static void test_selection_rendering(void)
{
    reed_editor_t editor;
    reed_frame_cell_t frame[4] = {0};
    usize start;
    usize end;

    editor_with_text(&editor, "abc");
    editor.selection = REED_SELECTION_CHARACTER;
    editor.selection_anchor = 0U;
    editor.mode = REED_MODE_SELECTION;
    assert(reed_buffer_cursor_set(&editor.buffer, 1U));
    assert(reed_buffer_line_bounds(&editor.buffer, 0U, &start, &end));
    assert(render_span_visual_row_to_frame(&editor, 0U, start, end, 0U, 0U, 4U, frame));
    assert(frame[0].background == MG_TERMINAL_COLOR_BLUE);
    assert(frame[1].background == MG_TERMINAL_COLOR_BLACK);
    reed_buffer_destroy(&editor.buffer);

    editor_with_text(&editor, "abc\ndef");
    editor.selection = REED_SELECTION_LINE;
    editor.selection_anchor = 0U;
    editor.mode = REED_MODE_SELECTION;
    assert(reed_buffer_cursor_set(&editor.buffer, 5U));
    memset(frame, 0, sizeof(frame));
    assert(reed_buffer_line_bounds(&editor.buffer, 0U, &start, &end));
    assert(render_span_visual_row_to_frame(&editor, 0U, start, end, 0U, 0U, 4U, frame));
    assert(frame[0].background == MG_TERMINAL_COLOR_BLUE);
    assert(frame[3].background == MG_TERMINAL_COLOR_BLUE);
    reed_buffer_destroy(&editor.buffer);
}

static void test_wrapped_visual_layout(void)
{
    reed_editor_t editor;
    reed_frame_cell_t frame[7U * 4U];

    editor_with_text(&editor, "abcdef\nxy\n1234\n123456\n");
    editor.screen_columns = 4U;
    editor.screen_rows = 8U;
    editor.frame = frame;
    assert(editor.config.wrap);
    assert(line_visual_rows_for_test(&editor, 0U) == 2U);
    assert(line_visual_rows_for_test(&editor, 1U) == 1U);
    assert(line_visual_rows_for_test(&editor, 2U) == 1U);
    assert(line_visual_rows_for_test(&editor, 3U) == 2U);
    assert(line_visual_rows_for_test(&editor, 4U) == 1U);
    {
        usize line;
        usize subrow;
        usize start;
        usize end;
        usize rows;

        assert(visual_row_location(&editor, 1U, &line, &subrow, &start,
                                   &end, &rows));
        assert(line == 0U && subrow == 1U && start == 0U && end == 6U &&
               rows == 2U);
        assert(visual_row_location(&editor, 6U, &line, &subrow, &start,
                                   &end, &rows));
        assert(line == 4U && subrow == 0U && start == 22U && end == 22U &&
               rows == 1U);
    }

    assert(render_document_to_frame(&editor, 7U, 4U));
    assert(frame[0].codepoint == 'a' && frame[3].codepoint == 'd');
    assert(frame[4].codepoint == 'e' && frame[5].codepoint == 'f');
    assert(frame[8].codepoint == 'x' && frame[9].codepoint == 'y');
    assert(frame[12].codepoint == '1' && frame[15].codepoint == '4');
    assert(frame[20].codepoint == '5' && frame[21].codepoint == '6');
    editor.top_visual_row = 1U;
    assert(render_document_to_frame(&editor, 5U, 4U));
    assert(frame[0].codepoint == 'e' && frame[1].codepoint == 'f');
    assert(frame[4].codepoint == 'x' && frame[8].codepoint == '1');
    editor.top_visual_row = 0U;

    set_cursor(&editor, 14U); /* Exact-width EOL stays on the final cell. */
    {
        usize screen_column;
        assert(cursor_visual_row(&editor, &screen_column) == 3U);
        assert(screen_column == 3U);
    }
    set_cursor(&editor, 0U);
    editor.desired_column = 1U;
    move_vertical(&editor, true);
    assert(reed_buffer_cursor(&editor.buffer) == 5U); /* wrapped row, byte f */
    move_vertical(&editor, true);
    assert(reed_buffer_cursor(&editor.buffer) == 8U); /* next logical line */
    move_vertical(&editor, false);
    assert(reed_buffer_cursor(&editor.buffer) == 5U);
    set_cursor(&editor, 5U);
    move_line_start(&editor);
    assert(reed_buffer_cursor(&editor.buffer) == 0U);
    move_line_end(&editor);
    assert(reed_buffer_cursor(&editor.buffer) == 6U);
    expect_text(&editor.buffer, "abcdef\nxy\n1234\n123456\n");

    set_cursor(&editor, 0U);
    editor.screen_rows = 3U; /* One visual row per page step. */
    action_page(&editor, true);
    assert(reed_buffer_cursor(&editor.buffer) == 4U);
    action_page(&editor, true);
    assert(reed_buffer_cursor(&editor.buffer) == 7U);
    action_page(&editor, false);
    assert(reed_buffer_cursor(&editor.buffer) == 4U);

    set_cursor(&editor, 8U);
    adjust_view(&editor, NULL);
    assert(editor.top_visual_row == 1U);
    editor.top_visual_row = 0U;

    editor.selection = REED_SELECTION_CHARACTER;
    editor.selection_anchor = 3U;
    editor.selection_endpoint_inclusive = false;
    editor.mode = REED_MODE_SELECTION;
    assert(reed_buffer_cursor_set(&editor.buffer, 6U));
    assert(render_document_to_frame(&editor, 2U, 4U));
    assert(frame[3].background == MG_TERMINAL_COLOR_BLUE);
    assert(frame[4].background == MG_TERMINAL_COLOR_BLUE);

    editor.selection = REED_SELECTION_NONE;
    editor.mode = REED_MODE_SEARCH;
    editor.search_active = true;
    memcpy(editor.search_text, "ef", 3U);
    editor.search_length = 2U;
    editor.search_match = 4U;
    assert(render_document_to_frame(&editor, 2U, 4U));
    assert(frame[4].background == MG_TERMINAL_COLOR_BRIGHT_YELLOW);
    assert(frame[5].background == MG_TERMINAL_COLOR_BRIGHT_YELLOW);
    reed_buffer_destroy(&editor.buffer);
}

static void test_shared_horizontal_view_and_tabs(void)
{
    reed_editor_t editor;
    reed_frame_cell_t frame[3U * 4U];

    editor_with_text(&editor, "abcdef\nxy\n123456");
    editor.config.wrap = false;
    editor.screen_columns = 4U;
    editor.screen_rows = 4U;
    editor.horizontal_column = 2U;
    editor.frame = frame;
    assert(render_document_to_frame(&editor, 3U, 4U));
    assert(frame[0].codepoint == 'c' && frame[3].codepoint == 'f');
    assert(frame[4].codepoint == ' ' && frame[5].codepoint == ' ');
    assert(frame[8].codepoint == '3' && frame[11].codepoint == '6');
    set_cursor(&editor, 5U);
    adjust_view(&editor, NULL);
    assert(editor.horizontal_column == 2U);
    reed_buffer_destroy(&editor.buffer);

    editor_with_text(&editor, "a\tb");
    editor.frame = frame;
    editor.screen_columns = 4U;
    editor.config.tab_width = 4U;
    assert(render_document_to_frame(&editor, 3U, 4U));
    assert(frame[0].codepoint == 'a' && frame[1].codepoint == ' ' &&
           frame[2].codepoint == ' ' && frame[3].codepoint == ' ');
    assert(frame[4].codepoint == 'b');

    editor.config.tab_width = 2U;
    assert(render_document_to_frame(&editor, 3U, 4U));
    assert(frame[0].codepoint == 'a' && frame[1].codepoint == ' ' &&
           frame[2].codepoint == 'b');
    reed_buffer_destroy(&editor.buffer);
}

static void test_narrow_and_utf8_wrapping(void)
{
    reed_editor_t editor;
    reed_frame_cell_t frame[4U];

    editor_with_text(&editor, "\xc3\xa9" "ab");
    editor.screen_columns = 2U;
    editor.frame = frame;
    assert(line_visual_rows_for_test(&editor, 0U) == 2U);
    assert(position_for_visual_cell(&editor, 1U, 0U, &editor.buffer.cursor));
    assert(reed_buffer_cursor(&editor.buffer) == 3U);

    editor.screen_columns = 1U;
    assert(line_visual_rows_for_test(&editor, 0U) == 3U);
    assert(render_document_to_frame(&editor, 4U, 1U));
    assert(frame[0].codepoint == 0xE9U);
    assert(frame[1].codepoint == 'a');
    assert(frame[2].codepoint == 'b');
    reed_buffer_destroy(&editor.buffer);
}

static void test_incremental_search(void)
{
    reed_editor_t editor;
    bool current = true;
    mg_terminal_key_event_t event;

    editor_with_text(&editor, "cat cat");
    assert(reed_buffer_cursor_set(&editor.buffer, 2U));
    event = key(HID_KEY_SLASH, MG_TERMINAL_MODIFIER_LEFT_SHIFT);
    dispatch_normal(&editor, &event);
    assert(editor.mode == REED_MODE_SEARCH);
    assert(editor.prompt == REED_PROMPT_SEARCH);
    memcpy(editor.input, "cat", 4U);
    editor.input_length = 3U;
    editor.input_cursor = 3U;
    assert(query_matches_at(&editor, 0U));
    assert(query_matches_at(&editor, 4U));
    assert(position_in_search_match(&editor, 1U, &current) && !current);
    accept_search(&editor);
    assert(editor.mode == REED_MODE_SEARCH);
    assert(editor.prompt == REED_PROMPT_NONE);
    assert(editor.search_match == 4U); /* Equal-distance tie chooses forward. */
    assert(reed_buffer_cursor(&editor.buffer) == 7U);

    dispatch_search(&editor, &(mg_terminal_key_event_t){.keycode = HID_KEY_N});
    assert(reed_buffer_cursor(&editor.buffer) == 7U);
    assert(strcmp(editor.status, "No further match.") == 0);
    dispatch_search(&editor, &(mg_terminal_key_event_t){.keycode = HID_KEY_B});
    assert(editor.search_match == 0U);
    assert(reed_buffer_cursor(&editor.buffer) == 3U);
    dispatch_search(&editor, &(mg_terminal_key_event_t){
        .keycode = HID_KEY_N,
        .modifiers = MG_TERMINAL_MODIFIER_LEFT_SHIFT
    });
    assert(editor.search_match == 0U);
    assert(reed_buffer_cursor(&editor.buffer) == 4U);
    dispatch_search(&editor, &(mg_terminal_key_event_t){
        .keycode = HID_KEY_B,
        .modifiers = MG_TERMINAL_MODIFIER_LEFT_SHIFT
    });
    assert(editor.search_match == 0U);
    assert(reed_buffer_cursor_set(&editor.buffer, 2U));
    dispatch_search(&editor, &(mg_terminal_key_event_t){
        .keycode = HID_KEY_SLASH,
        .modifiers = MG_TERMINAL_MODIFIER_LEFT_SHIFT
    });
    assert(editor.mode == REED_MODE_NORMAL);
    assert(reed_buffer_cursor(&editor.buffer) == 2U);
    assert(!position_in_search_match(&editor, 0U, NULL));

    assert(reed_buffer_cursor_set(&editor.buffer, 1U));
    start_search(&editor);
    memcpy(editor.input, "absent", 7U);
    editor.input_length = 6U;
    editor.input_cursor = 6U;
    accept_search(&editor);
    assert(editor.mode == REED_MODE_NORMAL);
    assert(reed_buffer_cursor(&editor.buffer) == 1U);
    assert(!editor.search_active);
    reed_buffer_destroy(&editor.buffer);
}

static void test_search_prompt_input_and_modifiers(void)
{
    reed_editor_t editor;

    editor_with_text(&editor, "cat cat");
    assert(reed_buffer_cursor_set(&editor.buffer, 2U));
    start_search(&editor);
    assert(input_insert_bytes(&editor, "c", 1U));
    assert(input_insert_bytes(&editor, "a", 1U));
    assert(input_insert_bytes(&editor, "t", 1U));
    assert(strcmp(editor.input, "cat") == 0);
    assert(query_matches_at(&editor, 0U) && query_matches_at(&editor, 4U));
    input_delete_left(&editor);
    assert(strcmp(editor.input, "ca") == 0);
    assert(query_matches_at(&editor, 0U) && query_matches_at(&editor, 4U));
    editor.input_cursor = input_previous_boundary(&editor,
                                                  editor.input_cursor);
    input_delete_right(&editor);
    assert(strcmp(editor.input, "c") == 0);
    cancel_prompt(&editor);
    assert(editor.mode == REED_MODE_NORMAL);
    assert(reed_buffer_cursor(&editor.buffer) == 2U);

    editor.search_active = true;
    memcpy(editor.search_text, "cat", 4U);
    editor.search_length = 3U;
    editor.search_match = 0U;
    assert(reed_buffer_cursor_set(&editor.buffer, 0U));
    dispatch_search(&editor, &(mg_terminal_key_event_t){
        .keycode = HID_KEY_N,
        .modifiers = MG_TERMINAL_MODIFIER_LEFT_GUI
    });
    assert(reed_buffer_cursor(&editor.buffer) == 0U);
    dispatch_search(&editor, &(mg_terminal_key_event_t){
        .keycode = HID_KEY_N
    });
    assert(reed_buffer_cursor(&editor.buffer) == 3U);
    reed_buffer_destroy(&editor.buffer);
}

static void test_command_interface(void)
{
    const char *argument;
    reed_editor_t editor;

    assert(parse_command_line("s", &argument) == REED_COMMAND_SAVE);
    assert(!*argument);
    assert(parse_command_line("sq", &argument) == REED_COMMAND_SAVE_QUIT);
    assert(parse_command_line("q", &argument) == REED_COMMAND_QUIT);
    assert(parse_command_line("saveas /tmp/x", &argument) ==
           REED_COMMAND_SAVE_AS && strcmp(argument, "/tmp/x") == 0);
    assert(parse_command_line("  open file", &argument) == REED_COMMAND_OPEN &&
           strcmp(argument, "file") == 0);
    assert(parse_command_line("find text", &argument) == REED_COMMAND_FIND &&
           strcmp(argument, "text") == 0);
    assert(parse_command_line("s extra", &argument) == REED_COMMAND_SAVE &&
           strcmp(argument, "extra") == 0);
    assert(parse_command_line("s/foo", &argument) == REED_COMMAND_UNKNOWN);
    assert(parse_command_line("", &argument) == REED_COMMAND_UNKNOWN);

    editor_with_text(&editor, "");
    memcpy(editor.input, "sav", 4U);
    editor.input_length = 3U;
    editor.input_cursor = 3U;
    complete_command_name(&editor);
    assert(strcmp(editor.input, "saveas") == 0);
    editor.input_length = 1U;
    editor.input_cursor = 1U;
    editor.input[1] = '\0';
    complete_command_name(&editor);
    assert(strcmp(editor.input, "s") == 0); /* Ambiguous prefix is unchanged. */
    reed_buffer_destroy(&editor.buffer);
}

static void test_system_clipboard(void)
{
    reed_editor_t source, target;
    clipboard_fixture_reset();
    editor_with_text(&source, "hello 🌱\nnext");
    select_all(&source);
    dispatch_selection(&source, &(mg_terminal_key_event_t){.keycode=HID_KEY_C});
    assert(source.mode==REED_MODE_NORMAL && !source.buffer.undo.count);
    reed_buffer_destroy(&source.buffer); /* ownership survives source exit */
    clipboard_fixture_caller.pid=11;
    editor_with_text(&target,"old");
    select_all(&target);
    dispatch_selection(&target,&(mg_terminal_key_event_t){.keycode=HID_KEY_V});
    expect_text(&target.buffer,"hello 🌱\nnext");
    assert(target.mode==REED_MODE_NORMAL && target.buffer.undo.count==1);
    assert(reed_buffer_undo(&target.buffer));expect_text(&target.buffer,"old");
    assert(reed_buffer_redo(&target.buffer));expect_text(&target.buffer,"hello 🌱\nnext");
    select_all(&target);
    clipboard_fixture_fail_operation=MG_CLIPBOARD_COMMIT;
    usize undo=target.buffer.undo.count, redo=target.buffer.redo.count;
    usize cursor=target.buffer.cursor;
    dispatch_selection(&target,&(mg_terminal_key_event_t){.keycode=HID_KEY_X});
    expect_text(&target.buffer,"hello 🌱\nnext");
    assert(target.mode==REED_MODE_SELECTION && target.buffer.cursor==cursor &&
           target.buffer.undo.count==undo && target.buffer.redo.count==redo);
    fail_malloc_after=0; /* cut snapshot allocation */
    assert(!clipboard_copy_range(&target,0,reed_buffer_length(&target.buffer),true));
    assert(target.buffer.undo.count==undo && target.mode==REED_MODE_SELECTION);
    fail_malloc_after=0; /* paste download allocation */
    assert(!clipboard_paste(&target));
    expect_text(&target.buffer,"hello 🌱\nnext");
    fail_malloc_after=1; /* downloaded text succeeds, undo snapshot fails */
    assert(!clipboard_paste(&target));
    assert(target.buffer.undo.count==undo && target.buffer.redo.count==redo);
    assert(clipboard_copy_range(&target,0,reed_buffer_length(&target.buffer),true));
    expect_text(&target.buffer,"");
    assert(reed_buffer_undo(&target.buffer));expect_text(&target.buffer,"hello 🌱\nnext");
    assert(reed_buffer_redo(&target.buffer));expect_text(&target.buffer,"");
    assert(clipboard_paste(&target));expect_text(&target.buffer,"hello 🌱\nnext");
    /* Ordinary deletion and undo leave the shared clipboard intact. */
    set_cursor(&target,0);assert(delete_right(&target));
    assert(reed_buffer_undo(&target.buffer));
    char *text;usize length;
    assert(clipboard_get_text(100,&text,&length)==MG_OK);
    assert(length==strlen("hello 🌱\nnext") && !memcmp(text,"hello 🌱\nnext",length));free(text);
    reed_buffer_destroy(&target.buffer);

    editor_with_text(&target,"word next\nlast");
    set_cursor(&target,1);
    dispatch_normal(&target,&(mg_terminal_key_event_t){.keycode=HID_KEY_C});
    dispatch_normal(&target,&(mg_terminal_key_event_t){.keycode=HID_KEY_N});
    assert(target.buffer.cursor==1); /* inclusive end becomes half-open range */
    assert(clipboard_get_text(100,&text,&length)==MG_OK);
    assert(length==3 && !memcmp(text,"ord",3));free(text);
    dispatch_normal(&target,&(mg_terminal_key_event_t){.keycode=HID_KEY_X});
    dispatch_normal(&target,&(mg_terminal_key_event_t){.keycode=HID_KEY_X});
    expect_text(&target.buffer,"last");
    assert(reed_buffer_undo(&target.buffer));expect_text(&target.buffer,"word next\nlast");
    dispatch_normal(&target,&(mg_terminal_key_event_t){.keycode=HID_KEY_C});
    dispatch_normal(&target,&(mg_terminal_key_event_t){.keycode=HID_KEY_ESCAPE});
    assert(!target.clipboard_operator);
    assert(clipboard_clear()==MG_OK);
    select_all(&target);
    assert(!clipboard_paste(&target));expect_text(&target.buffer,"word next\nlast");
    assert(target.mode==REED_MODE_SELECTION);
    assert(clipboard_set_text("a\0b",3)==MG_OK);
    assert(!clipboard_paste(&target));expect_text(&target.buffer,"word next\nlast");
    assert(target.mode==REED_MODE_SELECTION);
    assert(clipboard_set_text("",0)==MG_OK);
    assert(clipboard_paste(&target));expect_text(&target.buffer,"");
    usize before_empty=target.buffer.undo.count;
    assert(clipboard_paste(&target) && target.buffer.undo.count==before_empty);
    assert(reed_buffer_undo(&target.buffer));expect_text(&target.buffer,"word next\nlast");
    reed_buffer_destroy(&target.buffer);
    clipboard_fixture_reset();
}

#ifndef REED_LARGE_DOCUMENT_TEST
int main(void)
{
    test_system_clipboard();
    test_complete_keymap();
    test_open_lines();
    test_open_line_allocation_failure();
    test_word_boundaries();
    test_word_motion_dispatch_and_selection();
    test_navigation_dispatch();
    test_paragraph_navigation();
    test_selection_and_undo();
    test_normal_deletion_and_insert_edges();
    test_selection_rendering();
    test_wrapped_visual_layout();
    test_shared_horizontal_view_and_tabs();
    test_narrow_and_utf8_wrapping();
    test_incremental_search();
    test_search_prompt_input_and_modifiers();
    test_command_interface();
    puts("Reed interaction: keymap, navigation, selection, search, and commands passed");
    return 0;
}
#endif
