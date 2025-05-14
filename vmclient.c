//
// this is a simple pass-through client for the hypervm
//
// it connects a socket to a hypervm via a pathname or internet address

static const char USAGE[] =
   "Usage: vmclient address[:port] message-file [< input] [> output]\n"
   "\n"
   "   Connect a socket to a hypervm. \n"
   "     Address socket by either\n"
   "     * an AF_LOCAL pathname or\n"
   "     * an AF_INET IP address (dotted decimal) and port number.\n"
   "   Run the message file.\n"
   "   Asynchronously copy stdio to and from the socket.\n";

#include "vmutils.h"

// create a socket and connect it to a local listener
static int vmconnect_local(const char* pathname)
{
   int sockvm;
   if ((sockvm = socket(AF_LOCAL, SOCK_STREAM, 0)) == -1)
      ERR("socket local");

   struct sockaddr_un connect_addr;
   memset(&connect_addr, 0, sizeof(connect_addr));
   connect_addr.sun_family = AF_LOCAL;
   strncpy(connect_addr.sun_path,
           pathname,
           sizeof(connect_addr.sun_path) - 1);
   if (connect(sockvm,
               (const struct sockaddr*)&connect_addr,
               sizeof(connect_addr)) == -1)
      ERR(pathname);
   OK("connected local");
   return sockvm;
}

// create a socket and connect it to a listener on the internet
static int vmconnect_inet(const char* address, int port)
{
   int sockvm;
   if ((sockvm = socket(AF_INET, SOCK_STREAM, 0)) == -1)
      ERR("socket inet");
   OK("socket inet");

   struct sockaddr_in connect_addr;
   memset(&connect_addr, 0, sizeof(connect_addr));
   connect_addr.sin_family = AF_INET;
   connect_addr.sin_port = htons(port);
   if (inet_pton(AF_INET, address, &connect_addr.sin_addr) != 1)
      ERR(address);

   if (connect(sockvm,
               (const struct sockaddr*)&connect_addr,
               sizeof(connect_addr)) == -1)
      ERR("connect inet");
   OK("connected inet");
   return sockvm;
}

static void read_response(int recvfd)
{
   // wait for response line
   OK("read_response");
   char response[BUF_SIZ];
   if (read_line(recvfd, BUF_SIZ, response) <= 0)
      ERR(response);
   if (strstr(response, "HTTP/1.1 202 Accepted") == NULL)
      ERR(response);
}

static void send_message(const char* message, int sendfd)
{
   OK("send_message");
   OK(message);
   struct stat stats;
   int messagefd = open(message, O_RDONLY);
   if (messagefd == -1)
      ERR(message);
   if (fstat(messagefd, &stats))
      ERR("fstat");
   long size = stats.st_size;

   if (append_file(messagefd, sendfd, size) < 0)
      ERR("send message append_file");
   close(messagefd);
}

int vm_client(const char* address, int port, const char* message)
{
   OK("vm_client");

   // get socket for new VM via local or internet address of hypervm
   int sockvm;
   if (port == 0)
      sockvm = vmconnect_local(address);
   else
      sockvm = vmconnect_inet(address, port);

   // separate sending and recieving ends of socket
   int sendfd = dup(sockvm);
   int recvfd = dup(sockvm);
   if (close(sockvm) == -1)
      ERR("sockvm close");

   // zombie apocalypse prevention
   if (signal(SIGCHLD, SIG_IGN) == SIG_ERR)
      ERR("signal");

   // fork for ascync i/o
   pid_t pid = fork();
   if (pid < 0) {
      ERR("fork");

   } else if (pid > 0) {

      OK("vm_client parent");
      if (close(recvfd) == -1)
         ERR("recvfd close");

      // send message to hypervm to be run by VM
      send_message(message, sendfd);
      OK("message sent");

      // stream stdin to connected VM
      if (append_file(STDIN_FILENO, sendfd, -1) < 0)
         ERR("sendfd append_file");
      OK("file copied");

      if (shutdown(sendfd, SHUT_WR) == -1 && errno != ENOTCONN)
         ERR("sendfd shutdown");
   } else {

      OK("vm_client child");
      if (close(sendfd) == -1)
         ERR("sendfd close");

      // read response line
      read_response(recvfd);
      OK("response read");

      // stream connected VM to stdout
      if (append_file(recvfd, STDOUT_FILENO, -1) < 0)
         ERR("recvfd append_file");
      OK("file copied");

      if (close(recvfd))
         ERR("recvfd close");
   }
   OK("EXIT_SUCCESS");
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
