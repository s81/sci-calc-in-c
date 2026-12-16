#pragma once
#include <stddef.h>

// Stack a thread needs to run a session: the depth limit is chosen to fit in it.
enum { EVAL_STACK_BYTES = 256 * 1024 * 1024 };

typedef struct Session Session;

// Receives one line of output: a statement's result or an error message.
typedef void (*Emit)(void *context, const char *line);

[[nodiscard]] Session *session_new(void);
// Returns the number of runtime objects still alive, which is 0 unless one leaked.
size_t session_free([[owner]] Session *session);
// False if the source had an error; the error line has been emitted.
bool session_run(Session *session, const char *source, Emit emit, void *context);
// Stops the running evaluation. May be called from any thread.
void session_stop(Session *session);
