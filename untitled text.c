#include "vmutils.h"
#include <spawn.h>
#include <sys/wait.h>

extern char **environ;

int run_python(const char* python_code, const char* python_libs)
{
   // open the python code to run
   int codfd = 0;
   if (python_code) {
      codfd = open(python_code, O_RDONLY);
      if (!codfd)
         ERR("fopen");
   }

   // create temporary file for copy of actual program to run
   char python_exe[] = { "/tmp/hypc-python-XXXXXX" };
   int exefd = mkstemp(python_exe);
   if (exefd < 0) {
      ERR("mkstemp");
   }

   // prepend optional python libraries to temporary file
   int libfd = 0;
   if (python_libs) {
      libfd = open(python_libs, O_RDONLY);
      if (!libfd)
         ERR("open");
      if (copy_file(libfd, exefd, -1) == -1)
         ERR("copy_file");
      close(libfd);
   }

   // append python code to temporary file
   if (copy_file(codfd, exefd, -1) == -1)
      ERR("copy_file");
   close(codfd);

   // crank up python and run the temporary python file
   char *argv_python_exe[] = {"python3", python_exe, NULL};
   int pid;
   int err = posix_spawnp(&pid, "python3", NULL, NULL, argv_python_exe, NULL);
   if (err)
      ERR("posix_spawn");

   // wait on child, if any and be rid of temporary file
   int status;
   if (waitpid(pid, &status, 0) == -1)
      ERR("waitpid");
   close(exefd);
   unlink(python_exe);
   return EXIT_SUCCESS;
}

int main(int argc, char **argv) {
   if (argc < 2)
      ERR("run_python <python_code> [<python_libs>]");
   return run_python(argv[1],argv[2]);
}
