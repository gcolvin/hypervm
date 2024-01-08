#include <stdlib.h>
#include <stdio.h>

// very simple tracing and error reporting
//
#ifdef NDEBUG 
    #define ERR(msg) exit(EXIT_FAILURE)
    #define OK(msg)
#else
    #define ERR(msg) (perror(msg), exit(EXIT_FAILURE))
    #define OK(msg) fprintf(stderr,"\nOK: %s\n",msg)
#endif


