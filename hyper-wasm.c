//
// hyper-wasm: the WebAssembly VM, metered.  Proof of concept.
//
// Runs the code file, a .wasm binary or .wat text with a WASI _start,
// under wasmtime, with the run's budget turned into things the
// runtime enforces exactly and deterministically:
//
//    cpu seconds  -> fuel, at FUEL_PER_SECOND (10^9) a second.  Fuel is
//                    a count of instructions the runtime charges as the
//                    program runs; when it is gone the program traps.
//                    The same program on the same input uses the same
//                    fuel on any machine, which CPU seconds never do.
//    mem MiB      -> the most the program's linear memory may grow to.
//
// The program gets the request's stdin and stdout, `--hyper <json>` in
// its argv, every HYPERVM_* variable in its environment, and the store
// at /names, so it can receive on names it holds.  It cannot reach the
// node's socket: WASI has no Unix sockets, so a wasm program is a leaf
// of the tree until this VM offers send and run as host functions.
//
// Fuel running out is a trap: wasmtime exits 134 and says so on
// stderr.  The Result shows that as the exit code, not as cpu_limit.
// The C API would let this VM read the fuel used and report it; the
// command line does not, so this version does not.
//
#include "vmutils.h"

#define FUEL_PER_SECOND 1000000000ULL    // a convention; see README "VMs"

int main(int argc, char** argv)
{
   if (argc < 2)
      ERR("usage: hyper-wasm <code-file> [args...]");
   // the budget, as vmexec gave it: wall=<s> cpu=<s> mem=<MiB> procs=<n>
   long cpu = -1, mem = -1;
   const char* budget = getenv("HYPERVM_BUDGET");
   if (budget) {
      const char* p;
      if ((p = strstr(budget, "cpu="))) cpu = atol(p + 4);
      if ((p = strstr(budget, "mem="))) mem = atol(p + 4);
   }
   static char fuel[48], memsize[48], names[PATH_MAX + 16];
   static char* args[64];
   int n = 0;
   args[n++] = "wasmtime";
   args[n++] = "run";
   // compiled modules are cached in the VMs' cache when there is one, so
   // a module that arrives often (an interpreter, say) compiles once;
   // without it nothing is written anywhere
   static char xdg[PATH_MAX + 32];
   const char* cache = getenv("HYPERVM_CACHE");
   if (cache && *cache) {
      snprintf(xdg, sizeof xdg, "XDG_CACHE_HOME=%s", cache);
      putenv(xdg);
   } else {
      args[n++] = "-C"; args[n++] = "cache=n";
   }
   // wasmtime reserves gigabytes of address space per linear memory for
   // guard pages; under RLIMIT_AS that fails, so memories are dynamic and
   // bounds-checked instead, and growing past the budget traps
   args[n++] = "-O"; args[n++] = "static-memory-maximum-size=0";
   args[n++] = "-O"; args[n++] = "memory-guard-size=0";
   args[n++] = "-O"; args[n++] = "dynamic-memory-reserved-for-growth=0";
   args[n++] = "-O"; args[n++] = "guard-before-linear-memory=n";
   args[n++] = "-W"; args[n++] = "trap-on-grow-failure=y";
   if (cpu >= 0) {
      snprintf(fuel, sizeof fuel, "fuel=%llu", (unsigned long long)cpu * FUEL_PER_SECOND);
      args[n++] = "-W"; args[n++] = fuel;
   }
   if (mem >= 0) {
      snprintf(memsize, sizeof memsize, "max-memory-size=%llu", (unsigned long long)mem << 20);
      args[n++] = "-W"; args[n++] = memsize;
   }
   // what the program holds, by name
   static const char* vars[] = { "HYPERVM_SELF", "HYPERVM_NODE", "HYPERVM_NAMES",
                                 "HYPERVM_PARENT", "HYPERVM_BUDGET", NULL };
   for (int i = 0; vars[i] && n < 40; ++i)
      if (getenv(vars[i])) { args[n++] = "--env"; args[n++] = (char*)vars[i]; }   // --env NAME inherits it
   const char* store = getenv("HYPERVM_NAMES");
   if (store) {
      snprintf(names, sizeof names, "%s::/names", store);
      args[n++] = "--dir"; args[n++] = names;
   }
   args[n++] = "--";
   for (int i = 1; i < argc && n < 62; ++i)
      args[n++] = argv[i];
   args[n] = NULL;
   // no tracing here: in JSON mode stderr belongs to the client
   execvp("wasmtime", args);
   ERR("wasmtime");      // exec does not return on success
}
