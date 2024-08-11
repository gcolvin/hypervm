#include "vmutils.h"
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>

extern char **environ;

int run_rust(const char* rust_file) {

   // open the input file and unlink so it will be gone when the process is
   int in_fd = open(rust_file, O_RDONLY);
   unlink(rust_file);

   // create the compiler output file and unlink so it will be gone when process is
   char rustc_out[] = { "/tmp/hypc-rust-XXXXXX" };
   int out_fd = mkstemp(rustc_out);
   if (out_fd < 0) {
      ERR("mkstemp");
   }
   unlink(rustc_out);

   // spawn child to compile input rust file to executable binary output
   char *argv_rustc[] = {"rustc", rust_file, "-o", rustc_out, NULL};
   pid_t pid;
   int err, status;
   err = posix_spawn(&pid, "rustc", NULL, NULL, argv_rustc, environ);

   // wait on child, if any, then close input file
   if (err == 0)
      err = waitpid(pid, &status, 0);
   close(in_fd);

   // error creating child, or child didn't exit(), or exited with failure status
   if (err == -1 || !WIFEXITED(wstatus) || WEXITSTATUS(status) != 0) {
      close(out_fd);
      ERR(rustc_out);
   }

   // spawn child to run compiled program
   char *argv_rustc_out[] = {rustc_out, NULL};
   err = posix_spawn(&pid, rustc_out, NULL, NULL, argv_rustc_out, environ);

   // wait on child, if any, and close temp output file
   if (err == 0) {
      err = waitpid(pid, &status, 0);
   close(out_fd);

   // error creating child, or child didn't exit(), or exited with failure status
   if (err == -1 || !WIFEXITED(wstatus) || WEXITSTATUS(status) != 0)
      ERR(rustc_out);

   return EXIT_SUCCESS;
}

int main(int argc, char **argv) {
   return run_rust(argv[1]);
}
/*
Confession.  Copilot ported most of this from hypc_python to start with.

Then I changed up the naming and error handling conventions. Then I had to
deal with overlooked error conditions and leaked resources.  It was especially
clueless about temporary files.  TODO: Copilot defaulted the file descriptors
for children. This is correct for calls to the compiler output, but not for the
compiler itsef, which shouldn't use stdio.
*/
