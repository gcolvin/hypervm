#define PY_SSIZE_T_CLEAN
#include <Python.h>
#include "vmutils.h"

void pythonvm(const char* fname)
{
   FILE *fp = fopen(fname, "r");
   if (!fp)
      printf("HTTP/1.1 404 fopen(%s) failed\r\n\r\n", fname);

   Py_Initialize();
   if (PyRun_SimpleFile(fp, fname))
      printf("HTTP/1.1 418 PyRun..(%s) failed\r\n\r\n", fname);
   Py_Finalize();
}

int main(int argc, char **argv) {
    pythonvm(argv[1]);
    return EXIT_SUCCESS;
}

