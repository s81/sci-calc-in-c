#include "engine.h"
#include "../eval/eval.h"

#include <process.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

typedef struct Request {
    struct Request *next;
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

static Request *take_request(bool *quit)
{
    EnterCriticalSection(&engine.lock);
    Request *request = engine.first;
    if (request) {
        engine.first = request->next;
        if (!engine.first)
            engine.last = nullptr;
    }
    *quit = engine.quit;
    LeaveCriticalSection(&engine.lock);
    return request;
}

static unsigned __stdcall work(void *)
{
    for (;;) {
        WaitForSingleObject(engine.wake, INFINITE);
        bool quit;
        Request *request = take_request(&quit);
        if (quit) {
            free(request);
            return 0;
        }
        if (!request)
            continue;
        Text text = {};
        char echo[8];
        snprintf(echo, sizeof echo, "> ");
        size_t size = strlen(request->source) + sizeof echo;
        char *first = malloc(size);
        if (first) {
            snprintf(first, size, "%s%s", echo, request->source);
            append_line(&text, first);
            free(first);
        }
        session_run(engine.session, request->source, append_line, &text);
        free(request);
        if (text.data)
            engine.reply(engine.context, text.data);
    }
}

bool engine_start(Reply reply, void *context)
{
    engine.reply = reply;
    engine.context = context;
    engine.session = session_new();
    if (!engine.session)
        return false;
    InitializeCriticalSection(&engine.lock);
    engine.wake = CreateSemaphoreW(nullptr, 0, 0x7FFFFFFF, nullptr);
    if (!engine.wake)
        return false;
    engine.thread = (HANDLE)_beginthreadex(nullptr, EVAL_STACK_BYTES, work, nullptr,
                                           STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
    return engine.thread != nullptr;
}

bool engine_eval(const char *source)
{
    size_t size = strlen(source) + 1;
    Request *request = malloc(sizeof *request + size);
    if (!request)
        return false;
    request->next = nullptr;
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
    bool quit;
    for (Request *request = take_request(&quit); request; request = take_request(&quit))
        free(request);
    DeleteCriticalSection(&engine.lock);
    session_free(engine.session);
}
