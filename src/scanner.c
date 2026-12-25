#include "tree_sitter/array.h"
#include "tree_sitter/parser.h"

#include <assert.h>
#include <string.h>

enum TokenType {
    NEWLINE,
    INDENT,
    SAMEDENT,
    DEDENT,
    MULTI_STRING_CONTENT,
    INTERPOLATION_START,
    MULTI_STRING_END,
    SECTION_INDENT,
};

// The top bit of a level marks a section of definitions, whose lines `_samedent` separates. ~keep
#define SECTION 0x8000
#define INDENT_MASK 0x7FFF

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

// Reads the word at the cursor, which is past the token end already marked. ~keep
static bool at_branch_keyword(TSLexer *lexer) {
    char word[5] = {0};
    unsigned length = 0;
    while (lexer->lookahead >= 'a' && lexer->lookahead <= 'z' && length < sizeof(word)) {
        word[length++] = (char)lexer->lookahead;
        skip(lexer);
    }
    bool ends = !(lexer->lookahead == '_' || (lexer->lookahead >= '0' && lexer->lookahead <= '9') ||
                  (lexer->lookahead >= 'A' && lexer->lookahead <= 'Z') || lexer->lookahead >= 0x80);
    return ends && length < sizeof(word) && (!strcmp(word, "elif") || !strcmp(word, "else") || !strcmp(word, "of"));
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

    // A closing bracket ends the statement and the blocks of a routine written as an argument, as in
    // `sort(proc(a, b: T): int = cmp(a, b))`. All symbols are valid only during error recovery.
    bool recovering = valid_symbols[INDENT] && valid_symbols[DEDENT] && valid_symbols[MULTI_STRING_CONTENT];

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
        if (lexer->lookahead != ')' || recovering) {
            return false;
        }
        if (valid_symbols[NEWLINE]) {
            lexer->result_symbol = NEWLINE;
            return true;
        }
        if (valid_symbols[DEDENT] && scanner->indents.size > 1) {
            (void)array_pop(&scanner->indents);
            lexer->result_symbol = DEDENT;
            return true;
        }
        return false;
    }

    uint16_t current_indent_length = *array_back(&scanner->indents) & INDENT_MASK;
    bool in_section = *array_back(&scanner->indents) & SECTION;

    // A deeper line that starts with `.name` continues the call chain of the line above.
    if (lexer->lookahead == '.' && indent_length > current_indent_length) {
        skip(lexer);
        int32_t c = lexer->lookahead;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) {
            return false;
        }
    }

    if ((valid_symbols[INDENT] || valid_symbols[SECTION_INDENT]) && indent_length > current_indent_length) {
        if (scanner->indents.size > MAX_INDENTS || indent_length > INDENT_MASK) {
            return false;
        }
        bool section = valid_symbols[SECTION_INDENT];
        array_push(&scanner->indents, (uint16_t)(indent_length | (section ? SECTION : 0)));
        lexer->result_symbol = section ? SECTION_INDENT : INDENT;
        return true;
    }

    // A branch keyword at the same indentation continues the statement above, it does not start the next line of a
    // section. ~keep
    if (valid_symbols[SAMEDENT] && in_section && indent_length == current_indent_length && !at_branch_keyword(lexer)) {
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
