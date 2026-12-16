#include "builtins.h"
#include "numeric.h"

#include <math.h>

// Decimal arguments are converted before the call.
static double real(double x) { return x; }
static double zero(double) { return 0; }
static double argument(double x) { return atan2(0, x); }

static Complex complex_exp(Complex z)
{
    return (Complex){exp(z.re) * cos(z.im), exp(z.re) * sin(z.im)};
}

static Complex complex_ln(Complex z) { return (Complex){log(hypot(z.re, z.im)), atan2(z.im, z.re)}; }

static Complex complex_sqrt(Complex z)
{
    // The other part comes by division: length - |re| would cancel.
    double large = sqrt((hypot(z.re, z.im) + fabs(z.re)) / 2);
    double small = large == 0 ? 0 : fabs(z.im) / (2 * large);
    if (z.re >= 0)
        return (Complex){large, copysign(small, z.im)};
    return (Complex){small, copysign(large, z.im)};
}

static Complex complex_sin(Complex z)
{
    return (Complex){sin(z.re) * cosh(z.im), cos(z.re) * sinh(z.im)};
}

static Complex complex_cos(Complex z)
{
    return (Complex){cos(z.re) * cosh(z.im), -sin(z.re) * sinh(z.im)};
}

static Complex conjugate(Complex z) { return (Complex){z.re, -z.im}; }
static double real_part(Complex z) { return z.re; }
static double imaginary_part(Complex z) { return z.im; }
static double modulus(Complex z) { return hypot(z.re, z.im); }
static double angle(Complex z) { return atan2(z.im, z.re); }

static const MathFunction FUNCTIONS[] = {
    {"sin", sin, .complex = complex_sin},
    {"cos", cos, .complex = complex_cos},       {"tan", tan},       {"asin", asin},
    {"acos", acos},     {"atan", atan},     {"sinh", sinh},     {"cosh", cosh},
    {"tanh", tanh},     {"asinh", asinh},   {"acosh", acosh},   {"atanh", atanh},
    {"exp", exp, .complex = complex_exp},
    {"ln", log, .complex = complex_ln},        {"log10", log10},   {"log2", log2},
    {"sqrt", sqrt, .decimal = DECIMAL_ROOT, .complex = complex_sqrt},     {"cbrt", cbrt},     {"gamma", tgamma},  {"lgamma", lgamma},
    {"floor", floor},   {"ceil", ceil},     {"round", round},   {"abs", fabs, .decimal = DECIMAL_ABSOLUTE, .measure = modulus},
    {"real", real},
    {"re", real, .measure = real_part},
    {"im", zero, .measure = imaginary_part},
    {"arg", argument, .measure = angle},
    {"conj", real, .complex = conjugate},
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
