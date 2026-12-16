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

static bool number_operand(Session *session, const Node *node, Env *env, double *number)
{
    Value value;
    if (!evaluate(session, node, env, &value))
        return false;
    if (value.kind != VALUE_NUMBER) {
        value_release(&session->heap, value);
        return fail(session, node, "expected a number");
    }
    *number = value.number;
    return true;
}

// Recursion is bounded by VALUE_DEPTH_LIMIT. Functions cannot be compared.
static bool values_equal(Value a, Value b, bool *comparable)
{
    if (a.kind != b.kind || a.kind == VALUE_FUNCTION || a.kind == VALUE_BUILTIN ||
        a.kind == VALUE_CORE || a.kind == VALUE_METHOD || a.kind == VALUE_PLOT) {
        *comparable = false;
        return false;
    }
    if (a.kind == VALUE_NUMBER)
        return a.number == b.number;
    if (a.kind == VALUE_BOOL)
        return a.boolean == b.boolean;
    if (a.kind == VALUE_STRING)
        return strcmp(a.string->text, b.string->text) == 0;
    if (a.list->count != b.list->count)
        return false;
    for (size_t i = 0; i < a.list->count; i++)
        if (!values_equal(a.list->items[i], b.list->items[i], comparable))
            return false;
    return true;
}

static bool evaluate_equality(Session *session, const Node *node, Env *env, Value *result)
{
    Value left, right;
    if (!evaluate(session, node->left, env, &left))
        return false;
    if (!evaluate(session, node->right, env, &right)) {
        value_release(&session->heap, left);
        return false;
    }
    bool comparable = true;
    bool equal = values_equal(left, right, &comparable);
    value_release(&session->heap, left);
    value_release(&session->heap, right);
    if (!comparable)
        return fail(session, node, "can only compare two values of the same type of data");
    *result = (Value){VALUE_BOOL, .boolean = equal == (node->op == OP_EQUAL)};
    return true;
}

static bool evaluate_binary(Session *session, const Node *node, Env *env, Value *result)
{
    if (node->op == OP_EQUAL || node->op == OP_NOT_EQUAL)
        return evaluate_equality(session, node, env, result);
    double a, b;
    if (!number_operand(session, node->left, env, &a) || !number_operand(session, node->right, env, &b))
        return false;
    switch (node->op) {
    case OP_ADD: *result = (Value){VALUE_NUMBER, .number = a + b}; break;
    case OP_SUBTRACT: *result = (Value){VALUE_NUMBER, .number = a - b}; break;
    case OP_MULTIPLY: *result = (Value){VALUE_NUMBER, .number = a * b}; break;
    case OP_DIVIDE: *result = (Value){VALUE_NUMBER, .number = a / b}; break;
    case OP_POWER: *result = (Value){VALUE_NUMBER, .number = pow(a, b)}; break;
    case OP_LESS: *result = (Value){VALUE_BOOL, .boolean = a < b}; break;
    case OP_LESS_EQUAL: *result = (Value){VALUE_BOOL, .boolean = a <= b}; break;
    case OP_GREATER: *result = (Value){VALUE_BOOL, .boolean = a > b}; break;
    default: *result = (Value){VALUE_BOOL, .boolean = a >= b}; break;
    }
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
    for (size_t i = 0; i < count; i++)
        if (arguments[i].kind != VALUE_NUMBER)
            return fail(session, at, "%s expects a number", builtin->name);
    double x = arguments[0].number;
    *result = (Value){VALUE_NUMBER, .number = arity == 1 ? builtin->apply(x)
                                                         : builtin->apply2(x, arguments[1].number)};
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
    case NODE_NEGATE: {
        double number;
        if (!number_operand(session, node->left, env, &number))
            return false;
        *result = (Value){VALUE_NUMBER, .number = -number};
        return true;
    }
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
