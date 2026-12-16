// Deliberately does not include files.h; see there.
#include <stdio.h>

FILE *file_open(const char *path, const char *mode) { return fopen(path, mode); }

void file_close(FILE *file) { fclose(file); }
