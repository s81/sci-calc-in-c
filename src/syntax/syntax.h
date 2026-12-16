#pragma once
#include <stddef.h>

typedef struct {
    int line, column;
    char message[160];
} Error;

typedef enum { NODE_NUMBER, NODE_NEGATE, NODE_BINARY } NodeKind;

typedef struct Node {
    NodeKind kind;
    char op;               // NODE_BINARY: + - * / ^
    double number;
    struct Node *left, *right;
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
