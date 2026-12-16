#include "engine.h"
#include "../eval/eval.h"
#include "../math/builtins.h"

#include <process.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>

typedef struct Request {
    struct Request *next;
    char *label; // null: echo the source
    char source[];
} Request;

typedef struct {
    char *data;
    size_t length, capacity;
} Text;

static struct {
    CRITICAL_SECTION lock;
    HANDLE wake, thread;
    Request *first, *last;
    bool quit;
    struct {
        bool pending;
        double x0, x1;
        size_t count;
    } resample;
    unsigned plot_serial; // the last plot announced; used by the worker only
    Session *session;
    Reply reply;
    void *context;
} engine;

// A line that does not fit in memory is dropped; earlier lines are kept.
static void append_line(void *context, const char *line)
{
    Text *text = context;
    size_t length = strlen(line);
    size_t needed = text->length + length + 2;
    if (needed > text->capacity) {
        char *grown = realloc(text->data, needed * 2);
        if (!grown)
            return;
        text->data = grown;
        text->capacity = needed * 2;
    }
    memcpy(text->data + text->length, line, length);
    text->length += length;
    text->data[text->length++] = '\n';
    text->data[text->length] = '\0';
}

static Request *take_request(void)
{
    EnterCriticalSection(&engine.lock);
    Request *request = engine.first;
    if (request) {
        engine.first = request->next;
        if (!engine.first)
            engine.last = nullptr;
    }
    LeaveCriticalSection(&engine.lock);
    return request;
}

void message_free(Message *message)
{
    free(message->text);
    free(message->samples);
    free(message);
}

// A reply that does not fit in memory is dropped.
static void send(Message contents)
{
    Message *message = malloc(sizeof *message);
    if (!message) {
        free(contents.text);
        free(contents.samples);
        return;
    }
    *message = contents;
    engine.reply(engine.context, message);
}

static void request_free(Request *request)
{
    free(request->label);
    free(request);
}

static void evaluate(const char *source, const char *label)
{
    Text text = {};
    size_t size = strlen(source) + 3;
    char *echo = label ? nullptr : malloc(size);
    if (echo)
        snprintf(echo, size, "> %s", source);
    if (label || echo)
        append_line(&text, label ? label : echo);
    free(echo);
    session_run(engine.session, source, append_line, &text);
    if (text.data)
        send((Message){.kind = MESSAGE_TEXT, .text = text.data});

    Plot plot;
    if (session_plot(engine.session, &plot) && plot.serial != engine.plot_serial) {
        engine.plot_serial = plot.serial;
        send((Message){.kind = MESSAGE_NEW_PLOT, .x0 = plot.x0, .x1 = plot.x1});
    }
}

static void sample(double x0, double x1, size_t count)
{
    double *samples = malloc(count * sizeof *samples);
    if (!samples)
        return;
    if (!session_sample(engine.session, x0, x1, count, samples)) {
        free(samples);
        return;
    }
    send((Message){.kind = MESSAGE_SAMPLES, .x0 = x0, .x1 = x1, .samples = samples, .count = count});
}

static unsigned __stdcall work(void *)
{
    for (;;) {
        WaitForSingleObject(engine.wake, INFINITE);
        EnterCriticalSection(&engine.lock);
        bool quit = engine.quit;
        LeaveCriticalSection(&engine.lock);
        if (quit)
            return 0;

        Request *request = take_request();
        if (request) {
            evaluate(request->source, request->label);
            request_free(request);
            continue;
        }
        EnterCriticalSection(&engine.lock);
        bool pending = engine.resample.pending;
        double x0 = engine.resample.x0, x1 = engine.resample.x1;
        size_t count = engine.resample.count;
        engine.resample.pending = false;
        LeaveCriticalSection(&engine.lock);
        if (pending)
            sample(x0, x1, count);
    }
}

// Libraries are in the lib folder beside the exe.
static bool set_library_folder(Session *session)
{
    wchar_t path[MAX_PATH];
    DWORD length = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (!length || length >= MAX_PATH)
        return false;
    wchar_t *name = wcsrchr(path, L'\\');
    if (!name || (size_t)(name - path) + 5 > MAX_PATH)
        return false;
    wcscpy(name, L"\\lib");
    char folder[3 * MAX_PATH];
    return WideCharToMultiByte(CP_UTF8, 0, path, -1, folder, sizeof folder, nullptr, nullptr) &&
           session_set_library_folder(session, folder);
}

bool engine_start(Reply reply, void *context)
{
    engine.reply = reply;
    engine.context = context;
    engine.session = session_new();
    if (!engine.session || !math_register(engine.session) ||
        !set_library_folder(engine.session))
        return false;
    InitializeCriticalSection(&engine.lock);
    engine.wake = CreateSemaphoreW(nullptr, 0, 0x7FFFFFFF, nullptr);
    if (!engine.wake)
        return false;
    engine.thread = (HANDLE)_beginthreadex(nullptr, EVAL_STACK_BYTES, work, nullptr,
                                           STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
    return engine.thread != nullptr;
}

bool engine_eval(const char *source, const char *label)
{
    size_t size = strlen(source) + 1;
    Request *request = malloc(sizeof *request + size);
    if (!request)
        return false;
    request->next = nullptr;
    request->label = label ? strdup(label) : nullptr;
    if (label && !request->label) {
        free(request);
        return false;
    }
    memcpy(request->source, source, size);
    EnterCriticalSection(&engine.lock);
    if (engine.last)
        engine.last->next = request;
    else
        engine.first = request;
    engine.last = request;
    LeaveCriticalSection(&engine.lock);
    ReleaseSemaphore(engine.wake, 1, nullptr);
    return true;
}

void engine_resample(double x0, double x1, size_t count)
{
    EnterCriticalSection(&engine.lock);
    engine.resample.pending = true;
    engine.resample.x0 = x0;
    engine.resample.x1 = x1;
    engine.resample.count = count;
    LeaveCriticalSection(&engine.lock);
    ReleaseSemaphore(engine.wake, 1, nullptr);
}

void engine_stop(void) { session_stop(engine.session); }

void engine_shutdown(void)
{
    engine_stop();
    EnterCriticalSection(&engine.lock);
    engine.quit = true;
    LeaveCriticalSection(&engine.lock);
    ReleaseSemaphore(engine.wake, 1, nullptr);
    // Repeated because a run that was just starting clears the stop flag.
    while (WaitForSingleObject(engine.thread, 50) == WAIT_TIMEOUT)
        engine_stop();
    CloseHandle(engine.thread);
    CloseHandle(engine.wake);
    for (Request *request = take_request(); request; request = take_request())
        request_free(request);
    DeleteCriticalSection(&engine.lock);
    session_free(engine.session);
}
