#include "builtins.h"

#include <math.h>

static const MathFunction FUNCTIONS[] = {{"sin", sin}, {"cos", cos}};

bool math_register(Session *session)
{
    for (size_t i = 0; i < sizeof FUNCTIONS / sizeof *FUNCTIONS; i++)
        if (!session_add_function(session, &FUNCTIONS[i]))
            return false;
    return session_add_constant(session, "pi", 3.14159265358979323846);
}
