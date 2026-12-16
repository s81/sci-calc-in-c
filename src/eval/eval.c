// Evaluation of expressions, and the session's names.
#include "session.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Nested evaluations, not counting tail calls. Fits well inside EVAL_STACK_BYTES.
enum { DEPTH_LIMIT = 100000, HEAP_LIMIT = 1 << 30 };

size_t session_free([[owner]] Session *session)
{
    if (session->plot.serial)
        value_release(&session->heap, session->plotted);
    for (size_t i = 0; i < session->count; i++) {
        value_release(&session->heap, session->globals[i].value);
        free(session->globals[i].name);
    }
    free(session->globals);
    free(session->library_folder);
    size_t leaked = session->heap.live;
    free(session);
    return leaked;
}

Session *session_new(void)
{
    [[owner]] Session *session = calloc(1, sizeof *session);
    if (!session)
        return nullptr;
    session->heap.limit = HEAP_LIMIT;
    if (!register_core(session)) {
        session_free(session);
        return nullptr;
    }
    return session;
}

void session_stop(Session *session) { atomic_store(&session->stop, true); }

bool fail(Session *session, const Node *node, const char *format, ...)
{
    Error *error = &session->error;
    error->line = node ? node->line : 0;
    error->column = node ? node->column : 0;
    snprintf(error->file, sizeof error->file, "%s", node && node->file ? node->file : "");
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(error->message, sizeof error->message, format, arguments);
    va_end(arguments);
    return false;
}

static Global *find_global(const Session *session, const char *name)
{
    for (size_t i = 0; i < session->count; i++)
        if (strcmp(session->globals[i].name, name) == 0)
            return &session->globals[i];
    return nullptr;
}

bool define_global(Session *session, const Node *node, const char *name, Value value)
{
    Global *global = find_global(session, name);
    if (global) {
        value_release(&session->heap, global->value);
        global->value = value;
        return true;
    }
    Global *grown = realloc(session->globals, (session->count + 1) * sizeof *grown);
    if (grown)
        session->globals = grown;
    char *copy = grown ? strdup(name) : nullptr;
    if (!copy) {
        value_release(&session->heap, value);
        return fail(session, node, "out of memory");
    }
    session->globals[session->count++] = (Global){copy, value};
    return true;
}

bool session_add_function(Session *session, const MathFunction *function)
{
    return define_global(session, nullptr, function->name,
                         (Value){VALUE_BUILTIN, .builtin = function});
}

bool session_add_method(Session *session, const NumericMethod *method)
{
    return define_global(session, nullptr, method->name, (Value){VALUE_METHOD, .method = method});
}

bool session_add_constant(Session *session, const char *name, double value)
{
    return define_global(session, nullptr, name, (Value){VALUE_NUMBER, .number = value});
}

static bool lookup(Session *session, const Node *node, const Env *env, Value *result)
{
    for (; env; env = env->next) {
        if (strcmp(env->name, node->name) == 0) {
            *result = value_retain(env->value);
            return true;
        }
    }
    const Global *global = find_global(session, node->name);
    if (!global)
        return fail(session, node, "unknown name \"%s\"", node->name);
    *result = value_retain(global->value);
    return true;
}

static bool is_number(Value value) { return value.kind == VALUE_NUMBER || value.kind == VALUE_DECIMAL; }

static bool combine(Session *session, const Node *node, Value left, Value right, Value *result);

// Recursion is bounded by VALUE_DEPTH_LIMIT, but shared lists can hold
// exponentially many leaves, so the stop flag is checked. Functions cannot be
// compared.
static bool values_equal(Session *session, const Node *node, Value a, Value b, bool *equal)
{
    if (atomic_load(&session->stop))
        return fail(session, nullptr, "stopped");
    if (a.kind == VALUE_NUMBER && b.kind == VALUE_NUMBER) {
        *equal = a.number == b.number;
        return true;
    }
    // These kinds have their own comparison, the same as outside a list.
    if ((is_number(a) && is_number(b)) || a.kind == VALUE_COMPLEX || b.kind == VALUE_COMPLEX ||
        a.kind == VALUE_MATRIX || b.kind == VALUE_MATRIX) {
        Node comparison = *node;
        comparison.op = OP_EQUAL;
        Value result;
        if (!combine(session, &comparison, a, b, &result))
            return false;
        *equal = result.boolean;
        return true;
    }
    if (a.kind == b.kind && a.kind == VALUE_BOOL) {
        *equal = a.boolean == b.boolean;
        return true;
    }
    if (a.kind == b.kind && a.kind == VALUE_STRING) {
        *equal = strcmp(a.string->text, b.string->text) == 0;
        return true;
    }
    if (a.kind != b.kind || a.kind != VALUE_LIST)
        return fail(session, node, "can only compare two values of the same type of data");
    *equal = a.list->count == b.list->count;
    for (size_t i = 0; *equal && i < a.list->count; i++)
        if (!values_equal(session, node, a.list->items[i], b.list->items[i], equal))
            return false;
    return true;
}

static bool equality(Session *session, const Node *node, Value left, Value right, Value *result)
{
    bool equal;
    if (!values_equal(session, node, left, right, &equal))
        return false;
    *result = (Value){VALUE_BOOL, .boolean = equal == (node->op == OP_EQUAL)};
    return true;
}

static Value arithmetic(Operator op, double a, double b)
{
    switch (op) {
    case OP_ADD: return (Value){VALUE_NUMBER, .number = a + b};
    case OP_SUBTRACT: return (Value){VALUE_NUMBER, .number = a - b};
    case OP_MULTIPLY: return (Value){VALUE_NUMBER, .number = a * b};
    case OP_DIVIDE: return (Value){VALUE_NUMBER, .number = a / b};
    case OP_POWER: return (Value){VALUE_NUMBER, .number = pow(a, b)};
    case OP_LESS: return (Value){VALUE_BOOL, .boolean = a < b};
    case OP_LESS_EQUAL: return (Value){VALUE_BOOL, .boolean = a <= b};
    case OP_GREATER: return (Value){VALUE_BOOL, .boolean = a > b};
    default: return (Value){VALUE_BOOL, .boolean = a >= b};
    }
}

static bool combine(Session *session, const Node *node, Value left, Value right, Value *result)
{
    if (left.kind == VALUE_MATRIX || right.kind == VALUE_MATRIX)
        return matrix_binary(session, node, left, right, result);
    if (left.kind == VALUE_COMPLEX || right.kind == VALUE_COMPLEX)
        return complex_binary(session, node, left, right, result);
    bool compares = node->op == OP_EQUAL || node->op == OP_NOT_EQUAL;
    bool numbers = is_number(left) && is_number(right);
    // There is no decimal power: ^ works on doubles.
    if (numbers && node->op != OP_POWER &&
        (left.kind == VALUE_DECIMAL || right.kind == VALUE_DECIMAL))
        return decimal_binary(session, node, left, right, result);
    if (compares)
        return equality(session, node, left, right, result);
    double a, b;
    if (!value_real(left, &a))
        return fail(session, node->left, "expected a number");
    if (!value_real(right, &b))
        return fail(session, node->right, "expected a number");
    *result = arithmetic(node->op, a, b);
    return true;
}

static bool evaluate_binary(Session *session, const Node *node, Env *env, Value *result)
{
    Value left, right;
    if (!evaluate(session, node->left, env, &left))
        return false;
    if (!evaluate(session, node->right, env, &right)) {
        value_release(&session->heap, left);
        return false;
    }
    bool ok = combine(session, node, left, right, result);
    value_release(&session->heap, left);
    value_release(&session->heap, right);
    return ok;
}

static bool evaluate_negate(Session *session, const Node *node, Env *env, Value *result)
{
    Value value;
    if (!evaluate(session, node->left, env, &value))
        return false;
    if (value.kind == VALUE_DECIMAL) {
        *result = decimal_negate(value);
        return true;
    }
    if (value.kind == VALUE_COMPLEX) {
        *result = (Value){VALUE_COMPLEX, .complex = {-value.complex.re, -value.complex.im}};
        return true;
    }
    if (value.kind == VALUE_MATRIX) {
        *result = matrix_negated(session, value.matrix);
        value_release(&session->heap, value);
        return result->kind == VALUE_MATRIX || fail(session, node, "out of memory");
    }
    if (value.kind != VALUE_NUMBER) {
        value_release(&session->heap, value);
        return fail(session, node->left, "expected a number");
    }
    *result = (Value){VALUE_NUMBER, .number = -value.number};
    return true;
}

static bool evaluate_list(Session *session, const Node *node, Env *env, Value *result)
{
    List *list = list_new(&session->heap, node->item_count);
    if (!list)
        return fail(session, node, "out of memory");
    Value value = {VALUE_LIST, .list = list};
    for (size_t i = 0; i < node->item_count; i++) {
        if (!evaluate(session, node->items[i], env, &list->items[i])) {
            value_release(&session->heap, value);
            return false;
        }
    }
    if (!list_seal(list)) {
        value_release(&session->heap, value);
        return fail(session, node, "value is nested too deeply");
    }
    *result = value;
    return true;
}

static bool evaluate_lambda(Session *session, const Node *node, Env *env, Value *result)
{
    if (env)
        env->refs++;
    Function *function = function_new(&session->heap, node, node->code, env);
    if (!function)
        return fail(session, node, "out of memory");
    Value value = {VALUE_FUNCTION, .function = function};
    if (function->depth > VALUE_DEPTH_LIMIT) {
        value_release(&session->heap, value);
        return fail(session, node, "value is nested too deeply");
    }
    *result = value;
    return true;
}

// Binds the parameters on top of the bindings the function captured.
static bool bind(Session *session, const Node *at, const Function *function, size_t count,
                 const Value *arguments, Env **frame)
{
    const Node *definition = function->definition;
    if (count != definition->item_count)
        return fail(session, at, "%s%s %zu argument%s, got %zu",
                    definition->name ? definition->name : "", definition->name ? " expects" : "expected",
                    definition->item_count, definition->item_count == 1 ? "" : "s", count);
    *frame = function->captured;
    if (*frame)
        (*frame)->refs++;
    for (size_t i = 0; i < count; i++) {
        *frame = env_bind(&session->heap, definition->items[i]->name, value_retain(arguments[i]),
                          *frame);
        if (!*frame)
            return fail(session, at, "out of memory");
    }
    return true;
}

static bool call_builtin(Session *session, const Node *at, Value function, size_t count,
                         const Value *arguments, Value *result)
{
    if (function.kind == VALUE_CORE)
        return call_core(session, at, function.core, count, arguments, result);
    if (function.kind == VALUE_METHOD)
        return call_method(session, at, function.method, count, arguments, result);
    const MathFunction *builtin = function.builtin;
    size_t arity = builtin->apply ? 1 : 2;
    if (count != arity)
        return fail(session, at, "%s expects %zu argument%s, got %zu", builtin->name, arity,
                    arity == 1 ? "" : "s", count);
    if (arguments[0].kind == VALUE_DECIMAL && builtin->decimal != DECIMAL_AS_DOUBLE) {
        *result = builtin->decimal == DECIMAL_ROOT ? decimal_root(arguments[0])
                                                   : decimal_absolute(arguments[0]);
        return true;
    }
    if (arity == 1 && arguments[0].kind == VALUE_COMPLEX) {
        if (builtin->complex)
            *result = (Value){VALUE_COMPLEX, .complex = builtin->complex(arguments[0].complex)};
        else if (builtin->measure)
            *result = (Value){VALUE_NUMBER, .number = builtin->measure(arguments[0].complex)};
        else
            return fail(session, at, "%s expects a real number", builtin->name);
        return true;
    }
    double x[2] = {};
    for (size_t i = 0; i < count; i++)
        if (!value_real(arguments[i], &x[i]))
            return fail(session, at, "%s expects a number", builtin->name);
    *result = (Value){VALUE_NUMBER,
                      .number = arity == 1 ? builtin->apply(x[0]) : builtin->apply2(x[0], x[1])};
    return true;
}

bool apply(Session *session, const Node *at, Value function, size_t count, const Value *arguments,
           Value *result)
{
    if (atomic_load(&session->stop))
        return fail(session, nullptr, "stopped");
    if (function.kind == VALUE_BUILTIN || function.kind == VALUE_CORE || function.kind == VALUE_METHOD)
        return call_builtin(session, at, function, count, arguments, result);
    if (function.kind != VALUE_FUNCTION)
        return fail(session, at, "expected a function");
    Env *frame;
    if (!bind(session, at, function.function, count, arguments, &frame))
        return false;
    bool ok = evaluate(session, function.function->definition->left, frame, result);
    env_release(&session->heap, frame);
    return ok;
}

// The values of a call's arguments, on the heap only when there are many.
enum { INLINE_ARGUMENTS = 4 };

typedef struct {
    Value inline_values[INLINE_ARGUMENTS];
    Value *values;
    size_t count;
} Arguments;

static void arguments_free(Session *session, Arguments *arguments)
{
    for (size_t i = 0; i < arguments->count; i++)
        value_release(&session->heap, arguments->values[i]);
    if (arguments->values != arguments->inline_values)
        free(arguments->values);
}

static bool arguments_evaluate(Session *session, const Node *call, Env *env, Arguments *arguments)
{
    arguments->count = 0;
    arguments->values = arguments->inline_values;
    if (call->item_count > INLINE_ARGUMENTS) {
        arguments->values = malloc(call->item_count * sizeof *arguments->values);
        if (!arguments->values) {
            arguments->values = arguments->inline_values;
            return fail(session, call, "out of memory");
        }
    }
    for (size_t i = 0; i < call->item_count; i++) {
        if (!evaluate(session, call->items[i], env, &arguments->values[i])) {
            arguments_free(session, arguments);
            return false;
        }
        arguments->count++;
    }
    return true;
}

static void release_function(Session *session, Function *function)
{
    if (function)
        value_release(&session->heap, (Value){VALUE_FUNCTION, .function = function});
}

static bool evaluate_simple(Session *session, const Node *node, Env *env, Value *result)
{
    switch (node->kind) {
    case NODE_NUMBER: *result = (Value){VALUE_NUMBER, .number = node->number}; return true;
    case NODE_BOOL: *result = (Value){VALUE_BOOL, .boolean = node->number != 0}; return true;
    case NODE_STRING: {
        String *string = string_new(&session->heap, node->name, strlen(node->name));
        if (!string)
            return fail(session, node, "out of memory");
        *result = (Value){VALUE_STRING, .string = string};
        return true;
    }
    case NODE_NAME: return lookup(session, node, env, result);
    case NODE_LIST: return evaluate_list(session, node, env, result);
    case NODE_LAMBDA: return evaluate_lambda(session, node, env, result);
    case NODE_IMAGINARY:
        *result = (Value){VALUE_COMPLEX, .complex = {0, node->number}};
        return true;
    case NODE_DECIMAL: *result = decimal_parse(node->name); return true;
    case NODE_NEGATE: return evaluate_negate(session, node, env, result);
    default: return evaluate_binary(session, node, env, result);
    }
}

// Tail positions (if branches, let bodies, calls) continue the loop instead of
// recursing, so tail recursion runs in constant space. env is borrowed.
static bool evaluate_tail(Session *session, const Node *node, Env *env, Value *result)
{
    Env *frame = env;            // bindings in scope, referenced by this loop
    Function *running = nullptr; // keeps the code of node alive after a tail call
    if (frame)
        frame->refs++;
    bool ok = false;

    for (;;) {
        if (atomic_load(&session->stop)) {
            ok = fail(session, nullptr, "stopped");
            break;
        }
        if (node->kind == NODE_IF) {
            Value condition;
            if (!evaluate(session, node->left, frame, &condition))
                break;
            if (condition.kind != VALUE_BOOL) {
                value_release(&session->heap, condition);
                fail(session, node->left, "expected true or false");
                break;
            }
            node = condition.boolean ? node->right : node->other;
        } else if (node->kind == NODE_LET) {
            Value value;
            if (!evaluate(session, node->left, frame, &value))
                break;
            frame = env_bind(&session->heap, node->name, value, frame);
            if (!frame) {
                fail(session, node, "out of memory");
                break;
            }
            node = node->right;
        } else if (node->kind == NODE_CALL) {
            Value callee;
            if (!evaluate(session, node->left, frame, &callee))
                break;
            Arguments arguments;
            if (!arguments_evaluate(session, node, frame, &arguments)) {
                value_release(&session->heap, callee);
                break;
            }
            if (callee.kind != VALUE_FUNCTION) {
                ok = apply(session, node, callee, arguments.count, arguments.values, result);
                arguments_free(session, &arguments);
                value_release(&session->heap, callee);
                break;
            }
            Env *next;
            bool bound = bind(session, node, callee.function, arguments.count, arguments.values, &next);
            arguments_free(session, &arguments);
            if (!bound) {
                value_release(&session->heap, callee);
                break;
            }
            env_release(&session->heap, frame);
            frame = next;
            node = callee.function->definition->left;
            release_function(session, running);
            running = callee.function;
        } else {
            ok = evaluate_simple(session, node, frame, result);
            break;
        }
    }
    env_release(&session->heap, frame);
    release_function(session, running);
    return ok;
}

bool evaluate(Session *session, const Node *node, Env *env, Value *result)
{
    if (session->depth >= DEPTH_LIMIT)
        return fail(session, node, "recursion is too deep");
    session->depth++;
    bool ok = evaluate_tail(session, node, env, result);
    session->depth--;
    return ok;
}
