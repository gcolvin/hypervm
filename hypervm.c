// hypervm: the entry point.  An inetd for code.
//
// Binds a socket to a pathname or internet address, listens, and for each
// connection forks a child that runs the given executable (normally vmexec)
// with the connection as its stdin and stdout.
//
//    Usage: hypervm [-n max] address[:port] executable [args...]
//
//       -n max   most connections handled at once; beyond it the server
//                answers "503 Service Unavailable" and closes (64)
//
#include "vmutils.h"
#include "hypervm.h"

static const char USAGE[] =
   "\n"
   "Usage: hypervm [-n max] address[:port] executable [args]\n"
   "\n"
   "   The hypervm loops listening for connections at an address - either an\n"
   "   * AF_LOCAL pathname or an\n"
   "   * AF_INET IP address (dotted decimal) and colon-separated port number.\n"
   "   It spawns an executable [taking optional args] with standard I/O mapped to\n"
   "   the connected socket.  -n caps the number of live connections.\n"
   "\n"
   "The provided executable for spawning VMs is vmexec, which\n"
   "reads a message's headers from stdin (with or without an HTTP\n"
   "request line) to determine which VM to execute and how much\n"
   "code to read, then copies the code to a file and runs the VM\n"
   "on it.  E.g.\n"
   "\n"
   "   hypervm /tmp/hypervm.sock ./vmexec ./vms /tmp/hypervm-code\n"
   "   hypervm -n 16 127.0.0.1:6666 ./vmexec -t 10 ./vms\n"
   "\n";

static volatile sig_atomic_t Live = 0;   // children not yet reaped

static void on_child(int sig)
{
   (void)sig;
   int saved = errno;
   while (waitpid(-1, NULL, WNOHANG) > 0)
      --Live;
   errno = saved;
}

void hyper_vm(const char* address, int port, int max_live, const char* executable, char** args)
{
   OK("hypervm");

   // reap children as they exit and keep count of the live ones
   struct sigaction sa;
   memset(&sa, 0, sizeof sa);
   sa.sa_handler = on_child;
   sa.sa_flags = SA_RESTART | SA_NOCLDSTOP;
   if (sigaction(SIGCHLD, &sa, NULL) == -1)
      ERR("sigaction");
   signal(SIGPIPE, SIG_IGN);

   // listen for connections
   int sockfd = 0;
   if (port == 0)
      sockfd = bind_local(address);
   else
      sockfd = bind_inet(address, port);
   if (listen(sockfd, 1024) == -1)
      ERR("listen");
   OK("listen");

   // loop creating VMs
   for (;;) {

      // accept new connection on listening socket
      int connfd = 0;
      if ((connfd = accept(sockfd, NULL, NULL)) == -1) {
         if (errno == EINTR) continue;
         ERR("accept");
      }
      OK("accept");

      // over the cap: say so and close; the child count is best-effort,
      // so this is a backstop against runaway load, not a precise quota
      if (Live >= max_live) {
         static const char busy[] = "HTTP/1.1 503 Service Unavailable\r\nstatus: 503 Service Unavailable\r\nconnection: close\r\n\r\n";
         write_all(connfd, busy, sizeof busy - 1);
         close(connfd);
         WARN("503 over connection cap");
         continue;
      }

      // fork off a child process for executable to handle connection
      // close unused file descriptors
      pid_t pid = fork();
      if (pid < 0) {
         WARN("fork");
         close(connfd);
         continue;
      } else if (pid > 0) {
         ++Live;
         OK("hypervm parent");
         if (close(connfd) == -1)
            ERR("close connfd");
      } else {
         OK("hypervm child");
         signal(SIGCHLD, SIG_DFL);
         if (close(sockfd) == -1)
            ERR("close sockfd");

         // connected socket becomes stdio for executable
         if (dup2(connfd, STDIN_FILENO) == -1)
            ERR("dup2 stdin");
         if (dup2(connfd, STDOUT_FILENO) == -1)
            ERR("dup2 stdout");
         if (connfd > STDOUT_FILENO)
            close(connfd);

         // become the process running the executable file
         OK(executable);
         umask(S_IRWXU);
         execv(executable, args);

         // successful exec cannot return
         ERR(executable);
      }
   }
}

int main (int argc, char **argv)
{
   int max_live = 64;
   // Options come before the address; everything after the executable is
   // its own.  The leading '+' tells GNU getopt not to permute, i.e. to
   // stop at the first non-option as POSIX getopt (macOS, BSD) already does.
   int opt;
   while ((opt = getopt(argc, argv, "+n:h")) != -1) {
      switch (opt) {
         case 'n': max_live = atoi(optarg); if (max_live < 1) max_live = 1; break;
         default:  fprintf(stderr, USAGE); exit(opt == 'h' ? EXIT_SUCCESS : EXIT_FAILURE);
      }
   }
   if (argc - optind < 2) {
      fprintf(stderr, USAGE);
      exit(EXIT_FAILURE);
   }

   // parse program args; vmexec learns the address from the environment,
   // so that programs can be given the node's name
   char* address = argv[optind];
   setenv("HYPERVM_ADDRESS", address, 1);
   int port = 0;
   char* pp;
   if ((pp = strchr(address, ':'))) {
      *pp++ = 0;
      port = atoi(pp);
   }
   hyper_vm(address, port, max_live, argv[optind + 1], argv + optind + 1);
}
