#include "vmutils.h"

// copy max bytes of input to output, or tail if max is -1
// zero fill buffer on return
// return 0 on success or EOF, negative on failure
int copy_file(int infd, int outfd, long max)
{
   #ifdef PIPE_BUF
      #define BUF_SIZ PIPE_BUF
   #else
      #define BUF_SIZ 512
   #endif
   char buffer[BUF_SIZ];
   bzero(buffer, BUF_SIZ);

   if (lseek(infd, 0, SEEK_SET) == -1)
      WARN("lseek");
   if (lseek(outfd, 0, SEEK_SET) == -1)
      WARN("lseek");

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
            bzero(buffer, BUF_SIZ);
            WARN("read");
            return -1;
         }
         break;
      }
      if (nread == 0)
         break;
      for (nwrit=0; nwrit < nread;) {
         nwrit = write(outfd, buffer + nwrit, nread -= nwrit);
         if (nwrit < 0) {
            if (errno == EINTR) { // interrupted by signal, try again
               nwrit = 0;
               continue;
            }
            bzero(buffer, BUF_SIZ);
            WARN("write");
            return -1;
         }
      }
   }
   bzero(buffer, BUF_SIZ);
   return ncopy;
}

// read line from file into buffer, very carefully:
//    input line is \n, \r\n or EOF termimated
//....must read one byte at a time so tail after terminator remains available
// on success:
//    buffer is zero filled after line to end of buffer
//    return line length (not including zero fill)
// on failure:
//    buffer is zero filled
//    return negative read error or 0 on buffer overflow
int read_line(int fd, int max, char buffer[max]) {
   int i = 0;
   bzero(buffer, max);
   for (;; ++i) {
      if (i == max) {         // buffer overflow
         bzero(buffer, max);
         return -1;
      }
      char c;
      int n = read(fd, &c, 1);
      if (n < 0) {
         if (errno == EINTR)  // interrupted by signal, try again
            continue;
         bzero(buffer, max);
         WARN("read");
         return n;
      }
      if (n == 0)
         return 0;            // EOF
      if (c == '\r')          // ignore embedded \r (NOTE: not quite right)
         continue;
      buffer[i] = c;
      if (c == '\n')          // leave termiating \n at end of string
         break;
   }
   return i + 1;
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
      write(STDOUT_FILENO, buffer, BUF_SIZ);
      write(STDOUT_FILENO, "\n", 1);
   }
}
#endif
