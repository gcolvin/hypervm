#include "vmutils.h"
#include <spawn.h>
#include <sys/wait.h>

extern char **environ;

// unlink on normal exit - should also reap /tmp periodically
static char python_tmp[] = "tmp/hyper-XXXXXX";
static int execfd = -1;
static void tmp_file_handler(void) {
   if (execfd >= 0) {
      close(execfd);
      execfd = -1;
   }
   unlink(python_tmp);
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
   atexit(tmp_file_handler);
   execfd = mkstemp(python_tmp);
   if (execfd < 0)
      ERR(python_tmp);

   // append python code to temporary file with necessary context so that
   // the message Header at start of code file is in the HyperVM class in
   // the python code to execute
   const char* prefix =
      "print(\"HTTP/1.1 202 Accepted\")\n"
      "class HyperVM:\n"
      "    Header = \\\n";
   const int xlen = strlen(prefix);
   if (write(execfd, prefix, xlen) < xlen)
      ERR("write python tmp");
   if (append_file(codefd, execfd, -1) < 0)
      ERR("append_file tmp");

   // use pylint to check code first
//   char *argv_pylint[] = {"pylint", python_tmp, NULL};
//   run_child(argv_pylint);

   // use python3 to run the temporary python file
   char *argv_python[] = {"python3", python_tmp, NULL};
   run_child(argv_python);

   return EXIT_SUCCESS;
}

int main(int argc, char **argv)
{
   if (argc < 2)
      ERR("hyper_python <python_code>");
   return hyper_python(argv[1]);
}
