// Decimal128 arithmetic. A decimal mixes only with whole doubles, which convert
// exactly; anything else would round without the user noticing.
#include "session.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static tcc_dec_ctx context(void) { return (tcc_dec_ctx){TCC_DEC_NEAREST_EVEN, 0}; }

Value decimal_parse(const char *digits)
{
    return (Value){VALUE_DECIMAL, .decimal = tcc_strtod128(digits, nullptr)};
}

static bool exact(Session *session, const Node *at, Value value, tcc_dec128 *decimal)
{
    if (value.kind == VALUE_DECIMAL) {
        *decimal = value.decimal;
        return true;
    }
    double number = value.number;
    if (!(number == floor(number) && fabs(number) <= 9007199254740992.0))
        return fail(session, at, "cannot mix a decimal with a fraction: write 0.5d or real(x)");
    tcc_dec_ctx ctx = context();
    *decimal = tcc_d128_from_i64((int64_t)number, &ctx);
    return true;
}

// a and b are numbers, at least one a decimal; the operator is not ^.
bool decimal_binary(Session *session, const Node *node, Value a, Value b, Value *result)
{
    tcc_dec128 x, y;
    if (!exact(session, node, a, &x) || !exact(session, node, b, &y))
        return false;
    tcc_dec_ctx ctx = context();
    Operator op = node->op;
    if (op == OP_ADD || op == OP_SUBTRACT || op == OP_MULTIPLY || op == OP_DIVIDE) {
        tcc_dec128 value = op == OP_ADD        ? tcc_d128_add(x, y, &ctx)
                           : op == OP_SUBTRACT ? tcc_d128_sub(x, y, &ctx)
                           : op == OP_MULTIPLY ? tcc_d128_mul(x, y, &ctx)
                                               : tcc_d128_div(x, y, &ctx);
        *result = (Value){VALUE_DECIMAL, .decimal = value};
        return true;
    }
    int order = tcc_d128_compare(x, y, &ctx); // 2: one of them is not a number
    bool holds = op == OP_LESS            ? order == -1
                 : op == OP_LESS_EQUAL    ? order == -1 || order == 0
                 : op == OP_GREATER       ? order == 1
                 : op == OP_GREATER_EQUAL ? order == 1 || order == 0
                 : op == OP_EQUAL         ? order == 0
                                          : order != 0;
    *result = (Value){VALUE_BOOL, .boolean = holds};
    return true;
}

Value decimal_negate(Value value)
{
    value.decimal.w[1] ^= 1ull << 63; // the sign bit
    return value;
}

Value decimal_absolute(Value value)
{
    value.decimal.w[1] &= ~(1ull << 63);
    return value;
}

Value decimal_root(Value value)
{
    tcc_dec_ctx ctx = context();
    return (Value){VALUE_DECIMAL, .decimal = tcc_d128_sqrt(value.decimal, &ctx)};
}

char *decimal_text(Value value)
{
    char *text = malloc(64);
    if (text)
        tcc_d128_to_string(text, 64, value.decimal, "");
    return text;
}
