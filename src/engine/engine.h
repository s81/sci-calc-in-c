#pragma once
#include <stddef.h>

// Owns the session on a worker thread so evaluation cannot freeze the window.

typedef enum {
    MESSAGE_TEXT,     // text: UTF-8, the echoed source, then one line per result
    MESSAGE_NEW_PLOT, // plot() ran: the range x0..x1 can now be sampled
    MESSAGE_SAMPLES,  // samples[count] evenly spaced from x0 to x1
} MessageKind;

typedef struct {
    MessageKind kind;
    char *text;
    double x0, x1;
    double *samples;
    size_t count;
} Message;

// Called on the worker thread. The receiver frees it with message_free.
typedef void (*Reply)(void *context, Message *message);

bool engine_start(Reply reply, void *context);
// Queues source for evaluation; replies arrive in request order. The reply
// starts with label, or with the source after "> " if label is null.
bool engine_eval(const char *source, const char *label);
// Asks for samples of the current plot. Only the latest request is kept.
void engine_resample(double x0, double x1, size_t count);
// Stops the running evaluation; queued ones still run.
void engine_stop(void);
void engine_shutdown(void);
void message_free(Message *message);
