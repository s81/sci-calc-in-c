#pragma once
#include "eval.h"
#include "../syntax/syntax.h"
#include "../../third_party/tcc_decimal.h"

// Heap objects are immutable and reference counted. They cannot form cycles:
// a binding is made after its value, and globals are looked up by name.
// Releasing recurses into nested values, so their depth is limited.

enum { VALUE_DEPTH_LIMIT = 1000 };

typedef struct {
    size_t live;  // objects alive, to detect leaks
    size_t bytes; // memory held by strings, lists, functions and bindings
    size_t limit;
} Heap;

typedef struct {
    size_t refs;
    Program program;
} Code; // a parsed source, kept alive by the functions defined in it

typedef struct Function Function;
typedef struct List List;
typedef struct String String;
typedef struct Matrix Matrix;

// VALUE_PLOT is what plot() returns.
typedef enum {
    VALUE_NUMBER,
    VALUE_BOOL,
    VALUE_DECIMAL,
    VALUE_COMPLEX,
    VALUE_PLOT,
    VALUE_BUILTIN, // a MathFunction
    VALUE_CORE,    // a built-in of the language, see library.c
    VALUE_METHOD,  // a NumericMethod
    VALUE_STRING,  // this and the kinds below are on the heap
    VALUE_LIST,
    VALUE_FUNCTION,
    VALUE_MATRIX,
} ValueKind;

typedef struct {
    ValueKind kind;
    union {
        double number;
        bool boolean;
        tcc_dec128 decimal;
        Complex complex;
        Matrix *matrix;
        int core;
        const MathFunction *builtin;
        const NumericMethod *method;
        String *string;
        List *list;
        Function *function;
    };
} Value;

typedef struct Env {
    size_t refs;
    const char *name; // points into the code that made the binding
    Value value;
    struct Env *next;
    int depth; // of the deepest value from here on
} Env;

struct String {
    size_t refs, length;
    char text[];
};

struct List {
    size_t refs, count;
    int depth;
    Value items[];
};

struct Matrix {
    size_t refs, rows, columns;
    double cells[]; // row by row
};

struct Function {
    size_t refs;
    const Node *definition; // NODE_DEFINE or NODE_LAMBDA inside code
    Code *code;
    Env *captured; // bindings in scope where a lambda was made
    int depth;
};

// The constructors return null when memory or the limit is exhausted.
Code *code_new(Heap *heap);
void code_release(Heap *heap, Code *code);
// Takes over captured, also when it fails.
Function *function_new(Heap *heap, const Node *definition, Code *code, Env *captured);
String *string_new(Heap *heap, const char *text, size_t length);
// The items start as numbers; fill them before use, then call list_seal.
List *list_new(Heap *heap, size_t count);
// Sets the depth from the items; false if it is over the limit.
bool list_seal(List *list);

// The value as a double, if it is a number of either kind.
bool value_real(Value value, double *real);

// The cells start undefined.
Matrix *matrix_new(Heap *heap, size_t rows, size_t columns);

int value_depth(Value value);
Value value_retain(Value value);
void value_release(Heap *heap, Value value);
// Takes over value and next, also when it fails.
Env *env_bind(Heap *heap, const char *name, Value value, Env *next);
void env_release(Heap *heap, Env *env);
