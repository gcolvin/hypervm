// hyper-rust: the native Rust VM.  Compiles a source file with rustc,
// once per source, and runs the result at full speed, inside a wall the
// type checker holds.
//
//    hyper-rust <code-file> [args...]
//
// A program is compiled with no `std`, no `unsafe`, and one library
// beyond `core` and `alloc`: the runtime in lib/rust/hypervm.rs, which
// is the only door out of the program (stdin, stdout, stderr, args,
// env, exit).  `-F unsafe_code` forbids unsafe blocks and functions,
// calls into `extern` blocks, inline and global assembly, `#[no_mangle]`
// and its relatives, and cannot be allowed back from inside the source.
// A stripped sysroot holds nothing but core, alloc, compiler_builtins
// (and rustc_std_workspace_core, the alias of core that older toolchains'
// compiler_builtins is built against) and the runtime, so there is no
// `std::net` to call and no crate to pull one in.  So a program can compute and allocate, and can touch the
// world only through what hypervm.rs exports.  The kernel's sandbox
// around the process, vmexec's and the jail's, is the backstop for the
// compiler's own bugs, since rustc is itself running on the stranger's
// source.
//
// The source is compiled as a library crate (with `#![no_std]` put in
// front of its first line, so error lines stay right, and a one-line
// shim after it that calls its `fn main`), and linked by lib/rust/
// driver.rs, the trusted few lines that hold C's `main`.  Three rustc
// runs, inside the request's budget like everything else the program
// does, so a node that compiles Rust needs limits that let rustc run
// (README "VMs").
//
// The binary is cached under HYPERVM_CACHE/rust/<sha256 of the source>,
// so the second run of a program does not compile.  The stripped sysroot
// is built once into the cache too, keyed by the toolchain and the
// runtime's source, so a new rustc or a new hypervm.rs rebuilds it.
// Without HYPERVM_CACHE everything is built in a temporary directory and
// removed afterwards.
//
// rustc's diagnostics go to stderr, which in JSON mode is captured for
// the client: a program that does not compile answers with exit 1 and
// the errors.  Single files; no crates.

#include "vmutils.h"
#include <sys/file.h>
#include <dirent.h>
#include <stdarg.h>

#define EDITION "2021"
#define PATH_BUF (PATH_MAX + 512)   // a path plus what this file appends to it

// snprintf for paths: too long is an error, not a truncation
static void pathf(char* out, size_t cap, const char* fmt, ...)
{
   va_list ap;
   va_start(ap, fmt);
   int n = vsnprintf(out, cap, fmt, ap);
   va_end(ap);
   if (n < 0 || (size_t)n >= cap) ERR("path too long");
}

// ---- helpers ------------------------------------------------------------------

// run a child to completion and return its exit status, or -1
static int run(char* const argv[])
{
   pid_t pid = fork();
   if (pid < 0)
      ERR("fork");
   if (pid == 0) {
      execvp(argv[0], argv);
      ERR(argv[0]);
   }
   int status = 0;
   while (waitpid(pid, &status, 0) == -1)
      if (errno != EINTR)
         ERR("waitpid");
   return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

// the first line of a command's output, without its newline
static int capture(const char* cmd, char* out, size_t cap)
{
   FILE* f = popen(cmd, "r");
   if (!f) return -1;
   out[0] = 0;
   if (!fgets(out, (int)cap, f)) { pclose(f); return -1; }
   pclose(f);
   out[strcspn(out, "\r\n")] = 0;
   return 0;
}

static void sha256_update_file(sha256_t* h, const char* path)
{
   int fd = open(path, O_RDONLY);
   if (fd == -1) ERR(path);
   unsigned char buf[BUF_SIZ];
   for (;;) {
      ssize_t n = read(fd, buf, sizeof buf);
      if (n < 0) { if (errno == EINTR) continue; ERR(path); }
      if (n == 0) break;
      sha256_update(h, buf, (size_t)n);
   }
   close(fd);
}

// link dir/<prefix>*.rlib and .rmeta into to_dir: links, not copies, since
// the toolchain's crates are tens of MB and the budget's file-size limit
// is for the program, not for this
static void link_crates(const char* dir, const char* prefix, const char* to_dir)
{
   DIR* d = opendir(dir);
   if (!d) ERR(dir);
   struct dirent* e;
   while ((e = readdir(d))) {
      const char* n = e->d_name;
      size_t len = strlen(n);
      if (strncmp(n, prefix, strlen(prefix)) != 0) continue;
      if (!(len > 5 && (strcmp(n + len - 5, ".rlib") == 0 || strcmp(n + len - 6, ".rmeta") == 0))) continue;
      char from[PATH_MAX + 300], to[PATH_MAX + 300];
      pathf(from, sizeof from, "%s/%s", dir, n);
      pathf(to, sizeof to, "%s/%s", to_dir, n);
      unlink(to);
      if (symlink(from, to) == -1) ERR(to);
   }
   closedir(d);
}

static void mkdir_p(const char* path)
{
   char p[PATH_BUF];
   pathf(p, sizeof p, "%s", path);
   for (char* s = p + 1; *s; ++s)
      if (*s == '/') { *s = 0; mkdir(p, 0755); *s = '/'; }
   mkdir(p, 0755);
}

static void remove_tree(const char* path)
{
   DIR* d = opendir(path);
   if (d) {
      struct dirent* e;
      while ((e = readdir(d))) {
         if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0) continue;
         char p[PATH_BUF];
         pathf(p, sizeof p, "%s/%s", path, e->d_name);
         struct stat st;
         if (lstat(p, &st) == 0 && S_ISDIR(st.st_mode)) remove_tree(p); else unlink(p);
      }
      closedir(d);
   }
   rmdir(path);
}

// ---- the sysroot ------------------------------------------------------------

static char Sysroot[PATH_BUF];       // the stripped sysroot
static char CrateDir[PATH_BUF];      // its lib/rustlib/<target>/lib
static char Runtime[PATH_BUF];       // .../libhypervm.rlib

// Build the stripped sysroot in cache if it is not there: the toolchain's
// core, alloc and compiler_builtins, and the runtime compiled against them.
// Keyed by the toolchain and the runtime's source; built under a lock, so
// two first runs do not race.
static void ensure_sysroot(const char* cache, const char* libdir)
{
   char version[256], real[PATH_MAX], host[128];
   if (capture("rustc -vV", version, sizeof version) < 0 ||
       capture("rustc --print sysroot", real, sizeof real) < 0 ||
       capture("rustc -vV | sed -n 's/^host: //p'", host, sizeof host) < 0 || !host[0])
      ERR("rustc");
   static char runtime_src[PATH_BUF];
   pathf(runtime_src, sizeof runtime_src, "%s/hypervm.rs", libdir);
   sha256_t h; sha256_init(&h);
   sha256_update(&h, version, strlen(version));
   sha256_update_file(&h, runtime_src);
   unsigned char d[32]; char hex[65]; sha256_final(&h, d); sha256_hex(d, hex);
   hex[16] = 0;
   pathf(Sysroot, sizeof Sysroot, "%s/rust-sysroot-%s", cache, hex);
   pathf(CrateDir, sizeof CrateDir, "%s/lib/rustlib/%s/lib", Sysroot, host);
   pathf(Runtime, sizeof Runtime, "%s/libhypervm.rlib", CrateDir);

   char lock[PATH_BUF], ready[PATH_BUF];
   pathf(lock, sizeof lock, "%s/rust-sysroot.lock", cache);
   pathf(ready, sizeof ready, "%s/.ready", Sysroot);
   int lfd = open(lock, O_RDWR|O_CREAT, 0600);
   if (lfd == -1 || flock(lfd, LOCK_EX) == -1) ERR(lock);
   if (access(ready, F_OK) != 0) {
      remove_tree(Sysroot);
      mkdir_p(CrateDir);
      char from[PATH_BUF];
      pathf(from, sizeof from, "%s/lib/rustlib/%s/lib", real, host);
      link_crates(from, "libcore-", CrateDir);
      link_crates(from, "liballoc-", CrateDir);
      link_crates(from, "libcompiler_builtins-", CrateDir);
      link_crates(from, "librustc_std_workspace_core-", CrateDir);   // absent on newer toolchains
      char* argv[] = { "rustc", "--edition", EDITION, "--crate-type", "rlib", "--crate-name", "hypervm",
                       "-C", "panic=abort", "-O", "--sysroot", Sysroot, "-o", Runtime, runtime_src, NULL };
      if (run(argv) != 0) ERR("the runtime does not compile");
      int fd = open(ready, O_WRONLY|O_CREAT, 0644);
      if (fd != -1) close(fd);
   }
   close(lfd);
}

// ---- main ---------------------------------------------------------------------

int main(int argc, char** argv)
{
   if (argc < 2)
      ERR("usage: hyper-rust <code-file> [args...]");
   const char* src = argv[1];

   // the runtime's sources live in lib/rust beside this VM
   static char libdir[PATH_BUF];
   {
      char self[PATH_MAX];
      if (!realpath(argv[0], self)) ERR(argv[0]);
      char* slash = strrchr(self, '/');
      if (slash) *slash = 0;
      pathf(libdir, sizeof libdir, "%s/lib/rust", self);
   }

   // where things go: the cache, or a temporary directory
   static char cache[PATH_MAX], bin[PATH_BUF];
   bool keep = false;
   const char* c = getenv("HYPERVM_CACHE");
   if (c && *c) {
      pathf(cache, sizeof cache, "%s", c);
      keep = true;
   } else {
      pathf(cache, sizeof cache, "/tmp/hyper-rust-XXXXXX");
      if (!mkdtemp(cache)) ERR("mkdtemp");
   }
   char rustdir[PATH_BUF];
   pathf(rustdir, sizeof rustdir, "%s/rust", cache);
   mkdir(rustdir, 0700);

   // the program, by the hash of its source
   sha256_t h; sha256_init(&h); sha256_update_file(&h, src);
   unsigned char d[32]; char hex[65]; sha256_final(&h, d); sha256_hex(d, hex);
   pathf(bin, sizeof bin, "%s/%s", rustdir, hex);

   if (access(bin, X_OK) != 0) {
      ensure_sysroot(cache, libdir);

      // the source as a library crate: #![no_std] on its first line, and
      // a shim after its last that calls its main
      static char tmpdir[PATH_BUF], program[PATH_BUF], rlib[PATH_BUF], driver[PATH_BUF], out[PATH_BUF];
      pathf(tmpdir, sizeof tmpdir, "%s/.%d", rustdir, (int)getpid());
      mkdir(tmpdir, 0700);
      pathf(program, sizeof program, "%s/program.rs", tmpdir);
      pathf(rlib, sizeof rlib, "%s/libprogram.rlib", tmpdir);
      pathf(driver, sizeof driver, "%s/driver.rs", libdir);
      pathf(out, sizeof out, "%s.%d", bin, (int)getpid());
      {
         int in = open(src, O_RDONLY);
         int fd = open(program, O_WRONLY|O_CREAT|O_TRUNC, 0644);
         if (in == -1 || fd == -1) ERR(program);
         const char* head = "#![no_std] ";
         const char* tail = "\npub fn __hypervm_main() { main() }\n";
         if (write_all(fd, head, strlen(head)) == -1 || append_file(in, fd, -1) < 0 ||
             write_all(fd, tail, strlen(tail)) == -1)
            ERR(program);
         close(in); close(fd);
      }
      static char ext_runtime[PATH_BUF], ext_program[PATH_BUF], remap[PATH_BUF];
      pathf(ext_runtime, sizeof ext_runtime, "hypervm=%s", Runtime);
      pathf(ext_program, sizeof ext_program, "program=%s", rlib);
      pathf(remap, sizeof remap, "%s=.", tmpdir);        // diagnostics say ./program.rs, not where the cache is
      char* compile[] = { "rustc", "--edition", EDITION, "--crate-type", "rlib", "--crate-name", "program",
                          "-F", "unsafe_code", "-C", "panic=abort", "-O", "--sysroot", Sysroot,
                          "--remap-path-prefix", remap, "--extern", ext_runtime, "-o", rlib, program, NULL };
      int status = run(compile);
      if (status != 0) {
         remove_tree(tmpdir);
         if (!keep) remove_tree(cache);
         return status < 0 ? EXIT_FAILURE : status;     // the errors are on stderr
      }
      char* link[] = { "rustc", "--edition", EDITION, "--crate-type", "bin", "--crate-name", "hypercode",
                       "-C", "panic=abort", "-O", "-C", "strip=symbols", "-C", "link-arg=-lc",
                       "--sysroot", Sysroot, "--extern", ext_program, "--extern", ext_runtime,
                       "-o", out, driver, NULL };
      status = run(link);
      remove_tree(tmpdir);
      if (status != 0 || rename(out, bin) == -1) {
         unlink(out);
         if (!keep) remove_tree(cache);
         return status ? (status < 0 ? EXIT_FAILURE : status) : EXIT_FAILURE;
      }
   }

   // run, passing through any extra arguments
   argv[1] = bin;
   int status = run(argv + 1);
   if (!keep)
      remove_tree(cache);
   return status < 0 ? EXIT_FAILURE : status;
}
