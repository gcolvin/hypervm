//
// this is a pass-through client for the hypervm
//
// it connects a socket to a hypervm via a pathname or internet address

const char USAGE[] =
   "Usage: vmclient vm code path address [port] [< input] [> output]\n"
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

static void send_message(int sendfd, const char* vm, const char* code, const char* path) {

   // be sure we can access code file
   struct stat stats;
   int codefd = open(code, O_RDONLY);
   if (codefd < 0) {
      WARN(code);
      ERR("codefd open");
   }
   if (fstat(codefd, &stats))
      ERR("fstat");

   // write header and copy code to connected VM
   const char* format = "POST %s HTTP/1.1\r\n"
       "Content-Type: application/x-hypc-%s\r\n"
       "Content-Length: %lld\r\n\r\n\r\n";
   const int max = strlen(format) + FILENAME_MAX + FILENAME_MAX + 20;
   char buf[max];
   snprintf(buf, max, format, path, vm, stats.st_size);
   int len = strlen(buf);
   if (write(sendfd, buf, len) < len)
      ERR("write");
   if (copy_file(codefd, sendfd, 0) < 0)
      ERR("copy_file");
}

static int receive_response(int recvfd) {

      // wait for response line
      const int max = FILENAME_MAX;
      char response[max];
      if (read_line(recvfd, max, response) < 0)
         ERR("receive_response read_line");

      if (close(recvfd) != 0)
         ERR("receive_response close");
      if (strstr(response, "HTTP/1.1 202 Accepted") != response)
         return EXIT_FAILURE;

      return EXIT_SUCCESS;
}

int vm_client(const char* vm, const char* path, const char* code,
         const char* address, int port)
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

      OK("parent fork");

      if (close(recvfd) == -1)
         ERR("recvfd close");

      // send message
      send_message(sendfd, vm, code, path);

      // stream stdin to connected VM
      if (copy_file(STDIN_FILENO, sendfd, -1) < 0)
         ERR("copy_file");

      if (shutdown(sendfd, SHUT_WR) == -1 && errno != ENOTCONN)
         ERR("sendfd shutdown");

      OK("parent done");

   } else {

      OK("child fork");

      if (close(sendfd) == -1)
         ERR("sendfd close");

      // read response line
      if (receive_response(recvfd) == EXIT_FAILURE)
         ERR("receive_response");

      // stream connected VM to stdout
      if (copy_file(recvfd, STDOUT_FILENO, -1) < 0)
         ERR("copy_file");

      if (close(recvfd))
         ERR("recvfd close");

      OK("child done");
   }
   return EXIT_SUCCESS;
}

int main(int argc, char* argv[])
{
   if (argc == 5)
      return vm_client(argv[1], argv[2], argv[3], argv[4], 0);
   else if (argc == 6)
      return vm_client(argv[1], argv[2], argv[3], argv[4], atoi(argv[5]));
   else {
      puts(USAGE);
      exit(EXIT_FAILURE);
   }
}
