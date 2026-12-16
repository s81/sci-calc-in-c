#include "eval.h"
#include "value.h"

#include <math.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const MathFunction PLOT = {"plot", nullptr};

// Nested evaluations, not counting tail calls. Fits well inside EVAL_STACK_BYTES.
enum { DEPTH_LIMIT = 100000 };

typedef struct {
    char *name;
    Value value;
} Global;

struct Session {
    Global *globals;
    size_t count;
    size_t live;
    int depth;
    atomic_bool stop;
    Error error; // line 0: the error has no position
    Plot plot;   // serial 0: nothing plotted
    Value plotted;
};

size_t session_free([[owner]] Session *session)
{
    if (session->plot.serial)
        value_release(&session->live, session->plotted);
    for (size_t i = 0; i < session->count; i++) {
        value_release(&session->live, session->globals[i].value);
        free(session->globals[i].name);
    }
    free(session->globals);
    size_t leaked = session->live;
    free(session);
    return leaked;
}

void session_stop(Session *session) { atomic_store(&session->stop, true); }

// Records the error and returns false. A null node means no position.
static bool fail(Session *session, const Node *node, const char *format, ...)
{
    session->error.line = node ? node->line : 0;
    session->error.column = node ? node->column : 0;
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(session->error.message, sizeof session->error.message, format, arguments);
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

// Takes over value, also when it fails.
static bool define_global(Session *session, const Node *node, Value value)
{
    Global *global = find_global(session, node->name);
    if (global) {
        value_release(&session->live, global->value);
        global->value = value;
        return true;
    }
    Global *grown = realloc(session->globals, (session->count + 1) * sizeof *grown);
    if (grown)
        session->globals = grown;
    char *name = grown ? strdup(node->name) : nullptr;
    if (!name) {
        value_release(&session->live, value);
        return fail(session, node, "out of memory");
    }
    session->globals[session->count++] = (Global){name, value};
    return true;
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

Session *session_new(void)
{
    [[owner]] Session *session = calloc(1, sizeof *session);
    if (!session)
        return nullptr;
    if (!session_add_function(session, &PLOT)) {
        session_free(session);
        return nullptr;
    }
    return session;
}

static bool add_global(Session *session, const char *name, Value value)
{
    Node node = {.name = (char *)name};
    return define_global(session, &node, value);
}

bool session_add_function(Session *session, const MathFunction *function)
{
    return add_global(session, function->name, (Value){VALUE_BUILTIN, .builtin = function});
}

bool session_add_constant(Session *session, const char *name, double value)
{
    return add_global(session, name, (Value){VALUE_NUMBER, .number = value});
}

static bool evaluate(Session *session, const Node *node, Env *env, Value *result);

static bool number_operand(Session *session, const Node *node, Env *env, double *number)
{
    Value value;
    if (!evaluate(session, node, env, &value))
        return false;
    if (value.kind != VALUE_NUMBER) {
        value_release(&session->live, value);
        return fail(session, node, "expected a number");
    }
    *number = value.number;
    return true;
}

static bool evaluate_equality(Session *session, const Node *node, Env *env, Value *result)
{
    Value left, right;
    if (!evaluate(session, node->left, env, &left))
        return false;
    if (!evaluate(session, node->right, env, &right)) {
        value_release(&session->live, left);
        return false;
    }
    bool comparable = left.kind == right.kind && left.kind != VALUE_FUNCTION;
    bool equal = comparable && (left.kind == VALUE_NUMBER ? left.number == right.number
                                                          : left.boolean == right.boolean);
    value_release(&session->live, left);
    value_release(&session->live, right);
    if (!comparable)
        return fail(session, node, "can only compare two numbers or two booleans");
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

static bool takes_one_argument(Value function)
{
    if (function.kind == VALUE_BUILTIN)
        return function.builtin->apply != nullptr;
    return function.kind == VALUE_FUNCTION && function.function->definition->item_count == 1;
}

// Calls a one-argument function from C; a non-number result is an error.
static bool apply_number(Session *session, Value function, double x, double *y)
{
    if (function.kind == VALUE_BUILTIN) {
        *y = function.builtin->apply(x);
        return true;
    }
    const Node *definition = function.function->definition;
    Env *frame = env_bind(&session->live, definition->items[0]->name,
                          (Value){VALUE_NUMBER, .number = x}, nullptr);
    if (!frame)
        return fail(session, definition, "out of memory");
    bool ok = number_operand(session, definition->left, frame, y);
    env_release(&session->live, frame);
    return ok;
}

// A function that fails everywhere is reported rather than drawn as nothing.
static bool check_plottable(Session *session, Value function, double x0, double x1)
{
    enum { PROBES = 5 };
    for (int i = 0; i < PROBES; i++) {
        double y;
        if (apply_number(session, function, x0 + (x1 - x0) * i / (PROBES - 1), &y))
            return true;
        if (atomic_load(&session->stop))
            break;
    }
    return false;
}

static bool evaluate_plot(Session *session, const Node *call, Env *env, Value *result)
{
    if (call->item_count != 3)
        return fail(session, call, "plot expects 3 arguments, got %zu", call->item_count);
    Value function;
    if (!evaluate(session, call->items[0], env, &function))
        return false;
    double x0, x1;
    bool ok = number_operand(session, call->items[1], env, &x0) &&
              number_operand(session, call->items[2], env, &x1);
    if (ok && !takes_one_argument(function))
        ok = fail(session, call->items[0], "expected a function of one number");
    if (ok && !(isfinite(x0) && isfinite(x1) && x0 < x1))
        ok = fail(session, call->items[1], "expected a range with start below end");
    ok = ok && check_plottable(session, function, x0, x1);
    if (!ok) {
        value_release(&session->live, function);
        return false;
    }
    if (session->plot.serial)
        value_release(&session->live, session->plotted);
    session->plotted = function;
    session->plot = (Plot){session->plot.serial + 1, x0, x1};
    *result = (Value){.kind = VALUE_PLOT};
    return true;
}

static bool evaluate_builtin(Session *session, const Node *call, const MathFunction *builtin,
                             Env *env, Value *result)
{
    if (!builtin->apply)
        return evaluate_plot(session, call, env, result);
    if (call->item_count != 1)
        return fail(session, call, "%s expects 1 argument, got %zu", builtin->name, call->item_count);
    double x;
    if (!number_operand(session, call->items[0], env, &x))
        return false;
    *result = (Value){VALUE_NUMBER, .number = builtin->apply(x)};
    return true;
}

// Evaluates the arguments in the caller's env and binds them for the callee.
static bool bind_arguments(Session *session, const Node *call, const Function *function, Env *env,
                           Env **frame)
{
    const Node *definition = function->definition;
    if (call->item_count != definition->item_count)
        return fail(session, call, "%s expects %zu argument%s, got %zu", definition->name,
                    definition->item_count, definition->item_count == 1 ? "" : "s",
                    call->item_count);
    *frame = nullptr;
    for (size_t i = 0; i < call->item_count; i++) {
        Value value;
        if (!evaluate(session, call->items[i], env, &value)) {
            env_release(&session->live, *frame);
            return false;
        }
        *frame = env_bind(&session->live, definition->items[i]->name, value, *frame);
        if (!*frame)
            return fail(session, call, "out of memory");
    }
    return true;
}

static void release_function(Session *session, Function *function)
{
    if (function)
        value_release(&session->live, (Value){VALUE_FUNCTION, .function = function});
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
                value_release(&session->live, condition);
                fail(session, node->left, "expected true or false");
                break;
            }
            node = condition.boolean ? node->right : node->other;
        } else if (node->kind == NODE_LET) {
            Value value;
            if (!evaluate(session, node->left, frame, &value))
                break;
            frame = env_bind(&session->live, node->name, value, frame);
            if (!frame) {
                fail(session, node, "out of memory");
                break;
            }
            node = node->right;
        } else if (node->kind == NODE_CALL) {
            Value callee;
            if (!evaluate(session, node->left, frame, &callee))
                break;
            if (callee.kind == VALUE_BUILTIN) {
                ok = evaluate_builtin(session, node, callee.builtin, frame, result);
                break;
            }
            if (callee.kind != VALUE_FUNCTION) {
                value_release(&session->live, callee);
                fail(session, node, "expected a function");
                break;
            }
            Env *arguments;
            if (!bind_arguments(session, node, callee.function, frame, &arguments)) {
                value_release(&session->live, callee);
                break;
            }
            env_release(&session->live, frame);
            frame = arguments;
            node = callee.function->definition->left;
            release_function(session, running);
            running = callee.function;
        } else {
            switch (node->kind) {
            case NODE_NUMBER:
                *result = (Value){VALUE_NUMBER, .number = node->number};
                ok = true;
                break;
            case NODE_BOOL:
                *result = (Value){VALUE_BOOL, .boolean = node->number != 0};
                ok = true;
                break;
            case NODE_NAME: ok = lookup(session, node, frame, result); break;
            case NODE_NEGATE: {
                double number;
                ok = number_operand(session, node->left, frame, &number);
                if (ok)
                    *result = (Value){VALUE_NUMBER, .number = -number};
                break;
            }
            default: ok = evaluate_binary(session, node, frame, result); break;
            }
            break;
        }
    }
    env_release(&session->live, frame);
    release_function(session, running);
    return ok;
}

static bool evaluate(Session *session, const Node *node, Env *env, Value *result)
{
    if (session->depth >= DEPTH_LIMIT)
        return fail(session, node, "recursion is too deep");
    session->depth++;
    bool ok = evaluate_tail(session, node, env, result);
    session->depth--;
    return ok;
}

static void format_value(char *text, size_t size, Value value)
{
    if (value.kind == VALUE_BOOL) {
        snprintf(text, size, "%s", value.boolean ? "true" : "false");
    } else if (value.kind == VALUE_FUNCTION) {
        const Node *definition = value.function->definition;
        size_t used = (size_t)snprintf(text, size, "<function %s(", definition->name);
        for (size_t i = 0; i < definition->item_count && used < size; i++)
            used += (size_t)snprintf(text + used, size - used, "%s%s", i ? ", " : "",
                                     definition->items[i]->name);
        if (used < size)
            snprintf(text + used, size - used, ")>");
    } else if (value.kind == VALUE_BUILTIN) {
        snprintf(text, size, "<function %s>", value.builtin->name);
    } else if (value.kind == VALUE_PLOT) {
        snprintf(text, size, "<plot>");
    } else if (isnan(value.number)) { // msvcrt spells infinity "1.#INF"
        snprintf(text, size, "nan");
    } else if (isinf(value.number)) {
        snprintf(text, size, value.number > 0 ? "inf" : "-inf");
    } else {
        snprintf(text, size, "%.15g", value.number);
    }
}

static bool run_statement(Session *session, Code *code, const Node *node, Emit emit, void *context)
{
    if (node->kind == NODE_DEFINE) {
        Function *function = function_new(&session->live, node, code);
        if (!function)
            return fail(session, node, "out of memory");
        return define_global(session, node, (Value){VALUE_FUNCTION, .function = function});
    }
    Value value;
    if (!evaluate(session, node->kind == NODE_ASSIGN ? node->left : node, nullptr, &value))
        return false;
    if (node->kind == NODE_ASSIGN)
        return define_global(session, node, value);
    char line[256];
    format_value(line, sizeof line, value);
    value_release(&session->live, value);
    emit(context, line);
    return true;
}

static void emit_error(const Error *error, Emit emit, void *context)
{
    char line[224];
    if (error->line)
        snprintf(line, sizeof line, "error %d:%d: %s", error->line, error->column, error->message);
    else
        snprintf(line, sizeof line, "error: %s", error->message);
    emit(context, line);
}

bool session_run(Session *session, const char *source, Emit emit, void *context)
{
    atomic_store(&session->stop, false);
    Code *code = code_new(&session->live);
    if (!code) {
        emit(context, "error: out of memory");
        return false;
    }
    bool ok = parse(source, &code->program, &session->error);
    for (size_t i = 0; ok && i < code->program.count; i++)
        ok = run_statement(session, code, code->program.statements[i], emit, context);
    if (!ok)
        emit_error(&session->error, emit, context);
    code_release(&session->live, code);
    return ok;
}

bool session_plot(const Session *session, Plot *plot)
{
    *plot = session->plot;
    return session->plot.serial != 0;
}

bool session_sample(Session *session, double x0, double x1, size_t count, double *values)
{
    if (!session->plot.serial || count < 2)
        return false;
    atomic_store(&session->stop, false);
    for (size_t i = 0; i < count; i++) {
        double x = x0 + (x1 - x0) * (double)i / (double)(count - 1);
        if (!apply_number(session, session->plotted, x, &values[i]))
            values[i] = NAN;
        if (atomic_load(&session->stop))
            return false;
    }
    return true;
}
