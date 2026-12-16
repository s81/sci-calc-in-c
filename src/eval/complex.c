// Complex arithmetic; tcc-win has no complex.h.
#include "session.h"

#include <math.h>

static Value make(Complex z) { return (Value){VALUE_COMPLEX, .complex = z}; }

static Complex product(Complex a, Complex b)
{
    return (Complex){a.re * b.re - a.im * b.im, a.re * b.im + a.im * b.re};
}

// Smith's method, which does not overflow on the way.
static Complex quotient(Complex a, Complex b)
{
    if (fabs(b.re) >= fabs(b.im)) {
        double r = b.im / b.re, d = b.re + b.im * r;
        return (Complex){(a.re + a.im * r) / d, (a.im - a.re * r) / d};
    }
    double r = b.re / b.im, d = b.re * r + b.im;
    return (Complex){(a.re * r + a.im) / d, (a.im * r - a.re) / d};
}

static Complex power(Complex a, Complex b)
{
    // Small whole powers by multiplication, so that i^2 is exactly -1.
    if (b.im == 0 && b.re == floor(b.re) && fabs(b.re) <= 64) {
        Complex result = {1, 0};
        for (int i = 0; i < (int)fabs(b.re); i++)
            result = product(result, a);
        return b.re < 0 ? quotient((Complex){1, 0}, result) : result;
    }
    if (a.re == 0 && a.im == 0)
        return (Complex){0, 0};
    double length = log(hypot(a.re, a.im)), angle = atan2(a.im, a.re);
    double size = exp(b.re * length - b.im * angle), turn = b.im * length + b.re * angle;
    return (Complex){size * cos(turn), size * sin(turn)};
}

static bool as_complex(Value value, Complex *z)
{
    if (value.kind == VALUE_COMPLEX) {
        *z = value.complex;
        return true;
    }
    z->im = 0;
    return value_real(value, &z->re);
}

bool complex_binary(Session *session, const Node *node, Value left, Value right, Value *result)
{
    Complex a, b;
    if (!as_complex(left, &a))
        return fail(session, node->left, "expected a number");
    if (!as_complex(right, &b))
        return fail(session, node->right, "expected a number");
    bool equal = a.re == b.re && a.im == b.im;
    switch (node->op) {
    case OP_ADD: *result = make((Complex){a.re + b.re, a.im + b.im}); return true;
    case OP_SUBTRACT: *result = make((Complex){a.re - b.re, a.im - b.im}); return true;
    case OP_MULTIPLY: *result = make(product(a, b)); return true;
    case OP_DIVIDE: *result = make(quotient(a, b)); return true;
    case OP_POWER: *result = make(power(a, b)); return true;
    case OP_EQUAL: *result = (Value){VALUE_BOOL, .boolean = equal}; return true;
    case OP_NOT_EQUAL: *result = (Value){VALUE_BOOL, .boolean = !equal}; return true;
    default: return fail(session, node, "complex numbers cannot be ordered");
    }
}
