// this is the entry point to the HyperVM enclave
//
// it binds a new socket to a pathname or internet address
// listens for a connection and executes the program sent by
// the client

#include <sys/types.h>
#include <sys/wait.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <signal.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <errno.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "vmutils.h"
#include "hypervm.h"

int bind_local(const char* pathname)
{
    // use local sockets -- this works only on same machine
    int sockfd;
    if ((sockfd = socket(AF_LOCAL, SOCK_STREAM, 0)) == -1)
        ERR("socket");
    OK("socket");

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

int bind_inet(const char* address, int port)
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

void hyper_vm(const char* executable, const char* address, int port)
{
    OK("enter hypervm");
    OK(executable);

    // zombie apocalypse prevention
    if (signal(SIGCHLD, SIG_IGN) == SIG_ERR)
        ERR("signal");

    // listen for connections
    int sockfd;
    if (port == 0)
       sockfd = bind_local(address);
    else
       sockfd = bind_inet(address, port);
    if (listen(sockfd, 32) == -1)
        ERR("listen");
    OK("listen");

    // loop creating HyperVMs
    int connfd;
    for (;;) {

        // accept connection on listening socket
        if ((connfd = accept(sockfd, NULL, NULL)) == -1)
            ERR("accept");
        OK("accept");

        // fork off a child process for executable
        int pid = fork();
        if (pid < 0)
            ERR("fork");
        else if (pid > 0)
            OK("parent fork");
        else {
            OK("child fork");

            // addressed socket becomes stdio for executable
            if (dup2(connfd, STDIN_FILENO) == -1)
                ERR("dup2 stdin");
            if (dup2(connfd, STDOUT_FILENO) == -1)
                ERR("dup2 stdout");
            if (close(connfd) == -1)
                ERR("close connfd");
            OK("dup stdio");

            // child process becomes executable running in gramine/sgx enclave
            OK(executable);
            int xerr = 0;
            #if defined(GRAMINE_SGX)
                xerr = execl(executable, "gramine_sgx", executable, NULL);
            #elif defined(GRAMINE_DIRECT)
                xerr = execl(executable, "gramine_direct", executable, NULL);
            #else
                xerr = execl(executable, executable, NULL);
            #endif
            if (xerr == -1)
   				ERR(executable);
        }
    }
}

int main (int argc, char **argv)
{
    if (argc == 3)
        hyper_vm(argv[1], argv[2], 0);
    else if (argc == 4)
        hyper_vm(argv[1], argv[2], atoi(argv[3]));
    else {
        fprintf(stderr,"\n"
            "Usage: hypervm executable address [port]\n"
            "   The executable reads standard input from and writes\n"
            "   standard output to a socket. The socket is addressed
            "   by either an\n"
            "   * AF_LOCAL pathname or an\n"
            "   * AF_INET IP address (dotted decimal) and port number.\n"
            "\n"
            "Standard input is a header followed by N lines of code:\n"
            "\n"
            "vm: python\n"
            "n-lines: <integer>\n"
            "\n"
            "<N lines of code>\n"
            "\n"
            "The most important executable is vmexec, which reads an\n"
            "HTTP header from stdin to determine which VM to execute and\n"
            "how much code to read, then copies the code to a local file\n"
            "and executes it.\n"
       	);
       exit(EXIT_FAILURE);
    }
}

