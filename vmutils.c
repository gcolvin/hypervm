#include "vmutils.h"

// append max bytes from infd to end of outfd, or LONG_MAX if max is -1
// zero fill buffer on return
// return 0 on success or EOF, negative on failure
int append_file(int infd, int outfd, long max)
{
   OK("append_file");
   char buffer[BUF_SIZ];
   memset(buffer, 0, BUF_SIZ);
   if (max == -1) max = LONG_MAX;
   const int buf_siz = MIN(max, BUF_SIZ);
   long ncopy = 0;
   int nread = 0, nbuff = 0, nwrit = 0;
   while (ncopy < max) {

      for (nbuff=0;;) {
         nread = read(infd, buffer + nbuff, buf_siz - nbuff);
         if (nread <= 0) {
            if (nread < 0) {
               if (errno == EINTR) { // interrupted by signal, try again
                  nread = 0;
                  continue;
               }
               memset(buffer, 0, BUF_SIZ);
               WARN("read");
               return -1;
            }
            break;
         }
         nbuff += nread;
      }
      nread = nbuff;
      if (nread == 0)   // EOF
         break;

      for (nwrit=0, nbuff=0; nread > 0; nread -= nwrit, nbuff += nwrit, ncopy += nwrit) {
         nwrit = write(outfd, buffer+nbuff, nread);
         if (nwrit < nread) {
            if (nwrit < 0) {
               if (errno == EINTR)  // interrupted by signal, try again
                  continue;
               memset(buffer, 0, BUF_SIZ);
               WARN("write");
               return -1;
            }
         }
      }
      fsync(outfd);
   }
   return ncopy;
}

// write all n bytes, retrying on partial writes and EINTR; 0 or -1
int write_all(int fd, const void* buf, size_t n)
{
   const char* p = buf;
   while (n > 0) {
      ssize_t k = write(fd, p, n);
      if (k < 0) {
         if (errno == EINTR) continue;
         return -1;
      }
      p += k; n -= (size_t)k;
   }
   return 0;
}

// read all and only line from file into buffer, very carefully:
//    input line is \r\n, \n, \0 or EOF terminated, terminator not included in line
//    must read one byte at a time so tail after terminator remains available
// on success:
//    buffer is zero filled after line to end of buffer
//    return line length (including first, terminating zero)
// on failure or EOF:
//    buffer is zero filled
//    return -1
// who knew it could be so difficult?
int read_char(int fd)
{
   for (;;) {
      char c;
      int n = read(fd, &c, 1);
      if (n < 0) {
         if (errno == EINTR)     // interrupted by signal, try again
            continue;
         return -1;
      }
      if (n == 0)                // EOF
         return -1;
      return c;
   }
}
int read_line(int fd, int max, char buffer[max])
{
   int i = 0, c = 0;
   memset(buffer, 0, max);
   for (;; ++i) {
      if (i == max - 1) {        // buffer overflow, leave room for terminator
         memset(buffer, 0, max);
         WARN("buffer overflow");
         return -1;
      }
      c = read_char(fd);
      if (c == -1)               // EOF or error
         return -1;
      if (c == '\n') {           // EOL
         buffer[i] = 0;
         if (i > 0)
            if (buffer[i-1] == '\r')
               buffer[--i] = 0;
         break;
      }
      buffer[i] = c;
  }
   return i;
}

// bind socket to local address and return descriptor
int bind_local(const char* pathname)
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

// bind socket to internet address and return descriptor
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


////////////////////////
//
// smoke tests

#if 0
int main() {
   append_file(STDIN_FILENO, STDOUT_FILENO, -1);
}
#endif

#if 0
int main() {
   char buffer[BUF_SIZ];
   int n;
   while ((n = read_line(STDIN_FILENO, BUF_SIZ, buffer)) >= 0) {
      write(STDOUT_FILENO, buffer, n);
      write(STDOUT_FILENO, "\n", 1);
   }
}
#endif
