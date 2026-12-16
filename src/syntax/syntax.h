#pragma once
#include <stddef.h>

typedef struct {
    int line, column;
    char message[160];
} Error;

typedef enum {
    NODE_NUMBER,
    NODE_BOOL,
    NODE_NAME,
    NODE_NEGATE, // -left
    NODE_BINARY, // left op right
    NODE_IF,     // if left then right else other
    NODE_LET,    // let name = left in right
    NODE_CALL,   // left(items...)
    NODE_ASSIGN, // name = left
    NODE_DEFINE, // name(items...) = left; items are NODE_NAME
} NodeKind;

typedef enum {
    OP_ADD, OP_SUBTRACT, OP_MULTIPLY, OP_DIVIDE, OP_POWER,
    OP_LESS, OP_LESS_EQUAL, OP_GREATER, OP_GREATER_EQUAL, OP_EQUAL, OP_NOT_EQUAL,
} Operator;

typedef struct Node {
    NodeKind kind;
    Operator op;
    double number; // NODE_NUMBER, and NODE_BOOL as 0 or 1
    char *name;
    struct Node *left, *right, *other;
    struct Node **items;
    size_t item_count;
    int line, column;
    int depth;
    struct Node *allocated; // next node of the same program, for freeing
} Node;

typedef struct {
    Node **statements;
    size_t count;
    Node *nodes;
} Program;

// On failure fills *error and leaves *program empty.
bool parse(const char *source, Program *program, Error *error);
void program_free(Program *program);
