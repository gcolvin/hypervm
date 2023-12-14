#define PY_SSIZE_T_CLEAN
#include <Python.h>
#include <stdio.h>
#include <memory.h>
#include "vmutils.h"

void pythonvm()
{
    Py_Initialize();
    const char* code = readcode();
    if (PyRun_SimpleString(code)) {
        free(code);
        ERR("PyRun_AnyFile()");
    }
    free(code);
    Py_Finalize();
    OK("pythonvm");
}

main() {
   pythonvm();
}

