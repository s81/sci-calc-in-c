#pragma once

typedef struct Session Session;

// Receives one line of output: a statement's result or an error message.
typedef void (*Emit)(void *context, const char *line);

[[nodiscard]] Session *session_new(void);
void session_free([[owner]] Session *session);
// False if the source had an error; the error line has been emitted.
bool session_run(Session *session, const char *source, Emit emit, void *context);
