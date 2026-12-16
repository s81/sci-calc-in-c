// Numerical methods on functions written in the language.
#include "numeric.h"

#include <math.h>

// A method returns null on success, FAILED when the function it was given
// failed (that error is already recorded), or why it gave up.
static const char FAILED[] = "";

static const char *sample(RealFunction f, void *context, double x, double *y)
{
    return f(context, &x, y) ? nullptr : FAILED;
}

static double scale(double x) { return fmax(1, fabs(x)); }

// Five-point central difference: error of order h^4.
static const char *slope(RealFunction f, void *context, double x, double *result)
{
    double h = 1e-3 * scale(x), y[4];
    const double at[4] = {x - 2 * h, x - h, x + h, x + 2 * h};
    for (int i = 0; i < 4; i++) {
        const char *failure = sample(f, context, at[i], &y[i]);
        if (failure)
            return failure;
    }
    *result = (y[0] - 8 * y[1] + 8 * y[2] - y[3]) / (12 * h);
    return nullptr;
}

static const char *derivative(RealFunction f, void *context, const double *arguments, double *result)
{
    return slope(f, context, arguments[0], result);
}

// Newton's method from the given start. A step that does not bring f closer to
// zero is halved, so a far overshoot cannot lose the root.
static const char *solve(RealFunction f, void *context, const double *arguments, double *result)
{
    static const char *const GAVE_UP = "solve did not converge";
    double x = arguments[0], y;
    const char *failure = sample(f, context, x, &y);
    for (int i = 0; !failure && i < 100; i++) {
        if (y == 0) {
            *result = x;
            return nullptr;
        }
        double d, next, next_y;
        failure = slope(f, context, x, &d);
        if (failure)
            break;
        double step = y / d, newton = step;
        if (!isfinite(step))
            return GAVE_UP;
        for (int halvings = 0;; halvings++) {
            next = x - step;
            failure = sample(f, context, next, &next_y);
            if (failure)
                return failure;
            if (fabs(next_y) < fabs(y) || fabs(step) <= 1e-12 * scale(x))
                break;
            if (halvings == 60)
                return GAVE_UP;
            step /= 2;
        }
        x = next;
        y = next_y;
        if (fabs(step) <= 1e-12 * scale(x)) {
            // Halving makes any step tiny. It is a root only if f is zero up to
            // rounding, or Newton's own step was small and f is small too.
            if (!(fabs(y) <= 1e-14 ||
                  (fabs(newton) <= 1e-8 * scale(x) && fabs(y) <= 1e-6 * scale(d))))
                return GAVE_UP;
            *result = x;
            return nullptr;
        }
    }
    return failure ? failure : GAVE_UP;
}

typedef struct {
    RealFunction f;
    void *context;
    int budget; // function values still allowed
} Quadrature;

static const char *INTEGRAL_GAVE_UP = "integrate did not converge";

// Adaptive Simpson on a..b, whose values at a, middle and b are known.
static const char *simpson(Quadrature *q, double a, double b, double fa, double fm, double fb,
                           double tolerance, int depth, double *result)
{
    double m = a / 2 + b / 2, left_middle, right_middle;
    if ((q->budget -= 2) < 0)
        return INTEGRAL_GAVE_UP;
    const char *failure = sample(q->f, q->context, a / 2 + m / 2, &left_middle);
    if (!failure)
        failure = sample(q->f, q->context, m / 2 + b / 2, &right_middle);
    if (failure)
        return failure;
    double whole = (b - a) / 6 * (fa + 4 * fm + fb);
    double left = (m - a) / 6 * (fa + 4 * left_middle + fm);
    double right = (b - m) / 6 * (fm + 4 * right_middle + fb);
    double change = left + right - whole;
    if (!isfinite(change))
        return INTEGRAL_GAVE_UP;
    // At the depth limit the interval is too narrow to matter.
    if (fabs(change) <= 15 * tolerance || depth >= 50) {
        *result += left + right + change / 15;
        return nullptr;
    }
    failure = simpson(q, a, m, fa, left_middle, fm, tolerance / 2, depth + 1, result);
    return failure ? failure
                   : simpson(q, m, b, fm, right_middle, fb, tolerance / 2, depth + 1, result);
}

static const char *integral(RealFunction f, void *context, const double *arguments, double *result)
{
    // Starting from several pieces avoids being fooled by a periodic function.
    enum { PIECES = 37 };
    double a = arguments[0], b = arguments[1], values[2 * PIECES + 1], rough = 0;
    if (!isfinite(a) || !isfinite(b))
        return "integrate expects finite limits";
    double half = (b - a) / (2 * PIECES);
    for (int i = 0; i <= 2 * PIECES; i++) {
        const char *failure = sample(f, context, a + half * i, &values[i]);
        if (failure)
            return failure;
        rough += fabs(values[i]) * fabs(half);
    }
    if (!isfinite(rough))
        return INTEGRAL_GAVE_UP;
    Quadrature q = {f, context, 2'000'000};
    double tolerance = 1e-12 * fmax(rough, 1e-3) / PIECES;
    *result = 0;
    for (int i = 0; i < PIECES; i++) {
        const char *failure = simpson(&q, a + half * 2 * i, a + half * (2 * i + 2), values[2 * i],
                                      values[2 * i + 1], values[2 * i + 2], tolerance, 0, result);
        if (failure)
            return failure;
    }
    return nullptr;
}

// One classical Runge-Kutta step of y' = f(t, y).
static const char *runge_kutta(RealFunction f, void *context, double t, double y, double h,
                               double *next)
{
    double k[4];
    for (int i = 0; i < 4; i++) {
        double along = i == 0 ? 0 : i == 3 ? 1 : 0.5;
        double point[2] = {t + along * h, i ? y + along * h * k[i - 1] : y};
        if (!f(context, point, &k[i]))
            return FAILED;
    }
    *next = y + h / 6 * (k[0] + 2 * k[1] + 2 * k[2] + k[3]);
    return nullptr;
}

// y(t1) for y' = f(t, y), y(t0) = y0. The step is halved until it is accurate.
static const char *ode(RealFunction f, void *context, const double *arguments, double *result)
{
    static const char *const GAVE_UP = "ode did not converge";
    double t = arguments[0], y = arguments[1], end = arguments[2];
    if (!isfinite(t) || !isfinite(y) || !isfinite(end))
        return "ode expects finite numbers";
    double h = (end - t) / 100;
    for (int steps = 0; t != end; steps++) {
        if (steps > 200'000)
            return GAVE_UP;
        bool last = fabs(h) >= fabs(end - t);
        if (last)
            h = end - t;
        double full, middle, two;
        const char *failure = runge_kutta(f, context, t, y, h, &full);
        if (!failure)
            failure = runge_kutta(f, context, t, y, h / 2, &middle);
        if (!failure)
            failure = runge_kutta(f, context, t + h / 2, middle, h / 2, &two);
        if (failure)
            return failure;
        double error = fabs(two - full) / 15, allowed = 1e-10 * fmax(fabs(two), 1e-3);
        if (!isfinite(error) || error > allowed) {
            h /= 2;
            if (t + h == t)
                return GAVE_UP;
            continue;
        }
        t = last ? end : t + h;
        y = two + (two - full) / 15;
        if (error < allowed / 64)
            h *= 2;
    }
    *result = y;
    return nullptr;
}

static const NumericMethod METHODS[] = {
    {"solve", 1, 1, solve},
    {"deriv", 1, 1, derivative},
    {"integrate", 1, 2, integral},
    {"ode", 2, 3, ode},
};

bool numeric_register(Session *session)
{
    for (size_t i = 0; i < sizeof METHODS / sizeof *METHODS; i++)
        if (!session_add_method(session, &METHODS[i]))
            return false;
    return true;
}
