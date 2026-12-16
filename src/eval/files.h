#pragma once
#include <stdio.h>

// fopen and fclose carry no ownership attributes, and tcc-win ignores them on a
// redeclaration. These are declared here and defined in a file that does not
// include this header, so the checker trusts the declarations.

[[owner]] FILE *file_open([[borrow]] const char *path, [[borrow]] const char *mode);
void file_close([[owner]] FILE *file);
// The canonical form of a UTF-8 path; false if it does not fit.
bool file_full_path([[borrow]] const char *path, char *full, size_t size);
