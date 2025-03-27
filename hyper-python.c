#include "vmutils.h"
#include <spawn.h>
#include <sys/wait.h>

extern char **environ;

// close on normal exit - should also reap /tmp periodically
static int execfd = 0;
static void tmp_file_handler(void) {
   if (execfd >= 0)
      close(execfd);
}

static void run_child(char *argv[])
{
   OK("run_child");
   OK(argv[0]);
   int pid;
   int err = posix_spawnp(&pid, argv[0], NULL, NULL, argv, NULL);
   if (err)
      ERR("posix_spawnp");

   int status;
   if (waitpid(pid, &status, 0) == -1)
      ERR("waitpid");
}

int hyper_python(char* python_code)
{
   OK("hyper_python");
   OK(python_code);
   int codefd = open(python_code, O_RDONLY);
      if (codefd == -1)
         ERR(python_code);

   // try to create temporary file for copy of actual program to run
   char python_tmp[FILENAME_MAX];
   execfd = tmp_file("./tmp", python_tmp);
   if (execfd < 0)
      ERR(python_tmp);
   atexit(tmp_file_handler);

   // copy python code to temporary file with necessary context
   // so that message Header is in HyperVM namespace in program code
   const char* prefix =
      "print(\"HTTP/1.1 202 Accepted\")\n"
      "class HyperVM:\n"
      "    Header = \\\n";
   const int xlen = strlen(prefix);
   if (write(execfd, prefix, xlen) < xlen)
      ERR("write python tmp");
   if (copy_file(codefd, execfd, -1) < 0)
      ERR("copy_file tmp");
   close(execfd);

   // use pylint to check code first
//   char *argv_pylint[] = {"pylint", python_tmp, NULL};
//   run_child(argv_pylint);

   // use python3 to run the temporary python file
   char *argv_python[] = {"python3", python_tmp, NULL};
   run_child(argv_python);

   return EXIT_SUCCESS;
}

int main(int argc, char **argv) {
   if (argc < 2)
      ERR("hyper_python <python_code>");
   return hyper_python(argv[1]);
}
