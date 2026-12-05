//
//  Pico Logo
//  Copyright 2026 CrispStrobe contributors. See LICENSE for details.
//
//  Actual same-process session tests. Deliberately do not use test_scaffold:
//  it resets interpreter globals between calls and would hide lifecycle leaks.
//

#include "unity.h"
#include "devices/host/host_session.h"
#include <stdlib.h>
#include <string.h>

typedef struct
{
    LogoConsole console;
    LogoHardware hardware;
    LogoStorage storage;
    LogoSessionOptions options;
    LogoSession *session;
    LogoSession *other;
    char output[2048], errors[1024], stored[256];
    size_t output_length, error_length, stored_length, input_position;
    const char *input;
    uint64_t active_id, stale_id;
    LogoSessionResult ended;
    unsigned begins, ends, writes, late_writes, wrong_ids;
    unsigned stop_calls, stop_at, probes, probe_failures;
    unsigned random_calls, slept_ms, moves, opened, closed;
    uint32_t clock, tick_step;
    float distance, heading;
    bool retired, sink_fails, stop_on_write, stop_accepted, stale_accepted;
    bool reenter, probing, file_busy, stop_after_output;
} Fixture;

static Fixture first, second;
static Fixture *device;

static void append(char *buffer, size_t *used, size_t capacity,
                   const char *text, size_t length)
{
    size_t available = capacity - 1 - *used;
    if (length > available)
        length = available;
    memcpy(buffer + *used, text, length);
    *used += length;
    buffer[*used] = '\0';
}

static void probe_reentry(Fixture *f)
{
    if (!f->reenter || f->probing)
        return;
    f->probing = true;
    f->probes++;
    LogoSessionResult nested = logo_session_eval(f->session, "print 99", 8, "nested");
    if (nested.status != LOGO_SESSION_BUSY || nested.run_id != 0)
        f->probe_failures++;
    if (f->other)
    {
        nested = logo_session_eval(f->other, "print 98", 8, "other");
        if (nested.status != LOGO_SESSION_BUSY || nested.run_id != 0)
            f->probe_failures++;
    }
    if (logo_session_destroy(f->session))
        f->probe_failures++;
    f->probing = false;
}

static bool capture(void *user, uint64_t id, const char *text, size_t length,
                    bool diagnostic)
{
    Fixture *f = user;
    if (f->retired)
        f->late_writes++;
    if (id != f->active_id)
        f->wrong_ids++;
    if (!diagnostic)
    {
        f->writes++;
        if (f->sink_fails)
            return false;
        append(f->output, &f->output_length, sizeof f->output, text, length);
        if (f->stop_on_write)
            f->stop_accepted |= logo_session_request_stop(f->session, id);
        probe_reentry(f);
    }
    else
        append(f->errors, &f->error_length, sizeof f->errors, text, length);
    return true;
}

static bool output(void *user, uint64_t id, const char *text, size_t length)
{
    return capture(user, id, text, length, false);
}

static bool diagnostic(void *user, uint64_t id, const char *text, size_t length)
{
    return capture(user, id, text, length, true);
}

static void begin(void *user, uint64_t id)
{
    Fixture *f = user;
    device = f;
    f->active_id = id;
    f->retired = false;
    f->begins++;
    f->output_length = f->error_length = f->input_position = 0;
    f->output[0] = f->errors[0] = '\0';
    f->stop_calls = f->writes = f->random_calls = f->slept_ms = f->moves = 0;
    f->distance = f->heading = 0;
    if (f->stale_id)
        f->stale_accepted = logo_session_request_stop(f->session, f->stale_id);
    probe_reentry(f);
}

static void end(void *user, const LogoSessionResult *result)
{
    Fixture *f = user;
    f->ended = *result;
    f->ends++;
    probe_reentry(f);
    f->retired = true;
}

// Return true only once. Cancellation must stay latched after that poll.
static bool should_stop(void *user, uint64_t id)
{
    Fixture *f = user;
    if (id != f->active_id)
        f->wrong_ids++;
    if (f->stop_after_output && f->output_length == 0)
        return false;
    return ++f->stop_calls == f->stop_at;
}

static int read_char(LogoStream *stream)
{
    Fixture *f = stream->context;
    if (!f->input || !f->input[f->input_position])
        return LOGO_STREAM_EOF;
    return (unsigned char)f->input[f->input_position++];
}

static int read_chars(LogoStream *stream, char *buffer, int count)
{
    int length = 0, ch;
    while (length < count && (ch = read_char(stream)) >= 0)
        buffer[length++] = (char)ch;
    return length;
}

static int read_line(LogoStream *stream, char *buffer, size_t size)
{
    size_t length = 0;
    int ch = LOGO_STREAM_EOF;
    while (length + 1 < size && (ch = read_char(stream)) >= 0 && ch != '\n')
        buffer[length++] = (char)ch;
    buffer[length] = '\0';
    return length == 0 && ch < 0 ? ch : (int)length;
}

static bool can_read(LogoStream *stream)
{
    Fixture *f = stream->context;
    return f->input && f->input[f->input_position];
}

static void fallback_output(LogoStream *stream, const char *text)
{
    Fixture *f = stream->context;
    if (!output(f, f->active_id, text, strlen(text)))
        stream->write_error = true;
}

static void fallback_error(LogoStream *stream, const char *text)
{
    Fixture *f = stream->context;
    diagnostic(f, f->active_id, text, strlen(text));
}

static const LogoStreamOps input_ops = {
    .read_char = read_char, .read_chars = read_chars,
    .read_line = read_line, .can_read = can_read,
};
static const LogoStreamOps output_ops = {.write = fallback_output};
static const LogoStreamOps error_ops = {.write = fallback_error};

static void sleep_ms(int milliseconds)
{
    device->slept_ms += (unsigned)milliseconds;
    device->clock += (uint32_t)milliseconds;
}

static uint32_t ticks(void)
{
    uint32_t result = device->clock;
    device->clock += device->tick_step;
    return result;
}

static uint32_t random_value(void)
{
    device->random_calls++;
    return 23;
}

static LogoHardwareOps hardware_ops = {
    .sleep = sleep_ms, .ticks_ms = ticks, .random = random_value,
};

static bool move(float distance)
{
    device->moves++;
    device->distance += distance;
    return true;
}

static void set_heading(float angle) { device->heading = angle; }
static float get_heading(void) { return device->heading; }

static const LogoConsoleTurtle turtle_ops = {
    .move = move, .set_heading = set_heading, .get_heading = get_heading,
};

static void file_write(LogoStream *stream, const char *text)
{
    Fixture *f = stream->context;
    append(f->stored, &f->stored_length, sizeof f->stored, text, strlen(text));
}

static void file_close(LogoStream *stream)
{
    Fixture *f = stream->context;
    f->closed++;
    f->file_busy = false;
}

static const LogoStreamOps file_ops = {.write = file_write, .close = file_close};

static LogoStream *file_open(const char *path)
{
    if (device->file_busy)
        return NULL;
    LogoStream *stream = malloc(sizeof *stream); // LogoIO frees it after close.
    if (!stream)
        return NULL;
    device->file_busy = true;
    device->opened++;
    logo_stream_init(stream, LOGO_STREAM_FILE, &file_ops, device, path);
    return stream;
}

static const LogoStorageOps storage_ops = {.open = file_open};

static void fixture_init(Fixture *f)
{
    memset(f, 0, sizeof *f);
    logo_console_init(&f->console, &input_ops, &output_ops, f);
    logo_stream_init(&f->console.error_output, LOGO_STREAM_CONSOLE_OUTPUT,
                     &error_ops, f, "diagnostics");
    logo_hardware_init(&f->hardware, &hardware_ops);
    logo_storage_init(&f->storage, &storage_ops);
    f->options = (LogoSessionOptions){
        .console = &f->console, .hardware = &f->hardware, .user = f,
        .output = output, .error = diagnostic, .should_stop = should_stop,
        .begin = begin, .end = end,
    };
}

static void create(Fixture *f)
{
    device = f;
    f->session = logo_session_create(&f->options);
    TEST_ASSERT_NOT_NULL(f->session);
}

static LogoSessionResult run(Fixture *f, const char *source)
{
    return logo_session_eval(f->session, source, strlen(source), "session-test.logo");
}

void setUp(void)
{
    fixture_init(&first);
    fixture_init(&second);
    device = &first;
}

void tearDown(void)
{
    if (first.session)
        TEST_ASSERT_TRUE(logo_session_destroy(first.session));
    if (second.session)
        TEST_ASSERT_TRUE(logo_session_destroy(second.session));
}

void test_successive_runs_reset_workspace_random_and_caught_error(void)
{
    create(&first);
    LogoSessionResult a = run(&first,
        "make \"remembered 41\npprop \"bag \"key 7\n"
        "to rememberedproc\nprint 8\nend\ntrace \"rememberedproc\n"
        "catch \"error [print quotient 1 0]\n(rerandom 99)\n");
    TEST_ASSERT_EQUAL(LOGO_SESSION_OK, a.status);
    LogoSessionResult b = run(&first,
        "print name? \"remembered\nprint defined? \"rememberedproc\n"
        "show plist \"bag\nshow error\nprint random 100\n"
        "to rememberedproc\nprint 8\nend\nrememberedproc\n");
    TEST_ASSERT_EQUAL(LOGO_SESSION_OK, b.status);
    TEST_ASSERT_EQUAL_STRING("false\nfalse\n[]\n[]\n23\n8\n", first.output);
    TEST_ASSERT_EQUAL_STRING("", first.errors);
    TEST_ASSERT_EQUAL_UINT(1, first.random_calls);
    TEST_ASSERT_TRUE(b.run_id > a.run_id);
    TEST_ASSERT_EQUAL_UINT(2, first.begins);
    TEST_ASSERT_EQUAL_UINT(2, first.ends);
    TEST_ASSERT_EQUAL_UINT64(b.run_id, first.ended.run_id);
}

#ifdef CRISPLIB_LOGO_INI
void test_ini_request_is_scoped_to_one_program(void)
{
    create(&first);
    TEST_ASSERT_EQUAL(LOGO_SESSION_OK, run(&first, "print cliniput 0 10\n").status);
    TEST_ASSERT_EQUAL_STRING("0\n", first.output);
    TEST_ASSERT_EQUAL(LOGO_SESSION_OK, run(&first, "print cliniput 1 107\n").status);
    TEST_ASSERT_EQUAL_STRING("-4\n", first.output);
}
#endif
#ifdef CRISPLIB_LOGO_BASE64
void test_base64_request_is_scoped_to_one_program(void)
{
    create(&first);
    TEST_ASSERT_EQUAL(LOGO_SESSION_OK, run(&first, "print clb64put 0 10\n").status);
    TEST_ASSERT_EQUAL_STRING("0\n", first.output);
    TEST_ASSERT_EQUAL(LOGO_SESSION_OK, run(&first, "print clb64put 1 107\n").status);
    TEST_ASSERT_EQUAL_STRING("-4\n", first.output);
}
#endif
#ifdef CRISPLIB_LOGO_BASE64_ENCODE
void test_base64_encode_request_is_scoped_to_one_program(void)
{
    create(&first);
    TEST_ASSERT_EQUAL(LOGO_SESSION_OK, run(&first, "print clb64eput 0 10\n").status);
    TEST_ASSERT_EQUAL_STRING("0\n", first.output);
    TEST_ASSERT_EQUAL(LOGO_SESSION_OK, run(&first, "print clb64eput 1 107\n").status);
    TEST_ASSERT_EQUAL_STRING("-4\n", first.output);
}
#endif

#ifdef CRISPLIB_LOGO_JSON
void test_json_staging_and_tokens_are_scoped_to_one_program(void)
{
    create(&first);
    TEST_ASSERT_EQUAL(LOGO_SESSION_OK, run(&first, "print cljsonput 0 91\n").status);
    TEST_ASSERT_EQUAL(LOGO_SESSION_OK, run(&first, "print cljsonput 1 93\n").status);
    TEST_ASSERT_EQUAL_STRING("-4\n", first.output);
    TEST_ASSERT_EQUAL(LOGO_SESSION_OK, run(&first,
        "print cljsonput 0 91\nprint cljsonput 1 93\nprint cljsontokens 2 1\nprint cljsonfield 0 2\n").status);
    TEST_ASSERT_EQUAL_STRING("0\n0\n1\n2\n", first.output);
    TEST_ASSERT_EQUAL(LOGO_SESSION_OK, run(&first, "print cljsonfield 0 2\n").status);
    TEST_ASSERT_EQUAL_STRING("-4\n", first.output);
}
#endif

void test_error_then_success_unwinds_procedure_and_is_fail_fast(void)
{
    create(&first);
    LogoSessionResult a = run(&first,
        "to broken :localvalue\nmake \"temporary 9\nprint quotient 1 0\nend\n"
        "broken 88\nprint \"mustnotrun\n");
    TEST_ASSERT_EQUAL(LOGO_SESSION_ERROR, a.status);
    TEST_ASSERT_EQUAL_STRING("", first.output);
    TEST_ASSERT_NOT_NULL(strstr(first.errors, "session-test.logo"));
    TEST_ASSERT_EQUAL(LOGO_SESSION_OK, run(&first,
        "print name? \"localvalue\nprint name? \"temporary\nprint 42").status);
    TEST_ASSERT_EQUAL_STRING("false\nfalse\n42\n", first.output);
    TEST_ASSERT_EQUAL_STRING("", first.errors);
}

void test_two_sessions_route_callbacks_and_retire_old_output(void)
{
    create(&first);
    create(&second);
    TEST_ASSERT_EQUAL(LOGO_SESSION_OK, run(&first, "make \"x 12 print :x").status);
    unsigned old_writes = first.writes;
    TEST_ASSERT_EQUAL(LOGO_SESSION_OK,
                      run(&second, "print name? \"x print \"second").status);
    TEST_ASSERT_EQUAL_STRING("false\nsecond\n", second.output);
    TEST_ASSERT_EQUAL_STRING("12\n", first.output);
    TEST_ASSERT_EQUAL_UINT(old_writes, first.writes);
    TEST_ASSERT_EQUAL_UINT(0, first.late_writes + second.late_writes);
    TEST_ASSERT_EQUAL_UINT(0, first.wrong_ids + second.wrong_ids);
}

void test_stop_reaches_empty_forever_and_cannot_be_caught(void)
{
    first.stop_at = 10;
    first.stop_after_output = true;
    create(&first);
    LogoSessionResult r = run(&first,
        "catch \"error [print \"entered forever []]\nprint 99");
    TEST_ASSERT_EQUAL(LOGO_SESSION_CANCELLED, r.status);
    TEST_ASSERT_EQUAL_STRING("entered\n", first.output);
    first.stop_at = 0;
    TEST_ASSERT_EQUAL(LOGO_SESSION_OK, run(&first, "print 7").status);
    TEST_ASSERT_EQUAL_STRING("7\n", first.output);
}

void test_poll_budget_stops_work_and_resets_for_next_run(void)
{
    first.options.max_polls = 100;
    create(&first);
    LogoSessionResult r = run(&first, "forever []");
    TEST_ASSERT_EQUAL(LOGO_SESSION_LIMIT, r.status);
    TEST_ASSERT_TRUE(r.polls > 0 && r.polls <= 101);
    TEST_ASSERT_EQUAL(LOGO_SESSION_OK, run(&first, "print 7").status);
    TEST_ASSERT_EQUAL_STRING("7\n", first.output);
}

void test_stop_uses_current_run_identity_and_rejects_retired_id(void)
{
    create(&first);
    LogoSessionResult a = run(&first, "print 1");
    TEST_ASSERT_FALSE(logo_session_request_stop(first.session, a.run_id));
    first.stale_id = a.run_id;
    LogoSessionResult b = run(&first, "print 2");
    TEST_ASSERT_EQUAL(LOGO_SESSION_OK, b.status);
    TEST_ASSERT_FALSE(first.stale_accepted);
    TEST_ASSERT_EQUAL_STRING("2\n", first.output);
    first.stop_on_write = true;
    LogoSessionResult c = run(&first, "print \"start\nprint \"mustnotrun");
    TEST_ASSERT_EQUAL(LOGO_SESSION_CANCELLED, c.status);
    TEST_ASSERT_TRUE(first.stop_accepted);
    TEST_ASSERT_NULL(strstr(first.output, "mustnotrun"));
    TEST_ASSERT_FALSE(logo_session_request_stop(first.session, c.run_id));
}

void test_output_budget_bounds_delivery_and_resets(void)
{
    first.options.max_output_bytes = 4;
    create(&first);
    LogoSessionResult r = run(&first, "print \"abcdefgh\nprint 99");
    TEST_ASSERT_EQUAL(LOGO_SESSION_LIMIT, r.status);
    TEST_ASSERT_TRUE(r.output_bytes <= 4);
    TEST_ASSERT_TRUE(first.output_length + first.error_length <= 4);
    TEST_ASSERT_EQUAL(LOGO_SESSION_OK, run(&first, "print 7").status);
    TEST_ASSERT_EQUAL_STRING("7\n", first.output);
}

void test_output_sink_failure_stops_and_recovers(void)
{
    first.sink_fails = true;
    create(&first);
    LogoSessionResult rejected = run(&first, "print \"first\nprint \"later");
    TEST_ASSERT_EQUAL(LOGO_SESSION_IO_ERROR, rejected.status);
    TEST_ASSERT_EQUAL_size_t(0, rejected.output_bytes);
    TEST_ASSERT_EQUAL_UINT(1, first.writes);
    first.sink_fails = false;
    TEST_ASSERT_EQUAL(LOGO_SESSION_OK, run(&first, "print 9").status);
    TEST_ASSERT_EQUAL_STRING("9\n", first.output);
}

void test_callbacks_cannot_reenter_or_destroy_active_session(void)
{
    create(&first);
    create(&second);
    first.other = second.session;
    first.reenter = true;
    TEST_ASSERT_EQUAL(LOGO_SESSION_OK, run(&first, "print 7").status);
    TEST_ASSERT_TRUE(first.probes >= 3); // begin, output, end
    TEST_ASSERT_EQUAL_UINT(0, first.probe_failures);
    TEST_ASSERT_EQUAL_UINT(0, second.begins);
    TEST_ASSERT_EQUAL_STRING("7\n", first.output);
    TEST_ASSERT_EQUAL(LOGO_SESSION_OK, run(&second, "print 8").status);
    TEST_ASSERT_EQUAL_STRING("8\n", second.output);
}

void test_input_time_sleep_and_turtle_use_supplied_devices(void)
{
    first.console.turtle = &turtle_ops;
    first.input = "hello\n";
    first.clock = 120;
    create(&first);
    TEST_ASSERT_EQUAL(LOGO_SESSION_OK,
        run(&first, "print readword\nprint ticks\nwait 100\nprint ticks\nfd 12 rt 90 fd 3").status);
    TEST_ASSERT_EQUAL_STRING("hello\n120\n220\n", first.output);
    TEST_ASSERT_EQUAL_UINT(100, first.slept_ms);
    TEST_ASSERT_EQUAL_UINT(2, first.moves);
    TEST_ASSERT_EQUAL_FLOAT(15, first.distance);
    TEST_ASSERT_EQUAL_FLOAT(90, first.heading);
    TEST_ASSERT_EQUAL(LOGO_SESSION_OK, run(&first, "print heading").status);
    TEST_ASSERT_EQUAL_STRING("0\n", first.output); // begin resets host-owned turtle
}

void test_elapsed_budget_handles_clock_wrap(void)
{
    first.clock = UINT32_MAX - 5;
    first.tick_step = 4;
    first.options.max_elapsed_ms = 20;
    create(&first);
    TEST_ASSERT_EQUAL(LOGO_SESSION_LIMIT, run(&first, "forever []").status);
    first.tick_step = 0;
    TEST_ASSERT_EQUAL(LOGO_SESSION_OK, run(&first, "print 7").status);
}

void test_each_session_binds_its_clock_before_starting_elapsed_budget(void)
{
    first.clock = 100;
    second.clock = 1000;
    first.options.max_elapsed_ms = second.options.max_elapsed_ms = 20;
    create(&first);
    create(&second);
    TEST_ASSERT_EQUAL(LOGO_SESSION_OK, run(&first, "print 1").status);
    TEST_ASSERT_EQUAL_STRING("1\n", first.output);
    TEST_ASSERT_EQUAL(LOGO_SESSION_OK, run(&second, "print 2").status);
    TEST_ASSERT_EQUAL_STRING("2\n", second.output);
}

void test_file_streams_close_after_error_and_stop(void)
{
    first.options.storage = &first.storage;
    first.options.max_polls = 1000;
    create(&first);
    TEST_ASSERT_EQUAL(LOGO_SESSION_ERROR,
        run(&first, "open \"record setwrite \"record print \"stored unknowncommand").status);
    TEST_ASSERT_EQUAL_STRING("stored\n", first.stored);
    TEST_ASSERT_NOT_NULL(strstr(first.errors, "unknowncommand"));
    TEST_ASSERT_EQUAL_UINT(1, first.closed);
    TEST_ASSERT_FALSE(first.file_busy);
    TEST_ASSERT_EQUAL(LOGO_SESSION_OK, run(&first, "print \"console show allopen").status);
    TEST_ASSERT_EQUAL_STRING("console\n[]\n", first.output);
    TEST_ASSERT_EQUAL(LOGO_SESSION_LIMIT, run(&first, "open \"record forever []").status);
    TEST_ASSERT_EQUAL_UINT(2, first.opened);
    TEST_ASSERT_EQUAL_UINT(2, first.closed);
    first.stop_at = 10;
    first.stop_after_output = true;
    TEST_ASSERT_EQUAL(LOGO_SESSION_CANCELLED,
        run(&first, "open \"record print \"opened forever []").status);
    TEST_ASSERT_EQUAL_UINT(3, first.closed);
    TEST_ASSERT_FALSE(first.file_busy);
}

void test_null_storage_does_not_grant_filesystem_access(void)
{
    create(&first);
    TEST_ASSERT_EQUAL(LOGO_SESSION_ERROR, run(&first, "open \"record").status);
    TEST_ASSERT_EQUAL(LOGO_SESSION_ERROR, run(&first, "load \"record").status);
    TEST_ASSERT_EQUAL(LOGO_SESSION_OK, run(&first, "print file? \"record").status);
    TEST_ASSERT_EQUAL_STRING("false\n", first.output);
    TEST_ASSERT_EQUAL_UINT(0, first.opened);
}

void test_explicit_source_length_and_nul_refusal(void)
{
    create(&first);
    TEST_ASSERT_EQUAL(LOGO_SESSION_OK,
        logo_session_eval(first.session, "print 42IGNORED", 8, "bounded").status);
    TEST_ASSERT_EQUAL_STRING("42\n", first.output);
    const char nul_source[] = "print 1\0print 2";
    TEST_ASSERT_EQUAL(LOGO_SESSION_ERROR,
        logo_session_eval(first.session, nul_source, sizeof nul_source - 1, "nul").status);
    TEST_ASSERT_EQUAL_STRING("", first.output);
    TEST_ASSERT_NOT_NULL(strstr(first.errors, "NUL"));
    unsigned begins = first.begins;
    LogoSessionResult invalid = logo_session_eval(first.session, NULL, 1, "invalid");
    TEST_ASSERT_EQUAL(LOGO_SESSION_INVALID, invalid.status);
    TEST_ASSERT_EQUAL_UINT64(0, invalid.run_id);
    TEST_ASSERT_EQUAL_UINT(begins, first.begins);
}

void test_file_source_preserves_program_input_and_caller_ownership(void)
{
    first.input = "separate\n";
    create(&first);
    FILE *source = tmpfile();
    TEST_ASSERT_NOT_NULL(source);
    TEST_ASSERT_TRUE(fputs("print readword\n", source) >= 0);
    rewind(source);
    LogoSessionResult r = logo_session_file(first.session, source, "owned.logo");
    TEST_ASSERT_EQUAL(LOGO_SESSION_OK, r.status);
    TEST_ASSERT_EQUAL_STRING("separate\n", first.output);
    TEST_ASSERT_EQUAL_INT(0, fseek(source, 0, SEEK_SET));
    TEST_ASSERT_EQUAL_INT('p', fgetc(source));
    TEST_ASSERT_EQUAL_INT(0, fclose(source));
}

void test_default_console_streams_receive_output_and_diagnostics(void)
{
    first.options.output = first.options.error = NULL;
    create(&first);
    TEST_ASSERT_EQUAL(LOGO_SESSION_ERROR, run(&first, "print 7\nunknowncommand").status);
    TEST_ASSERT_EQUAL_STRING("7\n", first.output);
    TEST_ASSERT_NOT_NULL(strstr(first.errors, "unknowncommand"));
}

void test_incomplete_source_and_interactive_debug_do_not_poison_next_run(void)
{
    create(&first);
    TEST_ASSERT_EQUAL(LOGO_SESSION_ERROR, run(&first, "to unfinished\nprint 1").status);
    TEST_ASSERT_EQUAL(LOGO_SESSION_ERROR, run(&first, "pause").status);
    TEST_ASSERT_EQUAL(LOGO_SESSION_ERROR, run(&first, "step \"missing").status);
    TEST_ASSERT_EQUAL(LOGO_SESSION_OK, run(&first, "print 42").status);
    TEST_ASSERT_EQUAL_STRING("42\n", first.output);
    TEST_ASSERT_EQUAL_STRING("", first.errors);
}

int main(void)
{
    UNITY_BEGIN();
#ifdef CRISPLIB_LOGO_INI
    RUN_TEST(test_ini_request_is_scoped_to_one_program);
#endif
#ifdef CRISPLIB_LOGO_BASE64
    RUN_TEST(test_base64_request_is_scoped_to_one_program);
#endif
#ifdef CRISPLIB_LOGO_BASE64_ENCODE
    RUN_TEST(test_base64_encode_request_is_scoped_to_one_program);
#endif
#ifdef CRISPLIB_LOGO_JSON
    RUN_TEST(test_json_staging_and_tokens_are_scoped_to_one_program);
#endif
    RUN_TEST(test_successive_runs_reset_workspace_random_and_caught_error);
    RUN_TEST(test_error_then_success_unwinds_procedure_and_is_fail_fast);
    RUN_TEST(test_two_sessions_route_callbacks_and_retire_old_output);
    RUN_TEST(test_stop_reaches_empty_forever_and_cannot_be_caught);
    RUN_TEST(test_poll_budget_stops_work_and_resets_for_next_run);
    RUN_TEST(test_stop_uses_current_run_identity_and_rejects_retired_id);
    RUN_TEST(test_output_budget_bounds_delivery_and_resets);
    RUN_TEST(test_output_sink_failure_stops_and_recovers);
    RUN_TEST(test_callbacks_cannot_reenter_or_destroy_active_session);
    RUN_TEST(test_input_time_sleep_and_turtle_use_supplied_devices);
    RUN_TEST(test_elapsed_budget_handles_clock_wrap);
    RUN_TEST(test_each_session_binds_its_clock_before_starting_elapsed_budget);
    RUN_TEST(test_file_streams_close_after_error_and_stop);
    RUN_TEST(test_null_storage_does_not_grant_filesystem_access);
    RUN_TEST(test_explicit_source_length_and_nul_refusal);
    RUN_TEST(test_file_source_preserves_program_input_and_caller_ownership);
    RUN_TEST(test_default_console_streams_receive_output_and_diagnostics);
    RUN_TEST(test_incomplete_source_and_interactive_debug_do_not_poison_next_run);
    return UNITY_END();
}
