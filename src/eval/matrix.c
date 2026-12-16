// Real matrices and the built-ins that work on them.
#include "session.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static Value make(Matrix *matrix) { return (Value){VALUE_MATRIX, .matrix = matrix}; }

static Matrix *copy(Session *session, const Matrix *from)
{
    Matrix *matrix = matrix_new(&session->heap, from->rows, from->columns);
    if (matrix)
        memcpy(matrix->cells, from->cells, from->rows * from->columns * sizeof(double));
    return matrix;
}

static bool product(Session *session, const Node *at, const Matrix *a, const Matrix *b,
                    Value *result)
{
    if (a->columns != b->rows)
        return fail(session, at, "matrix sizes do not fit");
    // Bounds the work, which cannot be stopped once started below this size.
    if ((double)a->rows * (double)a->columns * (double)b->columns > 5e8)
        return fail(session, at, "matrix is too large");
    Matrix *c = matrix_new(&session->heap, a->rows, b->columns);
    if (!c)
        return fail(session, at, "out of memory");
    for (size_t i = 0; i < c->rows; i++) {
        for (size_t j = 0; j < c->columns; j++) {
            double sum = 0;
            for (size_t k = 0; k < a->columns; k++)
                sum += a->cells[i * a->columns + k] * b->cells[k * b->columns + j];
            c->cells[i * c->columns + j] = sum;
        }
    }
    *result = make(c);
    return true;
}

bool matrix_binary(Session *session, const Node *node, Value left, Value right, Value *result)
{
    Operator op = node->op;
    bool both = left.kind == VALUE_MATRIX && right.kind == VALUE_MATRIX;
    if (both && op == OP_MULTIPLY)
        return product(session, node, left.matrix, right.matrix, result);

    const Matrix *m = left.kind == VALUE_MATRIX ? left.matrix : right.matrix;
    if (op == OP_EQUAL || op == OP_NOT_EQUAL) {
        if (!both)
            return fail(session, node, "can only compare two values of the same type of data");
        const Matrix *a = left.matrix, *b = right.matrix;
        bool equal = a->rows == b->rows && a->columns == b->columns;
        for (size_t i = 0; equal && i < a->rows * a->columns; i++)
            equal = a->cells[i] == b->cells[i];
        *result = (Value){VALUE_BOOL, .boolean = equal == (op == OP_EQUAL)};
        return true;
    }
    double scalar = 0;
    if (both) {
        if (op != OP_ADD && op != OP_SUBTRACT)
            return fail(session, node, "matrices cannot be used with this operator");
        if (left.matrix->rows != right.matrix->rows ||
            left.matrix->columns != right.matrix->columns)
            return fail(session, node, "matrix sizes do not fit");
    } else {
        bool scales = op == OP_MULTIPLY || (op == OP_DIVIDE && left.kind == VALUE_MATRIX);
        if (!scales || !value_real(left.kind == VALUE_MATRIX ? right : left, &scalar))
            return fail(session, node, "matrices cannot be used with this operator");
    }
    Matrix *c = matrix_new(&session->heap, m->rows, m->columns);
    if (!c)
        return fail(session, node, "out of memory");
    for (size_t i = 0; i < c->rows * c->columns; i++) {
        if (both)
            c->cells[i] = op == OP_ADD ? left.matrix->cells[i] + right.matrix->cells[i]
                                       : left.matrix->cells[i] - right.matrix->cells[i];
        else
            c->cells[i] = op == OP_DIVIDE ? m->cells[i] / scalar : m->cells[i] * scalar;
    }
    *result = make(c);
    return true;
}

Value matrix_negated(Session *session, const Matrix *from)
{
    Matrix *m = copy(session, from);
    if (!m)
        return (Value){VALUE_PLOT};
    for (size_t i = 0; i < m->rows * m->columns; i++)
        m->cells[i] = -m->cells[i];
    return make(m);
}

// Row-reduces m in place, applying the same steps to other (if any), and stores
// the determinant of m. False if a pivot is no larger than tolerance. The
// determinant alone cannot say that: it can underflow for a regular matrix.
static bool eliminate(Matrix *m, Matrix *other, double tolerance, double *determinant)
{
    size_t n = m->rows, width = other ? other->columns : 0;
    *determinant = 1;
    for (size_t column = 0; column < n; column++) {
        size_t pivot = column;
        for (size_t row = column + 1; row < n; row++)
            if (fabs(m->cells[row * n + column]) > fabs(m->cells[pivot * n + column]))
                pivot = row;
        double value = m->cells[pivot * n + column];
        if (!(fabs(value) > tolerance)) {
            *determinant = 0;
            return false;
        }
        if (pivot != column) {
            *determinant = -*determinant;
            for (size_t k = 0; k < n; k++) {
                double t = m->cells[pivot * n + k];
                m->cells[pivot * n + k] = m->cells[column * n + k];
                m->cells[column * n + k] = t;
            }
            for (size_t k = 0; k < width; k++) {
                double t = other->cells[pivot * width + k];
                other->cells[pivot * width + k] = other->cells[column * width + k];
                other->cells[column * width + k] = t;
            }
        }
        *determinant *= value;
        for (size_t k = 0; k < n; k++)
            m->cells[column * n + k] /= value;
        for (size_t k = 0; k < width; k++)
            other->cells[column * width + k] /= value;
        for (size_t row = 0; row < n; row++) {
            double factor = m->cells[row * n + column];
            if (row == column || factor == 0)
                continue;
            for (size_t k = 0; k < n; k++)
                m->cells[row * n + k] -= factor * m->cells[column * n + k];
            for (size_t k = 0; k < width; k++)
                other->cells[row * width + k] -= factor * other->cells[column * width + k];
        }
    }
    return true;
}

static double largest(const Matrix *m)
{
    double most = 0;
    for (size_t i = 0; i < m->rows * m->columns; i++)
        most = fmax(most, fabs(m->cells[i]));
    return most;
}

// Solves a * x = b; x replaces b, which the caller owns.
static bool solve_into(Session *session, const Node *at, const Matrix *a, Matrix *b, Value *result)
{
    Matrix *work = copy(session, a);
    if (!work) {
        value_release(&session->heap, make(b));
        return fail(session, at, "out of memory");
    }
    double determinant;
    bool regular = eliminate(work, b, 1e-12 * largest(a), &determinant);
    value_release(&session->heap, make(work));
    if (!regular) {
        value_release(&session->heap, make(b));
        return fail(session, at, "matrix is singular");
    }
    *result = make(b);
    return true;
}

static bool square(Session *session, const Node *at, Value value, const char *name)
{
    if (value.kind != VALUE_MATRIX || value.matrix->rows != value.matrix->columns)
        return fail(session, at, "%s expects a square matrix", name);
    if (value.matrix->rows > 500)
        return fail(session, at, "matrix is too large");
    return true;
}

static bool from_rows(Session *session, const Node *at, Value rows, Value *result)
{
    static const char *const SHAPE = "matrix expects rows of numbers, all of one length";
    if (rows.kind != VALUE_LIST || !rows.list->count || rows.list->items[0].kind != VALUE_LIST)
        return fail(session, at, SHAPE);
    size_t height = rows.list->count, width = rows.list->items[0].list->count;
    for (size_t i = 0; i < height; i++) {
        Value row = rows.list->items[i];
        double ignored;
        if (row.kind != VALUE_LIST || row.list->count != width || !width)
            return fail(session, at, SHAPE);
        for (size_t j = 0; j < width; j++)
            if (!value_real(row.list->items[j], &ignored))
                return fail(session, at, SHAPE);
    }
    Matrix *m = matrix_new(&session->heap, height, width);
    if (!m)
        return fail(session, at, "out of memory");
    for (size_t i = 0; i < height; i++)
        for (size_t j = 0; j < width; j++)
            value_real(rows.list->items[i].list->items[j], &m->cells[i * width + j]);
    *result = make(m);
    return true;
}

static bool to_rows(Session *session, const Node *at, const Matrix *m, Value *result)
{
    List *rows = list_new(&session->heap, m->rows);
    if (!rows)
        return fail(session, at, "out of memory");
    Value value = {VALUE_LIST, .list = rows};
    for (size_t i = 0; i < m->rows; i++) {
        List *row = list_new(&session->heap, m->columns);
        if (!row) {
            value_release(&session->heap, value);
            return fail(session, at, "out of memory");
        }
        for (size_t j = 0; j < m->columns; j++)
            row->items[j] = (Value){VALUE_NUMBER, .number = m->cells[i * m->columns + j]};
        rows->items[i] = (Value){VALUE_LIST, .list = row};
    }
    list_seal(rows); // two levels, well within the limit
    *result = value;
    return true;
}

static bool linsolve(Session *session, const Node *at, const Value *arguments, Value *result)
{
    if (!square(session, at, arguments[0], "linsolve"))
        return false;
    const Matrix *a = arguments[0].matrix;
    Value b = arguments[1];
    bool list = b.kind == VALUE_LIST;
    if (!list && b.kind != VALUE_MATRIX)
        return fail(session, at, "linsolve expects a list or matrix as right side");
    if ((list ? b.list->count : b.matrix->rows) != a->rows)
        return fail(session, at, "matrix sizes do not fit");
    // Bounds the work, as for a product.
    double width = list ? 1 : (double)b.matrix->columns;
    if ((double)a->rows * (double)a->rows * ((double)a->rows + width) > 5e8)
        return fail(session, at, "matrix is too large");
    Matrix *x = list ? matrix_new(&session->heap, a->rows, 1) : copy(session, b.matrix);
    if (!x)
        return fail(session, at, "out of memory");
    for (size_t i = 0; list && i < a->rows; i++) {
        if (!value_real(b.list->items[i], &x->cells[i])) {
            value_release(&session->heap, make(x));
            return fail(session, at, "linsolve expects numbers on the right side");
        }
    }
    Value solution;
    if (!solve_into(session, at, a, x, &solution))
        return false;
    if (!list) {
        *result = solution;
        return true;
    }
    List *items = list_new(&session->heap, a->rows);
    for (size_t i = 0; items && i < a->rows; i++)
        items->items[i] = (Value){VALUE_NUMBER, .number = solution.matrix->cells[i]};
    value_release(&session->heap, solution);
    if (!items)
        return fail(session, at, "out of memory");
    *result = (Value){VALUE_LIST, .list = items};
    return true;
}

static bool identity(Session *session, const Node *at, Value size, Value *result)
{
    double n;
    if (!value_real(size, &n) || n != floor(n) || n < 1 || n > 500)
        return fail(session, at, "identity expects a whole number from 1 to 500");
    Matrix *m = matrix_new(&session->heap, (size_t)n, (size_t)n);
    if (!m)
        return fail(session, at, "out of memory");
    for (size_t i = 0; i < m->rows * m->columns; i++)
        m->cells[i] = i % (m->columns + 1) == 0;
    *result = make(m);
    return true;
}

bool call_matrix(Session *session, const Node *at, int core, const Value *arguments, Value *result)
{
    Value first = arguments[0];
    if (core == CORE_MATRIX)
        return from_rows(session, at, first, result);
    if (core == CORE_IDENTITY)
        return identity(session, at, first, result);
    if (core == CORE_LINSOLVE)
        return linsolve(session, at, arguments, result);
    if (first.kind != VALUE_MATRIX)
        return fail(session, at, "%s expects a matrix", core_name(core));
    const Matrix *m = first.matrix;
    if (core == CORE_ROWS)
        return to_rows(session, at, m, result);
    if (core == CORE_TRANSPOSE) {
        Matrix *t = matrix_new(&session->heap, m->columns, m->rows);
        if (!t)
            return fail(session, at, "out of memory");
        for (size_t i = 0; i < m->rows; i++)
            for (size_t j = 0; j < m->columns; j++)
                t->cells[j * m->rows + i] = m->cells[i * m->columns + j];
        *result = make(t);
        return true;
    }
    if (!square(session, at, first, core_name(core)))
        return false;
    if (core == CORE_DET) {
        Matrix *work = copy(session, m);
        if (!work)
            return fail(session, at, "out of memory");
        double determinant;
        eliminate(work, nullptr, 0, &determinant);
        // A nan cell would otherwise be taken for a zero pivot.
        for (size_t i = 0; i < m->rows * m->columns; i++)
            if (isnan(m->cells[i]))
                determinant = m->cells[i];
        *result = (Value){VALUE_NUMBER, .number = determinant};
        value_release(&session->heap, make(work));
        return true;
    }
    Value unit; // inverse
    if (!identity(session, at, (Value){VALUE_NUMBER, .number = (double)m->rows}, &unit))
        return false;
    return solve_into(session, at, m, unit.matrix, result);
}
