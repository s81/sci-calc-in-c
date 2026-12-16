#include "value.h"

#include <stdlib.h>

Code *code_new(size_t *live)
{
    Code *code = calloc(1, sizeof *code);
    if (code) {
        code->refs = 1;
        ++*live;
    }
    return code;
}

void code_release(size_t *live, Code *code)
{
    if (--code->refs)
        return;
    program_free(&code->program);
    free(code);
    --*live;
}

Function *function_new(size_t *live, const Node *definition, Code *code)
{
    Function *function = malloc(sizeof *function);
    if (function) {
        *function = (Function){.refs = 1, .definition = definition, .code = code};
        code->refs++;
        ++*live;
    }
    return function;
}

Value value_retain(Value value)
{
    if (value.kind == VALUE_FUNCTION)
        value.function->refs++;
    return value;
}

void value_release(size_t *live, Value value)
{
    if (value.kind != VALUE_FUNCTION || --value.function->refs)
        return;
    code_release(live, value.function->code);
    free(value.function);
    --*live;
}

Env *env_bind(size_t *live, const char *name, Value value, Env *next)
{
    Env *env = malloc(sizeof *env);
    if (!env) {
        value_release(live, value);
        env_release(live, next);
        return nullptr;
    }
    *env = (Env){.refs = 1, .name = name, .value = value, .next = next};
    ++*live;
    return env;
}

void env_release(size_t *live, Env *env)
{
    while (env && !--env->refs) {
        Env *next = env->next;
        value_release(live, env->value);
        free(env);
        --*live;
        env = next;
    }
}
