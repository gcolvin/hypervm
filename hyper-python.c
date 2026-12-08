// hyper-python: a VM that runs a Python source file with the system python3.
//
//    hyper-python <code-file> [args...]
//
// vmexec invokes it with the client's socket as stdin/stdout, so the
// program's input() and print() talk to the client.  Everything after the
// code file (e.g. --hyper <json>) is passed through in sys.argv.
//
// This VM restricts nothing itself, and neither do the others: vmexec
// confines every VM the same way before exec'ing it (the budget's limits,
// an unprivileged uid, a session it can kill, and with -j the jail: no
// network, a read-only system, a seccomp policy), so the sandbox is the
// node's, not each language's.  Python has no sandbox of its own to add;
// a Python program is a native process with the whole system-call
// surface, and the kernel is the only wall around it.  See README
// "Security boundary" and, for the language that carries its own wall,
// hyper-wasm.c.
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
