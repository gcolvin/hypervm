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

int vm_fork(int sockfd)
{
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

        // parent streams stdin to connected VM
        char sendbuf[_SC_PAGESIZE];
        int nsend;
        for(;;) {
            if ((nsend = read(STDIN_FILENO, sendbuf, sizeof sendbuf)) < 0)
                ERR("sendfd read");
            OK("sendfd read");
            if (nsend == 0)
                break;
            if (write(sendfd, sendbuf, nsend) < nsend)
                ERR("sendfd write");
            OK("sendfd write");
        }
        if (shutdown(sendfd, SHUT_WR) == 0 && errno != ENOTCONN)
            ERR("sendfd shutdown");
        OK("parent done");

    } else {
 
        OK("child fork");
        if (close(sendfd) == -1)
            ERR("sendfd close");  

        // child streams connected VM to stdout
        char recvbuf[_SC_PAGESIZE];
        int nrecv;
        for(;;) {
            if ((nrecv = read(recvfd, recvbuf, sizeof recvbuf)) < 0)
                ERR("recvfd read");
            OK("recvfd read");
            if (nrecv == 0)
                break;
                
            if (write(STDOUT_FILENO, recvbuf, nrecv) < nrecv)
                ERR("recvfd write");
            OK("recvfd write");
        }
        if (close(recvfd))
            ERR("recvfd close");
        OK("child done");
    }
    return EXIT_SUCCESS;
}

int vm_client(const char* address, int port)
{
    OK("enter vmclient");
    int sockfd;
    if (port == 0)
        sockfd = vmconnect_local(address);
    else
        sockfd = vmconnect_inet(address, port);
    return vm_fork(sockfd);
}

// test client
int main(int argc, char* argv[])
{
    if (argc == 2)
        return vm_client(argv[1], 0);
    else if (argc == 3)
        return vm_client(argv[1], atoi(argv[2]));
    else {
        puts("Usage: vmclient address [port] [< input] [> output]\n"
             "   Connects a socket to a hypervm. \n"
             "   The socket is addressed by either\n"
             "   * an AF_LOCAL pathname or\n"
             "   * an AF_INET IP address (dotted decimal) and port number.\n"
             "   Copys data from stdin to socket and from socket to stdout.\n");
        exit(EXIT_FAILURE);
    }
}


