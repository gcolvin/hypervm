// hyper-rust: the native Rust VM.  Compiles a source file with rustc,
// once per source, and runs the result at full speed.
//
//    hyper-rust <code-file> [args...]
//
// The binary is cached under HYPERVM_CACHE/rust/<sha256 of the source>,
// so the second run of a program does not compile it again, on this
// node or on any other run of this node.  Without HYPERVM_CACHE the
// binary goes to a temporary file and is removed afterwards.
//
// The compile happens inside the request's budget, like everything
// else the program does, so a node that compiles Rust needs limits
// that let rustc run (README "VMs").  rustc's diagnostics go to stderr,
// which in JSON mode is captured for the client: a program that does
// not compile answers with exit 1 and the errors.  Single files and
// std only: no crates, no build scripts, no proc macros.  For code
// that travels, compile to wasm32-wasi where you trust the compiler
// and send the module to hyper-wasm; this VM is for performance where
// it matters, on a node that trusts what it compiles.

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

// the SHA-256 of a file, as hex
static int hash_file(const char* path, char hex[65])
{
   int fd = open(path, O_RDONLY);
   if (fd == -1) return -1;
   sha256_t h; sha256_init(&h);
   unsigned char buf[BUF_SIZ];
   for (;;) {
      ssize_t n = read(fd, buf, sizeof buf);
      if (n < 0) { if (errno == EINTR) continue; close(fd); return -1; }
      if (n == 0) break;
      sha256_update(&h, buf, (size_t)n);
   }
   close(fd);
   unsigned char d[32]; sha256_final(&h, d); sha256_hex(d, hex);
   return 0;
}

int main(int argc, char** argv)
{
   if (argc < 2)
      ERR("usage: hyper-rust <code-file> [args...]");
   const char* src = argv[1];

   // where the binary lives: the cache, by the source's hash, or a temp file
   static char bin[PATH_MAX], tmp[PATH_MAX + 16];
   bool cached = false;
   const char* cache = getenv("HYPERVM_CACHE");
   char hex[65];
   if (cache && *cache && hash_file(src, hex) == 0) {
      snprintf(bin, sizeof bin, "%s/rust", cache);
      mkdir(bin, 0700);                         // ours; may exist
      snprintf(bin, sizeof bin, "%s/rust/%s", cache, hex);
      cached = access(bin, X_OK) == 0;
      snprintf(tmp, sizeof tmp, "%s.%d", bin, (int)getpid());
   } else {
      snprintf(tmp, sizeof tmp, "/tmp/hyper-rust-XXXXXX");
      int fd = mkstemp(tmp);
      if (fd == -1)
         ERR("mkstemp");
      close(fd);
      strcpy(bin, tmp);
      cache = NULL;
   }

   if (!cached) {
      // compile to a temporary name and rename it into place, so a run
      // never executes half a binary.  The crate name is fixed because
      // file names like "a-b.rs" are not valid crate names.
      char* rustc_argv[] = { "rustc", "-O", "-C", "strip=symbols", "--edition", "2021",
                             "--crate-name", "hypercode", "-o", tmp, (char*)src, NULL };
      int status = run("rustc", rustc_argv);
      if (status != 0) {
         unlink(tmp);
         return status < 0 ? EXIT_FAILURE : status;   // the errors are on stderr
      }
      if (cache && rename(tmp, bin) == -1) {
         unlink(tmp);
         ERR("cache");
      }
   }

   // run, passing through any extra arguments
   argv[1] = bin;
   int status = run(bin, argv + 1);
   if (!cache)
      unlink(bin);
   return status < 0 ? EXIT_FAILURE : status;
}
