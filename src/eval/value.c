#include "value.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static void *take(Heap *heap, size_t size)
{
    if (size > heap->limit - heap->bytes)
        return nullptr;
    void *memory = malloc(size);
    if (memory) {
        heap->bytes += size;
        heap->live++;
    }
    return memory;
}

static void give(Heap *heap, void *memory, size_t size)
{
    free(memory);
    heap->bytes -= size;
    heap->live--;
}

Code *code_new(Heap *heap)
{
    Code *code = calloc(1, sizeof *code);
    if (code) {
        code->refs = 1;
        heap->live++;
    }
    return code;
}

void code_release(Heap *heap, Code *code)
{
    if (--code->refs)
        return;
    program_free(&code->program);
    free(code);
    heap->live--;
}

Function *function_new(Heap *heap, const Node *definition, Code *code, Env *captured)
{
    Function *function = take(heap, sizeof *function);
    if (!function) {
        env_release(heap, captured);
        return nullptr;
    }
    int depth = 1 + (captured ? captured->depth : 0);
    *function = (Function){1, definition, code, captured, depth};
    code->refs++;
    return function;
}

String *string_new(Heap *heap, const char *text, size_t length)
{
    String *string = take(heap, sizeof *string + length + 1);
    if (string) {
        string->refs = 1;
        string->length = length;
        memcpy(string->text, text, length);
        string->text[length] = '\0';
    }
    return string;
}

List *list_new(Heap *heap, size_t count)
{
    if (count > (SIZE_MAX - sizeof(List)) / sizeof(Value))
        return nullptr;
    List *list = take(heap, sizeof *list + count * sizeof(Value));
    if (list) {
        list->refs = 1;
        list->count = count;
        list->depth = 1;
        for (size_t i = 0; i < count; i++)
            list->items[i] = (Value){VALUE_NUMBER, .number = 0};
    }
    return list;
}

bool value_real(Value value, double *real)
{
    if (value.kind == VALUE_NUMBER) {
        *real = value.number;
        return true;
    }
    if (value.kind != VALUE_DECIMAL)
        return false;
    tcc_dec_ctx context = {TCC_DEC_NEAREST_EVEN, 0};
    *real = tcc_d128_to_double(value.decimal, &context);
    return true;
}

enum { MATRIX_CELL_LIMIT = 4'000'000 };

Matrix *matrix_new(Heap *heap, size_t rows, size_t columns)
{
    if (!rows || !columns || rows > MATRIX_CELL_LIMIT / columns)
        return nullptr;
    Matrix *matrix = take(heap, sizeof *matrix + rows * columns * sizeof(double));
    if (matrix)
        *matrix = (Matrix){1, rows, columns};
    return matrix;
}

int value_depth(Value value)
{
    if (value.kind == VALUE_LIST)
        return value.list->depth;
    return value.kind == VALUE_FUNCTION ? value.function->depth : 0;
}

bool list_seal(List *list)
{
    for (size_t i = 0; i < list->count; i++)
        if (value_depth(list->items[i]) >= list->depth)
            list->depth = value_depth(list->items[i]) + 1;
    return list->depth <= VALUE_DEPTH_LIMIT;
}

Value value_retain(Value value)
{
    if (value.kind == VALUE_STRING)
        value.string->refs++;
    else if (value.kind == VALUE_LIST)
        value.list->refs++;
    else if (value.kind == VALUE_FUNCTION)
        value.function->refs++;
    else if (value.kind == VALUE_MATRIX)
        value.matrix->refs++;
    return value;
}

void value_release(Heap *heap, Value value)
{
    if (value.kind == VALUE_STRING && !--value.string->refs) {
        give(heap, value.string, sizeof(String) + value.string->length + 1);
    } else if (value.kind == VALUE_LIST && !--value.list->refs) {
        for (size_t i = 0; i < value.list->count; i++)
            value_release(heap, value.list->items[i]);
        give(heap, value.list, sizeof(List) + value.list->count * sizeof(Value));
    } else if (value.kind == VALUE_MATRIX && !--value.matrix->refs) {
        size_t cells = value.matrix->rows * value.matrix->columns;
        give(heap, value.matrix, sizeof(Matrix) + cells * sizeof(double));
    } else if (value.kind == VALUE_FUNCTION && !--value.function->refs) {
        env_release(heap, value.function->captured);
        code_release(heap, value.function->code);
        give(heap, value.function, sizeof(Function));
    }
}

Env *env_bind(Heap *heap, const char *name, Value value, Env *next)
{
    Env *env = take(heap, sizeof *env);
    if (!env) {
        value_release(heap, value);
        env_release(heap, next);
        return nullptr;
    }
    int depth = value_depth(value);
    if (next && next->depth > depth)
        depth = next->depth;
    *env = (Env){1, name, value, next, depth};
    return env;
}

void env_release(Heap *heap, Env *env)
{
    while (env && !--env->refs) {
        Env *next = env->next;
        value_release(heap, env->value);
        give(heap, env, sizeof *env);
        env = next;
    }
}
