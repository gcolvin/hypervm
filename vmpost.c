#include <sys/types.h>
#include <sys/wait.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <signal.h>
#include <errno.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdio_ext.h>
#include <string.h>
#include "vmutils.h"

// create a socket and connect it to a local listener
int vmconnect_local(const char* pathname)
{
   int sockfd;
   if ((sockfd = socket(AF_LOCAL, SOCK_STREAM, 0)) == -1)
      ERR("socket");
   OK("socket");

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
int vmconnect_inet(const char* address, int port)
{
   int sockfd;
   if ((sockfd = socket(AF_INET, SOCK_STREAM, 0)) == -1)
      ERR("socket");
   OK("socket");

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

void send_message(int sendfd, const char* vm, const char* code, const char* resource) {
      // write header and copy code to connected VM
      stat stats;
      int codefd = open(code, O_READ);
      if (codefd < 0)
         ERR("codefd open");
      if (fstat(codefd, &stats))
         ERR("fstat");
      printf("POST %s HTTP/1.1\r\n"
             "Content Type: application/x-hypc-%s\r\n"
             "Content-Length: %d\r\n\r\n\r\n"
             resource, vm, stats.st_size);
      copy_file(codefd, sendfd)
      copy_file(STDIN_FILENO, sendfd)
}

void receive_response(int recvfd) {

      // wait for response line
      const int max = 80;
      char response[max];
      read_line(max, response);
      if (strstr(response, "HTTP/1.1 202 Accepted") != response)
         puts(response);;

      // stream connected VM to stdout
      copy_file(recvfd, STDOUT_FILENO)z}

int vm_post(const char* vm, const char* code, const char* resource,
         const char* address, int port)
{
   OK("enter vm_post");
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

      // send message and then stream data to connected VM
      send_message(send_fd, vm, code, resource);

      if (shutdown(sendfd, SHUT_WR) == 0 && errno != ENOTCONN)
         ERR("sendfd shutdown");
      OK("parent done");

   } else {
      OK("child fork");

      if (close(sendfd) == -1)
         ERR("sendfd close");


      if (close(recvfd))
         ERR("recvfd close");
      OK("child done");
   }
   return EXIT_SUCCESS;
}

// test client
int main(int argc, char* argv[])
{
   if (argc == 2)
      return vm_post(argv[1], argv[2], argv[3], 0);
   else if (argc == 3)
      return vm_post(argv[1], argv[2], argv[3], atoi(argv[4]));
   else {
      puts("Usage: vmpost code vm resource address [port] [< input] [> output]\n"
           "   Connect a socket to a hypervm. \n"
           "     Address socket by either\n"
           "     * an AF_LOCAL pathname or\n"
           "     * an AF_INET IP address (dotted decimal) and port number.\n"
           "   Asynchronously copy stdio to and from the socket.\n");
      exit(EXIT_FAILURE);
   }
}
