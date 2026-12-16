#pragma once
#include <stddef.h>

// Stack a thread needs to run a session: the depth limit is chosen to fit in it.
enum { EVAL_STACK_BYTES = 256 * 1024 * 1024 };

typedef struct Session Session;

// What a built-in gives for a decimal argument; the default converts it to double.
typedef enum { DECIMAL_AS_DOUBLE, DECIMAL_ABSOLUTE, DECIMAL_ROOT } DecimalRule;

typedef struct {
    double re, im;
} Complex;

// A function of one or two numbers implemented in C: exactly one of apply and
// apply2 is set. The table must outlive the session.
typedef struct {
    const char *name;
    double (*apply)(double);
    double (*apply2)(double, double);
    DecimalRule decimal;
    // For a complex argument: at most one of these; neither means real only.
    Complex (*complex)(Complex);
    double (*measure)(Complex);
} MathFunction;

// Calls a function of the language from C: x holds its arguments. False if it
// failed or did not give a number.
typedef bool (*RealFunction)(void *context, const double *x, double *y);

// A built-in taking a function, then numbers. run returns null on success, an
// empty string if f failed, or else why it failed. The table must outlive the
// session.
typedef struct {
    const char *name;
    size_t function_arity, number_count; // at most 2 and 3
    const char *(*run)(RealFunction f, void *context, const double *numbers, double *result);
} NumericMethod;

// The plot most recently made by plot().
typedef struct {
    unsigned serial; // changes with every new plot
    double x0, x1;
} Plot;

// Receives one line of output: a statement's result or an error message.
typedef void (*Emit)(void *context, const char *line);

[[nodiscard]] Session *session_new(void);
// Returns the number of runtime objects still alive, which is 0 unless one leaked.
size_t session_free([[owner]] Session *session);
// False if the source had an error; the error line has been emitted.
bool session_run(Session *session, const char *source, Emit emit, void *context);
// Stops the running evaluation. May be called from any thread.
void session_stop(Session *session);
// Where import looks after the importing file's folder; false if out of memory.
bool session_set_library_folder(Session *session, const char *folder);

// False if out of memory.
bool session_add_function(Session *session, const MathFunction *function);
bool session_add_method(Session *session, const NumericMethod *method);
bool session_add_constant(Session *session, const char *name, double value);

// False if nothing has been plotted.
bool session_plot(const Session *session, Plot *plot);
// Writes count (at least 2) values of the plotted function, evenly spaced from
// x0 to x1; NaN where it fails. False if there is no plot or it was stopped.
bool session_sample(Session *session, double x0, double x1, size_t count, double *values);
