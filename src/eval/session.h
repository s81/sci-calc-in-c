#pragma once
// Shared by the files of the evaluator; not part of its interface.
#include "value.h"

#include <stdatomic.h>

typedef struct {
    char *name;
    Value value;
} Global;

typedef struct {
    char *path; // full path of an imported file
    bool loading;
} Import;

// The built-ins of the language. Those from CORE_MATRIX on are in matrix.c.
typedef enum {
    CORE_PLOT, CORE_MAP, CORE_FILTER, CORE_FOLD, CORE_RANGE, CORE_LEN, CORE_GET, CORE_PUSH,
    CORE_COMPLEX,
    CORE_MATRIX, CORE_IDENTITY, CORE_TRANSPOSE, CORE_DET, CORE_INVERSE, CORE_LINSOLVE, CORE_ROWS,
} Core;

struct Session {
    Global *globals;
    size_t count;
    Heap heap;
    int depth;
    atomic_bool stop;
    Error error; // line 0: the error has no position
    Plot plot;   // serial 0: nothing plotted
    Value plotted;
    bool plotting; // a plotted function is running
    char *library_folder;
    Import *imports; // the files of the current session_run
    size_t import_count;
    int import_depth;
};

// Records the error at node (null: no position) and returns false.
bool fail(Session *session, const Node *node, const char *format, ...);
// Takes over value, also when it fails.
bool define_global(Session *session, const Node *node, const char *name, Value value);
bool evaluate(Session *session, const Node *node, Env *env, Value *result);
// Calls any function value; the arguments stay the caller's.
bool apply(Session *session, const Node *at, Value function, size_t count, const Value *arguments,
           Value *result);

bool run_statement(Session *session, Code *code, const Node *node, Emit emit, void *context);
bool run_import(Session *session, const Node *node);

bool register_core(Session *session);
bool call_core(Session *session, const Node *at, int core, size_t count, const Value *arguments,
               Value *result);
const char *core_name(int core);
bool call_method(Session *session, const Node *at, const NumericMethod *method, size_t count,
                 const Value *arguments, Value *result);

Value decimal_parse(const char *digits);
bool decimal_binary(Session *session, const Node *node, Value a, Value b, Value *result);
Value decimal_negate(Value value);
Value decimal_absolute(Value value);
Value decimal_root(Value value);
[[owner]] char *decimal_text(Value value);

bool complex_binary(Session *session, const Node *node, Value left, Value right, Value *result);
bool matrix_binary(Session *session, const Node *node, Value left, Value right, Value *result);
// VALUE_PLOT if out of memory.
Value matrix_negated(Session *session, const Matrix *from);
bool call_matrix(Session *session, const Node *at, int core, const Value *arguments, Value *result);

// The text of a value, or null if out of memory. The caller frees it.
[[owner]] char *format_value(Value value);
