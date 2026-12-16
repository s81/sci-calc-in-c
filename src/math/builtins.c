#include "builtins.h"
#include "numeric.h"

#include <math.h>

// Decimal arguments are converted before the call.
static double real(double x) { return x; }

static const MathFunction FUNCTIONS[] = {
    {"sin", sin},       {"cos", cos},       {"tan", tan},       {"asin", asin},
    {"acos", acos},     {"atan", atan},     {"sinh", sinh},     {"cosh", cosh},
    {"tanh", tanh},     {"asinh", asinh},   {"acosh", acosh},   {"atanh", atanh},
    {"exp", exp},       {"ln", log},        {"log10", log10},   {"log2", log2},
    {"sqrt", sqrt, .decimal = DECIMAL_ROOT},     {"cbrt", cbrt},     {"gamma", tgamma},  {"lgamma", lgamma},
    {"floor", floor},   {"ceil", ceil},     {"round", round},   {"abs", fabs, .decimal = DECIMAL_ABSOLUTE},
    {"real", real},
    {"atan2", .apply2 = atan2}, {"hypot", .apply2 = hypot}, {"mod", .apply2 = fmod},
};

static const struct {
    const char *name;
    double value;
} CONSTANTS[] = {{"pi", 3.14159265358979323846}, {"e", 2.71828182845904523536},
                 {"tau", 6.28318530717958647692}};

bool math_register(Session *session)
{
    for (size_t i = 0; i < sizeof FUNCTIONS / sizeof *FUNCTIONS; i++)
        if (!session_add_function(session, &FUNCTIONS[i]))
            return false;
    for (size_t i = 0; i < sizeof CONSTANTS / sizeof *CONSTANTS; i++)
        if (!session_add_constant(session, CONSTANTS[i].name, CONSTANTS[i].value))
            return false;
    return numeric_register(session);
}
