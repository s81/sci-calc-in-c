#include "eval.h"
#include "../syntax/syntax.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

struct Session {
    char unused; // C has no empty structs; definitions arrive with functions
};

Session *session_new(void) { return calloc(1, sizeof(Session)); }

void session_free(Session *session) { free(session); }

static double evaluate(const Node *node)
{
    if (node->kind == NODE_NUMBER)
        return node->number;
    if (node->kind == NODE_NEGATE)
        return -evaluate(node->left);
    double left = evaluate(node->left), right = evaluate(node->right);
    switch (node->op) {
    case '+': return left + right;
    case '-': return left - right;
    case '*': return left * right;
    case '/': return left / right;
    default: return pow(left, right);
    }
}

// msvcrt spells infinity "1.#INF", so non-finite values are written here.
static void format_number(char *text, size_t size, double value)
{
    if (isnan(value))
        snprintf(text, size, "nan");
    else if (isinf(value))
        snprintf(text, size, value > 0 ? "inf" : "-inf");
    else
        snprintf(text, size, "%.15g", value);
}

bool session_run(Session *, const char *source, Emit emit, void *context)
{
    Program program;
    Error error;
    char line[224];
    if (!parse(source, &program, &error)) {
        snprintf(line, sizeof line, "error %d:%d: %s", error.line, error.column, error.message);
        emit(context, line);
        return false;
    }
    for (size_t i = 0; i < program.count; i++) {
        format_number(line, sizeof line, evaluate(program.statements[i]));
        emit(context, line);
    }
    program_free(&program);
    return true;
}
