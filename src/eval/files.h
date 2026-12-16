#pragma once
#include <stdio.h>

// fopen and fclose carry no ownership attributes, and tcc-win ignores them on a
// redeclaration. These are declared here and defined in a file that does not
// include this header, so the checker trusts the declarations.

[[owner]] FILE *file_open(const char *path, const char *mode);
void file_close([[owner]] FILE *file);
