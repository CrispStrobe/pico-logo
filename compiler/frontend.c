// Copyright 2026 Pico Logo fork contributors. See LICENSE (MIT).
#include "compiler.h"
#include "core/eval_ops.h"
#include "core/lexer.h"
#include "core/n_number_impl.h"
#include "core/primitives.h"
#include "core/repl.h"

#include <math.h>
#include <setjmp.h>
#include <stdlib.h>
#include <string.h>

// A parse error abandons the entire tree. The parser owns no allocations.
// Only an open bracket in a procedure joins successive physical lines.
typedef struct {
    LcProgram *program;
    const char *filename;
    FILE *errors;
    jmp_buf failed;
    Lexer lexer;
    Token token;
    unsigned line;
    int proc;
    char buffer[REPL_MAX_PROC_BUFFER];
} Parser;

typedef struct { unsigned line, column; } SourcePosition;

static SourcePosition position(const Parser *p, Token token)
{
    const char *start = p->buffer;
    unsigned line = p->line;
    const char *newline;
    while ((newline = memchr(start, '\n', (size_t)(token.start - start))) != NULL) {
        start = newline + 1;
        line++;
    }
    return (SourcePosition){line, (unsigned)(token.start - start) + 1};
}

static void fail_at(Parser *p, Token token, const char *reason)
{
    SourcePosition where = position(p, token);
    fprintf(p->errors, "%s:%u:%u: %s", p->filename, where.line, where.column, reason);
    if (token.length)
        fprintf(p->errors, " (%.*s)", (int)token.length, token.start);
    fputc('\n', p->errors);
    longjmp(p->failed, 1);
}

static void advance(Parser *p)
{
    p->token = lexer_next_token(&p->lexer);
}

static bool ascii_letter(char c)
{
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

static char lower(char c)
{
    return c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c;
}

static bool keyword(Token token, const char *name)
{
    if (token.type != TOKEN_WORD || token.length != strlen(name))
        return false;
    for (size_t i = 0; i < token.length; ++i)
        if (lower(token.start[i]) != name[i])
            return false;
    return true;
}

static void copy_text(Parser *p, Token token, size_t skip, bool binding, char *dest)
{
    size_t len = token.length - skip;
    if (len >= LC_MAX_TEXT)
        fail_at(p, token, "word exceeds compiler capacity");
    if (binding && (!len || !ascii_letter(token.start[skip])))
        fail_at(p, token, "expected a name starting with an ASCII letter");
    for (size_t i = 0; i < len; ++i) {
        char c = token.start[skip + i];
        if (binding && !(ascii_letter(c) || (c >= '0' && c <= '9') || c == '_' || c == '.' ||
                         (c == '?' && i + 1 == len)))
            fail_at(p, token, "unsupported character in binding name");
        if ((unsigned char)c < ' ' || (unsigned char)c > '~' || c == '\\' || c == '|')
            fail_at(p, token, "escaped or non-ASCII words are outside the compiler pilot");
        dest[i] = binding ? lower(c) : c;
    }
    dest[len] = '\0';
}

static int find_proc(const LcProgram *program, const char *name)
{
    for (int i = 0; i < program->proc_count; ++i)
        if (strcmp(program->procs[i].name, name) == 0)
            return i;
    return -1;
}

static int add_node(Parser *p, Token token, LcOp op)
{
    if (p->program->node_count >= LC_MAX_NODES)
        fail_at(p, token, "compiler operation limit exceeded");
    int index = ++p->program->node_count;
    LcNode *node = &p->program->nodes[index];
    node->op = op;
    SourcePosition where = position(p, token);
    node->line = where.line;
    node->column = where.column;
    return index;
}

static void check_depth(Parser *p, unsigned depth)
{
    if (depth > LC_MAX_DEPTH)
        fail_at(p, p->token, "compiler nesting limit exceeded");
}

typedef struct {
    const char *name;
    LcOp op;
    int arity;  // expression inputs, excluding literal name and block operands
    bool command;
} Builtin;

static const Builtin builtins[] = {
#ifdef CRISPLIB_LOGO_Q8
    {"clq8mul", LC_Q8_MUL, 2, false},
#endif
#ifdef CRISPLIB_LOGO_INI
    {"clinifield", LC_INI_FIELD, 2, false}, {"cliniput", LC_INI_PUT, 2, false},
#endif
#ifdef CRISPLIB_LOGO_BASE64
    {"clb64read", LC_BASE64_READ, 2, false}, {"clb64put", LC_BASE64_PUT, 2, false},
#endif
#ifdef CRISPLIB_LOGO_BASE64_ENCODE
    {"clb64eread", LC_BASE64_ENCODE_READ, 2, false}, {"clb64eput", LC_BASE64_ENCODE_PUT, 2, false},
#endif
#ifdef CRISPLIB_LOGO_JSON
    {"cljsonfield", LC_JSON_FIELD, 2, false},
    {"cljsonput", LC_JSON_PUT, 2, false}, {"cljsontokens", LC_JSON_TOKENS, 2, false},
#endif
#ifdef CRISPLIB_LOGO_HEX
    {"clhexpair", LC_HEX_PAIR, 2, false}, {"clhexcount", LC_HEX_COUNT, 1, false},
#endif
#ifdef CRISPLIB_LOGO_PRNG
    {"clprngnext", LC_PRNG_NEXT, 1, false},
#endif
#ifdef CRISPLIB_LOGO_SORT
    {"clsortindex", LC_SORT_INDEX, 1, false}, {"clsortafter", LC_SORT_AFTER, 4, false},
#endif
#ifdef CRISPLIB_LOGO_SEARCH
    {"clsearchmid", LC_SEARCH_MID, 2, false}, {"clsearchstep", LC_SEARCH_STEP, 6, false},
#endif
#ifdef CRISPLIB_LOGO
    {"clcrc16hi", LC_CRC16_HI, 3, false}, {"clcrc16lo", LC_CRC16_LO, 3, false},
#endif
    {"sum", LC_ADD, 2, false}, {"difference", LC_SUB, 2, false},
    {"product", LC_MUL, 2, false}, {"quotient", LC_DIV, 2, false},
    {"repcount", LC_REPCOUNT, 0, false},
    {"random", LC_RANDOM, 1, false}, {"rerandom", LC_RERANDOM, 0, true},
    {"equalp", LC_EQ, 2, false}, {"equal?", LC_EQ, 2, false},
    {"notequalp", LC_NE, 2, false}, {"notequal?", LC_NE, 2, false},
    {"emptyp", LC_EMPTY_P, 1, false}, {"empty?", LC_EMPTY_P, 1, false},
    {"listp", LC_LIST_P, 1, false}, {"list?", LC_LIST_P, 1, false},
    {"wordp", LC_WORD_P, 1, false}, {"word?", LC_WORD_P, 1, false},
    {"numberp", LC_NUMBER_P, 1, false}, {"number?", LC_NUMBER_P, 1, false},
    {"count", LC_COUNT, 1, false}, {"item", LC_ITEM, 2, false},
    {"list", LC_MAKE_LIST, 2, false}, {"sentence", LC_SENTENCE, 2, false},
    {"se", LC_SENTENCE, 2, false},
    {"readword", LC_READWORD, 0, false}, {"rw", LC_READWORD, 0, false},
    {"lowercase", LC_LOWERCASE, 1, false}, {"not", LC_NOT, 1, false},
    {"memberp", LC_MEMBER_P, 2, false}, {"member?", LC_MEMBER_P, 2, false},
    {"true", LC_WORD, 0, false}, {"false", LC_WORD, 0, false},
    {"print", LC_PRINT, 1, true}, {"pr", LC_PRINT, 1, true},
    {"localmake", LC_LOCALMAKE, 1, true},
    {"make", LC_MAKE, 1, true}, {"local", LC_LOCAL, 0, true},
    {"output", LC_OUTPUT, 1, true}, {"op", LC_OUTPUT, 1, true},
    {"stop", LC_STOP, 0, true}, {"if", LC_IF, 1, true},
    {"ifelse", LC_IFELSE, 1, true}, {"repeat", LC_REPEAT, 1, true},
    {"forward", LC_FORWARD, 1, true}, {"fd", LC_FORWARD, 1, true},
    {"back", LC_BACK, 1, true}, {"bk", LC_BACK, 1, true},
    {"right", LC_RIGHT, 1, true}, {"rt", LC_RIGHT, 1, true},
    {"left", LC_LEFT, 1, true}, {"lt", LC_LEFT, 1, true},
    {"penup", LC_PENUP, 0, true}, {"pu", LC_PENUP, 0, true},
    {"pendown", LC_PENDOWN, 0, true}, {"pd", LC_PENDOWN, 0, true},
    {"setpos", LC_SETPOS, 1, true},
    {"setpencolor", LC_SETPC, 1, true}, {"setpc", LC_SETPC, 1, true},
    {"setbackground", LC_SETBG, 1, true}, {"setbg", LC_SETBG, 1, true},
    {"fullscreen", LC_FULLSCREEN, 0, true}, {"fs", LC_FULLSCREEN, 0, true},
    {"window", LC_WINDOW, 0, true}, {"wrap", LC_WRAP, 0, true},
    {"clearscreen", LC_CLEARSCREEN, 0, true}, {"cs", LC_CLEARSCREEN, 0, true},
    {"hideturtle", LC_HIDETURTLE, 0, true}, {"ht", LC_HIDETURTLE, 0, true},
    {"showturtle", LC_SHOWTURTLE, 0, true}, {"st", LC_SHOWTURTLE, 0, true}
};

static const Builtin *lookup(Token token)
{
    for (size_t i = 0; i < sizeof builtins / sizeof *builtins; ++i)
        if (keyword(token, builtins[i].name))
            return &builtins[i];
    return NULL;
}

static int expression(Parser *p, int min_precedence, unsigned depth, bool tail);
static int statements(Parser *p, bool in_block, unsigned depth);

typedef enum { COMMAND, REPORTER, PAREN_COMMAND, PAREN_REPORTER } CallForm;

// 'tail' is propagated only to the first primary of an OUTPUT input. The
// evaluator can reuse a self-call's frame there before it sees a following
// infix operator. Ordinary call inputs, grouped expressions, negated operands,
// and the right-hand operand of an infix operator are outside that context.
static int call(Parser *p, CallForm form, unsigned depth, bool tail)
{
    Token token = p->token;
    int arity, callee = -1;
    LcOp op;
    const Builtin *builtin = lookup(token);
    if (builtin) {
        bool command = form == COMMAND || form == PAREN_COMMAND;
        if (command != builtin->command)
            fail_at(p, token, command ? "expected a command" : "expected a reporter");
        op = builtin->op;
        arity = builtin->arity;
    } else {
        char name[LC_MAX_TEXT];
        copy_text(p, token, 0, true, name);
        callee = find_proc(p->program, name);
        if (callee < 0)
            fail_at(p, token, "unsupported or unknown procedure");
        if (callee == p->proc && tail)
            fail_at(p, token, "direct self-call in OUTPUT tail position is outside the compiler pilot");
        op = LC_CALL;
        arity = p->program->procs[callee].arity;
    }
    int index = add_node(p, token, op);
    LcNode *node = &p->program->nodes[index];
    node->proc = callee;
    bool explicit_arity = form == PAREN_REPORTER || form == PAREN_COMMAND;
    node->stages_inputs = explicit_arity && p->proc >= 0;
    // These reporters include the authored spelling in their type diagnostics.
    bool diagnostic_spelling = op == LC_COUNT || op == LC_EMPTY_P || op == LC_ITEM ||
                               op == LC_IF || op == LC_IFELSE || op == LC_NOT ||
                               op == LC_LOWERCASE || op == LC_MEMBER_P ||
                               op == LC_RANDOM || op == LC_RERANDOM || op == LC_SETPOS ||
                               op == LC_SETPC || op == LC_SETBG;
    copy_text(p, token, 0, !diagnostic_spelling, node->text);
    advance(p);
    if ((op == LC_STOP || op == LC_OUTPUT) && p->proc < 0)
        fail_at(p, token, "this instruction requires a procedure in the compiler pilot");
    if (op == LC_LOCAL || op == LC_MAKE || op == LC_LOCALMAKE) {
        if (p->token.type != TOKEN_QUOTED)
            fail_at(p, p->token, "expected a quoted literal variable name");
        copy_text(p, p->token, 1, true, node->text);
        advance(p);
    }
    int *next = &node->first;
    int i = 0;
    for (; explicit_arity ? p->token.type != TOKEN_RIGHT_PAREN : i < arity; ++i) {
        if (explicit_arity) {
            if (p->token.type == TOKEN_EOF || p->token.type == TOKEN_RIGHT_BRACKET)
                fail_at(p, p->token, "expected closing parenthesis on this line");
            if ((op == LC_RANDOM || op == LC_RERANDOM) && i == 1)
                fail_at(p, p->token, "too many inputs to parenthesized random primitive");
            if (i == MAX_PRIM_ARGS)
                fail_at(p, p->token, "too many inputs to parenthesized list reporter");
        }
        int input = expression(p, 1, depth + 1, op == LC_OUTPUT);
        *next = input;
        next = &p->program->nodes[input].next;
    }
    if (op == LC_Q8_MUL && i != arity)
        fail_at(p, token, "clq8mul expects two inputs");
    if ((op == LC_INI_FIELD || op == LC_INI_PUT) && i != arity)
        fail_at(p, token, "CrispLib INI reporter expects two inputs");
    if ((op == LC_BASE64_READ || op == LC_BASE64_PUT) && i != arity)
        fail_at(p, token, "CrispLib Base64 reporter expects two inputs");
    if ((op == LC_BASE64_ENCODE_READ || op == LC_BASE64_ENCODE_PUT) && i != arity)
        fail_at(p, token, "CrispLib Base64 encoder expects two inputs");
    if ((op == LC_JSON_FIELD || op == LC_JSON_PUT || op == LC_JSON_TOKENS) && i != arity)
        fail_at(p, token, "CrispLib JSON reporter expects two inputs");
    if (op == LC_HEX_COUNT && i != arity)
        fail_at(p, token, "clhexcount expects one input");
    if (op == LC_HEX_PAIR && i != arity)
        fail_at(p, token, "clhexpair expects two inputs");
    if (op == LC_PRNG_NEXT && i != arity)
        fail_at(p, token, "clprngnext expects one input");
    if ((op == LC_SORT_INDEX || op == LC_SORT_AFTER) && i != arity)
        fail_at(p, token, "wrong number of inputs for the sort reporter");
    if ((op == LC_SEARCH_MID || op == LC_SEARCH_STEP) && i != arity)
        fail_at(p, token, "wrong number of inputs for the search reporter");
    if ((op == LC_CRC16_HI || op == LC_CRC16_LO) && i != 3)
        fail_at(p, token, "CRC reporter needs three inputs");
    if (op == LC_RANDOM && i == 0)
        fail_at(p, token, "RANDOM needs one input");
    if (op == LC_IF || op == LC_IFELSE || op == LC_REPEAT) {
        if (p->token.type != TOKEN_LEFT_BRACKET)
            fail_at(p, p->token, "expected a literal instruction block");
        advance(p);
        node->body = statements(p, true, depth + 1);
        if (op == LC_IFELSE) {
            if (p->token.type != TOKEN_LEFT_BRACKET)
                fail_at(p, p->token, "expected a second literal instruction block");
            advance(p);
            node->else_body = statements(p, true, depth + 1);
        }
    }
    return index;
}

// In a data list every non-bracket token is a word, including numbers,
// operators, parentheses, and a leading quote or colon. Escape/bar syntax
// is outside this profile, so the original token bytes are the element value.
static int literal_list(Parser *p, unsigned depth)
{
    check_depth(p, depth);
    int index = add_node(p, p->token, LC_LIST);
    int *next = &p->program->nodes[index].first;
    // Stored procedures keep semicolon comments as single words in data lists.
    bool previous_comments = p->lexer.preserve_comments;
    lexer_set_preserve_comments(&p->lexer, p->proc >= 0);
    advance(p);  // opening bracket
    while (p->token.type != TOKEN_RIGHT_BRACKET) {
        int item;
        if (p->token.type == TOKEN_LEFT_BRACKET) {
            item = literal_list(p, depth + 1);
        } else {
            if (p->token.type == TOKEN_EOF)
                fail_at(p, p->token, "expected closing data-list bracket on this line");
            if (p->token.type == TOKEN_ERROR)
                fail_at(p, p->token, "unsupported data-list token");
            item = add_node(p, p->token, LC_WORD);
            copy_text(p, p->token, 0, false, p->program->nodes[item].text);
            advance(p);
        }
        *next = item;
        next = &p->program->nodes[item].next;
    }
    lexer_set_preserve_comments(&p->lexer, previous_comments);
    advance(p);
    return index;
}

static int infix(TokenType type, LcOp *op);

static int primary(Parser *p, unsigned depth, bool tail)
{
    check_depth(p, depth);
    Token token = p->token;
    if (token.type == TOKEN_WORD)
        return call(p, REPORTER, depth, tail);
    if (token.type == TOKEN_LEFT_BRACKET)
        return literal_list(p, depth);
    advance(p);
    if (token.type == TOKEN_LEFT_PAREN) {
        // A zero-input primitive followed by an infix operator starts a
        // grouped expression (B90). LIST and SENTENCE accept an explicit
        // number of inputs. Other explicit-arity primitives remain deferred.
        int inner = 0;
        if (p->token.type == TOKEN_WORD) {
            const Builtin *builtin = lookup(p->token);
            const Primitive *prim = primitive_find_n(p->token.start, p->token.length);
            LcOp op;
            if (builtin && (builtin->op == LC_MAKE_LIST || builtin->op == LC_SENTENCE ||
                            builtin->op == LC_RANDOM || builtin->op == LC_CRC16_HI ||
                            builtin->op == LC_CRC16_LO || builtin->op == LC_SEARCH_MID ||
                            builtin->op == LC_SEARCH_STEP || builtin->op == LC_SORT_INDEX ||
                            builtin->op == LC_SORT_AFTER || builtin->op == LC_PRNG_NEXT || builtin->op == LC_HEX_PAIR || builtin->op == LC_HEX_COUNT ||
                            builtin->op == LC_Q8_MUL ||
                            builtin->op == LC_INI_PUT || builtin->op == LC_INI_FIELD ||
                            builtin->op == LC_BASE64_PUT || builtin->op == LC_BASE64_READ ||
                            builtin->op == LC_BASE64_ENCODE_PUT || builtin->op == LC_BASE64_ENCODE_READ ||
                            builtin->op == LC_JSON_PUT || builtin->op == LC_JSON_TOKENS || builtin->op == LC_JSON_FIELD))
                inner = call(p, PAREN_REPORTER, depth + 1, false);
            else if (prim && (prim->default_args != 0 ||
                              !infix(lexer_peek_token(&p->lexer).type, &op)))
                fail_at(p, p->token, "parenthesized primitive calls are outside the compiler pilot");
        }
        if (!inner) inner = expression(p, 1, depth + 1, false);
        if (p->token.type != TOKEN_RIGHT_PAREN)
            fail_at(p, p->token, "expected closing parenthesis on this line");
        advance(p);
        return inner;
    }
    if (token.type == TOKEN_UNARY_MINUS || token.type == TOKEN_MINUS) {
        int index = add_node(p, token, LC_NEG);
        p->program->nodes[index].first = primary(p, depth + 1, false);
        return index;
    }
    if (token.type == TOKEN_COLON || token.type == TOKEN_QUOTED) {
        bool binding = token.type == TOKEN_COLON;
        int index = add_node(p, token, binding ? LC_VAR : LC_WORD);
        char *text = p->program->nodes[index].text;
        copy_text(p, token, 1, binding, text);
        return index;
    }
    if (token.type == TOKEN_NUMBER) {
        char text[64];
        if (token.length >= sizeof(text) || !is_number_string(token.start, token.length))
            fail_at(p, token, "unsupported numeric literal");
        memcpy(text, token.start, token.length);
        text[token.length] = '\0';
        const char *marker = strpbrk(text, "nN");
        float value = marker ? logo_n_number(text, marker + 1, text + token.length)
                             : strtof(text, NULL);
        if (!isfinite(value))
            fail_at(p, token, "expected a finite decimal literal");
        int index = add_node(p, token, LC_NUMBER);
        p->program->nodes[index].number = value;
        p->program->nodes[index].n_literal = marker != NULL;
        return index;
    }
    fail_at(p, token, "expected an expression in the compiler subset");
    return 0;
}

static int infix(TokenType type, LcOp *op)
{
    switch (type) {
    case TOKEN_LESS_THAN:    *op = LC_LT; return 1;
    case TOKEN_GREATER_THAN: *op = LC_GT; return 1;
    case TOKEN_EQUALS:       *op = LC_EQ; return 1;
    case TOKEN_PLUS:         *op = LC_ADD; return 2;
    case TOKEN_MINUS:        *op = LC_SUB; return 2;
    case TOKEN_MULTIPLY:     *op = LC_MUL; return 3;
    case TOKEN_DIVIDE:       *op = LC_DIV; return 3;
    default: return 0;
    }
}

static int expression(Parser *p, int min_precedence, unsigned depth, bool tail)
{
    int left = primary(p, depth, tail);
    LcOp op;
    int precedence;
    while ((precedence = infix(p->token.type, &op)) >= min_precedence) {
        Token token = p->token;
        int index = add_node(p, token, op);
        copy_text(p, token, 0, false, p->program->nodes[index].text);
        advance(p);
        int right = expression(p, precedence + 1, depth + 1, false);
        p->program->nodes[index].first = left;
        p->program->nodes[left].next = right;
        left = index;
    }
    return left;
}

static int statements(Parser *p, bool in_block, unsigned depth)
{
    check_depth(p, depth);
    int head = 0, *next = &head;
    while (p->token.type != TOKEN_EOF && p->token.type != TOKEN_RIGHT_BRACKET) {
        if (p->token.type == TOKEN_LEFT_PAREN) {
            advance(p);
            if (!keyword(p->token, "rerandom"))
                fail_at(p, p->token, "parenthesized command is outside the compiler pilot");
            *next = call(p, PAREN_COMMAND, depth, false);
            advance(p);  // call stopped at the closing parenthesis
        } else {
            if (p->token.type != TOKEN_WORD)
                fail_at(p, p->token, "expected a command in the compiler subset");
            *next = call(p, COMMAND, depth, false);
        }
        next = &p->program->nodes[*next].next;
    }
    if (in_block) {
        if (p->token.type != TOKEN_RIGHT_BRACKET)
            fail_at(p, p->token, "expected closing bracket on this line");
        advance(p);
    } else if (p->token.type != TOKEN_EOF) {
        fail_at(p, p->token, "unexpected closing bracket");
    }
    return head;
}

static void declare_proc(Parser *p)
{
    advance(p);  // TO
    Token name = p->token;
    if (name.type != TOKEN_WORD)
        fail_at(p, name, "expected a procedure name after TO");
    if (p->program->proc_count >= LC_MAX_PROCS)
        fail_at(p, name, "compiler procedure limit exceeded");
    LcProc *proc = &p->program->procs[p->program->proc_count];
    copy_text(p, name, 0, true, proc->name);
    if (primitive_find(proc->name) || keyword(name, "to") || keyword(name, "end"))
        fail_at(p, name, "reserved procedure name");
    if (find_proc(p->program, proc->name) >= 0)
        fail_at(p, name, "duplicate procedure definition");
    p->program->proc_count++;
    SourcePosition where = position(p, name);
    proc->line = where.line;
    proc->column = where.column;
    advance(p);
    while (p->token.type != TOKEN_EOF) {
        if (p->token.type != TOKEN_COLON)
            fail_at(p, p->token, "TO line accepts only required :inputs");
        if (proc->arity == LC_MAX_PARAMS)
            fail_at(p, p->token, "compiler procedure input limit exceeded");
        copy_text(p, p->token, 1, true, proc->params[proc->arity]);
        for (int i = 0; i < proc->arity; ++i)
            if (strcmp(proc->params[i], proc->params[proc->arity]) == 0)
                fail_at(p, p->token, "duplicate procedure input");
        proc->arity++;
        advance(p);
    }
}

// Read one logical record for either pass. Use the production lexer so that
// comments, quoted words and escapes have the same bracket boundaries in
// declaration discovery and in code generation. Keep physical newlines for
// lexer whitespace and diagnostics, including on CRLF input.
static size_t read_record(Parser *p, const char **source, unsigned *lines, size_t *procedure_bytes)
{
    size_t used = 0;
    unsigned depth = 0;
    Token open = {0};
    do {
        const char *start = *source;
        const char *end = strchr(start, '\n');
        size_t raw_length = end ? (size_t)(end - start) : strlen(start);
        size_t length = raw_length;
        if (length && start[length - 1] == '\r') length--;
        unsigned row = p->line + *lines;
        ++*lines;
        if (length >= REPL_MAX_LINE_LENGTH) {
            fprintf(p->errors, "%s:%u:%u: source line exceeds native file limit\n",
                    p->filename, row, (unsigned)REPL_MAX_LINE_LENGTH);
            longjmp(p->failed, 1);
        }
        if (used + length + 1 > sizeof p->buffer) {
            fprintf(p->errors, "%s:%u:1: procedure exceeds native file limit\n", p->filename, row);
            longjmp(p->failed, 1);
        }
        char *line = p->buffer + used;
        memcpy(line, start, length);
        line[length] = '\0';
        used += length;
        *source = end ? end + 1 : start + raw_length;
        if (p->proc < 0) break;
        Lexer lexer;
        lexer_init(&lexer, line);
        Token first = lexer_next_token(&lexer);
        bool terminator = *lines == 1 && keyword(first, "end");
        for (Token t = first; t.type != TOKEN_EOF; t = lexer_next_token(&lexer)) {
            if (t.type == TOKEN_LEFT_BRACKET) {
                if (depth++ == 0) open = t;
            } else if (t.type == TOKEN_RIGHT_BRACKET && depth) {
                depth--;
            }
        }
        // The file host reserves one newline and "end" plus NUL even
        // when checking the terminator itself. Empty lines inside an
        // open bracket occupy a byte; empty body records occupy none.
        size_t stored = terminator ? 0 : length;
        if (*procedure_bytes + stored + 5 > REPL_MAX_PROC_BUFFER) {
            fprintf(p->errors, "%s:%u:1: procedure exceeds native file limit\n", p->filename, row);
            longjmp(p->failed, 1);
        }
        if (stored || depth) *procedure_bytes += stored + 1;
        if (depth) {
            if (!**source) fail_at(p, open, "unclosed bracket in procedure");
            p->buffer[used++] = '\n';
        }
    } while (depth);
    return used;
}

static void scan(Parser *p, const char *source, bool declarations)
{
    p->proc = -1;
    int next_proc = 0;
    int *next = &p->program->main_body;
    bool main_started = false;
    size_t procedure_bytes = 0;
    p->line = 1;
    while (*source) {
        unsigned lines = 0;
        size_t length = read_record(p, &source, &lines, &procedure_bytes);
        lexer_init(&p->lexer, p->buffer);
        advance(p);
        if (keyword(p->token, "to")) {
            if (p->proc >= 0 || main_started)
                fail_at(p, p->token, "expected TO before executable code and outside a procedure");
            if (declarations)
                declare_proc(p);
            p->proc = next_proc++;
            next = &p->program->procs[p->proc].body;
            procedure_bytes = length + 1;  // TO title and newline
        } else if (keyword(p->token, "end")) {
            if (p->proc < 0)
                fail_at(p, p->token, "END outside a procedure");
            advance(p);
            if (p->token.type != TOKEN_EOF)
                fail_at(p, p->token, "expected END on a separate line");
            p->proc = -1;
            next = &p->program->main_body;
        } else if (p->token.type != TOKEN_EOF) {
            if (p->proc < 0)
                main_started = true;
            if (!declarations) {
                *next = statements(p, false, 0);
                while (*next)
                    next = &p->program->nodes[*next].next;
            }
        }
        if (!*source) break;
        p->line += lines;
    }
    if (p->proc >= 0)
        fail_at(p, p->token, "missing END");
}

// The parser iterates a left-associative infix chain; its resulting tree can
// be deeper than the parser stack. Bound both before giving the tree to a
// recursive emitter.
static void validate_tree(Parser *p, int id, unsigned depth, int proc, bool tail_list)
{
    while (id) {
        const LcNode *n = &p->program->nodes[id];
        const char *error = NULL;
        bool last = tail_list && !n->next;
        if (depth > LC_MAX_DEPTH) {
            error = "compiler nesting limit exceeded";
        } else if (last && n->op == LC_CALL && n->proc == proc) {
            error = "self-call in command tail position is outside the compiler pilot";
        } else {
            validate_tree(p, n->first, depth + 1, proc, false);
            // Either branch of a final conditional inherits command tail position.
            bool branch_tail = last && (n->op == LC_IF || n->op == LC_IFELSE);
            validate_tree(p, n->body, depth + 1, proc, branch_tail);
            validate_tree(p, n->else_body, depth + 1, proc, branch_tail);
        }
        if (error) {
            fprintf(p->errors, "%s:%u:%u: %s\n", p->filename, n->line, n->column, error);
            longjmp(p->failed, 1);
        }
        id = n->next;
    }
}

bool lc_parse(LcProgram *program, const char *source, const char *filename, FILE *errors)
{
    Parser p = {.program = program, .filename = filename, .errors = errors};
    if (setjmp(p.failed))
        return false;
    primitives_init();
    scan(&p, source, true);
    scan(&p, source, false);
    validate_tree(&p, program->main_body, 0, -1, false);
    for (int i = 0; i < program->proc_count; ++i)
        validate_tree(&p, program->procs[i].body, 0, i, true);
    return true;
}
