#include "syntax.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { NESTING_LIMIT = 1000 };

typedef enum { TOKEN_END, TOKEN_SEPARATOR, TOKEN_NUMBER, TOKEN_DECIMAL, TOKEN_IMAGINARY, TOKEN_NAME, TOKEN_STRING, TOKEN_SYMBOL } TokenKind;

typedef struct {
    TokenKind kind;
    char symbol[3];
    const char *start; // TOKEN_NAME, and TOKEN_STRING without quotes
    int length;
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
        snprintf(p->error->file, sizeof p->error->file, "%s",
                 p->program->file ? p->program->file : "");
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

static bool is_letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }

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
        t->start = p->at;
        t->length = (int)(end - p->at);
        step(p, (size_t)t->length);
        if ((*p->at == 'd' || *p->at == 'i') && !is_letter(p->at[1]) && !is_digit(p->at[1])) {
            t->kind = *p->at == 'd' ? TOKEN_DECIMAL : TOKEN_IMAGINARY;
            step(p, 1);
        }
    } else if (c == '"') {
        size_t length = strcspn(p->at + 1, "\"\n");
        if (p->at[1 + length] != '"') {
            fail(p, "unterminated string");
            t->kind = TOKEN_END;
            return;
        }
        t->kind = TOKEN_STRING;
        t->start = p->at + 1;
        t->length = (int)length;
        step(p, length + 2);
    } else if (is_letter(c)) {
        t->kind = TOKEN_NAME;
        t->start = p->at;
        t->length = 0;
        while (is_letter(p->at[t->length]) || is_digit(p->at[t->length]))
            t->length++;
        step(p, (size_t)t->length);
    } else if (strchr("+-*/^(),<>=[]", c) || (c == '!' && p->at[1] == '=')) {
        bool arrow = c == '-' && p->at[1] == '>';
        int length = arrow || (strchr("<>=!", c) && p->at[1] == '=') ? 2 : 1;
        t->kind = TOKEN_SYMBOL;
        memcpy(t->symbol, p->at, (size_t)length);
        t->symbol[length] = '\0';
        step(p, (size_t)length);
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

static bool at_symbol(const Parser *p, const char *symbol)
{
    return p->token.kind == TOKEN_SYMBOL && strcmp(p->token.symbol, symbol) == 0;
}

static bool is_word(const Token *t, const char *word)
{
    return t->kind == TOKEN_NAME && (size_t)t->length == strlen(word) &&
           memcmp(t->start, word, (size_t)t->length) == 0;
}

static bool is_reserved(const Token *t)
{
    static const char *const words[] = {"if", "then", "else", "let", "in", "true", "false", "import"};
    for (size_t i = 0; i < sizeof words / sizeof *words; i++)
        if (is_word(t, words[i]))
            return true;
    return false;
}

// Position is that of the token that starts the node.
static Node *new_node(Parser *p, NodeKind kind, int line, int column)
{
    Node *node = calloc(1, sizeof *node);
    if (!node)
        return fail(p, "out of memory");
    node->kind = kind;
    node->line = line;
    node->column = column;
    node->depth = 1;
    node->file = p->program->file;
    node->folder = p->program->folder;
    node->allocated = p->program->nodes;
    p->program->nodes = node;
    return node;
}

// False if child is missing or the tree would be too deep to evaluate.
static bool adopt(Parser *p, Node *parent, const Node *child)
{
    if (!child)
        return false;
    if (child->depth >= parent->depth)
        parent->depth = child->depth + 1;
    if (parent->depth > NESTING_LIMIT) {
        fail(p, "expression is nested too deeply");
        return false;
    }
    return true;
}

static char *copy_name(Parser *p)
{
    char *name = strndup(p->token.start, (size_t)p->token.length);
    if (!name)
        fail(p, "out of memory");
    return name;
}

static bool add_item(Parser *p, Node *node, Node *item)
{
    if (!adopt(p, node, item))
        return false;
    Node **grown = realloc(node->items, (node->item_count + 1) * sizeof *grown);
    if (!grown) {
        fail(p, "out of memory");
        return false;
    }
    grown[node->item_count++] = item;
    node->items = grown;
    return true;
}

static Node *expression(Parser *p);
static Node *unary(Parser *p);

// An operator or keyword at the end of a line continues the statement.
static void next_operand(Parser *p)
{
    next(p);
    while (p->token.kind == TOKEN_SEPARATOR && p->at[-1] == '\n')
        next(p);
}

static bool expect_word(Parser *p, const char *word)
{
    if (!is_word(&p->token, word)) {
        char message[32];
        snprintf(message, sizeof message, "expected \"%s\"", word);
        fail(p, message);
        return false;
    }
    next_operand(p);
    return true;
}

// Reads "open item, item close" into node, the current token being open.
static Node *sequence(Parser *p, Node *node, const char *close, const char *expected)
{
    if (!node)
        return nullptr;
    p->parentheses++;
    next(p);
    while (!at_symbol(p, close)) {
        if (!add_item(p, node, expression(p)))
            return nullptr;
        if (at_symbol(p, ","))
            next(p);
        else if (!at_symbol(p, close))
            return fail(p, expected);
    }
    p->parentheses--;
    next(p);
    return node;
}

static Node *primary(Parser *p)
{
    int line = p->token.line, column = p->token.column;
    bool boolean = is_word(&p->token, "true") || is_word(&p->token, "false");
    if (p->token.kind == TOKEN_NUMBER || boolean) {
        Node *node = new_node(p, boolean ? NODE_BOOL : NODE_NUMBER, line, column);
        if (!node)
            return nullptr;
        node->number = boolean ? is_word(&p->token, "true") : p->token.number;
        next(p);
        return node;
    }
    if (p->token.kind == TOKEN_IMAGINARY) {
        Node *node = new_node(p, NODE_IMAGINARY, line, column);
        if (!node)
            return nullptr;
        node->number = p->token.number;
        next(p);
        return node;
    }
    if (p->token.kind == TOKEN_STRING || p->token.kind == TOKEN_DECIMAL) {
        NodeKind kind = p->token.kind == TOKEN_STRING ? NODE_STRING : NODE_DECIMAL;
        Node *node = new_node(p, kind, line, column);
        if (!node || !(node->name = copy_name(p)))
            return nullptr;
        next(p);
        return node;
    }
    if (at_symbol(p, "["))
        return sequence(p, new_node(p, NODE_LIST, line, column), "]", "expected \",\" or \"]\"");
    if (p->token.kind == TOKEN_NAME && !is_reserved(&p->token)) {
        Node *node = new_node(p, NODE_NAME, line, column);
        if (!node || !(node->name = copy_name(p)))
            return nullptr;
        next(p);
        return node;
    }
    if (!at_symbol(p, "("))
        return fail(p, "expected a number, a name or \"(\"");
    p->parentheses++;
    next(p);
    Node *inner = expression(p);
    if (!inner)
        return nullptr;
    if (!at_symbol(p, ")"))
        return fail(p, "expected \")\"");
    p->parentheses--;
    next(p);
    return inner;
}

static Node *call(Parser *p, Node *callee)
{
    Node *node = new_node(p, NODE_CALL, callee->line, callee->column);
    if (!node || !adopt(p, node, callee))
        return nullptr;
    node->left = callee;
    return sequence(p, node, ")", "expected \",\" or \")\"");
}

static Node *binary(Parser *p, Operator op, Node *left, Node *right)
{
    if (!right)
        return nullptr;
    Node *node = new_node(p, NODE_BINARY, left->line, left->column);
    if (!node || !adopt(p, node, left) || !adopt(p, node, right))
        return nullptr;
    node->op = op;
    node->left = left;
    node->right = right;
    return node;
}

static Node *power(Parser *p)
{
    Node *base = primary(p);
    while (base && at_symbol(p, "("))
        base = call(p, base);
    if (!base || !at_symbol(p, "^"))
        return base;
    next_operand(p);
    return binary(p, OP_POWER, base, unary(p)); // right associative
}

static bool enter(Parser *p)
{
    if (++p->nesting <= NESTING_LIMIT)
        return true;
    fail(p, "expression is nested too deeply");
    return false;
}

static Node *negation(Parser *p)
{
    Node *node = new_node(p, NODE_NEGATE, p->token.line, p->token.column);
    if (!node)
        return nullptr;
    next_operand(p);
    return adopt(p, node, node->left = unary(p)) ? node : nullptr;
}

static Node *unary(Parser *p)
{
    if (!enter(p))
        return nullptr;
    Node *node = at_symbol(p, "-") ? negation(p) : power(p);
    p->nesting--;
    return node;
}

static Node *term(Parser *p)
{
    Node *left = unary(p);
    while (left && (at_symbol(p, "*") || at_symbol(p, "/"))) {
        Operator op = at_symbol(p, "*") ? OP_MULTIPLY : OP_DIVIDE;
        next_operand(p);
        left = binary(p, op, left, unary(p));
    }
    return left;
}

static Node *sum(Parser *p)
{
    Node *left = term(p);
    while (left && (at_symbol(p, "+") || at_symbol(p, "-"))) {
        Operator op = at_symbol(p, "+") ? OP_ADD : OP_SUBTRACT;
        next_operand(p);
        left = binary(p, op, left, term(p));
    }
    return left;
}

static Node *comparison(Parser *p)
{
    static const struct {
        const char *symbol;
        Operator op;
    } comparisons[] = {{"<", OP_LESS},           {"<=", OP_LESS_EQUAL}, {">", OP_GREATER},
                       {">=", OP_GREATER_EQUAL}, {"==", OP_EQUAL},      {"!=", OP_NOT_EQUAL}};
    Node *left = sum(p);
    for (size_t i = 0; left && i < sizeof comparisons / sizeof *comparisons; i++) {
        if (!at_symbol(p, comparisons[i].symbol))
            continue;
        next_operand(p);
        return binary(p, comparisons[i].op, left, sum(p));
    }
    return left;
}

static Node *conditional(Parser *p)
{
    Node *node = new_node(p, NODE_IF, p->token.line, p->token.column);
    if (!node)
        return nullptr;
    next_operand(p);
    if (!adopt(p, node, node->left = expression(p)) || !expect_word(p, "then"))
        return nullptr;
    if (!adopt(p, node, node->right = expression(p)) || !expect_word(p, "else"))
        return nullptr;
    return adopt(p, node, node->other = expression(p)) ? node : nullptr;
}

static Node *binding(Parser *p)
{
    Node *node = new_node(p, NODE_LET, p->token.line, p->token.column);
    if (!node)
        return nullptr;
    next_operand(p);
    if (p->token.kind != TOKEN_NAME || is_reserved(&p->token))
        return fail(p, "expected a name");
    if (!(node->name = copy_name(p)))
        return nullptr;
    next(p);
    if (!at_symbol(p, "="))
        return fail(p, "expected \"=\"");
    next_operand(p);
    if (!adopt(p, node, node->left = expression(p)) || !expect_word(p, "in"))
        return nullptr;
    return adopt(p, node, node->right = expression(p)) ? node : nullptr;
}

// Looks ahead, on a copy of the parser, for "name ->" or "(names) ->".
static bool starts_lambda(const Parser *p)
{
    Error ignored;
    Parser ahead = *p;
    ahead.error = &ignored;
    if (ahead.token.kind == TOKEN_NAME) {
        next(&ahead);
        return at_symbol(&ahead, "->");
    }
    if (!at_symbol(&ahead, "("))
        return false;
    ahead.parentheses++;
    next(&ahead);
    while (ahead.token.kind == TOKEN_NAME) {
        next(&ahead);
        if (at_symbol(&ahead, ","))
            next(&ahead);
    }
    if (!at_symbol(&ahead, ")"))
        return false;
    ahead.parentheses--;
    next(&ahead);
    return at_symbol(&ahead, "->");
}

static bool add_parameter(Parser *p, Node *lambda)
{
    if (p->token.kind != TOKEN_NAME || is_reserved(&p->token)) {
        fail(p, "expected a name");
        return false;
    }
    Node *name = new_node(p, NODE_NAME, p->token.line, p->token.column);
    if (!name || !(name->name = copy_name(p)) || !add_item(p, lambda, name))
        return false;
    next(p);
    return true;
}

static Node *lambda(Parser *p)
{
    Node *node = new_node(p, NODE_LAMBDA, p->token.line, p->token.column);
    if (!node)
        return nullptr;
    if (at_symbol(p, "(")) {
        p->parentheses++;
        next(p);
        while (!at_symbol(p, ")")) {
            if (!add_parameter(p, node))
                return nullptr;
            if (at_symbol(p, ","))
                next(p);
        }
        p->parentheses--;
        next(p);
    } else if (!add_parameter(p, node)) {
        return nullptr;
    }
    next_operand(p); // "->"
    return adopt(p, node, node->left = expression(p)) ? node : nullptr;
}

static Node *expression(Parser *p)
{
    if (starts_lambda(p)) {
        if (!enter(p))
            return nullptr;
        Node *node = lambda(p);
        p->nesting--;
        return node;
    }
    bool is_if = is_word(&p->token, "if");
    if (!is_if && !is_word(&p->token, "let"))
        return comparison(p);
    if (!enter(p))
        return nullptr;
    Node *node = is_if ? conditional(p) : binding(p);
    p->nesting--;
    return node;
}

// "name = value" and "name(a, b) = body" are recognised by what precedes "=".
static Node *statement(Parser *p)
{
    if (is_word(&p->token, "import")) {
        Node *node = new_node(p, NODE_IMPORT, p->token.line, p->token.column);
        if (!node)
            return nullptr;
        next(p);
        if (p->token.kind != TOKEN_STRING)
            return fail(p, "expected a file name in quotes");
        if (!(node->name = copy_name(p)))
            return nullptr;
        next(p);
        return node;
    }
    Node *target = expression(p);
    if (!target || !at_symbol(p, "="))
        return target;

    bool valid = target->kind == NODE_NAME;
    if (target->kind == NODE_CALL && target->left->kind == NODE_NAME) {
        valid = true;
        for (size_t i = 0; i < target->item_count; i++)
            valid = valid && target->items[i]->kind == NODE_NAME;
    }
    if (!valid)
        return fail(p, "only a name or name(parameters) can be defined");

    Node *node = new_node(p, target->kind == NODE_NAME ? NODE_ASSIGN : NODE_DEFINE,
                          target->line, target->column);
    if (!node)
        return nullptr;
    Node *name = target->kind == NODE_NAME ? target : target->left;
    node->name = name->name;
    name->name = nullptr;
    node->items = target->items;
    node->item_count = target->item_count;
    target->items = nullptr;
    target->item_count = 0;
    next_operand(p);
    return adopt(p, node, node->left = expression(p)) ? node : nullptr;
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

bool parse(const char *source, const char *file, const char *folder, Program *program,
           Error *error)
{
    *program = (Program){};
    error->file[0] = '\0';
    program->file = file ? strdup(file) : nullptr;
    program->folder = folder ? strdup(folder) : nullptr;
    if ((file && !program->file) || (folder && !program->folder)) {
        program_free(program);
        *error = (Error){.message = "out of memory"};
        return false;
    }
    Parser p = {.at = source, .line = 1, .column = 1, .program = program, .error = error};
    next(&p);
    while (!p.failed && p.token.kind != TOKEN_END) {
        if (p.token.kind == TOKEN_SEPARATOR) {
            next(&p);
            continue;
        }
        Node *node = statement(&p);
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
        free(node->name);
        free(node->items);
        free(node);
        node = following;
    }
    free(program->statements);
    free(program->file);
    free(program->folder);
    *program = (Program){};
}
