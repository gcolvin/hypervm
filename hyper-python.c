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
   // no tracing here: in JSON mode stderr belongs to the client
   argv[0] = "python3";
   execvp("python3", argv);
   ERR("python3");       // exec does not return on success
}
