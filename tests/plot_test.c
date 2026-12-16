// Plot sampling through the public interface of the core.
#include "../src/eval/eval.h"
#include "../src/math/builtins.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static int failures;
static char last[256];

static void keep(void *, const char *line) { snprintf(last, sizeof last, "%s", line); }

static void check(bool ok, const char *what)
{
    if (!ok) {
        printf("FAIL plot: %s (last output: %s)\n", what, last);
        failures++;
    }
}

int main(void)
{
    [[owner]] Session *session = session_new();
    if (!session)
        return 1;
    Plot plot;
    double y[3];
    check(math_register(session), "register built-ins");
    check(!session_plot(session, &plot), "no plot before plot()");

    check(session_run(session, "plot(sin, 0, pi)", keep, nullptr), "plot a built-in");
    check(strcmp(last, "<plot>") == 0, "plot prints <plot>");
    check(session_plot(session, &plot) && plot.x0 == 0 && fabs(plot.x1 - 3.14159265358979) < 1e-9,
          "range is kept");
    check(session_sample(session, plot.x0, plot.x1, 3, y), "sample");
    check(fabs(y[0]) < 1e-9 && fabs(y[1] - 1) < 1e-9 && fabs(y[2]) < 1e-9, "sine values");

    unsigned first = plot.serial;
    check(session_run(session, "f(x) = if x < 0 then nope else x; plot(f, -1, 1)", keep, nullptr),
          "plot a user function");
    check(session_plot(session, &plot) && plot.serial != first, "new plot has a new serial");
    check(session_sample(session, -1, 1, 3, y), "sample user function");
    check(isnan(y[0]) && y[1] == 0 && y[2] == 1, "a failing point is a gap");

    check(!session_run(session, "g(x) = nope; plot(g, 0, 1)", keep, nullptr), "always failing");
    check(strcmp(last, "error 1:8: unknown name \"nope\"") == 0, "reports why it cannot plot");
    check(!session_run(session, "plot(sin, 1, 1)", keep, nullptr), "empty range");
    check(!session_run(session, "plot(3, 0, 1)", keep, nullptr), "not a function");
    check(!session_run(session, "h(a, b) = a; plot(h, 0, 1)", keep, nullptr), "two parameters");

    check(session_free(session) == 0, "no leaked objects");
    if (!failures)
        puts("ok   tests\\plot_test.c");
    return failures != 0;
}
