// Runs one .calc file and compares the output with the .out file beside it.
#include "../src/eval/eval.h"
#include "../src/eval/files.h"
#include "../src/math/builtins.h"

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

// stop*.calc are stopped quickly, which tests session_stop; others may not hang.
enum { STOP_AFTER_MS = 1000, TIMEOUT_MS = 60000 };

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
static bool run_on_thread(Job *job, DWORD patience, bool *timed_out)
{
    HANDLE thread = (HANDLE)_beginthreadex(nullptr, EVAL_STACK_BYTES, run, job,
                                           STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
    if (!thread)
        return false;
    *timed_out = WaitForSingleObject(thread, patience) == WAIT_TIMEOUT;
    if (*timed_out) {
        session_stop(job->session);
        WaitForSingleObject(thread, INFINITE);
    }
    CloseHandle(thread);
    return true;
}

static bool read_file(const char *path, char *buffer, size_t size)
{
    [[owner]] FILE *file = file_open(path, "r");
    if (!file) {
        fprintf(stderr, "runner: cannot read %s\n", path);
        return false;
    }
    size_t n = fread(buffer, 1, size - 1, file);
    buffer[n] = '\0';
    bool complete = !ferror(file) && feof(file);
    file_close(file);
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
    // Imports are relative to the test's folder.
    char folder[1024];
    const char *slash = strrchr(argv[1], '\\');
    snprintf(folder, sizeof folder, "%.*s", slash ? (int)(slash - argv[1]) : 1, slash ? argv[1] : ".");
    bool registered = math_register(session) && session_set_library_folder(session, folder);
    Job job = {session, source, &out};
    bool stop_test = strstr(argv[1], "stop") != nullptr, timed_out = false;
    bool started = registered && run_on_thread(&job, stop_test ? STOP_AFTER_MS : TIMEOUT_MS, &timed_out);
    size_t leaked = session_free(session);
    if (!started)
        return 1;
    if (timed_out && !stop_test) {
        printf("FAIL %s: timed out\n", argv[1]);
        return 1;
    }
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
