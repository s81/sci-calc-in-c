// The built-ins of the language: lists and plot.
#include "session.h"

#include <math.h>

static const struct {
    const char *name;
    size_t arity;
} CORES[] = {
    [CORE_PLOT] = {"plot", 3}, [CORE_MAP] = {"map", 2},     [CORE_FILTER] = {"filter", 2},
    [CORE_FOLD] = {"fold", 3}, [CORE_RANGE] = {"range", 2}, [CORE_LEN] = {"len", 1},
    [CORE_GET] = {"get", 2},   [CORE_PUSH] = {"push", 2},   [CORE_COMPLEX] = {"complex", 2},
    [CORE_MATRIX] = {"matrix", 1},       [CORE_IDENTITY] = {"identity", 1},
    [CORE_TRANSPOSE] = {"transpose", 1}, [CORE_DET] = {"det", 1},
    [CORE_INVERSE] = {"inverse", 1},     [CORE_LINSOLVE] = {"linsolve", 2},
    [CORE_ROWS] = {"rows", 1},
};

const char *core_name(int core) { return CORES[core].name; }

bool register_core(Session *session)
{
    for (int i = 0; i < (int)(sizeof CORES / sizeof *CORES); i++)
        if (!define_global(session, nullptr, CORES[i].name, (Value){VALUE_CORE, .core = i}))
            return false;
    return true;
}

static bool finish_list(Session *session, const Node *at, List *list, Value *result)
{
    Value value = {VALUE_LIST, .list = list};
    if (!list_seal(list)) {
        value_release(&session->heap, value);
        return fail(session, at, "value is nested too deeply");
    }
    *result = value;
    return true;
}

static bool map(Session *session, const Node *at, Value function, const List *from, Value *result)
{
    List *list = list_new(&session->heap, from->count);
    if (!list)
        return fail(session, at, "out of memory");
    for (size_t i = 0; i < from->count; i++) {
        if (!apply(session, at, function, 1, &from->items[i], &list->items[i])) {
            value_release(&session->heap, (Value){VALUE_LIST, .list = list});
            return false;
        }
    }
    return finish_list(session, at, list, result);
}

static bool filter(Session *session, const Node *at, Value function, const List *from, Value *result)
{
    // Which items to keep is decided first, so that the result has its exact size.
    List *kept = list_new(&session->heap, from->count);
    if (!kept)
        return fail(session, at, "out of memory");
    Value scratch = {VALUE_LIST, .list = kept};
    size_t count = 0;
    for (size_t i = 0; i < from->count; i++) {
        Value keep;
        if (!apply(session, at, function, 1, &from->items[i], &keep)) {
            value_release(&session->heap, scratch);
            return false;
        }
        if (keep.kind != VALUE_BOOL) {
            value_release(&session->heap, keep);
            value_release(&session->heap, scratch);
            return fail(session, at, "filter expects a function that gives true or false");
        }
        if (keep.boolean)
            kept->items[count++] = value_retain(from->items[i]);
    }
    List *list = list_new(&session->heap, count);
    if (!list) {
        value_release(&session->heap, scratch);
        return fail(session, at, "out of memory");
    }
    for (size_t i = 0; i < count; i++)
        list->items[i] = value_retain(kept->items[i]);
    value_release(&session->heap, scratch);
    return finish_list(session, at, list, result);
}

static bool fold(Session *session, const Node *at, const Value *arguments, Value *result)
{
    const List *from = arguments[2].list;
    Value total = value_retain(arguments[1]);
    for (size_t i = 0; i < from->count; i++) {
        Value pair[2] = {total, from->items[i]}, next;
        bool ok = apply(session, at, arguments[0], 2, pair, &next);
        value_release(&session->heap, total);
        if (!ok)
            return false;
        total = next;
    }
    *result = total;
    return true;
}

// The whole numbers or unit steps from first to last, both included.
static bool range(Session *session, const Node *at, const Value *arguments, Value *result)
{
    double first, last;
    if (!value_real(arguments[0], &first) || !value_real(arguments[1], &last))
        return fail(session, at, "range expects two numbers");
    if (!isfinite(first) || !isfinite(last))
        return fail(session, at, "range expects finite numbers");
    double steps = floor(last - first) + 1;
    if (steps > 1e9)
        return fail(session, at, "out of memory");
    size_t count = steps > 0 ? (size_t)steps : 0;
    List *list = list_new(&session->heap, count);
    if (!list)
        return fail(session, at, "out of memory");
    for (size_t i = 0; i < count; i++)
        list->items[i] = (Value){VALUE_NUMBER, .number = first + (double)i};
    return finish_list(session, at, list, result);
}

static bool get(Session *session, const Node *at, const List *list, Value index, Value *result)
{
    double i;
    if (!value_real(index, &i) || i != floor(i))
        return fail(session, at, "get expects a whole number as index");
    if (i < 0 || i >= (double)list->count)
        return fail(session, at, "index %.15g is outside the list", i);
    *result = value_retain(list->items[(size_t)i]);
    return true;
}

static bool push(Session *session, const Node *at, const List *from, Value item, Value *result)
{
    List *list = list_new(&session->heap, from->count + 1);
    if (!list)
        return fail(session, at, "out of memory");
    for (size_t i = 0; i < from->count; i++)
        list->items[i] = value_retain(from->items[i]);
    list->items[from->count] = value_retain(item);
    return finish_list(session, at, list, result);
}

typedef struct {
    Session *session;
    const Node *at;
    Value function;
    size_t arity;
} Callee;

static bool call_real(void *context, const double *x, double *y)
{
    const Callee *callee = context;
    Value arguments[2], result;
    for (size_t i = 0; i < callee->arity; i++)
        arguments[i] = (Value){VALUE_NUMBER, .number = x[i]};
    if (!apply(callee->session, callee->at, callee->function, callee->arity, arguments, &result))
        return false;
    if (!value_real(result, y)) {
        value_release(&callee->session->heap, result);
        return fail(callee->session, callee->at, "the function must give a number");
    }
    return true;
}

static bool takes(Value function, size_t arity)
{
    if (function.kind == VALUE_BUILTIN)
        return (function.builtin->apply ? 1 : 2) == arity;
    return function.kind == VALUE_FUNCTION && function.function->definition->item_count == arity;
}

bool call_method(Session *session, const Node *at, const NumericMethod *method, size_t count,
                 const Value *arguments, Value *result)
{
    if (count != method->number_count + 1)
        return fail(session, at, "%s expects %zu arguments, got %zu", method->name,
                    method->number_count + 1, count);
    if (!takes(arguments[0], method->function_arity))
        return fail(session, at, "%s expects a function of %zu number%s first", method->name,
                    method->function_arity, method->function_arity == 1 ? "" : "s");
    double numbers[3], number;
    for (size_t i = 1; i < count; i++) {
        if (!value_real(arguments[i], &numbers[i - 1]))
            return fail(session, at, "%s expects numbers after the function", method->name);
    }
    Callee callee = {session, at, arguments[0], method->function_arity};
    const char *failure = method->run(call_real, &callee, numbers, &number);
    if (failure)
        return *failure ? fail(session, at, "%s", failure) : false;
    *result = (Value){VALUE_NUMBER, .number = number};
    return true;
}

static bool takes_one_argument(Value function)
{
    if (function.kind == VALUE_BUILTIN)
        return function.builtin->apply != nullptr;
    return function.kind == VALUE_FUNCTION && function.function->definition->item_count == 1;
}

// Calls the plotted function; a result that is not a number is an error.
static bool value_at(Session *session, const Node *at, Value function, double x, double *y)
{
    Value argument = {VALUE_NUMBER, .number = x}, result;
    if (!apply(session, at, function, 1, &argument, &result))
        return false;
    if (!value_real(result, y)) {
        value_release(&session->heap, result);
        return fail(session, at, "the plotted function must give a number");
    }
    return true;
}

static bool plot(Session *session, const Node *at, const Value *arguments, Value *result)
{
    enum { PROBES = 5 };
    Value function = arguments[0];
    if (session->plotting)
        return fail(session, at, "cannot plot from inside a plotted function");
    if (!takes_one_argument(function))
        return fail(session, at, "plot expects a function of one number");
    double x0, x1, y;
    if (!value_real(arguments[1], &x0) || !value_real(arguments[2], &x1))
        return fail(session, at, "plot expects numbers for the range");
    if (!(isfinite(x0) && isfinite(x1) && x0 < x1))
        return fail(session, at, "expected a range with start below end");
    // The panel's limits: beyond them neighbouring pixels are the same double.
    double span = x1 - x0, centre = x0 / 2 + x1 / 2;
    if (!(span > fmax(1e-9, fabs(centre) * 1e-9) && span < 1e12 && fabs(centre) < 1e15))
        return fail(session, at, "the range is too narrow or too wide to plot");
    // A function that fails everywhere is reported rather than drawn as nothing.
    bool works = false;
    session->plotting = true;
    for (int i = 0; i < PROBES && !works && !atomic_load(&session->stop); i++)
        works = value_at(session, at, function, x0 + (x1 - x0) * i / (PROBES - 1), &y);
    session->plotting = false;
    if (!works)
        return false;
    if (session->plot.serial)
        value_release(&session->heap, session->plotted);
    session->plotted = value_retain(function);
    session->plot = (Plot){session->plot.serial + 1, x0, x1};
    *result = (Value){.kind = VALUE_PLOT};
    return true;
}

bool call_core(Session *session, const Node *at, int core, size_t count, const Value *arguments,
               Value *result)
{
    if (count != CORES[core].arity)
        return fail(session, at, "%s expects %zu argument%s, got %zu", CORES[core].name,
                    CORES[core].arity, CORES[core].arity == 1 ? "" : "s", count);
    if (core == CORE_PLOT)
        return plot(session, at, arguments, result);
    if (core == CORE_RANGE)
        return range(session, at, arguments, result);
    if (core >= CORE_MATRIX)
        return call_matrix(session, at, core, arguments, result);
    if (core == CORE_COMPLEX) {
        Complex z;
        if (!value_real(arguments[0], &z.re) || !value_real(arguments[1], &z.im))
            return fail(session, at, "complex expects two real numbers");
        *result = (Value){VALUE_COMPLEX, .complex = z};
        return true;
    }

    // The others take one list: first for len, get and push, last for the rest.
    size_t position = core == CORE_LEN || core == CORE_GET || core == CORE_PUSH ? 0 : count - 1;
    if (arguments[position].kind != VALUE_LIST)
        return fail(session, at, "%s expects a list", CORES[core].name);
    const List *list = arguments[position].list;
    switch (core) {
    case CORE_MAP: return map(session, at, arguments[0], list, result);
    case CORE_FILTER: return filter(session, at, arguments[0], list, result);
    case CORE_FOLD: return fold(session, at, arguments, result);
    case CORE_GET: return get(session, at, list, arguments[1], result);
    case CORE_PUSH: return push(session, at, list, arguments[1], result);
    default: *result = (Value){VALUE_NUMBER, .number = (double)list->count}; return true;
    }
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
    session->plotting = true;
    bool stopped = false;
    for (size_t i = 0; i < count && !stopped; i++) {
        double x = x0 + (x1 - x0) * (double)i / (double)(count - 1);
        if (!value_at(session, nullptr, session->plotted, x, &values[i]))
            values[i] = NAN;
        stopped = atomic_load(&session->stop);
    }
    session->plotting = false;
    return !stopped;
}
