// this is the entry point to the HyperVM
//
// it binds a new socket to a pathname or internet address,
// listens for a connection, and forks off a process to exec
// the program given by the client.

#include "vmutils.h"
#include "hypervm.h"

static const char USAGE[] =
   "\n"
   "Usage: hypervm address[:port] executable [args]\n"
   "\n"
   "   The hypervm loops listening for connections at an address - either an\n"
   "   * AF_LOCAL pathname or an\n"
   "   * AF_INET IP address (dotted decimal) and colon-separated port number.\n"
   "   It spawns an executable [taking optional args] with standard I/O mapped to\n"
   "   the connected socket.\n"
   "\n"
   "The provided executable for spawning VMs is vmexec, which\n"
   "reads an HTTP header from stdin to determine which VM to\n"
   "execute and how much code to read, then copies the code to \n"
   "a temporary file and exec()'s the VM."
   "\n";

static int bind_local(const char* pathname)
{
   // use local sockets -- this works only on same machine
   int sockfd;
   if ((sockfd = socket(AF_LOCAL, SOCK_STREAM, 0)) == -1)
      ERR("socket");

   // path must not be in use
   if (unlink(pathname) == -1 && errno != ENOENT)
      ERR("unlink");

   // initialize sockaddr with named path and bind to it
   struct sockaddr_un bind_addr;
   memset(&bind_addr, 0, sizeof(bind_addr));
   bind_addr.sun_family = AF_UNIX;

   strncpy(bind_addr.sun_path,
         pathname,
         sizeof(bind_addr.sun_path) - 1);

   if (bind(sockfd,
          (const struct sockaddr*)&bind_addr,
          sizeof(bind_addr)) == -1) {
      ERR("bind");
   }
   OK("bind");

   return sockfd;
}

static int bind_inet(const char* address, int port)
{
   // use internet sockets
   int sockfd;
   if ((sockfd = socket(AF_INET, SOCK_STREAM, 0)) == -1)
      ERR("socket");
   OK("socket");

   // initialize sockaddr with port and IP address
   struct sockaddr_in bind_addr;
   bind_addr.sin_family = AF_INET;
   bind_addr.sin_port = htons(port);
   if (inet_pton(AF_INET, address, &bind_addr.sin_addr) != 1)
      ERR("inet_pton");
   if (bind(sockfd, (struct sockaddr*)&bind_addr, sizeof(bind_addr)) == -1)
      ERR("bind");
   OK("bind");

   return sockfd;
}

void hyper_vm(const char* address, int port, const char* executable, char** args)
{
   OK("hypervm");

   // zombie apocalypse prevention
   if (signal(SIGCHLD, SIG_IGN) == SIG_ERR)
      ERR("signal");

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
      if ((connfd = accept(sockfd, NULL, NULL)) == -1)
         ERR("accept");
      OK("accept");

      // fork off a child process for executable to handle connection
      // close unused file descriptors
      pid_t pid = fork();
      if (pid < 0)
         ERR("fork");
      else if (pid > 0) {
         OK("hypervm parent");
         if (close(connfd) == -1)
            ERR("close connfd");
      } else {
         OK("hypervm child");
         if (close(sockfd) == -1)
            ERR("close sockfd");

         // connected socket becomes stdio for executable
         if (dup2(connfd, STDIN_FILENO) == -1)
            ERR("dup2 stdin");
         if (dup2(connfd, STDOUT_FILENO) == -1)
            ERR("dup2 stdout");

         // child process becomes the process executing the executable file
         // optionally running in gramine/sgx or other enclave
         OK("hypervm execv");
         execv(executable, args);

         // successful exec cannot return
         ERR("execl");
      }
   }
}

int main (int argc, char **argv)
{
    if (argc < 3) {
        fprintf(stderr, USAGE);
        exit(EXIT_FAILURE);
    }

   // parse program args
   char* address = argv[1];
   int port = 0;
   char* pp;
   if ((pp = strchr(address, ':'))) {
      *pp++ = 0;
      port = atoi(pp);
   }
   int vc = 2, narg = 0;
   char* program = argv[vc];
   char** args = calloc(argc - vc, sizeof(char*));
   while (vc < argc)
      args[narg++] = argv[vc++];
   args[narg] = 0;

   hyper_vm(address, port, program, args);
}
