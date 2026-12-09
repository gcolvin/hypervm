//
// vmexec: run the code carried in one message with the named VM.
//
// hypervm spawns one vmexec per connection with the socket as its stdin/stdout.
//
//    Usage: vmexec [options] vmdir [codedir]
//
//       vmdir    directory holding VM executables named hyper-<name>
//       codedir  directory for stored code, mailboxes and temporary files
//                (default /tmp/hypervm-code, created if missing)
//
//    Options (defaults in parentheses):
//       -t SECONDS   wall-clock limit for the VM, then SIGKILL (30)
//       -c SECONDS   CPU-time limit, RLIMIT_CPU (10)
//       -m MBYTES    address-space limit, RLIMIT_AS (512)
//       -f MBYTES    largest file the VM may write, RLIMIT_FSIZE (16)
//       -p COUNT     processes the programs may add, RLIMIT_NPROC: all of
//                    them together, on top of what their user already runs (32)
//       -o MBYTES    most stdout/stderr kept in a JSON reply (1)
//       -r SECONDS   time allowed to receive the request (10)
//       -u USER      run the VM as this user if vmexec is root (nobody)
//       -j CONFIG    run the VM inside nsjail with this config (Linux only;
//                    see jail/README.md).  Off unless given.
//       -g           the jail has cgroups: a run's memory and process
//                    budget bound its whole subtree (--cgroup_*_max)
//       -h           this text
//
//    -t -c -m -p are the budget of a request that names none, and the
//    most a request may ask for (PROTOCOL.md "Budgets").
//
// See PROTOCOL.md for the request and reply formats.  Briefly:
//
//    <POST|PUT|GET|SEND> <name> HTTP/1.1
//    content-type: application/hyper-<vm>
//    content-length: <code bytes>
//    stdin-length: <stdin bytes>        (optional; follows the code)
//    accept: text/plain                 (optional; stream instead of JSON)
//    hypercycle: <json>                 (optional; passed to the VM verbatim)
//    from: <self-name>                  (optional; the sending run)
//    self: <self-name>                  (optional; the name the new run takes)
//    budget: wall=<s> cpu=<s> mem=<MiB> procs=<n>   (optional; any subset)
//    <blank line>
//    <code><stdin>
//
// POST runs the code once.  PUT stores it under the hash of its bytes,
// or binds an identity to it.  GET runs stored code.  SEND delivers a
// message to a live run's mailbox, or runs what an identity is bound to.
//
// The request line is the HTTP form.  Without it the request is a
// message, and its headers say what it is:
//
//    to: <name>          a run, an identity or a hash; absent, the node
//    store: - | <identity>   keep the body as code (PUT)
//    name: <file name>   what the node calls the code it runs (POST)
//    reply: wait         to an identity: run it and wait (GET), not SEND
//
// In both forms the reply is a message: "status: <code> <reason>" first,
// "to: <from>" when the request said who sent it; the HTTP form puts the
// HTTP status line in front of that.
//
// Default reply (JSON mode): the VM runs with stdout and stderr captured,
// then
//
//    HTTP/1.1 200 OK
//    content-type: application/json
//    content-length: <n>
//    <blank line>
//    {"exit": <int>, "signal": <int>, "timed_out": <bool>, "cpu_limit": <bool>,
//     "stdout": "<str>", "stderr": "<str>", "truncated": <bool>,
//     "self": "<name>", "children": <int>,
//     "budget": {"wall": <s>, "cpu": <s>, "mem": <MiB>, "procs": <n>}}
//
// Streaming reply (accept: text/plain): "HTTP/1.1 202 Accepted" and then
// the socket is the VM's stdin/stdout until it exits, as in the original
// (the message form answers "status: 202 Accepted", a blank line, then
// the stream).
//
// The VM is exec'd as:   hyper-<vm> <code-file> --hyper <json>
// under setrlimit limits, as an unprivileged user when possible, and is
// killed when the wall-clock limit passes.  Its environment names the
// run (HYPERVM_SELF), the node (HYPERVM_NODE), the store (HYPERVM_NAMES),
// the VMs' cache (HYPERVM_CACHE), its budget (HYPERVM_BUDGET) and, for a
// run started by another, its parent (HYPERVM_PARENT).
//
#include "vmutils.h"
#include <poll.h>
#include <pwd.h>
#include <grp.h>
#include <sys/resource.h>
#include <sys/time.h>
#include <sys/file.h>
#include <dirent.h>

#define MAX_LINE    (64*1024)   // longest header line we accept
#define MAX_HEADERS 32
#define NAME_LEN    32          // a self-name or identity: 32 hex characters
#define HASH_LEN    64          // a stored program or message: SHA-256 hex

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
   bool  cgroups;            // -g: the jail has cgroups; pass memory and processes to them
   const char* vmdir;
   const char* codedir;
   const char* address;      // the node's address, from hypervm (HYPERVM_ADDRESS)
} Cfg = { 30, 10, 512, 16, 32, 1, 10, "nobody", NULL, false, NULL, NULL, NULL };

static const char USAGE[] =
   "usage: vmexec [-t wall] [-c cpu] [-m mem_mb] [-f file_mb] [-p nproc]\n"
   "              [-o out_mb] [-r recv] [-u user] [-j nsjail.cfg] [-g] vmdir [codedir]\n";

// ---- request ---------------------------------------------------------------

struct budget { long wall, cpu, mem, procs; };   // seconds, seconds, MiB, count; -1: unset

static struct {
   bool http;                // the request began with an HTTP request line
   char method[16];
   char path[MAX_LINE];      // <name> as sent
   char vm[MAX_LINE];        // VM name from content-type
   char hyper[MAX_LINE];     // hypercycle header value, "{}" if absent
   char from[NAME_LEN + 1];  // from header, "" if absent
   char self[NAME_LEN + 1];  // self header, "" if absent
   struct budget budget;     // budget header
   long length;              // content-length, -1 if absent or "-1"
   long stdin_length;        // stdin-length, 0 if absent
   bool stream;              // accept: text/plain
   char* raw;                // the header lines as received (for SEND)
   size_t raw_len, raw_cap;
} Req;

// the run this request starts, if any
static struct {
   char self[NAME_LEN + 1];
   char parent[NAME_LEN + 1];
   struct budget budget;     // as granted
   time_t deadline;
   char mailbox[PATH_MAX];
   char record[PATH_MAX];
   bool live;
} Run;

static void drain(int fd, int timeout_ms, long max_bytes);
static long end_run(void);
static char TempCode[PATH_MAX];   // a POST's code file, until it is removed

// The start of a reply.  In the HTTP form the status line comes first; in
// both forms the reply is a message, with status: and, when the request
// said who sent it, to:.  Returns the bytes written to buf.
static int reply_head(char* buf, size_t cap, const char* status)
{
   int n = 0;
   if (Req.http) n += snprintf(buf + n, cap - n, "HTTP/1.1 %s\r\n", status);
   n += snprintf(buf + n, cap - n, "status: %s\r\n", status);
   if (Req.from[0]) n += snprintf(buf + n, cap - n, "to: %s\r\n", Req.from);
   return n;
}

// a whole reply with no body, or with a location
static void reply(const char* status, const char* location)
{
   char buf[320];
   int n = reply_head(buf, sizeof buf, status);
   if (location) n += snprintf(buf + n, sizeof buf - n, "location: %s\r\n", location);
   n += snprintf(buf + n, sizeof buf - n, "\r\n");
   write_all(STDOUT_FILENO, buf, (size_t)n);
}

// respond with a status, log a reason, and exit.  Unread input is drained
// first so the kernel doesn't reset the connection and lose the status
// (see drain).
static void fail(const char* status, const char* reason)
{
   reply(status, NULL);
   drain(STDIN_FILENO, 500, 1L << 20);
   end_run();
   if (TempCode[0]) unlink(TempCode);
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

// exactly n lower-case hex characters
static bool is_hex(const char* s, size_t n)
{
   if (strlen(s) != n) return false;
   return valid_chars(s, "0123456789abcdef");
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
   reply("408 Request Timeout", NULL);
   _exit(EXIT_FAILURE);
}

// keep a header line as received, for messages
static void raw_header(const char* line, size_t n)
{
   if (Req.raw_len + n + 2 > Req.raw_cap) {
      Req.raw_cap = (Req.raw_len + n + 2) * 2;
      Req.raw = realloc(Req.raw, Req.raw_cap);
      if (!Req.raw) ERR("malloc");
   }
   memcpy(Req.raw + Req.raw_len, line, n);
   Req.raw_len += n;
   Req.raw[Req.raw_len++] = '\r';
   Req.raw[Req.raw_len++] = '\n';
}

// budget: wall=<s> cpu=<s> mem=<MiB> procs=<n>, any subset, in any order
static void parse_budget(char* val)
{
   for (char* tok = strtok(val, " ,\t"); tok; tok = strtok(NULL, " ,\t")) {
      char* eq = strchr(tok, '=');
      if (!eq) fail("400 Bad Request", "budget");
      *eq = 0;
      char* end;
      long v = strtol(eq + 1, &end, 10);
      if (*end || v < 0) fail("400 Bad Request", "budget value");
      if      (strcmp(tok, "wall")  == 0) Req.budget.wall  = v;
      else if (strcmp(tok, "cpu")   == 0) Req.budget.cpu   = v;
      else if (strcmp(tok, "mem")   == 0) Req.budget.mem   = v;
      else if (strcmp(tok, "procs") == 0) Req.budget.procs = v;
      else fail("400 Bad Request", "budget key");
   }
}

// the method and name, checked against each other
static void check_target(void)
{
   if (strcmp(Req.method, "POST") == 0) {
      if (!valid_code_path(Req.path))
         fail("400 Bad Request", Req.path);
   } else if (strcmp(Req.method, "PUT") == 0) {
      if (strcmp(Req.path, "-") != 0 && !is_hex(Req.path, NAME_LEN))
         fail("400 Bad Request", "PUT names - or an identity");
   } else if (strcmp(Req.method, "GET") == 0) {
      if (!is_hex(Req.path, HASH_LEN) && !is_hex(Req.path, NAME_LEN))
         fail("400 Bad Request", "GET names a hash or an identity");
   } else if (strcmp(Req.method, "SEND") == 0) {
      if (!is_hex(Req.path, NAME_LEN))
         fail("400 Bad Request", "SEND names a run or an identity");
   } else {
      fail("400 Bad Request", Req.method);
   }
}

// read the request line, if any, and the headers from stdin; the body is
// left unread
static void parse_request(void)
{
   char line[MAX_LINE];
   char to[MAX_LINE] = "", store[MAX_LINE] = "", name[MAX_LINE] = "code";
   bool wait = false;

   // the request line, if there is one: the HTTP form.  A first line
   // that is a header is the message form, and the headers say what
   // the message is.
   Req.http = true;        // until the first line says otherwise
   int n = read_line(STDIN_FILENO, MAX_LINE, line);
   if (n < 0)
      fail("400 Bad Request", "empty request");
   char version[16];
   if (sscanf(line, "%15s %65535s %15s", Req.method, Req.path, version) == 3 &&
       strncmp(version, "HTTP/", 5) == 0 && !strchr(Req.method, ':')) {
      check_target();
      n = -2;              // the line is consumed
   } else if (n > 0 && strchr(line, ':')) {
      Req.http = false;    // the line is the first header
   } else {
      fail("400 Bad Request", line);
   }

   // headers, until a blank line; later duplicates win
   strcpy(Req.hyper, "{}");
   Req.length = -1;
   Req.stdin_length = 0;
   Req.stream = false;
   Req.budget.wall = Req.budget.cpu = Req.budget.mem = Req.budget.procs = -1;
   for (int i = 0; i < MAX_HEADERS; ++i) {
      if (n == -2)
         n = read_line(STDIN_FILENO, MAX_LINE, line);
      if (n < 0)
         fail("400 Bad Request", "EOF in headers");
      if (n == 0)
         break;
      raw_header(line, (size_t)n);
      n = -2;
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
      } else if (strcasecmp(key, "from") == 0) {
         if (!is_hex(val, NAME_LEN))
            fail("400 Bad Request", "from");
         strcpy(Req.from, val);
      } else if (strcasecmp(key, "self") == 0) {
         if (!is_hex(val, NAME_LEN))
            fail("400 Bad Request", "self");
         strcpy(Req.self, val);
      } else if (strcasecmp(key, "budget") == 0) {
         parse_budget(val);
      } else if (strcasecmp(key, "to") == 0) {
         strcpy(to, val);
      } else if (strcasecmp(key, "store") == 0) {
         strcpy(store, val);
      } else if (strcasecmp(key, "name") == 0) {
         strcpy(name, val);
      } else if (strcasecmp(key, "reply") == 0) {
         wait = strcasecmp(val, "wait") == 0;
      }
      // other headers are ignored
   }

   // the message form: what the message is follows from whom it is to
   if (!Req.http) {
      if (store[0]) {
         strcpy(Req.method, "PUT");  strcpy(Req.path, store);
      } else if (!to[0]) {
         strcpy(Req.method, "POST"); strcpy(Req.path, name);
      } else if (is_hex(to, HASH_LEN) || wait) {
         strcpy(Req.method, "GET");  strcpy(Req.path, to);
         Req.stdin_length = Req.length;   // the node holds the code: the body is the program's stdin
         Req.length = 0;
      } else {
         strcpy(Req.method, "SEND"); strcpy(Req.path, to);
      }
      check_target();
   }

   // a message to a mailbox has no VM; everything else needs one
   if (!Req.vm[0] && strcmp(Req.method, "SEND") != 0)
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

// ---- names, records, mailboxes ---------------------------------------------

// 128 random bits as 32 hex characters
static void fresh_name(char out[NAME_LEN + 1])
{
   static const char hx[] = "0123456789abcdef";
   unsigned char b[NAME_LEN / 2];
   int fd = open("/dev/urandom", O_RDONLY);
   if (fd == -1) ERR("/dev/urandom");
   size_t got = 0;
   while (got < sizeof b) {
      ssize_t k = read(fd, b + got, sizeof b - got);
      if (k <= 0) { if (k < 0 && errno == EINTR) continue; ERR("/dev/urandom"); }
      got += (size_t)k;
   }
   close(fd);
   for (size_t i = 0; i < sizeof b; ++i) { out[2*i] = hx[b[i] >> 4]; out[2*i+1] = hx[b[i] & 15]; }
   out[NAME_LEN] = 0;
}

// the VM's uid and gid when vmexec is root, else our own
static void vm_user(uid_t* uid, gid_t* gid)
{
   *uid = getuid(); *gid = getgid();
   if (geteuid() == 0) {
      struct passwd* pw = getpwnam(Cfg.user);
      if (!pw) ERR(Cfg.user);
      *uid = pw->pw_uid; *gid = pw->pw_gid;
   }
}

// the store: codedir itself is 0711 and ours, so a program that holds a
// name can open codedir/<name> but no program can list codedir; .runs
// and .locks are ours alone
static void setup_store(void)
{
   if (mkdir(Cfg.codedir, 0711) == -1 && errno != EEXIST)
      fail("500 Internal Server Error", Cfg.codedir);
   chmod(Cfg.codedir, 0711);          // best effort if it was there already
   char p[PATH_MAX];
   path_join(p, sizeof p, "%s/%s", Cfg.codedir, ".runs");
   if (mkdir(p, 0700) == -1 && errno != EEXIST) fail("500 Internal Server Error", p);
   path_join(p, sizeof p, "%s/%s", Cfg.codedir, ".locks");
   if (mkdir(p, 0700) == -1 && errno != EEXIST) fail("500 Internal Server Error", p);
   // a cache for the VMs (compiled programs, compiled modules): the VM
   // user's, shared by every run, so a VM's second run of a program need
   // not redo its first run's work.  Shared, so also a channel between
   // runs; a node that must keep tenants apart from each other runs one
   // node per tenant (README "Security boundary").
   path_join(p, sizeof p, "%s/%s", Cfg.codedir, ".cache");
   if (mkdir(p, 0700) == -1 && errno != EEXIST) fail("500 Internal Server Error", p);
   uid_t uid; gid_t gid; vm_user(&uid, &gid);
   if (geteuid() == 0 && chown(p, uid, gid) == -1) ERR("chown cache");
}

// A run record, codedir/.runs/<self>: one line,
//    <parent or -> <deadline> <cpu> <mem> <procs> <children> <vmexec pid>
// read and rewritten under flock.  The budget fields are what the run
// may still give away; children is how many runs it has started; the
// pid says whether the record is live or left by a crash.
struct record { char parent[NAME_LEN + 1]; long deadline, cpu, mem, procs, children, pid; };

static int open_record(const char* name, bool create)
{
   char p[PATH_MAX];
   path_join(p, sizeof p, "%s/.runs/%s", Cfg.codedir, name);
   int fd = open(p, O_RDWR | (create ? O_CREAT|O_EXCL : 0), 0600);
   if (fd == -1) return -1;
   if (flock(fd, LOCK_EX) == -1) ERR("flock");
   return fd;
}

static bool read_record(int fd, struct record* r)
{
   char buf[256];
   if (lseek(fd, 0, SEEK_SET) == -1) ERR("lseek");
   ssize_t n = read(fd, buf, sizeof buf - 1);
   if (n <= 0) return false;
   buf[n] = 0;
   return sscanf(buf, "%32s %ld %ld %ld %ld %ld %ld", r->parent, &r->deadline, &r->cpu, &r->mem,
                 &r->procs, &r->children, &r->pid) == 7;
}

static void write_record(int fd, const struct record* r)
{
   char buf[256];
   int n = snprintf(buf, sizeof buf, "%s %ld %ld %ld %ld %ld %ld\n", r->parent, r->deadline, r->cpu,
                    r->mem, r->procs, r->children, r->pid);
   if (lseek(fd, 0, SEEK_SET) == -1 || ftruncate(fd, 0) == -1) ERR("record");
   if (write_all(fd, buf, (size_t)n) == -1) ERR("record");
}

// Decide the new run's budget.  An outer request gets the node's limits,
// or less if it asks.  A request from inside gets what it asks out of
// the parent's remaining, or all of it, and the parent has that much
// less to give.
static void grant_budget(void)
{
   struct budget b = { Cfg.wall_seconds, Cfg.cpu_seconds, Cfg.mem_mbytes, Cfg.nproc };
   time_t now = time(NULL);
   long deadline = now + b.wall;
   int pfd = -1;
   struct record parent;
   if (Req.from[0]) {
      pfd = open_record(Req.from, false);
      if (pfd == -1 || !read_record(pfd, &parent))
         fail("400 Bad Request", "from names no live run");
      b.wall = parent.deadline - now; if (b.wall < 0) b.wall = 0;
      b.cpu = parent.cpu; b.mem = parent.mem; b.procs = parent.procs;
      deadline = parent.deadline;
   }
   if (Req.budget.wall  >= 0 && Req.budget.wall  < b.wall)  { b.wall  = Req.budget.wall; deadline = now + b.wall; }
   if (Req.budget.cpu   >= 0 && Req.budget.cpu   < b.cpu)     b.cpu   = Req.budget.cpu;
   if (Req.budget.mem   >= 0 && Req.budget.mem   < b.mem)     b.mem   = Req.budget.mem;
   if (Req.budget.procs >= 0 && Req.budget.procs < b.procs)   b.procs = Req.budget.procs;
   if (pfd != -1) {
      parent.cpu -= b.cpu;
      parent.procs -= b.procs;
      ++parent.children;
      write_record(pfd, &parent);
      close(pfd);
      strcpy(Run.parent, Req.from);
   }
   Run.budget = b;
   Run.deadline = (time_t)deadline;
}

// Give the run its name, its mailbox and its record.  The mailbox exists
// before the program starts, so a message sent to a run the moment it is
// created is waiting when it first looks.
static void start_run(void)
{
   if (Req.self[0]) {
      strcpy(Run.self, Req.self);
   } else {
      fresh_name(Run.self);
   }
   path_join(Run.mailbox, sizeof Run.mailbox, "%s/%s", Cfg.codedir, Run.self);
   path_join(Run.record,  sizeof Run.record,  "%s/.runs/%s", Cfg.codedir, Run.self);
   if (mkdir(Run.mailbox, 0700) == -1)
      fail(errno == EEXIST ? "409 Conflict" : "500 Internal Server Error", Run.mailbox);
   Run.live = true;                    // from here, fail() removes it
   uid_t uid; gid_t gid; vm_user(&uid, &gid);
   if (geteuid() == 0 && chown(Run.mailbox, uid, gid) == -1) ERR("chown mailbox");
   grant_budget();
   int fd = open_record(Run.self, true);
   if (fd == -1) fail("409 Conflict", Run.record);
   struct record r = { "", Run.deadline, Run.budget.cpu, Run.budget.mem, Run.budget.procs, 0, (long)getpid() };
   strcpy(r.parent, Run.parent[0] ? Run.parent : "-");
   write_record(fd, &r);
   close(fd);
}

// remove a mailbox and what is in it (one level: messages are files)
static void remove_mailbox(const char* path)
{
   DIR* d = opendir(path);
   if (d) {
      struct dirent* e;
      char p[PATH_MAX];
      while ((e = readdir(d))) {
         if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0) continue;
         if ((size_t)snprintf(p, sizeof p, "%s/%s", path, e->d_name) < sizeof p) unlink(p);
      }
      closedir(d);
   }
   rmdir(path);
}

// the run is over: its name dies with it
static long end_run(void)
{
   if (!Run.live) return 0;
   Run.live = false;
   long children = 0;
   int fd = open_record(Run.self, false);
   if (fd != -1) {
      struct record r;
      if (read_record(fd, &r)) children = r.children;
      close(fd);
   }
   unlink(Run.record);
   remove_mailbox(Run.mailbox);
   return children;
}

// ---- running the VM --------------------------------------------------------

// how many processes the user has now, as the kernel counts them.
// RLIMIT_NPROC is a cap on the user's total, so when programs run as the
// node's own user the budget has to sit on top of what that user already
// runs: a desktop user has hundreds, and a cap below that makes every
// fork fail (rustc could not start).  What the kernel counts is not what
// a listing shows (threads on Linux; on macOS, not all of what sysctl
// lists), so ask it: under a soft limit L a fork succeeds only if the
// count is below L, and a binary search over L with throwaway forks
// finds the count.  A dozen or so forks, each exiting at once.
static rlim_t user_processes(void)
{
   struct rlimit rl;
   if (getrlimit(RLIMIT_NPROC, &rl) == -1) return 0;
   rlim_t lo = 0, hi = rl.rlim_cur;   // forks fail at lo and, unless the user is at the limit, succeed at hi
   if (hi == RLIM_INFINITY || hi > (1 << 20)) hi = 1 << 20;
   while (hi - lo > 1) {
      rlim_t mid = lo + (hi - lo) / 2;
      struct rlimit probe = { mid, rl.rlim_max };
      if (setrlimit(RLIMIT_NPROC, &probe) == -1) break;
      pid_t pid = fork();
      if (pid == 0) _exit(0);
      if (pid > 0) {
         while (waitpid(pid, NULL, 0) == -1 && errno == EINTR) {}
         hi = mid;
      } else {
         lo = mid;
      }
   }
   setrlimit(RLIMIT_NPROC, &rl);
   return hi - 1;      // the least limit a fork passes under is one more than the count
}

static void set_limit(int resource, rlim_t value)
{
   struct rlimit rl = { value, value };
   if (setrlimit(resource, &rl) == -1)
      WARN("setrlimit");
}

// in the child, just before exec
static void confine(void)
{
   set_limit(RLIMIT_CPU,   (rlim_t)Run.budget.cpu);
   set_limit(RLIMIT_FSIZE, (rlim_t)Cfg.file_mbytes << 20);
   set_limit(RLIMIT_NOFILE, 64);
   set_limit(RLIMIT_CORE,  0);
#ifdef RLIMIT_NPROC
   // per user, not per run: every program is the VM user, so this caps
   // them all together.  As root the VM user is nobody, who runs nothing
   // but programs; as the node's own user the cap sits on top of what the
   // user already runs.  The budget's procs is real only under cgroups.
   {
      rlim_t cap = (rlim_t)Cfg.nproc;
      if (geteuid() != 0) {
         struct rlimit rl;
         cap += user_processes();
         if (getrlimit(RLIMIT_NPROC, &rl) == 0 && cap > rl.rlim_max)
            cap = rl.rlim_max;
      }
      set_limit(RLIMIT_NPROC, cap);
   }
#endif
#ifndef __APPLE__   // RLIMIT_AS on macOS breaks dyld; rely on CPU/wall there
   set_limit(RLIMIT_AS,    (rlim_t)Run.budget.mem << 20);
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
   for (;;) {
      pid_t w = waitpid(pid, &status, WNOHANG);
      if (w == pid) break;
      if (w == -1 && errno != EINTR)
         fail("500 Internal Server Error", "waitpid");
      if (time(NULL) >= Run.deadline) {
         r.timed_out = true;
         kill(-pid, SIGKILL);       // the session we created in confine()
         kill(pid, SIGKILL);
         while (waitpid(pid, &status, 0) == -1 && errno == EINTR) {}
         break;
      }
      struct timespec ts = { 0, 20 * 1000 * 1000 };
      nanosleep(&ts, NULL);
   }
   // a run ends with its program: whatever it forked and left behind in
   // its session goes too, so nothing outlives the wall limit
   kill(-pid, SIGKILL);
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

static void reply_json(struct result r, int out_fd, int err_fd, long children)
{
   long max = Cfg.out_mbytes << 20;
   size_t nout, nerr; bool tout, terr;
   char* out = slurp(out_fd, max, &nout, &tout);
   char* err = slurp(err_fd, max, &nerr, &terr);

   size_t cap = nout * 6 + nerr * 6 + 512;
   char* body = malloc(cap);
   if (!body) ERR("malloc");
   size_t len = (size_t)snprintf(body, cap, "{\"exit\": %d, \"signal\": %d, \"timed_out\": %s, \"cpu_limit\": %s, \"stdout\": ",
                                 r.exit, r.signal, r.timed_out ? "true" : "false", r.cpu_limit ? "true" : "false");
   len = json_string(body, cap, len, out, nout);
   len += (size_t)snprintf(body + len, cap - len, ", \"stderr\": ");
   len = json_string(body, cap, len, err, nerr);
   len += (size_t)snprintf(body + len, cap - len,
                           ", \"truncated\": %s, \"self\": \"%s\", \"children\": %ld, "
                           "\"budget\": {\"wall\": %ld, \"cpu\": %ld, \"mem\": %ld, \"procs\": %ld}}\n",
                           (tout || terr) ? "true" : "false", Run.self, children,
                           Run.budget.wall, Run.budget.cpu, Run.budget.mem, Run.budget.procs);

   char head[320];
   int hl = reply_head(head, sizeof head, "200 OK");
   hl += snprintf(head + hl, sizeof head - hl,
                  "content-type: application/json\r\ncontent-length: %zu\r\nconnection: close\r\n\r\n", len);
   write_all(STDOUT_FILENO, head, (size_t)hl);
   write_all(STDOUT_FILENO, body, len);
   free(out); free(err); free(body);
}

// open an unlinked temp file in codedir
static int tmpfd(const char* tag)
{
   char path[PATH_MAX];
   if ((size_t)snprintf(path, sizeof path, "%s/.%d-%s-XXXXXX", Cfg.codedir, (int)getpid(), tag) >= sizeof path)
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

// ---- the store: PUT and SEND -----------------------------------------------

// Copy the body into a temp file in dir while hashing it; returns the fd
// (positioned at 0) and the hash.  The temp file's name is in tmp.
static int body_to_temp(const char* dir, char tmp[PATH_MAX], char hash[HASH_LEN + 1], long length)
{
   if ((size_t)snprintf(tmp, PATH_MAX, "%s/.%d-body-XXXXXX", dir, (int)getpid()) >= PATH_MAX)
      ERR("tmp path");
   int fd = mkstemp(tmp);
   if (fd == -1) fail("500 Internal Server Error", tmp);
   sha256_t h; sha256_init(&h);
   if (append_file_hash(STDIN_FILENO, fd, length, &h) < 0) {
      close(fd); unlink(tmp);
      fail("400 Bad Request", "reading body");
   }
   unsigned char d[32]; sha256_final(&h, d); sha256_hex(d, hash);
   fchmod(fd, 0644);
   if (lseek(fd, 0, SEEK_SET) == -1) ERR("lseek");
   return fd;
}

// PUT -: store the code under its hash.  PUT <identity>: that, and bind
// the identity to it, by atomic rename over the link.
static void do_put(void)
{
   char tmp[PATH_MAX], hash[HASH_LEN + 1], code[PATH_MAX];
   int fd = body_to_temp(Cfg.codedir, tmp, hash, Req.length);
   close(fd);
   path_join(code, sizeof code, "%s/%s", Cfg.codedir, hash);
   if (rename(tmp, code) == -1) { unlink(tmp); fail("500 Internal Server Error", code); }
   if (strcmp(Req.path, "-") != 0) {
      char link[PATH_MAX], ltmp[PATH_MAX];
      path_join(link, sizeof link, "%s/%s", Cfg.codedir, Req.path);
      struct stat st;
      if (lstat(link, &st) == 0 && !S_ISLNK(st.st_mode))
         fail("409 Conflict", "that name is a run, not an identity");
      if ((size_t)snprintf(ltmp, sizeof ltmp, "%s/.%d-link-XXXXXX", Cfg.codedir, (int)getpid()) >= sizeof ltmp)
         ERR("tmp path");
      int t = mkstemp(ltmp);
      if (t == -1) fail("500 Internal Server Error", ltmp);
      close(t); unlink(ltmp);
      if (symlink(hash, ltmp) == -1 || rename(ltmp, link) == -1) {
         unlink(ltmp);
         fail("500 Internal Server Error", link);
      }
   }
   reply("202 Accepted", hash);
}

// SEND <run>: write the message, the headers as received and the body,
// into the run's mailbox, under a temporary name and then its own, so a
// reader never sees half of it.
static void do_send_mailbox(const char* mailbox)
{
   char tmp[PATH_MAX];
   if ((size_t)snprintf(tmp, sizeof tmp, "%s/.%d-msg-XXXXXX", mailbox, (int)getpid()) >= sizeof tmp)
      ERR("tmp path");
   int fd = mkstemp(tmp);
   if (fd == -1) fail("500 Internal Server Error", tmp);
   sha256_t h; sha256_init(&h);
   if (Req.raw_len) sha256_update(&h, Req.raw, Req.raw_len);
   sha256_update(&h, "\r\n", 2);
   if ((Req.raw_len && write_all(fd, Req.raw, Req.raw_len) == -1) || write_all(fd, "\r\n", 2) == -1 ||
       append_file_hash(STDIN_FILENO, fd, Req.length, &h) < 0) {
      close(fd); unlink(tmp);
      fail("400 Bad Request", "reading body");
   }
   fchmod(fd, 0644);
   close(fd);
   unsigned char d[32]; char hash[HASH_LEN + 1];
   sha256_final(&h, d); sha256_hex(d, hash);
   struct timeval tv; gettimeofday(&tv, NULL);
   char name[PATH_MAX];
   if ((size_t)snprintf(name, sizeof name, "%s/%016llx-%s", mailbox,
                        (unsigned long long)tv.tv_sec * 1000000ULL + (unsigned long long)tv.tv_usec, hash) >= sizeof name)
      ERR("message path");
   if (rename(tmp, name) == -1) { unlink(tmp); fail("500 Internal Server Error", name); }
   reply("202 Accepted", hash);
}

// ---- main ------------------------------------------------------------------

static long num_arg(const char* s, const char* what)
{
   char* end;
   long v = strtol(s, &end, 10);
   if (*end || v < 0) { fprintf(stderr, "vmexec: bad %s: %s\n", what, s); exit(EXIT_FAILURE); }
   return v;
}

// the program's names and its budget, in its environment (and the jail's)
static void run_environment(char* envs[], int* n, bool jailed)
{
   static char e[7][PATH_MAX + 32];
   int k = 0;
   snprintf(e[k], sizeof e[k], "HYPERVM_SELF=%s", Run.self); envs[(*n)++] = e[k++];
   snprintf(e[k], sizeof e[k], "HYPERVM_NAMES=%s", jailed ? "/names" : Cfg.codedir); envs[(*n)++] = e[k++];
   snprintf(e[k], sizeof e[k], "HYPERVM_CACHE=%s%s", jailed ? "/cache" : Cfg.codedir, jailed ? "" : "/.cache"); envs[(*n)++] = e[k++];
   snprintf(e[k], sizeof e[k], "HYPERVM_BUDGET=wall=%ld cpu=%ld mem=%ld procs=%ld",
            Run.budget.wall, Run.budget.cpu, Run.budget.mem, Run.budget.procs); envs[(*n)++] = e[k++];
   if (Run.parent[0]) {
      snprintf(e[k], sizeof e[k], "HYPERVM_PARENT=%s", Run.parent); envs[(*n)++] = e[k++];
   }
   // the node's name: a socket path, or host:port outside the jail (the
   // jail has no network, so a TCP node gives programs no node name)
   if (Cfg.address) {
      bool local = Cfg.address[0] == '/';
      if (local) {
         snprintf(e[k], sizeof e[k], "HYPERVM_NODE=%s", jailed ? "/node" : Cfg.address); envs[(*n)++] = e[k++];
      } else if (!jailed) {
         snprintf(e[k], sizeof e[k], "HYPERVM_NODE=%s", Cfg.address); envs[(*n)++] = e[k++];
      }
   }
   envs[*n] = NULL;
}

int main(int argc, char** argv)
{
   int opt;
   while ((opt = getopt(argc, argv, "t:c:m:f:p:o:r:u:j:gh")) != -1) {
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
         case 'g': Cfg.cgroups = true; break;
         default:  fputs(USAGE, stderr); exit(opt == 'h' ? EXIT_SUCCESS : EXIT_FAILURE);
      }
   }
   if (argc - optind < 1 || argc - optind > 2) {
      Req.http = true;
      reply("500 Internal Server Error", NULL);
      fputs(USAGE, stderr);
      exit(EXIT_FAILURE);
   }
   Cfg.vmdir   = argv[optind];
   Cfg.codedir = argc - optind > 1 ? argv[optind + 1] : DEFAULT_CODEDIR;
   // hypervm tells us the node's address; a socket path is made absolute
   // so it can be mounted into the jail and found from any directory
   static char address[PATH_MAX];
   const char* a = getenv("HYPERVM_ADDRESS");
   if (a && *a) {
      if (strchr(a, ':') == NULL) {
         if (realpath(a, address)) Cfg.address = address;
      } else {
         strncpy(address, a, sizeof address - 1);
         Cfg.address = address;
      }
   }

   // hypervm ignores SIGCHLD so it needn't reap; we do want to wait
   signal(SIGCHLD, SIG_DFL);
   signal(SIGPIPE, SIG_IGN);
   // 022, not 077: the code file and its directory must be readable by the
   // VM user when the node runs as root (the container case)
   umask(022);

   setup_store();

   // a client that connects and dawdles doesn't get to hold a slot
   signal(SIGALRM, on_recv_timeout);
   alarm((unsigned)Cfg.recv_seconds);
   parse_request();
   OK(Req.method); OK(Req.path); OK(Req.vm); OK(Req.hyper);

   // a from must name a live run, whatever the method: a record whose
   // vmexec is still there (a crash can leave one behind)
   if (Req.from[0]) {
      int fd = open_record(Req.from, false);
      struct record r;
      bool live = fd != -1 && read_record(fd, &r) && (kill((pid_t)r.pid, 0) == 0 || errno == EPERM);
      if (fd != -1) close(fd);
      if (!live)
         fail("400 Bad Request", "from names no live run");
   }

   // PUT stores and binds; it starts no run
   if (strcmp(Req.method, "PUT") == 0) {
      do_put();
      drain(STDIN_FILENO, 500, 1L << 20);
      return EXIT_SUCCESS;
   }

   // GET in the HTTP form: the node holds the code, so body bytes, if the
   // client sent any, are skipped; the stdin follows them
   if (strcmp(Req.method, "GET") == 0 && Req.http && Req.length > 0) {
      int null = open("/dev/null", O_WRONLY);
      if (null == -1 || append_file(STDIN_FILENO, null, Req.length) < 0)
         fail("400 Bad Request", "reading body");
      close(null);
   }

   // SEND to a live run's mailbox delivers a message and starts no run;
   // SEND to an identity runs what it is bound to, with the message as
   // stdin, after answering 202
   bool actor = false;
   if (strcmp(Req.method, "SEND") == 0) {
      char p[PATH_MAX];
      path_join(p, sizeof p, "%s/%s", Cfg.codedir, Req.path);
      struct stat st;
      if (lstat(p, &st) == -1)
         fail("404 Not Found", p);
      if (S_ISDIR(st.st_mode)) {
         do_send_mailbox(p);
         drain(STDIN_FILENO, 500, 1L << 20);
         return EXIT_SUCCESS;
      }
      if (!S_ISLNK(st.st_mode) || !Req.vm[0])
         fail(S_ISLNK(st.st_mode) ? "400 Bad Request" : "404 Not Found", p);
      actor = true;
      Req.stdin_length = Req.length;   // the message is the program's stdin
      Req.length = 0;
      Req.stream = false;
   }

   // resolve the VM
   char vm[PATH_MAX];
   path_join(vm, sizeof vm, "%s/hyper-%s", Cfg.vmdir, Req.vm);
   if (access(vm, X_OK) == -1)
      fail("404 Not Found", vm);

   // resolve the code file
   char code[PATH_MAX];
   bool temporary = false;
   int lock_fd = -1;
   if (strcmp(Req.method, "POST") == 0) {
      const char* base = strrchr(Req.path, '/');
      base = base ? base + 1 : Req.path;
      char prefix[PATH_MAX];
      path_join(prefix, sizeof prefix, "%s/%s", Cfg.codedir, "");
      snprintf(prefix + strlen(prefix), sizeof prefix - strlen(prefix), ".%d-", (int)getpid());
      path_join(code, sizeof code, "%s%s", prefix, base);
      strcpy(TempCode, code);
      temporary = true;
   } else {
      path_join(code, sizeof code, "%s/%s", Cfg.codedir, Req.path);
      struct stat st;
      if (stat(code, &st) == -1 || !S_ISREG(st.st_mode))
         fail("404 Not Found", code);
      if (is_hex(Req.path, NAME_LEN)) {
         // an identity: one run at a time, so a run that rebinds its own
         // identity cannot race another
         char lock[PATH_MAX];
         path_join(lock, sizeof lock, "%s/.locks/%s", Cfg.codedir, Req.path);
         lock_fd = open(lock, O_RDWR|O_CREAT, 0600);
         if (lock_fd == -1 || flock(lock_fd, LOCK_EX) == -1)
            fail("500 Internal Server Error", lock);
      }
   }

   // POST: copy the body into the code file
   if (strcmp(Req.method, "POST") == 0) {
      int fd = open(code, O_WRONLY|O_CREAT|O_TRUNC, 0644);   // VM user must read it
      if (fd == -1)
         fail("400 Bad Request", code);
      if (append_file(STDIN_FILENO, fd, Req.length) < 0) {
         close(fd);
         unlink(code);
         fail("400 Bad Request", "reading body");
      }
      close(fd);
   }

   // the run: its name, mailbox, budget and record
   start_run();

   // The VM's argv, or nsjail's with the VM's appended.  Inside the jail
   // the code file is bind-mounted at a fixed path (jail/nsjail.cfg maps
   // CODE to it), so the VM sees /code/<basename>; the store is mounted
   // at /names and the node's socket at /node.  The VM binary is mounted
   // by the config, so its in-jail path is /vms/hyper-<name>.
   char jail_code[PATH_MAX], jail_vm[PATH_MAX], code_bind[PATH_MAX], names_bind[PATH_MAX], node_bind[PATH_MAX], cache_bind[PATH_MAX];
   char* vmargv[48];
   char* envs[9]; int nenv = 0;
   const char* exe;
   if (Cfg.jail) {
      const char* base = strrchr(code, '/'); base = base ? base + 1 : code;
      path_join(jail_code, sizeof jail_code, "/code/%s%s", base, "");
      path_join(jail_vm,   sizeof jail_vm,   "/vms/hyper-%s%s", Req.vm, "");
      path_join(code_bind, sizeof code_bind, "%s:%s", code, jail_code);
      path_join(names_bind, sizeof names_bind, "%s:%s", Cfg.codedir, "/names");
      path_join(cache_bind, sizeof cache_bind, "%s/.cache:%s", Cfg.codedir, "/cache");
      run_environment(envs, &nenv, true);
      int n = 0;
      vmargv[n++] = "nsjail";
      vmargv[n++] = "--config";     vmargv[n++] = (char*)Cfg.jail;
      vmargv[n++] = "--bindmount_ro"; vmargv[n++] = code_bind;
      vmargv[n++] = "--bindmount";  vmargv[n++] = names_bind;
      vmargv[n++] = "--bindmount";  vmargv[n++] = cache_bind;
      if (Cfg.address && Cfg.address[0] == '/') {
         path_join(node_bind, sizeof node_bind, "%s:%s", Cfg.address, "/node");
         vmargv[n++] = "--bindmount"; vmargv[n++] = node_bind;
      }
      for (int i = 0; i < nenv; ++i) { vmargv[n++] = "--env"; vmargv[n++] = envs[i]; }
      // the budget, as nsjail's own limits too: the config's are defaults
      static char rc[24], ra[24], rp[24];
      snprintf(rc, sizeof rc, "%ld", Run.budget.cpu);
      snprintf(ra, sizeof ra, "%ld", Run.budget.mem);
      snprintf(rp, sizeof rp, "%d", Cfg.nproc);
      vmargv[n++] = "--rlimit_cpu";   vmargv[n++] = rc;
      vmargv[n++] = "--rlimit_as";    vmargv[n++] = ra;
      vmargv[n++] = "--rlimit_nproc"; vmargv[n++] = rp;
      if (Cfg.cgroups) {
         // the budget's memory and processes, for the whole subtree
         static char cm[24], cp[24];
         snprintf(cm, sizeof cm, "%ld", Run.budget.mem << 20);
         snprintf(cp, sizeof cp, "%ld", Run.budget.procs);
         vmargv[n++] = "--cgroup_mem_max";  vmargv[n++] = cm;
         vmargv[n++] = "--cgroup_pids_max"; vmargv[n++] = cp;
      }
      static char tl[24];
      long left = Run.deadline - time(NULL); if (left < 1) left = 1;
      snprintf(tl, sizeof tl, "%ld", left);
      vmargv[n++] = "--time_limit"; vmargv[n++] = tl;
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
      run_environment(envs, &nenv, false);
      for (int i = 0; i < nenv; ++i) putenv(envs[i]);
      exe = vm;
   }
   struct result r;

   if (actor) {
      // the message is read before the reply, so the sender may hang up;
      // the actor's output goes to the node's log
      int in_fd = tmpfd("in");
      if (Req.stdin_length != 0 && append_file(STDIN_FILENO, in_fd, Req.stdin_length) < 0)
         fail("400 Bad Request", "reading message");
      alarm(0);
      reply("202 Accepted", Run.self);
      drain(STDIN_FILENO, 500, 1L << 20);
      close(STDOUT_FILENO);
      if (lseek(in_fd, 0, SEEK_SET) == -1) ERR("lseek");
      r = run_vm(exe, vmargv, in_fd, STDERR_FILENO, STDERR_FILENO);
   } else if (Req.stream) {
      // original behaviour: the socket is the VM's stdio.  The HTTP form
      // answers the bare status line, as the original did and its clients
      // expect; the message form answers a message with the stream as its
      // body
      alarm(0);
      if (Req.http) HTTP("202 Accepted");
      else reply("202 Accepted", NULL);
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
      long children = end_run();
      reply_json(r, out_fd, err_fd, children);
   }

   end_run();
   if (lock_fd != -1) close(lock_fd);
   if (temporary)
      unlink(code);
   if (!actor)
      drain(STDIN_FILENO, 500, 1L << 20);
   return r.timed_out ? 124 : (r.signal ? 128 + r.signal : r.exit);
}
