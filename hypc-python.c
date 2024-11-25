#define PY_SSIZE_T_CLEAN
#include <Python.h>
#include "vmutils.h"

static const char USAGE[] =
   "Usage: hypc_python python_file [[subcommand [[--arg] ...] ...]\n";

int run_python(const char* python_file, int argc, char **argv)
{
   // fail fast if no program
   FILE *fp = fopen(python_file, "r");
   if (!fp)
      ERR(python_file);

   // optionally run sub-commands, like pylint, before running program
   if (argc) {
      int n = malloc((1 + argc)*(32 + FILENAME_MAX));
      char* command = malloc(n);
      while (argc--) {
         if ((n -= (1 + strln(argv))) < 0)                  ERR("command len");
         if ((command = strcat(command, " ")) == NULL)      ERR("strcat");
         if ((command = strcat(command, *argv++)) == NULL)  ERR("strcat");
      }
      if ((n -= 1 + (strln(python_file))) < 0)              ERR("command len");
      if ((command = strcat(command, " ")) == NULL)         ERR("strcat");
      if ((command = strcat(command, python_file)) == NULL) ERR("strcat");
      if (system(command))
         ERR(command);
      free(command);
   }

   // crank up python and run the python_file
   Py_Initialize();
   int err = PyRun_SimpleFile(fp, python_file);
   fclose(fp);
   if (err)
      ERR("PyRun_SimpleFile");

   Py_Finalize();
   return EXIT_SUCCESS;
}

int main(int argc, char **argv)
{
   if (2 <= argc)
      return run_python(argv[1], argc - 2, &argv[2]);
   fprintf(stderr, USAGE);
   return(EXIT_FAILURE);
}

