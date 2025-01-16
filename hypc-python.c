#include "vmutils.h"
#include <spawn.h>
#include <sys/wait.h>

extern char **environ;

int run_python(const char* python_code, const char* python_libs)
{
  // temporary file for copy of actual program to run
   char python_tmp[] = { "/tmp/hypc-python-XXXXXXXX" };
   int fdtmp = mkstemp(python_tmp);
   if (fdtmp < 0) {
      ERR("mkstemp");
   }
   unlink(python_tmp);

   // open the python code then unlink so it will be gone when process exits
   int fdcod = 0;
   if (python_libs) {
      fdcod = open(python_code, O_RDONLY);
      unlink(python_code);
      if (!fdcod)
         ERR("fopen");
   }

   // prepend optional python libraries to temporary file
   FILE *fplib = 0;
   if (python_libs) {
      fplib = fopen(python_libs, "r");
      if (!fplib)
         ERR("fopen");
      if (copy_file(fileno(fplib), fdtmp, -1) == -1)
         ERR("copy_file");
   }

   // append python code to temporary file
   if (copy_file(fdcod, fdtmp, -1) == -1)
      ERR("copy_file");

   // crank up python and run the temporary python file
   char *argv_python_tmp[] = {python_tmp, NULL};
   int pid;
   int err = posix_spawn(&pid, "python3", NULL, NULL, argv_python_tmp, environ);
   if (err)
      ERR("posix_spawn");

   // wait on child, if any, then close temp files
   int status;
   if (waitpid(pid, &status, 0) == -1)
      ERR("waitpid");
   close(fdtmp);
   close(fdcod);
   fclose(fplib);
   return EXIT_SUCCESS;
}

int main(int argc, char **argv) {
   if (argc < 2)
      ERR("run_python <python_code> [<python_libs]");
   return run_python(argv[1],argv[2]);
}
