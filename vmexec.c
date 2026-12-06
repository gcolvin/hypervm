//
// vmexec: run the code carried in one HTTP-style request with the named VM.
//
// hypervm spawns one vmexec per connection with the socket as stdin/stdout.
//
//    Usage: vmexec [options] vmdir [codedir]
//
//       vmdir    directory holding VM executables named hyper-<name>
//       codedir  directory for stored and temporary code files
//                (default /tmp/hypervm-code, created if missing)
//
//    Options (defaults in parentheses):
//       -t SECONDS   wall-clock limit for the VM, then SIGKILL (30)
//       -c SECONDS   CPU-time limit, RLIMIT_CPU (10)
//       -m MBYTES    address-space limit, RLIMIT_AS (512)
//       -f MBYTES    largest file the VM may write, RLIMIT_FSIZE (16)
//       -p COUNT     processes the VM's user may have, RLIMIT_NPROC (32)
//       -o MBYTES    most stdout/stderr kept in a JSON reply (1)
//       -r SECONDS   time allowed to receive the request (10)
//       -u USER      run the VM as this user if vmexec is root (nobody)
//       -j CONFIG    run the VM inside nsjail with this config (Linux only;
//                    see jail/README.md).  Off unless given.
//       -h           this text
//
// See PROTOCOL.md for the request and reply formats.  Briefly:
//
//    <POST|PUT|GET> <code-path> HTTP/1.1
//    content-type: application/hyper-<vm>
//    content-length: <code bytes>
//    stdin-length: <stdin bytes>        (optional; follows the code)
//    accept: text/plain                 (optional; stream instead of JSON)
//    hypercycle: <json>                 (optional; passed to the VM verbatim)
//    <blank line>
//    <code><stdin>
//
// Default reply (JSON mode): the VM runs with stdout and stderr captured,
// then
//
//    HTTP/1.1 200 OK
//    content-type: application/json
//    content-length: <n>
//    <blank line>
//    {"exit": <int>, "signal": <int>, "timed_out": <bool>, "cpu_limit": <bool>,
//     "stdout": "<str>", "stderr": "<str>", "truncated": <bool>}
//
// Streaming reply (accept: text/plain): "HTTP/1.1 202 Accepted" and then
// the socket is the VM's stdin/stdout until it exits, as in the original.
//
// The VM is exec'd as:   hyper-<vm> <code-file> --hyper <json>
// under setrlimit limits, as an unprivileged user when possible, and is
// killed when the wall-clock limit passes.
//
#include "vmutils.h"
#include <poll.h>
#include <pwd.h>
#include <grp.h>
#include <sys/resource.h>

#define MAX_LINE    (64*1024)   // longest header line we accept
#define MAX_HEADERS 32

static const char DEFAULT_CODEDIR[] = "/tmp/hypervm-code";

// ---- configuration ---------------------------------------------------------

static struct {
   int   wall_seconds;
   int   cpu_seconds;
   long  mem_mbytes;
   long  file_mbytes;
   int   nproc;
   long  out_mbytes;
   int   recv_seconds;
   const char* user;
   const char* jail;         // nsjail config path, or NULL
   const char* vmdir;
   const char* codedir;
} Cfg = { 30, 10, 512, 16, 32, 1, 10, "nobody", NULL, NULL, NULL };

static const char USAGE[] =
   "usage: vmexec [-t wall] [-c cpu] [-m mem_mb] [-f file_mb] [-p nproc]\n"
   "              [-o out_mb] [-r recv] [-u user] [-j nsjail.cfg] vmdir [codedir]\n";

// ---- request ---------------------------------------------------------------

static struct {
   char method[16];
   char path[MAX_LINE];      // <code-path> as sent
   char vm[MAX_LINE];        // VM name from content-type
   char hyper[MAX_LINE];     // hypercycle header value, "{}" if absent
   long length;              // content-length, -1 if absent or "-1"
   long stdin_length;        // stdin-length, 0 if absent
   bool stream;              // accept: text/plain
} Req;

static void drain(int fd, int timeout_ms, long max_bytes);

// respond with an HTTP status line, log a reason, and exit.  Unread input
// is drained first so the kernel doesn't reset the connection and lose the
// status line (see drain).
static void fail(const char* status, const char* reason)
{
   HTTP(status);
   drain(STDIN_FILENO, 500, 1L << 20);
   ERR(reason);
}

// trim leading and trailing whitespace in place
static char* trim(char* s)
{
   while (isspace((unsigned char)*s)) ++s;
   char* e = s + strlen(s);
   while (e > s && isspace((unsigned char)e[-1])) *--e = 0;
   return s;
}

static bool valid_chars(const char* s, const char* allowed)
{
   if (!*s) return false;
   for (; *s; ++s)
      if (!strchr(allowed, *s)) return false;
   return true;
}

// a code path is relative, charset-restricted, and has no ".." component
static bool valid_code_path(const char* p)
{
   if (!valid_chars(p, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_./-"))
      return false;
   if (p[0] == '/') return false;
   const char* s = p;
   while (s) {
      if (s[0] == '.' && s[1] == '.' && (s[2] == '/' || s[2] == 0))
         return false;
      s = strchr(s, '/');
      if (s) ++s;
   }
   return true;
}

static void on_recv_timeout(int sig)
{
   (void)sig;
   HTTP("408 Request Timeout");
   _exit(EXIT_FAILURE);
}

// read request line and headers from stdin; the body is left unread
static void parse_request(void)
{
   char line[MAX_LINE];

   // request line
   if (read_line(STDIN_FILENO, MAX_LINE, line) < 0)
      fail("400 Bad Request", "no request line");
   if (sscanf(line, "%15s %65535s HTTP/1.1", Req.method, Req.path) != 2)
      fail("400 Bad Request", line);
   if (strcmp(Req.method, "POST") && strcmp(Req.method, "PUT") && strcmp(Req.method, "GET"))
      fail("400 Bad Request", Req.method);
   if (!valid_code_path(Req.path))
      fail("400 Bad Request", Req.path);

   // headers, until a blank line; later duplicates win
   strcpy(Req.hyper, "{}");
   Req.length = -1;
   Req.stdin_length = 0;
   Req.stream = false;
   for (int i = 0; i < MAX_HEADERS; ++i) {
      int n = read_line(STDIN_FILENO, MAX_LINE, line);
      if (n < 0)
         fail("400 Bad Request", "EOF in headers");
      if (n == 0)
         break;
      char* colon = strchr(line, ':');
      if (!colon)
         fail("400 Bad Request", line);
      *colon = 0;
      char* key = trim(line);
      char* val = trim(colon + 1);
      if (strcasecmp(key, "content-type") == 0) {
         if (sscanf(val, "application/hyper-%65535s", Req.vm) != 1 ||
             !valid_chars(Req.vm, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-"))
            fail("415 Unsupported Media Type", val);
      } else if (strcasecmp(key, "content-length") == 0) {
         Req.length = atol(val);
      } else if (strcasecmp(key, "stdin-length") == 0) {
         Req.stdin_length = atol(val);
         if (Req.stdin_length < 0)
            fail("400 Bad Request", "stdin-length");
      } else if (strcasecmp(key, "accept") == 0) {
         Req.stream = strncasecmp(val, "text/plain", 10) == 0;
      } else if (strcasecmp(key, "hypercycle") == 0) {
         // Passed to the VM verbatim, deliberately unvalidated.  It is the
         // envelope for the surrounding network (sender, destination,
         // payment, provenance), whose format belongs to whatever owns
         // authentication -- the node manager, in the original design --
         // not to this program.  A VM that cares can parse it; see
         // test/smoke.sh.  Requiring well-formed JSON here would be easy
         // but would bind vmexec to a format that isn't settled.
         strcpy(Req.hyper, val);
      }
      // other headers are ignored
   }
   if (!Req.vm[0])
      fail("400 Bad Request", "no content-type");
   if (Req.stream && Req.stdin_length > 0)
      fail("400 Bad Request", "stdin-length with streaming");
}

// snprintf that fails the request instead of truncating
static void path_join(char* out, size_t siz, const char* fmt, const char* a, const char* b)
{
   if ((size_t)snprintf(out, siz, fmt, a, b) >= siz)
      fail("414 URI Too Long", a);
}

// ---- running the VM --------------------------------------------------------

static void set_limit(int resource, rlim_t value)
{
   struct rlimit rl = { value, value };
   if (setrlimit(resource, &rl) == -1)
      WARN("setrlimit");
}

// in the child, just before exec
static void confine(void)
{
   set_limit(RLIMIT_CPU,   (rlim_t)Cfg.cpu_seconds);
   set_limit(RLIMIT_FSIZE, (rlim_t)Cfg.file_mbytes << 20);
   set_limit(RLIMIT_NOFILE, 64);
   set_limit(RLIMIT_CORE,  0);
#ifdef RLIMIT_NPROC
   set_limit(RLIMIT_NPROC, (rlim_t)Cfg.nproc);
#endif
#ifndef __APPLE__   // RLIMIT_AS on macOS breaks dyld; rely on CPU/wall there
   set_limit(RLIMIT_AS,    (rlim_t)Cfg.mem_mbytes << 20);
#endif
   if (Cfg.jail)
      return;              // nsjail does the uid, namespaces and session itself
   if (geteuid() == 0) {
      struct passwd* pw = getpwnam(Cfg.user);
      if (!pw) ERR(Cfg.user);
      if (setgroups(0, NULL) == -1 || setgid(pw->pw_gid) == -1 || setuid(pw->pw_uid) == -1)
         ERR("drop privileges");
   }
   // a fresh session so the whole VM process tree can be killed at once
   setsid();
}

struct result { int exit; int signal; bool timed_out; bool cpu_limit; };

// fork, confine, exec; wait with a wall-clock limit
static struct result run_vm(const char* exe, char* const argv[], int in_fd, int out_fd, int err_fd)
{
   struct result r = { -1, 0, false, false };
   pid_t pid = fork();
   if (pid < 0)
      fail("500 Internal Server Error", "fork");
   if (pid == 0) {
      // keep the server log for our own messages; the VM gets err_fd
      int log_fd = dup(STDERR_FILENO);
      if (dup2(in_fd,  STDIN_FILENO)  == -1) ERR("dup2");
      if (dup2(out_fd, STDOUT_FILENO) == -1) ERR("dup2");
      if (dup2(err_fd, STDERR_FILENO) == -1) ERR("dup2");
      if (log_fd != -1) fcntl(log_fd, F_SETFD, FD_CLOEXEC);
      if (log_fd != -1) dup2(log_fd, STDERR_FILENO);   // confine() may log
      confine();
      if (dup2(err_fd, STDERR_FILENO) == -1) _exit(EXIT_FAILURE);
      execvp(exe, argv);
      if (log_fd != -1) dup2(log_fd, STDERR_FILENO);
      ERR(exe);
   }
   int status = 0;
   time_t deadline = time(NULL) + Cfg.wall_seconds;
   for (;;) {
      pid_t w = waitpid(pid, &status, WNOHANG);
      if (w == pid) break;
      if (w == -1 && errno != EINTR)
         fail("500 Internal Server Error", "waitpid");
      if (time(NULL) >= deadline) {
         r.timed_out = true;
         kill(-pid, SIGKILL);       // the session we created in confine()
         kill(pid, SIGKILL);
         while (waitpid(pid, &status, 0) == -1 && errno == EINTR) {}
         break;
      }
      struct timespec ts = { 0, 20 * 1000 * 1000 };
      nanosleep(&ts, NULL);
   }
   if (WIFEXITED(status))   r.exit = WEXITSTATUS(status);
   if (WIFSIGNALED(status)) r.signal = WTERMSIG(status);
   // RLIMIT_CPU delivers SIGXCPU; report it by name so clients needn't know
   // signal numbers.  (A program may catch SIGXCPU; then it gets a hard
   // SIGKILL a second later, which also shows up here as cpu_limit.)
   if (r.signal == SIGXCPU || (r.signal == SIGKILL && !r.timed_out))
      r.cpu_limit = true;
   return r;
}

// ---- JSON reply ------------------------------------------------------------

// append s to buf as a JSON string literal, escaping as needed; returns new length
static size_t json_string(char* buf, size_t cap, size_t len, const char* s, size_t n)
{
   static const char hex[] = "0123456789abcdef";
   if (len < cap) buf[len++] = '"';
   for (size_t i = 0; i < n && len + 6 < cap; ++i) {
      unsigned char c = s[i];
      switch (c) {
         case '"':  buf[len++] = '\\'; buf[len++] = '"';  break;
         case '\\': buf[len++] = '\\'; buf[len++] = '\\'; break;
         case '\n': buf[len++] = '\\'; buf[len++] = 'n';  break;
         case '\r': buf[len++] = '\\'; buf[len++] = 'r';  break;
         case '\t': buf[len++] = '\\'; buf[len++] = 't';  break;
         default:
            if (c < 0x20) {
               buf[len++] = '\\'; buf[len++] = 'u'; buf[len++] = '0'; buf[len++] = '0';
               buf[len++] = hex[c >> 4]; buf[len++] = hex[c & 15];
            } else {
               buf[len++] = c;    // UTF-8 passes through
            }
      }
   }
   if (len < cap) buf[len++] = '"';
   return len;
}

// read up to max bytes of a temp file into a malloc'd buffer
static char* slurp(int fd, long max, size_t* n, bool* truncated)
{
   struct stat st;
   if (fstat(fd, &st) == -1) ERR("fstat");
   *truncated = st.st_size > max;
   *n = (size_t)(*truncated ? max : st.st_size);
   char* buf = malloc(*n + 1);
   if (!buf) ERR("malloc");
   if (lseek(fd, 0, SEEK_SET) == -1) ERR("lseek");
   size_t got = 0;
   while (got < *n) {
      ssize_t k = read(fd, buf + got, *n - got);
      if (k < 0) { if (errno == EINTR) continue; ERR("read"); }
      if (k == 0) break;
      got += (size_t)k;
   }
   *n = got;
   return buf;
}

static void reply_json(struct result r, int out_fd, int err_fd)
{
   long max = Cfg.out_mbytes << 20;
   size_t nout, nerr; bool tout, terr;
   char* out = slurp(out_fd, max, &nout, &tout);
   char* err = slurp(err_fd, max, &nerr, &terr);

   size_t cap = nout * 6 + nerr * 6 + 256;
   char* body = malloc(cap);
   if (!body) ERR("malloc");
   size_t len = (size_t)snprintf(body, cap, "{\"exit\": %d, \"signal\": %d, \"timed_out\": %s, \"cpu_limit\": %s, \"stdout\": ",
                                 r.exit, r.signal, r.timed_out ? "true" : "false", r.cpu_limit ? "true" : "false");
   len = json_string(body, cap, len, out, nout);
   len += (size_t)snprintf(body + len, cap - len, ", \"stderr\": ");
   len = json_string(body, cap, len, err, nerr);
   len += (size_t)snprintf(body + len, cap - len, ", \"truncated\": %s}\n", (tout || terr) ? "true" : "false");

   char head[128];
   int hl = snprintf(head, sizeof head,
                     "HTTP/1.1 200 OK\r\ncontent-type: application/json\r\ncontent-length: %zu\r\nconnection: close\r\n\r\n", len);
   write_all(STDOUT_FILENO, head, (size_t)hl);
   write_all(STDOUT_FILENO, body, len);
   free(out); free(err); free(body);
}

// open an unlinked temp file in codedir
static int tmpfd(const char* tag)
{
   char path[PATH_MAX];
   if ((size_t)snprintf(path, sizeof path, "%s/%d-%s-XXXXXX", Cfg.codedir, (int)getpid(), tag) >= sizeof path)
      ERR("tmp path");
   int fd = mkstemp(path);
   if (fd == -1) ERR(path);
   unlink(path);
   return fd;
}

// Discard any input the client sent beyond what was consumed.  Closing a
// socket with unread data makes the kernel reset the connection, which can
// drop output the client has not yet read.  Bounded so a client that never
// closes cannot pin this process.
static void drain(int fd, int timeout_ms, long max_bytes)
{
   char buf[BUF_SIZ];
   long total = 0;
   struct pollfd p = { fd, POLLIN, 0 };
   while (total < max_bytes && poll(&p, 1, timeout_ms) > 0) {
      int n = read(fd, buf, sizeof buf);
      if (n <= 0) break;
      total += n;
   }
}

// ---- main ------------------------------------------------------------------

static long num_arg(const char* s, const char* what)
{
   char* end;
   long v = strtol(s, &end, 10);
   if (*end || v < 0) { fprintf(stderr, "vmexec: bad %s: %s\n", what, s); exit(EXIT_FAILURE); }
   return v;
}

int main(int argc, char** argv)
{
   int opt;
   while ((opt = getopt(argc, argv, "t:c:m:f:p:o:r:u:j:h")) != -1) {
      switch (opt) {
         case 't': Cfg.wall_seconds = (int)num_arg(optarg, "-t"); break;
         case 'c': Cfg.cpu_seconds  = (int)num_arg(optarg, "-c"); break;
         case 'm': Cfg.mem_mbytes   = num_arg(optarg, "-m"); break;
         case 'f': Cfg.file_mbytes  = num_arg(optarg, "-f"); break;
         case 'p': Cfg.nproc        = (int)num_arg(optarg, "-p"); break;
         case 'o': Cfg.out_mbytes   = num_arg(optarg, "-o"); break;
         case 'r': Cfg.recv_seconds = (int)num_arg(optarg, "-r"); break;
         case 'u': Cfg.user = optarg; break;
         case 'j': Cfg.jail = optarg; break;
         default:  fputs(USAGE, stderr); exit(opt == 'h' ? EXIT_SUCCESS : EXIT_FAILURE);
      }
   }
   if (argc - optind < 1 || argc - optind > 2) {
      HTTP("500 Internal Server Error");
      fputs(USAGE, stderr);
      exit(EXIT_FAILURE);
   }
   Cfg.vmdir   = argv[optind];
   Cfg.codedir = argc - optind > 1 ? argv[optind + 1] : DEFAULT_CODEDIR;

   // hypervm ignores SIGCHLD so it needn't reap; we do want to wait
   signal(SIGCHLD, SIG_DFL);
   signal(SIGPIPE, SIG_IGN);
   // 022, not 077: the code file and its directory must be readable by the
   // VM user when the node runs as root (the container case)
   umask(022);

   if (mkdir(Cfg.codedir, 0755) == -1 && errno != EEXIST)
      fail("500 Internal Server Error", Cfg.codedir);

   // a client that connects and dawdles doesn't get to hold a slot
   signal(SIGALRM, on_recv_timeout);
   alarm((unsigned)Cfg.recv_seconds);
   parse_request();
   OK(Req.method); OK(Req.path); OK(Req.vm); OK(Req.hyper);

   // resolve the VM
   char vm[PATH_MAX];
   path_join(vm, sizeof vm, "%s/hyper-%s", Cfg.vmdir, Req.vm);
   if (access(vm, X_OK) == -1)
      fail("404 Not Found", vm);

   // resolve the code file
   char code[PATH_MAX];
   bool temporary = false;
   if (strcmp(Req.method, "POST") == 0) {
      const char* base = strrchr(Req.path, '/');
      base = base ? base + 1 : Req.path;
      char prefix[PATH_MAX];
      path_join(prefix, sizeof prefix, "%s/%s", Cfg.codedir, "");
      snprintf(prefix + strlen(prefix), sizeof prefix - strlen(prefix), "%d-", (int)getpid());
      path_join(code, sizeof code, "%s%s", prefix, base);
      temporary = true;
   } else {
      path_join(code, sizeof code, "%s/%s", Cfg.codedir, Req.path);
   }

   // POST and PUT: copy the body into the code file
   if (strcmp(Req.method, "GET") != 0) {
      int fd = open(code, O_WRONLY|O_CREAT|O_TRUNC, 0644);   // VM user must read it
      if (fd == -1)
         fail("400 Bad Request", code);
      if (append_file(STDIN_FILENO, fd, Req.length) < 0) {
         close(fd);
         unlink(code);
         fail("400 Bad Request", "reading body");
      }
      close(fd);
      if (strcmp(Req.method, "PUT") == 0) {
         HTTP("202 Accepted");
         return EXIT_SUCCESS;
      }
   } else if (access(code, R_OK) == -1) {
      fail("404 Not Found", code);
   }

   // The VM's argv, or nsjail's with the VM's appended.  Inside the jail
   // the code file is bind-mounted at a fixed path (jail/nsjail.cfg maps
   // CODE to it), so the VM sees /code/<basename>; the config gets the
   // real path through the CODE variable.  The VM binary is mounted by
   // the config too, so its in-jail path is /vms/hyper-<name>.
   char jail_code[PATH_MAX], jail_vm[PATH_MAX], code_bind[PATH_MAX];
   char* vmargv[16];
   const char* exe;
   if (Cfg.jail) {
      const char* base = strrchr(code, '/'); base = base ? base + 1 : code;
      path_join(jail_code, sizeof jail_code, "/code/%s%s", base, "");
      path_join(jail_vm,   sizeof jail_vm,   "/vms/hyper-%s%s", Req.vm, "");
      path_join(code_bind, sizeof code_bind, "%s:%s", code, jail_code);
      int n = 0;
      vmargv[n++] = "nsjail";
      vmargv[n++] = "--config";     vmargv[n++] = (char*)Cfg.jail;
      vmargv[n++] = "--bindmount_ro"; vmargv[n++] = code_bind;
      vmargv[n++] = "--time_limit"; static char tl[16]; snprintf(tl, sizeof tl, "%d", Cfg.wall_seconds); vmargv[n++] = tl;
      vmargv[n++] = "--";
      vmargv[n++] = jail_vm;
      vmargv[n++] = jail_code;
      vmargv[n++] = "--hyper";
      vmargv[n++] = Req.hyper;
      vmargv[n]   = NULL;
      exe = "nsjail";
   } else {
      char* direct[] = { vm, code, "--hyper", Req.hyper, NULL };
      memcpy(vmargv, direct, sizeof direct);
      exe = vm;
   }
   struct result r;

   if (Req.stream) {
      // original behaviour: the socket is the VM's stdio
      alarm(0);
      HTTP("202 Accepted");
      r = run_vm(exe, vmargv, STDIN_FILENO, STDOUT_FILENO, STDERR_FILENO);
   } else {
      // JSON mode: stdin from the request, stdout/stderr captured
      int in_fd  = tmpfd("in");
      int out_fd = tmpfd("out");
      int err_fd = tmpfd("err");
      if (Req.stdin_length > 0 && append_file(STDIN_FILENO, in_fd, Req.stdin_length) < 0)
         fail("400 Bad Request", "reading stdin");
      alarm(0);
      if (lseek(in_fd, 0, SEEK_SET) == -1) ERR("lseek");
      r = run_vm(exe, vmargv, in_fd, out_fd, err_fd);
      reply_json(r, out_fd, err_fd);
   }

   if (temporary)
      unlink(code);
   drain(STDIN_FILENO, 500, 1L << 20);
   return r.timed_out ? 124 : (r.signal ? 128 + r.signal : r.exit);
}
