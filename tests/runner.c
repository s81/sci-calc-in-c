// Runs one .calc file and compares the output with the .out file beside it.
#include "../src/eval/eval.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>


typedef struct {
    char text[16384];
    size_t length;
} Output;

static void collect(void *context, const char *line)
{
    Output *out = context;
    int n = snprintf(out->text + out->length, sizeof out->text - out->length, "%s\n", line);
    if (n < 0 || (size_t)n >= sizeof out->text - out->length) {
        fputs("runner: output too long\n", stderr);
        exit(1);
    }
    out->length += (size_t)n;
}

static bool read_file(const char *path, char *buffer, size_t size)
{
    FILE *file = fopen(path, "r");
    if (!file) {
        fprintf(stderr, "runner: cannot read %s\n", path);
        return false;
    }
    size_t n = fread(buffer, 1, size - 1, file);
    buffer[n] = '\0';
    bool complete = !ferror(file) && feof(file);
    fclose(file);
    return complete;
}

int main(int argc, char **argv)
{
    static char source[16384], expected[16384];
    static Output out;
    char expected_path[1024];

    if (argc != 2) {
        fputs("usage: runner file.calc\n", stderr);
        return 2;
    }
    const char *dot = strrchr(argv[1], '.');
    if (!dot)
        return 2;
    snprintf(expected_path, sizeof expected_path, "%.*s.out", (int)(dot - argv[1]), argv[1]);
    if (!read_file(argv[1], source, sizeof source) || !read_file(expected_path, expected, sizeof expected))
        return 1;

    [[owner]] Session *session = session_new();
    if (!session)
        return 1;
    session_run(session, source, collect, &out);
    session_free(session);

    if (strcmp(out.text, expected) != 0) {
        printf("FAIL %s\n--- expected\n%s--- got\n%s", argv[1], expected, out.text);
        return 1;
    }
    printf("ok   %s\n", argv[1]);
    return 0;
}
