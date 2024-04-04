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

// read \r\n terminated sequences from stdin append to lines
// realloc lines as needed
char* readln(char* lines);
void writeln(const char* lines);
void freeln(char* lines);
