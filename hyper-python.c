#include "vmutils.h"
#include <spawn.h>
#include <sys/wait.h>

extern char **environ;

static void run_child(char *argv[])
{
   OK("run_child");
   OK(argv[0]);

   // become VM process to exec code
   OK(argv[0]);
   umask(S_IRWXU);
   execv(argv[0], argv);

   // successful exec cannot return
   ERR(argv[0]);

}

int hyper_python(char** argv)
{
   OK("hyper_python");
   OK(argv[1]);

   // use pylint to check code first
//   char *argv_pylint[] = {"pylint", argv[1], NULL};
//   run_child(argv_pylint);

   // use python3 to run the python code
   argv[0] ="python3";
   run_child(argv);

   return EXIT_SUCCESS;
}

int main(int argc, char **argv)
{
   if (argc < 2)
      ERR("hyper_python <python code> [<hyper header>] <other args>]");
   return hyper_python(argv);
}
