// hyper-python: a VM that runs a Python source file with the system python3.
//
//    hyper-python <code-file> [args...]
//
// vmexec invokes it with the client's socket as stdin/stdout, so the
// program's input() and print() talk to the client.  Everything after the
// code file (e.g. --hyper <json>) is passed through in sys.argv.
//
// A real deployment would want to restrict the interpreter (no network,
// no filesystem, time and memory limits) before exec'ing it; this one
// relies on whatever sandbox hypervm itself runs inside.
#include "vmutils.h"

int main(int argc, char** argv)
{
   if (argc < 2)
      ERR("usage: hyper-python <code-file> [args...]");
   // the runtime library the program may import lives in lib/ beside this
   // VM (build/lib outside the jail, /vms/lib inside); put it on the path
   char self[PATH_MAX], lib[PATH_MAX + 32];
   if (realpath(argv[0], self)) {
      char* slash = strrchr(self, '/');
      if (slash) {
         *slash = 0;
         const char* old = getenv("PYTHONPATH");
         snprintf(lib, sizeof lib, "PYTHONPATH=%s/lib%s%s", self, old && *old ? ":" : "", old ? old : "");
         putenv(lib);
      }
   }
   // no tracing here: in JSON mode stderr belongs to the client
   argv[0] = "python3";
   execvp("python3", argv);
   ERR("python3");       // exec does not return on success
}
