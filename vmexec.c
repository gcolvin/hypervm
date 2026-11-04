//
// vmexec: run the code carried in one HTTP-style request with the named VM.
//
// hypervm spawns one vmexec per connection with the socket as stdin/stdout.
//
//    Usage: vmexec vmdir [codedir]
//
//       vmdir    directory holding VM executables named hyper-<name>
//       codedir  directory for stored and temporary code files
//                (default /tmp/hypervm-code, created if missing)
//
// Request:
//
//    <POST|PUT|GET> <code-path> HTTP/1.1
//    content-type: application/hyper-<vm>
//    content-length: <n>            (POST, PUT; -1 means read until EOF)
//    hypercycle: <json>             (optional, passed to the VM verbatim)
//    <blank line>
//    <n bytes of source code>       (POST, PUT)
//
//    POST  runs the code now; it is written to a temporary file under codedir
//          named after the basename of <code-path> and removed afterwards.
//    PUT   stores the code at codedir/<code-path> for later GETs.
//    GET   runs the code stored at codedir/<code-path>.
//
//    <code-path> is relative, may contain [A-Za-z0-9_./-], and may not
//    contain a ".." component.  <vm> may contain [A-Za-z0-9_-].
//
// Response:
//
//    HTTP/1.1 202 Accepted
//    ...followed directly by whatever the VM writes to stdout...
//
//    or a 4xx/5xx status line.  202 means the request was accepted and the
//    VM was started, not that the code ran successfully.
//
// The VM is exec'd as:   hyper-<vm> <code-file> --hyper <json>
// with the socket still mapped to its stdin/stdout.  vmexec waits for it,
// removes a POST's temporary file, and exits with the VM's status.
//
#include "vmutils.h"
#include <poll.h>

#define MAX_LINE    (64*1024)   // longest header line we accept
#define MAX_HEADERS 32

static const char DEFAULT_CODEDIR[] = "/tmp/hypervm-code";

static struct {
   char method[16];
   char path[MAX_LINE];      // <code-path> as sent
   char vm[MAX_LINE];        // VM name from content-type
   char hyper[MAX_LINE];     // hypercycle header value, "{}" if absent
   long length;              // content-length, -1 if absent or "-1"
} Req;

// respond with an HTTP status line, log a reason, and exit
static void fail(const char* status, const char* reason)
{
   HTTP(status);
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
}

// snprintf that fails the request instead of truncating
static void path_join(char* out, size_t siz, const char* fmt, const char* a, const char* b)
{
   if ((size_t)snprintf(out, siz, fmt, a, b) >= siz)
      fail("414 URI Too Long", a);
}

// run a child process to completion; return its exit status
static int run_and_wait(const char* exe, char* const argv[], int in_fd, int out_fd)
{
   pid_t pid = fork();
   if (pid < 0)
      fail("500 Internal Server Error", "fork");
   if (pid == 0) {
      if (in_fd  != STDIN_FILENO  && dup2(in_fd,  STDIN_FILENO)  == -1) ERR("dup2");
      if (out_fd != STDOUT_FILENO && dup2(out_fd, STDOUT_FILENO) == -1) ERR("dup2");
      execv(exe, argv);
      ERR(exe);
   }
   int status = 0;
   while (waitpid(pid, &status, 0) == -1)
      if (errno != EINTR)
         fail("500 Internal Server Error", "waitpid");
   return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
}

// Discard any input the client sent beyond what the VM consumed.  Closing a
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

int main(int argc, char** argv)
{
   if (argc < 2 || argc > 3)
      fail("500 Internal Server Error", "usage: vmexec vmdir [codedir]");
   const char* vmdir   = argv[1];
   const char* codedir = argc > 2 ? argv[2] : DEFAULT_CODEDIR;

   // hypervm ignores SIGCHLD so it needn't reap; we do want to wait
   signal(SIGCHLD, SIG_DFL);
   umask(077);

   if (mkdir(codedir, 0700) == -1 && errno != EEXIST)
      fail("500 Internal Server Error", codedir);

   parse_request();
   OK(Req.method); OK(Req.path); OK(Req.vm); OK(Req.hyper);

   // resolve the VM
   char vm[PATH_MAX];
   path_join(vm, sizeof vm, "%s/hyper-%s", vmdir, Req.vm);
   if (access(vm, X_OK) == -1)
      fail("404 Not Found", vm);

   // resolve the code file
   char code[PATH_MAX];
   bool temporary = false;
   if (strcmp(Req.method, "POST") == 0) {
      const char* base = strrchr(Req.path, '/');
      base = base ? base + 1 : Req.path;
      char prefix[PATH_MAX];
      path_join(prefix, sizeof prefix, "%s/%s", codedir, "");
      snprintf(prefix + strlen(prefix), sizeof prefix - strlen(prefix), "%d-", (int)getpid());
      path_join(code, sizeof code, "%s%s", prefix, base);
      temporary = true;
   } else {
      path_join(code, sizeof code, "%s/%s", codedir, Req.path);
   }

   // POST and PUT: copy the body into the code file
   if (strcmp(Req.method, "GET") != 0) {
      int fd = open(code, O_WRONLY|O_CREAT|O_TRUNC, 0600);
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

   // run the VM on the code file with the socket as its stdio
   HTTP("202 Accepted");
   char* vmargv[] = { vm, code, "--hyper", Req.hyper, NULL };
   int status = run_and_wait(vm, vmargv, STDIN_FILENO, STDOUT_FILENO);
   if (temporary)
      unlink(code);
   drain(STDIN_FILENO, 500, 1L << 20);
   return status;
}
