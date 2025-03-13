#include "vmutils.h"

// copy max bytes from infd to end of outfd, or LONG_MAX if max is -1
// zero fill buffer on return
// return 0 on success or EOF, negative on failure
int copy_file(int infd, int outfd, long max)
{
   OK("copy_file");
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

// read all and only line from file into buffer, very carefully:
//    input line is \r\n, \n, \0 or EOF terminated
//    must read one byte at a time so tail after terminator remains available
// on success:
//    buffer is zero filled after line to end of buffer
//    return line length (including first, terminating zero)
// on failure or EOF:
//    buffer is zero filled
//    return -1
// who knew it could be so difficult?
static int read_char(int fd)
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
      if (i == max) {            // buffer overflow
         memset(buffer, 0, max);
         ERR("buffer overflow");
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

int tmp_file(const char* prefix, char tmp_name[FILENAME_MAX])
{
   static bool once=false; if (!once) srandom(time(NULL)+clock()+getpid()), once=true;
   int fd;
   for (int races = 33; races; races--) {
      sprintf(tmp_name, "%s%ld", prefix, random());
      fd = open(tmp_name, O_RDWR|O_CREAT|O_TRUNC, S_IRWXG|S_IRWXU);
      if (fd >= 0)
         break;
      WARN(tmp_name);
   }
   if (fd < 0)
      ERR(tmp_name);
   return fd;
}

#if 0
int main() {
   copy_file(STDIN_FILENO, STDOUT_FILENO, -1);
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
