// Runs one .calc file and compares the output with the .out file beside it.
#include "../src/eval/eval.h"

#include <process.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>


typedef struct {
    char text[16384];
    size_t length;
} Output;

static void collect(void *context, const char *line)
{
    Output *out = context;
    int n = snprintf(out->text + out->length, sizeof out->text - out->length, "%s\n", line);
    if (n < 0 || (size_t)n >= sizeof out->text - out->length) {
        fputs("runner: output too long\n", stderr);
        exit(1);
    }
    out->length += (size_t)n;
}

// A test still running after this long is stopped, which tests session_stop.
enum { PATIENCE_MS = 2000 };

typedef struct {
    Session *session;
    const char *source;
    Output *out;
} Job;

static unsigned __stdcall run(void *argument)
{
    Job *job = argument;
    session_run(job->session, job->source, collect, job->out);
    return 0;
}

// Runs on a thread with the same stack as the app's, so depth limits are real.
static bool run_on_thread(Job *job)
{
    HANDLE thread = (HANDLE)_beginthreadex(nullptr, EVAL_STACK_BYTES, run, job,
                                           STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
    if (!thread)
        return false;
    if (WaitForSingleObject(thread, PATIENCE_MS) == WAIT_TIMEOUT) {
        session_stop(job->session);
        WaitForSingleObject(thread, INFINITE);
    }
    CloseHandle(thread);
    return true;
}

static bool read_file(const char *path, char *buffer, size_t size)
{
    FILE *file = fopen(path, "r");
    if (!file) {
        fprintf(stderr, "runner: cannot read %s\n", path);
        return false;
    }
    size_t n = fread(buffer, 1, size - 1, file);
    buffer[n] = '\0';
    bool complete = !ferror(file) && feof(file);
    fclose(file);
    return complete;
}

int main(int argc, char **argv)
{
    static char source[16384], expected[16384];
    static Output out;
    char expected_path[1024];

    if (argc != 2) {
        fputs("usage: runner file.calc\n", stderr);
        return 2;
    }
    const char *dot = strrchr(argv[1], '.');
    if (!dot)
        return 2;
    snprintf(expected_path, sizeof expected_path, "%.*s.out", (int)(dot - argv[1]), argv[1]);
    if (!read_file(argv[1], source, sizeof source) || !read_file(expected_path, expected, sizeof expected))
        return 1;

    [[owner]] Session *session = session_new();
    if (!session)
        return 1;
    Job job = {session, source, &out};
    bool started = run_on_thread(&job);
    size_t leaked = session_free(session);
    if (!started)
        return 1;
    if (leaked) {
        printf("FAIL %s: %zu objects leaked\n", argv[1], leaked);
        return 1;
    }

    if (strcmp(out.text, expected) != 0) {
        printf("FAIL %s\n--- expected\n%s--- got\n%s", argv[1], expected, out.text);
        return 1;
    }
    printf("ok   %s\n", argv[1]);
    return 0;
}
