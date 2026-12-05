// hyper-rust: a VM that compiles a Rust source file with rustc and runs it.
//
//    hyper-rust <code-file> [args...]
//
// The compiled binary is written to a temporary file that is removed when
// hyper-rust exits.  rustc's diagnostics go to stderr (the server log), not
// to the client.  Extra arguments are passed to the compiled program.
//
// PROOF OF CONCEPT, DRAFT ONLY.  The only exercise it has had is the one
// hello-world case in test/smoke.sh.  Nothing limits what the compiled
// program can do, rustc itself runs unsandboxed on client-supplied source
// (build scripts, proc macros), compile errors give the client no feedback,
// and there is no timeout.  Treat it as a sketch of how a compile-then-run
// VM fits the hyper-<vm> contract, not as something to deploy.

#include "vmutils.h"

// run a child to completion and return its exit status, or -1
static int run(const char* exe, char* const argv[])
{
   pid_t pid = fork();
   if (pid < 0)
      ERR("fork");
   if (pid == 0) {
      execvp(exe, argv);
      ERR(exe);
   }
   int status = 0;
   while (waitpid(pid, &status, 0) == -1)
      if (errno != EINTR)
         ERR("waitpid");
   return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

int main(int argc, char** argv)
{
   if (argc < 2)
      ERR("usage: hyper-rust <code-file> [args...]");
   const char* src = argv[1];
   OK(src);

   // temporary path for the compiled program
   char bin[] = "/tmp/hyper-rust-XXXXXX";
   int fd = mkstemp(bin);
   if (fd == -1)
      ERR("mkstemp");
   close(fd);

   // compile; the crate name is fixed because file names like "a-b.rs"
   // are not valid crate names
   char* rustc_argv[] = { "rustc", "--crate-name", "hypercode", "-o", bin, (char*)src, NULL };
   int status = run("rustc", rustc_argv);
   if (status != 0) {
      unlink(bin);
      ERR("rustc");
   }

   // run, passing through any extra arguments
   argv[1] = bin;
   status = run(bin, argv + 1);
   unlink(bin);
   return status < 0 ? EXIT_FAILURE : status;
}
