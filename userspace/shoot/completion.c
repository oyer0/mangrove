/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "completion.h"

#include <mangrove.h>
#include <mg/filesystem.h>
#include <mg/object.h>
#include <mg/terminal.h>
#include <mg/utf8.h>
#include <stdlib.h>
#include <string.h>
#include "../common/path.h"

#define COMPLETION_MAX_CANDIDATES 128U
#define COMPLETION_TEXT_CAPACITY  320U
#define COMPLETION_COLUMN_GAP     2U

typedef struct completion_token {
    usize raw_start;
    usize raw_end;
    bool home_expand;
    char quote;
} completion_token_t;

typedef struct completion_candidate {
    char text[COMPLETION_TEXT_CAPACITY];
    bool directory;
} completion_candidate_t;

static bool is_separator(char value)
{
    return value == ' ' || value == '\t' || value == '>';
}

static char ascii_lower(char value)
{
    return value >= 'A' && value <= 'Z' ? (char)(value - 'A' + 'a') : value;
}

static bool chars_equal(char left, char right, bool case_sensitive)
{
    return case_sensitive ? left == right :
        ascii_lower(left) == ascii_lower(right);
}

static bool starts_with(const char *text, const char *prefix,
                        bool case_sensitive)
{
    if (!text || !prefix) return false;
    while (*prefix) {
        if (!*text || !chars_equal(*text, *prefix, case_sensitive))
            return false;
        text++;
        prefix++;
    }
    return true;
}

static usize word_end(const char *line, usize length, usize start)
{
    char quote = '\0';

    while (start < length) {
        char value = line[start++];
        if (quote) {
            if (value == quote) quote = '\0';
        } else if (value == '\\' && start < length) {
            start++;
        } else if (value == '\'' || value == '"') {
            quote = value;
        } else if (is_separator(value)) {
            return start - 1U;
        }
    }
    return start;
}

static bool token_at(const char *line, usize length, usize position,
                     completion_token_t *token)
{
    usize start = 0;

    while (start < position) {
        if (is_separator(line[start])) {
            start++;
            continue;
        }
        if (line[start] == '/' && line[start + 1U] == '/') return false;
        usize end = word_end(line, length, start);
        if (end >= position) break;
        start = end;
    }
    token->raw_start = start;
    token->raw_end = word_end(line, length, start);
    token->home_expand = start < token->raw_end && line[start] == '~';
    token->quote = start < token->raw_end &&
        (line[start] == '\'' || line[start] == '"') ? line[start] : '\0';
    return true;
}

/* Decode the editable spelling, including an open quote. Leave words with
 * live variable references alone: replacing one would change its meaning. */
static bool decode_prefix(const char *word, usize length, char *prefix,
                          usize capacity)
{
    char quote = '\0';
    usize used = 0;

    for (usize index = 0; index < length; index++) {
        char value = word[index];

        if (quote && value == quote) {
            quote = '\0';
            continue;
        }
        if (!quote && (value == '\'' || value == '"')) {
            quote = value;
            continue;
        }
        if (!quote && value == '\\') {
            if (++index == length) return false;
            value = word[index];
        } else if (quote != '\'' && value == '$' && index + 1U < length) {
            char next = ascii_lower(word[index + 1U]);
            if (next == '_' || (next >= 'a' && next <= 'z')) return false;
        }
        if (used + 1U >= capacity) return false;
        prefix[used++] = value;
    }
    prefix[used] = '\0';
    return true;
}

static bool first_command(const char *line, usize length, char *name,
                          usize capacity, usize *out_start)
{
    usize start = 0;
    while (start < length && (line[start] == ' ' || line[start] == '\t'))
        start++;
    usize end = word_end(line, length, start);
    if (start == end || !decode_prefix(line + start, end - start, name,
                                       capacity) || !name[0]) return false;
    *out_start = start;
    return true;
}

static bool candidate_add(completion_candidate_t *candidates, usize *count,
                          const char *text, bool directory,
                          const char *prefix, bool case_sensitive)
{
    if (!candidates || !count || !text || !prefix ||
        *count >= COMPLETION_MAX_CANDIDATES ||
        strlen(text) >= COMPLETION_TEXT_CAPACITY ||
        !starts_with(text, prefix, case_sensitive)) return true;
    for (usize index = 0; index < *count; index++)
        if (!strcmp(candidates[index].text, text)) return true;
    strcpy(candidates[*count].text, text);
    candidates[*count].directory = directory;
    (*count)++;
    return true;
}

static int compare_candidates(const void *left, const void *right)
{
    const completion_candidate_t *a =
        (const completion_candidate_t *)left;
    const completion_candidate_t *b =
        (const completion_candidate_t *)right;

    return strcmp(a->text, b->text);
}

static void sort_candidates(completion_candidate_t *candidates, usize count)
{
    /* candidate_add removes exact duplicates, so the comparator has a unique
     * key and qsort's unspecified treatment of equal elements is irrelevant. */
    qsort(candidates, count, sizeof(*candidates), compare_candidates);
}

static bool collect_commands(completion_candidate_t *candidates, usize *count,
                             const char *prefix, bool case_sensitive)
{
    mg_handle_t directory;
    mg_directory_entry_ex_t *batch;
    mg_result_t open_result;

    for (usize index = 0; index < shell_builtin_count(); index++) {
        const shell_command_info_t *builtin = shell_builtin_at(index);
        if (!builtin || !candidate_add(candidates, count, builtin->name, false,
                                       prefix, case_sensitive)) return false;
    }

    open_result = directory_open("/bin");
    if (open_result < 0) return true;
    directory = (mg_handle_t)open_result;
    batch = (mg_directory_entry_ex_t *)malloc(
        MG_DIRECTORY_BATCH_MAX * sizeof(*batch));
    if (!batch) {
        (void)handle_close(directory);
        return true;
    }
    for (;;) {
        usize entry_count = 0;
        mg_result_t result = directory_read_batch_ex(
            directory, batch, MG_DIRECTORY_BATCH_MAX, &entry_count);
        if (result == MG_ERR_END_OF_FILE) break;
        if (result == MG_ERR_NAME_TOO_LONG) continue;
        if (result < 0) break;
        for (usize index = 0; index < entry_count; index++) {
            if (batch[index].type != MG_PATH_TYPE_FILE) continue;
            if (!candidate_add(candidates, count, batch[index].name, false,
                               prefix, case_sensitive)) {
                (void)handle_close(directory);
                free(batch);
                return false;
            }
        }
    }
    (void)handle_close(directory);
    free(batch);
    return true;
}

static bool append_text(char *destination, usize *used, usize capacity,
                        const char *text)
{
    usize length;

    if (!destination || !used || !text) return false;
    length = strlen(text);
    if (*used + length >= capacity) return false;
    memcpy(destination + *used, text, length);
    *used += length;
    destination[*used] = '\0';
    return true;
}

static bool collect_paths(const char *prefix, bool directories_only,
                          completion_candidate_t *candidates, usize *count,
                          bool case_sensitive, bool allow_home)
{
    char directory_input[SHOOT_LINE_CAPACITY];
    COMMAND_PATH_AUTO char *directory_path = NULL;
    const char *slash = NULL;
    usize prefix_length;
    bool home_prefix;
    mg_handle_t directory;
    mg_directory_entry_ex_t *batch;

    if (!prefix || !candidates || !count) return false;
    prefix_length = strlen(prefix);
    for (usize index = 0; index < prefix_length; index++)
        if (prefix[index] == '/') slash = prefix + index;

    home_prefix = allow_home && prefix[0] == '~' &&
        (prefix[1] == '\0' || prefix[1] == '/');
    if (!slash && home_prefix) {
        strcpy(directory_input, "~/");
    } else if (slash) {
        usize directory_length = (usize)(slash - prefix) + 1U;
        if (directory_length >= sizeof(directory_input)) return false;
        memcpy(directory_input, prefix, directory_length);
        directory_input[directory_length] = '\0';
    } else {
        strcpy(directory_input, ".");
    }
    if (!command_expand_home_path_alloc(directory_input, home_prefix,
                                        &directory_path)) return false;

    directory = (mg_handle_t)directory_open(directory_path);
    if ((i32)directory < 0 || !directory) return true;
    batch = (mg_directory_entry_ex_t *)malloc(
        MG_DIRECTORY_BATCH_MAX * sizeof(*batch));
    if (!batch) {
        (void)handle_close(directory);
        return true;
    }
    for (;;) {
        usize entry_count = 0;
        mg_result_t result = directory_read_batch_ex(
            directory, batch, MG_DIRECTORY_BATCH_MAX, &entry_count);
        if (result == MG_ERR_END_OF_FILE) break;
        if (result == MG_ERR_NAME_TOO_LONG) continue;
        if (result < 0) break;
        for (usize index = 0; index < entry_count; index++) {
            char candidate[COMPLETION_TEXT_CAPACITY];
            usize used = 0;
            bool is_directory = batch[index].type == MG_PATH_TYPE_DIRECTORY;

            if (directories_only && !is_directory) continue;
            bool candidate_valid = append_text(candidate, &used,
                sizeof(candidate), (home_prefix || slash) ? directory_input : "");
            candidate_valid = candidate_valid && append_text(candidate, &used,
                sizeof(candidate), batch[index].name);
            if (is_directory &&
                candidate_valid)
                candidate_valid = append_text(candidate, &used,
                                               sizeof(candidate), "/");
            if (!candidate_valid) continue;
            if (!candidate_add(candidates, count, candidate, is_directory,
                               prefix, case_sensitive)) {
                (void)handle_close(directory);
                free(batch);
                return false;
            }
        }
    }
    (void)handle_close(directory);
    free(batch);
    return true;
}

static usize layout_rows(usize count, usize columns)
{
    return count / columns + (count % columns != 0U);
}

static usize layout_used_columns(usize count, usize columns)
{
    usize rows = layout_rows(count, columns);
    return count / rows + (count % rows != 0U);
}

static usize utf8_display_width(const char *text)
{
    usize width = 0;
    usize offset = 0;
    usize length;

    if (!text) return 0;
    length = strlen(text);
    while (offset < length) {
        usize consumed = 0;
        u32 scalar;
        if (mg_utf8_decode_one((const u8 *)text + offset, length - offset,
                               &scalar, &consumed) != MG_UTF8_OK || !consumed)
            consumed = 1U;
        offset += consumed;
        width++; /* Terminal cells currently render one cell per scalar. */
    }
    return width;
}

static usize candidate_width(const completion_candidate_t *candidate)
{
    return candidate ? utf8_display_width(candidate->text) : 0;
}

static usize column_width(const completion_candidate_t *candidates, usize count,
                          usize columns, usize column)
{
    usize rows = layout_rows(count, columns);
    usize width = 0;

    for (usize row = 0; row < rows; row++) {
        usize index = column * rows + row;
        if (index < count && candidate_width(&candidates[index]) > width)
            width = candidate_width(&candidates[index]);
    }
    return width;
}

static bool columns_fit(const completion_candidate_t *candidates, usize count,
                        usize columns, usize width)
{
    usize total = 0;
    usize used = layout_used_columns(count, columns);

    for (usize column = 0; column < used; column++) {
        usize current = column_width(candidates, count, columns, column);
        if (column) total += COMPLETION_COLUMN_GAP;
        total += current;
        if (total > width) return false;
    }
    return true;
}

static usize choose_columns(const completion_candidate_t *candidates,
                            usize count, usize width)
{
    usize columns = count;

    if (!count || !width) return 1U;
    while (columns > 1U && !columns_fit(candidates, count, columns, width))
        columns--;
    return layout_used_columns(count, columns);
}

static bool utf8_next_codepoint(const char *text, usize length,
                                usize *offset, u32 *codepoint)
{
    usize consumed = 0;
    mg_utf8_result_t status;

    if (!text || !offset || !codepoint || *offset >= length) return false;
    status = mg_utf8_decode_one((const u8 *)text + *offset,
                                length - *offset, codepoint, &consumed);
    if (status != MG_UTF8_OK || !consumed) {
        *codepoint = 0xfffdU;
        consumed = 1U;
    }
    *offset += consumed;
    return true;
}

static void overlay_fill(mg_terminal_overlay_cell_t *cells, usize count,
                         mg_terminal_style_t style)
{
    if (!cells) return;
    for (usize index = 0; index < count; index++) {
        cells[index].codepoint = ' ';
        cells[index].foreground = (u8)style.foreground;
        cells[index].background = (u8)style.background;
        cells[index].reserved = 0;
    }
}

static mg_terminal_style_t candidate_style(const completion_candidate_t *candidate,
                                           const shell_state_t *state,
                                           bool styled_output)
{
    if (!styled_output || !candidate)
        return mg_terminal_style_for_role(MG_TERMINAL_STYLE_DEFAULT);
    if (candidate->directory)
        return mg_terminal_style_for_role(MG_TERMINAL_STYLE_DIRECTORY);
    return (mg_terminal_style_t){
        state->config.completion_color,
        MG_TERMINAL_COLOR_BLACK,
    };
}

static bool overlay_write_text(mg_terminal_overlay_cell_t *cells, usize width,
                               usize row, usize column, const char *text,
                               mg_terminal_style_t style)
{
    usize offset = 0;
    usize current = column;
    usize length;
    u32 codepoint;

    if (!cells || !width || !text) return false;
    length = strlen(text);
    while (offset < length) {
        if (current >= width ||
            !utf8_next_codepoint(text, length, &offset, &codepoint))
            return false;
        cells[row * width + current].codepoint = codepoint;
        cells[row * width + current].foreground = (u8)style.foreground;
        cells[row * width + current].background = (u8)style.background;
        current++;
    }
    return true;
}

static usize wrapped_candidate_rows(const completion_candidate_t *candidates,
                                    usize count, usize width)
{
    usize rows = 0;

    if (!width) return 0;
    for (usize index = 0; index < count; index++) {
        usize length = candidate_width(&candidates[index]);
        rows += length / width + (length % width != 0U);
    }
    return rows;
}

static bool overlay_write_wrapped(mg_terminal_overlay_cell_t *cells,
                                  usize width, usize rows,
                                  const completion_candidate_t *candidates,
                                  usize count, const shell_state_t *state,
                                  bool styled_output)
{
    usize row = 0;

    for (usize index = 0; index < count; index++) {
        const char *text = candidates[index].text;
        usize offset = 0;
        usize length = strlen(text);
        mg_terminal_style_t style = candidate_style(&candidates[index], state,
                                                    styled_output);

        while (offset < length) {
            usize column = 0;
            if (row >= rows) return false;
            while (offset < length && column < width) {
                u32 codepoint;
                if (!utf8_next_codepoint(text, length, &offset, &codepoint))
                    return false;
                cells[row * width + column].codepoint = codepoint;
                cells[row * width + column].foreground = (u8)style.foreground;
                cells[row * width + column].background = (u8)style.background;
                column++;
            }
            row++;
        }
    }
    return true;
}

static mg_result_t list_candidates(mg_line_editor_t *editor,
                                   shell_state_t *state,
                                   completion_candidate_t *candidates,
                                   usize count, bool styled_output)
{
    mg_terminal_size_t size = {0};
    usize width = 80U;
    usize columns;
    usize rows;
    usize cell_count;
    bool needs_wrapping = false;
    mg_terminal_overlay_cell_t *cells;
    mg_terminal_style_t default_style;
    mg_result_t result;

    if (terminal_get_size(&size) == MG_OK && size.columns)
        width = size.columns;
    if (width > 256U) width = 256U;
    for (usize index = 0; index < count; index++)
        if (candidate_width(&candidates[index]) > width)
            needs_wrapping = true;
    if (needs_wrapping) {
        columns = 1U;
        rows = wrapped_candidate_rows(candidates, count, width);
    } else {
        columns = choose_columns(candidates, count, width);
        rows = layout_rows(count, columns);
    }
    if (!rows || rows > 128U || !width) return MG_OK;
    cell_count = rows * width;
    cells = (mg_terminal_overlay_cell_t *)calloc(cell_count,
                                                   sizeof(*cells));
    if (!cells) return MG_ERR_NO_MEMORY;
    default_style = mg_terminal_style_for_role(MG_TERMINAL_STYLE_DEFAULT);
    overlay_fill(cells, cell_count, default_style);
    if (needs_wrapping) {
        if (!overlay_write_wrapped(cells, width, rows, candidates, count,
                                   state, styled_output)) {
            free(cells);
            return MG_OK;
        }
    } else {
        for (usize row = 0; row < rows; row++) {
            usize position = 0;
            for (usize column = 0; column < columns; column++) {
                usize index = column * rows + row;
                mg_terminal_style_t style;
                if (index >= count) continue;
                style = candidate_style(&candidates[index], state,
                                        styled_output);
                if (!overlay_write_text(cells, width, row, position,
                                        candidates[index].text, style)) {
                    free(cells);
                    return MG_OK;
                }
                position += column_width(candidates, count, columns, column) +
                            COMPLETION_COLUMN_GAP;
            }
        }
    }
    result = terminal_overlay_set(cells, (u32)rows, (u32)width);
    free(cells);
    if (result == MG_OK)
        line_editor_set_temporary_display(editor, true);
    return MG_OK;
}

static bool replace_editor_range(mg_line_editor_t *editor, usize first,
                                 usize last, const char *replacement)
{
    usize replacement_length;
    usize old_length;

    if (!editor || !replacement || first > last || last > editor->length)
        return false;
    replacement_length = strlen(replacement);
    old_length = last - first;
    if (editor->length - old_length + replacement_length + 1U >=
        editor->capacity) return false;
    memmove(editor->buffer + first + replacement_length,
            editor->buffer + last, editor->length - last + 1U);
    memcpy(editor->buffer + first, replacement, replacement_length);
    editor->length = editor->length - old_length + replacement_length;
    editor->cursor = first + replacement_length;
    return true;
}

static bool replace_completed_word(mg_line_editor_t *editor,
                                   const completion_token_t *token,
                                   const char *text)
{
    char replacement[SHOOT_LINE_CAPACITY];
    char quote = token->quote;
    usize used = 0;

    /* Backslash is literal within quotes. Fall back to unquoted escapes if
     * the preferred quote cannot express the candidate literally. */
    if (quote && (strchr(text, quote) || (quote == '"' && strchr(text, '$'))))
        quote = '\0';
    if (quote) replacement[used++] = quote;
    for (usize index = 0; text[index]; index++) {
        char value = text[index];
        bool escape = !quote &&
            (strchr(" \t>'\"\\$*?[", value) ||
             (index == 0U && ((value == '~' && !token->home_expand) ||
                              (value == '/' && text[1] == '/'))));
        usize needed = (escape ? 2U : 1U) + (quote ? 1U : 0U);
        if (needed >= sizeof(replacement) - used) return false;
        if (escape) replacement[used++] = '\\';
        replacement[used++] = value;
    }
    if (quote) replacement[used++] = quote;
    replacement[used] = '\0';
    return replace_editor_range(editor, token->raw_start, token->raw_end,
                                replacement);
}

static bool common_prefix(const completion_candidate_t *candidates, usize count,
                          bool case_sensitive, char *out, usize capacity)
{
    usize length;

    if (!candidates || !count || !out || !capacity) return false;
    length = strlen(candidates[0].text);
    for (usize index = 1; index < count; index++) {
        usize current = 0;
        while (current < length && candidates[index].text[current] &&
               chars_equal(candidates[0].text[current],
                           candidates[index].text[current], case_sensitive))
            current++;
        length = current;
    }
    if (length >= capacity) length = capacity - 1U;
    usize valid_length = 0;
    while (valid_length < length) {
        u32 codepoint;
        usize consumed;
        if (mg_utf8_decode_one((const u8 *)candidates[0].text + valid_length,
                               length - valid_length, &codepoint,
                               &consumed) != MG_UTF8_OK) break;
        valid_length += consumed;
    }
    memcpy(out, candidates[0].text, valid_length);
    out[valid_length] = '\0';
    return true;
}

static void remember_completion(shell_state_t *state,
                               const mg_line_editor_t *editor, bool pending)
{
    if (!state || !editor) return;
    strncpy(state->completion_line, editor->buffer,
            sizeof(state->completion_line) - 1U);
    state->completion_line[sizeof(state->completion_line) - 1U] = '\0';
    state->completion_cursor = editor->cursor;
    state->completion_pending = pending;
}

mg_result_t shell_complete_line(mg_line_editor_t *editor, void *context)
{
    shell_state_t *state = (shell_state_t *)context;
    completion_candidate_t *candidates;
    completion_token_t token;
    char prefix[SHOOT_LINE_CAPACITY];
    char command_name[SHOOT_LINE_CAPACITY];
    char common[COMPLETION_TEXT_CAPACITY];
    usize count = 0;
    usize command_start = 0;
    usize prefix_length;
    bool command_token;
    bool case_sensitive;
    mg_terminal_capabilities_t terminal_capabilities = {0};
    bool styled_output;
    shell_completion_kind_t kind = SHELL_COMPLETION_PATH;

    if (!editor || !state || !editor->buffer) return MG_ERR_BAD_ARGUMENT;
    case_sensitive = state->config.completion_case_sensitive;
    styled_output = terminal_get_capabilities(&terminal_capabilities) == MG_OK &&
        (terminal_capabilities.capabilities & MG_TERMINAL_CAP_STYLED_OUTPUT) != 0;
    if (editor->cursor > editor->length) return MG_ERR_BAD_ARGUMENT;
    if (!token_at(editor->buffer, editor->length, editor->cursor, &token))
        return MG_OK;
    usize prefix_end = editor->cursor < token.raw_end ?
        editor->cursor : token.raw_end;
    const char *word = editor->buffer + token.raw_start;
    if (!decode_prefix(word, token.raw_end - token.raw_start,
                       prefix, sizeof(prefix)) ||
        (prefix_end < token.raw_end &&
         !decode_prefix(word, prefix_end - token.raw_start, prefix,
                        sizeof(prefix))))
        return MG_OK;
    prefix_length = strlen(prefix);
    command_token = false;
    if (first_command(editor->buffer, editor->length, command_name,
                      sizeof(command_name), &command_start)) {
        command_token = token.raw_start == command_start;
        if (!command_token) {
            const shell_command_info_t *builtin = find_builtin(command_name);
            if (builtin) kind = builtin->completion_kind;
        }
    }
    if (command_token) kind = SHELL_COMPLETION_COMMAND;
    if (kind == SHELL_COMPLETION_NONE) {
        remember_completion(state, editor, false);
        return MG_OK;
    }

    candidates = (completion_candidate_t *)calloc(
        COMPLETION_MAX_CANDIDATES, sizeof(*candidates));
    if (!candidates) return MG_ERR_NO_MEMORY;
    if (kind == SHELL_COMPLETION_COMMAND)
        (void)collect_commands(candidates, &count, prefix, case_sensitive);
    else
        (void)collect_paths(prefix, kind == SHELL_COMPLETION_DIRECTORY,
                             candidates, &count, case_sensitive,
                             token.home_expand);
    sort_candidates(candidates, count);

    if (!count) {
        remember_completion(state, editor, false);
        free(candidates);
        return MG_OK;
    }
    if (count == 1U) {
        if (!replace_completed_word(editor, &token, candidates[0].text)) {
            free(candidates);
            return MG_OK;
        }
        remember_completion(state, editor, false);
        free(candidates);
        return MG_OK;
    }
    (void)common_prefix(candidates, count, case_sensitive, common,
                        sizeof(common));
    if (strlen(common) > prefix_length) {
        if (replace_completed_word(editor, &token, common))
            remember_completion(state, editor, true);
        free(candidates);
        return MG_OK;
    }
    if (state->completion_pending &&
        state->completion_cursor == editor->cursor &&
        !strcmp(state->completion_line, editor->buffer)) {
        mg_result_t result = list_candidates(editor, state, candidates, count,
                                             styled_output);
        /* Keep the same completion active so a repeated Tab can refresh the
         * ephemeral candidate rows without changing the input buffer. */
        remember_completion(state, editor, true);
        free(candidates);
        return result;
    }
    remember_completion(state, editor, true);
    free(candidates);
    return MG_OK;
}
