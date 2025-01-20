#include "vmutils.h"
#include <spawn.h>
#include <sys/wait.h>

extern char **environ;

void run_child(char *argv[])
{
   int pid;
   int err = posix_spawnp(&pid, argv[0], NULL, NULL, argv, NULL);
   if (err)
      ERR("posix_spawnp");

   int status;
   if (waitpid(pid, &status, 0) == -1)
      ERR("waitpid");
}

int run_python(const char* python_code, const char* python_libs)
{
   // create temporary file for copy of actual program to run
   char python_tmp[] = { "/tmp/hypc-python-XXXXXX" };
   int exefd = mkstemp(python_tmp);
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

   // append optional python code to temporary file
   int codfd = 0;
   if (python_code) {
      codfd = open(python_code, O_RDONLY);
      if (!codfd)
         ERR("fopen");
      if (copy_file(codfd, exefd, -1) == -1)
         ERR("copy_file");
      close(codfd);
   }

   // use pylint to check code first
   char *argv_pylint[] = {"pylint", python_tmp, NULL};
   run_child(argv_pylint);

   // use python to run the (possibly empty) temporary python file
   char *argv_python[] = {"python3", python_tmp, NULL};
   run_child(argv_python);

   close(exefd);
   unlink(python_tmp);
   return EXIT_SUCCESS;
}

int main(int argc, char **argv) {
   if (argc < 2)
      ERR("run_python <python_code> [<python_libs>]");
   return run_python(argv[1],argv[2]);
}
