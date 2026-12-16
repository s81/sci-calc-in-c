// Running source text: statements and imports.
#include "session.h"
#include "files.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { IMPORT_DEPTH_LIMIT = 64, SOURCE_LIMIT = 1 << 20 };

bool session_set_library_folder(Session *session, const char *folder)
{
    free(session->library_folder);
    session->library_folder = strdup(folder);
    return session->library_folder != nullptr;
}

// Emit is null for imported files, whose expressions print nothing.
bool run_statement(Session *session, Code *code, const Node *node, Emit emit, void *context)
{
    if (node->kind == NODE_IMPORT)
        return run_import(session, node);
    if (node->kind == NODE_DEFINE) {
        Function *function = function_new(&session->heap, node, code, nullptr);
        if (!function)
            return fail(session, node, "out of memory");
        return define_global(session, node, node->name, (Value){VALUE_FUNCTION, .function = function});
    }
    Value value;
    if (!evaluate(session, node->kind == NODE_ASSIGN ? node->left : node, nullptr, &value))
        return false;
    if (node->kind == NODE_ASSIGN)
        return define_global(session, node, node->name, value);
    bool ok = true;
    if (emit) {
        char *line = format_value(value);
        if (line)
            emit(context, line);
        else
            ok = fail(session, node, "out of memory");
        free(line);
    }
    value_release(&session->heap, value);
    return ok;
}

// name is that of an imported file, or null for text typed by the user.
static bool run_source(Session *session, const char *source, const char *name, const char *folder,
                       Emit emit, void *context)
{
    Code *code = code_new(&session->heap);
    if (!code)
        return fail(session, nullptr, "out of memory");
    bool ok = parse(source, name, folder, &code->program, &session->error);
    for (size_t i = 0; i < code->program.count; i++)
        code->program.statements[i]->code = code;
    for (Node *node = code->program.nodes; node; node = node->allocated)
        node->code = code;
    for (size_t i = 0; ok && i < code->program.count; i++)
        ok = run_statement(session, code, code->program.statements[i], emit, context);
    code_release(&session->heap, code);
    return ok;
}

static bool is_absolute(const char *path) { return path[0] == '\\' || path[0] == '/' || strchr(path, ':'); }

// Writes folder\name into full as a canonical path; false if no such file opens.
static bool find_in(const char *folder, const char *name, char *full, size_t size)
{
    char joined[1024];
    int length = !folder || !*folder || is_absolute(name)
                     ? snprintf(joined, sizeof joined, "%s", name)
                     : snprintf(joined, sizeof joined, "%s\\%s", folder, name);
    if (length < 0 || (size_t)length >= sizeof joined || !file_full_path(joined, full, size) ||
        strncmp(full, "\\\\.\\", 4) == 0) // a device such as CON or NUL
        return false;
    FILE *file = file_open(full, "rb");
    if (!file)
        return false;
    file_close(file);
    return true;
}

static char *read_source(const char *path)
{
    [[owner]] FILE *file = file_open(path, "rb");
    if (!file)
        return nullptr;
    [[owner]] char *text = malloc(SOURCE_LIMIT + 1);
    if (!text) {
        file_close(file);
        return nullptr;
    }
    size_t length = fread(text, 1, SOURCE_LIMIT, file);
    bool complete = !ferror(file) && feof(file) && !memchr(text, '\0', length);
    file_close(file);
    if (!complete) {
        free(text);
        return nullptr;
    }
    text[length] = '\0';
    if (strncmp(text, "\xEF\xBB\xBF", 3) == 0)
        memmove(text, text + 3, length - 2);
    return text;
}

static const char *base_name(const char *path)
{
    const char *name = path;
    for (const char *at = path; *at; at++)
        if (*at == '\\' || *at == '/')
            name = at + 1;
    return name;
}

static bool load(Session *session, const Node *node, size_t index)
{
    const char *path = session->imports[index].path;
    char folder[1024];
    snprintf(folder, sizeof folder, "%.*s", (int)(base_name(path) - path), path);
    char *source = read_source(path);
    if (!source)
        return fail(session, node, "cannot read \"%s\"", node->name);
    session->import_depth++;
    bool ok = run_source(session, source, base_name(path), folder, nullptr, nullptr);
    session->import_depth--;
    free(source);
    return ok;
}

// Each file is loaded once per run; meeting one that is still loading is a cycle.
bool run_import(Session *session, const Node *node)
{
    char full[1024];
    // A shared file must not make the computer contact another one.
    if (strchr("\\/", node->name[0]) && node->name[0] && node->name[1] &&
        strchr("\\/", node->name[1]))
        return fail(session, node, "cannot import from a network path");
    if (!find_in(node->folder, node->name, full, sizeof full) &&
        !find_in(session->library_folder, node->name, full, sizeof full))
        return fail(session, node, "cannot read \"%s\"", node->name);
    for (size_t i = 0; i < session->import_count; i++) {
        if (_stricmp(session->imports[i].path, full) != 0)
            continue;
        if (session->imports[i].loading)
            return fail(session, node, "circular import of \"%s\"", node->name);
        return true;
    }
    if (session->import_depth >= IMPORT_DEPTH_LIMIT)
        return fail(session, node, "imports are nested too deeply");
    Import *grown = realloc(session->imports, (session->import_count + 1) * sizeof *grown);
    if (grown)
        session->imports = grown;
    char *path = grown ? strdup(full) : nullptr;
    if (!path)
        return fail(session, node, "out of memory");
    size_t index = session->import_count++;
    session->imports[index] = (Import){path, true};
    bool ok = load(session, node, index);
    session->imports[index].loading = false;
    return ok;
}

static void emit_error(const Error *error, Emit emit, void *context)
{
    char line[320];
    if (!error->line)
        snprintf(line, sizeof line, "error: %s", error->message);
    else
        snprintf(line, sizeof line, "error %d:%d%s%s: %s", error->line, error->column,
                 *error->file ? " in " : "", error->file, error->message);
    emit(context, line);
}

bool session_run(Session *session, const char *source, Emit emit, void *context)
{
    atomic_store(&session->stop, false);
    bool ok = run_source(session, source, nullptr, nullptr, emit, context);
    if (!ok)
        emit_error(&session->error, emit, context);
    for (size_t i = 0; i < session->import_count; i++)
        free(session->imports[i].path);
    free(session->imports);
    session->imports = nullptr;
    session->import_count = 0;
    return ok;
}
