#include "vmutils.h"

// copy max bytes of input to output, or tail if max is -1
// zero fill buffer on return
// return 0 on success or EOF, negative on failure
int copy_file(int infd, int outfd, long max)
{
   if (lseek(infd, 0, SEEK_SET) == -1)
      WARN("lseek");
   if (lseek(outfd, 0, SEEK_SET) == -1)
      WARN("lseek");
   char buffer[BUF_SIZ];
   memset(buffer, 0, BUF_SIZ);
   if (max == 0) max = -1;
   unsigned long ncopy = 0, maxcopy = max; // assume -1 converts to maximum positive
   int nread = 0, nwrit = 0;
   for (; ncopy < maxcopy; ncopy += nwrit) {
      for (;;) {
         nread = read(infd, buffer, BUF_SIZ);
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
      if (nread == 0)
         break;
      for (nwrit=0; nwrit < nread; nread -= nwrit) {
         nwrit = write(outfd, buffer + nwrit, nread);
         if (nwrit < 0) {
            if (errno == EINTR) { // interrupted by signal, try again
               nwrit = 0;
               continue;
            }
            memset(buffer, 0, BUF_SIZ);
            WARN("write");
            return -1;
         }
         ncopy += nwrit;
      }
   }
   memset(buffer, 0, BUF_SIZ);
   return ncopy;
}

// read all and only line from file into buffer, very carefully:
//    input line is \r\n, \n, \0 or EOF terminated,
//    must read one byte at a time:
//        so tail after terminator remains available
// on success:
//    buffer is zero filled after line to end of buffer
//    return line length (including first, terminating zero)
// on failure:
//    buffer is zero filled
//    return negative read error
// who knew it could be so difficult?
static int read_char(int fd)
{
   for (;;) {
      char c;
      int n = read(fd, &c, 1);
      if (n < 0) {
         if (errno == EINTR)     // interrupted by signal, try again
            continue;
         return n;
      }
      if (n == 0)                // EOF
         return 0;
      return c;
   }
}
int read_line(int fd, int max, char buffer[max]) {
   int i = 0, c = 0;
   memset(buffer, 0, max);
   for (;; ++i) {
      if (i == max) {            // buffer overflow
         memset(buffer, 0, max);
         return -1;
      }
      c = read_char(fd);
      if (c < 0) {
         memset(buffer, 0, max);
         WARN("read");
         return c;
      }
      buffer[i] = c;
      if (c == 0)                // EOF
         break;
      if (c == '\n') {           // EOL
         buffer[i] = 0;
         if (i > 0)
            if (buffer[i-1] == '\r')
               buffer[--i] = 0;
         break;
      }
   }
   return i;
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
   while (n = read_line(STDIN_FILENO, BUF_SIZ, buffer) > 0) {
      write(STDOUT_FILENO, buffer, n);
      write(STDOUT_FILENO, "\n", 1);
   }
}
#endif
