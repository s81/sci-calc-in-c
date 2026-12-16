// Values as text.
#include "session.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// A longer result is cut and ends in "...".
enum { TEXT_LIMIT = 4000 };

typedef struct {
    char *text;
    size_t length;
    bool full;
} Writer;

static void write(Writer *out, const char *words)
{
    size_t length = strlen(words);
    if (out->full)
        return;
    if (length > TEXT_LIMIT - out->length) {
        out->full = true;
        words = "...";
        length = 3;
    }
    memcpy(out->text + out->length, words, length);
    out->length += length;
    out->text[out->length] = '\0';
}

static void write_number(Writer *out, double number)
{
    char words[40];
    if (number == 0) // no "-0"
        number = 0;
    if (isnan(number)) // msvcrt spells infinity "1.#INF"
        snprintf(words, sizeof words, "nan");
    else if (isinf(number))
        snprintf(words, sizeof words, number > 0 ? "inf" : "-inf");
    else
        snprintf(words, sizeof words, "%.15g", number);
    write(out, words);
}

// "3+2i", "-i"; a zero part is left out, except that 0 is "0".
static void write_complex(Writer *out, Complex z)
{
    if (z.im == 0) {
        write_number(out, z.re);
        return;
    }
    if (z.re != 0)
        write_number(out, z.re);
    if (z.re != 0 && !(z.im < 0))
        write(out, "+");
    if (z.im == -1)
        write(out, "-");
    else if (z.im != 1)
        write_number(out, z.im);
    write(out, "i");
}

static void write_matrix(Writer *out, const Matrix *m)
{
    write(out, "matrix([");
    for (size_t i = 0; i < m->rows && !out->full; i++) {
        write(out, i ? ", [" : "[");
        for (size_t j = 0; j < m->columns && !out->full; j++) {
            write(out, j ? ", " : "");
            write_number(out, m->cells[i * m->columns + j]);
        }
        write(out, "]");
    }
    write(out, "])");
}

static void write_function(Writer *out, const Node *definition)
{
    write(out, "<function");
    if (definition->name) {
        write(out, " ");
        write(out, definition->name);
    }
    write(out, "(");
    for (size_t i = 0; i < definition->item_count; i++) {
        write(out, i ? ", " : "");
        write(out, definition->items[i]->name);
    }
    write(out, ")>");
}

static void write_value(Writer *out, Value value)
{
    switch (value.kind) {
    case VALUE_NUMBER: write_number(out, value.number); break;
    case VALUE_BOOL: write(out, value.boolean ? "true" : "false"); break;
    case VALUE_DECIMAL: {
        char *digits = decimal_text(value);
        if (digits)
            write(out, digits);
        free(digits);
        break;
    }
    case VALUE_PLOT: write(out, "<plot>"); break;
    case VALUE_COMPLEX: write_complex(out, value.complex); break;
    case VALUE_MATRIX: write_matrix(out, value.matrix); break;
    case VALUE_BUILTIN:
    case VALUE_CORE:
    case VALUE_METHOD:
        write(out, "<function ");
        write(out, value.kind == VALUE_CORE     ? core_name(value.core)
                   : value.kind == VALUE_METHOD ? value.method->name
                                                : value.builtin->name);
        write(out, ">");
        break;
    case VALUE_STRING:
        write(out, "\"");
        write(out, value.string->text);
        write(out, "\"");
        break;
    case VALUE_LIST:
        write(out, "[");
        for (size_t i = 0; i < value.list->count && !out->full; i++) {
            write(out, i ? ", " : "");
            write_value(out, value.list->items[i]);
        }
        write(out, "]");
        break;
    case VALUE_FUNCTION: write_function(out, value.function->definition); break;
    }
}

char *format_value(Value value)
{
    char *text = malloc(TEXT_LIMIT + 4);
    if (!text)
        return nullptr;
    text[0] = '\0';
    Writer out = {.text = text};
    write_value(&out, value);
    return text;
}
