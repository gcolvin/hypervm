//
// this is a simple pass-through client for the hypervm
//
// it connects a socket to a hypervm via a pathname or internet address

static const char USAGE[] =
   "Usage: vmclient address[:port] code [< input] [> output]\n"
   "\n"
   "   Connect a socket to a hypervm. \n"
   "     Address socket by either\n"
   "     * an AF_LOCAL pathname or\n"
   "     * an AF_INET IP address (dotted decimal) and port number.\n"
   "   Asynchronously copy stdio to and from the socket.\n";

#include "vmutils.h"

// create a socket and connect it to a local listener
static int vmconnect_local(const char* pathname)
{
   int sockfd;
   if ((sockfd = socket(AF_LOCAL, SOCK_STREAM, 0)) == -1)
      ERR("socket local");
fprintf(stderr, "%d: sockfd=%d\n", getpid(), sockfd);

   struct sockaddr_un connect_addr;
   memset(&connect_addr, 0, sizeof(connect_addr));
   connect_addr.sun_family = AF_LOCAL;
   strncpy(connect_addr.sun_path,
           pathname,
           sizeof(connect_addr.sun_path) - 1);
OK(connect_addr.sun_path);
   if (connect(sockfd,
               (const struct sockaddr*)&connect_addr,
               sizeof(connect_addr)) == -1)
      ERR("connect local");
   OK("connected local");
   return sockfd;
}

// create a socket and connect it to a listener on the internet
static int vmconnect_inet(const char* address, int port)
{
   int sockfd;
   if ((sockfd = socket(AF_INET, SOCK_STREAM, 0)) == -1)
      ERR("socket inet");
   OK("socket inet");

   struct sockaddr_in connect_addr;
   memset(&connect_addr, 0, sizeof(connect_addr));
   connect_addr.sin_family = AF_INET;
   connect_addr.sin_port = htons(port);
   if (inet_pton(AF_INET, address, &connect_addr.sin_addr) != 1)
      ERR("inet_pton");

   if (connect(sockfd,
               (const struct sockaddr*)&connect_addr,
               sizeof(connect_addr)) == -1)
      ERR("connect inet");
   OK("connected inet");
   return sockfd;
}

static void send_message(int sendfd, const char* code)
{
   // be sure we can access code file
   struct stat stats;
   int codefd = open(code, O_RDONLY);
   if (codefd == -1)
      ERR(code);
   if (fstat(codefd, &stats))
      ERR("fstat");
   long size = stats.st_size;

   copy_file(codefd, sendfd, size);
   close(codefd);
}

static int receive_response(int recvfd)
{
   // wait for response line
   char response[BUF_SIZ];
   if (read_line(recvfd, BUF_SIZ, response) <= 0) {
      ERR("read_line");
      return EXIT_FAILURE;
   }
   if (strstr(response, "HTTP/1.1 202 Accepted") == NULL) {
      ERR(response);
      return EXIT_FAILURE;
   }
   return EXIT_SUCCESS;
}

int vm_client(const char* address, int port, const char* code)
{
   OK("vm_client");
   int sockfd;
   if (port == 0)
      sockfd = vmconnect_local(address);
   else
      sockfd = vmconnect_inet(address, port);
   int sendfd = dup(sockfd);
   int recvfd = dup(sockfd);
   if (close(sockfd) == -1)
      ERR("sockfd close");
fprintf(stderr, "%d: sockfd=%d\n", getpid(), sockfd);
fprintf(stderr, "%d: sendfd=%d\n", getpid(), sendfd);
fprintf(stderr, "%d: recvfd=%d\n", getpid(), recvfd);

   // zombie apocalypse prevention
   if (signal(SIGCHLD, SIG_IGN) == SIG_ERR)
      ERR("signal");

   pid_t pid = fork();
   if (pid < 0) {
      ERR("fork");

   } else if (pid > 0) {

      OK("vm_client parent");

      if (close(recvfd) == -1)
         ERR("recvfd close");

      // send message
fprintf(stderr, "%d: sendfd=%d\n", getpid(), sendfd);
     send_message(sendfd, code);

      // stream stdin to connected VM
      if (copy_file(STDIN_FILENO, sendfd, -1) < 0)
         ERR("sendfd copy_file");

      if (shutdown(sendfd, SHUT_WR) == -1 && errno != ENOTCONN)
         ERR("sendfd shutdown");
   } else {

      OK("vm_client child");

      if (close(sendfd) == -1)
         ERR("sendfd close");

      // read response line
fprintf(stderr, "%d: recvfd=%d\n", getpid(), recvfd);
      if (receive_response(recvfd) == EXIT_FAILURE)
         ERR("receive_response");

      // stream connected VM to stdout
      if (copy_file(recvfd, STDOUT_FILENO, -1) < 0)
         ERR("recvfd copy_file");

      if (close(recvfd))
         ERR("recvfd close");
   }
   return EXIT_SUCCESS;
}

int main(int argc, char* argv[])
{
   if (argc < 3) {
      fprintf(stderr, USAGE);
      exit(EXIT_FAILURE);
   }
   char* address = argv[1];
   int port = 0;
   char* pp;
   if ((pp = strchr(address, ':'))) {
      *pp++ = 0;
      port = atoi(pp);
   }
   return vm_client(address, port, argv[2]);
}
