#define PY_SSIZE_T_CLEAN
#include <Python.h>
#include "vmutils.h"

void pythonvm()
{
    Py_Initialize();
    char* code = readcode();
    if (PyRun_SimpleString(code)) {
        free(code);
        ERR("PyRun_AnyFile()");
    }
    free(code);
    Py_Finalize();
    OK("pythonvm");
}

int main() {
   pythonvm();
   return EXIT_SUCCESS;
}

