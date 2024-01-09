#define PY_SSIZE_T_CLEAN
#include <Python.h>
#include "vmutils.h"

void pythonvm()
{
	const char* fname = "python/pythonexec.py";
    FILE *fp = fopen(fname, "r");
    if (!fp)
        ERR(fname);
    OK(fname);

	Py_Initialize();
    if (PyRun_SimpleFile(fp, fname))
        ERR("PyRun");
    Py_Finalize();
}

int main() {
    pythonvm();
    return EXIT_SUCCESS;
}

