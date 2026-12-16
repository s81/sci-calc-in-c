#pragma once
#include "../eval/eval.h"

// Adds the maths built-ins and constants; false if out of memory.
bool math_register(Session *session);
