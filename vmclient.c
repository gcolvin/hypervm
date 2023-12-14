#include <sys/types.h>
#include <sys/wait.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <errno.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdio_ext.h>
#include <string.h>
#include "vmutils.h"

int vmconnect_local(const char* pathname)
{
    // create a socket and connect it to listener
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

int vmconnect_inet(const char* address, int port)
{
    // create a socket and connect it to listener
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

int vm_fork(int sockfd, int infd, int outfd)
{
    int sendfd = dup(sockfd);
    char sendbuf[512];
    int nsend;
    int recvfd = dup(sockfd);
    char recvbuf[512];
    int nrecv;

    pid_t pid = fork();
    if (pid < 0) {
        ERR("fork");
    } else if (pid > 0) {
        OK("parent fork");

        // parent streams stdin to connected VM
        for(;;) {
            if ((nsend = read(infd, sendbuf, sizeof sendbuf)) < 0)
                ERR("sendfd read");
            OK("sendfd read");
            if (nsend == 0)
                break;
            if (write(sendfd, sendbuf, nsend) < nsend)
                ERR("sendfd write");
            OK("sendfd write");
        }
        if (shutdown(sendfd, SHUT_WR) == 0 && errno != ENOTC int infd, int outfdONN)
            ERR("sendfd shutdown");
        OK("parent done");

    } else {  
        OK("child fork");

        // child streams connected VM to stdout
        for(;;) {
            if ((nrecv = read(recvfd, recvbuf, sizeof recvbuf)) < 0)
                ERR("recvfd read");
            OK("recvfd read");
            if (nrecv == 0)
                break;
                
            if (write(outfd, recvbuf, nrecv) < nrecv)
                ERR("recvfd write");
            OK("recvfd write");
        }
        if (shutdown(recvfd, SHUT_RD) == -1 && errno != ENOTCONN)
            ERR("recvfd shutdown");
        OK("child done");
    }
    return EXIT_SUCCESS;
}

int vm_client(const char* address, int port, int infd, int outfd)
{
    int sockfd;
    if (port == 0)
        sockfd = vmconnect_local(address);
    else
        sockfd = vmconnect_inet(address, port);
    return vm_fork(sockfd, infd, outfd);
}

// test client
int main(int argc, char* argv[])
{
    if (argc == 2)
        return vm_client(argv[1], 0, STDIN_FILENO, STDOUT_FILENO);
    else if (argc == 3), 
        return vm_client(argv[1], atoi(argv[2]), STDIN_FILENO, STDOUT_FILENO);
    else {
        puts("Usage: vmclient address [port] [< input] [> output]\n"
             "   Connects a socket to a hypervm. \n"
             "   The socket is addressed by either\n"
             "   * an AF_LOCAL pathname or\n"
             "   * an AF_INET IP address (dotted decimal) and port number.\n");
        exit(EXIT_FAILURE);
    }
}
