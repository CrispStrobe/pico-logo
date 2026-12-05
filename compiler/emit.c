// Copyright 2026 Pico Logo fork contributors. See LICENSE (MIT).
#include "compiler.h"
#include "embedded_runtime.h"
#include "core/eval_ops.h"

#include <math.h>
#include <stdarg.h>
#include <string.h>

typedef struct {
    FILE *out;
    const LcProgram *program;
    unsigned indent;
    bool uses_heap;
    bool uses_forever;
} Emitter;

static void indent(Emitter *e)
{
    for (unsigned i = 0; i < e->indent; i++) fputs("    ", e->out);
}

static void line(Emitter *e, const char *format, ...)
{
    indent(e);
    va_list ap;
    va_start(ap, format);
    vfprintf(e->out, format, ap);
    va_end(ap);
    fputc('\n', e->out);
}

// Encode source bytes independently of the C source character set. Three-digit
// octal escapes cannot absorb a following digit. Escape '?' to avoid trigraphs.
void string_literal(FILE *out, const char *text)
{
    fputc('"', out);
    for (const unsigned char *p = (const unsigned char *)text; *p; p++) {
        if (*p == '"' || *p == '\\' || *p == '?') fputc('\\', out);
        if (*p >= 32 && *p < 127) fputc(*p, out);
        else fprintf(out, "\\%03o", (unsigned)*p);
    }
    fputc('"', out);
}

// C99 permits different exact spellings for %a. Emit only the hexadecimal
// digits needed by the binary32 significand, including for subnormal inputs.
static void number_literal(FILE *out, float number)
{
    if (signbit(number)) fputc('-', out);
    if (!isfinite(number)) {
        fputs(isnan(number) ? "NAN" : "INFINITY", out);
        return;
    }
    if (number == 0.0f) {
        fputs("0x0p+0f", out);
        return;
    }
    int exponent;
    float fraction = frexpf(fabsf(number), &exponent) * 2.0f - 1.0f;
    fputs("0x1", out);
    if (fraction != 0.0f) fputc('.', out);
    while (fraction != 0.0f) {
        fraction *= 16.0f;
        unsigned digit = (unsigned)fraction;
        fputc("0123456789abcdef"[digit], out);
        fraction -= (float)digit;
    }
    fprintf(out, "p%+df", exponent - 1);
}

static void location(Emitter *e, const LcNode *node)
{
    line(e, "lg_at(run, frame, %u, %u);", node->line, node->column);
}

static void repeat_value(Emitter *e, int loop)
{
    if (!loop) fputs("repcount", e->out);
    else if (e->program->nodes[loop].op == LC_FOREVER) fprintf(e->out, "iteration%d", loop);
    else fprintf(e->out, "iteration%d + 1", loop);
}

static bool is_numeric_op(LcOp op)
{
    return op == LC_ADD || op == LC_SUB || op == LC_MUL || op == LC_DIV ||
           op == LC_LT || op == LC_GT || op == LC_NEG;
}

static const char *operator_text(const LcNode *node)
{
    if (*node->text) return node->text;
    switch (node->op) {
    case LC_ADD: return "+";
    case LC_SUB: case LC_NEG: return "-";
    case LC_MUL: return "*";
    case LC_DIV: return "/";
    case LC_LT: return "<";
    case LC_GT: return ">";
    default: return "=";
    }
}

// Build each literal's immutable subarrays before the array that refers to
// them. Static block scope keeps symbols local and gives returned lists the
// lifetime of the program, including lists retained by a caller or global.
static void list_reference(Emitter *e, int id)
{
    if (e->program->nodes[id].first) fprintf(e->out, "items%d", id);
    else fputs("lg_nil", e->out);
}

static void list_literal(Emitter *e, int id)
{
    int first = e->program->nodes[id].first;
    if (!first) return;
    for (int child = first; child; child = e->program->nodes[child].next)
        if (e->program->nodes[child].op == LC_LIST) list_literal(e, child);
    line(e, "static const LgValue items%d[] = {", id);
    e->indent++;
    for (int child = first; child; child = e->program->nodes[child].next) {
        const LcNode *item = &e->program->nodes[child];
        indent(e);
        if (item->op == LC_LIST) {
            fputs("{ .kind = LG_LIST, .as = { .list = ", e->out);
            list_reference(e, child);
        } else {
            fputs("{ .kind = LG_WORD, .as = { .word = ", e->out);
            string_literal(e->out, item->text);
        }
        fputs(" } },\n", e->out);
    }
    line(e, "{ .kind = LG_NO_OUTPUT }");
    e->indent--;
    line(e, "};");
}

static void begin_staged_inputs(Emitter *e, const LcNode *n)
{
    // Stored procedures stage explicit-arity primitive operands in a shared
    // spill area. The slot stays occupied even across calls to other procedures.
    if (n->stages_inputs) {
        location(e, n);
        line(e, "if (run->staged_call_depth >= %d) lg_fail(run, \"Too many nested operations\");",
             MAX_PRIM_ARG_SPILL_CALLS);
        line(e, "run->staged_call_depth++;");
    }
}

// A child is always evaluated into its own temporary before its sibling.
// The generated C therefore has no dependency on C argument evaluation order.
static void expression(Emitter *e, int id, int loop, bool needs_value)
{
    const LcNode *n = &e->program->nodes[id];
    begin_staged_inputs(e, n);
    if (n->op == LC_LIST) {
        list_literal(e, id);
    } else {
        for (int a = n->first; a; a = e->program->nodes[a].next)
            expression(e, a, loop, true);
    }

    int a = n->first, b = e->program->nodes[a].next;
    if (n->op == LC_CRC8_UPDATE || n->op == LC_BASE64_READ || n->op == LC_BASE64_PUT || n->op == LC_Q8_MUL || n->op == LC_INI_FIELD || n->op == LC_INI_PUT || n->op == LC_JSON_FIELD || n->op == LC_JSON_PUT || n->op == LC_JSON_TOKENS || n->op == LC_HEX_COUNT || n->op == LC_HEX_PAIR || n->op == LC_PRNG_NEXT || n->op == LC_SORT_INDEX || n->op == LC_SORT_AFTER || n->op == LC_SEARCH_MID || n->op == LC_SEARCH_STEP || n->op == LC_CRC16_HI || n->op == LC_CRC16_LO || n->op == LC_VAR || n->op == LC_CALL || n->op == LC_EMPTY_P ||
        n->op == LC_COUNT || n->op == LC_ITEM || n->op == LC_NUMBER_P ||
        n->op == LC_MAKE_LIST || n->op == LC_SENTENCE ||
        n->op == LC_RANDOM || n->op == LC_READWORD || n->op == LC_LOWERCASE || n->op == LC_NOT || n->op == LC_MEMBER_P ||
        n->op == LC_EQ || n->op == LC_NE || is_numeric_op(n->op))
        location(e, n);
    if (n->op == LC_CALL) line(e, "lg_poll(run);");
    if (n->op == LC_REPCOUNT && e->uses_forever &&
        (!loop || e->program->nodes[loop].op == LC_FOREVER)) {
        location(e, n);
        indent(e);
        fputs("if (", e->out);
        repeat_value(e, loop);
        fputs(" == 0) lg_fail(run, \"REPCOUNT outside compiled integer range\");\n", e->out);
    }
    if (is_numeric_op(n->op)) {
        for (int child = a; child; child = e->program->nodes[child].next) {
            indent(e);
            fprintf(e->out, "float number%d = lg_numeric(run, ", child);
            if (n->op == LC_NEG) fputs("NULL", e->out);
            else string_literal(e->out, operator_text(n));
            fprintf(e->out, ", value%d);\n", child);
        }
    }

    indent(e);
    fprintf(e->out, "LgValue value%d = ", id);
    switch (n->op) {
    case LC_NUMBER:
        fputs("lg_num(", e->out);
        number_literal(e->out, n->number);
        fputc(')', e->out);
        break;
    case LC_WORD:
        fputs("lg_word(", e->out);
        string_literal(e->out, n->text);
        fputc(')', e->out);
        break;
    case LC_LIST:
        fputs("lg_list(", e->out);
        list_reference(e, id);
        fputc(')', e->out);
        break;
    case LC_MAKE_LIST: case LC_SENTENCE: {
        int count = 0;
        for (int arg = a; arg; arg = e->program->nodes[arg].next) count++;
        fprintf(e->out, "lg_build_list(run, %s, %d, ",
                n->op == LC_SENTENCE ? "true" : "false", count);
        if (a) {
            fputs("(const LgValue[]){ ", e->out);
            for (int arg = a; arg; arg = e->program->nodes[arg].next)
                fprintf(e->out, "%svalue%d", arg == a ? "" : ", ", arg);
            fputs(" })", e->out);
        } else {
            fputs("NULL)", e->out);
        }
        break;
    }
    case LC_VAR:
        fputs("lg_get(run, frame, ", e->out);
        string_literal(e->out, n->text);
        fputc(')', e->out);
        break;
    case LC_REPCOUNT:
        fputs("lg_num((float)(", e->out);
        repeat_value(e, loop);
        fputs("))", e->out);
        break;
    case LC_CALL:
        fprintf(e->out, "procedure%d(run, frame, ", n->proc);
        repeat_value(e, loop);
        for (int arg = a; arg; arg = e->program->nodes[arg].next)
            fprintf(e->out, ", value%d", arg);
        fputc(')', e->out);
        break;
    case LC_ADD:
        // SUM folds from +0.0f. Its result for two negative zeros differs
        // from the infix addition of those same two inputs.
        if (strcmp(n->text, "sum") == 0)
            fprintf(e->out, "lg_num((0.0f + number%d) + number%d)", a, b);
        else
            fprintf(e->out, "lg_num(number%d + number%d)", a, b);
        break;
    case LC_SUB: fprintf(e->out, "lg_num(number%d - number%d)", a, b); break;
    case LC_MUL: fprintf(e->out, "lg_num(number%d * number%d)", a, b); break;
    case LC_DIV: fprintf(e->out, "lg_divide(run, number%d, number%d)", a, b); break;
    case LC_NEG: fprintf(e->out, "lg_num(-number%d)", a); break;
    case LC_LT: fprintf(e->out, "lg_bool(number%d < number%d)", a, b); break;
    case LC_GT: fprintf(e->out, "lg_bool(number%d > number%d)", a, b); break;
    case LC_EQ: case LC_NE:
        fprintf(e->out, "lg_bool(%slg_equal(run, value%d, value%d))", n->op == LC_NE ? "!" : "", a, b);
        break;
    case LC_EMPTY_P: case LC_COUNT:
        fputs(n->op == LC_EMPTY_P ? "lg_bool(lg_empty_p(run, " : "lg_num((float)lg_length(run, ", e->out);
        string_literal(e->out, n->text);
        fprintf(e->out, ", value%d))", a);
        break;
    case LC_CRC8_UPDATE:
        fprintf(e->out, "lg_num((float)crisp_crc8_update(cl_logo_crc8_byte(lg_numeric(run, \"crispcrc8\", value%d)), "
                        "cl_logo_crc8_byte(lg_numeric(run, \"crispcrc8\", value%d))))", a, b);
        break;
    case LC_Q8_MUL:
        fprintf(e->out, "lg_num((float)cl_logo_q8_mul(run, value%d, value%d))", a, b);
        break;
    case LC_INI_FIELD: case LC_INI_PUT: {
        const char *op = n->op == LC_INI_PUT ? "cliniput" : "clinifield";
        fprintf(e->out, "lg_num((float)%s(cl_logo_ini_integer(lg_numeric(run, \"%s\", value%d)), "
                        "cl_logo_ini_integer(lg_numeric(run, \"%s\", value%d))))",
                n->op == LC_INI_PUT ? "cl_front_ini_put" : "cl_front_ini_field", op, a, op, b);
        break;
    }
    case LC_BASE64_READ: case LC_BASE64_PUT: {
        const char *op = n->op == LC_BASE64_PUT ? "clb64put" : "clb64read";
        fprintf(e->out, "lg_num((float)%s(cl_logo_base64_integer(lg_numeric(run, \"%s\", value%d)), "
                        "cl_logo_base64_integer(lg_numeric(run, \"%s\", value%d))))",
                n->op == LC_BASE64_PUT ? "cl_front_base64_put" : "cl_front_base64_read", op, a, op, b);
        break;
    }
    case LC_JSON_FIELD: case LC_JSON_PUT: case LC_JSON_TOKENS: {
        const char *op = n->op == LC_JSON_PUT ? "cljsonput" : n->op == LC_JSON_FIELD ? "cljsonfield" : "cljsontokens";
        fprintf(e->out, "lg_num((float)%s(cl_logo_json_integer(lg_numeric(run, \"%s\", value%d)), "
                        "cl_logo_json_integer(lg_numeric(run, \"%s\", value%d))))",
                n->op == LC_JSON_PUT ? "cl_front_json_put" :
                n->op == LC_JSON_FIELD ? "cl_front_json_field" : "cl_front_json_tokens", op, a, op, b);
        break;
    }
    case LC_HEX_COUNT:
        fprintf(e->out, "lg_num((float)cl_logo_hex_count(lg_numeric(run, \"clhexcount\", value%d)))", a);
        break;
    case LC_HEX_PAIR:
        fprintf(e->out, "lg_num((float)cl_logo_hex_pair(lg_numeric(run, \"clhexpair\", value%d), "
                        "lg_numeric(run, \"clhexpair\", value%d)))", a, b);
        break;
    case LC_PRNG_NEXT:
        fprintf(e->out, "lg_num((float)cl_logo_prng_number(lg_numeric(run, \"clprngnext\", value%d)))", a);
        break;
    case LC_SORT_INDEX: case LC_SORT_AFTER:
        fputs("cl_logo_sort_call(run, (const LgValue[]){", e->out);
        for (int input = a; input; input = e->program->nodes[input].next)
            fprintf(e->out, "%svalue%d", input == a ? "" : ", ", input);
        fprintf(e->out, "}, %d)", n->op == LC_SORT_INDEX ? 1 : 4);
        break;
    case LC_SEARCH_MID: case LC_SEARCH_STEP:
        fputs("cl_logo_search_call(run, (const LgValue[]){", e->out);
        for (int input = a; input; input = e->program->nodes[input].next)
            fprintf(e->out, "%svalue%d", input == a ? "" : ", ", input);
        fprintf(e->out, "}, %d)", n->op == LC_SEARCH_MID ? 2 : 6);
        break;
    case LC_CRC16_HI: case LC_CRC16_LO:
        fprintf(e->out, "cl_logo_report(run, value%d, value%d, value%d, %d)",
                a, b, e->program->nodes[b].next, n->op == LC_CRC16_HI);
        break;
    case LC_ITEM:
        fputs("lg_item(run, ", e->out);
        string_literal(e->out, n->text);
        fprintf(e->out, ", value%d, value%d)", a, b);
        break;
    case LC_RANDOM:
        fputs("lg_random(run, ", e->out);
        string_literal(e->out, n->text);
        fprintf(e->out, ", value%d)", a);
        break;
    case LC_READWORD: fputs("lg_readword(run)", e->out); break;
    case LC_LOWERCASE: case LC_NOT: case LC_MEMBER_P:
        if (n->op == LC_LOWERCASE) fputs("lg_lowercase(run, ", e->out);
        else if (n->op == LC_NOT) fputs("lg_bool(!lg_truth(run, ", e->out);
        else fputs("lg_bool(lg_member_p(run, ", e->out);
        string_literal(e->out, n->text);
        fprintf(e->out, ", value%d", a);
        if (n->op == LC_MEMBER_P) fprintf(e->out, ", value%d", b);
        fputs(n->op == LC_LOWERCASE ? ")" : "))", e->out);
        break;
    case LC_LIST_P: fprintf(e->out, "lg_bool(value%d.kind == LG_LIST)", a); break;
    case LC_WORD_P:
        fprintf(e->out, "lg_bool(value%d.kind == LG_WORD || value%d.kind == LG_NUMBER)", a, a);
        break;
    case LC_NUMBER_P: fprintf(e->out, "lg_bool(lg_number_p(run, value%d))", a); break;
    default: break;  // only expression operations reach this emitter
    }
    fputs(";\n", e->out);
    if (n->stages_inputs) line(e, "run->staged_call_depth--;");
    if (n->op == LC_CALL) {
        // Calls can report a value on one path and STOP on another.
        location(e, n);
        if (needs_value) {
            indent(e);
            fprintf(e->out, "if (value%d.kind == LG_NO_OUTPUT) lg_fail(run, \"%%s didn't output\", ", id);
            string_literal(e->out, e->program->procs[n->proc].name);
            fputs(");\n", e->out);
        }
    }
}

static void statements(Emitter *e, int first, int loop)
{
    for (int id = first; id; id = e->program->nodes[id].next) {
        const LcNode *n = &e->program->nodes[id];
        int a = n->first;
        // Each Logo statement has its own C temporaries and lifetime.
        line(e, "{");
        e->indent++;
        if (e->uses_heap) line(e, "lg_list_checkpoint(run, frame, list_floor);");
        if (n->op == LC_CALL) {
            expression(e, id, loop, false);
            line(e, "lg_unused(run, value%d);", id);
        } else {
            begin_staged_inputs(e, n);
            if (a) expression(e, a, loop, true);
            if (n->stages_inputs) line(e, "run->staged_call_depth--;");
            location(e, n);
            switch (n->op) {
            case LC_RERANDOM:
                indent(e);
                fputs("lg_rerandom(run, ", e->out);
                string_literal(e->out, n->text);
                if (a) fprintf(e->out, ", value%d);\n", a);
                else fputs(", lg_num(0.0f));\n", e->out);
                break;
            case LC_PRINT: line(e, "lg_print(run, value%d);", a); break;
            case LC_LOCALMAKE:
                indent(e);
                fputs("lg_declare(run, frame, ", e->out);
                string_literal(e->out, n->text);
                fprintf(e->out, ")->value = value%d;\n", a);
                break;
            case LC_LOCAL: case LC_MAKE:
                indent(e);
                fputs(n->op == LC_LOCAL ? "lg_declare(run, frame, " : "lg_make(run, frame, ", e->out);
                string_literal(e->out, n->text);
                if (n->op == LC_MAKE) fprintf(e->out, ", value%d", a);
                fputs(");\n", e->out);
                break;
            case LC_FORWARD: case LC_BACK: case LC_RIGHT: case LC_LEFT: {
                bool move = n->op == LC_FORWARD || n->op == LC_BACK;
                bool negative = n->op == LC_BACK || n->op == LC_LEFT;
                indent(e);
                fprintf(e->out, "%s(run, %slg_numeric(run, ", move ? "lg_move" : "lg_turn",
                        negative ? "-" : "");
                string_literal(e->out, n->text);
                fprintf(e->out, ", value%d));\n", a);
                break;
            }
            case LC_SETPOS: case LC_SETPC: case LC_SETBG:
                indent(e);
                fputs(n->op == LC_SETPOS ? "lg_setpos(run, " : "lg_colour(run, ", e->out);
                string_literal(e->out, n->text);
                if (n->op == LC_SETPOS) fprintf(e->out, ", value%d);\n", a);
                else fprintf(e->out, ", value%d, %s);\n", a, n->op == LC_SETBG ? "true" : "false");
                break;
            case LC_FULLSCREEN: line(e, "lg_mode(run, LOGO_FULLSCREEN);"); break;
            case LC_WINDOW: line(e, "lg_mode(run, LOGO_WINDOW);"); break;
            case LC_WRAP: line(e, "lg_mode(run, LOGO_WRAP);"); break;
            case LC_PENDOWN: line(e, "lg_pen(run, true);"); break;
            case LC_PENUP: line(e, "lg_pen(run, false);"); break;
            case LC_CLEARSCREEN: line(e, "lg_clearscreen(run);"); break;
            case LC_HIDETURTLE: line(e, "lg_visible(run, false);"); break;
            case LC_SHOWTURTLE: line(e, "lg_visible(run, true);"); break;
            case LC_STOP: line(e, "return lg_none();"); break;
            case LC_OUTPUT: line(e, "return value%d;", a); break;
            case LC_IF: case LC_IFELSE:
                indent(e);
                fputs("if (lg_truth(run, ", e->out);
                string_literal(e->out, n->text);
                fprintf(e->out, ", value%d)) {\n", a);
                e->indent++;
                statements(e, n->body, loop);
                e->indent--;
                if (n->op == LC_IFELSE) {
                    line(e, "} else {");
                    e->indent++;
                    statements(e, n->else_body, loop);
                    e->indent--;
                }
                line(e, "}");
                break;
            case LC_REPEAT: case LC_FOREVER:
                if (n->op == LC_REPEAT) {
                    line(e, "int count%d = lg_count(run, value%d);", id, a);
                    line(e, "for (int iteration%d = 0; iteration%d < count%d; iteration%d++) {",
                         id, id, id, id);
                } else {
                    // Zero marks exhaustion. Calls can inherit it; only a REPCOUNT read fails.
                    line(e, "for (int iteration%d = 1; ; iteration%d ="
                            " iteration%d > 0 && iteration%d < INT_MAX ? iteration%d + 1 : 0) {",
                         id, id, id, id, id);
                }
                e->indent++;
                location(e, n);
                line(e, "lg_poll(run);");
                statements(e, n->body, id);
                e->indent--;
                line(e, "}");
                break;
            default: break;
            }
        }
        e->indent--;
        line(e, "}");
    }
}

static int local_count(const LcProgram *program, int first)
{
    int count = 0;
    for (int id = first; id; id = program->nodes[id].next) {
        const LcNode *n = &program->nodes[id];
        if (n->op == LC_LOCAL || n->op == LC_LOCALMAKE) count++;
        if (n->body) count += local_count(program, n->body);
        if (n->else_body) count += local_count(program, n->else_body);
    }
    return count;
}

static void signature(Emitter *e, int proc)
{
    const LcProc *p = &e->program->procs[proc];
    fprintf(e->out, "LG_INLINE LgValue procedure%d(LgRun *run, LgFrame *caller, int repcount", proc);
    for (int i = 0; i < p->arity; i++) fprintf(e->out, ", LgValue arg%d", i);
    fputc(')', e->out);
}

static void procedure(Emitter *e, int index)
{
    const LcProc *p = &e->program->procs[index];
    int cells = p->arity + local_count(e->program, p->body);
    signature(e, index);
    fputs("\n{\n", e->out);
    e->indent = 1;
    line(e, "if (caller->depth >= LG_MAX_FRAMES) lg_fail(run, \"Too many nested operations\");");
    if (cells) {
        line(e, "LgBinding slots[%d < LG_MAX_LOCALS ? %d : LG_MAX_LOCALS];", cells, cells);
        indent(e);
        fputs("LgFrame activation = { caller, slots, 0, sizeof slots / sizeof slots[0], ", e->out);
    } else {
        indent(e);
        fputs("LgFrame activation = { caller, NULL, 0, 0, ", e->out);
    }
    fputs("caller->depth + 1, ", e->out);
    string_literal(e->out, p->name);
    fprintf(e->out, ", %d };\n", p->arity);
    line(e, "LgFrame *frame = &activation;");
    line(e, "(void)frame;");
    line(e, "(void)repcount;");
    if (e->uses_heap && p->body)
        line(e, "LgHeapBlock *const list_floor = run->heap;");
    for (int i = 0; i < p->arity; i++) {
        indent(e);
        fputs("lg_local(run, frame, ", e->out);
        string_literal(e->out, p->params[i]);
        fprintf(e->out, ")->value = arg%d;\n", i);
    }
    statements(e, p->body, 0);
    line(e, "return lg_none();");
    fputs("}\n\n", e->out);
}

bool lc_emit(FILE *out, const LcProgram *program, const char *filename)
{
    Emitter e = { .out = out, .program = program };
    bool lists = false, empty_list = false, readword = false;
    bool seeded_random = false, stages_inputs = false, crc16 = false, search = false, sort = false, prng = false, hex = false, json = false, ini = false, base64 = false, q8 = false, crc8 = false;
    for (int i = 1; i <= program->node_count; i++) {
        LcOp op = program->nodes[i].op;
        if (op == LC_FOREVER) e.uses_forever = true;
        if (op == LC_LIST) {
            lists = true;
            if (!program->nodes[i].first) empty_list = true;
        }
        if (op == LC_CRC8_UPDATE) crc8 = true;
        if (op == LC_Q8_MUL) q8 = true;
        if (op == LC_INI_FIELD || op == LC_INI_PUT) ini = true;
        if (op == LC_BASE64_READ || op == LC_BASE64_PUT) base64 = true;
        if (op == LC_JSON_FIELD || op == LC_JSON_PUT || op == LC_JSON_TOKENS) json = true;
        if (op == LC_HEX_PAIR || op == LC_HEX_COUNT) hex = true;
        if (op == LC_PRNG_NEXT) prng = true;
        if (op == LC_SORT_INDEX || op == LC_SORT_AFTER) sort = true;
        if (op == LC_SEARCH_MID || op == LC_SEARCH_STEP) search = true;
        if (op == LC_CRC16_HI || op == LC_CRC16_LO) crc16 = true;
        if (op == LC_READWORD) readword = true;
        if (op == LC_RERANDOM) seeded_random = true;
        if (program->nodes[i].stages_inputs) stages_inputs = true;
        if (op == LC_MAKE_LIST || op == LC_SENTENCE || op == LC_READWORD || op == LC_LOWERCASE)
            e.uses_heap = true;
    }
    if (lists || e.uses_heap) fputs("#define LOGO_LITERAL_LISTS 1\n", out);
    if (e.uses_heap) fputs("#define LOGO_COMPUTED_LISTS 1\n", out);
    if (readword) fputs("#define LOGO_READWORD 1\n", out);
    if (stages_inputs) fputs("#define LOGO_STAGED_CALLS 1\n", out);
    if (seeded_random) {
        if (fwrite(lc_pcg_runtime, 1, sizeof lc_pcg_runtime, out) != sizeof lc_pcg_runtime) return false;
    }
    if (fwrite(lc_runtime, 1, sizeof lc_runtime, out) != sizeof lc_runtime) return false;
    if (crc8) fputs("\n#include \"bindings/logo/crc8-number.h\"\n", out);
    if (q8) fputs("\n#include \"bindings/logo/q8-rich.h\"\n", out);
    if (ini) fputs("\n#include \"bindings/logo/ini-number.h\"\n", out);
    if (base64) fputs("\n#include \"bindings/logo/base64-number.h\"\n", out);
    if (json) fputs("\n#include \"bindings/logo/json-number.h\"\n", out);
    if (hex) fputs("\n#include \"bindings/logo/hex-number.h\"\n", out);
    if (prng) fputs("\n#include \"bindings/logo/prng-number.h\"\n", out);
    if (sort) fputs("\n#include \"bindings/logo/sort-rich.h\"\n", out);
    if (search) fputs("\n#include \"bindings/logo/search-rich.h\"\n", out);
    if (crc16) fputs("\n#include \"bindings/logo/rich.h\"\n", out);
    if (empty_list) fputs("\nstatic const LgValue lg_nil[] = { { .kind = LG_NO_OUTPUT } };\n", out);
    fputs("\n/* Logo program */\n", out);
    for (int i = 0; i < program->proc_count; i++) {
        signature(&e, i);
        fputs(";\n", out);
    }
    fputc('\n', out);
    for (int i = 0; i < program->proc_count; i++) procedure(&e, i);

    fputs("int logo_run(const LogoHost *host)\n{\n", out);
    e.indent = 1;
    line(&e, "if (!host) return 1;");
    indent(&e);
    fputs("LgRun state = { .host = host, .file = ", out);
    string_literal(out, filename);
    fputs(", .line = 1, .column = 1, .pen_down = true, .visible = true, .pen_colour = 254, .bg_colour = 255 };\n", out);
    line(&e, "LgRun *run = &state;");
    // Every global cell originates at a literal MAKE or LOCAL site. The
    // static site count bounds the workspace even across repeated calls.
    int global_sites = 0;
    for (int i = 1; i <= program->node_count; i++) {
        LcOp op = program->nodes[i].op;
        if (op == LC_MAKE || op == LC_LOCAL || op == LC_LOCALMAKE) global_sites++;
    }
    if (global_sites) {
        line(&e, "LgBinding globals[%d < LG_MAX_GLOBALS ? %d : LG_MAX_GLOBALS];",
             global_sites, global_sites);
        line(&e, "LgFrame root = { NULL, globals, 0, sizeof globals / sizeof globals[0], 0, NULL, 0 };");
    } else {
        line(&e, "LgFrame root = { NULL, NULL, 0, 0, 0, NULL, 0 };");
    }
    line(&e, "LgFrame *frame = &root;");
    line(&e, "const int repcount = -1;");
    line(&e, "(void)frame;");
    line(&e, "(void)repcount;");
    if (e.uses_heap && program->main_body)
        line(&e, "LgHeapBlock *const list_floor = NULL;");
    line(&e, "switch (setjmp(run->escape)) { case 1: return 1; case 2: return 2; }");
    line(&e, "lg_poll(run);");
    statements(&e, program->main_body, 0);
    if (e.uses_heap) line(&e, "lg_heap_clear(run);");
    line(&e, "return 0;");
    fputs("}\n", out);
    return !ferror(out);
}
