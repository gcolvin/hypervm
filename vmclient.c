//
// this is a simple pass-through client for the hypervm
//
// it connects a socket to a hypervm via a pathname or internet address

const char USAGE[] =
   "Usage: vmclient address [port] [< input] [> output]\n"
   "\n"
   "   Connect a socket to a hypervm. \n"
   "     Address socket by either\n"
   "     * an AF_LOCAL pathname or\n"
   "     * an AF_INET IP address (dotted decimal) and port number.\n"
   "   Copy code in file to path to resource on server.\n"
   "   Asynchronously copy stdio to and from the socket.\n";

#include "vmutils.h"

// create a socket and connect it to a local listener
static int vmconnect_local(const char* pathname)
{
   int sockfd;
   if ((sockfd = socket(AF_LOCAL, SOCK_STREAM, 0)) == -1)
      ERR("socket local");
   OK("socket local");

   struct sockaddr_un connect_addr;
   memset(&connect_addr, 0, sizeof(connect_addr));
   connect_addr.sun_family = AF_LOCAL;
   strncpy(connect_addr.sun_path,
           pathname,
           sizeof(connect_addr.sun_path) - 1);

   if (connect(sockfd,
               (const struct sockaddr*)&connect_addr,
               sizeof(connect_addr)) == -1)
      ERR("connect");
   OK("connect");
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
      ERR("connect");
   OK("connect");
   return sockfd;
}

int vm_client(const char* address, int port)
{
   OK("enter vm_client");
   int sockfd;
   if (port == 0)
      sockfd = vmconnect_local(address);
   else
      sockfd = vmconnect_inet(address, port);
   int sendfd = dup(sockfd);
   int recvfd = dup(sockfd);
   if (close(sockfd) == -1)
      ERR("sockfd close");

   // zombie apocalypse prevention
   if (signal(SIGCHLD, SIG_IGN) == SIG_ERR)
      ERR("signal");

   pid_t pid = fork();
   if (pid < 0) {
      ERR("fork");

   } else if (pid > 0) {

      OK("vmclient parent fork");

      if (close(recvfd) == -1)
         ERR("recvfd close");

      // stream stdin to connected VM
      if (copy_file(STDIN_FILENO, sendfd, -1) < 0)
         ERR("copy_file");

      if (shutdown(sendfd, SHUT_WR) == -1 && errno != ENOTCONN)
         ERR("sendfd shutdown");

      OK("vmclient parent done");

   } else {

      OK("vmclient child fork");

      if (close(sendfd) == -1)
         ERR("sendfd close");

      // stream connected VM to stdout
      if (copy_file(recvfd, STDOUT_FILENO, -1) < 0)
         ERR("copy_file");

      if (close(recvfd))
         ERR("recvfd close");

      OK("vmclient child done");
   }
   return EXIT_SUCCESS;
}

int main(int argc, char* argv[])
{
   if (argc == 2)
      return vm_client(argv[1], 0);
   else if (argc == 3)
      return vm_client(argv[1], atoi(argv[2]));
   else {
      puts(USAGE);
      exit(EXIT_FAILURE);
   }
}
