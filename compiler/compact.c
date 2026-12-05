// Copyright 2026 Pico Logo fork contributors. See LICENSE (MIT).
#include "compiler.h"
#include "embedded_compact_runtime.h"

#include <stdarg.h>

typedef struct {
    FILE *out;
    const LcProgram *program;
    unsigned indent;
} CompactEmitter;

static char binary_operator(LcOp op)
{
    switch (op) {
    case LC_ADD: return '+';
    case LC_SUB: return '-';
    case LC_MUL: return '*';
    case LC_DIV: return '/';
    case LC_LT: return '<';
    case LC_GT: return '>';
    case LC_EQ: return '=';
    case LC_NE: return '!';
    default: return '\0';
    }
}

// Visit the entire source, including procedures which are never called.
static bool validate(const LcProgram *program, const char *filename, FILE *errors, bool q8)
{
    for (int i = 1; i <= program->node_count; ++i) {
        const LcNode *node = &program->nodes[i];
        if (node->n_literal) {
            fprintf(errors, "%s:%u:%u: compact C89 requires a decimal or E-notation literal\n",
                    filename, node->line, node->column);
            return false;
        }
        switch (node->op) {
        case LC_NUMBER:
            if (node->number >= (q8 ? -32768L : -32767L) && node->number <= 32767 &&
                (long)node->number == node->number) break;
            /* The lexer can represent a signed literal as unary minus applied
             * to its magnitude. The emitter folds this particular boundary. */
            if (q8 && node->number == 32768 && i > 1 &&
                program->nodes[i - 1].op == LC_NEG && program->nodes[i - 1].first == i)
                break;
            fprintf(errors, "%s:%u:%u: compact C89 requires an exact integer from %ld to 32767\n",
                    filename, node->line, node->column, q8 ? -32768L : -32767L);
            return false;
        case LC_Q8_MUL:
        case LC_INI_FIELD: case LC_INI_PUT:
        case LC_BASE64_READ: case LC_BASE64_PUT:
        case LC_BASE64_ENCODE_READ: case LC_BASE64_ENCODE_PUT:
        case LC_JSON_FIELD: case LC_JSON_PUT: case LC_JSON_TOKENS:
        case LC_HEX_COUNT:
        case LC_HEX_PAIR:
        case LC_PRNG_NEXT:
        case LC_SORT_INDEX: case LC_SORT_AFTER:
        case LC_SEARCH_MID: case LC_SEARCH_STEP:
        case LC_CRC16_HI: case LC_CRC16_LO:
        case LC_WORD: case LC_VAR: case LC_CALL: case LC_NEG: case LC_REPCOUNT:
        case LC_PRINT: case LC_MAKE: case LC_LOCAL: case LC_LOCALMAKE:
        case LC_OUTPUT: case LC_STOP: case LC_IF: case LC_REPEAT:
            break;
        default:
            if (binary_operator(node->op)) break;
            fprintf(errors, "%s:%u:%u: %s is outside the compact C89 profile\n",
                    filename, node->line, node->column,
                    node->op == LC_LIST ? "a literal list" : node->text);
            return false;
        }
    }
    return true;
}

static void start(CompactEmitter *e, const char *format, ...)
{
    for (unsigned i = 0; i < e->indent; ++i) fputs("    ", e->out);
    va_list ap;
    va_start(ap, format);
    vfprintf(e->out, format, ap);
    va_end(ap);
}

static void location(CompactEmitter *e, const LcNode *node)
{
    start(e, "c_at(%uUL, %uUL);\n", node->line, node->column);
}

static void repeat_value(FILE *out, int loop)
{
    if (loop) fprintf(out, "iteration%d", loop);
    else fputs("repcount", out);
}

// A child writes its result over its first operand. Keep earlier sibling
// results alive while evaluating later siblings, including their side effects.
static int temporary_count(const LcProgram *program, int id)
{
    int width = 1, retained = 0;
    for (int a = program->nodes[id].first; a; a = program->nodes[a].next) {
        int live = retained + temporary_count(program, a);
        if (live > width) width = live;
        ++retained;
    }
    return width;
}

static void expression(CompactEmitter *e, int id, int slot, int loop, bool needs_value)
{
    const LcNode *node = &e->program->nodes[id];
    if (node->op == LC_NEG && e->program->nodes[node->first].op == LC_NUMBER &&
        e->program->nodes[node->first].number == 32768) {
        start(e, "v[%d] = c_num(-32768L);\n", slot);
        return;
    }
    int next_slot = slot;
    for (int a = node->first; a; a = e->program->nodes[a].next)
        expression(e, a, next_slot++, loop, true);

    if (node->op != LC_WORD && node->op != LC_NUMBER && node->op != LC_REPCOUNT)
        location(e, node);
    start(e, "v[%d] = ", slot);
    switch (node->op) {
    case LC_NUMBER:
        fprintf(e->out, "c_num(%ldL)", (long)node->number);
        break;
    case LC_WORD: case LC_VAR:
        fputs(node->op == LC_WORD ? "c_word(" : "c_get(", e->out);
        string_literal(e->out, node->text);
        fputc(')', e->out);
        break;
    case LC_REPCOUNT:
        fputs("c_num(", e->out);
        repeat_value(e->out, loop);
        fputc(')', e->out);
        break;
    case LC_Q8_MUL:
        fprintf(e->out, "c_num(cl_q8_mul_sat((cl_i16)c_integer(v[%d]), (cl_i16)c_integer(v[%d])))", slot, slot + 1);
        break;
    case LC_INI_FIELD: case LC_INI_PUT:
        fprintf(e->out, "c_num(%s(c_integer(v[%d]), c_integer(v[%d])))",
                node->op == LC_INI_PUT ? "cl_front_ini_put" : "cl_front_ini_field", slot, slot + 1);
        break;
    case LC_BASE64_READ: case LC_BASE64_PUT:
        fprintf(e->out, "c_num(%s(c_integer(v[%d]), c_integer(v[%d])))",
                node->op == LC_BASE64_PUT ? "cl_front_base64_put" : "cl_front_base64_read", slot, slot + 1);
        break;
    case LC_BASE64_ENCODE_READ: case LC_BASE64_ENCODE_PUT:
        fprintf(e->out, "c_num(%s(c_integer(v[%d]), c_integer(v[%d])))",
                node->op == LC_BASE64_ENCODE_PUT ? "cl_front_base64_encode_put" : "cl_front_base64_encode_read", slot, slot + 1);
        break;
    case LC_JSON_FIELD: case LC_JSON_PUT: case LC_JSON_TOKENS:
        fprintf(e->out, "c_num(%s(c_integer(v[%d]), c_integer(v[%d])))",
                node->op == LC_JSON_PUT ? "cl_front_json_put" :
                node->op == LC_JSON_FIELD ? "cl_front_json_field" : "cl_front_json_tokens", slot, slot + 1);
        break;
    case LC_HEX_COUNT:
        fprintf(e->out, "c_num(cl_logo_hex_count(c_integer(v[%d])))", slot);
        break;
    case LC_HEX_PAIR:
        fprintf(e->out, "c_num(cl_logo_hex_pair(c_integer(v[%d]), c_integer(v[%d])))", slot, slot + 1);
        break;
    case LC_PRNG_NEXT:
        fprintf(e->out, "c_num(cl_prng_next((int)c_integer(v[%d])))", slot);
        break;
    case LC_SORT_INDEX: case LC_SORT_AFTER:
        fprintf(e->out, "cl_logo_sort_call(v + %d, %d)", slot, node->op == LC_SORT_INDEX ? 1 : 4);
        break;
    case LC_SEARCH_MID: case LC_SEARCH_STEP:
        fprintf(e->out, "cl_logo_search_call(v + %d, %d)", slot, node->op == LC_SEARCH_MID ? 2 : 6);
        break;
    case LC_CRC16_HI: case LC_CRC16_LO:
        fprintf(e->out, "cl_logo_report(v[%d], v[%d], v[%d], %d)",
                slot, slot + 1, slot + 2, node->op == LC_CRC16_HI);
        break;
    case LC_CALL:
        fprintf(e->out, "procedure%d(", node->proc);
        repeat_value(e->out, loop);
        for (int i = slot; i < next_slot; ++i) fprintf(e->out, ", v[%d]", i);
        fputc(')', e->out);
        break;
    case LC_NEG:
        fprintf(e->out, "c_neg(v[%d])", slot);
        break;
    default:
        fprintf(e->out, "c_binary('%c', v[%d], v[%d])",
                binary_operator(node->op), slot, slot + 1);
        break;
    }
    fputs(";\n", e->out);
    if (node->op == LC_CALL) {
        location(e, node);  // callee may have moved the diagnostic position
        if (needs_value) {
            start(e, "c_require(v[%d], ", slot);
            string_literal(e->out, e->program->procs[node->proc].name);
            fputs(");\n", e->out);
        } else {
            start(e, "c_unused(v[%d]);\n", slot);
        }
    }
}

static void statements(CompactEmitter *e, int first, int loop)
{
    for (int id = first; id; id = e->program->nodes[id].next) {
        const LcNode *node = &e->program->nodes[id];
        int value = node->op == LC_CALL ? id : node->first;
        start(e, "{\n");
        ++e->indent;
        if (value)
            start(e, "CValue v[%d];\n", temporary_count(e->program, value));
        if (node->op == LC_REPEAT)
            start(e, "long count%d, iteration%d;\n", id, id);

        if (value) expression(e, value, 0, loop, node->op != LC_CALL);
        if (node->op != LC_CALL) location(e, node);
        switch (node->op) {
        case LC_PRINT:
            start(e, "c_print(v[0]);\n");
            break;
        case LC_LOCAL: case LC_LOCALMAKE: case LC_MAKE: {
            const char *function = node->op == LC_LOCAL ? "c_declare" :
                                   node->op == LC_LOCALMAKE ? "c_localmake" : "c_make";
            start(e, "%s(", function);
            string_literal(e->out, node->text);
            fputs(value ? ", v[0]);\n" : ");\n", e->out);
            break;
        }
        case LC_STOP: case LC_OUTPUT:
            start(e, "c_leave();\n");
            start(e, "return %s;\n", value ? "v[0]" : "c_none()");
            break;
        case LC_IF:
            start(e, "if (c_truth(v[0])) {\n");
            ++e->indent;
            statements(e, node->body, loop);
            --e->indent;
            start(e, "}\n");
            break;
        case LC_REPEAT:
            start(e, "count%d = c_count(v[0]);\n", id);
            start(e, "for (iteration%d = 1; iteration%d <= count%d; ++iteration%d) {\n",
                  id, id, id, id);
            ++e->indent;
            statements(e, node->body, id);
            --e->indent;
            start(e, "}\n");
            break;
        default: break; // command calls were emitted above
        }
        --e->indent;
        start(e, "}\n");
    }
}

static void signature(CompactEmitter *e, int index)
{
    const LcProc *proc = &e->program->procs[index];
    fprintf(e->out, "static CValue procedure%d(long repcount", index);
    for (int i = 0; i < proc->arity; ++i) fprintf(e->out, ", CValue arg%d", i);
    fputc(')', e->out);
}

bool lc_emit_compact(FILE *out, const LcProgram *program, const char *filename, FILE *errors)
{
    bool q8 = false;
    for (int i = 1; i <= program->node_count; ++i)
        if (program->nodes[i].op == LC_Q8_MUL) q8 = true;
    if (!validate(program, filename, errors, q8)) return false;
    if (q8) fputs("#define C_Q8_PROFILE 1\n#include <crisp/q8.h>\n", out);
    if (fwrite(lc_compact_runtime, 1, sizeof lc_compact_runtime, out) != sizeof lc_compact_runtime)
        return false;
    for (int i = 1; i <= program->node_count; ++i) {
        if (program->nodes[i].op == LC_CRC16_HI || program->nodes[i].op == LC_CRC16_LO) {
            fputs("\n#include \"bindings/logo/compact.h\"\n", out);
            break;
        }
    }
    for (int i = 1; i <= program->node_count; ++i) {
        if (program->nodes[i].op == LC_SEARCH_MID || program->nodes[i].op == LC_SEARCH_STEP) {
            fputs("\n#include \"bindings/logo/search-compact.h\"\n", out);
            break;
        }
    }
    for (int i = 1; i <= program->node_count; ++i) {
        if (program->nodes[i].op == LC_SORT_INDEX || program->nodes[i].op == LC_SORT_AFTER) {
            fputs("\n#include \"bindings/logo/sort-compact.h\"\n", out);
            break;
        }
    }
    for (int i = 1; i <= program->node_count; ++i) {
        if (program->nodes[i].op == LC_PRNG_NEXT) {
            fputs("\n#include <crisp/prng.h>\n", out);
            break;
        }
    }
    for (int i = 1; i <= program->node_count; ++i) {
        if (program->nodes[i].op == LC_HEX_PAIR || program->nodes[i].op == LC_HEX_COUNT) {
            fputs("\n#include \"bindings/logo/hex-compact.h\"\n", out);
            break;
        }
    }
    for (int i = 1; i <= program->node_count; ++i) {
        if (program->nodes[i].op == LC_JSON_FIELD || program->nodes[i].op == LC_JSON_PUT || program->nodes[i].op == LC_JSON_TOKENS) {
            fputs("\n#include \"bindings/shared/json-stage.h\"\n", out);
            break;
        }
    }
    for (int i = 1; i <= program->node_count; ++i) {
        if (program->nodes[i].op == LC_INI_FIELD || program->nodes[i].op == LC_INI_PUT) {
            fputs("\n#include \"bindings/shared/ini-stage.h\"\n", out);
            break;
        }
    }
    for (int i = 1; i <= program->node_count; ++i) {
        if (program->nodes[i].op == LC_BASE64_READ || program->nodes[i].op == LC_BASE64_PUT) {
            fputs("\n#include \"bindings/shared/base64-stage.h\"\n", out);
            break;
        }
    }
    for (int i = 1; i <= program->node_count; ++i) {
        if (program->nodes[i].op == LC_BASE64_ENCODE_READ || program->nodes[i].op == LC_BASE64_ENCODE_PUT) {
            fputs("\n#include \"bindings/shared/base64_encode-stage.h\"\n", out);
            break;
        }
    }
    CompactEmitter e = { out, program, 1 };
    fputs("\n/* Compiled Logo procedures */\n", out);
    for (int i = 0; i < program->proc_count; ++i) {
        signature(&e, i);
        fputs(";\n", out);
    }
    for (int i = 0; i < program->proc_count; ++i) {
        const LcProc *proc = &program->procs[i];
        signature(&e, i);
        fputs("\n{\n", out);
        start(&e, "(void)repcount;\n");
        start(&e, "c_enter();\n");
        for (int j = 0; j < proc->arity; ++j) {
            start(&e, "c_arg(");
            string_literal(out, proc->params[j]);
            fprintf(out, ", arg%d);\n", j);
        }
        statements(&e, proc->body, 0);
        start(&e, "c_leave();\n");
        start(&e, "return c_none();\n");
        fputs("}\n", out);
    }
    fputs("\nint main(void)\n{\n", out);
    start(&e, "const long repcount = -1;\n");
    start(&e, "(void)repcount;\n");
    for (int i = 0; i < program->proc_count; ++i) start(&e, "(void)procedure%d;\n", i);
    start(&e, "c_init(");
    string_literal(out, filename);
    fputs(");\n", out);
    statements(&e, program->main_body, 0);
    start(&e, "c_finish();\n");
    start(&e, "return 0;\n");
    fputs("}\n", out);
    return !ferror(out);
}
