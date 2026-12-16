#pragma once
#include "eval.h"
#include "../syntax/syntax.h"

// Heap objects are immutable and reference counted. They cannot form cycles:
// a binding is made after its value, and globals are looked up by name.
// `live` counts the objects of one session, to detect leaks.

typedef struct {
    size_t refs;
    Program program;
} Code; // a parsed source, kept alive by the functions defined in it

typedef struct {
    size_t refs;
    const Node *definition; // NODE_DEFINE inside code
    Code *code;
} Function;

// VALUE_BUILTIN with a null apply is plot(). VALUE_PLOT is what plot() returns.
typedef enum { VALUE_NUMBER, VALUE_BOOL, VALUE_FUNCTION, VALUE_BUILTIN, VALUE_PLOT } ValueKind;

typedef struct {
    ValueKind kind;
    union {
        double number;
        bool boolean;
        Function *function;
        const MathFunction *builtin;
    };
} Value;

typedef struct Env {
    size_t refs;
    const char *name; // points into the code that made the binding
    Value value;
    struct Env *next;
} Env;

Code *code_new(size_t *live);
void code_release(size_t *live, Code *code);
Function *function_new(size_t *live, const Node *definition, Code *code);
Value value_retain(Value value);
void value_release(size_t *live, Value value);
// Takes over value and next, also when it fails.
Env *env_bind(size_t *live, const char *name, Value value, Env *next);
void env_release(size_t *live, Env *env);
