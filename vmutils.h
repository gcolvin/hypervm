#include <stdlib.h>
#include <stdio.h>

// very simple tracing and error reporting
//
#define ERR(msg) (perror(msg), exit(EXIT_FAILURE))
#ifdef NDEBUG 
    #define OK(msg)
#else
    #define OK(msg) fprintf(stderr,"\nOK: %s\n",msg)
#endif

// read null or EOF terminated code from standard input
// return malloced string
extern char* readcode();

