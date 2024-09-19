#define PY_SSIZE_T_CLEAN
#include <Python.h>
#include "vmutils.h"

static const char USAGE[] =
   "Usage: hypc_python python_file [--lint]\n";

int run_python(const char* python_file, const char* lint)
{
   // open the program file and unlink so it will be gone when process exits
   FILE *fp = fopen(python_file, "r");
   unlink(python_file);
   if (!fp)
      ERR(python_file);

   // accept only error-free programs
   int err = 0;
   if (lint && strcmp(lint, "--lint") == 0) {
      char command[22 + FILENAME_MAX];
      err = sprintf(command, "pylint --errors-only %s", python_file);
      if (err < 0)
         ERR("sprintf");
      err = system(command);
      if (err)
         ERR(command);
   }

   // crank up python and run the python_file
   Py_Initialize();
   err = PyRun_SimpleFile(fp, python_file);
   fclose(fp);
   if (err)
      ERR("PyRun_SimpleFile");

   Py_Finalize();
   return EXIT_SUCCESS;
}

int main(int argc, char **argv)
{
   fprintf(stderr,
      "argc=%d argv[0]=%s argv[1]=%s argv[2]=%sn",
      argc,argv[0],argv[1],argv[2]);
   if (2 <= argc && argc <= 3)
      return run_python(argv[1], argv[2]);
   fprintf(stderr, USAGE);
   return(EXIT_FAILURE);
}

