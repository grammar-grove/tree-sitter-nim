#include "tree_sitter/array.h"
#include "tree_sitter/parser.h"

#include <assert.h>

enum TokenType {
    NEWLINE,
    INDENT,
    SAMEDENT,
    DEDENT,
    MULTI_STRING_CONTENT,
    INTERPOLATION_START,
    MULTI_STRING_END,
};

// The serialized state is two bytes per open indentation level. Input nested deeper than the buffer holds is a parse
// error. ~keep
#define MAX_INDENTS (TREE_SITTER_SERIALIZATION_BUFFER_SIZE / 2)

static_assert(2 * MAX_INDENTS <= TREE_SITTER_SERIALIZATION_BUFFER_SIZE, "scanner state too big");

typedef struct {
    // The base indentation of zero is always at the bottom and is not serialized. ~keep
    Array(uint16_t) indents;
} Scanner;

static inline void advance(TSLexer *lexer) { lexer->advance(lexer, false); }

static inline void skip(TSLexer *lexer) { lexer->advance(lexer, true); }

static bool emit(TSLexer *lexer, enum TokenType symbol) {
    lexer->mark_end(lexer);
    lexer->result_symbol = symbol;
    return true;
}

// Scans a run of quotes inside a triple-quoted string: three or more of them end it. ~keep
static bool scan_quotes(TSLexer *lexer) {
    unsigned count = 0;
    while (lexer->lookahead == '"') {
        if (count < 3) {
            count++;
        }
        advance(lexer);
    }
    return emit(lexer, count >= 3 ? MULTI_STRING_END : MULTI_STRING_CONTENT);
}

// Returns false without a token when there is no content: a zero-width match would repeat forever. ~keep
static bool scan_content(TSLexer *lexer, bool interpolated) {
    if (lexer->lookahead == '"' || lexer->lookahead == '\0') {
        return false;
    }
    advance(lexer);
    while (lexer->lookahead != '"' && lexer->lookahead != '\0' && !(interpolated && lexer->lookahead == '{')) {
        advance(lexer);
    }
    return emit(lexer, MULTI_STRING_CONTENT);
}

// Looks past a block comment whose opening `#[` or `##[` was just read; block comments nest. ~keep
static void skip_block_comment(TSLexer *lexer, bool doc) {
    unsigned depth = 1;
    int32_t previous = 0;
    while (depth > 0 && !lexer->eof(lexer)) {
        int32_t c = lexer->lookahead;
        skip(lexer);
        if (previous == ']' && c == '#' && (!doc || lexer->lookahead == '#')) {
            if (doc) {
                skip(lexer);
            }
            depth--;
            c = 0;
        } else if (previous == '#' && c == '[') {
            depth++;
            c = 0;
        }
        previous = c;
    }
}

bool tree_sitter_nim_external_scanner_scan(void *payload, TSLexer *lexer, const bool *valid_symbols) {
    Scanner *scanner = (Scanner *)payload;

    if (valid_symbols[INTERPOLATION_START] && !valid_symbols[INDENT]) {
        if (lexer->lookahead == '{') {
            advance(lexer);
            return emit(lexer, INTERPOLATION_START);
        }
        if (lexer->lookahead == '"') {
            return scan_quotes(lexer);
        }
        if (scan_content(lexer, true)) {
            return true;
        }
    }

    if (valid_symbols[MULTI_STRING_CONTENT] && !valid_symbols[INTERPOLATION_START] && !valid_symbols[INDENT]) {
        if (lexer->lookahead == '"') {
            return scan_quotes(lexer);
        }
        if (scan_content(lexer, false)) {
            return true;
        }
    }

    lexer->mark_end(lexer);

    bool found_end_of_line = false;
    uint32_t indent_length = 0;
    int32_t first_comment_indent_length = -1;
    for (;;) {
        if (lexer->lookahead == '\n') {
            found_end_of_line = true;
            indent_length = 0;
            skip(lexer);
        } else if (lexer->lookahead == ' ') {
            indent_length++;
            skip(lexer);
        } else if (lexer->lookahead == '\r' || lexer->lookahead == '\f') {
            indent_length = 0;
            skip(lexer);
        } else if (lexer->lookahead == '\t') {
            indent_length += 8;
            skip(lexer);
        } else if (lexer->lookahead == '#') {
            if (first_comment_indent_length == -1) {
                first_comment_indent_length = (int32_t)indent_length;
            }
            skip(lexer);
            bool doc = lexer->lookahead == '#';
            if (doc) {
                skip(lexer);
            }
            if (lexer->lookahead == '[') {
                skip(lexer);
                skip_block_comment(lexer, doc);
            } else {
                while (!lexer->eof(lexer) && lexer->lookahead != '\n') {
                    skip(lexer);
                }
                skip(lexer);
                indent_length = 0;
            }
        } else if (lexer->lookahead == '\\') {
            skip(lexer);
            if (lexer->lookahead == '\r') {
                skip(lexer);
            }
            if (lexer->lookahead != '\n') {
                return false;
            }
            skip(lexer);
        } else if (lexer->lookahead == 0) {
            indent_length = 0;
            found_end_of_line = true;
            break;
        } else {
            break;
        }
    }

    if (!found_end_of_line) {
        return false;
    }

    uint16_t current_indent_length = *array_back(&scanner->indents);

    if (valid_symbols[INDENT] && indent_length > current_indent_length) {
        if (scanner->indents.size > MAX_INDENTS || indent_length > UINT16_MAX) {
            return false;
        }
        array_push(&scanner->indents, (uint16_t)indent_length);
        lexer->result_symbol = INDENT;
        return true;
    }

    if (valid_symbols[SAMEDENT] && indent_length == current_indent_length) {
        lexer->result_symbol = SAMEDENT;
        return true;
    }

    if (valid_symbols[DEDENT] && indent_length < current_indent_length &&
        // Wait to create a dedent token until any comments whose indentation matches the current block are
        // consumed. ~keep
        first_comment_indent_length < (int32_t)current_indent_length) {
        (void)array_pop(&scanner->indents);
        lexer->result_symbol = DEDENT;
        return true;
    }

    if (valid_symbols[NEWLINE]) {
        lexer->result_symbol = NEWLINE;
        return true;
    }

    return false;
}

unsigned tree_sitter_nim_external_scanner_serialize(void *payload, char *buffer) {
    Scanner *scanner = (Scanner *)payload;
    unsigned size = 0;

    for (uint32_t i = 1; i < scanner->indents.size; i++) {
        uint16_t indent = *array_get(&scanner->indents, i);
        buffer[size++] = (char)(indent & 0xFF);
        buffer[size++] = (char)(indent >> 8);
    }

    return size;
}

void tree_sitter_nim_external_scanner_deserialize(void *payload, const char *buffer, unsigned length) {
    Scanner *scanner = (Scanner *)payload;

    array_clear(&scanner->indents);
    array_push(&scanner->indents, 0);

    for (unsigned size = 0; size + 1 < length; size += 2) {
        uint16_t low = (uint8_t)buffer[size];
        uint16_t high = (uint8_t)buffer[size + 1];
        array_push(&scanner->indents, (uint16_t)(low | (high << 8)));
    }
}

void *tree_sitter_nim_external_scanner_create(void) {
    Scanner *scanner = ts_calloc(1, sizeof(Scanner));
    tree_sitter_nim_external_scanner_deserialize(scanner, NULL, 0);
    return scanner;
}

void tree_sitter_nim_external_scanner_destroy(void *payload) {
    Scanner *scanner = (Scanner *)payload;
    array_delete(&scanner->indents);
    ts_free(scanner);
}
