#pragma once

// Owns the session on a worker thread so evaluation cannot freeze the window.

// Called on the worker thread. The receiver owns text and frees it.
// text is UTF-8: the echoed source, then one line per result or error.
typedef void (*Reply)(void *context, char *text);

bool engine_start(Reply reply, void *context);
// Queues source for evaluation; replies arrive in request order.
bool engine_eval(const char *source);
// Stops the running evaluation; queued ones still run.
void engine_stop(void);
void engine_shutdown(void);
