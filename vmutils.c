#include "vmutils.h"

// read null or EOF terminated code from standard input
// return malloced string
char* readcode()
{
    int n=1024, i=0;
    char* code = calloc(n, 1);  
    if (code == NULL)
        ERR("readcode()");
    for (i=0; ;++i) {
        int ch = getchar();
        if (i == n)
           code = realloc(code, n *= 1.5);
        if (code == NULL)
           ERR("readcode()");
        if (ch == 0 || ch == EOF) {
           code[i] = 0;
           break;
        }
        code[i] = ch;
    }
    code = realloc(code, i);
    if (code == NULL)
        ERR("readcode()");
    OK("readcode:");
    puts(code);
    return code;
}
