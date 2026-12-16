#include "syntax.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { NESTING_LIMIT = 1000 };

typedef enum { TOKEN_END, TOKEN_SEPARATOR, TOKEN_NUMBER, TOKEN_SYMBOL } TokenKind;

typedef struct {
    TokenKind kind;
    char symbol;
    double number;
    int line, column;
} Token;

typedef struct {
    const char *at;
    int line, column;
    int parentheses; // newlines inside parentheses do not end a statement
    int nesting;
    Token token;
    Program *program;
    Error *error;
    bool failed;
} Parser;

static Node *fail(Parser *p, const char *message)
{
    if (!p->failed) {
        p->failed = true;
        p->error->line = p->token.line;
        p->error->column = p->token.column;
        snprintf(p->error->message, sizeof p->error->message, "%s", message);
    }
    return nullptr;
}

static void step(Parser *p, size_t bytes)
{
    for (size_t i = 0; i < bytes; i++) {
        if (*p->at == '\n') {
            p->line++;
            p->column = 1;
        } else if ((*p->at & 0xC0) != 0x80) { // count characters, not UTF-8 bytes
            p->column++;
        }
        p->at++;
    }
}

static bool is_digit(char c) { return c >= '0' && c <= '9'; }

static void next(Parser *p)
{
    for (;;) {
        char c = *p->at;
        if (c == ' ' || c == '\t' || c == '\r' || (c == '\n' && p->parentheses > 0))
            step(p, 1);
        else if (c == '#')
            step(p, strcspn(p->at, "\n"));
        else
            break;
    }
    Token *t = &p->token;
    t->line = p->line;
    t->column = p->column;
    char c = *p->at;
    if (c == '\0') {
        t->kind = TOKEN_END;
    } else if (c == '\n' || c == ';') {
        t->kind = TOKEN_SEPARATOR;
        step(p, 1);
    } else if (is_digit(c) || (c == '.' && is_digit(p->at[1]))) {
        char *end;
        t->kind = TOKEN_NUMBER;
        t->number = strtod(p->at, &end);
        step(p, (size_t)(end - p->at));
    } else if (strchr("+-*/^()", c)) {
        t->kind = TOKEN_SYMBOL;
        t->symbol = c;
        step(p, 1);
    } else {
        int length = 1;
        while ((p->at[length] & 0xC0) == 0x80)
            length++;
        char message[64];
        snprintf(message, sizeof message, "unexpected character \"%.*s\"", length, p->at);
        fail(p, message);
        t->kind = TOKEN_END;
    }
}

static bool at_symbol(const Parser *p, char symbol)
{
    return p->token.kind == TOKEN_SYMBOL && p->token.symbol == symbol;
}

static Node *new_node(Parser *p, NodeKind kind, Node *left, Node *right)
{
    int depth = 1;
    if (left && left->depth >= depth)
        depth = left->depth + 1;
    if (right && right->depth >= depth)
        depth = right->depth + 1;
    if (depth > NESTING_LIMIT)
        return fail(p, "expression is nested too deeply");
    Node *node = calloc(1, sizeof *node);
    if (!node)
        return fail(p, "out of memory");
    node->kind = kind;
    node->left = left;
    node->right = right;
    node->depth = depth;
    node->allocated = p->program->nodes;
    p->program->nodes = node;
    return node;
}

static Node *expression(Parser *p);
static Node *unary(Parser *p);

static Node *primary(Parser *p)
{
    if (p->token.kind == TOKEN_NUMBER) {
        Node *node = new_node(p, NODE_NUMBER, nullptr, nullptr);
        if (!node)
            return nullptr;
        node->number = p->token.number;
        next(p);
        return node;
    }
    if (!at_symbol(p, '('))
        return fail(p, "expected a number or \"(\"");
    p->parentheses++;
    next(p);
    Node *inner = expression(p);
    if (!inner)
        return nullptr;
    if (!at_symbol(p, ')'))
        return fail(p, "expected \")\"");
    p->parentheses--;
    next(p);
    return inner;
}

static Node *binary(Parser *p, char op, Node *left, Node *right)
{
    if (!right)
        return nullptr;
    Node *node = new_node(p, NODE_BINARY, left, right);
    if (node)
        node->op = op;
    return node;
}

// An operator at the end of a line continues the statement.
static void next_operand(Parser *p)
{
    next(p);
    while (p->token.kind == TOKEN_SEPARATOR && p->at[-1] == '\n')
        next(p);
}

static Node *power(Parser *p)
{
    Node *base = primary(p);
    if (!base || !at_symbol(p, '^'))
        return base;
    next_operand(p);
    return binary(p, '^', base, unary(p)); // right associative
}

static Node *unary(Parser *p)
{
    if (++p->nesting > NESTING_LIMIT)
        return fail(p, "expression is nested too deeply");
    Node *node;
    if (at_symbol(p, '-')) {
        next_operand(p);
        Node *operand = unary(p);
        node = operand ? new_node(p, NODE_NEGATE, operand, nullptr) : nullptr;
    } else {
        node = power(p);
    }
    p->nesting--;
    return node;
}

static Node *term(Parser *p)
{
    Node *left = unary(p);
    while (left && (at_symbol(p, '*') || at_symbol(p, '/'))) {
        char op = p->token.symbol;
        next_operand(p);
        left = binary(p, op, left, unary(p));
    }
    return left;
}

static Node *expression(Parser *p)
{
    Node *left = term(p);
    while (left && (at_symbol(p, '+') || at_symbol(p, '-'))) {
        char op = p->token.symbol;
        next_operand(p);
        left = binary(p, op, left, term(p));
    }
    return left;
}

static bool add_statement(Parser *p, Node *node)
{
    Program *program = p->program;
    Node **grown = realloc(program->statements, (program->count + 1) * sizeof *grown);
    if (!grown) {
        fail(p, "out of memory");
        return false;
    }
    grown[program->count++] = node;
    program->statements = grown;
    return true;
}

bool parse(const char *source, Program *program, Error *error)
{
    *program = (Program){};
    Parser p = {.at = source, .line = 1, .column = 1, .program = program, .error = error};
    next(&p);
    while (!p.failed && p.token.kind != TOKEN_END) {
        if (p.token.kind == TOKEN_SEPARATOR) {
            next(&p);
            continue;
        }
        Node *node = expression(&p);
        if (!node || !add_statement(&p, node))
            break;
        if (p.token.kind != TOKEN_END && p.token.kind != TOKEN_SEPARATOR)
            fail(&p, "expected an operator or end of line");
    }
    if (p.failed)
        program_free(program);
    return !p.failed;
}

void program_free(Program *program)
{
    Node *node = program->nodes;
    while (node) {
        Node *following = node->allocated;
        free(node);
        node = following;
    }
    free(program->statements);
    *program = (Program){};
}
