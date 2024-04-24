#define PY_SSIZE_T_CLEAN
#include <Python.h>
#include "vmutils.h"

int hypc_python(const char* python_file)
{
   // open the program file and unlink so it will be gone when process is
   FILE *fp = fopen(python_file, "r");
   unlink(python_file);
   if (!fp)
      ERR("fopen", python_file);

   // crank up python and run the python_file
   Py_Initialize();
   int err = PyRun_SimpleFile(fp, python_file))
   fclose(fp);
   if (err)
      ERR("PyRun_SimpleFile", python_file);

   Py_Finalize();
   return EXIT_SUCCESS;
}

int main(int argc, char **argv) {
   return hypc-python(argv[1]);
}
